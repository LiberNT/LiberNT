/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Contract of the static pin and topology properties of ks.sys
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "KsTest.h"

static const GUID MajorId = { 0x8c2f6e4d, 0xa075, 0x414c, { 0xad, 0x93, 0x4f, 0x50, 0x61, 0x72, 0x83, 0x11 } };
static const GUID OtherId = { 0x8c2f6e4d, 0xa075, 0x414c, { 0xad, 0x93, 0x4f, 0x50, 0x61, 0x72, 0x83, 0x12 } };
static const GUID CategoryId = { 0x8c2f6e4d, 0xa075, 0x414c, { 0xad, 0x93, 0x4f, 0x50, 0x61, 0x72, 0x83, 0x13 } };
static const GUID AttributeId = { 0x8c2f6e4d, 0xa075, 0x414c, { 0xad, 0x93, 0x4f, 0x50, 0x61, 0x72, 0x83, 0x14 } };

typedef struct _LONG_RANGE
{
    KSDATARANGE Range;
    ULONG Extra;
    ULONG Guard;
} LONG_RANGE;

static KSATTRIBUTE Attribute;
static PKSATTRIBUTE Attributes[] = { &Attribute };
static KSATTRIBUTE_LIST AttributeList = { RTL_NUMBER_OF(Attributes), Attributes };
static LONG_RANGE LongRange;
static KSDATARANGE PlainRange;
static const PKSDATARANGE RangeList[] = { &LongRange.Range, &PlainRange };
static const PKSDATARANGE AttributeRanges[] = { &PlainRange, (PKSDATARANGE)&AttributeList };
static const PKSDATARANGE ConstrainedList[] = { &PlainRange };
static const KSPIN_MEDIUM Mediums[] = { { { { { 1 }, 2, 3 } } }, { { { { 4 }, 5, 6 } } } };
static const KSPIN_DESCRIPTOR Pins[] =
{
    { 0, NULL, RTL_NUMBER_OF(Mediums), Mediums, RTL_NUMBER_OF(RangeList), RangeList, KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_SINK,
      &CategoryId, NULL, { 0 } },
    { 0, NULL, 0, NULL, RTL_NUMBER_OF(AttributeRanges), AttributeRanges, KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_SOURCE,
      NULL, NULL, { .ConstrainedDataRangesCount = RTL_NUMBER_OF(ConstrainedList), .ConstrainedDataRanges = (PKSDATARANGE *)ConstrainedList } },
};
static ULONG IntersectCalls;
static GUID IntersectMajor;
static NTSTATUS IntersectStatus;

static
NTSTATUS
NTAPI
PinIntersect(
    _In_ PIRP Irp,
    _In_ PKSP_PIN Pin,
    _In_ PKSDATARANGE DataRange,
    _Out_opt_ PVOID Data)
{
    UNREFERENCED_PARAMETER(Data);

    ok_eq_ulong(Pin->PinId, 0UL);
    IntersectCalls++;
    IntersectMajor = DataRange->MajorFormat;
    Irp->IoStatus.Information = 0;
    return IntersectStatus;
}

static
NTSTATUS
NTAPI
PinHandler(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    if (Request->Id == KSPROPERTY_PIN_DATAINTERSECTION)
        return KsPinDataIntersection(Irp, (PKSP_PIN)Request, Data, RTL_NUMBER_OF(Pins), Pins, PinIntersect);
    return KsPinPropertyHandler(Irp, (PKSPROPERTY)Request, Data, RTL_NUMBER_OF(Pins), Pins);
}

static DEFINE_KSPROPERTY_PINSETCONSTRAINED(PinItems, PinHandler, PinHandler, PinHandler);
static const KSPROPERTY_SET PinSets[] = { { &KSPROPSETID_Pin, RTL_NUMBER_OF(PinItems), PinItems, 0, NULL } };

static
NTSTATUS
PinDispatch(
    _In_ PIRP Irp)
{
    return KsPropertyHandler(Irp, RTL_NUMBER_OF(PinSets), PinSets);
}

