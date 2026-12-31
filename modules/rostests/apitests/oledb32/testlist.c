/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     OLE DB core component tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_Convert(void);
extern void func_DataInitialize(void);
extern void func_Enumerator(void);
extern void func_ErrorInfo(void);
extern void func_Pool(void);
extern void func_Prompt(void);
extern void func_RowPosition(void);
extern void func_Rowset(void);

const struct test winetest_testlist[] =
{
    { "Convert", func_Convert },
    { "DataInitialize", func_DataInitialize },
    { "Enumerator", func_Enumerator },
    { "ErrorInfo", func_ErrorInfo },
    { "Pool", func_Pool },
    { "Prompt", func_Prompt },
    { "RowPosition", func_RowPosition },
    { "Rowset", func_Rowset },
    { 0, 0 }
};
