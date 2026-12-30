#include "simdutf.h"

#include <cstring>
#include <random>
#include <string>
#include <vector>

#include <tests/helpers/random_utf16.h>
#include <tests/helpers/test.h>
#include <tests/helpers/utf16.h>

#if SIMDUTF_CPLUSPLUS23
  #include <tests/helpers/fixed_string.h>
#endif

// U+FFFD in UTF-8 is 0xEF 0xBF 0xBD
constexpr char fffd_utf8[] = {char(0xef), char(0xbf), char(0xbd)};

TEST(replacement_safe_reports_input_and_output_counts) {
  std::vector<char16_t> input(32, u'A');
  const std::vector<char16_t> suffix{char16_t(0x00e9), char16_t(0x20ac),
                                     char16_t(0xd83d), char16_t(0xde00),
                                     char16_t(0xd800), u'B',
                                     char16_t(0xdc00), u'C'};
  input.insert(input.end(), suffix.begin(), suffix.end());
  input.insert(input.end(), 32, u'Z');

  const simdutf::result length_result =
      simdutf::utf8_length_from_utf16_with_replacement(input.data(),
                                                       input.size());
  std::vector<char> expected(length_result.count);
  ASSERT_EQUAL(simdutf::convert_utf16_to_utf8_with_replacement(
                   input.data(), input.size(), expected.data()),
               expected.size());

  for (size_t output_size = 0; output_size <= expected.size(); output_size++) {
    std::vector<char> output(output_size);
    const simdutf::full_result result =
        simdutf::convert_utf16_to_utf8_with_replacement_safe(
            input.data(), input.size(), output.data(), output.size());

    size_t expected_input_count = 0;
    size_t expected_output_count = 0;
    while (expected_input_count < input.size()) {
      const uint16_t word = input[expected_input_count];
      size_t input_width = 1;
      size_t output_width;
      if (word < 0x80) {
        output_width = 1;
      } else if (word < 0x800) {
        output_width = 2;
      } else if (word >= 0xd800 && word <= 0xdbff &&
                 expected_input_count + 1 < input.size() &&
                 input[expected_input_count + 1] >= 0xdc00 &&
                 input[expected_input_count + 1] <= 0xdfff) {
        input_width = 2;
        output_width = 4;
      } else {
        output_width = 3;
      }
      if (expected_output_count + output_width > output_size) {
        break;
      }
      expected_input_count += input_width;
      expected_output_count += output_width;
    }

    ASSERT_EQUAL(result.input_count, expected_input_count);
    ASSERT_EQUAL(result.output_count, expected_output_count);
    ASSERT_EQUAL(result.error,
                 expected_input_count == input.size()
                     ? simdutf::error_code::SUCCESS
                     : simdutf::error_code::OUTPUT_BUFFER_TOO_SMALL);
    ASSERT_TRUE(std::equal(output.begin(), output.begin() + result.output_count,
                           expected.begin()));
  }
}

