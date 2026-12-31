import SafetyMargins.Lengths
/-
Parts that the length functions of several kernels share: the last bytes of an
input (`load_tail`, `swar_tail`, src/generic/utf8/load_tail.h), the split at a
64-byte boundary (`aligned_split::sum`, src/generic/aligned_split.h), and
loops that sum into narrow lanes for a bounded number of vectors, then into a
wide counter (`chunks`, `iter`).

* `splitSum_eq`: a function that returns the per-unit sum on every input still
  does when the input is cut anywhere, so the position of the cut, which
  depends on the address, does not matter.
* `load_tail_sum`: the last register, in which the bytes that were already
  counted are replaced by `0x80`, counts the bytes left, once each.
* `swarTail_eq`: `swar_tail` returns the per-byte sum on 1 byte or more, in
  both byte orders.
* `chunks_eq`, `iter_eq`: no lane wraps, and the total is the sum.
-/
namespace SafetyMargins.LengthsTail
open SafetyMargins SafetyMargins.ReplacementMore SafetyMargins.RvvExact SafetyMargins.Lengths
set_option autoImplicit false

/-! ## `aligned_split::sum` -/

/-- `aligned_split::sum` (src/generic/aligned_split.h:50-63) with `h = head(p, len)`
(:7-17), any number of units here: `F(p, len)` when `h == 0`, else
`F(p, h) + F(p + h, len - h)`. -/
def splitSum (F : List Nat → Nat) (h : Nat) (xs : List Nat) : Nat :=
  if h ≠ 0 then F (xs.take h) + F (xs.drop h) else F xs

theorem splitSum_eq (F : List Nat → Nat) (w : Nat → Nat) (n : Nat)
    (hF : ∀ ys : List Nat, (∀ u ∈ ys, u < n) → F ys = L (ys.map w)) (h : Nat) (xs : List Nat)
    (hx : ∀ u ∈ xs, u < n) : splitSum F h xs = L (xs.map w) := by
  unfold splitSum
  split
  · rw [hF _ (fun u hu => hx u (List.mem_of_mem_take hu)),
      hF _ (fun u hu => hx u (List.mem_of_mem_drop hu)), ← L_append, ← List.map_append,
      List.take_append_drop]
  · exact hF xs hx

/-- An entry point that calls `aligned_split::sum`: `h` gives the cut for each
input, which depends on its address. -/
def cut (h : List Nat → Nat) (F : List Nat → Nat) (xs : List Nat) : Nat := splitSum F (h xs) xs

theorem cut_eq (h : List Nat → Nat) (F : List Nat → Nat) (w : Nat → Nat) (n : Nat)
    (hF : ∀ ys : List Nat, (∀ u ∈ ys, u < n) → F ys = L (ys.map w)) (xs : List Nat)
    (hx : ∀ u ∈ xs, u < n) : cut h F xs = L (xs.map w) := splitSum_eq F w n hF _ xs hx

/-! ## Loops in chunks -/

/-- `while (blocks left) { it = min(blocks, cap); count += (chunk of it blocks) }`:
`blk b0 it` is what the chunk of `it` blocks from block `b0` adds. `fuel`
bounds the number of chunks. -/
def chunks (cap : Nat) (blk : Nat → Nat → Nat) : Nat → Nat → Nat → Nat → Nat
  | 0, _, _, c => c
  | f + 1, blocks, b0, c =>
    if blocks = 0 then c else
    let it := min blocks cap
    chunks cap blk f (blocks - it) (b0 + it) (c + blk b0 it)

theorem chunks_eq (cap : Nat) (hcap : 0 < cap) (blk : Nat → Nat → Nat) (F : Nat → Nat)
    (h : ∀ b0 it, it ≤ cap → blk b0 it = sumTo (fun t => F (b0 + t)) it) : ∀ f blocks b0 c, blocks ≤ f →
    chunks cap blk f blocks b0 c = c + sumTo (fun t => F (b0 + t)) blocks := by
  intro f
  induction f with
  | zero => intro blocks b0 c hb; simp [chunks, show blocks = 0 by omega, sumTo]
  | succ f ih =>
    intro blocks b0 c hb
    simp only [chunks]
    split
    · subst blocks; simp [sumTo]
    · have e := sumTo_add (fun t => F (b0 + t)) (min blocks cap) (blocks - min blocks cap)
      rw [show min blocks cap + (blocks - min blocks cap) = blocks by omega] at e
      rw [ih _ _ _ (by omega), h _ _ (by omega), e]
      simp only [Nat.add_assoc]

