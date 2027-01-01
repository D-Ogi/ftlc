#include_next <math.h>
#if !defined(__cplusplus) && defined(isnan)
#undef isnan
#define isnan(x) __builtin_isnan(x)
#endif
