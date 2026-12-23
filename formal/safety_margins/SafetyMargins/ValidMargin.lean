import SafetyMargins.ValidExact
import SafetyMargins.ValidLatin1
import SafetyMargins.Scalar
/-
`valid_utf8_to_utf16.h` and `valid_utf8_to_utf32.h` (`convert_valid`), on the
input their contract allows (valid UTF-8, `ValidExact.Valid8`): a loop on a
fixed margin, then the ASCII tail and the scalar tail.

The loop (src/generic/utf8_to_utf16/valid_utf8_to_utf16.h:21-75,
src/generic/utf8_to_utf32/valid_utf8_to_utf32.h:20-40) runs a block while
`pos + 64 + safety_margin <= size`, with `safety_margin` 12 for UTF-16
(src/generic/utf8_to_utf16/valid_utf8_to_utf16.h:20) and 12 for UTF-32 (4 on lsx and lasx,
src/generic/utf8_to_utf32/valid_utf8_to_utf32.h:15-19).

* **The loop (`HX`).** `ValidExact.VX` with that test at every block head.
  `hx_vx`: every state of `HX` is a state of `VX`, and a block it runs passed
  the test.
* **Stores.** The bytes after a call (which ends by `pos + 63`) are at least
  `1 + m` bytes of complete characters (`ValidExact.tail_expand`). A character
  of at most 4 bytes gives one unit, one of at most 3 bytes one UTF-16 unit,
  so a deficit `d` fits when `3 d ≤ m + 3` (UTF-16, `fixed_store16`) or
  `4 d ≤ m + 4` (UTF-32, `fixed_store32`): 9 and 3 for deficits 4 and 2 in
  UTF-16, 12 and 4 in UTF-32. The last store of a 1-byte/2-byte block needs 12
  (`fixed_block16`), which sets the UTF-16 margin on every target.
* **Loads.** The margins are at least 3, so the 64-byte block load and the
  16-byte loads of the calls at `t < pos + 52` stay in the input
  (`valid_loads`).
* **End to end (`valid_utf16_safe`, `valid_utf32_safe`).** On valid input,
  every store (`HStore`: the calls, the blocks, the ASCII tail, the scalar
  tail, `Scalar.valid8to16_le`, `Scalar.valid8to32_le`) ends inside `L` and
  every load (`HLoad`) inside the input, with each target's constants.
* **One less fails, on valid inputs, through `HX`**: `fix16_block` (UTF-16
  margin 11, every target), `fix32_x86` (UTF-32 margin 11, westmere, haswell,
  ppc64, arm64), `fix32_la` (UTF-32 margin 3, lsx and lasx).

Read from the C++, as in `ValidExact`: per path, the deficit `s ≤ p + d`; that
a call ends by `pos + 63`; the paths the kernels take in the witnesses. The
arithmetic minima of the margins are `fixed16_tight` and `fixed32_tight`.
-/
namespace SafetyMargins.ValidMargin
open SafetyMargins SafetyMargins.Utf8 SafetyMargins.Validator SafetyMargins.Exact
  SafetyMargins.ValidExact SafetyMargins.ValidLatin1

/-! ## The loop -/

/-- `safety_margin` (src/generic/utf8_to_utf16/valid_utf8_to_utf16.h:20): 12
on every target, set by the 1-byte/2-byte blocks (`fixed_block16`,
`fix16_block`); the 12-byte loop needs `3 d - 3`: 9, or 3 on arm64. -/
def f16 : Nat := 12

/-- `safety_margin` (src/generic/utf8_to_utf32/valid_utf8_to_utf32.h:15-19):
4 on lsx and lasx, 12 elsewhere. -/
def f32 (la : Bool) : Nat := if la then 4 else 12

/-- The deficit of the UTF-16 calls on valid input: 2 on arm64
(`0xaaa`, `idx < 64`: 8 stored, 6 produced; `0x888` is exact on valid input,
`vx_888`), 4 elsewhere (`0xfff`: 16 for 12; `0x924`, `idx < 145`: 8 for 4). -/
def d16 (arm64 : Bool) : Nat := if arm64 then 2 else 4

/-- The deficit of the UTF-32 calls on valid input: 2 on lsx and lasx
(`0xaaa`, `idx < 64`: 8 stored, 6 produced), 4 elsewhere (`0xfff`: 16 for 12). -/
def d32 (la : Bool) : Nat := if la then 2 else 4

