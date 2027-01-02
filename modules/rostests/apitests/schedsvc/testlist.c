/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test list for schedsvc
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_RunjobOwnership(void);

const struct test winetest_testlist[] =
{
    { "RunjobOwnership", func_RunjobOwnership },
    { 0, 0 }
};
