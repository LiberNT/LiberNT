/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that file reads and writes are counted for the system and the process
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define IO_COUNTERS_CALLS 8
#define IO_COUNTERS_CHUNK 512

static
BOOLEAN
QueryCounters(
    _Out_ PSYSTEM_PERFORMANCE_INFORMATION System,
    _Out_opt_ PIO_COUNTERS Process)
{
    NTSTATUS Status;

    Status = NtQuerySystemInformation(SystemPerformanceInformation, System, sizeof(*System), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status) || Process == NULL)
        return NT_SUCCESS(Status);

    Status = NtQueryInformationProcess(NtCurrentProcess(), ProcessIoCounters, Process, sizeof(*Process), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    return NT_SUCCESS(Status);
}

static
VOID
TestDirectoryMap(
    _In_ PCWSTR Directory)
{
    SYSTEM_PERFORMANCE_INFORMATION Before, After;
    IO_STATUS_BLOCK IoStatus;
    ULONG Buffer[256];
    NTSTATUS Status;
    HANDLE Handle;

    Handle = CreateFileW(Directory, FILE_LIST_DIRECTORY | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "Opening directory failed with %lu\n", GetLastError());
    if (Handle == INVALID_HANDLE_VALUE)
        return;

    if (QueryCounters(&Before, NULL))
    {
        Status = NtQueryDirectoryFile(Handle, NULL, NULL, NULL, &IoStatus, Buffer, sizeof(Buffer), FileNamesInformation, TRUE, NULL, TRUE);
        if (Status == STATUS_PENDING)
        {
            Status = NtWaitForSingleObject(Handle, FALSE, NULL);
            if (Status == STATUS_SUCCESS)
                Status = IoStatus.Status;
        }
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status) && QueryCounters(&After, NULL))
        {
            ok(After.CcMapDataNoWait != Before.CcMapDataNoWait,
               "Asynchronous FAT directory maps stayed at %lu\n", After.CcMapDataNoWait);
        }
    }

    CloseHandle(Handle);
}

#define IO_COUNTERS_PORT_CHUNK 262144
#define IO_COUNTERS_PIPE_QUOTA 512
#define IO_COUNTERS_WAIT 30000

/* Requests that may still use the buffer */
static ULONG IoCountersPending;

/* The other end of the pipe finishes a request that had to wait */
static
BOOLEAN
MoveClientBytes(
    _In_ HANDLE Client,
    _In_ HANDLE Event,
    _In_ BOOLEAN Write,
    _Inout_updates_(IO_COUNTERS_PORT_CHUNK) PUCHAR Buffer)
{
    static OVERLAPPED Request;
    ULONG Moved = 0;
    DWORD Done;
    BOOL Ret;

    while (Moved < IO_COUNTERS_PORT_CHUNK)
    {
        RtlZeroMemory(&Request, sizeof(Request));
        Request.hEvent = Event;
        if (Write)
            Ret = WriteFile(Client, Buffer + Moved, IO_COUNTERS_PORT_CHUNK - Moved, NULL, &Request);
        else
            Ret = ReadFile(Client, Buffer + Moved, IO_COUNTERS_PORT_CHUNK - Moved, NULL, &Request);
        ok(Ret || GetLastError() == ERROR_IO_PENDING, "The other end failed after %lu bytes with %lu\n", Moved, GetLastError());
        if (!Ret && GetLastError() != ERROR_IO_PENDING)
            return FALSE;
        IoCountersPending++;

        if (WaitForSingleObject(Event, IO_COUNTERS_WAIT) != WAIT_OBJECT_0)
        {
            ok(FALSE, "The other end did not finish after %lu bytes\n", Moved);
            CancelIoEx(Client, &Request);
            if (WaitForSingleObject(Event, IO_COUNTERS_WAIT) == WAIT_OBJECT_0)
                IoCountersPending--;
            return FALSE;
        }
        IoCountersPending--;

        Done = 0;
        Ret = GetOverlappedResult(Client, &Request, &Done, FALSE);
        ok(Ret && Done != 0, "The other end moved %lu bytes after %lu, error %lu\n", Done, Moved, GetLastError());
        if (!Ret || Done == 0)
            return FALSE;
        Moved += Done;
    }
    return TRUE;
}

