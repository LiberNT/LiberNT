/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Frame queues of AVStream pins and the stream pointers into them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "avstream.h"

#define KSAV_QUEUE_TAG 'uQsK'

#define KSAV_LEADING  0
#define KSAV_TRAILING 1
#define KSAV_EDGES    2

typedef struct _KSAV_REQUEST KSAV_REQUEST, *PKSAV_REQUEST;

/* Every edge that has not passed a frame holds a reference on it, and so does every clone that points to it */
typedef struct _KSAV_FRAME
{
    LIST_ENTRY ListEntry;
    PKSAV_REQUEST Request;
    PKSSTREAM_HEADER Header;
    PMDL Mdl;
    PUCHAR Data;
    ULONG Bytes;
    ULONG References;
    BOOLEAN Ahead[KSAV_EDGES];
    PSCATTER_GATHER_LIST List;
    PUCHAR Mappings;
    ULONG MappingsCount;
} KSAV_FRAME, *PKSAV_FRAME;

struct _KSAV_REQUEST
{
    LIST_ENTRY ListEntry;
    PKSAV_QUEUE Queue;
    PIRP Irp;
    PVOID Carrier;
    NTSTATUS Status;
    NTSTATUS FlushStatus;
    ULONG Locks;
    ULONG FramesLeft;
    LONG Unmapped;
    BOOLEAN Published;
    BOOLEAN Cancelable;
    BOOLEAN Flushed;
    BOOLEAN Canceled;
    BOOLEAN Finished;
    ULONG FramesCount;
    KSAV_FRAME Frames[ANYSIZE_ARRAY];
};

/* The context that a client asks for follows the public part */
typedef struct _KSAV_POINTER
{
    LIST_ENTRY ListEntry;
    LIST_ENTRY TimeoutEntry;
    PKSAV_QUEUE Queue;
    PKSAV_FRAME Frame;
    LONGLONG Due;
    PFNKSSTREAMPOINTER Timeout;
    PFNKSSTREAMPOINTER Cancel;
    ULONG Edge;
    ULONG Callbacks;
    BOOLEAN Locked;
    BOOLEAN Lost;
    BOOLEAN Deleted;
    KSSTREAM_POINTER Public;
} KSAV_POINTER, *PKSAV_POINTER;

struct _KSAV_QUEUE
{
    PKSAV_PIN Pin;
    KSPIN_LOCK Lock;
    PKTHREAD CallbackThread;
    BOOLEAN Active;
    BOOLEAN Input;
    BOOLEAN Finishing;
    ULONG Users;
    KEVENT Quiet;
    LIST_ENTRY Requests;
    LIST_ENTRY Done;
    LIST_ENTRY Frames;
    LIST_ENTRY Clones;
    ULONG EdgesCount;
    KSAV_POINTER Edges[KSAV_EDGES];
    LIST_ENTRY Timeouts;
    KTIMER Timer;
    KDPC Dpc;
};

#define KSAV_NESTED ((KIRQL)-1)

static DRIVER_CANCEL KspCancelStreamIrp;
static DRIVER_LIST_CONTROL KspListReady;

static
PKSAV_POINTER
KspPointer(
    _In_ PKSSTREAM_POINTER Public)
{
    PKSAV_POINTER Pointer = CONTAINING_RECORD(Public, KSAV_POINTER, Public);

    ASSERT(Pointer->Queue != NULL);
    ASSERT(Pointer->Public.Pin == &Pointer->Queue->Pin->Public);
    ASSERT(!Pointer->Deleted);
    return Pointer;
}

/* A cancel routine of a client is called with the lock held and can delete stream pointers */
static
KIRQL
KspLockQueue(
    _Inout_ PKSAV_QUEUE Queue)
{
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (ReadPointerNoFence((PVOID *)&Queue->CallbackThread) == KeGetCurrentThread())
        return KSAV_NESTED;
    KeAcquireSpinLock(&Queue->Lock, &OldIrql);
    ASSERT(Queue->CallbackThread == NULL);
    return OldIrql;
}

/* A pin can be closed as soon as its last packet is completed, but its queue stays while a thread is in it */
static
VOID
KspEnterQueue(
    _Inout_ PKSAV_QUEUE Queue)
{
    if (Queue->Users++ == 0)
        KeClearEvent(&Queue->Quiet);
}

static
VOID
KspLeaveQueue(
    _Inout_ PKSAV_QUEUE Queue)
{
    ASSERT(Queue->Users != 0);
    if (--Queue->Users == 0)
        KeSetEvent(&Queue->Quiet, IO_NO_INCREMENT, FALSE);
}

static
VOID
KspFreeMappings(
    _In_ PKSAV_QUEUE Queue,
    _Inout_ PKSAV_FRAME Frame)
{
    PDMA_ADAPTER Adapter = (PDMA_ADAPTER)Queue->Pin->Object.Device->Adapter;
    KIRQL OldIrql;

    if (Frame->Mappings != NULL)
        ExFreePoolWithTag(Frame->Mappings, KSAV_QUEUE_TAG);
    if (Frame->List == NULL)
        return;
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    Adapter->DmaOperations->PutScatterGatherList(Adapter, Frame->List, Queue->Input);
    KeLowerIrql(OldIrql);
}

/* The result covers the headers, also for a write */
static
ULONG_PTR
KspRequestInformation(
    _In_ PKSAV_REQUEST Request)
{
    ULONG_PTR Information = 0;
    ULONG i;

    if (!NT_SUCCESS(Request->Status))
        return 0;
    for (i = 0; i < Request->FramesCount; i++)
        Information += Request->Frames[i].Header->Size;
    return Information;
}

