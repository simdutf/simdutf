import SafetyMargins.ReplacementRest
/-
The vector `utf8_length_from_utf16_with_replacement` of the generic code
(westmere and haswell) and of arm64.

* `bytemask`: src/generic/utf16/utf8_length_from_utf16_bytemask.h:149-231,
  over `N` lanes of 16 bits, with the two-load path of 8 to 15 units when
  `N = 16` (`ends`, :121-147).
* `arm`: src/arm64/arm_convert_utf16_to_utf8.cpp:741-804, over 16 lanes of 8
  bits, with the two-load path (`armEnds`, :722-739).

Both return the scalar `result` (`bytemask_eq`, `arm_eq`): `SURROGATE` exactly
when the input has a surrogate, and the count `countRepl`. lsx, lasx, ppc64 and
rvv call the scalar function or have their own (README §6); icelake is
`ReplacementRest.iceLen` and `IcelakeReplLength`.

The counting: a unit counts 1, plus 1 above 0x7F, plus 1 above 0x7FF, so 3 for
a surrogate; a pair counts 6, and 2 are taken off (`identity`). The generic
loop adds -2 (0xFFFE) to the 16-bit lane of the high surrogate, which counted
2 in this block, so no lane wraps (`step_inv`).

All quantities are on the units after the byte swap of the non-native
endianness. `size_t` sums are `Nat`; a subtraction of `Nat` that would go below
0 would show in the equality with `countRepl`.
-/
namespace SafetyMargins.ReplLength16
open SafetyMargins SafetyMargins.Replacement SafetyMargins.ReplacementMore
open SafetyMargins.ReplacementRest (ind ccu pru lf L_map_iw prs_sum ccu_le ccu_high pru_le)
set_option autoImplicit false

/-! ## The identity -/

section
variable (xs : List Nat)
/-- Units above 0x7F and above 0x7FF among the first `k`. -/
def C (k : Nat) : Nat := sumTo (fun j => ccu (g xs j)) k
/-- Pairs that start before `k`. -/
def P (k : Nat) : Nat := sumTo (fun j => pru (g xs j) (g xs (j + 1))) k
/-- What unit `j` adds, the 2 of its pair taken off. -/
def net (j : Nat) : Nat := ccu (g xs j) - 2 * pru (g xs j) (g xs (j + 1))
/-- A surrogate among the first `k` units. -/
def S (k : Nat) : Bool := (List.range k).any fun j => isSur (g xs j)
end

theorem identity (xs : List Nat) : xs.length + C xs xs.length = countRepl xs + 2 * P xs xs.length := by
  have h := icelake_identity xs
  rw [L_map_iw, prs_sum] at h
  unfold C P; omega

theorem pru_not_sur (u v : Nat) (h : isSur u = false) : pru u v = 0 := by
  have : isHigh u = false := by
    cases e : isHigh u
    · rfl
    · rw [high_sur e] at h; cases h
  simp [pru, ind, this]

theorem net_sum (xs : List Nat) : ∀ k, sumTo (net xs) k + 2 * P xs k = C xs k := by
  intro k
  unfold P C
  induction k with
  | zero => rfl
  | succ k ih =>
    have := pru_le (g xs k) (g xs (k + 1))
    simp only [sumTo, net] at ih ⊢
    omega

theorem net_total (xs : List Nat) : xs.length + sumTo (net xs) xs.length = countRepl xs := by
  have := identity xs; have := net_sum xs xs.length; omega

theorem S_add (xs : List Nat) (p m : Nat) :
    S xs (p + m) = (S xs p || (List.range m).any fun i => isSur (g xs (p + i))) := by
  unfold S; rw [List.range_add, List.any_append, List.any_map]; rfl

theorem S_length (xs : List Nat) : S xs xs.length = xs.any isSur := by
  unfold S
  apply Bool.eq_iff_iff.mpr
  simp only [List.any_eq_true, List.mem_range]
  constructor
  · rintro ⟨j, hj, h⟩
    refine ⟨xs[j], List.getElem_mem hj, ?_⟩
    simpa [g, List.getD_eq_getElem?_getD, List.getElem?_eq_getElem hj] using h
  · rintro ⟨x, hx, h⟩
    obtain ⟨j, hj, rfl⟩ := List.getElem_of_mem hx
    exact ⟨j, hj, by simpa [g, List.getD_eq_getElem?_getD, List.getElem?_eq_getElem hj] using h⟩

/-! ## The last register

Lanes `t`, of which the first `N - rem` are cleared and the others are the last
`rem` units; or the units of a short input followed by zeros. -/

/-- The lanes after `& keep_last(rem)`: the load at `in + size - N`, its first
`N - rem` lanes cleared
(src/generic/utf16/utf8_length_from_utf16_bytemask.h:8-21,
src/arm64/arm_convert_utf16_to_utf8.cpp:594-600). -/
def lastLanes (N : Nat) (xs : List Nat) (rem i : Nat) : Nat :=
  if N - rem ≤ i then g xs (xs.length - N + i) else 0

