/*
 * PROJECT:     ReactOS api tests
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Tests for FLS implementation details
 * COPYRIGHT:   Copyright 2018 Mark Jansen (mark.jansen@reactos.org)
 */

#include "precomp.h"
#include <ndk/pstypes.h>
#include <ndk/rtlfuncs.h>

#include <pseh/pseh2.h>

/* XP does not have these functions */
static DWORD (WINAPI *pFlsAlloc)(PFLS_CALLBACK_FUNCTION);
static BOOL (WINAPI *pFlsFree)(DWORD);
static PVOID (WINAPI *pFlsGetValue)(DWORD);
static BOOL (WINAPI *pFlsSetValue)(DWORD,PVOID);
static BOOL (WINAPI *pRtlIsCriticalSectionLockedByThread)(RTL_CRITICAL_SECTION *);


#define NtCurrentPeb() (NtCurrentTeb()->ProcessEnvironmentBlock)
#define WINVER_2003    0x0502
#define WINVER_WIN10   0x0A00

static DWORD g_WinVersion = 0;
PVOID g_FlsData1 = NULL;
LONG g_FlsCalled1 = 0;
PVOID g_FlsData2 = NULL;
LONG g_FlsCalled2 = 0;
PVOID g_FlsData3 = NULL;
LONG g_FlsCalled3 = 0;
BOOL g_FlsExcept3 = FALSE;


VOID WINAPI FlsCallback1(PVOID lpFlsData)
{
    ok(lpFlsData == g_FlsData1, "Expected g_FlsData1(%p), got %p\n", g_FlsData1, lpFlsData);
    InterlockedIncrement(&g_FlsCalled1);
}

VOID WINAPI FlsCallback2(PVOID lpFlsData)
{
    ok(lpFlsData == g_FlsData2, "Expected g_FlsData2(%p), got %p\n", g_FlsData2, lpFlsData);
    InterlockedIncrement(&g_FlsCalled2);
}

VOID WINAPI FlsCallback3(PVOID lpFlsData)
{
    ok(lpFlsData == g_FlsData3, "Expected g_FlsData3(%p), got %p\n", g_FlsData3, lpFlsData);

    if (g_WinVersion <= WINVER_2003)
        ok(pRtlIsCriticalSectionLockedByThread(NtCurrentPeb()->FastPebLock), "Expected lock on PEB\n");
    InterlockedIncrement(&g_FlsCalled3);
    if (g_FlsExcept3)
    {
        RaiseException(ERROR_INVALID_PARAMETER, EXCEPTION_NONCONTINUABLE, 0, NULL);
    }
}

typedef struct _FLS_CALLBACK_INFO
{
    PFLS_CALLBACK_FUNCTION lpCallback;
    PVOID Unknown;
} FLS_CALLBACK_INFO, *PFLS_CALLBACK_INFO;


