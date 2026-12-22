/*
 * PROJECT:     LiberNT SMB client redirector
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     The upcall channel of the mini-redirector (IOCTL_SMB2_* handlers)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * The engine (smbc.exe) fetches upcalls with IOCTL_SMB2_READ and completes
 * them with IOCTL_SMB2_WRITE; a caller in the driver queues an upcall and
 * waits for its completion for at most the budget. Modelled on nfs41_upcall
 * and nfs41_downcall (nfs41_driver.c:1536-1576, 1828-1860) and on
 * nfs41_UpcallWaitForReply (:1469-1534). Design: M1a-channel-design.md 4-7.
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

/* queue an entry for the engine and wake a reader; the xid is what the completion echoes */
static VOID
Smb2ChannelSubmit(PSMB2_CHANNEL Channel, PSMB2_UPCALL_ENTRY Entry)
{
    ExAcquireFastMutex(&Channel->Lock);
    Channel->NextXid++;
    Entry->Xid = Channel->NextXid;
    ((PSMB2_UPCALL_HEADER)Entry->Buffer)->Xid = Entry->Xid;
    Entry->State = Smb2EntryQueued;
    InsertTailList(&Channel->Queue, &Entry->ListEntry);
    Channel->QueuedCount++;
    ExReleaseFastMutex(&Channel->Lock);

    KeSetEvent(&Channel->UpcallEvent, IO_NO_INCREMENT, FALSE);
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
static VOID
Smb2ChannelAnnounceCancel(PSMB2_CHANNEL Channel, ULONGLONG Xid)
{
    PSMB2_UPCALL_ENTRY Entry;
    PSMB2_UPCALL_HEADER Header;
    PSMB2_UPCALL_PARAMS Params;

    Entry = Smb2AllocateEntry(sizeof(SMB2_UPCALL_HEADER) + sizeof(SMB2_UPCALL_PARAMS), 0);
    if (Entry == NULL)
        return;

    Header = Entry->Buffer;
    Params = (PSMB2_UPCALL_PARAMS)(Header + 1);
    Params->Cancel.Xid = Xid;
    Header->Params.Offset = sizeof(SMB2_UPCALL_HEADER);
    Header->Params.Length = sizeof(SMB2_UPCALL_PARAMS);
    Entry->WaiterPresent = FALSE;
    Smb2SetRecord(Entry, SMB2_OP_CANCEL, 0, 0);
    Smb2ChannelSubmit(Channel, Entry);
}

/*
 * Wait for the completion of a submitted entry. Returns the completion
 * status, or the mapped wait status when the wait ended otherwise: the
 * entry is then taken back from the engine. The caller frees the entry.
 */
static NTSTATUS
Smb2ChannelWait(PSMB2_CHANNEL Channel, PSMB2_UPCALL_ENTRY Entry, ULONG TimeoutMs, BOOLEAN PagingIo)
{
    NTSTATUS status;
    LARGE_INTEGER Timeout;
    BOOLEAN Announce = FALSE;

    Timeout = Smb2RelativeTimeout(TimeoutMs);
    status = KeWaitForSingleObject(&Entry->Done, Executive, PagingIo ? KernelMode : UserMode, FALSE, &Timeout);
    if (status == STATUS_SUCCESS)
        return Entry->Status;

    ExAcquireFastMutex(&Channel->Lock);
    if (Entry->State == Smb2EntryCompleted)
    {
        /* the engine won the race */
        ExReleaseFastMutex(&Channel->Lock);
        return Entry->Status;
    }
    RemoveEntryList(&Entry->ListEntry);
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
    PLIST_ENTRY ListEntry;
    PSMB2_UPCALL_ENTRY Entry;

    for (;;)
    {
        ExAcquireFastMutex(&Channel->Lock);
        ListEntry = NULL;
        if (!IsListEmpty(&Channel->Queue))
            ListEntry = RemoveHeadList(&Channel->Queue);
        else if (!IsListEmpty(&Channel->InFlight))
            ListEntry = RemoveHeadList(&Channel->InFlight);
        if (ListEntry == NULL)
        {
            Channel->QueuedCount = 0;
            ExReleaseFastMutex(&Channel->Lock);
            return;
        }
        Entry = CONTAINING_RECORD(ListEntry, SMB2_UPCALL_ENTRY, ListEntry);
        if (!Entry->WaiterPresent)
        {
            ExReleaseFastMutex(&Channel->Lock);
            Smb2FreeEntry(Entry);
            continue;
        }
        Entry->Status = Status;
        Entry->Information = 0;
        Entry->DataLength = 0;
        Entry->State = Smb2EntryCompleted;
        KeSetEvent(&Entry->Done, IO_NO_INCREMENT, FALSE);
        ExReleaseFastMutex(&Channel->Lock);
    }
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
    Smb2ChannelDrain(Channel, STATUS_CONNECTION_DISCONNECTED);

    /* nothing serves the channel until the next START: refuse new upcalls instead of letting each
     * wait its budget */
    ExAcquireFastMutex(&Channel->Lock);
    Channel->Gone = TRUE;
    ExReleaseFastMutex(&Channel->Lock);
}

/* STOP: fail everything, make READ return until the next START, wake a reader */
static VOID
Smb2ChannelStop(PSMB2_CHANNEL Channel)
{
    Smb2ChannelDrain(Channel, STATUS_CONNECTION_DISCONNECTED);

    ExAcquireFastMutex(&Channel->Lock);
    Channel->Stopping = TRUE;
    ExReleaseFastMutex(&Channel->Lock);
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
        if (Channel->Stopping)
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

/* IOCTL_SMB2_WRITE / IOCTL_SMB2_CANCEL: complete one fetched upcall */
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

        RemoveEntryList(ListEntry);
        if (!Entry->WaiterPresent)
        {
            ExReleaseFastMutex(&Channel->Lock);
            Smb2FreeEntry(Entry);
            return STATUS_SUCCESS;
        }

        if (DataLength > Entry->DataCapacity)
            DataLength = Entry->DataCapacity;
        if (DataLength != 0)
            RtlCopyMemory((PBYTE)Entry->Buffer + Entry->DataOffset, Data, DataLength);
        Entry->Status = Status;
        Entry->Information = Information;
        Entry->DataLength = DataLength;
        Entry->State = Smb2EntryCompleted;
        KeSetEvent(&Entry->Done, IO_NO_INCREMENT, FALSE);
        ExReleaseFastMutex(&Channel->Lock);
        return STATUS_SUCCESS;
    }
    ExReleaseFastMutex(&Channel->Lock);

    /* late completion for an abandoned upcall, or an unknown xid: dropped */
    return STATUS_NOT_FOUND;
}

