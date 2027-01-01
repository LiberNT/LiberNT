/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Drive worker and oplock failures in the overwrite attribute fixture
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "modules/rostests/apitests/ntfs/OverwriteAttributes.c"
#include <hostapitest.h>

enum STEP
{
    Success,
    NoName,
    NoItem,
    NoHolder,
    NoEvent,
    Granted,
    Refused,
    NoWorker,
    WaitFailed,
    WorkerExited,
    AlreadyFinished,
    BreakFailed,
    QueryFailed,
    SetFailed,
    JoinFailed,
    Overwritten
};

static enum STEP Step;
static unsigned Queries, Sets, Inspections, Handles, Names;
static BOOL Started, Released, Joined, Drained;
static int New, Holder, Event, Worker, Opened;
static LPTHREAD_START_ROUTINE Routine;
static PVOID Context;
static DWORD Attributes, Size, LastError;

DWORD WINAPI GetLastError(void) { return LastError; }
VOID WINAPI SetLastError(DWORD Error) { LastError = Error; }
VOID WINAPI ExitProcess(UINT Code) { exit(Code); }

BOOLEAN NTAPI
RtlDosPathNameToNtPathName_U(PCWSTR Path, PUNICODE_STRING Name, PCWSTR *Part, PRTL_RELATIVE_NAME_U Relative)
{
    HOST_CHECK(Path == Item);
    if (Step == NoName)
        return FALSE;
    RtlInitUnicodeString(Name, L"\\??\\T:\\item.txt");
    Names++;
    return TRUE;
}

VOID NTAPI
RtlFreeUnicodeString(PUNICODE_STRING Name)
{
    HOST_CHECK(Names == 1 && Started == Joined && !Handles);
    Names--;
}

BOOL WINAPI
SetFileAttributesW(LPCWSTR Path, DWORD Requested)
{
    HOST_CHECK(Path == Item && !Handles);
    Attributes = Requested;
    return TRUE;
}

BOOL WINAPI DeleteFileW(LPCWSTR Path) { Size = 0; return TRUE; }

HANDLE WINAPI
CreateFileW(LPCWSTR Path, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security, DWORD Disposition, DWORD Flags,
            HANDLE Template)
{
    HOST_CHECK(Path == Item && !Handles);
    if (Disposition == CREATE_NEW && Step != NoItem)
        return Handles++, &New;
    if (Disposition == OPEN_EXISTING && Step != NoHolder)
        return Handles++, &Holder;
    LastError = ERROR_ACCESS_DENIED;
    return INVALID_HANDLE_VALUE;
}

BOOL WINAPI
WriteFile(HANDLE Handle, LPCVOID Buffer, DWORD Length, LPDWORD Written, LPOVERLAPPED Overlapped)
{
    HOST_CHECK(Handle == &New);
    *Written = Size = Length;
    return TRUE;
}

HANDLE WINAPI
CreateEventW(LPSECURITY_ATTRIBUTES Security, BOOL Manual, BOOL State, LPCWSTR Name)
{
    HOST_CHECK(Manual && !State);
    if (Step == NoEvent)
        return NULL;
    Handles++;
    return &Event;
}

BOOL WINAPI
DeviceIoControl(HANDLE Handle, DWORD Code, LPVOID In, DWORD InSize, LPVOID Out, DWORD OutSize, LPDWORD Got,
                LPOVERLAPPED Overlapped)
{
    HOST_CHECK(Handle == &Holder && Code == FSCTL_REQUEST_BATCH_OPLOCK && Overlapped->hEvent == &Event);
    LastError = Step == Refused ? ERROR_OPLOCK_NOT_GRANTED : ERROR_IO_PENDING;
    return Step == Granted;
}

HANDLE WINAPI
CreateThread(LPSECURITY_ATTRIBUTES Security, SIZE_T Stack, LPTHREAD_START_ROUTINE Start, LPVOID Argument, DWORD Flags,
             LPDWORD Id)
{
    if (Step == NoWorker)
        return NULL;
    Routine = Start;
    Context = Argument;
    Started = TRUE;
    Handles++;
    return &Worker;
}

/* The overwrite waits in its open until the holder is closed */
static VOID
Finish(VOID)
{
    HOST_CHECK(Started && !Joined && Names == 1);
    HOST_CHECK(Routine(Context) == 0);
    Joined = TRUE;
}

DWORD WINAPI
WaitForMultipleObjects(DWORD Count, const HANDLE *Objects, BOOL All, DWORD Timeout)
{
    HOST_CHECK(Started && !Released && Count == 2 && Objects[0] == &Event && Objects[1] == &Worker);
    HOST_CHECK(!All && Timeout == INFINITE);
    if (Step == WaitFailed)
        return WAIT_FAILED;
    if (Step == AlreadyFinished)
        Finish();
    return Step == WorkerExited ? WAIT_OBJECT_0 + 1 : WAIT_OBJECT_0;
}

BOOL WINAPI
GetOverlappedResult(HANDLE Handle, LPOVERLAPPED Overlapped, LPDWORD Got, BOOL Wait)
{
    HOST_CHECK(Handle == &Holder && !Released && !Wait);
    LastError = ERROR_IO_DEVICE;
    return Step != BreakFailed;
}

