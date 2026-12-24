/-!
# Scalar base64 decoding

Model of `include/simdutf/scalar/base64.h`: `find_end`, `base64_tail_decode_impl<true>`,
`base64_to_binary_details_safe_reduced`, `..._safe_windows`, `..._safe_long_tail` and
`..._safe_impl`. Positions are absolute indices in the input; the input ends at `n`.
A cost counts the input characters examined, plus constants per step.
-/
namespace LinearTime

/-- Character classes: alphabet, ignorable, `=`, anything else. -/
inductive Cls | sym | ign | pad | bad
  deriving DecidableEq

abbrev Input := Nat → Cls

/-- Number of alphabet characters before position `x`. -/
def cnt (s : Input) : Nat → Nat
  | 0 => 0
  | x + 1 => cnt s x + if s x = .sym then 1 else 0

theorem cnt_step (s : Input) (x : Nat) : cnt s x ≤ cnt s (x + 1) ∧ cnt s (x + 1) ≤ cnt s x + 1 := by
  simp only [cnt]; split <;> omega

theorem cnt_add (s : Input) (a : Nat) : ∀ d, cnt s a ≤ cnt s (a + d) ∧ cnt s (a + d) ≤ cnt s a + d
  | 0 => by simp
  | d + 1 => by
    have h := cnt_add s a d
    have h2 := cnt_step s (a + d)
    rw [← Nat.add_assoc]; omega