TEST(replacement_safe_matches_reference_on_random_inputs) {
  std::mt19937 gen(1234);
  const auto next = [&gen](uint32_t bound) { return uint32_t(gen() % bound); };
  for (size_t trial = 0; trial < 20000; trial++) {
    const size_t size = next(150);
    const uint32_t kind = next(6);
    std::vector<char16_t> input;
    while (input.size() < size) {
      const uint32_t k = kind == 5 ? next(5) : kind;
      if (k == 0) {
        input.push_back(char16_t(next(0x80)));
      } else if (k == 1) {
        input.push_back(char16_t(next(0x800)));
      } else if (k == 2) {
        input.push_back(char16_t(0x800 + next(0xd000)));
      } else if (k == 3) {
        input.push_back(char16_t(0xd800 + next(0x800)));
      } else {
        input.push_back(char16_t(0xd800 + next(0x400)));
        input.push_back(char16_t(0xdc00 + next(0x400)));
      }
    }
    input.resize(size);

    std::vector<char> expected;
    const size_t output_size = next(uint32_t(3 * size + 4));
    size_t read = 0;
    while (read < size) {
      const uint32_t word = input[read];
      const bool pair = word >= 0xd800 && word <= 0xdbff && read + 1 < size &&
                        input[read + 1] >= 0xdc00 && input[read + 1] <= 0xdfff;
      char bytes[4];
      size_t count = 0;
      if (word < 0x80) {
        bytes[count++] = char(word);
      } else if (word < 0x800) {
        bytes[count++] = char(0xc0 | (word >> 6));
        bytes[count++] = char(0x80 | (word & 0x3f));
      } else if (pair) {
        const uint32_t value =
            0x10000 + ((word - 0xd800) << 10) + (input[read + 1] - 0xdc00);
        bytes[count++] = char(0xf0 | (value >> 18));
        bytes[count++] = char(0x80 | ((value >> 12) & 0x3f));
        bytes[count++] = char(0x80 | ((value >> 6) & 0x3f));
        bytes[count++] = char(0x80 | (value & 0x3f));
      } else {
        const uint32_t value = word >= 0xd800 && word <= 0xdfff ? 0xfffd : word;
        bytes[count++] = char(0xe0 | (value >> 12));
        bytes[count++] = char(0x80 | ((value >> 6) & 0x3f));
        bytes[count++] = char(0x80 | (value & 0x3f));
      }
      if (expected.size() + count > output_size) {
        break;
      }
      for (size_t i = 0; i < count; i++) {
        expected.push_back(bytes[i]);
      }
      read += pair ? 2 : 1;
    }

    std::vector<char> output(output_size + 8, char(0x55));
    const simdutf::full_result result =
        simdutf::convert_utf16_to_utf8_with_replacement_safe(
            input.data(), input.size(), output.data(), output_size);
    ASSERT_EQUAL(result.input_count, read);
    ASSERT_EQUAL(result.output_count, expected.size());
    ASSERT_EQUAL(result.error,
                 read == size ? simdutf::error_code::SUCCESS
                              : simdutf::error_code::OUTPUT_BUFFER_TOO_SMALL);
    ASSERT_TRUE(std::equal(expected.begin(), expected.end(), output.begin()));
    for (size_t i = output_size; i < output.size(); i++) {
      ASSERT_EQUAL(output[i], char(0x55));
    }
  }
}

// Test: valid UTF-16 should produce the same output as convert_utf16_to_utf8
TEST(valid_utf16le_roundtrip) {
  // ASCII + BMP characters
  std::vector<char16_t> input = {u'H',      u'e', u'l', u'l', u'o', u' ',
                                 u'\u00e9',  // e-acute (2-byte UTF-8)
                                 u'\u4e16',  // CJK character (3-byte UTF-8)
                                 u'\u754c'}; // CJK character (3-byte UTF-8)
  size_t expected_len =
      simdutf::utf8_length_from_utf16le(input.data(), input.size());
  std::vector<char> expected(expected_len);
  size_t written_expected = implementation.convert_utf16le_to_utf8(
      input.data(), input.size(), expected.data());

  std::vector<char> actual(expected_len + 10);
  size_t written_actual =
      implementation.convert_utf16le_to_utf8_with_replacement(
          input.data(), input.size(), actual.data());

  ASSERT_EQUAL(written_expected, written_actual);
  ASSERT_TRUE(std::memcmp(expected.data(), actual.data(), written_actual) == 0);
}

