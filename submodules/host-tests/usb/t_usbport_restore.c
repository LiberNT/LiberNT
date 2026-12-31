/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A USB device goes on under a new handle after a reset: its configuration, its pipes, and the translators of a hub
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_devices.h"

static const PIPE Storage[] = { { USB_ENDPOINT_TYPE_BULK, 0x81, 64 }, { USB_ENDPOINT_TYPE_BULK, 0x02, 64 } };
static const PIPE Keyboard[] = { { USB_ENDPOINT_TYPE_INTERRUPT, 0x83, 8 } };
static const PIPE Silent[] = { { USB_ENDPOINT_TYPE_ISOCHRONOUS, 0x84, 0 } };

static PUSBPORT_DEVICE_HANDLE Old, New;
static PUSBPORT_INTERFACE_HANDLE First, Second;
static ULONG FreeTime[32];
static USHORT OldAddress;
static BOOLEAN IsHolderWaiting, IsHolderDone;

static USBD_STATUS RefuseConfiguration(PUSBPORT_ENDPOINT Endpoint, PUSB_DEFAULT_PIPE_SETUP_PACKET Setup, PULONG Length)
{
    return USBD_STATUS_STALL_PID;
}

static USBD_STATUS RefuseInterface(PUSBPORT_ENDPOINT Endpoint, PUSB_DEFAULT_PIPE_SETUP_PACKET Setup, PULONG Length)
{
    return Setup->bRequest == USB_REQUEST_SET_INTERFACE ? USBD_STATUS_STALL_PID : USBD_STATUS_SUCCESS;
}

/* A disk with a second interface at its setting 2, that is reset and gets another address */
static VOID Prepare(ULONG MiniportFlags)
{
    StartBus(MiniportFlags, MiniportFlags & USB_MINIPORT_FLAGS_USB2 ? TOTAL_USB20_BUS_BANDWIDTH : TOTAL_USB11_BUS_BANDWIDTH);
    memcpy(FreeTime, Extension->Bandwidth, sizeof(FreeTime));
    Old = Attach(Root, 2, MiniportFlags & USB_MINIPORT_FLAGS_USB2 ? UsbHighSpeed : UsbFullSpeed);
    OldAddress = Old->DeviceAddress;
    First = AddInterface(Old, 0, 0, Storage, 2);
    Second = AddInterface(Old, 1, 2, Keyboard, 1);
    New = Attach(Root, 2, Old->DeviceSpeed);
    Calls[0] = 0;
}

static VOID CheckPipe(PUSBPORT_PIPE_HANDLE Pipe, const char *Name)
{
    HOST_CHECK_MSG(USBPORT_ValidatePipeHandle(New, Pipe), "%s: pipe %02x does not belong to the new handle", Name, Pipe->EndpointDescriptor.bEndpointAddress);
    HOST_CHECK_MSG(Pipe->Endpoint->DeviceHandle == New && Pipe->Endpoint->EndpointProperties.DeviceAddress == New->DeviceAddress,
                   "%s: pipe %02x goes to address %u", Name, Pipe->EndpointDescriptor.bEndpointAddress,
                   Pipe->Endpoint->EndpointProperties.DeviceAddress);
    HOST_CHECK_MSG(!(Pipe->Endpoint->Flags & (ENDPOINT_FLAG_NUKE | ENDPOINT_FLAG_ABORTING)), "%s: pipe %02x has the flags 0x%x", Name,
                   Pipe->EndpointDescriptor.bEndpointAddress, (unsigned)Pipe->Endpoint->Flags);
    HOST_CHECK_MSG(Pipe->Endpoint->LockCounter == -1 && !Pipe->Endpoint->TimeoutPin, "%s: pipe %02x stays held", Name, Pipe->EndpointDescriptor.bEndpointAddress);
}

static VOID CheckPipes(const char *Name)
{
    CheckPipe(&First->PipeHandle[0], Name);
    CheckPipe(&First->PipeHandle[1], Name);
    CheckPipe(&Second->PipeHandle[0], Name);
    HOST_CHECK(New->ConfigHandle && New->ConfigHandle->InterfaceHandleList.Flink == &First->InterfaceLink);
}

