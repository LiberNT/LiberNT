/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     First register state of a fiber
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>

VOID
WINAPI
BasepInitializeFiberContext(
    _Inout_ PFIBER Fiber,
    _In_ LPFIBER_START_ROUTINE Start,
    _In_opt_ PVOID Parameter)
{
    PCONTEXT Context = &Fiber->FiberContext;

    /* A function starts 8 bytes off a 16-byte boundary, above the home space of its caller */
    Context->Rsp = ((ULONG_PTR)Fiber->StackBase & ~(ULONG_PTR)15) - 5 * sizeof(ULONG64);
    Context->Rip = (ULONG_PTR)BaseFiberStartup;
    Context->Rcx = (ULONG_PTR)Start;
    Context->Rdx = (ULONG_PTR)Parameter;
    Context->MxCsr = INITIAL_MXCSR;
    Context->FltSave.ControlWord = INITIAL_FPCSR;
    Context->FltSave.MxCsr = INITIAL_MXCSR;
    Context->ContextFlags = CONTEXT_FULL;
}
