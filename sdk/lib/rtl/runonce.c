/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     One-time initialization
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <rtl_native.h>

#define NDEBUG
#include <debug.h>

#define RTLP_RUN_ONCE_IDLE 0
#define RTLP_RUN_ONCE_RUNNING 1
#define RTLP_RUN_ONCE_DONE 2
#define RTLP_RUN_ONCE_RUNNING_ASYNC 3
#define RTLP_RUN_ONCE_STATE_MASK (((ULONG_PTR)1 << RTL_RUN_ONCE_CTX_RESERVED_BITS) - 1)

/* Lives on the stack of a waiting thread; the word of a running initialization points to the last one */
typedef struct _RTLP_RUN_ONCE_WAITER
{
    struct _RTLP_RUN_ONCE_WAITER *Next;
} RTLP_RUN_ONCE_WAITER, *PRTLP_RUN_ONCE_WAITER;

C_ASSERT(__alignof(RTLP_RUN_ONCE_WAITER) > RTLP_RUN_ONCE_RUNNING_ASYNC);

typedef BOOLEAN (NTAPI *PRTLP_RUN_ONCE_CALLBACK_DISPATCHER)(PRTL_RUN_ONCE_INIT_FN InitFn, PRTL_RUN_ONCE RunOnce, PVOID Parameter, PVOID *Context);

static PRTLP_RUN_ONCE_CALLBACK_DISPATCHER volatile RtlpRunOnceCallbackDispatcher;

VOID
NTAPI
RtlpSetRunOnceCallbackDispatcher(
    _In_opt_ PRTLP_RUN_ONCE_CALLBACK_DISPATCHER Dispatcher)
{
    InterlockedExchangePointer((PVOID volatile *)&RtlpRunOnceCallbackDispatcher, (PVOID)Dispatcher);
}

static
BOOLEAN
RtlpCallRunOnceInitFn(
    PRTL_RUN_ONCE_INIT_FN InitFn,
    PRTL_RUN_ONCE RunOnce,
    PVOID Parameter,
    PVOID *Context)
{
    PRTLP_RUN_ONCE_CALLBACK_DISPATCHER Dispatcher;

    Dispatcher = (PRTLP_RUN_ONCE_CALLBACK_DISPATCHER)InterlockedCompareExchangePointer((PVOID volatile *)&RtlpRunOnceCallbackDispatcher, NULL, NULL);
    if (Dispatcher)
        return Dispatcher(InitFn, RunOnce, Parameter, Context);

    return InitFn(RunOnce, Parameter, Context) ? TRUE : FALSE;
}

static
ULONG_PTR
RtlpReplaceRunOnce(
    _Inout_ PRTL_RUN_ONCE RunOnce,
    _In_ ULONG_PTR New,
    _In_ ULONG_PTR Expected)
{
    return (ULONG_PTR)InterlockedCompareExchangePointer(&RunOnce->Ptr, (PVOID)New, (PVOID)Expected);
}

static
ULONG_PTR
RtlpWaitForRunOnce(
    _Inout_ PRTL_RUN_ONCE RunOnce,
    _In_ ULONG_PTR Value)
{
    RTLP_RUN_ONCE_WAITER Waiter;
    ULONG_PTR Seen;

    ASSERT((Value & RTLP_RUN_ONCE_STATE_MASK) == RTLP_RUN_ONCE_RUNNING);
    Waiter.Next = (PRTLP_RUN_ONCE_WAITER)(Value & ~RTLP_RUN_ONCE_STATE_MASK);
    Seen = RtlpReplaceRunOnce(RunOnce, (ULONG_PTR)&Waiter | RTLP_RUN_ONCE_RUNNING, Value);
    if (Seen != Value)
        return Seen;

    NtWaitForKeyedEvent(NULL, &Waiter, FALSE, NULL);
    return (ULONG_PTR)ReadPointerAcquire(&RunOnce->Ptr);
}

static
VOID
RtlpWakeRunOnceWaiters(
    _In_opt_ PRTLP_RUN_ONCE_WAITER Waiter)
{
    PRTLP_RUN_ONCE_WAITER Next;

    for (; Waiter; Waiter = Next)
    {
        Next = Waiter->Next;
        NtReleaseKeyedEvent(NULL, Waiter, FALSE, NULL);
    }
}

VOID
NTAPI
RtlRunOnceInitialize(
    _Out_ PRTL_RUN_ONCE RunOnce)
{
    RunOnce->Ptr = NULL;
}

