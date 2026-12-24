/-!
# Latin-1 and UTF-16 to UTF-8, `_safe` functions

Model of the loops in `src/implementation.cpp` and of their scalar tails in
`include/simdutf/scalar/latin1_to_utf8/latin1_to_utf8.h` and
`include/simdutf/scalar/utf16_to_utf8/utf16_to_utf8.h`. Positions are absolute; the input ends
at `n`. A kernel call costs the number of units that it is given, plus one, except where
`Kernel16` says otherwise.
-/
namespace LinearTime

/-! ## Latin-1 -/

/-- `scalar::latin1_to_utf8::convert_safe`: `ascii16 p` is the test on 16 bytes, `ascii p` the
test on one, `u` the number of bytes written. -/
def latin1Scalar (ascii16 ascii : Nat → Bool) (n cap : Nat) (p skip u : Nat) : Nat :=
  if _h : p < n ∧ u < cap then
    if _h2 : skip ≤ p ∧ p + 16 ≤ n ∧ u + 16 ≤ cap then
      if ascii16 p then latin1Scalar ascii16 ascii n cap (p + 16) skip (u + 16) + 16
      else latin1Scalar ascii16 ascii n cap p (p + 16) u + 16
    else if ascii p then latin1Scalar ascii16 ascii n cap (p + 1) skip (u + 1) + 1
    else if u + 2 ≤ cap then latin1Scalar ascii16 ascii n cap (p + 1) skip (u + 2) + 1
    else 1
  else 0
termination_by (n - p, if skip ≤ p then 1 else 0)
decreasing_by
  · exact Prod.Lex.left _ _ (by omega)
  · have e1 : skip ≤ p := by omega
    have e2 : ¬ p + 16 ≤ p := by omega
    simp only [e1, e2, ite_true, ite_false]
    exact Prod.Lex.right _ (by decide)
  · exact Prod.Lex.left _ _ (by omega)
  · exact Prod.Lex.left _ _ (by omega)

theorem latin1Scalar_spec (ascii16 ascii : Nat → Bool) (n cap : Nat) (p skip u : Nat) :
    latin1Scalar ascii16 ascii n cap p skip u ≤ 17 * (n - p) + (if skip ≤ p then 16 else 0) := by
  fun_induction latin1Scalar ascii16 ascii n cap p skip u <;> grind

/-- `convert_latin1_to_utf8_safe` and `..._with_details`. `out p l` is the number of bytes that
the kernel writes. The second version reads its scalar tail again to count the input. -/
def latin1Safe (ascii16 ascii : Nat → Bool) (out : Nat → Nat → Nat) (n p cap : Nat) : Nat :=
  let l := min (n - p) (cap / 2)
  if _h : l ≤ 16 then latin1Scalar ascii16 ascii n (p + cap) p p p + (n - p) + 1
  else latin1Safe ascii16 ascii out n (p + l) (cap - out p l) + (l + 1)
termination_by n - p
decreasing_by omega

theorem latin1_linear (ascii16 ascii : Nat → Bool) (out : Nat → Nat → Nat) (n p cap : Nat) :
    latin1Safe ascii16 ascii out n p cap ≤ 18 * (n - p) + 17 := by
  fun_induction latin1Safe ascii16 ascii out n p cap with
  | case1 p cap l h =>
    have := latin1Scalar_spec ascii16 ascii n (p + cap) p p p
    simp only [Nat.le_refl, ite_true] at this
    omega
  | case2 p cap l h ih => omega

/-! ## UTF-16 -/

/-- Code units by length in UTF-8, and surrogates. -/
inductive U16 | one | two | three | hi | lo
  deriving DecidableEq

inductive Err16 | ok | small | surrogate
  deriving DecidableEq

structure Res16 where
  err : Err16
  pos : Nat
  out : Nat
  cost : Nat

def Res16.add (r : Res16) (o c : Nat) : Res16 := { r with out := r.out + o, cost := r.cost + c }

variable (s : Nat → U16) (n : Nat)

