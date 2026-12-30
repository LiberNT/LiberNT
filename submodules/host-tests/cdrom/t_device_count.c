/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     The number of CD-ROM drives of the system changes only by atomic updates
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <wdf.h>
#include "drivers/storage/class/cdrom/cdrom.h"
#include <hostatomic.h>
#include <hostwdf.h>
#include <hostrt.h>

#define READY(Name) NTSTATUS Name(PCDROM_DEVICE_EXTENSION DeviceExtension) { return STATUS_SUCCESS; }
#define NOTHING(Name) VOID Name(PCDROM_DEVICE_EXTENSION DeviceExtension) { }

READY(DeviceRetrieveDescriptorsAndTransferLength)
READY(DeviceInitAllocateBuffers)
READY(DeviceInitializeHotplugInfo)
READY(DeviceCacheDeviceInquiryData)
READY(DeviceInitializeMediaChangeDetection)
READY(DeviceInitMmcContext)
READY(DeviceInitializeZPODD)
READY(DeviceEnableMainTimer)
NOTHING(DeviceRetrieveHackFlagsFromRegistry)
NOTHING(DeviceScanSpecialDevices)
NOTHING(ScratchBuffer_Deallocate)
NOTHING(DeviceReleaseMcnResources)
NOTHING(DeviceReleaseZPODDResources)

static CONFIGURATION_INFORMATION Configuration;
static CDROM_DEVICE_EXTENSION Extension;
CDROM_SCAN_FOR_SPECIAL_INFO CdRomBadItems[1];

void StorDebugPrint(int DebugPrintLevel, DEBUG_FLAGS DebugPrintFlags, PCCHAR DebugMessage, ...)
{
}

PCONFIGURATION_INFORMATION NTAPI IoGetConfigurationInformation(VOID)
{
    return &Configuration;
}

NTSTATUS DeviceRetrieveScsiAddress(PCDROM_DEVICE_EXTENSION DeviceExtension, PSCSI_ADDRESS ScsiAddress)
{
    return STATUS_SUCCESS;
}

VOID DeviceGetParameter(PCDROM_DEVICE_EXTENSION DeviceExtension, PWSTR SubkeyName, PWSTR ParameterName,
                        PULONG ParameterValue)
{
}

VOID DeviceScanForSpecial(PCDROM_DEVICE_EXTENSION DeviceExtension, CDROM_SCAN_FOR_SPECIAL_INFO DeviceList[],
                          PCDROM_SCAN_FOR_SPECIAL_HANDLER Function)
{
}

VOID DeviceHackFlagsScan(PCDROM_DEVICE_EXTENSION DeviceExtension, ULONG_PTR Data)
{
}

NTSTATUS MediaReadCapacity(WDFDEVICE Device)
{
    return STATUS_NO_MEDIA_IN_DEVICE;
}

NTSTATUS DeviceInitializeDvd(WDFDEVICE Device)
{
    return STATUS_SUCCESS;
}

NTSTATUS DeviceIsPortable(PCDROM_DEVICE_EXTENSION DeviceExtension, PBOOLEAN IsPortable)
{
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS DeviceClaimRelease(PCDROM_DEVICE_EXTENSION DeviceExtension, BOOLEAN Release)
{
    return STATUS_SUCCESS;
}

VOID DeviceDeallocateMmcResources(WDFDEVICE Device)
{
}

static PVOID GetExtension(PWDF_DRIVER_GLOBALS Globals, WDFOBJECT Handle, PCWDF_OBJECT_CONTEXT_TYPE_INFO TypeInfo)
{
    return &Extension;
}

static VOID PurgeQueue(PWDF_DRIVER_GLOBALS Globals, WDFQUEUE Queue, PFN_WDF_IO_QUEUE_STATE Complete, WDFCONTEXT Context)
{
}

#include "cdrom_start_code.h"
#include "cdrom_remove_code.h"

static VOID Check(PCSTR Change, ULONG Expected)
{
    HOST_CHECK_MSG(Configuration.CdRomCount == Expected, "%s left the count at %u, not %u", Change,
                   (unsigned)Configuration.CdRomCount, (unsigned)Expected);
    HOST_CHECK_MSG(HostAtomicOnly(), "%s wrote the whole count, over the change of another driver", Change);
    HostAtomicWatch(&Configuration.CdRomCount);
}

int main(void)
{
    static DEVICE_OBJECT DeviceObject;
    WDFDEVICE Device = (WDFDEVICE)&DeviceObject;

    HostWdfSet(WdfObjectGetTypedContextWorker, GetExtension);
    HostWdfSet(WdfIoQueuePurge, PurgeQueue);
    Extension.DeviceObject = &DeviceObject;
    Extension.PrivateFdoData = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Extension.PrivateFdoData), 'tseT');
    Configuration.CdRomCount = 3;
    HostAtomicWatch(&Configuration.CdRomCount);

    DeviceEvtSelfManagedIoInit(Device);
    HOST_CHECK(Extension.IsInitialized);
    Check("starting a drive", 4);
    DeviceEvtSelfManagedIoCleanup(Device);
    Check("removing a drive", 3);
    return HOST_CHECK_DONE();
}
