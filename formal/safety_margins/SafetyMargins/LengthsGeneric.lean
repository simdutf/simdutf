import SafetyMargins.LengthsTail
/-
The length functions of src/generic/, shared by several kernels.

Each function is transcribed lane by lane: the loop runs over blocks of `N`
units (`g xs (b * N + i)` is lane `i` of block `b`), a lane predicate gives
each lane's contribution, narrow lane counters are flushed as in the C++,
and the scalar function finishes the rest. Each theorem states the result on
every input of the unit type.

| model | C++ | used by (`N`) | theorem |
|---|---|---|---|
| `genCount16` | `utf16::count_code_points`, src/generic/utf16.h:6-30 | westmere, haswell, arm64, ppc64 (32) | `genCount16_eq` |
| `genU8of16` | `utf16::utf8_length_from_utf16`, src/generic/utf16.h:32-56 | ppc64 (32) | `genU8of16_eq` |
| `genCount8` | `utf8::count_code_points`, src/generic/utf8.h:8-18 | see below (64) | `genCount8_eq` |
| `genU16of8` | `utf8::utf16_length_from_utf8`, src/generic/utf8.h:91-106 | ppc64 (64) | `genU16of8_eq` |
| `bmCount8` | `utf8::count_code_points_bytemask`, src/generic/utf8.h:20-89 | westmere (16), haswell (32) | `bmCount8_eq` |
| `bmU16of8` | src/generic/utf8/utf16_length_from_utf8_bytemask.h:8-62 | westmere, lsx (16), haswell, lasx (32) | `bmU16of8_eq` |
| `bmU8of16` | src/generic/utf16/utf8_length_from_utf16_bytemask.h:23-114 | westmere, lsx (8), haswell, lasx (16) | `bmU8of16_eq` |
| `bmCount16` | src/generic/utf16/count_code_points_bytemask.h:8-53 | lsx (8), lasx (16) | `bmCount16_eq` |
| `genU8of32` | `utf32::utf8_length_from_utf32`, src/generic/utf32.h:10-155 | westmere (4), haswell (8), icelake (16), arm64, ppc64 (4); lsx (4), lasx (8) with unsigned compares | `genU8of32_eq` |

`genCount8` is `utf32_length_from_utf8` on ppc64, lsx and lasx, and
`count_utf8`/`latin1_length_from_utf8` on ppc64 and lsx. `bmCount8` is the
three functions on westmere and haswell.

Lane counters: `bmCount8` adds at most 4 per 8-bit lane per iteration and
flushes every `255 / 4 = 63` iterations, so a lane holds at most `4 * 62 = 248`
after its loop, and the at most three vectors that follow give 251; `bmU16of8` at most 2,
every `255 / 2 = 127` (254); `bmU8of16` at most 2 into 16-bit lanes, every
`65535 / 2 = 32767` (65534 < 65536); `bmCount16` at most 1, every 65535;
`genU8of32` at most 12 into 32-bit lanes, every `(2^32 - 1) / 12`
iterations, then at most 3, every `(2^32 - 1) / 3`. `fLoop_inv` and
`outer_eq` show that no lane wraps. The C++ comment at
src/generic/utf16/utf8_length_from_utf16_bytemask.h:38-39 says the increment
is 0, 1 or 2; `lanes16` checks it.

The lane facts are checked on all 256 byte values and all 65536 16-bit
values (`decide +kernel`); the 32-bit ones are `Lengths.min_and_hi`.
-/
namespace SafetyMargins.LengthsGeneric
open SafetyMargins SafetyMargins.ReplacementMore SafetyMargins.RvvExact SafetyMargins.Lengths
  SafetyMargins.LengthsTail
set_option autoImplicit false

/-! ## Lane facts -/

/-- `not_in_range(0xDC00, 0xDFFF)` (src/generic/utf16.h:16). -/
def nirLo (u : Nat) : Bool := decide (u > 0xDFFF ∨ u < 0xDC00)
/-- `lteq(0x7F)`, `lteq(0x7FF)`, `not_in_range(0xD800, 0xDFFF)` (src/generic/utf16.h:43-45). -/
def asc (u : Nat) : Bool := decide (u ≤ 0x7F)
def two (u : Nat) : Bool := decide (u ≤ 0x7FF)
def notPair (u : Nat) : Bool := decide (u > 0xDFFF ∨ u < 0xD800)
/-- The contribution of a lane to `2 * fourbyte + 3 * threebyte + 2 * twobyte + ascii`
(src/generic/utf16.h:47-52). -/
def lane8 (u : Nat) : Nat :=
  2 * (1 - ind (notPair u)) + 3 * ind (notPair u && !two u) + 2 * ind (two u && !asc u) + ind (asc u)
/-- `min((input & 0xfc00) ^ 0xdc00, one)`
(src/generic/utf16/count_code_points_bytemask.h:30-35). -/
def t2 (u : Nat) : Nat := min ((u &&& 0xfc00) ^^^ 0xdc00) 1

def lane16OK (u : Nat) : Bool :=
  ind (nirLo u) == w32 u && lane8 u == w8 u && t2 u == w32 u &&
  (c0 u + c1 u + vsur u) % 65536 == w8 u - 1

/-- Checked on all 65536 values (`decide +kernel`, a finite exhaustive check). -/
theorem lanes16 : (List.range 65536).all lane16OK = true := by decide +kernel

theorem lane16 (u : Nat) (h : u < 65536) :
    ind (nirLo u) = w32 u ∧ lane8 u = w8 u ∧ t2 u = w32 u ∧ (c0 u + c1 u + vsur u) % 65536 = w8 u - 1 := by
  have := List.all_eq_true.mp lanes16 u (List.mem_range.mpr h)
  simp only [lane16OK, Bool.and_eq_true, beq_iff_eq] at this
  exact ⟨this.1.1.1, this.1.1.2, this.1.2, this.2⟩

/-- `gt(-65)` (src/generic/utf8.h:14). -/
def gtm65 (b : Nat) : Bool := decide (i8 b > -65)
/-- `lt(-65 + 1)` and `gteq_unsigned(240)` (src/generic/utf8.h:98, :102). -/
def ltm64 (b : Nat) : Bool := decide (i8 b < -64)
def ge240 (b : Nat) : Bool := decide (b ≥ 240)

def lane8OK (b : Nat) : Bool :=
  ind (gtm65 b) == w01 b && (1 - ind (ltm64 b)) + ind (ge240 b) == w16 b &&
  ind (gtm65 b) + ind (ge240 b) == w16 b

/-- Checked on all 256 values. -/
theorem lanes8 : (List.range 256).all lane8OK = true := by decide +kernel

