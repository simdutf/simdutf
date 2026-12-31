#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ < 15
  #pragma GCC pop_options
#endif

#if SIMDUTF_CAN_ALWAYS_RUN_RVV
// nothing needed.
#else
SIMDUTF_UNTARGET_REGION
#endif

#undef SIMDUTF_IMPLEMENTATION
