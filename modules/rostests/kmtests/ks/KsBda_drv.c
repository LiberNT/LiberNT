/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the template topologies of bdasup.sys
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "KsAv.h"
#include <windef.h>
#include <bdatypes.h>
#include <bdamedia.h>
#include <bdasup.h>
#include "KsBda.h"

/* Types of pins and nodes in the template */
#define PIN_ANTENNA 0
#define PIN_TRANSPORT 1
#define NODE_TUNER 0
#define NODE_DEMODULATOR 1

static const GUID PropertySet = { 0x11111111 };
static const GUID MethodSet = { 0x22222222 };
static const GUID EventSet = { 0x33333333 };
static const GUID TunerType = { 0x44444444 };
static const GUID TunerName = { 0x55555555 };
static const GUID DemodulatorType = { 0x66666666 };
static const GUID TopologySet = { 0xa14ee835, 0x0a23, 0x11d3, { 0x9c, 0xc7, 0x00, 0xc0, 0x4f, 0x79, 0x71, 0xe0 } };
static const GUID ChangeSet = { 0xfd0a5af3, 0xb41d, 0x11d2, { 0x9c, 0x95, 0x00, 0xc0, 0x4f, 0x79, 0x71, 0xe0 } };
static const GUID ConfigurationSet = { 0x71985f45, 0x1ca1, 0x11d3, { 0x9c, 0xc8, 0x00, 0xc0, 0x4f, 0x79, 0x71, 0xe0 } };

static const KSPROPERTY_SET PropertySets[] = { { &PropertySet, 0, NULL, 0, NULL } };
static const KSMETHOD_SET MethodSets[] = { { &MethodSet, 0, NULL, 0, NULL } };
static const KSEVENT_SET EventSets[] = { { &EventSet, 0, NULL } };
static const KSAUTOMATION_TABLE TunerAutomation = { 1, sizeof(KSPROPERTY_ITEM), PropertySets, 1, sizeof(KSMETHOD_ITEM), MethodSets, 0, sizeof(KSEVENT_ITEM), NULL };
static const KSAUTOMATION_TABLE DemodulatorAutomation = { 0, sizeof(KSPROPERTY_ITEM), NULL, 0, sizeof(KSMETHOD_ITEM), NULL, 1, sizeof(KSEVENT_ITEM), EventSets };

static BDA_CHANGE_STATE SeenState;
static ULONG SeenPin;

/* The library gives its answers to the driver, which decides what the program gets */
static
NTSTATUS
NTAPI
GetState(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    UNREFERENCED_PARAMETER(Request);
    UNREFERENCED_PARAMETER(Data);
    return BdaGetChangeState(Irp, &SeenState);
}

static
NTSTATUS
NTAPI
CreatePin(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    UNREFERENCED_PARAMETER(Data);
    return BdaMethodCreatePin(Irp, (PKSMETHOD)Request, &SeenPin);
}

static DEFINE_KSMETHOD_TABLE(ConfigurationItems) { DEFINE_KSMETHOD_ITEM_BDA_CREATE_PIN_FACTORY(CreatePin, NULL) };
static DEFINE_KSMETHOD_TABLE(ChangeItems)
{
    DEFINE_KSMETHOD_ITEM_BDA_START_CHANGES((PFNKSHANDLER)BdaStartChanges, NULL),
    DEFINE_KSMETHOD_ITEM_BDA_CHECK_CHANGES((PFNKSHANDLER)BdaCheckChanges, NULL),
    DEFINE_KSMETHOD_ITEM_BDA_COMMIT_CHANGES((PFNKSHANDLER)BdaCommitChanges, NULL),
    DEFINE_KSMETHOD_ITEM_BDA_GET_CHANGE_STATE(GetState, NULL)
};
static const KSMETHOD_SET ChangeSets[] =
{
    { &ChangeSet, RTL_NUMBER_OF(ChangeItems), ChangeItems, 0, NULL },
    { &ConfigurationSet, RTL_NUMBER_OF(ConfigurationItems), ConfigurationItems, 0, NULL }
};
static const KSAUTOMATION_TABLE FilterAutomation = { 0, sizeof(KSPROPERTY_ITEM), NULL, RTL_NUMBER_OF(ChangeSets), sizeof(KSMETHOD_ITEM), ChangeSets, 0, sizeof(KSEVENT_ITEM), NULL };