theorem last_sum (N : Nat) (xs : List Nat) (pos : Nat) (hN : N ≤ xs.length) (hp : pos ≤ xs.length)
    (hr : xs.length - pos ≤ N) (f : Nat → Nat → Nat) (hf : ∀ v, f 0 v = 0) :
    sumTo (fun i => f (lastLanes N xs (xs.length - pos) i) (lastLanes N xs (xs.length - pos) (i + 1))) N
      = sumTo (fun k => f (g xs (pos + k)) (g xs (pos + k + 1))) (xs.length - pos) := by
  have e := sumTo_add (fun i => f (lastLanes N xs (xs.length - pos) i)
    (lastLanes N xs (xs.length - pos) (i + 1))) (N - (xs.length - pos)) (xs.length - pos)
  rw [show N - (xs.length - pos) + (xs.length - pos) = N by omega] at e
  rw [e, sumTo_congr _ (fun _ => 0) (N - (xs.length - pos)) (fun i hi => by
    rw [show lastLanes N xs (xs.length - pos) i = 0 by unfold lastLanes; rw [ite_eq_right (by omega)]]
    exact hf _), sumTo_zero, Nat.zero_add]
  apply sumTo_congr
  intro k hk
  simp only [lastLanes]
  rw [ite_eq_left (by omega), ite_eq_left (by omega),
    show xs.length - N + (N - (xs.length - pos) + k) = pos + k by omega,
    show xs.length - N + (N - (xs.length - pos) + k + 1) = pos + k + 1 by omega]

theorem last_lt (N : Nat) (xs : List Nat) (hu : U16 xs) (rem i : Nat) :
    lastLanes N xs rem i < 65536 := by
  unfold lastLanes; split
  · exact g_lt xs hu _
  · decide

/-- The totals of the last register, added to those of the first `pos` units. -/
theorem last_totals (N : Nat) (xs : List Nat) (pos : Nat) (hN : N ≤ xs.length) (hp : pos ≤ xs.length)
    (hr : xs.length - pos ≤ N) :
    let t := lastLanes N xs (xs.length - pos)
    C xs pos + sumTo (fun i => ccu (t i)) N = C xs xs.length ∧
    P xs pos + sumTo (fun i => pru (t i) (t (i + 1))) N = P xs xs.length ∧
    (S xs pos || (List.range N).any fun i => isSur (t i)) = S xs xs.length := by
  have e : pos + (xs.length - pos) = xs.length := by omega
  have a1 := last_sum N xs pos hN hp hr (fun u _ => ccu u) (fun _ => rfl)
  have a2 := last_sum N xs pos hN hp hr pru (fun v => by simp [pru, ind, isHigh])
  have b1 := sumTo_add (fun j => ccu (g xs j)) pos (xs.length - pos)
  have b2 := sumTo_add (fun j => pru (g xs j) (g xs (j + 1))) pos (xs.length - pos)
  have b3 := S_add xs pos (xs.length - pos)
  rw [e] at b1 b2 b3
  simp only
  refine ⟨?_, ?_, ?_⟩
  · unfold C; rw [b1]; exact congrArg _ a1
  · unfold P; rw [b2]; exact congrArg _ a2
  · rw [b3]
    congr 1
    apply Bool.eq_iff_iff.mpr
    simp only [List.any_eq_true, List.mem_range]
    constructor
    · rintro ⟨i, hi, h⟩
      unfold lastLanes at h
      split at h
      · refine ⟨i - (N - (xs.length - pos)), by omega, ?_⟩
        rwa [show pos + (i - (N - (xs.length - pos))) = xs.length - N + i by omega]
      · simp [isSur] at h
    · rintro ⟨k, hk, h⟩
      refine ⟨N - (xs.length - pos) + k, by omega, ?_⟩
      unfold lastLanes
      rw [ite_eq_left (by omega), show xs.length - N + (N - (xs.length - pos) + k) = pos + k by omega]
      exact h

/-- A short input in a register of `N` lanes, zeros after it. -/
theorem short_totals (N : Nat) (xs : List Nat) (hN : xs.length ≤ N) :
    sumTo (fun i => ccu (g xs i)) N = C xs xs.length ∧
    sumTo (fun i => pru (g xs i) (g xs (i + 1))) N = P xs xs.length ∧
    S xs N = S xs xs.length := by
  have e : xs.length + (N - xs.length) = N := by omega
  have b1 := sumTo_add (fun j => ccu (g xs j)) xs.length (N - xs.length)
  have b2 := sumTo_add (fun j => pru (g xs j) (g xs (j + 1))) xs.length (N - xs.length)
  have b3 := S_add xs xs.length (N - xs.length)
  have z : ∀ i, g xs (xs.length + i) = 0 := fun i => g_past xs _ (by omega)
  rw [e] at b1 b2 b3
  have z1 : sumTo (fun i => ccu (g xs (xs.length + i))) (N - xs.length) = 0 := by
    rw [sumTo_congr _ (fun _ => 0) _ (fun i _ => by rw [z]; rfl), sumTo_zero]
  have z2 : sumTo (fun i => pru (g xs (xs.length + i)) (g xs (xs.length + i + 1))) (N - xs.length) = 0 := by
    rw [sumTo_congr _ (fun _ => 0) _ (fun i _ => by rw [z]; simp [pru, ind, isHigh]), sumTo_zero]
  refine ⟨?_, ?_, ?_⟩
  · unfold C; omega
  · unfold P; omega
  · rw [b3]
    simp [z, isSur]

/-! ## The generic loop -/

theorem c01 (u : Nat) (h : u < 65536) : c0 u + c1 u = ccu u := by
  obtain ⟨a, b, -⟩ := lf u h
  unfold c0 c1 ccu
  rw [← a, ← b]
  have aux : ∀ x : Nat, min x 1 = ind (x != 0) := by
    intro x; unfold ind
    by_cases hx : x = 0
    · simp [hx]
    · simp [hx]; omega
  rw [aux, aux]

theorem surM_eq (u : Nat) (h : u < 65536) : surM u = isSur u := (lf u h).2.2.1

theorem pairM (u v : Nat) (hu : u < 65536) (hv : v < 65536) :
    (hiM u &&& loM v) &&& 0xfffe = if pru u v = 1 then 0xfffe else 0 := by
  unfold hiM loM pru
  rw [(lf u hu).2.2.2.1, (lf v hv).2.2.2.2.1]
  cases isHigh u <;> cases isLow v <;> decide

