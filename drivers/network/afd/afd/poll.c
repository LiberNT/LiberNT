/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Wait until one of several sockets has something to tell
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include "endpoint.h"

#define POLL_HEADER           FIELD_OFFSET(AFD_POLL_INFO, Handles)
#define POLL_MOST_SOCKETS     0x6666661
#define POLL_WAITS_FOREVER(Timeout) ((Timeout).HighPart == MAXLONG)

C_ASSERT(FIELD_OFFSET(AFD_POLL_INFO32, HandleCount) == FIELD_OFFSET(AFD_POLL_INFO, HandleCount));
C_ASSERT(FIELD_OFFSET(AFD_POLL_INFO32, Exclusive) == FIELD_OFFSET(AFD_POLL_INFO, Exclusive));

typedef struct _AFD_POLLED_SOCKET
{
    PFILE_OBJECT File;
    SOCKET Handle;
    ULONG Events;
} AFD_POLLED_SOCKET, *PAFD_POLLED_SOCKET;

/* The lock of the device protects the list and everything in here. A timer that is set has a reference of its own */
typedef struct _AFD_POLL
{
    LIST_ENTRY ListEntry;
    PIRP Irp;
    PAFD_DEVICE_EXTENSION DeviceExt;
    KTIMER Timer;
    KDPC Dpc;
    LONG References;
    BOOLEAN Exclusive;
    BOOLEAN Is32Bit;
    BOOLEAN Waits;
    ULONG Count;
    AFD_POLLED_SOCKET Sockets[ANYSIZE_ARRAY];
} AFD_POLL, *PAFD_POLL;

static VOID
AfdDropPoll(PAFD_POLL Poll)
{
    if (!InterlockedDecrement(&Poll->References))
        ExFreePoolWithTag(Poll, TAG_AFD_ACTIVE_POLL);
}

static VOID
AfdReleaseSockets(PAFD_POLL Poll)
{
    while (Poll->Count)
        ObDereferenceObjectDeferDelete(Poll->Sockets[--Poll->Count].File);
}

/* The device is not locked */
static VOID
AfdFinishPoll(PAFD_POLL Poll, NTSTATUS Status)
{
    PIRP Irp = Poll->Irp;

    AfdReleaseSockets(Poll);
    AfdDropPoll(Poll);
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
}

static VOID
AfdFinishPolls(PLIST_ENTRY Polls)
{
    while (!IsListEmpty(Polls))
        AfdFinishPoll(CONTAINING_RECORD(RemoveHeadList(Polls), AFD_POLL, ListEntry), STATUS_SUCCESS);
}

static NTSTATUS
AfdReferenceSocket(PAFD_POLLED_SOCKET Socket, PDEVICE_OBJECT DeviceObject, KPROCESSOR_MODE Mode)
{
    PFILE_OBJECT File;
    NTSTATUS Status;

    Status = ObReferenceObjectByHandle((HANDLE)Socket->Handle, 0, *IoFileObjectType, Mode, (PVOID *)&File, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    if (File->DeviceObject != DeviceObject)
    {
        ObDereferenceObject(File);
        return STATUS_INVALID_HANDLE;
    }
    Socket->File = File;
    return STATUS_SUCCESS;
}

static NTSTATUS
AfdCheckPoll(PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    const ULONG EntrySize = AfdIs32bitIoctl(Irp) ? sizeof(AFD_HANDLE32) : sizeof(AFD_HANDLE);
    const ULONG Length = IrpSp->Parameters.DeviceIoControl.InputBufferLength;
    PAFD_POLL_INFO Request = Irp->AssociatedIrp.SystemBuffer;

    if (Length < POLL_HEADER || IrpSp->Parameters.DeviceIoControl.OutputBufferLength < Length || !Request->HandleCount ||
        Request->HandleCount > (Length - POLL_HEADER) / EntrySize)
        return STATUS_INVALID_PARAMETER;
    if ((BOOLEAN)Request->Exclusive && !POLL_WAITS_FOREVER(Request->Timeout))
        return STATUS_INVALID_PARAMETER;
    return Request->HandleCount > POLL_MOST_SOCKETS ? STATUS_TOO_MANY_OPENED_FILES : STATUS_SUCCESS;
}

static NTSTATUS
AfdCapturePoll(PIRP Irp, PDEVICE_OBJECT DeviceObject, PAFD_POLL *Captured)
{
    PAFD_POLL_INFO32 Request32 = Irp->AssociatedIrp.SystemBuffer;
    PAFD_POLL_INFO Request = Irp->AssociatedIrp.SystemBuffer;
    const ULONG Count = Request->HandleCount;
    PAFD_POLLED_SOCKET Socket;
    NTSTATUS Status = STATUS_SUCCESS;
    PAFD_POLL Poll;

    Poll = ExAllocatePoolWithTag(NonPagedPoolNx, FIELD_OFFSET(AFD_POLL, Sockets) + (SIZE_T)Count * sizeof(*Socket), TAG_AFD_ACTIVE_POLL);
    if (!Poll)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Poll, sizeof(*Poll));
    Poll->Irp = Irp;
    Poll->DeviceExt = DeviceObject->DeviceExtension;
    Poll->References = 1;
    Poll->Exclusive = (BOOLEAN)Request->Exclusive != 0;
    Poll->Is32Bit = AfdIs32bitIoctl(Irp);

    while (NT_SUCCESS(Status) && Poll->Count < Count)
    {
        Socket = &Poll->Sockets[Poll->Count];
        Socket->Handle = Poll->Is32Bit ? Request32->Handles[Poll->Count].Handle : Request->Handles[Poll->Count].Handle;
        Socket->Events = Poll->Is32Bit ? Request32->Handles[Poll->Count].Events : Request->Handles[Poll->Count].Events;
        Status = AfdReferenceSocket(Socket, DeviceObject, Irp->RequestorMode);
        if (NT_SUCCESS(Status))
            Poll->Count++;
    }
    if (!NT_SUCCESS(Status))
    {
        AfdReleaseSockets(Poll);
        AfdDropPoll(Poll);
        return Status;
    }
    *Captured = Poll;
    return STATUS_SUCCESS;
}

