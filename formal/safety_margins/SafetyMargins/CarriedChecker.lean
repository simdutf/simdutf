import SafetyMargins.ShortValidate
namespace SafetyMargins.ShortValidate
open SafetyMargins SafetyMargins.Validator SafetyMargins.ValidExact SafetyMargins.ValidatorSound
open SafetyMargins.ReplacementMore (Bytes)
set_option autoImplicit false
set_option linter.unusedSimpArgs false

/-! # 6. The checker with a carried block

`utf8_checker` and the icelake `block_checker`
(src/icelake/icelake_utf8_validation.inl.cpp:163-199): an ASCII block only ORs
`prev_incomplete` into the error, and leaves the carried bytes stale. -/

/-- The byte `k` before lane `j` of the block at `p`: carried bytes for the
first lanes. -/
def carry (s : CS) (bs : List Nat) (p j k : Nat) : Nat :=
  if k ≤ j then bs.getD (p + j - k) 0
  else if k - j = 1 then s.p1 else if k - j = 2 then s.p2 else s.p3

/-- `check_ascii_input`. -/
def ascStep (s : CS) : CS := { s with err := s.err || s.inc }

/-- `check_non_ascii_input` on the 64 bytes at `p`. -/
def naStep (E : Nat → Nat → Nat → Nat → Bool) (s : CS) (bs : List Nat) (p : Nat) : CS :=
  ⟨bs.getD (p + 61) 0, bs.getD (p + 62) 0, bs.getD (p + 63) 0,
    isInc (bs.getD (p + 61) 0) (bs.getD (p + 62) 0) (bs.getD (p + 63) 0),
    s.err || anyIn 0 64 fun j =>
      E (carry s bs p j 3) (carry s bs p j 2) (carry s bs p j 1) (bs.getD (p + j) 0)⟩

/-- `check_next_input`. -/
def nxStep (E : Nat → Nat → Nat → Nat → Bool) (s : CS) (bs : List Nat) (p : Nat) : CS :=
  if asc bs p (p + 64) then ascStep s else naStep E s bs p

/-- The state after the bytes before `p`: without error they all pass, and the
carried bytes are the last three, or stale with nothing pending before ASCII. -/
def PI (bs : List Nat) (p : Nat) (s : CS) : Prop :=
  s.err = false → Upto bs p ∧ s.inc = isInc s.p3 s.p2 s.p1 ∧ s.p3 < 256 ∧ s.p2 < 256 ∧ s.p1 < 256 ∧
    ((s.p3 = pb bs p 3 ∧ s.p2 = pb bs p 2 ∧ s.p1 = pb bs p 1) ∨
      (s.inc = false ∧ pb bs p 3 < 0x80 ∧ pb bs p 2 < 0x80 ∧ pb bs p 1 < 0x80))

theorem pi_start (bs : List Nat) : PI bs 0 cs0 := by
  intro _
  exact ⟨upto_zero bs, rfl, by decide, by decide, by decide, Or.inl ⟨by simp [pb, cs0], by simp [pb, cs0],
    by simp [pb, cs0]⟩⟩

theorem isInc_lt {p3 p2 p1 : Nat} (h : isInc p3 p2 p1 = false) : p1 < 0xC0 ∧ p2 < 0xE0 ∧ p3 < 0xF0 := by
  simp only [isInc, Bool.or_eq_false_iff, decide_eq_false_iff_not] at h
  omega

theorem pi_whole {bs : List Nat} {p : Nat} {s : CS} (h : PI bs p s) (he : s.err = false)
    (hi : s.inc = false) : Upto bs p ∧ Whole bs p := by
  obtain ⟨h1, h2, -, -, -, h3⟩ := h he
  refine ⟨h1, ?_⟩
  unfold Whole
  rcases h3 with ⟨a, b, c⟩ | ⟨-, a, b, c⟩
  · rw [hi] at h2
    have := isInc_lt h2.symm
    omega
  · omega

