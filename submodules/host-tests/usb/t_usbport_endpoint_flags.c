/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The flags of a USB endpoint change only by atomic updates
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbport/usbport.h"
#include <hostatomic.h>
#include "usbport_endpoint.h"
#include "drivers/usb/usbport/abort.c"
#include "drivers/usb/usbport/complete.c"
#include "drivers/usb/usbport/irpqueue.c"
#include "drivers/usb/usbport/queue.c"
#include "drivers/usb/usbport/piperequest.c"
#include "drivers/usb/usbport/async.c"
#include "drivers/usb/usbport/miniport.c"
#include "drivers/usb/usbport/services.c"
#include "drivers/usb/usbport/buffer.c"
#include "drivers/usb/usbport/bounce.c"
#include "drivers/usb/usbport/transfer.c"
#include "drivers/usb/usbport/map.c"
#include "drivers/usb/usbport/timer.c"
#include "drivers/usb/usbport/ttclear.c"
#include "drivers/usb/usbport/idle.c"
#include "drivers/usb/usbport/companion.c"
#include "drivers/usb/usbport/interrupt.c"
#include "drivers/usb/usbport/worker.c"
#include <hostrt.h>

static USBPORT_ENDPOINT Endpoint;

static MPSTATUS NTAPI OpenEndpoint(PVOID MiniPortExtension, PUSBPORT_ENDPOINT_PROPERTIES Properties, PVOID MiniPortEndpoint)
{
    return 0;
}

static VOID NTAPI CloseEndpoint(PVOID MiniPortExtension, PVOID MiniPortEndpoint, BOOLEAN IsDoDisablePeriodic)
{
}

static VOID NTAPI SetEndpointStatus(PVOID MiniPortExtension, PVOID MiniPortEndpoint, ULONG Status)
{
}

static VOID Check(const char *Change, ULONG Set, ULONG Clear)
{
    HOST_CHECK_MSG((Endpoint.Flags & (Set | Clear)) == Set, "%s left the flags at 0x%X", Change, (unsigned)Endpoint.Flags);
    HOST_CHECK_MSG(HostAtomicOnly(), "%s wrote the whole flags word, over the change of another context", Change);
    HostAtomicWatch(&Endpoint.Flags);
}

int main(void)
{
    static USBPORT_DEVICE_EXTENSION Extension;
    static USBPORT_MINIPORT_INTERFACE Interface;
    static USBPORT_DEVICE_HANDLE Device;
    static USBPORT_PIPE_HANDLE Pipe;
    static USBPORT_TRANSFER Transfer;
    static DEVICE_OBJECT Fdo;
    static URB Submit, Reset;

    Fdo.DeviceExtension = &Extension;
    Extension.MiniPortInterface = &Interface;
    Extension.Flags = USBPORT_FLAG_HC_SUSPEND;
    InitializeListHead(&Extension.EndpointList);
    InitializeListHead(&Extension.EndpointClosedList);
    KeInitializeSpinLock(&Extension.EndpointListSpinLock);
    KeInitializeSpinLock(&Extension.MiniportSpinLock);
    KeInitializeSpinLock(&Extension.FlushPendingTransferSpinLock);
    Interface.Packet.OpenEndpoint = OpenEndpoint;
    Interface.Packet.CloseEndpoint = CloseEndpoint;
    Interface.Packet.SetEndpointStatus = SetEndpointStatus;
    Endpoint.FdoDevice = &Fdo;
    Endpoint.EndpointProperties.TransferType = USBPORT_TRANSFER_TYPE_BULK;
    KeInitializeSpinLock(&Endpoint.EndpointSpinLock);
    InitializeListHead(&Endpoint.PendingTransferList);
    InitializeListHead(&Endpoint.TransferList);
    InsertTailList(&Extension.EndpointList, &Endpoint.EndpointLink);
    InitializeListHead(&Device.PipeHandleList);
    InsertTailList(&Device.PipeHandleList, &Pipe.PipeLink);
    Pipe.Endpoint = &Endpoint;
    Endpoint.Flags = ENDPOINT_FLAG_CLOSED;
    HostAtomicWatch(&Endpoint.Flags);

    MiniportOpenEndpoint(&Fdo, &Endpoint);
    Check("opening the endpoint", ENDPOINT_FLAG_OPENED, ENDPOINT_FLAG_CLOSED);

    Reset.UrbHeader.UsbdDeviceHandle = &Device;
    Reset.UrbPipeRequest.PipeHandle = &Pipe;
    HOST_CHECK(USBPORT_HandleResetPipe(&Fdo, NULL, &Reset) == STATUS_SUCCESS);
    Check("resetting the pipe", ENDPOINT_FLAG_QUEUENE_EMPTY, 0);

    Transfer.Endpoint = &Endpoint;
    Transfer.Urb = &Submit;
    Submit.UrbHeader.UsbdDeviceHandle = &Device;
    Submit.UrbControlTransfer.hca.Reserved8[0] = &Transfer;
    Device.DeviceHandleLock = 1;
    USBPORT_QueueTransferUrb(&Submit);
    Check("submitting a transfer", 0, ENDPOINT_FLAG_QUEUENE_EMPTY);
    HOST_CHECK_MSG(Endpoint.PendingTransferList.Flink == &Transfer.TransferLink && !Device.DeviceHandleLock,
                   "the submitted transfer was not queued");

    USBPORT_NukeAllEndpoints(&Fdo);
    Check("nuking the endpoints", ENDPOINT_FLAG_NUKE, 0);

    MiniportCloseEndpoint(&Fdo, &Endpoint);
    Check("closing the endpoint", ENDPOINT_FLAG_CLOSED, ENDPOINT_FLAG_OPENED);
    return HOST_CHECK_DONE();
}
