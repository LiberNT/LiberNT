/*
 * PROJECT:     LiberNT SMB client redirector
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The upcall channel of the mini-redirector (IOCTL_SMB2_* handlers)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * The engine (smbc.exe) fetches upcalls with IOCTL_SMB2_READ and completes
 * them with IOCTL_SMB2_WRITE; a caller in the driver queues an upcall and
 * waits for its completion for at most the budget. Modelled on nfs41_upcall
 * and nfs41_downcall (nfs41_driver.c:1536-1576, 1828-1860) and on
 * nfs41_UpcallWaitForReply (:1469-1534).
 */
#define MINIRDR__NAME "Value is ignored, only fact of definition"
#include <rx.h>
#include <windef.h>
#include <winerror.h>
#include <debug.h>

#define MRXSMB_KERNEL
#include "mrxsmb.h"

static LARGE_INTEGER
Smb2RelativeTimeout(ULONG Milliseconds)
{
    LARGE_INTEGER Timeout;

    Timeout.QuadPart = -((LONGLONG)Milliseconds * 10000LL);
    return Timeout;
}

static PSMB2_UPCALL_ENTRY
Smb2AllocateEntry(ULONG DataOffset, ULONG DataCapacity)
{
    PSMB2_UPCALL_ENTRY Entry;
    PVOID Buffer;

    Entry = RxAllocatePoolWithTag(NonPagedPool, sizeof(SMB2_UPCALL_ENTRY), SMB2_POOL_TAG);
    if (Entry == NULL)
        return NULL;

    Buffer = RxAllocatePoolWithTag(NonPagedPool, DataOffset + DataCapacity, SMB2_POOL_TAG);
    if (Buffer == NULL)
    {
        RxFreePool(Entry);
        return NULL;
    }

    RtlZeroMemory(Entry, sizeof(SMB2_UPCALL_ENTRY));
    RtlZeroMemory(Buffer, DataOffset + DataCapacity);
    KeInitializeEvent(&Entry->Done, SynchronizationEvent, FALSE);
    Entry->Buffer = Buffer;
    Entry->DataOffset = DataOffset;
    Entry->DataCapacity = DataCapacity;
    Entry->WaiterPresent = TRUE;
    return Entry;
}

static VOID
Smb2FreeEntry(PSMB2_UPCALL_ENTRY Entry)
{
    RtlSecureZeroMemory(Entry->Buffer, Entry->DataOffset + Entry->DataCapacity);
    RxFreePool(Entry->Buffer);
    RxFreePool(Entry);
}

static VOID
Smb2SetRecord(PSMB2_UPCALL_ENTRY Entry, ULONG Opcode, ULONG DataLength, ULONG TimeoutMs)
{
    PSMB2_UPCALL_HEADER Header = Entry->Buffer;

    Entry->Opcode = Opcode;
    Entry->RecordSize = Entry->DataOffset + DataLength;
    Entry->DataLength = DataLength;

    Header->Size = Entry->RecordSize;
    Header->Version = SMB2_RDR_PROTOCOL_VERSION;
    Header->Opcode = Opcode;
    Header->Data.Offset = Entry->DataOffset;
    Header->Data.Length = DataLength;
    Header->TimeoutMs = TimeoutMs;
    Header->DataCapacity = Entry->DataCapacity;
}

/* Queues an entry for the engine and wakes a reader; the xid is what the completion echoes. An entry whose answer
 * matters is refused when no engine takes it, or when its owner was cancelled before a cancel could find it. */
static NTSTATUS
Smb2ChannelSubmit(PSMB2_CHANNEL Channel, PSMB2_UPCALL_ENTRY Entry, const SMB2_UPCALL_REQUEST *Request)
{
    NTSTATUS Status = STATUS_SUCCESS;

    ExAcquireFastMutex(&Channel->Lock);
    if (Entry->WaiterPresent && (Channel->Stopping || Channel->Gone || Channel->Down))
        Status = STATUS_CONNECTION_DISCONNECTED;
    else if (Request != NULL && Request->OwnerFlags != NULL && (*Request->OwnerFlags & Request->OwnerCancelled) != 0)
        Status = STATUS_CANCELLED;
    if (Status != STATUS_SUCCESS)
    {
        ExReleaseFastMutex(&Channel->Lock);
        return Status;
    }
    Channel->NextXid++;
    Entry->Xid = Channel->NextXid;
    ((PSMB2_UPCALL_HEADER)Entry->Buffer)->Xid = Entry->Xid;
    Entry->State = Smb2EntryQueued;
    InsertTailList(&Channel->Queue, &Entry->ListEntry);
    Channel->QueuedCount++;
    ExReleaseFastMutex(&Channel->Lock);

    KeSetEvent(&Channel->UpcallEvent, IO_NO_INCREMENT, FALSE);
    return STATUS_SUCCESS;
}

/* takes an entry off its list; the channel's lock is held */
static VOID
Smb2ChannelRemove(PSMB2_CHANNEL Channel, PSMB2_UPCALL_ENTRY Entry)
{
    ASSERT(Entry->State == Smb2EntryQueued || Entry->State == Smb2EntryFetched);
    RemoveEntryList(&Entry->ListEntry);
    if (Entry->State == Smb2EntryQueued)
    {
        ASSERT(Channel->QueuedCount != 0);
        Channel->QueuedCount--;
    }
}

