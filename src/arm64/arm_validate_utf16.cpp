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
simdutf_really_inline uint8x16_t arm_utf16_high_bytes(const char16_t *input) {
  const uint8x16_t b0 = vld1q_u8(reinterpret_cast<const uint8_t *>(input));
  const uint8x16_t b1 = vld1q_u8(reinterpret_cast<const uint8_t *>(input + 8));
  return big_endian == endianness::LITTLE ? vuzp2q_u8(b0, b1)
                                          : vuzp1q_u8(b0, b1);
}

template <endianness big_endian>
simdutf_really_inline bool
arm_utf16_no_surrogate_128(const char16_t *input, const uint8x16_t prev_lead) {
  const uint8x16_t v_d8 = vdupq_n_u8(0xd8);
  const uint8x16_t s0 = vsubq_u8(arm_utf16_high_bytes<big_endian>(input), v_d8);
  const uint8x16_t s1 =
      vsubq_u8(arm_utf16_high_bytes<big_endian>(input + 16), v_d8);
  const uint8x16_t s2 =
      vsubq_u8(arm_utf16_high_bytes<big_endian>(input + 32), v_d8);
  const uint8x16_t s3 =
      vsubq_u8(arm_utf16_high_bytes<big_endian>(input + 48), v_d8);
  const uint8x16_t s4 =
      vsubq_u8(arm_utf16_high_bytes<big_endian>(input + 64), v_d8);
  const uint8x16_t s5 =
      vsubq_u8(arm_utf16_high_bytes<big_endian>(input + 80), v_d8);
  const uint8x16_t s6 =
      vsubq_u8(arm_utf16_high_bytes<big_endian>(input + 96), v_d8);
  const uint8x16_t s7 =
      vsubq_u8(arm_utf16_high_bytes<big_endian>(input + 112), v_d8);
  const uint8x16_t m0 = vminq_u8(vminq_u8(s0, s1), vminq_u8(s2, s3));
  const uint8x16_t m1 = vminq_u8(vminq_u8(s4, s5), vminq_u8(s6, s7));
  const uint8x16_t carry = vmvnq_u8(vextq_u8(prev_lead, vdupq_n_u8(0), 15));
  return vminvq_u8(vminq_u8(vminq_u8(m0, m1), carry)) >= 8;
}

template <endianness big_endian>
simdutf_really_inline uint8x16_t arm_utf16_add_mismatches(
    uint8x16_t sum, const char16_t *input, uint8x16_t &prev_lead) {
  const uint8x16_t top =
      vandq_u8(arm_utf16_high_bytes<big_endian>(input), vdupq_n_u8(0xfc));
  const uint8x16_t lead = vceqq_u8(top, vdupq_n_u8(0xd8));
  const uint8x16_t trail = vceqq_u8(top, vdupq_n_u8(0xdc));
  sum = vabaq_u8(sum, vextq_u8(prev_lead, lead, 15), trail);
  prev_lead = lead;
  return sum;
}

// A mismatch adds 255 to a lane: no lane wraps to zero in 255 blocks or fewer.
template <endianness big_endian>
simdutf_really_inline bool arm_utf16_all_paired(const char16_t *input,
                                                size_t blocks,
                                                uint8x16_t &prev_lead) {
  uint8x16_t e0 = vdupq_n_u8(0);
  uint8x16_t e1 = e0, e2 = e0, e3 = e0;
  for (size_t b = 0; b < blocks; b++, input += 64) {
    e0 = arm_utf16_add_mismatches<big_endian>(e0, input, prev_lead);
    e1 = arm_utf16_add_mismatches<big_endian>(e1, input + 16, prev_lead);
    e2 = arm_utf16_add_mismatches<big_endian>(e2, input + 32, prev_lead);
    e3 = arm_utf16_add_mismatches<big_endian>(e3, input + 48, prev_lead);
  }
  return !any_lane_set(
      vreinterpretq_u16_u8(vorrq_u8(vorrq_u8(e0, e1), vorrq_u8(e2, e3))));
}

template <endianness big_endian>
simdutf_really_inline uint8x16_t
arm_utf16_pair_errors_64(const char16_t *input, uint8x16_t &prev_lead) {
  const uint8x16_t v_d8 = vdupq_n_u8(0xd8);
  const uint8x16_t v_fc = vdupq_n_u8(0xfc);
  const uint8x16_t v_dc = vdupq_n_u8(0xdc);
  const uint8x16_t top0 =
      vandq_u8(arm_utf16_high_bytes<big_endian>(input), v_fc);
  const uint8x16_t top1 =
      vandq_u8(arm_utf16_high_bytes<big_endian>(input + 16), v_fc);
  const uint8x16_t top2 =
      vandq_u8(arm_utf16_high_bytes<big_endian>(input + 32), v_fc);
  const uint8x16_t top3 =
      vandq_u8(arm_utf16_high_bytes<big_endian>(input + 48), v_fc);
  const uint8x16_t lead0 = vceqq_u8(top0, v_d8);
  const uint8x16_t lead1 = vceqq_u8(top1, v_d8);
  const uint8x16_t lead2 = vceqq_u8(top2, v_d8);
  const uint8x16_t lead3 = vceqq_u8(top3, v_d8);
  const uint8x16_t err = vorrq_u8(
      vorrq_u8(veorq_u8(vextq_u8(prev_lead, lead0, 15), vceqq_u8(top0, v_dc)),
               veorq_u8(vextq_u8(lead0, lead1, 15), vceqq_u8(top1, v_dc))),
      vorrq_u8(veorq_u8(vextq_u8(lead1, lead2, 15), vceqq_u8(top2, v_dc)),
               veorq_u8(vextq_u8(lead2, lead3, 15), vceqq_u8(top3, v_dc))));
  prev_lead = lead3;
  return err;
}

