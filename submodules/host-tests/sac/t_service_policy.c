/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The console driver reads whether command sessions are allowed and starts their service with the system
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/sac/driver/registry.c"
#include "sacstubs.h"

#define DRIVER_KEY SYSTEM_KEY L"CurrentControlSet\\Services\\sacdrv"
#define SERVICE_KEY SYSTEM_KEY L"CurrentControlSet\\Services\\sacsvr"

static ULONG Writes, Written;
static NTSTATUS WriteStatus;

NTSTATUS NTAPI ZwSetValueKey(HANDLE KeyHandle, PUNICODE_STRING ValueName, ULONG TitleIndex, ULONG Type, PVOID Data,
                             ULONG DataSize)
{
    HOST_CHECK(IsKey((HANDLE)L"Start", ValueName) && Type == REG_DWORD && DataSize == sizeof(ULONG));
    HOST_CHECK_MSG(KeyAccess & KEY_SET_VALUE, "the key was not opened for writing");
    Writes++;
    memcpy(&Written, Data, sizeof(Written));
    return WriteStatus;
}

static VOID Reset(ULONG Fail)
{
    ResetStubs(Fail);
    memset(Registry, 0, sizeof(Registry));
    Writes = Written = 0;
    WriteStatus = STATUS_SUCCESS;
}

static VOID CheckNothingLeft(PCSTR What)
{
    HOST_CHECK_MSG(Blocks == 0, "%s: %u blocks left", What, Blocks);
    HOST_CHECK_MSG(OpenKeys == 0, "%s: %u keys left open", What, OpenKeys);
}

static VOID Permission(VOID)
{
    static const ULONG Zero;
    BOOLEAN Allowed = 2;

    Reset(0);
    HOST_CHECK(GetCommandConsoleLaunchingPermission(&Allowed) == STATUS_SUCCESS && Allowed == TRUE);
    SetValue(DRIVER_KEY, L"Other", REG_DWORD, &Zero, sizeof(Zero));
    HOST_CHECK(GetCommandConsoleLaunchingPermission(&Allowed) == STATUS_SUCCESS && Allowed == TRUE);
    CheckNothingLeft("no value");
    SetValue(DRIVER_KEY, L"DisableCmdSessions", REG_DWORD, &Zero, sizeof(Zero));
    HOST_CHECK(GetCommandConsoleLaunchingPermission(&Allowed) == STATUS_SUCCESS && Allowed == FALSE);
    CheckNothingLeft("disabled");
}

static VOID PermissionNoMemory(VOID)
{
    static const ULONG One = 1;
    BOOLEAN Allowed = 2;

    Reset(1);
    SetValue(DRIVER_KEY, L"DisableCmdSessions", REG_DWORD, &One, sizeof(One));
    HOST_CHECK_MSG(GetCommandConsoleLaunchingPermission(&Allowed) == STATUS_NO_MEMORY, "the wrong status without memory");
    HOST_CHECK(Allowed == TRUE);
    CheckNothingLeft("no memory");
}

static NTSTATUS Impose(ULONG StartType, ULONG Length)
{
    static ULONG Start;

    Reset(0);
    Start = StartType;
    SetValue(SERVICE_KEY, L"Start", REG_DWORD, &Start, Length);
    return ImposeSacCmdServiceStartTypePolicy();
}

static VOID StartTypes(VOID)
{
    static const ULONG Kept[] = { SERVICE_SYSTEM_START, SERVICE_AUTO_START, SERVICE_DISABLED };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Kept); i++)
    {
        HOST_CHECK(Impose(Kept[i], sizeof(ULONG)) == STATUS_SUCCESS && Writes == 0);
        CheckNothingLeft("a start type to keep");
    }
    HOST_CHECK(Impose(SERVICE_DEMAND_START, sizeof(ULONG)) == STATUS_SUCCESS);
    HOST_CHECK(Writes == 1 && Written == SERVICE_AUTO_START);
    CheckNothingLeft("a service started on demand");
}

static VOID FailedWrite(VOID)
{
    static const ULONG Start = SERVICE_DEMAND_START;

    Reset(0);
    WriteStatus = STATUS_ACCESS_DENIED;
    SetValue(SERVICE_KEY, L"Start", REG_DWORD, &Start, sizeof(Start));
    HOST_CHECK(ImposeSacCmdServiceStartTypePolicy() == STATUS_ACCESS_DENIED && Writes == 1);
    CheckNothingLeft("a failed write");
}

static VOID FailedRead(VOID)
{
    static const ULONG Start = SERVICE_DEMAND_START;
    BOOLEAN Allowed = 2;

    Reset(0);
    ReadStatus = STATUS_KEY_DELETED;
    SetValue(SERVICE_KEY, L"Start", REG_DWORD, &Start, sizeof(Start));
    SetValue(DRIVER_KEY, L"DisableCmdSessions", REG_DWORD, &Start, sizeof(Start));
    HOST_CHECK(ImposeSacCmdServiceStartTypePolicy() == STATUS_KEY_DELETED && Writes == 0);
    CheckNothingLeft("a start type that cannot be read");
    HOST_CHECK(GetCommandConsoleLaunchingPermission(&Allowed) == STATUS_KEY_DELETED && Allowed == TRUE);
    CheckNothingLeft("a permission that cannot be read");
}

static VOID ReadOnlyService(VOID)
{
    static const ULONG Start = SERVICE_DEMAND_START;

    Reset(0);
    DeniedAccess = KEY_SET_VALUE;
    SetValue(SERVICE_KEY, L"Start", REG_DWORD, &Start, sizeof(Start));
    HOST_CHECK(ImposeSacCmdServiceStartTypePolicy() == STATUS_ACCESS_DENIED && Writes == 0);
    CheckNothingLeft("a service that cannot be changed");
}

static VOID NoService(VOID)
{
    Reset(0);
    HOST_CHECK(ImposeSacCmdServiceStartTypePolicy() == STATUS_OBJECT_NAME_NOT_FOUND && Writes == 0);
}

static VOID BootStart(VOID)
{
    HOST_CHECK(Impose(SERVICE_BOOT_START, sizeof(ULONG)) == STATUS_SUCCESS && Writes == 0);
}

static VOID ShortValue(VOID)
{
    HOST_CHECK(Impose(SERVICE_DEMAND_START, 1) == STATUS_UNSUCCESSFUL && Writes == 0);
    CheckNothingLeft("a short value");
}

int main(void)
{
    Permission();
    PermissionNoMemory();
    StartTypes();
    FailedWrite();
    FailedRead();
    ReadOnlyService();
    NoService();
    BootStart();
    ShortValue();
    return HOST_CHECK_DONE();
}
