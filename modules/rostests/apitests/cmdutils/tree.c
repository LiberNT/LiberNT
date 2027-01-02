/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the volume serial number in tree output
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

static BOOL
IsUpperHexDigit(CHAR c)
{
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F');
}

static BOOL
MatchesLongSerialLine(PCSTR Line, DWORD Serial)
{
    static const CHAR Prefix[] = "Volume serial number is ";
    CHAR Expected[24];
    ULONG Index;

    if (strncmp(Line, Prefix, strlen(Prefix)) != 0)
        return FALSE;
    Line += strlen(Prefix);
    for (Index = 0; Index < 8; ++Index)
    {
        if (!IsUpperHexDigit(Line[Index]))
            return FALSE;
    }
    if (Line[8] != ' ')
        return FALSE;
    sprintf(Expected, "%04X:%04X\r\n", (UINT)HIWORD(Serial), (UINT)LOWORD(Serial));
    return !strncmp(Line + 9, Expected, strlen(Expected));
}

static BOOL
TreeCleanupPathFits(size_t FolderLength)
{
    static const WCHAR CleanupSuffix[] = L"\\space child\\child\\*";

    return FolderLength + ARRAYSIZE(CleanupSuffix) <= MAX_PATH;
}

static BOOL
GetTestFolderLength(PCWSTR Prefix, size_t *Result)
{
    WCHAR Temp[MAX_PATH], Long[MAX_PATH], Process[16];
    DWORD Length;
    int Written;

    Length = GetTempPathW(ARRAYSIZE(Temp), Temp);
    if (!Length || Length >= ARRAYSIZE(Temp))
        return FALSE;
    Length = GetLongPathNameW(Temp, Long, ARRAYSIZE(Long));
    if (!Length || Length >= ARRAYSIZE(Long))
        return FALSE;
    Written = _snwprintf(Process, ARRAYSIZE(Process), L"%lu", GetCurrentProcessId());
    if (Written < 0 || Written >= ARRAYSIZE(Process))
        return FALSE;
    *Result = wcslen(Long) + wcslen(Prefix) + wcslen(Process);
    return TRUE;
}

static BOOL
CreateTreeTestFolder(PWSTR Folder)
{
    size_t Length;
    BOOL Created;

    if (GetTestFolderLength(L"cmdutils", &Length) && !TreeCleanupPathFits(Length))
        Created = CreateShortTestFolder(Folder);
    else
        Created = CreateTestFolderWithPrefix(Folder, L"cmdutils");
    if (!Created)
        return FALSE;
    if (TreeCleanupPathFits(wcslen(Folder)))
        return TRUE;

    skip("The shortest owned temporary root leaves no room for the tree cleanup path\n");
    DeleteTestFolder(Folder);
    return FALSE;
}

static VOID
CheckCdfsRoot(VOID)
{
    WCHAR Image[MAX_PATH], Root[MAX_PATH], FileSystem[MAX_PATH + 1], Arguments[8];
    CHAR Expected[64];
    PCSTR EndOfHeader;
    DWORD Length, Serial, Result;

    Length = GetModuleFileNameW(NULL, Image, ARRAYSIZE(Image));
    if (!Length || Length >= ARRAYSIZE(Image) || !GetVolumePathNameW(Image, Root, ARRAYSIZE(Root)))
    {
        ok(0, "Could not find the drive of the test executable: %lu\n", GetLastError());
        return;
    }
    if (wcslen(Root) != 3 || Root[1] != L':' || Root[2] != L'\\' || GetDriveTypeW(Root) != DRIVE_CDROM)
    {
        skip("Run this test from a CDFS disc to check an optical drive root\n");
        return;
    }
    if (!GetVolumeInformationW(Root, NULL, 0, &Serial, NULL, NULL, FileSystem, ARRAYSIZE(FileSystem)))
    {
        ok(0, "Could not get the serial number of %ls: %lu\n", Root, GetLastError());
        return;
    }

    if (_wcsicmp(FileSystem, L"CDFS") != 0)
    {
        skip("The drive root uses %ls, expected CDFS\n", FileSystem);
        return;
    }

    _snwprintf(Arguments, ARRAYSIZE(Arguments), L"%ls /A", Root);
    Result = RunTool(L"tree.com", Arguments, NULL);
    ok(Result == 0, "tree returned %lu, expected zero\n", Result);
    ok(!Errors[0], "Unexpected tree stderr: %s\n", Errors);

    sprintf(Expected, "Volume serial number is %04X-%04X\r\n", (UINT)HIWORD(Serial), (UINT)LOWORD(Serial));
    EndOfHeader = strstr(Output, "\r\n");
    ok(EndOfHeader != NULL, "Missing first banner line: %s\n", Output);
    if (EndOfHeader != NULL)
        ok(!strncmp(EndOfHeader + 2, Expected, strlen(Expected)), "Expected %s, got %s\n", Expected, EndOfHeader + 2);
}