/* the server has been asked, or never will be; the channel's lock is held */
static VOID
Smb2ChannelStarted(PSMB2_UPCALL_ENTRY Entry)
{
    if (Entry->Started != NULL)
        KeSetEvent(Entry->Started, IO_NO_INCREMENT, FALSE);
    Entry->Started = NULL;
}

/* Answers an entry that is off its list and releases the channel's lock, which the caller took. A waiter frees the
 * entry as soon as its event is set. */
static VOID
Smb2ChannelFinish(PSMB2_CHANNEL Channel, PSMB2_UPCALL_ENTRY Entry, NTSTATUS Status, ULONG Information, ULONG DataLength)
{
    ASSERT(DataLength <= Entry->DataCapacity);
    Entry->Status = Status;
    Entry->Information = Information;
    Entry->DataLength = DataLength;
    Entry->State = Smb2EntryCompleted;
    Smb2ChannelStarted(Entry);
    if (Entry->WaiterPresent && Entry->Completion == NULL)
    {
        KeSetEvent(&Entry->Done, IO_NO_INCREMENT, FALSE);
        ExReleaseFastMutex(&Channel->Lock);
        return;
    }
    ExReleaseFastMutex(&Channel->Lock);
    if (Entry->Completion != NULL)
        Entry->Completion(Entry->CompletionContext, Status, Information, (PBYTE)Entry->Buffer + Entry->DataOffset, DataLength);
    Smb2FreeEntry(Entry);
}

/* what a waiter reports when its wait ended without a completion */
static NTSTATUS
Smb2MapWaitStatus(ULONG Opcode, NTSTATUS WaitStatus)
{
    if (WaitStatus == STATUS_TIMEOUT)
    {
        if (Opcode == SMB2_OP_CONNECT)
            return STATUS_NETWORK_UNREACHABLE;
        return STATUS_IO_TIMEOUT;
    }
    if (WaitStatus == STATUS_USER_APC || WaitStatus == STATUS_ALERTED)
        return STATUS_CANCELLED;
    return WaitStatus;
}

/* tell the engine the waiter for Xid is gone, when it already fetched that upcall */
static BOOLEAN
Smb2ChannelAnnounceCancel(PSMB2_CHANNEL Channel, ULONGLONG Xid)
{
    PSMB2_UPCALL_ENTRY Entry;
    PSMB2_UPCALL_HEADER Header;
    PSMB2_UPCALL_PARAMS Params;

    Entry = Smb2AllocateEntry(sizeof(SMB2_UPCALL_HEADER) + sizeof(SMB2_UPCALL_PARAMS), 0);
    if (Entry == NULL)
        return FALSE;

    Header = Entry->Buffer;
    Params = (PSMB2_UPCALL_PARAMS)(Header + 1);
    Params->Cancel.Xid = Xid;
    Header->Params.Offset = sizeof(SMB2_UPCALL_HEADER);
    Header->Params.Length = sizeof(SMB2_UPCALL_PARAMS);
    Entry->WaiterPresent = FALSE;
    Smb2SetRecord(Entry, SMB2_OP_CANCEL, 0, 0);
    Smb2ChannelSubmit(Channel, Entry, NULL);
    return TRUE;
}

/*
 * Wait for the completion of a submitted entry. Returns the completion
 * status, or the mapped wait status when the wait ended otherwise: the
 * entry is then taken back from the engine. The caller frees the entry.
 * A CLOSE is not taken back, or the file would stay open on the server: the
 * channel frees it, and *Waiting is NULL.
 */
static NTSTATUS
Smb2ChannelWait(PSMB2_CHANNEL Channel, PSMB2_UPCALL_ENTRY *Waiting, ULONG TimeoutMs, BOOLEAN PagingIo)
{
    PSMB2_UPCALL_ENTRY Entry = *Waiting;
    NTSTATUS status;
    LARGE_INTEGER Timeout;
    BOOLEAN Announce = FALSE;

    Timeout = Smb2RelativeTimeout(TimeoutMs);
    status = KeWaitForSingleObject(&Entry->Done, Executive, PagingIo ? KernelMode : UserMode, FALSE,
                                   TimeoutMs == SMB2_RDR_NO_TIMEOUT ? NULL : &Timeout);
    if (status == STATUS_SUCCESS)
        return Entry->Status;

    ExAcquireFastMutex(&Channel->Lock);
    if (Entry->State == Smb2EntryCompleted)
    {
        /* the engine won the race */
        ExReleaseFastMutex(&Channel->Lock);
        return Entry->Status;
    }
    if (Entry->Opcode == SMB2_OP_CLOSE)
    {
        Entry->WaiterPresent = FALSE;
        *Waiting = NULL;
        ExReleaseFastMutex(&Channel->Lock);
        return Smb2MapWaitStatus(SMB2_OP_CLOSE, status);
    }
    Smb2ChannelRemove(Channel, Entry);
    if (Entry->State == Smb2EntryFetched)
        Announce = TRUE;
    Entry->State = Smb2EntryAbandoned;
    ExReleaseFastMutex(&Channel->Lock);

    if (Announce)
        Smb2ChannelAnnounceCancel(Channel, Entry->Xid);

    return Smb2MapWaitStatus(Entry->Opcode, status);
}

