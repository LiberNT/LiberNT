/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for stdlib pseudo-random generation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>

static void CheckSequence(const char *Label,
                          unsigned int Seed,
                          int ExpectedFirst,
                          int ExpectedSecond,
                          int ExpectedThird)
{
    int First;
    int Second;
    int Third;

    errno = 7;
    srand(Seed);
    ok(errno == 7, "%s srand errno=%d, expected 7\n", Label, errno);
    First = rand();
    Second = rand();
    Third = rand();
    ok(First == ExpectedFirst, "%s first=%d, expected %d\n", Label, First, ExpectedFirst);
    ok(Second == ExpectedSecond, "%s second=%d, expected %d\n", Label, Second, ExpectedSecond);
    ok(Third == ExpectedThird, "%s third=%d, expected %d\n", Label, Third, ExpectedThird);
    ok(errno == 7, "%s rand errno=%d, expected 7\n", Label, errno);
}

START_TEST(stdlib_rand)
{
    CheckSequence("seed1", 1, 41, 18467, 6334);
    CheckSequence("seed1again", 1, 41, 18467, 6334);
    CheckSequence("seed0", 0, 38, 7719, 21238);
    CheckSequence("seed12345", 12345, 7584, 19164, 25795);
    CheckSequence("seedffffffff", 0xffffffffu, 35, 29739, 3374);
}
