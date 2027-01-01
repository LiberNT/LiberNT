/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for vectored exception and continue handlers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <pseh/pseh2.h>

#define TEST_CODE 0xE0001234
#define USING_VEH 0x4
#define USING_VCH 0x8

static CHAR Calls[32];
static ULONG CallCount;
static PVOID Handles[4];
static PVOID AddedHandle;
static ULONG RemoveResult;
static HANDLE InHandler, LeaveHandler;

static LONG Called(PEXCEPTION_POINTERS Pointers, CHAR Name, LONG Result)
{
    if (Pointers->ExceptionRecord->ExceptionCode != TEST_CODE)
        return EXCEPTION_CONTINUE_SEARCH;
    if (CallCount < sizeof(Calls) - 1)
        Calls[CallCount++] = Name;
    return Result;
}

static LONG CALLBACK HandlerA(PEXCEPTION_POINTERS Pointers) { return Called(Pointers, 'A', 0); }
static LONG CALLBACK HandlerB(PEXCEPTION_POINTERS Pointers) { return Called(Pointers, 'B', 0); }
static LONG CALLBACK HandlerC(PEXCEPTION_POINTERS Pointers) { return Called(Pointers, 'C', EXCEPTION_CONTINUE_EXECUTION); }
static LONG CALLBACK HandlerX(PEXCEPTION_POINTERS Pointers) { return Called(Pointers, 'X', EXCEPTION_EXECUTE_HANDLER); }

static LONG CALLBACK RemoveSelf(PEXCEPTION_POINTERS Pointers)
{
    RemoveResult = RtlRemoveVectoredExceptionHandler(Handles[1]);
    return Called(Pointers, 'S', 0);
}

static LONG CALLBACK RemoveNext(PEXCEPTION_POINTERS Pointers)
{
    RemoveResult = RtlRemoveVectoredExceptionHandler(Handles[2]);
    return Called(Pointers, 'N', 0);
}

static LONG CALLBACK AddLast(PEXCEPTION_POINTERS Pointers)
{
    AddedHandle = RtlAddVectoredExceptionHandler(0, HandlerB);
    return Called(Pointers, 'L', 0);
}

static LONG CALLBACK AddFirst(PEXCEPTION_POINTERS Pointers)
{
    AddedHandle = RtlAddVectoredExceptionHandler(1, HandlerB);
    return Called(Pointers, 'F', 0);
}

static LONG CALLBACK Blocks(PEXCEPTION_POINTERS Pointers)
{
    SetEvent(InHandler);
    WaitForSingleObject(LeaveHandler, INFINITE);
    return Called(Pointers, 'W', 0);
}

static ULONG UsingFlags(void)
{
    return NtCurrentPeb()->CrossProcessFlags & (USING_VEH | USING_VCH);
}

static void Raise(LONG FilterResult)
{
    RtlZeroMemory(Calls, sizeof(Calls));
    CallCount = 0;
    _SEH2_TRY
    {
        RaiseException(TEST_CODE, 0, 0, NULL);
        Calls[CallCount++] = '.';
    }
    _SEH2_EXCEPT(FilterResult)
    {
        Calls[CallCount++] = '!';
    }
    _SEH2_END;
}

static DWORD WINAPI RaiseThread(PVOID Parameter)
{
    Raise(EXCEPTION_EXECUTE_HANDLER);
    return 0;
}

static void RemoveAll(ULONG (NTAPI *Remove)(PVOID))
{
    ULONG i;

    for (i = 0; i < _countof(Handles); i++)
    {
        if (Handles[i] != NULL)
            Remove(Handles[i]);
        Handles[i] = NULL;
    }
}

static void TestFlags(void)
{
    ULONG Before = UsingFlags();

    ok_hex(Before, 0);
    Handles[0] = RtlAddVectoredExceptionHandler(0, HandlerA);
    ok(Handles[0] != NULL, "No handle\n");
    ok_hex(UsingFlags(), USING_VEH);
    Handles[1] = RtlAddVectoredExceptionHandler(0, HandlerA);
    ok(Handles[1] != Handles[0], "The same handle twice\n");
    ok_long(RtlRemoveVectoredContinueHandler(Handles[0]), 0);
    ok_long(RtlRemoveVectoredExceptionHandler(Handles[0]), 1);
    ok_hex(UsingFlags(), USING_VEH);
    ok_long(RtlRemoveVectoredExceptionHandler(Handles[1]), 1);
    ok_hex(UsingFlags(), 0);
    ok_long(RtlRemoveVectoredExceptionHandler(Handles[1]), 0);
    ok_long(RtlRemoveVectoredExceptionHandler(NULL), 0);

    Handles[0] = RtlAddVectoredContinueHandler(0, HandlerA);
    ok_hex(UsingFlags(), USING_VCH);
    Handles[1] = RtlAddVectoredExceptionHandler(0, HandlerA);
    ok_hex(UsingFlags(), USING_VEH | USING_VCH);
    ok_long(RtlRemoveVectoredExceptionHandler(Handles[0]), 0);
    ok_long(RtlRemoveVectoredContinueHandler(Handles[0]), 1);
    ok_hex(UsingFlags(), USING_VEH);
    ok_long(RtlRemoveVectoredExceptionHandler(Handles[1]), 1);
    ok_hex(UsingFlags(), 0);
    Handles[0] = Handles[1] = NULL;
}