/-- `v_count`, `count`, `any_surrogates`, `iteration`. -/
structure Loop where
  vc : Nat → Nat
  count : Nat
  any : Bool
  iter : Nat

/-- One iteration of the loop (src/generic/utf16/utf8_length_from_utf16_bytemask.h:176-210) at `pos`, `N` lanes: the two 16-bit
additions into `v_count`; when the block has a surrogate, the lanes
`(is_high & next_is_low) & 0xfffe`, with `input_next` loaded at `pos + 1`; the
flush every `max_iterations` (`sum()` widens:
src/simdutf/westmere/simd16-inl.h, src/simdutf/haswell/simd16-inl.h). -/
def step (N : Nat) (xs : List Nat) (st : Loop) (pos : Nat) : Loop :=
  let s := (List.range N).any fun i => surM (g xs (pos + i))
  let vc := fun i =>
    let v := addw (addw (st.vc i) (c0 (g xs (pos + i)))) (c1 (g xs (pos + i)))
    if s then addw v ((hiM (g xs (pos + i)) &&& loM (g xs (pos + 1 + i))) &&& 0xfffe) else v
  if st.iter - 1 = 0 then ⟨fun _ => 0, st.count + sumTo vc N, st.any || s, maxIt⟩
  else ⟨vc, st.count, st.any || s, st.iter - 1⟩

/-- `b` iterations, block `b` at `b * N`. -/
def loop (N : Nat) (xs : List Nat) : Nat → Loop
  | 0 => ⟨fun _ => 0, xs.length, false, maxIt⟩
  | b + 1 => step N xs (loop N xs b) (b * N)

/-- `count_ones` of a bit mask of `n` bits. -/
def pop (n : Nat) (m : Nat → Bool) : Nat := sumTo (fun b => ind (m b)) n

/-- `count_ones(is_high & (is_low >> 2))` (src/generic/utf16/utf8_length_from_utf16_bytemask.h:227-228) for lanes `t`:
`to_bitmask()` has two bits per lane. -/
def pairPop (N : Nat) (t : Nat → Nat) : Nat :=
  pop (2 * N) fun b => (t (b / 2) &&& 0xfc00 == 0xd800) &&
    (decide (b + 2 < 2 * N) && (t ((b + 2) / 2) &&& 0xfc00 == 0xdc00))

/-- After the loop (:211-230), at `pos`: `v_count.sum()`, then the last register. -/
def tail (N : Nat) (xs : List Nat) (st : Loop) (pos : Nat) : Bool × Nat :=
  let count := st.count + sumTo st.vc N
  let t := lastLanes N xs (xs.length - pos)
  let count := count + sumTo (fun i => addw (c0 (t i)) (c1 (t i))) N
  if ((List.range N).any fun i => surM (t i)) = true then (true, count - pairPop N t)
  else (st.any, count)

/-! ### 8 to 15 units, `N = 16` -/

/-- The lanes of `load_ends(in, 2 * size)`: the first 8 units, the last 8. -/
def endLanes (xs : List Nat) (i : Nat) : Nat :=
  if i < 8 then g xs i else g xs (xs.length - 8 + (i - 8))

/-- `join_ends(bitmask, size)` (:116-119), bit `b`: the low 16 bits stay, and
the high ones move down by `32 - 2 * size`. -/
def joinEnds (size : Nat) (m : Nat → Bool) (b : Nat) : Bool :=
  if b < 16 then m b else decide (b + (32 - 2 * size) < 32) && m (b + (32 - 2 * size))

/-- **`utf8_length_from_utf16_with_replacement_ends`** (:121-147). -/
def ends (xs : List Nat) : Bool × Nat :=
  let bit := fun (f : Nat → Bool) => joinEnds xs.length fun b => f (endLanes xs (b / 2))
  let c0 := bit fun u => !(u &&& 0xff80 == 0)
  let c1 := bit fun u => !(u &&& 0xf800 == 0)
  let count := xs.length + (pop 32 c0 + pop 32 c1) / 2
  if ((List.range 16).any fun i => surM (endLanes xs i)) = false then (false, count)
  else
    let hi := bit fun u => u &&& 0xfc00 == 0xd800
    let lo := bit fun u => u &&& 0xfc00 == 0xdc00
    (true, count - pop 32 fun b => hi b && (decide (b + 2 < 32) && lo (b + 2)))

/-- **The generic `utf8_length_from_utf16_with_replacement`** (:149-231;
westmere `N = 8`, haswell `N = 16`): `(error == SURROGATE, count)`. Below `N`
units the scalar function, or `ends`; else the loop, whose test
`pos + N < size` passes `(size - 1) / N` times (`arm_iters`), and `tail`. -/
def bytemask (N : Nat) (xs : List Nat) : Bool × Nat :=
  if N = 16 ∧ 8 ≤ xs.length ∧ xs.length < 16 then ends xs
  else if xs.length < N then (xs.any isSur, countRepl xs)
  else tail N xs (loop N xs ((xs.length - 1) / N)) ((xs.length - 1) / N * N)

theorem any_surM (t : Nat → Nat) (N : Nat) (ht : ∀ i, t i < 65536) :
    ((List.range N).any fun i => surM (t i)) = (List.range N).any fun i => isSur (t i) :=
  congrArg _ (funext fun i => surM_eq _ (ht i))

/-- Loop invariant: since the last flush each `v_count` lane is at most
`2 * iterations`, so no 16-bit lane wraps; the total is that of the units. -/
def LInv (N : Nat) (xs : List Nat) (st : Loop) (k : Nat) : Prop :=
  1 ≤ st.iter ∧ st.iter ≤ maxIt ∧ (∀ i, i < N → st.vc i ≤ 2 * (maxIt - st.iter)) ∧
  st.count + sumTo st.vc N = xs.length + sumTo (net xs) k ∧ st.any = S xs k