// Test: valid surrogate pairs should produce correct 4-byte UTF-8
TEST(valid_surrogate_pair_le) {
  // U+1F600 (grinning face) = D83D DE00
  std::vector<char16_t> input = {to_utf16le(char16_t(0xD83D)),
                                 to_utf16le(char16_t(0xDE00))};
  std::vector<char> output(8);
  size_t written = implementation.convert_utf16le_to_utf8_with_replacement(
      input.data(), input.size(), output.data());
  ASSERT_EQUAL(written, size_t(4));
  // U+1F600 in UTF-8: F0 9F 98 80
  ASSERT_EQUAL(uint8_t(output[0]), uint8_t(0xF0));
  ASSERT_EQUAL(uint8_t(output[1]), uint8_t(0x9F));
  ASSERT_EQUAL(uint8_t(output[2]), uint8_t(0x98));
  ASSERT_EQUAL(uint8_t(output[3]), uint8_t(0x80));
}

// Test: unpaired high surrogate should be replaced with U+FFFD
TEST(unpaired_high_surrogate_le) {
  // D800 followed by a regular character
  std::vector<char16_t> input = {to_utf16le(char16_t(0xD800)),
                                 to_utf16le(u'A')};
  std::vector<char> output(8);
  size_t written = implementation.convert_utf16le_to_utf8_with_replacement(
      input.data(), input.size(), output.data());
  // U+FFFD (3 bytes) + 'A' (1 byte) = 4
  ASSERT_EQUAL(written, size_t(4));
  ASSERT_TRUE(std::memcmp(output.data(), fffd_utf8, 3) == 0);
  ASSERT_EQUAL(output[3], 'A');
}

// Test: unpaired low surrogate should be replaced with U+FFFD
TEST(unpaired_low_surrogate_le) {
  // DC00 (low surrogate without preceding high surrogate)
  std::vector<char16_t> input = {to_utf16le(u'B'), to_utf16le(char16_t(0xDC00)),
                                 to_utf16le(u'C')};
  std::vector<char> output(16);
  size_t written = implementation.convert_utf16le_to_utf8_with_replacement(
      input.data(), input.size(), output.data());
  // 'B' (1) + U+FFFD (3) + 'C' (1) = 5
  ASSERT_EQUAL(written, size_t(5));
  ASSERT_EQUAL(output[0], 'B');
  ASSERT_TRUE(std::memcmp(output.data() + 1, fffd_utf8, 3) == 0);
  ASSERT_EQUAL(output[4], 'C');
}

// Test: high surrogate at end of string
TEST(high_surrogate_at_end_le) {
  std::vector<char16_t> input = {to_utf16le(u'X'),
                                 to_utf16le(char16_t(0xD800))};
  std::vector<char> output(8);
  size_t written = implementation.convert_utf16le_to_utf8_with_replacement(
      input.data(), input.size(), output.data());
  // 'X' (1) + U+FFFD (3) = 4
  ASSERT_EQUAL(written, size_t(4));
  ASSERT_EQUAL(output[0], 'X');
  ASSERT_TRUE(std::memcmp(output.data() + 1, fffd_utf8, 3) == 0);
}

// Test: two consecutive unpaired high surrogates
TEST(consecutive_unpaired_high_surrogates_le) {
  std::vector<char16_t> input = {to_utf16le(char16_t(0xD800)),
                                 to_utf16le(char16_t(0xD801))};
  std::vector<char> output(16);
  size_t written = implementation.convert_utf16le_to_utf8_with_replacement(
      input.data(), input.size(), output.data());
  // Two U+FFFD = 6 bytes
  ASSERT_EQUAL(written, size_t(6));
  ASSERT_TRUE(std::memcmp(output.data(), fffd_utf8, 3) == 0);
  ASSERT_TRUE(std::memcmp(output.data() + 3, fffd_utf8, 3) == 0);
}

// Test: low surrogate followed by high surrogate (reversed pair)
TEST(reversed_surrogate_pair_le) {
  std::vector<char16_t> input = {to_utf16le(char16_t(0xDC00)),
                                 to_utf16le(char16_t(0xD800))};
  std::vector<char> output(16);
  size_t written = implementation.convert_utf16le_to_utf8_with_replacement(
      input.data(), input.size(), output.data());
  // Both unpaired: two U+FFFD = 6 bytes
  ASSERT_EQUAL(written, size_t(6));
  ASSERT_TRUE(std::memcmp(output.data(), fffd_utf8, 3) == 0);
  ASSERT_TRUE(std::memcmp(output.data() + 3, fffd_utf8, 3) == 0);
}

