// file included directly

/*
 * Each code point is spread over the four bytes of its 32-bit lane, with the
 * last UTF-8 byte in the most significant byte. The bytes that are not used
 * are then removed with vpcompressb.
 */
simdutf_really_inline __m512i avx512_expand_utf32_to_utf8(const __m512i in,
                                                          __mmask64 &keep) {
  const __mmask16 two = _mm512_cmpge_epu32_mask(in, _mm512_set1_epi32(0x80));
  const __mmask16 three = _mm512_cmpge_epu32_mask(in, _mm512_set1_epi32(0x800));
  const __mmask16 four =
      _mm512_cmpge_epu32_mask(in, _mm512_set1_epi32(0x10000));
  __m512i markers =
      _mm512_mask_mov_epi32(_mm512_set1_epi32(int32_t(0x80000000)), two,
                            _mm512_set1_epi32(int32_t(0x80c00000)));
  markers = _mm512_mask_mov_epi32(markers, three,
                                  _mm512_set1_epi32(int32_t(0x8080e000)));
  markers = _mm512_mask_mov_epi32(markers, four,
                                  _mm512_set1_epi32(int32_t(0x808080f0)));
  // in >> 18, in >> 12, in >> 6, in
  const __m512i shifted =
      _mm512_multishift_epi64_epi8(_mm512_set1_epi64(0x20262c3200060c12), in);
  keep = _mm512_movepi8_mask(markers);
  // (shifted & 0x3f) | markers, except for ASCII
  return _mm512_mask_ternarylogic_epi32(shifted, two, _mm512_set1_epi8(0x3f),
                                        markers, 0xea);
}

simdutf_really_inline __mmask16 avx512_invalid_utf32(const __m512i in) {
  const __mmask16 surrogate =
      _mm512_cmplt_epu32_mask(_mm512_xor_si512(in, _mm512_set1_epi32(0xd800)),
                              _mm512_set1_epi32(0x800));
  const __mmask16 too_large =
      _mm512_cmpgt_epu32_mask(in, _mm512_set1_epi32(0x10ffff));
  return __mmask16(surrogate | too_large);
}

// In case of success, the count is the number of bytes written.
result avx512_convert_utf32_to_utf8(const char32_t *buf, size_t len,
                                    char *utf8_output) {
  const char *const start = utf8_output;
  const __m512i low_bytes =
      _mm512_set_epi8(0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                      0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 124, 120, 116, 112,
                      108, 104, 100, 96, 92, 88, 84, 80, 76, 72, 68, 64, 60, 56,
                      52, 48, 44, 40, 36, 32, 28, 24, 20, 16, 12, 8, 4, 0);
  size_t i = 0;

  while (len - i >= 32) {
    const __m512i a = _mm512_loadu_si512((const __m512i *)(buf + i));
    const __m512i b = _mm512_loadu_si512((const __m512i *)(buf + i + 16));
    if (_mm512_test_epi32_mask(_mm512_or_si512(a, b),
                               _mm512_set1_epi32(int32_t(0xffffff80))) == 0) {
      _mm256_storeu_si256(
          (__m256i *)utf8_output,
          _mm512_castsi512_si256(_mm512_permutex2var_epi8(a, low_bytes, b)));
      utf8_output += 32;
      i += 32;
      continue;
    }
    // Each code point left produces at least one byte: with 64 of them or more,
    // a full register can be stored.
    if (len - i < 80) {
      break;
    }
    if (simdutf_unlikely((avx512_invalid_utf32(a) | avx512_invalid_utf32(b)) !=
                         0)) {
      break;
    }
    __mmask64 keep;
    __m512i bytes = avx512_expand_utf32_to_utf8(a, keep);
    _mm512_storeu_si512((__m512i *)utf8_output,
                        _mm512_maskz_compress_epi8(keep, bytes));
    utf8_output += count_ones(uint64_t(keep));
    bytes = avx512_expand_utf32_to_utf8(b, keep);
    _mm512_storeu_si512((__m512i *)utf8_output,
                        _mm512_maskz_compress_epi8(keep, bytes));
    utf8_output += count_ones(uint64_t(keep));
    i += 32;
  }

  while (i < len) {
    const size_t left = len - i;
    __mmask16 lanes =
        __mmask16(_bzhi_u32(0xffff, uint32_t(left < 16 ? left : 16)));
    const __m512i in = _mm512_maskz_loadu_epi32(lanes, buf + i);
    if (_mm512_test_epi32_mask(in, _mm512_set1_epi32(int32_t(0xffffff80))) ==
        0) {
      _mm_mask_storeu_epi8(utf8_output, lanes, _mm512_cvtepi32_epi8(in));
      utf8_output += left < 16 ? left : 16;
      i += 16;
      continue;
    }
    const uint32_t invalid = avx512_invalid_utf32(in);
    if (simdutf_unlikely(invalid != 0)) {
      lanes = __mmask16(_blsmsk_u32(invalid) >> 1);
    }
    __mmask64 keep;
    const __m512i bytes = avx512_expand_utf32_to_utf8(in, keep);
    keep &= _mm512_movepi8_mask(_mm512_maskz_set1_epi32(lanes, -1));
    const size_t written = count_ones(uint64_t(keep));
    _mm512_mask_storeu_epi8(utf8_output,
                            _bzhi_u64(~uint64_t(0), uint32_t(written)),
                            _mm512_maskz_compress_epi8(keep, bytes));
    utf8_output += written;
    if (simdutf_unlikely(invalid != 0)) {
      i += _tzcnt_u32(invalid);
      return result(uint32_t(buf[i]) > 0x10ffff ? error_code::TOO_LARGE
                                                : error_code::SURROGATE,
                    i);
    }
    i += 16;
  }
  return result(error_code::SUCCESS, size_t(utf8_output - start));
}
