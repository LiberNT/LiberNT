/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Property sets
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ksp.h"

#define KSP_PROPERTY_MODIFIERS \
    (KSPROPERTY_TYPE_TOPOLOGY | KSPROPERTY_TYPE_HIGHPRIORITY | KSPROPERTY_TYPE_COPYPAYLOAD)

/* A request is of exactly one type; any other is refused before anything is captured */
static
NTSTATUS
KspPropertyDirection(
    _In_ const KSIDENTIFIER *Identifier,
    _In_opt_ const VOID *Context,
    _Out_ PULONG Direction)
{
    UNREFERENCED_PARAMETER(Context);

    *Direction = KSP_DATA_TO_CALLER;
    switch (Identifier->Flags & ~KSP_PROPERTY_MODIFIERS)
    {
        case KSPROPERTY_TYPE_SET:
        case KSPROPERTY_TYPE_UNSERIALIZERAW:
            *Direction = KSP_DATA_FROM_CALLER;
            return STATUS_SUCCESS;

        case KSPROPERTY_TYPE_GET:
        case KSPROPERTY_TYPE_GETPAYLOADSIZE:
        case KSPROPERTY_TYPE_SETSUPPORT:
        case KSPROPERTY_TYPE_BASICSUPPORT:
        case KSPROPERTY_TYPE_RELATIONS:
        case KSPROPERTY_TYPE_SERIALIZERAW:
        case KSPROPERTY_TYPE_SERIALIZESIZE:
        case KSPROPERTY_TYPE_DEFAULTVALUES:
            if ((Identifier->Flags & KSPROPERTY_TYPE_COPYPAYLOAD) != 0)
                *Direction |= KSP_DATA_FROM_CALLER;
            return STATUS_SUCCESS;

        default:
            return STATUS_INVALID_PARAMETER;
    }
}

static
ULONG
KspMembersSize(
    _In_ const KSPROPERTY_VALUES *Values,
    _In_ BOOLEAN DefaultsOnly,
    _Out_ PULONG Lists)
{
    const KSPROPERTY_MEMBERSHEADER *Header;
    ULONG Size = 0, i;

    *Lists = 0;
    for (i = 0; i < Values->MembersListCount; i++)
    {
        Header = &Values->MembersList[i].MembersHeader;
        if (DefaultsOnly && (Header->Flags & KSPROPERTY_MEMBER_FLAG_DEFAULT) == 0)
            continue;
        Size += sizeof(*Header) + Header->MembersSize * Header->MembersCount;
        (*Lists)++;
    }
    return Size;
}

static
VOID
KspCopyMembers(
    _In_ const KSPROPERTY_VALUES *Values,
    _In_ BOOLEAN DefaultsOnly,
    _Out_ PUCHAR Target)
{
    const KSPROPERTY_MEMBERSLIST *List;
    ULONG Size, i;

    for (i = 0; i < Values->MembersListCount; i++)
    {
        List = &Values->MembersList[i];
        if (DefaultsOnly && (List->MembersHeader.Flags & KSPROPERTY_MEMBER_FLAG_DEFAULT) == 0)
            continue;
        RtlCopyMemory(Target, &List->MembersHeader, sizeof(List->MembersHeader));
        Target += sizeof(List->MembersHeader);
        Size = List->MembersHeader.MembersSize * List->MembersHeader.MembersCount;
        RtlCopyMemory(Target, List->Members, Size);
        Target += Size;
    }
}

