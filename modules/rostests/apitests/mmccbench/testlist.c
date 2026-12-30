/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Register the mmccbench command and error-path tests
 * COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>
 *              Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_exitcode(void);
extern void func_wsfixture(void);
extern void func_ErrorPathCleanup(void);

const struct test winetest_testlist[] =
{
    { "exitcode", func_exitcode },
    { "wsfixture", func_wsfixture },
    { "ErrorPathCleanup", func_ErrorPathCleanup },
    { 0, 0 }
};
