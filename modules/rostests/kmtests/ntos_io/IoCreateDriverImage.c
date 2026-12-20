/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A driver made by IoCreateDriver starts at the image of its initialization routine
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

NTSTATUS NTAPI IoCreateDriver(_In_opt_ PUNICODE_STRING DriverName, _In_ PDRIVER_INITIALIZE InitializationFunction);

typedef struct _CREATED_DRIVER_STATE
{
    ULONG Calls;
    PDRIVER_OBJECT DriverObject;
    PUNICODE_STRING RegistryPath;
    CSHORT Type;
    CSHORT Size;
    ULONG Flags;
    PVOID DriverStart;
    ULONG DriverSize;
    PVOID DriverSection;
    PDRIVER_EXTENSION DriverExtension;
    PUNICODE_STRING HardwareDatabase;
    PDRIVER_INITIALIZE DriverInit;
    PDRIVER_UNLOAD DriverUnload;
} CREATED_DRIVER_STATE;

static CREATED_DRIVER_STATE Created;

static
NTSTATUS
NTAPI
CreatedDriverInitialize(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_opt_ PUNICODE_STRING RegistryPath)
{
    Created.Calls++;
    Created.DriverObject = DriverObject;
    Created.RegistryPath = RegistryPath;
    Created.Type = DriverObject->Type;
    Created.Size = DriverObject->Size;
    Created.Flags = DriverObject->Flags;
    Created.DriverStart = DriverObject->DriverStart;
    Created.DriverSize = DriverObject->DriverSize;
    Created.DriverSection = DriverObject->DriverSection;
    Created.DriverExtension = DriverObject->DriverExtension;
    Created.HardwareDatabase = DriverObject->HardwareDatabase;
    Created.DriverInit = DriverObject->DriverInit;
    Created.DriverUnload = DriverObject->DriverUnload;
    return STATUS_SUCCESS;
}

START_TEST(IoCreateDriverImage)
{
    NTSTATUS Status;

    if (KmtDriverObject == NULL || KmtDriverObject->DriverStart == NULL)
    {
        skip(FALSE, "the test driver's own image start is not known\n");
        return;
    }

    RtlZeroMemory(&Created, sizeof(Created));
    Status = IoCreateDriver(NULL, CreatedDriverInitialize);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Created.Calls, 1UL);
    if (Created.Calls != 1)
        return;

    ok_eq_pointer(Created.RegistryPath, NULL);
    ok_eq_int(Created.Type, IO_TYPE_DRIVER);
    ok_eq_int(Created.Size, (int)sizeof(DRIVER_OBJECT));
    ok_eq_hex(Created.Flags, (ULONG)DRVO_BUILTIN_DRIVER);
    ok_eq_pointer(Created.DriverStart, KmtDriverObject->DriverStart);
    ok_eq_ulong(Created.DriverSize, 0UL);
    ok_eq_pointer(Created.DriverSection, NULL);
    ok_eq_pointer(Created.DriverExtension, (PDRIVER_EXTENSION)(Created.DriverObject + 1));
    ok_eq_pointer(Created.HardwareDatabase, NULL);
    ok_eq_pointer(Created.DriverInit, CreatedDriverInitialize);
    ok_eq_pointer(Created.DriverUnload, NULL);
    if (Created.DriverExtension != NULL)
        ok_eq_pointer(Created.DriverExtension->DriverObject, Created.DriverObject);

    ok_eq_pointer(Created.DriverObject->DriverStart, KmtDriverObject->DriverStart);
    ok_eq_pointer(Created.DriverObject->HardwareDatabase, NULL);
}