// Test: empty input
TEST(empty_input_le) {
  std::vector<char> output(8);
  size_t written = implementation.convert_utf16le_to_utf8_with_replacement(
      nullptr, 0, output.data());
  ASSERT_EQUAL(written, size_t(0));
}

// Test: pure ASCII
TEST(pure_ascii_le) {
  std::vector<char16_t> input = {to_utf16le(u'H'), to_utf16le(u'e'),
                                 to_utf16le(u'l'), to_utf16le(u'l'),
                                 to_utf16le(u'o')};
  std::vector<char> output(8);
  size_t written = implementation.convert_utf16le_to_utf8_with_replacement(
      input.data(), input.size(), output.data());
  ASSERT_EQUAL(written, size_t(5));
  ASSERT_TRUE(std::memcmp(output.data(), "Hello", 5) == 0);
}

TEST(valid_utf16be_roundtrip) {
  std::vector<char16_t> input = {
      to_utf16be(u'H'),      to_utf16be(u'e'),      to_utf16be(u'l'),
      to_utf16be(u'l'),      to_utf16be(u'o'),      to_utf16be(u' '),
      to_utf16be(u'\u00e9'), to_utf16be(u'\u4e16'), to_utf16be(u'\u754c')};
  size_t expected_len =
      simdutf::utf8_length_from_utf16be(input.data(), input.size());
  std::vector<char> expected(expected_len);
  size_t written_expected = implementation.convert_utf16be_to_utf8(
      input.data(), input.size(), expected.data());

  std::vector<char> actual(expected_len + 10);
  size_t written_actual =
      implementation.convert_utf16be_to_utf8_with_replacement(
          input.data(), input.size(), actual.data());

  ASSERT_EQUAL(written_expected, written_actual);
  ASSERT_TRUE(std::memcmp(expected.data(), actual.data(), written_actual) == 0);
}

TEST(valid_surrogate_pair_be) {
  std::vector<char16_t> input = {to_utf16be(char16_t(0xD83D)),
                                 to_utf16be(char16_t(0xDE00))};
  std::vector<char> output(8);
  size_t written = implementation.convert_utf16be_to_utf8_with_replacement(
      input.data(), input.size(), output.data());
  ASSERT_EQUAL(written, size_t(4));
  ASSERT_EQUAL(uint8_t(output[0]), uint8_t(0xF0));
  ASSERT_EQUAL(uint8_t(output[1]), uint8_t(0x9F));
  ASSERT_EQUAL(uint8_t(output[2]), uint8_t(0x98));
  ASSERT_EQUAL(uint8_t(output[3]), uint8_t(0x80));
}

TEST(unpaired_high_surrogate_be) {
  std::vector<char16_t> input = {to_utf16be(char16_t(0xD800)),
                                 to_utf16be(u'A')};
  std::vector<char> output(8);
  size_t written = implementation.convert_utf16be_to_utf8_with_replacement(
      input.data(), input.size(), output.data());
  ASSERT_EQUAL(written, size_t(4));
  ASSERT_TRUE(std::memcmp(output.data(), fffd_utf8, 3) == 0);
  ASSERT_EQUAL(output[3], 'A');
}

TEST(unpaired_low_surrogate_be) {
  std::vector<char16_t> input = {to_utf16be(u'B'), to_utf16be(char16_t(0xDC00)),
                                 to_utf16be(u'C')};
  std::vector<char> output(16);
  size_t written = implementation.convert_utf16be_to_utf8_with_replacement(
      input.data(), input.size(), output.data());
  ASSERT_EQUAL(written, size_t(5));
  ASSERT_EQUAL(output[0], 'B');
  ASSERT_TRUE(std::memcmp(output.data() + 1, fffd_utf8, 3) == 0);
  ASSERT_EQUAL(output[4], 'C');
}

