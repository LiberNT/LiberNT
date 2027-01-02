/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Adapt validated native Alpha metadata to bounded crash unwinding
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once
#include <ke/alpha/seh.h>

typedef struct _KI_ALPHA_BUGCHECK_STACK
{
    ULONG_PTR Low, High;
} KI_ALPHA_BUGCHECK_STACK;

FORCEINLINE BOOLEAN KiBugCheckGetFrameRecord(ULONG_PTR Frame, PULONG_PTR Record)
{
    UNREFERENCED_PARAMETER(Frame);
    UNREFERENCED_PARAMETER(Record);
    return FALSE;
}

FORCEINLINE BOOLEAN KiBugCheckInitialPcIsReturnAddress(BOOLEAN HasTrapFrame)
{
    return !HasTrapFrame;
}

FORCEINLINE ULONG KiBugCheckReturnAddressBias(VOID)
{
    return sizeof(ULONG);
}

FORCEINLINE BOOLEAN KiBugCheckGetFunctionRange(PVOID Image, ULONG Size,
    PRUNTIME_FUNCTION Function, PULONG_PTR Begin, PULONG_PTR End)
{
    ULONG_PTR Base = (ULONG_PTR)Image;
    if (Base > MAXULONG_PTR - Size || Function->BeginAddress < Base ||
        Function->BeginAddress >= Function->EndAddress || Function->EndAddress - Base > Size ||
        Function->PrologEndAddress < Function->BeginAddress || Function->PrologEndAddress > Function->EndAddress ||
        ((Function->BeginAddress | Function->EndAddress | Function->PrologEndAddress) & 3))
        return FALSE;
    *Begin = Function->BeginAddress;
    *End = Function->EndAddress;
    return TRUE;
}

static int KiAlphaReadBugCheckStack(void *Context, uintptr_t Address, void *Value, size_t Size)
{
    const KI_ALPHA_BUGCHECK_STACK *Stack = (const KI_ALPHA_BUGCHECK_STACK *)Context;
    if (Size != sizeof(uint64_t) || (Address & 7) || Address < Stack->Low || Address > Stack->High ||
        Size > Stack->High - Address || !MmIsAddressValid((PVOID)Address) ||
        !MmIsAddressValid((PVOID)(Address + Size - 1)))
        return 0;
    *(uint64_t *)Value = *(volatile uint64_t *)Address;
    return 1;
}

static __inline BOOLEAN KiBugCheckUnwindContext(ULONG_PTR Pc, ULONG64 ImageBase, ULONG ImageSize,
    PRUNTIME_FUNCTION Function, PCONTEXT Context, ULONG_PTR StackLow, ULONG_PTR StackHigh)
{
    AlphaSehImage Image;
    AlphaSehEnvironment Environment = {0};
    AlphaSehFrame Frame;
    CONTEXT Input, Caller;
    KI_ALPHA_BUGCHECK_STACK Stack;
    const AlphaRuntimeFunction *Expected;
    if (!Function || !ImageBase || !ImageSize ||
        AlphaSehImageFromHeader((PVOID)(ULONG_PTR)ImageBase, ImageSize, &Image) != AlphaSehSuccess ||
        AlphaRuntimeLookup(&Image.Image, Pc, &Expected) != AlphaRuntimeSuccess || Expected != Function)
        return FALSE;
    Stack.Low = Context->IntSp < StackLow ? Context->IntSp : StackLow;
    Stack.High = StackHigh;
    Environment.Image = Image.Image;
    Environment.Records = Image.Records;
    Environment.PcStates = Image.PcStates;
    Environment.PcStateCount = Image.PcStateCount;
    Environment.RecordCount = Image.RecordCount;
    Environment.SectionOffset = Image.SectionOffset;
    Environment.SectionCount = Image.SectionCount;
    Environment.Gp = Image.Gp;
    Environment.StackLow = Stack.Low;
    Environment.StackHigh = Stack.High;
    Environment.Ops.Read = KiAlphaReadBugCheckStack;
    Environment.Ops.Context = &Stack;
    Input = *Context;
    Input.Fir = Pc;
    if (AlphaSehVirtualUnwind(&Environment, &Input, &Frame, &Caller) != AlphaSehSuccess || Frame.Function != Function)
        return FALSE;
    Caller.Fir = Caller.IntRa;
    *Context = Caller;
    return TRUE;
}
