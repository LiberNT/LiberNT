/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the exception, the filter and the thread state of debug messages
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <dpfilter.h>

#ifndef DBG_PRINTEXCEPTION_C
#define DBG_PRINTEXCEPTION_C 0x40010006
#endif

NTSYSAPI ULONG __cdecl DbgPrintReturnControlC(PCCH Format, ...);
NTSYSAPI ULONG NTAPI vDbgPrintExWithPrefix(PCCH Prefix, ULONG ComponentId, ULONG Level, PCCH Format, va_list Arguments);
NTSYSAPI NTSTATUS NTAPI DbgQueryDebugFilterState(ULONG ComponentId, ULONG Level);
NTSYSAPI NTSTATUS NTAPI DbgSetDebugFilterState(ULONG ComponentId, ULONG Level, BOOLEAN State);

static ULONG MessageCount;
static ULONG_PTR MessageSize;
static CHAR MessageText[0x400];
static BOOLEAN HandleMessage;
static BOOLEAN PrintInHandler;

static
LONG
NTAPI
MessageHandler(
    _In_ PEXCEPTION_POINTERS Pointers)
{
    PEXCEPTION_RECORD Record = Pointers->ExceptionRecord;

    if (Record->ExceptionCode != DBG_PRINTEXCEPTION_C)
        return EXCEPTION_CONTINUE_SEARCH;

    MessageCount++;
    ok(Record->NumberParameters == 2, "%lu parameters\n", Record->NumberParameters);
    ok(NtCurrentTeb()->InDebugPrint == 1, "InDebugPrint is not set\n");
    MessageSize = Record->ExceptionInformation[0];
    RtlZeroMemory(MessageText, sizeof(MessageText));
    RtlCopyMemory(MessageText, (PVOID)Record->ExceptionInformation[1], min(MessageSize, sizeof(MessageText) - 1));

    if (PrintInHandler)
    {
        PrintInHandler = FALSE;
        ok_ntstatus(DbgPrintEx(DPFLTR_DEFAULT_ID, DPFLTR_ERROR_LEVEL, "nested\n"), STATUS_SUCCESS);
    }

    return HandleMessage ? EXCEPTION_CONTINUE_EXECUTION : EXCEPTION_CONTINUE_SEARCH;
}

static
NTSTATUS
PrintWithPrefix(
    _In_ PCCH Prefix,
    _In_ PCCH Format,
    ...)
{
    NTSTATUS Status;
    va_list Arguments;

    va_start(Arguments, Format);
    Status = vDbgPrintExWithPrefix(Prefix, DPFLTR_DEFAULT_ID, DPFLTR_ERROR_LEVEL, Format, Arguments);
    va_end(Arguments);
    return Status;
}

