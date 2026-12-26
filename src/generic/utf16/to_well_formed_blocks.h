namespace simdutf {
namespace SIMDUTF_IMPLEMENTATION {
namespace {
namespace utf16 {

// Text without surrogates is only screened for them, and runs of blocks are
// checked for pairs where there are some, after
// https://github.com/anonrig/rogue-unit
constexpr size_t to_well_formed_min_size = utf16_block;

// Shorter inputs that have surrogates are left to another function.
constexpr size_t to_well_formed_surrogates_min_size = 5 * utf16_block;

template <bool in_place>
simdutf_really_inline void copy_blocks(const char16_t *in, char16_t *out,
                                       size_t blocks) {
  if (!in_place) {
    for (size_t b = 0; b < blocks; b++) {
      utf16_copy_block(in + b * utf16_block, out + b * utf16_block);
    }
  }
}

template <endianness big_endian, bool in_place>
simdutf_really_inline bool copy_if_no_surrogate(const char16_t *in,
                                                char16_t *out) {
  if (!utf16_no_surrogate_in_block<big_endian>(in)) {
    return false;
  }
  copy_blocks<in_place>(in, out, 1);
  return true;
}

// Replaces the lone surrogates of the pairs that end in the blocks, one by one,
// and counts them. Stops where there are many. Returns how many units are done.
template <endianness big_endian, bool copy>
simdutf_really_inline size_t patch_lone_surrogates(const char16_t *in,
                                                   char16_t *out, size_t blocks,
                                                   size_t &count) {
  constexpr size_t max_patched = 4;
  constexpr size_t N = simd16<uint16_t>::ELEMENTS;
  const char16_t replacement = scalar::utf16::replacement<big_endian>();
  const simd16<uint16_t> fc(
      uint16_t(scalar::utf16::swap_if_needed<big_endian>(char16_t(0xfc00))));
  const simd16<uint16_t> high(
      uint16_t(scalar::utf16::swap_if_needed<big_endian>(char16_t(0xd800))));
  const simd16<uint16_t> low(
      uint16_t(scalar::utf16::swap_if_needed<big_endian>(char16_t(0xdc00))));
  for (size_t j = 0; j < blocks * utf16_block; j += 2 * N) {
    const simd16<uint16_t> before_0(in + j - 1);
    const simd16<uint16_t> current_0(in + j);
    const simd16<uint16_t> before_1(in + j + N - 1);
    const simd16<uint16_t> current_1(in + j + N);
    if (copy) {
      current_0.store(reinterpret_cast<uint16_t *>(out + j));
      current_1.store(reinterpret_cast<uint16_t *>(out + j + N));
    }
    const simd16<bool> mismatch_0 =
        ((before_0 & fc) == high) ^ ((current_0 & fc) == low);
    const simd16<bool> mismatch_1 =
        ((before_1 & fc) == high) ^ ((current_1 & fc) == low);
    if ((mismatch_0 | mismatch_1).to_bitmask() == 0) {
      continue;
    }
    uint64_t bits = (uint64_t(uint32_t(mismatch_1.to_bitmask())) << (2 * N)) |
                    uint64_t(uint32_t(mismatch_0.to_bitmask()));
    bits &= UINT64_C(0x5555555555555555);
    const size_t errors = size_t(count_ones(bits));
    if (errors > max_patched ||
        count + errors > max_patched + j / utf16_block) {
      return j;
    }
    while (bits != 0) {
      const size_t k = j + size_t(trailing_zeroes(bits)) / 2;
      const bool low_is_lone =
          scalar::utf16::is_low_surrogate<big_endian>(in[k]);
      *(out + k - (low_is_lone ? 0 : 1)) = replacement;
      bits &= bits - 1;
      count++;
    }
  }
  return blocks * utf16_block;
}

// Writes the blocks with every lone surrogate replaced, without any branch that
// depends on them, and returns whether there were any. Loads the units before
// and after the input. In place, each vector is loaded before the one that
// precedes it is stored, because a load that overlaps a recent store is slow.
template <endianness big_endian>
simdutf_really_inline bool
replace_lone_surrogates(const char16_t *in, char16_t *out, size_t blocks) {
  constexpr size_t N = simd16<uint16_t>::ELEMENTS;
  const simd16<uint16_t> fc(
      uint16_t(scalar::utf16::swap_if_needed<big_endian>(char16_t(0xfc00))));
  const simd16<uint16_t> high(
      uint16_t(scalar::utf16::swap_if_needed<big_endian>(char16_t(0xd800))));
  const simd16<uint16_t> low(
      uint16_t(scalar::utf16::swap_if_needed<big_endian>(char16_t(0xdc00))));
  const uint16_t fffd = scalar::utf16::replacement<big_endian>();
  const simd16<uint16_t> replacement(fffd);
  simd16<bool> any = simd16<bool>(false);
  simd16<uint16_t> before(in - 1);
  simd16<uint16_t> current(in);
  for (size_t j = 0; j < blocks * utf16_block; j += N) {
    const simd16<uint16_t> after(in + j + 1);
    const simd16<uint16_t> masked = current & fc;
    const simd16<bool> is_high = masked == high;
    const simd16<bool> is_low = masked == low;
    const simd16<bool> after_high = (before & fc) == high;
    const simd16<bool> before_low = (after & fc) == low;
    const simd16<bool> lone = (is_low & ~after_high) | (is_high & ~before_low);
    const simd16<uint16_t> fixed = (current & simd16<uint16_t>(~lone)) |
                                   (replacement & simd16<uint16_t>(lone));
    any = any | lone;
    if (j + N < blocks * utf16_block) {
      before = simd16<uint16_t>(in + j + N - 1);
      current = simd16<uint16_t>(in + j + N);
    }
    fixed.store(reinterpret_cast<uint16_t *>(out + j));
  }
  return any.to_bitmask() != 0;
}

template <endianness big_endian>
simdutf_really_inline void replace_lone_high_before(const char16_t *in,
                                                    char16_t *out, size_t i) {
  if (scalar::utf16::is_high_surrogate<big_endian>(in[i - 1]) &&
      !scalar::utf16::is_low_surrogate<big_endian>(in[i])) {
    out[i - 1] = scalar::utf16::replacement<big_endian>();
  }
}

// Replaces the lone surrogates of one block, whether there are few or many, and
// returns the count.
template <endianness big_endian, bool in_place>
simdutf_really_inline size_t patch_block(const char16_t *in, char16_t *out) {
  constexpr size_t max_patched = 8;
  const char16_t replacement = scalar::utf16::replacement<big_endian>();
  uint64_t carry = scalar::utf16::is_high_surrogate<big_endian>(in[-1]);
  uint64_t bits =
      utf16_unpaired_in_block<big_endian>(in, carry) >> (64 - utf16_block);
  const size_t errors = size_t(count_ones(bits));
  if (errors > max_patched) {
    replace_lone_high_before<big_endian>(in - 1, out - 1, 1);
    replace_lone_surrogates<big_endian>(in, out, 1);
    return errors;
  }
  copy_blocks<in_place>(in, out, 1);
  size_t count = 0;
  while (bits != 0) {
    const size_t k = size_t(trailing_zeroes(bits));
    const bool low_is_lone = scalar::utf16::is_low_surrogate<big_endian>(in[k]);
    *(out + k - (low_is_lone ? 0 : 1)) = replacement;
    bits &= bits - 1;
    count++;
  }
  return count;
}

// Continues from i, after a run of blocks that has lone surrogates and that is
// copied already, for as long as there are some in each run. Returns the index
// after the blocks that are done.
template <endianness big_endian, bool in_place>
simdutf_never_inline size_t repair_blocks(const char16_t *in, char16_t *out,
                                          size_t i, size_t end, size_t blocks) {
  constexpr size_t replace_run = 8;
  constexpr size_t patch_run = 16;
  constexpr size_t max_patched_in_block = 2;
  constexpr size_t min_clean = 64;
  constexpr size_t max_backoff = 7;
  size_t backoff = 0;
  size_t skipped = 0;
  size_t count = 0;
  size_t done =
      patch_lone_surrogates<big_endian, false>(in + i, out + i, blocks, count);
  while (true) {
    i += done;
    bool many = done < blocks * utf16_block ||
                (count > blocks && count > max_patched_in_block);
    if (count == 0 && !many) {
      return i;
    }
    bool clean = false;
    if (!many && skipped != 0) {
      skipped--;
    } else {
      if (many) {
        replace_lone_high_before<big_endian>(in, out, i);
      }
      while (many && i + utf16_block <= end) {
        const size_t left = (end - i) / utf16_block;
        blocks = left < replace_run ? left : replace_run;
        many = replace_lone_surrogates<big_endian>(in + i, out + i, blocks);
        i += blocks * utf16_block;
      }
      const size_t start = i;
      while (i + utf16_block <= end &&
             copy_if_no_surrogate<big_endian, in_place>(in + i, out + i)) {
        i += utf16_block;
      }
      if (i != start) {
        replace_lone_high_before<big_endian>(in, out, start);
      }
      clean = i - start >= min_clean;
      skipped = clean ? 0 : backoff;
      backoff = clean ? 0 : (backoff < max_backoff ? 2 * backoff + 1 : backoff);
    }
    const size_t left = (end - i) / utf16_block;
    if (left == 0) {
      return i;
    }
    count = 0;
    if (clean) {
      blocks = 1;
      done = utf16_block;
      count = patch_block<big_endian, in_place>(in + i, out + i);
    } else {
      blocks = left < patch_run ? left : patch_run;
      done = patch_lone_surrogates<big_endian, !in_place>(in + i, out + i,
                                                          blocks, count);
    }
  }
}

// Continues from i, before which there are no surrogates. The size must be at
// least to_well_formed_surrogates_min_size.
template <endianness big_endian, bool in_place>
simdutf_never_inline void to_well_formed_blocks_from(const char16_t *in,
                                                     size_t n, char16_t *out,
                                                     size_t i) {
  constexpr size_t min_run = 2;
  constexpr size_t max_run = 16;
  const char16_t replacement = scalar::utf16::replacement<big_endian>();
  const bool first_is_lone =
      scalar::utf16::is_low_surrogate<big_endian>(in[0]) ||
      (scalar::utf16::is_high_surrogate<big_endian>(in[0]) &&
       !scalar::utf16::is_low_surrogate<big_endian>(in[1]));
  const bool last_is_lone =
      scalar::utf16::is_high_surrogate<big_endian>(in[n - 1]) ||
      (scalar::utf16::is_low_surrogate<big_endian>(in[n - 1]) &&
       !scalar::utf16::is_high_surrogate<big_endian>(in[n - 2]));
  const char16_t first = first_is_lone ? replacement : in[0];
  const char16_t last = last_is_lone ? replacement : in[n - 1];
  const size_t end = n - 1;
  i = i == 0 ? 1 : i;
  size_t run = min_run;
  while (i + utf16_block <= end) {
    const size_t left = (end - i) / utf16_block;
    const size_t blocks = left < run ? left : run;
    const bool paired =
        utf16_all_paired<big_endian, !in_place>(in + i, blocks, out + i);
    run = paired && run * 4 < max_run ? run * 4 : max_run;
    if (!paired) {
      run = min_run;
      i = repair_blocks<big_endian, in_place>(in, out, i, end, blocks);
    } else {
      i += blocks * utf16_block;
    }
    const size_t start = i;
    while (i + utf16_block <= end &&
           copy_if_no_surrogate<big_endian, in_place>(in + i, out + i)) {
      i += utf16_block;
    }
    if (i != start) {
      replace_lone_high_before<big_endian>(in, out, start);
      run = min_run;
    }
  }
  const char16_t *in_last = in + end - utf16_block;
  char16_t *out_last = out + end - utf16_block;
  if (!utf16_all_paired<big_endian>(in_last, 1) ||
      scalar::utf16::is_high_surrogate<big_endian>(in[n - 2]) !=
          scalar::utf16::is_low_surrogate<big_endian>(in[n - 1])) {
    replace_lone_surrogates<big_endian>(in_last, out_last, 1);
  } else {
    copy_blocks<in_place>(in_last, out_last, 1);
  }
  out[0] = first;
  out[n - 1] = last;
}

// The size must be at least to_well_formed_min_size. Returns how many units are
// done: less than the size if the input is short and has surrogates. Then there
// are none in the units that are done.
template <endianness big_endian, bool in_place>
simdutf_really_inline size_t to_well_formed_blocks(const char16_t *in, size_t n,
                                                   char16_t *out) {
  size_t i = 0;
  while (i + utf16_block <= n &&
         copy_if_no_surrogate<big_endian, in_place>(in + i, out + i)) {
    i += utf16_block;
  }
  if (i == n || (i + utf16_block > n &&
                 copy_if_no_surrogate<big_endian, in_place>(
                     in + n - utf16_block, out + n - utf16_block))) {
    return n;
  }
  if (n < to_well_formed_surrogates_min_size) {
    return i;
  }
  to_well_formed_blocks_from<big_endian, in_place>(in, n, out, i);
  return n;
}

} // namespace utf16
} // unnamed namespace
} // namespace SIMDUTF_IMPLEMENTATION
} // namespace simdutf
