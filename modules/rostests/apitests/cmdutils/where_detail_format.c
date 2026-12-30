/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test WHERE detailed metadata columns and filename output
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

typedef struct _DETAIL_CASE
{
    PCWSTR Name;
    DWORD Size;
    SYSTEMTIME Time;
} DETAIL_CASE;

static const DETAIL_CASE Cases[] =
{
    { L"where-detail-empty.txt", 0, { 2001, 1, 0, 2, 3, 4, 6, 0 } },
    { L"where-detail-small.txt", 7, { 2024, 12, 0, 31, 12, 34, 56, 0 } },
    { L"where-detail-large.txt", 1234567, { 2010, 10, 0, 11, 23, 58, 2, 0 } },
    { L"where detail caf\x00e9.txt", 17, { 2001, 1, 0, 12, 3, 4, 6, 0 } },
    { L"where detail \x03a9.txt", 64, { 2024, 12, 0, 3, 12, 34, 56, 0 } },
    { L"where detail \x4e2d.txt", 73, { 2010, 10, 0, 11, 23, 58, 2, 0 } },
    { L"where detail \x00fc \x20ac.txt", 99, { 2024, 12, 0, 31, 12, 34, 56, 0 } },
};

static BOOL
MakeFile(PCWSTR FullPath, const DETAIL_CASE *Case, PWIN32_FIND_DATAW Data)
{
    HANDLE File, Find;
    LARGE_INTEGER End;
    FILETIME Local, Utc;
    BOOL Success;

    if (!SystemTimeToFileTime(&Case->Time, &Local) || !LocalFileTimeToFileTime(&Local, &Utc))
    {
        ok(FALSE, "cannot convert fixture timestamp: %lu\n", GetLastError());
        return FALSE;
    }
    File = CreateFileW(FullPath, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "cannot create fixture: %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    End.QuadPart = Case->Size;
    Success = SetFilePointerEx(File, End, NULL, FILE_BEGIN) && SetEndOfFile(File) &&
              SetFileTime(File, NULL, NULL, &Utc);
    ok(Success, "cannot set fixture size or timestamp: %lu\n", GetLastError());
    CloseHandle(File);
    if (!Success)
        return FALSE;
    Find = FindFirstFileW(FullPath, Data);
    ok(Find != INVALID_HANDLE_VALUE, "cannot read fixture details: %lu\n", GetLastError());
    if (Find == INVALID_HANDLE_VALUE)
        return FALSE;
    FindClose(Find);
    return TRUE;
}

static BOOL
MakePrefix(const WIN32_FIND_DATAW *Data, PSTR Prefix, ULONG Capacity)
{
    WCHAR Date[64], Time[64], Wide[256];
    FILETIME Local;
    SYSTEMTIME System;
    ULARGE_INTEGER Size;
    int DateLength, Length;

    if (!FileTimeToLocalFileTime(&Data->ftLastWriteTime, &Local) || !FileTimeToSystemTime(&Local, &System))
        return FALSE;
    DateLength = GetDateFormatW(LOCALE_USER_DEFAULT, 0, &System, NULL, Date, ARRAYSIZE(Date));
    if (!DateLength || !GetTimeFormatW(LOCALE_USER_DEFAULT, 0, &System, NULL, Time, ARRAYSIZE(Time)))
        return FALSE;
    Size.LowPart = Data->nFileSizeLow;
    Size.HighPart = Data->nFileSizeHigh;
    Length = _snwprintf(Wide, ARRAYSIZE(Wide), L"%10I64u   %9ls   %11ls  ", Size.QuadPart, Date, Time);
    return Length >= 0 && Length < ARRAYSIZE(Wide) &&
           WideCharToMultiByte(CP_OEMCP, 0, Wide, -1, Prefix, Capacity, NULL, NULL) > 0;
}

static BOOL
EqualLine(PCSTR Actual, PCSTR Expected, SIZE_T PathOffset)
{
    CHAR ActualDrive, ExpectedDrive;

    if (!strcmp(Actual, Expected))
        return TRUE;
    if (strlen(Actual) < PathOffset + 2 || strlen(Expected) < PathOffset + 2 ||
        memcmp(Actual, Expected, PathOffset) || Actual[PathOffset + 1] != ':' || Expected[PathOffset + 1] != ':')
        return FALSE;
    ActualDrive = Actual[PathOffset];
    ExpectedDrive = Expected[PathOffset];
    if (ActualDrive >= 'a' && ActualDrive <= 'z')
        ActualDrive -= 'a' - 'A';
    if (ExpectedDrive >= 'a' && ExpectedDrive <= 'z')
        ExpectedDrive -= 'a' - 'A';
    return ActualDrive >= 'A' && ActualDrive <= 'Z' && ActualDrive == ExpectedDrive &&
           !strcmp(Actual + PathOffset + 1, Expected + PathOffset + 1);
}

static VOID
CheckLine(PCWSTR Options, PCWSTR Name, PCSTR Expected, SIZE_T PathOffset, BOOL PrefixOnly)
{
    WCHAR Arguments[MAX_PATH + 20];
    DWORD Result;
    int Length;

    Length = _snwprintf(Arguments, ARRAYSIZE(Arguments), L"%ls \"%ls\"", Options, Name);
    if (Length < 0 || Length >= ARRAYSIZE(Arguments))
    {
        ok(FALSE, "cannot format WHERE arguments\n");
        return;
    }
    Result = RunTool(L"where", Arguments, NULL);
    ok(Result == 0, "where %ls returned %lu\n", Options, Result);
    ok(!Errors[0], "where %ls reported '%s'\n", Options, Errors);
    if (PrefixOnly)
        ok(OutputLength > PathOffset && !strncmp(Output, Expected, PathOffset) && Output[PathOffset] == '"',
           "where %ls wrote '%s', expected metadata '%s'\n", Options, Output, Expected);
    else
        ok(OutputLength == strlen(Expected) && EqualLine(Output, Expected, PathOffset), "where %ls wrote '%s', expected '%s'\n", Options, Output, Expected);
}

static VOID
CheckCase(PCWSTR Folder, const DETAIL_CASE *Case)
{
    WCHAR FullPath[MAX_PATH];
    CHAR Path[4 * MAX_PATH], Prefix[1024], Expected[sizeof(Path) + sizeof(Prefix) + 4];
    WIN32_FIND_DATAW Data;
    SIZE_T PrefixLength;
    int Length;

    Length = _snwprintf(FullPath, ARRAYSIZE(FullPath), L"%ls\\%ls", Folder, Case->Name);
    if (Length < 0 || Length >= ARRAYSIZE(FullPath))
    {
        ok(FALSE, "cannot format fixture path\n");
        return;
    }
    if (!MakeFile(FullPath, Case, &Data))
        return;
    ok(Data.nFileSizeHigh == 0 && Data.nFileSizeLow == Case->Size, "unexpected fixture size\n");
    Length = WideCharToMultiByte(CP_OEMCP, 0, FullPath, -1, Path, ARRAYSIZE(Path), NULL, NULL);
    ok(Length > 0, "cannot convert fixture path\n");
    if (Length <= 0)
        return;
    if (!MakePrefix(&Data, Prefix, ARRAYSIZE(Prefix)))
    {
        ok(FALSE, "cannot format fixture metadata\n");
        return;
    }
    PrefixLength = strlen(Prefix);
    sprintf(Expected, "%s%s\r\n", Prefix, Path);
    CheckLine(L"/t", Case->Name, Expected, PrefixLength, FALSE);
    CheckLine(L"/f /t", Case->Name, Prefix, PrefixLength, TRUE);
    sprintf(Expected, "\"%s\"\r\n", Path);
    CheckLine(L"/f", Case->Name, Expected, 1, FALSE);
    sprintf(Expected, "%s\r\n", Path);
    CheckLine(L"", Case->Name, Expected, 0, FALSE);
    CheckLine(L"/q /t", Case->Name, "", 0, FALSE);
}

START_TEST(where_detail_format)
{
    WCHAR Folder[MAX_PATH];
    ULONG Index;

    if (!CreateTestFolder(Folder))
        return;
    EnterTestFolder(Folder);
    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
        CheckCase(Folder, &Cases[Index]);
    LeaveTestFolder();
    DeleteTestFolder(Folder);
}
