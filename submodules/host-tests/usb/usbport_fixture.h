/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A USB host controller with a recording miniport, real spin locks and guarded memory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "drivers/usb/usbport/usbport.h"
#include "usbport_endpoint.h"
#include "drivers/usb/usbport/abort.c"
#include "drivers/usb/usbport/complete.c"
#include "drivers/usb/usbport/done.c"
#include "drivers/usb/usbport/irpqueue.c"
#include "drivers/usb/usbport/queue.c"
#include "drivers/usb/usbport/interrupt.c"
#include "drivers/usb/usbport/worker.c"
#include "drivers/usb/usbport/companion.c"
#include "drivers/usb/usbport/async.c"
#include "drivers/usb/usbport/miniport.c"
#include "drivers/usb/usbport/services.c"
#include "drivers/usb/usbport/timer.c"
#include "drivers/usb/usbport/ttclear.c"
#include "drivers/usb/usbport/idle.c"
#include "drivers/usb/usbport/iso.c"
#include "drivers/usb/usbport/split.c"
#include "drivers/usb/usbport/buffer.c"
#include "drivers/usb/usbport/bounce.c"
#include "drivers/usb/usbport/transfer.c"
#include "drivers/usb/usbport/map.c"
#include <hostrt.h>
#include <pthread.h>
#include <sched.h>
#include <stdarg.h>
#include <string.h>
#include <sys/mman.h>
#undef ExAllocatePoolWithTag
#undef ExFreePoolWithTag

#define MINIPORT_ENDPOINT_SIZE 64
#define MINIPORT_TRANSFER_SIZE 32

static struct
{
    USBPORT_DEVICE_EXTENSION Extension;
    UCHAR Miniport[256];
} Controller;
static USBPORT_RHDEVICE_EXTENSION RootHub;
static USBPORT_MINIPORT_INTERFACE Interface;
static DEVICE_OBJECT Fdo, RootHubPdo;
static DMA_ADAPTER Adapter;
static DMA_OPERATIONS AdapterOperations;

/* What the miniport answers */
static MPSTATUS OpenStatus, SubmitStatus;
static USBPORT_ENDPOINT_REQUIREMENTS Requirements;
static ULONG Frame, MiniportState, MiniportStatus, AbortedLength;
static BOOLEAN StateNeverChanges;

/* What happened */
static char Calls[4096];
static ULONG Signals, Waits, Buffers, PoolBlocks;
static LONGLONG WaitedTime, LastWait;
static LONG FailBuffers;
static VOID (*WaitHook)(VOID);
static VOID (*EventHook)(PRKEVENT Event);
static VOID (*SignalHook)(VOID);
static PIRP (*CsqHook)(PIO_CSQ Csq);
static VOID (*AcquireHook)(PKSPIN_LOCK Lock);
static VOID (*ReleaseHook)(PKSPIN_LOCK Lock);

static VOID Record(PCSTR Format, ...)
{
    size_t Length = strlen(Calls);
    va_list Arguments;

    va_start(Arguments, Format);
    vsnprintf(Calls + Length, sizeof(Calls) - Length, Format, Arguments);
    va_end(Arguments);
}

#define CHECK_CALLS(Expected, Name) \
    do \
    { \
        HOST_CHECK_MSG(!strcmp(Calls, Expected), "%s: the miniport saw \"%s\", not \"%s\"", Name, Calls, Expected); \
        Calls[0] = 0; \
    } while (0)

/*
 * Spin locks for more than one host thread. Every nesting is remembered by the place of the lock in its structure; two
 * locks that are taken in both orders can deadlock.
 */
typedef struct _GUARDED_BLOCK
{
    PUCHAR Base; /* what the driver gets */
    PUCHAR Pages;
    SIZE_T Length;
} GUARDED_BLOCK;

