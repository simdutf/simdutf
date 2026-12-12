#include <tuple>
#include <utility>
#include "simdutf/icelake/intrinsics.h"

#include "simdutf/icelake/begin.h"
#if SIMDUTF_FEATURE_BASE64
  #include "generic/base64_lines.h"
#endif // SIMDUTF_FEATURE_BASE64
#if SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_UTF16
  // transcoding from UTF-16 to UTF-8 (self-wrapping generic header; must be
  // included at namespace scope zero, unlike icelake's own .inl.cpp files which
  // are included inside the simdutf::icelake namespace below)
  #include "generic/utf16_to_utf8/utf16_to_utf8_with_replacement.h"
#endif // SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_UTF16
#include "generic/aligned_split.h"

namespace simdutf {
namespace SIMDUTF_IMPLEMENTATION {
namespace {
#ifndef SIMDUTF_ICELAKE_H
  #error "icelake.h must be included"
#endif
using namespace simd;

#include "icelake/icelake_macros.inl.cpp"
#include "icelake/icelake_common.inl.cpp"
#if SIMDUTF_FEATURE_UTF8
  #include "icelake/icelake_utf8_common.inl.cpp"
#endif // SIMDUTF_FEATURE_UTF8

#if SIMDUTF_FEATURE_UTF8 || SIMDUTF_FEATURE_DETECT_ENCODING
  #include "icelake/icelake_utf8_validation.inl.cpp"
#endif // SIMDUTF_FEATURE_UTF8 || SIMDUTF_FEATURE_DETECT_ENCODING

#if SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_UTF32
  #include "icelake/icelake_from_valid_utf8.inl.cpp"
  #include "icelake/icelake_from_utf8.inl.cpp"
#endif // SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_UTF32

#if SIMDUTF_FEATURE_UTF16
  #include "icelake/icelake_utf16fix.cpp"
#endif // SIMDUTF_FEATURE_UTF16
#if SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_LATIN1
  #include "icelake/icelake_convert_utf8_to_latin1.inl.cpp"
  #include "icelake/icelake_convert_valid_utf8_to_latin1.inl.cpp"
#endif // SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_LATIN1

#if SIMDUTF_FEATURE_UTF16
  #include "icelake/icelake_convert_utf16_to_latin1.inl.cpp"
#endif // SIMDUTF_FEATURE_UTF16

#if SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_UTF16
  #include "icelake/icelake_convert_utf16_to_utf8.inl.cpp"
  #include "icelake/icelake_convert_utf8_to_utf16.inl.cpp"
  #include "icelake/icelake_utf8_length_from_utf16.inl.cpp"
#endif // SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_UTF16

#if SIMDUTF_FEATURE_UTF16 && SIMDUTF_FEATURE_UTF32
  #include "icelake/icelake_convert_utf16_to_utf32.inl.cpp"
#endif // SIMDUTF_FEATURE_UTF16 && SIMDUTF_FEATURE_UTF32

#if SIMDUTF_FEATURE_UTF32 && SIMDUTF_FEATURE_LATIN1
  #include "icelake/icelake_convert_utf32_to_latin1.inl.cpp"
#endif // SIMDUTF_FEATURE_UTF32 && SIMDUTF_FEATURE_LATIN1

#if SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_UTF32
  #include "icelake/icelake_convert_utf32_to_utf8.inl.cpp"
#endif // SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_UTF32

#if SIMDUTF_FEATURE_UTF16 && SIMDUTF_FEATURE_UTF32
  #include "icelake/icelake_convert_utf32_to_utf16.inl.cpp"
#endif // SIMDUTF_FEATURE_UTF16 && SIMDUTF_FEATURE_UTF32

#if SIMDUTF_FEATURE_ASCII
  #include "icelake/icelake_ascii_validation.inl.cpp"
#endif // SIMDUTF_FEATURE_ASCII
#if SIMDUTF_FEATURE_UTF32 || SIMDUTF_FEATURE_DETECT_ENCODING
  #include "icelake/icelake_utf32_validation.inl.cpp"
#endif // SIMDUTF_FEATURE_UTF32 || SIMDUTF_FEATURE_DETECT_ENCODING
#if SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_LATIN1
  #include "icelake/icelake_convert_latin1_to_utf8.inl.cpp"
#endif // SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_LATIN1
#if SIMDUTF_FEATURE_UTF16
  #include "icelake/icelake_convert_latin1_to_utf16.inl.cpp"
#endif // SIMDUTF_FEATURE_UTF16
#if SIMDUTF_FEATURE_UTF32 && SIMDUTF_FEATURE_LATIN1
  #include "icelake/icelake_convert_latin1_to_utf32.inl.cpp"
#endif // SIMDUTF_FEATURE_UTF32 && SIMDUTF_FEATURE_LATIN1
#if SIMDUTF_FEATURE_BASE64
  #include "icelake/icelake_base64.inl.cpp"
  #include "icelake/icelake_find.inl.cpp"
#endif // SIMDUTF_FEATURE_BASE64

#include <cstdint>

} // namespace
} // namespace SIMDUTF_IMPLEMENTATION
} // namespace simdutf

#if SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_UTF32
  #include "generic/utf32.h"
#endif // SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_UTF32

namespace simdutf {
namespace SIMDUTF_IMPLEMENTATION {

#if SIMDUTF_FEATURE_DETECT_ENCODING
namespace {
namespace encoding_detection {

struct utf16le_checker {
  uint32_t error = 0;
  uint32_t ends_with_high = 0;

  simdutf_really_inline void check(const __m512i data) {
    const __m512i diff =
        _mm512_sub_epi16(data, _mm512_set1_epi16(uint16_t(0xD800)));
    const __mmask32 surrogates =
        _mm512_cmplt_epu16_mask(diff, _mm512_set1_epi16(uint16_t(0x0800)));
    const __mmask32 highsurrogates =
        _mm512_cmplt_epu16_mask(diff, _mm512_set1_epi16(uint16_t(0x0400)));
    const __mmask32 lowsurrogates = surrogates ^ highsurrogates;
    error |= (((uint32_t(highsurrogates) << 1) | ends_with_high) !=
              uint32_t(lowsurrogates));
    ends_with_high = uint32_t(highsurrogates) >> 31;
  }

  simdutf_really_inline void check_ascii() {
    error |= ends_with_high;
    ends_with_high = 0;
  }

  simdutf_really_inline bool errors() const { return error != 0; }
};

struct utf32le_checker {
  __m512i currentmax = _mm512_setzero_si512();
  __m512i currentoffsetmax = _mm512_setzero_si512();

  simdutf_really_inline void check(const __m512i data) {
    const __m512i offset = _mm512_set1_epi32((uint32_t)0xffff2000);
    currentoffsetmax =
        _mm512_max_epu32(_mm512_add_epi32(data, offset), currentoffsetmax);
    currentmax = _mm512_max_epu32(data, currentmax);
  }

  simdutf_really_inline bool errors() const {
    const __mmask16 too_large = _mm512_cmpgt_epu32_mask(
        currentmax, _mm512_set1_epi32((uint32_t)0x10ffff));
    const __mmask16 surrogate = _mm512_cmpgt_epu32_mask(
        currentoffsetmax, _mm512_set1_epi32((uint32_t)0xfffff7ff));
    return (too_large | surrogate) != 0;
  }
};

struct checkers {
  avx512_utf8_checker utf8{};
  utf16le_checker utf16{};
  utf32le_checker utf32{};

  template <bool check_utf8, bool check_utf16, bool check_utf32>
  simdutf_really_inline void check_block(const __m512i in) {
    if constexpr (check_utf8) {
      const bool ascii = utf8.check_next_input(in);
      if constexpr (check_utf16) {
        if (ascii) {
          utf16.check_ascii();
        } else {
          utf16.check(in);
        }
      }
    } else if constexpr (check_utf16) {
      utf16.check(in);
    }
    if constexpr (check_utf32) {
      utf32.check(in);
    }
  }

