/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     AVStream objects in requests, processing by a filter, topology made at run time, time-outs and connected pins
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "KsAv.h"

#define PIN_IN     0
#define PIN_OUT    1
#define PIN_SOURCE 2

static const GUID OwnSet = { 0x33333333 };
static const GUID OwnNode = { 0x44444444 };
static const KSPIN_INTERFACE StandardInterface = DEFINE_KSPIN_INTERFACE_ITEM(KSINTERFACESETID_Standard, KSINTERFACE_STANDARD_STREAMING);
static const KSPIN_MEDIUM StandardMedium = DEFINE_KSPIN_MEDIUM_ITEM(KSMEDIUMSETID_Standard, KSMEDIUM_TYPE_ANYINSTANCE);

static struct
{
    KSOBJECTTYPE Type;
    PKSFILTER Filter;
    PKSPIN Pin;
    ULONG Node;
    ULONG Calls;
} Seen;

static
NTSTATUS
NTAPI
GetOwn(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    UNREFERENCED_PARAMETER(Request);
    Seen.Type = KsGetObjectTypeFromIrp(Irp);
    Seen.Filter = KsGetFilterFromIrp(Irp);
    Seen.Pin = KsGetPinFromIrp(Irp);
    Seen.Node = KsGetNodeIdFromIrp(Irp);
    Seen.Calls++;
    *(PULONG)Data = 5;
    return STATUS_SUCCESS;
}

static const KSPROPERTY_ITEM OwnProperties[] = { { 0, { GetOwn }, sizeof(KSPROPERTY), sizeof(ULONG), { NULL }, NULL, 0, NULL, NULL, 0 } };
static const KSPROPERTY_SET OwnSets[] = { { &OwnSet, RTL_NUMBER_OF(OwnProperties), OwnProperties, 0, NULL } };
static const KSAUTOMATION_TABLE OwnAutomation = { RTL_NUMBER_OF(OwnSets), sizeof(KSPROPERTY_ITEM), OwnSets, 0, sizeof(KSMETHOD_ITEM), NULL, 0, sizeof(KSEVENT_ITEM), NULL };
static const KSNODE_DESCRIPTOR Nodes[] = { { &OwnAutomation, &OwnNode, NULL }, { &OwnAutomation, &OwnNode, NULL } };
static const KSTOPOLOGY_CONNECTION Connections[] = { { KSFILTER_NODE, PIN_IN, 0, 1 }, { 0, 0, KSFILTER_NODE, PIN_OUT } };

static DECLARE_SIMPLE_FRAMING_EX(Framing, STATIC_KSMEMORY_TYPE_KERNEL_NONPAGED, KSALLOCATOR_REQUIREMENTF_SYSTEM_MEMORY, 2, 0, 64, 64);

#define TEST_PIN(Dispatch, Flow, Communication, Flags) \
    { \
        Dispatch, &OwnAutomation, \
        { 1, &StandardInterface, 1, &StandardMedium, RTL_NUMBER_OF(KavRanges), KavRanges, Flow, Communication, NULL, NULL, { 0 } }, \
        Flags, 1, 0, &Framing, NULL \
    }

static const KSPIN_DESCRIPTOR_EX Pins[] =
{
    TEST_PIN(&KavPinDispatch, KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_SINK, 0),
    TEST_PIN(&KavPinDispatch, KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_SINK, 0),
    TEST_PIN(&KavPinDispatch, KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_SOURCE, 0)
};

static const KSFILTER_DESCRIPTOR Filter =
{
    &KavPlainFilter, &OwnAutomation, KSFILTER_DESCRIPTOR_VERSION, 0, &KavReference, RTL_NUMBER_OF(Pins), sizeof(Pins[0]), Pins,
    0, NULL, RTL_NUMBER_OF(Nodes), sizeof(Nodes[0]), Nodes, RTL_NUMBER_OF(Connections), Connections, NULL
};

