/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Winlogon accepts a live boot once its setup started the shell, and no other setup run
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The host C library has its own timeval */
#define timeval winlogon_timeval
#include "base/system/winlogon/setup.c"
#undef timeval

static WLSESSION Session;
PWLSESSION WLSession = &Session;

static BOOL Started;
static BOOL ExitCodeKnown;
static DWORD ExitCode;
static DWORD SetupType;
static int Reported, Posted;

int ros_dbg_log(enum __wine_debug_class cls, struct __wine_debug_channel *ch, const char *file, const char *func,
                const int line, const char *format, ...)
{
    return 0;
}
const char *wine_dbgstr_wn(const WCHAR *String, int Count) { return ""; }
LONG WINAPI RegOpenKeyExW(HKEY Key, LPCWSTR SubKey, DWORD Options, REGSAM Desired, PHKEY Result)
{
    *Result = (HKEY)1;
    return ERROR_SUCCESS;
}
LONG WINAPI RegQueryValueExW(HKEY Key, LPCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    static const WCHAR Setup[] = { 's', 'e', 't', 'u', 'p', ' ', '-', 'm', 'i', 'n', 'i', 0 };

    if (Name[0] == 'C')
    {
        *Type = REG_EXPAND_SZ;
        memcpy(Data, Setup, sizeof(Setup));
        *Size = sizeof(Setup);
        return ERROR_SUCCESS;
    }
    *Type = REG_DWORD;
    memcpy(Data, &SetupType, sizeof(SetupType));
    *Size = sizeof(SetupType);
    return ERROR_SUCCESS;
}
LONG WINAPI RegCloseKey(HKEY Key) { return ERROR_SUCCESS; }
DWORD WINAPI ExpandEnvironmentStringsW(LPCWSTR Source, LPWSTR Destination, DWORD Size)
{
    DWORD Length = 0;

    while (Source[Length++] != 0);
    memcpy(Destination, Source, Length * sizeof(WCHAR));
    return Length;
}
BOOL WINAPI SwitchDesktop(HDESK Desktop) { return TRUE; }
BOOL RemoveStatusMessage(PWLSESSION Session) { return TRUE; }
BOOL WINAPI CreateProcessW(LPCWSTR Application, LPWSTR CommandLine, LPSECURITY_ATTRIBUTES ProcessAttributes,
                           LPSECURITY_ATTRIBUTES ThreadAttributes, BOOL Inherit, DWORD Flags, LPVOID Environment,
                           LPCWSTR Directory, LPSTARTUPINFOW StartupInfo, LPPROCESS_INFORMATION Information)
{
    if (!Started)
        return FALSE;
    Information->hProcess = (HANDLE)2;
    Information->hThread = (HANDLE)3;
    return TRUE;
}
DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Milliseconds) { return WAIT_OBJECT_0; }
BOOL WINAPI GetExitCodeProcess(HANDLE Process, LPDWORD Code)
{
    if (!ExitCodeKnown)
        return FALSE;
    *Code = ExitCode;
    return TRUE;
}
BOOL WINAPI CloseHandle(HANDLE Handle) { return TRUE; }
BOOL WINAPI PostMessageW(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam) { Posted++; return TRUE; }
HANDLE WINAPI CreateThread(LPSECURITY_ATTRIBUTES Attributes, SIZE_T StackSize, LPTHREAD_START_ROUTINE Start,
                           LPVOID Parameter, DWORD Flags, LPDWORD ThreadId)
{
    return NULL;
}
VOID ReportBootOk(VOID) { Reported++; }

static unsigned Checks, Failures;

#define CHECK(e, What) do { Checks++; if (!(e)) { Failures++; printf("check failed: %s\n", What); } } while (0)

static VOID Run(BOOL Live, BOOL ProcessStarted, BOOL CodeKnown, DWORD Code, DWORD TypeAfter)
{
    Session.LiveSystem = Live;
    Started = ProcessStarted;
    ExitCodeKnown = CodeKnown;
    ExitCode = Code;
    SetupType = TypeAfter;
    Reported = Posted = 0;
    RunSetupThreadProc(NULL);
}

int main(void)
{
    Run(TRUE, TRUE, TRUE, 0, 1);
    CHECK(Reported == 1, "the live boot was not accepted once setup started the shell");
    CHECK(Posted == 0, "the live system finished setup");
    Run(TRUE, TRUE, TRUE, 1603, 1);
    CHECK(Reported == 0, "a live setup that failed accepted the boot");
    Run(TRUE, TRUE, FALSE, 0, 1);
    CHECK(Reported == 0, "a live setup without an exit code accepted the boot");
    Run(TRUE, FALSE, TRUE, 0, 1);
    CHECK(Reported == 0, "a live setup that did not start accepted the boot");
    Run(FALSE, TRUE, TRUE, 0, 0);
    CHECK(Reported == 0, "setup on an installed system accepted the boot before any logon");
    CHECK(Posted == 1, "setup on an installed system did not finish");
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
