namespace simdutf {
namespace SIMDUTF_IMPLEMENTATION {
namespace {
namespace utf16 {

using namespace simd;

simdutf_unused simdutf_really_inline simd16<uint16_t> keep_last(size_t n) {
  constexpr size_t N = simd16<uint16_t>::ELEMENTS;
  static_assert(N <= 32, "the table holds two 32-element halves");
  static const uint16_t keep[64] = {
      0,      0,      0,      0,      0,      0,      0,      0,
      0,      0,      0,      0,      0,      0,      0,      0,
      0,      0,      0,      0,      0,      0,      0,      0,
      0,      0,      0,      0,      0,      0,      0,      0,
      0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff,
      0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff,
      0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff,
      0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff};
  return simd16<uint16_t>::load(keep + 32 - N + n);
}

template <endianness big_endian>
simdutf_really_inline size_t utf8_length_from_utf16_bytemask(const char16_t *in,
                                                             size_t size) {
  size_t pos = 0;

  using vector_u16 = simd16<uint16_t>;
  constexpr size_t N = vector_u16::ELEMENTS;

  const auto one = vector_u16::splat(1);

  auto v_count = vector_u16::zero();

  // each char16 yields at least one byte
  size_t count = size / N * N;

  // in a single iteration the increment is 0, 1 or 2, despite we have
  // three additions
  constexpr size_t max_iterations = 65535 / 2;
  size_t iteration = max_iterations;

  for (; pos < size / N * N; pos += N) {
    auto input = vector_u16::load(reinterpret_cast<const uint16_t *>(in + pos));
    if constexpr (!match_system(big_endian)) {
      input = input.swap_bytes();
    }
    // 0xd800 .. 0xdbff - low surrogate
    // 0xdc00 .. 0xdfff - high surrogate
    const auto is_surrogate = ((input & uint16_t(0xf800)) == uint16_t(0xd800));

    // c0 - chars that yield 2- or 3-byte UTF-8 codes
    const auto c0 = min(input & uint16_t(0xff80), one);

    // c1 - chars that yield 3-byte UTF-8 codes (including surrogates)
    const auto c1 = min(input & uint16_t(0xf800), one);

    /*
        Explanation how the counting works.

        In the case of a non-surrogate character we count:
        * always 1 -- see how `count` is initialized above;
        * c0 = 1 if the current char yields 2 or 3 bytes;
        * c1 = 1 if the current char yields 3 bytes.

        Thus, we always have correct count for the current char:
        from 1, 2 or 3 bytes.

        A trickier part is how we count surrogate pairs. Whether
        we encounter a surrogate (low or high), we count it as
        3 chars and then minus 1 (`is_surrogate` is -1 or 0).
        Each surrogate char yields 2. A surrogate pair, that
        is a low surrogate followed by a high one, yields
        the expected 4 bytes.

        It also correctly handles cases when low surrogate is
        processed by the this loop, but high surrogate is counted
        by the scalar procedure. The scalar procedure uses exactly
        the described approach, thanks to that for valid UTF-16
        strings it always count correctly.
    */
    v_count += c0;
    v_count += c1;
    v_count += vector_u16(is_surrogate);

    iteration -= 1;
    if (iteration == 0) {
      count += v_count.sum();
      v_count = vector_u16::zero();
      iteration = max_iterations;
    }
  }

  if (iteration > 0) {
    count += v_count.sum();
  }

  if (pos != size && size >= N) {
    auto input =
        vector_u16::load(reinterpret_cast<const uint16_t *>(in + size - N));
    if constexpr (!match_system(big_endian)) {
      input = input.swap_bytes();
    }
    input = input & keep_last(size - pos);
    const auto is_surrogate = ((input & uint16_t(0xf800)) == uint16_t(0xd800));
    auto tail = min(input & uint16_t(0xff80), one);
    tail += min(input & uint16_t(0xf800), one);
    tail += vector_u16(is_surrogate);
    return count + (size - pos) + tail.sum();
  }

  return count + scalar::utf16::utf8_length_from_utf16<big_endian>(in + pos,
                                                                   size - pos);
}

simdutf_unused simdutf_really_inline uint32_t join_ends(uint32_t bitmask,
                                                        size_t size) {
  return (bitmask & 0xffff) | (((bitmask >> 16) >> (32 - 2 * size)) << 16);
}

template <endianness big_endian, class vec = simd8<uint8_t>>
simdutf_really_inline result
utf8_length_from_utf16_with_replacement_ends(const char16_t *in, size_t size) {
  simd16<uint16_t> input(
      vec::load_ends(reinterpret_cast<const uint8_t *>(in), 2 * size));
  if constexpr (!match_system(big_endian)) {
    input = input.swap_bytes();
  }
  const uint32_t c0 = join_ends(
      ~uint32_t(((input & uint16_t(0xff80)) == uint16_t(0)).to_bitmask()),
      size);
  const uint32_t c1 = join_ends(
      ~uint32_t(((input & uint16_t(0xf800)) == uint16_t(0)).to_bitmask()),
      size);
  const size_t count = size + (count_ones(c0) + count_ones(c1)) / 2;
  const auto is_surrogate = (input & uint16_t(0xf800)) == uint16_t(0xd800);
  if (is_surrogate.to_bitmask() == 0) {
    return {SUCCESS, count};
  }
  const uint32_t is_high = join_ends(
      uint32_t(((input & uint16_t(0xfc00)) == uint16_t(0xd800)).to_bitmask()),
      size);
  const uint32_t is_low = join_ends(
      uint32_t(((input & uint16_t(0xfc00)) == uint16_t(0xdc00)).to_bitmask()),
      size);
  return {SURROGATE, count - count_ones(is_high & (is_low >> 2))};
}

template <endianness big_endian>
simdutf_really_inline result
utf8_length_from_utf16_with_replacement(const char16_t *in, size_t size) {
  using vector_u16 = simd16<uint16_t>;
  constexpr size_t N = vector_u16::ELEMENTS;
  if constexpr (N == 16) {
    if (size >= N / 2 && size < N) {
      return utf8_length_from_utf16_with_replacement_ends<big_endian>(in, size);
    }
  }
  if (size < N) {
    return scalar::utf16::utf8_length_from_utf16_with_replacement<big_endian>(
        in, size);
  } // special case for short inputs
  size_t pos = 0;
  bool any_surrogates = false;

  const auto one = vector_u16::splat(1);

  auto v_count = vector_u16::zero();

  size_t count = size;

  // in a single iteration the increment is 0, 1 or 2
  constexpr size_t max_iterations = 65535 / 2;
  size_t iteration = max_iterations;

  for (; pos + N < size; pos += N) {
    auto input = vector_u16::load(reinterpret_cast<const uint16_t *>(in + pos));
    if constexpr (!match_system(big_endian)) {
      input = input.swap_bytes();
    }
    const auto is_surrogate = ((input & uint16_t(0xf800)) == uint16_t(0xd800));

    // c0 - chars that yield 2- or 3-byte UTF-8 codes
    const auto c0 = min(input & uint16_t(0xff80), one);

    // c1 - chars that yield 3-byte UTF-8 codes (including surrogates)
    const auto c1 = min(input & uint16_t(0xf800), one);

    v_count += c0;
    v_count += c1;
    if (is_surrogate.to_bitmask() != 0) {
      any_surrogates = true;
      auto input_next =
          vector_u16::load(reinterpret_cast<const uint16_t *>(in + pos + 1));
      if constexpr (!match_system(big_endian)) {
        input_next = input_next.swap_bytes();
      }
      const auto is_high = (input & uint16_t(0xfc00)) == uint16_t(0xd800);
      const auto next_is_low =
          (input_next & uint16_t(0xfc00)) == uint16_t(0xdc00);
      v_count += vector_u16(is_high & next_is_low) & uint16_t(0xfffe);
    }

    iteration -= 1;
    if (iteration == 0) {
      count += v_count.sum();
      v_count = vector_u16::zero();
      iteration = max_iterations;
    }
  }
  count += v_count.sum();

  auto input =
      vector_u16::load(reinterpret_cast<const uint16_t *>(in + size - N));
  if constexpr (!match_system(big_endian)) {
    input = input.swap_bytes();
  }
  input = input & keep_last(size - pos);
  auto tail = min(input & uint16_t(0xff80), one);
  tail += min(input & uint16_t(0xf800), one);
  count += tail.sum();
  const auto is_surrogate = ((input & uint16_t(0xf800)) == uint16_t(0xd800));
  if (is_surrogate.to_bitmask() != 0) {
    any_surrogates = true;
    const auto is_high = (input & uint16_t(0xfc00)) == uint16_t(0xd800);
    const auto is_low = (input & uint16_t(0xfc00)) == uint16_t(0xdc00);
    count -= count_ones(uint32_t(is_high.to_bitmask()) &
                        (uint32_t(is_low.to_bitmask()) >> 2));
  }
  return {any_surrogates ? SURROGATE : SUCCESS, count};
}

} // namespace utf16
} // unnamed namespace
} // namespace SIMDUTF_IMPLEMENTATION
} // namespace simdutf
