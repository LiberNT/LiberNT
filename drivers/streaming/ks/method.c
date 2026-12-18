/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Method sets
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ksp.h"

/* Whatever these flags hold is a question: alone for the set when it says so, else for the item. Other flags do not matter. */
#define KSP_METHOD_QUESTION 0x000FFF00

/* A sent method moves its data the way its item says; an unknown one is refused before anything is captured,
 * so that the caller can try its other sets */
static
NTSTATUS
KspMethodDirection(
    _In_ const KSIDENTIFIER *Identifier,
    _In_opt_ const VOID *Context,
    _Out_ PULONG Direction)
{
    const KSP_SETS *Sets = Context;
    const KSMETHOD_ITEM *Item;
    const KSMETHOD_SET *Set;

    ASSERT(Sets != NULL);
    *Direction = KSP_DATA_TO_CALLER;
    if ((Identifier->Flags & KSP_METHOD_QUESTION) != 0)
        return STATUS_SUCCESS;

    Set = KspFindSet(Sets, &Identifier->Set);
    if (Set == NULL)
        return STATUS_PROPSET_NOT_FOUND;
    Item = KspFindItem(Sets, Set, Identifier->Id);
    if (Item == NULL)
        return STATUS_NOT_FOUND;

    *Direction = 0;
    if ((Item->Flags & KSMETHOD_TYPE_READ) != 0)
        *Direction |= KSP_DATA_FROM_CALLER;
    if ((Item->Flags & KSMETHOD_TYPE_WRITE) != 0)
        *Direction |= KSP_DATA_TO_CALLER;
    if ((Item->Flags & KSMETHOD_TYPE_SOURCE) != 0 && *Direction != 0)
        *Direction |= KSP_DATA_LOCKED;
    return STATUS_SUCCESS;
}

static
NTSTATUS
KspQueryMethodItem(
    _In_ PIRP Irp,
    _In_ const KSMETHOD_ITEM *Item,
    _In_ const KSP_REQUEST *Request)
{
    NTSTATUS Status;

    if (Item->SupportHandler != NULL)
    {
        if (Request->IdentifierLength < Item->MinMethod)
            return STATUS_BUFFER_TOO_SMALL;
        Status = Item->SupportHandler(Irp, Request->Identifier, Request->Data);
        if (Status != STATUS_SOME_NOT_MAPPED)
            return Status;
    }

    if (Item->MethodHandler == NULL)
        return STATUS_NOT_FOUND;
    if (Request->DataLength < sizeof(ULONG))
        return STATUS_BUFFER_TOO_SMALL;
    *(PULONG)Request->Data = Item->Flags;
    Irp->IoStatus.Information = sizeof(ULONG);
    return STATUS_SUCCESS;
}

NTSTATUS
KspHandleMethod(
    _In_ PIRP Irp,
    _In_ ULONG MethodSetsCount,
    _In_reads_(MethodSetsCount) const KSMETHOD_SET *MethodSet,
    _In_opt_ PFNKSALLOCATOR Allocator,
    _In_ ULONG MethodItemSize,
    _In_ ULONG NodeId)
{
    const KSMETHOD_ITEM *Item;
    const KSMETHOD_SET *Set;
    KSP_REQUEST Request;
    KSP_SETS Sets;
    NTSTATUS Status;
    ULONG Type;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Irp->IoStatus.Information = 0;

    if (MethodItemSize % sizeof(PVOID) != 0)
        return STATUS_INVALID_PARAMETER;
    Sets.Count = MethodSetsCount;
    Sets.SetSize = sizeof(KSMETHOD_SET);
    Sets.Sets = MethodSet;
    Sets.ItemSize = MethodItemSize != 0 ? MethodItemSize : sizeof(KSMETHOD_ITEM);
    ASSERT(Sets.ItemSize >= sizeof(KSMETHOD_ITEM));

    Status = KspCaptureRequest(Irp, KspMethodDirection, &Sets, Allocator, NodeId, &Request);
    if (!NT_SUCCESS(Status))
        return Status;

    Type = Request.Identifier->Flags & ~KSMETHOD_TYPE_TOPOLOGY;
    if (Type == KSMETHOD_TYPE_SETSUPPORT && IsEqualGUID(&Request.Identifier->Set, &GUID_NULL))
        return KspListSets(Irp, &Sets, &Request);

    Set = KspFindSet(&Sets, &Request.Identifier->Set);
    if (Set == NULL)
        return STATUS_PROPSET_NOT_FOUND;
    KSMETHOD_SET_IRP_STORAGE(Irp) = Set;
    if (Type == KSMETHOD_TYPE_SETSUPPORT)
        return STATUS_SUCCESS;

    Item = KspFindItem(&Sets, Set, Request.Identifier->Id);
    if (Item == NULL)
        return STATUS_NOT_FOUND;
    if (MethodItemSize != 0)
        KSMETHOD_ITEM_IRP_STORAGE(Irp) = Item;
    KSMETHOD_TYPE_IRP_STORAGE(Irp) = Item->Flags;

    if ((Type & KSP_METHOD_QUESTION) != 0)
        return KspQueryMethodItem(Irp, Item, &Request);

    if (Item->MethodHandler == NULL)
        return STATUS_NOT_FOUND;
    if (Request.IdentifierLength < Item->MinMethod)
        return STATUS_BUFFER_TOO_SMALL;
    if (Request.DataLength < Item->MinData)
        return STATUS_BUFFER_TOO_SMALL;
    return Item->MethodHandler(Irp, Request.Identifier, Request.Data);
}

NTSTATUS
NTAPI
KsMethodHandlerWithAllocator(
    _In_ PIRP Irp,
    _In_ ULONG MethodSetsCount,
    _In_reads_(MethodSetsCount) const KSMETHOD_SET *MethodSet,
    _In_opt_ PFNKSALLOCATOR Allocator,
    _In_opt_ ULONG MethodItemSize)
{
    return KspHandleMethod(Irp, MethodSetsCount, MethodSet, Allocator, MethodItemSize, KSP_ANY_NODE);
}

NTSTATUS
NTAPI
KsMethodHandler(
    _In_ PIRP Irp,
    _In_ ULONG MethodSetsCount,
    _In_reads_(MethodSetsCount) const KSMETHOD_SET *MethodSet)
{
    return KsMethodHandlerWithAllocator(Irp, MethodSetsCount, MethodSet, NULL, 0);
}

NTSTATUS
NTAPI
KsDispatchSpecificMethod(
    _In_ PIRP Irp,
    _In_ PFNKSHANDLER Handler)
{
    KSP_REQUEST Request;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Irp->AssociatedIrp.SystemBuffer != NULL);

    /* The request has been captured by the method handler, so that no direction is needed */
    Status = KspCaptureRequest(Irp, KspMethodDirection, NULL, NULL, KSP_ANY_NODE, &Request);
    if (!NT_SUCCESS(Status))
        return Status;
    return Handler(Irp, Request.Identifier, Request.Data);
}
