#include "simdutf.h"

#include <random>
#include <vector>

#include <tests/helpers/compiletime_conversions.h>
#include <tests/helpers/fixed_string.h>
#include <tests/helpers/random_utf16.h>
#include <tests/helpers/test.h>

#if SIMDUTF_IS_BIG_ENDIAN
constexpr char16_t replacement_le = 0xFDFF;
constexpr char16_t replacement_be = 0xFFFD;
#else
constexpr char16_t replacement_le = 0xFFFD;
constexpr char16_t replacement_be = 0xFDFF;
#endif

TEST_LOOP(to_well_formed_utf16le_single_surrogate) {
  const size_t length = 128;
  std::vector<uint16_t> utf16(length);
#if SIMDUTF_IS_BIG_ENDIAN
  std::vector<char16_t> surrogates = {0x00D8, 0x00DC, 0xFFDF, 0x00D8, 0x00DC};
#else
  std::vector<char16_t> surrogates = {0xD800, 0xDC00, 0xDFFF, 0xD800, 0xDC00};
#endif
  std::vector<char16_t> output(length);
  for (size_t j = 0; j < length; j++)
    utf16[j] = 0;
  for (size_t j = 0; j < length; j++) {
    for (char16_t surrogate : surrogates) {
      utf16[j] = surrogate;
      simdutf::result utf8_length =
          implementation.utf8_length_from_utf16le_with_replacement(
              (const char16_t *)utf16.data(), utf16.size());
      std::fill(output.begin(), output.end(), 0);
      implementation.to_well_formed_utf16le((const char16_t *)utf16.data(),
                                            utf16.size(), output.data());
      size_t utf8_length_check = implementation.utf8_length_from_utf16le(
          (const char16_t *)output.data(), utf16.size());
      ASSERT_EQUAL(output[j], replacement_le);
      ASSERT_EQUAL(utf8_length.count, utf8_length_check);

      utf16[j] = 0x0000; // Reset to a valid character
    }
  }
}

TEST_LOOP(to_well_formed_utf16be_single_surrogate) {
  const size_t length = 128;
  std::vector<uint16_t> utf16(length);
#if SIMDUTF_IS_BIG_ENDIAN
  std::vector<char16_t> surrogates = {0xD800, 0xDC00, 0xDFFF, 0xD800, 0xDC00};
#else
  std::vector<char16_t> surrogates = {0x00D8, 0x00DC, 0xFFDF, 0x00D8, 0x00DC};
#endif
  std::vector<char16_t> output(length);
  for (size_t j = 0; j < length; j++) {
    for (char16_t surrogate : surrogates) {
      utf16[j] = surrogate;
      simdutf::result utf8_length =
          implementation.utf8_length_from_utf16be_with_replacement(
              (const char16_t *)utf16.data(), utf16.size());
      std::fill(output.begin(), output.end(), 0);
      implementation.to_well_formed_utf16be((const char16_t *)utf16.data(),
                                            utf16.size(), output.data());
      size_t utf8_length_check = implementation.utf8_length_from_utf16be(
          (const char16_t *)output.data(), utf16.size());
      ASSERT_EQUAL(output[j], replacement_be);
      ASSERT_EQUAL(utf8_length.count, utf8_length_check);
      ASSERT_EQUAL(utf8_length.error, simdutf::SURROGATE);
      utf16[j] = 0x0000; // Reset to a valid character
    }
  }
}

// Should be the identity on valid input
TEST_LOOP(to_well_formed_utf16le_for_valid_input_surrogate_pairs_short) {
  simdutf::tests::helpers::random_utf16 generator{seed, 0, 1};
  const auto utf16{generator.generate_le(8)};
  const auto len = utf16.size();
  std::vector<char16_t> output(len);
  simdutf::result utf8_length =
      implementation.utf8_length_from_utf16le_with_replacement(utf16.data(),
                                                               len);
  implementation.to_well_formed_utf16le(utf16.data(), len, output.data());
  size_t utf8_length_check =
      implementation.utf8_length_from_utf16le(output.data(), len);
  ASSERT_EQUAL(output, utf16);
  ASSERT_EQUAL(utf8_length.count, utf8_length_check);
}

TEST_LOOP(to_well_formed_utf16be_for_valid_input_surrogate_pairs_short) {
  simdutf::tests::helpers::random_utf16 generator{seed, 0, 1};
  const auto utf16{generator.generate_be(8)};
  const auto len = utf16.size();
  std::vector<char16_t> output(len);
  simdutf::result utf8_length =
      implementation.utf8_length_from_utf16be_with_replacement(utf16.data(),
                                                               len);
  implementation.to_well_formed_utf16be(utf16.data(), len, output.data());
  size_t utf8_length_check =
      implementation.utf8_length_from_utf16be(output.data(), len);
  ASSERT_EQUAL(output, utf16);
  ASSERT_EQUAL(utf8_length.count, utf8_length_check);
}