/* Only a connect that failed has a reason to tell, every other call gets its error itself. The Linux sockets do not have that call
   and ask for the error of the next datagram here */
static NTSTATUS
AfdEventReason(PAFD_FCB FCB, ULONG Events, KPROCESSOR_MODE Mode)
{
    if (Events & AFD_EVENT_CONNECT_FAIL)
        return FCB->PollStatus[FD_CONNECT_BIT];
    return Mode == KernelMode && (Events & AFD_EVENT_RECEIVE) ? FCB->PollStatus[FD_READ_BIT] : STATUS_SUCCESS;
}

/* Only the sockets that have something to tell are in the answer. FALSE if there are none */
static BOOLEAN
AfdAnswerPoll(PAFD_POLL Poll)
{
    PAFD_POLL_INFO32 Answer32 = Poll->Irp->AssociatedIrp.SystemBuffer;
    PAFD_POLL_INFO Answer = Poll->Irp->AssociatedIrp.SystemBuffer;
    ULONG Index, Events, Ready = 0;
    PAFD_POLLED_SOCKET Socket;
    NTSTATUS Reason;
    PAFD_FCB FCB;

    for (Index = 0; Index < Poll->Count; Index++)
    {
        Socket = &Poll->Sockets[Index];
        FCB = Socket->File->FsContext;
        Events = FCB->CleanedUp ? AFD_EVENT_CLOSE : Socket->Events & FCB->PollState;
        if (!Events)
            continue;
        Reason = AfdEventReason(FCB, Events, Poll->Irp->RequestorMode);
        if (Poll->Is32Bit)
            Answer32->Handles[Ready++] = (AFD_HANDLE32){ (ULONG)Socket->Handle, Events, Reason };
        else
            Answer->Handles[Ready++] = (AFD_HANDLE){ Socket->Handle, Events, Reason };
    }
    Answer->HandleCount = Ready;
    Poll->Irp->IoStatus.Information = POLL_HEADER + (ULONG_PTR)Ready * (Poll->Is32Bit ? sizeof(AFD_HANDLE32) : sizeof(AFD_HANDLE));
    return Ready != 0;
}

static VOID
AfdUnlinkPoll(PAFD_POLL Poll)
{
    RemoveEntryList(&Poll->ListEntry);
    Poll->Waits = FALSE;
    if (Poll->References > 1 && (KeCancelTimer(&Poll->Timer) || KeRemoveQueueDpc(&Poll->Dpc)))
        AfdDropPoll(Poll);
}

/* FALSE if the cancel routine has begun, which ends the poll itself */
static BOOLEAN
AfdTakePoll(PAFD_POLL Poll)
{
    if (!IoSetCancelRoutine(Poll->Irp, NULL))
        return FALSE;
    AfdUnlinkPoll(Poll);
    return TRUE;
}

static BOOLEAN
AfdPollsFile(PAFD_POLL Poll, PFILE_OBJECT File)
{
    ULONG Index;

    for (Index = 0; Index < Poll->Count; Index++)
    {
        if (Poll->Sockets[Index].File == File)
            return TRUE;
    }
    return FALSE;
}

static BOOLEAN
AfdPollsOverlap(PAFD_POLL Poll, PAFD_POLL Other)
{
    ULONG Index;

    for (Index = 0; Index < Other->Count; Index++)
    {
        if (AfdPollsFile(Poll, Other->Sockets[Index].File))
            return TRUE;
    }
    return FALSE;
}

/* A poll that wants its sockets for itself ends the older ones that did, with an empty answer */
static VOID
AfdTakeExclusivePolls(PAFD_POLL Newer, PLIST_ENTRY Taken)
{
    PLIST_ENTRY List = &Newer->DeviceExt->Polls, Entry = List->Flink;
    PAFD_POLL Poll;

    while (Entry != List)
    {
        Poll = CONTAINING_RECORD(Entry, AFD_POLL, ListEntry);
        Entry = Entry->Flink;
        if (Poll->Exclusive && AfdPollsOverlap(Poll, Newer) && AfdTakePoll(Poll))
            InsertTailList(Taken, &Poll->ListEntry);
    }
}