theorem lane8b (b : Nat) (h : b < 256) :
    ind (gtm65 b) = w01 b ∧ (1 - ind (ltm64 b)) + ind (ge240 b) = w16 b ∧
    ind (gtm65 b) + ind (ge240 b) = w16 b := by
  have := List.all_eq_true.mp lanes8 b (List.mem_range.mpr h)
  simp only [lane8OK, Bool.and_eq_true, beq_iff_eq] at this
  exact ⟨this.1.1, this.1.2, this.2⟩

/-- A block loop whose block `b` counts `lane` of its `N` units, then a scalar
tail whose per-unit term is `tl`: if both equal the weight, the result is
`L (xs.map w)`. -/
theorem block_model (w lane tl : Nat → Nat) (n : Nat) (hn : 0 < n) (xs : List Nat) (hx : ∀ u ∈ xs, u < n)
    (hl : ∀ u, u < n → lane u = w u) (ht : ∀ u, u < n → tl u = w u)
    (N B : Nat) (hB : B * N ≤ xs.length) (blk : Nat → Nat)
    (hblk : ∀ b, b < B → blk b = sumTo (fun i => lane (g xs (b * N + i))) N) :
    sumTo blk B + scal tl (xs.drop (B * N)) = L (xs.map w) := by
  rw [scal_drop tl w xs n hx ht]
  apply assemble w xs N B hB
  intro b hb
  rw [hblk b hb]
  exact sumTo_congr _ _ N (fun i _ => hl _ (g_lt_of hx hn _))

theorem div_mul_le (a N : Nat) : a / N * N ≤ a := Nat.div_mul_le_self a N

/-! ## The overlapping vector on the last units

When units remain and the input has at least one vector, the kernels load the
last `N` units again, `r` of which are not counted yet. Either the bit mask of
the comparison is shifted right, or the units already counted are set to zero. -/

/-- A mask of `n` bits. -/
def maskOf (p : Nat → Bool) : Nat → Nat
  | 0 => 0
  | n + 1 => 2 ^ n * ind (p n) + maskOf p n

theorem maskOf_lt (p : Nat → Bool) : ∀ n, maskOf p n < 2 ^ n := by
  intro n
  induction n with
  | zero => simp [maskOf]
  | succ n ih =>
    have := Nat.mul_le_mul_left (2 ^ n) (ind_le (p n))
    simp only [maskOf, Nat.pow_succ]; omega

theorem testBit_maskOf (p : Nat → Bool) : ∀ n i, (maskOf p n).testBit i = (decide (i < n) && p i) := by
  intro n
  induction n with
  | zero => intro i; simp [maskOf]
  | succ n ih =>
    intro i
    simp only [maskOf]
    rw [Nat.testBit_two_pow_mul_add _ (maskOf_lt p n)]
    by_cases h : i < n
    · rw [ite_eq_left h, ih i]; simp [h, show i < n + 1 by omega]
    · rw [ite_eq_right h]
      by_cases e : i = n
      · subst e; cases p i <;> simp [ind]
      · have h3 : (ind (p n)).testBit (i - n) = false := by
          apply Nat.testBit_lt_two_pow
          have := ind_le (p n)
          have : 2 ^ 1 ≤ 2 ^ (i - n) := Nat.pow_le_pow_right (by decide) (by omega)
          omega
        simp [h3, show ¬ i < n + 1 by omega]

/-- The complement on `n` bits is the mask of the opposite test. -/
theorem maskOf_not (p : Nat → Bool) : ∀ n, 2 ^ n - 1 - maskOf p n = maskOf (fun i => !p i) n := by
  intro n
  induction n with
  | zero => simp [maskOf]
  | succ n ih =>
    have := maskOf_lt p n
    simp only [maskOf, Nat.pow_succ, ← ih]
    cases p n <;> simp [ind] <;> omega

/-- `count_ones` of a `W`-bit value. -/
def onesOf (W m : Nat) : Nat := sumTo (fun i => ind (m.testBit i)) W

/-- **The shifted mask counts the last `r` lanes, once each**: `K` bits per
lane, `N` lanes, shifted right by `K N - K r`. -/
theorem onesOf_last (p : Nat → Bool) (W K N r : Nat) (hK : 0 < K) (hW : N * K ≤ W) (hr : r ≤ N) :
    onesOf W (maskOf (fun i => p (i / K)) (N * K) >>> (N * K - r * K)) / K =
      sumTo (fun j => ind (p (N - r + j))) r := by
  have hrk : r * K ≤ N * K := Nat.mul_le_mul_right K hr
  have hsub : N * K - r * K = (N - r) * K := (Nat.sub_mul N r K).symm
  unfold onesOf
  have e := sumTo_add (fun i => ind ((maskOf (fun i => p (i / K)) (N * K) >>> (N * K - r * K)).testBit i))
    (r * K) (W - r * K)
  rw [show r * K + (W - r * K) = W by omega] at e
  rw [e, sumTo_eq_zero _ (W - r * K) (fun i _ => by
    rw [Nat.testBit_shiftRight, testBit_maskOf]
    simp [ind, show ¬ (N * K - r * K + (r * K + i) < N * K) by omega]), Nat.add_zero, ← sum_blocks _ K r]
  rw [sumTo_congr _ (fun j => K * ind (p (N - r + j))) r (fun j hj => by
    rw [sumTo_congr _ (fun _ => ind (p (N - r + j))) K (fun i hi => by
      have hjk : j * K + K ≤ r * K := by
        have := Nat.mul_le_mul_right K (show j + 1 ≤ r by omega); rw [Nat.succ_mul] at this; exact this
      rw [Nat.testBit_shiftRight, testBit_maskOf]
      have hd : (N * K - r * K + (j * K + i)) / K = N - r + j := by
        rw [hsub, ← Nat.add_assoc, ← Nat.add_mul, Nat.add_comm, Nat.add_mul_div_right _ _ hK,
          Nat.div_eq_of_lt hi, Nat.zero_add]
      simp [hd, show N * K - r * K + (j * K + i) < N * K by omega]), sumTo_const])]
  rw [sumTo_scale, Nat.mul_div_cancel_left _ hK]

/-- **The masked vector counts the last `r` lanes only.** The table has `H`
zeros then `H` all-ones entries and is read from `H - N + r`; a lane set to zero
adds nothing. -/
theorem masked_last (f x : Nat → Nat) (full H N r : Nat) (h0 : f 0 = 0) (hx : ∀ i, x i &&& full = x i)
    (hN : N ≤ H) (hr : r ≤ N) :
    sumTo (fun i => f (x i &&& (if H ≤ H - N + r + i then full else 0))) N =
      sumTo (fun j => f (x (N - r + j))) r := by
  have e := sumTo_add (fun i => f (x i &&& (if H ≤ H - N + r + i then full else 0))) (N - r) r
  rw [show N - r + r = N by omega] at e
  rw [e, sumTo_eq_zero _ (N - r) (fun i hi => by
    rw [ite_eq_right (by omega), Nat.and_zero, h0]), Nat.zero_add]
  exact sumTo_congr _ _ r (fun j _ => by rw [ite_eq_left (by omega), hx])