#define CHECK_MESSAGE(Call, Count, Size) \
do { \
    MessageCount = 0; \
    MessageSize = 0; \
    ok_ntstatus(Call, STATUS_SUCCESS); \
    ok(MessageCount == (Count), "%s: %lu messages\n", #Call, MessageCount); \
    ok(MessageSize == (Size), "%s: size %Iu\n", #Call, (UINT_PTR)MessageSize); \
    ok(NtCurrentTeb()->InDebugPrint == 0, "%s: InDebugPrint is still set\n", #Call); \
} while (0)

static
VOID
CheckCutMessage(VOID)
{
    ok(MessageText[509] == 'x', "character 509 is 0x%x\n", MessageText[509]);
    ok(MessageText[510] == '\n', "character 510 is 0x%x\n", MessageText[510]);
    ok(MessageText[511] == ANSI_NULL, "character 511 is 0x%x\n", MessageText[511]);
}

static
VOID
TestMessages(VOID)
{
    static CHAR Long[600];

    RtlFillMemory(Long, sizeof(Long) - 1, 'x');

    CHECK_MESSAGE(DbgPrint("text %d\n", 5), 1, 8);
    ok_str(MessageText, "text 5\n");
    CHECK_MESSAGE(DbgPrint("%s", ""), 1, 1);
    CHECK_MESSAGE(DbgPrintReturnControlC("control\n"), 1, 9);

    CHECK_MESSAGE(DbgPrint("%s", Long + sizeof(Long) - 1 - 511), 1, 512);
    ok(MessageText[510] == 'x', "character 510 is 0x%x\n", MessageText[510]);
    CHECK_MESSAGE(DbgPrint("%s", Long + sizeof(Long) - 1 - 512), 1, 512);
    CheckCutMessage();
    CHECK_MESSAGE(DbgPrint("%s", Long), 1, 512);
    CheckCutMessage();
    CHECK_MESSAGE(PrintWithPrefix("prefix: ", "%d", 7), 1, 10);
    ok_str(MessageText, "prefix: 7");
    CHECK_MESSAGE(PrintWithPrefix(Long, "tail"), 1, 512);
    CheckCutMessage();
    CHECK_MESSAGE(PrintWithPrefix(Long + sizeof(Long) - 1 - 500, "%s\n", Long + sizeof(Long) - 1 - 11), 1, 512);
    CheckCutMessage();

    CHECK_MESSAGE(DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "a"), 1, 2);
    CHECK_MESSAGE(DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL, "a"), 0, 0);
    CHECK_MESSAGE(DbgPrintEx(DPFLTR_IHVDRIVER_ID, MAXULONG, "a"), 1, 2);
    CHECK_MESSAGE(DbgPrintEx(DPFLTR_DEFAULT_ID, DPFLTR_INFO_LEVEL, "a"), 1, 2);
    CHECK_MESSAGE(DbgPrintEx(MAXULONG, DPFLTR_ERROR_LEVEL, "a"), 1, 2);
    CHECK_MESSAGE(DbgPrintEx(MAXULONG, DPFLTR_INFO_LEVEL, "a"), 1, 2);
    CHECK_MESSAGE(DbgPrintEx(500, DPFLTR_ERROR_LEVEL, "a"), 0, 0);

    MessageCount = 0;
    ok_ntstatus(DbgPrint("%s", (PCSTR)1), STATUS_ACCESS_VIOLATION);
    ok_ntstatus(PrintWithPrefix(NULL, "text"), STATUS_ACCESS_VIOLATION);
    ok(MessageCount == 0, "%lu messages\n", MessageCount);

    PrintInHandler = TRUE;
    CHECK_MESSAGE(DbgPrint("outer\n"), 1, 7);
    ok_str(MessageText, "outer\n");

    MessageCount = 0;
    NtCurrentTeb()->InDebugPrint = 1;
    ok_ntstatus(DbgPrint("dropped\n"), STATUS_SUCCESS);
    ok(NtCurrentTeb()->InDebugPrint == 1, "InDebugPrint was cleared\n");
    NtCurrentTeb()->InDebugPrint = 0;
    ok(MessageCount == 0, "%lu messages\n", MessageCount);
}

static
VOID
TestPrompt(VOID)
{
    EXCEPTION_RECORD Record = { 0 };
    CHAR Response[8] = "before";

    _SEH2_TRY
    {
        DbgPrompt("prompt? ", Response, sizeof(Response));
    }
    _SEH2_EXCEPT(Record = *_SEH2_GetExceptionInformation()->ExceptionRecord, EXCEPTION_EXECUTE_HANDLER)
    {
    }
    _SEH2_END;

    ok_ntstatus(Record.ExceptionCode, STATUS_BREAKPOINT);
    ok(Record.NumberParameters == 1, "%lu parameters\n", Record.NumberParameters);
    ok(Record.ExceptionInformation[0] == 2, "service %Iu\n", (UINT_PTR)Record.ExceptionInformation[0]);
    ok_str(Response, "before");
}

static
VOID
TestFilter(VOID)
{
    BOOLEAN WasEnabled;
    NTSTATUS Status;

    ok_ntstatus(DbgQueryDebugFilterState(500, DPFLTR_ERROR_LEVEL), FALSE);
    ok_ntstatus(DbgQueryDebugFilterState(MAXULONG, DPFLTR_ERROR_LEVEL), FALSE);
    ok_ntstatus(DbgQueryDebugFilterState(MAXULONG, DPFLTR_INFO_LEVEL), FALSE);
    ok_ntstatus(DbgQueryDebugFilterState(MAXULONG - 1, DPFLTR_ERROR_LEVEL), FALSE);

    Status = RtlAdjustPrivilege(SE_DEBUG_PRIVILEGE, TRUE, FALSE, &WasEnabled);
    if (!NT_SUCCESS(Status))
    {
        skip("No debug privilege: 0x%lx\n", Status);
        return;
    }

    ok_ntstatus(DbgSetDebugFilterState(MAXULONG, DPFLTR_INFO_LEVEL, TRUE), STATUS_SUCCESS);
    ok_ntstatus(DbgQueryDebugFilterState(MAXULONG, DPFLTR_INFO_LEVEL), TRUE);
    ok_ntstatus(DbgQueryDebugFilterState(DPFLTR_DEFAULT_ID, DPFLTR_INFO_LEVEL), TRUE);
    ok_ntstatus(DbgSetDebugFilterState(MAXULONG, DPFLTR_INFO_LEVEL, FALSE), STATUS_SUCCESS);
    ok_ntstatus(DbgQueryDebugFilterState(DPFLTR_DEFAULT_ID, DPFLTR_INFO_LEVEL), FALSE);
    ok_ntstatus(DbgSetDebugFilterState(500, DPFLTR_ERROR_LEVEL, TRUE), STATUS_SUCCESS);
    ok_ntstatus(DbgQueryDebugFilterState(500, DPFLTR_ERROR_LEVEL), FALSE);
    ok_ntstatus(DbgSetDebugFilterState(DPFLTR_IHVDRIVER_ID, 0x28, TRUE), STATUS_SUCCESS);
    ok_ntstatus(DbgQueryDebugFilterState(DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL), TRUE);
    ok_ntstatus(DbgQueryDebugFilterState(DPFLTR_IHVDRIVER_ID, 5), TRUE);
    ok_ntstatus(DbgQueryDebugFilterState(DPFLTR_IHVDRIVER_ID, 4), FALSE);
    ok_ntstatus(DbgSetDebugFilterState(DPFLTR_IHVDRIVER_ID, 0x28, FALSE), STATUS_SUCCESS);

    RtlAdjustPrivilege(SE_DEBUG_PRIVILEGE, WasEnabled, FALSE, &WasEnabled);
}

static
VOID
TestActiveFrames(VOID)
{
    TEB_ACTIVE_FRAME First = { 1 }, Second = { 2 }, Third = { 3 };
    PTEB_ACTIVE_FRAME Before = RtlGetFrame();

    RtlPushFrame(&First);
    ok_ptr(RtlGetFrame(), &First);
    ok_ptr(First.Previous, Before);
    RtlPushFrame(&Second);
    RtlPushFrame(&Third);
    ok_ptr(RtlGetFrame(), &Third);
    ok_ptr(Third.Previous, &Second);
    RtlPopFrame(&Second);
    ok_ptr(RtlGetFrame(), &First);
    RtlPopFrame(&First);
    ok_ptr(RtlGetFrame(), Before);
}

static
DWORD
WINAPI
ThreadFlags(
    _In_ PVOID Parameter)
{
    ok_hex(NtCurrentTeb()->SameTebFlags, 0);
    return 0;
}

START_TEST(DebugPrintState)
{
    PPEB Peb = NtCurrentPeb();
    HANDLE Thread;
    PVOID Handler;

    if (Peb->BeingDebugged)
    {
        skip("A debugger is attached\n");
        return;
    }

    ok(NtCurrentTeb()->InitialThread == 1, "InitialThread is not set\n");
    ok(NtCurrentTeb()->RanProcessInit == 1, "RanProcessInit is not set\n");
    Thread = CreateThread(NULL, 0, ThreadFlags, NULL, 0, NULL);
    ok(Thread != NULL, "CreateThread failed\n");
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);

    TestFilter();
    TestActiveFrames();

    Handler = RtlAddVectoredExceptionHandler(TRUE, MessageHandler);

    if (SharedUserData->KdDebuggerEnabled & 1)
    {
        skip("The kernel debugger takes the messages\n");
    }
    else
    {
        CHECK_MESSAGE(DbgPrintEx(DPFLTR_DEFAULT_ID, DPFLTR_ERROR_LEVEL, "a"), 1, 2);
        CHECK_MESSAGE(DbgPrintEx(DPFLTR_DEFAULT_ID, DPFLTR_INFO_LEVEL, "a"), 0, 0);
        CHECK_MESSAGE(DbgPrintEx(MAXULONG, DPFLTR_INFO_LEVEL, "a"), 1, 2);
        CHECK_MESSAGE(DbgPrint("a"), 0, 0);
        CHECK_MESSAGE(DbgPrintReturnControlC("a"), 1, 2);
        TestPrompt();
    }

    Peb->BeingDebugged = TRUE;
    HandleMessage = TRUE;
    TestMessages();
    HandleMessage = FALSE;
    TestMessages();
    Peb->BeingDebugged = FALSE;

    RtlRemoveVectoredExceptionHandler(Handler);
}
