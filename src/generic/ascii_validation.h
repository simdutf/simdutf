namespace simdutf {
namespace SIMDUTF_IMPLEMENTATION {
namespace {
namespace ascii_validation {

template <typename T> simdutf_really_inline T load_bytes_as(const uint8_t *p) {
  T v;
  std::memcpy(&v, p, sizeof(T));
  return v;
}

// Returns true if the n bytes at p are all ASCII, reading only those bytes.
// The validators use it on the last, partial block instead of copying that
// block to the stack, which would stall the vector load of the copy.
simdutf_really_inline bool tail_is_ascii(const uint8_t *p, size_t n) {
  uint64_t acc = 0;
  if (n >= 16) {
    for (size_t i = 0; i + 16 < n; i += 16) {
      acc |=
          load_bytes_as<uint64_t>(p + i) | load_bytes_as<uint64_t>(p + i + 8);
    }
    acc |= load_bytes_as<uint64_t>(p + n - 16) |
           load_bytes_as<uint64_t>(p + n - 8);
  } else if (n >= 8) {
    acc = load_bytes_as<uint64_t>(p) | load_bytes_as<uint64_t>(p + n - 8);
  } else if (n >= 4) {
    acc = load_bytes_as<uint32_t>(p) | load_bytes_as<uint32_t>(p + n - 4);
  } else {
    for (size_t i = 0; i < n; i++) {
      acc |= p[i];
    }
  }
  return (acc & 0x8080808080808080) == 0;
}

// Like tail_is_ascii(buf + idx, len - idx), for the remainder that
// buf_block_reader leaves at idx (1 to 64 bytes, unless len is 0). The caller
// must already know that the bytes before idx are ASCII. Inputs of at least
// one block are checked with one load of their last block instead, which
// overlaps bytes that were already checked: a non-ASCII byte there can only be
// at or after idx.
simdutf_really_inline bool remainder_is_ascii(const uint8_t *buf, size_t len,
                                              size_t idx) {
  constexpr size_t block = sizeof(simd::simd8x64<uint8_t>);
  if (len >= block) {
    return simd::simd8x64<uint8_t>(buf + len - block).is_ascii();
  }
  return tail_is_ascii(buf + idx, len - idx);
}

simdutf_really_inline bool short_is_ascii(const uint8_t *p, size_t n) {
  using vec = simd::simd8<uint8_t>;
  constexpr size_t width = sizeof(vec);
  if (n >= width) {
    vec any = vec(p + n - width);
    for (size_t i = 0; i + width < n; i += width) {
      any |= vec(p + i);
    }
    return any.is_ascii();
  }
  return tail_is_ascii(p, n);
}

simdutf_really_inline size_t first_non_ascii(const uint8_t *p, size_t n) {
  auto position = [](uint64_t word) {
    uint64_t high = word & 0x8080808080808080;
#if SIMDUTF_IS_BIG_ENDIAN
    high = __builtin_bswap64(high);
#endif
    return size_t(trailing_zeroes(high)) / 8;
  };
  size_t i = 0;
  for (; i + 8 <= n; i += 8) {
    const uint64_t word = load_bytes_as<uint64_t>(p + i);
    if (word & 0x8080808080808080) {
      return i + position(word);
    }
  }
  if (i != n && n >= 8) {
    return n - 8 + position(load_bytes_as<uint64_t>(p + n - 8));
  }
  while (i < n && p[i] < 0x80) {
    i++;
  }
  return i;
}

simdutf_really_inline result validate_ascii_short_with_errors(const uint8_t *p,
                                                              size_t n) {
  if (short_is_ascii(p, n)) {
    return result(error_code::SUCCESS, n);
  }
  return result(error_code::TOO_LARGE, first_non_ascii(p, n));
}

result generic_validate_ascii_with_errors(const char *input, size_t length) {
  if (simdutf_unlikely(length < 64)) {
    return validate_ascii_short_with_errors(
        reinterpret_cast<const uint8_t *>(input), length);
  }
  buf_block_reader<64> reader(reinterpret_cast<const uint8_t *>(input), length);
  size_t count{0};
  while (reader.has_full_block()) {
    simd::simd8x64<uint8_t> in(reader.full_block());
    if (!in.is_ascii()) {
      SIMDUTF_VZEROUPPER();
      return result(
          error_code::TOO_LARGE,
          count + first_non_ascii(
                      reinterpret_cast<const uint8_t *>(input + count), 64));
    }
    reader.advance();

    count += 64;
  }
  if (remainder_is_ascii(reinterpret_cast<const uint8_t *>(input), length,
                         reader.block_index())) {
    return result(error_code::SUCCESS, length);
  }
  SIMDUTF_VZEROUPPER();
  return result(
      error_code::TOO_LARGE,
      count + first_non_ascii(reinterpret_cast<const uint8_t *>(input + count),
                              length - count));
}

bool generic_validate_ascii(const char *input, size_t length) {
  if (simdutf_unlikely(length < 64)) {
    return short_is_ascii(reinterpret_cast<const uint8_t *>(input), length);
  }
  buf_block_reader<64> reader(reinterpret_cast<const uint8_t *>(input), length);
  while (reader.has_full_block()) {
    simd::simd8x64<uint8_t> in(reader.full_block());
    if (!in.is_ascii()) {
      return false;
    }
    reader.advance();
  }
  return remainder_is_ascii(reinterpret_cast<const uint8_t *>(input), length,
                            reader.block_index());
}

} // namespace ascii_validation
} // unnamed namespace
} // namespace SIMDUTF_IMPLEMENTATION
} // namespace simdutf
