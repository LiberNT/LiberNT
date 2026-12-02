/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover signed 64-bit timestamp differences
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <time.h>

START_TEST(difftime64)
{
    static const struct
    {
        __time64_t End;
        __time64_t Start;
        double Expected;
    } Cases[] =
    {
        {2147483650LL, 2147483647LL, 3.0},
        {2147483647LL, 2147483650LL, -3.0},
        {4102444800LL, 4102444800LL, 0.0},
        {4102444800LL, 1, 4102444799.0},
        {1, 4102444800LL, -4102444799.0},
    };

    for (unsigned int i = 0; i < _countof(Cases); ++i)
    {
        double Difference = _difftime64(Cases[i].End, Cases[i].Start);
        ok(Difference == Cases[i].Expected, "Case %u: got %.0f, expected %.0f\n",
           i, Difference, Cases[i].Expected);
    }
}
