template <bool insert_line_feeds>
size_t encode_base64_rvv(char *dst, const char *src, size_t srclen,
                         base64_options options,
                         size_t line_length = simdutf::default_line_length) {
  size_t offset = 0;
  if constexpr (insert_line_feeds) {
    if (line_length < 4) {
      line_length = 4;
    }
  }

  static constexpr uint8_t table_standard[64] = {
      'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L', 'M',
      'N', 'O', 'P', 'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X', 'Y', 'Z',
      'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 'i', 'j', 'k', 'l', 'm',
      'n', 'o', 'p', 'q', 'r', 's', 't', 'u', 'v', 'w', 'x', 'y', 'z',
      '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', '+', '/',
  };
  static constexpr uint8_t table_url[64] = {
      'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L', 'M',
      'N', 'O', 'P', 'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X', 'Y', 'Z',
      'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 'i', 'j', 'k', 'l', 'm',
      'n', 'o', 'p', 'q', 'r', 's', 't', 'u', 'v', 'w', 'x', 'y', 'z',
      '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', '-', '_',
  };

  const uint8_t *table = (options & base64_url) ? table_url : table_standard;
  uint8_t *out = (uint8_t *)dst;

  size_t triplets = srclen / 3;
  size_t i = 0;

  while (triplets > 0) {
    size_t max_vl = triplets;
    if constexpr (insert_line_feeds) {
      size_t max_per_line = line_length / 4;
      if (max_per_line < max_vl)
        max_vl = max_per_line;
    }
    size_t vl = __riscv_vsetvl_e8m2(max_vl);
    if (vl == 0)
      break;

    // 3-way deinterleaved load: a[k]=src[3k], b[k]=src[3k+1], c[k]=src[3k+2]
    const vuint8m2x3_t abc =
        __riscv_vlseg3e8_v_u8m2x3((const uint8_t *)src + i, vl);
    vuint8m2_t a = __riscv_vget_v_u8m2x3_u8m2(abc, 0);
    vuint8m2_t b = __riscv_vget_v_u8m2x3_u8m2(abc, 1);
    vuint8m2_t c = __riscv_vget_v_u8m2x3_u8m2(abc, 2);

    // Extract 6-bit indices from each triplet
    vuint8m2_t idx0 = __riscv_vsrl_vx_u8m2(a, 2, vl);
    vuint8m2_t idx1 = __riscv_vand_vx_u8m2(
        __riscv_vor_vv_u8m2(__riscv_vsll_vx_u8m2(a, 4, vl),
                            __riscv_vsrl_vx_u8m2(b, 4, vl), vl),
        0x3F, vl);
    vuint8m2_t idx2 = __riscv_vand_vx_u8m2(
        __riscv_vor_vv_u8m2(__riscv_vsll_vx_u8m2(b, 2, vl),
                            __riscv_vsrl_vx_u8m2(c, 6, vl), vl),
        0x3F, vl);
    vuint8m2_t idx3 = __riscv_vand_vx_u8m2(c, 0x3F, vl);

    // Table lookup: map 6-bit indices to base64 characters
    vuint8m2_t out0 = __riscv_vluxei8_v_u8m2(table, idx0, vl);
    vuint8m2_t out1 = __riscv_vluxei8_v_u8m2(table, idx1, vl);
    vuint8m2_t out2 = __riscv_vluxei8_v_u8m2(table, idx2, vl);
    vuint8m2_t out3 = __riscv_vluxei8_v_u8m2(table, idx3, vl);

    size_t chunk = vl * 4;

    if constexpr (insert_line_feeds) {
      if (offset >= line_length) {
        *out++ = '\n';
        offset = 0;
      }

      // 4-way interleaved store
#if defined(__clang__) && __clang_major__ < 18
      // Clang 17 does not provide tuple vundefined intrinsics.
      vuint8m2x4_t output_tuple{};
#else
      vuint8m2x4_t output_tuple = __riscv_vundefined_u8m2x4();
#endif
      output_tuple = __riscv_vset_v_u8m2_u8m2x4(output_tuple, 0, out0);
      output_tuple = __riscv_vset_v_u8m2_u8m2x4(output_tuple, 1, out1);
      output_tuple = __riscv_vset_v_u8m2_u8m2x4(output_tuple, 2, out2);
      output_tuple = __riscv_vset_v_u8m2_u8m2x4(output_tuple, 3, out3);
      __riscv_vsseg4e8_v_u8m2x4(out, output_tuple, vl);

      if (offset + chunk <= line_length) {
        out += chunk;
        offset += chunk;
      } else {
        size_t before = line_length - offset;
        size_t after = chunk - before;
        std::memmove(out + before + 1, out + before, after);
        out[before] = '\n';
        offset = after;
        out += chunk + 1;
      }
    } else {
      // 4-way interleaved store
#if defined(__clang__) && __clang_major__ < 18
      // Clang 17 does not provide tuple vundefined intrinsics.
      vuint8m2x4_t output_tuple{};
#else
      vuint8m2x4_t output_tuple = __riscv_vundefined_u8m2x4();
#endif
      output_tuple = __riscv_vset_v_u8m2_u8m2x4(output_tuple, 0, out0);
      output_tuple = __riscv_vset_v_u8m2_u8m2x4(output_tuple, 1, out1);
      output_tuple = __riscv_vset_v_u8m2_u8m2x4(output_tuple, 2, out2);
      output_tuple = __riscv_vset_v_u8m2_u8m2x4(output_tuple, 3, out3);
      __riscv_vsseg4e8_v_u8m2x4(out, output_tuple, vl);
      out += chunk;
    }

    triplets -= vl;
    i += vl * 3;
  }

  out += scalar::base64::tail_encode_base64_impl<insert_line_feeds>(
      (char *)out, src + i, srclen - i, options, line_length, offset);

  return (size_t)((char *)out - dst);
}

