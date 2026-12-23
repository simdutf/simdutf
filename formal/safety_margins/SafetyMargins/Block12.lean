import SafetyMargins.Exact
/-
The 1-byte/2-byte block kernel of the generic UTF-8 decoders:
`convert_1_2_byte_utf8_block_to_utf16`
(src/generic/utf8_to_utf16/utf8_to_utf16.h:28-47) and
`convert_1_2_byte_utf8_block_to_latin1`
(src/generic/utf8_to_latin1/utf8_to_latin1.h:21-39).

A block of 64 bytes is converted 16 bytes at a time. Each chunk
(`convert_1_2_byte_utf8_to_utf16_16`, `convert_1_2_byte_utf8_to_latin1_16`)
packs the leading bytes of each of its two 8-byte halves and stores 8 units
for each half, the second after the units of the first. So a block makes
eight stores: store `i < 8` writes 8 units at the cursor plus the number of
leading bytes in the first `8 i` bytes (`storeEnd`). The cursor advances by
the number of leading bytes consumed. A byte `≥ 0xC0` at position 63 is left
for the next block (`Cons`).

Unlike the 12-byte loop, a store is not paid by the bytes it converts: 8
units for 8 bytes that may hold few leading bytes. What the 8 bytes hold
(`budget`) decides the margin:
* nothing, when the block is converted before the check is read, as the
  Latin-1 `convert` does (the errors are tested every 1024 bytes): `K = 8`
  (`budget8`, `latin1_K7_fails`);
* 4 leading bytes when no two continuation bytes are adjacent (`NoAdj`):
  `K = 4` (`budget4`, `K3_fails`, `valid_K3_fails`). For UTF-16 this is the
  test of `is_1_2_byte_utf8_block` (src/generic/utf8_to_utf16/utf8_to_utf16.h:17-21,
  `Is12`), for any input. For Latin-1 it is the check (`_with_errors`) or the
  contract (`convert_valid`).

`store_fits` is the store bound for any budget. Each chunk loads bytes
`0..15` and `1..16`, so a block at `t` loads up to byte `t + 64`: 65 bytes
(`load_fits`, any `K ≥ 1`).
-/
namespace SafetyMargins.Block12
open SafetyMargins SafetyMargins.Utf8 SafetyMargins.Validator SafetyMargins.Exact
set_option autoImplicit false

/-! ## Counting leading bytes in a window -/

theorem cnt_win_add (xs : List Nat) (s a b : Nat) :
    cnt ((xs.drop s).take (a + b)) = cnt ((xs.drop s).take a) + cnt ((xs.drop (s + a)).take b) := by
  rw [List.take_add, cnt_append, List.drop_drop]

theorem cnt_win_one (xs : List Nat) (s : Nat) :
    cnt ((xs.drop s).take 1) = if xs.getD s 0 = 0 then 0 else 1 := by
  induction xs generalizing s with
  | nil => simp
  | cons x xs ih =>
    cases s with
    | zero => simp
    | succ s => simpa using ih s

theorem cnt_win_mono (xs : List Nat) (s : Nat) {a b : Nat} (h : a ≤ b) :
    cnt ((xs.drop s).take a) ≤ cnt ((xs.drop s).take b) := by
  obtain ⟨d, rfl⟩ := Nat.exists_eq_add_of_le h
  rw [cnt_win_add]; omega

/-- If no two adjacent weights are zero, `2 m` bytes hold `m` leading bytes. -/
theorem cnt_pairs (xs : List Nat) (s : Nat) : ∀ m,
    (∀ i, i + 1 < 2 * m → xs.getD (s + i) 0 ≠ 0 ∨ xs.getD (s + i + 1) 0 ≠ 0) →
    m ≤ cnt ((xs.drop s).take (2 * m)) := by
  intro m
  induction m with
  | zero => intro _; omega
  | succ m ih =>
    intro h
    have h1 := ih (fun i hi => h i (by omega))
    have h2 := h (2 * m) (by omega)
    rw [show 2 * (m + 1) = 2 * m + (1 + 1) by omega, cnt_win_add, cnt_win_add, cnt_win_one,
      cnt_win_one]
    rcases h2 with h2 | h2
    · rw [ite_eq_right h2]; omega
    · rw [ite_eq_right h2]; omega