/* A read finds no data and a write does not fit the pipe, so each request waits and ends at the port */
static
BOOLEAN
MovePendedBytes(
    _In_ HANDLE Server,
    _In_ HANDLE Client,
    _In_ HANDLE Event,
    _In_ HANDLE Port,
    _In_ BOOLEAN Write,
    _Inout_updates_(2 * IO_COUNTERS_PORT_CHUNK) PUCHAR Buffer)
{
    static OVERLAPPED Request;
    const char *Name = Write ? "write" : "read";
    OVERLAPPED *Finished;
    ULONG_PTR Key;
    ULONG Index;
    DWORD Done;
    BOOL Ret, Moved;

    for (Index = 0; Index < IO_COUNTERS_CALLS; Index++)
    {
        RtlZeroMemory(&Request, sizeof(Request));
        if (Write)
            Ret = WriteFile(Server, Buffer, IO_COUNTERS_PORT_CHUNK, NULL, &Request);
        else
            Ret = ReadFile(Server, Buffer, IO_COUNTERS_PORT_CHUNK, NULL, &Request);
        ok(Ret || GetLastError() == ERROR_IO_PENDING, "%s %lu failed with %lu\n", Name, Index, GetLastError());
        if (!Ret && GetLastError() != ERROR_IO_PENDING)
            return FALSE;
        IoCountersPending++;

        if (Ret)
            skip("%s %lu did not wait\n", Name, Index);
        Moved = Ret || MoveClientBytes(Client, Event, !Write, Buffer + IO_COUNTERS_PORT_CHUNK);
        if (!Moved)
            CancelIoEx(Server, &Request);

        Done = 0;
        Finished = NULL;
        Ret = GetQueuedCompletionStatus(Port, &Done, &Key, &Finished, IO_COUNTERS_WAIT);
        ok(Ret, "%s %lu finished with %lu\n", Name, Index, GetLastError());
        ok(Finished == &Request, "%s %lu: got %p\n", Name, Index, Finished);
        if (Finished != &Request)
            return FALSE;
        IoCountersPending--;
        ok(Done == IO_COUNTERS_PORT_CHUNK, "%s %lu moved %lu bytes\n", Name, Index, Done);
        if (!Moved || !Ret || Done != IO_COUNTERS_PORT_CHUNK)
            return FALSE;
    }
    return TRUE;
}

