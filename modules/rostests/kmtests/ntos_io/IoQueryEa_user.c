/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the attribute list an extended attribute query hands to the driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include "IoQueryEa.h"

#define TEST_DEVICE_PATH L"\\\\.\\Global\\GLOBALROOT\\Device\\" IO_QUERYEA_DEVICE
#define ENTRY_LENGTH(NameLength) (FIELD_OFFSET(EA_LIST_ENTRY, EaName) + (NameLength) + 1)

typedef struct _EA_LIST_ENTRY
{
    ULONG NextEntryOffset;
    UCHAR EaNameLength;
    CHAR EaName[1];
} EA_LIST_ENTRY, *PEA_LIST_ENTRY;

#ifdef _WIN64
#define KERNEL_ADDRESS ((PVOID)0xFFFF800000000000ULL)
#else
#define KERNEL_ADDRESS ((PVOID)0x80000000UL)
#endif

static
VOID
GetState(
    _In_ HANDLE Device,
    _Out_ PQUERYEA_STATE State)
{
    DWORD Returned = 0;

    ZeroMemory(State, sizeof(*State));
    ok(DeviceIoControl(Device, IOCTL_QUERYEA_STATE, NULL, 0, State, sizeof(*State), &Returned, NULL),
       "Reading the state failed with %lu\n", GetLastError());
    ok_eq_ulong(Returned, (ULONG)sizeof(*State));
}

static
NTSTATUS
Query(
    _In_opt_ HANDLE Device,
    _Out_ PIO_STATUS_BLOCK IoStatus,
    _In_opt_ PVOID List,
    _In_ ULONG Length)
{
    ULONG Buffer[8];

    IoStatus->Status = 0x55555555;
    IoStatus->Information = 0x55555555;
    return NtQueryEaFile(Device, IoStatus, Buffer, sizeof(Buffer), FALSE, List, Length, NULL, TRUE);
}

static
VOID
ExpectRefused(
    _In_ HANDLE Device,
    _In_ PVOID List,
    _In_ ULONG Length,
    _In_ NTSTATUS Expected,
    _In_ ULONG_PTR Offset)
{
    IO_STATUS_BLOCK IoStatus;
    QUERYEA_STATE State;

    ok_eq_hex(Query(Device, &IoStatus, List, Length), Expected);
    if (Expected == STATUS_EA_LIST_INCONSISTENT)
    {
        ok_eq_hex(IoStatus.Status, Expected);
        ok_eq_ulongptr(IoStatus.Information, Offset);
        ok_eq_hex(Query(NULL, &IoStatus, List, Length), Expected);
    }
    else
    {
        ok_eq_hex(IoStatus.Status, 0x55555555);
    }
    GetState(Device, &State);
    ok_eq_ulong(State.Calls, 0UL);
}

static
VOID
TestEaList(
    _In_ HANDLE Device)
{
    ULONG Storage[10];
    PEA_LIST_ENTRY First = (PEA_LIST_ENTRY)Storage;
    PEA_LIST_ENTRY Second = (PEA_LIST_ENTRY)&Storage[3];
    IO_STATUS_BLOCK IoStatus;
    QUERYEA_STATE State;
    ULONG Length = 3 * sizeof(ULONG) + ENTRY_LENGTH(3);

    ZeroMemory(Storage, sizeof(Storage));
    First->NextEntryOffset = 3 * sizeof(ULONG);
    First->EaNameLength = 5;
    CopyMemory(First->EaName, "FIRST", 6);
    Second->EaNameLength = 3;
    CopyMemory(Second->EaName, "TWO", 4);

    ok_eq_hex(Query(Device, &IoStatus, Storage, Length), STATUS_NO_EAS_ON_FILE);
    GetState(Device, &State);
    ok_eq_ulong(State.Calls, 1UL);
    ok_eq_ulong(State.HasList, 1UL);
    ok_eq_ulong(State.ListInSystemSpace, 1UL);
    ok_eq_ulong(State.ListLength, Length);
    ok_eq_hex(State.ReadStatus, STATUS_SUCCESS);
    ok(!memcmp(State.List, Storage, Length), "The driver read another list\n");
    ok_eq_hex(State.BufferFlags, 0UL);
    ok_eq_ulong(State.HasSystemBuffer, 0UL);

    ExpectRefused(Device, Storage, 4, STATUS_EA_LIST_INCONSISTENT, 0);
    ExpectRefused(Device, Storage, ENTRY_LENGTH(5) - 1, STATUS_EA_LIST_INCONSISTENT, 0);
    ExpectRefused(Device, Storage, Length - 1, STATUS_EA_LIST_INCONSISTENT, 3 * sizeof(ULONG));
    First->NextEntryOffset = 4 * sizeof(ULONG);
    ExpectRefused(Device, Storage, sizeof(Storage), STATUS_EA_LIST_INCONSISTENT, 0);

    ExpectRefused(Device, (PUCHAR)Storage + 1, ENTRY_LENGTH(5), STATUS_DATATYPE_MISALIGNMENT, 0);
    ExpectRefused(Device, (PVOID)(ULONG_PTR)0x10, ENTRY_LENGTH(5), STATUS_ACCESS_VIOLATION, 0);
    ExpectRefused(Device, KERNEL_ADDRESS, 0x100, STATUS_ACCESS_VIOLATION, 0);

    ok_eq_hex(Query(Device, &IoStatus, Storage, 0), STATUS_NO_EAS_ON_FILE);
    GetState(Device, &State);
    ok_eq_ulong(State.Calls, 1UL);
    ok_eq_ulong(State.HasList, 0UL);
    ok_eq_ulong(State.ListLength, 0UL);

    ok_eq_hex(Query(Device, &IoStatus, NULL, 8), STATUS_NO_EAS_ON_FILE);
    GetState(Device, &State);
    ok_eq_ulong(State.Calls, 1UL);
    ok_eq_ulong(State.HasList, 0UL);
    ok_eq_ulong(State.ListLength, 0UL);
}

static
VOID
TestKernelList(
    _In_ HANDLE Device)
{
    UCHAR Expected[4 * sizeof(ULONG)];
    QUERYEA_STATE State;
    DWORD Returned;

    FillMemory(Expected, sizeof(Expected), 0x5A);
    ok(DeviceIoControl(Device, IOCTL_QUERYEA_KERNEL, NULL, 0, NULL, 0, &Returned, NULL),
       "The kernel query failed with %lu\n", GetLastError());
    GetState(Device, &State);
    ok_eq_ulong(State.Calls, 1UL);
    ok_eq_ulong(State.ListInSystemSpace, 1UL);
    ok_eq_ulong(State.ListIsCallersBuffer, 0UL);
    ok_eq_ulong(State.ListLength, (ULONG)sizeof(Expected));
    ok_eq_hex(State.ReadStatus, STATUS_SUCCESS);
    ok(!memcmp(State.List, Expected, sizeof(Expected)), "The driver read another list\n");
}

START_TEST(IoQueryEa)
{
    QUERYEA_STATE State;
    HANDLE Device;
    DWORD Error;

    Error = KmtLoadAndOpenDriver(L"IoQueryEa", FALSE);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Error)
        return;

    Device = CreateFileW(TEST_DEVICE_PATH, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                         OPEN_EXISTING, 0, NULL);
    ok(Device != INVALID_HANDLE_VALUE, "Opening the device failed with %lu\n", GetLastError());
    if (Device != INVALID_HANDLE_VALUE)
    {
        GetState(Device, &State);
        TestEaList(Device);
        TestKernelList(Device);
        CloseHandle(Device);
    }

    KmtCloseDriver();
    KmtUnloadDriver();
}