typedef struct _OBJECT_TEST
{
    KAV_FILE Filter;
    KAV_FILE Other;
    KAV_FILE Files[2];
} OBJECT_TEST, *POBJECT_TEST;

static
VOID
ObjectEnd(
    _Inout_ POBJECT_TEST Test)
{
    KavClose(&Test->Files[1]);
    KavClose(&Test->Files[0]);
    KavClose(&Test->Other);
    KavClose(&Test->Filter);
    KavDelete();
}

static
BOOLEAN
ObjectBegin(
    _Out_ POBJECT_TEST Test,
    _In_ const KSFILTER_DESCRIPTOR *Description)
{
    RtlZeroMemory(Test, sizeof(*Test));
    if (!KavBegin(Description))
        return FALSE;
    ok_eq_hex(KavOpenFilter(&KavReference, &Test->Filter), STATUS_SUCCESS);
    KavClear();
    if (!skip(Test->Filter.Object != NULL, "There is no filter\n"))
        return TRUE;
    ObjectEnd(Test);
    return FALSE;
}

static
VOID
AskOwn(
    _In_ const KAV_FILE *File,
    _In_ ULONG Flags,
    _In_ ULONG Node)
{
    ULONG Value = 0;

    RtlZeroMemory(&Seen, sizeof(Seen));
    ok_eq_hex(KavProperty(File, &OwnSet, 0, KSPROPERTY_TYPE_GET | Flags, Node, &Value, sizeof(Value), NULL), STATUS_SUCCESS);
    ok_eq_ulong(Value, 5UL);
    ok_eq_ulong(Seen.Calls, 1UL);
}

START_TEST(KsAvObject)
{
    UCHAR Buffer[16];
    OBJECT_TEST Test;
    ULONG Value = 0;

    if (!ObjectBegin(&Test, &Filter))
        return;

    /* The node is read without a look at the flag */
    AskOwn(&Test.Filter, 0, 7);
    ok_eq_ulong(Seen.Node, 7UL);
    AskOwn(&Test.Filter, 0, 0);
    ok_eq_int(Seen.Type, KsObjectTypeFilter);
    ok_eq_pointer(Seen.Filter, KavFilter);
    ok_eq_pointer(Seen.Pin, NULL);
    ok_eq_ulong(Seen.Node, 0UL);
    AskOwn(&Test.Filter, KSPROPERTY_TYPE_TOPOLOGY, 1);
    ok_eq_int(Seen.Type, KsObjectTypeFilter);
    ok_eq_ulong(Seen.Node, 1UL);
    ok_eq_hex(KavProperty(&Test.Filter, &OwnSet, 0, KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_TOPOLOGY, 2, &Value, sizeof(Value), NULL), STATUS_INVALID_DEVICE_REQUEST);

    ok_eq_hex(KavConnect(&Test.Filter, PIN_IN, NULL, &Test.Files[0]), STATUS_SUCCESS);
    if (!skip(Test.Files[0].Object != NULL && KavPinsCount != 0, "There is no pin\n"))
    {
        AskOwn(&Test.Files[0], 0, 0);
        ok_eq_int(Seen.Type, KsObjectTypePin);
        ok_eq_pointer(Seen.Filter, KavFilter);
        ok_eq_pointer(Seen.Pin, KavPins[0]);
        ok_eq_pointer(KsGetObjectFromFileObject(Test.Files[0].Object), KavPins[0]);
        ok_eq_int(KsGetObjectTypeFromFileObject(Test.Files[0].Object), KsObjectTypePin);

        /* Nobody is at the other end of a sink that a client has opened */
        ok_eq_pointer(KsPinGetConnectedPinFileObject(KavPins[0]), NULL);
        ok_eq_pointer(KsPinGetConnectedPinDeviceObject(KavPins[0]), NULL);
    }
    ok_eq_pointer(KsGetObjectFromFileObject(Test.Filter.Object), KavFilter);
    ok_eq_int(KsGetObjectTypeFromFileObject(Test.Filter.Object), KsObjectTypeFilter);

    KsAcquireControl(KavFilter);
    KsReleaseControl(KavFilter);
    KsFilterAcquireProcessingMutex(KavFilter);
    KsFilterReleaseProcessingMutex(KavFilter);

    /* The bus of the test device has no data */
    ok_eq_ulong(KsDeviceGetBusData(Kav.Device, 0, Buffer, 0, sizeof(Buffer)), 0UL);
    ok_eq_ulong(KsDeviceSetBusData(Kav.Device, 0, Buffer, 0, sizeof(Buffer)), 0UL);
    ObjectEnd(&Test);
}

