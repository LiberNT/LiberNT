/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     USB devices come and go: their list, their addresses, and what is under way when one of them goes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_devices.h"

static const PIPE Storage[] = { { USB_ENDPOINT_TYPE_BULK, 0x81, 64 }, { USB_ENDPOINT_TYPE_BULK, 0x02, 64 } };

static PUSBPORT_DEVICE_HANDLE Hub, Device;
static PUSBPORT_INTERFACE_HANDLE Handle;
static BOOLEAN IsHolderWaiting, IsHubRemoved;
static REQUEST Late;
static NTSTATUS SecondStatus;

static VOID Prepare(VOID)
{
    StartBus(0, TOTAL_USB11_BUS_BANDWIDTH);
    Hub = Attach(Root, 2, UsbFullSpeed);
    Device = Attach(Hub, 3, UsbFullSpeed);
    Handle = AddInterface(Device, 0, 0, Storage, 2);
    Calls[0] = 0;
    Waits = 0;
}

static VOID CheckEmpty(const char *Name)
{
    ULONG i;

    Settle();
    HOST_CHECK_MSG(!PoolBlocks && IsListEmpty(&Extension->EndpointList), "%s: %d blocks of memory and %u endpoints are left", Name, (int)PoolBlocks,
                   (unsigned)CountList(&Extension->EndpointList));
    HOST_CHECK_MSG(CountAddresses() == 1 && CountList(&Extension->DeviceHandleList) == 1 && IsSemaphoreFree, "%s: %u addresses, %u devices", Name,
                   (unsigned)CountAddresses(), (unsigned)CountList(&Extension->DeviceHandleList));
    for (i = 0; i < 32; i++)
        HOST_CHECK(Extension->Bandwidth[i] == TOTAL_USB11_BUS_BANDWIDTH - TOTAL_USB11_BUS_BANDWIDTH / 10);
    CheckLockOrder();
}

static VOID CheckGone(REQUEST *Request, const char *Name)
{
    HOST_CHECK_MSG(Request->Event.Header.SignalState && Request->Urb.UrbHeader.Status == USBD_STATUS_DEVICE_GONE, "%s: the request has the status 0x%x", Name,
                   (unsigned)Request->Urb.UrbHeader.Status);
}

static VOID TestList(VOID)
{
    USBPORT_DEVICE_HANDLE Unknown;

    Prepare();
    HOST_CHECK(USBPORT_ValidateDeviceHandle(&Fdo, Root) && USBPORT_ValidateDeviceHandle(&Fdo, Hub) && USBPORT_ValidateDeviceHandle(&Fdo, Device));
    HOST_CHECK(!USBPORT_ValidateDeviceHandle(&Fdo, &Unknown) && !USBPORT_ValidateDeviceHandle(&Fdo, NULL));
    HOST_CHECK(!USBPORT_HoldDeviceHandle(&Fdo, &Unknown) && !USBPORT_HoldDeviceHandle(&Fdo, NULL));
    HOST_CHECK(USBPORT_HoldDeviceHandle(&Fdo, Device) && Device->DeviceHandleLock == 1 && !Hub->DeviceHandleLock);
    InterlockedDecrement(&Device->DeviceHandleLock);

    HOST_CHECK(USBPORT_RemoveDevice(&Fdo, Device, USBD_KEEP_DEVICE_DATA) == STATUS_SUCCESS);
    HOST_CHECK(USBPORT_RemoveDevice(&Fdo, Device, USBD_MARK_DEVICE_BUSY) == STATUS_SUCCESS);
    HOST_CHECK(USBPORT_ValidateDeviceHandle(&Fdo, Device) && !Calls[0]);
    HOST_CHECK(USBPORT_RemoveDevice(&Fdo, &Unknown, 0) == STATUS_DEVICE_NOT_CONNECTED);

    HOST_CHECK(USBPORT_RemoveDevice(&Fdo, Device, 0) == STATUS_SUCCESS);
    HOST_CHECK_MSG(!strncmp(Calls, "remove remove gone2(2,3) remove ", 32), "the miniport is told \"%s\"", Calls);
    HOST_CHECK(Retargets == 2 && DumpOld[0] == Device && !DumpNew[0] && !DumpNew[1]);
    HOST_CHECK(!USBPORT_ValidateDeviceHandle(&Fdo, Device) && !USBPORT_HoldDeviceHandle(&Fdo, Device));
    HOST_CHECK(USBPORT_RemoveDevice(&Fdo, Device, 0) == STATUS_DEVICE_NOT_CONNECTED);
    HOST_CHECK(USBPORT_RemoveDevice(&Fdo, Hub, 0) == STATUS_SUCCESS);
    CheckEmpty("a list");

    /* The handle of the root hub is not a block of memory */
    InitPipe(&Root->PipeHandle, USB_ENDPOINT_TYPE_CONTROL, 0, 64, 0);
    OpenEndpointOf(Root, &Root->PipeHandle);
    HOST_CHECK(USBPORT_RemoveDevice(&Fdo, Root, 0) == STATUS_SUCCESS && !strstr(Calls, "gone0"));
    HOST_CHECK(IsListEmpty(&Extension->DeviceHandleList) && CountAddresses() == 1);
}

