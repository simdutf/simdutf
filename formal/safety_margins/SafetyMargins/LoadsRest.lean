import SafetyMargins.LoadsAll
import SafetyMargins.RvvExact
import SafetyMargins.ReplacementRest

/-!
# The input loads not covered by `Loads.lean`, `LoadsAll.lean` and `Utf16Fix.lean`

Every read below is shown to lie in `[0, n)` for every input length `n`,
from a transcription of the loop tests and guards of the C++ (cited next to
each definition). Four groups:

1. **rvv** (`RLoop`, `rvv_all`, `rload_in`). Every rvv loop of src/rvv/
   (base64 excluded; `utf16fix` is `Utf16Fix.rvv_inBounds`) keeps the
   invariant `cursor + remaining + T = n`, where `T` is the look-ahead the
   loop holds back (`T = 3` in the UTF-8 decoder and the UTF-8 validator, 0
   elsewhere), and draws `vl` with `1 ≤ vl ≤ remaining` (`RvvExact.vlOf`).
   Each read is one of: the `vl` lanes of the `vle` load (`blk`); `src[vl + k]`
   with `k < T` (`ahead`); an index below `vl` reported by `vfirst` or
   `vl - 1` after `src += vl` (`inblk`); `src[k]` in a scalar `while (n)`
   tail after a guard `k < n` (`atRem`). The reparse step of the UTF-8
   decoder and the backward scan of `rvv_count_valid_utf8` are
   `rvv_reparse_in` and `rvv_count_back_in`.
2. **Backward scans** (`walk_errors`, `walk_counts`, `rewind_convert_in`).
   `rewind_and_validate_with_errors`, `rewind_and_validate_with_counts`, the
   rvv validator and `rewind_and_convert_with_errors` step back from a
   cursor `c` over continuation bytes. They stay at or after the start of the
   input because the first byte of the input is checked to be a leading byte
   (or because the scan is bounded by `prior_bytes = c`), not because of
   their step bounds.
3. **Validators.** `buf_block_reader` (`reader_*`), `tail_is_ascii`
   (`tailLoads_in`), `remainder_is_ascii`, `check_remainder`
   (`check_remainder_in`), the fixed-test loops of the generic, arm64, lsx,
   lasx and icelake validators as `LoadsAll.Loop`s (`validators_fit`), and
   the AVX-512 masked heads and tails (`ice_*`): a masked lane is accessed
   only when its mask bit is set, so only the set lanes count.
4. **Replacement drivers** (`msubC_spec`, `culCalls_in`, `rec_in`,
   `tr_calls_in`, `chunk_in`, `crs_read_in`, `latin1_safe_in`): the reads of
   `maximal_subpart` (transcribed), the ranges handed to callees by
   `transcode_utf8_to_utf16_with_replacement`, `convert_using_locations`
   (for **every** list of recorded offsets, including the user-supplied
   `utf8_to_utf16_result` of the public overload), the recording loop of
   `locate_utf8_errors`, the UTF-16 → UTF-8 `_safe`
   drivers (`buf[read_len - 1]`) and the scalar `convert_with_replacement_safe`
   (`data[input_count]`, `data[input_count + 1]`).

What is read from the C++: the transcriptions (loop tests, guards, offsets);
that a callee handed `(ptr, len)` reads only `[ptr, ptr + len)` (each callee
is covered here, in `LoadsAll`, or is a scalar loop whose reads are guarded
as `guarded_read` states); RVV semantics (`vsetvl` returns
`1 ≤ vl ≤ AVL`; a unit-stride load of `vl` elements touches `vl` elements);
AVX-512 masked loads suppress faults on masked-off lanes; the vector
validators return `input_count = length` on success (src/generic/utf8/validate_utf8_with_counts.h:86).

Skipped: the Ice Lake UTF-8 decoders (another file); the Ice Lake
`validate_utf16be*` loops are listed with their LE twins (same tests, a byte
shift on the loaded value). Result: no read outside the input was found.
-/

namespace SafetyMargins.LoadsRest
open SafetyMargins SafetyMargins.LoadsAll

/-! ## 1. rvv -/

/-- One read of an rvv loop iteration, relative to the cursor. -/
inductive RLd where
  /-- `vle*(src, vl)`: lanes `0 .. vl - 1`. -/
  | blk
  /-- `src[vl + k]`, look-ahead. -/
  | ahead (k : Nat)
  /-- One index below `vl` (`vfirst` result, `src[0]`, `src[-1]` after `src += vl`). -/
  | inblk
  /-- `src[k]` inside a scalar `while (n)` after a guard `k < n`. -/
  | atRem (k : Nat)
deriving Repr, DecidableEq

/-- `j` is an index read by `d`, with `vl` lanes and `r` units remaining. -/
def RLd.Reads : RLd → Nat → Nat → Nat → Prop
  | .blk, vl, _, j => j < vl
  | .ahead k, vl, _, j => j = vl + k
  | .inblk, vl, _, j => j < vl
  | .atRem k, _, r, j => j = k ∧ k < r

def RLd.ok (T : Nat) : RLd → Bool
  | .ahead k => decide (k < T)
  | _ => true

/-- An rvv loop: the held-back look-ahead `T` and the reads of one iteration. -/
structure RLoop where
  T : Nat
  loads : List RLd
deriving Repr

def RLoop.ok (l : RLoop) : Bool := l.loads.all (RLd.ok l.T)

/-- **Every read of an rvv iteration is inside the input**: with
`cursor + remaining + T = n` and `vl ≤ remaining`. -/
theorem rload_in (l : RLoop) (hl : l.ok = true) (n i r vl j : Nat)
    (hinv : i + r + l.T = n) (hvl : vl ≤ r) (d : RLd) (hd : d ∈ l.loads)
    (hj : d.Reads vl r j) : i + j < n := by
  have hok := (List.all_eq_true.mp hl) d hd
  cases d with
  | blk => simp only [RLd.Reads] at hj; omega
  | ahead k => simp only [RLd.Reads] at hj; simp [RLd.ok] at hok; omega
  | inblk => simp only [RLd.Reads] at hj; omega
  | atRem k => simp only [RLd.Reads] at hj; omega

/-- The invariant is kept by an advance of `a ≤ remaining` (`len -= vl, src += vl`,
and the `vl - 1` / `+ 1` adjustments of UTF-16 → UTF-32, which advance at most
the `vl` of the iteration). -/
theorem rinv_step (n i r T a : Nat) (h : i + r + T = n) (ha : a ≤ r) :
    (i + a) + (r - a) + T = n := by omega

/-- `vl = vsetvl(remaining)` as `RvvExact` models it (`vlOf`) satisfies the
hypothesis of `rload_in`. -/
theorem rvv_vl (pick : Nat → Nat) (r : Nat) : RvvExact.vlOf pick r ≤ r := RvvExact.vlOf_le pick r

