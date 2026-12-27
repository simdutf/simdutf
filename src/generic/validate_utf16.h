namespace simdutf {
namespace SIMDUTF_IMPLEMENTATION {
namespace {
namespace utf16 {
/*
    UTF-16 validation
    --------------------------------------------------

    In UTF-16 code units in range 0xD800 to 0xDFFF have special meaning.

    In a vectorized algorithm we want to examine the most significant
    nibble in order to select a fast path. If none of highest nibbles
    are 0xD (13), than we are sure that UTF-16 chunk in a vector
    register is valid.

    Let us analyze what we need to check if the nibble is 0xD. The
    value of the preceding nibble determines what we have:

    0xd000 .. 0xd7ff - a valid word
    0xd800 .. 0xdbff - low surrogate
    0xdc00 .. 0xdfff - high surrogate

    Other constraints we have to consider:
    - there must not be two consecutive low surrogates (0xd800 .. 0xdbff)
    - there must not be two consecutive high surrogates (0xdc00 .. 0xdfff)
    - there must not be sole low surrogate nor high surrogate

    We are going to build three bitmasks based on the 3rd nibble:
    - V = valid word,
    - L = low surrogate (0xd800 .. 0xdbff)
    - H = high surrogate (0xdc00 .. 0xdfff)

      0   1   2   3   4   5   6   7    <--- word index
    [ V | L | H | L | H | V | V | L ]
      1   0   0   0   0   1   1   0     - V = valid masks
      0   1   0   1   0   0   0   1     - L = low surrogate
      0   0   1   0   1   0   0   0     - H high surrogate


      1   0   0   0   0   1   1   0   V = valid masks
      0   1   0   1   0   0   0   0   a = L & (H >> 1)
      0   0   1   0   1   0   0   0   b = a << 1
      1   1   1   1   1   1   1   0   c = V | a | b
                                  ^
                                  the last bit can be zero, we just consume 7
   code units and recheck this word in the next iteration
*/

template <endianness big_endian>
simdutf_really_inline uint64_t match_in_four(uint64_t w, uint16_t mask,
                                             uint16_t value) {
  constexpr unsigned shift = match_system(big_endian) ? 0 : 8;
  constexpr uint64_t ones = 0x0001000100010001;
  const uint64_t x = (w & (ones * (mask >> shift))) ^ (ones * (value >> shift));
  return (x - ones) & ~x & (ones * 0x8000);
}

template <endianness big_endian>
simdutf_really_inline uint64_t unpaired_in_four(uint64_t w, uint64_t &carry) {
  const uint64_t first = match_in_four<big_endian>(w, 0xfc00, 0xd800);
  const uint64_t second = match_in_four<big_endian>(w, 0xfc00, 0xdc00);
  const uint64_t errors = ((first << 16) | carry) ^ second;
  carry = first >> 48;
  return errors;
}

simdutf_really_inline uint64_t load_four(const char16_t *p) {
  uint64_t w;
  std::memcpy(&w, p, sizeof(w));
  if (match_system(endianness::BIG)) {
    w = (w >> 32) | (w << 32);
    w = ((w >> 16) & 0x0000ffff0000ffff) | ((w & 0x0000ffff0000ffff) << 16);
  }
  return w;
}

template <endianness big_endian>
simdutf_really_inline bool validate_utf16_words(const char16_t *input,
                                                size_t size) {
  uint64_t carry = 0;
  if (size < 4) {
    const uint64_t w = uint64_t(input[0]) |
                       (uint64_t(input[size / 2]) << (16 * (size / 2))) |
                       (uint64_t(input[size - 1]) << (16 * (size - 1)));
    return match_in_four<big_endian>(w, 0xf800, 0xd800) == 0 ||
           unpaired_in_four<big_endian>(w, carry) == 0;
  }
  const uint64_t a = load_four(input);
  const uint64_t d = load_four(input + size - 4);
  const uint64_t ends = match_in_four<big_endian>(a, 0xf800, 0xd800) |
                        match_in_four<big_endian>(d, 0xf800, 0xd800);
  constexpr uint64_t seen = 0x8000;
  if (size < 8) {
    if (ends == 0) {
      return true;
    }
    uint64_t errors = unpaired_in_four<big_endian>(a, carry);
    carry = 0;
    const uint64_t last = unpaired_in_four<big_endian>(d, carry);
    errors |= last & ~seen;
    return (errors | carry) == 0;
  }
  const uint64_t b = load_four(input + 4);
  const uint64_t c = load_four(input + size - 8);
  if ((ends | match_in_four<big_endian>(b, 0xf800, 0xd800) |
       match_in_four<big_endian>(c, 0xf800, 0xd800)) == 0) {
    return true;
  }
  uint64_t errors = unpaired_in_four<big_endian>(a, carry);
  errors |= unpaired_in_four<big_endian>(b, carry);
  carry = 0;
  errors |= unpaired_in_four<big_endian>(c, carry) & ~seen;
  errors |= unpaired_in_four<big_endian>(d, carry);
  return (errors | carry) == 0;
}

template <endianness big_endian>
simdutf_really_inline simd8<uint8_t> high_bytes_at(const char16_t *p,
                                                   const char16_t *q) {
  return utf16_gather_high_bytes<big_endian>(simd16<uint16_t>(p),
                                             simd16<uint16_t>(q));
}

simdutf_really_inline simd8<bool>
match_high_bytes(const simd8<uint8_t> high_bytes, uint8_t mask, uint8_t value) {
  return (high_bytes & simd8<uint8_t>::splat(mask)) ==
         simd8<uint8_t>::splat(value);
}

simdutf_really_inline uint64_t
unpaired_surrogates(const simd8<uint8_t> high_bytes) {
  const uint64_t first =
      uint32_t(match_high_bytes(high_bytes, 0xfc, 0xd8).to_bitmask());
  const uint64_t second =
      uint32_t(match_high_bytes(high_bytes, 0xfc, 0xdc).to_bitmask());
  return (first << 1) ^ second;
}

template <endianness big_endian>
simdutf_really_inline bool validate_utf16_short(const char16_t *input,
                                                size_t size) {
  constexpr size_t N = simd16<uint16_t>::SIZE;
  const char16_t *const end = input + size;
  if (size < N / 2) {
    return validate_utf16_words<big_endian>(input, size);
  }
  if (size < N) {
    const auto in = high_bytes_at<big_endian>(input, end - N / 2);
    if (match_high_bytes(in, 0xf8, 0xd8).to_bitmask() == 0) {
      return true;
    }
    return (unpaired_surrogates(in) & ~(uint64_t(1) << (N / 2))) == 0;
  }
  const auto first = high_bytes_at<big_endian>(input, input + N / 2);
  const auto last = high_bytes_at<big_endian>(end - N, end - N / 2);
  const auto surrogates =
      match_high_bytes(first, 0xf8, 0xd8) | match_high_bytes(last, 0xf8, 0xd8);
  if (surrogates.to_bitmask() == 0) {
    return true;
  }
  constexpr uint64_t in_block = (uint64_t(1) << N) - 1;
  return ((unpaired_surrogates(first) & in_block) |
          (unpaired_surrogates(last) & ~uint64_t(1))) == 0;
}

template <endianness big_endian>
const result validate_utf16_with_errors(const char16_t *input, size_t size) {
  if (simdutf_unlikely(size == 0)) {
    return result(error_code::SUCCESS, 0);
  }

  // Each iteration gathers the high bytes of two registers into one byte
  // register: N code units, one mask bit each.
  constexpr size_t N = simd16<uint16_t>::SIZE;
  static_assert(N == 16 || N == 32, "one mask bit per code unit");
  using mask_t = std::conditional_t<N == 32, uint32_t, uint16_t>;
  constexpr mask_t all = mask_t(~mask_t(0));

  if (size < 2 * N) {
    if (validate_utf16_short<big_endian>(input, size)) {
      return result(error_code::SUCCESS, size);
    }
    if (size < N) {
      return result(error_code::SUCCESS, 0);
    }
  }

  const char16_t *start = input;
  const char16_t *end = input + size;

  const auto v_d8 = simd8<uint8_t>::splat(0xd8);
  const auto v_f8 = simd8<uint8_t>::splat(0xf8);
  const auto v_fc = simd8<uint8_t>::splat(0xfc);
  const auto v_dc = simd8<uint8_t>::splat(0xdc);

  while (input + N <= end) {
    // 0. Load data: since the validation takes into account only higher
    //    byte of each word, we compress the two vectors into one which
    //    consists only the higher bytes.
    auto in0 = simd16<uint16_t>(input);
    auto in1 = simd16<uint16_t>(input + N / 2);

    // Function `utf16_gather_high_bytes` consumes two vectors of UTF-16
    // and yields a single vector having only higher bytes of characters.
    const auto in = utf16_gather_high_bytes<big_endian>(in0, in1);

    // 1. Check whether we have any 0xD800..DFFF word (0b1101'1xxx'yyyy'yyyy).
    const auto surrogates_wordmask = (in & v_f8) == v_d8;
    const mask_t surrogates_bitmask =
        static_cast<mask_t>(surrogates_wordmask.to_bitmask());
    if (surrogates_bitmask == 0) {
      input += N;
    } else {
      // 2. We have some surrogates that have to be distinguished:
      //    - low  surrogates: 0b1101'10xx'yyyy'yyyy (0xD800..0xDBFF)
      //    - high surrogates: 0b1101'11xx'yyyy'yyyy (0xDC00..0xDFFF)
      //
      //    Fact: high surrogate has 11th bit set (3rd bit in the higher byte)

      // V - non-surrogate code units
      //     V = not surrogates_wordmask
      const mask_t V = static_cast<mask_t>(~surrogates_bitmask);

      // H - word-mask for high surrogates: the six highest bits are 0b1101'11
      const auto vH = (in & v_fc) == v_dc;
      const mask_t H = static_cast<mask_t>(vH.to_bitmask());

      // L - word mask for low surrogates
      //     L = not H and surrogates_wordmask
      const mask_t L = static_cast<mask_t>(~H & surrogates_bitmask);

      const mask_t a = static_cast<mask_t>(
          L & (H >> 1)); // A low surrogate must be followed by high one.
                         // (A low surrogate placed in the 7th register's word
                         // is an exception we handle.)
      const mask_t b = static_cast<mask_t>(
          a << 1); // Just mark that the opinput - startite fact is hold,
                   // thanks to that we have only two masks for valid case.
      const mask_t c = static_cast<mask_t>(
          V | a | b); // Combine all the masks into the final one.

      if (c == all) {
        // The whole input register contains valid UTF-16, i.e.,
        // either single code units or proper surrogate pairs.
        input += N;
      } else if (c == all >> 1) {
        // The N - 1 lower code units of the input register contain valid
        // UTF-16. The last word may be either a low or high surrogate. In the
        // next iteration we 1) check if the low surrogate is followed by a
        // high one, 2) reject sole high surrogate.
        input += N - 1;
      } else {
        return result(error_code::SURROGATE, input - start);
      }
    }
  }

  // One new unit cannot finish a pair. A low surrogate at the end of a
  // block stays unconsumed, so that remainder is at least two and still
  // takes the window.
  if (end - input > 1) {
    const char16_t *window = end - N;
    const auto in = utf16_gather_high_bytes<big_endian>(
        simd16<uint16_t>(window), simd16<uint16_t>(window + N / 2));
    const mask_t S = static_cast<mask_t>(((in & v_f8) == v_d8).to_bitmask());
    const mask_t H = static_cast<mask_t>(((in & v_fc) == v_dc).to_bitmask());
    const mask_t L = static_cast<mask_t>(~H & S);
    const mask_t a = static_cast<mask_t>(L & (H >> 1));
    mask_t c = static_cast<mask_t>(~S | a | (a << 1));
    if ((H & 1) && window != start &&
        (scalar::utf16::swap_if_needed<big_endian>(window[-1]) & 0xfc00) ==
            0xd800) {
      c = static_cast<mask_t>(c | 1);
    }
    if (c == all) {
      return result(error_code::SUCCESS, size);
    }
  }

  return result(error_code::SUCCESS, input - start);
}

template <endianness big_endian>
bool validate_utf16_as_ascii(const char16_t *input, size_t size) {
  if (simdutf_unlikely(size == 0)) {
    return true;
  }
  size_t pos = 0;
  for (; pos < size / 32 * 32; pos += 32) {
    simd16x32<uint16_t> input_vec(
        reinterpret_cast<const uint16_t *>(input + pos));
    if constexpr (!match_system(big_endian)) {
      input_vec.swap_bytes();
    }
    uint64_t matches = input_vec.lteq(uint16_t(0x7f));
    if (~matches) {
      return false;
    }
  }

  // Scalar tail
  return scalar::utf16::validate_as_ascii<big_endian>(input + pos, size - pos);
}

} // namespace utf16
} // unnamed namespace
} // namespace SIMDUTF_IMPLEMENTATION
} // namespace simdutf
