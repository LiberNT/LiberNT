/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Register the driverquery command tests
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_formats(void);
extern void func_installation(void);
extern void func_options(void);

const struct test winetest_testlist[] =
{
    { "formats", func_formats },
    { "installation", func_installation },
    { "options", func_options },
    { 0, 0 }
};
