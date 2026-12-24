// Tests, on the kernels of this machine, the hypotheses that the Lean proof
// makes about them: the structures Kernel (Base64.lean) and Kernel16
// (Transcode.lean). From the root of the repository:
//   c++ -std=c++17 -O2 -Iinclude -Isrc
//     formal/linear_time/check_kernels.cpp src/simdutf.cpp -o check_kernels
//   ./check_kernels
#include "simdutf.h"

#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include <sys/mman.h>
#include <unistd.h>

using namespace simdutf;

static size_t failures = 0;

static void fail(const implementation &impl, const char *what) {
  if (failures++ < 20) {
    printf("FAILURE %s: %s\n", std::string(impl.name()).c_str(), what);
  }
}

template <class C> static bool is_symbol(C c, base64_options o) {
  return base64_valid(c, o);
}

template <class C>
static void check_base64(const implementation &impl, size_t iterations) {
  std::mt19937_64 gen(1234);
  const base64_options options[] = {base64_default,
                                    base64_url,
                                    base64_default_accept_garbage,
                                    base64_url_accept_garbage,
                                    base64_default_or_url,
                                    base64_default_or_url_accept_garbage};
  for (size_t it = 0; it < iterations; it++) {
    const base64_options o = options[gen() % 6];
    const bool garbage = (o & base64_default_accept_garbage) != 0;
    const size_t w = 1 + gen() % (it % 8 ? 300 : 3000);
    const size_t density = gen() % 3 ? 1 + gen() % 40 : 1;
    const size_t rare = gen() % 4;
    std::vector<C> in(w);
    for (C &c : in) {
      c = C(gen() % density ? ' ' : "ABcd09xZ"[gen() % 8]);
      if (rare < 2 && gen() % 300 == 0) {
        c = C(rare ? '=' : '!');
      }
    }
    if (rare == 2 && w > 3) {
      in[w - 1 - gen() % 3] = C('=');
    }
    std::vector<char> out(w + 64);
    const full_result r = impl.base64_to_binary_details(
        in.data(), w, out.data(), o,
        last_chunk_handling_options::only_full_chunks);
    if (r.error == error_code::OUTPUT_BUFFER_TOO_SMALL) {
      fail(impl, "unexpected OUTPUT_BUFFER_TOO_SMALL");
    }
    if (r.error != error_code::SUCCESS) {
      continue;
    }
    const size_t n = r.input_count;
    if (n > w) {
      fail(impl, "inp_le");
      continue;
    }
    if (garbage && n > 0 && in[n - 1] == C('=')) {
      continue;
    }
    size_t before = 0, after = 0;
    for (size_t i = 0; i < n; i++) {
      before += is_symbol(in[i], o);
      if (garbage && in[i] == C('=')) {
        fail(impl, "full: '=' consumed");
      }
    }
    for (size_t i = n; i < w && !(garbage && in[i] == C('=')); i++) {
      after += is_symbol(in[i], o);
    }
    if (4 * r.output_count != 3 * before) {
      fail(impl, "full: output count");
    }
    if (after >= 4) {
      fail(impl, "full: a quantum is left in the window");
    }
    if (n != 0 && n != w && !is_symbol(in[n - 1], o)) {
      fail(impl, "ends");
    }
  }
}

// The input claims a length of a million units, but nothing after the first
// error (plus 256 units) is readable: a kernel that does not stop
// near the error crashes.
static void check_early_exit(const implementation &impl) {
  const size_t page = size_t(sysconf(_SC_PAGESIZE));
  const size_t readable = 4 * page;
  const size_t claimed = 1000000;
  const size_t guard = (claimed * sizeof(char16_t) + page - 1) / page * page;
  char *map = static_cast<char *>(mmap(nullptr, readable + guard,
                                       PROT_READ | PROT_WRITE,
                                       MAP_PRIVATE | MAP_ANON, -1, 0));
  if (map == MAP_FAILED) {
    fail(impl, "cannot map memory");
    return;
  }
  if (mprotect(map + readable, guard, PROT_NONE) != 0) {
    munmap(map, readable + guard);
    fail(impl, "cannot protect memory");
    return;
  }
  const char16_t fill[] = {u'a', u'\u00e9', u'\u4e00'};
  std::vector<char> out(3 * claimed + 64);
  for (int big = 0; big < 2; big++) {
    for (char16_t f : fill) {
      for (char16_t lone : {char16_t(0xD800), char16_t(0xDC00)}) {
        for (size_t at = 0; at < 600; at++) {
          const size_t units = at + 256;
          char16_t *in = reinterpret_cast<char16_t *>(map + readable) - units;
          const auto put = [&](size_t i, char16_t c) {
            unsigned char b[2] = {(unsigned char)(big ? c >> 8 : c & 0xff),
                                  (unsigned char)(big ? c & 0xff : c >> 8)};
            std::memcpy(in + i, b, 2);
          };
          for (size_t i = 0; i < units; i++) {
            put(i, i == at ? lone : f);
          }
          const result r = big ? impl.convert_utf16be_to_utf8_with_errors(
                                     in, claimed, out.data())
                               : impl.convert_utf16le_to_utf8_with_errors(
                                     in, claimed, out.data());
          if (r.error != error_code::SURROGATE || r.count != at) {
            fail(impl, "convert_utf16_to_utf8_with_errors: position");
          }
        }
      }
    }
  }
  munmap(map, readable + guard);
}

int main(int argc, char **argv) {
  const size_t iterations = argc > 1 ? std::stoull(argv[1]) : 1000000;
  for (const implementation *impl : get_available_implementations()) {
    if (!impl->supported_by_runtime_system()) {
      continue;
    }
    printf("%s\n", std::string(impl->name()).c_str());
    fflush(stdout);
    check_base64<char>(*impl, iterations);
    check_base64<char16_t>(*impl, iterations);
    check_early_exit(*impl);
  }
  printf("%zu failure(s)\n", failures);
  return failures == 0 ? 0 : 1;
}