/-- `t` steps on a lane that starts at `x`. -/
def iter (s : Nat → Nat → Nat) (x : Nat) : Nat → Nat
  | 0 => x
  | t + 1 => s (iter s x t) t

theorem iter_mod (W : Nat) (s : Nat → Nat → Nat) (f : Nat → Nat) (hs : ∀ x t, s x t = (x + f t) % W)
    (x : Nat) (hx : x < W) : ∀ t, iter s x t = (x + sumTo f t) % W := by
  intro t
  induction t with
  | zero => simp [iter, sumTo, Nat.mod_eq_of_lt hx]
  | succ t ih => rw [iter, hs, ih, sumTo_succ, Nat.mod_add_mod, Nat.add_assoc]

/-- A lane that starts at zero and does not reach `W` holds the sum. -/
theorem iter_eq (W c : Nat) (s : Nat → Nat → Nat) (f : Nat → Nat) (hs : ∀ x t, s x t = (x + f t) % W)
    (hf : ∀ t, f t ≤ c) (t : Nat) (ht : c * t < W) : iter s 0 t = sumTo f t := by
  rw [iter_mod W s f hs 0 (by omega), Nat.zero_add]
  have := sumTo_le f c t (fun i _ => hf i)
  exact Nat.mod_eq_of_lt (by rw [Nat.mul_comm] at ht; omega)

/-- `it` iterations over blocks of `K` vectors of `N` lanes, one accumulator per
vector: the lanes add up to the units of the blocks. -/
theorem lanes_sum (f : Nat → Nat) (K N it : Nat) :
    sumTo (fun i => sumTo (fun k => sumTo (fun t => f (t * (K * N) + k * N + i)) it) K) N =
      sumTo f (it * (K * N)) := by
  rw [sumTo_congr _ (fun i => sumTo (fun t => sumTo (fun k => f (t * (K * N) + k * N + i)) K) it) N
      (fun i _ => sumTo_comm (fun k t => f (t * (K * N) + k * N + i)) K it),
    sumTo_comm (fun i t => sumTo (fun k => f (t * (K * N) + k * N + i)) K) N it,
    sumTo_congr _ _ it (fun t _ => sum_unrolled f K N (t * (K * N))), sum_blocks]

/-- Four accumulators for `it / 4` iterations of four vectors, then the vectors
left into the first one. -/
theorem sum_four (f : Nat → Nat) (it : Nat) :
    sumTo (fun k => sumTo (fun t => f (4 * t + k)) (it / 4)) 4 +
      sumTo (fun t => f (4 * (it / 4) + t)) (it - 4 * (it / 4)) = sumTo f it := by
  have e := sumTo_add f (4 * (it / 4)) (it - 4 * (it / 4))
  rw [show 4 * (it / 4) + (it - 4 * (it / 4)) = it by omega] at e
  rw [e, sumTo_comm (fun k t => f (4 * t + k)) 4 (it / 4)]
  have := sum_blocks f 4 (it / 4)
  simp only [Nat.mul_comm _ 4] at this
  rw [this]

/-! ## `load_tail` -/

/-- Lane `l` of `load_tail(in, size, i)` (src/generic/utf8/load_tail.h:9-26): byte
`l` of the last `N`, and the entry `32 - N + (size - i) + l` of `keep`, whose
first 32 entries are 0 and whose last 32 are `0xff`;
`(v & k) | ((k ^ 0xff) & 0x80)`. -/
def tailByte (N : Nat) (xs : List Nat) (i l : Nat) : Nat :=
  let k := if 32 ≤ 32 - N + (xs.length - i) + l then 0xff else 0
  (g xs (xs.length - N + l) &&& k) ||| ((k ^^^ 0xff) &&& 0x80)

theorem tailByte_eq (N : Nat) (hN : N ≤ 32) (xs : List Nat) (hb : Bytes xs) (i : Nat)
    (l : Nat) (hr : xs.length - i ≤ N) :
    tailByte N xs i l = if N - (xs.length - i) ≤ l then g xs (xs.length - N + l) else 0x80 := by
  unfold tailByte
  simp only
  by_cases h : N - (xs.length - i) ≤ l
  · rw [iteT (by omega), iteT h, show ((0xff ^^^ 0xff) &&& 0x80 : Nat) = 0 by decide, Nat.or_zero]
    exact Nat.and_two_pow_sub_one_of_lt_two_pow (n := 8) (g_byte hb _)
  · rw [iteF (by omega), iteF h, Nat.and_zero]; decide

