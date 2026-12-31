/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the activation context that thread pool callbacks run with
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static HANDLE First, Second, Seen, Done, Signaled;

static HANDLE
CreateContext(PCWSTR Name)
{
    static const char Format[] =
        "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">"
        "<assemblyIdentity type=\"win32\" name=\"%S\" version=\"1.0.0.0\"/></assembly>";
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    ACTCTXW Context = { sizeof(Context) };
    CHAR Text[300];
    HANDLE File, Result;
    DWORD Written;

    GetTempPathW(RTL_NUMBER_OF(Directory), Directory);
    GetTempFileNameW(Directory, L"act", 0, Path);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    sprintf(Text, Format, Name);
    WriteFile(File, Text, strlen(Text), &Written, NULL);
    CloseHandle(File);
    Context.lpSource = Path;
    Result = CreateActCtxW(&Context);
    ok(Result != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    DeleteFileW(Path);
    return Result;
}

static VOID
Note(VOID)
{
    HANDLE Current = INVALID_HANDLE_VALUE;

    ok(GetCurrentActCtx(&Current), "error %lu\n", GetLastError());
    if (Current)
        ReleaseActCtx(Current);
    Seen = Current;
    SetEvent(Done);
}

static VOID
Expect(BOOL Started, HANDLE Context)
{
    ok(Started, "error %lu\n", GetLastError());
    if (!Started)
        return;
    ok_long(WaitForSingleObject(Done, INFINITE), WAIT_OBJECT_0);
    ok(Seen == Context, "context %p instead of %p (first %p, second %p)\n", Seen, Context, First, Second);
}

static VOID NTAPI
WorkItem(PVOID Context)
{
    Note();
}

static DWORD CALLBACK
UserWorkItem(PVOID Context)
{
    Note();
    return 0;
}

static VOID CALLBACK
Simple(PTP_CALLBACK_INSTANCE Instance, PVOID Context)
{
    Note();
}

static VOID CALLBACK
Work(PTP_CALLBACK_INSTANCE Instance, PVOID Context, PTP_WORK Object)
{
    Note();
}

static VOID CALLBACK
Timer(PTP_CALLBACK_INSTANCE Instance, PVOID Context, PTP_TIMER Object)
{
    Note();
}

static VOID CALLBACK
Wait(PTP_CALLBACK_INSTANCE Instance, PVOID Context, PTP_WAIT Object, TP_WAIT_RESULT Result)
{
    Note();
}

static VOID CALLBACK
WaitOrTimer(PVOID Context, BOOLEAN Fired)
{
    Note();
}

static VOID CALLBACK
FileDone(DWORD Error, DWORD Transferred, LPOVERLAPPED Overlapped)
{
    ok_long(Error, ERROR_SUCCESS);
    ok_long(Transferred, 4);
    Note();
}

static VOID CALLBACK
FirstPart(PTP_CALLBACK_INSTANCE Instance, PVOID Context)
{
    HANDLE Current = INVALID_HANDLE_VALUE;

    GetCurrentActCtx(&Current);
    ok(Current == Context, "context %p instead of %p\n", Current, Context);
    if (Current)
        ReleaseActCtx(Current);
}

static ULONG_PTR
Activate(HANDLE Context)
{
    ULONG_PTR Cookie = 0;

    ok(ActivateActCtx(Context, &Cookie), "error %lu\n", GetLastError());
    return Cookie;
}

static VOID
Test_WorkItems(VOID)
{
    static const ULONG Flags[] = { 0, WT_EXECUTEINIOTHREAD, WT_EXECUTELONGFUNCTION, WT_EXECUTEINPERSISTENTTHREAD };
    ULONG_PTR Cookie;
    BOOL Started;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Flags); Index++)
    {
        winetest_push_context("flags %lx", Flags[Index]);
        Expect(NT_SUCCESS(RtlQueueWorkItem(WorkItem, NULL, Flags[Index])), NULL);
        Cookie = Activate(First);
        Expect(NT_SUCCESS(RtlQueueWorkItem(WorkItem, NULL, Flags[Index])), First);
        Started = QueueUserWorkItem(UserWorkItem, NULL, Flags[Index]);
        DeactivateActCtx(0, Cookie);
        Expect(Started, First);
        winetest_pop_context();
    }
}

