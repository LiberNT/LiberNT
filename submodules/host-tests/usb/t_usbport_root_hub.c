/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The root hub as a device: descriptors, requests to its ports, changes of the ports, and the power of companions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_devices.h"
#define ExAllocatePoolWithTag(Type, Size, Tag) USBPORT_AllocPoolWithTagDbg(Type, Size, Tag, __FILE__, __LINE__)
#define ExFreePoolWithTag(P, Tag) USBPORT_FreePoolWithTagDbg(P, Tag, __FILE__, __LINE__)
#include "drivers/usb/usbport/rhrequest.c"
#include "drivers/usb/usbport/rhstatus.c"
#include "drivers/usb/usbport/roothub.c"
#undef ExAllocatePoolWithTag
#undef ExFreePoolWithTag

#define COMPANIONS 3
#define MAX_PORTS  255
#define GUARD      0xEE
#define OUT_CLASS_PORT (BMREQUEST_CLASS << 5 | BMREQUEST_TO_OTHER)
#define OUT_CLASS_HUB  (BMREQUEST_CLASS << 5)
#define TO_HOST        0x80

static struct
{
    USBPORT_DEVICE_EXTENSION Extension;
    UCHAR Miniport[256];
} Companions[COMPANIONS];
static USBPORT_MINIPORT_INTERFACE CompanionInterfaces[COMPANIONS];
static DEVICE_OBJECT CompanionFdos[COMPANIONS];
static USBPORT_RHDEVICE_EXTENSION CompanionRootHubs[COMPANIONS];
static USBPORT_RH_DESCRIPTORS CompanionDescriptors[COMPANIONS];

/* What the miniport answers. Port 0 is the hub */
static ULONG Ports, PortStatus[MAX_PORTS + 1], CompanionPorts;
static USHORT DeviceStatus, FailedPort;
static MPSTATUS Answer;
static BOOLEAN ReportsFromInside;

/* What happened */
static ULONG Unlocked, IrqUnlocked, StatusCalls, Checks, Disables, Enables, WakeDpcs, Mappings;
static LONG References;
static BOOLEAN IsIrqEnabled, IsMappingFailing;
static USBPORT_PIPE_HANDLE StatusPipe;

typedef struct _HUB_REQUEST
{
    URB Urb;
    struct
    {
        MDL Mdl;
        PFN_NUMBER Pages[2];
    } Memory;
    KEVENT Event;
    UCHAR Buffer[320];
} HUB_REQUEST;

/* Something happens on another processor while the worker is in the miniport */
static VOID (*MiniportHook)(VOID);

VOID NTAPI USBPORT_HcQueueWakeDpc(PDEVICE_OBJECT FdoDevice)
{
    WakeDpcs++;
}

PVOID NTAPI MmMapLockedPagesSpecifyCache(PMDL Mdl, KPROCESSOR_MODE AccessMode, MEMORY_CACHING_TYPE CacheType, PVOID RequestedAddress,
                                         ULONG BugCheckOnFailure, ULONG Priority)
{
    HOST_CHECK(AccessMode == KernelMode && !BugCheckOnFailure);
    if (IsMappingFailing)
        return NULL;
    Mappings++;
    Mdl->MappedSystemVa = MmGetMdlVirtualAddress(Mdl);
    Mdl->MdlFlags |= MDL_MAPPED_TO_SYSTEM_VA;
    return Mdl->MappedSystemVa;
}

LONG_PTR FASTCALL ObfReferenceObject(PVOID Object)
{
    return ++References;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    return --References;
}

/* Every function for a port runs with the lock that the callbacks of the miniport have, and with the one of CheckController */
static ULONG EnterMiniport(PVOID MiniPortExtension)
{
    PUSBPORT_DEVICE_EXTENSION Owner = (PUSBPORT_DEVICE_EXTENSION)MiniPortExtension - 1;
    ULONG i;

    if (!IsHeld(&Owner->RootHubSpinLock) || !IsHeld(&Owner->MiniportSpinLock))
        Unlocked++;
    if (!(Owner->Flags & USBPORT_FLAG_HC_STARTED) ||
        ((Owner->Flags & USBPORT_FLAG_HC_SUSPEND) && (Owner->MiniPortFlags & USBPORT_MPFLAG_SUSPENDED)))
        HOST_CHECK_MSG(FALSE, "the miniport is asked for a port of a controller that does not run");
    if (Owner == Extension)
        return 0;
    for (i = 0; i < COMPANIONS && Owner != &Companions[i].Extension; i++)
        ;
    HOST_CHECK(i < COMPANIONS);
    return i + 1;
}

static VOID CallHook(VOID)
{
    if (MiniportHook)
        MiniportHook();
}

static MPSTATUS PortCall(PVOID MiniPortExtension, USHORT Port, const char *Name)
{
    ULONG Number = EnterMiniport(MiniPortExtension);

    CallHook();
    if (Number)
        Record("c%u:", (unsigned)Number);
    Record("%s%u ", Name, Port);
    return Answer;
}