void ok_fls_(DWORD dwIndex, PVOID pValue, PFLS_CALLBACK_FUNCTION lpCallback)
{
    typedef struct
    {
        BYTE Reserved[sizeof(PVOID) == 8 ? 0x320 : 0x20c];
        PVOID FlsCallback;
    } LEGACY_PEB_FLS;
    PFLS_CALLBACK_INFO FlsCallback;
    PVOID* FlsData;
    PVOID gotValue;

    if (g_WinVersion >= WINVER_WIN10)
    {
        gotValue = pFlsGetValue(dwIndex);
        winetest_ok(gotValue == pValue, "Expected FlsGetValue(%lu) to be %p, was %p\n", dwIndex, pValue, gotValue);
        return;
    }

    FlsCallback = ((LEGACY_PEB_FLS *)NtCurrentPeb())->FlsCallback;
    FlsData = (PVOID*)NtCurrentTeb()->FlsData;

    winetest_ok(FlsData != NULL, "Expected FlsData\n");
    winetest_ok(FlsCallback != NULL, "Expected FlsCallback\n");

    if (FlsData == NULL || FlsCallback == NULL)
    {
        winetest_skip("Unable to continue test\n");
        return;
    }

    if (g_WinVersion <= WINVER_2003)
    {
        winetest_ok(((PFLS_CALLBACK_FUNCTION *)FlsCallback)[dwIndex] == lpCallback,
                    "Expected NtCurrentPeb()->FlsCallback[%lu] to be %p, was %p\n",
                    dwIndex,
                    lpCallback,
                    ((PFLS_CALLBACK_FUNCTION *)FlsCallback)[dwIndex]);
    }
    else
    {
        winetest_ok(FlsCallback[dwIndex].lpCallback == lpCallback,
                    "Expected FlsCallback[%lu].lpCallback to be %p, was %p\n",
                    dwIndex,
                    lpCallback,
                    FlsCallback[dwIndex].lpCallback);
        if (lpCallback != &FlsCallback3 || !g_FlsExcept3)
        {
            winetest_ok(FlsCallback[dwIndex].Unknown == NULL,
                        "Expected FlsCallback[%lu].Unknown to be %p, was %p\n",
                        dwIndex,
                        NULL,
                        FlsCallback[dwIndex].Unknown);
        }
    }
    winetest_ok(FlsData[dwIndex + 2] == pValue,
                "Expected FlsData[%lu + 2] to be %p, was %p\n",
                dwIndex,
                pValue,
                FlsData[dwIndex + 2]);

    gotValue = pFlsGetValue(dwIndex);
    winetest_ok(gotValue == pValue, "Expected FlsGetValue(%lu) to be %p, was %p\n", dwIndex, pValue, gotValue);
}

#define ok_fls         (winetest_set_location(__FILE__, __LINE__), 0) ? (void)0 : ok_fls_

static VOID init_funcs(void)
{
    HMODULE hKernel32 = GetModuleHandleA("kernel32.dll");
    HMODULE hNTDLL = GetModuleHandleA("ntdll.dll");

#define X(f) p##f = (void*)GetProcAddress(hKernel32, #f);
    X(FlsAlloc);
    X(FlsFree);
    X(FlsGetValue);
    X(FlsSetValue);
#undef X
    pRtlIsCriticalSectionLockedByThread = (void*)GetProcAddress(hNTDLL, "RtlIsCriticalSectionLockedByThread");
}



#define LIMIT 30000

typedef struct _FLS_MEETING
{
    HANDLE Own;
    HANDLE Other;
} FLS_MEETING;

typedef struct _FLS_MUTUAL
{
    FLS_MEETING Meeting;
    struct _FLS_MUTUAL *Other;
    DWORD Index;
    LONG Calls;
} FLS_MUTUAL;

static DWORD g_FlsShared;
static LONG g_FlsReturning, g_FlsReused;
static PVOID g_FlsMainFiber;
static HANDLE g_FlsFreeing, g_FlsFreer, g_FlsOwned, g_FlsOwner;

static DWORD WINAPI SetSharedIndex(PVOID Data)
{
    ok(pFlsSetValue(g_FlsShared, Data), "FlsSetValue failed with %lu\n", GetLastError());
    return 0;
}

static DWORD WINAPI UseOtherIndex(PVOID Parameter)
{
    DWORD Index = pFlsAlloc(NULL);

    ok(Index != FLS_OUT_OF_INDEXES, "FlsAlloc failed with %lu\n", GetLastError());
    ok(pFlsSetValue(Index, &Index), "FlsSetValue failed with %lu\n", GetLastError());
    ok(pFlsFree(Index), "FlsFree failed with %lu\n", GetLastError());
    return 0;
}

static DWORD WINAPI FreeSharedIndex(PVOID Parameter)
{
    SetEvent(g_FlsFreeing);
    ok(pFlsFree(g_FlsShared), "FlsFree failed with %lu\n", GetLastError());
    ok(g_FlsReturning != 0, "FlsFree does not wait for the callback\n");
    return 0;
}

static DWORD WINAPI OwnSharedIndex(PVOID Parameter)
{
    SetSharedIndex(&g_FlsShared);
    SetEvent(g_FlsOwned);
    WaitForSingleObject(g_FlsFreeing, LIMIT);
    return 0;
}