TEST_LOOP(to_well_formed_utf16le_for_valid_input_surrogate_pairs_long) {
  simdutf::tests::helpers::random_utf16 generator{seed, 0, 1};
  const auto utf16{generator.generate_le(512)};
  const auto len = utf16.size();
  std::vector<char16_t> output(len);
  simdutf::result utf8_length =
      implementation.utf8_length_from_utf16le_with_replacement(utf16.data(),
                                                               len);
  implementation.to_well_formed_utf16le(utf16.data(), len, output.data());
  size_t utf8_length_check =
      implementation.utf8_length_from_utf16le(output.data(), len);
  ASSERT_EQUAL(output, utf16);
  ASSERT_EQUAL(utf8_length.count, utf8_length_check);
}

TEST_LOOP(to_well_formed_utf16be_for_valid_input_surrogate_pairs_long) {
  simdutf::tests::helpers::random_utf16 generator{seed, 0, 1};
  const auto utf16{generator.generate_be(512)};
  const auto len = utf16.size();
  std::vector<char16_t> output(len);
  simdutf::result utf8_length =
      implementation.utf8_length_from_utf16be_with_replacement(utf16.data(),
                                                               len);
  implementation.to_well_formed_utf16be(utf16.data(), len, output.data());
  size_t utf8_length_check =
      implementation.utf8_length_from_utf16be(output.data(), len);
  ASSERT_EQUAL(output, utf16);
  ASSERT_EQUAL(utf8_length.count, utf8_length_check);
}

TEST_LOOP(to_well_formed_utf16le_for_valid_input_mixed_long) {
  simdutf::tests::helpers::random_utf16 generator{seed, 1, 1};
  const auto utf16{generator.generate_le(512)};
  const auto len = utf16.size();
  std::vector<char16_t> output(len);
  simdutf::result utf8_length =
      implementation.utf8_length_from_utf16le_with_replacement(utf16.data(),
                                                               len);
  implementation.to_well_formed_utf16le(utf16.data(), len, output.data());
  size_t utf8_length_check =
      implementation.utf8_length_from_utf16le(output.data(), len);
  ASSERT_EQUAL(output, utf16);
  ASSERT_EQUAL(utf8_length.count, utf8_length_check);
}

TEST_LOOP(to_well_formed_utf16be_for_valid_input_mixed_long) {
  simdutf::tests::helpers::random_utf16 generator{seed, 1, 1};
  const auto utf16{generator.generate_be(512)};
  const auto len = utf16.size();
  std::vector<char16_t> output(len);
  simdutf::result utf8_length =
      implementation.utf8_length_from_utf16be_with_replacement(utf16.data(),
                                                               len);
  implementation.to_well_formed_utf16be(utf16.data(), len, output.data());
  size_t utf8_length_check =
      implementation.utf8_length_from_utf16be(output.data(), len);
  ASSERT_EQUAL(output, utf16);
  ASSERT_EQUAL(utf8_length.count, utf8_length_check);
}

TEST_LOOP(to_well_formed_utf16le_for_valid_input_mixed_long_self) {
  simdutf::tests::helpers::random_utf16 generator{seed, 1, 1};
  const auto utf16{generator.generate_le(512)};
  const auto len = utf16.size();
  std::vector<char16_t> output = utf16;
  simdutf::result utf8_length =
      implementation.utf8_length_from_utf16le_with_replacement(output.data(),
                                                               len);
  implementation.to_well_formed_utf16le(output.data(), len, output.data());
  size_t utf8_length_check =
      implementation.utf8_length_from_utf16le(output.data(), len);
  ASSERT_EQUAL(output, utf16);
  ASSERT_EQUAL(utf8_length.count, utf8_length_check);
}

TEST_LOOP(to_well_formed_utf16be_for_valid_input_mixed_long_self) {
  simdutf::tests::helpers::random_utf16 generator{seed, 1, 1};
  const auto utf16{generator.generate_be(512)};
  const auto len = utf16.size();
  std::vector<char16_t> output = utf16;
  simdutf::result utf8_length =
      implementation.utf8_length_from_utf16be_with_replacement(output.data(),
                                                               len);
  implementation.to_well_formed_utf16be(output.data(), len, output.data());
  size_t utf8_length_check =
      implementation.utf8_length_from_utf16be(output.data(), len);
  ASSERT_EQUAL(output, utf16);
  ASSERT_EQUAL(utf8_length.count, utf8_length_check);
}

