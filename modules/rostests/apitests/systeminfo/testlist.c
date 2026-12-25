/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Register the systeminfo command tests
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_arguments(void);
extern void func_csv(void);
extern void func_headers(void);
extern void func_reportshape(void);
extern void func_installation(void);
extern void func_memory(void);
extern void func_table(void);

const struct test winetest_testlist[] =
{
    { "arguments", func_arguments },
    { "csv", func_csv },
    { "headers", func_headers },
    { "reportshape", func_reportshape },
    { "installation", func_installation },
    { "memory", func_memory },
    { "table", func_table },
    { 0, 0 }
};
