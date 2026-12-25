/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list of the wofutil.dll tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_wofutil(void);

const struct test winetest_testlist[] =
{
    { "wofutil", func_wofutil },
    { 0, 0 }
};
