/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list of the tapi32.dll tests
 * COPYRIGHT:   Copyright 2026 Piery Garot <piery@garot.net>
 */

#define STANDALONE
#include <apitest.h>

extern void func_lineConfigDialogEdit(void);

const struct test winetest_testlist[] =
{
    { "lineConfigDialogEdit", func_lineConfigDialogEdit },
    { 0, 0 }
};
