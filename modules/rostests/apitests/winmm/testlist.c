/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     winmm API-test registration
 * COPYRIGHT:   Copyright 2026 Ostap Brehin <osbre@protonmail.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_defaultchange(void);
extern void func_mapper(void);
extern void func_openfirst(void);
extern void func_startupdefault(void);
extern void func_TimeApiHeader(void);
extern void func_TimeApiHeaderCxx(void);

const struct test winetest_testlist[] =
{
    { "defaultchange", func_defaultchange },
    { "mapper", func_mapper },
    { "openfirst", func_openfirst },
    { "startupdefault", func_startupdefault },
    { "TimeApiHeader", func_TimeApiHeader },
    { "TimeApiHeaderCxx", func_TimeApiHeaderCxx },
    { 0, 0 }
};