/-- `L` of the units from `i` on, as a sum of `w - 1` and their number. -/
theorem rest_sum (w : Nat → Nat) (hw : ∀ u, 1 ≤ w u) (xs : List Nat) (i : Nat) :
    (xs.length - i) + sumTo (fun j => w (g xs (i + j)) - 1) (xs.length - i) = L ((xs.drop i).map w) := by
  have e := sum_all w (xs.drop i)
  rw [List.length_drop] at e
  rw [← e, Nat.add_comm, sumTo_pred _ _ (fun j _ => hw _)]
  exact sumTo_congr _ _ _ (fun j _ => by rw [g_drop])

theorem rest_le (n N : Nat) (h : 0 < N) : n - n / N * N ≤ N := by
  have h1 := Nat.div_add_mod n N
  have h2 := Nat.mod_lt n h
  rw [Nat.mul_comm] at h1; omega

/-- Lane `j` of the last `r` lanes of the vector loaded at `len - N` is unit `i + j`. -/
theorem lane_at (n N i j : Nat) (h : N ≤ n) (hi : i ≤ n) (hr : n - i ≤ N) :
    n - N + (N - (n - i) + j) = i + j := by omega

/-! ## `utf16::count_code_points` (src/generic/utf16.h:6-30) -/

/-- The units left at `i` (src/generic/utf16.h:19-29): two bits per lane, the
mask shifted right by `64 - 2 * (size - pos)`. -/
def tailCount16 (xs : List Nat) (i : Nat) : Nat :=
  if i ≠ xs.length ∧ 32 ≤ xs.length then
    onesOf 64 (maskOf (fun b => nirLo (g xs (xs.length - 32 + b / 2))) (32 * 2) >>>
      (32 * 2 - (xs.length - i) * 2)) / 2
  else scal sc32of16 (xs.drop i)

theorem tailCount16_eq (xs : List Nat) (hu : U16 xs) (i : Nat) (hi : i ≤ xs.length)
    (hr : xs.length - i ≤ 32) : tailCount16 xs i = scal sc32of16 (xs.drop i) := by
  unfold tailCount16
  split
  · rename_i h
    rw [onesOf_last (fun l => nirLo (g xs (xs.length - 32 + l))) 64 2 32 _ (by decide) (by decide) hr,
      scal_drop sc32of16 w32 xs 65536 hu (fun u h => (u16_ok u h).2) i]
    have e := sum_all w32 (xs.drop i)
    rw [List.length_drop] at e
    rw [← e]
    exact sumTo_congr _ _ _ (fun j _ => by
      rw [lane_at _ _ _ _ h.2 hi hr, g_drop]; exact (lane16 _ (g_u16 hu _)).1)
  · rfl

/-- The loop `for (; pos < size / 32 * 32; pos += 32)` (src/generic/utf16.h:11) runs
`size / 32` times; each block adds `count_ones(not_pair) / 2` (:16-17), two
bits per lane; then `tailCount16`. -/
def genCount16 (xs : List Nat) : Nat :=
  sumTo (fun b => (2 * sumTo (fun i => ind (nirLo (g xs (b * 32 + i)))) 32) / 2) (xs.length / 32) +
    tailCount16 xs (xs.length / 32 * 32)

theorem genCount16_eq (xs : List Nat) (hu : U16 xs) : genCount16 xs = L (xs.map w32) := by
  unfold genCount16
  rw [tailCount16_eq xs hu _ (div_mul_le _ _) (rest_le _ 32 (by decide))]
  exact block_model w32 (fun u => ind (nirLo u)) sc32of16 65536 (by decide) xs hu (fun u h => (lane16 u h).1)
    (fun u h => (u16_ok u h).2) 32 _ (div_mul_le _ _) _ (fun b _ => half_two _)

/-! ## `utf16::utf8_length_from_utf16` (src/generic/utf16.h:32-56) -/

/-- One block (src/generic/utf16.h:43-52): the four counts from the three
bitmasks (two bits per lane), `fourbyte_count = 32 - count_ones(not_pair_mask) / 2`. -/
def genU8blk (f : Nat → Nat) : Nat :=
  let ascii := (2 * sumTo (fun i => ind (asc (f i))) 32) / 2
  let twob := (2 * sumTo (fun i => ind (two (f i) && !asc (f i))) 32) / 2
  let threeb := (2 * sumTo (fun i => ind (notPair (f i) && !two (f i))) 32) / 2
  let fourb := 32 - (2 * sumTo (fun i => ind (notPair (f i))) 32) / 2
  2 * fourb + 3 * threeb + 2 * twob + ascii

/-- The loop `for (; pos < size / 32 * 32; pos += 32)` (src/generic/utf16.h:38), then
the scalar `utf8_length_from_utf16` (:54-55). -/
def genU8of16 (xs : List Nat) : Nat :=
  sumTo (fun b => genU8blk (fun i => g xs (b * 32 + i))) (xs.length / 32) +
    scal sc8of16 (xs.drop (xs.length / 32 * 32))

theorem genU8blk_eq (f : Nat → Nat) : genU8blk f = sumTo (fun i => lane8 (f i)) 32 := by
  have key : ∀ m, sumTo (fun i => ind (notPair (f i))) m ≤ m ∧
      2 * (m - sumTo (fun i => ind (notPair (f i))) m) +
        3 * sumTo (fun i => ind (notPair (f i) && !two (f i))) m +
        2 * sumTo (fun i => ind (two (f i) && !asc (f i))) m + sumTo (fun i => ind (asc (f i))) m =
      sumTo (fun i => lane8 (f i)) m := by
    intro m
    induction m with
    | zero => simp [sumTo]
    | succ m ih =>
      simp only [sumTo_succ]
      have := ind_le (notPair (f m)); have := ind_le (notPair (f m) && !two (f m))
      have := ind_le (two (f m) && !asc (f m)); have := ind_le (asc (f m))
      have e : lane8 (f m) = 2 * (1 - ind (notPair (f m))) + 3 * ind (notPair (f m) && !two (f m)) +
        2 * ind (two (f m) && !asc (f m)) + ind (asc (f m)) := rfl
      omega
  unfold genU8blk
  simp only [half_two]
  exact (key 32).2

theorem genU8of16_eq (xs : List Nat) (hu : U16 xs) : genU8of16 xs = L (xs.map w8) :=
  block_model w8 lane8 sc8of16 65536 (by decide) xs hu (fun u h => (lane16 u h).2.1)
    (fun u h => (u16_ok u h).1) 32 _ (div_mul_le _ _) _ (fun b _ => genU8blk_eq _)

