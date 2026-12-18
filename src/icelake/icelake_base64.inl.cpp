// file included directly
/**
 * References and further reading:
 *
 * Wojciech Muła, Daniel Lemire, Base64 encoding and decoding at almost the
 * speed of a memory copy, Software: Practice and Experience 50 (2), 2020.
 * https://arxiv.org/abs/1910.05109
 *
 * Wojciech Muła, Daniel Lemire, Faster Base64 Encoding and Decoding using AVX2
 * Instructions, ACM Transactions on the Web 12 (3), 2018.
 * https://arxiv.org/abs/1704.00605
 *
 * Simon Josefsson. 2006. The Base16, Base32, and Base64 Data Encodings.
 * https://tools.ietf.org/html/rfc4648. (2006). Internet Engineering Task Force,
 * Request for Comments: 4648.
 *
 * Alfred Klomp. 2014a. Fast Base64 encoding/decoding with SSE vectorization.
 * http://www.alfredklomp.com/programming/sse-base64/. (2014).
 *
 * Alfred Klomp. 2014b. Fast Base64 stream encoder/decoder in C99, with SIMD
 * acceleration. https://github.com/aklomp/base64. (2014).
 *
 * Hanson Char. 2014. A Fast and Correct Base 64 Codec. (2014).
 * https://aws.amazon.com/blogs/developer/a-fast-and-correct-base-64-codec/
 *
 * Nick Kopp. 2013. Base64 Encoding on a GPU.
 * https://www.codeproject.com/Articles/276993/Base-Encoding-on-a-GPU. (2013).
 */

struct block64 {
  __m512i chunks[1];
};

static inline size_t write_multi_lf_m256i(__m256i chunk, uint8_t *out,
                                          size_t output_len, size_t line_length,
                                          size_t &offset) {
  if (line_length >= 32) {
    if (offset + output_len > line_length) {
      __m512i expanded = _mm512_mask_expand_epi8(
          _mm512_set1_epi8('\n'), ~(1ULL << (line_length - offset)),
          _mm512_castsi256_si512(chunk));
      _mm512_mask_storeu_epi8(reinterpret_cast<__m512i *>(out),
                              (1ULL << (output_len + 1)) - 1, expanded);
      offset = output_len - (line_length - offset);
      return output_len + 1;
    } else {
      __mmask32 write_mask =
          output_len == 32 ? 0xffffffff : ((__mmask32)1 << output_len) - 1;
      _mm256_mask_storeu_epi8(reinterpret_cast<__m256i *>(out), write_mask,
                              chunk);
      offset += output_len;
      return output_len;
    }
  } else {
    // minimum line_length starts from 4
    static const uint64_t masks[28] = {
        0x2700000842108421, 0x2600001041041041, 0x2500000810204081,
        0x2400000101010101, 0x2300000008040201, 0x2300000040100401,
        0x2300000200400801, 0x2200000001001001, 0x2200000004002001,
        0x2200000010004001, 0x2200000040008001, 0x2200000100010001,
        0x2100000000020001, 0x2100000000040001, 0x2100000000080001,
        0x2100000000100001, 0x2100000000200001, 0x2100000000400001,
        0x2100000000800001, 0x2100000001000001, 0x2100000002000001,
        0x2100000004000001, 0x2100000008000001, 0x2100000010000001,
        0x2100000020000001, 0x2100000040000001, 0x2100000080000001,
        0x2100000100000001,
    };
    uint64_t mask = masks[line_length - 4];
    uint64_t max_width;
    uint64_t num_lf;
    if (output_len == 32) {
      // use pre-computed width to avoid integer division in main loop
      max_width = mask >> 56;
      mask = (mask << (line_length - offset)) & ((1ULL << max_width) - 1);
      num_lf = _mm_popcnt_u64(mask);
    } else {
      if (output_len <= line_length - offset) {
        num_lf = 0;
      } else {
        num_lf = 1 + (output_len - (line_length - offset) - 1) / line_length;
      }
      max_width = num_lf + output_len;
      mask = (mask << (line_length - offset)) & ((1ULL << max_width) - 1);
    }
    __mmask64 write_mask = (1ULL << (num_lf + output_len)) - 1;
    __m512i expanded =
        _mm512_mask_expand_epi8(_mm512_set1_epi8('\n'), ~((uint64_t)mask),
                                _mm512_castsi256_si512(chunk));
    _mm512_mask_storeu_epi8(reinterpret_cast<__m512i *>(out), write_mask,
                            expanded);
    offset = _lzcnt_u64(mask) - _lzcnt_u64(write_mask);
    return num_lf + output_len;
  }
}

// Encodes 48 bytes (loaded with a plain 64-byte load) into 64 bytes.
static inline void encode_block(const uint8_t *input, uint8_t *out,
                                const __m512i shuffle_input,
                                const __m512i multi_shifts,
                                const __m512i lookup) {
  const __m512i v =
      _mm512_loadu_si512(reinterpret_cast<const __m512i *>(input));
  const __m512i in = _mm512_permutexvar_epi8(shuffle_input, v);
  const __m512i indices = _mm512_multishift_epi64_epi8(multi_shifts, in);
  _mm512_storeu_si512(reinterpret_cast<__m512i *>(out),
                      _mm512_permutexvar_epi8(indices, lookup));
}

