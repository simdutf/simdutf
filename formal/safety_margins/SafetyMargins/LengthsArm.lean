import SafetyMargins.LengthsArch
import SafetyMargins.LengthsNeon
/-
The length functions of arm64 (src/arm64/implementation.cpp,
src/arm64/arm_utf16_length_from_utf8.cpp,
src/arm64/arm_convert_utf16_to_utf8.cpp).

| model | C++ | theorem |
|---|---|---|
| `armCount8` | `count_utf8` = `latin1_length_from_utf8` = `utf32_length_from_utf8` | `armCount8_eq` |
| `armLatin1` | `utf8_length_from_latin1` | `armLatin1_eq` |
| `arm16of32` | `utf16_length_from_utf32` | `arm16of32_eq` |
| `arm16of8` | `utf16_length_from_utf8` | `arm16of8_eq` |
| `arm8of16` | `utf8_length_from_utf16le/be` | `arm8of16_eq` |

`utf8_length_from_utf32` is `genU8of32 false 4` and `count_utf16` is
`genCount16` (`LengthsGeneric`).

Every function sums into narrow lanes for a bounded number of vectors, then
into a 64-bit counter. The bounds: `armCount8` 124 vectors, so that the sum of
the four accumulators, an `int8_t` lane, is at least -124; `armLatin1` 255
iterations, 255 per 8-bit lane, and `12 * 16 * 255 = 48960 < 65536` for the
`uint16_t` that `vaddvq_u16` returns; `arm16of32` `(2^32 - 1) / 4` vectors;
`arm16of8` 1024 blocks, at most 8 in absolute value per block in an `int16_t`
lane; `arm8of16` 127 blocks, at most 2 per block in an 8-bit lane.
-/
namespace SafetyMargins.LengthsArm
open SafetyMargins SafetyMargins.ReplacementMore SafetyMargins.RvvExact SafetyMargins.Lengths
  SafetyMargins.LengthsGeneric SafetyMargins.LengthsTail SafetyMargins.LengthsArch
open SafetyMargins.LengthsNeon (s8 s8_neg intSum_neg maskW_ind)
set_option autoImplicit false

/-! ## Four accumulators, then the vectors left into the first one -/

/-- Lane `i` of accumulator `k` after a chunk of `it` vectors from vector `b0`:
`it / 4` iterations of four vectors, and the vectors left go into accumulator 0.
`st x v i` is the step of a lane that holds `x` with lane `i` of vector `v`. -/
def four (st : Nat → Nat → Nat → Nat) (b0 it k i : Nat) : Nat :=
  let a := iter (fun x t => st x (b0 + (4 * t + k)) i) 0 (it / 4)
  if k = 0 then iter (fun x t => st x (b0 + (4 * (it / 4) + t)) i) a (it - 4 * (it / 4)) else a

/-- What accumulator `k` adds up. -/
def part (f : Nat → Nat → Nat) (b0 it k i : Nat) : Nat :=
  sumTo (fun t => f (b0 + (4 * t + k)) i) (it / 4) +
    (if k = 0 then sumTo (fun t => f (b0 + (4 * (it / 4) + t)) i) (it - 4 * (it / 4)) else 0)

theorem four_mod (W : Nat) (hW : 0 < W) (st : Nat → Nat → Nat → Nat) (f : Nat → Nat → Nat)
    (hs : ∀ x v i, st x v i = (x + f v i) % W) (b0 it k i : Nat) :
    four st b0 it k i = part f b0 it k i % W := by
  unfold four part
  simp only
  rw [iter_mod W _ (fun t => f (b0 + (4 * t + k)) i) (fun x t => hs _ _ _) 0 hW, Nat.zero_add]
  split
  · rw [iter_mod W _ (fun t => f (b0 + (4 * (it / 4) + t)) i) (fun x t => hs _ _ _) _ (Nat.mod_lt _ hW),
      Nat.mod_add_mod]
  · rw [Nat.add_zero]

theorem part_sum (f : Nat → Nat → Nat) (b0 it i : Nat) :
    part f b0 it 0 i + part f b0 it 1 i + part f b0 it 2 i + part f b0 it 3 i =
      sumTo (fun t => f (b0 + t) i) it := by
  have := sum_four (fun t => f (b0 + t) i) it
  rw [← this]
  simp only [part, sumTo, ite_true, Nat.one_ne_zero, ite_false, show (2 : Nat) ≠ 0 by decide,
    show (3 : Nat) ≠ 0 by decide]
  omega

/-! ## `count_utf8` -/

/-- `vcleq_s8(in, -65)`. -/
def le65 (b : Nat) : Bool := decide (i8 b ≤ -65)

theorem le65_eq (b : Nat) : 1 - ind (le65 b) = scCount8 b := by
  unfold le65 scCount8 ind
  by_cases h : i8 b ≤ -65
  · rw [ite_eq_left (by simpa using h), ite_eq_right (by simp; omega)]
  · rw [ite_eq_right (by simpa using h), ite_eq_left (by simp; omega)]

/-- One chunk (src/arm64/implementation.cpp:1122-1163): `acc = vaddq_s8(acc, mask)`,
the sum of the four accumulators in 8-bit lanes,
`count += 16 blocks - size_t(-int(vaddlvq_s8(total)))`. -/
def armCountBlk (xs : List Nat) (b0 it : Nat) : Nat :=
  let acc := four (fun x v i => (x + maskW 256 (le65 (g xs (v * 16 + i)))) % 256) b0 it
  let total := fun i => ((acc 0 i + acc 1 i) % 256 + (acc 2 i + acc 3 i) % 256) % 256
  it * 16 - (-(LengthsNeon.reduce.sumTo (fun i => s8 (total i)) 16)).toNat