static const KSPIN_DESCRIPTOR_EX Pins[] =
{
    { NULL, NULL, { 0, NULL, 0, NULL, RTL_NUMBER_OF(KavRanges), KavRanges, KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_BRIDGE, NULL, NULL, { 0 } }, 0, 1, 0, NULL, NULL },
    { &KavPinDispatch, NULL, { 0, NULL, 0, NULL, RTL_NUMBER_OF(KavRanges), KavRanges, KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_SOURCE, NULL, NULL, { 0 } }, 0, 1, 0, NULL, NULL }
};
static const KSNODE_DESCRIPTOR Nodes[] =
{
    { &TunerAutomation, &TunerType, &TunerName },
    { &DemodulatorAutomation, &DemodulatorType, NULL }
};
static const KSTOPOLOGY_CONNECTION Connections[] =
{
    { KSFILTER_NODE, PIN_ANTENNA, NODE_TUNER, 0 },
    { NODE_TUNER, 1, NODE_DEMODULATOR, 0 },
    { NODE_DEMODULATOR, 1, KSFILTER_NODE, PIN_TRANSPORT }
};
static const ULONG Joints[] = { 1 };
static const BDA_PIN_PAIRING Pairings[] = { { PIN_ANTENNA, PIN_TRANSPORT, 1, 1, 1, 1, RTL_NUMBER_OF(Joints), Joints } };

/* A filter starts with the antenna only, and the network provider makes the rest */
static const KSFILTER_DESCRIPTOR Filter =
{
    &KavPlainFilter, &FilterAutomation, KSFILTER_DESCRIPTOR_VERSION, 0, &KavReference, 1, sizeof(KSPIN_DESCRIPTOR_EX), Pins,
    0, NULL, 0, sizeof(KSNODE_DESCRIPTOR), NULL, 0, NULL, NULL
};
static const KSFILTER_DESCRIPTOR TemplateFilter =
{
    &KavPlainFilter, NULL, KSFILTER_DESCRIPTOR_VERSION, 0, &KavReference, RTL_NUMBER_OF(Pins), sizeof(KSPIN_DESCRIPTOR_EX), Pins,
    0, NULL, RTL_NUMBER_OF(Nodes), sizeof(KSNODE_DESCRIPTOR), Nodes, RTL_NUMBER_OF(Connections), Connections, NULL
};
static const BDA_FILTER_TEMPLATE Template = { &TemplateFilter, RTL_NUMBER_OF(Pairings), Pairings };
static PKSFILTERFACTORY Factory;

static
VOID
AddFilter(
    _In_ PKSDEVICE Device)
{
    ok_eq_hex(BdaCreateFilterFactoryEx(Device, &Filter, &Template, &Factory), STATUS_SUCCESS);
    ok(Factory != NULL, "There is no factory\n");
}

static
NTSTATUS
GetTopology(
    _In_ const KAV_FILE *File,
    _In_ ULONG Id,
    _In_ ULONG Node,
    _Out_writes_bytes_opt_(Length) PVOID Data,
    _In_ ULONG Length,
    _Out_ PULONG Returned)
{
    KSP_NODE Request = { { { { TopologySet, Id, KSPROPERTY_TYPE_GET } } }, Node, 0 };
    const BOOLEAN OfNode = Id == KSPROPERTY_BDA_NODE_METHODS || Id == KSPROPERTY_BDA_NODE_PROPERTIES || Id == KSPROPERTY_BDA_NODE_EVENTS;

    *Returned = 0;
    return KsSynchronousIoControlDevice(File->Object, KernelMode, IOCTL_KS_PROPERTY, &Request, OfNode ? sizeof(Request) : sizeof(Request.Property), Data, Length, Returned);
}