static
VOID
KspFinishRequest(
    _In_ PKSAV_QUEUE Queue,
    _In_ PKSAV_REQUEST Request)
{
    PKSAV_PIN Pin = Queue->Pin;
    PVOID Carrier = Request->Carrier;
    NTSTATUS Status = Request->Status;
    PIRP Irp = Request->Irp;
    PKSAV_FRAME Frame;
    ULONG i;

    ASSERT(Request->Finished);
    ASSERT(Request->FramesLeft == 0);
    ASSERT(Request->Locks == 0);

    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = KspRequestInformation(Request);
    for (i = 0; i < Request->FramesCount; i++)
    {
        Frame = &Request->Frames[i];
        ASSERT(Frame->References == 0);
        if (NT_SUCCESS(Status) && !Queue->Input && (Pin->Flags & KSPIN_FLAG_SPLITTER) != 0)
            KspSplitFrame(Pin, Frame->Header, Frame->Data);
        if (Queue->Input && (Pin->Flags & KSPIN_FLAG_GENERATE_EOS_EVENTS) != 0 &&
            (Frame->Header->OptionsFlags & KSSTREAM_HEADER_OPTIONSF_ENDOFSTREAM) != 0)
        {
            KsGenerateEvents(&Pin->Public, &KSEVENTSETID_Connection, KSEVENT_CONNECTION_ENDOFSTREAM, 0, NULL, NULL, NULL);
        }
        KspFreeMappings(Queue, Frame);
    }
    ExFreePoolWithTag(Request, KSAV_QUEUE_TAG);

    if (Carrier != NULL)
        KspSendCarrier(Pin, Carrier, Status);
    else
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

/* One thread at a time finishes requests, so that they leave the queue in the order in which they were done */
static
VOID
KspUnlockQueue(
    _Inout_ PKSAV_QUEUE Queue,
    _In_ KIRQL OldIrql)
{
    PKSAV_REQUEST Request;

    if (OldIrql == KSAV_NESTED)
        return;
    if (IsListEmpty(&Queue->Done) || Queue->Finishing)
    {
        KeReleaseSpinLock(&Queue->Lock, OldIrql);
        return;
    }

    Queue->Finishing = TRUE;
    KspEnterQueue(Queue);
    while (!IsListEmpty(&Queue->Done))
    {
        Request = CONTAINING_RECORD(RemoveHeadList(&Queue->Done), KSAV_REQUEST, ListEntry);
        KeReleaseSpinLock(&Queue->Lock, OldIrql);
        KspFinishRequest(Queue, Request);
        KeAcquireSpinLock(&Queue->Lock, &OldIrql);
    }
    Queue->Finishing = FALSE;
    KspLeaveQueue(Queue);
    KeReleaseSpinLock(&Queue->Lock, OldIrql);
}

VOID
KspHoldQueue(
    _Inout_ PKSAV_QUEUE Queue,
    _In_ BOOLEAN Hold)
{
    KIRQL OldIrql;

    OldIrql = KspLockQueue(Queue);
    if (Hold)
        KspEnterQueue(Queue);
    else
        KspLeaveQueue(Queue);
    KspUnlockQueue(Queue, OldIrql);
}

static
VOID
KspPointTo(
    _Inout_ PKSAV_POINTER Pointer,
    _In_opt_ PKSAV_FRAME Frame)
{
    PKSSTREAM_POINTER_OFFSET Offset = Pointer->Public.Offset;

    Pointer->Frame = Frame;
    Pointer->Public.StreamHeader = Frame != NULL ? Frame->Header : NULL;
    Offset->Data = NULL;
    Offset->Count = 0;
    if (Frame != NULL && (Pointer->Queue->Pin->Flags & KSPIN_FLAG_GENERATE_MAPPINGS) != 0)
    {
        Offset->Mappings = (PKSMAPPING)Frame->Mappings;
        Offset->Count = Frame->MappingsCount;
    }
    else if (Frame != NULL)
    {
        Offset->Data = Frame->Data;
        Offset->Count = Frame->Bytes;
    }
    Offset->Remaining = Offset->Count;
}

static
VOID
KspReleaseFrame(
    _Inout_ PKSAV_FRAME Frame)
{
    PKSAV_REQUEST Request = Frame->Request;

    ASSERT(Frame->References != 0);
    if (--Frame->References != 0)
        return;
    ASSERT(!Frame->Ahead[KSAV_LEADING]);
    ASSERT(!Frame->Ahead[KSAV_TRAILING]);
    ASSERT(Request->FramesLeft != 0);
    RemoveEntryList(&Frame->ListEntry);
    Request->FramesLeft--;
}

/* Frames that were canceled stay as long as a clone refers to them, but nothing moves to them */
static
PKSAV_FRAME
KspNextFrame(
    _In_ PKSAV_QUEUE Queue,
    _In_ PKSAV_FRAME Frame,
    _In_ ULONG Edge)
{
    PLIST_ENTRY Current;
    PKSAV_FRAME Next;

    for (Current = Frame->ListEntry.Flink; Current != &Queue->Frames; Current = Current->Flink)
    {
        Next = CONTAINING_RECORD(Current, KSAV_FRAME, ListEntry);
        if (Edge < KSAV_EDGES ? Next->Ahead[Edge] : !Next->Request->Canceled)
            return Next;
    }
    return NULL;
}

/* Behind the last frame, a pointer waits for the next one to arrive */
static
VOID
KspPassFrame(
    _Inout_ PKSAV_QUEUE Queue,
    _Inout_ PKSAV_POINTER Pointer)
{
    PKSSTREAM_POINTER_OFFSET Offset = Pointer->Public.Offset;
    PKSAV_FRAME Frame = Pointer->Frame, Next;

    ASSERT(Frame != NULL);
    if (!Queue->Input && Offset->Count != Offset->Remaining)
        Frame->Header->DataUsed = Offset->Count - Offset->Remaining;

    Next = KspNextFrame(Queue, Frame, Pointer->Edge);
    if (Pointer->Edge < KSAV_EDGES)
    {
        ASSERT(Frame->Ahead[Pointer->Edge]);
        Frame->Ahead[Pointer->Edge] = FALSE;
    }
    else if (Next != NULL)
    {
        Next->References++;
    }
    KspPointTo(Pointer, Next);
    KspReleaseFrame(Frame);
    if (Pointer->Edge == KSAV_LEADING)
        KspSetInput(&Queue->Pin->FramesInput, Next != NULL);
}

/* FALSE when the cancel routine has been called already and waits for the lock */
static
BOOLEAN
KspMakeUncancelable(
    _Inout_ PKSAV_REQUEST Request)
{
    if (!Request->Cancelable)
        return TRUE;
    if (IoSetCancelRoutine(Request->Irp, NULL) == NULL)
        return FALSE;
    Request->Cancelable = FALSE;
    return TRUE;
}

static
VOID
KspLoseFrame(
    _Inout_ PKSAV_QUEUE Queue,
    _Inout_ PKSAV_FRAME Frame)
{
    PKSAV_POINTER Pointer;
    PLIST_ENTRY Current;
    ULONG i;

    /* The routine of the client deletes the clone it is called for, and possibly others, so the search starts again */
    Frame->References++;
    Current = Queue->Clones.Flink;
    while (Current != &Queue->Clones)
    {
        Pointer = CONTAINING_RECORD(Current, KSAV_POINTER, ListEntry);
        Current = Current->Flink;
        if (Pointer->Frame != Frame || Pointer->Lost)
            continue;
        ASSERT(!Pointer->Locked);
        Pointer->Lost = TRUE;
        if (Pointer->Cancel == NULL)
        {
            KspPointTo(Pointer, NULL);
            KspReleaseFrame(Frame);
            continue;
        }
        WritePointerNoFence((PVOID *)&Queue->CallbackThread, KeGetCurrentThread());
        Pointer->Cancel(&Pointer->Public);
        WritePointerNoFence((PVOID *)&Queue->CallbackThread, NULL);
        Current = Queue->Clones.Flink;
    }

    for (i = 0; i < Queue->EdgesCount; i++)
    {
        if (Queue->Edges[i].Frame == Frame)
        {
            KspPassFrame(Queue, &Queue->Edges[i]);
        }
        else if (Frame->Ahead[i])
        {
            Frame->Ahead[i] = FALSE;
            KspReleaseFrame(Frame);
        }
    }
    KspReleaseFrame(Frame);
}

static
VOID
KspCancelRequest(
    _Inout_ PKSAV_QUEUE Queue,
    _Inout_ PKSAV_REQUEST Request)
{
    ULONG i;

    ASSERT(Request->Locks == 0);
    ASSERT(Request->Published);
    ASSERT(!Request->Cancelable);
    ASSERT(!Request->Canceled);

    Request->Canceled = TRUE;
    Request->Status = Request->Flushed ? Request->FlushStatus : STATUS_CANCELLED;
    for (i = 0; i < Request->FramesCount; i++)
    {
        if (Request->Frames[i].References != 0)
            KspLoseFrame(Queue, &Request->Frames[i]);
    }
}

static
VOID
KspCollectRequests(
    _Inout_ PKSAV_QUEUE Queue,
    _Inout_ PKSAV_REQUEST Request)
{
    ASSERT(Request->Finished);
    if ((Queue->Pin->Flags & KSPIN_FLAG_ENFORCE_FIFO) == 0)
    {
        RemoveEntryList(&Request->ListEntry);
        InsertTailList(&Queue->Done, &Request->ListEntry);
        return;
    }
    while (!IsListEmpty(&Queue->Requests))
    {
        Request = CONTAINING_RECORD(Queue->Requests.Flink, KSAV_REQUEST, ListEntry);
        if (!Request->Finished)
            break;
        RemoveEntryList(&Request->ListEntry);
        InsertTailList(&Queue->Done, &Request->ListEntry);
    }
}

/* Called after every change: a request is locked by a pointer, can be canceled, or is done */
static
VOID
KspSettleRequest(
    _Inout_ PKSAV_QUEUE Queue,
    _Inout_ PKSAV_REQUEST Request)
{
    ASSERT(Request->Published);
    if (Request->Locks != 0 || Request->Finished)
        return;
    if (Request->FramesLeft != 0 && !Request->Canceled)
    {
        if (Request->Flushed && KspMakeUncancelable(Request))
        {
            KspCancelRequest(Queue, Request);
        }
        else if (!Request->Cancelable && Request->Carrier == NULL)
        {
            Request->Cancelable = TRUE;
            IoSetCancelRoutine(Request->Irp, KspCancelStreamIrp);
            if (Request->Irp->Cancel && KspMakeUncancelable(Request))
                KspCancelRequest(Queue, Request);
        }
    }
    if (Request->Finished || Request->FramesLeft != 0 || !KspMakeUncancelable(Request))
        return;
    Request->Finished = TRUE;
    KspCollectRequests(Queue, Request);
}

static
VOID
NTAPI
KspCancelStreamIrp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PKSAV_QUEUE Queue = KspPin(KspPublic(KspFile(IoGetCurrentIrpStackLocation(Irp)->FileObject)->Object))->Queue;
    PKSAV_REQUEST Request = NULL;
    PLIST_ENTRY Current;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(DeviceObject);

    IoReleaseCancelSpinLock(Irp->CancelIrql);
    OldIrql = KspLockQueue(Queue);
    for (Current = Queue->Requests.Flink; Current != &Queue->Requests; Current = Current->Flink)
    {
        Request = CONTAINING_RECORD(Current, KSAV_REQUEST, ListEntry);
        if (Request->Irp == Irp)
            break;
    }
    ASSERT(Current != &Queue->Requests);
    ASSERT(Request->Cancelable);
    ASSERT(Request->Locks == 0);
    Request->Cancelable = FALSE;
    Request->FlushStatus = STATUS_CANCELLED;
    Request->Flushed = TRUE;
    KspSettleRequest(Queue, Request);
    KspUnlockQueue(Queue, OldIrql);
}

