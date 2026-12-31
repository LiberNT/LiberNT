/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test RtlRemoteCall
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static HANDLE Started;
static volatile LONG Release;
static ULONG_PTR Arguments[5] = { 0xA1A1A1A1, 0xA2A2A2A2, 0xA3A3A3A3, 0xA4A4A4A4, 0xA5A5A5A5 };

static DWORD WINAPI SpinThread(PVOID Parameter)
{
    SetEvent(Started);
    while (!Release) YieldProcessor();
    return 1;
}

static VOID NTAPI CallSite(VOID)
{
}

static ULONG_PTR GetPc(PCONTEXT Context)
{
#ifdef _M_IX86
    return Context->Eip;
#elif defined(_M_AMD64)
    return Context->Rip;
#else
    return Context->Pc;
#endif
}

static LONG SuspendCount(HANDLE Thread)
{
    LONG Count = SuspendThread(Thread);

    ResumeThread(Thread);
    return Count;
}

static void TestCall(ULONG Count, BOOLEAN PassContext)
{
    CONTEXT Before, After;
    HANDLE Thread;
    NTSTATUS Status;

    Release = 0;
    Thread = CreateThread(NULL, 0, SpinThread, NULL, 0, NULL);
    WaitForSingleObject(Started, INFINITE);
    SuspendThread(Thread);
    Before.ContextFlags = After.ContextFlags = CONTEXT_FULL;
    ok(GetThreadContext(Thread, &Before), "No context, error %lu\n", GetLastError());

    Status = RtlRemoteCall(NtCurrentProcess(), Thread, CallSite, Count, Arguments, PassContext, TRUE);
    ok_ntstatus(Status, Count > 4 ? STATUS_INVALID_PARAMETER : STATUS_SUCCESS);
    ok_long(SuspendCount(Thread), 1);
    ok(GetThreadContext(Thread, &After), "No context, error %lu\n", GetLastError());

    if (NT_SUCCESS(Status))
    {
#ifdef _M_ARM64
        ULONG First = PassContext ? 20 : 19;
        ULONG Index;
        CONTEXT Saved;

        ok_ptr((PVOID)After.Pc, CallSite);
        ok_ptr((PVOID)After.Lr, (PVOID)Before.Pc);
        ok_ptr((PVOID)After.Fp, (PVOID)Before.Fp);
        ok_ptr((PVOID)After.Sp, (PVOID)(Before.Sp - sizeof(CONTEXT)));
        ok_ptr((PVOID)After.X0, (PVOID)STATUS_ALERTED);
        if (PassContext) ok_ptr((PVOID)After.X19, (PVOID)After.Sp);
        for (Index = 0; Index < Count; Index++)
            ok_ptr((PVOID)After.X[First + Index], (PVOID)Arguments[Index]);
        for (Index = First + Count; Index < 29; Index++)
            ok_ptr((PVOID)After.X[Index], (PVOID)Before.X[Index]);

        Saved = *(PCONTEXT)After.Sp;
        ok_hex(Saved.ContextFlags, CONTEXT_FULL);
        ok_ptr((PVOID)Saved.Pc, (PVOID)Before.Pc);
        ok_ptr((PVOID)Saved.Sp, (PVOID)Before.Sp);
        ok_ptr((PVOID)Saved.X0, (PVOID)STATUS_ALERTED);
#endif
    }
    else
    {
        ok_ptr((PVOID)GetPc(&After), (PVOID)GetPc(&Before));
    }

    ok(SetThreadContext(Thread, &Before), "Context not restored, error %lu\n", GetLastError());

    ok_ntstatus(RtlRemoteCall((HANDLE)(ULONG_PTR)0x1230, Thread, CallSite, 1, Arguments, FALSE, FALSE), STATUS_INVALID_HANDLE);
    ok_long(SuspendCount(Thread), 1);

    Release = 1;
    ResumeThread(Thread);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
}

START_TEST(RtlRemoteCall)
{
    ULONG Count;

    Started = CreateEventW(NULL, FALSE, FALSE, NULL);
    for (Count = 0; Count <= 5; Count++)
    {
        TestCall(Count, FALSE);
        TestCall(Count, TRUE);
    }
    ok_ntstatus(RtlRemoteCall(NtCurrentProcess(), (HANDLE)(ULONG_PTR)0x1230, CallSite, 0, Arguments, FALSE, FALSE), STATUS_INVALID_HANDLE);
    CloseHandle(Started);
}
