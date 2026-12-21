namespace simdutf {
namespace SIMDUTF_IMPLEMENTATION {
namespace {
namespace utf16 {

// Blocks screened for surrogates first, after
// https://github.com/anonrig/rogue-unit
template <endianness big_endian>
simdutf_really_inline simd16<bool>
utf16_block_mismatches(const char16_t *input, const simd16<uint16_t> fc,
                       const simd16<uint16_t> lead,
                       const simd16<uint16_t> trail) {
  constexpr size_t N = simd16<uint16_t>::ELEMENTS;
  simd16<bool> err = simd16<bool>(false);
  for (size_t j = 0; j < 4; j++) {
    const simd16<uint16_t> prev(input + j * N - 1);
    const simd16<uint16_t> cur(input + j * N);
    err = err | (((prev & fc) == lead) ^ ((cur & fc) == trail));
  }
  return err;
}

constexpr size_t utf16_blocks_min_size = 8 * simd16<uint16_t>::ELEMENTS + 1;

template <endianness big_endian>
simdutf_never_inline size_t validate_utf16_blocks(const char16_t *input,
                                                  size_t size) {
  constexpr size_t N = simd16<uint16_t>::ELEMENTS;
  constexpr size_t block = 4 * N;
  static_assert(block >= 32, "the head block must reach a 64-byte boundary");
  const simd16<uint16_t> f8(
      uint16_t(scalar::utf16::swap_if_needed<big_endian>(char16_t(0xf800))));
  const simd16<uint16_t> fc(
      uint16_t(scalar::utf16::swap_if_needed<big_endian>(char16_t(0xfc00))));
  const simd16<uint16_t> lead(
      uint16_t(scalar::utf16::swap_if_needed<big_endian>(char16_t(0xd800))));
  const simd16<uint16_t> trail(
      uint16_t(scalar::utf16::swap_if_needed<big_endian>(char16_t(0xdc00))));
  if (scalar::utf16::is_low_surrogate<big_endian>(input[0]) ||
      utf16_block_mismatches<big_endian>(input + 1, fc, lead, trail)
              .to_bitmask() != 0) {
    return 0;
  }
  size_t i = 1;
  const size_t misalignment = reinterpret_cast<uintptr_t>(input + 1) % 64;
  if (misalignment % sizeof(char16_t) == 0) {
    i += (64 - misalignment) % 64 / sizeof(char16_t);
  }
  int stay_blocks = 2;
  int stay = 0;
  while (i + block < size) {
    const char16_t *p = input + i;
    if (stay == 0) {
      simd16<bool> surrogates = simd16<bool>(false);
      for (size_t j = 0; j < 4; j++) {
        surrogates = surrogates | ((simd16<uint16_t>(p + j * N) & f8) == lead);
      }
      if (surrogates.to_bitmask() == 0) {
        stay_blocks = 2;
        i += block;
        continue;
      }
      stay = stay_blocks;
      if (stay_blocks < 16) {
        stay_blocks *= 2;
      }
    } else {
      stay--;
    }
    if (utf16_block_mismatches<big_endian>(p, fc, lead, trail).to_bitmask() !=
            0 ||
        (stay == 0 &&
         scalar::utf16::is_high_surrogate<big_endian>(p[block - 1]) !=
             scalar::utf16::is_low_surrogate<big_endian>(p[block]))) {
      break;
    }
    i += block;
  }
  return scalar::utf16::is_high_surrogate<big_endian>(input[i - 1]) ? i - 1 : i;
}

} // namespace utf16
} // unnamed namespace
} // namespace SIMDUTF_IMPLEMENTATION
} // namespace simdutf
