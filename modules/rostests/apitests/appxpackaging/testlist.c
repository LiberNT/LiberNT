/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list for appxpackaging.dll
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_appxpackaging(void);

const struct test winetest_testlist[] =
{
    { "appxpackaging", func_appxpackaging },
    { 0, 0 }
};