static VOID TestAddresses(VOID)
{
    USHORT Address;

    StartBus(0, TOTAL_USB11_BUS_BANDWIDTH);
    for (Address = 1; Address < 128; Address++)
        HOST_CHECK(USBPORT_AllocateUsbAddress(&Fdo) == Address);
    HOST_CHECK_MSG(!USBPORT_AllocateUsbAddress(&Fdo), "there is an address for the 128th device");
    HOST_CHECK(CountAddresses() == 128);
    USBPORT_FreeUsbAddress(&Fdo, 64);
    USBPORT_FreeUsbAddress(&Fdo, 31);
    USBPORT_FreeUsbAddress(&Fdo, 127);
    HOST_CHECK(CountAddresses() == 125);
    HOST_CHECK(USBPORT_AllocateUsbAddress(&Fdo) == 31 && USBPORT_AllocateUsbAddress(&Fdo) == 64 && USBPORT_AllocateUsbAddress(&Fdo) == 127);
    USBPORT_FreeUsbAddress(&Fdo, 0);
    HOST_CHECK_MSG(CountAddresses() == 128, "address 0 can be given to a device");
}

/* What the controller has is taken back before the memory of the device goes */
static VOID TestRequests(VOID)
{
    REQUEST Requests[4];
    ULONG i;

    Prepare();
    Send(&Requests[0], Device, &Handle->PipeHandle[0]);
    Send(&Requests[1], Device, &Handle->PipeHandle[0]);
    Send(&Requests[2], Device, &Handle->PipeHandle[1]);
    Send(&Requests[3], Hub, &Hub->PipeHandle);
    HOST_CHECK(SubmittedCount == 2);
    HOST_CHECK(USBPORT_RemoveDevice(&Fdo, Device, 0) == STATUS_SUCCESS);
    for (i = 0; i < 3; i++)
        CheckGone(&Requests[i], "a removed device");
    HOST_CHECK(!SubmittedCount && strstr(Calls, "abort@2 "));
    HOST_CHECK(Requests[3].Urb.UrbHeader.Status == USBD_STATUS_SUCCESS);
    USBPORT_RemoveDevice(&Fdo, Hub, 0);
    CheckEmpty("requests");
}

static VOID WithoutInterrupts(VOID)
{
    Frame += 100;
    USBPORT_WorkerThreadHandler(&Fdo);
    KeRemoveQueueDpc(&Extension->TransferFlushDpc);
    USBPORT_FlushDoneTransfers(&Fdo);
    if (Waits > 200)
        HostFail("a request never ends without interrupts");
}

static VOID TestNoInterrupts(VOID)
{
    REQUEST Request;

    Prepare();
    Send(&Request, Device, &Handle->PipeHandle[0]);
    HOST_CHECK(SubmittedCount == 1);
    WaitHook = WithoutInterrupts;
    HOST_CHECK(USBPORT_RemoveDevice(&Fdo, Device, 0) == STATUS_SUCCESS);
    WaitHook = Serve;
    CheckGone(&Request, "without interrupts");
    HOST_CHECK_MSG(!SubmittedCount, "the controller still has a transfer whose request has ended");
    USBPORT_RemoveDevice(&Fdo, Hub, 0);
    CheckEmpty("without interrupts");
}

