namespace simdutf {
namespace SIMDUTF_IMPLEMENTATION {
namespace {
namespace utf8_validation {

struct utf8_vector_ops {
  static constexpr size_t vectors_per_block = 2;
  static constexpr bool align = true;
  static constexpr size_t min_length = 0;
  static constexpr size_t max_single_pass = 1024;
  // How many non-ASCII blocks in a row start a run, and the length of runs.
  static constexpr size_t streak_to_run = 1;
  static constexpr size_t first_run = 2;
  static constexpr size_t max_run = 4;
  using vec = __m512i;
  using tables = __m512i;
  simdutf_really_inline static tables load_tables() {
    return _mm512_load_si512(
        (const __m512i *)utf8_fast_validation::second_bounds);
  }
  simdutf_really_inline static vec load(const uint8_t *p) {
    return _mm512_loadu_si512((const __m512i *)p);
  }
  simdutf_really_inline static vec splat(uint8_t b) {
    return _mm512_set1_epi8(char(b));
  }
  simdutf_really_inline static vec bit_or(vec a, vec b) {
    return _mm512_or_si512(a, b);
  }
  simdutf_really_inline static vec bit_xor(vec a, vec b) {
    return _mm512_xor_si512(a, b);
  }
  simdutf_really_inline static vec max(vec a, vec b) {
    return _mm512_max_epu8(a, b);
  }
  simdutf_really_inline static vec min(vec a, vec b) {
    return _mm512_min_epu8(a, b);
  }
  simdutf_really_inline static vec equal(vec a, vec b) {
    return _mm512_movm_epi8(_mm512_cmpeq_epi8_mask(a, b));
  }
  simdutf_really_inline static vec saturating_sub(vec a, vec b) {
    return _mm512_subs_epu8(a, b);
  }
  simdutf_really_inline static vec saturating_add_signed(vec a, vec b) {
    return _mm512_adds_epi8(a, b);
  }
  template <int N> simdutf_really_inline static vec shift_in_zeros(vec a) {
    return prev<N>(a, _mm512_setzero_si512());
  }
  simdutf_really_inline static bool all_below(vec a, uint8_t limit) {
    return limit == 0x80 ? _mm512_movepi8_mask(a) == 0
                         : _mm512_cmpge_epu8_mask(a, splat(limit)) == 0;
  }
  // The sign bits mark errors.
  simdutf_really_inline static bool any(vec a) {
    return _mm512_movepi8_mask(a) != 0;
  }
  simdutf_really_inline static vec incomplete(vec a) {
    return _mm512_subs_epu8(a,
                            _mm512_setr_epi64(-1, -1, -1, -1, -1, -1, -1,
                                              int64_t(0x406070ffffffffffULL)));
  }
  simdutf_really_inline static vec errors(const tables &bounds, vec v, vec p1,
                                          vec p2, vec p3) {
    const vec lead = _mm512_subs_epu8(p1, splat(0x40));
    const vec expected =
        _mm512_ternarylogic_epi32(lead, _mm512_subs_epu8(p2, splat(0x60)),
                                  _mm512_subs_epu8(p3, splat(0x70)), 0xfe);
    const vec mismatch = _mm512_ternarylogic_epi32(
        v, _mm512_add_epi8(v, splat(0x40)), expected, 0x6a);
    const vec delta = _mm512_sub_epi8(v, _mm512_permutexvar_epi8(p1, bounds));
    return _mm512_ternarylogic_epi32(delta, lead, mismatch, 0xea);
  }
  simdutf_really_inline static bool all_ascii(vec a, vec b, vec c, vec d) {
    return all_below(bit_or(bit_or(a, b), bit_or(c, d)), 0x80);
  }
  simdutf_really_inline static vec first_errors(const tables &t, vec v) {
    return errors(t, v, shift_in_zeros<1>(v), shift_in_zeros<2>(v),
                  shift_in_zeros<3>(v));
  }
  simdutf_really_inline static vec errors_after(const tables &t, vec v,
                                                vec before) {
    return errors(t, v, prev<1>(v, before), prev<2>(v, before),
                  prev<3>(v, before));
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
