import SafetyMargins.ValidDynamic
/-
`valid_utf8_to_utf16.h` and `valid_utf8_to_utf32.h` (`convert_valid`) as the
headers run them, on the input their contract allows (valid UTF-8,
`ValidExact.Valid8`): the loop on a fixed margin, then at most one more block
on the dynamic margin of `ValidDynamic`, then the scalar tail.

The loop (src/generic/utf8_to_utf16/valid_utf8_to_utf16.h:21-75,
src/generic/utf8_to_utf32/valid_utf8_to_utf32.h:20-40) runs a block while
`pos + 64 + safety_margin <= size`, with `safety_margin` 12 for UTF-16
(src/generic/utf8_to_utf16/valid_utf8_to_utf16.h:20) and 12 for UTF-32 (4 on lsx and lasx,
src/generic/utf8_to_utf32/valid_utf8_to_utf32.h:15-19). After it
(src/generic/utf8_to_utf16/valid_utf8_to_utf16.h:83-115,
src/generic/utf8_to_utf32/valid_utf8_to_utf32.h:41-80), if
`pos + 64 + leading_bytes + 1 <= size` it scans back for `leading_bytes = 3`
(2 on arm64 for UTF-16 and on lsx and lasx for UTF-32) leading bytes (`ValidDynamic.safetyMargin`) and, if
`pos + 64 + (size - margin + 1) <= size`, converts one more block with the
12-byte loop (never the 1-byte/2-byte kernel). Fewer than 64 bytes then remain, so no further block runs.

* **The loop (`head`, `HX`).** `head` says whether a block runs at `pos`: in
  the loop (`sc = false`) on the fixed test, and else, once, on the dynamic
  test (`kd = some K`); after the extra
  block (`sc = true`) none. `HX` is `ValidExact.VX` with that test at every
  block head. `hx_vx`: every state of `HX` is a state of `VX`, and a block it
  runs passes the fixed or the dynamic test (`Admit`).
* **Stores.** In a block the fixed test admitted, the bytes after a call
  (which ends by `pos + 63`) are at least `1 + m` bytes of complete characters
  (`ValidExact.tail_expand`). A character of at most 4 bytes gives one unit,
  one of at most 3 bytes one UTF-16 unit, so a deficit `d` fits when
  `3 d ≤ m + 3` (UTF-16, `fixed_store16`) or `4 d ≤ m + 4` (UTF-32,
  `fixed_store32`): 9 and 3 for deficits 4 and 2 in UTF-16, 12 and 4 in
  UTF-32. The last store of a 1-byte/2-byte block needs 12
  (`fixed_block16`), which sets the UTF-16 margin on every target. In the block the dynamic test admitted, `d ≤ K + 1`
  (`ValidDynamic.dyn_store`): `K = 3` for deficit 4, `K = 1` for deficit 2.
* **Loads.** The fixed margins are at least 3 and `K ≥ 2`, so the 64-byte
  block load and the 16-byte loads of the calls at `t < pos + 52` stay in the
  input (`hyb_load`).
* **End to end (`hyb_utf16_safe`, `hyb_utf32_safe`).** On valid input, every
  store (`HStore`: the calls, the ASCII blocks, the scalar tail,
  `Scalar.valid8to16_le`, `Scalar.valid8to32_le`) ends inside `L` and every
  load (`HLoad`) inside the input, with each target's constants.
