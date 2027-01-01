/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Install color profiles whose file does not exist and has a long name
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <wingdi.h>
#include <winuser.h>
#include <icm.h>

static const UINT Lengths[] = { 8, 200, 219, 220, 230, 255, 259, 260, 300, 1000, 30000 };

static void Install(UINT Length)
{
    static WCHAR Name[32768];
    WCHAR Directory[MAX_PATH];
    DWORD Error, Expected, Size = sizeof(Directory);
    UINT Index, Start;
    BOOL Result;

    ok(GetColorDirectoryW(NULL, Directory, &Size), "GetColorDirectoryW failed with %lu\n", GetLastError());
    Expected = wcslen(Directory) + 1 + Length < MAX_PATH ? ERROR_PATH_NOT_FOUND : ERROR_INSUFFICIENT_BUFFER;
    wcscpy(Name, L"C:\\no such directory\\");
    Start = wcslen(Name);
    for (Index = 0; Index < Length; Index++)
        Name[Start + Index] = L'a';
    SetLastError(0xdeadbeef);
    Result = InstallColorProfileW(NULL, Name);
    Error = GetLastError();
    trace("Name of %u characters: result %d, error %lu\n", Length, Result, Error);
    ok(!Result, "Name of %u characters: installed\n", Length);
    ok(Error == Expected, "Name of %u characters: error %lu, expected %lu\n", Length, Error, Expected);
}

START_TEST(InstallProfileName)
{
    char Path[MAX_PATH], CommandLine[MAX_PATH + 64], **Arguments;
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    UINT Index;

    if (winetest_get_mainargs(&Arguments) >= 3)
    {
        Install(Lengths[atoi(Arguments[2])]);
        return;
    }
    GetModuleFileNameA(NULL, Path, _countof(Path));
    for (Index = 0; Index < _countof(Lengths); Index++)
    {
        sprintf(CommandLine, "\"%s\" InstallProfileName %u", Path, Index);
        ok(CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process),
           "Case %u: CreateProcessA failed with %lu\n", Index, GetLastError());
        winetest_wait_child_process(Process.hProcess);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
}