static
NTSTATUS
PinQuery(
    _In_ ULONG Id,
    _In_ ULONG PinId,
    _In_ ULONG Flags,
    _Out_opt_ PVOID Data,
    _In_ ULONG Length,
    _Out_ PULONG_PTR Information)
{
    KSP_PIN Pin;

    RtlZeroMemory(&Pin, sizeof(Pin));
    Pin.Property.Set = KSPROPSETID_Pin;
    Pin.Property.Id = Id;
    Pin.Property.Flags = KSPROPERTY_TYPE_GET;
    Pin.PinId = PinId;
    Pin.Flags = Flags;
    return KstIoControl(PinDispatch, IOCTL_KS_PROPERTY, &Pin, sizeof(Pin), Data, Length, Information);
}

static
VOID
PinInitialize(VOID)
{
    RtlZeroMemory(&LongRange, sizeof(LongRange));
    LongRange.Range.FormatSize = FIELD_OFFSET(LONG_RANGE, Guard);
    LongRange.Range.MajorFormat = MajorId;
    LongRange.Extra = 0x12345678;
    LongRange.Guard = 0xDEADBEEF;
    RtlZeroMemory(&PlainRange, sizeof(PlainRange));
    PlainRange.FormatSize = sizeof(PlainRange);
    PlainRange.MajorFormat = OtherId;
    RtlZeroMemory(&Attribute, sizeof(Attribute));
    Attribute.Size = sizeof(Attribute);
    Attribute.Attribute = AttributeId;
}

