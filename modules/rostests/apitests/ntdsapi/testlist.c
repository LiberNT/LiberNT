/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test list for ntdsapi.dll
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_DsBind(void);

const struct test winetest_testlist[] =
{
    { "DsBind", func_DsBind },
    { 0, 0 }
};
