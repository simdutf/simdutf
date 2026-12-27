#include "simdutf.h"

#include <array>
#include <initializer_list>
#include <utility>
#include <vector>

#include <tests/helpers/test.h>

#if SIMDUTF_CPLUSPLUS23
  #include <bit>
#endif // SIMDUTF_CPLUSPLUS23

/// a span-like class which returns int as size (not std::size_t)
struct CustomSpan1 {
  int size() const noexcept { return 3; }
  const char *data() const noexcept { return "hej"; }
};

#if SIMDUTF_SPAN
  #include <span>
TEST(autodect_can_use_containers_and_views) {
  std::vector<char> data{1, 2, 3, 4, 5};
  auto r1a = simdutf::autodetect_encoding(data);
  auto r1b = simdutf::autodetect_encoding(std::span{data});
  auto r1c = simdutf::autodetect_encoding(std::span{std::as_const(data)});
  auto r1d = simdutf::autodetect_encoding(std::as_const(data));
  auto r1e = simdutf::autodetect_encoding(std::move(data));

  std::vector<unsigned char> udata{1, 2, 3, 4, 5};
  auto r2a = simdutf::autodetect_encoding(udata);
  auto r2b = simdutf::autodetect_encoding(std::span{udata});
  auto r2c = simdutf::autodetect_encoding(std::span{std::as_const(udata)});
  auto r2d = simdutf::autodetect_encoding(std::as_const(udata));

  std::vector<signed char> sdata{1, 2, 3, 4, 5};
  auto r3a = simdutf::autodetect_encoding(udata);
  auto r3b = simdutf::autodetect_encoding(std::span{udata});
  auto r3c = simdutf::autodetect_encoding(std::span{std::as_const(udata)});
  auto r3d = simdutf::autodetect_encoding(std::as_const(udata));

  std::string stringdata{1, 2, 3, 4, 5};
  auto r4a = simdutf::autodetect_encoding(stringdata);
  auto r4b = simdutf::autodetect_encoding(std::span{stringdata});
  auto r4c = simdutf::autodetect_encoding(std::span{std::as_const(stringdata)});
  auto r4d = simdutf::autodetect_encoding(std::as_const(stringdata));

  std::string_view stringview_data{stringdata};
  auto r5a = simdutf::autodetect_encoding(stringview_data);
  auto r5b = simdutf::autodetect_encoding(std::as_const(stringview_data));

  std::vector<std::uint8_t> u8data{1, 2, 3, 4, 5};
  auto r6a = simdutf::autodetect_encoding(u8data);
  auto r6b = simdutf::autodetect_encoding(std::span{u8data});
  auto r6c = simdutf::autodetect_encoding(std::span{std::as_const(u8data)});
  auto r6d = simdutf::autodetect_encoding(std::as_const(u8data));

  std::vector<std::uint8_t> i8data{1, 2, 3, 4, 5};
  auto r7a = simdutf::autodetect_encoding(i8data);
  auto r7b = simdutf::autodetect_encoding(std::span{i8data});
  auto r7c = simdutf::autodetect_encoding(std::span{std::as_const(i8data)});
  auto r7d = simdutf::autodetect_encoding(std::as_const(i8data));

  std::vector<std::byte> bdata;
  auto r8a = simdutf::autodetect_encoding(bdata);
  auto r8b = simdutf::autodetect_encoding(std::span{bdata});
  auto r8c = simdutf::autodetect_encoding(std::span{std::as_const(bdata)});
  auto r8d = simdutf::autodetect_encoding(std::as_const(bdata));

  CustomSpan1 c;
  auto r9a = simdutf::autodetect_encoding(c);
  auto r9b = simdutf::autodetect_encoding(std::as_const(c));
  auto r9c = simdutf::autodetect_encoding(std::move(c));

  std::u8string u8stringdata{1, 2, 3, 4, 5};
  auto r10a = simdutf::autodetect_encoding(u8stringdata);
  auto r10b = simdutf::autodetect_encoding(std::span{u8stringdata});
  auto r10c =
      simdutf::autodetect_encoding(std::span{std::as_const(u8stringdata)});
  auto r10d = simdutf::autodetect_encoding(std::as_const(u8stringdata));

  std::u8string_view u8stringview_data{u8stringdata};
  auto r11a = simdutf::autodetect_encoding(u8stringview_data);
  auto r11b = simdutf::autodetect_encoding(std::as_const(u8stringview_data));
}

