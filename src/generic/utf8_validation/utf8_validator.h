namespace simdutf {
namespace SIMDUTF_IMPLEMENTATION {
namespace {
namespace utf8_validation {

// Checks the bytes from idx on, after the last full block. When the bytes
// before the window (the last 64 bytes of the input) fill a register, the
// window is checked in place: the bytes that the last full block already
// checked are checked again with the same preceding bytes, so they give the
// same result. An ASCII tail cannot start or finish a multibyte character, so
// it only needs check_eof(), which reports a character that the last full
// block left incomplete. Shorter inputs copy the tail to the stack.
template <class checker>
simdutf_really_inline void check_remainder(checker &c, const uint8_t *input,
                                           size_t length, size_t idx) {
  constexpr size_t block = sizeof(simd::simd8x64<uint8_t>);
  constexpr size_t width = sizeof(simd::simd8<uint8_t>);
  static_assert(block == 8 * sizeof(uint64_t), "one mask bit per byte");
  if (length >= block + width) {
    // The window starts at or before idx: buf_block_reader leaves 1 to 64
    // bytes, so 0 <= idx - start < 64.
    const size_t start = length - block;
    const simd::simd8x64<uint8_t> in(input + start);
    // Bit i is set if byte start + i is not ASCII, so the bytes from idx on
    // are the top length - idx bits. is_ascii() goes first because GCC, up
    // to at least GCC 17, builds gteq_unsigned(0x80) from min and compare
    // instead of one movemask, which costs ASCII tails about 0.5 ns.
    if (!in.is_ascii() && (in.gteq_unsigned(0x80) >> (idx - start)) != 0) {
      c.check_overlapping_input(in,
                                simd::simd8<uint8_t>(input + start - width));
    }
  } else if (idx != length) {
    // Only an empty input leaves no bytes. Its pointer may be null, and
    // memcpy from a null pointer is undefined.
    uint8_t buffer[block]{};
    std::memcpy(buffer, input + idx, length - idx);
    c.check_next_input(simd::simd8x64<uint8_t>(buffer));
  }
  c.check_eof();
}

simdutf_really_inline void copy_short(uint8_t *dst, const uint8_t *src,
                                      size_t n) {
  constexpr size_t width = sizeof(simd::simd8<uint8_t>);
  if (n >= width) {
    simd::simd8<uint8_t>(src).store(dst);
    simd::simd8<uint8_t>(src + n - width).store(dst + n - width);
  } else if (n >= 16) {
    std::memcpy(dst, src, 16);
    std::memcpy(dst + n - 16, src + n - 16, 16);
  } else if (n >= 8) {
    std::memcpy(dst, src, 8);
    std::memcpy(dst + n - 8, src + n - 8, 8);
  } else if (n >= 4) {
    std::memcpy(dst, src, 4);
    std::memcpy(dst + n - 4, src + n - 4, 4);
  } else {
    dst[0] = src[0];
    dst[n / 2] = src[n / 2];
    dst[n - 1] = src[n - 1];
  }
}

// Short inputs after rogue-unit by Yagiz Nizipli (@anonrig):
// https://github.com/anonrig/rogue-unit
template <class checker>
simdutf_never_inline bool validate_short(const uint8_t *input, size_t length) {
  using vec = simd::simd8<uint8_t>;
  constexpr size_t width = sizeof(vec);
  auto load64 = [](const uint8_t *p) {
    uint64_t v;
    std::memcpy(&v, p, sizeof(v));
    return v;
  };
  auto load32 = [](const uint8_t *p) {
    uint32_t v;
    std::memcpy(&v, p, sizeof(v));
    return v;
  };
  // Return only when every byte was part of a load. On a 32-byte kernel,
  // lengths 17-31 used to take the 8-byte branch: the first and last eight
  // bytes leave a gap, so a non-ASCII byte there was accepted.
  if (length >= width) {
    vec any = vec(input + length - width);
    for (size_t i = 0; i + width < length; i += width) {
      any |= vec(input + i);
    }
    if (any.is_ascii()) {
      return true;
    }
  } else if (length >= 16) {
    // Two overlapping 16-byte loads cover 16 to 32 bytes.
    if (length <= 32) {
      uint64_t any = load64(input) | load64(input + 8) |
                     load64(input + length - 16) | load64(input + length - 8);
      if ((any & 0x8080808080808080) == 0) {
        return true;
      }
    }
  } else if (length >= 8) {
    uint64_t any = load64(input) | load64(input + length - 8);
    if ((any & 0x8080808080808080) == 0) {
      return true;
    }
  } else if (length >= 4) {
    uint32_t any = load32(input) | load32(input + length - 4);
    if ((any & 0x80808080) == 0) {
      return true;
    }
  } else if (((input[0] | input[length / 2] | input[length - 1]) & 0x80) == 0) {
    return true;
  }
  checker c{};
  if (length >= 2 * width) {
    c.check_utf8_bytes(vec(input), vec::splat(0));
    for (size_t i = width; i + width < length; i += width) {
      c.check_utf8_bytes(vec(input + i), vec(input + i - width));
    }
    const vec last(input + length - width);
    c.check_utf8_bytes(last, vec(input + length - 2 * width));
    c.prev_incomplete = is_incomplete(last);
  } else if (length >= width && length + 3 <= 2 * width) {
    static const uint8_t after_first[64] = {
        0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,
        0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,
        0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0xff,
        0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
        0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
        0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    c.check_utf8_bytes(vec(input), vec::splat(0));
    checker tail{};
    const vec last(input + length - width);
    tail.check_utf8_bytes(last, vec::splat(0));
    // 32 - 2 * width is negative on a 32-byte kernel. Adding that to the
    // pointer walks off the front of the table; fold it into the index.
    const size_t mask_index = 32 + length - 2 * width;
    c.error |= tail.error & vec(after_first + mask_index);
    c.prev_incomplete = is_incomplete(last);
  } else {
    uint8_t buffer[2 * width]{};
    copy_short(buffer, input, length);
    const vec first(buffer);
    const vec second(buffer + width);
    c.check_utf8_bytes(first, vec::splat(0));
    c.check_utf8_bytes(second, first);
    c.prev_incomplete = is_incomplete(second);
  }
  c.check_eof();
  return !c.errors();
}

/**
 * Validates that the string is actual UTF-8.
 */
template <class checker>
bool generic_validate_utf8(const uint8_t *input, size_t length) {
  constexpr size_t block = sizeof(simd::simd8x64<uint8_t>);
  if (simdutf_unlikely(length < block)) {
    return length == 0 || validate_short<checker>(input, length);
  }
  checker c{};
  buf_block_reader<64> reader(input, length);
  size_t next_check = 1024;
  while (reader.has_full_block()) {
    if (is_ascii(simd::simd8x64<uint8_t>(reader.full_block()))) {
      c.check_ascii_input();
      reader.advance();
      while (reader.has_full_block()) {
        if (!is_ascii(simd::simd8x64<uint8_t>(reader.full_block()))) {
          goto non_ascii;
        }
        reader.advance();
        while (reader.block_index() + 128 < length) {
          simd::simd8x64<uint8_t> pair(reader.full_block());
          pair |= simd::simd8x64<uint8_t>(reader.full_block() + 64);
          if (!is_ascii(pair)) {
            break;
          }
          reader.advance();
          reader.advance();
        }
      }
      break;
    }
  non_ascii:
    c.check_non_ascii_input(simd::simd8x64<uint8_t>(reader.full_block()));
    if (simdutf_unlikely(reader.block_index() >= next_check)) {
      if (c.errors()) {
        return false;
      }
      next_check = reader.block_index() + 1024;
    }
    reader.advance();
  }
  check_remainder(c, input, length, reader.block_index());
  return !c.errors();
}

bool generic_validate_utf8(const char *input, size_t length) {
  return generic_validate_utf8<utf8_checker>(
      reinterpret_cast<const uint8_t *>(input), length);
}

#if SIMDUTF_FEATURE_UTF8
/**
 * Validates that the string is actual UTF-8 and stops on errors.
 */
template <class checker>
result generic_validate_utf8_with_errors(const uint8_t *input, size_t length) {
  constexpr size_t block = sizeof(simd::simd8x64<uint8_t>);
  if (simdutf_unlikely(length < block)) {
    if (length == 0 || validate_short<checker>(input, length)) {
      return result(error_code::SUCCESS, length);
    }
    SIMDUTF_VZEROUPPER();
    return scalar::utf8::validate_with_errors(
        reinterpret_cast<const char *>(input), length);
  }
  checker c{};
  buf_block_reader<64> reader(input, length);
  size_t count{0};
  while (reader.has_full_block()) {
    simd::simd8x64<uint8_t> in(reader.full_block());
    c.check_next_input(in);
    if (c.errors()) {
      if (count != 0) {
        count--;
      } // Sometimes the error is only detected in the next chunk
      SIMDUTF_VZEROUPPER();
      result res = scalar::utf8::rewind_and_validate_with_errors(
          reinterpret_cast<const char *>(input),
          reinterpret_cast<const char *>(input + count), length - count);
      res.count += count;
      return res;
    }
    reader.advance();
    count += 64;
  }
  check_remainder(c, input, length, reader.block_index());
  if (c.errors()) {
    if (count != 0) {
      count--;
    } // Sometimes the error is only detected in the next chunk
    SIMDUTF_VZEROUPPER();
    result res = scalar::utf8::rewind_and_validate_with_errors(
        reinterpret_cast<const char *>(input),
        reinterpret_cast<const char *>(input) + count, length - count);
    res.count += count;
    return res;
  } else {
    return result(error_code::SUCCESS, length);
  }
}

result generic_validate_utf8_with_errors(const char *input, size_t length) {
  return generic_validate_utf8_with_errors<utf8_checker>(
      reinterpret_cast<const uint8_t *>(input), length);
}

/**
 * Validates that the string is actual UTF-8 and stops on errors.
 * Tracks the amount of continuation and 4-byte leads.
 */
template <class checker>
utf8_result generic_validate_utf8_with_counts(const uint8_t *input,
                                              size_t length) {
  checker c{};
  buf_block_reader<64> reader(input, length);
  size_t count{0};
  while (reader.has_full_block()) {
    simd::simd8x64<uint8_t> in(reader.full_block());
    block_counts last_counts = c.check_next_input_with_counts(in);
    if (c.errors()) {
      SIMDUTF_VZEROUPPER();
      utf8_result res = scalar::utf8::rewind_and_validate_with_counts(
          reinterpret_cast<const char *>(input),
          reinterpret_cast<const char *>(input + count), length - count);
      res.input_count += count;
      res.continuation_count +=
          c.continuation_count() - last_counts.continuations;
      res.four_byte_count += c.four_byte_count() - last_counts.four_byte;
      return res;
    }
    reader.advance();
    count += 64;
  }
  uint8_t block[64]{};
  reader.get_remainder(block);
  simd::simd8x64<uint8_t> in(block);
  block_counts last_counts = c.check_next_input_with_counts(in);
  reader.advance();
  c.check_eof();
  if (c.errors()) {
    SIMDUTF_VZEROUPPER();
    utf8_result res = scalar::utf8::rewind_and_validate_with_counts(
        reinterpret_cast<const char *>(input),
        reinterpret_cast<const char *>(input) + count, length - count);
    res.input_count += count;
    res.continuation_count +=
        c.continuation_count() - last_counts.continuations;
    res.four_byte_count += c.four_byte_count() - last_counts.four_byte;
    return res;
  } else {
    return utf8_result(error_code::SUCCESS, length, c.continuation_count(),
                       c.four_byte_count());
  }
}

simdutf_unused simdutf_really_inline utf8_result
generic_validate_utf8_with_counts(const char *input, size_t length) {
  return generic_validate_utf8_with_counts<utf8_segmenter>(
      reinterpret_cast<const uint8_t *>(input), length);
}
#endif // SIMDUTF_FEATURE_UTF8

} // namespace utf8_validation
} // unnamed namespace
} // namespace SIMDUTF_IMPLEMENTATION
} // namespace simdutf
