/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Devices that arrive after the boot are installed whether or not a user has signed in
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "base/services/umpnpmgr/install.c"

#include <setjmp.h>
#include <stdio.h>

static int checks, failures;
static const char *scenario;

#define CHECK(condition) do { checks++; if (!(condition)) { failures++; \
    printf("%s:%d: %s: %s\n", __FILE__, __LINE__, scenario, #condition); } } while (0)

enum { RAN, WAITED_FOR_SIGN_IN, REACHED_QUEUE };

static jmp_buf Stop;
static BOOL SetupRunning, SetupReady, ListedDevices;
static int SetupWaits;
static DWORD Problem, Flags;
HKEY hEnumKey;

BOOL IsRootDeviceInstanceID(PWSTR Instance) { return FALSE; }

DWORD WINAPI PNP_GetDeviceStatus(handle_t Binding, LPWSTR Instance, DWORD *Status, DWORD *Code, DWORD Options)
{
    *Status = Flags;
    *Code = Problem;
    return CR_SUCCESS;
}

LONG WINAPI RegOpenKeyExW(HKEY key, LPCWSTR name, DWORD options, REGSAM access, PHKEY result)
{
    (void)key; (void)name; (void)options; (void)access;
    *result = (HKEY)&SetupRunning;
    return SetupRunning ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND;
}

LONG WINAPI RegQueryValueExW(HKEY key, LPCWSTR name, LPDWORD reserved, LPDWORD type, LPBYTE data, LPDWORD size)
{
    (void)name; (void)reserved;
    CHECK(key == (HKEY)&SetupRunning);
    if (type) *type = REG_DWORD;
    if (data) *(DWORD *)data = 1;
    if (size) *size = sizeof(DWORD);
    return ERROR_SUCCESS;
}

LONG WINAPI RegCloseKey(HKEY key) { (void)key; return ERROR_SUCCESS; }

CONFIGRET WINAPI PNP_GetDeviceListSize(handle_t binding, LPWSTR filter, PNP_RPC_BUFFER_SIZE *length, DWORD flags)
{
    (void)binding; (void)filter; (void)length; (void)flags;
    CHECK(!SetupRunning || SetupWaits == 1);
    ListedDevices = TRUE;
    return CR_FAILURE;
}

BOOL WINAPI SetEvent(HANDLE event) { (void)event; return TRUE; }
BOOL WINAPI ResetEvent(HANDLE event) { (void)event; return TRUE; }
BOOL WINAPI ReleaseMutex(HANDLE mutex) { CHECK(mutex == hDeviceInstallListMutex); return TRUE; }

DWORD WINAPI WaitForSingleObject(HANDLE handle, DWORD milliseconds)
{
    CHECK(milliseconds == INFINITE);
    if (handle == hDeviceInstallListMutex) return WAIT_OBJECT_0;
    if (handle == hDeviceInstallListNotEmpty) longjmp(Stop, REACHED_QUEUE);
    if (handle == hInstallEvent)
    {
        if (!SetupReady) longjmp(Stop, WAITED_FOR_SIGN_IN);
        ++SetupWaits;
        return WAIT_OBJECT_0;
    }
    CHECK(!"waits on an unknown handle");
    return WAIT_FAILED;
}

static int Run(const char *name, BOOL setupRunning)
{
    int result;
    scenario = name;
    SetupRunning = setupRunning;
    SetupReady = setupRunning;
    ListedDevices = FALSE;
    SetupWaits = 0;
    hUserToken = NULL;
    hInstallEvent = (HANDLE)(ULONG_PTR)0x10;
    hNoPendingInstalls = (HANDLE)(ULONG_PTR)0x11;
    hBootInstallComplete = (HANDLE)(ULONG_PTR)0x12;
    hDeviceInstallListMutex = (HANDLE)(ULONG_PTR)0x13;
    hDeviceInstallListNotEmpty = (HANDLE)(ULONG_PTR)0x14;
    InitializeListHead(&DeviceInstallListHead);
    result = setjmp(Stop);
    if (result == RAN)
    {
        DeviceInstallThread(NULL);
        CHECK(!"the install thread returned");
    }
    return result;
}

int main(void)
{
    scenario = "controller dependency";
    Problem = CM_PROB_WAITING_ON_DEPENDENCY;
    Flags = DN_HAS_PROBLEM;
    CHECK(GetDeviceInstallState(L"ACPI\\TEST0001\\0") == DeviceInstallComplete);
    Flags = 0;
    CHECK(GetDeviceInstallState(L"ACPI\\TEST0001\\0") == DeviceInstallRequired);
    Flags = DN_HAS_PROBLEM;
    Problem = CM_PROB_FAILED_INSTALL;
    CHECK(GetDeviceInstallState(L"ACPI\\TEST0001\\0") == DeviceInstallRequired);

    CHECK(Run("no user has signed in since the boot", FALSE) == REACHED_QUEUE);
    CHECK(ListedDevices);

    CHECK(Run("setup has made the devices ready", TRUE) == REACHED_QUEUE);
    CHECK(ListedDevices);
    CHECK(SetupWaits >= 1);

    printf("umpnpmgr.install_without_logon: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
