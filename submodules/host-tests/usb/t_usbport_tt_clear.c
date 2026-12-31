/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Clearing the buffers of a transaction translator: the requests to the hub, what holds it, and the stop
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_fixture.h"
#include "drivers/usb/usbport/streams.c"

#define HUB_ADDRESS 9
#define MAX_REQUESTS 16

static PUSBPORT_DEVICE_EXTENSION Extension = &Controller.Extension;
static USBPORT_DEVICE_HANDLE RootHubDevice, Hub, InnerHub, Device;
static USBPORT_PIPE_HANDLE Pipes[3];
static PUSBPORT_ENDPOINT Endpoints[3];
static USB2_TT_EXTENSION Tt;

typedef struct _WORK
{
    PDEVICE_OBJECT DeviceObject;
    PIO_WORKITEM_ROUTINE Routine;
    PVOID Context;
    BOOLEAN IsQueued;
} WORK, *PWORK;

static PWORK Queued;
static ULONG WorkItems, WorkRuns;
static struct
{
    PUSBPORT_DEVICE_HANDLE Hub;
    USB_DEFAULT_PIPE_SETUP_PACKET Packet;
} Requests[MAX_REQUESTS];
static ULONG RequestCount, FailedRequest;
static VOID (*RequestHook)(VOID);
static VOID (*RundownHook)(BOOLEAN IsLast);

PIO_WORKITEM NTAPI IoAllocateWorkItem(PDEVICE_OBJECT DeviceObject)
{
    PWORK Work = USBPORT_AllocPoolWithTagDbg(NonPagedPool, sizeof(*Work), USB_PORT_TAG, __FILE__, __LINE__);

    if (!Work)
        return NULL;
    memset(Work, 0, sizeof(*Work));
    Work->DeviceObject = DeviceObject;
    WorkItems++;
    return (PIO_WORKITEM)Work;
}

VOID NTAPI IoFreeWorkItem(PIO_WORKITEM IoWorkItem)
{
    HOST_CHECK_MSG(!((PWORK)IoWorkItem)->IsQueued, "a queued work item is freed");
    WorkItems--;
    USBPORT_FreePoolWithTagDbg(IoWorkItem, USB_PORT_TAG, __FILE__, __LINE__);
}

VOID NTAPI IoQueueWorkItem(PIO_WORKITEM IoWorkItem, PIO_WORKITEM_ROUTINE WorkerRoutine, WORK_QUEUE_TYPE QueueType, PVOID Context)
{
    PWORK Work = (PWORK)IoWorkItem;

    HOST_CHECK_MSG(!Work->IsQueued && !Queued, "a second worker is started");
    HOST_CHECK(QueueType == DelayedWorkQueue && Work->DeviceObject == &Fdo);
    Work->Routine = WorkerRoutine;
    Work->Context = Context;
    Work->IsQueued = TRUE;
    Queued = Work;
}

VOID NTAPI USBPORT_DetachDumpEndpoint(PUSBPORT_DUMP_CONTEXT Context, PUSBPORT_ENDPOINT Endpoint) { }

static ULONG RunWork(VOID)
{
    ULONG Count = 0;

    while (Queued)
    {
        PWORK Work = Queued;

        Queued = NULL;
        Work->IsQueued = FALSE;
        Work->Routine(Work->DeviceObject, Work->Context);
        HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && !HeldCount);
        Count++;
    }
    WorkRuns += Count;
    return Count;
}

/* The last release is where a stop on another processor goes on */
VOID NTAPI ExReleaseRundownProtection(PEX_RUNDOWN_REF RunRef)
{
    if (RunRef->Count < 2)
        HostFail("a rundown is released too often");
    RunRef->Count -= 2;
    if (RundownHook)
        RundownHook(RunRef->Count <= 1);
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && !HeldCount);
    if (!((PRKEVENT)Object)->Header.SignalState)
        HostFail("the stop waits although no clearing is under way");
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI USBPORT_SendSetupPacket(PUSBPORT_DEVICE_HANDLE DeviceHandle, PDEVICE_OBJECT FdoDevice, PUSB_DEFAULT_PIPE_SETUP_PACKET SetupPacket,
                                       PVOID Buffer, ULONG Length, PULONG TransferedLen, PUSBD_STATUS pUSBDStatus)
{
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && !HeldCount && FdoDevice == &Fdo && !Buffer && !Length);
    HOST_CHECK_MSG(DeviceHandle->DeviceHandleLock > 0, "the hub can be removed while it is asked");
    if (RequestCount == MAX_REQUESTS)
        HostFail("too many requests");
    Requests[RequestCount].Hub = DeviceHandle;
    Requests[RequestCount].Packet = *SetupPacket;
    if (RequestHook)
        RequestHook();
    return RequestCount++ == FailedRequest ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS;
}

