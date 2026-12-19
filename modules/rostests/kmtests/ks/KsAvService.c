/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Clocks, connections, locks, power and other services for AVStream pins and filters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <punknown.h>
#include "KsAv.h"

static const KSPIN_INTERFACE StandardInterface = DEFINE_KSPIN_INTERFACE_ITEM(KSINTERFACESETID_Standard, KSINTERFACE_STANDARD_STREAMING);
static const KSPIN_MEDIUM StandardMedium = DEFINE_KSPIN_MEDIUM_ITEM(KSMEDIUMSETID_Standard, KSMEDIUM_TYPE_ANYINSTANCE);
static const GUID UserUnknownId = { 0, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const GUID ControlId = { STATIC_IID_IKsControl };
static const GUID OtherId = { 0x6a0d4c33, 0x8e53, 0x4f2a, { 0x8b, 0x71, 0x2d, 0x3e, 0x4f, 0x50, 0x61, 0x72 } };

const GUID KSPROPSETID_Stream = { STATIC_KSPROPSETID_Stream };

#define PIN_IN     0
#define PIN_CLOCK  1
#define PIN_SOURCE 2

#define TEST_PIN(Flow, Communication, Flags) \
    { \
        &KavPinDispatch, NULL, \
        { 1, &StandardInterface, 1, &StandardMedium, RTL_NUMBER_OF(KavRanges), KavRanges, Flow, Communication, NULL, NULL, { 0 } }, \
        Flags, 1, 0, &Framing, NULL \
    }

static DECLARE_SIMPLE_FRAMING_EX(Framing, STATIC_KSMEMORY_TYPE_KERNEL_NONPAGED, KSALLOCATOR_REQUIREMENTF_SYSTEM_MEMORY, 2, 0, 64, 64);

static const KSPIN_DESCRIPTOR_EX Pins[] =
{
    TEST_PIN(KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_SINK, 0),
    TEST_PIN(KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_SINK, KSPIN_FLAG_IMPLEMENT_CLOCK),
    TEST_PIN(KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_SOURCE, 0)
};

static const KSFILTER_DESCRIPTOR Filter =
{
    &KavPlainFilter, NULL, KSFILTER_DESCRIPTOR_VERSION, 0, &KavReference, RTL_NUMBER_OF(Pins), sizeof(Pins[0]), Pins,
    0, NULL, 0, sizeof(KSNODE_DESCRIPTOR), NULL, 0, NULL, NULL
};

typedef struct _SERVICE_TEST
{
    KAV_FILE Filter;
    KAV_FILE Other;
    KAV_FILE Files[2];
} SERVICE_TEST, *PSERVICE_TEST;

static
VOID
ServiceEnd(
    _Inout_ PSERVICE_TEST Test)
{
    KavClose(&Test->Files[1]);
    KavClose(&Test->Files[0]);
    KavClose(&Test->Other);
    KavClose(&Test->Filter);
    KavDelete();
}

/* With a source there are two pins, the sink is the first one */
static
BOOLEAN
ServiceBegin(
    _Out_ PSERVICE_TEST Test,
    _In_ ULONG PinId,
    _In_ BOOLEAN Source)
{
    RtlZeroMemory(Test, sizeof(*Test));
    if (!KavBegin(&Filter))
        return FALSE;
    ok_eq_hex(KavOpenFilter(&KavReference, &Test->Filter), STATUS_SUCCESS);
    if (Test->Filter.Object != NULL)
        ok_eq_hex(KavConnect(&Test->Filter, PinId, NULL, &Test->Files[0]), STATUS_SUCCESS);
    if (Source && Test->Files[0].Object != NULL)
    {
        ok_eq_hex(KavOpenFilter(&KavReference, &Test->Other), STATUS_SUCCESS);
        ok_eq_hex(KavConnect(&Test->Other, PIN_SOURCE, Test->Files[0].Handle, &Test->Files[1]), STATUS_SUCCESS);
    }
    KavClear();
    if (!skip(KavPinsCount == (Source ? 2UL : 1UL), "There is no pin\n"))
        return TRUE;
    ServiceEnd(Test);
    return FALSE;
}

static
NTSTATUS
SetObject(
    _In_ const KAV_FILE *Pin,
    _In_ ULONG Id,
    _In_opt_ HANDLE Handle)
{
    return KavProperty(Pin, &KSPROPSETID_Stream, Id, KSPROPERTY_TYPE_SET, 0, &Handle, sizeof(Handle), NULL);
}

/* The same with a handle that has only these rights */
static
VOID
SetWithAccess(
    _In_ const KAV_FILE *Pin,
    _In_ ULONG Id,
    _In_ HANDLE Object,
    _In_ ACCESS_MASK Access,
    _In_ NTSTATUS Expected)
{
    PFILE_OBJECT File;
    HANDLE Handle;
    NTSTATUS Status;

    Status = ObReferenceObjectByHandle(Object, 0, *IoFileObjectType, KernelMode, (PVOID *)&File, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Status = ObOpenObjectByPointer(File, 0, NULL, Access, *IoFileObjectType, KernelMode, &Handle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = SetObject(Pin, Id, Handle);
        ok(Status == Expected, "Property %lu with access 0x%lx: 0x%lx, expected 0x%lx\n", Id, Access, Status, Expected);
        ZwClose(Handle);
    }
    ObDereferenceObject(File);
}

static
VOID
TestObjectRights(
    _In_ const KAV_FILE *Pin,
    _In_ ULONG Id,
    _In_ HANDLE Object,
    _In_ HANDLE Wrong)
{
    HANDLE Value = (HANDLE)5;
    ULONG Returned = 0;

    /* Nobody gets the object back */
    ok_eq_hex(KavProperty(Pin, &KSPROPSETID_Stream, Id, KSPROPERTY_TYPE_GET, 0, &Value, sizeof(Value), &Returned), STATUS_SUCCESS);
    ok_eq_pointer(Value, NULL);
    ok_eq_ulong(Returned, (ULONG)sizeof(Value));

    /* A handle of the kernel is none of user mode */
    ok_eq_hex(SetObject(Pin, Id, Object), STATUS_INVALID_HANDLE);
    SetWithAccess(Pin, Id, Object, SYNCHRONIZE, STATUS_ACCESS_DENIED);
    SetWithAccess(Pin, Id, Object, FILE_READ_DATA, STATUS_ACCESS_DENIED);
    SetWithAccess(Pin, Id, Object, FILE_WRITE_DATA | SYNCHRONIZE, STATUS_ACCESS_DENIED);
    SetWithAccess(Pin, Id, Wrong, FILE_READ_DATA | SYNCHRONIZE, STATUS_PROPSET_NOT_FOUND);
    SetWithAccess(Pin, Id, Object, FILE_READ_DATA | SYNCHRONIZE, STATUS_SUCCESS);
    ok_eq_hex(SetObject(Pin, Id, NULL), STATUS_SUCCESS);
}

START_TEST(KsAvClock)
{
    KSALLOCATOR_FRAMING Simple = { 0 };
    PIKSREFERENCECLOCK Clock = (PIKSREFERENCECLOCK)1;
    HANDLE ClockHandle = NULL, Allocator = NULL;
    KSCLOCK_CREATE Create = { 0 };
    KSRESOLUTION Resolution;
    SERVICE_TEST Test;
    LONGLONG System = 0;
    KSSTATE State;
    KIRQL OldIrql;

    if (!ServiceBegin(&Test, PIN_CLOCK, FALSE))
        return;
    Simple.RequirementsFlags = KSALLOCATOR_REQUIREMENTF_SYSTEM_MEMORY;
    Simple.PoolType = NonPagedPool;
    Simple.Frames = 2;
    Simple.FrameSize = 64;
    ok_eq_hex(KsCreateClock(Test.Files[0].Handle, &Create, &ClockHandle), STATUS_SUCCESS);
    ok_eq_hex(KsCreateAllocator(Test.Files[0].Handle, &Simple, &Allocator), STATUS_SUCCESS);
    if (!skip(ClockHandle != NULL && Allocator != NULL, "The objects are missing\n"))
    {
        TestObjectRights(&Test.Files[0], KSPROPERTY_STREAM_MASTERCLOCK, ClockHandle, Allocator);
        TestObjectRights(&Test.Files[0], KSPROPERTY_STREAM_ALLOCATOR, Allocator, ClockHandle);

        /* Without a master clock nothing is returned */
        ok_eq_hex(KsPinGetReferenceClockInterface(KavPins[0], &Clock), STATUS_DEVICE_NOT_READY);
        ok_eq_pointer(Clock, (PIKSREFERENCECLOCK)1);
        SetWithAccess(&Test.Files[0], KSPROPERTY_STREAM_MASTERCLOCK, ClockHandle, FILE_READ_DATA | SYNCHRONIZE, STATUS_SUCCESS);
        ok_eq_hex(KsPinGetReferenceClockInterface(KavPins[0], &Clock), STATUS_SUCCESS);
    }
    if (!skip(Clock != NULL && Clock != (PIKSREFERENCECLOCK)1, "There is no clock\n"))
    {
        /* The time of a clock that is stopped is the one that the driver sets */
        KsPinSetPinClockTime(KavPins[0], 100);
        ok_eq_longlong(Clock->lpVtbl->GetTime(Clock), 100LL);
        KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
        KsPinSetPinClockTime(KavPins[0], 5000);
        KeLowerIrql(OldIrql);
        ok_eq_longlong(Clock->lpVtbl->GetTime(Clock), 5000LL);
        ok_eq_longlong(Clock->lpVtbl->GetCorrelatedTime(Clock, &System), 5000LL);
        ok(System != 0, "There is no system time\n");
        ok_eq_hex(Clock->lpVtbl->GetState(Clock, &State), STATUS_SUCCESS);
        ok_eq_int(State, KSSTATE_STOP);
        ok_eq_hex(Clock->lpVtbl->GetResolution(Clock, &Resolution), STATUS_SUCCESS);
        Clock->lpVtbl->Release(Clock);

        /* Both objects stay as they are until the pin stops */
        for (State = KSSTATE_ACQUIRE; State <= KSSTATE_RUN; State++)
        {
            ok_eq_hex(KavSetState(&Test.Files[0], State), STATUS_SUCCESS);
            SetWithAccess(&Test.Files[0], KSPROPERTY_STREAM_MASTERCLOCK, ClockHandle, FILE_READ_DATA | SYNCHRONIZE, STATUS_INVALID_DEVICE_STATE);
            SetWithAccess(&Test.Files[0], KSPROPERTY_STREAM_ALLOCATOR, Allocator, FILE_READ_DATA | SYNCHRONIZE, STATUS_INVALID_DEVICE_STATE);
            ok_eq_hex(SetObject(&Test.Files[0], KSPROPERTY_STREAM_MASTERCLOCK, NULL), STATUS_INVALID_DEVICE_STATE);
        }
        ok_eq_hex(KavSetState(&Test.Files[0], KSSTATE_STOP), STATUS_SUCCESS);
        ok_eq_hex(SetObject(&Test.Files[0], KSPROPERTY_STREAM_MASTERCLOCK, NULL), STATUS_SUCCESS);
        ok_eq_hex(KsPinGetReferenceClockInterface(KavPins[0], &Clock), STATUS_DEVICE_NOT_READY);
    }
    if (ClockHandle != NULL)
        ZwClose(ClockHandle);
    if (Allocator != NULL)
        ZwClose(Allocator);
    ServiceEnd(&Test);
}

START_TEST(KsAvLock)
{
    PKSPIN Source = (PKSPIN)1, Delegate = (PKSPIN)1;
    const BOOLEAN Before = KeAreApcsDisabled();
    SERVICE_TEST Test;

    if (!ServiceBegin(&Test, PIN_IN, FALSE))
        return;
    KsPinAcquireProcessingMutex(KavPins[0]);
    ok_irql(PASSIVE_LEVEL);
    ok_eq_bool(KeAreApcsDisabled(), TRUE);
    ok_eq_bool(KeAreAllApcsDisabled(), FALSE);
    KsPinReleaseProcessingMutex(KavPins[0]);
    ok_eq_bool(KeAreApcsDisabled(), Before);

    /* A pin that splits nothing has no relations */
    KsPinGetCopyRelationships(KavPins[0], &Source, &Delegate);
    ok_eq_pointer(Source, NULL);
    ok_eq_pointer(Delegate, NULL);
    ServiceEnd(&Test);
}

typedef NTSTATUS (NTAPI *GET_INTERFACE)(_In_ PKSPIN Pin, _In_ const GUID *InterfaceId, _Out_ PVOID *Interface);

static
VOID
AskConnected(
    _In_ GET_INTERFACE Get,
    _In_ PKSPIN Pin,
    _In_ const GUID *InterfaceId,
    _In_ NTSTATUS Expected)
{
    PUNKNOWN Interface = (PUNKNOWN)1;
    NTSTATUS Status = Get(Pin, InterfaceId, (PVOID *)&Interface);

    ok_eq_hex(Status, Expected);
    if (!NT_SUCCESS(Status))
        ok_eq_pointer(Interface, NULL);
    else if (Interface != NULL)
        Interface->lpVtbl->Release(Interface);
}

/* Both ends of a connection inside the class driver find each other. Its interfaces have the identifiers of user mode. */
START_TEST(KsAvConnected)
{
    SERVICE_TEST Test;
    ULONG i;

    if (!ServiceBegin(&Test, PIN_IN, TRUE))
        return;
    for (i = 0; i < 2; i++)
    {
        AskConnected(KsPinGetConnectedPinInterface, KavPins[i], &UserUnknownId, STATUS_SUCCESS);
        AskConnected(KsPinGetConnectedPinInterface, KavPins[i], &ControlId, STATUS_SUCCESS);
        AskConnected(KsPinGetConnectedPinInterface, KavPins[i], &IID_IUnknown, STATUS_NOINTERFACE);
        AskConnected(KsPinGetConnectedPinInterface, KavPins[i], &OtherId, STATUS_NOINTERFACE);
        AskConnected(KsPinGetConnectedFilterInterface, KavPins[i], &UserUnknownId, STATUS_SUCCESS);
        AskConnected(KsPinGetConnectedFilterInterface, KavPins[i], &ControlId, STATUS_SUCCESS);
        AskConnected(KsPinGetConnectedFilterInterface, KavPins[i], &IID_IUnknown, STATUS_NOINTERFACE);
        AskConnected(KsPinGetConnectedFilterInterface, KavPins[i], &OtherId, STATUS_NOINTERFACE);
    }
    ServiceEnd(&Test);
}

static ULONG HandshakeCalls;

static
NTSTATUS
NTAPI
ShakeHands(
    _In_ PKSPIN Pin,
    _In_ PKSHANDSHAKE In,
    _In_ PKSHANDSHAKE Out)
{
    HandshakeCalls++;
    ok_eq_pointer(Pin, KavPins[0]);
    ok_eq_pointer(In->Argument1, (PVOID)5);
    ok_eq_pointer(In->Argument2, (PVOID)6);
    Out->ProtocolId = In->ProtocolId;
    Out->Argument1 = (PVOID)77;
    Out->Argument2 = (PVOID)88;
    return STATUS_SUCCESS;
}

static
VOID
OfferHand(
    _In_ const KAV_FILE *File,
    _In_ ULONG InputLength,
    _In_ ULONG OutputLength,
    _In_ NTSTATUS Expected)
{
    KSHANDSHAKE In = { OtherId, (PVOID)5, (PVOID)6 }, Out = { { 0 }, NULL, NULL };
    ULONG Returned = 0;

    ok_eq_hex(KsSynchronousIoControlDevice(File->Object, KernelMode, IOCTL_KS_HANDSHAKE, &In, InputLength, &Out, OutputLength, &Returned), Expected);
    ok_eq_ulong(Returned, NT_SUCCESS(Expected) ? (ULONG)sizeof(Out) : 0UL);
    ok_eq_pointer(Out.Argument1, NT_SUCCESS(Expected) ? (PVOID)77 : NULL);
    ok_eq_pointer(Out.Argument2, NT_SUCCESS(Expected) ? (PVOID)88 : NULL);
}

/* A protocol that the class driver does not know is for the routine of the pin */
START_TEST(KsAvHandshake)
{
    const ULONG Size = sizeof(KSHANDSHAKE);
    SERVICE_TEST Test;

    HandshakeCalls = 0;
    if (!ServiceBegin(&Test, PIN_IN, TRUE))
        return;
    OfferHand(&Test.Files[0], Size, Size, STATUS_INVALID_DEVICE_REQUEST);
    OfferHand(&Test.Files[0], Size - 1, Size, STATUS_INVALID_BUFFER_SIZE);
    KsPinRegisterHandshakeCallback(KavPins[0], ShakeHands);
    OfferHand(&Test.Files[0], Size - 1, Size, STATUS_INVALID_BUFFER_SIZE);
    OfferHand(&Test.Files[0], Size, Size - 1, STATUS_INVALID_BUFFER_SIZE);
    OfferHand(&Test.Files[1], Size, Size, STATUS_INVALID_DEVICE_REQUEST);
    ok_eq_ulong(HandshakeCalls, 0UL);
    OfferHand(&Test.Files[0], Size, Size, STATUS_SUCCESS);
    ok_eq_ulong(HandshakeCalls, 1UL);
    ServiceEnd(&Test);
}

static ULONG IrpsReturned;
static PKSPIN IrpPin;

static
VOID
NTAPI
IrpReturned(
    _In_ PKSPIN Pin,
    _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(Irp);
    IrpPin = Pin;
    IrpsReturned++;
}

/* The source hears of a frame when it comes back, not when it goes */
START_TEST(KsAvIrpReturn)
{
    PKSSTREAM_POINTER Leading;
    SERVICE_TEST Test;

    IrpsReturned = 0;
    IrpPin = NULL;
    if (!ServiceBegin(&Test, PIN_IN, TRUE))
        return;
    KsPinRegisterIrpCompletionCallback(KavPins[1], IrpReturned);
    ok_eq_hex(KavSetState(&Test.Files[0], KSSTATE_ACQUIRE), STATUS_SUCCESS);
    ok_eq_hex(KavSetState(&Test.Files[1], KSSTATE_ACQUIRE), STATUS_SUCCESS);
    ok_eq_hex(KavSetState(&Test.Files[0], KSSTATE_PAUSE), STATUS_SUCCESS);
    ok_eq_hex(KavSetState(&Test.Files[1], KSSTATE_PAUSE), STATUS_SUCCESS);
    Leading = KsPinGetLeadingEdgeStreamPointer(KavPins[1], KSSTREAM_POINTER_STATE_LOCKED);
    ok(Leading != NULL, "The source has no frame\n");
    if (Leading != NULL)
    {
        Leading->StreamHeader->DataUsed = 8;
        ok_eq_hex(KsStreamPointerAdvance(Leading), STATUS_SUCCESS);
        KsStreamPointerUnlock(Leading, FALSE);
        ok_eq_ulong(IrpsReturned, 0UL);
        Leading = KsPinGetLeadingEdgeStreamPointer(KavPins[0], KSSTREAM_POINTER_STATE_LOCKED);
        ok(Leading != NULL, "The sink has no frame\n");
    }
    if (Leading != NULL)
    {
        ok_eq_ulong(Leading->StreamHeader->DataUsed, 8UL);
        ok_eq_hex(KsStreamPointerAdvance(Leading), STATUS_DEVICE_NOT_READY);
        ok_eq_ulong(IrpsReturned, 1UL);
        ok_eq_pointer(IrpPin, KavPins[1]);
    }
    ok_eq_hex(KavSetState(&Test.Files[1], KSSTATE_STOP), STATUS_SUCCESS);
    ok_eq_hex(KavSetState(&Test.Files[0], KSSTATE_STOP), STATUS_SUCCESS);
    ServiceEnd(&Test);
}

/* Only a filter that processes the frames of its pins hangs their gates on its own */
START_TEST(KsAvGateOfPin)
{
    static KSGATE Gate;
    SERVICE_TEST Test;

    if (!ServiceBegin(&Test, PIN_IN, FALSE))
        return;
    ok(KsPinGetAndGate(KavPins[0]) != NULL, "The pin has no gate\n");
    ok(KsFilterGetAndGate(KavFilter) != NULL, "The filter has no gate\n");
    KsGateInitializeAnd(&Gate, NULL);
    KsPinAttachAndGate(KavPins[0], &Gate);
    ok_eq_long(Gate.Count, 1L);
    ok_eq_pointer(Gate.NextGate, NULL);
    ok_eq_long(KsFilterGetAndGate(KavFilter)->Count, 1L);
    KsPinAttachAndGate(KavPins[0], NULL);
    ok_eq_long(Gate.Count, 1L);
    ok_eq_long(KsFilterGetAndGate(KavFilter)->Count, 1L);
    ServiceEnd(&Test);
}

/* ---- Power ---- */

static KEVENT PowerDone;
static NTSTATUS PowerStatus;

static
VOID
NTAPI
PowerCompleted(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ UCHAR MinorFunction,
    _In_ POWER_STATE PowerState,
    _In_opt_ PVOID Context,
    _In_ PIO_STATUS_BLOCK IoStatus)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(MinorFunction);
    UNREFERENCED_PARAMETER(PowerState);
    UNREFERENCED_PARAMETER(Context);
    PowerStatus = IoStatus->Status;
    KeSetEvent(&PowerDone, IO_NO_INCREMENT, FALSE);
}

static
NTSTATUS
SetPower(
    _In_ DEVICE_POWER_STATE DeviceState)
{
    POWER_STATE State;
    NTSTATUS Status;

    State.DeviceState = DeviceState;
    KeInitializeEvent(&PowerDone, NotificationEvent, FALSE);
    Status = PoRequestPowerIrp(Kav.Pdo, IRP_MN_SET_POWER, State, PowerCompleted, NULL, NULL);
    if (Status != STATUS_PENDING)
        return Status;
    KeWaitForSingleObject(&PowerDone, Executive, KernelMode, FALSE, NULL);
    return PowerStatus;
}

static VOID NTAPI PinSleep(_In_ PKSPIN Pin, _In_ DEVICE_POWER_STATE State) { UNREFERENCED_PARAMETER(Pin); KavLog(KavPinSleep, State); }
static VOID NTAPI PinWake(_In_ PKSPIN Pin, _In_ DEVICE_POWER_STATE State) { UNREFERENCED_PARAMETER(Pin); KavLog(KavPinWake, State); }
static VOID NTAPI FilterSleep(_In_ PKSFILTER TheFilter, _In_ DEVICE_POWER_STATE State) { UNREFERENCED_PARAMETER(TheFilter); KavLog(KavFilterSleep, State); }
static VOID NTAPI FilterWake(_In_ PKSFILTER TheFilter, _In_ DEVICE_POWER_STATE State) { UNREFERENCED_PARAMETER(TheFilter); KavLog(KavFilterWake, State); }

/* The pins that process frames by themselves are told, before the device falls asleep and after it woke up */
START_TEST(KsAvPower)
{
    SERVICE_TEST Test;

    if (!ServiceBegin(&Test, PIN_IN, FALSE))
        return;
    KsPinRegisterPowerCallbacks(KavPins[0], PinSleep, PinWake);
    KsFilterRegisterPowerCallbacks(KavFilter, FilterSleep, FilterWake);
    ok_eq_int(Kav.Device->DevicePowerState, PowerDeviceD0);
    ok_eq_int(Kav.Device->SystemPowerState, PowerSystemWorking);
    ok_eq_hex(SetPower(PowerDeviceD3), STATUS_SUCCESS);
    KavExpect({ KavPinSleep, PowerDeviceD3 }, { KavSetPower, KAV_STATES(PowerDeviceD0, PowerDeviceD3) });
    ok_eq_int(Kav.Device->DevicePowerState, PowerDeviceD3);
    ok_eq_int(Kav.Device->SystemPowerState, PowerSystemWorking);
    ok_eq_hex(SetPower(PowerDeviceD3), STATUS_SUCCESS);
    KavExpectNothing();
    ok_eq_hex(SetPower(PowerDeviceD0), STATUS_SUCCESS);
    KavExpect({ KavSetPower, KAV_STATES(PowerDeviceD3, PowerDeviceD0) }, { KavPinWake, PowerDeviceD0 });
    ok_eq_int(Kav.Device->DevicePowerState, PowerDeviceD0);

    /* The state of the stream stays as it is */
    ok_eq_hex(KavSetState(&Test.Files[0], KSSTATE_RUN), STATUS_SUCCESS);
    KavClear();
    ok_eq_hex(SetPower(PowerDeviceD3), STATUS_SUCCESS);
    KavExpect({ KavPinSleep, PowerDeviceD3 }, { KavSetPower, KAV_STATES(PowerDeviceD0, PowerDeviceD3) });
    ok_eq_int(KavPins[0]->DeviceState, KSSTATE_RUN);
    ok_eq_hex(SetPower(PowerDeviceD0), STATUS_SUCCESS);
    KavExpect({ KavSetPower, KAV_STATES(PowerDeviceD3, PowerDeviceD0) }, { KavPinWake, PowerDeviceD0 });
    ok_eq_int(KavPins[0]->DeviceState, KSSTATE_RUN);
    ServiceEnd(&Test);
}
