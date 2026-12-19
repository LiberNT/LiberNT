/*
 * PROJECT:     LiberNT Port Class Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Automation tables of miniport drivers and the requests that go through them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "port.hpp"

static
NTSTATUS
NTAPI
PcpMiniportProperty(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data);

/* The node of a request that names one; the length has been checked before the request was captured */
static
ULONG
PcpRequestNode(
    _In_ PIRP Irp,
    _In_ const KSIDENTIFIER *Request)
{
    if ((Request->Flags & KSPROPERTY_TYPE_TOPOLOGY) == 0 ||
        IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.InputBufferLength < sizeof(KSP_NODE))
    {
        return MAXULONG;
    }
    return reinterpret_cast<const KSP_NODE *>(Request)->NodeId;
}

/* What follows the identifier, or the node, belongs to the miniport driver */
static
NTSTATUS
NTAPI
PcpMiniportProperty(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    const PCPROPERTY_ITEM *Item = CONTAINING_RECORD(KSPROPERTY_ITEM_IRP_STORAGE(Irp), PCP_PROPERTY_ITEM, Item)->PcItem;
    ULONG Length = IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.InputBufferLength, Node = PcpRequestNode(Irp, Request);
    ULONG HeaderLength = Node != MAXULONG ? sizeof(KSP_NODE) : sizeof(KSPROPERTY);
    PPCP_FILE File = PcpFile(Irp);
    PPCPROPERTY_REQUEST Call;
    NTSTATUS Status;

    ASSERT(Length >= HeaderLength);
    if (Node != MAXULONG && Node >= File->Port->Descriptor()->NodeCount)
        return STATUS_INVALID_PARAMETER;
    Call = static_cast<PPCPROPERTY_REQUEST>(ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Call), PCP_TAG));
    if (Call == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Call, sizeof(*Call));
    Call->MajorTarget = File->Port->MajorTarget();
    Call->MinorTarget = File->Pin != NULL ? File->Pin->MinorTarget() : NULL;
    Call->Node = Node;
    Call->PropertyItem = Item;
    Call->Verb = Request->Flags & ~KSPROPERTY_TYPE_TOPOLOGY;
    Call->InstanceSize = Length - HeaderLength;
    Call->Instance = Call->InstanceSize != 0 ? reinterpret_cast<PUCHAR>(Request) + HeaderLength : NULL;
    Call->ValueSize = PcpOutputLength(Irp);
    Call->Value = Call->ValueSize != 0 ? Data : NULL;
    Call->Irp = Irp;
    Status = Item->Handler(Call);
    if (Status == STATUS_PENDING)
        return Status;
    Irp->IoStatus.Information = Call->ValueSize;
    ExFreePoolWithTag(Call, PCP_TAG);
    return Status;
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcCompletePendingPropertyRequest(
    _In_ PPCPROPERTY_REQUEST PropertyRequest,
    _In_ NTSTATUS NtStatus)
{
    PIRP Irp;

    ASSERT(NtStatus != STATUS_PENDING);
    if (PropertyRequest == NULL)
        return STATUS_INVALID_PARAMETER;
    Irp = PropertyRequest->Irp;
    Irp->IoStatus.Information = PropertyRequest->ValueSize;
    ExFreePoolWithTag(PropertyRequest, PCP_TAG);
    PcpCompleteIrp(Irp, NtStatus);
    return STATUS_SUCCESS;
}

static
NTSTATUS
PcpCallEvent(
    _In_ PPCP_FILE File,
    _In_opt_ PIRP Irp,
    _In_ const PCEVENT_ITEM *Item,
    _In_opt_ PKSEVENT_ENTRY Entry,
    _In_ ULONG NodeId,
    _In_ ULONG Verb)
{
    PCEVENT_REQUEST Call;

    RtlZeroMemory(&Call, sizeof(Call));
    Call.MajorTarget = File->Port->MajorTarget();
    Call.MinorTarget = File->Pin != NULL ? File->Pin->MinorTarget() : NULL;
    Call.Node = NodeId;
    Call.EventItem = Item;
    Call.EventEntry = Entry;
    Call.Verb = Verb;
    Call.Irp = Irp;
    return Item->Handler(&Call);
}