/-! ## `utf8::count_code_points` (src/generic/utf8.h:8-18) -/

/-- The loop `for (; pos + 64 <= size; pos += 64)` (src/generic/utf8.h:12) runs `size / 64`
times; each block adds `count_ones(input.gt(-65))` (:14-15); then the scalar
`count_code_points` (:17). -/
def genCount8 (xs : List Nat) : Nat :=
  sumTo (fun b => sumTo (fun i => ind (gtm65 (g xs (b * 64 + i)))) 64) (xs.length / 64) +
    scal scCount8 (xs.drop (xs.length / 64 * 64))

theorem genCount8_eq (xs : List Nat) (hb : Bytes xs) : genCount8 xs = L (xs.map w01) :=
  block_model w01 (fun b => ind (gtm65 b)) scCount8 256 (by decide) xs hb (fun u h => (lane8b u h).1)
    (fun u h => (byte_ok u h).1) 64 _ (div_mul_le _ _) _ (fun _ _ => rfl)

/-! ## `utf8::utf16_length_from_utf8` (src/generic/utf8.h:91-106) -/

/-- The loop `for (; pos + 64 <= size; pos += 64)` (src/generic/utf8.h:96): `count += 64 -
count_ones(lt(-65 + 1))` and `count += count_ones(gteq_unsigned(240))`
(:98-103); then the scalar `utf16_length_from_utf8` (:105). -/
def genU16of8 (xs : List Nat) : Nat :=
  sumTo (fun b => 64 - sumTo (fun i => ind (ltm64 (g xs (b * 64 + i)))) 64 +
      sumTo (fun i => ind (ge240 (g xs (b * 64 + i)))) 64) (xs.length / 64) +
    scal sc16of8 (xs.drop (xs.length / 64 * 64))

theorem genU16_blk (f : Nat → Nat) : ∀ m,
    m - sumTo (fun i => ind (ltm64 (f i))) m + sumTo (fun i => ind (ge240 (f i))) m =
      sumTo (fun i => (1 - ind (ltm64 (f i))) + ind (ge240 (f i))) m := by
  have hle : ∀ m, sumTo (fun i => ind (ltm64 (f i))) m ≤ m :=
    fun m => by have := sumTo_le (fun i => ind (ltm64 (f i))) 1 m (fun i _ => ind_le _); omega
  intro m
  induction m with
  | zero => simp [sumTo]
  | succ m ih =>
    simp only [sumTo_succ]
    have := hle m; have := ind_le (ltm64 (f m)); omega

theorem genU16of8_eq (xs : List Nat) (hb : Bytes xs) : genU16of8 xs = L (xs.map w16) :=
  block_model w16 (fun b => (1 - ind (ltm64 b)) + ind (ge240 b)) sc16of8 256 (by decide) xs hb
    (fun u h => (lane8b u h).2.1) (fun u h => (byte_ok u h).2.1) 64 _ (div_mul_le _ _) _
    (fun b _ => genU16_blk _ 64)

/-! ## `utf8::count_code_points_bytemask` (src/generic/utf8.h:20-89) -/

/-- The four `local -= vector_u8(mask_k)` of one iteration (src/generic/utf8.h:55-58)
on one 8-bit lane. -/
def lane4 (x : Nat) (p0 p1 p2 p3 : Bool) : Nat :=
  subW 256 (subW 256 (subW 256 (subW 256 x (maskW 256 p0)) (maskW 256 p1)) (maskW 256 p2))
    (maskW 256 p3)

/-- They add the number of comparisons that hold, modulo 256. -/
theorem lane4_eq (x : Nat) (p0 p1 p2 p3 : Bool) :
    lane4 x p0 p1 p2 p3 = (x + (ind p0 + ind p1 + ind p2 + ind p3)) % 256 := by
  unfold lane4
  simp only [subW_mask 256 _ _ (by decide), Nat.mod_add_mod]
  congr 1; omega

/-- The increment of lane `i` in iteration `b`: lane `i` of the four vectors
at `pos + k N` (:42-53), `pos = b * 4 N`. -/
def incCount8 (N : Nat) (xs : List Nat) (b i : Nat) : Nat :=
  sumTo (fun k => ind (gtm65 (g xs (b * (4 * N) + k * N + i)))) 4

/-- `tail -= vector_u8(input > int8_t(-65))` from zero (src/generic/utf8.h:83-84),
on a lane of `load_tail`. -/
def tailCount8 (b : Nat) : Nat := subW 256 0 (maskW 256 (gtm65 b))

theorem tailCount8_eq (b : Nat) : tailCount8 b = scCount8 b := by
  unfold tailCount8
  have := ind_le (gtm65 b)
  rw [subW_mask 256 _ _ (by decide), Nat.zero_add, Nat.mod_eq_of_lt (by omega)]; rfl

/-- **`utf8::count_code_points_bytemask`.** Below one vector, `swar_tail`
(src/generic/utf8.h:30-32; the kernels that use it are little-endian). The loop
`for (; pos + 4 * N <= size; pos += 4 * N)` (src/generic/utf8.h:41) runs
`size / (4 N)` times, with 8-bit lanes flushed into `counters` every
`max_iterations = 255 / 4` iterations (:28, :60-65); the loop
`for (; pos + N <= size; pos += N)` (src/generic/utf8.h:68) adds the at most
three vectors left into the same lanes, without a flush (:69-72); then
`if (iterations > 0) count += local.sum_bytes()`, `count += counters.sum()`
(:75-79), and `load_tail` on the bytes left (:81-86). -/
def bmCount8 (N : Nat) (xs : List Nat) : Nat :=
  if xs.length < N then (if xs.length = 0 then 0 else swarTail false swarCount xs) else
  let B := xs.length / (4 * N)
  let P := B * (4 * N)
  let s := fLoop N 256 (255 / 4) (incCount8 N xs) B
  let B2 := (xs.length - P) / N
  let loc := fun i => iter (fun x t => subW 256 x (maskW 256 (gtm65 (g xs (P + (t * N + i)))))) (s.loc i) B2
  (if s.it + B2 > 0 then sumTo loc N else 0) + s.tot +
    (if P + B2 * N ≠ xs.length then sumTo (fun l => tailCount8 (tailByte N xs (P + B2 * N) l)) N else 0)

