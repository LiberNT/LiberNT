/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ADO connection activation and properties
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_Parameters(void);
extern void func_Command(void);
extern void func_Connection(void);
extern void func_ConnectionConfiguration(void);
extern void func_TransactionProperties(void);
extern void func_ConnectionErrors(void);
extern void func_Stream(void);
extern void func_RecordsetConfiguration(void);

const struct test winetest_testlist[] =
{
    { "Parameters", func_Parameters },
    { "Command", func_Command },
    { "Connection", func_Connection },
    { "ConnectionConfiguration", func_ConnectionConfiguration },
    { "TransactionProperties", func_TransactionProperties },
    { "ConnectionErrors", func_ConnectionErrors },
    { "Stream", func_Stream },
    { "RecordsetConfiguration", func_RecordsetConfiguration },
    { 0, 0 }
};
