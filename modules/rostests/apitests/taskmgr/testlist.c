/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Task Manager test list
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_cpuhistory(void);
extern void func_graphcontrol(void);

const struct test winetest_testlist[] =
{
    { "cpuhistory", func_cpuhistory },
    { "graphcontrol", func_graphcontrol },
    { 0, 0 }
};
