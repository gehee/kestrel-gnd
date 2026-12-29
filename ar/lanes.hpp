#pragma once
// Four figures at a time, in the processor's own vectors: for the corners of what is solid, of
// which there are thousands in a picture (ar/draw's Pen::corners).
#include <cmath>
#include <cstdint>
#if defined(__aarch64__)
#include <arm_neon.h>
#elif defined(__SSE2__)
#include <emmintrin.h>
#endif

namespace ar {

typedef float F4 __attribute__((vector_size(16)));
typedef int32_t I4 __attribute__((vector_size(16)));

inline F4 all4(float x) { return F4{ x, x, x, x }; }
inline F4 pick4(I4 m, F4 a, F4 b) { return (F4)((m & (I4)a) | (~m & (I4)b)); }   // a where m
inline F4 min4(F4 a, F4 b) { return pick4(a < b, a, b); }
inline F4 max4(F4 a, F4 b) { return pick4(a > b, a, b); }
inline F4 sqrt4(F4 a) {
#if defined(__aarch64__)
    return (F4)vsqrtq_f32((float32x4_t)a);
#elif defined(__SSE2__)
    return (F4)_mm_sqrt_ps((__m128)a);
#else
    return F4{ std::sqrt(a[0]), std::sqrt(a[1]), std::sqrt(a[2]), std::sqrt(a[3]) };
#endif
}
inline bool any4(I4 m) {
#if defined(__aarch64__)
    return vmaxvq_u32((uint32x4_t)m) != 0;
#elif defined(__SSE2__)
    return _mm_movemask_ps((__m128)m) != 0;
#else
    return (m[0] | m[1] | m[2] | m[3]) != 0;
#endif
}

}  // namespace ar