static
BOOLEAN
KspLockPointer(
    _Inout_ PKSAV_POINTER Pointer)
{
    PKSAV_REQUEST Request;

    if (Pointer->Locked)
        return TRUE;
    if (Pointer->Frame == NULL || Pointer->Lost)
        return FALSE;
    Request = Pointer->Frame->Request;
    ASSERT(!Request->Canceled);
    ASSERT(!Request->Finished);
    if (!KspMakeUncancelable(Request))
        return FALSE;
    Request->Locks++;
    Pointer->Locked = TRUE;
    return TRUE;
}

/* Moves and unlocks a pointer, or locks it again behind the move; the old request is looked at last */
static
BOOLEAN
KspMovePointer(
    _Inout_ PKSAV_QUEUE Queue,
    _Inout_ PKSAV_POINTER Pointer,
    _In_ BOOLEAN Advance,
    _In_ BOOLEAN Lock)
{
    PKSAV_REQUEST Request = Pointer->Frame != NULL ? Pointer->Frame->Request : NULL;
    BOOLEAN Locked = FALSE;

    if (Pointer->Locked)
    {
        ASSERT(Request != NULL);
        ASSERT(Request->Locks != 0);
        Request->Locks--;
        Pointer->Locked = FALSE;
    }
    if (Advance && Request != NULL && !Pointer->Lost)
        KspPassFrame(Queue, Pointer);
    if (Lock)
        Locked = KspLockPointer(Pointer);
    if (Request != NULL)
        KspSettleRequest(Queue, Request);
    return Locked;
}

/* Every edge starts out in front of a frame that arrives */
static
BOOLEAN
KspPublishRequest(
    _Inout_ PKSAV_QUEUE Queue,
    _Inout_ PKSAV_REQUEST Request)
{
    BOOLEAN WasEmpty = Queue->Edges[KSAV_LEADING].Frame == NULL;
    PKSAV_POINTER Pointer;
    PLIST_ENTRY Current;
    PKSAV_FRAME Frame;
    ULONG i, Edge;

    ASSERT(Request->Unmapped == 0);
    ASSERT(!Request->Published);
    Request->Published = TRUE;
    for (i = 0; i < Request->FramesCount; i++)
    {
        Frame = &Request->Frames[i];
        InsertTailList(&Queue->Frames, &Frame->ListEntry);
        for (Edge = 0; Edge < Queue->EdgesCount; Edge++)
        {
            Frame->Ahead[Edge] = TRUE;
            Frame->References++;
            if (Queue->Edges[Edge].Frame == NULL)
                KspPointTo(&Queue->Edges[Edge], Frame);
        }
        for (Current = Queue->Clones.Flink; Current != &Queue->Clones; Current = Current->Flink)
        {
            Pointer = CONTAINING_RECORD(Current, KSAV_POINTER, ListEntry);
            if (Pointer->Frame != NULL || Pointer->Lost)
                continue;
            Frame->References++;
            KspPointTo(Pointer, Frame);
        }
    }
    KspSetInput(&Queue->Pin->FramesInput, TRUE);
    KspSettleRequest(Queue, Request);
    return WasEmpty || (Queue->Pin->Flags & KSPIN_FLAG_INITIATE_PROCESSING_ON_EVERY_ARRIVAL) != 0;
}

