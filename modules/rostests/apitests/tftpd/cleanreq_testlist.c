/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list for the TFTP daemon request-cleanup tests
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_CleanReq(void);

const struct test winetest_testlist[] =
{
    { "CleanReq", func_CleanReq },
    { 0, 0 }
};