START_TEST(KsPinProperties)
{
    DECLSPEC_ALIGN(8) UCHAR Buffer[512];
    PKSMULTIPLE_ITEM List = (PKSMULTIPLE_ITEM)Buffer;
    PKSDATARANGE Range = (PKSDATARANGE)(List + 1);
    PKSPIN_MEDIUM Medium = (PKSPIN_MEDIUM)(List + 1);
    ULONG_PTR Information;
    ULONG Value;

    if (!KstUsePnpDevice())
        return;
    PinInitialize();
    ok_eq_hex(PinQuery(KSPROPERTY_PIN_CTYPES, 0, 0, &Value, sizeof(Value), &Information), STATUS_SUCCESS);
    ok_eq_ulongptr(Information, sizeof(ULONG));
    ok_eq_ulong(Value, 2UL);
    ok_eq_hex(PinQuery(KSPROPERTY_PIN_DATAFLOW, 1, 0, &Value, sizeof(Value), &Information), STATUS_SUCCESS);
    ok_eq_ulongptr(Information, sizeof(ULONG));
    ok_eq_ulong(Value, (ULONG)KSPIN_DATAFLOW_OUT);
    ok_eq_hex(PinQuery(KSPROPERTY_PIN_COMMUNICATION, 0, 0, &Value, sizeof(Value), &Information), STATUS_SUCCESS);
    ok_eq_ulong(Value, (ULONG)KSPIN_COMMUNICATION_SINK);
    ok_eq_hex(PinQuery(KSPROPERTY_PIN_DATAFLOW, 2, 0, &Value, sizeof(Value), &Information), STATUS_INVALID_PARAMETER);

    ok_eq_hex(PinQuery(KSPROPERTY_PIN_CATEGORY, 0, 0, Buffer, sizeof(GUID), &Information), STATUS_SUCCESS);
    ok_eq_ulongptr(Information, sizeof(GUID));
    ok_bool_true(IsEqualGUID((const GUID *)Buffer, &CategoryId), "Category");
    ok_eq_hex(PinQuery(KSPROPERTY_PIN_CATEGORY, 1, 0, Buffer, sizeof(GUID), &Information), STATUS_NOT_FOUND);
    ok_eq_hex(PinQuery(KSPROPERTY_PIN_NAME, 0, 0, Buffer, sizeof(Buffer), &Information), STATUS_OBJECT_NAME_NOT_FOUND);

    ok_eq_hex(PinQuery(KSPROPERTY_PIN_MEDIUMS, 0, 0, NULL, 0, &Information), STATUS_BUFFER_OVERFLOW);
    ok_eq_ulongptr(Information, sizeof(KSMULTIPLE_ITEM) + sizeof(Mediums));
    ok_eq_hex(PinQuery(KSPROPERTY_PIN_MEDIUMS, 0, 0, Buffer, sizeof(Buffer), &Information), STATUS_SUCCESS);
    ok_eq_ulong(List->Size, (ULONG)(sizeof(KSMULTIPLE_ITEM) + sizeof(Mediums)));
    ok_eq_ulong(List->Count, 2UL);
    ok_eq_size(RtlCompareMemory(Medium, Mediums, sizeof(Mediums)), sizeof(Mediums));
    ok_eq_hex(PinQuery(KSPROPERTY_PIN_MEDIUMS, 1, 0, Buffer, sizeof(Buffer), &Information), STATUS_SUCCESS);
    ok_eq_ulong(List->Count, 1UL);
    ok_bool_true(IsEqualGUID(&Medium->Set, &KSMEDIUMSETID_Standard), "Standard medium");
    ok_eq_hex(PinQuery(KSPROPERTY_PIN_INTERFACES, 0, 0, Buffer, sizeof(Buffer), &Information), STATUS_SUCCESS);
    ok_eq_ulong(List->Count, 1UL);
    ok_bool_true(IsEqualGUID(&Medium->Set, &KSINTERFACESETID_Standard), "Standard interface");
    ok_eq_ulong(Medium->Id, (ULONG)KSINTERFACE_STANDARD_STREAMING);

    /* Every range starts on an eight byte boundary */
    ok_eq_hex(PinQuery(KSPROPERTY_PIN_DATARANGES, 0, 0, NULL, 0, &Information), STATUS_BUFFER_OVERFLOW);
    ok_eq_ulongptr(Information, sizeof(KSMULTIPLE_ITEM) + sizeof(LONG_RANGE) + sizeof(KSDATARANGE));
    RtlFillMemory(Buffer, sizeof(Buffer), 0x55);
    ok_eq_hex(PinQuery(KSPROPERTY_PIN_DATARANGES, 0, 0, Buffer, sizeof(Buffer), &Information), STATUS_SUCCESS);
    ok_eq_ulongptr(Information, sizeof(KSMULTIPLE_ITEM) + sizeof(LONG_RANGE) + sizeof(KSDATARANGE));
    ok_eq_ulong(List->Count, 2UL);
    ok_eq_ulong(Range->FormatSize, (ULONG)FIELD_OFFSET(LONG_RANGE, Guard));
    ok_eq_hex(((const LONG_RANGE *)Range)->Extra, 0x12345678UL);
    Range = (PKSDATARANGE)((PUCHAR)Range + sizeof(LONG_RANGE));
    ok_bool_true(IsEqualGUID(&Range->MajorFormat, &OtherId), "Second range");
    ok_eq_hex(PinQuery(KSPROPERTY_PIN_DATARANGES, 0, 0, Buffer, sizeof(KSMULTIPLE_ITEM), &Information), STATUS_SUCCESS);
    ok_eq_ulongptr(Information, sizeof(KSMULTIPLE_ITEM));
    ok_eq_ulong(List->Count, 2UL);
    ok_eq_hex(PinQuery(KSPROPERTY_PIN_DATARANGES, 0, 0, Buffer, sizeof(KSMULTIPLE_ITEM) + 8, &Information), STATUS_BUFFER_TOO_SMALL);
    ok_eq_hex(PinQuery(KSPROPERTY_PIN_CONSTRAINEDDATARANGES, 0, 0, Buffer, sizeof(Buffer), &Information), STATUS_SUCCESS);
    ok_eq_ulong(List->Count, 2UL);
    ok_eq_hex(PinQuery(KSPROPERTY_PIN_CONSTRAINEDDATARANGES, 1, 0, Buffer, sizeof(Buffer), &Information), STATUS_SUCCESS);
    ok_eq_ulong(List->Count, 1UL);

    /* Attributes are for clients that ask for them */
    PlainRange.Flags = KSDATARANGE_ATTRIBUTES;
    Range = (PKSDATARANGE)(List + 1);
    ok_eq_hex(PinQuery(KSPROPERTY_PIN_DATARANGES, 1, 0, Buffer, sizeof(Buffer), &Information), STATUS_SUCCESS);
    ok_eq_ulongptr(Information, sizeof(KSMULTIPLE_ITEM) + sizeof(KSDATARANGE));
    ok_eq_ulong(List->Count, 1UL);
    ok_eq_hex(Range->Flags, 0UL);
    ok_eq_hex(PinQuery(KSPROPERTY_PIN_DATARANGES, 1, KSPROPERTY_PIN_FLAGS_ATTRIBUTE_RANGE_AWARE, Buffer, sizeof(Buffer), &Information), STATUS_SUCCESS);
    ok_eq_ulongptr(Information, sizeof(KSMULTIPLE_ITEM) + sizeof(KSDATARANGE) + sizeof(KSMULTIPLE_ITEM) + sizeof(KSATTRIBUTE));
    ok_eq_ulong(List->Count, 2UL);
    ok_eq_hex(Range->Flags, (ULONG)KSDATARANGE_ATTRIBUTES);
    List = (PKSMULTIPLE_ITEM)(Range + 1);
    ok_eq_ulong(List->Size, (ULONG)(sizeof(KSMULTIPLE_ITEM) + sizeof(KSATTRIBUTE)));
    ok_eq_ulong(List->Count, 1UL);
    KstReleasePnpDevice();
}