template <endianness big_endian>
simdutf_really_inline bool arm_utf16_no_surrogate_64(const char16_t *input) {
  const uint8x16_t v_d8 = vdupq_n_u8(0xd8);
  const uint8x16_t s0 = vsubq_u8(arm_utf16_high_bytes<big_endian>(input), v_d8);
  const uint8x16_t s1 =
      vsubq_u8(arm_utf16_high_bytes<big_endian>(input + 16), v_d8);
  const uint8x16_t s2 =
      vsubq_u8(arm_utf16_high_bytes<big_endian>(input + 32), v_d8);
  const uint8x16_t s3 =
      vsubq_u8(arm_utf16_high_bytes<big_endian>(input + 48), v_d8);
  return vminvq_u8(vminq_u8(vminq_u8(s0, s1), vminq_u8(s2, s3))) >= 8;
}

template <endianness big_endian>
simdutf_really_inline bool arm_validate_utf16_last_64(const char16_t *start,
                                                      const char16_t *end) {
  const char16_t *input = end - 64;
  if (arm_utf16_no_surrogate_64<big_endian>(input)) {
    return true;
  }
  const bool prev_is_lead =
      input != start &&
      (scalar::utf16::swap_if_needed<big_endian>(input[-1]) & 0xfc00) == 0xd800;
  uint8x16_t lead = vdupq_n_u8(prev_is_lead ? 0xff : 0);
  const uint8x16_t err = arm_utf16_pair_errors_64<big_endian>(input, lead);
  return !any_lane_set(
      vreinterpretq_u16_u8(vorrq_u8(err, vextq_u8(lead, vdupq_n_u8(0), 15))));
}

// Surrogate screening after https://github.com/anonrig/rogue-unit
template <endianness big_endian>
simdutf_really_inline const char16_t *
arm_validate_utf16_blocks(const char16_t *input, const char16_t *limit,
                          uint8x16_t &prev_lead) {
  constexpr size_t max_run = 16;
  constexpr size_t max_patience = 512;
  size_t patience = 2;
  while (limit - input >= 128) {
    const char16_t *const paired_end = input;
    while (arm_utf16_no_surrogate_128<big_endian>(input, prev_lead)) {
      prev_lead = vdupq_n_u8(0);
      input += 128;
      if (limit - input < 128) {
        goto last_blocks;
      }
    }
    patience = input - paired_end < 256 ? patience * 4 : 8;
    patience = patience < max_patience ? patience : max_patience;
    size_t left = size_t(limit - input) / 128 * 2;
    left = left < patience ? left : patience;
    while (left != 0) {
      const size_t run = left < max_run ? left : max_run;
      uint8x16_t lead = prev_lead;
      if (!arm_utf16_all_paired<big_endian>(input, run, lead)) {
        for (lead = prev_lead; arm_utf16_all_paired<big_endian>(input, 1, lead);
             input += 64) {
          prev_lead = lead;
        }
        return input;
      }
      prev_lead = lead;
      input += run * 64;
      left -= run;
    }
  }
last_blocks:
  if (limit - input >= 64) {
    uint8x16_t lead = prev_lead;
    const uint8x16_t err = arm_utf16_pair_errors_64<big_endian>(input, lead);
    if (!any_lane_set(vreinterpretq_u16_u8(err))) {
      prev_lead = lead;
      input += 64;
    }
  }
  return input;
}

template <endianness big_endian>
const char16_t *arm_validate_utf16(const char16_t *input, size_t size) {
  const char16_t *start = input;
  const char16_t *end = input + size;
  const auto v_d8 = simd8<uint8_t>::splat(0xd8);
  const auto v_fc = simd8<uint8_t>::splat(0xfc);
  const auto v_dc = simd8<uint8_t>::splat(0xdc);
  uint8x16_t prev_lead = vdupq_n_u8(0);
  if (size >= 64) {
    input = arm_validate_utf16_blocks<big_endian>(input, end, prev_lead);
    const bool valid =
        input == end ? vgetq_lane_u8(prev_lead, 15) == 0
                     : end - input < 64 &&
                           arm_validate_utf16_last_64<big_endian>(start, end);
    return valid ? end : nullptr;
  }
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
  if (size >= 64) {
    input = arm_validate_utf16_blocks<big_endian>(input, end, prev_lead);
    if (input == end ? vgetq_lane_u8(prev_lead, 15) == 0
                     : end - input < 64 &&
                           arm_validate_utf16_last_64<big_endian>(start, end)) {
      return result(error_code::SUCCESS, size);
    }
  }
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