/* The old handle is gone with everything it had */
static VOID CheckEnd(const char *Name)
{
    ULONG i;

    HOST_CHECK_MSG(IsSemaphoreFree && !HeldCount && !New->DeviceHandleLock, "%s: something stays held", Name);
    HOST_CHECK_MSG(!USBPORT_ValidateDeviceHandle(&Fdo, Old) && USBPORT_ValidateDeviceHandle(&Fdo, New), "%s: the list of devices is wrong", Name);
    HOST_CHECK_MSG(CountAddresses() == 2 && !(Extension->UsbAddressBitMap[0] & 1 << OldAddress), "%s: %u addresses are taken", Name, (unsigned)CountAddresses());

    USBPORT_RemoveDevice(&Fdo, New, 0);
    Settle();
    HOST_CHECK_MSG(!PoolBlocks && IsListEmpty(&Extension->EndpointList), "%s: %d blocks of memory and %u endpoints are left", Name, (int)PoolBlocks,
                   (unsigned)CountList(&Extension->EndpointList));
    for (i = 0; i < 32 && Extension->Bandwidth[i] == FreeTime[i]; i++)
        ;
    HOST_CHECK_MSG(i == 32, "%s: frame %u has %u bit times free, not %u", Name, (unsigned)i, (unsigned)Extension->Bandwidth[i % 32], (unsigned)FreeTime[i % 32]);
    CheckLockOrder();
}

static VOID CheckSent(PUSBPORT_PIPE_HANDLE Pipe, USBD_STATUS Expected, const char *Name)
{
    REQUEST Request;
    KIRQL OldIrql;
    ULONG i;

    Send(&Request, New, Pipe);
    for (i = 0; i < 5 && !SubmittedCount && !Request.Event.Header.SignalState; i++)
        Serve();
    if (SubmittedCount)
    {
        HOST_CHECK(Submitted[0].Endpoint == Pipe->Endpoint);
        SubmittedCount = 0;
        KeAcquireSpinLock(&Extension->MiniportSpinLock, &OldIrql);
        USBPORT_MiniportCompleteTransfer(Controller.Miniport, Pipe->Endpoint + 1, Submitted[0].Parameters, USBD_STATUS_SUCCESS, 0);
        KeReleaseSpinLock(&Extension->MiniportSpinLock, OldIrql);
        Serve();
    }
    HOST_CHECK_MSG(Request.Event.Header.SignalState && Request.Urb.UrbHeader.Status == Expected, "%s: a request on pipe %02x has the status 0x%x", Name,
                   Pipe->EndpointDescriptor.bEndpointAddress, (unsigned)Request.Urb.UrbHeader.Status);
}

static VOID TestSameDevice(ULONG MiniportFlags, BOOLEAN IsControllerReset)
{
    const char *Name = IsControllerReset ? "after a reset of the controller" : "after a reset of the port";
    char Expected[512];
    NTSTATUS Status;

    Prepare(MiniportFlags);
    if (IsControllerReset)
    {
        USBPORT_NukeAllEndpoints(&Fdo);
        New->PipeHandle.Endpoint->Flags &= ~ENDPOINT_FLAG_NUKE;
    }
    Status = USBPORT_RestoreDevice(&Fdo, Old, New);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: 0x%x", Name, (unsigned)Status);
    HOST_CHECK_MSG(!strncmp(Calls, "config5@2 if1.2@2 ", 18), "%s: \"%s\"", Name, Calls);
    HOST_CHECK(Retargets == 2 && DumpOld[0] == Old && DumpNew[0] == New && DumpNew[1] == New);
    sprintf(Expected, "gone%u(2,0) ", OldAddress);
    HOST_CHECK_MSG(strstr(Calls, Expected) != NULL, "%s: the miniport does not learn that the old one is gone: \"%s\"", Name, Calls);
    if (IsControllerReset)
        HOST_CHECK_MSG(strstr(Calls, "open81@2 activate ") && strstr(Calls, "open02@2 activate ") && strstr(Calls, "open83@2 activate "), "%s: \"%s\"", Name, Calls);
    else
        HOST_CHECK_MSG(strstr(Calls, "reopen81@2 toggle0 status0 reopen02@2 toggle0 status0 reopen83@2 toggle0 status0 "), "%s: \"%s\"", Name, Calls);
    HOST_CHECK_MSG(!strstr(Calls, "00@"), "%s: the default pipe of the old address is opened again: \"%s\"", Name, Calls);
    CheckPipes(Name);
    CheckSent(&First->PipeHandle[0], USBD_STATUS_SUCCESS, Name);
    CheckSent(&Second->PipeHandle[0], USBD_STATUS_SUCCESS, Name);
    CheckEnd(Name);
}

