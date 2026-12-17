/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Capture of property, method and event requests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ksp.h"
#include <ntintsafe.h>

#define KSP_REQUEST_TAG 'qRsK'

/* Property, method and event sets all start with these members, and their items all start with the identifier */
typedef struct _KSP_SET_HEADER
{
    const GUID *Set;
    ULONG ItemsCount;
    const VOID *Items;
} KSP_SET_HEADER;

C_ASSERT(FIELD_OFFSET(KSPROPERTY_SET, PropertiesCount) == FIELD_OFFSET(KSP_SET_HEADER, ItemsCount));
C_ASSERT(FIELD_OFFSET(KSPROPERTY_SET, PropertyItem) == FIELD_OFFSET(KSP_SET_HEADER, Items));
C_ASSERT(FIELD_OFFSET(KSMETHOD_SET, MethodsCount) == FIELD_OFFSET(KSP_SET_HEADER, ItemsCount));
C_ASSERT(FIELD_OFFSET(KSMETHOD_SET, MethodItem) == FIELD_OFFSET(KSP_SET_HEADER, Items));
C_ASSERT(FIELD_OFFSET(KSEVENT_SET, EventsCount) == FIELD_OFFSET(KSP_SET_HEADER, ItemsCount));
C_ASSERT(FIELD_OFFSET(KSEVENT_SET, EventItem) == FIELD_OFFSET(KSP_SET_HEADER, Items));
C_ASSERT(FIELD_OFFSET(KSPROPERTY_ITEM, PropertyId) == 0);
C_ASSERT(FIELD_OFFSET(KSMETHOD_ITEM, MethodId) == 0);
C_ASSERT(FIELD_OFFSET(KSEVENT_ITEM, EventId) == 0);

static
PKSIDENTIFIER
KspRequestInBuffer(
    _In_ PVOID Buffer,
    _In_ ULONG DataLength)
{
    return (PKSIDENTIFIER)((PUCHAR)Buffer + ALIGN_UP_BY(DataLength, FILE_QUAD_ALIGNMENT + 1));
}