/* Requests wait behind an older one whose mappings are not there yet */
static
BOOLEAN
KspPublishRequests(
    _Inout_ PKSAV_QUEUE Queue)
{
    PLIST_ENTRY Current, Next;
    PKSAV_REQUEST Request;
    BOOLEAN Process = FALSE;

    for (Current = Queue->Requests.Flink; Current != &Queue->Requests; Current = Next)
    {
        Next = Current->Flink;
        Request = CONTAINING_RECORD(Current, KSAV_REQUEST, ListEntry);
        if (Request->Unmapped != 0)
            break;
        if (!Request->Published && KspPublishRequest(Queue, Request))
            Process = TRUE;
    }
    return Process;
}

static
VOID
KspFramesArrived(
    _Inout_ PKSAV_QUEUE Queue,
    _In_ PKSAV_REQUEST Request)
{
    PKSAV_PIN Pin = Queue->Pin;
    BOOLEAN Process = FALSE;
    KIRQL OldIrql;

    OldIrql = KspLockQueue(Queue);
    ASSERT(Request->Unmapped > 0);
    if (--Request->Unmapped == 0)
        Process = KspPublishRequests(Queue);
    Process = Process && (Pin->Flags & KSPIN_FLAG_DO_NOT_INITIATE_PROCESSING) == 0;
    if (Process)
        KspEnterQueue(Queue);
    KspUnlockQueue(Queue, OldIrql);
    if (!Process)
        return;

    KspAttemptProcessing(KspPinProcessor(Pin), (Pin->Flags & KSPIN_FLAG_ASYNCHRONOUS_PROCESSING) != 0);
    KspHoldQueue(Queue, FALSE);
}

/* Elements that are longer than the device can handle become several mappings */
static
NTSTATUS
KspBuildMappings(
    _In_ PKSAV_DEVICE Device,
    _Inout_ PKSAV_FRAME Frame,
    _In_ const SCATTER_GATHER_LIST *List)
{
    ULONG Count = 0, Left, Length, i;
    PHYSICAL_ADDRESS Address;
    PKSMAPPING Mapping;
    PUCHAR Position;

    ASSERT(Device->MappingStride >= sizeof(*Mapping));
    ASSERT(Device->MaximumMapping != 0);
    for (i = 0; i < List->NumberOfElements; i++)
        Count += (List->Elements[i].Length - 1) / Device->MaximumMapping + 1;
    Frame->Mappings = ExAllocatePoolWithTag(NonPagedPoolNx, (SIZE_T)Count * Device->MappingStride, KSAV_QUEUE_TAG);
    if (Frame->Mappings == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Frame->Mappings, (SIZE_T)Count * Device->MappingStride);

    Position = Frame->Mappings;
    for (i = 0; i < List->NumberOfElements; i++)
    {
        Address = List->Elements[i].Address;
        for (Left = List->Elements[i].Length; Left != 0; Left -= Length)
        {
            Length = min(Left, Device->MaximumMapping);
            Mapping = (PKSMAPPING)Position;
            Mapping->PhysicalAddress = Address;
            Mapping->ByteCount = Length;
            Address.QuadPart += Length;
            Position += Device->MappingStride;
        }
    }
    Frame->MappingsCount = Count;
    return STATUS_SUCCESS;
}

/* The frames that could not be mapped still go through the queue, which keeps the order */
static
VOID
KspFailRequest(
    _Inout_ PKSAV_REQUEST Request,
    _In_ NTSTATUS Status)
{
    KIRQL OldIrql;

    OldIrql = KspLockQueue(Request->Queue);
    ASSERT(!Request->Published);
    Request->FlushStatus = Status;
    Request->Flushed = TRUE;
    KspUnlockQueue(Request->Queue, OldIrql);
}

static
VOID
NTAPI
KspListReady(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PSCATTER_GATHER_LIST ScatterGather,
    _In_ PVOID Context)
{
    PKSAV_FRAME Frame = Context;
    PKSAV_REQUEST Request = Frame->Request;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);

    Frame->List = ScatterGather;
    Status = KspBuildMappings(Request->Queue->Pin->Object.Device, Frame, ScatterGather);
    if (!NT_SUCCESS(Status))
        KspFailRequest(Request, Status);
    KspFramesArrived(Request->Queue, Request);
}

static
VOID
KspMapFrames(
    _Inout_ PKSAV_QUEUE Queue,
    _Inout_ PKSAV_REQUEST Request)
{
    PKSAV_DEVICE Device = Queue->Pin->Object.Device;
    PDMA_ADAPTER Adapter = (PDMA_ADAPTER)Device->Adapter;
    ULONG Count = Request->FramesCount, i;
    PKSAV_FRAME Frame;
    NTSTATUS Status;
    KIRQL OldIrql;

    /* The last of these calls can be the end of the request, so none of them reads it afterwards */
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    for (i = 0; i < Count; i++)
    {
        Frame = &Request->Frames[i];
        if (Frame->Mdl != NULL)
        {
            Status = Adapter->DmaOperations->GetScatterGatherList(Adapter, Device->Public.FunctionalDeviceObject, Frame->Mdl,
                                                                  MmGetMdlVirtualAddress(Frame->Mdl), Frame->Bytes, KspListReady,
                                                                  Frame, Queue->Input);
            if (NT_SUCCESS(Status))
                continue;
            KspFailRequest(Request, Status);
        }
        KspFramesArrived(Queue, Request);
    }
    KeLowerIrql(OldIrql);
}

