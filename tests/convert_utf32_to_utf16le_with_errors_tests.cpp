#include "simdutf.h"

#include <algorithm>
#include <array>
#include <vector>

#include <tests/helpers/fixed_string.h>
#include <tests/helpers/random_int.h>
#include <tests/helpers/test.h>
#include <tests/helpers/transcode_test_base.h>

namespace {
const std::array<size_t, 7> input_size{7, 16, 12, 64, 67, 128, 256};
constexpr simdutf::endianness LE = simdutf::endianness::LITTLE;

using simdutf::tests::helpers::transcode_utf32_to_utf16_test_base;

} // namespace

TEST(issue_convert_utf32_to_utf16le_with_errors_97798701a75ebb21) {
  alignas(4) const unsigned char data[] = {
      0xfa, 0x04, 0x03, 0x03, 0x00, 0xef, 0xa1, 0xa5, 0x20, 0xef,
      0x31, 0x31, 0x31, 0x31, 0x31, 0x31, 0x31, 0x31, 0x31, 0x31,
      0x31, 0x96, 0x96, 0x96, 0x04, 0x03, 0x03, 0x96, 0x96, 0x96,
      0x96, 0x31, 0x31, 0x31, 0xd8, 0xa1, 0xa1, 0xdb, 0x00, 0x00};
  constexpr std::size_t data_len_bytes = sizeof(data);
  constexpr std::size_t data_len = data_len_bytes / sizeof(char32_t);
  const auto validation1 = implementation.validate_utf32_with_errors(
      (const char32_t *)data, data_len);
  ASSERT_EQUAL(validation1.count, 0);
  ASSERT_EQUAL(validation1.error, simdutf::error_code::TOO_LARGE);

  const bool validation2 =
      implementation.validate_utf32((const char32_t *)data, data_len);
  ASSERT_EQUAL(validation1.error == simdutf::error_code::SUCCESS, validation2);

  const auto outlen =
      implementation.utf16_length_from_utf32((const char32_t *)data, data_len);
  std::vector<char16_t> output(outlen);
  const auto r = implementation.convert_utf32_to_utf16le_with_errors(
      (const char32_t *)data, data_len, output.data());
  ASSERT_EQUAL(r.error, simdutf::error_code::TOO_LARGE);
  ASSERT_EQUAL(r.count, 0);
}

TEST_LOOP(convert_into_2_UTF16_bytes) {
  // range for 2 UTF-16 bytes
  simdutf::tests::helpers::RandomIntRanges random(
      {{0x0000, 0xd7ff}, {0xe000, 0xffff}}, seed);

  auto procedure = [&implementation](const char32_t *utf32, size_t size,
                                     char16_t *utf16) -> size_t {
    simdutf::result res =
        implementation.convert_utf32_to_utf16le_with_errors(utf32, size, utf16);
    ASSERT_EQUAL(res.error, simdutf::error_code::SUCCESS);
    return res.count;
  };
  auto size_procedure = [&implementation](const char32_t *utf32,
                                          size_t size) -> size_t {
    return implementation.utf16_length_from_utf32(utf32, size);
  };
  for (size_t size : input_size) {
    transcode_utf32_to_utf16_test_base test(LE, random, size);
    ASSERT_TRUE(test(procedure));
    ASSERT_TRUE(test.check_size(size_procedure));
  }
}

TEST_LOOP(convert_into_4_UTF16_bytes) {
  // range for 4 UTF-16 bytes
  simdutf::tests::helpers::RandomIntRanges random({{0x10000, 0x10ffff}}, seed);

  auto procedure = [&implementation](const char32_t *utf32, size_t size,
                                     char16_t *utf16) -> size_t {
    simdutf::result res =
        implementation.convert_utf32_to_utf16le_with_errors(utf32, size, utf16);
    ASSERT_EQUAL(res.error, simdutf::error_code::SUCCESS);
    return res.count;
  };
  auto size_procedure = [&implementation](const char32_t *utf32,
                                          size_t size) -> size_t {
    return implementation.utf16_length_from_utf32(utf32, size);
  };
  for (size_t size : input_size) {
    transcode_utf32_to_utf16_test_base test(LE, random, size);
    ASSERT_TRUE(test(procedure));
    ASSERT_TRUE(test.check_size(size_procedure));
  }
}

