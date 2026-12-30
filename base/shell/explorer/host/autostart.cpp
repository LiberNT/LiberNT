/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Starts the programs of the Run keys, the Startup folders and the RunOnce keys at logon
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define CURRENT_VERSION_KEY L"Software\\Microsoft\\Windows\\CurrentVersion"
#define RUN_KEY CURRENT_VERSION_KEY L"\\Run"
#define RUNONCE_KEY CURRENT_VERSION_KEY L"\\RunOnce"
#define RUNONCEEX_KEY CURRENT_VERSION_KEY L"\\RunOnceEx"
#define EXPLORER_KEY CURRENT_VERSION_KEY L"\\Explorer"
#define APPROVED_RUN_KEY EXPLORER_KEY L"\\StartupApproved\\Run"
#define APPROVED_FOLDER_KEY EXPLORER_KEY L"\\StartupApproved\\StartupFolder"

#define MAX_COMMAND 2048

struct AUTOSTART_ENTRY
{
    WCHAR Name[MAX_PATH];
    WCHAR Command[MAX_COMMAND];
};

static BOOL
ClaimSessionFlag(LPCWSTR Name)
{
    DWORD Disposition = 0;
    HKEY Session, Key;
    LSTATUS Status;

    if (FAILED(SHCreateSessionKey(KEY_WRITE, &Session)))
        return TRUE;
    Status = RegCreateKeyExW(Session, Name, 0, NULL, REG_OPTION_VOLATILE, KEY_WRITE, NULL, &Key, &Disposition);
    RegCloseKey(Session);
    if (Status != ERROR_SUCCESS)
        return TRUE;
    RegCloseKey(Key);
    return Disposition == REG_CREATED_NEW_KEY;
}

static BOOL
IsDisabled(HKEY Root, LPCWSTR ApprovedKey, LPCWSTR Name)
{
    BYTE Data[32];
    DWORD Size = sizeof(Data);

    if (RegGetValueW(Root, ApprovedKey, Name, RRF_RT_REG_BINARY, NULL, Data, &Size) != ERROR_SUCCESS || Size < 1)
        return FALSE;
    return (Data[0] & 1) != 0;
}

static BOOL
StartCommand(LPWSTR CommandLine, LPCWSTR Directory, HANDLE *Process)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;

    if (!CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, NORMAL_PRIORITY_CLASS, NULL, Directory, &Startup, &Info))
        return FALSE;
    CloseHandle(Info.hThread);
    if (Process)
        *Process = Info.hProcess;
    else
        CloseHandle(Info.hProcess);
    return TRUE;
}

static HDPA
ReadEntries(HKEY Key)
{
    AUTOSTART_ENTRY *Entry = NULL;
    DWORD Index, NameLength, Size, Type;
    WCHAR Data[MAX_COMMAND];
    LSTATUS Status;
    HDPA Entries;

    Entries = DPA_Create(8);
    if (!Entries)
        return NULL;
    for (Index = 0;; Index++)
    {
        if (!Entry)
            Entry = (AUTOSTART_ENTRY *)HeapAlloc(hProcessHeap, 0, sizeof(*Entry));
        if (!Entry)
            break;
        NameLength = _countof(Entry->Name);
        Size = sizeof(Data) - sizeof(WCHAR);
        Status = RegEnumValueW(Key, Index, Entry->Name, &NameLength, NULL, &Type, (LPBYTE)Data, &Size);
        if (Status == ERROR_NO_MORE_ITEMS)
            break;
        if (Status != ERROR_SUCCESS || (Type != REG_SZ && Type != REG_EXPAND_SZ))
            continue;
        ASSERT(Size <= sizeof(Data) - sizeof(WCHAR));
        Data[Size / sizeof(WCHAR)] = UNICODE_NULL;
        if (Type == REG_EXPAND_SZ)
        {
            Size = ExpandEnvironmentStringsW(Data, Entry->Command, _countof(Entry->Command));
            if (Size == 0 || Size > _countof(Entry->Command))
                continue;
        }
        else if (FAILED(StringCchCopyW(Entry->Command, _countof(Entry->Command), Data)))
        {
            continue;
        }
        if (!Entry->Command[0])
            continue;
        if (DPA_AppendPtr(Entries, Entry) == -1)
            break;
        Entry = NULL;
    }
    if (Entry)
        HeapFree(hProcessHeap, 0, Entry);
    return Entries;
}

