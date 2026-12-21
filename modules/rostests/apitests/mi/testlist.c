/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test list of the Management Infrastructure client tests
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_Association(void);
extern void func_ClassInfo(void);
extern void func_Client(void);
extern void func_ErrorDetails(void);
extern void func_LastResult(void);
extern void func_Method(void);
extern void func_OperationStart(void);
extern void func_Reference(void);
extern void func_Subscription(void);

const struct test winetest_testlist[] =
{
    { "Association", func_Association },
    { "ClassInfo", func_ClassInfo },
    { "Client", func_Client },
    { "ErrorDetails", func_ErrorDetails },
    { "LastResult", func_LastResult },
    { "Method", func_Method },
    { "OperationStart", func_OperationStart },
    { "Reference", func_Reference },
    { "Subscription", func_Subscription },
    { 0, 0 }
};
