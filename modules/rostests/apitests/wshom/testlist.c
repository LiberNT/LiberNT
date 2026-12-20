/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list of the Windows Script Host object model tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_WshShellExec(void);

const struct test winetest_testlist[] =
{
    { "WshShellExec", func_WshShellExec },
    { 0, 0 }
};
