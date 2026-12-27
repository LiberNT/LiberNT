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
extern void func_WNetGetResourceParentW(void);
extern void func_WNetGetUser(void);
extern void func_WNetNames(void);
extern void func_WNetProviderLoad(void);
extern void func_WNetRestoreSingleConnectionW(void);
extern void func_WNetSetConnection(void);

const struct test winetest_testlist[] =
{
    { "WNetConnection", func_WNetConnection },
    { "WNetDialog", func_WNetDialog },
    { "WNetEnum", func_WNetEnum },
    { "WNetEnumError", func_WNetEnumError },
    { "WNetFormatNetworkName", func_WNetFormatNetworkName },
    { "WNetGetResourceParentW", func_WNetGetResourceParentW },
    { "WNetGetUser", func_WNetGetUser },
    { "WNetNames", func_WNetNames },
    { "WNetProviderLoad", func_WNetProviderLoad },
    { "WNetRestoreSingleConnectionW", func_WNetRestoreSingleConnectionW },
    { "WNetSetConnection", func_WNetSetConnection },
    { 0, 0 }
};