theorem step_inv (N : Nat) (xs : List Nat) (hu : U16 xs) (st : Loop) (pos : Nat)
    (h : LInv N xs st pos) : LInv N xs (step N xs st pos) (pos + N) := by
  obtain ⟨i1, i2, i3, i4, i5⟩ := h
  have hs := any_surM (fun i => g xs (pos + i)) N (fun i => g_lt xs hu _)
  have hvc : ∀ i, i < N →
      (if ((List.range N).any fun i => surM (g xs (pos + i))) = true then
        addw (addw (addw (st.vc i) (c0 (g xs (pos + i)))) (c1 (g xs (pos + i))))
          ((hiM (g xs (pos + i)) &&& loM (g xs (pos + 1 + i))) &&& 0xfffe)
        else addw (addw (st.vc i) (c0 (g xs (pos + i)))) (c1 (g xs (pos + i)))) =
      st.vc i + net xs (pos + i) := by
    intro i hi
    have hb := i3 i hi
    have hc := c01 _ (g_lt xs hu (pos + i))
    have hc2 := ccu_le (g xs (pos + i))
    have hp := pru_le (g xs (pos + i)) (g xs (pos + i + 1))
    have hv : addw (addw (st.vc i) (c0 (g xs (pos + i)))) (c1 (g xs (pos + i))) =
        st.vc i + ccu (g xs (pos + i)) := by
      rw [← hc]; unfold addw maxIt at *; omega
    rw [hv]
    unfold net
    split
    · rw [show pos + 1 + i = pos + i + 1 by omega, pairM _ _ (g_lt xs hu _) (g_lt xs hu _)]
      have : pru (g xs (pos + i)) (g xs (pos + i + 1)) ≤ 1 := by unfold pru ind; split <;> omega
      unfold addw maxIt at *
      split <;> omega
    · rename_i hn
      rw [hs] at hn
      simp only [List.any_eq_true, List.mem_range, not_exists, not_and, Bool.not_eq_true] at hn
      rw [pru_not_sur _ _ (hn i hi)]; omega
  have hsum := sumTo_congr _ _ N hvc
  rw [sumTo_plus] at hsum
  have ha := sumTo_add (net xs) pos N
  have hS := S_add xs pos N
  rw [← hs, ← i5] at hS
  unfold step
  simp only
  split
  · refine ⟨by simp [maxIt], by simp, fun i _ => by simp, ?_, hS.symm⟩
    simp only [sumTo_zero]; rw [hsum, ha]; omega
  · refine ⟨by simp only; omega, by simp only; omega, fun i hi => ?_, ?_, hS.symm⟩
    · simp only
      rw [hvc i hi]
      have := i3 i hi; have := ccu_le (g xs (pos + i)); unfold net; omega
    · simp only; rw [hsum, ha]; omega

theorem loop_inv (N : Nat) (xs : List Nat) (hu : U16 xs) : ∀ b, LInv N xs (loop N xs b) (b * N) := by
  intro b
  induction b with
  | zero =>
    simp only [loop, Nat.zero_mul]
    exact ⟨by simp [maxIt], by simp, fun i _ => by simp, by simp [sumTo_zero, sumTo], rfl⟩
  | succ b ih =>
    rw [Nat.succ_mul]; exact step_inv N xs hu _ _ ih

/-- Two bits per lane. -/
theorem sum_half (f : Nat → Nat) : ∀ N, sumTo (fun b => f (b / 2)) (2 * N) = 2 * sumTo f N := by
  intro N
  induction N with
  | zero => rfl
  | succ N ih =>
    rw [show 2 * (N + 1) = 2 * N + 1 + 1 by omega]
    simp only [sumTo, ih, show (2 * N) / 2 = N by omega, show (2 * N + 1) / 2 = N by omega]
    omega

theorem pairPop_eq (N : Nat) (t : Nat → Nat) (ht : ∀ i, t i < 65536) (h0 : t N = 0) :
    pairPop N t = 2 * sumTo (fun i => pru (t i) (t (i + 1))) N := by
  unfold pairPop pop
  rw [← sum_half]
  apply sumTo_congr
  intro b hb
  dsimp only
  rw [(lf _ (ht _)).2.2.2.1, (lf _ (ht _)).2.2.2.2.1, show (b + 2) / 2 = b / 2 + 1 by omega]
  unfold pru
  by_cases h : b + 2 < 2 * N
  · simp [h]
  · have : b / 2 + 1 = N := by omega
    rw [this, h0]; simp [h, isLow]

