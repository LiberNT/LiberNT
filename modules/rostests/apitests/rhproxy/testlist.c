/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list for the Resource Hub proxy API tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_rhproxy(void);

const struct test winetest_testlist[] =
{
    { "rhproxy", func_rhproxy },
    { 0, 0 }
};
