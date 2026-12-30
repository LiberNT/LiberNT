/*
 * PROJECT:     LiberNT web engine build
 * LICENSE:     MIT (https://spdx.org/licenses/MIT.html)
 * PURPOSE:     Load libstdc++ before the SAL annotations, keep one math.h and the C99 math its users need in std
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#if defined(__GNUC__) && !defined(__clang__) && defined(__cplusplus)
#include <cstdlib>
#include <cmath>
#pragma push_macro("__pre")
#undef __pre
#include <regex>
#pragma pop_macro("__pre")
#define _INC_MATH
#ifndef _GLIBCXX_USE_C99_MATH_FUNCS
namespace std
{
using ::round;
inline double nearbyint(double value) { return __builtin_nearbyint(value); }
inline float nearbyint(float value) { return __builtin_nearbyintf(value); }
inline long lround(double value) { return __builtin_lround(value); }
inline long lround(float value) { return __builtin_lroundf(value); }
inline double cbrt(double value) { return __builtin_cbrt(value); }
inline double hypot(double x, double y) { return ::_hypot(x, y); }
inline float hypot(float x, float y) { return static_cast<float>(::_hypot(x, y)); }
inline bool isnan(float value) { return __builtin_isnan(value); }
inline bool isnan(double value) { return __builtin_isnan(value); }
inline bool isfinite(float value) { return __builtin_isfinite(value); }
inline bool isfinite(double value) { return __builtin_isfinite(value); }
inline bool isfinite(long double value) { return __builtin_isfinite(value); }
}
#endif
#include <sal.h>
#undef __valid
#endif
