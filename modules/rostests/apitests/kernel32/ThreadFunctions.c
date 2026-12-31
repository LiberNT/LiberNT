/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Results and errors of the thread, fiber and thread storage functions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <ndk/psfuncs.h>

#ifndef THREAD_SET_LIMITED_INFORMATION
#define THREAD_SET_LIMITED_INFORMATION 0x0400
#endif

#define EXPECT(Call, Result, Error) \
    do { ULONG_PTR Got; DWORD Last; SetLastError(0xdeadbeef); Got = (ULONG_PTR)(Call); Last = GetLastError(); \
         ok(Got == (ULONG_PTR)(Result), "%s: result %Ix, expected %Ix\n", \
            #Call, (size_t)Got, (size_t)(ULONG_PTR)(Result)); \
         ok(Last == (DWORD)(Error), "%s: error %lu, expected %lu\n", #Call, Last, (DWORD)(Error)); } while (0)

#define KEPT 0xdeadbeef

static HANDLE Go;

static DWORD WINAPI
WaitThread(PVOID Parameter)
{
    WaitForSingleObject(Go, INFINITE);
    return (DWORD)(ULONG_PTR)Parameter;
}

static DWORD WINAPI
AlertableThread(PVOID Parameter)
{
    while (WaitForSingleObjectEx(Go, INFINITE, TRUE) == WAIT_IO_COMPLETION)
        ;
    return 0;
}

static void
TestCreate(void)
{
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    SYSTEM_INFO Info;
    PTEB Teb;
    THREAD_BASIC_INFORMATION Basic;
    MEMORY_BASIC_INFORMATION Memory;
    PVOID Stack;
    static const DWORD Ignored[] = { 0x80000000, 1, CREATE_SUSPENDED | 0x20000 };
    HANDLE Thread;
    DWORD Id = 0, Code, Flags;
    SIZE_T Size;
    ULONG_PTR Bits;

    GetSystemInfo(&Info);
    SetLastError(0xdeadbeef);
    Thread = CreateThread(&Security, 0, WaitThread, (PVOID)42, 0, &Id);
    ok(Thread != NULL && GetLastError() == KEPT, "thread %p, error %lu\n", Thread, GetLastError());
    ok(Id != 0 && GetThreadId(Thread) == Id, "id %lu, %lu\n", Id, GetThreadId(Thread));
    ok(GetHandleInformation(Thread, &Flags) && Flags == HANDLE_FLAG_INHERIT, "flags %lx\n", Flags);
    EXPECT(GetProcessIdOfThread(Thread), GetCurrentProcessId(), KEPT);
    Code = 0;
    EXPECT(GetExitCodeThread(Thread, &Code), TRUE, KEPT);
    ok(Code == STILL_ACTIVE, "code %lu\n", Code);
    SetEvent(Go);
    WaitForSingleObject(Thread, INFINITE);
    EXPECT(GetExitCodeThread(Thread, &Code), TRUE, KEPT);
    ok(Code == 42, "code %lu\n", Code);
    EXPECT(ResumeThread(Thread), 0, KEPT);
    EXPECT(SuspendThread(Thread), (DWORD)-1, ERROR_ACCESS_DENIED);
    EXPECT(TerminateThread(Thread, 7), TRUE, KEPT);
    EXPECT(GetExitCodeThread(Thread, &Code), TRUE, KEPT);
    ok(Code == 42, "code %lu\n", Code);
    CloseHandle(Thread);
    ResetEvent(Go);

    for (Size = 0; Size < 4; Size++)
    {
        static const struct { SIZE_T Size; DWORD Flags; SIZE_T Reserve; } Case[] =
        {
            { 0x30000, STACK_SIZE_PARAM_IS_A_RESERVATION, 0x30000 },
            { 0x12345, STACK_SIZE_PARAM_IS_A_RESERVATION, 0x20000 },
            { 0x400000, 0, 0x400000 },
            { 0x480001, 0, 0x500000 },
        };

        Thread = CreateThread(NULL, Case[Size].Size, WaitThread, NULL, Case[Size].Flags | CREATE_SUSPENDED, &Id);
        ok(Thread != NULL, "error %lu\n", GetLastError());
        ok(NT_SUCCESS(NtQueryInformationThread(Thread, ThreadBasicInformation, &Basic, sizeof(Basic), NULL)), "no information\n");
        Teb = Basic.TebBaseAddress;
        Stack = Teb->DeallocationStack;
        Bits = (ULONG_PTR)Teb->NtTib.StackBase - (ULONG_PTR)Stack;
        ok(Bits == Case[Size].Reserve, "%Iu: reserve %Ix\n", (size_t)Size, (size_t)Bits);
        ok(VirtualQuery(Stack, &Memory, sizeof(Memory)) && Memory.AllocationBase == Stack, "%Iu: no stack\n",
           (size_t)Size);
        EXPECT(ResumeThread(Thread), 1, KEPT);
        SetEvent(Go);
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
        ResetEvent(Go);
        ok(VirtualQuery(Stack, &Memory, sizeof(Memory)) && Memory.State == MEM_FREE, "%Iu: state %lx\n",
           (size_t)Size, Memory.State);
    }

    EXPECT(CreateRemoteThread(NULL, NULL, 0, WaitThread, NULL, 0, NULL), NULL, ERROR_INVALID_HANDLE);
    EXPECT(CreateRemoteThread((HANDLE)0x1234568, NULL, 0, WaitThread, NULL, 0, NULL), NULL, ERROR_INVALID_HANDLE);
    EXPECT(CreateRemoteThreadEx((HANDLE)0x1234568, NULL, 0, WaitThread, NULL, 0, NULL, NULL), NULL, ERROR_INVALID_HANDLE);

    SetEvent(Go);
    for (Size = 0; Size < RTL_NUMBER_OF(Ignored); Size++)
    {
        SetLastError(0xdeadbeef);
        Thread = CreateThread(NULL, 0, WaitThread, (PVOID)43, Ignored[Size], NULL);
        ok(Thread != NULL && GetLastError() == KEPT, "%lx: thread %p, error %lu\n", Ignored[Size], Thread, GetLastError());
        EXPECT(ResumeThread(Thread), (Ignored[Size] & CREATE_SUSPENDED) ? 1 : 0, KEPT);
        WaitForSingleObject(Thread, INFINITE);
        ok(GetExitCodeThread(Thread, &Code) && Code == 43, "%lx: code %lu\n", Ignored[Size], Code);
        CloseHandle(Thread);
    }
    ResetEvent(Go);
}

static void
TestAttributes(void)
{
    PROCESSOR_NUMBER Processor = { 0, 0, 0 }, Got;
    GROUP_AFFINITY Affinity = { 1, 0, { 0 } }, GotAffinity;
    LPPROC_THREAD_ATTRIBUTE_LIST List;
    SIZE_T Size = 0;
    HANDLE Thread, Parent = GetCurrentProcess();
    DWORD_PTR Mask, System;
    DWORD Id = 0;

    InitializeProcThreadAttributeList(NULL, 2, 0, &Size);
    List = HeapAlloc(GetProcessHeap(), 0, Size);
    ok(InitializeProcThreadAttributeList(List, 2, 0, &Size), "error %lu\n", GetLastError());
    ok(UpdateProcThreadAttribute(List, 0, PROC_THREAD_ATTRIBUTE_GROUP_AFFINITY, &Affinity, sizeof(Affinity), NULL, NULL), "error %lu\n", GetLastError());
    ok(UpdateProcThreadAttribute(List, 0, PROC_THREAD_ATTRIBUTE_IDEAL_PROCESSOR, &Processor, sizeof(Processor), NULL, NULL), "error %lu\n", GetLastError());
    Thread = CreateRemoteThreadEx(GetCurrentProcess(), NULL, 0, WaitThread, NULL, 0, List, &Id);
    ok(Thread != NULL && Id != 0, "thread %p, id %lu, error %lu\n", Thread, Id, GetLastError());
    ok(GetThreadGroupAffinity(Thread, &GotAffinity) && GotAffinity.Mask == 1, "mask %Ix\n", (size_t)GotAffinity.Mask);
    ok(GetThreadIdealProcessorEx(Thread, &Got) && Got.Number == 0, "processor %u\n", Got.Number);
    SetEvent(Go);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    ResetEvent(Go);

    Affinity.Mask = 0;
    SetEvent(Go);
    SetLastError(0xdeadbeef);
    Thread = CreateRemoteThreadEx(GetCurrentProcess(), NULL, 0, WaitThread, NULL, CREATE_SUSPENDED, List, &Id);
    ok(Thread != NULL && GetLastError() == KEPT, "thread %p, error %lu\n", Thread, GetLastError());
    ok(GetProcessAffinityMask(GetCurrentProcess(), &Mask, &System), "error %lu\n", GetLastError());
    ok(GetThreadGroupAffinity(Thread, &GotAffinity) && GotAffinity.Mask == Mask, "mask %Ix, expected %Ix\n",
       (size_t)GotAffinity.Mask, (size_t)Mask);
    ResumeThread(Thread);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    Affinity.Mask = (KAFFINITY)1 << (sizeof(KAFFINITY) * 8 - 1);
    EXPECT(CreateRemoteThreadEx(GetCurrentProcess(), NULL, 0, WaitThread, NULL, 0, List, &Id), NULL, ERROR_INVALID_PARAMETER);
    ResetEvent(Go);
    DeleteProcThreadAttributeList(List);

    ok(InitializeProcThreadAttributeList(List, 1, 0, &Size), "error %lu\n", GetLastError());
    ok(UpdateProcThreadAttribute(List, 0, PROC_THREAD_ATTRIBUTE_PARENT_PROCESS, &Parent, sizeof(Parent), NULL, NULL), "error %lu\n", GetLastError());
    EXPECT(CreateRemoteThreadEx(GetCurrentProcess(), NULL, 0, WaitThread, NULL, 0, List, &Id), NULL, ERROR_INVALID_PARAMETER);
    DeleteProcThreadAttributeList(List);
    HeapFree(GetProcessHeap(), 0, List);
}

static void
TestOpenAndQuery(void)
{
    HANDLE Thread = GetCurrentThread(), Bad = (HANDLE)0x1234568, Limited, Other;
    FILETIME Time;
    CONTEXT Context;
    DWORD Flags;
    BOOL Value;

    EXPECT(OpenThread(THREAD_ALL_ACCESS, FALSE, 0), NULL, ERROR_INVALID_PARAMETER);
    EXPECT(OpenThread(THREAD_ALL_ACCESS, FALSE, 0x7ffffff0), NULL, ERROR_INVALID_PARAMETER);
    SetLastError(0xdeadbeef);
    Other = OpenThread(THREAD_ALL_ACCESS, TRUE, GetCurrentThreadId() + 1);
    ok(Other != NULL && GetLastError() == KEPT, "thread %p, error %lu\n", Other, GetLastError());
    ok(GetHandleInformation(Other, &Flags) && Flags == HANDLE_FLAG_INHERIT, "flags %lx\n", Flags);
    CloseHandle(Other);
    Limited = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, GetCurrentThreadId());
    ok(Limited != NULL, "error %lu\n", GetLastError());

    EXPECT(GetThreadId(Bad), 0, ERROR_INVALID_HANDLE);
    EXPECT(GetThreadId(Limited), GetCurrentThreadId(), KEPT);
    EXPECT(GetProcessIdOfThread(Bad), 0, ERROR_INVALID_HANDLE);
    EXPECT(GetExitCodeThread(Bad, &Flags), FALSE, ERROR_INVALID_HANDLE);
    EXPECT(GetExitCodeThread(Limited, &Flags), TRUE, KEPT);
    EXPECT(GetThreadTimes(Bad, &Time, &Time, &Time, &Time), FALSE, ERROR_INVALID_HANDLE);
    EXPECT(GetThreadTimes(Limited, &Time, &Time, &Time, &Time), TRUE, KEPT);
    EXPECT(GetThreadIOPendingFlag(Bad, &Value), FALSE, ERROR_INVALID_HANDLE);
    EXPECT(GetThreadIOPendingFlag(Thread, &Value), TRUE, KEPT);
    ok(Value == FALSE, "pending %d\n", Value);
    EXPECT(GetThreadIOPendingFlag(Limited, &Value), FALSE, ERROR_ACCESS_DENIED);
    EXPECT(SuspendThread(Bad), (DWORD)-1, ERROR_INVALID_HANDLE);
    EXPECT(SuspendThread(Limited), (DWORD)-1, ERROR_ACCESS_DENIED);
    EXPECT(ResumeThread(Bad), (DWORD)-1, ERROR_INVALID_HANDLE);
    EXPECT(ResumeThread(Thread), 0, KEPT);
    EXPECT(TerminateThread(Bad, 0), FALSE, ERROR_INVALID_HANDLE);
    EXPECT(TerminateThread(NULL, 0), FALSE, ERROR_INVALID_HANDLE);
    EXPECT(TerminateThread(Limited, 0), FALSE, ERROR_ACCESS_DENIED);
    Context.ContextFlags = CONTEXT_CONTROL;
    EXPECT(GetThreadContext(Bad, &Context), FALSE, ERROR_INVALID_HANDLE);
    EXPECT(GetThreadContext(Limited, &Context), FALSE, ERROR_ACCESS_DENIED);
    EXPECT(SetThreadContext(Bad, &Context), FALSE, ERROR_INVALID_HANDLE);
    CloseHandle(Limited);
}

static void
TestPriorityAndProcessor(void)
{
    static const int Good[] = { THREAD_PRIORITY_IDLE, THREAD_PRIORITY_LOWEST, THREAD_PRIORITY_BELOW_NORMAL, THREAD_PRIORITY_ABOVE_NORMAL,
                                THREAD_PRIORITY_HIGHEST, THREAD_PRIORITY_TIME_CRITICAL, THREAD_PRIORITY_NORMAL };
    static const int Wrong[] = { 3, 14, -3, -14, 17, -17, 100 };
    HANDLE Thread = GetCurrentThread(), Bad = (HANDLE)0x1234568, Other;
    PROCESSOR_NUMBER Processor = { 0, 0, 0 }, Previous;
    DWORD_PTR Mask, System;
    BOOL Value;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Good); i++)
    {
        EXPECT(SetThreadPriority(Thread, Good[i]), TRUE, KEPT);
        EXPECT((LONG_PTR)GetThreadPriority(Thread), (LONG_PTR)Good[i], KEPT);
    }
    for (i = 0; i < RTL_NUMBER_OF(Wrong); i++)
    {
        winetest_push_context("%d", Wrong[i]);
        EXPECT(SetThreadPriority(Thread, Wrong[i]), FALSE, ERROR_INVALID_PARAMETER);
        EXPECT(GetThreadPriority(Thread), 0, KEPT);
        winetest_pop_context();
    }
    EXPECT(SetThreadPriority(Thread, 16), TRUE, KEPT);
    EXPECT((LONG_PTR)GetThreadPriority(Thread), (LONG_PTR)THREAD_PRIORITY_TIME_CRITICAL, KEPT);
    EXPECT(SetThreadPriority(Thread, -16), TRUE, KEPT);
    EXPECT((LONG_PTR)GetThreadPriority(Thread), (LONG_PTR)THREAD_PRIORITY_IDLE, KEPT);
    EXPECT(SetThreadPriority(Thread, THREAD_PRIORITY_NORMAL), TRUE, KEPT);
    EXPECT(SetThreadPriority(Thread, THREAD_MODE_BACKGROUND_END), FALSE, ERROR_THREAD_MODE_NOT_BACKGROUND);
    EXPECT(SetThreadPriority(Thread, THREAD_MODE_BACKGROUND_BEGIN), TRUE, KEPT);
    EXPECT(SetThreadPriority(Thread, THREAD_MODE_BACKGROUND_BEGIN), FALSE, ERROR_THREAD_MODE_ALREADY_BACKGROUND);
    EXPECT((LONG_PTR)GetThreadPriority(Thread), (LONG_PTR)-4, KEPT);
    EXPECT(SetThreadPriority(Thread, THREAD_MODE_BACKGROUND_END), TRUE, KEPT);
    EXPECT(GetThreadPriority(Thread), 0, KEPT);
    EXPECT(SetThreadPriority(Thread, THREAD_MODE_BACKGROUND_END), FALSE, ERROR_THREAD_MODE_NOT_BACKGROUND);
    SetThreadPriority(Thread, THREAD_PRIORITY_HIGHEST);
    EXPECT(SetThreadPriority(Thread, THREAD_MODE_BACKGROUND_BEGIN), TRUE, KEPT);
    ok(NT_SUCCESS(NtQueryInformationThread(Thread, ThreadIoPriority, &i, sizeof(i), NULL)) && i == 0, "I/O priority %lu\n", i);
    ok(NT_SUCCESS(NtQueryInformationThread(Thread, ThreadPagePriority, &i, sizeof(i), NULL)) && i == 1, "page priority %lu\n", i);
    EXPECT(SetThreadPriority(Thread, THREAD_PRIORITY_ABOVE_NORMAL), TRUE, KEPT);
    EXPECT(GetThreadPriority(Thread), THREAD_PRIORITY_ABOVE_NORMAL, KEPT);
    EXPECT(SetThreadPriority(Thread, THREAD_MODE_BACKGROUND_END), TRUE, KEPT);
    EXPECT(GetThreadPriority(Thread), THREAD_PRIORITY_HIGHEST, KEPT);
    ok(NT_SUCCESS(NtQueryInformationThread(Thread, ThreadIoPriority, &i, sizeof(i), NULL)) && i == 2, "I/O priority %lu\n", i);
    ok(NT_SUCCESS(NtQueryInformationThread(Thread, ThreadPagePriority, &i, sizeof(i), NULL)) && i == 5, "page priority %lu\n", i);
    SetThreadPriority(Thread, THREAD_PRIORITY_NORMAL);
    Other = OpenThread(THREAD_SET_LIMITED_INFORMATION, FALSE, GetCurrentThreadId());
    EXPECT(SetThreadPriority(Other, THREAD_PRIORITY_ABOVE_NORMAL), TRUE, KEPT);
    EXPECT(GetThreadPriority(Thread), THREAD_PRIORITY_ABOVE_NORMAL, KEPT);
    EXPECT(SetThreadPriority(Other, THREAD_PRIORITY_NORMAL), TRUE, KEPT);
    EXPECT(SetThreadPriority(Other, THREAD_MODE_BACKGROUND_BEGIN), FALSE, ERROR_ACCESS_DENIED);
    CloseHandle(Other);
    Other = OpenThread(THREAD_SET_INFORMATION, FALSE, GetCurrentThreadId());
    EXPECT(SetThreadPriority(Other, THREAD_MODE_BACKGROUND_BEGIN), FALSE, ERROR_ACCESS_DENIED);
    CloseHandle(Other);
    Other = OpenThread(THREAD_SET_LIMITED_INFORMATION | THREAD_QUERY_LIMITED_INFORMATION, FALSE, GetCurrentThreadId());
    EXPECT(SetThreadPriority(Other, THREAD_MODE_BACKGROUND_BEGIN), TRUE, KEPT);
    EXPECT((LONG_PTR)GetThreadPriority(Thread), (LONG_PTR)-4, KEPT);
    EXPECT(SetThreadPriority(Other, THREAD_MODE_BACKGROUND_END), TRUE, KEPT);
    CloseHandle(Other);
    Other = CreateThread(NULL, 0, WaitThread, NULL, CREATE_SUSPENDED, NULL);
    EXPECT(SetThreadPriority(Other, THREAD_MODE_BACKGROUND_BEGIN), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(SetThreadPriority(Other, THREAD_MODE_BACKGROUND_END), FALSE, ERROR_INVALID_PARAMETER);
    TerminateThread(Other, 0);
    CloseHandle(Other);
    EXPECT(SetThreadPriority(Bad, THREAD_MODE_BACKGROUND_BEGIN), FALSE, ERROR_INVALID_HANDLE);
    EXPECT(SetThreadPriority(Bad, 0), FALSE, ERROR_INVALID_HANDLE);
    EXPECT(GetThreadPriority(Bad), THREAD_PRIORITY_ERROR_RETURN, ERROR_INVALID_HANDLE);

    EXPECT(GetThreadPriorityBoost(Thread, &Value), TRUE, KEPT);
    ok(Value == FALSE, "boost %d\n", Value);
    EXPECT(SetThreadPriorityBoost(Thread, 5), TRUE, KEPT);
    EXPECT(GetThreadPriorityBoost(Thread, &Value), TRUE, KEPT);
    ok(Value == TRUE, "boost %d\n", Value);
    EXPECT(SetThreadPriorityBoost(Thread, FALSE), TRUE, KEPT);
    EXPECT(SetThreadPriorityBoost(Bad, FALSE), FALSE, ERROR_INVALID_HANDLE);
    EXPECT(GetThreadPriorityBoost(Bad, &Value), FALSE, ERROR_INVALID_HANDLE);

    ok(GetProcessAffinityMask(GetCurrentProcess(), &Mask, &System), "error %lu\n", GetLastError());
    EXPECT(SetThreadAffinityMask(Thread, 1), Mask, KEPT);
    EXPECT(SetThreadAffinityMask(Thread, Mask), 1, KEPT);
    EXPECT(SetThreadAffinityMask(Thread, 0), 0, ERROR_INVALID_PARAMETER);
    EXPECT(SetThreadAffinityMask(Thread, (DWORD_PTR)1 << (sizeof(DWORD_PTR) * 8 - 1)), 0, ERROR_INVALID_PARAMETER);
    EXPECT(SetThreadAffinityMask(Bad, 1), 0, ERROR_INVALID_HANDLE);

    EXPECT(SetThreadIdealProcessor(Bad, 0), (DWORD)-1, ERROR_INVALID_HANDLE);
    EXPECT(SetThreadIdealProcessor(Thread, 65), (DWORD)-1, ERROR_INVALID_PARAMETER);
    SetThreadIdealProcessor(Thread, 0);
    EXPECT(SetThreadIdealProcessor(Thread, MAXIMUM_PROCESSORS), 0, KEPT);
    EXPECT(SetThreadIdealProcessor(Thread, 0), 0, KEPT);
    EXPECT(GetThreadIdealProcessorEx(Bad, &Previous), FALSE, ERROR_INVALID_HANDLE);
    EXPECT(SetThreadIdealProcessorEx(Bad, &Processor, &Previous), FALSE, ERROR_INVALID_HANDLE);
    memset(&Previous, 0xcc, sizeof(Previous));
    EXPECT(SetThreadIdealProcessorEx(Thread, &Processor, &Previous), TRUE, KEPT);
    ok(Previous.Group == 0 && Previous.Number == 0 && Previous.Reserved == 0, "previous %u %u %u\n", Previous.Group, Previous.Number, Previous.Reserved);
    EXPECT(SetThreadIdealProcessorEx(Thread, &Processor, NULL), TRUE, KEPT);
    Processor.Group = 9;
    EXPECT(SetThreadIdealProcessorEx(Thread, &Processor, &Previous), FALSE, ERROR_INVALID_PARAMETER);
    Processor.Group = 0;
    Processor.Reserved = 1;
    EXPECT(SetThreadIdealProcessorEx(Thread, &Processor, &Previous), FALSE, ERROR_INVALID_PARAMETER);
}

static void
TestStackAndLanguage(void)
{
    static const LANGID Placeholder[] = { 0x400, 0x800, 0xc00, 0x1000, 0x1400, 0x7f };
    ULONG Size, i;
    DWORD Before = NtCurrentTeb()->GuaranteedStackBytes;

    Size = 0;
    EXPECT(SetThreadStackGuarantee(&Size), TRUE, KEPT);
    ok(Size == Before, "size %lx\n", Size);
    Size = 1;
    EXPECT(SetThreadStackGuarantee(&Size), TRUE, KEPT);
    ok(Size == Before, "size %lx\n", Size);
    ok(NtCurrentTeb()->GuaranteedStackBytes == max(Before, 0x2000), "guarantee %lx\n", NtCurrentTeb()->GuaranteedStackBytes);
    Size = 0x3001;
    EXPECT(SetThreadStackGuarantee(&Size), TRUE, KEPT);
    ok(Size == max(Before, 0x2000), "size %lx\n", Size);
    Size = 0x1000;
    EXPECT(SetThreadStackGuarantee(&Size), TRUE, KEPT);
    ok(Size == 0x4000, "size %lx\n", Size);
    ok(NtCurrentTeb()->GuaranteedStackBytes == 0x4000, "guarantee %lx\n", NtCurrentTeb()->GuaranteedStackBytes);
    Size = 0x40000000;
    EXPECT(SetThreadStackGuarantee(&Size), FALSE, ERROR_INVALID_PARAMETER);
    ok(Size == 0x4000, "size %lx\n", Size);
    Size = 0xffffffff;
    EXPECT(SetThreadStackGuarantee(&Size), FALSE, ERROR_INVALID_PARAMETER);
    ok(Size == 0x4000, "size %lx\n", Size);

    EXPECT(SetThreadUILanguage(0x407), 0x407, ERROR_SUCCESS);
    EXPECT(SetThreadUILanguage(0x7fff), 0x407, ERROR_FILE_NOT_FOUND);
    for (i = 0; i < RTL_NUMBER_OF(Placeholder); i++)
        EXPECT(SetThreadUILanguage(Placeholder[i]), 0x407, ERROR_NOT_SUPPORTED);
    ok(GetThreadUILanguage() == 0x407, "language %x\n", GetThreadUILanguage());
    EXPECT(SetThreadUILanguage(0xc), 0xc, ERROR_SUCCESS);
    EXPECT(SetThreadUILanguage(0x409), 0x409, ERROR_SUCCESS);
}

static void
TestStorage(void)
{
    DWORD Index[TLS_MINIMUM_AVAILABLE + 1024], Count, i;

    EXPECT(TlsFree(0xffffffff), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(TlsFree(1000), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(TlsGetValue(TLS_MINIMUM_AVAILABLE + 1024), NULL, ERROR_INVALID_PARAMETER);
    EXPECT(TlsGetValue(0xffffffff), NULL, ERROR_INVALID_PARAMETER);
    EXPECT(TlsSetValue(TLS_MINIMUM_AVAILABLE + 1024, NULL), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(TlsGetValue(TLS_MINIMUM_AVAILABLE + 1023), NULL, ERROR_SUCCESS);
    EXPECT(TlsGetValue(63), NULL, ERROR_SUCCESS);

    for (Count = 0; Count < RTL_NUMBER_OF(Index); Count++)
    {
        SetLastError(0xdeadbeef);
        Index[Count] = TlsAlloc();
        if (Index[Count] == TLS_OUT_OF_INDEXES)
            break;
        if (GetLastError() != KEPT || TlsGetValue(Index[Count]) || !TlsSetValue(Index[Count], (PVOID)(ULONG_PTR)(Count + 1)))
            break;
    }
    ok(Count > 1024 && Count < RTL_NUMBER_OF(Index) && Index[Count] == TLS_OUT_OF_INDEXES, "stopped at %lu\n", Count);
    ok(GetLastError() == ERROR_NOT_ENOUGH_MEMORY, "error %lu\n", GetLastError());
    ok(Index[Count - 1] == TLS_MINIMUM_AVAILABLE + 1023, "last index %lu\n", Index[Count - 1]);
    for (i = 0; i < Count; i++)
    {
        if (TlsGetValue(Index[i]) != (PVOID)(ULONG_PTR)(i + 1))
            break;
    }
    ok(i == Count, "index %lu lost its value\n", Index[i]);
    EXPECT(TlsFree(Index[Count - 1]), TRUE, KEPT);
    EXPECT(TlsFree(Index[Count - 1]), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(TlsAlloc(), Index[Count - 1], KEPT);
    EXPECT(TlsGetValue(Index[Count - 1]), NULL, ERROR_SUCCESS);
    for (i = 0; i < Count; i++)
        TlsFree(Index[i]);

    EXPECT(FlsGetValue(0), NULL, ERROR_INVALID_PARAMETER);
    EXPECT(FlsGetValue(0xffffffff), NULL, ERROR_INVALID_PARAMETER);
    EXPECT(FlsSetValue(0, NULL), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(FlsFree(0xffffffff), FALSE, ERROR_INVALID_PARAMETER);
}

static PVOID MainFiber;
static DWORD FiberRuns;

static VOID WINAPI
FiberProc(PVOID Parameter)
{
    ok(Parameter == (PVOID)77 && GetFiberData() == Parameter, "parameter %p, data %p\n", Parameter, GetFiberData());
    FiberRuns++;
    SwitchToFiber(MainFiber);
    FiberRuns++;
    SwitchToFiber(MainFiber);
}

static VOID WINAPI
ReturningFiber(PVOID Parameter)
{
    FiberRuns = 100;
}

static DWORD WINAPI
FiberThread(PVOID Parameter)
{
    PVOID Fiber;

    if (!Parameter)
    {
        ConvertThreadToFiber(NULL);
        DeleteFiber(GetCurrentFiber());
        return 5;
    }
    Fiber = CreateFiber(0, ReturningFiber, NULL);
    ConvertThreadToFiber(NULL);
    SwitchToFiber(Fiber);
    return 5;
}

static void
TestFibers(void)
{
    PVOID Fiber, Small;
    HANDLE Thread;
    DWORD Code;
    ULONG i;

    EXPECT(IsThreadAFiber(), FALSE, KEPT);
    EXPECT(ConvertFiberToThread(), FALSE, ERROR_ALREADY_THREAD);
    SetLastError(0xdeadbeef);
    MainFiber = ConvertThreadToFiberEx((PVOID)5, FIBER_FLAG_FLOAT_SWITCH);
    ok(MainFiber != NULL && GetLastError() == KEPT, "fiber %p, error %lu\n", MainFiber, GetLastError());
    ok(GetCurrentFiber() == MainFiber && GetFiberData() == (PVOID)5, "fiber %p, data %p\n", GetCurrentFiber(), GetFiberData());
    EXPECT(IsThreadAFiber(), TRUE, KEPT);
    EXPECT(ConvertThreadToFiber(NULL), NULL, ERROR_ALREADY_FIBER);
    EXPECT(ConvertThreadToFiberEx(NULL, 0x80), NULL, ERROR_INVALID_PARAMETER);
    EXPECT(CreateFiberEx(0, 0, 0x80, FiberProc, NULL), NULL, ERROR_INVALID_PARAMETER);

    SetLastError(0xdeadbeef);
    Fiber = CreateFiber(0, FiberProc, (PVOID)77);
    ok(Fiber != NULL && GetLastError() == KEPT, "fiber %p, error %lu\n", Fiber, GetLastError());
    Small = CreateFiberEx(0x1000, 0x20000, FIBER_FLAG_FLOAT_SWITCH, FiberProc, (PVOID)77);
    ok(Small != NULL, "error %lu\n", GetLastError());
    FiberRuns = 0;
    for (i = 0; i < 2; i++)
    {
        SwitchToFiber(Fiber);
        SwitchToFiber(Small);
    }
    ok(FiberRuns == 4, "runs %lu\n", FiberRuns);
    ok(GetCurrentFiber() == MainFiber, "fiber %p\n", GetCurrentFiber());
    DeleteFiber(Fiber);
    DeleteFiber(Small);
    EXPECT(ConvertFiberToThread(), TRUE, KEPT);
    EXPECT(IsThreadAFiber(), FALSE, KEPT);

    for (i = 0; i < 2; i++)
    {
        Thread = CreateThread(NULL, 0, FiberThread, (PVOID)(ULONG_PTR)i, 0, NULL);
        WaitForSingleObject(Thread, INFINITE);
        ok(GetExitCodeThread(Thread, &Code) && Code == (i ? 0 : 1), "%lu: code %lu\n", i, Code);
        CloseHandle(Thread);
    }
    ok(FiberRuns == 100, "runs %lu\n", FiberRuns);
}

static DWORD ApcCount;
static ULONG_PTR ApcData;

static VOID CALLBACK
ApcProc(ULONG_PTR Parameter)
{
    ApcData = Parameter;
    ApcCount++;
}

static DWORD WINAPI
WorkItem(PVOID Parameter)
{
    SetEvent(Parameter);
    return 0;
}

static void
TestApcAndWork(void)
{
    HANDLE Event = CreateEventW(NULL, FALSE, FALSE, NULL), Thread;

    EXPECT(QueueUserAPC(ApcProc, GetCurrentThread(), 0x55), TRUE, KEPT);
    EXPECT(SleepEx(0, TRUE), WAIT_IO_COMPLETION, KEPT);
    ok(ApcCount == 1 && ApcData == 0x55, "count %lu, data %Ix\n", ApcCount, (size_t)ApcData);
    EXPECT(QueueUserAPC(ApcProc, (HANDLE)0x1234568, 0), 0, ERROR_INVALID_HANDLE);
    Thread = CreateThread(NULL, 0, AlertableThread, NULL, 0, NULL);
    SetEvent(Go);
    WaitForSingleObject(Thread, INFINITE);
    EXPECT(QueueUserAPC(ApcProc, Thread, 0), 0, ERROR_GEN_FAILURE);
    CloseHandle(Thread);
    ResetEvent(Go);

    EXPECT(QueueUserWorkItem(WorkItem, Event, WT_EXECUTEDEFAULT), TRUE, KEPT);
    ok(WaitForSingleObject(Event, INFINITE) == WAIT_OBJECT_0, "no work item\n");
    EXPECT(QueueUserWorkItem(WorkItem, Event, WT_EXECUTELONGFUNCTION), TRUE, KEPT);
    ok(WaitForSingleObject(Event, INFINITE) == WAIT_OBJECT_0, "no work item\n");
    CloseHandle(Event);
}

static HANDLE SeenContext;

static VOID CALLBACK
ContextApc(ULONG_PTR Parameter)
{
    SeenContext = NULL;
    GetCurrentActCtx(&SeenContext);
    if (SeenContext)
        ReleaseActCtx(SeenContext);
}

static DWORD WINAPI
ContextThread(PVOID Parameter)
{
    ContextApc(0);
    if (Parameter)
        SetEvent(Parameter);
    return 0;
}

static void
TestActivationContext(void)
{
    static const CHAR Manifest[] =
        "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">"
        "<assemblyIdentity type=\"win32\" name=\"LiberNT.ThreadFunctions\" version=\"1.0.0.0\"/></assembly>";
    WCHAR Path[MAX_PATH], Name[MAX_PATH];
    HANDLE File, Context, Thread, Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    ACTCTXW Request = { sizeof(Request) };
    ULONG_PTR Cookie;
    DWORD Written;

    GetTempPathW(RTL_NUMBER_OF(Path), Path);
    GetTempFileNameW(Path, L"act", 0, Name);
    File = CreateFileW(Name, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(WriteFile(File, Manifest, sizeof(Manifest) - 1, &Written, NULL), "error %lu\n", GetLastError());
    CloseHandle(File);
    Request.lpSource = Name;
    Context = CreateActCtxW(&Request);
    ok(Context != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    ok(ActivateActCtx(Context, &Cookie), "error %lu\n", GetLastError());

    EXPECT(QueueUserAPC(ContextApc, GetCurrentThread(), 0), TRUE, KEPT);
    Thread = CreateThread(NULL, 0, ContextThread, NULL, 0, NULL);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    ok(SeenContext == Context, "thread: context %p, expected %p\n", SeenContext, Context);
    ok(QueueUserWorkItem(ContextThread, Event, WT_EXECUTEDEFAULT), "error %lu\n", GetLastError());
    WaitForSingleObject(Event, INFINITE);
    ok(SeenContext == Context, "work item: context %p, expected %p\n", SeenContext, Context);
    ok(DeactivateActCtx(0, Cookie), "error %lu\n", GetLastError());

    SeenContext = NULL;
    ok(SleepEx(0, TRUE) == WAIT_IO_COMPLETION, "no apc\n");
    ok(SeenContext == Context, "apc: context %p, expected %p\n", SeenContext, Context);
    ContextApc(0);
    ok(SeenContext == NULL, "context %p\n", SeenContext);
    ReleaseActCtx(Context);
    CloseHandle(Event);
    DeleteFileW(Name);
}

START_TEST(ThreadFunctions)
{
    Go = CreateEventW(NULL, TRUE, FALSE, NULL);
    TestCreate();
    TestAttributes();
    TestOpenAndQuery();
    TestPriorityAndProcessor();
    TestStackAndLanguage();
    TestStorage();
    TestFibers();
    TestApcAndWork();
    TestActivationContext();
    CloseHandle(Go);
}
