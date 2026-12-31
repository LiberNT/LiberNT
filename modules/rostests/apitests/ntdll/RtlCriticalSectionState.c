/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the state of contended, forced, static and deleted critical sections
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define SPIN_BITS 0x00FFFFFF
#define DEBUG_IDENTIFIER 0x4353

static NTSTATUS (NTAPI *pRtlInitializeCriticalSectionEx)(PRTL_CRITICAL_SECTION, ULONG, ULONG);
static ULONG (NTAPI *pRtlSetCriticalSectionSpinCount)(PRTL_CRITICAL_SECTION, ULONG);
static VOID (NTAPI *pRtlpNotOwnerCriticalSection)(PRTL_CRITICAL_SECTION);
static EXCEPTION_RECORD LastRecord;

static DWORD WINAPI EnterAndLeave(PVOID Parameter)
{
    RtlEnterCriticalSection(Parameter);
    RtlLeaveCriticalSection(Parameter);
    return 0;
}

static void Contend(PRTL_CRITICAL_SECTION Section, ULONG Waiters)
{
    HANDLE Threads[4];
    ULONG i;

    RtlEnterCriticalSection(Section);
    for (i = 0; i < Waiters; i++)
    {
        Threads[i] = CreateThread(NULL, 0, EnterAndLeave, Section, 0, NULL);
        ok(Threads[i] != NULL, "CreateThread failed: %lu\n", GetLastError());
        while (*(volatile LONG *)&Section->LockCount != -2 - 4 * (LONG)(i + 1))
            YieldProcessor();
    }
    RtlLeaveCriticalSection(Section);
    for (i = 0; i < Waiters; i++)
    {
        WaitForSingleObject(Threads[i], INFINITE);
        CloseHandle(Threads[i]);
    }
    ok_long(Section->LockCount, -1);
    ok_long(Section->RecursionCount, 0);
    ok_ptr(Section->OwningThread, NULL);
    ok_ptr(Section->LockSemaphore, INVALID_HANDLE_VALUE);
}

static void CheckDebugInfo(PRTL_CRITICAL_SECTION Section, USHORT Type, ULONG ContentionCount)
{
    PRTL_CRITICAL_SECTION_DEBUG DebugInfo = Section->DebugInfo;

    ok(DebugInfo != NULL && DebugInfo != LongToPtr(-1), "DebugInfo is %p\n", DebugInfo);
    if (DebugInfo == NULL || DebugInfo == LongToPtr(-1))
        return;

    ok_int(DebugInfo->Type, Type);
    ok_int(DebugInfo->CreatorBackTraceIndex, 0);
    ok_ptr(DebugInfo->CriticalSection, Section);
    ok_ptr(DebugInfo->ProcessLocksList.Flink->Blink, &DebugInfo->ProcessLocksList);
    ok_ptr(DebugInfo->ProcessLocksList.Blink->Flink, &DebugInfo->ProcessLocksList);
    ok_long(DebugInfo->EntryCount, 0);
    ok_long(DebugInfo->ContentionCount, ContentionCount);
    ok_long(DebugInfo->Flags, 0);
    ok_int(DebugInfo->SpareWORD, DEBUG_IDENTIFIER);
}