static VOID
CheckOrdinaryVolume(VOID)
{
    WCHAR Folder[MAX_PATH], Spaced[MAX_PATH], Root[MAX_PATH], Label[MAX_PATH + 1], FileSystem[MAX_PATH + 1], Arguments[MAX_PATH + 8];
    CHAR LabelAcp[MAX_PATH * 2], FirstLine[MAX_PATH * 2 + 64], Expected[MAX_PATH * 2 + 64];
    PCSTR FirstEnd, SecondLine;
    DWORD Serial, Result;
    int LabelLength, Written;

    ok(TreeCleanupPathFits(239), "A 239-character parent must fit the cleanup path\n");
    ok(!TreeCleanupPathFits(240), "A 240-character parent must not fit the cleanup path\n");
    if (!CreateTreeTestFolder(Folder))
        return;
    CreateTestFile(Folder, L"space child", NULL);
    CreateTestFile(Folder, L"space child\\child", NULL);
    Written = _snwprintf(Spaced, ARRAYSIZE(Spaced), L"%ls\\space child", Folder);
    ok(Written >= 0 && Written < ARRAYSIZE(Spaced), "Spaced test folder path is too long\n");
    if (Written < 0 || Written >= ARRAYSIZE(Spaced))
        goto Cleanup;

    if (!GetVolumePathNameW(Folder, Root, ARRAYSIZE(Root)))
    {
        ok(0, "Could not find the volume of %ls: %lu\n", Folder, GetLastError());
        goto Cleanup;
    }
    if (!GetVolumeInformationW(Root, Label, ARRAYSIZE(Label), &Serial, NULL, NULL,
                               FileSystem, ARRAYSIZE(FileSystem)))
    {
        ok(0, "Could not get the volume information of %ls: %lu\n", Root, GetLastError());
        goto Cleanup;
    }
    if (_wcsicmp(FileSystem, L"CDFS") == 0)
    {
        skip("The ordinary volume uses CDFS\n");
        goto Cleanup;
    }

    LabelLength = WideCharToMultiByte(CP_ACP, 0, Label, -1, LabelAcp, ARRAYSIZE(LabelAcp), NULL, NULL);
    ok(LabelLength != 0, "Could not convert the volume label: %lu\n", GetLastError());
    if (LabelLength == 0)
        goto Cleanup;
    if (Label[0] != UNICODE_NULL)
        sprintf(FirstLine, "Folder PATH listing for volume %s\r\n", LabelAcp);
    else
        strcpy(FirstLine, "Folder PATH listing\r\n");

    Written = _snwprintf(Arguments, ARRAYSIZE(Arguments), L"\"%ls\" /A", Spaced);
    ok(Written >= 0 && Written < ARRAYSIZE(Arguments), "Ordinary-volume argument is too long\n");
    if (Written < 0 || Written >= ARRAYSIZE(Arguments))
        goto Cleanup;
    Result = RunTool(L"tree.com", Arguments, NULL);
    ok(Result == 0, "tree returned %lu, expected zero\n", Result);
    ok(!Errors[0], "Unexpected tree stderr: %s\n", Errors);

    FirstEnd = strstr(Output, "\r\n");
    ok(FirstEnd != NULL, "Missing first banner line: %s\n", Output);
    if (FirstEnd != NULL)
    {
        ok(!strncmp(Output, FirstLine, strlen(FirstLine)), "Expected %s, got %s\n", FirstLine, Output);
        SecondLine = FirstEnd + 2;
        sprintf(Expected, "Volume serial number is %04X-%04X\r\n", (UINT)HIWORD(Serial), (UINT)LOWORD(Serial));
        if (sizeof(void *) == 8)
            ok(!strncmp(SecondLine, Expected, strlen(Expected)), "Expected %s, got %s\n", Expected, SecondLine);
        else
            ok(!strncmp(SecondLine, Expected, strlen(Expected)) || MatchesLongSerialLine(SecondLine, Serial),
               "Expected a short serial or a well-formed long serial, got %s\n", SecondLine);
    }

Cleanup:
    DeleteTestFolder(Folder);
}

START_TEST(tree)
{
    if (!IsEnglish())
    {
        skip("The tree banner checks require an English UI\n");
        return;
    }

    CheckCdfsRoot();
    CheckOrdinaryVolume();
}
