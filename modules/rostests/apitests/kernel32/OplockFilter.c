/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which opens break the filter or batch oplock another handle holds
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include <winioctl.h>
#include <ndk/iofuncs.h>
#include <ndk/obfuncs.h>

#ifndef FSCTL_REQUEST_FILTER_OPLOCK
#define FSCTL_REQUEST_FILTER_OPLOCK CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 23, METHOD_BUFFERED, FILE_ANY_ACCESS)
#endif
#ifndef FSCTL_REQUEST_BATCH_OPLOCK
#define FSCTL_REQUEST_BATCH_OPLOCK CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 2, METHOD_BUFFERED, FILE_ANY_ACCESS)
#endif
#ifndef FSCTL_OPLOCK_BREAK_ACKNOWLEDGE
#define FSCTL_OPLOCK_BREAK_ACKNOWLEDGE CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 3, METHOD_BUFFERED, FILE_ANY_ACCESS)
#endif
#ifndef FILE_OPLOCK_BROKEN_TO_NONE
#define FILE_OPLOCK_BROKEN_TO_NONE 0x00000008
#endif

#define SHARE_ALL (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE)
#define SHARE_NO_READ (FILE_SHARE_WRITE | FILE_SHARE_DELETE)

static const struct
{
    ULONG Request;
    ACCESS_MASK HolderAccess;
    ACCESS_MASK Access;
    ULONG Share;
    ULONG Disposition;
    NTSTATUS Status;
    BOOL Broken;
} Cases[] =
{
    { FSCTL_REQUEST_FILTER_OPLOCK, FILE_READ_ATTRIBUTES | SYNCHRONIZE, GENERIC_READ | SYNCHRONIZE, SHARE_ALL, FILE_OPEN,
      STATUS_SUCCESS, FALSE },
    { FSCTL_REQUEST_FILTER_OPLOCK, FILE_READ_ATTRIBUTES | SYNCHRONIZE, GENERIC_READ | SYNCHRONIZE, SHARE_NO_READ, FILE_OPEN,
      STATUS_OPLOCK_BREAK_IN_PROGRESS, TRUE },
    { FSCTL_REQUEST_FILTER_OPLOCK, FILE_READ_ATTRIBUTES | SYNCHRONIZE, GENERIC_WRITE | SYNCHRONIZE, SHARE_ALL, FILE_OPEN,
      STATUS_OPLOCK_BREAK_IN_PROGRESS, TRUE },
    { FSCTL_REQUEST_FILTER_OPLOCK, FILE_READ_ATTRIBUTES | SYNCHRONIZE, GENERIC_WRITE | SYNCHRONIZE, SHARE_NO_READ, FILE_OPEN,
      STATUS_OPLOCK_BREAK_IN_PROGRESS, TRUE },
    { FSCTL_REQUEST_FILTER_OPLOCK, GENERIC_READ | SYNCHRONIZE, GENERIC_READ | SYNCHRONIZE, SHARE_ALL, FILE_OPEN,
      STATUS_SUCCESS, FALSE },
    { FSCTL_REQUEST_FILTER_OPLOCK, GENERIC_READ | SYNCHRONIZE, GENERIC_READ | SYNCHRONIZE, SHARE_NO_READ, FILE_OPEN,
      STATUS_SHARING_VIOLATION, TRUE },
    { FSCTL_REQUEST_FILTER_OPLOCK, GENERIC_READ | SYNCHRONIZE, GENERIC_WRITE | SYNCHRONIZE, SHARE_ALL, FILE_OPEN,
      STATUS_OPLOCK_BREAK_IN_PROGRESS, TRUE },
    { FSCTL_REQUEST_FILTER_OPLOCK, GENERIC_READ | SYNCHRONIZE, GENERIC_WRITE | SYNCHRONIZE, SHARE_NO_READ, FILE_OPEN,
      STATUS_SHARING_VIOLATION, TRUE },
    { FSCTL_REQUEST_FILTER_OPLOCK, GENERIC_READ | SYNCHRONIZE, FILE_READ_ATTRIBUTES | SYNCHRONIZE, 0, FILE_OPEN,
      STATUS_SUCCESS, FALSE },
    { FSCTL_REQUEST_BATCH_OPLOCK, FILE_READ_ATTRIBUTES | SYNCHRONIZE, GENERIC_WRITE | SYNCHRONIZE, SHARE_ALL, FILE_OVERWRITE_IF,
      STATUS_OPLOCK_BREAK_IN_PROGRESS, TRUE },
};

static
NTSTATUS
OpenTestFile(
    _In_ PCWSTR Path,
    _In_ ACCESS_MASK Access,
    _In_ ULONG Share,
    _In_ ULONG Disposition,
    _In_ ULONG Options,
    _Out_ PHANDLE Handle)
{
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING Name;
    NTSTATUS Status;

    *Handle = NULL;
    if (!RtlDosPathNameToNtPathName_U(Path, &Name, NULL, NULL))
        return STATUS_OBJECT_PATH_INVALID;
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtCreateFile(Handle, Access, &Attributes, &IoStatus, NULL, FILE_ATTRIBUTE_NORMAL, Share, Disposition,
                          FILE_NON_DIRECTORY_FILE | Options, NULL, 0);
    RtlFreeUnicodeString(&Name);
    return Status;
}