#define MAX_BLOCKS 16384
#define MAX_CLASSES 48
static GUARDED_BLOCK Blocks[MAX_BLOCKS];
static ULONG BlockCount;
static struct
{
    ULONG Place;
    const char *Name;
} Classes[MAX_CLASSES];
static ULONG ClassCount;
static UCHAR Nested[MAX_CLASSES][MAX_CLASSES];
static pthread_mutex_t Bookkeeping = PTHREAD_MUTEX_INITIALIZER;
static _Thread_local PKSPIN_LOCK Held[16];
static _Thread_local ULONG HeldCount;

static const char *LockName(ULONG Place)
{
#define NAME(Type, Bit, Field) if (Place == (Bit | FIELD_OFFSET(Type, Field))) return #Field
    NAME(USBPORT_DEVICE_EXTENSION, 0, MiniportSpinLock);
    NAME(USBPORT_DEVICE_EXTENSION, 0, EndpointListSpinLock);
    NAME(USBPORT_DEVICE_EXTENSION, 0, EpStateChangeSpinLock);
    NAME(USBPORT_DEVICE_EXTENSION, 0, EndpointClosedSpinLock);
    NAME(USBPORT_DEVICE_EXTENSION, 0, DoneTransferSpinLock);
    NAME(USBPORT_DEVICE_EXTENSION, 0, FlushTransferSpinLock);
    NAME(USBPORT_DEVICE_EXTENSION, 0, FlushPendingTransferSpinLock);
    NAME(USBPORT_DEVICE_EXTENSION, 0, MapTransferSpinLock);
    NAME(USBPORT_DEVICE_EXTENSION, 0, WorkerThreadEventSpinLock);
    NAME(USBPORT_DEVICE_EXTENSION, 0, TtSpinLock);
    NAME(USBPORT_ENDPOINT, 0x10000, EndpointSpinLock);
    NAME(USBPORT_ENDPOINT, 0x10000, StateChangeSpinLock);
#undef NAME
    return "another lock";
}

static ULONG LockClass(PKSPIN_LOCK Lock)
{
    ULONG_PTR Address = (ULONG_PTR)Lock, Base = (ULONG_PTR)&Controller.Extension;
    ULONG Place = 0x20000, i;

    if (Address >= Base && Address < Base + sizeof(Controller.Extension))
        Place = (ULONG)(Address - Base);
    for (i = 0; i < BlockCount; i++)
    {
        if (Address >= (ULONG_PTR)Blocks[i].Base && Address < (ULONG_PTR)Blocks[i].Base + Blocks[i].Length)
            Place = 0x10000 | (ULONG)(Address - (ULONG_PTR)Blocks[i].Base);
    }
    for (i = 0; i < ClassCount; i++)
    {
        if (Classes[i].Place == Place)
            return i;
    }
    if (ClassCount == MAX_CLASSES)
        HostFail("too many kinds of locks");
    Classes[ClassCount].Place = Place;
    Classes[ClassCount].Name = LockName(Place);
    return ClassCount++;
}

VOID KefAcquireSpinLockAtDpcLevel(PKSPIN_LOCK Lock)
{
    ULONG i, Class, Spins = 0;

    if (AcquireHook)
        AcquireHook(Lock);
    if (KeGetCurrentIrql() < DISPATCH_LEVEL)
        HostFail("spin lock acquired below DISPATCH_LEVEL");
    for (i = 0; i < HeldCount; i++)
    {
        if (Held[i] == Lock)
            HostFail("%s acquired twice", LockName(Classes[LockClass(Lock)].Place));
    }

    pthread_mutex_lock(&Bookkeeping);
    Class = LockClass(Lock);
    for (i = 0; i < HeldCount; i++)
        Nested[LockClass(Held[i])][Class] = 1;
    pthread_mutex_unlock(&Bookkeeping);

    while (__atomic_exchange_n(Lock, 1, __ATOMIC_ACQUIRE))
    {
        sched_yield();
        if (++Spins == 20000000)
            HostFail("%s never becomes free", Classes[Class].Name);
    }
    Held[HeldCount++] = Lock;
}

