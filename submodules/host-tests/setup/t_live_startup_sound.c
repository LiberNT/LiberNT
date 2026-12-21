/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Winlogon plays the startup sound when the live system starts setup, and not for setup on an installed system
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The host C library has its own timeval */
#define timeval winlogon_timeval
#include "base/system/winlogon/winlogon.c"
#undef timeval

static BOOL Live;
static int Played, Restarted, SetupRan;

DWORD WINAPI GetCurrentProcessId(VOID) { return 4; }
NTSTATUS NTAPI RtlSetProcessIsCritical(BOOLEAN NewValue, PBOOLEAN OldValue, BOOLEAN NeedBreaks) { return STATUS_SUCCESS; }
NTSTATUS NTAPI RtlSetThreadIsCritical(BOOLEAN NewValue, PBOOLEAN OldValue, BOOLEAN NeedBreaks) { return STATUS_SUCCESS; }
HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)1; }
LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Bytes) { return calloc(1, Bytes); }
int ros_dbg_log(enum __wine_debug_class cls, struct __wine_debug_channel *ch, const char *file, const char *func,
                const int line, const char *format, ...)
{
    return 0;
}
LONG WINAPI RegOpenKeyExW(HKEY Key, LPCWSTR SubKey, DWORD Options, REGSAM Desired, PHKEY Result) { return ERROR_FILE_NOT_FOUND; }
HKL WINAPI LoadKeyboardLayoutW(LPCWSTR Name, UINT Flags) { return (HKL)1; }
HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES Attributes, BOOL ManualReset, BOOL InitialState, LPCWSTR Name) { return (HANDLE)1; }
HANDLE WINAPI OpenEventW(DWORD Access, BOOL Inherit, LPCWSTR Name) { return (HANDLE)1; }
DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Milliseconds) { return WAIT_OBJECT_0; }
BOOL WINAPI CloseHandle(HANDLE Handle) { return TRUE; }
BOOL WINAPI RegisterLogonProcess(DWORD ProcessId, BOOL Register) { return TRUE; }
VOID InitDialogListHead(VOID) {}
BOOL CreateWindowStationAndDesktops(PWLSESSION Session) { return TRUE; }
BOOL StartRpcServer(VOID) { return TRUE; }
BOOL InitNotifications(VOID) { return TRUE; }
VOID CleanupNotifications(VOID) {}
VOID CallNotificationDlls(PWLSESSION pSession, NOTIFICATION_TYPE Type) {}
BOOL GinaInit(PWLSESSION Session) { return TRUE; }
DWORD GetSetupType(VOID) { return 1; }
BOOL IsLiveSystem(VOID) { return Live; }
BOOL InitializeSAS(PWLSESSION Session) { return TRUE; }
VOID StartDeviceEventDelivery(VOID) {}
VOID SetSessionLogon(HANDLE UserToken) {}
BOOL StartRemoteConsole(PWLSESSION Session) { return FALSE; }
VOID RestartDesktopCompositor(PWLSESSION Session) { Restarted++; }
VOID PlayLogonSound(PWLSESSION Session) { Played++; }
BOOL RunSetup(VOID) { SetupRan++; return TRUE; }
BOOL WINAPI GetMessageW(LPMSG Msg, HWND Window, UINT First, UINT Last) { return FALSE; }
DWORD WINAPI SleepEx(DWORD Milliseconds, BOOL Alertable) { return 0; }

static unsigned Checks, Failures;

#define CHECK(e, What) do { Checks++; if (!(e)) { Failures++; printf("check failed: %s\n", What); } } while (0)

static VOID Start(BOOL LiveSystem)
{
    Live = LiveSystem;
    Played = Restarted = SetupRan = 0;
    WinMain(NULL, NULL, NULL, 0);
}

int main(void)
{
    Start(TRUE);
    CHECK(Played == 1, "the live system did not play the startup sound");
    CHECK(SetupRan == 1, "the live system did not run setup");
    Start(FALSE);
    CHECK(Played == 0, "setup on an installed system played the startup sound");
    CHECK(SetupRan == 1, "setup on an installed system did not run");
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
