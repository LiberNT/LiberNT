/*
 * PROJECT:     LiberNT one-time startup programs
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Run the programs registered to start once
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "runonce.h"

#define RUNONCE_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\RunOnce"
#define RUNONCEEX_KEY RUNONCE_KEY L"Ex"
#define SETUP_KEY RUNONCE_KEY L"\\Setup"

typedef struct _RUN_ENTRY
{
    PWSTR Name;
    PWSTR Command;
} RUN_ENTRY, *PRUN_ENTRY;

static VOID
RunProgram(PWSTR Command, WORD Show)
{
    PROCESS_INFORMATION Process;
    STARTUPINFOW Startup = { sizeof(Startup) };

    Startup.dwFlags = STARTF_USESHOWWINDOW;
    Startup.wShowWindow = Show;
    if (!CreateProcessW(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
        return;

    WaitForSingleObject(Process.hProcess, INFINITE);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

static PWSTR
ExpandCommand(PCWSTR Command)
{
    DWORD Size = ExpandEnvironmentStringsW(Command, NULL, 0);
    PWSTR Expanded = Size ? HeapAlloc(GetProcessHeap(), 0, Size * sizeof(WCHAR)) : NULL;
    DWORD Length;

    if (!Expanded)
        return NULL;

    Length = ExpandEnvironmentStringsW(Command, Expanded, Size);
    if (!Length || Length > Size)
    {
        HeapFree(GetProcessHeap(), 0, Expanded);
        return NULL;
    }
    return Expanded;
}

static BOOL
ReadEntry(HKEY Key, DWORD Index, DWORD NameSize, DWORD DataSize, PRUN_ENTRY Entry)
{
    DWORD Type = REG_NONE;
    PWSTR Expanded;

    Entry->Name = HeapAlloc(GetProcessHeap(), 0, NameSize * sizeof(WCHAR));
    Entry->Command = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, DataSize + sizeof(WCHAR));
    if (Entry->Name && Entry->Command &&
        RegEnumValueW(Key, Index, Entry->Name, &NameSize, NULL, &Type, (PBYTE)Entry->Command, &DataSize) ==
            ERROR_SUCCESS &&
        (Type == REG_SZ || Type == REG_EXPAND_SZ) && (!GetSystemMetrics(SM_CLEANBOOT) || Entry->Name[0] == L'*'))
    {
        if (Type == REG_SZ)
            return TRUE;

        Expanded = ExpandCommand(Entry->Command);
        if (Expanded)
        {
            HeapFree(GetProcessHeap(), 0, Entry->Command);
            Entry->Command = Expanded;
            return TRUE;
        }
    }

    if (Entry->Name)
        HeapFree(GetProcessHeap(), 0, Entry->Name);
    if (Entry->Command)
        HeapFree(GetProcessHeap(), 0, Entry->Command);
    return FALSE;
}

static DWORD
ReadEntries(HKEY Key, PRUN_ENTRY *Entries)
{
    DWORD Values, NameLength, DataSize, Index, Count = 0;

    *Entries = NULL;
    if (RegQueryInfoKeyW(Key, NULL, NULL, NULL, NULL, NULL, NULL, &Values, &NameLength, &DataSize, NULL, NULL) !=
            ERROR_SUCCESS ||
        !Values)
    {
        return 0;
    }

    *Entries = HeapAlloc(GetProcessHeap(), 0, Values * sizeof(**Entries));
    if (!*Entries)
        return 0;

    for (Index = 0; Index < Values; Index++)
    {
        if (ReadEntry(Key, Index, NameLength + 1, DataSize, &(*Entries)[Count]))
            Count++;
    }
    return Count;
}

/* An entry is deleted before it runs, so that it cannot run twice. One marked with ! stays until it has ended. */
static VOID
RunEntries(HKEY Key, PRUN_ENTRY Entries, DWORD Count)
{
    DWORD Index;

    for (Index = 0; Index < Count; Index++)
    {
        PRUN_ENTRY Entry = &Entries[Index];
        BOOL DeleteLast = Entry->Name[0] == L'!';

        if (DeleteLast || RegDeleteValueW(Key, Entry->Name) == ERROR_SUCCESS)
            RunProgram(Entry->Command, SW_SHOW);
        if (DeleteLast)
            RegDeleteValueW(Key, Entry->Name);

        HeapFree(GetProcessHeap(), 0, Entry->Name);
        HeapFree(GetProcessHeap(), 0, Entry->Command);
    }
    if (Entries)
        HeapFree(GetProcessHeap(), 0, Entries);
}