static
VOID
TestOpen(
    _In_ PCWSTR Path,
    _In_ ULONG Index)
{
    IO_STATUS_BLOCK Grant = { { 0 } }, Acknowledge = { { 0 } }, Cancel;
    HANDLE Holder, Opener, Event, AckEvent;
    NTSTATUS Status, AckStatus = STATUS_SUCCESS;
    BOOL Filter = Cases[Index].Request == FSCTL_REQUEST_FILTER_OPLOCK;
    BOOL Broken;

    winetest_push_context("%s, holder %#lx, open %#lx sharing %lu", Filter ? "filter" : "batch",
                          Cases[Index].HolderAccess, Cases[Index].Access, Cases[Index].Share);
    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    AckEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Event != NULL && AckEvent != NULL, "CreateEventW failed with %lu\n", GetLastError());
    if (Event == NULL || AckEvent == NULL)
        goto Done;
    Status = OpenTestFile(Path, Cases[Index].HolderAccess, SHARE_ALL, FILE_OPEN, 0, &Holder);
    ok(Status == STATUS_SUCCESS, "opening the holder returned %#lx\n", Status);
    if (!NT_SUCCESS(Status))
        goto Done;

    Status = NtFsControlFile(Holder, Event, NULL, NULL, &Grant, Cases[Index].Request, NULL, 0, NULL, 0);
    ok(Status == STATUS_PENDING, "the oplock request returned %#lx\n", Status);
    if (Status != STATUS_PENDING)
    {
        NtClose(Holder);
        goto Done;
    }

    Status = OpenTestFile(Path, Cases[Index].Access, Cases[Index].Share, Cases[Index].Disposition,
                          FILE_SYNCHRONOUS_IO_NONALERT | FILE_COMPLETE_IF_OPLOCKED, &Opener);
    Broken = WaitForSingleObject(Event, 0) == WAIT_OBJECT_0;
    trace("open %#lx, broken %d to %Iu\n", Status, Broken, Broken ? (size_t)Grant.Information : 0);
    ok(Status == Cases[Index].Status, "the open returned %#lx, expected %#lx\n", Status, Cases[Index].Status);
    ok(Broken == Cases[Index].Broken, "the oplock is broken: %d, expected %d\n", Broken, Cases[Index].Broken);
    if (Broken)
    {
        ok(Grant.Status == STATUS_SUCCESS && Grant.Information == FILE_OPLOCK_BROKEN_TO_NONE,
           "the holder got %#lx and level %Iu\n", Grant.Status, (size_t)Grant.Information);
        AckStatus = NtFsControlFile(Holder, AckEvent, NULL, NULL, &Acknowledge, FSCTL_OPLOCK_BREAK_ACKNOWLEDGE, NULL, 0,
                                    NULL, 0);
        trace("acknowledge %#lx\n", AckStatus);
        ok(AckStatus == STATUS_SUCCESS, "the acknowledgement returned %#lx\n", AckStatus);
    }
    if (Opener != NULL)
        NtClose(Opener);

    Status = OpenTestFile(Path, GENERIC_WRITE | SYNCHRONIZE, SHARE_ALL, FILE_OPEN,
                          FILE_SYNCHRONOUS_IO_NONALERT | FILE_COMPLETE_IF_OPLOCKED, &Opener);
    trace("write open afterwards %#lx\n", Status);
    ok(Status == (Broken ? STATUS_SUCCESS : STATUS_OPLOCK_BREAK_IN_PROGRESS),
       "a write open afterwards returned %#lx\n", Status);
    ok(WaitForSingleObject(Event, 0) == WAIT_OBJECT_0, "the holder was not told about a write open\n");
    if (Opener != NULL)
        NtClose(Opener);

    /* A request that is still queued writes to this stack frame when it completes */
    if (AckStatus == STATUS_PENDING || WaitForSingleObject(Event, 0) != WAIT_OBJECT_0)
        NtCancelIoFile(Holder, &Cancel);
    WaitForSingleObject(Event, INFINITE);
    if (AckStatus == STATUS_PENDING)
        WaitForSingleObject(AckEvent, INFINITE);
    NtClose(Holder);
Done:
    if (Event != NULL)
        CloseHandle(Event);
    if (AckEvent != NULL)
        CloseHandle(AckEvent);
    winetest_pop_context();
}

START_TEST(OplockFilter)
{
    WCHAR TempPath[MAX_PATH], Path[MAX_PATH];
    HANDLE File;
    DWORD Length;
    ULONG Index;

    Length = GetTempPathW(ARRAYSIZE(TempPath), TempPath);
    if (Length == 0 || Length >= ARRAYSIZE(TempPath))
    {
        skip("no temporary path\n");
        return;
    }
    if (FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"%lsfilter%lu.bin", TempPath, GetCurrentProcessId())))
    {
        skip("the temporary path %ls is too long\n", TempPath);
        return;
    }
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "create failed with %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    CloseHandle(File);

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
        TestOpen(Path, Index);
    ok(DeleteFileW(Path), "DeleteFileW failed with %lu\n", GetLastError());
}
