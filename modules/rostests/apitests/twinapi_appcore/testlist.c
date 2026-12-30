/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list of twinapi_appcore_apitest
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_AppNotify(void);

const struct test winetest_testlist[] =
{
    { "AppNotify", func_AppNotify },
    { 0, 0 }
};
