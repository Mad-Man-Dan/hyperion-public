// prefetch.h -- a hint that memory will be read soon. It changes nothing but the time a
// later read takes.
#ifndef HX_PREFETCH_H
#define HX_PREFETCH_H

#if defined(_MSC_VER)
#include <xmmintrin.h>
#define HX_PREFETCH(p) _mm_prefetch(reinterpret_cast<const char *>(p), _MM_HINT_T0)
#else
#define HX_PREFETCH(p) __builtin_prefetch(p)
#endif

#endif
