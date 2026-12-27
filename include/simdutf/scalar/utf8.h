#ifndef SIMDUTF_UTF8_H
#define SIMDUTF_UTF8_H

#include <cstring>

namespace simdutf {
namespace scalar {
namespace {
namespace utf8 {

// Shift lane bits forward (toward higher byte indices) or backward (toward
// lower byte indices, e.g. carry to next word / lookahead).
simdutf_really_inline uint64_t swar_fwd(uint64_t x, unsigned bytes) noexcept {
#if SIMDUTF_IS_BIG_ENDIAN
  return x >> (bytes * 8);
#else
  return x << (bytes * 8);
#endif
}

simdutf_really_inline uint64_t swar_bwd(uint64_t x, unsigned bytes) noexcept {
#if SIMDUTF_IS_BIG_ENDIAN
  return x << (bytes * 8);
#else
  return x >> (bytes * 8);
#endif
}

// Load 1..7 bytes into the first lanes of a uint64_t, zero-padded in the rest.
simdutf_really_inline uint64_t load_tail_1_to_7(const uint8_t *s,
                                                size_t rem) noexcept {
#if SIMDUTF_IS_BIG_ENDIAN
  if (rem >= 4) {
    uint32_t lo, hi;
    std::memcpy(&lo, s, 4);
    std::memcpy(&hi, s + rem - 4, 4);
    return (uint64_t(lo) << 32) | (uint64_t(hi) << ((8 - rem) * 8));
  }
  uint64_t w = uint64_t(s[0]) << 56;
  if (rem >= 2) {
    w |= uint64_t(s[1]) << 48;
  }
  if (rem == 3) {
    w |= uint64_t(s[2]) << 40;
  }
  return w;
#else
  if (rem >= 4) {
    uint32_t lo, hi;
    std::memcpy(&lo, s, 4);
    std::memcpy(&hi, s + rem - 4, 4);
    return uint64_t(lo) | (uint64_t(hi) << ((rem - 4) * 8));
  }
  uint64_t w = uint64_t(s[0]);
  if (rem >= 2) {
    w |= uint64_t(s[1]) << 8;
  }
  if (rem == 3) {
    w |= uint64_t(s[2]) << 16;
  }
  return w;
#endif
}

// Load 1..8 bytes into the first lanes of a uint64_t, zero-padded in the rest.
simdutf_really_inline uint64_t load_tail_1_to_8(const uint8_t *s,
                                                size_t rem) noexcept {
  if (rem == 8) {
    uint64_t w;
    std::memcpy(&w, s, 8);
    return w;
  }
  return load_tail_1_to_7(s, rem);
}

// Validate 8 UTF-8 bytes in `w` with lookahead `n` (bytes shifted by 1).
// Returns non-zero iff an error is detected in this word; updates `owed` with
// continuation-byte requirements carried into the next word.
//
// Each lane mask lives in bit 7 (`HI`). All range checks stay within 0..0x7F
// per lane so `HI - x` / `0x81 - x` / `x + 0x6F` never borrow or carry across
// lanes. When `Count` is true, also accumulates per-lane continuation and
// 4-byte-lead counts into `acc_cont` and `acc_four` (caller must fold at least
// every 31 words so the horizontal sum never overflows a byte).
template <bool Count>
simdutf_really_inline uint64_t utf8_swar_step(uint64_t w, uint64_t n,
                                              uint64_t &owed,
                                              uint64_t &acc_cont,
                                              uint64_t &acc_four) noexcept {
  constexpr uint64_t HI = 0x8080808080808080ULL;
  constexpr uint64_t L = 0x0101010101010101ULL;
  const uint64_t w1 = w << 1;
  const uint64_t w2 = w << 2;
  const uint64_t high = w & HI;      // >= 0x80
  const uint64_t lead = high & w1;   // >= 0xC0 (11xxxxxx)
  const uint64_t cont = high ^ lead; // 0x80..0xBF (10xxxxxx)
  const uint64_t three = lead & w2;  // >= 0xE0 (111xxxxx)
  if (three == 0) {
    // 2-byte fast path: only overlong leads C0/C1 (bits 4..1 all zero) are bad.
    const uint64_t bad = (swar_fwd(lead, 1) | owed) ^ cont;
    owed = swar_bwd(lead, 7);
    if (Count) {
      acc_cont += cont >> 7;
    }
    return bad | (lead & (HI - (w1 & (0x3C * L))));
  }
  const uint64_t four = three & (w << 3); // >= 0xF0 (1111xxxx)
  if (four == 0) {
    // 3-byte path: pack (b & 0x0F) << 2 | ((nb >> 4) & 2) into `q3` (bit 0 = 0)
    // so E0 80..9F -> 0x00 and ED A0..BF -> 0x36, both tested via `HI - x`.
    uint64_t bad = (swar_fwd(lead, 1) | swar_fwd(three, 2) | owed) ^ cont;
    owed = swar_bwd(lead, 7) | swar_bwd(three, 6);
    if (Count) {
      acc_cont += cont >> 7;
    }
    bad |= (lead ^ three) & (HI - (w1 & (0x3C * L)));
    const uint64_t q3 = (w2 & (0x3C * L)) | ((n >> 4) & (0x02 * L));
    const uint64_t bad3 = (HI - q3) | (HI - (q3 ^ (0x36 * L)));
    return bad | (three & bad3);
  }
  uint64_t bad =
      (swar_fwd(lead, 1) | swar_fwd(three, 2) | swar_fwd(four, 3) | owed) ^
      cont;
  owed = swar_bwd(lead, 7) | swar_bwd(three, 6) | swar_bwd(four, 5);
  const uint64_t four_bit = four >> 7;
  if (Count) {
    acc_cont += cont >> 7;
    acc_four += four_bit;
  }
  bad |= (lead ^ three) & (HI - (w1 & (0x3C * L)));
  // Pack (b & 0x0F) << 2 | ((nb >> 4) & 3) into 6 bits (`0..0x3F`):
  // - overlong34: E0 80..9F (q <= 1, four == 0) and F0 80..8F (q == 0, four)
  // - surr3:      ED A0..BF (q in 0x36..0x37; FD is already caught below)
  // - q + 0x6F:   F4 90..BF and F5..FF (q >= 0x11)
  const uint64_t q = (w2 & (0x3C * L)) | ((n >> 4) & (0x03 * L));
  const uint64_t overlong34 = (0x81 * L) - (q + four_bit);
  const uint64_t surr3 = (0x81 * L) - (q ^ (0x36 * L));
  return bad | (three & (overlong34 | surr3)) | (four & (q + (0x6F * L)));
}

// Core SWAR validator for `len > 32`.
// Kept out-of-line so short-input fast paths stay small, shrink-wrapped, and
// free of callee-saved register spills, and so SIMD `< 32 B` hooks do not
// inline the large-buffer loops.
// Returns `len` when the entire input is valid UTF-8. On error:
// - If `ExactPrefix` is false, returns `0` immediately.
// - If `ExactPrefix` is true, returns `pos < len` on a code-point boundary
//   such that `p[0..pos)` is valid (and updates `continuations`/`four_byte`
//   when `Count` is true).
template <bool ExactPrefix, bool Count>
simdutf_really_inline size_t
valid_prefix_swar_long(const uint8_t *p, size_t len, size_t &continuations,
                       size_t &four_byte) noexcept {
  constexpr uint64_t HI = 0x8080808080808080ULL;
  constexpr uint64_t L = 0x0101010101010101ULL;
  size_t pos = 0;
  uint64_t owed = 0;
  size_t cont_total = 0;
  size_t four_total = 0;

  while (pos + 9 <= len) {
    if (owed == 0) {
      uint64_t a, b;
      bool found = false;
      if (pos + 16 <= len) {
        std::memcpy(&a, p + pos, 8);
        std::memcpy(&b, p + pos + 8, 8);
        if (((a | b) & HI) != 0) {
          found = true;
        } else {
          pos += 16;
          while (pos + 32 <= len) {
            uint64_t c, d;
            std::memcpy(&a, p + pos, 8);
            std::memcpy(&b, p + pos + 8, 8);
            std::memcpy(&c, p + pos + 16, 8);
            std::memcpy(&d, p + pos + 24, 8);
            if (((a | b | c | d) & HI) != 0) {
              break;
            }
            pos += 32;
          }
          while (pos + 16 <= len) {
            std::memcpy(&a, p + pos, 8);
            std::memcpy(&b, p + pos + 8, 8);
            if (((a | b) & HI) != 0) {
              found = true;
              break;
            }
            pos += 16;
          }
        }
      }
      if (!found) {
        if (pos < len) {
          std::memcpy(&a, p + len - 16, 8);
          std::memcpy(&b, p + len - 8, 8);
          if (((a | b) & HI) == 0) {
            if (Count) {
              continuations = cont_total;
              four_byte = four_total;
            }
            return len;
          }
        } else {
          if (Count) {
            continuations = cont_total;
            four_byte = four_total;
          }
          return len;
        }
        if (pos + 9 > len) {
          break;
        }
        goto non_ascii;
      }
      // Sparse single-word fast path: when only one 8-byte half of the 16-byte
      // block has high bits, validate it inline and jump back to the ASCII
      // loop. For `Count == true`, 4-byte leads fall through to `non_ascii` to
      // keep 4B constants and `four_total` out of Clang's register pressure in
      // `validate_with_counts`.
      if ((b & HI) == 0 || (a & HI) == 0) {
        const bool a_is_ascii = (a & HI) == 0;
        const size_t wpos = a_is_ascii ? pos + 8 : pos;
        if (wpos + 9 > len) {
          pos = wpos;
          break;
        }
        const uint64_t w = a_is_ascii ? b : a;
        const uint64_t w1 = w << 1;
        const uint64_t high = w & HI;
        const uint64_t lead = high & w1;
        const uint64_t three = lead & (w << 2);
        const uint64_t four = three & (w << 3);
        if (four == 0 || !Count) {
          const uint64_t cont = high ^ lead;
          uint64_t sb;
          if (three == 0) {
            sb = (swar_fwd(lead, 1) ^ cont) | (lead & (HI - (w1 & (0x3C * L))));
            owed = swar_bwd(lead, 7);
          } else {
            uint64_t n;
            std::memcpy(&n, p + wpos + 1, 8);
            const uint64_t w2 = w << 2;
            if (four == 0) {
              sb = ((swar_fwd(lead, 1) | swar_fwd(three, 2)) ^ cont) |
                   ((lead ^ three) & (HI - (w1 & (0x3C * L))));
              owed = swar_bwd(lead, 7) | swar_bwd(three, 6);
              const uint64_t q3 = (w2 & (0x3C * L)) | ((n >> 4) & (0x02 * L));
              sb |= three & ((HI - q3) | (HI - (q3 ^ (0x36 * L))));
            } else {
              sb = ((swar_fwd(lead, 1) | swar_fwd(three, 2) |
                     swar_fwd(four, 3)) ^
                    cont) |
                   ((lead ^ three) & (HI - (w1 & (0x3C * L))));
              owed = swar_bwd(lead, 7) | swar_bwd(three, 6) | swar_bwd(four, 5);
              const uint64_t q = (w2 & (0x3C * L)) | ((n >> 4) & (0x03 * L));
              const uint64_t overlong34 = (0x81 * L) - (q + (four >> 7));
              const uint64_t surr3 = (0x81 * L) - (q ^ (0x36 * L));
              sb |= (three & (overlong34 | surr3)) | (four & (q + (0x6F * L)));
            }
          }
          if (sb != 0 || (!a_is_ascii && owed != 0)) {
            if (!ExactPrefix) {
              return 0;
            }
            if (Count) {
              continuations = cont_total;
              four_byte = four_total;
            }
            return wpos;
          }
          if (Count) {
            cont_total += size_t(((cont >> 7) * L) >> 56);
          }
          pos += 16;
          continue;
        }
        pos = wpos;
      }
    }
  non_ascii:
    const size_t chunk_start = pos;
    const uint64_t chunk_owed = owed;
    // First chunk = 8 B for fast early-error exit (e.g. replacement loops on
    // invalid leads), then <= 240 B (at most 30 iterations so per-lane count
    // sums stay <= 240 <= 255).
    const size_t step = pos == 0 ? 8 : (Count ? 240 : 256);
    const size_t rem = len - pos;
    const size_t end_pos = rem > step + 8 ? pos + step : len - 8;
    uint64_t bad = 0;
    uint64_t acc_cont = 0, acc_four = 0;
    do {
      uint64_t w;
      std::memcpy(&w, p + pos, 8);
      if (((w & HI) | owed) == 0) {
        pos += 8;
        break;
      }
      uint64_t n;
      std::memcpy(&n, p + pos + 1, 8);
      bad |= utf8_swar_step<Count>(w, n, owed, acc_cont, acc_four);
      pos += 8;
    } while (pos < end_pos);
    if (bad != 0) {
      if (!ExactPrefix) {
        return 0;
      }
      pos = chunk_start;
      owed = chunk_owed;
      goto rewind;
    }
    if (Count) {
      cont_total += size_t((acc_cont * L) >> 56);
      four_total += size_t((acc_four * L) >> 56);
    }
  }

  if (pos < len) {
    if (owed == 0 && len - pos >= 8) {
      uint64_t a, b;
      std::memcpy(&a, p + pos, 8);
      std::memcpy(&b, p + len - 8, 8);
      if (((a | b) & HI) == 0) {
        if (Count) {
          continuations = cont_total;
          four_byte = four_total;
        }
        return len;
      }
    }
    const size_t saved_pos = pos;
    const uint64_t saved_owed = owed;
    uint64_t bad = 0;
    uint64_t acc_cont = 0, acc_four = 0;
    if (pos + 9 <= len) {
      uint64_t w, n;
      std::memcpy(&w, p + pos, 8);
      std::memcpy(&n, p + pos + 1, 8);
      bad = utf8_swar_step<Count>(w, n, owed, acc_cont, acc_four);
      pos += 8;
    }
    const uint64_t w = load_tail_1_to_8(p + pos, len - pos);
    if (((w & HI) | owed) != 0) {
      bad |= utf8_swar_step<Count>(w, swar_bwd(w, 1), owed, acc_cont, acc_four);
    }
    if ((bad | owed) == 0) {
      if (Count) {
        continuations = cont_total + size_t((acc_cont * L) >> 56);
        four_byte = four_total + size_t((acc_four * L) >> 56);
      }
      return len;
    }
    if (!ExactPrefix) {
      return 0;
    }
    pos = saved_pos;
    owed = saved_owed;
  } else if (owed == 0) {
    if (Count) {
      continuations = cont_total;
      four_byte = four_total;
    }
    return len;
  } else if (!ExactPrefix) {
    return 0;
  }

rewind:
  // Step back over any incomplete multibyte sequence so the scalar tail starts
  // on a leading byte and reports exact error positions and counts.
  if (ExactPrefix && owed != 0) {
    do {
      pos--;
      if ((p[pos] & 0xC0) == 0x80) {
        if (Count) {
          cont_total--;
        }
      } else {
        if (Count && p[pos] >= 0xF0) {
          four_total--;
        }
        break;
      }
    } while (true);
  }
  if (Count) {
    continuations = cont_total;
    four_byte = four_total;
  }
  return pos;
}

// Validate a short non-ASCII input (8 <= len <= 32) in 1..4 straight SWAR
// steps without loop-setup overhead, chunk splits, or stack spills on the
// caller's ASCII path.
template <bool Count>
simdutf_never_inline bool
validate_swar_short_non_ascii(const uint8_t *p, size_t len,
                              size_t &continuations,
                              size_t &four_byte) noexcept {
  constexpr uint64_t HI = 0x8080808080808080ULL;
  constexpr uint64_t L = 0x0101010101010101ULL;
  size_t pos = 0;
  uint64_t owed = 0, bad = 0, acc_cont = 0, acc_four = 0;
  while (pos + 9 <= len) {
    uint64_t w;
    std::memcpy(&w, p + pos, 8);
    if (((w & HI) | owed) != 0) {
      uint64_t n;
      std::memcpy(&n, p + pos + 1, 8);
      bad |= utf8_swar_step<Count>(w, n, owed, acc_cont, acc_four);
    }
    pos += 8;
  }
  const uint64_t w = load_tail_1_to_8(p + pos, len - pos);
  if (((w & HI) | owed) != 0) {
    bad |= utf8_swar_step<Count>(w, swar_bwd(w, 1), owed, acc_cont, acc_four);
  }
  if ((bad | owed) != 0) {
    return false;
  }
  if (Count) {
    continuations = size_t((acc_cont * L) >> 56);
    four_byte = size_t((acc_four * L) >> 56);
  }
  return true;
}

// Validate a single zero-padded non-ASCII word (1..7 B). Kept out-of-line so
// `validate_swar_short` stays leaf-only with zero callee-saved register pushes.
template <bool Count>
simdutf_never_inline bool
validate_swar_word_non_ascii(uint64_t w, size_t &continuations,
                             size_t &four_byte) noexcept {
  constexpr uint64_t L = 0x0101010101010101ULL;
  uint64_t owed = 0, acc_cont = 0, acc_four = 0;
  const uint64_t bad =
      utf8_swar_step<Count>(w, swar_bwd(w, 1), owed, acc_cont, acc_four);
  if ((bad | owed) != 0) {
    return false;
  }
  if (Count) {
    continuations = size_t((acc_cont * L) >> 56);
    four_byte = size_t((acc_four * L) >> 56);
  }
  return true;
}

// Fast check for `len <= 32`: straight-line ASCII probe (0 loops, 0 pushes,
// 0 spills), tail-calling out-of-line helpers on non-ASCII.
template <bool Count>
simdutf_really_inline bool validate_swar_short(const uint8_t *p, size_t len,
                                               size_t &continuations,
                                               size_t &four_byte) noexcept {
  constexpr uint64_t HI = 0x8080808080808080ULL;
  if (len < 8) {
    if (len == 0) {
      return true;
    }
    const uint64_t w = load_tail_1_to_7(p, len);
    if ((w & HI) == 0) {
      return true;
    }
    return validate_swar_word_non_ascii<Count>(w, continuations, four_byte);
  }
  if (len < 16) {
    uint64_t a, b;
    std::memcpy(&a, p, 8);
    std::memcpy(&b, p + len - 8, 8);
    if (((a | b) & HI) == 0) {
      return true;
    }
  } else {
    uint64_t a, b;
    std::memcpy(&a, p, 8);
    std::memcpy(&b, p + 8, 8);
    uint64_t m = a | b;
    if (len > 16) {
      uint64_t c, d;
      std::memcpy(&c, p + len - 16, 8);
      std::memcpy(&d, p + len - 8, 8);
      m |= c | d;
    }
    if ((m & HI) == 0) {
      return true;
    }
  }
  return validate_swar_short_non_ascii<Count>(p, len, continuations, four_byte);
}

simdutf_really_inline bool validate_swar_short(const uint8_t *p,
                                               size_t len) noexcept {
  size_t dummy_c = 0, dummy_f = 0;
  return validate_swar_short<false>(p, len, dummy_c, dummy_f);
}

simdutf_never_inline bool validate_swar_long(const uint8_t *p,
                                             size_t len) noexcept {
  size_t dummy_c = 0, dummy_f = 0;
  return valid_prefix_swar_long<false, false>(p, len, dummy_c, dummy_f) == len;
}

simdutf_really_inline bool validate_swar(const uint8_t *p,
                                         size_t len) noexcept {
  if (len <= 32) {
    return validate_swar_short(p, len);
  }
  return validate_swar_long(p, len);
}

template <class BytePtr>
simdutf_really_inline const uint8_t *to_byte_ptr(BytePtr data) noexcept {
  return static_cast<const uint8_t *>(
      static_cast<const void *>(data + size_t(0)));
}

// credit: based on code from Google Fuchsia (Apache Licensed)
template <class BytePtr>
simdutf_constexpr23 simdutf_warn_unused bool validate(BytePtr data,
                                                      size_t len) noexcept {
  static_assert(
      std::is_same<typename std::decay<decltype(*data)>::type, uint8_t>::value,
      "dereferencing the data pointer must result in a uint8_t");
#if SIMDUTF_CPLUSPLUS23
  if !consteval {
    return validate_swar(to_byte_ptr(data), len);
  }
  uint64_t pos = 0;
  uint32_t code_point = 0;
  while (pos < len) {
    uint64_t next_pos;
    unsigned char byte = data[pos];

    while (byte < 0b10000000) {
      if (++pos == len) {
        return true;
      }
      byte = data[pos];
    }

    if ((byte & 0b11100000) == 0b11000000) {
      next_pos = pos + 2;
      if (next_pos > len) {
        return false;
      }
      if ((data[pos + 1] & 0b11000000) != 0b10000000) {
        return false;
      }
      // range check
      code_point = (byte & 0b00011111) << 6 | (data[pos + 1] & 0b00111111);
      if (code_point < 0x80) {
        return false;
      }
    } else if ((byte & 0b11110000) == 0b11100000) {
      next_pos = pos + 3;
      if (next_pos > len) {
        return false;
      }
      if ((data[pos + 1] & 0b11000000) != 0b10000000) {
        return false;
      }
      if ((data[pos + 2] & 0b11000000) != 0b10000000) {
        return false;
      }
      // range check
      code_point = (byte & 0b00001111) << 12 |
                   (data[pos + 1] & 0b00111111) << 6 |
                   (data[pos + 2] & 0b00111111);
      if ((code_point < 0x800) ||
          (0xd7ff < code_point && code_point < 0xe000)) {
        return false;
      }
    } else if ((byte & 0b11111000) == 0b11110000) { // 0b11110000
      next_pos = pos + 4;
      if (next_pos > len) {
        return false;
      }
      if ((data[pos + 1] & 0b11000000) != 0b10000000) {
        return false;
      }
      if ((data[pos + 2] & 0b11000000) != 0b10000000) {
        return false;
      }
      if ((data[pos + 3] & 0b11000000) != 0b10000000) {
        return false;
      }
      // range check
      code_point =
          (byte & 0b00000111) << 18 | (data[pos + 1] & 0b00111111) << 12 |
          (data[pos + 2] & 0b00111111) << 6 | (data[pos + 3] & 0b00111111);
      if (code_point <= 0xffff || 0x10ffff < code_point) {
        return false;
      }
    } else {
      // we may have a continuation
      return false;
    }
    pos = next_pos;
  }
  return true;
#else
  return validate_swar(to_byte_ptr(data), len);
#endif
}

simdutf_really_inline simdutf_warn_unused bool validate(const char *buf,
                                                        size_t len) noexcept {
  return validate(reinterpret_cast<const uint8_t *>(buf), len);
}

template <class BytePtr, bool CheckAscii = true>
simdutf_constexpr23 simdutf_warn_unused result
validate_with_errors_tail(BytePtr data, size_t len, size_t pos) noexcept {
  uint32_t code_point = 0;
  while (pos < len) {
#if SIMDUTF_CPLUSPLUS23
    if !consteval
#endif
    {
      if (CheckAscii && pos + 16 <= len) {
        uint64_t v1, v2;
        std::memcpy(&v1, data + pos, sizeof(uint64_t));
        std::memcpy(&v2, data + pos + sizeof(uint64_t), sizeof(uint64_t));
        if (((v1 | v2) & 0x8080808080808080ULL) == 0) {
          pos += 16;
          continue;
        }
      }
    }
    size_t next_pos;
    unsigned char byte = data[pos];

    while (byte < 0b10000000) {
      if (++pos == len) {
        return result(error_code::SUCCESS, len);
      }
      byte = data[pos];
    }

    if ((byte & 0b11100000) == 0b11000000) {
      next_pos = pos + 2;
      if (next_pos > len) {
        return result(error_code::TOO_SHORT, pos);
      }
      if ((data[pos + 1] & 0b11000000) != 0b10000000) {
        return result(error_code::TOO_SHORT, pos);
      }
      // range check
      code_point = (byte & 0b00011111) << 6 | (data[pos + 1] & 0b00111111);
      if (code_point < 0x80) {
        return result(error_code::OVERLONG, pos);
      }
    } else if ((byte & 0b11110000) == 0b11100000) {
      next_pos = pos + 3;
      if (next_pos > len) {
        return result(error_code::TOO_SHORT, pos);
      }
      if ((data[pos + 1] & 0b11000000) != 0b10000000) {
        return result(error_code::TOO_SHORT, pos);
      }
      if ((data[pos + 2] & 0b11000000) != 0b10000000) {
        return result(error_code::TOO_SHORT, pos);
      }
      // range check
      code_point = (byte & 0b00001111) << 12 |
                   (data[pos + 1] & 0b00111111) << 6 |
                   (data[pos + 2] & 0b00111111);
      if (code_point < 0x800) {
        return result(error_code::OVERLONG, pos);
      }
      if (0xd7ff < code_point && code_point < 0xe000) {
        return result(error_code::SURROGATE, pos);
      }
    } else if ((byte & 0b11111000) == 0b11110000) { // 0b11110000
      next_pos = pos + 4;
      if (next_pos > len) {
        return result(error_code::TOO_SHORT, pos);
      }
      if ((data[pos + 1] & 0b11000000) != 0b10000000) {
        return result(error_code::TOO_SHORT, pos);
      }
      if ((data[pos + 2] & 0b11000000) != 0b10000000) {
        return result(error_code::TOO_SHORT, pos);
      }
      if ((data[pos + 3] & 0b11000000) != 0b10000000) {
        return result(error_code::TOO_SHORT, pos);
      }
      // range check
      code_point =
          (byte & 0b00000111) << 18 | (data[pos + 1] & 0b00111111) << 12 |
          (data[pos + 2] & 0b00111111) << 6 | (data[pos + 3] & 0b00111111);
      if (code_point <= 0xffff) {
        return result(error_code::OVERLONG, pos);
      }
      if (0x10ffff < code_point) {
        return result(error_code::TOO_LARGE, pos);
      }
    } else {
      // we either have too many continuation bytes or an invalid leading byte
      if ((byte & 0b11000000) == 0b10000000) {
        return result(error_code::TOO_LONG, pos);
      } else {
        return result(error_code::HEADER_BITS, pos);
      }
    }
    pos = next_pos;
  }
  return result(error_code::SUCCESS, len);
}

simdutf_never_inline simdutf_warn_unused result validate_with_errors_tail_cold(
    const uint8_t *p, size_t len, size_t pos) noexcept {
  return validate_with_errors_tail<const uint8_t *, false>(p, len, pos);
}

simdutf_really_inline simdutf_warn_unused result
validate_with_errors_swar_short(const uint8_t *p, size_t len) noexcept {
  size_t dummy_c = 0, dummy_f = 0;
  if (validate_swar_short<false>(p, len, dummy_c, dummy_f)) {
    return result(error_code::SUCCESS, len);
  }
  return validate_with_errors_tail_cold(p, len, 0);
}

simdutf_never_inline simdutf_warn_unused result
validate_with_errors_swar_long(const uint8_t *p, size_t len) noexcept {
  size_t dummy_c = 0, dummy_f = 0;
  const size_t pos =
      valid_prefix_swar_long<true, false>(p, len, dummy_c, dummy_f);
  if (pos == len) {
    return result(error_code::SUCCESS, len);
  }
  return validate_with_errors_tail<const uint8_t *, false>(p, len, pos);
}

simdutf_really_inline simdutf_warn_unused result
validate_with_errors_swar(const uint8_t *p, size_t len) noexcept {
  if (len <= 32) {
    return validate_with_errors_swar_short(p, len);
  }
  return validate_with_errors_swar_long(p, len);
}

template <class BytePtr>
simdutf_constexpr23 simdutf_warn_unused result
validate_with_errors(BytePtr data, size_t len) noexcept {
  static_assert(
      std::is_same<typename std::decay<decltype(*data)>::type, uint8_t>::value,
      "dereferencing the data pointer must result in a uint8_t");
#if SIMDUTF_CPLUSPLUS23
  if !consteval {
    return validate_with_errors_swar(to_byte_ptr(data), len);
  }
  return validate_with_errors_tail<BytePtr, false>(data, len, 0);
#else
  return validate_with_errors_swar(to_byte_ptr(data), len);
#endif
}

simdutf_really_inline simdutf_warn_unused result
validate_with_errors(const char *buf, size_t len) noexcept {
  return validate_with_errors(reinterpret_cast<const uint8_t *>(buf), len);
}

// Finds the previous leading byte starting backward from buf and validates with
// errors from there Used to pinpoint the location of an error when an invalid
// chunk is detected We assume that the stream starts with a leading byte, and
// to check that it is the case, we ask that you pass a pointer to the start of
// the stream (start). Note that the resulting count is underflowed if an error
// is encountered in the rewinded segment.
inline simdutf_warn_unused result rewind_and_validate_with_errors(
    const char *start, const char *buf, size_t len) noexcept {
  // First check that we start with a leading byte
  if ((*start & 0b11000000) == 0b10000000) {
    return result(error_code::TOO_LONG, 0);
  }
  size_t extra_len{0};
  // A leading byte cannot be further than 4 bytes away
  for (int i = 0; i < 5; i++) {
    unsigned char byte = *buf;
    if ((byte & 0b11000000) != 0b10000000) {
      break;
    } else {
      buf--;
      extra_len++;
    }
  }

  // SIMD already localized the error to this block, so go straight to scalar.
  result res = validate_with_errors_tail(reinterpret_cast<const uint8_t *>(buf),
                                         len + extra_len, 0);
  res.count -= extra_len; // Might underflow
  return res;
}

// credit: based on code from Google Fuchsia (Apache Licensed)
template <class BytePtr, bool CheckAscii = true>
simdutf_constexpr23 simdutf_warn_unused utf8_result
validate_with_counts_tail(BytePtr data, size_t len, size_t pos,
                          size_t continuations, size_t four_byte) noexcept {
  uint32_t code_point = 0;
  while (pos < len) {
#if SIMDUTF_CPLUSPLUS23
    if !consteval
#endif
    {
      if (CheckAscii && pos + 16 <= len) {
        uint64_t v1, v2;
        std::memcpy(&v1, data + pos, sizeof(uint64_t));
        std::memcpy(&v2, data + pos + sizeof(uint64_t), sizeof(uint64_t));
        if (((v1 | v2) & 0x8080808080808080ULL) == 0) {
          pos += 16;
          continue;
        }
      }
    }
    size_t next_pos;
    unsigned char byte = data[pos];

    while (byte < 0b10000000) {
      if (++pos == len) {
        return utf8_result(error_code::SUCCESS, pos, continuations, four_byte);
      }
      byte = data[pos];
    }

    if ((byte & 0b11100000) == 0b11000000) {
      next_pos = pos + 2;
      if (next_pos > len) {
        return utf8_result(error_code::TOO_SHORT, pos, continuations,
                           four_byte);
      }
      if ((data[pos + 1] & 0b11000000) != 0b10000000) {
        return utf8_result(error_code::TOO_SHORT, pos, continuations,
                           four_byte);
      }
      // range check
      code_point = (byte & 0b00011111) << 6 | (data[pos + 1] & 0b00111111);
      if (code_point < 0x80) {
        return utf8_result(error_code::OVERLONG, pos, continuations, four_byte);
      }
      continuations += 1;
    } else if ((byte & 0b11110000) == 0b11100000) {
      next_pos = pos + 3;
      if (next_pos > len) {
        return utf8_result(error_code::TOO_SHORT, pos, continuations,
                           four_byte);
      }
      if ((data[pos + 1] & 0b11000000) != 0b10000000) {
        return utf8_result(error_code::TOO_SHORT, pos, continuations,
                           four_byte);
      }
      if ((data[pos + 2] & 0b11000000) != 0b10000000) {
        return utf8_result(error_code::TOO_SHORT, pos, continuations,
                           four_byte);
      }
      // range check
      code_point = (byte & 0b00001111) << 12 |
                   (data[pos + 1] & 0b00111111) << 6 |
                   (data[pos + 2] & 0b00111111);
      if (code_point < 0x800) {
        return utf8_result(error_code::OVERLONG, pos, continuations, four_byte);
      } else if (0xd7ff < code_point && code_point < 0xe000) {
        return utf8_result(error_code::SURROGATE, pos, continuations,
                           four_byte);
      }
      continuations += 2;
    } else if ((byte & 0b11111000) == 0b11110000) { // 0b11110000
      next_pos = pos + 4;
      if (next_pos > len) {
        return utf8_result(error_code::TOO_SHORT, pos, continuations,
                           four_byte);
      }
      if ((data[pos + 1] & 0b11000000) != 0b10000000) {
        return utf8_result(error_code::TOO_SHORT, pos, continuations,
                           four_byte);
      }
      if ((data[pos + 2] & 0b11000000) != 0b10000000) {
        return utf8_result(error_code::TOO_SHORT, pos, continuations,
                           four_byte);
      }
      if ((data[pos + 3] & 0b11000000) != 0b10000000) {
        return utf8_result(error_code::TOO_SHORT, pos, continuations,
                           four_byte);
      }
      // range check
      code_point =
          (byte & 0b00000111) << 18 | (data[pos + 1] & 0b00111111) << 12 |
          (data[pos + 2] & 0b00111111) << 6 | (data[pos + 3] & 0b00111111);
      if (code_point <= 0xffff) {
        return utf8_result(error_code::OVERLONG, pos, continuations, four_byte);
      } else if (0x10ffff < code_point) {
        return utf8_result(error_code::TOO_LARGE, pos, continuations,
                           four_byte);
      }
      continuations += 3;
      four_byte += 1;
    } else {
      // Continuation byte or invalid header byte
      if ((byte & 0b11000000) == 0b10000000) {
        return utf8_result(error_code::TOO_LONG, pos, continuations, four_byte);
      } else {
        return utf8_result(error_code::HEADER_BITS, pos, continuations,
                           four_byte);
      }
    }
    pos = next_pos;
  }
  return utf8_result(error_code::SUCCESS, pos, continuations, four_byte);
}

simdutf_never_inline simdutf_warn_unused utf8_result
validate_with_counts_tail_cold(const uint8_t *p, size_t len, size_t pos,
                               size_t continuations,
                               size_t four_byte) noexcept {
  return validate_with_counts_tail<const uint8_t *, false>(
      p, len, pos, continuations, four_byte);
}

simdutf_really_inline simdutf_warn_unused utf8_result
validate_with_counts_swar_short(const uint8_t *p, size_t len) noexcept {
  size_t continuations = 0, four_byte = 0;
  if (validate_swar_short<true>(p, len, continuations, four_byte)) {
    return utf8_result(error_code::SUCCESS, len, continuations, four_byte);
  }
  return validate_with_counts_tail_cold(p, len, 0, 0, 0);
}

simdutf_never_inline simdutf_warn_unused utf8_result
validate_with_counts_swar_long(const uint8_t *p, size_t len) noexcept {
  size_t continuations = 0, four_byte = 0;
  const size_t pos =
      valid_prefix_swar_long<true, true>(p, len, continuations, four_byte);
  if (pos == len) {
    return utf8_result(error_code::SUCCESS, len, continuations, four_byte);
  }
  return validate_with_counts_tail<const uint8_t *, false>(
      p, len, pos, continuations, four_byte);
}

simdutf_really_inline simdutf_warn_unused utf8_result
validate_with_counts_swar(const uint8_t *p, size_t len) noexcept {
  if (len <= 32) {
    return validate_with_counts_swar_short(p, len);
  }
  return validate_with_counts_swar_long(p, len);
}

template <class BytePtr>
simdutf_constexpr23 simdutf_warn_unused utf8_result
validate_with_counts(BytePtr data, size_t len) noexcept {
  static_assert(
      std::is_same<typename std::decay<decltype(*data)>::type, uint8_t>::value,
      "dereferencing the data pointer must result in a uint8_t");
#if SIMDUTF_CPLUSPLUS23
  if !consteval {
    return validate_with_counts_swar(to_byte_ptr(data), len);
  }
  return validate_with_counts_tail<BytePtr, false>(data, len, 0, 0, 0);
#else
  return validate_with_counts_swar(to_byte_ptr(data), len);
#endif
}

simdutf_really_inline simdutf_warn_unused utf8_result
validate_with_counts(const char *buf, size_t len) noexcept {
  return validate_with_counts(reinterpret_cast<const uint8_t *>(buf), len);
}

// Finds the previous leading byte starting backward from buf and validates from
// there on out while counting continuation bytes and 4-byte leads. Used to
// pinpoint the location of an error when an invalid chunk is detected. We check
// that the stream starts with a leading byte with the passed pointer to the
// start of the stream (start).
//
// All three fields of the result are relative to buf. The bytes we rewind over
// sit in a block the caller has already counted, so their contribution is
// subtracted back out at the end. When the error lies inside the rewound
// region, those three subtractions underflow. That is intended, not an
// oversight: the caller adds the offset of buf and the counts of the preceding
// blocks, which include the rewound bytes, and the unsigned wraparound cancels
// exactly, leaving the correct absolute values.
inline simdutf_warn_unused utf8_result rewind_and_validate_with_counts(
    const char *start, const char *buf, size_t len) noexcept {
  // First check that we start with a leading byte
  if ((*start & 0b11000000) == 0b10000000) {
    return utf8_result(error_code::TOO_LONG, 0, 0, 0);
  }
  // If this is the start of the buffer, we don't need to rewind to check the
  // previous chunk.
  if (start == buf) {
    return validate_with_counts_tail(reinterpret_cast<const uint8_t *>(buf),
                                     len, 0, 0, 0);
  }
  // As this isn't the start of the buffer, the error might be in the previous
  // chunk. So we backtrack and also need to avoid double counting.
  size_t extra_len{0};
  size_t extra_continuations{0};
  size_t extra_four_bytes{0};
  // Four steps are enough. Everything before buf has already validated, so at
  // most three continuation bytes can precede it, from a four-byte sequence
  // ending exactly on the boundary; the fourth step then lands on its leading
  // byte. Note that the sibling rewind_and_validate_with_errors needs five
  // steps only because it tests the byte before stepping back, whereas we step
  // back first. The scan stays in bounds: the first byte of the stream is not
  // a continuation byte (checked above), so the loop stops at it at the
  // latest, even when buf is fewer than four bytes into the stream (the
  // icelake validate_utf8_with_counts can pass 1, 2 or 3).
  for (int i = 0; i < 4; i++) {
    // We rewind at least one byte to find the actual previous leading byte.
    // We do so to backtrack into the last chunk in case the utf8 error happened
    // there already.
    buf--;
    unsigned char byte = *buf;
    extra_len++;

    if (byte >= 0b10000000) {
      if (byte >= 0b11110000) {
        extra_four_bytes += 1;
      } else if ((int8_t)byte < -65 + 1) {
        extra_continuations += 1;
      }
    }
    if ((byte & 0b11000000) != 0b10000000) {
      break;
    }
  }

  utf8_result res = validate_with_counts_tail(
      reinterpret_cast<const uint8_t *>(buf), len + extra_len, 0, 0, 0);
  res.input_count -= extra_len;
  res.continuation_count -= extra_continuations;
  res.four_byte_count -= extra_four_bytes;
  return res;
}

template <typename InputPtr>
#if SIMDUTF_CPLUSPLUS20
  requires simdutf::detail::indexes_into_byte_like<InputPtr>
#endif
simdutf_constexpr23 size_t count_code_points(InputPtr data, size_t len) {
  size_t counter{0};
  for (size_t i = 0; i < len; i++) {
    // -65 is 0b10111111, anything larger in two-complement's should start a new
    // code point.
    if (int8_t(data[i]) > -65) {
      counter++;
    }
  }
  return counter;
}

template <typename InputPtr>
#if SIMDUTF_CPLUSPLUS20
  requires simdutf::detail::indexes_into_byte_like<InputPtr>
#endif
simdutf_constexpr23 size_t utf16_length_from_utf8(InputPtr data, size_t len) {
  size_t counter{0};
  for (size_t i = 0; i < len; i++) {
    if (int8_t(data[i]) > -65) {
      counter++;
    }
    if (uint8_t(data[i]) >= 240) {
      counter++;
    }
  }
  return counter;
}

template <typename InputPtr>
#if SIMDUTF_CPLUSPLUS20
  requires simdutf::detail::indexes_into_byte_like<InputPtr>
#endif
simdutf_warn_unused simdutf_constexpr23 size_t
trim_partial_utf8(InputPtr input, size_t length) {
  if (length < 3) {
    switch (length) {
    case 2:
      if (uint8_t(input[length - 1]) >= 0xc0) {
        return length - 1;
      } // 2-, 3- and 4-byte characters with only 1 byte left
      if (uint8_t(input[length - 2]) >= 0xe0) {
        return length - 2;
      } // 3- and 4-byte characters with only 2 bytes left
      return length;
    case 1:
      if (uint8_t(input[length - 1]) >= 0xc0) {
        return length - 1;
      } // 2-, 3- and 4-byte characters with only 1 byte left
      return length;
    case 0:
      return length;
    }
  }
  if (uint8_t(input[length - 1]) >= 0xc0) {
    return length - 1;
  } // 2-, 3- and 4-byte characters with only 1 byte left
  if (uint8_t(input[length - 2]) >= 0xe0) {
    return length - 2;
  } // 3- and 4-byte characters with only 1 byte left
  if (uint8_t(input[length - 3]) >= 0xf0) {
    return length - 3;
  } // 4-byte characters with only 3 bytes left
  return length;
}

} // namespace utf8
} // unnamed namespace
} // namespace scalar
} // namespace simdutf

#endif
