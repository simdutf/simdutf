namespace simdutf {
namespace SIMDUTF_IMPLEMENTATION {
namespace {
namespace utf8_validation {

struct utf8_vector_ops {
  static constexpr size_t vectors_per_block = 2;
  static constexpr bool align = true;
  // Shorter inputs are left to the other validator.
  static constexpr size_t min_length = 512;
  static constexpr size_t max_single_pass = 0;
  // How many non-ASCII blocks in a row start a run, and the length of runs.
  static constexpr size_t streak_to_run = 1;
  static constexpr size_t first_run = 2;
  static constexpr size_t max_run = 4;
  using vec = simd8<uint8_t>;
  struct tables {};
  simdutf_really_inline static tables load_tables() { return {}; }
  simdutf_really_inline static vec load(const uint8_t *p) {
    return vec::load(p);
  }
  simdutf_really_inline static vec splat(uint8_t b) { return vec::splat(b); }
  simdutf_really_inline static vec bit_or(vec a, vec b) { return a | b; }
  simdutf_really_inline static vec bit_xor(vec a, vec b) { return a ^ b; }
  simdutf_really_inline static vec max(vec a, vec b) {
    return _mm256_max_epu8(a, b);
  }
  simdutf_really_inline static vec min(vec a, vec b) {
    return _mm256_min_epu8(a, b);
  }
  simdutf_really_inline static vec equal(vec a, vec b) {
    return _mm256_cmpeq_epi8(a, b);
  }
  simdutf_really_inline static vec saturating_sub(vec a, vec b) {
    return a.saturating_sub(b);
  }
  simdutf_really_inline static vec saturating_add_signed(vec a, vec b) {
    return _mm256_adds_epi8(a, b);
  }
  template <int N> simdutf_really_inline static vec shift_in_zeros(vec a) {
    return a.prev<N>(vec::zero());
  }
  simdutf_really_inline static bool all_below(vec a, uint8_t limit) {
    return limit == 0x80
               ? a.is_ascii()
               : a.saturating_sub(vec::splat(limit - 0x80)).is_ascii();
  }
  simdutf_really_inline static bool any(vec a) {
    return a.any_bits_set_anywhere();
  }
  simdutf_really_inline static vec incomplete(vec a) {
    return is_incomplete(a);
  }
  simdutf_really_inline static vec errors(const tables &, vec v, vec p1, vec p2,
                                          vec p3) {
    const vec needed = vec(must_be_2_3_continuation(p2, p3)) & vec::splat(0x80);
    return needed ^ check_special_cases(v, p1);
  }
  simdutf_really_inline static bool all_ascii(vec a, vec b, vec c, vec d) {
    return all_below(max(max(a, b), max(c, d)), 0x80);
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
