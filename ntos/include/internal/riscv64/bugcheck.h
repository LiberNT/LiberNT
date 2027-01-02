/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Preserve checked RVUW crash unwinding and its frame-chain convention
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once
#include <internal/arch/bugcheck-rva.h>

FORCEINLINE BOOLEAN KiBugCheckGetFrameRecord(ULONG_PTR Frame, PULONG_PTR Record)
{
    if (Frame < 2 * sizeof(ULONG_PTR)) return FALSE;
    *Record = Frame - 2 * sizeof(ULONG_PTR);
    return TRUE;
}

FORCEINLINE BOOLEAN KiBugCheckInitialPcIsReturnAddress(BOOLEAN HasTrapFrame)
{
    UNREFERENCED_PARAMETER(HasTrapFrame);
    return FALSE;
}

FORCEINLINE ULONG KiBugCheckReturnAddressBias(VOID)
{
    return sizeof(USHORT);
}

FORCEINLINE BOOLEAN KiBugCheckUnwindContext(ULONG_PTR Pc, ULONG64 ImageBase, ULONG ImageSize,
    PRUNTIME_FUNCTION Function, PCONTEXT Context, ULONG_PTR StackLow, ULONG_PTR StackHigh)
{
    ULONG_PTR EstablisherFrame;
    PVOID HandlerData;
    UNREFERENCED_PARAMETER(ImageSize);
    UNREFERENCED_PARAMETER(StackLow);
    UNREFERENCED_PARAMETER(StackHigh);
    return NT_SUCCESS(RtlVirtualUnwind2(UNW_FLAG_NHANDLER, ImageBase, Pc, Function, Context,
        NULL, &HandlerData, &EstablisherFrame, NULL, NULL, NULL, NULL, 0));
}