theorem armCountBlk_eq (xs : List Nat) (b0 it : Nat) (h : it ≤ 124) :
    armCountBlk xs b0 it = sumTo (fun t => sumTo (fun i => scCount8 (g xs ((b0 + t) * 16 + i))) 16) it := by
  let c := fun v i => ind (le65 (g xs (v * 16 + i)))
  let K := fun i => sumTo (fun t => c (b0 + t) i) it
  have hK : ∀ i, K i ≤ it := fun i => by
    have := sumTo_le (fun t => c (b0 + t) i) 1 it (fun _ _ => ind_le _); simp only [K]; omega
  have htot : ∀ i, ((four (fun x v i => (x + maskW 256 (le65 (g xs (v * 16 + i)))) % 256) b0 it 0 i +
      four (fun x v i => (x + maskW 256 (le65 (g xs (v * 16 + i)))) % 256) b0 it 1 i) % 256 +
      (four (fun x v i => (x + maskW 256 (le65 (g xs (v * 16 + i)))) % 256) b0 it 2 i +
      four (fun x v i => (x + maskW 256 (le65 (g xs (v * 16 + i)))) % 256) b0 it 3 i) % 256) % 256 =
      (255 * K i) % 256 := by
    intro i
    have m := four_mod 256 (by decide) (fun x v i => (x + maskW 256 (le65 (g xs (v * 16 + i)))) % 256)
      (fun v i => 255 * c v i) (fun x v i => by rw [maskW_ind]) b0 it
    rw [m, m, m, m]
    have p := part_sum (fun v i => 255 * c v i) b0 it i
    rw [sumTo_scale] at p
    simp only [K]
    omega
  unfold armCountBlk
  simp only [htot]
  rw [intSum_neg K 16 (fun i _ => by have := hK i; omega), Int.neg_neg, Int.toNat_natCast]
  have e1 : sumTo K 16 = sumTo (fun t => sumTo (c (b0 + t)) 16) it :=
    sumTo_comm (fun i t => c (b0 + t) i) 16 it
  have e2 : sumTo (fun t => sumTo (c (b0 + t)) 16) it +
      sumTo (fun t => sumTo (fun i => scCount8 (g xs ((b0 + t) * 16 + i))) 16) it = it * 16 := by
    rw [← sumTo_plus, ← sumTo_const 16 it]
    refine sumTo_congr _ _ it (fun t _ => ?_)
    have hc := sumTo_compl (c (b0 + t)) 16 (fun i _ => ind_le _)
    rw [sumTo_congr (fun i => scCount8 (g xs ((b0 + t) * 16 + i))) (fun i => 1 - c (b0 + t) i) 16
      (fun i _ => (le65_eq _).symm)]
    exact hc
  rw [e1]; omega

/-- **`count_utf8`** (src/arm64/implementation.cpp:1115-1173), also
`latin1_length_from_utf8` (:1182-1185) and `utf32_length_from_utf8` (:1412-1415).
The loop `while (pos + 16 <= length)` (src/arm64/implementation.cpp:1119) in chunks of
at most 124 vectors; then, when bytes are left, `swar_tail` below 16 bytes, or
`load_tail` and `vcgtq_s8(tail, -65)`, shifted right by 7 and summed (:1165-1171). -/
def armCount8 (xs : List Nat) : Nat :=
  let B := xs.length / 16
  let count := chunks 124 (armCountBlk xs) B B 0 0
  if B * 16 ≠ xs.length then
    if xs.length < 16 then swarTail false swarCount xs
    else count + sumTo (fun l => ind (gtm65 (tailByte 16 xs (B * 16) l))) 16
  else count

theorem armCount8_eq (xs : List Nat) (hb : Bytes xs) : armCount8 xs = L (xs.map w01) := by
  have hB := div_mul_le xs.length 16
  have hr := rest_le xs.length 16 (by decide)
  have hm := block_model w01 scCount8 scCount8 256 (by decide) xs hb (fun u h => (byte_ok u h).1)
    (fun u h => (byte_ok u h).1) 16 _ hB _ (fun _ _ => rfl)
  unfold armCount8
  simp only
  rw [chunks_eq 124 (by decide) _ (fun b => sumTo (fun i => scCount8 (g xs (b * 16 + i))) 16)
    (fun b0 it h => armCountBlk_eq xs b0 it h) _ _ _ _ (Nat.le_refl _)]
  simp only [Nat.zero_add]
  split
  · split
    · rw [swarTail_count false xs hb (by omega)]; exact (scalar_lengths xs).2.1 hb |>.1
    · rw [load_tail_sum (fun b => ind (gtm65 b)) (by decide) 16 (by decide) xs hb _ (by omega) hB hr]
      exact hm
  · rename_i h
    have h : xs.length / 16 * 16 = xs.length := by omega
    rw [h] at hm; simpa [scal] using hm

/-! ## `K` accumulators of 16 byte lanes, widened in pairs -/

theorem pairs8 (h : Nat → Nat) : sumTo (fun j => h (2 * j) + h (2 * j + 1)) 8 = sumTo h 16 := by
  simp [sumTo]; omega

/-- The 16-bit lanes of the accumulators `a k`, each the sum of `f` over the units
of its lane, add up to `f` over the units of the chunk. -/
theorem kblk (f : Nat → Nat) (K it : Nat) (a : Nat → Nat → Nat)
    (ha : ∀ k i, a k i = sumTo (fun t => f (t * (K * 16) + k * 16 + i)) it) :
    sumTo (fun j => sumTo (fun k => a k (2 * j) + a k (2 * j + 1)) K) 8 = sumTo f (it * (K * 16)) := by
  rw [← lanes_sum f K 16 it, ← pairs8]
  refine sumTo_congr _ _ 8 (fun j _ => ?_)
  rw [← sumTo_plus]
  exact sumTo_congr _ _ K (fun k _ => by rw [ha, ha])

theorem widened_le (K c : Nat) (a : Nat → Nat → Nat) (ha : ∀ k i, a k i ≤ c) (j : Nat) :
    sumTo (fun k => a k (2 * j) + a k (2 * j + 1)) K ≤ K * (2 * c) :=
  sumTo_le _ (2 * c) K (fun k _ => by have := ha k (2 * j); have := ha k (2 * j + 1); omega)