/-- Copies and widenings: src/rvv/rvv_latin1_to.inl.cpp:5-7 (Latin-1 → UTF-8),
:38-40, :49-51, :64-66 (Latin-1 → UTF-16/32); src/rvv/rvv_utf16_to.inl.cpp:6-8,
:51-53, :62-64; src/rvv/rvv_utf32_to.inl.cpp:11-13, :205-207, :277-279;
src/rvv/rvv_length_from.inl.cpp:5-7, :39-41, :87-89, :101-103, :145-147,
:162-164, :178-180; src/rvv/rvv_find.cpp:7-9, :24-26;
src/rvv/rvv_validate.inl.cpp:11-13 (in chunks, :8-15), :28-30, :43-45, :242-244, :261-263. Each loop
`for (...; len > 0; len -= vl, src += vl ...)` loads `vl` elements at `src`. -/
def rvv_plain : RLoop := { T := 0, loads := [.blk] }

/-- UTF-16 → UTF-8 (src/rvv/rvv_utf16_to.inl.cpp:82-85, `n = len` at :75), and
the scalar pair loop `while (n)` (:179-180 reads `src[0]`; :189 returns when
`n <= 1`, so `src[1]` at :196 has `1 < n`). -/
def rvv_utf16to8 : RLoop := { T := 0, loads := [.blk, .atRem 0, .atRem 1] }

/-- UTF-32 → UTF-8 (src/rvv/rvv_utf32_to.inl.cpp:45-48, `n = len` at :38); the
scalar `while (n)` at :157-158 reads `src[0]`. -/
def rvv_utf32to8 : RLoop := { T := 0, loads := [.blk, .atRem 0] }

/-- UTF-16 → UTF-32 with errors (src/rvv/rvv_utf16_to.inl.cpp:271-273): `src[0]`
(:291), `vl = vsetvl(vl - 1)` (:298) then `src[idx]` with `idx < vl` (:319) and
`src[vl]` (:327), both below the `vl` of the load; the advance is that new `vl`
plus at most one (:355-363), at most the loaded `vl`. -/
def rvv_utf16to32 : RLoop := { T := 0, loads := [.blk, .inblk] }

/-- UTF-8 → Latin-1 (src/rvv/rvv_utf8_to.inl.cpp:277-280, :343-346): the
`last = src[-1]` of the loop increment is lane `vl - 1` of the block just
loaded. UTF-16 validation (src/rvv/rvv_validate.inl.cpp:177-179): `last = src[-1]`
likewise, and `src[idx - 1]` with `0 < idx < vl` (:189). -/
def rvv_lastlane : RLoop := { T := 0, loads := [.blk, .inblk] }

/-- The UTF-8 decoder (src/rvv/rvv_utf8_to.inl.cpp:49-52, `n = len - tail` with
`tail = 3` at :29-30) reads `src[vl + 0]`, `src[vl + 1]`, `src[vl + 2]`
(:56-58); `rvv_count_valid_utf8` (src/rvv/rvv_validate.inl.cpp:100-102, `n = len - 3`
at :97-98) reads the same three (:104-106). -/
def rvv_utf8 : RLoop := { T := 3, loads := [.blk, .ahead 0, .ahead 1, .ahead 2] }

theorem rvv_all :
    [rvv_plain, rvv_utf16to8, rvv_utf32to8, rvv_utf16to32, rvv_lastlane, rvv_utf8].all
      RLoop.ok = true := by decide

/-- With one unit less held back, the UTF-8 look-ahead would leave the input:
`T = 3` is what `src[vl + 2]` needs. -/
theorem rvv_utf8_tight : ({ rvv_utf8 with T := 2 } : RLoop).ok = false := by decide

/-- The prologue of the UTF-8 decoder and validator
(src/rvv/rvv_utf8_to.inl.cpp:22-23, src/rvv/rvv_validate.inl.cpp:79-80):
`while (idx < len && ...) ++idx` reads `src[idx]` only with `idx < len`, and
`scalar::utf8::validate(src, idx)` reads `[0, idx)` with `idx ≤ len`. -/
theorem rvv_prologue_in (len idx j : Nat) (hidx : idx ≤ len) (hj : j < idx) : j < len := by
  omega

/-- The reparse step of the UTF-8 decoder (src/rvv/rvv_utf8_to.inl.cpp:252-256):
after the loop the cursor is `len - tail` (`n = 0`, `tail = 3`); `while
((src[0] >> 6) == 0b10 && tail < len) --src, ++tail` reads `src[0]` at
`len - tail` with `tail ≤ len` (it reads before testing `tail < len`, and only
reaches `tail = len` after a step from `tail < len`); the scalar tail reads
`[len - tail, len)`. -/
theorem rvv_reparse_in (len tail : Nat) (ht : tail ≤ len)
    (hpos : 0 < tail) : len - tail < len ∧ len - tail + tail = len := by omega

/-! ## 2. Backward scans -/

/-- **`rewind_and_validate_with_errors`** (include/simdutf/scalar/utf8.h:235-255)
and the rvv scan (src/rvv/rvv_validate.inl.cpp:145): read `byte[c - k]` for
`k = 0, 1, ...`, and step again only on a continuation byte. If the first byte
of the input is not a continuation byte (checked at include/simdutf/scalar/utf8.h:238; for
rvv, `scalar::utf8::validate(src, idx)` of the prologue rejects a first
continuation byte), every step `k` reached has `k ≤ c`: the scan never reads
before the input, whatever its step bound (5 there, none for rvv). `byte` is
any function on `Int` indices; nothing is assumed about the bytes before 0. -/
theorem walk_errors (byte : Int → Nat) (cont : Nat → Bool) (h0 : cont (byte 0) = false)
    (c k : Nat) (hreach : ∀ j, j < k → cont (byte ((c : Int) - j)) = true) : k ≤ c := by
  refine Nat.le_of_not_lt fun hk => ?_
  have := hreach c hk
  rw [Int.sub_self] at this
  rw [h0] at this; cases this

/-- **`rewind_and_validate_with_counts`** (include/simdutf/scalar/utf8.h:404-453): when
`buf ≠ start` it steps back first and reads `byte[c - k]`, `k = 1, 2, 3, 4`,
stepping again only on a continuation byte; the first byte is checked at
:407-409. Every step reached has `k ≤ c`. The comment at :423-426 says callers
pass a block boundary at least 64 bytes in; Ice Lake does not
(src/icelake/implementation.cpp:392 sets `count = 64 - misalignment`, which can be 1, 2
or 3, and :405-407 rewinds from it), but this theorem, which needs only `1 ≤ c`,
keeps those reads inside the input. -/
theorem walk_counts (byte : Int → Nat) (cont : Nat → Bool) (h0 : cont (byte 0) = false)
    (c k : Nat) (hc : 1 ≤ c)
    (hreach : ∀ j, 1 ≤ j → j < k → cont (byte ((c : Int) - j)) = true) : k ≤ c := by
  refine Nat.le_of_not_lt fun hk => ?_
  have := hreach c hc hk
  rw [Int.sub_self] at this
  rw [h0] at this; cases this

