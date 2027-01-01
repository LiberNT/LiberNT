/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Antimalware Scan Interface test list
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_amsi(void);

const struct test winetest_testlist[] =
{
    { "amsi", func_amsi },
    { NULL, NULL }
};
