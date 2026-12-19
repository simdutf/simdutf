#include "simdutf.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include <tests/helpers/test.h>
#include <tests/helpers/fixed_string.h>

namespace {
// additional tests are from autobahn websocket testsuite
// https://github.com/crossbario/autobahn-testsuite/tree/master/autobahntestsuite/autobahntestsuite/case
constexpr const char *goodsequences[] = {
    "a", "abcde12345", "\x71", "\x75\x4c",
    "\x7f\x4c\x23\x3c\x3a\x6f\x5d\x44\x13\x70"};
constexpr const char *badsequences[] = {
    "\xc3\x28",             // 0
    "\xa0\xa1",             // 1
    "\xe2\x28\xa1",         // 2
    "\xe2\x82\x28",         // 3
    "\xf0\x28\x8c\xbc",     // 4
    "\xf0\x90\x28\xbc",     // 5
    "\xf0\x28\x8c\x28",     // 6
    "\xc0\x9f",             // 7
    "\xf5\xff\xff\xff",     // 8
    "\xed\xa0\x81",         // 9
    "\xf8\x90\x80\x80\x80", // 10
    "123456789012345\xed",
    "123456789012345\xf1",
    "123456789012345\xc2",
    "\xC2\x7F",
    "\xce",
    "\xce\xba\xe1",
    "\xce\xba\xe1\xbd",
    "\xce\xba\xe1\xbd\xb9\xcf",
    "\xce\xba\xe1\xbd\xb9\xcf\x83\xce",
    "\xce\xba\xe1\xbd\xb9\xcf\x83\xce\xbc\xce",
    "\xdf",
    "\xef\xbf",
    "\x80",
    "\x91\x85\x95\x9e",
    "\x6c\x02\x8e\x18",
    "\x25\x5b\x6e\x2c\x32\x2c\x5b\x5b\x33\x2c\x34\x2c\x05\x29\x2c\x33\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b"
    "\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5d\x2c\x35\x2e\x33\x2c\x39\x2e\x33"
    "\x2c\x37\x2e\x33\x2c\x39\x2e\x34\x2c\x37\x2e\x33\x2c\x39\x2e\x33\x2c\x37"
    "\x2e\x33\x2c\x39\x2e\x34\x5d\x5d\x5d\x5d\x5d\x5d\x5d\x5d\x5d\x5d\x5d\x5d"
    "\x5d\x5d\x5d\x5d\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x20\x01\x01"
    "\x01\x01\x01\x02\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x23\x0a\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x7e\x7e\x0a\x0a\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x5b\x5b"
    "\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5d\x2c\x37"
    "\x2e\x33\x2c\x39\x2e\x33\x2c\x37\x2e\x33\x2c\x39\x2e\x34\x2c\x37\x2e\x33"
    "\x2c\x39\x2e\x33\x2c\x37\x2e\x33\x2c\x39\x2e\x34\x5d\x5d\x5d\x5d\x5d\x5d"
    "\x5d\x5d\x5d\x5d\x5d\x5d\x5d\x5d\x5d\x01\x01\x80\x01\x01\x01\x79\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01",
    "[[[[[[[[[[[[[[["
    "\x80\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x010\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01",
    "\x20\x0b\x01\x01\x01\x64\x3a\x64\x3a\x64\x3a\x5b\x5b\x5b\x5b\x5b\x5b\x5b"
    "\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b"
    "\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x30\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x80\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01",
    "\x80",
    "\x90",
    "\xa1",
    "\xb2",
    "\xc3",
    "\xd4",
    "\xe5",
    "\xf6",
    "\xc3\xb1",
    "\xe2\x82\xa1",
    "\xf0\x90\x8c\xbc",
    "\xc2\x80",
    "\xf0\x90\x80\x80",
    "\xee\x80\x80",
    "\xef\xbb\xbf"};

} // namespace

TEST(hard_coded) {
  for (size_t i = 0; i < sizeof(goodsequences) / sizeof(goodsequences[0]);
       i++) {
    size_t len = std::strlen(goodsequences[i]);
    if (!implementation.validate_ascii(goodsequences[i], len)) {
      printf("bug goodsequences[%zu]\n", i);
      ASSERT_TRUE(false);
    }
  }
  for (size_t i = 0; i < sizeof(badsequences) / sizeof(badsequences[0]); i++) {
    size_t len = std::strlen(badsequences[i]);
    if (implementation.validate_ascii(badsequences[i], len)) {
      printf("bug lookup2 badsequences[%zu]\n", i);
      ASSERT_TRUE(false);
    }
  }

  puts("OK");
}

