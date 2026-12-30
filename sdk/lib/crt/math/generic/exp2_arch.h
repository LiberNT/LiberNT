/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Default floating-point behavior hooks for exp2 and exp2f
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <math.h>
static __inline void crt_exp2_hard_underflow(void)
{
}

static __inline void crt_exp2_exact_subnormal_result(void)
{
}

static __inline double crt_exp2_subnormal_result(double x, double two)
{
    static const volatile double Tiny = 1e-300;

    /* The underflow is rounded to double here: in x87 extended range
       Tiny * Tiny does not underflow. */
    volatile double Underflow = Tiny * Tiny;

    return pow(two, x) + Underflow;
}

static __inline int crt_exp2_tiny_input(double x, double *result)
{
    (void)x;
    (void)result;
    return 0;
}

static __inline void crt_exp2f_hard_underflow(void)
{
}

static __inline void crt_exp2f_exact_subnormal_result(void)
{
}

static __inline float crt_exp2f_subnormal_result(float x, float two)
{
    return powf(two, x);
}
