/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     States, formats and frames of AVStream pins
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "KsAv.h"

static const KSPIN_INTERFACE StandardInterface = DEFINE_KSPIN_INTERFACE_ITEM(KSINTERFACESETID_Standard, KSINTERFACE_STANDARD_STREAMING);
static const KSPIN_MEDIUM StandardMedium = DEFINE_KSPIN_MEDIUM_ITEM(KSMEDIUMSETID_Standard, KSMEDIUM_TYPE_ANYINSTANCE);

#define TEST_PIN(Flow, Flags, Possible) \
    { \
        &KavPinDispatch, NULL, \
        { 1, &StandardInterface, 1, &StandardMedium, RTL_NUMBER_OF(KavRanges), KavRanges, Flow, KSPIN_COMMUNICATION_SINK, NULL, NULL, { 0 } }, \
        Flags, Possible, 0, NULL, NULL \
    }

#define PIN_IN       0
#define PIN_OUT      1
#define PIN_FIXED    2
#define PIN_WINDOW   3
#define PIN_OWN      4
#define PIN_RUN_ONLY 5

static const KSPIN_DESCRIPTOR_EX Pins[] =
{
    TEST_PIN(KSPIN_DATAFLOW_IN, 0, 1),
    TEST_PIN(KSPIN_DATAFLOW_OUT, 0, 1),
    TEST_PIN(KSPIN_DATAFLOW_IN, KSPIN_FLAG_FIXED_FORMAT, 1),
    TEST_PIN(KSPIN_DATAFLOW_IN, KSPIN_FLAG_DISTINCT_TRAILING_EDGE | KSPIN_FLAG_DO_NOT_INITIATE_PROCESSING, 1),
    TEST_PIN(KSPIN_DATAFLOW_IN, KSPIN_FLAG_DO_NOT_USE_STANDARD_TRANSPORT, 1),
    TEST_PIN(KSPIN_DATAFLOW_IN, KSPIN_FLAG_PROCESS_IN_RUN_STATE_ONLY, 1)
};

static const KSFILTER_DESCRIPTOR Filter =
{
    &KavPlainFilter, NULL, KSFILTER_DESCRIPTOR_VERSION, 0, &KavReference, RTL_NUMBER_OF(Pins), sizeof(Pins[0]), Pins,
    0, NULL, 0, sizeof(KSNODE_DESCRIPTOR), NULL, 0, NULL, NULL
};

typedef struct _PIN_TEST
{
    KAV_FILE Filter;
    KAV_FILE File;
    PKSPIN Pin;
} PIN_TEST, *PPIN_TEST;

static
VOID
PinEnd(
    _Inout_ PPIN_TEST Test)
{
    KavClose(&Test->File);
    KavClose(&Test->Filter);
    KavDelete();
}

static
BOOLEAN
PinBegin(
    _Out_ PPIN_TEST Test,
    _In_ ULONG PinId)
{
    RtlZeroMemory(Test, sizeof(*Test));
    if (!KavBegin(&Filter))
        return FALSE;
    ok_eq_hex(KavOpenFilter(&KavReference, &Test->Filter), STATUS_SUCCESS);
    KavClear();
    if (Test->Filter.Object != NULL)
        ok_eq_hex(KavConnect(&Test->Filter, PinId, NULL, &Test->File), STATUS_SUCCESS);
    if (!skip(Test->File.Object != NULL && KavPinsCount != 0, "There is no pin\n"))
    {
        Test->Pin = KavPins[0];
        return TRUE;
    }
    PinEnd(Test);
    return FALSE;
}