static
NTSTATUS
NTAPI
PcpAddEvent(
    _In_ PIRP Irp,
    _In_ PKSEVENTDATA EventData,
    _In_ PKSEVENT_ENTRY EventEntry)
{
    const KSIDENTIFIER *Request = reinterpret_cast<const KSIDENTIFIER *>(static_cast<PUCHAR>(Irp->AssociatedIrp.SystemBuffer) +
                                                                         ALIGN_UP_BY(PcpOutputLength(Irp), FILE_QUAD_ALIGNMENT + 1));
    PPCP_EVENT_EXTRA Extra = reinterpret_cast<PPCP_EVENT_EXTRA>(EventEntry + 1);
    PPCP_FILE File = PcpFile(Irp);
    ULONG Place;

    UNREFERENCED_PARAMETER(EventData);
    Extra->PinId = File->Pin != NULL ? File->Pin->PinId() : MAXULONG;
    Extra->NodeId = PcpRequestNode(Irp, Request);
    if (Extra->NodeId != MAXULONG && Extra->NodeId >= File->Port->Descriptor()->NodeCount)
        return STATUS_INVALID_PARAMETER;

    /* A request to the filter can name a pin, which the miniport driver gets in the place of the node */
    if (File->Pin == NULL && Extra->NodeId == MAXULONG && IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.InputBufferLength >= sizeof(KSE_PIN))
        Extra->PinId = Place = reinterpret_cast<const KSE_PIN *>(Request)->PinId;
    else
        Place = Extra->NodeId;
    return PcpCallEvent(File, Irp, CONTAINING_RECORD(EventEntry->EventItem, PCP_EVENT_ITEM, Item)->PcItem, EventEntry, Place, PCEVENT_VERB_ADD);
}

static
VOID
NTAPI
PcpRemoveEvent(
    _In_ PFILE_OBJECT FileObject,
    _In_ PKSEVENT_ENTRY EventEntry)
{
    PPCP_EVENT_EXTRA Extra = reinterpret_cast<PPCP_EVENT_EXTRA>(EventEntry + 1);

    RemoveEntryList(&EventEntry->ListEntry);
    PcpCallEvent(static_cast<PPCP_FILE>(FileObject->FsContext), NULL, CONTAINING_RECORD(EventEntry->EventItem, PCP_EVENT_ITEM, Item)->PcItem, EventEntry,
                 Extra->NodeId, PCEVENT_VERB_REMOVE);
}

static
NTSTATUS
NTAPI
PcpSupportEvent(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    UNREFERENCED_PARAMETER(Data);
    return PcpCallEvent(PcpFile(Irp), Irp, CONTAINING_RECORD(KSEVENT_ITEM_IRP_STORAGE(Irp), PCP_EVENT_ITEM, Item)->PcItem, NULL,
                        PcpRequestNode(Irp, Request), PCEVENT_VERB_SUPPORT);
}

static
const PCPROPERTY_ITEM *
PcpTableProperty(
    _In_ const PCAUTOMATION_TABLE *Table,
    _In_ ULONG Index)
{
    return reinterpret_cast<const PCPROPERTY_ITEM *>(reinterpret_cast<const UCHAR *>(Table->Properties) + static_cast<SIZE_T>(Index) * Table->PropertyItemSize);
}

static
const PCEVENT_ITEM *
PcpTableEvent(
    _In_ const PCAUTOMATION_TABLE *Table,
    _In_ ULONG Index)
{
    return reinterpret_cast<const PCEVENT_ITEM *>(reinterpret_cast<const UCHAR *>(Table->Events) + static_cast<SIZE_T>(Index) * Table->EventItemSize);
}

/* Appends an item to the set that has been begun last, unless the set has the property already */
static
VOID
PcpAppendProperty(
    _Inout_ KSPROPERTY_SET *Set,
    _In_ const KSPROPERTY_ITEM *Item,
    _In_opt_ const PCPROPERTY_ITEM *PcItem)
{
    PPCP_PROPERTY_ITEM Items = reinterpret_cast<PPCP_PROPERTY_ITEM>(const_cast<KSPROPERTY_ITEM *>(Set->PropertyItem));
    ULONG i;

    for (i = 0; i < Set->PropertiesCount; i++)
    {
        if (Items[i].Item.PropertyId == Item->PropertyId)
            return;
    }
    Items[Set->PropertiesCount].Item = *Item;
    Items[Set->PropertiesCount].PcItem = PcItem;
    Set->PropertiesCount++;
}