TEST(reversed_surrogate_pair_be) {
  std::vector<char16_t> input = {to_utf16be(char16_t(0xDC00)),
                                 to_utf16be(char16_t(0xD800))};
  std::vector<char> output(16);
  size_t written = implementation.convert_utf16be_to_utf8_with_replacement(
      input.data(), input.size(), output.data());
  ASSERT_EQUAL(written, size_t(6));
  ASSERT_TRUE(std::memcmp(output.data(), fffd_utf8, 3) == 0);
  ASSERT_TRUE(std::memcmp(output.data() + 3, fffd_utf8, 3) == 0);
}

TEST(length_consistency_be) {
  std::vector<char16_t> input = {to_utf16be(u'A'),
                                 to_utf16be(char16_t(0xD83D)),
                                 to_utf16be(char16_t(0xDE00)),
                                 to_utf16be(char16_t(0xD800)),
                                 to_utf16be(u'B'),
                                 to_utf16be(char16_t(0xDC00)),
                                 to_utf16be(char16_t(0xDC00)),
                                 to_utf16be(char16_t(0xD800)),
                                 to_utf16be(u'\u4e16')};

  simdutf::result len_result =
      simdutf::utf8_length_from_utf16be_with_replacement(input.data(),
                                                         input.size());

  std::vector<char> output(input.size() * 3 + 4);
  size_t written = implementation.convert_utf16be_to_utf8_with_replacement(
      input.data(), input.size(), output.data());

  ASSERT_EQUAL(len_result.count, written);
}

TEST(matches_well_formed_approach_be) {
  std::vector<char16_t> input = {to_utf16be(u'A'),
                                 to_utf16be(char16_t(0xD800)),
                                 to_utf16be(u'B'),
                                 to_utf16be(char16_t(0xDC00)),
                                 to_utf16be(char16_t(0xDC00)),
                                 to_utf16be(char16_t(0xD800)),
                                 to_utf16be(char16_t(0xD83D)),
                                 to_utf16be(char16_t(0xDE00))};

  std::vector<char16_t> well_formed(input.size());
  simdutf::to_well_formed_utf16be(input.data(), input.size(),
                                  well_formed.data());
  size_t utf8_len =
      simdutf::utf8_length_from_utf16be(well_formed.data(), well_formed.size());
  std::vector<char> expected(utf8_len + 1);
  size_t written_expected = simdutf::convert_utf16be_to_utf8(
      well_formed.data(), well_formed.size(), expected.data());

  std::vector<char> actual(utf8_len + 1);
  size_t written_actual =
      implementation.convert_utf16be_to_utf8_with_replacement(
          input.data(), input.size(), actual.data());

  ASSERT_EQUAL(written_expected, written_actual);
  ASSERT_TRUE(std::memcmp(expected.data(), actual.data(), written_actual) == 0);
}

TEST(output_is_valid_utf8_be) {
  std::vector<char16_t> input = {to_utf16be(u'A'),
                                 to_utf16be(char16_t(0xD83D)),
                                 to_utf16be(char16_t(0xDE00)),
                                 to_utf16be(char16_t(0xD800)),
                                 to_utf16be(u'B'),
                                 to_utf16be(char16_t(0xDC00)),
                                 to_utf16be(u'\u4e16')};

  std::vector<char> output(input.size() * 3 + 4);
  size_t written = implementation.convert_utf16be_to_utf8_with_replacement(
      input.data(), input.size(), output.data());

  ASSERT_TRUE(simdutf::validate_utf8(output.data(), written));
}

