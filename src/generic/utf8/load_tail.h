namespace simdutf {
namespace SIMDUTF_IMPLEMENTATION {
namespace {
namespace utf8 {

using namespace simd;

simdutf_really_inline simd8<int8_t> load_tail(const char *in, size_t size,
                                              size_t pos) {
  constexpr size_t N = simd8<int8_t>::SIZE;
  static_assert(N <= 32, "the table holds two 32-byte halves");
  static const uint8_t keep[64] = {
      0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,
      0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,
      0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0xff,
      0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
      0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
      0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
  const simd8<uint8_t> k(keep + 32 - N + (size - pos));
  const simd8<uint8_t> v(reinterpret_cast<const uint8_t *>(in + size - N));
  return simd8<int8_t>((v & k) | ((k ^ simd8<uint8_t>::splat(0xff)) &
                                  simd8<uint8_t>::splat(0x80)));
}

template <class F>
simdutf_really_inline size_t swar_tail(const char *in, size_t n, F f) {
  static constexpr uint64_t fill = 0x8080808080808080;
  auto load64 = [](const char *p) {
    uint64_t v;
    std::memcpy(&v, p, sizeof(v));
    return v;
  };
  auto load32 = [](const char *p) {
    uint32_t v;
    std::memcpy(&v, p, sizeof(v));
    return uint64_t(v);
  };
  auto skip_first = [](uint64_t w, size_t bytes) {
#if SIMDUTF_IS_BIG_ENDIAN
    const uint64_t keep =
        bytes == 0 ? ~uint64_t(0) : ~uint64_t(0) >> (8 * bytes);
#else
    const uint64_t keep =
        bytes == 0 ? ~uint64_t(0) : ~uint64_t(0) << (8 * bytes);
#endif
    return (w & keep) | (fill & ~keep);
  };
  size_t count = 0;
  if (n >= 8) {
    size_t i = 0;
    for (; i + 8 < n; i += 8) {
      count += f(load64(in + i));
    }
    count += f(skip_first(load64(in + n - 8), i + 8 - n));
  } else if (n >= 4) {
#if SIMDUTF_IS_BIG_ENDIAN
    // The four bytes sit in the low half, first byte at the top of that
    // half. skip_first would fill the high half, and masking to 32 bits
    // then drops the fill, so the overlap was counted twice.
    const size_t overlap = 8 - n;
    uint32_t tail = static_cast<uint32_t>(load32(in + n - 4));
    const uint32_t keep = overlap == 4 ? 0u : (0xffffffffu >> (8 * overlap));
    tail = (tail & keep) | (0x80808080u & ~keep);
    count += f((uint64_t(load32(in)) << 32) | uint64_t(tail));
#else
    const uint64_t hi = skip_first(load32(in + n - 4), 8 - n) & 0xffffffff;
    count += f(load32(in) | (hi << 32));
#endif
  } else {
    uint8_t bytes[8];
    std::memcpy(bytes, &fill, 8);
    bytes[0] = uint8_t(in[0]);
    bytes[1] = n > 1 ? uint8_t(in[1]) : 0x80;
    bytes[2] = n > 2 ? uint8_t(in[2]) : 0x80;
    uint64_t w;
    std::memcpy(&w, bytes, 8);
    count += f(w);
  }
  return count;
}

simdutf_really_inline size_t swar_count_code_points(uint64_t w) {
  constexpr uint64_t high = 0x8080808080808080;
  return count_ones(high & ~(w & ~(w << 1)));
}

simdutf_unused simdutf_really_inline size_t swar_utf16_length(uint64_t w) {
  constexpr uint64_t high = 0x8080808080808080;
  return count_ones(high & ~(w & ~(w << 1))) +
         count_ones(high & w & (w << 1) & (w << 2) & (w << 3));
}

} // namespace utf8
} // unnamed namespace
} // namespace SIMDUTF_IMPLEMENTATION
} // namespace simdutf