/* The driver of the device selects a configuration: it holds the device and waits for DeviceSemaphore */
static VOID HolderRuns(VOID)
{
    Serve();
    if (Waits > 200)
        HostFail("the removal waits for a driver that waits for the removal");
    if (IsHolderWaiting && IsSemaphoreFree)
    {
        IsHolderWaiting = FALSE;
        InterlockedDecrement(&Device->DeviceHandleLock);
    }
}

static VOID TestHolder(VOID)
{
    Prepare();
    HOST_CHECK(USBPORT_HoldDeviceHandle(&Fdo, Device));
    IsHolderWaiting = TRUE;
    WaitHook = HolderRuns;
    HOST_CHECK(USBPORT_RemoveDevice(&Fdo, Device, 0) == STATUS_SUCCESS && !IsHolderWaiting);
    USBPORT_RemoveDevice(&Fdo, Hub, 0);
    CheckEmpty("a held device");
}

/* The last thing that a holder does is to send a request */
static VOID HolderSends(VOID)
{
    Serve();
    if (!IsHolderWaiting || Waits < 3)
        return;
    IsHolderWaiting = FALSE;
    Send(&Late, Device, &Handle->PipeHandle[1]);
    InterlockedDecrement(&Device->DeviceHandleLock);
}

static VOID TestLateRequest(VOID)
{
    Prepare();
    HOST_CHECK(USBPORT_HoldDeviceHandle(&Fdo, Device));
    IsHolderWaiting = TRUE;
    WaitHook = HolderSends;
    HOST_CHECK(USBPORT_RemoveDevice(&Fdo, Device, 0) == STATUS_SUCCESS && !IsHolderWaiting);
    CheckGone(&Late, "a late request");
    HOST_CHECK_MSG(!SubmittedCount, "the controller has a transfer of a device that is gone");
    USBPORT_RemoveDevice(&Fdo, Hub, 0);
    CheckEmpty("a late request");
}

/* While the first removal waits the hub driver asks again */
static VOID RemoveAgain(VOID)
{
    Serve();
    if (Waits == 2 && IsSemaphoreFree)
        SecondStatus = USBPORT_RemoveDevice(&Fdo, Device, 0);
    if (Waits == 4)
        InterlockedDecrement(&Device->DeviceHandleLock);
}

static VOID TestTwoRemovals(VOID)
{
    Prepare();
    SecondStatus = STATUS_DEVICE_NOT_CONNECTED;
    HOST_CHECK(USBPORT_HoldDeviceHandle(&Fdo, Device));
    WaitHook = RemoveAgain;
    HOST_CHECK(USBPORT_RemoveDevice(&Fdo, Device, 0) == STATUS_SUCCESS && Waits >= 4);
    HOST_CHECK_MSG(SecondStatus == STATUS_DEVICE_NOT_CONNECTED, "both removals end the device: 0x%x", (unsigned)SecondStatus);
    USBPORT_RemoveDevice(&Fdo, Hub, 0);
    CheckEmpty("two removals");
}

/* The hub goes at the moment when the device behind it waits for its own end */
static VOID RemoveHub(VOID)
{
    SemaphoreHook = NULL;
    IsHubRemoved = USBPORT_RemoveDevice(&Fdo, Hub, 0) == STATUS_SUCCESS;
    Settle();
}

static VOID TestHubFirst(BOOLEAN IsSameTime)
{
    Prepare();
    IsHubRemoved = FALSE;
    if (IsSameTime)
        SemaphoreHook = RemoveHub;
    else
        RemoveHub();
    if (!IsSameTime)
        HOST_CHECK_MSG(!Device->HubDeviceHandle, "a device keeps the handle of a hub that is gone");
    HOST_CHECK(USBPORT_RemoveDevice(&Fdo, Device, 0) == STATUS_SUCCESS && IsHubRemoved);
    HOST_CHECK(strstr(Calls, "gone1(2,0) ") && strstr(Calls, "gone2("));
    CheckEmpty("a hub that goes first");
}

