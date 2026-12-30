/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the shell settings a user has before changing any
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "shelltest.h"
#include <strsafe.h>

static const WCHAR ExplorerKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer";

static VOID
TestDefaults(VOID)
{
    SHELLSTATE ss;
    SHELLFLAGSTATE Flags;

    ZeroMemory(&ss, sizeof(ss));
    SHGetSetSettings(&ss, SSF_NOCONFIRMRECYCLE, FALSE);
    ok(ss.fNoConfirmRecycle, "fNoConfirmRecycle %d\n", (int)ss.fNoConfirmRecycle);

    ZeroMemory(&Flags, sizeof(Flags));
    SHGetSettings(&Flags, SSF_NOCONFIRMRECYCLE);
    ok(Flags.fNoConfirmRecycle, "SHGetSettings fNoConfirmRecycle %d\n", (int)Flags.fNoConfirmRecycle);
}

START_TEST(ShellStateDefaults)
{
    char **argv;
    int argc = winetest_get_mainargs(&argv);
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo;
    WCHAR Self[MAX_PATH], CommandLine[MAX_PATH + 64];
    BYTE Saved[256];
    DWORD SavedSize = sizeof(Saved), Type = 0;
    HKEY Key;
    LONG Error;
    BOOL HadValue;

    if (argc >= 3 && !strcmp(argv[2], "child"))
    {
        TestDefaults();
        return;
    }

    Error = RegOpenKeyExW(HKEY_CURRENT_USER, ExplorerKey, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &Key);
    ok_long(Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
        return;

    HadValue = RegQueryValueExW(Key, L"ShellState", NULL, &Type, Saved, &SavedSize) == ERROR_SUCCESS;
    if (HadValue)
        RegDeleteValueW(Key, L"ShellState");

    GetModuleFileNameW(NULL, Self, _countof(Self));
    StringCchPrintfW(CommandLine, _countof(CommandLine), L"\"%s\" ShellStateDefaults child", Self);
    if (CreateProcessW(Self, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &StartupInfo, &ProcessInfo))
    {
        winetest_wait_child_process(ProcessInfo.hProcess);
        CloseHandle(ProcessInfo.hProcess);
        CloseHandle(ProcessInfo.hThread);
    }
    else
    {
        ok(FALSE, "CreateProcessW failed with %lu\n", GetLastError());
    }

    if (HadValue)
        RegSetValueExW(Key, L"ShellState", 0, Type, Saved, SavedSize);
    else
        RegDeleteValueW(Key, L"ShellState");
    RegCloseKey(Key);
}
