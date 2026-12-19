#ifndef SIMDUTF_UTF16_H
#define SIMDUTF_UTF16_H

#include <cstring>

namespace simdutf {
namespace scalar {
namespace utf16 {

// Top bit of each 16-bit lane is set iff that code unit is a surrogate.
// `((H | (d >> 1)) - d) & H` never borrows across lanes.
template <endianness big_endian>
simdutf_really_inline uint64_t surrogate_mask_4(uint64_t w) noexcept {
  constexpr uint64_t H16 = 0x8000800080008000ULL;
  constexpr uint64_t M_SURR =
      match_system(big_endian) ? 0xF800F800F800F800ULL : 0x00F800F800F800F8ULL;
  constexpr uint64_t D800 =
      match_system(big_endian) ? 0xD800D800D800D800ULL : 0x00D800D800D800D8ULL;
  uint64_t d = (w & M_SURR) ^ D800;
  return ((H16 | (d >> 1)) - d) & H16;
}

// Requires `len >= 4`. Returns `len` iff all code units are ASCII, otherwise a
// position at or before the first one that is not.
template <endianness big_endian>
simdutf_really_inline size_t ascii_prefix(const char16_t *data,
                                          size_t len) noexcept {
  constexpr uint64_t M_ASCII =
      match_system(big_endian) ? 0xFF80FF80FF80FF80ULL : 0x80FF80FF80FF80FFULL;
  size_t pos = 0;
  for (; pos + 8 <= len; pos += 8) {
    uint64_t v1, v2;
    std::memcpy(&v1, data + pos, sizeof(uint64_t));
    std::memcpy(&v2, data + pos + 4, sizeof(uint64_t));
    if (((v1 | v2) & M_ASCII) != 0) {
      return pos;
    }
  }
  if (pos + 4 <= len) {
    uint64_t v;
    std::memcpy(&v, data + pos, sizeof(uint64_t));
    if ((v & M_ASCII) != 0) {
      return pos;
    }
    pos += 4;
  }
  if (pos < len) {
    uint64_t v;
    std::memcpy(&v, data + len - 4, sizeof(uint64_t));
    if ((v & M_ASCII) == 0) {
      return len;
    }
  }
  return pos;
}

// Returns `p <= len` such that `data[0..p)` is valid UTF-16 ending on a
// character boundary; the caller continues with the scalar loop from `p`.
// A word with surrogates is valid iff `high` moved by one lane equals `low`.
template <endianness big_endian>
simdutf_really_inline size_t valid_prefix(const char16_t *data,
                                          size_t len) noexcept {
  // bit 10 of a surrogate: 0 = high, 1 = low
  constexpr int low_shift = match_system(big_endian) ? 5 : 13;
  constexpr size_t checked_words = 8;
  size_t pos = 0;
  uint64_t carry = 0; // previous word ended with a high surrogate
  size_t checked = 0; // stay on the checked path while surrogates are near
  while (pos + 4 <= len) {
    if (checked == 0) {
      for (; pos + 8 <= len; pos += 8) {
        uint64_t v1, v2;
        std::memcpy(&v1, data + pos, sizeof(uint64_t));
        std::memcpy(&v2, data + pos + 4, sizeof(uint64_t));
        if ((surrogate_mask_4<big_endian>(v1) |
             surrogate_mask_4<big_endian>(v2)) != 0) {
          break;
        }
      }
      if (pos + 4 > len) {
        break;
      }
      checked = checked_words;
    }
    uint64_t w;
    std::memcpy(&w, data + pos, sizeof(uint64_t));
    const uint64_t surrogate = surrogate_mask_4<big_endian>(w);
    const uint64_t low = surrogate & (w << low_shift);
    const uint64_t high = surrogate ^ low;
#if SIMDUTF_IS_BIG_ENDIAN
    if (((high >> 16) | carry) != low) {
      break;
    }
    carry = high << 48;
#else
    if (((high << 16) | carry) != low) {
      break;
    }
    carry = high >> 48;
#endif
    pos += 4;
    checked = surrogate != 0 ? checked_words : checked - 1;
  }
  return pos - (carry != 0);
}

template <endianness big_endian>
simdutf_warn_unused simdutf_constexpr23 bool
validate_as_ascii(const char16_t *data, size_t len) noexcept {
#if SIMDUTF_CPLUSPLUS23
  if !consteval
#endif
  {
    if (len >= 4) {
      return ascii_prefix<big_endian>(data, len) == len;
    }
  }
  for (size_t pos = 0; pos < len; pos++) {
    char16_t word = scalar::utf16::swap_if_needed<big_endian>(data[pos]);
    if (word >= 0x80) {
      return false;
    }
  }
  return true;
}

template <endianness big_endian>
simdutf_warn_unused simdutf_constexpr23 result
validate_as_ascii_with_errors(const char16_t *data, size_t len) noexcept {
  size_t pos = 0;
#if SIMDUTF_CPLUSPLUS23
  if !consteval
#endif
  {
    if (len >= 4) {
      pos = ascii_prefix<big_endian>(data, len);
    }
  }
  for (; pos < len; pos++) {
    char16_t word = scalar::utf16::swap_if_needed<big_endian>(data[pos]);
    if (word >= 0x80) {
      return result(error_code::TOO_LARGE, pos);
    }
  }
  return result(error_code::SUCCESS, len);
}

template <endianness big_endian>
inline simdutf_warn_unused simdutf_constexpr23 bool
validate(const char16_t *data, size_t len) noexcept {
  uint64_t pos = 0;
#if SIMDUTF_CPLUSPLUS23
  if !consteval
#endif
  {
    pos = valid_prefix<big_endian>(data, len);
  }
  while (pos < len) {
    char16_t word = scalar::utf16::swap_if_needed<big_endian>(data[pos]);
    if ((word & 0xF800) == 0xD800) {
      if (pos + 1 >= len) {
        return false;
      }
      char16_t diff = char16_t(word - 0xD800);
      if (diff > 0x3FF) {
        return false;
      }
      char16_t next_word = !match_system(big_endian)
                               ? u16_swap_bytes(data[pos + 1])
                               : data[pos + 1];
      char16_t diff2 = char16_t(next_word - 0xDC00);
      if (diff2 > 0x3FF) {
        return false;
      }
      pos += 2;
    } else {
      pos++;
    }
  }
  return true;
}

template <endianness big_endian>
inline simdutf_warn_unused simdutf_constexpr23 result
validate_with_errors(const char16_t *data, size_t len) noexcept {
  size_t pos = 0;
#if SIMDUTF_CPLUSPLUS23
  if !consteval
#endif
  {
    pos = valid_prefix<big_endian>(data, len);
  }
  while (pos < len) {
    char16_t word = scalar::utf16::swap_if_needed<big_endian>(data[pos]);
    if ((word & 0xF800) == 0xD800) {
      if (pos + 1 >= len) {
        return result(error_code::SURROGATE, pos);
      }
      char16_t diff = char16_t(word - 0xD800);
      if (diff > 0x3FF) {
        return result(error_code::SURROGATE, pos);
      }
      char16_t next_word = !match_system(big_endian)
                               ? u16_swap_bytes(data[pos + 1])
                               : data[pos + 1];
      char16_t diff2 = uint16_t(next_word - 0xDC00);
      if (diff2 > 0x3FF) {
        return result(error_code::SURROGATE, pos);
      }
      pos += 2;
    } else {
      pos++;
    }
  }
  return result(error_code::SUCCESS, pos);
}

template <endianness big_endian>
simdutf_constexpr23 size_t count_code_points(const char16_t *p, size_t len) {
  // We are not BOM aware.
  size_t counter{0};
  for (size_t i = 0; i < len; i++) {
    char16_t word = scalar::utf16::swap_if_needed<big_endian>(p[i]);
    counter += ((word & 0xFC00) != 0xDC00);
  }
  return counter;
}

template <endianness big_endian>
simdutf_constexpr23 size_t utf8_length_from_utf16(const char16_t *p,
                                                  size_t len) {
  // We are not BOM aware.
  size_t counter{0};
  for (size_t i = 0; i < len; i++) {
    char16_t word = scalar::utf16::swap_if_needed<big_endian>(p[i]);
    counter++; // ASCII
    counter += static_cast<size_t>(
        word >
        0x7F); // non-ASCII is at least 2 bytes, surrogates are 2*2 == 4 bytes
    counter += static_cast<size_t>((word > 0x7FF && word <= 0xD7FF) ||
                                   (word >= 0xE000)); // three-byte
  }
  return counter;
}

template <endianness big_endian>
simdutf_constexpr23 size_t utf32_length_from_utf16(const char16_t *p,
                                                   size_t len) {
  // We are not BOM aware.
  size_t counter{0};
  for (size_t i = 0; i < len; i++) {
    char16_t word = scalar::utf16::swap_if_needed<big_endian>(p[i]);
    counter += ((word & 0xFC00) != 0xDC00);
  }
  return counter;
}

simdutf_really_inline simdutf_constexpr23 void
change_endianness_utf16(const char16_t *input, size_t size, char16_t *output) {
  for (size_t i = 0; i < size; i++) {
    *output++ = char16_t(input[i] >> 8 | input[i] << 8);
  }
}

template <endianness big_endian>
simdutf_warn_unused simdutf_constexpr23 size_t
trim_partial_utf16(const char16_t *input, size_t length) {
  if (length == 0) {
    return 0;
  }
  uint16_t last_word = uint16_t(input[length - 1]);
  last_word = scalar::utf16::swap_if_needed<big_endian>(last_word);
  length -= ((last_word & 0xFC00) == 0xD800);
  return length;
}

template <endianness big_endian> constexpr bool is_high_surrogate(char16_t c) {
  c = scalar::utf16::swap_if_needed<big_endian>(c);
  return (0xd800 <= c && c <= 0xdbff);
}

template <endianness big_endian> constexpr bool is_low_surrogate(char16_t c) {
  c = scalar::utf16::swap_if_needed<big_endian>(c);
  return (0xdc00 <= c && c <= 0xdfff);
}

simdutf_unused simdutf_really_inline constexpr bool high_surrogate(char16_t c) {
  return (0xd800 <= c && c <= 0xdbff);
}

template <endianness big_endian>
simdutf_constexpr23 result
utf8_length_from_utf16_with_replacement(const char16_t *p, size_t len) {
  bool any_surrogates = false;
  // We are not BOM aware.
  size_t counter{0};
  for (size_t i = 0; i < len; i++) {
    if (is_high_surrogate<big_endian>(p[i])) {
      any_surrogates = true;
      // surrogate pair
      if (i + 1 < len && is_low_surrogate<big_endian>(p[i + 1])) {
        counter += 4;
        i++; // skip low surrogate
      } else {
        counter += 3; // unpaired high surrogate replaced by U+FFFD
      }
      continue;
    } else if (is_low_surrogate<big_endian>(p[i])) {
      any_surrogates = true;
      counter += 3; // unpaired low surrogate replaced by U+FFFD
      continue;
    }
    char16_t word = !match_system(big_endian) ? u16_swap_bytes(p[i]) : p[i];
    counter++; // at least 1 byte
    counter +=
        static_cast<size_t>(word > 0x7F); // non-ASCII is at least 2 bytes
    counter += static_cast<size_t>(word > 0x7FF); // three-byte
  }
  return {any_surrogates ? error_code::SURROGATE : error_code::SUCCESS,
          counter};
}

// variable templates are a C++14 extension
template <endianness big_endian> constexpr char16_t replacement() {
  return !match_system(big_endian) ? scalar::u16_swap_bytes(0xfffd) : 0xfffd;
}

template <endianness big_endian>
simdutf_constexpr23 void to_well_formed_utf16(const char16_t *input, size_t len,
                                              char16_t *output) {
  const char16_t replacement = utf16::replacement<big_endian>();
  bool high_surrogate_prev = false, high_surrogate, low_surrogate;
  size_t i = 0;
  for (; i < len; i++) {
    char16_t c = input[i];
    high_surrogate = is_high_surrogate<big_endian>(c);
    low_surrogate = is_low_surrogate<big_endian>(c);
    if (high_surrogate_prev && !low_surrogate) {
      output[i - 1] = replacement;
    }

    if (!high_surrogate_prev && low_surrogate) {
      output[i] = replacement;
    } else {
      output[i] = input[i];
    }
    high_surrogate_prev = high_surrogate;
  }

  /* string may not end with high surrogate */
  if (high_surrogate_prev) {
    output[i - 1] = replacement;
  }
}

} // namespace utf16
} // namespace scalar
} // namespace simdutf

#endif
