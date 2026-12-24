/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     dmloader API-test registration
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_DefaultCollection(void);

const struct test winetest_testlist[] =
{
    { "DefaultCollection", func_DefaultCollection },
    { 0, 0 }
};
