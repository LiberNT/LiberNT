/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Theme row of Personalization lists the installed KDE global themes
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <ntstatus.h>
#include <libernt/lnttheme.h>

static BOOL
WriteText(PCWSTR Path, PCSTR Text)
{
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD Written = 0;
    BOOL Ok;

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Ok = WriteFile(File, Text, lstrlenA(Text), &Written, NULL) && Written == (DWORD)lstrlenA(Text);
    CloseHandle(File);
    return Ok;
}

static BOOL
InstallFixtureTheme(VOID)
{
    static const PCWSTR Folders[] = { L"", L"\\plasma", L"\\plasma\\look-and-feel",
                                      L"\\plasma\\look-and-feel\\org.lnttest.settings",
                                      L"\\plasma\\look-and-feel\\org.lnttest.settings\\contents" };
    WCHAR Root[MAX_PATH], Path[MAX_PATH];

    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\KDE", Root, _countof(Root));
    for (UINT i = 0; i < _countof(Folders); i++)
    {
        wsprintfW(Path, L"%s%s", Root, Folders[i]);
        CreateDirectoryW(Path, NULL);
    }
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\org.lnttest.settings\\metadata.json", Root);
    if (!WriteText(Path, "{\n \"KPlugin\": { \"Id\": \"org.lnttest.settings\", \"Name\": \"Settings Fixture\" }\n}\n"))
        return FALSE;
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\org.lnttest.settings\\contents\\defaults", Root);
    return WriteText(Path, "[kdeglobals][General]\nColorScheme=None\n");
}

static BOOL
ReadDebugText(HANDLE Process, const OUTPUT_DEBUG_STRING_INFO *Info, PWSTR Text, DWORD Count)
{
    SIZE_T Read = 0;
    DWORD Length = min(Info->nDebugStringLength, Count - 1);

    Text[0] = 0;
    if (Info->fUnicode)
    {
        if (!ReadProcessMemory(Process, Info->lpDebugStringData, Text, Length * sizeof(WCHAR), &Read))
            return FALSE;
        Text[Read / sizeof(WCHAR)] = 0;
    }
    else
    {
        CHAR Ansi[1024];

        Length = min(Length, (DWORD)sizeof(Ansi) - 1);
        if (!ReadProcessMemory(Process, Info->lpDebugStringData, Ansi, Length, &Read))
            return FALSE;
        Ansi[Read] = 0;
        MultiByteToWideChar(CP_ACP, 0, Ansi, -1, Text, Count);
    }
    return TRUE;
}

static DWORD
ChooseTheme(PCWSTR Option)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH * 2];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    DWORD Code = MAXDWORD;

    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    wsprintfW(Command, L"\"%s\" /selftest settings-choose personalization Theme \"%s\"", Path, Option);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
        return GetLastError();
    WaitForSingleObject(Info.hProcess, INFINITE);
    GetExitCodeProcess(Info.hProcess, &Code);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    return Code;
}

static BOOL
ReadThemeActive(WCHAR *Value, DWORD Length)
{
    DWORD Size = Length * sizeof(WCHAR);

    Value[0] = 0;
    return RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\ThemeManager",
                        L"ThemeActive", RRF_RT_REG_SZ, NULL, Value, &Size) == ERROR_SUCCESS;
}

