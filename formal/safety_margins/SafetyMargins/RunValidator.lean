import SafetyMargins.IcelakeShortValidate
namespace SafetyMargins.ShortValidate
open SafetyMargins SafetyMargins.Validator SafetyMargins.ValidExact SafetyMargins.ValidatorSound
open SafetyMargins.ReplacementMore (Bytes)
set_option autoImplicit false
set_option linter.unusedSimpArgs false


/-! # 9. `utf8_run_validator` (src/generic/utf8_validation/utf8_run_validator.h)

At any length from `block + width`, for registers of `w` bytes and blocks of
`B`: four registers of 16 bytes on arm64 and westmere
(src/arm64/arm_utf8_vector_ops.h:84-92, src/westmere/sse_utf8_vector_ops.h:6-14), two registers on haswell
(src/haswell/avx2_utf8_vector_ops.h:7-15) and icelake (src/icelake/icelake_utf8_vector_ops.h:7-14), which also
align the loads (`al`). The other parameters are the kernel's check `E`, `streak_to_run`, `first_run`,
`max_run` and the address `a` of the input. -/

/-- `saturating_add_signed(v, 0x40)` on one byte. -/
def addS (c : Nat) : Nat := if c < 0x40 then c + 0x40 else if c < 0x80 then 0x7F else (c + 0x40) % 256

/-- `narrow_mismatch<2>` (src/generic/utf8_validation/utf8_run_validator.h:86-98), and the bounds that `narrow_run<2>`
(:139-164) tests on the maximum and the minimum of the run: the sign bits, byte
by byte. `max` and `min` over the run pass the test exactly when every byte
does. -/
def nar2 (p1 c : Nat) : Bool :=
  decide ((p1 - 0x40) ^^^ addS c < 0x80) && decide (c - (0xDF - 0x7F) < 0x80) &&
    decide (0xC1 - 0xC0 + 0x80 - addS c < 0x80)
/-- `narrow_mismatch<3>` and the bounds of `narrow_run<3>`. -/
def nar3 (p2 p1 c : Nat) : Bool :=
  decide ((max p1 p2 - 0x60) ^^^ addS c < 0x80) && c != 0xED && decide (c - (0xEF - 0x7F) < 0x80) &&
    decide (0xE0 - 0xC0 + 0x80 - addS c < 0x80)

def xorOK : Bool := (List.range 256).all fun a => (List.range 256).all fun b =>
  decide (a ^^^ b < 0x80) == (decide (a < 0x80) == decide (b < 0x80))
theorem xor_ok : xorOK = true := by decide +kernel
def addSOK : Bool := (List.range 256).all fun c => decide (addS c < 256) &&
  (decide (addS c < 0x80) == !isCont c) && (decide (c < 0xC0) || addS c == c - 0xC0)
theorem addS_ok : addSOK = true := by decide +kernel
/-- Leading bytes without a restriction on the second byte. -/
def leadOK : Bool := (List.range 0xF0).all fun p => (List.range 256).all fun c =>
  decide (p < 0xC2) || p == 0xE0 || p == 0xED || !isCont c || sc p c == 0
theorem lead_ok : leadOK = true := by decide +kernel

theorem xor_facts {a b : Nat} (ha : a < 256) (hb : b < 256) (h : a ^^^ b < 0x80) :
    (a < 0x80 ↔ b < 0x80) := by
  have k := xor_ok
  unfold xorOK at k
  have k := List.all_eq_true.mp k a (List.mem_range.mpr ha)
  have k := List.all_eq_true.mp k b (List.mem_range.mpr hb)
  rw [decide_eq_true h] at k
  have k := beq_iff_eq.mp (beq_iff_eq.mp k).symm
  exact decide_eq_decide.mp k

theorem addS_facts {c : Nat} (hc : c < 256) : addS c < 256 ∧ (addS c < 0x80 ↔ isCont c = false) ∧
    (0xC0 ≤ c → addS c = c - 0xC0) := by
  have k := addS_ok
  unfold addSOK at k
  have k := List.all_eq_true.mp k c (List.mem_range.mpr hc)
  simp only [Bool.and_eq_true, decide_eq_true_eq, beq_iff_eq, Bool.or_eq_true] at k
  obtain ⟨⟨k1, k2⟩, k3⟩ := k
  refine ⟨k1, ?_, fun h => k3.resolve_left (by omega)⟩
  cases e : isCont c <;> rw [e] at k2 <;> simp at k2 ⊢ <;> omega

