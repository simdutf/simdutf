#include "simdutf.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#if defined(__unix__) || defined(__APPLE__)
  #include <sys/mman.h>
  #include <unistd.h>
  #define SIMDUTF_SHORT_TESTS_GUARD_PAGES 1
#endif

#include <tests/helpers/test.h>

namespace {

constexpr size_t max_length = 130;
constexpr size_t trials_per_length = 4;

template <typename T> class guarded {
public:
  explicit guarded(size_t count) {
#if SIMDUTF_SHORT_TESTS_GUARD_PAGES
    page_ = size_t(sysconf(_SC_PAGESIZE));
    const size_t bytes = count * sizeof(T);
    mapped_ = ((bytes + page_ - 1) / page_ + 1) * page_;
    void *p = mmap(nullptr, mapped_, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) {
      std::abort();
    }
    base_ = static_cast<char *>(p);
    char *guard = base_ + mapped_ - page_;
    if (mprotect(guard, page_, PROT_NONE) != 0) {
      std::abort();
    }
    data_ = reinterpret_cast<T *>(guard - bytes);
#else
    storage_.resize(count + 1);
    data_ = storage_.data();
#endif
  }
  ~guarded() {
#if SIMDUTF_SHORT_TESTS_GUARD_PAGES
    munmap(base_, mapped_);
#endif
  }
  guarded(const guarded &) = delete;
  guarded &operator=(const guarded &) = delete;
  T *data() { return data_; }

private:
  T *data_{nullptr};
#if SIMDUTF_SHORT_TESTS_GUARD_PAGES
  char *base_{nullptr};
  size_t page_{0};
  size_t mapped_{0};
#else
  std::vector<T> storage_;
#endif
};

template <typename T>
void put(guarded<T> &buffer, const std::vector<T> &content) {
  if (!content.empty()) {
    std::memcpy(buffer.data(), content.data(), content.size() * sizeof(T));
  }
}

template <typename T>
bool same(const T *output, const std::vector<T> &expected) {
  return expected.empty() ||
         std::memcmp(output, expected.data(), expected.size() * sizeof(T)) == 0;
}

void fail(const char *what, const char *mode, size_t length) {
  printf("\nfailed: %s, mode %s, length %zu\n", what, mode, length);
  std::exit(1);
}

#define CHECK(cond, what)                                                      \
  if (!(cond)) {                                                               \
    fail(what, mode, length);                                                  \
  }

enum class content { ascii, latin1, two_byte, bmp, supplementary, mixed };

const char *name(content c) {
  switch (c) {
  case content::ascii:
    return "ascii";
  case content::latin1:
    return "latin1";
  case content::two_byte:
    return "two_byte";
  case content::bmp:
    return "bmp";
  case content::supplementary:
    return "supplementary";
  default:
    return "mixed";
  }
}

char32_t uniform(std::mt19937 &gen, uint32_t lo, uint32_t hi) {
  return char32_t(std::uniform_int_distribution<uint32_t>(lo, hi)(gen));
}

char32_t random_code_point(content c, std::mt19937 &gen) {
  switch (c) {
  case content::ascii:
    return uniform(gen, 0, 0x7f);
  case content::latin1:
    return uniform(gen, 0, 0xff);
  case content::two_byte:
    return uniform(gen, 0, 0x7ff);
  case content::bmp: {
    const char32_t v = uniform(gen, 0, 0xffff - 0x800);
    return v >= 0xd800 ? v + 0x800 : v;
  }
  case content::supplementary:
    return uniform(gen, 0x10000, 0x10ffff);
  default: {
    const uint32_t kind = uniform(gen, 0, 9);
    if (kind < 5) {
      return uniform(gen, 0, 0x7f);
    }
    if (kind < 7) {
      return uniform(gen, 0x80, 0x7ff);
    }
    if (kind < 9) {
      return random_code_point(content::bmp, gen);
    }
    return uniform(gen, 0x10000, 0x10ffff);
  }
  }
}

std::vector<char> to_utf8(const std::vector<char32_t> &cps) {
  std::vector<char> out;
  for (char32_t c : cps) {
    if (c < 0x80) {
      out.push_back(char(c));
    } else if (c < 0x800) {
      out.push_back(char(0xc0 | (c >> 6)));
      out.push_back(char(0x80 | (c & 0x3f)));
    } else if (c < 0x10000) {
      out.push_back(char(0xe0 | (c >> 12)));
      out.push_back(char(0x80 | ((c >> 6) & 0x3f)));
      out.push_back(char(0x80 | (c & 0x3f)));
    } else {
      out.push_back(char(0xf0 | (c >> 18)));
      out.push_back(char(0x80 | ((c >> 12) & 0x3f)));
      out.push_back(char(0x80 | ((c >> 6) & 0x3f)));
      out.push_back(char(0x80 | (c & 0x3f)));
    }
  }
  return out;
}

char16_t to_endian(char16_t u, bool big) {
  const bool native_big = !simdutf::match_system(simdutf::endianness::LITTLE);
  return big == native_big ? u : char16_t((u >> 8) | (u << 8));
}

std::vector<char16_t> to_utf16(const std::vector<char32_t> &cps, bool big) {
  std::vector<char16_t> out;
  for (char32_t c : cps) {
    if (c < 0x10000) {
      out.push_back(to_endian(char16_t(c), big));
    } else {
      c -= 0x10000;
      out.push_back(to_endian(char16_t(0xd800 + (c >> 10)), big));
      out.push_back(to_endian(char16_t(0xdc00 + (c & 0x3ff)), big));
    }
  }
  return out;
}

std::vector<char> to_latin1(const std::vector<char32_t> &cps) {
  std::vector<char> out;
  for (char32_t c : cps) {
    out.push_back(char(c));
  }
  return out;
}

bool decode_utf8(const std::vector<char> &in, std::vector<char32_t> &cps) {
  cps.clear();
  size_t i = 0;
  while (i < in.size()) {
    const unsigned char c = static_cast<unsigned char>(in[i]);
    size_t len;
    char32_t cp;
    if (c < 0x80) {
      len = 1;
      cp = c;
    } else if ((c & 0xe0) == 0xc0) {
      len = 2;
      cp = c & 0x1f;
    } else if ((c & 0xf0) == 0xe0) {
      len = 3;
      cp = c & 0x0f;
    } else if ((c & 0xf8) == 0xf0) {
      len = 4;
      cp = c & 0x07;
    } else {
      return false;
    }
    if (i + len > in.size()) {
      return false;
    }
    for (size_t k = 1; k < len; k++) {
      const unsigned char d = static_cast<unsigned char>(in[i + k]);
      if ((d & 0xc0) != 0x80) {
        return false;
      }
      cp = (cp << 6) | (d & 0x3f);
    }
    if ((len == 2 && cp < 0x80) || (len == 3 && cp < 0x800) ||
        (len == 4 && (cp < 0x10000 || cp > 0x10ffff)) ||
        (cp >= 0xd800 && cp <= 0xdfff)) {
      return false;
    }
    cps.push_back(cp);
    i += len;
  }
  return true;
}

bool decode_utf16(const std::vector<char16_t> &in, bool big,
                  std::vector<char32_t> &cps) {
  cps.clear();
  for (size_t i = 0; i < in.size(); i++) {
    const char16_t u = to_endian(in[i], big);
    if (u < 0xd800 || u > 0xdfff) {
      cps.push_back(u);
      continue;
    }
    if (u > 0xdbff || i + 1 == in.size()) {
      return false;
    }
    const char16_t v = to_endian(in[i + 1], big);
    if (v < 0xdc00 || v > 0xdfff) {
      return false;
    }
    cps.push_back(0x10000 + ((char32_t(u - 0xd800) << 10) | (v - 0xdc00)));
    i++;
  }
  return true;
}

bool valid_utf32(const std::vector<char32_t> &in) {
  for (char32_t c : in) {
    if (c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff)) {
      return false;
    }
  }
  return true;
}

