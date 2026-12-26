namespace simdutf {
namespace SIMDUTF_IMPLEMENTATION {
namespace {
namespace utf8_validation {

struct arm_utf8_tables {
  uint8x16_t byte_1_high, byte_1_low, byte_2_high;
};

simdutf_really_inline arm_utf8_tables arm_utf8_load_tables() {
  constexpr uint8_t TWO_CONTS = 1 << 0, TOO_LONG = 1 << 1, OVERLONG_3 = 1 << 2,
                    TOO_LARGE = 1 << 3, SURROGATE = 1 << 4, OVERLONG_2 = 1 << 5,
                    TOO_LARGE_1000 = 1 << 6, OVERLONG_4 = 1 << 6,
                    TOO_SHORT = 1 << 7;
  constexpr uint8_t CARRY = TOO_SHORT | TOO_LONG | TWO_CONTS;
  constexpr uint8_t LARGE = CARRY | TOO_LARGE | TOO_LARGE_1000;
  constexpr uint8_t CONT = TOO_LONG | OVERLONG_2 | TWO_CONTS;
  static const uint8_t t[48] = {TOO_LONG,
                                TOO_LONG,
                                TOO_LONG,
                                TOO_LONG,
                                TOO_LONG,
                                TOO_LONG,
                                TOO_LONG,
                                TOO_LONG,
                                TWO_CONTS,
                                TWO_CONTS,
                                TWO_CONTS,
                                TWO_CONTS,
                                TOO_SHORT | OVERLONG_2,
                                TOO_SHORT,
                                TOO_SHORT | OVERLONG_3 | SURROGATE,
                                TOO_SHORT | TOO_LARGE | TOO_LARGE_1000 |
                                    OVERLONG_4,

                                CARRY | OVERLONG_3 | OVERLONG_2 | OVERLONG_4,
                                CARRY | OVERLONG_2,
                                CARRY,
                                CARRY,
                                CARRY | TOO_LARGE,
                                LARGE,
                                LARGE,
                                LARGE,
                                LARGE,
                                LARGE,
                                LARGE,
                                LARGE,
                                LARGE,
                                LARGE | SURROGATE,
                                LARGE,
                                LARGE,

                                TOO_SHORT,
                                TOO_SHORT,
                                TOO_SHORT,
                                TOO_SHORT,
                                TOO_SHORT,
                                TOO_SHORT,
                                TOO_SHORT,
                                TOO_SHORT,
                                CONT | OVERLONG_3 | TOO_LARGE_1000 | OVERLONG_4,
                                CONT | OVERLONG_3 | TOO_LARGE,
                                CONT | SURROGATE | TOO_LARGE,
                                CONT | SURROGATE | TOO_LARGE,
                                TOO_SHORT,
                                TOO_SHORT,
                                TOO_SHORT,
                                TOO_SHORT};
  return {vld1q_u8(t), vld1q_u8(t + 16), vld1q_u8(t + 32)};
}

simdutf_really_inline uint8x16_t arm_utf8_errors(const arm_utf8_tables &t,
                                                 uint8x16_t v, uint8x16_t p1,
                                                 uint8x16_t p2, uint8x16_t p3) {
  const uint8x16_t pairs =
      vandq_u8(vandq_u8(vqtbl1q_u8(t.byte_1_high, vshrq_n_u8(p1, 4)),
                        vqtbl1q_u8(t.byte_1_low, vandq_u8(p1, vdupq_n_u8(15)))),
               vqtbl1q_u8(t.byte_2_high, vshrq_n_u8(v, 4)));
  const uint8x16_t must23 =
      vorrq_u8(vcgeq_u8(p2, vdupq_n_u8(0xe0)), vcgeq_u8(p3, vdupq_n_u8(0xf0)));
  return vaddq_u8(pairs, must23);
}

struct utf8_vector_ops {
  static constexpr size_t vectors_per_block = 4;
  static constexpr bool align = false;
  static constexpr size_t min_length = 0;
  static constexpr size_t max_single_pass = 0;
  // How many non-ASCII blocks in a row start a run, and the length of runs.
  static constexpr size_t streak_to_run = 5;
  static constexpr size_t first_run = 2;
  static constexpr size_t max_run = 16;
  using vec = uint8x16_t;
  using tables = arm_utf8_tables;
  simdutf_really_inline static tables load_tables() {
    return arm_utf8_load_tables();
  }
  simdutf_really_inline static vec load(const uint8_t *p) {
    return vld1q_u8(p);
  }
  simdutf_really_inline static vec splat(uint8_t b) { return vdupq_n_u8(b); }
  simdutf_really_inline static vec bit_or(vec a, vec b) {
    return vorrq_u8(a, b);
  }
  simdutf_really_inline static vec bit_xor(vec a, vec b) {
    return veorq_u8(a, b);
  }
  simdutf_really_inline static vec max(vec a, vec b) { return vmaxq_u8(a, b); }
  simdutf_really_inline static vec min(vec a, vec b) { return vminq_u8(a, b); }
  simdutf_really_inline static vec equal(vec a, vec b) {
    return vceqq_u8(a, b);
  }
  simdutf_really_inline static vec saturating_sub(vec a, vec b) {
    return vqsubq_u8(a, b);
  }
  simdutf_really_inline static vec saturating_add_signed(vec a, vec b) {
    return vreinterpretq_u8_s8(
        vqaddq_s8(vreinterpretq_s8_u8(a), vreinterpretq_s8_u8(b)));
  }
  template <int N> simdutf_really_inline static vec shift_in_zeros(vec a) {
    return vextq_u8(vdupq_n_u8(0), a, 16 - N);
  }
  simdutf_really_inline static bool all_below(vec a, uint8_t limit) {
    return vmaxvq_u8(a) < limit;
  }
  simdutf_really_inline static bool any(vec a) {
    const uint32x4_t folded = vreinterpretq_u32_u8(a);
    return vgetq_lane_u64(vreinterpretq_u64_u32(vpmaxq_u32(folded, folded)),
                          0) != 0;
  }
  simdutf_really_inline static vec incomplete(vec a) {
    return is_incomplete(a);
  }
  simdutf_really_inline static vec errors(const tables &t, vec v, vec p1,
                                          vec p2, vec p3) {
    return arm_utf8_errors(t, v, p1, p2, p3);
  }
  simdutf_really_inline static vec first_errors(const tables &t, vec v) {
    return errors(t, v, shift_in_zeros<1>(v), shift_in_zeros<2>(v),
                  shift_in_zeros<3>(v));
  }
  simdutf_really_inline static vec errors(const tables &t, const uint8_t *p,
                                          vec v, vec) {
    return errors(t, v, load(p - 1), load(p - 2), load(p - 3));
  }
};

} // namespace utf8_validation
} // unnamed namespace
} // namespace SIMDUTF_IMPLEMENTATION
} // namespace simdutf
