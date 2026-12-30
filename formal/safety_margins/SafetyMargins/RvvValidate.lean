import SafetyMargins.CarriedChecker
import SafetyMargins.RvvExact
namespace SafetyMargins.ShortValidate
open SafetyMargins SafetyMargins.Validator SafetyMargins.ValidExact SafetyMargins.ValidatorSound
open SafetyMargins.ReplacementMore (Bytes)
set_option autoImplicit false
set_option linter.unusedSimpArgs false


open SafetyMargins.ReplacementMore (scalarV scalarV_spec)

/-! # 10. rvv (src/rvv/rvv_validate.inl.cpp:69-154) -/

/-- The error mask of one byte (:127-139): `err1 & err2 & err3` is `sc` with
the tables of the lookup algorithm; an error is a positive byte, or a sign bit
that differs from `is_34`. -/
def rvvE (p3 p2 p1 c : Nat) : Bool :=
  (decide (0 < sc p1 c) && decide (sc p1 c < 0x80)) ||
    ((decide (0xE0 ≤ p2) || decide (0xF0 ≤ p3)) != decide (0x80 ≤ sc p1 c))

def sc80OK : Bool := (List.range 256).all fun p => (List.range 256).all fun c => decide (sc p c ≤ 0x80)
theorem sc80_ok : sc80OK = true := by decide +kernel

theorem sound_rvv : Sound rvvE := by
  intro p3 p2 p1 c _ _ h1 hc h _ _ _
  rw [err_zero_iff]
  have k := List.all_eq_true.mp sc80_ok p1 (List.mem_range.mpr h1)
  have k := of_decide_eq_true (List.all_eq_true.mp k c (List.mem_range.mpr hc))
  unfold rvvE at h
  simp only [Bool.or_eq_false_iff, bne_eq_false_iff_eq, Bool.and_eq_false_iff,
    decide_eq_false_iff_not] at h
  unfold m23
  simp only [Bool.false_eq_true, ite_false]
  rw [h.2]
  by_cases h8 : 0x80 ≤ sc p1 c
  · rw [decide_eq_true h8, ite_eq_left rfl]; omega
  · rw [decide_eq_false h8, ite_eq_right (by simp)]; omega

theorem vlOf_ge (pick : Nat → Nat) (n : Nat) (h : 1 ≤ n) : 1 ≤ RvvExact.vlOf pick n := by
  unfold RvvExact.vlOf; omega

section
variable (pick : Nat → Nat) (bs : List Nat)

/-- The loop (:100-142): `src` at its end. Lane `i` of `v0`, `v1`, `v2` and `v3` is the byte
`i`, `i + 1`, `i + 2`, `i + 3` after `src` (`vslide1down` with `next0`, `next1`,
`next2`). `vl = vlOf pick n`, for any `vl` the hardware returns. -/
def rvvLoop : Nat → Nat → Nat
  | 0, p => p
  | f + 1, p =>
    if p + 3 < bs.length then
      let vl := RvvExact.vlOf pick (bs.length - 3 - p)
      if asc bs p (p + vl + 3) then rvvLoop f (p + vl)
      else if anyIn p (p + vl) fun i =>
          rvvE (bs.getD i 0) (bs.getD (i + 1) 0) (bs.getD (i + 2) 0) (bs.getD (i + 3) 0) then p
      else rvvLoop f (p + vl)
    else p

/-- `while (tail < len && (src[0] >> 6) == 0b10) --src, ++tail` (:145-146). -/
def rvvBack : Nat → Nat → Nat → Nat
  | 0, p, _ => p
  | f + 1, p, tail =>
    if tail < bs.length ∧ isCont (bs.getD p 0) = true then rvvBack f (p - 1) (tail + 1) else p

/-- `idx` after the first three bytes (:77-81). -/
def rvvHead : Nat → Nat → Nat
  | 0, i => i
  | f + 1, i => if i < bs.length ∧ isCont (bs.getD i 0) = true then rvvHead f (i + 1) else i

/-- `rvv_count_valid_utf8` (:71-148). -/
def rvvCount : Nat :=
  if bs.length < 32 then 0
  else
    let idx := rvvHead bs bs.length 3
    if 6 < idx ∨ (scalarV (bs.take idx)).ok = false then 0
    else rvvBack bs (bs.length + 1) (rvvLoop pick bs (bs.length + 1) 0) 3

/-- **`validate_utf8` of rvv** (:150-154). -/
def rvvVB : Bool := (scalarV (bs.drop (rvvCount pick bs))).ok
end

theorem rvvHead_ge (bs : List Nat) : ∀ f i, i ≤ rvvHead bs f i := by
  intro f
  induction f with
  | zero => intro i; exact Nat.le_refl _
  | succ f ih => intro i; unfold rvvHead; split
                 · have := ih (i + 1); omega
                 · exact Nat.le_refl _

