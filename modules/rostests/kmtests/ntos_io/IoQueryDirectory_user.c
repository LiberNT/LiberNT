/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the search pattern a directory query hands to the driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include "IoQueryDirectory.h"

#define TEST_DEVICE_PATH L"\\\\.\\Global\\GLOBALROOT\\Device\\" IO_QUERYDIR_DEVICE

static
VOID
GetState(
    _In_ HANDLE Device,
    _Out_ PQUERYDIR_STATE State)
{
    DWORD Returned = 0;

    ZeroMemory(State, sizeof(*State));
    ok(DeviceIoControl(Device, IOCTL_QUERYDIR_STATE, NULL, 0, State, sizeof(*State), &Returned, NULL),
       "Reading the state failed with %lu\n", GetLastError());
    ok_eq_ulong(Returned, (ULONG)sizeof(*State));
}

static
NTSTATUS
Query(
    _In_opt_ HANDLE Device,
    _In_opt_ PUNICODE_STRING Pattern)
{
    IO_STATUS_BLOCK IoStatus;
    UCHAR Buffer[64];

    return NtQueryDirectoryFile(Device, NULL, NULL, NULL, &IoStatus, Buffer, sizeof(Buffer),
                                FileNamesInformation, FALSE, Pattern, TRUE);
}

static
VOID
CheckCopiedPattern(
    _In_ PQUERYDIR_STATE State,
    _In_ ULONG Length,
    _In_reads_bytes_(Length) PCWSTR Text)
{
    ok_eq_ulong(State->Calls, 1UL);
    ok_eq_ulong(State->HasName, 1UL);
    ok_eq_ulong(State->NameInSystemSpace, 1UL);
    ok_eq_ulong(State->TextInSystemSpace, 1UL);
    ok_eq_ulong(State->NameOnStack, 0UL);
    ok_eq_ulong(State->TextIsCallersBuffer, 0UL);
    ok_eq_ulong(State->Length, Length);
    ok_eq_ulong(State->MaximumLength, Length);
    ok_eq_hex(State->ReadStatus, STATUS_SUCCESS);
    ok(!memcmp(State->Text, Text, Length), "The driver read another pattern\n");
}

static
VOID
TestPattern(
    _In_ HANDLE Device)
{
    WCHAR Text[QUERYDIR_LIMIT / sizeof(WCHAR) + 1];
    QUERYDIR_STATE State;
    UNICODE_STRING Pattern;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Text); i++)
        Text[i] = (WCHAR)(L'a' + i % 26);
    Pattern.Buffer = Text;
    Pattern.MaximumLength = sizeof(Text);

    Pattern.Length = 8 * sizeof(WCHAR);
    ok_eq_hex(Query(Device, &Pattern), STATUS_NO_MORE_FILES);
    GetState(Device, &State);
    CheckCopiedPattern(&State, Pattern.Length, Text);

    Pattern.Length = QUERYDIR_LIMIT - sizeof(WCHAR);
    ok_eq_hex(Query(Device, &Pattern), STATUS_NO_MORE_FILES);
    GetState(Device, &State);
    CheckCopiedPattern(&State, Pattern.Length, Text);

    Pattern.Length = QUERYDIR_LIMIT;
    ok_eq_hex(Query(Device, &Pattern), STATUS_INVALID_PARAMETER);
    GetState(Device, &State);
    ok_eq_ulong(State.Calls, 0UL);

    Pattern.Length = 7;
    ok_eq_hex(Query(Device, &Pattern), STATUS_INVALID_PARAMETER);
    ok_eq_hex(Query(NULL, &Pattern), STATUS_INVALID_PARAMETER);
    GetState(Device, &State);
    ok_eq_ulong(State.Calls, 0UL);

    Pattern.Length = 8 * sizeof(WCHAR);
    ok_eq_hex(Query(NULL, &Pattern), STATUS_INVALID_HANDLE);

    Pattern.Buffer = (PWSTR)(ULONG_PTR)0x10;
    ok_eq_hex(Query(Device, &Pattern), STATUS_ACCESS_VIOLATION);
    GetState(Device, &State);
    ok_eq_ulong(State.Calls, 0UL);

    Pattern.Length = 0;
    ok_eq_hex(Query(Device, &Pattern), STATUS_NO_MORE_FILES);
    GetState(Device, &State);
    ok_eq_ulong(State.Calls, 1UL);
    ok_eq_ulong(State.HasName, 0UL);

    ok_eq_hex(Query(Device, NULL), STATUS_NO_MORE_FILES);
    GetState(Device, &State);
    ok_eq_ulong(State.Calls, 1UL);
    ok_eq_ulong(State.HasName, 0UL);
}

static
VOID
TestKernelPattern(
    _In_ HANDLE Device)
{
    WCHAR Text[QUERYDIR_LIMIT / sizeof(WCHAR)];
    QUERYDIR_STATE State;
    DWORD Returned;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Text); i++)
        Text[i] = L'k';

    ok(DeviceIoControl(Device, IOCTL_QUERYDIR_KERNEL, NULL, 0, NULL, 0, &Returned, NULL),
       "The kernel query failed with %lu\n", GetLastError());
    GetState(Device, &State);
    CheckCopiedPattern(&State, sizeof(Text), Text);
}