theorem tail_res (N : Nat) (xs : List Nat) (hu : U16 xs) (hN : N ≤ xs.length) (st : Loop) (pos : Nat)
    (hp : pos ≤ xs.length) (hr : xs.length - pos ≤ N) (h : LInv N xs st pos) :
    tail N xs st pos = (xs.any isSur, countRepl xs) := by
  obtain ⟨-, -, -, i4, i5⟩ := h
  have hlt := last_lt N xs hu (xs.length - pos)
  obtain ⟨t1, t2, t3⟩ := last_totals N xs pos hN hp hr
  have hid := identity xs
  have hn := net_sum xs pos
  have h0 : lastLanes N xs (xs.length - pos) N = 0 := by
    unfold lastLanes; split
    · exact g_past xs _ (by omega)
    · rfl
  have hpp := pairPop_eq N _ hlt h0
  unfold tail
  dsimp only
  rw [any_surM _ N hlt, hpp, sumTo_congr (fun i => addw (c0 (lastLanes N xs (xs.length - pos) i))
      (c1 (lastLanes N xs (xs.length - pos) i))) (fun i => ccu (lastLanes N xs (xs.length - pos) i)) N
    (fun i _ => by
      have := ccu_le (lastLanes N xs (xs.length - pos) i)
      rw [← c01 _ (hlt i)] at this ⊢
      unfold addw; omega), ← S_length, ← t3]
  split
  · rename_i hs
    rw [hs, Bool.or_true]
    refine Prod.ext rfl ?_
    simp only; omega
  · rename_i hs
    have hz : sumTo (fun i => pru (lastLanes N xs (xs.length - pos) i)
        (lastLanes N xs (xs.length - pos) (i + 1))) N = 0 := by
      simp only [List.any_eq_true, List.mem_range, not_exists, not_and, Bool.not_eq_true] at hs
      rw [sumTo_congr _ (fun _ => 0) N (fun i hi => pru_not_sur _ _ (hs i hi)), sumTo_zero]
    simp only [Bool.not_eq_true] at hs
    rw [hs, Bool.or_false, i5]
    refine Prod.ext rfl ?_
    simp only; omega

/-- The joined bits are those of the units in order, then zeros. -/
theorem join_bit (xs : List Nat) (h8 : 8 ≤ xs.length) (h16 : xs.length < 16) (f : Nat → Bool)
    (hf : f 0 = false) (b : Nat) (hb : b < 32) :
    joinEnds xs.length (fun b => f (endLanes xs (b / 2))) b = f (g xs (b / 2)) := by
  unfold joinEnds endLanes
  dsimp only
  split
  · rw [ite_eq_left (by omega)]
  · by_cases h : b + (32 - 2 * xs.length) < 32
    · rw [ite_eq_right (by omega), decide_eq_true h, Bool.true_and,
        show xs.length - 8 + ((b + (32 - 2 * xs.length)) / 2 - 8) = b / 2 by omega]
    · rw [g_past xs (b / 2) (by omega), hf, decide_eq_false h, Bool.false_and]

