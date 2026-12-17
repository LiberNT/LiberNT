/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Default allocator
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ksp.h"

#define KSP_ALLOCATOR_TAG 'lAsK'

typedef struct _KSP_ALLOCATOR
{
    KSOBJECT_HEADER Header;
    KSSTREAMALLOCATOR_STATUS Status;
    KSPIN_LOCK Lock;
    LIST_ENTRY Requests;
    LIST_ENTRY Events;
    KSPIN_LOCK EventsLock;
    PVOID Context;
    PFNKSDEFAULTALLOCATE Allocate;
    PFNKSDEFAULTFREE Free;
    PFNKSDELETEALLOCATOR Delete;
} KSP_ALLOCATOR, *PKSP_ALLOCATOR;

static
PKSP_ALLOCATOR
KspAllocatorFromFile(
    _In_ PFILE_OBJECT FileObject)
{
    ASSERT(FileObject->FsContext != NULL);
    return FileObject->FsContext;
}

static
PVOID
NTAPI
KspAllocateFromPool(
    _In_ PVOID Context)
{
    PKSALLOCATOR_FRAMING Framing = &((PKSP_ALLOCATOR)Context)->Status.Framing;
    SIZE_T Size = Framing->FrameSize;

    /* Only an allocation of a page or more is aligned to a page */
    if (Framing->FileAlignment >= MEMORY_ALLOCATION_ALIGNMENT)
        Size = max(Size, PAGE_SIZE);
    return ExAllocatePoolWithTag(Framing->PoolType, Size, KSP_ALLOCATOR_TAG);
}

static
VOID
NTAPI
KspFreeToPool(
    _In_ PVOID Context,
    _In_ PVOID Buffer)
{
    UNREFERENCED_PARAMETER(Context);

    ExFreePoolWithTag(Buffer, KSP_ALLOCATOR_TAG);
}

/* Frames with no limit on their number come straight from the allocate routine */
static
BOOLEAN
KspReserveFrame(
    _In_ PKSP_ALLOCATOR Allocator)
{
    BOOLEAN Reserved;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Allocator->Lock, &OldIrql);
    Reserved = Allocator->Status.Framing.Frames == 0 || Allocator->Status.AllocatedFrames < Allocator->Status.Framing.Frames;
    if (Reserved)
        Allocator->Status.AllocatedFrames++;
    KeReleaseSpinLock(&Allocator->Lock, OldIrql);
    return Reserved;
}

static
VOID
KspUnreserveFrame(
    _In_ PKSP_ALLOCATOR Allocator)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&Allocator->Lock, &OldIrql);
    ASSERT(Allocator->Status.AllocatedFrames > 0);
    Allocator->Status.AllocatedFrames--;
    KeReleaseSpinLock(&Allocator->Lock, OldIrql);
}