static
NTSTATUS
KspDescribeProperty(
    _In_ PIRP Irp,
    _In_ const KSPROPERTY_ITEM *Item,
    _In_ const KSP_REQUEST *Request,
    _In_ BOOLEAN DefaultsOnly)
{
    KSPROPERTY_DESCRIPTION *Description = Request->Data;
    ULONG Access = 0, MembersSize = 0, Lists = 0;

    if (Item->GetPropertyHandler != NULL)
        Access |= KSPROPERTY_TYPE_GET;
    if (Item->SetPropertyHandler != NULL)
        Access |= KSPROPERTY_TYPE_SET;

    if (Request->DataLength == sizeof(ULONG))
    {
        *(PULONG)Request->Data = Access;
        Irp->IoStatus.Information = sizeof(ULONG);
        return STATUS_SUCCESS;
    }
    if (Request->DataLength < sizeof(*Description))
        return STATUS_BUFFER_TOO_SMALL;

    RtlZeroMemory(Description, sizeof(*Description));
    Description->AccessFlags = Access;
    if (Item->Values != NULL)
    {
        MembersSize = KspMembersSize(Item->Values, DefaultsOnly, &Lists);
        Description->PropTypeSet = Item->Values->PropTypeSet;
    }
    Description->DescriptionSize = sizeof(*Description) + MembersSize;
    Description->MembersListCount = Lists;

    if (Request->DataLength == sizeof(*Description) || MembersSize == 0)
    {
        Irp->IoStatus.Information = sizeof(*Description);
        return STATUS_SUCCESS;
    }
    if (Request->DataLength < Description->DescriptionSize)
        return STATUS_BUFFER_TOO_SMALL;

    KspCopyMembers(Item->Values, DefaultsOnly, (PUCHAR)(Description + 1));
    Irp->IoStatus.Information = Description->DescriptionSize;
    return STATUS_SUCCESS;
}

static
NTSTATUS
KspListRelations(
    _In_ PIRP Irp,
    _In_ const KSPROPERTY_ITEM *Item,
    _In_ const KSP_REQUEST *Request)
{
    PKSMULTIPLE_ITEM Header = Request->Data;
    ULONG Needed = sizeof(*Header) + Item->RelationsCount * sizeof(KSPROPERTY);

    if (Request->DataLength == 0)
    {
        Irp->IoStatus.Information = Needed;
        return STATUS_BUFFER_OVERFLOW;
    }
    if (Request->DataLength == sizeof(ULONG))
    {
        *(PULONG)Request->Data = Needed;
        Irp->IoStatus.Information = sizeof(ULONG);
        return STATUS_SUCCESS;
    }
    if (Request->DataLength < sizeof(*Header) ||
        (Request->DataLength > sizeof(*Header) && Request->DataLength < Needed))
    {
        return STATUS_BUFFER_TOO_SMALL;
    }

    Header->Size = Needed;
    Header->Count = Item->RelationsCount;
    if (Request->DataLength == sizeof(*Header))
    {
        Irp->IoStatus.Information = sizeof(*Header);
        return STATUS_SUCCESS;
    }
    RtlCopyMemory(Header + 1, Item->Relations, Item->RelationsCount * sizeof(KSPROPERTY));
    Irp->IoStatus.Information = Needed;
    return STATUS_SUCCESS;
}

static
NTSTATUS
KspCallPropertyHandler(
    _In_ PIRP Irp,
    _In_opt_ PFNKSHANDLER Handler,
    _In_ const KSPROPERTY_ITEM *Item,
    _In_ const KSP_REQUEST *Request,
    _In_ ULONG Information)
{
    if (Handler == NULL)
        return STATUS_NOT_FOUND;
    if (Request->IdentifierLength < Item->MinProperty)
        return STATUS_BUFFER_TOO_SMALL;
    if (Request->DataLength < Item->MinData)
        return STATUS_BUFFER_TOO_SMALL;
    Irp->IoStatus.Information = Information;
    return Handler(Irp, Request->Identifier, Request->Data);
}

