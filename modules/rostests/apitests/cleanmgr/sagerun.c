/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test that Disk Cleanup runs the handlers of a profile
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winreg.h>
#include <strsafe.h>

#define CACHES  L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\VolumeCaches"
#define PROFILE L"9173"
#define STATE   L"StateFlags" PROFILE

static WCHAR Root[MAX_PATH];

typedef struct _ENTRY
{
    PCWSTR Name;
    DWORD Priority;
    DWORD Flags;
    DWORD State;
} ENTRY;

/* The commands write down in which order the handlers ran */
static const ENTRY Entries[] =
{
    { L"LiberNT test high", 900, 0, 2 },
    { L"LiberNT test low", 10, 0, 2 },
    { L"LiberNT test off", 20, 0, 0 },
    { L"LiberNT test once", 30, 2, 2 },
};

static void Path(WCHAR *Buffer, PCWSTR Entry, PCWSTR Name)
{
    StringCchPrintfW(Buffer, MAX_PATH, L"%s\\%s%s%s", Root, Entry, *Name ? L"\\" : L"", Name);
}

static void SetString(HKEY Key, PCWSTR Name, PCWSTR Text)
{
    LONG Error = RegSetValueExW(Key, Name, 0, REG_SZ, (const BYTE *)Text, (wcslen(Text) + 1) * sizeof(WCHAR));

    ok(Error == ERROR_SUCCESS, "%ls: error %ld\n", Name, Error);
}

static BOOL MakeEntry(const ENTRY *Entry)
{
    WCHAR Buffer[2 * MAX_PATH], Folder[MAX_PATH];
    HANDLE File;
    DWORD Done;
    LONG Error;
    HKEY Key;

    StringCchPrintfW(Buffer, _countof(Buffer), CACHES L"\\%s", Entry->Name);
    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, Buffer, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL);
    if (Error != ERROR_SUCCESS)
    {
        skip("%ls: error %ld, the test needs an administrator\n", Entry->Name, Error);
        return FALSE;
    }
    Path(Folder, Entry->Name, L"");
    CreateDirectoryW(Folder, NULL);
    SetString(Key, NULL, L"{C0E13E61-0CC6-11D1-BBB6-0060978B2AE6}");
    SetString(Key, L"Display", Entry->Name);
    SetString(Key, L"Description", L"Files of a test");
    SetString(Key, L"Folder", Folder);
    SetString(Key, L"FileList", L"*.tmp");
    StringCchPrintfW(Buffer, _countof(Buffer), L"cmd.exe /c echo pre %s>>\"%s\\log.txt\"", Entry->Name, Root);
    SetString(Key, L"PreCleanupString", Buffer);
    StringCchPrintfW(Buffer, _countof(Buffer), L"cmd.exe /c echo post %s>>\"%s\\log.txt\"", Entry->Name, Root);
    SetString(Key, L"CleanupString", Buffer);
    RegSetValueExW(Key, L"Priority", 0, REG_DWORD, (const BYTE *)&Entry->Priority, sizeof(DWORD));
    RegSetValueExW(Key, L"Flags", 0, REG_DWORD, (const BYTE *)&Entry->Flags, sizeof(DWORD));
    RegCloseKey(Key);

    Path(Folder, Entry->Name, L"a.tmp");
    File = CreateFileW(Folder, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%ls: error %lu\n", Folder, GetLastError());
    WriteFile(File, Entry->Name, 20, &Done, NULL);
    CloseHandle(File);
    return TRUE;
}

/* Every other handler of the system is out of the profile, so that nothing else is cleaned */
static void SetProfile(BOOL Set)
{
    WCHAR Name[256];
    HKEY Caches, Key;
    DWORD i, j;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, CACHES, 0, KEY_READ, &Caches) != ERROR_SUCCESS)
        return;
    for (i = 0; RegEnumKeyW(Caches, i, Name, _countof(Name)) == ERROR_SUCCESS; i++)
    {
        DWORD State = 0;

        if (RegOpenKeyExW(Caches, Name, 0, KEY_SET_VALUE, &Key) != ERROR_SUCCESS)
            continue;
        for (j = 0; j < _countof(Entries); j++)
            if (!lstrcmpiW(Name, Entries[j].Name))
                State = Entries[j].State;
        if (Set)
            ok(RegSetValueExW(Key, STATE, 0, REG_DWORD, (const BYTE *)&State, sizeof(State)) == ERROR_SUCCESS,
               "%ls: the state cannot be set\n", Name);
        else
            RegDeleteValueW(Key, STATE);
        RegCloseKey(Key);
    }
    RegCloseKey(Caches);
}

