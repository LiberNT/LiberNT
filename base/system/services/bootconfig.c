/*
 * PROJECT:     LiberNT Service Control Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Boot configuration status reported through NotifyBootConfigStatus
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "services.h"
#include <ndk/cmfuncs.h>
#include <strsafe.h>

#define NDEBUG
#include <debug.h>

#define SCM_BOOT_STATE      L"EFI\\LiberNT\\Boot\\boot.state"
#define SCM_BOOT_STATE_GOOD "Starts=0\r\n"

static LONG ScmBootAccepted;
static LONG ScmBootStartsReset;
static BOOL ScmLastKnownGoodEnabled;

/* Last Known Good is off unless enabled when the service control manager starts. */
VOID
ScmReadBootConfigPolicy(VOID)
{
    DWORD Enabled = 0;
    DWORD Size = sizeof(Enabled);
    DWORD Type;
    HKEY Key;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                      L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Configuration Manager\\LastKnownGood",
                      0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
    {
        return;
    }
    if (RegQueryValueExW(Key, L"Enabled", NULL, &Type, (LPBYTE)&Enabled, &Size) == ERROR_SUCCESS &&
        Type == REG_DWORD && Enabled == 1)
    {
        ScmLastKnownGoodEnabled = TRUE;
    }
    RegCloseKey(Key);
}

/* The boot manager counts the starts that did not finish in boot.state on the system partition. */
static
VOID
ScmResetBootStarts(VOID)
{
    CHAR State[sizeof(SCM_BOOT_STATE_GOOD) - 1];
    WCHAR SystemPartition[MAX_PATH];
    WCHAR Path[MAX_PATH + 64];
    DWORD Size = sizeof(SystemPartition) - sizeof(WCHAR);
    DWORD Type, Done;
    HANDLE File;
    HKEY Key;
    LONG Error;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\Setup", 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return;
    ZeroMemory(SystemPartition, sizeof(SystemPartition));
    Error = RegQueryValueExW(Key, L"SystemPartition", NULL, &Type, (LPBYTE)SystemPartition, &Size);
    RegCloseKey(Key);
    if (Error != ERROR_SUCCESS || Type != REG_SZ || SystemPartition[0] != L'\\' ||
        FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"\\\\?\\GLOBALROOT%s\\%s", SystemPartition, SCM_BOOT_STATE)))
    {
        return;
    }

    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                       OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return;

    if (!ReadFile(File, State, sizeof(State), &Done, NULL) || Done != sizeof(State) ||
        memcmp(State, SCM_BOOT_STATE_GOOD, sizeof(State)) != 0)
    {
        if (SetFilePointer(File, 0, NULL, FILE_BEGIN) != 0 ||
            !WriteFile(File, SCM_BOOT_STATE_GOOD, sizeof(State), &Done, NULL) || Done != sizeof(State) ||
            !FlushFileBuffers(File))
        {
            DPRINT1("SERVICES: resetting the boot starts failed (error %lu)\n", GetLastError());
        }
    }
    CloseHandle(File);
}

static
DWORD
WINAPI
ScmShowDisabledDriver(
    _In_ LPVOID Parameter)
{
    PWSTR Text = Parameter;

    MessageBoxW(NULL, Text, L"LiberNT", MB_OK | MB_ICONWARNING | MB_SERVICE_NOTIFICATION | MB_SETFOREGROUND);
    HeapFree(GetProcessHeap(), 0, Text);
    return 0;
}

