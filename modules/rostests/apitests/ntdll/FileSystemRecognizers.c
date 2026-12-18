/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that no recognizer exists for a file system without a driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static NTSTATUS
OpenDevice(PCWSTR Name)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING NameString;
    NTSTATUS Status;
    HANDLE Handle;

    RtlInitUnicodeString(&NameString, Name);
    InitializeObjectAttributes(&ObjectAttributes, &NameString, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(&Handle, FILE_READ_ATTRIBUTES | SYNCHRONIZE, &ObjectAttributes, &IoStatus,
                        FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SYNCHRONOUS_IO_NONALERT);
    if (NT_SUCCESS(Status))
        NtClose(Handle);
    return Status;
}

START_TEST(FileSystemRecognizers)
{
    ok_hex(OpenDevice(L"\\FileSystem\\ReiserfsRecognizer"), STATUS_OBJECT_NAME_NOT_FOUND);
    ok_hex(OpenDevice(L"\\FileSystem\\FfsRecognizer"), STATUS_OBJECT_NAME_NOT_FOUND);
}
