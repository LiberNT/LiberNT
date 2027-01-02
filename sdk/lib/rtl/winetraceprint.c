/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Printing for the trace functions of a module that only imports ntdll
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

ULONG
NTAPI
vDbgPrintExWithPrefix(
    _In_z_ PCCH Prefix,
    _In_ ULONG ComponentId,
    _In_ ULONG Level,
    _In_z_ PCCH Format,
    _In_ va_list Arguments);

NTSTATUS
NTAPI
RtlpPrintDebugMessage(
    _In_z_ PCCH Prefix,
    _In_ ULONG ComponentId,
    _In_ ULONG Level,
    _In_z_ PCCH Format,
    _In_ va_list Arguments,
    _In_ BOOLEAN BreakOnControlC)
{
    ASSERT(BreakOnControlC);
    DBG_UNREFERENCED_PARAMETER(BreakOnControlC);
    return vDbgPrintExWithPrefix(Prefix, ComponentId, Level, Format, Arguments);
}
