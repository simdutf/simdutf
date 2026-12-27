namespace simdutf {
namespace SIMDUTF_IMPLEMENTATION {
namespace {
namespace utf32 {

simdutf_really_inline bool validate(const char32_t *input, size_t size) {
  if (simdutf_unlikely(size == 0)) {
    // empty input is valid UTF-32. protect the implementation from
    // handling nullptr
    return true;
  }

  const char32_t *end = input + size;

  using vector_u32 = simd32<uint32_t>;

  const auto standardmax = vector_u32::splat(0x10ffff);
  const auto offset = vector_u32::splat(0xffff2000);
  const auto standardoffsetmax = vector_u32::splat(0xfffff7ff);
  auto currentmax = vector_u32::zero();
  auto currentoffsetmax = vector_u32::zero();

  constexpr size_t N = vector_u32::ELEMENTS;

  auto has_error = [&]() {
    const auto too_large = currentmax > standardmax;
    const auto surrogate = currentoffsetmax > standardoffsetmax;
    return (too_large | surrogate).any();
  };

  while (end - input >= 256) {
    for (size_t i = 0; i < 256; i += N) {
      auto in = vector_u32(input + i);
      if constexpr (!match_system(endianness::BIG)) {
        in.swap_bytes();
      }
      currentmax = max(currentmax, in);
      currentoffsetmax = max(currentoffsetmax, in + offset);
    }
    input += 256;
    if (has_error()) {
      return false;
    }
    currentmax = vector_u32::zero();
    currentoffsetmax = vector_u32::zero();
  }

  while (input + N < end) {
    auto in = vector_u32(input);
    if constexpr (!match_system(endianness::BIG)) {
      in.swap_bytes();
    }

    currentmax = max(currentmax, in);
    currentoffsetmax = max(currentoffsetmax, in + offset);
    input += N;
  }

  if (size >= N) {
    auto in = vector_u32(end - N);
    if constexpr (!match_system(endianness::BIG)) {
      in.swap_bytes();
    }
    currentmax = max(currentmax, in);
    currentoffsetmax = max(currentoffsetmax, in + offset);
    return !has_error();
  }

  if (has_error()) {
    return false;
  }

  return scalar::utf32::validate(input, end - input);
}

#if SIMDUTF_FEATURE_UTF32
simdutf_really_inline result validate_with_errors(const char32_t *input,
                                                  size_t size) {
  if (simdutf_unlikely(size == 0)) {
    // empty input is valid UTF-32. protect the implementation from
    // handling nullptr
    return result(error_code::SUCCESS, 0);
  }

  using vector_u32 = simd32<uint32_t>;
  constexpr size_t N = vector_u32::ELEMENTS;

  if (size <= N) {
    return scalar::utf32::validate_with_errors(input, size);
  }

  const char32_t *start = input;
  const char32_t *end = input + size;

  const auto standardmax = vector_u32::splat(0x10ffff + 1);
  const auto surrogate_mask = vector_u32::splat(0xfffff800);
  const auto surrogate_byte = vector_u32::splat(0x0000d800);

  const auto offset = vector_u32::splat(0xffff2000);
  const auto standardoffsetmax = vector_u32::splat(0xfffff7ff);
  const auto standardmax_inclusive = vector_u32::splat(0x10ffff);

  // An error in the first vector must not load the next three.
  {
    auto in = vector_u32(input);
    if constexpr (!match_system(endianness::BIG)) {
      in.swap_bytes();
    }

    const auto too_large = in >= standardmax;
    const auto surrogate = (in & surrogate_mask) == surrogate_byte;
    if (simdutf_unlikely((too_large | surrogate).any())) {
      return scalar::utf32::validate_with_errors(input, end - input);
    }
    input += N;
  }

  // Compare the count first. Forming input + 4 * N on a shorter buffer
  // steps past the one-past-the-end pointer.
  while (static_cast<size_t>(end - input) > 4 * N) {
    const auto in0 = vector_u32(input);
    const auto in1 = vector_u32(input + N);
    const auto in2 = vector_u32(input + 2 * N);
    const auto in3 = vector_u32(input + 3 * N);

    const auto currentmax = max(max(in0, in1), max(in2, in3));
    const auto currentoffsetmax =
        max(max(in0 + offset, in1 + offset), max(in2 + offset, in3 + offset));

    const auto bad = (currentmax > standardmax_inclusive) |
                     (currentoffsetmax > standardoffsetmax);
    if (simdutf_unlikely(bad.any())) {
      break;
    }

    input += 4 * N;
  }

  while (static_cast<size_t>(end - input) > N) {
    auto in = vector_u32(input);
    if constexpr (!match_system(endianness::BIG)) {
      in.swap_bytes();
    }

    const auto too_large = in >= standardmax;
    const auto surrogate = (in & surrogate_mask) == surrogate_byte;

    const auto combined = too_large | surrogate;
    if (simdutf_unlikely(combined.any())) {
      const size_t consumed = input - start;
      auto sr = scalar::utf32::validate_with_errors(input, end - input);
      sr.count += consumed;

      return sr;
    }

    input += N;
  }

  {
    auto in = vector_u32(end - N);
    if constexpr (!match_system(endianness::BIG)) {
      in.swap_bytes();
    }
    const auto bad =
        (in > standardmax_inclusive) | ((in + offset) > standardoffsetmax);
    if (!bad.any()) {
      return result(error_code::SUCCESS, size);
    }
  }

  const size_t consumed = input - start;
  auto sr = scalar::utf32::validate_with_errors(input, end - input);
  sr.count += consumed;

  return sr;
}
#endif // SIMDUTF_FEATURE_UTF32

} // namespace utf32
} // unnamed namespace
} // namespace SIMDUTF_IMPLEMENTATION
} // namespace simdutf
