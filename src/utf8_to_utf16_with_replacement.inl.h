// Included from implementation.cpp, inside namespace simdutf.
#ifndef SIMDUTF_UTF8_TO_UTF16_WITH_REPLACEMENT_INL_H
#define SIMDUTF_UTF8_TO_UTF16_WITH_REPLACEMENT_INL_H

namespace {
constexpr bool is_utf8_validation_error(error_code code) noexcept {
  switch (code) {
  case error_code::HEADER_BITS:
  case error_code::TOO_SHORT:
  case error_code::TOO_LONG:
  case error_code::OVERLONG:
  case error_code::TOO_LARGE:
  case error_code::SURROGATE:
    return true;
  default:
    return false;
  }
}

template <endianness endian>
simdutf_really_inline size_t convert_valid_prefix(
    const char *input, size_t length, char16_t *utf16_output) noexcept {
  if constexpr (endian == endianness::LITTLE) {
    return convert_valid_utf8_to_utf16le(input, length, utf16_output);
  } else {
    return convert_valid_utf8_to_utf16be(input, length, utf16_output);
  }
}

template <endianness endian>
simdutf_really_inline result convert_with_errors_prefix(
    const char *input, size_t length, char16_t *utf16_output) noexcept {
  if constexpr (endian == endianness::LITTLE) {
    return convert_utf8_to_utf16le_with_errors(input, length, utf16_output);
  } else {
    return convert_utf8_to_utf16be_with_errors(input, length, utf16_output);
  }
}

// Haswell stores 16 bytes and then commits as few as 4 char16_t, leaving up
// to 8 bytes past the valid prefix. The caller may size the buffer to exactly
// the replacement length. Holding back 32 input bytes leaves at least 11
// char16_t of that buffer (a replacement character consumes at most 3 bytes,
// and a valid character gives at least one char16_t per 3 bytes; see
// Replacement.count_ge_11 in formal/safety_margins), which covers the spill.
// The cut is on a character boundary when the input is valid.
constexpr size_t kernel_overflow_tail = 32;

// Shorter inputs are validated, then converted as valid UTF-8.
constexpr size_t min_bulk = 256;

simdutf_really_inline size_t utf8_boundary_before(const char *input,
                                                  size_t limit) noexcept {
  if ((uint8_t(input[limit]) & 0xC0) != 0x80) {
    return limit;
  }
  // A character has at most 3 continuation bytes. If input[limit - 3] through
  // input[limit] are all continuation bytes, input[limit] belongs to no
  // character: every character before it ends by limit - 1, so limit is a
  // boundary. Scanning further back would make each call O(limit).
  for (size_t i = limit; i > 0 && i + 3 > limit; i--) {
    if ((uint8_t(input[i - 1]) & 0xC0) != 0x80) {
      return i - 1;
    }
  }
  return limit;
}

// Decides between the kernels and the scalar decoder. Short valid prefixes are
// cheaper to process in the scalar decoder than to rediscover with another
// validating scan, and ASCII ones are cheap up to a greater length. Two short
// prefixes in a row mean that the errors are dense: the next bytes go to the
// scalar decoder, twice as many each time while the errors stay dense. An empty
// prefix is an adjacent error and does not count: one broken multibyte
// character is several maximal subparts.
struct error_density {
  static constexpr size_t short_prefix = 64;
  static constexpr size_t short_ascii_prefix = 512;
  static constexpr size_t min_stretch = 1024;
  static constexpr size_t max_stretch = 16384;

  int short_prefixes = 0;
  size_t stretch = min_stretch;

  simdutf_really_inline bool dense() const noexcept {
    return short_prefixes >= 2;
  }

  simdutf_really_inline void add_prefix(size_t bytes, size_t units) noexcept {
    if (bytes >= (bytes == units ? short_ascii_prefix : short_prefix)) {
      short_prefixes = 0;
      stretch = min_stretch;
    } else if (bytes != 0) {
      short_prefixes += 1;
    }
  }

