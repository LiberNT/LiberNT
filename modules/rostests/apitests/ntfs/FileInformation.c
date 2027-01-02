/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the information requests of files and the lists of directories
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <strsafe.h>
#include <winioctl.h>
#define WIN32_NO_STATUS
#include <ndk/iofuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/rtlfuncs.h>

#define TEST_VOLUME_LABEL L"NTFSTEST"
#define EXPECT(Condition, Format, ...) ok(Condition, Format "\n", ##__VA_ARGS__)

typedef HANDLE OPENED;

static WCHAR Volume[] = L"?:\\";

static
BOOL
FindTestVolume(VOID)
{
    WCHAR Label[MAX_PATH + 1], FileSystem[MAX_PATH + 1];

    for (Volume[0] = L'C'; Volume[0] <= L'Z'; Volume[0]++)
    {
        if (GetVolumeInformationW(Volume, Label, ARRAYSIZE(Label), NULL, NULL, NULL, FileSystem, ARRAYSIZE(FileSystem)) &&
            !wcscmp(Label, TEST_VOLUME_LABEL) && !wcscmp(FileSystem, L"NTFS"))
        {
            return TRUE;
        }
    }
    skip("No NTFS volume labelled %ls\n", TEST_VOLUME_LABEL);
    return FALSE;
}

static
PCWSTR
NtPath(_In_ PCWSTR Path)
{
    static WCHAR Full[MAX_PATH];

    StringCchPrintfW(Full, ARRAYSIZE(Full), L"\\??\\%lc:%ls", Volume[0], Path);
    return Full;
}

static
HANDLE
OpenObject(_In_opt_ HANDLE Root, _In_ PUNICODE_STRING Name, _In_ ACCESS_MASK Access, _In_ ULONG Disposition, _In_ ULONG Options)
{
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Io;
    HANDLE File;

    InitializeObjectAttributes(&Attributes, Name, OBJ_CASE_INSENSITIVE, Root, NULL);
    if (!NT_SUCCESS(NtCreateFile(&File, Access | SYNCHRONIZE, &Attributes, &Io, NULL, FILE_ATTRIBUTE_NORMAL,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, Disposition,
                                 Options | FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0)))
    {
        return NULL;
    }
    return File;
}

static
HANDLE
InformationOpen(_In_ PCWSTR Path, _In_ ACCESS_MASK Access, _In_ ULONG Disposition, _In_ ULONG Options)
{
    UNICODE_STRING Name;

    RtlInitUnicodeString(&Name, NtPath(Path));
    return OpenObject(NULL, &Name, Access, Disposition, Options);
}

static
HANDLE
InformationOpenId(_In_ ULONGLONG Id, _In_ ACCESS_MASK Access)
{
    UNICODE_STRING Name = { sizeof(Id), sizeof(Id), (PWSTR)&Id };
    HANDLE Root = InformationOpen(L"\\", FILE_READ_ATTRIBUTES, FILE_OPEN, FILE_DIRECTORY_FILE), File;

    File = OpenObject(Root, &Name, Access, FILE_OPEN, FILE_OPEN_BY_FILE_ID);
    NtClose(Root);
    return File;
}

static
VOID
InformationMakeJunction(_In_ PCWSTR Path)
{
    static const ULONG Junction[] = { 0xA0000003, 0x1C, 0x100000, 0x12, 0x3F005C, 0x5C003F, 0x3A0043, 0x78005C, 0 };
    HANDLE File = InformationOpen(Path, FILE_ALL_ACCESS, FILE_OPEN_IF, FILE_DIRECTORY_FILE | FILE_OPEN_REPARSE_POINT);
    IO_STATUS_BLOCK Io;

    ok_ntstatus(NtFsControlFile(File, NULL, NULL, NULL, &Io, FSCTL_SET_REPARSE_POINT, (PVOID)Junction, sizeof(Junction), NULL, 0),
                STATUS_SUCCESS);
    NtClose(File);
}

