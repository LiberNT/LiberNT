/*
 * PROJECT:     LiberNT Multiple UNC Provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sends the requests on a file opened through the link of a provider to that provider
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mup.h"

#define MUP_FORWARD_BUCKETS 64

typedef struct _MUP_FORWARD
{
    LIST_ENTRY Links;
    PFILE_OBJECT FileObject;
    PMUP_PROVIDER Provider;
} MUP_FORWARD, *PMUP_FORWARD;

static KSPIN_LOCK MupForwardLock;
static LIST_ENTRY MupForwardBuckets[MUP_FORWARD_BUCKETS];

CODE_SEG("INIT")
VOID
MupInitializeForwarding(VOID)
{
    ULONG i;

    KeInitializeSpinLock(&MupForwardLock);
    for (i = 0; i < MUP_FORWARD_BUCKETS; ++i)
    {
        InitializeListHead(&MupForwardBuckets[i]);
    }
}

static
PLIST_ENTRY
MupForwardBucket(
    _In_ PFILE_OBJECT FileObject)
{
    return &MupForwardBuckets[((ULONG_PTR)FileObject >> 6) % MUP_FORWARD_BUCKETS];
}

static
PMUP_FORWARD
MupFindForward(
    _In_ PFILE_OBJECT FileObject)
{
    PLIST_ENTRY Bucket = MupForwardBucket(FileObject), Entry;
    PMUP_FORWARD Forward;

    for (Entry = Bucket->Flink; Entry != Bucket; Entry = Entry->Flink)
    {
        Forward = CONTAINING_RECORD(Entry, MUP_FORWARD, Links);
        if (Forward->FileObject == FileObject)
        {
            return Forward;
        }
    }

    return NULL;
}

static
PMUP_PROVIDER
MupGetForwardedProvider(
    _In_ PFILE_OBJECT FileObject)
{
    PMUP_PROVIDER Provider = NULL;
    PMUP_FORWARD Forward;
    KIRQL OldIrql;

    KeAcquireSpinLock(&MupForwardLock, &OldIrql);
    Forward = MupFindForward(FileObject);
    if (Forward != NULL)
    {
        Provider = Forward->Provider;
    }
    KeReleaseSpinLock(&MupForwardLock, OldIrql);

    return Provider;
}

PMUP_PROVIDER
MupAcquireForwardedProvider(
    _In_ PFILE_OBJECT FileObject)
{
    PMUP_PROVIDER Provider = MupGetForwardedProvider(FileObject);

    if (Provider != NULL)
    {
        InterlockedIncrement(&Provider->References);
    }

    return Provider;
}

static
PMUP_PROVIDER
MupRemoveForward(
    _In_ PFILE_OBJECT FileObject)
{
    PMUP_PROVIDER Provider = NULL;
    PMUP_FORWARD Forward;
    KIRQL OldIrql;

    KeAcquireSpinLock(&MupForwardLock, &OldIrql);
    Forward = MupFindForward(FileObject);
    if (Forward != NULL)
    {
        RemoveEntryList(&Forward->Links);
        Provider = Forward->Provider;
    }
    KeReleaseSpinLock(&MupForwardLock, OldIrql);

    if (Forward != NULL)
    {
        ExFreePoolWithTag(Forward, TAG_MUP);
    }

    return Provider;
}

static
VOID
MupForwardAndWait(
    _In_ PMUP_PROVIDER Provider,
    _In_ PIRP Irp)
{
    /* TODO: send the requests to the top of the provider's device stack */
    if (!IoForwardIrpSynchronously(Provider->DeviceObject, Irp))
    {
        Irp->IoStatus.Status = STATUS_INSUFFICIENT_RESOURCES;
        Irp->IoStatus.Information = 0;
    }
}

NTSTATUS
MupForwardCreate(
    _In_ PMUP_PROVIDER Provider,
    _In_ PIRP Irp)
{
    PFILE_OBJECT FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    PMUP_FORWARD Forward;
    NTSTATUS Status;
    KIRQL OldIrql;

    PAGED_CODE();

    Forward = ExAllocatePool2(POOL_FLAG_NON_PAGED, sizeof(*Forward), TAG_MUP);
    if (Forward == NULL)
    {
        MupReleaseProvider(Provider);
        return MupCompleteRequest(Irp, STATUS_INSUFFICIENT_RESOURCES, 0);
    }

    MupForwardAndWait(Provider, Irp);
    Status = Irp->IoStatus.Status;
    if (NT_SUCCESS(Status) && Status != STATUS_REPARSE)
    {
        Forward->FileObject = FileObject;
        Forward->Provider = Provider;

        KeAcquireSpinLock(&MupForwardLock, &OldIrql);
        ASSERT(MupFindForward(FileObject) == NULL);
        InsertTailList(MupForwardBucket(FileObject), &Forward->Links);
        KeReleaseSpinLock(&MupForwardLock, OldIrql);
    }
    else
    {
        ExFreePoolWithTag(Forward, TAG_MUP);
        MupReleaseProvider(Provider);
    }

    return MupCompleteRequest(Irp, Status, Irp->IoStatus.Information);
}

NTSTATUS
MupCreateThroughLink(
    _In_ PIRP Irp)
{
    PUNICODE_STRING FileName = &IoGetCurrentIrpStackLocation(Irp)->FileObject->FileName;
    USHORT Index = 2, Count = FileName->Length / sizeof(WCHAR);
    UNICODE_STRING ShortName;
    PMUP_PROVIDER Provider;

    PAGED_CODE();
    ASSERT(Count >= 2 && FileName->Buffer[0] == L'\\' && FileName->Buffer[1] == L';');

    while (Index < Count && FileName->Buffer[Index] != L'\\')
    {
        ++Index;
    }

    ShortName.Buffer = &FileName->Buffer[2];
    ShortName.Length = (Index - 2) * sizeof(WCHAR);
    ShortName.MaximumLength = ShortName.Length;
    Provider = MupAcquireLinkedProvider(&ShortName);
    if (Provider == NULL)
    {
        return MupCompleteRequest(Irp, STATUS_OBJECT_PATH_INVALID, 0);
    }

    FileName->Length = (Count - Index) * sizeof(WCHAR);
    RtlMoveMemory(FileName->Buffer, &FileName->Buffer[Index], FileName->Length);

    return MupForwardCreate(Provider, Irp);
}

NTSTATUS
MupForwardRequest(
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PMUP_PROVIDER Provider;

    if (Stack->MajorFunction == IRP_MJ_CLOSE)
    {
        Provider = MupRemoveForward(Stack->FileObject);
        if (Provider != NULL)
        {
            MupForwardAndWait(Provider, Irp);
            MupReleaseProvider(Provider);
            return MupCompleteRequest(Irp, Irp->IoStatus.Status, Irp->IoStatus.Information);
        }
    }
    else
    {
        Provider = MupGetForwardedProvider(Stack->FileObject);
        if (Provider != NULL)
        {
            IoSkipCurrentIrpStackLocation(Irp);
            return IoCallDriver(Provider->DeviceObject, Irp);
        }
    }

    return MupCompleteRequest(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
}
