/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that an INF file is appended to an open INF only once
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>

static const char MainInf[] =
    "[Version]\r\n"
    "Signature=\"$WINDOWS NT$\"\r\n"
    "\r\n"
    "[Main]\r\n"
    "Key=1\r\n";

static const char AppendedInf[] =
    "[Version]\r\n"
    "Signature=\"$WINDOWS NT$\"\r\n"
    "\r\n"
    "[Appended]\r\n"
    "Key=1\r\n"
    "Key=2\r\n";

static BOOL
BuildPath(WCHAR *Path, const WCHAR *Format, const WCHAR *Directory, const WCHAR *Name)
{
    INT Length = _snwprintf(Path, MAX_PATH, Format, Directory, Name);

    return Length > 0 && Length < MAX_PATH;
}

static BOOL
CreateTestDirectory(WCHAR *Directory, WCHAR *Name)
{
    WCHAR Temp[MAX_PATH];
    DWORD Length, Attempt;

    Length = GetTempPathW(ARRAYSIZE(Temp), Temp);
    if (!Length || Length >= ARRAYSIZE(Temp))
        return FALSE;

    for (Attempt = 0; Attempt < 1000; Attempt++)
    {
        wsprintfW(Name, L"lntappendinf%lx_%lu", GetCurrentProcessId(), Attempt);
        if (!BuildPath(Directory, L"%ls%ls", Temp, Name))
            return FALSE;
        if (CreateDirectoryW(Directory, NULL))
            return TRUE;
        if (GetLastError() != ERROR_ALREADY_EXISTS)
            return FALSE;
    }
    return FALSE;
}

static BOOL
WriteInf(const WCHAR *Path, const char *Text)
{
    DWORD Length = (DWORD)strlen(Text), Written = 0;
    HANDLE File;
    BOOL Ret;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Ret = WriteFile(File, Text, Length, &Written, NULL) && Written == Length;
    CloseHandle(File);
    return Ret;
}

static VOID
CheckInf(HINF Inf, const WCHAR *Section, LONG Lines, const char *Stage)
{
    INFCONTEXT Context;
    LONG Walked = 0, Matched = 0, Count;
    BOOL Found;

    for (Found = SetupFindFirstLineW(Inf, Section, NULL, &Context); Found; Found = SetupFindNextLine(&Context, &Context))
        Walked++;
    ok(Walked == Lines, "%s: %ld lines walked, expected %ld\n", Stage, Walked, Lines);

    for (Found = SetupFindFirstLineW(Inf, Section, L"Key", &Context); Found;
         Found = SetupFindNextMatchLineW(&Context, L"Key", &Context))
    {
        Matched++;
    }
    ok(Matched == Lines, "%s: %ld lines matched, expected %ld\n", Stage, Matched, Lines);

    Count = SetupGetLineCountW(Inf, Section);
    ok(Count == Lines, "%s: line count %ld, expected %ld\n", Stage, Count, Lines);
}

static VOID
AppendInf(HINF Inf, const WCHAR *Path, LONG Lines, const char *Stage)
{
    SetLastError(0xdeadbeef);
    ok(SetupOpenAppendInfFileW(Path, Inf, NULL), "%s: SetupOpenAppendInfFileW failed with %lu\n", Stage, GetLastError());
    ok(GetLastError() == ERROR_SUCCESS, "%s: error %lu\n", Stage, GetLastError());
    CheckInf(Inf, L"Appended", Lines, Stage);
}

START_TEST(SetupOpenAppendInfFile)
{
    WCHAR Directory[MAX_PATH], MainPath[MAX_PATH], FirstPath[MAX_PATH], SecondPath[MAX_PATH], OtherSpelling[MAX_PATH];
    WCHAR Name[64];
    CHAR FirstPathA[MAX_PATH];
    BOOL Created, Built, Written;
    HINF Inf;

    Created = CreateTestDirectory(Directory, Name);
    ok(Created, "No test directory was created, error %lu\n", GetLastError());
    if (!Created)
        return;

    CharUpperW(Name);
    Built = BuildPath(MainPath, L"%ls\\%ls", Directory, L"main.inf") &&
            BuildPath(FirstPath, L"%ls\\%ls", Directory, L"first.inf") &&
            BuildPath(SecondPath, L"%ls\\%ls", Directory, L"second.inf") &&
            BuildPath(OtherSpelling, L"%ls\\..\\%ls\\FIRST.INF", Directory, Name) &&
            WideCharToMultiByte(CP_ACP, 0, FirstPath, -1, FirstPathA, ARRAYSIZE(FirstPathA), NULL, NULL);
    ok(Built, "The paths in %ls are too long\n", Directory);
    if (!Built)
    {
        RemoveDirectoryW(Directory);
        return;
    }

    Written = WriteInf(MainPath, MainInf) && WriteInf(FirstPath, AppendedInf) && WriteInf(SecondPath, AppendedInf);
    ok(Written, "The INF files in %ls were not written, error %lu\n", Directory, GetLastError());

    Inf = Written ? SetupOpenInfFileW(MainPath, NULL, INF_STYLE_WIN4, NULL) : INVALID_HANDLE_VALUE;
    ok(Inf != INVALID_HANDLE_VALUE, "SetupOpenInfFileW failed with %lu\n", GetLastError());
    if (Inf != INVALID_HANDLE_VALUE)
    {
        AppendInf(Inf, FirstPath, 2, "first file");
        AppendInf(Inf, FirstPath, 2, "first file again");
        AppendInf(Inf, OtherSpelling, 2, "first file, other spelling");
        AppendInf(Inf, SecondPath, 4, "second file");
        AppendInf(Inf, FirstPath, 4, "first file after the second");
        AppendInf(Inf, SecondPath, 4, "second file again");
        AppendInf(Inf, MainPath, 4, "main file");
        CheckInf(Inf, L"Main", 1, "main file");

        SetLastError(0xdeadbeef);
        ok(SetupOpenAppendInfFileA(FirstPathA, Inf, NULL), "SetupOpenAppendInfFileA failed with %lu\n", GetLastError());
        ok(GetLastError() == ERROR_SUCCESS, "SetupOpenAppendInfFileA: error %lu\n", GetLastError());
        CheckInf(Inf, L"Appended", 4, "SetupOpenAppendInfFileA");

        ok(DeleteFileW(SecondPath), "%ls was not deleted, error %lu\n", SecondPath, GetLastError());
        SetLastError(0xdeadbeef);
        ok(!SetupOpenAppendInfFileW(SecondPath, Inf, NULL), "A deleted file was appended\n");
        ok(GetLastError() == ERROR_FILE_NOT_FOUND, "deleted file: error %lu\n", GetLastError());
        CheckInf(Inf, L"Appended", 4, "deleted file");
        SetupCloseInfFile(Inf);
    }

    DeleteFileW(SecondPath);
    DeleteFileW(FirstPath);
    DeleteFileW(MainPath);
    ok(RemoveDirectoryW(Directory), "%ls was not removed, error %lu\n", Directory, GetLastError());
}
