/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     List of the cryptui tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_DigitalSign(void);

const struct test winetest_testlist[] =
{
    { "DigitalSign", func_DigitalSign },
    { 0, 0 }
};
