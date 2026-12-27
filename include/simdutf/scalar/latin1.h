#ifndef SIMDUTF_LATIN1_H
#define SIMDUTF_LATIN1_H

#include <cstring>

namespace simdutf {
namespace scalar {
namespace {
namespace latin1 {

simdutf_really_inline size_t utf8_length_from_latin1(const char *buf,
                                                     size_t len) {
  auto load64 = [](const char *p) {
    uint64_t v;
    std::memcpy(&v, p, sizeof(v));
    return v;
  };
  auto high_bytes = [](uint64_t w) {
    return size_t((((w & 0x8080808080808080) >> 7) * 0x0101010101010101) >> 56);
  };
  auto drop_first = [](uint64_t w, size_t bytes) {
#if SIMDUTF_IS_BIG_ENDIAN
    return w << (8 * bytes);
#else
    return w >> (8 * bytes);
#endif
  };
  size_t answer = len;
  if (len > 16) {
    size_t i = 0;
    for (; i + 8 < len; i += 8) {
      answer += high_bytes(load64(buf + i));
    }
    answer += high_bytes(drop_first(load64(buf + len - 8), i + 8 - len));
  } else if (len > 8) {
    answer += high_bytes(load64(buf)) +
              high_bytes(drop_first(load64(buf + len - 8), 16 - len));
  } else {
    const uint8_t *c = reinterpret_cast<const uint8_t *>(buf);
    for (size_t i = 0; i < len; i++) {
      answer += c[i] >> 7;
    }
  }
  return answer;
}

} // namespace latin1
} // unnamed namespace
} // namespace scalar
} // namespace simdutf

#endif