template <bool base64_url, bool use_lines>
size_t encode_base64_impl(char *dst, const char *src, size_t srclen,
                          base64_options options,
                          size_t line_length = simdutf::default_line_length) {
  size_t offset = 0;
  if (line_length < 4) {
    line_length = 4; // We do not support line_length less than 4
  }
  // credit: Wojciech Muła
  const uint8_t *input = (const uint8_t *)src;

  uint8_t *out = (uint8_t *)dst;
  static const char *lookup_tbl =
      base64_url
          ? "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_"
          : "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  const __m512i shuffle_input = _mm512_setr_epi32(
      0x01020001, 0x04050304, 0x07080607, 0x0a0b090a, 0x0d0e0c0d, 0x10110f10,
      0x13141213, 0x16171516, 0x191a1819, 0x1c1d1b1c, 0x1f201e1f, 0x22232122,
      0x25262425, 0x28292728, 0x2b2c2a2b, 0x2e2f2d2e);
  const __m512i lookup =
      _mm512_loadu_si512(reinterpret_cast<const __m512i *>(lookup_tbl));
  const __m512i multi_shifts = _mm512_set1_epi64(UINT64_C(0x3036242a1016040a));
  size_t size = srclen;
  __mmask64 input_mask = 0xffffffffffff; // (1 << 48) - 1
  // We want that input == end_input means that we must stop.
  const uint8_t *end_input = input + (size - (size % 48));
  // Masked loads are noticeably slower than plain loads once the data no
  // longer fits in L1. We use plain 64-byte loads as long as at least 64
  // bytes remain readable, and fall back on masked loads near the end.
  const uint8_t *const input_end = input + size;
  if (!use_lines) {
    // Most of the input: blocks that can use plain 64-byte loads, several
    // blocks per iteration, without a bound check per block. The loop below
    // handles the remaining full block, if any.
    constexpr size_t unroll = 8;
    size_t plain_blocks = size >= 64 ? (size - 16) / 48 : 0;
    for (; plain_blocks >= unroll; plain_blocks -= unroll) {
      for (size_t k = 0; k < unroll; k++) {
        encode_block(input + 48 * k, out + 64 * k, shuffle_input, multi_shifts,
                     lookup);
      }
      input += 48 * unroll;
      out += 64 * unroll;
    }
    for (; plain_blocks > 0; plain_blocks--) {
      encode_block(input, out, shuffle_input, multi_shifts, lookup);
      input += 48;
      out += 64;
    }
  }
  while (input != end_input) {
    const __m512i v =
        (size_t(input_end - input) >= 64)
            ? _mm512_loadu_si512(reinterpret_cast<const __m512i *>(input))
            : _mm512_maskz_loadu_epi8(input_mask,
                                      reinterpret_cast<const __m512i *>(input));
    const __m512i in = _mm512_permutexvar_epi8(shuffle_input, v);
    const __m512i indices = _mm512_multishift_epi64_epi8(multi_shifts, in);
    const __m512i result = _mm512_permutexvar_epi8(indices, lookup);
    if (use_lines) {
      if (offset + 64 > line_length) {
        if (line_length >= 64) {
          __m512i expanded = _mm512_mask_expand_epi8(
              _mm512_set1_epi8('\n'), ~(1ULL << ((line_length - offset))),
              result);
          _mm512_storeu_si512(reinterpret_cast<__m512i *>(out), expanded);
          __m128i last_lane =
              _mm512_extracti32x4_epi32(result, 3); // Lane 3 (bytes 48-63)
          uint8_t last_byte =
              static_cast<uint8_t>(_mm_extract_epi8(last_lane, 15));
          out[64] = last_byte;
          out += 65;
          offset = 64 - (line_length - offset);
        } else { // slow path
          __m256i lo = _mm512_extracti64x4_epi64(result, 0);
          __m256i hi = _mm512_extracti64x4_epi64(result, 1);
          out += write_multi_lf_m256i(lo, out, 32, line_length, offset);
          out += write_multi_lf_m256i(hi, out, 32, line_length, offset);
        }
      } else {
        _mm512_storeu_si512(reinterpret_cast<__m512i *>(out), result);
        offset += 64;
        out += 64;
      }
    } else {
      _mm512_storeu_si512(reinterpret_cast<__m512i *>(out), result);
      out += 64;
    }
    input += 48;
  }
  size = size % 48;

  input_mask = ((__mmask64)1 << size) - 1;
  const __m512i v = _mm512_maskz_loadu_epi8(
      input_mask, reinterpret_cast<const __m512i *>(input));
  const __m512i in = _mm512_permutexvar_epi8(shuffle_input, v);
  const __m512i indices = _mm512_multishift_epi64_epi8(multi_shifts, in);
  bool padding_needed =
      (((options & base64_url) == 0) ^
       ((options & base64_reverse_padding) == base64_reverse_padding));
  size_t padding_amount = ((size % 3) > 0) ? (3 - (size % 3)) : 0;
  size_t output_len = ((size + 2) / 3) * 4;
  size_t non_padded_output_len = output_len - padding_amount;
  if (!padding_needed) {
    output_len = non_padded_output_len;
  }
  // If no output, we are done.
  if (output_len == 0) {
    return (size_t)(out - (uint8_t *)dst);
  }
  __mmask64 output_mask = 0xFFFFFFFFFFFFFFFF >> (64 - output_len);
  __m512i result = _mm512_mask_permutexvar_epi8(
      _mm512_set1_epi8('='), ((__mmask64)1 << non_padded_output_len) - 1,
      indices, lookup);
  if (use_lines) {
    if (offset + output_len > line_length) {
      if (line_length >= 64) {
        __m512i expanded = _mm512_mask_expand_epi8(
            _mm512_set1_epi8('\n'), ~(1ULL << ((line_length - offset))),
            result);
        if (output_len == 64) {
          _mm512_storeu_si512(reinterpret_cast<__m512i *>(out), expanded);
          out += 64;
          _mm512_mask_storeu_epi8(reinterpret_cast<__m512i *>(out - 63),
                                  1ULL << 63, result);
          out++;
        } else {
          output_mask = 0xFFFFFFFFFFFFFFFF >> (64 - output_len - 1);
          _mm512_mask_storeu_epi8(reinterpret_cast<__m512i *>(out), output_mask,
                                  expanded);
          out += output_len + 1;
        }
      } else {
        if (output_len > 32) {
          __m256i lo = _mm512_extracti64x4_epi64(result, 0);
          __m256i hi = _mm512_extracti64x4_epi64(result, 1);
          out += write_multi_lf_m256i(lo, out, 32, line_length, offset);
          out += write_multi_lf_m256i(hi, out, output_len - 32, line_length,
                                      offset);
        } else {
          __m256i lo = _mm512_extracti64x4_epi64(result, 0);
          out += write_multi_lf_m256i(lo, out, output_len, line_length, offset);
        }
      }
    } else {
      _mm512_mask_storeu_epi8(reinterpret_cast<__m512i *>(out), output_mask,
                              result);
      out += output_len;
    }
  } else {
    _mm512_mask_storeu_epi8(reinterpret_cast<__m512i *>(out), output_mask,
                            result);
    out += output_len;
  }
  return (size_t)(out - (uint8_t *)dst);
}

template <bool base64_url>
size_t encode_base64(char *dst, const char *src, size_t srclen,
                     base64_options options) {
  return encode_base64_impl<base64_url, false>(dst, src, srclen, options);
}