std::vector<char16_t> random_testcase(size_t n, std::mt19937 &rng) {
  std::uniform_int_distribution<int> dist(0, 0xFFFF);
  std::uniform_int_distribution<int> disthl(0, 3);
  std::vector<char16_t> buf(n);
  for (size_t i = 0; i < n; ++i) {
    uint16_t random_value(dist(rng));
    uint8_t random_hl(disthl(rng));
    if (random_hl == 0) { // 25% for low surrogate
      buf[i] = 0xD800 | (random_value & 0x07FF);
    } else if (random_hl == 1) { // Another 25% for high surrogate
      buf[i] = 0xDC00 | (random_value & 0x07FF);
    } else {
      // Generate any other character in the char16_t range
      // could be a surrogate pair...
      buf[i] = random_value;
    }
  }
  return buf;
}

TEST(to_well_formed_utf16le_bad_input) {
  std::mt19937 gen((std::mt19937::result_type)(42));
  for (size_t i = 0; i < 1000; i++) {
    auto utf16 = random_testcase(512, gen);
    auto len = utf16.size();
    std::vector<char16_t> output(len);
    simdutf::result utf8_length =
        implementation.utf8_length_from_utf16le_with_replacement(utf16.data(),
                                                                 len);
    implementation.to_well_formed_utf16le(utf16.data(), len, output.data());
    for (size_t j = 0; j < len; j++) {
      if (utf16[j] != output[j]) {
        ASSERT_EQUAL(output[j], replacement_le);
        ASSERT_EQUAL(utf8_length.error, simdutf::SURROGATE);
      }
    }
    size_t utf8_length_check =
        implementation.utf8_length_from_utf16le(output.data(), len);
    ASSERT_TRUE(implementation.validate_utf16le(output.data(), len));
    ASSERT_EQUAL(utf8_length.count, utf8_length_check);
  }
}

TEST(to_well_formed_utf16be_bad_input) {
  std::mt19937 gen((std::mt19937::result_type)(42));
  for (size_t i = 0; i < 1000; i++) {
    auto utf16 = random_testcase(512, gen);
    auto len = utf16.size();
    std::vector<char16_t> output(len);
    simdutf::result utf8_length =
        implementation.utf8_length_from_utf16be_with_replacement(utf16.data(),
                                                                 len);
    implementation.to_well_formed_utf16be(utf16.data(), len, output.data());
    for (size_t j = 0; j < len; j++) {
      if (utf16[j] != output[j]) {
        ASSERT_EQUAL(output[j], replacement_be);
        ASSERT_EQUAL(utf8_length.error, simdutf::SURROGATE);
      }
    }
    size_t utf8_length_check =
        implementation.utf8_length_from_utf16be(output.data(), len);
    ASSERT_TRUE(implementation.validate_utf16be(output.data(), len));
    ASSERT_EQUAL(utf8_length.count, utf8_length_check);
  }
}

TEST(to_well_formed_utf16le_bad_input_self) {
  std::mt19937 gen((std::mt19937::result_type)(42));
  for (size_t i = 0; i < 1000; i++) {
    auto utf16 = random_testcase(512, gen);
    auto len = utf16.size();
    std::vector<char16_t> output = utf16;
    simdutf::result utf8_length =
        implementation.utf8_length_from_utf16le_with_replacement(output.data(),
                                                                 len);
    implementation.to_well_formed_utf16le(output.data(), len, output.data());
    for (size_t j = 0; j < len; j++) {
      if (utf16[j] != output[j]) {
        ASSERT_EQUAL(output[j], replacement_le);
        ASSERT_EQUAL(utf8_length.error, simdutf::SURROGATE);
      }
    }
    size_t utf8_length_check =
        implementation.utf8_length_from_utf16le(output.data(), len);
    ASSERT_TRUE(implementation.validate_utf16le(output.data(), len));
    ASSERT_EQUAL(utf8_length.count, utf8_length_check);
  }
}