START_TEST(KsAvPin)
{
    KSDATAFORMAT Format;
    KAV_FILE Second;
    PIN_TEST Test;
    KSSTATE State;
    ULONG Length;

    if (!PinBegin(&Test, PIN_IN))
        return;
    KavExpect({ KavPinFormat, 0 }, { KavPinCreate, PIN_IN });
    ok_eq_pointer(Test.Pin->Descriptor, &Pins[PIN_IN]);
    ok_eq_ulong(Test.Pin->Id, (ULONG)PIN_IN);
    ok_eq_ulong(Test.Pin->Communication, (ULONG)KSPIN_COMMUNICATION_SINK);
    ok_bool_true(Test.Pin->ConnectionIsExternal, "ConnectionIsExternal");
    ok_eq_ulong(Test.Pin->DataFlow, (ULONG)KSPIN_DATAFLOW_IN);
    ok_eq_ulong(Test.Pin->DeviceState, (ULONG)KSSTATE_STOP);
    ok_eq_ulong(Test.Pin->ClientState, (ULONG)KSSTATE_STOP);
    ok_eq_ulong(Test.Pin->ResetState, (ULONG)KSRESET_END);
    ok_eq_ulong(Test.Pin->StreamHeaderSize, 0UL);
    ok_eq_ulong(Test.Pin->ConnectionFormat->SampleSize, 64UL);
    ok_eq_pointer(Test.Pin->AttributeList, NULL);
    ok_eq_pointer(Test.Pin->Context, KavFilter->Context);
    ok_eq_hex(KavConnect(&Test.Filter, PIN_IN, NULL, &Second), STATUS_UNSUCCESSFUL);
    KavExpectNothing();

    /* With the standard transport every state is passed through */
    ok_eq_hex(KavSetState(&Test.File, KSSTATE_RUN), STATUS_SUCCESS);
    KavExpect({ KavPinState, KAV_STATES(KSSTATE_STOP, KSSTATE_ACQUIRE) }, { KavPinState, KAV_STATES(KSSTATE_ACQUIRE, KSSTATE_PAUSE) },
              { KavPinState, KAV_STATES(KSSTATE_PAUSE, KSSTATE_RUN) });
    ok_eq_ulong(Test.Pin->DeviceState, (ULONG)KSSTATE_RUN);
    ok_eq_ulong(Test.Pin->ClientState, (ULONG)KSSTATE_RUN);
    State = KSSTATE_STOP;
    ok_eq_hex(KavProperty(&Test.File, &KSPROPSETID_Connection, KSPROPERTY_CONNECTION_STATE, KSPROPERTY_TYPE_GET, 0, &State, sizeof(State), NULL), STATUS_SUCCESS);
    ok_eq_ulong(State, (ULONG)KSSTATE_RUN);
    ok_eq_hex(KavSetState(&Test.File, KSSTATE_RUN), STATUS_SUCCESS);
    KavExpectNothing();
    ok_eq_hex(KavSetState(&Test.File, KSSTATE_PAUSE), STATUS_SUCCESS);
    KavExpect({ KavPinState, KAV_STATES(KSSTATE_RUN, KSSTATE_PAUSE) });
    KavPinStateStatus = STATUS_DEVICE_BUSY;
    ok_eq_hex(KavSetState(&Test.File, KSSTATE_RUN), STATUS_DEVICE_BUSY);
    ok_eq_ulong(Test.Pin->DeviceState, (ULONG)KSSTATE_PAUSE);
    ok_eq_ulong(Test.Pin->ClientState, (ULONG)KSSTATE_PAUSE);
    KavPinStateStatus = STATUS_SUCCESS;
    KavClear();
    ok_eq_hex(KavSetState(&Test.File, 7), STATUS_INVALID_PARAMETER);
    KavExpectNothing();

    /* A new format is offered together with the old one */
    ok_eq_hex(KavProperty(&Test.File, &KSPROPSETID_Connection, KSPROPERTY_CONNECTION_DATAFORMAT, KSPROPERTY_TYPE_GET, 0, NULL, 0, &Length), STATUS_BUFFER_OVERFLOW);
    ok_eq_ulong(Length, (ULONG)sizeof(Format));
    ok_eq_hex(KavProperty(&Test.File, &KSPROPSETID_Connection, KSPROPERTY_CONNECTION_DATAFORMAT, KSPROPERTY_TYPE_GET, 0, &Format, sizeof(Format), &Length), STATUS_SUCCESS);
    Format.SampleSize = 32;
    ok_eq_hex(KavProperty(&Test.File, &KSPROPSETID_Connection, KSPROPERTY_CONNECTION_PROPOSEDATAFORMAT, KSPROPERTY_TYPE_SET, 0, &Format, sizeof(Format), NULL), STATUS_NOT_FOUND);
    ok_eq_ulong(Test.Pin->ConnectionFormat->SampleSize, 64UL);
    KavExpectNothing();
    ok_eq_hex(KavProperty(&Test.File, &KSPROPSETID_Connection, KSPROPERTY_CONNECTION_DATAFORMAT, KSPROPERTY_TYPE_SET, 0, &Format, sizeof(Format), NULL), STATUS_SUCCESS);
    ok_eq_ulong(Test.Pin->ConnectionFormat->SampleSize, 32UL);
    KavExpect({ KavPinFormat, 1 });
    Format.MajorFormat = KavSub;
    ok_eq_hex(KavProperty(&Test.File, &KSPROPSETID_Connection, KSPROPERTY_CONNECTION_DATAFORMAT, KSPROPERTY_TYPE_SET, 0, &Format, sizeof(Format), NULL), STATUS_NO_MATCH);
    ok_eq_ulong(Test.Pin->ConnectionFormat->SampleSize, 32UL);
    KavExpectNothing();
    ok_eq_hex(KavProperty(&Test.File, &KSPROPSETID_Connection, KSPROPERTY_CONNECTION_ALLOCATORFRAMING_EX, KSPROPERTY_TYPE_GET, 0, NULL, 0, &Length), STATUS_NOT_FOUND);

    /* A pin that is closed while it streams is stopped first */
    KavClose(&Test.File);
    KavExpect({ KavPinState, KAV_STATES(KSSTATE_PAUSE, KSSTATE_ACQUIRE) }, { KavPinState, KAV_STATES(KSSTATE_ACQUIRE, KSSTATE_STOP) },
              { KavPinReset, KSRESET_END }, { KavPinClose, PIN_IN });
    PinEnd(&Test);
}

