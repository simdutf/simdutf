template <endianness big_endian>
const char16_t *arm_validate_utf16(const char16_t *input, size_t size) {
  const char16_t *end = input + size;
  const auto v_d8 = simd8<uint8_t>::splat(0xd8);
  const auto v_fc = simd8<uint8_t>::splat(0xfc);
  const auto v_dc = simd8<uint8_t>::splat(0xdc);
  uint8x16_t prev_lead = vdupq_n_u8(0);
  while (end - input >= 16) {
    // 0. Load data: since the validation takes into account only higher
    //    byte of each word, we compress the two vectors into one which
    //    consists only the higher bytes.
    auto in0 = simd16<uint16_t>(input);
    auto in1 =
        simd16<uint16_t>(input + simd16<uint16_t>::SIZE / sizeof(char16_t));
    if constexpr (!match_system(big_endian)) {
      in0 = vreinterpretq_u16_u8(vrev16q_u8(vreinterpretq_u8_u16(in0)));
      in1 = vreinterpretq_u16_u8(vrev16q_u8(vreinterpretq_u8_u16(in1)));
    }
    const auto t0 = in0.shr<8>();
    const auto t1 = in1.shr<8>();
    const simd8<uint8_t> in = simd16<uint16_t>::pack(t0, t1);
    // 1. Lead surrogates are 0xD800..0xDBFF, trail surrogates 0xDC00..0xDFFF.
    //    Every trail must follow a lead: compare the trail lanes against the
    //    lead lanes shifted by one, carrying the previous block's last lane.
    const uint8x16_t top = in & v_fc;
    const uint8x16_t lead = vceqq_u8(top, v_d8);
    const uint8x16_t trail = vceqq_u8(top, v_dc);
    const uint8x16_t err = veorq_u8(vextq_u8(prev_lead, lead, 15), trail);
    if (vmaxvq_u8(err) != 0) {
      return nullptr;
    }
    prev_lead = lead;
    input += 16;
  }
  // A lead in the last lane is left for the scalar tail.
  return input - (vgetq_lane_u8(prev_lead, 15) != 0);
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
    auto in0 = simd16<uint16_t>(input);
    auto in1 =
        simd16<uint16_t>(input + simd16<uint16_t>::SIZE / sizeof(char16_t));

    if constexpr (!match_system(big_endian)) {
      in0 = vreinterpretq_u16_u8(vrev16q_u8(vreinterpretq_u8_u16(in0)));
      in1 = vreinterpretq_u16_u8(vrev16q_u8(vreinterpretq_u8_u16(in1)));
    }
    const auto t0 = in0.shr<8>();
    const auto t1 = in1.shr<8>();
    const simd8<uint8_t> in = simd16<uint16_t>::pack(t0, t1);
    // 1. Lead surrogates are 0xD800..0xDBFF, trail surrogates 0xDC00..0xDFFF.
    //    Every trail must follow a lead: compare the trail lanes against the
    //    lead lanes shifted by one, carrying the previous block's last lane.
    const uint8x16_t top = in & v_fc;
    const uint8x16_t lead = vceqq_u8(top, v_d8);
    const uint8x16_t trail = vceqq_u8(top, v_dc);
    const uint8x16_t err = veorq_u8(vextq_u8(prev_lead, lead, 15), trail);
    if (vmaxvq_u8(err) != 0) {
      // The scalar code finds the exact position, starting from the carried
      // lead if there is one.
      return result(error_code::SURROGATE,
                    (input - start) - (vgetq_lane_u8(prev_lead, 15) != 0));
    }
    prev_lead = lead;
    input += 16;
  }
  // A lead in the last lane is left for the scalar tail.
  return result(error_code::SUCCESS,
                (input - start) - (vgetq_lane_u8(prev_lead, 15) != 0));
}
