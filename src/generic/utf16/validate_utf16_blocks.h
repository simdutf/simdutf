namespace simdutf {
namespace SIMDUTF_IMPLEMENTATION {
namespace {
namespace utf16 {

// Text without surrogates is only screened for them. Where there are some, runs
// of blocks are checked for pairs, after
// https://github.com/anonrig/rogue-unit
constexpr size_t utf16_block = 4 * simd16<uint16_t>::ELEMENTS;

constexpr size_t utf16_blocks_min_size = utf16_block;

// The high byte of a surrogate is in 0xd8..0xdf, which becomes 0..7. The low
// bytes are ignored at the end.
simdutf_really_inline simd8<uint8_t> utf16_probe(const char16_t *input) {
  return simd8<uint8_t>::load(reinterpret_cast<const uint8_t *>(input)) -
         simd8<uint8_t>::splat(0xd8);
}

simdutf_really_inline simd8<uint8_t> utf16_probe_block(const char16_t *input) {
  constexpr size_t N = simd16<uint16_t>::ELEMENTS;
  return utf16_probe(input)
      .min_val(utf16_probe(input + N))
      .min_val(utf16_probe(input + 2 * N).min_val(utf16_probe(input + 3 * N)));
}

template <endianness big_endian>
simdutf_really_inline bool utf16_no_surrogate(const simd8<uint8_t> probe) {
  const simd16<uint16_t> eight(
      uint16_t(scalar::utf16::swap_if_needed<big_endian>(char16_t(0x0800))));
  const simd8<uint8_t> below(eight);
  return !below.saturating_sub(probe).any_bits_set_anywhere();
}

template <endianness big_endian>
simdutf_really_inline bool utf16_no_surrogate_in_block(const char16_t *input) {
  return utf16_no_surrogate<big_endian>(utf16_probe_block(input));
}

template <endianness big_endian>
simdutf_really_inline bool
utf16_no_surrogate_in_2_blocks(const char16_t *input) {
  return utf16_no_surrogate<big_endian>(
      utf16_probe_block(input).min_val(utf16_probe_block(input + utf16_block)));
}

template <endianness big_endian>
simdutf_really_inline simd8<uint8_t> utf16_high_bytes(const char16_t *input) {
  const simd16<uint16_t> a(input);
  const simd16<uint16_t> b(input + simd16<uint16_t>::ELEMENTS);
  if (!match_system(big_endian)) {
    return simd16<uint16_t>::pack(a & uint16_t(0xff), b & uint16_t(0xff));
  }
  return simd16<uint16_t>::pack(a.template shr<8>(), b.template shr<8>());
}

// Loads the whole block before the first store, because a load that follows a
// store to an address with the same low bits is slow.
simdutf_really_inline void utf16_copy_block(const char16_t *in, char16_t *out) {
  constexpr size_t N = simd16<uint16_t>::ELEMENTS;
  const simd16<uint16_t> v0(in);
  const simd16<uint16_t> v1(in + N);
  const simd16<uint16_t> v2(in + 2 * N);
  const simd16<uint16_t> v3(in + 3 * N);
  v0.store(reinterpret_cast<uint16_t *>(out));
  v1.store(reinterpret_cast<uint16_t *>(out + N));
  v2.store(reinterpret_cast<uint16_t *>(out + 2 * N));
  v3.store(reinterpret_cast<uint16_t *>(out + 3 * N));
}

template <endianness big_endian, bool copy>
simdutf_really_inline bool utf16_all_paired_packed(const char16_t *input,
                                                   size_t blocks,
                                                   char16_t *output) {
  constexpr size_t N = simd16<uint16_t>::ELEMENTS;
  simd8<bool> previous =
      simd8<bool>(scalar::utf16::is_high_surrogate<big_endian>(input[-1]));
  simd8<bool> mismatch = simd8<bool>(false);
  for (size_t b = 0; b < blocks; b++, input += utf16_block) {
    for (size_t j = 0; j < utf16_block; j += 2 * N) {
      const simd8<uint8_t> top =
          utf16_high_bytes<big_endian>(input + j) & uint8_t(0xfc);
      const simd8<bool> high = top == uint8_t(0xd8);
      const simd8<bool> low = top == uint8_t(0xdc);
      mismatch = mismatch | (high.template prev<1>(previous) ^ low);
      previous = high;
    }
    if (copy) {
      utf16_copy_block(input, output + b * utf16_block);
    }
  }
  return mismatch.to_bitmask() == 0;
}

// Whether every unit is a low surrogate if and only if the one before it is a
// high surrogate. Loads the unit before the input.
template <endianness big_endian, bool copy = false>
simdutf_really_inline bool utf16_all_paired(const char16_t *input,
                                            size_t blocks,
                                            char16_t *output = nullptr) {
  constexpr size_t N = simd16<uint16_t>::ELEMENTS;
  if (N == 8) {
    return utf16_all_paired_packed<big_endian, copy>(input, blocks, output);
  }
  const simd16<uint16_t> fc(
      uint16_t(scalar::utf16::swap_if_needed<big_endian>(char16_t(0xfc00))));
  const simd16<uint16_t> high(
      uint16_t(scalar::utf16::swap_if_needed<big_endian>(char16_t(0xd800))));
  const simd16<uint16_t> low(
      uint16_t(scalar::utf16::swap_if_needed<big_endian>(char16_t(0xdc00))));
  simd16<bool> mismatch = simd16<bool>(false);
  for (size_t b = 0; b < blocks; b++, input += utf16_block) {
    for (size_t j = 0; j < utf16_block; j += N) {
      const simd16<uint16_t> before(input + j - 1);
      const simd16<uint16_t> current(input + j);
      mismatch = mismatch | (((before & fc) == high) ^ ((current & fc) == low));
    }
    if (copy) {
      utf16_copy_block(input, output + b * utf16_block);
    }
  }
  return mismatch.to_bitmask() == 0;
}

// One bit per unit of the block that is not paired with the one before it. The
// carry is 1 if the unit before the block is a high surrogate, and becomes 1 if
// the last one of the block is.
template <endianness big_endian>
simdutf_really_inline uint64_t utf16_unpaired_in_block(const char16_t *input,
                                                       uint64_t &carry) {
  constexpr size_t half = utf16_block / 2;
  const simd8<uint8_t> top0 =
      utf16_high_bytes<big_endian>(input) & uint8_t(0xfc);
  const simd8<uint8_t> top1 =
      utf16_high_bytes<big_endian>(input + half) & uint8_t(0xfc);
  const uint64_t high =
      uint64_t(uint32_t((top0 == uint8_t(0xd8)).to_bitmask())) |
      (uint64_t(uint32_t((top1 == uint8_t(0xd8)).to_bitmask())) << half);
  const uint64_t low =
      uint64_t(uint32_t((top0 == uint8_t(0xdc)).to_bitmask())) |
      (uint64_t(uint32_t((top1 == uint8_t(0xdc)).to_bitmask())) << half);
  const uint64_t expected = (high << 1) | carry;
  carry = high >> (utf16_block - 1);
  return (expected ^ low) << (64 - utf16_block);
}

template <endianness big_endian>
simdutf_never_inline size_t validate_utf16_blocks_from(const char16_t *input,
                                                       size_t size, size_t i) {
  constexpr size_t max_run = 16;
  constexpr size_t max_patience = 32;
  if (size - i <= utf16_block) {
    const size_t last = size - utf16_block;
    uint64_t carry = last != 0 && scalar::utf16::is_high_surrogate<big_endian>(
                                      input[last - 1]);
    if (utf16_unpaired_in_block<big_endian>(input + last, carry) == 0) {
      return size - size_t(carry);
    }
  }
  if (i == 0) {
    uint64_t carry = 0;
    if (size == utf16_block ||
        utf16_unpaired_in_block<big_endian>(input, carry) != 0) {
      return 0;
    }
    i = utf16_block;
  }
  size_t patience = 2;
  while (i + utf16_block <= size) {
    size_t left = (size - i) / utf16_block;
    left = left < patience ? left : patience;
    while (left != 0) {
      const size_t run = left < max_run ? left : max_run;
      if (!utf16_all_paired<big_endian>(input + i, run)) {
        while (utf16_all_paired<big_endian>(input + i, 1)) {
          i += utf16_block;
        }
        return i - scalar::utf16::is_high_surrogate<big_endian>(input[i - 1]);
      }
      i += run * utf16_block;
      left -= run;
    }
    const size_t start = i;
    if (i + utf16_block <= size &&
        utf16_no_surrogate_in_block<big_endian>(input + i)) {
      if (scalar::utf16::is_high_surrogate<big_endian>(input[i - 1])) {
        return i - 1;
      }
      i += utf16_block;
      while (i + 2 * utf16_block <= size &&
             utf16_no_surrogate_in_2_blocks<big_endian>(input + i)) {
        i += 2 * utf16_block;
      }
    }
    patience = i - start < 2 * utf16_block ? patience * 4 : 2;
    patience = patience < max_patience ? patience : max_patience;
  }
  if (i < size &&
      !utf16_all_paired<big_endian>(input + size - utf16_block, 1)) {
    return i - scalar::utf16::is_high_surrogate<big_endian>(input[i - 1]);
  }
  return size - scalar::utf16::is_high_surrogate<big_endian>(input[size - 1]);
}

// Returns size if the input is valid. Otherwise, returns the length of a valid
// prefix that ends at most a block before the first error, or that may be empty
// if the size is utf16_block. The size must be at least utf16_blocks_min_size.
template <endianness big_endian>
simdutf_really_inline size_t validate_utf16_blocks(const char16_t *input,
                                                   size_t size) {
  size_t i = 0;
  if (size >= 8 * utf16_block &&
      utf16_no_surrogate_in_2_blocks<big_endian>(input)) {
    const size_t misalignment = reinterpret_cast<uintptr_t>(input) % 64;
    i = 2 * utf16_block - misalignment / sizeof(char16_t);
  }
  while (i + 2 * utf16_block <= size) {
    if (!utf16_no_surrogate_in_2_blocks<big_endian>(input + i)) {
      return validate_utf16_blocks_from<big_endian>(input, size, i);
    }
    i += 2 * utf16_block;
  }
  if (i + utf16_block <= size &&
      utf16_no_surrogate_in_block<big_endian>(input + i)) {
    i += utf16_block;
  }
  if (i == size ||
      (i + utf16_block > size &&
       utf16_no_surrogate_in_block<big_endian>(input + size - utf16_block))) {
    return size;
  }
  return validate_utf16_blocks_from<big_endian>(input, size, i);
}

} // namespace utf16
} // unnamed namespace
} // namespace SIMDUTF_IMPLEMENTATION
} // namespace simdutf
