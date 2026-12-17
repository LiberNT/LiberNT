/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Static properties of pins and topologies
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ksp.h"
#include <ntintsafe.h>

static
ULONG
KspOutputLength(
    _In_ PIRP Irp)
{
    return IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.OutputBufferLength;
}

/* Friendly names are in the software key of the device, or in the list that all devices share */
static
NTSTATUS
KspOpenName(
    _In_opt_ HANDLE Parent,
    _In_ PCWSTR Path,
    _In_ const GUID *Name,
    _Outptr_ PKEY_VALUE_PARTIAL_INFORMATION *Value)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING GuidString, KeyName;
    WCHAR Buffer[128];
    NTSTATUS Status;
    HANDLE Key;

    Status = RtlStringFromGUID(Name, &GuidString);
    if (!NT_SUCCESS(Status))
        return Status;
    RtlInitEmptyUnicodeString(&KeyName, Buffer, sizeof(Buffer));
    Status = RtlAppendUnicodeToString(&KeyName, Path);
    if (NT_SUCCESS(Status))
        Status = RtlAppendUnicodeStringToString(&KeyName, &GuidString);
    RtlFreeUnicodeString(&GuidString);
    if (!NT_SUCCESS(Status))
        return Status;

    InitializeObjectAttributes(&ObjectAttributes, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, Parent, NULL);
    Status = ZwOpenKey(&Key, KEY_QUERY_VALUE, &ObjectAttributes);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = KspQueryRegistryValue(Key, L"Name", Value);
    ZwClose(Key);
    if (!NT_SUCCESS(Status))
        return Status;
    if ((*Value)->Type == REG_SZ && (*Value)->DataLength >= sizeof(WCHAR) && (*Value)->DataLength % sizeof(WCHAR) == 0)
        return STATUS_SUCCESS;
    ExFreePool(*Value);
    *Value = NULL;
    return STATUS_OBJECT_TYPE_MISMATCH;
}

