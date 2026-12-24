#include <immintrin.h>

/*
 * Process one block of 32 characters.  If in_place is false,
 * copy the block from in to out.  If there is a sequencing
 * error in the block, overwrite the illsequenced characters
 * with the replacement character.  This function reads one
 * character before the beginning of the buffer as a lookback.
 * If that character is illsequenced, it too is overwritten.
 */
template <endianness big_endian, bool in_place>
simdutf_really_inline void utf16fix_block(char16_t *out, const char16_t *in) {
  const char16_t replacement = scalar::utf16::replacement<big_endian>();
  __m512i lookback, block, lb_masked, block_masked;
  __mmask32 lb_is_high, block_is_low, illseq;
  auto swap_if_needed = [](uint16_t x) constexpr -> uint16_t {
    return scalar::utf16::swap_if_needed<big_endian>(x);
  };

  lookback = _mm512_loadu_si512((const __m512i *)(in - 1));
  block = _mm512_loadu_si512((const __m512i *)in);
  lb_masked =
      _mm512_and_epi32(lookback, _mm512_set1_epi16(swap_if_needed(0xfc00U)));
  block_masked =
      _mm512_and_epi32(block, _mm512_set1_epi16(swap_if_needed(0xfc00U)));

  lb_is_high = _mm512_cmpeq_epi16_mask(
      lb_masked, _mm512_set1_epi16(swap_if_needed(0xd800U)));
  block_is_low = _mm512_cmpeq_epi16_mask(
      block_masked, _mm512_set1_epi16(swap_if_needed(0xdc00U)));
  illseq = _kxor_mask32(lb_is_high, block_is_low);
  if (!_ktestz_mask32_u8(illseq, illseq)) {
    __mmask32 lb_illseq, block_illseq;

    /* compute the cause of the illegal sequencing */
    lb_illseq = _kandn_mask32(block_is_low, lb_is_high);
    block_illseq = _kor_mask32(_kandn_mask32(lb_is_high, block_is_low),
                               _kshiftri_mask32(lb_illseq, 1));

    /* fix illegal sequencing in the lookback */
    lb_illseq = _kand_mask32(lb_illseq, _cvtu32_mask32(1));
    _mm512_mask_storeu_epi16(out - 1, lb_illseq,
                             _mm512_set1_epi16(replacement));

    /* fix illegal sequencing in the main block */
    if (in_place) {
      _mm512_mask_storeu_epi16(out, block_illseq,
                               _mm512_set1_epi16(replacement));
    } else {
      _mm512_storeu_epi32(
          out, _mm512_mask_blend_epi16(block_illseq, block,
                                       _mm512_set1_epi16(replacement)));
    }
  } else if (!in_place) {
    _mm512_storeu_si512((__m512i *)out, block);
  }
}

template <endianness big_endian, bool in_place>
simdutf_really_inline bool utf16_copy_if_no_surrogate_64(const char16_t *in,
                                                         char16_t *out) {
  if (!no_surrogate_in_64<big_endian>(in)) {
    return false;
  }
  if (!in_place) {
    const __m512i a = _mm512_loadu_si512((const __m512i *)in);
    const __m512i b = _mm512_loadu_si512((const __m512i *)(in + 32));
    _mm512_storeu_si512((__m512i *)out, a);
    _mm512_storeu_si512((__m512i *)(out + 32), b);
  }
  return true;
}

// Replaces the lone surrogates of the pairs that end in the 64 code units.
template <endianness big_endian, bool in_place>
simdutf_really_inline void utf16fix_64(const char16_t *in, char16_t *out,
                                       uint64_t &prev_lead) {
  __m512i a = _mm512_loadu_si512((const __m512i *)in);
  __m512i b = _mm512_loadu_si512((const __m512i *)(in + 32));
  uint64_t trail;
  const uint64_t errors =
      utf16_pair_errors_64<big_endian>(a, b, prev_lead, trail);
  if (errors != 0) {
    const __m512i replacement =
        _mm512_set1_epi16(scalar::utf16::replacement<big_endian>());
    const uint64_t high = errors & ~trail;
    const uint64_t lone = (errors & trail) | (high >> 1);
    if (high & 1) {
      out[-1] = scalar::utf16::replacement<big_endian>();
    }
    if (in_place) {
      _mm512_mask_storeu_epi16(out, __mmask32(lone), replacement);
      _mm512_mask_storeu_epi16(out + 32, __mmask32(lone >> 32), replacement);
    } else {
      a = _mm512_mask_mov_epi16(a, __mmask32(lone), replacement);
      b = _mm512_mask_mov_epi16(b, __mmask32(lone >> 32), replacement);
    }
  }
  if (!in_place) {
    _mm512_storeu_si512((__m512i *)out, a);
    _mm512_storeu_si512((__m512i *)(out + 32), b);
  }
}