/-- After the scan, `validate_with_errors(buf, len + extra_len)` /
`validate_with_counts(buf, len + extra_len)` (include/simdutf/scalar/utf8.h:253, :449)
reads `[c - extra, c - extra + (n - c) + extra) = [c - extra, n)`. -/
theorem rewind_validate_range (n c extra : Nat) (hc : c ≤ n) (he : extra ≤ c) :
    c - extra + ((n - c) + extra) = n := by omega

/-- The callers of the rewinds pass `count < length` on an error
(src/generic/utf8_validation/utf8_validator.h:107-113: `count` is the index of a full block, minus
one; :122-128: `count` is the index of the remainder, `< length`, minus one), so
the first read `byte[count]` of `rewind_and_validate_with_errors` is inside. -/
theorem rewind_caller (len idx : Nat) (h : idx < len) : idx - 1 < len := by omega

/-- **`rewind_and_convert_with_errors`**
(include/simdutf/scalar/utf8_to_utf16/utf8_to_utf16.h:305-320) reads `buf[-i]` for
`i ≤ how_far_back = prior_bytes = pos` (:302-305): index `pos - i ≥ 0`; then
`convert_with_errors(buf - i, len + i)` (:336) reads `[pos - i, pos + len)`.
The callers pass `pos < size` and `len = size - pos`
(src/generic/utf8_to_utf16/utf8_to_utf16.h:565-566, :614-615). -/
theorem rewind_convert_in (pos size i : Nat) (hp : pos < size) (hi : i ≤ pos) :
    (pos : Int) - i ≥ 0 ∧ pos - i + ((size - pos) + i) = size := by omega

/-! ## 3. Validators -/

/-- The scalar validators and decoders read `data[pos + i]`, `i < w`, only after
a guard `pos + w <= len` (`next_pos > len` returns:
include/simdutf/scalar/utf8.h:50-54, :63-70, :82-92 and the same in `validate_with_errors`
and `validate_with_counts`; the 16-byte ASCII probe :25-30; the ASCII loop
`if (++pos == len) return` before `data[pos]` at :43-46;
include/simdutf/scalar/utf16_to_utf8/utf16_to_utf8.h:115-118 for its 4-unit probe and :176-185 for
`data[pos + 1]`; include/simdutf/scalar/latin1_to_utf8/latin1_to_utf8.h:124-130, :146). -/
theorem guarded_read (pos w i len : Nat) (h : pos + w ≤ len) (hi : i < w) : pos + i < len := by
  omega

/-- `buf_block_reader<64>` (src/generic/buf_block_reader.h:35-71): the loop
`while (reader.has_full_block())` (`idx < lenminusstep`, :46) with `idx += 64`. -/
def readerEnd (len : Nat) : Nat → Nat → Nat
  | 0, idx => idx
  | f + 1, idx => if idx < len - 64 then readerEnd len f (idx + 64) else idx

/-- A full block lies in the input (`lenminusstep = len - 64` when `len ≥ 64`,
else 0, :36). -/
theorem reader_full (len idx : Nat) (h : idx < len - 64) : idx + 64 ≤ len := by omega

theorem readerEnd_spec (len : Nat) : ∀ f idx, idx ≤ len → len < idx + 64 * f + 64 →
    readerEnd len f idx ≤ len ∧ len - 64 ≤ readerEnd len f idx ∧
      (readerEnd len f idx = len ∨ readerEnd len f idx < len) := by
  intro f
  induction f with
  | zero => intro idx h1 h2; simp [readerEnd]; omega
  | succ f ih =>
    intro idx h1 h2
    unfold readerEnd
    split
    · exact ih (idx + 64) (by omega) (by omega)
    · omega

/-- **The remainder of `buf_block_reader`.** After the full blocks
(`readerEnd` from 0, enough steps), `idx ≤ len` and `len - idx ≤ 64`:
`get_remainder` (:57-66) copies `[idx, len)` into its 64-byte buffer, and
`check_remainder`'s shift `idx - start` with `start = len - 64` is in `[0, 64)`. -/
theorem reader_rem (len : Nat) :
    readerEnd len (len + 1) 0 ≤ len ∧ len - readerEnd len (len + 1) 0 ≤ 64 :=
  let h := readerEnd_spec len (len + 1) 0 (Nat.zero_le _) (by omega)
  ⟨h.1, by omega⟩

/-- `tail_is_ascii(p, n)` (src/generic/ascii_validation.h:15-34): the
`(offset, width)` of every load. The loop `for (i = 0; i + 16 < n; i += 16)`
(:18) loads 8 bytes at `i` and `i + 8`. -/
def tailLoads (n : Nat) : List (Nat × Nat) :=
  if 16 ≤ n then
    ((List.range n).filter (fun i => i % 16 == 0 && decide (i + 16 < n))).flatMap
        (fun i => [(i, 8), (i + 8, 8)]) ++ [(n - 16, 8), (n - 8, 8)]
  else if 8 ≤ n then [(0, 8), (n - 8, 8)]
  else if 4 ≤ n then [(0, 4), (n - 4, 4)]
  else (List.range n).map fun i => (i, 1)

/-- **`tail_is_ascii` reads only its `n` bytes**, for every `n`. -/
theorem tailLoads_in (n : Nat) : ∀ p ∈ tailLoads n, p.1 + p.2 ≤ n := by
  intro p hp
  unfold tailLoads at hp
  split at hp
  · simp only [List.mem_append, List.mem_flatMap, List.mem_filter, List.mem_range,
      Bool.and_eq_true, beq_iff_eq, decide_eq_true_eq, List.mem_cons, List.not_mem_nil,
      or_false] at hp
    rcases hp with ⟨i, ⟨_, _, hi⟩, rfl | rfl⟩ | rfl | rfl <;> simp <;> omega
  split at hp
  · simp at hp; rcases hp with rfl | rfl <;> simp <;> omega
  split at hp
  · simp at hp; rcases hp with rfl | rfl <;> simp <;> omega
  · simp at hp; obtain ⟨i, hi, rfl⟩ := hp; simp; omega

/-- `remainder_is_ascii(buf, len, idx)` (:42-49): one 64-byte load at
`len - 64` when `len ≥ 64`, else `tail_is_ascii(buf + idx, len - idx)`. -/
theorem remainder_in (len idx : Nat) (hidx : idx ≤ len) :
    (64 ≤ len → len - 64 + 64 = len) ∧ (∀ p ∈ tailLoads (len - idx), idx + p.1 + p.2 ≤ len) := by
  refine ⟨fun h => by omega, fun p hp => ?_⟩
  have := tailLoads_in _ p hp; omega

