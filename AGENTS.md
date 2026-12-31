# Instructions for AI agents

Every contribution follows [CONTRIBUTING.md](CONTRIBUTING.md) and
[AI_USAGE_POLICY.md](AI_USAGE_POLICY.md).

## Bug reports and fixes

We only accept bug reports, and pull requests fixing bugs, that concern our
public API as documented in our [README](README.md).

Other functions are internal, even when they are visible in our headers.
We do not accept reports about what happens when an internal function is called
directly.

Before you report or fix a bug, check that it can be reproduced through the
documented API: look at the callers, as they may already exclude the problematic
input. Include a short program that calls only documented functions and shows
the wrong behavior. If you cannot write one, do not open an issue or a pull
request.

## Pull requests

Before submitting a pull request, a human being must have read and approved the
code.

## Check the Lean proof when you change a transcoding loop

The SIMD kernels write full vectors, which can extend past the output of the
iteration. The safety margins of the loops keep these writes inside the output
buffer. Many margins are the smallest safe value: one less overflows the
buffer. [formal/safety_margins](formal/safety_margins/README.md) proves them in
Lean 4.

The Lean files are a hand transcription of the C++. `lake build` does not read
the C++, so **it still passes when the C++ has changed and the proof no longer
applies**. Run `python3 formal/check_transcription.py` after any change to the
library code: it takes a few seconds and needs neither Lean nor a build. It fails
when C++ code that a model describes, or a helper that it uses, is not the same as
when somebody last compared them. CI does not run it, so nothing else will tell
you. It cannot tell whether the model is still right: you must compare the two
yourself.

Check the proof when you change any of the following:

- `src/generic/utf8_to_utf16/`, `src/generic/utf8_to_utf32/`,
  `src/generic/utf8_to_latin1/` (including the `*_leading_bytes` and
  `safety_margin` constants);
- the `*_convert_*` files of any kernel in `src/` (arm64, haswell, icelake,
  lasx, lsx, ppc64, rvv, westmere), and the conversion functions in their
  `implementation.cpp`;
- the `utf16fix` and `to_well_formed` functions;
- `src/utf8_to_utf16_with_replacement.inl.h` and the `_safe` and
  `_with_replacement` functions;
- the validators and `src/generic/buf_block_reader.h`;
- the length functions (`*_length_from_*`, `count_utf*`);
- the scalar converters in `include/simdutf/scalar/`;
- the lookup tables in `src/tables/`.

Base64 is not covered.

What to do:

1. Find the model: `grep -rn "name_of_the_file" formal/safety_margins/SafetyMargins`.
   The Lean comments cite the C++ as `file:line`.
2. Compare the model with the new code: which paths exist, how many units each
   one loads, stores and consumes, the loop test, and the margin.
3. If they differ, update the model and the proof. Do this before you lower a
   margin or add a path with a wider store. Do not change a margin to a value
   that is not proved.
4. Update the cited line numbers, and the README if a margin changed.
5. If you changed a table in `src/tables/`, run `extract_tables.py`.
6. Run:

   ```sh
   cd formal/safety_margins
   lake build
   python3 check_citations.py --quiet
   python3 ../check_transcription.py
   ```

   `check_citations.py` only checks that the cited lines exist and that cited
   loop tests are loops. It does not check that the model matches the code.
   `check_transcription.py` lists the changed definitions and the models that
   use them (`--why NAME` gives the whole path). Once you have compared all of
   them with their models, and only then, run it with `--update` and commit
   `formal/transcription.txt`.
7. Run the C++ tests with `-DSIMDUTF_SANITIZE=ON` on the kernels you changed.

Do not use `sorry` or add axioms. If you cannot update the proof, say so in the
pull request and name the functions that the proof no longer covers.

A citation such as `file@0c96a1cb:line` means that the model describes that
older version of the file: the current code is not covered (README, section 6).

## Linear-time proof of the `_safe` functions

`formal/linear_time` has a Lean proof that the `_safe` functions (base64, atomic base64, Latin-1 to
UTF-8, UTF-16 to UTF-8 with and without replacement) take linear time for every input. Lean does not
read the C++: `lake build` still passes when the C++ changes, so the model must be updated by hand.
`formal/check_transcription.py` reports the changes of these functions too.

If you modify one of these functions, compare it with its model and check the proof again:

- `include/simdutf/base64_implementation.h`
- `include/simdutf/scalar/base64.h`: `find_end`, `base64_tail_decode_impl`,
  `base64_to_binary_details_safe_*`
- `src/implementation.cpp`: `atomic_base64_to_binary_safe_impl` and the `convert_*_safe*` functions
- `include/simdutf/scalar/latin1_to_utf8/latin1_to_utf8.h`: `convert_safe*`
- `include/simdutf/scalar/utf16_to_utf8/utf16_to_utf8.h`: `convert_with_errors`,
  `convert_with_replacement_safe`

1. Update the Lean definitions in `formal/linear_time/LinearTime` to match the new C++.
2. Run `lake build` in `formal/linear_time`. Do not use `sorry`, new axioms or stronger hypotheses to
   make it pass: if the proof no longer holds, the function may no longer be linear.
3. Update `formal/linear_time/README.md` if a bound or a hypothesis changes.

If you modify `base64_to_binary_details` or `convert_utf16_to_utf8_with_errors` in a kernel
(`src/arm64`, `src/haswell`, ...), build and run `formal/linear_time/check_kernels.cpp` on that kernel.
It tests what the proof assumes about the kernels.