/-- Where every weight is at most 1, the leading bytes are the weight. -/
theorem cnt_eq_L (xs : List Nat) (s : Nat) : ∀ c, (∀ i, i < c → xs.getD (s + i) 0 ≤ 1) →
    cnt ((xs.drop s).take c) = L ((xs.drop s).take c) := by
  intro c
  induction c with
  | zero => intro _; simp
  | succ c ih =>
    intro h
    have hc := h c (by omega)
    rw [cnt_win_add, List.take_add, L_append, List.drop_drop, cnt_win_one, L_take_one,
      ih (fun i hi => h i (by omega))]
    split <;> omega

/-! ## The block -/

/-- No two adjacent continuation bytes in the block:
`(utf8_continuation_mask & (utf8_continuation_mask >> 1)) == 0`. -/
def NoAdj (bs : List Nat) (t : Nat) : Prop :=
  ∀ i, i < 63 → isCont (bs.getD (t + i) 0) = true → isCont (bs.getD (t + i + 1) 0) = false

/-- `is_1_2_byte_utf8_block` (src/generic/utf8_to_utf16/utf8_to_utf16.h:17-21). -/
def Is12 (bs : List Nat) (t : Nat) : Prop := NoAdj bs t ∧ bs.getD (t + 62) 0 < 0xE0

/-- The bytes consumed: 63 when byte 63 is `≥ 0xC0`
(src/generic/utf8_to_utf16/utf8_to_utf16.h:30-34,
src/generic/utf8_to_latin1/utf8_to_latin1.h:23-27), else 64. -/
def Cons (bs : List Nat) (t c : Nat) : Prop :=
  (c = 64 ∧ bs.getD (t + 63) 0 < 0xC0) ∨ (c = 63 ∧ 0xC0 ≤ bs.getD (t + 63) 0)

/-- The end of store `i` of the block at `t`, from the cursor `o`. -/
def storeEnd (xs : List Nat) (t o i : Nat) : Nat := o + cnt ((xs.drop t).take (8 * i)) + 8

/-- The leading bytes of the 8 bytes of every store, plus `K`, pay for it. -/
def Budget (K : Nat) (xs : List Nat) (t : Nat) : Prop :=
  ∀ i, i < 8 → 8 ≤ cnt ((xs.drop (t + 8 * i)).take 8) + K

/-- **The stores of a block.** In a block the dynamic test admitted, with the
cursor at most `L` of the consumed input, every store ends inside `L` when
the budget holds. -/
theorem store_fits {K t o i : Nat} {xs : List Nat} (hloop : t + 64 + (tk K xs + 1) ≤ xs.length)
    (ho : o ≤ L (xs.take t)) (hb : Budget K xs t) (hi : i < 8) : storeEnd xs t o i ≤ L xs := by
  refine cover K t (t + 8 * i) 8 (o + cnt ((xs.drop t).take (8 * i))) 8 0 xs hloop (by omega) ?_
    (by have := hb i hi; omega)
  rw [L_take_add]
  have := cnt_le_L ((xs.drop t).take (8 * i))
  omega

/-- The loads of a block end at `t + 65`. -/
theorem load_fits {K t : Nat} {xs : List Nat} (hK : 1 ≤ K)
    (hloop : t + 64 + (tk K xs + 1) ≤ xs.length) : t + 65 < xs.length := by
  have := tk_ge K xs (by omega)
  omega

/-- With `K = 8` the budget holds on any bytes. -/
theorem budget8 (xs : List Nat) (t : Nat) : Budget 8 xs t := fun _ _ => by omega

theorem lead_ge {b : Nat} (h : 0xC0 ≤ b) : isCont b = false := by
  unfold isCont; rw [Bool.and_eq_false_iff]; right; simp; omega

