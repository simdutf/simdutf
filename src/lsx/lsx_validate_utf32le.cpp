const char32_t *lsx_validate_utf32le(const char32_t *input, size_t size) {
  const char32_t *end = input + size;

  __m128i offset = lsx_splat_u32(0xffff2000);
  __m128i standardoffsetmax = lsx_splat_u32(0xfffff7ff);
  __m128i standardmax = lsx_splat_u32(0x10ffff);
  __m128i currentmax = lsx_splat_u32(0);
  __m128i currentoffsetmax = lsx_splat_u32(0);

  while (input + 4 < end) {
    __m128i in = __lsx_vld(reinterpret_cast<const uint32_t *>(input), 0);
    currentmax = __lsx_vmax_wu(in, currentmax);
    // 0xD8__ + 0x2000 = 0xF8__ => 0xF8__ > 0xF7FF
    currentoffsetmax =
        __lsx_vmax_wu(__lsx_vadd_w(in, offset), currentoffsetmax);

    input += 4;
  }

  __m128i is_zero =
      __lsx_vxor_v(__lsx_vmax_wu(currentmax, standardmax), standardmax);
  if (__lsx_bnz_v(is_zero)) {
    return nullptr;
  }

  is_zero = __lsx_vxor_v(__lsx_vmax_wu(currentoffsetmax, standardoffsetmax),
                         standardoffsetmax);
  if (__lsx_bnz_v(is_zero)) {
    return nullptr;
  }

  return input;
}

#if SIMDUTF_FEATURE_UTF32
const result lsx_validate_utf32le_with_errors(const char32_t *input,
                                              size_t size) {
  const char32_t *start = input;
  const char32_t *end = input + size;

  __m128i offset = lsx_splat_u32(0xffff2000);
  __m128i standardoffsetmax = lsx_splat_u32(0xfffff7ff);
  __m128i standardmax = lsx_splat_u32(0x10ffff);
  __m128i currentmax = lsx_splat_u32(0);
  __m128i currentoffsetmax = lsx_splat_u32(0);

  while (static_cast<size_t>(end - input) > 16) {
    const uint32_t *p = reinterpret_cast<const uint32_t *>(input);
    const __m128i in0 = __lsx_vld(p, 0);
    const __m128i in1 = __lsx_vld(p, 16);
    const __m128i in2 = __lsx_vld(p, 32);
    const __m128i in3 = __lsx_vld(p, 48);
    const __m128i blockmax =
        __lsx_vmax_wu(__lsx_vmax_wu(in0, in1), __lsx_vmax_wu(in2, in3));
    const __m128i blockoffsetmax = __lsx_vmax_wu(
        __lsx_vmax_wu(__lsx_vadd_w(in0, offset), __lsx_vadd_w(in1, offset)),
        __lsx_vmax_wu(__lsx_vadd_w(in2, offset), __lsx_vadd_w(in3, offset)));
    const __m128i bad =
        __lsx_vor_v(__lsx_vslt_wu(standardmax, blockmax),
                    __lsx_vslt_wu(standardoffsetmax, blockoffsetmax));
    if (simdutf_unlikely(__lsx_bnz_v(bad))) {
      break;
    }
    input += 16;
  }

  while (input + 4 < end) {
    __m128i in = __lsx_vld(reinterpret_cast<const uint32_t *>(input), 0);
    currentmax = __lsx_vmax_wu(in, currentmax);
    currentoffsetmax =
        __lsx_vmax_wu(__lsx_vadd_w(in, offset), currentoffsetmax);

    __m128i is_zero =
        __lsx_vxor_v(__lsx_vmax_wu(currentmax, standardmax), standardmax);
    if (__lsx_bnz_v(is_zero)) {
      return result(error_code::TOO_LARGE, input - start);
    }

    is_zero = __lsx_vxor_v(__lsx_vmax_wu(currentoffsetmax, standardoffsetmax),
                           standardoffsetmax);
    if (__lsx_bnz_v(is_zero)) {
      return result(error_code::SURROGATE, input - start);
    }

    input += 4;
  }

  return result(error_code::SUCCESS, input - start);
}
#endif // SIMDUTF_FEATURE_UTF32