static void TestInitializeFlags(void)
{
    static const struct
    {
        ULONG SpinCount;
        ULONG Flags;
        NTSTATUS Status;
        ULONG Expected;
    } Tests[] =
    {
        { 5, 0, STATUS_SUCCESS, 5 },
        { 0, 0, STATUS_SUCCESS, 0x020007D0 },
        { 5, RTL_CRITICAL_SECTION_FLAG_DYNAMIC_SPIN, STATUS_SUCCESS, 0x020007D0 },
        { 0, RTL_CRITICAL_SECTION_FLAG_NO_DEBUG_INFO, STATUS_SUCCESS, 0x030007D0 },
        { 5, RTL_CRITICAL_SECTION_FLAG_NO_DEBUG_INFO, STATUS_SUCCESS, 0x01000005 },
        { 0, 1, STATUS_SUCCESS, 0x020007D0 },
        { 0x01000000, 0, STATUS_INVALID_PARAMETER_2, 0 },
        { 0x01000000, 0x20000000, STATUS_INVALID_PARAMETER_3, 0 },
        { 0, 0x40000000, STATUS_INVALID_PARAMETER_3, 0 },
        { 0, 0x80000000, STATUS_INVALID_PARAMETER_3, 0 },
        { 0, RTL_CRITICAL_SECTION_FLAG_NO_DEBUG_INFO | RTL_CRITICAL_SECTION_FLAG_FORCE_DEBUG_INFO,
          STATUS_INVALID_PARAMETER_3, 0 },
    };
    RTL_CRITICAL_SECTION Section, Original;
    NTSTATUS Status;
    ULONG i;

    for (i = 0; i < _countof(Tests); i++)
    {
        winetest_push_context("%lx/%lx", Tests[i].SpinCount, Tests[i].Flags);
        RtlZeroMemory(&Section, sizeof(Section));
        Status = pRtlInitializeCriticalSectionEx(&Section, Tests[i].SpinCount, Tests[i].Flags);
        ok_hex(Status, Tests[i].Status);
        if (Tests[i].Status == STATUS_SUCCESS)
        {
            ok_size_t(Section.SpinCount, Tests[i].Expected);
            ok_ptr(Section.DebugInfo, LongToPtr(-1));
        }
        if (NT_SUCCESS(Status))
            RtlDeleteCriticalSection(&Section);
        winetest_pop_context();
    }

    RtlFillMemory(&Original, sizeof(Original), 0x5A);
    Section = Original;
    ok_hex(pRtlInitializeCriticalSectionEx(&Section, 0, RTL_CRITICAL_SECTION_FLAG_STATIC_INIT), STATUS_SUCCESS);
    ok(RtlEqualMemory(&Section, &Original, sizeof(Section)), "The section was changed\n");
}

static void TestSpinCount(void)
{
    RTL_CRITICAL_SECTION Section;

    RtlInitializeCriticalSection(&Section);
    ok_hex(pRtlSetCriticalSectionSpinCount(&Section, 7), 0x7D0);
    ok_size_t(Section.SpinCount, 0x02000007);
    ok_hex(pRtlSetCriticalSectionSpinCount(&Section, 0), 7);
    ok_size_t(Section.SpinCount, 0x02000000);
    RtlDeleteCriticalSection(&Section);
}

static void TestContention(void)
{
    RTL_CRITICAL_SECTION Section;

    RtlInitializeCriticalSection(&Section);
    ok_ptr(Section.DebugInfo, LongToPtr(-1));
    Contend(&Section, 1);
    CheckDebugInfo(&Section, RTL_CRITSECT_TYPE, 1);
    ok_size_t(Section.SpinCount, 0x020007CF);
    Contend(&Section, 1);
    CheckDebugInfo(&Section, RTL_CRITSECT_TYPE, 2);
    ok_size_t(Section.SpinCount, 0x020007CE);
    RtlDeleteCriticalSection(&Section);

    RtlInitializeCriticalSection(&Section);
    Contend(&Section, 3);
    CheckDebugInfo(&Section, RTL_CRITSECT_TYPE, 3);
    ok_size_t(Section.SpinCount, 0x020007CF);
    RtlDeleteCriticalSection(&Section);

    pRtlInitializeCriticalSectionEx(&Section, 0, RTL_CRITICAL_SECTION_FLAG_NO_DEBUG_INFO);
    Contend(&Section, 2);
    ok_ptr(Section.DebugInfo, LongToPtr(-1));
    RtlDeleteCriticalSection(&Section);

    pRtlInitializeCriticalSectionEx(&Section, 5, RTL_CRITICAL_SECTION_FLAG_RESOURCE_TYPE);
    Contend(&Section, 1);
    CheckDebugInfo(&Section, RTL_RESOURCE_TYPE, 1);
    ok_size_t(Section.SpinCount, 0x08000005);
    RtlDeleteCriticalSection(&Section);

    pRtlInitializeCriticalSectionEx(&Section, 0, RTL_CRITICAL_SECTION_FLAG_FORCE_DEBUG_INFO);
    CheckDebugInfo(&Section, RTL_CRITSECT_TYPE, 0);
    Contend(&Section, 1);
    CheckDebugInfo(&Section, RTL_CRITSECT_TYPE, 1);
    RtlDeleteCriticalSection(&Section);
}

