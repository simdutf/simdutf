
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

// Stores 16 code units, replacing those that are marked in `fix`.
template <endianness big_endian>
simdutf_really_inline void utf16fix_store_16(char16_t *out, uint8x16_t block0,
                                             uint8x16_t block1,
                                             uint8x16_t fix) {
  uint8_t *dst = reinterpret_cast<uint8_t *>(out);
  if (match_system(big_endian)) {
    // A surrogate is less than U+FFFD.
    const uint8x16_t fix_low = vandq_u8(fix, vdupq_n_u8(0xfd));
    const uint16x8_t rep0 = vreinterpretq_u16_u8(vzip1q_u8(fix_low, fix));
    const uint16x8_t rep1 = vreinterpretq_u16_u8(vzip2q_u8(fix_low, fix));
    block0 =
        vreinterpretq_u8_u16(vmaxq_u16(vreinterpretq_u16_u8(block0), rep0));
    block1 =
        vreinterpretq_u8_u16(vmaxq_u16(vreinterpretq_u16_u8(block1), rep1));
  } else {
    const uint8x16_t rep = utf16fix_replacement_bytes<big_endian>();
    block0 = vbslq_u8(vzip1q_u8(fix, fix), rep, block0);
    block1 = vbslq_u8(vzip2q_u8(fix, fix), rep, block1);
  }
  vst1q_u8(dst, block0);
  vst1q_u8(dst + 16, block1);
}

// Copies runs of up to 256 code units from the block at i, and replaces the
// lone surrogates without branches, until a run has none or less than a block
// is left. Returns the new i. The code unit before is replaced if needed.
template <endianness big_endian>
simdutf_never_inline size_t utf16fix_repair(char16_t *out, const char16_t *in,
                                            size_t i, size_t n) {
  constexpr size_t max_run = 256;
  const uint8x16_t v_fc = vdupq_n_u8(0xfc);
  const uint8x16_t v_d8 = vdupq_n_u8(0xd8);
  const uint8x16_t v_dc = vdupq_n_u8(0xdc);
  uint8x16_t prev_lead = vdupq_n_u8(0);
  if (i != 0 && scalar::utf16::is_high_surrogate<big_endian>(out[i - 1])) {
    if (scalar::utf16::is_low_surrogate<big_endian>(in[i])) {
      prev_lead = vdupq_n_u8(0xff);
    } else {
      out[i - 1] = scalar::utf16::replacement<big_endian>();
    }
  }
  uint8x16_t fixed;
  do {
    const size_t left = (n - i) / 64 * 64;
    const size_t last = i + (left < max_run ? left : max_run) - 16;
    const uint8_t *src = reinterpret_cast<const uint8_t *>(in + i);
    uint8x16_t block0 = vld1q_u8(src);
    uint8x16_t block1 = vld1q_u8(src + 16);
    uint8x16_t top =
        vandq_u8(utf16fix_high_bytes<big_endian>(block0, block1), v_fc);
    uint8x16_t lead = vceqq_u8(top, v_d8);
    uint8x16_t low = vceqq_u8(top, v_dc);
    fixed = vdupq_n_u8(0);
    for (; i != last; i += 16) {
      src = reinterpret_cast<const uint8_t *>(in + i + 16);
      const uint8x16_t next0 = vld1q_u8(src);
      const uint8x16_t next1 = vld1q_u8(src + 16);
      top = vandq_u8(utf16fix_high_bytes<big_endian>(next0, next1), v_fc);
      const uint8x16_t next_lead = vceqq_u8(top, v_d8);
      const uint8x16_t next_low = vceqq_u8(top, v_dc);
      const uint8x16_t fix =
          vorrq_u8(vqsubq_u8(low, vextq_u8(prev_lead, lead, 15)),
                   vqsubq_u8(lead, vextq_u8(low, next_low, 1)));
      fixed = vorrq_u8(fixed, fix);
      utf16fix_store_16<big_endian>(out + i, block0, block1, fix);
      block0 = next0;
      block1 = next1;
      prev_lead = lead;
      lead = next_lead;
      low = next_low;
    }
    const bool paired =
        i + 16 < n && scalar::utf16::is_low_surrogate<big_endian>(in[i + 16]);
    const uint8x16_t fix = vorrq_u8(
        vqsubq_u8(low, vextq_u8(prev_lead, lead, 15)),
        vqsubq_u8(lead, vextq_u8(low, vdupq_n_u8(paired ? 0xff : 0), 1)));
    fixed = vorrq_u8(fixed, fix);
    utf16fix_store_16<big_endian>(out + i, block0, block1, fix);
    prev_lead = lead;
    i += 16;
  } while (n - i >= 64 && veq_non_zero(fixed));
  return i;
}

template <endianness big_endian>
simdutf_really_inline uint8x16_t utf16fix_lead_before(const char16_t *out) {
  return vdupq_n_u8(scalar::utf16::is_high_surrogate<big_endian>(out[-1]) ? 0xff
                                                                          : 0);
}

// `many`: the block has several lone surrogates, and utf16fix_repair has to
// process it.
enum class utf16fix_status { clean, fixed, many };