/-- `check_remainder` (src/generic/utf8_validation/utf8_validator.h:14-40), with the
register width `W` (16 or 32 bytes): when `length ≥ 64 + W` it loads 64
bytes at `length - 64` and `W` bytes at `length - 64 - W` (:22-30); otherwise,
when `idx ≠ length`, it copies `[idx, length)` into a 64-byte buffer (:35-36),
which fits by `reader_rem`. -/
theorem check_remainder_in (len idx W : Nat) (hidx : idx ≤ len) (hrem : len - idx ≤ 64) :
    (64 + W ≤ len → len - 64 + 64 ≤ len ∧ len - 64 - W + W ≤ len - 64 ∧ len - 64 ≤ idx) ∧
    (idx + (len - idx) = len ∧ len - idx ≤ 64) := by omega

/-! ### Fixed-test validator loops, as `LoadsAll.Loop` -/

/-- Full blocks of `generic_validate_utf8`, `_with_errors`, `_with_counts` and
`generic_validate_ascii*` (src/generic/utf8_validation/utf8_validator.h:50-55, :103-104;
src/generic/utf8/validate_utf8_with_counts.h:52-53;
src/generic/ascii_validation.h:103-104, :132-133; src/arm64/arm_validate_utf8_with_counts.cpp:60,
whose remainder is `get_remainder` at :85-86): `has_full_block` is
`idx < len - 64` (src/generic/buf_block_reader.h:46), at least 65 bytes. -/
def v_blocks : Loop := { B := 64, m := 0, strict := true, loads := [(0, 64)] }

/-- `validate_utf16_with_errors` (src/generic/validate_utf16.h:196-201, loop
`input + N <= end`): two registers of `N / 2` units, `N` = 16 (westmere,
arm64, ppc64, lsx) or 32 (haswell, lasx). -/
def v_utf16_16 : Loop := { B := 16, m := 0, strict := false, loads := [(0, 8), (8, 8)] }
def v_utf16_32 : Loop := { B := 32, m := 0, strict := false, loads := [(0, 16), (16, 16)] }

/-- The ASCII skip of `generic_validate_utf8`
(src/generic/utf8_validation/utf8_validator.h:59-67, `block_index() + 128 < length`):
two blocks at once. -/
def v_pairs : Loop := { B := 128, m := 0, strict := true, loads := [(0, 64), (64, 64)] }

/-- `validate_utf16_as_ascii` (src/generic/validate_utf16.h:289-291):
`pos < size / 32 * 32`, so 32 units remain (`as_ascii_test`); 32 units loaded.
The tail (:302) is the scalar `validate_as_ascii` on the rest. -/
def v_utf16_ascii : Loop := { B := 32, m := 0, strict := false, loads := [(0, 32)] }

theorem as_ascii_test (pos size : Nat) (hm : pos % 32 = 0) (h : pos < size / 32 * 32) :
    pos + 32 ≤ size := by omega

/-- `validate_utf16_blocks`, haswell and westmere (src/haswell/implementation.cpp:295,
src/westmere/implementation.cpp:285), src/generic/utf16/validate_utf16_blocks.h:148-233,
with blocks of `4 N` units, `N` = 16 or 8 units per register. Screening loads two
blocks (:213, :218, :191) or one (:224, :185) at the cursor. `utf16_unpaired_in_block`
loads the same registers as the latter, at `size - B` (:152-156) and at 0 (:163). -/
def v_utf16_screen2 (N : Nat) : Loop :=
  { B := 8 * N, m := 0, strict := false, loads := (List.range 8).map fun j => (j * N, N) }
def v_utf16_screen1 (N : Nat) : Loop :=
  { B := 4 * N, m := 0, strict := false, loads := (List.range 4).map fun j => (j * N, N) }

/-- One block of `utf16_all_paired` (src/generic/utf16/validate_utf16_blocks.h:114-115):
the registers at `j N` and at `j N - 1`. The cursor is at least 1. -/
def v_utf16_paired (N : Nat) : Loop :=
  { B := 4 * N, m := 0, strict := false,
    loads := (List.range 4).map (fun j => (j * N, N)) ++
      (List.range 3).map (fun j => ((j + 1) * N - 1, N)),
    back := [(1, N)], start := 1 }

/-- Cursors of src/generic/utf16/validate_utf16_blocks.h, `B` = 64 or 32 units per block.
* The first block of pairs is at 0, for `size > B` (:162-163); the next cursor is `B`.
* The aligned start is in `[1, 2 B]`, for `size >= 8 B` (:212-215).
* Block `k` of a run of at most `(size - i) / B` blocks fits (:170-174).
* The last block is at `size - B`, at least 1 (:198-199), as `B <= i < size`.
* The block of `utf16_unpaired_in_block` is at `size - B`, for `size >= B` (:152-156). -/
theorem utf16_blocks_cursors (B size off i k : Nat) (hB : B = 64 ∨ B = 32) (ho : off < 64) :
    (B ≤ size → size ≠ B → 0 + B ≤ size ∧ 1 ≤ B ∧ B ≤ size) ∧
    (8 * B ≤ size → 1 ≤ 2 * B - off / 2 ∧ 2 * B - off / 2 ≤ size) ∧
    (i ≤ size → k < (size - i) / B → i + k * B + B ≤ size) ∧
    (B ≤ i → i < size → 1 ≤ size - B ∧ size - B + B ≤ size) ∧
    (B ≤ size → size - B + B ≤ size) := by
  rcases hB with rfl | rfl <;> omega

/-- `utf32::validate` and `validate_with_errors` (src/generic/validate_utf32.h),
one register of `N` = 4 or 8 units: the loop `end - input >= 256` (:31-32), the
loop `input + N < end` (:48), the first vector, for `size > N` (:88-90, :105), the
loop `end - input > 4 N` (:120-124) and the loop `end - input > N` (:139-140). -/
def v_utf32_4 : Loop := { B := 4, m := 0, strict := true, loads := [(0, 4)] }
def v_utf32_8 : Loop := { B := 8, m := 0, strict := true, loads := [(0, 8)] }
def v_utf32_4x4 : Loop :=
  { B := 16, m := 0, strict := true, loads := [(0, 4), (4, 4), (8, 4), (12, 4)] }
def v_utf32_4x8 : Loop :=
  { B := 32, m := 0, strict := true, loads := [(0, 8), (8, 8), (16, 8), (24, 8)] }

/-- A chunk of `c` units (256, 32, 16 or 4) loaded `W` at a time, `W ∣ c`. -/
def v_chunk (c W : Nat) : Loop :=
  { B := c, m := 0, strict := false, loads := (List.range (c / W)).map fun i => (i * W, W) }

/-- arm64: src/arm64/arm_validate_utf16.cpp. `arm_validate_utf16_blocks` runs on
`[input, end)`: 128 units under `limit - input >= 128` (:147, :152: registers of 8
units at 0, 8, ..., 120), then `run` blocks of 64, `run <= left` and
`left <= (limit - input) / 128 * 2` (:158, :161), one block at a time after a failure
(:164, which stops inside the run), and 64 under `>= 64` (:176).
`arm_validate_utf16_last_64` (:124), called with `size >= 64` (:195, :263), loads the last 64
units, and `input[-1]` only when `end - 64 != start`. Then :203 and :235
(`end - input >= 16`) and :271 (`end - input > 16`), two registers of 8 units. -/
def v_arm_utf16 : Loop := { B := 16, m := 0, strict := false, loads := [(0, 8), (8, 8)] }
def v_arm_utf16_err : Loop := { B := 16, m := 0, strict := true, loads := [(0, 8), (8, 8)] }

