// file included directly

template <endianness big_endian>
simdutf_really_inline uint64_t utf16_pair_errors_64(const __m512i a,
                                                    const __m512i b,
                                                    uint64_t &prev_lead,
                                                    uint64_t &trail) {
  const __m512i odd = _mm512_set_epi8(
      127, 125, 123, 121, 119, 117, 115, 113, 111, 109, 107, 105, 103, 101, 99,
      97, 95, 93, 91, 89, 87, 85, 83, 81, 79, 77, 75, 73, 71, 69, 67, 65, 63,
      61, 59, 57, 55, 53, 51, 49, 47, 45, 43, 41, 39, 37, 35, 33, 31, 29, 27,
      25, 23, 21, 19, 17, 15, 13, 11, 9, 7, 5, 3, 1);
  const __m512i select = match_system(big_endian)
                             ? odd
                             : _mm512_sub_epi8(odd, _mm512_set1_epi8(1));
  const __m512i high = _mm512_permutex2var_epi8(a, select, b);
  const __m512i top = _mm512_and_si512(high, _mm512_set1_epi8(char(0xfc)));
  const uint64_t lead =
      _cvtmask64_u64(_mm512_cmpeq_epi8_mask(top, _mm512_set1_epi8(char(0xd8))));
  trail =
      _cvtmask64_u64(_mm512_cmpeq_epi8_mask(top, _mm512_set1_epi8(char(0xdc))));
  const uint64_t err = ((lead << 1) | prev_lead) ^ trail;
  prev_lead = lead >> 63;
  return err;
}

template <endianness big_endian>
simdutf_really_inline uint64_t utf16_pair_errors_64(const char16_t *in,
                                                    uint64_t &prev_lead) {
  uint64_t trail;
  return utf16_pair_errors_64<big_endian>(
      _mm512_loadu_si512((const __m512i *)in),
      _mm512_loadu_si512((const __m512i *)(in + 32)), prev_lead, trail);
}

template <endianness big_endian>
simdutf_really_inline __m512i utf16_minus_d800(const char16_t *buf) {
  __m512i in = _mm512_loadu_si512((const __m512i *)buf);
  if (!match_system(big_endian)) {
    in = _mm512_slli_epi16(in, 8);
  }
  return _mm512_sub_epi16(in, _mm512_set1_epi16(uint16_t(0xD800)));
}

template <endianness big_endian>
simdutf_really_inline bool no_surrogate_in_64(const char16_t *buf) {
  const __m512i surr_range = _mm512_set1_epi16(uint16_t(0x0800));
  return _mm512_cmplt_epu16_mask(
             _mm512_min_epu16(utf16_minus_d800<big_endian>(buf),
                              utf16_minus_d800<big_endian>(buf + 32)),
             surr_range) == 0;
}

template <endianness big_endian>
simdutf_never_inline const char16_t *
skip_valid_utf16_pairs(const char16_t *buf, const char16_t *end) {
  constexpr size_t max_run = 4;
  constexpr size_t min_patience = 2;
  constexpr size_t max_patience = 32;
  size_t patience = min_patience;
  uint64_t carry = 0;
  while (end - buf >= 128) {
    size_t left = size_t(end - buf) / 128;
    left = left < patience ? left : patience;
    while (left != 0) {
      const size_t steps = left < max_run ? left : max_run;
      uint64_t next = carry;
      uint64_t errors = 0;
      for (size_t i = 0; i < steps; i++) {
        errors |= utf16_pair_errors_64<big_endian>(buf + i * 128, next);
        errors |= utf16_pair_errors_64<big_endian>(buf + i * 128 + 64, next);
      }
      if (errors) {
        return buf - carry;
      }
      carry = next;
      buf += steps * 128;
      left -= steps;
    }
    const char16_t *const start = buf;
    while (end - buf >= 64 && no_surrogate_in_64<big_endian>(buf)) {
      if (carry) {
        return buf - 1;
      }
      buf += 64;
    }
    if (buf - start >= 256) {
      patience = min_patience;
    } else if (patience < max_patience) {
      patience *= 4;
    }
  }
  if (end - buf >= 64) {
    uint64_t next = carry;
    if (utf16_pair_errors_64<big_endian>(buf, next) == 0) {
      carry = next;
      buf += 64;
    }
  }
  return buf - carry;
}

// Skips blocks of 64 code units that are valid. What is skipped does not end
// with a high surrogate.
template <endianness big_endian>
simdutf_really_inline const char16_t *
skip_valid_utf16_blocks(const char16_t *buf, const char16_t *end) {
  while (true) {
    while (end - buf >= 64 && no_surrogate_in_64<big_endian>(buf)) {
      buf += 64;
    }
    if (end - buf < 64) {
      return buf;
    }
    uint64_t lead = 0;
    if (utf16_pair_errors_64<big_endian>(buf, lead)) {
      return buf;
    }
    if (lead) {
      return skip_valid_utf16_pairs<big_endian>(buf + 63, end);
    }
    buf += 64;
    if (end - buf >= 64) {
      if (!no_surrogate_in_64<big_endian>(buf)) {
        return skip_valid_utf16_pairs<big_endian>(buf, end);
      }
      buf += 64;
    }
  }
}
