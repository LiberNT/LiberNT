/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The default pipe of a USB device is opened again for a new packet size or address, or is dead afterwards
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_fixture.h"
#include <pseh/pseh2.h>

#define USB3_FLAGS (USB_MINIPORT_FLAGS_USB3 | USB_MINIPORT_FLAGS_CLOSE_AT_PASSIVE)

static USBPORT_DEVICE_HANDLE Device;
static USBPORT_PIPE_HANDLE Pipe;
static PUSBPORT_ENDPOINT Endpoint;

static VOID Open(ULONG MiniportFlags)
{
    StartController(MiniportFlags, TOTAL_USB20_BUS_BANDWIDTH);
    InitDevice(&Device, UsbFullSpeed, 0);
    InitPipe(&Pipe, USB_ENDPOINT_TYPE_CONTROL, 0, 8, 0);
    Endpoint = OpenEndpointOf(&Device, &Pipe);
    Endpoint->EndpointProperties.MaxPacketSize = Endpoint->EndpointProperties.TotalMaxPacketSize = 64;
}

static VOID Close(const char *Name)
{
    ULONG Pass;

    USBPORT_RemovePipeHandle(&Device, &Pipe);
    SetStateOf(Endpoint, USBPORT_ENDPOINT_REMOVE);
    for (Pass = 0; Pass < 2; Pass++)
    {
        NextFrame();
        USBPORT_WorkerThreadHandler(&Fdo);
    }
    HOST_CHECK_MSG(!PoolBlocks && !Buffers && IsListEmpty(&Controller.Extension.EpStateChangeList),
                   "%s: %u blocks and %u buffers are left", Name, (unsigned)PoolBlocks, (unsigned)Buffers);
}

static VOID TestReopen(VOID)
{
    static const struct
    {
        const char *Name;
        ULONG MiniportFlags;
        ULONG Waits;
    } Cases[] =
    {
        { "a controller that needs a frame", 0, 1 },
        { "a controller that reports the state", USB_MINIPORT_FLAGS_ASYNC_ENDPOINT_STATE, 0 },
        { "a USB 3 controller", USB3_FLAGS, 0 },
    };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        Open(Cases[i].MiniportFlags);
        Device.LpmPolicyComputed = TRUE;
        Device.DeviceSpeed = UsbSuperSpeed;
        memset(Endpoint + 1, 0xCC, MINIPORT_ENDPOINT_SIZE);
        *(PULONG)(Endpoint + 1) = 0x4F50454E;
        HOST_CHECK(USBPORT_ReopenPipe(&Fdo, Endpoint) == STATUS_SUCCESS);
        HOST_CHECK_MSG(Waits == Cases[i].Waits, "%s: %u waits", Cases[i].Name, (unsigned)Waits);
        CHECK_CALLS("remove close-last query open activate ", Cases[i].Name);
        HOST_CHECK(((PULONG)(Endpoint + 1))[1] == 0 && ((PULONG)(Endpoint + 1))[MINIPORT_ENDPOINT_SIZE / 4 - 1] == 0);
        HOST_CHECK(Endpoint->LockCounter == -1 && StateOf(Endpoint) == USBPORT_ENDPOINT_ACTIVE && Buffers == 1);
        HOST_CHECK(Endpoint->EndpointProperties.BufferVA == Endpoint->HeaderBuffer->VirtualAddress);
        HOST_CHECK(Endpoint->EndpointProperties.Reserved3 == USBPORT_EP_LPM_VALID);
        HOST_CHECK((Endpoint->Flags & (ENDPOINT_FLAG_OPENED | ENDPOINT_FLAG_CLOSED | ENDPOINT_FLAG_NUKE)) == ENDPOINT_FLAG_OPENED);
        Close(Cases[i].Name);
    }

    Open(0);
    SetStateOf(Endpoint, USBPORT_ENDPOINT_PAUSED);
    NextFrame();
    Calls[0] = 0;
    HOST_CHECK(USBPORT_ReopenPipe(&Fdo, Endpoint) == STATUS_SUCCESS);
    CHECK_CALLS("remove close-last query open ", "a paused endpoint");
    Close("a paused endpoint");
}

/* Someone else works on the endpoint for two more milliseconds */
static VOID Release(VOID)
{
    HOST_CHECK(!Calls[0] && Endpoint->LockCounter == 0);
    if (Waits == 2)
    {
        USBPORT_ReleaseEndpointLock(Endpoint);
        WaitHook = NULL;
    }
}

static VOID NoChange(VOID)
{
}

static VOID TestWaits(VOID)
{
    Open(0);
    HOST_CHECK(InterlockedIncrement(&Endpoint->LockCounter) == 0);
    WaitHook = Release;
    HOST_CHECK(USBPORT_ReopenPipe(&Fdo, Endpoint) == STATUS_SUCCESS && Waits == 3 && Endpoint->LockCounter == -1);
    CHECK_CALLS("remove close-last query open activate ", "a busy endpoint");
    Close("a busy endpoint");

    Open(USB_MINIPORT_FLAGS_ASYNC_ENDPOINT_STATE);
    StateNeverChanges = TRUE;
    WaitHook = NoChange;
    HOST_CHECK(USBPORT_ReopenPipe(&Fdo, Endpoint) == STATUS_IO_TIMEOUT && Waits == 1000 && Endpoint->LockCounter == -1);
    CHECK_CALLS("remove ", "an endpoint that stays in the schedule");
    HOST_CHECK((Endpoint->Flags & ENDPOINT_FLAG_OPENED) && Buffers == 1);
    StateNeverChanges = FALSE;
    WaitHook = NULL;
    Close("an endpoint that stays in the schedule");
}