static VOID
Test_Objects(VOID)
{
    TP_CALLBACK_ENVIRON Environment;
    FILETIME Now = { 0 };
    PTP_TIMER TimerObject;
    PTP_WORK WorkObject;
    PTP_WAIT WaitObject;
    ULONG_PTR Cookie;

    Cookie = Activate(First);
    Expect(TrySubmitThreadpoolCallback(Simple, NULL, NULL), First);
    WorkObject = CreateThreadpoolWork(Work, NULL, NULL);
    TimerObject = CreateThreadpoolTimer(Timer, NULL, NULL);
    WaitObject = CreateThreadpoolWait(Wait, NULL, NULL);
    DeactivateActCtx(0, Cookie);
    ok(WorkObject && TimerObject && WaitObject, "error %lu\n", GetLastError());
    if (!WorkObject || !TimerObject || !WaitObject)
    {
        if (WorkObject)
            CloseThreadpoolWork(WorkObject);
        if (TimerObject)
            CloseThreadpoolTimer(TimerObject);
        if (WaitObject)
            CloseThreadpoolWait(WaitObject);
        return;
    }

    /* The context of the creator counts, not the one of the thread that starts the object */
    SubmitThreadpoolWork(WorkObject);
    Expect(TRUE, First);
    Cookie = Activate(Second);
    SubmitThreadpoolWork(WorkObject);
    Expect(TRUE, First);
    SetThreadpoolTimer(TimerObject, &Now, 0, 0);
    Expect(TRUE, First);
    SetThreadpoolWait(WaitObject, Signaled, NULL);
    Expect(TRUE, First);
    DeactivateActCtx(0, Cookie);
    WaitForThreadpoolWorkCallbacks(WorkObject, FALSE);
    CloseThreadpoolWork(WorkObject);
    WaitForThreadpoolTimerCallbacks(TimerObject, FALSE);
    CloseThreadpoolTimer(TimerObject);
    WaitForThreadpoolWaitCallbacks(WaitObject, FALSE);
    CloseThreadpoolWait(WaitObject);

    WorkObject = CreateThreadpoolWork(Work, NULL, NULL);
    ok(WorkObject != NULL, "error %lu\n", GetLastError());
    if (!WorkObject)
        return;
    Cookie = Activate(First);
    SubmitThreadpoolWork(WorkObject);
    Expect(TRUE, NULL);
    WaitForThreadpoolWorkCallbacks(WorkObject, FALSE);
    CloseThreadpoolWork(WorkObject);

    ZeroMemory(&Environment, sizeof(Environment));
    Environment.Version = 3;
    Environment.CallbackPriority = TP_CALLBACK_PRIORITY_NORMAL;
    Environment.Size = sizeof(Environment);
    Expect(TrySubmitThreadpoolCallback(Simple, NULL, &Environment), First);
    Environment.ActivationContext = (struct _ACTIVATION_CONTEXT *)Second;
    Expect(TrySubmitThreadpoolCallback(Simple, NULL, &Environment), Second);
    Environment.ActivationContext = (struct _ACTIVATION_CONTEXT *)INVALID_HANDLE_VALUE;
    Expect(TrySubmitThreadpoolCallback(Simple, NULL, &Environment), NULL);

    Environment.ActivationContext = NULL;
    Environment.FinalizationCallback = Simple;
    Expect(TrySubmitThreadpoolCallback(FirstPart, First, &Environment), NULL);
    DeactivateActCtx(0, Cookie);
}