/-! ## `utf8_length_from_latin1` -/

/-- One chunk of `it` iterations over `K` vectors: `vsraq_n_u8(acc, in, 7)` for the
first eight, `vsubq_u8(acc, vcltzq_s8(in))` for the others; `vpaddlq_u8` and the
sum of the accumulators in 16-bit lanes; `vaddvq_u16`, a `uint16_t`. -/
def armLatBlk (K : Nat) (xs : List Nat) (base b0 it : Nat) : Nat :=
  let acc := fun k i => iter (fun x t =>
    let c := g xs (base + ((b0 + t) * (K * 16) + k * 16 + i))
    if k < 8 then (x + c >>> 7) % 256 else subW 256 x (maskW 256 (neg8 c))) 0 it
  sumTo (fun j => sumTo (fun k => acc k (2 * j) + acc k (2 * j + 1)) K % 65536) 8 % 65536

theorem armLatBlk_eq (K : Nat) (hK : K ≤ 12) (xs : List Nat) (hb : Bytes xs) (base b0 it : Nat)
    (h : it ≤ 255) : armLatBlk K xs base b0 it =
      sumTo (fun t => sumTo (fun j => ind (neg8 (g xs (base + ((b0 + t) * (K * 16) + j))))) (K * 16)) it := by
  let f := fun j => ind (neg8 (g xs (base + (b0 * (K * 16) + j))))
  have e : ∀ t j, ind (neg8 (g xs (base + ((b0 + t) * (K * 16) + j)))) = f (t * (K * 16) + j) := by
    intro t j; simp only [f]; rw [Nat.add_mul, Nat.add_assoc]
  have hacc : ∀ k i, iter (fun x t =>
      let c := g xs (base + ((b0 + t) * (K * 16) + k * 16 + i))
      if k < 8 then (x + c >>> 7) % 256 else subW 256 x (maskW 256 (neg8 c))) 0 it =
      sumTo (fun t => f (t * (K * 16) + k * 16 + i)) it := by
    intro k i
    refine iter_eq 256 1 _ _ (fun x t => ?_) (fun _ => ind_le _) it (by omega)
    have h1 : f (t * (K * 16) + k * 16 + i) =
        ind (neg8 (g xs (base + ((b0 + t) * (K * 16) + k * 16 + i)))) := by
      rw [Nat.add_assoc (t * (K * 16)), ← e, Nat.add_assoc ((b0 + t) * (K * 16))]
    show _ = (x + f (t * (K * 16) + k * 16 + i)) % 256
    rw [h1]
    simp only
    split
    · rw [(pop_byte _ (g_byte hb _)).2.2.2.2]; rfl
    · exact subW_mask 256 _ _ (by decide)
  have hle : ∀ k i, sumTo (fun t => f (t * (K * 16) + k * 16 + i)) it ≤ 255 := fun k i => by
    have := sumTo_le (fun t => f (t * (K * 16) + k * 16 + i)) 1 it (fun _ _ => ind_le _); omega
  have hw := fun j => widened_le K 255 _ hle j
  have hk := kblk f K it _ (fun _ _ => rfl)
  have hb1 : K * (2 * 255) ≤ 12 * (2 * 255) := Nat.mul_le_mul_right _ hK
  have hs := sumTo_le (fun j => sumTo (fun k => sumTo (fun t => f (t * (K * 16) + k * 16 + 2 * j)) it +
    sumTo (fun t => f (t * (K * 16) + k * 16 + (2 * j + 1))) it) K) (K * (2 * 255)) 8 (fun j _ => hw j)
  unfold armLatBlk
  simp only [hacc]
  rw [sumTo_congr _ _ 8 (fun j _ => Nat.mod_eq_of_lt (Nat.lt_of_le_of_lt (hw j) (by omega))),
    Nat.mod_eq_of_lt (by omega), hk, ← sum_blocks f (K * 16) it]
  exact sumTo_congr _ _ it (fun t _ => sumTo_congr _ _ _ (fun j _ => (e t j).symm))

/-- The chunks of `K` vectors from `base`. -/
def armLatChunks (K : Nat) (xs : List Nat) (base B : Nat) : Nat :=
  chunks 255 (armLatBlk K xs base) B B 0 0

theorem armLatChunks_eq (K : Nat) (hK : K ≤ 12) (xs : List Nat) (hb : Bytes xs) (base B : Nat) :
    armLatChunks K xs base B = sumTo (fun j => ind (neg8 (g xs (base + j)))) (B * (K * 16)) := by
  unfold armLatChunks
  rw [chunks_eq 255 (by decide) _
    (fun b => sumTo (fun j => ind (neg8 (g xs (base + (b * (K * 16) + j))))) (K * 16))
    (fun b0 it h => armLatBlk_eq K hK xs hb base b0 it h) _ _ _ _ (Nat.le_refl _), Nat.zero_add]
  simp only [Nat.zero_add]
  exact sum_blocks (fun j => ind (neg8 (g xs (base + j)))) (K * 16) B

/-- **`utf8_length_from_latin1`** (src/arm64/implementation.cpp:1189-1275):
`result = length`; the loop `while (size_t(end - data) >= 192)`
(src/arm64/implementation.cpp:1197) with 12 accumulators, the loop
`while (size_t(end - data) >= 64)` (src/arm64/implementation.cpp:1248) with 4, both
with at most 255 iterations per chunk; the loop
`for (; data < simd_end; data += 16)` (src/arm64/implementation.cpp:1268),
`result += -vaddvq_s8(mask)`; then `result - rest + utf8_length_from_latin1(rest)`
(:1272-1274). -/
def armLatin1 (xs : List Nat) : Nat :=
  let n := xs.length
  let B1 := n / 192
  let P1 := B1 * (12 * 16)
  let B2 := (n - P1) / 64
  let P2 := P1 + B2 * (4 * 16)
  let B3 := (n - P2) / 16
  let P3 := P2 + B3 * 16
  let result := n + armLatChunks 12 xs 0 B1 + armLatChunks 4 xs P1 B2 +
    sumTo (fun b => (-(LengthsNeon.reduce.sumTo (fun i =>
      s8 (maskW 256 (neg8 (g xs (P2 + (b * 16 + i)))))) 16)).toNat) B3
  result - (n - P3) + scal scL1 (xs.drop P3)