theorem map_lead {w : Nat → Nat} (hw : ContZero w) {bs : List Nat} (hb : ∀ b ∈ bs, b < 256)
    {i : Nat} (hi : i < bs.length) (h : isCont (bs.getD i 0) = false) :
    (bs.map w).getD i 0 ≠ 0 := by
  rw [getD_map w bs i hi]
  intro h0
  rw [(hw _ (getD_lt bs hb i)).mp h0] at h; cases h

theorem noAdj_pairs {w : Nat → Nat} (hw : ContZero w) {bs : List Nat} (hb : ∀ b ∈ bs, b < 256)
    {t : Nat} (hlen : t + 64 ≤ bs.length) (h : NoAdj bs t) (i : Nat) (hi : i < 63) :
    (bs.map w).getD (t + i) 0 ≠ 0 ∨ (bs.map w).getD (t + i + 1) 0 ≠ 0 := by
  cases hc : isCont (bs.getD (t + i) 0)
  · exact Or.inl (map_lead hw hb (by omega) hc)
  · exact Or.inr (map_lead hw hb (by omega) (h i hi hc))

/-- **Without adjacent continuation bytes, 8 bytes of the block hold at least
4 leading bytes.** -/
theorem eight4 {w : Nat → Nat} (hw : ContZero w) {bs : List Nat} (hb : ∀ b ∈ bs, b < 256)
    {t : Nat} (hlen : t + 64 ≤ bs.length) (h : NoAdj bs t) {i : Nat} (hi : i < 8) :
    4 ≤ cnt (((bs.map w).drop (t + 8 * i)).take 8) :=
  cnt_pairs (bs.map w) (t + 8 * i) 4 fun j hj => by
    have := noAdj_pairs hw hb hlen h (8 * i + j) (by omega)
    rwa [show t + (8 * i + j) = t + 8 * i + j by omega] at this

theorem budget4 {w : Nat → Nat} (hw : ContZero w) {bs : List Nat} (hb : ∀ b ∈ bs, b < 256)
    {t : Nat} (hlen : t + 64 ≤ bs.length) (h : NoAdj bs t) : Budget 4 (bs.map w) t :=
  fun i hi => by have := eight4 hw hb hlen h hi; omega

/-- The overshoot of the stores past the units of the block: at most 5 (5 when
7 bytes with 3 leading bytes come before a lead left for the next block). -/
theorem overshoot {w : Nat → Nat} (hw : ContZero w) {bs : List Nat} (hb : ∀ b ∈ bs, b < 256)
    {t c o i : Nat} (hlen : t + 64 ≤ bs.length) (h : NoAdj bs t) (hc : Cons bs t c) (hi : i < 8) :
    storeEnd (bs.map w) t o i ≤ o + cnt (((bs.map w).drop t).take c) + 5 := by
  have h3 : 3 ≤ cnt (((bs.map w).drop (t + 8 * i)).take 6) :=
    cnt_pairs (bs.map w) (t + 8 * i) 3 fun j hj => by
      have := noAdj_pairs hw hb hlen h (8 * i + j) (by omega)
      rwa [show t + (8 * i + j) = t + 8 * i + j by omega] at this
  have h1 := cnt_win_add (bs.map w) t (8 * i) 6
  have h2 := cnt_win_mono (bs.map w) t (a := 8 * i + 6) (b := c)
    (by rcases hc with ⟨rfl, -⟩ | ⟨rfl, -⟩ <;> omega)
  unfold storeEnd
  omega

/-! ## Checked blocks

In a block that passed `check_utf8_bytes` the test `Is12` excludes every
character of 3 or 4 bytes. -/