static VOID SignalEvent(PRKEVENT Event)
{
    Event->Header.SignalState = 1;
}

static VOID Discard(VOID)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Endpoints); i++)
    {
        if (Endpoints[i])
            USBPORT_FreeCommonBuffer(&Fdo, Endpoints[i]->HeaderBuffer);
        Endpoints[i] = NULL;
    }
}

/* Device behind InnerHub behind Hub behind the root hub; the translator is the one of Hub */
static VOID Start(UCHAR Type, UCHAR Address, USHORT DeviceAddress, USHORT TtNumber)
{
    ULONG i;

    Discard();
    StartController(0, TOTAL_USB20_BUS_BANDWIDTH);
    EventHook = SignalEvent;
    RequestHook = NULL;
    RundownHook = NULL;
    InitDevice(&RootHubDevice, UsbHighSpeed, 1);
    RootHubDevice.IsRootHub = TRUE;
    InitDevice(&Hub, UsbHighSpeed, HUB_ADDRESS);
    Hub.HubDeviceHandle = &RootHubDevice;
    InitDevice(&InnerHub, UsbFullSpeed, HUB_ADDRESS + 1);
    InnerHub.HubDeviceHandle = &Hub;
    InitDevice(&Device, UsbFullSpeed, DeviceAddress);
    Device.HubDeviceHandle = &InnerHub;
    memset(&Tt, 0, sizeof(Tt));
    Tt.DeviceAddress = HUB_ADDRESS;
    Tt.TtNumber = TtNumber;
    for (i = 0; i < RTL_NUMBER_OF(Endpoints); i++)
    {
        InitPipe(&Pipes[i], Type, Address + (Address ? i : 0), 64, 1);
        Endpoints[i] = OpenEndpointOf(&Device, &Pipes[i]);
        Endpoints[i]->EndpointProperties.DeviceAddress = DeviceAddress;
        Endpoints[i]->TtExtension = &Tt;
        Endpoints[i]->WorkerLink.Flink = NULL;
    }
    WorkItems = WorkRuns = RequestCount = 0;
    FailedRequest = MAXULONG;
    Queued = NULL;
    MiniportStatus = USBPORT_ENDPOINT_TT_BUFFER_DIRTY;
    HOST_CHECK(USBPORT_StartTtClear(&Fdo) == STATUS_SUCCESS);
    Calls[0] = 0;
    Signals = 0;
}

static BOOLEAN Queue(PUSBPORT_ENDPOINT Endpoint)
{
    BOOLEAN IsQueued;
    KIRQL OldIrql;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    HOST_CHECK(InterlockedIncrement(&Endpoint->LockCounter) == 0);
    IsQueued = USBPORT_QueueTtClear(Endpoint);
    if (!IsQueued)
        USBPORT_ReleaseEndpointLock(Endpoint);
    KeLowerIrql(OldIrql);
    return IsQueued;
}

static VOID CheckReleased(PUSBPORT_ENDPOINT Endpoint, const char *Name)
{
    HOST_CHECK_MSG(Endpoint->LockCounter == -1, "%s: the endpoint stays locked", Name);
    HOST_CHECK_MSG(Endpoint->WorkerLink.Flink != NULL, "%s: the endpoint is not visited", Name);
}

