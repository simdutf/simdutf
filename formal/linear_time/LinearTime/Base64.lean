import LinearTime.Scalar
/-!
# `base64_to_binary_safe` and `atomic_base64_to_binary_safe`

Model of `include/simdutf/base64_implementation.h` and of `atomic_base64_to_binary_safe_impl` in
`src/implementation.cpp`. The SIMD decoder `base64_to_binary_details` is a parameter: the proof
uses the fields of `Kernel` only. A decoder call on a window of `w` characters costs `w + 1`.
-/
namespace LinearTime

inductive KErr | ok | remainder | other
  deriving DecidableEq

structure KRes where
  err : KErr
  inp : Nat
  out : Nat

/-- The decoder stopped right after a `=` (garbage mode). -/
def stopPad (s : Input) (g : Bool) (p inp : Nat) : Prop := g = true ∧ 0 < inp ∧ s (p + inp - 1) = .pad

instance (s : Input) (g : Bool) (p i : Nat) : Decidable (stopPad s g p i) := by
  unfold stopPad; infer_instance

/-- Hypotheses on `base64_to_binary_details`, for a window of `w` characters at `p`. `f p w true`
uses the policy of the caller, `f p w false` uses `only_full_chunks`. `check_kernels.cpp` tests
them on the kernels of the machine. -/
structure Kernel (s : Input) (g : Bool) where
  f : (p w : Nat) → Bool → KRes
  inp_le : ∀ p w l, (f p w l).inp ≤ w
  /-- Three bytes per quantum, no `=` consumed in garbage mode, and no full quantum left in the
  window (in garbage mode, before the first `=`). -/
  full : ∀ p w, (f p w false).err = .ok → ¬ stopPad s g p (f p w false).inp →
    4 * (f p w false).out + 3 * cnt s p = 3 * cnt s (p + (f p w false).inp) ∧
    Clear s g p (p + (f p w false).inp) ∧ Past s g (p + (f p w false).inp) (p + w)
  /-- The decoder stops at the start, at the end, or right after an alphabet character. -/
  ends : ∀ p w, (f p w false).err = .ok → ¬ stopPad s g p (f p w false).inp →
    (f p w false).inp = 0 ∨ (f p w false).inp = w ∨ s (p + (f p w false).inp - 1) = .sym

/-- End of the run of ignorable characters at `p`, at most `p + d`. In garbage mode everything but
`=` and the alphabet is ignorable. -/
def skipIgn (s : Input) (g : Bool) (p : Nat) : Nat → Nat
  | 0 => p
  | d + 1 => if s p = .ign ∨ (g = true ∧ s p = .bad) then skipIgn s g (p + 1) d else p

theorem skipIgn_spec (s : Input) (g : Bool) : ∀ d p,
    p ≤ skipIgn s g p d ∧ skipIgn s g p d ≤ p + d ∧ cnt s (skipIgn s g p d) = cnt s p ∧
      Clear s g p (skipIgn s g p d)
  | 0, p => by simp only [skipIgn]; exact ⟨by omega, by omega, trivial, fun _ i _ _ => by omega⟩
  | d + 1, p => by
    unfold skipIgn
    have h := skipIgn_spec s g d (p + 1)
    split
    · rename_i hs
      have : cnt s (p + 1) = cnt s p := by
        rcases hs with hs | ⟨_, hs⟩ <;> simp [cnt, hs]
      refine ⟨by omega, by omega, by omega, Clear.trans (b := p + 1) (fun _ i h1 h2 => ?_) h.2.2.2⟩
      have e : i = p := by omega
      rw [e]
      rcases hs with hs | ⟨_, hs⟩ <;> simp [hs]
    · exact ⟨by omega, by omega, rfl, fun _ i _ _ => by omega⟩

section
variable (s : Input) (g : Bool) (pol : Nat → Nat → Last) (n : Nat) (K : Kernel s g)

/-- Adds the output of the earlier passes to a result. -/
def Res.after (r : Res) (o c : Nat) : Res := { r with out := r.out + o, cost := r.cost + c }