// Test: consistency with utf8_length_from_utf16_with_replacement
TEST_LOOP(length_consistency_le) {
  const size_t length = 64 + (seed % 128);
  std::mt19937 gen(seed);
  std::uniform_int_distribution<uint16_t> dist(0, 0xFFFF);

  std::vector<char16_t> input(length);
  for (size_t i = 0; i < length; i++) {
    input[i] = static_cast<char16_t>(dist(gen));
  }

  simdutf::result len_result =
      simdutf::utf8_length_from_utf16le_with_replacement(input.data(),
                                                         input.size());

  std::vector<char> output(length * 3 + 1);
  size_t written = implementation.convert_utf16le_to_utf8_with_replacement(
      input.data(), input.size(), output.data());

  ASSERT_EQUAL(len_result.count, written);
}

// Test: output matches to_well_formed_utf16 + convert_utf16_to_utf8 approach
TEST_LOOP(matches_well_formed_approach_le) {
  const size_t length = 32 + (seed % 64);
  std::mt19937 gen(seed);
  std::uniform_int_distribution<uint16_t> dist(0, 0xFFFF);

  std::vector<char16_t> input(length);
  for (size_t i = 0; i < length; i++) {
    input[i] = static_cast<char16_t>(dist(gen));
  }

  // Approach 1: to_well_formed_utf16 + convert_utf16_to_utf8
  std::vector<char16_t> well_formed(length);
  simdutf::to_well_formed_utf16le(input.data(), length, well_formed.data());
  size_t utf8_len =
      simdutf::utf8_length_from_utf16le(well_formed.data(), length);
  std::vector<char> expected(utf8_len + 1);
  size_t written_expected = simdutf::convert_utf16le_to_utf8(
      well_formed.data(), length, expected.data());

  // Approach 2: convert_utf16_to_utf8_with_replacement (new function)
  std::vector<char> actual(utf8_len + 1);
  size_t written_actual =
      implementation.convert_utf16le_to_utf8_with_replacement(
          input.data(), length, actual.data());

  ASSERT_EQUAL(written_expected, written_actual);
  ASSERT_TRUE(std::memcmp(expected.data(), actual.data(), written_actual) == 0);
}

// Test: output is always valid UTF-8
TEST_LOOP(output_is_valid_utf8_le) {
  const size_t length = 64 + (seed % 256);
  std::mt19937 gen(seed);
  std::uniform_int_distribution<uint16_t> dist(0, 0xFFFF);

  std::vector<char16_t> input(length);
  for (size_t i = 0; i < length; i++) {
    input[i] = static_cast<char16_t>(dist(gen));
  }

  std::vector<char> output(length * 3 + 1);
  size_t written = implementation.convert_utf16le_to_utf8_with_replacement(
      input.data(), input.size(), output.data());

  ASSERT_TRUE(simdutf::validate_utf8(output.data(), written));
}

// Stress the SIMD block boundaries: slide an unpaired high surrogate, an
// unpaired low surrogate, and a valid surrogate pair through every offset of a
// multi-block buffer, comparing the with_replacement output byte-for-byte
// against the independent to_well_formed + convert oracle. This is the case a
// naive SIMD implementation is most likely to get wrong (a valid pair or a lone
// surrogate landing on a 16-unit lane boundary).
TEST(surrogate_sweep_across_boundaries_le) {
  const size_t length = 200; // spans many 16-unit SIMD lanes
  for (size_t p = 0; p + 1 < length; p++) {
    for (int mode = 0; mode < 3; mode++) {
      std::vector<char16_t> input(length);
      for (size_t i = 0; i < length; i++) {
        // valid, non-surrogate BMP content (mix of 1-, 2- and 3-byte forms)
        input[i] = to_utf16le(char16_t(0x0041 + (i % 0x0500)));
      }
      if (mode == 0) {
        input[p] = to_utf16le(char16_t(0xD800)); // unpaired high
      } else if (mode == 1) {
        input[p] = to_utf16le(char16_t(0xDC00)); // unpaired low
      } else {
        input[p] = to_utf16le(char16_t(0xD800)); // valid pair straddling p/p+1
        input[p + 1] = to_utf16le(char16_t(0xDC00));
      }

      // Oracle: replace unpaired surrogates, then convert as valid UTF-16.
      std::vector<char16_t> well_formed(length);
      simdutf::to_well_formed_utf16le(input.data(), length, well_formed.data());
      const size_t utf8_len =
          simdutf::utf8_length_from_utf16le(well_formed.data(), length);
      std::vector<char> expected(utf8_len + 1);
      const size_t nexp = simdutf::convert_utf16le_to_utf8(
          well_formed.data(), length, expected.data());

      std::vector<char> actual(utf8_len + 1);
      const size_t nact =
          implementation.convert_utf16le_to_utf8_with_replacement(
              input.data(), length, actual.data());

      ASSERT_EQUAL(nexp, nact);
      ASSERT_TRUE(std::memcmp(expected.data(), actual.data(), nact) == 0);
    }
  }
}