/// this is used to show failure to compile
template <typename T>
concept is_autodetect_invokable =
    requires(T &input) { simdutf::autodetect_encoding(input); };

TEST(autodetect_should_not_be_invokable_on_non_byte_like_spans) {
  static_assert(!is_autodetect_invokable<std::vector<int>>);
  static_assert(!is_autodetect_invokable<const std::vector<int>>);

  static_assert(!is_autodetect_invokable<std::span<int>>);
  static_assert(!is_autodetect_invokable<std::span<const int>>);
}

/// a span-like class which returns an iterator as data (not a pointer)
struct CustomSpan2 {
  std::size_t size() const noexcept { return 3; }
  auto data() const noexcept { return m_data.begin(); }
  std::list<char> m_data;
};

TEST(autodetect_should_not_be_invokable_on_non_pointer_like_spans) {
  // simdutf::autodetect_encoding(CustomSpan2{});
  static_assert(!is_autodetect_invokable<CustomSpan2>);
}

/// this is used to show failure to compile
template <typename T>
concept is_validate_utf16_invokable =
    requires(T &input) { simdutf::validate_utf16(input); };

TEST(validate_utf16_handles_various_sources) {
  std::vector<char16_t> data{1, 2, 3, 4, 5};
  auto r1a = simdutf::validate_utf16(data);
  auto r1b = simdutf::validate_utf16(std::span{data});
  auto r1c = simdutf::validate_utf16(std::span{std::as_const(data)});
  auto r1d = simdutf::validate_utf16(std::as_const(data));
  auto r1e = simdutf::validate_utf16(std::move(data));

  static_assert(is_validate_utf16_invokable<std::vector<char16_t>>);
  static_assert(!is_validate_utf16_invokable<std::vector<char>>);
  static_assert(!is_validate_utf16_invokable<std::vector<std::uint16_t>>);
}

/// this is used to show failure to compile
template <typename T>
concept is_validate_utf32_invokable =
    requires(T &input) { simdutf::validate_utf32(input); };

TEST(validate_utf32_handles_various_sources) {
  std::vector<char32_t> data{1, 2, 3, 4, 5};
  auto r1a = simdutf::validate_utf32(data);
  auto r1b = simdutf::validate_utf32(std::span{data});
  auto r1c = simdutf::validate_utf32(std::span{std::as_const(data)});
  auto r1d = simdutf::validate_utf32(std::as_const(data));
  auto r1e = simdutf::validate_utf32(std::move(data));

  static_assert(is_validate_utf32_invokable<std::vector<char32_t>>);
  static_assert(!is_validate_utf32_invokable<std::vector<char>>);
  static_assert(!is_validate_utf32_invokable<std::vector<std::uint32_t>>);
}

/// this is used to show failure to compile
template <typename T, typename U>
concept is_convert_latin1_to_utf8_safe_invokable =
    requires(T &input, U &output) {
      simdutf::convert_latin1_to_utf8_safe(input, output);
    };

// this is used to prove that no copying takes place in the output parameter
struct non_movable_or_copyable_span {
  non_movable_or_copyable_span &
  operator=(non_movable_or_copyable_span &&) = delete;
  auto data() noexcept { return m_data; }
  auto data() const noexcept { return m_data; }
  auto size() const noexcept { return m_size; }
  char *m_data{};
  std::size_t m_size{};
};
static_assert(!std::movable<non_movable_or_copyable_span>);
static_assert(!std::copyable<non_movable_or_copyable_span>);

