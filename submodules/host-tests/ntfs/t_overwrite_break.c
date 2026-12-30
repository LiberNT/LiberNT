/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Drive worker and oplock failures in the overwrite attribute fixture
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <ndk/iofuncs.h>
#include <hostcheck.h>

enum STEP
{
    Success,
    NoWorker,
    WaitFailed,
    WorkerExited,
    AlreadyFinished,
    BreakFailed,
    QueryFailed,
    SetFailed,
    JoinFailed
};

static enum STEP Step;
static unsigned Errors, Queries, Sets, Inspections;
static BOOL Started, Released, Joined, ThreadClosed, EventClosed, Freed, Drained;
static int File, Event, Worker;
static void *Context;

static HANDLE Start(void *Argument)
{
    Context = Argument;
    Started = Step != NoWorker;
    return Started ? &Worker : NULL;
}

static BOOL Close(HANDLE Handle)
{
    if (Handle == &File)
    {
        HOST_CHECK(!Released);
        Released = TRUE;
    }
    else if (Handle == &Worker)
    {
        HOST_CHECK(Released && Joined && !ThreadClosed);
        ThreadClosed = TRUE;
    }
    else
    {
        HOST_CHECK(Handle == &Event && Released && !EventClosed);
        HOST_CHECK(!Started || Joined);
        EventClosed = TRUE;
    }
    return TRUE;
}

static void FreeName(void)
{
    HOST_CHECK(!Started || Joined);
    HOST_CHECK(Released && EventClosed && !Freed);
    Freed = TRUE;
}

static DWORD Notify(DWORD Count, const HANDLE *Objects, BOOL All, DWORD Timeout);
static DWORD WaitOne(HANDLE Handle, BOOL Fallback);

static NTSTATUS Query(PFILE_BASIC_INFORMATION Basic)
{
    HOST_CHECK(Started && !Released);
    ++Queries;
    ZeroMemory(Basic, sizeof(*Basic));
    return Step == QueryFailed ? STATUS_IO_DEVICE_ERROR : STATUS_SUCCESS;
}

static NTSTATUS Set(PFILE_BASIC_INFORMATION Basic)
{
    HOST_CHECK(Started && !Released && Queries == 1);
    HOST_CHECK(Basic->FileAttributes == FILE_ATTRIBUTE_HIDDEN);
    ++Sets;
    return Step == SetFailed ? STATUS_IO_DEVICE_ERROR : STATUS_SUCCESS;
}

#define OW_A FILE_ATTRIBUTE_ARCHIVE
#define ok(Test, ...) do { if (!(Test)) ++Errors; } while (0)
#define RtlDosPathNameToNtPathName_U(...) TRUE
#define RtlFreeUnicodeString(Name) FreeName()
#define MakeItem(Flags) TRUE
#define CreateFileW(...) (&File)
#define CreateEventW(...) (&Event)
#define SetLastError(Value) ((void)0)
#define GetLastError() ERROR_IO_PENDING
#define DeviceIoControl(...) FALSE
#define CreateThread(A, B, Routine, Arg, Flags, Id) Start(Arg)
#define CloseHandle(Handle) Close(Handle)
#define WaitForSingleObject(Handle, Timeout) WaitOne(Handle, FALSE)
#define NtWaitForSingleObject(Handle, Alertable, Timeout) WaitOne(Handle, TRUE)
#define WaitForMultipleObjects(Count, Objects, All, Timeout) Notify(Count, Objects, All, Timeout)
#define GetOverlappedResult(...) (Step != BreakFailed)
#define NtQueryInformationFile(File, Io, Basic, Size, Class) Query(Basic)
#define NtSetInformationFile(File, Io, Basic, Size, Class) Set(Basic)
#define CheckItem(...) do { HOST_CHECK(Joined && Released); ++Inspections; } while (0)

#include "oplock.h"

static DWORD Notify(DWORD Count, const HANDLE *Objects, BOOL All, DWORD Timeout)
{
    OVERWRITE_RACE *Race = Context;

    HOST_CHECK(Started && !Released);
    HOST_CHECK(Count == 2 && Objects[0] == &Event && Objects[1] == &Worker);
    HOST_CHECK(!All && Timeout == INFINITE);
    if (Step == WaitFailed)
        return WAIT_FAILED;
    if (Step == AlreadyFinished)
        Race->Status = STATUS_SUCCESS;
    return Step == WorkerExited ? WAIT_OBJECT_0 + 1 : WAIT_OBJECT_0;
}

static DWORD WaitOne(HANDLE Handle, BOOL Fallback)
{
    OVERWRITE_RACE *Race = Context;

    if (Handle == &Event)
    {
        HOST_CHECK(Released && !EventClosed);
        Drained = TRUE;
        return WAIT_OBJECT_0;
    }
    HOST_CHECK(Handle == &Worker && Started && Released && !ThreadClosed);
    HOST_CHECK(!Freed && !Joined);
    if (Step == JoinFailed && !Fallback)
        return WAIT_FAILED;
    Race->Status = STATUS_ACCESS_DENIED;
    Joined = TRUE;
    return WAIT_OBJECT_0;
}

static void Run(enum STEP Failure)
{
    const OVERWRITE_BREAK_TEST Test = { FILE_ATTRIBUTE_HIDDEN, STATUS_ACCESS_DENIED, FILE_ATTRIBUTE_HIDDEN | OW_A };

    Step = Failure;
    Errors = Queries = Sets = Inspections = 0;
    Started = Released = Joined = ThreadClosed = EventClosed = Freed = Drained = FALSE;
    TestAttributeDuringBreak(0, &Test);
    HOST_CHECK_MSG(Errors == (Step != Success), "step %d reported %u failures", Step, Errors);
    HOST_CHECK(Released && EventClosed && Freed);
    HOST_CHECK(Started == (Step != NoWorker));
    HOST_CHECK(Joined == Started && ThreadClosed == Started);
    HOST_CHECK(Drained == (Step == NoWorker || Step == WaitFailed || Step == WorkerExited || Step == BreakFailed));
    HOST_CHECK(Queries == (Step == Success || Step == QueryFailed || Step == SetFailed || Step == JoinFailed));
    HOST_CHECK(Sets == (Step == Success || Step == SetFailed || Step == JoinFailed));
    HOST_CHECK(Inspections == (Step == Success));
}

int main(void)
{
    for (int Failure = Success; Failure <= JoinFailed; ++Failure)
        Run((enum STEP)Failure);
    return HOST_CHECK_DONE();
}
