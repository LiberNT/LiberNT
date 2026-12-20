/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the system has no support for FATX volumes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

START_TEST(FatXSupport)
{
    UNICODE_STRING Directory = RTL_CONSTANT_STRING(L"\\FileSystem");
    UNICODE_STRING Recognizer = RTL_CONSTANT_STRING(L"\\FileSystem\\FatXRecognizer");
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatus;
    WCHAR Path[MAX_PATH + 16];
    NTSTATUS Status;
    HANDLE Handle;
    UINT Length;

    InitializeObjectAttributes(&ObjectAttributes, &Directory, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenDirectoryObject(&Handle, DIRECTORY_QUERY, &ObjectAttributes);
    ok_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        NtClose(Handle);

    InitializeObjectAttributes(&ObjectAttributes, &Recognizer, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(&Handle, FILE_READ_ATTRIBUTES | SYNCHRONIZE, &ObjectAttributes, &IoStatus,
                        FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SYNCHRONOUS_IO_NONALERT);
    ok_hex(Status, STATUS_OBJECT_NAME_NOT_FOUND);
    if (NT_SUCCESS(Status))
        NtClose(Handle);

    Length = GetSystemDirectoryW(Path, MAX_PATH);
    ok(Length != 0 && Length < MAX_PATH, "GetSystemDirectoryW returned %u\n", Length);
    if (Length == 0 || Length >= MAX_PATH)
        return;
    wcscpy(Path + Length, L"\\ufat.dll");
    ok(GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES, "ufat.dll is missing\n");
    wcscpy(Path + Length, L"\\ufatx.dll");
    ok(GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES, "ufatx.dll exists\n");
}