theorem s8_masks (p : Nat → Bool) :
    (-(LengthsNeon.reduce.sumTo (fun i => s8 (maskW 256 (p i))) 16)).toNat = sumTo (fun i => ind (p i)) 16 := by
  have h := intSum_neg (fun i => ind (p i)) 16 (fun i _ => by have := ind_le (p i); omega)
  have e : (fun i => s8 (maskW 256 (p i))) = fun i => s8 ((255 * ind (p i)) % 256) := by
    funext i; rw [maskW_ind]; have := ind_le (p i); rw [Nat.mod_eq_of_lt (by omega)]
  rw [e, h, Int.neg_neg, Int.toNat_natCast]

theorem armLatin1_eq (xs : List Nat) (hb : Bytes xs) : armLatin1 xs = L (xs.map wL8) := by
  unfold armLatin1
  simp only
  rw [armLatChunks_eq 12 (by decide) xs hb, armLatChunks_eq 4 (by decide) xs hb]
  have h1 : xs.length / 192 * (12 * 16) ≤ xs.length := div_mul_le _ _
  generalize xs.length / 192 * (12 * 16) = P1 at *
  have h2 : (xs.length - P1) / 64 * (4 * 16) ≤ xs.length - P1 := div_mul_le _ _
  generalize (xs.length - P1) / 64 * (4 * 16) = Q2 at *
  have h3 := div_mul_le (xs.length - (P1 + Q2)) 16
  generalize (xs.length - (P1 + Q2)) / 16 = B3 at *
  let f := fun j => ind (neg8 (g xs j))
  rw [sumTo_congr _ _ B3 (fun b _ => s8_masks _), sum_blocks (fun j => f (P1 + Q2 + j)) 16 B3]
  have e1 := sumTo_add f P1 Q2
  have e2 := sumTo_add f (P1 + Q2) (B3 * 16)
  have e0 : sumTo (fun j => ind (neg8 (g xs (0 + j)))) P1 = sumTo f P1 :=
    sumTo_congr _ _ _ (fun j _ => by simp only [f, Nat.zero_add])
  have hp := sumTo_plus (fun _ => 1) f (P1 + Q2 + B3 * 16)
  rw [sumTo_const, Nat.mul_one] at hp
  have ht := sum_tail wL8 xs (P1 + Q2 + B3 * 16) (by omega)
  have hw : sumTo (fun j => wL8 (g xs j)) (P1 + Q2 + B3 * 16) = sumTo (fun j => 1 + f j) (P1 + Q2 + B3 * 16) :=
    sumTo_congr _ _ _ (fun j _ => rfl)
  rw [scal_drop scL1 wL8 xs 256 hb (fun u h => (byte_ok u h).2.2), e0]
  simp only [f] at e1 e2 hp hw ⊢
  omega

/-! ## `utf16_length_from_utf32` -/

/-- One chunk (src/arm64/implementation.cpp:1363-1396): `vsubq_u32(acc, vcgtq_u32(in, 0xffff))`,
`count += 4 blocks +` the four widening sums. -/
def arm16of32Blk (xs : List Nat) (b0 it : Nat) : Nat :=
  let acc := four (fun x v i => subW (2 ^ 32) x (maskW (2 ^ 32) (gtffff (g xs (v * 4 + i))))) b0 it
  it * 4 + sumTo (acc 0) 4 + sumTo (acc 1) 4 + sumTo (acc 2) 4 + sumTo (acc 3) 4

theorem arm16of32Blk_eq (xs : List Nat) (b0 it : Nat) (h : it ≤ (2 ^ 32 - 1) / 4) :
    arm16of32Blk xs b0 it = sumTo (fun t => sumTo (fun i => w16of32 (g xs ((b0 + t) * 4 + i))) 4) it := by
  let c := fun v i => ind (gtffff (g xs (v * 4 + i)))
  have hK : ∀ i, sumTo (fun t => c (b0 + t) i) it ≤ it := fun i => by
    have := sumTo_le (fun t => c (b0 + t) i) 1 it (fun _ _ => ind_le _); omega
  have p := fun i => part_sum c b0 it i
  have m : ∀ k i, k < 4 → four (fun x v i => subW (2 ^ 32) x (maskW (2 ^ 32) (gtffff (g xs (v * 4 + i))))) b0 it k i =
      part c b0 it k i := by
    intro k i hk
    rw [four_mod (2 ^ 32) (by decide) _ c (fun x v i => subW_mask _ _ _ (by decide))]
    apply Nat.mod_eq_of_lt
    have := p i; have := hK i
    rcases (by omega : k = 0 ∨ k = 1 ∨ k = 2 ∨ k = 3) with rfl | rfl | rfl | rfl <;> omega
  unfold arm16of32Blk
  simp only
  rw [sumTo_congr _ _ 4 (fun i _ => m 0 i (by decide)), sumTo_congr _ _ 4 (fun i _ => m 1 i (by decide)),
    sumTo_congr _ _ 4 (fun i _ => m 2 i (by decide)), sumTo_congr _ _ 4 (fun i _ => m 3 i (by decide))]
  have e : sumTo (part c b0 it 0) 4 + sumTo (part c b0 it 1) 4 + sumTo (part c b0 it 2) 4 +
      sumTo (part c b0 it 3) 4 = sumTo (fun t => sumTo (c (b0 + t)) 4) it := by
    rw [← sumTo_plus, ← sumTo_plus, ← sumTo_plus, sumTo_congr _ _ 4 (fun i _ => p i)]
    exact sumTo_comm (fun i t => c (b0 + t) i) 4 it
  have r : sumTo (fun t => sumTo (fun i => w16of32 (g xs ((b0 + t) * 4 + i))) 4) it =
      it * 4 + sumTo (fun t => sumTo (c (b0 + t)) 4) it := by
    rw [← sumTo_const 4 it, ← sumTo_plus]
    refine sumTo_congr _ _ it (fun t _ => ?_)
    have := sumTo_plus (fun _ => 1) (c (b0 + t)) 4
    rw [sumTo_const, Nat.mul_one] at this
    rw [← this]
    exact sumTo_congr _ _ _ (fun i _ => (gtffff_eq _).symm)
  rw [r, ← e]; omega

