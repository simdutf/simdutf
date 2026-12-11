#include "simdutf.h"

#include <tests/helpers/fixed_string.h>
#include <tests/helpers/random_utf32.h>
#include <tests/helpers/test.h>

#include <string>

TEST_LOOP(validate_utf32_returns_true_for_valid_input) {
  simdutf::tests::helpers::random_utf32 generator{seed};
  const auto utf32{generator.generate(256, seed)};

  for (size_t i = 0; i < utf32.size(); i++) {
    ASSERT_TRUE(implementation.validate_utf32(
        reinterpret_cast<const char32_t *>(utf32.data()), i + 1));
  }
  ASSERT_TRUE(implementation.validate_utf32(
      reinterpret_cast<const char32_t *>(utf32.data()), utf32.size()));
}

TEST(validate_utf32_returns_true_for_empty_string) {
  const char32_t *buf = (char32_t *)"";

  ASSERT_TRUE(implementation.validate_utf32(buf, 0));
}

TEST_LOOP(validate_utf32_returns_false_when_input_in_forbidden_range) {
  simdutf::tests::helpers::random_utf32 generator{seed};
  auto utf32{generator.generate(128)};
  const char32_t *buf = reinterpret_cast<const char32_t *>(utf32.data());
  const size_t len = utf32.size();

  for (char32_t wrong_value = 0xd800; wrong_value <= 0xdfff; wrong_value++) {
    for (size_t i = 0; i < utf32.size(); i++) {
      const char32_t old = utf32[i];
      utf32[i] = wrong_value;

      ASSERT_FALSE(implementation.validate_utf32(buf, len));
      ASSERT_FALSE(implementation.validate_utf32(buf, i + 1));

      utf32[i] = old;
    }
  }
}

TEST_LOOP(validate_utf32_returns_false_when_input_too_large) {
  simdutf::tests::helpers::random_utf32 generator{seed};

  std::uniform_int_distribution<uint32_t> bad_range{0x110000, 0xffffffff};
  std::mt19937 gen{seed};

  auto utf32{generator.generate(128)};
  const char32_t *buf = reinterpret_cast<const char32_t *>(utf32.data());
  const size_t len = utf32.size();

  for (size_t r = 0; r < 10; r++) {
    uint32_t wrong_value = bad_range(gen);
    for (size_t i = 0; i < utf32.size(); i++) {
      const char32_t old = utf32[i];
      utf32[i] = wrong_value;

      ASSERT_FALSE(implementation.validate_utf32(buf, len));
      ASSERT_FALSE(implementation.validate_utf32(buf, i + 1));

      utf32[i] = old;
    }
  }
}

TEST(errors_in_long_inputs) {
  constexpr size_t len = 5000;
  const std::u32string base_inputs[] = {
      std::u32string(len, U'a'), std::u32string(len, char32_t(0x4e2d)),
      std::u32string(len, char32_t(0x1f600)),
      std::u32string(1500, U'a') + std::u32string(1500, char32_t(0x4e2d)) +
          std::u32string(len - 3000, U'a')};
  const char32_t bad_values[] = {char32_t(0xd800), char32_t(0xdfff),
                                 char32_t(0x110000)};
  for (const std::u32string &base : base_inputs) {
    ASSERT_TRUE(implementation.validate_utf32(base.data(), base.size()));
    for (const char32_t bad_value : bad_values) {
      for (size_t pos = 0; pos < len; pos++) {
        const size_t near_checkpoint = pos % 256;
        if (near_checkpoint > 2 && near_checkpoint < 253 && pos % 61 != 0) {
          continue;
        }
        std::u32string s = base;
        s[pos] = bad_value;
        ASSERT_FALSE(implementation.validate_utf32(s.data(), s.size()));
        ASSERT_FALSE(implementation.validate_utf32(s.data(), pos + 1));
      }
    }
  }
}

#if SIMDUTF_CPLUSPLUS23

namespace {
constexpr auto make_bad() {
  using namespace simdutf::tests::helpers;
  auto bad = U"I am bad: ?"_utf32;
  bad[bad.size() - 1] = 0x10FFFF + 1;
  return bad;
}

} // namespace

TEST(compile_time_validate) {
  using namespace simdutf::tests::helpers;

  constexpr auto good = U"I am a nice and wellbehaved string"_utf32;
  static_assert(simdutf::validate_utf32(good));

  constexpr auto bad = make_bad();
  static_assert(not simdutf::validate_utf32(bad));
}

#endif

TEST_MAIN
