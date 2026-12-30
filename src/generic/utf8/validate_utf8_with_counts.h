namespace simdutf {
namespace SIMDUTF_IMPLEMENTATION {
namespace {
namespace utf8_validation {

simdutf_really_inline size_t swar_leads_and_four_byte(uint64_t w) {
  constexpr uint64_t high = 0x8080808080808080;
  return count_ones(high & ~(w & ~(w << 1))) +
         (size_t(count_ones(high & w & (w << 1) & (w << 2) & (w << 3))) << 16);
}

// Counts for a valid input of 1 to max_short_length bytes.
simdutf_really_inline utf8_result count_short(const uint8_t *input,
                                              size_t length) {
  constexpr size_t width = sizeof(simd8<uint8_t>);
  if (length < width) {
    const size_t packed = utf8::swar_tail(reinterpret_cast<const char *>(input),
                                          length, swar_leads_and_four_byte);
    return utf8_result(error_code::SUCCESS, length, length - (packed & 0xffff),
                       packed >> 16);
  }
  const simd8<int8_t> continuation = simd8<int8_t>::splat(-65 + 1);
  const simd8<uint8_t> four_byte = simd8<uint8_t>::splat(0b11110000);
  size_t continuations = 0;
  size_t four_bytes = 0;
  size_t pos = 0;
  for (; pos + width < length; pos += width) {
    const simd8<uint8_t> in(input + pos);
    continuations +=
        count_ones(uint64_t((simd8<int8_t>(in) < continuation).to_bitmask()));
    four_bytes += count_ones(uint64_t((in >= four_byte).to_bitmask()));
  }
  // The last register overlaps the bytes before pos, which are in the low bits.
  const size_t counted = pos + width - length;
  const simd8<uint8_t> in(input + length - width);
  continuations += count_ones(
      uint64_t((simd8<int8_t>(in) < continuation).to_bitmask()) >> counted);
  four_bytes += count_ones(uint64_t((in >= four_byte).to_bitmask()) >> counted);
  return utf8_result(error_code::SUCCESS, length, continuations, four_bytes);
}

/**
 * Validates that the string is actual UTF-8 and stops on errors.
 * Tracks the amount of continuation and 4-byte leads.
 */
template <class checker>
simdutf_never_inline utf8_result validate_long_with_counts(const uint8_t *input,
                                                           size_t length) {
  checker c{};
  buf_block_reader<64> reader(input, length);
  size_t count{0};
  while (reader.has_full_block()) {
    simd::simd8x64<uint8_t> in(reader.full_block());
    block_counts last_counts = c.check_next_input_with_counts(in);
    if (c.errors()) {
      SIMDUTF_VZEROUPPER();
      utf8_result res = scalar::utf8::rewind_and_validate_with_counts(
          reinterpret_cast<const char *>(input),
          reinterpret_cast<const char *>(input + count), length - count);
      res.input_count += count;
      res.continuation_count +=
          c.continuation_count() - last_counts.continuations;
      res.four_byte_count += c.four_byte_count() - last_counts.four_byte;
      return res;
    }
    reader.advance();
    count += 64;
  }
  uint8_t block[64]{};
  reader.get_remainder(block);
  simd::simd8x64<uint8_t> in(block);
  block_counts last_counts = c.check_next_input_with_counts(in);
  reader.advance();
  c.check_eof();
  if (c.errors()) {
    SIMDUTF_VZEROUPPER();
    utf8_result res = scalar::utf8::rewind_and_validate_with_counts(
        reinterpret_cast<const char *>(input),
        reinterpret_cast<const char *>(input) + count, length - count);
    res.input_count += count;
    res.continuation_count +=
        c.continuation_count() - last_counts.continuations;
    res.four_byte_count += c.four_byte_count() - last_counts.four_byte;
    return res;
  } else {
    return utf8_result(error_code::SUCCESS, length, c.continuation_count(),
                       c.four_byte_count());
  }
}

simdutf_unused simdutf_really_inline utf8_result
generic_validate_utf8_with_counts(const char *buf, size_t length) {
  const uint8_t *input = reinterpret_cast<const uint8_t *>(buf);
  if (length <= max_short_length) {
    if (length == 0) {
      return utf8_result(error_code::SUCCESS, 0, 0, 0);
    }
    if (validate_short(input, length)) {
      return count_short(input, length);
    }
    if (length <= 64) {
      SIMDUTF_VZEROUPPER();
      return scalar::utf8::validate_with_counts(buf, length);
    }
  }
  return validate_long_with_counts<utf8_segmenter>(input, length);
}

} // namespace utf8_validation
} // unnamed namespace
} // namespace SIMDUTF_IMPLEMENTATION
} // namespace simdutf