VOID KefReleaseSpinLockFromDpcLevel(PKSPIN_LOCK Lock)
{
    ULONG i;

    for (i = 0; i < HeldCount && Held[i] != Lock; i++)
        ;
    if (i == HeldCount)
        HostFail("spin lock %p released while free", (void *)Lock);
    Held[i] = Held[--HeldCount];
    __atomic_store_n(Lock, 0, __ATOMIC_RELEASE);
    if (ReleaseHook)
        ReleaseHook(Lock);
}

static BOOLEAN IsHeld(PKSPIN_LOCK Lock)
{
    ULONG i;

    for (i = 0; i < HeldCount; i++)
    {
        if (Held[i] == Lock)
            return TRUE;
    }
    return FALSE;
}

static VOID CheckLockOrder(VOID)
{
    ULONG i, j, k;

    for (k = 0; k < ClassCount; k++)
    {
        for (i = 0; i < ClassCount; i++)
        {
            for (j = 0; j < ClassCount; j++)
                Nested[i][j] |= Nested[i][k] && Nested[k][j];
        }
    }
    for (i = 0; i < ClassCount; i++)
    {
        for (j = 0; j < i; j++)
            HOST_CHECK_MSG(!Nested[i][j] || !Nested[j][i], "%s and %s are taken in both orders", Classes[i].Name, Classes[j].Name);
        if (Classes[i].Place != 0x20000)
            HOST_CHECK_MSG(!Nested[i][i], "two locks of the kind %s are held at once", Classes[i].Name);
    }
}