theorem bmCount8_eq (N : Nat) (h0 : 0 < N) (hN : N ≤ 32) (xs : List Nat) (hb : Bytes xs) :
    bmCount8 N xs = L (xs.map w01) := by
  have hsc := (scalar_lengths xs).2.1 hb |>.1
  unfold bmCount8
  split
  · split
    · rename_i h; rw [List.eq_nil_of_length_eq_zero h]; rfl
    · rw [swarTail_count false xs hb (by omega), hsc]
  rename_i hlt
  simp only
  have hc : ∀ b i, i < N → incCount8 N xs b i ≤ 4 := fun b i _ =>
    Nat.le_trans (sumTo_le _ 1 4 (fun _ _ => ind_le _)) (by omega)
  generalize hB : xs.length / (4 * N) = B
  obtain ⟨i1, i2, i3⟩ := fLoop_inv N 256 (255 / 4) 4 (incCount8 N xs) (by decide) (by decide) hc B
  generalize fLoop N 256 (255 / 4) (incCount8 N xs) B = s at *
  have hP : B * (4 * N) ≤ xs.length := hB ▸ div_mul_le _ _
  have hr1 : xs.length - B * (4 * N) < 4 * N := by
    have h1 := Nat.div_add_mod xs.length (4 * N)
    have h2 := Nat.mod_lt xs.length (show 0 < 4 * N by omega)
    rw [hB, Nat.mul_comm] at h1; omega
  generalize hPd : B * (4 * N) = P at *
  generalize hB2 : (xs.length - P) / N = B2
  have hP2 : B2 * N ≤ xs.length - P := hB2 ▸ div_mul_le _ _
  have h3 : B2 ≤ 3 := by
    have : B2 < 4 := by rw [← hB2]; exact (Nat.div_lt_iff_lt_mul h0).mpr hr1
    omega
  have hr2 : xs.length - (P + B2 * N) ≤ N := by have := rest_le (xs.length - P) N h0; rw [hB2] at this; omega
  let f := fun j => ind (gtm65 (g xs j))
  have hloc : ∀ i, i < N → iter (fun x t => subW 256 x (maskW 256 (gtm65 (g xs (P + (t * N + i)))))) (s.loc i) B2 =
      s.loc i + sumTo (fun t => f (P + (t * N + i))) B2 := by
    intro i hi
    have hl := i2 i hi
    have := sumTo_le (fun t => f (P + (t * N + i))) 1 B2 (fun _ _ => ind_le _)
    rw [iter_mod 256 _ (fun t => f (P + (t * N + i))) (fun x t => subW_mask 256 _ _ (by decide)) _ (by omega) B2]
    exact Nat.mod_eq_of_lt (by omega)
  have hsum : (if s.it + B2 > 0 then sumTo (fun i => iter (fun x t =>
      subW 256 x (maskW 256 (gtm65 (g xs (P + (t * N + i)))))) (s.loc i) B2) N else 0) =
      sumTo s.loc N + sumTo (fun j => f (P + j)) (B2 * N) := by
    have e := sum_blocks (fun j => f (P + j)) N B2
    rw [← e, sumTo_comm (fun b i => f (P + (b * N + i))) B2 N, ← sumTo_plus]
    split
    · exact sumTo_congr _ _ N hloc
    · symm
      refine sumTo_eq_zero _ N (fun i hi => ?_)
      have := i2 i hi
      rw [show B2 = 0 by omega]; simp only [sumTo]; omega
  have hvec : sumTo (fun b => sumTo (incCount8 N xs b) N) B = sumTo f P := by
    rw [← hPd, ← sum_blocks f (4 * N) B]
    exact sumTo_congr _ _ B (fun b _ => sum_unrolled f 4 N (b * (4 * N)))
  have htail : (if P + B2 * N ≠ xs.length then
      sumTo (fun l => tailCount8 (tailByte N xs (P + B2 * N) l)) N else 0) =
      L ((xs.drop (P + B2 * N)).map w01) := by
    rw [← scal_drop scCount8 w01 xs 256 hb (fun u h => (byte_ok u h).1)]
    split
    · rw [load_tail_sum tailCount8 (by decide) N hN xs hb _ (by omega) (by omega) hr2]
      unfold scal; exact L_map_congr _ _ _ (fun u _ => tailCount8_eq u)
    · rename_i h
      rw [show P + B2 * N = xs.length by omega]; simp [scal]
  have e := sumTo_add f P (B2 * N)
  have ht := sum_tail w01 xs (P + B2 * N) (by omega)
  have hw : sumTo (fun j => w01 (g xs j)) (P + B2 * N) = sumTo f (P + B2 * N) :=
    sumTo_congr _ _ _ (fun j _ => ((lane8b _ (g_byte hb j)).1).symm)
  rw [hsum, htail]
  omega

/-! ## `utf16_length_from_utf8_bytemask`
(src/generic/utf8/utf16_length_from_utf8_bytemask.h:8-62) -/

/-- `local -= vector_u8(continuation)`, `local -= vector_u8(utf_4bytes)` (:34-38)
on one lane. -/
def lane2 (x : Nat) (p0 p1 : Bool) : Nat := subW 256 (subW 256 x (maskW 256 p0)) (maskW 256 p1)

theorem lane2_eq (x : Nat) (p0 p1 : Bool) : lane2 x p0 p1 = (x + (ind p0 + ind p1)) % 256 := by
  unfold lane2
  simp only [subW_mask 256 _ _ (by decide), Nat.mod_add_mod]
  congr 1; omega

def incU16of8 (N : Nat) (xs : List Nat) (b i : Nat) : Nat :=
  ind (gtm65 (g xs (b * N + i))) + ind (ge240 (g xs (b * N + i)))

/-- The two subtractions of the tail, from zero
(src/generic/utf8/utf16_length_from_utf8_bytemask.h:54-56). -/
def tailU16of8 (b : Nat) : Nat := lane2 0 (gtm65 b) (ge240 b)

theorem tailU16of8_eq (b : Nat) : tailU16of8 b = sc16of8 b := by
  unfold tailU16of8
  have := ind_le (gtm65 b); have := ind_le (ge240 b)
  rw [lane2_eq, Nat.zero_add, Nat.mod_eq_of_lt (by omega)]; rfl

/-- Below one vector, `swar_tail` (src/generic/utf8/utf16_length_from_utf8_bytemask.h:18-20;
the kernels that use it are little-endian). The loop `for (; pos + N <= size; pos += N)`
(src/generic/utf8/utf16_length_from_utf8_bytemask.h:30) runs `size / N` times; flush every
`max_iterations = 255 / 2` (:15, :40-45); then the sums (:48-52) and `load_tail` on the
bytes left. -/
def bmU16of8 (N : Nat) (xs : List Nat) : Nat :=
  if xs.length < N then (if xs.length = 0 then 0 else swarTail false swarU16 xs) else
  let B := xs.length / N
  let s := fLoop N 256 (255 / 2) (incU16of8 N xs) B
  (if s.it > 0 then sumTo s.loc N else 0) + s.tot +
    (if B * N ≠ xs.length then sumTo (fun l => tailU16of8 (tailByte N xs (B * N) l)) N else 0)

