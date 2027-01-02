/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list for cmd unit tests
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_complete(void);

const struct test winetest_testlist[] =
{
    { "complete", func_complete },
    { 0, 0 }
};
