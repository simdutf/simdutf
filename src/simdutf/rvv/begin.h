#define SIMDUTF_IMPLEMENTATION rvv

#if SIMDUTF_CAN_ALWAYS_RUN_RVV
// nothing needed.
#else
SIMDUTF_TARGET_RVV
#endif

#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ < 15
// GCC 14 may keep the address of a tail call in t1, and overwrite t1 when it
// frees the vector registers saved on the stack. It then jumps to a wrong
// address. We disable the tail calls in this kernel.
  #pragma GCC push_options
  #pragma GCC optimize("no-optimize-sibling-calls")
#endif
