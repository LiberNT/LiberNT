/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A child removed while another port of the hub is unplugged leaves both PDOs on the hub's list
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbhub/usbhub.h"
#include <hostrace.h>
#include "drivers/usb/usbhub/pnp.c"
#include "drivers/usb/usbhub/usbhub.c"
#include <hostrt.h>

static USBHUB_FDO_EXTENSION Hub;
static USBHUB_PORT_DATA Ports[2];
static USBHUB_PORT_PDO_EXTENSION Children[2];
static USB_HUB_DESCRIPTOR Descriptor = { .bNumberOfPorts = 2, .bDescriptorType = USB_20_HUB_DESCRIPTOR_TYPE };
static DEVICE_OBJECT HubFdo, HubPdo, Pdos[2];
static int Unplugs;

PIRP NTAPI IoBuildDeviceIoControlRequest(ULONG IoControlCode, PDEVICE_OBJECT DeviceObject, PVOID InputBuffer,
                                         ULONG InputBufferLength, PVOID OutputBuffer, ULONG OutputBufferLength,
                                         BOOLEAN InternalDeviceIoControl, PKEVENT Event, PIO_STATUS_BLOCK IoStatusBlock)
{
    PIRP Irp = IoAllocateIrp(DeviceObject->StackSize, FALSE);

    Irp->UserEvent = Event;
    Irp->UserIosb = IoStatusBlock;
    return Irp;
}

VOID NTAPI IoInvalidateDeviceRelations(PDEVICE_OBJECT DeviceObject, DEVICE_RELATION_TYPE Type)
{
}

/* The hub's port driver answers every request with success */
NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    IoSetNextIrpStackLocation(Irp);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static VOID UnplugPort2(VOID)
{
    USB_PORT_STATUS_AND_CHANGE Status = { 0 };

    Unplugs++;
    Status.PortChange.Usb20PortChange.ConnectStatusChange = 1;
    USBH_ProcessPortStateChange(&Hub, 2, &Status);
}

int main(void)
{
    PLIST_ENTRY Entry;
    int Index, Count = 0;

    HubFdo.DeviceExtension = &Hub;
    Hub.Common.SelfDevice = &HubFdo;
    Hub.LowerDevice = &HubPdo;
    Hub.LowerPDO = &HubPdo;
    HubPdo.StackSize = 1;
    ExInitializeFastMutex(&USBH_SerialNumberMutex);
    InitializeListHead(&USBH_SerialNumberList);
    KeInitializeSpinLock(&Hub.RelationsWorkerSpinLock);
    InitializeListHead(&Hub.PdoList);
    Hub.CurrentPowerState.DeviceState = PowerDeviceD0;
    Hub.PortData = Ports;
    Hub.HubDescriptor = &Descriptor;
    for (Index = 0; Index < 2; Index++)
    {
        Pdos[Index].DeviceExtension = &Children[Index];
        Children[Index].Common.SelfDevice = &Pdos[Index];
        Children[Index].HubExtension = &Hub;
        Children[Index].PortNumber = Index + 1;
        Children[Index].EnumFlags = USBHUB_ENUM_FLAG_DEVICE_PRESENT;
        Ports[Index].DeviceObject = &Pdos[Index];
        Ports[Index].ConnectionStatus = DeviceConnected;
    }
    Children[0].PortPdoFlags = USBHUB_PDO_FLAG_DELETE_PENDING;
    HostRaceList = &Hub.PdoList;
    HostRaceLock = &Hub.RelationsWorkerSpinLock;
    HostRaceRoutine = UnplugPort2;

    USBH_PdoRemoveDevice(&Children[0], &Hub);

    for (Entry = Hub.PdoList.Flink; Entry != &Hub.PdoList && Count < 3; Entry = Entry->Flink)
    {
        HOST_CHECK_MSG(Entry->Flink->Blink == Entry, "the PDO list is not linked both ways");
        Count++;
    }
    HOST_CHECK_MSG(Unplugs == 1 && !Ports[0].DeviceObject && !Ports[1].DeviceObject,
                   "the ports kept their devices: %p and %p", Ports[0].DeviceObject, Ports[1].DeviceObject);
    HOST_CHECK_MSG(Count == 2, "%d of the 2 removed PDOs are on the hub's list", Count);
    return HOST_CHECK_DONE();
}