static void TestManyDebugInfos(void)
{
    static RTL_CRITICAL_SECTION Sections[300];
    ULONG i, Bad = 0;

    for (i = 0; i < _countof(Sections); i++)
    {
        if (!NT_SUCCESS(pRtlInitializeCriticalSectionEx(&Sections[i], 0, RTL_CRITICAL_SECTION_FLAG_FORCE_DEBUG_INFO)))
            Bad++;
    }
    for (i = 0; i < _countof(Sections); i++)
    {
        if (Sections[i].DebugInfo->CriticalSection != &Sections[i] ||
            Sections[i].DebugInfo->SpareWORD != DEBUG_IDENTIFIER)
        {
            Bad++;
        }
    }
    for (i = 0; i < _countof(Sections); i++)
        RtlDeleteCriticalSection(&Sections[i]);
    ok_long(Bad, 0);
}

static void TestDelete(void)
{
    static const RTL_CRITICAL_SECTION Zero;
    RTL_CRITICAL_SECTION Section;

    RtlInitializeCriticalSection(&Section);
    Contend(&Section, 1);
    ok_hex(RtlDeleteCriticalSection(&Section), STATUS_SUCCESS);
    ok(RtlEqualMemory(&Section, &Zero, sizeof(Section)), "The section was not cleared\n");
    ok_hex(RtlDeleteCriticalSection(&Section), STATUS_SUCCESS);
    ok_int(RtlTryEnterCriticalSection(&Section), FALSE);

    RtlInitializeCriticalSection(&Section);
    RtlEnterCriticalSection(&Section);
    ok_hex(RtlDeleteCriticalSection(&Section), STATUS_SUCCESS);
    ok(RtlEqualMemory(&Section, &Zero, sizeof(Section)), "The section was not cleared\n");
}

static LONG CALLBACK CatchNotOwner(PEXCEPTION_POINTERS Pointers)
{
    LastRecord = *Pointers->ExceptionRecord;
    ExitThread(0);
}

static DWORD WINAPI RaiseNotOwner(PVOID Parameter)
{
    pRtlpNotOwnerCriticalSection(Parameter);
    return 0;
}

static void TestNotOwner(void)
{
    RTL_CRITICAL_SECTION Section;
    HANDLE Thread;
    PVOID Handler;

    RtlInitializeCriticalSection(&Section);
    Handler = AddVectoredExceptionHandler(1, CatchNotOwner);
    Thread = CreateThread(NULL, 0, RaiseNotOwner, &Section, 0, NULL);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    RemoveVectoredExceptionHandler(Handler);
    ok_hex(LastRecord.ExceptionCode, STATUS_RESOURCE_NOT_OWNED);
    ok(LastRecord.ExceptionFlags & EXCEPTION_NONCONTINUABLE, "flags %lx\n", LastRecord.ExceptionFlags);
    ok_long(LastRecord.NumberParameters, 0);
    RtlDeleteCriticalSection(&Section);
}

START_TEST(RtlCriticalSectionState)
{
    HMODULE Module = GetModuleHandleW(L"ntdll.dll");
    SYSTEM_INFO Info;

    GetSystemInfo(&Info);
    if (Info.dwNumberOfProcessors < 2)
    {
        skip("Spin counts need more than one processor\n");
        return;
    }

    pRtlInitializeCriticalSectionEx = (PVOID)GetProcAddress(Module, "RtlInitializeCriticalSectionEx");
    pRtlSetCriticalSectionSpinCount = (PVOID)GetProcAddress(Module, "RtlSetCriticalSectionSpinCount");
    pRtlpNotOwnerCriticalSection = (PVOID)GetProcAddress(Module, "RtlpNotOwnerCriticalSection");

    TestInitializeFlags();
    TestSpinCount();
    TestContention();
    TestManyDebugInfos();
    TestDelete();
    TestNotOwner();
}