NTSTATUS NTAPI
NtCreateFile(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Object, PIO_STATUS_BLOCK Io, PLARGE_INTEGER Allocation,
             ULONG Requested, ULONG Share, ULONG Disposition, ULONG Options, PVOID Ea, ULONG EaLength)
{
    HOST_CHECK(Names == 1 && Disposition == FILE_OVERWRITE_IF && Requested == FILE_ATTRIBUTE_NORMAL);
    if (Step != Overwritten)
        return STATUS_ACCESS_DENIED;
    Size = 0;
    Handles++;
    *Handle = &Opened;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
NtQueryInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Io, PVOID Data, ULONG Length, FILE_INFORMATION_CLASS Class)
{
    PFILE_BASIC_INFORMATION Basic = Data;

    HOST_CHECK(Handle == &Holder && Started && !Released && Class == FileBasicInformation);
    ++Queries;
    FillMemory(Basic, sizeof(*Basic), 1);
    Basic->FileAttributes = Attributes;
    return Step == QueryFailed ? STATUS_IO_DEVICE_ERROR : STATUS_SUCCESS;
}

NTSTATUS NTAPI
NtSetInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Io, PVOID Data, ULONG Length, FILE_INFORMATION_CLASS Class)
{
    PFILE_BASIC_INFORMATION Basic = Data;

    HOST_CHECK(Handle == &Holder && !Released && Queries == 1 && Class == FileBasicInformation);
    HOST_CHECK(!Basic->CreationTime.QuadPart && !Basic->LastAccessTime.QuadPart && !Basic->LastWriteTime.QuadPart &&
               !Basic->ChangeTime.QuadPart);
    ++Sets;
    if (Step == SetFailed)
        return STATUS_IO_DEVICE_ERROR;
    Attributes = Basic->FileAttributes;
    return STATUS_SUCCESS;
}

BOOL WINAPI
CloseHandle(HANDLE Handle)
{
    HOST_CHECK(Handles != 0);
    Handles--;
    if (Handle == &Holder)
        Released = TRUE;
    else if (Handle == &Worker)
        HOST_CHECK(Released && Joined);
    else if (Handle == &Event)
        HOST_CHECK((Released || Step == NoHolder) && Started == Joined);
    else
        HOST_CHECK(Handle == &New);
    return TRUE;
}

NTSTATUS NTAPI
NtClose(HANDLE Handle)
{
    HOST_CHECK(Handle == &Opened);
    Handles--;
    return STATUS_SUCCESS;
}

DWORD WINAPI
WaitForSingleObject(HANDLE Handle, DWORD Timeout)
{
    HOST_CHECK(Handle == &Worker && Released && Timeout == INFINITE);
    if (Step == JoinFailed)
        return WAIT_FAILED;
    if (Step != AlreadyFinished)
        Finish();
    return WAIT_OBJECT_0;
}

NTSTATUS NTAPI
NtWaitForSingleObject(HANDLE Handle, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    HOST_CHECK(Released && !Alertable && !Timeout);
    if (Handle == &Event)
    {
        Drained = TRUE;
        return STATUS_SUCCESS;
    }
    HOST_CHECK(Handle == &Worker && Step == JoinFailed);
    Finish();
    return STATUS_SUCCESS;
}

BOOL WINAPI
GetFileAttributesExW(LPCWSTR Path, GET_FILEEX_INFO_LEVELS Level, LPVOID Data)
{
    WIN32_FILE_ATTRIBUTE_DATA *Read = Data;

    HOST_CHECK(Path == Item && Joined && Released);
    ++Inspections;
    ZeroMemory(Read, sizeof(*Read));
    Read->dwFileAttributes = Attributes;
    Read->nFileSizeLow = Size;
    return TRUE;
}

static void
Run(enum STEP Failure)
{
    const OVERWRITE_BREAK_TEST Test = { FILE_ATTRIBUTE_HIDDEN, STATUS_ACCESS_DENIED, FILE_ATTRIBUTE_HIDDEN | OW_A };

    Step = Failure;
    Queries = Sets = Inspections = Handles = Names = Size = Attributes = winetest_failures = 0;
    Started = Released = Joined = Drained = FALSE;
    TestAttributeDuringBreak(0, &Test);
    /* An overwrite that goes through shows in its status and in the size */
    HOST_CHECK_MSG(winetest_failures == (Step == Overwritten ? 1 : Step != Success), "step %d reported %d failures", Step,
                   (int)winetest_failures);
    HOST_CHECK_MSG(!Handles && !Names && Released == (Step == Success || Step > NoHolder), "step %d: %u handles, %u names", Step, Handles, Names);
    HOST_CHECK(Started == (Step == Success || Step > NoWorker) && Joined == Started);
    HOST_CHECK(Drained == (Step == NoWorker || Step == WaitFailed || Step == WorkerExited || Step == BreakFailed));
    HOST_CHECK(Queries == (Step == Success || Step >= QueryFailed));
    HOST_CHECK(Sets == (Step == Success || Step >= SetFailed));
    HOST_CHECK(Inspections == (Step == Success || Step == Overwritten));
}

int
main(void)
{
    wcscpy(Item, L"T:\\item.txt");
    for (int Failure = Success; Failure <= Overwritten; ++Failure)
        Run((enum STEP)Failure);
    return HOST_CHECK_DONE();
}