/-- `ValidExact.VX` with the loop test of the headers at each block head,
for the margin `fm`. -/
inductive HX (w : Nat → Nat) (fm : Nat) (bs : List Nat) : Bool → Nat → Nat → Nat → Prop
  | start : HX w fm bs false 0 0 0
  /-- `in.is_ascii()` (src/generic/utf8_to_utf16/valid_utf8_to_utf16.h:25-28). -/
  | ascii (t o : Nat) (h : HX w fm bs false t t o) (hh : t + 64 + fm ≤ bs.length)
      (hascii : ∀ i, i < 64 → bs.getD (t + i) 0 < 0x80) :
      HX w fm bs false (t + 64) (t + 64) (o + 64)
  /-- The slow path (:29-74). -/
  | enter (t o : Nat) (h : HX w fm bs false t t o) (hh : t + 64 + fm ≤ bs.length) :
      HX w fm bs true t t o
  /-- `while (pos < max_starting_point)` (:51-69), one call. -/
  | call (pos t o c p : Nat) (h : HX w fm bs true pos t o)
      (ht : t < pos + 52) (hs : XStep (bs.map w) t c p) : HX w fm bs true pos (t + c) (o + p)
  | leave (pos t o : Nat) (h : HX w fm bs true pos t o) (ht : pos + 52 ≤ t) :
      HX w fm bs false t t o
  /-- A block with only 1-byte and 2-byte characters
  (src/generic/utf8_to_utf16/valid_utf8_to_utf16.h:37-41): UTF-16 only. -/
  | block (t o c : Nat) (hw : w = w16) (h : HX w fm bs false t t o)
      (hh : t + 64 + fm ≤ bs.length) (h12 : Block12.Is12 bs t) (hc : Block12.Cons bs t c) :
      HX w fm bs false (t + c) (t + c) (o + L (((bs.map w).drop t).take c))

/-- **Every state of the headers' loop is a state of `VX`**, and the block it
runs passed the loop test. -/
theorem hx_vx {w : Nat → Nat} {fm : Nat} {bs : List Nat} :
    ∀ b pos t o, HX w fm bs b pos t o →
      VX w bs b pos t o ∧ (b = true → pos + 64 + fm ≤ bs.length) := by
  intro b pos t o h
  induction h with
  | start => exact ⟨VX.start, fun h => by simp at h⟩
  | ascii t o h hh hascii ih =>
    exact ⟨VX.ascii t o ih.1 (by omega) hascii, fun h => by simp at h⟩
  | enter t o h hh ih => exact ⟨VX.enter t o ih.1 (by omega), fun _ => hh⟩
  | call pos t o c p h ht hs ih => exact ⟨VX.call pos t o c p ih.1 ht hs, ih.2⟩
  | leave pos t o h ht ih => exact ⟨VX.leave pos t o ih.1 ht, fun h => by simp at h⟩
  | block t o c hw h hh h12 hc ih =>
    exact ⟨VX.block t o c ih.1 (by omega) h12 hc, fun h => by simp at h⟩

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

/-! ## The headers' loop, end to end -/

/-- The stores of the headers' loop: a call (src/generic/utf8_to_utf16/valid_utf8_to_utf16.h:65;
src/generic/utf8_to_utf32/valid_utf8_to_utf32.h:34) storing `s ≤ p + d` units; an
ASCII block (src/generic/utf8_to_utf16/valid_utf8_to_utf16.h:25-28;
src/generic/utf8_to_utf32/valid_utf8_to_utf32.h:22-25); a 1-byte/2-byte block; the
ASCII tail and the scalar tail on the rest
(src/generic/utf8_to_utf16/valid_utf8_to_utf16.h:76-84,
src/generic/utf8_to_utf32/valid_utf8_to_utf32.h:41-49). -/
inductive HStore (w : Nat → Nat) (fm d : Nat) (tail : List Nat → Nat) (bs : List Nat) :
    Nat → Prop
  | call (pos t o c p s : Nat) (h : HX w fm bs true pos t o)
      (ht : t < pos + 52) (hx : XStep (bs.map w) t c p) (hd : t + c + 1 ≤ pos + 64)
      (hs : s ≤ p + d) : HStore w fm d tail bs (o + s)
  | ascii (t o : Nat) (h : HX w fm bs false t t o) (hh : t + 64 + fm ≤ bs.length)
      (hascii : ∀ i, i < 64 → bs.getD (t + i) 0 < 0x80) : HStore w fm d tail bs (o + 64)
  | block (t o i : Nat) (hw : w = w16) (h : HX w fm bs false t t o)
      (hh : t + 64 + fm ≤ bs.length) (h12 : Block12.Is12 bs t) (hi : i < 8) :
      HStore w fm d tail bs (Block12.storeEnd (bs.map w) t o i)
  | tailAscii (t o a : Nat) (h : HX w fm bs false t t o)
      (ha : t + a ≤ bs.length) (hascii : ∀ i, i < a → bs.getD (t + i) 0 < 0x80) :
      HStore w fm d tail bs (o + a)
  | tail (t o a : Nat) (h : HX w fm bs false t t o)
      (ha : t + a ≤ bs.length) (hascii : ∀ i, i < a → bs.getD (t + i) 0 < 0x80) :
      HStore w fm d tail bs (o + a + tail (bs.drop (t + a)))

