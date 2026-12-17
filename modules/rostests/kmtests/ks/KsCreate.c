/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Contract of the create requests of ks.sys
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "KsTest.h"

static const GUID MajorId = { 0x8c2f6e4d, 0xa075, 0x414c, { 0xad, 0x93, 0x4f, 0x50, 0x61, 0x72, 0x83, 0x01 } };
static const GUID SubId = { 0x8c2f6e4d, 0xa075, 0x414c, { 0xad, 0x93, 0x4f, 0x50, 0x61, 0x72, 0x83, 0x02 } };
static const GUID SpecifierId = { 0x8c2f6e4d, 0xa075, 0x414c, { 0xad, 0x93, 0x4f, 0x50, 0x61, 0x72, 0x83, 0x03 } };
static const GUID OtherId = { 0x8c2f6e4d, 0xa075, 0x414c, { 0xad, 0x93, 0x4f, 0x50, 0x61, 0x72, 0x83, 0x04 } };
static const KSPIN_INTERFACE StandardInterface = DEFINE_KSPIN_INTERFACE_ITEM(KSINTERFACESETID_Standard, KSINTERFACE_STANDARD_STREAMING);
static const KSPIN_MEDIUM StandardMedium = DEFINE_KSPIN_MEDIUM_ITEM(KSMEDIUMSETID_Standard, KSMEDIUM_TYPE_ANYINSTANCE);

typedef struct _CONNECT_REQUEST
{
    KSPIN_CONNECT Connect;
    KSDATAFORMAT Format;
} CONNECT_REQUEST, *PCONNECT_REQUEST;

static KSDATARANGE Ranges[2];
static const PKSDATARANGE RangeList[] = { &Ranges[0], &Ranges[1] };
static const KSPIN_DESCRIPTOR Descriptors[] =
{
    { 1, &StandardInterface, 1, &StandardMedium, RTL_NUMBER_OF(RangeList), RangeList, KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_SINK, NULL, NULL, { 0 } },
    { 0, NULL, 0, NULL, RTL_NUMBER_OF(RangeList), RangeList, KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_SOURCE, NULL, NULL, { 0 } },
    { 0, NULL, 0, NULL, RTL_NUMBER_OF(RangeList), RangeList, KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_BOTH, NULL, NULL, { 0 } },
    { 0, NULL, 0, NULL, RTL_NUMBER_OF(RangeList), RangeList, KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_NONE, NULL, NULL, { 0 } },
    { 0, NULL, 0, NULL, RTL_NUMBER_OF(RangeList), RangeList, KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_BRIDGE, NULL, NULL, { 0 } },
};

static
VOID
CreateDefaults(
    _Out_ PCONNECT_REQUEST Request,
    _In_ ULONG PinId)
{
    RtlZeroMemory(Request, sizeof(*Request));
    Request->Connect.Interface = StandardInterface;
    Request->Connect.Medium = StandardMedium;
    Request->Connect.PinId = PinId;
    Request->Connect.Priority.PriorityClass = KSPRIORITY_NORMAL;
    Request->Connect.Priority.PrioritySubClass = 1;
    Request->Format.FormatSize = sizeof(Request->Format);
    Request->Format.MajorFormat = MajorId;
    Request->Format.SubFormat = SubId;
    Request->Format.Specifier = SpecifierId;
}

static const CONNECT_REQUEST *SentRequest;
static ULONG SentLength;

static
NTSTATUS
ConnectHandler(
    _In_ PIRP Irp)
{
    PKSPIN_CONNECT Connect = NULL;
    NTSTATUS Status;

    Status = KsValidateConnectRequest(Irp, RTL_NUMBER_OF(Descriptors), Descriptors, &Connect);
    if (NT_SUCCESS(Status))
    {
        ok(Connect != NULL && RtlCompareMemory(Connect, SentRequest, SentLength) == SentLength, "The parameters differ\n");
        ok_eq_ulongptr((ULONG_PTR)Connect & FILE_QUAD_ALIGNMENT, 0);
    }
    return Status;
}

static
NTSTATUS
CreateConnect(
    _In_ const CONNECT_REQUEST *Request,
    _In_ ULONG Length)
{
    SentRequest = Request;
    SentLength = Length;
    return KstOpen(ConnectHandler, KSSTRING_Pin, Request, Length, NULL);
}

