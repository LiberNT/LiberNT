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

    if (InterlockedCompareExchange(&ScmBootStartsReset, 1, 0) != 0)
        return;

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

/* The kernel keeps the Last Known Good control set; without the feature there is nothing to save. */
DWORD
ScmAcceptBoot(VOID)
{
    NTSTATUS Status;

    ScmResetBootStarts();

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