theorem two_only {xm : Bool} {bs : List Nat} {t : Nat} (h : CheckedAt xm bs t) (h12 : Is12 bs t)
    {i : Nat} (hi : i < 63) (hl : isCont (bs.getD (t + i) 0) = false) :
    bs.getD (t + i) 0 < 0xE0 := by
  refine Classical.byContradiction fun hge => ?_
  by_cases h62 : i = 62
  · subst h62; exact hge h12.2
  have hcl : 3 ≤ clen (bs.getD (t + i) 0) := by
    unfold clen; split <;> (try split) <;> (try split) <;> omega
  have c1 := conts_at (k := 1) h (by omega) hl (by omega) (by omega) (by omega) (by omega)
  have c2 := conts_at (k := 2) h (by omega) hl (by omega) (by omega) (by omega) (by omega)
  have := h12.1 (i + 1) (by omega) (by simpa [Nat.add_assoc] using c1)
  rw [show t + (i + 1) + 1 = t + i + 2 by omega, c2] at this
  cases this

/-- The bytes a checked block consumes weigh at most 1 in UTF-16, so the
cursor advances by `L` of them. -/
theorem checked_exact {xm : Bool} {bs : List Nat} {t c : Nat} (h : CheckedAt xm bs t)
    (h12 : Is12 bs t) (hc : Cons bs t c) :
    cnt (((bs.map w16).drop t).take c) = L (((bs.map w16).drop t).take c) :=
  cnt_eq_L _ _ _ fun i hi => by
    have hlen := h.2.1
    rw [getD_map w16 bs _ (by rcases hc with ⟨rfl, -⟩ | ⟨rfl, -⟩ <;> omega)]
    cases hct : isCont (bs.getD (t + i) 0)
    · have : bs.getD (t + i) 0 < 0xE0 := by
        by_cases h63 : i = 63
        · subst h63
          rcases hc with ⟨-, h'⟩ | ⟨rfl, -⟩
          · omega
          · omega
        · exact two_only h h12 (by rcases hc with ⟨rfl, -⟩ | ⟨rfl, -⟩ <;> omega) hct
      unfold w16; split <;> (try split) <;> omega
    · rw [(w16_contZero _ (getD_lt bs h.1 _)).mpr hct]; omega

theorem w01_le1 (b : Nat) : w01 b ≤ 1 := by unfold w01; split <;> omega

theorem w01_exact (bs : List Nat) (t c : Nat) :
    cnt (((bs.map w01).drop t).take c) = L (((bs.map w01).drop t).take c) :=
  cnt_eq_L _ _ _ fun i _ => by
    by_cases hi : t + i < bs.length
    · rw [getD_map w01 bs _ hi]; exact w01_le1 _
    · rw [List.getD_eq_getElem?_getD, List.getElem?_eq_none (by simp; omega)]; simp

/-- The last character of a block that ends with a continuation byte. -/
def EndsTwo (bs : List Nat) (t : Nat) : Prop :=
  isCont (bs.getD (t + 63) 0) = true →
    0xC2 ≤ bs.getD (t + 62) 0 ∧ bs.getD (t + 62) 0 < 0xE0

/-- **A checked block that ends with a continuation byte ends with a complete
2-byte character.** -/
theorem checked_endsTwo {xm : Bool} {bs : List Nat} {t : Nat} (h : CheckedAt xm bs t)
    (h12 : Is12 bs t) : EndsTwo bs t := by
  intro hc
  have hl : isCont (bs.getD (t + 62) 0) = false := by
    cases h' : isCont (bs.getD (t + 62) 0)
    · rfl
    · have := h12.1 62 (by omega) h'
      rw [show t + 62 + 1 = t + 63 by omega, hc] at this; cases this
  have f := (h.2.2.at (q := 66) (by omega) (by omega)).facts
  have e63 : blk bs t 66 = bs.getD (t + 63) 0 := by unfold blk; simp
  have e62 : blk bs t (66 - 1) = bs.getD (t + 62) 0 := by unfold blk; simp
  rw [e63, e62] at f
  have h80 : ¬ bs.getD (t + 62) 0 < 0x80 := fun h' => by
    have := f.2.2.1 h'; rw [hc] at this; cases this
  have hC0 : 0xC0 ≤ bs.getD (t + 62) 0 := by
    simp only [isCont, Bool.and_eq_false_iff, decide_eq_false_iff_not] at hl; omega
  exact ⟨(f.2.2.2.2 hC0).1, h12.2⟩

