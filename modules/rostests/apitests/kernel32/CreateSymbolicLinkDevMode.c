/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests symbolic link creation without the privilege in Developer Mode
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winioctl.h>

#define UNLOCK_KEY L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\AppModelUnlock"
#define UNLOCK_VALUE L"AllowDevelopmentWithoutDevLicense"

typedef struct _SYMLINK_REPARSE
{
    DWORD ReparseTag;
    WORD ReparseDataLength;
    WORD Reserved;
    WORD SubstituteNameOffset;
    WORD SubstituteNameLength;
    WORD PrintNameOffset;
    WORD PrintNameLength;
    ULONG Flags;
    WCHAR PathBuffer[2 * MAX_PATH + 8];
} SYMLINK_REPARSE;

static BOOL
SetDeveloperMode(DWORD Value)
{
    HKEY Key;
    LONG Error;

    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, UNLOCK_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL);
    if (Error != ERROR_SUCCESS)
        return FALSE;
    Error = RegSetValueExW(Key, UNLOCK_VALUE, 0, REG_DWORD, (const BYTE *)&Value, sizeof(Value));
    RegCloseKey(Key);
    return Error == ERROR_SUCCESS;
}

static BOOL
GetDeveloperMode(PDWORD Value)
{
    DWORD Size = sizeof(*Value);

    return RegGetValueW(HKEY_LOCAL_MACHINE, UNLOCK_KEY, UNLOCK_VALUE, RRF_RT_REG_DWORD, NULL, Value, &Size) ==
           ERROR_SUCCESS;
}

static VOID
RestoreDeveloperMode(BOOL HadValue, DWORD Value)
{
    HKEY Key;

    if (HadValue)
    {
        SetDeveloperMode(Value);
        return;
    }
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, UNLOCK_KEY, 0, KEY_SET_VALUE, &Key) == ERROR_SUCCESS)
    {
        RegDeleteValueW(Key, UNLOCK_VALUE);
        RegCloseKey(Key);
    }
}

static BOOL
HasSymlinkPrivilege(HANDLE Token)
{
    BYTE Buffer[4096];
    PTOKEN_PRIVILEGES Privileges = (PTOKEN_PRIVILEGES)Buffer;
    DWORD Size, i;
    LUID Luid;

    if (!LookupPrivilegeValueW(NULL, SE_CREATE_SYMBOLIC_LINK_NAME, &Luid) ||
        !GetTokenInformation(Token, TokenPrivileges, Privileges, sizeof(Buffer), &Size))
    {
        return TRUE;
    }
    for (i = 0; i < Privileges->PrivilegeCount; i++)
    {
        if (Privileges->Privileges[i].Luid.LowPart == Luid.LowPart &&
            Privileges->Privileges[i].Luid.HighPart == Luid.HighPart)
        {
            return TRUE;
        }
    }
    return FALSE;
}

static DWORD
TryLink(PCWSTR Link, PCWSTR Target, DWORD Flags)
{
    DWORD Error = 0;
    BOOLEAN Result;

    DeleteFileW(Link);
    SetLastError(0xdeadbeef);
    Result = CreateSymbolicLinkW(Link, Target, Flags);
    if (!Result)
        Error = GetLastError();
    if (Result)
    {
        DWORD Attributes = GetFileAttributesW(Link);

        ok(Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_REPARSE_POINT),
           "flags 0x%lx: the link has attributes 0x%lx\n", Flags, Attributes);
        DeleteFileW(Link);
    }
    return Error;
}