static VOID
RunMachineEntries(VOID)
{
    PRUN_ENTRY Entries;
    DWORD Count;
    HKEY Key;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, RUNONCE_KEY, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &Key) != ERROR_SUCCESS)
        return;

    Count = ReadEntries(Key, &Entries);
    RunEntries(Key, Entries, Count);
    RegCloseKey(Key);
}

static VOID
RunMachineEntries32(VOID)
{
    WCHAR Directory[MAX_PATH], Command[MAX_PATH + 32];
    DWORD Values = 0;
    UINT Length;
    HKEY Key;

    Length = GetSystemWow64DirectoryW(Directory, _countof(Directory));
    if (!Length || Length >= _countof(Directory) ||
        RegOpenKeyExW(HKEY_LOCAL_MACHINE, RUNONCE_KEY, 0, KEY_QUERY_VALUE | KEY_WOW64_32KEY, &Key) != ERROR_SUCCESS)
    {
        return;
    }

    RegQueryInfoKeyW(Key, NULL, NULL, NULL, NULL, NULL, NULL, &Values, NULL, NULL, NULL, NULL);
    RegCloseKey(Key);
    if (Values && SUCCEEDED(StringCchPrintfW(Command, _countof(Command), L"\"%s\\runonce.exe\" /RunOnce6432", Directory)))
        RunProgram(Command, SW_SHOW);
}

/* TODO: The 32-bit RunOnceEx entries are not run */
static VOID
RunMachineSections(VOID)
{
    WCHAR Command[] = L"rundll32.exe iernonce.dll RunOnceExProcess";
    DWORD Sections = 0;
    HKEY Key;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, RUNONCEEX_KEY, 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return;

    RegQueryInfoKeyW(Key, NULL, NULL, NULL, &Sections, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    RegCloseKey(Key);
    if (Sections)
        RunProgram(Command, SW_MINIMIZE);
}

static VOID
RunAtLogon(VOID)
{
    if (!GetSystemMetrics(SM_CLEANBOOT))
        RunMachineSections();

    if (!SHRestricted(REST_NOLOCALMACHINERUNONCE))
    {
        RunMachineEntries();
        RunMachineEntries32();
    }
}

static DWORD WINAPI
SetupThread(PVOID Parameter)
{
    HWND Dialog = Parameter;
    PRUN_ENTRY Entries;
    DWORD Index, Count;
    HKEY Key;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, SETUP_KEY, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &Key) == ERROR_SUCCESS)
    {
        Count = ReadEntries(Key, &Entries);
        for (Index = 0; Index < Count; Index++)
            SendDlgItemMessageW(Dialog, IDC_COMP_LIST, LB_ADDSTRING, 0, (LPARAM)Entries[Index].Command);
        RunEntries(Key, Entries, Count);
        RegCloseKey(Key);
        RegDeleteKeyW(HKEY_LOCAL_MACHINE, SETUP_KEY);
    }
    PostMessageW(Dialog, WM_CLOSE, 0, 0);
    return 0;
}

static INT_PTR CALLBACK
SetupDialogProc(HWND Dialog, UINT Message, WPARAM wParam, LPARAM lParam)
{
    HANDLE Thread;

    switch (Message)
    {
        case WM_INITDIALOG:
            Thread = CreateThread(NULL, 0, SetupThread, Dialog, 0, NULL);
            if (Thread)
                CloseHandle(Thread);
            else
                EndDialog(Dialog, 0);
            return TRUE;

        case WM_CLOSE:
            EndDialog(Dialog, 0);
            return TRUE;
    }
    return FALSE;
}

INT WINAPI
wWinMain(HINSTANCE Instance, HINSTANCE Previous, PWSTR CommandLine, INT Show)
{
    PCWSTR Switch = CommandLine;
    BOOL RunNow = FALSE;

    while ((Switch = wcspbrk(Switch, L"-/")))
    {
        Switch++;
        if (!lstrcmpiW(Switch, L"Explorer"))
        {
            RunAtLogon();
            return 1;
        }
        if (!lstrcmpiW(Switch, L"RunOnce6432") || *Switch == L'r')
            RunNow = TRUE;
    }

    if (RunNow)
    {
        RunMachineEntries();
        return 1;
    }

    DialogBoxW(Instance, MAKEINTRESOURCEW(IDD_RUNONCE_DLG), NULL, SetupDialogProc);
    return 0;
}