/* ---- Topology that is made when the filter is there ---- */

static ULONG CreateMore;

static
NTSTATUS
NTAPI
GrowingCreate(
    _In_ PKSFILTER TheFilter,
    _In_ PIRP Irp)
{
    /* Windows 11 stops with a connection to a pin that was made at run time */
    static const KSTOPOLOGY_CONNECTION New[] = { { 0, 0, 2, 1 }, { 2, 0, KSFILTER_NODE, PIN_OUT } };
    ULONG Id = MAXULONG;

    UNREFERENCED_PARAMETER(Irp);
    KavFilter = TheFilter;
    if (CreateMore == 0)
        return STATUS_SUCCESS;
    CreateMore--;
    ok_eq_hex(KsFilterCreateNode(TheFilter, &Nodes[0], &Id), STATUS_SUCCESS);
    ok_eq_ulong(Id, 2UL);
    ok_eq_hex(KsFilterCreatePinFactory(TheFilter, &Pins[PIN_IN], &Id), STATUS_SUCCESS);
    ok_eq_ulong(Id, 3UL);
    ok_eq_hex(KsFilterAddTopologyConnections(TheFilter, RTL_NUMBER_OF(New), New), STATUS_SUCCESS);
    return STATUS_SUCCESS;
}

static const KSFILTER_DISPATCH GrowingDispatch = { GrowingCreate, NULL, NULL, NULL };
static const KSFILTER_DESCRIPTOR GrowingFilter =
{
    &GrowingDispatch, &OwnAutomation, KSFILTER_DESCRIPTOR_VERSION, 0, &KavReference, RTL_NUMBER_OF(Pins), sizeof(Pins[0]), Pins,
    0, NULL, RTL_NUMBER_OF(Nodes), sizeof(Nodes[0]), Nodes, RTL_NUMBER_OF(Connections), Connections, NULL
};