static
VOID
KspCompleteAllocate(
    _In_ PIRP Irp,
    _In_ PVOID Frame)
{
    *(PVOID *)Irp->AssociatedIrp.SystemBuffer = Frame;
    Irp->IoStatus.Information = sizeof(PVOID);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static
NTSTATUS
NTAPI
KspFileAllocateFrame(
    _In_ PFILE_OBJECT FileObject,
    _Outptr_ PVOID *Frame)
{
    PKSP_ALLOCATOR Allocator = KspAllocatorFromFile(FileObject);

    *Frame = NULL;
    if (!KspReserveFrame(Allocator))
        return STATUS_DEVICE_NOT_READY;
    *Frame = Allocator->Allocate(Allocator->Context);
    if (*Frame != NULL)
        return STATUS_SUCCESS;
    KspUnreserveFrame(Allocator);
    return STATUS_INSUFFICIENT_RESOURCES;
}

/* A frame that comes back goes to the oldest request that waits for one, and only then to its pool */
static
VOID
NTAPI
KspFileFreeFrame(
    _In_ PFILE_OBJECT FileObject,
    _In_ PVOID Frame)
{
    PKSP_ALLOCATOR Allocator = KspAllocatorFromFile(FileObject);
    PIRP Irp;

    Irp = KsRemoveIrpFromCancelableQueue(&Allocator->Requests, &Allocator->Lock, KsListEntryHead, KsAcquireAndRemove);
    if (Irp != NULL)
    {
        KspCompleteAllocate(Irp, Frame);
        return;
    }
    Allocator->Free(Allocator->Context, Frame);
    KspUnreserveFrame(Allocator);
    KsGenerateEventList(NULL, KSEVENT_STREAMALLOCATOR_FREEFRAME, &Allocator->Events, KSEVENTS_SPINLOCK, &Allocator->EventsLock);
}

static
NTSTATUS
NTAPI
KspAllocateFrameMethod(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    PFILE_OBJECT FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    PKSP_ALLOCATOR Allocator = KspAllocatorFromFile(FileObject);
    PVOID Frame = NULL;

    UNREFERENCED_PARAMETER(Request);

    if (Irp->RequestorMode != KernelMode)
        return STATUS_INVALID_DEVICE_REQUEST;
    ASSERT(Data == Irp->AssociatedIrp.SystemBuffer);

    if (KspReserveFrame(Allocator))
    {
        Frame = Allocator->Allocate(Allocator->Context);
        if (Frame == NULL)
        {
            KspUnreserveFrame(Allocator);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        *(PVOID *)Data = Frame;
        Irp->IoStatus.Information = sizeof(PVOID);
        return STATUS_SUCCESS;
    }

    IoMarkIrpPending(Irp);
    KsAddIrpToCancelableQueue(&Allocator->Requests, &Allocator->Lock, Irp, KsListEntryTail, NULL);

    /* A frame can have come back before the request was in the queue */
    if (!KspReserveFrame(Allocator))
        return STATUS_PENDING;
    Irp = KsRemoveIrpFromCancelableQueue(&Allocator->Requests, &Allocator->Lock, KsListEntryHead, KsAcquireAndRemove);
    if (Irp != NULL)
        Frame = Allocator->Allocate(Allocator->Context);
    if (Frame == NULL)
        KspUnreserveFrame(Allocator);
    if (Irp != NULL && Frame != NULL)
        KspCompleteAllocate(Irp, Frame);
    else if (Irp != NULL)
        KspCompleteIrp(Irp, STATUS_INSUFFICIENT_RESOURCES);
    return STATUS_PENDING;
}

static
NTSTATUS
NTAPI
KspFreeFrameMethod(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    UNREFERENCED_PARAMETER(Request);

    if (Irp->RequestorMode != KernelMode)
        return STATUS_INVALID_DEVICE_REQUEST;
    KspFileFreeFrame(IoGetCurrentIrpStackLocation(Irp)->FileObject, *(PVOID *)Data);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
KspGetAllocatorFunctions(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    PKSSTREAMALLOCATOR_FUNCTIONTABLE Functions = Data;

    UNREFERENCED_PARAMETER(Request);

    if (Irp->RequestorMode != KernelMode)
        return STATUS_INVALID_DEVICE_REQUEST;
    Functions->AllocateFrame = KspFileAllocateFrame;
    Functions->FreeFrame = KspFileFreeFrame;
    Irp->IoStatus.Information = sizeof(*Functions);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
KspGetAllocatorStatus(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    PKSP_ALLOCATOR Allocator = KspAllocatorFromFile(IoGetCurrentIrpStackLocation(Irp)->FileObject);
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(Request);

    KeAcquireSpinLock(&Allocator->Lock, &OldIrql);
    *(PKSSTREAMALLOCATOR_STATUS)Data = Allocator->Status;
    KeReleaseSpinLock(&Allocator->Lock, OldIrql);
    Irp->IoStatus.Information = sizeof(KSSTREAMALLOCATOR_STATUS);
    return STATUS_SUCCESS;
}

static DEFINE_KSMETHOD_ALLOCATORSET(KspAllocatorMethods, KspAllocateFrameMethod, KspFreeFrameMethod);

static DEFINE_KSMETHOD_SET_TABLE(KspAllocatorMethodSets)
{
    DEFINE_KSMETHOD_SET(&KSMETHODSETID_StreamAllocator, SIZEOF_ARRAY(KspAllocatorMethods), KspAllocatorMethods, 0, NULL)
};

static DEFINE_KSPROPERTY_ALLOCATORSET(KspAllocatorProperties, KspGetAllocatorFunctions, KspGetAllocatorStatus);

static DEFINE_KSPROPERTY_SET_TABLE(KspAllocatorPropertySets)
{
    DEFINE_KSPROPERTY_SET(&KSPROPSETID_StreamAllocator, SIZEOF_ARRAY(KspAllocatorProperties), KspAllocatorProperties, 0, NULL)
};

static DEFINE_KSEVENT_TABLE(KspAllocatorEvents)
{
    DEFINE_KSEVENT_ITEM(KSEVENT_STREAMALLOCATOR_FREEFRAME, sizeof(KSEVENTDATA), 0, NULL, NULL, NULL)
};

static DEFINE_KSEVENT_SET_TABLE(KspAllocatorEventSets)
{
    DEFINE_KSEVENT_SET(&KSEVENTSETID_StreamAllocator, SIZEOF_ARRAY(KspAllocatorEvents), KspAllocatorEvents)
};

static
NTSTATUS
NTAPI
KspAllocatorIoControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PKSP_ALLOCATOR Allocator = KspAllocatorFromFile(IoGetCurrentIrpStackLocation(Irp)->FileObject);
    NTSTATUS Status;

    switch (IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.IoControlCode)
    {
        case IOCTL_KS_PROPERTY:
            Status = KsPropertyHandler(Irp, SIZEOF_ARRAY(KspAllocatorPropertySets), KspAllocatorPropertySets);
            break;
        case IOCTL_KS_METHOD:
            Status = KsMethodHandler(Irp, SIZEOF_ARRAY(KspAllocatorMethodSets), KspAllocatorMethodSets);
            break;
        case IOCTL_KS_ENABLE_EVENT:
            Status = KsEnableEvent(Irp, SIZEOF_ARRAY(KspAllocatorEventSets), KspAllocatorEventSets, &Allocator->Events,
                                   KSEVENTS_SPINLOCK, &Allocator->EventsLock);
            break;
        case IOCTL_KS_DISABLE_EVENT:
            Status = KsDisableEvent(Irp, &Allocator->Events, KSEVENTS_SPINLOCK, &Allocator->EventsLock);
            break;
        default:
            return KsDefaultDeviceIoCompletion(DeviceObject, Irp);
    }
    if (Status == STATUS_PENDING)
        return Status;
    return KspCompleteIrp(Irp, Status);
}

static
NTSTATUS
NTAPI
KspAllocatorClose(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PFILE_OBJECT FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    PKSP_ALLOCATOR Allocator = KspAllocatorFromFile(FileObject);

    UNREFERENCED_PARAMETER(DeviceObject);

    /* Every request references the file, so that none is left here */
    ASSERT(IsListEmpty(&Allocator->Requests));
    KsFreeEventList(FileObject, &Allocator->Events, KSEVENTS_SPINLOCK, &Allocator->EventsLock);
    if (Allocator->Delete != NULL)
        Allocator->Delete(Allocator->Context);
    KsFreeObjectHeader(Allocator->Header);
    ExFreePoolWithTag(Allocator, KSP_ALLOCATOR_TAG);
    return KspCompleteIrp(Irp, STATUS_SUCCESS);
}

static const KSDISPATCH_TABLE KspAllocatorDispatch =
{
    KspAllocatorIoControl,
    KsDispatchInvalidDeviceRequest,
    KsDispatchInvalidDeviceRequest,
    KsDispatchInvalidDeviceRequest,
    KspAllocatorClose,
    KsDispatchQuerySecurity,
    KsDispatchSetSecurity,
    KsDispatchFastIoDeviceControlFailure,
    KsDispatchFastReadFailure,
    KsDispatchFastReadFailure
};

/* The framing comes from whoever opens the allocator, user mode included */
static
NTSTATUS
KspCheckFraming(
    _Inout_ PKSALLOCATOR_FRAMING Framing,
    _In_ BOOLEAN External)
{
    ULONG Shift;

    if (Framing->FileAlignment > PAGE_SIZE - 1)
        return STATUS_INVALID_PARAMETER;

    /* A value that is no mask stands for the next one that is */
    for (Shift = 1; Shift < 16; Shift <<= 1)
        Framing->FileAlignment |= Framing->FileAlignment >> Shift;
    ASSERT((Framing->FileAlignment & (Framing->FileAlignment + 1)) == 0);
    if (External)
        return STATUS_SUCCESS;
    if (Framing->FrameSize == 0)
        return STATUS_INVALID_PARAMETER;

    switch (Framing->PoolType)
    {
        case PagedPool:
        case PagedPoolCacheAligned:
        case NonPagedPoolNx:
        case NonPagedPoolNxCacheAligned:
            return STATUS_SUCCESS;
        case NonPagedPool:
            Framing->PoolType = NonPagedPoolNx;
            return STATUS_SUCCESS;
        case NonPagedPoolCacheAligned:
            Framing->PoolType = NonPagedPoolNxCacheAligned;
            return STATUS_SUCCESS;
        default:
            return STATUS_INVALID_PARAMETER;
    }
}

NTSTATUS
NTAPI
KsCreateDefaultAllocatorEx(
    _In_ PIRP Irp,
    _In_opt_ PVOID InitializeContext,
    _In_opt_ PFNKSDEFAULTALLOCATE DefaultAllocate,
    _In_opt_ PFNKSDEFAULTFREE DefaultFree,
    _In_opt_ PFNKSINITIALIZEALLOCATOR InitializeAllocator,
    _In_opt_ PFNKSDELETEALLOCATOR DeleteAllocator)
{
    PKSALLOCATOR_FRAMING Framing;
    PKSP_ALLOCATOR Allocator;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT((DefaultAllocate == NULL) == (DefaultFree == NULL));
    ASSERT(InitializeContext == NULL || InitializeAllocator != NULL);

    Status = KsValidateAllocatorCreateRequest(Irp, &Framing);
    if (!NT_SUCCESS(Status))
        return Status;

    Allocator = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Allocator), KSP_ALLOCATOR_TAG);
    if (Allocator == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Allocator, sizeof(*Allocator));
    Allocator->Status.Framing = *Framing;
    KeInitializeSpinLock(&Allocator->Lock);
    InitializeListHead(&Allocator->Requests);
    InitializeListHead(&Allocator->Events);
    KeInitializeSpinLock(&Allocator->EventsLock);
    Allocator->Context = Allocator;
    Allocator->Allocate = DefaultAllocate != NULL ? DefaultAllocate : KspAllocateFromPool;
    Allocator->Free = DefaultFree != NULL ? DefaultFree : KspFreeToPool;

    Status = KspCheckFraming(&Allocator->Status.Framing, DefaultAllocate != NULL);
    if (NT_SUCCESS(Status))
        Status = KsAllocateObjectHeader(&Allocator->Header, 0, NULL, Irp, &KspAllocatorDispatch);
    if (NT_SUCCESS(Status) && InitializeAllocator != NULL)
    {
        Status = InitializeAllocator(InitializeContext, &Allocator->Status.Framing, &Allocator->Context);
        if (!NT_SUCCESS(Status))
            KsFreeObjectHeader(Allocator->Header);
    }
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Allocator, KSP_ALLOCATOR_TAG);
        return Status;
    }

    Allocator->Delete = DeleteAllocator;
    IoGetCurrentIrpStackLocation(Irp)->FileObject->FsContext = Allocator;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
