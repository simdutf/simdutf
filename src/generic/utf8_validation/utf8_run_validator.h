namespace simdutf {
namespace SIMDUTF_IMPLEMENTATION {
namespace {
namespace utf8_validation {

// UTF-8 validation of long inputs, after rogue-unit by Yagiz Nizipli
// (https://github.com/anonrig/rogue-unit). The bytes before each vector are
// loaded, not shuffled in, so that a block can be checked without any state
// from the block before it. Once the text keeps having non-ASCII characters,
// runs of blocks are checked without a branch per block, and with cheaper
// checks when their characters have at most two bytes, or one or three bytes.
template <class ops> struct utf8_run_validator {
  using vec = typename ops::vec;
  using tables = typename ops::tables;
  static constexpr size_t width = sizeof(vec);
  static constexpr size_t vectors = ops::vectors_per_block;
  static_assert(vectors == 2 || vectors == 4, "unsupported block size");
  static constexpr size_t block = vectors * width;
  // The last block of the input is loaded whole, with the 3 bytes before it.
  static constexpr size_t min_length =
      ops::min_length > block + width ? ops::min_length : block + width;
  static constexpr size_t max_wait = 63;

  simdutf_really_inline static vec load(const uint8_t *p) {
    return ops::load(p);
  }

  simdutf_really_inline static vec max4(vec a, vec b, vec c, vec d) {
    return ops::max(ops::max(a, b), ops::max(c, d));
  }

  simdutf_really_inline static vec or4(vec a, vec b, vec c, vec d) {
    return ops::bit_or(ops::bit_or(a, b), ops::bit_or(c, d));
  }

  simdutf_really_inline static vec block_max(const uint8_t *p) {
    if constexpr (vectors == 2) {
      return ops::max(load(p), load(p + width));
    } else {
      return max4(load(p), load(p + width), load(p + 2 * width),
                  load(p + 3 * width));
    }
  }

  // The errors in the vector at p, after the vector `before`.
  simdutf_really_inline static vec errors_at(const tables &t, const uint8_t *p,
                                             vec before) {
    return ops::errors(t, p, load(p), before);
  }

  simdutf_really_inline static vec errors_at(const tables &t,
                                             const uint8_t *p) {
    return errors_at(t, p, load(p - width));
  }

  // The errors in a block whose first vector has the errors given.
  simdutf_really_inline static vec block_errors(const tables &t, vec first,
                                                const uint8_t *p) {
    if constexpr (vectors == 2) {
      return ops::bit_or(first, errors_at(t, p + width, load(p)));
    } else {
      return or4(first, errors_at(t, p + width, load(p)),
                 errors_at(t, p + 2 * width, load(p + width)),
                 errors_at(t, p + 3 * width, load(p + 2 * width)));
    }
  }

  simdutf_really_inline static vec block_errors(const tables &t,
                                                const uint8_t *p) {
    return block_errors(t, errors_at(t, p), p);
  }

  simdutf_really_inline static vec first_errors(const tables &t,
                                                const uint8_t *p) {
    return ops::first_errors(t, load(p));
  }

  // Whether the character that ends before p is cut short.
  simdutf_really_inline static bool is_cut(const uint8_t *p) {
    return (p[-1] >= 0xc0) | (p[-2] >= 0xe0) | (p[-3] >= 0xf0);
  }

  // Characters of 1 to `bytes` bytes, and no 2-byte ones if `bytes` is 3. May
  // reject valid input: 0xe0 and 0xed restrict their second byte.
  template <int bytes>
  simdutf_really_inline static vec narrow_mismatch(const uint8_t *p, vec v,
                                                   vec x) {
    vec prev = load(p - 1);
    if constexpr (bytes == 3) {
      prev = ops::max(prev, load(p - 2));
      return ops::bit_or(
          ops::bit_xor(ops::saturating_sub(prev, ops::splat(0xe0 - 0x80)), x),
          ops::equal(v, ops::splat(0xed)));
    } else {
      return ops::bit_xor(ops::saturating_sub(prev, ops::splat(0xc0 - 0x80)),
                          x);
    }
  }

  template <int bytes> struct narrow_state {
    vec mismatch;
    vec max;
    vec min;

    simdutf_really_inline narrow_state()
        : mismatch(ops::splat(0)), max(ops::splat(0)), min(ops::splat(0xff)) {}

    simdutf_really_inline void add2(const uint8_t *p, vec x40) {
      const vec v0 = load(p);
      const vec v1 = load(p + width);
      const vec x0 = ops::saturating_add_signed(v0, x40);
      const vec x1 = ops::saturating_add_signed(v1, x40);
      mismatch = ops::bit_or(
          mismatch, ops::bit_or(narrow_mismatch<bytes>(p, v0, x0),
                                narrow_mismatch<bytes>(p + width, v1, x1)));
      max = ops::max(max, ops::max(v0, v1));
      min = ops::min(min, ops::min(x0, x1));
    }

    simdutf_really_inline void add4(const uint8_t *p, vec x40) {
      const vec v0 = load(p);
      const vec v1 = load(p + width);
      const vec v2 = load(p + 2 * width);
      const vec v3 = load(p + 3 * width);
      const vec x0 = ops::saturating_add_signed(v0, x40);
      const vec x1 = ops::saturating_add_signed(v1, x40);
      const vec x2 = ops::saturating_add_signed(v2, x40);
      const vec x3 = ops::saturating_add_signed(v3, x40);
      mismatch = ops::bit_or(
          mismatch, or4(narrow_mismatch<bytes>(p, v0, x0),
                        narrow_mismatch<bytes>(p + width, v1, x1),
                        narrow_mismatch<bytes>(p + 2 * width, v2, x2),
                        narrow_mismatch<bytes>(p + 3 * width, v3, x3)));
      max = ops::max(max, max4(v0, v1, v2, v3));
      min = ops::min(min, ops::min(ops::min(x0, x1), ops::min(x2, x3)));
    }
  };

  template <int bytes>
  simdutf_really_inline static bool narrow_run(const uint8_t *p, size_t blocks,
                                               bool &ascii) {
    // The sign bit of a byte plus 0x40 marks continuation bytes, and 0xc0
    // becomes 0.
    const vec x40 = ops::splat(0x40);
    narrow_state<bytes> state;
    for (size_t b = 0; b < blocks; b++, p += block) {
      if constexpr (vectors == 2) {
        state.add2(p, x40);
      } else {
        state.add4(p, x40);
      }
    }
    const vec max = state.max;
    const vec min = state.min;
    const vec mismatch = state.mismatch;
    constexpr uint8_t max_lead = bytes == 3 ? 0xef : 0xdf;
    constexpr uint8_t below_min_lead = bytes == 3 ? 0xe0 : 0xc1;
    ascii = ops::all_below(max, 0x80);
    const vec too_high = ops::saturating_sub(max, ops::splat(max_lead - 0x7f));
    const vec too_low =
        ops::saturating_sub(ops::splat(below_min_lead - 0xc0 + 0x80), min);
    return ops::all_below(ops::bit_or(mismatch, ops::bit_or(too_high, too_low)),
                          0x80);
  }

  // The narrow checks look back one or two bytes, and the general check
  // reports a bad lead only at the byte that follows it.
  template <int bytes>
  simdutf_really_inline static bool narrow_can_start(const uint8_t *p) {
    if constexpr (bytes == 3) {
      return !((p[-1] >= 0xf0) | (p[-2] >= 0xf0) | (p[-3] >= 0xf0) |
               ((p[-1] >= 0xc0) & (p[-1] <= 0xe0)) | (p[-1] == 0xed));
    } else {
      return !((p[-1] >= 0xe0) | (p[-2] >= 0xe0) | (p[-3] >= 0xf0) |
               ((p[-1] & 0xfe) == 0xc0));
    }
  }

  simdutf_really_inline static size_t next_run(size_t &run, const uint8_t *p,
                                               const uint8_t *end) {
    const size_t left = size_t(end - p) / block;
    const size_t blocks = run < left ? run : left;
    run = run * 2 > ops::max_run ? ops::max_run : run * 2;
    return blocks;
  }

  // Checks runs until one fails, has only ASCII, or the input ends.
  template <int bytes>
  simdutf_really_inline static bool
  narrow_runs(const uint8_t *&p, const uint8_t *end, size_t &run) {
    bool ascii = false;
    while (size_t(end - p) >= block && !ascii) {
      const size_t blocks = next_run(run, p, end);
      if (!narrow_run<bytes>(p, blocks, ascii)) {
        return false;
      }
      p += blocks * block;
    }
    if (ascii) {
      run = 1;
    }
    return true;
  }

  simdutf_really_inline static const uint8_t *skip_ascii(const uint8_t *p,
                                                         const uint8_t *end) {
    if constexpr (vectors < 4) {
      while (size_t(end - p) >= 4 * width &&
             ops::all_ascii(load(p), load(p + width), load(p + 2 * width),
                            load(p + 3 * width))) {
        p += 4 * width;
      }
    } else {
      while (
          size_t(end - p) >= 2 * block &&
          ops::all_below(ops::max(block_max(p), block_max(p + block)), 0x80)) {
        p += 2 * block;
      }
    }
    return p;
  }

  // Like find_error_from, for short inputs: only branches at the end.
  simdutf_really_inline static const uint8_t *
  single_pass(const tables &t, const uint8_t *p, const uint8_t *end) {
    const uint8_t *const start = p;
    vec errors = ops::splat(0);
    vec before = ops::splat(0);
    for (; size_t(end - p) >= width; p += width) {
      const vec v = load(p);
      errors = ops::bit_or(errors, ops::errors_after(t, v, before));
      before = v;
    }
    if (p != end) {
      errors = ops::bit_or(errors, errors_at(t, end - width));
    }
    return ops::any(errors) || is_cut(end) ? start : nullptr;
  }

  // Returns nullptr if the input is valid. Otherwise, returns a pointer: the
  // error is in the character that contains the byte before it, or later.
  // Everything before p has to be ASCII, and p is input or at least a vector
  // after it.
  simdutf_never_inline static const uint8_t *
  find_error_from(const uint8_t *input, const uint8_t *p, const uint8_t *end) {
    const tables t = ops::load_tables();
    if constexpr (ops::max_single_pass != 0) {
      if (size_t(end - p) <= ops::max_single_pass) {
        return single_pass(t, p, end);
      }
    }
    const uint8_t *checked = p;
    vec errors = ops::splat(0);
    if (p == input) {
      errors = block_errors(t, first_errors(t, p), p);
      p += block;
      if (ops::any(errors)) {
        return checked;
      }
    }
    if constexpr (ops::align) {
      if (size_t(end - p) >= 2 * width) {
        // Checks up to the next multiple of the width twice.
        const size_t offset = reinterpret_cast<uintptr_t>(p) % width;
        if (offset != 0 && size_t(p - input) >= width) {
          errors = ops::bit_or(errors, errors_at(t, p));
          p += width - offset;
        }
      }
    }
    size_t run = 1;
    size_t streak = 0;
    size_t penalty = 0;
    size_t wait = 0;
    while (size_t(end - p) >= block) {
      const vec max = block_max(p);
      if (ops::all_below(max, 0x80)) {
        errors = ops::bit_or(errors, ops::incomplete(load(p - width)));
        if (ops::any(errors)) {
          return checked;
        }
        p += block;
        if (size_t(end - p) >= block && ops::all_below(block_max(p), 0x80)) {
          p = skip_ascii(p + block, end);
        }
        checked = p;
        run = 1;
        streak = 0;
        continue;
      }
      if (run == 1) {
        errors = ops::bit_or(errors, block_errors(t, p));
        p += block;
        if (ops::any(errors)) {
          return checked;
        }
        checked = p;
        if (++streak == ops::streak_to_run) {
          run = ops::first_run;
        }
        continue;
      }
      if (wait == 0 && ops::all_below(max, 0xf0)) {
        const uint8_t *const start = p;
        bool tried = false;
        if (ops::all_below(max, 0xe0)) {
          if (narrow_can_start<2>(p)) {
            tried = true;
            const bool valid = narrow_runs<2>(p, end, run);
            checked = p;
            if (valid) {
              penalty = 0;
              continue;
            }
          }
        } else if (narrow_can_start<3>(p)) {
          tried = true;
          const bool valid = narrow_runs<3>(p, end, run);
          checked = p;
          if (valid) {
            penalty = 0;
            continue;
          }
        }
        if (tried) {
          penalty = size_t(p - start) >= 8 * block ? 1 : 2 * penalty + 1;
          penalty = penalty > max_wait ? max_wait : penalty;
          wait = penalty;
        }
      }
      size_t blocks = next_run(run, p, end);
      while (blocks > 1 &&
             ops::all_below(block_max(p + (blocks - 1) * block), 0x80)) {
        blocks /= 2;
      }
      errors = ops::bit_or(errors, block_errors(t, p));
      for (size_t b = 1; b < blocks; b++) {
        errors = ops::bit_or(errors, block_errors(t, p + b * block));
      }
      if (ops::any(errors)) {
        return checked;
      }
      wait -= wait != 0;
      p += blocks * block;
      checked = p;
    }
    if (p != end && !ops::all_below(block_max(end - block), 0x80)) {
      p += width;
      for (; p < end; p += width) {
        errors = ops::bit_or(errors, errors_at(t, p - width));
      }
      errors = ops::bit_or(errors, errors_at(t, end - width));
    }
    return ops::any(errors) || is_cut(end) ? checked : nullptr;
  }

  // The length has to be at least min_length.
  simdutf_really_inline static const uint8_t *find_error(const uint8_t *input,
                                                         size_t length) {
    const uint8_t *const end = input + length;
    const uint8_t *p = input;
    if constexpr (ops::align) {
      const size_t offset = reinterpret_cast<uintptr_t>(input) % width;
      if (offset != 0 && length >= 2 * width + block &&
          ops::all_below(ops::max(load(input), load(input + width)), 0x80)) {
        p += 2 * width - offset;
      }
    }
    p = skip_ascii(p, end);
    while (size_t(end - p) >= block && ops::all_below(block_max(p), 0x80)) {
      p += block;
    }
    if (size_t(end - p) < block &&
        ops::all_below(block_max(end - block), 0x80)) {
      return nullptr;
    }
    return find_error_from(input, p, end);
  }

  // Moves p, returned by find_error, to the vector with the error.
  static const uint8_t *advance_to_error(const uint8_t *input, const uint8_t *p,
                                         const uint8_t *end) {
    const tables t = ops::load_tables();
    if (p == input) {
      if (ops::any(first_errors(t, input))) {
        return input;
      }
      p = input + width;
    }
    while (size_t(end - p) >= width && !ops::any(errors_at(t, p))) {
      p += width;
    }
    return p;
  }

  // The length has to be at least min_length.
  simdutf_really_inline static bool validate(const char *input, size_t length) {
    return find_error(reinterpret_cast<const uint8_t *>(input), length) ==
           nullptr;
  }

#if SIMDUTF_FEATURE_UTF8
  // The length has to be at least min_length.
  simdutf_really_inline static result validate_with_errors(const char *input,
                                                           size_t length) {
    const uint8_t *const in = reinterpret_cast<const uint8_t *>(input);
    const uint8_t *const p = find_error(in, length);
    if (p == nullptr) {
      return result(error_code::SUCCESS, length);
    }
    size_t count = size_t(advance_to_error(in, p, in + length) - in);
    if (count != 0) {
      count--;
    }
    SIMDUTF_VZEROUPPER();
    result res = scalar::utf8::rewind_and_validate_with_errors(
        input, input + count, length - count);
    res.count += count;
    return res;
  }
#endif // SIMDUTF_FEATURE_UTF8
};

using run_validator = utf8_run_validator<utf8_vector_ops>;

} // namespace utf8_validation
} // unnamed namespace
} // namespace SIMDUTF_IMPLEMENTATION
} // namespace simdutf