template <endianness big_endian, bool in_place>
simdutf_never_inline size_t utf16fix_surrogates(const char16_t *in, size_t n,
                                                char16_t *out, size_t i) {
  constexpr size_t min_run = 4;
  constexpr size_t max_run = 16;
  size_t run = min_run;
  uint64_t prev_lead = 0;
  while (i + 64 <= n) {
    const size_t left = (n - i) / 64;
    const size_t stop = i + 64 * (left < run ? left : run);
    for (; i < stop; i += 64) {
      utf16fix_64<big_endian, in_place>(in + i, out + i, prev_lead);
    }
    const size_t start = i;
    while (i + 64 <= n && utf16_copy_if_no_surrogate_64<big_endian, in_place>(
                              in + i, out + i)) {
      i += 64;
    }
    if (i == start) {
      run = max_run;
      continue;
    }
    if (prev_lead) {
      out[start - 1] = scalar::utf16::replacement<big_endian>();
      prev_lead = 0;
    }
    run = min_run;
  }
  return i;
}

// The size must be at least 64.
template <endianness big_endian, bool in_place>
simdutf_really_inline void utf16fix_blocks(const char16_t *in, size_t n,
                                           char16_t *out) {
  size_t i = 0;
  while (i + 64 <= n &&
         utf16_copy_if_no_surrogate_64<big_endian, in_place>(in + i, out + i)) {
    i += 64;
  }
  if (i + 64 <= n) {
    i = utf16fix_surrogates<big_endian, in_place>(in, n, out, i);
  }
  if (i != n) {
    uint64_t prev_lead =
        scalar::utf16::is_high_surrogate<big_endian>(in[n - 65]) ? 1 : 0;
    utf16fix_64<big_endian, in_place>(in + n - 64, out + n - 64, prev_lead);
  }
  if (scalar::utf16::is_high_surrogate<big_endian>(in[n - 1])) {
    out[n - 1] = scalar::utf16::replacement<big_endian>();
  }
}

/*
 * Special case for inputs of 0--32 bytes.  Works for both in-place and
 * out-of-place operation.
 */
template <endianness big_endian>
void utf16fix_short(const char16_t *in, size_t n, char16_t *out) {
  const char16_t replacement = scalar::utf16::replacement<big_endian>();
  __m512i lookback, block, lb_masked, block_masked;
  __mmask32 lb_is_high, block_is_low, illseq;
  uint32_t mask = 0xFFFFFFFF >> (32 - n);
  auto swap_if_needed = [](uint16_t x) constexpr -> uint16_t {
    return scalar::utf16::swap_if_needed<big_endian>(x);
  };
  lookback = _mm512_maskz_loadu_epi16(_cvtmask32_u32(mask << 1),
                                      (const uint16_t *)(in - 1));
  block = _mm512_maskz_loadu_epi16(_cvtmask32_u32(mask), (const uint16_t *)in);
  lb_masked =
      _mm512_and_epi32(lookback, _mm512_set1_epi16(swap_if_needed(0xfc00u)));
  block_masked =
      _mm512_and_epi32(block, _mm512_set1_epi16(swap_if_needed(0xfc00u)));

  lb_is_high = _mm512_cmpeq_epi16_mask(
      lb_masked, _mm512_set1_epi16(swap_if_needed(0xd800u)));
  block_is_low = _mm512_cmpeq_epi16_mask(
      block_masked, _mm512_set1_epi16(swap_if_needed(0xdc00u)));
  illseq = _kxor_mask32(lb_is_high, block_is_low);
  if (!_ktestz_mask32_u8(illseq, illseq)) {
    __mmask32 lb_illseq, block_illseq;

    /* compute the cause of the illegal sequencing */
    lb_illseq = _kandn_mask32(block_is_low, lb_is_high);
    block_illseq = _kor_mask32(_kandn_mask32(lb_is_high, block_is_low),
                               _kshiftri_mask32(lb_illseq, 1));

    /* fix illegal sequencing in the main block */
    _mm512_mask_storeu_epi16(
        (uint16_t *)out, _cvtmask32_u32(mask),
        _mm512_mask_blend_epi16(block_illseq, block,
                                _mm512_set1_epi16(replacement)));
  } else {
    _mm512_mask_storeu_epi16((uint16_t *)out, _cvtmask32_u32(mask), block);
  }
  out[n - 1] = scalar::utf16::is_high_surrogate<big_endian>(out[n - 1])
                   ? replacement
                   : out[n - 1];
}

template <endianness big_endian>
void utf16fix_avx512(const char16_t *in, size_t n, char16_t *out) {
  const char16_t replacement = scalar::utf16::replacement<big_endian>();
  size_t i;

  if (n == 0)
    return;
  else if (n < 33) {
    utf16fix_short<big_endian>(in, n, out);
    return;
  }
  if (n >= 64) {
    if (in == out) {
      utf16fix_blocks<big_endian, true>(in, n, out);
    } else {
      utf16fix_blocks<big_endian, false>(in, n, out);
    }
    return;
  }
  out[0] =
      scalar::utf16::is_low_surrogate<big_endian>(in[0]) ? replacement : in[0];

  /* duplicate code to have the compiler specialise utf16fix_block() */
  if (in == out) {
    for (i = 1; i + 32 < n; i += 32) {
      utf16fix_block<big_endian, true>(out + i, in + i);
    }

    utf16fix_block<big_endian, true>(out + n - 32, in + n - 32);
  } else {
    for (i = 1; i + 32 < n; i += 32) {
      utf16fix_block<big_endian, false>(out + i, in + i);
    }

    utf16fix_block<big_endian, false>(out + n - 32, in + n - 32);
  }

  out[n - 1] = scalar::utf16::is_high_surrogate<big_endian>(out[n - 1])
                   ? replacement
                   : out[n - 1];
}