/* complete every entry with Status: STOP, the engine gone, unload */
static VOID
Smb2ChannelDrain(PSMB2_CHANNEL Channel, NTSTATUS Status)
{
    PLIST_ENTRY List;
    PSMB2_UPCALL_ENTRY Entry;

    for (;;)
    {
        ExAcquireFastMutex(&Channel->Lock);
        List = !IsListEmpty(&Channel->Queue) ? &Channel->Queue : &Channel->InFlight;
        if (IsListEmpty(List))
        {
            ASSERT(Channel->QueuedCount == 0);
            ExReleaseFastMutex(&Channel->Lock);
            return;
        }
        Entry = CONTAINING_RECORD(List->Flink, SMB2_UPCALL_ENTRY, ListEntry);
        Smb2ChannelRemove(Channel, Entry);
        Smb2ChannelFinish(Channel, Entry, Status, 0, 0);
    }
}

/* the channel refuses upcalls from here on, and the ones it has are answered */
static VOID
Smb2ChannelRefuse(PSMB2_CHANNEL Channel, PBOOLEAN Reason)
{
    ExAcquireFastMutex(&Channel->Lock);
    *Reason = TRUE;
    ExReleaseFastMutex(&Channel->Lock);
    Smb2ChannelDrain(Channel, STATUS_CONNECTION_DISCONNECTED);
}

NTSTATUS
Smb2ChannelInitialize(PSMB2_CHANNEL Channel)
{
    RtlZeroMemory(Channel, sizeof(SMB2_CHANNEL));
    ExInitializeFastMutex(&Channel->Lock);
    InitializeListHead(&Channel->Queue);
    InitializeListHead(&Channel->InFlight);
    KeInitializeEvent(&Channel->UpcallEvent, SynchronizationEvent, FALSE);
    return STATUS_SUCCESS;
}

VOID
Smb2ChannelEngineGone(PSMB2_CHANNEL Channel)
{
    Smb2ChannelRefuse(Channel, &Channel->Gone);
}

VOID
Smb2ChannelShutdown(PSMB2_CHANNEL Channel)
{
    Smb2ChannelRefuse(Channel, &Channel->Down);
    KeSetEvent(&Channel->UpcallEvent, IO_NO_INCREMENT, FALSE);
}

/* STOP: fail everything, make READ return until the next START, wake a reader */
static VOID
Smb2ChannelStop(PSMB2_CHANNEL Channel)
{
    Smb2ChannelRefuse(Channel, &Channel->Stopping);
    KeSetEvent(&Channel->UpcallEvent, IO_NO_INCREMENT, FALSE);
}

/* IOCTL_SMB2_READ: hand the next upcall to the engine */
static NTSTATUS
Smb2ChannelRead(PSMB2_CHANNEL Channel, PVOID Output, ULONG OutputLength, PULONG Returned)
{
    PLIST_ENTRY ListEntry;
    PSMB2_UPCALL_ENTRY Entry;
    NTSTATUS status;
    ULONG RecordSize;

    for (;;)
    {
        ExAcquireFastMutex(&Channel->Lock);
        if (Channel->Gone)
        {
            ExReleaseFastMutex(&Channel->Lock);
            return STATUS_CANCELLED;
        }
        if (Channel->Stopping || Channel->Down)
        {
            ExReleaseFastMutex(&Channel->Lock);
            return STATUS_DEVICE_NOT_READY;
        }
        if (!IsListEmpty(&Channel->Queue))
            break;
        ExReleaseFastMutex(&Channel->Lock);

        /* as nfs41_upcall: an alertable wait in the engine's own thread (nfs41_driver.c:1564) */
        status = KeWaitForSingleObject(&Channel->UpcallEvent, Executive, UserMode, TRUE, NULL);
        if (status != STATUS_SUCCESS)
            return status;
    }

    ListEntry = RemoveHeadList(&Channel->Queue);
    Channel->QueuedCount--;
    Entry = CONTAINING_RECORD(ListEntry, SMB2_UPCALL_ENTRY, ListEntry);
    RecordSize = Entry->RecordSize;

    /* back to the head until a buffer big enough for the record comes along */
    if (OutputLength < RecordSize)
    {
        InsertHeadList(&Channel->Queue, ListEntry);
        Channel->QueuedCount++;
        ExReleaseFastMutex(&Channel->Lock);
        KeSetEvent(&Channel->UpcallEvent, IO_NO_INCREMENT, FALSE);
        *Returned = RecordSize;
        return STATUS_BUFFER_TOO_SMALL;
    }

    Entry->State = Smb2EntryFetched;
    InsertTailList(&Channel->InFlight, ListEntry);
    RtlCopyMemory(Output, Entry->Buffer, RecordSize);
    if (!Entry->WaiterPresent)
    {
        /* a notice nobody waits for: copied out, done */
        RemoveEntryList(ListEntry);
        Smb2FreeEntry(Entry);
    }
    ExReleaseFastMutex(&Channel->Lock);

    *Returned = RecordSize;
    return STATUS_SUCCESS;
}

/* IOCTL_SMB2_WRITE / IOCTL_SMB2_CANCEL: complete one fetched upcall. STATUS_PENDING says that the server has been asked,
 * and the answer follows */
