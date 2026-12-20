/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list of the Windows Script Host object model tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_WshShellExec(void);
extern void func_WshShellRegDelete(void);

const struct test winetest_testlist[] =
{
    { "WshShellExec", func_WshShellExec },
    { "WshShellRegDelete", func_WshShellRegDelete },
    { 0, 0 }
};