theorem pi_asc {bs : List Nat} {p q : Nat} {s : CS} (h : PI bs p s) (hq : p + 3 ≤ q)
    (ha : ∀ i, p ≤ i → i < q → bs.getD i 0 < 0x80) : PI bs q (ascStep s) := by
  intro he
  simp only [ascStep, Bool.or_eq_false_iff] at he
  obtain ⟨h1, h2⟩ := pi_whole h he.1 he.2
  obtain ⟨-, i1, i2, i3, i4, -⟩ := h he.1
  have l : ∀ k, 1 ≤ k → k ≤ 3 → pb bs q k < 0x80 := by
    intro k a b; unfold pb; rw [ite_eq_left (by omega)]; exact ha _ (by omega) (by omega)
  exact ⟨(ascii_ext h1 h2 q (by omega) ha).1, i1, i2, i3, i4,
    Or.inr ⟨he.2, l 3 (by omega) (by omega), l 2 (by omega) (by omega), l 1 (by omega) (by omega)⟩⟩

theorem carry_real (s : CS) (bs : List Nat) (p : Nat) (h : s.p3 = pb bs p 3 ∧ s.p2 = pb bs p 2 ∧
    s.p1 = pb bs p 1) (j k : Nat) (h1 : 1 ≤ k) (hk : k ≤ 3) : carry s bs p j k = pb bs (p + j) k := by
  obtain ⟨a, b, c⟩ := h
  have e : ∀ m, m + j = k → pb bs p m = pb bs (p + j) k := by
    intro m hm; unfold pb
    by_cases hp : m ≤ p
    · rw [ite_eq_left hp, ite_eq_left (by omega), show p + j - k = p - m by omega]
    · rw [ite_eq_right hp, ite_eq_right (by omega)]
  unfold carry
  repeat' split
  · unfold pb; rw [ite_eq_left (by omega)]
  · rw [c]; exact e 1 (by omega)
  · rw [b]; exact e 2 (by omega)
  · rw [a]; exact e 3 (by omega)

theorem pi_na {E : Nat → Nat → Nat → Nat → Bool} (hE : Sound E) (hS : Swap E) {bs : List Nat}
    (hb : Bytes bs) {p : Nat} {s : CS} (h : PI bs p s) : PI bs (p + 64) (naStep E s bs p) := by
  intro he
  simp only [naStep, Bool.or_eq_false_iff] at he
  obtain ⟨h1, i1, i2, i3, i4, i5⟩ := h he.1
  have r : ∀ k, 1 ≤ k → k ≤ 3 → pb bs (p + 64) k = bs.getD (p + (64 - k)) 0 := by
    intro k a b; unfold pb; rw [ite_eq_left (by omega), show p + 64 - k = p + (64 - k) by omega]
  refine ⟨?_, rfl, getD_byte bs hb _, getD_byte bs hb _, getD_byte bs hb _,
    Or.inl ⟨(r 3 (by omega) (by omega)).symm, (r 2 (by omega) (by omega)).symm,
      (r 1 (by omega) (by omega)).symm⟩⟩
  refine upto_ext hb h1 fun i a b => ?_
  have hj := anyIn_false he.2 (i - p) (by omega) (by omega)
  rw [show p + (i - p) = i by omega] at hj
  have hbyte : ∀ k, carry s bs p (i - p) k < 256 := by
    intro k; unfold carry
    repeat' split
    all_goals first | exact getD_byte bs hb _ | assumption
  have P := fun k => pb_byte bs hb i k
  refine hE _ _ _ _ (P 3) (P 2) (P 1) (getD_byte bs hb i) ?_
  rcases i5 with i5 | ⟨i5, l3, l2, l1⟩
  · rw [carry_real s bs p i5 _ 3 (by omega) (by omega), carry_real s bs p i5 _ 2 (by omega) (by omega),
      carry_real s bs p i5 _ 1 (by omega) (by omega), show p + (i - p) = i by omega] at hj
    exact hj
  · rw [i5] at i1
    obtain ⟨w1, w2, w3⟩ := isInc_lt i1.symm
    obtain ⟨j, rfl⟩ := Nat.exists_eq_add_of_le a
    rw [show p + j - p = j by omega] at hj hbyte
    have same : ∀ k, k ≤ j → carry s bs p j k = pb bs (p + j) k := by
      intro k hk; unfold carry pb; rw [ite_eq_left hk, ite_eq_left (by omega)]
    have old : ∀ k, j < k → k ≤ 3 → pb bs (p + j) k < 0x80 := by
      intro k a b
      have e : pb bs (p + j) k = pb bs p (k - j) := by
        unfold pb
        by_cases hp : k - j ≤ p
        · rw [ite_eq_left (by omega), ite_eq_left hp, show p + j - k = p - (k - j) by omega]
        · rw [ite_eq_right (by omega), ite_eq_right hp]
      rw [e]
      have : k - j = 1 ∨ k - j = 2 ∨ k - j = 3 := by omega
      rcases this with e | e | e <;> rw [e] <;> assumption
    have stale : ∀ k, j < k → k ≤ 3 → (carry s bs p j k < 0xF0 ∧ (k ≤ 2 → carry s bs p j k < 0xE0) ∧
        (k ≤ 1 → carry s bs p j k < 0xC0)) := by
      intro k a b; unfold carry
      rw [ite_eq_right (by omega)]
      repeat' split
      all_goals omega
    refine hS _ _ _ _ _ _ _ (hbyte 3) (hbyte 2) (hbyte 1) (P 3) (P 2) (P 1) (getD_byte bs hb _)
      ?_ ?_ ?_ hj
    · by_cases hk : 3 ≤ j
      · exact Or.inl (same 3 hk)
      · have := stale 3 (by omega) (by omega); have := old 3 (by omega) (by omega)
        exact Or.inr (by omega)
    · by_cases hk : 2 ≤ j
      · exact Or.inl (same 2 hk)
      · have := stale 2 (by omega) (by omega); have := old 2 (by omega) (by omega)
        exact Or.inr (by omega)
    · by_cases hk : 1 ≤ j
      · exact Or.inl (same 1 hk)
      · have := stale 1 (by omega) (by omega); have := old 1 (by omega) (by omega)
        have := stale 2 (by omega) (by omega); have := stale 3 (by omega) (by omega)
        exact Or.inr (by omega)