TEST(convert_latin1_to_utf8_safe) {
  const std::vector<char> input{1, 2, 3, 4, 5};
  std::vector<char> output(input.size());
  auto r1a = simdutf::convert_latin1_to_utf8_safe(input, output);
  auto r1b = simdutf::convert_latin1_to_utf8_safe(input, std::span{output});
  auto r1c =
      simdutf::convert_latin1_to_utf8_safe(std::move(input), std::span{output});

  // we handle const, mutable and rvalues for the output parameter
  const std::span s1{output};
  auto r1d = simdutf::convert_latin1_to_utf8_safe(input, s1);
  std::span s2{output};
  auto r1e = simdutf::convert_latin1_to_utf8_safe(input, s2);
  auto r1f = simdutf::convert_latin1_to_utf8_safe(input, std::move(s2));

  // make sure no copying or move happens in the output parameter
  const non_movable_or_copyable_span nmcms{.m_data = output.data(),
                                           .m_size = output.size()};
  auto r2a = simdutf::convert_latin1_to_utf8_safe(input, nmcms);
  auto r2b = simdutf::convert_latin1_to_utf8_safe(
      input, non_movable_or_copyable_span{.m_data = output.data(),
                                          .m_size = output.size()});

  // the output can be anything byte like
  std::vector<unsigned char> output3(input.size());
  auto r3a = simdutf::convert_latin1_to_utf8_safe(input, output3);
  //... but not compile if it is anything else
  static_assert(
      !is_convert_latin1_to_utf8_safe_invokable<std::vector<char>,
                                                std::vector<char16_t>>);

  // writing to a const object should not be possible
  static_assert(
      !is_convert_latin1_to_utf8_safe_invokable<std::vector<char>,
                                                const std::vector<char>>);

  // writing to a std::string through .data() is ok since C++17
  static_assert(
      is_convert_latin1_to_utf8_safe_invokable<std::vector<char>, std::string>);
  static_assert(
      is_convert_latin1_to_utf8_safe_invokable<std::string, std::vector<char>>);
  static_assert(is_convert_latin1_to_utf8_safe_invokable<std::string_view,
                                                         std::vector<char>>);
}

TEST(convert_latin1_to_utf8_safe_with_details) {
  const std::vector<char> input{'a', char(0xe9)};
  std::array<char, 2> output{};
  const simdutf::full_result result =
      simdutf::convert_latin1_to_utf8_safe_with_details(input, output);
  ASSERT_EQUAL(result.error, simdutf::OUTPUT_BUFFER_TOO_SMALL);
  ASSERT_EQUAL(result.input_count, 1);
  ASSERT_EQUAL(result.output_count, 1);
}

TEST(validate_utf32_with_errors) {
  std::array<char32_t, 3> data{1, 2, 3};
  auto r1a = simdutf::validate_utf32_with_errors(data);
  auto r1b = simdutf::validate_utf32_with_errors(std::as_const(data));
}

TEST(convert_latin1_to_utf16le) {
  std::string input{"hej!"};
  std::array<char16_t, 4> output{};
  auto r1a = simdutf::convert_latin1_to_utf16le(input, output);
  auto r1b = simdutf::convert_latin1_to_utf16le(std::as_const(input), output);
}

TEST(convert_utf8_to_latin1) {
  std::string input{"hej!"};

  std::array<signed char, 4> output{};
  auto r1a = simdutf::convert_utf8_to_latin1(input, output);
  auto r1b = simdutf::convert_utf8_to_latin1(std::as_const(input), output);

  std::array<unsigned char, 4> output2{};
  auto r2a = simdutf::convert_utf8_to_latin1(input, output2);
  auto r2b = simdutf::convert_utf8_to_latin1(std::as_const(input), output2);
}

TEST(convert_utf8_to_utf16) {
  std::string input{"hej!"};

  std::array<char16_t, 4> output{};
  auto r1a = simdutf::convert_utf8_to_utf16(input, output);
  auto r1b = simdutf::convert_utf8_to_utf16(std::as_const(input), output);
}

