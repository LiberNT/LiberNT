/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Register the mmccbench command tests
 * COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>
 */

#define STANDALONE
#include <apitest.h>

extern void func_exitcode(void);
extern void func_wsfixture(void);

const struct test winetest_testlist[] =
{
    { "exitcode", func_exitcode },
    { "wsfixture", func_wsfixture },
    { 0, 0 }
};
