/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for work items, timer queues and completion callbacks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define TEST_TIMEOUT 5000

static HANDLE Done, ApcDone, Release;
static DWORD CallbackThread, ApcThread;
static BOOL HadToken;
static ULONG CompletionStatus, CompletionBytes;
static PVOID CompletionOverlapped;

static
VOID
CALLBACK
ApcRoutine(ULONG_PTR Parameter)
{
    ApcThread = GetCurrentThreadId();
    SetEvent(ApcDone);
}

static
VOID
CALLBACK
ReportThread(PVOID Context)
{
    HANDLE Token = NULL;

    CallbackThread = GetCurrentThreadId();
    HadToken = OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &Token);
    if (Token != NULL)
        CloseHandle(Token);
    if (Context != NULL)
        QueueUserAPC(ApcRoutine, GetCurrentThread(), 0);
    SetEvent(Done);
}

static
VOID
CALLBACK
BlockCallback(PVOID Context)
{
    SetEvent(Done);
    WaitForSingleObject(Release, INFINITE);
}

static
VOID
CALLBACK
TimerReportThread(PVOID Context, BOOLEAN Fired)
{
    ok_int(Fired, TRUE);
    ReportThread(NULL);
}

static
VOID
CALLBACK
TimerBlock(PVOID Context, BOOLEAN Fired)
{
    BlockCallback(NULL);
}

static
VOID
CALLBACK
Completion(ULONG Status, ULONG Bytes, PVOID Overlapped)
{
    CompletionStatus = Status;
    CompletionBytes = Bytes;
    CompletionOverlapped = Overlapped;
    SetEvent(Done);
}

static
VOID
WaitDone(HANDLE Event, ULONG Line)
{
    ok_(__FILE__, Line)(WaitForSingleObject(Event, TEST_TIMEOUT) == WAIT_OBJECT_0, "nothing happened\n");
}
#define WaitFor(Event) WaitDone(Event, __LINE__)

static
VOID
TestApcs(VOID)
{
    static const ULONG Flags[] =
    {
        WT_EXECUTEDEFAULT, WT_EXECUTEINIOTHREAD, WT_EXECUTELONGFUNCTION, WT_EXECUTEINPERSISTENTTHREAD
    };
    HANDLE Thread;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Flags); i++)
    {
        ok_ntstatus(RtlQueueWorkItem(ReportThread, UlongToPtr(1), Flags[i]), STATUS_SUCCESS);
        WaitFor(Done);
        WaitFor(ApcDone);
        ok_long(ApcThread, CallbackThread);

        Thread = OpenThread(THREAD_ALL_ACCESS, FALSE, CallbackThread);
        ok(Thread != NULL, "the worker thread is gone\n");
        ok(QueueUserAPC(ApcRoutine, Thread, 0), "QueueUserAPC failed: %lu\n", GetLastError());
        WaitFor(ApcDone);
        ok_long(ApcThread, CallbackThread);
        CloseHandle(Thread);
    }
}

static
VOID
TestPersistentThread(VOID)
{
    HANDLE Queue, Timer;
    DWORD Persistent;

    ok_ntstatus(RtlQueueWorkItem(ReportThread, NULL, WT_EXECUTEINPERSISTENTTHREAD), STATUS_SUCCESS);
    WaitFor(Done);
    Persistent = CallbackThread;

    ok_ntstatus(RtlCreateTimerQueue(&Queue), STATUS_SUCCESS);
    ok_ntstatus(RtlCreateTimer(Queue, &Timer, TimerReportThread, NULL, 1, 0, WT_EXECUTEINTIMERTHREAD), STATUS_SUCCESS);
    WaitFor(Done);
    ok_long(CallbackThread, Persistent);
    ok_ntstatus(RtlCreateTimer(Queue, &Timer, TimerReportThread, NULL, 1, 0, WT_EXECUTEINPERSISTENTTHREAD),
                STATUS_SUCCESS);
    WaitFor(Done);
    ok_long(CallbackThread, Persistent);
    ok_ntstatus(RtlDeleteTimerQueueEx(Queue, INVALID_HANDLE_VALUE), STATUS_SUCCESS);

    ok_ntstatus(RtlQueueWorkItem(BlockCallback, NULL, WT_EXECUTEINIOTHREAD), STATUS_SUCCESS);
    WaitFor(Done);
    ok_ntstatus(RtlQueueWorkItem(ReportThread, NULL, WT_EXECUTEINIOTHREAD), STATUS_SUCCESS);
    WaitFor(Done);
    SetEvent(Release);
}