static
VOID
InformationClose(_In_ HANDLE File)
{
    ok_ntstatus(NtClose(File), STATUS_SUCCESS);
}

static
VOID
InformationWrite(_In_ HANDLE File, _In_ LONGLONG Offset, _In_ ULONG Length)
{
    static BYTE Data[0x10000];
    LARGE_INTEGER Position;
    IO_STATUS_BLOCK Io;

    Position.QuadPart = Offset;
    ok_ntstatus(NtWriteFile(File, NULL, NULL, NULL, &Io, Data, Length, &Position, NULL), STATUS_SUCCESS);
}

static
VOID
InformationWait(VOID)
{
    Sleep(40);
}

static
NTSTATUS
InformationQuery(_In_ HANDLE File, _In_ ULONG Class, _Out_ PVOID Buffer, _In_ ULONG Length, _Out_ PULONG_PTR Information)
{
    IO_STATUS_BLOCK Io = { { 0 } };
    NTSTATUS Status = NtQueryInformationFile(File, &Io, Buffer, Length, (FILE_INFORMATION_CLASS)Class);

    *Information = Io.Information;
    return Status;
}

static
NTSTATUS
InformationSet(_In_ HANDLE File, _In_ ULONG Class, _In_ PVOID Buffer, _In_ ULONG Length)
{
    IO_STATUS_BLOCK Io;

    return NtSetInformationFile(File, &Io, Buffer, Length, (FILE_INFORMATION_CLASS)Class);
}

static
NTSTATUS
InformationList(_In_ HANDLE File, _In_ ULONG Class, _Out_ PVOID Buffer, _In_ ULONG Length, _In_ BOOLEAN Single,
                _In_opt_ PCWSTR Pattern, _In_ BOOLEAN Restart, _Out_ PULONG_PTR Information)
{
    IO_STATUS_BLOCK Io = { { 0 } };
    UNICODE_STRING Name;
    NTSTATUS Status;

    RtlInitUnicodeString(&Name, Pattern);
    Status = NtQueryDirectoryFile(File, NULL, NULL, NULL, &Io, Buffer, Length, (FILE_INFORMATION_CLASS)Class, Single,
                                  Pattern ? &Name : NULL, Restart);
    *Information = Io.Information;
    return Status;
}

static
NTSTATUS
InformationLink(_In_ HANDLE File, _In_ PCWSTR Path)
{
    struct { FILE_LINK_INFORMATION Link; WCHAR Name[MAX_PATH]; } Data = { { 0 } };

    StringCchCopyW(Data.Link.FileName, MAX_PATH, NtPath(Path));
    Data.Link.FileNameLength = (ULONG)wcslen(Data.Link.FileName) * sizeof(WCHAR);
    return InformationSet(File, FileLinkInformation, &Data, sizeof(Data));
}

static
LONGLONG
InformationJournal(_In_ HANDLE File)
{
    static __declspec(align(8)) BYTE Buffer[1024];
    IO_STATUS_BLOCK Io;

    ok_ntstatus(NtFsControlFile(File, NULL, NULL, NULL, &Io, FSCTL_READ_FILE_USN_DATA, NULL, 0, Buffer, sizeof(Buffer)), STATUS_SUCCESS);
    return ((PUSN_RECORD_V2)Buffer)->Usn;
}

#include "informationcases.h"

START_TEST(FileInformation)
{
    CREATE_USN_JOURNAL_DATA Create = { 0x100000, 0x40000 };
    IO_STATUS_BLOCK Io;
    HANDLE File;

    if (!FindTestVolume())
        return;
    File = InformationOpen(L"", FILE_GENERIC_READ | FILE_GENERIC_WRITE, FILE_OPEN, 0);
    ok_ntstatus(NtFsControlFile(File, NULL, NULL, NULL, &Io, FSCTL_CREATE_USN_JOURNAL, &Create, sizeof(Create), NULL, 0), STATUS_SUCCESS);
    InformationClose(File);
    TestInformation();
}
