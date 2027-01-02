/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Driver that has an AddDevice routine when its service key asks for one, and records its unload
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <ntddk.h>

static WCHAR ServicePath[256];

static VOID NTAPI FixtureUnload(PDRIVER_OBJECT DriverObject)
{
    ULONG Value = 1;

    UNREFERENCED_PARAMETER(DriverObject);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE, ServicePath, L"Unloaded", REG_DWORD, &Value, sizeof(Value));
}

static NTSTATUS NTAPI FixtureAddDevice(PDRIVER_OBJECT DriverObject, PDEVICE_OBJECT Pdo)
{
    UNREFERENCED_PARAMETER(DriverObject);
    UNREFERENCED_PARAMETER(Pdo);
    return STATUS_NO_SUCH_DEVICE;
}

NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    RTL_QUERY_REGISTRY_TABLE Query[2];
    ULONG Pnp = 0;
    NTSTATUS Status;

    if (RegistryPath->Length >= sizeof(ServicePath))
        return STATUS_NAME_TOO_LONG;
    RtlCopyMemory(ServicePath, RegistryPath->Buffer, RegistryPath->Length);
    ServicePath[RegistryPath->Length / sizeof(WCHAR)] = UNICODE_NULL;

    RtlZeroMemory(Query, sizeof(Query));
    Query[0].Flags = RTL_QUERY_REGISTRY_DIRECT | RTL_QUERY_REGISTRY_TYPECHECK | RTL_QUERY_REGISTRY_REQUIRED;
    Query[0].Name = L"Pnp";
    Query[0].EntryContext = &Pnp;
    Query[0].DefaultType = (REG_DWORD << RTL_QUERY_REGISTRY_TYPECHECK_SHIFT) | REG_NONE;
    Status = RtlQueryRegistryValues(RTL_REGISTRY_ABSOLUTE, ServicePath, Query, NULL, NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    DriverObject->DriverUnload = FixtureUnload;
    if (Pnp)
        DriverObject->DriverExtension->AddDevice = FixtureAddDevice;
    return STATUS_SUCCESS;
}