START_TEST(KsCreateRequest)
{
    CONNECT_REQUEST Request;

    if (!KstStartDevice())
        return;
    Ranges[0].FormatSize = sizeof(Ranges[0]);
    Ranges[0].MajorFormat = MajorId;
    Ranges[0].SubFormat = SubId;
    Ranges[0].Specifier = SpecifierId;
    Ranges[1].FormatSize = sizeof(Ranges[1]);
    Ranges[1].MajorFormat = OtherId;

    CreateDefaults(&Request, 0);
    ok_eq_hex(CreateConnect(&Request, sizeof(Request)), STATUS_SUCCESS);
    CreateDefaults(&Request, RTL_NUMBER_OF(Descriptors));
    ok_eq_hex(CreateConnect(&Request, sizeof(Request)), STATUS_INVALID_PARAMETER_3);
    CreateDefaults(&Request, 0);
    ok_eq_hex(CreateConnect(&Request, sizeof(Request) - sizeof(WCHAR)), STATUS_INVALID_BUFFER_SIZE);

    /* The interface and the medium are those of the pin, or the standard ones if it has none */
    Request.Connect.Interface.Id = 7;
    ok_eq_hex(CreateConnect(&Request, sizeof(Request)), STATUS_NO_MATCH);
    CreateDefaults(&Request, 0);
    Request.Connect.Medium.Set = OtherId;
    ok_eq_hex(CreateConnect(&Request, sizeof(Request)), STATUS_NO_MATCH);
    CreateDefaults(&Request, 2);
    ok_eq_hex(CreateConnect(&Request, sizeof(Request)), STATUS_SUCCESS);
    Request.Connect.Interface.Id = 7;
    ok_eq_hex(CreateConnect(&Request, sizeof(Request)), STATUS_NO_MATCH);

    /* Only a source pin has a pin to connect to */
    CreateDefaults(&Request, 0);
    Request.Connect.PinToHandle = (HANDLE)4;
    ok_eq_hex(CreateConnect(&Request, sizeof(Request)), STATUS_INVALID_PARAMETER_4);
    CreateDefaults(&Request, 1);
    ok_eq_hex(CreateConnect(&Request, sizeof(Request)), STATUS_INVALID_PARAMETER_4);
    Request.Connect.PinToHandle = (HANDLE)4;
    ok_eq_hex(CreateConnect(&Request, sizeof(Request)), STATUS_SUCCESS);
    CreateDefaults(&Request, 2);
    Request.Connect.PinToHandle = (HANDLE)4;
    ok_eq_hex(CreateConnect(&Request, sizeof(Request)), STATUS_SUCCESS);
    CreateDefaults(&Request, 3);
    ok_eq_hex(CreateConnect(&Request, sizeof(Request)), STATUS_INVALID_PARAMETER_4);
    CreateDefaults(&Request, 4);
    ok_eq_hex(CreateConnect(&Request, sizeof(Request)), STATUS_SUCCESS);

    /* A range without an identifier takes every format, and a format is always exact */
    CreateDefaults(&Request, 0);
    Request.Format.SubFormat = OtherId;
    ok_eq_hex(CreateConnect(&Request, sizeof(Request)), STATUS_NO_MATCH);
    Request.Format.MajorFormat = OtherId;
    ok_eq_hex(CreateConnect(&Request, sizeof(Request)), STATUS_SUCCESS);
    CreateDefaults(&Request, 0);
    RtlZeroMemory(&Request.Format.SubFormat, sizeof(GUID));
    ok_eq_hex(CreateConnect(&Request, sizeof(Request)), STATUS_INVALID_PARAMETER_6);
    CreateDefaults(&Request, 0);
    RtlZeroMemory(&Request.Format.MajorFormat, sizeof(GUID));
    ok_eq_hex(CreateConnect(&Request, sizeof(Request)), STATUS_INVALID_PARAMETER_6);
    CreateDefaults(&Request, 0);
    RtlZeroMemory(&Request.Format.Specifier, sizeof(GUID));
    ok_eq_hex(CreateConnect(&Request, sizeof(Request)), STATUS_INVALID_PARAMETER_6);
    CreateDefaults(&Request, 0);
    Request.Format.FormatSize = sizeof(Request.Format) + 8;
    ok_eq_hex(CreateConnect(&Request, sizeof(Request)), STATUS_INVALID_BUFFER_SIZE);
    Request.Format.FormatSize = sizeof(Request.Format) - 8;
    ok_eq_hex(CreateConnect(&Request, sizeof(Request)), STATUS_INVALID_BUFFER_SIZE);
    KstStopDevice();
}