KsCreateDefaultAllocator(
    _In_ PIRP Irp)
{
    return KsCreateDefaultAllocatorEx(Irp, NULL, NULL, NULL, NULL, NULL);
}

static
BOOLEAN
KspMatchFraming(
    _In_ const KS_FRAMING_ITEM *Wanted,
    _In_ const KS_FRAMING_ITEM *Known)
{
    if (!IsEqualGUID(&Wanted->MemoryType, &Known->MemoryType) && !IsEqualGUID(&Known->MemoryType, &GUID_NULL) &&
        !IsEqualGUID(&Wanted->MemoryType, &GUID_NULL))
    {
        return FALSE;
    }
    return Wanted->FramingRange.Range.MinFrameSize <= Known->FramingRange.Range.MaxFrameSize &&
           Wanted->FramingRange.Range.MaxFrameSize >= Known->FramingRange.Range.MinFrameSize;
}

NTSTATUS
NTAPI
KsValidateAllocatorFramingEx(
    _In_ PKSALLOCATOR_FRAMING_EX Framing,
    _In_ ULONG BufferSize,
    _In_ const KSALLOCATOR_FRAMING_EX *PinFraming)
{
    const ULONG HeaderSize = FIELD_OFFSET(KSALLOCATOR_FRAMING_EX, FramingItem);
    ULONG i, j;

    if (BufferSize < HeaderSize || Framing->CountItems == 0 ||
        Framing->CountItems > (BufferSize - HeaderSize) / sizeof(KS_FRAMING_ITEM))
    {
        return STATUS_INVALID_PARAMETER;
    }
    for (i = 0; i < Framing->CountItems; i++)
    {
        for (j = 0; j < PinFraming->CountItems; j++)
        {
            if (KspMatchFraming(&Framing->FramingItem[i], &PinFraming->FramingItem[j]))
                break;
        }
        if (j == PinFraming->CountItems)
            return STATUS_INVALID_PARAMETER;
    }
    return STATUS_SUCCESS;
}