bool all_latin1(const std::vector<char32_t> &cps) {
  for (char32_t c : cps) {
    if (c > 0xff) {
      return false;
    }
  }
  return true;
}

size_t utf8_units(char32_t c) {
  return c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
}

size_t utf16_units(char32_t c) { return c < 0x10000 ? 1 : 2; }

std::vector<char32_t> fitting(content c, size_t length, std::mt19937 &gen,
                              size_t (*units)(char32_t)) {
  std::vector<char32_t> cps;
  size_t used = 0;
  while (used < length) {
    char32_t cp = random_code_point(c, gen);
    if (used + units(cp) > length) {
      cp = 'a';
    }
    cps.push_back(cp);
    used += units(cp);
  }
  return cps;
}

std::vector<char32_t> random_code_points(content c, size_t count,
                                         std::mt19937 &gen) {
  std::vector<char32_t> cps;
  for (size_t i = 0; i < count; i++) {
    cps.push_back(random_code_point(c, gen));
  }
  return cps;
}

template <typename T>
void corrupt(std::vector<T> &v, std::mt19937 &gen, const T *choices,
             size_t count) {
  if (v.empty()) {
    return;
  }
  const size_t where =
      std::uniform_int_distribution<size_t>(0, v.size() - 1)(gen);
  v[where] = choices[std::uniform_int_distribution<size_t>(0, count - 1)(gen)];
}

