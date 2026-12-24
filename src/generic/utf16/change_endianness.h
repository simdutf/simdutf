namespace simdutf {
namespace SIMDUTF_IMPLEMENTATION {
namespace {
namespace utf16 {

simdutf_really_inline uint64_t swap_bytes_of_each_unit(uint64_t w) {
  return ((w >> 8) & 0x00ff00ff00ff00ff) | ((w & 0x00ff00ff00ff00ff) << 8);
}

simdutf_never_inline void
change_endianness_short(const char16_t *in, size_t size, char16_t *output) {
  using vector = simd16<uint16_t>;
  constexpr size_t width = vector::ELEMENTS;
  constexpr size_t vectors = 32 / width;
  constexpr size_t words = width / 4;
  if (size >= width) {
    const size_t last = size - width;
    if constexpr (vectors == 2) {
      const auto a = vector::load(reinterpret_cast<const uint16_t *>(in));
      const auto b =
          vector::load(reinterpret_cast<const uint16_t *>(in + last));
      a.swap_bytes().store(reinterpret_cast<uint16_t *>(output));
      b.swap_bytes().store(reinterpret_cast<uint16_t *>(output + last));
    } else {
      const size_t i1 = width < last ? width : last;
      const size_t i2 = 2 * width < last ? 2 * width : last;
      const auto a = vector::load(reinterpret_cast<const uint16_t *>(in));
      const auto b = vector::load(reinterpret_cast<const uint16_t *>(in + i1));
      const auto c = vector::load(reinterpret_cast<const uint16_t *>(in + i2));
      const auto d =
          vector::load(reinterpret_cast<const uint16_t *>(in + last));
      a.swap_bytes().store(reinterpret_cast<uint16_t *>(output));
      b.swap_bytes().store(reinterpret_cast<uint16_t *>(output + i1));
      c.swap_bytes().store(reinterpret_cast<uint16_t *>(output + i2));
      d.swap_bytes().store(reinterpret_cast<uint16_t *>(output + last));
    }
  } else if (size >= 4) {
    uint64_t w[words];
    for (size_t k = 0; k < words; k++) {
      const size_t i = k * 4 < size - 4 ? k * 4 : size - 4;
      std::memcpy(&w[k], in + i, sizeof(uint64_t));
    }
    for (size_t k = 0; k < words; k++) {
      const size_t i = k * 4 < size - 4 ? k * 4 : size - 4;
      const uint64_t s = swap_bytes_of_each_unit(w[k]);
      std::memcpy(output + i, &s, sizeof(uint64_t));
    }
  } else if (size >= 2) {
    uint32_t first;
    uint32_t last;
    std::memcpy(&first, in, sizeof(uint32_t));
    std::memcpy(&last, in + size - 2, sizeof(uint32_t));
    first = uint32_t(swap_bytes_of_each_unit(first));
    last = uint32_t(swap_bytes_of_each_unit(last));
    std::memcpy(output, &first, sizeof(uint32_t));
    std::memcpy(output + size - 2, &last, sizeof(uint32_t));
  } else if (size == 1) {
    output[0] = char16_t(uint16_t(in[0]) >> 8 | uint16_t(in[0]) << 8);
  }
}

simdutf_really_inline void
change_endianness_utf16(const char16_t *in, size_t size, char16_t *output) {
  size_t pos = 0;

  while (pos < size / 32 * 32) {
    simd16x32<uint16_t> input(reinterpret_cast<const uint16_t *>(in + pos));
    input.swap_bytes();
    input.store(reinterpret_cast<uint16_t *>(output));
    pos += 32;
    output += 32;
  }

  if (pos < size) {
    change_endianness_short(in + pos, size - pos, output);
  }
}

} // namespace utf16
} // unnamed namespace
} // namespace SIMDUTF_IMPLEMENTATION
} // namespace simdutf