template <bool ignore_garbage>
static inline uint64_t
to_base64_mask(block64 *b, uint64_t *error, const __m512i lookup0,
               const __m512i lookup1, uint64_t input_mask = UINT64_MAX) {
  __m512i input = b->chunks[0];
  const __m512i ascii_space_tbl = _mm512_set_epi8(
      0, 0, 13, 12, 0, 10, 9, 0, 0, 0, 0, 0, 0, 0, 0, 32, 0, 0, 13, 12, 0, 10,
      9, 0, 0, 0, 0, 0, 0, 0, 0, 32, 0, 0, 13, 12, 0, 10, 9, 0, 0, 0, 0, 0, 0,
      0, 0, 32, 0, 0, 13, 12, 0, 10, 9, 0, 0, 0, 0, 0, 0, 0, 0, 32);

  const __m512i translated = _mm512_permutex2var_epi8(lookup0, input, lookup1);
  const __m512i combined = _mm512_or_si512(translated, input);
  const __mmask64 mask = _mm512_movepi8_mask(combined) & input_mask;
  if (!ignore_garbage && mask) {
    const __mmask64 spaces =
        _mm512_cmpeq_epi8_mask(_mm512_shuffle_epi8(ascii_space_tbl, input),
                               input) &
        input_mask;
    *error = (mask ^ spaces);
  }
  b->chunks[0] = translated;

  return mask | (~input_mask);
}

static inline void copy_block(block64 *b, char *output) {
  _mm512_storeu_si512(reinterpret_cast<__m512i *>(output), b->chunks[0]);
}

static inline uint64_t compress_block(block64 *b, uint64_t mask, char *output) {
  uint64_t nmask = ~mask;
  __m512i c = _mm512_maskz_compress_epi8(nmask, b->chunks[0]);
  _mm512_storeu_si512(reinterpret_cast<__m512i *>(output), c);
  return _mm_popcnt_u64(nmask);
}

// The caller of this function is responsible to ensure that there are 64 bytes
// available from reading at src. The data is read into a block64 structure.
static inline void load_block(block64 *b, const char *src) {
  b->chunks[0] = _mm512_loadu_si512(reinterpret_cast<const __m512i *>(src));
}

static inline void load_block_partial(block64 *b, const char *src,
                                      __mmask64 input_mask) {
  b->chunks[0] = _mm512_maskz_loadu_epi8(
      input_mask, reinterpret_cast<const __m512i *>(src));
}

// The caller of this function is responsible to ensure that there are 128 bytes
// available from reading at src. The data is read into a block64 structure.
static inline void load_block(block64 *b, const char16_t *src) {
  __m512i m1 = _mm512_loadu_si512(reinterpret_cast<const __m512i *>(src));
  __m512i m2 = _mm512_loadu_si512(reinterpret_cast<const __m512i *>(src + 32));
  __m512i p = _mm512_packus_epi16(m1, m2);
  b->chunks[0] =
      _mm512_permutexvar_epi64(_mm512_setr_epi64(0, 2, 4, 6, 1, 3, 5, 7), p);
}

static inline void load_block_partial(block64 *b, const char16_t *src,
                                      __mmask64 input_mask) {
  __m512i m1 = _mm512_maskz_loadu_epi16((__mmask32)input_mask,
                                        reinterpret_cast<const __m512i *>(src));
  __m512i m2 =
      _mm512_maskz_loadu_epi16((__mmask32)(input_mask >> 32),
                               reinterpret_cast<const __m512i *>(src + 32));
  __m512i p = _mm512_packus_epi16(m1, m2);
  b->chunks[0] =
      _mm512_permutexvar_epi64(_mm512_setr_epi64(0, 2, 4, 6, 1, 3, 5, 7), p);
}

// Pack 64 6-bit values into 48 output bytes (16 trailing bytes unused).
static inline __m512i base64_pack(__m512i str) {
  const __m512i merge_ab_and_bc =
      _mm512_maddubs_epi16(str, _mm512_set1_epi32(0x01400140));
  const __m512i merged =
      _mm512_madd_epi16(merge_ab_and_bc, _mm512_set1_epi32(0x00011000));
  const __m512i pack = _mm512_set_epi8(
      0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 60, 61, 62, 56, 57, 58,
      52, 53, 54, 48, 49, 50, 44, 45, 46, 40, 41, 42, 36, 37, 38, 32, 33, 34,
      28, 29, 30, 24, 25, 26, 20, 21, 22, 16, 17, 18, 12, 13, 14, 8, 9, 10, 4,
      5, 6, 0, 1, 2);
  return _mm512_permutexvar_epi8(pack, merged);
}

// Write 64 bytes: 48 valid plus 16 that the next store (at out+48) overwrites.
// Callers must only use this when at least 16 more bytes of real output
// follow, so that a later store overwrites the 16 extra bytes.
static inline void base64_decode(char *out, __m512i str) {
  _mm512_storeu_si512(reinterpret_cast<__m512i *>(out), base64_pack(str));
}

static inline void base64_decode_safe(char *out, __m512i str) {
  _mm512_mask_storeu_epi8((__m512i *)out, 0xffffffffffff, base64_pack(str));
}

// decode 64 bytes and output 48 bytes
static inline void base64_decode_block(char *out, const char *src) {
  base64_decode(out,
                _mm512_loadu_si512(reinterpret_cast<const __m512i *>(src)));
}
static inline void base64_decode_block_safe(char *out, const char *src) {
  base64_decode_safe(
      out, _mm512_loadu_si512(reinterpret_cast<const __m512i *>(src)));
}
static inline void base64_decode_block_safe(char *out, block64 *b) {
  base64_decode_safe(out, b->chunks[0]);
}

