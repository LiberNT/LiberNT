/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Application compatibility functions without a file or an output
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <wine/test.h>

#define UNTOUCHED ((PVOID)(ULONG_PTR)0x5555)

typedef BOOL (WINAPI *GET_FILE_ATTRIBUTES)(LPCWSTR, PVOID *, LPDWORD);
typedef BOOL (WINAPI *FREE_FILE_ATTRIBUTES)(PVOID);
typedef BOOL (WINAPI *GET_MATCHING_EXE)(PVOID, LPCWSTR, LPCWSTR, LPCWSTR, DWORD, PVOID);

START_TEST(MissingArguments)
{
    HMODULE Library = LoadLibraryW(L"apphelp.dll");
    GET_FILE_ATTRIBUTES GetAttributes = (GET_FILE_ATTRIBUTES)GetProcAddress(Library, "SdbGetFileAttributes");
    FREE_FILE_ATTRIBUTES FreeAttributes = (FREE_FILE_ATTRIBUTES)GetProcAddress(Library, "SdbFreeFileAttributes");
    GET_MATCHING_EXE GetMatchingExe = (GET_MATCHING_EXE)GetProcAddress(Library, "SdbGetMatchingExe");
    static ULONG64 Result[1024];
    WCHAR Path[MAX_PATH];
    PVOID Attributes;
    DWORD Count;

    if (!GetAttributes || !FreeAttributes || !GetMatchingExe)
    {
        skip("The functions are missing\n");
        return;
    }
    GetModuleFileNameW(NULL, Path, _countof(Path));

    Attributes = UNTOUCHED;
    Count = 0;
    ok_int(GetAttributes(Path, &Attributes, &Count), TRUE);
    ok(Attributes != NULL && Attributes != UNTOUCHED, "Attributes %p\n", Attributes);
    ok(Count != 0, "No attributes\n");
    ok_int(FreeAttributes(Attributes), TRUE);

    Attributes = UNTOUCHED;
    Count = 0x5555;
    ok_int(GetAttributes(L"C:\\missing directory\\missing.exe", &Attributes, &Count), FALSE);
    ok_ptr(Attributes, NULL);
    ok_int(Count, 0);

    ok_int(GetAttributes(Path, NULL, &Count), FALSE);
    ok_int(GetAttributes(Path, &Attributes, NULL), FALSE);
    ok_int(FreeAttributes(NULL), TRUE);

    ok_int(GetMatchingExe(NULL, NULL, NULL, NULL, 0, Result), FALSE);
}