/* A request without room and one with too little learn the size from some of the lists, and others fail */
static
VOID
CompareTopology(
    _In_ const KAV_FILE *File,
    _In_ ULONG Id,
    _In_ ULONG Node,
    _In_reads_bytes_(Size) const VOID *Expected,
    _In_ ULONG Size,
    _In_ NTSTATUS Empty,
    _In_ NTSTATUS Short)
{
    UCHAR Data[256];
    ULONG Returned;
    NTSTATUS Status;

    Status = GetTopology(File, Id, Node, NULL, 0, &Returned);
    ok(Status == Empty, "Request %lu without room: 0x%lx\n", Id, Status);

    /* The sizes of lists of events are not reliable */
    if (Id != KSPROPERTY_BDA_NODE_EVENTS)
        ok(Returned == (Empty == STATUS_BUFFER_TOO_SMALL ? 0 : Size), "Request %lu without room: %lu bytes\n", Id, Returned);
    if (Id != KSPROPERTY_BDA_TEMPLATE_CONNECTIONS)
    {
        Status = GetTopology(File, Id, Node, Data, Size / 2, &Returned);
        ok(Status == Short, "Request %lu with too little room: 0x%lx\n", Id, Status);
        ok(Returned == (Short == STATUS_BUFFER_TOO_SMALL ? 0 : Size), "Request %lu with too little room: %lu bytes\n", Id, Returned);
    }
    RtlFillMemory(Data, sizeof(Data), 0xCC);
    Status = GetTopology(File, Id, Node, Data, sizeof(Data), &Returned);
    ok(Status == STATUS_SUCCESS, "Request %lu: 0x%lx\n", Id, Status);
    ok(Returned == Size, "Request %lu: %lu bytes\n", Id, Returned);
    ok(RtlEqualMemory(Data, Expected, Size), "Request %lu gave something else\n", Id);
    ok(Data[Size] == 0xCC, "Request %lu wrote behind the end\n", Id);
}

static
VOID
TestProperties(
    _In_ const KAV_FILE *File)
{
    static const ULONG Types[] = { 0, 1 };
    static const BDANODE_DESCRIPTOR Descriptors[] = { { NODE_TUNER, { 0x44444444 }, { 0x55555555 } }, { NODE_DEMODULATOR, { 0x66666666 }, { 0 } } };
    UCHAR Data[64];
    ULONG Returned;

    CompareTopology(File, KSPROPERTY_BDA_NODE_TYPES, 0, Types, sizeof(Types), STATUS_MORE_ENTRIES, STATUS_BUFFER_TOO_SMALL);
    CompareTopology(File, KSPROPERTY_BDA_PIN_TYPES, 0, Types, sizeof(Types), STATUS_BUFFER_OVERFLOW, STATUS_BUFFER_TOO_SMALL);
    CompareTopology(File, KSPROPERTY_BDA_TEMPLATE_CONNECTIONS, 0, Connections, sizeof(Connections), STATUS_BUFFER_TOO_SMALL, STATUS_BUFFER_TOO_SMALL);
    CompareTopology(File, KSPROPERTY_BDA_NODE_DESCRIPTORS, 0, Descriptors, sizeof(Descriptors), STATUS_MORE_ENTRIES, STATUS_MORE_ENTRIES);
    CompareTopology(File, KSPROPERTY_BDA_NODE_PROPERTIES, NODE_TUNER, &PropertySet, sizeof(PropertySet), STATUS_MORE_ENTRIES, STATUS_MORE_ENTRIES);
    CompareTopology(File, KSPROPERTY_BDA_NODE_METHODS, NODE_TUNER, &MethodSet, sizeof(MethodSet), STATUS_MORE_ENTRIES, STATUS_BUFFER_TOO_SMALL);
    CompareTopology(File, KSPROPERTY_BDA_NODE_EVENTS, NODE_DEMODULATOR, &EventSet, sizeof(EventSet), STATUS_MORE_ENTRIES, STATUS_BUFFER_TOO_SMALL);

    /* Nothing, and a node that is not there */
    ok_eq_hex(GetTopology(File, KSPROPERTY_BDA_NODE_EVENTS, NODE_TUNER, Data, sizeof(Data), &Returned), STATUS_SUCCESS);
    ok_eq_ulong(Returned, 0UL);
    ok_eq_hex(GetTopology(File, KSPROPERTY_BDA_NODE_PROPERTIES, RTL_NUMBER_OF(Nodes), Data, sizeof(Data), &Returned), STATUS_INVALID_PARAMETER);
}