template <bool base64_url, bool default_or_url>
static inline void load_base64_lookups(__m512i &lookup0, __m512i &lookup1) {
  if (default_or_url) {
    lookup0 = _mm512_set_epi8(
        -128, -128, -128, -128, -128, -128, 61, 60, 59, 58, 57, 56, 55, 54, 53,
        52, 63, -128, 62, -128, 62, -128, -128, -128, -128, -128, -128, -128,
        -128, -128, -128, -1, -128, -128, -128, -128, -128, -128, -128, -128,
        -128, -128, -128, -128, -128, -128, -128, -128, -128, -128, -1, -128,
        -128, -1, -1, -128, -128, -128, -128, -128, -128, -128, -128, -1);
    lookup1 = _mm512_set_epi8(
        -128, -128, -128, -128, -128, 51, 50, 49, 48, 47, 46, 45, 44, 43, 42,
        41, 40, 39, 38, 37, 36, 35, 34, 33, 32, 31, 30, 29, 28, 27, 26, -128,
        63, -128, -128, -128, -128, 25, 24, 23, 22, 21, 20, 19, 18, 17, 16, 15,
        14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0, -128);
  } else if (base64_url) {
    lookup0 = _mm512_set_epi8(
        -128, -128, -128, -128, -128, -128, 61, 60, 59, 58, 57, 56, 55, 54, 53,
        52, -128, -128, 62, -128, -128, -128, -128, -128, -128, -128, -128,
        -128, -128, -128, -128, -1, -128, -128, -128, -128, -128, -128, -128,
        -128, -128, -128, -128, -128, -128, -128, -128, -128, -128, -128, -1,
        -128, -128, -1, -1, -128, -128, -128, -128, -128, -128, -128, -128, -1);
    lookup1 = _mm512_set_epi8(
        -128, -128, -128, -128, -128, 51, 50, 49, 48, 47, 46, 45, 44, 43, 42,
        41, 40, 39, 38, 37, 36, 35, 34, 33, 32, 31, 30, 29, 28, 27, 26, -128,
        63, -128, -128, -128, -128, 25, 24, 23, 22, 21, 20, 19, 18, 17, 16, 15,
        14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0, -128);
  } else {
    lookup0 = _mm512_set_epi8(
        -128, -128, -128, -128, -128, -128, 61, 60, 59, 58, 57, 56, 55, 54, 53,
        52, 63, -128, -128, -128, 62, -128, -128, -128, -128, -128, -128, -128,
        -128, -128, -128, -1, -128, -128, -128, -128, -128, -128, -128, -128,
        -128, -128, -128, -128, -128, -128, -128, -128, -128, -128, -1, -128,
        -128, -1, -1, -128, -128, -128, -128, -128, -128, -128, -128, -128);
    lookup1 = _mm512_set_epi8(
        -128, -128, -128, -128, -128, 51, 50, 49, 48, 47, 46, 45, 44, 43, 42,
        41, 40, 39, 38, 37, 36, 35, 34, 33, 32, 31, 30, 29, 28, 27, 26, -128,
        -128, -128, -128, -128, -128, 25, 24, 23, 22, 21, 20, 19, 18, 17, 16,
        15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0, -128);
  }
}

static simdutf_really_inline __m512i
load_gap_block(const char *src, size_t eol, const base64_lines::step &s) {
  return _mm512_mask_blend_epi8(s.blend, _mm512_loadu_si512(src),
                                _mm512_loadu_si512(src + eol));
}

simdutf_really_inline void decode_fixed_lines_impl(char *&dst, const char *&src,
                                                   const char *srcend,
                                                   const __m512i lookup0,
                                                   const __m512i lookup1,
                                                   size_t consumed) {
  base64_lines::plan plan;
  if (!base64_lines::make_plan(src, size_t(srcend - src), plan, 2048,
                               consumed)) {
    return;
  }
  src += plan.skip;
  const size_t cycle = plan.cycle;
  size_t i = plan.start;
  for (;;) {
    const base64_lines::step &s0 = plan.steps[i];
    const base64_lines::step &s1 = plan.steps[i + 1];
    const base64_lines::step &s2 = plan.steps[i + 2];
    const base64_lines::step &s3 = plan.steps[i + 3];
    const size_t a1 = s0.advance;
    const size_t a2 = a1 + s1.advance;
    const size_t a3 = a2 + s2.advance;
    if (!base64_lines::has_room(src, srcend, a3)) {
      return;
    }
    const char *src1 = src + a1;
    const char *src2 = src + a2;
    const char *src3 = src + a3;
    const __m512i v0 = load_gap_block(src, plan.eol, s0);
    const __m512i v1 = load_gap_block(src1, plan.eol, s1);
    const __m512i v2 = load_gap_block(src2, plan.eol, s2);
    const __m512i v3 = load_gap_block(src3, plan.eol, s3);
    const __m512i t0 = _mm512_permutex2var_epi8(lookup0, v0, lookup1);
    const __m512i t1 = _mm512_permutex2var_epi8(lookup0, v1, lookup1);
    const __m512i t2 = _mm512_permutex2var_epi8(lookup0, v2, lookup1);
    const __m512i t3 = _mm512_permutex2var_epi8(lookup0, v3, lookup1);
    const __m512i any =
        _mm512_ternarylogic_epi32(_mm512_ternarylogic_epi32(t0, t1, t2, 0xfe),
                                  _mm512_ternarylogic_epi32(v0, v1, v2, 0xfe),
                                  _mm512_or_si512(t3, v3), 0xfe);
    const uint32_t eol_error = uint32_t(
        base64_lines::check_eol(src, s0) | base64_lines::check_eol(src1, s1) |
        base64_lines::check_eol(src2, s2) | base64_lines::check_eol(src3, s3));
    if (simdutf_unlikely((_mm512_movepi8_mask(any) | eol_error) != 0)) {
      return;
    }
    _mm512_storeu_si512(dst, base64_pack(t0));
    _mm512_storeu_si512(dst + 48, base64_pack(t1));
    _mm512_storeu_si512(dst + 96, base64_pack(t2));
    _mm512_mask_storeu_epi8(dst + 144, 0xffffffffffff, base64_pack(t3));
    src = src3 + s3.advance;
    dst += 192;
    i += 4;
    while (i >= cycle) {
      i -= cycle;
    }
  }
}

// consumed: characters before src, decoded as plain base64 (no line break).
static inline base64_lines::progress
decode_fixed_lines(char *dst, const char *src, const char *srcend,
                   const __m512i lookup0, const __m512i lookup1,
                   size_t consumed) {
  char *out = dst;
  const char *in = src;
  decode_fixed_lines_impl(out, in, srcend, lookup0, lookup1, consumed);
  return {size_t(in - src), size_t(out - dst)};
}

static inline base64_lines::progress
decode_fixed_lines(char *, const char16_t *, const char16_t *, const __m512i,
                   const __m512i, size_t) {
  return {0, 0};
}

// Whether the first line could be 64 to 127 characters long, as with PEM (64)
// and MIME (76): a line break among characters 64 to 127. Shorter lines do
// not take the fast path. The caller ensures 128 readable bytes.
static simdutf_really_inline bool early_line_break(const char *src) {
  return _mm512_cmpeq_epi8_mask(_mm512_loadu_si512(src + 64),
                                _mm512_set1_epi8('\n')) != 0;
}