static VOID WINAPI FlsCallbackThread(PVOID Data)
{
    HANDLE Thread = CreateThread(NULL, 0, UseOtherIndex, NULL, 0, NULL);
    DWORD Wait;

    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    Wait = WaitForSingleObject(Thread, LIMIT);
    ok(Wait == WAIT_OBJECT_0, "A thread cannot use FLS during a callback, wait %lu\n", Wait);
    CloseHandle(Thread);
    InterlockedIncrement(&g_FlsReturning);
}

static VOID WINAPI FlsCallbackMeet(PVOID Data)
{
    FLS_MEETING *Meeting = Data;
    DWORD Wait;

    SetEvent(Meeting->Own);
    Wait = WaitForSingleObject(Meeting->Other, LIMIT);
    ok(Wait == WAIT_OBJECT_0, "The callback of the other thread does not run, wait %lu\n", Wait);
}

static VOID WINAPI FlsCallbackFree(PVOID Data)
{
    DWORD Wait;

    g_FlsFreer = CreateThread(NULL, 0, FreeSharedIndex, NULL, 0, NULL);
    ok(g_FlsFreer != NULL, "CreateThread failed with %lu\n", GetLastError());
    Wait = WaitForSingleObject(g_FlsFreeing, LIMIT);
    ok(Wait == WAIT_OBJECT_0, "A thread cannot start during a callback, wait %lu\n", Wait);
    InterlockedIncrement(&g_FlsReturning);
}

static VOID WINAPI FlsCallbackJoinOwner(PVOID Data)
{
    DWORD Wait;

    SetEvent(g_FlsFreeing);
    Wait = WaitForSingleObject(g_FlsOwner, LIMIT);
    ok(Wait == WAIT_OBJECT_0, "The owner of the value cannot end, wait %lu\n", Wait);
    InterlockedIncrement(&g_FlsReturning);
}

static VOID WINAPI FlsCallbackSetAgain(PVOID Data)
{
    if (InterlockedIncrement(&g_FlsReturning) < 3)
        SetSharedIndex(Data);
}

static VOID WINAPI FlsCallbackDeleteFiber(PVOID Data)
{
    PVOID *Other = Data;

    if (InterlockedIncrement(&g_FlsReturning) == 1)
        DeleteFiber(*Other);
}

static VOID WINAPI FlsCallbackDeleteFiberWhileFreeing(PVOID Data)
{
    if (InterlockedIncrement(&g_FlsReturning) != 1)
        return;

    g_FlsFreer = CreateThread(NULL, 0, FreeSharedIndex, NULL, 0, NULL);
    ok(g_FlsFreer != NULL, "CreateThread failed with %lu\n", GetLastError());
    WaitForSingleObject(g_FlsFreeing, LIMIT);
    DeleteFiber(*(PVOID *)Data);
}

static VOID WINAPI FlsCallbackFreeOwn(PVOID Data)
{
    InterlockedIncrement(&g_FlsReturning);
    ok(pFlsFree(g_FlsShared), "FlsFree failed with %lu\n", GetLastError());
}

static DWORD WINAPI FreeMutualIndex(PVOID Parameter)
{
    FLS_MUTUAL *Mutual = Parameter;

    ok(pFlsSetValue(Mutual->Index, Mutual), "FlsSetValue failed with %lu\n", GetLastError());
    ok(pFlsFree(Mutual->Index), "FlsFree failed with %lu\n", GetLastError());
    return 0;
}

static VOID WINAPI FlsCallbackMutual(PVOID Data)
{
    FLS_MUTUAL *Mutual = Data;

    FlsCallbackMeet(&Mutual->Meeting);
    InterlockedIncrement(&Mutual->Calls);
    ok(!pFlsFree(Mutual->Other->Index), "Both threads freed index %lu\n", Mutual->Other->Index);
}

static VOID WINAPI FlsCallbackReused(PVOID Data)
{
    ok(Data == &g_FlsReused, "Unexpected value %p\n", Data);
    InterlockedIncrement(&g_FlsReused);
}

