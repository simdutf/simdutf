namespace simdutf {
namespace SIMDUTF_IMPLEMENTATION {
namespace {
namespace util {

// Fewer characters than a vector holds, but at least one: 8 bytes at a time,
// then one by one.
template <typename char_type>
simdutf_really_inline const char_type *
find_short(const char_type *start, const char_type *end,
           char_type character) noexcept {
  if (*start == character) {
    return start;
  }
  constexpr size_t step = sizeof(uint64_t) / sizeof(char_type);
  constexpr uint64_t ones =
      sizeof(char_type) == 1 ? 0x0101010101010101 : 0x0001000100010001;
  constexpr uint64_t highs = ones << (8 * sizeof(char_type) - 1);
  const uint64_t needle = ones * (sizeof(char_type) == 1 ? uint8_t(character)
                                                         : uint16_t(character));
  for (; size_t(end - start) >= step; start += step) {
    uint64_t word;
    std::memcpy(&word, start, sizeof(word));
    word ^= needle;
    // Non-zero if and only if a character of word is zero. The lowest bit set
    // is then in the first such character, in little-endian order.
    const uint64_t zeros = (word - ones) & ~word & highs;
    if (zeros != 0) {
#if SIMDUTF_IS_BIG_ENDIAN
      break; // the loop below locates it
#else
      return start + size_t(trailing_zeroes(zeros)) / (8 * sizeof(char_type));
#endif
    }
  }
  for (; start < end; ++start) {
    if (*start == character) {
      return start;
    }
  }
  return end;
}

template <typename unsigned_type, typename vector, typename char_type>
simdutf_really_inline auto
find_matches(const char_type *ptr,
             const vector needle) noexcept -> decltype(needle == needle) {
  return vector::load(reinterpret_cast<const unsigned_type *>(ptr)) == needle;
}

// vector is simd8<uint8_t> for char and simd16<uint16_t> for char16_t.
template <typename vector, typename unsigned_type, typename char_type>
simdutf_really_inline const char_type *find_impl(const char_type *start,
                                                 const char_type *end,
                                                 char_type character) noexcept {
  // Handle empty or invalid range
  if (start >= end) {
    return end;
  }
  constexpr size_t step = sizeof(vector) / sizeof(char_type);
  // to_bitmask() has one bit per byte
  constexpr int bits = int(sizeof(char_type));
  if (size_t(end - start) < step) {
    return find_short(start, end, character);
  }
  const vector needle = vector::splat(unsigned_type(character));

  // Unless start is aligned: one unaligned vector, then continue from the next
  // vector boundary. The two may overlap. (A char16_t pointer at an odd address
  // stays unaligned.)
  uint64_t mask;
  const size_t misalignment =
      reinterpret_cast<uintptr_t>(start) % sizeof(vector);
  if (misalignment != 0) {
    mask = find_matches<unsigned_type>(start, needle).to_bitmask();
    if (mask != 0) {
      return start + trailing_zeroes(mask) / bits;
    }
    start += step - misalignment / sizeof(char_type);
  }

  // One test for four vectors. A match is located from the masks, with no
  // second branch: a delimiter that moves between halves is unpredictable.
  // Each to_bitmask() is one bit per byte. 16-byte masks all fit in one
  // word; 32-byte masks fit as a pair.
  static_assert(sizeof(vector) == 16 || sizeof(vector) == 32,
                "find packs at most two vector masks into a 64-bit word");
  // With 32-byte vectors the loop below covers 128 bytes. A packed test of
  // the first 64 bytes returns a match there after two vectors. Both halves
  // share that one test. With 16-byte vectors the loop already covers 64
  // bytes, so the test is compiled out.
  if constexpr (sizeof(vector) == 32) {
    if (size_t(end - start) >= 4 * step) {
      const auto m0 = find_matches<unsigned_type>(start, needle);
      const auto m1 = find_matches<unsigned_type>(start + step, needle);
      mask = uint64_t(m0.to_bitmask()) |
             (uint64_t(m1.to_bitmask()) << sizeof(vector));
      if (mask != 0) {
        return start + trailing_zeroes(mask) / bits;
      }
      start += 2 * step;
    }
  }
  for (; size_t(end - start) >= 4 * step; start += 4 * step) {
    const auto m0 = find_matches<unsigned_type>(start, needle);
    const auto m1 = find_matches<unsigned_type>(start + step, needle);
    const auto m2 = find_matches<unsigned_type>(start + 2 * step, needle);
    const auto m3 = find_matches<unsigned_type>(start + 3 * step, needle);
    if (((m0 | m1) | (m2 | m3)).to_bitmask() != 0) {
      if constexpr (sizeof(vector) == 16) {
        mask = uint64_t(m0.to_bitmask()) | (uint64_t(m1.to_bitmask()) << 16) |
               (uint64_t(m2.to_bitmask()) << 32) |
               (uint64_t(m3.to_bitmask()) << 48);
      } else {
        const uint64_t low = uint64_t(m0.to_bitmask()) |
                             (uint64_t(m1.to_bitmask()) << sizeof(vector));
        const uint64_t high = uint64_t(m2.to_bitmask()) |
                              (uint64_t(m3.to_bitmask()) << sizeof(vector));
        const uint64_t pick_high = uint64_t(0) - uint64_t(low == 0);
        mask = low | (high & pick_high);
        start += (2 * step) & size_t(pick_high);
      }
      return start + trailing_zeroes(mask) / bits;
    }
  }
  // Two vectors, one test. Separate tests mispredict on a 64-byte record
  // whose single match moves between the two 32-byte halves.
  for (; size_t(end - start) >= 2 * step; start += 2 * step) {
    const auto m0 = find_matches<unsigned_type>(start, needle);
    const auto m1 = find_matches<unsigned_type>(start + step, needle);
    mask = uint64_t(m0.to_bitmask()) |
           (uint64_t(m1.to_bitmask()) << sizeof(vector));
    if (mask != 0) {
      return start + trailing_zeroes(mask) / bits;
    }
  }
  for (; size_t(end - start) >= step; start += step) {
    mask = find_matches<unsigned_type>(start, needle).to_bitmask();
    if (mask != 0) {
      return start + trailing_zeroes(mask) / bits;
    }
  }
  // The last vector ends at end, and overlaps what we have already searched.
  if (start < end) {
    start = end - step;
    mask = find_matches<unsigned_type>(start, needle).to_bitmask();
    if (mask != 0) {
      return start + trailing_zeroes(mask) / bits;
    }
  }
  return end;
}

simdutf_really_inline const char *find(const char *start, const char *end,
                                       char character) noexcept {
  return find_impl<simd8<uint8_t>, uint8_t>(start, end, character);
}

simdutf_really_inline const char16_t *
find(const char16_t *start, const char16_t *end, char16_t character) noexcept {
  return find_impl<simd16<uint16_t>, uint16_t>(start, end, character);
}

} // namespace util
} // namespace
} // namespace SIMDUTF_IMPLEMENTATION
} // namespace simdutf