* **One less fails, on valid inputs, through `HX`** (the calls of the kernels
  as in `ValidDynamic`; `head` at the first block, with the lowered constant,
  runs the block at 0; with the header's constants neither test runs it):
  - the fixed margin minus one: `fix16_block` (UTF-16 margin 11, every
    target), `fix32_x86` (UTF-32 margin 11, westmere, haswell, ppc64, arm64),
    `fix32_la` (UTF-32 margin 3, lsx and lasx).
  - one less in the extra block: `K = 2` in `k16_x86`, `k16_la`, `k32_x86`;
    `K = 1` in `k16_arm_read`, `k32_la_read` (a load past the input). The fixed
    loop runs no block on these inputs.

Read from the C++, as in `ValidExact` and `ValidDynamic`: per path, the
deficit `s ≤ p + d`; that a call ends by `pos + 63`; the paths the kernels take
in the witnesses. The arithmetic minima of the fixed margins are
`fixed16_tight` and `fixed32_tight`.
-/
namespace SafetyMargins.ValidHybrid
open SafetyMargins SafetyMargins.Utf8 SafetyMargins.Validator SafetyMargins.Exact
  SafetyMargins.ValidExact SafetyMargins.ValidLatin1 SafetyMargins.ValidDynamic

/-! ## The loop -/

/-- `safety_margin` (src/generic/utf8_to_utf16/valid_utf8_to_utf16.h:23): 12
on every target, set by the 1-byte/2-byte blocks (`fixed_block16`,
`fix16_block`); the 12-byte loop needs `3 d - 3`: 9, or 3 on arm64. -/
def f16 : Nat := 12

/-- `safety_margin` (src/generic/utf8_to_utf32/valid_utf8_to_utf32.h:15-19):
4 on lsx and lasx, 12 elsewhere. -/
def f32 (la : Bool) : Nat := if la then 4 else 12

/-- The extra block: `leading_bytes = 3`, 2 on arm64
(src/generic/utf8_to_utf16/valid_utf8_to_utf16.h:83-87). -/
def kd16 (arm64 : Bool) : Option Nat := if arm64 then some 2 else some 3

/-- The extra block: `leading_bytes = 3`, 2 on lsx and lasx
(src/generic/utf8_to_utf32/valid_utf8_to_utf32.h:48-52). -/
def kd32 (la : Bool) : Option Nat := if la then some 2 else some 3

/-- Whether a block runs at `pos`, and the next phase. In the loop
(`sc = false`) the fixed test (src/generic/utf8_to_utf16/valid_utf8_to_utf16.h:21,
src/generic/utf8_to_utf32/valid_utf8_to_utf32.h:20); when it fails, with an
extra block (`kd = some K`), `pos + 64 + K + 1 <= size` and the dynamic test
(src/generic/utf8_to_utf16/valid_utf8_to_utf16.h:88-96,
src/generic/utf8_to_utf32/valid_utf8_to_utf32.h:53-61), after which the phase
is `true`; in phase `true` no block runs (the tail follows,
src/generic/utf8_to_utf16/valid_utf8_to_utf16.h:123-124). -/
def head (fm : Nat) (kd : Option Nat) (bs : List Nat) (pos : Nat) (sc : Bool) : Option Bool :=
  if sc then none
  else if pos + 64 + fm ≤ bs.length then some false
  else match kd with
    | none => none
    | some K =>
      if bs.length < pos + 64 + K + 1 then none
      else if bs.length < pos + 64 + safetyMargin K bs then none
      else some true

/-- A block at `pos` passes the fixed test, or the dynamic one where the
target has the extra block. -/
def Admit (fm : Nat) (kd : Option Nat) (bs : List Nat) (pos : Nat) : Prop :=
  pos + 64 + fm ≤ bs.length ∨ ∃ K, kd = some K ∧ pos + 64 + safetyMargin K bs ≤ bs.length

/-- `ValidExact.VX` with the test of the headers at each block head; `sc` is
the phase (`true` once the extra block ran). -/
inductive HX (w : Nat → Nat) (fm : Nat) (kd : Option Nat) (bs : List Nat) :
    Bool → Nat → Nat → Nat → Bool → Prop
  | start : HX w fm kd bs false 0 0 0 false
  /-- `in.is_ascii()` (src/generic/utf8_to_utf16/valid_utf8_to_utf16.h:25-28, :98-101). -/
  | ascii (t o : Nat) (sc sc' : Bool) (h : HX w fm kd bs false t t o sc)
      (hh : head fm kd bs t sc = some sc') (hascii : ∀ i, i < 64 → bs.getD (t + i) 0 < 0x80) :
      HX w fm kd bs false (t + 64) (t + 64) (o + 64) sc'
  /-- The slow path (:29-74, :102-113). -/
  | enter (t o : Nat) (sc sc' : Bool) (h : HX w fm kd bs false t t o sc)
      (hh : head fm kd bs t sc = some sc') : HX w fm kd bs true t t o sc'
  /-- `while (pos < max_starting_point)` (:51-69, :107-112), one call. -/
  | call (pos t o c p : Nat) (sc : Bool) (h : HX w fm kd bs true pos t o sc)
      (ht : t < pos + 52) (hs : XStep (bs.map w) t c p) : HX w fm kd bs true pos (t + c) (o + p) sc
  | leave (pos t o : Nat) (sc : Bool) (h : HX w fm kd bs true pos t o sc)
      (ht : pos + 52 ≤ t) : HX w fm kd bs false t t o sc
  /-- A block with only 1-byte and 2-byte characters
  (src/generic/utf8_to_utf16/valid_utf8_to_utf16.h:43-47): UTF-16 only, and
  only in the loop, not in the extra block. -/
  | block (t o c : Nat) (sc : Bool) (hw : w = w16) (h : HX w fm kd bs false t t o sc)
      (hh : head fm kd bs t sc = some false) (h12 : Block12.Is12 bs t)
      (hc : Block12.Cons bs t c) :
      HX w fm kd bs false (t + c) (t + c) (o + L (((bs.map w).drop t).take c)) false

theorem head_admit {fm : Nat} {kd : Option Nat} {bs : List Nat} {pos : Nat} {sc sc' : Bool}
    (h : head fm kd bs pos sc = some sc') : Admit fm kd bs pos := by
  unfold head at h
  split at h
  · cases h
  · split at h
    · exact Or.inl ‹_›
    · split at h
      · cases h
      · rename_i K
        split at h
        · cases h
        · split at h
          · cases h
          · exact Or.inr ⟨K, rfl, by omega⟩

/-- A block the loop runs (the phase stays `false`) passed the fixed test. -/
theorem head_fixed {fm : Nat} {kd : Option Nat} {bs : List Nat} {pos : Nat} {sc : Bool}
    (h : head fm kd bs pos sc = some false) : pos + 64 + fm ≤ bs.length := by
  unfold head at h
  split at h
  · cases h
  · split at h
    · assumption
    · split at h
      · cases h
      · split at h
        · cases h
        · split at h <;> cases h

theorem Admit.len {fm : Nat} {kd : Option Nat} {bs : List Nat} {pos : Nat}
    (h : Admit fm kd bs pos) : pos + 64 ≤ bs.length := by
  rcases h with h | ⟨K, -, h⟩
  · omega
  · unfold safetyMargin at h; omega

/-- **Every state of the headers' loop is a state of `VX`**, and the block it
runs passed the fixed or the dynamic test. -/
theorem hx_vx {w : Nat → Nat} {fm : Nat} {kd : Option Nat} {bs : List Nat} :
    ∀ b pos t o sc, HX w fm kd bs b pos t o sc →
      VX w bs b pos t o ∧ (b = true → Admit fm kd bs pos) := by
  intro b pos t o sc h
  induction h with
  | start => exact ⟨VX.start, fun h => by simp at h⟩
  | ascii t o sc sc' h hh hascii ih =>
    exact ⟨VX.ascii t o ih.1 (head_admit hh).len hascii, fun h => by simp at h⟩
  | enter t o sc sc' h hh ih =>
    exact ⟨VX.enter t o ih.1 (head_admit hh).len, fun _ => head_admit hh⟩
  | call pos t o c p sc h ht hs ih =>
    exact ⟨VX.call pos t o c p ih.1 ht hs, ih.2⟩
  | leave pos t o sc h ht ih =>
    exact ⟨VX.leave pos t o ih.1 ht, fun h => by simp at h⟩
  | block t o c sc hw h hh h12 hc ih =>
    exact ⟨VX.block t o c ih.1 (head_admit hh).len h12 hc, fun h => by simp at h⟩

/-! ## Stores and loads in a block -/

/-- **UTF-16, a block the fixed margin `m` admitted**: a call storing
`s ≤ p + d` fits when `3 d ≤ m + 3` (9 for `d = 4`, 3 for `d = 2`). -/
theorem fixed_store16 {bs : List Nat} (hv : Valid8 bs) {m d pos t o c p s : Nat}
    (h : VX w16 bs true pos t o) (ht : t < pos + 52) (hx : XStep (bs.map w16) t c p)
    (hd : t + c + 1 ≤ pos + 64) (hloop : pos + 64 + m ≤ bs.length) (hm : 3 * d ≤ m + 3)
    (hs : s ≤ p + d) : o + s ≤ L (bs.map w16) := by
  obtain ⟨hL, hb⟩ := vx_after_call wok_w16 hv h ht hx
  obtain ⟨ks, hks, e16, -, eb⟩ := tail_expand hv hb
  have h3 := bytes_le_3u16 ks hks
  have hsplit := L_take_add_drop (t + c) (bs.map w16)
  rw [e16, L_expand16 ks hks] at hsplit
  omega

/-- **UTF-16, the stores of a 1-byte/2-byte block**: on valid input the fixed
margin 12 covers the eight stores. The first seven are paid by the next 8
bytes of the block. The last writes 8 units for bytes 56 to 63. If byte 63
ends the block's last character, those bytes hold 4 leading bytes, and the 12
bytes after the block give at least 4 units. If byte 63 is a lead byte, left
for the next block, bytes 56 to 62 may hold only 3, and the 13 bytes from 63
give at least 5. -/
theorem fixed_block16 {bs : List Nat} (hv : Valid8 bs) {t o i : Nat}
    (h : VX w16 bs false t t o) (hloop : t + 64 + 12 ≤ bs.length) (h12 : Block12.Is12 bs t)
    (hi : i < 8) : Block12.storeEnd (bs.map w16) t o i ≤ L (bs.map w16) := by
  have ho := (vx_inv wok_w16 hv _ _ _ _ h).1
  have hb := valid_lt256 hv
  have hsplit := L_take_add_drop t (bs.map w16)
  have hwin : ∀ n, cnt (((bs.map w16).drop t).take n) ≤ L (((bs.map w16).drop t).take n) :=
    fun n => cnt_le_L _
  have hle : ∀ n, L (((bs.map w16).drop t).take n) ≤ L ((bs.map w16).drop t) :=
    fun n => L_take_le _ _
  unfold Block12.storeEnd
  by_cases h7 : i < 7
  · have e1 := Block12.eight4 w16_contZero hb (by omega) h12.1 hi
    have e2 := Block12.eight4 w16_contZero hb (by omega) h12.1 (i := i + 1) (by omega)
    have a1 := Block12.cnt_win_add (bs.map w16) t (8 * i) 8
    have a2 := Block12.cnt_win_add (bs.map w16) t (8 * i + 8) 8
    rw [show t + 8 * (i + 1) = t + (8 * i + 8) by omega] at e2
    have := hwin (8 * i + 8 + 8)
    have := hle (8 * i + 8 + 8)
    omega
  · obtain rfl : i = 7 := by omega
    have hdd : ∀ n, L ((bs.map w16).drop t) =
        L (((bs.map w16).drop t).take n) + L ((bs.map w16).drop (t + n)) := fun n => by
      rw [← List.drop_drop]; exact L_take_add_drop n _
    by_cases h63 : bs.getD (t + 63) 0 < 0xC0
    · have hbd := (vx_inv wok_w16 hv _ _ _ _
        (VX.block t o 64 h (by omega) h12 (Or.inl ⟨rfl, h63⟩))).2.1
      obtain ⟨ks, hks, e16, -, eb⟩ := tail_expand hv hbd
      have h3 := bytes_le_3u16 ks hks
      have hs := hdd 64
      rw [e16, L_expand16 ks hks] at hs
      have e1 := Block12.eight4 w16_contZero hb (by omega) h12.1 hi
      have a1 := Block12.cnt_win_add (bs.map w16) t (8 * 7) 8
      have := hwin (8 * 7 + 8)
      simp only [show 8 * 7 + 8 = 64 by omega] at *
      omega
    · have hbd := (vx_inv wok_w16 hv _ _ _ _
        (VX.block t o 63 h (by omega) h12 (Or.inr ⟨rfl, by omega⟩))).2.1
      obtain ⟨ks, hks, e16, -, eb⟩ := tail_expand hv hbd
      have h3 := bytes_le_3u16 ks hks
      have hs := hdd 63
      rw [e16, L_expand16 ks hks] at hs
      have e1 : 3 ≤ cnt (((bs.map w16).drop (t + 8 * 7)).take 6) :=
        Block12.cnt_pairs (bs.map w16) (t + 8 * 7) 3 fun j hj => by
          have := Block12.noAdj_pairs w16_contZero hb (by omega) h12.1 (8 * 7 + j) (by omega)
          rwa [show t + (8 * 7 + j) = t + 8 * 7 + j by omega] at this
      have a1 := Block12.cnt_win_add (bs.map w16) t (8 * 7) 6
      have a2 := Block12.cnt_win_mono (bs.map w16) t (a := 8 * 7 + 6) (b := 63) (by omega)
      have := hwin 63
      omega

/-- **UTF-32, a block the fixed margin `m` admitted**: `4 d ≤ m + 4` (12 for
`d = 4`, 4 for `d = 2`). -/
theorem fixed_store32 {bs : List Nat} (hv : Valid8 bs) {m d pos t o c p s : Nat}
    (h : VX w01 bs true pos t o) (ht : t < pos + 52) (hx : XStep (bs.map w01) t c p)
    (hd : t + c + 1 ≤ pos + 64) (hloop : pos + 64 + m ≤ bs.length) (hm : 4 * d ≤ m + 4)
    (hs : s ≤ p + d) : o + s ≤ L (bs.map w01) := by
  obtain ⟨hL, hb⟩ := vx_after_call wok_w01 hv h ht hx
  obtain ⟨ks, hks, -, e32, eb⟩ := tail_expand hv hb
  have h4 := bytes_le_4u32 ks hks
  have hsplit := L_take_add_drop (t + c) (bs.map w01)
  rw [e32, L_expand32 ks hks] at hsplit
  omega

/-- The bound of `fixed_store16`/`fixed_store32` is the least on the bytes
after the call: `1 + m` bytes of 3-byte characters give `(1 + m) / 3` UTF-16
units (three for `m = 8`, one for `m = 2`), of 4-byte characters `(1 + m) / 4`
code points (three for `m = 11`, one for `m = 3`). Witnesses on inputs the
kernels reach are below. -/
theorem fixed16_tight :
    bytes [3, 3, 3] = 1 + 8 ∧ u16 [3, 3, 3] = 3 ∧ bytes [3] = 1 + 2 ∧ u16 [3] = 1 := by decide

theorem fixed32_tight :
    bytes [4, 4, 4] = 1 + 11 ∧ [4, 4, 4].length = 3 ∧ bytes [4] = 1 + 3 ∧ [4].length = 1 := by
  decide

/-- **UTF-16, a call in a block of the headers' loop.** -/
theorem hyb_store16 {bs : List Nat} (hv : Valid8 bs) {fm : Nat} {kd : Option Nat}
    {d pos t o c p s : Nat} {sc : Bool}
    (h : HX w16 fm kd bs true pos t o sc) (ht : t < pos + 52) (hx : XStep (bs.map w16) t c p)
    (hd : t + c + 1 ≤ pos + 64) (hm : 3 * d ≤ fm + 3) (hK : ∀ K, kd = some K → d ≤ K + 1)
    (hs : s ≤ p + d) : o + s ≤ L (bs.map w16) := by
  obtain ⟨hvx, ha⟩ := hx_vx _ _ _ _ _ h
  rcases ha rfl with hf | ⟨K, hk, hdyn⟩
  · exact fixed_store16 hv hvx ht hx hd hf hm hs
  · exact dyn_store wok_w16 hv hvx ht hx hd hdyn (hK K hk) hs

/-- **UTF-32, a call in a block of the headers' loop.** -/
theorem hyb_store32 {bs : List Nat} (hv : Valid8 bs) {fm : Nat} {kd : Option Nat}
    {d pos t o c p s : Nat} {sc : Bool}
    (h : HX w01 fm kd bs true pos t o sc) (ht : t < pos + 52) (hx : XStep (bs.map w01) t c p)
    (hd : t + c + 1 ≤ pos + 64) (hm : 4 * d ≤ fm + 4) (hK : ∀ K, kd = some K → d ≤ K + 1)
    (hs : s ≤ p + d) : o + s ≤ L (bs.map w01) := by
  obtain ⟨hvx, ha⟩ := hx_vx _ _ _ _ _ h
  rcases ha rfl with hf | ⟨K, hk, hdyn⟩
  · exact fixed_store32 hv hvx ht hx hd hf hm hs
  · exact dyn_store wok_w01 hv hvx ht hx hd hdyn (hK K hk) hs

/-- **Loads, on every byte string.** With `fm ≥ 3` and `K ≥ 2`, a block
either test admits loads inside the input: 64 bytes at `pos`
(src/generic/utf8_to_utf16/valid_utf8_to_utf16.h:24, :97;
src/generic/utf8_to_utf32/valid_utf8_to_utf32.h:21, :62) and 16 bytes at each
call `t < pos + 52`. -/
theorem hyb_load {fm : Nat} {kd : Option Nat} {pos t : Nat} {bs : List Nat} (hf : 3 ≤ fm)
    (hK : ∀ K, kd = some K → 2 ≤ K)
    (hb : ∀ b ∈ bs, b < 256) (ha : Admit fm kd bs pos) (ht : t < pos + 52) :
    pos + 64 ≤ bs.length ∧ t + 16 ≤ bs.length := by
  rcases ha with h | ⟨K, hk, h⟩
  · omega
  · exact dyn_load (hK K hk) hb h ht

/-! ## The headers' loop, end to end -/

/-- The stores of the headers' loop: a call (src/generic/utf8_to_utf16/valid_utf8_to_utf16.h:65,
:108; src/generic/utf8_to_utf32/valid_utf8_to_utf32.h:34, :73) storing
`s ≤ p + d` units; an ASCII block (src/generic/utf8_to_utf16/valid_utf8_to_utf16.h:25-28,
:98-101; src/generic/utf8_to_utf32/valid_utf8_to_utf32.h:22-25, :63-66); the
scalar tail on the rest (src/generic/utf8_to_utf16/valid_utf8_to_utf16.h:123-124,
src/generic/utf8_to_utf32/valid_utf8_to_utf32.h:88-89). -/
inductive HStore (w : Nat → Nat) (fm : Nat) (kd : Option Nat) (d : Nat)
    (tail : List Nat → Nat) (bs : List Nat) : Nat → Prop
  | call (pos t o c p s : Nat) (sc : Bool) (h : HX w fm kd bs true pos t o sc)
      (ht : t < pos + 52) (hx : XStep (bs.map w) t c p) (hd : t + c + 1 ≤ pos + 64)
      (hs : s ≤ p + d) : HStore w fm kd d tail bs (o + s)
  | ascii (t o : Nat) (sc sc' : Bool) (h : HX w fm kd bs false t t o sc)
      (hh : head fm kd bs t sc = some sc') (hascii : ∀ i, i < 64 → bs.getD (t + i) 0 < 0x80) :
      HStore w fm kd d tail bs (o + 64)
  | block (t o i : Nat) (sc : Bool) (hw : w = w16) (h : HX w fm kd bs false t t o sc)
      (hh : head fm kd bs t sc = some false) (h12 : Block12.Is12 bs t) (hi : i < 8) :
      HStore w fm kd d tail bs (Block12.storeEnd (bs.map w) t o i)
  | tailAscii (t o a : Nat) (sc : Bool) (h : HX w fm kd bs false t t o sc)
      (ha : t + a ≤ bs.length) (hascii : ∀ i, i < a → bs.getD (t + i) 0 < 0x80) :
      HStore w fm kd d tail bs (o + a)
  | tail (t o a : Nat) (sc : Bool) (h : HX w fm kd bs false t t o sc)
      (ha : t + a ≤ bs.length) (hascii : ∀ i, i < a → bs.getD (t + i) 0 < 0x80) :
      HStore w fm kd d tail bs (o + a + tail (bs.drop (t + a)))

/-- The ends of the input loads of the headers' loop: the block load at a
head that runs the block, and the 16-byte load of each call. -/
inductive HLoad (w : Nat → Nat) (fm : Nat) (kd : Option Nat) (bs : List Nat) : Nat → Prop
  | block (t o : Nat) (sc sc' : Bool) (h : HX w fm kd bs false t t o sc)
      (hh : head fm kd bs t sc = some sc') : HLoad w fm kd bs (t + 64)
  | call (pos t o : Nat) (sc : Bool) (h : HX w fm kd bs true pos t o sc)
      (ht : t < pos + 52) : HLoad w fm kd bs (t + 16)
  | block12 (t o : Nat) (sc : Bool) (hw : w = w16) (h : HX w fm kd bs false t t o sc)
      (hh : head fm kd bs t sc = some false) : HLoad w fm kd bs (t + 65)
  | tail8 (t o : Nat) (sc : Bool) (h : HX w fm kd bs false t t o sc)
      (h8 : 8 ≤ bs.length - t) : HLoad w fm kd bs (t + 8)
  | tailChunk (t o a : Nat) (sc : Bool) (h : HX w fm kd bs false t t o sc)
      (hc : t + a + 64 ≤ bs.length) : HLoad w fm kd bs (t + a + 64)
  | tailLast (t o : Nat) (sc : Bool) (h : HX w fm kd bs false t t o sc)
      (h64 : 64 ≤ bs.length) : HLoad w fm kd bs (bs.length - 64 + 64)

theorem hyb_loads {w : Nat → Nat} {fm : Nat} {kd : Option Nat} (hf : 3 ≤ fm)
    (hK : ∀ K, kd = some K → 2 ≤ K) {bs : List Nat}
    (hb : ∀ b ∈ bs, b < 256) (e : Nat) (h : HLoad w fm kd bs e) : e ≤ bs.length := by
  cases h with
  | block t o sc sc' h hh => exact (head_admit hh).len
  | call pos t o sc h ht => exact (hyb_load hf hK hb ((hx_vx _ _ _ _ _ h).2 rfl) ht).2
  | block12 t o sc hw h hh => have := head_fixed hh; omega
  | tail8 t o sc h h8 => omega
  | tailChunk t o a sc h hc => exact hc
  | tailLast t o sc h h64 => omega

/-- `convert_ascii_tail` (src/generic/utf8_to_utf16/valid_utf8_to_utf16.h:118-123,
src/generic/utf8_to_utf32/valid_utf8_to_utf32.h:81-86): after `a` ASCII bytes
the cursor is `L` of the bytes consumed. -/
theorem hyb_ascii_tail {w : Nat → Nat} (hw : WOK w) {bs : List Nat} (hv : Valid8 bs) {t o a : Nat}
    (h : VX w bs false t t o) (ha : t + a ≤ bs.length)
    (hascii : ∀ i, i < a → bs.getD (t + i) 0 < 0x80) : o + a = L ((bs.map w).take (t + a)) := by
  rw [L_take_add, L_ones (bs.map w) t a (fun i hi => by
    rw [getD_map w bs (t + i) (by omega), hw.2 _ (hascii i hi)]), ← (vx_inv hw hv _ _ _ _ h).1]

/-- Its last, backward, store starts inside the buffer and ends at `L`. -/
theorem hyb_tail_start {w : Nat → Nat} (hw : WOK w) {bs : List Nat} (hv : Valid8 bs) {t o a : Nat}
    (h : VX w bs false t t o) (ha : t + a ≤ bs.length)
    (hascii : ∀ i, i < a → bs.getD (t + i) 0 < 0x80) (h64 : 64 ≤ bs.length)
    (hp1 : bs.length - 64 < t + a)
    (hlast : ∀ i, bs.length - 64 ≤ i → i < bs.length → bs.getD i 0 < 0x80) :
    t + a - (bs.length - 64) ≤ o + a ∧
      o + a - (t + a - (bs.length - 64)) + 64 = L (bs.map w) := by
  have := tail_last (bs.map w) (t + a) (o + a) (hyb_ascii_tail hw hv h ha hascii)
    (by simpa using h64) (by simpa using hp1) (by simpa using ha)
    (fun i h1 h2 => by
      simp only [List.length_map] at h1 h2
      rw [getD_map w bs i h2]; exact hw.2 _ (hlast i h1 h2))
  simpa using this

theorem hyb_tail {w : Nat → Nat} (hw : WOK w) (tail : List Nat → Nat)
    (htail : ∀ ys, (∀ b ∈ ys, b < 256) → tail ys ≤ L (ys.map w))
    {bs : List Nat} (hv : Valid8 bs) {t o a : Nat} (h : VX w bs false t t o)
    (ha : t + a ≤ bs.length) (hascii : ∀ i, i < a → bs.getD (t + i) 0 < 0x80) :
    o + a + tail (bs.drop (t + a)) ≤ L (bs.map w) := by
  have hi := hyb_ascii_tail hw hv h ha hascii
  have ht := htail (bs.drop (t + a)) (fun b hb => valid_lt256 hv b (List.mem_of_mem_drop hb))
  rw [List.map_drop] at ht
  have := L_take_add_drop (t + a) (bs.map w)
  omega

theorem hyb_tail_ascii {w : Nat → Nat} (hw : WOK w) {bs : List Nat} (hv : Valid8 bs) {t o a : Nat}
    (h : VX w bs false t t o) (ha : t + a ≤ bs.length)
    (hascii : ∀ i, i < a → bs.getD (t + i) 0 < 0x80) : o + a ≤ L (bs.map w) := by
  rw [hyb_ascii_tail hw hv h ha hascii]; exact L_take_le _ _

theorem kd16_ok (a : Bool) : ∀ K, kd16 a = some K → d16 a ≤ K + 1 ∧ 2 ≤ K := by
  intro K h; cases a <;> simp [kd16] at h <;> subst h <;> decide

theorem kd32_ok (a : Bool) : ∀ K, kd32 a = some K → d32 a ≤ K + 1 ∧ 2 ≤ K := by
  intro K h; cases a <;> simp [kd32] at h <;> subst h <;> decide

/-- **`valid_utf8_to_utf16.h` on every target, end to end.** On valid UTF-8,
with the target's fixed margin (`f16`), extra block (`kd16`) and deficit
(`ValidDynamic.d16`), every store of the loop (the calls, the ASCII blocks,
the scalar `convert_valid` on the rest) ends inside `utf16_length_from_utf8`,
and every load inside the input. -/
theorem hyb_utf16_safe (arm64 : Bool) (f : Nat) {bs : List Nat} (hv : Valid8 bs) :
    (∀ s, HStore w16 f16 (kd16 arm64) (d16 arm64)
        (Scalar.run (fun ys => Scalar.u8valid ys 2) f) bs s → s ≤ L (bs.map w16)) ∧
    (∀ e, HLoad w16 f16 (kd16 arm64) bs e → e ≤ bs.length) := by
  refine ⟨fun s h => ?_, hyb_loads (by decide)
    (fun K hk => (kd16_ok arm64 K hk).2) (valid_lt256 hv)⟩
  cases h with
  | call pos t o c p s sc h ht hx hd hs =>
    exact hyb_store16 hv h ht hx hd (by cases arm64 <;> decide)
      (fun K hk => (kd16_ok arm64 K hk).1) hs
  | ascii t o sc sc' h hh hascii =>
    exact vx_ascii_store wok_w16 hv (hx_vx _ _ _ _ _ h).1 (head_admit hh).len hascii
  | block t o i sc hw h hh h12 hi =>
    exact fixed_block16 hv (hx_vx _ _ _ _ _ h).1 (head_fixed hh) h12 hi
  | tailAscii t o a sc h ha hascii =>
    exact hyb_tail_ascii wok_w16 hv (hx_vx _ _ _ _ _ h).1 ha hascii
  | tail t o a sc h ha hascii =>
    exact hyb_tail wok_w16 _ (fun ys hb => Scalar.valid8to16_le f ys hb) hv (hx_vx _ _ _ _ _ h).1
      ha hascii

/-- **`valid_utf8_to_utf32.h` on every target, end to end** (`f32`, `kd32`,
`d32`). -/
theorem hyb_utf32_safe (la : Bool) (f : Nat) {bs : List Nat} (hv : Valid8 bs) :
    (∀ s, HStore w01 (f32 la) (kd32 la) (d32 la)
        (Scalar.run (fun ys => Scalar.u8valid ys 1) f) bs s → s ≤ L (bs.map w01)) ∧
    (∀ e, HLoad w01 (f32 la) (kd32 la) bs e → e ≤ bs.length) := by
  refine ⟨fun s h => ?_, hyb_loads (by cases la <;> decide)
    (fun K hk => (kd32_ok la K hk).2) (valid_lt256 hv)⟩
  cases h with
  | call pos t o c p s sc h ht hx hd hs =>
    exact hyb_store32 hv h ht hx hd (by cases la <;> decide) (fun K hk => (kd32_ok la K hk).1) hs
  | ascii t o sc sc' h hh hascii =>
    exact vx_ascii_store wok_w01 hv (hx_vx _ _ _ _ _ h).1 (head_admit hh).len hascii
  | block t o i sc hw => exact absurd (congrFun hw 0xF0) (by decide)
  | tailAscii t o a sc h ha hascii =>
    exact hyb_tail_ascii wok_w01 hv (hx_vx _ _ _ _ _ h).1 ha hascii
  | tail t o a sc h ha hascii =>
    exact hyb_tail wok_w01 _ (fun ys hb => Scalar.valid8to32_le f ys hb) hv (hx_vx _ _ _ _ _ h).1
      ha hascii

/-- The constants: the UTF-16 fixed margin covers the calls (`3 d ≤ m + 3`;
what sets it is the block, `fix16_block`), the UTF-32 one is the least for its
deficit (`4 d ≤ m + 4`) and at least 3 (the loads), and the extra blocks use
the least `K` of `ValidDynamic`. -/
theorem constants :
    (∀ a, 3 * d16 a - 3 ≤ f16) ∧ (∀ a, f32 a = max (4 * d32 a - 4) 3) ∧
    (∀ a, kd16 a = some (k16 a)) ∧ (∀ a, kd32 a = some (k32 a)) := by
  refine ⟨fun a => ?_, fun a => ?_, fun a => ?_, fun a => ?_⟩ <;> cases a <;> decide

/-! ## One less fails, through the headers' loop

Each witness is valid UTF-8. With one constant lowered, `head` at the first
block runs the block at 0, whose calls (`runChain`, each an exact call
`XStep` below `pos + 52`) reach byte 51; the call there stores past `L` or
loads past the input. With the header's constants, `head` runs no block at
0 (neither the fixed test nor, where there is one, the extra block), so the
C++ hands the whole input to the scalar tail. -/

/-- A chain of calls `(consumed, produced)` from byte `t` in the block at
`pos`: each below `pos + 52` and exact. -/
def runChain (xs : List Nat) (pos t o : Nat) : List (Nat × Nat) → Option (Nat × Nat)
  | [] => some (t, o)
  | (c, p) :: r =>
    if t < pos + 52 ∧ 1 ≤ c ∧ xs.getD (t + c) 0 ≠ 0 ∧ p = L ((xs.drop t).take c) then
      runChain xs pos (t + c) (o + p) r
    else none

theorem hx_chain {w : Nat → Nat} {fm : Nat} {kd : Option Nat} {bs : List Nat} {pos : Nat}
    {sc : Bool} :
    ∀ (cs : List (Nat × Nat)) (t o t' o' : Nat), HX w fm kd bs true pos t o sc →
      runChain (bs.map w) pos t o cs = some (t', o') → HX w fm kd bs true pos t' o' sc := by
  intro cs
  induction cs with
  | nil => intro t o t' o' h hr; simp [runChain] at hr; obtain ⟨rfl, rfl⟩ := hr; exact h
  | cons cp r ih =>
    intro t o t' o' h hr
    obtain ⟨c, p⟩ := cp
    simp only [runChain] at hr
    split at hr
    · rename_i hc
      exact ih _ _ _ _ (HX.call pos t o c p sc h hc.1 ⟨hc.2.1, hc.2.2.1, hc.2.2.2⟩) hr
    · cases hr

/-- The block at 0, entered from the start. -/
theorem hx_enter {w : Nat → Nat} {fm : Nat} {kd : Option Nat} {bs : List Nat} {sc : Bool}
    (hh : head fm kd bs 0 false = some sc) : HX w fm kd bs true 0 0 0 sc :=
  HX.enter 0 0 false sc HX.start hh

/-- The calls of `lvTight` up to byte 51 (`ValidDynamic.lv_calls`). -/
def lvChain : List (Nat × Nat) := [(12, 12), (12, 12), (12, 6), (7, 6), (8, 6)]
/-- The calls of `la924b` up to byte 51 (`ValidDynamic.utf16_la_K2`). -/
def laChain : List (Nat × Nat) := [(16, 16), (16, 16), (12, 4), (7, 4)]
/-- The calls of `laRead` up to byte 51 (`ValidDynamic.read_K1`). -/
def rdChain : List (Nat × Nat) := [(16, 16), (16, 16), (12, 6), (7, 6)]

/-- 55 ASCII bytes, four `é`, four U+3042 (`E3 81 82`): 75 bytes. -/
def v16fix : List Nat :=
  List.replicate 55 0x41 ++ (List.replicate 4 [0xC3, 0xA9]).flatten ++
    (List.replicate 4 [0xE3, 0x81, 0x82]).flatten

/-- `lvTight` with its last 4 bytes replaced by three U+1F600
(`F0 9F 98 80`): 75 bytes (the input of the former `ValidTight`). -/
def v32fix : List Nat := lvTight.take 63 ++ (List.replicate 3 [0xF0, 0x9F, 0x98, 0x80]).flatten

/-- 32 ASCII bytes, seven `é`, 5 ASCII bytes, six `é`, one U+1F600: 67 bytes. -/
def la32fix : List Nat :=
  List.replicate 32 0x41 ++ (List.replicate 7 [0xC3, 0xA9]).flatten ++ List.replicate 5 0x41 ++
    (List.replicate 6 [0xC3, 0xA9]).flatten ++ [0xF0, 0x9F, 0x98, 0x80]

/-- **UTF-16, every generic target: fixed margin 11 overflows.** On `v16fix`
(hex: `41`×55, `C3 A9`×4, `E3 81 82`×4; 75 bytes) the fixed test with 11 runs
the block at 0, a block of 1-byte and 2-byte characters whose byte 63 is a
lead byte. Its last store starts after 56 units, the leading bytes of the
first 56 bytes, and ends at 64, one past `L = 63`: bytes 56 to 62 hold three
leading bytes and the 12 bytes from 63 are four characters. With the header's
12 the loop does not run it. -/
theorem fix16_block (d : Nat) (tail : List Nat → Nat) (kd : Option Nat) :
    let bs := v16fix
    let xs := bs.map w16
    Valid8 bs ∧ bs.length = 75 ∧ 0xC0 ≤ bs.getD (0 + 63) 0 ∧
      head 11 kd bs 0 false = some false ∧ ¬ (0 + 64 + f16 ≤ bs.length) ∧
      HStore w16 11 kd d tail bs (L xs + 1) := by
  intro bs xs
  have hh : head 11 kd bs 0 false = some false := by
    unfold head; rw [ite_eq_right (by decide), ite_eq_left (by decide)]
  refine ⟨by unfold Valid8; decide +kernel, by decide, by decide, hh, by decide, ?_⟩
  have hL : Block12.storeEnd xs 0 0 7 = L xs + 1 := by decide
  rw [← hL]
  exact HStore.block 0 0 7 false rfl HX.start hh
    ⟨show ∀ i, i < 63 → _ by decide +kernel, by decide⟩ (by decide)

/-- **UTF-16, westmere, haswell, ppc64: `K = 2` in the extra block
overflows**, on `ValidDynamic`'s `lvTight` (67 bytes). The fixed 12 runs no
block (`76 > 67`); with `K = 2` the extra block runs (`64 + 3 ≤ 67`,
dynamic margin 3). With the header's `K = 3` it does not (`68 > 67`). Same
calls and store as `ValidDynamic.utf16_x86_K2`. -/
theorem k16_x86 (tail : List Nat → Nat) :
    let bs := lvTight
    let xs := bs.map w16
    head 12 (some 2) bs 0 false = some true ∧ head 12 (some 3) bs 0 false = none ∧
      HX w16 12 (some 2) bs true 0 51 42 true ∧ HStore w16 12 (some 2) 4 tail bs (L xs + 1) := by
  intro bs xs
  have hh : head 12 (some 2) bs 0 false = some true := by decide
  have h : HX w16 12 (some 2) bs true 0 51 42 true :=
    hx_chain lvChain 0 0 51 42 (hx_enter hh) (by decide)
  have hL : 42 + 16 = L xs + 1 := by decide
  refine ⟨hh, by decide, h, ?_⟩
  rw [← hL]
  exact HStore.call 0 51 42 12 12 16 true h (by decide) (by unfold XStep; decide) (by decide)
    (by decide)

/-- **UTF-32, westmere, haswell, ppc64, arm64: fixed margin 11 overflows.**
On `v32fix` (hex: `41`×24, `C3 A9`×7, `41`×5, `C3 A9`×2, `41`×16,
`F0 9F 98 80`×3; 75 bytes) the fixed test with 11 runs the block at 0; with
the header's 12 no block runs, the extra block included (dynamic margin
13). At 51 the kernel stores 16 units for 12
(src/westmere/sse_convert_utf8_to_utf32.cpp:24-35,
src/arm64/arm_convert_utf8_to_utf32.cpp:23-30), ending at 58, one past
`L = 57`. -/
theorem fix32_x86 (tail : List Nat → Nat) :
    let bs := v32fix
    let xs := bs.map w01
    Valid8 bs ∧ bs.length = 75 ∧ emask xs 51 12 = 0xFFF ∧
      head 11 (some 3) bs 0 false = some false ∧ head 12 (some 3) bs 0 false = none ∧
      ¬ (0 + 64 + safetyMargin 3 bs ≤ bs.length) ∧
      HX w01 11 (some 3) bs true 0 51 42 false ∧ HStore w01 11 (some 3) 4 tail bs (L xs + 1) := by
  intro bs xs
  have hh : head 11 (some 3) bs 0 false = some false := by decide
  have h : HX w01 11 (some 3) bs true 0 51 42 false :=
    hx_chain lvChain 0 0 51 42 (hx_enter hh) (by decide)
  have hL : 42 + 16 = L xs + 1 := by decide
  refine ⟨by unfold Valid8; decide +kernel, by decide, by decide, hh, by decide, by decide, h, ?_⟩
  rw [← hL]
  exact HStore.call 0 51 42 12 12 16 false h (by decide) (by unfold XStep; decide) (by decide)
    (by decide)

/-- **UTF-32, westmere, haswell, ppc64, arm64: `K = 2` in the extra block
overflows**, on `lvTight`: the fixed 12 runs no block (`76 > 67`), the extra
block with `K = 2` runs (dynamic margin 3); with `K = 3` it does not. -/
theorem k32_x86 (tail : List Nat → Nat) :
    let bs := lvTight
    let xs := bs.map w01
    head 12 (some 2) bs 0 false = some true ∧ head 12 (some 3) bs 0 false = none ∧
      HX w01 12 (some 2) bs true 0 51 42 true ∧ HStore w01 12 (some 2) 4 tail bs (L xs + 1) := by
  intro bs xs
  have hh : head 12 (some 2) bs 0 false = some true := by decide
  have h : HX w01 12 (some 2) bs true 0 51 42 true :=
    hx_chain lvChain 0 0 51 42 (hx_enter hh) (by decide)
  have hL : 42 + 16 = L xs + 1 := by decide
  refine ⟨hh, by decide, h, ?_⟩
  rw [← hL]
  exact HStore.call 0 51 42 12 12 16 true h (by decide) (by unfold XStep; decide) (by decide)
    (by decide)

/-- **UTF-16, lsx and lasx: `K = 2` in the extra block overflows**, on
`la924b` (68 bytes): the fixed 12 runs no block (`76 > 68`), the extra block
with `K = 2` runs (dynamic margin 3); with `K = 3` the scan gives 6 and it
does not. -/
theorem k16_la (tail : List Nat → Nat) :
    let bs := la924b
    let xs := bs.map w16
    head 12 (some 2) bs 0 false = some true ∧ head 12 (some 3) bs 0 false = none ∧
      HX w16 12 (some 2) bs true 0 51 40 true ∧ HStore w16 12 (some 2) 4 tail bs (L xs + 1) := by
  intro bs xs
  have hh : head 12 (some 2) bs 0 false = some true := by decide
  have h : HX w16 12 (some 2) bs true 0 51 40 true :=
    hx_chain laChain 0 0 51 40 (hx_enter hh) (by decide)
  have hL : 40 + 8 = L xs + 1 := by decide
  refine ⟨hh, by decide, h, ?_⟩
  rw [← hL]
  exact HStore.call 0 51 40 12 4 8 true h (by decide) (by unfold XStep; decide) (by decide)
    (by decide)

/-- The row of mask `0x57E` (one `é`, five ASCII bytes): six characters, 7
bytes. -/
theorem row_57E : Tables.bigIdx[0x57E]! = 32 ∧ Tables.bigConsumed[0x57E]! = 7 := by decide +kernel

/-- **UTF-32, lsx and lasx: fixed margin 3 overflows.** On `la32fix` (hex: `41`×32, `C3 A9`×7, `41`×5, `C3 A9`×6,
`F0 9F 98 80`; 67 bytes) the fixed 3 runs the block at 0; the header's 4
does not, nor does its extra block (`K = 2` reaches back 7 bytes). The calls of src/lsx/lsx_convert_utf8_to_utf32.cpp and
src/lasx/lasx_convert_utf8_to_utf32.cpp: 16 ASCII bytes at 0 and 16, the
`0xaaa` path at 32 (12 bytes, 6 units), the row of mask `0x57E` at 44 (7
bytes, 6 units, `row_57E`), so 44 units at 51. There the mask is `0xaaa`
again: 8 units stored for 6 (src/lsx/lsx_convert_utf8_to_utf32.cpp:44-55),
ending at 52, one past `L = 51`: the 4 bytes after the call are one
character. -/
theorem fix32_la (tail : List Nat → Nat) :
    let bs := la32fix
    let xs := bs.map w01
    Valid8 bs ∧ bs.length = 67 ∧ emask xs 32 12 = 0xAAA ∧ emask xs 44 12 = 0x57E ∧
      emask xs 51 12 = 0xAAA ∧
      head 3 (some 2) bs 0 false = some false ∧ head 4 (some 2) bs 0 false = none ∧
      HX w01 3 (some 2) bs true 0 51 44 false ∧ HStore w01 3 (some 2) 2 tail bs (L xs + 1) := by
  intro bs xs
  have hh : head 3 (some 2) bs 0 false = some false := by decide
  have h : HX w01 3 (some 2) bs true 0 51 44 false := hx_chain rdChain 0 0 51 44 (hx_enter hh) (by decide)
  have hL : 44 + 8 = L xs + 1 := by decide
  refine ⟨by unfold Valid8; decide +kernel, by decide, by decide, by decide, by decide, hh,
    by decide, h, ?_⟩
  rw [← hL]
  exact HStore.call 0 51 44 12 6 8 false h (by decide) (by unfold XStep; decide) (by decide)
    (by decide)

/-- **arm64 UTF-16: `K = 1` in the extra block loads past the input.** On
`ValidLatin1.laRead` (hex: `41`×32, `C3 A9`×7, `41`×20; 66 bytes) the fixed 12
runs no block, `K = 1` admits the extra block at 0, the calls of
`ValidDynamic.read_K1` reach 51, and the call there loads bytes 51 to 66
(src/arm64/arm_convert_utf8_to_utf16.cpp:46); with the header's `K = 2` no
block runs. -/
theorem k16_arm_read :
    let bs := laRead
    head 12 (some 1) bs 0 false = some true ∧ head 12 (some 2) bs 0 false = none ∧
      HLoad w16 12 (some 1) bs (bs.length + 1) := by
  intro bs
  have h1 : head 12 (some 1) bs 0 false = some true := by decide
  have hl : bs.length + 1 = 51 + 16 := by decide
  refine ⟨h1, by decide, ?_⟩
  rw [hl]
  exact HLoad.call 0 51 44 true (hx_chain rdChain 0 0 51 44 (hx_enter h1) (by decide)) (by decide)

/-- **UTF-32, lsx and lasx: `K = 1` in the extra block loads past the
input.** On `ValidLatin1.laRead` (hex: `41`×32, `C3 A9`×7, `41`×20; 66
bytes) the fixed 4 runs no block, `K = 1` admits the extra block at 0
(`64 + 1 + 1 ≤ 66`), the calls of `ValidDynamic.read_K1` reach 51, and the
call there loads bytes 51 to 66 (src/lsx/lsx_convert_utf8_to_utf32.cpp:13);
with the header's `K = 2` no block runs. -/
theorem k32_la_read :
    let bs := laRead
    head 4 (some 1) bs 0 false = some true ∧ head 4 (some 2) bs 0 false = none ∧
      HLoad w01 4 (some 1) bs (bs.length + 1) := by
  intro bs
  have h1 : head 4 (some 1) bs 0 false = some true := by decide
  have hl : bs.length + 1 = 51 + 16 := by decide
  refine ⟨h1, by decide, ?_⟩
  rw [hl]
  exact HLoad.call 0 51 44 true (hx_chain rdChain 0 0 51 44 (hx_enter h1) (by decide)) (by decide)

end SafetyMargins.ValidHybrid
