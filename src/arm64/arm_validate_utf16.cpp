template <endianness big_endian>
simdutf_really_inline bool arm_validate_utf16_last_block(const char16_t *start,
                                                         const char16_t *end) {
  const char16_t *input = end - 16;
  const bool prev_is_lead =
      input != start &&
      (scalar::utf16::swap_if_needed<big_endian>(input[-1]) & 0xfc00) == 0xd800;
  const uint8x16_t b0 = vld1q_u8(reinterpret_cast<const uint8_t *>(input));
  const uint8x16_t b1 = vld1q_u8(reinterpret_cast<const uint8_t *>(input + 8));
  const simd8<uint8_t> in =
      big_endian == endianness::LITTLE ? vuzp2q_u8(b0, b1) : vuzp1q_u8(b0, b1);
  const uint8x16_t top = in & simd8<uint8_t>::splat(0xfc);
  const uint8x16_t lead = vceqq_u8(top, simd8<uint8_t>::splat(0xd8));
  const uint8x16_t trail = vceqq_u8(top, simd8<uint8_t>::splat(0xdc));
  const uint8x16_t prev = vdupq_n_u8(prev_is_lead ? 0xff : 0);
  const uint8x16_t err = vorrq_u8(veorq_u8(vextq_u8(prev, lead, 15), trail),
                                  vextq_u8(lead, vdupq_n_u8(0), 15));
  return simd8<bool>(err).to_bitmask64() == 0;
}

template <endianness big_endian>
const char16_t *arm_validate_utf16(const char16_t *input, size_t size) {
  const char16_t *start = input;
  const char16_t *end = input + size;
  const auto v_d8 = simd8<uint8_t>::splat(0xd8);
  const auto v_fc = simd8<uint8_t>::splat(0xfc);
  const auto v_dc = simd8<uint8_t>::splat(0xdc);
  uint8x16_t prev_lead = vdupq_n_u8(0);
  while (end - input >= 16) {
    // 0. Load data: since the validation takes into account only higher
    //    byte of each word, we compress the two vectors into one which
    //    consists only the higher bytes.
    const uint8x16_t b0 = vld1q_u8(reinterpret_cast<const uint8_t *>(input));
    const uint8x16_t b1 =
        vld1q_u8(reinterpret_cast<const uint8_t *>(input + 8));
    const simd8<uint8_t> in = big_endian == endianness::LITTLE
                                  ? vuzp2q_u8(b0, b1)
                                  : vuzp1q_u8(b0, b1);
    const uint8x16_t top = in & v_fc;
    const uint8x16_t lead = vceqq_u8(top, v_d8);
    const uint8x16_t trail = vceqq_u8(top, v_dc);
    const uint8x16_t err = veorq_u8(vextq_u8(prev_lead, lead, 15), trail);
    if (simd8<bool>(err).to_bitmask64() != 0) {
      return nullptr;
    }
    prev_lead = lead;
    input += 16;
  }
  const bool carry = vgetq_lane_u8(prev_lead, 15) != 0;
  if (size >= 16 && (input != end || carry)) {
    return arm_validate_utf16_last_block<big_endian>(start, end) ? end
                                                                 : nullptr;
  }
  return input;
}

template <endianness big_endian>
const char16_t *arm_validate_utf16_as_ascii(const char16_t *input,
                                            size_t size) {
  const char16_t *end = input + size;
  while (end - input >= 16) {
    uint16x8_t in1 = vld1q_u16(reinterpret_cast<const uint16_t *>(input));
    uint16x8_t in2 = vld1q_u16(reinterpret_cast<const uint16_t *>(input + 8));
    uint16x8_t inor = vorrq_u16(in1, in2);
    if constexpr (!match_system(big_endian)) {
      inor = vreinterpretq_u16_u8(vrev16q_u8(vreinterpretq_u8_u16(inor)));
    }
    // next we compute inor > 0x7f
    uint16x8_t cmp = vcgtq_u16(inor, vdupq_n_u16(0x7f));
    uint64_t mask = vget_lane_u64(vreinterpret_u64_u8(vshrn_n_u16(cmp, 4)), 0);
    if (mask) {
      return nullptr;
    }
    input += 16;
  }
  return input;
}

template <endianness big_endian>
const result arm_validate_utf16_with_errors(const char16_t *input,
                                            size_t size) {
  const char16_t *start = input;
  const char16_t *end = input + size;

  const auto v_d8 = simd8<uint8_t>::splat(0xd8);
  const auto v_fc = simd8<uint8_t>::splat(0xfc);
  const auto v_dc = simd8<uint8_t>::splat(0xdc);
  uint8x16_t prev_lead = vdupq_n_u8(0);
  while (input + 16 < end) {
    // 0. Load data: since the validation takes into account only higher
    //    byte of each word, we compress the two vectors into one which
    //    consists only the higher bytes.
    const uint8x16_t b0 = vld1q_u8(reinterpret_cast<const uint8_t *>(input));
    const uint8x16_t b1 =
        vld1q_u8(reinterpret_cast<const uint8_t *>(input + 8));
    const simd8<uint8_t> in = big_endian == endianness::LITTLE
                                  ? vuzp2q_u8(b0, b1)
                                  : vuzp1q_u8(b0, b1);
    const uint8x16_t top = in & v_fc;
    const uint8x16_t lead = vceqq_u8(top, v_d8);
    const uint8x16_t trail = vceqq_u8(top, v_dc);
    const uint8x16_t err = veorq_u8(vextq_u8(prev_lead, lead, 15), trail);
    if (simd8<bool>(err).to_bitmask64() != 0) {
      return result(error_code::SURROGATE,
                    (input - start) - (vgetq_lane_u8(prev_lead, 15) != 0));
    }
    prev_lead = lead;
    input += 16;
  }
  if (size >= 16 && arm_validate_utf16_last_block<big_endian>(start, end)) {
    return result(error_code::SUCCESS, size);
  }
  return result(error_code::SUCCESS,
                (input - start) - (vgetq_lane_u8(prev_lead, 15) != 0));
}