/-- The ends of the input loads: the block load, the 16-byte load of each
call, the loads of a 1-byte/2-byte block and those of `convert_ascii_tail`. -/
inductive HLoad (w : Nat → Nat) (fm : Nat) (bs : List Nat) : Nat → Prop
  | block (t o : Nat) (h : HX w fm bs false t t o) (hh : t + 64 + fm ≤ bs.length) :
      HLoad w fm bs (t + 64)
  | call (pos t o : Nat) (h : HX w fm bs true pos t o) (ht : t < pos + 52) :
      HLoad w fm bs (t + 16)
  | block12 (t o : Nat) (hw : w = w16) (h : HX w fm bs false t t o)
      (hh : t + 64 + fm ≤ bs.length) : HLoad w fm bs (t + 65)
  | tail8 (t o : Nat) (h : HX w fm bs false t t o) (h8 : 8 ≤ bs.length - t) :
      HLoad w fm bs (t + 8)
  | tailChunk (t o a : Nat) (h : HX w fm bs false t t o) (hc : t + a + 64 ≤ bs.length) :
      HLoad w fm bs (t + a + 64)
  | tailLast (t o : Nat) (h : HX w fm bs false t t o) (h64 : 64 ≤ bs.length) :
      HLoad w fm bs (bs.length - 64 + 64)

/-- **Loads, on every byte string**, for any margin of at least 3. -/
theorem valid_loads {w : Nat → Nat} {fm : Nat} (hf : 3 ≤ fm) {bs : List Nat} (e : Nat)
    (h : HLoad w fm bs e) : e ≤ bs.length := by
  cases h with
  | call pos t o h ht => have := (hx_vx _ _ _ _ h).2 rfl; omega
  | _ => omega

/-- `convert_ascii_tail` (src/generic/utf8_to_utf16/valid_utf8_to_utf16.h:76-82,
src/generic/utf8_to_utf32/valid_utf8_to_utf32.h:41-47): after `a` ASCII bytes
the cursor is `L` of the bytes consumed. -/
theorem valid_ascii_tail {w : Nat → Nat} (hw : WOK w) {bs : List Nat} (hv : Valid8 bs) {t o a : Nat}
    (h : VX w bs false t t o) (ha : t + a ≤ bs.length)
    (hascii : ∀ i, i < a → bs.getD (t + i) 0 < 0x80) : o + a = L ((bs.map w).take (t + a)) := by
  rw [L_take_add, L_ones (bs.map w) t a (fun i hi => by
    rw [getD_map w bs (t + i) (by omega), hw.2 _ (hascii i hi)]), ← (vx_inv hw hv _ _ _ _ h).1]

/-- Its last, backward, store starts inside the buffer and ends at `L`. -/
theorem valid_tail_start {w : Nat → Nat} (hw : WOK w) {bs : List Nat} (hv : Valid8 bs) {t o a : Nat}
    (h : VX w bs false t t o) (ha : t + a ≤ bs.length)
    (hascii : ∀ i, i < a → bs.getD (t + i) 0 < 0x80) (h64 : 64 ≤ bs.length)
    (hp1 : bs.length - 64 < t + a)
    (hlast : ∀ i, bs.length - 64 ≤ i → i < bs.length → bs.getD i 0 < 0x80) :
    t + a - (bs.length - 64) ≤ o + a ∧
      o + a - (t + a - (bs.length - 64)) + 64 = L (bs.map w) := by
  have := tail_last (bs.map w) (t + a) (o + a) (valid_ascii_tail hw hv h ha hascii)
    (by simpa using h64) (by simpa using hp1) (by simpa using ha)
    (fun i h1 h2 => by
      simp only [List.length_map] at h1 h2
      rw [getD_map w bs i h2]; exact hw.2 _ (hlast i h1 h2))
  simpa using this

