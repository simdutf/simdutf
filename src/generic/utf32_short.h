namespace simdutf {
namespace SIMDUTF_IMPLEMENTATION {
namespace {
namespace utf32_short {

using vector_u32 = simd32<uint32_t>;
static constexpr size_t lanes = vector_u32::ELEMENTS;
static constexpr size_t block = 8;

template <size_t step>
simdutf_really_inline size_t overlapping(size_t k, size_t size) {
  return k * step < size - step ? k * step : size - step;
}

template <size_t n>
simdutf_really_inline uint32_t any_bits(const char32_t *in) {
  uint32_t any = 0;
  for (size_t i = 0; i < n; i++) {
    any |= uint32_t(in[i]);
  }
  return any;
}

template <size_t n>
simdutf_really_inline uint32_t not_utf16_unit(const char32_t *in) {
  uint32_t bad = 0;
  for (size_t i = 0; i < n; i++) {
    const uint32_t c = uint32_t(in[i]);
    bad |= (c >> 16) | uint32_t((c >> 11) == 0x1b);
  }
  return bad;
}

template <size_t span>
simdutf_really_inline bool all_at_most(const char32_t *in, size_t size,
                                       uint32_t limit) {
  if (size >= lanes) {
    auto m = vector_u32::zero();
    for (size_t k = 0; k < span / lanes; k++) {
      m = max(m, vector_u32(in + overlapping<lanes>(k, size)));
    }
    return !(m > vector_u32::splat(limit)).any();
  }
  return (any_bits<4>(in) | any_bits<4>(in + size - 4)) <= limit;
}

template <size_t span>
simdutf_really_inline bool all_utf16_units(const char32_t *in, size_t size) {
  if (size >= lanes) {
    const auto offset = vector_u32::splat(0xffff2000);
    auto m = vector_u32::zero();
    auto mo = vector_u32::zero();
    for (size_t k = 0; k < span / lanes; k++) {
      const auto v = vector_u32(in + overlapping<lanes>(k, size));
      m = max(m, v);
      mo = max(mo, v + offset);
    }
    return !((m > vector_u32::splat(0xffff)) |
             (mo > vector_u32::splat(0xfffff7ff)))
                .any();
  }
  return (not_utf16_unit<4>(in) | not_utf16_unit<4>(in + size - 4)) == 0;
}

template <size_t n>
simdutf_really_inline void narrow_to_bytes(const char32_t *in, char *out) {
  char tmp[n];
  for (size_t i = 0; i < n; i++) {
    tmp[i] = char(uint8_t(in[i]));
  }
  std::memcpy(out, tmp, n);
}

// Loads both ends before storing, as the output may be the input.
template <size_t n>
simdutf_really_inline void narrow_ends_to_bytes(const char32_t *in, size_t size,
                                                char *out) {
  char first[n];
  char last[n];
  narrow_to_bytes<n>(in, first);
  narrow_to_bytes<n>(in + size - n, last);
  std::memcpy(out, first, n);
  std::memcpy(out + size - n, last, n);
}

template <endianness big_endian, size_t n>
simdutf_really_inline void narrow_to_words(const char32_t *in, char16_t *out) {
  uint16_t tmp[n];
  for (size_t i = 0; i < n; i++) {
    const uint16_t w = uint16_t(in[i]);
    tmp[i] = match_system(big_endian) ? w : uint16_t((w << 8) | (w >> 8));
  }
  std::memcpy(out, tmp, sizeof(tmp));
}

// Loads both ends before storing, as the output may be the input.
template <endianness big_endian, size_t n>
simdutf_really_inline void narrow_ends_to_words(const char32_t *in, size_t size,
                                                char16_t *out) {
  char16_t first[n];
  char16_t last[n];
  narrow_to_words<big_endian, n>(in, first);
  narrow_to_words<big_endian, n>(in + size - n, last);
  std::memcpy(out, first, sizeof(first));
  std::memcpy(out + size - n, last, sizeof(last));
}

template <size_t span>
simdutf_really_inline bool bytes_at_most(const char32_t *in, size_t size,
                                         char *out, uint32_t limit) {
  if (!all_at_most<span>(in, size, limit)) {
    return false;
  }
  if (size > 2 * block) {
    for (size_t k = 0; k < span / block; k++) {
      const size_t i = overlapping<block>(k, size);
      narrow_to_bytes<block>(in + i, out + i);
    }
  } else if (size >= block) {
    narrow_ends_to_bytes<block>(in, size, out);
  } else {
    narrow_ends_to_bytes<4>(in, size, out);
  }
  return true;
}

#if SIMDUTF_FEATURE_UTF8 || SIMDUTF_FEATURE_LATIN1
simdutf_really_inline bool bytes_at_most(const char32_t *in, size_t size,
                                         char *out, uint32_t limit) {
  if (size < 4 || size > 32) {
    return false;
  }
  return size <= 16 ? bytes_at_most<16>(in, size, out, limit)
                    : bytes_at_most<32>(in, size, out, limit);
}
#endif // SIMDUTF_FEATURE_UTF8 || SIMDUTF_FEATURE_LATIN1

template <endianness big_endian, size_t span>
simdutf_really_inline bool words(const char32_t *in, size_t size,
                                 char16_t *out) {
  if (!all_utf16_units<span>(in, size)) {
    return false;
  }
  if (size > 2 * block) {
    for (size_t k = 0; k < span / block; k++) {
      const size_t i = overlapping<block>(k, size);
      narrow_to_words<big_endian, block>(in + i, out + i);
    }
  } else if (size >= block) {
    narrow_ends_to_words<big_endian, block>(in, size, out);
  } else {
    narrow_ends_to_words<big_endian, 4>(in, size, out);
  }
  return true;
}

#if SIMDUTF_FEATURE_LATIN1
static simdutf_never_inline size_t to_latin1(const char32_t *in, size_t size,
                                             char *out, size_t written) {
  if (bytes_at_most(in, size, out, 0xff)) {
    return written + size;
  }
  const size_t n = scalar::utf32_to_latin1::convert(in, size, out);
  return n == 0 ? 0 : written + n;
}
#endif // SIMDUTF_FEATURE_LATIN1

#if SIMDUTF_FEATURE_UTF8
static simdutf_never_inline size_t to_utf8(const char32_t *in, size_t size,
                                           char *out, size_t written) {
  if (bytes_at_most(in, size, out, 0x7f)) {
    return written + size;
  }
  const size_t n = scalar::utf32_to_utf8::convert(in, size, out);
  return n == 0 ? 0 : written + n;
}
#endif // SIMDUTF_FEATURE_UTF8

#if SIMDUTF_FEATURE_UTF16
template <endianness big_endian>
static simdutf_never_inline size_t to_utf16(const char32_t *in, size_t size,
                                            char16_t *out, size_t written) {
  if (size >= 4 && size <= 32 &&
      (size <= 16 ? words<big_endian, 16>(in, size, out)
                  : words<big_endian, 32>(in, size, out))) {
    return written + size;
  }
  const size_t n = scalar::utf32_to_utf16::convert<big_endian>(in, size, out);
  return n == 0 ? 0 : written + n;
}
#endif // SIMDUTF_FEATURE_UTF16

} // namespace utf32_short
} // unnamed namespace
} // namespace SIMDUTF_IMPLEMENTATION
} // namespace simdutf