TEST(convert_utf16_to_utf8) {
  std::array<char16_t, 4> input{};
  std::string output;
  auto r1a = simdutf::convert_utf16_to_utf8(input, output);
  auto r1b = simdutf::convert_utf16_to_utf8(std::as_const(input), output);
}

TEST(convert_utf16_to_utf8_safe_with_details) {
  const std::array<char16_t, 2> input{u'A', char16_t(0x00e9)};
  std::array<char, 2> output{};
  const simdutf::full_result result =
      simdutf::convert_utf16_to_utf8_safe_with_details(input, output);
  ASSERT_EQUAL(result.error, simdutf::OUTPUT_BUFFER_TOO_SMALL);
  ASSERT_EQUAL(result.input_count, 1);
  ASSERT_EQUAL(result.output_count, 1);
}

TEST(convert_utf16_to_utf8_with_replacement_safe) {
  const std::array<char16_t, 3> input{u'A', char16_t(0xd800), u'B'};
  std::array<char, 4> output{};
  const simdutf::full_result result =
      simdutf::convert_utf16_to_utf8_with_replacement_safe(input, output);
  ASSERT_EQUAL(result.error, simdutf::OUTPUT_BUFFER_TOO_SMALL);
  ASSERT_EQUAL(result.input_count, 2);
  ASSERT_EQUAL(result.output_count, 4);
}

TEST(convert_utf16_to_latin1) {
  std::array<char16_t, 4> input{};
  std::string output;
  auto r1a = simdutf::convert_utf16_to_latin1(input, output);
  auto r1b = simdutf::convert_utf16_to_latin1(std::as_const(input), output);
}

TEST(convert_utf16le_to_latin1) {
  std::array<char16_t, 4> input{};
  std::string output;
  auto r1a = simdutf::convert_utf16le_to_latin1(input, output);
  auto r1b = simdutf::convert_utf16le_to_latin1(std::as_const(input), output);
}

TEST(convert_utf16be_to_latin1) {
  std::array<char16_t, 4> input{};
  std::string output;
  auto r1a = simdutf::convert_utf16be_to_latin1(input, output);
  auto r1b = simdutf::convert_utf16be_to_latin1(std::as_const(input), output);
}

TEST(convert_utf16le_to_utf8) {
  std::array<char16_t, 4> input{};
  std::string output;
  auto r1a = simdutf::convert_utf16le_to_utf8(input, output);
  auto r1b = simdutf::convert_utf16le_to_utf8(std::as_const(input), output);
}

TEST(convert_utf16be_to_utf8) {
  std::array<char16_t, 4> input{};
  std::string output;
  auto r1a = simdutf::convert_utf16be_to_utf8(input, output);
  auto r1b = simdutf::convert_utf16be_to_utf8(std::as_const(input), output);
}

TEST(convert_utf16_to_latin1_with_errors) {
  std::array<char16_t, 4> input{};
  std::string output;
  auto r1a = simdutf::convert_utf16_to_latin1_with_errors(input, output);
  auto r1b = simdutf::convert_utf16_to_latin1_with_errors(std::as_const(input),
                                                          output);
}

TEST(convert_utf16le_to_latin1_with_errors) {
  std::array<char16_t, 4> input{};
  std::string output;
  auto r1a = simdutf::convert_utf16le_to_latin1_with_errors(input, output);
  auto r1b = simdutf::convert_utf16le_to_latin1_with_errors(
      std::as_const(input), output);
}

TEST(convert_utf16be_to_latin1_with_errors) {
  std::array<char16_t, 4> input{};
  std::string output;
  auto r1a = simdutf::convert_utf16be_to_latin1_with_errors(input, output);
  auto r1b = simdutf::convert_utf16be_to_latin1_with_errors(
      std::as_const(input), output);
}

TEST(convert_utf16_to_utf8_with_errors) {
  std::array<char16_t, 4> input{};
  std::string output;
  auto r1a = simdutf::convert_utf16_to_utf8_with_errors(input, output);
  auto r1b =
      simdutf::convert_utf16_to_utf8_with_errors(std::as_const(input), output);
}

