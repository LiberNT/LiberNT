/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Device references when a file system grows between enumeration calls
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <hostrt.h>

#define FLT_TAG_GENERAL 'eGlF'

static DRIVER_OBJECT Driver;
static DEVICE_OBJECT Devices[16];
static ULONG Total, Calls;

NTSTATUS NTAPI
IoEnumerateDeviceObjectList(PDRIVER_OBJECT Owner, PDEVICE_OBJECT *List, ULONG Bytes, PULONG Count)
{
    ULONG Index;

    HOST_CHECK(Owner == &Driver);
    Calls++;
    if (List == NULL)
    {
        HOST_CHECK(Bytes == 0);
        *Count = 1;
        return STATUS_BUFFER_TOO_SMALL;
    }

    *Count = Total;
    for (Index = 0; Index < Total && Index < Bytes / sizeof(*List); Index++)
    {
        List[Index] = &Devices[Index];
        ObReferenceObject(List[Index]);
    }
    return Index == Total ? STATUS_SUCCESS : STATUS_BUFFER_TOO_SMALL;
}

NTSTATUS NTAPI
IoGetDiskDeviceObject(PDEVICE_OBJECT Volume, PDEVICE_OBJECT *Disk)
{
    UNREFERENCED_PARAMETER(Volume);
    UNREFERENCED_PARAMETER(Disk);
    return STATUS_NOT_FOUND;
}

#define FltpAttachToVolumeDevice(Volume, Storage, Filter, Mounted) HOST_CHECK(FALSE)
#include "volume_list.inc"

int main(void)
{
    ULONG Allocated = HostPoolAllocations, Freed = HostPoolFrees;
    LONG References = HostObjectReferences;

    Devices[0].DriverObject = &Driver;
    Total = 1;
    FltpEnumerateFileSystemVolumes(&Devices[0]);
    HOST_CHECK(Calls == 2);
    HOST_CHECK(HostObjectReferences == References);
    Total = RTL_NUMBER_OF(Devices);
    FltpEnumerateFileSystemVolumes(&Devices[0]);
    HOST_CHECK(Calls == 4);
    HOST_CHECK(HostObjectReferences == References);
    HOST_CHECK(HostPoolAllocations == Allocated + 2);
    HOST_CHECK(HostPoolFrees == Freed + 2);
    return HOST_CHECK_DONE();
}