/-- **`utf16_length_from_utf32`** (src/arm64/implementation.cpp:1353-1408): the loop
`while (pos + 4 <= length)` (src/arm64/implementation.cpp:1358) in chunks of at most
`(2^32 - 1) / 4` vectors, then `armTail16of32`. -/
def arm16of32 (xs : List Nat) : Nat :=
  let B := xs.length / 4
  chunks ((2 ^ 32 - 1) / 4) (arm16of32Blk xs) B B 0 0 + armTail16of32 xs (B * 4)

theorem arm16of32_eq (xs : List Nat) (hu : U32 xs) : arm16of32 xs = L (xs.map w16of32) := by
  have hB := div_mul_le xs.length 4
  unfold arm16of32
  simp only
  rw [chunks_eq _ (by decide) _ (fun b => sumTo (fun i => w16of32 (g xs (b * 4 + i))) 4)
      (fun b0 it h => arm16of32Blk_eq xs b0 it h) _ _ _ _ (Nat.le_refl _), Nat.zero_add,
    armTail16of32_eq xs hu _ hB (rest_le _ 4 (by decide))]
  simp only [Nat.zero_add]
  exact block_model w16of32 w16of32 sc16of32 (2 ^ 32) (by decide) xs hu (fun _ _ => rfl)
    (fun u _ => sc16of32_eq u) 4 _ hB _ (fun _ _ => rfl)

/-! ## `utf16_length_from_utf8` -/

/-- Sum over `Int`. -/
def isum (f : Nat → Int) : Nat → Int
  | 0 => 0
  | m + 1 => isum f m + f m

theorem isum_sub (f : Nat → Int) (a b : Nat → Nat) (m : Nat)
    (h : ∀ i, i < m → f i = (a i : Int) - (b i : Int)) :
    isum f m = (sumTo a m : Int) - (sumTo b m : Int) := by
  induction m with
  | zero => rfl
  | succ m ih =>
    rw [isum, ih (fun i hi => h i (by omega)), h m (by omega), sumTo_succ, sumTo_succ]
    push_cast; omega

/-- An `int16_t` result. -/
def wrap16 (x : Int) : Int := (x + 32768) % 65536 - 32768

/-- Lane `i` of `net` on the block at `p` (src/arm64/arm_utf16_length_from_utf8.cpp:23-37):
the four `vcltq_s8(in, -64)` masks added (the first one is the start; here it is
added to zero), the four `vcgeq_u8(in, 0xf0)` masks subtracted, in 8-bit lanes. -/
def armNet (xs : List Nat) (p i : Nat) : Nat :=
  iter (fun x k => subW 256 x (maskW 256 (ge240 (g xs (p + (k * 16 + i))))))
    (iter (fun x k => (x + maskW 256 (ltm64 (g xs (p + (k * 16 + i))))) % 256) 0 4) 4

theorem armNet_eq (xs : List Nat) (p i : Nat) :
    s8 (armNet xs p i) = (sumTo (fun k => ind (ge240 (g xs (p + (k * 16 + i))))) 4 : Int) -
      (sumTo (fun k => ind (ltm64 (g xs (p + (k * 16 + i))))) 4 : Int) := by
  unfold armNet
  rw [iter_mod 256 (fun x k => (x + maskW 256 (ltm64 (g xs (p + (k * 16 + i))))) % 256)
      (fun k => 255 * ind (ltm64 (g xs (p + (k * 16 + i))))) (fun x t => by rw [maskW_ind]) 0 (by decide),
    iter_mod 256 _ (fun k => ind (ge240 (g xs (p + (k * 16 + i))))) (fun x t => subW_mask 256 _ _ (by decide))
      _ (Nat.mod_lt _ (by decide)), sumTo_scale]
  have h1 := sumTo_le (fun k => ind (ltm64 (g xs (p + (k * 16 + i))))) 1 4 (fun _ _ => ind_le _)
  have h2 := sumTo_le (fun k => ind (ge240 (g xs (p + (k * 16 + i))))) 1 4 (fun _ _ => ind_le _)
  unfold s8
  split <;> omega

/-- 16-bit lane `j` of `acc` after `t` blocks from block `b0`: `vpadalq_s8(acc, net)`. -/
def armAcc (xs : List Nat) (b0 j : Nat) : Nat → Int
  | 0 => 0
  | t + 1 => wrap16 (armAcc xs b0 j t + s8 (armNet xs ((b0 + t) * 64) (2 * j)) +
      s8 (armNet xs ((b0 + t) * 64) (2 * j + 1)))

/-- The bytes of a block that go to 16-bit lane `j`. -/
def lane16of (f : Nat → Nat) (p j : Nat) : Nat :=
  sumTo (fun k => f (p + (k * 16 + 2 * j)) + f (p + (k * 16 + (2 * j + 1)))) 4