theorem bmU16of8_eq (N : Nat) (h0 : 0 < N) (hN : N ≤ 32) (xs : List Nat) (hb : Bytes xs) :
    bmU16of8 N xs = L (xs.map w16) := by
  unfold bmU16of8
  split
  · split
    · rename_i h; rw [List.eq_nil_of_length_eq_zero h]; rfl
    · rw [swarTail_u16 false xs hb (by omega)]; exact (scalar_lengths xs).2.1 hb |>.2.1
  rename_i hlt
  simp only
  have hc : ∀ b i, i < N → incU16of8 N xs b i ≤ 2 := fun b i _ => by
    unfold incU16of8; have := ind_le (gtm65 (g xs (b * N + i))); have := ind_le (ge240 (g xs (b * N + i)))
    omega
  have := fLoop_final N 256 (255 / 2) 2 (incU16of8 N xs) (by decide) (by decide) hc (xs.length / N)
  have htail : (if xs.length / N * N ≠ xs.length then
      sumTo (fun l => tailU16of8 (tailByte N xs (xs.length / N * N) l)) N else 0) =
      scal sc16of8 (xs.drop (xs.length / N * N)) := by
    split
    · rw [load_tail_sum tailU16of8 (by decide) N hN xs hb _ (by omega) (div_mul_le _ _) (rest_le _ N h0)]
      unfold scal; exact L_map_congr _ _ _ (fun u _ => tailU16of8_eq u)
    · rename_i h
      rw [show xs.length / N * N = xs.length by omega]; simp [scal]
  rw [htail, show ∀ a b c : Nat, a + b + c = (b + a) + c from fun a b c => by omega, this]
  exact block_model w16 (fun b => ind (gtm65 b) + ind (ge240 b)) sc16of8 256 (by decide) xs hb
    (fun u h => (lane8b u h).2.2) (fun u h => (byte_ok u h).2.1) N _ (div_mul_le _ _) _
    (fun _ _ => rfl)

/-! ## `utf8_length_from_utf16_bytemask`
(src/generic/utf16/utf8_length_from_utf16_bytemask.h:23-114) -/

/-- `v_count += c0; v_count += c1; v_count += vector_u16(is_surrogate)` (:82-84)
on one 16-bit lane: the increment is `(c0 + c1 + vsur) % 65536`. -/
theorem lane3_eq (x u : Nat) :
    addw (addw (addw x (c0 u)) (c1 u)) (vsur u) = (x + (c0 u + c1 u + vsur u) % 65536) % 65536 := by
  rw [addw3, Nat.add_mod_mod]

def incU8of16 (N : Nat) (xs : List Nat) (b i : Nat) : Nat :=
  (c0 (g xs (b * N + i)) + c1 (g xs (b * N + i)) + vsur (g xs (b * N + i))) % 65536

/-- The units left at `i` (src/generic/utf16/utf8_length_from_utf16_bytemask.h:98-113):
the last `N` units, those already counted set to zero, and the three terms of the
loop in 16-bit lanes. -/
def tailU8of16 (N : Nat) (xs : List Nat) (i : Nat) : Nat :=
  if i ≠ xs.length ∧ N ≤ xs.length then
    (xs.length - i) + sumTo (fun l =>
      let u := g xs (xs.length - N + l) &&& (if 32 ≤ 32 - N + (xs.length - i) + l then 0xffff else 0)
      (c0 u + c1 u + vsur u) % 65536) N
  else scal sc8of16 (xs.drop i)

theorem tailU8of16_eq (N : Nat) (hN : N ≤ 32) (xs : List Nat) (hu : U16 xs) (i : Nat)
    (hi : i ≤ xs.length) (hr : xs.length - i ≤ N) :
    tailU8of16 N xs i = scal sc8of16 (xs.drop i) := by
  unfold tailU8of16
  split
  · rename_i h
    have hx : ∀ l, g xs (xs.length - N + l) &&& 0xffff = g xs (xs.length - N + l) := fun l =>
      Nat.and_two_pow_sub_one_of_lt_two_pow (n := 16) (g_u16 hu _)
    simp only
    rw [masked_last (fun u => (c0 u + c1 u + vsur u) % 65536) (fun l => g xs (xs.length - N + l)) 0xffff 32 N
        (xs.length - i) (by decide) hx hN hr,
      scal_drop sc8of16 w8 xs 65536 hu (fun u h => (u16_ok u h).1) i,
      ← rest_sum w8 Replacement.w8_ge xs i]
    congr 1
    exact sumTo_congr _ _ _ (fun j _ => by
      rw [lane_at _ _ _ _ h.2 hi hr]; exact (lane16 _ (g_u16 hu _)).2.2.2)
  · rfl

/-- `count = size / N * N` (:36); the loop `for (; pos < size / N * N; pos += N)`
(src/generic/utf16/utf8_length_from_utf16_bytemask.h:43) with the count-down
flush (:40-41, :86-91); `if (iteration > 0) count += v_count.sum()` (:94-96);
then `tailU8of16`. -/
def bmU8of16 (N : Nat) (xs : List Nat) : Nat :=
  let B := xs.length / N
  let s := fLoopDown N 65536 (65535 / 2) (incU8of16 N xs) B
  B * N + s.tot + (if s.it > 0 then sumTo s.loc N else 0) + tailU8of16 N xs (B * N)

theorem bmU8of16_eq (N : Nat) (h0 : 0 < N) (hN : N ≤ 32) (xs : List Nat) (hu : U16 xs) : bmU8of16 N xs = L (xs.map w8) := by
  unfold bmU8of16
  simp only
  rw [tailU8of16_eq N hN xs hu _ (div_mul_le _ _) (rest_le _ N h0)]
  generalize hB : xs.length / N = B
  have hc : ∀ b i, i < N → incU8of16 N xs b i ≤ 2 := fun b i _ => by
    unfold incU8of16; rw [(lane16 _ (g_u16 hu _)).2.2.2]
    have : w8 (g xs (b * N + i)) ≤ 3 := by unfold w8 Arch.Icelake.w8; repeat' (first | omega | split)
    omega
  obtain ⟨e1, e2, e3, e4⟩ := fLoopDown_eq N 65536 (65535 / 2) (incU8of16 N xs) (by decide) B
  obtain ⟨-, -, i3⟩ := fLoop_inv N 65536 (65535 / 2) 2 (incU8of16 N xs) (by decide) (by decide) hc B
  rw [e1, e2, e3]
  simp only [show 65535 / 2 - (fLoop N 65536 (65535 / 2) (incU8of16 N xs) B).it > 0 by omega, ite_true]
  have hB' : B * N ≤ xs.length := hB ▸ div_mul_le _ _
  have hblk := block_model (fun u => w8 u - 1) (fun u => w8 u - 1) (fun u => w8 u - 1) 65536 (by decide) xs hu
    (fun _ _ => rfl) (fun _ _ => rfl) N B hB' (fun b => sumTo (incU8of16 N xs b) N)
    (fun b _ => sumTo_congr _ _ N (fun i _ => (lane16 _ (g_u16 hu _)).2.2.2))
  have hs := sum_tail (fun u => w8 u - 1) xs (B * N) hB'
  have hp := sumTo_pred (fun j => w8 (g xs j)) (B * N) (fun j _ => Replacement.w8_ge _)
  have ht := sum_tail w8 xs (B * N) hB'
  rw [scal_drop sc8of16 w8 xs 65536 hu (fun u h => (u16_ok u h).1)]
  rw [scal_drop _ _ xs 65536 hu (fun _ _ => rfl)] at hblk
  omega

