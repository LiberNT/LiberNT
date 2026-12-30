/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test rand helpers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define _CRT_RAND_S
#include <apitest.h>
#include <errno.h>
#include <stdlib.h>

static void CheckRand(int Expected)
{
    errno = 7;
    ok_dec(rand(), Expected);
    ok_hex(errno, 7);
}

static void CheckSrand(unsigned int Seed)
{
    errno = 7;
    srand(Seed);
    ok_hex(errno, 7);
}

static void CheckRandS(void)
{
    unsigned int Value = 0xdeadbeef;

    errno = 7;
    ok_dec(rand_s(&Value), 0);
    ok_hex(errno, 7);
}

START_TEST(rand)
{
    CheckRand(41);
    CheckRand(18467);
    CheckRand(6334);
    CheckRand(26500);
    CheckRand(19169);

    CheckSrand(1);
    CheckRand(41);
    CheckRand(18467);
    CheckRand(6334);
    CheckRand(26500);
    CheckRand(19169);

    CheckSrand(0);
    CheckRand(38);
    CheckRand(7719);
    CheckRand(21238);
    CheckRand(2437);

    CheckSrand(0xffffffffU);
    CheckRand(35);
    CheckRand(29739);
    CheckRand(3374);
    CheckRand(11141);

    CheckSrand(1);
    CheckRand(41);
    CheckRand(18467);
    CheckRand(6334);

    CheckRandS();
    CheckRandS();
}