START_TEST(KsAvTopology)
{
    DECLSPEC_ALIGN(8) UCHAR Buffer[256];
    PKSMULTIPLE_ITEM List = (PKSMULTIPLE_ITEM)Buffer;
    PKSTOPOLOGY_CONNECTION Links = (PKSTOPOLOGY_CONNECTION)(List + 1);
    OBJECT_TEST Test;
    PKSFILTER First;
    ULONG Value;

    CreateMore = 0;
    if (!ObjectBegin(&Test, &GrowingFilter))
        return;
    First = KavFilter;
    CreateMore = 1;
    ok_eq_hex(KavOpenFilter(&KavReference, &Test.Other), STATUS_SUCCESS);
    if (!skip(Test.Other.Object != NULL, "There is no second filter\n"))
    {
        ok_eq_hex(KavProperty(&Test.Other, &KSPROPSETID_Pin, KSPROPERTY_PIN_CTYPES, KSPROPERTY_TYPE_GET, 0, &Value, sizeof(Value), NULL), STATUS_SUCCESS);
        ok_eq_ulong(Value, 4UL);
        RtlZeroMemory(Buffer, sizeof(Buffer));
        ok_eq_hex(KavProperty(&Test.Other, &KSPROPSETID_Topology, KSPROPERTY_TOPOLOGY_NODES, KSPROPERTY_TYPE_GET, 0, Buffer, sizeof(Buffer), NULL), STATUS_SUCCESS);
        ok_eq_ulong(List->Count, 3UL);
        RtlZeroMemory(Buffer, sizeof(Buffer));
        ok_eq_hex(KavProperty(&Test.Other, &KSPROPSETID_Topology, KSPROPERTY_TOPOLOGY_CONNECTIONS, KSPROPERTY_TYPE_GET, 0, Buffer, sizeof(Buffer), NULL), STATUS_SUCCESS);
        ok_eq_ulong(List->Count, 4UL);
        if (List->Count == 4)
            ok_eq_ulong(Links[3].ToNodePin, (ULONG)PIN_OUT);
        AskOwn(&Test.Other, KSPROPERTY_TYPE_TOPOLOGY, 2);
        ok_eq_ulong(Seen.Node, 2UL);
        ok_eq_hex(KavConnect(&Test.Other, 3, NULL, &Test.Files[0]), STATUS_SUCCESS);
        KavClose(&Test.Files[0]);
    }

    /* The first instance of the filter has only what the description says */
    ok_eq_hex(KavProperty(&Test.Filter, &KSPROPSETID_Pin, KSPROPERTY_PIN_CTYPES, KSPROPERTY_TYPE_GET, 0, &Value, sizeof(Value), NULL), STATUS_SUCCESS);
    ok_eq_ulong(Value, 3UL);

    /* It can be added to with the control mutex held and without it */
    ok_eq_hex(KsFilterCreatePinFactory(First, &Pins[PIN_IN], &Value), STATUS_SUCCESS);
    ok_eq_ulong(Value, 3UL);
    KsFilterAcquireControl(First);
    ok_eq_hex(KsFilterCreatePinFactory(First, &Pins[PIN_IN], &Value), STATUS_SUCCESS);
    ok_eq_ulong(Value, 4UL);
    ok_eq_hex(KsFilterCreateNode(First, &Nodes[0], &Value), STATUS_SUCCESS);
    ok_eq_ulong(Value, 2UL);
    KsFilterReleaseControl(First);
    ok_eq_hex(KsFilterCreateNode(First, &Nodes[0], &Value), STATUS_SUCCESS);
    ok_eq_ulong(Value, 3UL);
    ok_eq_hex(KavProperty(&Test.Filter, &KSPROPSETID_Pin, KSPROPERTY_PIN_CTYPES, KSPROPERTY_TYPE_GET, 0, &Value, sizeof(Value), NULL), STATUS_SUCCESS);
    ok_eq_ulong(Value, 5UL);
    ObjectEnd(&Test);
}

/* ---- A filter that processes the frames of all its pins together ---- */

static struct
{
    ULONG InCount;
    ULONG OutCount;
    ULONG InBytes;
    ULONG OutBytes;
    BOOLEAN InTerminate;
} Processed;
static NTSTATUS ProcessStatus;

static
NTSTATUS
NTAPI
FilterProcess(
    _In_ PKSFILTER TheFilter,
    _In_ PKSPROCESSPIN_INDEXENTRY Index)
{
    PKSPROCESSPIN In, Out;

    KavLog(KavFilterProcess, TheFilter == KavFilter);
    Processed.InCount = Index[PIN_IN].Count;
    Processed.OutCount = Index[PIN_OUT].Count;
    if (Processed.InCount == 0 || Processed.OutCount == 0)
        return STATUS_PENDING;
    In = Index[PIN_IN].Pins[0];
    Out = Index[PIN_OUT].Pins[0];
    Processed.InBytes = In->BytesAvailable;
    Processed.OutBytes = Out->BytesAvailable;
    Processed.InTerminate = In->Terminate;
    In->BytesUsed = Out->BytesUsed = min(In->BytesAvailable, Out->BytesAvailable);
    RtlCopyMemory(Out->Data, In->Data, In->BytesUsed);
    return ProcessStatus;
}

static NTSTATUS NTAPI ProcessorCreate(_In_ PKSFILTER TheFilter, _In_ PIRP Irp) { UNREFERENCED_PARAMETER(Irp); KavFilter = TheFilter; return STATUS_SUCCESS; }

