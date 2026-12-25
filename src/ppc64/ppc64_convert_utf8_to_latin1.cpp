// depends on "tables/utf8_to_latin1_tables.h"

template <bool exact = false, bool last = false>
simdutf_really_inline size_t convert_1_2_byte_utf8_to_latin1_16(
    const char *input, uint16_t leading_mask, char *latin1_output) {
  const auto in = vector_u8::load(input);
  const vector_u8 next =
      last ? vector_u8(vec_perm(in.value, vec_splats(uint8_t(0)),
                                vec_u8_t{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12,
                                         13, 14, 15, 16}))
           : vector_u8::load(input + 1);
  const auto combined = in.shl<6>() | (next & uint8_t(0x3f));
  const vector_u8 value =
      vec_sel(in.value, combined.value, (in >= vector_u8(0xc0)).value);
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
  uint64_t indexes[2] = {tables::utf8_to_latin1::pack_8[lo], hi_indexes};
#if SIMDUTF_IS_BIG_ENDIAN
  indexes[0] = __builtin_bswap64(indexes[0]);
  indexes[1] = __builtin_bswap64(indexes[1]);
#endif
  const auto shuffle = vector_u8::load(indexes);
  const auto packed = shuffle.lookup_16(value);
  uint8_t buffer[16];
  packed.store(buffer);
  std::memcpy(latin1_output, buffer, 8);
  std::memcpy(latin1_output + second_offset, buffer + 8, 8);
  return lo_count + count_ones(hi);
}
