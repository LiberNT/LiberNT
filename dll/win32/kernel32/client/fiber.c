/*
 * PROJECT:     ReactOS System Libraries
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Fiber Implementation
 * COPYRIGHT:   Copyright 2005-2011 Alex Ionescu (alex@relsoft.net)
 *              Copyright 2003-2008 KJK::Hyperion (noog@libero.it)
 *              Copyright 2018 Mark Jansen (mark.jansen@reactos.org)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>

#define NDEBUG
#include <debug.h>

static BOOLEAN
BasepCheckFiberFlags(
    _In_ DWORD Flags)
{
    if (!(Flags & ~FIBER_FLAG_FLOAT_SWITCH))
        return TRUE;
    SetLastError(ERROR_INVALID_PARAMETER);
    return FALSE;
}

static PFIBER
BasepAllocateFiber(
    _In_opt_ PVOID Parameter,
    _In_ DWORD Flags)
{
    PFIBER Fiber = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Fiber));

    if (!Fiber)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    Fiber->FiberData = Parameter;
    Fiber->FiberContext.ContextFlags = CONTEXT_FULL;
    if (Flags & FIBER_FLAG_FLOAT_SWITCH)
        Fiber->FiberContext.ContextFlags |= CONTEXT_FLOATING_POINT;
    return Fiber;
}

LPVOID
WINAPI
CreateFiberEx(SIZE_T dwStackCommitSize, SIZE_T dwStackReserveSize, DWORD dwFlags,
              LPFIBER_START_ROUTINE lpStartAddress, LPVOID lpParameter)
{
    INITIAL_TEB Stack;
    PFIBER Fiber;
    NTSTATUS Status;

    if (!BasepCheckFiberFlags(dwFlags))
        return NULL;
    Fiber = BasepAllocateFiber(lpParameter, dwFlags);
    if (!Fiber)
        return NULL;

    Status = RtlAllocateActivationContextStack(&Fiber->ActivationContextStackPointer);
    if (NT_SUCCESS(Status))
        Status = RtlCreateUserStack(dwStackCommitSize, dwStackReserveSize, 0, PAGE_SIZE, MM_ALLOCATION_GRANULARITY, &Stack);
    if (!NT_SUCCESS(Status))
    {
        if (Fiber->ActivationContextStackPointer)
            RtlFreeActivationContextStack(Fiber->ActivationContextStackPointer);
        RtlFreeHeap(RtlGetProcessHeap(), 0, Fiber);
        BaseSetLastNTError(Status);
        return NULL;
    }

    ASSERT(Stack.StackLimit < Stack.StackBase);
    Fiber->StackBase = Stack.StackBase;
    Fiber->StackLimit = Stack.StackLimit;
    Fiber->DeallocationStack = Stack.AllocatedStackBase;
    Fiber->ExceptionList = EXCEPTION_CHAIN_END;
    BasepInitializeFiberContext(Fiber, lpStartAddress, lpParameter);
    return Fiber;
}

LPVOID
WINAPI
CreateFiber(SIZE_T dwStackSize, LPFIBER_START_ROUTINE lpStartAddress, LPVOID lpParameter)
{
    return CreateFiberEx(dwStackSize, 0, 0, lpStartAddress, lpParameter);
}

LPVOID
WINAPI
ConvertThreadToFiberEx(LPVOID lpParameter, DWORD dwFlags)
{
    PTEB Teb = NtCurrentTeb();
    PFIBER Fiber;

    if (!BasepCheckFiberFlags(dwFlags))
        return NULL;
    if (Teb->HasFiberData)
    {
        SetLastError(ERROR_ALREADY_FIBER);
        return NULL;
    }
    Fiber = BasepAllocateFiber(lpParameter, dwFlags);
    if (!Fiber)
        return NULL;

    /* SwitchToFiber stores everything else when the thread leaves this fiber */
    Fiber->ExceptionList = Teb->NtTib.ExceptionList;
    Fiber->StackBase = Teb->NtTib.StackBase;
    Fiber->StackLimit = Teb->NtTib.StackLimit;
    Fiber->DeallocationStack = Teb->DeallocationStack;
    Fiber->GuaranteedStackBytes = Teb->GuaranteedStackBytes;
    Fiber->ActivationContextStackPointer = Teb->ActivationContextStackPointer;
    Fiber->FlsData = Teb->FlsData;
    Teb->NtTib.FiberData = Fiber;
    Teb->HasFiberData = TRUE;
    return Fiber;
}

LPVOID
WINAPI
ConvertThreadToFiber(LPVOID lpParameter)
{
    return ConvertThreadToFiberEx(lpParameter, 0);
}

BOOL
WINAPI
ConvertFiberToThread(VOID)
{
    PTEB Teb = NtCurrentTeb();
    PVOID Fiber;

    if (!Teb->HasFiberData)
    {
        SetLastError(ERROR_ALREADY_THREAD);
        return FALSE;
    }

    Fiber = Teb->NtTib.FiberData;
    Teb->HasFiberData = FALSE;
    Teb->NtTib.FiberData = NULL;
    if (Fiber)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Fiber);
    return TRUE;
}

VOID
WINAPI
DeleteFiber(LPVOID lpFiber)
{
    PFIBER Fiber = lpFiber;
    PTEB Teb = NtCurrentTeb();

    /* The thread leaves on this stack, and its exit frees the stack, the slots and the activation contexts */
    if (Teb->HasFiberData && Teb->NtTib.FiberData == Fiber)
    {
        Teb->HasFiberData = FALSE;
        Teb->NtTib.FiberData = NULL;
        RtlFreeHeap(RtlGetProcessHeap(), 0, Fiber);
        ExitThread(1);
    }

    ASSERT(Fiber->DeallocationStack != NULL);
    RtlFreeUserStack(Fiber->DeallocationStack);
    RtlProcessFlsData(Fiber->FlsData, 3);
    RtlFreeActivationContextStack(Fiber->ActivationContextStackPointer);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Fiber);
}

BOOL
WINAPI
IsThreadAFiber(VOID)
{
    return NtCurrentTeb()->HasFiberData;
}

/* EOF */
