namespace simdutf {
namespace SIMDUTF_IMPLEMENTATION {
namespace {
namespace utf8_validation {

// Short inputs after rogue-unit by Yagiz Nizipli (@anonrig):
// https://github.com/anonrig/rogue-unit
constexpr size_t max_short_length = 256;

simdutf_really_inline uint64_t load64(const uint8_t *p) {
  uint64_t v;
  std::memcpy(&v, p, sizeof(v));
  return v;
}

simdutf_really_inline uint32_t load32(const uint8_t *p) {
  uint32_t v;
  std::memcpy(&v, p, sizeof(v));
  return v;
}

simdutf_really_inline bool is_ascii_under_64(const uint8_t *p, size_t n) {
  constexpr uint64_t high_bits = 0x8080808080808080;
  if (n >= 32) {
    const uint64_t first =
        load64(p) | load64(p + 8) | load64(p + 16) | load64(p + 24);
    const uint64_t last = load64(p + n - 32) | load64(p + n - 24) |
                          load64(p + n - 16) | load64(p + n - 8);
    return ((first | last) & high_bits) == 0;
  }
  if (n >= 16) {
    return ((load64(p) | load64(p + 8) | load64(p + n - 16) |
             load64(p + n - 8)) &
            high_bits) == 0;
  }
  if (n >= 8) {
    return ((load64(p) | load64(p + n - 8)) & high_bits) == 0;
  }
  if (n >= 4) {
    return ((load32(p) | load32(p + n - 4)) & 0x80808080) == 0;
  }
  return ((p[0] | p[n / 2] | p[n - 1]) & 0x80) == 0;
}

simdutf_really_inline __m128i sse_errors(__m128i input, __m128i prev1,
                                         __m128i prev2, __m128i prev3) {
  constexpr char TOO_SHORT = 1 << 0;
  constexpr char TOO_LONG = 1 << 1;
  constexpr char OVERLONG_3 = 1 << 2;
  constexpr char TOO_LARGE = 1 << 3;
  constexpr char SURROGATE = 1 << 4;
  constexpr char OVERLONG_2 = 1 << 5;
  constexpr char TOO_LARGE_1000 = 1 << 6;
  constexpr char OVERLONG_4 = 1 << 6;
  constexpr char TWO_CONTS = char(1 << 7);
  constexpr char CARRY = TOO_SHORT | TOO_LONG | TWO_CONTS;
  constexpr char LARGE = CARRY | TOO_LARGE | TOO_LARGE_1000;
  constexpr char CONT = TOO_LONG | OVERLONG_2 | TWO_CONTS;
  const __m128i byte_1_high = _mm_setr_epi8(
      TOO_LONG, TOO_LONG, TOO_LONG, TOO_LONG, TOO_LONG, TOO_LONG, TOO_LONG,
      TOO_LONG, TWO_CONTS, TWO_CONTS, TWO_CONTS, TWO_CONTS,
      TOO_SHORT | OVERLONG_2, TOO_SHORT, TOO_SHORT | OVERLONG_3 | SURROGATE,
      TOO_SHORT | TOO_LARGE | TOO_LARGE_1000 | OVERLONG_4);
  const __m128i byte_1_low = _mm_setr_epi8(
      CARRY | OVERLONG_3 | OVERLONG_2 | OVERLONG_4, CARRY | OVERLONG_2, CARRY,
      CARRY, CARRY | TOO_LARGE, LARGE, LARGE, LARGE, LARGE, LARGE, LARGE, LARGE,
      LARGE, LARGE | SURROGATE, LARGE, LARGE);
  const __m128i byte_2_high = _mm_setr_epi8(
      TOO_SHORT, TOO_SHORT, TOO_SHORT, TOO_SHORT, TOO_SHORT, TOO_SHORT,
      TOO_SHORT, TOO_SHORT, CONT | OVERLONG_3 | TOO_LARGE_1000 | OVERLONG_4,
      CONT | OVERLONG_3 | TOO_LARGE, CONT | SURROGATE | TOO_LARGE,
      CONT | SURROGATE | TOO_LARGE, TOO_SHORT, TOO_SHORT, TOO_SHORT, TOO_SHORT);
  const __m128i low_nibble = _mm_set1_epi8(0x0f);
  const __m128i special = _mm_and_si128(
      _mm_and_si128(
          _mm_shuffle_epi8(byte_1_high,
                           _mm_and_si128(_mm_srli_epi16(prev1, 4), low_nibble)),
          _mm_shuffle_epi8(byte_1_low, _mm_and_si128(prev1, low_nibble))),
      _mm_shuffle_epi8(byte_2_high,
                       _mm_and_si128(_mm_srli_epi16(input, 4), low_nibble)));
  const __m128i must23 =
      _mm_or_si128(_mm_subs_epu8(prev2, _mm_set1_epi8(0xe0 - 0x80)),
                   _mm_subs_epu8(prev3, _mm_set1_epi8(0xf0 - 0x80)));
  return _mm_xor_si128(_mm_and_si128(must23, _mm_set1_epi8(char(0x80))),
                       special);
}

simdutf_really_inline __m128i sse_load(const uint8_t *p) {
  return _mm_loadu_si128(reinterpret_cast<const __m128i *>(p));
}

simdutf_really_inline __m128i sse_errors_at_start(__m128i input) {
  return sse_errors(input, _mm_slli_si128(input, 1), _mm_slli_si128(input, 2),
                    _mm_slli_si128(input, 3));
}

simdutf_really_inline __m128i sse_errors_at(const uint8_t *p) {
  return sse_errors(sse_load(p), sse_load(p - 1), sse_load(p - 2),
                    sse_load(p - 3));
}

simdutf_really_inline bool sse_is_zero(__m128i v) {
  return _mm_movemask_epi8(_mm_cmpeq_epi8(v, _mm_setzero_si128())) == 0xffff;
}

simdutf_really_inline __m128i sse_incomplete(__m128i last) {
  return _mm_subs_epu8(last, _mm_setr_epi8(-1, -1, -1, -1, -1, -1, -1, -1, -1,
                                           -1, -1, -1, -1, char(0xf0 - 1),
                                           char(0xe0 - 1), char(0xc0 - 1)));
}

simdutf_really_inline simd8<uint8_t> errors_at(const uint8_t *p) {
  const simd8<uint8_t> input(p);
  const simd8<uint8_t> special =
      check_special_cases(input, simd8<uint8_t>(p - 1));
  const simd8<uint8_t> must23 = simd8<uint8_t>(
      must_be_2_3_continuation(simd8<uint8_t>(p - 2), simd8<uint8_t>(p - 3)));
  return (must23 & uint8_t(0x80)) ^ special;
}

simdutf_really_inline bool is_ascii_from_64(const uint8_t *p, size_t n) {
  simd8x64<uint8_t> any(p + n - 64);
  for (size_t i = 0; i + 64 < n; i += 64) {
    any |= simd8x64<uint8_t>(p + i);
  }
  return any.is_ascii();
}

simdutf_really_inline bool validate_under_16(const uint8_t *p, size_t n) {
  uint64_t low;
  uint64_t high = 0;
  if (n > 8) {
    low = load64(p);
    high = load64(p + n - 8) >> (8 * (16 - n));
  } else if (n >= 4) {
    low = load32(p) | (uint64_t(load32(p + n - 4)) << (8 * (n - 4)));
  } else {
    low = p[0] | (uint64_t(p[n / 2]) << (8 * (n / 2))) |
          (uint64_t(p[n - 1]) << (8 * (n - 1)));
  }
  return sse_is_zero(
      sse_errors_at_start(_mm_set_epi64x(int64_t(high), int64_t(low))));
}

simdutf_never_inline bool validate_short_non_ascii(const uint8_t *p, size_t n) {
  constexpr size_t width = sizeof(simd8<uint8_t>);
  constexpr size_t min_wide = width + 3 > 30 ? width + 3 : 30;
  if (n < 16) {
    return validate_under_16(p, n);
  }
  if (n < min_wide) {
    const __m128i last = sse_load(p + n - 16);
    __m128i error =
        _mm_or_si128(sse_errors_at_start(sse_load(p)),
                     _mm_or_si128(_mm_srli_si128(sse_errors_at_start(last), 3),
                                  sse_incomplete(last)));
    if (n >= 30) {
      error = _mm_or_si128(error, sse_errors_at(p + 14));
    }
    return sse_is_zero(error);
  }
  utf8_checker c{};
  c.check_utf8_bytes(simd8<uint8_t>(p), simd8<uint8_t>::splat(0));
  for (size_t i = width; i + width < n; i += width) {
    c.error |= errors_at(p + i);
  }
  c.error |= errors_at(p + n - width);
  c.prev_incomplete = is_incomplete(simd8<uint8_t>(p + n - width));
  c.check_eof();
  return !c.errors();
}

simdutf_never_inline bool validate_short(const uint8_t *p, size_t n) {
  return (n < 64 ? is_ascii_under_64(p, n) : is_ascii_from_64(p, n)) ||
         validate_short_non_ascii(p, n);
}

simdutf_really_inline bool validate_under_64(const char *input, size_t n) {
  const uint8_t *p = reinterpret_cast<const uint8_t *>(input);
  return n == 0 || is_ascii_under_64(p, n) || validate_short_non_ascii(p, n);
}

} // namespace utf8_validation
} // unnamed namespace
} // namespace SIMDUTF_IMPLEMENTATION
} // namespace simdutf