START_TEST(KsAvPinStop)
{
    PIN_TEST Test;

    if (!PinBegin(&Test, PIN_IN))
        return;
    ok_eq_hex(KavSetState(&Test.File, KSSTATE_ACQUIRE), STATUS_SUCCESS);
    KavClear();
    ok_eq_hex(KavSetState(&Test.File, KSSTATE_STOP), STATUS_SUCCESS);
    KavExpect({ KavPinState, KAV_STATES(KSSTATE_ACQUIRE, KSSTATE_STOP) }, { KavPinReset, KSRESET_END });
    KavClose(&Test.File);
    KavExpect({ KavPinClose, PIN_IN });
    PinEnd(&Test);
}

START_TEST(KsAvPinKinds)
{
    KSDATAFORMAT Format;
    KAV_STREAM Stream;
    PIN_TEST Test;

    if (!PinBegin(&Test, PIN_FIXED))
        return;
    RtlCopyMemory(&Format, Test.Pin->ConnectionFormat, sizeof(Format));
    ok_eq_hex(KavProperty(&Test.File, &KSPROPSETID_Connection, KSPROPERTY_CONNECTION_DATAFORMAT, KSPROPERTY_TYPE_SET, 0, &Format, sizeof(Format), NULL),
              STATUS_INVALID_DEVICE_REQUEST);
    KavClose(&Test.File);

    /* Without the standard transport there is no queue and no state in between */
    KavPinsCount = 0;
    ok_eq_hex(KavConnect(&Test.Filter, PIN_OWN, NULL, &Test.File), STATUS_SUCCESS);
    if (Test.File.Object != NULL)
    {
        Test.Pin = KavPins[0];
        KavClear();
        ok_eq_hex(KavSetState(&Test.File, KSSTATE_RUN), STATUS_SUCCESS);
        KavExpect({ KavPinState, KAV_STATES(KSSTATE_STOP, KSSTATE_RUN) });
        ok_eq_pointer(KsPinGetLeadingEdgeStreamPointer(Test.Pin, KSSTREAM_POINTER_STATE_UNLOCKED), NULL);
        ok(!NT_SUCCESS(KsPinGetAvailableByteCount(Test.Pin, NULL, NULL)), "A pin without a queue counts bytes\n");
        KavStream(&Stream, &Test.File, TRUE, 1, 8);
        ok_eq_hex(Stream.Status, STATUS_INVALID_DEVICE_REQUEST);
        ok_eq_hex(KavSetState(&Test.File, KSSTATE_STOP), STATUS_SUCCESS);
        KavExpect({ KavPinState, KAV_STATES(KSSTATE_RUN, KSSTATE_STOP) });
        KavClose(&Test.File);
    }

    /* Frames that wait are processed when the pin runs, not before */
    KavPinsCount = 0;
    ok_eq_hex(KavConnect(&Test.Filter, PIN_RUN_ONLY, NULL, &Test.File), STATUS_SUCCESS);
    if (Test.File.Object != NULL)
    {
        Test.Pin = KavPins[0];
        ok_eq_hex(KavSetState(&Test.File, KSSTATE_PAUSE), STATUS_SUCCESS);
        KavClear();
        KavStream(&Stream, &Test.File, TRUE, 1, 8);
        ok_eq_hex(Stream.Status, STATUS_PENDING);
        KavExpectNothing();
        ok_eq_hex(KavSetState(&Test.File, KSSTATE_RUN), STATUS_SUCCESS);
        KavExpect({ KavPinState, KAV_STATES(KSSTATE_PAUSE, KSSTATE_RUN) }, { KavPinProcess, PIN_RUN_ONLY });
        KavClose(&Test.File);
        ok_bool_true(KavIsDone(&Stream), "Done when the pin is closed");
    }
    PinEnd(&Test);
}

