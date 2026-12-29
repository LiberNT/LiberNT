/*
 * PROJECT:     LiberNT LoongArch64 HAL
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Write buffers, firmware variables, beeps and resource reports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <arc/arc.h>
#include <ndk/halfuncs.h>
#include <ndk/iofuncs.h>
#include <ndk/inbvfuncs.h>
#include "halp.h"

VOID
NTAPI
HalAcquireDisplayOwnership(_In_ PHAL_RESET_DISPLAY_PARAMETERS ResetDisplayParameters)
{
    InbvNotifyDisplayOwnershipLost((INBV_RESET_DISPLAY_PARAMETERS)ResetDisplayParameters);
}

VOID
NTAPI
HalDisplayString(_In_ PCSTR String)
{
    InbvDisplayString(String);
}

VOID
NTAPI
HalQueryDisplayParameters(
    _Out_ PULONG WidthInCharacters,
    _Out_ PULONG HeightInLines,
    _Out_ PULONG CursorColumn,
    _Out_ PULONG CursorRow)
{
    *WidthInCharacters = 0;
    *HeightInLines = 0;
    *CursorColumn = 0;
    *CursorRow = 0;
}

VOID
NTAPI
HalSetDisplayParameters(_In_ ULONG CursorColumn, _In_ ULONG CursorRow)
{
    UNREFERENCED_PARAMETER(CursorColumn);
    UNREFERENCED_PARAMETER(CursorRow);
}

VOID
NTAPI
KeFlushWriteBuffer(VOID)
{
    __asm__ __volatile__("dbar 0" ::: "memory");
}

BOOLEAN
NTAPI
HalMakeBeep(_In_ ULONG Frequency)
{
    UNREFERENCED_PARAMETER(Frequency);
    return FALSE;
}

ARC_STATUS
NTAPI
HalGetEnvironmentVariable(_In_ PCH Variable, _In_ USHORT Length, _Out_ PCH Buffer)
{
    UNREFERENCED_PARAMETER(Variable);
    UNREFERENCED_PARAMETER(Length);
    UNREFERENCED_PARAMETER(Buffer);
    return ENOENT;
}

ARC_STATUS
NTAPI
HalSetEnvironmentVariable(_In_ PCH Name, _In_ PCH Value)
{
    UNREFERENCED_PARAMETER(Name);
    UNREFERENCED_PARAMETER(Value);
    return EACCES;
}

VOID
NTAPI
HalReportResourceUsage(VOID)
{
    static WCHAR Name[] = L"LoongArch64 HAL";
    UNICODE_STRING HalName;
    CM_RESOURCE_LIST List = {0};

    HalName.Buffer = Name;
    HalName.Length = sizeof(Name) - sizeof(WCHAR);
    HalName.MaximumLength = sizeof(Name);
    IoReportHalResourceUsage(&HalName, &List, &List, FIELD_OFFSET(CM_RESOURCE_LIST, List));
}