START_TEST(sagerun)
{
    WCHAR Command[MAX_PATH], Buffer[MAX_PATH];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    CHAR Log[1024];
    HANDLE File;
    DWORD Code, Read, i;
    BOOL Ready = TRUE, Started;

    GetTempPathW(_countof(Root), Root);
    GetLongPathNameW(Root, Root, _countof(Root));
    StringCchCatW(Root, _countof(Root), L"LiberNT_cleanmgr");
    CreateDirectoryW(Root, NULL);
    Path(Buffer, L"log.txt", L"");
    DeleteFileW(Buffer);

    for (i = 0; i < _countof(Entries) && Ready; i++)
        Ready = MakeEntry(&Entries[i]);
    if (Ready)
    {
        SetProfile(TRUE);
        GetSystemDirectoryW(Command, _countof(Command));
        StringCchCatW(Command, _countof(Command), L"\\cleanmgr.exe /sagerun:" PROFILE);
        Started = CreateProcessW(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process);
        ok(Started, "cleanmgr does not start, error %lu\n", GetLastError());
        if (Started)
        {
            WaitForSingleObject(Process.hProcess, INFINITE);
            GetExitCodeProcess(Process.hProcess, &Code);
            ok(Code == 0, "cleanmgr returned %lu\n", Code);
            CloseHandle(Process.hThread);
            CloseHandle(Process.hProcess);
        }

        for (i = 0; i < _countof(Entries); i++)
        {
            HKEY Key;
            LONG Error;

            Path(Buffer, Entries[i].Name, L"a.tmp");
            ok((GetFileAttributesW(Buffer) == INVALID_FILE_ATTRIBUTES) == (Entries[i].State == 2),
               "%ls: a file %s\n", Entries[i].Name, Entries[i].State ? "is left" : "outside the profile is gone");
            StringCchPrintfW(Buffer, _countof(Buffer), CACHES L"\\%s", Entries[i].Name);
            Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, Buffer, 0, KEY_READ, &Key);
            ok(Error == (Entries[i].Flags == 2 ? ERROR_FILE_NOT_FOUND : ERROR_SUCCESS),
               "%ls: opening the key returned %ld\n", Entries[i].Name, Error);
            if (Error == ERROR_SUCCESS)
                RegCloseKey(Key);
        }

        Path(Buffer, L"log.txt", L"");
        File = CreateFileW(Buffer, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        ok(File != INVALID_HANDLE_VALUE, "no command ran, error %lu\n", GetLastError());
        Read = 0;
        if (File != INVALID_HANDLE_VALUE)
        {
            ReadFile(File, Log, sizeof(Log) - 1, &Read, NULL);
            CloseHandle(File);
        }
        Log[Read] = ANSI_NULL;
        ok_str(Log, "pre LiberNT test high\r\npost LiberNT test high\r\n"
                    "pre LiberNT test low\r\npost LiberNT test low\r\n"
                    "pre LiberNT test once\r\npost LiberNT test once\r\n");
    }

    SetProfile(FALSE);
    for (i = 0; i < _countof(Entries); i++)
    {
        StringCchPrintfW(Buffer, _countof(Buffer), CACHES L"\\%s", Entries[i].Name);
        RegDeleteKeyW(HKEY_LOCAL_MACHINE, Buffer);
        Path(Buffer, Entries[i].Name, L"a.tmp");
        DeleteFileW(Buffer);
        Path(Buffer, Entries[i].Name, L"");
        RemoveDirectoryW(Buffer);
    }
    Path(Buffer, L"log.txt", L"");
    DeleteFileW(Buffer);
    RemoveDirectoryW(Root);
}
