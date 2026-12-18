/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests deleting read-only files and the open by file ID support of NTFS
 * COPYRIGHT:   Copyright 2026 Anton Gerber <cagerber@gmail.com>
 */

#include "precomp.h"

#ifndef FILE_SUPPORTS_OPEN_BY_FILE_ID
#define FILE_SUPPORTS_OPEN_BY_FILE_ID 0x01000000
#endif

typedef struct
{
    ULONG Flags;
} DISPOSITION_EX;

#define DispositionInformationEx ((FILE_INFORMATION_CLASS)64)

static WCHAR TestPath[MAX_PATH];

static VOID
MakeReadOnlyFile(VOID)
{
    HANDLE File;

    SetFileAttributesW(TestPath, FILE_ATTRIBUTE_NORMAL);
    DeleteFileW(TestPath);
    File = CreateFileW(TestPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFile failed with %lu\n", GetLastError());
    CloseHandle(File);
    ok(SetFileAttributesW(TestPath, FILE_ATTRIBUTE_READONLY), "SetFileAttributes failed with %lu\n", GetLastError());
}

static NTSTATUS
OpenTestFile(PHANDLE Handle, ACCESS_MASK Access, ULONG Share)
{
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attrs;
    IO_STATUS_BLOCK Iosb;
    WCHAR NtPath[MAX_PATH + 8];

    wcscpy(NtPath, L"\\??\\");
    wcscat(NtPath, TestPath);
    RtlInitUnicodeString(&Name, NtPath);
    InitializeObjectAttributes(&Attrs, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    return NtOpenFile(Handle, Access, &Attrs, &Iosb, Share, FILE_OPEN_FOR_BACKUP_INTENT);
}

static VOID
TestDeleteReadOnly(VOID)
{
    static const struct
    {
        ULONG Flags;
        NTSTATUS Status;
        BOOL Deleted;
    } Tests[] =
    {
        { 0x01, STATUS_CANNOT_DELETE, FALSE },
        { 0x11, STATUS_SUCCESS, TRUE },
        { 0x03, STATUS_CANNOT_DELETE, FALSE },
        { 0x13, STATUS_SUCCESS, TRUE },
        { 0x07, STATUS_CANNOT_DELETE, FALSE },
        { 0x17, STATUS_SUCCESS, TRUE },
        { 0x10, STATUS_SUCCESS, FALSE },
        { 0x12, STATUS_SUCCESS, FALSE },
    };
    IO_STATUS_BLOCK Iosb;
    NTSTATUS Status;
    HANDLE File;
    ULONG i;

    MakeReadOnlyFile();
    Status = OpenTestFile(&File, DELETE, FILE_SHARE_VALID_FLAGS);
    ok_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        FILE_DISPOSITION_INFORMATION Disposition = { TRUE };

        Status = NtSetInformationFile(File, &Iosb, &Disposition, sizeof(Disposition), FileDispositionInformation);
        ok_hex(Status, STATUS_CANNOT_DELETE);
        NtClose(File);
        ok(GetFileAttributesW(TestPath) != INVALID_FILE_ATTRIBUTES, "The read-only file was deleted\n");
    }

    for (i = 0; i < ARRAY_SIZE(Tests); i++)
    {
        DISPOSITION_EX Ex = { Tests[i].Flags };

        winetest_push_context("Flags 0x%02lx", Tests[i].Flags);
        MakeReadOnlyFile();
        Status = OpenTestFile(&File, DELETE, FILE_SHARE_VALID_FLAGS);
        ok_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            Status = NtSetInformationFile(File, &Iosb, &Ex, sizeof(Ex), DispositionInformationEx);
            ok_hex(Status, Tests[i].Status);
            NtClose(File);
            ok((GetFileAttributesW(TestPath) == INVALID_FILE_ATTRIBUTES) == Tests[i].Deleted,
               "The file was %sdeleted\n", Tests[i].Deleted ? "not " : "");
        }
        winetest_pop_context();
    }

    SetFileAttributesW(TestPath, FILE_ATTRIBUTE_NORMAL);
    DeleteFileW(TestPath);
}

