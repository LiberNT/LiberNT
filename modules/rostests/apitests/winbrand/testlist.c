/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     System branding test list
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_format(void);

const struct test winetest_testlist[] =
{
    { "format", func_format },
    { NULL, NULL }
};
