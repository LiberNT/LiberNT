/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which destination files replace leaves untouched
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

static const CHAR SourceText[] = "source contents\r\n";
static const CHAR DestinationText[] = "original destination\r\n";

static VOID
CheckContents(PCWSTR Path, PCSTR Expected, BOOL ReadOnly)
{
    CHAR Buffer[64];
    DWORD Length = 0, Attributes;
    HANDLE File;
    BOOL Read = FALSE;

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (File != INVALID_HANDLE_VALUE)
    {
        Read = ReadFile(File, Buffer, sizeof(Buffer), &Length, NULL);
        CloseHandle(File);
    }
    ok(Read && Length == strlen(Expected) && !memcmp(Buffer, Expected, Length),
       "Unexpected contents for %ls (read %lu bytes)\n", Path, Length);
    Attributes = GetFileAttributesW(Path);
    ok(Attributes != INVALID_FILE_ATTRIBUTES && !!(Attributes & FILE_ATTRIBUTE_READONLY) == ReadOnly,
       "Unexpected attributes for %ls: %#lx\n", Path, Attributes);
}

static BOOL
SetWriteTime(PCWSTR Path, const FILETIME *Time)
{
    HANDLE File = CreateFileW(Path, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    BOOL Set = FALSE;

    if (File != INVALID_HANDLE_VALUE)
    {
        Set = SetFileTime(File, NULL, NULL, Time);
        CloseHandle(File);
    }
    ok(Set, "Could not set the last-write time of %ls: %lu\n", Path, GetLastError());
    return Set;
}

START_TEST(replace)
{
    static const WCHAR Source[] = L"src\\keep.txt";
    static const WCHAR Destination[] = L"dst\\keep.txt";
    static const FILETIME Earlier = { 0, 0x01D50000 }, Later = { 0, 0x01D60000 };
    static const struct
    {
        const FILETIME *SourceTime;
        const FILETIME *DestinationTime;
        PCSTR Contents;
        BOOL ReadOnly;
    } UpdateCases[] =
    {
        { &Earlier, &Later, DestinationText, TRUE },
        { &Later, &Later, DestinationText, TRUE },
        { &Later, &Earlier, SourceText, FALSE },
    };
    WCHAR Folder[MAX_PATH];
    DWORD Result, Index;
    BOOL Reset;

    if (!IsEnglish())
    {
        skip("The replace response fixture requires an English UI\n");
        return;
    }
    if (!CreateTestFolder(Folder))
        return;

    CreateTestFile(Folder, L"src", NULL);
    CreateTestFile(Folder, L"dst", NULL);
    CreateTestFile(Folder, Source, SourceText);
    CreateTestFile(Folder, L"src\\new.txt", SourceText);
    CreateTestFile(Folder, Destination, DestinationText);
    EnterTestFolder(Folder);

    Result = RunTool(L"replace", L"src\\keep.txt dst /P", "N\r\n");
    ok(Result == 0, "Declining replacement returned %lu\n", Result);
    CheckContents(Destination, DestinationText, FALSE);

    CreateTestFile(Folder, Destination, DestinationText);
    ok(SetFileAttributesW(Destination, FILE_ATTRIBUTE_READONLY), "Could not make destination read-only: %lu\n", GetLastError());
    Result = RunTool(L"replace", L"src\\keep.txt dst /P /R", "N\r\n");
    ok(Result == 0, "Declining read-only replacement returned %lu\n", Result);
    CheckContents(Destination, DestinationText, TRUE);

    SetFileAttributesW(Destination, FILE_ATTRIBUTE_NORMAL);
    CreateTestFile(Folder, Destination, DestinationText);
    Result = RunTool(L"replace", L"src\\keep.txt dst /P", "Y\r\n");
    ok(Result == 0, "Confirming replacement returned %lu\n", Result);
    CheckContents(Destination, SourceText, FALSE);

    Result = RunTool(L"replace", L"src\\new.txt dst /A /P", "N\r\n");
    ok(Result == 0, "Declining addition returned %lu\n", Result);
    ok(GetFileAttributesW(L"dst\\new.txt") == INVALID_FILE_ATTRIBUTES, "Declining addition created a destination file\n");

    for (Index = 0; Index < ARRAYSIZE(UpdateCases); ++Index)
    {
        Reset = SetFileAttributesW(Destination, FILE_ATTRIBUTE_NORMAL);
        ok(Reset, "Could not reset destination attributes: %lu\n", GetLastError());
        if (!Reset)
            break;
        CreateTestFile(Folder, Destination, DestinationText);
        if (!SetWriteTime(Source, UpdateCases[Index].SourceTime) ||
            !SetWriteTime(Destination, UpdateCases[Index].DestinationTime))
            continue;
        ok(SetFileAttributesW(Destination, FILE_ATTRIBUTE_READONLY), "Could not make destination read-only: %lu\n", GetLastError());
        Result = RunTool(L"replace", L"src\\keep.txt dst /U /R", NULL);
        ok(Result == 0, "Update case %lu returned %lu\n", Index, Result);
        CheckContents(Destination, UpdateCases[Index].Contents, UpdateCases[Index].ReadOnly);
    }

    CheckContents(Source, SourceText, FALSE);
    LeaveTestFolder();
    DeleteTestFolder(Folder);
}