static
NTSTATUS
KspQueryPropertyItem(
    _In_ PIRP Irp,
    _In_ const KSPROPERTY_ITEM *Item,
    _In_ const KSP_REQUEST *Request,
    _In_ ULONG Type)
{
    NTSTATUS Status;

    if (Item->SupportHandler != NULL)
    {
        if (Request->IdentifierLength < Item->MinProperty)
            return STATUS_BUFFER_TOO_SMALL;
        Status = Item->SupportHandler(Irp, Request->Identifier, Request->Data);
        if (Status != STATUS_SOME_NOT_MAPPED)
            return Status;
    }

    switch (Type)
    {
        case KSPROPERTY_TYPE_BASICSUPPORT:
            return KspDescribeProperty(Irp, Item, Request, FALSE);

        case KSPROPERTY_TYPE_DEFAULTVALUES:
            return KspDescribeProperty(Irp, Item, Request, TRUE);

        case KSPROPERTY_TYPE_RELATIONS:
            return KspListRelations(Irp, Item, Request);

        default:
            ASSERT(Type == KSPROPERTY_TYPE_SERIALIZESIZE);
            if (Request->DataLength < sizeof(ULONG))
                return STATUS_BUFFER_TOO_SMALL;
            *(PULONG)Request->Data = Item->SerializedSize;
            Irp->IoStatus.Information = sizeof(ULONG);
            return STATUS_SUCCESS;
    }
}

NTSTATUS
KspHandleProperty(
    _In_ PIRP Irp,
    _In_ ULONG PropertySetsCount,
    _In_reads_(PropertySetsCount) const KSPROPERTY_SET *PropertySet,
    _In_opt_ PFNKSALLOCATOR Allocator,
    _In_ ULONG PropertyItemSize,
    _In_ ULONG NodeId)
{
    const KSPROPERTY_ITEM *Item;
    const KSPROPERTY_SET *Set;
    KSP_REQUEST Request;
    KSP_SETS Sets;
    NTSTATUS Status;
    ULONG Type;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Irp->IoStatus.Information = 0;

    if (PropertyItemSize % sizeof(PVOID) != 0)
        return STATUS_INVALID_PARAMETER;
    Sets.Count = PropertySetsCount;
    Sets.SetSize = sizeof(KSPROPERTY_SET);
    Sets.ItemSize = PropertyItemSize != 0 ? PropertyItemSize : sizeof(KSPROPERTY_ITEM);
    Sets.Sets = PropertySet;
    ASSERT(Sets.ItemSize >= sizeof(KSPROPERTY_ITEM));

    Status = KspCaptureRequest(Irp, KspPropertyDirection, NULL, Allocator, NodeId, &Request);
    if (!NT_SUCCESS(Status))
        return Status;

    Type = Request.Identifier->Flags & ~KSP_PROPERTY_MODIFIERS;
    if (Type == KSPROPERTY_TYPE_SETSUPPORT && IsEqualGUID(&Request.Identifier->Set, &GUID_NULL))
        return KspListSets(Irp, &Sets, &Request);

    Set = KspFindSet(&Sets, &Request.Identifier->Set);
    if (Set == NULL)
        return STATUS_PROPSET_NOT_FOUND;
    KSPROPERTY_SET_IRP_STORAGE(Irp) = Set;
    if (Type == KSPROPERTY_TYPE_SETSUPPORT)
        return STATUS_SUCCESS;

    /* TODO: KSPROPERTY_TYPE_SERIALIZESET, UNSERIALIZESET, SERIALIZERAW and UNSERIALIZERAW; they are refused below */

    Item = KspFindItem(&Sets, Set, Request.Identifier->Id);
    if (Item == NULL)
        return STATUS_NOT_FOUND;
    if (PropertyItemSize != 0)
        KSPROPERTY_ITEM_IRP_STORAGE(Irp) = Item;

    switch (Type)
    {
        case KSPROPERTY_TYPE_GET:
            /* This is the answer of a handler that does not say how much it returns */
            return KspCallPropertyHandler(Irp, Item->GetPropertyHandler, Item, &Request, Item->MinData);

        case KSPROPERTY_TYPE_GETPAYLOADSIZE:
            if (Request.DataLength == 0 && Item->GetPropertyHandler != NULL && Item->MinData != 0)
            {
                Irp->IoStatus.Information = Item->MinData;
                return STATUS_BUFFER_OVERFLOW;
            }
            return KspCallPropertyHandler(Irp, Item->GetPropertyHandler, Item, &Request, Item->MinData);

        case KSPROPERTY_TYPE_SET:
            return KspCallPropertyHandler(Irp, Item->SetPropertyHandler, Item, &Request, 0);

        case KSPROPERTY_TYPE_BASICSUPPORT:
        case KSPROPERTY_TYPE_DEFAULTVALUES:
        case KSPROPERTY_TYPE_RELATIONS:
        case KSPROPERTY_TYPE_SERIALIZESIZE:
            return KspQueryPropertyItem(Irp, Item, &Request, Type);

        default:
            return STATUS_INVALID_PARAMETER;
    }
}