static VOID WINAPI FlsCallbackReuse(PVOID Data)
{
    DWORD Index = g_FlsShared;

    InterlockedIncrement(&g_FlsReturning);
    ok(pFlsFree(Index), "FlsFree failed with %lu\n", GetLastError());
    g_FlsShared = pFlsAlloc(FlsCallbackReused);
    ok(g_FlsShared == Index, "Expected index %lu, got %lu\n", Index, g_FlsShared);
    SetSharedIndex(&g_FlsReused);
}

static VOID WINAPI SetIndexInFiber(PVOID Data)
{
    SetSharedIndex(Data);
    SwitchToFiber(g_FlsMainFiber);
}

static DWORD WINAPI FreeIndexOfFibers(PVOID Parameter)
{
    PVOID Fibers[2];

    g_FlsMainFiber = ConvertThreadToFiber(NULL);
    Fibers[0] = CreateFiber(0, SetIndexInFiber, &Fibers[1]);
    Fibers[1] = CreateFiber(0, SetIndexInFiber, &Fibers[0]);
    ok(g_FlsMainFiber && Fibers[0] && Fibers[1], "There are no fibers, error %lu\n", GetLastError());
    SwitchToFiber(Fibers[0]);
    SwitchToFiber(Fibers[1]);
    ok(pFlsFree(g_FlsShared), "FlsFree failed with %lu\n", GetLastError());
    ok_int(g_FlsReturning, 2);
    return 0;
}

static DWORD WINAPI ExitFiber(PVOID Parameter)
{
    static PVOID Fiber;

    g_FlsMainFiber = ConvertThreadToFiber(NULL);
    Fiber = CreateFiber(0, SetIndexInFiber, &Fiber);
    ok(g_FlsMainFiber && Fiber, "There are no fibers, error %lu\n", GetLastError());
    SwitchToFiber(Fiber);
    SetSharedIndex(&Fiber);
    ConvertFiberToThread();
    return 0;
}

static VOID WaitForThread(HANDLE Thread)
{
    DWORD Wait;

    ok(Thread != NULL, "There is no thread\n");
    Wait = WaitForSingleObject(Thread, 3 * LIMIT);
    ok(Wait == WAIT_OBJECT_0, "The thread does not end, wait %lu\n", Wait);
    CloseHandle(Thread);
}

static VOID TestMutualFree(VOID)
{
    FLS_MUTUAL Mutual[2] = { { { NULL } } };
    HANDLE Threads[2];
    ULONG i;

    Mutual[0].Meeting.Own = Mutual[1].Meeting.Other = CreateEventW(NULL, TRUE, FALSE, NULL);
    Mutual[1].Meeting.Own = Mutual[0].Meeting.Other = CreateEventW(NULL, TRUE, FALSE, NULL);
    for (i = 0; i < _countof(Mutual); i++)
    {
        Mutual[i].Other = &Mutual[!i];
        Mutual[i].Index = pFlsAlloc(FlsCallbackMutual);
    }
    for (i = 0; i < _countof(Threads); i++)
        Threads[i] = CreateThread(NULL, 0, FreeMutualIndex, &Mutual[i], 0, NULL);
    for (i = 0; i < _countof(Threads); i++)
        WaitForThread(Threads[i]);
    for (i = 0; i < _countof(Mutual); i++)
    {
        ok_int(Mutual[i].Calls, 1);
        ok(!pFlsFree(Mutual[i].Index), "Index %lu is still allocated\n", Mutual[i].Index);
        CloseHandle(Mutual[i].Meeting.Own);
    }
}