START_TEST(KsAvFrames)
{
    KAV_STREAM First, Second, Third;
    PKSSTREAM_POINTER Pointer;
    BOOLEAN FirstFrame, LastFrame;
    LONG InBytes, OutBytes;
    PIN_TEST Test;

    if (!PinBegin(&Test, PIN_IN))
        return;

    /* There is a queue from the acquire state on */
    KavStream(&First, &Test.File, TRUE, 1, 8);
    ok_eq_hex(First.Status, STATUS_INVALID_DEVICE_REQUEST);
    ok_eq_pointer(KsPinGetLeadingEdgeStreamPointer(Test.Pin, KSSTREAM_POINTER_STATE_UNLOCKED), NULL);
    ok_eq_hex(KavSetState(&Test.File, KSSTATE_ACQUIRE), STATUS_SUCCESS);
    Pointer = KsPinGetLeadingEdgeStreamPointer(Test.Pin, KSSTREAM_POINTER_STATE_UNLOCKED);
    ok(Pointer != NULL, "No leading edge\n");
    ok_eq_pointer(KsPinGetLeadingEdgeStreamPointer(Test.Pin, KSSTREAM_POINTER_STATE_LOCKED), NULL);
    ok_eq_pointer(KsPinGetTrailingEdgeStreamPointer(Test.Pin, KSSTREAM_POINTER_STATE_UNLOCKED), NULL);
    KavClear();
    KavStream(&First, &Test.File, TRUE, 2, 8);
    ok_eq_hex(First.Status, STATUS_PENDING);
    KavExpectNothing();
    ok_eq_long(KsPinGetAndGate(Test.Pin)->Count, 0L);
    ok_eq_hex(KavSetState(&Test.File, KSSTATE_PAUSE), STATUS_SUCCESS);
    KavExpect({ KavPinState, KAV_STATES(KSSTATE_ACQUIRE, KSSTATE_PAUSE) }, { KavPinProcess, PIN_IN });
    ok_eq_long(KsPinGetAndGate(Test.Pin)->Count, 1L);

    /* A frame that arrives behind others starts nothing */
    KavStream(&Second, &Test.File, TRUE, 1, 16);
    ok_eq_hex(Second.Status, STATUS_PENDING);
    KavExpectNothing();
    ok_eq_hex(KsPinGetAvailableByteCount(Test.Pin, &InBytes, &OutBytes), STATUS_SUCCESS);
    ok_eq_long(InBytes, 32L);
    ok_eq_long(OutBytes, 0L);
    KsPinAttemptProcessing(Test.Pin, FALSE);
    KavExpect({ KavPinProcess, PIN_IN });

    Pointer = KsPinGetLeadingEdgeStreamPointer(Test.Pin, KSSTREAM_POINTER_STATE_LOCKED);
    ok(Pointer != NULL, "No leading edge\n");
    if (skip(Pointer != NULL, "No frame\n"))
    {
        PinEnd(&Test);
        return;
    }
    ok_eq_pointer(Pointer->Context, NULL);
    ok_eq_pointer(Pointer->Pin, Test.Pin);
    ok_eq_pointer(Pointer->Offset, &Pointer->OffsetIn);
    ok_eq_ulong(Pointer->OffsetIn.Count, 8UL);
    ok_eq_ulong(Pointer->OffsetIn.Remaining, 8UL);
    ok_eq_ulong(Pointer->OffsetIn.Data[0], 0x10UL);
    ok_eq_pointer(KsStreamPointerGetIrp(Pointer, &FirstFrame, &LastFrame), First.Irp);
    ok_bool_true(FirstFrame, "First frame of the request");
    ok_bool_false(LastFrame, "Last frame of the request");
    ok(KsStreamPointerGetMdl(Pointer) != NULL, "No MDL\n");
    ok_eq_hex(KsStreamPointerAdvanceOffsets(Pointer, 3, 0, FALSE), STATUS_SUCCESS);
    ok_eq_ulong(Pointer->OffsetIn.Count, 8UL);
    ok_eq_ulong(Pointer->OffsetIn.Remaining, 5UL);
    ok_eq_hex(KsStreamPointerAdvanceOffsets(Pointer, 5, 0, FALSE), STATUS_SUCCESS);
    ok_eq_ulong(Pointer->OffsetIn.Remaining, 8UL);
    ok_eq_ulong(Pointer->OffsetIn.Data[0], 0x11UL);
    ok_bool_false(KavIsDone(&First), "Done with a frame left");

    /* The request is complete when the pointer has left its last frame */
    ok_eq_hex(KsStreamPointerAdvance(Pointer), STATUS_SUCCESS);
    ok_bool_true(KavIsDone(&First), "Done without frames");
    ok_eq_hex(First.IoStatus.Status, STATUS_SUCCESS);
    ok_eq_ulongptr(First.IoStatus.Information, 2 * sizeof(KSSTREAM_HEADER));
    ok_eq_ulong(Pointer->OffsetIn.Remaining, 16UL);
    ok_eq_hex(KsStreamPointerSetStatusCode(Pointer, STATUS_DEVICE_DATA_ERROR), STATUS_DEVICE_DATA_ERROR);
    ok_eq_hex(KsStreamPointerAdvance(Pointer), STATUS_DEVICE_NOT_READY);
    ok_bool_true(KavIsDone(&Second), "Done with an error");
    ok_eq_hex(Second.IoStatus.Status, STATUS_DEVICE_DATA_ERROR);
    ok_eq_long(KsPinGetAndGate(Test.Pin)->Count, 0L);
    ok_eq_hex(KsStreamPointerLock(Pointer), STATUS_DEVICE_NOT_READY);
    ok_eq_hex(KsStreamPointerAdvanceOffsets(Pointer, 0, 0, FALSE), STATUS_DEVICE_NOT_READY);
    ok_eq_hex(KsStreamPointerAdvance(Pointer), STATUS_SUCCESS);
    ok_eq_pointer(KsStreamPointerGetIrp(Pointer, NULL, NULL), NULL);
    ok_eq_pointer(KsStreamPointerGetMdl(Pointer), NULL);
    KavExpectNothing();

    /* The queue is empty, so the next frame is processed at once */
    KavStream(&Third, &Test.File, TRUE, 1, 8);
    ok_eq_hex(Third.Status, STATUS_PENDING);
    KavExpect({ KavPinProcess, PIN_IN });
    ok_bool_true(IoCancelIrp(Third.Irp), "Canceled");
    ok_bool_true(KavIsDone(&Third), "Done by cancellation");
    ok_eq_hex(Third.IoStatus.Status, STATUS_CANCELLED);
    ok_eq_hex(KsStreamPointerLock(Pointer), STATUS_DEVICE_NOT_READY);

    /* Frames that are left are given back when the pin stops */
    KavStream(&Third, &Test.File, TRUE, 1, 8);
    ok_eq_hex(KavSetState(&Test.File, KSSTATE_STOP), STATUS_SUCCESS);
    ok_bool_true(KavIsDone(&Third), "Done when the pin stops");
    ok_eq_hex(Third.IoStatus.Status, STATUS_SUCCESS);
    ok_eq_ulongptr(Third.IoStatus.Information, sizeof(KSSTREAM_HEADER));
    PinEnd(&Test);
}