static NTSTATUS
Smb2ChannelComplete(PSMB2_CHANNEL Channel, ULONGLONG Xid, NTSTATUS Status, ULONG Information,
                    const VOID *Data, ULONG DataLength)
{
    PLIST_ENTRY ListEntry;
    PSMB2_UPCALL_ENTRY Entry;

    ExAcquireFastMutex(&Channel->Lock);
    for (ListEntry = Channel->InFlight.Flink; ListEntry != &Channel->InFlight; ListEntry = ListEntry->Flink)
    {
        Entry = CONTAINING_RECORD(ListEntry, SMB2_UPCALL_ENTRY, ListEntry);
        if (Entry->Xid != Xid)
            continue;

        if (Status == STATUS_PENDING)
        {
            Smb2ChannelStarted(Entry);
            ExReleaseFastMutex(&Channel->Lock);
            return STATUS_SUCCESS;
        }
        Smb2ChannelRemove(Channel, Entry);
        if (DataLength > Entry->DataCapacity)
            DataLength = Entry->DataCapacity;
        if (DataLength != 0)
            RtlCopyMemory((PBYTE)Entry->Buffer + Entry->DataOffset, Data, DataLength);
        Smb2ChannelFinish(Channel, Entry, Status, Information, DataLength);
        return STATUS_SUCCESS;
    }
    ExReleaseFastMutex(&Channel->Lock);

    /* late completion for an abandoned upcall, or an unknown xid: dropped */
    return STATUS_NOT_FOUND;
}

static PSMB2_UPCALL_ENTRY
Smb2ChannelFindOwner(PLIST_ENTRY List, PVOID Owner)
{
    PLIST_ENTRY ListEntry;

    for (ListEntry = List->Flink; ListEntry != List; ListEntry = ListEntry->Flink)
    {
        PSMB2_UPCALL_ENTRY Entry = CONTAINING_RECORD(ListEntry, SMB2_UPCALL_ENTRY, ListEntry);

        if (Entry->Owner == Owner)
            return Entry;
    }
    return NULL;
}

/* Complete every upcall of Owner with Status: the mini-redirector's cancel routine calls this for a
 * request its caller cancelled (the IRP's cancel, CancelIo, or the handle's cleanup). The engine hears of it when it
 * fetched the entry already, and takes the command back from the server. An entry that the engine cancels ends when it
 * has done so. Returns how many there were. */
ULONG
Smb2ChannelCancelOwner(PSMB2_CHANNEL Channel, PVOID Owner, NTSTATUS Status)
{
    PSMB2_UPCALL_ENTRY Entry;
    ULONG Count = 0;

    ASSERT(Owner != NULL);
    for (;; Count++)
    {
        ULONGLONG Xid;
        BOOLEAN Fetched;

        ExAcquireFastMutex(&Channel->Lock);
        Entry = Smb2ChannelFindOwner(&Channel->Queue, Owner);
        if (Entry == NULL)
            Entry = Smb2ChannelFindOwner(&Channel->InFlight, Owner);
        if (Entry == NULL)
        {
            ExReleaseFastMutex(&Channel->Lock);
            return Count;
        }
        Xid = Entry->Xid;
        Fetched = Entry->State == Smb2EntryFetched;
        if (Fetched && Entry->EngineCancels)
        {
            Entry->Owner = NULL;
            ExReleaseFastMutex(&Channel->Lock);
            if (!Smb2ChannelAnnounceCancel(Channel, Xid))
                Smb2ChannelComplete(Channel, Xid, Status, 0, NULL, 0);
            continue;
        }
        Smb2ChannelRemove(Channel, Entry);
        Smb2ChannelFinish(Channel, Entry, Status, 0, 0);
        if (Fetched)
            Smb2ChannelAnnounceCancel(Channel, Xid);
    }
}

static NTSTATUS NTAPI
MrxsmbCallerCancel(PRX_CONTEXT RxContext)
{
    MrxsmbGetDeviceExtension(RxContext, DevExt);

    ASSERT(BooleanFlagOn(RxContext->Flags, RX_CONTEXT_FLAG_CANCELLED));
    Smb2ChannelCancelOwner(&DevExt->Channel, RxContext, STATUS_CANCELLED);
    return STATUS_SUCCESS;
}

/* The upcall ends when the caller cancels its request. For a request that the server may answer to nobody: the engine
 * closes a file that is opened too late. */
VOID
MrxsmbCancelWithCaller(PSMB2_UPCALL_REQUEST Request, PRX_CONTEXT RxContext)
{
    ASSERT(Request->Owner == NULL);
    Request->Owner = RxContext;
    Request->OwnerFlags = &RxContext->Flags;
    Request->OwnerCancelled = RX_CONTEXT_FLAG_CANCELLED;
    RxContext->MRxCancelRoutine = MrxsmbCallerCancel;
    /* pairs with RDBSS, which sets the flag before it looks at the routine */
    KeMemoryBarrier();
}

/* the caller's logon LUID, as nfs41 gets it (nfs41_driver.c:2972-2992) */
NTSTATUS
Smb2GetLogonId(PLUID LogonId)
{
    SECURITY_SUBJECT_CONTEXT SubjectContext;
    NTSTATUS status;

    SeCaptureSubjectContext(&SubjectContext);
    status = SeQueryAuthenticationIdToken(SeQuerySubjectContextToken(&SubjectContext), LogonId);
    SeReleaseSubjectContext(&SubjectContext);
    return status;
}

