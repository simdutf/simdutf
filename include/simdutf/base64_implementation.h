#ifndef SIMDUTF_BASE64_IMPLEMENTATION_H
#define SIMDUTF_BASE64_IMPLEMENTATION_H

// this is not part of the public api

#include <type_traits> // for is_same

namespace simdutf {

template <typename chartype>
simdutf_warn_unused simdutf_constexpr23 result slow_base64_to_binary_safe_impl(
    const chartype *input, size_t length, char *output, size_t &outlen,
    base64_options options,
    last_chunk_handling_options last_chunk_options) noexcept {
  const bool ignore_garbage = (options & base64_default_accept_garbage) != 0;
  auto ri = simdutf::scalar::base64::find_end(input, length, options);
  size_t equallocation = ri.equallocation;
  size_t equalsigns = ri.equalsigns;
  length = ri.srclen;
  size_t full_input_length = ri.full_input_length;
  (void)full_input_length;
  if (length == 0) {
    outlen = 0;
    if (!ignore_garbage && equalsigns > 0) {
      return {INVALID_BASE64_CHARACTER, equallocation};
    }
    return {SUCCESS, 0};
  }

  // The parameters of base64_tail_decode_safe are:
  // - dst: the output buffer
  // - outlen: the size of the output buffer
  // - srcr: the input buffer
  // - length: the size of the input buffer
  // - padded_characters: the number of padding characters
  // - options: the options for the base64 decoder
  // - last_chunk_options: the options for the last chunk
  // The function will return the number of bytes written to the output buffer
  // and the number of bytes read from the input buffer.
  // The function will also return an error code if the input buffer is not
  // valid base64.
  full_result r = scalar::base64::base64_tail_decode_safe(
      output, outlen, input, length, equalsigns, options, last_chunk_options);
  r = scalar::base64::patch_tail_result(r, 0, 0, equallocation,
                                        full_input_length, last_chunk_options);
  outlen = r.output_count;
  if (!is_partial(last_chunk_options) && r.error == error_code::SUCCESS &&
      equalsigns > 0) {
    // additional checks
    if ((outlen % 3 == 0) || ((outlen % 3) + 1 + equalsigns != 4)) {
      r.error = error_code::INVALID_BASE64_CHARACTER;
    }
  }
  return {r.error, r.input_count}; // we cannot return r itself because it gets
                                   // converted to error/output_count
}

// One fast window. A window that reaches the end of the input uses the caller's
// last-chunk policy. Any earlier window stops on a full quantum.
template <typename chartype>
simdutf_really_inline simdutf_constexpr23 full_result base64_safe_decode_window(
    const chartype *input, size_t safe_input, char *output,
    base64_options options, bool done_with_partial,
    last_chunk_handling_options last_chunk_options) noexcept {
#if SIMDUTF_CPLUSPLUS23
  if consteval {
    return scalar::base64::base64_to_binary_details_impl(
        input, safe_input, output, options,
        done_with_partial
            ? last_chunk_options
            : simdutf::last_chunk_handling_options::only_full_chunks);
  } else
#endif
  {
    return get_active_implementation()->base64_to_binary_details(
        input, safe_input, output, options,
        done_with_partial
            ? last_chunk_options
            : simdutf::last_chunk_handling_options::only_full_chunks);
  }
}

// Repeat the fast path while it still writes bytes into a large output buffer.
// Not inlined: a short input returns from the first pass and must not carry
// this loop. Returns true when decoding is finished and `finished` is set.
// A pass that writes nothing has only seen ignorable characters; the rest of
// that run is skipped once. '=' is left for the decoder, so garbage mode still
// stops on the first padding character.
template <typename chartype>
simdutf_never_inline simdutf_constexpr23 bool base64_safe_repeat_fast_path(
    const chartype *input, size_t length, char *output, size_t &outlen,
    base64_options options,
    last_chunk_handling_options last_chunk_handling_options,
    bool decode_up_to_bad_char, bool ignore_garbage, full_result r,
    size_t &input_position, size_t &output_position,
    size_t &remaining_input_length, size_t &remaining_output_length,
    result &finished) noexcept {
  // Below this, the scalar tail is shorter than another decoder call.
  constexpr size_t min_fast_path_output = 192;
  while (true) {
    if (r.output_count == 0) {
      if (r.input_count == 0) {
        return false;
      }
      const size_t mark = input_position;
      while (input_position < length && input[input_position] != '=' &&
             base64_ignorable(input[input_position], options)) {
        input_position++;
      }
      remaining_input_length = length - input_position;
      if (input_position == mark) {
        return false;
      }
      if (input_position == length) {
        outlen = output_position;
        finished = {error_code::SUCCESS, input_position};
        return true;
      }
      if (remaining_output_length < min_fast_path_output) {
        return false;
      }
    } else if (r.input_count == 0 ||
               remaining_output_length < min_fast_path_output) {
      return false;
    }

    const size_t safe_input = detail::min(
        remaining_input_length,
        base64_length_from_binary(remaining_output_length / 3 * 3, options));
    const bool done_with_partial = (safe_input == remaining_input_length);
    r = base64_safe_decode_window(
        input + input_position, safe_input, output + output_position, options,
        done_with_partial, last_chunk_handling_options);
    simdutf_log_assert(r.input_count <= safe_input,
                       "You should not read more than safe_input");
    simdutf_log_assert(
        r.output_count <= remaining_output_length,
        "You should not write more than remaining_output_length");
    if (!done_with_partial && r.error == error_code::BASE64_INPUT_REMAINDER) {
      return false;
    }
    input_position += r.input_count;
    output_position += r.output_count;
    remaining_input_length -= r.input_count;
    remaining_output_length -= r.output_count;
    if (r.error != error_code::SUCCESS) {
      if (decode_up_to_bad_char &&
          r.error == error_code::INVALID_BASE64_CHARACTER) {
        finished = slow_base64_to_binary_safe_impl(input, length, output,
                                                   outlen, options,
                                                   last_chunk_handling_options);
        return true;
      }
      outlen = output_position;
      finished = {r.error, input_position};
      return true;
    }

    const bool stopped_at_padding = ignore_garbage && input_position > 0 &&
                                    input[input_position - 1] == '=';
    if (done_with_partial || stopped_at_padding) {
      if (input_position < length && !stopped_at_padding) {
        // An earlier pass stopped after a full chunk, possibly followed by
        // ignorable characters. This pass may have consumed nothing past
        // them, so we step back over them as a single call would have.
        while (input_position > 0 &&
               base64_ignorable(input[input_position - 1], options)) {
          input_position--;
        }
      }
      outlen = output_position;
      finished = {error_code::SUCCESS, input_position};
      return true;
    }
  }
}

template <typename chartype>
simdutf_warn_unused simdutf_constexpr23 result base64_to_binary_safe_impl(
    const chartype *input, size_t length, char *output, size_t &outlen,
    base64_options options,
    last_chunk_handling_options last_chunk_handling_options,
    bool decode_up_to_bad_char) noexcept {
  static_assert(std::is_same<chartype, char>::value ||
                    std::is_same<chartype, char16_t>::value,
                "Only char and char16_t are supported.");
  size_t remaining_input_length = length;
  size_t remaining_output_length = outlen;
  size_t input_position = 0;
  size_t output_position = 0;

  // The fast path decodes as much as the output buffer surely holds: as many
  // characters as an input without ignorable characters would need. This first
  // pass returns on its own. Further passes, for input that still leaves a
  // large output buffer, are a separate call.
  const size_t safe_input = detail::min(
      remaining_input_length,
      base64_length_from_binary(remaining_output_length / 3 * 3, options));
  const bool done_with_partial = (safe_input == remaining_input_length);
  full_result r = base64_safe_decode_window(
      input + input_position, safe_input, output + output_position, options,
      done_with_partial, last_chunk_handling_options);
  simdutf_log_assert(r.input_count <= safe_input,
                     "You should not read more than safe_input");
  simdutf_log_assert(r.output_count <= remaining_output_length,
                     "You should not write more than remaining_output_length");
  if (!done_with_partial &&
      r.error == simdutf::error_code::BASE64_INPUT_REMAINDER) {
    r = full_result(error_code::SUCCESS, 0, 0);
  }
  input_position += r.input_count;
  output_position += r.output_count;
  remaining_input_length -= r.input_count;
  remaining_output_length -= r.output_count;
  if (r.error != simdutf::error_code::SUCCESS) {
    // There is an error. We return.
    if (decode_up_to_bad_char &&
        r.error == error_code::INVALID_BASE64_CHARACTER) {
      return slow_base64_to_binary_safe_impl(
          input, length, output, outlen, options, last_chunk_handling_options);
    }
    outlen = output_position;
    return {r.error, input_position};
  }

  const bool ignore_garbage = (options & base64_default_accept_garbage) != 0;
  if (done_with_partial || (ignore_garbage && input_position > 0 &&
                            input[input_position - 1] == '=')) {
    // We are done. We have decoded everything.
    outlen = output_position;
    return {simdutf::error_code::SUCCESS, input_position};
  }
  // 192 matches base64_safe_repeat_fast_path. A smaller remainder is a scalar
  // tail. A pass that consumed input, including one that wrote nothing, is
  // continued there: a run of spaces is skipped once, then decoding resumes.
  constexpr size_t min_fast_path_output = 192;
  if (r.input_count != 0 && remaining_output_length >= min_fast_path_output) {
    result later{};
    if (base64_safe_repeat_fast_path(
            input, length, output, outlen, options, last_chunk_handling_options,
            decode_up_to_bad_char, ignore_garbage, r, input_position,
            output_position, remaining_input_length, remaining_output_length,
            later)) {
      return later;
    }
  }
  // We have decoded some data, but we still have some data to decode.
  // We need to decode the rest of the input buffer.
  r = simdutf::scalar::base64::base64_to_binary_details_safe_impl(
      input + input_position, remaining_input_length, output + output_position,
      remaining_output_length, options, last_chunk_handling_options);
  input_position += r.input_count;
  output_position += r.output_count;
  remaining_input_length -= r.input_count;
  remaining_output_length -= r.output_count;

  if (r.error != simdutf::error_code::SUCCESS) {
    // There is an error. We return.
    if (decode_up_to_bad_char &&
        r.error == error_code::INVALID_BASE64_CHARACTER) {
      return slow_base64_to_binary_safe_impl(
          input, length, output, outlen, options, last_chunk_handling_options);
    }
    outlen = output_position;
    return {r.error, input_position};
  }
  if (input_position < length && !(ignore_garbage && input_position > 0 &&
                                   input[input_position - 1] == '=')) {
    // We cannot process the entire input in one go, so we need to
    // process it in two steps: first the fast path, then the slow path.
    // In some cases, the processing might 'eat up' trailing ignorable
    // characters in the fast path, but that can be a problem.
    // suppose we have just white space followed by a single base64 character.
    // If we first process the white space with the fast path, it will
    // eat all of it. But, by the JavaScript standard, we should consume
    // no character. See
    // https://tc39.es/proposal-arraybuffer-base64/spec/#sec-frombase64
    while (input_position > 0 &&
           base64_ignorable(input[input_position - 1], options)) {
      input_position--;
    }
  }
  outlen = output_position;
  return {simdutf::error_code::SUCCESS, input_position};
}

} // namespace simdutf
#endif // SIMDUTF_BASE64_IMPLEMENTATION_H
