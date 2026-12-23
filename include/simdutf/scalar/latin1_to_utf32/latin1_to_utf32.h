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

simdutf_really_inline void widen_two(const char *in, char32_t *out) {
  uint16_t word;
  std::memcpy(&word, in, sizeof(word));
  uint64_t x = word;
  x = (x | (x << 24)) & 0x000000ff000000ff;
  std::memcpy(out, &x, sizeof(x));
}

simdutf_really_inline void widen_eight(const char *in, char32_t *out) {
  widen_two(in, out);
  widen_two(in + 2, out + 2);
  widen_two(in + 4, out + 4);
  widen_two(in + 6, out + 6);
}

inline size_t convert_tail(const char *in, size_t len, char32_t *out) {
  if (len >= 16) {
    if (len > 32) {
      return convert(in, len, out);
    }
    for (size_t k = 0; k < 4; k++) {
      const size_t i = 8 * k < len - 8 ? 8 * k : len - 8;
      widen_eight(in + i, out + i);
    }
  } else if (len >= 8) {
    widen_eight(in, out);
    widen_eight(in + len - 8, out + len - 8);
  } else if (len >= 2) {
    for (size_t k = 0; k < 4; k++) {
      const size_t i = 2 * k < len - 2 ? 2 * k : len - 2;
      widen_two(in + i, out + i);
    }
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