/-- **The last register counts the bytes left, once each**, for a count that is
zero on `0x80`. -/
theorem load_tail_sum (T : Nat → Nat) (hT : T 0x80 = 0) (N : Nat) (hN : N ≤ 32) (xs : List Nat)
    (hb : Bytes xs) (i : Nat) (hv : N ≤ xs.length) (hi : i ≤ xs.length) (hr : xs.length - i ≤ N) :
    sumTo (fun l => T (tailByte N xs i l)) N = scal T (xs.drop i) := by
  have e := sumTo_add (fun l => T (tailByte N xs i l)) (N - (xs.length - i)) (xs.length - i)
  rw [show N - (xs.length - i) + (xs.length - i) = N by omega] at e
  have s := sum_all T (xs.drop i)
  rw [List.length_drop] at s
  unfold scal
  rw [e, ← s, sumTo_eq_zero _ (N - (xs.length - i)) (fun l hl => by
    rw [tailByte_eq N hN xs hb i l hr, iteF (by omega), hT]), Nat.zero_add]
  exact sumTo_congr _ _ _ (fun j _ => by
    rw [tailByte_eq N hN xs hb i _ hr, iteT (by omega), g_drop,
      show xs.length - N + (N - (xs.length - i) + j) = i + j by omega])

/-! ## Words of 8 bytes -/

/-- The 64-bit word that `memcpy` reads from 8 bytes (little-endian: byte `k`
at bits `8 k .. 8 k + 7`; on a big-endian target the same bytes in the other
order). -/
def wordLo : List Nat → Nat
  | [] => 0
  | c :: cs => c + 256 * wordLo cs

theorem testBit_wordL (cs : List Nat) (h : ∀ c ∈ cs, c < 256) (j : Nat) :
    (wordLo cs).testBit j = (cs.getD (j / 8) 0).testBit (j % 8) := by
  induction cs generalizing j with
  | nil => simp [wordLo]
  | cons c cs ih =>
    have hc : c < 2 ^ 8 := h c (by simp)
    rw [wordLo, show c + 256 * wordLo cs = 2 ^ 8 * wordLo cs + c by omega,
      Nat.testBit_two_pow_mul_add _ hc]
    split
    · rename_i hj
      rw [show j / 8 = 0 by omega, show j % 8 = j by omega]; rfl
    · rename_i hj
      rw [ih (fun c hc => h c (by simp [hc])) (j - 8)]
      rw [show j / 8 = (j - 8) / 8 + 1 by omega, show (j - 8) % 8 = j % 8 by omega]
      rfl

/-- `memcpy` into an integer, in the byte order of the target. -/
def native (be : Bool) (cs : List Nat) : Nat := wordLo (if be then cs.reverse else cs)

/-- The byte that holds bits `8 m .. 8 m + 7`. -/
def idx (be : Bool) (m : Nat) : Nat := if be then 7 - m else m

theorem testBit_native (be : Bool) (cs : List Nat) (h : ∀ c ∈ cs, c < 256) (hl : cs.length = 8) (j : Nat)
    (hj : j < 64) : (native be cs).testBit j = (cs.getD (idx be (j / 8)) 0).testBit (j % 8) := by
  unfold native idx
  cases be
  · simp only [Bool.false_eq_true, ite_false]; exact testBit_wordL cs h j
  · simp only [ite_true]
    rw [testBit_wordL _ (fun c hc => h c (by simpa using hc)) j]
    congr 1
    rw [List.getD_eq_getElem?_getD, List.getD_eq_getElem?_getD, List.getElem?_reverse (by omega), hl]

theorem native_lt (be : Bool) (cs : List Nat) (h : ∀ c ∈ cs, c < 256) (hl : cs.length = 8) :
    native be cs < 2 ^ 64 := by
  apply Nat.lt_pow_two_of_testBit
  intro j hj
  unfold native
  rw [testBit_wordL _ (fun c hc => h c (by cases be <;> simpa using hc)) j, List.getD_eq_getElem?_getD,
    List.getElem?_eq_none (by cases be <;> simp <;> omega)]
  simp

theorem word_ext {a b : Nat} (ha : a < 2 ^ 64) (hb : b < 2 ^ 64)
    (h : ∀ j, j < 64 → a.testBit j = b.testBit j) : a = b := by
  apply Nat.eq_of_testBit_eq
  intro j
  by_cases hj : j < 64
  · exact h j hj
  · have p : (2 : Nat) ^ 64 ≤ 2 ^ j := Nat.pow_le_pow_right (by decide) (by omega)
    rw [Nat.testBit_lt_two_pow (Nat.lt_of_lt_of_le ha p), Nat.testBit_lt_two_pow (Nat.lt_of_lt_of_le hb p)]