static VOID TestCallbacksWindowsHangsIn(VOID)
{
    g_FlsReturning = 0;
    g_FlsShared = pFlsAlloc(FlsCallbackFreeOwn);
    SetSharedIndex(&g_FlsShared);
    ok(pFlsFree(g_FlsShared), "FlsFree failed with %lu\n", GetLastError());
    ok_int(g_FlsReturning, 1);
    ok(!pFlsFree(g_FlsShared), "The index is still allocated\n");

    g_FlsReturning = 0;
    g_FlsShared = pFlsAlloc(FlsCallbackFreeOwn);
    ok(pFlsSetValue(g_FlsShared, NULL), "FlsSetValue failed with %lu\n", GetLastError());
    WaitForThread(CreateThread(NULL, 0, SetSharedIndex, &g_FlsShared, 0, NULL));
    ok_int(g_FlsReturning, 1);
    ok(!pFlsFree(g_FlsShared), "The index is still allocated\n");

    g_FlsReturning = 0;
    g_FlsShared = pFlsAlloc(FlsCallbackReuse);
    SetSharedIndex(&g_FlsShared);
    ok(pFlsFree(g_FlsShared), "FlsFree failed with %lu\n", GetLastError());
    ok_int(g_FlsReturning, 1);
    ok_int(g_FlsReused, 0);
    ok(pFlsGetValue(g_FlsShared) == &g_FlsReused, "Unexpected value %p\n", pFlsGetValue(g_FlsShared));
    ok(pFlsFree(g_FlsShared), "FlsFree failed with %lu\n", GetLastError());
    ok_int(g_FlsReused, 1);

    g_FlsReturning = g_FlsReused = 0;
    g_FlsShared = pFlsAlloc(FlsCallbackReuse);
    ok(pFlsSetValue(g_FlsShared, NULL), "FlsSetValue failed with %lu\n", GetLastError());
    WaitForThread(CreateThread(NULL, 0, SetSharedIndex, &g_FlsShared, 0, NULL));
    ok_int(g_FlsReturning, 1);
    ok_int(g_FlsReused, 1);
    ok(pFlsFree(g_FlsShared), "FlsFree failed with %lu\n", GetLastError());
    ok_int(g_FlsReused, 1);

    g_FlsFreeing = CreateEventW(NULL, FALSE, FALSE, NULL);
    g_FlsReturning = 0;
    g_FlsShared = pFlsAlloc(FlsCallbackDeleteFiberWhileFreeing);
    ok(pFlsSetValue(g_FlsShared, NULL), "FlsSetValue failed with %lu\n", GetLastError());
    WaitForThread(CreateThread(NULL, 0, ExitFiber, NULL, 0, NULL));
    WaitForThread(g_FlsFreer);
    ok_int(g_FlsReturning, 2);
    CloseHandle(g_FlsFreeing);
}