static VOID TestLostPipe(VOID)
{
    const char *Name = "a pipe that does not open again";
    PUSBPORT_ENDPOINT Lost;
    REQUEST Request;

    Prepare(0);
    USBPORT_NukeAllEndpoints(&Fdo);
    New->PipeHandle.Endpoint->Flags &= ~ENDPOINT_FLAG_NUKE;
    FailedOpen = 0x02;
    HOST_CHECK(USBPORT_RestoreDevice(&Fdo, Old, New) == STATUS_SUCCESS);
    HOST_CHECK_MSG(!strstr(Calls, "open02@2 activate"), "%s: the miniport gets a state for it: \"%s\"", Name, Calls);
    Lost = First->PipeHandle[1].Endpoint;
    HOST_CHECK_MSG(USBPORT_IsEndpointLost(Lost), "%s: it counts as open", Name);
    CheckPipe(&First->PipeHandle[0], Name);
    CheckPipe(&Second->PipeHandle[0], Name);
    CheckSent(&First->PipeHandle[0], USBD_STATUS_SUCCESS, Name);

    /* Nobody can start a request there, it ends when the device is removed */
    Send(&Request, New, &First->PipeHandle[1]);
    Settle();
    HOST_CHECK_MSG(!SubmittedCount && !Request.Event.Header.SignalState, "%s: a request ends with the status 0x%x", Name, (unsigned)Request.Urb.UrbHeader.Status);
    CheckEnd(Name);
    HOST_CHECK_MSG(Request.Event.Header.SignalState && Request.Urb.UrbHeader.Status == USBD_STATUS_DEVICE_GONE, "%s: the request has the status 0x%x", Name,
                   (unsigned)Request.Urb.UrbHeader.Status);
}

/* The miniport cannot give an open isochronous endpoint another address */
static VOID TestReplacedPipe(BOOLEAN HasReopen)
{
    const char *Name = "pipes that are opened anew";

    Prepare(0);
    ReopenStatus = MP_STATUS_NOT_SUPPORTED;
    if (!HasReopen)
        Interface.Packet.ReopenEndpoint = NULL;
    HOST_CHECK(USBPORT_RestoreDevice(&Fdo, Old, New) == STATUS_SUCCESS);
    CheckPipes(Name);
    HOST_CHECK_MSG(strstr(Calls, "remove close query open81@2 activate ") && strstr(Calls, "remove close query open02@2 activate "),
                   "%s: the endpoints of the old address stay in the schedule: \"%s\"", Name, Calls);
    CheckSent(&First->PipeHandle[0], USBD_STATUS_SUCCESS, Name);
    CheckEnd(Name);
}

static VOID TestRefusal(VOID)
{
    Prepare(0);
    ControlHook = RefuseConfiguration;
    HOST_CHECK_MSG(USBPORT_RestoreDevice(&Fdo, Old, New) == STATUS_SUCCESS, "a device that refuses its configuration is not restored");
    HOST_CHECK_MSG(!strstr(Calls, "if1.2"), "a device without a configuration is asked for a setting: \"%s\"", Calls);
    CheckPipes("a refused configuration");
    CheckEnd("a refused configuration");

    Prepare(0);
    ControlHook = RefuseInterface;
    HOST_CHECK(USBPORT_RestoreDevice(&Fdo, Old, New) == STATUS_SUCCESS);
    CheckPipes("a refused setting");
    CheckEnd("a refused setting");
}

static VOID TestOtherDevice(VOID)
{
    const char *Name = "another device";
    NTSTATUS Status;

    Prepare(0);
    New->DeviceDescriptor.idProduct = 7;
    Status = USBPORT_RestoreDevice(&Fdo, Old, New);
    HOST_CHECK_MSG(Status == STATUS_UNSUCCESSFUL, "%s: 0x%x", Name, (unsigned)Status);
    HOST_CHECK_MSG(!New->ConfigHandle && !strstr(Calls, "config") && !strstr(Calls, "reopen"), "%s: it gets the configuration of the old one: \"%s\"", Name, Calls);
    HOST_CHECK(CountList(&New->PipeHandleList) == 1 && Retargets == 2 && DumpNew[0] == NULL && DumpNew[1] == NULL);
    CheckEnd(Name);
}

