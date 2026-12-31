/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drivers of USB devices: they send requests to the bus of usbport_devices.h and see how each one ends
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "usbport_devices.h"
#include <pseh/pseh2.h>
#define ExAllocatePoolWithTag(Type, Size, Tag) USBPORT_AllocPoolWithTagDbg(Type, Size, Tag, __FILE__, __LINE__)
#define ExFreePoolWithTag(P, Tag) USBPORT_FreePoolWithTagDbg(P, Tag, __FILE__, __LINE__)
#include "drivers/usb/usbport/piperequest.c"
#include "drivers/usb/usbport/urb.c"
#undef ExAllocatePoolWithTag
#undef ExFreePoolWithTag

#define URB_ROOM   0x100
#define FILL       0x5A
#define ANSWER     0xC3
#define DRIVER_MDL 0x82 /* bits of UsbdFlags that tell what the driver has made */

typedef struct _CLIENT
{
    IRP Irp;
    IO_STACK_LOCATION Stack[2];
    PURB Urb;
    ULONG Ended;
    USBD_STATUS UrbStatus;
} CLIENT;

static USBPORT_IRP_TABLE ActiveTable, PendingTable;
static CLIENT Clients[6];
static PUSBPORT_DEVICE_HANDLE Device;
static UCHAR Memory[16 * PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));
static struct
{
    MDL Mdl;
    PFN_NUMBER Pages[RTL_NUMBER_OF(Memory) / PAGE_SIZE + 1];
} ClientMdl;

/* What the device got */
static UCHAR Setup[8];
static ULONG SetupCount, MiniportFlagsSeen, MiniportLength, MiniportTimeout;
static PUSBPORT_ENDPOINT SetupEndpoint;
static USBD_STATUS DeviceStatus;

/* Pages of the client that are locked */
static LONG Locked;
static ULONG Locks, Descriptions;
static LOCK_OPERATION LastLock;
static BOOLEAN IsLockFailing;
static LONG FailMdl;

VOID NTAPI IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    CLIENT *Client = CONTAINING_RECORD(Irp, CLIENT, Irp);

    if (Client < Clients || Client >= Clients + RTL_NUMBER_OF(Clients))
        HostFail("unknown request %p has ended", (void *)Irp);
    HOST_CHECK_MSG(!HeldCount, "a request ends with %u spin locks held", (unsigned)HeldCount);
    HOST_CHECK(!Irp->CancelRoutine);
    Client->Ended++;
    Client->UrbStatus = Client->Urb->UrbHeader.Status;
}

VOID NTAPI MmProbeAndLockPages(PMDL Mdl, KPROCESSOR_MODE AccessMode, LOCK_OPERATION Operation)
{
    HOST_CHECK_MSG(KeGetCurrentIrql() < DISPATCH_LEVEL, "pages are locked at IRQL %u", KeGetCurrentIrql());
    HOST_CHECK(AccessMode == KernelMode && !(Mdl->MdlFlags & (MDL_PAGES_LOCKED | MDL_SOURCE_IS_NONPAGED_POOL)));
    LastLock = Operation;
    Locks++;
    if (IsLockFailing)
        ExRaiseStatus(STATUS_ACCESS_VIOLATION);
    Mdl->MdlFlags |= MDL_PAGES_LOCKED;
    Locked++;
}

VOID NTAPI MmUnlockPages(PMDL Mdl)
{
    HOST_CHECK_MSG(Mdl->MdlFlags & MDL_PAGES_LOCKED, "pages are unlocked that are not locked");
    Mdl->MdlFlags &= ~MDL_PAGES_LOCKED;
    Locked--;
}

VOID NTAPI MmBuildMdlForNonPagedPool(PMDL Mdl)
{
    Mdl->MappedSystemVa = MmGetMdlVirtualAddress(Mdl);
    Mdl->MdlFlags |= MDL_SOURCE_IS_NONPAGED_POOL;
    if ((PUCHAR)MmGetMdlVirtualAddress(Mdl) >= Memory && (PUCHAR)MmGetMdlVirtualAddress(Mdl) < Memory + sizeof(Memory))
        Descriptions++;
}

