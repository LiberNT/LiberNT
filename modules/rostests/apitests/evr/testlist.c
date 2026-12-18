/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list for the EVR API tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_FilterPresenterClock(void);
extern void func_FilterRenderService(void);

const struct test winetest_testlist[] =
{
    { "FilterPresenterClock", func_FilterPresenterClock },
    { "FilterRenderService", func_FilterRenderService },
    { 0, 0 }
};
