/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     reg load and unload mount and unmount a hive file
 * COPYRIGHT:   Copyright 2026 Mahmoud Ahmed <petv11@hotmail.com>
 */

#include <apitest.h>
#include <strsafe.h>
#include <string.h>
#include <winreg.h>

#undef SE_RESTORE_NAME
#undef SE_BACKUP_NAME
#define SE_RESTORE_NAME L"SeRestorePrivilege"
#define SE_BACKUP_NAME  L"SeBackupPrivilege"

#define OUTPUT_SIZE 4096

static WCHAR RegExe[MAX_PATH];
static WCHAR WorkDir[MAX_PATH];
static char Output[OUTPUT_SIZE];

static DWORD RunReg(LPCWSTR Arguments)
{
    SECURITY_ATTRIBUTES Security = {sizeof(Security), NULL, TRUE};
    PROCESS_INFORMATION Process;
    STARTUPINFOW Startup = {0};
    WCHAR Command[1024];
    HANDLE Read, Write;
    DWORD Length = 0, Chunk, ExitCode = MAXDWORD;

    Output[0] = 0;
    if (!CreatePipe(&Read, &Write, &Security, 0))
        return MAXDWORD;
    SetHandleInformation(Read, HANDLE_FLAG_INHERIT, 0);
    StringCchPrintfW(Command, ARRAYSIZE(Command), L"\"%s\" %s", RegExe, Arguments);
    Startup.cb = sizeof(Startup);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Startup.hStdOutput = Write;
    Startup.hStdError = Write;
    if (!CreateProcessW(NULL, Command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, WorkDir, &Startup, &Process))
    {
        CloseHandle(Read);
        CloseHandle(Write);
        return MAXDWORD;
    }
    CloseHandle(Write);
    while (Length < OUTPUT_SIZE - 1 && ReadFile(Read, Output + Length, OUTPUT_SIZE - 1 - Length, &Chunk, NULL) && Chunk)
        Length += Chunk;
    Output[Length] = 0;
    CloseHandle(Read);
    WaitForSingleObject(Process.hProcess, 30000);
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    CloseHandle(Process.hProcess);
    CloseHandle(Process.hThread);
    return ExitCode;
}

static BOOL EnablePrivilege(LPCWSTR Name, BOOL Enable)
{
    TOKEN_PRIVILEGES Privileges;
    HANDLE Token;
    BOOL Success;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &Token))
        return FALSE;

    Success = LookupPrivilegeValueW(NULL, Name, &Privileges.Privileges[0].Luid);
    if (Success)
    {
        Privileges.PrivilegeCount = 1;
        Privileges.Privileges[0].Attributes = Enable ? SE_PRIVILEGE_ENABLED : 0;
        Success = AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL) && GetLastError() == ERROR_SUCCESS;
    }

    CloseHandle(Token);
    return Success;
}

static void WorkPath(LPCWSTR Name, LPWSTR Path)
{
    StringCchPrintfW(Path, MAX_PATH, L"%s\\%s", WorkDir, Name);
}