NTSTATUS
NTAPI
RtlRunOnceBeginInitialize(
    _Inout_ PRTL_RUN_ONCE RunOnce,
    _In_ ULONG Flags,
    _Outptr_opt_result_maybenull_ PVOID *Context)
{
    ULONG_PTR Value, Seen, Running;

    if (Flags != 0 && Flags != RTL_RUN_ONCE_CHECK_ONLY && Flags != RTL_RUN_ONCE_ASYNC)
        return STATUS_INVALID_PARAMETER_2;

    Running = Flags & RTL_RUN_ONCE_ASYNC ? RTLP_RUN_ONCE_RUNNING_ASYNC : RTLP_RUN_ONCE_RUNNING;
    Value = (ULONG_PTR)ReadPointerAcquire(&RunOnce->Ptr);
    while ((Value & RTLP_RUN_ONCE_STATE_MASK) != RTLP_RUN_ONCE_DONE)
    {
        if (Flags & RTL_RUN_ONCE_CHECK_ONLY)
            return STATUS_UNSUCCESSFUL;

        if (Value == RTLP_RUN_ONCE_IDLE)
        {
            Seen = RtlpReplaceRunOnce(RunOnce, Running, Value);
            if (Seen == Value)
                return STATUS_PENDING;
            Value = Seen;
        }
        else if ((Value & RTLP_RUN_ONCE_STATE_MASK) != Running)
        {
            return STATUS_INVALID_PARAMETER_2;
        }
        else if (Running == RTLP_RUN_ONCE_RUNNING_ASYNC)
        {
            return STATUS_PENDING;
        }
        else
        {
            Value = RtlpWaitForRunOnce(RunOnce, Value);
        }
    }

    if (Context)
        *Context = (PVOID)(Value & ~RTLP_RUN_ONCE_STATE_MASK);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlRunOnceComplete(
    _Inout_ PRTL_RUN_ONCE RunOnce,
    _In_ ULONG Flags,
    _In_opt_ PVOID Context)
{
    ULONG_PTR Value, Seen, Running, Result;

    if (Flags != 0 && Flags != RTL_RUN_ONCE_ASYNC && Flags != RTL_RUN_ONCE_INIT_FAILED)
        return STATUS_INVALID_PARAMETER_2;
    if (((ULONG_PTR)Context & RTLP_RUN_ONCE_STATE_MASK) || (Context && (Flags & RTL_RUN_ONCE_INIT_FAILED)))
        return STATUS_INVALID_PARAMETER_3;

    Running = Flags & RTL_RUN_ONCE_ASYNC ? RTLP_RUN_ONCE_RUNNING_ASYNC : RTLP_RUN_ONCE_RUNNING;
    Result = Flags & RTL_RUN_ONCE_INIT_FAILED ? RTLP_RUN_ONCE_IDLE : (ULONG_PTR)Context | RTLP_RUN_ONCE_DONE;
    for (Value = (ULONG_PTR)ReadPointerAcquire(&RunOnce->Ptr); Value & RTLP_RUN_ONCE_RUNNING; Value = Seen)
    {
        if ((Value & RTLP_RUN_ONCE_STATE_MASK) != Running)
            return STATUS_INVALID_PARAMETER_2;

        Seen = RtlpReplaceRunOnce(RunOnce, Result, Value);
        if (Seen == Value)
        {
            RtlpWakeRunOnceWaiters((PRTLP_RUN_ONCE_WAITER)(Value & ~RTLP_RUN_ONCE_STATE_MASK));
            return STATUS_SUCCESS;
        }
    }
    return STATUS_UNSUCCESSFUL;
}

NTSTATUS
NTAPI
RtlRunOnceExecuteOnce(
    _Inout_ PRTL_RUN_ONCE RunOnce,
    _In_ PRTL_RUN_ONCE_INIT_FN InitFn,
    _Inout_opt_ PVOID Parameter,
    _Outptr_opt_result_maybenull_ PVOID *Context)
{
    NTSTATUS Status = RtlRunOnceBeginInitialize(RunOnce, 0, Context);
    BOOLEAN Initialized;

    if (Status == STATUS_PENDING)
    {
        Initialized = RtlpCallRunOnceInitFn(InitFn, RunOnce, Parameter, Context) != 0;
        Status = RtlRunOnceComplete(RunOnce, Initialized ? 0 : RTL_RUN_ONCE_INIT_FAILED, Initialized && Context ? *Context : NULL);
        if (!Initialized)
            Status = STATUS_UNSUCCESSFUL;
    }
    return Status;
}