static VOID TestInvalid(VOID)
{
    USBPORT_DEVICE_HANDLE Unknown;

    Prepare(0);
    HOST_CHECK(USBPORT_RestoreDevice(&Fdo, &Unknown, New) == STATUS_DEVICE_NOT_CONNECTED);
    HOST_CHECK(USBPORT_RestoreDevice(&Fdo, Old, &Unknown) == STATUS_DEVICE_NOT_CONNECTED);
    HOST_CHECK(!Calls[0] && USBPORT_ValidateDeviceHandle(&Fdo, Old) && !Old->DeviceHandleLock && !New->DeviceHandleLock && IsSemaphoreFree);
    HOST_CHECK(!(Old->Flags & DEVICE_HANDLE_FLAG_REMOVED) && !(First->PipeHandle[0].Endpoint->Flags & ENDPOINT_FLAG_ABORTING));
    USBPORT_RestoreDevice(&Fdo, Old, New);
    CheckEnd("invalid handles");
}

/* The driver of the device selects a configuration at the same time: it holds the device and waits for DeviceSemaphore */
static VOID HolderRuns(VOID)
{
    Serve();
    if (!IsHolderWaiting)
        return;
    if (Waits > 200)
        HostFail("the reset waits for a driver that waits for the reset");
    if (IsSemaphoreFree)
    {
        IsHolderWaiting = FALSE;
        IsHolderDone = TRUE;
        InterlockedDecrement(&Old->DeviceHandleLock);
    }
}

static VOID TestHolder(VOID)
{
    REQUEST Request;

    Prepare(0);
    HOST_CHECK(USBPORT_HoldDeviceHandle(&Fdo, Old));
    IsHolderWaiting = TRUE;
    IsHolderDone = FALSE;
    Waits = 0;
    WaitHook = HolderRuns;
    USBPORT_RestoreDevice(&Fdo, Old, New);
    HOST_CHECK(IsHolderDone);
    CheckPipes("a held device");
    CheckEnd("a held device");

    /* What the old handle was asked for ends, whoever holds it */
    Prepare(0);
    Send(&Request, Old, &First->PipeHandle[0]);
    HOST_CHECK(SubmittedCount == 1);
    USBPORT_RestoreDevice(&Fdo, Old, New);
    HOST_CHECK_MSG(Request.Event.Header.SignalState && !SubmittedCount && Request.Urb.UrbHeader.Status == USBD_STATUS_DEVICE_GONE, "the request has the status 0x%x",
                   (unsigned)Request.Urb.UrbHeader.Status);
    CheckPipes("a request under way");
    CheckSent(&First->PipeHandle[0], USBD_STATUS_SUCCESS, "a request under way");
    CheckEnd("a request under way");
}

/* Streams and a pipe without packets have no endpoint of their own */
static VOID TestSharedEndpoint(VOID)
{
    PUSBPORT_PIPE_HANDLE Base, Stream;
    PUSBPORT_INTERFACE_HANDLE Third;
    char *Place;
    ULONG i;

    Prepare(0);
    Third = AddInterface(Old, 2, 0, Silent, 1);
    Base = &First->PipeHandle[0];
    Base->StreamCount = 4;
    for (i = 0; i < 4; i++)
    {
        Stream = USBPORT_AllocPoolWithTagDbg(NonPagedPool, sizeof(*Stream), USB_PORT_TAG, __FILE__, __LINE__);
        memset(Stream, 0, sizeof(*Stream));
        Stream->Endpoint = Base->Endpoint;
        Stream->BasePipe = Base;
        Stream->StreamId = i + 1;
        USBPORT_AddPipeHandle(Old, Stream);
        InsertTailList(&Base->StreamList, &Stream->StreamLink);
    }
    Calls[0] = 0;
    USBPORT_RestoreDevice(&Fdo, Old, New);
    Place = strstr(Calls, "reopen81@2 ");
    HOST_CHECK_MSG(Place && !strstr(Place + 1, "reopen81@2 "), "the endpoint of a pipe with streams is opened again for every stream: \"%s\"", Calls);
    HOST_CHECK(CountList(&New->PipeHandleList) == 9 && USBPORT_ValidatePipeHandle(New, &Third->PipeHandle[0]) && USBPORT_ValidatePipeHandle(New, Stream));
    CheckPipes("streams");
    CheckEnd("streams");
}

