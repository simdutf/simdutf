import SafetyMargins.ValidateUtf8
/-
The validators accept all valid UTF-8: with `ValidateUtf8` (which proves that
they accept nothing else), `validate_utf8` decides UTF-8 at every length, for
every kernel (`validate_utf8_iff`).

On valid input every position passes the check of the lookup algorithm, and so
do the zeros after it (`chk_all`). The checks of the kernels then find nothing
(`Comp`, `reg_ok`), the carried checker keeps a clear state, also over the
stale bytes that an ASCII block leaves (`OK`), and the loops reach the end of
the input: their fuel is enough, as every iteration moves by at least one
block.
-/
namespace SafetyMargins.ShortValidate
open SafetyMargins SafetyMargins.Validator SafetyMargins.ValidExact SafetyMargins.ValidatorSound
open SafetyMargins.ReplacementMore (Bytes scalarV scalarV_spec)
set_option autoImplicit false
set_option linter.unusedSimpArgs false

/-! ## Valid input passes everywhere -/

theorem pb_pad (bs : List Nat) (m i k : Nat) : pb (bs ++ List.replicate m 0) i k = pb bs i k := by
  unfold pb; rw [getD_pad]

theorem chk_all {bs : List Nat} (hb : Bytes bs) (hv : Valid8 bs) (i : Nat) : Chk bs i := by
  have h : Valid8 (bs ++ List.replicate (i + 1) 0) := by
    unfold Valid8 at *
    rw [run_append, hv]
    exact run_ascii _ (by simp [allAscii])
  have := upto_of_valid (bytes_pad hb _) h i (by simp; omega)
  unfold Chk at *
  rwa [pb_pad, pb_pad, pb_pad, getD_pad] at this

/-- Nothing is pending before a byte that is not a continuation byte. -/
theorem whole_at {bs : List Nat} (hb : Bytes bs) (hc : ∀ i, Chk bs i) {i : Nat}
    (h : bs.getD i 0 < 0x80) : Whole bs i := whole_of_chk hb (hc i) (notCont_ascii h)

theorem getD_end (bs : List Nat) {i : Nat} (h : bs.length ≤ i) : bs.getD i 0 = 0 := by
  simp [List.getD_eq_getElem?_getD, List.getElem?_eq_none h]

theorem whole_end {bs : List Nat} (hb : Bytes bs) (hc : ∀ i, Chk bs i) {i : Nat}
    (h : bs.length ≤ i) : Whole bs i := whole_at hb hc (by rw [getD_end bs h]; decide)

/-! ## The per-byte checks -/

/-- A byte that passes the lookup check passes the check `E`. -/
def Comp (E : Nat → Nat → Nat → Nat → Bool) : Prop :=
  ∀ p3 p2 p1 c, p1 < 256 → c < 256 → (0xF0 ≤ p3 → p2 < 0xE0) →
    Validator.err false p3 p2 p1 c = 0 → E p3 p2 p1 c = false

theorem comp_gen (xm : Bool) : Comp (genE xm) := by
  intro p3 p2 p1 c _ _ hx h
  unfold genE
  rw [bne_eq_false_iff_eq]
  rw [err_zero_iff] at h ⊢
  rw [h]
  cases xm
  · rfl
  · unfold m23
    by_cases a : 0xF0 ≤ p3
    · have := hx a
      simp [a, show ¬ 0xE0 ≤ p2 by omega]
    · simp [a]

def armOK' : Bool := (List.range 256).all fun p => (List.range 256).all fun c =>
  (sc p c != 0 || armSC p c == 0) && (sc p c != 0x80 || armSC p c == 1)
theorem arm_ok' : armOK' = true := by decide +kernel

theorem comp_arm : Comp armE := by
  intro p3 p2 p1 c h1 hc _ h
  have k := List.all_eq_true.mp arm_ok' p1 (List.mem_range.mpr h1)
  have k := List.all_eq_true.mp k c (List.mem_range.mpr hc)
  simp only [Bool.and_eq_true, Bool.or_eq_true, bne_iff_ne, ne_eq, beq_iff_eq] at k
  rw [err_zero_iff] at h
  unfold armE armErr
  rw [bne_eq_false_iff_eq]
  unfold m23 at h
  simp only [Bool.false_eq_true, ite_false] at h
  by_cases hd : 0xE0 ≤ p2 ∨ 0xF0 ≤ p3
  · rw [ite_eq_left (by simpa [or_comm] using hd)] at h
    rw [ite_eq_left hd, k.2.resolve_left (fun hh => hh h)]
  · rw [ite_eq_right (by simpa [and_comm] using hd)] at h
    rw [ite_eq_right hd, k.1.resolve_left (fun hh => hh h)]

def iceOK' : Bool := (List.range 256).all fun p => (List.range 256).all fun c =>
  (sc p c != 0 || ((isCont c == decide (0xC0 ≤ p)) &&
    !(decide (0x80 ≤ (c + 256 - bounds.getD (p % 64) 0) % 256) && decide (0xC0 ≤ p)))) &&
  (sc p c != 0x80 || (isCont c && decide (p < 0xC0)))
theorem ice_ok' : iceOK' = true := by decide +kernel