PVOID NTAPI MmMapLockedPagesSpecifyCache(PMDL Mdl, KPROCESSOR_MODE AccessMode, MEMORY_CACHING_TYPE CacheType, PVOID RequestedAddress,
                                         ULONG BugCheckOnFailure, ULONG Priority)
{
    HOST_CHECK(Mdl->MdlFlags & MDL_PAGES_LOCKED);
    Mdl->MappedSystemVa = MmGetMdlVirtualAddress(Mdl);
    Mdl->MdlFlags |= MDL_MAPPED_TO_SYSTEM_VA;
    return Mdl->MappedSystemVa;
}

VOID NTAPI USBPORT_DumpingSetupPacket(PUSB_DEFAULT_PIPE_SETUP_PACKET SetupPacket) {}

/* A root hub pipe that is aborted has nothing under way here */
VOID NTAPI USBPORT_RootHubEndpointWorker(PUSBPORT_ENDPOINT Endpoint)
{
    Record("rhworker ");
}

static MPSTATUS NTAPI SubmitSeen(PVOID MiniPortExtension, PVOID MiniPortEndpoint, PUSBPORT_TRANSFER_PARAMETERS Parameters,
                                 PVOID MiniPortTransfer, PUSBPORT_SCATTER_GATHER_LIST SgList)
{
    PUSBPORT_TRANSFER Transfer = CONTAINING_RECORD(Parameters, USBPORT_TRANSFER, TransferParameters);

    MiniportFlagsSeen = Parameters->TransferFlags;
    MiniportLength = Parameters->TransferBufferLength;
    MiniportTimeout = Transfer->TimeOut;
    HOST_CHECK_MSG(Transfer->Direction == (Parameters->TransferFlags & 1 ? USBPORT_DMA_DIRECTION_FROM_DEVICE : USBPORT_DMA_DIRECTION_TO_DEVICE),
                   "the buffer is mapped for the other direction");
    return SubmitToDevice(MiniPortExtension, MiniPortEndpoint, Parameters, MiniPortTransfer, SgList);
}

static USBD_STATUS AnswerRequest(PUSBPORT_ENDPOINT Endpoint, PUSB_DEFAULT_PIPE_SETUP_PACKET Packet, PULONG Length)
{
    memcpy(Setup, Packet, sizeof(Setup));
    SetupEndpoint = Endpoint;
    SetupCount++;
    if ((Packet->bmRequestType.B & 0x80) && *Length)
        memset(Memory, ANSWER, *Length);
    return DeviceStatus;
}

/* Everything goes, and nothing may be left of the requests */
static VOID End(VOID)
{
    PUSBPORT_PIPE_HANDLE Pipe;
    PLIST_ENTRY Entry;
    ULONG i;

    if (!Device)
        return;
    for (i = 0; i < RTL_NUMBER_OF(Clients); i++)
    {
        if (Clients[i].Urb)
            USBPORT_FreePoolWithTagDbg(Clients[i].Urb, USB_PORT_TAG, __FILE__, __LINE__);
        Clients[i].Urb = NULL;
    }
    Extension->TimerFlags &= ~USBPORT_TMFLAG_RH_SUSPENDED;
    while (!IsListEmpty(&Root->PipeHandleList))
    {
        Pipe = CONTAINING_RECORD(Root->PipeHandleList.Flink, USBPORT_PIPE_HANDLE, PipeLink);
        USBPORT_ClosePipe(Root, &Fdo, Pipe);
    }
    for (Entry = Extension->DeviceHandleList.Flink; Entry != &Extension->DeviceHandleList; Entry = Extension->DeviceHandleList.Flink)
    {
        Device = CONTAINING_RECORD(Entry, USBPORT_DEVICE_HANDLE, DeviceHandleLink);
        if (Device == Root)
            RemoveEntryList(Entry);
        else
            USBPORT_RemoveDevice(&Fdo, Device, 0);
    }
    Settle();
    HOST_CHECK_MSG(!PoolBlocks && !Buffers && IsListEmpty(&Extension->EndpointList), "%d blocks and %u common buffers are left", (int)PoolBlocks,
                   (unsigned)Buffers);
    Device = NULL;
}