/* A request of the holder is under way, and it goes on only after that has ended */
static VOID HolderNeedsRequest(VOID)
{
    Serve();
    if (Waits > 200)
        HostFail("the removal waits for a driver whose request nobody aborts");
    if (IsHolderWaiting && Late.Event.Header.SignalState)
    {
        IsHolderWaiting = FALSE;
        InterlockedDecrement(&Device->DeviceHandleLock);
    }
}

static VOID TestHolderNeedsRequest(VOID)
{
    Prepare();
    HOST_CHECK(USBPORT_HoldDeviceHandle(&Fdo, Device));
    Send(&Late, Device, &Handle->PipeHandle[0]);
    IsHolderWaiting = TRUE;
    WaitHook = HolderNeedsRequest;
    HOST_CHECK(USBPORT_RemoveDevice(&Fdo, Device, 0) == STATUS_SUCCESS && !IsHolderWaiting);
    CheckGone(&Late, "a holder with a request");
    USBPORT_RemoveDevice(&Fdo, Hub, 0);
    CheckEmpty("a holder with a request");
}

/* An isochronous transfer is taken back after its last frame. A controller whose frame number stands still never gets there. */
static VOID TestIsochronous(BOOLEAN IsStuck)
{
    const char *Name = IsStuck ? "a controller that stands still" : "a controller that is still at it";
    USBPORT_ISO_BLOCK Block = {0};
    PUSBPORT_TRANSFER Transfer;
    REQUEST Request;

    Prepare();
    Send(&Request, Device, &Handle->PipeHandle[0]);
    HOST_CHECK(SubmittedCount == 1);
    Transfer = Request.Urb.UrbControlTransfer.hca.Reserved8[0];
    Transfer->Flags |= TRANSFER_FLAG_ISO;
    Transfer->IsoBlockPtr = &Block;
    Block.StartFrame = Frame + (IsStuck ? 1000000 : 11);
    Block.NumberOfPackets = Request.Urb.UrbIsochronousTransfer.NumberOfPackets = 1;
    HOST_CHECK(USBPORT_RemoveDevice(&Fdo, Device, 0) == STATUS_SUCCESS && Request.Event.Header.SignalState);
    if (IsStuck)
        HOST_CHECK_MSG(Waits >= 45 && Waits < 60 && SubmittedCount == 1, "%s: the request ends after %u waits", Name, (unsigned)Waits);
    else
        HOST_CHECK_MSG(Waits < 20 && !SubmittedCount, "%s: the request ends after %u waits, the controller has %u transfers", Name, (unsigned)Waits,
                       (unsigned)SubmittedCount);
    SubmittedCount = 0;
    USBPORT_RemoveDevice(&Fdo, Hub, 0);
    CheckEmpty(Name);
}

/* This miniport says itself when the controller is through with an endpoint, until then the memory of a transfer is in use */
static VOID AnswerLate(VOID)
{
    Serve();
    if (Waits < 120)
        HOST_CHECK_MSG(!Late.Event.Header.SignalState, "the request ends after %u waits, the controller still uses its memory", (unsigned)Waits);
    if (Waits == 120)
    {
        StateNeverChanges = FALSE;
        MiniportState = USBPORT_ENDPOINT_PAUSED;
    }
    if (Waits > 300)
        HostFail("a request never ends");
}

static VOID TestLateAnswer(VOID)
{
    Prepare();
    Interface.Packet.MiniPortFlags |= USB_MINIPORT_FLAGS_ASYNC_ENDPOINT_STATE;
    Send(&Late, Device, &Handle->PipeHandle[0]);
    StateNeverChanges = TRUE;
    MiniportState = USBPORT_ENDPOINT_ACTIVE;
    WaitHook = AnswerLate;
    HOST_CHECK(USBPORT_RemoveDevice(&Fdo, Device, 0) == STATUS_SUCCESS && Waits >= 120);
    WaitHook = Serve;
    CheckGone(&Late, "a late answer");
    HOST_CHECK_MSG(!SubmittedCount, "the controller has a transfer whose request has ended");
    USBPORT_RemoveDevice(&Fdo, Hub, 0);
    CheckEmpty("a late answer");
}