const content all_contents[] = {content::ascii,         content::latin1,
                                content::two_byte,      content::bmp,
                                content::supplementary, content::mixed};

template <typename T> void scramble(T *data, size_t size) {
  for (size_t i = 0; i < size; i++) {
    data[i] = static_cast<T>(~data[i]);
  }
}

void check_utf8(const simdutf::implementation &impl,
                const std::vector<char> &input, const char *mode) {
  const size_t length = input.size();
  guarded<char> in(length);
  put(in, input);
  std::vector<char32_t> cps;
  const bool valid = decode_utf8(input, cps);

  CHECK(impl.validate_utf8(in.data(), length) == valid, "validate_utf8");
  const auto r = impl.validate_utf8_with_errors(in.data(), length);
  CHECK((r.error == simdutf::error_code::SUCCESS) == valid,
        "validate_utf8_with_errors");

  size_t first_non_ascii = 0;
  while (first_non_ascii < length &&
         static_cast<unsigned char>(input[first_non_ascii]) < 0x80) {
    first_non_ascii++;
  }
  const bool ascii = first_non_ascii == length;
  CHECK(impl.validate_ascii(in.data(), length) == ascii, "validate_ascii");
  const auto ra = impl.validate_ascii_with_errors(in.data(), length);
  CHECK((ra.error == simdutf::error_code::SUCCESS) == ascii,
        "validate_ascii_with_errors");
  CHECK(ra.count == first_non_ascii, "validate_ascii_with_errors position");

  const size_t utf16_length = impl.utf16_length_from_utf8(in.data(), length);
  const size_t utf32_length = impl.utf32_length_from_utf8(in.data(), length);
  if (valid) {
    CHECK(impl.count_utf8(in.data(), length) == cps.size(), "count_utf8");
    CHECK(utf32_length == cps.size(), "utf32_length_from_utf8");
    CHECK(utf16_length == to_utf16(cps, false).size(),
          "utf16_length_from_utf8");
  }

  for (bool big : {false, true}) {
    guarded<char16_t> out(utf16_length);
    const size_t n =
        big ? impl.convert_utf8_to_utf16be(in.data(), length, out.data())
            : impl.convert_utf8_to_utf16le(in.data(), length, out.data());
    CHECK(n == (valid ? utf16_length : 0), "convert_utf8_to_utf16 length");
    if (valid) {
      CHECK(same(out.data(), to_utf16(cps, big)), "convert_utf8_to_utf16");
      scramble(out.data(), utf16_length);
      const size_t m = big ? impl.convert_valid_utf8_to_utf16be(
                                 in.data(), length, out.data())
                           : impl.convert_valid_utf8_to_utf16le(
                                 in.data(), length, out.data());
      CHECK(m == utf16_length && same(out.data(), to_utf16(cps, big)),
            "convert_valid_utf8_to_utf16");
    }
    if (valid) {
      scramble(out.data(), utf16_length);
    }
    const auto e = big ? impl.convert_utf8_to_utf16be_with_errors(
                             in.data(), length, out.data())
                       : impl.convert_utf8_to_utf16le_with_errors(
                             in.data(), length, out.data());
    CHECK((e.error == simdutf::error_code::SUCCESS) == valid,
          "convert_utf8_to_utf16_with_errors");
    if (valid) {
      CHECK(e.count == utf16_length && same(out.data(), to_utf16(cps, big)),
            "convert_utf8_to_utf16_with_errors output");
    }
  }
  {
    guarded<char32_t> out(utf32_length);
    const size_t n = impl.convert_utf8_to_utf32(in.data(), length, out.data());
    CHECK(n == (valid ? cps.size() : 0), "convert_utf8_to_utf32 length");
    if (valid) {
      CHECK(same(out.data(), cps), "convert_utf8_to_utf32");
      scramble(out.data(), cps.size());
      const size_t m =
          impl.convert_valid_utf8_to_utf32(in.data(), length, out.data());
      CHECK(m == cps.size() && same(out.data(), cps),
            "convert_valid_utf8_to_utf32");
    }
    if (valid) {
      scramble(out.data(), cps.size());
    }
    const auto e =
        impl.convert_utf8_to_utf32_with_errors(in.data(), length, out.data());
    CHECK((e.error == simdutf::error_code::SUCCESS) == valid,
          "convert_utf8_to_utf32_with_errors");
    if (valid) {
      CHECK(e.count == cps.size() && same(out.data(), cps),
            "convert_utf8_to_utf32_with_errors output");
    }
  }
  {
    const bool fits = valid && all_latin1(cps);
    guarded<char> out(utf32_length);
    const size_t n = impl.convert_utf8_to_latin1(in.data(), length, out.data());
    CHECK(n == (fits ? cps.size() : 0), "convert_utf8_to_latin1 length");
    if (fits) {
      CHECK(same(out.data(), to_latin1(cps)), "convert_utf8_to_latin1");
      scramble(out.data(), cps.size());
      const size_t m =
          impl.convert_valid_utf8_to_latin1(in.data(), length, out.data());
      CHECK(m == cps.size() && same(out.data(), to_latin1(cps)),
            "convert_valid_utf8_to_latin1");
    }
    if (fits) {
      scramble(out.data(), cps.size());
    }
    const auto e =
        impl.convert_utf8_to_latin1_with_errors(in.data(), length, out.data());
    CHECK((e.error == simdutf::error_code::SUCCESS) == fits,
          "convert_utf8_to_latin1_with_errors");
    if (fits) {
      CHECK(e.count == cps.size() && same(out.data(), to_latin1(cps)),
            "convert_utf8_to_latin1_with_errors output");
    }
  }
}