/* A high speed hub with a keyboard behind it */
static VOID TestHub(BOOLEAN IsHighSpeed)
{
    PUSBPORT_DEVICE_HANDLE Child, NewChild, Later;
    PUSBPORT_ENDPOINT_PROPERTIES Properties;
    PUSBPORT_INTERFACE_HANDLE Handle;
    PUSB2_TT_EXTENSION Tt;
    ULONG BeforeTime[32];

    StartBus(USB_MINIPORT_FLAGS_USB2, TOTAL_USB20_BUS_BANDWIDTH);
    memcpy(FreeTime, Extension->Bandwidth, sizeof(FreeTime));
    Old = Attach(Root, 2, UsbHighSpeed);
    OldAddress = Old->DeviceAddress;
    Old->Flags |= DEVICE_HANDLE_FLAG_USB2HUB;
    HOST_CHECK(USBPORT_Initialize20Hub(&Fdo, Old, 4) == STATUS_SUCCESS && CountList(&Old->TtList) == 4);
    Child = Attach(Old, 3, UsbLowSpeed);
    Tt = Child->TtExtension;
    HOST_CHECK(Tt && Tt->TtNumber == 3 && Tt->DeviceAddress == OldAddress);
    Handle = AddInterface(Child, 0, 0, Keyboard, 1);
    HOST_CHECK(Handle->PipeHandle[0].Endpoint->EndpointProperties.HubAddr == OldAddress);
    memcpy(BeforeTime, Extension->Bandwidth, sizeof(BeforeTime));

    New = Attach(Root, 2, UsbHighSpeed);
    if (IsHighSpeed)
        New->Flags |= DEVICE_HANDLE_FLAG_USB2HUB;
    HOST_CHECK(USBPORT_RestoreDevice(&Fdo, Old, New) == STATUS_SUCCESS);
    HOST_CHECK(Child->HubDeviceHandle == New);

    if (IsHighSpeed)
    {
        HOST_CHECK_MSG(New->TtCount == 4 && CountList(&New->TtList) == 4, "the hub has %u of %u translators after its reset",
                       (unsigned)CountList(&New->TtList), (unsigned)New->TtCount);
        HOST_CHECK_MSG(Tt->DeviceAddress == New->DeviceAddress, "the translator is asked at address %u, the hub has %u", Tt->DeviceAddress, New->DeviceAddress);
        HOST_CHECK(!memcmp(BeforeTime, Extension->Bandwidth, sizeof(BeforeTime)));
        Later = Attach(New, 1, UsbFullSpeed);
        HOST_CHECK_MSG(Later->TtExtension && Later->TtExtension->TtNumber == 1, "a device that is attached to the hub later gets no translator");
        USBPORT_RemoveDevice(&Fdo, Later, 0);

        NewChild = Attach(New, 3, UsbLowSpeed);
        HOST_CHECK(NewChild->TtExtension == Tt);
        USBPORT_RestoreDevice(&Fdo, Child, NewChild);
        Properties = &Handle->PipeHandle[0].Endpoint->EndpointProperties;
        HOST_CHECK_MSG(Properties->HubAddr == New->DeviceAddress && Properties->TtHubAddr == New->DeviceAddress && Properties->TtPortNumber == 3,
                       "the split transactions of the keyboard go to hub %u and %u, the hub has address %u", Properties->HubAddr, Properties->TtHubAddr, New->DeviceAddress);
        Child = NewChild;
    }
    else
    {
        HOST_CHECK_MSG(!New->TtCount && IsListEmpty(&New->TtList), "a hub at full speed has %u translators", (unsigned)CountList(&New->TtList));
    }
    USBPORT_RemoveDevice(&Fdo, Child, 0);
    Settle();
    CheckEnd(IsHighSpeed ? "a hub" : "a hub at full speed");
}

static VOID TestControllerReset(VOID) { TestSameDevice(0, TRUE); }
static VOID TestPortReset(VOID) { TestSameDevice(0, FALSE); }
static VOID TestControllerReset20(VOID) { TestSameDevice(USB_MINIPORT_FLAGS_USB2, TRUE); }
static VOID TestPortReset20(VOID) { TestSameDevice(USB_MINIPORT_FLAGS_USB2, FALSE); }
static VOID TestRefusedAddress(VOID) { TestReplacedPipe(TRUE); }
static VOID TestNoReopen(VOID) { TestReplacedPipe(FALSE); }
static VOID TestHighSpeedHub(VOID) { TestHub(TRUE); }
static VOID TestFullSpeedHub(VOID) { TestHub(FALSE); }

static VOID (*const Tests[])(VOID) =
{
    TestControllerReset, TestPortReset, TestControllerReset20, TestPortReset20, TestLostPipe, TestRefusedAddress, TestRefusal,
    TestOtherDevice, TestInvalid, TestHolder, TestSharedEndpoint, TestHighSpeedHub, TestFullSpeedHub, TestNoReopen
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