TEST(convert_utf16le_to_utf8_with_errors) {
  std::array<char16_t, 4> input{};
  std::string output;
  auto r1a = simdutf::convert_utf16le_to_utf8_with_errors(input, output);
  auto r1b = simdutf::convert_utf16le_to_utf8_with_errors(std::as_const(input),
                                                          output);
}

TEST(convert_utf16be_to_utf8_with_errors) {
  std::array<char16_t, 4> input{};
  std::string output;
  auto r1a = simdutf::convert_utf16be_to_utf8_with_errors(input, output);
  auto r1b = simdutf::convert_utf16be_to_utf8_with_errors(std::as_const(input),
                                                          output);
}

TEST(convert_valid_utf16_to_utf8) {
  std::array<char16_t, 4> input{};
  std::string output;
  auto r1a = simdutf::convert_valid_utf16_to_utf8(input, output);
  auto r1b = simdutf::convert_valid_utf16_to_utf8(std::as_const(input), output);
}

TEST(convert_valid_utf16_to_latin1) {
  std::array<char16_t, 4> input{};
  std::string output;
  auto r1a = simdutf::convert_valid_utf16_to_latin1(input, output);
  auto r1b =
      simdutf::convert_valid_utf16_to_latin1(std::as_const(input), output);
}

TEST(convert_valid_utf16le_to_latin1) {
  std::array<char16_t, 4> input{};
  std::string output;
  auto r1a = simdutf::convert_valid_utf16le_to_latin1(input, output);
  auto r1b =
      simdutf::convert_valid_utf16le_to_latin1(std::as_const(input), output);
}

TEST(convert_valid_utf16be_to_latin1) {
  std::array<char16_t, 4> input{};
  std::string output;
  auto r1a = simdutf::convert_valid_utf16be_to_latin1(input, output);
  auto r1b =
      simdutf::convert_valid_utf16be_to_latin1(std::as_const(input), output);
}

TEST(convert_valid_utf16le_to_utf8) {
  std::array<char16_t, 4> input{};
  std::string output;
  auto r1a = simdutf::convert_valid_utf16le_to_utf8(input, output);
  auto r1b =
      simdutf::convert_valid_utf16le_to_utf8(std::as_const(input), output);
}

TEST(convert_valid_utf16be_to_utf8) {
  std::array<char16_t, 4> input{};
  std::string output;
  auto r1a = simdutf::convert_valid_utf16be_to_utf8(input, output);
  auto r1b =
      simdutf::convert_valid_utf16be_to_utf8(std::as_const(input), output);
}

TEST(convert_utf32_to_latin1) {
  std::array<char32_t, 4> input{};
  std::string output;
  auto r1a = simdutf::convert_utf32_to_latin1(input, output);
  auto r1b = simdutf::convert_utf32_to_latin1(std::as_const(input), output);
}

TEST(convert_utf32_to_latin1_with_errors) {
  std::array<char32_t, 4> input{};
  std::string output;
  auto r1a = simdutf::convert_utf32_to_latin1_with_errors(input, output);
  auto r1b = simdutf::convert_utf32_to_latin1_with_errors(std::as_const(input),
                                                          output);
}

TEST(convert_valid_utf32_to_latin1) {
  std::array<char32_t, 4> input{};
  std::string output;
  auto r1a = simdutf::convert_valid_utf32_to_latin1(input, output);
  auto r1b =
      simdutf::convert_valid_utf32_to_latin1(std::as_const(input), output);
}
#endif
#if SIMDUTF_SPAN
TEST(convert_valid_utf8_to_latin1_unsigned_output) {
  const std::vector<char> input{'a', char(0xc3), char(0xa9)};
  std::vector<unsigned char> output(2);
  ASSERT_EQUAL(simdutf::convert_valid_utf8_to_latin1(input, output), 2);
  ASSERT_EQUAL(output[0], 0x61);
  ASSERT_EQUAL(output[1], 0xe9);
}
#endif