static int CALLBACK
FreeEntry(PVOID Item, PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    HeapFree(hProcessHeap, 0, Item);
    return TRUE;
}

static VOID
RunList(HKEY Root, REGSAM View, BOOL Approved)
{
    AUTOSTART_ENTRY *Entry;
    HDPA Entries;
    HKEY Key;
    INT Index;

    if (RegOpenKeyExW(Root, RUN_KEY, 0, KEY_QUERY_VALUE | View, &Key) != ERROR_SUCCESS)
        return;
    Entries = ReadEntries(Key);
    RegCloseKey(Key);
    if (!Entries)
        return;
    for (Index = 0; Index < DPA_GetPtrCount(Entries); Index++)
    {
        Entry = (AUTOSTART_ENTRY *)DPA_FastGetPtr(Entries, Index);
        if (Approved && IsDisabled(Root, APPROVED_RUN_KEY, Entry->Name))
            continue;
        StartCommand(Entry->Command, NULL, NULL);
    }
    DPA_DestroyCallback(Entries, FreeEntry, NULL);
}

static VOID
RunUserOnceList(BOOL SafeMode)
{
    AUTOSTART_ENTRY *Entry;
    BOOL DeleteAfter, Forced;
    LPCWSTR Prefix;
    HDPA Entries;
    HKEY Key;
    INT Index;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, RUNONCE_KEY, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &Key) != ERROR_SUCCESS)
        return;
    Entries = ReadEntries(Key);
    if (!Entries)
    {
        RegCloseKey(Key);
        return;
    }
    for (Index = 0; Index < DPA_GetPtrCount(Entries); Index++)
    {
        Entry = (AUTOSTART_ENTRY *)DPA_FastGetPtr(Entries, Index);
        DeleteAfter = Forced = FALSE;
        for (Prefix = Entry->Name; *Prefix == L'!' || *Prefix == L'*'; Prefix++)
        {
            if (*Prefix == L'!')
                DeleteAfter = TRUE;
            else
                Forced = TRUE;
        }
        if (SafeMode && !Forced)
            continue;
        if (!DeleteAfter)
            RegDeleteValueW(Key, Entry->Name);
        StartCommand(Entry->Command, NULL, NULL);
        if (DeleteAfter)
            RegDeleteValueW(Key, Entry->Name);
    }
    DPA_DestroyCallback(Entries, FreeEntry, NULL);
    RegCloseKey(Key);
}

static VOID
RunStartupFolder(INT Csidl, HKEY ApprovedRoot)
{
    SHELLEXECUTEINFOW Execute = { sizeof(Execute) };
    WCHAR Folder[MAX_PATH], Pattern[MAX_PATH], Path[MAX_PATH];
    WIN32_FIND_DATAW Found;
    HANDLE Find;

    if (FAILED(SHGetFolderPathW(NULL, Csidl, NULL, SHGFP_TYPE_CURRENT, Folder)) ||
        FAILED(StringCchPrintfW(Pattern, _countof(Pattern), L"%s\\*", Folder)))
    {
        return;
    }
    Find = FindFirstFileW(Pattern, &Found);
    if (Find == INVALID_HANDLE_VALUE)
        return;
    do
    {
        if (Found.cFileName[0] == L'.' || (Found.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_HIDDEN)))
            continue;
        if (IsDisabled(ApprovedRoot, APPROVED_FOLDER_KEY, Found.cFileName) ||
            FAILED(StringCchPrintfW(Path, _countof(Path), L"%s\\%s", Folder, Found.cFileName)))
        {
            continue;
        }
        Execute.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
        Execute.lpFile = Path;
        Execute.lpDirectory = Folder;
        Execute.nShow = SW_SHOWNORMAL;
        ShellExecuteExW(&Execute);
    } while (FindNextFileW(Find, &Found));
    FindClose(Find);
}