NTSTATUS
NTAPI
KsPropertyHandlerWithAllocator(
    _In_ PIRP Irp,
    _In_ ULONG PropertySetsCount,
    _In_reads_(PropertySetsCount) const KSPROPERTY_SET *PropertySet,
    _In_opt_ PFNKSALLOCATOR Allocator,
    _In_opt_ ULONG PropertyItemSize)
{
    return KspHandleProperty(Irp, PropertySetsCount, PropertySet, Allocator, PropertyItemSize, KSP_ANY_NODE);
}

NTSTATUS
NTAPI
KsPropertyHandler(
    _In_ PIRP Irp,
    _In_ ULONG PropertySetsCount,
    _In_reads_(PropertySetsCount) const KSPROPERTY_SET *PropertySet)
{
    return KsPropertyHandlerWithAllocator(Irp, PropertySetsCount, PropertySet, NULL, 0);
}

NTSTATUS
NTAPI
KsDispatchSpecificProperty(
    _In_ PIRP Irp,
    _In_ PFNKSHANDLER Handler)
{
    KSP_REQUEST Request;
    NTSTATUS Status;

    ASSERT(Irp->AssociatedIrp.SystemBuffer != NULL);
    Status = KspCaptureRequest(Irp, KspPropertyDirection, NULL, NULL, KSP_ANY_NODE, &Request);
    if (!NT_SUCCESS(Status))
        return Status;
    return Handler(Irp, Request.Identifier, Request.Data);
}

NTSTATUS
NTAPI
KsHandleSizedListQuery(
    _In_ PIRP Irp,
    _In_ ULONG DataItemsCount,
    _In_ ULONG DataItemSize,
    _In_reads_bytes_(DataItemsCount * DataItemSize) const VOID *DataItems)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Length = IoStack->Parameters.DeviceIoControl.OutputBufferLength;
    PKSMULTIPLE_ITEM Header = Irp->AssociatedIrp.SystemBuffer;
    ULONG Needed = sizeof(*Header) + DataItemsCount * DataItemSize;

    if (Length == 0)
    {
        Irp->IoStatus.Information = Needed;
        return STATUS_BUFFER_OVERFLOW;
    }
    if (Length < sizeof(ULONG))
        return STATUS_BUFFER_TOO_SMALL;
    if (Length < sizeof(*Header))
    {
        Header->Size = Needed;
        Irp->IoStatus.Information = sizeof(ULONG);
        return STATUS_SUCCESS;
    }

    if (Length > sizeof(*Header) && Length < Needed)
        return STATUS_BUFFER_TOO_SMALL;

    Header->Size = Needed;
    Header->Count = DataItemsCount;
    Irp->IoStatus.Information = sizeof(*Header);
    if (Length >= Needed)
    {
        RtlCopyMemory(Header + 1, DataItems, DataItemsCount * DataItemSize);
        Irp->IoStatus.Information = Needed;
    }
    return STATUS_SUCCESS;
}