static const KSFILTER_DISPATCH ProcessorDispatch = { ProcessorCreate, NULL, FilterProcess, NULL };
static const KSPIN_DESCRIPTOR_EX ProcessorPins[] =
{
    TEST_PIN(NULL, KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_SINK, 0),
    TEST_PIN(NULL, KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_SINK, 0)
};
static const KSFILTER_DESCRIPTOR Processor =
{
    &ProcessorDispatch, NULL, KSFILTER_DESCRIPTOR_VERSION, 0, &KavReference, RTL_NUMBER_OF(ProcessorPins), sizeof(ProcessorPins[0]), ProcessorPins,
    0, NULL, 0, sizeof(KSNODE_DESCRIPTOR), NULL, 0, NULL, NULL
};

START_TEST(KsAvProcess)
{
    KAV_STREAM In, Out;
    OBJECT_TEST Test;
    PKSGATE Gate;

    ProcessStatus = STATUS_SUCCESS;
    if (!ObjectBegin(&Test, &Processor))
        return;
    ok_eq_hex(KavConnect(&Test.Filter, PIN_IN, NULL, &Test.Files[0]), STATUS_SUCCESS);
    ok_eq_hex(KavConnect(&Test.Filter, PIN_OUT, NULL, &Test.Files[1]), STATUS_SUCCESS);
    if (skip(Test.Files[0].Object != NULL && Test.Files[1].Object != NULL, "There are no pins\n"))
    {
        ObjectEnd(&Test);
        return;
    }
    Gate = KsFilterGetAndGate(KavFilter);
    ok(Gate != NULL, "The filter has no gate\n");
    ok_eq_hex(KavSetState(&Test.Files[0], KSSTATE_PAUSE), STATUS_SUCCESS);
    ok_eq_hex(KavSetState(&Test.Files[1], KSSTATE_PAUSE), STATUS_SUCCESS);
    KavClear();

    /* The filter waits until every pin has a frame */
    KavStream(&In, &Test.Files[0], TRUE, 1, 24);
    ok_eq_hex(In.Status, STATUS_PENDING);
    KavExpectNothing();
    if (Gate != NULL)
        ok_eq_long(Gate->Count, 0L);
    KavStream(&Out, &Test.Files[1], FALSE, 1, 0);
    KavExpect({ KavFilterProcess, 1 });
    ok_eq_ulong(Processed.InCount, 1UL);
    ok_eq_ulong(Processed.OutCount, 1UL);
    ok_eq_ulong(Processed.InBytes, 24UL);
    ok_eq_ulong(Processed.OutBytes, 64UL);
    ok_bool_false(Processed.InTerminate, "The pin ends its frame by itself");
    ok_bool_true(KavIsDone(&In), "The input is used up");
    ok_bool_false(KavIsDone(&Out), "The output has room");

    /* The output frame is given back when it is full */
    KavStream(&In, &Test.Files[0], TRUE, 1, 64);
    KavExpect({ KavFilterProcess, 1 });
    ok_eq_ulong(Processed.OutBytes, 40UL);
    ok_bool_true(KavIsDone(&Out), "The output is full");
    ok_eq_hex(Out.IoStatus.Status, STATUS_SUCCESS);
    ok_eq_ulong(Out.Headers[0].DataUsed, 64UL);
    ok_eq_ulong(Out.Data[0][0], 0x10UL);
    ok_bool_false(KavIsDone(&In), "There is input left");
    ok_eq_hex(KavSetState(&Test.Files[0], KSSTATE_STOP), STATUS_SUCCESS);
    ok_bool_true(KavIsDone(&In), "Done when the pin stops");
    KavExpectNothing();
    ObjectEnd(&Test);
}

/* ---- Time-outs of frames ---- */

static KEVENT TimeoutEvent;

