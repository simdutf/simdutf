#include "simdutf.h"

#include <cstring>
#include <array>
#include <vector>

#include <tests/helpers/fixed_string.h>
#include <tests/helpers/random_int.h>
#include <tests/helpers/test.h>
#include <tests/helpers/transcode_test_base.h>

namespace {
std::array<size_t, 7> input_size{7, 16, 12, 64, 67, 128, 256};

using simdutf::tests::helpers::transcode_utf8_to_utf16_test_base;

} // namespace

// For invalid inputs, we expect the conversion to fail (return 0)
TEST_LOOP(convert_random_inputs) {
  simdutf::tests::helpers::RandomInt r(0x00, 0xffffffff, seed);

  for (size_t size : input_size) {
    std::vector<char32_t> utf32(size);
    for (size_t i = 0; i < size; i++) {
      utf32[i] = r();
    }
    size_t buffer_size = implementation.latin1_length_from_utf32(size);
    std::vector<char> latin1(buffer_size);
    size_t actual_size = implementation.convert_utf32_to_latin1(
        utf32.data(), size, latin1.data());
    if (implementation.validate_utf32(utf32.data(), size)) {
      ASSERT_EQUAL(buffer_size, actual_size);
    } else {
      ASSERT_EQUAL(0, actual_size);
    }
  }
}

TEST(convert_latin1_only) {
  size_t counter = 0;
  auto generator = [&counter]() -> uint32_t { return counter++ & 0xFF; };

  auto procedure = [&implementation](const char32_t *utf32, size_t size,
                                     char *latin1) -> size_t {
    return implementation.convert_utf32_to_latin1(utf32, size, latin1);
  };
  auto size_procedure = [](const char32_t *, size_t size) -> size_t {
    return size;
  };
  for (size_t size : input_size) {
    simdutf::tests::helpers::transcode_utf32_to_latin1_test_base test(generator,
                                                                      size);
    ASSERT_TRUE(test(procedure));
    ASSERT_TRUE(test.check_size(size_procedure));
  }
}

TEST_LOOP(convert_fails_if_input_too_large) {
  simdutf::tests::helpers::RandomInt generator(0xFF, 0xffffffff, seed);

  auto procedure = [&implementation](const char32_t *utf32, size_t size,
                                     char *latin1) -> size_t {
    return implementation.convert_utf32_to_latin1(utf32, size, latin1);
  };
  const size_t size = 64;
  simdutf::tests::helpers::transcode_utf32_to_latin1_test_base test(
      []() { return '*'; }, size + 32); // create an input utf32 and reference
                                        // latin1 string /w all entries = 0x2a

  for (size_t j = 0; j < 1000; j++) {
    uint32_t wrong_value = generator();
    for (size_t i = 0; i < size; i++) {
      auto old = test.input_utf32[i];
      test.input_utf32[i] = wrong_value;
      ASSERT_TRUE(test(procedure)); // the procedure should not convert
                                    // anything, so its output should equal the
                                    // reference string that is all 0x2a
      test.input_utf32[i] = old;
    }
  }
}

#if SIMDUTF_CPLUSPLUS23

namespace {
template <auto input> constexpr auto size() {
  return simdutf::latin1_length_from_utf32(input.size());
}

template <auto input> constexpr auto convert() {
  using namespace simdutf::tests::helpers;
  CTString<char, size<input>()> tmp;
  const auto ret = simdutf::convert_utf32_to_latin1(input, tmp);
  if (ret != tmp.size()) {
    throw "unexpected write size";
  }
  return tmp;
}
} // namespace

TEST(compile_time_convert_utf32_to_latin1) {
  using namespace simdutf::tests::helpers;
  constexpr auto input = U"köttbulle"_utf32;
  constexpr auto expected = "k\xF6ttbulle"_latin1;
  constexpr auto output = convert<input>();
  static_assert(output == expected);
}

#endif

TEST(ascii_in_place) {
  for (size_t size = 1; size <= 300; size++) {
    std::vector<char32_t> buffer(size);
    std::vector<char> expected(size);
    for (size_t i = 0; i < size; i++) {
      buffer[i] = char32_t('a' + i % 26);
      expected[i] = char('a' + i % 26);
    }
    char *output = reinterpret_cast<char *>(buffer.data());
    ASSERT_EQUAL(
        implementation.convert_utf32_to_latin1(buffer.data(), size, output),
        size);
    ASSERT_TRUE(std::memcmp(output, expected.data(), size * sizeof(char)) == 0);
  }
}

TEST_MAIN
