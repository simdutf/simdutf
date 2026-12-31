import SafetyMargins.CarriedChecker
namespace SafetyMargins.ShortValidate
open SafetyMargins SafetyMargins.Validator SafetyMargins.ValidExact SafetyMargins.ValidatorSound
open SafetyMargins.ReplacementMore (Bytes)
set_option autoImplicit false
set_option linter.unusedSimpArgs false

/-! # 7. `validate_long` (src/generic/utf8_validation/utf8_validator.h) -/

/-- `while (block_index + 128 < length)`: two ASCII blocks at a time (src/generic/utf8_validation/utf8_validator.h:59-67). -/
def pairSkip (bs : List Nat) : Nat → Nat → Nat
  | 0, j => j
  | f + 1, j => if j + 128 < bs.length ∧ asc bs j (j + 128) = true then pairSkip bs f (j + 128) else j

/-- The ASCII loop (:54-68): the block it stops at. -/
def asciiSkip (bs : List Nat) : Nat → Nat → Nat
  | 0, j => j
  | f + 1, j => if j + 64 < bs.length ∧ asc bs j (j + 64) = true then
      asciiSkip bs f (pairSkip bs bs.length (j + 64)) else j

theorem pairSkip_spec (bs : List Nat) : ∀ f j, j < bs.length → j ≤ pairSkip bs f j ∧
    pairSkip bs f j < bs.length ∧ ∀ i, j ≤ i → i < pairSkip bs f j → bs.getD i 0 < 0x80 := by
  intro f
  induction f with
  | zero => intro j h; exact ⟨Nat.le_refl _, h, fun i a b => absurd b (by simp [pairSkip]; omega)⟩
  | succ f ih =>
    intro j h
    unfold pairSkip
    split
    · rename_i hc
      obtain ⟨a, b, c⟩ := ih (j + 128) (by omega)
      refine ⟨by omega, b, fun i i1 i2 => ?_⟩
      by_cases hi : i < j + 128
      · exact asc_lt hc.2 i i1 hi
      · exact c i (by omega) i2
    · exact ⟨Nat.le_refl _, h, fun i a b => by omega⟩

theorem asciiSkip_spec (bs : List Nat) : ∀ f j, j < bs.length → j ≤ asciiSkip bs f j ∧
    asciiSkip bs f j < bs.length ∧ ∀ i, j ≤ i → i < asciiSkip bs f j → bs.getD i 0 < 0x80 := by
  intro f
  induction f with
  | zero => intro j h; exact ⟨Nat.le_refl _, h, fun i a b => absurd b (by simp [asciiSkip]; omega)⟩
  | succ f ih =>
    intro j h
    unfold asciiSkip
    split
    · rename_i hc
      obtain ⟨p1, p2, p3⟩ := pairSkip_spec bs bs.length (j + 64) (by omega)
      obtain ⟨a, b, c⟩ := ih _ p2
      refine ⟨by omega, b, fun i i1 i2 => ?_⟩
      by_cases hi : i < j + 64
      · exact asc_lt hc.2 i i1 hi
      by_cases hi' : i < pairSkip bs bs.length (j + 64)
      · exact p3 i (by omega) hi'
      · exact c i (by omega) i2
    · exact ⟨Nat.le_refl _, h, fun i a b => by omega⟩

/-- `check_remainder` (:14-40) and `!c.errors()`: the last 64 bytes of the
input in place, unless no byte from `idx` on is non-ASCII; the zero-padded
copy for shorter inputs (bytes past the end read as 0, `getD_pad`). -/
def remainder (E : Nat → Nat → Nat → Nat → Bool) (w : Nat) (bs : List Nat) (idx : Nat) (s : CS) : Bool :=
  let n := bs.length
  if 64 + w ≤ n then
    if (!asc bs (n - 64) n && anyIn idx n fun i => decide (0x80 ≤ bs.getD i 0)) = true then
      !(s.err || reg E bs (n - 64) false 0 64) && lastOk bs n
    else !(s.err || s.inc)
  else if idx ≠ n then !((nxStep E s bs idx).err || (nxStep E s bs idx).inc)
  else !(s.err || s.inc)