TEST(to_well_formed_utf16be_bad_input_self) {
  std::mt19937 gen((std::mt19937::result_type)(42));
  for (size_t i = 0; i < 1000; i++) {
    auto utf16 = random_testcase(512, gen);
    auto len = utf16.size();
    std::vector<char16_t> output = utf16;
    simdutf::result utf8_length =
        implementation.utf8_length_from_utf16be_with_replacement(output.data(),
                                                                 len);
    implementation.to_well_formed_utf16be(output.data(), len, output.data());
    for (size_t j = 0; j < len; j++) {
      if (utf16[j] != output[j]) {
        ASSERT_EQUAL(output[j], replacement_be);
        ASSERT_EQUAL(utf8_length.error, simdutf::SURROGATE);
      }
    }
    size_t utf8_length_check =
        implementation.utf8_length_from_utf16be(output.data(), len);
    ASSERT_TRUE(implementation.validate_utf16be(output.data(), len));
    ASSERT_EQUAL(utf8_length.count, utf8_length_check);
  }
}

namespace {
char16_t to_le(char16_t c) {
#if SIMDUTF_IS_BIG_ENDIAN
  return char16_t((c >> 8) | (c << 8));
#else
  return c;
#endif
}

std::vector<char16_t> reference_well_formed(const std::vector<char16_t> &in) {
  std::vector<char16_t> out(in);
  for (size_t i = 0; i < in.size(); i++) {
    const bool high = (in[i] & 0xfc00) == 0xd800;
    const bool low = (in[i] & 0xfc00) == 0xdc00;
    if (high && i + 1 < in.size() && (in[i + 1] & 0xfc00) == 0xdc00) {
      i++;
    } else if (high || low) {
      out[i] = 0xfffd;
    }
  }
  return out;
}
} // namespace

TEST(to_well_formed_utf16le_lone_surrogate_every_position) {
  const size_t lengths[] = {17,  63,  64,  65,  127, 128, 129, 191,
                            192, 255, 256, 257, 383, 384, 513, 1100};
  const char16_t lone[] = {0xd800, 0xdbff, 0xdc00, 0xdfff};
  for (size_t len : lengths) {
    for (int background = 0; background < 2; background++) {
      std::vector<char16_t> base(len);
      for (size_t i = 0; i < len; i++) {
        base[i] = background == 0 ? char16_t('a' + i % 26)
                                  : char16_t(i % 2 == 0 ? 0xd83d : 0xde00);
      }
      if (background == 1 && len % 2 == 1) {
        base[len - 1] = 'z';
      }
      for (size_t j = 0; j < len; j++) {
        for (char16_t bad : lone) {
          std::vector<char16_t> native = base;
          native[j] = bad;
          const std::vector<char16_t> expected = reference_well_formed(native);
          std::vector<char16_t> input(len);
          for (size_t i = 0; i < len; i++) {
            input[i] = to_le(native[i]);
          }
          std::vector<char16_t> copied(len);
          implementation.to_well_formed_utf16le(input.data(), len,
                                                copied.data());
          std::vector<char16_t> in_place = input;
          implementation.to_well_formed_utf16le(in_place.data(), len,
                                                in_place.data());
          for (size_t i = 0; i < len; i++) {
            ASSERT_EQUAL(copied[i], to_le(expected[i]));
            ASSERT_EQUAL(in_place[i], to_le(expected[i]));
          }
        }
      }
    }
  }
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

// makes a wellformed string in the requested endianness
template <simdutf::endianness e> constexpr auto make_wellformed() {
  simdutf::tests::helpers::CTString<
      char16_t, 5,
      e == simdutf::endianness::BIG ? std::endian::big : std::endian::little>
      data{};
  data[2] = simdutf::scalar::utf16::swap_if_needed<e>(0xfffd);
  return data;
}
} // namespace

TEST(compile_time_to_wellformed_big) {
  using namespace simdutf::tests::helpers;
  using enum simdutf::endianness;

  constexpr auto malformed = make_malformed<BIG>();
  constexpr auto replaced = to_wellformed(malformed);
  constexpr auto expected = make_wellformed<BIG>();
  static_assert(replaced == expected);
}

TEST(compile_time_to_wellformed_little) {
  using namespace simdutf::tests::helpers;
  using enum simdutf::endianness;

  constexpr auto malformed = make_malformed<LITTLE>();
  constexpr auto replaced = to_wellformed(malformed);
  constexpr auto expected = make_wellformed<LITTLE>();
  static_assert(replaced == expected);
}

namespace {
template <auto input> constexpr auto invoke_to_wellformed() {
  auto output = input;
  simdutf::to_well_formed_utf16(input, output);
  return output;
}
} // namespace

TEST(compile_time_to_wellformed_native) {

  using namespace simdutf::tests::helpers;
  using enum simdutf::endianness;

  constexpr auto malformed = make_malformed<NATIVE>();
  constexpr auto replaced = invoke_to_wellformed<malformed>();

  constexpr auto expected = make_wellformed<NATIVE>();
  static_assert(replaced == expected);
}