static
VOID
TestTransferredToken(VOID)
{
    HANDLE Queue, Timer;

    ok_ntstatus(RtlCreateTimerQueue(&Queue), STATUS_SUCCESS);
    ok(ImpersonateSelf(SecurityImpersonation), "ImpersonateSelf failed: %lu\n", GetLastError());
    ok_ntstatus(RtlQueueWorkItem(ReportThread, NULL, WT_EXECUTEDEFAULT), STATUS_SUCCESS);
    WaitFor(Done);
    ok_int(HadToken, FALSE);
    ok_ntstatus(RtlQueueWorkItem(ReportThread, NULL, WT_TRANSFER_IMPERSONATION), STATUS_SUCCESS);
    WaitFor(Done);
    ok_int(HadToken, TRUE);
    ok_ntstatus(RtlCreateTimer(Queue, &Timer, TimerReportThread, NULL, 1, 0, WT_TRANSFER_IMPERSONATION),
                STATUS_SUCCESS);
    RevertToSelf();
    WaitFor(Done);
    ok_int(HadToken, TRUE);
    ok_ntstatus(RtlQueueWorkItem(ReportThread, NULL, WT_TRANSFER_IMPERSONATION), STATUS_SUCCESS);
    WaitFor(Done);
    ok_int(HadToken, FALSE);
    ok_ntstatus(RtlDeleteTimerQueueEx(Queue, INVALID_HANDLE_VALUE), STATUS_SUCCESS);
}

static
VOID
TestQueueDeletion(VOID)
{
    HANDLE Queue, Timer, Event = CreateEventW(NULL, FALSE, FALSE, NULL);

    ok_ntstatus(RtlCreateTimerQueue(&Queue), STATUS_SUCCESS);
    ok_ntstatus(RtlCreateTimer(Queue, &Timer, TimerReportThread, NULL, 1000000, 0, 0), STATUS_SUCCESS);
    ok_ntstatus(RtlDeleteTimerQueueEx(Queue, NULL), STATUS_SUCCESS);

    ok_ntstatus(RtlCreateTimerQueue(&Queue), STATUS_SUCCESS);
    ok_ntstatus(RtlDeleteTimerQueueEx(Queue, Event), STATUS_SUCCESS);
    WaitFor(Event);

    ok_ntstatus(RtlCreateTimerQueue(&Queue), STATUS_SUCCESS);
    ok_ntstatus(RtlCreateTimer(Queue, &Timer, TimerBlock, NULL, 1, 0, 0), STATUS_SUCCESS);
    WaitFor(Done);
    ok_ntstatus(RtlDeleteTimerQueueEx(Queue, Event), STATUS_PENDING);
    ok_long(WaitForSingleObject(Event, 0), WAIT_TIMEOUT);
    SetEvent(Release);
    WaitFor(Event);

    ok_ntstatus(RtlCreateTimerQueue(&Queue), STATUS_SUCCESS);
    ok_ntstatus(RtlCreateTimer(Queue, &Timer, TimerBlock, NULL, 1, 0, 0), STATUS_SUCCESS);
    WaitFor(Done);
    ok_ntstatus(RtlDeleteTimer(Queue, Timer, NULL), STATUS_PENDING);
    ok_ntstatus(RtlDeleteTimerQueueEx(Queue, NULL), STATUS_SUCCESS);
    SetEvent(Release);
    CloseHandle(Event);
}

static
VOID
TestCompletion(VOID)
{
    WCHAR Path[MAX_PATH];
    OVERLAPPED Overlapped = { 0 };
    UCHAR Buffer[8];
    ULONG Flags;
    HANDLE File, Server, Client;

    GetTempPathW(MAX_PATH, Path);
    wcscat(Path, L"RtlWorkItems.tmp");
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                       FILE_FLAG_OVERLAPPED | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFile failed: %lu\n", GetLastError());
    for (Flags = 1; Flags != 0; Flags <<= 1)
        ok_ntstatus(RtlSetIoCompletionCallback(File, (PIO_APC_ROUTINE)Completion, Flags), STATUS_INVALID_PARAMETER);
    ok_ntstatus(RtlSetIoCompletionCallback(File, (PIO_APC_ROUTINE)Completion, 0), STATUS_SUCCESS);
    WriteFile(File, "abcdef", 6, NULL, &Overlapped);
    WaitFor(Done);
    ok_hex(CompletionStatus, STATUS_SUCCESS);
    ok_long(CompletionBytes, 6);
    ok_ptr(CompletionOverlapped, &Overlapped);
    CloseHandle(File);

    Server = CreateNamedPipeW(L"\\\\.\\pipe\\RtlWorkItems", PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED, 0, 1,
                              64, 64, 0, NULL);
    Client = CreateFileW(L"\\\\.\\pipe\\RtlWorkItems", GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(Client != INVALID_HANDLE_VALUE, "CreateFile failed: %lu\n", GetLastError());
    ok_ntstatus(RtlSetIoCompletionCallback(Server, (PIO_APC_ROUTINE)Completion, 0), STATUS_SUCCESS);
    ReadFile(Server, Buffer, 4, NULL, &Overlapped);
    CancelIo(Server);
    WaitFor(Done);
    ok_hex(CompletionStatus, STATUS_CANCELLED);
    ok_long(CompletionBytes, 0);
    CloseHandle(Client);
    CloseHandle(Server);
}

START_TEST(RtlWorkItems)
{
    Done = CreateEventW(NULL, FALSE, FALSE, NULL);
    ApcDone = CreateEventW(NULL, FALSE, FALSE, NULL);
    Release = CreateEventW(NULL, FALSE, FALSE, NULL);

    TestApcs();
    TestPersistentThread();
    TestTransferredToken();
    TestQueueDeletion();
    TestCompletion();

    CloseHandle(Done);
    CloseHandle(ApcDone);
    CloseHandle(Release);
}
