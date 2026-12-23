namespace simdutf {
namespace SIMDUTF_IMPLEMENTATION {
namespace {
namespace util {

template <typename word_type, typename char_type>
simdutf_really_inline word_type matching_lanes(const char_type *p,
                                               word_type needle) {
  static constexpr word_type low = word_type(
      sizeof(char_type) == 1 ? 0x7f7f7f7f7f7f7f7f : 0x7fff7fff7fff7fff);
  word_type word;
  std::memcpy(&word, p, sizeof(word));
  word ^= needle;
  return word_type(~(((word & low) + low) | word | low));
}

template <typename word_type, typename char_type>
simdutf_really_inline const char_type *first_matching_lane(const char_type *p,
                                                           word_type lanes) {
#if SIMDUTF_IS_BIG_ENDIAN
  size_t i = 0;
  while ((lanes >> (8 * sizeof(word_type) - 8 * sizeof(char_type) -
                    8 * sizeof(char_type) * i)) == 0) {
    i++;
  }
  return p + i;
#else
  return p + size_t(trailing_zeroes(uint64_t(lanes))) / (8 * sizeof(char_type));
#endif
}

template <size_t step, typename char_type>
simdutf_really_inline const char_type *find_short(const char_type *start,
                                                 const char_type *end,
                                                 char_type character) noexcept {
  const size_t size = size_t(end - start);
  static constexpr size_t per_word = sizeof(uint64_t) / sizeof(char_type);
  static constexpr uint64_t ones =
      sizeof(char_type) == 1 ? 0x0101010101010101 : 0x0001000100010001;
  const uint64_t needle = ones * (sizeof(char_type) == 1 ? uint8_t(character)
                                                         : uint16_t(character));
  if (size >= per_word) {
    for (size_t k = 0; k < step / per_word; k++) {
      const size_t i =
          k * per_word < size - per_word ? k * per_word : size - per_word;
      const uint64_t lanes = matching_lanes(start + i, needle);
      if (lanes != 0) {
        return first_matching_lane(start + i, lanes);
      }
    }
    return end;
  }
  if constexpr (sizeof(char_type) == 1) {
    if (size >= 4) {
      const uint32_t needle32 = uint32_t(needle);
      uint32_t lanes = matching_lanes(start, needle32);
      if (lanes != 0) {
        return first_matching_lane(start, lanes);
      }
      lanes = matching_lanes(start + size - 4, needle32);
      if (lanes != 0) {
        return first_matching_lane(start + size - 4, lanes);
      }
      return end;
    }
  }
  if (start[0] == character) {
    return start;
  }
  if (start[size / 2] == character) {
    return start + size / 2;
  }
  if (start[size - 1] == character) {
    return start + size - 1;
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
    return find_short<step>(start, end, character);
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