static
NTSTATUS
GetControllingPin(
    _In_ const KAV_FILE *File,
    _In_ ULONG Node,
    _In_ ULONG Input,
    _In_ ULONG Output,
    _Out_ PULONG Pin)
{
    KSP_BDA_NODE_PIN Request = { { { { TopologySet, KSPROPERTY_BDA_CONTROLLING_PIN_ID, KSPROPERTY_TYPE_GET } } }, Node, Input, Output };
    ULONG Returned;

    *Pin = MAXULONG;
    return KsSynchronousIoControlDevice(File->Object, KernelMode, IOCTL_KS_PROPERTY, &Request, sizeof(Request), Pin, sizeof(*Pin), &Returned);
}

static
NTSTATUS
Change(
    _In_ const KAV_FILE *File,
    _In_ ULONG Id,
    _Out_opt_ BDA_CHANGE_STATE *State)
{
    KSMETHOD Request = { { { ChangeSet, Id, KSMETHOD_TYPE_SEND } } };
    ULONG Returned;

    return KsSynchronousIoControlDevice(File->Object, KernelMode, IOCTL_KS_METHOD, &Request, sizeof(Request), State, State != NULL ? sizeof(*State) : 0, &Returned);
}

static
BDA_CHANGE_STATE
StateOf(
    _In_ const KAV_FILE *File)
{
    BDA_CHANGE_STATE State;

    SeenState = (BDA_CHANGE_STATE)MAXLONG;
    ok_eq_hex(Change(File, KSMETHOD_BDA_GET_CHANGE_STATE, &State), STATUS_SUCCESS);
    return SeenState;
}

static
VOID
TestChanges(
    _In_ const KAV_FILE *File)
{
    ok_eq_int(StateOf(File), BDA_CHANGES_COMPLETE);
    ok_eq_hex(Change(File, KSMETHOD_BDA_START_CHANGES, NULL), STATUS_SUCCESS);
    ok_eq_int(StateOf(File), BDA_CHANGES_COMPLETE);
    ok_eq_hex(Change(File, KSMETHOD_BDA_CHECK_CHANGES, NULL), STATUS_SUCCESS);
    ok_eq_hex(Change(File, KSMETHOD_BDA_COMMIT_CHANGES, NULL), STATUS_SUCCESS);
    ok_eq_int(StateOf(File), BDA_CHANGES_COMPLETE);
}

static
ULONG
CountPins(
    _In_ const KAV_FILE *File)
{
    static const GUID PinSet = { STATIC_KSPROPSETID_Pin };
    ULONG Count = 0;

    ok_eq_hex(KavProperty(File, &PinSet, KSPROPERTY_PIN_CTYPES, KSPROPERTY_TYPE_GET, 0, &Count, sizeof(Count), NULL), STATUS_SUCCESS);
    return Count;
}

/* The network provider makes a pin, connects it to the antenna and asks which pin has the controls of a node */
static
VOID
TestConfiguration(
    _In_ const KAV_FILE *File)
{
    KSM_PIN Pin = { { { { ConfigurationSet, KSMETHOD_BDA_CREATE_PIN_FACTORY, KSMETHOD_TYPE_SEND } } }, { PIN_TRANSPORT }, 0 };
    KSM_PIN_PAIR Pair = { { { { ConfigurationSet, KSMETHOD_BDA_CREATE_TOPOLOGY, KSMETHOD_TYPE_SEND } } }, 0, 1, 0 };
    ULONG Id = MAXULONG, Returned, Node;

    ok_eq_ulong(CountPins(File), 1UL);
    ok_eq_hex(GetControllingPin(File, NODE_TUNER, 0, 1, &Id), STATUS_INVALID_PARAMETER);
    ok_eq_hex(KsSynchronousIoControlDevice(File->Object, KernelMode, IOCTL_KS_METHOD, &Pin, sizeof(Pin), &Id, sizeof(Id), &Returned), STATUS_SUCCESS);
    ok_eq_ulong(SeenPin, 1UL);
    ok_eq_ulong(CountPins(File), 2UL);
    Pin.PinType = RTL_NUMBER_OF(Pins);
    ok_eq_hex(KsSynchronousIoControlDevice(File->Object, KernelMode, IOCTL_KS_METHOD, &Pin, sizeof(Pin), &Id, sizeof(Id), &Returned), STATUS_INVALID_PARAMETER);
    ok_eq_ulong(CountPins(File), 2UL);

    ok_eq_hex(KsSynchronousIoControlDevice(File->Object, KernelMode, IOCTL_KS_METHOD, &Pair, sizeof(Pair), NULL, 0, &Returned), STATUS_SUCCESS);
    Pair.InputPinId = 1;
    Pair.OutputPinId = 0;
    ok_eq_hex(KsSynchronousIoControlDevice(File->Object, KernelMode, IOCTL_KS_METHOD, &Pair, sizeof(Pair), NULL, 0, &Returned), STATUS_INVALID_DEVICE_REQUEST);

    /* The joint lies between the two nodes; whatever is not in front of it belongs to the output pin */
    for (Node = 0; Node <= RTL_NUMBER_OF(Nodes); Node++)
    {
        ok_eq_hex(GetControllingPin(File, Node, 0, 1, &Id), STATUS_SUCCESS);
        ok_eq_ulong(Id, Node == NODE_TUNER ? 0UL : 1UL);
        ok_eq_hex(GetControllingPin(File, Node, 1, 0, &Id), STATUS_SUCCESS);
        ok_eq_ulong(Id, Node == NODE_TUNER ? 1UL : 0UL);
        ok_eq_hex(GetControllingPin(File, Node, 0, 2, &Id), STATUS_INVALID_PARAMETER);
        ok_eq_hex(GetControllingPin(File, Node, 2, 1, &Id), STATUS_INVALID_PARAMETER);
    }
}