#define PORT_FUNCTION(Name) \
    static MPSTATUS NTAPI Name(PVOID MiniPortExtension, USHORT Port) { return PortCall(MiniPortExtension, Port, #Name); }
PORT_FUNCTION(SetReset)
PORT_FUNCTION(SetPower)
PORT_FUNCTION(SetEnable)
PORT_FUNCTION(SetSuspend)
PORT_FUNCTION(ClearEnable)
PORT_FUNCTION(ClearPower)
PORT_FUNCTION(ClearSuspend)
PORT_FUNCTION(ClearEnableChange)
PORT_FUNCTION(ClearConnectChange)
PORT_FUNCTION(ClearResetChange)
PORT_FUNCTION(ClearSuspendChange)
PORT_FUNCTION(ClearOvercurrentChange)

static MPSTATUS NTAPI ChirpPort(PVOID MiniPortExtension, USHORT Port)
{
    CHECK_PASSIVE("RH_ChirpRootPort");
    Record("Chirp%u ", Port);
    return Answer;
}

static VOID NTAPI GetHubData(PVOID MiniPortExtension, PVOID RootHubData)
{
    PUSBPORT_ROOT_HUB_DATA Data = RootHubData;

    if (!(((PUSBPORT_DEVICE_EXTENSION)MiniPortExtension - 1)->Flags & USBPORT_FLAG_HC_STARTED))
        HOST_CHECK_MSG(FALSE, "a miniport that does not run is asked for its root hub");
    Data->NumberOfPorts = MiniPortExtension == Controller.Miniport ? Ports : CompanionPorts;
    Data->HubCharacteristics.AsUSHORT = 0x1234;
    Data->PowerOnToPowerGood = 0x56;
    Data->HubControlCurrent = 0x78;
}

static MPSTATUS NTAPI GetDeviceStatus(PVOID MiniPortExtension, PUSHORT Status)
{
    EnterMiniport(MiniPortExtension);
    *Status = DeviceStatus;
    return Answer;
}

static MPSTATUS NTAPI GetPortStatus(PVOID MiniPortExtension, USHORT Port, PUSB_PORT_STATUS_AND_CHANGE Status)
{
    EnterMiniport(MiniPortExtension);
    CallHook();
    StatusCalls++;
    HOST_CHECK_MSG(Port >= 1 && Port <= Ports, "the miniport is asked for port %u of %u", Port, (unsigned)Ports);
    HOST_CHECK(!Status->AsUlong32);
    if (FailedPort == Port)
        return MP_STATUS_ERROR;
    Status->AsUlong32 = PortStatus[Port];
    return Answer;
}

static MPSTATUS NTAPI GetHubStatus(PVOID MiniPortExtension, PUSB_HUB_STATUS_AND_CHANGE Status)
{
    EnterMiniport(MiniPortExtension);
    CallHook();
    StatusCalls++;
    HOST_CHECK(!Status->AsUlong32);
    if (FailedPort == MAX_PORTS + 1)
        return MP_STATUS_ERROR;
    Status->AsUlong32 = PortStatus[0];
    return Answer;
}

static VOID NTAPI DisableIrq(PVOID MiniPortExtension)
{
    HOST_CHECK(MiniPortExtension == Controller.Miniport);
    IsIrqEnabled = FALSE;
    Disables++;
}

static VOID NTAPI EnableIrq(PVOID MiniPortExtension)
{
    HOST_CHECK(MiniPortExtension == Controller.Miniport);
    if (!IsHeld(&Extension->MiniportInterruptsSpinLock))
        IrqUnlocked++;
    CallHook();
    IsIrqEnabled = TRUE;
    Enables++;
    if (ReportsFromInside)
    {
        ReportsFromInside = FALSE;
        PortStatus[1] = 0x10000;
        USBPORT_InvalidateRootHub(MiniPortExtension);
    }
}

static VOID NTAPI CheckQuietly(PVOID MiniPortExtension)
{
    CHECK_LOCKED("CheckController");
    Checks++;
    HOST_CHECK_MSG(!(Extension->Flags & USBPORT_FLAG_HC_SUSPEND), "a suspended controller is checked");
}

static VOID SetPacket(PUSBPORT_REGISTRATION_PACKET Packet)
{
    Packet->CheckController = CheckQuietly;
    Packet->RH_GetRootHubData = GetHubData;
    Packet->RH_GetStatus = GetDeviceStatus;
    Packet->RH_GetPortStatus = GetPortStatus;
    Packet->RH_GetHubStatus = GetHubStatus;
    Packet->RH_SetFeaturePortReset = SetReset;
    Packet->RH_SetFeaturePortPower = SetPower;
    Packet->RH_SetFeaturePortEnable = SetEnable;
    Packet->RH_SetFeaturePortSuspend = SetSuspend;
    Packet->RH_ClearFeaturePortEnable = ClearEnable;
    Packet->RH_ClearFeaturePortPower = ClearPower;
    Packet->RH_ClearFeaturePortSuspend = ClearSuspend;
    Packet->RH_ClearFeaturePortEnableChange = ClearEnableChange;
    Packet->RH_ClearFeaturePortConnectChange = ClearConnectChange;
    Packet->RH_ClearFeaturePortResetChange = ClearResetChange;
    Packet->RH_ClearFeaturePortSuspendChange = ClearSuspendChange;
    Packet->RH_ClearFeaturePortOvercurrentChange = ClearOvercurrentChange;
    Packet->RH_DisableIrq = DisableIrq;
    Packet->RH_EnableIrq = EnableIrq;
    Packet->RH_ChirpRootPort = ChirpPort;
}

/* A controller whose root hub has not started yet. The third companion belongs to another USB 2 controller */
static VOID StartHost(ULONG MiniportFlags, ULONG Version, ULONG NumberOfPorts)
{
    ULONG i;

    /* The blocks of the last run are not needed any more */
    while (BlockCount)
    {
        BlockCount--;
        munmap(Blocks[BlockCount].Pages, Blocks[BlockCount].Length + PAGE_SIZE);
    }
    StartBus(MiniportFlags, MiniportFlags & USB_MINIPORT_FLAGS_USB2 ? TOTAL_USB20_BUS_BANDWIDTH : TOTAL_USB11_BUS_BANDWIDTH);
    RemoveEntryList(&Root->DeviceHandleLink);
    memset(Root, 0xCC, sizeof(*Root));
    SetPacket(&Interface.Packet);
    Interface.Packet.MiniPortVersion = Version;
    Interface.Version = USB20_MINIPORT_INTERFACE_VERSION;
    Extension->CommonExtension.SelfDevice = &Fdo;
    Extension->VendorID = 0x8086;
    Extension->DeviceID = 0x24CD;
    Extension->RevisionID = 0x31;
    InitializeListHead(&USBPORT_USB1FdoList);
    InitializeListHead(&USBPORT_USB2FdoList);
    for (i = 0; i < COMPANIONS; i++)
    {
        memset(&Companions[i], 0, sizeof(Companions[i]));
        CompanionInterfaces[i] = Interface;
        CompanionInterfaces[i].Packet.MiniPortFlags = 0;
        CompanionFdos[i].DeviceExtension = &Companions[i].Extension;
        CompanionRootHubs[i].RootHubDescriptors = &CompanionDescriptors[i];
        CompanionRootHubs[i].CommonExtension.PnpStateFlags = USBPORT_PNP_STATE_STARTED;
        CompanionDescriptors[i].Descriptor.bNumberOfPorts = 2;
        Companions[i].Extension.CommonExtension.SelfDevice = &CompanionFdos[i];
        Companions[i].Extension.MiniPortExt = Companions[i].Miniport;
        Companions[i].Extension.MiniPortInterface = &CompanionInterfaces[i];
        Companions[i].Extension.RootHubPdo = &RootHubPdo;
        Companions[i].Extension.RootHubPdoExtension = &CompanionRootHubs[i];
        Companions[i].Extension.Flags = USBPORT_FLAG_HC_STARTED | USBPORT_FLAG_COMPANION_HC;
        Companions[i].Extension.PciFunctionNumber = i;
        Companions[i].Extension.PciDeviceNumber = i == 2;
        if (MiniportFlags & USB_MINIPORT_FLAGS_USB2)
            USBPORT_AddUSB1Fdo(&CompanionFdos[i]);
    }
    Ports = NumberOfPorts;
    CompanionPorts = 2;
    memset(PortStatus, 0, sizeof(PortStatus));
    DeviceStatus = 1;
    FailedPort = 0;
    Answer = MP_STATUS_SUCCESS;
    ReportsFromInside = IsIrqEnabled = IsMappingFailing = FALSE;
    MiniportHook = NULL;
    Unlocked = IrqUnlocked = Checks = StatusCalls = Disables = Enables = WakeDpcs = Mappings = 0;
    References = 0;
    memset(&StatusPipe, 0, sizeof(StatusPipe));
}

static VOID OpenHub(VOID)
{
    PUSB_ENDPOINT_DESCRIPTOR Descriptor;
    NTSTATUS Status;

    /* The hub driver had chosen a configuration before the controller was stopped */
    RootHub.ConfigurationValue = 0x23;
    Status = USBPORT_RootHubCreateDevice(&Fdo, &RootHubPdo);
    if (Status != STATUS_SUCCESS)
        HostFail("the root hub does not start: 0x%x", (unsigned)Status);
    Descriptor = &RootHub.RootHubDescriptors->EndPointDescriptor;
    InitPipe(&StatusPipe, Descriptor->bmAttributes, Descriptor->bEndpointAddress, Descriptor->wMaxPacketSize, Descriptor->bInterval);
    OpenEndpointOf(Root, &StatusPipe);
    HOST_CHECK(RootHub.Endpoint == StatusPipe.Endpoint && !RootHub.ConfigurationValue);
    Descriptor = &Root->PipeHandle.EndpointDescriptor;
    HOST_CHECK(Descriptor->bLength == 7 && Descriptor->bDescriptorType == USB_ENDPOINT_DESCRIPTOR_TYPE && !Descriptor->bEndpointAddress &&
               !Descriptor->bmAttributes && Descriptor->wMaxPacketSize == 64);
    Calls[0] = 0;
}

static VOID CloseHub(const char *Name)
{
    ULONG i;

    if (StatusPipe.Endpoint)
        USBPORT_ClosePipe(Root, &Fdo, &StatusPipe);
    HOST_CHECK(USBPORT_RemoveDevice(&Fdo, Root, 0) == STATUS_SUCCESS);
    USBPORT_FreePoolWithTagDbg(RootHub.RootHubDescriptors, USB_PORT_TAG, __FILE__, __LINE__);
    RootHub.RootHubDescriptors = NULL;
    for (i = 0; i < 5; i++)
        USBPORT_WorkerThreadHandler(&Fdo);
    HOST_CHECK_MSG(!PoolBlocks && IsListEmpty(&Extension->EndpointList) && IsListEmpty(&Extension->DeviceHandleList) && !References,
                   "%s: %d blocks, %u endpoints and %d references are left", Name, (int)PoolBlocks, (unsigned)CountList(&Extension->EndpointList),
                   (int)References);
    HOST_CHECK_MSG(!Unlocked, "%s: %u calls for a port without the locks of the root hub", Name, (unsigned)Unlocked);
    HOST_CHECK_MSG(!IrqUnlocked, "%s: %u times the interrupt is switched beside the DPC of the miniport", Name, (unsigned)IrqUnlocked);
}

static VOID InitRequest(HUB_REQUEST *Request, PUSBPORT_PIPE_HANDLE Pipe, ULONG Length, BOOLEAN IsRead)
{
    memset(Request, 0, sizeof(*Request));
    memset(Request->Buffer, GUARD, sizeof(Request->Buffer));
    HOST_CHECK(Length < sizeof(Request->Buffer));
    KeInitializeEvent(&Request->Event, NotificationEvent, FALSE);
    Request->Memory.Mdl.StartVa = PAGE_ALIGN(Request->Buffer);
    Request->Memory.Mdl.ByteOffset = BYTE_OFFSET(Request->Buffer);
    Request->Memory.Mdl.ByteCount = Length;
    Request->Memory.Mdl.MappedSystemVa = Request->Buffer;
    Request->Memory.Mdl.MdlFlags = MDL_MAPPED_TO_SYSTEM_VA;
    Request->Urb.UrbHeader.Length = sizeof(struct _URB_CONTROL_TRANSFER);
    Request->Urb.UrbHeader.Function = Pipe == &StatusPipe ? URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER : URB_FUNCTION_CONTROL_TRANSFER;
    Request->Urb.UrbHeader.UsbdDeviceHandle = Root;
    Request->Urb.UrbControlTransfer.PipeHandle = Pipe;
    Request->Urb.UrbControlTransfer.TransferFlags = IsRead ? USBD_TRANSFER_DIRECTION_IN : 0;
    Request->Urb.UrbControlTransfer.TransferBufferLength = Length;
    Request->Urb.UrbControlTransfer.TransferBufferMDL = Length ? &Request->Memory.Mdl : NULL;
}

static VOID SendRequest(HUB_REQUEST *Request)
{
    if (USBPORT_AllocateTransfer(&Fdo, &Request->Urb, Root, NULL, &Request->Event) != USBD_STATUS_SUCCESS)
        HostFail("no transfer");
    InterlockedIncrement(&Root->DeviceHandleLock);
    USBPORT_QueueTransferUrb(&Request->Urb);
}

static VOID Visit(VOID)
{
    ULONG i;

    for (i = 0; i < 3; i++)
    {
        USBPORT_WorkerThreadHandler(&Fdo);
        USBPORT_FlushDoneTransfers(&Fdo);
    }
}

static HUB_REQUEST Last;
static ULONG Hangs;

/* Returns the status of a control request, Last has the data */
static USBD_STATUS Control(UCHAR Type, UCHAR Code, USHORT Value, USHORT Index, USHORT SetupLength, ULONG Length)
{
    PUSB_DEFAULT_PIPE_SETUP_PACKET Setup = (PUSB_DEFAULT_PIPE_SETUP_PACKET)Last.Urb.UrbControlTransfer.SetupPacket;

    InitRequest(&Last, &Root->PipeHandle, Length, (Type & TO_HOST) != 0);
    Setup->bmRequestType.B = Type;
    Setup->bRequest = Code;
    Setup->wValue.W = Value;
    Setup->wIndex.W = Index;
    Setup->wLength = SetupLength;
    SendRequest(&Last);
    Visit();
    if (Last.Event.Header.SignalState)
        return Last.Urb.UrbHeader.Status;

    /* It ends when the miniport says something else */
    Hangs++;
    Answer = MP_STATUS_SUCCESS;
    USBPORT_InvalidateEndpointHandler(&Fdo, Root->PipeHandle.Endpoint, INVALIDATE_ENDPOINT_WORKER_THREAD);
    Visit();
    if (!Last.Event.Header.SignalState)
        HostFail("a request to the root hub never ends");
    return USBD_STATUS_PENDING;
}

/* The data is Data, and nothing was written behind it */
static BOOLEAN Got(const VOID *Data, ULONG Length)
{
    ULONG i;

    for (i = Length; i < sizeof(Last.Buffer) && Last.Buffer[i] == GUARD; i++)
        ;
    return i == sizeof(Last.Buffer) && !memcmp(Last.Buffer, Data, Length) && Last.Urb.UrbControlTransfer.TransferBufferLength == Length;
}

static const struct
{
    const char *Name;
    ULONG Flags, Version;
    BOOLEAN HasTt;
} Kinds[] =
{
    { "USB 1", 0, USB_MINIPORT_VERSION_OHCI, FALSE },
    { "USB 2", USB_MINIPORT_FLAGS_USB2, USB_MINIPORT_VERSION_EHCI, FALSE },
    { "USB 2 with a translator", USB_MINIPORT_FLAGS_USB2, USB_MINIPORT_VERSION_EHCI, TRUE },
    { "USB 3", USB_MINIPORT_FLAGS_USB3, USB_MINIPORT_VERSION_XHCI, FALSE },
};

static VOID TestDescriptors(VOID)
{
    static const UCHAR Counts[] = { 1, 2, 6, 7, 8, 9, 15, 16, 23, 30, 127, 255 };
    ULONG Kind, i, j, Length, MapLength, Requested;
    BOOLEAN IsUsb2;

    for (Kind = 0; Kind < RTL_NUMBER_OF(Kinds); Kind++)
    {
        for (i = 0; i < RTL_NUMBER_OF(Counts); i++)
        {
            UCHAR DeviceDescriptor[] = { 18, 1, 0, 1, 9, 1, 0, 8, 0x86, 0x80, 0xCD, 0x24, 0x31, 0, 0, 0, 0, 1 };
            UCHAR Configuration[] = { 9, 2, 25, 0, 1, 0x23, 0, 0x40, 0, 9, 4, 0, 0, 1, 9, 1, 0, 0, 7, 5, 0x81, 3, 0, 0, 10 };
            UCHAR HubDescriptor[7 + 64] = { 0, 0x29, Counts[i], 0x34, 0x12, 0x56, 0x78 };

            IsUsb2 = (Kinds[Kind].Flags & USB_MINIPORT_FLAGS_USB2) != 0;
            StartHost(Kinds[Kind].Flags, Kinds[Kind].Version, Counts[i]);
            if (Kinds[Kind].HasTt)
                Extension->UsbPortResources.Reserved |= USBPORT_RES_INTEGRATED_TT;
            OpenHub();
            HOST_CHECK(USBPORT_ValidateDeviceHandle(&Fdo, Root) && Root->IsRootHub && Root->Flags == DEVICE_HANDLE_FLAG_ROOTHUB);
            HOST_CHECK(Root->TtCount == (Kinds[Kind].HasTt ? Counts[i] : 0u) && !Root->DeviceAddress && !Root->DeviceHandleLock);
            HOST_CHECK_MSG(Root->DeviceSpeed == (IsUsb2 ? UsbHighSpeed : UsbFullSpeed), "%s: the speed is %u", Kinds[Kind].Name, Root->DeviceSpeed);
            HOST_CHECK(Root->PipeHandle.Endpoint->EndpointProperties.TransferType == USBPORT_TRANSFER_TYPE_CONTROL &&
                       Root->PipeHandle.Endpoint->EndpointProperties.TotalMaxPacketSize == 64);
            HOST_CHECK(StatusPipe.Endpoint->EndpointProperties.TransferType == USBPORT_TRANSFER_TYPE_INTERRUPT);

            MapLength = Counts[i] / 8 + 1;
            if (IsUsb2)
            {
                DeviceDescriptor[3] = 2;
                DeviceDescriptor[7] = 64;
            }
            Configuration[16] = Kinds[Kind].HasTt;
            Configuration[22] = (UCHAR)MapLength;
            HubDescriptor[0] = (UCHAR)(7 + 2 * MapLength);
            if (Kinds[Kind].Flags & USB_MINIPORT_FLAGS_USB3)
                HubDescriptor[1] = 0x2A;
            memset(&HubDescriptor[7 + MapLength], 0xFF, MapLength);

            for (Requested = 0; Requested < 90; Requested += Requested < 30 ? 1 : 7)
            {
                Length = min(Requested, 18);
                HOST_CHECK_MSG(Control(TO_HOST, USB_REQUEST_GET_DESCRIPTOR, 0x100, 0, (USHORT)Requested, Requested) == USBD_STATUS_SUCCESS &&
                               Got(DeviceDescriptor, Length), "%s, %u ports: %u bytes of the device descriptor", Kinds[Kind].Name, Counts[i],
                               (unsigned)Requested);
                Length = min(Requested, 25);
                HOST_CHECK_MSG(Control(TO_HOST, USB_REQUEST_GET_DESCRIPTOR, 0x200, 0, (USHORT)Requested, Requested) == USBD_STATUS_SUCCESS &&
                               Got(Configuration, Length), "%s, %u ports: %u bytes of the configuration descriptor", Kinds[Kind].Name, Counts[i],
                               (unsigned)Requested);
                for (j = 0; Requested && j < 3; j++)
                {
                    static const USHORT Types[] = { 0, 0x2900, 0x2A00 };

                    Length = min(Requested, 7 + 2 * MapLength);
                    HOST_CHECK_MSG(Control(TO_HOST | OUT_CLASS_HUB, USB_REQUEST_GET_DESCRIPTOR, Types[j], 0, (USHORT)Requested, Requested) ==
                                   USBD_STATUS_SUCCESS && Got(HubDescriptor, Length), "%s, %u ports: %u bytes of the hub descriptor %x",
                                   Kinds[Kind].Name, Counts[i], (unsigned)Requested, Types[j]);
                }
            }
            HOST_CHECK_MSG(!memcmp(&Root->DeviceDescriptor, DeviceDescriptor, sizeof(DeviceDescriptor)),
                           "%s: the driver of the hub does not get the device descriptor", Kinds[Kind].Name);
            CloseHub(Kinds[Kind].Name);
        }
    }
}

/* No memory at every place, and a miniport without ports */
static VOID TestFailedStart(VOID)
{
    ULONG Kind;
    LONG Fail;
    NTSTATUS Status;

    for (Kind = 0; Kind < RTL_NUMBER_OF(Kinds); Kind++)
    {
        for (Fail = -1, Status = STATUS_UNSUCCESSFUL; !NT_SUCCESS(Status) && Fail < 100; Fail++)
        {
            StartHost(Kinds[Kind].Flags, Kinds[Kind].Version, Fail < 0 ? 0 : 4);
            if (Kinds[Kind].HasTt)
                Extension->UsbPortResources.Reserved |= USBPORT_RES_INTEGRATED_TT;
            HostPoolFailAfter = Fail;
            Status = USBPORT_RootHubCreateDevice(&Fdo, &RootHubPdo);
            HostPoolFailAfter = -1;
            if (NT_SUCCESS(Status))
                break;
            HOST_CHECK(Status == (Fail < 0 ? STATUS_UNSUCCESSFUL : STATUS_INSUFFICIENT_RESOURCES));
            Visit();
            HOST_CHECK_MSG(!PoolBlocks && !RootHub.RootHubDescriptors && IsListEmpty(&Extension->DeviceHandleList) &&
                           IsListEmpty(&Extension->EndpointList), "%s, allocation %d: %d blocks, %u devices and %u endpoints are left",
                           Kinds[Kind].Name, (int)Fail, (int)PoolBlocks, (unsigned)CountList(&Extension->DeviceHandleList),
                           (unsigned)CountList(&Extension->EndpointList));
        }
        HOST_CHECK_MSG(Fail >= (Kinds[Kind].HasTt ? 6 : 2), "%s: only %d allocations", Kinds[Kind].Name, (int)Fail);
        CloseHub(Kinds[Kind].Name);
    }
}

static BOOLEAN IsStandardRequest(BOOLEAN IsRead, UCHAR Code, USHORT Value, USHORT Index, USHORT SetupLength, ULONG Length)
{
    switch (Code)
    {
        case USB_REQUEST_GET_STATUS: return IsRead && !Value && !Index && SetupLength == 2 && Length >= 2;
        case USB_REQUEST_SET_ADDRESS: return !IsRead && !Index && !SetupLength;
        case USB_REQUEST_GET_DESCRIPTOR: return IsRead && (Value == 0x100 || Value == 0x200);
        case USB_REQUEST_GET_CONFIGURATION: return IsRead && !Value && !Index && SetupLength == 1;
        case USB_REQUEST_SET_CONFIGURATION: return !IsRead && !Index && !SetupLength && (!Value || Value == 0x23);
        default: return FALSE;
    }
}

static VOID TestStandard(VOID)
{
    static const USHORT Values[] = { 0, 1, 2, 5, 0x23, 0x100, 0x101, 0x123, 0x200, 0x300, 0x600, 0x2900 };
    static const USHORT Lengths[][2] = { { 0, 0 }, { 1, 1 }, { 2, 2 }, { 2, 1 }, { 1, 0 }, { 2, 0 }, { 4, 4 }, { 18, 18 }, { 0, 4 } };
    UCHAR Type, Code, Address, Configuration;
    ULONG Value, Index, i;
    USBD_STATUS Status;
    BOOLEAN IsRead;

    StartHost(0, USB_MINIPORT_VERSION_OHCI, 4);
    OpenHub();
    HOST_CHECK(Control(TO_HOST, USB_REQUEST_GET_CONFIGURATION, 0, 0, 1, 1) == USBD_STATUS_SUCCESS && Got("", 1));
    HOST_CHECK(Control(TO_HOST, USB_REQUEST_GET_STATUS, 0, 0, 2, 2) == USBD_STATUS_SUCCESS && Got("\1", 2));

    for (Type = 0; Type < 2; Type++)
    {
        IsRead = Type != 0;
        for (Code = 0; Code < 14; Code++)
        {
            for (Value = 0; Value < RTL_NUMBER_OF(Values); Value++)
            {
                for (Index = 0; Index < 2; Index++)
                {
                    for (i = 0; i < RTL_NUMBER_OF(Lengths); i++)
                    {
                        Address = (UCHAR)Root->DeviceAddress;
                        Configuration = (UCHAR)RootHub.ConfigurationValue;
                        Status = Control(IsRead ? TO_HOST : 0, Code, Values[Value], (USHORT)Index, Lengths[i][0], Lengths[i][1]);
                        if (IsStandardRequest(IsRead, Code, Values[Value], (USHORT)Index, Lengths[i][0], Lengths[i][1]))
                        {
                            HOST_CHECK_MSG(Status == USBD_STATUS_SUCCESS, "request %u (%x, %x, %u) of %u bytes ended with 0x%x", Code,
                                           Values[Value], (unsigned)Index, Lengths[i][0], Lengths[i][1], (unsigned)Status);
                            if (Code == USB_REQUEST_SET_ADDRESS)
                                Address = (UCHAR)Values[Value];
                            if (Code == USB_REQUEST_SET_CONFIGURATION)
                                Configuration = (UCHAR)Values[Value];
                            if (Code == USB_REQUEST_GET_CONFIGURATION)
                                HOST_CHECK(Got(&Configuration, Lengths[i][1]));
                            if (Code == USB_REQUEST_GET_STATUS)
                                HOST_CHECK(Got("\1", 2));
                        }
                        else
                        {
                            HOST_CHECK_MSG(Status == USBD_STATUS_STALL_PID && Got("", 0), "request %u (%x, %x, %u) of %u bytes: 0x%x, %u bytes",
                                           Code, Values[Value], (unsigned)Index, Lengths[i][0], Lengths[i][1], (unsigned)Status,
                                           (unsigned)Last.Urb.UrbControlTransfer.TransferBufferLength);
                        }
                        HOST_CHECK(Root->DeviceAddress == Address && RootHub.ConfigurationValue == Configuration);
                    }
                }
            }
        }
    }
    for (i = 1; i < 10; i++)
    {
        Answer = i;
        HOST_CHECK_MSG(Control(TO_HOST, USB_REQUEST_GET_STATUS, 0, 0, 2, 2) == USBD_STATUS_STALL_PID, "the miniport's status %u", (unsigned)i);
    }
    Answer = MP_STATUS_SUCCESS;

    /* Requests of a vendor and of the reserved type */
    HOST_CHECK(Control(TO_HOST | BMREQUEST_VENDOR << 5, USB_REQUEST_GET_DESCRIPTOR, 0x100, 0, 18, 18) == USBD_STATUS_STALL_PID);
    HOST_CHECK(Control(TO_HOST | 3 << 5, USB_REQUEST_GET_DESCRIPTOR, 0x100, 0, 18, 18) == USBD_STATUS_STALL_PID);
    HOST_CHECK(!Calls[0]);
    CloseHub("standard requests");
    HOST_CHECK_MSG(!Hangs, "%u requests hang", (unsigned)Hangs);
}

static VOID TestStatus(VOID)
{
    static const USHORT Lengths[][2] = { { 4, 4 }, { 8, 8 }, { 4, 3 }, { 3, 3 }, { 3, 4 }, { 0, 0 }, { 4, 0 }, { 8, 4 } };
    static const USHORT Indexes[] = { 0, 1, 2, 4, 9, 10, 11, 0x101, 0x8001, 0xFFFF };
    ULONG i, j, Recipient, Before;
    USBD_STATUS Status;
    BOOLEAN IsValid;
    USHORT Port;

    StartHost(0, USB_MINIPORT_VERSION_OHCI, 10);
    OpenHub();
    PortStatus[0] = 0x00030002;
    for (i = 1; i <= Ports; i++)
        PortStatus[i] = 0x01010103 * i;
    for (i = 0; i < RTL_NUMBER_OF(Lengths); i++)
    {
        for (Recipient = 0; Recipient < 4; Recipient++)
        {
            for (j = 0; j < RTL_NUMBER_OF(Indexes); j++)
            {
                Port = Indexes[j];
                IsValid = Lengths[i][0] >= 4 && Lengths[i][1] >= 4 && (Recipient != BMREQUEST_TO_OTHER || (Port >= 1 && Port <= Ports));
                Before = StatusCalls;
                Status = Control((UCHAR)(TO_HOST | OUT_CLASS_HUB | Recipient), USB_REQUEST_GET_STATUS, 0, Port, Lengths[i][0], Lengths[i][1]);
                HOST_CHECK_MSG(IsValid ? Status == USBD_STATUS_SUCCESS && Got(&PortStatus[Recipient == BMREQUEST_TO_OTHER ? Port : 0], 4)
                                       : Status == USBD_STATUS_STALL_PID && Got("", 0),
                               "status of %u at %x with %u and %u bytes: 0x%x, %u bytes", (unsigned)Recipient, Port, Lengths[i][0], Lengths[i][1],
                               (unsigned)Status, (unsigned)Last.Urb.UrbControlTransfer.TransferBufferLength);
                HOST_CHECK(StatusCalls - Before == IsValid);
            }
        }
    }
    for (i = 1; i < 10; i++)
    {
        for (Recipient = 0; Recipient < 4; Recipient += 3)
        {
            Answer = i;
            Status = Control((UCHAR)(TO_HOST | OUT_CLASS_HUB | Recipient), USB_REQUEST_GET_STATUS, 0, 1, 4, 4);
            HOST_CHECK_MSG(Status == USBD_STATUS_STALL_PID, "status %u of the miniport for %u: 0x%x", (unsigned)i, (unsigned)Recipient, (unsigned)Status);
        }
    }
    Answer = MP_STATUS_SUCCESS;
    CloseHub("status");
    HOST_CHECK_MSG(!Hangs, "%u requests hang", (unsigned)Hangs);
}

static const char *NameOfFeature(BOOLEAN IsSet, ULONG Feature)
{
    switch (Feature)
    {
        case 1: return IsSet ? "SetEnable" : "ClearEnable";
        case 2: return IsSet ? "SetSuspend" : "ClearSuspend";
        case 4: return IsSet ? "SetReset" : NULL;
        case 8: return IsSet ? "SetPower" : "ClearPower";
        case 16: return IsSet ? NULL : "ClearConnectChange";
        case 17: return IsSet ? NULL : "ClearEnableChange";
        case 18: return IsSet ? NULL : "ClearSuspendChange";
        case 19: return IsSet ? NULL : "ClearOvercurrentChange";
        case 20: return IsSet ? NULL : "ClearResetChange";
        default: return NULL;
    }
}

static VOID TestFeatures(VOID)
{
    static const USHORT Indexes[] = { 0, 1, 3, 9, 10, 0x101, 0xFFFF };
    ULONG IsSet, Feature, Recipient, i, Status;
    char Expected[64];
    const char *Name;
    USBD_STATUS Ended;
    BOOLEAN IsKnown;
    UCHAR Code;

    StartHost(0, USB_MINIPORT_VERSION_OHCI, 9);
    OpenHub();
    for (IsSet = 0; IsSet < 2; IsSet++)
    {
        Code = IsSet ? USB_REQUEST_SET_FEATURE : USB_REQUEST_CLEAR_FEATURE;
        for (Feature = 0; Feature < 34; Feature++)
        {
            for (Recipient = 0; Recipient < 4; Recipient++)
            {
                for (i = 0; i < RTL_NUMBER_OF(Indexes); i++)
                {
                    Expected[0] = 0;
                    if (Recipient == BMREQUEST_TO_OTHER)
                    {
                        Name = NameOfFeature((BOOLEAN)IsSet, Feature);
                        IsKnown = Name && Indexes[i] >= 1 && Indexes[i] <= Ports;
                        if (IsKnown)
                            snprintf(Expected, sizeof(Expected), "%s%u ", Name, Indexes[i]);
                    }
                    else
                    {
                        IsKnown = !IsSet && Feature < 2;
                        if (IsKnown && Feature)
                            strcpy(Expected, "ClearOvercurrentChange0 ");
                    }
                    Ended = Control((UCHAR)(OUT_CLASS_HUB | Recipient), Code, (USHORT)Feature, Indexes[i], 0, 0);
                    HOST_CHECK_MSG(Ended == (IsKnown ? USBD_STATUS_SUCCESS : USBD_STATUS_STALL_PID) && !strcmp(Calls, Expected),
                                   "%s feature %u of %u at %x: 0x%x, \"%s\"", IsSet ? "set" : "clear", (unsigned)Feature, (unsigned)Recipient,
                                   Indexes[i], (unsigned)Ended, Calls);
                    Calls[0] = 0;
                }
            }
            for (Status = 1; Status < 10; Status++)
            {
                if (NameOfFeature((BOOLEAN)IsSet, Feature))
                {
                    Answer = Status;
                    Ended = Control(OUT_CLASS_PORT, Code, (USHORT)Feature, 1, 0, 0);
                    HOST_CHECK_MSG(Ended == USBD_STATUS_STALL_PID, "%s feature %u, status %u of the miniport: 0x%x", IsSet ? "set" : "clear",
                                   (unsigned)Feature, (unsigned)Status, (unsigned)Ended);
                }
            }
            Answer = MP_STATUS_SUCCESS;
            Calls[0] = 0;
        }
    }
    for (i = 0; i < 14; i++)
    {
        if (i == USB_REQUEST_GET_STATUS || i == USB_REQUEST_CLEAR_FEATURE || i == USB_REQUEST_SET_FEATURE || i == USB_REQUEST_GET_DESCRIPTOR)
            continue;
        HOST_CHECK(Control(OUT_CLASS_PORT, (UCHAR)i, 1, 1, 0, 0) == USBD_STATUS_STALL_PID);
        HOST_CHECK(Control(TO_HOST | OUT_CLASS_HUB, (UCHAR)i, 0, 0, 4, 4) == USBD_STATUS_STALL_PID);
    }
    HOST_CHECK(Control(OUT_CLASS_HUB, USB_REQUEST_GET_DESCRIPTOR, 0x2900, 0, 9, 9) == USBD_STATUS_STALL_PID);
    HOST_CHECK(Control(TO_HOST | OUT_CLASS_HUB, USB_REQUEST_GET_DESCRIPTOR, 0x2901, 0, 9, 9) == USBD_STATUS_STALL_PID);
    HOST_CHECK(Control(TO_HOST | OUT_CLASS_HUB, USB_REQUEST_GET_DESCRIPTOR, 0x0100, 0, 9, 9) == USBD_STATUS_STALL_PID);
    HOST_CHECK(Control(TO_HOST | OUT_CLASS_HUB, USB_REQUEST_GET_DESCRIPTOR, 0x0200, 0, 9, 9) == USBD_STATUS_STALL_PID);
    HOST_CHECK(!Calls[0]);
    CloseHub("features");
    HOST_CHECK_MSG(!Hangs, "%u requests hang", (unsigned)Hangs);
}

/* Power for a port of a USB 2 hub: the ports of its companions have it first, but not those of one that does not run */
static VOID TestCompanionPower(VOID)
{
    ULONG Mode;

    for (Mode = 0; Mode < 6; Mode++)
    {
        StartHost(USB_MINIPORT_FLAGS_USB2, USB_MINIPORT_VERSION_EHCI, 4);
        OpenHub();
        HOST_CHECK(Control(OUT_CLASS_PORT, USB_REQUEST_SET_FEATURE, FEATURE_PORT_RESET, 3, 0, 0) == USBD_STATUS_SUCCESS);
        CHECK_CALLS("SetReset3 ", "reset");
        switch (Mode)
        {
            case 1: Companions[0].Extension.Flags &= ~USBPORT_FLAG_HC_STARTED; break;
            case 2:
                Companions[1].Extension.Flags |= USBPORT_FLAG_HC_SUSPEND;
                Companions[1].Extension.MiniPortFlags |= USBPORT_MPFLAG_SUSPENDED;
                break;
            case 3: InitializeListHead(&USBPORT_USB1FdoList); break;
            case 4: HostPoolFailAfter = 1; break; /* the transfer comes first, then the list of the companions */
            case 5: Interface.Packet.MiniPortFlags = 0; break; /* a companion has none itself */
        }
        HOST_CHECK(Control(OUT_CLASS_PORT, USB_REQUEST_SET_FEATURE, FEATURE_PORT_POWER, 3, 0, 0) == USBD_STATUS_SUCCESS);
        HostPoolFailAfter = -1;
        CHECK_CALLS(Mode == 0 ? "c1:SetPower1 c1:SetPower2 c2:SetPower1 c2:SetPower2 SetPower3 " :
                    Mode == 1 ? "c2:SetPower1 c2:SetPower2 SetPower3 " : Mode == 2 ? "c1:SetPower1 c1:SetPower2 SetPower3 " : "SetPower3 ",
                    "power");
        HOST_CHECK(Control(OUT_CLASS_PORT, USB_REQUEST_SET_FEATURE, FEATURE_PORT_POWER, 5, 0, 0) == USBD_STATUS_STALL_PID);
        CHECK_CALLS("", "power for a port that is not there");
        HOST_CHECK(Control(OUT_CLASS_PORT, USB_REQUEST_CLEAR_FEATURE, FEATURE_PORT_POWER, 3, 0, 0) == USBD_STATUS_SUCCESS);
        CHECK_CALLS("ClearPower3 ", "power off");
        CloseHub("power");
    }
}

static VOID RecordWait(VOID)
{
    Record("wait ");
    NextFrame();
}

static VOID TestChirp(VOID)
{
    ULONG Mode;

    for (Mode = 0; Mode < 5; Mode++)
    {
        StartHost(USB_MINIPORT_FLAGS_USB2, USB_MINIPORT_VERSION_EHCI, 3);
        WaitHook = RecordWait;
        if (Mode == 1)
            Companions[1].Extension.Flags &= ~USBPORT_FLAG_HC_STARTED;
        if (Mode == 2)
            InitializeListHead(&USBPORT_USB1FdoList);
        if (Mode == 3)
            Interface.Version = USB20_MINIPORT_INTERFACE_VERSION - 1;
        if (Mode == 4)
            Answer = MP_STATUS_ERROR;
        Waits = 0;
        WaitedTime = 0;
        USBPORT_RootHubPowerAndChirpAllCcPorts(&Fdo);
        CHECK_CALLS(Mode == 1 ? "SetPower1 SetPower2 SetPower3 wait c1:SetPower1 c1:SetPower2 wait Chirp1 Chirp2 Chirp3 " :
                    Mode == 2 ? "SetPower1 SetPower2 SetPower3 wait wait Chirp1 Chirp2 Chirp3 " :
                    Mode == 3 ? "SetPower1 SetPower2 SetPower3 wait c1:SetPower1 c1:SetPower2 c2:SetPower1 c2:SetPower2 wait " :
                    "SetPower1 SetPower2 SetPower3 wait c1:SetPower1 c1:SetPower2 c2:SetPower1 c2:SetPower2 wait Chirp1 Chirp2 Chirp3 ", "chirp");
        HOST_CHECK_MSG(WaitedTime >= 110 * 10000 && !References && !PoolBlocks, "chirp: %d references, %d blocks", (int)References, (int)PoolBlocks);
        HOST_CHECK_MSG(!Unlocked, "chirp: %u calls for a port without the locks of the root hub", (unsigned)Unlocked);
    }
}

/* Every change bit at every port, with every length of the buffer */
static VOID TestChanges(VOID)
{
    static const UCHAR Counts[] = { 1, 7, 8, 15, 16, 255 };
    static HUB_REQUEST Request;
    UCHAR Expected[64];
    ULONG i, Port, Bit, Length, MapLength;
    BOOLEAN IsChange;

    for (i = 0; i < RTL_NUMBER_OF(Counts); i++)
    {
        MapLength = Counts[i] / 8 + 1;
        for (Port = 0; Port <= Counts[i]; Port += Counts[i] > 16 && Port > 16 && Port < 247 ? 7 : 1)
        {
            for (Bit = 0; Bit < 32; Bit += Counts[i] > 16 ? 3 : 1)
            {
                StartHost(0, USB_MINIPORT_VERSION_OHCI, Counts[i]);
                OpenHub();
                PortStatus[Port] = 1u << Bit;
                IsChange = Bit >= 16 && Bit < (Port ? 24u : 18u);
                Length = MapLength + Bit % 3;
                InitRequest(&Request, &StatusPipe, Length, TRUE);
                SendRequest(&Request);
                Visit();
                memset(Expected, 0, sizeof(Expected));
                if (IsChange)
                    Expected[Port / 8] = 1 << Port % 8;
                HOST_CHECK_MSG(Request.Event.Header.SignalState == IsChange, "%u ports, bit %u of port %u: the request %s", Counts[i],
                               (unsigned)Bit, (unsigned)Port, IsChange ? "waits" : "ends");
                HOST_CHECK_MSG(IsIrqEnabled == !IsChange, "%u ports, bit %u of port %u: the interrupt is %s", Counts[i], (unsigned)Bit,
                               (unsigned)Port, IsIrqEnabled ? "on" : "off");
                HOST_CHECK(Request.Buffer[Length] == GUARD);
                if (!IsChange)
                {
                    PortStatus[1] = 0x10000;
                    memset(Expected, 0, sizeof(Expected));
                    Expected[0] = 2;
                    USBPORT_InvalidateRootHub(Controller.Miniport);
                    HOST_CHECK(!IsIrqEnabled);
                    Visit();
                }
                HOST_CHECK_MSG(Request.Event.Header.SignalState && Request.Urb.UrbHeader.Status == USBD_STATUS_SUCCESS &&
                               !memcmp(Request.Buffer, Expected, Length), "%u ports, bit %u of port %u: status 0x%x, map %02x %02x", Counts[i],
                               (unsigned)Bit, (unsigned)Port, (unsigned)Request.Urb.UrbHeader.Status, Request.Buffer[0], Request.Buffer[1]);
                HOST_CHECK_MSG(Request.Urb.UrbControlTransfer.TransferBufferLength == MapLength, "%u ports: %u bytes are reported", Counts[i],
                               (unsigned)Request.Urb.UrbControlTransfer.TransferBufferLength);
                CloseHub("changes");
            }
        }
        /* A buffer that is too small, and none */
        for (Length = 0; Length < MapLength; Length++)
        {
            StartHost(0, USB_MINIPORT_VERSION_OHCI, Counts[i]);
            OpenHub();
            PortStatus[1] = 0x10000;
            InitRequest(&Request, &StatusPipe, Length, TRUE);
            SendRequest(&Request);
            Visit();
            HOST_CHECK(Request.Event.Header.SignalState && Request.Urb.UrbHeader.Status == USBD_STATUS_STALL_PID && !StatusCalls &&
                       Request.Buffer[0] == GUARD && !Request.Urb.UrbControlTransfer.TransferBufferLength);
            CloseHub("small buffer");
        }
    }
    /* The miniport cannot tell */
    for (Port = 1; Port <= MAX_PORTS + 1; Port += Port < 4 ? 1 : MAX_PORTS + 1 - Port)
    {
        StartHost(0, USB_MINIPORT_VERSION_OHCI, 4);
        OpenHub();
        PortStatus[2] = 0x10000;
        FailedPort = (USHORT)Port;
        InitRequest(&Request, &StatusPipe, 1, TRUE);
        SendRequest(&Request);
        Visit();
        HOST_CHECK(Request.Event.Header.SignalState && Request.Urb.UrbHeader.Status == USBD_STATUS_STALL_PID && !Enables);
        CloseHub("failed status");
        if (Port > MAX_PORTS)
            break;
    }
}

static VOID CancelRequest(HUB_REQUEST *Request)
{
    PUSBPORT_TRANSFER Transfer = Request->Urb.UrbControlTransfer.hca.Reserved8[0];

    InterlockedOr((PLONG)&Transfer->Flags, TRANSFER_FLAG_CANCELED);
    USBPORT_InvalidateEndpointHandler(&Fdo, StatusPipe.Endpoint, INVALIDATE_ENDPOINT_WORKER_THREAD);
    Visit();
}

/* Several requests wait for a change; any of them can be cancelled, the others end in their order */
static VOID TestWaiting(VOID)
{
    static HUB_REQUEST Requests[3];
    ULONG Cancelled, i;

    for (Cancelled = 0; Cancelled < 8; Cancelled++)
    {
        StartHost(0, USB_MINIPORT_VERSION_OHCI, 4);
        OpenHub();
        for (i = 0; i < 3; i++)
        {
            InitRequest(&Requests[i], &StatusPipe, 1, TRUE);
            SendRequest(&Requests[i]);
        }
        Visit();
        for (i = 0; i < 3; i++)
            HOST_CHECK(!Requests[i].Event.Header.SignalState);
        for (i = 3; i-- > 0;)
        {
            if (!(Cancelled >> i & 1))
                continue;
            CancelRequest(&Requests[i]);
            HOST_CHECK_MSG(Requests[i].Event.Header.SignalState && Requests[i].Urb.UrbHeader.Status == USBD_STATUS_CANCELED,
                           "request %u of 3 is cancelled while the others wait: 0x%x", (unsigned)i, (unsigned)Requests[i].Urb.UrbHeader.Status);
            HOST_CHECK(!Requests[i].Urb.UrbControlTransfer.TransferBufferLength);
        }
        PortStatus[3] = 0x20000;
        USBPORT_InvalidateRootHub(Controller.Miniport);
        for (i = 0; i < 3; i++)
            Visit();
        for (i = 0; i < 3; i++)
        {
            HOST_CHECK(Requests[i].Event.Header.SignalState);
            if (!(Cancelled >> i & 1))
                HOST_CHECK(Requests[i].Urb.UrbHeader.Status == USBD_STATUS_SUCCESS && Requests[i].Buffer[0] == 8);
        }
        HOST_CHECK(IsListEmpty(&StatusPipe.Endpoint->TransferList));
        CloseHub("waiting");
    }

    /* The pipe is closed while a request waits */
    StartHost(0, USB_MINIPORT_VERSION_OHCI, 4);
    OpenHub();
    InitRequest(&Requests[0], &StatusPipe, 1, TRUE);
    SendRequest(&Requests[0]);
    Visit();
    USBPORT_AbortEndpoint(&Fdo, StatusPipe.Endpoint, NULL);
    Visit();
    HOST_CHECK(Requests[0].Event.Header.SignalState && Requests[0].Urb.UrbHeader.Status == USBD_STATUS_CANCELED);
    CloseHub("abort");
}

/* The miniport finds a change while its interrupt is switched on */
static VOID TestChangeFromInside(VOID)
{
    static HUB_REQUEST Request;

    StartHost(USB_MINIPORT_FLAGS_USB3, USB_MINIPORT_VERSION_XHCI, 4);
    OpenHub();
    ReportsFromInside = TRUE;
    InitRequest(&Request, &StatusPipe, 1, TRUE);
    SendRequest(&Request);
    Visit();
    HOST_CHECK(Request.Event.Header.SignalState && Request.Urb.UrbHeader.Status == USBD_STATUS_SUCCESS && Request.Buffer[0] == 2);
    HOST_CHECK(!IsIrqEnabled);
    CloseHub("change from inside");
}

/* A buffer that the client has not mapped */
static VOID TestMapping(VOID)
{
    static HUB_REQUEST Request;
    ULONG IsFailing;

    for (IsFailing = 0; IsFailing < 2; IsFailing++)
    {
        StartHost(0, USB_MINIPORT_VERSION_OHCI, 4);
        OpenHub();
        PortStatus[1] = 0x10000;
        IsMappingFailing = IsFailing != 0;
        InitRequest(&Request, &StatusPipe, 1, TRUE);
        Request.Memory.Mdl.MappedSystemVa = NULL;
        Request.Memory.Mdl.MdlFlags = MDL_PAGES_LOCKED;
        SendRequest(&Request);
        Visit();
        HOST_CHECK_MSG(Request.Event.Header.SignalState && (IsFailing ? Request.Urb.UrbHeader.Status == USBD_STATUS_STALL_PID :
                       Request.Urb.UrbHeader.Status == USBD_STATUS_SUCCESS && Request.Buffer[0] == 2 && Mappings == 1),
                       "a buffer that is not mapped: 0x%x", (unsigned)Request.Urb.UrbHeader.Status);

        InitRequest(&Request, &Root->PipeHandle, 18, TRUE);
        ((PUSB_DEFAULT_PIPE_SETUP_PACKET)Request.Urb.UrbControlTransfer.SetupPacket)->bmRequestType.B = TO_HOST;
        ((PUSB_DEFAULT_PIPE_SETUP_PACKET)Request.Urb.UrbControlTransfer.SetupPacket)->bRequest = USB_REQUEST_GET_DESCRIPTOR;
        ((PUSB_DEFAULT_PIPE_SETUP_PACKET)Request.Urb.UrbControlTransfer.SetupPacket)->wValue.W = 0x100;
        ((PUSB_DEFAULT_PIPE_SETUP_PACKET)Request.Urb.UrbControlTransfer.SetupPacket)->wLength = 18;
        Request.Memory.Mdl.MappedSystemVa = NULL;
        Request.Memory.Mdl.MdlFlags = MDL_PAGES_LOCKED;
        SendRequest(&Request);
        Visit();
        HOST_CHECK(Request.Event.Header.SignalState && (IsFailing ? Request.Urb.UrbHeader.Status == USBD_STATUS_STALL_PID :
                   Request.Urb.UrbHeader.Status == USBD_STATUS_SUCCESS && Request.Buffer[0] == 18));
        CloseHub("mapping");
    }
}

/* The controller sleeps, or is gone: the miniport cannot be asked for its ports */
static VOID TestUnreachable(VOID)
{
    static HUB_REQUEST Request;
    ULONG IsGone;

    for (IsGone = 0; IsGone < 2; IsGone++)
    {
        StartHost(0, USB_MINIPORT_VERSION_OHCI, 4);
        OpenHub();
        InitRequest(&Request, &StatusPipe, 1, TRUE);
        SendRequest(&Request);
        Visit();
        HOST_CHECK(IsIrqEnabled && !Request.Event.Header.SignalState);
        StatusCalls = 0;
        if (IsGone)
        {
            Extension->Flags &= ~USBPORT_FLAG_HC_STARTED;
        }
        else
        {
            Extension->Flags |= USBPORT_FLAG_HC_SUSPEND;
            Extension->MiniPortFlags |= USBPORT_MPFLAG_SUSPENDED;
        }
        Checks = 0;
        USBPORT_InvalidateEndpointHandler(&Fdo, Root->PipeHandle.Endpoint, INVALIDATE_ENDPOINT_WORKER_THREAD);
        USBPORT_InvalidateRootHub(Controller.Miniport);
        Visit();
        HOST_CHECK(!Request.Event.Header.SignalState && !StatusCalls && (IsGone || !Checks));
        if (IsGone)
        {
            HOST_CHECK(Control(TO_HOST | OUT_CLASS_PORT, USB_REQUEST_GET_STATUS, 0, 1, 4, 4) == USBD_STATUS_DEVICE_GONE && Got("", 0));
            HOST_CHECK(Control(OUT_CLASS_PORT, USB_REQUEST_SET_FEATURE, FEATURE_PORT_RESET, 1, 0, 0) == USBD_STATUS_DEVICE_GONE);
        }
        Extension->Flags = (Extension->Flags & ~USBPORT_FLAG_HC_SUSPEND) | USBPORT_FLAG_HC_STARTED;
        Extension->MiniPortFlags = 0;
        PortStatus[4] = 0x10000;
        USBPORT_InvalidateRootHub(Controller.Miniport);
        Visit();
        HOST_CHECK(Request.Event.Header.SignalState && Request.Buffer[0] == 0x10 && Checks);
        CloseHub("unreachable");
    }
}

/* The worker comes back before the DPC has ended the last request: it goes on with the next one */
static VOID TestVisitBeforeEnd(VOID)
{
    static HUB_REQUEST Requests[2];
    PUSB_DEFAULT_PIPE_SETUP_PACKET Setup;
    ULONG i;

    StartHost(0, USB_MINIPORT_VERSION_OHCI, 4);
    OpenHub();
    for (i = 0; i < 2; i++)
    {
        InitRequest(&Requests[i], &Root->PipeHandle, 0, FALSE);
        Setup = (PUSB_DEFAULT_PIPE_SETUP_PACKET)Requests[i].Urb.UrbControlTransfer.SetupPacket;
        Setup->bmRequestType.B = OUT_CLASS_PORT;
        Setup->bRequest = USB_REQUEST_SET_FEATURE;
        Setup->wValue.W = FEATURE_PORT_RESET;
        Setup->wIndex.W = (USHORT)(i + 1);
        SendRequest(&Requests[i]);
    }
    for (i = 0; i < 4; i++)
    {
        USBPORT_InvalidateEndpointHandler(&Fdo, Root->PipeHandle.Endpoint, INVALIDATE_ENDPOINT_WORKER_THREAD);
        USBPORT_WorkerThreadHandler(&Fdo);
    }
    CHECK_CALLS("SetReset1 SetReset2 ", "visits before the end");
    Visit();
    HOST_CHECK(Requests[0].Event.Header.SignalState && Requests[0].Urb.UrbHeader.Status == USBD_STATUS_SUCCESS &&
               Requests[1].Event.Header.SignalState && Requests[1].Urb.UrbHeader.Status == USBD_STATUS_SUCCESS);
    CHECK_CALLS("", "after the end");
    CloseHub("visits before the end");
}

/* The endpoint goes away on another processor just before its lock is taken */
static VOID TakeEndpointAway(PKSPIN_LOCK Lock)
{
    if (Lock != &Extension->EndpointListSpinLock)
        return;
    AcquireHook = NULL;
    RootHub.Endpoint = NULL;
}

static VOID TestInvalidate(VOID)
{
    ULONG Flags, Mode;

    /* The wake-up of a suspended controller */
    for (Flags = 0; Flags < 16; Flags++)
    {
        StartHost(0, USB_MINIPORT_VERSION_OHCI, 4);
        OpenHub();
        Extension->Flags |= (Flags & 1 ? USBPORT_FLAG_HC_SUSPEND : 0) | (Flags & 2 ? USBPORT_FLAG_HC_WAKE_SUPPORT : 0);
        Extension->MiniPortFlags = Flags & 4 ? USBPORT_MPFLAG_SUSPENDED : 0;
        Extension->TimerFlags = Flags & 8 ? USBPORT_TMFLAG_WAKE : 0;
        HOST_CHECK(USBPORT_InvalidateRootHub(Controller.Miniport) == 0);
        HOST_CHECK(WakeDpcs == (Flags == 15) && Disables == (Flags != 15));
        HOST_CHECK(Signals == (Flags != 15) && CountList(&Extension->WorkerList) == (Flags != 15));
        Extension->Flags &= ~(USBPORT_FLAG_HC_SUSPEND | USBPORT_FLAG_HC_WAKE_SUPPORT);
        Extension->MiniPortFlags = 0;
        Extension->TimerFlags = 0;
        CloseHub("wake-up");
    }

    /* No root hub, one without the endpoint, and one whose endpoint is being closed */
    for (Mode = 0; Mode < 3; Mode++)
    {
        StartHost(0, USB_MINIPORT_VERSION_OHCI, 4);
        OpenHub();
        if (Mode == 0)
        {
            Extension->RootHubPdo = NULL;
            Extension->RootHubPdoExtension = NULL;
        }
        if (Mode == 1)
            RootHub.Endpoint = NULL;
        if (Mode == 2)
            AcquireHook = TakeEndpointAway;
        USBPORT_InvalidateRootHub(Controller.Miniport);
        HOST_CHECK_MSG(Disables == 1 && IsListEmpty(&Extension->WorkerList), "mode %u: %u endpoints are listed", (unsigned)Mode,
                       (unsigned)CountList(&Extension->WorkerList));
        AcquireHook = NULL;
        Extension->RootHubPdo = &RootHubPdo;
        Extension->RootHubPdoExtension = &RootHub;
        CloseHub("invalidate");
    }
}

/* A request with an IRP, as the hub driver sends it */
static struct
{
    IRP Irp;
    IO_STACK_LOCATION Stack[2];
    HUB_REQUEST Request;
    UCHAR BufferAtEnd[sizeof(((HUB_REQUEST *)0)->Buffer)];
    ULONG Ended;
} Client;

VOID NTAPI IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    HOST_CHECK(Irp == &Client.Irp && !HeldCount);
    Client.Ended++;
    memcpy(Client.BufferAtEnd, Client.Request.Buffer, sizeof(Client.BufferAtEnd));
}

typedef enum { ByCancel, ByTimeOut, ByAbort, WAYS } WAY;
static WAY Way;
static ULONG Place, PlaceToStop;

static void *EndRequest(void *Argument)
{
    KIRQL OldIrql;

    if (Way == ByCancel)
        HOST_CHECK(IoCancelIrp(&Client.Irp));
    if (Way == ByAbort)
        USBPORT_AbortEndpoint(&Fdo, Argument, NULL);
    if (Way == ByTimeOut)
    {
        KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
        USBPORT_TimeoutEndpoint(Extension, Argument, MAXLONGLONG);
        KeLowerIrql(OldIrql);
    }
    return NULL;
}

static VOID EndAtPlace(VOID)
{
    PUSBPORT_TRANSFER Transfer = Client.Request.Urb.UrbControlTransfer.hca.Reserved8[0];
    pthread_t Thread;

    if (++Place != PlaceToStop)
        return;
    if (pthread_create(&Thread, NULL, EndRequest, Transfer->Endpoint) || pthread_join(Thread, NULL))
        HostFail("no thread");
}

static VOID SendClient(BOOLEAN HasIrp)
{
    static USBPORT_IRP_TABLE ActiveTable, PendingTable;
    PUSBPORT_TRANSFER Transfer;

    Extension->ActiveIrpTable = &ActiveTable;
    Extension->PendingIrpTable = &PendingTable;
    RootHub.CommonExtension.IsPDO = TRUE;
    RootHub.FdoDevice = &Fdo;
    memset(&Client.Irp, 0, sizeof(Client.Irp));
    Client.Ended = 0;
    Client.Irp.StackCount = Client.Irp.CurrentLocation = 1;
    Client.Irp.Tail.Overlay.CurrentStackLocation = Client.Stack;
    Client.Stack[0].DeviceObject = &RootHubPdo;
    Client.Stack[0].Parameters.Others.Argument1 = &Client.Request.Urb;
    if (USBPORT_AllocateTransfer(&Fdo, &Client.Request.Urb, Root, HasIrp ? &Client.Irp : NULL, HasIrp ? NULL : &Client.Request.Event) !=
        USBD_STATUS_SUCCESS)
        HostFail("no transfer");
    Transfer = Client.Request.Urb.UrbControlTransfer.hca.Reserved8[0];
    Transfer->TimeOut = 5000;
    InterlockedIncrement(&Root->DeviceHandleLock);
    USBPORT_QueueTransferUrb(&Client.Request.Urb);
}

/* The worker has looked at the request, so it ends it, or lets it go when nothing has changed. Nobody else may end it meanwhile */
static VOID TestEndWhileRead(VOID)
{
    static const USBD_STATUS GivenUp[WAYS] = {USBD_STATUS_CANCELED, USBD_STATUS_TIMEOUT, USBD_STATUS_CANCELED};
    ULONG HasChange, Last;
    USBD_STATUS Expected;

    for (Way = 0; Way < WAYS; Way++)
    for (HasChange = 0; HasChange < 2; HasChange++)
    for (PlaceToStop = 1, Last = 5; PlaceToStop <= Last; PlaceToStop++)
    {
        StartHost(0, USB_MINIPORT_VERSION_OHCI, 4);
        OpenHub();
        PortStatus[3] = HasChange ? 0x10000 : 0;
        InitRequest(&Client.Request, &StatusPipe, 1, TRUE);
        Place = 0;
        MiniportHook = EndAtPlace;
        SendClient(TRUE);
        USBPORT_WorkerThreadHandler(&Fdo);
        MiniportHook = NULL;
        Last = HasChange ? 5 : 6;
        HOST_CHECK_MSG(Place >= PlaceToStop, "only %u calls of the miniport", (unsigned)Place);
        Visit();
        Expected = HasChange ? USBD_STATUS_SUCCESS : GivenUp[Way];
        HOST_CHECK_MSG(Client.Ended == 1 && Client.Request.Urb.UrbHeader.Status == Expected,
                       "given up (%u) at call %u of the worker: ended %u times, status 0x%x", Way, (unsigned)PlaceToStop, (unsigned)Client.Ended,
                       (unsigned)Client.Request.Urb.UrbHeader.Status);
        HOST_CHECK(!memcmp(Client.BufferAtEnd, Client.Request.Buffer, sizeof(Client.BufferAtEnd)) && !Client.Irp.CancelRoutine);
        HOST_CHECK(Client.Request.Buffer[0] == (HasChange ? 8 : 0) && Client.Request.Buffer[1] == GUARD);

        /* The next request is not held up */
        PortStatus[3] = 0;
        PortStatus[2] = 0x20000;
        InitRequest(&Client.Request, &StatusPipe, 1, TRUE);
        SendClient(TRUE);
        Visit();
        HOST_CHECK(Client.Ended == 1 && Client.Request.Urb.UrbHeader.Status == USBD_STATUS_SUCCESS && Client.Request.Buffer[0] == 4);
        CloseHub("end while the ports are read");
    }

    /* A request that the driver sends itself has no IRP */
    Way = ByTimeOut;
    PlaceToStop = 1;
    StartHost(0, USB_MINIPORT_VERSION_OHCI, 4);
    OpenHub();
    InitRequest(&Client.Request, &Root->PipeHandle, 0, FALSE);
    Client.Request.Urb.UrbControlTransfer.SetupPacket[0] = OUT_CLASS_PORT;
    Client.Request.Urb.UrbControlTransfer.SetupPacket[1] = USB_REQUEST_SET_FEATURE;
    Client.Request.Urb.UrbControlTransfer.SetupPacket[2] = FEATURE_PORT_RESET;
    Client.Request.Urb.UrbControlTransfer.SetupPacket[4] = 1;
    Place = 0;
    MiniportHook = EndAtPlace;
    SendClient(FALSE);
    USBPORT_WorkerThreadHandler(&Fdo);
    HOST_CHECK(Place == 1);
    MiniportHook = NULL;
    Visit();
    HOST_CHECK_MSG(Client.Request.Event.Header.SignalState && Client.Request.Urb.UrbHeader.Status == USBD_STATUS_SUCCESS,
                   "a port reset that times out while it runs: 0x%x", (unsigned)Client.Request.Urb.UrbHeader.Status);
    CloseHub("time-out during a reset");
}

int main(int argc, char **argv)
{
    static VOID (*const Tests[])(VOID) =
    {
        TestDescriptors, TestFailedStart, TestStandard, TestStatus, TestFeatures, TestCompanionPower, TestChirp, TestChanges, TestWaiting,
        TestChangeFromInside, TestMapping, TestUnreachable, TestInvalidate, TestVisitBeforeEnd,
        TestEndWhileRead
    };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        if (argc < 2 || (ULONG)atoi(argv[1]) == i)
            Tests[i]();
    }
    CheckLockOrder();
    return HOST_CHECK_DONE();
}
