namespace simdutf {
namespace SIMDUTF_IMPLEMENTATION {
namespace {
namespace utf8_validation {

constexpr size_t max_short_length = 63;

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

simdutf_really_inline void copy_short(uint8_t *dst, const uint8_t *src,
                                      size_t n) {
  constexpr size_t width = sizeof(simd::simd8<uint8_t>);
  if (n >= width) {
    simd::simd8<uint8_t>(src).store(dst);
    simd::simd8<uint8_t>(src + n - width).store(dst + n - width);
  } else if (n >= 16) {
    std::memcpy(dst, src, 16);
    std::memcpy(dst + n - 16, src + n - 16, 16);
  } else if (n >= 8) {
    std::memcpy(dst, src, 8);
    std::memcpy(dst + n - 8, src + n - 8, 8);
  } else if (n >= 4) {
    std::memcpy(dst, src, 4);
    std::memcpy(dst + n - 4, src + n - 4, 4);
  } else {
    dst[0] = src[0];
    dst[n / 2] = src[n / 2];
    dst[n - 1] = src[n - 1];
  }
}

// Short inputs after rogue-unit by Yagiz Nizipli (@anonrig):
// https://github.com/anonrig/rogue-unit
simdutf_never_inline bool validate_short(const uint8_t *input, size_t length) {
  using vec = simd::simd8<uint8_t>;
  constexpr size_t width = sizeof(vec);
  if (length >= width) {
    vec any = vec(input + length - width);
    for (size_t i = 0; i + width < length; i += width) {
      any |= vec(input + i);
    }
    if (any.is_ascii()) {
      return true;
    }
  } else if (length >= 16) {
    // Two overlapping 16-byte loads cover 16 to 32 bytes.
    if (length <= 32) {
      uint64_t any = load64(input) | load64(input + 8) |
                     load64(input + length - 16) | load64(input + length - 8);
      if ((any & 0x8080808080808080) == 0) {
        return true;
      }
    }
  } else if (length >= 8) {
    uint64_t any = load64(input) | load64(input + length - 8);
    if ((any & 0x8080808080808080) == 0) {
      return true;
    }
  } else if (length >= 4) {
    uint32_t any = load32(input) | load32(input + length - 4);
    if ((any & 0x80808080) == 0) {
      return true;
    }
  } else if (((input[0] | input[length / 2] | input[length - 1]) & 0x80) == 0) {
    return true;
  }
  utf8_checker c{};
  if (length >= 2 * width) {
    c.check_utf8_bytes(vec(input), vec::splat(0));
    for (size_t i = width; i + width < length; i += width) {
      c.check_utf8_bytes(vec(input + i), vec(input + i - width));
    }
    const vec last(input + length - width);
    c.check_utf8_bytes(last, vec(input + length - 2 * width));
    c.prev_incomplete = is_incomplete(last);
  } else if (length >= width && length + 3 <= 2 * width) {
    static const uint8_t after_first[64] = {
        0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,
        0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,
        0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0xff,
        0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
        0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
        0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    c.check_utf8_bytes(vec(input), vec::splat(0));
    utf8_checker tail{};
    const vec last(input + length - width);
    tail.check_utf8_bytes(last, vec::splat(0));
    // 32 - 2 * width is negative on a 32-byte kernel. Adding that to the
    // pointer walks off the front of the table; fold it into the index.
    const size_t mask_index = 32 + length - 2 * width;
    c.error |= tail.error & vec(after_first + mask_index);
    c.prev_incomplete = is_incomplete(last);
  } else {
    uint8_t buffer[2 * width]{};
    copy_short(buffer, input, length);
    const vec first(buffer);
    const vec second(buffer + width);
    c.check_utf8_bytes(first, vec::splat(0));
    c.check_utf8_bytes(second, first);
    c.prev_incomplete = is_incomplete(second);
  }
  c.check_eof();
  return !c.errors();
}

} // namespace utf8_validation
} // unnamed namespace
} // namespace SIMDUTF_IMPLEMENTATION
} // namespace simdutf
