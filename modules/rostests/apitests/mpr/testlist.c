/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list for mpr.dll
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_WNetConnection(void);
extern void func_WNetDialog(void);
extern void func_WNetEnum(void);
extern void func_WNetEnumError(void);
extern void func_WNetFormatNetworkName(void);

const struct test winetest_testlist[] =
{
    { "WNetConnection", func_WNetConnection },
    { "WNetDialog", func_WNetDialog },
    { "WNetEnum", func_WNetEnum },
    { "WNetEnumError", func_WNetEnumError },
    { "WNetFormatNetworkName", func_WNetFormatNetworkName },
    { 0, 0 }
};