static DWORD
TrySetReparsePoint(PCWSTR Link, PCWSTR Target)
{
    SYMLINK_REPARSE Reparse;
    WCHAR Substitute[MAX_PATH + 8];
    WORD SubstituteBytes, PrintBytes;
    HANDLE File;
    DWORD Returned, Error = 0;

    DeleteFileW(Link);
    File = CreateFileW(Link, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return 0xdeadbeef;
    CloseHandle(File);

    swprintf(Substitute, ARRAYSIZE(Substitute), L"\\??\\%ls", Target);
    SubstituteBytes = (WORD)(wcslen(Substitute) * sizeof(WCHAR));
    PrintBytes = (WORD)(wcslen(Target) * sizeof(WCHAR));
    ZeroMemory(&Reparse, sizeof(Reparse));
    Reparse.ReparseTag = IO_REPARSE_TAG_SYMLINK;
    Reparse.SubstituteNameOffset = 0;
    Reparse.SubstituteNameLength = SubstituteBytes;
    Reparse.PrintNameOffset = SubstituteBytes;
    Reparse.PrintNameLength = PrintBytes;
    CopyMemory(Reparse.PathBuffer, Substitute, SubstituteBytes);
    CopyMemory((PBYTE)Reparse.PathBuffer + SubstituteBytes, Target, PrintBytes);
    Reparse.ReparseDataLength = (WORD)(FIELD_OFFSET(SYMLINK_REPARSE, PathBuffer) - FIELD_OFFSET(SYMLINK_REPARSE, SubstituteNameOffset) +
                                       SubstituteBytes + PrintBytes);

    File = CreateFileW(Link, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS,
                       NULL);
    if (File == INVALID_HANDLE_VALUE)
    {
        Error = 0xdeadbee0;
    }
    else
    {
        if (!DeviceIoControl(File, FSCTL_SET_REPARSE_POINT, &Reparse,
                             FIELD_OFFSET(SYMLINK_REPARSE, SubstituteNameOffset) + Reparse.ReparseDataLength, NULL, 0,
                             &Returned, NULL))
        {
            Error = GetLastError();
        }
        CloseHandle(File);
    }
    DeleteFileW(Link);
    return Error;
}

static VOID
GetPaths(PWSTR Directory, PWSTR Target, PWSTR Link)
{
    GetTempPathW(MAX_PATH, Directory);
    wcscat(Directory, L"k32devlink");
    swprintf(Target, MAX_PATH, L"%ls\\target.txt", Directory);
    swprintf(Link, MAX_PATH, L"%ls\\link.txt", Directory);
}

static VOID
RunChild(BOOL DeveloperMode)
{
    WCHAR Directory[MAX_PATH], Target[MAX_PATH], Link[MAX_PATH];
    HANDLE Token;
    DWORD Error;

    GetPaths(Directory, Target, Link);
    ok(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token), "OpenProcessToken failed: %lu\n", GetLastError());
    ok(!HasSymlinkPrivilege(Token), "the child token holds the symbolic link privilege\n");
    CloseHandle(Token);
    if (!DeveloperMode)
    {
        Error = TryLink(Link, Target, 0);
        ok(Error == ERROR_PRIVILEGE_NOT_HELD, "Developer Mode off, flags 0: error %lu\n", Error);
        Error = TryLink(Link, Target, SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE);
        ok(Error == ERROR_PRIVILEGE_NOT_HELD, "Developer Mode off, unprivileged flag: error %lu\n", Error);
        Error = TrySetReparsePoint(Link, Target);
        ok(Error == ERROR_PRIVILEGE_NOT_HELD, "Developer Mode off, FSCTL_SET_REPARSE_POINT: error %lu\n", Error);
        return;
    }
    Error = TryLink(Link, Target, 0);
    ok(Error == ERROR_PRIVILEGE_NOT_HELD, "Developer Mode on, flags 0: error %lu\n", Error);
    Error = TryLink(Link, Target, SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE);
    ok(Error == 0, "Developer Mode on, unprivileged flag: error %lu\n", Error);
    Error = TryLink(Link, Target, SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE | 0x4);
    ok(Error == 0, "Developer Mode on, unprivileged flag and an undefined bit: error %lu\n", Error);
    Error = TrySetReparsePoint(Link, Target);
    ok(Error == 0, "Developer Mode on, FSCTL_SET_REPARSE_POINT: error %lu\n", Error);
}

static VOID
StartChild(PCSTR Program, BOOL DeveloperMode)
{
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    HANDLE Process, Restricted;
    CHAR Command[MAX_PATH + 64];

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY | TOKEN_ASSIGN_PRIMARY, &Process))
    {
        skip("OpenProcessToken failed: %lu\n", GetLastError());
        return;
    }
    if (!CreateRestrictedToken(Process, DISABLE_MAX_PRIVILEGE, 0, NULL, 0, NULL, 0, NULL, &Restricted))
    {
        skip("CreateRestrictedToken failed: %lu\n", GetLastError());
        CloseHandle(Process);
        return;
    }
    CloseHandle(Process);
    sprintf(Command, "\"%s\" CreateSymbolicLinkDevMode %s", Program, DeveloperMode ? "on" : "off");
    if (!CreateProcessAsUserA(Restricted, NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
    {
        ok(FALSE, "CreateProcessAsUserA failed: %lu\n", GetLastError());
        CloseHandle(Restricted);
        return;
    }
    winetest_wait_child_process(Info.hProcess);
    CloseHandle(Info.hProcess);
    CloseHandle(Info.hThread);
    CloseHandle(Restricted);
}

START_TEST(CreateSymbolicLinkDevMode)
{
    WCHAR Directory[MAX_PATH], Target[MAX_PATH], Link[MAX_PATH];
    DWORD OldValue = 0;
    BOOL HadValue;
    HANDLE File;
    char **Argv;
    int Argc;

    Argc = winetest_get_mainargs(&Argv);
    if (Argc >= 3)
    {
        RunChild(!strcmp(Argv[2], "on"));
        return;
    }

    HadValue = GetDeveloperMode(&OldValue);
    if (!SetDeveloperMode(0))
    {
        skip("cannot change Developer Mode: %lu\n", GetLastError());
        return;
    }
    GetPaths(Directory, Target, Link);
    CreateDirectoryW(Directory, NULL);
    File = CreateFileW(Target, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "cannot create the target: %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);

    StartChild(Argv[0], FALSE);
    ok(SetDeveloperMode(1), "cannot turn Developer Mode on\n");
    StartChild(Argv[0], TRUE);

    RestoreDeveloperMode(HadValue, OldValue);
    DeleteFileW(Link);
    DeleteFileW(Target);
    RemoveDirectoryW(Directory);
}