/-- The loop of `scalar::utf16_to_utf8::convert_with_errors<_, true>` with `cap` bytes left. Each
step is charged 6: the test on four units, and two units. The four-unit path does the same steps
for less. -/
def conv (p cap : Nat) : Res16 :=
  if _h : p < n then
    let emit := fun w d => if cap < w then (⟨.small, p, 0, 6⟩ : Res16)
      else (conv (p + (d + 1)) (cap - w)).add w 6
    match s p with
    | .one => emit 1 0
    | .two => emit 2 0
    | .three => emit 3 0
    | .hi =>
      if cap < 4 then ⟨.small, p, 0, 6⟩
      else if p + 1 < n ∧ s (p + 1) = .lo then emit 4 1
      else ⟨.surrogate, p, 0, 6⟩
    | .lo => if cap < 4 then ⟨.small, p, 0, 6⟩ else ⟨.surrogate, p, 0, 6⟩
  else ⟨.ok, p, 0, 0⟩
termination_by n - p

/-- `convert_with_errors<_, true>`, with its test for an empty output. -/
def convert16 (p cap : Nat) : Res16 := if cap = 0 then ⟨.small, p, 0, 1⟩ else conv s n p cap

/-- A call costs at most linear in the input that it consumes. -/
structure Spec16 (n p a b : Nat) (r : Res16) : Prop where
  pos : p ≤ r.pos ∧ (p ≤ n → r.pos ≤ n)
  stopped : p < n → r.err ≠ .ok → r.pos < n
  cost : r.cost ≤ a * (r.pos - p) + b