// The idea is to process 64 characters at a time, and if there is a mismatch
// we can fix it with a bit of scalar code. When the input is correct, this
// function might be faster than alternative implementations working on small
// blocks of input.
template <endianness big_endian, bool inplace>
simdutf_really_inline utf16fix_status utf16fix_block64(char16_t *out,
                                                       const char16_t *in,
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
      return utf16fix_status::clean;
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
    const uint64_t matches = get_mask(illse0, illse1, illse2, illse3);
    if (clear_least_significant_bit(matches) != 0) {
      return utf16fix_status::many;
    }
    int r = trailing_zeroes(matches); // generates rbit + clz
    // Either we have a high surrogate followed by a non-low surrogate
    // or we have a low surrogate not preceded by a high surrogate.
    bool is_low = scalar::utf16::is_low_surrogate<big_endian>(in[r]);
    out[r - !is_low] = replacement;
    return utf16fix_status::fixed;
  }
  return utf16fix_status::clean;
}

// The pair runs and the longer wait before looking for text without surrogates
// follow rogue-unit by Yagiz Nizipli (@anonrig):
// https://github.com/anonrig/rogue-unit
template <endianness big_endian>
simdutf_never_inline void utf16fix_in_place_long(char16_t *buf, size_t n) {
  constexpr size_t calm_units = 2048;
  constexpr size_t max_run = 16;
  constexpr size_t max_patience = 512;
  size_t i = 0;
  size_t calm = 0;
  size_t patience = 1;
  int pair_blocks = 0;
  uint8x16_t prev_lead = vdupq_n_u8(0);
  while (n - i >= 64) {
    if (i < calm || n - i < 128) {
      do {
        const utf16fix_status status = utf16fix_block64<big_endian, true>(
            buf + i, buf + i, prev_lead, pair_blocks);
        if (status == utf16fix_status::many) {
          i = utf16fix_repair<big_endian>(buf, buf, i, n);
          prev_lead = utf16fix_lead_before<big_endian>(buf + i);
          calm = i + calm_units;
          continue;
        }
        if (status == utf16fix_status::fixed) {
          calm = i + calm_units;
        }
        i += 64;
      } while (i < calm && n - i >= 64);
      continue;
    }
    const size_t start = i;
    while (n - i >= 128 &&
           arm_utf16_no_surrogate_128<big_endian>(buf + i, prev_lead)) {
      prev_lead = vdupq_n_u8(0);
      i += 128;
    }
    patience = i - start < 256 ? patience * 4 : 2;
    patience = patience < max_patience ? patience : max_patience;
    size_t left = (n - i) / 128 * 2;
    left = left < patience ? left : patience;
    const size_t longest = patience == 4 ? 2 : max_run;
    while (left != 0) {
      const size_t run = left < longest ? left : longest;
      uint8x16_t lead = prev_lead;
      if (!arm_utf16_all_paired<big_endian>(buf + i, run, lead)) {
        calm = i + calm_units;
        pair_blocks = int(run);
        patience = 1;
        break;
      }
      prev_lead = lead;
      i += run * 64;
      left -= run;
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

template <endianness big_endian, bool inplace>
void utf16fix_repair_rest(const char16_t *in, size_t n, char16_t *out,
                          size_t i);

// The first repair and everything after it are in utf16fix_repair_rest, so that
// this function calls nothing when there are few errors.
template <endianness big_endian, bool inplace, bool repaired>
simdutf_really_inline void utf16fix_rest(const char16_t *in, size_t n,
                                         char16_t *out, size_t i,
                                         uint8x16_t prev_lead) {
  const char16_t replacement = scalar::utf16::replacement<big_endian>();
  int pair_blocks = 0;
  while (i + 64 <= n) {
    if (utf16fix_block64<big_endian, inplace>(
            out + i, in + i, prev_lead, pair_blocks) == utf16fix_status::many) {
      if (!repaired) {
        return utf16fix_repair_rest<big_endian, inplace>(in, n, out, i);
      }
      i = utf16fix_repair<big_endian>(out, in, i, n);
      prev_lead = utf16fix_lead_before<big_endian>(out + i);
    } else {
      i += 64;
    }
  }
  if (i == 0) {
    out[0] = scalar::utf16::is_low_surrogate<big_endian>(in[0]) ? replacement
                                                                : in[0];
    i = 1;
  }
  for (; i + 16 < n; i += 16) {
    utf16fix_block<big_endian, inplace>(out + i, in + i);
  }
  if (i < n) {
    utf16fix_block<big_endian, inplace>(out + n - 16, in + n - 16);
  }
  out[n - 1] = scalar::utf16::is_high_surrogate<big_endian>(out[n - 1])
                   ? replacement
                   : out[n - 1];
}

template <endianness big_endian, bool inplace>
simdutf_never_inline void utf16fix_repair_rest(const char16_t *in, size_t n,
                                               char16_t *out, size_t i) {
  i = utf16fix_repair<big_endian>(out, in, i, n);
  utf16fix_rest<big_endian, inplace, true>(
      in, n, out, i, utf16fix_lead_before<big_endian>(out + i));
}

template <endianness big_endian>
simdutf_really_inline uint8x16_t utf16fix_copy_16(const char16_t *in,
                                                  char16_t *out,
                                                  uint8x16_t mismatches,
                                                  uint8x16_t &prev_lead) {
  const uint8x16_t a = vld1q_u8(reinterpret_cast<const uint8_t *>(in));
  const uint8x16_t b = vld1q_u8(reinterpret_cast<const uint8_t *>(in + 8));
  vst1q_u8(reinterpret_cast<uint8_t *>(out), a);
  vst1q_u8(reinterpret_cast<uint8_t *>(out + 8), b);
  const uint8x16_t top =
      vandq_u8(utf16fix_high_bytes<big_endian>(a, b), vdupq_n_u8(0xfc));
  const uint8x16_t lead = vceqq_u8(top, vdupq_n_u8(0xd8));
  const uint8x16_t low = vceqq_u8(top, vdupq_n_u8(0xdc));
  mismatches = vabaq_u8(mismatches, vextq_u8(prev_lead, lead, 15), low);
  prev_lead = lead;
  return mismatches;
}

template <endianness big_endian>
simdutf_really_inline bool utf16fix_copy_pairs(const char16_t *in,
                                               char16_t *out, size_t blocks,
                                               uint8x16_t &prev_lead) {
  uint8x16_t e0 = vdupq_n_u8(0);
  uint8x16_t e1 = e0, e2 = e0, e3 = e0;
  for (size_t b = 0; b < blocks; b++, in += 64, out += 64) {
    e0 = utf16fix_copy_16<big_endian>(in, out, e0, prev_lead);
    e1 = utf16fix_copy_16<big_endian>(in + 16, out + 16, e1, prev_lead);
    e2 = utf16fix_copy_16<big_endian>(in + 32, out + 32, e2, prev_lead);
    e3 = utf16fix_copy_16<big_endian>(in + 48, out + 48, e3, prev_lead);
  }
  return !veq_non_zero(vorrq_u8(vorrq_u8(e0, e1), vorrq_u8(e2, e3)));
}

template <endianness big_endian>
simdutf_never_inline void utf16fix_copy_long(const char16_t *in, size_t n,
                                             char16_t *out) {
  constexpr size_t calm_units = 2048;
  constexpr size_t max_run = 16;
  constexpr size_t max_patience = 512;
  size_t i = 0;
  size_t calm = 0;
  size_t seen = 0;
  size_t patience = 4;
  int pair_blocks = 0;
  uint8x16_t prev_lead = vdupq_n_u8(0);
  while (n - i >= 64) {
    const utf16fix_status status = utf16fix_block64<big_endian, false>(
        out + i, in + i, prev_lead, pair_blocks);
    if (status == utf16fix_status::many) {
      i = utf16fix_repair<big_endian>(out, in, i, n);
      prev_lead = utf16fix_lead_before<big_endian>(out + i);
      calm = i + calm_units;
      continue;
    }
    i += 64;
    if (status == utf16fix_status::fixed) {
      calm = i + calm_units;
      continue;
    }
    if (pair_blocks != 8) {
      continue;
    }
    const size_t since = i - seen;
    seen = i;
    if (since > 640 || i < calm) {
      patience = 4;
      continue;
    }
    patience *= 4;
    patience = patience < max_patience ? patience : max_patience;
    size_t left = (n - i) / 64;
    left = left < patience ? left : patience;
    pair_blocks = 0;
    size_t longest = 4;
    while (left != 0) {
      const size_t run = left < longest ? left : longest;
      longest = longest < max_run ? longest * 2 : max_run;
      uint8x16_t lead = prev_lead;
      if (!utf16fix_copy_pairs<big_endian>(in + i, out + i, run, lead)) {
        calm = i + calm_units;
        pair_blocks = int(run);
        break;
      }
      prev_lead = lead;
      i += run * 64;
      left -= run;
    }
    seen = i;
  }
  for (; i + 16 < n; i += 16) {
    utf16fix_block<big_endian, false>(out + i, in + i);
  }
  if (i < n) {
    utf16fix_block<big_endian, false>(out + n - 16, in + n - 16);
  }
  if (scalar::utf16::is_high_surrogate<big_endian>(out[n - 1])) {
    out[n - 1] = scalar::utf16::replacement<big_endian>();
  }
}

template <endianness big_endian>
void utf16fix_neon_64bits(const char16_t *in, size_t n, char16_t *out) {
  if (n < 17) {
    return scalar::utf16::to_well_formed_utf16<big_endian>(in, n, out);
  }
  if (in == out) {
    if (n >= 1024) {
      return utf16fix_in_place_long<big_endian>(out, n);
    }
    return utf16fix_rest<big_endian, true, false>(in, n, out, 0, vdupq_n_u8(0));
  }
  if (n >= 1024) {
    return utf16fix_copy_long<big_endian>(in, n, out);
  }
  utf16fix_rest<big_endian, false, false>(in, n, out, 0, vdupq_n_u8(0));
}