static VOID TestCallbackThreads(VOID)
{
    FLS_MEETING Meetings[2];
    HANDLE Threads[2];
    ULONG i;

    winetest_push_context("thread exit");
    g_FlsReturning = 0;
    g_FlsShared = pFlsAlloc(FlsCallbackThread);
    WaitForThread(CreateThread(NULL, 0, SetSharedIndex, &g_FlsShared, 0, NULL));
    ok_int(g_FlsReturning, 1);
    winetest_pop_context();

    winetest_push_context("FlsFree");
    SetSharedIndex(&g_FlsShared);
    ok(pFlsFree(g_FlsShared), "FlsFree failed with %lu\n", GetLastError());
    ok_int(g_FlsReturning, 2);
    winetest_pop_context();

    g_FlsShared = pFlsAlloc(FlsCallbackMeet);
    Meetings[0].Own = Meetings[1].Other = CreateEventW(NULL, TRUE, FALSE, NULL);
    Meetings[1].Own = Meetings[0].Other = CreateEventW(NULL, TRUE, FALSE, NULL);
    for (i = 0; i < _countof(Threads); i++)
        Threads[i] = CreateThread(NULL, 0, SetSharedIndex, &Meetings[i], 0, NULL);
    for (i = 0; i < _countof(Threads); i++)
        WaitForThread(Threads[i]);
    ok(pFlsFree(g_FlsShared), "FlsFree failed with %lu\n", GetLastError());
    CloseHandle(Meetings[0].Own);
    CloseHandle(Meetings[1].Own);

    g_FlsReturning = 0;
    g_FlsShared = pFlsAlloc(FlsCallbackSetAgain);
    SetSharedIndex(&g_FlsShared);
    ok(pFlsFree(g_FlsShared), "FlsFree failed with %lu\n", GetLastError());
    ok_int(g_FlsReturning, 3);

    g_FlsReturning = 0;
    g_FlsShared = pFlsAlloc(FlsCallbackDeleteFiber);
    ok(pFlsSetValue(g_FlsShared, NULL), "FlsSetValue failed with %lu\n", GetLastError());
    WaitForThread(CreateThread(NULL, 0, FreeIndexOfFibers, NULL, 0, NULL));

    g_FlsReturning = 0;
    g_FlsFreeing = CreateEventW(NULL, FALSE, FALSE, NULL);
    g_FlsShared = pFlsAlloc(FlsCallbackFree);
    WaitForThread(CreateThread(NULL, 0, SetSharedIndex, &g_FlsShared, 0, NULL));
    WaitForThread(g_FlsFreer);
    ok_int(g_FlsReturning, 1);

    g_FlsReturning = 0;
    g_FlsOwned = CreateEventW(NULL, FALSE, FALSE, NULL);
    g_FlsShared = pFlsAlloc(FlsCallbackJoinOwner);
    ok(pFlsSetValue(g_FlsShared, NULL), "FlsSetValue failed with %lu\n", GetLastError());
    g_FlsOwner = CreateThread(NULL, 0, OwnSharedIndex, NULL, 0, NULL);
    WaitForSingleObject(g_FlsOwned, LIMIT);
    ok(pFlsFree(g_FlsShared), "FlsFree failed with %lu\n", GetLastError());
    ok_int(g_FlsReturning, 1);
    WaitForThread(g_FlsOwner);
    CloseHandle(g_FlsOwned);
    CloseHandle(g_FlsFreeing);
}