static
NTSTATUS
PinIntersection(
    _In_ const GUID *First,
    _In_ const GUID *Second,
    _In_ ULONG Length)
{
    struct
    {
        KSP_PIN Pin;
        KSMULTIPLE_ITEM List;
        KSDATARANGE Ranges[2];
    } Request;
    ULONG_PTR Information;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.Pin.Property.Set = KSPROPSETID_Pin;
    Request.Pin.Property.Id = KSPROPERTY_PIN_DATAINTERSECTION;
    Request.Pin.Property.Flags = KSPROPERTY_TYPE_GET;
    Request.List.Size = sizeof(Request.List) + sizeof(Request.Ranges);
    Request.List.Count = RTL_NUMBER_OF(Request.Ranges);
    Request.Ranges[0].FormatSize = sizeof(Request.Ranges[0]);
    Request.Ranges[0].MajorFormat = *First;
    Request.Ranges[1].FormatSize = sizeof(Request.Ranges[1]);
    Request.Ranges[1].MajorFormat = *Second;
    IntersectCalls = 0;
    return KstIoControl(PinDispatch, IOCTL_KS_PROPERTY, &Request, Length != 0 ? Length : sizeof(Request), NULL, 0, &Information);
}

START_TEST(KsPinIntersection)
{
    PinInitialize();
    IntersectStatus = STATUS_SUCCESS;
    ok_eq_hex(PinIntersection(&CategoryId, &MajorId, 0), STATUS_SUCCESS);
    ok_eq_ulong(IntersectCalls, 1UL);
    ok_bool_true(IsEqualGUID(&IntersectMajor, &MajorId), "The range of the caller that matches");
    ok_eq_hex(PinIntersection(&GUID_NULL, &MajorId, 0), STATUS_SUCCESS);
    ok_bool_true(IsEqualGUID(&IntersectMajor, &GUID_NULL), "A wildcard matches");
    ok_eq_hex(PinIntersection(&CategoryId, &CategoryId, 0), STATUS_NO_MATCH);
    ok_eq_ulong(IntersectCalls, 0UL);

    /* The next range is tried as long as there is no match, and the first error ends the search */
    IntersectStatus = STATUS_NO_MATCH;
    ok_eq_hex(PinIntersection(&MajorId, &OtherId, 0), STATUS_NO_MATCH);
    ok_eq_ulong(IntersectCalls, 2UL);
    IntersectStatus = STATUS_DEVICE_BUSY;
    ok_eq_hex(PinIntersection(&MajorId, &OtherId, 0), STATUS_DEVICE_BUSY);
    ok_eq_ulong(IntersectCalls, 1UL);

    ok_eq_hex(PinIntersection(&CategoryId, &MajorId, sizeof(KSP_PIN) + sizeof(KSMULTIPLE_ITEM) + sizeof(KSDATARANGE)), STATUS_INVALID_BUFFER_SIZE);
}

