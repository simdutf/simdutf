#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace simdutf {
namespace tests {
namespace helpers {

inline size_t first_lone_surrogate(const std::vector<char16_t> &input) {
  for (size_t i = 0; i < input.size(); i++) {
    const uint16_t word = input[i];
    if ((word & 0xfc00) == 0xd800) {
      if (i + 1 == input.size() || (input[i + 1] & 0xfc00) != 0xdc00) {
        return i;
      }
      i++;
    } else if ((word & 0xfc00) == 0xdc00) {
      return i;
    }
  }
  return input.size();
}

template <typename F> void for_each_utf16_surrogate_case(F f) {
  const char16_t units[] = {u'a',   0xd7ff, 0xd800, 0xdbff,
                            0xdc00, 0xdfff, 0xe000, 0xfffd};
  for (size_t length :
       {0,  1,  2,   15,  16,  17,  63,  64,  65,  66,  67,  79,
        80, 81, 127, 128, 129, 130, 131, 191, 192, 193, 256, 257}) {
    for (char16_t first : units) {
      for (char16_t last : units) {
        std::vector<char16_t> input(length, u'a');
        if (length > 0) {
          input[0] = first;
          input[length - 1] = last;
        }
        f(input);
      }
    }
  }
  for (size_t length : {66, 70, 130, 200, 300, 400, 700}) {
    for (size_t block = 0; block <= 10; block++) {
      const size_t position = block == 0 ? 0 : 64 * block - 1;
      if (position + 1 >= length) {
        continue;
      }
      for (size_t pair : {size_t(0), size_t(10), size_t(70)}) {
        for (char16_t background : {char16_t(u'a'), char16_t(0x4e00)}) {
          for (char16_t next : {char16_t(u'b'), char16_t(0xdc00)}) {
            std::vector<char16_t> input(length, background);
            if (pair != 0 && pair + 1 < position) {
              input[pair] = 0xd83d;
              input[pair + 1] = 0xde00;
            }
            input[position] = 0xdbff;
            input[position + 1] = next;
            f(input);
          }
        }
      }
    }
  }
  for (size_t count = 1; count <= 3; count++) {
    size_t combinations = 1;
    for (size_t i = 0; i < count; i++) {
      combinations *= 8;
    }
    for (size_t c = 0; c < combinations; c++) {
      for (bool pairs : {false, true}) {
        for (size_t offset = 0; offset <= 140; offset++) {
          std::vector<char16_t> input;
          while (input.size() < offset) {
            input.push_back(pairs && input.size() % 2 == 0 ? 0xd83d : 0xde00);
            if (!pairs) {
              input.back() = u'x';
            }
          }
          if (pairs && offset % 2 == 1) {
            input.back() = u'x';
          }
          size_t code = c;
          for (size_t i = 0; i < count; i++) {
            input.push_back(units[code % 8]);
            code /= 8;
          }
          const size_t tail = (offset * 7 + c * 13) % 140;
          for (size_t i = 0; i < tail; i++) {
            input.push_back(pairs ? (i % 2 == 0 ? 0xd83d : 0xde00) : u'y');
          }
          if (pairs && tail % 2 == 1) {
            input.push_back(0xde00);
          }
          f(input);
        }
      }
    }
  }
}

} // namespace helpers
} // namespace tests
} // namespace simdutf
