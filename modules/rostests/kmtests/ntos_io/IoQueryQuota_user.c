/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the identifier list and start identifier a quota query hands to the driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include "IoQueryQuota.h"

#define TEST_DEVICE_PATH L"\\\\.\\Global\\GLOBALROOT\\Device\\" IO_QUERYQUOTA_DEVICE

typedef struct _QUOTA_LIST_ENTRY
{
    ULONG NextEntryOffset;
    ULONG SidLength;
    SID Sid;
} QUOTA_LIST_ENTRY, *PQUOTA_LIST_ENTRY;

static const SID SystemSid = { SID_REVISION, 1, { SECURITY_NT_AUTHORITY }, { SECURITY_LOCAL_SYSTEM_RID } };

static
VOID
GetState(
    _In_ HANDLE Device,
    _Out_ PQUERYQUOTA_STATE State)
{
    DWORD Returned = 0;

    ZeroMemory(State, sizeof(*State));
    ok(DeviceIoControl(Device, IOCTL_QUERYQUOTA_STATE, NULL, 0, State, sizeof(*State), &Returned, NULL),
       "Reading the state failed with %lu\n", GetLastError());
    ok_eq_ulong(Returned, (ULONG)sizeof(*State));
}

static
NTSTATUS
Query(
    _In_ HANDLE Device,
    _In_opt_ PVOID List,
    _In_ ULONG Length,
    _In_opt_ PSID StartSid)
{
    IO_STATUS_BLOCK IoStatus;
    ULONG Buffer[16];

    return NtQueryQuotaInformationFile(Device, &IoStatus, Buffer, sizeof(Buffer), FALSE, List, Length, StartSid, TRUE);
}

static
VOID
ExpectRefused(
    _In_ HANDLE Device,
    _In_opt_ PVOID List,
    _In_ ULONG Length,
    _In_opt_ PSID StartSid,
    _In_ NTSTATUS Expected)
{
    QUERYQUOTA_STATE State;

    ok_eq_hex(Query(Device, List, Length, StartSid), Expected);
    GetState(Device, &State);
    ok_eq_ulong(State.Calls, 0UL);
}

static
VOID
TestSidList(
    _In_ HANDLE Device)
{
    ULONG Storage[16];
    PQUOTA_LIST_ENTRY First = (PQUOTA_LIST_ENTRY)Storage;
    PQUOTA_LIST_ENTRY Second = (PQUOTA_LIST_ENTRY)&Storage[5];
    QUERYQUOTA_STATE State;
    ULONG Length = 10 * sizeof(ULONG);

    ZeroMemory(Storage, sizeof(Storage));
    First->NextEntryOffset = 5 * sizeof(ULONG);
    First->SidLength = sizeof(SID);
    CopyMemory(&First->Sid, &SystemSid, sizeof(SID));
    Second->SidLength = sizeof(SID);
    CopyMemory(&Second->Sid, &SystemSid, sizeof(SID));

    ok_eq_hex(Query(Device, Storage, Length, NULL), STATUS_NO_MORE_ENTRIES);
    GetState(Device, &State);
    ok_eq_ulong(State.Calls, 1UL);
    ok_eq_ulong(State.HasList, 1UL);
    ok_eq_ulong(State.ListInSystemSpace, 1UL);
    ok_eq_ulong(State.ListLength, Length);
    ok_eq_hex(State.ListReadStatus, STATUS_SUCCESS);
    ok(!memcmp(State.List, Storage, Length), "The driver read another list\n");
    ok_eq_ulong(State.HasStartSid, 0UL);

    ExpectRefused(Device, Storage, Length - 1, NULL, STATUS_QUOTA_LIST_INCONSISTENT);
    ExpectRefused(Device, Storage, 4, NULL, STATUS_QUOTA_LIST_INCONSISTENT);

    First->NextEntryOffset = 16 * sizeof(ULONG);
    ExpectRefused(Device, Storage, Length, NULL, STATUS_QUOTA_LIST_INCONSISTENT);
    ExpectRefused(Device, Storage, sizeof(Storage), NULL, STATUS_QUOTA_LIST_INCONSISTENT);

    First->NextEntryOffset = 0x16;
    ExpectRefused(Device, Storage, Length, NULL, STATUS_QUOTA_LIST_INCONSISTENT);

    First->NextEntryOffset = 5 * sizeof(ULONG);
    Second->Sid.Revision = 9;
    ExpectRefused(Device, Storage, Length, NULL, STATUS_QUOTA_LIST_INCONSISTENT);
}

static
VOID
TestStartSid(
    _In_ HANDLE Device)
{
    QUERYQUOTA_STATE State;
    SID Sid = SystemSid;

    ok_eq_hex(Query(Device, NULL, 0, &Sid), STATUS_NO_MORE_ENTRIES);
    GetState(Device, &State);
    ok_eq_ulong(State.Calls, 1UL);
    ok_eq_ulong(State.HasList, 0UL);
    ok_eq_ulong(State.HasStartSid, 1UL);
    ok_eq_ulong(State.StartSidInSystemSpace, 1UL);
    ok_eq_hex(State.StartSidReadStatus, STATUS_SUCCESS);
    ok(!memcmp(State.StartSid, &SystemSid, sizeof(SID)), "The driver read another identifier\n");

    Sid.Revision = 9;
    ExpectRefused(Device, NULL, 0, &Sid, STATUS_INVALID_SID);
}

START_TEST(IoQueryQuota)
{
    QUERYQUOTA_STATE State;
    HANDLE Device;
    DWORD Error;

    Error = KmtLoadAndOpenDriver(L"IoQueryQuota", FALSE);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Error)
        return;

    Device = CreateFileW(TEST_DEVICE_PATH, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                         OPEN_EXISTING, 0, NULL);
    ok(Device != INVALID_HANDLE_VALUE, "Opening the device failed with %lu\n", GetLastError());
    if (Device != INVALID_HANDLE_VALUE)
    {
        GetState(Device, &State);
        TestSidList(Device);
        TestStartSid(Device);
        CloseHandle(Device);
    }

    KmtCloseDriver();
    KmtUnloadDriver();
}