  // The number of bytes to give to the scalar decoder. It never splits a
  // maximal subpart.
  simdutf_really_inline size_t next_stretch(const char *input,
                                            size_t length) noexcept {
    const size_t bytes =
        length > stretch ? utf8_boundary_before(input, stretch) : length;
    short_prefixes = 1;
    stretch = stretch < max_stretch ? 2 * stretch : max_stretch;
    return bytes;
  }
};

template <endianness endian>
simdutf_really_inline void
replace_stray_continuations(const char *input, size_t length, size_t &pos,
                            size_t &written, char16_t *utf16_output) noexcept {
  // After an error, pos is on a character boundary, where each continuation
  // byte is a maximal subpart of its own. Replacing the run here keeps it out
  // of the kernels, whose setup scans backward over continuation bytes: one
  // call per byte of the run would be quadratic.
  while (pos < length && (uint8_t(input[pos]) & 0xC0) == 0x80) {
    utf16_output[written] = scalar::utf16::replacement<endian>();
    written += 1;
    pos += 1;
  }
}

template <endianness endian>
simdutf_never_inline size_t transcode_utf8_to_utf16_with_replacement(
    const char *input, size_t length, char16_t *utf16_output) noexcept {
  size_t pos = 0;
  size_t written = 0;
  error_density density;
  while (pos < length) {
    const size_t remaining = length - pos;
    if (density.dense()) {
      const size_t stretch = density.next_stretch(input + pos, remaining);
      written += scalar::utf8_to_utf16::convert_with_replacement<endian>(
          input + pos, stretch, utf16_output + written);
      pos += stretch;
      continue;
    }
    // Same validating kernel as convert_utf8_to_utf16, including after an
    // error. The last 32 bytes stay out of this call: a kernel that stores
    // past a failing block must not pass the end of an exact-sized buffer.
    // On error, count is an input position, so the output length is counted
    // again over the valid prefix.
    size_t valid_bytes;
    size_t units = 0;
    if (remaining >= min_bulk) {
      const size_t window =
          utf8_boundary_before(input + pos, remaining - kernel_overflow_tail);
      const result bulk = convert_with_errors_prefix<endian>(
          input + pos, window, utf16_output + written);
      if (bulk.error == error_code::SUCCESS) {
        written += bulk.count;
        pos += window;
        density = error_density();
        continue;
      }
      if (!is_utf8_validation_error(bulk.error) || bulk.count >= window) {
        return written +
               scalar::utf8_to_utf16::convert_with_replacement<endian>(
                   input + pos, remaining, utf16_output + written);
      }
      valid_bytes = bulk.count;
      if (valid_bytes != 0) {
        units = utf16_length_from_utf8(input + pos, valid_bytes);
      }
    } else {
      if (validate_utf8(input + pos, remaining)) {
        return written + convert_valid_prefix<endian>(input + pos, remaining,
                                                      utf16_output + written);
      }
      const utf8_result validation =
          validate_utf8_with_counts(input + pos, remaining);
      if (!is_utf8_validation_error(validation.error) ||
          validation.input_count >= remaining) {
        return written +
               scalar::utf8_to_utf16::convert_with_replacement<endian>(
                   input + pos, remaining, utf16_output + written);
      }
      valid_bytes = validation.input_count;
      if (valid_bytes != 0) {
        units = convert_valid_prefix<endian>(input + pos, valid_bytes,
                                             utf16_output + written);
      }
    }
    written += units;
    pos += valid_bytes;
    utf16_output[written] = scalar::utf16::replacement<endian>();
    written += 1;
    pos += scalar::utf8_to_utf16::maximal_subpart(input + pos, length - pos);
    replace_stray_continuations<endian>(input, length, pos, written,
                                        utf16_output);
    density.add_prefix(valid_bytes, units);
  }
  return written;
}
} // namespace

// Recorded errors are absolute byte indexes. The gaps between them are valid
// UTF-8, so conversion can use the unchecked kernel there. A tail past the
// stored errors, when more_errors is set, still has to be discovered.
template <endianness endian>
simdutf_really_inline size_t convert_using_locations(
    const char *input, size_t length, char16_t *utf16_output,
    const utf8_to_utf16_result &locations) noexcept {
  if (locations.error_count == 0 && !locations.more_errors) {
    return convert_valid_prefix<endian>(input, length, utf16_output);
  }
  size_t recorded = locations.error_count;
  bool more = locations.more_errors;
  if (recorded > utf8_to_utf16_result::max_errors) {
    recorded = utf8_to_utf16_result::max_errors;
    more = true;
  }
  size_t pos = 0;
  size_t written = 0;
  for (size_t i = 0; i < recorded; i++) {
    const size_t err = locations.error_offset[i];
    if (err < pos || err >= length) {
      return written + transcode_utf8_to_utf16_with_replacement<endian>(
                           input + pos, length - pos, utf16_output + written);
    }
    if (err > pos) {
      written += convert_valid_prefix<endian>(input + pos, err - pos,
                                              utf16_output + written);
    }
    utf16_output[written] = scalar::utf16::replacement<endian>();
    written += 1;
    const size_t skip =
        scalar::utf8_to_utf16::maximal_subpart(input + err, length - err);
    pos = err + skip;
  }
  if (pos > length) {
    return written;
  }
  if (!more) {
    if (pos < length) {
      written += convert_valid_prefix<endian>(input + pos, length - pos,
                                              utf16_output + written);
    }
    return written;
  }
  return written + transcode_utf8_to_utf16_with_replacement<endian>(
                       input + pos, length - pos, utf16_output + written);
}