TEST_LOOP(convert_into_2_or_4_UTF16_bytes) {
  // range for 2 or 4 UTF-16 bytes (all codepoints)
  simdutf::tests::helpers::RandomIntRanges random(
      {{0x0000, 0xd7ff}, {0xe000, 0xffff}, {0x10000, 0x10ffff}}, seed);

  auto procedure = [&implementation](const char32_t *utf32, size_t size,
                                     char16_t *utf16) -> size_t {
    simdutf::result res =
        implementation.convert_utf32_to_utf16le_with_errors(utf32, size, utf16);
    ASSERT_EQUAL(res.error, simdutf::error_code::SUCCESS);
    return res.count;
  };
  auto size_procedure = [&implementation](const char32_t *utf32,
                                          size_t size) -> size_t {
    return implementation.utf16_length_from_utf32(utf32, size);
  };
  for (size_t size : input_size) {
    transcode_utf32_to_utf16_test_base test(LE, random, size);
    ASSERT_TRUE(test(procedure));
    ASSERT_TRUE(test.check_size(size_procedure));
  }
}

TEST(convert_fails_if_there_is_surrogate) {
  const size_t size = 64;
  transcode_utf32_to_utf16_test_base test(LE, []() { return '*'; }, size + 32);

  for (char32_t surrogate = 0xd800; surrogate <= 0xdfff; surrogate++) {
    for (size_t i = 0; i < size; i++) {
      auto procedure = [&implementation, &i](const char32_t *utf32, size_t size,
                                             char16_t *utf16) -> size_t {
        simdutf::result res =
            implementation.convert_utf32_to_utf16le_with_errors(utf32, size,
                                                                utf16);
        ASSERT_EQUAL(res.error, simdutf::error_code::SURROGATE);
        ASSERT_EQUAL(res.count, i);
        return 0;
      };
      const auto old = test.input_utf32[i];
      test.input_utf32[i] = surrogate;
      ASSERT_TRUE(test(procedure));
      test.input_utf32[i] = old;
    }
  }
}

TEST(convert_fails_if_input_too_large) {
  uint32_t seed{1234};
  simdutf::tests::helpers::RandomInt generator(0x110000, 0xffffffff, seed);

  const size_t size = 64;
  transcode_utf32_to_utf16_test_base test(LE, []() { return '*'; }, size + 32);

  for (size_t j = 0; j < 1000; j++) {
    uint32_t wrong_value = generator();
    for (size_t i = 0; i < size; i++) {
      auto procedure = [&implementation, &i](const char32_t *utf32, size_t size,
                                             char16_t *utf16) -> size_t {
        simdutf::result res =
            implementation.convert_utf32_to_utf16le_with_errors(utf32, size,
                                                                utf16);
        ASSERT_EQUAL(res.error, simdutf::error_code::TOO_LARGE);
        ASSERT_EQUAL(res.count, i);
        return 0;
      };
      auto old = test.input_utf32[i];
      test.input_utf32[i] = wrong_value;
      ASSERT_TRUE(test(procedure));
      test.input_utf32[i] = old;
    }
  }
}

#if SIMDUTF_CPLUSPLUS23

namespace {
template <auto input> constexpr auto size() {
  return simdutf::utf16_length_from_utf32(input);
}
template <auto input> constexpr auto convert() {
  using namespace simdutf::tests::helpers;
  CTString<char16_t, size<input>()> tmp;
  const auto ret = simdutf::convert_utf32_to_utf16_with_errors(input, tmp);
  if (ret.count != tmp.size()) {
    throw "unexpected write size";
  }
  return tmp;
}
} // namespace

TEST(compile_time_convert_utf32_to_utf16_with_errors) {
  using namespace simdutf::tests::helpers;

  constexpr auto input = U"köttbulle"_utf32;
  constexpr auto expected = u"köttbulle"_utf16;
  constexpr bool with_errors = true;
  constexpr auto output = convert<input>();
  static_assert(output == expected);
}

namespace {

template <auto input> constexpr auto convert_le() {
  using namespace simdutf::tests::helpers;
  CTString<char16_t, size<input>(), std::endian::little> tmp;
  const auto ret = simdutf::convert_utf32_to_utf16le_with_errors(input, tmp);
  if (ret.count != tmp.size()) {
    throw "unexpected write size";
  }
  return tmp;
}
} // namespace

