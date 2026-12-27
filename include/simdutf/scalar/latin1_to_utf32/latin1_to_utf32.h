#ifndef SIMDUTF_LATIN1_TO_UTF32_H
#define SIMDUTF_LATIN1_TO_UTF32_H

#include <cstring>

namespace simdutf {
namespace scalar {
namespace {
namespace latin1_to_utf32 {

template <typename InputPtr>
#if SIMDUTF_CPLUSPLUS20
  requires simdutf::detail::indexes_into_byte_like<InputPtr>
#endif
simdutf_constexpr23 size_t convert(InputPtr data, size_t len,
                                   char32_t *utf32_output) {
  char32_t *start{utf32_output};
  for (size_t i = 0; i < len; i++) {
    *utf32_output++ = uint8_t(data[i]);
  }
  return utf32_output - start;
}

simdutf_really_inline void widen_two(uint16_t word, char32_t *out) {
  uint64_t x = word;
  x = (x | (x << 24)) & 0x000000ff000000ff;
  std::memcpy(out, &x, sizeof(x));
}

simdutf_really_inline void widen_eight(uint64_t word, char32_t *out) {
  const int flip = match_system(endianness::LITTLE) ? 0 : 48;
  widen_two(uint16_t(word >> (0 ^ flip)), out);
  widen_two(uint16_t(word >> (16 ^ flip)), out + 2);
  widen_two(uint16_t(word >> (32 ^ flip)), out + 4);
  widen_two(uint16_t(word >> (48 ^ flip)), out + 6);
}

// Reads all of the input before it writes, since the buffers may overlap.
inline size_t convert_tail(const char *in, size_t len, char32_t *out) {
  if (len >= 16) {
    if (len > 32) {
      return convert(in, len, out);
    }
    uint64_t words[4];
    for (size_t k = 0; k < 4; k++) {
      std::memcpy(&words[k], in + (8 * k < len - 8 ? 8 * k : len - 8), 8);
    }
    for (size_t k = 0; k < 4; k++) {
      widen_eight(words[k], out + (8 * k < len - 8 ? 8 * k : len - 8));
    }
  } else if (len >= 8) {
    uint64_t first, last;
    std::memcpy(&first, in, sizeof(first));
    std::memcpy(&last, in + len - 8, sizeof(last));
    widen_eight(first, out);
    widen_eight(last, out + len - 8);
  } else if (len >= 2) {
    const size_t second = len >= 4 ? 2 : len - 2;
    const size_t third = len >= 6 ? 4 : len - 2;
    uint16_t a, b, c, d;
    std::memcpy(&a, in, 2);
    std::memcpy(&b, in + second, 2);
    std::memcpy(&c, in + third, 2);
    std::memcpy(&d, in + len - 2, 2);
    widen_two(a, out);
    widen_two(b, out + second);
    widen_two(c, out + third);
    widen_two(d, out + len - 2);
  } else if (len == 1) {
    out[0] = char32_t(uint8_t(in[0]));
  }
  return len;
}

} // namespace latin1_to_utf32
} // unnamed namespace
} // namespace scalar
} // namespace simdutf

#endif
