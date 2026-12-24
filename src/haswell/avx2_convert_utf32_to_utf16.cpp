// Vectorized surrogate pairs after Wojciech Muła:
// https://github.com/simdutf/simdutf/pull/738
template <endianness big_endian>
simdutf_really_inline char16_t *avx2_write_utf16(const __m256i in,
                                                 char16_t *utf16_output) {
  const __m256i bmp = _mm256_cmpeq_epi32(
      _mm256_and_si256(in, _mm256_set1_epi32(int32_t(0xffff0000))),
      _mm256_setzero_si256());
  const uint32_t pairs =
      uint32_t(_mm256_movemask_ps(_mm256_castsi256_ps(bmp))) ^ 0xff;

  // (in - 0x10000) >> 10 in the low half, in & 0x3ff in the high half
  const __m256i high =
      _mm256_srli_epi32(_mm256_sub_epi32(in, _mm256_set1_epi32(0x10000)), 10);
  const __m256i low = _mm256_slli_epi32(in, 16);
  const __m256i surrogates =
      _mm256_or_si256(_mm256_and_si256(_mm256_blend_epi16(high, low, 0xaa),
                                       _mm256_set1_epi32(0x03ff03ff)),
                      _mm256_set1_epi32(int32_t(0xdc00d800)));
  const __m256i merged = _mm256_blendv_epi8(surrogates, in, bmp);

  const auto &shuffles = big_endian == endianness::BIG
                             ? tables::utf32_to_utf16::pack_utf32_to_utf16be
                             : tables::utf32_to_utf16::pack_utf32_to_utf16le;
  const __m128i first =
      _mm_shuffle_epi8(_mm256_castsi256_si128(merged),
                       _mm_loadu_si128(reinterpret_cast<const __m128i *>(
                           shuffles[pairs & 0xf])));
  const __m128i second = _mm_shuffle_epi8(
      _mm256_extracti128_si256(merged, 1),
      _mm_loadu_si128(reinterpret_cast<const __m128i *>(shuffles[pairs >> 4])));
  _mm_storeu_si128(reinterpret_cast<__m128i *>(utf16_output), first);
  utf16_output += 4 + count_ones(pairs & 0xf);
  _mm_storeu_si128(reinterpret_cast<__m128i *>(utf16_output), second);
  return utf16_output + 4 + count_ones(pairs >> 4);
}

simdutf_really_inline __m256i avx2_invalid_utf32(const __m256i in) {
  const __m256i max = _mm256_set1_epi32(0x10ffff);
  const __m256i valid_range =
      _mm256_cmpeq_epi32(_mm256_max_epu32(in, max), max);
  const __m256i surrogate = _mm256_cmpeq_epi32(
      _mm256_and_si256(in, _mm256_set1_epi32(int32_t(0xfffff800))),
      _mm256_set1_epi32(0xd800));
  return _mm256_or_si256(surrogate,
                         _mm256_xor_si256(valid_range, _mm256_set1_epi32(-1)));
}

template <endianness big_endian>
simdutf_really_inline char16_t *avx2_write_utf16_bmp(const __m256i in,
                                                     char16_t *utf16_output) {
  __m128i packed = _mm_packus_epi32(_mm256_castsi256_si128(in),
                                    _mm256_extracti128_si256(in, 1));
  if (big_endian == endianness::BIG) {
    const __m128i swap =
        _mm_setr_epi8(1, 0, 3, 2, 5, 4, 7, 6, 9, 8, 11, 10, 13, 12, 15, 14);
    packed = _mm_shuffle_epi8(packed, swap);
  }
  _mm_storeu_si128(reinterpret_cast<__m128i *>(utf16_output), packed);
  return utf16_output + 8;
}