theorem scalar_valid {ys : List Nat} (hb : Bytes ys) (h : (scalarV ys).ok = true) : Valid8 ys := by
  by_cases h0 : ys = []
  · subst h0; rfl
  · exact ((scalarV_spec ys hb h0).1 h).1

theorem getD_take (bs : List Nat) {q i : Nat} (h : i < q) : (bs.take q).getD i 0 = bs.getD i 0 := by
  simp only [List.getD_eq_getElem?_getD, List.getElem?_take]; rw [ite_eq_left h]

theorem pb_take (bs : List Nat) {q i k : Nat} (h : i ≤ q) (hk : 1 ≤ k) :
    pb (bs.take q) i k = pb bs i k := by
  unfold pb; split
  · exact getD_take bs (by omega)
  · rfl

theorem chk_take (bs : List Nat) {q i : Nat} (h : i < q) : Chk (bs.take q) i ↔ Chk bs i := by
  unfold Chk
  rw [pb_take bs (by omega) (by omega), pb_take bs (by omega) (by omega),
    pb_take bs (by omega) (by omega), getD_take bs h]

/-- A checked prefix with nothing pending is valid. -/
theorem cover_take {bs : List Nat} (hb : Bytes bs) {q : Nat} (hq : q ≤ bs.length) (h : Upto bs q)
    (hw : Whole bs q) : Valid8 (bs.take q) := by
  have hl : (bs.take q).length = q := by simp; omega
  refine cover _ (ReplacementMore.bytes_take hb q) ?_ ?_
  · rw [hl]; exact fun i hi => (chk_take bs hi).mpr (h i hi)
  · rw [hl]; unfold Whole at *
    rwa [pb_take bs (Nat.le_refl _) (by omega), pb_take bs (Nat.le_refl _) (by omega),
      pb_take bs (Nat.le_refl _) (by omega)]

/-- Valid bytes pass. -/
theorem upto_of_valid {bs : List Nat} (hb : Bytes bs) (h : Valid8 bs) : Upto bs bs.length := by
  have hs := (scan_complete false bs [] 0 0 0 inv_nil hb (by rw [List.nil_append, h]; decide)).1
  rw [IcelakeValidator.scan_any, List.any_eq_false] at hs
  intro i hi
  have := hs i (List.mem_range.mpr hi)
  have e : IcelakeValidator.ext3 0 0 0 bs (i + 3) = bs.getD i 0 := rfl
  have e3 := ext3_pb bs i 3 (by omega)
  have e2 := ext3_pb bs i 2 (by omega)
  have e1 := ext3_pb bs i 1 (by omega)
  rw [e] at this
  simp only [Nat.sub_self, Nat.add_zero, show 3 - 2 = 1 from rfl, show 3 - 1 = 2 from rfl] at e3 e2 e1
  rw [e3, e2, e1] at this
  unfold Chk
  simpa using this

theorem rvvLoop_spec (pick : Nat → Nat) {bs : List Nat} (hb : Bytes bs) : ∀ f p, p + 3 ≤ bs.length →
    Upto bs (p + 3) → rvvLoop pick bs f p + 3 ≤ bs.length ∧ Upto bs (rvvLoop pick bs f p + 3) := by
  intro f
  induction f with
  | zero => intro p h1 h2; exact ⟨h1, h2⟩
  | succ f ih =>
    intro p h1 h2
    unfold rvvLoop
    split
    · rename_i hp
      have l1 := vlOf_ge pick (bs.length - 3 - p) (by omega)
      have l2 := RvvExact.vlOf_le pick (bs.length - 3 - p)
      simp only
      generalize RvvExact.vlOf pick (bs.length - 3 - p) = vl at *
      split
      · rename_i ha
        refine ih _ (by omega) (upto_ext hb h2 fun i i1 i2 => ?_)
        have g : ∀ k, 1 ≤ k → k ≤ 3 → pb bs i k < 0x80 := by
          intro k a b; unfold pb; rw [ite_eq_left (by omega)]; exact asc_lt ha _ (by omega) (by omega)
        have g1 := g 1 (by omega) (by omega)
        have g2 := g 2 (by omega) (by omega)
        have g3 := g 3 (by omega) (by omega)
        exact fun _ _ _ => chk_ascii (by omega) (by omega) (by omega) (asc_lt ha i (by omega) (by omega))
      split
      · exact ⟨h1, h2⟩
      · rename_i he
        refine ih _ (by omega) (upto_ext hb h2 fun i i1 i2 => ?_)
        rw [Bool.not_eq_true] at he
        have := anyIn_false he (i - 3) (by omega) (by omega)
        have e3 : bs.getD (i - 3) 0 = pb bs i 3 := by unfold pb; rw [ite_eq_left (by omega)]
        have e2 : bs.getD (i - 3 + 1) 0 = pb bs i 2 := by
          unfold pb; rw [ite_eq_left (by omega), show i - 3 + 1 = i - 2 by omega]
        have e1 : bs.getD (i - 3 + 2) 0 = pb bs i 1 := by
          unfold pb; rw [ite_eq_left (by omega), show i - 3 + 2 = i - 1 by omega]
        rw [e3, e2, e1, show i - 3 + 3 = i by omega] at this
        exact sound_rvv _ _ _ _ (pb_byte bs hb i 3) (pb_byte bs hb i 2) (pb_byte bs hb i 1)
          (getD_byte bs hb i) this
    · exact ⟨h1, h2⟩

