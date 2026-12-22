/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that the Taskbar page shows and writes the combine levels of the main and the other taskbars
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <ntstatus.h>
#include <strsafe.h>
#include "resource.h"

#define ADVANCED_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced"
#define ANSWER_LIMIT 60000
#define LEVELS 3

typedef struct _SAVED_VALUE
{
    PCWSTR Name;
    BOOL Present;
    DWORD Value;
} SAVED_VALUE;

static SAVED_VALUE Saved[] = { { L"TaskbarGlomLevel" }, { L"MMTaskbarGlomLevel" }, { L"TaskbarGlomming" } };
static WCHAR SettingsPath[MAX_PATH], Titles[2][128], Options[LEVELS][64], Rows[8192];

static VOID
AppendRow(HANDLE Process, const OUTPUT_DEBUG_STRING_INFO *Info)
{
    static const WCHAR Prefix[] = L"SETROWS: ";
    WCHAR Text[1024];
    CHAR Ansi[1024];
    SIZE_T Unit = Info->fUnicode ? sizeof(WCHAR) : sizeof(CHAR), Read = 0;
    SIZE_T Length = min((SIZE_T)Info->nDebugStringLength, ARRAYSIZE(Text) - 1);

    if (!Length ||
        !ReadProcessMemory(Process, Info->lpDebugStringData, Info->fUnicode ? (PVOID)Text : Ansi, Length * Unit, &Read))
    {
        return;
    }
    if (Info->fUnicode)
        Text[Read / sizeof(WCHAR)] = 0;
    else
        Text[MultiByteToWideChar(CP_ACP, 0, Ansi, (int)Read, Text, ARRAYSIZE(Text) - 1)] = 0;
    if (!wcsncmp(Text, Prefix, ARRAYSIZE(Prefix) - 1))
        StringCchCatW(Rows, ARRAYSIZE(Rows), Text + ARRAYSIZE(Prefix) - 1);
}

static DWORD
RunSettings(PCWSTR Arguments, DWORD Flags, PROCESS_INFORMATION *Info)
{
    WCHAR Command[MAX_PATH * 3];
    STARTUPINFOW Startup = { sizeof(Startup) };

    StringCchPrintfW(Command, ARRAYSIZE(Command), L"\"%s\" /selftest %s", SettingsPath, Arguments);
    if (CreateProcessW(SettingsPath, Command, NULL, NULL, FALSE, Flags, NULL, NULL, &Startup, Info))
        return ERROR_SUCCESS;
    return GetLastError();
}

