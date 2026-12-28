/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IsLiveSystem() treats SetupType != 0 + CmdLine -mini (without -newsetup/-target)
 *              as a live/mini-setup session so DWM and desktop chrome initialize properly
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define timeval winlogon_timeval
#include "base/system/winlogon/setup.c"
#undef timeval

#define HKEY_CONTROL  ((HKEY)(ULONG_PTR)0x101)
#define HKEY_SETUP    ((HKEY)(ULONG_PTR)0x102)
#define HKEY_WINLOGON ((HKEY)(ULONG_PTR)0x103)

static PCWSTR FakeStartOptions;
static DWORD FakeSetupType;
static BOOL FakeHasSetupType;
static DWORD FakeSetupTypeKind = REG_DWORD;
static PCWSTR FakeCmdLine;
static DWORD FakeCmdLineKind = REG_SZ;
static DWORD FakeCmdLineRawBytes;
static PCWSTR FakeDefaultUserName;
static DWORD FakeDefaultUserNameKind = REG_SZ;
static DWORD FakeDefaultUserNameRawBytes;

int ros_dbg_log(enum __wine_debug_class cls, struct __wine_debug_channel *ch, const char *file, const char *func,
                const int line, const char *format, ...)
{
    return 0;
}

HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)1; }
LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Bytes) { return calloc(1, Bytes); }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Mem) { free(Mem); return TRUE; }
BOOL WINAPI CloseHandle(HANDLE Handle) { return TRUE; }
DWORD WINAPI GetEnvironmentVariableW(LPCWSTR Name, LPWSTR Buffer, DWORD Size) { return 0; }
BOOL WINAPI SetEnvironmentVariableW(LPCWSTR Name, LPCWSTR Value) { return TRUE; }
DWORD WINAPI ExpandEnvironmentStringsW(LPCWSTR Src, LPWSTR Dst, DWORD Size) { return 0; }
BOOL WINAPI CreateProcessW(LPCWSTR App, LPWSTR Cmd, LPSECURITY_ATTRIBUTES PA, LPSECURITY_ATTRIBUTES TA,
                           BOOL Inherit, DWORD Flags, LPVOID Env, LPCWSTR Dir,
                           LPSTARTUPINFOW SI, LPPROCESS_INFORMATION PI) { return FALSE; }
DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Milliseconds) { return WAIT_OBJECT_0; }
BOOL WINAPI GetExitCodeProcess(HANDLE Process, LPDWORD ExitCode) { if (ExitCode) *ExitCode = 0; return TRUE; }
HANDLE WINAPI CreateThread(LPSECURITY_ATTRIBUTES SA, SIZE_T Stack, LPTHREAD_START_ROUTINE Start,
                           LPVOID Param, DWORD Flags, LPDWORD Tid) { return NULL; }
DWORD WINAPI GetLastError(VOID) { return 0; }
VOID WINAPI SetLastError(DWORD Error) {}