static VOID Stop(VOID)
{
    ULONG i;

    USBPORT_StopTtClear(Extension);
    USBPORT_StopTtClear(Extension);
    HOST_CHECK_MSG(!WorkItems, "%u work items are left", (unsigned)WorkItems);
    HOST_CHECK(!Hub.DeviceHandleLock && !InnerHub.DeviceHandleLock && !Device.DeviceHandleLock);
    for (i = 0; i < RTL_NUMBER_OF(Endpoints); i++)
        HOST_CHECK(Endpoints[i]->LockCounter == -1);
}

/* USB 2.0, 11.24.2.3: endpoint number, device address, type and direction in wValue, the port of the translator in wIndex */
static VOID TestRequest(UCHAR Type, UCHAR Address, USHORT DeviceAddress, USHORT TtNumber, ULONG Failure)
{
    USHORT Value = (Address & 0xF) | (USHORT)(DeviceAddress << 4) | (Address & 0x80 ? 0x8000 : 0);
    ULONG Expected = 1, i;
    char Name[100];

    snprintf(Name, sizeof(Name), "type %u, endpoint %02x of device %u, translator %u, failure %d", Type, Address, DeviceAddress, TtNumber,
             (int)Failure);
    Start(Type, Address, DeviceAddress, TtNumber);
    FailedRequest = Failure;
    HOST_CHECK(Queue(Endpoints[0]) && Endpoints[0]->LockCounter == 0 && Hub.DeviceHandleLock == 1 && !RequestCount);
    HOST_CHECK(RunWork() == 1);

    if (Type != USB_ENDPOINT_TYPE_CONTROL)
        Value |= 0x1000;
    else if (Failure != 0)
        Expected = 2;
    if (!TtNumber)
        Expected = 0;
    HOST_CHECK_MSG(RequestCount == Expected, "%s: %u requests", Name, (unsigned)RequestCount);
    for (i = 0; i < RequestCount; i++)
    {
        USHORT Direction = Type == USB_ENDPOINT_TYPE_CONTROL && !i ? 0x8000 : 0;

        HOST_CHECK_MSG(Requests[i].Hub == &Hub && Requests[i].Packet.bmRequestType.B == 0x23 && Requests[i].Packet.bRequest == 8 &&
                       Requests[i].Packet.wValue.W == (Value ^ Direction) && Requests[i].Packet.wIndex.W == TtNumber && !Requests[i].Packet.wLength,
                       "%s: request %u is %02x %02x %04x %04x %04x", Name, (unsigned)i, Requests[i].Packet.bmRequestType.B,
                       Requests[i].Packet.bRequest, Requests[i].Packet.wValue.W, Requests[i].Packet.wIndex.W, Requests[i].Packet.wLength);
    }
    CHECK_CALLS("status0 ", Name);
    CheckReleased(Endpoints[0], Name);
    Stop();
}

static VOID TestRequests(VOID)
{
    static const USHORT DeviceAddresses[] = { 2, 0x55, 0x7F };
    static const USHORT TtNumbers[] = { 0, 1, 7 };
    static const ULONG Failures[] = { MAXULONG, 0, 1 };
    ULONG i, j, k;

    for (i = 0; i < 3; i++)
    {
        for (j = 0; j < 3; j++)
        {
            for (k = 0; k < 3; k++)
            {
                TestRequest(USB_ENDPOINT_TYPE_CONTROL, 0, DeviceAddresses[i], TtNumbers[j], Failures[k]);
                TestRequest(USB_ENDPOINT_TYPE_BULK, 0x81, DeviceAddresses[i], TtNumbers[j], Failures[k]);
                TestRequest(USB_ENDPOINT_TYPE_BULK, 0x0D, DeviceAddresses[i], TtNumbers[j], Failures[k]);
            }
        }
    }
}

static VOID TestRefused(const char *Name)
{
    HOST_CHECK_MSG(!Queue(Endpoints[0]), "%s: the endpoint waits for the hub", Name);
    HOST_CHECK_MSG(!Queued && Endpoints[0]->LockCounter == -1, "%s: work is left", Name);
    CHECK_CALLS("", Name);
}