static VOID
TestOpenByFileId(VOID)
{
    struct
    {
        FILE_FS_ATTRIBUTE_INFORMATION Info;
        WCHAR Name[16];
    } Fs;
    FILE_INTERNAL_INFORMATION Internal;
    UNICODE_STRING Name, Root;
    OBJECT_ATTRIBUTES Attrs;
    IO_STATUS_BLOCK Iosb;
    WCHAR Volume[8];
    HANDLE File, Dir, ById;
    NTSTATUS Status;

    MakeReadOnlyFile();
    Status = OpenTestFile(&File, FILE_READ_ATTRIBUTES, FILE_SHARE_VALID_FLAGS);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Status = NtQueryVolumeInformationFile(File, &Iosb, &Fs, sizeof(Fs), FileFsAttributeInformation);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status) || _wcsnicmp(Fs.Info.FileSystemName, L"NTFS", 4) != 0 || Fs.Info.FileSystemNameLength != 8)
    {
        skip("The test volume is not NTFS\n");
        NtClose(File);
        goto done;
    }
    ok((Fs.Info.FileSystemAttributes & FILE_SUPPORTS_OPEN_BY_FILE_ID) != 0,
       "FileSystemAttributes is 0x%08lx\n", Fs.Info.FileSystemAttributes);

    Status = NtQueryInformationFile(File, &Iosb, &Internal, sizeof(Internal), FileInternalInformation);
    ok_hex(Status, STATUS_SUCCESS);
    NtClose(File);
    if (!NT_SUCCESS(Status))
        goto done;

    Volume[0] = L'\\'; Volume[1] = L'?'; Volume[2] = L'?'; Volume[3] = L'\\';
    Volume[4] = TestPath[0]; Volume[5] = L':'; Volume[6] = L'\\'; Volume[7] = 0;
    RtlInitUnicodeString(&Root, Volume);
    InitializeObjectAttributes(&Attrs, &Root, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(&Dir, FILE_READ_ATTRIBUTES | SYNCHRONIZE, &Attrs, &Iosb, FILE_SHARE_VALID_FLAGS,
                        FILE_OPEN_FOR_BACKUP_INTENT);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        goto done;

    Name.Buffer = (PWSTR)&Internal.IndexNumber;
    Name.Length = Name.MaximumLength = sizeof(Internal.IndexNumber);
    InitializeObjectAttributes(&Attrs, &Name, OBJ_CASE_INSENSITIVE, Dir, NULL);
    Status = NtOpenFile(&ById, FILE_READ_ATTRIBUTES, &Attrs, &Iosb, FILE_SHARE_VALID_FLAGS,
                        FILE_OPEN_BY_FILE_ID | FILE_OPEN_FOR_BACKUP_INTENT);
    ok_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        FILE_BASIC_INFORMATION Basic;

        Status = NtQueryInformationFile(ById, &Iosb, &Basic, sizeof(Basic), FileBasicInformation);
        ok_hex(Status, STATUS_SUCCESS);
        ok((Basic.FileAttributes & FILE_ATTRIBUTE_READONLY) != 0, "Attributes are 0x%lx\n", Basic.FileAttributes);
        NtClose(ById);
    }
    NtClose(Dir);

done:
    SetFileAttributesW(TestPath, FILE_ATTRIBUTE_NORMAL);
    DeleteFileW(TestPath);
}

START_TEST(NtDeleteReadOnly)
{
    WCHAR Dir[MAX_PATH];

    GetTempPathW(MAX_PATH, Dir);
    wcscpy(TestPath, Dir);
    wcscat(TestPath, L"NtDeleteReadOnly.tmp");

    TestDeleteReadOnly();
    TestOpenByFileId();
}