/* IOCTL_SMB2_ECHO: queue the payload as an ECHO upcall and wait for the engine */
static NTSTATUS
Smb2ChannelEcho(PSMB2_CHANNEL Channel, PVOID SystemBuffer, ULONG InputLength,
                ULONG OutputLength, PULONG Returned)
{
    PSMB2_ECHO_REQUEST Request = SystemBuffer;
    PSMB2_ECHO_REPLY Reply;
    PSMB2_UPCALL_HEADER Header;
    PSMB2_UPCALL_ENTRY Entry;
    NTSTATUS status;
    ULONG PayloadLength, TimeoutMs, ReplySize;

    if (InputLength < sizeof(SMB2_ECHO_REQUEST))
        return STATUS_INVALID_PARAMETER;
    PayloadLength = Request->PayloadLength;
    if (Request->Size < sizeof(SMB2_ECHO_REQUEST) || Request->Size > InputLength ||
        PayloadLength > Request->Size - sizeof(SMB2_ECHO_REQUEST) ||
        PayloadLength > SMB2_RDR_MAX_ECHO_PAYLOAD)
        return STATUS_INVALID_PARAMETER;
    TimeoutMs = Request->TimeoutMs == 0 ? SMB2_RDR_BUDGET_MS : Request->TimeoutMs;

    /* the reply may be longer than the payload: `smbc --status` asks with a short payload
     * and receives the ring of the last upcalls (service.c) */
    Entry = Smb2AllocateEntry(sizeof(SMB2_UPCALL_HEADER), SMB2_RDR_MAX_ECHO_PAYLOAD);
    if (Entry == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Header = Entry->Buffer;
    status = Smb2GetLogonId(&Header->LogonId);
    if (status != STATUS_SUCCESS)
    {
        Smb2FreeEntry(Entry);
        return status;
    }
    RtlCopyMemory(Header + 1, Request + 1, PayloadLength);
    Smb2SetRecord(Entry, SMB2_OP_ECHO, PayloadLength, TimeoutMs);
    *Returned = 0;
    status = Smb2ChannelSubmit(Channel, Entry, NULL);
    if (status == STATUS_SUCCESS)
        status = Smb2ChannelWait(Channel, &Entry, TimeoutMs, FALSE);
    if (status != STATUS_SUCCESS)
    {
        Smb2FreeEntry(Entry);
        return status;
    }

    ReplySize = sizeof(SMB2_ECHO_REPLY) + Entry->DataLength;
    if (OutputLength < ReplySize)
    {
        Smb2FreeEntry(Entry);
        *Returned = ReplySize;
        return STATUS_BUFFER_TOO_SMALL;
    }
    Reply = SystemBuffer; /* METHOD_BUFFERED: the input buffer, consumed above */
    Reply->Size = ReplySize;
    Reply->PayloadLength = Entry->DataLength;
    Reply->Xid = Entry->Xid;
    RtlCopyMemory(Reply + 1, (PBYTE)Entry->Buffer + Entry->DataOffset, Entry->DataLength);
    *Returned = ReplySize;
    Smb2FreeEntry(Entry);
    return STATUS_SUCCESS;
}

/* copy one UTF-16 string region after the parameters; an absent string is an empty region */
static VOID
Smb2PutStringRegion(PSMB2_REGION Region, PCUNICODE_STRING String, PUCHAR Base, PUCHAR *Cursor,
                    ULONG EmptyOffset)
{
    if (String != NULL && String->Length != 0)
    {
        Region->Offset = (ULONG)(*Cursor - Base);
        Region->Length = String->Length;
        RtlCopyMemory(*Cursor, String->Buffer, String->Length);
        *Cursor += String->Length;
    }
    else
    {
        Region->Offset = EmptyOffset;
        Region->Length = 0;
    }
}

/* the record of a mini-redirector callback's upcall: header, the opcode's parameters, the UTF-16 strings, then the
 * data section the completion fills */
static NTSTATUS
Smb2ChannelBuild(const SMB2_UPCALL_REQUEST *Request, PSMB2_UPCALL_ENTRY *Built)
{
    PSMB2_UPCALL_HEADER Header;
    PSMB2_UPCALL_PARAMS Params;
    PSMB2_UPCALL_ENTRY Entry;
    PUCHAR Cursor, Base;
    ULONG StringsLength, DataOffset;
    NTSTATUS status;

    if (Request->DataLength > Request->DataCapacity || Request->DataLength > SMB2_RDR_MAX_DATA ||
        Request->ParamsLength > sizeof(SMB2_UPCALL_PARAMS) ||
        Request->Opcode == SMB2_OP_ECHO || Request->Opcode == SMB2_OP_CANCEL)
        return STATUS_INVALID_PARAMETER;

    StringsLength = 0;
    if (Request->Server != NULL)
        StringsLength += Request->Server->Length;
    if (Request->Share != NULL)
        StringsLength += Request->Share->Length;
    if (Request->Path != NULL)
        StringsLength += Request->Path->Length;
    DataOffset = sizeof(SMB2_UPCALL_HEADER) + sizeof(SMB2_UPCALL_PARAMS) + StringsLength;

    Entry = Smb2AllocateEntry(DataOffset, Request->DataCapacity);
    if (Entry == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Entry->Owner = Request->Owner;
    Entry->Started = Request->Started;
    Entry->EngineCancels = Request->EngineCancels;
    Header = Entry->Buffer;
    Base = Entry->Buffer;
    Params = (PSMB2_UPCALL_PARAMS)(Header + 1);
    Cursor = (PUCHAR)(Params + 1);

    if (Request->LogonId != NULL)
        Header->LogonId = *Request->LogonId;
    else if (!NT_SUCCESS(status = Smb2GetLogonId(&Header->LogonId)))
    {
        Smb2FreeEntry(Entry);
        return status;
    }
    Header->Session = Request->Session;
    Header->Handle = Request->Handle;
    Header->Flags = 0;
    Header->Params.Offset = sizeof(SMB2_UPCALL_HEADER);
    Header->Params.Length = sizeof(SMB2_UPCALL_PARAMS);
    RtlZeroMemory(Params, sizeof(SMB2_UPCALL_PARAMS));
    if (Request->ParamsLength != 0)
        RtlCopyMemory(Params, Request->Params, Request->ParamsLength);
    Smb2PutStringRegion(&Header->Server, Request->Server, Base, &Cursor, DataOffset);
    Smb2PutStringRegion(&Header->Share, Request->Share, Base, &Cursor, DataOffset);
    Smb2PutStringRegion(&Header->Path, Request->Path, Base, &Cursor, DataOffset);
    if (Request->DataLength != 0)
        RtlCopyMemory(Cursor, Request->Data, Request->DataLength);

    Smb2SetRecord(Entry, Request->Opcode, Request->DataLength,
                  Request->TimeoutMs == 0 ? SMB2_RDR_BUDGET_MS : Request->TimeoutMs);
    ASSERT(Entry->RecordSize <= SMB2_RDR_MAX_LONG_RECORD);
    *Built = Entry;
    return STATUS_SUCCESS;
}

/* Raise one upcall and wait for its completion. Returns the completion's status and copies min(completion data,
 * OutputSize) to Output. The caller is at APC_LEVEL or below: paging I/O arrives at APC_LEVEL. */
NTSTATUS
Smb2ChannelUpcall(PSMB2_CHANNEL Channel, const SMB2_UPCALL_REQUEST *Request,
                  PVOID Output, ULONG OutputSize, PULONG OutputLength)
{
    PSMB2_UPCALL_ENTRY Entry;
    NTSTATUS status;
    ULONG Copied;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    *OutputLength = 0;
    status = Smb2ChannelBuild(Request, &Entry);
    if (status != STATUS_SUCCESS)
        return status;
    status = Smb2ChannelSubmit(Channel, Entry, Request);
    if (status == STATUS_SUCCESS)
        status = Smb2ChannelWait(Channel, &Entry, ((PSMB2_UPCALL_HEADER)Entry->Buffer)->TimeoutMs, Request->PagingIo);
    if (!NT_ERROR(status))
    {
        Copied = min(Entry->DataLength, OutputSize);
        if (Copied != 0 && Output != NULL)
            RtlCopyMemory(Output, (PBYTE)Entry->Buffer + Entry->DataOffset, Copied);
        *OutputLength = Copied;
    }
    if (Entry != NULL)
        Smb2FreeEntry(Entry);
    return status;
}

/* Raise one upcall and return: Completion is called once, from here on at any time. When this fails it is not. */
NTSTATUS
Smb2ChannelSend(PSMB2_CHANNEL Channel, const SMB2_UPCALL_REQUEST *Request, PSMB2_UPCALL_COMPLETION Completion, PVOID Context)
{
    PSMB2_UPCALL_ENTRY Entry;
    NTSTATUS status;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(Completion != NULL);
    status = Smb2ChannelBuild(Request, &Entry);
    if (status != STATUS_SUCCESS)
        return status;
    Entry->Completion = Completion;
    Entry->CompletionContext = Context;
    status = Smb2ChannelSubmit(Channel, Entry, Request);
    if (status != STATUS_SUCCESS)
        Smb2FreeEntry(Entry);
    return status;
}

/* IOCTL_SMB2_READ's cancel routine: the engine's thread is exiting (PspExitThread -> IoCancelThreadIo)
 * or the engine cancelled its own reader. The reader is gone, so every upcall it would have served
 * fails now instead of waiting out its budget; then the reader's own request is completed, through its
 * context so that RDBSS releases that too. Runs with the cancel spin lock held, at DISPATCH_LEVEL */
static VOID NTAPI
Smb2ChannelReadCancel(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PSMB2_DEVICE_EXTENSION DevExt = (PSMB2_DEVICE_EXTENSION)((PBYTE)DeviceObject + sizeof(RDBSS_DEVICE_OBJECT));
    PSMB2_CHANNEL Channel = &DevExt->Channel;
    PRX_CONTEXT RxContext;

    IoReleaseCancelSpinLock(Irp->CancelIrql);

    ExAcquireFastMutex(&Channel->Lock);
    RxContext = Channel->ReaderContext;
    Channel->ReaderContext = NULL;
    ExReleaseFastMutex(&Channel->Lock);

    /* the reader has a record already and completes its request itself, which may be gone by now */
    if (RxContext == NULL)
        return;
    KeSetEvent(&Channel->UpcallEvent, IO_NO_INCREMENT, FALSE);

    /* fails every upcall and refuses new ones until the next START; then the reader's own request */
    Smb2ChannelEngineGone(Channel);
    RxCompleteRequest(RxContext, STATUS_CANCELLED);
}

/* what the channel carries belongs to every user: passwords, names and file data */
static BOOLEAN
Smb2IsSystemCaller(PIRP Irp)
{
    SECURITY_SUBJECT_CONTEXT SubjectContext;
    PRIVILEGE_SET Privileges;
    BOOLEAN Held;

    if (Irp->RequestorMode == KernelMode)
        return TRUE;
    RtlZeroMemory(&SubjectContext, sizeof(SubjectContext));
    SubjectContext.PrimaryToken = PsReferencePrimaryToken(IoGetRequestorProcess(Irp));
    Privileges.PrivilegeCount = 1;
    Privileges.Control = PRIVILEGE_SET_ALL_NECESSARY;
    Privileges.Privilege[0].Luid = SeExports->SeTcbPrivilege;
    Privileges.Privilege[0].Attributes = 0;
    Held = SePrivilegeCheck(&Privileges, &SubjectContext, UserMode);
    PsDereferencePrimaryToken(SubjectContext.PrimaryToken);
    return Held;
}

NTSTATUS NTAPI
MrxsmbDeviceControl(PRX_CONTEXT RxContext)
{
    MrxsmbGetDeviceExtension(RxContext, DevExt);
    PLOWIO_CONTEXT LowIo = &RxContext->LowIoContext;
    ULONG Code = LowIo->ParamsFor.FsCtl.FsControlCode;
    PVOID Input = LowIo->ParamsFor.FsCtl.pInputBuffer;
    PVOID Output = LowIo->ParamsFor.FsCtl.pOutputBuffer;
    ULONG InputLength = LowIo->ParamsFor.FsCtl.InputBufferLength;
    ULONG OutputLength = LowIo->ParamsFor.FsCtl.OutputBufferLength;
    PSMB2_CHANNEL Channel = &DevExt->Channel;
    NTSTATUS status;

    /* RDBSS calls this at PASSIVE_LEVEL (rdbss.c:9631, the FSP or the caller's thread):
     * the waits in READ and ECHO need it; checked in debug builds */
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    RxContext->InformationToReturn = 0;

    if (Code != IOCTL_SMB2_VERSION && Code != IOCTL_SMB2_ECHO && !Smb2IsSystemCaller(RxContext->CurrentIrp))
        return STATUS_PRIVILEGE_NOT_HELD;

    switch (Code)
    {
    case IOCTL_SMB2_VERSION:
    {
        PSMB2_VERSION_INFO Info = Output;

        if (OutputLength < sizeof(SMB2_VERSION_INFO))
        {
            RxContext->InformationToReturn = sizeof(SMB2_VERSION_INFO);
            return STATUS_BUFFER_TOO_SMALL;
        }
        if (InputLength != 0)
        {
            PSMB2_VERSION_QUERY Query = Input;
            if (InputLength < sizeof(SMB2_VERSION_QUERY) || Query->Size != sizeof(SMB2_VERSION_QUERY))
                return STATUS_INVALID_PARAMETER;
        }
        Info->Size = sizeof(SMB2_VERSION_INFO);
        Info->Version = SMB2_RDR_PROTOCOL_VERSION;
        Info->State = (ULONG)DevExt->State;
        Info->Flags = DevExt->EngineFileObject != NULL ? SMB2_VERSION_FLAG_ENGINE_ATTACHED : 0;
        RxContext->InformationToReturn = sizeof(SMB2_VERSION_INFO);
        return STATUS_SUCCESS;
    }
    case IOCTL_SMB2_START:
    {
        ULONG Version;
        LONG Previous;

        if (InputLength < sizeof(ULONG))
            return STATUS_INVALID_PARAMETER;
        RtlCopyMemory(&Version, Input, sizeof(Version));
        if (Version != SMB2_RDR_PROTOCOL_VERSION)
            return STATUS_REVISION_MISMATCH;

        switch (DevExt->State)
        {
        case SMB2_RDR_STATE_NOT_STARTED:
            Previous = InterlockedCompareExchange((volatile LONG *)&DevExt->State,
                                                  SMB2_RDR_STATE_STARTING,
                                                  SMB2_RDR_STATE_NOT_STARTED);
            if (Previous != SMB2_RDR_STATE_NOT_STARTED)
                return STATUS_INVALID_DEVICE_STATE;
            /* fall through */
        case SMB2_RDR_STATE_STARTING:
            status = RxStartMinirdr(RxContext, &RxContext->PostRequest);
            if (status == STATUS_REDIRECTOR_STARTED)
                status = STATUS_SUCCESS;
            else if (status == STATUS_PENDING && RxContext->PostRequest == TRUE)
                return STATUS_MORE_PROCESSING_REQUIRED;
            else if (status != STATUS_SUCCESS)
                DevExt->State = SMB2_RDR_STATE_NOT_STARTED;
            break;
        case SMB2_RDR_STATE_STARTED:
            status = STATUS_SUCCESS;
            break;
        default:
            return STATUS_INVALID_DEVICE_STATE;
        }
        if (status != STATUS_SUCCESS)
            return status;
        /* a live engine has a reader again: lift the gone mark the dead one left */
        ExAcquireFastMutex(&Channel->Lock);
        if (Channel->Down)
        {
            ExReleaseFastMutex(&Channel->Lock);
            return STATUS_SHUTDOWN_IN_PROGRESS;
        }
        Channel->Stopping = FALSE;
        Channel->Gone = FALSE;
        ExReleaseFastMutex(&Channel->Lock);
        DevExt->EngineFileObject = RxContext->CurrentIrpSp->FileObject;
        return STATUS_SUCCESS;
    }
    case IOCTL_SMB2_STOP:
        Smb2ChannelStop(Channel);
        DevExt->EngineFileObject = NULL;
        if (DevExt->State == SMB2_RDR_STATE_STARTING)
            return STATUS_INVALID_DEVICE_STATE;
        if (DevExt->State == SMB2_RDR_STATE_NOT_STARTED)
            return STATUS_SUCCESS;
        DevExt->State = SMB2_RDR_STATE_NOT_STARTED;
        status = RxStopMinirdr(RxContext, &RxContext->PostRequest);
        if (status == STATUS_PENDING && RxContext->PostRequest == TRUE)
            return STATUS_MORE_PROCESSING_REQUIRED;
        return status;
    case IOCTL_SMB2_READ:
    {
        ULONG Returned = 0;
        PIRP Irp = RxContext->CurrentIrp;
        PDRIVER_CANCEL CancelRoutine;
        BOOLEAN Cancelled;
        KIRQL CancelIrql;

        if (OutputLength == 0)
            return STATUS_INVALID_PARAMETER;

        /* the reader waits in its own thread. RDBSS's cancel routine only completes a context queued to
         * its file system process, so without one of ours a dying engine (thread exit -> IoCancelThreadIo)
         * could never end this wait, never exit, and its file's IRP_MJ_CLEANUP would never come */
        ExAcquireFastMutex(&Channel->Lock);
        if (Channel->ReaderContext != NULL)
        {
            ExReleaseFastMutex(&Channel->Lock);
            return STATUS_INVALID_DEVICE_STATE;
        }
        Channel->ReaderContext = RxContext;
        ExReleaseFastMutex(&Channel->Lock);
        IoAcquireCancelSpinLock(&CancelIrql);
        IoSetCancelRoutine(Irp, Smb2ChannelReadCancel);
        if (Irp->Cancel)
        {
            CancelRoutine = IoSetCancelRoutine(Irp, NULL);
            if (CancelRoutine != NULL)
            {
                Irp->CancelIrql = CancelIrql;
                CancelRoutine(IoGetCurrentIrpStackLocation(Irp)->DeviceObject, Irp);
                return STATUS_PENDING;
            }
        }
        IoReleaseCancelSpinLock(CancelIrql);

        status = Smb2ChannelRead(Channel, Output, OutputLength, &Returned);

        /* cancelled meanwhile: the routine completes the request, so the IRP is not touched any more */
        ExAcquireFastMutex(&Channel->Lock);
        Cancelled = Channel->ReaderContext != RxContext;
        if (!Cancelled)
            Channel->ReaderContext = NULL;
        ExReleaseFastMutex(&Channel->Lock);
        if (Cancelled)
            return STATUS_PENDING;
        if (IoSetCancelRoutine(Irp, NULL) == NULL)
        {
            /* the routine came too late, and is done with the IRP once it has let the cancel lock go */
            IoAcquireCancelSpinLock(&CancelIrql);
            IoReleaseCancelSpinLock(CancelIrql);
        }
        RxContext->InformationToReturn = Returned;
        return status;
    }
    case IOCTL_SMB2_WRITE:
    {
        PSMB2_COMPLETION Completion = Input;

        if (InputLength < sizeof(SMB2_COMPLETION))
            return STATUS_INVALID_PARAMETER;
        if (Completion->Version != SMB2_RDR_PROTOCOL_VERSION)
            return STATUS_REVISION_MISMATCH;
        if (Completion->Size < sizeof(SMB2_COMPLETION) || Completion->Size > InputLength)
            return STATUS_INVALID_PARAMETER;
        if (Completion->Data.Length != 0 &&
            (Completion->Data.Offset < sizeof(SMB2_COMPLETION) ||
             Completion->Data.Offset > Completion->Size ||
             Completion->Data.Length > Completion->Size - Completion->Data.Offset))
            return STATUS_INVALID_PARAMETER;
        return Smb2ChannelComplete(Channel, Completion->Xid, Completion->Status,
                                   Completion->Information,
                                   (PVOID)((PBYTE)Completion + Completion->Data.Offset),
                                   Completion->Data.Length);
    }
    case IOCTL_SMB2_CANCEL:
    {
        PSMB2_CANCEL_REQUEST Request = Input;

        if (InputLength < sizeof(SMB2_CANCEL_REQUEST) || Request->Size != sizeof(SMB2_CANCEL_REQUEST))
            return STATUS_INVALID_PARAMETER;
        return Smb2ChannelComplete(Channel, Request->Xid, Request->Status, 0, NULL, 0);
    }
    case IOCTL_SMB2_ECHO:
    {
        ULONG Returned = 0;

        status = Smb2ChannelEcho(Channel, Input, InputLength, OutputLength, &Returned);
        RxContext->InformationToReturn = Returned;
        return status;
    }
    case IOCTL_SMB2_FLUSH:
    {
        PSMB2_FLUSH_REQUEST Request = Input;

        if (InputLength < sizeof(SMB2_FLUSH_REQUEST) || Request->Size != sizeof(SMB2_FLUSH_REQUEST) ||
            Request->Drive < L'A' || Request->Drive > L'Z')
            return STATUS_INVALID_PARAMETER;
        MrxsmbFlushDrive(RxContext->RxDeviceObject, Request);
        return STATUS_SUCCESS;
    }
    default:
        return STATUS_INVALID_DEVICE_REQUEST;
    }
}