void check_latin1(const simdutf::implementation &impl,
                  const std::vector<char> &input, const char *mode) {
  const size_t length = input.size();
  guarded<char> in(length);
  put(in, input);
  std::vector<char32_t> cps;
  for (char c : input) {
    cps.push_back(static_cast<unsigned char>(c));
  }
  const std::vector<char> utf8 = to_utf8(cps);
  CHECK(impl.utf8_length_from_latin1(in.data(), length) == utf8.size(),
        "utf8_length_from_latin1");
  {
    guarded<char> out(utf8.size());
    CHECK(impl.convert_latin1_to_utf8(in.data(), length, out.data()) ==
                  utf8.size() &&
              same(out.data(), utf8),
          "convert_latin1_to_utf8");
  }
  for (bool big : {false, true}) {
    guarded<char16_t> out(length);
    const size_t n =
        big ? impl.convert_latin1_to_utf16be(in.data(), length, out.data())
            : impl.convert_latin1_to_utf16le(in.data(), length, out.data());
    CHECK(n == length && same(out.data(), to_utf16(cps, big)),
          "convert_latin1_to_utf16");
  }
  {
    guarded<char32_t> out(length);
    CHECK(impl.convert_latin1_to_utf32(in.data(), length, out.data()) ==
                  length &&
              same(out.data(), cps),
          "convert_latin1_to_utf32");
  }
}