static DWORD WINAPI
AutostartThread(PVOID Parameter)
{
    BOOL SafeMode = GetSystemMetrics(SM_CLEANBOOT) != 0;
    HRESULT hr;

    UNREFERENCED_PARAMETER(Parameter);
    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (!SafeMode)
    {
        if (!SHRestricted(REST_NOLOCALMACHINERUN))
        {
            RunList(HKEY_LOCAL_MACHINE, 0, TRUE);
            if (sizeof(PVOID) > sizeof(ULONG))
                RunList(HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY, TRUE);
        }
        if (!SHRestricted(REST_NOCURRENTUSERRUN))
            RunList(HKEY_CURRENT_USER, 0, TRUE);
        RunStartupFolder(CSIDL_COMMON_STARTUP, HKEY_LOCAL_MACHINE);
        RunStartupFolder(CSIDL_STARTUP, HKEY_CURRENT_USER);
    }
    if (!SHRestricted(REST_NOCURRENTUSERRUNONCE))
        RunUserOnceList(SafeMode);
    if (SUCCEEDED(hr))
        CoUninitialize();
    return 0;
}

VOID
Autostart_Begin(VOID)
{
    HANDLE Thread;

    if (!ClaimSessionFlag(L"StartupHasBeenRun"))
        return;
    Thread = CreateThread(NULL, 0, AutostartThread, NULL, 0, NULL);
    if (Thread)
        CloseHandle(Thread);
    else
        AutostartThread(NULL);
}

static BOOL
KeyHasEntries(HKEY Root, LPCWSTR SubKey, REGSAM View, BOOL Subkeys)
{
    DWORD Keys = 0, Values = 0;
    HKEY Key;

    if (RegOpenKeyExW(Root, SubKey, 0, KEY_QUERY_VALUE | View, &Key) != ERROR_SUCCESS)
        return FALSE;
    RegQueryInfoKeyW(Key, NULL, NULL, NULL, &Keys, NULL, NULL, &Values, NULL, NULL, NULL, NULL);
    RegCloseKey(Key);
    return Subkeys ? Keys != 0 : Values != 0;
}

static BOOL
MachineHasOnceEntries(VOID)
{
    if (KeyHasEntries(HKEY_LOCAL_MACHINE, RUNONCEEX_KEY, 0, TRUE))
        return TRUE;
    if (SHRestricted(REST_NOLOCALMACHINERUNONCE))
        return FALSE;
    return KeyHasEntries(HKEY_LOCAL_MACHINE, RUNONCE_KEY, 0, FALSE) ||
           KeyHasEntries(HKEY_LOCAL_MACHINE, RUNONCE_KEY, KEY_WOW64_32KEY, FALSE);
}

VOID
Autostart_RunMachineOnce(VOID)
{
    WCHAR System[MAX_PATH], Windows[MAX_PATH], Command[MAX_PATH + 20];
    DWORD Async = 0, Size = sizeof(Async);
    HANDLE Process = NULL;
    UINT Length;

    if (!IsUserAnAdmin() || !MachineHasOnceEntries() || !ClaimSessionFlag(L"RunStuffHasBeenRun"))
        return;
    Length = GetSystemDirectoryW(System, _countof(System));
    if (Length == 0 || Length >= _countof(System))
        return;
    Length = GetWindowsDirectoryW(Windows, _countof(Windows));
    if (Length == 0 || Length >= _countof(Windows) ||
        FAILED(StringCchPrintfW(Command, _countof(Command), L"\"%s\\runonce.exe\" /Explorer", System)))
    {
        return;
    }
    RegGetValueW(HKEY_LOCAL_MACHINE, EXPLORER_KEY, L"AsyncRunOnce", RRF_RT_REG_DWORD, NULL, &Async, &Size);
    if (!StartCommand(Command, Windows, Async ? NULL : &Process))
        return;
    if (Process)
    {
        WaitForSingleObject(Process, INFINITE);
        CloseHandle(Process);
    }
}