LONG WINAPI RegOpenKeyExW(HKEY Key, LPCWSTR SubKey, DWORD Options, REGSAM Desired, PHKEY Result)
{
    if (!Result)
        return ERROR_INVALID_PARAMETER;
    if (Key == HKEY_LOCAL_MACHINE && SubKey != NULL)
    {
        if (_wcsicmp(SubKey, L"SYSTEM\\CurrentControlSet\\Control") == 0)
        {
            *Result = HKEY_CONTROL;
            return ERROR_SUCCESS;
        }
        if (_wcsicmp(SubKey, L"SYSTEM\\Setup") == 0)
        {
            *Result = HKEY_SETUP;
            return ERROR_SUCCESS;
        }
        if (_wcsicmp(SubKey, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon") == 0)
        {
            *Result = HKEY_WINLOGON;
            return ERROR_SUCCESS;
        }
    }
    return ERROR_FILE_NOT_FOUND;
}

LONG WINAPI RegCloseKey(HKEY Key)
{
    return ERROR_SUCCESS;
}

LONG WINAPI RegQueryValueExW(HKEY Key, LPCWSTR ValueName, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD DataSize)
{
    if (!ValueName || !DataSize)
        return ERROR_INVALID_PARAMETER;

    if (Key == HKEY_CONTROL && _wcsicmp(ValueName, L"SystemStartOptions") == 0)
    {
        DWORD Need;
        if (!FakeStartOptions)
            return ERROR_FILE_NOT_FOUND;
        Need = (DWORD)((wcslen(FakeStartOptions) + 1) * sizeof(WCHAR));
        if (Type)
            *Type = REG_SZ;
        if (!Data)
        {
            *DataSize = Need;
            return ERROR_SUCCESS;
        }
        if (*DataSize < Need)
        {
            *DataSize = Need;
            return ERROR_MORE_DATA;
        }
        memcpy(Data, FakeStartOptions, Need);
        *DataSize = Need;
        return ERROR_SUCCESS;
    }

    if (Key == HKEY_SETUP && _wcsicmp(ValueName, L"SetupType") == 0)
    {
        if (!FakeHasSetupType)
            return ERROR_FILE_NOT_FOUND;
        if (Type)
            *Type = FakeSetupTypeKind;
        if (!Data)
        {
            *DataSize = sizeof(DWORD);
            return ERROR_SUCCESS;
        }
        if (*DataSize < sizeof(DWORD))
        {
            *DataSize = sizeof(DWORD);
            return ERROR_MORE_DATA;
        }
        memcpy(Data, &FakeSetupType, sizeof(DWORD));
        *DataSize = sizeof(DWORD);
        return ERROR_SUCCESS;
    }

    if (Key == HKEY_SETUP && _wcsicmp(ValueName, L"CmdLine") == 0)
    {
        DWORD Need;
        if (!FakeCmdLine)
            return ERROR_FILE_NOT_FOUND;
        Need = FakeCmdLineRawBytes ? FakeCmdLineRawBytes : (DWORD)((wcslen(FakeCmdLine) + 1) * sizeof(WCHAR));
        if (Type)
            *Type = FakeCmdLineKind;
        if (!Data)
        {
            *DataSize = Need;
            return ERROR_SUCCESS;
        }
        if (*DataSize < Need)
        {
            *DataSize = Need;
            return ERROR_MORE_DATA;
        }
        memcpy(Data, FakeCmdLine, Need);
        *DataSize = Need;
        return ERROR_SUCCESS;
    }

    if (Key == HKEY_WINLOGON && _wcsicmp(ValueName, L"DefaultUserName") == 0)
    {
        DWORD Need;
        if (!FakeDefaultUserName)
            return ERROR_FILE_NOT_FOUND;
        Need = FakeDefaultUserNameRawBytes ? FakeDefaultUserNameRawBytes : (DWORD)((wcslen(FakeDefaultUserName) + 1) * sizeof(WCHAR));
        if (Type)
            *Type = FakeDefaultUserNameKind;
        if (!Data)
        {
            *DataSize = Need;
            return ERROR_SUCCESS;
        }
        if (*DataSize < Need)
        {
            *DataSize = Need;
            return ERROR_MORE_DATA;
        }
        memcpy(Data, FakeDefaultUserName, Need);
        *DataSize = Need;
        return ERROR_SUCCESS;
    }

    return ERROR_FILE_NOT_FOUND;
}

static unsigned Checks, Failures;

#define CHECK(e, What) do { Checks++; if (!(e)) { Failures++; printf("FAIL: %s\n", What); } } while (0)

static void ResetReg(void)
{
    FakeStartOptions = NULL;
    FakeSetupType = 0;
    FakeHasSetupType = FALSE;
    FakeSetupTypeKind = REG_DWORD;
    FakeCmdLine = NULL;
    FakeCmdLineKind = REG_SZ;
    FakeCmdLineRawBytes = 0;
    FakeDefaultUserName = NULL;
    FakeDefaultUserNameKind = REG_SZ;
    FakeDefaultUserNameRawBytes = 0;
}

static BOOL CheckCmdLine(PCWSTR CmdLine)
{
    ResetReg();
    FakeStartOptions = L"NOEXECUTE=OPTIN";
    FakeHasSetupType = TRUE;
    FakeSetupType = 1;
    FakeCmdLine = CmdLine;
    return IsLiveSystem();
}

int main(void)
{
    /* Direct command line parser tests */
    CHECK(!CheckCmdLine(NULL), "NULL command line");
    CHECK(!CheckCmdLine(L""), "empty command line");
    CHECK(CheckCmdLine(L"setup -mini"), "plain setup -mini");
    CHECK(CheckCmdLine(L"\"C:\\Windows\\System32\\setup.exe\" -MINI"), "quoted path + uppercase -MINI");
    CHECK(CheckCmdLine(L"setup\t-mini\t-other"), "tab-separated -mini");
    CHECK(!CheckCmdLine(L"setup -minimal"), "-minimal must not match -mini");
    CHECK(!CheckCmdLine(L"setup -mini -newsetup"), "-newsetup overrides -mini");
    CHECK(!CheckCmdLine(L"setup -newsetup -mini"), "leading -newsetup overrides -mini");
    CHECK(!CheckCmdLine(L"setup -mini -target"), "-target overrides -mini");
    CHECK(!CheckCmdLine(L"setup -mini \"-target\""), "quoted -target overrides -mini");
    CHECK(!CheckCmdLine(L"setup -newsetup"), "installer -newsetup is not mini-setup");

    /* Full IsLiveSystem() registry matrix */
    ResetReg();
    FakeStartOptions = L"NOEXECUTE=OPTIN MININT";
    CHECK(IsLiveSystem(), "MININT boot option enables live mode");

    ResetReg();
    FakeStartOptions = L"NOEXECUTE=OPTIN";
    FakeHasSetupType = TRUE;
    FakeSetupType = 2;
    FakeCmdLine = L"setup -mini";
    CHECK(IsLiveSystem(), "SetupType=2 + CmdLine='setup -mini' enables live/mini-setup mode");

    ResetReg();
    FakeStartOptions = L"NOEXECUTE=OPTIN";
    FakeHasSetupType = TRUE;
    FakeSetupType = 1;
    FakeCmdLine = L"setup -mini";
    FakeCmdLineKind = REG_EXPAND_SZ;
    CHECK(IsLiveSystem(), "REG_EXPAND_SZ CmdLine with -mini enables live/mini-setup mode");

    ResetReg();
    FakeStartOptions = L"NOEXECUTE=OPTIN";
    FakeHasSetupType = TRUE;
    FakeSetupType = 0;
    FakeCmdLine = L"setup -mini";
    CHECK(!IsLiveSystem(), "SetupType=0 ignores stale CmdLine -mini");

    ResetReg();
    FakeStartOptions = L"NOEXECUTE=OPTIN";
    FakeHasSetupType = TRUE;
    FakeSetupType = 1;
    FakeCmdLine = L"setup -newsetup";
    CHECK(!IsLiveSystem(), "SetupType=1 + -newsetup is NOT live mode");

    ResetReg();
    FakeStartOptions = L"NOEXECUTE=OPTIN";
    FakeHasSetupType = TRUE;
    FakeSetupType = 1;
    FakeCmdLine = L"setup -mini";
    FakeCmdLineKind = REG_DWORD;
    CHECK(!IsLiveSystem(), "Wrong registry type REG_DWORD for CmdLine is rejected");

    ResetReg();
    FakeStartOptions = L"NOEXECUTE=OPTIN";
    FakeHasSetupType = TRUE;
    FakeSetupType = 2;
    FakeCmdLine = L"setup -mini";
    FakeCmdLineRawBytes = 1; /* truncated 1-byte value */
    CHECK(!IsLiveSystem(), "Truncated 1-byte CmdLine is safely rejected");

    /* Preinstall first-boot (DefaultUserName set) must NOT enter live mode */
    ResetReg();
    FakeStartOptions = L"NOEXECUTE=OPTIN";
    FakeHasSetupType = TRUE;
    FakeSetupType = 1;
    FakeCmdLine = L"setup -mini";
    FakeDefaultUserName = L"Administrator";
    CHECK(!IsLiveSystem(), "Preinstall setup -mini with DefaultUserName is NOT live mode");

    ResetReg();
    FakeStartOptions = L"NOEXECUTE=OPTIN";
    FakeHasSetupType = TRUE;
    FakeSetupType = 1;
    FakeCmdLine = L"setup -mini";
    FakeDefaultUserName = L"";
    CHECK(IsLiveSystem(), "Empty DefaultUserName keeps live setup -mini mode");

    ResetReg();
    FakeStartOptions = L"NOEXECUTE=OPTIN";
    FakeHasSetupType = TRUE;
    FakeSetupType = 1;
    FakeCmdLine = L"setup -mini";
    FakeDefaultUserName = L"Administrator";
    FakeDefaultUserNameKind = REG_DWORD;
    CHECK(IsLiveSystem(), "Non-REG_SZ DefaultUserName is ignored");

    ResetReg();
    FakeStartOptions = L"NOEXECUTE=OPTIN";
    FakeHasSetupType = TRUE;
    FakeSetupType = 1;
    FakeCmdLine = L"setup -mini";
    FakeDefaultUserName = L"Administrator";
    FakeDefaultUserNameRawBytes = 1;
    CHECK(IsLiveSystem(), "Truncated 1-byte DefaultUserName is safely ignored");

    ResetReg();
    FakeStartOptions = L"NOEXECUTE=OPTIN MININT";
    FakeHasSetupType = TRUE;
    FakeSetupType = 1;
    FakeCmdLine = L"setup -mini";
    FakeDefaultUserName = L"Administrator";
    CHECK(IsLiveSystem(), "Explicit MININT boot option still enables live mode");

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
