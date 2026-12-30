/*
 * PROJECT:     LiberNT package queue
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Download threads and install loop driven by the queue scheduler
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <windows.h>
#include <assert.h>
#include <libernt/pkgqueue.h>

struct _PKGQ_QUEUE
{
    CRITICAL_SECTION Lock;
    HANDLE Wake;
    PKGQ_CORE Core;
    PKGQ_CALLBACKS Callbacks;
    PKGQ_STATE *States;
    PULONG Ready;
    PDWORD Results;
    PULONG Flags;
    PULONG Requires;
};

static VOID
PkgqNotify(
    _In_ PPKGQ_QUEUE Queue,
    _In_ ULONG Index,
    _In_ PKGQ_STATE State,
    _In_ ULONG Percent,
    _In_ DWORD Result)
{
    if (Queue->Callbacks.Changed)
        Queue->Callbacks.Changed(Queue->Callbacks.Context, Index, State, Percent, Result);
}

/* Reports the items that a cancel moved straight to PkgqCancelled. */
static VOID
PkgqNotifyCancelled(
    _In_ PPKGQ_QUEUE Queue,
    _In_reads_(Queue->Core.Count) const PKGQ_STATE *Before)
{
    ULONG Index;

    for (Index = 0; Index < Queue->Core.Count; Index++)
    {
        if (Before[Index] != PkgqCancelled && Queue->States[Index] == PkgqCancelled)
            PkgqNotify(Queue, Index, PkgqCancelled, (ULONG)-1, ERROR_CANCELLED);
    }
}

PPKGQ_QUEUE
PkgqCreate(
    _In_ ULONG Count,
    _In_reads_opt_(Count) const ULONG *Flags,
    _In_ const PKGQ_CALLBACKS *Callbacks)
{
    PPKGQ_QUEUE Queue;
    SIZE_T Slots = Count ? Count : 1;

    assert(Callbacks != NULL);
    assert(Callbacks->Download != NULL && Callbacks->Install != NULL);

    Queue = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Queue));
    if (!Queue)
        return NULL;
    Queue->States = HeapAlloc(GetProcessHeap(), 0, Slots * sizeof(*Queue->States));
    Queue->Ready = HeapAlloc(GetProcessHeap(), 0, Slots * sizeof(*Queue->Ready));
    Queue->Results = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Slots * sizeof(*Queue->Results));
    Queue->Flags = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Slots * sizeof(*Queue->Flags));
    Queue->Requires = HeapAlloc(GetProcessHeap(), 0, Slots * sizeof(*Queue->Requires));
    Queue->Wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!Queue->States || !Queue->Ready || !Queue->Results || !Queue->Flags || !Queue->Requires || !Queue->Wake)
    {
        if (Queue->Wake)
            CloseHandle(Queue->Wake);
        HeapFree(GetProcessHeap(), 0, Queue->States);
        HeapFree(GetProcessHeap(), 0, Queue->Ready);
        HeapFree(GetProcessHeap(), 0, Queue->Results);
        HeapFree(GetProcessHeap(), 0, Queue->Flags);
        HeapFree(GetProcessHeap(), 0, Queue->Requires);
        HeapFree(GetProcessHeap(), 0, Queue);
        return NULL;
    }
    if (Flags)
        CopyMemory(Queue->Flags, Flags, Count * sizeof(*Flags));
    InitializeCriticalSection(&Queue->Lock);
    Queue->Callbacks = *Callbacks;
    PkgqCoreInit(&Queue->Core, Count, Queue->Flags, Queue->States, Queue->Ready, Queue->Requires);
    return Queue;
}

static DWORD WINAPI
PkgqDownloadThread(
    _In_ LPVOID Parameter)
{
    PPKGQ_QUEUE Queue = Parameter;

    for (;;)
    {
        ULONG Index;
        BOOLEAN Started;
        PKGQ_STATE Reported, State;
        DWORD Result;

        EnterCriticalSection(&Queue->Lock);
        Started = PkgqCoreNextDownload(&Queue->Core, &Index);
        assert(Started || Queue->Core.Cancelled || Queue->Core.NextDownload == Queue->Core.Count);
        LeaveCriticalSection(&Queue->Lock);
        if (!Started)
            break;

        PkgqNotify(Queue, Index, PkgqDownloading, 0, ERROR_SUCCESS);
        Result = Queue->Callbacks.Download(Queue->Callbacks.Context, Queue, Index);

        /* Reported before the scheduler can hand the item to the install loop, which reports PkgqInstalling */
        Reported = Result == ERROR_SUCCESS ? PkgqDownloaded : PkgqFailed;
        PkgqNotify(Queue, Index, Reported, Result == ERROR_SUCCESS ? 100 : (ULONG)-1, Result);

        EnterCriticalSection(&Queue->Lock);
        assert(Queue->States[Index] == PkgqDownloading);
        Queue->Results[Index] = Result;
        PkgqCoreDownloadDone(&Queue->Core, Index, Result == ERROR_SUCCESS);
        State = Queue->States[Index];
        assert(State == Reported || (State == PkgqCancelled && Reported == PkgqDownloaded));
        LeaveCriticalSection(&Queue->Lock);

        if (State != Reported)
            PkgqNotify(Queue, Index, State, (ULONG)-1, ERROR_CANCELLED);
        SetEvent(Queue->Wake);
    }
    SetEvent(Queue->Wake);
    return 0;
}