/-- `arm_validate_utf16_last_block` (:2-20), called with `size >= 16` (:224,
:292): two registers at `end - 16`, and `input[-1]` only when
`end - 16 != start`. -/
theorem arm_last_block (size : Nat) (h : 16 ≤ size) :
    size - 16 + 16 = size ∧ (size - 16 ≠ 0 → size - 16 - 1 < size) := by omega

/-- `arm_validate_utf16_last_64`: 64 units at `end - 64`. -/
theorem arm_last_64 (size : Nat) (h : 64 ≤ size) :
    size - 64 + 64 = size ∧ (size - 64 ≠ 0 → size - 64 - 1 < size) := by omega

/-- `arm_validate_utf16_as_ascii` (src/arm64/arm_validate_utf16.cpp:235-237) is
`v_arm_utf16` too; its tail is the scalar `validate_as_ascii` on the rest. -/
theorem arm_as_ascii_same : v_arm_utf16.loads = [(0, 8), (8, 8)] := rfl

/-- src/arm64/arm_validate_utf32le.cpp:31-32 and :97-98 (`end - input >= 4`);
chunks of 256 (:17-20), 16 (:84-85) and 32 units (:91-92), `v_chunk`. -/
def v_arm_utf32 : Loop := { B := 4, m := 0, strict := false, loads := [(0, 4)] }

/-- src/lsx/lsx_validate_utf32le.cpp:10-11 and :47-48 (`input + 4 < end`). -/
def v_lsx_utf32 : Loop := { B := 4, m := 0, strict := true, loads := [(0, 4)] }

/-- src/lasx/lasx_validate_utf32le.cpp:18-19 and :64-65 (`input + 8 < end`); the
alignment heads :5-6 and :47-48 (`input < end`) read one unit. -/
def v_lasx_utf32 : Loop := { B := 8, m := 0, strict := true, loads := [(0, 8)] }
def v_lasx_head : Loop := { B := 1, m := 0, strict := false, loads := [(0, 1)] }

/-- Ice Lake, unmasked loads. ASCII: src/icelake/icelake_ascii_validation.inl.cpp:27-35
(`end - buf >= 256`) and :37-38 (`>= 64`); src/icelake/implementation.cpp:504-508 and
:515-516 (same tests, `_with_errors`). -/
def v_ice_256 : Loop :=
  { B := 256, m := 0, strict := false, loads := [(0, 64), (64, 64), (128, 64), (192, 64)] }
def v_ice_64 : Loop := { B := 64, m := 0, strict := false, loads := [(0, 64)] }

/-- UTF-8, `find_error_short` and `find_error_block`
(src/icelake/icelake_utf8_validation.inl.cpp:205-206 with `i + 64 <= len`, :224-228 with
`len >= 256`, :288-289 and :296-299 with `end - input >= 64`; the rest is
`ice_fast`); `validate_utf8_with_counts`, src/icelake/implementation.cpp:395-396
(`end - ptr >= 64`), and its ASCII skip,
:419-420 (`end - q >= 64`),
:423-427 (`end - q >= 256`), :435-436 (`end - q >= 64`). These are `v_ice_64`
and `v_ice_256`. UTF-16 (units): src/icelake/icelake_utf16_validation.inl.cpp:109, :112, :123,
:81, :93 (`end - buf >= 64`, loads at 0 and 32, :49-50) and the runs of :62-79, at most
`(end - buf) / 128` steps (`ice16_run`); src/icelake/implementation.cpp:556-557, :601-602,
:655-656, :726-727, :794-795, :875-876
(`end - buf >= 32`). -/
def v_ice16_64 : Loop := { B := 64, m := 0, strict := false, loads := [(0, 32), (32, 32)] }
def v_ice16_32 : Loop := { B := 32, m := 0, strict := false, loads := [(0, 32)] }

/-- Runs of steps of 128 units (src/icelake/icelake_utf16_validation.inl.cpp:63-79), with
`rem` units left at `buf` and `left` steps to do. The first `left` fits (:63-64). In a run
of `steps ≤ left` steps (:66), the two blocks of step `k` fit (:69-72), and what is left
to do still fits after the run (:77-78). -/
theorem ice16_run (rem left patience steps k : Nat) :
    min (rem / 128) patience * 128 ≤ rem ∧
    (left * 128 ≤ rem → steps ≤ left →
      (k < steps → k * 128 + 64 ≤ rem ∧ k * 128 + 64 + 64 ≤ rem) ∧
      (left - steps) * 128 ≤ rem - steps * 128) := by omega

/-- UTF-32 (units): src/icelake/icelake_utf32_validation.inl.cpp:39-43 (`end - buf >= 64`,
four registers of 16) and :62-63 (`>= 16`); src/icelake/implementation.cpp:996-1000
(`buf + 48 <= end` with `end = buf + len - 16`, :967, so 64 units remain) and
:1014-1015 (`buf <= end`, 16 units), with the first full block :966-973
(`len >= 16`). -/
def v_ice32_64 : Loop :=
  { B := 64, m := 0, strict := false, loads := [(0, 16), (16, 16), (32, 16), (48, 16)] }
def v_ice32_16 : Loop := { B := 16, m := 0, strict := false, loads := [(0, 16)] }

/-- The shifted `end` of src/icelake/implementation.cpp:967: `buf + 48 <= buf0 + len - 16`
is 64 units remaining, `buf <= buf0 + len - 16` is 16. -/
theorem ice32_end (b0 len b : Nat) (h16 : 16 ≤ len) :
    (b + 48 ≤ b0 + len - 16 → b + 64 ≤ b0 + len) ∧ (b ≤ b0 + len - 16 → b + 16 ≤ b0 + len) := by
  omega

def validatorLoops : List Loop :=
  [v_blocks, v_pairs, v_utf16_16, v_utf16_32, v_utf16_ascii, v_utf16_screen2 8,
    v_utf16_screen2 16, v_utf16_screen1 8, v_utf16_screen1 16, v_utf16_paired 8,
    v_utf16_paired 16, v_utf32_4,
    v_utf32_8, v_utf32_4x4, v_utf32_4x8, v_chunk 256 4, v_chunk 256 8, v_chunk 128 8,
    v_chunk 64 8, v_chunk 32 4, v_chunk 16 4, v_arm_utf16,
    v_arm_utf16_err, v_arm_utf32, v_lsx_utf32, v_lasx_utf32, v_lasx_head, v_ice_256, v_ice_64,
    v_ice16_64, v_ice16_32, v_ice32_64, v_ice32_16]