static simdutf_really_inline bool early_line_break(const char16_t *) {
  return false;
}

// Decodes the count characters at src: count must be a multiple of 4. Writes
// exactly count / 4 * 3 bytes. Reads up to 63 bytes past src + count.
static inline char *base64_decode_quanta(char *out, const char *src,
                                         size_t count) {
  for (; count > 64; count -= 64) {
    // At least one more quantum follows, but maybe fewer than 16 bytes.
    base64_decode_block_safe(out, src);
    src += 64;
    out += 48;
  }
  const size_t output_len = count / 4 * 3;
  _mm512_mask_storeu_epi8(
      reinterpret_cast<__m512i *>(out), (__mmask64(1) << output_len) - 1,
      base64_pack(_mm512_loadu_si512(reinterpret_cast<const __m512i *>(src))));
  return out + output_len;
}

template <bool base64_url, bool ignore_garbage, bool default_or_url,
          typename chartype>
full_result
compress_decode_base64(char *dst, const chartype *src, size_t srclen,
                       base64_options options,
                       last_chunk_handling_options last_chunk_options) {
  (void)options;
  const uint8_t *to_base64 =
      default_or_url ? tables::base64::to_base64_default_or_url_value
                     : (base64_url ? tables::base64::to_base64_url_value
                                   : tables::base64::to_base64_value);
  auto ri =
      ignore_garbage
          ? simdutf::scalar::base64::reduced_input{0, srclen, srclen, srclen}
          : simdutf::scalar::base64::find_end(src, srclen, options);
  size_t equallocation = ri.equallocation;
  size_t padding_characters = ri.equalsigns;
  srclen = ri.srclen;
  size_t full_input_length = ri.full_input_length;
  if (srclen == 0) {
    if (!ignore_garbage && padding_characters > 0) {
      return {INVALID_BASE64_CHARACTER, equallocation, 0, true};
    }
    return {SUCCESS, full_input_length, 0};
  }
  const chartype *const srcinit = src;
  const char *const dstinit = dst;
  const chartype *srcend = src + srclen;

  // A 64-byte store writes 16 bytes past the 48 valid bytes it produces, so it
  // is only allowed when at least 16 more bytes of real output follow it. We
  // establish that locally, by always closing a run of wide stores with a
  // masked 48-byte store. Bounding it from srclen instead would be wrong:
  // srclen still counts ignorable characters, so a whitespace-bearing input
  // inflates the bound past the end of a correctly sized output buffer.

  __m512i lookup0, lookup1;
  load_base64_lookups<base64_url, default_or_url>(lookup0, lookup1);

  // figure out why block_size == 2 is sometimes best???
  constexpr size_t block_size = 6;
  simdutf_indeterminate char buffer[block_size * 64];
  char *bufferptr = buffer;
  // A line break often precedes the payload: skip it, so that what follows
  // still takes the fast paths below.
  for (size_t i = 0;
       i < 4 && src < srcend && (*src == '\n' || *src == '\r' || *src == ' ');
       i++) {
    src++;
  }
  const chartype *const first_line = src;
  // Fixed-length lines (see base64_lines.h): short lines are found here,
  // longer ones when the first line break stops the clean loop below. Clean
  // inputs never search for a line break past their first 128 characters.
  bool try_lines = size_t(srcend - src) >= 2048;
  if (try_lines && early_line_break(src)) {
    try_lines = false;
    const base64_lines::progress p =
        decode_fixed_lines(dst, src, srcend, lookup0, lookup1, 0);
    src += p.read;
    dst += p.written;
  }
  if (size_t(srcend - src) >= 64) {
    const chartype *const srcend64 = srcend - 64;
    // Ignorable characters leave the buffer partly filled, and then even clean
    // blocks must be copied through it. After this many consecutive clean
    // blocks, we empty the buffer and go back to the direct loops. It doubles
    // each time, up to a limit: a stray line break costs little, and inputs
    // with regular line breaks do not pay for realigning on every line.
    size_t realign_after = 2;
    constexpr size_t max_realign_after = 8;
    bool realigned;
    do {
      realigned = false;
      // 512 input bytes / iteration, matching Turbo's DS256×2 inner loop.
      // DNS messages are ~350 bytes so they never enter; a whitespace hit in
      // the first group would throw the work away.
      constexpr size_t unroll = 8;
      while (bufferptr == buffer && size_t(srcend - src) >= unroll * 64) {
        block64 b0, b1, b2, b3, b4, b5, b6, b7;
        load_block(&b0, src);
        load_block(&b1, src + 64);
        const __m512i t0 =
            _mm512_permutex2var_epi8(lookup0, b0.chunks[0], lookup1);
        const __m512i t1 =
            _mm512_permutex2var_epi8(lookup0, b1.chunks[0], lookup1);
        load_block(&b2, src + 128);
        load_block(&b3, src + 192);
        const __m512i t2 =
            _mm512_permutex2var_epi8(lookup0, b2.chunks[0], lookup1);
        const __m512i t3 =
            _mm512_permutex2var_epi8(lookup0, b3.chunks[0], lookup1);
        const __m512i c0 = _mm512_or_si512(t0, b0.chunks[0]);
        const __m512i c1 = _mm512_or_si512(t1, b1.chunks[0]);
        const __m512i c2 = _mm512_or_si512(t2, b2.chunks[0]);
        const __m512i c3 = _mm512_or_si512(t3, b3.chunks[0]);
        __m512i any =
            _mm512_or_si512(_mm512_ternarylogic_epi32(c0, c1, c2, 0xfe), c3);
        const __m512i p0 = base64_pack(t0);
        const __m512i p1 = base64_pack(t1);
        const __m512i p2 = base64_pack(t2);
        const __m512i p3 = base64_pack(t3);
        load_block(&b4, src + 256);
        load_block(&b5, src + 320);
        const __m512i t4 =
            _mm512_permutex2var_epi8(lookup0, b4.chunks[0], lookup1);
        const __m512i t5 =
            _mm512_permutex2var_epi8(lookup0, b5.chunks[0], lookup1);
        load_block(&b6, src + 384);
        load_block(&b7, src + 448);
        const __m512i t6 =
            _mm512_permutex2var_epi8(lookup0, b6.chunks[0], lookup1);
        const __m512i t7 =
            _mm512_permutex2var_epi8(lookup0, b7.chunks[0], lookup1);
        const __m512i c4 = _mm512_or_si512(t4, b4.chunks[0]);
        const __m512i c5 = _mm512_or_si512(t5, b5.chunks[0]);
        const __m512i c6 = _mm512_or_si512(t6, b6.chunks[0]);
        const __m512i c7 = _mm512_or_si512(t7, b7.chunks[0]);
        any = _mm512_or_si512(
            any,
            _mm512_or_si512(_mm512_ternarylogic_epi32(c4, c5, c6, 0xfe), c7));
        const __m512i p4 = base64_pack(t4);
        const __m512i p5 = base64_pack(t5);
        const __m512i p6 = base64_pack(t6);
        const __m512i p7 = base64_pack(t7);
        if (simdutf_unlikely(_mm512_movepi8_mask(any) != 0)) {
          // With long fixed-length lines, the first line break stops this loop.
          if (try_lines) {
            try_lines = false;
            const base64_lines::progress p = decode_fixed_lines(
                dst, src, srcend, lookup0, lookup1, size_t(src - first_line));
            src += p.read;
            dst += p.written;
          }
          break;
        }
        // Overlapping 64-byte stores for all but the last of the group: a later
        // store overwrites the extra 16. The last is masked so we do not write
        // past the 384 valid bytes (error paths and base64_to_binary_safe
        // require no garbage past the logical output).
        _mm512_storeu_si512(reinterpret_cast<__m512i *>(dst), p0);
        _mm512_storeu_si512(reinterpret_cast<__m512i *>(dst + 48), p1);
        _mm512_storeu_si512(reinterpret_cast<__m512i *>(dst + 96), p2);
        _mm512_storeu_si512(reinterpret_cast<__m512i *>(dst + 144), p3);
        _mm512_storeu_si512(reinterpret_cast<__m512i *>(dst + 192), p4);
        _mm512_storeu_si512(reinterpret_cast<__m512i *>(dst + 240), p5);
        _mm512_storeu_si512(reinterpret_cast<__m512i *>(dst + 288), p6);
        _mm512_mask_storeu_epi8(dst + 336, 0xffffffffffff, p7);
        src += unroll * 64;
        dst += unroll * 48;
      }
      // One leftover 256-byte group on large clean inputs (bing is 1808 B).
      // DNS messages are ~350 B so they skip this probe.
      if (srclen >= 1024 && bufferptr == buffer &&
          size_t(srcend - src) >= 256) {
        block64 b0, b1, b2, b3;
        load_block(&b0, src);
        load_block(&b1, src + 64);
        const __m512i t0 =
            _mm512_permutex2var_epi8(lookup0, b0.chunks[0], lookup1);
        const __m512i t1 =
            _mm512_permutex2var_epi8(lookup0, b1.chunks[0], lookup1);
        load_block(&b2, src + 128);
        load_block(&b3, src + 192);
        const __m512i t2 =
            _mm512_permutex2var_epi8(lookup0, b2.chunks[0], lookup1);
        const __m512i t3 =
            _mm512_permutex2var_epi8(lookup0, b3.chunks[0], lookup1);
        const __m512i any = _mm512_or_si512(
            _mm512_ternarylogic_epi32(_mm512_or_si512(t0, b0.chunks[0]),
                                      _mm512_or_si512(t1, b1.chunks[0]),
                                      _mm512_or_si512(t2, b2.chunks[0]), 0xfe),
            _mm512_or_si512(t3, b3.chunks[0]));
        const __m512i p0 = base64_pack(t0);
        const __m512i p1 = base64_pack(t1);
        const __m512i p2 = base64_pack(t2);
        const __m512i p3 = base64_pack(t3);
        if (simdutf_likely(_mm512_movepi8_mask(any) == 0)) {
          _mm512_storeu_si512(reinterpret_cast<__m512i *>(dst), p0);
          _mm512_storeu_si512(reinterpret_cast<__m512i *>(dst + 48), p1);
          _mm512_storeu_si512(reinterpret_cast<__m512i *>(dst + 96), p2);
          _mm512_mask_storeu_epi8(dst + 144, 0xffffffffffff, p3);
          src += 256;
          dst += 192;
        }
      }
      size_t clean_blocks = 0;
      while (src <= srcend64) {
        block64 b;
        load_block(&b, src);
        const __m512i raw = b.chunks[0];
        src += 64;
        uint64_t error = 0;
        uint64_t badcharmask =
            to_base64_mask<ignore_garbage>(&b, &error, lookup0, lookup1);
        if (!ignore_garbage && error) {
          src -= 64;
          size_t error_offset = _tzcnt_u64(error);
          return {error_code::INVALID_BASE64_CHARACTER,
                  size_t(src - srcinit + error_offset), size_t(dst - dstinit)};
        }
        if (ignore_garbage && badcharmask != 0) {
          const uint64_t equals =
              _mm512_cmpeq_epi8_mask(raw, _mm512_set1_epi8('='));
          if (equals != 0) {
            const size_t offset = _tzcnt_u64(equals);
            equallocation = size_t(src - 64 - srcinit) + offset;
            padding_characters = 1;
            srclen = equallocation;
            full_input_length = equallocation + 1;
            if (srclen == 0) {
              return {SUCCESS, full_input_length, 0};
            }
            srcend = srcinit + srclen;
            src = srcend;
            bufferptr += compress_block(
                &b, badcharmask | (~uint64_t(0) << offset), bufferptr);
            break;
          }
        }
        if (badcharmask != 0) {
          // optimization opportunity: check for simple masks like those made of
          // continuous 1s followed by continuous 0s. And masks containing a
          // single bad character.
          bufferptr += compress_block(&b, badcharmask, bufferptr);
          clean_blocks = 0;
        } else if (bufferptr != buffer) {
          copy_block(&b, bufferptr);
          bufferptr += 64;
          clean_blocks++;
          if (clean_blocks == realign_after) {
            // The whitespace is behind us. Decode the complete quanta and hand
            // the 0 to 3 characters left, which end this clean block, back to
            // the input: the buffer is empty and the direct loops can resume.
            const size_t count = size_t(bufferptr - buffer);
            dst = base64_decode_quanta(dst, buffer, count & ~size_t(3));
            src -= count & 3;
            bufferptr = buffer;
            if (realign_after < max_realign_after) {
              realign_after *= 2;
            }
            realigned = true;
            break;
          }
        } else {
          // Always a masked 48-byte store on the 1-block path: a later invalid
          // character must not leave the 16-byte overlap past outlen.
          base64_decode_block_safe(dst, &b);
          dst += 48;
        }
        if (bufferptr >= (block_size - 1) * 64 + buffer) {
          for (size_t i = 0; i < (block_size - 2); i++) {
            base64_decode_block(dst, buffer + i * 64);
            dst += 48;
          }
          base64_decode_block_safe(dst, buffer + (block_size - 2) * 64);
          dst += 48;
          std::memcpy(buffer, buffer + (block_size - 1) * 64,
                      64); // 64 might be too much
          bufferptr -= (block_size - 1) * 64;
        }
      }
    } while (realigned);
  }

  int last_block_len = (int)(srcend - src);
  if (last_block_len != 0) {
    __mmask64 input_mask = ((__mmask64)1 << last_block_len) - 1;
    block64 b;
    load_block_partial(&b, src, input_mask);
    const __m512i raw = b.chunks[0];
    uint64_t error = 0;
    uint64_t badcharmask = to_base64_mask<ignore_garbage>(&b, &error, lookup0,
                                                          lookup1, input_mask);
    if (!ignore_garbage && error) {
      size_t error_offset = _tzcnt_u64(error);
      return {error_code::INVALID_BASE64_CHARACTER,
              size_t(src - srcinit + error_offset), size_t(dst - dstinit)};
    }
    if (ignore_garbage) {
      const uint64_t equals =
          _mm512_mask_cmpeq_epi8_mask(input_mask, raw, _mm512_set1_epi8('='));
      if (equals != 0) {
        const size_t offset = _tzcnt_u64(equals);
        equallocation = size_t(src - srcinit) + offset;
        padding_characters = 1;
        srclen = equallocation;
        full_input_length = equallocation + 1;
        if (srclen == 0) {
          return {SUCCESS, full_input_length, 0};
        }
        srcend = srcinit + srclen;
        badcharmask |= ~uint64_t(0) << offset;
        last_block_len = int(offset);
      }
    }
    src += last_block_len;
    bufferptr += compress_block(&b, badcharmask, bufferptr);
  }

  char *buffer_start = buffer;
  for (; buffer_start + 64 <= bufferptr; buffer_start += 64) {
    if (buffer_start + 128 <= bufferptr) {
      base64_decode_block(dst, buffer_start);
    } else {
      base64_decode_block_safe(dst, buffer_start);
    }
    dst += 48;
  }
  if ((bufferptr - buffer_start) != 0) {
    // For efficiency reasons, we end up reproducing much of the code
    // in base64_tail_decode_impl. Better engineering would be to
    // refactor the code so that we can call it without a performance hit.
    size_t rem = (bufferptr - buffer_start);
    int idx = rem % 4;
    __mmask64 mask = ((__mmask64)1 << rem) - 1;
    __m512i input = _mm512_maskz_loadu_epi8(mask, buffer_start);
    size_t output_len = (rem / 4) * 3;
    __mmask64 output_mask = mask >> (rem - output_len);
    const __m512i merge_ab_and_bc =
        _mm512_maddubs_epi16(input, _mm512_set1_epi32(0x01400140));
    const __m512i merged =
        _mm512_madd_epi16(merge_ab_and_bc, _mm512_set1_epi32(0x00011000));
    const __m512i pack = _mm512_set_epi8(
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 60, 61, 62, 56, 57, 58,
        52, 53, 54, 48, 49, 50, 44, 45, 46, 40, 41, 42, 36, 37, 38, 32, 33, 34,
        28, 29, 30, 24, 25, 26, 20, 21, 22, 16, 17, 18, 12, 13, 14, 8, 9, 10, 4,
        5, 6, 0, 1, 2);
    const __m512i shuffled = _mm512_permutexvar_epi8(pack, merged);
    // We never should have that the number of base64 characters + the
    // number of padding characters is more than 4.
    if (!ignore_garbage && (idx + padding_characters > 4)) {
      return {INVALID_BASE64_CHARACTER, equallocation, size_t(dst - dstinit),
              true};
    }
    // The idea here is that in loose mode,
    // if there is padding at all, it must be used
    // to form 4-wise chunk. However, in loose mode,
    // we do accept no padding at all.
    if (!ignore_garbage &&
        last_chunk_options == last_chunk_handling_options::loose &&
        (idx >= 2) && padding_characters > 0 &&
        ((idx + padding_characters) & 3) != 0) {
      return {INVALID_BASE64_CHARACTER, equallocation, size_t(dst - dstinit),
              true};
    } else
      // The idea here is that in strict mode, we do not want to accept
      // incomplete base64 chunks. So if the chunk was otherwise valid, we
      // return BASE64_INPUT_REMAINDER.
      if (!ignore_garbage &&
          last_chunk_options == last_chunk_handling_options::strict &&
          (idx >= 2) && ((idx + padding_characters) & 3) != 0) {
        // The partial chunk was at src - idx
        if (output_len > 0) {
          _mm512_mask_storeu_epi8((__m512i *)dst, output_mask, shuffled);
          dst += output_len;
        }
        return {BASE64_INPUT_REMAINDER, equallocation, size_t(dst - dstinit),
                true};
      } else
        // If there is a partial chunk with insufficient padding, with
        // stop_before_partial, we need to just ignore it. In "only full" mode,
        // skip the minute there are padding characters.
        if ((last_chunk_options ==
                 last_chunk_handling_options::stop_before_partial &&
             (padding_characters + idx < 4) && (idx != 0) &&
             (idx >= 2 || padding_characters == 0)) ||
            (last_chunk_options ==
                 last_chunk_handling_options::only_full_chunks &&
             (idx >= 2 || (idx != 0 && padding_characters == 0)))) {
          if (output_len > 0) {
            _mm512_mask_storeu_epi8((__m512i *)dst, output_mask, shuffled);
            dst += output_len;
          }
          // we need to rewind src to before the partial chunk
          size_t characters_to_skip = idx;
          while (characters_to_skip > 0) {
            src--;
            auto c = *src;
            uint8_t code = to_base64[uint8_t(c)];
            if (simdutf::scalar::base64::is_eight_byte(c) && code <= 63) {
              characters_to_skip--;
            }
          }
          // And then we need to skip ignored characters
          // See https://github.com/simdutf/simdutf/issues/824
          while (src > srcinit) {
            auto c = *(src - 1);
            uint8_t code = to_base64[uint8_t(c)];
            if (simdutf::scalar::base64::is_eight_byte(c) && code <= 63) {
              break;
            }
            src--;
          }
          return {SUCCESS, size_t(src - srcinit), size_t(dst - dstinit)};
        } else {
          if (idx == 2) {
            if (!ignore_garbage &&
                last_chunk_options == last_chunk_handling_options::strict) {
              uint32_t triple = (uint32_t(bufferptr[-2]) << 3 * 6) +
                                (uint32_t(bufferptr[-1]) << 2 * 6);
              if (triple & 0xffff) {
                if (output_len > 0) {
                  _mm512_mask_storeu_epi8((__m512i *)dst, output_mask,
                                          shuffled);
                  dst += output_len;
                }
                return {BASE64_EXTRA_BITS, size_t(src - srcinit),
                        size_t(dst - dstinit)};
              }
            }
            output_mask = (output_mask << 1) | 1;
            output_len += 1;
            _mm512_mask_storeu_epi8((__m512i *)dst, output_mask, shuffled);
            dst += output_len;
          } else if (idx == 3) {
            if (!ignore_garbage &&
                last_chunk_options == last_chunk_handling_options::strict) {
              uint32_t triple = (uint32_t(bufferptr[-3]) << 3 * 6) +
                                (uint32_t(bufferptr[-2]) << 2 * 6) +
                                (uint32_t(bufferptr[-1]) << 1 * 6);
              if (triple & 0xff) {
                if (output_len > 0) {
                  _mm512_mask_storeu_epi8((__m512i *)dst, output_mask,
                                          shuffled);
                  dst += output_len;
                }
                return {BASE64_EXTRA_BITS, size_t(src - srcinit),
                        size_t(dst - dstinit)};
              }
            }
            output_mask = (output_mask << 2) | 3;
            output_len += 2;
            _mm512_mask_storeu_epi8((__m512i *)dst, output_mask, shuffled);
            dst += output_len;
          } else if (!ignore_garbage && idx == 1 &&
                     (!is_partial(last_chunk_options) ||
                      (is_partial(last_chunk_options) &&
                       padding_characters > 0))) {
            if (output_len > 0) {
              _mm512_mask_storeu_epi8((__m512i *)dst, output_mask, shuffled);
              dst += output_len;
            }
            return {BASE64_INPUT_REMAINDER, size_t(src - srcinit),
                    size_t(dst - dstinit)};
          } else if (!ignore_garbage && idx == 0 && padding_characters > 0) {
            if (output_len > 0) {
              _mm512_mask_storeu_epi8((__m512i *)dst, output_mask, shuffled);
              dst += output_len;
            }
            return {INVALID_BASE64_CHARACTER, equallocation,
                    size_t(dst - dstinit), true};
          } else {
            if (output_len > 0) {
              _mm512_mask_storeu_epi8((__m512i *)dst, output_mask, shuffled);
              dst += output_len;
            }
          }
        }
    if (!ignore_garbage && !is_partial(last_chunk_options) &&
        padding_characters > 0) {
      size_t output_count = size_t(dst - dstinit);
      if ((output_count % 3 == 0) ||
          ((output_count % 3) + 1 + padding_characters != 4)) {
        return {INVALID_BASE64_CHARACTER, equallocation, output_count, true};
      }
    }
    return {SUCCESS, full_input_length, size_t(dst - dstinit)};
  }

  if (!ignore_garbage && padding_characters > 0) {
    if ((size_t(dst - dstinit) % 3 == 0) ||
        ((size_t(dst - dstinit) % 3) + 1 + padding_characters != 4)) {
      return {INVALID_BASE64_CHARACTER, equallocation, size_t(dst - dstinit),
              true};
    }
  }
  return {SUCCESS, full_input_length, size_t(dst - dstinit)};
}

