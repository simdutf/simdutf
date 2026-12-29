// The goal of these tests is to trigger the case when a low surrogate (the
// first one) is the last char handled by a vectorized code, and the remaining
// single one char16_t is passed to scalar code.

#include "simdutf.h"

#include <tests/helpers/compiletime_conversions.h>
#include <tests/helpers/fixed_string.h>
#include <tests/helpers/test.h>

#include <vector>

TEST(utf16le_surrogate_pair) {
  for (size_t size = 0; size < 512; size++) {
    std::vector<uint8_t> input(size * 2, 0);

    // low surrogate
    input.push_back(0x01);
    input.push_back(0xd8);

    // high surrogate
    input.push_back(0x01);
    input.push_back(0xdc);

    const size_t want = size + 4;
    const size_t got = implementation.utf8_length_from_utf16le(
        reinterpret_cast<const char16_t *>(input.data()), input.size() / 2);

    ASSERT_EQUAL(want, got);

    const simdutf::result got_with_replacement =
        implementation.utf8_length_from_utf16le_with_replacement(
            reinterpret_cast<const char16_t *>(input.data()), input.size() / 2);
    ASSERT_EQUAL(want, got_with_replacement.count);
    ASSERT_EQUAL(simdutf::SURROGATE, got_with_replacement.error);
  }
}

TEST(utf16be_surrogate_pair) {
  for (size_t size = 0; size < 512; size++) {
    std::vector<uint8_t> input(size * 2, 0);

    // low surrogate
    input.push_back(0xd8);
    input.push_back(0x01);

    // high surrogate
    input.push_back(0xdc);
    input.push_back(0x01);

    const size_t want = size + 4;
    const size_t got = implementation.utf8_length_from_utf16be(
        reinterpret_cast<const char16_t *>(input.data()), input.size() / 2);

    ASSERT_EQUAL(want, got);

    const simdutf::result got_with_replacement =
        implementation.utf8_length_from_utf16be_with_replacement(
            reinterpret_cast<const char16_t *>(input.data()), input.size() / 2);
    ASSERT_EQUAL(want, got_with_replacement.count);
    ASSERT_EQUAL(simdutf::SURROGATE, got_with_replacement.error);
  }
}

TEST(trailing_lone_high_surrogate) {
  for (size_t size = 1; size < 512; size++) {
#if SIMDUTF_IS_BIG_ENDIAN
    std::vector<char16_t> le(size, char16_t(0x6100));
    std::vector<char16_t> be(size, u'a');
    le.back() = char16_t(0x01d8);
    be.back() = char16_t(0xd801);
#else
    std::vector<char16_t> le(size, u'a');
    std::vector<char16_t> be(size, char16_t(0x6100));
    le.back() = char16_t(0xd801);
    be.back() = char16_t(0x01d8);
#endif
    const size_t want = size + 1;
    ASSERT_EQUAL(want,
                 implementation.utf8_length_from_utf16le(le.data(), size));
    ASSERT_EQUAL(want,
                 implementation.utf8_length_from_utf16be(be.data(), size));
  }
}

TEST(issue001) {
  // There are surrogates but they are well formed.
  std::vector<char16_t> input = {0x004e, 0x000e, 0xdbba, 0xdd90,
                                 0x030b, 0x0035, 0x004f, 0x0045};
#if SIMDUTF_IS_BIG_ENDIAN
  const size_t standard =
      implementation.utf8_length_from_utf16be(input.data(), input.size());
  ASSERT_EQUAL(standard, 11);
  const auto result1 = implementation.utf8_length_from_utf16be_with_replacement(
      input.data(), input.size());
  ASSERT_EQUAL(result1.count, 11);
  ASSERT_EQUAL(simdutf::SURROGATE, result1.error);
#else
  const size_t standard =
      implementation.utf8_length_from_utf16le(input.data(), input.size());
  ASSERT_EQUAL(standard, 11);
  const auto result2 = implementation.utf8_length_from_utf16le_with_replacement(
      input.data(), input.size());
  ASSERT_EQUAL(result2.count, 11);
  ASSERT_EQUAL(simdutf::SURROGATE, result2.error);
#endif
}

TEST(issue002) {
  // There are surrogates but they are well formed.
  std::vector<char16_t> input = {0xd950, 0xdd9a, 0x002d};
#if SIMDUTF_IS_BIG_ENDIAN
  const size_t standard =
      implementation.utf8_length_from_utf16be(input.data(), input.size());
  ASSERT_EQUAL(standard, 5);
  const auto result1 = implementation.utf8_length_from_utf16be_with_replacement(
      input.data(), input.size());
  ASSERT_EQUAL(result1.count, 5);
  ASSERT_EQUAL(simdutf::SURROGATE, result1.error);
#else
  const size_t standard =
      implementation.utf8_length_from_utf16le(input.data(), input.size());
  ASSERT_EQUAL(standard, 5);
  const auto result2 = implementation.utf8_length_from_utf16le_with_replacement(
      input.data(), input.size());
  ASSERT_EQUAL(result2.count, 5);
  ASSERT_EQUAL(simdutf::SURROGATE, result2.error);
#endif
}