/* The kernel disabled a driver that stopped the previous start; whoever signs in is told once. */
static
VOID
ScmReportDisabledDriver(VOID)
{
    static const PCWSTR Values[] = { L"DisabledService", L"DisabledDriver", L"PreviousStart", L"BugCheckCode" };
    WCHAR Service[64], Driver[64];
    DWORD PreviousStart = 0, BugCheckCode = 0;
    DWORD Size, Type, i;
    HANDLE Thread;
    PWSTR Text;
    HKEY Key;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\BootRecovery", 0,
                      KEY_QUERY_VALUE | KEY_SET_VALUE, &Key) != ERROR_SUCCESS)
    {
        return;
    }

    ZeroMemory(Service, sizeof(Service));
    ZeroMemory(Driver, sizeof(Driver));
    Size = sizeof(Service) - sizeof(WCHAR);
    if (RegQueryValueExW(Key, L"DisabledService", NULL, &Type, (LPBYTE)Service, &Size) != ERROR_SUCCESS ||
        Type != REG_SZ || Service[0] == UNICODE_NULL)
    {
        RegCloseKey(Key);
        return;
    }
    Size = sizeof(Driver) - sizeof(WCHAR);
    if (RegQueryValueExW(Key, L"DisabledDriver", NULL, &Type, (LPBYTE)Driver, &Size) != ERROR_SUCCESS || Type != REG_SZ)
        StringCchCopyW(Driver, ARRAYSIZE(Driver), Service);
    Size = sizeof(PreviousStart);
    RegQueryValueExW(Key, L"PreviousStart", NULL, &Type, (LPBYTE)&PreviousStart, &Size);
    Size = sizeof(BugCheckCode);
    RegQueryValueExW(Key, L"BugCheckCode", NULL, &Type, (LPBYTE)&BugCheckCode, &Size);
    for (i = 0; i < ARRAYSIZE(Values); i++)
        RegDeleteValueW(Key, Values[i]);
    RegCloseKey(Key);

    DPRINT1("SERVICES: driver %S (service %S) was disabled after stop 0x%08lx\n", Driver, Service, BugCheckCode);

    Text = HeapAlloc(GetProcessHeap(), 0, 1024 * sizeof(WCHAR));
    if (Text == NULL)
        return;
    if (FAILED(StringCchPrintfW(Text, 1024,
                                L"LiberNT could not start last time because the driver %s stopped it "
                                L"(stop code 0x%08lX).\n\n"
                                L"LiberNT disabled the %s service so it could start. The devices that use "
                                L"this driver do not work until it is updated or removed.\n\n"
                                L"To try the driver again, set the Start value of the service back to %lu.",
                                Driver, BugCheckCode, Service, PreviousStart)))
    {
        HeapFree(GetProcessHeap(), 0, Text);
        return;
    }

    Thread = CreateThread(NULL, 0, ScmShowDisabledDriver, Text, 0, NULL);
    if (Thread == NULL)
    {
        HeapFree(GetProcessHeap(), 0, Text);
        return;
    }
    CloseHandle(Thread);
}

/* The kernel keeps the Last Known Good control set; without the feature there is nothing to save. */
DWORD
ScmAcceptBoot(VOID)
{
    NTSTATUS Status;

    if (InterlockedCompareExchange(&ScmBootStartsReset, 1, 0) == 0)
    {
        ScmResetBootStarts();
        ScmReportDisabledDriver();
    }

    if (!ScmLastKnownGoodEnabled)
        return ERROR_SUCCESS;

    /* TODO: wait for the auto-start services to finish before accepting the boot */
    if (InterlockedCompareExchange(&ScmBootAccepted, 1, 0) != 0)
        return ERROR_BOOT_ALREADY_ACCEPTED;

    Status = NtInitializeRegistry(CM_BOOT_FLAG_ACCEPTED);
    if (Status == STATUS_ACCESS_DENIED)
        return ERROR_BOOT_ALREADY_ACCEPTED;
    if (!NT_SUCCESS(Status))
        DPRINT1("SERVICES: accepting the boot failed (Status 0x%08lx)\n", Status);
    return RtlNtStatusToDosError(Status);
}

DWORD
ScmRunLastKnownGood(VOID)
{
    if (InterlockedCompareExchange(&ScmBootAccepted, 0, 0) != 0)
        return ERROR_BOOT_ALREADY_ACCEPTED;

    /* TODO: restart the system on the Last Known Good control set */
    return ERROR_SUCCESS;
}