BOOLEAN
PkgqRequire(
    _Inout_ PPKGQ_QUEUE Queue,
    _In_ ULONG Index,
    _In_ ULONG Required)
{
    BOOLEAN Added;

    assert(Queue != NULL);
    EnterCriticalSection(&Queue->Lock);
    Added = PkgqCoreRequire(&Queue->Core, Index, Required);
    LeaveCriticalSection(&Queue->Lock);
    return Added;
}

DWORD
PkgqRun(
    _Inout_ PPKGQ_QUEUE Queue)
{
    HANDLE Threads[PKGQ_DOWNLOAD_SLOTS];
    ULONG ThreadCount, Index;

    assert(Queue != NULL);

    for (ThreadCount = 0; ThreadCount < PKGQ_DOWNLOAD_SLOTS; ThreadCount++)
    {
        Threads[ThreadCount] = CreateThread(NULL, 0, PkgqDownloadThread, Queue, 0, NULL);
        if (!Threads[ThreadCount])
            break;
    }
    if (ThreadCount == 0)
        return GetLastError();

    for (;;)
    {
        BOOLEAN Started, Finished;
        DWORD Result;

        EnterCriticalSection(&Queue->Lock);
        Started = PkgqCoreNextInstall(&Queue->Core, &Index);
        Finished = !Started && PkgqCoreFinished(&Queue->Core);
        LeaveCriticalSection(&Queue->Lock);
        if (Finished)
            break;
        if (!Started)
        {
            WaitForSingleObject(Queue->Wake, INFINITE);
            continue;
        }

        PkgqNotify(Queue, Index, PkgqInstalling, (ULONG)-1, ERROR_SUCCESS);
        Result = Queue->Callbacks.Install(Queue->Callbacks.Context, Queue, Index);

        EnterCriticalSection(&Queue->Lock);
        Queue->Results[Index] = Result;
        PkgqCoreInstallDone(&Queue->Core, Index, Result == ERROR_SUCCESS);
        LeaveCriticalSection(&Queue->Lock);

        PkgqNotify(Queue, Index, Result == ERROR_SUCCESS ? PkgqInstalled : PkgqFailed, (ULONG)-1, Result);
    }

    WaitForMultipleObjects(ThreadCount, Threads, TRUE, INFINITE);
    for (Index = 0; Index < ThreadCount; Index++)
        CloseHandle(Threads[Index]);
    return ERROR_SUCCESS;
}

VOID
PkgqReportProgress(
    _In_ PPKGQ_QUEUE Queue,
    _In_ ULONG Index,
    _In_ ULONG Percent)
{
    assert(Index < Queue->Core.Count);
    assert(Percent <= 100 || Percent == (ULONG)-1);
    PkgqNotify(Queue, Index, PkgqDownloading, Percent, ERROR_SUCCESS);
}

VOID
PkgqCancel(
    _Inout_ PPKGQ_QUEUE Queue)
{
    PKGQ_STATE *Before;

    Before = HeapAlloc(GetProcessHeap(), 0, (Queue->Core.Count ? Queue->Core.Count : 1) * sizeof(*Before));
    EnterCriticalSection(&Queue->Lock);
    if (Before)
        CopyMemory(Before, Queue->States, Queue->Core.Count * sizeof(*Before));
    PkgqCoreCancel(&Queue->Core);
    LeaveCriticalSection(&Queue->Lock);
    if (Before)
    {
        PkgqNotifyCancelled(Queue, Before);
        HeapFree(GetProcessHeap(), 0, Before);
    }
    SetEvent(Queue->Wake);
}

BOOLEAN
PkgqIsCancelled(
    _In_ PPKGQ_QUEUE Queue)
{
    BOOLEAN Cancelled;

    EnterCriticalSection(&Queue->Lock);
    Cancelled = Queue->Core.Cancelled;
    LeaveCriticalSection(&Queue->Lock);
    return Cancelled;
}

PKGQ_STATE
PkgqGetState(
    _In_ PPKGQ_QUEUE Queue,
    _In_ ULONG Index)
{
    PKGQ_STATE State;

    assert(Index < Queue->Core.Count);
    EnterCriticalSection(&Queue->Lock);
    State = Queue->States[Index];
    LeaveCriticalSection(&Queue->Lock);
    return State;
}

DWORD
PkgqGetResult(
    _In_ PPKGQ_QUEUE Queue,
    _In_ ULONG Index)
{
    DWORD Result;

    assert(Index < Queue->Core.Count);
    EnterCriticalSection(&Queue->Lock);
    Result = Queue->Results[Index];
    LeaveCriticalSection(&Queue->Lock);
    return Result;
}

VOID
PkgqDestroy(
    _In_opt_ PPKGQ_QUEUE Queue)
{
    if (!Queue)
        return;
    DeleteCriticalSection(&Queue->Lock);
    CloseHandle(Queue->Wake);
    HeapFree(GetProcessHeap(), 0, Queue->States);
    HeapFree(GetProcessHeap(), 0, Queue->Ready);
    HeapFree(GetProcessHeap(), 0, Queue->Results);
    HeapFree(GetProcessHeap(), 0, Queue->Flags);
    HeapFree(GetProcessHeap(), 0, Queue->Requires);
    HeapFree(GetProcessHeap(), 0, Queue);
}