theorem conv_spec : ∀ k p cap, n - p < k → Spec16 n p 6 6 (conv s n p cap) := by
  intro k
  induction k with
  | zero => intro p cap h; omega
  | succ k ih =>
    intro p cap hk
    have here : ∀ e, p < n → Spec16 n p 6 6 ⟨e, p, 0, 6⟩ := fun e h =>
      ⟨by simp, fun _ _ => h, by simp⟩
    have emit : ∀ w d, p + (d + 1) ≤ n →
        Spec16 n p 6 6 (if cap < w then ⟨.small, p, 0, 6⟩
          else (conv s n (p + (d + 1)) (cap - w)).add w 6) := by
      intro w d hd
      split
      · exact here _ (by omega)
      · have h := ih (p + (d + 1)) (cap - w) (by omega)
        have h1 := h.pos
        have h3 := h.cost
        refine ⟨by simp only [Res16.add]; omega, fun _ he => ?_, by simp only [Res16.add]; omega⟩
        simp only [Res16.add] at he ⊢
        rcases Nat.lt_or_ge (p + (d + 1)) n with h' | h'
        · exact h.stopped h' he
        · exfalso; apply he; unfold conv; simp [Nat.not_lt.mpr h']
    unfold conv
    split
    · rename_i hp
      simp only
      split
      · exact emit 1 0 (by omega)
      · exact emit 2 0 (by omega)
      · exact emit 3 0 (by omega)
      · split
        · exact here _ hp
        · split
          · rename_i hc h
            have h' := emit 4 1 (by omega)
            rwa [ite_eq_right hc] at h'
          · exact here _ hp
      · split
        · exact here _ hp
        · exact here _ hp
    · exact ⟨by simp, by simp, by simp⟩

theorem convert16_spec (p cap : Nat) : Spec16 n p 6 6 (convert16 s n p cap) := by
  unfold convert16
  split
  · exact ⟨by simp, fun h _ => h, by simp⟩
  · exact conv_spec s n _ p cap (Nat.lt_succ_self _)

/-- `convert_utf16_to_utf8_with_errors` on `l` units at `p`: `none`, or `some c` for an error at
`p + c`. The model charges `c + 1` for an error: the kernel must stop near the first error, and
not read all its input. `check_kernels.cpp` tests this. -/
structure Kernel16 where
  err : (p l : Nat) → Option Nat
  out : (p l : Nat) → Nat
  err_lt : ∀ p l c, err p l = some c → c < l

variable (K : Kernel16)

/-- Number of units given to the kernel: no high surrogate at the cut. -/
def cut (p l : Nat) : Nat := if l < n - p ∧ s (p + l - 1) = .hi then l - 1 else l

theorem cut_spec {p l : Nat} (h : ¬ l ≤ 16) : 16 ≤ cut s n p l ∧ cut s n p l ≤ l := by
  unfold cut; split <;> omega

/-- `convert_utf16_to_utf8_safe_with_details`. On an error, `utf8_length_from_utf16` reads the valid prefix again. -/
def safe16 (p cap : Nat) : Res16 :=
  let l := min (n - p) (cap / 3)
  if _h : l ≤ 16 then
    if n ≤ p then ⟨.ok, p, 0, 1⟩ else (convert16 s n p cap).add 0 1
  else
    let l' := cut s n p l
    match K.err p l' with
    | some c => ⟨.surrogate, p + c, K.out p c, 2 * (c + 1) + 1⟩
    | none => (safe16 (p + l') (cap - K.out p l')).add (K.out p l') (l' + 2)
termination_by n - p
decreasing_by
  have h1 : 16 ≤ l' := (cut_spec s n _h).1
  have h2 : l ≤ n - p := Nat.min_le_left _ _
  change n - (p + l') < n - p
  clear_value l' l
  omega

theorem utf16_details_spec : ∀ k p cap, n - p < k → Spec16 n p 6 7 (safe16 s n K p cap) := by
  intro k
  induction k with
  | zero => intro p cap h; omega
  | succ k ih =>
    intro p cap hk
    unfold safe16
    simp only
    split
    · split
      · exact ⟨by dsimp only; omega, fun _ he => absurd rfl he, by dsimp only; omega⟩
      · have h := convert16_spec s n p cap
        exact ⟨h.pos, h.stopped, by have := h.cost; simp only [Res16.add]; omega⟩
    · rename_i hl
      have hc := cut_spec s n (p := p) hl
      split
      · rename_i c he
        have := K.err_lt _ _ _ he
        exact ⟨by dsimp only; omega, fun _ _ => by dsimp only; omega, by dsimp only; omega⟩
      · have h := ih (p + cut s n p (min (n - p) (cap / 3)))
          (cap - K.out p (cut s n p (min (n - p) (cap / 3)))) (by omega)
        have h1 := h.pos
        have h3 := h.cost
        refine ⟨by simp only [Res16.add]; omega, fun _ he => ?_, by simp only [Res16.add]; omega⟩
        simp only [Res16.add] at he ⊢
        rcases Nat.lt_or_ge (p + cut s n p (min (n - p) (cap / 3))) n with h' | h'
        · exact h.stopped h' he
        · exfalso; apply he; unfold safe16
          have e : min (n - (p + cut s n p (min (n - p) (cap / 3))))
              ((cap - K.out p (cut s n p (min (n - p) (cap / 3)))) / 3) ≤ 16 := by omega
          simp only [e, h', dite_true, ite_true]

/-- `convert_utf16_to_utf8_safe`: `valid p l` tells whether the kernel accepts `l` units at `p`.
On an error it returns, after at most the units it was given. -/
def safe16Plain (valid : Nat → Nat → Bool) (out : Nat → Nat → Nat) (p cap : Nat) : Nat :=
  let l := min (n - p) (cap / 3)
  if _h : l ≤ 16 then (convert16 s n p cap).cost + 1
  else
    let l' := cut s n p l
    if valid p l' then safe16Plain valid out (p + l') (cap - out p l') + (l' + 2) else l' + 2
termination_by n - p
decreasing_by
  have h1 : 16 ≤ l' := (cut_spec s n _h).1
  have h2 : l ≤ n - p := Nat.min_le_left _ _
  change n - (p + l') < n - p
  clear_value l' l
  omega

theorem utf16_linear (valid : Nat → Nat → Bool) (out : Nat → Nat → Nat) :
    ∀ k p cap, n - p < k → p ≤ n → safe16Plain s n valid out p cap ≤ 6 * (n - p) + 7 := by
  intro k
  induction k with
  | zero => intro p cap h; omega
  | succ k ih =>
    intro p cap hk hp
    unfold safe16Plain
    simp only
    split
    · have h := convert16_spec s n p cap
      have := h.cost
      have := h.pos
      omega
    · rename_i hl
      have hc := cut_spec s n (p := p) hl
      split
      · have h := ih (p + cut s n p (min (n - p) (cap / 3)))
          (cap - out p (cut s n p (min (n - p) (cap / 3)))) (by omega) (by omega)
        omega
      · omega

/-! ## UTF-16 with replacement -/

/-- The unit at `p` is a surrogate without its pair. -/
def unpaired (p : Nat) : Bool :=
  s p = .lo || (s p = .hi && (p + 1 = n || s (p + 1) ≠ .lo))

/-- The loop of `scalar::utf16_to_utf8::convert_with_replacement_safe`. -/
def replTail (p cap : Nat) : Nat :=
  if _h : p < n then
    let r := convert16 s n p cap
    let c := r.cost + 4
    if r.err = .ok then c
    else if r.err = .small ∧ (cap - r.out < 3 ∨ unpaired s n r.pos = false) then c
    else if cap - r.out < 3 then c
    else replTail (r.pos + 1) (cap - r.out - 3) + c
  else 1
termination_by n - p
decreasing_by
  have : p ≤ r.pos := (convert16_spec s n p cap).pos.1
  change n - (r.pos + 1) < n - p
  omega

theorem replTail_spec : ∀ k p cap, n - p < k → replTail s n p cap ≤ 16 * (n - p) + 1 := by
  intro k
  induction k with
  | zero => intro p cap h; omega
  | succ k ih =>
    intro p cap hk
    unfold replTail
    simp only
    split
    · rename_i hp
      have h := convert16_spec s n p cap
      have h1 := h.pos
      have h2 := h.cost
      have h3 := h.stopped hp
      generalize convert16 s n p cap = r at *
      split
      · omega
      · rename_i he
        have h4 := h3 he
        split
        · omega
        · split
          · omega
          · have := ih (r.pos + 1) (cap - r.out - 3) (by omega)
            omega
    · omega

/-- `convert_utf16_to_utf8_with_replacement_safe`: it starts again after each lone surrogate. -/
def repl (p cap : Nat) : Nat :=
  if _h : p < n then
    let r := safe16 s n K p cap
    let c := r.cost + 4
    if r.err = .ok then c
    else if r.err = .small then replTail s n r.pos (cap - r.out) + c
    else if cap - r.out < 3 then c
    else repl (r.pos + 1) (cap - r.out - 3) + c
  else 1
termination_by n - p
decreasing_by
  have : p ≤ r.pos := (utf16_details_spec s n K _ p cap (Nat.lt_succ_self _)).pos.1
  change n - (r.pos + 1) < n - p
  omega

theorem repl_spec : ∀ k p cap, n - p < k → repl s n K p cap ≤ 17 * (n - p) + 12 := by
  intro k
  induction k with
  | zero => intro p cap h; omega
  | succ k ih =>
    intro p cap hk
    unfold repl
    simp only
    split
    · rename_i hp
      have h := utf16_details_spec s n K _ p cap (Nat.lt_succ_self _)
      have h1 := h.pos
      have h2 := h.cost
      have h3 := h.stopped hp
      generalize safe16 s n K p cap = r at *
      split
      · omega
      · rename_i he
        have h4 := h3 he
        split
        · have := replTail_spec s n _ r.pos (cap - r.out) (Nat.lt_succ_self _)
          omega
        · split
          · omega
          · have := ih (r.pos + 1) (cap - r.out - 3) (by omega)
            omega
    · omega

/-- `convert_utf16_to_utf8_with_replacement_safe` takes linear time, for every input. -/
theorem replacement_linear (cap : Nat) : repl s n K 0 cap ≤ 17 * n + 12 :=
  repl_spec s n K _ 0 cap (Nat.lt_succ_self _)

end LinearTime