/-- **Every load of every fixed-test validator loop fits its loop test.** -/
theorem validators_fit : validatorLoops.all (fun l => l.fits l.N) = true := by decide

theorem validators_reads : ∀ l ∈ validatorLoops, l.Reads l.N := fun l hl =>
  reads_of_fits l l.N ((List.all_eq_true.mp validators_fit) l hl)

/-! ### AVX-512 masked heads and tails (Ice Lake) -/

/-- A masked load at `c` whose set lanes are `lo .. hi - 1` accesses
`[c + lo, c + hi)`; it is inside when `c + hi ≤ n`. -/
theorem masked_in (c lo hi n i : Nat) (h : c + hi ≤ n) (hi' : lo ≤ i ∧ i < hi) : c + i < n := by
  omega

/-- The alignment heads load lanes `0 .. adjustment - 1`:
`64 - misalignment` bytes with `len ≥ 64` (src/icelake/icelake_ascii_validation.inl.cpp:17-22),
`(64 - misalignment) / 2` units with `len ≥ 32` (src/icelake/implementation.cpp:544-548,
:587-592, :638-642, :709-714, :779-783, :858-863), `(64 - misalignment) / 4`
units with `len ≥ 16` (src/icelake/icelake_utf32_validation.inl.cpp:26-31), with
`0 < misalignment < 64`. -/
theorem ice_heads (misal len : Nat) (h1 : 0 < misal) (h2 : misal < 64) :
    (64 ≤ len → 64 - misal ≤ len) ∧ (32 ≤ len → (64 - misal) / 2 ≤ len) ∧
    (16 ≤ len → (64 - misal) / 4 ≤ len) := by omega

/-- `find_error_block` (src/icelake/icelake_utf8_validation.inl.cpp:215-342), the
loads outside its two loops, on the `len` bytes left at `input`:
* the skipped head (:219-223): `len ≥ 256`, one block at `input`, then
  `input += 64 - offset`, `0 < offset < 64`;
* `len ≥ 64`: the block at `input` (:247); `64 < len < 256`: blocks at
  `len - 64`, 64 when `len > 128`, 128 when `len > 192` (:252-260);
* `check_block` (:132-161), with `len > 1024` for the first block or a tail of
  `1 ≤ len < 64` bytes: its masked load at `input + 1` has 64 lanes when
  `len > 64` and `len - 1` otherwise (:151-154). -/
theorem ice_fast (len off : Nat) (h0 : 0 < off) (h1 : off < 64) :
    (256 ≤ len → 64 ≤ len ∧ 64 - off ≤ len) ∧
    (64 < len → len - 64 + 64 = len) ∧ (128 < len → 64 + 64 ≤ len) ∧
    (192 < len → 128 + 64 ≤ len) ∧ (64 < len → 1 + 64 ≤ len) ∧
    (1 ≤ len → 1 + (len - 1) = len) := by omega

/-- The main loop of `find_error_block` loads at `input - 1`, `input - 2` and
`input - 3` and the tail reads those bytes (:291, :302, :308-311, :326-328). The
first step (:281-284) is `64 - align`, or 64 when the block would start less
than 3 bytes after the start: so `input ≥ start + 3`. `pos` is the offset of the
first block from `start`. -/
theorem ice_fast_back (pos align : Nat) (h : align < 64) :
    let step := if pos + (64 - align) < 3 then 64 else 64 - align
    3 ≤ pos + step ∧ step ≤ 64 := by
  simp only; split <;> omega

/-- `validate_utf8_with_counts` head (src/icelake/implementation.cpp:376-381): lanes
`misalignment .. 63` of `aligned = ptr - misalignment`, i.e. bytes
`0 .. 63 - misalignment` of the input (`len ≥ 1024`). -/
theorem ice_counts_head (misal len : Nat) (h2 : misal < 64) (hl : 1024 ≤ len) (i : Nat)
    (hi : misal ≤ i ∧ i < 64) : i - misal < len := by omega

/-- The masked tails load lanes `0 .. end - ptr - 1` with `end - ptr` below the
block (src/icelake/icelake_utf8_validation.inl.cpp:208-210, :237-239, :268-270, :336-338;
src/icelake/implementation.cpp:449-450, :523-525, :564-566,
:610-612, :677-679, :750-752, :823-825, :904-906, :1038-1040;
src/icelake/icelake_ascii_validation.inl.cpp:42-44;
src/icelake/icelake_utf32_validation.inl.cpp:71-73). -/
theorem ice_tail (p e i : Nat) (hp : p ≤ e) (hi : i < e - p) : p + i < e := by omega

/-! ## 4. Replacement drivers -/

/-! ### `maximal_subpart` -/

section
variable (g : Nat → Nat) (n : Nat)

/-- The `while` of `maximal_subpart`
(include/simdutf/scalar/utf8_to_utf16/utf8_to_utf16_with_replacement.h:62-66):
`i <= need && i < n && (ptr[i] & 0xC0) == 0x80`, reading `ptr[i]` only when the
first two hold. Result: final `i` and the indices read. -/
def contRun (need : Nat) : Nat → Nat → Nat × List Nat
  | 0, i => (i, [])
  | f + 1, i =>
    if i ≤ need ∧ i < n then
      if g i &&& 0xC0 = 0x80 then ((contRun need f (i + 1)).1, i :: (contRun need f (i + 1)).2)
      else (i, [i])
    else (i, [])

/-- `need` of :37-57 (0 for the classes that return 1 at once). -/
def mNeed (b : Nat) : Nat := if b < 0xE0 then 1 else if b < 0xF0 then 2 else 3
/-- `lo` of :35-57. -/
def mLo (b : Nat) : Nat := if b = 0xE0 then 0xA0 else if b = 0xF0 then 0x90 else 0x80
/-- `hi` of :36-57. -/
def mHi (b : Nat) : Nat := if b = 0xED then 0x9F else if b = 0xF4 then 0x8F else 0xBF

/-- **`maximal_subpart(ptr, n)`** (:32-68), transcribed: `(result, indices read)`.
`ptr[0]` (:33); `C0`-`C1`, continuation, ASCII and `F5`-`FF` return 1 (:37-38,
:55-56); `n < 2 ||` short-circuits the read of `ptr[1]` (:58-60); then the loop. -/
def msubC : Nat × List Nat :=
  if g 0 < 0xC2 ∨ 0xF5 ≤ g 0 then (1, [0])
  else if n < 2 then (1, [0])
  else if g 1 < mLo (g 0) ∨ mHi (g 0) < g 1 then (1, [0, 1])
  else ((contRun g n (mNeed (g 0)) 3 2).1, 0 :: 1 :: (contRun g n (mNeed (g 0)) 3 2).2)
end

theorem contRun_spec (g : Nat → Nat) (n need : Nat) : ∀ f i, i ≤ n →
    i ≤ (contRun g n need f i).1 ∧ (contRun g n need f i).1 ≤ n ∧
      ∀ j ∈ (contRun g n need f i).2, j < n := by
  intro f
  induction f with
  | zero => intro i h; simp [contRun]; omega
  | succ f ih =>
    intro i h
    unfold contRun
    split
    · split
      · have := ih (i + 1) (by omega)
        refine ⟨by omega, this.2.1, fun j hj => ?_⟩
        simp only [List.mem_cons] at hj
        rcases hj with rfl | hj
        · omega
        · exact this.2.2 j hj
      · refine ⟨Nat.le_refl _, h, fun j hj => ?_⟩
        simp at hj; omega
    · simp; omega

/-- **`maximal_subpart` reads only `ptr[0 .. n - 1]` and returns `1 ≤ skip ≤ n`**,
for every `n ≥ 1` (its precondition, :26) and every byte values. -/
theorem msubC_spec (g : Nat → Nat) (n : Nat) (hn : 1 ≤ n) :
    1 ≤ (msubC g n).1 ∧ (msubC g n).1 ≤ n ∧ ∀ j ∈ (msubC g n).2, j < n := by
  unfold msubC
  split
  · simp; omega
  split
  · simp; omega
  split
  · simp; omega
  · rename_i _ h2 _
    have := contRun_spec g n (mNeed (g 0)) 3 2 (by omega)
    refine ⟨by omega, this.2.1, fun j hj => ?_⟩
    simp only [List.mem_cons] at hj
    rcases hj with rfl | rfl | hj
    · omega
    · omega
    · exact this.2.2 j hj

/-! ### `convert_using_locations`, for every list of offsets -/

/-- The ranges `(start, length)` that `convert_using_locations`
(src/utf8_to_utf16_with_replacement.inl.h:215-244) hands to its callees, for an
arbitrary list of offsets `es` (the C++ caps it at 16, :211-214; the cap does
not matter here) and `sk e`, the result of `maximal_subpart(input + e, length - e)`:
* `err < pos || err >= length` (:219): `transcode(input + pos, length - pos)` (:220-221);
* `err > pos`: `convert_valid_prefix(input + pos, err - pos)` (:223-226);
* `maximal_subpart(input + err, length - err)` (:229-230);
* after the loop, `pos > length` returns (:233-235); else
  `convert_valid_prefix` or `transcode` on `(pos, length - pos)` (:236-244). -/
def culCalls (len : Nat) (sk : Nat → Nat) : List Nat → Nat → List (Nat × Nat)
  | [], pos => if len < pos then [] else [(pos, len - pos)]
  | err :: es, pos =>
    if err < pos ∨ len ≤ err then [(pos, len - pos)]
    else (if pos < err then [(pos, err - pos)] else []) ++ [(err, len - err)] ++
      culCalls len sk es (err + sk err)

/-- **Every range `convert_using_locations` hands out lies in the input, for
every list of recorded offsets**, given that `maximal_subpart` returns
`1 ≤ skip ≤ length - err` (`msubC_spec`). So the public overload taking a
caller-supplied `utf8_to_utf16_result` reads inside the input whatever the
offsets: out-of-order or out-of-range offsets fall to `transcode` on the rest. -/
theorem culCalls_in (len : Nat) (sk : Nat → Nat) (hsk : ∀ e, e < len → sk e ≤ len - e) :
    ∀ es pos, pos ≤ len → ∀ p ∈ culCalls len sk es pos, p.1 + p.2 ≤ len := by
  intro es
  induction es with
  | nil =>
    intro pos hp p hm
    simp only [culCalls] at hm
    split at hm
    · simp at hm
    · simp at hm; subst hm; simp; omega
  | cons err es ih =>
    intro pos hp p hm
    simp only [culCalls] at hm
    split at hm
    · simp at hm; subst hm; simp; omega
    · rename_i h
      simp only [List.mem_append] at hm
      rcases hm with (hm | hm) | hm
      · split at hm
        · simp at hm; subst hm; simp; omega
        · simp at hm
      · simp at hm; subst hm; simp; omega
      · have := hsk err (by omega)
        exact ih _ (by omega) p hm

/-! ### The recording loop and `transcode_utf8_to_utf16_with_replacement` -/

/-- The recording loop, `locate_utf8_errors` (src/utf8_to_utf16_with_replacement.inl.h:254-311),
one iteration at `pos < length`: `next_stretch(input + pos, length - pos)` and
`count_with_replacement` on the `st` bytes it returns (:257-264, `st ≤ length -
pos` by `ReplacementMore.stretch_spec`); the validator on `(pos, length - pos)`
(:268); `count_with_replacement` on the same range (:276-277); unless it
returned, `input_count < length - pos` (:275), and
`maximal_subpart(input + err, length - err)` with `err = pos + input_count <
length` (:288-290); then `pos = err + skip ≤ length` (:298). -/
theorem rec_in (len pos st ic sk : Nat) (hp : pos < len) (hst : st ≤ len - pos)
    (hic : ic < len - pos) (hsk : sk ≤ len - (pos + ic)) :
    pos + st ≤ len ∧ pos + (len - pos) = len ∧ pos + ic < len ∧
      pos + ic + (len - (pos + ic)) = len ∧ pos + ic + sk ≤ len := by omega

/-- `utf8_boundary_before(input + pos, limit)` (:52-67) reads `input[limit]`,
then `input[i - 1]` for `i` from `limit` down to `limit - 2`, while `i > 0`. The
callers pass `limit = remaining - 32` with `remaining >= 256` (:147-149), or
`limit = stretch` with `length > stretch` (:102-103), so every read is below the
bytes left; what it returns is at most `limit`
(`Replacement.boundaryBefore_le`). -/
theorem boundary_in (rem limit i : Nat) (hr : limit < rem) (hi : i ≤ limit) : i < rem := by omega
theorem boundary_limits (rem stretch : Nat) :
    (256 ≤ rem → rem - 32 < rem) ∧ (stretch < rem → stretch < rem) := by omega

/-- `replace_stray_continuations` (:111-123) and the same loop in
`locate_utf8_errors` (:301-310) read `input[pos]` under `pos < length`, and stop
at `pos ≤ length` (`ReplacementMore.stray_le`). -/
theorem stray_in (ys : List Nat) (j : Nat) (hj : j ≤ ReplacementMore.stray ys) : j ≤ ys.length :=
  Nat.le_trans hj (ReplacementMore.stray_le ys)

/-- **The ranges of one iteration of the driver** (:131-194) at `pos < length`,
`rem = length - pos`: the scalar decoder on `(pos, st)`, `st` from
`next_stretch` (:134-137); the bulk kernel on `(pos, window)` with
`window ≤ rem - 32` (:148-151); `utf16_length_from_utf8(input + pos, vb)` with
`vb < window` (:163-166); below 256 bytes, `validate_utf8`,
`convert_valid_prefix` and `validate_utf8_with_counts` on `(pos, rem)`
(:168-173), and `convert_valid_prefix` on `(pos, vb)` with `vb < rem`
(:180-183); `maximal_subpart(input + pos + vb, rem - vb)` (:190). The scalar
decoder that finishes the conversion reads `(pos, rem)` (:159-161, :176-178).
Each next `pos` is at most `length` (`msubC_spec`). -/
theorem tr_calls_in (len pos st window vb sk : Nat) (hp : pos < len) (hst : st ≤ len - pos)
    (hw : window ≤ len - pos - 32) (hvb : vb < window ∨ vb < len - pos)
    (hsk : sk ≤ len - pos - vb) :
    pos + st ≤ len ∧ pos + window ≤ len ∧ pos + vb ≤ len ∧ pos + vb + (len - pos - vb) = len ∧
      pos + (len - pos) = len ∧ pos + vb + sk ≤ len := by omega

/-! ### The loads of the short paths and of the replacement length functions -/

/-- `count_short` (src/generic/utf8/validate_utf8_with_counts.h:27-38) on `n ≥ w`
bytes: a register at `pos` while `pos + w < n`, and the last one at `n - w`. -/
theorem count_short_in (n w pos : Nat) (hw : w ≤ n) : (pos + w < n → pos + w ≤ n) ∧ n - w + w = n := by
  omega

/-- `utf8_length_from_utf16_with_replacement` of the generic code
(src/generic/utf16/utf8_length_from_utf16_bytemask.h:150-231) and of arm64
(src/arm64/arm_convert_utf16_to_utf8.cpp:741-804), `N` units per register: the loop
reads `N` units at `pos` and at `pos + 1` (arm64: unit `pos + N`) under
`pos + N < n`; the last register is at `n - N`; below `N` units and from `N / 2`
on, two loads of `N / 2` units, at 0 and at `n - N / 2`. -/
theorem repl_len_in (n N pos : Nat) :
    (pos + N < n → pos + 1 + N ≤ n) ∧ (N ≤ n → n - N + N = n) ∧
      (N / 2 ≤ n → 0 + N / 2 ≤ n ∧ n - N / 2 + N / 2 = n) := by omega

/-! ### UTF-16 → UTF-8 and Latin-1 → UTF-8 `_safe` drivers -/

/-- One iteration of `convert_utf16_to_utf8_safe` (src/implementation.cpp:1985-2014),
`convert_utf16_to_utf8_safe_with_details` (:2047-2082) and
`convert_latin1_to_utf8_safe` (:2703-2717), on `len` units left:
`read_len = min(len, utf8_len / 3)` (or `/ 2`); continue only when
`read_len > 16`; `buf[read_len - 1]` is read when `read_len < len`
(:1994-1997, :2054-2059); the kernel gets `(buf, rl)` with `rl ≤ read_len`;
then `buf += rl, len -= rl`. On error the details variant reads
`utf8_length_from_utf16(buf, count)` with `count < rl` (:2067-2069). -/
theorem chunk_in (len cap rl cnt : Nat) (h16 : 16 < min len (cap / 3))
    (hrl : rl ≤ min len (cap / 3)) (hcnt : cnt ≤ rl) :
    min len (cap / 3) - 1 < len ∧ rl ≤ len ∧ cnt ≤ len ∧ rl + (len - rl) = len := by
  have := Nat.min_le_left len (cap / 3)
  omega

/-- The same for Latin-1 (`utf8_len >> 1`, src/implementation.cpp:2686). -/
theorem chunk_latin1_in (len cap : Nat) : min len (cap / 2) ≤ len := Nat.min_le_left _ _

/-- **`convert_with_replacement_safe`**
(include/simdutf/scalar/utf16_to_utf8/utf16_to_utf8.h:301-382) reads
`data[pos]` under `pos < len` (:303-305), 4 units when `len - pos >= 4`
(:311-313), and `data[pos + 1]` when `len - pos >= 2` (:353-356). -/
theorem crs_read_in (pos len k : Nat) (hp : pos < len) :
    pos < len ∧ (4 ≤ len - pos → k < 4 → pos + k < len) ∧ (2 ≤ len - pos → pos + 1 < len) := by omega

/-- One iteration of the `_with_replacement_safe` driver
(src/implementation.cpp:2505-2518) at `ic ≤ len`, with
`rl0 = min(len - ic, room / 3) ≥ 16`: it reads `input[ic + rl0 - 1]`, gives the
kernel `(input + ic, rl)` with `rl ≤ rl0`, and goes on at `ic + rl ≤ len`; the
scalar end reads `(input + ic, len - ic)`. -/
theorem repl_safe_step (len ic room rl : Nat) (hic : ic ≤ len)
    (h16 : 16 ≤ min (len - ic) (room / 3)) (hrl : rl ≤ min (len - ic) (room / 3)) :
    ic + min (len - ic) (room / 3) - 1 < len ∧ ic + rl ≤ len ∧ ic + (len - ic) = len := by
  have := Nat.min_le_left (len - ic) (room / 3)
  omega

/-- **`to_utf8_with_replacement`** (src/utf16_short_conversions.h:75-103)
loads 4 units at `position k len` for `4 ≤ len` (`Scalar.position_fits`), and
restarts the scalar conversion on `(in + p, len - p)`. -/
theorem short_repl_in (k len : Nat) (h : 4 ≤ len) :
    Scalar.position k len + 4 ≤ len ∧
      Scalar.position k len + (len - Scalar.position k len) = len := by
  have := Scalar.position_fits k len h
  omega

/-- `scalar::latin1_to_utf8::convert_safe`
(include/simdutf/scalar/latin1_to_utf8/latin1_to_utf8.h:116-162): the 16-byte probe
when `pos + 16 <= len` (:124-130), `data[pos]` under `pos < len` (:122, :146). -/
theorem latin1_safe_in (pos len : Nat) (h : pos + 16 ≤ len) : ∀ i, i < 16 → pos + i < len := by
  intro i hi; omega

/-! ## Non-vacuity -/

/-- `maximal_subpart` on `E2 82` at the end of the input (`n = 2`) reads two
bytes and skips both; on `F0 80` it skips one (`80` is below `lo = 90`). -/
example : msubC (fun i => [0xE2, 0x82].getD i 0) 2 = (2, [0, 1]) ∧
    msubC (fun i => [0xF0, 0x80, 0x80].getD i 0) 3 = (1, [0, 1]) := by decide

/-- Offsets out of order fall back to `transcode` on the rest. -/
example : culCalls 10 (fun _ => 1) [5, 3] 0 = [(0, 5), (5, 5), (6, 4)] := by decide

/-- The reader on 130 bytes stops at 128 (two full blocks, 2 bytes left); on
128 bytes at 64 (one full block, a full 64-byte remainder). -/
example : readerEnd 130 131 0 = 128 ∧ readerEnd 128 129 0 = 64 ∧ readerEnd 0 1 0 = 0 := by decide

end SafetyMargins.LoadsRest