/-! ## One less fails -/

/-- 32 characters `é`, a stray continuation byte, 3 ASCII bytes: 68 bytes. -/
def two32 : List Nat := (List.replicate 32 [0xC3, 0xA9]).flatten ++ [0x80, 0x41, 0x41, 0x41]

/-- **UTF-16 (`convert` and `_with_errors`) and Latin-1 `_with_errors`:
`K = 3` overflows.** The block at 0 is 32 complete 2-byte characters. `K = 3`
admits it, `K = 4` does not. Its last store starts after 28 units and ends at
36, one past `L = 35`. The weights are the same for UTF-16 and Latin-1. -/
theorem K3_fails :
    let xs := two32.map w16
    two32.map w01 = xs ∧ two32.length = 68 ∧
      (∀ i, i < 63 → isCont (two32.getD (0 + i) 0) = true →
        isCont (two32.getD (0 + i + 1) 0) = false) ∧ two32.getD (0 + 62) 0 < 0xE0 ∧
      0 + 64 + (tk 3 xs + 1) ≤ xs.length ∧ ¬ (0 + 64 + (tk 4 xs + 1) ≤ xs.length) ∧
      Reach xs false 0 0 0 ∧ storeEnd xs 0 0 7 = L xs + 1 := by
  refine ⟨by decide, by decide, ?_, by decide, by decide, by decide, Reach.start, by decide⟩
  decide +kernel

/-- An ASCII byte, 32 characters `é`, 3 ASCII bytes: 68 bytes. -/
def valid68 : List Nat :=
  0x41 :: (List.replicate 32 [0xC3, 0xA9]).flatten ++ [0x41, 0x41, 0x41]

/-- **Latin-1 `convert_valid`: `K = 3` overflows**, on input its contract
allows (`ValidLatin1.valid68_lv`). The block at 0 ends on a lead byte, which
it leaves; the last store starts after 29 units and ends at 37, one past
`L = 36`. -/
theorem valid_K3_fails :
    let xs := valid68.map w01
    valid68.length = 68 ∧ 0xC0 ≤ valid68.getD (0 + 63) 0 ∧
      0 + 64 + (tk 3 xs + 1) ≤ xs.length ∧ ¬ (0 + 64 + (tk 4 xs + 1) ≤ xs.length) ∧
      storeEnd xs 0 0 7 = L xs + 1 := by decide

/-- 119 ASCII bytes, 10 continuation bytes, 7 ASCII bytes: 136 bytes. -/
def stray136 : List Nat := List.replicate 119 0x41 ++ List.replicate 10 0x80 ++ List.replicate 7 0x41

/-- **Latin-1 `convert`: `K = 7` overflows.** After an ASCII block, the block
at 64 starts on a leading byte and is converted although it is not valid (its
errors are read at the end of the loop, or at the next multiple of 1024
bytes). Its last store converts 8 continuation bytes: it starts after 119
units and ends at 127, one past `L = 126`. `K = 8` does not admit it. -/
theorem latin1_K7_fails :
    let xs := stray136.map w01
    stray136.length = 136 ∧ 64 + 64 + (tk 7 xs + 1) ≤ xs.length ∧
      ¬ (64 + 64 + (tk 8 xs + 1) ≤ xs.length) ∧ isCont (stray136.getD 64 0) = false ∧
      64 &&& 1023 = 64 ∧
      Reach xs false 64 64 64 ∧ storeEnd xs 64 64 7 = L xs + 1 := by
  refine ⟨by decide +kernel, by decide +kernel, by decide +kernel, by decide +kernel, by decide, ?_,
    by decide +kernel⟩
  exact Reach.ascii 0 0 Reach.start (by decide +kernel)

end SafetyMargins.Block12
