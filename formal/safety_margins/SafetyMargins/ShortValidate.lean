import SafetyMargins.IcelakeValidator
namespace SafetyMargins.ShortValidate
open SafetyMargins SafetyMargins.Validator SafetyMargins.ValidExact SafetyMargins.ValidatorSound
open SafetyMargins.ReplacementMore (Bytes)
open SafetyMargins.IcelakeValidator (ext3 scan_any scan_last)
set_option autoImplicit false
set_option linter.unusedSimpArgs false

/-! # 1. Checks at positions

A SIMD validator loads its registers in any order and overlapping; what
matters is the set of positions it checks, each byte against the three bytes
before it in the input. -/

/-- The byte `k` places before position `i`, zero before the input. -/
def pb (bs : List Nat) (i k : Nat) : Nat := if k ≤ i then bs.getD (i - k) 0 else 0

/-- Position `i` passes the check of the lookup algorithm (`Validator.err`). -/
def Chk (bs : List Nat) (i : Nat) : Prop :=
  Validator.err false (pb bs i 3) (pb bs i 2) (pb bs i 1) (bs.getD i 0) = 0

/-- Every position below `k` passes. -/
def Upto (bs : List Nat) (k : Nat) : Prop := ∀ i, i < k → Chk bs i

/-- The three bytes before `k` do not ask for more bytes. -/
def Whole (bs : List Nat) (k : Nat) : Prop := pb bs k 1 < 0xC0 ∧ pb bs k 2 < 0xE0 ∧ pb bs k 3 < 0xF0

theorem getD_byte (bs : List Nat) (hb : Bytes bs) (j : Nat) : bs.getD j 0 < 256 := by
  rw [List.getD_eq_getElem?_getD]
  cases e : bs[j]? with
  | none => simp
  | some v => simpa using hb v (List.mem_of_getElem? e)

theorem pb_byte (bs : List Nat) (hb : Bytes bs) (i k : Nat) : pb bs i k < 256 := by
  unfold pb; split
  · exact getD_byte bs hb _
  · omega

theorem ext3_pb (bs : List Nat) (j k : Nat) (hk : k ≤ 3) : ext3 0 0 0 bs (j + (3 - k)) = pb bs j k := by
  unfold ext3 pb
  split
  · rename_i h
    obtain ⟨t, rfl⟩ := Nat.exists_eq_add_of_le h
    rw [show k + t + (3 - k) = t + 1 + 1 + 1 by omega, show k + t - k = t by omega]; rfl
  · rename_i h
    have : j + (3 - k) < 3 := by omega
    generalize j + (3 - k) = m at *
    rcases m with _ | _ | _ | m <;> first | rfl | omega

theorem scan_upto (bs : List Nat) (h : Upto bs bs.length) :
    (scan false 0 0 0 bs).1 = false ∧
    (scan false 0 0 0 bs).2 = (pb bs bs.length 3, pb bs bs.length 2, pb bs bs.length 1) := by
  constructor
  · rw [scan_any, List.any_eq_false]
    intro j hj
    have := h j (List.mem_range.mp hj)
    unfold Chk at this
    rw [← ext3_pb bs j 3 (by omega), ← ext3_pb bs j 2 (by omega), ← ext3_pb bs j 1 (by omega)] at this
    have e : ext3 0 0 0 bs (j + 3) = bs.getD j 0 := rfl
    rw [e]
    simpa using this
  · rw [scan_last, ← ext3_pb bs _ 3 (by omega), ← ext3_pb bs _ 2 (by omega), ← ext3_pb bs _ 1 (by omega)]
    rfl

/-- **Every position checked and nothing pending: valid.** -/
theorem cover (bs : List Nat) (hb : Bytes bs) (h : Upto bs bs.length)
    (hw : Whole bs bs.length) : Valid8 bs := by
  obtain ⟨h1, h2⟩ := scan_upto bs h
  have hs := scan_sound false bs [] 0 0 0 inv_nil hb h1
  rw [h2, List.nil_append] at hs
  obtain ⟨w1, w2, w3⟩ := hw
  exact gs_end (s := ⟨pb bs bs.length 3, pb bs bs.length 2, pb bs bs.length 1, false, false⟩)
    ⟨rfl, by simp only [isInc]; symm; simp; omega, hs⟩ rfl

/-- The error bits of a pair of bytes: what a byte without error says. -/
theorem sc_facts (p1 c : Nat) (h1 : p1 < 256) (hc : c < 256) (h : sc p1 c = 0 ∨ sc p1 c = 0x80) :
    (sc p1 c = 0x80 → isCont p1 = true ∧ isCont c = true) ∧
    (0xC0 ≤ p1 → isCont c = true) := by
  have hp := pairOK_of p1 c h1 hc
  unfold pairOK at hp
  rcases h with h | h <;> rw [h] at hp ⊢ <;> revert hp <;>
    cases isCont c <;> cases hcp : isCont p1 <;> simp <;> simp [isCont] at hcp <;> omega

theorem chk_facts {p3 p2 p1 c : Nat} (h1 : p1 < 256) (hc : c < 256)
    (h : Validator.err false p3 p2 p1 c = 0) :
    (0xC0 ≤ p1 → isCont c = true) ∧
    (isCont c = false → p1 < 0xC0 ∧ p2 < 0xE0 ∧ p3 < 0xF0) := by
  have hz := (err_zero_iff false p3 p2 p1 c).mp h
  have hs := sc_facts p1 c h1 hc (by rw [hz]; split <;> simp)
  refine ⟨hs.2, fun hn => ?_⟩
  have hp : p1 < 0xC0 := by
    refine Nat.lt_of_not_le fun hh => ?_
    rw [hs.2 hh] at hn; cases hn
  refine ⟨hp, ?_⟩
  have hm : m23 false (decide (0xF0 ≤ p3)) (decide (0xE0 ≤ p2)) = false := by
    cases e : m23 false (decide (0xF0 ≤ p3)) (decide (0xE0 ≤ p2))
    · rfl
    · rw [e] at hz
      have := (hs.1 (by simpa using hz)).2
      rw [hn] at this; cases this
  unfold m23 at hm
  simp at hm
  omega

/-- The check passes, given that a leading byte before the last one was followed
by a continuation byte (which the checks of the previous positions say). -/
def LP (p3 p2 p1 c : Nat) : Prop :=
  (0xC0 ≤ p3 → isCont p2 = true) → (0xE0 ≤ p3 → isCont p1 = true) →
    (0xC0 ≤ p2 → isCont p1 = true) →
    Validator.err false p3 p2 p1 c = 0