#endif

namespace {
std::vector<char16_t> random_surrogates(std::mt19937 &gen, size_t length,
                                        uint32_t pair_spacing,
                                        uint32_t lone_spacing) {
  std::vector<char16_t> v;
  while (v.size() < length) {
    if (gen() % lone_spacing == 0) {
      v.push_back(char16_t(0xD800 + gen() % 0x800));
    } else if (gen() % pair_spacing == 0) {
      v.push_back(char16_t(0xD800 + gen() % 0x400));
      v.push_back(char16_t(0xDC00 + gen() % 0x400));
    } else {
      v.push_back(char16_t(gen() % 0xD800));
    }
  }
  v.resize(length);
  return v;
}

std::vector<char16_t> reference_to_well_formed(const std::vector<char16_t> &v) {
  std::vector<char16_t> r = v;
  for (size_t i = 0; i < v.size(); i++) {
    const bool high = (v[i] & 0xFC00) == 0xD800;
    const bool low = (v[i] & 0xFC00) == 0xDC00;
    const bool paired =
        (high && i + 1 < v.size() && (v[i + 1] & 0xFC00) == 0xDC00) ||
        (low && i > 0 && (v[i - 1] & 0xFC00) == 0xD800);
    if ((high || low) && !paired) {
      r[i] = 0xFFFD;
    }
  }
  return r;
}

std::vector<char16_t> to_endian(std::vector<char16_t> v, bool big) {
#if SIMDUTF_IS_BIG_ENDIAN
  big = !big;
#endif
  if (big) {
    for (char16_t &c : v) {
      c = char16_t((c >> 8) | (c << 8));
    }
  }
  return v;
}
} // namespace

TEST_LOOP(to_well_formed_utf16_many_spacings) {
  std::mt19937 gen{uint32_t(seed)};
  for (uint32_t pair_spacing : {1, 40, 1000, 100000}) {
    for (uint32_t lone_spacing : {2, 24, 300, 5000, 1000000}) {
      const size_t length = gen() % 5000;
      const auto text =
          random_surrogates(gen, length, pair_spacing, lone_spacing);
      const auto fixed = reference_to_well_formed(text);
      for (bool big : {false, true}) {
        const auto input = to_endian(text, big);
        const auto expected = to_endian(fixed, big);
        std::vector<char16_t> output(length);
        std::vector<char16_t> in_place = input;
        if (big) {
          implementation.to_well_formed_utf16be(input.data(), length,
                                                output.data());
          implementation.to_well_formed_utf16be(in_place.data(), length,
                                                in_place.data());
        } else {
          implementation.to_well_formed_utf16le(input.data(), length,
                                                output.data());
          implementation.to_well_formed_utf16le(in_place.data(), length,
                                                in_place.data());
        }
        ASSERT_TRUE(output == expected);
        ASSERT_TRUE(in_place == expected);
      }
    }
  }
}

TEST(to_well_formed_utf16_cluster_after_clean_text) {
  std::mt19937 gen(1234);
  for (size_t start = 130; start < 260; start++) {
    for (size_t cluster : {3, 9, 17, 40, 64, 100}) {
      for (uint32_t kind = 0; kind < 4; kind++) {
        std::vector<char16_t> v(start + cluster + 300, u'a');
        v[1] = 0xDC00;
        for (size_t i = start; i < start + cluster; i++) {
          const uint32_t surrogate = kind == 0   ? 0xDC00
                                     : kind == 1 ? 0xD800
                                                 : 0xD800 + (gen() % 2) * 0x400;
          if (kind < 3 || gen() % 3 == 0) {
            v[i] = char16_t(surrogate + gen() % 0x400);
          }
        }
        const std::vector<char16_t> expected = reference_to_well_formed(v);
        for (bool big : {false, true}) {
          const std::vector<char16_t> input = to_endian(v, big);
          std::vector<char16_t> copied(v.size());
          std::vector<char16_t> in_place = input;
          if (big) {
            implementation.to_well_formed_utf16be(input.data(), input.size(),
                                                  copied.data());
            implementation.to_well_formed_utf16be(
                in_place.data(), in_place.size(), in_place.data());
          } else {
            implementation.to_well_formed_utf16le(input.data(), input.size(),
                                                  copied.data());
            implementation.to_well_formed_utf16le(
                in_place.data(), in_place.size(), in_place.data());
          }
          ASSERT_TRUE(copied == to_endian(expected, big));
          ASSERT_TRUE(in_place == to_endian(expected, big));
        }
      }
    }
  }
}

TEST_MAIN
