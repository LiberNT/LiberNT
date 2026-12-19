/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Windows Event Log test list
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_ChannelEnum(void);

const struct test winetest_testlist[] =
{
    { "ChannelEnum", func_ChannelEnum },
    { 0, 0 }
};