static
NTSTATUS
KspCopyFromCaller(
    _In_ PIRP Irp,
    _Out_writes_bytes_(Length) PVOID Target,
    _In_reads_bytes_(Length) PVOID Source,
    _In_ ULONG Length)
{
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        if (Irp->RequestorMode != KernelMode)
            ProbeForRead(Source, Length, sizeof(UCHAR));
        RtlCopyMemory(Target, Source, Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

static
NTSTATUS
KspCheckCallerOutput(
    _In_ PIRP Irp,
    _In_ ULONG Length)
{
    NTSTATUS Status = STATUS_SUCCESS;

    if (Irp->RequestorMode == KernelMode)
        return STATUS_SUCCESS;

    _SEH2_TRY
    {
        ProbeForWrite(Irp->UserBuffer, Length, sizeof(UCHAR));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

static
NTSTATUS
KspAllocateRequest(
    _In_ PIRP Irp,
    _In_ ULONG Size,
    _In_ BOOLEAN DataToCaller,
    _In_opt_ PFNKSALLOCATOR Allocator)
{
    if (Allocator != NULL)
        return Allocator(Irp, Size, DataToCaller);

    Irp->AssociatedIrp.SystemBuffer = ExAllocatePoolWithTag(NonPagedPoolNx, Size, KSP_REQUEST_TAG);
    if (Irp->AssociatedIrp.SystemBuffer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Irp->Flags |= IRP_BUFFERED_IO | IRP_DEALLOCATE_BUFFER;
    if (DataToCaller)
        Irp->Flags |= IRP_INPUT_OPERATION;
    return STATUS_SUCCESS;
}

static
NTSTATUS
KspLockCallerData(
    _In_ PIRP Irp,
    _In_ ULONG Length,
    _In_ ULONG Direction)
{
    LOCK_OPERATION Operation = IoModifyAccess;
    NTSTATUS Status = STATUS_SUCCESS;

    if ((Direction & KSP_DATA_TO_CALLER) == 0)
        Operation = IoReadAccess;
    else if ((Direction & KSP_DATA_FROM_CALLER) == 0)
        Operation = IoWriteAccess;

    if (IoAllocateMdl(Irp->UserBuffer, Length, FALSE, FALSE, Irp) == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    _SEH2_TRY
    {
        MmProbeAndLockPages(Irp->MdlAddress, Irp->RequestorMode, Operation);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (NT_SUCCESS(Status))
        return STATUS_SUCCESS;
    IoFreeMdl(Irp->MdlAddress);
    Irp->MdlAddress = NULL;
    return Status;
}

static
NTSTATUS
KspCheckNode(
    _In_ const KSP_REQUEST *Request,
    _In_ ULONG NodeId)
{
    C_ASSERT(KSPROPERTY_TYPE_TOPOLOGY == KSMETHOD_TYPE_TOPOLOGY);
    C_ASSERT(KSPROPERTY_TYPE_TOPOLOGY == KSEVENT_TYPE_TOPOLOGY);
    C_ASSERT(FIELD_OFFSET(KSP_NODE, NodeId) == FIELD_OFFSET(KSM_NODE, NodeId));
    C_ASSERT(FIELD_OFFSET(KSP_NODE, NodeId) == FIELD_OFFSET(KSE_NODE, NodeId));

    if (NodeId == KSP_ANY_NODE)
    {
        if ((Request->Identifier->Flags & KSPROPERTY_TYPE_TOPOLOGY) != 0 && Request->IdentifierLength < sizeof(KSP_NODE))
            return STATUS_INVALID_BUFFER_SIZE;
        return STATUS_SUCCESS;
    }
    if ((Request->Identifier->Flags & KSPROPERTY_TYPE_TOPOLOGY) == 0)
        return NodeId == KSFILTER_NODE ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
    if (Request->IdentifierLength < sizeof(KSP_NODE) || ((const KSP_NODE *)Request->Identifier)->NodeId != NodeId)
        return STATUS_INVALID_PARAMETER;
    return STATUS_SUCCESS;
}

/* The caller can change its buffers at any time: the direction comes from the identifier read here, and only from it */
NTSTATUS
KspCaptureRequest(
    _In_ PIRP Irp,
    _In_ PKSP_DIRECTION GetDirection,
    _In_opt_ const VOID *Context,
    _In_opt_ PFNKSALLOCATOR Allocator,
    _In_ ULONG NodeId,
    _Out_ PKSP_REQUEST Request)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    ULONG BufferedLength, DataSize, Size, Direction;
    KSIDENTIFIER Identifier;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Irp->MdlAddress == NULL || Irp->AssociatedIrp.SystemBuffer != NULL);

    Request->IdentifierLength = IoStack->Parameters.DeviceIoControl.InputBufferLength;
    Request->DataLength = IoStack->Parameters.DeviceIoControl.OutputBufferLength;
    if (Request->IdentifierLength < sizeof(KSIDENTIFIER))
        return STATUS_INVALID_BUFFER_SIZE;

    BufferedLength = Irp->MdlAddress == NULL ? Request->DataLength : 0;
    if (Irp->AssociatedIrp.SystemBuffer == NULL)
    {
        Status = KspCopyFromCaller(Irp, &Identifier, IoStack->Parameters.DeviceIoControl.Type3InputBuffer, sizeof(Identifier));
        if (!NT_SUCCESS(Status))
            return Status;
        Status = GetDirection(&Identifier, Context, &Direction);
        if (!NT_SUCCESS(Status))
            return Status;
        if ((Direction & KSP_DATA_LOCKED) != 0 && Request->DataLength != 0)
        {
            Status = KspLockCallerData(Irp, Request->DataLength, Direction);
            if (!NT_SUCCESS(Status))
                return Status;
            BufferedLength = 0;
        }

        if (!NT_SUCCESS(RtlULongAdd(BufferedLength, FILE_QUAD_ALIGNMENT, &DataSize)) ||
            !NT_SUCCESS(RtlULongAdd(DataSize & ~FILE_QUAD_ALIGNMENT, Request->IdentifierLength, &Size)))
        {
            return STATUS_INVALID_BUFFER_SIZE;
        }
        if (BufferedLength != 0 && (Direction & KSP_DATA_TO_CALLER) != 0)
        {
            Status = KspCheckCallerOutput(Irp, BufferedLength);
            if (!NT_SUCCESS(Status))
                return Status;
        }

        Status = KspAllocateRequest(Irp, Size, BufferedLength != 0 && (Direction & KSP_DATA_TO_CALLER) != 0, Allocator);
        if (!NT_SUCCESS(Status))
            return Status;

        Request->Identifier = KspRequestInBuffer(Irp->AssociatedIrp.SystemBuffer, BufferedLength);
        Status = KspCopyFromCaller(Irp, Request->Identifier, IoStack->Parameters.DeviceIoControl.Type3InputBuffer, Request->IdentifierLength);
        *Request->Identifier = Identifier;
        if (NT_SUCCESS(Status) && BufferedLength != 0)
        {
            if ((Direction & KSP_DATA_FROM_CALLER) != 0)
                Status = KspCopyFromCaller(Irp, Irp->AssociatedIrp.SystemBuffer, Irp->UserBuffer, BufferedLength);
            else
                RtlZeroMemory(Irp->AssociatedIrp.SystemBuffer, BufferedLength);
        }
        if (!NT_SUCCESS(Status))
            return Status;
    }

    Request->Identifier = KspRequestInBuffer(Irp->AssociatedIrp.SystemBuffer, BufferedLength);
    Request->Data = BufferedLength != 0 ? Irp->AssociatedIrp.SystemBuffer : NULL;
    if (Irp->MdlAddress != NULL)
    {
        Request->Data = MmGetSystemAddressForMdlSafe(Irp->MdlAddress, NormalPagePriority | MdlMappingNoExecute);
        if (Request->Data == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
    }
    ASSERT(((ULONG_PTR)Request->Identifier & FILE_QUAD_ALIGNMENT) == 0);
    return KspCheckNode(Request, NodeId);
}

NTSTATUS
KspCheckDataLength(
    _In_ PIRP Irp,
    _In_ ULONG DataLength,
    _In_ ULONG Needed)
{
    if (DataLength >= Needed)
        return STATUS_SUCCESS;
    if (DataLength != 0)
        return STATUS_BUFFER_TOO_SMALL;

    Irp->IoStatus.Information = Needed;
    return STATUS_BUFFER_OVERFLOW;
}

const VOID *
KspFindSet(
    _In_ const KSP_SETS *Sets,
    _In_ const GUID *Set)
{
    const KSP_SET_HEADER *Header;
    ULONG i;

    for (i = 0; i < Sets->Count; i++)
    {
        Header = (const KSP_SET_HEADER *)((const UCHAR *)Sets->Sets + (SIZE_T)i * Sets->SetSize);
        if (IsEqualGUID(Header->Set, Set))
            return Header;
    }
    return NULL;
}

const VOID *
KspFindItem(
    _In_ const KSP_SETS *Sets,
    _In_ const VOID *Set,
    _In_ ULONG Id)
{
    const KSP_SET_HEADER *Header = Set;
    const ULONG *Item;
    ULONG i;

    ASSERT(Sets->ItemSize >= sizeof(ULONG));
    for (i = 0; i < Header->ItemsCount; i++)
    {
        Item = (const ULONG *)((const UCHAR *)Header->Items + (SIZE_T)i * Sets->ItemSize);
        if (*Item == Id)
            return Item;
    }
    return NULL;
}

NTSTATUS
KspListSets(
    _In_ PIRP Irp,
    _In_ const KSP_SETS *Sets,
    _In_ const KSP_REQUEST *Request)
{
    ULONG Needed = Sets->Count * sizeof(GUID), i;
    const KSP_SET_HEADER *Header;
    NTSTATUS Status;

    Status = KspCheckDataLength(Irp, Request->DataLength, Needed);
    if (Status != STATUS_SUCCESS)
        return Status;

    for (i = 0; i < Sets->Count; i++)
    {
        Header = (const KSP_SET_HEADER *)((const UCHAR *)Sets->Sets + (SIZE_T)i * Sets->SetSize);
        ((GUID *)Request->Data)[i] = *Header->Set;
    }
    Irp->IoStatus.Information = Needed;
    return STATUS_SUCCESS;
}
