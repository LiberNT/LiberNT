/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Register DISM command-line tests
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_ServicingHelp(void);

const struct test winetest_testlist[] =
{
    { "ServicingHelp", func_ServicingHelp },
    { 0, 0 }
};
