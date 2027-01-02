/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Preserve amd64 crash metadata and leaf unwinding
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once
#include <internal/arch/bugcheck-frame.h>
#include <internal/arch/bugcheck-rva.h>

FORCEINLINE ULONG KiBugCheckReturnAddressBias(VOID)
{
    return 1;
}

FORCEINLINE BOOLEAN KiBugCheckUnwindContext(ULONG_PTR Pc, ULONG64 ImageBase, ULONG ImageSize,
    PRUNTIME_FUNCTION Function, PCONTEXT Context, ULONG_PTR StackLow, ULONG_PTR StackHigh)
{
    ULONG64 EstablisherFrame;
    PVOID HandlerData;
    ULONG_PTR Sp = Context->Rsp;
    UNREFERENCED_PARAMETER(ImageSize);
    UNREFERENCED_PARAMETER(StackLow);
    if (Function)
    {
        RtlVirtualUnwind(UNW_FLAG_NHANDLER, ImageBase, Pc, Function, Context, &HandlerData, &EstablisherFrame, NULL);
        return TRUE;
    }
    if (Sp >= StackHigh || StackHigh - Sp < sizeof(ULONG64) ||
        !MmIsAddressValid((PVOID)Sp) || !MmIsAddressValid((PVOID)(Sp + sizeof(ULONG64) - 1)))
        return FALSE;
    Context->Rip = *(volatile ULONG64 *)Sp;
    Context->Rsp = Sp + sizeof(ULONG64);
    return TRUE;
}
