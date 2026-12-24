#include "simdutf.h"

#include <array>
#include <string>
#include <vector>

#include <tests/helpers/fixed_string.h>
#include <tests/helpers/random_int.h>
#include <tests/helpers/random_utf8.h>
#include <tests/helpers/test.h>
#include <tests/helpers/transcode_test_base.h>

namespace {
std::array<size_t, 10> input_size{7,
                                  12,
                                  16,
                                  64,
                                  67,
                                  128,
                                  256
#if !SIMDUTF_FAST_TEST
                                  ,
                                  511,
                                  1000,
                                  2000
#endif
};

using simdutf::tests::helpers::transcode_utf8_to_utf16_test_base;
} // namespace

TEST_LOOP(count_pure_ASCII) {
  simdutf::tests::helpers::random_utf8 random(seed, 1, 0, 0, 0);

  for (size_t size : input_size) {
    auto generated = random.generate_counted(size);
    ASSERT_EQUAL(
        implementation.count_utf8(
            reinterpret_cast<const char *>(generated.first.data()), size),
        generated.second);
  }
}

TEST_LOOP(count_1_or_2_UTF8_bytes) {
  simdutf::tests::helpers::random_utf8 random(seed, 1, 1, 0, 0);

  for (size_t size : input_size) {
    auto generated = random.generate_counted(size);
    ASSERT_EQUAL(
        implementation.count_utf8(
            reinterpret_cast<const char *>(generated.first.data()), size),
        generated.second);
  }
}

TEST_LOOP(count_1_or_2_or_3_UTF8_bytes) {
  simdutf::tests::helpers::random_utf8 random(seed, 1, 1, 1, 0);

  for (size_t size : input_size) {
    auto generated = random.generate_counted(size);
    ASSERT_EQUAL(
        implementation.count_utf8(
            reinterpret_cast<const char *>(generated.first.data()), size),
        generated.second);
  }
}

TEST_LOOP(count_1_2_3_or_4_UTF8_bytes) {
  simdutf::tests::helpers::random_utf8 random(seed, 1, 1, 1, 1);

  for (size_t size : input_size) {
    auto generated = random.generate_counted(size);
    ASSERT_EQUAL(
        implementation.count_utf8(
            reinterpret_cast<const char *>(generated.first.data()), size),
        generated.second);
  }
}

// Every length around the short-input path, the vector blocks and their tails,
// with arbitrary bytes, against a byte-at-a-time count.
TEST_LOOP(every_short_length) {
  simdutf::tests::helpers::RandomInt random(0, 255, seed);
  std::string input(300, '\0');
  for (char &c : input) {
    c = char(random());
  }
  size_t code_points = 0;
  size_t utf16_length = 0;
  for (size_t size = 0; size <= input.size(); size++) {
    // An exact-size copy lets the sanitizers catch an over-read.
    const std::vector<char> exact(input.begin(), input.begin() + size);
    ASSERT_EQUAL(implementation.count_utf8(exact.data(), size), code_points);
    ASSERT_EQUAL(implementation.utf16_length_from_utf8(exact.data(), size),
                 utf16_length);
    if (size < input.size()) {
      const uint8_t c = uint8_t(input[size]);
      code_points += (c & 0xc0) != 0x80;
      utf16_length += ((c & 0xc0) != 0x80) + (c >= 0xf0);
    }
  }
}

// Lengths 4-7 pack two overlapping 32-bit loads. On a big-endian target the
// overlap has to be masked inside that 32-bit load; otherwise each byte is
// counted twice.
TEST(short_counts_cover_four_to_seven_bytes) {
  for (size_t n = 1; n <= 16; n++) {
    std::string ascii(n, 'a');
    ASSERT_EQUAL(implementation.count_utf8(ascii.data(), n), n);
    ASSERT_EQUAL(implementation.utf32_length_from_utf8(ascii.data(), n), n);
    ASSERT_EQUAL(implementation.utf16_length_from_utf8(ascii.data(), n), n);
  }
  const char face[] = "\xF0\x9F\x98\x80";
  for (size_t pad = 0; pad <= 4; pad++) {
    std::string leading(pad, 'a');
    leading.append(face, 4);
    ASSERT_EQUAL(implementation.count_utf8(leading.data(), leading.size()),
                 pad + 1);
    ASSERT_EQUAL(
        implementation.utf32_length_from_utf8(leading.data(), leading.size()),
        pad + 1);
    ASSERT_EQUAL(
        implementation.utf16_length_from_utf8(leading.data(), leading.size()),
        pad + 2);
    std::string trailing(face, 4);
    trailing.append(pad, 'a');
    ASSERT_EQUAL(implementation.count_utf8(trailing.data(), trailing.size()),
                 pad + 1);
    ASSERT_EQUAL(
        implementation.utf32_length_from_utf8(trailing.data(), trailing.size()),
        pad + 1);
    ASSERT_EQUAL(
        implementation.utf16_length_from_utf8(trailing.data(), trailing.size()),
        pad + 2);
  }
}

#if SIMDUTF_CPLUSPLUS23

TEST(compile_time_count_utf8) {
  using namespace simdutf::tests::helpers;

  static_assert(simdutf::count_utf8(u8"köttbulle"_utf8) == 9);
}
#endif

TEST_MAIN