static
VOID
TestHeldPattern(
    _In_ HANDLE Device)
{
    WCHAR Text[] = L"held*.txt";
    WCHAR Expected[] = L"held*.txt";
    QUERYDIR_STATE State;
    UNICODE_STRING Pattern;
    IO_STATUS_BLOCK IoStatus;
    UCHAR Buffer[64];
    HANDLE AsyncDevice, Event;
    DWORD Returned;
    NTSTATUS Status;

    AsyncDevice = CreateFileW(TEST_DEVICE_PATH, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                              OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    ok(AsyncDevice != INVALID_HANDLE_VALUE, "Opening the device failed with %lu\n", GetLastError());
    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Event != NULL, "CreateEvent failed with %lu\n", GetLastError());

    if (AsyncDevice != INVALID_HANDLE_VALUE && Event != NULL)
    {
        ok(DeviceIoControl(Device, IOCTL_QUERYDIR_HOLD, NULL, 0, NULL, 0, &Returned, NULL),
           "Holding failed with %lu\n", GetLastError());

        RtlInitUnicodeString(&Pattern, Text);
        Status = NtQueryDirectoryFile(AsyncDevice, Event, NULL, NULL, &IoStatus, Buffer, sizeof(Buffer),
                                      FileNamesInformation, FALSE, &Pattern, TRUE);
        ok_eq_hex(Status, STATUS_PENDING);
        ok_eq_ulong(WaitForSingleObject(Event, 0), (ULONG)WAIT_TIMEOUT);

        FillMemory(Text, sizeof(Text), 0x55);
        ZeroMemory(&Pattern, sizeof(Pattern));

        ok(DeviceIoControl(Device, IOCTL_QUERYDIR_RELEASE, NULL, 0, NULL, 0, &Returned, NULL),
           "Releasing failed with %lu\n", GetLastError());
        ok_eq_ulong(WaitForSingleObject(Event, 0), (ULONG)WAIT_OBJECT_0);
        ok_eq_hex(IoStatus.Status, STATUS_NO_MORE_FILES);

        GetState(Device, &State);
        CheckCopiedPattern(&State, sizeof(Expected) - sizeof(WCHAR), Expected);
    }

    if (Event != NULL)
        CloseHandle(Event);
    if (AsyncDevice != INVALID_HANDLE_VALUE)
        CloseHandle(AsyncDevice);
}

static
VOID
TestBufferMode(
    _In_ HANDLE Device,
    _In_ ULONG Mode)
{
    ULONG Expected = (Mode == QUERYDIR_MODE_BUFFERED) ? 0x70 : 0;
    QUERYDIR_STATE State;
    IO_STATUS_BLOCK IoStatus;
    ULONG Buffer[16];
    DWORD Returned;

    trace("Buffer mode %lu\n", Mode);
    ok(DeviceIoControl(Device, IOCTL_QUERYDIR_MODE, &Mode, sizeof(Mode), NULL, 0, &Returned, NULL),
       "Setting the mode failed with %lu\n", GetLastError());

    ok_eq_hex(Query(Device, NULL), STATUS_NO_MORE_FILES);
    GetState(Device, &State);
    ok_eq_ulong(State.Calls, 1UL);
    ok_eq_hex(State.BufferFlags, Expected);
    ok_eq_ulong(State.HasSystemBuffer, (ULONG)(Mode == QUERYDIR_MODE_BUFFERED));
    ok_eq_ulong(State.HasMdl, (ULONG)(Mode == QUERYDIR_MODE_DIRECT));

    ok_eq_hex(NtNotifyChangeDirectoryFile(Device, NULL, NULL, NULL, &IoStatus, Buffer, sizeof(Buffer),
                                          FILE_NOTIFY_CHANGE_FILE_NAME, FALSE), STATUS_NO_MORE_FILES);
    GetState(Device, &State);
    ok_eq_ulong(State.Calls, 1UL);
    ok_eq_hex(State.BufferFlags, State.HasSystemBuffer ? 0x70UL : 0UL);
    if (Mode == QUERYDIR_MODE_DIRECT)
        ok_eq_ulong(State.HasMdl, 1UL);
}

START_TEST(IoQueryDirectory)
{
    QUERYDIR_STATE State;
    HANDLE Device;
    DWORD Error;

    Error = KmtLoadAndOpenDriver(L"IoQueryDirectory", FALSE);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Error)
        return;

    Device = CreateFileW(TEST_DEVICE_PATH, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                         OPEN_EXISTING, 0, NULL);
    ok(Device != INVALID_HANDLE_VALUE, "Opening the device failed with %lu\n", GetLastError());
    if (Device != INVALID_HANDLE_VALUE)
    {
        GetState(Device, &State);
        TestPattern(Device);
        TestKernelPattern(Device);
        TestHeldPattern(Device);
        TestBufferMode(Device, QUERYDIR_MODE_BUFFERED);
        TestBufferMode(Device, QUERYDIR_MODE_DIRECT);
        TestBufferMode(Device, QUERYDIR_MODE_NEITHER);
        CloseHandle(Device);
    }

    KmtCloseDriver();
    KmtUnloadDriver();
}
