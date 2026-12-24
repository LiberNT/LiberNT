/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     msvcp60 test list
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_CharTraits(void);
extern void func_DataExports(void);
extern void func_OldNames(void);

const struct test winetest_testlist[] =
{
    { "CharTraits", func_CharTraits },
    { "DataExports", func_DataExports },
    { "OldNames", func_OldNames },
    { 0, 0 }
};