theorem valid_tail {w : Nat → Nat} (hw : WOK w) (tail : List Nat → Nat)
    (htail : ∀ ys, (∀ b ∈ ys, b < 256) → tail ys ≤ L (ys.map w))
    {bs : List Nat} (hv : Valid8 bs) {t o a : Nat} (h : VX w bs false t t o)
    (ha : t + a ≤ bs.length) (hascii : ∀ i, i < a → bs.getD (t + i) 0 < 0x80) :
    o + a + tail (bs.drop (t + a)) ≤ L (bs.map w) := by
  have hi := valid_ascii_tail hw hv h ha hascii
  have ht := htail (bs.drop (t + a)) (fun b hb => valid_lt256 hv b (List.mem_of_mem_drop hb))
  rw [List.map_drop] at ht
  have := L_take_add_drop (t + a) (bs.map w)
  omega

theorem valid_tail_ascii {w : Nat → Nat} (hw : WOK w) {bs : List Nat} (hv : Valid8 bs) {t o a : Nat}
    (h : VX w bs false t t o) (ha : t + a ≤ bs.length)
    (hascii : ∀ i, i < a → bs.getD (t + i) 0 < 0x80) : o + a ≤ L (bs.map w) := by
  rw [valid_ascii_tail hw hv h ha hascii]; exact L_take_le _ _

/-- **`convert_valid` to UTF-16 on every target, end to end.** On valid UTF-8,
with the margin `f16` and the target's deficit `d16`, every store (the calls,
the blocks, the ASCII tail, the scalar `convert_valid` on the rest) ends
inside `utf16_length_from_utf8`, and every load inside the input. -/
theorem valid_utf16_safe (arm64 : Bool) (f : Nat) {bs : List Nat} (hv : Valid8 bs) :
    (∀ s, HStore w16 f16 (d16 arm64) (Scalar.run (fun ys => Scalar.u8valid ys 2) f) bs s →
      s ≤ L (bs.map w16)) ∧
    (∀ e, HLoad w16 f16 bs e → e ≤ bs.length) := by
  refine ⟨fun s h => ?_, valid_loads (by decide)⟩
  cases h with
  | call pos t o c p s h ht hx hd hs =>
    have hl := hx_vx _ _ _ _ h
    exact fixed_store16 hv hl.1 ht hx hd (hl.2 rfl) (by cases arm64 <;> decide) hs
  | ascii t o h hh hascii =>
    exact vx_ascii_store wok_w16 hv (hx_vx _ _ _ _ h).1 (by omega) hascii
  | block t o i hw h hh h12 hi => exact fixed_block16 hv (hx_vx _ _ _ _ h).1 hh h12 hi
  | tailAscii t o a h ha hascii => exact valid_tail_ascii wok_w16 hv (hx_vx _ _ _ _ h).1 ha hascii
  | tail t o a h ha hascii =>
    exact valid_tail wok_w16 _ (fun ys hb => Scalar.valid8to16_le f ys hb) hv (hx_vx _ _ _ _ h).1
      ha hascii

/-- **`convert_valid` to UTF-32 on every target, end to end** (`f32`, `d32`). -/
theorem valid_utf32_safe (la : Bool) (f : Nat) {bs : List Nat} (hv : Valid8 bs) :
    (∀ s, HStore w01 (f32 la) (d32 la) (Scalar.run (fun ys => Scalar.u8valid ys 1) f) bs s →
      s ≤ L (bs.map w01)) ∧
    (∀ e, HLoad w01 (f32 la) bs e → e ≤ bs.length) := by
  refine ⟨fun s h => ?_, valid_loads (by cases la <;> decide)⟩
  cases h with
  | call pos t o c p s h ht hx hd hs =>
    have hl := hx_vx _ _ _ _ h
    exact fixed_store32 hv hl.1 ht hx hd (hl.2 rfl) (by cases la <;> decide) hs
  | ascii t o h hh hascii =>
    exact vx_ascii_store wok_w01 hv (hx_vx _ _ _ _ h).1 (by omega) hascii
  | block t o i hw => exact absurd (congrFun hw 0xF0) (by decide)
  | tailAscii t o a h ha hascii => exact valid_tail_ascii wok_w01 hv (hx_vx _ _ _ _ h).1 ha hascii
  | tail t o a h ha hascii =>
    exact valid_tail wok_w01 _ (fun ys hb => Scalar.valid8to32_le f ys hb) hv (hx_vx _ _ _ _ h).1
      ha hascii