static
VOID
NTAPI
TimedOut(
    _In_ PKSSTREAM_POINTER StreamPointer)
{
    KavLog(KavCancelClone, KeGetCurrentIrql());
    KsStreamPointerDelete(StreamPointer);
    KeSetEvent(&TimeoutEvent, IO_NO_INCREMENT, FALSE);
}

START_TEST(KsAvTimeout)
{
    PKSSTREAM_POINTER Pointer, Clone = NULL;
    LARGE_INTEGER Limit;
    KAV_STREAM Stream;
    OBJECT_TEST Test;

    Limit.QuadPart = -50000000LL;
    KeInitializeEvent(&TimeoutEvent, NotificationEvent, FALSE);
    if (!ObjectBegin(&Test, &Filter))
        return;
    ok_eq_hex(KavConnect(&Test.Filter, PIN_IN, NULL, &Test.Files[0]), STATUS_SUCCESS);
    if (skip(Test.Files[0].Object != NULL && KavPinsCount != 0, "There is no pin\n"))
    {
        ObjectEnd(&Test);
        return;
    }
    ok_eq_hex(KavSetState(&Test.Files[0], KSSTATE_RUN), STATUS_SUCCESS);
    KavStream(&Stream, &Test.Files[0], TRUE, 1, 8);
    Pointer = KsPinGetLeadingEdgeStreamPointer(KavPins[0], KSSTREAM_POINTER_STATE_LOCKED);
    ok(Pointer != NULL, "No leading edge\n");
    if (Pointer != NULL)
    {
        ok_eq_hex(KsStreamPointerClone(Pointer, KsStreamPointerDelete, 0, &Clone), STATUS_SUCCESS);
        ok_eq_hex(KsStreamPointerAdvance(Pointer), STATUS_DEVICE_NOT_READY);
        ok_bool_false(KavIsDone(&Stream), "Done with a clone on the frame");
    }
    if (Clone != NULL)
    {
        KavClear();

        /* An hour does not pass, and the time that is canceled does not count */
        KsStreamPointerScheduleTimeout(Clone, TimedOut, 36000000000ULL);
        KsStreamPointerCancelTimeout(Clone);
        KeFlushQueuedDpcs();
        KavExpectNothing();
        KsStreamPointerScheduleTimeout(Clone, TimedOut, 0);
        ok_eq_hex(KeWaitForSingleObject(&TimeoutEvent, Executive, KernelMode, FALSE, &Limit), STATUS_SUCCESS);
        KavExpect({ KavCancelClone, DISPATCH_LEVEL });
        ok_bool_true(KavIsDone(&Stream), "Done without the clone");
        ok_eq_hex(Stream.IoStatus.Status, STATUS_SUCCESS);
    }
    ObjectEnd(&Test);
}

/* ---- A source that is connected to a sink ---- */

START_TEST(KsAvSource)
{
    OBJECT_TEST Test;
    PKSPIN Sink, Source;

    if (!ObjectBegin(&Test, &Filter))
        return;
    trace("A source without a sink: 0x%lx\n", KavConnect(&Test.Filter, PIN_SOURCE, NULL, &Test.Files[1]));
    ok_eq_pointer(Test.Files[1].Object, NULL);
    ok_eq_hex(KavOpenFilter(&KavReference, &Test.Other), STATUS_SUCCESS);
    ok_eq_hex(KavConnect(&Test.Filter, PIN_IN, NULL, &Test.Files[0]), STATUS_SUCCESS);
    ok_eq_hex(KavConnect(&Test.Other, PIN_SOURCE, Test.Files[0].Handle, &Test.Files[1]), STATUS_SUCCESS);
    if (!skip(Test.Files[1].Object != NULL && KavPinsCount == 2, "There is no source\n"))
    {
        Sink = KavPins[0];
        Source = KavPins[1];
        ok_eq_pointer(KsPinGetConnectedPinFileObject(Source), Test.Files[0].Object);
        ok_eq_pointer(KsPinGetConnectedPinDeviceObject(Source), IoGetRelatedDeviceObject(Test.Files[0].Object));
        ok_eq_pointer(KsPinGetConnectedPinFileObject(Sink), NULL);
        ok_eq_int(Source->ConnectionIsExternal, FALSE);
        KavClear();

        /* TODO: Windows tells the sink only when the source follows, because pins of one driver share their circuit */
        ok_eq_hex(KavSetState(&Test.Files[0], KSSTATE_ACQUIRE), STATUS_SUCCESS);
        ok_eq_hex(KavSetState(&Test.Files[1], KSSTATE_ACQUIRE), STATUS_SUCCESS);
        KavExpect({ KavPinState, KAV_STATES(KSSTATE_STOP, KSSTATE_ACQUIRE) }, { KavPinState, KAV_STATES(KSSTATE_STOP, KSSTATE_ACQUIRE) });
        ok_eq_hex(KavSetState(&Test.Files[1], KSSTATE_STOP), STATUS_SUCCESS);
        ok_eq_hex(KavSetState(&Test.Files[0], KSSTATE_STOP), STATUS_SUCCESS);
    }
    ObjectEnd(&Test);
}