theorem armAcc_eq (xs : List Nat) (b0 j : Nat) : ∀ t, t ≤ 1024 → armAcc xs b0 j t =
    (sumTo (fun t => lane16of (fun q => ind (ge240 (g xs q))) ((b0 + t) * 64) j) t : Int) -
      (sumTo (fun t => lane16of (fun q => ind (ltm64 (g xs q))) ((b0 + t) * 64) j) t : Int) := by
  intro t
  have hle : ∀ (p : Nat → Bool) q, lane16of (fun q => ind (p (g xs q))) q j ≤ 8 := fun p q =>
    sumTo_le _ 2 4 (fun k _ => by
      show ind _ + ind _ ≤ 2
      have := ind_le (p (g xs (q + (k * 16 + 2 * j)))); have := ind_le (p (g xs (q + (k * 16 + (2 * j + 1)))))
      omega)
  induction t with
  | zero => intro _; rfl
  | succ t ih =>
    intro ht
    rw [armAcc, ih (by omega), armNet_eq, armNet_eq,
      sumTo_succ (fun t => lane16of (fun q => ind (ge240 (g xs q))) ((b0 + t) * 64) j) t,
      sumTo_succ (fun t => lane16of (fun q => ind (ltm64 (g xs q))) ((b0 + t) * 64) j) t]
    have a := sumTo_le (fun t => lane16of (fun q => ind (ge240 (g xs q))) ((b0 + t) * 64) j) 8 t
      (fun _ _ => hle ge240 _)
    have b := sumTo_le (fun t => lane16of (fun q => ind (ltm64 (g xs q))) ((b0 + t) * 64) j) 8 t
      (fun _ _ => hle ltm64 _)
    have a1 := hle ge240 ((b0 + t) * 64)
    have b1 := hle ltm64 ((b0 + t) * 64)
    have a2 : lane16of (fun q => ind (ge240 (g xs q))) ((b0 + t) * 64) j =
        sumTo (fun k => ind (ge240 (g xs ((b0 + t) * 64 + (k * 16 + 2 * j))))) 4 +
        sumTo (fun k => ind (ge240 (g xs ((b0 + t) * 64 + (k * 16 + (2 * j + 1)))))) 4 := sumTo_plus _ _ 4
    have b2 : lane16of (fun q => ind (ltm64 (g xs q))) ((b0 + t) * 64) j =
        sumTo (fun k => ind (ltm64 (g xs ((b0 + t) * 64 + (k * 16 + 2 * j))))) 4 +
        sumTo (fun k => ind (ltm64 (g xs ((b0 + t) * 64 + (k * 16 + (2 * j + 1)))))) 4 := sumTo_plus _ _ 4
    unfold wrap16
    omega

/-- The bytes of the 8 lanes over `it` blocks. -/
theorem lane16_sum (f : Nat → Nat) (b0 it : Nat) :
    sumTo (fun j => sumTo (fun t => lane16of f ((b0 + t) * 64) j) it) 8 =
      sumTo (fun t => sumTo (fun j => f ((b0 + t) * 64 + j)) 64) it := by
  rw [sumTo_comm (fun j t => lane16of f ((b0 + t) * 64) j) 8 it]
  refine sumTo_congr _ _ it (fun t _ => ?_)
  have h := sum_unrolled f 4 16 ((b0 + t) * 64)
  rw [show (64 : Nat) = 4 * 16 from rfl] at *
  rw [← h, ← pairs8]
  refine sumTo_congr _ _ 8 (fun j _ => ?_)
  unfold lane16of
  rw [← sumTo_plus]
  exact sumTo_congr _ _ 4 (fun k _ => by simp only [Nat.add_assoc])

/-- The loop `while (pos + 64 <= size)` (src/arm64/arm_utf16_length_from_utf8.cpp:7) in
chunks of at most 1024 blocks (:9-12): `count += vaddlvq_s16(acc)` (:40), `count` an
`int64_t`. -/
def armChunksI (xs : List Nat) : Nat → Nat → Nat → Int → Int
  | 0, _, _, c => c
  | f + 1, blocks, b0, c =>
    if blocks = 0 then c else
    let it := min blocks 1024
    armChunksI xs f (blocks - it) (b0 + it) (c + isum (fun j => armAcc xs b0 j it) 8)

theorem armChunksI_eq (xs : List Nat) : ∀ f blocks b0 c, blocks ≤ f → armChunksI xs f blocks b0 c =
    c + (sumTo (fun t => sumTo (fun j => ind (ge240 (g xs ((b0 + t) * 64 + j)))) 64) blocks : Int) -
      (sumTo (fun t => sumTo (fun j => ind (ltm64 (g xs ((b0 + t) * 64 + j)))) 64) blocks : Int) := by
  intro f
  induction f with
  | zero => intro blocks b0 c h; simp [armChunksI, show blocks = 0 by omega, sumTo]
  | succ f ih =>
    intro blocks b0 c h
    simp only [armChunksI]
    split
    · subst blocks; simp [sumTo]
    · have e := fun (F : Nat → Nat) => sumTo_add (fun t => F (b0 + t)) (min blocks 1024) (blocks - min blocks 1024)
      rw [show min blocks 1024 + (blocks - min blocks 1024) = blocks by omega] at e
      have e1 := e (fun b => sumTo (fun j => ind (ge240 (g xs (b * 64 + j)))) 64)
      have e2 := e (fun b => sumTo (fun j => ind (ltm64 (g xs (b * 64 + j)))) 64)
      simp only [← Nat.add_assoc b0] at e1 e2
      rw [ih _ _ _ (by omega), isum_sub _ _ _ 8 (fun j _ => armAcc_eq xs b0 j _ (by omega)),
        lane16_sum, lane16_sum, e1, e2]
      push_cast; omega

