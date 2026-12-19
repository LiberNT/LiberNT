/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test DeleteProfileW on a profile whose folder tree is deeper than MAX_PATH
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <userenv.h>
#include <strsafe.h>

#define CHILD_DONE 0x100
#define CHILD_FAILED 0x01
#define CHILD_FOLDER_LEFT 0x02
#define CHILD_KEY_LEFT 0x04
#define PROFILE_SID L"S-1-5-21-1000-2000-3000-4242"
#define PROFILE_KEY L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\ProfileList\\" PROFILE_SID

static WCHAR Root[MAX_PATH];

static
BOOL
MakeTree(VOID)
{
    WCHAR Path[1024], Name[256];
    HANDLE File;
    ULONG i, j;

    GetTempPathW(ARRAYSIZE(Root), Root);
    StringCchCatW(Root, ARRAYSIZE(Root), L"deepprofile");
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"\\\\?\\%s", Root);
    if (!CreateDirectoryW(Path, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
        return FALSE;
    for (i = 0; i < 2; i++)
    {
        for (j = 0; j < 200; j++)
            Name[j] = (WCHAR)(L'a' + i);
        Name[200] = 0;
        StringCchCatW(Path, ARRAYSIZE(Path), L"\\");
        StringCchCatW(Path, ARRAYSIZE(Path), Name);
        if (!CreateDirectoryW(Path, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
            return FALSE;
    }
    StringCchCatW(Path, ARRAYSIZE(Path), L"\\file.txt");
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    CloseHandle(File);
    return TRUE;
}

static
DWORD
Child(VOID)
{
    HKEY Key;
    BOOL Ret;
    DWORD Error, Exists, KeyLeft;
    WCHAR Long[MAX_PATH + 8];

    if (!MakeTree())
        return 0x200;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, PROFILE_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL))
        return 0x400;
    RegSetValueExW(Key, L"ProfileImagePath", 0, REG_EXPAND_SZ, (const BYTE *)Root, (DWORD)(wcslen(Root) + 1) * sizeof(WCHAR));
    RegCloseKey(Key);

    SetLastError(0xdeadbeef);
    Ret = DeleteProfileW(PROFILE_SID, NULL, NULL);
    Error = GetLastError();
    StringCchPrintfW(Long, ARRAYSIZE(Long), L"\\\\?\\%s", Root);
    Exists = GetFileAttributesW(Long) != INVALID_FILE_ATTRIBUTES;
    KeyLeft = !RegOpenKeyExW(HKEY_LOCAL_MACHINE, PROFILE_KEY, 0, KEY_QUERY_VALUE, &Key);
    if (KeyLeft)
        RegCloseKey(Key);
    printf("child: ret %d error %lu folder %lu key %lu\n", Ret, Ret ? 0 : Error, Exists, KeyLeft);
    fflush(stdout);
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, PROFILE_KEY);
    return CHILD_DONE | (Ret ? 0 : CHILD_FAILED) | (Exists ? CHILD_FOLDER_LEFT : 0) | (KeyLeft ? CHILD_KEY_LEFT : 0);
}

START_TEST(DeleteProfileDeep)
{
    WCHAR Self[MAX_PATH], Command[MAX_PATH + 64];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    DWORD Code = MAXDWORD;
    char **Argv;

    if (winetest_get_mainargs(&Argv) >= 3 && !strcmp(Argv[2], "child"))
        ExitProcess(Child());

    GetModuleFileNameW(NULL, Self, ARRAYSIZE(Self));
    StringCchPrintfW(Command, ARRAYSIZE(Command), L"\"%s\" DeleteProfileDeep child", Self);
    if (!CreateProcessW(Self, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        skip("CreateProcessW failed %lu\n", GetLastError());
        return;
    }
    WaitForSingleObject(Process.hProcess, 60000);
    GetExitCodeProcess(Process.hProcess, &Code);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    ok(Code >= CHILD_DONE && Code < 2 * CHILD_DONE, "child exited with 0x%lx\n", Code);
    if (Code < CHILD_DONE || Code >= 2 * CHILD_DONE)
        return;
    ok(!(Code & CHILD_FAILED), "DeleteProfileW failed\n");
    ok(!(Code & CHILD_FOLDER_LEFT), "the profile folder is still there\n");
    ok(!(Code & CHILD_KEY_LEFT), "the ProfileList key is still there\n");
}