/* ---- Frames that a source puts into the circuit by itself ---- */

static struct
{
    PKSPIN Pin;
    PVOID Data;
    ULONG Size;
    PVOID Context;
    NTSTATUS Status;
    ULONG Calls;
} Returned;

static
VOID
NTAPI
FrameReturned(
    _In_ PKSPIN Pin,
    _In_reads_bytes_opt_(Size) PVOID Data,
    _In_opt_ ULONG Size,
    _In_opt_ PMDL Mdl,
    _In_opt_ PVOID Context,
    _In_ NTSTATUS Status)
{
    UNREFERENCED_PARAMETER(Mdl);
    Returned.Pin = Pin;
    Returned.Data = Data;
    Returned.Size = Size;
    Returned.Context = Context;
    Returned.Status = Status;
    Returned.Calls++;
}

START_TEST(KsAvInject)
{
    static UCHAR Frame[24];
    OBJECT_TEST Test;
    PKSPIN Source;

    RtlFillMemory(Frame, sizeof(Frame), 0x5A);
    RtlZeroMemory(&Returned, sizeof(Returned));
    if (!ObjectBegin(&Test, &Filter))
        return;
    ok_eq_hex(KavOpenFilter(&KavReference, &Test.Other), STATUS_SUCCESS);
    ok_eq_hex(KavConnect(&Test.Filter, PIN_IN, NULL, &Test.Files[0]), STATUS_SUCCESS);
    ok_eq_hex(KavConnect(&Test.Other, PIN_SOURCE, Test.Files[0].Handle, &Test.Files[1]), STATUS_SUCCESS);
    if (skip(Test.Files[1].Object != NULL && KavPinsCount == 2, "There is no source\n"))
    {
        ObjectEnd(&Test);
        return;
    }
    Source = KavPins[1];
    KsPinRegisterFrameReturnCallback(Source, FrameReturned);

    /* A stopped pin gives the frame back at once */
    ok_eq_hex(KsPinSubmitFrame(Source, Frame, sizeof(Frame), NULL, &Returned), STATUS_DEVICE_NOT_READY);
    ok_eq_ulong(Returned.Calls, 1UL);
    ok_eq_hex(Returned.Status, STATUS_DEVICE_NOT_READY);
    ok_eq_pointer(Returned.Pin, Source);
    ok_eq_pointer(Returned.Data, Frame);
    ok_eq_ulong(Returned.Size, (ULONG)sizeof(Frame));
    ok_eq_pointer(Returned.Context, &Returned);
    ObjectEnd(&Test);
}

/* ---- Pins that share an input of the gate of their filter ---- */

static PKSPIN GatePins[2];
static KSGATE OrGate;