theorem remainder_sound {E : Nat → Nat → Nat → Nat → Bool} (hE : Sound E) (hS : Swap E) {w : Nat}
    (hw : 3 ≤ w) {bs : List Nat} (hb : Bytes bs) {idx : Nat} {s : CS} (h : PI bs idx s)
    (h1 : idx < bs.length) (h2 : bs.length ≤ idx + 64) (hr : remainder E w bs idx s = true) :
    Valid8 bs := by
  unfold remainder at hr
  simp only at hr
  split at hr
  · split at hr
    · simp only [Bool.and_eq_true, Bool.not_eq_true', Bool.or_eq_false_iff] at hr
      obtain ⟨⟨a, b⟩, c⟩ := hr
      refine cover bs hb (upto_ext hb (h a).1 fun i i1 i2 => ?_) (lastOk_whole (by omega) c)
      exact reg_lp hE hb b (Or.inr (Or.inr ⟨rfl, by omega⟩)) i (by omega) (by omega)
    · rename_i ha
      have ha' : ∀ i, idx ≤ i → i < bs.length → bs.getD i 0 < 0x80 := by
        intro i i1 i2
        cases e : asc bs (bs.length - 64) bs.length
        · rw [e] at ha
          simp only [Bool.not_false, Bool.true_and, Bool.not_eq_true] at ha
          simpa using anyIn_false ha i i1 i2
        · exact asc_lt e i (by omega) i2
      simp only [Bool.not_eq_true', Bool.or_eq_false_iff] at hr
      obtain ⟨u, v⟩ := pi_whole h hr.1 hr.2
      obtain ⟨x, y⟩ := ascii_ext u v bs.length (by omega) ha'
      exact cover bs hb x y
  split at hr
  · exact pi_end hb (pi_nx hE hS hb h) (by omega) hr
  · omega

/-- `validate_long` (:46-83). `next` is `next_check`: from time to time the
errors found so far end the loop. -/
def longF (E : Nat → Nat → Nat → Nat → Bool) (w : Nat) (bs : List Nat) : Nat → Nat → Nat → CS → Bool
  | 0, _, _, _ => false
  | f + 1, idx, next, s =>
    if idx + 64 < bs.length then
      let a := asc bs idx (idx + 64)
      let j := if a then asciiSkip bs bs.length (idx + 64) else idx
      let s1 := if a then ascStep s else s
      if j + 64 < bs.length then
        let s2 := naStep E s1 bs j
        if next ≤ j then
          if s2.err then false else longF E w bs f (j + 64) (j + 1024) s2
        else longF E w bs f (j + 64) next s2
      else remainder E w bs j s1
    else remainder E w bs idx s

theorem longF_sound {E : Nat → Nat → Nat → Nat → Bool} (hE : Sound E) (hS : Swap E) {w : Nat}
    (hw : 3 ≤ w) {bs : List Nat} (hb : Bytes bs) : ∀ f idx next s, PI bs idx s → idx < bs.length →
    longF E w bs f idx next s = true → Valid8 bs := by
  intro f
  induction f with
  | zero => intro _ _ _ _ _ h; simp [longF] at h
  | succ f ih =>
    intro idx next s h hi hr
    unfold longF at hr
    simp only at hr
    split at hr
    · rename_i hfull
      generalize hj : (if asc bs idx (idx + 64) then asciiSkip bs bs.length (idx + 64) else idx) = j at hr
      generalize hs : (if asc bs idx (idx + 64) then ascStep s else s) = s1 at hr
      have key : PI bs j s1 ∧ j < bs.length := by
        cases ha : asc bs idx (idx + 64)
        · rw [ha] at hj hs
          simp only [Bool.false_eq_true, ite_false] at hj hs
          subst hj; subst hs; exact ⟨h, hi⟩
        · rw [ha] at hj hs
          simp only [ite_true] at hj hs
          obtain ⟨p1, p2, p3⟩ := asciiSkip_spec bs bs.length (idx + 64) (by omega)
          rw [hj] at p1 p2 p3
          subst hs
          refine ⟨pi_asc h (by omega) fun i i1 i2 => ?_, p2⟩
          by_cases hi : i < idx + 64
          · exact asc_lt ha i i1 hi
          · exact p3 i (by omega) i2
      split at hr
      · have hn := pi_na hE hS hb key.1
        split at hr
        · split at hr
          · cases hr
          · exact ih _ _ _ hn (by omega) hr
        · exact ih _ _ _ hn (by omega) hr
      · exact remainder_sound hE hS hw hb key.1 key.2 (by omega) hr
    · exact remainder_sound hE hS hw hb h hi (by omega) hr

/-- **`generic_validate_utf8`** (:85-91) with the `validate_short` of the
kernel up to `ms = max_short_length` bytes. -/
def genVB (E : Nat → Nat → Nat → Nat → Bool) (w ms : Nat) (short : List Nat → Bool) (bs : List Nat) : Bool :=
  if bs.length ≤ ms then decide (bs.length = 0) || short bs
  else longF E w bs (bs.length + 1) 0 1024 cs0

theorem genVB_sound {E : Nat → Nat → Nat → Nat → Bool} (hE : Sound E) (hS : Swap E) {w ms : Nat}
    (hw : 3 ≤ w) {short : List Nat → Bool}
    (hs : ∀ bs, Bytes bs → 1 ≤ bs.length → short bs = true → Valid8 bs) (bs : List Nat)
    (hb : Bytes bs) (h : genVB E w ms short bs = true) : Valid8 bs := by
  unfold genVB at h
  by_cases h0 : bs.length = 0
  · rw [List.length_eq_zero_iff.mp h0]; rfl
  split at h
  · simp only [h0, decide_false, Bool.false_or] at h
    exact hs bs hb (by omega) h
  · exact longF_sound hE hS hw hb _ _ _ _ (pi_start bs) (by omega) h
end SafetyMargins.ShortValidate