size_t encode_base64(char *dst, const char *src, size_t srclen,
                     base64_options options) {
  return encode_base64_rvv<false>(dst, src, srclen, options);
}

static full_result
decode_base64_rvv(const char *input, size_t length, char *output,
                  base64_options options,
                  last_chunk_handling_options last_chunk_options) noexcept {
  const uint8_t *table =
      (options & base64_default_or_url)
          ? tables::base64::to_base64_default_or_url_value
          : ((options & base64_url) ? tables::base64::to_base64_url_value
                                    : tables::base64::to_base64_value);
  const uint8_t *src = reinterpret_cast<const uint8_t *>(input);
  uint8_t *dst = reinterpret_cast<uint8_t *>(output);

  size_t i = 0;
  size_t o = 0;
  size_t quads = length / 4;

  while (quads > 0) {
    size_t vl = __riscv_vsetvl_e8m2(quads);
    vuint8m2_t c0 = __riscv_vlse8_v_u8m2(src + i, 4, vl);
    vuint8m2_t c1 = __riscv_vlse8_v_u8m2(src + i + 1, 4, vl);
    vuint8m2_t c2 = __riscv_vlse8_v_u8m2(src + i + 2, 4, vl);
    vuint8m2_t c3 = __riscv_vlse8_v_u8m2(src + i + 3, 4, vl);

    vuint8m2_t v0 = __riscv_vluxei8_v_u8m2(table, c0, vl);
    vuint8m2_t v1 = __riscv_vluxei8_v_u8m2(table, c1, vl);
    vuint8m2_t v2 = __riscv_vluxei8_v_u8m2(table, c2, vl);
    vuint8m2_t v3 = __riscv_vluxei8_v_u8m2(table, c3, vl);

    vuint8m2_t any = __riscv_vor_vv_u8m2(__riscv_vor_vv_u8m2(v0, v1, vl),
                                         __riscv_vor_vv_u8m2(v2, v3, vl), vl);
    vbool4_t bad = __riscv_vmsgtu_vx_u8m2_b4(any, 63, vl);
    if (__riscv_vfirst_m_b4(bad, vl) >= 0) {
      break;
    }

    vuint8m2_t out0 = __riscv_vor_vv_u8m2(__riscv_vsll_vx_u8m2(v0, 2, vl),
                                          __riscv_vsrl_vx_u8m2(v1, 4, vl), vl);
    vuint8m2_t out1 = __riscv_vor_vv_u8m2(__riscv_vsll_vx_u8m2(v1, 4, vl),
                                          __riscv_vsrl_vx_u8m2(v2, 2, vl), vl);
    vuint8m2_t out2 =
        __riscv_vor_vv_u8m2(__riscv_vsll_vx_u8m2(v2, 6, vl), v3, vl);

    __riscv_vsse8_v_u8m2(dst + o, 3, out0, vl);
    __riscv_vsse8_v_u8m2(dst + o + 1, 3, out1, vl);
    __riscv_vsse8_v_u8m2(dst + o + 2, 3, out2, vl);

    i += vl * 4;
    o += vl * 3;
    quads -= vl;
  }

  if (i == length) {
    return {error_code::SUCCESS, length, o};
  }

  full_result tail = simdutf::scalar::base64::base64_to_binary_details_impl(
      input + i, length - i, output + o, options, last_chunk_options);
  tail.input_count += i;
  tail.output_count += o;
  return tail;
}