/-- `base64_safe_repeat_fast_path` followed by the scalar tail, entered with `r.input_count ≠ 0`:
`r` bytes of room, `last` is `r.output_count` of the previous pass. A pass with
`r.input_count = 0` leads to the scalar tail at the top of the next iteration; here this test is
at the end of the pass. `done` costs nothing more: the steps back at the end of a call are charged
in `safe`. -/
def again (p r last : Nat) : Res :=
  let p1 := if last = 0 then skipIgn s g p (n - p) else p
  let c := p1 - p + 1
  if last = 0 ∧ p1 = p then (scalarTail s g pol n r p1).after 0 c
  else if last = 0 ∧ n ≤ p1 then stop c
  else if r < 192 then (scalarTail s g pol n r p1).after 0 c
  else
    let w := min (n - p1) (r / 3 * 4)
    if _hd : w = n - p1 then stop (c + w + 1)
    else
      let k := K.f p1 w false
      if k.err = .remainder then (scalarTail s g pol n r p1).after 0 (c + w + 1)
      else if k.err = .other then stop (c + w + 1)
      else if stopPad s g p1 k.inp then stop (c + w + 1)
      else if _hi : k.inp = 0 then
        (scalarTail s g pol n (r - k.out) (p1 + k.inp)).after k.out (c + w + 1)
      else (again (p1 + k.inp) (r - k.out) k.out).after k.out (c + w + 1)
termination_by n - p
decreasing_by
  have h1 : p ≤ p1 := by
    simp only [p1]; split
    · exact (skipIgn_spec s g (n - p) p).1
    · omega
  have h2 : k.inp ≤ w := K.inp_le p1 w false
  have h3 : w ≤ n - p1 := Nat.min_le_left _ _
  have h4 : k.inp ≠ 0 := _hi
  have h5 : w ≠ n - p1 := _hd
  change n - (p1 + k.inp) < n - p
  clear_value k w p1
  omega

/-- The steps back over ignorable characters when the call is over. -/
def Res.finish (r : Res) (c : Nat) : Res := if r.small then r else { r with cost := r.cost + c }

/-- `base64_to_binary_safe_impl` on `[p, n)` with `cap` bytes of output. When the call is over,
the steps back over ignorable characters cost at most the length of the input. -/
def safe (p cap : Nat) : Res :=
  let w := min (n - p) (cap / 3 * 4)
  let k := K.f p w false
  let r :=
    if w = n - p then stop (w + 1)
    else if k.err = .remainder then (scalarTail s g pol n cap p).after 0 (w + 1)
    else if k.err = .other then stop (w + 1)
    else if stopPad s g p k.inp then stop (w + 1)
    else if k.inp ≠ 0 ∧ 192 ≤ cap - k.out then
      (again s g pol n K (p + k.inp) (cap - k.out) k.out).after k.out (w + 1)
    else (scalarTail s g pol n (cap - k.out) (p + k.inp)).after k.out (w + 1)
  r.finish (n - p)

/-- What one fast pass that does not end the loop guarantees. -/
theorem pass_facts (p w r : Nat) (hw : w ≤ r / 3 * 4) (he : (K.f p w false).err = .ok)
    (hp : ¬ stopPad s g p (K.f p w false).inp) :
    let k := K.f p w false
    k.inp ≤ w ∧ k.out ≤ r ∧ 4 * k.out + 3 * cnt s p = 3 * cnt s (p + k.inp) ∧
    Past s g (p + k.inp) (p + w) ∧ Clear s g p (p + k.inp) ∧
    p + w ≤ p + k.inp + (r - k.out) / 3 * 4 + (w - r / 3 * 4) ∧
    (k.out = 0 → k.inp = 0 ∨ k.inp = w) ∧ (0 < k.out → cnt s p + 4 ≤ cnt s (p + k.inp)) := by
  have h1 := K.inp_le p w false
  have ⟨h2, h7, h3⟩ := K.full p w he hp
  have h4 := K.ends p w he hp
  simp only
  generalize K.f p w false = k at *
  have hm := cnt_mono s (Nat.le_add_right p k.inp)
  refine ⟨h1, by omega, h2, h3, h7, by omega, fun h0 => ?_, fun h0 => by omega⟩
  rcases h4 with h | h | h
  · exact Or.inl h
  · exact Or.inr h
  · left
    rcases Nat.eq_zero_or_pos k.inp with hz | hz
    · exact hz
    · have e : p + k.inp = (p + k.inp - 1) + 1 := by omega
      have h5 := cnt_mono s (show p ≤ p + k.inp - 1 by omega)
      have h6 : cnt s (p + k.inp) = cnt s (p + k.inp - 1) + 1 := by
        rw [e]; simp [cnt, h]
      omega