static
NTSTATUS
KspReadName(
    _In_opt_ HANDLE SoftwareKey,
    _In_opt_ const GUID *Name,
    _Outptr_ PKEY_VALUE_PARTIAL_INFORMATION *Value)
{
    if (Name == NULL || IsEqualGUID(Name, &GUID_NULL))
        return STATUS_OBJECT_NAME_NOT_FOUND;
    if (SoftwareKey != NULL && NT_SUCCESS(KspOpenName(SoftwareKey, L"MediaCategories\\", Name, Value)))
        return STATUS_SUCCESS;
    return KspOpenName(NULL, L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Control\\MediaCategories\\", Name, Value);
}

static
NTSTATUS
KspReturnName(
    _In_ PIRP Irp,
    _Out_ PVOID Data,
    _In_opt_ const GUID *Name,
    _In_opt_ const GUID *OtherName)
{
    PDEVICE_OBJECT DeviceObject = IoGetCurrentIrpStackLocation(Irp)->DeviceObject, Pdo;
    PKEY_VALUE_PARTIAL_INFORMATION Value;
    HANDLE SoftwareKey = NULL;
    NTSTATUS Status;
    PWSTR Text;

    if (DeviceObject != NULL)
    {
        Pdo = IoGetDeviceAttachmentBaseRef(DeviceObject);
        if (!NT_SUCCESS(IoOpenDeviceRegistryKey(Pdo, PLUGPLAY_REGKEY_DRIVER, KEY_READ, &SoftwareKey)))
            SoftwareKey = NULL;
        ObDereferenceObject(Pdo);
    }
    Status = KspReadName(SoftwareKey, Name, &Value);
    if (!NT_SUCCESS(Status))
        Status = KspReadName(SoftwareKey, OtherName, &Value);
    if (SoftwareKey != NULL)
        ZwClose(SoftwareKey);
    if (!NT_SUCCESS(Status))
        return Status;

    Text = (PWSTR)Value->Data;
    Text[Value->DataLength / sizeof(WCHAR) - 1] = UNICODE_NULL;
    Status = KspCheckDataLength(Irp, KspOutputLength(Irp), Value->DataLength);
    if (Status == STATUS_SUCCESS)
    {
        RtlCopyMemory(Data, Text, Value->DataLength);
        Irp->IoStatus.Information = Value->DataLength;
    }
    ExFreePool(Value);
    return Status;
}

/* Attributes follow their range in the array of the driver, and in memory in the list for the caller */
static
ULONG
KspAttributesSize(
    _In_ const KSATTRIBUTE_LIST *List)
{
    ULONG Size = sizeof(KSMULTIPLE_ITEM), i;

    for (i = 0; i < List->Count; i++)
        Size += ALIGN_UP_BY(List->Attributes[i]->Size, FILE_QUAD_ALIGNMENT + 1);
    return Size;
}

static
VOID
KspCopyAttributes(
    _In_ const KSATTRIBUTE_LIST *List,
    _Out_ PUCHAR Target)
{
    PKSMULTIPLE_ITEM Header = (PKSMULTIPLE_ITEM)Target;
    ULONG i;

    Header->Size = KspAttributesSize(List);
    Header->Count = List->Count;
    Target += sizeof(*Header);
    for (i = 0; i < List->Count; i++)
    {
        RtlCopyMemory(Target, List->Attributes[i], List->Attributes[i]->Size);
        Target += ALIGN_UP_BY(List->Attributes[i]->Size, FILE_QUAD_ALIGNMENT + 1);
    }
}

static
NTSTATUS
KspReturnRanges(
    _In_ PIRP Irp,
    _Out_ PVOID Data,
    _In_ ULONG RangesCount,
    _In_reads_(RangesCount) const PKSDATARANGE *Ranges,
    _In_ BOOLEAN WithAttributes)
{
    ULONG Length = KspOutputLength(Irp), Needed = sizeof(KSMULTIPLE_ITEM), Count = 0, i;
    PKSMULTIPLE_ITEM Header = Data;
    const KSATTRIBUTE_LIST *List;
    PKSDATARANGE Range;
    PUCHAR Target;

    for (i = 0; i < RangesCount; i++)
    {
        Needed += ALIGN_UP_BY(Ranges[i]->FormatSize, FILE_QUAD_ALIGNMENT + 1);
        Count++;
        if ((Ranges[i]->Flags & KSDATARANGE_ATTRIBUTES) == 0)
            continue;
        ASSERT(i + 1 < RangesCount);
        List = (const KSATTRIBUTE_LIST *)Ranges[++i];
        if (WithAttributes)
        {
            Needed += KspAttributesSize(List);
            Count++;
        }
    }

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
    Header->Count = Count;
    Irp->IoStatus.Information = sizeof(*Header);
    if (Length < Needed)
        return STATUS_SUCCESS;

    Target = (PUCHAR)(Header + 1);
    RtlZeroMemory(Target, Needed - sizeof(*Header));
    for (i = 0; i < RangesCount; i++)
    {
        Range = (PKSDATARANGE)Target;
        RtlCopyMemory(Range, Ranges[i], Ranges[i]->FormatSize);
        Target += ALIGN_UP_BY(Range->FormatSize, FILE_QUAD_ALIGNMENT + 1);
        if ((Range->Flags & KSDATARANGE_ATTRIBUTES) == 0)
            continue;
        List = (const KSATTRIBUTE_LIST *)Ranges[++i];
        if (WithAttributes)
        {
            KspCopyAttributes(List, Target);
            Target += KspAttributesSize(List);
        }
        else
        {
            Range->Flags &= ~(KSDATARANGE_ATTRIBUTES | KSDATARANGE_REQUIRED_ATTRIBUTES);
        }
    }
    ASSERT(Target == (PUCHAR)Data + Needed);
    Irp->IoStatus.Information = Needed;
    return STATUS_SUCCESS;
}

static
NTSTATUS
KspReturnValue(
    _In_ PIRP Irp,
    _Out_ PVOID Data,
    _In_reads_bytes_(Size) const VOID *Value,
    _In_ ULONG Size)
{
    if (KspOutputLength(Irp) < Size)
        return STATUS_BUFFER_TOO_SMALL;
    RtlCopyMemory(Data, Value, Size);
    Irp->IoStatus.Information = Size;
    return STATUS_SUCCESS;
}

NTSTATUS
KspPinProperty(
    _In_ PIRP Irp,
    _In_ PKSPROPERTY Property,
    _Inout_ PVOID Data,
    _In_ const KSP_PINS *Pins)
{
    static const KSPIN_INTERFACE DefaultInterface = DEFINE_KSPIN_INTERFACE_ITEM(KSINTERFACESETID_Standard, KSINTERFACE_STANDARD_STREAMING);
    static const KSPIN_MEDIUM DefaultMedium = DEFINE_KSPIN_MEDIUM_ITEM(KSMEDIUMSETID_Standard, KSMEDIUM_TYPE_ANYINSTANCE);
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    const KSP_PIN *Pin = (const KSP_PIN *)Property;
    const KSPIN_DESCRIPTOR *Descriptor;
    BOOLEAN Attributes;

    PAGED_CODE();

    Irp->IoStatus.Information = 0;
    if (Property->Id == KSPROPERTY_PIN_CTYPES)
        return KspReturnValue(Irp, Data, &Pins->Count, sizeof(Pins->Count));

    if (IoStack->Parameters.DeviceIoControl.InputBufferLength < sizeof(*Pin))
        return STATUS_INVALID_BUFFER_SIZE;
    if (Pin->PinId >= Pins->Count)
        return STATUS_INVALID_PARAMETER;
    Descriptor = KspPinOfId(Pins, Pin->PinId);
    Attributes = (Pin->Flags & KSPROPERTY_PIN_FLAGS_ATTRIBUTE_RANGE_AWARE) != 0;

    switch (Property->Id)
    {
        case KSPROPERTY_PIN_DATAFLOW:
            return KspReturnValue(Irp, Data, &Descriptor->DataFlow, sizeof(Descriptor->DataFlow));
        case KSPROPERTY_PIN_COMMUNICATION:
            return KspReturnValue(Irp, Data, &Descriptor->Communication, sizeof(Descriptor->Communication));
        case KSPROPERTY_PIN_CATEGORY:
            return Descriptor->Category != NULL ? KspReturnValue(Irp, Data, Descriptor->Category, sizeof(GUID)) : STATUS_NOT_FOUND;
        case KSPROPERTY_PIN_NAME:
            return KspReturnName(Irp, Data, Descriptor->Name, Descriptor->Category);
        case KSPROPERTY_PIN_INTERFACES:
            if (Descriptor->InterfacesCount == 0)
                return KsHandleSizedListQuery(Irp, 1, sizeof(KSPIN_INTERFACE), &DefaultInterface);
            return KsHandleSizedListQuery(Irp, Descriptor->InterfacesCount, sizeof(KSPIN_INTERFACE), Descriptor->Interfaces);
        case KSPROPERTY_PIN_MEDIUMS:
            if (Descriptor->MediumsCount == 0)
                return KsHandleSizedListQuery(Irp, 1, sizeof(KSPIN_MEDIUM), &DefaultMedium);
            return KsHandleSizedListQuery(Irp, Descriptor->MediumsCount, sizeof(KSPIN_MEDIUM), Descriptor->Mediums);
        case KSPROPERTY_PIN_DATARANGES:
            return KspReturnRanges(Irp, Data, Descriptor->DataRangesCount, Descriptor->DataRanges, Attributes);
        case KSPROPERTY_PIN_CONSTRAINEDDATARANGES:
            if (Descriptor->ConstrainedDataRangesCount == 0)
                return KspReturnRanges(Irp, Data, Descriptor->DataRangesCount, Descriptor->DataRanges, Attributes);
            return KspReturnRanges(Irp, Data, Descriptor->ConstrainedDataRangesCount, Descriptor->ConstrainedDataRanges, Attributes);
        default:
            return STATUS_NOT_FOUND;
    }
}

NTSTATUS
NTAPI
KsPinPropertyHandler(
    _In_ PIRP Irp,
    _In_ PKSPROPERTY Property,
    _Inout_ PVOID Data,
    _In_ ULONG DescriptorsCount,
    _In_reads_(DescriptorsCount) const KSPIN_DESCRIPTOR *Descriptor)
{
    const KSP_PINS Pins = { DescriptorsCount, sizeof(*Descriptor), Descriptor };

    return KspPinProperty(Irp, Property, Data, &Pins);
}

NTSTATUS
KspIntersectRanges(
    _In_ PIRP Irp,
    _In_ PKSP_PIN Pin,
    _Out_opt_ PVOID Data,
    _In_ const KSP_PINS *Pins,
    _In_ KSP_INTERSECT *Intersect,
    _In_ PVOID Context)
{
    ULONG Left = IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.InputBufferLength, Length, Match, i;
    const KSMULTIPLE_ITEM *List = (const KSMULTIPLE_ITEM *)(Pin + 1);
    const KSPIN_DESCRIPTOR *Descriptor;
    const KSDATARANGE *Known;
    PKSDATARANGE Range;
    NTSTATUS Status;

    PAGED_CODE();

    if (Left < sizeof(*Pin) + sizeof(*List))
        return STATUS_INVALID_BUFFER_SIZE;
    if (Pin->PinId >= Pins->Count)
        return STATUS_INVALID_PARAMETER;
    Left -= sizeof(*Pin);
    if (List->Size < sizeof(*List) || List->Size > Left)
        return STATUS_INVALID_BUFFER_SIZE;
    Left = List->Size - sizeof(*List);
    Descriptor = KspPinOfId(Pins, Pin->PinId);

    Range = (PKSDATARANGE)(List + 1);
    for (i = 0; i < List->Count; i++)
    {
        Status = KspMeasureRange(Range, Left, &Length);
        if (!NT_SUCCESS(Status))
            return Status;
        for (Match = 0; (Known = KspNextMatch(Range, FALSE, Descriptor->DataRangesCount, Descriptor->DataRanges, &Match)) != NULL; )
        {
            Status = Intersect(Irp, Pin, Range, (PKSDATARANGE)Known, Data, Context);
            if (Status != STATUS_NO_MATCH)
                return Status;
        }

        /* The attributes of a range are an item of the list as well */
        if ((Range->Flags & KSDATARANGE_ATTRIBUTES) != 0)
            i++;
        Length = min(ALIGN_UP_BY(Length, FILE_QUAD_ALIGNMENT + 1), Left);
        Range = (PKSDATARANGE)((PUCHAR)Range + Length);
        Left -= Length;
    }
    return STATUS_NO_MATCH;
}

typedef struct _KSP_INTERSECT_ONCE
{
    PFNKSINTERSECTHANDLER Handler;
    PKSDATARANGE Last;
} KSP_INTERSECT_ONCE, *PKSP_INTERSECT_ONCE;

/* This kind of handler does not learn which range matched, so it sees every range of the caller once */
static
NTSTATUS
KspIntersectOnce(
    _In_ PIRP Irp,
    _In_ PKSP_PIN Pin,
    _In_ PKSDATARANGE Range,
    _In_ PKSDATARANGE MatchingRange,
    _Out_opt_ PVOID Data,
    _In_ PVOID Context)
{
    PKSP_INTERSECT_ONCE Once = Context;

    UNREFERENCED_PARAMETER(MatchingRange);

    if (Once->Last == Range)
        return STATUS_NO_MATCH;
    Once->Last = Range;
    return Once->Handler(Irp, Pin, Range, Data);
}

NTSTATUS
NTAPI
KsPinDataIntersection(
    _In_ PIRP Irp,
    _In_ PKSP_PIN Pin,
    _Out_opt_ PVOID Data,
    _In_ ULONG DescriptorsCount,
    _In_reads_(DescriptorsCount) const KSPIN_DESCRIPTOR *Descriptor,
    _In_ PFNKSINTERSECTHANDLER IntersectHandler)
{
    const KSP_PINS Pins = { DescriptorsCount, sizeof(*Descriptor), Descriptor };
    KSP_INTERSECT_ONCE Once = { IntersectHandler, NULL };

    return KspIntersectRanges(Irp, Pin, Data, &Pins, KspIntersectOnce, &Once);
}

NTSTATUS
NTAPI
KsTopologyPropertyHandler(
    _In_ PIRP Irp,
    _In_ PKSPROPERTY Property,
    _Inout_ PVOID Data,
    _In_ const KSTOPOLOGY *Topology)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    const KSP_NODE *Node = (const KSP_NODE *)Property;

    PAGED_CODE();

    Irp->IoStatus.Information = 0;
    switch (Property->Id)
    {
        case KSPROPERTY_TOPOLOGY_CATEGORIES:
            return KsHandleSizedListQuery(Irp, Topology->CategoriesCount, sizeof(GUID), Topology->Categories);
        case KSPROPERTY_TOPOLOGY_NODES:
            return KsHandleSizedListQuery(Irp, Topology->TopologyNodesCount, sizeof(GUID), Topology->TopologyNodes);
        case KSPROPERTY_TOPOLOGY_CONNECTIONS:
            return KsHandleSizedListQuery(Irp, Topology->TopologyConnectionsCount, sizeof(KSTOPOLOGY_CONNECTION), Topology->TopologyConnections);
        case KSPROPERTY_TOPOLOGY_NAME:
            if (IoStack->Parameters.DeviceIoControl.InputBufferLength < sizeof(*Node))
                return STATUS_INVALID_BUFFER_SIZE;
            if (Node->NodeId >= Topology->TopologyNodesCount)
                return STATUS_INVALID_PARAMETER;
            return KspReturnName(Irp, Data, Topology->TopologyNodesNames != NULL ? &Topology->TopologyNodesNames[Node->NodeId] : NULL,
                                 &Topology->TopologyNodes[Node->NodeId]);
        default:
            return STATUS_NOT_FOUND;
    }
}
