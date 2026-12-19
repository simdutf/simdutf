
const char32_t *arm_validate_utf32le(const char32_t *input, size_t size) {
  const char32_t *end = input + size;

  const uint32x4_t standardmax = vmovq_n_u32(0x10ffff);
  const uint32x4_t offset = vmovq_n_u32(0xffff2000);
  const uint32x4_t standardoffsetmax = vmovq_n_u32(0xfffff7ff);
  uint32x4_t currentmax = vmovq_n_u32(0x0);
  uint32x4_t currentoffsetmax = vmovq_n_u32(0x0);

  auto has_error = [&]() {
    const uint32x4_t too_large = vcgtq_u32(currentmax, standardmax);
    const uint32x4_t surrogate = vcgtq_u32(currentoffsetmax, standardoffsetmax);
    return any_lane_set(vreinterpretq_u16_u32(vorrq_u32(too_large, surrogate)));
  };

  while (end - input >= 256) {
    for (size_t i = 0; i < 256; i += 4) {
      const uint32x4_t in =
          vld1q_u32(reinterpret_cast<const uint32_t *>(input + i));
      currentmax = vmaxq_u32(in, currentmax);
      currentoffsetmax = vmaxq_u32(vaddq_u32(in, offset), currentoffsetmax);
    }
    input += 256;
    if (has_error()) {
      return nullptr;
    }
    currentmax = vmovq_n_u32(0x0);
    currentoffsetmax = vmovq_n_u32(0x0);
  }
  while (end - input >= 4) {
    const uint32x4_t in = vld1q_u32(reinterpret_cast<const uint32_t *>(input));
    currentmax = vmaxq_u32(in, currentmax);
    currentoffsetmax = vmaxq_u32(vaddq_u32(in, offset), currentoffsetmax);
    input += 4;
  }

  if (has_error()) {
    return nullptr;
  }

  return input;
}

#if SIMDUTF_FEATURE_UTF32
const result arm_validate_utf32le_with_errors(const char32_t *input,
                                              size_t size) {
  const char32_t *start = input;
  const char32_t *end = input + size;

  const uint32x4_t standardmax = vmovq_n_u32(0x10ffff);
  const uint32x4_t offset = vmovq_n_u32(0xffff2000);
  const uint32x4_t standardoffsetmax = vmovq_n_u32(0xfffff7ff);
  uint32x4_t currentmax = vmovq_n_u32(0x0);
  uint32x4_t currentoffsetmax = vmovq_n_u32(0x0);

  // Run one chunk: accumulate maxima over chunk_size code points
  // starting at chunk_start. Returns true and sets error on failure.
  const auto test_chunk = [&](size_t chunk_size, const char32_t *chunk_start,
                              result &error) -> bool {
    for (size_t i = 0; i < chunk_size; i += 4) {
      const uint32x4_t in =
          vld1q_u32(reinterpret_cast<const uint32_t *>(chunk_start + i));
      currentmax = vmaxq_u32(in, currentmax);
      currentoffsetmax = vmaxq_u32(vaddq_u32(in, offset), currentoffsetmax);
    }
    const uint32x4_t too_large = vcgtq_u32(currentmax, standardmax);
    const uint32x4_t surrogate = vcgtq_u32(currentoffsetmax, standardoffsetmax);
    if (!any_lane_set(vreinterpretq_u16_u32(vorrq_u32(too_large, surrogate)))) {
      currentmax = vmovq_n_u32(0x0);
      currentoffsetmax = vmovq_n_u32(0x0);
      return false;
    }
    error = any_lane_set(vreinterpretq_u16_u32(too_large))
                ? result(error_code::TOO_LARGE, chunk_start - start)
                : result(error_code::SURROGATE, chunk_start - start);
    return true;
  };

  // fast path for early errors - test every 16 code points for the
  // first 256, then once per 32.
  size_t early = 256;
  result error = result(error_code::SUCCESS, 0);
  while (early >= 16 && end - input >= 16) {
    if (test_chunk(16, input, error)) {
      return error;
    }
    input += 16;
    early -= 16;
  }
  while (end - input >= 32) {
    if (test_chunk(32, input, error)) {
      return error;
    }
    input += 32;
  }
  while (end - input >= 4) {
    if (test_chunk(4, input, error)) {
      return error;
    }
    input += 4;
  }

  return result(error_code::SUCCESS, input - start);
}
#endif // SIMDUTF_FEATURE_UTF32
