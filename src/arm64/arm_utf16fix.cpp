
/*
 * Returns whether a vector of type uint8x16_t is not all zero.
 */
simdutf_really_inline bool veq_non_zero(uint8x16_t v) {
  return any_lane_set(vreinterpretq_u16_u8(v));
}

// Plain loads and stores in place of vld2q_u8/vst2q_u8 follow rogue-unit by
// Yagiz Nizipli (@anonrig): https://github.com/anonrig/rogue-unit
template <endianness big_endian>
simdutf_really_inline uint8x16_t utf16fix_high_bytes(uint8x16_t a,
                                                     uint8x16_t b) {
  if constexpr (big_endian == endianness::BIG) {
    return vuzp1q_u8(a, b);
  } else {
    return vuzp2q_u8(a, b);
  }
}

template <endianness big_endian>
simdutf_really_inline uint8x16_t utf16fix_replacement_bytes() {
  return vreinterpretq_u8_u16(
      vdupq_n_u16(big_endian == endianness::BIG ? 0xfdff : 0xfffd));
}

template <endianness big_endian>
simdutf_really_inline uint8x16_t utf16fix_high_bytes(const char16_t *in) {
  const uint8_t *p = reinterpret_cast<const uint8_t *>(in);
  return utf16fix_high_bytes<big_endian>(vld1q_u8(p), vld1q_u8(p + 16));
}

/*
 * Process one block of 16 characters.  If in_place is false,
 * copy the block from in to out.  If there is a sequencing
 * error in the block, overwrite the illsequenced characters
 * with the replacement character.  This function reads one
 * character before the beginning of the buffer as a lookback.
 * If that character is illsequenced, it too is overwritten.
 */
template <endianness big_endian, bool inplace>
void utf16fix_block(char16_t *out, const char16_t *in) {
  const char16_t replacement = scalar::utf16::replacement<big_endian>();
  const uint8_t *src = reinterpret_cast<const uint8_t *>(in);
  uint8_t *dst = reinterpret_cast<uint8_t *>(out);
  uint8x16_t block0 = vld1q_u8(src);
  uint8x16_t block1 = vld1q_u8(src + 16);
  uint8x16_t lb_hi = utf16fix_high_bytes<big_endian>(in - 1);
  uint8x16_t block_hi = utf16fix_high_bytes<big_endian>(block0, block1);
  uint8x16_t lb_masked = vandq_u8(lb_hi, vdupq_n_u8(0xfc));
  uint8x16_t block_masked = vandq_u8(block_hi, vdupq_n_u8(0xfc));
  uint8x16_t lb_is_high = vceqq_u8(lb_masked, vdupq_n_u8(0xd8));
  uint8x16_t block_is_low = vceqq_u8(block_masked, vdupq_n_u8(0xdc));

  uint8x16_t illseq = veorq_u8(lb_is_high, block_is_low);
  if (veq_non_zero(illseq)) {
    uint8x16_t lb_illseq, block_illseq;

    /* compute the cause of the illegal sequencing */
    lb_illseq = vbicq_u8(lb_is_high, block_is_low);
    block_illseq = vorrq_u8(vbicq_u8(block_is_low, lb_is_high),
                            vextq_u8(lb_illseq, vdupq_n_u8(0), 1));

    /* fix illegal sequencing in the lookback */
    if (vgetq_lane_u8(lb_illseq, 0) != 0) {
      out[-1] = replacement;
    }

    /* fix illegal sequencing in the main block */
    const uint8x16_t rep = utf16fix_replacement_bytes<big_endian>();
    block0 = vbslq_u8(vzip1q_u8(block_illseq, block_illseq), rep, block0);
    block1 = vbslq_u8(vzip2q_u8(block_illseq, block_illseq), rep, block1);

    vst1q_u8(dst, block0);
    vst1q_u8(dst + 16, block1);
  } else if (!inplace) {
    vst1q_u8(dst, block0);
    vst1q_u8(dst + 16, block1);
  }
}

