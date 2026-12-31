# Linear time of the `_safe` functions

This Lean 4 development proves that the `_safe` functions take linear time for every input, every
size of the output buffer, every option and every last-chunk policy. They all call other functions
in a loop on the rest of the input, so a callee that looks at too much of it makes the whole
quadratic: this was the case of `atomic_base64_to_binary_safe` before #1176.

## Checking the proof

Install [elan](https://github.com/leanprover/elan), then:

```sh
cd formal/linear_time
lake build
```

It takes a few seconds and needs no other package. The build fails if a main theorem depends on
`sorry` or on an axiom other than the standard ones (`LinearTime/Axioms.lean`).

The proof makes hypotheses about the SIMD kernels. This program tests them on the kernels of the
machine, from the root of the repository:

```sh
c++ -std=c++17 -O2 -Iinclude -Isrc formal/linear_time/check_kernels.cpp src/simdutf.cpp -o check_kernels
./check_kernels
```

## Results

`n` is the length of the input. The table bounds abstract costs of the model. The scalar steps
have constant costs, and a call to a kernel is charged the number of units that it is given plus
one, except that `convert_utf16_to_utf8_with_errors` is charged `c + 1` when it reports an error
after `c` units. The conclusion is that the functions take linear time, if the kernels take a time
proportional to these charges. The bounds are not counts of the input units that the SIMD code
reads: a kernel may read some units more than once, or a block past the error that it reports. We
made no effort to get small constants.

| function | theorem | bound |
|---|---|---|
| `convert_latin1_to_utf8_safe`, `..._with_details` | `latin1_linear` | `18 n + 17` |
| `convert_utf16_to_utf8_safe` | `utf16_linear` | `6 n + 7` |
| `convert_utf16_to_utf8_safe_with_details` | `utf16_details_spec` | `6 c + 7`, `c` units consumed |
| `convert_utf16_to_utf8_with_replacement_safe` | `replacement_linear` | `8 n + 2` |
| `base64_to_binary_safe` | `safe_linear` | `182 n + 6200` |
| `atomic_base64_to_binary_safe` | `atomic_linear` | `561 n + 10300` |

`safe_spec` says more about `base64_to_binary_safe`: when a call stops because the output is full,
its cost is bounded by the input that it consumes, up to the next quantum, and by the size of the
output. It does not depend on the length of the rest of the input. This is why a caller that
decodes a long input into a small buffer, such as the atomic function, takes linear time.

## The model

| Lean file | C++ |
|---|---|
| `LinearTime/Scalar.lean` | `include/simdutf/scalar/base64.h`: `find_end`, `base64_tail_decode_impl`, `base64_to_binary_details_safe_*` |
| `LinearTime/Base64.lean` | `include/simdutf/base64_implementation.h`; `atomic_base64_to_binary_safe_impl` in `src/implementation.cpp` |
| `LinearTime/Transcode.lean` | the `_safe` loops of `src/implementation.cpp`; `convert_safe` in `scalar/latin1_to_utf8/latin1_to_utf8.h`; `convert_with_errors`, `convert_with_replacement_safe` in `scalar/utf16_to_utf8/utf16_to_utf8.h`; `convert_with_replacement_via` in `src/generic/utf16_to_utf8/utf16_to_utf8_with_replacement.h` |
| `LinearTime/ScalarKernel.lean` | none: a decoder that meets the hypotheses on the base64 kernels, so that they are not contradictory |

The main argument for base64: a pass may consume only a few characters of its window, because the
last quantum is cut, but the next pass that goes on gets past this window. Two consecutive passes
pay for a window.

## What is assumed

- The model is a transcription by hand of the control flow of the C++. Lean does not read the C++.
- A kernel takes linear time in the length that it is given.
- `Kernel` (`Base64.lean`): with `only_full_chunks`, `base64_to_binary_details` either stops right
  after a `=` with garbage accepted (as on `AAAA=AAA`), or leaves no full quantum in its window
  (with garbage accepted, before the first `=`), writes three bytes per quantum, and stops at the
  start, at the end or right after a base64 character.
- `Kernel16` (`Transcode.lean`): `convert_utf16_to_utf8_with_errors` stops near the first error.
  Otherwise `convert_utf16_to_utf8_with_replacement`, which calls it again after each lone
  surrogate, would be quadratic, and `convert_utf16_to_utf8_with_replacement_safe` with it.
- Integers do not overflow. The atomic function uses its buffer of 4096 bytes, not the smaller one
  of the fuzzers. The paths for constant evaluation are not covered.