/-! ## `utf16::count_code_points`, bytemask form
(src/generic/utf16/count_code_points_bytemask.h:8-53) -/

def incCount16 (N : Nat) (xs : List Nat) (b i : Nat) : Nat := t2 (g xs (b * N + i))

/-- The loop `for (; pos < size / N * N; pos += N)`
(src/generic/utf16/count_code_points_bytemask.h:24): `counters += t2` on 16-bit
lanes (:37), `count += counters.sum()` every `max_iterations = 65535`
iterations (:39-44) and once more if `iteration > 0` (:47-49); the scalar
`count_code_points` (:51-52). -/
def bmCount16 (N : Nat) (xs : List Nat) : Nat :=
  let B := xs.length / N
  let s := fLoop N 65536 65535 (incCount16 N xs) B
  s.tot + (if s.it > 0 then sumTo s.loc N else 0) + scal sc32of16 (xs.drop (B * N))

theorem bmCount16_eq (N : Nat) (xs : List Nat) (hu : U16 xs) : bmCount16 N xs = L (xs.map w32) := by
  unfold bmCount16
  simp only
  have hc : ∀ b i, i < N → incCount16 N xs b i ≤ 1 := fun b i _ => by
    unfold incCount16 t2; omega
  rw [fLoop_final N 65536 65535 1 (incCount16 N xs) (by decide) (by decide) hc (xs.length / N)]
  exact block_model w32 t2 sc32of16 65536 (by decide) xs hu (fun u h => (lane16 u h).2.2.1)
    (fun u h => (u16_ok u h).2) N _ (div_mul_le _ _) _ (fun _ _ => rfl)

/-! ## `utf32::utf8_length_from_utf32` (src/generic/utf32.h:10-155) -/

/-- One `acc += min(one, in & m)` (src/generic/utf32.h:69-82, :111-113, without
unsigned compares) or `acc -= as_vector_u32(in > c)` (:54-67, :107-109, with
them; `SIMDUTF_SIMD_HAS_UNSIGNED_CMP`, src/simdutf/lsx/begin.h:2,
src/simdutf/lasx/begin.h:2): what it adds to a 32-bit lane, for the three
thresholds `k = 7, 11, 16` (`0x7f`/`0xffffff80`, `0x7ff`/`0xfffff800`,
`0xffff`/`0xffff0000`). -/
def term (uc : Bool) (k u : Nat) : Nat :=
  if uc then ind (decide (u > 2 ^ k - 1)) else min (u &&& (2 ^ 32 - 2 ^ k)) 1

theorem masks_eq : (0xffffff80 : Nat) = 2 ^ 32 - 2 ^ 7 ∧ (0xfffff800 : Nat) = 2 ^ 32 - 2 ^ 11 ∧
    (0xffff0000 : Nat) = 2 ^ 32 - 2 ^ 16 ∧ (0x7f : Nat) = 2 ^ 7 - 1 ∧ (0x7ff : Nat) = 2 ^ 11 - 1 ∧
    (0xffff : Nat) = 2 ^ 16 - 1 := by decide

/-- Both statement forms add `term` modulo `2^32`. -/
theorem stmt_eq (x u k : Nat) :
    subW (2 ^ 32) x (maskW (2 ^ 32) (decide (u > 2 ^ k - 1))) = (x + term true k u) % 2 ^ 32 ∧
    (x + min (u &&& (2 ^ 32 - 2 ^ k)) 1) % 2 ^ 32 = (x + term false k u) % 2 ^ 32 :=
  ⟨subW_mask _ _ _ (by decide), rfl⟩

/-- The three terms of a unit. -/
def terms (uc : Bool) (u : Nat) : Nat := term uc 7 u + term uc 11 u + term uc 16 u

theorem terms_eq (uc : Bool) (u : Nat) (hu : u < 2 ^ 32) : terms uc u = w8of32 u - 1 := by
  unfold terms term w8of32
  cases uc
  · simp only [Bool.false_eq_true, ite_false]
    rw [min_and_hi u 7 (by decide) hu, min_and_hi u 11 (by decide) hu, min_and_hi u 16 (by decide) hu]
    unfold ind; simp only [decide_eq_true_eq]
    repeat' split
    all_goals omega
  · simp only [ite_true]
    unfold ind; simp only [decide_eq_true_eq]
    repeat' split
    all_goals omega

theorem terms_le (uc : Bool) (u : Nat) (hu : u < 2 ^ 32) : terms uc u ≤ 3 := by
  rw [terms_eq uc u hu]; unfold w8of32 ind; repeat' split
  all_goals omega

/-- Section 1 (src/generic/utf32.h:35-90): iteration `b` adds, to lane `i`, the
terms of lane `i` of the four vectors at `input + k N` (:48-82). The twelve
statements add to the lane in sequence (`addSeq`), which is adding their sum
(`addSeq_eq`). -/
def inc1 (uc : Bool) (N : Nat) (xs : List Nat) (b i : Nat) : Nat :=
  sumTo (fun k => terms uc (g xs (b * (4 * N) + k * N + i))) 4

/-- Section 2 (src/generic/utf32.h:92-121): one vector per iteration, from `base`. -/
def inc2 (uc : Bool) (N base : Nat) (xs : List Nat) (b i : Nat) : Nat :=
  terms uc (g xs (base + b * N + i))

/-- The `length` units left at `i`, when the vector loops consumed some
(src/generic/utf32.h:130-154): the last `N` units, those already counted set to
zero, and the three terms. -/
def tailU8of32 (uc : Bool) (N : Nat) (xs : List Nat) (i : Nat) : Nat :=
  if xs.length - i ≠ 0 ∧ i ≠ 0 then
    (xs.length - i) + sumTo (fun l => terms uc (g xs (xs.length - N + l) &&&
      (if 16 ≤ 16 - N + (xs.length - i) + l then 0xffffffff else 0))) N
  else scal sc8of32 (xs.drop i)