simdutf_really_inline uint64_t get_mask(uint8x16_t illse0, uint8x16_t illse1,
                                        uint8x16_t illse2, uint8x16_t illse3) {
  const uint8_t bit_mask_bytes[16] = {0x01, 0x02, 0x4,  0x8,  0x10, 0x20,
                                      0x40, 0x80, 0x01, 0x02, 0x4,  0x8,
                                      0x10, 0x20, 0x40, 0x80};
  const uint8x16_t bit_mask = vld1q_u8(bit_mask_bytes);
  uint8x16_t sum0 =
      vpaddq_u8(vandq_u8(illse0, bit_mask), vandq_u8(illse1, bit_mask));
  uint8x16_t sum1 =
      vpaddq_u8(vandq_u8(illse2, bit_mask), vandq_u8(illse3, bit_mask));
  sum0 = vpaddq_u8(sum0, sum1);
  sum0 = vpaddq_u8(sum0, sum0);
  return vgetq_lane_u64(vreinterpretq_u64_u8(sum0), 0);
}

// The idea is to process 64 characters at a time, and if there is a mismatch
// we can fix it with a bit of scalar code. When the input is correct, this
// function might be faster than alternative implementations working on small
// blocks of input.
template <endianness big_endian, bool inplace>
simdutf_really_inline bool utf16fix_block64(char16_t *out, const char16_t *in,
                                            uint8x16_t &prev_lead,
                                            int &pair_blocks) {
  const uint8_t *src = reinterpret_cast<const uint8_t *>(in);
  const uint8x16_t b0 = vld1q_u8(src);
  const uint8x16_t b1 = vld1q_u8(src + 16);
  const uint8x16_t b2 = vld1q_u8(src + 32);
  const uint8x16_t b3 = vld1q_u8(src + 48);
  const uint8x16_t b4 = vld1q_u8(src + 64);
  const uint8x16_t b5 = vld1q_u8(src + 80);
  const uint8x16_t b6 = vld1q_u8(src + 96);
  const uint8x16_t b7 = vld1q_u8(src + 112);
  if (!inplace) {
    uint8_t *dst = reinterpret_cast<uint8_t *>(out);
    vst1q_u8(dst, b0);
    vst1q_u8(dst + 16, b1);
    vst1q_u8(dst + 32, b2);
    vst1q_u8(dst + 48, b3);
    vst1q_u8(dst + 64, b4);
    vst1q_u8(dst + 80, b5);
    vst1q_u8(dst + 96, b6);
    vst1q_u8(dst + 112, b7);
  }
  const uint8x16_t h0 = utf16fix_high_bytes<big_endian>(b0, b1);
  const uint8x16_t h1 = utf16fix_high_bytes<big_endian>(b2, b3);
  const uint8x16_t h2 = utf16fix_high_bytes<big_endian>(b4, b5);
  const uint8x16_t h3 = utf16fix_high_bytes<big_endian>(b6, b7);
  const uint8x16_t v_d8 = vdupq_n_u8(0xd8);
  if (pair_blocks == 0) {
    const uint8x16_t carry = vextq_u8(prev_lead, vdupq_n_u8(0), 15);
    const uint8x16_t smallest =
        vminq_u8(vminq_u8(vsubq_u8(h0, v_d8), vsubq_u8(h1, v_d8)),
                 vminq_u8(vsubq_u8(h2, v_d8), vsubq_u8(h3, v_d8)));
    if (vminvq_u8(vminq_u8(smallest, vmvnq_u8(carry))) >= 8) {
      prev_lead = vdupq_n_u8(0);
      return false;
    }
    pair_blocks = 8;
  } else {
    pair_blocks--;
  }
  const uint8x16_t v_fc = vdupq_n_u8(0xfc);
  const uint8x16_t v_dc = vdupq_n_u8(0xdc);
  const uint8x16_t top0 = vandq_u8(h0, v_fc);
  const uint8x16_t top1 = vandq_u8(h1, v_fc);
  const uint8x16_t top2 = vandq_u8(h2, v_fc);
  const uint8x16_t top3 = vandq_u8(h3, v_fc);
  const uint8x16_t lead0 = vceqq_u8(top0, v_d8);
  const uint8x16_t lead1 = vceqq_u8(top1, v_d8);
  const uint8x16_t lead2 = vceqq_u8(top2, v_d8);
  const uint8x16_t lead3 = vceqq_u8(top3, v_d8);
  const uint8x16_t low0 = vceqq_u8(top0, v_dc);
  const uint8x16_t illse0 = veorq_u8(vextq_u8(prev_lead, lead0, 15), low0);
  const uint8x16_t low1 = vceqq_u8(top1, v_dc);
  const uint8x16_t illse1 = veorq_u8(vextq_u8(lead0, lead1, 15), low1);
  const uint8x16_t low2 = vceqq_u8(top2, v_dc);
  const uint8x16_t illse2 = veorq_u8(vextq_u8(lead1, lead2, 15), low2);
  const uint8x16_t low3 = vceqq_u8(top3, v_dc);
  const uint8x16_t illse3 = veorq_u8(vextq_u8(lead2, lead3, 15), low3);
  prev_lead = lead3;
  if (veq_non_zero(
          vorrq_u8(vorrq_u8(illse0, illse1), vorrq_u8(illse2, illse3)))) {
    const char16_t replacement = scalar::utf16::replacement<big_endian>();
    uint64_t matches = get_mask(illse0, illse1, illse2, illse3);
    if (count_ones(matches) > 8) {
      const uint8x16_t rep = utf16fix_replacement_bytes<big_endian>();
      const uint8x16_t lone_low0 = vandq_u8(illse0, low0);
      const uint8x16_t lone_low1 = vandq_u8(illse1, low1);
      const uint8x16_t lone_low2 = vandq_u8(illse2, low2);
      const uint8x16_t lone_low3 = vandq_u8(illse3, low3);
      const uint8x16_t after_high0 = vbicq_u8(illse0, low0);
      const uint8x16_t after_high1 = vbicq_u8(illse1, low1);
      const uint8x16_t after_high2 = vbicq_u8(illse2, low2);
      const uint8x16_t after_high3 = vbicq_u8(illse3, low3);
      const uint8x16_t fix0 =
          vorrq_u8(lone_low0, vextq_u8(after_high0, after_high1, 1));
      const uint8x16_t fix1 =
          vorrq_u8(lone_low1, vextq_u8(after_high1, after_high2, 1));
      const uint8x16_t fix2 =
          vorrq_u8(lone_low2, vextq_u8(after_high2, after_high3, 1));
      const uint8x16_t fix3 =
          vorrq_u8(lone_low3, vextq_u8(after_high3, vdupq_n_u8(0), 1));
      if (vgetq_lane_u8(after_high0, 0) != 0) {
        out[-1] = replacement;
      }
      uint8_t *dst = reinterpret_cast<uint8_t *>(out);
      vst1q_u8(dst, vbslq_u8(vzip1q_u8(fix0, fix0), rep, b0));
      vst1q_u8(dst + 16, vbslq_u8(vzip2q_u8(fix0, fix0), rep, b1));
      vst1q_u8(dst + 32, vbslq_u8(vzip1q_u8(fix1, fix1), rep, b2));
      vst1q_u8(dst + 48, vbslq_u8(vzip2q_u8(fix1, fix1), rep, b3));
      vst1q_u8(dst + 64, vbslq_u8(vzip1q_u8(fix2, fix2), rep, b4));
      vst1q_u8(dst + 80, vbslq_u8(vzip2q_u8(fix2, fix2), rep, b5));
      vst1q_u8(dst + 96, vbslq_u8(vzip1q_u8(fix3, fix3), rep, b6));
      vst1q_u8(dst + 112, vbslq_u8(vzip2q_u8(fix3, fix3), rep, b7));
      return true;
    }
    // Given that ARM has a fast bitreverse instruction, we can
    // reverse once and then use clz to find the first bit set.
    // It is how it is done in simdjson and *might* be beneficial.
    //
    // We might also proceed in reverse to reduce the RAW hazard,
    // but it might require more instructions.
    while (matches != 0) {
      int r = trailing_zeroes(matches); // generates rbit + clz
      // Either we have a high surrogate followed by a non-low surrogate
      // or we have a low surrogate not preceded by a high surrogate.
      bool is_low = scalar::utf16::is_low_surrogate<big_endian>(in[r]);
      out[r - !is_low] = replacement;
      matches = clear_least_significant_bit(matches);
    }
    return true;
  }
  return false;
}