/-- The constants: the UTF-16 margin covers the calls (`3 d ≤ m + 3`; what
sets it is the block, `fix16_block`); the UTF-32 one is the least for its
deficit (`4 d ≤ m + 4`) and at least 3 (the loads). -/
theorem constants :
    (∀ a, 3 * d16 a - 3 ≤ f16) ∧ (∀ a, f32 a = max (4 * d32 a - 4) 3) := by
  refine ⟨fun a => ?_, fun a => ?_⟩ <;> cases a <;> decide

/-! ## One less fails, through the headers' loop

Each witness is valid UTF-8. With the margin lowered by one, the loop runs
the block at 0, and a store in it ends past `L`. With the header's margin it
does not run it, and the input goes to the tails. -/

/-- A chain of calls `(consumed, produced)` from byte `t` in the block at
`pos`: each below `pos + 52` and exact. -/
def runChain (xs : List Nat) (pos t o : Nat) : List (Nat × Nat) → Option (Nat × Nat)
  | [] => some (t, o)
  | (c, p) :: r =>
    if t < pos + 52 ∧ 1 ≤ c ∧ xs.getD (t + c) 0 ≠ 0 ∧ p = L ((xs.drop t).take c) then
      runChain xs pos (t + c) (o + p) r
    else none

theorem hx_chain {w : Nat → Nat} {fm : Nat} {bs : List Nat} {pos : Nat} :
    ∀ (cs : List (Nat × Nat)) (t o t' o' : Nat), HX w fm bs true pos t o →
      runChain (bs.map w) pos t o cs = some (t', o') → HX w fm bs true pos t' o' := by
  intro cs
  induction cs with
  | nil => intro t o t' o' h hr; simp [runChain] at hr; obtain ⟨rfl, rfl⟩ := hr; exact h
  | cons cp r ih =>
    intro t o t' o' h hr
    obtain ⟨c, p⟩ := cp
    simp only [runChain] at hr
    split at hr
    · rename_i hc
      exact ih _ _ _ _ (HX.call pos t o c p h hc.1 ⟨hc.2.1, hc.2.2.1, hc.2.2.2⟩) hr
    · cases hr

/-- The calls of `v32fix` up to byte 51: two calls on 12 ASCII bytes
each, then rows of 12, 7 and 8 bytes (`TableFacts.lv_rows`). -/
def lvChain : List (Nat × Nat) := [(12, 12), (12, 12), (12, 6), (7, 6), (8, 6)]
/-- The calls of `la32fix` up to byte 51. -/
def rdChain : List (Nat × Nat) := [(16, 16), (16, 16), (12, 6), (7, 6)]

/-- 55 ASCII bytes, four `é`, four U+3042 (`E3 81 82`): 75 bytes. -/
def v16fix : List Nat :=
  List.replicate 55 0x41 ++ (List.replicate 4 [0xC3, 0xA9]).flatten ++
    (List.replicate 4 [0xE3, 0x81, 0x82]).flatten

/-- `lvTight` with its last 4 bytes replaced by three U+1F600
(`F0 9F 98 80`): 75 bytes. -/
def v32fix : List Nat := lvTight.take 63 ++ (List.replicate 3 [0xF0, 0x9F, 0x98, 0x80]).flatten

/-- 32 ASCII bytes, seven `é`, 5 ASCII bytes, six `é`, one U+1F600: 67 bytes. -/
def la32fix : List Nat :=
  List.replicate 32 0x41 ++ (List.replicate 7 [0xC3, 0xA9]).flatten ++ List.replicate 5 0x41 ++
    (List.replicate 6 [0xC3, 0xA9]).flatten ++ [0xF0, 0x9F, 0x98, 0x80]