/* Which hub is asked, and when nobody can be asked */
static VOID TestHubs(VOID)
{
    Start(USB_ENDPOINT_TYPE_BULK, 0x81, 2, 1);
    Tt.DeviceAddress = HUB_ADDRESS + 1;
    HOST_CHECK(Queue(Endpoints[0]) && InnerHub.DeviceHandleLock == 1 && !Hub.DeviceHandleLock);
    HOST_CHECK(RunWork() == 1 && Requests[0].Hub == &InnerHub);
    Stop();

    Start(USB_ENDPOINT_TYPE_BULK, 0x81, 2, 1);
    Tt.DeviceAddress = 1;
    TestRefused("the root hub has no translator");
    Tt.DeviceAddress = 77;
    TestRefused("a hub that is not above the device");
    Tt.DeviceAddress = HUB_ADDRESS;
    Hub.Flags = DEVICE_HANDLE_FLAG_REMOVED;
    TestRefused("a removed hub");
    Hub.Flags = 0;
    Hub.DeviceHandleLock = -1;
    TestRefused("a hub that is being removed");
    HOST_CHECK(Hub.DeviceHandleLock == -1);
    Hub.DeviceHandleLock = 0;
    Endpoints[0]->TtExtension = NULL;
    TestRefused("no translator");
    Endpoints[0]->TtExtension = &Tt;
    Endpoints[0]->DeviceHandle = NULL;
    TestRefused("no device");
    Endpoints[0]->DeviceHandle = &Device;
    Stop();
    TestRefused("a stopped controller");

    /* It works again after the next start */
    HOST_CHECK(USBPORT_StartTtClear(&Fdo) == STATUS_SUCCESS);
    HOST_CHECK(Queue(Endpoints[0]) && RunWork() == 1 && RequestCount == 1);
    CHECK_CALLS("status0 ", "a second start");
    Stop();
}

static VOID TestGone(VOID)
{
    static const char *Names[] = { "the hub is removed meanwhile", "the translator is deleted meanwhile", "the endpoint is lost meanwhile",
                                   "the endpoint is closed meanwhile", "the miniport has gone on by itself" };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Names); i++)
    {
        Start(USB_ENDPOINT_TYPE_CONTROL, 0, 2, 1);
        HOST_CHECK(Queue(Endpoints[0]));
        if (i == 0)
            Hub.Flags = DEVICE_HANDLE_FLAG_REMOVED;
        else if (i == 1)
            Tt.Flags = USB2_TT_EXTENSION_FLAG_DELETED;
        else if (i == 2)
            Endpoints[0]->Flags |= ENDPOINT_FLAG_NUKE;
        else if (i == 3)
            Endpoints[0]->Flags |= ENDPOINT_FLAG_CLOSED;
        else
            MiniportStatus = USBPORT_ENDPOINT_RUN;
        HOST_CHECK(RunWork() == 1);
        HOST_CHECK_MSG(RequestCount == (i < 2 ? 0 : 2), "%s: %u requests", Names[i], (unsigned)RequestCount);
        CHECK_CALLS(i < 2 ? "status0 " : "", Names[i]);
        CheckReleased(Endpoints[0], Names[i]);
        Stop();
    }
}

static VOID TestMemory(VOID)
{
    Start(USB_ENDPOINT_TYPE_BULK, 0x81, 2, 1);
    HostPoolFailAfter = 0;
    HOST_CHECK_MSG(Queue(Endpoints[0]), "without memory the translator is not cleared");
    HostPoolFailAfter = -1;
    RunWork();
    HOST_CHECK(RequestCount == 1);
    CHECK_CALLS("status0 ", "a clearing without memory");
    Stop();
    HostPoolFailAfter = 0;
    HOST_CHECK(USBPORT_StartTtClear(&Fdo) == STATUS_INSUFFICIENT_RESOURCES);
    HostPoolFailAfter = -1;
    TestRefused("a start without memory");
    USBPORT_StopTtClear(Extension);
}

/* More endpoints are added at every step of the worker. Each of them is cleared once, in the order of their coming. */
static ULONG Steps, AddStep, Added;
static BOOLEAN IsStopping, IsStopped;

static VOID AddStepTaken(VOID)
{
    if (HeldCount || !AddStep || Steps++ != AddStep - 1 || Added)
        return;
    Added = 1;
    HOST_CHECK(Queue(Endpoints[1]) && Queue(Endpoints[2]));
}