START_TEST(FLS)
{
    RTL_OSVERSIONINFOW rtlinfo = { sizeof(rtlinfo) };
    DWORD dwIndex1, dwIndex2, dwIndex3, dwErr, Wait;
    HANDLE Thread;
    BOOL bRet;

    init_funcs();
    if (!pFlsAlloc || !pFlsFree || !pFlsGetValue || !pFlsSetValue)
    {
        skip("Fls functions not available\n");
        return;
    }
    if (!pRtlIsCriticalSectionLockedByThread)
    {
        skip("RtlIsCriticalSectionLockedByThread function not available\n");
        return;
    }

    RtlGetVersion(&rtlinfo);
    g_WinVersion = (rtlinfo.dwMajorVersion << 8) | rtlinfo.dwMinorVersion;

    TestCallbackThreads();
    if (is_reactos())
    {
        TestCallbacksWindowsHangsIn();
        TestMutualFree();
    }
    else
        skip("Windows hangs when a callback frees its own index, two callbacks free each other's index, or a callback "
             "deletes a fiber while FlsFree waits\n");

    dwIndex1 = pFlsAlloc(FlsCallback1);
    ok(dwIndex1 != FLS_OUT_OF_INDEXES, "Unable to allocate FLS index\n");
    dwIndex2 = pFlsAlloc(FlsCallback2);
    ok(dwIndex2 != FLS_OUT_OF_INDEXES, "Unable to allocate FLS index\n");
    ok(dwIndex1 != dwIndex2, "Expected different indexes, got %lu\n", dwIndex1);

    dwIndex3 = pFlsAlloc(FlsCallback3);
    ok(dwIndex3 != FLS_OUT_OF_INDEXES, "Unable to allocate FLS index\n");
    ok(dwIndex1 != dwIndex3, "Expected different indexes, got %lu\n", dwIndex1);

    if (dwIndex1 == FLS_OUT_OF_INDEXES || dwIndex2 == FLS_OUT_OF_INDEXES || dwIndex3 == FLS_OUT_OF_INDEXES)
    {
        skip("Unable to continue test\n");
        return;
    }

    ok_fls(dwIndex1, g_FlsData1, &FlsCallback1);
    ok_fls(dwIndex2, g_FlsData2, &FlsCallback2);
    ok_fls(dwIndex3, g_FlsData3, &FlsCallback3);

    g_FlsData1 = (PVOID)0x123456;
    ok(pFlsSetValue(dwIndex1, g_FlsData1), "FlsSetValue(%lu, %p) failed\n", dwIndex1, g_FlsData1);

    ok_fls(dwIndex1, g_FlsData1, &FlsCallback1);
    ok_fls(dwIndex2, g_FlsData2, &FlsCallback2);
    ok_fls(dwIndex3, g_FlsData3, &FlsCallback3);

    ok_int(g_FlsCalled1, 0);
    ok_int(g_FlsCalled2, 0);
    ok_int(g_FlsCalled3, 0);

    g_FlsData2 = (PVOID)0x9876112;
    ok(pFlsSetValue(dwIndex2, g_FlsData2), "FlsSetValue(%lu, %p) failed\n", dwIndex2, g_FlsData2);

    ok_fls(dwIndex1, g_FlsData1, &FlsCallback1);
    ok_fls(dwIndex2, g_FlsData2, &FlsCallback2);
    ok_fls(dwIndex3, g_FlsData3, &FlsCallback3);


    ok_int(g_FlsCalled1, 0);
    ok_int(g_FlsCalled2, 0);
    ok_int(g_FlsCalled3, 0);

    g_FlsData3 = (PVOID)0x98762;
    ok(pFlsSetValue(dwIndex3, g_FlsData3), "FlsSetValue(%lu, %p) failed\n", dwIndex3, g_FlsData3);

    ok_fls(dwIndex1, g_FlsData1, &FlsCallback1);
    ok_fls(dwIndex2, g_FlsData2, &FlsCallback2);
    ok_fls(dwIndex3, g_FlsData3, &FlsCallback3);

    ok_int(g_FlsCalled1, 0);
    ok_int(g_FlsCalled2, 0);
    ok_int(g_FlsCalled3, 0);

    ok(pFlsFree(dwIndex1) == TRUE, "FlsFree(%lu) failed\n", dwIndex1);
    g_FlsData1 = NULL;

    ok_fls(dwIndex1, g_FlsData1, NULL);
    ok_fls(dwIndex2, g_FlsData2, &FlsCallback2);
    ok_fls(dwIndex3, g_FlsData3, &FlsCallback3);

    ok_int(g_FlsCalled1, 1);
    ok_int(g_FlsCalled2, 0);
    ok_int(g_FlsCalled3, 0);

    g_FlsExcept3 = TRUE;
    _SEH2_TRY
    {
        bRet = pFlsFree(dwIndex3);
        dwErr = GetLastError();
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        bRet = 12345;
        dwErr = 0xdeaddead;
    }
    _SEH2_END;
    ok(pRtlIsCriticalSectionLockedByThread(NtCurrentPeb()->FastPebLock) == FALSE, "Expected no lock on PEB\n");

    ok(bRet == 12345, "FlsFree(%lu) should have failed, got %u\n", dwIndex3, bRet);
    ok(dwErr == 0xdeaddead, "Expected GetLastError() to be 0xdeaddead, was %lx\n", dwErr);
    if (g_WinVersion >= WINVER_WIN10)
        g_FlsData3 = NULL;

    ok_fls(dwIndex1, g_FlsData1, NULL);
    ok_fls(dwIndex2, g_FlsData2, &FlsCallback2);
    ok_fls(dwIndex3, g_FlsData3, &FlsCallback3);

    ok_int(g_FlsCalled1, 1);
    ok_int(g_FlsCalled2, 0);
    ok_int(g_FlsCalled3, 1);

    Thread = CreateThread(NULL, 0, UseOtherIndex, NULL, 0, NULL);
    Wait = WaitForSingleObject(Thread, LIMIT);
    ok(Wait == WAIT_OBJECT_0, "A thread cannot use FLS after an exception in a callback, wait %lu\n", Wait);
    CloseHandle(Thread);
}
