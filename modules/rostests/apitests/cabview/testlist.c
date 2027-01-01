/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list of the cabinet folder
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_ExtractPaths(void);
extern void func_LongCabinetName(void);
extern void func_SplitCabinet(void);

const struct test winetest_testlist[] =
{
    { "ExtractPaths", func_ExtractPaths },
    { "LongCabinetName", func_LongCabinetName },
    { "SplitCabinet", func_SplitCabinet },
    { 0, 0 }
};