static
NTSTATUS
NTAPI
GatePinCreate(
    _In_ PKSPIN Pin,
    _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(Irp);
    GatePins[Pin->Id] = Pin;
    KsPinAttachOrGate(Pin, &OrGate);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
GateProcess(
    _In_ PKSFILTER TheFilter,
    _In_ PKSPROCESSPIN_INDEXENTRY Index)
{
    UNREFERENCED_PARAMETER(TheFilter);
    KavLog(KavFilterProcess, Index[0].Pins[0]->BytesAvailable << 8 | Index[1].Pins[0]->BytesAvailable);
    return STATUS_PENDING;
}

static const KSPIN_DISPATCH GatePinDispatch = { GatePinCreate, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL };
static const KSFILTER_DISPATCH GateDispatch = { ProcessorCreate, NULL, GateProcess, NULL };
static const KSPIN_DESCRIPTOR_EX GatePinDescriptors[] =
{
    TEST_PIN(&GatePinDispatch, KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_SINK, 0),
    TEST_PIN(&GatePinDispatch, KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_SINK, 0)
};
static const KSPIN_DESCRIPTOR_EX FreePinDescriptors[] =
{
    TEST_PIN(&GatePinDispatch, KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_SINK, KSPIN_FLAG_FRAMES_NOT_REQUIRED_FOR_PROCESSING),
    TEST_PIN(&GatePinDispatch, KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_SINK, KSPIN_FLAG_FRAMES_NOT_REQUIRED_FOR_PROCESSING)
};
static const KSFILTER_DESCRIPTOR GateFilter =
{
    &GateDispatch, NULL, KSFILTER_DESCRIPTOR_VERSION, 0, &KavReference, RTL_NUMBER_OF(GatePinDescriptors), sizeof(GatePinDescriptors[0]), GatePinDescriptors,
    0, NULL, 0, sizeof(KSNODE_DESCRIPTOR), NULL, 0, NULL, NULL
};
static const KSFILTER_DESCRIPTOR FreeFilter =
{
    &GateDispatch, NULL, KSFILTER_DESCRIPTOR_VERSION, 0, &KavReference, RTL_NUMBER_OF(FreePinDescriptors), sizeof(FreePinDescriptors[0]), FreePinDescriptors,
    0, NULL, 0, sizeof(KSNODE_DESCRIPTOR), NULL, 0, NULL, NULL
};

static
VOID
RunGate(
    _In_ const KSFILTER_DESCRIPTOR *Description,
    _In_ BOOLEAN Processed_)
{
    OBJECT_TEST Test;
    KAV_STREAM Stream;

    KsGateInitializeOr(&OrGate, NULL);
    if (!ObjectBegin(&Test, Description))
        return;
    ok_eq_hex(KavConnect(&Test.Filter, 0, NULL, &Test.Files[0]), STATUS_SUCCESS);
    ok_eq_hex(KavConnect(&Test.Filter, 1, NULL, &Test.Files[1]), STATUS_SUCCESS);
    if (!skip(Test.Files[0].Object != NULL && Test.Files[1].Object != NULL, "There are no pins\n"))
    {
        ok_eq_hex(KavSetState(&Test.Files[0], KSSTATE_PAUSE), STATUS_SUCCESS);
        ok_eq_hex(KavSetState(&Test.Files[1], KSSTATE_PAUSE), STATUS_SUCCESS);
        trace("The gate counts %ld before the frame\n", OrGate.Count);
        KavClear();
        KavStream(&Stream, &Test.Files[1], TRUE, 1, 9);
        trace("The gate counts %ld behind the frame\n", OrGate.Count);
        if (Processed_)
            KavExpect({ KavFilterProcess, 9 });
        else
            KavExpectNothing();
        ok_eq_hex(KavSetState(&Test.Files[1], KSSTATE_STOP), STATUS_SUCCESS);
        ok_bool_true(KavIsDone(&Stream), "Done when the pin stops");
    }
    ObjectEnd(&Test);
}

/* An open gate starts the filter only when no pin insists on a frame of its own */
START_TEST(KsAvGate)
{
    RunGate(&GateFilter, FALSE);
    RunGate(&FreeFilter, TRUE);
}