theorem cnt_mono (s : Input) {a b : Nat} (h : a ≤ b) :
    cnt s a ≤ cnt s b ∧ cnt s b ≤ cnt s a + (b - a) := by
  have := cnt_add s a (b - a)
  rwa [Nat.add_sub_cancel' h] at this

/-- Any position that has four more alphabet characters than `pos` is at or after `q`. -/
def Tight (s : Input) (pos q : Nat) : Prop := ∀ x, cnt s pos + 4 ≤ cnt s x → q ≤ x

theorem tight_of_few {s : Input} {pos q : Nat} (h : cnt s q < cnt s pos + 4) : Tight s pos q := by
  intro x hx
  rcases Nat.lt_or_ge x q with h1 | h1
  · have := cnt_mono s (Nat.le_of_lt h1); omega
  · exact h1

theorem Tight.max {s : Input} {pos a b : Nat} (ha : Tight s pos a) (hb : Tight s pos b) :
    Tight s pos (max a b) := by
  intro x hx; have := ha x hx; have := hb x hx; omega

/-- In garbage mode, `=` ends the data: no pass gets over it. `Clear p x`: none in `[p, x)`. -/
def Clear (s : Input) (g : Bool) (p x : Nat) : Prop := g = true → ∀ i, p ≤ i → i < x → s i ≠ .pad

theorem Clear.trans {s : Input} {g : Bool} {a b c : Nat} (h1 : Clear s g a b) (h2 : Clear s g b c) :
    Clear s g a c := by
  intro hg i h3 h4
  rcases Nat.lt_or_ge i b with h | h
  · exact h1 hg i h3 h
  · exact h2 hg i h h4

theorem Clear.mono {s : Input} {g : Bool} {a b c : Nat} (h1 : Clear s g a c) (h : b ≤ c) :
    Clear s g a b := fun hg i h3 h4 => h1 hg i h3 (by omega)

/-- `Tight`, for the positions that a decoder starting at `pos` can reach. -/
def Past (s : Input) (g : Bool) (pos q : Nat) : Prop :=
  ∀ x, Clear s g pos x → cnt s pos + 4 ≤ cnt s x → q ≤ x

theorem Tight.past {s : Input} {pos q : Nat} (g : Bool) (h : Tight s pos q) : Past s g pos q :=
  fun x _ => h x

theorem Past.max {s : Input} {g : Bool} {pos a b : Nat} (ha : Past s g pos a) (hb : Past s g pos b) :
    Past s g pos (max a b) := by
  intro x hc hx; have := ha x hc hx; have := hb x hc hx; omega

theorem Past.shift {s : Input} {g : Bool} {p p' m : Nat} (h : Past s g p m) (hp : p ≤ p')
    (hc : Clear s g p p') : Past s g p' m := by
  intro x hx hn
  have := cnt_mono s hp
  exact h x (hc.trans hx) (by omega)

/-! ## `base64_tail_decode_impl<true>` -/

/-- What the last-chunk policy does with a partial quantum at the end of the input. -/
inductive Last | rewind | fail | take (k : Nat)

/-- `smallQ`: `OUTPUT_BUFFER_TOO_SMALL` on a full quantum; `smallP`: on the final partial one. -/
inductive Err | ok | smallQ | smallP | other
  deriving DecidableEq

structure Dec where
  err : Err
  /-- input position reported -/
  pos : Nat
  /-- bytes written -/
  out : Nat
  /-- one past the last character examined -/
  far : Nat
  /-- character reads -/
  cost : Nat

/-- `d` characters left at `q`; the current quantum starts at `p` and has `i` characters; `o`
bytes written out of `cap`. The 12- and 4-character fast loops decode the same quanta with
fewer reads; the probes of these loops that fail are charged 16 per quantum. -/
def run (s : Input) (g : Bool) (pol : Nat → Nat → Last) (cap : Nat) :
    (d p q i o : Nat) → Dec
  | 0, p, q, i, o =>
    match pol p i with
    | .rewind => ⟨.ok, p, o, q, 0⟩
    | .fail => ⟨.other, q, o, q, 0⟩
    | .take k =>
      if cap < o + min k 2 then ⟨.smallP, p, o, q, 0⟩ else ⟨.ok, q, o + min k 2, q, 0⟩
  | d + 1, p, q, i, o =>
    let skip := let r := run s g pol cap d p (q + 1) i o; { r with cost := r.cost + 1 }
    match s q with
    | .sym =>
      if i = 3 then
        if cap < o + 3 then ⟨.smallQ, p, o, q + 1, 1⟩
        else let r := run s g pol cap d (q + 1) (q + 1) 0 (o + 3); { r with cost := r.cost + 17 }
      else let r := run s g pol cap d p (q + 1) (i + 1) o; { r with cost := r.cost + 1 }
    | .ign => skip
    | _ => if g then skip else ⟨.other, q, o, q + 1, 1⟩

/-- `last_chunk_handling_options::only_full_chunks` without padding. -/
def fullOnly : Nat → Nat → Last := fun _ _ => .rewind

structure RunSpec (s : Input) (cap d p q i o : Nat) (r : Dec) : Prop where
  pos : p ≤ r.pos ∧ r.pos ≤ r.far ∧ q ≤ r.far ∧ r.far ≤ q + d
  cost : r.cost ≤ 5 * (r.far - q) + 4 * i
  small : r.err = .smallQ ∨ r.err = .smallP →
    cap ≤ r.out + 2 ∧ r.out ≤ cap ∧ 4 * r.out + 3 * cnt s p = 4 * o + 3 * cnt s r.pos ∧
      Tight s r.pos r.far
  partialEnd : r.err = .smallP → cnt s (q + d) < cnt s r.pos + 4

theorem run_spec (s : Input) (g : Bool) (pol : Nat → Nat → Last) (cap : Nat) :
    ∀ d p q i o, p ≤ q → i < 4 → cnt s q = cnt s p + i → o ≤ cap →
      RunSpec s cap d p q i o (run s g pol cap d p q i o) := by
  intro d
  induction d with
  | zero =>
    intro p q i o hp hi hc ho
    unfold run
    split
    · exact ⟨by simp; omega, by simp, by simp, by simp⟩
    · exact ⟨by simp; omega, by simp, by simp, by simp⟩
    · split
      · refine ⟨by simp; omega, by simp, fun _ => ⟨by simp; omega, ho, rfl, ?_⟩, fun _ => ?_⟩
        · exact tight_of_few (by simp; omega)
        · simp; omega
      · exact ⟨by simp; omega, by simp, by simp, by simp⟩
  | succ d ih =>
    intro p q i o hp hi hc ho
    have step : ∀ j, j < 4 → cnt s (q + 1) = cnt s p + j → j ≤ i + 1 →
        RunSpec s cap (d + 1) p q i o
          (let r := run s g pol cap d p (q + 1) j o; { r with cost := r.cost + 1 }) := by
      intro j hj hcj hji
      have h := ih p (q + 1) j o (by omega) hj hcj ho
      have e : q + (d + 1) = q + 1 + d := by omega
      refine ⟨?_, ?_, h.small, ?_⟩
      · have := h.pos; simp only; omega
      · have := h.cost; have := h.pos; simp only; omega
      · rw [e]; exact h.partialEnd
    unfold run
    simp only
    split
    · rename_i hs
      have hc1 : cnt s (q + 1) = cnt s q + 1 := by simp [cnt, hs]
      split
      · split
        · refine ⟨by simp; omega, by simp; omega, fun _ => ⟨by simp; omega, ho, rfl, ?_⟩, by simp⟩
          intro x hx
          simp only at hx ⊢
          rcases Nat.lt_or_ge x (q + 1) with h1 | h1
          · have := cnt_mono s (Nat.le_of_lt_succ h1); omega
          · exact h1
        · have h := ih (q + 1) (q + 1) 0 (o + 3) (by omega) (by omega) (by omega) (by omega)
          have e : q + (d + 1) = q + 1 + d := by omega
          refine ⟨?_, ?_, ?_, ?_⟩
          · have := h.pos; simp only; omega
          · have := h.cost; have := h.pos; simp only; omega
          · intro hh
            have ⟨a, b, c, t⟩ := h.small hh
            exact ⟨a, b, by simp only; omega, t⟩
          · rw [e]; exact h.partialEnd
      · exact step (i + 1) (by omega) (by omega) (by omega)
    · rename_i hs
      exact step i hi (by simp [cnt, hs]; omega) (by omega)
    · rename_i h1 h2
      split
      · exact step i hi (by simp only [cnt]; rw [ite_eq_right h1]; omega) (by omega)
      · exact ⟨by simp; omega, by simp; omega, by simp, by simp⟩

/-- With `only_full_chunks`, success means that fewer than four characters are left over. -/
theorem run_full (s : Input) (g : Bool) (cap : Nat) :
    ∀ d p q i o, p ≤ q → i < 4 → cnt s q = cnt s p + i → o ≤ cap →
      (run s g fullOnly cap d p q i o).err ≠ .smallP ∧
      ((run s g fullOnly cap d p q i o).err = .ok →
        let r := run s g fullOnly cap d p q i o
        r.out ≤ cap ∧ 4 * r.out + 3 * cnt s p = 4 * o + 3 * cnt s r.pos ∧
          cnt s (q + d) < cnt s r.pos + 4) := by
  intro d
  induction d with
  | zero => intro p q i o hp hi hc ho; simp [run, fullOnly]; omega
  | succ d ih =>
    intro p q i o hp hi hc ho
    have e : q + (d + 1) = q + 1 + d := by omega
    unfold run
    simp only
    split
    · rename_i hs
      have hc1 : cnt s (q + 1) = cnt s q + 1 := by simp [cnt, hs]
      split
      · split
        · simp
        · have ⟨h1, h2⟩ := ih (q + 1) (q + 1) 0 (o + 3) (by omega) (by omega) (by omega) (by omega)
          refine ⟨h1, fun hh => ?_⟩
          have := h2 hh
          simp only at this ⊢
          rw [e]; omega
      · rw [e]; exact ih p (q + 1) (i + 1) o (by omega) (by omega) (by omega) ho
    · rename_i hs
      rw [e]; exact ih p (q + 1) i o (by omega) hi (by simp [cnt, hs]; omega) ho
    · rename_i h1 h2
      split
      · rw [e]; exact ih p (q + 1) i o (by omega) hi (by simp only [cnt]; rw [ite_eq_right h1]; omega) ho
      · simp

/-- A full quantum that does not fit is found by any decoder that sees at least as much input. -/
theorem run_prefix (s : Input) (g : Bool) (pol pol' : Nat → Nat → Last) (cap : Nat) :
    ∀ d d' p q i o, d ≤ d' → (run s g pol cap d p q i o).err = .smallQ →
      (run s g pol' cap d' p q i o).err = .smallQ := by
  intro d
  induction d with
  | zero =>
    intro d' p q i o _ h
    unfold run at h
    split at h
    · simp at h
    · simp at h
    · split at h <;> simp at h
  | succ d ih =>
    intro d' p q i o hd h
    match d' with
    | 0 => omega
    | d' + 1 =>
      unfold run at h ⊢
      simp only at h ⊢
      cases hs : s q with
      | sym =>
        simp only [hs] at h ⊢
        split
        · rename_i hi
          simp only [hi, ite_true] at h
          split
          · rfl
          · rename_i hcap
            simp only [hcap, ite_false] at h
            exact ih _ _ _ _ _ (by omega) h
        · rename_i hi
          simp only [hi, ite_false] at h
          exact ih _ _ _ _ _ (by omega) h
      | ign => simp only [hs] at h ⊢; exact ih _ _ _ _ _ (by omega) h
      | pad =>
        cases g with
        | true => simp only [hs, ite_true] at h ⊢; exact ih _ _ _ _ _ (by omega) h
        | false => simp [hs] at h
      | bad =>
        cases g with
        | true => simp only [hs, ite_true] at h ⊢; exact ih _ _ _ _ _ (by omega) h
        | false => simp [hs] at h

/-! ## `find_end` -/

/-- Walks back over ignorable characters from `p + d`, not past `p`. -/
def backIgn (s : Input) (p : Nat) : Nat → Nat
  | 0 => p
  | d + 1 => if s (p + d) = .ign then backIgn s p d else p + d + 1

theorem backIgn_spec (s : Input) (p : Nat) : ∀ d,
    p ≤ backIgn s p d ∧ backIgn s p d ≤ p + d ∧ cnt s (backIgn s p d) = cnt s (p + d)
  | 0 => by simp [backIgn]
  | d + 1 => by
    unfold backIgn
    have h := backIgn_spec s p d
    split
    · rename_i hs
      have : cnt s (p + (d + 1)) = cnt s (p + d) := by rw [← Nat.add_assoc]; simp [cnt, hs]
      omega
    · exact ⟨by omega, by omega, by rw [Nat.add_assoc]⟩

/-- `find_end` without garbage: position of the end of the data in `[p, p + d)`. -/
def findEnd (s : Input) (p d : Nat) : Nat :=
  let a := backIgn s p d
  if p < a ∧ s (a - 1) = .pad then
    let b := backIgn s p (a - 1 - p)
    if p < b ∧ s (b - 1) = .pad then b - 1 else b
  else a

theorem findEnd_spec (s : Input) (p d : Nat) :
    p ≤ findEnd s p d ∧ findEnd s p d ≤ p + d ∧ cnt s (findEnd s p d) = cnt s (p + d) := by
  have drop : ∀ a, p < a → s (a - 1) = .pad → cnt s (a - 1) = cnt s a := by
    intro a ha hs
    have e : a = (a - 1) + 1 := by omega
    rw [e]; simp [cnt, hs]
  have ha := backIgn_spec s p d
  unfold findEnd
  simp only
  split
  · rename_i h
    have h1 := drop _ h.1 h.2
    have hb := backIgn_spec s p (backIgn s p d - 1 - p)
    have e : p + (backIgn s p d - 1 - p) = backIgn s p d - 1 := by omega
    rw [e] at hb
    split
    · rename_i h'
      have h2 := drop _ h'.1 h'.2
      omega
    · omega
  · exact ha

/-- `simdutf::find` of `=` in `[p, p + d)`: its position, or `p + d`. -/
def findPad (s : Input) (p : Nat) : Nat → Nat
  | 0 => p
  | d + 1 => if s p = .pad then p else findPad s (p + 1) d

theorem findPad_spec (s : Input) : ∀ d p, p ≤ findPad s p d ∧ findPad s p d ≤ p + d
  | 0, p => by simp [findPad]
  | d + 1, p => by
    unfold findPad
    have := findPad_spec s d (p + 1)
    split <;> omega

theorem findPad_clear (s : Input) (g : Bool) : ∀ d p, Clear s g p (findPad s p d)
  | 0, p => by intro _ i h1 h2; simp [findPad] at h2; omega
  | d + 1, p => by
    intro hg i h1 h2
    unfold findPad at h2
    split at h2
    · omega
    · rename_i hs
      rcases Nat.eq_or_lt_of_le h1 with h | h
      · rw [← h]; exact hs
      · exact findPad_clear s g d (p + 1) hg i h h2

/-! ## The scalar tail -/

/-- Result of a call. Only `OUTPUT_BUFFER_TOO_SMALL` (`small`) lets a caller go on, so the
position and the length are kept for that case. -/
structure Res where
  small : Bool
  pos : Nat
  out : Nat
  cost : Nat

def stop (c : Nat) : Res := ⟨false, 0, 0, c⟩
def Res.add (r : Res) (c : Nat) : Res := { r with cost := r.cost + c }

/-- Cost and progress of a call on `[p, n)` with `cap` bytes of output.
`total`: linear in the input. `small`: when the call stops because the output is full, it leaves
at most two bytes of it unused, and its cost is bounded by `q - p` and `cap`, not by the length of
the input, where `q` is a position that the next call that decodes a quantum reaches or passes.
`q` bounds the cost, not the addresses that are read: `scalarTail` may first search the end of the
input with `findEnd`, over a length that depends on `cap` only, which `b * cap + c` pays for. -/
structure CallSpec (s : Input) (g : Bool) (a b c : Nat) (n p cap : Nat) (r : Res) : Prop where
  total : r.cost ≤ a * (n - p) + c
  small : r.small = true → p ≤ r.pos ∧ cap ≤ r.out + 2 ∧ r.out ≤ cap ∧
    4 * r.out + 3 * cnt s p = 3 * cnt s r.pos ∧ Clear s g p r.pos ∧
    ∃ q, r.pos ≤ q ∧ q ≤ n ∧ Past s g r.pos q ∧ r.cost ≤ a * (q - p) + b * cap + c

section
variable (s : Input) (g : Bool) (pol : Nat → Nat → Last) (n : Nat)

/-- `base64_to_binary_details_safe_reduced` on data `[p, e)`, with `o` bytes written already.
On success, two more loops walk over ignorable characters (forward, then backward). -/
def reduced (cap p o e : Nat) : Res :=
  if e ≤ p then stop 1
  else
    let r := run s g pol cap (e - p) p p 0 o
    if r.err = .smallQ ∨ r.err = .smallP then ⟨true, r.pos, r.out, r.cost + 17⟩
    else stop (r.cost + 17 + 2 * (n - p))

theorem reduced_spec (cap p o e : Nat) (hp : p ≤ n) (he : e ≤ n) (ho : o ≤ cap) :
    let r := reduced s g pol n cap p o e
    r.cost ≤ 7 * (n - p) + 17 ∧
    (r.small = true → p ≤ r.pos ∧ cap ≤ r.out + 2 ∧ r.out ≤ cap ∧
      4 * r.out + 3 * cnt s p = 4 * o + 3 * cnt s r.pos ∧
      r.cost ≤ 5 * (e - p) + 17 ∧
      ∃ q, r.pos ≤ q ∧ q ≤ e ∧ Tight s r.pos q ∧ r.cost ≤ 5 * (q - p) + 17) := by
  unfold reduced
  simp only
  split
  · simp [stop]
  · have h := run_spec s g pol cap (e - p) p p 0 o (Nat.le_refl _) (by omega) (by omega) ho
    have h1 := h.pos
    have h2 := h.cost
    split
    · rename_i hs
      have ⟨a, b, c, t⟩ := h.small hs
      refine ⟨by simp only; omega, fun _ => ⟨by simp only; omega, a, b, c, by simp only; omega, ?_⟩⟩
      exact ⟨_, h1.2.1, by omega, t, by simp only; omega⟩
    · refine ⟨by simp only [stop]; omega, by simp [stop]⟩

/-- The last step of `base64_to_binary_details_safe_windows`, and the direct path. -/
def lastSearch (cap p o : Nat) : Res :=
  if g then (reduced s g pol n cap p o (findPad s p (n - p))).add (n - p + 1)
  else (reduced s g pol n cap p o (findEnd s p (n - p))).add (n - p + 3)

theorem lastSearch_spec (cap p o : Nat) (hp : p ≤ n) (ho : o ≤ cap) :
    let r := lastSearch s g pol n cap p o
    r.cost ≤ 8 * (n - p) + 20 ∧
    (r.small = true → p ≤ r.pos ∧ cap ≤ r.out + 2 ∧ r.out ≤ cap ∧
      4 * r.out + 3 * cnt s p = 4 * o + 3 * cnt s r.pos ∧
      r.cost ≤ 6 * (n - p) + 20 ∧ Clear s g p r.pos ∧ ∃ q, r.pos ≤ q ∧ q ≤ n ∧ Tight s r.pos q) := by
  unfold lastSearch
  simp only
  split
  · have hf := findPad_spec s (n - p) p
    have h := reduced_spec s g pol n cap p o (findPad s p (n - p)) hp (by omega) ho
    simp only [Res.add] at h ⊢
    refine ⟨by omega, fun hs => ?_⟩
    have ⟨a, b, c, d, e, q, q1, q2, q3, _⟩ := h.2 hs
    exact ⟨a, b, c, d, by omega, (findPad_clear s g (n - p) p).mono (by omega), q, q1, by omega, q3⟩
  · rename_i hg
    have hf := findEnd_spec s p (n - p)
    have h := reduced_spec s g pol n cap p o (findEnd s p (n - p)) hp (by omega) ho
    simp only [Res.add] at h ⊢
    refine ⟨by omega, fun hs => ?_⟩
    have ⟨a, b, c, d, e, q, q1, q2, q3, _⟩ := h.2 hs
    exact ⟨a, b, c, d, by omega, fun h => absurd h hg, q, q1, by omega, q3⟩

/-- The loop of `base64_to_binary_details_safe_windows` (garbage mode). The C++ starts with
`w ≥ 64`; the test `0 < w` is only there for the termination of the recursion. -/
def windows (cap p o w : Nat) : Res :=
  if _h : 0 < w ∧ w < n - p then
    let f := findPad s p w
    if f < p + w then (reduced s g pol (p + w) cap p o f).add (w + 1)
    else
      let r := run s g fullOnly cap w p p 0 o
      let c := r.cost + 17 + (w + 1)
      if r.err = .smallQ ∨ r.err = .smallP then ⟨true, r.pos, r.out, c⟩
      else if r.err = .other then stop c
      else if n ≤ r.pos then stop c
      else if (n - r.pos) / 8 < w then (lastSearch s g pol n cap r.pos r.out).add c
      else (windows cap r.pos r.out (8 * w)).add c
  else lastSearch s g pol n cap p o
termination_by n - w
decreasing_by omega

/-- `p0`: start of the call; `m`: end of the previous window (`p0` at first). -/
theorem windows_spec (cap p0 : Nat) : ∀ (k w p o m : Nat), n - w < k →
    64 ≤ w → w ≤ n - p → p0 ≤ p → p ≤ m → m ≤ n → o ≤ cap →
    w ≤ 8 * (m - p0) + 4 * (cap / 3) + 64 → cnt s m < cnt s p + 4 →
    let r := windows s g pol n cap p o w
    r.cost + 2 * w ≤ 80 * (n - p0) + 100 ∧
    (r.small = true → p ≤ r.pos ∧ cap ≤ r.out + 2 ∧ r.out ≤ cap ∧
      4 * r.out + 3 * cnt s p = 4 * o + 3 * cnt s r.pos ∧ Clear s g p r.pos ∧
      ∃ q, r.pos ≤ q ∧ q ≤ n ∧ Tight s r.pos q ∧
        r.cost + 2 * w ≤ 80 * (q - p0) + 80 * (4 * (cap / 3) + 64) + 200) := by
  intro k
  induction k with
  | zero => intro w p o m hk hw hwn; omega
  | succ k ih =>
    intro w p o m hk hw hwn hp0 hpm hmn ho hwm hcm
    have widen : ∀ pos q, p ≤ pos → q ≤ n → pos ≤ q → Tight s pos q →
        pos ≤ max q m ∧ max q m ≤ n ∧ Tight s pos (max q m) := by
      intro pos q h1 h2 h3 ht
      refine ⟨by omega, by omega, ht.max (tight_of_few ?_)⟩
      have := cnt_mono s h1; omega
    unfold windows
    simp only
    split
    · split
      · have hf := findPad_spec s w p
        have h := reduced_spec s g pol (p + w) cap p o (findPad s p w) (by omega) (by omega) ho
        simp only [Res.add] at h ⊢
        refine ⟨by omega, fun hs => ?_⟩
        have ⟨a, b, c, d, e, q, q1, q2, q3, _⟩ := h.2 hs
        have ⟨w1, w2, w3⟩ := widen _ q a (by omega) q1 q3
        exact ⟨a, b, c, d, (findPad_clear s g w p).mono (by omega), _, w1, w2, w3, by omega⟩
      · have hf := findPad_spec s w p
        have hfc := findPad_clear s g w p
        have h := run_spec s g fullOnly cap w p p 0 o (Nat.le_refl _) (by omega) (by omega) ho
        have hfull := run_full s g cap w p p 0 o (Nat.le_refl _) (by omega) (by omega) ho
        have h1 := h.pos
        have h2 := h.cost
        generalize hr : run s g fullOnly cap w p p 0 o = r at *
        split
        · rename_i hs
          have ⟨a, b, c, t⟩ := h.small hs
          refine ⟨by simp only; omega, fun _ => ⟨by simp only; omega, a, b, c, hfc.mono (by simp only; omega), ?_⟩⟩
          have ⟨w1, w2, w3⟩ := widen _ r.far h1.1 (by omega) h1.2.1 t
          exact ⟨_, w1, w2, w3, by simp only; omega⟩
        · rename_i hs
          split
          · refine ⟨by simp only [stop]; omega, by simp [stop]⟩
          · rename_i ho'
            have hok : r.err = .ok := by
              cases he : r.err <;> simp_all
            have ⟨f1, f2, f3⟩ := hfull.2 hok
            split
            · refine ⟨by simp only [stop]; omega, by simp [stop]⟩
            · split
              · have hl := lastSearch_spec s g pol n cap r.pos r.out (by omega) f1
                simp only [Res.add] at hl ⊢
                refine ⟨by omega, fun hh => ?_⟩
                have ⟨a, b, c, d, e, hc, q, q1, q2, q3⟩ := hl.2 hh
                have hm := cnt_mono s a
                refine ⟨by omega, b, c, by omega, (hfc.mono (by omega)).trans hc, max q (p + w), by omega, by omega, ?_, by omega⟩
                exact q3.max (tight_of_few (by omega))
              · have hi := ih (8 * w) r.pos r.out (p + w) (by omega) (by omega) (by omega)
                  (by omega) (by omega) (by omega) f1 (by omega) (by omega)
                simp only [Res.add] at hi ⊢
                refine ⟨by omega, fun hh => ?_⟩
                have ⟨a, b, c, d, hc, q, q1, q2, q3, q4⟩ := hi.2 hh
                exact ⟨by omega, b, c, by omega, (hfc.mono (by omega)).trans hc, q, q1, q2, q3, by omega⟩
    · have hl := lastSearch_spec s g pol n cap p o (by omega) ho
      refine ⟨by simp only at hl; omega, fun hh => ?_⟩
      have ⟨a, b, c, d, e, hc, q, q1, q2, q3⟩ := hl.2 hh
      have ⟨w1, w2, w3⟩ := widen _ q a (by omega) q1 q3
      exact ⟨a, b, c, d, hc, _, w1, w2, w3, by omega⟩

/-- `base64_to_binary_details_safe_long_tail`. An invalid character other than `=` ends the call;
it is covered by the second branch, which costs more. -/
def longTail (cap p : Nat) : Res :=
  let r := run s g fullOnly cap (n - p) p p 0 0
  if r.err = .smallQ ∨ r.err = .smallP then ⟨true, r.pos, r.out, r.cost + 17⟩
  else if r.err = .other ∧ s r.pos ≠ .pad then stop (r.cost + 17)
  else (reduced s g pol n cap p 0 (findEnd s p (n - p))).add (r.cost + 17 + (n - p + 3))

/-- `base64_to_binary_details_safe_impl`. -/
def scalarTail (cap p : Nat) : Res :=
  let bound := cap / 3 * 4 + 64
  if 64 < n - p ∧ bound < n - p then
    if g then windows s g pol n cap p 0 bound
    else
      let lo := n - bound
      let e := findEnd s lo bound
      if e = lo then (longTail s g pol n cap p).add (bound + 3)
      else (reduced s g pol n cap p 0 e).add (bound + 3)
  else lastSearch s g pol n cap p 0

theorem longTail_spec (cap p : Nat) (hp : p ≤ n) (hg : ¬ g = true) :
    CallSpec s g 13 0 40 n p cap (longTail s g pol n cap p) := by
  have h := run_spec s g fullOnly cap (n - p) p p 0 0 (Nat.le_refl _) (by omega) (by omega) (by omega)
  have h1 := h.pos
  have h2 := h.cost
  unfold longTail
  simp only
  split
  · rename_i hs
    have ⟨a, b, c, t⟩ := h.small hs
    refine ⟨by simp only; omega, fun _ => ⟨h1.1, a, b, by simp only; omega, fun h => absurd h hg, ?_⟩⟩
    exact ⟨_, h1.2.1, by omega, t.past g, by simp only; omega⟩
  · rename_i hs
    split
    · exact ⟨by simp only [stop]; omega, by simp [stop]⟩
    · have hf := findEnd_spec s p (n - p)
      have hr := reduced_spec s g pol n cap p 0 (findEnd s p (n - p)) hp (by omega) (by omega)
      simp only [Res.add] at hr ⊢
      refine ⟨by simp only; omega, fun hh => ?_⟩
      have ⟨a, b, c, d, _, _⟩ := hr.2 hh
      refine ⟨a, b, c, by simp only at d ⊢; omega, fun h => absurd h hg, n, ?_, Nat.le_refl _, ?_, by simp only; omega⟩
      · have ⟨_, _, _, _, _, q, q1, q2, _⟩ := hr.2 hh
        simp only at q1 ⊢; omega
      · apply Tight.past; apply tight_of_few
        simp only at hh ⊢
        unfold reduced at hh ⊢
        simp only at hh ⊢
        split at hh
        · simp [stop] at hh
        · rename_i hne
          simp only [hne, ite_false]
          split at hh
          · rename_i hsm
            simp only [hsm, ite_true]
            rcases hsm with hq | hq
            · exact absurd (Or.inl (run_prefix s g pol fullOnly cap _ (n - p) p p 0 0 (by omega) hq)) hs
            · have hs2 := run_spec s g pol cap (findEnd s p (n - p) - p) p p 0 0
                (Nat.le_refl _) (by omega) (by omega) (by omega)
              have := hs2.partialEnd hq
              have e1 : p + (findEnd s p (n - p) - p) = findEnd s p (n - p) := by omega
              have e2 : p + (n - p) = n := by omega
              rw [e1] at this
              rw [e2] at hf
              omega
          · simp [stop] at hh

theorem scalarTail_spec (cap p : Nat) (hp : p ≤ n) :
    CallSpec s g 80 110 6000 n p cap (scalarTail s g pol n cap p) := by
  unfold scalarTail
  simp only
  split
  · split
    · have h := windows_spec s g pol n cap p (n - (cap / 3 * 4 + 64) + 1) (cap / 3 * 4 + 64) p 0 p
        (Nat.lt_succ_self _) (by omega) (by omega) (Nat.le_refl _) (Nat.le_refl _) hp (by omega)
        (by omega) (by omega)
      simp only at h
      refine ⟨by omega, fun hs => ?_⟩
      have ⟨a, b, c, d, hc, q, q1, q2, q3, q4⟩ := h.2 hs
      exact ⟨a, b, c, by omega, hc, q, q1, q2, q3.past g, by omega⟩
    · rename_i hg
      split
      · have h := longTail_spec s g pol n cap p hp hg
        have ht := h.total
        simp only [Res.add]
        refine ⟨by simp only; omega, fun hs => ?_⟩
        have ⟨a, b, c, d, hc, q, q1, q2, q3, q4⟩ := h.small hs
        exact ⟨a, b, c, d, hc, q, q1, q2, q3, by simp only; omega⟩
      · have hf := findEnd_spec s (n - (cap / 3 * 4 + 64)) (cap / 3 * 4 + 64)
        have h := reduced_spec s g pol n cap p 0
          (findEnd s (n - (cap / 3 * 4 + 64)) (cap / 3 * 4 + 64)) hp (by omega) (by omega)
        simp only [Res.add] at h ⊢
        refine ⟨by simp only; omega, fun hs => ?_⟩
        have ⟨a, b, c, d, _, q, q1, q2, q3, q4⟩ := h.2 hs
        exact ⟨a, b, c, by simp only; omega, fun h => absurd h hg, q, q1, by omega, q3.past g, by simp only; omega⟩
  · have h := lastSearch_spec s g pol n cap p 0 hp (by omega)
    simp only at h
    refine ⟨by omega, fun hs => ?_⟩
    have ⟨a, b, c, d, e, hc, q, q1, q2, q3⟩ := h.2 hs
    exact ⟨a, b, c, by omega, hc, q, q1, q2, q3.past g, by omega⟩

end
end LinearTime