theorem ends_eq (xs : List Nat) (hu : U16 xs) (h8 : 8 ≤ xs.length) (h16 : xs.length < 16) :
    ends xs = (xs.any isSur, countRepl xs) := by
  obtain ⟨t1, t2, t3⟩ := short_totals 16 xs (by omega)
  have hid := identity xs
  have hg := g_lt xs hu
  have hpop : ∀ (m : Nat → Bool) (f : Nat → Bool), (∀ b, b < 32 → m b = f (b / 2)) →
      pop 32 m = 2 * sumTo (fun i => ind (f i)) 16 := by
    intro m f h
    unfold pop
    rw [← sum_half (fun i => ind (f i)) 16]
    exact sumTo_congr _ _ _ (fun b hb => by rw [h b hb])
  have p0 := hpop (joinEnds xs.length fun b => !(endLanes xs (b / 2) &&& 0xff80 == 0)) (fun i => decide (g xs i > 0x7F)) (fun b hb => by
    rw [join_bit xs h8 h16 (fun u => !(u &&& 0xff80 == 0)) (by decide) b hb]
    exact (lf _ (hg _)).1)
  have p1 := hpop (joinEnds xs.length fun b => !(endLanes xs (b / 2) &&& 0xf800 == 0)) (fun i => decide (g xs i > 0x7FF)) (fun b hb => by
    rw [join_bit xs h8 h16 (fun u => !(u &&& 0xf800 == 0)) (by decide) b hb]
    exact (lf _ (hg _)).2.1)
  have hC : sumTo (fun i => ind (decide (g xs i > 0x7F))) 16 +
      sumTo (fun i => ind (decide (g xs i > 0x7FF))) 16 = C xs xs.length := by
    rw [← sumTo_plus, ← t1]; rfl
  have p2 := hpop (fun b =>
      joinEnds xs.length (fun b => endLanes xs (b / 2) &&& 0xfc00 == 0xd800) b &&
        (decide (b + 2 < 32) &&
          joinEnds xs.length (fun b => endLanes xs (b / 2) &&& 0xfc00 == 0xdc00) (b + 2)))
    (fun i => isHigh (g xs i) && isLow (g xs (i + 1))) (fun b hb => by
      rw [join_bit xs h8 h16 (fun u => u &&& 0xfc00 == 0xd800) (by decide) b hb, (lf _ (hg _)).2.2.2.1]
      by_cases h : b + 2 < 32
      · rw [join_bit xs h8 h16 (fun u => u &&& 0xfc00 == 0xdc00) (by decide) _ h,
          (lf _ (hg _)).2.2.2.2.1, show (b + 2) / 2 = b / 2 + 1 by omega]
        simp [h]
      · rw [g_past xs (b / 2 + 1) (by omega)]; simp [h, isLow])
  have hP : sumTo (fun i => ind (isHigh (g xs i) && isLow (g xs (i + 1)))) 16 = P xs xs.length := t2
  have hlanes : ∀ i, endLanes xs i < 65536 := by intro i; unfold endLanes; split <;> exact hg _
  have hany : ((List.range 16).any fun i => surM (endLanes xs i)) = S xs xs.length := by
    rw [any_surM _ 16 hlanes]
    apply Bool.eq_iff_iff.mpr
    unfold S
    simp only [List.any_eq_true, List.mem_range]
    constructor
    · rintro ⟨i, hi, h⟩
      unfold endLanes at h
      split at h
      · exact ⟨i, by omega, h⟩
      · refine ⟨xs.length - 8 + (i - 8), ?_, h⟩
        refine Nat.lt_of_not_le fun hc => ?_
        rw [g_past xs _ hc] at h; simp [isSur] at h
    · rintro ⟨j, hj, h⟩
      by_cases h8' : j < 8
      · exact ⟨j, by omega, by unfold endLanes; rwa [ite_eq_left h8']⟩
      · refine ⟨j + 16 - xs.length, by omega, ?_⟩
        unfold endLanes
        rwa [ite_eq_right (by omega), show xs.length - 8 + (j + 16 - xs.length - 8) = j by omega]
  unfold ends
  dsimp only
  rw [hany, S_length, p0, p1, p2, hP]
  cases h : xs.any isSur
  · have hz : P xs xs.length = 0 := by
      rw [← S_length] at h
      unfold S at h
      simp only [List.any_eq_false, List.mem_range, Bool.not_eq_true] at h
      unfold P
      rw [sumTo_congr _ (fun _ => 0) _ (fun i hi => pru_not_sur _ _ (h i hi)), sumTo_zero]
    simp only [ite_true, Prod.mk.injEq, true_and]
    omega
  · simp only [Bool.true_eq_false, ite_false, Prod.mk.injEq, true_and]
    omega

/-- **The generic length with replacement** returns the scalar `result` on
every input, for every width `N ≥ 1`: `SURROGATE` exactly when the input has a
surrogate, and `countRepl`. -/
theorem bytemask_eq (N : Nat) (hN : 0 < N) (xs : List Nat) (hu : U16 xs) :
    bytemask N xs = (xs.any isSur, countRepl xs) := by
  unfold bytemask
  split
  · rename_i h; exact ends_eq xs hu h.2.1 h.2.2
  split
  · rfl
  rename_i hlen
  have h1 := Nat.div_mul_le_self (xs.length - 1) N
  have h2 := Nat.lt_div_mul_add (a := xs.length - 1) hN
  exact tail_res N xs hu (by omega) _ _ (by omega) (by omega) (loop_inv N xs hu _)

/-! ## arm64 -/

/-- `c1 + c0` in an 8-bit lane, on the deinterleaved bytes `u / 256` and
`u % 256` (src/arm64/arm_convert_utf16_to_utf8.cpp:707-709). -/
def armCC (u : Nat) : Nat :=
  min ((u % 256 &&& 0x80) ||| u / 256) 1 + min (u / 256 &&& 0xF8) 1
/-- `vcleq_u8(vsubq_u8(high, 0xd8), 7)` (:705-706). -/
def armS (u : Nat) : Bool := decide ((u / 256 + 256 - 0xD8) % 256 ≤ 7)
/-- The lane `is_high & next_is_low & 2` (:713-717), `v` the next unit. -/
def armPair (u v : Nat) : Nat :=
  ((if u / 256 &&& 0xFC == 0xD8 then 0xFF else 0) &&&
    (if v / 256 &&& 0xFC == 0xDC then 0xFF else 0)) &&& 2

/-- The arm64 lane facts, per 16-bit value. -/
def armFacts (u : Nat) : Bool :=
  armCC u == ccu u && armS u == isSur u &&
  (u / 256 &&& 0xFC == 0xD8) == isHigh u && (u / 256 &&& 0xFC == 0xDC) == isLow u

/-- Checked on all 65536 values (`decide +kernel`, a finite exhaustive check). -/
theorem armFacts_all : (List.range 65536).all armFacts = true := by decide +kernel

theorem arm_facts (u : Nat) (h : u < 65536) :
    armCC u = ccu u ∧ armS u = isSur u ∧
    (u / 256 &&& 0xFC == 0xD8) = isHigh u ∧ (u / 256 &&& 0xFC == 0xDC) = isLow u := by
  have := List.all_eq_true.mp armFacts_all u (List.mem_range.mpr h)
  simp only [armFacts, Bool.and_eq_true, beq_iff_eq] at this
  exact ⟨this.1.1.1, this.1.1.2, this.1.2, this.2⟩

theorem armPair_eq (u v : Nat) (hu : u < 65536) (hv : v < 65536) : armPair u v = 2 * pru u v := by
  unfold armPair pru
  rw [(arm_facts u hu).2.2.1, (arm_facts v hv).2.2.2]
  cases isHigh u <;> cases isLow v <;> decide

/-- `v_count` of a register of 16 lanes `t` (`t 16` is the lane that `vextq_u8`
brings in: the unit after the block, or 0): with a surrogate in the register,
`vsubq_u8` of the pairs. 8-bit lanes. -/
def armV (t : Nat → Nat) (i : Nat) : Nat :=
  if (List.range 16).any (fun i => armS (t i)) = true
  then (armCC (t i) + 256 - armPair (t i) (t (i + 1))) % 256 else armCC (t i)

/-- The 8 lanes of `acc` after `b` blocks from `pos` (:764-793): `vpadalq_u8`
adds two neighbours to each 16-bit lane. -/
def armAcc (xs : List Nat) (pos : Nat) : Nat → Nat → Nat
  | 0, _ => 0
  | b + 1, j => (armAcc xs pos b j + (armV (fun i => g xs (pos + b * 16 + i)) (2 * j) +
      armV (fun i => g xs (pos + b * 16 + i)) (2 * j + 1))) % 65536

/-- `any_surrogates` over the same blocks. -/
def armAny (xs : List Nat) (pos : Nat) : Nat → Bool
  | 0 => false
  | b + 1 => armAny xs pos b || (List.range 16).any fun i => armS (g xs (pos + b * 16 + i))

/-- The outer loop (:763-795) with fuel: at most 8192 blocks between two sums.
`(pos, count, any_surrogates)`. -/
def armLoop (xs : List Nat) : Nat → Nat → Nat → Bool → Nat × Nat × Bool
  | 0, pos, count, any => (pos, count, any)
  | f + 1, pos, count, any =>
    if 16 + 1 ≤ xs.length - pos then
      let blocks := min ((xs.length - pos - 1) / 16) 8192
      armLoop xs f (pos + blocks * 16) (count + sumTo (armAcc xs pos blocks) 8) (any || armAny xs pos blocks)
    else (pos, count, any)

/-- `arm64_finish_utf8_length_with_replacement` (:701-720). -/
def armFinish (t : Nat → Nat) (count : Nat) (any : Bool) : Bool × Nat :=
  (any || (List.range 16).any (fun i => armS (t i)), count + sumTo (armV t) 16)

/-- The lanes of `..._ends` (:722-739): `vuzp1q_u8`/`vuzp2q_u8` of the first and
last 8 units, then `vqtbl1q_u8` with the index `i`, plus `16 - size` from lane 8
on; an index above 15 gives 0. -/
def armEnds (xs : List Nat) (i : Nat) : Nat :=
  let index := if i < 8 then i else i + (16 - xs.length)
  if index < 16 then endLanes xs index else 0

/-- **`arm64_utf8_length_from_utf16_with_replacement`** (:741-804). -/
def arm (xs : List Nat) : Bool × Nat :=
  if 8 ≤ xs.length ∧ xs.length < 16 then armFinish (armEnds xs) xs.length false
  else if xs.length < 16 then (xs.any isSur, countRepl xs)
  else
    let r := armLoop xs xs.length 0 xs.length false
    armFinish (lastLanes 16 xs (xs.length - r.1)) r.2.1 r.2.2

theorem any_armS (t : Nat → Nat) (ht : ∀ i, t i < 65536) :
    ((List.range 16).any fun i => armS (t i)) = (List.range 16).any fun i => isSur (t i) :=
  congrArg _ (funext fun i => (arm_facts _ (ht i)).2.1)

theorem armV_eq (t : Nat → Nat) (ht : ∀ i, t i < 65536) (i : Nat) (hi : i < 16) :
    armV t i = ccu (t i) - 2 * pru (t i) (t (i + 1)) := by
  have h1 := pru_le (t i) (t (i + 1))
  have h2 := ccu_le (t i)
  unfold armV
  rw [any_armS t ht, (arm_facts _ (ht i)).1, armPair_eq _ _ (ht _) (ht _)]
  split
  · omega
  · rename_i h
    simp only [List.any_eq_true, List.mem_range, not_exists, not_and, Bool.not_eq_true] at h
    rw [pru_not_sur _ _ (h i hi)]; omega

/-- 16 lanes added two by two into 8. -/
theorem sum_pairs (f : Nat → Nat) : ∀ n,
    sumTo (fun j => f (2 * j) + f (2 * j + 1)) n = sumTo f (2 * n) := by
  intro n
  induction n with
  | zero => rfl
  | succ n ih =>
    rw [show 2 * (n + 1) = 2 * n + 1 + 1 by omega]
    simp only [sumTo, ih]; omega

/-- `b ≤ 8192` blocks add at most 4 each to a 16-bit lane, so none wraps. -/
theorem armAcc_inv (xs : List Nat) (hu : U16 xs) (pos : Nat) : ∀ b, b ≤ 8192 →
    (∀ j, j < 8 → armAcc xs pos b j ≤ 4 * b) ∧
    sumTo (net xs) pos + sumTo (armAcc xs pos b) 8 = sumTo (net xs) (pos + b * 16) ∧
    (S xs pos || armAny xs pos b) = S xs (pos + b * 16) := by
  intro b
  induction b with
  | zero => intro _; simp [armAcc, armAny, sumTo]
  | succ b ih =>
    intro hb
    obtain ⟨i1, i2, i3⟩ := ih (by omega)
    have ht : ∀ i, g xs (pos + b * 16 + i) < 65536 := fun i => g_lt xs hu _
    have hv : ∀ i, i < 16 → armV (fun i => g xs (pos + b * 16 + i)) i = net xs (pos + b * 16 + i) :=
      fun i hi => armV_eq _ ht i hi
    have hle : ∀ j, net xs j ≤ 2 := fun j => by have := ccu_le (g xs j); unfold net; omega
    have hstep : ∀ j, j < 8 → armAcc xs pos (b + 1) j = armAcc xs pos b j +
        (net xs (pos + b * 16 + 2 * j) + net xs (pos + b * 16 + (2 * j + 1))) := by
      intro j hj
      have := i1 j hj
      have := hle (pos + b * 16 + 2 * j); have := hle (pos + b * 16 + (2 * j + 1))
      simp only [armAcc]
      rw [hv _ (by omega), hv _ (by omega)]; omega
    refine ⟨fun j hj => ?_, ?_, ?_⟩
    · have := i1 j hj
      have := hle (pos + b * 16 + 2 * j); have := hle (pos + b * 16 + (2 * j + 1))
      rw [hstep j hj]; omega
    · rw [sumTo_congr _ _ 8 hstep, sumTo_plus, sum_pairs (fun i => net xs (pos + b * 16 + i)) 8,
        show 2 * 8 = 16 from rfl,
        show pos + (b + 1) * 16 = pos + b * 16 + 16 by omega, sumTo_add (net xs) (pos + b * 16) 16]
      omega
    · rw [show pos + (b + 1) * 16 = pos + b * 16 + 16 by omega, S_add, ← i3]
      simp only [armAny]
      rw [any_armS _ ht, Bool.or_assoc]

theorem armLoop_inv (xs : List Nat) (hu : U16 xs) : ∀ f pos count any,
    1 ≤ xs.length - pos → xs.length - pos ≤ f + 16 →
    count = xs.length + sumTo (net xs) pos → any = S xs pos →
    let r := armLoop xs f pos count any
    1 ≤ xs.length - r.1 ∧ xs.length - r.1 ≤ 16 ∧
      r.2.1 = xs.length + sumTo (net xs) r.1 ∧ r.2.2 = S xs r.1 := by
  intro f
  induction f with
  | zero => intro pos count any h1 h2 h3 h4; exact ⟨h1, by simp only [armLoop]; omega, h3, h4⟩
  | succ f ih =>
    intro pos count any h1 h2 h3 h4
    unfold armLoop
    split
    · dsimp only
      obtain ⟨-, a2, a3⟩ := armAcc_inv xs hu pos (min ((xs.length - pos - 1) / 16) 8192) (by omega)
      exact ih _ _ _ (by omega) (by omega) (by omega) (by rw [h4]; exact a3)
    · exact ⟨h1, by dsimp only; omega, h3, h4⟩

theorem armFinish_eq (t : Nat → Nat) (ht : ∀ i, t i < 65536) (count : Nat) (any : Bool) :
    armFinish t count any = (any || (List.range 16).any (fun i => isSur (t i)),
      count + (sumTo (fun i => ccu (t i)) 16 - 2 * sumTo (fun i => pru (t i) (t (i + 1))) 16)) ∧
    2 * sumTo (fun i => pru (t i) (t (i + 1))) 16 ≤ sumTo (fun i => ccu (t i)) 16 := by
  have key : ∀ n, n ≤ 16 → sumTo (armV t) n + 2 * sumTo (fun i => pru (t i) (t (i + 1))) n =
      sumTo (fun i => ccu (t i)) n := by
    intro n
    induction n with
    | zero => intro _; rfl
    | succ n ih =>
      intro hn
      have h1 := ih (by omega)
      have h2 := pru_le (t n) (t (n + 1))
      simp only [sumTo, armV_eq t ht n (by omega)]; omega
  have := key 16 (Nat.le_refl _)
  refine ⟨?_, by omega⟩
  unfold armFinish
  rw [any_armS t ht]
  refine Prod.ext rfl ?_
  dsimp only; omega

theorem armEnds_eq (xs : List Nat) (h16 : xs.length < 16) (h8 : 8 ≤ xs.length) (i : Nat) :
    armEnds xs i = g xs i := by
  unfold armEnds endLanes
  dsimp only
  by_cases h : i < 8
  · simp [h]; omega
  · by_cases h' : i < xs.length
    · rw [ite_eq_right h, ite_eq_left (by omega), ite_eq_right (by omega),
        show xs.length - 8 + (i + (16 - xs.length) - 8) = i by omega]
    · rw [ite_eq_right h, ite_eq_right (by omega), g_past xs i (by omega)]

/-- **The arm64 length with replacement** returns the scalar `result` on every
input. -/
theorem arm_eq (xs : List Nat) (hu : U16 xs) : arm xs = (xs.any isSur, countRepl xs) := by
  have hid := identity xs
  unfold arm
  split
  · rename_i h
    obtain ⟨t1, t2, t3⟩ := short_totals 16 xs (by omega)
    rw [show armEnds xs = g xs from funext (armEnds_eq xs h.2 h.1)]
    obtain ⟨f1, f2⟩ := armFinish_eq (g xs) (g_lt xs hu) xs.length false
    rw [f1, t1, t2, ← S_length, ← t3]
    rw [t1, t2] at f2
    refine Prod.ext (by simp [S]) ?_
    dsimp only; omega
  split
  · rfl
  · rename_i hlen
    have hl := armLoop_inv xs hu xs.length 0 xs.length false (by omega) (by omega) (by simp [sumTo])
      (by simp [S])
    dsimp only at hl ⊢
    generalize armLoop xs xs.length 0 xs.length false = r at hl ⊢
    obtain ⟨l1, l2, l3, l4⟩ := hl
    obtain ⟨t1, t2, t3⟩ := last_totals 16 xs r.1 (by omega) (by omega) l2
    have hn := net_sum xs r.1
    obtain ⟨f1, f2⟩ := armFinish_eq _ (last_lt 16 xs hu (xs.length - r.1)) r.2.1 r.2.2
    rw [f1, l4, t3, S_length]
    refine Prod.ext rfl ?_
    simp only; omega

/-! ## The loads -/

/-- Every load of both functions is inside the input: the blocks at `pos` and
their `input_next` at `pos + 1` (generic, src/generic/utf16/utf8_length_from_utf16_bytemask.h:193-194, :213-214) and `in[pos + N]` (arm64)
when `pos + N < size`; the last register at `size - N`; the two halves of a
short input (`in` and `in + size - 8`, 8 units each). -/
theorem loads_in (size N pos i : Nat) (hi : i < N) :
    (pos + N < size → pos + i < size ∧ pos + 1 + i < size ∧ pos + N < size) ∧
    (N ≤ size → size - N + i < size) ∧
    (8 ≤ size → i < 8 → i < size ∧ size - 8 + i < size) := by omega

/-- 40 units with a pair across two blocks of 8 and of 16, one that starts at
the last unit of the loop, and unpaired surrogates; 11 units with a pair
across the two halves. -/
example :
    let xs := List.replicate 15 0x41 ++ [0xD83D, 0xDE00] ++ List.replicate 14 0xE9 ++
      [0xD83D, 0xDE00, 0xDC00] ++ List.replicate 5 0x20AC ++ [0xD800]
    let ys := List.replicate 7 0x41 ++ [0xD83D, 0xDE00, 0xDC00, 0xE9]
    bytemask 8 xs = (true, countRepl xs) ∧ bytemask 16 xs = (true, countRepl xs) ∧
      arm xs = (true, countRepl xs) ∧ bytemask 16 ys = (true, 16) ∧ arm ys = (true, 16) := by
  decide +kernel

end SafetyMargins.ReplLength16