namespace {
std::string replacement_reference(const std::vector<char16_t> &input,
                                  bool &any_surrogates) {
  std::string out;
  any_surrogates = false;
  for (size_t i = 0; i < input.size(); i++) {
    uint32_t c = input[i];
    if (c >= 0xd800 && c <= 0xdfff) {
      any_surrogates = true;
      if (c <= 0xdbff && i + 1 < input.size() && input[i + 1] >= 0xdc00 &&
          input[i + 1] <= 0xdfff) {
        c = 0x10000 + ((c - 0xd800) << 10) + (input[i + 1] - 0xdc00);
        i++;
      } else {
        c = 0xfffd;
      }
    }
    if (c < 0x80) {
      out += char(c);
    } else if (c < 0x800) {
      out += char(0xc0 | (c >> 6));
      out += char(0x80 | (c & 0x3f));
    } else if (c < 0x10000) {
      out += char(0xe0 | (c >> 12));
      out += char(0x80 | ((c >> 6) & 0x3f));
      out += char(0x80 | (c & 0x3f));
    } else {
      out += char(0xf0 | (c >> 18));
      out += char(0x80 | ((c >> 12) & 0x3f));
      out += char(0x80 | ((c >> 6) & 0x3f));
      out += char(0x80 | (c & 0x3f));
    }
  }
  return out;
}
} // namespace

TEST(replacement_all_positions_and_short_sizes) {
  const std::vector<std::vector<char16_t>> patterns = {
      {}, {0xd800}, {0xdc00}, {0xdbff, 0xdfff}, {0xdc00, 0xd800}};
  std::vector<char16_t> input;
  std::vector<char16_t> le;
  std::vector<char16_t> be;
  for (const char16_t fill :
       {char16_t(0x61), char16_t(0xe9), char16_t(0x4e2d)}) {
    for (size_t size = 0; size <= 200; size++) {
      for (const auto &pattern : patterns) {
        for (size_t pos = 0; pos + pattern.size() <= size; pos++) {
          if (pattern.empty() && pos != 0) {
            break;
          }
          input.assign(size, fill);
          for (size_t i = 0; i < pattern.size(); i++) {
            input[pos + i] = pattern[i];
          }
          bool any_surrogates;
          const std::string expected =
              replacement_reference(input, any_surrogates);
          le.resize(size);
          be.resize(size);
          for (size_t i = 0; i < size; i++) {
            const char16_t swapped = char16_t(input[i] >> 8 | input[i] << 8);
#if SIMDUTF_IS_BIG_ENDIAN
            le[i] = swapped;
            be[i] = input[i];
#else
            le[i] = input[i];
            be[i] = swapped;
#endif
          }
          const auto error =
              any_surrogates ? simdutf::SURROGATE : simdutf::SUCCESS;
          const simdutf::result le_length =
              implementation.utf8_length_from_utf16le_with_replacement(
                  le.data(), size);
          ASSERT_EQUAL(le_length.count, expected.size());
          ASSERT_EQUAL(le_length.error, error);
          const simdutf::result be_length =
              implementation.utf8_length_from_utf16be_with_replacement(
                  be.data(), size);
          ASSERT_EQUAL(be_length.count, expected.size());
          ASSERT_EQUAL(be_length.error, error);

          std::vector<char> output(expected.size());
          ASSERT_EQUAL(implementation.convert_utf16le_to_utf8_with_replacement(
                           le.data(), size, output.data()),
                       expected.size());
          ASSERT_TRUE(std::string(output.begin(), output.end()) == expected);
          output.assign(expected.size(), 0);
          ASSERT_EQUAL(implementation.convert_utf16be_to_utf8_with_replacement(
                           be.data(), size, output.data()),
                       expected.size());
          ASSERT_TRUE(std::string(output.begin(), output.end()) == expected);
        }
      }
    }
  }
}

