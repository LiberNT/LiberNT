/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for MulDiv
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "precomp.h"

START_TEST(MulDiv)
{
    static const struct
    {
        INT Number;
        INT Numerator;
        INT Denominator;
        INT Expected;
    } Tests[] =
    {
        { 6, 6, 6, 6 },
        { 0, MINLONG, 0, -1 },
        { MINLONG, 1, MINLONG, -1 },
        { MINLONG, MINLONG, 1, -1 },
        { 1, 1073741824, MINLONG, -1 },
        { -1, 1073741824, MINLONG, 1 },
        { MAXLONG, -MAXLONG, MAXLONG, -MAXLONG },
        { 3, 1, 2, 2 },
        { -3, 1, 2, -2 },
        { 3, 1, -2, -2 },
        { -5, 1, 3, -2 },
        { 1, 1, 0, -1 },
        { 65536, 65536, 2, -1 },
        { -65536, 65536, 2, -1 },
        { 65536, 32768, 1, -1 },
        { 65536, 32768, 2, 1073741824 },
        { -65536, 32768, 2, -1073741824 },
        { -65536, 32768, 1, -1 },
        { -2147483647 - 1, 1, 1, -1 },
        { -2147483647 - 1, 1, 2, -1 },
        { -2147483647 - 1, 2, 4, -1 },
        { -2147483647 - 1, -1, 2, -1 },
        { 1, -2147483647 - 1, -2147483647 - 1, -1 },
        { -2147483647 - 1, 0, 1, 0 },
        { 0, -2147483647 - 1, -1, 0 },
        { -2147483647, 1, 2, -1073741824 },
        { -2147483647, 1, 1, -2147483647 },
        { 1, -2147483647, -2147483647, 1 },
        { 5, 5, -2147483647 - 1, 0 },
        { 2147483647, 1, -2147483647 - 1, -1 },
        { 2147483647, 2, -2147483647 - 1, -2 },
        { 2147483647, 2147483647, 2147483647, 2147483647 },
    };
    DWORD i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        INT Result = MulDiv(Tests[i].Number, Tests[i].Numerator, Tests[i].Denominator);
        ok(Result == Tests[i].Expected,
           "MulDiv(%d, %d, %d) returned %d, expected %d\n",
           Tests[i].Number, Tests[i].Numerator, Tests[i].Denominator,
           Result, Tests[i].Expected);
    }
}