static VOID
Test_WaitsAndTimers(VOID)
{
    static const ULONG WaitFlags[] = { WT_EXECUTEONLYONCE, WT_EXECUTEONLYONCE | WT_EXECUTEINWAITTHREAD };
    static const ULONG TimerFlags[] = { WT_EXECUTEONLYONCE, WT_EXECUTEONLYONCE | WT_EXECUTEINTIMERTHREAD };
    HANDLE Queue, Object;
    ULONG_PTR Cookie;
    BOOL Started;
    ULONG Index;

    Queue = CreateTimerQueue();
    ok(Queue != NULL, "error %lu\n", GetLastError());
    if (!Queue)
        return;
    for (Index = 0; Index < RTL_NUMBER_OF(WaitFlags); Index++)
    {
        winetest_push_context("%lu", Index);
        Cookie = Activate(First);
        Started = RegisterWaitForSingleObject(&Object, Signaled, WaitOrTimer, NULL, INFINITE, WaitFlags[Index]);
        Expect(Started, First);
        if (Started)
            UnregisterWaitEx(Object, INVALID_HANDLE_VALUE);
        Started = CreateTimerQueueTimer(&Object, Queue, WaitOrTimer, NULL, 0, 0, TimerFlags[Index]);
        Expect(Started, First);
        if (Started)
            DeleteTimerQueueTimer(Queue, Object, INVALID_HANDLE_VALUE);
        Started = CreateTimerQueueTimer(&Object, Queue, WaitOrTimer, NULL, 1, 0, TimerFlags[Index]);
        Expect(Started, First);
        if (Started)
            DeleteTimerQueueTimer(Queue, Object, INVALID_HANDLE_VALUE);
        DeactivateActCtx(0, Cookie);
        Started = CreateTimerQueueTimer(&Object, Queue, WaitOrTimer, NULL, 0, 0, TimerFlags[Index]);
        Expect(Started, NULL);
        if (Started)
            DeleteTimerQueueTimer(Queue, Object, INVALID_HANDLE_VALUE);
        winetest_pop_context();
    }
    DeleteTimerQueueEx(Queue, INVALID_HANDLE_VALUE);
}

static VOID
Test_Reference(VOID)
{
    PTP_WORK WorkObject;
    ULONG_PTR Cookie;

    Cookie = Activate(Second);
    WorkObject = CreateThreadpoolWork(Work, NULL, NULL);
    DeactivateActCtx(0, Cookie);
    ReleaseActCtx(Second);
    ok(WorkObject != NULL, "error %lu\n", GetLastError());
    if (!WorkObject)
        return;
    SubmitThreadpoolWork(WorkObject);
    Expect(TRUE, Second);
    WaitForThreadpoolWorkCallbacks(WorkObject, FALSE);
    CloseThreadpoolWork(WorkObject);
}

static VOID
Test_FileCompletion(VOID)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    OVERLAPPED Overlapped = { 0 };
    ULONG_PTR Cookie;
    HANDLE File;
    BOOL Started;

    GetTempPathW(RTL_NUMBER_OF(Directory), Directory);
    GetTempFileNameW(Directory, L"act", 0, Path);
    File = CreateFileW(Path, GENERIC_WRITE | DELETE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_OVERLAPPED | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    Cookie = Activate(First);
    Started = BindIoCompletionCallback(File, FileDone, 0);
    ok(Started, "error %lu\n", GetLastError());
    if (Started)
        Expect(WriteFile(File, "test", 4, NULL, &Overlapped) || GetLastError() == ERROR_IO_PENDING, NULL);
    DeactivateActCtx(0, Cookie);
    CloseHandle(File);
}

START_TEST(TpActivationContext)
{
    Done = CreateEventW(NULL, FALSE, FALSE, NULL);
    Signaled = CreateEventW(NULL, TRUE, TRUE, NULL);
    First = CreateContext(L"first");
    Second = CreateContext(L"second");

    Test_WorkItems();
    Test_Objects();
    Test_WaitsAndTimers();
    Test_FileCompletion();
    Test_Reference();

    ReleaseActCtx(First);
    CloseHandle(Signaled);
    CloseHandle(Done);
}