#if SIMDUTF_CPLUSPLUS23

namespace {

// makes a UTF-16 string with an unpaired high surrogate: 'A', 0xD800, 'B'
template <simdutf::endianness e> constexpr auto make_input_with_unpaired() {
  simdutf::tests::helpers::CTString<
      char16_t, 3,
      e == simdutf::endianness::BIG ? std::endian::big : std::endian::little>
      data{};
  data[0] = simdutf::scalar::utf16::swap_if_needed<e>(u'A');
  data[1] = simdutf::scalar::utf16::swap_if_needed<e>(char16_t(0xD800));
  data[2] = simdutf::scalar::utf16::swap_if_needed<e>(u'B');
  return data;
}

// expected output: 'A' (1 byte) + U+FFFD (3 bytes: EF BF BD) + 'B' (1 byte)
constexpr auto make_expected_output() {
  simdutf::tests::helpers::CTString<char, 5> data{};
  data[0] = 'A';
  data[1] = char(0xEF);
  data[2] = char(0xBF);
  data[3] = char(0xBD);
  data[4] = 'B';
  return data;
}

template <auto input> constexpr auto invoke_convert_with_replacement() {
  // 'A' = 1 byte, unpaired surrogate = 3 bytes (U+FFFD), 'B' = 1 byte
  simdutf::tests::helpers::CTString<char, 5> output{};
  std::size_t written;
  if constexpr (decltype(input)::endianness == std::endian::little) {
    written = simdutf::convert_utf16le_to_utf8_with_replacement(input, output);
  } else {
    written = simdutf::convert_utf16be_to_utf8_with_replacement(input, output);
  }
  if (written != output.size()) {
    throw "unexpected length";
  }
  return output;
}

} // namespace

TEST(compile_time_convert_utf16le_to_utf8_with_replacement) {
  using enum simdutf::endianness;
  constexpr auto input = make_input_with_unpaired<LITTLE>();
  constexpr auto result = invoke_convert_with_replacement<input>();
  constexpr auto expected = make_expected_output();
  static_assert(result == expected);
}

TEST(compile_time_convert_utf16be_to_utf8_with_replacement) {
  using enum simdutf::endianness;
  constexpr auto input = make_input_with_unpaired<BIG>();
  constexpr auto result = invoke_convert_with_replacement<input>();
  constexpr auto expected = make_expected_output();
  static_assert(result == expected);
}

TEST(compile_time_convert_utf16_to_utf8_with_replacement_safe) {
  using enum simdutf::endianness;
  constexpr auto result = []() {
    constexpr auto input = make_input_with_unpaired<NATIVE>();
    simdutf::tests::helpers::CTString<char, 4> output{};
    return simdutf::convert_utf16_to_utf8_with_replacement_safe(input, output);
  }();
  static_assert(result.error == simdutf::OUTPUT_BUFFER_TOO_SMALL);
  static_assert(result.input_count == 2);
  static_assert(result.output_count == 4);
}

#endif // SIMDUTF_CPLUSPLUS23

TEST_MAIN