theorem rvvBack_spec (bs : List Nat) (h0 : isCont (bs.getD 0 0) = false) : ∀ f p tail, p < f →
    p + tail ≤ bs.length → rvvBack bs f p tail ≤ p ∧ isCont (bs.getD (rvvBack bs f p tail) 0) = false := by
  intro f
  induction f with
  | zero => intro _ _ h; omega
  | succ f ih =>
    intro p tail h1 h2
    unfold rvvBack
    split
    · rename_i hc
      have hp : p ≠ 0 := by intro h; rw [h, h0] at hc; simp at hc
      obtain ⟨a, b⟩ := ih (p - 1) (tail + 1) (by omega) (by omega)
      exact ⟨by omega, b⟩
    · rename_i hc
      refine ⟨Nat.le_refl _, ?_⟩
      by_cases ht : tail < bs.length
      · cases e : isCont (bs.getD p 0)
        · rfl
        · exact absurd ⟨ht, e⟩ hc
      · rw [show p = 0 by omega]; exact h0

def cont0OK : Bool := (List.range 256).all fun c => !isCont c || sc 0 c != 0
theorem cont0_ok : cont0OK = true := by decide +kernel
/-- A continuation byte cannot come first. -/
theorem cont0 (c : Nat) (hc : c < 256) (h : isCont c = true) : sc 0 c ≠ 0 := by
  have k := List.all_eq_true.mp cont0_ok c (List.mem_range.mpr hc)
  rw [h] at k; simpa using k

theorem rvvCount_spec (pick : Nat → Nat) {bs : List Nat} (hb : Bytes bs) :
    Valid8 (bs.take (rvvCount pick bs)) := by
  unfold rvvCount
  split
  · rfl
  simp only
  have hi := rvvHead_ge bs bs.length 3
  generalize rvvHead bs bs.length 3 = idx at *
  split
  · rfl
  · rename_i hn hc
    simp only [not_or, Bool.not_eq_false] at hc
    have hbt := ReplacementMore.bytes_take hb idx
    have hu := upto_of_valid hbt (scalar_valid hbt hc.2)
    have hl : (bs.take idx).length = idx := by simp; omega
    rw [hl] at hu
    have h3 : Upto bs (0 + 3) := fun i hi' => (chk_take bs (show i < idx by omega)).mp (hu i (by omega))
    obtain ⟨a, b⟩ := rvvLoop_spec pick hb (bs.length + 1) 0 (by omega) h3
    generalize rvvLoop pick bs (bs.length + 1) 0 = p at *
    have h0 : isCont (bs.getD 0 0) = false := by
      have hc0 := b 0 (by omega)
      cases e : isCont (bs.getD 0 0)
      · rfl
      · exfalso
        have hh := (err_zero_iff false _ _ _ _).mp hc0
        have z : ∀ k, 1 ≤ k → pb bs 0 k = 0 := by intro k hk; unfold pb; rw [ite_eq_right (by omega)]
        rw [z 3 (by omega), z 2 (by omega), z 1 (by omega)] at hh
        have := (cont0 (bs.getD 0 0) (getD_byte bs hb 0) e)
        rw [hh] at this
        exact this rfl
    obtain ⟨c, d⟩ := rvvBack_spec bs h0 (bs.length + 1) p 3 (by omega) (by omega)
    generalize rvvBack bs (bs.length + 1) p 3 = q at *
    exact cover_take hb (by omega) (upto_mono b (by omega)) (whole_of_chk hb (b q (by omega)) d)

theorem rvvVB_sound (pick : Nat → Nat) {bs : List Nat} (hb : Bytes bs) (h : rvvVB pick bs = true) :
    Valid8 bs := by
  have h1 := rvvCount_spec pick hb
  have h2 := scalar_valid (ReplacementMore.bytes_drop hb _) h
  unfold Valid8 at *
  rw [← List.take_append_drop (rvvCount pick bs) bs, run_append, h1, h2]
end SafetyMargins.ShortValidate