static
NTSTATUS
KspBuildRequest(
    _In_ PKSAV_QUEUE Queue,
    _In_ PIRP Irp,
    _In_opt_ PVOID Carrier,
    _In_reads_bytes_(Length) PKSSTREAM_HEADER Headers,
    _In_ ULONG Length,
    _Outptr_ PKSAV_REQUEST *NewRequest)
{
    PKSSTREAM_HEADER Header = Headers;
    ULONG Offset, Count = 0, i;
    PMDL Mdl = Irp->MdlAddress;
    PKSAV_REQUEST Request;
    PKSAV_FRAME Frame;

    for (Offset = 0; Offset < Length; Offset += Header->Size)
    {
        Header = (PKSSTREAM_HEADER)((PUCHAR)Headers + Offset);
        ASSERT(Header->Size >= sizeof(*Header));
        Count++;
    }
    ASSERT(Count != 0);
    ASSERT(Offset == Length);
    Request = ExAllocatePoolWithTag(NonPagedPoolNx, FIELD_OFFSET(KSAV_REQUEST, Frames) + Count * sizeof(*Frame), KSAV_QUEUE_TAG);
    if (Request == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Request, FIELD_OFFSET(KSAV_REQUEST, Frames) + Count * sizeof(*Frame));
    Request->Queue = Queue;
    Request->Irp = Irp;
    Request->Carrier = Carrier;
    Request->FlushStatus = STATUS_SUCCESS;
    Request->FramesCount = Request->FramesLeft = Count;
    Request->Unmapped = Count;

    for (i = 0, Header = Headers; i < Count; i++, Header = (PKSSTREAM_HEADER)((PUCHAR)Header + Header->Size))
    {
        Frame = &Request->Frames[i];
        Frame->Request = Request;
        Frame->Header = Header;
        Frame->Bytes = Queue->Input ? Header->DataUsed : Header->FrameExtent;
        if (Frame->Bytes == 0)
        {
            if (Header->FrameExtent != 0)
                Mdl = Mdl->Next;
            continue;
        }
        ASSERT(Mdl != NULL);
        ASSERT(MmGetMdlByteCount(Mdl) >= Frame->Bytes);
        Frame->Mdl = Mdl;
        Frame->Data = MmGetSystemAddressForMdlSafe(Mdl, NormalPagePriority | MdlMappingNoExecute);
        Mdl = Mdl->Next;
        if (Frame->Data == NULL)
        {
            ExFreePoolWithTag(Request, KSAV_QUEUE_TAG);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
    }
    *NewRequest = Request;
    return STATUS_SUCCESS;
}

NTSTATUS
KspQueueFrames(
    _In_ PKSAV_QUEUE Queue,
    _In_ PIRP Irp,
    _In_opt_ PVOID Carrier,
    _In_reads_bytes_(Length) PKSSTREAM_HEADER Headers,
    _In_ ULONG Length)
{
    BOOLEAN Mapped = (Queue->Pin->Flags & KSPIN_FLAG_GENERATE_MAPPINGS) != 0;
    PKSAV_REQUEST Request;
    NTSTATUS Status;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (Mapped && Queue->Pin->Object.Device->Adapter == NULL)
        return STATUS_INVALID_DEVICE_STATE;
    Status = KspBuildRequest(Queue, Irp, Carrier, Headers, Length, &Request);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!Mapped)
        Request->Unmapped = 1;

    OldIrql = KspLockQueue(Queue);
    ASSERT(OldIrql != KSAV_NESTED);
    if (!Queue->Active)
    {
        KspUnlockQueue(Queue, OldIrql);
        ExFreePoolWithTag(Request, KSAV_QUEUE_TAG);
        return STATUS_INVALID_DEVICE_REQUEST;
    }
    if (Queue->Pin->Public.ResetState == KSRESET_BEGIN)
    {
        KspUnlockQueue(Queue, OldIrql);
        ExFreePoolWithTag(Request, KSAV_QUEUE_TAG);
        return STATUS_DEVICE_NOT_READY;
    }
    if (Carrier == NULL)
        IoMarkIrpPending(Irp);
    InsertTailList(&Queue->Requests, &Request->ListEntry);
    KspUnlockQueue(Queue, OldIrql);

    if (Mapped)
        KspMapFrames(Queue, Request);
    else
        KspFramesArrived(Queue, Request);
    return STATUS_PENDING;
}

/* Requests that a pointer locks go when the pointer lets go of them */
VOID
KspFlushQueue(
    _Inout_ PKSAV_QUEUE Queue,
    _In_ BOOLEAN Stop)
{
    PKSAV_REQUEST Request;
    PLIST_ENTRY Current;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() < DISPATCH_LEVEL);
    OldIrql = KspLockQueue(Queue);
    ASSERT(OldIrql != KSAV_NESTED);
    if (Stop)
        Queue->Active = FALSE;

    /* Settling a request can take others out of the list, so the search starts again */
    Current = Queue->Requests.Flink;
    while (Current != &Queue->Requests)
    {
        Request = CONTAINING_RECORD(Current, KSAV_REQUEST, ListEntry);
        Current = Current->Flink;
        if (Request->Flushed)
            continue;
        Request->Flushed = TRUE;
        if (!Request->Published)
            continue;
        KspSettleRequest(Queue, Request);
        Current = Queue->Requests.Flink;
    }
    KspUnlockQueue(Queue, OldIrql);
    KeWaitForSingleObject(&Queue->Quiet, Executive, KernelMode, FALSE, NULL);
}

VOID
KspStartQueue(
    _Inout_ PKSAV_QUEUE Queue)
{
    KIRQL OldIrql;

    OldIrql = KspLockQueue(Queue);
    ASSERT(!Queue->Active);
    Queue->Active = TRUE;
    KspUnlockQueue(Queue, OldIrql);
}

VOID
KspConnectFramesInput(
    _In_ PKSAV_PIN Pin,
    _In_opt_ PKSGATE Gate,
    _In_ BOOLEAN Or)
{
    PKSAV_QUEUE Queue = Pin->Queue;
    KIRQL OldIrql;

    if (Queue == NULL)
        return;
    OldIrql = KspLockQueue(Queue);
    KspDisconnectInput(&Pin->FramesInput);
    if (Gate != NULL)
    {
        KspConnectInput(&Pin->FramesInput, Gate, Or);
        KspSetInput(&Pin->FramesInput, Queue->Edges[KSAV_LEADING].Frame != NULL);
    }
    KspUnlockQueue(Queue, OldIrql);
}

BOOLEAN
KspQueueHasFrames(
    _In_ PKSAV_QUEUE Queue)
{
    return ReadPointerNoFence((PVOID *)&Queue->Edges[KSAV_LEADING].Frame) != NULL;
}

BOOLEAN
KspIsFrameEmpty(
    _In_ PKSAV_QUEUE Queue,
    _Out_ PULONG Options)
{
    PKSAV_FRAME Frame;
    BOOLEAN Empty;
    KIRQL OldIrql;

    *Options = 0;
    OldIrql = KspLockQueue(Queue);
    Frame = Queue->Edges[KSAV_LEADING].Frame;
    Empty = Frame != NULL && Frame->Bytes == 0;
    if (Empty)
        *Options = Frame->Header->OptionsFlags;
    KspUnlockQueue(Queue, OldIrql);
    return Empty;
}

/* A sample without data leaves the queue, on the way out with the options of the one that came in */
VOID
KspForwardEmptyFrame(
    _In_ PKSAV_QUEUE Queue,
    _In_ ULONG Options)
{
    PKSAV_POINTER Leading = &Queue->Edges[KSAV_LEADING];
    KIRQL OldIrql;

    OldIrql = KspLockQueue(Queue);
    ASSERT(!Leading->Locked);
    if (KspLockPointer(Leading))
    {
        if (!Queue->Input)
            Leading->Frame->Header->OptionsFlags |= Options;
        KspMovePointer(Queue, Leading, TRUE, FALSE);
    }
    KspUnlockQueue(Queue, OldIrql);
}

BOOLEAN
KspReceiveCopy(
    _In_ PKSAV_QUEUE Queue,
    _In_ const KSSTREAM_HEADER *Header,
    _In_reads_bytes_(Header->DataUsed) const VOID *Data)
{
    PKSAV_POINTER Leading = &Queue->Edges[KSAV_LEADING];
    PKSSTREAM_HEADER Target;
    BOOLEAN Locked;
    KIRQL OldIrql;

    ASSERT(!Queue->Input);
    OldIrql = KspLockQueue(Queue);
    Locked = !Leading->Locked && KspLockPointer(Leading);
    KspUnlockQueue(Queue, OldIrql);
    if (!Locked)
        return FALSE;

    Target = Leading->Public.StreamHeader;
    Target->DataUsed = min(Header->DataUsed, Leading->Frame->Bytes);
    Target->OptionsFlags = Header->OptionsFlags;
    Target->PresentationTime = Header->PresentationTime;
    Target->Duration = Header->Duration;
    Target->TypeSpecificFlags = Header->TypeSpecificFlags;
    if (Target->DataUsed != 0)
        RtlCopyMemory(Leading->Frame->Data, Data, Target->DataUsed);

    OldIrql = KspLockQueue(Queue);
    KspMovePointer(Queue, Leading, TRUE, FALSE);
    KspUnlockQueue(Queue, OldIrql);
    return TRUE;
}

