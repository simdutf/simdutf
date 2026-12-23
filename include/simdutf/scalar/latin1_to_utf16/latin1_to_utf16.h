#ifndef SIMDUTF_LATIN1_TO_UTF16_H
#define SIMDUTF_LATIN1_TO_UTF16_H

#include <cstring>

namespace simdutf {
namespace scalar {
namespace {
namespace latin1_to_utf16 {

template <endianness big_endian, typename InputPtr>
#if SIMDUTF_CPLUSPLUS20
  requires simdutf::detail::indexes_into_byte_like<InputPtr>
#endif
simdutf_constexpr23 size_t convert(InputPtr data, size_t len,
                                   char16_t *utf16_output) {
  size_t pos = 0;
  char16_t *start{utf16_output};

  while (pos < len) {
    uint16_t word =
        uint8_t(data[pos]); // extend Latin-1 char to 16-bit Unicode code point
    *utf16_output++ =
        char16_t(match_system(big_endian) ? word : u16_swap_bytes(word));
    pos++;
  }

  return utf16_output - start;
}

template <endianness big_endian>
simdutf_really_inline void widen_four(const char *in, char16_t *out) {
  uint32_t word;
  std::memcpy(&word, in, sizeof(word));
  uint64_t x = word;
  x = (x | (x << 16)) & 0x0000ffff0000ffff;
  x = (x | (x << 8)) & 0x00ff00ff00ff00ff;
  if (!match_system(big_endian)) {
    x <<= 8;
  }
  std::memcpy(out, &x, sizeof(x));
}

template <endianness big_endian>
simdutf_really_inline void widen_eight(const char *in, char16_t *out) {
  widen_four<big_endian>(in, out);
  widen_four<big_endian>(in + 4, out + 4);
}

template <endianness big_endian>
inline size_t convert_tail(const char *in, size_t len, char16_t *out) {
  if (len >= 16) {
    if (len > 32) {
      return convert<big_endian>(in, len, out);
    }
    for (size_t k = 0; k < 4; k++) {
      const size_t i = 8 * k < len - 8 ? 8 * k : len - 8;
      widen_eight<big_endian>(in + i, out + i);
    }
  } else if (len >= 8) {
    widen_eight<big_endian>(in, out);
    widen_eight<big_endian>(in + len - 8, out + len - 8);
  } else if (len >= 4) {
    widen_four<big_endian>(in, out);
    widen_four<big_endian>(in + len - 4, out + len - 4);
  } else if (len > 0) {
    convert<big_endian>(in, 1, out);
    convert<big_endian>(in + len / 2, 1, out + len / 2);
    convert<big_endian>(in + len - 1, 1, out + len - 1);
  }
  return len;
}

template <endianness big_endian>
inline result convert_with_errors(const char *buf, size_t len,
                                  char16_t *utf16_output) {
  const uint8_t *data = reinterpret_cast<const uint8_t *>(buf);
  size_t pos = 0;
  char16_t *start{utf16_output};

  while (pos < len) {
    uint16_t word =
        uint16_t(data[pos]); // extend Latin-1 char to 16-bit Unicode code point
    *utf16_output++ =
        char16_t(match_system(big_endian) ? word : u16_swap_bytes(word));
    pos++;
  }

  return result(error_code::SUCCESS, utf16_output - start);
}

} // namespace latin1_to_utf16
} // unnamed namespace
} // namespace scalar
} // namespace simdutf

#endif