static
VOID
PcpAppendTable(
    _Inout_ KSPROPERTY_SET *Set,
    _In_ const PCAUTOMATION_TABLE *Table)
{
    const PCPROPERTY_ITEM *PcItem;
    KSPROPERTY_ITEM Item;
    ULONG i;

    for (i = 0; i < Table->PropertyCount; i++)
    {
        PcItem = PcpTableProperty(Table, i);
        if (PcItem->Handler == NULL || !IsEqualGUIDAligned(*PcItem->Set, *Set->Set))
            continue;
        RtlZeroMemory(&Item, sizeof(Item));
        Item.PropertyId = PcItem->Id;
        Item.MinProperty = sizeof(KSPROPERTY);
        if ((PcItem->Flags & PCPROPERTY_ITEM_FLAG_GET) != 0)
            Item.GetPropertyHandler = PcpMiniportProperty;
        if ((PcItem->Flags & PCPROPERTY_ITEM_FLAG_SET) != 0)
            Item.SetPropertyHandler = PcpMiniportProperty;
        if ((PcItem->Flags & PCPROPERTY_ITEM_FLAG_BASICSUPPORT) != 0)
            Item.SupportHandler = PcpMiniportProperty;
        PcpAppendProperty(Set, &Item, PcItem);
    }
}

static
BOOLEAN
PcpHasSet(
    _In_reads_(Count) const KSPROPERTY_SET *Sets,
    _In_ ULONG Count,
    _In_ const GUID *Set)
{
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        if (IsEqualGUIDAligned(*Sets[i].Set, *Set))
            return TRUE;
    }
    return FALSE;
}

/* A property of the miniport driver replaces the one of the port driver */
static
VOID
PcpMergeSet(
    _Inout_ PPCP_AUTOMATION Automation,
    _Inout_ PPCP_PROPERTY_ITEM *NextItem,
    _In_ const GUID *Set,
    _In_ const PCP_PROPERTY_SETS *Defaults,
    _In_opt_ const PCAUTOMATION_TABLE *Table)
{
    KSPROPERTY_SET *New = &Automation->PropertySets[Automation->PropertySetsCount];
    ULONG i, j;

    if (PcpHasSet(Automation->PropertySets, Automation->PropertySetsCount, Set))
        return;
    Automation->PropertySetsCount++;
    New->Set = Set;
    New->PropertyItem = &(*NextItem)->Item;
    if (Table != NULL)
        PcpAppendTable(New, Table);
    for (i = 0; i < Defaults->Count; i++)
    {
        for (j = 0; IsEqualGUIDAligned(*Defaults->Sets[i].Set, *Set) && j < Defaults->Sets[i].PropertiesCount; j++)
            PcpAppendProperty(New, &Defaults->Sets[i].PropertyItem[j], NULL);
    }
    *NextItem += New->PropertiesCount;
}

static
VOID
PcpFillEvents(
    _Inout_ PPCP_AUTOMATION Automation,
    _Out_ PPCP_EVENT_ITEM NextItem,
    _In_ const PCAUTOMATION_TABLE *Table)
{
    const PCEVENT_ITEM *PcItem;
    KSEVENT_SET *Set = NULL;
    ULONG i, j;

    for (i = 0; i < Table->EventCount; i++)
    {
        for (j = 0; j < Automation->EventSetsCount && !IsEqualGUIDAligned(*Automation->EventSets[j].Set, *PcpTableEvent(Table, i)->Set); j++)
            ;
        if (j < Automation->EventSetsCount)
            continue;
        Set = &Automation->EventSets[Automation->EventSetsCount++];
        Set->Set = PcpTableEvent(Table, i)->Set;
        Set->EventItem = &NextItem->Item;
        for (j = i; j < Table->EventCount; j++)
        {
            PcItem = PcpTableEvent(Table, j);
            if (PcItem->Handler == NULL || !IsEqualGUIDAligned(*PcItem->Set, *Set->Set))
                continue;
            NextItem->PcItem = PcItem;
            NextItem->Item.EventId = PcItem->Id;
            NextItem->Item.DataInput = sizeof(KSEVENTDATA);
            NextItem->Item.ExtraEntryData = sizeof(PCP_EVENT_EXTRA);
            NextItem->Item.AddHandler = PcpAddEvent;
            NextItem->Item.RemoveHandler = PcpRemoveEvent;
            NextItem->Item.SupportHandler = (PcItem->Flags & PCEVENT_ITEM_FLAG_BASICSUPPORT) != 0 ? PcpSupportEvent : NULL;
            NextItem++;
            Set->EventsCount++;
        }
    }
}