/* Time-outs of a queue share one timer, set for the earliest of them */
static
VOID
KspSetTimeoutTimer(
    _Inout_ PKSAV_QUEUE Queue,
    _In_ LONGLONG Now)
{
    LONGLONG Next = MAXLONGLONG;
    LARGE_INTEGER DueTime;
    PLIST_ENTRY Current;

    for (Current = Queue->Timeouts.Flink; Current != &Queue->Timeouts; Current = Current->Flink)
        Next = min(Next, CONTAINING_RECORD(Current, KSAV_POINTER, TimeoutEntry)->Due);
    if (Next == MAXLONGLONG)
        return;
    DueTime.QuadPart = Next > Now ? Now - Next : -1;
    KeSetTimer(&Queue->Timer, DueTime, &Queue->Dpc);
}

static
VOID
KspRemoveTimeout(
    _Inout_ PKSAV_POINTER Pointer)
{
    if (IsListEmpty(&Pointer->TimeoutEntry))
        return;
    RemoveEntryList(&Pointer->TimeoutEntry);
    InitializeListHead(&Pointer->TimeoutEntry);
    Pointer->Timeout = NULL;
}

/* The routine can delete its stream pointer, whose memory then goes when the routine is back */
static
VOID
NTAPI
KspTimeoutDpc(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    PKSAV_QUEUE Queue = DeferredContext;
    PFNKSSTREAMPOINTER Routine;
    PKSAV_POINTER Pointer;
    PLIST_ENTRY Current;
    LONGLONG Now;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    OldIrql = KspLockQueue(Queue);
    Now = KeQueryInterruptTime();
    Current = Queue->Timeouts.Flink;
    while (Current != &Queue->Timeouts)
    {
        Pointer = CONTAINING_RECORD(Current, KSAV_POINTER, TimeoutEntry);
        Current = Current->Flink;
        if (Pointer->Due > Now)
            continue;
        Routine = Pointer->Timeout;
        KspRemoveTimeout(Pointer);
        Pointer->Callbacks++;
        KspUnlockQueue(Queue, OldIrql);
        Routine(&Pointer->Public);
        OldIrql = KspLockQueue(Queue);
        if (--Pointer->Callbacks == 0 && Pointer->Deleted)
            ExFreePoolWithTag(Pointer, KSAV_QUEUE_TAG);
        Current = Queue->Timeouts.Flink;
    }
    KspSetTimeoutTimer(Queue, Now);
    KspUnlockQueue(Queue, OldIrql);
}

static
VOID
KspInitializePointer(
    _Out_ PKSAV_POINTER Pointer,
    _In_ PKSAV_QUEUE Queue,
    _In_ ULONG Edge)
{
    RtlZeroMemory(Pointer, sizeof(*Pointer));
    InitializeListHead(&Pointer->ListEntry);
    InitializeListHead(&Pointer->TimeoutEntry);
    Pointer->Queue = Queue;
    Pointer->Edge = Edge;
    Pointer->Public.Pin = &Queue->Pin->Public;
    Pointer->Public.Offset = Queue->Input ? &Pointer->Public.OffsetIn : &Pointer->Public.OffsetOut;
}

NTSTATUS
KspCreateQueue(
    _In_ PKSAV_PIN Pin)
{
    PKSAV_QUEUE Queue;
    ULONG i;

    PAGED_CODE();
    ASSERT(Pin->Queue == NULL);
    Queue = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Queue), KSAV_QUEUE_TAG);
    if (Queue == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Queue, sizeof(*Queue));
    Queue->Pin = Pin;
    Queue->Input = Pin->Public.DataFlow == KSPIN_DATAFLOW_IN;
    KeInitializeSpinLock(&Queue->Lock);
    KeInitializeEvent(&Queue->Quiet, NotificationEvent, TRUE);
    InitializeListHead(&Queue->Requests);
    InitializeListHead(&Queue->Done);
    InitializeListHead(&Queue->Frames);
    InitializeListHead(&Queue->Clones);
    InitializeListHead(&Queue->Timeouts);
    KeInitializeTimer(&Queue->Timer);
    KeInitializeDpc(&Queue->Dpc, KspTimeoutDpc, Queue);
    Queue->EdgesCount = (Pin->Flags & KSPIN_FLAG_DISTINCT_TRAILING_EDGE) != 0 ? 2 : 1;
    for (i = 0; i < KSAV_EDGES; i++)
        KspInitializePointer(&Queue->Edges[i], Queue, i);
    Pin->Queue = Queue;
    return STATUS_SUCCESS;
}

VOID
KspDeleteQueue(
    _In_ PKSAV_PIN Pin)
{
    PKSAV_QUEUE Queue = Pin->Queue;
    PKSAV_POINTER Pointer;
    KIRQL OldIrql;

    PAGED_CODE();
    KspFlushQueue(Queue, TRUE);
    KeCancelTimer(&Queue->Timer);
    KeFlushQueuedDpcs();

    /* The last thread in the queue sets the event before it releases the lock */
    OldIrql = KspLockQueue(Queue);
    ASSERT(IsListEmpty(&Queue->Requests));
    ASSERT(IsListEmpty(&Queue->Done));
    ASSERT(IsListEmpty(&Queue->Frames));
    KspUnlockQueue(Queue, OldIrql);
    while (!IsListEmpty(&Queue->Clones))
    {
        Pointer = CONTAINING_RECORD(RemoveHeadList(&Queue->Clones), KSAV_POINTER, ListEntry);
        ASSERT(Pointer->Callbacks == 0);
        ExFreePoolWithTag(Pointer, KSAV_QUEUE_TAG);
    }
    Pin->Queue = NULL;
    ExFreePoolWithTag(Queue, KSAV_QUEUE_TAG);
}

static
PKSSTREAM_POINTER
KspGetEdge(
    _In_ PKSPIN Pin,
    _In_ ULONG Edge,
    _In_ KSSTREAM_POINTER_STATE State)
{
    PKSAV_QUEUE Queue = KspPin(Pin)->Queue;
    PKSAV_POINTER Pointer;
    BOOLEAN Found;
    KIRQL OldIrql;

    if (Queue == NULL || Edge >= Queue->EdgesCount)
        return NULL;
    Pointer = &Queue->Edges[Edge];
    OldIrql = KspLockQueue(Queue);
    Found = Queue->Active && (State != KSSTREAM_POINTER_STATE_LOCKED || KspLockPointer(Pointer));
    KspUnlockQueue(Queue, OldIrql);
    return Found ? &Pointer->Public : NULL;
}