TEST(short_inputs_match_scalar) {
  const char16_t units[] = {0x0041, 0x007f, 0x0080, 0x07ff, 0x0800, 0xd7ff,
                            0xd800, 0xdbff, 0xdc00, 0xdfff, 0xe000, 0xffff};
  constexpr size_t kinds = sizeof(units) / sizeof(units[0]);
  for (size_t length = 0; length <= 100; length++) {
    for (size_t shift = 0; shift < kinds; shift++) {
      std::vector<char16_t> le(length);
      std::vector<char16_t> be(length);
      size_t expected = 0;
      for (size_t i = 0; i < length; i++) {
        const char16_t unit = units[(i * 5 + shift) % kinds];
        const bool surrogate = unit >= 0xd800 && unit <= 0xdfff;
        expected += unit < 0x80 ? 1 : (unit < 0x800 || surrogate) ? 2 : 3;
        le[i] = simdutf::match_system(simdutf::endianness::LITTLE)
                    ? unit
                    : char16_t((unit >> 8) | (unit << 8));
        be[i] = char16_t((le[i] >> 8) | (le[i] << 8));
      }
      ASSERT_EQUAL(implementation.utf8_length_from_utf16le(le.data(), length),
                   expected);
      ASSERT_EQUAL(implementation.utf8_length_from_utf16be(be.data(), length),
                   expected);
    }
  }
}

TEST(bug_found_in_release_7_7_0) {

  // this is invalid input in native endian, such that
  // utf8_length_from_utf16_with_replacement happens to give a different answer
  // than utf8_length_from_utf16. It is implementation defined what
  // utf8_length_from_utf16 gives, but it is sufficient to demonstrate the bug
  // to prove the bug in the current implementation.

  const std::vector<char16_t> input = {0xD800, 0xDC00, 0xDFFF, 0xD800, 0xDC00};
  const bool valid = simdutf::validate_utf16(input.data(), input.size());
  ASSERT_FALSE(valid);

  const auto native_length =
      simdutf::utf8_length_from_utf16(input.data(), input.size());
  const auto be_length =
      simdutf::utf8_length_from_utf16be(input.data(), input.size());
  const auto le_length =
      simdutf::utf8_length_from_utf16le(input.data(), input.size());
#if SIMDUTF_IS_BIG_ENDIAN
  ASSERT_EQUAL(native_length, be_length);
  (void)le_length;
#else
  (void)be_length;
  ASSERT_EQUAL(native_length, le_length);
#endif
}

#if SIMDUTF_CPLUSPLUS23

namespace {
// makes a malformed string in the requested endianness
template <simdutf::endianness e> constexpr auto make_malformed() {
  simdutf::tests::helpers::CTString<
      char16_t, 5,
      e == simdutf::endianness::BIG ? std::endian::big : std::endian::little>
      data{};
  data[2] = simdutf::scalar::utf16::swap_if_needed<e>(0xD800);
  return data;
}
} // namespace

TEST(compile_time_utf8_length_from_utf16_with_replacement) {
  using namespace simdutf::tests::helpers;
  using enum simdutf::endianness;

  {
    constexpr auto malformed = make_malformed<NATIVE>();
    constexpr simdutf::result utf8_length =
        simdutf::utf8_length_from_utf16_with_replacement(malformed);
    static_assert(utf8_length.count == malformed.size() + 2);
    static_assert(utf8_length.error == simdutf::SURROGATE);
    constexpr auto wellformed = to_wellformed(malformed);
    constexpr size_t utf8_length_check =
        simdutf::utf8_length_from_utf16(wellformed);
    static_assert(utf8_length.count == utf8_length_check);
  }
}

TEST(compile_time_utf8_length_from_utf16le_with_replacement) {
  using namespace simdutf::tests::helpers;
  using enum simdutf::endianness;

  {
    constexpr auto malformed = make_malformed<LITTLE>();
    constexpr simdutf::result utf8_length =
        simdutf::utf8_length_from_utf16le_with_replacement(malformed);
    static_assert(utf8_length.count == malformed.size() + 2);
    static_assert(utf8_length.error == simdutf::SURROGATE);
    constexpr auto wellformed = to_wellformed(malformed);
    constexpr size_t utf8_length_check =
        simdutf::utf8_length_from_utf16le(wellformed);
    static_assert(utf8_length.count == utf8_length_check);
  }
}

TEST(compile_time_utf8_length_from_utf16be_with_replacement) {
  using namespace simdutf::tests::helpers;
  using enum simdutf::endianness;

  {
    constexpr auto malformed = make_malformed<BIG>();
    constexpr simdutf::result utf8_length =
        simdutf::utf8_length_from_utf16be_with_replacement(malformed);
    static_assert(utf8_length.count == malformed.size() + 2);
    static_assert(utf8_length.error == simdutf::SURROGATE);
    constexpr auto wellformed = to_wellformed(malformed);
    constexpr size_t utf8_length_check =
        simdutf::utf8_length_from_utf16be(wellformed);
    static_assert(utf8_length.count == utf8_length_check);
  }
}

#endif

TEST_MAIN