/* The old endpoint is closed and there is no new one: the caller has to know, and the miniport must hear no more of it */
static VOID TestNotReopened(ULONG MiniportFlags, MPSTATUS Answer, BOOLEAN NoBuffer, NTSTATUS Expected, const char *Name)
{
    PUSBPORT_TRANSFER Transfer;
    ULONG_PTR Miniport;
    NTSTATUS Status;
    URB Urb = { 0 };

    Open(MiniportFlags);
    OpenStatus = Answer;
    if (NoBuffer)
        FailBuffers = 0;
    Status = USBPORT_ReopenPipe(&Fdo, Endpoint);
    HOST_CHECK_MSG(Status == Expected, "%s: 0x%x, not 0x%x", Name, (unsigned)Status, (unsigned)Expected);
    CHECK_CALLS(NoBuffer ? "remove close-last query " : "remove close-last query open ", Name);
    HOST_CHECK(Endpoint->LockCounter == -1);
    HOST_CHECK_MSG(!NoBuffer || (!Endpoint->EndpointProperties.BufferVA && !Endpoint->EndpointProperties.BufferPA &&
                                 !Endpoint->EndpointProperties.BufferLength), "%s: the freed buffer is still known", Name);

    /* A transfer sent meanwhile ends */
    Transfer = USBPORT_AllocPoolWithTagDbg(NonPagedPool, sizeof(*Transfer) + sizeof(Miniport) * 8, USB_PORT_TAG, __FILE__, __LINE__);
    memset(Transfer, 0, sizeof(*Transfer));
    Transfer->PortTransferLength = sizeof(*Transfer);
    USBPORT_InitializeMiniportTransfer(Transfer);
    Transfer->Endpoint = Endpoint;
    Transfer->FdoDevice = &Fdo;
    Transfer->Urb = &Urb;
    Transfer->Flags = TRANSFER_FLAG_ABORTED;
    Urb.UrbHeader.UsbdDeviceHandle = &Device;
    Urb.UrbHeader.Function = URB_FUNCTION_CONTROL_TRANSFER;
    Urb.UrbControlTransfer.hca.Reserved8[0] = Transfer;
    InsertTailList(&Endpoint->TransferList, &Transfer->TransferLink);
    USBPORT_InvalidateEndpointHandler(&Fdo, Endpoint, INVALIDATE_ENDPOINT_ONLY);
    USBPORT_WorkerThreadHandler(&Fdo);
    NextFrame();
    USBPORT_WorkerThreadHandler(&Fdo);
    HOST_CHECK_MSG(Urb.UrbHeader.Status == USBD_STATUS_DEVICE_GONE, "%s: the transfer ended with 0x%x", Name,
                   (unsigned)Urb.UrbHeader.Status);

    Close(Name);
    CHECK_CALLS("", Name);
}

/* The controller has forgotten all endpoints, a new miniport side would belong to no device */
static VOID TestLost(ULONG MiniportFlags, const char *Name)
{
    KIRQL OldIrql;
    NTSTATUS Status;

    Open(MiniportFlags);
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    USBPORT_NukeAllEndpoints(&Fdo);
    KeLowerIrql(OldIrql);
    Status = USBPORT_ReopenPipe(&Fdo, Endpoint);
    HOST_CHECK_MSG(Status == STATUS_DEVICE_NOT_CONNECTED, "%s: 0x%x", Name, (unsigned)Status);
    CHECK_CALLS("", Name);
    HOST_CHECK(Endpoint->LockCounter == -1 && !Waits);

    /* The miniport still frees what it allocated for the endpoint */
    Close(Name);
    CHECK_CALLS("close-last ", Name);
}

int main(void)
{
    TestReopen();
    TestLost(0, "a lost endpoint");
    TestLost(USB3_FLAGS, "a lost endpoint of a USB 3 controller");
    TestWaits();
    TestNotReopened(0, MP_STATUS_SUCCESS, TRUE, STATUS_INSUFFICIENT_RESOURCES, "no buffer");
    TestNotReopened(0, MP_STATUS_NO_RESOURCES, FALSE, STATUS_INSUFFICIENT_RESOURCES, "refused");
    TestNotReopened(USB3_FLAGS, MP_STATUS_HW_ERROR, FALSE, STATUS_INSUFFICIENT_RESOURCES, "refused by a USB 3 controller");
    TestNotReopened(USB3_FLAGS, MP_STATUS_FAILURE, FALSE, STATUS_UNSUCCESSFUL, "a device that takes no address");
    CheckLockOrder();
    return HOST_CHECK_DONE();
}