theorem lead_facts {p c : Nat} (h1 : 0xC2 ≤ p) (h2 : p < 0xF0) (h3 : p ≠ 0xE0) (h4 : p ≠ 0xED)
    (hc : c < 256) (hcc : isCont c = true) : sc p c = 0 := by
  have k := lead_ok
  unfold leadOK at k
  have k := List.all_eq_true.mp k p (List.mem_range.mpr h2)
  have k := List.all_eq_true.mp k c (List.mem_range.mpr hc)
  rw [hcc] at k
  simp only [Bool.or_eq_true, decide_eq_true_eq, beq_iff_eq, Bool.not_true, Bool.false_eq_true,
    or_false] at k
  omega

theorem notCont_ascii {c : Nat} (h : c < 0x80) : isCont c = false := by
  unfold isCont; rw [decide_eq_false (by omega), Bool.false_and]

theorem isCont_iff (c : Nat) : isCont c = true ↔ 0x80 ≤ c ∧ c < 0xC0 := by simp [isCont]

theorem nar2_facts {p1 c : Nat} (h1 : p1 < 256) (hc : c < 256) (h : nar2 p1 c = true) :
    (isCont c = true ↔ 0xC0 ≤ p1) ∧ c < 0xE0 ∧ ¬ (0xC0 ≤ c ∧ c < 0xC2) := by
  unfold nar2 at h
  simp only [Bool.and_eq_true, decide_eq_true_eq] at h
  obtain ⟨⟨a, b⟩, d⟩ := h
  obtain ⟨f1, f2, f3⟩ := addS_facts hc
  have := xor_facts (by omega) f1 a
  refine ⟨?_, by omega, fun hh => by have := f3 hh.1; omega⟩
  cases e : isCont c
  · have := f2.mpr e; simp; omega
  · have : ¬ addS c < 0x80 := fun hh => by rw [f2.mp hh] at e; cases e
    simp; omega

theorem nar3_facts {p2 p1 c : Nat} (h2 : p2 < 256) (h1 : p1 < 256) (hc : c < 256)
    (h : nar3 p2 p1 c = true) :
    (isCont c = true ↔ 0xE0 ≤ p1 ∨ 0xE0 ≤ p2) ∧ c < 0xF0 ∧ ¬ (0xC0 ≤ c ∧ c ≤ 0xE0) ∧ c ≠ 0xED := by
  unfold nar3 at h
  simp only [Bool.and_eq_true, decide_eq_true_eq, bne_iff_ne, ne_eq] at h
  obtain ⟨⟨⟨a, e0⟩, b⟩, d⟩ := h
  obtain ⟨f1, f2, f3⟩ := addS_facts hc
  have := xor_facts (by omega) f1 a
  refine ⟨?_, by omega, fun hh => by have := f3 hh.1; omega, e0⟩
  cases e : isCont c
  · have := f2.mpr e; simp; omega
  · have : ¬ addS c < 0x80 := fun hh => by rw [f2.mp hh] at e; cases e
    simp; omega

/-- `narrow_can_start<2>` and `<3>` (src/generic/utf8_validation/utf8_run_validator.h:168-177) at `p`: `two` is `bytes == 2`. -/
def canStart (two : Bool) (bs : List Nat) (p : Nat) : Bool :=
  let a := bs.getD (p - 1) 0
  let b := bs.getD (p - 2) 0
  let c := bs.getD (p - 3) 0
  if two then !(decide (0xE0 ≤ a) || decide (0xE0 ≤ b) || decide (0xF0 ≤ c) || (a &&& 0xFE == 0xC0))
  else !(decide (0xF0 ≤ a) || decide (0xF0 ≤ b) || decide (0xF0 ≤ c) ||
    (decide (0xC0 ≤ a) && decide (a ≤ 0xE0)) || a == 0xED)

