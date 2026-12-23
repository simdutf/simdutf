namespace simdutf {
namespace SIMDUTF_IMPLEMENTATION {
namespace {
namespace utf8_short {

using namespace simd;

enum class kind { ascii, one_two_byte, other };

constexpr size_t width = sizeof(simd8<uint8_t>);

template <size_t step, size_t span, typename F>
simdutf_really_inline void for_each_overlapping(size_t size, F f) {
  for (size_t k = 0; k < span / step; k++) {
    f(k * step < size - step ? k * step : size - step);
  }
}

simdutf_really_inline kind classify(const char *in, size_t size) {
  using vec = simd8<uint8_t>;
  if (size >= width) {
    vec any = vec::splat(0);
    vec high = vec::splat(0);
    for_each_overlapping<width, 64>(size, [&](size_t i) {
      const vec v = vec::load(reinterpret_cast<const uint8_t *>(in + i));
      any = any | v;
      high = high | v.gt_bits(vec::splat(0xdf));
    });
    if (any.is_ascii()) {
      return kind::ascii;
    }
    return high.any_bits_set_anywhere() ? kind::other : kind::one_two_byte;
  }
  if (size >= 8) {
    uint64_t any = 0;
    for_each_overlapping<8, width>(size, [&](size_t i) {
      uint64_t word;
      std::memcpy(&word, in + i, sizeof(word));
      any |= word;
    });
    if ((any & 0x8080808080808080) == 0) {
      return kind::ascii;
    }
  }
  return kind::other;
}

template <typename T, typename F, typename G>
simdutf_really_inline void widen_ascii(const char *in, size_t size, T *output,
                                       F store, G unit) {
  if (size >= width) {
    for_each_overlapping<width, 64>(size, [&](size_t i) {
      store(simd8<int8_t>::load(reinterpret_cast<const int8_t *>(in + i)),
            output + i);
    });
  } else {
    for (size_t i = 0; i < size; i++) {
      output[i] = unit(uint8_t(in[i]));
    }
  }
}

} // namespace utf8_short
} // unnamed namespace
} // namespace SIMDUTF_IMPLEMENTATION
} // namespace simdutf