// The pair runs and the longer wait before looking for text without surrogates
// follow rogue-unit by Yagiz Nizipli (@anonrig):
// https://github.com/anonrig/rogue-unit
template <endianness big_endian>
simdutf_never_inline size_t utf16_skip_paired_runs(const char16_t *in, size_t n,
                                                   uint8x16_t &prev_lead,
                                                   bool &paired) {
  constexpr size_t max_runs = 64;
  uint8x16_t last = prev_lead;
  size_t i = 0;
  paired = true;
  for (size_t runs = 1; n - i >= 512;
       runs = runs < max_runs ? runs * 4 : runs) {
    for (size_t r = 0; r < runs && n - i >= 512; r++) {
      const size_t blocks = n - i >= 1024 ? 16 : 8;
      uint8x16_t lead = last;
      if (!arm_utf16_all_paired<big_endian>(in + i, blocks, lead)) {
        paired = false;
        prev_lead = last;
        return i;
      }
      last = lead;
      i += blocks * 64;
    }
    if (n - i >= 128 && arm_utf16_no_surrogate_128<big_endian>(in + i, last)) {
      break;
    }
  }
  prev_lead = last;
  return i;
}

template <endianness big_endian>
simdutf_never_inline void utf16fix_in_place_long(char16_t *buf, size_t n) {
  constexpr size_t calm_units = 128 * 64;
  size_t i = 0;
  uint8x16_t prev_lead = vdupq_n_u8(0);
  size_t calm = 0;
  size_t pairs_end = n;
  int pair_blocks = 0;
  while (i + 64 <= n) {
    const bool screened = pair_blocks == 0;
    const bool fixed = utf16fix_block64<big_endian, true>(
        buf + i, buf + i, prev_lead, pair_blocks);
    i += 64;
    if (fixed) {
      calm = i + calm_units;
      if (screened && pairs_end != i - 64) {
        pair_blocks = 0;
      }
      pairs_end = i;
    } else if (screened && pair_blocks != 0) {
      if (pairs_end == i - 64 && i >= calm && n - i >= 512) {
        bool paired;
        i += utf16_skip_paired_runs<big_endian>(buf + i, n - i, prev_lead,
                                                paired);
        pair_blocks = 0;
        if (!paired) {
          calm = i + calm_units;
          pair_blocks = 8;
        }
      }
      pairs_end = i + size_t(pair_blocks) * 64;
    }
  }
  for (; i + 16 < n; i += 16) {
    utf16fix_block<big_endian, true>(buf + i, buf + i);
  }
  if (i < n) {
    utf16fix_block<big_endian, true>(buf + n - 16, buf + n - 16);
  }
  if (scalar::utf16::is_high_surrogate<big_endian>(buf[n - 1])) {
    buf[n - 1] = scalar::utf16::replacement<big_endian>();
  }
}