/-- What the narrow checks need of the bytes before them. -/
def NS (two : Bool) (bs : List Nat) (p : Nat) : Prop :=
  if two then pb bs p 1 < 0xE0 ∧ pb bs p 2 < 0xE0 ∧ pb bs p 3 < 0xF0 ∧ ¬ (0xC0 ≤ pb bs p 1 ∧ pb bs p 1 < 0xC2)
  else pb bs p 1 < 0xF0 ∧ pb bs p 2 < 0xF0 ∧ pb bs p 3 < 0xF0 ∧
    ¬ (0xC0 ≤ pb bs p 1 ∧ pb bs p 1 ≤ 0xE0) ∧ pb bs p 1 ≠ 0xED

def feOK : Bool := (List.range 256).all fun a => (a &&& 0xFE == 0xC0) == (decide (0xC0 ≤ a) && decide (a < 0xC2))
theorem fe_ok : feOK = true := by decide +kernel

theorem canStart_ns {two : Bool} {bs : List Nat} (hb : Bytes bs) {p : Nat} (hp : 3 ≤ p)
    (h : canStart two bs p = true) : NS two bs p := by
  have k := List.all_eq_true.mp fe_ok (bs.getD (p - 1) 0) (List.mem_range.mpr (getD_byte bs hb _))
  rw [beq_iff_eq] at k
  unfold canStart at h
  unfold NS pb
  rw [ite_eq_left (show 1 ≤ p by omega), ite_eq_left (show 2 ≤ p by omega), ite_eq_left hp]
  cases two
  · simp only [Bool.false_eq_true, ite_false, Bool.not_eq_true', Bool.or_eq_false_iff,
      Bool.and_eq_false_iff, decide_eq_false_iff_not, beq_eq_false_iff_ne, ne_eq] at h ⊢
    omega
  · simp only [ite_true, k, Bool.not_eq_true', Bool.or_eq_false_iff,
      Bool.and_eq_false_iff, decide_eq_false_iff_not] at h ⊢
    omega

def nar (two : Bool) (bs : List Nat) (i : Nat) : Bool :=
  if two then nar2 (bs.getD (i - 1) 0) (bs.getD i 0)
  else nar3 (bs.getD (i - 2) 0) (bs.getD (i - 1) 0) (bs.getD i 0)

/-- `narrow_run` on the bytes `[p, q)`. -/
def narRun (two : Bool) (bs : List Nat) (p q : Nat) : Bool := !anyIn p q fun i => !nar two bs i

theorem pb_succ (bs : List Nat) (i k : Nat) : pb bs (i + 1) (k + 1) = pb bs i k := by
  unfold pb
  by_cases h : k ≤ i
  · rw [ite_eq_left (by omega), ite_eq_left h, show i + 1 - (k + 1) = i - k by omega]
  · rw [ite_eq_right (by omega), ite_eq_right h]