PKSSTREAM_POINTER
NTAPI
KsPinGetLeadingEdgeStreamPointer(
    _In_ PKSPIN Pin,
    _In_ KSSTREAM_POINTER_STATE State)
{
    return KspGetEdge(Pin, KSAV_LEADING, State);
}

PKSSTREAM_POINTER
NTAPI
KsPinGetTrailingEdgeStreamPointer(
    _In_ PKSPIN Pin,
    _In_ KSSTREAM_POINTER_STATE State)
{
    return KspGetEdge(Pin, KSAV_TRAILING, State);
}

NTSTATUS
NTAPI
KsStreamPointerLock(
    _In_ PKSSTREAM_POINTER StreamPointer)
{
    PKSAV_POINTER Pointer = KspPointer(StreamPointer);
    PKSAV_QUEUE Queue = Pointer->Queue;
    BOOLEAN Locked;
    KIRQL OldIrql;

    OldIrql = KspLockQueue(Queue);
    Locked = KspLockPointer(Pointer);
    KspUnlockQueue(Queue, OldIrql);
    return Locked ? STATUS_SUCCESS : STATUS_DEVICE_NOT_READY;
}

VOID
NTAPI
KsStreamPointerUnlock(
    _In_ PKSSTREAM_POINTER StreamPointer,
    _In_ BOOLEAN Eject)
{
    PKSAV_POINTER Pointer = KspPointer(StreamPointer);
    PKSAV_QUEUE Queue = Pointer->Queue;
    KIRQL OldIrql;

    OldIrql = KspLockQueue(Queue);
    KspMovePointer(Queue, Pointer, Eject, FALSE);
    KspUnlockQueue(Queue, OldIrql);
}

NTSTATUS
NTAPI
KsStreamPointerAdvance(
    _In_ PKSSTREAM_POINTER StreamPointer)
{
    PKSAV_POINTER Pointer = KspPointer(StreamPointer);
    PKSAV_QUEUE Queue = Pointer->Queue;
    BOOLEAN Locked, Success;
    KIRQL OldIrql;

    OldIrql = KspLockQueue(Queue);
    Locked = Pointer->Locked;
    Success = KspMovePointer(Queue, Pointer, TRUE, Locked);
    KspUnlockQueue(Queue, OldIrql);
    return Locked && !Success ? STATUS_DEVICE_NOT_READY : STATUS_SUCCESS;
}

static
VOID
KspUseOffset(
    _In_ PKSAV_POINTER Pointer,
    _Inout_ PKSSTREAM_POINTER_OFFSET Offset,
    _In_ ULONG Used)
{
    ULONG Stride = 1;

    if ((Pointer->Queue->Pin->Flags & KSPIN_FLAG_GENERATE_MAPPINGS) != 0)
        Stride = Pointer->Queue->Pin->Object.Device->MappingStride;
    ASSERT(Used <= Offset->Remaining);
    Used = min(Used, Offset->Remaining);
    if (Used == 0)
        return;
    Offset->Data += (SIZE_T)Used * Stride;
    Offset->Remaining -= Used;
}

static
NTSTATUS
KspAdvanceOffsets(
    _In_ PKSSTREAM_POINTER StreamPointer,
    _In_ ULONG InUsed,
    _In_ ULONG OutUsed,
    _In_ BOOLEAN Eject,
    _In_ BOOLEAN KeepLock)
{
    PKSAV_POINTER Pointer = KspPointer(StreamPointer);
    PKSAV_QUEUE Queue = Pointer->Queue;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Advance;
    KIRQL OldIrql;

    OldIrql = KspLockQueue(Queue);
    if (!Pointer->Locked)
    {
        KspUnlockQueue(Queue, OldIrql);
        return STATUS_DEVICE_NOT_READY;
    }
    KspUseOffset(Pointer, &Pointer->Public.OffsetIn, InUsed);
    KspUseOffset(Pointer, &Pointer->Public.OffsetOut, OutUsed);
    Advance = Eject || Pointer->Public.Offset->Remaining == 0;
    if ((Advance || !KeepLock) && !KspMovePointer(Queue, Pointer, Advance, KeepLock) && KeepLock)
        Status = STATUS_DEVICE_NOT_READY;
    KspUnlockQueue(Queue, OldIrql);
    return Status;
}

NTSTATUS
NTAPI
KsStreamPointerAdvanceOffsets(
    _In_ PKSSTREAM_POINTER StreamPointer,
    _In_ ULONG InUsed,
    _In_ ULONG OutUsed,
    _In_ BOOLEAN Eject)
{
    return KspAdvanceOffsets(StreamPointer, InUsed, OutUsed, Eject, TRUE);
}

VOID
NTAPI
KsStreamPointerAdvanceOffsetsAndUnlock(
    _In_ PKSSTREAM_POINTER StreamPointer,
    _In_ ULONG InUsed,
    _In_ ULONG OutUsed,
    _In_ BOOLEAN Eject)
{
    KspAdvanceOffsets(StreamPointer, InUsed, OutUsed, Eject, FALSE);
}

NTSTATUS
NTAPI
KsStreamPointerClone(
    _In_ PKSSTREAM_POINTER StreamPointer,
    _In_opt_ PFNKSSTREAMPOINTER CancelCallback,
    _In_ ULONG ContextSize,
    _Out_ PKSSTREAM_POINTER *CloneStreamPointer)
{
    PKSAV_POINTER Pointer = KspPointer(StreamPointer), Clone;
    PKSAV_QUEUE Queue = Pointer->Queue;
    PKSAV_FRAME Frame;
    KIRQL OldIrql;

    *CloneStreamPointer = NULL;
    if (ContextSize > MAXULONG - sizeof(*Clone))
        return STATUS_INVALID_PARAMETER;
    Clone = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Clone) + ContextSize, KSAV_QUEUE_TAG);
    if (Clone == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    KspInitializePointer(Clone, Queue, KSAV_EDGES);
    Clone->Cancel = CancelCallback;
    if (ContextSize != 0)
    {
        Clone->Public.Context = &Clone->Public + 1;
        RtlZeroMemory(Clone->Public.Context, ContextSize);
    }

    OldIrql = KspLockQueue(Queue);
    Frame = Pointer->Frame;
    if (Frame == NULL || Pointer->Lost)
    {
        KspUnlockQueue(Queue, OldIrql);
        ExFreePoolWithTag(Clone, KSAV_QUEUE_TAG);
        return STATUS_DEVICE_NOT_READY;
    }
    KspPointTo(Clone, Frame);
    *Clone->Public.Offset = *Pointer->Public.Offset;
    Frame->References++;
    if (Pointer->Locked)
    {
        Frame->Request->Locks++;
        Clone->Locked = TRUE;
    }
    InsertTailList(&Queue->Clones, &Clone->ListEntry);
    KspUnlockQueue(Queue, OldIrql);
    *CloneStreamPointer = &Clone->Public;
    return STATUS_SUCCESS;
}

