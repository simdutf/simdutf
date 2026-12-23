#ifndef SIMDUTF_UTF16_SHORT_CONVERSIONS_H
#define SIMDUTF_UTF16_SHORT_CONVERSIONS_H

#include <cstring>

namespace simdutf {
namespace scalar {
namespace {
namespace utf16_short {

constexpr size_t limit = 32;

simdutf_really_inline uint64_t load4(const char16_t *p) {
  uint64_t w;
  std::memcpy(&w, p, sizeof(w));
  return w;
}

template <endianness big_endian> constexpr uint64_t mask_above(uint16_t m) {
  return match_system(big_endian)
             ? uint64_t(m) * 0x0001000100010001
             : uint64_t(u16_swap_bytes(m)) * 0x0001000100010001;
}

template <endianness big_endian>
simdutf_really_inline void narrow4(uint64_t w, const char16_t *in, char *out) {
  if (match_system(endianness::LITTLE)) {
    const uint64_t x = big_endian == endianness::BIG ? (w >> 8) : w;
    const uint64_t y = x | (x >> 8);
    const uint32_t r = uint32_t((y & 0xffff) | ((y >> 16) & 0xffff0000));
    std::memcpy(out, &r, sizeof(r));
  } else {
    for (size_t i = 0; i < 4; i++) {
      out[i] = char(!match_system(big_endian) ? u16_swap_bytes(in[i]) : in[i]);
    }
  }
}

simdutf_really_inline size_t position(size_t k, size_t len) {
  return 4 * k < len - 4 ? 4 * k : len - 4;
}

#if SIMDUTF_FEATURE_UTF8
template <endianness big_endian>
simdutf_never_inline size_t to_utf8(const char16_t *in, size_t len, char *out) {
  if (len < 4 || len >= limit) {
    return utf16_to_utf8::convert<big_endian>(in, len, out);
  }
  const size_t groups = len <= 8 ? 2 : limit / 4;
  for (size_t k = 0; k < groups; k++) {
    const size_t p = position(k, len);
    const uint64_t w = load4(in + p);
    if (w & mask_above<big_endian>(0xff80)) {
      const size_t r =
          utf16_to_utf8::convert<big_endian>(in + p, len - p, out + p);
      return r == 0 ? 0 : p + r;
    }
    narrow4<big_endian>(w, in + p, out + p);
  }
  return len;
}
#endif // SIMDUTF_FEATURE_UTF8

#if SIMDUTF_FEATURE_LATIN1
template <endianness big_endian>
simdutf_never_inline size_t to_latin1(const char16_t *in, size_t len,
                                      char *out) {
  if (len < 4 || len >= limit) {
    return utf16_to_latin1::convert<big_endian>(in, len, out);
  }
  const size_t groups = len <= 8 ? 2 : limit / 4;
  for (size_t k = 0; k < groups; k++) {
    const size_t p = position(k, len);
    const uint64_t w = load4(in + p);
    if (w & mask_above<big_endian>(0xff00)) {
      return 0;
    }
    narrow4<big_endian>(w, in + p, out + p);
  }
  return len;
}
#endif // SIMDUTF_FEATURE_LATIN1

} // namespace utf16_short
} // unnamed namespace
} // namespace scalar
} // namespace simdutf

#endif // SIMDUTF_UTF16_SHORT_CONVERSIONS_H
