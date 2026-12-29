/*
 * PROJECT:     LiberNT RTL
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Read the explicit end RVA of a three-word runtime function
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

ULONG64
RtlpGetFunctionEndAddress(ULONG64 ImageBase, PRUNTIME_FUNCTION FunctionEntry)
{
    UNREFERENCED_PARAMETER(ImageBase);
    return FunctionEntry->EndAddress;
}
