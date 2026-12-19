/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Winlogon takes APPDATA and LOCALAPPDATA from the user shell folders, not from their stale cache
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wctype.h>

/* The host C library has its own timeval */
#define timeval winlogon_timeval
#include "base/system/winlogon/environment.c"
#undef timeval

#define CHECK(e, What) do { Checks++; if (!(e)) { Failures++; printf("check failed: %s\n", What); } } while (0)
#define USER ((HKEY)0x100)
#define VOLATILE ((HKEY)0x200)
#define USER_SHELL_FOLDERS ((HKEY)0x300)
#define SHELL_FOLDERS ((HKEY)0x400)
#define USER_TOKEN ((HANDLE)0x50)

static unsigned Checks, Failures;
static WCHAR AppData[MAX_PATH], LocalAppData[MAX_PATH];
static BOOL HasUserShellFolders;

int ros_dbg_log(enum __wine_debug_class cls, struct __wine_debug_channel *ch, const char *file, const char *func,
                const int line, const char *format, ...)
{
    return 0;
}
BOOL WINAPI ImpersonateLoggedOnUser(HANDLE Token) { return TRUE; }
BOOL WINAPI RevertToSelf(VOID) { return TRUE; }
DWORD WINAPI GetLastError(VOID) { return 0; }
LONG WINAPI RegCloseKey(HKEY Key) { return ERROR_SUCCESS; }

LONG WINAPI RegOpenCurrentUser(REGSAM Access, PHKEY Key)
{
    *Key = USER;
    return ERROR_SUCCESS;
}

LONG WINAPI RegCreateKeyExW(HKEY Key, LPCWSTR SubKey, DWORD Reserved, LPWSTR Class, DWORD Options, REGSAM Desired,
                            LPSECURITY_ATTRIBUTES Attributes, PHKEY Result, LPDWORD Disposition)
{
    *Result = VOLATILE;
    if (Disposition)
        *Disposition = REG_CREATED_NEW_KEY;
    return ERROR_SUCCESS;
}

LONG WINAPI RegOpenKeyExW(HKEY Key, LPCWSTR SubKey, DWORD Options, REGSAM Access, PHKEY Result)
{
    if (Key == USER && !wcscmp(SubKey, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\User Shell Folders"))
    {
        if (!HasUserShellFolders)
            return ERROR_FILE_NOT_FOUND;
        *Result = USER_SHELL_FOLDERS;
        return ERROR_SUCCESS;
    }
    if (Key == USER && !wcscmp(SubKey, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Shell Folders"))
    {
        *Result = SHELL_FOLDERS;
        return ERROR_SUCCESS;
    }
    return ERROR_FILE_NOT_FOUND;
}

static LONG ReturnString(PCWSTR Value, DWORD ValueType, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    DWORD Bytes = (DWORD)((wcslen(Value) + 1) * sizeof(WCHAR));

    if (Type)
        *Type = ValueType;
    if (Data && *Size < Bytes)
        return ERROR_MORE_DATA;
    if (Data)
        memcpy(Data, Value, Bytes);
    *Size = Bytes;
    return ERROR_SUCCESS;
}

LONG WINAPI RegQueryValueExW(HKEY Key, LPCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    if (Key == USER_SHELL_FOLDERS && !wcscmp(Name, L"AppData"))
        return ReturnString(L"%USERPROFILE%\\AppData\\Roaming", REG_EXPAND_SZ, Type, Data, Size);
    if (Key == USER_SHELL_FOLDERS && !wcscmp(Name, L"Local AppData"))
        return ReturnString(L"%USERPROFILE%\\AppData\\Local", REG_EXPAND_SZ, Type, Data, Size);
    if (Key == SHELL_FOLDERS && !wcscmp(Name, L"AppData"))
        return ReturnString(L"C:\\Old\\AppData\\Roaming", REG_SZ, Type, Data, Size);
    if (Key == SHELL_FOLDERS && !wcscmp(Name, L"Local AppData"))
        return ReturnString(L"C:\\Old\\AppData\\Local", REG_SZ, Type, Data, Size);
    return ERROR_FILE_NOT_FOUND;
}

LONG WINAPI RegSetValueExW(HKEY Key, LPCWSTR Name, DWORD Reserved, DWORD Type, const BYTE *Data, DWORD Size)
{
    if (Key == VOLATILE && !wcscmp(Name, L"APPDATA") && Size <= sizeof(AppData))
        memcpy(AppData, Data, Size);
    if (Key == VOLATILE && !wcscmp(Name, L"LOCALAPPDATA") && Size <= sizeof(LocalAppData))
        memcpy(LocalAppData, Data, Size);
    return ERROR_SUCCESS;
}

BOOL WINAPI ExpandEnvironmentStringsForUserW(HANDLE Token, LPCWSTR Source, LPWSTR Destination, DWORD Size)
{
    static const WCHAR Variable[] = L"%USERPROFILE%";
    static const WCHAR Profile[] = L"C:\\Users\\Administrator";
    size_t VariableLength = ARRAYSIZE(Variable) - 1;

    if (Token != USER_TOKEN || _wcsnicmp(Source, Variable, VariableLength) ||
        wcslen(Profile) + wcslen(Source + VariableLength) >= Size)
    {
        return FALSE;
    }
    wcscpy(Destination, Profile);
    wcscat(Destination, Source + VariableLength);
    return TRUE;
}

static void Run(BOOL UserShellFolders)
{
    static WLX_PROFILE_V2_0 Profile;
    static WLSESSION Session;

    HasUserShellFolders = UserShellFolders;
    AppData[0] = LocalAppData[0] = L'\0';
    Profile.dwType = WLX_PROFILE_TYPE_V1_0;
    Session.Profile = &Profile;
    Session.UserToken = USER_TOKEN;
    CreateUserEnvironment(&Session);
}

int main(void)
{
    Run(TRUE);
    CHECK(!wcscmp(AppData, L"C:\\Users\\Administrator\\AppData\\Roaming"),
          "APPDATA is the user shell folder expanded for the user");
    CHECK(!wcscmp(LocalAppData, L"C:\\Users\\Administrator\\AppData\\Local"),
          "LOCALAPPDATA is the user shell folder expanded for the user");

    Run(FALSE);
    CHECK(!wcscmp(AppData, L"C:\\Old\\AppData\\Roaming"), "APPDATA falls back to the shell folders cache");
    CHECK(!wcscmp(LocalAppData, L"C:\\Old\\AppData\\Local"), "LOCALAPPDATA falls back to the shell folders cache");

    printf("volatile_appdata: %u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