static VOID LockStep(PKSPIN_LOCK Lock)
{
    HOST_CHECK_MSG(!IsStopped, "the worker takes a lock after the stop was let through");
    if (!Added)
        AddStepTaken();
}

static VOID RundownReleased(BOOLEAN IsLast)
{
    if (!Added)
        AddStepTaken();
}

static VOID TestQueue(VOID)
{
    ULONG i;

    Start(USB_ENDPOINT_TYPE_BULK, 0x81, 2, 1);
    HOST_CHECK(Queue(Endpoints[0]) && Queue(Endpoints[1]) && Queue(Endpoints[2]) && Hub.DeviceHandleLock == 3);
    HOST_CHECK_MSG(RunWork() == 1 && RequestCount == 3, "%u requests", (unsigned)RequestCount);
    for (i = 0; i < RequestCount; i++)
        HOST_CHECK_MSG((Requests[i].Packet.wValue.W & 0xF) == i + 1, "request %u is for endpoint %u", (unsigned)i, Requests[i].Packet.wValue.W & 0xF);
    Stop();

    IsStopped = FALSE;
    for (AddStep = 1, Added = 1; Added; AddStep++)
    {
        Start(USB_ENDPOINT_TYPE_BULK, 0x81, 2, 1);
        HOST_CHECK(Queue(Endpoints[0]));
        Steps = Added = 0;
        AcquireHook = ReleaseHook = LockStep;
        RequestHook = AddStepTaken;
        RundownHook = RundownReleased;
        RunWork();
        AcquireHook = ReleaseHook = NULL;
        HOST_CHECK_MSG(RequestCount == (Added ? 3 : 1), "added at step %u: %u requests", (unsigned)AddStep, (unsigned)RequestCount);
        for (i = 0; i < RequestCount; i++)
        {
            HOST_CHECK((Requests[i].Packet.wValue.W & 0xF) == i + 1);
            CheckReleased(Endpoints[i], "added meanwhile");
        }
        Stop();
    }
    HOST_CHECK_MSG(AddStep > 6, "only %u steps", (unsigned)AddStep);
}

/* The stop on another processor goes on at once, and the controller can be gone before the worker returns */
static VOID StopAtLastRelease(BOOLEAN IsLast)
{
    if (!IsLast || !IsStopping)
        return;
    IsStopping = FALSE;
    USBPORT_StopTtClear(Extension);
    IsStopped = TRUE;
}

static VOID TestStop(VOID)
{
    Start(USB_ENDPOINT_TYPE_BULK, 0x81, 2, 1);
    HOST_CHECK(Queue(Endpoints[0]) && Queue(Endpoints[1]));
    RundownHook = StopAtLastRelease;
    AddStep = 0;
    Added = 1;
    IsStopping = TRUE;
    AcquireHook = ReleaseHook = LockStep;
    HOST_CHECK(RunWork() == 1 && RequestCount == 2);
    AcquireHook = ReleaseHook = NULL;
    RundownHook = NULL;
    IsStopped = FALSE;
    Stop();
}

/* A pipe is closed: what the translator still has of its last transfer goes first */
static ULONG StateAtRequest;

static VOID NoteState(VOID)
{
    StateAtRequest = Endpoints[0]->StateNext;
    HOST_CHECK(Endpoints[0]->TtExtension == &Tt && Endpoints[0]->DeviceHandle == &Device);
}