static VOID NTAPI
AfdCancelPoll(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PAFD_POLL Poll = Irp->Tail.Overlay.DriverContext[0];
    PAFD_DEVICE_EXTENSION DeviceExt = Poll->DeviceExt;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(DeviceObject);

    IoReleaseCancelSpinLock(Irp->CancelIrql);
    KeAcquireSpinLock(&DeviceExt->Lock, &OldIrql);
    AfdUnlinkPoll(Poll);
    KeReleaseSpinLock(&DeviceExt->Lock, OldIrql);
    AfdFinishPoll(Poll, STATUS_CANCELLED);
}

static KDEFERRED_ROUTINE AfdPollTimeout;
static VOID NTAPI
AfdPollTimeout(PKDPC Dpc, PVOID DeferredContext, PVOID SystemArgument1, PVOID SystemArgument2)
{
    PAFD_POLL Poll = DeferredContext;
    PAFD_DEVICE_EXTENSION DeviceExt = Poll->DeviceExt;
    BOOLEAN Taken;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    KeAcquireSpinLock(&DeviceExt->Lock, &OldIrql);
    Taken = Poll->Waits && AfdTakePoll(Poll);
    KeReleaseSpinLock(&DeviceExt->Lock, OldIrql);
    if (Taken)
        AfdFinishPoll(Poll, STATUS_TIMEOUT);
    AfdDropPoll(Poll);
}

static NTSTATUS
AfdQueuePoll(PAFD_POLL Poll, LARGE_INTEGER Timeout)
{
    PIRP Irp = Poll->Irp;

    Irp->Tail.Overlay.DriverContext[0] = Poll;
    (void)IoSetCancelRoutine(Irp, AfdCancelPoll);
    if (Irp->Cancel && IoSetCancelRoutine(Irp, NULL))
        return STATUS_CANCELLED;

    /* If the cancel routine has begun it waits for the lock, and finds the poll in the list */
    IoMarkIrpPending(Irp);
    InsertTailList(&Poll->DeviceExt->Polls, &Poll->ListEntry);
    Poll->Waits = TRUE;
    if (!POLL_WAITS_FOREVER(Timeout))
    {
        Poll->References++;
        KeInitializeTimer(&Poll->Timer);
        KeInitializeDpc(&Poll->Dpc, AfdPollTimeout, Poll);
        KeSetTimer(&Poll->Timer, Timeout, &Poll->Dpc);
    }
    return STATUS_PENDING;
}

NTSTATUS NTAPI
AfdSelect(PDEVICE_OBJECT DeviceObject, PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PAFD_DEVICE_EXTENSION DeviceExt = DeviceObject->DeviceExtension;
    LARGE_INTEGER Timeout;
    LIST_ENTRY Taken;
    NTSTATUS Status;
    PAFD_POLL Poll;
    KIRQL OldIrql;

    Status = AfdCheckPoll(Irp, IrpSp);
    if (NT_SUCCESS(Status))
        Status = AfdCapturePoll(Irp, DeviceObject, &Poll);
    if (!NT_SUCCESS(Status))
    {
        Irp->IoStatus.Status = Status;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
        return Status;
    }

    Timeout = ((PAFD_POLL_INFO)Irp->AssociatedIrp.SystemBuffer)->Timeout;
    InitializeListHead(&Taken);
    KeAcquireSpinLock(&DeviceExt->Lock, &OldIrql);
    if (Poll->Exclusive)
        AfdTakeExclusivePolls(Poll, &Taken);
    if (!AfdAnswerPoll(Poll) && Timeout.QuadPart)
        Status = AfdQueuePoll(Poll, Timeout);
    KeReleaseSpinLock(&DeviceExt->Lock, OldIrql);

    AfdFinishPolls(&Taken);
    if (Status != STATUS_PENDING)
        AfdFinishPoll(Poll, Status);
    return Status;
}

/* Called whenever a socket has something new to tell, and when its last handle is gone */
VOID
AfdAnswerPolls(PAFD_FCB FCB)
{
    PAFD_DEVICE_EXTENSION DeviceExt = FCB->DeviceExt;
    PLIST_ENTRY List = &DeviceExt->Polls, Entry;
    LIST_ENTRY Taken;
    PAFD_POLL Poll;
    KIRQL OldIrql;

    InitializeListHead(&Taken);
    KeAcquireSpinLock(&DeviceExt->Lock, &OldIrql);
    Entry = List->Flink;
    while (Entry != List)
    {
        Poll = CONTAINING_RECORD(Entry, AFD_POLL, ListEntry);
        Entry = Entry->Flink;
        if (AfdPollsFile(Poll, FCB->FileObject) && AfdAnswerPoll(Poll) && AfdTakePoll(Poll))
            InsertTailList(&Taken, &Poll->ListEntry);
    }
    KeReleaseSpinLock(&DeviceExt->Lock, OldIrql);
    AfdFinishPolls(&Taken);
}