static VOID StartWith(ULONG MiniportFlags, ULONG Speed)
{
    End();
    StartBus(MiniportFlags, TOTAL_USB11_BUS_BANDWIDTH);
    memset(&ActiveTable, 0, sizeof(ActiveTable));
    memset(&PendingTable, 0, sizeof(PendingTable));
    memset(Memory, FILL, sizeof(Memory));
    Extension->ActiveIrpTable = &ActiveTable;
    Extension->PendingIrpTable = &PendingTable;
    Extension->RootHubPdo = &RootHubPdo;
    RootHub.CommonExtension.IsPDO = TRUE;
    RootHub.FdoDevice = &Fdo;
    Interface.Packet.SubmitTransfer = SubmitSeen;
    Requirements.MaxTransferSize = 0x10000;
    Device = Attach(Root, 1, Speed);
    ControlHook = AnswerRequest;
    DeviceStatus = USBD_STATUS_SUCCESS;
    SetupCount = Locks = Descriptions = 0;
    Locked = 0;
    IsLockFailing = FALSE;
    FailMdl = -1;
    Calls[0] = 0;
}

static VOID Start(VOID)
{
    StartWith(0, UsbFullSpeed);
}

/* The request lies at the end of its page. Nothing that the client leaves in the header matters */
static PURB Make(CLIENT *Client, USHORT Function, USHORT Length, SIZE_T Room)
{
    PURB Urb;

    if (Client->Urb)
        USBPORT_FreePoolWithTagDbg(Client->Urb, USB_PORT_TAG, __FILE__, __LINE__);
    Urb = USBPORT_AllocPoolWithTagDbg(NonPagedPool, Room ? Room : Length, USB_PORT_TAG, __FILE__, __LINE__);
    memset(Urb, 0, Room ? Room : Length);
    Urb->UrbHeader.Function = Function;
    Urb->UrbHeader.Length = Length;
    Urb->UrbHeader.Status = 0x12345678;
    Urb->UrbHeader.UsbdDeviceHandle = Device;
    Urb->UrbHeader.UsbdFlags = MAXULONG;

    memset(Client, 0, sizeof(*Client));
    Client->Urb = Urb;
    Client->Irp.StackCount = 1;
    Client->Irp.CurrentLocation = 1;
    Client->Irp.Tail.Overlay.CurrentStackLocation = Client->Stack;
    Client->Stack[0].DeviceObject = &RootHubPdo;
    Client->Stack[0].Parameters.Others.Argument1 = Urb;
    return Urb;
}

static NTSTATUS Submit(CLIENT *Client)
{
    return USBPORT_HandleSubmitURB(&RootHubPdo, &Client->Irp, Client->Urb);
}

static BOOLEAN WaitFor(CLIENT *Client)
{
    ULONG i;

    for (i = 0; i < 10 && !Client->Ended; i++)
        Serve();
    return Client->Ended == 1;
}

static NTSTATUS NtStatusOf(USBD_STATUS Status)
{
    switch ((ULONG)Status)
    {
        case 0x00000000: return STATUS_SUCCESS;
        case 0x80000200:
        case 0x80000300:
        case 0x80000600:
        case 0xC0000A00: return STATUS_INVALID_PARAMETER;
        case 0xC0010000: return STATUS_CANCELLED;
        case 0xC0000E00: return STATUS_NOT_SUPPORTED;
        case 0xC0001000: return STATUS_INSUFFICIENT_RESOURCES;
        case 0xC0007000: return STATUS_NO_SUCH_DEVICE;
        default: return STATUS_UNSUCCESSFUL;
    }
}

