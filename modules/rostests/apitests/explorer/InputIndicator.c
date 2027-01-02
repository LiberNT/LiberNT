/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the shell itself provides the input indicator
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wingdi.h>
#include <winreg.h>
#include <winuser.h>
#include <tlhelp32.h>
#include <strsafe.h>

static BOOL
FindEntry(DWORD Flags, DWORD ProcessId, PCWSTR Name)
{
    PROCESSENTRY32W Process = { sizeof(Process) };
    MODULEENTRY32W Module = { sizeof(Module) };
    BOOL Found = FALSE, More;

    HANDLE Snapshot = CreateToolhelp32Snapshot(Flags, ProcessId);
    ok(Snapshot != INVALID_HANDLE_VALUE, "CreateToolhelp32Snapshot failed: %lu\n", GetLastError());
    if (Snapshot == INVALID_HANDLE_VALUE)
        return FALSE;

    if (Flags == TH32CS_SNAPPROCESS)
    {
        for (More = Process32FirstW(Snapshot, &Process); More && !Found; More = Process32NextW(Snapshot, &Process))
            Found = !_wcsicmp(Process.szExeFile, Name);
    }
    else
    {
        for (More = Module32FirstW(Snapshot, &Module); More && !Found; More = Module32NextW(Snapshot, &Module))
            Found = !_wcsicmp(Module.szModule, Name);
    }
    CloseHandle(Snapshot);
    return Found;
}

START_TEST(InputIndicator)
{
    WCHAR Path[MAX_PATH];
    DWORD ShellId = 0, IndicatorId = 0;

    HWND Tray = FindWindowW(L"Shell_TrayWnd", NULL);
    if (!Tray)
    {
        skip("There is no taskbar\n");
        return;
    }
    GetWindowThreadProcessId(Tray, &ShellId);
    ok(FindEntry(TH32CS_SNAPMODULE, ShellId, L"InputSwitch.dll"), "The shell has not loaded InputSwitch.dll\n");

    HWND Indicator = FindWindowW(L"Indicator", NULL);
    ok(Indicator || !is_reactos(), "The shell has not started the indicator\n");
    GetWindowThreadProcessId(Indicator, &IndicatorId);
    ok(!Indicator || IndicatorId == ShellId, "Process %lu owns the indicator, not %lu\n", IndicatorId, ShellId);

    ok(!FindEntry(TH32CS_SNAPPROCESS, 0, L"kbswitch.exe"), "kbswitch.exe is running\n");
    GetSystemDirectoryW(Path, _countof(Path));
    StringCchCatW(Path, _countof(Path), L"\\kbswitch.exe");
    ok(GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES, "%ls exists\n", Path);
    LSTATUS Error = RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                                 L"kbswitch.exe", RRF_RT_ANY, NULL, NULL, NULL);
    ok(Error == ERROR_FILE_NOT_FOUND, "Reading the Run value returned %ld\n", Error);
}