// Stops before a block that has an invalid code point.
template <endianness big_endian>
std::pair<const char32_t *, char16_t *>
avx2_convert_utf32_to_utf16(const char32_t *buf, size_t len,
                            char16_t *utf16_output) {
  const char32_t *end = buf + len;
  const char32_t *after_pairs = nullptr;
  size_t run = 1;
  const __m256i v_ffff0000 = _mm256_set1_epi32(int32_t(0xffff0000));
  const __m256i v_f800 = _mm256_set1_epi16(int16_t(0xf800));
  const __m256i v_d800 = _mm256_set1_epi16(int16_t(0xd800));
  const __m256i swap =
      _mm256_setr_epi8(1, 0, 3, 2, 5, 4, 7, 6, 9, 8, 11, 10, 13, 12, 15, 14, 1,
                       0, 3, 2, 5, 4, 7, 6, 9, 8, 11, 10, 13, 12, 15, 14);

  while (end - buf >= 16) {
    const __m256i in0 = _mm256_loadu_si256((const __m256i *)buf);
    const __m256i in1 = _mm256_loadu_si256((const __m256i *)(buf + 8));
    if (simdutf_likely(
            _mm256_testz_si256(_mm256_or_si256(in0, in1), v_ffff0000))) {
      __m256i packed =
          _mm256_permute4x64_epi64(_mm256_packus_epi32(in0, in1), 0xd8);
      const __m256i surrogates =
          _mm256_cmpeq_epi16(_mm256_and_si256(packed, v_f800), v_d800);
      if (simdutf_unlikely(!_mm256_testz_si256(surrogates, surrogates))) {
        break;
      }
      if (big_endian == endianness::BIG) {
        packed = _mm256_shuffle_epi8(packed, swap);
      }
      _mm256_storeu_si256((__m256i *)utf16_output, packed);
      utf16_output += 16;
      buf += 16;
      continue;
    }

    // At least one code point above U+FFFF. While the block before had one too,
    // do more and more blocks without looking for text that has none. safety
    // margin of 4 proved in formal/safety_margins
    size_t blocks = size_t(end - buf - 4) / 16;
    if (blocks == 0) {
      break;
    }
    run = buf != after_pairs ? 1 : run < 8 ? 2 * run : run;
    if (run == 1) {
      const __m256i invalid =
          _mm256_or_si256(avx2_invalid_utf32(in0), avx2_invalid_utf32(in1));
      if (simdutf_unlikely(!_mm256_testz_si256(invalid, invalid))) {
        return std::make_pair(buf, utf16_output);
      }
      utf16_output = _mm256_testz_si256(in0, v_ffff0000)
                         ? avx2_write_utf16_bmp<big_endian>(in0, utf16_output)
                         : avx2_write_utf16<big_endian>(in0, utf16_output);
      utf16_output = _mm256_testz_si256(in1, v_ffff0000)
                         ? avx2_write_utf16_bmp<big_endian>(in1, utf16_output)
                         : avx2_write_utf16<big_endian>(in1, utf16_output);
      buf += 16;
      after_pairs = buf;
      continue;
    }
    blocks = blocks < run ? blocks : run;
    do {
      const __m256i a = _mm256_loadu_si256((const __m256i *)buf);
      const __m256i b = _mm256_loadu_si256((const __m256i *)(buf + 8));
      const __m256i invalid =
          _mm256_or_si256(avx2_invalid_utf32(a), avx2_invalid_utf32(b));
      if (simdutf_unlikely(!_mm256_testz_si256(invalid, invalid))) {
        return std::make_pair(buf, utf16_output);
      }
      utf16_output = avx2_write_utf16<big_endian>(a, utf16_output);
      utf16_output = avx2_write_utf16<big_endian>(b, utf16_output);
      buf += 16;
    } while (--blocks != 0);
    after_pairs = buf;
  }

  while (end - buf >= 8) {
    const __m256i in = _mm256_loadu_si256((const __m256i *)buf);
    const __m256i invalid = avx2_invalid_utf32(in);
    if (simdutf_unlikely(!_mm256_testz_si256(invalid, invalid))) {
      break;
    }
    if (_mm256_testz_si256(in, v_ffff0000)) {
      utf16_output = avx2_write_utf16_bmp<big_endian>(in, utf16_output);
    } else if (end - buf >= 8 + 4) {
      utf16_output = avx2_write_utf16<big_endian>(in, utf16_output);
    } else {
      break;
    }
    buf += 8;
  }
  return std::make_pair(buf, utf16_output);
}