/* What the driver can do without the network provider */
static
VOID
TestDirect(VOID)
{
    ULONG Id = MAXULONG;

    KsFilterAcquireControl(KavFilter);
    ok_eq_hex(BdaCreatePin(KavFilter, PIN_ANTENNA, &Id), STATUS_SUCCESS);
    ok_eq_ulong(Id, 2UL);
    ok_eq_hex(BdaCreatePin(KavFilter, RTL_NUMBER_OF(Pins), NULL), STATUS_INVALID_PARAMETER);
    ok_eq_hex(BdaCreateTopology(KavFilter, 2, 1), STATUS_SUCCESS);
    ok_eq_hex(BdaDeletePin(KavFilter, &Id), STATUS_SUCCESS);
    KsFilterReleaseControl(KavFilter);
}

static
VOID
TestBda(VOID)
{
    ULONG Returned;
    KAV_FILE File;

    KavOnAdd = AddFilter;
    if (KavCreate(0, NULL) && !skip(NT_SUCCESS(KavStartDevice()), "The device does not start\n"))
    {
        KavFilter = NULL;
        ok_eq_hex(KavOpenFilter(&KavReference, &File), STATUS_SUCCESS);
        if (!skip(File.Object != NULL && KavFilter != NULL, "There is no filter\n"))
        {
            ok_eq_hex(GetTopology(&File, KSPROPERTY_BDA_NODE_TYPES, 0, NULL, 0, &Returned), STATUS_NOT_FOUND);
            ok_eq_hex(BdaInitFilter(KavFilter, &Template), STATUS_SUCCESS);
            TestProperties(&File);
            TestChanges(&File);
            TestConfiguration(&File);
            TestDirect();
            ok_eq_hex(BdaUninitFilter(KavFilter), STATUS_SUCCESS);
            KavClose(&File);
        }
    }
    KavDelete();
}

static
NTSTATUS
TestMessageHandler(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ ULONG ControlCode,
    _In_ PVOID Buffer OPTIONAL,
    _In_ SIZE_T InLength,
    _Inout_ PSIZE_T OutLength)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Buffer);
    UNREFERENCED_PARAMETER(InLength);
    UNREFERENCED_PARAMETER(OutLength);
    if (ControlCode != IOCTL_BDA_TEST)
        return STATUS_NOT_SUPPORTED;
    TestBda();
    return STATUS_SUCCESS;
}

PDRIVER_OBJECT KmtDriverObject;

NTSTATUS
TestEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PCUNICODE_STRING RegistryPath,
    _Out_ PCWSTR *DeviceName,
    _Inout_ INT *Flags)
{
    UNREFERENCED_PARAMETER(RegistryPath);
    KmtDriverObject = DriverObject;
    *DeviceName = L"KsBda";
    *Flags = TESTENTRY_NO_EXCLUSIVE_DEVICE;
    KmtRegisterMessageHandler(0, NULL, TestMessageHandler);
    return STATUS_SUCCESS;
}

VOID
TestUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);
}
