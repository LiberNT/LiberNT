/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests opening console driver objects relative to server and console handles
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include "precomp.h"

static NTSTATUS
OpenConDrv(PHANDLE Handle, PCWSTR Name, ACCESS_MASK Access, HANDLE Root, ULONG Options)
{
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING String;

    RtlInitUnicodeString(&String, Name);
    InitializeObjectAttributes(&Attributes, &String, OBJ_CASE_INSENSITIVE, Root, NULL);
    *Handle = NULL;
    return NtOpenFile(Handle, Access, &Attributes, &IoStatus,
                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, Options);
}

static VOID
TestReference(PCWSTR Name)
{
    HANDLE Server, Reference, Second, Handle;
    NTSTATUS Status;

    Status = OpenConDrv(&Server, L"\\Device\\ConDrv\\Server", GENERIC_ALL, NULL, 0);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Status = OpenConDrv(&Reference, Name, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, Server,
                        FILE_SYNCHRONOUS_IO_NONALERT);
    ok(NT_SUCCESS(Status), "Opening %S relative to the server failed with 0x%lx\n", Name, Status);
    if (NT_SUCCESS(Status))
    {
        Status = OpenConDrv(&Second, Name, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, Server,
                            FILE_SYNCHRONOUS_IO_NONALERT);
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
            NtClose(Second);

        Status = OpenConDrv(&Handle, L"\\NoSuchObject", GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, Reference,
                            FILE_SYNCHRONOUS_IO_NONALERT);
        ok_ntstatus(Status, STATUS_NOT_FOUND);
        if (NT_SUCCESS(Status))
            NtClose(Handle);

        NtClose(Reference);
    }

    NtClose(Server);
}

START_TEST(ConDrvRelativeOpen)
{
    HANDLE Server, Handle;
    NTSTATUS Status;

    TestReference(L"\\Reference");

    Status = OpenConDrv(&Server, L"\\Device\\ConDrv\\Server", GENERIC_ALL, NULL, 0);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = OpenConDrv(&Handle, L"\\NoSuchObject", GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, Server,
                            FILE_SYNCHRONOUS_IO_NONALERT);
        ok_ntstatus(Status, STATUS_NOT_FOUND);
        if (NT_SUCCESS(Status))
            NtClose(Handle);
        NtClose(Server);
    }
}
