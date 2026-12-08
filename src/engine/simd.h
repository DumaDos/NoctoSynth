// simd.h - 4-wide float SIMD for the NoctoSynth oscillator bank.
//
// SPDX-License-Identifier: MIT
//
// Written with clang/GCC vector extensions rather than raw intrinsics, so the SAME source runs
// on the desktop (SSE, for host_sim tests) and on the MPC, where the AArch64 compiler turns it
// into NEON instructions (fmul / fmla / fmls on 128-bit v-registers). Everything here is
// inline, allocation free and safe on the audio thread.

#ifndef NOCTO_SIMD_H
#define NOCTO_SIMD_H

#include <cstdint>

namespace ncs {

typedef float   v4f __attribute__((vector_size(16)));
typedef int32_t v4i __attribute__((vector_size(16)));

inline v4f splat(float x) { v4f v = {x, x, x, x}; return v; }
inline v4f vzero() { v4f v = {0.0f, 0.0f, 0.0f, 0.0f}; return v; }

inline v4f vselect(v4i mask, v4f a, v4f b)            // mask lane -1 -> a, 0 -> b
{
    return (v4f)((mask & (v4i)a) | (~mask & (v4i)b));
}
inline v4f vabs(v4f a) { const v4i m = {0x7fffffff, 0x7fffffff, 0x7fffffff, 0x7fffffff}; return (v4f)((v4i)a & m); }
inline v4f vmax(v4f a, v4f b) { return vselect(a > b, a, b); }
inline v4f vmin(v4f a, v4f b) { return vselect(a < b, a, b); }
inline v4f vclamp01(v4f a) { return vmin(vmax(a, vzero()), splat(1.0f)); }
inline bool vany(v4i m) { return (m[0] | m[1] | m[2] | m[3]) != 0; }
inline bool vall(v4i m) { return (m[0] & m[1] & m[2] & m[3]) != 0; }
inline float vhsum(v4f a) { return (a[0] + a[1]) + (a[2] + a[3]); }

// sin and cos of w for w in [0, pi] (a partial's phase step per sample is always in that range).
// x = w - pi/2 lies in [-pi/2, pi/2]; sin(w) = cos(x) and cos(w) = -sin(x), each from a Taylor
// polynomial whose truncation error is below 6e-8 on that interval. That is ~0.001 Hz of
// tuning error at 44.1 kHz; the tiny magnitude error is removed by renormalising the phasors.
inline void vsincos0pi(v4f w, v4f& s, v4f& c)
{
    const v4f x  = w - splat(1.57079632679f);
    const v4f x2 = x * x;
    // sin(x) to x^11
    v4f ps = splat(-2.50521084e-8f);
    ps = ps * x2 + splat(2.75573192e-6f);
    ps = ps * x2 + splat(-1.98412698e-4f);
    ps = ps * x2 + splat(8.33333333e-3f);
    ps = ps * x2 + splat(-1.66666667e-1f);
    ps = ps * x2 + splat(1.0f);
    const v4f sinx = ps * x;
    // cos(x) to x^12
    v4f pc = splat(2.08767570e-9f);
    pc = pc * x2 + splat(-2.75573192e-7f);
    pc = pc * x2 + splat(2.48015873e-5f);
    pc = pc * x2 + splat(-1.38888889e-3f);
    pc = pc * x2 + splat(4.16666667e-2f);
    pc = pc * x2 + splat(-0.5f);
    pc = pc * x2 + splat(1.0f);
    s = pc;
    c = -sinx;
}

// ---------------------------------------------------------------------------------------------
// Spectral processing helpers (log2 / exp2 domain). Used once per partial per control frame,
// never per sample.
// ---------------------------------------------------------------------------------------------
inline v4i vtoint(v4f x) { return __builtin_convertvector(x, v4i); }   // toward zero
inline v4f vtofloat(v4i x) { return __builtin_convertvector(x, v4f); }
inline v4f vfloor(v4f x)                                               // |x| < 2^31
{
    const v4f t = vtofloat(vtoint(x));
    return t - (v4f)((t > x) & (v4i)splat(1.0f));
}

// 2^x, relative error below 1e-7 (degree-5 fit on [0, 1)); x is clamped to [-126, 126].
inline v4f vexp2(v4f x)
{
    x = vmin(vmax(x, splat(-126.0f)), splat(126.0f));
    const v4f fl = vfloor(x);
    const v4f f = x - fl;
    v4f p = splat(1.876232945e-3f);
    p = p * f + splat(8.992584031e-3f);
    p = p * f + splat(5.582360446e-2f);
    p = p * f + splat(2.401545299e-1f);
    p = p * f + splat(6.931529682e-1f);
    p = p * f + splat(9.999999269e-1f);
    const v4i e = (vtoint(fl) + 127) << 23;
    return p * (v4f)e;
}

// log2(x) for x > 0 (smaller values are clamped to 1e-30). Mantissa folded into [0.707, 1.414),
// then the atanh series: absolute error about 1e-7.
inline v4f vlog2(v4f x)
{
    x = vmax(x, splat(1e-30f));
    const v4i b = (v4i)x;
    v4i e = ((b >> 23) & 0xFF) - 127;
    v4f m = (v4f)((b & 0x007FFFFF) | 0x3F800000);
    const v4i big = m > splat(1.41421356f);
    m = vselect(big, m * splat(0.5f), m);
    e = e - big;                                                       // big lanes are -1: e + 1
    const v4f t = (m - splat(1.0f)) / (m + splat(1.0f));
    const v4f t2 = t * t;
    v4f p = splat(0.41219858f);                                        // 2 / (7 ln 2)
    p = p * t2 + splat(0.57707801f);                                   // 2 / (5 ln 2)
    p = p * t2 + splat(0.96179669f);                                   // 2 / (3 ln 2)
    p = p * t2 + splat(2.88539008f);                                   // 2 / ln 2
    return p * t + vtofloat(e);
}

// Smooth max(0, x) in base 2: log2(1 + 2^x).
inline v4f vsoftplus2(v4f x)
{
    return vmax(x, vzero()) + vlog2(splat(1.0f) + vexp2(-vabs(x)));
}

} // namespace ncs

#endif // NOCTO_SIMD_H