/-- **`utf16_length_from_utf8`** (src/arm64/arm_utf16_length_from_utf8.cpp:1-59). After the
chunks, the loop `for (; pos + 16 <= size; pos += 16)`
(src/arm64/arm_utf16_length_from_utf8.cpp:42) subtracts the continuation bytes and adds
the bytes from `0xf0` (:43-46); the bytes left go to `swar_tail` below 16 bytes, whose
result is returned, or to `load_tail`, with `- (size - pos)` (:48-57); then
`size + count` (:58). -/
def arm16of8 (xs : List Nat) : Nat :=
  let n := xs.length
  let B := n / 64
  let P := B * 64
  let B2 := (n - P) / 16
  let pos := P + B2 * 16
  let count := armChunksI xs B B 0 0 + isum (fun b =>
    (sumTo (fun i => ind (ge240 (g xs (P + (b * 16 + i))))) 16 : Int) -
      (sumTo (fun i => ind (ltm64 (g xs (P + (b * 16 + i))))) 16 : Int)) B2
  if pos ≠ n then
    if n < 16 then swarTail false swarU16 xs
    else ((n : Int) + (count + (sumTo (fun l => ind (decide (i8 (tailByte 16 xs pos l) ≥ -64))) 16 : Int) +
      (sumTo (fun l => ind (ge240 (tailByte 16 xs pos l))) 16 : Int) - ((n - pos : Nat) : Int))).toNat
  else ((n : Int) + count).toNat

theorem arm16of8_eq (xs : List Nat) (hb : Bytes xs) : arm16of8 xs = L (xs.map w16) := by
  unfold arm16of8
  simp only
  have h1 := div_mul_le xs.length 64
  have h2 := div_mul_le (xs.length - xs.length / 64 * 64) 16
  have h3 := rest_le (xs.length - xs.length / 64 * 64) 16 (by decide)
  rw [armChunksI_eq xs _ _ _ _ (Nat.le_refl _), isum_sub _ _ _ _ (fun _ _ => rfl)]
  simp only [Nat.zero_add]
  rw [sum_blocks (fun j => ind (ge240 (g xs j))) 64, sum_blocks (fun j => ind (ltm64 (g xs j))) 64]
  generalize xs.length / 64 * 64 = P at *
  generalize (xs.length - P) / 16 = B2 at *
  rw [sum_blocks (fun j => ind (ge240 (g xs (P + j)))) 16, sum_blocks (fun j => ind (ltm64 (g xs (P + j)))) 16]
  have e1 := sumTo_add (fun j => ind (ge240 (g xs j))) P (B2 * 16)
  have e2 := sumTo_add (fun j => ind (ltm64 (g xs j))) P (B2 * 16)
  have ht := sum_tail w16 xs (P + B2 * 16) (by omega)
  have hw : sumTo (fun j => w16 (g xs j)) (P + B2 * 16) + sumTo (fun j => ind (ltm64 (g xs j))) (P + B2 * 16) =
      (P + B2 * 16) + sumTo (fun j => ind (ge240 (g xs j))) (P + B2 * 16) := by
    have c := sumTo_const 1 (P + B2 * 16)
    rw [Nat.mul_one] at c
    conv => rhs; lhs; rw [← c]
    rw [← sumTo_plus, ← sumTo_plus]
    refine sumTo_congr _ _ _ (fun j _ => ?_)
    have := (lane8b _ (g_byte hb j)).2.1; have := ind_le (ltm64 (g xs j)); omega
  split
  · split
    · rw [swarTail_u16 false xs hb (by omega)]; exact (scalar_lengths xs).2.1 hb |>.2.1
    · rw [load_tail_sum (fun b => ind (decide (i8 b ≥ -64))) (by decide) 16 (by decide) xs hb _ (by omega) (by omega) (by omega),
        load_tail_sum (fun b => ind (ge240 b)) (by decide) 16 (by decide) xs hb _ (by omega) (by omega) (by omega)]
      have hs : scal (fun b => ind (decide (i8 b ≥ -64))) (xs.drop (P + B2 * 16)) +
          scal (fun b => ind (ge240 b)) (xs.drop (P + B2 * 16)) = L ((xs.drop (P + B2 * 16)).map w16) := by
        rw [← scal_drop sc16of8 w16 xs 256 hb (fun u h => (byte_ok u h).2.1)]
        unfold scal
        rw [← L_map_add]
        refine L_map_congr _ _ _ (fun b _ => ?_)
        unfold sc16of8 ge240
        rw [show decide (i8 b ≥ -64) = decide (i8 b > -65) from decide_eq_decide.mpr (by omega)]
      omega
  · rename_i h
    have h : P + B2 * 16 = xs.length := by omega
    rw [h] at ht hw e1 e2
    simp only [List.drop_length, List.map_nil, L_nil] at ht
    omega

/-! ## `utf8_length_from_utf16` -/

/-- `table_bytes` (src/arm64/arm_convert_utf16_to_utf8.cpp:609-611). -/
def armTbl : List Nat := [0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
  1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
  1, 1, 1, 1, 1, 0, 1, 1, 1, 1]

def nonAscii (u : Nat) : Bool := (u % 256 &&& 0x80) ||| u / 256 != 0

/-- `arm64_add_extra_utf8_bytes` on a lane (src/arm64/arm_convert_utf16_to_utf8.cpp:580-592):
the `vtstq_u8` mask subtracted, then the table entry of the high byte shifted right by 3. -/
def armStep (x u : Nat) : Nat :=
  (subW 256 x (maskW 256 (nonAscii u)) + armTbl.getD ((u / 256) >>> 3) 0) % 256

theorem armStep_all : (List.range 65536).all (fun u =>
    ind (nonAscii u) + armTbl.getD ((u / 256) >>> 3) 0 == w8 u - 1) = true := by decide +kernel

theorem armStep_eq (x u : Nat) (h : u < 65536) : armStep x u = (x + (w8 u - 1)) % 256 := by
  have := List.all_eq_true.mp armStep_all u (List.mem_range.mpr h)
  rw [beq_iff_eq] at this
  unfold armStep
  rw [subW_mask 256 _ _ (by decide), Nat.mod_add_mod, ← this, Nat.add_assoc]