theorem tailU8of32_eq (uc : Bool) (N : Nat) (hN : N ≤ 16) (xs : List Nat) (hu : U32 xs) (i : Nat)
    (hi : i ≤ xs.length) (hr : xs.length - i ≤ N) (hv : i ≠ 0 → N ≤ xs.length) :
    tailU8of32 uc N xs i = scal sc8of32 (xs.drop i) := by
  unfold tailU8of32
  split
  · rename_i h
    have hx : ∀ l, g xs (xs.length - N + l) &&& 0xffffffff = g xs (xs.length - N + l) := fun l =>
      Nat.and_two_pow_sub_one_of_lt_two_pow (n := 32) (g_u32 hu _)
    rw [masked_last (terms uc) (fun l => g xs (xs.length - N + l)) 0xffffffff 16 N
        (xs.length - i) (by cases uc <;> decide) hx hN hr,
      scal_drop sc8of32 w8of32 xs (2 ^ 32) hu (fun u _ => sc8of32_eq u) i,
      ← rest_sum w8of32 (fun u => by unfold w8of32; omega) xs i]
    congr 1
    exact sumTo_congr _ _ _ (fun j _ => by
      rw [lane_at _ _ _ _ (hv h.2) hi hr]; exact terms_eq uc _ (g_u32 hu _))
  · rfl

/-- **`utf32::utf8_length_from_utf32`.** Section 1: `blocks = length / (N * 4)`
(:40-41), chunks of `max_iterations = UINT32_MAX / (max_increment * 4)`
(:38-39, :43-44), `counter += acc.sum()` (:88). Section 2: `blocks =
length / N` of what is left (:96-97), `max_iterations = UINT32_MAX /
max_increment` (:94-95). Then `counter += consumed` (:123-128) and
`tailU8of32`. The outer loops are `outer`, with fuel
`blocks`. -/
def genU8of32 (uc : Bool) (N : Nat) (xs : List Nat) : Nat :=
  let B1 := xs.length / (N * 4)
  let r1 := xs.length - B1 * (N * 4)
  let B2 := r1 / N
  let c1 := outer N (2 ^ 32) ((2 ^ 32 - 1) / (3 * 4)) (inc1 uc N xs) B1 B1 0 0
  let c2 := outer N (2 ^ 32) ((2 ^ 32 - 1) / 3) (inc2 uc N (B1 * (4 * N)) xs) B2 B2 0 c1
  let consumed := B1 * (N * 4) + B2 * N
  (if consumed ≠ 0 then c2 + consumed else c2) + tailU8of32 uc N xs consumed

theorem genU8of32_eq (uc : Bool) (N : Nat) (h0 : 0 < N) (hN : N ≤ 16) (xs : List Nat) (hu : U32 xs) :
    genU8of32 uc N xs = L (xs.map w8of32) := by
  unfold genU8of32
  simp only
  rw [Nat.mul_comm N 4]
  generalize hB1 : xs.length / (4 * N) = B1
  generalize hB2 : (xs.length - B1 * (4 * N)) / N = B2
  have hc1 : ∀ b i, inc1 uc N xs b i ≤ 12 := fun b i =>
    Nat.le_trans (sumTo_le _ 3 4 (fun _ _ => terms_le uc _ (g_u32 hu _))) (by omega)
  have hc2 : ∀ b i, inc2 uc N (B1 * (4 * N)) xs b i ≤ 3 := fun b i => terms_le uc _ (g_u32 hu _)
  rw [outer_eq N _ _ 12 _ (by decide) (by decide) hc1 B1 B1 0 0 (Nat.le_refl _),
    outer_eq N _ _ 3 _ (by decide) (by decide) hc2 B2 B2 0 _ (Nat.le_refl _)]
  have hP1 : B1 * (4 * N) ≤ xs.length := hB1 ▸ div_mul_le _ _
  have hP2 : B1 * (4 * N) + B2 * N ≤ xs.length := by
    have := hB2 ▸ div_mul_le (xs.length - B1 * (4 * N)) N; omega
  have hrest : xs.length - (B1 * (4 * N) + B2 * N) ≤ N := by
    have := rest_le (xs.length - B1 * (4 * N)) N h0; rw [hB2] at this; omega
  have hvec : B1 * (4 * N) + B2 * N ≠ 0 → N ≤ xs.length := fun h => by
    have e : B1 * (4 * N) + B2 * N = (B1 * 4 + B2) * N := by rw [Nat.add_mul, Nat.mul_assoc]
    have : 0 < B1 * 4 + B2 := Nat.pos_of_ne_zero (fun z => h (by rw [e, z, Nat.zero_mul]))
    have := Nat.le_mul_of_pos_left N this
    omega
  rw [tailU8of32_eq uc N hN xs hu _ hP2 hrest hvec]
  -- the per-unit term is `w8of32 - 1`
  have e1 : sumTo (fun b => sumTo (inc1 uc N xs (0 + b)) N) B1 = sumTo (fun j => w8of32 (g xs j) - 1) (B1 * (4 * N)) := by
    rw [← sum_blocks (fun j => w8of32 (g xs j) - 1) (4 * N) B1]
    refine sumTo_congr _ _ B1 (fun b _ => ?_)
    unfold inc1
    rw [Nat.zero_add, sum_unrolled (fun j => terms uc (g xs j)) 4 N (b * (4 * N))]
    exact sumTo_congr _ _ _ (fun j _ => terms_eq uc _ (g_u32 hu _))
  have e2 : sumTo (fun b => sumTo (inc2 uc N (B1 * (4 * N)) xs (0 + b)) N) B2 =
      sumTo (fun j => w8of32 (g xs (B1 * (4 * N) + j)) - 1) (B2 * N) := by
    rw [← sum_blocks (fun j => w8of32 (g xs (B1 * (4 * N) + j)) - 1) N B2]
    refine sumTo_congr _ _ B2 (fun b _ => sumTo_congr _ _ N (fun i _ => ?_))
    unfold inc2
    rw [Nat.zero_add, terms_eq uc _ (g_u32 hu _), Nat.add_assoc]
  have e3 := sumTo_add (fun j => w8of32 (g xs j) - 1) (B1 * (4 * N)) (B2 * N)
  have e4 := sumTo_pred (fun j => w8of32 (g xs j)) (B1 * (4 * N) + B2 * N)
    (fun j _ => by unfold w8of32; omega)
  have e5 := sum_tail w8of32 xs _ hP2
  rw [scal_drop sc8of32 w8of32 xs (2 ^ 32) hu (fun u _ => sc8of32_eq u)]
  rw [e1, e2]
  split
  · omega
  · have h0 : B1 * (4 * N) + B2 * N = 0 := by omega
    rw [h0] at e3 e4 e5 ⊢
    simp only [Nat.zero_add] at e5 ⊢
    have : B1 * (4 * N) = 0 := by omega
    have : B2 * N = 0 := by omega
    simp only [sumTo] at *
    omega

end SafetyMargins.LengthsGeneric
