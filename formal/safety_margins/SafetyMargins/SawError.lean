import SafetyMargins.ReplacementMore

namespace SafetyMargins.ReplacementMore

open SafetyMargins SafetyMargins.Replacement

/-! ## The error flag of `transcode_with_replacement`

With `record_error` the decoder also sets `*saw_error` at each `replace()`
(include/simdutf/scalar/utf8_to_utf16/utf8_to_utf16_with_replacement.h:114-119).
A dense tail records the flag as `more_errors`; when it is false, the tail goes
to `convert_valid_prefix`, so it must be valid. -/

/-- Whether `step s b` calls `replace()` (:156-157, :178-179, :183-190). -/
def badStep (s : St) (b : Nat) : Bool :=
  if s.needed = 0 then decide ((0x80 ≤ b ∧ b < 0xC2) ∨ 0xF5 ≤ b) else decide (b < s.lo ∨ s.hi < b)

/-- `*saw_error` from state `s`, with the final `replace()` (:204-206). -/
def saw : St → List Nat → Bool
  | s, [] => decide (s.needed ≠ 0)
  | s, b :: r => badStep s b || saw (step s b).1 r

/-- The decoder state `s` and the state `q` of `ValidExact`'s automaton agree. -/
def Agree (s : St) (q : Nat) : Prop :=
  (s.needed = 0 ∧ q = 0) ∨
  (s.needed ≠ 0 ∧
    ((s.seen + 1 = s.needed ∧ s.lo = 0x80 ∧ s.hi = 0xBF ∧ q = 1) ∨
     (s.seen + 2 = s.needed ∧ s.lo = 0x80 ∧ s.hi = 0xBF ∧ q = 2) ∨
     (s.seen + 3 = s.needed ∧ s.lo = 0x80 ∧ s.hi = 0xBF ∧ q = 3) ∨
     (s.seen + 2 = s.needed ∧ s.lo = 0xA0 ∧ s.hi = 0xBF ∧ q = 4) ∨
     (s.seen + 2 = s.needed ∧ s.lo = 0x80 ∧ s.hi = 0x9F ∧ q = 5) ∨
     (s.seen + 3 = s.needed ∧ s.lo = 0x90 ∧ s.hi = 0xBF ∧ q = 6) ∨
     (s.seen + 3 = s.needed ∧ s.lo = 0x80 ∧ s.hi = 0x8F ∧ q = 7)))

theorem agree_lead (b : Nat) (h : ¬ ((0x80 ≤ b ∧ b < 0xC2) ∨ 0xF5 ≤ b)) :
    Agree (lead b).1 (ValidExact.step 0 b) := by
  by_cases h1 : b < 0x80
  · simp [lead, ValidExact.step, h1, Agree, init]
  by_cases h2 : b < 0xE0
  · rw [lead2 b (by omega) h2]
    have : ValidExact.step 0 b = 1 := by
      unfold ValidExact.step; repeat' (first | rfl | omega | split)
    rw [this]; simp [Agree]
  by_cases h3 : b < 0xF0
  · rw [lead3 b (by omega) h3]
    by_cases e : b = 0xE0
    · subst e; simp [Agree, ValidExact.step]
    by_cases e' : b = 0xED
    · subst e'; simp [Agree, ValidExact.step]
    have : ValidExact.step 0 b = 2 := by
      unfold ValidExact.step; repeat' (first | rfl | omega | split)
    rw [this]; simp [Agree, e, e']
  · rw [lead4 b (by omega) (by omega)]
    by_cases e : b = 0xF0
    · subst e; simp [Agree, ValidExact.step]
    by_cases e' : b = 0xF4
    · subst e'; simp [Agree, ValidExact.step]
    have : ValidExact.step 0 b = 3 := by
      unfold ValidExact.step; repeat' (first | rfl | omega | split)
    rw [this]; simp [Agree, e, e']

theorem agree_step (s : St) (q b : Nat) (h : Agree s q) (hb : badStep s b = false) :
    Agree (step s b).1 (ValidExact.step q b) := by
  rcases h with ⟨hn, rfl⟩ | ⟨hn, h⟩
  · simp only [badStep, hn, ↓reduceIte, decide_eq_false_iff_not] at hb
    simp only [step, hn, ↓reduceIte]
    exact agree_lead b hb
  · simp only [badStep, hn, ↓reduceIte, decide_eq_false_iff_not] at hb
    rcases h with ⟨h1, h2, h3, rfl⟩ | h
    · rw [step_fin s b hn (by omega) (by omega) h1, ValidExact.step1, ite_eq_left (by omega)]
      exact Or.inl ⟨rfl, rfl⟩
    · have hm : s.seen + 1 ≠ s.needed := by omega
      rw [step_mid s b hn (by omega) (by omega) hm]
      rcases h with ⟨h1, h2, h3, rfl⟩ | ⟨h1, h2, h3, rfl⟩ | ⟨h1, h2, h3, rfl⟩ | ⟨h1, h2, h3, rfl⟩ |
        ⟨h1, h2, h3, rfl⟩ | ⟨h1, h2, h3, rfl⟩ <;>
        simp only [ValidExact.step2, ValidExact.step3, ValidExact.step4, ValidExact.step5,
          ValidExact.step6, ValidExact.step7] <;>
        rw [ite_eq_left (by omega)] <;> simp [Agree] <;> omega

/-- No `replace()` means valid UTF-8. -/
theorem saw_valid (ys : List Nat) (h : saw init ys = false) : ValidExact.Valid8 ys := by
  suffices ∀ (ys : List Nat) (s : St) (q : Nat), Agree s q → saw s ys = false →
      ValidExact.run q ys = 0 from this ys init 0 (Or.inl ⟨rfl, rfl⟩) h
  intro ys
  induction ys with
  | nil =>
    intro s q ha hs
    simp only [saw, decide_eq_false_iff_not, Classical.not_not] at hs
    rcases ha with ⟨-, rfl⟩ | ⟨hn, -⟩
    · rfl
    · exact absurd hs hn
  | cons b r ih =>
    intro s q ha hs
    simp only [saw, Bool.or_eq_false_iff] at hs
    rw [ValidExact.run_cons]
    exact ih _ _ (agree_step s q b ha hs.1) hs.2

end SafetyMargins.ReplacementMore