simdutf_warn_unused size_t icelake_binary_length_from_base64(const char *input,
                                                             size_t length) {
  size_t count = 0;
  const char *ptr = input;
  const char *end = input + length;

  __m512i spaces = _mm512_set1_epi8(0x20);
  while (size_t(end - ptr) >= 64) {
    __m512i data = _mm512_loadu_si512(reinterpret_cast<const __m512i *>(ptr));
    uint64_t mask = _mm512_cmpgt_epi8_mask(data, spaces);
    count += count_ones(mask);
    ptr += 64;
  }

  if (ptr < end) {
    size_t len = end - ptr;
    __mmask64 input_mask = ((__mmask64)1 << len) - 1;
    __m512i data = _mm512_maskz_loadu_epi8(
        input_mask, reinterpret_cast<const __m512i *>(ptr));
    uint64_t mask = _mm512_cmpgt_epi8_mask(data, spaces);
    count += count_ones(mask);
    ptr += len;
  }

  size_t padding = 0;
  size_t pos = length;
  while (pos > 0 && padding < 2) {
    char c = input[--pos];
    if (c == '=') {
      padding++;
    } else if (c > ' ') {
      break;
    }
  }
  return ((count - padding) * 3) / 4;
}

simdutf_warn_unused size_t
icelake_binary_length_from_base64(const char16_t *input, size_t length) {
  size_t count = 0;
  const char16_t *ptr = input;
  const char16_t *end = input + length;

  __m512i spaces = _mm512_set1_epi16(0x20);
  while (size_t(end - ptr) >= 32) {
    __m512i data = _mm512_loadu_si512(reinterpret_cast<const __m512i *>(ptr));
    __mmask32 mask = _mm512_cmpgt_epi16_mask(data, spaces);
    count += _mm_popcnt_u32(mask);
    ptr += 32;
  }

  if (ptr < end) {
    size_t len = end - ptr;
    __mmask32 input_mask = ((__mmask32)1 << len) - 1;
    __m512i data = _mm512_maskz_loadu_epi16(
        input_mask, reinterpret_cast<const __m512i *>(ptr));
    uint32_t mask = _mm512_cmpgt_epi16_mask(data, spaces);
    count += _mm_popcnt_u32(mask);
    ptr += len;
  }

  size_t padding = 0;
  size_t pos = length;
  while (pos > 0 && padding < 2) {
    char16_t c = input[--pos];
    if (c == '=') {
      padding++;
    } else if (c > ' ') {
      break;
    }
  }
  return ((count - padding) * 3) / 4;
}
