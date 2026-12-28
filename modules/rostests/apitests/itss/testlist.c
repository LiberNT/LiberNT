/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list for itss_apitest
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_HelpFiles(void);

const struct test winetest_testlist[] =
{
    { "HelpFiles", func_HelpFiles },
    { 0, 0 }
};
