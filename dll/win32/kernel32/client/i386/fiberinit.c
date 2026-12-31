/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     First register state of a fiber
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>

#define INITIAL_MXCSR 0x1F80
#define INITIAL_FPCSR 0x027F

VOID
WINAPI
BasepInitializeFiberContext(
    _Inout_ PFIBER Fiber,
    _In_ LPFIBER_START_ROUTINE Start,
    _In_opt_ PVOID Parameter)
{
    PCONTEXT Context = &Fiber->FiberContext;
    PULONG Stack = (PULONG)((ULONG_PTR)Fiber->StackBase & ~(ULONG_PTR)15) - 4;

    /* SwitchToFiber returns through the top of the stack and keeps MXCSR in Dr6 */
    Stack[0] = (ULONG)BaseFiberStartup;
    Context->Esp = (ULONG)Stack;
    Context->Eip = (ULONG)BaseFiberStartup;
    Context->Eax = (ULONG)Start;
    Context->Ebx = (ULONG)Parameter;
    Context->Dr6 = INITIAL_MXCSR;
    Context->FloatSave.ControlWord = INITIAL_FPCSR;
    Context->FloatSave.TagWord = 0xFFFF;
    Context->ContextFlags = CONTEXT_FULL | CONTEXT_FLOATING_POINT;
}
