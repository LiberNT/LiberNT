/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise unloading after both successful and failed driver initialization
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>

DRIVER_INITIALIZE DriverEntry;

static
VOID
NTAPI
Unload(PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);
}

NTSTATUS
NTAPI
DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING Fail = RTL_CONSTANT_STRING(L"\\Driver\\KmtUnloadFail");

    UNREFERENCED_PARAMETER(RegistryPath);
    if (RtlEqualUnicodeString(&DriverObject->DriverName, &Fail, TRUE))
        return STATUS_UNSUCCESSFUL;

    DriverObject->DriverUnload = Unload;
    return STATUS_SUCCESS;
}
