/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list of the filter graph API tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_FilterGraphPosition(void);

const struct test winetest_testlist[] =
{
    { "FilterGraphPosition", func_FilterGraphPosition },
    { 0, 0 }
};