/-- **UTF-16, every generic target: margin 11 overflows.** On `v16fix`
(hex: `41`×55, `C3 A9`×4, `E3 81 82`×4; 75 bytes) the test with 11 runs the
block at 0, a block of 1-byte and 2-byte characters whose byte 63 is a lead
byte. Its last store starts after 56 units, the leading bytes of the first 56
bytes, and ends at 64, one past `L = 63`: bytes 56 to 62 hold three leading
bytes and the 12 bytes from 63 are four characters. -/
theorem fix16_block (d : Nat) (tail : List Nat → Nat) :
    let bs := v16fix
    let xs := bs.map w16
    Valid8 bs ∧ bs.length = 75 ∧ 0xC0 ≤ bs.getD (0 + 63) 0 ∧
      ¬ (0 + 64 + f16 ≤ bs.length) ∧ HStore w16 11 d tail bs (L xs + 1) := by
  intro bs xs
  refine ⟨by unfold Valid8; decide +kernel, by decide, by decide, by decide, ?_⟩
  have hL : Block12.storeEnd xs 0 0 7 = L xs + 1 := by decide
  rw [← hL]
  exact HStore.block 0 0 7 rfl HX.start (by decide)
    ⟨show ∀ i, i < 63 → _ by decide +kernel, by decide⟩ (by decide)

/-- **UTF-32, westmere, haswell, ppc64, arm64: margin 11 overflows.**
On `v32fix` (hex: `41`×24, `C3 A9`×7, `41`×5, `C3 A9`×2, `41`×16,
`F0 9F 98 80`×3; 75 bytes) the test with 11 runs the block at 0. At 51 the
kernel stores 16 units for 12
(src/westmere/sse_convert_utf8_to_utf32.cpp:24-35,
src/arm64/arm_convert_utf8_to_utf32.cpp:23-30), ending at 58, one past
`L = 57`. -/
theorem fix32_x86 (tail : List Nat → Nat) :
    let bs := v32fix
    let xs := bs.map w01
    Valid8 bs ∧ bs.length = 75 ∧ emask xs 51 12 = 0xFFF ∧
      ¬ (0 + 64 + f32 false ≤ bs.length) ∧
      HX w01 11 bs true 0 51 42 ∧ HStore w01 11 4 tail bs (L xs + 1) := by
  intro bs xs
  have h : HX w01 11 bs true 0 51 42 :=
    hx_chain lvChain 0 0 51 42 (HX.enter 0 0 HX.start (by decide)) (by decide)
  have hL : 42 + 16 = L xs + 1 := by decide
  refine ⟨by unfold Valid8; decide +kernel, by decide, by decide, by decide, h, ?_⟩
  rw [← hL]
  exact HStore.call 0 51 42 12 12 16 h (by decide) (by unfold XStep; decide) (by decide)
    (by decide)

/-- The row of mask `0x57E` (one `é`, five ASCII bytes): six characters, 7
bytes. -/
theorem row_57E : Tables.bigIdx[0x57E]! = 32 ∧ Tables.bigConsumed[0x57E]! = 7 := by decide +kernel

/-- **UTF-32, lsx and lasx: margin 3 overflows.** On `la32fix` (hex: `41`×32,
`C3 A9`×7, `41`×5, `C3 A9`×6, `F0 9F 98 80`; 67 bytes) the test with 3 runs
the block at 0. The calls of src/lsx/lsx_convert_utf8_to_utf32.cpp and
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
      emask xs 51 12 = 0xAAA ∧ ¬ (0 + 64 + f32 true ≤ bs.length) ∧
      HX w01 3 bs true 0 51 44 ∧ HStore w01 3 2 tail bs (L xs + 1) := by
  intro bs xs
  have h : HX w01 3 bs true 0 51 44 :=
    hx_chain rdChain 0 0 51 44 (HX.enter 0 0 HX.start (by decide)) (by decide)
  have hL : 44 + 8 = L xs + 1 := by decide
  refine ⟨by unfold Valid8; decide +kernel, by decide, by decide, by decide, by decide, by decide,
    h, ?_⟩
  rw [← hL]
  exact HStore.call 0 51 44 12 6 8 h (by decide) (by unfold XStep; decide) (by decide)
    (by decide)

end SafetyMargins.ValidMargin