START_TEST(LoadUnload)
{
    WCHAR HiveFile[MAX_PATH], Command[1024], KeyName[64], Scratch[128];
    WCHAR Marker[] = L"mounted";
    HKEY hKey;
    DWORD ExitCode, Size;
    LONG Error;

    GetSystemDirectoryW(RegExe, ARRAYSIZE(RegExe));
    StringCchCatW(RegExe, ARRAYSIZE(RegExe), L"\\reg.exe");
    if (GetFileAttributesW(RegExe) == INVALID_FILE_ATTRIBUTES)
    {
        skip("reg.exe is missing\n");
        return;
    }

    /* Loading a hive needs restore and backup, which only an elevated process has */
    if (!EnablePrivilege(SE_RESTORE_NAME, TRUE) || !EnablePrivilege(SE_BACKUP_NAME, TRUE))
    {
        skip("not elevated, cannot load a hive\n");
        return;
    }

    GetTempPathW(ARRAYSIZE(WorkDir), WorkDir);
    StringCchPrintfW(WorkDir, ARRAYSIZE(WorkDir), L"%sreg_apitest_%lu", WorkDir, GetCurrentProcessId());
    CreateDirectoryW(WorkDir, NULL);
    WorkPath(L"regload.hiv", HiveFile);
    DeleteFileW(HiveFile);

    /* A hive of our own to mount: one key with one value, saved to a file */
    StringCchPrintfW(KeyName, ARRAYSIZE(KeyName), L"RegApiTest_%lu", GetCurrentProcessId());
    StringCchPrintfW(Scratch, ARRAYSIZE(Scratch), L"Software\\%s", KeyName);
    Error = RegCreateKeyExW(HKEY_CURRENT_USER, Scratch, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &hKey, NULL);
    ok(Error == ERROR_SUCCESS, "RegCreateKeyExW(%ls) failed: %lu\n", Scratch, Error);
    if (Error != ERROR_SUCCESS)
    {
        RemoveDirectoryW(WorkDir);
        return;
    }

    Error = RegSetValueExW(hKey, L"Marker", 0, REG_SZ, (const BYTE *)Marker, sizeof(Marker));
    ok(Error == ERROR_SUCCESS, "RegSetValueExW failed: %lu\n", Error);

    Error = RegSaveKeyW(hKey, HiveFile, NULL);
    ok(Error == ERROR_SUCCESS, "RegSaveKeyW(%ls) failed: %lu\n", HiveFile, Error);
    RegCloseKey(hKey);
    if (Error != ERROR_SUCCESS)
    {
        RegDeleteKeyW(HKEY_CURRENT_USER, Scratch);
        RemoveDirectoryW(WorkDir);
        return;
    }

    /* Load it, read it through reg query, and unload it again */
    StringCchPrintfW(Command, ARRAYSIZE(Command), L"load HKLM\\%s \"%s\"", KeyName, HiveFile);
    ExitCode = RunReg(Command);
    ok(ExitCode == 0, "reg load exit code %#lx, output: %s\n", ExitCode, Output);

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, KeyName, 0, KEY_READ, &hKey);
    ok(Error == ERROR_SUCCESS, "the loaded key %ls is not there: %lu\n", KeyName, Error);
    if (Error == ERROR_SUCCESS)
    {
        Size = 0;
        Error = RegQueryValueExW(hKey, L"Marker", NULL, NULL, NULL, &Size);
        ok(Error == ERROR_SUCCESS && Size != 0, "Marker is not in the loaded key: %lu, %lu bytes\n", Error, Size);
        RegCloseKey(hKey);
    }

    StringCchPrintfW(Command, ARRAYSIZE(Command), L"query HKLM\\%s", KeyName);
    ExitCode = RunReg(Command);
    ok(ExitCode == 0, "reg query exit code %#lx, output: %s\n", ExitCode, Output);
    ok(strstr(Output, "Marker") != NULL, "reg query did not show Marker: %s\n", Output);

    StringCchPrintfW(Command, ARRAYSIZE(Command), L"unload HKLM\\%s", KeyName);
    ExitCode = RunReg(Command);
    ok(ExitCode == 0, "reg unload exit code %#lx, output: %s\n", ExitCode, Output);

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, KeyName, 0, KEY_READ, &hKey);
    ok(Error == ERROR_FILE_NOT_FOUND, "the key %ls is still there after unload: %lu\n", KeyName, Error);
    if (Error == ERROR_SUCCESS)
        RegCloseKey(hKey);

    /* A missing hive file is created rather than refused, as RegLoadKeyW documents */
    StringCchPrintfW(Command, ARRAYSIZE(Command), L"load HKLM\\%s \"%s\\missing.hiv\"", KeyName, WorkDir);
    ExitCode = RunReg(Command);
    ok(ExitCode == 0, "reg load of a missing file exit code %#lx, output: %s\n", ExitCode, Output);

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, KeyName, 0, KEY_READ, &hKey);
    ok(Error == ERROR_SUCCESS, "reg load of a missing file did not create %ls: %lu\n", KeyName, Error);
    if (Error == ERROR_SUCCESS)
        RegCloseKey(hKey);

    StringCchPrintfW(Command, ARRAYSIZE(Command), L"unload HKLM\\%s", KeyName);
    ExitCode = RunReg(Command);
    ok(ExitCode == 0, "reg unload of the created key exit code %#lx, output: %s\n", ExitCode, Output);

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, KeyName, 0, KEY_READ, &hKey);
    ok(Error == ERROR_FILE_NOT_FOUND, "the created key %ls is still there after unload: %lu\n", KeyName, Error);
    if (Error == ERROR_SUCCESS)
        RegCloseKey(hKey);

    StringCchPrintfW(Command, ARRAYSIZE(Command), L"load HKCU\\%s \"%s\"", KeyName, HiveFile);
    ExitCode = RunReg(Command);
    ok(ExitCode != 0, "reg load under HKCU exit code %#lx, output: %s\n", ExitCode, Output);

    /* Clean up the scratch key and the hive file */
    RegDeleteKeyW(HKEY_CURRENT_USER, Scratch);
    DeleteFileW(HiveFile);
    StringCchPrintfW(Command, ARRAYSIZE(Command), L"%s\\missing.hiv", WorkDir);
    DeleteFileW(Command);
    RemoveDirectoryW(WorkDir);
}