static
void
Test_CompletionPort(void)
{
    const ULONGLONG Total = IO_COUNTERS_CALLS * IO_COUNTERS_PORT_CHUNK;
    SYSTEM_PERFORMANCE_INFORMATION SystemBefore, SystemAfter;
    HANDLE Server, Client = INVALID_HANDLE_VALUE, Event = NULL, Port = NULL;
    IO_COUNTERS Before, After;
    PUCHAR Buffer = NULL;
    WCHAR Name[64];

    StringCchPrintfW(Name, RTL_NUMBER_OF(Name), L"\\\\.\\pipe\\libernt-iocounters-%lu", GetCurrentProcessId());
    Server = CreateNamedPipeW(Name, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
                              PIPE_TYPE_BYTE | PIPE_WAIT, 1, IO_COUNTERS_PIPE_QUOTA, IO_COUNTERS_PIPE_QUOTA, 0, NULL);
    ok(Server != INVALID_HANDLE_VALUE, "CreateNamedPipeW failed with %lu\n", GetLastError());
    if (Server == INVALID_HANDLE_VALUE)
        return;

    Client = CreateFileW(Name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    ok(Client != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    if (Client == INVALID_HANDLE_VALUE)
        goto Cleanup;
    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Event != NULL, "CreateEventW failed with %lu\n", GetLastError());
    if (Event == NULL)
        goto Cleanup;
    Port = CreateIoCompletionPort(Server, NULL, 1, 0);
    ok(Port != NULL, "CreateIoCompletionPort failed with %lu\n", GetLastError());
    if (Port == NULL)
        goto Cleanup;
    Buffer = VirtualAlloc(NULL, 2 * IO_COUNTERS_PORT_CHUNK, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ok(Buffer != NULL, "VirtualAlloc failed with %lu\n", GetLastError());
    if (Buffer == NULL)
        goto Cleanup;

    if (!QueryCounters(&SystemBefore, &Before) ||
        !MovePendedBytes(Server, Client, Event, Port, FALSE, Buffer) ||
        !QueryCounters(&SystemAfter, &After))
    {
        goto Cleanup;
    }
    ok(After.ReadTransferCount - Before.ReadTransferCount >= Total,
       "Process read bytes went from %I64u to %I64u\n", Before.ReadTransferCount, After.ReadTransferCount);
    ok((ULONGLONG)(SystemAfter.IoReadTransferCount.QuadPart - SystemBefore.IoReadTransferCount.QuadPart) >= Total,
       "System read bytes went from %I64d to %I64d\n", SystemBefore.IoReadTransferCount.QuadPart, SystemAfter.IoReadTransferCount.QuadPart);

    if (!QueryCounters(&SystemBefore, &Before) ||
        !MovePendedBytes(Server, Client, Event, Port, TRUE, Buffer) ||
        !QueryCounters(&SystemAfter, &After))
    {
        goto Cleanup;
    }
    ok(After.WriteTransferCount - Before.WriteTransferCount >= Total,
       "Process written bytes went from %I64u to %I64u\n", Before.WriteTransferCount, After.WriteTransferCount);
    ok((ULONGLONG)(SystemAfter.IoWriteTransferCount.QuadPart - SystemBefore.IoWriteTransferCount.QuadPart) >= Total,
       "System written bytes went from %I64d to %I64d\n", SystemBefore.IoWriteTransferCount.QuadPart, SystemAfter.IoWriteTransferCount.QuadPart);

Cleanup:
    if (Client != INVALID_HANDLE_VALUE)
        CloseHandle(Client);
    CloseHandle(Server);
    if (Port != NULL)
        CloseHandle(Port);
    if (Event != NULL)
        CloseHandle(Event);
    if (Buffer != NULL && IoCountersPending == 0)
        VirtualFree(Buffer, 0, MEM_RELEASE);
}

START_TEST(IoCounters)
{
    SYSTEM_PERFORMANCE_INFORMATION BeforeCreate, SystemBefore, SystemAfter;
    IO_COUNTERS ProcessBefore, ProcessAfter;
    UCHAR Buffer[IO_COUNTERS_CHUNK];
    WCHAR Directory[MAX_PATH], Path[MAX_PATH], FileSystem[MAX_PATH];
    ULONG Index;
    DWORD Done;
    HANDLE File;

    ok(GetTempPathW(RTL_NUMBER_OF(Directory), Directory) != 0, "GetTempPathW failed with %lu\n", GetLastError());
    if (!QueryCounters(&BeforeCreate, NULL))
        return;
    ok(GetTempFileNameW(Directory, L"ioc", 0, Path) != 0, "GetTempFileNameW failed with %lu\n", GetLastError());

    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    RtlFillMemory(Buffer, sizeof(Buffer), 0x5A);

    if (!QueryCounters(&SystemBefore, &ProcessBefore))
    {
        CloseHandle(File);
        return;
    }

    for (Index = 0; Index < IO_COUNTERS_CALLS; Index++)
    {
        ok(WriteFile(File, Buffer, sizeof(Buffer), &Done, NULL) && Done == sizeof(Buffer),
           "WriteFile %lu failed with %lu\n", Index, GetLastError());
    }

    SetFilePointer(File, 0, NULL, FILE_BEGIN);
    for (Index = 0; Index < IO_COUNTERS_CALLS; Index++)
    {
        ok(ReadFile(File, Buffer, sizeof(Buffer), &Done, NULL) && Done == sizeof(Buffer),
           "ReadFile %lu failed with %lu\n", Index, GetLastError());
    }

    if (QueryCounters(&SystemAfter, &ProcessAfter))
    {
        ok(SystemAfter.CcCopyReadWait - SystemBefore.CcCopyReadWait >= IO_COUNTERS_CALLS,
           "Synchronous cache copy reads went from %lu to %lu\n", SystemBefore.CcCopyReadWait, SystemAfter.CcCopyReadWait);
        FileSystem[0] = UNICODE_NULL;
        ok(GetVolumeInformationByHandleW(File, NULL, 0, NULL, NULL, NULL, FileSystem, RTL_NUMBER_OF(FileSystem)),
           "GetVolumeInformationByHandleW failed with %lu\n", GetLastError());
        if (!wcscmp(FileSystem, L"FAT32") || !wcscmp(FileSystem, L"FAT"))
        {
            ok(SystemAfter.CcMapDataWait != BeforeCreate.CcMapDataWait,
               "FAT cache maps stayed at %lu\n", SystemAfter.CcMapDataWait);
            ok(SystemAfter.CcPinReadWait != BeforeCreate.CcPinReadWait,
               "FAT cache pins stayed at %lu\n", SystemAfter.CcPinReadWait);
            ok(SystemAfter.CcFastReadWait - SystemBefore.CcFastReadWait >= IO_COUNTERS_CALLS,
               "Synchronous fast reads went from %lu to %lu\n", SystemBefore.CcFastReadWait, SystemAfter.CcFastReadWait);
            TestDirectoryMap(Directory);
        }
        ok(SystemAfter.IoReadOperationCount - SystemBefore.IoReadOperationCount >= IO_COUNTERS_CALLS,
           "System reads went from %lu to %lu\n", SystemBefore.IoReadOperationCount, SystemAfter.IoReadOperationCount);
        ok(SystemAfter.IoWriteOperationCount - SystemBefore.IoWriteOperationCount >= IO_COUNTERS_CALLS,
           "System writes went from %lu to %lu\n", SystemBefore.IoWriteOperationCount, SystemAfter.IoWriteOperationCount);
        ok(SystemAfter.IoReadTransferCount.QuadPart - SystemBefore.IoReadTransferCount.QuadPart >= IO_COUNTERS_CALLS * IO_COUNTERS_CHUNK,
           "System read bytes went from %I64d to %I64d\n", SystemBefore.IoReadTransferCount.QuadPart, SystemAfter.IoReadTransferCount.QuadPart);
        ok(SystemAfter.IoWriteTransferCount.QuadPart - SystemBefore.IoWriteTransferCount.QuadPart >= IO_COUNTERS_CALLS * IO_COUNTERS_CHUNK,
           "System written bytes went from %I64d to %I64d\n", SystemBefore.IoWriteTransferCount.QuadPart, SystemAfter.IoWriteTransferCount.QuadPart);

        ok(ProcessAfter.ReadOperationCount - ProcessBefore.ReadOperationCount >= IO_COUNTERS_CALLS,
           "Process reads went from %I64u to %I64u\n", ProcessBefore.ReadOperationCount, ProcessAfter.ReadOperationCount);
        ok(ProcessAfter.WriteOperationCount - ProcessBefore.WriteOperationCount >= IO_COUNTERS_CALLS,
           "Process writes went from %I64u to %I64u\n", ProcessBefore.WriteOperationCount, ProcessAfter.WriteOperationCount);
        ok(ProcessAfter.ReadTransferCount - ProcessBefore.ReadTransferCount >= IO_COUNTERS_CALLS * IO_COUNTERS_CHUNK,
           "Process read bytes went from %I64u to %I64u\n", ProcessBefore.ReadTransferCount, ProcessAfter.ReadTransferCount);
        ok(ProcessAfter.WriteTransferCount - ProcessBefore.WriteTransferCount >= IO_COUNTERS_CALLS * IO_COUNTERS_CHUNK,
           "Process written bytes went from %I64u to %I64u\n", ProcessBefore.WriteTransferCount, ProcessAfter.WriteTransferCount);
    }

    CloseHandle(File);

    Test_CompletionPort();
}
