/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test list of the performance data helper tests
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_CounterData(void);
extern void func_CounterSamples(void);
extern void func_DataSource(void);
extern void func_Defaults(void);
extern void func_DiskData(void);
extern void func_EnumObjectItems(void);
extern void func_ExpandPath(void);
extern void func_FormatFromRawValue(void);
extern void func_MakePath(void);
extern void func_NameLookup(void);
extern void func_NetworkData(void);
extern void func_ParsePath(void);
extern void func_ProcessData(void);
extern void func_ProcessorFrequency(void);
extern void func_ProcessorTotal(void);
extern void func_Statistics(void);

const struct test winetest_testlist[] =
{
    { "CounterData", func_CounterData },
    { "CounterSamples", func_CounterSamples },
    { "DataSource", func_DataSource },
    { "Defaults", func_Defaults },
    { "DiskData", func_DiskData },
    { "EnumObjectItems", func_EnumObjectItems },
    { "ExpandPath", func_ExpandPath },
    { "FormatFromRawValue", func_FormatFromRawValue },
    { "MakePath", func_MakePath },
    { "NameLookup", func_NameLookup },
    { "NetworkData", func_NetworkData },
    { "ParsePath", func_ParsePath },
    { "ProcessData", func_ProcessData },
    { "ProcessorFrequency", func_ProcessorFrequency },
    { "ProcessorTotal", func_ProcessorTotal },
    { "Statistics", func_Statistics },
    { 0, 0 }
};