static const GUID NodeTypes[] = { { 0x11 }, { 0x22 } };
static const GUID Categories[] = { { 0x33 } };
static const KSTOPOLOGY_CONNECTION Connections[] = { { KSFILTER_NODE, 0, 0, 1 }, { 0, 0, 1, 1 }, { 1, 0, KSFILTER_NODE, 1 } };
static const KSTOPOLOGY Topology =
{
    RTL_NUMBER_OF(Categories), Categories, RTL_NUMBER_OF(NodeTypes), NodeTypes, RTL_NUMBER_OF(Connections), Connections, NULL, 0
};

static
NTSTATUS
NTAPI
TopologyHandler(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    return KsTopologyPropertyHandler(Irp, (PKSPROPERTY)Request, Data, &Topology);
}

static DEFINE_KSPROPERTY_TOPOLOGYSET(TopologyItems, TopologyHandler);
static const KSPROPERTY_SET TopologySets[] = { { &KSPROPSETID_Topology, RTL_NUMBER_OF(TopologyItems), TopologyItems, 0, NULL } };

static
NTSTATUS
TopologyDispatch(
    _In_ PIRP Irp)
{
    return KsPropertyHandler(Irp, RTL_NUMBER_OF(TopologySets), TopologySets);
}

static
NTSTATUS
TopologyQuery(
    _In_ ULONG Id,
    _In_ ULONG NodeId,
    _Out_opt_ PVOID Data,
    _In_ ULONG Length,
    _Out_ PULONG_PTR Information)
{
    KSP_NODE Node;

    RtlZeroMemory(&Node, sizeof(Node));
    Node.Property.Set = KSPROPSETID_Topology;
    Node.Property.Id = Id;
    Node.Property.Flags = KSPROPERTY_TYPE_GET;
    Node.NodeId = NodeId;
    return KstIoControl(TopologyDispatch, IOCTL_KS_PROPERTY, &Node, sizeof(Node), Data, Length, Information);
}

START_TEST(KsTopologyProperties)
{
    DECLSPEC_ALIGN(8) UCHAR Buffer[256];
    PKSMULTIPLE_ITEM List = (PKSMULTIPLE_ITEM)Buffer;
    ULONG_PTR Information;

    if (!KstUsePnpDevice())
        return;
    ok_eq_hex(TopologyQuery(KSPROPERTY_TOPOLOGY_CATEGORIES, 0, Buffer, sizeof(Buffer), &Information), STATUS_SUCCESS);
    ok_eq_ulongptr(Information, sizeof(KSMULTIPLE_ITEM) + sizeof(Categories));
    ok_eq_ulong(List->Count, 1UL);
    ok_eq_hex(TopologyQuery(KSPROPERTY_TOPOLOGY_NODES, 0, Buffer, sizeof(Buffer), &Information), STATUS_SUCCESS);
    ok_eq_ulong(List->Count, 2UL);
    ok_eq_size(RtlCompareMemory(List + 1, NodeTypes, sizeof(NodeTypes)), sizeof(NodeTypes));
    ok_eq_hex(TopologyQuery(KSPROPERTY_TOPOLOGY_CONNECTIONS, 0, NULL, 0, &Information), STATUS_BUFFER_OVERFLOW);
    ok_eq_ulongptr(Information, sizeof(KSMULTIPLE_ITEM) + sizeof(Connections));
    ok_eq_hex(TopologyQuery(KSPROPERTY_TOPOLOGY_CONNECTIONS, 0, Buffer, sizeof(Buffer), &Information), STATUS_SUCCESS);
    ok_eq_ulong(List->Count, 3UL);
    ok_eq_size(RtlCompareMemory(List + 1, Connections, sizeof(Connections)), sizeof(Connections));
    ok_eq_hex(TopologyQuery(KSPROPERTY_TOPOLOGY_NAME, 1, Buffer, sizeof(Buffer), &Information), STATUS_OBJECT_NAME_NOT_FOUND);
    ok_eq_hex(TopologyQuery(KSPROPERTY_TOPOLOGY_NAME, 2, Buffer, sizeof(Buffer), &Information), STATUS_INVALID_PARAMETER);
    KstReleasePnpDevice();
}