/-- One chunk of `it` blocks of 64 units (src/arm64/arm_convert_utf16_to_utf8.cpp:617-632):
four accumulators, `vpaddlq_u8` and `vpadalq_u8` into 16-bit lanes, `vaddlvq_u16`. -/
def armLongBlk (xs : List Nat) (b0 it : Nat) : Nat :=
  let acc := fun k i => iter (fun x t => armStep x (g xs ((b0 + t) * (4 * 16) + k * 16 + i))) 0 it
  sumTo (fun j => sumTo (fun k => acc k (2 * j) + acc k (2 * j + 1)) 4 % 65536) 8

theorem armLongBlk_eq (xs : List Nat) (hu : U16 xs) (b0 it : Nat) (h : it ≤ 127) : armLongBlk xs b0 it =
    sumTo (fun t => sumTo (fun j => w8 (g xs ((b0 + t) * 64 + j)) - 1) 64) it := by
  let f := fun j => w8 (g xs (b0 * (4 * 16) + j)) - 1
  have e : ∀ t j, w8 (g xs ((b0 + t) * (4 * 16) + j)) - 1 = f (t * (4 * 16) + j) := by
    intro t j; simp only [f]; rw [Nat.add_mul, Nat.add_assoc]
  have h2 : ∀ u, w8 u - 1 ≤ 2 := fun u => by
    unfold w8 Arch.Icelake.w8; repeat' (first | omega | split)
  have hacc : ∀ k i, iter (fun x t => armStep x (g xs ((b0 + t) * (4 * 16) + k * 16 + i))) 0 it =
      sumTo (fun t => f (t * (4 * 16) + k * 16 + i)) it := fun k i =>
    iter_eq 256 2 _ _ (fun x t => by
      rw [armStep_eq _ _ (g_u16 hu _), Nat.add_assoc ((b0 + t) * (4 * 16)), e, ← Nat.add_assoc])
      (fun _ => h2 _) it (by omega)
  have hle : ∀ k i, sumTo (fun t => f (t * (4 * 16) + k * 16 + i)) it ≤ 254 := fun k i => by
    have := sumTo_le (fun t => f (t * (4 * 16) + k * 16 + i)) 2 it (fun _ _ => h2 _); omega
  have hw := fun j => widened_le 4 254 _ hle j
  unfold armLongBlk
  simp only [hacc]
  rw [sumTo_congr _ _ 8 (fun j _ => Nat.mod_eq_of_lt (Nat.lt_of_le_of_lt (hw j) (by omega))),
    kblk f 4 it _ (fun _ _ => rfl), ← sum_blocks f (4 * 16) it]
  exact sumTo_congr _ _ it (fun t _ => sumTo_congr _ _ _ (fun j _ => (e t j).symm))

/-- `arm64_utf8_length_from_utf16_bytemask` below 128 units
(src/arm64/arm_convert_utf16_to_utf8.cpp:641-699): below 16 units, the scalar function;
the loop `for (; size - pos >= N; pos += N)`
(src/arm64/arm_convert_utf16_to_utf8.cpp:663) with `armLane` in 8-bit lanes and
`vaddlvq_u8`; `count += pos`, and `armTail8of16` on the units left. -/
def armShort8of16 (xs : List Nat) : Nat :=
  if xs.length < 16 then scal sc8of16 xs else
  let B := xs.length / 16
  sumTo (fun b => sumTo (fun i => armLane (g xs (b * 16 + i))) 16) B + B * 16 + armTail8of16 xs (B * 16)

theorem armShort8of16_eq (xs : List Nat) (hu : U16 xs) : armShort8of16 xs = L (xs.map w8) := by
  unfold armShort8of16
  split
  · exact (scalar_lengths xs).1 hu |>.1
  · simp only
    have hB := div_mul_le xs.length 16
    rw [armTail8of16_eq xs hu _ (by omega) hB (rest_le _ 16 (by decide)),
      scal_drop sc8of16 w8 xs 65536 hu (fun u h => (u16_ok u h).1),
      sumTo_congr _ (fun b => sumTo (fun i => w8 (g xs (b * 16 + i)) - 1) 16) _
        (fun b _ => sumTo_congr _ _ 16 (fun i _ => (arm_lane _ (g_u16 hu _)).1)),
      sum_blocks (fun j => w8 (g xs j) - 1) 16, sumTo_pred _ _ (fun j _ => Replacement.w8_ge _)]
    exact sum_tail w8 xs _ hB

/-- **`utf8_length_from_utf16`** (src/arm64/implementation.cpp:1279-1288), on the units after
the byte swap: from 128 units on (src/arm64/arm_convert_utf16_to_utf8.cpp:648-650),
`arm64_utf8_length_from_utf16_long` (src/arm64/arm_convert_utf16_to_utf8.cpp:608-637): the
loop `while (size - pos >= 64)` (src/arm64/arm_convert_utf16_to_utf8.cpp:616) in chunks of
at most 127 blocks, then `count + pos +` the short function on the fewer than 64 units
left. -/
def arm8of16 (xs : List Nat) : Nat :=
  if xs.length < 128 then armShort8of16 xs else
  let B := xs.length / 64
  chunks 127 (armLongBlk xs) B B 0 0 + B * 64 + armShort8of16 (xs.drop (B * 64))

theorem arm8of16_eq (xs : List Nat) (hu : U16 xs) : arm8of16 xs = L (xs.map w8) := by
  unfold arm8of16
  split
  · exact armShort8of16_eq xs hu
  · simp only
    rw [chunks_eq 127 (by decide) _ (fun b => sumTo (fun j => w8 (g xs (b * 64 + j)) - 1) 64)
        (fun b0 it h => armLongBlk_eq xs hu b0 it h) _ _ _ _ (Nat.le_refl _), Nat.zero_add,
      armShort8of16_eq _ (fun u h => hu u (List.mem_of_mem_drop h))]
    simp only [Nat.zero_add]
    rw [sum_blocks (fun j => w8 (g xs j) - 1) 64, sumTo_pred _ _ (fun j _ => Replacement.w8_ge _)]
    exact sum_tail w8 xs _ (div_mul_le _ _)

end SafetyMargins.LengthsArm
