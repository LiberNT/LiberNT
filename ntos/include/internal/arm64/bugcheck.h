/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Preserve arm64 packed/xdata crash records and LR leaf unwinding
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once
#include <internal/arch/bugcheck-frame.h>

FORCEINLINE BOOLEAN KiBugCheckGetFunctionRange(PVOID Image, ULONG Size,
    PRUNTIME_FUNCTION Function, PULONG_PTR Begin, PULONG_PTR End)
{
    ULONG_PTR Base = (ULONG_PTR)Image;
    ULONG Length, Data = Function->UnwindData;
    PULONG Xdata;
    if (Base > MAXULONG_PTR - Size || !Data || (Data & 3) == 3 || Function->BeginAddress >= Size)
        return FALSE;
    if (Data & 3)
        Length = ((Data >> 2) & 0x7ff) * sizeof(ULONG);
    else
    {
        if (Data >= Size || Size - Data < sizeof(ULONG)) return FALSE;
        Xdata = (PULONG)((PUCHAR)Image + Data);
        if (!MmIsAddressValid(Xdata)) return FALSE;
        Length = (*Xdata & 0x3ffff) * sizeof(ULONG);
    }
    if (!Length || Length > Size - Function->BeginAddress) return FALSE;
    *Begin = Base + Function->BeginAddress;
    *End = *Begin + Length;
    return TRUE;
}

FORCEINLINE ULONG KiBugCheckReturnAddressBias(VOID)
{
    return sizeof(ULONG);
}

FORCEINLINE BOOLEAN KiBugCheckUnwindContext(ULONG_PTR Pc, ULONG64 ImageBase, ULONG ImageSize,
    PRUNTIME_FUNCTION Function, PCONTEXT Context, ULONG_PTR StackLow, ULONG_PTR StackHigh)
{
    ULONG64 EstablisherFrame;
    PVOID HandlerData;
    UNREFERENCED_PARAMETER(ImageSize);
    UNREFERENCED_PARAMETER(StackLow);
    UNREFERENCED_PARAMETER(StackHigh);
    if (Function)
    {
        RtlVirtualUnwind(UNW_FLAG_NHANDLER, ImageBase, Pc, Function, Context, &HandlerData, &EstablisherFrame, NULL);
        return TRUE;
    }
    if (!Context->Lr || Context->Lr == Context->Pc) return FALSE;
    Context->Pc = Context->Lr;
    return TRUE;
}
