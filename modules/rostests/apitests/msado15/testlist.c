/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ADO connection activation and properties
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_Connection(void);
extern void func_ConnectionConfiguration(void);
extern void func_TransactionProperties(void);

const struct test winetest_testlist[] =
{
    { "Connection", func_Connection },
    { "ConnectionConfiguration", func_ConnectionConfiguration },
    { "TransactionProperties", func_TransactionProperties },
    { 0, 0 }
};