def topBitOK : Bool := (List.range 8).all fun r => (0x80 : Nat).testBit r == (r == 7)
theorem topBit_ok : topBitOK = true := by decide +kernel
theorem testBit_80 (r : Nat) (h : r < 8) : (0x80 : Nat).testBit r = (r == 7) := by
  have := List.all_eq_true.mp topBit_ok r (List.mem_range.mpr h); simpa using this

/-- `0x8080808080808080`. -/
theorem testBit_high (j : Nat) (hj : j < 64) : (0x8080808080808080 : Nat).testBit j = (j % 8 == 7) := by
  rw [show (0x8080808080808080 : Nat) = wordLo (List.replicate 8 0x80) by decide,
    testBit_wordL _ (fun c hc => by rw [List.eq_of_mem_replicate hc]; decide)]
  rw [List.getD_eq_getElem?_getD, List.getElem?_replicate, ite_eq_left (by omega)]
  exact testBit_80 _ (by omega)

/-- `skip_first` of `swar_tail` (src/generic/utf8/load_tail.h:38-47): `keep` is
`~0 << 8 bytes`, or `~0 >> 8 bytes` on a big-endian target;
`(w & keep) | (fill & ~keep)`. -/
def skipFirst (be : Bool) (w k : Nat) : Nat :=
  let keep := if k = 0 then 2 ^ 64 - 1
    else if be then (2 ^ 64 - 1) >>> (8 * k) else (2 ^ 64 - 1) <<< (8 * k) % 2 ^ 64
  (w &&& keep) ||| (0x8080808080808080 &&& (keep ^^^ (2 ^ 64 - 1)))

theorem bytes_skip {cs : List Nat} (h : ∀ c ∈ cs, c < 256) (k : Nat) :
    ∀ c ∈ List.replicate k 0x80 ++ cs.drop k, c < 256 := by
  intro c hc
  rcases List.mem_append.mp hc with hc | hc
  · rw [List.eq_of_mem_replicate hc]; decide
  · exact h c (List.mem_of_mem_drop hc)

