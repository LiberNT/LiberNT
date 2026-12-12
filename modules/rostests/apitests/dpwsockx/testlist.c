/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test list for the DirectPlay winsock provider
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_OverlappedDrain(void);

const struct test winetest_testlist[] =
{
    { "OverlappedDrain", func_OverlappedDrain },
    { 0, 0 }
};
