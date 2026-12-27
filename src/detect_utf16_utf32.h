#ifndef SIMDUTF_DETECT_UTF16_UTF32_H
#define SIMDUTF_DETECT_UTF16_UTF32_H

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace simdutf {
namespace {

simdutf_unused inline bool
validate_unaligned_utf16le(const implementation &impl, const char *input,
                           size_t length) {
  if (reinterpret_cast<uintptr_t>(input) % alignof(char16_t) == 0) {
    return impl.validate_utf16le(reinterpret_cast<const char16_t *>(input),
                                 length);
  }
  constexpr size_t block_size = 1024;
  simdutf_indeterminate char16_t block[block_size];
  while (length > 0) {
    size_t n = (std::min)(length, block_size);
    std::memcpy(block, input, n * sizeof(char16_t));
    if (n < length &&
        (scalar::utf16::swap_if_needed<endianness::LITTLE>(block[n - 1]) &
         0xfc00) == 0xd800) {
      n--;
    }
    if (!impl.validate_utf16le(block, n)) {
      return false;
    }
    input += n * sizeof(char16_t);
    length -= n;
  }
  return true;
}

simdutf_unused inline bool validate_unaligned_utf32(const implementation &impl,
                                                    const char *input,
                                                    size_t length) {
  if (reinterpret_cast<uintptr_t>(input) % alignof(char32_t) == 0) {
    return impl.validate_utf32(reinterpret_cast<const char32_t *>(input),
                               length);
  }
  constexpr size_t block_size = 512;
  simdutf_indeterminate char32_t block[block_size];
  while (length > 0) {
    const size_t n = (std::min)(length, block_size);
    std::memcpy(block, input, n * sizeof(char32_t));
    if (!impl.validate_utf32(block, n)) {
      return false;
    }
    input += n * sizeof(char32_t);
    length -= n;
  }
  return true;
}

} // unnamed namespace
} // namespace simdutf

#endif // SIMDUTF_DETECT_UTF16_UTF32_H