/* Complete every in-flight upcall of Owner with STATUS_CANCELLED: the mini-redirector's cancel routine
 * calls this for a request its caller cancelled (the IRP's cancel, CancelIo, or the handle's cleanup);
 * the waiter returns STATUS_CANCELLED at once. An entry the engine already fetched is announced
 * cancelled, as a wait that ran out is (Smb2ChannelWait), so the engine drops its late answer. The
 * entries are gone when this returns; the owner's own completion does the rest. Returns how many. */
ULONG
Smb2ChannelCancelOwner(PSMB2_CHANNEL Channel, PVOID Owner)
{
    PLIST_ENTRY ListEntry, Next;
    PSMB2_UPCALL_ENTRY Entry;
    ULONGLONG Announced[8];
    ULONG Count = 0, Announce = 0, i;

    ExAcquireFastMutex(&Channel->Lock);
    for (ListEntry = Channel->InFlight.Flink; ListEntry != &Channel->InFlight; ListEntry = Next)
    {
        Next = ListEntry->Flink;
        Entry = CONTAINING_RECORD(ListEntry, SMB2_UPCALL_ENTRY, ListEntry);
        if (Entry->Owner != Owner)
            continue;
        RemoveEntryList(ListEntry);
        if (Entry->State == Smb2EntryFetched && Announce < 8)
            Announced[Announce++] = Entry->Xid;
        Entry->Status = STATUS_CANCELLED;
        Entry->Information = 0;
        Entry->DataLength = 0;
        Entry->State = Smb2EntryCompleted;
        KeSetEvent(&Entry->Done, IO_NO_INCREMENT, FALSE);
        Count++;
    }
    ExReleaseFastMutex(&Channel->Lock);
    for (i = 0; i < Announce; i++)
        Smb2ChannelAnnounceCancel(Channel, Announced[i]);
    return Count;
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
    Smb2ChannelSubmit(Channel, Entry);

    status = Smb2ChannelWait(Channel, Entry, TimeoutMs, FALSE);
    *Returned = 0;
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

/*
 * Raise one upcall for a mini-redirector callback and wait for its completion
 * (design section 6): the record is header, the opcode's parameters, the
 * UTF-16 strings, then the data section the completion fills. Returns the
 * completion's status and copies min(completion data, OutputSize) to Output.
 * The wait is the bounded one of Smb2ChannelWait, so the caller must be at
 * APC_LEVEL or below: paging I/O arrives at APC_LEVEL.
 */
NTSTATUS
Smb2ChannelUpcall(PSMB2_CHANNEL Channel, const SMB2_UPCALL_REQUEST *Request,
                  PVOID Output, ULONG OutputSize, PULONG OutputLength)
{
    PSMB2_UPCALL_HEADER Header;
    PSMB2_UPCALL_PARAMS Params;
    PSMB2_UPCALL_ENTRY Entry;
    PUCHAR Cursor, Base;
    ULONG StringsLength, DataOffset, TimeoutMs, Copied;
    NTSTATUS status;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    *OutputLength = 0;
    if (Request->DataLength > Request->DataCapacity ||
        Request->ParamsLength > sizeof(SMB2_UPCALL_PARAMS) ||
        Request->Opcode == SMB2_OP_ECHO || Request->Opcode == SMB2_OP_CANCEL)
        return STATUS_INVALID_PARAMETER;

    ExAcquireFastMutex(&Channel->Lock);
    if (Channel->Stopping || Channel->Gone)
    {
        /* the engine left through STOP or is gone: nothing fetches records until the next START, so
         * answer as the drain answers (A5.5) instead of waiting the budget */
        DPRINT1("mrxsmb: %lu refused: the engine left (%s)\n", Request->Opcode,
                Channel->Stopping ? "STOP" : "gone");
        ExReleaseFastMutex(&Channel->Lock);
        return STATUS_CONNECTION_DISCONNECTED;
    }
    ExReleaseFastMutex(&Channel->Lock);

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

    TimeoutMs = Request->TimeoutMs == 0 ? SMB2_RDR_BUDGET_MS : Request->TimeoutMs;
    Smb2SetRecord(Entry, Request->Opcode, Request->DataLength, TimeoutMs);
    Smb2ChannelSubmit(Channel, Entry);

    status = Smb2ChannelWait(Channel, Entry, TimeoutMs, Request->PagingIo);
    if (status != STATUS_SUCCESS)
    {
        Smb2FreeEntry(Entry);
        return status;
    }

    Copied = Entry->DataLength;
    if (Copied > OutputSize)
        Copied = OutputSize;
    if (Copied != 0 && Output != NULL)
        RtlCopyMemory(Output, Base + Entry->DataOffset, Copied);
    *OutputLength = Copied;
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
        KIRQL CancelIrql;

        if (OutputLength == 0)
            return STATUS_INVALID_PARAMETER;

        /* the reader waits in its own thread. RDBSS's cancel routine only completes a context queued to
         * its file system process, so without one of ours a dying engine (thread exit -> IoCancelThreadIo)
         * could never end this wait, never exit, and its file's IRP_MJ_CLEANUP would never come */
        ExAcquireFastMutex(&Channel->Lock);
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

        /* cancelled meanwhile: the routine completed the request, so the IRP is not touched any more */
        if (IoSetCancelRoutine(Irp, NULL) == NULL)
            return STATUS_PENDING;
        ExAcquireFastMutex(&Channel->Lock);
        Channel->ReaderContext = NULL;
        ExReleaseFastMutex(&Channel->Lock);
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
    default:
        return STATUS_INVALID_DEVICE_REQUEST;
    }
}