static PKSSTREAM_POINTER CanceledClone;
static ULONG CancelIrql;

static
VOID
NTAPI
CloneCanceled(
    _In_ PKSSTREAM_POINTER StreamPointer)
{
    CancelIrql = KeGetCurrentIrql();
    CanceledClone = StreamPointer;
    KavLog(KavCancelClone, *(PULONG)StreamPointer->Context);
    KsStreamPointerDelete(StreamPointer);
}

START_TEST(KsAvClones)
{
    PKSSTREAM_POINTER Leading, Trailing, Clone, Other;
    KAV_STREAM First, Second;
    PIN_TEST Test;

    if (!PinBegin(&Test, PIN_WINDOW))
        return;
    ok_eq_hex(KavSetState(&Test.File, KSSTATE_RUN), STATUS_SUCCESS);
    KavClear();
    KavStream(&First, &Test.File, TRUE, 1, 8);
    KavStream(&Second, &Test.File, TRUE, 1, 16);
    ok_eq_hex(Second.Status, STATUS_PENDING);
    KavExpectNothing();
    Leading = KsPinGetLeadingEdgeStreamPointer(Test.Pin, KSSTREAM_POINTER_STATE_LOCKED);
    Trailing = KsPinGetTrailingEdgeStreamPointer(Test.Pin, KSSTREAM_POINTER_STATE_UNLOCKED);
    ok(Leading != NULL && Trailing != NULL, "The edges are missing\n");
    if (skip(Leading != NULL && Trailing != NULL, "No edges\n"))
    {
        PinEnd(&Test);
        return;
    }

    /* A clone has the frame, the offsets and the lock of the pointer it was made from */
    ok_eq_pointer(KsPinGetFirstCloneStreamPointer(Test.Pin), NULL);
    ok_eq_hex(KsStreamPointerAdvanceOffsets(Leading, 2, 0, FALSE), STATUS_SUCCESS);
    ok_eq_hex(KsStreamPointerClone(Leading, CloneCanceled, sizeof(ULONG), &Clone), STATUS_SUCCESS);
    ok_eq_pointer(Clone->Context, Clone + 1);
    ok_eq_ulong(Clone->OffsetIn.Remaining, 6UL);
    ok_eq_pointer(KsStreamPointerGetIrp(Clone, NULL, NULL), First.Irp);
    *(PULONG)Clone->Context = 7;
    ok_eq_hex(KsStreamPointerClone(Leading, NULL, 0, &Other), STATUS_SUCCESS);
    ok_eq_pointer(Other->Context, NULL);
    ok_eq_pointer(KsPinGetFirstCloneStreamPointer(Test.Pin), Clone);
    ok_eq_pointer(KsStreamPointerGetNextClone(Clone), Other);
    ok_eq_pointer(KsStreamPointerGetNextClone(Other), NULL);
    ok_eq_pointer(KsStreamPointerGetNextClone(Leading), NULL);

    /* The frame stays until both edges and all clones have left it */
    KsStreamPointerUnlock(Leading, TRUE);
    ok_eq_hex(KsStreamPointerAdvance(Trailing), STATUS_SUCCESS);
    ok_bool_false(KavIsDone(&First), "Done with two clones");
    KsStreamPointerDelete(Other);
    ok_bool_false(KavIsDone(&First), "Done with a clone");
    ok_bool_true(First.Irp->CancelRoutine == NULL, "A locked frame cannot be canceled");
    KsStreamPointerUnlock(Clone, FALSE);

    /* An unlocked clone hears of the cancellation */
    ok_bool_true(IoCancelIrp(First.Irp), "Canceled");
    KavExpect({ KavCancelClone, 7 });
    ok_eq_pointer(CanceledClone, Clone);
    ok_eq_ulong(CancelIrql, (ULONG)DISPATCH_LEVEL);
    ok_bool_true(KavIsDone(&First), "Done by cancellation");
    ok_eq_hex(First.IoStatus.Status, STATUS_CANCELLED);

    /* Without a routine the pointer only finds out when it wants the frame again */
    ok_eq_hex(KsStreamPointerClone(Trailing, NULL, 0, &Clone), STATUS_SUCCESS);
    ok_bool_true(IoCancelIrp(Second.Irp), "Canceled");
    ok_bool_true(KavIsDone(&Second), "Done by cancellation");
    ok_eq_hex(KsStreamPointerLock(Clone), STATUS_DEVICE_NOT_READY);
    KsStreamPointerDelete(Clone);
    PinEnd(&Test);
}

