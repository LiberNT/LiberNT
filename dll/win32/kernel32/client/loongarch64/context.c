/*
 * PROJECT:     LiberNT System Libraries
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Initialize and display LoongArch64 thread and fiber contexts
 * COPYRIGHT:   Copyright 2026 Zhou Ji Yang <yinglanxing@gmail.com>
 */

#include <k32.h>

VOID
BasepArchInitializeContext(
    _Out_ PCONTEXT Context,
    _In_ PVOID Parameter,
    _In_ PVOID StartAddress,
    _In_ PVOID StackAddress,
    _In_ ULONG ContextType)
{
    ASSERT(((ULONG_PTR)StackAddress & 15) == 0);
    RtlZeroMemory(Context, sizeof(*Context));
    Context->ContextFlags = CONTEXT_FULL;
    Context->A0 = (ULONG_PTR)StartAddress;
    Context->A1 = (ULONG_PTR)Parameter;
    Context->Sp = (ULONG_PTR)StackAddress;
    if (ContextType == 2)
    {
        Context->Pc = (ULONG_PTR)BaseFiberStartup;
        Context->Ra = (ULONG_PTR)ExitThread;
    }
    else
    {
        Context->Pc = (ULONG_PTR)RtlUserThreadStart;
    }
}

VOID
BasepArchDumpContext(_In_ PCONTEXT Context)
{
    ULONG Index;

    DbgPrint("PC: %I64x  FCSR: %08lx  FCC: %I64x\n", Context->Pc, Context->Fcsr, Context->Fcc);
    for (Index = 0; Index < RTL_NUMBER_OF(Context->R); Index += 4)
    {
        DbgPrint("R%02lu-R%02lu: %I64x %I64x %I64x %I64x\n", Index, Index + 3,
                 Context->R[Index], Context->R[Index + 1], Context->R[Index + 2], Context->R[Index + 3]);
    }
}
