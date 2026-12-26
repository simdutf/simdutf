// depends on "tables/utf8_to_latin1_tables.h"

template <bool exact = false, bool last = false>
simdutf_really_inline size_t convert_1_2_byte_utf8_to_latin1_16(
    const char *input, uint16_t leading_mask, char *latin1_output) {
  const __m128i in = _mm_loadu_si128(reinterpret_cast<const __m128i *>(input));
  const __m128i next =
      last ? _mm_srli_si128(in, 1)
           : _mm_loadu_si128(reinterpret_cast<const __m128i *>(input + 1));
  const __m128i combined = _mm_or_si128(
      _mm_and_si128(_mm_slli_epi16(in, 6), _mm_set1_epi8(char(0xc0))),
      _mm_and_si128(next, _mm_set1_epi8(0x3f)));
  const __m128i value =
      _mm_blendv_epi8(in, combined, _mm_and_si128(in, _mm_add_epi8(in, in)));
  const uint8_t lo = uint8_t(leading_mask);
  const uint8_t hi = uint8_t(leading_mask >> 8);
  const size_t lo_count = count_ones(lo);
  uint64_t hi_indexes = tables::utf8_to_latin1::pack_8[hi] + 0x0808080808080808;
  size_t second_offset = lo_count;
  if constexpr (exact) {
    const size_t hi_count = count_ones(hi);
    const uint64_t lo_indexes = tables::utf8_to_latin1::pack_8[lo];
    hi_indexes = (hi_indexes << (32 - 4 * hi_count) << (32 - 4 * hi_count)) |
                 (lo_indexes << (32 - 4 * lo_count) << (32 - 4 * lo_count) >>
                  (4 * hi_count) >> (4 * hi_count));
    second_offset = lo_count + hi_count - 8;
  }
  const __m128i shuffle = _mm_set_epi64x(
      int64_t(hi_indexes), int64_t(tables::utf8_to_latin1::pack_8[lo]));
  const __m128i packed = _mm_shuffle_epi8(value, shuffle);
  _mm_storel_epi64(reinterpret_cast<__m128i *>(latin1_output), packed);
  _mm_storel_epi64(reinterpret_cast<__m128i *>(latin1_output + second_offset),
                   _mm_unpackhi_epi64(packed, packed));
  return lo_count + count_ones(hi);
}