theorem pi_nx {E : Nat → Nat → Nat → Nat → Bool} (hE : Sound E) (hS : Swap E) {bs : List Nat}
    (hb : Bytes bs) {p : Nat} {s : CS} (h : PI bs p s) : PI bs (p + 64) (nxStep E s bs p) := by
  unfold nxStep; split
  · rename_i ha; exact pi_asc h (by omega) (asc_lt ha)
  · exact pi_na hE hS hb h

/-- Bytes past the end read as zero here, so that the zero-padded last block
(`uint8_t buffer[64]{}`, `_mm512_maskz_loadu_epi8`) is the block at `p`. -/
theorem getD_pad (bs : List Nat) (m i : Nat) : (bs ++ List.replicate m 0).getD i 0 = bs.getD i 0 := by
  simp only [List.getD_eq_getElem?_getD]
  by_cases h : i < bs.length
  · rw [List.getElem?_append_left h]
  · rw [List.getElem?_append_right (by omega), List.getElem?_eq_none (l := bs) (by omega),
      List.getElem?_replicate]
    split <;> rfl

/-- The last step and `check_eof`: valid. -/
theorem pi_end {bs : List Nat} (hb : Bytes bs) {p : Nat} {s : CS} (h : PI bs p s)
    (hp : bs.length ≤ p) (he : (!(s.err || s.inc)) = true) : Valid8 bs := by
  simp only [Bool.not_eq_true', Bool.or_eq_false_iff] at he
  obtain ⟨h1, h2⟩ := pi_whole h he.1 he.2
  refine valid_of_pad (m := p - bs.length) (cover _ (bytes_pad hb _) ?_ ?_)
  all_goals
    have hl : (bs ++ List.replicate (p - bs.length) 0).length = p := by simp; omega
    have hg : ∀ i, (bs ++ List.replicate (p - bs.length) 0).getD i 0 = bs.getD i 0 := getD_pad bs _
    have hpb : ∀ i k, pb (bs ++ List.replicate (p - bs.length) 0) i k = pb bs i k := by
      intro i k; unfold pb; rw [hg]
    rw [hl]
  · intro i hi
    have := h1 i hi
    unfold Chk at *
    rwa [hpb, hpb, hpb, hg]
  · unfold Whole at *
    rwa [hpb, hpb, hpb]
end SafetyMargins.ShortValidate
