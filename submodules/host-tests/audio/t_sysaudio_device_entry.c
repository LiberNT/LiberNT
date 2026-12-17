/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     sysaudio refuses a virtual device that is gone and a pin on a handle that selected no device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/wdm/audio/sysaudio/deviface.c"
#include "drivers/wdm/audio/sysaudio/control.c"
#include "drivers/wdm/audio/sysaudio/pin.c"
#include <hostrt.h>

static SYSAUDIODEVEXT Extension;
static FILE_OBJECT Filter, Pin;
static DEVICE_OBJECT Device;

static PIRP NewIrp(PFILE_OBJECT FileObject)
{
    static UCHAR Buffer[sizeof(IRP) + sizeof(IO_STACK_LOCATION)];
    PIRP Irp = (PIRP)Buffer;

    HostInitializeIrp(Irp, sizeof(Buffer), 1);
    IoGetCurrentIrpStackLocation(Irp)->FileObject = FileObject;
    HostCompletedIrps = 0;
    return Irp;
}

static NTSTATUS Query(ULONG Id, ULONG Index, PVOID Output, ULONG Length)
{
    static struct { KSPROPERTY Property; ULONG Index; } Input;
    PIRP Irp = NewIrp(&Filter);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    Input.Property.Set = KSPROPSETID_Sysaudio;
    Input.Property.Id = Id;
    Input.Property.Flags = KSPROPERTY_TYPE_GET;
    Input.Index = Index;
    Stack->Parameters.DeviceIoControl.InputBufferLength = sizeof(Input);
    Stack->Parameters.DeviceIoControl.OutputBufferLength = Length;
    Stack->Parameters.DeviceIoControl.Type3InputBuffer = &Input;
    Irp->UserBuffer = Output;
    return SysAudioHandleProperty(&Device, Irp);
}

int main(void)
{
    static WCHAR Name[] = L"\\\\?\\audio", Output[256];
    static KSAUDIO_DEVICE_ENTRY First;
    PVOID Before = &Device;
    NTSTATUS Status;
    PIRP Irp;

    InitializeListHead(&Extension.KsAudioDeviceList);
    InsertTailList(&Extension.KsAudioDeviceList, &First.Entry);
    Device.DeviceExtension = &Extension;
    Pin.RelatedFileObject = &Filter;

    Extension.NumberOfKsAudioDevices = 1;
    Filter.FsContext = Before;
    Irp = NewIrp(&Filter);
    Status = SysAudioOpenVirtualDevice(Irp, 0, &Extension);
    HOST_CHECK(Status == STATUS_SUCCESS && Filter.FsContext == &First);

    /* The second device is unlinked before the count goes down */
    Extension.NumberOfKsAudioDevices = 2;
    Filter.FsContext = Before;
    Irp = NewIrp(&Filter);
    Status = SysAudioOpenVirtualDevice(Irp, 1, &Extension);
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER, "a device that is gone was opened with 0x%08x", (unsigned)Status);
    HOST_CHECK_MSG(Filter.FsContext == Before, "a device that is gone replaced the selected one");

    First.DeviceName.Buffer = Name;
    First.DeviceName.Length = sizeof(Name) - sizeof(WCHAR);
    HOST_CHECK(Query(KSPROPERTY_SYSAUDIO_DEVICE_INTERFACE_NAME, 0, Output, sizeof(Output)) == STATUS_SUCCESS &&
               !wcscmp(Output, Name));
    Status = Query(KSPROPERTY_SYSAUDIO_DEVICE_INTERFACE_NAME, 1, Output, sizeof(Output));
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER, "the name of a device that is gone gave 0x%08x", (unsigned)Status);
    Status = Query(KSPROPERTY_SYSAUDIO_COMPONENT_ID, 1, Output, sizeof(Output));
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER, "the component of a device that is gone gave 0x%08x", (unsigned)Status);

    Filter.FsContext = NULL;
    Irp = NewIrp(&Pin);
    Status = DispatchCreateSysAudioPin(&Device, Irp);
    HOST_CHECK_MSG(Status == STATUS_INVALID_DEVICE_REQUEST && Irp->IoStatus.Status == Status,
                   "a pin on a handle without a device gave 0x%08x", (unsigned)Status);
    HOST_CHECK(HostCompletedIrps == 1 && !Pin.FsContext);
    return HOST_CHECK_DONE();
}