NTSTATUS
PcpBuildAutomation(
    _In_ const PCP_PROPERTY_SETS *Defaults,
    _In_opt_ const PCAUTOMATION_TABLE *Table,
    _Out_ PPCP_AUTOMATION Automation)
{
    ULONG Properties = Table != NULL ? Table->PropertyCount : 0, Events = Table != NULL ? Table->EventCount : 0, Sets, i;
    PPCP_PROPERTY_ITEM NextItem;
    PUCHAR Memory;
    SIZE_T Size;

    PAGED_CODE();
    RtlZeroMemory(Automation, sizeof(*Automation));
    Sets = Defaults->Count + Properties;
    for (i = 0; i < Defaults->Count; i++)
        Properties += Defaults->Sets[i].PropertiesCount;
    if (Sets == 0 && Events == 0)
        return STATUS_SUCCESS;
    Size = Sets * sizeof(KSPROPERTY_SET) + Properties * sizeof(PCP_PROPERTY_ITEM) + Events * (sizeof(KSEVENT_SET) + sizeof(PCP_EVENT_ITEM));
    Memory = static_cast<PUCHAR>(ExAllocatePoolWithTag(NonPagedPoolNx, Size, PCP_TAG));
    if (Memory == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Memory, Size);

    Automation->PropertySets = reinterpret_cast<KSPROPERTY_SET *>(Memory);
    NextItem = reinterpret_cast<PPCP_PROPERTY_ITEM>(Automation->PropertySets + Sets);
    Automation->EventSets = reinterpret_cast<KSEVENT_SET *>(NextItem + Properties);
    for (i = 0; Table != NULL && i < Table->PropertyCount; i++)
        PcpMergeSet(Automation, &NextItem, PcpTableProperty(Table, i)->Set, Defaults, Table);
    for (i = 0; i < Defaults->Count; i++)
        PcpMergeSet(Automation, &NextItem, Defaults->Sets[i].Set, Defaults, Table);
    ASSERT(reinterpret_cast<PUCHAR>(NextItem) <= reinterpret_cast<PUCHAR>(Automation->EventSets));
    if (Events != 0)
        PcpFillEvents(Automation, reinterpret_cast<PPCP_EVENT_ITEM>(Automation->EventSets + Events), Table);
    return STATUS_SUCCESS;
}

VOID
PcpFreeAutomation(
    _Inout_ PPCP_AUTOMATION Automation)
{
    if (Automation->PropertySets != NULL)
        ExFreePoolWithTag(Automation->PropertySets, PCP_TAG);
    RtlZeroMemory(Automation, sizeof(*Automation));
}

NTSTATUS
PcpReturnData(
    _In_ PIRP Irp,
    _Out_writes_bytes_opt_(Length) PVOID Data,
    _In_reads_bytes_(Length) const VOID *Source,
    _In_ ULONG Length)
{
    ULONG Available = PcpOutputLength(Irp);

    Irp->IoStatus.Information = Length;
    if (Available == 0)
        return STATUS_BUFFER_OVERFLOW;
    if (Available < Length)
    {
        Irp->IoStatus.Information = 0;
        return STATUS_BUFFER_TOO_SMALL;
    }
    RtlCopyMemory(Data, Source, Length);
    return STATUS_SUCCESS;
}
