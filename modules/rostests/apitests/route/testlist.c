/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     route apitest list
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_adaptersort(void);

const struct test winetest_testlist[] =
{
    { "adaptersort", func_adaptersort },
    { 0, 0 }
};
