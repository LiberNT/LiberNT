/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test list for vssapi.dll
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_FreeSnapshotProperties(void);

const struct test winetest_testlist[] =
{
    { "FreeSnapshotProperties", func_FreeSnapshotProperties },
    { 0, 0 }
};