/-- Moves the specification of the rest of a call back to the start `p` of a pass. -/
theorem CallSpec.after {a b c n p p' r o : Nat} {x : Res} (h : CallSpec s g a b c n p' (r - o) x)
    (hp : p ≤ p') (ho : o ≤ r) (hc : 4 * o + 3 * cnt s p = 3 * cnt s p')
    (hcl : Clear s g p p') (extra : Nat) :
    (x.after o extra).cost ≤ a * (n - p') + c + extra ∧
    ((x.after o extra).small = true → p ≤ (x.after o extra).pos ∧
      r ≤ (x.after o extra).out + 2 ∧ (x.after o extra).out ≤ r ∧
      4 * (x.after o extra).out + 3 * cnt s p = 3 * cnt s (x.after o extra).pos ∧
      Clear s g p (x.after o extra).pos ∧
      ∃ q, (x.after o extra).pos ≤ q ∧ q ≤ n ∧ Past s g (x.after o extra).pos q ∧
        (x.after o extra).cost ≤ a * (q - p') + b * (r - o) + c + extra) := by
  have ht := h.total
  simp only [Res.after]
  refine ⟨by omega, fun hs => ?_⟩
  have ⟨h1, h2, h3, h4, hc', q, q1, q2, q3, q4⟩ := h.small hs
  exact ⟨by omega, by omega, by omega, by omega, hcl.trans hc', q, q1, q2, q3, by omega⟩

/-- `m` is the end of the previous window. A pass may consume little of its window, but the next
pass that goes on gets past `m`: two consecutive passes pay for a window. -/
theorem again_spec : ∀ (k p r last m : Nat), n - p < k → p ≤ m → m ≤ n → m ≤ p + r / 3 * 4 →
    Past s g p m →
    let x := again s g pol n K p r last
    x.cost ≤ 90 * (n - p) + 90 * (n - m) + 6100 ∧
    (x.small = true → p ≤ x.pos ∧ r ≤ x.out + 2 ∧ x.out ≤ r ∧
      4 * x.out + 3 * cnt s p = 3 * cnt s x.pos ∧ Clear s g p x.pos ∧
      ∃ q, m ≤ q ∧ x.pos ≤ q ∧ q ≤ n ∧ Past s g x.pos q ∧
        x.cost ≤ 90 * (q - p) + 90 * (q - m) + 120 * r + 6100) := by
  intro k
  induction k with
  | zero => intro p r last m hk; omega
  | succ k ih =>
    intro p r last m hk hpm hmn hmr hcm
    have hp1 : ∃ p1, p1 = (if last = 0 then skipIgn s g p (n - p) else p) ∧ p ≤ p1 ∧ p1 ≤ n ∧
        cnt s p1 = cnt s p ∧ Clear s g p p1 := by
      refine ⟨_, rfl, ?_⟩
      split
      · have h := skipIgn_spec s g (n - p) p
        exact ⟨h.1, by omega, h.2.2⟩
      · exact ⟨by omega, by omega, rfl, fun _ i _ _ => by omega⟩
    obtain ⟨p1, e1, hp1, hp1n, hcp, hcl⟩ := hp1
    -- every way out to the scalar tail
    have exit : ∀ o p' extra, p1 ≤ p' → p' ≤ n → o ≤ r → 4 * o + 3 * cnt s p = 3 * cnt s p' →
        Clear s g p p' → extra ≤ p1 - p + 2 + min (n - p1) (r / 3 * 4) →
        let x := (scalarTail s g pol n (r - o) p').after o extra
        x.cost ≤ 90 * (n - p) + 90 * (n - m) + 6100 ∧
        (x.small = true → p ≤ x.pos ∧ r ≤ x.out + 2 ∧ x.out ≤ r ∧
          4 * x.out + 3 * cnt s p = 3 * cnt s x.pos ∧ Clear s g p x.pos ∧
          ∃ q, m ≤ q ∧ x.pos ≤ q ∧ q ≤ n ∧ Past s g x.pos q ∧
            x.cost ≤ 90 * (q - p) + 90 * (q - m) + 120 * r + 6100) := by
      intro o p' extra h1 h2 h3 h4 hc' h5
      have h := (scalarTail_spec s g pol n (r - o) p' h2).after s g (by omega : p ≤ p') h3 h4 hc' extra
      have hpos : ((scalarTail s g pol n (r - o) p').after o extra).small = true →
          p' ≤ ((scalarTail s g pol n (r - o) p').after o extra).pos :=
        fun hs => ((scalarTail_spec s g pol n (r - o) p' h2).small hs).1
      simp only at h ⊢
      generalize (scalarTail s g pol n (r - o) p').after o extra = x at *
      refine ⟨by omega, fun hs => ?_⟩
      have ⟨a, b, c, d, hc, q, q1, q2, q3, q4⟩ := h.2 hs
      have := hpos hs
      exact ⟨a, b, c, d, hc, max q m, by omega, by omega, by omega,
        q3.max (hcm.shift a hc), by omega⟩
    have over : ∀ c, c ≤ p1 - p + 2 + min (n - p1) (r / 3 * 4) →
        (stop c).cost ≤ 90 * (n - p) + 90 * (n - m) + 6100 := by
      intro c hc; simp only [stop]; omega
    unfold again
    simp only [← e1]
    clear e1
    split
    · exact exit 0 p1 _ (Nat.le_refl _) hp1n (by omega) (by omega) hcl (by omega)
    · split
      · exact ⟨over _ (by omega), by simp [stop]⟩
      · split
        · exact exit 0 p1 _ (Nat.le_refl _) hp1n (by omega) (by omega) hcl (by omega)
        · split
          · exact ⟨over _ (by omega), by simp [stop]⟩
          · rename_i hd
            split
            · exact exit 0 p1 _ (Nat.le_refl _) hp1n (by omega) (by omega) hcl (by omega)
            · split
              · exact ⟨over _ (by omega), by simp [stop]⟩
              · split
                · exact ⟨over _ (by omega), by simp [stop]⟩
                · rename_i hr ho hs
                  have he : (K.f p1 (min (n - p1) (r / 3 * 4)) false).err = .ok := by
                    cases h : (K.f p1 (min (n - p1) (r / 3 * 4)) false).err <;> simp_all
                  have hf := pass_facts s g K p1 (min (n - p1) (r / 3 * 4)) r (by omega) he hs
                  simp only at hf
                  clear he hs hr ho
                  generalize K.f p1 (min (n - p1) (r / 3 * 4)) false = y at hf ⊢
                  obtain ⟨f1, f2, f3, f4, f8, f5, f6, f7⟩ := hf
                  split
                  · exact exit y.out (p1 + y.inp) _ (by omega) (by omega) f2 (by omega)
                      (hcl.trans f8) (by omega)
                  · rename_i hi
                    clear exit over
                    have hw : min (n - p1) (r / 3 * 4) = r / 3 * 4 := by omega
                    have hwn : p1 + r / 3 * 4 ≤ n := by omega
                    rw [hw] at f1 f4 f5 f6 ⊢
                    clear hd hw
                    have key : m ≤ p1 + y.inp ∨ y.inp = r / 3 * 4 := by
                      rcases Nat.eq_zero_or_pos y.out with h0 | h0
                      · right; have := f6 h0; omega
                      · left
                        have := f7 h0
                        exact hcm _ (hcl.trans f8) (by omega)
                    have hx := ih (p1 + y.inp) (r - y.out) y.out (p1 + r / 3 * 4) (by omega)
                      (by omega) hwn (by omega) f4
                    clear ih f4 f5 f6 f7
                    simp only at hx
                    generalize again s g pol n K (p1 + y.inp) (r - y.out) y.out = x at hx ⊢
                    simp only [Res.after]
                    refine ⟨by omega, fun hh => ?_⟩
                    have ⟨a, b, c, d, hc, q, q0, q1, q2, q3, q4⟩ := hx.2 hh
                    exact ⟨by omega, by omega, by omega, by omega, (hcl.trans f8).trans hc, q, by omega, q1, q2, q3, by omega⟩

theorem finish_spec {s : Input} {g : Bool} {n p cap : Nat} {x : Res} (ht : x.cost ≤ 181 * (n - p) + 6200)
    (hs : x.small = true → p ≤ x.pos ∧ cap ≤ x.out + 2 ∧ x.out ≤ cap ∧
      4 * x.out + 3 * cnt s p = 3 * cnt s x.pos ∧ Clear s g p x.pos ∧
      ∃ q, x.pos ≤ q ∧ q ≤ n ∧ Past s g x.pos q ∧ x.cost ≤ 182 * (q - p) + 122 * cap + 6200) :
    CallSpec s g 182 122 6200 n p cap (x.finish (n - p)) := by
  unfold Res.finish
  split
  · exact ⟨by omega, hs⟩
  · rename_i h
    exact ⟨by dsimp only; omega, fun h' => absurd h' h⟩

/-- One call of `base64_to_binary_safe`. `total`: at most linear in the length of the input.
`small`: a call that stops because the output is full costs at most linear in the input consumed
(up to `q`) and the size of the output. -/
theorem safe_spec (p cap : Nat) (hp : p ≤ n) :
    CallSpec s g 182 122 6200 n p cap (safe s g pol n K p cap) := by
  have fin : ∀ c, c ≤ n - p + 1 →
      CallSpec s g 182 122 6200 n p cap ((stop c).finish (n - p)) := by
    intro c hc
    exact finish_spec (by simp only [stop]; omega) (by simp [stop])
  have tail : ∀ o p', p ≤ p' → p' ≤ n → o ≤ cap → 4 * o + 3 * cnt s p = 3 * cnt s p' →
      Clear s g p p' → CallSpec s g 182 122 6200 n p cap (((scalarTail s g pol n (cap - o) p').after o
        (min (n - p) (cap / 3 * 4) + 1)).finish (n - p)) := by
    intro o p' h1 h2 h3 h4 hc'
    have h := (scalarTail_spec s g pol n (cap - o) p' h2).after s g h1 h3 h4 hc'
      (min (n - p) (cap / 3 * 4) + 1)
    generalize (scalarTail s g pol n (cap - o) p').after o (min (n - p) (cap / 3 * 4) + 1) = x at h ⊢
    refine finish_spec (by omega) fun hs => ?_
    have ⟨a, b, c, d, hc, q, q1, q2, q3, q4⟩ := h.2 hs
    exact ⟨a, b, c, d, hc, q, q1, q2, q3, by omega⟩
  unfold safe
  simp only
  split
  · exact fin _ (by omega)
  · split
    · exact tail 0 p (Nat.le_refl _) hp (by omega) (by omega) (fun _ i _ _ => by omega)
    · split
      · exact fin _ (by omega)
      · split
        · exact fin _ (by omega)
        · rename_i hd hr ho hs
          have he : (K.f p (min (n - p) (cap / 3 * 4)) false).err = .ok := by
            cases h : (K.f p (min (n - p) (cap / 3 * 4)) false).err <;> simp_all
          have hf := pass_facts s g K p (min (n - p) (cap / 3 * 4)) cap (by omega) he hs
          simp only at hf
          clear he hs hr ho
          generalize K.f p (min (n - p) (cap / 3 * 4)) false = y at hf ⊢
          obtain ⟨f1, f2, f3, f4, f8, f5, f6, f7⟩ := hf
          split
          · have hx := again_spec s g pol n K (n - (p + y.inp) + 1) (p + y.inp) (cap - y.out) y.out
              (p + min (n - p) (cap / 3 * 4)) (by omega) (by omega) (by omega) (by omega) f4
            simp only at hx
            clear fin tail
            generalize again s g pol n K (p + y.inp) (cap - y.out) y.out = x at hx ⊢
            refine finish_spec (by simp only [Res.after]; omega) fun hs => ?_
            simp only [Res.after] at hs ⊢
            have ⟨a, b, c, d, hc, q, q0, q1, q2, q3, q4⟩ := hx.2 hs
            exact ⟨by omega, by omega, by omega, by omega, f8.trans hc, q, q1, q2, q3, by omega⟩
          · exact tail y.out (p + y.inp) (by omega) (by omega) f2 f3 f8

/-- The loop of `atomic_base64_to_binary_safe_impl`, with `room` bytes of output left; `none` if
`fuel` passes are not enough. Each pass also copies at most 4096 bytes, and the steps back over
ignorable characters at the end cost at most `n`. -/
def atomicLoop : (fuel p room : Nat) → Option Nat
  | 0, _, _ => none
  | fuel + 1, p, room =>
    let r := safe s g pol n K p (min 4096 room)
    let c := r.cost + min 4096 room + 1
    if r.small = true ∧ ¬ room ≤ 4096 then
      (atomicLoop fuel r.pos (room - r.out)).map (· + c)
    else some (c + n)

theorem atomicLoop_spec : ∀ fuel p room m, n - p < fuel → p ≤ n → p ≤ m → m ≤ n → Past s g p m →
    ∃ c, atomicLoop s g pol n K fuel p room = some c ∧
      c ≤ 280 * (n - p) + 280 * (n - m) + n + 10300 := by
  intro fuel
  induction fuel with
  | zero => intro p room m h; omega
  | succ fuel ih =>
    intro p room m hf hp hpm hmn ht
    have h := safe_spec s g pol n K p (min 4096 room) hp
    unfold atomicLoop
    simp only
    generalize safe s g pol n K p (min 4096 room) = r at *
    split
    · rename_i hs
      have ⟨a, b, c, d, hcl, q, q1, q2, q3, q4⟩ := h.small hs.1
      have e : min 4096 room = 4096 := by omega
      rw [e] at *
      have hm := cnt_mono s a
      have hmp : m ≤ r.pos := ht r.pos hcl (by omega)
      have ⟨c', hc, hb⟩ := ih r.pos (room - r.out) q (by omega) (by omega) q1 q2 q3
      exact ⟨_, by rw [hc]; rfl, by dsimp only; omega⟩
    · have := h.total
      exact ⟨_, rfl, by omega⟩

/-- `atomic_base64_to_binary_safe` ends and takes linear time, for every input of length `n`,
every size `outlen` of the output, every option and every last-chunk policy. -/
theorem atomic_linear (outlen : Nat) :
    ∃ c, atomicLoop s g pol n K (n + 1) 0 outlen = some c ∧ c ≤ 561 * n + 10300 := by
  have ⟨c, h1, h2⟩ := atomicLoop_spec s g pol n K (n + 1) 0 outlen 0 (by omega) (by omega)
    (Nat.le_refl _) (by omega) (fun _ _ _ => Nat.zero_le _)
  exact ⟨c, h1, by omega⟩

/-- `base64_to_binary_safe` takes linear time. -/
theorem safe_linear (outlen : Nat) : (safe s g pol n K 0 outlen).cost ≤ 182 * n + 6200 := by
  have := (safe_spec s g pol n K 0 outlen (Nat.zero_le _)).total
  omega

end
end LinearTime