/* The request ends at once with Status, no pipe has seen it and nothing is left of it */
static VOID CheckEnds(CLIENT *Client, USBD_STATUS Status, const char *Name)
{
    ULONG Blocks = PoolBlocks, Count = SubmittedCount, Setups = SetupCount;
    LONG Holds = Device->DeviceHandleLock, WasLocked = Locked;
    NTSTATUS NtStatus = Submit(Client);

    HOST_CHECK_MSG(Client->Ended == 1, "%s: the request has %s", Name, Client->Ended ? "ended twice" : "not ended");
    HOST_CHECK_MSG(NtStatus == NtStatusOf(Status) && Client->Irp.IoStatus.Status == NtStatus, "%s: 0x%x and 0x%x in the request, not 0x%x", Name,
                   (unsigned)NtStatus, (unsigned)Client->Irp.IoStatus.Status, (unsigned)NtStatusOf(Status));
    HOST_CHECK_MSG(Client->UrbStatus == Status, "%s: USBD status 0x%x, not 0x%x", Name, (unsigned)Client->UrbStatus, (unsigned)Status);
    if (!Client->Ended)
        WaitFor(Client);
    HOST_CHECK_MSG(SubmittedCount == Count && SetupCount == Setups, "%s: the controller got it", Name);
    HOST_CHECK_MSG(PoolBlocks == Blocks && Locked == WasLocked, "%s: %d blocks and %d locked buffers are left", Name, (int)(PoolBlocks - Blocks), (int)(Locked - WasLocked));
    HOST_CHECK_MSG(Device->DeviceHandleLock == Holds, "%s: the device is held %d times more", Name, (int)(Device->DeviceHandleLock - Holds));
    HOST_CHECK_MSG(!(Client->Urb->UrbHeader.UsbdFlags & DRIVER_MDL), "%s: flags 0x%x", Name, (unsigned)Client->Urb->UrbHeader.UsbdFlags);
}

/* The request goes to the device and ends with Status */
static VOID CheckRuns(CLIENT *Client, USBD_STATUS Status, const char *Name)
{
    ULONG Blocks = PoolBlocks;
    LONG Holds = Device->DeviceHandleLock;
    NTSTATUS NtStatus = Submit(Client);

    HOST_CHECK_MSG(NtStatus == STATUS_PENDING, "%s: 0x%x", Name, (unsigned)NtStatus);
    HOST_CHECK_MSG(WaitFor(Client), "%s: the request has not ended", Name);
    HOST_CHECK_MSG(Client->UrbStatus == Status && Client->Irp.IoStatus.Status == NtStatusOf(Status), "%s: USBD status 0x%x, status 0x%x", Name,
                   (unsigned)Client->UrbStatus, (unsigned)Client->Irp.IoStatus.Status);
    HOST_CHECK_MSG(PoolBlocks == Blocks && !Locked, "%s: %d blocks and %d locked buffers are left", Name, (int)(PoolBlocks - Blocks), (int)Locked);
    HOST_CHECK_MSG(Device->DeviceHandleLock == Holds, "%s: the device is held %d times more", Name, (int)(Device->DeviceHandleLock - Holds));
}

static PMDL DescribeMemory(ULONG Offset, ULONG Length)
{
    memset(&ClientMdl, 0, sizeof(ClientMdl));
    ClientMdl.Mdl.StartVa = PAGE_ALIGN(Memory + Offset);
    ClientMdl.Mdl.ByteOffset = BYTE_OFFSET(Memory + Offset);
    ClientMdl.Mdl.ByteCount = Length;
    ClientMdl.Mdl.MappedSystemVa = Memory + Offset;
    ClientMdl.Mdl.MdlFlags = MDL_SOURCE_IS_NONPAGED_POOL;
    return &ClientMdl.Mdl;
}