/* A freed block stays unreadable, so that a late access faults. One behind the end of a small block does as well. */
PVOID NTAPI USBPORT_AllocPoolWithTagDbg(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag, PCSTR File, ULONG Line)
{
    GUARDED_BLOCK *Block;

    HOST_CHECK(Tag == USB_PORT_TAG);
    if (HostPoolFailAfter >= 0 && HostPoolFailAfter-- == 0)
        return NULL;
    pthread_mutex_lock(&Bookkeeping);
    if (BlockCount == MAX_BLOCKS)
        HostFail("too many blocks");
    Block = &Blocks[BlockCount];
    Block->Length = (NumberOfBytes + 0xFFF) & ~(SIZE_T)0xFFF;
    Block->Pages = mmap(NULL, Block->Length + PAGE_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    memset(Block->Pages, 0xA5, Block->Length);
    mprotect(Block->Pages + Block->Length, PAGE_SIZE, PROT_NONE);
    Block->Base = Block->Pages;
    if (NumberOfBytes < PAGE_SIZE)
        Block->Base += PAGE_SIZE - ((NumberOfBytes + 15) & ~(SIZE_T)15);
    BlockCount++;
    PoolBlocks++;
    pthread_mutex_unlock(&Bookkeeping);
    return Block->Base;
}

VOID NTAPI USBPORT_FreePoolWithTagDbg(PVOID P, ULONG Tag, PCSTR File, ULONG Line)
{
    ULONG i;

    for (i = 0; i < BlockCount && Blocks[i].Base != P; i++)
        ;
    if (i == BlockCount)
        HostFail("%p was never allocated", P);
    if (*(volatile UCHAR *)P, mprotect(Blocks[i].Pages, Blocks[i].Length, PROT_NONE))
        HostFail("cannot guard a freed block");
    PoolBlocks--;
}

VOID NTAPI ExFreePool(PVOID P)
{
    USBPORT_FreePoolWithTagDbg(P, USB_PORT_TAG, __FILE__, __LINE__);
}

static PVOID NTAPI AllocateBuffer(PDMA_ADAPTER DmaAdapter, ULONG Length, PPHYSICAL_ADDRESS LogicalAddress, BOOLEAN Cached)
{
    PVOID Buffer;

    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (FailBuffers >= 0 && FailBuffers-- == 0)
        return NULL;
    if (posix_memalign(&Buffer, PAGE_SIZE, Length))
        HostFail("no memory");
    LogicalAddress->QuadPart = 0x10000000 + Buffers * 0x100000;
    Buffers++;
    return Buffer;
}

static VOID NTAPI FreeBuffer(PDMA_ADAPTER DmaAdapter, ULONG Length, PHYSICAL_ADDRESS LogicalAddress, PVOID VirtualAddress,
                             BOOLEAN Cached)
{
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Buffers--;
    free(VirtualAddress);
}

LONG NTAPI KeSetEvent(PRKEVENT Event, KPRIORITY Increment, BOOLEAN Wait)
{
    if (Event == &Controller.Extension.WorkerThreadEvent)
    {
        Signals++;
        if (SignalHook)
            SignalHook();
    }
    else if (EventHook)
    {
        EventHook(Event);
    }
    return 0;
}

#ifndef USE_REAL_CSQ
PIRP NTAPI IoCsqRemoveNextIrp(PIO_CSQ Csq, PVOID PeekContext)
{
    return CsqHook ? CsqHook(Csq) : NULL;
}
#endif

/* The controller counts one frame and its interrupt reports the state changes that are through */
static VOID NextFrame(VOID)
{
    KIRQL OldIrql;

    Frame++;
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    USBPORT_IsrDpcHandler(&Fdo, FALSE);
    KeLowerIrql(OldIrql);
}

NTSTATUS NTAPI KeDelayExecutionThread(KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Interval)
{
    HOST_CHECK_MSG(KeGetCurrentIrql() == PASSIVE_LEVEL && !HeldCount, "a wait at IRQL %u with %u spin locks held",
                   KeGetCurrentIrql(), (unsigned)HeldCount);
    Waits++;
    LastWait = -Interval->QuadPart;
    WaitedTime += LastWait;
    if (WaitHook)
        WaitHook();
    else
        NextFrame();
    return STATUS_SUCCESS;
}

VOID NTAPI USBPORT_DumpingURB(PURB Urb)
{
}

#define CHECK_LOCKED(Call) \
    HOST_CHECK_MSG(IsHeld(&Controller.Extension.MiniportSpinLock), Call " was called without the miniport lock")
#define CHECK_PASSIVE(Call) \
    HOST_CHECK_MSG(KeGetCurrentIrql() == PASSIVE_LEVEL && !HeldCount, Call " was called at IRQL %u with %u locks held", \
                   KeGetCurrentIrql(), (unsigned)HeldCount)
#define CHECK_EXTENSION() HOST_CHECK(MiniPortExtension == Controller.Miniport)

static MPSTATUS NTAPI OpenEndpoint(PVOID MiniPortExtension, PUSBPORT_ENDPOINT_PROPERTIES Properties, PVOID MiniPortEndpoint)
{
    CHECK_EXTENSION();
    CHECK_PASSIVE("OpenEndpoint");
    HOST_CHECK(Properties == &((PUSBPORT_ENDPOINT)MiniPortEndpoint - 1)->EndpointProperties);
    HOST_CHECK_MSG(*(PULONG)MiniPortEndpoint == 0, "OpenEndpoint got memory of the last endpoint");
    if (OpenStatus == MP_STATUS_SUCCESS)
        *(PULONG)MiniPortEndpoint = 0x4F50454E;
    Record("open ");
    return OpenStatus;
}

static VOID NTAPI CloseEndpoint(PVOID MiniPortExtension, PVOID MiniPortEndpoint, BOOLEAN DisablePeriodic)
{
    CHECK_EXTENSION();
    if (Interface.Packet.MiniPortFlags & USB_MINIPORT_FLAGS_CLOSE_AT_PASSIVE)
        CHECK_PASSIVE("CloseEndpoint");
    else
        CHECK_LOCKED("CloseEndpoint");
    HOST_CHECK_MSG(*(PULONG)MiniPortEndpoint == 0x4F50454E, "CloseEndpoint got an endpoint that is not open");
    Record("close%s ", DisablePeriodic ? "-last" : "");
}

static VOID NTAPI QueryRequirements(PVOID MiniPortExtension, PUSBPORT_ENDPOINT_PROPERTIES Properties,
                                    PUSBPORT_ENDPOINT_REQUIREMENTS EndpointRequirements)
{
    CHECK_EXTENSION();
    CHECK_LOCKED("QueryEndpointRequirements");
    *EndpointRequirements = Requirements;
    Record("query ");
}

static VOID NTAPI SetState(PVOID MiniPortExtension, PVOID MiniPortEndpoint, ULONG State)
{
    static const char *Names[] = { "unknown", "1", "pause", "activate", "remove", "closed" };

    CHECK_EXTENSION();
    CHECK_LOCKED("SetEndpointState");
    HOST_CHECK_MSG(*(PULONG)MiniPortEndpoint == 0x4F50454E, "SetEndpointState(%s) got an endpoint that is not open", Names[State]);
    if (!StateNeverChanges)
        MiniportState = State;
    Record("%s ", Names[State]);
}

static ULONG NTAPI GetState(PVOID MiniPortExtension, PVOID MiniPortEndpoint)
{
    CHECK_EXTENSION();
    CHECK_LOCKED("GetEndpointState");
    return MiniportState;
}

static ULONG NTAPI GetFrame(PVOID MiniPortExtension)
{
    CHECK_EXTENSION();
    CHECK_LOCKED("Get32BitFrameNumber");
    return Frame;
}

static VOID NTAPI InterruptNextFrame(PVOID MiniPortExtension)
{
    CHECK_EXTENSION();
    CHECK_LOCKED("InterruptNextSOF");
    Record("sof ");
}

static MPSTATUS NTAPI SubmitTransfer(PVOID MiniPortExtension, PVOID MiniPortEndpoint, PUSBPORT_TRANSFER_PARAMETERS Parameters,
                                     PVOID MiniPortTransfer, PUSBPORT_SCATTER_GATHER_LIST SgList)
{
    CHECK_EXTENSION();
    CHECK_LOCKED("SubmitTransfer");
    HOST_CHECK(*(PULONG)MiniPortEndpoint == 0x4F50454E);
    HOST_CHECK(SgList == &USBPORT_GetMiniportTransferHeader(MiniPortTransfer)->Transfer->SgList);
    Record("submit%u ", (unsigned)Parameters->TransferCounter);
    return SubmitStatus;
}

static MPSTATUS NTAPI SubmitIsoTransfer(PVOID MiniPortExtension, PVOID MiniPortEndpoint,
                                        PUSBPORT_TRANSFER_PARAMETERS Parameters, PVOID MiniPortTransfer, PUSBPORT_ISO_BLOCK Block)
{
    CHECK_EXTENSION();
    CHECK_LOCKED("SubmitIsoTransfer");
    HOST_CHECK(Block == USBPORT_GetMiniportTransferHeader(MiniPortTransfer)->Transfer->IsoBlockPtr);
    Record("iso%u ", (unsigned)Parameters->TransferCounter);
    return SubmitStatus;
}

static VOID NTAPI AbortTransfer(PVOID MiniPortExtension, PVOID MiniPortEndpoint, PVOID MiniPortTransfer, PULONG CompletedLength)
{
    CHECK_EXTENSION();
    CHECK_LOCKED("AbortTransfer");
    HOST_CHECK(*(PULONG)MiniPortEndpoint == 0x4F50454E);
    if (AbortedLength)
        *CompletedLength = AbortedLength;
    Record("abort%u ", (unsigned)USBPORT_GetMiniportTransferHeader(MiniPortTransfer)->Transfer->TransferParameters.TransferCounter);
}

static VOID NTAPI PollEndpoint(PVOID MiniPortExtension, PVOID MiniPortEndpoint)
{
    CHECK_EXTENSION();
    CHECK_LOCKED("PollEndpoint");
    HOST_CHECK_MSG(*(PULONG)MiniPortEndpoint == 0x4F50454E, "PollEndpoint got an endpoint that is not open");
    Record("poll ");
}

static ULONG NTAPI GetStatus(PVOID MiniPortExtension, PVOID MiniPortEndpoint)
{
    CHECK_EXTENSION();
    CHECK_LOCKED("GetEndpointStatus");
    return MiniportStatus;
}

static VOID NTAPI SetStatus(PVOID MiniPortExtension, PVOID MiniPortEndpoint, ULONG Status)
{
    CHECK_EXTENSION();
    CHECK_LOCKED("SetEndpointStatus");
    MiniportStatus = Status;
    Record("status%u ", (unsigned)Status);
}

static VOID NTAPI CheckController(PVOID MiniPortExtension)
{
    CHECK_EXTENSION();
    CHECK_LOCKED("CheckController");
}

static VOID StartController(ULONG MiniportFlags, ULONG BusBandwidth)
{
    PUSBPORT_DEVICE_EXTENSION Extension = &Controller.Extension;
    PUSBPORT_REGISTRATION_PACKET Packet = &Interface.Packet;
    ULONG i;

    memset(&Controller, 0, sizeof(Controller));
    memset(&Interface, 0, sizeof(Interface));
    memset(&RootHub, 0, sizeof(RootHub));
    Fdo.DeviceExtension = Extension;
    RootHubPdo.DeviceExtension = &RootHub;
    Extension->Flags = USBPORT_FLAG_HC_STARTED;
    Extension->MiniPortExt = Controller.Miniport;
    Extension->MiniPortInterface = &Interface;
    Extension->RootHubPdo = &RootHubPdo;
    Extension->RootHubPdoExtension = &RootHub;
    Extension->IsrDpcCounter = -1;
    Extension->IsrDpcHandlerCounter = -1;
    Extension->TotalBusBandwidth = BusBandwidth - BusBandwidth / 10;
    for (i = 0; i < RTL_NUMBER_OF(Extension->Bandwidth); i++)
        Extension->Bandwidth[i] = Extension->TotalBusBandwidth;
    InitializeListHead(&Extension->EndpointList);
    InitializeListHead(&Extension->EpStateChangeList);
    InitializeListHead(&Extension->EndpointClosedList);
    InitializeListHead(&Extension->WorkerList);
    InitializeListHead(&Extension->DoneTransferList);
    InitializeListHead(&Extension->MapTransferList);
    KeInitializeDpc(&Extension->WorkerRequestDpc, USBPORT_WorkerRequestDpc, &Fdo);
    KeInitializeDpc(&Extension->TransferFlushDpc, USBPORT_TransferFlushDpc, &Fdo);

    AdapterOperations.AllocateCommonBuffer = AllocateBuffer;
    AdapterOperations.FreeCommonBuffer = FreeBuffer;
    Adapter.DmaOperations = &AdapterOperations;
    Extension->DmaAdapter = &Adapter;
    USBPORT_InitializeKeptBuffers(Extension);

    Packet->MiniPortFlags = MiniportFlags;
    Packet->MiniPortBusBandwidth = BusBandwidth;
    Packet->MiniPortEndpointSize = MINIPORT_ENDPOINT_SIZE;
    Packet->MiniPortTransferSize = MINIPORT_TRANSFER_SIZE;
    Packet->OpenEndpoint = OpenEndpoint;
    Packet->CloseEndpoint = CloseEndpoint;
    Packet->QueryEndpointRequirements = QueryRequirements;
    Packet->SetEndpointState = SetState;
    Packet->GetEndpointState = GetState;
    Packet->Get32BitFrameNumber = GetFrame;
    Packet->InterruptNextSOF = InterruptNextFrame;
    Packet->SubmitTransfer = SubmitTransfer;
    Packet->SubmitIsoTransfer = SubmitIsoTransfer;
    Packet->AbortTransfer = AbortTransfer;
    Packet->PollEndpoint = PollEndpoint;
    Packet->GetEndpointStatus = GetStatus;
    Packet->SetEndpointStatus = SetStatus;
    Packet->CheckController = CheckController;

    OpenStatus = SubmitStatus = MP_STATUS_SUCCESS;
    Requirements.HeaderBufferSize = 0x100;
    Requirements.MaxTransferSize = 0x2345;
    Frame = 100;
    MiniportState = USBPORT_ENDPOINT_PAUSED;
    MiniportStatus = USBPORT_ENDPOINT_RUN;
    AbortedLength = 0;
    StateNeverChanges = FALSE;
    Signals = Waits = Buffers = PoolBlocks = 0;
    FailBuffers = HostPoolFailAfter = -1;
    WaitHook = NULL;
    EventHook = NULL;
    SignalHook = NULL;
    CsqHook = NULL;
    AcquireHook = ReleaseHook = NULL;
    Calls[0] = 0;
}

static VOID InitDevice(PUSBPORT_DEVICE_HANDLE Device, ULONG Speed, USHORT Address)
{
    memset(Device, 0, sizeof(*Device));
    Device->DeviceSpeed = Speed;
    Device->DeviceAddress = Address;
    Device->PortNumber = 3;
    InitializeListHead(&Device->PipeHandleList);
}

static VOID InitPipe(PUSBPORT_PIPE_HANDLE Pipe, UCHAR Type, UCHAR Address, USHORT MaxPacketSize, UCHAR Interval)
{
    memset(Pipe, 0, sizeof(*Pipe));
    Pipe->Flags = PIPE_HANDLE_FLAG_CLOSED;
    Pipe->EndpointDescriptor.bLength = sizeof(USB_ENDPOINT_DESCRIPTOR);
    Pipe->EndpointDescriptor.bDescriptorType = USB_ENDPOINT_DESCRIPTOR_TYPE;
    Pipe->EndpointDescriptor.bmAttributes = Type;
    Pipe->EndpointDescriptor.bEndpointAddress = Address;
    Pipe->EndpointDescriptor.wMaxPacketSize = MaxPacketSize;
    Pipe->EndpointDescriptor.bInterval = Interval;
}

static PUSBPORT_ENDPOINT OpenEndpointOf(PUSBPORT_DEVICE_HANDLE Device, PUSBPORT_PIPE_HANDLE Pipe)
{
    NTSTATUS Status = USBPORT_OpenPipe(&Fdo, Device, Pipe, NULL);

    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "opening a pipe gave 0x%x", (unsigned)Status);
    if (Status != STATUS_SUCCESS)
        exit(HOST_CHECK_DONE());
    /* The endpoint is visited once when it has become active */
    USBPORT_WorkerThreadHandler(&Fdo);
    Calls[0] = 0;
    Signals = Waits = 0;
    return Pipe->Endpoint;
}

static VOID SetStateOf(PUSBPORT_ENDPOINT Endpoint, ULONG State)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&Endpoint->EndpointSpinLock, &OldIrql);
    USBPORT_SetEndpointState(Endpoint, State);
    KeReleaseSpinLock(&Endpoint->EndpointSpinLock, OldIrql);
}

static ULONG StateOf(PUSBPORT_ENDPOINT Endpoint)
{
    KIRQL OldIrql;
    ULONG State;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    State = USBPORT_GetEndpointState(Endpoint);
    KeLowerIrql(OldIrql);
    return State;
}

static VOID Work(PUSBPORT_ENDPOINT Endpoint)
{
    KIRQL OldIrql;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    USBPORT_EndpointWorker(Endpoint, FALSE);
    KeLowerIrql(OldIrql);
}

static ULONG CountList(PLIST_ENTRY List)
{
    PLIST_ENTRY Entry;
    ULONG Count = 0;

    for (Entry = List->Flink; Entry != List; Entry = Entry->Flink)
        Count++;
    return Count;
}