START_TEST(KsAvCapture)
{
    PKSSTREAM_POINTER Leading;
    KAV_STREAM Stream;
    PIN_TEST Test;
    KSRESET Reset;
    ULONG Returned;

    if (!PinBegin(&Test, PIN_OUT))
        return;
    ok_eq_hex(KavSetState(&Test.File, KSSTATE_RUN), STATUS_SUCCESS);
    KavClear();
    KavStream(&Stream, &Test.File, FALSE, 2, 0);
    ok_eq_hex(Stream.Status, STATUS_PENDING);
    KavExpect({ KavPinProcess, PIN_OUT });
    Leading = KsPinGetLeadingEdgeStreamPointer(Test.Pin, KSSTREAM_POINTER_STATE_LOCKED);
    ok(Leading != NULL, "No leading edge\n");
    if (Leading != NULL)
    {
        ok_eq_pointer(Leading->Offset, &Leading->OffsetOut);
        ok_eq_ulong(Leading->OffsetOut.Count, 64UL);
        ok_eq_ulong(Leading->StreamHeader->DataUsed, 0UL);
        Leading->OffsetOut.Data[0] = 0x77;
        Leading->StreamHeader->DataUsed = 10;
        ok_eq_hex(KsStreamPointerAdvanceOffsets(Leading, 0, 10, TRUE), STATUS_SUCCESS);
        KsStreamPointerAdvanceOffsetsAndUnlock(Leading, 0, 20, TRUE);
        ok_bool_true(KavIsDone(&Stream), "Done");
        ok_eq_hex(Stream.IoStatus.Status, STATUS_SUCCESS);
        ok_eq_ulongptr(Stream.IoStatus.Information, 2 * sizeof(KSSTREAM_HEADER));
        ok_eq_ulong(Stream.Headers[0].DataUsed, 10UL);
        ok_eq_ulong(Stream.Headers[1].DataUsed, 20UL);
        ok_eq_ulong(Stream.Data[0][0], 0x77UL);
    }

    /* Between the beginning and the end of a reset nothing gets in */
    KavStream(&Stream, &Test.File, FALSE, 1, 0);
    KavClear();
    Reset = KSRESET_BEGIN;
    ok_eq_hex(KsSynchronousIoControlDevice(Test.File.Object, KernelMode, IOCTL_KS_RESET_STATE, &Reset, sizeof(Reset), NULL, 0, &Returned), STATUS_SUCCESS);
    KavExpect({ KavPinReset, KSRESET_BEGIN });
    ok_bool_true(KavIsDone(&Stream), "Done by the reset");
    ok_eq_hex(Stream.IoStatus.Status, STATUS_SUCCESS);
    ok_eq_ulongptr(Stream.IoStatus.Information, sizeof(KSSTREAM_HEADER));
    KavStream(&Stream, &Test.File, FALSE, 1, 0);
    ok_eq_hex(Stream.Status, STATUS_DEVICE_NOT_READY);
    Reset = KSRESET_END;
    ok_eq_hex(KsSynchronousIoControlDevice(Test.File.Object, KernelMode, IOCTL_KS_RESET_STATE, &Reset, sizeof(Reset), NULL, 0, &Returned), STATUS_SUCCESS);
    KavStream(&Stream, &Test.File, FALSE, 1, 0);
    ok_eq_hex(Stream.Status, STATUS_PENDING);
    PinEnd(&Test);
    ok_bool_true(KavIsDone(&Stream), "Done when the pin is closed");
}