theorem upto_ext {bs : List Nat} (hb : Bytes bs) {p q : Nat} (h : Upto bs p)
    (hl : ∀ i, p ≤ i → i < q → LP (pb bs i 3) (pb bs i 2) (pb bs i 1) (bs.getD i 0)) :
    Upto bs q := by
  have e2 : ∀ i k, pb bs (i + 1) (k + 1) = pb bs i k := by
    intro i k; unfold pb
    by_cases h1 : k ≤ i
    · rw [ite_eq_left (by omega), ite_eq_left h1, show i + 1 - (k + 1) = i - k by omega]
    · rw [ite_eq_right (by omega), ite_eq_right h1]
  have key : ∀ i, Chk bs i → 0xC0 ≤ pb bs (i + 1) 2 → isCont (pb bs (i + 1) 1) = true := by
    intro i hc hh
    have := (chk_facts (pb_byte bs hb i 1) (getD_byte bs hb i) hc).1
    rw [e2] at hh ⊢; exact this hh
  suffices ∀ i, i < q → (∀ j, j ≤ i → Chk bs j) from fun i hi => this i hi i (Nat.le_refl _)
  intro i
  induction i with
  | zero =>
    intro hi j hj
    obtain rfl : j = 0 := by omega
    by_cases hp : 0 < p
    · exact h 0 hp
    · exact hl 0 (by omega) hi (by intro h; simp [pb] at h)
        (by intro h; simp [pb] at h) (by intro h; simp [pb] at h)
  | succ i ih =>
    intro hi j hj
    have ih := ih (by omega)
    by_cases hji : j ≤ i
    · exact ih j hji
    obtain rfl : j = i + 1 := by omega
    by_cases hp : i + 1 < p
    · exact h _ hp
    · refine hl _ (by omega) hi ?_ ?_ (key i (ih i (Nat.le_refl _)))
      · intro hh
        cases i with
        | zero => simp [pb] at hh
        | succ i =>
          rw [e2] at hh ⊢
          exact key i (ih i (by omega)) hh
      · intro hh
        rw [e2] at hh
        have hc := ih i (Nat.le_refl _)
        cases hcc : isCont (pb bs (i + 1) 1)
        · have e0 : pb bs (i + 1) 1 = bs.getD i 0 := by
            unfold pb; rw [ite_eq_left (by omega)]; rfl
          rw [e0] at hcc
          have := ((chk_facts (pb_byte bs hb i 1) (getD_byte bs hb i) hc).2 hcc).2.1
          omega
        · rfl

theorem upto_mono {bs : List Nat} {p q : Nat} (h : Upto bs p) (hq : q ≤ p) :
    Upto bs q := fun i hi => h i (by omega)

/-- A byte that is not a continuation byte and passes: nothing was pending. -/
theorem whole_of_chk {bs : List Nat} (hb : Bytes bs) {i : Nat} (h : Chk bs i)
    (hn : isCont (bs.getD i 0) = false) : Whole bs i := by
  obtain ⟨a, b, c⟩ := (chk_facts (pb_byte bs hb i 1) (getD_byte bs hb i) h).2 hn
  exact ⟨a, b, c⟩

theorem whole_zero (bs : List Nat) : Whole bs 0 := by simp [Whole, pb]

/-- After an ASCII byte with nothing pending before it, nothing is pending. -/
theorem whole_succ {bs : List Nat} {i : Nat} (h : Whole bs i) (ha : bs.getD i 0 < 0x80) :
    Whole bs (i + 1) := by
  obtain ⟨h1, h2, h3⟩ := h
  unfold Whole pb at *
  refine ⟨?_, ?_, ?_⟩
  · rw [ite_eq_left (by omega)]; simp only [Nat.add_sub_cancel]; omega
  · split
    · rw [ite_eq_left (by omega)] at h1
      rw [show i + 1 - 2 = i - 1 by omega]; omega
    · omega
  · split
    · rw [ite_eq_left (by omega)] at h2
      rw [show i + 1 - 3 = i - 2 by omega]; omega
    · omega

def asciiScOK : Bool := (List.range 0xC0).all fun p => (List.range 0x80).all fun c => sc p c == 0
theorem ascii_sc : asciiScOK = true := by decide +kernel

theorem chk_ascii {p3 p2 p1 c : Nat} (h1 : p1 < 0xC0) (h2 : p2 < 0xE0) (h3 : p3 < 0xF0)
    (hc : c < 0x80) : Validator.err false p3 p2 p1 c = 0 := by
  rw [err_zero_iff]
  have h := ascii_sc
  unfold asciiScOK at h
  have h := List.all_eq_true.mp h p1 (List.mem_range.mpr h1)
  have h := List.all_eq_true.mp h c (List.mem_range.mpr hc)
  rw [beq_iff_eq.mp h]
  have a : decide (0xF0 ≤ p3) = false := by simp; omega
  have b : decide (0xE0 ≤ p2) = false := by simp; omega
  rw [a, b]; rfl

/-- **ASCII bytes with nothing pending before them pass.** -/
theorem ascii_ext {bs : List Nat} {p : Nat} (h : Upto bs p) (hw : Whole bs p) :
    ∀ q, p ≤ q → (∀ i, p ≤ i → i < q → bs.getD i 0 < 0x80) → Upto bs q ∧ Whole bs q := by
  intro q hpq
  induction q with
  | zero => intro _; obtain rfl : p = 0 := by omega
            exact ⟨h, hw⟩
  | succ q ih =>
    intro ha
    by_cases hq : p = q + 1
    · subst hq; exact ⟨h, hw⟩
    obtain ⟨i1, i2⟩ := ih (by omega) (fun i a b => ha i a (by omega))
    have hc := ha q (by omega) (by omega)
    refine ⟨fun i hi => ?_, whole_succ i2 hc⟩
    by_cases hiq : i < q
    · exact i1 i hiq
    · obtain rfl : i = q := by omega
      exact chk_ascii i2.1 i2.2.1 i2.2.2 hc

theorem ascii_valid (bs : List Nat) (h : ∀ i, i < bs.length → bs.getD i 0 < 0x80) : Valid8 bs := by
  refine run_ascii bs ?_
  simp only [allAscii, List.all_eq_true, decide_eq_true_eq]
  intro b hb
  obtain ⟨i, hi, rfl⟩ := List.mem_iff_getElem.mp hb
  have := h i hi
  rwa [List.getD_eq_getElem?_getD, List.getElem?_eq_getElem hi] at this

