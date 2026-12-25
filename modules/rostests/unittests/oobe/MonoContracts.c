/*
 * PROJECT:     LiberNT Setup unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Setup adds the Windows Runtime contracts to the Wine Mono it installs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#include "libernt.h"
#include "oobe.h"

static const PCWSTR Built[] =
{
    L"System.Runtime.WindowsRuntime.dll",
    L"Windows.Foundation.FoundationContract.dll",
    L"Windows.Foundation.UniversalApiContract.dll",
};

static VOID
CheckContractsAreNamed(VOID)
{
    POOBE_APP Apps;
    ULONG Count, i, Found = 0;

    Count = LoadOobeApps(&Apps, TRUE);
    for (i = 0; i < Count; i++)
    {
        if (wcsncmp(Apps[i].Section, L"WineMono.", 9) != 0)
            continue;
        Found++;
        ok_wstr(Apps[i].Contracts, L"winrt");
    }
    if (!Found)
        skip("Wine Mono is not offered here\n");
    if (Count)
        HeapFree(ProcessHeap, 0, Apps);
}

START_TEST(MonoContracts)
{
    WCHAR Library[MAX_PATH], Compiler[MAX_PATH], Sources[MAX_PATH], Output[MAX_PATH], Path[MAX_PATH];
    DWORD Error;
    ULONG i;

    ProcessHeap = GetProcessHeap();
    CheckContractsAreNamed();

    GetSystemWindowsDirectoryW(Library, ARRAYSIZE(Library));
    StringCchCatW(Library, ARRAYSIZE(Library), L"\\mono\\mono-2.0\\lib\\mono\\4.5");
    StringCchPrintfW(Compiler, ARRAYSIZE(Compiler), L"%s\\mcs.exe", Library);
    GetSystemDirectoryW(Sources, ARRAYSIZE(Sources));
    StringCchCatW(Sources, ARRAYSIZE(Sources), L"\\oobe\\winrt");
    if (GetFileAttributesW(Compiler) == INVALID_FILE_ATTRIBUTES || GetFileAttributesW(Sources) == INVALID_FILE_ATTRIBUTES)
    {
        skip("Wine Mono or the contract sources are not installed\n");
        return;
    }

    GetTempPathW(ARRAYSIZE(Path), Path);
    GetTempFileNameW(Path, L"wmc", 0, Output);
    DeleteFileW(Output);
    ok(CreateDirectoryW(Output, NULL), "CreateDirectoryW failed, error %lu\n", GetLastError());

    Error = BuildMonoContracts(Library, Sources, Output);
    ok(Error == ERROR_SUCCESS, "BuildMonoContracts failed: %lu\n", Error);
    for (i = 0; i < ARRAYSIZE(Built); i++)
    {
        StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s", Output, Built[i]);
        ok(GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES, "%S was not built\n", Built[i]);
        DeleteFileW(Path);
    }
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\ecma.pub", Output);
    ok(GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES, "The key file was left behind\n");

    Error = BuildMonoContracts(Library, Output, Output);
    ok(Error == ERROR_INSTALL_FAILURE, "BuildMonoContracts without sources returned %lu\n", Error);
    for (i = 0; i < ARRAYSIZE(Built); i++)
    {
        StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s", Output, Built[i]);
        ok(GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES, "%S was built without sources\n", Built[i]);
    }
    ok(RemoveDirectoryW(Output), "RemoveDirectoryW failed, error %lu\n", GetLastError());
}
