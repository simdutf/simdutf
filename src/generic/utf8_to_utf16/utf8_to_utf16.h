namespace simdutf {
namespace SIMDUTF_IMPLEMENTATION {
namespace {
namespace utf8_to_utf16 {
using namespace simd;

// Leading bytes counted back from the end of the input for the dynamic
// safety margin: the least value proved in formal/safety_margins
// (Block12.lean). convert_1_2_byte_utf8_to_utf16_16 stores 8 code units for
// each 8 input bytes, which hold at least 4 leading bytes. The 12-byte loop
// needs at most 3.
constexpr size_t utf16_leading_bytes = 4;

// In valid UTF-8, a 3-byte or 4-byte character has two adjacent continuation
// bytes unless it starts at byte 62 (a lead at byte 63 is left for the next
// block). Invalid input is caught by the validation as usual.
simdutf_really_inline bool
is_1_2_byte_utf8_block(const char *in, uint64_t utf8_continuation_mask) {
  return (utf8_continuation_mask & (utf8_continuation_mask >> 1)) == 0 &&
         uint8_t(in[62]) < 0xe0;
}

// Converts a block with only 1-byte and 2-byte characters, 16 bytes at a
// time. Each chunk can write up to 8 code units past its output. A lead byte
// at position 63 is left for the next block, so blocks still start on a code
// point.
template <endianness endian>
simdutf_really_inline size_t convert_1_2_byte_utf8_block_to_utf16(
    const char *in, uint64_t utf8_leading_mask, char16_t *&utf16_output) {
  size_t consumed = 64;
  if (uint8_t(in[63]) >= 0xc0) {
    utf8_leading_mask &= ~(uint64_t(1) << 63);
    consumed = 63;
  }
  utf16_output += convert_1_2_byte_utf8_to_utf16_16<endian>(
      in, uint16_t(utf8_leading_mask), utf16_output);
  utf16_output += convert_1_2_byte_utf8_to_utf16_16<endian>(
      in + 16, uint16_t(utf8_leading_mask >> 16), utf16_output);
  utf16_output += convert_1_2_byte_utf8_to_utf16_16<endian>(
      in + 32, uint16_t(utf8_leading_mask >> 32), utf16_output);
  utf16_output += convert_1_2_byte_utf8_to_utf16_16<endian>(
      in + 48, uint16_t(utf8_leading_mask >> 48), utf16_output);
  return consumed;
}

simdutf_really_inline simd8<uint8_t>
check_special_cases(const simd8<uint8_t> input, const simd8<uint8_t> prev1) {
  // Bit 0 = Too Short (lead byte/ASCII followed by lead byte/ASCII)
  // Bit 1 = Too Long (ASCII followed by continuation)
  // Bit 2 = Overlong 3-byte
  // Bit 4 = Surrogate
  // Bit 5 = Overlong 2-byte
  // Bit 7 = Two Continuations
  constexpr const uint8_t TOO_SHORT = 1 << 0;  // 11______ 0_______
                                               // 11______ 11______
  constexpr const uint8_t TOO_LONG = 1 << 1;   // 0_______ 10______
  constexpr const uint8_t OVERLONG_3 = 1 << 2; // 11100000 100_____
  constexpr const uint8_t SURROGATE = 1 << 4;  // 11101101 101_____
  constexpr const uint8_t OVERLONG_2 = 1 << 5; // 1100000_ 10______
  constexpr const uint8_t TWO_CONTS = 1 << 7;  // 10______ 10______
  constexpr const uint8_t TOO_LARGE = 1 << 3;  // 11110100 1001____
                                               // 11110100 101_____
                                               // 11110101 1001____
                                               // 11110101 101_____
                                               // 1111011_ 1001____
                                               // 1111011_ 101_____
                                               // 11111___ 1001____
                                               // 11111___ 101_____
  constexpr const uint8_t TOO_LARGE_1000 = 1 << 6;
  // 11110101 1000____
  // 1111011_ 1000____
  // 11111___ 1000____
  constexpr const uint8_t OVERLONG_4 = 1 << 6; // 11110000 1000____

  const simd8<uint8_t> byte_1_high = prev1.shr<4>().lookup_16<uint8_t>(
      // 0_______ ________ <ASCII in byte 1>
      TOO_LONG, TOO_LONG, TOO_LONG, TOO_LONG, TOO_LONG, TOO_LONG, TOO_LONG,
      TOO_LONG,
      // 10______ ________ <continuation in byte 1>
      TWO_CONTS, TWO_CONTS, TWO_CONTS, TWO_CONTS,
      // 1100____ ________ <two byte lead in byte 1>
      TOO_SHORT | OVERLONG_2,
      // 1101____ ________ <two byte lead in byte 1>
      TOO_SHORT,
      // 1110____ ________ <three byte lead in byte 1>
      TOO_SHORT | OVERLONG_3 | SURROGATE,
      // 1111____ ________ <four+ byte lead in byte 1>
      TOO_SHORT | TOO_LARGE | TOO_LARGE_1000 | OVERLONG_4);
  constexpr const uint8_t CARRY =
      TOO_SHORT | TOO_LONG | TWO_CONTS; // These all have ____ in byte 1 .
  const simd8<uint8_t> byte_1_low =
      (prev1 & 0x0F)
          .lookup_16<uint8_t>(
              // ____0000 ________
              CARRY | OVERLONG_3 | OVERLONG_2 | OVERLONG_4,
              // ____0001 ________
              CARRY | OVERLONG_2,
              // ____001_ ________
              CARRY, CARRY,

              // ____0100 ________
              CARRY | TOO_LARGE,
              // ____0101 ________
              CARRY | TOO_LARGE | TOO_LARGE_1000,
              // ____011_ ________
              CARRY | TOO_LARGE | TOO_LARGE_1000,
              CARRY | TOO_LARGE | TOO_LARGE_1000,

              // ____1___ ________
              CARRY | TOO_LARGE | TOO_LARGE_1000,
              CARRY | TOO_LARGE | TOO_LARGE_1000,
              CARRY | TOO_LARGE | TOO_LARGE_1000,
              CARRY | TOO_LARGE | TOO_LARGE_1000,
              CARRY | TOO_LARGE | TOO_LARGE_1000,
              // ____1101 ________
              CARRY | TOO_LARGE | TOO_LARGE_1000 | SURROGATE,
              CARRY | TOO_LARGE | TOO_LARGE_1000,
              CARRY | TOO_LARGE | TOO_LARGE_1000);
  const simd8<uint8_t> byte_2_high = input.shr<4>().lookup_16<uint8_t>(
      // ________ 0_______ <ASCII in byte 2>
      TOO_SHORT, TOO_SHORT, TOO_SHORT, TOO_SHORT, TOO_SHORT, TOO_SHORT,
      TOO_SHORT, TOO_SHORT,

      // ________ 1000____
      TOO_LONG | OVERLONG_2 | TWO_CONTS | OVERLONG_3 | TOO_LARGE_1000 |
          OVERLONG_4,
      // ________ 1001____
      TOO_LONG | OVERLONG_2 | TWO_CONTS | OVERLONG_3 | TOO_LARGE,
      // ________ 101_____
      TOO_LONG | OVERLONG_2 | TWO_CONTS | SURROGATE | TOO_LARGE,
      TOO_LONG | OVERLONG_2 | TWO_CONTS | SURROGATE | TOO_LARGE,

      // ________ 11______
      TOO_SHORT, TOO_SHORT, TOO_SHORT, TOO_SHORT);
  return (byte_1_high & byte_1_low & byte_2_high);
}
simdutf_really_inline simd8<uint8_t>
check_multibyte_lengths(const simd8<uint8_t> input,
                        const simd8<uint8_t> prev_input,
                        const simd8<uint8_t> sc) {
  simd8<uint8_t> prev2 = input.prev<2>(prev_input);
  simd8<uint8_t> prev3 = input.prev<3>(prev_input);
  simd8<uint8_t> must23 =
      simd8<uint8_t>(must_be_2_3_continuation(prev2, prev3));
  simd8<uint8_t> must23_80 = must23 & uint8_t(0x80);
  return must23_80 ^ sc;
}

struct validating_transcoder {
  // If this is nonzero, there has been a UTF-8 error.
  simd8<uint8_t> error;

  validating_transcoder() : error(uint8_t(0)) {}
  //
  // Check whether the current bytes are valid UTF-8.
  //
  simdutf_really_inline void check_utf8_bytes(const simd8<uint8_t> input,
                                              const simd8<uint8_t> prev_input) {
    // Flip prev1...prev3 so we can easily determine if they are 2+, 3+ or 4+
    // lead bytes (2, 3, 4-byte leads become large positive numbers instead of
    // small negative numbers)
    simd8<uint8_t> prev1 = input.prev<1>(prev_input);
    simd8<uint8_t> sc = check_special_cases(input, prev1);
    this->error |= check_multibyte_lengths(input, prev_input, sc);
  }

  template <endianness endian>
  static simdutf_really_inline size_t convert_ascii_tail(const char *in,
                                                         size_t pos,
                                                         size_t size,
                                                         char16_t *output) {
    // A cheap test on the first bytes avoids any SIMD work for most non-ASCII
    // tails.
    if (size - pos >= 8) {
      uint64_t first_bytes;
      std::memcpy(&first_bytes, in + pos, 8);
      if (first_bytes & 0x8080808080808080) {
        return 0;
      }
    }
    const size_t start = pos;
    while (pos + 64 <= size) {
      simd8x64<int8_t> input(reinterpret_cast<const int8_t *>(in + pos));
      if (!input.is_ascii()) {
        return pos - start;
      }
      input.store_ascii_as_utf16<endian>(output + (pos - start));
      pos += 64;
    }
    if (pos == size || size < 64) {
      return pos - start;
    }
    simd8x64<int8_t> input(reinterpret_cast<const int8_t *>(in + size - 64));
    if (!input.is_ascii()) {
      return pos - start;
    }
    input.store_ascii_as_utf16<endian>(output + (pos - start) -
                                       (pos - (size - 64)));
    return size - start;
  }

  template <endianness endian>
  static simdutf_really_inline size_t convert_short_ends(
      const char *in, size_t size, uint32_t leading, char16_t *utf16_output) {
    const size_t count = count_ones(leading & 0xffff) +
                         count_ones((leading >> 16) >> (32 - size));
    if (size > 16) {
      convert_1_2_byte_utf8_to_utf16_16<endian, true, false>(
          in, uint16_t(leading), utf16_output);
    }
    const uint16_t last_leading = uint16_t(leading >> 16);
    convert_1_2_byte_utf8_to_utf16_16<endian, true, true>(
        in + size - 16, last_leading,
        utf16_output + count - count_ones(last_leading));
    return count;
  }

  template <endianness endian, bool validate, class vec = simd8<uint8_t>,
            class block = simd8x64<int8_t>>
  static simdutf_never_inline size_t
  convert_short_1_2_byte(const char *in, size_t size, char16_t *utf16_output) {
    constexpr size_t width = sizeof(vec);
    const uint8_t *input = reinterpret_cast<const uint8_t *>(in);
    if constexpr (validate) {
      if (input[size - 1] >= 0xc0) {
        return 0;
      }
    }
    if constexpr (width == 32) {
      if (size < 32) {
        const vec ends = vec::load_ends(input, size);
        const uint32_t leading = uint32_t(
            (simd8<int8_t>(ends) > simd8<int8_t>::splat(-65)).to_bitmask());
        if constexpr (validate) {
          const uint32_t leads =
              leading &
              uint32_t(
                  (simd8<int8_t>(ends) < simd8<int8_t>::splat(0)).to_bitmask());
          const uint32_t misplaced = ((leads << 1) ^ ~leading) & 0xfffeffff;
          const uint32_t overlong = uint32_t(
              ((ends & uint8_t(0xfe)) == vec::splat(0xc0)).to_bitmask());
          if (misplaced | overlong) {
            return 0;
          }
        }
        return convert_short_ends<endian>(in, size, leading, utf16_output);
      }
    }
    const vec first = vec::load(input);
    vec error = vec::splat(0);
    if constexpr (validate) {
      error = check_special_cases(first, first.template prev<1>(vec::splat(0)));
    }
    if (size <= 32) {
      uint32_t leading;
      if constexpr (width == 32) {
        leading = uint32_t(
            (simd8<int8_t>(first) > simd8<int8_t>::splat(-65)).to_bitmask());
      } else {
        const vec last = vec::load(input + size - 16);
        if constexpr (validate) {
          if (size > 16) {
            error |= check_special_cases(last, vec::load(input + size - 17));
          }
        }
        leading =
            uint32_t((simd8<int8_t>(first) > simd8<int8_t>::splat(-65))
                         .to_bitmask()) |
            (uint32_t(
                 (simd8<int8_t>(last) > simd8<int8_t>::splat(-65)).to_bitmask())
             << 16);
      }
      if constexpr (validate) {
        if (error.any_bits_set_anywhere()) {
          return 0;
        }
      }
      return convert_short_ends<endian>(in, size, leading, utf16_output);
    }
    uint64_t leading;
    if constexpr (width == 32) {
      const vec last = vec::load(input + size - 32);
      if constexpr (validate) {
        error |= check_special_cases(last, vec::load(input + size - 33));
      }
      leading = block(simd8<int8_t>(first), simd8<int8_t>(last)).lt(-65 + 1) ^
                ~uint64_t(0);
    } else {
      const vec second = vec::load(input + 16);
      const vec third = vec::load(input + size - 32);
      const vec last = vec::load(input + size - 16);
      if constexpr (validate) {
        error |= check_special_cases(second, vec::load(input + 15));
        error |= check_special_cases(third, vec::load(input + size - 33));
        error |= check_special_cases(last, vec::load(input + size - 17));
      }
      leading = block(simd8<int8_t>(first), simd8<int8_t>(second),
                      simd8<int8_t>(third), simd8<int8_t>(last))
                    .lt(-65 + 1) ^
                ~uint64_t(0);
    }
    if constexpr (validate) {
      if (error.any_bits_set_anywhere()) {
        return 0;
      }
    }
    const size_t first_half = count_ones(leading & 0xffffffff);
    const size_t count = first_half + count_ones(leading >> (96 - size));
    const size_t last_count = count_ones(leading >> 48);
    const size_t half_count = count_ones(leading >> 32);
    const size_t start_count =
        convert_1_2_byte_utf8_to_utf16_16<endian, true, false>(
            in, uint16_t(leading), utf16_output);
    convert_1_2_byte_utf8_to_utf16_16<endian, true, false>(
        in + 16, uint16_t(leading >> 16), utf16_output + start_count);
    convert_1_2_byte_utf8_to_utf16_16<endian, true, false>(
        in + size - 32, uint16_t(leading >> 32),
        utf16_output + count - half_count);
    convert_1_2_byte_utf8_to_utf16_16<endian, true, true>(
        in + size - 16, uint16_t(leading >> 48),
        utf16_output + count - last_count);
    return count;
  }

  template <endianness endian>
  static simdutf_really_inline size_t convert_short_vectorized(
      const char *in, size_t size, char16_t *utf16_output) {
    switch (utf8_short::classify(in, size)) {
    case utf8_short::kind::ascii:
      utf8_short::widen_ascii<endian>(in, size, utf16_output);
      return size;
    case utf8_short::kind::one_two_byte:
      return convert_short_1_2_byte<endian, true>(in, size, utf16_output);
    default:
      return 0;
    }
  }

  template <endianness endian>
  static simdutf_never_inline result convert_short_with_errors(
      const char *in, size_t size, char16_t *utf16_output) {
    const size_t howmany =
        convert_short_vectorized<endian>(in, size, utf16_output);
    if (howmany != 0) {
      return result(error_code::SUCCESS, howmany);
    }
    SIMDUTF_VZEROUPPER();
    return scalar::utf8_to_utf16::convert_with_errors<endian>(in, size,
                                                              utf16_output);
  }

  template <endianness endian>
  static simdutf_never_inline result tail_with_errors(size_t prior_bytes,
                                                      const char *in,
                                                      size_t size,
                                                      char16_t *utf16_output,
                                                      size_t written) {
    if (size < 64) {
      const size_t howmany =
          convert_short_vectorized<endian>(in, size, utf16_output);
      if (howmany != 0) {
        return result(error_code::SUCCESS, written + howmany);
      }
    }
    SIMDUTF_VZEROUPPER();
    result res = scalar::utf8_to_utf16::rewind_and_convert_with_errors<endian>(
        prior_bytes, in, size, utf16_output);
    res.count += res.error ? prior_bytes : written;
    return res;
  }

  template <endianness endian, bool validate = true>
  static simdutf_never_inline size_t convert_short(const char *in, size_t size,
                                                   char16_t *utf16_output) {
    switch (utf8_short::classify(in, size)) {
    case utf8_short::kind::ascii:
      utf8_short::widen_ascii<endian>(in, size, utf16_output);
      return size;
    case utf8_short::kind::one_two_byte:
      return convert_short_1_2_byte<endian, validate>(in, size, utf16_output);
    default:
      SIMDUTF_VZEROUPPER();
      if constexpr (validate) {
        return scalar::utf8_to_utf16::convert<endian>(in, size, utf16_output);
      } else {
        return scalar::utf8_to_utf16::convert_valid<endian>(in, size,
                                                            utf16_output);
      }
    }
  }

  template <endianness endian>
  simdutf_really_inline size_t convert(const char *in, size_t size,
                                       char16_t *utf16_output) {
    if (size < 8) {
      return scalar::utf8_to_utf16::convert<endian>(in, size, utf16_output);
    }
    if (size < 64) {
      return convert_short<endian>(in, size, utf16_output);
    }
    size_t pos = 0;
    char16_t *start{utf16_output};
    // In the worst case, we have the haswell kernel which can cause an overflow
    // of 8 bytes when calling convert_masked_utf8_to_utf16. If you skip the
    // last 16 bytes, and if the data is valid, then it is entirely safe because
    // 16 UTF-8 bytes generate much more than 8 bytes. However, you cannot
    // generally assume that you have valid UTF-8 input, so we are going to go
    // back from the end counting utf16_leading_bytes leading bytes, the margin
    // proved in formal/safety_margins.
    size_t leading_byte = 0;
    size_t margin = size;
    for (; margin > 0 && leading_byte < utf16_leading_bytes; margin--) {
      leading_byte += (int8_t(in[margin - 1]) > -65);
    }
    // If the input is long enough, then margin is the position of the
    // utf16_leading_bytes-th last leading byte.
    const size_t safety_margin = size - margin + 1; // to avoid overruns!
    while (pos + 64 + safety_margin <= size) {
      simd8x64<int8_t> input(reinterpret_cast<const int8_t *>(in + pos));
      if (input.is_ascii()) {
        input.store_ascii_as_utf16<endian>(utf16_output);
        utf16_output += 64;
        pos += 64;
        if ((pos & 1023) < 64 && errors()) {
          return 0;
        }
      } else {
        // you might think that a for-loop would work, but under Visual Studio,
        // it is not good enough.
        static_assert(
            (simd8x64<uint8_t>::NUM_CHUNKS == 2) ||
                (simd8x64<uint8_t>::NUM_CHUNKS == 4),
            "We support either two or four chunks per 64-byte block.");
        auto zero = simd8<uint8_t>{uint8_t(0)};
        if constexpr (simd8x64<uint8_t>::NUM_CHUNKS == 2) {
          this->check_utf8_bytes(input.chunks[0], zero);
          this->check_utf8_bytes(input.chunks[1], input.chunks[0]);
        } else if constexpr (simd8x64<uint8_t>::NUM_CHUNKS == 4) {
          this->check_utf8_bytes(input.chunks[0], zero);
          this->check_utf8_bytes(input.chunks[1], input.chunks[0]);
          this->check_utf8_bytes(input.chunks[2], input.chunks[1]);
          this->check_utf8_bytes(input.chunks[3], input.chunks[2]);
        }
        uint64_t utf8_continuation_mask = input.lt(-65 + 1);
        if ((utf8_continuation_mask & 1) || ((pos & 1023) < 64 && errors())) {
          return 0; // error
        }
        uint64_t utf8_leading_mask = ~utf8_continuation_mask;
        if (is_1_2_byte_utf8_block(in + pos, utf8_continuation_mask)) {
          pos += convert_1_2_byte_utf8_block_to_utf16<endian>(
              in + pos, utf8_leading_mask, utf16_output);
          continue;
        }
        uint64_t utf8_end_of_code_point_mask = utf8_leading_mask >> 1;
        // We process in blocks of up to 12 bytes except possibly
        // for fast paths which may process up to 16 bytes. For the
        // slow path to work, we should have at least 12 input bytes left.
        size_t max_starting_point = (pos + 64) - 12;
        // Next loop is going to run at least five times.
        while (pos < max_starting_point) {
          // Performance note: our ability to compute 'consumed' and
          // then shift and recompute is critical. If there is a
          // latency of, say, 4 cycles on getting 'consumed', then
          // the inner loop might have a total latency of about 6 cycles.
          // Yet we process between 6 to 12 inputs bytes, thus we get
          // a speed limit between 1 cycle/byte and 0.5 cycle/byte
          // for this section of the code. Hence, there is a limit
          // to how much we can further increase this latency before
          // it seriously harms performance.
          size_t consumed = convert_masked_utf8_to_utf16<endian>(
              in + pos, utf8_end_of_code_point_mask, utf16_output);
          pos += consumed;
          utf8_end_of_code_point_mask >>= consumed;
        }
        // At this point there may remain between 0 and 12 bytes in the
        // 64-byte block. These bytes will be processed again. So we have an
        // 80% efficiency (in the worst case). In practice we expect an
        // 85% to 90% efficiency.
      }
    }
    if (errors()) {
      return 0;
    }
    const size_t ascii =
        convert_ascii_tail<endian>(in, pos, size, utf16_output);
    pos += ascii;
    utf16_output += ascii;
    if (pos == size) {
      return utf16_output - start;
    }
    if (size - pos < 64) {
      const size_t howmany =
          convert_short<endian>(in + pos, size - pos, utf16_output);
      if (howmany == 0) {
        return 0;
      }
      return utf16_output + howmany - start;
    }
    SIMDUTF_VZEROUPPER();
    size_t howmany = scalar::utf8_to_utf16::convert<endian>(
        in + pos, size - pos, utf16_output);
    if (howmany == 0) {
      return 0;
    }
    return utf16_output + howmany - start;
  }

  template <endianness endian>
  simdutf_really_inline result convert_with_errors(const char *in, size_t size,
                                                   char16_t *utf16_output) {
    if (size < 8) {
      return scalar::utf8_to_utf16::convert_with_errors<endian>(in, size,
                                                                utf16_output);
    }
    if (size < 64) {
      return convert_short_with_errors<endian>(in, size, utf16_output);
    }
    size_t pos = 0;
    char16_t *start{utf16_output};
    // In the worst case, we have the haswell kernel which can cause an overflow
    // of 8 bytes when calling convert_masked_utf8_to_utf16. If you skip the
    // last 16 bytes, and if the data is valid, then it is entirely safe because
    // 16 UTF-8 bytes generate much more than 8 bytes. However, you cannot
    // generally assume that you have valid UTF-8 input, so we are going to go
    // back from the end counting utf16_leading_bytes leading bytes, the margin
    // proved in formal/safety_margins.
    size_t leading_byte = 0;
    size_t margin = size;
    for (; margin > 0 && leading_byte < utf16_leading_bytes; margin--) {
      leading_byte += (int8_t(in[margin - 1]) > -65);
    }
    // If the input is long enough, then margin is the position of the
    // utf16_leading_bytes-th last leading byte.
    const size_t safety_margin = size - margin + 1; // to avoid overruns!
    while (pos + 64 + safety_margin <= size) {
      simd8x64<int8_t> input(reinterpret_cast<const int8_t *>(in + pos));
      if (input.is_ascii()) {
        input.store_ascii_as_utf16<endian>(utf16_output);
        utf16_output += 64;
        pos += 64;
      } else {
        // you might think that a for-loop would work, but under Visual Studio,
        // it is not good enough.
        static_assert(
            (simd8x64<uint8_t>::NUM_CHUNKS == 2) ||
                (simd8x64<uint8_t>::NUM_CHUNKS == 4),
            "We support either two or four chunks per 64-byte block.");
        auto zero = simd8<uint8_t>{uint8_t(0)};
        if constexpr (simd8x64<uint8_t>::NUM_CHUNKS == 2) {
          this->check_utf8_bytes(input.chunks[0], zero);
          this->check_utf8_bytes(input.chunks[1], input.chunks[0]);
        } else if constexpr (simd8x64<uint8_t>::NUM_CHUNKS == 4) {
          this->check_utf8_bytes(input.chunks[0], zero);
          this->check_utf8_bytes(input.chunks[1], input.chunks[0]);
          this->check_utf8_bytes(input.chunks[2], input.chunks[1]);
          this->check_utf8_bytes(input.chunks[3], input.chunks[2]);
        }
        uint64_t utf8_continuation_mask = input.lt(-65 + 1);
        if (errors() || (utf8_continuation_mask & 1)) {
          // rewind_and_convert_with_errors will seek a potential error from
          // in+pos onward, with the ability to go back up to pos bytes, and
          // read size-pos bytes forward.
          SIMDUTF_VZEROUPPER();
          result res =
              scalar::utf8_to_utf16::rewind_and_convert_with_errors<endian>(
                  pos, in + pos, size - pos, utf16_output);
          res.count += pos;
          return res;
        }
        uint64_t utf8_leading_mask = ~utf8_continuation_mask;
        if (is_1_2_byte_utf8_block(in + pos, utf8_continuation_mask)) {
          pos += convert_1_2_byte_utf8_block_to_utf16<endian>(
              in + pos, utf8_leading_mask, utf16_output);
          continue;
        }
        uint64_t utf8_end_of_code_point_mask = utf8_leading_mask >> 1;
        // We process in blocks of up to 12 bytes except possibly
        // for fast paths which may process up to 16 bytes. For the
        // slow path to work, we should have at least 12 input bytes left.
        size_t max_starting_point = (pos + 64) - 12;
        // Next loop is going to run at least five times.
        while (pos < max_starting_point) {
          // Performance note: our ability to compute 'consumed' and
          // then shift and recompute is critical. If there is a
          // latency of, say, 4 cycles on getting 'consumed', then
          // the inner loop might have a total latency of about 6 cycles.
          // Yet we process between 6 to 12 inputs bytes, thus we get
          // a speed limit between 1 cycle/byte and 0.5 cycle/byte
          // for this section of the code. Hence, there is a limit
          // to how much we can further increase this latency before
          // it seriously harms performance.
          size_t consumed = convert_masked_utf8_to_utf16<endian>(
              in + pos, utf8_end_of_code_point_mask, utf16_output);
          pos += consumed;
          utf8_end_of_code_point_mask >>= consumed;
        }
        // At this point there may remain between 0 and 12 bytes in the
        // 64-byte block. These bytes will be processed again. So we have an
        // 80% efficiency (in the worst case). In practice we expect an
        // 85% to 90% efficiency.
      }
    }
    const size_t ascii =
        convert_ascii_tail<endian>(in, pos, size, utf16_output);
    pos += ascii;
    utf16_output += ascii;
    if (pos == size) {
      return result(error_code::SUCCESS, utf16_output - start);
    }
    // rewind_and_convert_with_errors will seek a potential error from in+pos
    // onward, with the ability to go back up to pos bytes, and read size-pos
    // bytes forward.
    SIMDUTF_VZEROUPPER();
    return tail_with_errors<endian>(pos, in + pos, size - pos, utf16_output,
                                    utf16_output - start);
  }

  simdutf_really_inline bool errors() const {
    return this->error.any_bits_set_anywhere();
  }

}; // struct utf8_checker
} // namespace utf8_to_utf16
} // unnamed namespace
} // namespace SIMDUTF_IMPLEMENTATION
} // namespace simdutf