/-- **Zeros after the input stand for the end-of-input check**: if the input is
checked with at least one zero after it, it is valid. -/
theorem cover_zero (bs : List Nat) (hb : Bytes bs) (m : Nat)
    (h : Upto (bs ++ List.replicate (m + 1) 0) (bs.length + 1)) : Valid8 bs := by
  have g : ∀ i, i ≤ bs.length → (bs ++ List.replicate (m + 1) 0).getD i 0 = bs.getD i 0 := by
    intro i hi
    simp only [List.getD_eq_getElem?_getD]
    by_cases h' : i < bs.length
    · rw [List.getElem?_append_left h']
    · obtain rfl : i = bs.length := by omega
      rw [List.getElem?_append_right (Nat.le_refl _), List.getElem?_eq_none (Nat.le_refl _)]
      simp
  have hp : ∀ i k, i ≤ bs.length → pb (bs ++ List.replicate (m + 1) 0) i k = pb bs i k := by
    intro i k hi; unfold pb; split
    · exact g _ (by omega)
    · rfl
  have h' : ∀ i, i < bs.length + 1 → Chk bs i := by
    intro i hi
    have := h i hi
    unfold Chk at *
    rwa [hp i 3 (by omega), hp i 2 (by omega), hp i 1 (by omega), g i (by omega)] at this
  refine cover bs hb (fun i hi => h' i (by omega)) ?_
  refine whole_of_chk hb (h' bs.length (by omega)) ?_
  simp [List.getD_eq_getElem?_getD, isCont]

/-! # 2. The per-byte checks of the kernels -/

theorem lp_err (xm : Bool) {p3 p2 p1 c : Nat} (h : Validator.err xm p3 p2 p1 c = 0) :
    LP p3 p2 p1 c := by
  intro h1 _ _
  rw [err_zero_iff] at h ⊢
  rw [h]
  have : m23 xm (decide (0xF0 ≤ p3)) (decide (0xE0 ≤ p2)) =
      m23 false (decide (0xF0 ≤ p3)) (decide (0xE0 ≤ p2)) := by
    cases xm
    · rfl
    · unfold m23
      by_cases a : 0xF0 ≤ p3
      · have := h1 (by omega)
        simp only [isCont, Bool.and_eq_true, decide_eq_true_eq] at this
        have b : ¬ 0xE0 ≤ p2 := by omega
        simp [a, b]
      · simp [a]
  rw [this]

/-- `arm_utf8_errors` (src/arm64/arm_utf8_vector_ops.h:72-82): the same tables
with the bits of `TOO_SHORT` and `TWO_CONTS` exchanged (:11-68), and
`vaddq_u8` of the pair bits and of `0xFF` where a third or fourth byte is due. -/
def armHi : List Nat := [2, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 1, 0xA0, 0x80, 0x94, 0xC8]
def armLo : List Nat := [0xE7, 0xA3, 0x83, 0x83, 0x8B, 0xCB, 0xCB, 0xCB, 0xCB, 0xCB, 0xCB, 0xCB,
  0xCB, 0xDB, 0xCB, 0xCB]
def armHi2 : List Nat := [0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x67, 0x2F, 0x3B, 0x3B,
  0x80, 0x80, 0x80, 0x80]
def armSC (p1 c : Nat) : Nat :=
  armHi.getD (p1 / 16) 0 &&& armLo.getD (p1 % 16) 0 &&& armHi2.getD (c / 16) 0
def armErr (p3 p2 p1 c : Nat) : Nat :=
  (armSC p1 c + (if 0xE0 ≤ p2 ∨ 0xF0 ≤ p3 then 0xFF else 0)) % 256

def armOK : Bool := (List.range 256).all fun p => (List.range 256).all fun c =>
  decide (armSC p c < 256) && (armSC p c != 0 || sc p c == 0) && (armSC p c != 1 || sc p c == 0x80)
theorem arm_ok : armOK = true := by decide +kernel

theorem lp_arm {p3 p2 p1 c : Nat} (h1 : p1 < 256) (hc : c < 256) (h : armErr p3 p2 p1 c = 0) :
    LP p3 p2 p1 c := by
  intro _ _ _
  rw [err_zero_iff]
  have k := arm_ok
  unfold armOK at k
  have k := List.all_eq_true.mp k p1 (List.mem_range.mpr h1)
  have k := List.all_eq_true.mp k c (List.mem_range.mpr hc)
  simp only [Bool.and_eq_true, decide_eq_true_eq, Bool.or_eq_true, bne_iff_ne, ne_eq,
    beq_iff_eq] at k
  obtain ⟨⟨k1, k2⟩, k3⟩ := k
  unfold armErr at h
  unfold m23
  split at h
  · rename_i hd
    have : armSC p1 c = 1 := by omega
    rw [ite_eq_left (by simpa using hd)]
    exact k3.resolve_left (fun hh => hh this)
  · rename_i hd
    have : armSC p1 c = 0 := by omega
    rw [ite_eq_right (by simpa using hd)]
    exact k2.resolve_left (fun hh => hh this)

/-- `second_bounds` (src/icelake/icelake_utf8_validation.inl.cpp:124-130). -/
def bounds : List Nat :=
  [0xc0, 0xc0] ++ List.replicate 30 0x80 ++ [0xa0] ++ List.replicate 12 0x80 ++ [0x20] ++
    [0x80, 0x80, 0x90, 0x80, 0x80, 0x80, 0x10] ++ List.replicate 11 0xc0

/-- The sign bit of the error byte of icelake (`block_checker::check_next_input`,
src/icelake/icelake_utf8_validation.inl.cpp:168-193; `utf8_vector_ops::errors`,
src/icelake/icelake_utf8_vector_ops.h:64-74), bit 7 of each byte operation:
`_mm512_ternarylogic_epi32` with `0xfe` is `a | b | c`, with `0x6a`
`(a & b) ^ c`, with `0xea` `(a & b) | c`; `_mm512_permutexvar_epi8` reads the
low 6 bits of the index. -/
def iceE (p3 p2 p1 c : Nat) : Bool :=
  let bit7 := fun b : Nat => decide (0x80 ≤ b)
  let lead := bit7 (p1 - 0x40)
  let expected := lead || bit7 (p2 - 0x60) || bit7 (p3 - 0x70)
  let mismatch := (bit7 c && bit7 ((c + 0x40) % 256)) != expected
  let delta := bit7 ((c + 256 - bounds.getD (p1 % 64) 0) % 256)
  (delta && lead) || mismatch

def iceBoundsOK : Bool := (List.range 256).all fun p => (List.range 256).all fun c =>
  let cont := isCont c
  let bad := decide (0x80 ≤ (c + 256 - bounds.getD (p % 64) 0) % 256)
  ((decide (0x80 ≤ c) && decide (0x80 ≤ (c + 0x40) % 256)) == cont) &&
  (!(decide (0xC0 ≤ p) && cont && !bad) || sc p c == 0) &&
  (!(decide (p < 0xC0) && !cont) || sc p c == 0) &&
  (!(isCont p && cont) || sc p c == 0x80)
theorem ice_bounds_ok : iceBoundsOK = true := by decide +kernel

theorem ice_facts {p c : Nat} (hp : p < 256) (hc : c < 256) :
    (decide (0x80 ≤ c) && decide (0x80 ≤ (c + 0x40) % 256)) = isCont c ∧
    (0xC0 ≤ p → isCont c = true →
      decide (0x80 ≤ (c + 256 - bounds.getD (p % 64) 0) % 256) = false → sc p c = 0) ∧
    (p < 0xC0 → isCont c = false → sc p c = 0) ∧
    (isCont p = true → isCont c = true → sc p c = 0x80) := by
  have k := ice_bounds_ok
  unfold iceBoundsOK at k
  have k := List.all_eq_true.mp k p (List.mem_range.mpr hp)
  have k := List.all_eq_true.mp k c (List.mem_range.mpr hc)
  simp only [Bool.and_eq_true, beq_iff_eq] at k
  obtain ⟨⟨⟨k1, k2⟩, k3⟩, k4⟩ := k
  refine ⟨k1, fun a b d => ?_, fun a b => ?_, fun a b => ?_⟩
  · rw [b, d] at k2; simpa [a] using k2
  · rw [b] at k3; simpa [a] using k3
  · rw [a, b] at k4; simpa using k4

/-- `c` is a continuation byte exactly when one is due, and it is in the range
its leading byte allows. -/
theorem lp_of_expected {p3 p2 p1 c : Nat} (h1 : p1 < 256) (hc : c < 256)
    (he : isCont c = true ↔ 0xC0 ≤ p1 ∨ 0xE0 ≤ p2 ∨ 0xF0 ≤ p3)
    (hs : 0xC0 ≤ p1 → isCont c = true → sc p1 c = 0) : LP p3 p2 p1 c := by
  intro _ l31 l2
  obtain ⟨-, -, f3, f4⟩ := ice_facts h1 hc
  rw [err_zero_iff]
  unfold m23
  by_cases hd : 0xE0 ≤ p2 ∨ 0xF0 ≤ p3
  · rw [ite_eq_left (by simpa using hd)]
    have hcc : isCont c = true := he.mpr (Or.inr hd)
    by_cases h2 : 0xC0 ≤ p2
    · exact f4 (l2 h2) hcc
    · have h3 : 0xF0 ≤ p3 := by omega
      exact f4 (l31 (by omega)) hcc
  · rw [ite_eq_right (by simpa using hd)]
    by_cases h2 : 0xC0 ≤ p1
    · exact hs h2 (he.mpr (Or.inl h2))
    · refine f3 (by omega) ?_
      cases e : isCont c
      · rfl
      · have := he.mp e; omega

theorem lp_ice {p3 p2 p1 c : Nat} (h1 : p1 < 256) (h2 : p2 < 256) (h3 : p3 < 256) (hc : c < 256)
    (h : iceE p3 p2 p1 c = false) : LP p3 p2 p1 c := by
  obtain ⟨f1, f2, -, -⟩ := ice_facts h1 hc
  unfold iceE at h
  simp only [Bool.or_eq_false_iff, bne_eq_false_iff_eq] at h
  obtain ⟨hd, hm⟩ := h
  rw [f1] at hm
  have b1 : decide (0x80 ≤ p1 - 0x40) = decide (0xC0 ≤ p1) := decide_eq_decide.mpr (by omega)
  have b2 : decide (0x80 ≤ p2 - 0x60) = decide (0xE0 ≤ p2) := decide_eq_decide.mpr (by omega)
  have b3 : decide (0x80 ≤ p3 - 0x70) = decide (0xF0 ≤ p3) := decide_eq_decide.mpr (by omega)
  rw [b1, b2, b3] at hm
  rw [b1] at hd
  refine lp_of_expected h1 hc ?_ (fun a b => f2 a b ?_)
  · rw [hm]; simp [or_assoc]
  · simpa [a] using hd

/-- The checks do not depend on the exact bytes before a position when none of
them asks for more: a stale carried register is as good as the ASCII bytes
that follow it. -/
def Swap (E : Nat → Nat → Nat → Nat → Bool) : Prop :=
  ∀ p3 p2 p1 q3 q2 q1 c, p3 < 256 → p2 < 256 → p1 < 256 → q3 < 256 → q2 < 256 → q1 < 256 → c < 256 →
    (p3 = q3 ∨ p3 < 0xF0 ∧ q3 < 0xF0) → (p2 = q2 ∨ p2 < 0xE0 ∧ q2 < 0xE0) →
    (p1 = q1 ∨ p1 < 0xC0 ∧ q1 < 0x80 ∧ p2 < 0xE0 ∧ p3 < 0xF0) →
    E p3 p2 p1 c = false → E q3 q2 q1 c = false

theorem swap_ice : Swap iceE := by
  intro p3 p2 p1 q3 q2 q1 c _ _ _ _ _ _ _ h3 h2 h1 h
  unfold iceE at *
  simp only [Bool.or_eq_false_iff] at h ⊢
  have b3 : decide (0x80 ≤ p3 - 0x70) = decide (0x80 ≤ q3 - 0x70) := decide_eq_decide.mpr (by omega)
  have b2 : decide (0x80 ≤ p2 - 0x60) = decide (0x80 ≤ q2 - 0x60) := decide_eq_decide.mpr (by omega)
  have b1 : decide (0x80 ≤ p1 - 0x40) = decide (0x80 ≤ q1 - 0x40) := decide_eq_decide.mpr (by omega)
  rw [b1, b2, b3] at h
  refine ⟨?_, h.2⟩
  rcases h1 with rfl | h1
  · exact h.1
  · have : decide (0x80 ≤ q1 - 0x40) = false := by simp; omega
    rw [this, Bool.and_false]

def swapOK : Bool := (List.range 0xC0).all fun p => (List.range 256).all fun c =>
  sc p c != 0 || !isCont c
def swapOK2 : Bool := (List.range 0x80).all fun q => (List.range 256).all fun c =>
  sc q c == 0 || isCont c
theorem swap_ok : swapOK = true := by decide +kernel
theorem swap_ok2 : swapOK2 = true := by decide +kernel

theorem swap_err (xm : Bool) : Swap (fun p3 p2 p1 c => Validator.err xm p3 p2 p1 c != 0) := by
  intro p3 p2 p1 q3 q2 q1 c _ _ _ _ _ _ hc h3 h2 h1 h
  simp only [bne_eq_false_iff_eq] at h ⊢
  rw [err_zero_iff] at h ⊢
  have b3 : decide (0xF0 ≤ p3) = decide (0xF0 ≤ q3) := decide_eq_decide.mpr (by omega)
  have b2 : decide (0xE0 ≤ p2) = decide (0xE0 ≤ q2) := decide_eq_decide.mpr (by omega)
  rw [b3, b2] at h
  rcases h1 with rfl | h1
  · exact h
  · have a3 : decide (0xF0 ≤ q3) = false := by simp; omega
    have a2 : decide (0xE0 ≤ q2) = false := by simp; omega
    have hm : m23 xm false false = false := by cases xm <;> rfl
    rw [a3, a2, hm] at h ⊢
    simp only [Bool.false_eq_true, ite_false] at h ⊢
    have k := swap_ok
    unfold swapOK at k
    have k := List.all_eq_true.mp k p1 (List.mem_range.mpr h1.1)
    have k := List.all_eq_true.mp k c (List.mem_range.mpr hc)
    rw [h] at k
    have k2 := swap_ok2
    unfold swapOK2 at k2
    have k2 := List.all_eq_true.mp k2 q1 (List.mem_range.mpr h1.2.1)
    have k2 := List.all_eq_true.mp k2 c (List.mem_range.mpr hc)
    cases e : isCont c
    · rw [e] at k2; simpa using k2
    · rw [e] at k; simp at k

/-! # 3. Registers and loops -/

/-- Some `i` with `a ≤ i < b` has `f i`. -/
def anyIn (a b : Nat) (f : Nat → Bool) : Bool := (List.range (b - a)).any fun j => f (a + j)

theorem anyIn_false {a b : Nat} {f : Nat → Bool} (h : anyIn a b f = false) :
    ∀ i, a ≤ i → i < b → f i = false := by
  intro i h1 h2
  unfold anyIn at h
  rw [List.any_eq_false] at h
  have := h (i - a) (List.mem_range.mpr (by omega))
  rw [show a + (i - a) = i by omega] at this
  simpa using this

/-- The bytes `[a, b)` are ASCII. -/
def asc (bs : List Nat) (a b : Nat) : Bool := !anyIn a b fun i => decide (0x80 ≤ bs.getD i 0)

theorem asc_lt {bs : List Nat} {a b : Nat} (h : asc bs a b = true) :
    ∀ i, a ≤ i → i < b → bs.getD i 0 < 0x80 := by
  intro i h1 h2
  unfold asc at h
  simp only [Bool.not_eq_true'] at h
  have := anyIn_false h i h1 h2
  simpa using this

/-- `for (size_t i = i0; i + w < n; i += w)`, with a condition that has to hold
in every iteration (the first argument is fuel). -/
def stepAll (f : Nat → Bool) (w n : Nat) : Nat → Nat → Bool
  | 0, _ => false
  | k + 1, i => if i + w < n then f i && stepAll f w n k (i + w) else true

theorem stepAll_cov {f : Nat → Bool} {w n : Nat} : ∀ k i, stepAll f w n k i = true →
    ∀ q, i ≤ q → q + w < n → ∃ j, i ≤ j ∧ f j = true ∧ j ≤ q ∧ q < j + w := by
  intro k
  induction k with
  | zero => intro i h; simp [stepAll] at h
  | succ k ih =>
    intro i h q h1 h2
    unfold stepAll at h
    rw [ite_eq_left (by omega), Bool.and_eq_true] at h
    by_cases hq : q < i + w
    · exact ⟨i, Nat.le_refl _, h.1, h1, hq⟩
    · obtain ⟨j, a, b, c, d⟩ := ih _ h.2 q (by omega) h2
      exact ⟨j, by omega, b, c, d⟩

/-- The byte `k` places before lane `j` of the register loaded at `p`: from the
register before it, or zero (`z`) when that register is `splat(0)`
(`prev<k>`, or loads at `p - k`). -/
def lane (bs : List Nat) (p : Nat) (z : Bool) (j k : Nat) : Nat :=
  if z = true ∧ j < k then 0 else bs.getD (p + j - k) 0

/-- One register of `w` bytes at `p`: some lane from `lo` on has an error. -/
def reg (E : Nat → Nat → Nat → Nat → Bool) (bs : List Nat) (p : Nat) (z : Bool) (lo w : Nat) : Bool :=
  anyIn lo w fun j => E (lane bs p z j 3) (lane bs p z j 2) (lane bs p z j 1) (bs.getD (p + j) 0)

/-- What a per-byte check has to say. -/
def Sound (E : Nat → Nat → Nat → Nat → Bool) : Prop :=
  ∀ p3 p2 p1 c, p3 < 256 → p2 < 256 → p1 < 256 → c < 256 → E p3 p2 p1 c = false → LP p3 p2 p1 c

/-- `check_multibyte_lengths` (src/generic/utf8_validation/utf8_lookup4_algorithm.h),
and `sse_errors`, `errors_at` (src/generic/utf8_validation/utf8_short_x86.h:45-86, :112-119),
which are the same check with `xm = false`. -/
def genE (xm : Bool) (p3 p2 p1 c : Nat) : Bool := Validator.err xm p3 p2 p1 c != 0
def armE (p3 p2 p1 c : Nat) : Bool := armErr p3 p2 p1 c != 0

theorem sound_gen (xm : Bool) : Sound (genE xm) := fun _ _ _ _ _ _ _ _ h =>
  lp_err xm (by simpa [genE] using h)
theorem sound_arm : Sound armE := fun _ _ _ _ _ _ h1 hc h => lp_arm h1 hc (by simpa [armE] using h)
theorem sound_ice : Sound iceE := fun _ _ _ _ h3 h2 h1 hc h => lp_ice h1 h2 h3 hc h

def LPat (bs : List Nat) (i : Nat) : Prop :=
  LP (pb bs i 3) (pb bs i 2) (pb bs i 1) (bs.getD i 0)

theorem reg_lp {E : Nat → Nat → Nat → Nat → Bool} (hE : Sound E) {bs : List Nat} (hb : Bytes bs)
    {p : Nat} {z : Bool} {lo w : Nat} (h : reg E bs p z lo w = false)
    (hz : (z = true ∧ p = 0) ∨ (z = true ∧ 3 ≤ lo) ∨ (z = false ∧ 3 ≤ p)) :
    ∀ i, p + lo ≤ i → i < p + w → LPat bs i := by
  intro i h1 h2
  have := anyIn_false h (i - p) (by omega) (by omega)
  have e : ∀ k, k ≤ 3 → lane bs p z (i - p) k = pb bs i k := by
    intro k hk
    unfold lane pb
    rw [show p + (i - p) = i by omega]
    by_cases hj : i - p < k
    · rcases hz with ⟨a, b⟩ | ⟨a, b⟩ | ⟨a, b⟩
      · rw [ite_eq_left ⟨a, hj⟩, ite_eq_right (by omega)]
      · omega
      · rw [ite_eq_right (by simp [a]), ite_eq_left (by omega)]
    · rw [ite_eq_right (by simp [hj]), ite_eq_left (by omega)]
  rw [e 3 (by omega), e 2 (by omega), e 1 (by omega), show p + (i - p) = i by omega] at this
  exact hE _ _ _ _ (pb_byte bs hb i 3) (pb_byte bs hb i 2) (pb_byte bs hb i 1) (getD_byte bs hb i) this

/-- `is_incomplete` of the register that ends at `n`, clear. -/
def lastOk (bs : List Nat) (n : Nat) : Bool :=
  !isInc (bs.getD (n - 3) 0) (bs.getD (n - 2) 0) (bs.getD (n - 1) 0)

theorem lastOk_whole {bs : List Nat} {n : Nat} (h3 : 3 ≤ n) (h : lastOk bs n = true) : Whole bs n := by
  unfold lastOk isInc at h
  simp only [Bool.not_eq_true', Bool.or_eq_false_iff, decide_eq_false_iff_not] at h
  unfold Whole pb
  rw [ite_eq_left (by omega), ite_eq_left (by omega), ite_eq_left (by omega)]
  omega

/-- A stack buffer of `m` zero bytes after copies that write byte `j` of the
input at byte `j` for the `j` with `cov j`. -/
def copied (cov : Nat → Bool) (bs : List Nat) (m : Nat) : List Nat :=
  (List.range m).map fun j => if cov j then bs.getD j 0 else 0

theorem copied_eq {cov : Nat → Bool} {bs : List Nat} {m : Nat} (hm : bs.length ≤ m)
    (hc : ∀ j, j < m → (cov j = true ↔ j < bs.length)) :
    copied cov bs m = bs ++ List.replicate (m - bs.length) 0 := by
  apply List.ext_getElem?
  intro j
  unfold copied
  by_cases hj : j < m
  · rw [List.getElem?_map, List.getElem?_range hj]
    simp only [Option.map_some]
    by_cases hl : j < bs.length
    · rw [ite_eq_left ((hc j hj).mpr hl), List.getElem?_append_left hl, List.getD_eq_getElem?_getD,
        List.getElem?_eq_getElem hl]; rfl
    · rw [ite_eq_right (fun h => hl ((hc j hj).mp h)), List.getElem?_append_right (by omega),
        List.getElem?_replicate, ite_eq_left (by omega)]
  · rw [List.getElem?_eq_none (by simp; omega), List.getElem?_eq_none (by simp; omega)]

theorem bytes_pad {bs : List Nat} (hb : Bytes bs) (m : Nat) : Bytes (bs ++ List.replicate m 0) := by
  intro b h
  rcases List.mem_append.mp h with h | h
  · exact hb b h
  · rw [List.eq_of_mem_replicate h]; decide

theorem valid_of_pad {bs : List Nat} {m : Nat} (h : Valid8 (bs ++ List.replicate m 0)) : Valid8 bs := by
  unfold Valid8 at *
  rw [run_append] at h
  exact run_ascii_zero _ _ (fun b hb => by rw [List.eq_of_mem_replicate hb]; decide) h

/-! # 4. `validate_short` (src/generic/utf8_validation/utf8_short.h) -/

/-- The ASCII test (src/generic/utf8_validation/utf8_short.h:47-76); between 33 bytes and one register there is none
(:57). -/
def asciiShort (w : Nat) (bs : List Nat) : Bool :=
  let n := bs.length
  if w ≤ n then asc bs (n - w) n && stepAll (fun i => asc bs i (i + w)) w n (n + 1) 0
  else if 16 ≤ n then decide (n ≤ 32) && (asc bs 0 8 && asc bs 8 16 && asc bs (n - 16) (n - 8) &&
    asc bs (n - 8) n)
  else if 8 ≤ n then asc bs 0 8 && asc bs (n - 8) n
  else if 4 ≤ n then asc bs 0 4 && asc bs (n - 4) n
  else asc bs 0 1 && asc bs (n / 2) (n / 2 + 1) && asc bs (n - 1) n

theorem asciiShort_sound (w : Nat) (bs : List Nat) (h1 : 1 ≤ bs.length)
    (h : asciiShort w bs = true) : ∀ i, i < bs.length → bs.getD i 0 < 0x80 := by
  intro i hi
  unfold asciiShort at h
  simp only at h
  split at h
  · rw [Bool.and_eq_true] at h
    by_cases hq : i + w < bs.length
    · obtain ⟨j, -, a, b, c⟩ := stepAll_cov _ _ h.2 i (Nat.zero_le _) hq
      exact asc_lt a i b c
    · exact asc_lt h.1 i (by omega) hi
  split at h
  · simp only [Bool.and_eq_true, decide_eq_true_eq] at h
    obtain ⟨h0, ⟨⟨a, b⟩, c⟩, d⟩ := h
    by_cases h8 : i < 8
    · exact asc_lt a i (by omega) h8
    by_cases h16 : i < 16
    · exact asc_lt b i (by omega) h16
    by_cases h24 : i < bs.length - 8
    · exact asc_lt c i (by omega) h24
    · exact asc_lt d i (by omega) hi
  split at h
  · rw [Bool.and_eq_true] at h
    by_cases h8 : i < 8
    · exact asc_lt h.1 i (by omega) h8
    · exact asc_lt h.2 i (by omega) hi
  split at h
  · rw [Bool.and_eq_true] at h
    by_cases h8 : i < 4
    · exact asc_lt h.1 i (by omega) h8
    · exact asc_lt h.2 i (by omega) hi
  · simp only [Bool.and_eq_true] at h
    by_cases h8 : i < 1
    · exact asc_lt h.1.1 i (by omega) h8
    by_cases h9 : i = bs.length - 1
    · exact asc_lt h.2 i (by omega) hi
    · exact asc_lt h.1.2 i (by omega) (by omega)

/-- `copy_short` (:20-40): the bytes it writes. -/
def copyCov (w n j : Nat) : Bool :=
  let two := fun k => decide (j < k) || (decide (n - k ≤ j) && decide (j < n))
  if w ≤ n then two w else if 16 ≤ n then two 16 else if 8 ≤ n then two 8 else if 4 ≤ n then two 4
  else decide (j = 0) || decide (j = n / 2) || decide (j = n - 1)

/-- **`validate_short`** (:44-114) with registers of `w` bytes: the ASCII test;
two registers or more, the last one overlapping (:78-85); one register and at
least three bytes less than two, the second register checked with zeros before
it and its first `2w - n` lanes masked off (:86-102, `after_first`); else the
zero-padded copy (:103-111). -/
def shortG (E : Nat → Nat → Nat → Nat → Bool) (w : Nat) (bs : List Nat) : Bool :=
  let n := bs.length
  asciiShort w bs ||
  (if 2 * w ≤ n then
    !reg E bs 0 true 0 w && stepAll (fun i => !reg E bs i false 0 w) w n (n + 1) w &&
      !reg E bs (n - w) false 0 w && lastOk bs n
  else if w ≤ n ∧ n + 3 ≤ 2 * w then
    !reg E bs 0 true 0 w && !reg E bs (n - w) true (2 * w - n) w && lastOk bs n
  else
    let buf := copied (copyCov w n) bs (2 * w)
    !reg E buf 0 true 0 w && !reg E buf w false 0 w && lastOk buf (2 * w))

theorem upto_zero (bs : List Nat) : Upto bs 0 := fun i hi => absurd hi (Nat.not_lt_zero i)

/-- The registers at `0`, at the multiples of `w`, and the last one check every
byte. -/
theorem regs_cover {E : Nat → Nat → Nat → Nat → Bool} (hE : Sound E) {bs : List Nat} (hb : Bytes bs)
    {w : Nat} (hw : 3 ≤ w) (hn : 2 * w ≤ bs.length ∨ w + 3 ≤ bs.length) (h0 : reg E bs 0 true 0 w = false)
    (h1 : ∃ k, stepAll (fun i => !reg E bs i false 0 w) w bs.length k w = true)
    (h2 : reg E bs (bs.length - w) false 0 w = false) (h3 : lastOk bs bs.length = true) : Valid8 bs := by
  obtain ⟨k, h1⟩ := h1
  refine cover bs hb (upto_ext hb (upto_zero bs) (fun i _ hi => ?_)) (lastOk_whole (by omega) h3)
  by_cases a : i < w
  · exact reg_lp hE hb h0 (Or.inl ⟨rfl, rfl⟩) i (by omega) (by omega)
  by_cases b : i + w < bs.length
  · obtain ⟨j, c1, c2, c3, c4⟩ := stepAll_cov _ _ h1 i (by omega) b
    exact reg_lp hE hb (by simpa using c2) (Or.inr (Or.inr ⟨rfl, by omega⟩)) i (by omega) (by omega)
  · exact reg_lp hE hb h2 (Or.inr (Or.inr ⟨rfl, by omega⟩)) i (by omega) (by omega)

theorem shortG_sound {E : Nat → Nat → Nat → Nat → Bool} (hE : Sound E) (w : Nat) (hw : w = 16 ∨ w = 32)
    (bs : List Nat) (hb : Bytes bs) (h1 : 1 ≤ bs.length) (h : shortG E w bs = true) : Valid8 bs := by
  unfold shortG at h
  simp only [Bool.or_eq_true] at h
  rcases h with h | h
  · exact ascii_valid bs (asciiShort_sound w bs h1 h)
  split at h
  · rename_i hn
    simp only [Bool.and_eq_true, Bool.not_eq_true'] at h
    obtain ⟨⟨⟨a, b⟩, c⟩, d⟩ := h
    exact regs_cover hE hb (by omega) (Or.inl hn) a ⟨_, b⟩ c d
  split at h
  · rename_i hn
    simp only [Bool.and_eq_true, Bool.not_eq_true'] at h
    obtain ⟨⟨a, b⟩, c⟩ := h
    refine cover bs hb (upto_ext hb (upto_zero bs) (fun i _ hi => ?_)) (lastOk_whole (by omega) c)
    by_cases hi' : i < w
    · exact reg_lp hE hb a (Or.inl ⟨rfl, rfl⟩) i (by omega) (by omega)
    · exact reg_lp hE hb b (Or.inr (Or.inl ⟨rfl, by omega⟩)) i (by omega) (by omega)
  · rename_i hn1 hn2
    simp only [Bool.and_eq_true, Bool.not_eq_true'] at h
    have e := copied_eq (cov := copyCov w bs.length) (bs := bs) (m := 2 * w) (by omega) (by
      intro j hj
      unfold copyCov
      simp only
      repeat' split
      all_goals
        simp only [Bool.or_eq_true, Bool.and_eq_true, decide_eq_true_eq]
        omega)
    rw [e] at h
    obtain ⟨⟨a, b⟩, c⟩ := h
    have hb' := bytes_pad hb (2 * w - bs.length)
    have hl : (bs ++ List.replicate (2 * w - bs.length) 0).length = 2 * w := by simp; omega
    refine valid_of_pad (m := 2 * w - bs.length) (cover _ hb' ?_ ?_)
    · rw [hl]
      refine upto_ext hb' (upto_zero _) (fun i _ hi => ?_)
      by_cases hi' : i < w
      · exact reg_lp hE hb' a (Or.inl ⟨rfl, rfl⟩) i (by omega) (by omega)
      · exact reg_lp hE hb' b (Or.inr (Or.inr ⟨rfl, by omega⟩)) i (by omega) (by omega)
    · rw [hl]; exact lastOk_whole (by omega) c

/-! # 5. The x86 `validate_short` (src/generic/utf8_validation/utf8_short_x86.h) -/

/-- `is_ascii_under_64` (:22-43). -/
def asciiUnder64 (bs : List Nat) : Bool :=
  let n := bs.length
  if 32 ≤ n then asc bs 0 32 && asc bs (n - 32) n
  else if 16 ≤ n then asc bs 0 16 && asc bs (n - 16) n
  else if 8 ≤ n then asc bs 0 8 && asc bs (n - 8) n
  else if 4 ≤ n then asc bs 0 4 && asc bs (n - 4) n
  else asc bs 0 1 && asc bs (n / 2) (n / 2 + 1) && asc bs (n - 1) n

/-- `is_ascii_from_64` (:121-127). -/
def asciiFrom64 (bs : List Nat) : Bool :=
  let n := bs.length
  asc bs (n - 64) n && stepAll (fun i => asc bs i (i + 64)) 64 n (n + 1) 0

/-- The bytes of the register that `validate_under_16` (:129-143) builds from
two overlapping words: for more than 8 bytes, `load64(p + n - 8)` is shifted
down to start at byte 8. -/
def under16Cov (n j : Nat) : Bool :=
  if 8 < n then decide (j < 8) || (decide (8 ≤ j) && decide (j < n))
  else if 4 ≤ n then decide (j < 4) || (decide (n - 4 ≤ j) && decide (j < n))
  else decide (j = 0) || decide (j = n / 2) || decide (j = n - 1)

/-- `validate_short_non_ascii` (:145-171): the zero-padded register, which holds
at least one zero, so that no `is_incomplete` is needed; two 16-byte
registers, the errors of the first 3 lanes of the last one shifted out, and a
third at 14 from 30 bytes on; or registers of `w` bytes. -/
def nonAsciiX (w : Nat) (bs : List Nat) : Bool :=
  let n := bs.length
  let E := genE false
  if n < 16 then !reg E (copied (under16Cov n) bs 16) 0 true 0 16
  else if n < max (w + 3) 30 then
    !reg E bs 0 true 0 16 && !reg E bs (n - 16) true 3 16 && lastOk bs n &&
      (decide (n < 30) || !reg E bs 14 false 0 16)
  else
    !reg E bs 0 true 0 w && stepAll (fun i => !reg E bs i false 0 w) w n (n + 1) w &&
      !reg E bs (n - w) false 0 w && lastOk bs n

/-- `validate_short` (:173-176) and `validate_under_64` (:178-181), which is the
same function on 1 to 63 bytes. -/
def shortX (w : Nat) (bs : List Nat) : Bool :=
  (if bs.length < 64 then asciiUnder64 bs else asciiFrom64 bs) || nonAsciiX w bs

theorem shortX_sound (w : Nat) (hw : w = 16 ∨ w = 32) (bs : List Nat) (hb : Bytes bs)
    (h1 : 1 ≤ bs.length) (h : shortX w bs = true) : Valid8 bs := by
  have hE := sound_gen false
  unfold shortX at h
  simp only [Bool.or_eq_true] at h
  rcases h with h | h
  · refine ascii_valid bs fun i hi => ?_
    split at h
    · unfold asciiUnder64 at h
      simp only at h
      split at h
      · rw [Bool.and_eq_true] at h
        by_cases h8 : i < 32
        · exact asc_lt h.1 i (by omega) h8
        · exact asc_lt h.2 i (by omega) hi
      split at h
      · rw [Bool.and_eq_true] at h
        by_cases h8 : i < 16
        · exact asc_lt h.1 i (by omega) h8
        · exact asc_lt h.2 i (by omega) hi
      split at h
      · rw [Bool.and_eq_true] at h
        by_cases h8 : i < 8
        · exact asc_lt h.1 i (by omega) h8
        · exact asc_lt h.2 i (by omega) hi
      split at h
      · rw [Bool.and_eq_true] at h
        by_cases h8 : i < 4
        · exact asc_lt h.1 i (by omega) h8
        · exact asc_lt h.2 i (by omega) hi
      · simp only [Bool.and_eq_true] at h
        by_cases h8 : i < 1
        · exact asc_lt h.1.1 i (by omega) h8
        by_cases h9 : i = bs.length - 1
        · exact asc_lt h.2 i (by omega) hi
        · exact asc_lt h.1.2 i (by omega) (by omega)
    · unfold asciiFrom64 at h
      simp only [Bool.and_eq_true] at h
      by_cases hq : i + 64 < bs.length
      · obtain ⟨j, -, a, b, c⟩ := stepAll_cov _ _ h.2 i (Nat.zero_le _) hq
        exact asc_lt a i b c
      · exact asc_lt h.1 i (by omega) hi
  · unfold nonAsciiX at h
    simp only at h
    split at h
    · have e := copied_eq (cov := under16Cov bs.length) (bs := bs) (m := 16) (by omega) (by
        intro j hj
        unfold under16Cov
        repeat' split
        all_goals
          simp only [Bool.or_eq_true, Bool.and_eq_true, decide_eq_true_eq]
          omega)
      rw [e] at h
      simp only [Bool.not_eq_true'] at h
      rw [show 16 - bs.length = (15 - bs.length) + 1 by omega] at h
      have hb' := bytes_pad hb (15 - bs.length + 1)
      refine cover_zero bs hb (15 - bs.length) (upto_ext hb' (upto_zero _) (fun i _ hi => ?_))
      exact reg_lp hE hb' h (Or.inl ⟨rfl, rfl⟩) i (by omega) (by omega)
    split at h
    · rename_i h16 hmin
      have hmin : bs.length < 35 := by omega
      simp only [Bool.and_eq_true, Bool.not_eq_true', Bool.or_eq_true, decide_eq_true_eq] at h
      obtain ⟨⟨⟨a, b⟩, c⟩, d⟩ := h
      refine cover bs hb (upto_ext hb (upto_zero bs) (fun i _ hi => ?_)) (lastOk_whole (by omega) c)
      by_cases i1 : i < 16
      · exact reg_lp hE hb a (Or.inl ⟨rfl, rfl⟩) i (by omega) (by omega)
      by_cases i2 : bs.length - 13 ≤ i
      · exact reg_lp hE hb b (Or.inr (Or.inl ⟨rfl, by omega⟩)) i (by omega) (by omega)
      · rcases d with d | d
        · omega
        · exact reg_lp hE hb d (Or.inr (Or.inr ⟨rfl, by omega⟩)) i (by omega) (by omega)
    · rename_i h16 hmin
      have hmin : w + 3 ≤ bs.length := by omega
      simp only [Bool.and_eq_true, Bool.not_eq_true'] at h
      obtain ⟨⟨⟨a, b⟩, c⟩, d⟩ := h
      exact regs_cover hE hb (by omega) (Or.inr hmin) a ⟨_, b⟩ c d
end SafetyMargins.ShortValidate