void check_utf16(const simdutf::implementation &impl,
                 const std::vector<char16_t> &input, bool big,
                 const char *mode) {
  const size_t length = input.size();
  guarded<char16_t> in(length);
  put(in, input);
  std::vector<char32_t> cps;
  const bool valid = decode_utf16(input, big, cps);
  const char16_t *p = in.data();

  CHECK((big ? impl.validate_utf16be(p, length)
             : impl.validate_utf16le(p, length)) == valid,
        "validate_utf16");
  const auto r = big ? impl.validate_utf16be_with_errors(p, length)
                     : impl.validate_utf16le_with_errors(p, length);
  CHECK((r.error == simdutf::error_code::SUCCESS) == valid,
        "validate_utf16_with_errors");
  if (!valid) {
    return;
  }
  CHECK((big ? impl.count_utf16be(p, length) : impl.count_utf16le(p, length)) ==
            cps.size(),
        "count_utf16");
  const std::vector<char> utf8 = to_utf8(cps);
  CHECK((big ? impl.utf8_length_from_utf16be(p, length)
             : impl.utf8_length_from_utf16le(p, length)) == utf8.size(),
        "utf8_length_from_utf16");
  CHECK((big ? impl.utf32_length_from_utf16be(p, length)
             : impl.utf32_length_from_utf16le(p, length)) == cps.size(),
        "utf32_length_from_utf16");
  {
    guarded<char> out(utf8.size());
    const size_t n = big ? impl.convert_utf16be_to_utf8(p, length, out.data())
                         : impl.convert_utf16le_to_utf8(p, length, out.data());
    CHECK(n == utf8.size() && same(out.data(), utf8), "convert_utf16_to_utf8");
  }
  {
    guarded<char32_t> out(cps.size());
    const size_t n = big ? impl.convert_utf16be_to_utf32(p, length, out.data())
                         : impl.convert_utf16le_to_utf32(p, length, out.data());
    CHECK(n == cps.size() && same(out.data(), cps), "convert_utf16_to_utf32");
  }
  {
    const bool fits = all_latin1(cps);
    guarded<char> out(length);
    const size_t n =
        big ? impl.convert_utf16be_to_latin1(p, length, out.data())
            : impl.convert_utf16le_to_latin1(p, length, out.data());
    CHECK(n == (fits ? cps.size() : 0), "convert_utf16_to_latin1 length");
    if (fits) {
      CHECK(same(out.data(), to_latin1(cps)), "convert_utf16_to_latin1");
    }
  }
}