/-- **It replaces the first `k` bytes by `0x80`, in both byte orders.** -/
theorem skipFirst_eq (be : Bool) (cs : List Nat) (h : ∀ c ∈ cs, c < 256) (hl : cs.length = 8) (k : Nat)
    (hk : k < 8) : skipFirst be (native be cs) k = native be (List.replicate k 0x80 ++ cs.drop k) := by
  have hl' : (List.replicate k 0x80 ++ cs.drop k).length = 8 := by simp; omega
  have hkeep : ∀ j, j < 64 → (if k = 0 then 2 ^ 64 - 1
      else if be then (2 ^ 64 - 1) >>> (8 * k) else (2 ^ 64 - 1) <<< (8 * k) % 2 ^ 64 : Nat).testBit j =
      decide (k ≤ idx be (j / 8)) := by
    intro j hj
    unfold idx
    split
    · rw [Nat.testBit_two_pow_sub_one]; simp [hj]; omega
    · split
      · rw [Nat.testBit_shiftRight, Nat.testBit_two_pow_sub_one]
        exact decide_eq_decide.mpr (by omega)
      · rw [Nat.testBit_mod_two_pow, Nat.testBit_shiftLeft, Nat.testBit_two_pow_sub_one]
        simp only [hj, decide_true, Bool.true_and]
        rw [← Bool.decide_and]
        exact decide_eq_decide.mpr (by omega)
  unfold skipFirst
  simp only
  refine word_ext ?_ (native_lt be _ (bytes_skip h k) hl') (fun j hj => ?_)
  · refine Nat.or_lt_two_pow (Nat.and_lt_two_pow _ ?_) (Nat.lt_of_le_of_lt Nat.and_le_left (by decide))
    split
    · decide
    · split
      · exact Nat.lt_of_le_of_lt (Nat.shiftRight_le _ _) (by decide)
      · exact Nat.mod_lt _ (by decide)
  · rw [Nat.testBit_or, Nat.testBit_and, Nat.testBit_and, Nat.testBit_xor, hkeep j hj,
      testBit_native be cs h hl j hj, testBit_native be _ (bytes_skip h k) hl' j hj, testBit_high j hj,
      Nat.testBit_two_pow_sub_one]
    have hm : idx be (j / 8) < 8 := by unfold idx; split <;> omega
    generalize idx be (j / 8) = m at hm ⊢
    by_cases hc : k ≤ m
    · have : (List.replicate k 0x80 ++ cs.drop k).getD m 0 = cs.getD m 0 := by
        rw [List.getD_eq_getElem?_getD, List.getD_eq_getElem?_getD,
          List.getElem?_append_right (by simpa using hc), List.getElem?_drop]
        simp only [List.length_replicate]; rw [show k + (m - k) = m by omega]
      rw [this]; simp [hc, hj]
    · have : (List.replicate k 0x80 ++ cs.drop k).getD m 0 = 0x80 := by
        rw [List.getD_eq_getElem?_getD, List.getElem?_append_left (by simp; omega),
          List.getElem?_replicate, ite_eq_left (by omega)]; rfl
      rw [this, testBit_80 _ (by omega)]; simp [hc, hj]

/-- `count_ones` of a 64-bit value. -/
def ones64 (m : Nat) : Nat := sumTo (fun i => ind (m.testBit i)) 64

/-- A word whose bits are the top bits of the bytes that `t` holds for. -/
theorem ones64_top (be : Bool) (t : Nat → Bool) (cs : List Nat) (hl : cs.length = 8) (m : Nat)
    (h : ∀ j, j < 64 → m.testBit j = ((j % 8 == 7) && t (cs.getD (idx be (j / 8)) 0))) :
    ones64 m = L (cs.map fun c => ind (t c)) := by
  unfold ones64
  have e := sum_blocks (fun i => ind (m.testBit i)) 8 8
  rw [show (64 : Nat) = 8 * 8 from rfl, ← e]
  have e2 : ∀ b, b < 8 → sumTo (fun i => ind (m.testBit (b * 8 + i))) 8 =
      ind (t (cs.getD (idx be b) 0)) := by
    intro b hb
    have z : ∀ i, i < 8 → ind (m.testBit (b * 8 + i)) =
        if i = 7 then ind (t (cs.getD (idx be b) 0)) else 0 := by
      intro i hi
      rw [h _ (by omega), show (b * 8 + i) % 8 = i by omega, show (b * 8 + i) / 8 = b by omega]
      by_cases h7 : i = 7
      · simp [h7]
      · simp [h7, ind]
    rw [sumTo_congr _ _ 8 z]; simp [sumTo]
  rw [sumTo_congr _ _ 8 e2]
  match cs, hl with
  | [c0, c1, c2, c3, c4, c5, c6, c7], _ =>
    cases be <;> simp [idx, sumTo] <;> omega

/-- `swar_count_code_points` (src/generic/utf8/load_tail.h:82-85):
`count_ones(high & ~(w & ~(w << 1)))`. -/
def swarCount (w : Nat) : Nat :=
  ones64 (0x8080808080808080 &&& ((w &&& ((w <<< 1 % 2 ^ 64) ^^^ (2 ^ 64 - 1))) ^^^ (2 ^ 64 - 1)))

/-- `swar_utf16_length` (src/generic/utf8/load_tail.h:87-91). -/
def swarU16 (w : Nat) : Nat :=
  swarCount w + ones64 (0x8080808080808080 &&& w &&& (w <<< 1 % 2 ^ 64) &&& (w <<< 2 % 2 ^ 64) &&&
    (w <<< 3 % 2 ^ 64))

def swarByteOK (c : Nat) : Bool :=
  (!(c.testBit 7 && !c.testBit 6)) == decide (i8 c > -65) &&
  (c.testBit 7 && c.testBit 6 && c.testBit 5 && c.testBit 4) == decide (c ≥ 240)
theorem swarBytes : (List.range 256).all swarByteOK = true := by decide +kernel

theorem swar_byte (c : Nat) (h : c < 256) :
    (!(c.testBit 7 && !c.testBit 6)) = decide (i8 c > -65) ∧
    (c.testBit 7 && c.testBit 6 && c.testBit 5 && c.testBit 4) = decide (c ≥ 240) := by
  have := List.all_eq_true.mp swarBytes c (List.mem_range.mpr h)
  simp only [swarByteOK, Bool.and_eq_true, beq_iff_eq] at this
  exact this

theorem getD_lt {cs : List Nat} (h : ∀ c ∈ cs, c < 256) (m : Nat) : cs.getD m 0 < 256 :=
  g_lt_of h (by decide) m

/-- The bit `s` below the top bit of a byte. -/
theorem testBit_shl (be : Bool) (cs : List Nat) (h : ∀ c ∈ cs, c < 256) (hl : cs.length = 8) (j s : Nat)
    (hj : j < 64) (h7 : j % 8 = 7) (hs : s < 8) :
    (native be cs <<< s % 2 ^ 64).testBit j = (cs.getD (idx be (j / 8)) 0).testBit (7 - s) := by
  rw [Nat.testBit_mod_two_pow, Nat.testBit_shiftLeft, testBit_native be cs h hl (j - s) (by omega),
    show (j - s) / 8 = j / 8 by omega, show (j - s) % 8 = 7 - s by omega]
  simp [hj]; omega

theorem swarCount_eq (be : Bool) (cs : List Nat) (h : ∀ c ∈ cs, c < 256) (hl : cs.length = 8) :
    swarCount (native be cs) = L (cs.map scCount8) := by
  unfold swarCount
  refine ones64_top be (fun c => decide (i8 c > -65)) cs hl _ (fun j hj => ?_)
  by_cases h7 : j % 8 = 7
  · rw [Nat.testBit_and, testBit_high j hj, Nat.testBit_xor, Nat.testBit_and, Nat.testBit_xor,
      testBit_shl be cs h hl j 1 hj h7 (by decide), testBit_native be cs h hl j hj,
      Nat.testBit_two_pow_sub_one, h7, ← (swar_byte _ (getD_lt h _)).1]
    simp [hj]
  · rw [Nat.testBit_and, testBit_high j hj, beq_eq_false_iff_ne.mpr h7, Bool.false_and, Bool.false_and]

theorem swarU16_eq (be : Bool) (cs : List Nat) (h : ∀ c ∈ cs, c < 256) (hl : cs.length = 8) :
    swarU16 (native be cs) = L (cs.map sc16of8) := by
  unfold swarU16
  rw [swarCount_eq be cs h hl, show sc16of8 = fun b => scCount8 b + ind (decide (b ≥ 240)) from rfl,
    L_map_add]
  congr 1
  refine ones64_top be (fun c => decide (c ≥ 240)) cs hl _ (fun j hj => ?_)
  by_cases h7 : j % 8 = 7
  · rw [Nat.testBit_and, Nat.testBit_and, Nat.testBit_and, Nat.testBit_and, testBit_high j hj,
      testBit_shl be cs h hl j 1 hj h7 (by decide), testBit_shl be cs h hl j 2 hj h7 (by decide),
      testBit_shl be cs h hl j 3 hj h7 (by decide), testBit_native be cs h hl j hj, h7,
      ← (swar_byte _ (getD_lt h _)).2]
    simp [Bool.and_assoc]
  · rw [Nat.testBit_and, Nat.testBit_and, Nat.testBit_and, Nat.testBit_and, testBit_high j hj,
      beq_eq_false_iff_ne.mpr h7]
    simp only [Bool.false_and]

/-! ## `swar_tail` -/

/-- The `n` bytes at `o`. -/
def bytesAt (xs : List Nat) (o n : Nat) : List Nat := (List.range n).map fun k => g xs (o + k)

/-- The word of an input of 4 to 7 bytes (src/generic/utf8/load_tail.h:55-68): `a`
and `t` are `load32` of the first and of the last 4 bytes, `ov = 8 - n` of
which are the same. -/
def word47 (be : Bool) (a t ov : Nat) : Nat :=
  if be then
    let keep := if ov = 4 then 0 else 0xffffffff >>> (8 * ov)
    a <<< 32 ||| ((t &&& keep) ||| (0x80808080 &&& (keep ^^^ 0xffffffff)))
  else a ||| (skipFirst false t ov &&& 0xffffffff) <<< 32

theorem or_shift (a b : Nat) (h : b < 2 ^ 32) : a <<< 32 ||| b = 2 ^ 32 * a + b := by
  rw [Nat.shiftLeft_eq, Nat.mul_comm, Nat.two_pow_add_eq_or_of_lt h]

theorem be_tail (k : Nat) (c t : Nat) : (t &&& (2 ^ k - 1)) ||| (2 ^ k * c) = 2 ^ k * c + t % 2 ^ k := by
  rw [Nat.and_two_pow_sub_one_eq_mod, Nat.or_comm,
    ← Nat.two_pow_add_eq_or_of_lt (Nat.mod_lt _ (Nat.two_pow_pos k))]

theorem word47_eq (be : Bool) (a0 a1 a2 a3 t0 t1 t2 t3 : Nat) (ha0 : a0 < 256) (ha1 : a1 < 256)
    (ha2 : a2 < 256) (ha3 : a3 < 256) (h0 : t0 < 256) (h1 : t1 < 256) (h2 : t2 < 256) (h3 : t3 < 256)
    (ov : Nat) (h : 1 ≤ ov ∧ ov ≤ 4) :
    word47 be (native be [a0, a1, a2, a3]) (native be [t0, t1, t2, t3]) ov =
      native be ([a0, a1, a2, a3] ++ (List.replicate ov 0x80 ++ [t0, t1, t2, t3].drop ov)) := by
  have hov : ov = 1 ∨ ov = 2 ∨ ov = 3 ∨ ov = 4 := by omega
  cases be
  · have e : native false [t0, t1, t2, t3] = native false [t0, t1, t2, t3, 0, 0, 0, 0] := by
      simp [native, wordLo]
    unfold word47
    simp only [Bool.false_eq_true, ite_false]
    rw [e, skipFirst_eq false _ (by simp; omega) rfl ov (by omega),
      show (0xffffffff : Nat) = 2 ^ 32 - 1 by decide, Nat.and_two_pow_sub_one_eq_mod, Nat.or_comm,
      or_shift _ _ (by simp [native, wordLo]; omega)]
    rcases hov with rfl | rfl | rfl | rfl <;> simp [native, wordLo, List.replicate] <;> omega
  · unfold word47
    simp only [ite_true]
    rcases hov with rfl | rfl | rfl | rfl
    · rw [iteF (by decide), show (0xffffffff >>> (8 * 1) : Nat) = 2 ^ 24 - 1 by decide,
        show (0x80808080 &&& ((2 ^ 24 - 1) ^^^ 0xffffffff) : Nat) = 2 ^ 24 * 0x80 by decide, be_tail,
        or_shift _ _ (by have := Nat.mod_lt (native true [t0, t1, t2, t3]) (show 0 < 2 ^ 24 by decide); omega)]
      simp [native, wordLo, List.replicate]; omega
    · rw [iteF (by decide), show (0xffffffff >>> (8 * 2) : Nat) = 2 ^ 16 - 1 by decide,
        show (0x80808080 &&& ((2 ^ 16 - 1) ^^^ 0xffffffff) : Nat) = 2 ^ 16 * 0x8080 by decide, be_tail,
        or_shift _ _ (by have := Nat.mod_lt (native true [t0, t1, t2, t3]) (show 0 < 2 ^ 16 by decide); omega)]
      simp [native, wordLo, List.replicate]; omega
    · rw [iteF (by decide), show (0xffffffff >>> (8 * 3) : Nat) = 2 ^ 8 - 1 by decide,
        show (0x80808080 &&& ((2 ^ 8 - 1) ^^^ 0xffffffff) : Nat) = 2 ^ 8 * 0x808080 by decide, be_tail,
        or_shift _ _ (by have := Nat.mod_lt (native true [t0, t1, t2, t3]) (show 0 < 2 ^ 8 by decide); omega)]
      simp [native, wordLo, List.replicate]; omega
    · rw [iteT rfl, Nat.and_zero, Nat.zero_or,
        show (0x80808080 &&& (0 ^^^ 0xffffffff) : Nat) = 0x80808080 by decide, or_shift _ _ (by decide)]
      simp [native, wordLo, List.replicate]; omega

/-- **`swar_tail`** (src/generic/utf8/load_tail.h:23-80) on `n ≥ 1` bytes. From 8
bytes on, the loop `for (; i + 8 < n; i += 8)` runs `(n - 1) / 8` times, then
the last 8 bytes without the `i + 8 - n` already counted (:49-54); from 4 bytes,
`word47`; else the bytes one by one in a word of `0x80` (:70-77). -/
def swarTail (be : Bool) (F : Nat → Nat) (xs : List Nat) : Nat :=
  let n := xs.length
  if 8 ≤ n then
    let B := (n - 1) / 8
    sumTo (fun b => F (native be (bytesAt xs (b * 8) 8))) B +
      F (skipFirst be (native be (bytesAt xs (n - 8) 8)) (B * 8 + 8 - n))
  else if 4 ≤ n then
    F (word47 be (native be (bytesAt xs 0 4)) (native be (bytesAt xs (n - 4) 4)) (8 - n))
  else F (native be [g xs 0, if 1 < n then g xs 1 else 0x80, if 2 < n then g xs 2 else 0x80,
    0x80, 0x80, 0x80, 0x80, 0x80])

theorem bytesAt_lt {xs : List Nat} (hb : Bytes xs) (o n : Nat) : ∀ c ∈ bytesAt xs o n, c < 256 := by
  intro c hc
  simp only [bytesAt, List.mem_map] at hc
  obtain ⟨k, -, rfl⟩ := hc; exact g_byte hb _

theorem L_bytes8 (T : Nat → Nat) (xs : List Nat) (o : Nat) :
    L ((bytesAt xs o 8).map T) = sumTo (fun k => T (g xs (o + k))) 8 := by
  simp [bytesAt, List.range_succ, sumTo]; omega

/-- **`swar_tail` returns the per-byte sum**, when `F` counts `T` in 8 bytes and
`0x80` counts for nothing. -/
theorem swarTail_eq (be : Bool) (F T : Nat → Nat) (hT : T 0x80 = 0)
    (hF : ∀ cs : List Nat, (∀ c ∈ cs, c < 256) → cs.length = 8 → F (native be cs) = L (cs.map T))
    (xs : List Nat) (hb : Bytes xs) (h1 : 1 ≤ xs.length) : swarTail be F xs = scal T xs := by
  have s := sum_all T xs
  have G := fun j => g_byte hb j
  unfold swarTail scal
  simp only
  rw [← s]
  split
  · rename_i h8
    generalize hB : (xs.length - 1) / 8 = B
    have b1 : B * 8 < xs.length := by omega
    have b2 : xs.length ≤ B * 8 + 8 := by omega
    rw [sumTo_congr _ _ B (fun b _ => by rw [hF _ (bytesAt_lt hb _ _) (by simp [bytesAt]), L_bytes8]),
      sum_blocks (fun j => T (g xs j)) 8 B, skipFirst_eq be _ (bytesAt_lt hb _ _) (by simp [bytesAt]) _ (by omega),
      hF _ (bytes_skip (bytesAt_lt hb _ _) _) (by simp [bytesAt]; omega)]
    have e := sumTo_add (fun j => T (g xs j)) (B * 8) (xs.length - B * 8)
    rw [show B * 8 + (xs.length - B * 8) = xs.length by omega] at e
    rw [e]
    congr 1
    generalize hk : B * 8 + 8 - xs.length = k
    rw [show xs.length - B * 8 = 8 - k by omega]
    have hj : ∀ j, xs.length - 8 + (k + j) = B * 8 + j := fun j => by omega
    rw [sumTo_congr (fun j => T (g xs (B * 8 + j))) (fun j => T (g xs (xs.length - 8 + (k + j)))) (8 - k)
      (fun j _ => by rw [hj])]
    rcases (by omega : k = 0 ∨ k = 1 ∨ k = 2 ∨ k = 3 ∨ k = 4 ∨ k = 5 ∨ k = 6 ∨ k = 7) with
      rfl | rfl | rfl | rfl | rfl | rfl | rfl | rfl <;>
    simp [bytesAt, List.range_succ, List.replicate, sumTo, hT] <;> omega
  split
  · rename_i h8 h4
    have hn : xs.length = 4 ∨ xs.length = 5 ∨ xs.length = 6 ∨ xs.length = 7 := by omega
    have b4 : ∀ o, bytesAt xs o 4 = [g xs o, g xs (o + 1), g xs (o + 2), g xs (o + 3)] := by
      intro o; simp [bytesAt, List.range_succ]
    rw [b4, b4, word47_eq be _ _ _ _ _ _ _ _ (G _) (G _) (G _) (G _) (G _) (G _) (G _) (G _) _ (by omega)]
    rw [hF]
    · rcases hn with h | h | h | h <;> rw [h] <;>
        simp [List.replicate, sumTo, hT] <;> omega
    · intro c hc
      rcases List.mem_append.mp hc with hc | hc
      · simp only [List.mem_cons, List.not_mem_nil, or_false] at hc
        rcases hc with rfl | rfl | rfl | rfl <;> exact G _
      · refine bytes_skip (fun c hc => ?_) _ c hc
        simp only [List.mem_cons, List.not_mem_nil, or_false] at hc
        rcases hc with rfl | rfl | rfl | rfl <;> exact G _
    · simp; omega
  · rename_i h8 h4
    have g0 := G 0; have g1 := G 1; have g2 := G 2
    rw [hF _ (by
      intro c hc
      simp only [List.mem_cons, List.not_mem_nil, or_false] at hc
      rcases hc with rfl | rfl | rfl | rfl | rfl | rfl | rfl | rfl <;>
        first | exact g0 | decide | (split <;> first | assumption | decide)) rfl]
    rcases (by omega : xs.length = 1 ∨ xs.length = 2 ∨ xs.length = 3) with h | h | h <;> rw [h] <;>
      simp [sumTo, hT] <;> omega

theorem swarTail_count (be : Bool) (xs : List Nat) (hb : Bytes xs) (h1 : 1 ≤ xs.length) :
    swarTail be swarCount xs = scal scCount8 xs :=
  swarTail_eq be _ _ (by decide) (fun cs h hl => swarCount_eq be cs h hl) xs hb h1
theorem swarTail_u16 (be : Bool) (xs : List Nat) (hb : Bytes xs) (h1 : 1 ≤ xs.length) :
    swarTail be swarU16 xs = scal sc16of8 xs :=
  swarTail_eq be _ _ (by decide) (fun cs h hl => swarU16_eq be cs h hl) xs hb h1

end SafetyMargins.LengthsTail