#if SIMDUTF_CPLUSPLUS23
namespace {
template <typename byte_type> consteval bool byte_like_outputs() {
  using simdutf::error_code;
  constexpr std::array<char32_t, 3> utf32{U'a', U'\u00e9', U'b'};
  constexpr std::array<char16_t, 3> utf16{u'a', 0xd800, u'b'};
  constexpr std::array<char16_t, 3> utf16be{0x6100, 0x00d8, 0x6200};
  constexpr std::array<char16_t, 3> utf16le{u'a', 0xd800, u'b'};
  const auto is = [](const auto &output, std::initializer_list<int> expected) {
    size_t i = 0;
    for (int value : expected) {
      if (static_cast<unsigned char>(output[i++]) != value) {
        return false;
      }
    }
    return true;
  };
  std::array<byte_type, 8> output{};
  if (simdutf::convert_utf32_to_latin1(utf32, output) != 3 ||
      !is(output, {0x61, 0xe9, 0x62})) {
    return false;
  }
  output = {};
  const auto r = simdutf::convert_utf32_to_latin1_with_errors(utf32, output);
  if (r.error != error_code::SUCCESS || r.count != 3 ||
      !is(output, {0x61, 0xe9, 0x62})) {
    return false;
  }
  output = {};
  if (simdutf::convert_utf16_to_utf8_with_replacement(utf16, output) != 5 ||
      !is(output, {0x61, 0xef, 0xbf, 0xbd, 0x62})) {
    return false;
  }
  constexpr std::array<char8_t, 4> utf8{u8'a', 0xc3, 0xa9, u8'b'};
  output = {};
  const auto s = simdutf::convert_utf8_to_latin1_with_errors(utf8, output);
  if (s.error != error_code::SUCCESS || s.count != 3 ||
      !is(output, {0x61, 0xe9, 0x62})) {
    return false;
  }
  output = {};
  if (simdutf::convert_valid_utf8_to_latin1(utf8, output) != 3 ||
      !is(output, {0x61, 0xe9, 0x62})) {
    return false;
  }
  if constexpr (std::endian::native == std::endian::little) {
    output = {};
    if (simdutf::convert_utf16le_to_utf8_with_replacement(utf16le, output) !=
            5 ||
        !is(output, {0x61, 0xef, 0xbf, 0xbd, 0x62})) {
      return false;
    }
    output = {};
    if (simdutf::convert_utf16be_to_utf8_with_replacement(utf16be, output) !=
            5 ||
        !is(output, {0x61, 0xef, 0xbf, 0xbd, 0x62})) {
      return false;
    }
  }
  return true;
}
static_assert(byte_like_outputs<char>());
static_assert(byte_like_outputs<unsigned char>());
static_assert(byte_like_outputs<signed char>());

template <size_t N> consteval bool utf8_with_errors() {
  std::array<char, N> input;
  input.fill('a');
  auto r = simdutf::validate_utf8_with_errors(input);
  if (r.error != simdutf::error_code::SUCCESS || r.count != N) {
    return false;
  }
  for (size_t i = 0; i < N; i++) {
    input[i] = char(0xff);
    r = simdutf::validate_utf8_with_errors(input);
    if (r.error != simdutf::error_code::HEADER_BITS || r.count != i) {
      return false;
    }
    input[i] = 'a';
  }
  return true;
}
static_assert(utf8_with_errors<15>());
static_assert(utf8_with_errors<16>());
static_assert(utf8_with_errors<17>());
static_assert(utf8_with_errors<40>());
} // namespace
#endif // SIMDUTF_CPLUSPLUS23

#if SIMDUTF_CPLUSPLUS23 && defined(__clang__)
namespace {
consteval bool large_char_output() {
  constexpr size_t N = 28000;
  std::array<char16_t, N> utf16{};
  utf16.fill(u'\u20ac');
  std::array<char, 3 * N> output{};
  return simdutf::convert_utf16_to_utf8_with_replacement(utf16, output) ==
             output.size() &&
         output.back() == char(0xac);
}
static_assert(large_char_output());
} // namespace
#endif

TEST_MAIN
