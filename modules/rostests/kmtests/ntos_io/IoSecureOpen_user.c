/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Which security descriptor decides an open of a secure-open device and of a file relative to it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include "IoSecureOpen.h"

#define GUARDED_DEVICE L"\\Device\\Kmtest-IoSecureOpen-Guarded"

static
NTSTATUS
OpenDevice(
    _In_opt_ HANDLE Root,
    _In_ PCWSTR Name,
    _In_ ACCESS_MASK Access,
    _Out_opt_ PHANDLE Kept)
{
    UNICODE_STRING String;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    HANDLE Handle = NULL;
    NTSTATUS Status;

    if (Kept)
        *Kept = NULL;
    RtlInitUnicodeString(&String, Name);
    InitializeObjectAttributes(&Attributes, &String, OBJ_CASE_INSENSITIVE, Root, NULL);
    Status = NtOpenFile(&Handle, Access | SYNCHRONIZE, &Attributes, &IoStatus,
                        FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SYNCHRONOUS_IO_NONALERT);
    if (NT_SUCCESS(Status))
    {
        if (Kept)
            *Kept = Handle;
        else
            NtClose(Handle);
    }
    return Status;
}

static
VOID
TestRelativeOpen(VOID)
{
    HANDLE Device;
    NTSTATUS Status;

    ok_eq_hex(OpenDevice(NULL, GUARDED_DEVICE, FILE_READ_DATA, NULL), STATUS_SUCCESS);
    ok_eq_hex(OpenDevice(NULL, GUARDED_DEVICE, FILE_WRITE_DATA, NULL), STATUS_ACCESS_DENIED);
    ok_eq_hex(OpenDevice(NULL, GUARDED_DEVICE L"\\Child", FILE_READ_DATA, NULL), STATUS_SUCCESS);
    ok_eq_hex(OpenDevice(NULL, GUARDED_DEVICE L"\\Child", FILE_WRITE_DATA, NULL), STATUS_ACCESS_DENIED);

    Status = OpenDevice(NULL, GUARDED_DEVICE, FILE_READ_DATA, &Device);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    ok_eq_hex(OpenDevice(Device, L"Child", FILE_READ_DATA, NULL), STATUS_SUCCESS);
    ok_eq_hex(OpenDevice(Device, L"Child", FILE_WRITE_DATA, NULL), STATUS_ACCESS_DENIED);
    ok_eq_hex(OpenDevice(Device, L"", FILE_WRITE_DATA, NULL), STATUS_ACCESS_DENIED);
    NtClose(Device);
}

static
VOID
TestAttachedDevice(VOID)
{
    HANDLE Device;
    NTSTATUS Status;

    ok_eq_hex(OpenDevice(NULL, L"\\Device\\Kmtest-IoSecureOpen-ReadOnlyBase", FILE_WRITE_DATA, NULL), STATUS_ACCESS_DENIED);
    ok_eq_hex(OpenDevice(NULL, L"\\Device\\Kmtest-IoSecureOpen-ReadOnlyBase\\Child", FILE_WRITE_DATA, NULL), STATUS_ACCESS_DENIED);
    ok_eq_hex(OpenDevice(NULL, L"\\Device\\Kmtest-IoSecureOpen-WritableBase", FILE_WRITE_DATA, NULL), STATUS_SUCCESS);
    ok_eq_hex(OpenDevice(NULL, L"\\Device\\Kmtest-IoSecureOpen-WritableBase\\Child", FILE_WRITE_DATA, NULL), STATUS_SUCCESS);

    Status = OpenDevice(NULL, L"\\Device\\Kmtest-IoSecureOpen-ReadOnlyBase", FILE_READ_DATA, &Device);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    ok_eq_hex(OpenDevice(Device, L"Child", FILE_WRITE_DATA, NULL), STATUS_ACCESS_DENIED);
    NtClose(Device);
}

START_TEST(IoSecureOpen)
{
    DWORD Error;

    Error = KmtLoadAndOpenDriver(L"IoSecureOpen", FALSE);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Error)
        return;

    TestRelativeOpen();
    TestAttachedDevice();

    ok_eq_int(KmtSendToDriver(IOCTL_SECURE_OPEN_TEAR_DOWN), ERROR_SUCCESS);
    KmtCloseDriver();
    KmtUnloadDriver();
}