START_TEST(ThemeChoice)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH * 2], Text[1024], Previous[MAX_PATH] = L"", Seen[1024] = L"";
    DWORD PreviousSize = sizeof(Previous);
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    DEBUG_EVENT Event;
    BOOL HadPrevious, Exited = FALSE, Found = FALSE;
    HKEY Key;

    ok(InstallFixtureTheme(), "The fixture global theme could not be installed\n");
    if (RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL) != ERROR_SUCCESS)
    {
        ok(0, "The theme key could not be created\n");
        return;
    }
    HadPrevious = RegQueryValueExW(Key, LNT_THEME_VALUE_GLOBAL, NULL, NULL, (LPBYTE)Previous, &PreviousSize) ==
                  ERROR_SUCCESS;
    RegSetValueExW(Key, LNT_THEME_VALUE_GLOBAL, 0, REG_SZ, (const BYTE *)L"org.lnttest.settings",
                   sizeof(L"org.lnttest.settings"));

    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    wsprintfW(Command, L"\"%s\" /selftest settings-dump", Path);
    if (CreateProcessW(Path, Command, NULL, NULL, FALSE, DEBUG_ONLY_THIS_PROCESS, NULL, NULL, &Startup, &Info))
    {
        while (!Exited && WaitForDebugEvent(&Event, INFINITE))
        {
            DWORD Status = DBG_CONTINUE;

            if (Event.dwDebugEventCode == OUTPUT_DEBUG_STRING_EVENT && Event.dwProcessId == Info.dwProcessId &&
                ReadDebugText(Info.hProcess, &Event.u.DebugString, Text, _countof(Text)) &&
                !wcsncmp(Text, L"SETDUMP: ", 9) && wcsstr(Text, L" | Theme | "))
            {
                lstrcpynW(Seen, Text, _countof(Seen));
                if (wcsstr(Text, L" | Theme | Settings Fixture"))
                    Found = TRUE;
            }
            else if (Event.dwDebugEventCode == EXCEPTION_DEBUG_EVENT &&
                     Event.u.Exception.ExceptionRecord.ExceptionCode != EXCEPTION_BREAKPOINT)
                Status = DBG_EXCEPTION_NOT_HANDLED;
            else if (Event.dwDebugEventCode == EXIT_PROCESS_DEBUG_EVENT && Event.dwProcessId == Info.dwProcessId)
                Exited = TRUE;
            if (Event.dwDebugEventCode == CREATE_PROCESS_DEBUG_EVENT && Event.u.CreateProcessInfo.hFile)
                CloseHandle(Event.u.CreateProcessInfo.hFile);
            if (Event.dwDebugEventCode == LOAD_DLL_DEBUG_EVENT && Event.u.LoadDll.hFile)
                CloseHandle(Event.u.LoadDll.hFile);
            ContinueDebugEvent(Event.dwProcessId, Event.dwThreadId, Status);
        }
        CloseHandle(Info.hThread);
        CloseHandle(Info.hProcess);
    }
    else
        ok(0, "systemsettings.exe did not start: %lu\n", GetLastError());
    ok(Found, "The Theme row does not show the installed global theme, it reads '%ls'\n", Seen);

    RegDeleteValueW(Key, LNT_THEME_VALUE_GLOBAL);
    ok(ChooseTheme(L"Settings Fixture") == 0, "Picking the installed global theme failed\n");
    PreviousSize = sizeof(Text);
    Text[0] = 0;
    ok(RegQueryValueExW(Key, LNT_THEME_VALUE_GLOBAL, NULL, NULL, (LPBYTE)Text, &PreviousSize) == ERROR_SUCCESS &&
           !lstrcmpW(Text, L"org.lnttest.settings"),
       "Picking the global theme recorded '%ls'\n", Text);
    ok(ChooseTheme(L"LiberNT") == 0, "Picking the LiberNT theme failed\n");
    PreviousSize = sizeof(Text);
    ok(RegQueryValueExW(Key, LNT_THEME_VALUE_GLOBAL, NULL, NULL, (LPBYTE)Text, &PreviousSize) == ERROR_FILE_NOT_FOUND,
       "The global theme is still selected after picking the LiberNT theme\n");

    ok(ChooseTheme(L"Classic") == 0, "Picking the Classic theme failed\n");
    ok(ReadThemeActive(Text, _countof(Text)) && !lstrcmpW(Text, L"0"),
       "Picking the Classic theme left ThemeActive '%ls'\n", Text);
    ok(ChooseTheme(L"LiberNT") == 0, "Picking the LiberNT theme after Classic failed\n");
    ok(ReadThemeActive(Text, _countof(Text)) && !lstrcmpW(Text, L"1"),
       "Picking the LiberNT theme after Classic left ThemeActive '%ls'\n", Text);

    if (HadPrevious)
        RegSetValueExW(Key, LNT_THEME_VALUE_GLOBAL, 0, REG_SZ, (const BYTE *)Previous,
                       (lstrlenW(Previous) + 1) * sizeof(WCHAR));
    else
        RegDeleteValueW(Key, LNT_THEME_VALUE_GLOBAL);
    RegCloseKey(Key);
}
