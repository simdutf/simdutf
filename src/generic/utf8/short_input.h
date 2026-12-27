#if SIMDUTF_FEATURE_UTF16 || SIMDUTF_FEATURE_UTF32 || SIMDUTF_FEATURE_LATIN1
namespace simdutf {
namespace SIMDUTF_IMPLEMENTATION {
namespace {
namespace utf8_short {

using namespace simd;

enum class kind { ascii, one_two_byte, other };

constexpr size_t width = sizeof(simd8<uint8_t>);

template <size_t step>
simdutf_really_inline size_t overlapping(size_t k, size_t size) {
  return k * step < size - step ? k * step : size - step;
}

  #if SIMDUTF_FEATURE_LATIN1
simdutf_really_inline size_t split_point(const char *in) {
  size_t split = 63;
  while (split > 60 && int8_t(in[split]) <= -65) {
    split--;
  }
  return split;
}
  #endif // SIMDUTF_FEATURE_LATIN1

template <class vec = simd8<uint8_t>>
simdutf_really_inline kind classify(const char *in, size_t size) {
  if (size >= width) {
    constexpr size_t half = 32 / width;
    vec first = vec::splat(0);
    vec last = vec::splat(0);
    vec high = vec::splat(0);
    for (size_t k = 0; k < half; k++) {
      const vec v = vec::load(
          reinterpret_cast<const uint8_t *>(in + overlapping<width>(k, size)));
      const vec w = vec::load(reinterpret_cast<const uint8_t *>(
          in + overlapping<width>(half + k, size)));
      first = first | v;
      last = last | w;
      high = high | v.gt_bits(vec::splat(0xdf)) | w.gt_bits(vec::splat(0xdf));
    }
    if ((first | last).is_ascii()) {
      return kind::ascii;
    }
    // The scalar code skips ASCII quickly.
    if (first.is_ascii() || last.is_ascii()) {
      return kind::other;
    }
    return high.any_bits_set_anywhere() ? kind::other : kind::one_two_byte;
  }
  if constexpr (width == 32) {
    if (size >= 16) {
      const vec ends =
          vec::load_ends(reinterpret_cast<const uint8_t *>(in), size);
      const uint32_t non_ascii = uint32_t(
          (simd8<int8_t>(ends) < simd8<int8_t>::splat(0)).to_bitmask());
      if (non_ascii == 0) {
        return kind::ascii;
      }
      if ((non_ascii >> 16) == 0) {
        return kind::other;
      }
      return ends.gt_bits(vec::splat(0xdf)).any_bits_set_anywhere()
                 ? kind::other
                 : kind::one_two_byte;
    }
  }
  if (size >= 8) {
    uint64_t any = 0;
    for (size_t k = 0; k < width / 8; k++) {
      uint64_t word;
      std::memcpy(&word, in + overlapping<8>(k, size), sizeof(word));
      any |= word;
    }
    if ((any & 0x8080808080808080) == 0) {
      return kind::ascii;
    }
  }
  return kind::other;
}

  #if SIMDUTF_FEATURE_UTF16
template <endianness endian>
simdutf_really_inline void widen_ascii(const char *in, size_t size,
                                       char16_t *output) {
  if (size >= width) {
    for (size_t k = 0; k < 64 / width; k++) {
      const size_t i = overlapping<width>(k, size);
      simd8<int8_t>::load(reinterpret_cast<const int8_t *>(in + i))
          .template store_ascii_as_utf16<endian>(output + i);
    }
  } else {
    for (size_t i = 0; i < size; i++) {
      output[i] = !match_system(endian)
                      ? char16_t(uint16_t(uint8_t(in[i])) << 8)
                      : char16_t(uint8_t(in[i]));
    }
  }
}
  #endif // SIMDUTF_FEATURE_UTF16

  #if SIMDUTF_FEATURE_UTF32
simdutf_really_inline void widen_ascii(const char *in, size_t size,
                                       char32_t *output) {
  if (size >= width) {
    for (size_t k = 0; k < 64 / width; k++) {
      const size_t i = overlapping<width>(k, size);
      simd8<int8_t>::load(reinterpret_cast<const int8_t *>(in + i))
          .store_ascii_as_utf32(output + i);
    }
  } else {
    for (size_t i = 0; i < size; i++) {
      output[i] = char32_t(uint8_t(in[i]));
    }
  }
}
  #endif // SIMDUTF_FEATURE_UTF32

} // namespace utf8_short
} // unnamed namespace
} // namespace SIMDUTF_IMPLEMENTATION
} // namespace simdutf
#endif // SIMDUTF_FEATURE_UTF16 || SIMDUTF_FEATURE_UTF32 ||
       // SIMDUTF_FEATURE_LATIN1
