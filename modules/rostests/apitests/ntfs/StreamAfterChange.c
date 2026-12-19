/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test adding a named stream to a file after its metadata changed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <strsafe.h>
#include <winioctl.h>
#include <sddl.h>
#define WIN32_NO_STATUS
#include <ndk/iofuncs.h>

#define TEST_VOLUME_LABEL L"NTFSTEST"
#define CHANGE_EA       0x01
#define CHANGE_DACL     0x02
#define CHANGE_SPARSE   0x04
#define CHANGE_COMPRESS 0x08
#define CHANGE_OBJECTID 0x10
#define CHANGE_TIMES    0x20

static WCHAR VolumeRoot[] = L"?:\\";

static
BOOL
FindTestVolume(VOID)
{
    WCHAR Label[MAX_PATH + 1];
    WCHAR FileSystem[MAX_PATH + 1];
    WCHAR Letter;

    for (Letter = L'C'; Letter <= L'Z'; Letter++)
    {
        VolumeRoot[0] = Letter;
        if (GetVolumeInformationW(VolumeRoot, Label, ARRAYSIZE(Label), NULL, NULL, NULL,
                                  FileSystem, ARRAYSIZE(FileSystem)) &&
            !wcscmp(Label, TEST_VOLUME_LABEL) &&
            !wcscmp(FileSystem, L"NTFS"))
        {
            return TRUE;
        }
    }
    skip("No NTFS volume labelled %ls\n", TEST_VOLUME_LABEL);
    return FALSE;
}

static
BOOL
Control(
    _In_ PCWSTR Path,
    _In_ DWORD Code,
    _In_reads_bytes_opt_(Length) PVOID Input,
    _In_ DWORD Length)
{
    HANDLE File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    BYTE Output[sizeof(FILE_OBJECTID_BUFFER)];
    DWORD Returned;
    BOOL Done;

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Done = DeviceIoControl(File, Code, Input, Length, Output, sizeof(Output), &Returned, NULL);
    CloseHandle(File);
    return Done;
}

static
BOOL
ApplyChanges(
    _In_ PCWSTR Path,
    _In_ ULONG Changes)
{
    HANDLE File;
    BOOL Done = TRUE;

    if (Changes & CHANGE_EA)
    {
        struct { FILE_FULL_EA_INFORMATION Ea; CHAR Rest[16]; } Buffer = { { 0 } };
        IO_STATUS_BLOCK Io;

        File = CreateFileW(Path, FILE_WRITE_EA | SYNCHRONIZE, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        Buffer.Ea.EaNameLength = 4;
        Buffer.Ea.EaValueLength = 5;
        memcpy(Buffer.Ea.EaName, "TEST\0value", 10);
        Done = Done && File != INVALID_HANDLE_VALUE &&
               NtSetEaFile(File, &Io, &Buffer, FIELD_OFFSET(FILE_FULL_EA_INFORMATION, EaName) + 10) == STATUS_SUCCESS;
        if (File != INVALID_HANDLE_VALUE)
            CloseHandle(File);
    }
    if (Changes & CHANGE_DACL)
    {
        PSECURITY_DESCRIPTOR Descriptor;

        if (ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;FA;;;WD)", SDDL_REVISION_1, &Descriptor,
                                                                 NULL))
        {
            Done = Done && SetFileSecurityW(Path, DACL_SECURITY_INFORMATION, Descriptor);
            LocalFree(Descriptor);
        }
        else
        {
            Done = FALSE;
        }
    }
    if (Changes & CHANGE_SPARSE)
        Done = Done && Control(Path, FSCTL_SET_SPARSE, NULL, 0);
    if (Changes & CHANGE_COMPRESS)
    {
        USHORT Format = COMPRESSION_FORMAT_DEFAULT;

        Done = Done && Control(Path, FSCTL_SET_COMPRESSION, &Format, sizeof(Format));
    }
    if (Changes & CHANGE_OBJECTID)
        Done = Done && Control(Path, FSCTL_CREATE_OR_GET_OBJECT_ID, NULL, 0);
    if (Changes & CHANGE_TIMES)
    {
        FILETIME Time = { 0x12345678, 0x01d00000 };

        File = CreateFileW(Path, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        Done = Done && File != INVALID_HANDLE_VALUE && SetFileTime(File, NULL, NULL, &Time);
        if (File != INVALID_HANDLE_VALUE)
            CloseHandle(File);
    }
    return Done;
}

static
BOOL
ReadText(
    _In_ PCWSTR Path,
    _Out_writes_(Size) PCHAR Text,
    _In_ DWORD Size)
{
    HANDLE File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    DWORD Read = 0;
    BOOL Done;

    ZeroMemory(Text, Size);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Done = ReadFile(File, Text, Size - 1, &Read, NULL);
    CloseHandle(File);
    return Done;
}

static
VOID
CheckStreamAfter(
    _In_ PCSTR Name,
    _In_ ULONG Changes)
{
    WCHAR Path[MAX_PATH], Stream[MAX_PATH];
    CHAR Text[16];
    HANDLE File;
    DWORD Written;

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%lsstrchg-%lu-%02lx.txt", VolumeRoot, GetCurrentProcessId(), Changes);
    StringCchPrintfW(Stream, ARRAYSIZE(Stream), L"%ls:side", Path);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%s: creating the file failed: %lu\n", Name, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    ok(WriteFile(File, "content", 7, &Written, NULL) && Written == 7, "%s: write failed: %lu\n", Name, GetLastError());
    CloseHandle(File);
    ok(ApplyChanges(Path, Changes), "%s: the change failed: %lu\n", Name, GetLastError());

    File = CreateFileW(Stream, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%s: creating the stream failed: %lu\n", Name, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(WriteFile(File, "side", 4, &Written, NULL) && Written == 4, "%s: stream write failed: %lu\n", Name,
           GetLastError());
        CloseHandle(File);
        ok(ReadText(Stream, Text, sizeof(Text)) && !strcmp(Text, "side"), "%s: the stream holds '%s'\n", Name, Text);
        ok(DeleteFileW(Stream), "%s: deleting the stream failed: %lu\n", Name, GetLastError());
    }
    ok(ReadText(Path, Text, sizeof(Text)) && !strcmp(Text, "content"), "%s: the file holds '%s'\n", Name, Text);
    ok(DeleteFileW(Path), "%s: deleting the file failed: %lu\n", Name, GetLastError());
}

START_TEST(StreamAfterChange)
{
    static const struct
    {
        PCSTR Name;
        ULONG Changes;
    } Cases[] =
    {
        { "no change", 0 },
        { "extended attribute", CHANGE_EA },
        { "DACL", CHANGE_DACL },
        { "sparse", CHANGE_SPARSE },
        { "compressed", CHANGE_COMPRESS },
        { "object id", CHANGE_OBJECTID },
        { "times", CHANGE_TIMES },
        { "sparse and compressed", CHANGE_SPARSE | CHANGE_COMPRESS },
        { "extended attribute and compressed", CHANGE_EA | CHANGE_COMPRESS },
        { "object id and compressed", CHANGE_OBJECTID | CHANGE_COMPRESS },
        { "every change", CHANGE_EA | CHANGE_DACL | CHANGE_SPARSE | CHANGE_COMPRESS | CHANGE_OBJECTID | CHANGE_TIMES },
    };
    ULONG Index;

    if (!FindTestVolume())
        return;
    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
        CheckStreamAfter(Cases[Index].Name, Cases[Index].Changes);
}