namespace {
simdutf_never_inline utf8_to_utf16_result locate_utf8_errors(
    const char *input, size_t length, const utf8_result &first) noexcept {
  utf8_to_utf16_result out;
  utf8_result validation = first;
  size_t pos = 0;
  error_density density;
  while (pos < length) {
    if (density.dense() &&
        out.error_count == utf8_to_utf16_result::max_errors) {
      const size_t stretch = density.next_stretch(input + pos, length - pos);
      bool stretch_error = false;
      out.count += scalar::utf8_to_utf16::count_with_replacement(
          input + pos, stretch, stretch_error);
      if (stretch_error) {
        out.more_errors = true;
      }
      pos += stretch;
      continue;
    }
    if (pos != 0) {
      validation = validate_utf8_with_counts(input + pos, length - pos);
    }
    if (validation.error == error_code::SUCCESS) {
      out.count += validation.utf16_length();
      return out;
    }
    if (!is_utf8_validation_error(validation.error) ||
        validation.input_count >= length - pos) {
      out.count += scalar::utf8_to_utf16::count_with_replacement(input + pos,
                                                                 length - pos);
      out.more_errors = true;
      if (out.error == error_code::SUCCESS) {
        out.error = validation.error;
      }
      return out;
    }
    out.count += validation.utf16_length() + 1;
    if (out.error == error_code::SUCCESS) {
      out.error = validation.error;
    }
    const size_t err = pos + validation.input_count;
    const size_t skip =
        scalar::utf8_to_utf16::maximal_subpart(input + err, length - err);
    if (out.error_count < utf8_to_utf16_result::max_errors) {
      out.error_offset[out.error_count] = err;
      out.error_count += 1;
    } else {
      out.more_errors = true;
    }
    density.add_prefix(validation.input_count, validation.utf16_length());
    pos = err + skip;
    // Stray continuation bytes: one U+FFFD each, without a validation call
    // per byte (see replace_stray_continuations).
    while (pos < length && (uint8_t(input[pos]) & 0xC0) == 0x80) {
      out.count += 1;
      if (out.error_count < utf8_to_utf16_result::max_errors) {
        out.error_offset[out.error_count] = pos;
        out.error_count += 1;
      } else {
        out.more_errors = true;
      }
      pos += 1;
    }
  }
  return out;
}
} // namespace

simdutf_warn_unused utf8_to_utf16_result
utf16_length_from_utf8_with_replacement(const char *input,
                                        size_t length) noexcept {
  const utf8_result validation = validate_utf8_with_counts(input, length);
  if (validation.error != error_code::SUCCESS) {
    return locate_utf8_errors(input, length, validation);
  }
  utf8_to_utf16_result out;
  out.count = validation.utf16_length();
  return out;
}

simdutf_warn_unused size_t convert_utf8_to_utf16le_with_replacement(
    const char *input, size_t length, char16_t *utf16_output,
    const utf8_to_utf16_result &locations) noexcept {
  return convert_using_locations<endianness::LITTLE>(input, length,
                                                     utf16_output, locations);
}

simdutf_warn_unused size_t convert_utf8_to_utf16le_with_replacement(
    const char *input, size_t length, char16_t *utf16_output) noexcept {
  return transcode_utf8_to_utf16_with_replacement<endianness::LITTLE>(
      input, length, utf16_output);
}

simdutf_warn_unused size_t convert_utf8_to_utf16be_with_replacement(
    const char *input, size_t length, char16_t *utf16_output,
    const utf8_to_utf16_result &locations) noexcept {
  return convert_using_locations<endianness::BIG>(input, length, utf16_output,
                                                  locations);
}

simdutf_warn_unused size_t convert_utf8_to_utf16be_with_replacement(
    const char *input, size_t length, char16_t *utf16_output) noexcept {
  return transcode_utf8_to_utf16_with_replacement<endianness::BIG>(
      input, length, utf16_output);
}

simdutf_warn_unused size_t convert_utf8_to_utf16_with_replacement(
    const char *input, size_t length, char16_t *utf16_output,
    const utf8_to_utf16_result &locations) noexcept {
#if SIMDUTF_IS_BIG_ENDIAN
  return convert_utf8_to_utf16be_with_replacement(input, length, utf16_output,
                                                  locations);
#else
  return convert_utf8_to_utf16le_with_replacement(input, length, utf16_output,
                                                  locations);
#endif
}

simdutf_warn_unused size_t convert_utf8_to_utf16_with_replacement(
    const char *input, size_t length, char16_t *utf16_output) noexcept {
  return transcode_utf8_to_utf16_with_replacement<endianness::NATIVE>(
      input, length, utf16_output);
}

#endif // SIMDUTF_UTF8_TO_UTF16_WITH_REPLACEMENT_INL_H
