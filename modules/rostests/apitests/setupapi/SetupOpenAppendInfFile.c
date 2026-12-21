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
    CHAR FirstPathA[MAX_PATH];
    HINF Inf;

    GetTempPathW(ARRAYSIZE(Directory), Directory);
    wcscat(Directory, L"lntappendinf");
    CreateDirectoryW(Directory, NULL);
    _snwprintf(MainPath, ARRAYSIZE(MainPath), L"%ls\\main.inf", Directory);
    _snwprintf(FirstPath, ARRAYSIZE(FirstPath), L"%ls\\first.inf", Directory);
    _snwprintf(SecondPath, ARRAYSIZE(SecondPath), L"%ls\\second.inf", Directory);
    _snwprintf(OtherSpelling, ARRAYSIZE(OtherSpelling), L"%ls\\..\\LNTAPPENDINF\\FIRST.INF", Directory);
    WideCharToMultiByte(CP_ACP, 0, FirstPath, -1, FirstPathA, ARRAYSIZE(FirstPathA), NULL, NULL);

    ok(WriteInf(MainPath, MainInf), "%ls was not written, error %lu\n", MainPath, GetLastError());
    ok(WriteInf(FirstPath, AppendedInf), "%ls was not written, error %lu\n", FirstPath, GetLastError());
    ok(WriteInf(SecondPath, AppendedInf), "%ls was not written, error %lu\n", SecondPath, GetLastError());

    Inf = SetupOpenInfFileW(MainPath, NULL, INF_STYLE_WIN4, NULL);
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
    RemoveDirectoryW(Directory);
}
