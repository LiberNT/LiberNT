/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The scan of the hardware database for a SCSI adapter closes every key it opens
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/port/scsiport/scsiport.c"
#include <hostrt.h>

static UNICODE_STRING Database = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\Hardware\\Description\\System");
static ULONG ExistingAdapters;
static int OpenKeys, Parsed;

NTSTATUS NTAPI ZwOpenKey(PHANDLE KeyHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes)
{
    ULONG Adapter;

    for (Adapter = 0; Adapter < ExistingAdapters; Adapter++)
    {
        WCHAR Name[32];

        _swprintf(Name, L"ScsiAdapter\\%lu", Adapter);
        if (!ObjectAttributes->RootDirectory || !wcscmp(ObjectAttributes->ObjectName->Buffer, Name))
        {
            OpenKeys++;
            *KeyHandle = (HANDLE)(ULONG_PTR)4;
            return STATUS_SUCCESS;
        }
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    OpenKeys--;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwEnumerateValueKey(HANDLE KeyHandle, ULONG Index, KEY_VALUE_INFORMATION_CLASS KeyValueInformationClass,
                                   PVOID KeyValueInformation, ULONG Length, PULONG ResultLength)
{
    Parsed++;
    return STATUS_NO_MORE_ENTRIES;
}

NTSTATUS NTAPI IoQueryDeviceDescription(PINTERFACE_TYPE BusType, PULONG BusNumber, PCONFIGURATION_TYPE ControllerType,
                                        PULONG ControllerNumber, PCONFIGURATION_TYPE PeripheralType,
                                        PULONG PeripheralNumber, PIO_QUERY_DEVICE_ROUTINE CalloutRoutine, PVOID Context)
{
    *(PBOOLEAN)Context = TRUE;
    return STATUS_SUCCESS;
}

static NTSTATUS Scan(ULONG Adapters, PCONFIGURATION_INFO Info)
{
    static DRIVER_OBJECT Driver = { .HardwareDatabase = &Database };
    static DEVICE_OBJECT DeviceObject = { .DriverObject = &Driver };
    static SCSI_PORT_DEVICE_EXTENSION Extension;
    static HW_INITIALIZATION_DATA HwInitData;
    PORT_CONFIGURATION_INFORMATION Config;

    Extension.Common.DeviceObject = &DeviceObject;
    HwInitData.AdapterInterfaceType = Internal;
    RtlZeroMemory(&Config, sizeof(Config));
    Config.AdapterInterfaceType = Internal;
    RtlZeroMemory(Info, sizeof(*Info));
    Info->BusNumber = 5;
    ExistingAdapters = Adapters;
    OpenKeys = Parsed = 0;
    return SpiCreatePortConfig(&Extension, &HwInitData, Info, &Config, FALSE);
}

int main(void)
{
    CONFIGURATION_INFO Info;
    NTSTATUS Status;

    Status = Scan(2, &Info);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Parsed == 1 && Info.AdapterNumber == 1 && !Info.BusNumber,
                   "the scan did not go on from the adapter of the last pass to the next: 0x%08X", (unsigned)Status);
    HOST_CHECK_MSG(!OpenKeys, "the scan that found an adapter left %d keys open", OpenKeys);

    Status = Scan(1, &Info);
    HOST_CHECK_MSG(Status == STATUS_DEVICE_DOES_NOT_EXIST && !Parsed,
                   "the scan that ran out of adapters returned 0x%08X", (unsigned)Status);
    HOST_CHECK_MSG(!OpenKeys, "the scan that ran out of adapters left %d keys open", OpenKeys);
    return HOST_CHECK_DONE();
}