static BOOL
ReadRows(VOID)
{
    PROCESS_INFORMATION Info;
    DEBUG_EVENT Event;
    BOOL Exited = FALSE;
    DWORD Error;

    Rows[0] = 0;
    Error = RunSettings(L"settings-rows taskbar", DEBUG_ONLY_THIS_PROCESS, &Info);
    ok(Error == ERROR_SUCCESS, "Settings did not start: %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return FALSE;
    while (!Exited && WaitForDebugEvent(&Event, ANSWER_LIMIT))
    {
        DWORD Status = DBG_CONTINUE;

        switch (Event.dwDebugEventCode)
        {
            case OUTPUT_DEBUG_STRING_EVENT:
                AppendRow(Info.hProcess, &Event.u.DebugString);
                break;
            case EXCEPTION_DEBUG_EVENT:
                if (Event.u.Exception.ExceptionRecord.ExceptionCode != EXCEPTION_BREAKPOINT)
                    Status = DBG_EXCEPTION_NOT_HANDLED;
                break;
            case CREATE_PROCESS_DEBUG_EVENT:
                if (Event.u.CreateProcessInfo.hFile)
                    CloseHandle(Event.u.CreateProcessInfo.hFile);
                break;
            case LOAD_DLL_DEBUG_EVENT:
                if (Event.u.LoadDll.hFile)
                    CloseHandle(Event.u.LoadDll.hFile);
                break;
            case EXIT_PROCESS_DEBUG_EVENT:
                Exited = TRUE;
                break;
        }
        ContinueDebugEvent(Event.dwProcessId, Event.dwThreadId, Status);
    }
    ok(Exited, "Settings did not list its rows: %lu\n", GetLastError());
    if (!Exited)
        TerminateProcess(Info.hProcess, 1);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    return Exited;
}

static VOID
CheckShown(PCSTR Step, UINT Main, UINT Other)
{
    const UINT Expected[2] = { Main, Other };
    WCHAR Row[256];

    if (!ReadRows())
        return;
    for (UINT i = 0; i < ARRAYSIZE(Expected); i++)
    {
        StringCchPrintfW(Row, ARRAYSIZE(Row), L"| Choice | %s | %s\r\n", Titles[i], Options[Expected[i]]);
        ok(wcsstr(Rows, Row) != NULL, "%s: no row %s in %s\n", Step, wine_dbgstr_w(Row), wine_dbgstr_w(Rows));
    }
}

static VOID
Choose(UINT Title, UINT Level)
{
    WCHAR Arguments[512];
    PROCESS_INFORMATION Info;
    DWORD Error, Code = MAXDWORD, Wait;

    StringCchPrintfW(Arguments, ARRAYSIZE(Arguments), L"settings-choose taskbar \"%s\" \"%s\"", Titles[Title],
                     Options[Level]);
    Error = RunSettings(Arguments, 0, &Info);
    ok(Error == ERROR_SUCCESS, "Settings did not start: %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return;
    Wait = WaitForSingleObject(Info.hProcess, ANSWER_LIMIT);
    if (Wait == WAIT_OBJECT_0)
        GetExitCodeProcess(Info.hProcess, &Code);
    else
        TerminateProcess(Info.hProcess, 1);
    ok(Wait == WAIT_OBJECT_0 && Code == 0, "Choosing %s for %s: wait %lu, exit code %lu\n",
       wine_dbgstr_w(Options[Level]), wine_dbgstr_w(Titles[Title]), Wait, Code);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
}

static VOID
CheckStored(PCSTR Step, PCWSTR Name, DWORD Expected)
{
    DWORD Value = MAXDWORD, Size = sizeof(Value);
    LSTATUS Status;

    Status = RegGetValueW(HKEY_CURRENT_USER, ADVANCED_KEY, Name, RRF_RT_REG_DWORD, NULL, &Value, &Size);
    ok(Status == ERROR_SUCCESS && Value == Expected, "%s: %s is %lu (%ld), expected %lu\n", Step, wine_dbgstr_w(Name),
       Value, Status, Expected);
}

static VOID
Store(PCWSTR Name, BOOL Present, DWORD Value)
{
    LSTATUS Status;

    if (Present)
        Status = RegSetKeyValueW(HKEY_CURRENT_USER, ADVANCED_KEY, Name, REG_DWORD, &Value, sizeof(Value));
    else
        Status = RegDeleteKeyValueW(HKEY_CURRENT_USER, ADVANCED_KEY, Name);
    ok(Status == ERROR_SUCCESS || (!Present && Status == ERROR_FILE_NOT_FOUND), "%s could not be set: %ld\n",
       wine_dbgstr_w(Name), Status);
}

static BOOL
LoadTexts(VOID)
{
    HMODULE Module = LoadLibraryExW(SettingsPath, NULL, LOAD_LIBRARY_AS_DATAFILE);
    BOOL Loaded;

    if (!Module)
        return FALSE;
    Loaded = LoadStringW(Module, IDS_COMBINE_BUTTONS, Titles[0], ARRAYSIZE(Titles[0])) &&
             LoadStringW(Module, IDS_COMBINE_BUTTONS_OTHER, Titles[1], ARRAYSIZE(Titles[1])) &&
             LoadStringW(Module, IDS_COMBINE_ALWAYS, Options[0], ARRAYSIZE(Options[0])) &&
             LoadStringW(Module, IDS_COMBINE_WHEN_FULL, Options[1], ARRAYSIZE(Options[1])) &&
             LoadStringW(Module, IDS_COMBINE_NEVER, Options[2], ARRAYSIZE(Options[2]));
    FreeLibrary(Module);
    return Loaded;
}

START_TEST(TaskbarCombine)
{
    HWND Tray = FindWindowW(L"Shell_TrayWnd", NULL);
    DWORD_PTR Result;
    DWORD Size;
    UINT i;

    GetWindowsDirectoryW(SettingsPath, ARRAYSIZE(SettingsPath));
    StringCchCatW(SettingsPath, ARRAYSIZE(SettingsPath), L"\\ImmersiveControlPanel\\systemsettings.exe");
    if (!LoadTexts())
    {
        ok(0, "Settings has no combine levels: %lu\n", GetLastError());
        return;
    }
    for (i = 0; i < ARRAYSIZE(Saved); i++)
    {
        Size = sizeof(Saved[i].Value);
        Saved[i].Present = RegGetValueW(HKEY_CURRENT_USER, ADVANCED_KEY, Saved[i].Name, RRF_RT_REG_DWORD, NULL,
                                        &Saved[i].Value, &Size) == ERROR_SUCCESS;
        Store(Saved[i].Name, FALSE, 0);
    }

    CheckShown("No value", 0, 0);
    Store(L"TaskbarGlomming", TRUE, 0);
    CheckShown("TaskbarGlomming 0", 2, 2);
    Store(L"TaskbarGlomming", TRUE, 1);
    CheckShown("TaskbarGlomming 1", 0, 0);

    for (i = 0; i < LEVELS; i++)
    {
        const UINT Other = (i + 1) % LEVELS;

        Choose(0, i);
        Choose(1, Other);
        CheckStored("Chosen", L"TaskbarGlomLevel", i);
        CheckStored("Chosen", L"MMTaskbarGlomLevel", Other);
        CheckShown("Chosen", i, Other);
    }

    for (i = 0; i < ARRAYSIZE(Saved); i++)
        Store(Saved[i].Name, Saved[i].Present, Saved[i].Value);
    if (Tray)
    {
        ok(SendMessageTimeoutW(Tray, WM_SETTINGCHANGE, 0, (LPARAM)L"TraySettings", SMTO_ABORTIFHUNG, ANSWER_LIMIT,
                               &Result) != 0, "The taskbar did not take the restored levels: %lu\n", GetLastError());
    }
}