void check_utf32(const simdutf::implementation &impl,
                 const std::vector<char32_t> &input, const char *mode) {
  const size_t length = input.size();
  guarded<char32_t> in(length);
  put(in, input);
  const bool valid = valid_utf32(input);
  const char32_t *p = in.data();

  CHECK(impl.validate_utf32(p, length) == valid, "validate_utf32");
  const auto r = impl.validate_utf32_with_errors(p, length);
  CHECK((r.error == simdutf::error_code::SUCCESS) == valid,
        "validate_utf32_with_errors");
  if (!valid) {
    return;
  }
  const std::vector<char> utf8 = to_utf8(input);
  CHECK(impl.utf8_length_from_utf32(p, length) == utf8.size(),
        "utf8_length_from_utf32");
  CHECK(impl.utf16_length_from_utf32(p, length) ==
            to_utf16(input, false).size(),
        "utf16_length_from_utf32");
  {
    guarded<char> out(utf8.size());
    CHECK(impl.convert_utf32_to_utf8(p, length, out.data()) == utf8.size() &&
              same(out.data(), utf8),
          "convert_utf32_to_utf8");
  }
  for (bool big : {false, true}) {
    const std::vector<char16_t> utf16 = to_utf16(input, big);
    guarded<char16_t> out(utf16.size());
    const size_t n = big ? impl.convert_utf32_to_utf16be(p, length, out.data())
                         : impl.convert_utf32_to_utf16le(p, length, out.data());
    CHECK(n == utf16.size() && same(out.data(), utf16),
          "convert_utf32_to_utf16");
  }
  {
    const bool fits = all_latin1(input);
    guarded<char> out(length);
    const size_t n = impl.convert_utf32_to_latin1(p, length, out.data());
    CHECK(n == (fits ? length : 0), "convert_utf32_to_latin1 length");
    if (fits) {
      CHECK(same(out.data(), to_latin1(input)), "convert_utf32_to_latin1");
    }
  }
}

} // namespace

TEST(short_utf8_inputs) {
  std::mt19937 gen(1234);
  const char bad[] = {char(0x80), char(0xbf), char(0xc0), char(0xc2),
                      char(0xe0), char(0xed), char(0xf0), char(0xf4),
                      char(0xf5), char(0xff)};
  for (size_t trial = 0; trial < trials_per_length; trial++) {
    for (size_t length = 0; length <= max_length; length++) {
      for (content c : all_contents) {
        std::vector<char> utf8 = to_utf8(fitting(c, length, gen, utf8_units));
        check_utf8(implementation, utf8, name(c));
        corrupt(utf8, gen, bad, sizeof(bad));
        check_utf8(implementation, utf8, name(c));
      }
    }
  }
}

TEST(short_latin1_inputs) {
  std::mt19937 gen(1234);
  for (size_t trial = 0; trial < trials_per_length; trial++) {
    for (size_t length = 0; length <= max_length; length++) {
      for (content c : {content::ascii, content::latin1}) {
        check_latin1(implementation,
                     to_latin1(random_code_points(c, length, gen)), name(c));
      }
    }
  }
}

TEST(short_utf16_inputs) {
  std::mt19937 gen(1234);
  for (size_t trial = 0; trial < trials_per_length; trial++) {
    for (size_t length = 0; length <= max_length; length++) {
      for (content c : all_contents) {
        for (bool big : {false, true}) {
          const char16_t bad[] = {
              to_endian(0xd800, big), to_endian(0xdbff, big),
              to_endian(0xdc00, big), to_endian(0xdfff, big)};
          std::vector<char16_t> utf16 =
              to_utf16(fitting(c, length, gen, utf16_units), big);
          check_utf16(implementation, utf16, big, name(c));
          corrupt(utf16, gen, bad, 4);
          check_utf16(implementation, utf16, big, name(c));
        }
      }
    }
  }
}

TEST(short_utf32_inputs) {
  std::mt19937 gen(1234);
  const char32_t bad[] = {0xd800, 0xdfff, 0x110000, 0xffffffff};
  for (size_t trial = 0; trial < trials_per_length; trial++) {
    for (size_t length = 0; length <= max_length; length++) {
      for (content c : all_contents) {
        std::vector<char32_t> utf32 = random_code_points(c, length, gen);
        check_utf32(implementation, utf32, name(c));
        corrupt(utf32, gen, bad, 4);
        check_utf32(implementation, utf32, name(c));
      }
    }
  }
}

TEST_MAIN