/* Most miniports do not know devices, they have no RemoveUsbDevice */
static VOID TestOldMiniport(VOID)
{
    Prepare();
    Interface.Packet.RemoveUsbDevice = NULL;
    HOST_CHECK(USBPORT_RemoveDevice(&Fdo, Device, 0) == STATUS_SUCCESS && !strstr(Calls, "gone"));
    USBPORT_RemoveDevice(&Fdo, Hub, 0);
    CheckEmpty("a miniport without RemoveUsbDevice");
}

/* The memory of the miniport is not valid when it could not be started again. The transfer comes back another way. */
static VOID TakeBack(VOID)
{
    if (Waits == 3)
    {
        USBPORT_NukeAllEndpoints(&Fdo);
        USBPORT_AbortEndpoint(&Fdo, Handle->PipeHandle[0].Endpoint, NULL);
    }
    Serve();
    if (Waits > 200)
        HostFail("the removal never ends");
}

static VOID TestStoppedController(VOID)
{
    REQUEST Request;

    Prepare();
    Send(&Request, Device, &Handle->PipeHandle[0]);
    Extension->Flags &= ~USBPORT_FLAG_HC_STARTED;
    Calls[0] = 0;
    WaitHook = TakeBack;
    HOST_CHECK(USBPORT_RemoveDevice(&Fdo, Device, 0) == STATUS_SUCCESS);
    HOST_CHECK_MSG(!strstr(Calls, "abort"), "a stopped controller is asked: \"%s\"", Calls);
    SubmittedCount = 0;
    USBPORT_RemoveDevice(&Fdo, Hub, 0);
    CheckEmpty("a stopped controller");
}

static VOID *AddAndRemove(VOID *Context)
{
    PUSBPORT_DEVICE_HANDLE Entries = Context;
    ULONG i;

    for (i = 0; i < 100000; i++)
    {
        USBPORT_AddDeviceHandle(&Fdo, &Entries[i % 4]);
        if (i >= 2)
            USBPORT_RemoveDeviceHandle(&Fdo, &Entries[(i - 2) % 4]);
    }
    return NULL;
}

/* Devices are found on several processors: every request looks for its device */
static VOID TestListIsLocked(VOID)
{
    static USBPORT_DEVICE_HANDLE Entries[2][4];
    PLIST_ENTRY Entry;
    pthread_t Threads[2];
    ULONG i;

    StartBus(0, TOTAL_USB11_BUS_BANDWIDTH);
    memset(Entries, 0, sizeof(Entries));
    for (i = 0; i < 2; i++)
        pthread_create(&Threads[i], NULL, AddAndRemove, Entries[i]);
    for (i = 0; i < 2; i++)
        pthread_join(Threads[i], NULL);
    for (i = 0, Entry = Extension->DeviceHandleList.Flink; Entry != &Extension->DeviceHandleList && i < 20; i++, Entry = Entry->Flink)
    {
        if (!Entry || Entry->Flink->Blink != Entry)
            HostFail("the list of devices is damaged");
    }
    HOST_CHECK_MSG(i == 5, "there are %u devices", (unsigned)i);
}

static VOID TestSlowIsochronous(VOID) { TestIsochronous(FALSE); }
static VOID TestStuckIsochronous(VOID) { TestIsochronous(TRUE); }
static VOID TestHubBefore(VOID) { TestHubFirst(FALSE); }
static VOID TestHubMeanwhile(VOID) { TestHubFirst(TRUE); }

static VOID (*const Tests[])(VOID) =
{
    TestList, TestAddresses, TestRequests, TestNoInterrupts, TestHolder, TestLateRequest, TestTwoRemovals, TestHubBefore, TestHubMeanwhile,
    TestStoppedController, TestListIsLocked, TestHolderNeedsRequest, TestSlowIsochronous, TestStuckIsochronous, TestLateAnswer, TestOldMiniport
};

/* With a number only that test runs */
int main(int argc, char **argv)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        if (argc < 2 || (ULONG)atoi(argv[1]) == i)
            Tests[i]();
    }
    return HOST_CHECK_DONE();
}
