/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reading a partially charged buffered write consumes only its charged quota bytes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/npfs/datasup.c"
#undef NPFS_BUGCHECK_FILE_ID
#include "drivers/filesystems/npfs/readsup.c"
#include <hostrt.h>

NTSTATUS
NTAPI
NpGetClientSecurityContext(IN ULONG NamedPipeEnd,
                           IN PNP_CCB Ccb,
                           IN PETHREAD Thread,
                           IN PSECURITY_CLIENT_CONTEXT *Context)
{
    (void)NamedPipeEnd;
    (void)Ccb;
    (void)Thread;
    *Context = NULL;
    return STATUS_SUCCESS;
}

VOID
NTAPI
NpFreeClientSecurityContext(IN PSECURITY_CLIENT_CONTEXT ClientContext)
{
    (void)ClientContext;
}

VOID
NTAPI
NpCopyClientContext(IN PNP_CCB Ccb,
                    IN PNP_DATA_QUEUE_ENTRY DataQueueEntry)
{
    (void)Ccb;
    (void)DataQueueEntry;
}

static PNP_DATA_QUEUE_ENTRY
FirstDataEntry(IN PNP_DATA_QUEUE Queue)
{
    if (IsListEmpty(&Queue->Queue))
        return NULL;
    return CONTAINING_RECORD(Queue->Queue.Flink,
                             NP_DATA_QUEUE_ENTRY,
                             QueueEntry);
}

static VOID
RunOverQuotaRead(IN ULONG ReadSize)
{
    enum { Quota = 100, WriteSize = 150 };
    UCHAR Source[WriteSize], Destination[WriteSize];
    ULONG ExpectedCharged = WriteSize - ReadSize;
    BOOLEAN ExpectComplete = ExpectedCharged <= Quota;
    NP_DATA_QUEUE Queue;
    NP_CCB Ccb;
    LIST_ENTRY Deferred;
    PNP_DATA_QUEUE_ENTRY Entry;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;
    PIRP Irp;
    ULONG Index;

    if (ExpectedCharged > Quota)
        ExpectedCharged = Quota;

    for (Index = 0; Index < WriteSize; Index++)
        Source[Index] = (UCHAR)(Index + 1);
    memset(Destination, 0, sizeof(Destination));
    memset(&Ccb, 0, sizeof(Ccb));
    InitializeListHead(&Deferred);

    Status = NpInitializeDataQueue(&Queue, Quota);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS,
                   "read %u: queue initialization returned %#x", ReadSize, (unsigned)Status);

    if (!NT_SUCCESS(Status))
        return;

    Irp = IoAllocateIrp(1, FALSE);
    HOST_CHECK_MSG(Irp != NULL, "read %u: the write IRP could not be allocated", ReadSize);
    if (!Irp)
        return;
    IoSetNextIrpStackLocation(Irp);
    Irp->UserBuffer = Source;

    Status = NpAddDataQueueEntry(FILE_PIPE_SERVER_END,
                                 &Ccb,
                                 &Queue,
                                 WriteEntries,
                                 Buffered,
                                 WriteSize,
                                 Irp,
                                 Source,
                                 0);
    Entry = FirstDataEntry(&Queue);
    HOST_CHECK_MSG(Status == STATUS_PENDING,
                   "read %u: the over-quota buffered write returned %#x", ReadSize, (unsigned)Status);
    HOST_CHECK_MSG(Queue.QuotaUsed == Quota,
                   "read %u: the write charged %u of quota %u", ReadSize, Queue.QuotaUsed, (ULONG)Quota);
    HOST_CHECK_MSG(Entry != NULL && Entry->QuotaInEntry == Quota,
                   "read %u: the write entry charged %u bytes",
                   ReadSize, Entry ? Entry->QuotaInEntry : 0);

    if (Status != STATUS_PENDING || !Entry)
        goto Cleanup;

    IoStatus = NpReadDataQueue(&Queue,
                               TRUE,
                               FALSE,
                               Destination,
                               ReadSize,
                               FILE_PIPE_BYTE_STREAM_MODE,
                               &Ccb,
                               &Deferred);
    HOST_CHECK_MSG(IoStatus.Status == STATUS_SUCCESS && IoStatus.Information == ReadSize,
                   "read %u: the peek returned status %#x and %llu bytes",
                   ReadSize, (unsigned)IoStatus.Status, (unsigned long long)IoStatus.Information);
    HOST_CHECK_MSG(Queue.QuotaUsed == Quota && Entry != NULL && Entry->QuotaInEntry == Quota,
                   "read %u: the peek changed quota accounting to queue %u entry %u",
                   ReadSize, Queue.QuotaUsed, Entry ? Entry->QuotaInEntry : 0);

    memset(Destination, 0, sizeof(Destination));
    IoStatus = NpReadDataQueue(&Queue,
                               FALSE,
                               FALSE,
                               Destination,
                               ReadSize,
                               FILE_PIPE_BYTE_STREAM_MODE,
                               &Ccb,
                               &Deferred);
    HOST_CHECK_MSG(IoStatus.Status == STATUS_SUCCESS && IoStatus.Information == ReadSize,
                   "read %u: the read returned status %#x and %llu bytes",
                   ReadSize, (unsigned)IoStatus.Status, (unsigned long long)IoStatus.Information);
    HOST_CHECK_MSG(memcmp(Destination, Source, ReadSize) == 0,
                   "read %u: the read returned different pipe data", ReadSize);

    Entry = FirstDataEntry(&Queue);
    HOST_CHECK_MSG(Queue.QuotaUsed == ExpectedCharged,
                   "read %u: queue quota accounting is %u instead of %u",
                   ReadSize, Queue.QuotaUsed, ExpectedCharged);
    HOST_CHECK_MSG(Entry != NULL && Entry->QuotaInEntry == ExpectedCharged,
                   "read %u: entry quota accounting is %u instead of %u",
                   ReadSize, Entry ? Entry->QuotaInEntry : 0, ExpectedCharged);
    HOST_CHECK_MSG(Queue.ByteOffset == ReadSize,
                   "read %u: the queue byte offset is %u", ReadSize, Queue.ByteOffset);
    HOST_CHECK_MSG(IsListEmpty(&Deferred) == !ExpectComplete,
                   "read %u: the pending write completion state is wrong", ReadSize);
    if (!IsListEmpty(&Deferred))
    {
        HOST_CHECK_MSG(Irp->IoStatus.Status == STATUS_SUCCESS && Irp->IoStatus.Information == WriteSize,
                       "read %u: the completed write returned status %#x and %llu bytes",
                       ReadSize, (unsigned)Irp->IoStatus.Status, (unsigned long long)Irp->IoStatus.Information);
    }

Cleanup:
    while (!IsListEmpty(&Queue.Queue))
        NpRemoveDataQueueEntry(&Queue, FALSE, &Deferred);
    if (!IsListEmpty(&Deferred))
        RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
    IoFreeIrp(Irp);
}

int main(void)
{
    /* One byte consumed: nothing beyond the fully charged quota can be released. */
    RunOverQuotaRead(1);
    /* Exactly the initially charged quota: the 50 remaining bytes fit and the write completes. */
    RunOverQuotaRead(100);
    /* One byte beyond it: only 100 charged bytes may leave the quota accounting. */
    RunOverQuotaRead(101);
    return HOST_CHECK_DONE();
}