template <endianness big_endian>
void utf16fix_neon_64bits(const char16_t *in, size_t n, char16_t *out) {
  const char16_t replacement = scalar::utf16::replacement<big_endian>();
  if (n < 17) {
    return scalar::utf16::to_well_formed_utf16<big_endian>(in, n, out);
  }
  if (in == out && n >= 1024) {
    utf16fix_in_place_long<big_endian>(out, n);
    return;
  }
  size_t i = 0;
  uint8x16_t prev_lead = vdupq_n_u8(0);
  int pair_blocks = 0;

  /* duplicate code to have the compiler specialise utf16fix_block() */
  if (in == out) {
    for (; i + 64 <= n; i += 64) {
      utf16fix_block64<big_endian, true>(out + i, in + i, prev_lead,
                                         pair_blocks);
    }
    if (i == 0) {
      out[0] = scalar::utf16::is_low_surrogate<big_endian>(in[0]) ? replacement
                                                                  : in[0];
      i = 1;
    }
    for (; i + 16 < n; i += 16) {
      utf16fix_block<big_endian, true>(out + i, in + i);
    }

    /* tbd: find carry */
    if (i < n) {
      utf16fix_block<big_endian, true>(out + n - 16, in + n - 16);
    }
  } else {
    for (; i + 64 <= n; i += 64) {
      utf16fix_block64<big_endian, false>(out + i, in + i, prev_lead,
                                          pair_blocks);
    }
    if (i == 0) {
      out[0] = scalar::utf16::is_low_surrogate<big_endian>(in[0]) ? replacement
                                                                  : in[0];
      i = 1;
    }
    for (; i + 16 < n; i += 16) {
      utf16fix_block<big_endian, false>(out + i, in + i);
    }

    if (i < n) {
      utf16fix_block<big_endian, false>(out + n - 16, in + n - 16);
    }
  }
  out[n - 1] = scalar::utf16::is_high_surrogate<big_endian>(out[n - 1])
                   ? replacement
                   : out[n - 1];
}
