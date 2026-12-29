/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     List of the icacls tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_icacls(void);

const struct test winetest_testlist[] =
{
    { "icacls", func_icacls },
    { 0, 0 }
};