theorem narRun_spec {two : Bool} {bs : List Nat} (hb : Bytes bs) {p : Nat} (hp : 3 ≤ p)
    (hs : NS two bs p) : ∀ q, p ≤ q → narRun two bs p q = true →
    NS two bs q ∧ ∀ i, p ≤ i → i < q → LPat bs i := by
  intro q hq h
  unfold narRun at h
  simp only [Bool.not_eq_true'] at h
  replace h := anyIn_false h
  induction q with
  | zero => omega
  | succ q ih =>
    by_cases he : p = q + 1
    · subst he; exact ⟨hs, fun i a b => by omega⟩
    obtain ⟨i1, i2⟩ := ih (by omega) (fun i a b => h i a (by omega))
    have hn := h q (by omega) (by omega)
    simp only [Bool.not_eq_false'] at hn
    have e1 : bs.getD (q - 1) 0 = pb bs q 1 := by unfold pb; rw [ite_eq_left (by omega)]
    have e2 : bs.getD (q - 2) 0 = pb bs q 2 := by unfold pb; rw [ite_eq_left (by omega)]
    have B := fun k => pb_byte bs hb q k
    have Bc := getD_byte bs hb q
    have e0 : pb bs (q + 1) 1 = bs.getD q 0 := by rw [pb_succ]; simp [pb]
    unfold nar at hn
    unfold NS at i1 ⊢
    rw [pb_succ bs q 1, pb_succ bs q 2, e0]
    have key : (NS two bs (q + 1)) ∧ LPat bs q := by
      unfold NS LPat
      rw [pb_succ bs q 1, pb_succ bs q 2, e0]
      cases two
      · simp only [Bool.false_eq_true, ite_false, e1, e2] at hn i1 ⊢
        obtain ⟨f1, f2, f3, f4⟩ := nar3_facts (B 2) (B 1) Bc hn
        refine ⟨by omega, lp_of_expected (B 1) Bc (f1.trans (by omega)) fun a b => ?_⟩
        exact lead_facts (by omega) (by omega) (by omega) (by omega) Bc b
      · simp only [ite_true, e1] at hn i1 ⊢
        obtain ⟨f1, f2, f3⟩ := nar2_facts (B 1) Bc hn
        refine ⟨by omega, lp_of_expected (B 1) Bc (f1.trans (by omega)) fun a b => ?_⟩
        exact lead_facts (by omega) (by omega) (by omega) (by omega) Bc b
    refine ⟨by have := key.1; unfold NS at this; rwa [pb_succ bs q 1, pb_succ bs q 2, e0] at this, ?_⟩
    intro i a b
    by_cases hiq : i < q
    · exact i2 i a hiq
    · obtain rfl : i = q := by omega
      exact key.2

section
variable (E : Nat → Nat → Nat → Nat → Bool) (w B streakTo firstRun maxRun : Nat) (bs : List Nat)

/-- `next_run` (src/generic/utf8_validation/utf8_run_validator.h:179-185): the number of blocks, and the next `run`. -/
def nextRun (run p : Nat) : Nat × Nat :=
  (min run ((bs.length - p) / B), if maxRun < run * 2 then maxRun else run * 2)

/-- `narrow_runs` (:188-203): `(valid, p, run)`. -/
def narRuns (two : Bool) : Nat → Nat → Nat → Bool → Bool × Nat × Nat
  | 0, p, run, _ => (false, p, run)
  | f + 1, p, run, ascii =>
    if p + B ≤ bs.length ∧ ascii = false then
      let r := nextRun B maxRun bs run p
      if narRun two bs p (p + r.1 * B) then
        narRuns two f (p + r.1 * B) r.2 (asc bs p (p + r.1 * B))
      else (false, p, r.2)
    else (true, p, if ascii then 1 else run)

/-- `while (blocks > 1 && ascii(last block)) blocks /= 2` (:332-335). -/
def shrink (p : Nat) : Nat → Nat → Nat
  | 0, b => b
  | f + 1, b => if 1 < b ∧ asc bs (p + (b - 1) * B) (p + (b - 1) * B + B) = true then shrink p f (b / 2) else b

/-- `block_errors` of the blocks `0..b` from `p`. -/
def blocksBad (p b : Nat) : Bool := anyIn 0 b fun k => reg E bs (p + k * B) false 0 B

/-- The loop of `find_error_from` (:275-346) and its end (:347-354): `true` for
`nullptr`. -/
def runF : Nat → Nat → Bool → Nat → Nat → Nat → Nat → Bool
  | 0, _, _, _, _, _, _ => false
  | f + 1, p, errs, run, streak, penalty, wait =>
    let n := bs.length
    if p + B ≤ n then
      if asc bs p (p + B) then
        let errs := errs || !lastOk bs p
        if errs then false
        else
          let q := if p + 2 * B ≤ n ∧ asc bs (p + B) (p + 2 * B) = true then
            blockSkip bs (2 * B) n (p + 2 * B) else p + B
          runF f q errs 1 0 penalty wait
      else if run = 1 then
        let errs := errs || reg E bs p false 0 B
        if errs then false
        else runF f (p + B) errs (if streak + 1 = streakTo then firstRun else 1) (streak + 1) penalty wait
      else
        let below := fun lim => !anyIn p (p + B) fun i => decide (lim ≤ bs.getD i 0)
        let two := below 0xE0
        let tried := decide (wait = 0) && below 0xF0 && canStart two bs p
        let r := if tried then narRuns B maxRun bs two (n + 1) p run false else (false, p, run)
        if r.1 then runF f r.2.1 errs r.2.2 streak 0 wait
        else
          let pen := if tried then min 63 (if 8 * B ≤ r.2.1 - p then 1 else 2 * penalty + 1) else penalty
          let wt := if tried then pen else wait
          let nr := nextRun B maxRun bs r.2.2 r.2.1
          let b := shrink B bs r.2.1 nr.1 nr.1
          let errs := errs || blocksBad E B bs r.2.1 b
          if errs then false
          else runF f (r.2.1 + b * B) errs nr.2 streak pen (wt - 1)
    else
      let errs := errs || (decide (p ≠ n) && !asc bs (n - B) n &&
        !(stepAll (fun i => !reg E bs i false 0 w) w n (n + 1) p && !reg E bs (n - w) false 0 w))
      !errs && lastOk bs n

/-- Where `find_error` starts (:358-372): after the bytes before a multiple of
the width when two registers are ASCII and the kernel aligns its loads, then
after the ASCII blocks, two at a time (`skip_ascii`, :205-221) and one at a time. -/
def runStart (al : Bool) (a : Nat) : Nat :=
  let n := bs.length
  let p := if al = true ∧ a % w ≠ 0 ∧ 2 * w + B ≤ n ∧ asc bs 0 (2 * w) = true then 2 * w - a % w else 0
  blockSkip bs B n (blockSkip bs (2 * B) n p)

/-- `find_error` returns `nullptr` before `find_error_from` (:373-376). -/
def runNull (p : Nat) : Bool := decide (bs.length < p + B) && asc bs (bs.length - B) bs.length

/-- `find_error_from(input, p, end) == nullptr` after its single pass
(:252-354): the first block at the start of the input has zeros before it, and
a kernel that aligns its loads checks one register and moves to the next
multiple of the width. -/
def runFrom (al : Bool) (a p : Nat) : Bool :=
  let n := bs.length
  if p = 0 ∧ reg E bs 0 true 0 B = true then false
  else
    let q := if p = 0 then B else p
    if al = true ∧ q + 2 * w ≤ n ∧ (a + q) % w ≠ 0 ∧ w ≤ q then
      runF E w B streakTo firstRun maxRun bs (n + 1) (q + (w - (a + q) % w)) (reg E bs q false 0 w) 1 0 0 0
    else runF E w B streakTo firstRun maxRun bs (n + 1) q false 1 0 0 0

/-- `find_error(...) == nullptr` (:358-378) without a single pass. -/
def runVB (al : Bool) (a : Nat) : Bool :=
  let p := runStart w B bs al a
  runNull B bs p || runFrom E w B streakTo firstRun maxRun bs al a p
end

theorem narRuns_spec {two : Bool} {bs : List Nat} (hb : Bytes bs) (B maxRun : Nat) : ∀ f p run ascii,
    3 ≤ p → NS two bs p → p ≤ (narRuns B maxRun bs two f p run ascii).2.1 ∧
      ∀ i, p ≤ i → i < (narRuns B maxRun bs two f p run ascii).2.1 → LPat bs i := by
  intro f
  induction f with
  | zero => intro p run a _ _; exact ⟨Nat.le_refl _, fun i a b => by simp [narRuns] at b; omega⟩
  | succ f ih =>
    intro p run a hp hs
    unfold narRuns
    split
    · simp only
      split
      · rename_i hr
        obtain ⟨n1, n2⟩ := narRun_spec hb hp hs _ (by omega) hr
        obtain ⟨m1, m2⟩ := ih (p + (nextRun B maxRun bs run p).1 * B) (nextRun B maxRun bs run p).2
          (asc bs p (p + (nextRun B maxRun bs run p).1 * B)) (by omega) n1
        refine ⟨by omega, fun i a b => ?_⟩
        by_cases hi : i < p + (nextRun B maxRun bs run p).1 * B
        · exact n2 i a hi
        · exact m2 i (by omega) b
      · exact ⟨Nat.le_refl _, fun i a b => by simp only at b; omega⟩
    · exact ⟨Nat.le_refl _, fun i a b => by simp only at b; omega⟩

theorem blocksBad_lp {E : Nat → Nat → Nat → Nat → Bool} (hE : Sound E) {bs : List Nat} (hb : Bytes bs)
    {B p b : Nat} (hB : 1 ≤ B) (hp : 3 ≤ p) (h : blocksBad E B bs p b = false) :
    ∀ i, p ≤ i → i < p + b * B → LPat bs i := by
  intro i h1 h2
  have d1 := Nat.div_mul_le_self (i - p) B
  have d2 := Nat.lt_div_mul_add (a := i - p) hB
  have := anyIn_false h ((i - p) / B) (Nat.zero_le _) ((Nat.div_lt_iff_lt_mul hB).mpr (by omega))
  exact reg_lp hE hb this (Or.inr (Or.inr ⟨rfl, by omega⟩)) i (by omega) (by omega)

theorem runF_sound {E : Nat → Nat → Nat → Nat → Bool} (hE : Sound E) {w B : Nat} (hw : 3 ≤ w) (hB : w ≤ B) (s1 s2 s3 : Nat)
    {bs : List Nat} (hb : Bytes bs) (hn : B + w ≤ bs.length) : ∀ f p errs run streak penalty wait, 3 ≤ p →
    (errs = false → Upto bs p) →
    runF E w B s1 s2 s3 bs f p errs run streak penalty wait = true → Valid8 bs := by
  intro f
  induction f with
  | zero => intro _ _ _ _ _ _ _ _ h; simp [runF] at h
  | succ f ih =>
    intro p errs run streak penalty wait hp hu h
    unfold runF at h
    simp only at h
    split at h
    · split at h
      · -- an ASCII block
        rename_i ha
        split at h
        · cases h
        rename_i he
        simp only [Bool.or_eq_true, not_or, Bool.not_eq_true, Bool.not_eq_true',
          Bool.not_eq_false] at he
        have hw := lastOk_whole (by omega) he.2
        refine ih _ _ _ _ _ _ ?_ (fun _ => ?_) h
        · split
          · have := (blockSkip_spec bs (2 * B) bs.length (p + 2 * B) (by omega)).1; omega
          · omega
        · refine (ascii_ext (hu he.1) hw _ ?_ ?_).1
          · split
            · have := (blockSkip_spec bs (2 * B) bs.length (p + 2 * B) (by omega)).1; omega
            · omega
          · intro i i1 i2
            by_cases h1 : i < p + B
            · exact asc_lt ha i i1 h1
            split at i2
            · rename_i hc
              by_cases h2 : i < p + 2 * B
              · exact asc_lt hc.2 i (by omega) h2
              · exact (blockSkip_spec bs (2 * B) bs.length (p + 2 * B) (by omega)).2.2.2 i (by omega) i2
            · omega
      split at h
      · -- one block
        split at h
        · cases h
        rename_i he
        simp only [Bool.or_eq_true, not_or, Bool.not_eq_true] at he
        refine ih _ _ _ _ _ _ (by omega) (fun _ => upto_ext hb (hu he.1) fun i i1 i2 => ?_) h
        exact reg_lp hE hb he.2 (Or.inr (Or.inr ⟨rfl, by omega⟩)) i (by omega) (by omega)
      · -- a run
        generalize htwo : (!anyIn p (p + B) fun i => decide (0xE0 ≤ bs.getD i 0)) = two at h
        generalize htr : (decide (wait = 0) && (!anyIn p (p + B) fun i => decide (0xF0 ≤ bs.getD i 0)) &&
          canStart two bs p) = tried at h
        generalize hr : (if tried = true then narRuns B s3 bs two (bs.length + 1) p run false
          else (false, p, run)) = r at h
        have key : p ≤ r.2.1 ∧ ∀ i, p ≤ i → i < r.2.1 → LPat bs i := by
          cases tried
          · simp only [Bool.false_eq_true, ite_false] at hr
            subst hr; exact ⟨Nat.le_refl _, fun i a b => by simp only at b; omega⟩
          · simp only [ite_true] at hr
            simp only [Bool.and_eq_true] at htr
            subst hr
            exact narRuns_spec hb B s3 _ p run false (by omega) (canStart_ns hb (by omega) htr.2)
        have hu' : errs = false → Upto bs r.2.1 := fun he => upto_ext hb (hu he) key.2
        split at h
        · exact ih _ _ _ _ _ _ (by omega) hu' h
        · split at h
          · cases h
          rename_i he
          simp only [Bool.or_eq_true, not_or, Bool.not_eq_true] at he
          refine ih _ _ _ _ _ _ (by omega) (fun _ => upto_ext hb (hu' he.1) ?_) h
          exact blocksBad_lp hE hb (by omega) (by omega) he.2
    · -- the end
      rename_i hend
      simp only [Bool.and_eq_true, Bool.not_eq_true', Bool.or_eq_false_iff] at h
      obtain ⟨⟨he, ht⟩, hl⟩ := h
      have hw := lastOk_whole (by omega) hl
      by_cases hpn : bs.length ≤ p
      · exact cover bs hb (upto_mono (hu he) hpn) hw
      have hpn' : decide (p ≠ bs.length) = true := by simp; omega
      rw [hpn', Bool.true_and] at ht
      cases ha : asc bs (bs.length - B) bs.length
      · rw [ha] at ht
        simp only [Bool.not_false, Bool.true_and, Bool.not_eq_false', Bool.and_eq_true,
          Bool.not_eq_true'] at ht
        refine cover bs hb (upto_ext hb (hu he) fun i i1 i2 => ?_) hw
        by_cases b : i + w < bs.length
        · obtain ⟨j, c1, c2, c3, c4⟩ := stepAll_cov _ _ ht.1 i i1 b
          exact reg_lp hE hb (by simpa using c2) (Or.inr (Or.inr ⟨rfl, by omega⟩)) i (by omega) (by omega)
        · exact reg_lp hE hb ht.2 (Or.inr (Or.inr ⟨rfl, by omega⟩)) i (by omega) (by omega)
      · have hl1 := asc_lt ha (p - 1) (by omega) (by omega)
        have w1 := whole_of_chk hb (hu he (p - 1) (by omega)) (notCont_ascii hl1)
        have w2 := whole_succ w1 hl1
        rw [show p - 1 + 1 = p by omega] at w2
        obtain ⟨x, y⟩ := ascii_ext (hu he) w2 bs.length (by omega)
          (fun i i1 i2 => asc_lt ha i (by omega) i2)
        exact cover bs hb x y

theorem runStart_spec {w B : Nat} (hw : 3 ≤ w) (hB : w ≤ B) (bs : List Nat) (al : Bool) (a : Nat) :
    runStart w B bs al a ≤ bs.length ∧ (runStart w B bs al a = 0 ∨ w ≤ runStart w B bs al a) ∧
    ∀ i, i < runStart w B bs al a → bs.getD i 0 < 0x80 := by
  unfold runStart
  simp only
  have hm := Nat.mod_lt a (show w > 0 by omega)
  generalize hp : (if al = true ∧ a % w ≠ 0 ∧ 2 * w + B ≤ bs.length ∧ asc bs 0 (2 * w) = true
    then 2 * w - a % w else 0) = p
  have key : p ≤ bs.length ∧ (p = 0 ∨ w ≤ p) ∧ ∀ i, i < p → bs.getD i 0 < 0x80 := by
    split at hp
    · rename_i hc
      exact ⟨by omega, Or.inr (by omega), fun i hi => asc_lt hc.2.2.2 i (by omega) (by omega)⟩
    · exact ⟨by omega, Or.inl hp.symm, fun i hi => by omega⟩
  obtain ⟨k1, k2, k3⟩ := key
  obtain ⟨a1, a2, a3, a4⟩ := blockSkip_spec bs (2 * B) bs.length p k1
  generalize blockSkip bs (2 * B) bs.length p = p0 at *
  obtain ⟨b1, b2, b3, b4⟩ := blockSkip_spec bs B bs.length p0 a2
  refine ⟨b2, by omega, fun i hi => ?_⟩
  by_cases h1 : i < p
  · exact k3 i h1
  by_cases h2 : i < p0
  · exact a4 i (by omega) h2
  · exact b4 i (by omega) hi

theorem runNull_sound {B : Nat} {bs : List Nat} {p : Nat} (hp : ∀ i, i < p → bs.getD i 0 < 0x80)
    (h : runNull B bs p = true) : Valid8 bs := by
  unfold runNull at h
  simp only [Bool.and_eq_true, decide_eq_true_eq] at h
  refine ascii_valid bs fun i hi => ?_
  by_cases h1 : i < p
  · exact hp i h1
  · exact asc_lt h.2 i (by omega) hi

theorem runFrom_sound {E : Nat → Nat → Nat → Nat → Bool} (hE : Sound E) {w B : Nat} (hw : 3 ≤ w)
    (hB : w ≤ B) (s1 s2 s3 : Nat) {bs : List Nat} (hb : Bytes bs) (hn : B + w ≤ bs.length) (al : Bool)
    (a : Nat) {p : Nat} (hp : p = 0 ∨ w ≤ p) (ha : ∀ i, i < p → bs.getD i 0 < 0x80)
    (h : runFrom E w B s1 s2 s3 bs al a p = true) : Valid8 bs := by
  unfold runFrom at h
  simp only at h
  split at h
  · cases h
  rename_i h0
  generalize hq : (if p = 0 then B else p) = q at h
  have key : w ≤ q ∧ Upto bs q := by
    split at hq
    · rename_i hz
      subst hq
      refine ⟨hB, upto_ext hb (upto_zero bs) fun i _ hi => ?_⟩
      exact reg_lp hE hb (Bool.eq_false_iff.mpr fun hh => h0 ⟨hz, hh⟩) (Or.inl ⟨rfl, rfl⟩) i (by omega) (by omega)
    · subst hq
      exact ⟨by omega, (ascii_ext (upto_zero bs) (whole_zero bs) p (by omega) fun i _ hi => ha i hi).1⟩
  split at h
  · refine runF_sound hE hw hB s1 s2 s3 hb hn _ _ _ _ _ _ _ (by omega) (fun he => ?_) h
    exact upto_ext hb key.2 fun i i1 i2 =>
      reg_lp hE hb he (Or.inr (Or.inr ⟨rfl, by omega⟩)) i (by omega) (by omega)
  · exact runF_sound hE hw hB s1 s2 s3 hb hn _ _ _ _ _ _ _ (by omega) (fun _ => key.2) h

/-- **`run_validator::validate`** accepts only valid UTF-8. -/
theorem runVB_sound {E : Nat → Nat → Nat → Nat → Bool} (hE : Sound E) {w B : Nat} (hw : 3 ≤ w)
    (hB : w ≤ B) (s1 s2 s3 : Nat) {bs : List Nat} (hb : Bytes bs) (hn : B + w ≤ bs.length) (al : Bool)
    (a : Nat) (h : runVB E w B s1 s2 s3 bs al a = true) : Valid8 bs := by
  obtain ⟨-, h2, h3⟩ := runStart_spec hw hB bs al a
  unfold runVB at h
  simp only [Bool.or_eq_true] at h
  rcases h with h | h
  · exact runNull_sound h3 h
  · exact runFrom_sound hE hw hB s1 s2 s3 hb hn al a h2 h3 h

/-! ## icelake: the single pass, then `validate_utf8` -/

/-- `run_validator::validate` of icelake: `single_pass` when at most
`max_single_pass = 1024` bytes are left (:247-251), with zeros as the register
before `p`. -/
def iceRun (a : Nat) (bs : List Nat) : Bool :=
  let p := runStart 64 128 bs true a
  runNull 128 bs p ||
    if bs.length - p ≤ 1024 then singleF bs (bs.length + 1) p cs0
    else runFrom iceE 64 128 1 2 4 bs true a p

theorem iceRun_sound (a : Nat) {bs : List Nat} (hb : Bytes bs) (hn : 192 ≤ bs.length)
    (h : iceRun a bs = true) : Valid8 bs := by
  obtain ⟨-, h2, h3⟩ := runStart_spec (w := 64) (B := 128) (by decide) (by decide) bs true a
  unfold iceRun at h
  simp only [Bool.or_eq_true] at h
  rcases h with h | h
  · exact runNull_sound h3 h
  split at h
  · refine singleF_sound hb (by omega) _ _ cs0 ?_ h
    rcases h2 with h2 | h2
    · rw [h2]; exact pi_start bs
    · have := pi_asc (pi_start bs) (q := runStart 64 128 bs true a) (by omega) (fun i _ i2 => h3 i i2)
      simpa [ascStep, cs0] using this
  · exact runFrom_sound sound_ice (by decide) (by decide) 1 2 4 hb hn true a h2 h3 h

/-- **`validate_utf8` of icelake** (src/icelake/implementation.cpp:335-342) of an input at address `a`. -/
def iceVB (a : Nat) (bs : List Nat) : Bool := if 192 ≤ bs.length then iceRun a bs else iceBlock bs

theorem iceVB_sound (a : Nat) {bs : List Nat} (hb : Bytes bs) (h : iceVB a bs = true) : Valid8 bs := by
  unfold iceVB at h
  split at h
  · rename_i hn; exact iceRun_sound a hb hn h
  · exact iceBlock_sound hb (by omega) h
end SafetyMargins.ShortValidate