static
NTSTATUS
ClockHandler(
    _In_ PIRP Irp)
{
    PKSCLOCK_CREATE Request = NULL;
    NTSTATUS Status;

    Status = KsValidateClockCreateRequest(Irp, &Request);
    if (NT_SUCCESS(Status))
        ok(Request != NULL && Request->CreateFlags == 0, "The parameters differ\n");
    return Status;
}

START_TEST(KsCreateClockRequest)
{
    KSCLOCK_CREATE Clock = { 0 };

    if (!KstStartDevice())
        return;
    ok_eq_hex(KstOpen(ClockHandler, KSSTRING_Clock, &Clock, sizeof(Clock), NULL), STATUS_SUCCESS);
    ok_eq_hex(KstOpen(ClockHandler, KSSTRING_Clock, &Clock, sizeof(Clock) - sizeof(WCHAR), NULL), STATUS_INVALID_BUFFER_SIZE);
    Clock.CreateFlags = 1;
    ok_eq_hex(KstOpen(ClockHandler, KSSTRING_Clock, &Clock, sizeof(Clock), NULL), STATUS_INVALID_PARAMETER);
    KstStopDevice();
}

static
NTSTATUS
AllocatorHandler(
    _In_ PIRP Irp)
{
    PKSALLOCATOR_FRAMING Request = NULL;
    NTSTATUS Status;

    Status = KsValidateAllocatorCreateRequest(Irp, &Request);
    if (NT_SUCCESS(Status))
    {
        ok_eq_ulongptr((ULONG_PTR)Request & FILE_QUAD_ALIGNMENT, 0);
        ok(Request != NULL && Request->FrameSize == 100, "The parameters differ\n");
    }
    return Status;
}

static
NTSTATUS
AllocatorRequest(
    _In_ ULONG Options)
{
    KSALLOCATOR_FRAMING Framing;

    RtlZeroMemory(&Framing, sizeof(Framing));
    Framing.OptionsFlags = Options;
    Framing.PoolType = NonPagedPool;
    Framing.Frames = 2;
    Framing.FrameSize = 100;
    Framing.FileAlignment = FILE_QUAD_ALIGNMENT;
    return KstOpen(AllocatorHandler, KSSTRING_Allocator, &Framing, sizeof(Framing), NULL);
}

START_TEST(KsCreateAllocatorRequest)
{
    if (!KstStartDevice())
        return;
    ok_eq_hex(AllocatorRequest(0), STATUS_SUCCESS);
    ok_eq_hex(AllocatorRequest(KSALLOCATOR_OPTIONF_SYSTEM_MEMORY), STATUS_SUCCESS);
    ok_eq_hex(AllocatorRequest(0x80000000), STATUS_INVALID_PARAMETER);
    KstStopDevice();
}

static ULONG SentNode;

static
NTSTATUS
NodeHandler(
    _In_ PIRP Irp)
{
    static const GUID Nodes[] = { { 1 }, { 2 } };
    KSTOPOLOGY Topology = { 0, NULL, RTL_NUMBER_OF(Nodes), Nodes, 0, NULL, NULL, 0 };
    PKSNODE_CREATE Request = NULL;
    NTSTATUS Status;

    Status = KsValidateTopologyNodeCreateRequest(Irp, &Topology, &Request);
    if (NT_SUCCESS(Status))
        ok(Request != NULL && Request->Node == SentNode, "The parameters differ\n");
    return Status;
}

static
NTSTATUS
NodeRequest(
    _In_ ULONG NodeId)
{
    KSNODE_CREATE Node;

    Node.CreateFlags = 0;
    Node.Node = SentNode = NodeId;
    return KstOpen(NodeHandler, KSSTRING_TopologyNode, &Node, sizeof(Node), NULL);
}

START_TEST(KsCreateNodeRequest)
{
    if (!KstStartDevice())
        return;
    ok_eq_hex(NodeRequest(1), STATUS_SUCCESS);
    ok_eq_hex(NodeRequest(2), STATUS_INVALID_PARAMETER);
    ok_eq_hex(NodeRequest(KSFILTER_NODE), STATUS_SUCCESS);
    KstStopDevice();
}
