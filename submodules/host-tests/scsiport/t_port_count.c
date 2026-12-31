/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     The number of SCSI ports of the system changes only by atomic updates
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/port/scsiport/scsiport.h"
#include <hostatomic.h>
#include "drivers/storage/port/scsiport/fdo.c"
#include <hostrt.h>

static CONFIGURATION_INFORMATION Configuration;

PCONFIGURATION_INFORMATION NTAPI IoGetConfigurationInformation(VOID)
{
    return &Configuration;
}

NTSTATUS NTAPI IoCreateSymbolicLink(PUNICODE_STRING SymbolicLinkName, PUNICODE_STRING DeviceName)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoDeleteSymbolicLink(PUNICODE_STRING SymbolicLinkName)
{
    return STATUS_SUCCESS;
}

NTSTATUS RegistryInitAdapterKey(PSCSI_PORT_DEVICE_EXTENSION DeviceExtension)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoRegisterDeviceInterface(PDEVICE_OBJECT Pdo, const GUID *InterfaceClassGuid,
                                         PUNICODE_STRING ReferenceString, PUNICODE_STRING SymbolicLinkName)
{
    return STATUS_UNSUCCESSFUL;
}

VOID NTAPI IoStartTimer(PDEVICE_OBJECT DeviceObject)
{
}

VOID NTAPI IoStopTimer(PDEVICE_OBJECT DeviceObject)
{
}

VOID NTAPI IoDeleteDevice(PDEVICE_OBJECT DeviceObject)
{
}

static VOID Check(PCSTR Change, ULONG Expected)
{
    HOST_CHECK_MSG(Configuration.ScsiPortCount == Expected, "%s left the count at %u, not %u", Change,
                   (unsigned)Configuration.ScsiPortCount, (unsigned)Expected);
    HOST_CHECK_MSG(HostAtomicOnly(), "%s wrote the whole count, over the change of another driver", Change);
    HostAtomicWatch(&Configuration.ScsiPortCount);
}

int main(void)
{
    static DEVICE_OBJECT DeviceObject;
    static SCSI_PORT_DEVICE_EXTENSION Extension;

    Configuration.ScsiPortCount = 3;
    HostAtomicWatch(&Configuration.ScsiPortCount);
    Extension.Common.DeviceObject = &DeviceObject;
    KeInitializeSpinLock(&Extension.SpinLock);
    KeInitializeTimer(&Extension.MiniportTimer);

    HOST_CHECK(NT_SUCCESS(FdoStartAdapter(&Extension)));
    Check("starting an adapter", 4);
    HOST_CHECK(Extension.DeviceStarted);
    FdoRemoveAdapter(&Extension);
    Check("removing an adapter", 3);
    return HOST_CHECK_DONE();
}