static VOID TestClose(VOID)
{
    static const struct { UCHAR Type, Address; ULONG Requests; const char *Name; } Cases[] =
    {
        { USB_ENDPOINT_TYPE_BULK, 0x81, 1, "bulk" }, { USB_ENDPOINT_TYPE_CONTROL, 0, 2, "control" },
        { USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 0, "interrupt" }, { USB_ENDPOINT_TYPE_BULK, 2, 0, "Alps" },
        { USB_ENDPOINT_TYPE_BULK, 2, 0, "no translator" }, { USB_ENDPOINT_TYPE_BULK, 2, 0, "a removed hub" },
    };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        Start(Cases[i].Type, Cases[i].Address, 2, 1);
        MiniportStatus = USBPORT_ENDPOINT_RUN;
        InitializeListHead(&Tt.EndpointList);
        InsertTailList(&Tt.EndpointList, &Endpoints[0]->TtLink);
        if (i == 3)
        {
            Device.DeviceDescriptor.idVendor = 0x044E;
            Device.DeviceDescriptor.idProduct = 0x3010;
        }
        else if (i == 4)
        {
            Endpoints[0]->TtExtension = NULL;
        }
        else if (i == 5)
        {
            Hub.Flags = DEVICE_HANDLE_FLAG_REMOVED;
        }
        RequestHook = NoteState;
        StateAtRequest = USBPORT_ENDPOINT_ACTIVE;
        USBPORT_ClosePipe(&Device, &Fdo, &Pipes[0]);
        HOST_CHECK_MSG(RequestCount == Cases[i].Requests, "%s: %u requests to the hub", Cases[i].Name, (unsigned)RequestCount);
        HOST_CHECK_MSG(StateAtRequest == USBPORT_ENDPOINT_ACTIVE, "%s: the endpoint is removed first", Cases[i].Name);
        HOST_CHECK(Endpoints[0]->StateNext == USBPORT_ENDPOINT_REMOVE && !Endpoints[0]->DeviceHandle && !Hub.DeviceHandleLock);
        RequestHook = NULL;
        Stop();
    }
}

/* Whose transactions stay in a translator */
static VOID TestHasBuffer(VOID)
{
    static const struct
    {
        UCHAR Type;
        USHORT Vendor, Product;
        BOOLEAN HasDevice, HasTranslator, HasBuffer;
    } Cases[] =
    {
        { USB_ENDPOINT_TYPE_BULK, 0x1234, 0x5678, TRUE, TRUE, TRUE },
        { USB_ENDPOINT_TYPE_CONTROL, 0x1234, 0x5678, TRUE, TRUE, TRUE },
        { USB_ENDPOINT_TYPE_INTERRUPT, 0x1234, 0x5678, TRUE, TRUE, FALSE },
        { USB_ENDPOINT_TYPE_BULK, 0x044E, 0x3010, TRUE, TRUE, FALSE },
        { USB_ENDPOINT_TYPE_BULK, 0x044E, 0x3011, TRUE, TRUE, TRUE },
        { USB_ENDPOINT_TYPE_BULK, 0x044F, 0x3010, TRUE, TRUE, TRUE },
        { USB_ENDPOINT_TYPE_BULK, 0x1234, 0x5678, TRUE, FALSE, FALSE },
        { USB_ENDPOINT_TYPE_BULK, 0x1234, 0x5678, FALSE, TRUE, FALSE },
    };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        Start(Cases[i].Type, 0x81, 2, 1);
        Device.DeviceDescriptor.idVendor = Cases[i].Vendor;
        Device.DeviceDescriptor.idProduct = Cases[i].Product;
        Endpoints[0]->TtExtension = Cases[i].HasTranslator ? &Tt : NULL;
        Endpoints[0]->DeviceHandle = Cases[i].HasDevice ? &Device : NULL;
        HOST_CHECK_MSG(USBPORT_HasTtBuffer(Endpoints[0]) == Cases[i].HasBuffer, "case %u: a buffer is %s", (unsigned)i,
                       Cases[i].HasBuffer ? "forgotten" : "cleared for nothing");
        Endpoints[0]->DeviceHandle = &Device;
        Stop();
    }
}

/* A miniport that does not tell how its endpoints are */
static VOID TestNoStatus(VOID)
{
    Start(USB_ENDPOINT_TYPE_BULK, 0x81, 2, 1);
    Interface.Packet.GetEndpointStatus = NULL;
    HOST_CHECK(Queue(Endpoints[0]) && RunWork() == 1 && RequestCount == 1);
    CHECK_CALLS("", "a miniport without a status");
    CheckReleased(Endpoints[0], "a miniport without a status");
    Stop();
}

int main(void)
{
    TestRequests();
    TestHubs();
    TestGone();
    TestMemory();
    TestQueue();
    TestStop();
    TestClose();
    TestNoStatus();
    TestHasBuffer();
    Discard();
    CheckLockOrder();
    return HOST_CHECK_DONE();
}
