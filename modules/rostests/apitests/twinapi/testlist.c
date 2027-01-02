/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list of twinapi_apitest
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_FrameworkInputPane(void);
extern void func_VirtualDesktopManager(void);

const struct test winetest_testlist[] =
{
    { "FrameworkInputPane", func_FrameworkInputPane },
    { "VirtualDesktopManager", func_VirtualDesktopManager },
    { 0, 0 }
};