TEST(compile_time_convert_utf32_to_utf16le_with_errors) {
  using namespace simdutf::tests::helpers;

  constexpr auto input = U"köttbulle"_utf32;
  constexpr auto expected = u"köttbulle"_utf16le;
  constexpr bool with_errors = true;
  constexpr auto output = convert_le<input>();
  static_assert(output == expected);
}

#endif

TEST_LOOP(convert_utf32_to_utf16_random_mixes) {
  simdutf::tests::helpers::RandomInt percent(0, 99, seed);
  simdutf::tests::helpers::RandomInt low(0, 0xd7ff, seed + 1);
  simdutf::tests::helpers::RandomInt high(0xe000, 0xffff, seed + 2);
  simdutf::tests::helpers::RandomInt pair(0x10000, 0x10ffff, seed + 3);
  const std::array<char32_t, 4> invalid{0xd800, 0xdfff, 0x110000, 0xffffffff};
  const auto swap = [](uint16_t x) {
    return char16_t(uint16_t((x << 8) | (x >> 8)));
  };

  for (size_t size = 0; size <= 300; size++) {
    std::vector<char32_t> input(size);
    std::vector<char16_t> le;
    std::vector<char16_t> be;
    std::vector<size_t> offsets;
    const int limit1 = percent();
    const int limit2 = percent();
    const auto push = [&](uint32_t unit) {
      // the units are in native order here
      const char16_t native = char16_t(unit);
      const char16_t swapped = swap(uint16_t(unit));
      le.push_back(SIMDUTF_IS_BIG_ENDIAN ? swapped : native);
      be.push_back(SIMDUTF_IS_BIG_ENDIAN ? native : swapped);
    };
    for (size_t i = 0; i < size; i++) {
      const int p = percent();
      const uint32_t c = uint32_t(p < limit1   ? low()
                                  : p < limit2 ? high()
                                               : pair());
      input[i] = char32_t(c);
      offsets.push_back(le.size());
      if (c < 0x10000) {
        push(c);
      } else {
        push(0xd800 + ((c - 0x10000) >> 10));
        push(0xdc00 + (c & 0x3ff));
      }
    }

    for (const bool big : {false, true}) {
      const auto &expected = big ? be : le;
      const auto convert = [&](char16_t *output) {
        return big ? implementation.convert_utf32_to_utf16be(input.data(), size,
                                                             output)
                   : implementation.convert_utf32_to_utf16le(input.data(), size,
                                                             output);
      };
      const auto convert_with_errors = [&](char16_t *output) {
        return big ? implementation.convert_utf32_to_utf16be_with_errors(
                         input.data(), size, output)
                   : implementation.convert_utf32_to_utf16le_with_errors(
                         input.data(), size, output);
      };
      std::vector<char16_t> output(expected.size());
      ASSERT_EQUAL(convert(output.data()), expected.size());
      ASSERT_TRUE(output == expected);

      std::vector<char16_t> output2(expected.size());
      auto r = convert_with_errors(output2.data());
      ASSERT_EQUAL(r.error, simdutf::error_code::SUCCESS);
      ASSERT_EQUAL(r.count, expected.size());
      ASSERT_TRUE(output2 == expected);

      if (size == 0) {
        continue;
      }
      const size_t pos = size_t(percent()) * size / 100;
      const char32_t bad = invalid[size % invalid.size()];
      const char32_t saved = input[pos];
      input[pos] = bad;
      std::vector<char16_t> output3(
          implementation.utf16_length_from_utf32(input.data(), size));
      ASSERT_EQUAL(convert(output3.data()), 0);
      r = convert_with_errors(output3.data());
      ASSERT_EQUAL(r.error, bad > 0x10ffff ? simdutf::error_code::TOO_LARGE
                                           : simdutf::error_code::SURROGATE);
      ASSERT_EQUAL(r.count, pos);
      ASSERT_TRUE(std::equal(expected.begin(), expected.begin() + offsets[pos],
                             output3.begin()));
      input[pos] = saved;
    }
  }
}

TEST_MAIN