#if SIMDUTF_CPLUSPLUS23

namespace {
// for negative compilation tests
template <class InputPtr>
concept passable_to_validate =
    requires(InputPtr p) { simdutf::scalar::ascii::validate(p, 10u); };

} // namespace

TEST(compile_time_valid) {
  static_assert(std::ranges::all_of(goodsequences, [](std::string_view input) {
    return simdutf::validate_ascii(input);
  }));

  using namespace simdutf::tests::helpers;
  constexpr auto ascii = "a normal ascii text"_latin1;

  static_assert(simdutf::validate_ascii(ascii));
  static_assert(simdutf::validate_ascii(ascii.as_array<unsigned char>()));
  static_assert(simdutf::validate_ascii(ascii.as_array<signed char>()));
  static_assert(simdutf::validate_ascii(ascii.as_array<std::byte>()));

  static_assert(passable_to_validate<char *>);
  static_assert(passable_to_validate<unsigned char *>);
  static_assert(passable_to_validate<const char *>);
  static_assert(!passable_to_validate<int *>);
  static_assert(passable_to_validate<std::array<char, 10>>);
  static_assert(!passable_to_validate<std::array<int, 10>>);
}

TEST(compile_time_invalid) {
  static_assert(
      not std::ranges::any_of(badsequences, [](std::string_view input) {
        return simdutf::validate_ascii(input);
      }));
}
#endif
namespace {
// The validators handle the bytes after the last full 64-byte block
// separately. These tests check every length of that tail against the scalar
// code. Each input is copied to a buffer of exactly its length, so that the
// address sanitizer reports a read past either end.
constexpr size_t tail_max_len = 200;

void check_tail(const simdutf::implementation &implementation,
                const std::string &input) {
  const std::vector<char> buffer(input.begin(), input.end());
  const char *p = buffer.data();
  const size_t len = buffer.size();
  const bool valid = implementation.validate_ascii(p, len);
  const simdutf::result with_errors =
      implementation.validate_ascii_with_errors(p, len);
  const simdutf::result expected =
      simdutf::scalar::ascii::validate_with_errors(p, len);
  if (valid != (expected.error == simdutf::error_code::SUCCESS) ||
      with_errors.error != expected.error ||
      with_errors.count != expected.count) {
    std::printf("failing input, %zu bytes:", len);
    for (size_t i = 0; i < len; i++) {
      std::printf(" %02x", static_cast<unsigned char>(p[i]));
    }
    std::printf("\n");
  }
  ASSERT_EQUAL(valid, simdutf::scalar::ascii::validate(p, len));
  ASSERT_EQUAL(with_errors.error, expected.error);
  ASSERT_EQUAL(with_errors.count, expected.count);
}
} // namespace

TEST(tail_ascii_every_length) {
  for (size_t len = 0; len <= tail_max_len; len++) {
    check_tail(implementation, std::string(len, 'a'));
  }
}

TEST(tail_non_ascii_at_every_position) {
  constexpr std::string_view patterns[] = {"\x80", "\xff", "\xc3\xa9"};
  for (size_t len = 1; len <= tail_max_len; len++) {
    for (std::string_view pattern : patterns) {
      for (size_t pos = 0; pos < len; pos++) {
        std::string s(len, 'a');
        s.replace(pos, std::min(pattern.size(), len - pos), pattern.data(),
                  std::min(pattern.size(), len - pos));
        check_tail(implementation, s);
      }
    }
  }
}

TEST(errors_in_long_inputs) {
  constexpr std::string_view patterns[] = {"\x80", "\xff", "\xc3\xa9"};
  for (size_t base_len : {size_t{4096}, size_t{8192}}) {
    for (size_t len = base_len - 130; len <= base_len + 130; len++) {
      check_tail(implementation, std::string(len, 'a'));
    }
  }
  constexpr size_t lengths[] = {4096, 4096 + 17, 10000};
  for (size_t len : lengths) {
    const std::string base(len, 'a');
    for (std::string_view pattern : patterns) {
      for (size_t pos = 0; pos < len; pos++) {
        const size_t near_checkpoint = (pos + 130) % 4096;
        if (pos >= 130 && pos + 130 < len && near_checkpoint >= 260 &&
            pos % 61 != 0) {
          continue;
        }
        std::string s = base;
        s.replace(pos, std::min(pattern.size(), len - pos), pattern.data(),
                  std::min(pattern.size(), len - pos));
        check_tail(implementation, s);
      }
    }
  }
}

TEST_MAIN
