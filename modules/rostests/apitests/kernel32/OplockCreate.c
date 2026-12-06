/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test an open that breaks the batch oplock another handle holds
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <winioctl.h>
#include <ndk/iofuncs.h>
#include <ndk/obfuncs.h>

#ifndef FSCTL_REQUEST_BATCH_OPLOCK
/* TODO: winioctl.h lacks FSCTL_REQUEST_BATCH_OPLOCK */
#define FSCTL_REQUEST_BATCH_OPLOCK CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 2, METHOD_BUFFERED, FILE_ANY_ACCESS)
#endif

static
NTSTATUS
OpenTestFile(
    _In_ PCWSTR Path,
    _In_ ULONG Options,
    _Out_ PHANDLE Handle,
    _Out_ PIO_STATUS_BLOCK IoStatus)
{
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attributes;
    NTSTATUS Status;

    *Handle = NULL;
    IoStatus->Status = STATUS_PENDING;
    IoStatus->Information = 0;
    if (!RtlDosPathNameToNtPathName_U(Path, &Name, NULL, NULL))
        return STATUS_OBJECT_PATH_INVALID;

    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtCreateFile(Handle,
                          GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE,
                          &Attributes,
                          IoStatus,
                          NULL,
                          0,
                          FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                          FILE_OPEN,
                          FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT | Options,
                          NULL,
                          0);
    RtlFreeUnicodeString(&Name);
    return Status;
}

typedef struct _OPENER
{
    PCWSTR Path;
    HANDLE Handle;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;
} OPENER, *POPENER;

static
DWORD
WINAPI
OpenerThread(
    _In_ PVOID Parameter)
{
    POPENER Opener = Parameter;

    Opener->Status = OpenTestFile(Opener->Path, 0, &Opener->Handle, &Opener->IoStatus);
    return 0;
}

START_TEST(OplockCreate)
{
    WCHAR TempPath[MAX_PATH];
    WCHAR Path[MAX_PATH];
    HANDLE Holder;
    HANDLE Opener;
    HANDLE Second;
    HANDLE Thread;
    OPENER Waiter;
    OVERLAPPED Overlapped;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;
    DWORD Length;
    DWORD Count;
    DWORD Error;
    BOOL Success;
    BYTE Byte = 0x5f;

    Length = GetTempPathW(ARRAYSIZE(TempPath), TempPath);
    if (Length == 0 || Length >= ARRAYSIZE(TempPath))
    {
        skip("no temporary path\n");
        return;
    }
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%lsoplock%lu.bin", TempPath, GetCurrentProcessId());

    Holder = CreateFileW(Path,
                         GENERIC_READ | GENERIC_WRITE,
                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         NULL,
                         CREATE_ALWAYS,
                         FILE_FLAG_OVERLAPPED,
                         NULL);
    ok(Holder != INVALID_HANDLE_VALUE, "create failed with %lu\n", GetLastError());
    if (Holder == INVALID_HANDLE_VALUE)
        return;

    ZeroMemory(&Overlapped, sizeof(Overlapped));
    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Overlapped.hEvent != NULL, "CreateEventW failed with %lu\n", GetLastError());
    if (Overlapped.hEvent == NULL)
    {
        CloseHandle(Holder);
        DeleteFileW(Path);
        return;
    }

    Success = DeviceIoControl(Holder, FSCTL_REQUEST_BATCH_OPLOCK, NULL, 0, NULL, 0, &Count, &Overlapped);
    Error = GetLastError();
    ok(!Success && Error == ERROR_IO_PENDING, "batch oplock request returned %d, error %lu\n", Success, Error);
    if (Success || Error != ERROR_IO_PENDING)
    {
        CloseHandle(Holder);
        CloseHandle(Overlapped.hEvent);
        DeleteFileW(Path);
        return;
    }
    ok(WaitForSingleObject(Overlapped.hEvent, 0) == WAIT_TIMEOUT, "the oplock was broken before any other open\n");

    Status = OpenTestFile(Path, FILE_COMPLETE_IF_OPLOCKED, &Opener, &IoStatus);
    ok(Status == STATUS_OPLOCK_BREAK_IN_PROGRESS, "the breaking open returned %#lx\n", Status);
    ok(IoStatus.Status == Status, "the breaking open reported %#lx in its I/O status\n", IoStatus.Status);
    ok(IoStatus.Information == FILE_OPENED, "the breaking open reported %Iu\n", (size_t)IoStatus.Information);

    ok(WaitForSingleObject(Overlapped.hEvent, 1000) == WAIT_OBJECT_0, "the holder was not told about the break\n");
    ok(GetOverlappedResult(Holder, &Overlapped, &Count, FALSE), "the oplock request failed with %lu\n", GetLastError());

    Status = OpenTestFile(Path, FILE_COMPLETE_IF_OPLOCKED, &Second, &IoStatus);
    ok(Status == STATUS_OPLOCK_BREAK_IN_PROGRESS, "an open during the break returned %#lx\n", Status);
    if (NT_SUCCESS(Status))
        NtClose(Second);

    ZeroMemory(&Waiter, sizeof(Waiter));
    Waiter.Path = Path;
    Thread = CreateThread(NULL, 0, OpenerThread, &Waiter, 0, NULL);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (Thread != NULL)
        ok(WaitForSingleObject(Thread, 200) == WAIT_TIMEOUT, "an open during the break did not wait, status %#lx\n", Waiter.Status);

    CloseHandle(Holder);

    if (Thread != NULL)
    {
        ok(WaitForSingleObject(Thread, 1000) == WAIT_OBJECT_0, "the waiting open did not complete after the close\n");
        ok(Waiter.Status == STATUS_SUCCESS, "the waiting open returned %#lx\n", Waiter.Status);
        if (NT_SUCCESS(Waiter.Status))
            NtClose(Waiter.Handle);
        CloseHandle(Thread);
    }

    if (NT_SUCCESS(Status) && Opener != NULL)
    {
        ok(WriteFile(Opener, &Byte, 1, &Count, NULL) && Count == 1,
           "write through the breaking handle failed with %lu\n", GetLastError());
        ok(GetFileSize(Opener, NULL) == 1, "the file has %lu bytes after the write\n", GetFileSize(Opener, NULL));
        NtClose(Opener);
    }

    CloseHandle(Overlapped.hEvent);
    ok(DeleteFileW(Path), "DeleteFileW failed with %lu\n", GetLastError());
}