VOID
NTAPI
KsStreamPointerDelete(
    _In_ PKSSTREAM_POINTER StreamPointer)
{
    PKSAV_POINTER Pointer = KspPointer(StreamPointer);
    PKSAV_QUEUE Queue = Pointer->Queue;
    PKSAV_REQUEST Request;
    BOOLEAN Free;
    KIRQL OldIrql;

    ASSERT(Pointer->Edge == KSAV_EDGES);
    OldIrql = KspLockQueue(Queue);
    RemoveEntryList(&Pointer->ListEntry);
    KspRemoveTimeout(Pointer);
    Pointer->Deleted = TRUE;
    Free = Pointer->Callbacks == 0;
    if (Pointer->Frame != NULL)
    {
        Request = Pointer->Frame->Request;
        if (Pointer->Locked)
        {
            ASSERT(Request->Locks != 0);
            Request->Locks--;
        }
        KspReleaseFrame(Pointer->Frame);
        KspSettleRequest(Queue, Request);
    }
    KspUnlockQueue(Queue, OldIrql);
    if (Free)
        ExFreePoolWithTag(Pointer, KSAV_QUEUE_TAG);
}

NTSTATUS
NTAPI
KsStreamPointerSetStatusCode(
    _In_ PKSSTREAM_POINTER StreamPointer,
    _In_ NTSTATUS Status)
{
    PKSAV_POINTER Pointer = KspPointer(StreamPointer);
    PKSAV_QUEUE Queue = Pointer->Queue;
    NTSTATUS Result = STATUS_DEVICE_NOT_READY;
    KIRQL OldIrql;

    ASSERT(Status != STATUS_PENDING);
    OldIrql = KspLockQueue(Queue);
    if (Pointer->Locked)
    {
        Pointer->Frame->Request->Status = Status;
        Result = Status;
    }
    KspUnlockQueue(Queue, OldIrql);
    return Result;
}

PIRP
NTAPI
KsStreamPointerGetIrp(
    _In_ PKSSTREAM_POINTER StreamPointer,
    _Out_opt_ PBOOLEAN FirstFrameInIrp,
    _Out_opt_ PBOOLEAN LastFrameInIrp)
{
    PKSAV_POINTER Pointer = KspPointer(StreamPointer);
    PKSAV_REQUEST Request;

    if (!Pointer->Locked)
        return NULL;
    Request = Pointer->Frame->Request;
    if (FirstFrameInIrp != NULL)
        *FirstFrameInIrp = Pointer->Frame == &Request->Frames[0];
    if (LastFrameInIrp != NULL)
        *LastFrameInIrp = Pointer->Frame == &Request->Frames[Request->FramesCount - 1];
    return Request->Irp;
}

PMDL
NTAPI
KsStreamPointerGetMdl(
    _In_ PKSSTREAM_POINTER StreamPointer)
{
    PKSAV_POINTER Pointer = KspPointer(StreamPointer);

    return Pointer->Locked ? Pointer->Frame->Mdl : NULL;
}

static
PKSSTREAM_POINTER
KspCloneAt(
    _In_ PKSAV_QUEUE Queue,
    _In_ PLIST_ENTRY Previous)
{
    PKSSTREAM_POINTER Clone = NULL;
    KIRQL OldIrql;

    OldIrql = KspLockQueue(Queue);
    if (Previous->Flink != &Queue->Clones)
        Clone = &CONTAINING_RECORD(Previous->Flink, KSAV_POINTER, ListEntry)->Public;
    KspUnlockQueue(Queue, OldIrql);
    return Clone;
}

PKSSTREAM_POINTER
NTAPI
KsPinGetFirstCloneStreamPointer(
    _In_ PKSPIN Pin)
{
    PKSAV_QUEUE Queue = KspPin(Pin)->Queue;

    return Queue != NULL ? KspCloneAt(Queue, &Queue->Clones) : NULL;
}

PKSSTREAM_POINTER
NTAPI
KsStreamPointerGetNextClone(
    _In_ PKSSTREAM_POINTER StreamPointer)
{
    PKSAV_POINTER Pointer = KspPointer(StreamPointer);

    return Pointer->Edge == KSAV_EDGES ? KspCloneAt(Pointer->Queue, &Pointer->ListEntry) : NULL;
}

VOID
NTAPI
KsStreamPointerScheduleTimeout(
    _In_ PKSSTREAM_POINTER StreamPointer,
    _In_ PFNKSSTREAMPOINTER Callback,
    _In_ ULONGLONG Interval)
{
    PKSAV_POINTER Pointer = KspPointer(StreamPointer);
    PKSAV_QUEUE Queue = Pointer->Queue;
    LONGLONG Now;
    KIRQL OldIrql;

    OldIrql = KspLockQueue(Queue);
    ASSERT(OldIrql != KSAV_NESTED);
    Now = KeQueryInterruptTime();
    KspRemoveTimeout(Pointer);
    Pointer->Timeout = Callback;
    Pointer->Due = Interval > (ULONGLONG)(MAXLONGLONG - Now) ? MAXLONGLONG : Now + (LONGLONG)Interval;
    InsertTailList(&Queue->Timeouts, &Pointer->TimeoutEntry);
    KspSetTimeoutTimer(Queue, Now);
    KspUnlockQueue(Queue, OldIrql);
}

VOID
NTAPI
KsStreamPointerCancelTimeout(
    _In_ PKSSTREAM_POINTER StreamPointer)
{
    PKSAV_POINTER Pointer = KspPointer(StreamPointer);
    KIRQL OldIrql;

    OldIrql = KspLockQueue(Pointer->Queue);
    KspRemoveTimeout(Pointer);
    KspUnlockQueue(Pointer->Queue, OldIrql);
}

NTSTATUS
NTAPI
KsPinGetAvailableByteCount(
    _In_ PKSPIN Pin,
    _Out_opt_ PLONG InputDataBytes,
    _Out_opt_ PLONG OutputBufferBytes)
{
    PKSAV_QUEUE Queue = KspPin(Pin)->Queue;
    PKSAV_POINTER Leading;
    PLIST_ENTRY Current;
    PKSAV_FRAME Frame;
    LONG Bytes = 0;
    KIRQL OldIrql;

    if (Queue == NULL || !Queue->Active)
        return STATUS_UNSUCCESSFUL;
    Leading = &Queue->Edges[KSAV_LEADING];
    OldIrql = KspLockQueue(Queue);
    for (Current = Queue->Frames.Flink; Current != &Queue->Frames; Current = Current->Flink)
    {
        Frame = CONTAINING_RECORD(Current, KSAV_FRAME, ListEntry);
        if (Frame == Leading->Frame && (Queue->Pin->Flags & KSPIN_FLAG_GENERATE_MAPPINGS) == 0)
            Bytes += Leading->Public.Offset->Remaining;
        else if (Frame->Ahead[KSAV_LEADING])
            Bytes += Frame->Bytes;
    }
    KspUnlockQueue(Queue, OldIrql);
    if (InputDataBytes != NULL)
        *InputDataBytes = Queue->Input ? Bytes : 0;
    if (OutputBufferBytes != NULL)
        *OutputBufferBytes = Queue->Input ? 0 : Bytes;
    return STATUS_SUCCESS;
}
