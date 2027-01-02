/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Software licensing genuine state test list
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_SLIsGenuineLocal(void);

const struct test winetest_testlist[] =
{
    { "SLIsGenuineLocal", func_SLIsGenuineLocal },
    { NULL, NULL }
};
