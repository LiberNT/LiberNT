/*
 * PROJECT:     LiberNT Special Administration Console Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Registry values, and the policy for command sessions kept in them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sacdrv.h"
#include "registry.h"

#define SERVICES_KEY L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\"

static
NTSTATUS
OpenKey(
    _In_ PCWSTR KeyName,
    _In_ ACCESS_MASK Access,
    _Out_ PHANDLE Key)
{
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Name;

    RtlInitUnicodeString(&Name, KeyName);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    return ZwOpenKey(Key, Access, &Attributes);
}

NTSTATUS
SacQueryRegistryValue(
    _In_ PCWSTR KeyName,
    _In_ PCWSTR ValueName,
    _Out_ PKEY_VALUE_PARTIAL_INFORMATION *Information)
{
    PKEY_VALUE_PARTIAL_INFORMATION Buffer = NULL;
    UNICODE_STRING Name;
    NTSTATUS Status;
    ULONG Length;
    HANDLE Key;

    *Information = NULL;

    Status = OpenKey(KeyName, KEY_READ, &Key);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlInitUnicodeString(&Name, ValueName);
    Status = ZwQueryValueKey(Key, &Name, KeyValuePartialInformation, NULL, 0, &Length);
    if (Status == STATUS_BUFFER_TOO_SMALL || Status == STATUS_BUFFER_OVERFLOW)
    {
        Buffer = SacAllocatePool(Length + sizeof(ULONG), GLOBAL_BLOCK_TAG);
        if (Buffer)
            Status = ZwQueryValueKey(Key, &Name, KeyValuePartialInformation, Buffer, Length, &Length);
        else
            Status = STATUS_NO_MEMORY;
    }

    ZwClose(Key);

    if (NT_SUCCESS(Status))
        *Information = Buffer;
    else if (Buffer)
        SacFreePool(Buffer);

    return Status;
}

NTSTATUS
NTAPI
GetCommandConsoleLaunchingPermission(
    _Out_ PBOOLEAN Permission)
{
    PKEY_VALUE_PARTIAL_INFORMATION Disabled;
    NTSTATUS Status;

    *Permission = TRUE;

    Status = SacQueryRegistryValue(SERVICES_KEY L"sacdrv", L"DisableCmdSessions", &Disabled);
    if (Status == STATUS_OBJECT_NAME_NOT_FOUND)
        return STATUS_SUCCESS;

    if (NT_SUCCESS(Status))
    {
        *Permission = FALSE;
        SacFreePool(Disabled);
    }

    return Status;
}

NTSTATUS
NTAPI
ImposeSacCmdServiceStartTypePolicy(VOID)
{
    UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"Start");
    PKEY_VALUE_PARTIAL_INFORMATION Information;
    ULONG StartType;
    NTSTATUS Status;
    HANDLE Key;

    Status = SacQueryRegistryValue(SERVICES_KEY L"sacsvr", ValueName.Buffer, &Information);
    if (!NT_SUCCESS(Status))
        return Status;

    if (Information->DataLength < sizeof(StartType))
    {
        SacFreePool(Information);
        return STATUS_UNSUCCESSFUL;
    }

    RtlCopyMemory(&StartType, Information->Data, sizeof(StartType));
    SacFreePool(Information);

    if (StartType != SERVICE_DEMAND_START)
        return STATUS_SUCCESS;

    Status = OpenKey(SERVICES_KEY L"sacsvr", KEY_WRITE, &Key);
    if (!NT_SUCCESS(Status))
        return Status;

    StartType = SERVICE_AUTO_START;
    Status = ZwSetValueKey(Key, &ValueName, 0, REG_DWORD, &StartType, sizeof(StartType));
    ZwClose(Key);
    return Status;
}
