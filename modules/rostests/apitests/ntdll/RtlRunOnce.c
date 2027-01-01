/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Flags and context of one-time initialization
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static
ULONG
NTAPI
InitOnce(
    _Inout_ PRTL_RUN_ONCE RunOnce,
    _Inout_opt_ PVOID Parameter,
    _Inout_opt_ PVOID *Context)
{
    PULONG Calls = Parameter;

    UNREFERENCED_PARAMETER(RunOnce);
    if (Context)
        *Context = (PVOID)8;
    return ++*Calls >= 2 ? 2 : 0;
}

static
VOID
TestExecuteOnce(VOID)
{
    RTL_RUN_ONCE Once;
    PVOID Context;
    ULONG Calls, WithContext, Round;
    NTSTATUS Status;

    for (WithContext = 0; WithContext < 2; ++WithContext)
    {
        RtlRunOnceInitialize(&Once);
        Calls = 0;
        for (Round = 0; Round < 4; ++Round)
        {
            Context = NULL;
            Status = RtlRunOnceExecuteOnce(&Once, InitOnce, &Calls, WithContext ? &Context : NULL);
            ok(Status == (Round == 0 ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS), "Round %lu returned 0x%lx\n", Round, Status);
            ok(Calls == min(Round + 1, 2), "Round %lu: %lu calls\n", Round, Calls);
            ok(Context == (WithContext ? (PVOID)8 : NULL), "Round %lu gave context %p\n", Round, Context);
            if (Round == 0)
                ok(Once.Ptr == NULL, "A failure left %p\n", Once.Ptr);
        }
    }
}

START_TEST(RtlRunOnce)
{
    RTL_RUN_ONCE Once;
    NTSTATUS Status, Expected;
    PVOID Context;
    ULONG Flags, Async;

    for (Flags = 0; Flags < 16; ++Flags)
    {
        RtlRunOnceInitialize(&Once);
        Status = RtlRunOnceBeginInitialize(&Once, Flags, NULL);
        Expected = Flags == 0 || Flags == RTL_RUN_ONCE_ASYNC ? STATUS_PENDING :
                   Flags == RTL_RUN_ONCE_CHECK_ONLY ? STATUS_UNSUCCESSFUL : STATUS_INVALID_PARAMETER_2;
        ok(Status == Expected, "Begin with flags %lu returned 0x%lx\n", Flags, Status);
    }

    for (Async = 0; Async < 2; ++Async)
    {
        for (Flags = 0; Flags < 16; ++Flags)
        {
            RtlRunOnceInitialize(&Once);
            RtlRunOnceBeginInitialize(&Once, Async ? RTL_RUN_ONCE_ASYNC : 0, NULL);
            Status = RtlRunOnceComplete(&Once, Flags, NULL);
            if (Async)
                Expected = Flags == RTL_RUN_ONCE_ASYNC ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER_2;
            else
                Expected = Flags == 0 || Flags == RTL_RUN_ONCE_INIT_FAILED ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER_2;
            ok(Status == Expected, "Complete (async %lu) with flags %lu returned 0x%lx\n", Async, Flags, Status);
        }
    }

    RtlRunOnceInitialize(&Once);
    RtlRunOnceBeginInitialize(&Once, 0, NULL);
    Status = RtlRunOnceBeginInitialize(&Once, RTL_RUN_ONCE_ASYNC, NULL);
    ok(Status == STATUS_INVALID_PARAMETER_2, "Asynchronous begin while a synchronous one runs returned 0x%lx\n", Status);
    Status = RtlRunOnceBeginInitialize(&Once, RTL_RUN_ONCE_CHECK_ONLY, NULL);
    ok(Status == STATUS_UNSUCCESSFUL, "Check while a synchronous initialization runs returned 0x%lx\n", Status);
    ok(((ULONG_PTR)Once.Ptr & 3) == 1, "State is %p\n", Once.Ptr);

    RtlRunOnceInitialize(&Once);
    RtlRunOnceBeginInitialize(&Once, RTL_RUN_ONCE_ASYNC, NULL);
    Status = RtlRunOnceBeginInitialize(&Once, 0, NULL);
    ok(Status == STATUS_INVALID_PARAMETER_2, "Synchronous begin while an asynchronous one runs returned 0x%lx\n", Status);
    Status = RtlRunOnceBeginInitialize(&Once, RTL_RUN_ONCE_ASYNC, NULL);
    ok(Status == STATUS_PENDING, "Second asynchronous begin returned 0x%lx\n", Status);
    Status = RtlRunOnceBeginInitialize(&Once, RTL_RUN_ONCE_CHECK_ONLY, NULL);
    ok(Status == STATUS_UNSUCCESSFUL, "Check while an asynchronous initialization runs returned 0x%lx\n", Status);
    ok(((ULONG_PTR)Once.Ptr & 3) == 3, "State is %p\n", Once.Ptr);

    RtlRunOnceInitialize(&Once);
    Status = RtlRunOnceComplete(&Once, 0, NULL);
    ok(Status == STATUS_UNSUCCESSFUL, "Complete before begin returned 0x%lx\n", Status);
    Status = RtlRunOnceComplete(&Once, 8, NULL);
    ok(Status == STATUS_INVALID_PARAMETER_2, "Complete before begin with bad flags returned 0x%lx\n", Status);

    RtlRunOnceBeginInitialize(&Once, 0, NULL);
    Status = RtlRunOnceComplete(&Once, 0, (PVOID)3);
    ok(Status == STATUS_INVALID_PARAMETER_3, "An unaligned context returned 0x%lx\n", Status);
    Status = RtlRunOnceComplete(&Once, RTL_RUN_ONCE_INIT_FAILED, (PVOID)8);
    ok(Status == STATUS_INVALID_PARAMETER_3, "A context with a failure returned 0x%lx\n", Status);
    Status = RtlRunOnceComplete(&Once, 0, (PVOID)8);
    ok(Status == STATUS_SUCCESS, "Complete returned 0x%lx\n", Status);

    for (Flags = 0; Flags < 8; ++Flags)
    {
        Context = NULL;
        Status = RtlRunOnceBeginInitialize(&Once, Flags, &Context);
        Expected = Flags <= RTL_RUN_ONCE_ASYNC ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER_2;
        ok(Status == Expected, "Begin when done with flags %lu returned 0x%lx\n", Flags, Status);
        ok(Context == (Flags <= RTL_RUN_ONCE_ASYNC ? (PVOID)8 : NULL), "Flags %lu gave context %p\n", Flags, Context);
    }

    TestExecuteOnce();
}