theorem comp_ice : Comp iceE := by
  intro p3 p2 p1 c h1 hc _ h
  have k := List.all_eq_true.mp ice_ok' p1 (List.mem_range.mpr h1)
  have k := List.all_eq_true.mp k c (List.mem_range.mpr hc)
  simp only [Bool.and_eq_true, Bool.or_eq_true, bne_iff_ne, ne_eq, beq_iff_eq] at k
  obtain ⟨f1, -, -, -⟩ := ice_facts h1 hc
  rw [err_zero_iff] at h
  have b1 : decide (0x80 ≤ p1 - 0x40) = decide (0xC0 ≤ p1) := decide_eq_decide.mpr (by omega)
  have b2 : decide (0x80 ≤ p2 - 0x60) = decide (0xE0 ≤ p2) := decide_eq_decide.mpr (by omega)
  have b3 : decide (0x80 ≤ p3 - 0x70) = decide (0xF0 ≤ p3) := decide_eq_decide.mpr (by omega)
  unfold iceE
  simp only [f1, b1, b2, b3, Bool.or_eq_false_iff, bne_eq_false_iff_eq]
  unfold m23 at h
  simp only [Bool.false_eq_true, ite_false] at h
  by_cases hd : 0xE0 ≤ p2 ∨ 0xF0 ≤ p3
  · rw [ite_eq_left (by simpa [or_comm] using hd)] at h
    obtain ⟨c1, c2⟩ := k.2.resolve_left (fun hh => hh h)
    have c2 := of_decide_eq_true c2
    rw [c1, decide_eq_false (show ¬ 0xC0 ≤ p1 by omega), Bool.and_false, Bool.false_or]
    exact ⟨rfl, by simpa using hd⟩
  · rw [ite_eq_right (by simpa [and_comm] using hd)] at h
    obtain ⟨c1, c2⟩ := k.1.resolve_left (fun hh => hh h)
    refine ⟨by simpa only [Bool.not_eq_true'] using c2, ?_⟩
    rw [c1, decide_eq_false (show ¬ 0xE0 ≤ p2 by omega), decide_eq_false (show ¬ 0xF0 ≤ p3 by omega),
      Bool.or_false, Bool.or_false]

/-- The check of the byte at `i`, with the three bytes before it. -/
theorem e_at {E : Nat → Nat → Nat → Nat → Bool} (hE : Comp E) {bs : List Nat} (hb : Bytes bs)
    (hc : ∀ i, Chk bs i) (i : Nat) :
    E (pb bs i 3) (pb bs i 2) (pb bs i 1) (bs.getD i 0) = false := by
  refine hE _ _ _ _ (pb_byte bs hb i 1) (getD_byte bs hb i) (fun h => ?_) (hc i)
  by_cases h3 : 3 ≤ i
  · obtain ⟨j, rfl⟩ := Nat.exists_eq_add_of_le h3
    have e3 : pb bs (3 + j) 3 = pb bs (j + 1) 1 := by
      unfold pb; rw [ite_eq_left (by omega), ite_eq_left (by omega), show 3 + j - 3 = j + 1 - 1 by omega]
    have e2 : pb bs (3 + j) 2 = bs.getD (j + 1) 0 := by
      unfold pb; rw [ite_eq_left (by omega), show 3 + j - 2 = j + 1 by omega]
    rw [e3] at h; rw [e2]
    have := (chk_facts (pb_byte bs hb (j + 1) 1) (getD_byte bs hb (j + 1)) (hc (j + 1))).1 (by omega)
    simp only [isCont, Bool.and_eq_true, decide_eq_true_eq] at this
    omega
  · unfold pb at h; rw [ite_eq_right h3] at h; omega

theorem anyIn_of {a b : Nat} {f : Nat → Bool} (h : ∀ i, a ≤ i → i < b → f i = false) :
    anyIn a b f = false := by
  unfold anyIn
  rw [List.any_eq_false]
  intro j hj
  rw [h (a + j) (by omega) (by have := List.mem_range.mp hj; omega)]; decide

theorem reg_ok {E : Nat → Nat → Nat → Nat → Bool} (hE : Comp E) {bs : List Nat} (hb : Bytes bs)
    (hc : ∀ i, Chk bs i) {p : Nat} {z : Bool} {lo w : Nat}
    (hz : (z = true ∧ p = 0) ∨ (z = true ∧ 3 ≤ lo) ∨ (z = false ∧ 3 ≤ p)) :
    reg E bs p z lo w = false := by
  refine anyIn_of fun j h1 _ => ?_
  have e : ∀ k, k ≤ 3 → lane bs p z j k = pb bs (p + j) k := by
    intro k hk
    unfold lane pb
    by_cases hj : j < k
    · rcases hz with ⟨a, b⟩ | ⟨a, b⟩ | ⟨a, b⟩
      · rw [ite_eq_left ⟨a, hj⟩, ite_eq_right (by omega)]
      · omega
      · rw [ite_eq_right (by simp [a]), ite_eq_left (by omega)]
    · rw [ite_eq_right (by simp [hj]), ite_eq_left (by omega)]
  rw [e 3 (by omega), e 2 (by omega), e 1 (by omega)]
  exact e_at hE hb hc (p + j)

theorem isInc_of {p3 p2 p1 : Nat} (h1 : p1 < 0xC0) (h2 : p2 < 0xE0) (h3 : p3 < 0xF0) :
    isInc p3 p2 p1 = false := by
  simp only [isInc, Bool.or_eq_false_iff, decide_eq_false_iff_not]; omega

theorem lastOk_of {bs : List Nat} {n : Nat} (h3 : 3 ≤ n) (h : Whole bs n) : lastOk bs n = true := by
  unfold Whole pb at h
  rw [ite_eq_left (by omega), ite_eq_left (by omega), ite_eq_left (by omega)] at h
  unfold lastOk
  rw [isInc_of h.1 h.2.1 h.2.2]; rfl

theorem stepAll_of {f : Nat → Bool} {w n : Nat} : ∀ k i, 1 ≤ k → n < i + k * w →
    (∀ j, i ≤ j → f j = true) → stepAll f w n k i = true := by
  intro k
  induction k with
  | zero => intro i h; omega
  | succ k ih =>
    intro i _ hn hf
    unfold stepAll
    split
    · rw [hf i (Nat.le_refl _), Bool.true_and]
      rw [Nat.succ_mul] at hn
      refine ih (i + w) ?_ (by omega) (fun j hj => hf j (by omega))
      rcases Nat.eq_zero_or_pos k with h0 | h0
      · subst h0; omega
      · exact h0
    · rfl

theorem fuel_ok {n i w : Nat} (hw : 1 ≤ w) : n < i + (n + 1) * w := by
  have := Nat.le_mul_of_pos_right (n + 1) hw; omega

/-! ## `validate_short` -/

theorem shortG_complete {E : Nat → Nat → Nat → Nat → Bool} (hE : Comp E) (w : Nat)
    (hw : w = 16 ∨ w = 32) (bs : List Nat) (hb : Bytes bs) (h1 : 1 ≤ bs.length) (hv : Valid8 bs) :
    shortG E w bs = true := by
  have hc := chk_all hb hv
  unfold shortG
  simp only [Bool.or_eq_true]
  right
  split
  · rename_i hn
    rw [reg_ok hE hb hc (Or.inl ⟨rfl, rfl⟩), reg_ok hE hb hc (Or.inr (Or.inr ⟨rfl, by omega⟩)),
      lastOk_of (n := bs.length) (by omega) (whole_end hb hc (Nat.le_refl _)),
      stepAll_of _ _ (by omega) (fuel_ok (by omega)) (fun j hj => by
        rw [reg_ok hE hb hc (Or.inr (Or.inr ⟨rfl, by omega⟩))]; rfl)]
    rfl
  split
  · rename_i hn
    rw [reg_ok hE hb hc (Or.inl ⟨rfl, rfl⟩), reg_ok hE hb hc (Or.inr (Or.inl ⟨rfl, by omega⟩)),
      lastOk_of (n := bs.length) (by omega) (whole_end hb hc (Nat.le_refl _))]
    rfl
  · rename_i hn1 hn2
    have e := copied_eq (cov := copyCov w bs.length) (bs := bs) (m := 2 * w) (by omega) (by
      intro j hj
      unfold copyCov
      simp only
      repeat' split
      all_goals
        simp only [Bool.or_eq_true, Bool.and_eq_true, decide_eq_true_eq]
        omega)
    rw [e]
    have hb' := bytes_pad hb (2 * w - bs.length)
    have hv' : Valid8 (bs ++ List.replicate (2 * w - bs.length) 0) := by
      unfold Valid8 at *
      rw [run_append, hv]; exact run_ascii _ (by simp [allAscii])
    have hc' := chk_all hb' hv'
    have hl : (bs ++ List.replicate (2 * w - bs.length) 0).length = 2 * w := by simp; omega
    rw [reg_ok hE hb' hc' (Or.inl ⟨rfl, rfl⟩), reg_ok hE hb' hc' (Or.inr (Or.inr ⟨rfl, by omega⟩)),
      lastOk_of (n := 2 * w) (by omega) (whole_end hb' hc' (by omega))]
    rfl

theorem shortX_complete (w : Nat) (hw : w = 16 ∨ w = 32) (bs : List Nat) (hb : Bytes bs)
    (h1 : 1 ≤ bs.length) (hv : Valid8 bs) : shortX w bs = true := by
  have hc := chk_all hb hv
  have hE := comp_gen false
  unfold shortX
  rw [Bool.or_eq_true]
  right
  unfold nonAsciiX
  simp only
  split
  · have e := copied_eq (cov := under16Cov bs.length) (bs := bs) (m := 16) (by omega) (by
      intro j hj
      unfold under16Cov
      repeat' split
      all_goals
        simp only [Bool.or_eq_true, Bool.and_eq_true, decide_eq_true_eq]
        omega)
    rw [e]
    have hb' := bytes_pad hb (16 - bs.length)
    have hv' : Valid8 (bs ++ List.replicate (16 - bs.length) 0) := by
      unfold Valid8 at *
      rw [run_append, hv]; exact run_ascii _ (by simp [allAscii])
    rw [reg_ok hE hb' (chk_all hb' hv') (Or.inl ⟨rfl, rfl⟩)]; rfl
  split
  · rw [reg_ok hE hb hc (Or.inl ⟨rfl, rfl⟩), reg_ok hE hb hc (Or.inr (Or.inl ⟨rfl, by omega⟩)),
      reg_ok hE hb hc (Or.inr (Or.inr ⟨rfl, by omega⟩)),
      lastOk_of (n := bs.length) (by omega) (whole_end hb hc (Nat.le_refl _))]
    simp
  · rename_i h16 hmin
    rw [reg_ok hE hb hc (Or.inl ⟨rfl, rfl⟩), reg_ok hE hb hc (Or.inr (Or.inr ⟨rfl, by omega⟩)),
      lastOk_of (n := bs.length) (by omega) (whole_end hb hc (Nat.le_refl _)),
      stepAll_of _ _ (by omega) (fuel_ok (by omega)) (fun j hj => by
        rw [reg_ok hE hb hc (Or.inr (Or.inr ⟨rfl, by omega⟩))]; rfl)]
    rfl

/-! ## The carried checker -/

/-- No error so far, and `PI` holds. -/
def OK (bs : List Nat) (p : Nat) (s : CS) : Prop := s.err = false ∧ PI bs p s

theorem ok_inc {bs : List Nat} {p : Nat} {s : CS} (h : OK bs p s) (hw : Whole bs p) :
    s.inc = false := by
  obtain ⟨-, h2, -, -, -, h3⟩ := h.2 h.1
  rcases h3 with ⟨a, b, c⟩ | ⟨a, -⟩
  · rw [h2, a, b, c]; exact isInc_of hw.1 hw.2.1 hw.2.2
  · exact a

theorem ok_asc {bs : List Nat} (hb : Bytes bs) (hc : ∀ i, Chk bs i) {p q : Nat} {s : CS}
    (h : OK bs p s) (hq : p + 3 ≤ q) (ha : ∀ i, p ≤ i → i < q → bs.getD i 0 < 0x80) :
    OK bs q (ascStep s) := by
  refine ⟨?_, pi_asc h.2 hq ha⟩
  simp only [ascStep, h.1, ok_inc h (whole_at hb hc (ha p (Nat.le_refl _) (by omega))), Bool.or_self]

/-- Bytes that ask for nothing and are followed by a byte that is not a
continuation byte pass. -/
theorem err_whole {p3 p2 p1 c : Nat} (h1 : p1 < 0xC0) (h2 : p2 < 0xE0) (h3 : p3 < 0xF0) (hc : c < 256)
    (hn : isCont c = false) : Validator.err false p3 p2 p1 c = 0 := by
  rw [err_zero_iff, (ice_facts (show p1 < 256 by omega) hc).2.2.1 h1 hn]
  unfold m23; simp; omega

theorem ok_na {E : Nat → Nat → Nat → Nat → Bool} (hE : Comp E) (hE' : Sound E) (hS : Swap E)
    {bs : List Nat} (hb : Bytes bs) (hc : ∀ i, Chk bs i) {p : Nat} {s : CS} (h : OK bs p s) :
    OK bs (p + 64) (naStep E s bs p) := by
  refine ⟨?_, pi_na hE' hS hb h.2⟩
  simp only [naStep, h.1, Bool.false_or]
  obtain ⟨-, i1, i2, i3, i4, i5⟩ := h.2 h.1
  refine anyIn_of fun j _ _ => ?_
  rcases i5 with i5 | ⟨i5, l3, l2, l1⟩
  · rw [carry_real s bs p i5 _ 3 (by omega) (by omega), carry_real s bs p i5 _ 2 (by omega) (by omega),
      carry_real s bs p i5 _ 1 (by omega) (by omega)]
    exact e_at hE hb hc (p + j)
  · -- stale bytes
    rw [i5] at i1
    obtain ⟨w1, w2, w3⟩ := isInc_lt i1.symm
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
    have hbyte : carry s bs p j 1 < 256 := by
      unfold carry
      repeat' split
      all_goals first | exact getD_byte bs hb _ | omega
    have hk := hc (p + j)
    unfold Chk at hk
    by_cases h3 : 3 ≤ j
    · rw [same 3 h3, same 2 (by omega), same 1 (by omega)]; exact e_at hE hb hc (p + j)
    have s3 := (stale 3 (by omega) (by omega)).1
    refine hE _ _ _ _ hbyte (getD_byte bs hb _) (fun h => by omega) ?_
    have o3 := old 3 (by omega) (by omega)
    by_cases h0 : j = 0
    · have o2 := old 2 (by omega) (by omega)
      have o1 := old 1 (by omega) (by omega)
      refine err_whole ((stale 1 (by omega) (by omega)).2.2 (by omega))
        ((stale 2 (by omega) (by omega)).2.1 (by omega)) s3 (getD_byte bs hb _) ?_
      have hz := (err_zero_iff false _ _ _ _).mp hk
      unfold m23 at hz
      rw [ite_eq_right (by simp; omega)] at hz
      have kk := List.all_eq_true.mp ice_ok' _ (List.mem_range.mpr (pb_byte bs hb (p + j) 1))
      have kk := List.all_eq_true.mp kk _ (List.mem_range.mpr (getD_byte bs hb (p + j)))
      simp only [Bool.and_eq_true, Bool.or_eq_true, bne_iff_ne, ne_eq, beq_iff_eq] at kk
      rw [(kk.1.resolve_left (fun hh => hh hz)).1]
      simp; omega
    · rw [same 1 (by omega)]
      rw [err_zero_iff] at hk ⊢
      rw [hk]
      have b3 : decide (0xF0 ≤ pb bs (p + j) 3) = decide (0xF0 ≤ carry s bs p j 3) :=
        decide_eq_decide.mpr (by omega)
      have b2 : decide (0xE0 ≤ pb bs (p + j) 2) = decide (0xE0 ≤ carry s bs p j 2) := by
        by_cases h2 : 2 ≤ j
        · rw [same 2 h2]
        · have := old 2 (by omega) (by omega)
          have := (stale 2 (by omega) (by omega)).2.1 (by omega)
          exact decide_eq_decide.mpr (by omega)
      rw [b3, b2]

theorem ok_nx {E : Nat → Nat → Nat → Nat → Bool} (hE : Comp E) (hE' : Sound E) (hS : Swap E)
    {bs : List Nat} (hb : Bytes bs) (hc : ∀ i, Chk bs i) {p : Nat} {s : CS} (h : OK bs p s) :
    OK bs (p + 64) (nxStep E s bs p) := by
  unfold nxStep; split
  · rename_i ha; exact ok_asc hb hc h (by omega) (asc_lt ha)
  · exact ok_na hE hE' hS hb hc h

theorem ok_start (bs : List Nat) : OK bs 0 cs0 := ⟨rfl, pi_start bs⟩

theorem ok_end {bs : List Nat} (hb : Bytes bs) (hc : ∀ i, Chk bs i) {p : Nat} {s : CS}
    (h : OK bs p s) (hp : bs.length ≤ p) : (!(s.err || s.inc)) = true := by
  rw [h.1, ok_inc h (whole_end hb hc hp)]; rfl

/-! ## `validate_long` -/

theorem remainder_complete {E : Nat → Nat → Nat → Nat → Bool} (hE : Comp E) (hE' : Sound E)
    (hS : Swap E) {w : Nat} (hw : 3 ≤ w) {bs : List Nat} (hb : Bytes bs) (hc : ∀ i, Chk bs i) {idx : Nat} {s : CS}
    (h : OK bs idx s) (h1 : idx < bs.length) (h2 : bs.length ≤ idx + 64) :
    remainder E w bs idx s = true := by
  unfold remainder
  simp only
  split
  · split
    · rw [h.1, reg_ok hE hb hc (Or.inr (Or.inr ⟨rfl, by omega⟩)),
        lastOk_of (n := bs.length) (by omega) (whole_end hb hc (Nat.le_refl _))]
      rfl
    · rename_i ha
      have ha' : bs.getD idx 0 < 0x80 := by
        cases e : asc bs (bs.length - 64) bs.length
        · rw [e] at ha
          simp only [Bool.not_false, Bool.true_and, Bool.not_eq_true] at ha
          simpa using anyIn_false ha idx (Nat.le_refl _) h1
        · exact asc_lt e idx (by omega) h1
      rw [h.1, ok_inc h (whole_at hb hc ha')]; rfl
  split
  · exact ok_end hb hc (ok_nx hE hE' hS hb hc h) (by omega)
  · omega

theorem longF_complete {E : Nat → Nat → Nat → Nat → Bool} (hE : Comp E) (hE' : Sound E) (hS : Swap E)
    {w : Nat} (hw : 3 ≤ w) {bs : List Nat} (hb : Bytes bs) (hc : ∀ i, Chk bs i) : ∀ f idx next s, OK bs idx s →
    idx < bs.length → bs.length < idx + f → longF E w bs f idx next s = true := by
  intro f
  induction f with
  | zero => intro _ _ _ _ h1 h2; omega
  | succ f ih =>
    intro idx next s h hi hf
    unfold longF
    simp only
    split
    · rename_i hfull
      generalize hj : (if asc bs idx (idx + 64) then asciiSkip bs bs.length (idx + 64) else idx) = j
      generalize hs : (if asc bs idx (idx + 64) then ascStep s else s) = s1
      have key : OK bs j s1 ∧ j < bs.length ∧ idx ≤ j := by
        cases ha : asc bs idx (idx + 64)
        · rw [ha] at hj hs
          simp only [Bool.false_eq_true, ite_false] at hj hs
          subst hj; subst hs; exact ⟨h, hi, Nat.le_refl _⟩
        · rw [ha] at hj hs
          simp only [ite_true] at hj hs
          obtain ⟨p1, p2, p3⟩ := asciiSkip_spec bs bs.length (idx + 64) (by omega)
          rw [hj] at p1 p2 p3
          subst hs
          refine ⟨ok_asc hb hc h (by omega) fun i i1 i2 => ?_, p2, by omega⟩
          by_cases hi : i < idx + 64
          · exact asc_lt ha i i1 hi
          · exact p3 i (by omega) i2
      split
      · have hn := ok_na hE hE' hS hb hc key.1
        split
        · rw [hn.1]
          simp only [Bool.false_eq_true, ite_false]
          exact ih _ _ _ hn (by omega) (by omega)
        · exact ih _ _ _ hn (by omega) (by omega)
      · exact remainder_complete hE hE' hS hw hb hc key.1 key.2.1 (by omega)
    · exact remainder_complete hE hE' hS hw hb hc h hi (by omega)

theorem genVB_complete {E : Nat → Nat → Nat → Nat → Bool} (hE : Comp E) (hE' : Sound E) (hS : Swap E)
    {w ms : Nat} (hw : 3 ≤ w) {short : List Nat → Bool} {bs : List Nat} (hs : 1 ≤ bs.length → short bs = true) (hb : Bytes bs)
    (hv : Valid8 bs) : genVB E w ms short bs = true := by
  unfold genVB
  split
  · rcases Nat.eq_zero_or_pos bs.length with h0 | h0
    · simp [h0]
    · rw [hs h0, Bool.or_true]
  · exact longF_complete hE hE' hS hw hb (chk_all hb hv) _ _ _ _ (ok_start bs) (by omega) (by omega)

/-! ## `utf8_run_validator` -/

theorem shrink_ge (B : Nat) (bs : List Nat) (p : Nat) : ∀ f b, 1 ≤ b → 1 ≤ shrink B bs p f b := by
  intro f
  induction f with
  | zero => intro b h; exact h
  | succ f ih =>
    intro b h
    unfold shrink
    split
    · exact ih _ (by omega)
    · exact h

theorem shrink_le (B : Nat) (bs : List Nat) (p : Nat) : ∀ f b, shrink B bs p f b ≤ b := by
  intro f
  induction f with
  | zero => intro b; exact Nat.le_refl _
  | succ f ih =>
    intro b
    unfold shrink
    split
    · have := ih (b / 2); omega
    · exact Nat.le_refl _

theorem nextRun_le (B maxRun : Nat) (bs : List Nat) (run p : Nat) :
    (nextRun B maxRun bs run p).1 * B ≤ bs.length - p := by
  unfold nextRun; simp only
  have := Nat.div_mul_le_self (bs.length - p) B
  have := Nat.mul_le_mul_right B (Nat.min_le_right run ((bs.length - p) / B))
  omega

theorem narRuns_le {bs : List Nat} (B maxRun : Nat) (two : Bool) : ∀ f p run ascii, p ≤ bs.length →
    (narRuns B maxRun bs two f p run ascii).2.1 ≤ bs.length := by
  intro f
  induction f with
  | zero => intro p run a h; exact h
  | succ f ih =>
    intro p run ascii h
    have := nextRun_le B maxRun bs run p
    unfold narRuns
    split
    · simp only
      split
      · exact ih _ _ _ (by omega)
      · exact h
    · exact h

/-- `narrow_runs` ends before its fuel: it stops at a run that is not narrow
with a block left, or after at least one block. -/
theorem narRuns_prog {bs : List Nat} {two : Bool} {B maxRun : Nat} (hB : 1 ≤ B) (hm : 1 ≤ maxRun) :
    ∀ f p run ascii, 1 ≤ run → bs.length < p + f →
      1 ≤ (narRuns B maxRun bs two f p run ascii).2.2 ∧
      p ≤ (narRuns B maxRun bs two f p run ascii).2.1 ∧
      ((narRuns B maxRun bs two f p run ascii).1 = false →
        (narRuns B maxRun bs two f p run ascii).2.1 + B ≤ bs.length) ∧
      ((narRuns B maxRun bs two f p run ascii).1 = true → p + B ≤ bs.length → ascii = false →
        p + B ≤ (narRuns B maxRun bs two f p run ascii).2.1) ∨ (f = 0 ∧ bs.length < p) := by
  intro f
  induction f with
  | zero => intro p run a _ h; exact Or.inr ⟨rfl, by omega⟩
  | succ f ih =>
    intro p run ascii hr hf
    left
    unfold narRuns
    split
    · rename_i hcond
      have hblk : 1 ≤ (nextRun B maxRun bs run p).1 := by
        unfold nextRun; simp only
        have : 1 ≤ (bs.length - p) / B := (Nat.le_div_iff_mul_le hB).mpr (by omega)
        omega
      have hle : (nextRun B maxRun bs run p).1 * B ≤ bs.length - p := by
        unfold nextRun; simp only
        have := Nat.div_mul_le_self (bs.length - p) B
        have := Nat.mul_le_mul_right B (Nat.min_le_right run ((bs.length - p) / B))
        omega
      have hnr : 1 ≤ (nextRun B maxRun bs run p).2 := by unfold nextRun; simp only; split <;> omega
      simp only
      split
      · rcases ih (p + (nextRun B maxRun bs run p).1 * B) (nextRun B maxRun bs run p).2
          (asc bs p (p + (nextRun B maxRun bs run p).1 * B)) hnr (by have := Nat.mul_le_mul_right B hblk; omega) with ⟨a, b, c, -⟩ | ⟨-, b⟩
        · have := Nat.mul_le_mul_right B hblk
          exact ⟨a, by omega, c, fun _ _ _ => by omega⟩
        · have := Nat.mul_le_mul_right B hblk
          omega
      · exact ⟨hnr, Nat.le_refl _, fun _ => hcond.1, fun h => by cases h⟩
    · rename_i hcond
      refine ⟨by simp only; split <;> omega, Nat.le_refl _, fun h => (by simp only at h; cases h),
        fun _ h1 h2 => absurd ⟨h1, h2⟩ hcond⟩

theorem blocksBad_ok {E : Nat → Nat → Nat → Nat → Bool} (hE : Comp E) {bs : List Nat} (hb : Bytes bs)
    (hc : ∀ i, Chk bs i) {B p b : Nat} (hp : 3 ≤ p) : blocksBad E B bs p b = false :=
  anyIn_of fun _ _ _ => reg_ok hE hb hc (Or.inr (Or.inr ⟨rfl, by omega⟩))

theorem runF_complete {E : Nat → Nat → Nat → Nat → Bool} (hE : Comp E) {w B : Nat} (hw : 3 ≤ w) (hwB : w ≤ B)
    (s1 s2 s3 : Nat) (h2 : 1 ≤ s2) (h3 : 1 ≤ s3) {bs : List Nat} (hb : Bytes bs) (hc : ∀ i, Chk bs i)
    (hn : B + w ≤ bs.length) :
    ∀ f p run streak penalty wait, 3 ≤ p → 1 ≤ run → p ≤ bs.length → bs.length < p + f →
      runF E w B s1 s2 s3 bs f p false run streak penalty wait = true := by
  have hB : 1 ≤ B := by omega
  intro f
  induction f with
  | zero => intro _ _ _ _ _ _ _ _ h; omega
  | succ f ih =>
    intro p run streak penalty wait hp hr hpn hf
    unfold runF
    simp only
    split
    · rename_i hfull
      split
      · rename_i ha
        rw [lastOk_of (by omega) (whole_at hb hc (asc_lt ha p (Nat.le_refl _) (by omega)))]
        simp only [Bool.not_true, Bool.or_self, Bool.false_eq_true, ite_false]
        split
        · have hh := blockSkip_spec bs (2 * B) bs.length (p + 2 * B) (by omega)
          exact ih _ _ _ _ _ (by omega) (by omega) (by omega) (by omega)
        · exact ih _ _ _ _ _ (by omega) (by omega) (by omega) (by omega)
      split
      · rw [reg_ok hE hb hc (Or.inr (Or.inr ⟨rfl, by omega⟩))]
        simp only [Bool.or_self, Bool.false_eq_true, ite_false]
        exact ih _ _ _ _ _ (by omega) (by split <;> omega) (by omega) (by omega)
      · generalize htwo : (!anyIn p (p + B) fun i => decide (0xE0 ≤ bs.getD i 0)) = two
        generalize htr : (decide (wait = 0) && (!anyIn p (p + B) fun i => decide (0xF0 ≤ bs.getD i 0)) &&
          canStart two bs p) = tried
        generalize hr' : (if tried = true then narRuns B s3 bs two (bs.length + 1) p run false
          else (false, p, run)) = r
        have key : 1 ≤ r.2.2 ∧ p ≤ r.2.1 ∧ (r.1 = false → r.2.1 + B ≤ bs.length) ∧
            (r.1 = true → p + B ≤ r.2.1 ∧ r.2.1 ≤ bs.length) := by
          cases tried
          · simp only [Bool.false_eq_true, ite_false] at hr'
            subst hr'
            exact ⟨hr, Nat.le_refl _, fun _ => hfull, fun h => by cases h⟩
          · simp only [ite_true] at hr'
            subst hr'
            rcases narRuns_prog (bs := bs) (two := two) hB h3 (bs.length + 1) p run false hr (by omega) with
              ⟨a, b, c, d⟩ | ⟨h, -⟩
            · exact ⟨a, b, c, fun h => ⟨d h hfull rfl, narRuns_le B s3 two _ p run false hpn⟩⟩
            · omega
        obtain ⟨k1, k2, k3, k4⟩ := key
        split
        · rename_i hv
          have := k4 hv
          exact ih _ _ _ _ _ (by omega) k1 (by omega) (by omega)
        · rename_i hv
          have hle := k3 (by simpa using hv)
          have hq : 1 ≤ (bs.length - r.2.1) / B := (Nat.le_div_iff_mul_le hB).mpr (by omega)
          have hb1 : 1 ≤ (nextRun B s3 bs r.2.2 r.2.1).1 := by unfold nextRun; simp only; omega
          have hb2 : (nextRun B s3 bs r.2.2 r.2.1).1 ≤ (bs.length - r.2.1) / B := by
            unfold nextRun; exact Nat.min_le_right _ _
          have hs1 := shrink_ge B bs r.2.1 (nextRun B s3 bs r.2.2 r.2.1).1 _ hb1
          have hs2 := shrink_le B bs r.2.1 (nextRun B s3 bs r.2.2 r.2.1).1 (nextRun B s3 bs r.2.2 r.2.1).1
          have hs3 := Nat.mul_le_mul_right B hs1
          have hs4 := Nat.mul_le_mul_right B (Nat.le_trans hs2 hb2)
          have hs5 := Nat.div_mul_le_self (bs.length - r.2.1) B
          rw [blocksBad_ok hE hb hc (by omega)]
          simp only [Bool.or_self, Bool.false_eq_true, ite_false]
          refine ih _ _ _ _ _ (by omega) ?_ (by omega) (by omega)
          unfold nextRun; simp only; split <;> omega
    · rw [reg_ok hE hb hc (Or.inr (Or.inr ⟨rfl, by omega⟩)),
        lastOk_of (n := bs.length) (by omega) (whole_end hb hc (Nat.le_refl _)),
        stepAll_of _ _ (by omega) (fuel_ok (by omega)) (fun j hj => by
          rw [reg_ok hE hb hc (Or.inr (Or.inr ⟨rfl, by omega⟩))]; rfl)]
      simp

theorem runFrom_complete {E : Nat → Nat → Nat → Nat → Bool} (hE : Comp E) {w B : Nat} (hw : 3 ≤ w)
    (hB : w ≤ B) (s1 s2 s3 : Nat) (h2 : 1 ≤ s2) (h3 : 1 ≤ s3) {bs : List Nat} (hb : Bytes bs)
    (hc : ∀ i, Chk bs i) (hn : B + w ≤ bs.length) (al : Bool) (a : Nat) {p : Nat} (hp : p = 0 ∨ w ≤ p)
    (hpn : p ≤ bs.length) : runFrom E w B s1 s2 s3 bs al a p = true := by
  unfold runFrom
  simp only
  rw [reg_ok hE hb hc (Or.inl ⟨rfl, rfl⟩), ite_eq_right (by simp)]
  generalize hq : (if p = 0 then B else p) = q
  have key : w ≤ q ∧ q ≤ bs.length := by split at hq <;> omega
  split
  · rename_i ha
    have hm := Nat.mod_lt (a + q) (show w > 0 by omega)
    rw [reg_ok hE hb hc (Or.inr (Or.inr ⟨rfl, by omega⟩))]
    exact runF_complete hE hw hB s1 s2 s3 h2 h3 hb hc hn _ _ _ _ _ _ (by omega) (by omega) (by omega) (by omega)
  · exact runF_complete hE hw hB s1 s2 s3 h2 h3 hb hc hn _ _ _ _ _ _ (by omega) (by omega) (by omega) (by omega)

theorem runVB_complete {E : Nat → Nat → Nat → Nat → Bool} (hE : Comp E) {w B : Nat} (hw : 3 ≤ w)
    (hB : w ≤ B) (s1 s2 s3 : Nat) (h2 : 1 ≤ s2) (h3 : 1 ≤ s3) {bs : List Nat} (hb : Bytes bs)
    (hn : B + w ≤ bs.length) (al : Bool) (a : Nat) (hv : Valid8 bs) :
    runVB E w B s1 s2 s3 bs al a = true := by
  obtain ⟨k1, k2, -⟩ := runStart_spec hw hB bs al a
  unfold runVB
  simp only
  rw [runFrom_complete hE hw hB s1 s2 s3 h2 h3 hb (chk_all hb hv) hn al a k2 k1, Bool.or_true]

/-! ## icelake -/

theorem iceShortF_complete {bs : List Nat} (hb : Bytes bs) (hc : ∀ i, Chk bs i) : ∀ f i s, OK bs i s →
    bs.length < i + f → 1 ≤ f → iceShortF bs f i s = true := by
  intro f
  induction f with
  | zero => intro _ _ _ _ h; omega
  | succ f ih =>
    intro i s h hf _
    have hn := ok_nx comp_ice sound_ice swap_ice hb hc h
    unfold iceShortF
    split
    · exact ih _ _ hn (by omega) (by omega)
    split
    · exact ok_end hb hc hn (by omega)
    · exact ok_end hb hc h (by omega)

theorem iceBlock_complete {bs : List Nat} (hb : Bytes bs) (hv : Valid8 bs) : iceBlock bs = true := by
  have hc := chk_all hb hv
  have s1 := ok_nx comp_ice sound_ice swap_ice hb hc (ok_start bs)
  unfold iceBlock
  simp only
  split
  · rfl
  split
  · rw [Bool.or_eq_true]; exact Or.inr (ok_end hb hc s1 (by omega))
  split
  · rfl
  split
  · split
    · exact ok_end hb hc (ok_nx comp_ice sound_ice swap_ice hb hc s1) (by omega)
    · exact ok_end hb hc s1 (by omega)
  · exact iceShortF_complete hb hc _ _ _ (ok_start bs) (by omega) (by omega)

theorem singleF_complete {bs : List Nat} (hb : Bytes bs) (hc : ∀ i, Chk bs i) (hn : 67 ≤ bs.length) :
    ∀ f p s, OK bs p s → bs.length < p + f → 1 ≤ f → singleF bs f p s = true := by
  intro f
  induction f with
  | zero => intro _ _ _ _ h; omega
  | succ f ih =>
    intro p s h hf _
    unfold singleF
    split
    · exact ih _ _ (ok_na comp_ice sound_ice swap_ice hb hc h) (by omega) (by omega)
    · rw [h.1, reg_ok comp_ice hb hc (Or.inr (Or.inr ⟨rfl, by omega⟩)),
        lastOk_of (n := bs.length) (by omega) (whole_end hb hc (Nat.le_refl _))]
      simp

theorem iceRun_complete (a : Nat) {bs : List Nat} (hb : Bytes bs) (hn : 192 ≤ bs.length) (hv : Valid8 bs) :
    iceRun a bs = true := by
  have hc := chk_all hb hv
  obtain ⟨k1, k2, k3⟩ := runStart_spec (w := 64) (B := 128) (by decide) (by decide) bs true a
  unfold iceRun
  simp only [Bool.or_eq_true]
  right
  split
  · refine singleF_complete hb hc (by omega) _ _ cs0 ?_ (by omega) (by omega)
    rcases k2 with k2 | k2
    · rw [k2]; exact ok_start bs
    · have := ok_asc hb hc (ok_start bs) (q := runStart 64 128 bs true a) (by omega) (fun i _ i2 => k3 i i2)
      simpa [ascStep, cs0] using this
  · exact runFrom_complete comp_ice (by decide) (by decide) 1 2 4 (by decide) (by decide) hb hc hn true a k2 k1

theorem iceVB_complete (a : Nat) {bs : List Nat} (hb : Bytes bs) (hv : Valid8 bs) : iceVB a bs = true := by
  unfold iceVB
  split
  · rename_i hn; exact iceRun_complete a hb hn hv
  · exact iceBlock_complete hb hv

/-! ## rvv -/

/-- The scalar validator accepts valid input. -/
theorem scalar_complete {ys : List Nat} (hb : Bytes ys) (hv : Valid8 ys) : (scalarV ys).ok = true := by
  cases h : (scalarV ys).ok
  · exfalso
    obtain ⟨h1, h2, -, h4⟩ := (ReplacementMore.vwcF_spec ys.length ys hb (Nat.le_refl _)).2 h
    generalize (ReplacementMore.vwcF ys.length ys).2.1 = p at *
    unfold Valid8 at hv h2
    rw [← List.take_append_drop p ys, run_append, h2] at hv
    cases e : ys.drop p with
    | nil => have := congrArg List.length e; simp at this; omega
    | cons b r =>
      rw [e] at hv h4
      obtain ⟨k, u, hd, -⟩ := ReplacementMore.dchar_of_valid b r hv
      rw [h4] at hd; cases hd
  · rfl

theorem rvvVB_complete (pick : Nat → Nat) {bs : List Nat} (hb : Bytes bs) (hv : Valid8 bs) :
    rvvVB pick bs = true := by
  refine scalar_complete (ReplacementMore.bytes_drop hb _) ?_
  have h1 := rvvCount_spec pick hb
  unfold Valid8 at *
  rw [← List.take_append_drop (rvvCount pick bs) bs, run_append, h1] at hv
  exact hv
end SafetyMargins.ShortValidate

namespace SafetyMargins.ValidateUtf8
open SafetyMargins SafetyMargins.Validator SafetyMargins.ValidExact SafetyMargins.ValidatorSound
open SafetyMargins.ShortValidate
open SafetyMargins.ReplacementMore (Bytes)
set_option autoImplicit false

/-- `V` accepts valid UTF-8 and nothing else, at any length. -/
def Decides (V : List Nat → Bool) : Prop := ∀ ys, Bytes ys → (V ys = true ↔ Valid8 ys)

theorem genericVB_complete (xm : Bool) (w : Nat) (hw : w = 16 ∨ w = 32) (ys : List Nat) (hb : Bytes ys)
    (hv : Valid8 ys) : genericVB xm w ys = true :=
  genVB_complete (comp_gen xm) (sound_gen xm) (swap_err xm) (by omega)
    (fun h1 => shortG_complete (comp_gen xm) w hw ys hb h1 hv) hb hv

theorem x86VB_complete (w : Nat) (hw : w = 16 ∨ w = 32) (ys : List Nat) (hb : Bytes ys)
    (hv : Valid8 ys) : genVB (genE false) w 128 (shortX w) ys = true :=
  genVB_complete (comp_gen false) (sound_gen false) (swap_err false) (by omega)
    (fun h1 => shortX_complete w hw ys hb h1 hv) hb hv

theorem armVB_complete (ys : List Nat) (hb : Bytes ys) (hv : Valid8 ys) : armVB ys = true := by
  unfold armVB
  split
  · exact runVB_complete comp_arm (by decide) (by decide) 5 2 16 (by decide) (by decide) hb (by omega) false 0 hv
  · exact genericVB_complete true 16 (Or.inl rfl) ys hb hv

/-! ## `aligned_split::all` -/

def zeroCont : Bool := (List.range 256).all fun c => !isCont c || Validator.err false 0 0 0 c != 0
theorem zero_cont : zeroCont = true := by decide +kernel

theorem chk_all_zero {bs : List Nat} (hc : ∀ i, Chk bs i) : isCont (bs.getD 0 0) = false := by
  have hk := hc 0
  unfold Chk at hk
  have e : ∀ k, 1 ≤ k → pb bs 0 k = 0 := by intro k hk; unfold pb; rw [ite_eq_right (by omega)]
  rw [e 3 (by omega), e 2 (by omega), e 1 (by omega)] at hk
  cases h : isCont (bs.getD 0 0)
  · rfl
  · exfalso
    have hlt : bs.getD 0 0 < 256 := by simp only [isCont, Bool.and_eq_true, decide_eq_true_eq] at h; omega
    have k := List.all_eq_true.mp zero_cont _ (List.mem_range.mpr hlt)
    rw [h, hk] at k; cases k

/-- In valid UTF-8, one of four bytes in a row is not a continuation byte. -/
theorem no_four {bs : List Nat} (hb : Bytes bs) (hc : ∀ i, Chk bs i) (i : Nat)
    (h0 : isCont (bs.getD i 0) = true) (h1 : isCont (bs.getD (i + 1) 0) = true)
    (h2 : isCont (bs.getD (i + 2) 0) = true) (h3 : isCont (bs.getD (i + 3) 0) = true) : False := by
  have hk := (err_zero_iff false _ _ _ _).mp (hc (i + 3))
  have e : ∀ k, k ≤ 3 → pb bs (i + 3) k = bs.getD (i + 3 - k) 0 := by
    intro k hk; unfold pb; rw [ite_eq_left (by omega)]
  rw [e 3 (by omega), e 2 (by omega), e 1 (by omega)] at hk
  simp only [Nat.add_sub_cancel, show i + 3 - 2 = i + 1 by omega, show i + 3 - 1 = i + 2 by omega] at hk
  rw [(ice_facts (getD_byte bs hb _) (getD_byte bs hb _)).2.2.2 h2 h3] at hk
  simp only [isCont, Bool.and_eq_true, decide_eq_true_eq] at h0 h1
  unfold m23 at hk
  rw [decide_eq_false (show ¬ 0xF0 ≤ bs.getD i 0 by omega),
    decide_eq_false (show ¬ 0xE0 ≤ bs.getD (i + 1) 0 by omega), ite_eq_right (by decide)] at hk
  cases hk

/-- A cut where no character is pending cuts valid UTF-8 into two valid parts. -/
theorem cut_valid {bs : List Nat} (hb : Bytes bs) (hv : Valid8 bs) {h : Nat} (hn : h ≤ bs.length)
    (hw : Whole bs h) : Valid8 (bs.take h) ∧ Valid8 (bs.drop h) := by
  have hc := chk_all hb hv
  have g : ∀ i, i < h → (bs.take h).getD i 0 = bs.getD i 0 := by
    intro i hi
    simp only [List.getD_eq_getElem?_getD, List.getElem?_take_of_lt hi]
  have hp : ∀ i k, i ≤ h → 1 ≤ k → pb (bs.take h) i k = pb bs i k := by
    intro i k hi hk; unfold pb; split
    · exact g _ (by omega)
    · rfl
  have hl : (bs.take h).length = h := by rw [List.length_take]; omega
  have h1 : Valid8 (bs.take h) := by
    refine cover _ (ReplacementMore.bytes_take hb _) (fun i hi => ?_) ?_
    · rw [hl] at hi
      have := hc i
      unfold Chk at *
      rwa [hp i 3 (by omega) (by omega), hp i 2 (by omega) (by omega), hp i 1 (by omega) (by omega), g i hi]
    · rw [hl]
      unfold Whole at *
      rwa [hp h 3 (by omega) (by omega), hp h 2 (by omega) (by omega), hp h 1 (by omega) (by omega)]
  refine ⟨h1, ?_⟩
  unfold Valid8 at *
  rw [← List.take_append_drop h bs, run_append, h1] at hv
  exact hv

/-- Valid UTF-8 does not start with a continuation byte. -/
theorem first_cont {bs : List Nat} (hc : ∀ i, Chk bs i) {p : Nat} (hp : p < 3)
    (hh : ∀ i, i < p → isCont (bs.getD i 0) = true) (h : isCont (bs.getD p 0) = true) : False := by
  have h0 : isCont (bs.getD 0 0) = true := by
    rcases Nat.eq_zero_or_pos p with e | e
    · subst e; exact h
    · exact hh 0 e
  have := (chk_all_zero hc)
  rw [this] at h0; cases h0

theorem skipCont_whole {bs : List Nat} (hb : Bytes bs) (hc : ∀ i, Chk bs i) : ∀ f p, p ≤ bs.length →
    (∀ i, p + f ≤ i + 3 → i < p → isCont (bs.getD i 0) = true) → f ≤ 3 →
    skipCont bs f p ≤ bs.length ∧ Whole bs (skipCont bs f p) := by
  intro f
  induction f with
  | zero =>
    intro p hp hh _
    refine ⟨hp, ?_⟩
    show Whole bs p
    by_cases hn : bs.length ≤ p
    · exact whole_end hb hc hn
    refine whole_of_chk hb (hc p) (Bool.eq_false_iff.mpr fun h3 => ?_)
    by_cases h3p : 3 ≤ p
    · obtain ⟨t, rfl⟩ := Nat.exists_eq_add_of_le' h3p
      exact no_four hb hc t (hh t (by omega) (by omega)) (hh (t + 1) (by omega) (by omega))
        (hh (t + 2) (by omega) (by omega)) h3
    · exact first_cont hc (by omega) (fun i hi => hh i (by omega) hi) h3
  | succ f ih =>
    intro p hp hh hf
    unfold skipCont
    split
    · rename_i hcond
      refine ih (p + 1) (by omega) (fun i i1 i2 => ?_) (by omega)
      by_cases e : i = p
      · subst e; exact hcond.2
      · exact hh i (by omega) (by omega)
    · rename_i hcond
      refine ⟨hp, ?_⟩
      by_cases hn : bs.length ≤ p
      · exact whole_end hb hc hn
      · exact whole_of_chk hb (hc p) (Bool.eq_false_iff.mpr fun h => hcond ⟨by omega, h⟩)

theorem splitAll_complete {F : Nat → List Nat → Bool}
    (hF : ∀ a ys, Bytes ys → Valid8 ys → F a ys = true) (a : Nat) {ys : List Nat} (hb : Bytes ys)
    (hv : Valid8 ys) : splitAll F a ys = true := by
  have key : utf8Head a ys = 0 ∨ utf8Head a ys ≤ ys.length ∧ Whole ys (utf8Head a ys) := by
    unfold utf8Head
    split
    · exact Or.inl rfl
    · have hm := Nat.mod_lt a (show 64 > 0 by decide)
      exact Or.inr (skipCont_whole hb (chk_all hb hv) 3 _ (by omega) (fun i i1 i2 => by omega) (Nat.le_refl _))
  unfold splitAll
  simp only
  rcases key with k | ⟨k1, k2⟩
  · rw [k]; simpa using hF a ys hb hv
  · obtain ⟨c1, c2⟩ := cut_valid hb hv k1 k2
    rw [hF a _ (ReplacementMore.bytes_take hb _) c1, hF _ _ (ReplacementMore.bytes_drop hb _) c2]
    simp

theorem westmereVB_complete (a : Nat) (ys : List Nat) (hb : Bytes ys) (hv : Valid8 ys) :
    westmereVB a ys = true := by
  unfold westmereVB
  split
  · rcases Nat.eq_zero_or_pos ys.length with h0 | h0
    · simp [h0]
    · rw [shortX_complete 16 (Or.inl rfl) ys hb h0 hv, Bool.or_true]
  · refine splitAll_complete (fun a ys hb hv => ?_) a hb hv
    unfold westmereU
    split
    · exact runVB_complete (comp_gen false) (by decide) (by decide) 1 2 4 (by decide) (by decide) hb (by omega) false a hv
    · exact x86VB_complete 16 (Or.inl rfl) ys hb hv

theorem haswellVB_complete (a : Nat) (ys : List Nat) (hb : Bytes ys) (hv : Valid8 ys) :
    haswellVB a ys = true := by
  unfold haswellVB
  split
  · rcases Nat.eq_zero_or_pos ys.length with h0 | h0
    · simp [h0]
    · rw [shortX_complete 32 (Or.inr rfl) ys hb h0 hv, Bool.or_true]
  · refine splitAll_complete (fun a ys hb hv => ?_) a hb hv
    unfold haswellU
    split
    · exact runVB_complete (comp_gen false) (by decide) (by decide) 1 2 4 (by decide) (by decide) hb (by omega) true a hv
    · exact x86VB_complete 32 (Or.inr rfl) ys hb hv

/-- **`validate_utf8` accepts valid UTF-8 and nothing else, at every length
and on every kernel**: arm64, westmere, haswell and icelake for every address
`a` of the input, ppc64, lsx, lasx, rvv for every `vl`, and fallback. -/
theorem validate_utf8_iff : Decides armVB ∧ (∀ a, Decides (westmereVB a)) ∧ (∀ a, Decides (haswellVB a)) ∧
    (∀ a, Decides (iceVB a)) ∧
    Decides (genericVB false 16) ∧ Decides (genericVB true 16) ∧ Decides (genericVB true 32) ∧
    (∀ pick, Decides (rvvVB pick)) ∧ Decides fun ys => (ReplacementMore.scalarV ys).ok :=
  ⟨fun ys hb => ⟨armVB_sound hb, armVB_complete ys hb⟩,
    fun a ys hb => ⟨westmereVB_sound a hb, westmereVB_complete a ys hb⟩,
    fun a ys hb => ⟨haswellVB_sound a hb, haswellVB_complete a ys hb⟩,
    fun a _ hb => ⟨iceVB_sound a hb, iceVB_complete a hb⟩,
    fun ys hb => ⟨genericVB_sound false 16 (Or.inl rfl) hb, genericVB_complete false 16 (Or.inl rfl) ys hb⟩,
    fun ys hb => ⟨genericVB_sound true 16 (Or.inl rfl) hb, genericVB_complete true 16 (Or.inl rfl) ys hb⟩,
    fun ys hb => ⟨genericVB_sound true 32 (Or.inr rfl) hb, genericVB_complete true 32 (Or.inr rfl) ys hb⟩,
    fun pick _ hb => ⟨rvvVB_sound pick hb, rvvVB_complete pick hb⟩,
    fun _ hb => ⟨scalar_valid hb, scalar_complete hb⟩⟩

end SafetyMargins.ValidateUtf8
