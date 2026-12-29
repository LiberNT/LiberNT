/*
 * PROJECT:     LiberNT RTL
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Look up LoongArch64 image and registered runtime functions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include "lookup.h"

PRUNTIME_FUNCTION
NTAPI
RtlpLookupDynamicFunctionEntry(DWORD64 ControlPc, PDWORD64 ImageBase, PUNWIND_HISTORY_TABLE HistoryTable);

static BOOLEAN
RtlpLaImageTable(ULONG_PTR ControlPc, RTL_LA_TABLE *Table)
{
    PVOID Base;

    ASSERT(Table != NULL);
    if (!RtlPcToFileHeader((PVOID)ControlPc, &Base))
        return FALSE;
    return RtlpLaOpenImage((ULONG_PTR)Base, RtlImageNtHeader(Base), Table) &&
           ControlPc >= Table->Base && ControlPc - Table->Base < Table->Size;
}

PRUNTIME_FUNCTION
NTAPI
RtlLookupFunctionTable(ULONG_PTR ControlPc, PULONG_PTR ImageBase, PULONG Length)
{
    RTL_LA_TABLE Table;

    ASSERT(ImageBase != NULL);
    ASSERT(Length != NULL);
    if (!RtlpLaImageTable(ControlPc, &Table))
        return NULL;
    ASSERT(Table.Count != 0);
    *ImageBase = Table.Base;
    *Length = Table.Count * sizeof(RUNTIME_FUNCTION);
    return Table.Functions;
}

PRUNTIME_FUNCTION
NTAPI
RtlLookupFunctionEntry(DWORD64 ControlPc, PDWORD64 ImageBase, PUNWIND_HISTORY_TABLE HistoryTable)
{
    RTL_LA_TABLE Table;
    RTL_LA_RECORD Record;
    PRUNTIME_FUNCTION Function;

    ASSERT(ImageBase != NULL);
    if (RtlpLaImageTable(ControlPc, &Table))
    {
        Function = RtlpLaFindFunction(&Table, ControlPc, &Record);
        if (Function)
        {
            ASSERT(ControlPc - Table.Base >= Function->BeginAddress);
            ASSERT(ControlPc - Table.Base - Function->BeginAddress < (ULONG64)Record.Length * 4);
            *ImageBase = Table.Base;
            return Function;
        }
    }
    return RtlpLookupDynamicFunctionEntry(ControlPc, ImageBase, HistoryTable);
}