  simdutf_really_inline int still_valid(int active) const {
    if ((active & encoding_type::UTF8) && utf8.errors()) {
      active &= ~encoding_type::UTF8;
    }
    if ((active & encoding_type::UTF16_LE) && utf16.errors()) {
      active &= ~encoding_type::UTF16_LE;
    }
    if ((active & encoding_type::UTF32_LE) && utf32.errors()) {
      active &= ~encoding_type::UTF32_LE;
    }
    return active;
  }
};

constexpr size_t stride = 16 * 64;

template <bool check_utf8, bool check_utf16, bool check_utf32>
size_t check_blocks(checkers &c, const char *input, size_t idx, size_t end,
                    int &active) {
  while (true) {
    const size_t stop = (end - idx > stride) ? idx + stride : end;
    for (; idx < stop; idx += 64) {
      const __m512i in = _mm512_loadu_si512((const __m512i *)(input + idx));
      c.check_block<check_utf8, check_utf16, check_utf32>(in);
    }
    const int valid = c.still_valid(active);
    if (idx >= end || valid != active) {
      active = valid;
      return idx;
    }
  }
}

template <bool check_utf32>
simdutf_really_inline int detect_short(const char *input, size_t length) {
  checkers c{};
  size_t idx = 0;
  for (; length - idx >= 64; idx += 64) {
    const __m512i in = _mm512_loadu_si512((const __m512i *)(input + idx));
    c.check_block<true, true, check_utf32>(in);
  }
  const __mmask64 read_mask = (__mmask64(1) << (length - idx)) - 1;
  const __m512i in =
      _mm512_maskz_loadu_epi8(read_mask, (const __m512i *)(input + idx));
  c.check_block<true, true, check_utf32>(in);
  c.utf8.check_eof();
  int out = 0;
  if (!c.utf8.errors()) {
    out |= encoding_type::UTF8;
  }
  if (!c.utf16.errors()) {
    out |= encoding_type::UTF16_LE;
  }
  if (check_utf32 && !c.utf32.errors()) {
    out |= encoding_type::UTF32_LE;
  }
  return out;
}

} // namespace encoding_detection
} // unnamed namespace

simdutf_warn_unused int
implementation::detect_encodings(const char *input,
                                 size_t length) const noexcept {
  // If there is a BOM, then we trust it.
  auto bom_encoding = simdutf::BOM::check_bom(input, length);
  if (bom_encoding != encoding_type::unspecified) {
    return bom_encoding;
  }
  if (length < encoding_detection::stride) {
    if (length % 2 == 1) {
      return validate_utf8(input, length) ? encoding_type::UTF8 : 0;
    }
    return length % 4 == 0
               ? encoding_detection::detect_short<true>(input, length)
               : encoding_detection::detect_short<false>(input, length);
  }
  int active = encoding_type::UTF8;
  if (length % 2 == 0) {
    active |= encoding_type::UTF16_LE;
  }
  if (length % 4 == 0) {
    active |= encoding_type::UTF32_LE;
  }
  constexpr int utf8 = encoding_type::UTF8;
  constexpr int utf16 = encoding_type::UTF16_LE;
  constexpr int utf32 = encoding_type::UTF32_LE;

  encoding_detection::checkers c{};
  const size_t end = length - length % 64;
  size_t idx = 0;
  while (idx < end) {
    switch (active) {
    case utf8 | utf16 | utf32:
    case utf8 | utf32:
      idx = encoding_detection::check_blocks<true, true, true>(c, input, idx,
                                                               end, active);
      break;
    case utf8 | utf16:
      idx = encoding_detection::check_blocks<true, true, false>(c, input, idx,
                                                                end, active);
      break;
    case utf8:
      if (idx != 0) {
        const size_t start = scalar::utf8::trim_partial_utf8(input, idx);
        return validate_utf8(input + start, length - start) ? utf8 : 0;
      }
      idx = encoding_detection::check_blocks<true, false, false>(
          c, input, idx, detail::min(end, encoding_detection::stride), active);
      break;
    case utf16 | utf32:
      idx = encoding_detection::check_blocks<false, true, true>(c, input, idx,
                                                                end, active);
      break;
    case utf16:
      idx = encoding_detection::check_blocks<false, true, false>(c, input, idx,
                                                                 end, active);
      break;
    case utf32:
      idx = encoding_detection::check_blocks<false, false, true>(c, input, idx,
                                                                 end, active);
      break;
    default:
      return 0;
    }
  }

  // last block with 0 <= len < 64
  const __mmask64 read_mask = (__mmask64(1) << (length - idx)) - 1;
  const __m512i data =
      _mm512_maskz_loadu_epi8(read_mask, (const __m512i *)(input + idx));
  if (active & utf8) {
    c.utf8.check_next_input(data);
    c.utf8.check_eof();
  }
  if (active & utf16) {
    c.utf16.check(data);
  }
  if (active & utf32) {
    c.utf32.check(data);
  }
  return c.still_valid(active);
}
#endif // SIMDUTF_FEATURE_DETECT_ENCODING

#if SIMDUTF_FEATURE_UTF8 || SIMDUTF_FEATURE_DETECT_ENCODING
simdutf_warn_unused bool
implementation::validate_utf8(const char *buf, size_t len) const noexcept {
  if (simdutf_unlikely(len == 0)) {
    return true;
  }
  avx512_utf8_checker checker{};
  const char *ptr = buf;
  const char *end = ptr + len;
  // Get the 512-bit reads onto a 64-byte boundary. A load whose address
  // straddles a cache line costs two accesses, and callers rarely hand us an
  // aligned buffer.
  //
  // We cannot simply mask-load a short head block to reach the boundary: the
  // checker carries state from one block to the next, and zero padding in the
  // middle of a character would read as a truncated sequence. Instead we
  // consume one full (unaligned) block and re-seed the cross-block state from
  // the three bytes preceding the aligned start. Those three bytes must lie
  // inside the buffer, hence the requirement that the adjustment be at least
  // three. Below a couple of kilobytes the fixed cost of the prologue is not
  // repaid.
  if (len >= 2048) {
    const uintptr_t misalignment = reinterpret_cast<uintptr_t>(ptr) % 64;
    if (misalignment != 0 && misalignment <= 61) {
      const size_t adjustment = 64 - misalignment;
      checker.check_next_input(_mm512_loadu_si512((const __m512i *)ptr));
      ptr += adjustment;
      // Only the top three lanes are read. Masked-out lanes never fault, so
      // this is safe even though ptr - 64 may point before buf.
      const __m512i prev3 = _mm512_maskz_loadu_epi8(
          UINT64_C(0xE000000000000000), (const __m512i *)(ptr - 64));
      checker.prev_input_block = prev3;
      checker.prev_incomplete = is_incomplete(prev3);
    }
  }
  ptrdiff_t left_at_next_check = (end - ptr) - 1024;
  for (; end - ptr >= 64; ptr += 64) {
    const __m512i utf8 = _mm512_loadu_si512((const __m512i *)ptr);
    if (checker.check_next_input(utf8)) {
      while (end - ptr >= 192 &&
             _mm512_movepi8_mask(_mm512_or_si512(
                 _mm512_loadu_si512((const __m512i *)(ptr + 64)),
                 _mm512_loadu_si512((const __m512i *)(ptr + 128)))) == 0) {
        ptr += 128;
      }
    } else if (simdutf_unlikely(end - ptr <= left_at_next_check)) {
      if (checker.errors()) {
        return false;
      }
      left_at_next_check = (end - ptr) - 1024;
    }
  }
  if (end != ptr) {
    const __m512i utf8 = _mm512_maskz_loadu_epi8(
        ~UINT64_C(0) >> (64 - (end - ptr)), (const __m512i *)ptr);
    checker.check_next_input(utf8);
  }
  checker.check_eof();
  return !checker.errors();
}
#endif // SIMDUTF_FEATURE_UTF8 || SIMDUTF_FEATURE_DETECT_ENCODING

#if SIMDUTF_FEATURE_UTF8
simdutf_warn_unused result implementation::validate_utf8_with_errors(
    const char *buf, size_t len) const noexcept {
  if (simdutf_unlikely(len == 0)) {
    return result(error_code::SUCCESS, len);
  }
  avx512_utf8_checker checker{};
  const char *ptr = buf;
  const char *end = ptr + len;
  size_t count{0};
  // Largest prefix that a clean error check has already cleared. On failure it
  // is handed to the scalar rewind, which re-validates forward from there to
  // the end of the buffer, so naming a position earlier than the error only
  // costs scalar work on the error path.
  size_t safe{0};
  // Get the 512-bit reads onto a 64-byte boundary. A load whose address is not
  // aligned touches two cache lines and costs two accesses, and callers rarely
  // hand us an aligned buffer.
  //
  // The head has to be a full block rather than a masked one: the checker
  // carries state from one block to the next, and zero padding in the middle
  // of a character would read as a truncated sequence. The cross-block state
  // is then re-seeded from the three bytes preceding the aligned start, which
  // must be inside the buffer, hence the misalignment <= 61 guard.
  if (len >= 2048) {
    const uintptr_t misalignment = reinterpret_cast<uintptr_t>(ptr) % 64;
    if (misalignment != 0 && misalignment <= 61) {
      const size_t adjustment = 64 - misalignment;
      checker.check_next_input(_mm512_loadu_si512((const __m512i *)ptr));
      if (simdutf_unlikely(checker.errors())) {
        SIMDUTF_VZEROUPPER();
        return scalar::utf8::rewind_and_validate_with_errors(buf, buf, len);
      }
      ptr += adjustment;
      count = adjustment;
      // Only the top three lanes are read. Masked-out lanes never fault, so
      // this is safe even though ptr - 64 may point before buf.
      const __m512i prev3 = _mm512_maskz_loadu_epi8(
          UINT64_C(0xE000000000000000), (const __m512i *)(ptr - 64));
      checker.prev_input_block = prev3;
      checker.prev_incomplete = is_incomplete(prev3);
    }
  }
  // checker.error is a sticky OR-accumulator, so it does not have to be tested
  // every 64 bytes. Testing it every eighth block takes a vptestmb, a ktest
  // and a branch out of the hot loop; an error is then handed to the scalar
  // rewind at most nine blocks early, which only lengthens the rare error
  // path.
  unsigned since = 0;
  for (; end - ptr >= 64; ptr += 64) {
    const __m512i utf8 = _mm512_loadu_si512((const __m512i *)ptr);
    checker.check_next_input(utf8);
    count += 64;
    if (++since == 8) {
      since = 0;
      if (simdutf_unlikely(checker.errors())) {
        break;
      }
      safe = count >= 64 ? count - 64 : 0;
    }
  }
  if (!checker.errors() && end != ptr) {
    const __m512i utf8 = _mm512_maskz_loadu_epi8(
        ~UINT64_C(0) >> (64 - (end - ptr)), (const __m512i *)ptr);
    checker.check_next_input(utf8);
  }
  checker.check_eof();
  if (checker.errors()) {
    if (safe != 0) {
      safe--;
    } // Sometimes the error is only detected in the next chunk
    SIMDUTF_VZEROUPPER();
    result res = scalar::utf8::rewind_and_validate_with_errors(
        reinterpret_cast<const char *>(buf),
        reinterpret_cast<const char *>(buf + safe), len - safe);
    res.count += safe;
    return res;
  }
  return result(error_code::SUCCESS, len);
}

simdutf_warn_unused utf8_result implementation::validate_utf8_with_counts(
    const char *buf, size_t len) const noexcept {
  if (simdutf_unlikely(len == 0)) {
    return utf8_result(error_code::SUCCESS, len, 0, 0);
  }
  avx512_utf8_checker checker{};
  const char *ptr = buf;
  const char *end = ptr + len;
  size_t count{0};
  size_t continuations{0};
  size_t four_byte_leads{0};
  if (len >= 1024) {
    const size_t misalignment = reinterpret_cast<uintptr_t>(ptr) % 64;
    if (misalignment != 0) {
      const char *const aligned = ptr - misalignment;
      const __m512i head = _mm512_maskz_loadu_epi8(~UINT64_C(0) << misalignment,
                                                   (const __m512i *)aligned);
      const bool ascii = checker.check_next_input(head);
      if (simdutf_unlikely(checker.errors())) {
        SIMDUTF_VZEROUPPER();
        return scalar::utf8::rewind_and_validate_with_counts(buf, buf, len);
      }
      if (!ascii) {
        continuations += utf8_count_continuations(head);
        four_byte_leads += utf8_count_4_byte_leads(head);
      }
      ptr = aligned + 64;
      count = 64 - misalignment;
    }
  }
  for (; end - ptr >= 64; ptr += 64) {
    const __m512i utf8 = _mm512_loadu_si512((const __m512i *)ptr);
    // check_next_input returns true for a pure-ASCII block. ASCII bytes are
    // neither continuations nor 4-byte leads, so we can skip the (comparatively
    // expensive) popcount-based counting entirely on such blocks. This is the
    // common case for real-world text and matches the ASCII fast path used by
    // SimdUnicode.
    const bool ascii = checker.check_next_input(utf8);
    if (simdutf_unlikely(checker.errors())) {
      SIMDUTF_VZEROUPPER();
      utf8_result res = scalar::utf8::rewind_and_validate_with_counts(
          reinterpret_cast<const char *>(buf),
          reinterpret_cast<const char *>(buf + count), len - count);
      res.input_count += count;
      res.continuation_count += continuations;
      res.four_byte_count += four_byte_leads;
      return res;
    }
    if (!ascii) {
      continuations += utf8_count_continuations(utf8);
      four_byte_leads += utf8_count_4_byte_leads(utf8);
    } else {
      const __m512i v80 = _mm512_set1_epi8(char(0x80));
      const char *q = ptr + 64;
      if (end - q >= 64 &&
          _mm512_test_epi8_mask(_mm512_loadu_si512((const __m512i *)q), v80) ==
              0) {
        q += 64;
        while (end - q >= 256) {
          const __m512i b0 = _mm512_loadu_si512((const __m512i *)q);
          const __m512i b1 = _mm512_loadu_si512((const __m512i *)(q + 64));
          const __m512i b2 = _mm512_loadu_si512((const __m512i *)(q + 128));
          const __m512i b3 = _mm512_loadu_si512((const __m512i *)(q + 192));
          const __m512i any =
              _mm512_or_si512(_mm512_or_si512(b0, b1), _mm512_or_si512(b2, b3));
          if (_mm512_test_epi8_mask(any, v80) != 0) {
            break;
          }
          q += 256;
        }
        while (end - q >= 64 &&
               _mm512_test_epi8_mask(_mm512_loadu_si512((const __m512i *)q),
                                     v80) == 0) {
          q += 64;
        }
      }
      count += size_t(q - (ptr + 64));
      ptr = q - 64; // the loop increment puts us back on q
    }
    count += 64;
  }
  // These counts are discarded in case of an error.
  size_t final_continuations = continuations;
  size_t final_four_byte_leads = four_byte_leads;
  if (end != ptr) {
    const __m512i utf8 = _mm512_maskz_loadu_epi8(
        ~UINT64_C(0) >> (64 - (end - ptr)), (const __m512i *)ptr);
    if (!checker.check_next_input(utf8)) {
      final_continuations += utf8_count_continuations(utf8);
      final_four_byte_leads += utf8_count_4_byte_leads(utf8);
    }
  }
  checker.check_eof();
  if (simdutf_unlikely(checker.errors())) {
    SIMDUTF_VZEROUPPER();
    utf8_result res = scalar::utf8::rewind_and_validate_with_counts(
        reinterpret_cast<const char *>(buf),
        reinterpret_cast<const char *>(buf + count), len - count);
    res.input_count += count;
    res.continuation_count += continuations;
    res.four_byte_count += four_byte_leads;
    return res;
  }
  return utf8_result(error_code::SUCCESS, len, final_continuations,
                     final_four_byte_leads);
}
#endif // SIMDUTF_FEATURE_UTF8

#if SIMDUTF_FEATURE_ASCII
simdutf_warn_unused bool
implementation::validate_ascii(const char *buf, size_t len) const noexcept {
  return icelake::validate_ascii(buf, len);
}

simdutf_warn_unused result implementation::validate_ascii_with_errors(
    const char *buf, size_t len) const noexcept {
  const char *buf_orig = buf;
  const char *end = buf + len;
  const __m512i ascii = _mm512_set1_epi8((uint8_t)0x80);
  // Reach the next 64-byte boundary first: a 512-bit load whose address
  // straddles a cache line costs two accesses, and this loop does nothing but
  // load and compare. There is no cross-block state, so the head is simply a
  // shorter first block handled with a masked load.
  if (len >= 64) {
    // A full first block, exactly as before, so that inputs whose first
    // non-ASCII byte is near the start still return just as quickly. Once it
    // is known to be ASCII we may jump to the boundary; re-reading the bytes
    // in between is harmless because there is no cross-block state.
    const __m512i head = _mm512_loadu_si512((const __m512i *)buf);
    __mmask64 notascii = _mm512_cmp_epu8_mask(head, ascii, _MM_CMPINT_NLT);
    if (notascii) {
      return result(error_code::TOO_LARGE,
                    buf - buf_orig + _tzcnt_u64(notascii));
    }
    const uintptr_t misalignment = reinterpret_cast<uintptr_t>(buf) % 64;
    buf += (misalignment == 0) ? 64 : (64 - misalignment);
  }
  // Four vectors per compare-and-branch: the loads then issue back to back
  // instead of being serialized by one branch per 64 bytes.
  for (; end - buf >= 256; buf += 256) {
    const __m512i b0 = _mm512_loadu_si512((const __m512i *)buf);
    const __m512i b1 = _mm512_loadu_si512((const __m512i *)(buf + 64));
    const __m512i b2 = _mm512_loadu_si512((const __m512i *)(buf + 128));
    const __m512i b3 = _mm512_loadu_si512((const __m512i *)(buf + 192));
    const __m512i any =
        _mm512_or_si512(_mm512_or_si512(b0, b1), _mm512_or_si512(b2, b3));
    if (_mm512_cmp_epu8_mask(any, ascii, _MM_CMPINT_NLT)) {
      break; // the 64-byte loop below pinpoints it
    }
  }
  for (; end - buf >= 64; buf += 64) {
    const __m512i input = _mm512_loadu_si512((const __m512i *)buf);
    __mmask64 notascii = _mm512_cmp_epu8_mask(input, ascii, _MM_CMPINT_NLT);
    if (notascii) {
      return result(error_code::TOO_LARGE,
                    buf - buf_orig + _tzcnt_u64(notascii));
    }
  }
  if (end != buf) {
    const __m512i input = _mm512_maskz_loadu_epi8(
        ~UINT64_C(0) >> (64 - (end - buf)), (const __m512i *)buf);
    __mmask64 notascii = _mm512_cmp_epu8_mask(input, ascii, _MM_CMPINT_NLT);
    if (notascii) {
      return result(error_code::TOO_LARGE,
                    buf - buf_orig + _tzcnt_u64(notascii));
    }
  }
  return result(error_code::SUCCESS, len);
}
#endif // SIMDUTF_FEATURE_ASCII
#if SIMDUTF_FEATURE_UTF16 && SIMDUTF_FEATURE_ASCII
simdutf_warn_unused bool
implementation::validate_utf16le_as_ascii(const char16_t *buf,
                                          size_t len) const noexcept {
  const char16_t *end = buf + len;
  __m512i limit = _mm512_set1_epi16(uint16_t(0x007F));
  // Reach a 64-byte boundary; a 512-bit load that straddles a cache line costs
  // two accesses. Nothing crosses a block boundary here, so the head is simply
  // a shorter first block, and the zero fill of a masked load is itself ASCII.
  if (len >= 32) {
    const uintptr_t misalignment = reinterpret_cast<uintptr_t>(buf) % 64;
    if (misalignment != 0) {
      const size_t adjustment = (64 - misalignment) / sizeof(char16_t);
      const __m512i head = _mm512_maskz_loadu_epi16(
          __mmask32((1U << adjustment) - 1), (const __m512i *)buf);
      if (_mm512_cmpgt_epu16_mask(head, limit)) {
        return false;
      }
      buf += adjustment;
    }
  }
  for (; end - buf >= 32;) {
    __m512i in = _mm512_loadu_si512((__m512i *)buf);
    auto mask = _mm512_cmpgt_epu16_mask(in, limit);
    if (mask) {
      return false;
    }
    buf += 32;
  }
  if (buf < end) {
    __m512i in =
        _mm512_maskz_loadu_epi16((1U << (end - buf)) - 1, (__m512i *)buf);
    auto mask = _mm512_cmpgt_epu16_mask(in, limit);
    if (mask) {
      return false;
    }
  }
  return true;
}

simdutf_warn_unused bool
implementation::validate_utf16be_as_ascii(const char16_t *buf,
                                          size_t len) const noexcept {
  const char16_t *end = buf + len;
  const __m512i byteflip = _mm512_setr_epi64(
      0x0607040502030001, 0x0e0f0c0d0a0b0809, 0x0607040502030001,
      0x0e0f0c0d0a0b0809, 0x0607040502030001, 0x0e0f0c0d0a0b0809,
      0x0607040502030001, 0x0e0f0c0d0a0b0809);
  __m512i limit = _mm512_set1_epi16(uint16_t(0x007F));
  // Reach a 64-byte boundary; a 512-bit load that straddles a cache line costs
  // two accesses. Nothing crosses a block boundary here, so the head is simply
  // a shorter first block, and the zero fill of a masked load is itself ASCII.
  if (len >= 32) {
    const uintptr_t misalignment = reinterpret_cast<uintptr_t>(buf) % 64;
    if (misalignment != 0) {
      const size_t adjustment = (64 - misalignment) / sizeof(char16_t);
      const __m512i head = _mm512_shuffle_epi8(
          _mm512_maskz_loadu_epi16(__mmask32((1U << adjustment) - 1),
                                   (const __m512i *)buf),
          byteflip);
      if (_mm512_cmpgt_epu16_mask(head, limit)) {
        return false;
      }
      buf += adjustment;
    }
  }
  for (; end - buf >= 32;) {
    __m512i in = _mm512_loadu_si512((__m512i *)buf);
    in = _mm512_shuffle_epi8(in, byteflip);
    auto mask = _mm512_cmpgt_epu16_mask(in, limit);
    if (mask) {
      return false;
    }
    buf += 32;
  }
  if (buf < end) {
    __m512i in =
        _mm512_maskz_loadu_epi16((1U << (end - buf)) - 1, (__m512i *)buf);
    in = _mm512_shuffle_epi8(in, byteflip);
    auto mask = _mm512_cmpgt_epu16_mask(in, limit);
    if (mask) {
      return false;
    }
  }
  return true;
}
#endif // SIMDUTF_FEATURE_UTF16 && SIMDUTF_FEATURE_ASCII
#if SIMDUTF_FEATURE_UTF16 || SIMDUTF_FEATURE_DETECT_ENCODING
simdutf_warn_unused bool
implementation::validate_utf16le(const char16_t *buf,
                                 size_t len) const noexcept {
  const char16_t *end = buf + len;

  // Optimized: Process 64 code units (2x 512-bit) per iteration
  const __m512i surr_base = _mm512_set1_epi16(uint16_t(0xD800));
  const __m512i surr_range = _mm512_set1_epi16(uint16_t(0x0800));
  const __m512i high_range = _mm512_set1_epi16(uint16_t(0x0400));

  // Reach a 64-byte boundary: a 512-bit load whose address straddles a cache
  // line costs two accesses, and this loop is load-bound. The only state that
  // crosses a block boundary here is a surrogate pair, so we may skip over the
  // head only when it holds no surrogate at all -- which also makes the head
  // valid, so nothing else about it needs checking. Input whose first code
  // units are surrogates simply keeps to the unaligned path.
  if (len >= 32) {
    const uintptr_t misalignment = reinterpret_cast<uintptr_t>(buf) % 64;
    if (misalignment != 0) {
      const size_t adjustment = (64 - misalignment) / sizeof(char16_t);
      const __m512i head = _mm512_maskz_loadu_epi16(
          __mmask32((1U << adjustment) - 1), (const __m512i *)buf);
      const __m512i headdiff =
          _mm512_sub_epi16(head, _mm512_set1_epi16(uint16_t(0xD800)));
      if (_mm512_cmplt_epu16_mask(headdiff,
                                  _mm512_set1_epi16(uint16_t(0x0800))) == 0) {
        buf += adjustment;
      }
    }
  }
  for (; end - buf >= 64;) {
    __m512i in_1 = _mm512_loadu_si512((__m512i *)buf);
    __m512i in_2 = _mm512_loadu_si512((__m512i *)(buf + 32));

    __m512i diff_1 = _mm512_sub_epi16(in_1, surr_base);
    __m512i diff_2 = _mm512_sub_epi16(in_2, surr_base);

    __mmask32 surrogates_1 = _mm512_cmplt_epu16_mask(diff_1, surr_range);
    __mmask32 surrogates_2 = _mm512_cmplt_epu16_mask(diff_2, surr_range);

    if (surrogates_1 | surrogates_2) {
      __mmask32 highsurrogates_1 = _mm512_cmplt_epu16_mask(diff_1, high_range);
      __mmask32 lowsurrogates_1 = surrogates_1 ^ highsurrogates_1;

      __mmask32 highsurrogates_2 = _mm512_cmplt_epu16_mask(diff_2, high_range);
      __mmask32 lowsurrogates_2 = surrogates_2 ^ highsurrogates_2;

      // Validate first block: high must be followed by low
      if ((highsurrogates_1 << 1) != lowsurrogates_1) {
        return false;
      }

      // Check boundary between blocks: if first block ends with high, second
      // must start with low
      bool ends_with_high_1 = ((highsurrogates_1 & 0x80000000) != 0);
      bool starts_with_low_2 = ((lowsurrogates_2 & 0x1) != 0);
      if (ends_with_high_1 && !starts_with_low_2) {
        return false;
      }

      // Validate second block (shift by 1 if first ended with high)
      __mmask32 expected_low_2 = ends_with_high_1
                                     ? (highsurrogates_2 << 1) | 0x1
                                     : (highsurrogates_2 << 1);
      if (expected_low_2 != lowsurrogates_2) {
        return false;
      }

      bool ends_with_high_2 = ((highsurrogates_2 & 0x80000000) != 0);
      if (ends_with_high_2) {
        buf += 63; // advance by 63 to start with high surrogate next round
      } else {
        buf += 64;
      }
    } else {
      buf += 64;
    }
  }

  // Handle remaining 32-63 code units
  for (; end - buf >= 32;) {
    __m512i in = _mm512_loadu_si512((__m512i *)buf);
    __m512i diff = _mm512_sub_epi16(in, surr_base);
    __mmask32 surrogates = _mm512_cmplt_epu16_mask(diff, surr_range);
    if (surrogates) {
      __mmask32 highsurrogates = _mm512_cmplt_epu16_mask(diff, high_range);
      __mmask32 lowsurrogates = surrogates ^ highsurrogates;
      // high must be followed by low
      if ((highsurrogates << 1) != lowsurrogates) {
        return false;
      }
      bool ends_with_high = ((highsurrogates & 0x80000000) != 0);
      if (ends_with_high) {
        buf += 31; // advance only by 31 code units so that we start with the
                   // high surrogate on the next round.
      } else {
        buf += 32;
      }
    } else {
      buf += 32;
    }
  }
  if (buf < end) {
    __m512i in =
        _mm512_maskz_loadu_epi16((1U << (end - buf)) - 1, (__m512i *)buf);
    __m512i diff = _mm512_sub_epi16(in, _mm512_set1_epi16(uint16_t(0xD800)));
    __mmask32 surrogates =
        _mm512_cmplt_epu16_mask(diff, _mm512_set1_epi16(uint16_t(0x0800)));
    if (surrogates) {
      __mmask32 highsurrogates =
          _mm512_cmplt_epu16_mask(diff, _mm512_set1_epi16(uint16_t(0x0400)));
      __mmask32 lowsurrogates = surrogates ^ highsurrogates;
      // high must be followed by low
      if ((highsurrogates << 1) != lowsurrogates) {
        return false;
      }
    }
  }
  return true;
}
#endif // SIMDUTF_FEATURE_UTF16 || SIMDUTF_FEATURE_DETECT_ENCODING

#if SIMDUTF_FEATURE_UTF16
simdutf_warn_unused bool
implementation::validate_utf16be(const char16_t *buf,
                                 size_t len) const noexcept {
  const char16_t *end = buf + len;

  // Reach a 64-byte boundary: a 512-bit load whose address straddles a cache
  // line costs two accesses, and this loop is load-bound. The only state that
  // crosses a block boundary here is a surrogate pair, so we may skip over the
  // head only when it holds no surrogate at all -- which also makes the head
  // valid, so nothing else about it needs checking. Input whose first code
  // units are surrogates simply keeps to the unaligned path.
  if (len >= 32) {
    const uintptr_t misalignment = reinterpret_cast<uintptr_t>(buf) % 64;
    if (misalignment != 0) {
      const size_t adjustment = (64 - misalignment) / sizeof(char16_t);
      const __m512i head = _mm512_slli_epi16(
          _mm512_maskz_loadu_epi16(__mmask32((1U << adjustment) - 1),
                                   (const __m512i *)buf),
          8);
      const __m512i headdiff =
          _mm512_sub_epi16(head, _mm512_set1_epi16(uint16_t(0xD800)));
      if (_mm512_cmplt_epu16_mask(headdiff,
                                  _mm512_set1_epi16(uint16_t(0x0800))) == 0) {
        buf += adjustment;
      }
    }
  }
  for (; end - buf >= 32;) {
    __m512i in = _mm512_slli_epi32(_mm512_loadu_si512((__m512i *)buf), 8);
    __m512i diff = _mm512_sub_epi16(in, _mm512_set1_epi16(uint16_t(0xD800)));
    __mmask32 surrogates =
        _mm512_cmplt_epu16_mask(diff, _mm512_set1_epi16(uint16_t(0x0800)));
    if (surrogates) {
      __mmask32 highsurrogates =
          _mm512_cmplt_epu16_mask(diff, _mm512_set1_epi16(uint16_t(0x0400)));
      __mmask32 lowsurrogates = surrogates ^ highsurrogates;
      // high must be followed by low
      if ((highsurrogates << 1) != lowsurrogates) {
        return false;
      }
      bool ends_with_high = ((highsurrogates & 0x80000000) != 0);
      if (ends_with_high) {
        buf += 31; // advance only by 31 code units so that we start with the
                   // high surrogate on the next round.
      } else {
        buf += 32;
      }
    } else {
      buf += 32;
    }
  }
  if (buf < end) {
    __m512i in = _mm512_slli_epi16(
        _mm512_maskz_loadu_epi16((1U << (end - buf)) - 1, (__m512i *)buf), 8);
    __m512i diff = _mm512_sub_epi16(in, _mm512_set1_epi16(uint16_t(0xD800)));
    __mmask32 surrogates =
        _mm512_cmplt_epu16_mask(diff, _mm512_set1_epi16(uint16_t(0x0800)));
    if (surrogates) {
      __mmask32 highsurrogates =
          _mm512_cmplt_epu16_mask(diff, _mm512_set1_epi16(uint16_t(0x0400)));
      __mmask32 lowsurrogates = surrogates ^ highsurrogates;
      // high must be followed by low
      if ((highsurrogates << 1) != lowsurrogates) {
        return false;
      }
    }
  }
  return true;
}

simdutf_warn_unused result implementation::validate_utf16le_with_errors(
    const char16_t *buf, size_t len) const noexcept {
  const char16_t *start_buf = buf;
  const char16_t *end = buf + len;
  // Reach a 64-byte boundary: a 512-bit load whose address straddles a cache
  // line costs two accesses, and this loop is load-bound. The only state that
  // crosses a block boundary here is a surrogate pair, so we may skip over the
  // head only when it holds no surrogate at all -- which also makes the head
  // valid, so nothing else about it needs checking. Input whose first code
  // units are surrogates simply keeps to the unaligned path.
  if (len >= 32) {
    const uintptr_t misalignment = reinterpret_cast<uintptr_t>(buf) % 64;
    if (misalignment != 0) {
      const size_t adjustment = (64 - misalignment) / sizeof(char16_t);
      const __m512i head = _mm512_maskz_loadu_epi16(
          __mmask32((1U << adjustment) - 1), (const __m512i *)buf);
      const __m512i headdiff =
          _mm512_sub_epi16(head, _mm512_set1_epi16(uint16_t(0xD800)));
      if (_mm512_cmplt_epu16_mask(headdiff,
                                  _mm512_set1_epi16(uint16_t(0x0800))) == 0) {
        buf += adjustment;
      }
    }
  }
  for (; end - buf >= 32;) {
    __m512i in = _mm512_loadu_si512((__m512i *)buf);
    __m512i diff = _mm512_sub_epi16(in, _mm512_set1_epi16(uint16_t(0xD800)));
    __mmask32 surrogates =
        _mm512_cmplt_epu16_mask(diff, _mm512_set1_epi16(uint16_t(0x0800)));
    if (surrogates) {
      __mmask32 highsurrogates =
          _mm512_cmplt_epu16_mask(diff, _mm512_set1_epi16(uint16_t(0x0400)));
      __mmask32 lowsurrogates = surrogates ^ highsurrogates;
      // high must be followed by low
      if ((highsurrogates << 1) != lowsurrogates) {
        uint32_t extra_low = _tzcnt_u32(lowsurrogates & ~(highsurrogates << 1));
        uint32_t extra_high =
            _tzcnt_u32(highsurrogates & ~(lowsurrogates >> 1));
        return result(error_code::SURROGATE,
                      (buf - start_buf) +
                          (extra_low < extra_high ? extra_low : extra_high));
      }
      bool ends_with_high = ((highsurrogates & 0x80000000) != 0);
      if (ends_with_high) {
        buf += 31; // advance only by 31 code units so that we start with the
                   // high surrogate on the next round.
      } else {
        buf += 32;
      }
    } else {
      buf += 32;
    }
  }
  if (buf < end) {
    __m512i in =
        _mm512_maskz_loadu_epi16((1U << (end - buf)) - 1, (__m512i *)buf);
    __m512i diff = _mm512_sub_epi16(in, _mm512_set1_epi16(uint16_t(0xD800)));
    __mmask32 surrogates =
        _mm512_cmplt_epu16_mask(diff, _mm512_set1_epi16(uint16_t(0x0800)));
    if (surrogates) {
      __mmask32 highsurrogates =
          _mm512_cmplt_epu16_mask(diff, _mm512_set1_epi16(uint16_t(0x0400)));
      __mmask32 lowsurrogates = surrogates ^ highsurrogates;
      // high must be followed by low
      if ((highsurrogates << 1) != lowsurrogates) {
        uint32_t extra_low = _tzcnt_u32(lowsurrogates & ~(highsurrogates << 1));
        uint32_t extra_high =
            _tzcnt_u32(highsurrogates & ~(lowsurrogates >> 1));
        return result(error_code::SURROGATE,
                      (buf - start_buf) +
                          (extra_low < extra_high ? extra_low : extra_high));
      }
    }
  }
  return result(error_code::SUCCESS, len);
}

simdutf_warn_unused result implementation::validate_utf16be_with_errors(
    const char16_t *buf, size_t len) const noexcept {
  const char16_t *start_buf = buf;
  const char16_t *end = buf + len;

  // Reach a 64-byte boundary: a 512-bit load whose address straddles a cache
  // line costs two accesses, and this loop is load-bound. The only state that
  // crosses a block boundary here is a surrogate pair, so we may skip over the
  // head only when it holds no surrogate at all -- which also makes the head
  // valid, so nothing else about it needs checking. Input whose first code
  // units are surrogates simply keeps to the unaligned path.
  if (len >= 32) {
    const uintptr_t misalignment = reinterpret_cast<uintptr_t>(buf) % 64;
    if (misalignment != 0) {
      const size_t adjustment = (64 - misalignment) / sizeof(char16_t);
      const __m512i head = _mm512_slli_epi16(
          _mm512_maskz_loadu_epi16(__mmask32((1U << adjustment) - 1),
                                   (const __m512i *)buf),
          8);
      const __m512i headdiff =
          _mm512_sub_epi16(head, _mm512_set1_epi16(uint16_t(0xD800)));
      if (_mm512_cmplt_epu16_mask(headdiff,
                                  _mm512_set1_epi16(uint16_t(0x0800))) == 0) {
        buf += adjustment;
      }
    }
  }
  for (; end - buf >= 32;) {
    __m512i in = _mm512_slli_epi16(_mm512_loadu_si512((__m512i *)buf), 8);
    __m512i diff = _mm512_sub_epi16(in, _mm512_set1_epi16(uint16_t(0xD800)));
    __mmask32 surrogates =
        _mm512_cmplt_epu16_mask(diff, _mm512_set1_epi16(uint16_t(0x0800)));
    if (surrogates) {
      __mmask32 highsurrogates =
          _mm512_cmplt_epu16_mask(diff, _mm512_set1_epi16(uint16_t(0x0400)));
      __mmask32 lowsurrogates = surrogates ^ highsurrogates;
      // high must be followed by low
      if ((highsurrogates << 1) != lowsurrogates) {
        uint32_t extra_low = _tzcnt_u32(lowsurrogates & ~(highsurrogates << 1));
        uint32_t extra_high =
            _tzcnt_u32(highsurrogates & ~(lowsurrogates >> 1));
        return result(error_code::SURROGATE,
                      (buf - start_buf) +
                          (extra_low < extra_high ? extra_low : extra_high));
      }
      bool ends_with_high = ((highsurrogates & 0x80000000) != 0);
      if (ends_with_high) {
        buf += 31; // advance only by 31 code units so that we start with the
                   // high surrogate on the next round.
      } else {
        buf += 32;
      }
    } else {
      buf += 32;
    }
  }
  if (buf < end) {
    __m512i in = _mm512_slli_epi16(
        _mm512_maskz_loadu_epi16((1U << (end - buf)) - 1, (__m512i *)buf), 8);
    __m512i diff = _mm512_sub_epi16(in, _mm512_set1_epi16(uint16_t(0xD800)));
    __mmask32 surrogates =
        _mm512_cmplt_epu16_mask(diff, _mm512_set1_epi16(uint16_t(0x0800)));
    if (surrogates) {
      __mmask32 highsurrogates =
          _mm512_cmplt_epu16_mask(diff, _mm512_set1_epi16(uint16_t(0x0400)));
      __mmask32 lowsurrogates = surrogates ^ highsurrogates;
      // high must be followed by low
      if ((highsurrogates << 1) != lowsurrogates) {
        uint32_t extra_low = _tzcnt_u32(lowsurrogates & ~(highsurrogates << 1));
        uint32_t extra_high =
            _tzcnt_u32(highsurrogates & ~(lowsurrogates >> 1));
        return result(error_code::SURROGATE,
                      (buf - start_buf) +
                          (extra_low < extra_high ? extra_low : extra_high));
      }
    }
  }
  return result(error_code::SUCCESS, len);
}

simdutf_really_inline void
to_well_formed_utf16le_unsplit(const char16_t *input, size_t len,
                               char16_t *output) noexcept {
  return utf16fix_avx512<endianness::LITTLE>(input, len, output);
}

void implementation::to_well_formed_utf16le(const char16_t *input, size_t len,
                                            char16_t *output) const noexcept {
  aligned_split::transform<to_well_formed_utf16le_unsplit>(
      input, len, output,
      aligned_split::utf16_head<endianness::LITTLE>(input, len));
}

simdutf_really_inline void
to_well_formed_utf16be_unsplit(const char16_t *input, size_t len,
                               char16_t *output) noexcept {
  return utf16fix_avx512<endianness::BIG>(input, len, output);
}

void implementation::to_well_formed_utf16be(const char16_t *input, size_t len,
                                            char16_t *output) const noexcept {
  aligned_split::transform<to_well_formed_utf16be_unsplit>(
      input, len, output,
      aligned_split::utf16_head<endianness::BIG>(input, len));
}
#endif // SIMDUTF_FEATURE_UTF16

#if SIMDUTF_FEATURE_UTF32 || SIMDUTF_FEATURE_DETECT_ENCODING
simdutf_warn_unused bool
implementation::validate_utf32(const char32_t *buf, size_t len) const noexcept {
  return icelake::validate_utf32(buf, len);
}
#endif // SIMDUTF_FEATURE_UTF32 || SIMDUTF_FEATURE_DETECT_ENCODING

#if SIMDUTF_FEATURE_UTF32
simdutf_warn_unused result implementation::validate_utf32_with_errors(
    const char32_t *buf, size_t len) const noexcept {
  const char32_t *buf_orig = buf;
  if (len >= 16) {
    const char32_t *end = buf + len - 16;
    // One full block first, exactly as before, so that inputs whose first bad
    // code point is near the start still return just as quickly. Once it is
    // known to be clean we may jump to the 64-byte boundary; re-reading the
    // values in between is harmless because no state crosses blocks.
    {
      __m512i utf32 = _mm512_loadu_si512((const __m512i *)buf);
      __mmask16 outside_range = _mm512_cmp_epu32_mask(
          utf32, _mm512_set1_epi32(0x10ffff), _MM_CMPINT_GT);
      __m512i utf32_off =
          _mm512_add_epi32(utf32, _mm512_set1_epi32(0xffff2000));
      __mmask16 surrogate_range = _mm512_cmp_epu32_mask(
          utf32_off, _mm512_set1_epi32(0xfffff7ff), _MM_CMPINT_GT);
      if ((outside_range | surrogate_range)) {
        auto outside_idx = _tzcnt_u32(outside_range);
        auto surrogate_idx = _tzcnt_u32(surrogate_range);
        if (outside_idx < surrogate_idx) {
          return result(error_code::TOO_LARGE, buf - buf_orig + outside_idx);
        }
        return result(error_code::SURROGATE, buf - buf_orig + surrogate_idx);
      }
      const uintptr_t misalignment = reinterpret_cast<uintptr_t>(buf) % 64;
      buf += (misalignment == 0) ? 16 : (64 - misalignment) / sizeof(char32_t);
    }
    // Screen four vectors per compare-and-branch; the 16-value loop below
    // pinpoints the offending code point.
    const __m512i toolarge = _mm512_set1_epi32(0x10ffff);
    const __m512i offset = _mm512_set1_epi32(0xffff2000);
    const __m512i surrmax = _mm512_set1_epi32(0xfffff7ff);
    while (buf + 48 <= end) {
      __m512i a = _mm512_loadu_si512((const __m512i *)buf);
      __m512i b = _mm512_loadu_si512((const __m512i *)(buf + 16));
      __m512i c = _mm512_loadu_si512((const __m512i *)(buf + 32));
      __m512i d = _mm512_loadu_si512((const __m512i *)(buf + 48));
      __m512i mx =
          _mm512_max_epu32(_mm512_max_epu32(a, b), _mm512_max_epu32(c, d));
      __m512i ox =
          _mm512_max_epu32(_mm512_max_epu32(_mm512_add_epi32(a, offset),
                                            _mm512_add_epi32(b, offset)),
                           _mm512_max_epu32(_mm512_add_epi32(c, offset),
                                            _mm512_add_epi32(d, offset)));
      if (_mm512_cmp_epu32_mask(mx, toolarge, _MM_CMPINT_GT) |
          _mm512_cmp_epu32_mask(ox, surrmax, _MM_CMPINT_GT)) {
        break;
      }
      buf += 64;
    }
    while (buf <= end) {
      __m512i utf32 = _mm512_loadu_si512((const __m512i *)buf);
      __mmask16 outside_range = _mm512_cmp_epu32_mask(
          utf32, _mm512_set1_epi32(0x10ffff), _MM_CMPINT_GT);

      __m512i utf32_off =
          _mm512_add_epi32(utf32, _mm512_set1_epi32(0xffff2000));

      __mmask16 surrogate_range = _mm512_cmp_epu32_mask(
          utf32_off, _mm512_set1_epi32(0xfffff7ff), _MM_CMPINT_GT);
      if ((outside_range | surrogate_range)) {
        auto outside_idx = _tzcnt_u32(outside_range);
        auto surrogate_idx = _tzcnt_u32(surrogate_range);

        if (outside_idx < surrogate_idx) {
          return result(error_code::TOO_LARGE, buf - buf_orig + outside_idx);
        }

        return result(error_code::SURROGATE, buf - buf_orig + surrogate_idx);
      }

      buf += 16;
    }
  }
  if (len > 0) {
    __m512i utf32 = _mm512_maskz_loadu_epi32(
        __mmask16((1U << (buf_orig + len - buf)) - 1), (const __m512i *)buf);
    __mmask16 outside_range = _mm512_cmp_epu32_mask(
        utf32, _mm512_set1_epi32(0x10ffff), _MM_CMPINT_GT);
    __m512i utf32_off = _mm512_add_epi32(utf32, _mm512_set1_epi32(0xffff2000));

    __mmask16 surrogate_range = _mm512_cmp_epu32_mask(
        utf32_off, _mm512_set1_epi32(0xfffff7ff), _MM_CMPINT_GT);
    if ((outside_range | surrogate_range)) {
      auto outside_idx = _tzcnt_u32(outside_range);
      auto surrogate_idx = _tzcnt_u32(surrogate_range);

      if (outside_idx < surrogate_idx) {
        return result(error_code::TOO_LARGE, buf - buf_orig + outside_idx);
      }

      return result(error_code::SURROGATE, buf - buf_orig + surrogate_idx);
    }
  }

  return result(error_code::SUCCESS, len);
}
#endif // SIMDUTF_FEATURE_UTF32

#if SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_LATIN1
simdutf_warn_unused size_t implementation::convert_latin1_to_utf8(
    const char *buf, size_t len, char *utf8_output) const noexcept {
  return icelake::latin1_to_utf8_avx512_start(buf, len, utf8_output);
}
#endif // SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_LATIN1

#if SIMDUTF_FEATURE_UTF16 && SIMDUTF_FEATURE_LATIN1
simdutf_warn_unused size_t implementation::convert_latin1_to_utf16le(
    const char *buf, size_t len, char16_t *utf16_output) const noexcept {
  return icelake_convert_latin1_to_utf16<endianness::LITTLE>(buf, len,
                                                             utf16_output);
}

simdutf_warn_unused size_t implementation::convert_latin1_to_utf16be(
    const char *buf, size_t len, char16_t *utf16_output) const noexcept {
  return icelake_convert_latin1_to_utf16<endianness::BIG>(buf, len,
                                                          utf16_output);
}
#endif // SIMDUTF_FEATURE_UTF16 && SIMDUTF_FEATURE_LATIN1

#if SIMDUTF_FEATURE_UTF32 && SIMDUTF_FEATURE_LATIN1
simdutf_warn_unused size_t implementation::convert_latin1_to_utf32(
    const char *buf, size_t len, char32_t *utf32_output) const noexcept {
  avx512_convert_latin1_to_utf32(buf, len, utf32_output);
  return len;
}
#endif // SIMDUTF_FEATURE_UTF32 && SIMDUTF_FEATURE_LATIN1

#if SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_LATIN1
simdutf_warn_unused size_t implementation::convert_utf8_to_latin1(
    const char *buf, size_t len, char *latin1_output) const noexcept {
  return icelake::utf8_to_latin1_avx512(buf, len, latin1_output);
}

simdutf_warn_unused result implementation::convert_utf8_to_latin1_with_errors(
    const char *buf, size_t len, char *latin1_output) const noexcept {
  // First, try to convert as much as possible using the SIMD implementation.
  const char *obuf = buf;
  char *olatin1_output = latin1_output;
  size_t written = icelake::utf8_to_latin1_avx512(obuf, len, olatin1_output);

  // If we have completely converted the string
  if (obuf == buf + len) {
    return {simdutf::SUCCESS, written};
  }
  size_t pos = obuf - buf;
  SIMDUTF_VZEROUPPER();
  result res = scalar::utf8_to_latin1::convert_with_errors(obuf, len - pos,
                                                           olatin1_output);
  res.count += res.error ? pos : size_t(olatin1_output - latin1_output);
  return res;
}

simdutf_warn_unused size_t implementation::convert_valid_utf8_to_latin1(
    const char *buf, size_t len, char *latin1_output) const noexcept {
  return icelake::valid_utf8_to_latin1_avx512(buf, len, latin1_output);
}
#endif // SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_LATIN1

#if SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_UTF16
simdutf_warn_unused size_t implementation::convert_utf8_to_utf16le(
    const char *buf, size_t len, char16_t *utf16_output) const noexcept {
  utf8_to_utf16_result ret =
      fast_avx512_convert_utf8_to_utf16<endianness::LITTLE>(buf, len,
                                                            utf16_output);
  if (ret.second == nullptr) {
    return 0;
  }
  return ret.second - utf16_output;
}

simdutf_warn_unused size_t implementation::convert_utf8_to_utf16be(
    const char *buf, size_t len, char16_t *utf16_output) const noexcept {
  utf8_to_utf16_result ret = fast_avx512_convert_utf8_to_utf16<endianness::BIG>(
      buf, len, utf16_output);
  if (ret.second == nullptr) {
    return 0;
  }
  return ret.second - utf16_output;
}

simdutf_warn_unused result implementation::convert_utf8_to_utf16le_with_errors(
    const char *buf, size_t len, char16_t *utf16_output) const noexcept {
  return fast_avx512_convert_utf8_to_utf16_with_errors<endianness::LITTLE>(
      buf, len, utf16_output);
}

simdutf_warn_unused result implementation::convert_utf8_to_utf16be_with_errors(
    const char *buf, size_t len, char16_t *utf16_output) const noexcept {
  return fast_avx512_convert_utf8_to_utf16_with_errors<endianness::BIG>(
      buf, len, utf16_output);
}

simdutf_warn_unused size_t implementation::convert_valid_utf8_to_utf16le(
    const char *buf, size_t len, char16_t *utf16_output) const noexcept {
  utf8_to_utf16_result ret =
      fast_avx512_convert_utf8_to_utf16<endianness::LITTLE, false>(
          buf, len, utf16_output);
  if (ret.second == nullptr) {
    return 0; // only invalid input can get here
  }
  return ret.second - utf16_output;
}

simdutf_warn_unused size_t implementation::convert_valid_utf8_to_utf16be(
    const char *buf, size_t len, char16_t *utf16_output) const noexcept {
  utf8_to_utf16_result ret =
      fast_avx512_convert_utf8_to_utf16<endianness::BIG, false>(buf, len,
                                                                utf16_output);
  if (ret.second == nullptr) {
    return 0; // only invalid input can get here
  }
  return ret.second - utf16_output;
}
#endif // SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_UTF16

#if SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_UTF32
simdutf_warn_unused size_t implementation::convert_utf8_to_utf32(
    const char *buf, size_t len, char32_t *utf32_out) const noexcept {
  uint32_t *utf32_output = reinterpret_cast<uint32_t *>(utf32_out);
  utf8_to_utf32_result ret =
      icelake::validating_utf8_to_fixed_length<endianness::LITTLE, uint32_t>(
          buf, len, utf32_output);
  if (ret.second == nullptr)
    return 0;

  size_t saved_bytes = ret.second - utf32_output;
  const char *end = buf + len;
  if (ret.first == end) {
    return saved_bytes;
  }

  // Note: the AVX512 procedure looks up 4 bytes forward, and
  //       correctly converts multi-byte chars even if their
  //       continuation bytes lie outside 16-byte window.
  //       It means, we have to skip continuation bytes from
  //       the beginning ret.first, as they were already consumed.
  while (ret.first != end && ((uint8_t(*ret.first) & 0xc0) == 0x80)) {
    ret.first += 1;
  }
  if (ret.first != end) {
    SIMDUTF_VZEROUPPER();
    const size_t scalar_saved_bytes = scalar::utf8_to_utf32::convert(
        ret.first, len - (ret.first - buf), utf32_out + saved_bytes);
    if (scalar_saved_bytes == 0) {
      return 0;
    }
    saved_bytes += scalar_saved_bytes;
  }

  return saved_bytes;
}

simdutf_warn_unused result implementation::convert_utf8_to_utf32_with_errors(
    const char *buf, size_t len, char32_t *utf32) const noexcept {
  if (simdutf_unlikely(len == 0)) {
    return {error_code::SUCCESS, 0};
  }
  uint32_t *utf32_output = reinterpret_cast<uint32_t *>(utf32);
  auto ret = icelake::validating_utf8_to_fixed_length_with_constant_checks<
      endianness::LITTLE, uint32_t>(buf, len, utf32_output);

  if (!std::get<2>(ret)) {
    size_t pos = std::get<0>(ret) - buf;
    // We might have an error that occurs right before  pos.
    // This is only a concern if buf[pos] is not a continuation byte.
    if ((buf[pos] & 0xc0) != 0x80 && pos >= 64) {
      pos -= 1;
    } else if ((buf[pos] & 0xc0) == 0x80 && pos >= 64) {
      // We must check whether we are the fourth continuation byte
      bool c1 = (buf[pos - 1] & 0xc0) == 0x80;
      bool c2 = (buf[pos - 2] & 0xc0) == 0x80;
      bool c3 = (buf[pos - 3] & 0xc0) == 0x80;
      if (c1 && c2 && c3) {
        return {simdutf::TOO_LONG, pos};
      }
    }
    SIMDUTF_VZEROUPPER();
    // todo: we reset the output to utf32 instead of using std::get<2.(ret) as
    // you'd expect. that is because
    // validating_utf8_to_fixed_length_with_constant_checks may have processed
    // data beyond the error.
    result res = scalar::utf8_to_utf32::rewind_and_convert_with_errors(
        pos, buf + pos, len - pos, utf32);
    res.count += pos;
    return res;
  }
  size_t saved_bytes = std::get<1>(ret) - utf32_output;
  const char *end = buf + len;
  if (std::get<0>(ret) == end) {
    return {simdutf::SUCCESS, saved_bytes};
  }

  // Note: the AVX512 procedure looks up 4 bytes forward, and
  //       correctly converts multi-byte chars even if their
  //       continuation bytes lie outside 16-byte window.
  //       It means, we have to skip continuation bytes from
  //       the beginning ret.first, as they were already consumed.
  while (std::get<0>(ret) != end and
         ((uint8_t(*std::get<0>(ret)) & 0xc0) == 0x80)) {
    std::get<0>(ret) += 1;
  }

  if (std::get<0>(ret) != end) {
    SIMDUTF_VZEROUPPER();
    auto scalar_result = scalar::utf8_to_utf32::convert_with_errors(
        std::get<0>(ret), len - (std::get<0>(ret) - buf),
        reinterpret_cast<char32_t *>(utf32_output) + saved_bytes);
    if (scalar_result.error != simdutf::SUCCESS) {
      scalar_result.count += (std::get<0>(ret) - buf);
    } else {
      scalar_result.count += saved_bytes;
    }
    return scalar_result;
  }

  return {simdutf::SUCCESS, size_t(std::get<1>(ret) - utf32_output)};
}

simdutf_warn_unused size_t implementation::convert_valid_utf8_to_utf32(
    const char *buf, size_t len, char32_t *utf32_out) const noexcept {
  uint32_t *utf32_output = reinterpret_cast<uint32_t *>(utf32_out);
  utf8_to_utf32_result ret =
      icelake::valid_utf8_to_fixed_length<endianness::LITTLE, uint32_t>(
          buf, len, utf32_output);
  size_t saved_bytes = ret.second - utf32_output;
  const char *end = buf + len;
  if (ret.first == end) {
    return saved_bytes;
  }

  // Note: AVX512 procedure looks up 4 bytes forward, and
  //       correctly converts multi-byte chars even if their
  //       continuation bytes lie outsiede 16-byte window.
  //       It meas, we have to skip continuation bytes from
  //       the beginning ret.first, as they were already consumed.
  while (ret.first != end && ((uint8_t(*ret.first) & 0xc0) == 0x80)) {
    ret.first += 1;
  }

  if (ret.first != end) {
    const size_t scalar_saved_bytes = scalar::utf8_to_utf32::convert_valid(
        ret.first, len - (ret.first - buf), utf32_out + saved_bytes);
    if (scalar_saved_bytes == 0) {
      return 0;
    }
    saved_bytes += scalar_saved_bytes;
  }

  return saved_bytes;
}
#endif // SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_UTF32

#if SIMDUTF_FEATURE_UTF16 && SIMDUTF_FEATURE_LATIN1
simdutf_warn_unused size_t implementation::convert_utf16le_to_latin1(
    const char16_t *buf, size_t len, char *latin1_output) const noexcept {
  return icelake_convert_utf16_to_latin1<endianness::LITTLE>(buf, len,
                                                             latin1_output);
}

simdutf_warn_unused size_t implementation::convert_utf16be_to_latin1(
    const char16_t *buf, size_t len, char *latin1_output) const noexcept {
  return icelake_convert_utf16_to_latin1<endianness::BIG>(buf, len,
                                                          latin1_output);
}

simdutf_warn_unused result
implementation::convert_utf16le_to_latin1_with_errors(
    const char16_t *buf, size_t len, char *latin1_output) const noexcept {
  return icelake_convert_utf16_to_latin1_with_errors<endianness::LITTLE>(
             buf, len, latin1_output)
      .first;
}

simdutf_warn_unused result
implementation::convert_utf16be_to_latin1_with_errors(
    const char16_t *buf, size_t len, char *latin1_output) const noexcept {
  return icelake_convert_utf16_to_latin1_with_errors<endianness::BIG>(
             buf, len, latin1_output)
      .first;
}

simdutf_warn_unused size_t implementation::convert_valid_utf16be_to_latin1(
    const char16_t *buf, size_t len, char *latin1_output) const noexcept {
  // optimization opportunity: implement custom function
  return convert_utf16be_to_latin1(buf, len, latin1_output);
}

simdutf_warn_unused size_t implementation::convert_valid_utf16le_to_latin1(
    const char16_t *buf, size_t len, char *latin1_output) const noexcept {
  // optimization opportunity: implement custom function
  return convert_utf16le_to_latin1(buf, len, latin1_output);
}
#endif // SIMDUTF_FEATURE_UTF16 && SIMDUTF_FEATURE_LATIN1

#if SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_UTF16
simdutf_warn_unused size_t implementation::convert_utf16le_to_utf8(
    const char16_t *buf, size_t len, char *utf8_output) const noexcept {
  size_t outlen;
  size_t inlen = utf16_to_utf8_avx512i<endianness::LITTLE>(
      buf, len, (unsigned char *)utf8_output, &outlen);
  if (inlen != len) {
    return 0;
  }
  return outlen;
}

simdutf_warn_unused size_t implementation::convert_utf16be_to_utf8(
    const char16_t *buf, size_t len, char *utf8_output) const noexcept {
  size_t outlen;
  size_t inlen = utf16_to_utf8_avx512i<endianness::BIG>(
      buf, len, (unsigned char *)utf8_output, &outlen);
  if (inlen != len) {
    return 0;
  }
  return outlen;
}

template <endianness big_endian>
simdutf_really_inline full_result convert_utf16_to_utf8_with_details(
    const char16_t *buf, size_t len, char *utf8_output) {
  size_t outlen;
  size_t inlen = utf16_to_utf8_avx512i<big_endian>(
      buf, len, (unsigned char *)utf8_output, &outlen);
  if (inlen != len) {
    full_result res =
        scalar::utf16_to_utf8::convert_with_errors<big_endian, false>(
            buf + inlen, len - inlen, utf8_output + outlen, 0);
    return full_result(res.error, inlen + res.input_count,
                       outlen + res.output_count);
  }
  return full_result(error_code::SUCCESS, len, outlen);
}

simdutf_warn_unused result implementation::convert_utf16le_to_utf8_with_errors(
    const char16_t *buf, size_t len, char *utf8_output) const noexcept {
  return convert_utf16_to_utf8_with_details<endianness::LITTLE>(buf, len,
                                                                utf8_output);
}

simdutf_warn_unused result implementation::convert_utf16be_to_utf8_with_errors(
    const char16_t *buf, size_t len, char *utf8_output) const noexcept {
  return convert_utf16_to_utf8_with_details<endianness::BIG>(buf, len,
                                                             utf8_output);
}

simdutf_warn_unused size_t implementation::convert_valid_utf16le_to_utf8(
    const char16_t *buf, size_t len, char *utf8_output) const noexcept {
  return convert_utf16le_to_utf8(buf, len, utf8_output);
}

simdutf_warn_unused size_t implementation::convert_valid_utf16be_to_utf8(
    const char16_t *buf, size_t len, char *utf8_output) const noexcept {
  return convert_utf16be_to_utf8(buf, len, utf8_output);
}
#endif // SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_UTF16

#if SIMDUTF_FEATURE_UTF32 && SIMDUTF_FEATURE_LATIN1
simdutf_warn_unused size_t implementation::convert_utf32_to_latin1(
    const char32_t *buf, size_t len, char *latin1_output) const noexcept {
  return icelake_convert_utf32_to_latin1(buf, len, latin1_output);
}

simdutf_warn_unused result implementation::convert_utf32_to_latin1_with_errors(
    const char32_t *buf, size_t len, char *latin1_output) const noexcept {
  return icelake_convert_utf32_to_latin1_with_errors(buf, len, latin1_output)
      .first;
}

simdutf_warn_unused size_t implementation::convert_valid_utf32_to_latin1(
    const char32_t *buf, size_t len, char *latin1_output) const noexcept {
  return icelake_convert_utf32_to_latin1(buf, len, latin1_output);
}
#endif // SIMDUTF_FEATURE_UTF32 && SIMDUTF_FEATURE_LATIN1

#if SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_UTF32
simdutf_warn_unused size_t implementation::convert_utf32_to_utf8(
    const char32_t *buf, size_t len, char *utf8_output) const noexcept {
  std::pair<const char32_t *, char *> ret =
      avx512_convert_utf32_to_utf8(buf, len, utf8_output);
  if (ret.first == nullptr) {
    return 0;
  }
  size_t saved_bytes = ret.second - utf8_output;
  if (ret.first != buf + len) {
    SIMDUTF_VZEROUPPER();
    const size_t scalar_saved_bytes = scalar::utf32_to_utf8::convert(
        ret.first, len - (ret.first - buf), ret.second);
    if (scalar_saved_bytes == 0) {
      return 0;
    }
    saved_bytes += scalar_saved_bytes;
  }
  return saved_bytes;
}

simdutf_warn_unused result implementation::convert_utf32_to_utf8_with_errors(
    const char32_t *buf, size_t len, char *utf8_output) const noexcept {
  // ret.first.count is always the position in the buffer, not the number of
  // code units written even if finished
  std::pair<result, char *> ret =
      icelake::avx512_convert_utf32_to_utf8_with_errors(buf, len, utf8_output);
  if (ret.first.count != len) {
    result scalar_res = scalar::utf32_to_utf8::convert_with_errors(
        buf + ret.first.count, len - ret.first.count, ret.second);
    if (scalar_res.error) {
      scalar_res.count += ret.first.count;
      return scalar_res;
    } else {
      ret.second += scalar_res.count;
    }
  }
  ret.first.count =
      ret.second -
      utf8_output; // Set count to the number of 8-bit code units written
  return ret.first;
}

simdutf_warn_unused size_t implementation::convert_valid_utf32_to_utf8(
    const char32_t *buf, size_t len, char *utf8_output) const noexcept {
  return convert_utf32_to_utf8(buf, len, utf8_output);
}
#endif // SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_UTF32

#if SIMDUTF_FEATURE_UTF16 && SIMDUTF_FEATURE_UTF32
simdutf_warn_unused size_t implementation::convert_utf32_to_utf16le(
    const char32_t *buf, size_t len, char16_t *utf16_output) const noexcept {
  std::pair<const char32_t *, char16_t *> ret =
      avx512_convert_utf32_to_utf16<endianness::LITTLE>(buf, len, utf16_output);
  if (ret.first == nullptr) {
    return 0;
  }
  size_t saved_bytes = ret.second - utf16_output;
  return saved_bytes;
}

simdutf_warn_unused size_t implementation::convert_utf32_to_utf16be(
    const char32_t *buf, size_t len, char16_t *utf16_output) const noexcept {
  std::pair<const char32_t *, char16_t *> ret =
      avx512_convert_utf32_to_utf16<endianness::BIG>(buf, len, utf16_output);
  if (ret.first == nullptr) {
    return 0;
  }
  size_t saved_bytes = ret.second - utf16_output;
  return saved_bytes;
}

simdutf_warn_unused result implementation::convert_utf32_to_utf16le_with_errors(
    const char32_t *buf, size_t len, char16_t *utf16_output) const noexcept {
  // ret.first.count is always the position in the buffer, not the number of
  // code units written even if finished
  std::pair<result, char16_t *> ret =
      avx512_convert_utf32_to_utf16_with_errors<endianness::LITTLE>(
          buf, len, utf16_output);
  if (ret.first.error) {
    return ret.first;
  }
  ret.first.count =
      ret.second -
      utf16_output; // Set count to the number of 8-bit code units written
  return ret.first;
}

simdutf_warn_unused result implementation::convert_utf32_to_utf16be_with_errors(
    const char32_t *buf, size_t len, char16_t *utf16_output) const noexcept {
  // ret.first.count is always the position in the buffer, not the number of
  // code units written even if finished
  std::pair<result, char16_t *> ret =
      avx512_convert_utf32_to_utf16_with_errors<endianness::BIG>(buf, len,
                                                                 utf16_output);
  if (ret.first.error) {
    return ret.first;
  }
  ret.first.count =
      ret.second -
      utf16_output; // Set count to the number of 8-bit code units written
  return ret.first;
}

simdutf_warn_unused size_t implementation::convert_valid_utf32_to_utf16le(
    const char32_t *buf, size_t len, char16_t *utf16_output) const noexcept {
  return convert_utf32_to_utf16le(buf, len, utf16_output);
}

simdutf_warn_unused size_t implementation::convert_valid_utf32_to_utf16be(
    const char32_t *buf, size_t len, char16_t *utf16_output) const noexcept {
  return convert_utf32_to_utf16be(buf, len, utf16_output);
}

simdutf_warn_unused size_t implementation::convert_utf16le_to_utf32(
    const char16_t *buf, size_t len, char32_t *utf32_output) const noexcept {
  std::tuple<const char16_t *, char32_t *, bool> ret =
      icelake::convert_utf16_to_utf32<endianness::LITTLE>(buf, len,
                                                          utf32_output);
  if (!std::get<2>(ret)) {
    return 0;
  }
  return std::get<1>(ret) - utf32_output;
}

simdutf_warn_unused size_t implementation::convert_utf16be_to_utf32(
    const char16_t *buf, size_t len, char32_t *utf32_output) const noexcept {
  std::tuple<const char16_t *, char32_t *, bool> ret =
      icelake::convert_utf16_to_utf32<endianness::BIG>(buf, len, utf32_output);
  if (!std::get<2>(ret)) {
    return 0;
  }
  return std::get<1>(ret) - utf32_output;
}

simdutf_warn_unused result implementation::convert_utf16le_to_utf32_with_errors(
    const char16_t *buf, size_t len, char32_t *utf32_output) const noexcept {
  std::tuple<const char16_t *, char32_t *, bool> ret =
      icelake::convert_utf16_to_utf32<endianness::LITTLE>(buf, len,
                                                          utf32_output);
  if (!std::get<2>(ret)) {
    result scalar_res =
        scalar::utf16_to_utf32::convert_with_errors<endianness::LITTLE>(
            std::get<0>(ret), len - (std::get<0>(ret) - buf), std::get<1>(ret));
    scalar_res.count += (std::get<0>(ret) - buf);
    return scalar_res;
  }
  return simdutf::result(simdutf::SUCCESS,
                         size_t(std::get<1>(ret) - utf32_output));
}

simdutf_warn_unused result implementation::convert_utf16be_to_utf32_with_errors(
    const char16_t *buf, size_t len, char32_t *utf32_output) const noexcept {
  std::tuple<const char16_t *, char32_t *, bool> ret =
      icelake::convert_utf16_to_utf32<endianness::BIG>(buf, len, utf32_output);
  if (!std::get<2>(ret)) {
    result scalar_res =
        scalar::utf16_to_utf32::convert_with_errors<endianness::BIG>(
            std::get<0>(ret), len - (std::get<0>(ret) - buf), std::get<1>(ret));
    scalar_res.count += (std::get<0>(ret) - buf);
    return scalar_res;
  }
  return simdutf::result(simdutf::SUCCESS,
                         size_t(std::get<1>(ret) - utf32_output));
}

simdutf_warn_unused size_t implementation::convert_valid_utf16le_to_utf32(
    const char16_t *buf, size_t len, char32_t *utf32_output) const noexcept {
  std::tuple<const char16_t *, char32_t *, bool> ret =
      icelake::convert_utf16_to_utf32<endianness::LITTLE>(buf, len,
                                                          utf32_output);
  if (!std::get<2>(ret)) {
    return 0;
  }
  return std::get<1>(ret) - utf32_output;
}

simdutf_warn_unused size_t implementation::convert_valid_utf16be_to_utf32(
    const char16_t *buf, size_t len, char32_t *utf32_output) const noexcept {
  std::tuple<const char16_t *, char32_t *, bool> ret =
      icelake::convert_utf16_to_utf32<endianness::BIG>(buf, len, utf32_output);
  if (!std::get<2>(ret)) {
    return 0;
  }
  return std::get<1>(ret) - utf32_output;
}
#endif // SIMDUTF_FEATURE_UTF16 && SIMDUTF_FEATURE_UTF32

#if SIMDUTF_FEATURE_UTF16
void implementation::change_endianness_utf16(const char16_t *input,
                                             size_t length,
                                             char16_t *output) const noexcept {
  size_t pos = 0;
  const __m512i byteflip = _mm512_setr_epi64(
      0x0607040502030001, 0x0e0f0c0d0a0b0809, 0x0607040502030001,
      0x0e0f0c0d0a0b0809, 0x0607040502030001, 0x0e0f0c0d0a0b0809,
      0x0607040502030001, 0x0e0f0c0d0a0b0809);
  while (pos + 32 <= length) {
    __m512i utf16 = _mm512_loadu_si512((const __m512i *)(input + pos));
    utf16 = _mm512_shuffle_epi8(utf16, byteflip);
    _mm512_storeu_si512(output + pos, utf16);
    pos += 32;
  }
  if (pos < length) {
    __mmask32 m((1U << (length - pos)) - 1);
    __m512i utf16 = _mm512_maskz_loadu_epi16(m, (const __m512i *)(input + pos));
    utf16 = _mm512_shuffle_epi8(utf16, byteflip);
    _mm512_mask_storeu_epi16(output + pos, m, utf16);
  }
}

simdutf_really_inline size_t count_utf16le_unsplit(const char16_t *input,
                                                   size_t length) noexcept {
  const char16_t *ptr = input;
  size_t count{0};
  const __m512i low = _mm512_set1_epi16((uint16_t)0xdc00);
  const __m512i high = _mm512_set1_epi16((uint16_t)0xdfff);

  if (length >= 32) {
    const char16_t *end = input + length - 32;

    while (ptr <= end) {
      __m512i utf16 = _mm512_loadu_si512((const __m512i *)ptr);
      ptr += 32;
      uint64_t not_high_surrogate =
          static_cast<uint64_t>(_mm512_cmpgt_epu16_mask(utf16, high) |
                                _mm512_cmplt_epu16_mask(utf16, low));
      count += count_ones(not_high_surrogate);
    }
  }
  if (ptr == input + length) {
    return count;
  }
  // fewer than 32 code units remain
  const __mmask32 remaining =
      _bzhi_u32(0xFFFFFFFF, uint32_t(length - (ptr - input)));
  const __m512i utf16 = _mm512_maskz_loadu_epi16(remaining, ptr);
  uint64_t not_high_surrogate = static_cast<uint64_t>(
      _mm512_mask_cmpgt_epu16_mask(remaining, utf16, high) |
      _mm512_mask_cmplt_epu16_mask(remaining, utf16, low));
  return count + count_ones(not_high_surrogate);
}

simdutf_warn_unused size_t implementation::count_utf16le(
    const char16_t *input, size_t length) const noexcept {
  return aligned_split::sum<count_utf16le_unsplit>(
      input, length, aligned_split::head(input, length));
}

simdutf_really_inline size_t count_utf16be_unsplit(const char16_t *input,
                                                   size_t length) noexcept {
  const char16_t *ptr = input;
  size_t count{0};
  const __m512i low = _mm512_set1_epi16((uint16_t)0xdc00);
  const __m512i high = _mm512_set1_epi16((uint16_t)0xdfff);
  const __m512i byteflip = _mm512_setr_epi64(
      0x0607040502030001, 0x0e0f0c0d0a0b0809, 0x0607040502030001,
      0x0e0f0c0d0a0b0809, 0x0607040502030001, 0x0e0f0c0d0a0b0809,
      0x0607040502030001, 0x0e0f0c0d0a0b0809);
  if (length >= 32) {

    const char16_t *end = input + length - 32;

    while (ptr <= end) {
      __m512i utf16 =
          _mm512_shuffle_epi8(_mm512_loadu_si512((__m512i *)ptr), byteflip);
      ptr += 32;
      uint64_t not_high_surrogate =
          static_cast<uint64_t>(_mm512_cmpgt_epu16_mask(utf16, high) |
                                _mm512_cmplt_epu16_mask(utf16, low));
      count += count_ones(not_high_surrogate);
    }
  }

  if (ptr == input + length) {
    return count;
  }
  // fewer than 32 code units remain
  const __mmask32 remaining =
      _bzhi_u32(0xFFFFFFFF, uint32_t(length - (ptr - input)));
  const __m512i utf16 =
      _mm512_shuffle_epi8(_mm512_maskz_loadu_epi16(remaining, ptr), byteflip);
  uint64_t not_high_surrogate = static_cast<uint64_t>(
      _mm512_mask_cmpgt_epu16_mask(remaining, utf16, high) |
      _mm512_mask_cmplt_epu16_mask(remaining, utf16, low));
  return count + count_ones(not_high_surrogate);
}

simdutf_warn_unused size_t implementation::count_utf16be(
    const char16_t *input, size_t length) const noexcept {
  return aligned_split::sum<count_utf16be_unsplit>(
      input, length, aligned_split::head(input, length));
}
#endif // SIMDUTF_FEATURE_UTF16

#if SIMDUTF_FEATURE_UTF8
simdutf_warn_unused size_t
implementation::count_utf8(const char *input, size_t length) const noexcept {
  const uint8_t *str = reinterpret_cast<const uint8_t *>(input);
  size_t answer =
      length / sizeof(__m512i) *
      sizeof(__m512i); // Number of 512-bit chunks that fits into the length.
  size_t i = 0;
  __m512i unrolled_popcount{0};

  const __m512i continuation = _mm512_set1_epi8(char(0b10111111));

  while (i + sizeof(__m512i) <= length) {
    size_t iterations = (length - i) / sizeof(__m512i);

    size_t max_i = i + iterations * sizeof(__m512i) - sizeof(__m512i);
    for (; i + 8 * sizeof(__m512i) <= max_i; i += 8 * sizeof(__m512i)) {
      __m512i input1 = _mm512_loadu_si512((const __m512i *)(str + i));
      __m512i input2 =
          _mm512_loadu_si512((const __m512i *)(str + i + sizeof(__m512i)));
      __m512i input3 =
          _mm512_loadu_si512((const __m512i *)(str + i + 2 * sizeof(__m512i)));
      __m512i input4 =
          _mm512_loadu_si512((const __m512i *)(str + i + 3 * sizeof(__m512i)));
      __m512i input5 =
          _mm512_loadu_si512((const __m512i *)(str + i + 4 * sizeof(__m512i)));
      __m512i input6 =
          _mm512_loadu_si512((const __m512i *)(str + i + 5 * sizeof(__m512i)));
      __m512i input7 =
          _mm512_loadu_si512((const __m512i *)(str + i + 6 * sizeof(__m512i)));
      __m512i input8 =
          _mm512_loadu_si512((const __m512i *)(str + i + 7 * sizeof(__m512i)));

      __mmask64 mask1 = _mm512_cmple_epi8_mask(input1, continuation);
      __mmask64 mask2 = _mm512_cmple_epi8_mask(input2, continuation);
      __mmask64 mask3 = _mm512_cmple_epi8_mask(input3, continuation);
      __mmask64 mask4 = _mm512_cmple_epi8_mask(input4, continuation);
      __mmask64 mask5 = _mm512_cmple_epi8_mask(input5, continuation);
      __mmask64 mask6 = _mm512_cmple_epi8_mask(input6, continuation);
      __mmask64 mask7 = _mm512_cmple_epi8_mask(input7, continuation);
      __mmask64 mask8 = _mm512_cmple_epi8_mask(input8, continuation);

      __m512i mask_register = _mm512_set_epi64(mask8, mask7, mask6, mask5,
                                               mask4, mask3, mask2, mask1);

      unrolled_popcount = _mm512_add_epi64(unrolled_popcount,
                                           _mm512_popcnt_epi64(mask_register));
    }

    for (; i <= max_i; i += sizeof(__m512i)) {
      __m512i more_input = _mm512_loadu_si512((const __m512i *)(str + i));
      uint64_t continuation_bitmask = static_cast<uint64_t>(
          _mm512_cmple_epi8_mask(more_input, continuation));
      answer -= count_ones(continuation_bitmask);
    }
  }

  answer -= _mm512_reduce_add_epi64(unrolled_popcount);

  if (i == length) {
    return answer;
  }
  // fewer than 64 bytes remain
  const __mmask64 remaining = _bzhi_u64(~0ULL, (unsigned int)(length - i));
  const __m512i more_input = _mm512_maskz_loadu_epi8(remaining, str + i);
  const uint64_t continuation_bitmask = static_cast<uint64_t>(
      _mm512_mask_cmple_epi8_mask(remaining, more_input, continuation));
  return answer + (length - i) - count_ones(continuation_bitmask);
}

#endif // SIMDUTF_FEATURE_UTF8

#if SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_LATIN1
simdutf_warn_unused size_t implementation::latin1_length_from_utf8(
    const char *buf, size_t len) const noexcept {
  return count_utf8(buf, len);
}
#endif // SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_LATIN1

#if SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_UTF16
simdutf_really_inline size_t utf8_length_from_utf16le_unsplit(
    const char16_t *input, size_t length) noexcept {
  return icelake_utf8_length_from_utf16<endianness::LITTLE>(input, length);
}

simdutf_warn_unused size_t implementation::utf8_length_from_utf16le(
    const char16_t *input, size_t length) const noexcept {
  return aligned_split::sum<utf8_length_from_utf16le_unsplit>(
      input, length, aligned_split::head(input, length));
}

simdutf_really_inline size_t utf8_length_from_utf16be_unsplit(
    const char16_t *input, size_t length) noexcept {
  return icelake_utf8_length_from_utf16<endianness::BIG>(input, length);
}

simdutf_warn_unused size_t implementation::utf8_length_from_utf16be(
    const char16_t *input, size_t length) const noexcept {
  return aligned_split::sum<utf8_length_from_utf16be_unsplit>(
      input, length, aligned_split::head(input, length));
}
#endif // SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_UTF16

#if SIMDUTF_FEATURE_UTF16 && SIMDUTF_FEATURE_UTF32
simdutf_warn_unused size_t implementation::utf32_length_from_utf16le(
    const char16_t *input, size_t length) const noexcept {
  return implementation::count_utf16le(input, length);
}

simdutf_warn_unused size_t implementation::utf32_length_from_utf16be(
    const char16_t *input, size_t length) const noexcept {
  return implementation::count_utf16be(input, length);
}
#endif // SIMDUTF_FEATURE_UTF16 && SIMDUTF_FEATURE_UTF32

#if SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_LATIN1
simdutf_really_inline size_t
utf8_length_from_latin1_unsplit(const char *input, size_t length) noexcept {
  const uint8_t *str = reinterpret_cast<const uint8_t *>(input);
  size_t answer = length / sizeof(__m512i) * sizeof(__m512i);
  size_t i = 0;
  if (answer >= 2048) // long strings optimization
  {
    unsigned char v_0xFF = 0xff;
    __m512i eight_64bits = _mm512_setzero_si512();
    while (i + sizeof(__m512i) <= length) {
      __m512i runner = _mm512_setzero_si512();
      size_t iterations = (length - i) / sizeof(__m512i);
      if (iterations > 255) {
        iterations = 255;
      }
      size_t max_i = i + iterations * sizeof(__m512i) - sizeof(__m512i);
      for (; i + 4 * sizeof(__m512i) <= max_i; i += 4 * sizeof(__m512i)) {
        // Load four __m512i vectors
        __m512i input1 = _mm512_loadu_si512((const __m512i *)(str + i));
        __m512i input2 =
            _mm512_loadu_si512((const __m512i *)(str + i + sizeof(__m512i)));
        __m512i input3 = _mm512_loadu_si512(
            (const __m512i *)(str + i + 2 * sizeof(__m512i)));
        __m512i input4 = _mm512_loadu_si512(
            (const __m512i *)(str + i + 3 * sizeof(__m512i)));

        // Generate four masks
        __mmask64 mask1 =
            _mm512_cmpgt_epi8_mask(_mm512_setzero_si512(), input1);
        __mmask64 mask2 =
            _mm512_cmpgt_epi8_mask(_mm512_setzero_si512(), input2);
        __mmask64 mask3 =
            _mm512_cmpgt_epi8_mask(_mm512_setzero_si512(), input3);
        __mmask64 mask4 =
            _mm512_cmpgt_epi8_mask(_mm512_setzero_si512(), input4);
        // Apply the masks and subtract from the runner
        __m512i not_ascii1 =
            _mm512_mask_set1_epi8(_mm512_setzero_si512(), mask1, v_0xFF);
        __m512i not_ascii2 =
            _mm512_mask_set1_epi8(_mm512_setzero_si512(), mask2, v_0xFF);
        __m512i not_ascii3 =
            _mm512_mask_set1_epi8(_mm512_setzero_si512(), mask3, v_0xFF);
        __m512i not_ascii4 =
            _mm512_mask_set1_epi8(_mm512_setzero_si512(), mask4, v_0xFF);

        runner = _mm512_sub_epi8(runner, not_ascii1);
        runner = _mm512_sub_epi8(runner, not_ascii2);
        runner = _mm512_sub_epi8(runner, not_ascii3);
        runner = _mm512_sub_epi8(runner, not_ascii4);
      }

      for (; i <= max_i; i += sizeof(__m512i)) {
        __m512i more_input = _mm512_loadu_si512((const __m512i *)(str + i));

        __mmask64 mask =
            _mm512_cmpgt_epi8_mask(_mm512_setzero_si512(), more_input);
        __m512i not_ascii =
            _mm512_mask_set1_epi8(_mm512_setzero_si512(), mask, v_0xFF);
        runner = _mm512_sub_epi8(runner, not_ascii);
      }

      eight_64bits = _mm512_add_epi64(
          eight_64bits, _mm512_sad_epu8(runner, _mm512_setzero_si512()));
    }

    answer += _mm512_reduce_add_epi64(eight_64bits);
  } else if (answer > 0) {
    for (; i + sizeof(__m512i) <= length; i += sizeof(__m512i)) {
      __m512i latin = _mm512_loadu_si512((const __m512i *)(str + i));
      uint64_t non_ascii = _mm512_movepi8_mask(latin);
      answer += count_ones(non_ascii);
    }
  }
  if (i == length) {
    return answer;
  }
  // fewer than 64 bytes remain
  const __mmask64 remaining = _bzhi_u64(~0ULL, (unsigned int)(length - i));
  const __m512i latin = _mm512_maskz_loadu_epi8(remaining, str + i);
  return answer + (length - i) + count_ones(_mm512_movepi8_mask(latin));
}

simdutf_warn_unused size_t implementation::utf8_length_from_latin1(
    const char *input, size_t length) const noexcept {
  return aligned_split::sum<utf8_length_from_latin1_unsplit>(
      input, length, aligned_split::head(input, length));
}
#endif // SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_LATIN1

#if SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_UTF16
simdutf_really_inline size_t
utf16_length_from_utf8_unsplit(const char *input, size_t length) noexcept {
  size_t pos = 0;

  // UTF-16 char length based on the four most significant bits of UTF-8 bytes
  const __m128i utf8_length_128 = _mm_setr_epi8(
      // ASCII chars
      /* 0000 */ 1,
      /* 0001 */ 1,
      /* 0010 */ 1,
      /* 0011 */ 1,
      /* 0100 */ 1,
      /* 0101 */ 1,
      /* 0110 */ 1,
      /* 0111 */ 1,

      // continuation bytes
      /* 1000 */ 0,
      /* 1001 */ 0,
      /* 1010 */ 0,
      /* 1011 */ 0,

      // leading bytes
      /* 1100 */ 1, // 2-byte UTF-8 char => 1 UTF-16 word
      /* 1101 */ 1, // 2-byte UTF-8 char => 1 UTF-16 word
      /* 1110 */ 1, // 3-byte UTF-8 char => 1 UTF-16 word
      /* 1111 */ 2  // 4-byte UTF-8 char => 2 UTF-16 words (surrogate pair)
  );

  const __m512i char_length = broadcast_128bit_lane(utf8_length_128);

  constexpr size_t max_iterations = 255 / 2;

  size_t iterations = 0;
  const auto zero = _mm512_setzero_si512();
  __m512i local = _mm512_setzero_si512();    // byte-wise counters
  __m512i counters = _mm512_setzero_si512(); // 64-bit counters
  for (; pos + 64 <= length; pos += 64) {
    __m512i utf8 = _mm512_loadu_si512((const __m512i *)(input + pos));
    const auto t0 = _mm512_srli_epi32(utf8, 4);
    const auto t1 = _mm512_and_si512(t0, _mm512_set1_epi8(0xf));
    const auto t2 = _mm512_shuffle_epi8(char_length, t1);
    local = _mm512_add_epi8(local, t2);

    iterations += 1;
    if (iterations == max_iterations) {
      counters = _mm512_add_epi64(counters, _mm512_sad_epu8(local, zero));
      local = zero;
      iterations = 0;
    }
  }

  if (pos < length) {
    // fewer than 64 bytes remain: the masked-out bytes count for nothing
    // (there were fewer than max_iterations iterations, so local cannot
    // overflow)
    const __mmask64 remaining = _bzhi_u64(~0ULL, (unsigned int)(length - pos));
    const __m512i utf8 = _mm512_maskz_loadu_epi8(remaining, input + pos);
    const auto t0 = _mm512_srli_epi32(utf8, 4);
    const auto t1 = _mm512_and_si512(t0, _mm512_set1_epi8(0xf));
    const auto t2 = _mm512_maskz_shuffle_epi8(remaining, char_length, t1);
    local = _mm512_add_epi8(local, t2);
  }
  counters = _mm512_add_epi64(counters, _mm512_sad_epu8(local, zero));

  const auto l0 = _mm512_extracti32x4_epi32(counters, 0);
  const auto l1 = _mm512_extracti32x4_epi32(counters, 1);
  const auto l2 = _mm512_extracti32x4_epi32(counters, 2);
  const auto l3 = _mm512_extracti32x4_epi32(counters, 3);

  const auto sum = _mm_add_epi64(_mm_add_epi64(l0, l1), _mm_add_epi64(l2, l3));

  return uint64_t(_mm_extract_epi64(sum, 0)) +
         uint64_t(_mm_extract_epi64(sum, 1));
}

simdutf_warn_unused size_t implementation::utf16_length_from_utf8(
    const char *input, size_t length) const noexcept {
  return aligned_split::sum<utf16_length_from_utf8_unsplit>(
      input, length, aligned_split::head(input, length));
}
simdutf_really_inline result utf8_length_from_utf16le_with_replacement_unsplit(
    const char16_t *input, size_t length) noexcept {
  return icelake_utf8_length_from_utf16_with_replacement<endianness::LITTLE>(
      input, length);
}

simdutf_warn_unused result
implementation::utf8_length_from_utf16le_with_replacement(
    const char16_t *input, size_t length) const noexcept {
  return aligned_split::count_with_flag<
      utf8_length_from_utf16le_with_replacement_unsplit>(
      input, length,
      aligned_split::utf16_head<endianness::LITTLE>(input, length));
}

simdutf_really_inline result utf8_length_from_utf16be_with_replacement_unsplit(
    const char16_t *input, size_t length) noexcept {
  return icelake_utf8_length_from_utf16_with_replacement<endianness::BIG>(
      input, length);
}

simdutf_warn_unused result
implementation::utf8_length_from_utf16be_with_replacement(
    const char16_t *input, size_t length) const noexcept {
  return aligned_split::count_with_flag<
      utf8_length_from_utf16be_with_replacement_unsplit>(
      input, length, aligned_split::utf16_head<endianness::BIG>(input, length));
}

simdutf_warn_unused size_t
implementation::convert_utf16le_to_utf8_with_replacement(
    const char16_t *input, size_t length, char *utf8_buffer) const noexcept {
  return utf16_to_utf8::convert_with_replacement_via(
      [](const char16_t *b, size_t l, char *o) {
        return convert_utf16_to_utf8_with_details<endianness::LITTLE>(b, l, o);
      },
      input, length, utf8_buffer);
}

simdutf_warn_unused size_t
implementation::convert_utf16be_to_utf8_with_replacement(
    const char16_t *input, size_t length, char *utf8_buffer) const noexcept {
  return utf16_to_utf8::convert_with_replacement_via(
      [](const char16_t *b, size_t l, char *o) {
        return convert_utf16_to_utf8_with_details<endianness::BIG>(b, l, o);
      },
      input, length, utf8_buffer);
}

#endif // SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_UTF16
#if SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_UTF32
simdutf_warn_unused size_t implementation::utf8_length_from_utf32(
    const char32_t *input, size_t length) const noexcept {
  return utf32::utf8_length_from_utf32(input, length);
}
#endif // SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_UTF32
#if SIMDUTF_FEATURE_UTF16 && SIMDUTF_FEATURE_UTF32
simdutf_really_inline size_t
utf16_length_from_utf32_unsplit(const char32_t *input, size_t length) noexcept {
  const char32_t *ptr = input;
  size_t count{0};
  const __m512i v_0000_ffff = _mm512_set1_epi32((uint32_t)0x0000ffff);

  if (length >= 16) {
    const char32_t *end = input + length - 16;

    while (ptr <= end) {
      __m512i utf32 = _mm512_loadu_si512((const __m512i *)ptr);
      ptr += 16;
      __mmask16 surrogates_bitmask =
          _mm512_cmpgt_epu32_mask(utf32, v_0000_ffff);

      count += 16 + count_ones(surrogates_bitmask);
    }
  }

  // fewer than 16 code points remain
  const size_t remaining_count = length - (ptr - input);
  if (remaining_count == 0) {
    return count;
  }
  const __mmask16 remaining =
      __mmask16(_bzhi_u32(0xFFFF, uint32_t(remaining_count)));
  const __m512i utf32 = _mm512_maskz_loadu_epi32(remaining, ptr);
  const __mmask16 surrogates_bitmask =
      _mm512_mask_cmpgt_epu32_mask(remaining, utf32, v_0000_ffff);
  return count + remaining_count + count_ones(surrogates_bitmask);
}

simdutf_warn_unused size_t implementation::utf16_length_from_utf32(
    const char32_t *input, size_t length) const noexcept {
  return aligned_split::sum<utf16_length_from_utf32_unsplit>(
      input, length, aligned_split::head(input, length));
}
#endif // SIMDUTF_FEATURE_UTF16 && SIMDUTF_FEATURE_UTF32

#if SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_UTF32
simdutf_warn_unused size_t implementation::utf32_length_from_utf8(
    const char *input, size_t length) const noexcept {
  return implementation::count_utf8(input, length);
}
#endif // SIMDUTF_FEATURE_UTF8 && SIMDUTF_FEATURE_UTF32

#if SIMDUTF_FEATURE_BASE64
simdutf_warn_unused result implementation::base64_to_binary(
    const char *input, size_t length, char *output, base64_options options,
    last_chunk_handling_options last_chunk_options) const noexcept {
  if (options & base64_default_or_url) {
    if (options == base64_options::base64_default_or_url_accept_garbage) {
      return compress_decode_base64<false, true, true>(
          output, input, length, options, last_chunk_options);
    } else {
      return compress_decode_base64<false, false, true>(
          output, input, length, options, last_chunk_options);
    }
  } else if (options & base64_url) {
    if (options == base64_options::base64_url_accept_garbage) {
      return compress_decode_base64<true, true, false>(
          output, input, length, options, last_chunk_options);
    } else {
      return compress_decode_base64<true, false, false>(
          output, input, length, options, last_chunk_options);
    }
  } else {
    if (options == base64_options::base64_default_accept_garbage) {
      return compress_decode_base64<false, true, false>(
          output, input, length, options, last_chunk_options);
    } else {
      return compress_decode_base64<false, false, false>(
          output, input, length, options, last_chunk_options);
    }
  }
}

simdutf_warn_unused full_result implementation::base64_to_binary_details(
    const char *input, size_t length, char *output, base64_options options,
    last_chunk_handling_options last_chunk_options) const noexcept {
  if (options & base64_default_or_url) {
    if (options == base64_options::base64_default_or_url_accept_garbage) {
      return compress_decode_base64<false, true, true>(
          output, input, length, options, last_chunk_options);
    } else {
      return compress_decode_base64<false, false, true>(
          output, input, length, options, last_chunk_options);
    }
  } else if (options & base64_url) {
    if (options == base64_options::base64_url_accept_garbage) {
      return compress_decode_base64<true, true, false>(
          output, input, length, options, last_chunk_options);
    } else {
      return compress_decode_base64<true, false, false>(
          output, input, length, options, last_chunk_options);
    }
  } else {
    if (options == base64_options::base64_default_accept_garbage) {
      return compress_decode_base64<false, true, false>(
          output, input, length, options, last_chunk_options);
    } else {
      return compress_decode_base64<false, false, false>(
          output, input, length, options, last_chunk_options);
    }
  }
}

simdutf_warn_unused result implementation::base64_to_binary(
    const char16_t *input, size_t length, char *output, base64_options options,
    last_chunk_handling_options last_chunk_options) const noexcept {
  if (options & base64_default_or_url) {
    if (options == base64_options::base64_default_or_url_accept_garbage) {
      return compress_decode_base64<false, true, true>(
          output, input, length, options, last_chunk_options);
    } else {
      return compress_decode_base64<false, false, true>(
          output, input, length, options, last_chunk_options);
    }
  } else if (options & base64_url) {
    if (options == base64_options::base64_url_accept_garbage) {
      return compress_decode_base64<true, true, false>(
          output, input, length, options, last_chunk_options);
    } else {
      return compress_decode_base64<true, false, false>(
          output, input, length, options, last_chunk_options);
    }
  } else {
    if (options == base64_options::base64_default_accept_garbage) {
      return compress_decode_base64<false, true, false>(
          output, input, length, options, last_chunk_options);
    } else {
      return compress_decode_base64<false, false, false>(
          output, input, length, options, last_chunk_options);
    }
  }
}

simdutf_warn_unused full_result implementation::base64_to_binary_details(
    const char16_t *input, size_t length, char *output, base64_options options,
    last_chunk_handling_options last_chunk_options) const noexcept {
  if (options & base64_default_or_url) {
    if (options == base64_options::base64_default_or_url_accept_garbage) {
      return compress_decode_base64<false, true, true>(
          output, input, length, options, last_chunk_options);
    } else {
      return compress_decode_base64<false, false, true>(
          output, input, length, options, last_chunk_options);
    }
  } else if (options & base64_url) {
    if (options == base64_options::base64_url_accept_garbage) {
      return compress_decode_base64<true, true, false>(
          output, input, length, options, last_chunk_options);
    } else {
      return compress_decode_base64<true, false, false>(
          output, input, length, options, last_chunk_options);
    }
  } else {
    if (options == base64_options::base64_default_accept_garbage) {
      return compress_decode_base64<false, true, false>(
          output, input, length, options, last_chunk_options);
    } else {
      return compress_decode_base64<false, false, false>(
          output, input, length, options, last_chunk_options);
    }
  }
}

size_t implementation::binary_to_base64(const char *input, size_t length,
                                        char *output,
                                        base64_options options) const noexcept {
  if (options & base64_url) {
    return encode_base64<true>(output, input, length, options);
  } else {
    return encode_base64<false>(output, input, length, options);
  }
}

size_t implementation::binary_to_base64_with_lines(
    const char *input, size_t length, char *output, size_t line_length,
    base64_options options) const noexcept {
  if (options & base64_url) {
    return encode_base64_impl<true, true>(output, input, length, options,
                                          line_length);
  } else {
    return encode_base64_impl<false, true>(output, input, length, options,
                                           line_length);
  }
}

const char *implementation::find(const char *start, const char *end,
                                 char character) const noexcept {
  return util_find(start, end, character);
}
const char16_t *implementation::find(const char16_t *start, const char16_t *end,
                                     char16_t character) const noexcept {
  return util_find(start, end, character);
}

simdutf_warn_unused size_t implementation::binary_length_from_base64(
    const char *input, size_t length) const noexcept {
  return icelake_binary_length_from_base64(input, length);
}

simdutf_warn_unused size_t implementation::binary_length_from_base64(
    const char16_t *input, size_t length) const noexcept {
  return icelake_binary_length_from_base64(input, length);
}
#endif // SIMDUTF_FEATURE_BASE64

} // namespace SIMDUTF_IMPLEMENTATION
} // namespace simdutf

#include "simdutf/icelake/end.h"