static void TestOrder(void)
{
    Handles[0] = RtlAddVectoredExceptionHandler(0, HandlerA);
    Handles[1] = RtlAddVectoredExceptionHandler(0, HandlerX);
    Handles[2] = RtlAddVectoredExceptionHandler(0x80000000, HandlerB);
    Raise(EXCEPTION_EXECUTE_HANDLER);
    ok_str(Calls, "BAX!");
    Handles[3] = RtlAddVectoredExceptionHandler(1, HandlerC);
    Raise(EXCEPTION_EXECUTE_HANDLER);
    ok_str(Calls, "C.");
    RemoveAll(RtlRemoveVectoredExceptionHandler);
}

static void TestContinueHandlers(void)
{
    PVOID Exception;

    Handles[0] = RtlAddVectoredContinueHandler(0, HandlerA);
    Handles[1] = RtlAddVectoredContinueHandler(1, HandlerX);
    Raise(EXCEPTION_EXECUTE_HANDLER);
    ok_str(Calls, "!");
    Raise(EXCEPTION_CONTINUE_EXECUTION);
    ok_str(Calls, "XA.");
    Exception = RtlAddVectoredExceptionHandler(0, HandlerC);
    Raise(EXCEPTION_EXECUTE_HANDLER);
    ok_str(Calls, "CXA.");
    Handles[2] = RtlAddVectoredContinueHandler(1, HandlerC);
    Raise(EXCEPTION_EXECUTE_HANDLER);
    ok_str(Calls, "CC.");
    RtlRemoveVectoredExceptionHandler(Exception);
    RemoveAll(RtlRemoveVectoredContinueHandler);
}

static void TestChangesInHandler(void)
{
    Handles[0] = RtlAddVectoredExceptionHandler(0, HandlerA);
    Handles[1] = RtlAddVectoredExceptionHandler(0, RemoveSelf);
    Handles[2] = RtlAddVectoredExceptionHandler(0, HandlerB);
    Raise(EXCEPTION_EXECUTE_HANDLER);
    ok_str(Calls, "ASB!");
    ok_long(RemoveResult, 1);
    Handles[1] = NULL;
    Raise(EXCEPTION_EXECUTE_HANDLER);
    ok_str(Calls, "AB!");
    RemoveAll(RtlRemoveVectoredExceptionHandler);

    Handles[1] = RtlAddVectoredExceptionHandler(0, RemoveNext);
    Handles[2] = RtlAddVectoredExceptionHandler(0, HandlerB);
    Handles[3] = RtlAddVectoredExceptionHandler(0, HandlerA);
    Raise(EXCEPTION_EXECUTE_HANDLER);
    ok_str(Calls, "NA!");
    ok_long(RemoveResult, 1);
    Handles[2] = NULL;
    RemoveAll(RtlRemoveVectoredExceptionHandler);

    Handles[0] = RtlAddVectoredExceptionHandler(0, AddLast);
    Raise(EXCEPTION_EXECUTE_HANDLER);
    ok_str(Calls, "LB!");
    RtlRemoveVectoredExceptionHandler(AddedHandle);
    RemoveAll(RtlRemoveVectoredExceptionHandler);

    Handles[0] = RtlAddVectoredExceptionHandler(0, AddFirst);
    Raise(EXCEPTION_EXECUTE_HANDLER);
    ok_str(Calls, "F!");
    RtlRemoveVectoredExceptionHandler(AddedHandle);
    RemoveAll(RtlRemoveVectoredExceptionHandler);
}

static void TestRemoveWhileRunning(void)
{
    HANDLE Thread;

    InHandler = CreateEventW(NULL, FALSE, FALSE, NULL);
    LeaveHandler = CreateEventW(NULL, FALSE, FALSE, NULL);
    Handles[0] = RtlAddVectoredExceptionHandler(0, Blocks);
    Handles[1] = RtlAddVectoredExceptionHandler(0, HandlerA);
    Handles[2] = RtlAddVectoredExceptionHandler(0, HandlerB);
    Thread = CreateThread(NULL, 0, RaiseThread, NULL, 0, NULL);
    WaitForSingleObject(InHandler, INFINITE);
    ok_long(RtlRemoveVectoredExceptionHandler(Handles[0]), 1);
    ok_long(RtlRemoveVectoredExceptionHandler(Handles[1]), 1);
    SetEvent(LeaveHandler);
    WaitForSingleObject(Thread, INFINITE);
    ok_str(Calls, "WB!");
    CloseHandle(Thread);
    CloseHandle(InHandler);
    CloseHandle(LeaveHandler);
    ok_long(RtlRemoveVectoredExceptionHandler(Handles[2]), 1);
    ok_hex(UsingFlags(), 0);
    RtlZeroMemory(Handles, sizeof(Handles));
}

START_TEST(RtlVectoredHandlers)
{
    TestFlags();
    TestOrder();
    TestContinueHandlers();
    TestChangesInHandler();
    TestRemoveWhileRunning();
}
