/*
 * PROJECT:     LiberNT USB Audio Class 1 Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     MIDI cables
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbaudio.h"

/* Messages that wait for a program to read them, one byte with the time when it came */
#define WAITING_BYTES 1024
#define MAXIMUM_FAILURES 16

typedef struct _MIDI_BYTE
{
    LONGLONG Time;
    UCHAR Byte;
} MIDI_BYTE, *PMIDI_BYTE;

typedef struct _MIDI_STREAM
{
    LIST_ENTRY Link;
    PKSPIN Pin;
    PUA_DEVICE Usb;
    const UA_CABLE *Cable;
    KSPIN_LOCK Lock;
    BOOLEAN Running;
    KEVENT Quiet;
    ULONG Failures;
    /* Output: the pipe, the transfers that can be filled, the frames that end in each, and the rest of the packet that is being read */
    PUA_PIPE Pipe;
    ULONG Free;
    LIST_ENTRY Clones[TRANSFERS];
    UA_MIDI_ENCODER Encoder;
    ULONG Left;
    ULONG Padding;
    /* Input: bytes in a ring */
    PMIDI_BYTE Bytes;
    ULONG First;
    ULONG Count;
    LONGLONG LastTime;
} MIDI_STREAM, *PMIDI_STREAM;

/* Inputs of one endpoint share its transfers; they run while a program listens to one of the cables */
typedef struct _MIDI_INPUT
{
    PMIDI_INPUT Next;
    UCHAR Endpoint;
    PUA_PIPE Pipe;
    ULONG Listeners;
    ULONG Failures;
    KSPIN_LOCK Lock;
    LIST_ENTRY Streams;
} MIDI_INPUT;

static
LONGLONG
CurrentTime(VOID)
{
    LARGE_INTEGER Frequency, Now = KeQueryPerformanceCounter(&Frequency);

    return KSCONVERT_PERFORMANCE_TIME(Frequency.QuadPart, Now);
}

/* Fills one transfer with the events of the packets that wait; returns the number of bytes */
static
ULONG
FillEvents(
    _Inout_ PMIDI_STREAM Stream,
    _Out_writes_bytes_(Capacity) PUCHAR Buffer,
    _In_ ULONG Capacity,
    _In_ ULONG Index)
{
    PKSSTREAM_POINTER Pointer = KsPinGetLeadingEdgeStreamPointer(Stream->Pin, KSSTREAM_POINTER_STATE_LOCKED);
    ULONG Filled = 0, Used, Count;
    const KSMUSICFORMAT *Packet;

    while (Pointer != NULL)
    {
        for (Used = 0; Used < Pointer->OffsetIn.Remaining && Capacity - Filled >= UA_EVENT_BYTES;)
        {
            if (Stream->Left != 0)
            {
                if (UaEncodeMidi(&Stream->Encoder, Pointer->OffsetIn.Data[Used++], Buffer + Filled))
                    Filled += UA_EVENT_BYTES;
                Stream->Left--;
                continue;
            }
            Count = min(Stream->Padding, Pointer->OffsetIn.Remaining - Used);
            Stream->Padding -= Count;
            Used += Count;
            if (Count != 0)
                continue;

            /* TODO: packets that are due later than now are sent at once */
            Packet = (const KSMUSICFORMAT *)(Pointer->OffsetIn.Data + Used);
            if (Pointer->OffsetIn.Remaining - Used < sizeof(*Packet))
            {
                Used = Pointer->OffsetIn.Remaining;
                continue;
            }
            Used += sizeof(*Packet);
            Stream->Left = min(Packet->ByteCount, Pointer->OffsetIn.Remaining - Used);
            Stream->Padding = (0 - Stream->Left) & 3;
        }
        if (Used < Pointer->OffsetIn.Remaining)
        {
            KsStreamPointerAdvanceOffsetsAndUnlock(Pointer, Used, 0, FALSE);
            return Filled;
        }

        /* No packet goes on in the next frame */
        Stream->Left = 0;
        Stream->Padding = 0;
        if (Filled != 0)
            HoldFrame(&Stream->Clones[Index], &Stream->Lock, Pointer);
        if (!NT_SUCCESS(KsStreamPointerAdvance(Pointer)))
            return Filled;
    }
    return Filled;
}

static
VOID
ProcessOutput(
    _Inout_ PMIDI_STREAM Stream)
{
    PUA_TRANSFER Transfer;
    KIRQL OldIrql;
    ULONG Index;

    for (;;)
    {
        KeAcquireSpinLock(&Stream->Lock, &OldIrql);
        for (Index = 0; Index < TRANSFERS && !(Stream->Running && (Stream->Free & (1UL << Index))); Index++)
            ;
        KeReleaseSpinLock(&Stream->Lock, OldIrql);
        if (Index == TRANSFERS)
            return;
        Transfer = &Stream->Pipe->Transfers[Index];
        Transfer->Bytes = FillEvents(Stream, Transfer->Buffer, Stream->Cable->MaximumPacket - Stream->Cable->MaximumPacket % UA_EVENT_BYTES, Index);
        if (Transfer->Bytes == 0)
            return;
        KeAcquireSpinLock(&Stream->Lock, &OldIrql);
        Stream->Free &= ~(1UL << Index);
        KeReleaseSpinLock(&Stream->Lock, OldIrql);
        if (UaSubmitTransfer(Transfer))
            continue;
        ReleaseFrames(&Stream->Clones[Index], &Stream->Lock);
        KeAcquireSpinLock(&Stream->Lock, &OldIrql);
        Stream->Free |= 1UL << Index;
        KeReleaseSpinLock(&Stream->Lock, OldIrql);
        return;
    }
}

static
VOID
OutputCompleted(
    _In_ PVOID Context,
    _In_ PUA_TRANSFER Transfer)
{
    PMIDI_STREAM Stream = Context;
    const ULONG Index = (ULONG)(Transfer - Stream->Pipe->Transfers);
    KIRQL OldIrql;

    ASSERT(Index < TRANSFERS);
    ReleaseFrames(&Stream->Clones[Index], &Stream->Lock);
    KeAcquireSpinLock(&Stream->Lock, &OldIrql);
    Stream->Failures = NT_SUCCESS(Transfer->Status) ? 0 : Stream->Failures + 1;
    Stream->Free |= 1UL << Index;
    KeReleaseSpinLock(&Stream->Lock, OldIrql);
    KsPinAttemptProcessing(Stream->Pin, FALSE);
}

/* Packs the bytes that wait into frames; bytes that came within the same millisecond share a packet */
static
VOID
ProcessInput(
    _Inout_ PMIDI_STREAM Stream)
{
    PKSSTREAM_POINTER Pointer;
    PKSMUSICFORMAT Packet;
    ULONG Capacity, Used;
    LONGLONG Time;
    KIRQL OldIrql;

    for (;;)
    {
        KeAcquireSpinLock(&Stream->Lock, &OldIrql);
        Used = Stream->Running ? Stream->Count : 0;
        KeReleaseSpinLock(&Stream->Lock, OldIrql);
        if (Used == 0)
            return;
        Pointer = KsPinGetLeadingEdgeStreamPointer(Stream->Pin, KSSTREAM_POINTER_STATE_LOCKED);
        if (Pointer == NULL)
            return;
        Packet = (PKSMUSICFORMAT)Pointer->OffsetOut.Data;
        Capacity = Pointer->OffsetOut.Remaining;
        if (Capacity < sizeof(*Packet) + sizeof(ULONG))
        {
            KsStreamPointerSetStatusCode(Pointer, STATUS_BUFFER_TOO_SMALL);
            KsStreamPointerAdvanceOffsetsAndUnlock(Pointer, 0, 0, TRUE);
            continue;
        }
        Capacity = (Capacity - sizeof(*Packet)) & ~3UL;
        KeAcquireSpinLock(&Stream->Lock, &OldIrql);
        Time = Stream->Bytes[Stream->First].Time;
        for (Used = 0; Used < Capacity && Stream->Count != 0 && Stream->Bytes[Stream->First].Time - Time < 10000; Used++)
        {
            ((PUCHAR)(Packet + 1))[Used] = Stream->Bytes[Stream->First].Byte;
            Stream->First = (Stream->First + 1) % WAITING_BYTES;
            Stream->Count--;
        }
        KeReleaseSpinLock(&Stream->Lock, OldIrql);
        Packet->TimeDeltaMs = Stream->LastTime == 0 ? 0 : (ULONG)(max(Time - Stream->LastTime, 0) / 10000);
        Packet->ByteCount = Used;
        Stream->LastTime = Time;
        for (; Used % 4 != 0; Used++)
            ((PUCHAR)(Packet + 1))[Used] = 0;
        KsStreamPointerAdvanceOffsetsAndUnlock(Pointer, 0, sizeof(*Packet) + Used, TRUE);
    }
}

static
VOID
InputCompleted(
    _In_ PVOID Context,
    _In_ PUA_TRANSFER Transfer)
{
    PMIDI_INPUT Input = Context;
    const LONGLONG Now = CurrentTime();
    PLIST_ENTRY Entry;
    PMIDI_STREAM Stream;
    ULONG i, j, Length;
    BOOLEAN Working;
    KIRQL OldIrql;
    UCHAR Cable;

    /* The streams stay in the list while this lock is held, and a pin leaves the list before it is closed */
    KeAcquireSpinLock(&Input->Lock, &OldIrql);
    Input->Failures = NT_SUCCESS(Transfer->Status) ? 0 : Input->Failures + 1;
    Working = Input->Failures < MAXIMUM_FAILURES;
    for (i = 0; i + UA_EVENT_BYTES <= Transfer->Bytes; i += UA_EVENT_BYTES)
    {
        Length = UaDecodeMidi(Transfer->Buffer + i, &Cable);
        for (Entry = Input->Streams.Flink; Entry != &Input->Streams; Entry = Entry->Flink)
        {
            Stream = CONTAINING_RECORD(Entry, MIDI_STREAM, Link);
            if (Stream->Cable->Number != Cable)
                continue;
            KeAcquireSpinLockAtDpcLevel(&Stream->Lock);
            for (j = 0; j < Length && Stream->Count + Length - j <= WAITING_BYTES; j++)
            {
                Stream->Bytes[(Stream->First + Stream->Count) % WAITING_BYTES].Time = Now;
                Stream->Bytes[(Stream->First + Stream->Count) % WAITING_BYTES].Byte = Transfer->Buffer[i + 1 + j];
                Stream->Count++;
            }
            KeReleaseSpinLockFromDpcLevel(&Stream->Lock);
        }
    }
    for (Entry = Input->Streams.Flink; Entry != &Input->Streams; Entry = Entry->Flink)
        KsPinAttemptProcessing(CONTAINING_RECORD(Entry, MIDI_STREAM, Link)->Pin, TRUE);
    KeReleaseSpinLock(&Input->Lock, OldIrql);
    if (Working)
        UaSubmitTransfer(Transfer);
}

static
NTSTATUS
NTAPI
MidiProcess(
    _In_ PKSPIN Pin)
{
    PMIDI_STREAM Stream = Pin->Context;
    BOOLEAN Running, Working;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Stream->Lock, &OldIrql);
    Running = Stream->Running;
    Working = Stream->Failures < MAXIMUM_FAILURES;
    if (Running)
        KeClearEvent(&Stream->Quiet);
    KeReleaseSpinLock(&Stream->Lock, OldIrql);
    if (!Running)
        return STATUS_PENDING;
    if (!Working)
        RefuseFrames(Pin, STATUS_DEVICE_NOT_CONNECTED);
    else if (Stream->Cable->Input)
        ProcessInput(Stream);
    else
        ProcessOutput(Stream);
    KeAcquireSpinLock(&Stream->Lock, &OldIrql);
    KeSetEvent(&Stream->Quiet, IO_NO_INCREMENT, FALSE);
    KeReleaseSpinLock(&Stream->Lock, OldIrql);
    return STATUS_PENDING;
}

/* Finds the input of a stream's endpoint, or makes it; the mutex of the device is held */
static
NTSTATUS
OpenInput(
    _Inout_ PDEVICE Device,
    _In_ const UA_CABLE *Cable,
    _Outptr_ PMIDI_INPUT *Found)
{
    PMIDI_INPUT Input;
    NTSTATUS Status;

    for (Input = Device->MidiInput; Input != NULL; Input = Input->Next)
    {
        if (Input->Endpoint == Cable->Endpoint)
        {
            *Found = Input;
            return STATUS_SUCCESS;
        }
    }
    *Found = NULL;
    Input = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Input), UA_TAG);
    if (Input == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Input->Endpoint = Cable->Endpoint;
    KeInitializeSpinLock(&Input->Lock);
    InitializeListHead(&Input->Streams);
    Status = UaOpenCable(Device->Usb, Cable, TRANSFERS, InputCompleted, Input, &Input->Pipe);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Input, UA_TAG);
        return Status;
    }
    Input->Next = Device->MidiInput;
    Device->MidiInput = Input;
    *Found = Input;
    return STATUS_SUCCESS;
}

VOID
FreeMidiInput(
    _Inout_ PDEVICE Device)
{
    PMIDI_INPUT Input;

    PAGED_CODE();
    while (Device->MidiInput != NULL)
    {
        Input = Device->MidiInput;
        Device->MidiInput = Input->Next;
        ASSERT(IsListEmpty(&Input->Streams));
        UaClosePipe(Input->Pipe);
        ExFreePoolWithTag(Input, UA_TAG);
    }
}

static
NTSTATUS
Listen(
    _Inout_ PDEVICE Device,
    _Inout_ PMIDI_STREAM Stream)
{
    PMIDI_INPUT Input;
    NTSTATUS Status;
    KIRQL OldIrql;
    ULONG i;

    KeWaitForSingleObject(&Device->Mutex, Executive, KernelMode, FALSE, NULL);
    Status = OpenInput(Device, Stream->Cable, &Input);
    if (NT_SUCCESS(Status))
    {
        KeAcquireSpinLock(&Input->Lock, &OldIrql);
        InsertTailList(&Input->Streams, &Stream->Link);
        Input->Failures = 0;
        KeReleaseSpinLock(&Input->Lock, OldIrql);
        if (Input->Listeners++ == 0)
        {
            UaStartPipe(Input->Pipe);
            for (i = 0; i < TRANSFERS; i++)
                UaSubmitTransfer(&Input->Pipe->Transfers[i]);
        }
    }
    KeReleaseMutex(&Device->Mutex, FALSE);
    return Status;
}

static
VOID
StopListening(
    _Inout_ PDEVICE Device,
    _Inout_ PMIDI_STREAM Stream)
{
    PMIDI_INPUT Input;
    KIRQL OldIrql;

    KeWaitForSingleObject(&Device->Mutex, Executive, KernelMode, FALSE, NULL);
    for (Input = Device->MidiInput; Input != NULL && Input->Endpoint != Stream->Cable->Endpoint; Input = Input->Next)
        ;
    ASSERT(Input != NULL && Input->Listeners != 0);
    KeAcquireSpinLock(&Input->Lock, &OldIrql);
    RemoveEntryList(&Stream->Link);
    KeReleaseSpinLock(&Input->Lock, OldIrql);
    if (--Input->Listeners == 0)
        UaStopPipe(Input->Pipe, TRUE);
    KeReleaseMutex(&Device->Mutex, FALSE);
}

static
NTSTATUS
NTAPI
MidiSetState(
    _In_ PKSPIN Pin,
    _In_ KSSTATE ToState,
    _In_ KSSTATE FromState)
{
    PDEVICE Device = GetDevice(Pin);
    PMIDI_STREAM Stream = Pin->Context;
    NTSTATUS Status = STATUS_SUCCESS;
    KIRQL OldIrql;

    PAGED_CODE();
    if ((ToState == KSSTATE_RUN) == (FromState == KSSTATE_RUN))
        return STATUS_SUCCESS;
    KeAcquireSpinLock(&Stream->Lock, &OldIrql);
    Stream->Running = ToState == KSSTATE_RUN;
    Stream->Count = 0;
    Stream->LastTime = 0;
    Stream->Failures = 0;
    KeReleaseSpinLock(&Stream->Lock, OldIrql);
    if (ToState != KSSTATE_RUN)
    {
        KeWaitForSingleObject(&Stream->Quiet, Executive, KernelMode, FALSE, NULL);

        /* Messages that the device has not taken by now would keep the program waiting for a device that is stuck */
        if (Stream->Cable->Input)
            StopListening(Device, Stream);
        else
            UaStopPipe(Stream->Pipe, TRUE);
    }
    else if (Stream->Cable->Input)
    {
        Status = Listen(Device, Stream);
        if (!NT_SUCCESS(Status))
            Stream->Running = FALSE;
    }
    else
    {
        UaStartPipe(Stream->Pipe);
    }
    return Status;
}

static
NTSTATUS
NTAPI
MidiCreate(
    _In_ PKSPIN Pin,
    _In_ PIRP Irp)
{
    PDEVICE Device = GetDevice(Pin);
    PMIDI_STREAM Stream;
    NTSTATUS Status;
    SIZE_T Size;
    ULONG i;

    UNREFERENCED_PARAMETER(Irp);
    PAGED_CODE();
    ASSERT(Pin->Id < Device->Topology->Shape->PinCount);
    ASSERT(Device->Topology->Shape->Pins[Pin->Id].Kind == UaPinMidi);
    Size = sizeof(*Stream) + (Device->Topology->Shape->Pins[Pin->Id].Cable->Input ? WAITING_BYTES * sizeof(MIDI_BYTE) : 0);
    Stream = ExAllocatePoolZero(NonPagedPoolNx, Size, UA_TAG);
    if (Stream == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = KsAddItemToObjectBag(Pin->Bag, Stream, NULL);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Stream, UA_TAG);
        return Status;
    }
    C_ASSERT(sizeof(MIDI_STREAM) % TYPE_ALIGNMENT(MIDI_BYTE) == 0);
    Stream->Pin = Pin;
    Stream->Usb = Device->Usb;
    Stream->Cable = Device->Topology->Shape->Pins[Pin->Id].Cable;
    Stream->Encoder.Cable = Stream->Cable->Number;
    Stream->Bytes = (PMIDI_BYTE)(Stream + 1);
    Stream->Free = (1UL << TRANSFERS) - 1;
    KeInitializeSpinLock(&Stream->Lock);
    KeInitializeEvent(&Stream->Quiet, NotificationEvent, TRUE);
    for (i = 0; i < TRANSFERS; i++)
        InitializeListHead(&Stream->Clones[i]);
    if (!Stream->Cable->Input)
        Status = UaOpenCable(Device->Usb, Stream->Cable, TRANSFERS, OutputCompleted, Stream, &Stream->Pipe);
    if (NT_SUCCESS(Status))
        Pin->Context = Stream;
    return Status;
}

static
NTSTATUS
NTAPI
MidiClose(
    _In_ PKSPIN Pin,
    _In_ PIRP Irp)
{
    PMIDI_STREAM Stream = Pin->Context;

    UNREFERENCED_PARAMETER(Irp);
    PAGED_CODE();
    if (Stream == NULL)
        return STATUS_SUCCESS;
    MidiSetState(Pin, KSSTATE_STOP, Stream->Running ? KSSTATE_RUN : KSSTATE_STOP);
    if (Stream->Pipe != NULL)
        UaClosePipe(Stream->Pipe);
    Stream->Pipe = NULL;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
MidiSetFormat(
    _In_ PKSPIN Pin,
    _In_opt_ PKSDATAFORMAT OldFormat,
    _In_opt_ PKSMULTIPLE_ITEM OldAttributeList,
    _In_ const KSDATARANGE *DataRange,
    _In_opt_ const KSATTRIBUTE_LIST *AttributeRange)
{
    UNREFERENCED_PARAMETER(Pin);
    UNREFERENCED_PARAMETER(OldFormat);
    UNREFERENCED_PARAMETER(OldAttributeList);
    UNREFERENCED_PARAMETER(DataRange);
    UNREFERENCED_PARAMETER(AttributeRange);

    /* ks.sys has compared the identifiers, and there is nothing more in this format */
    return STATUS_SUCCESS;
}

const KSPIN_DISPATCH MidiPinDispatch =
{
    .Create = MidiCreate,
    .Close = MidiClose,
    .Process = MidiProcess,
    .SetDataFormat = MidiSetFormat,
    .SetDeviceState = MidiSetState
};

DECLARE_SIMPLE_FRAMING_EX(MidiFraming, STATIC_KSMEMORY_TYPE_KERNEL_NONPAGED, KSALLOCATOR_REQUIREMENTF_SYSTEM_MEMORY | KSALLOCATOR_REQUIREMENTF_PREFERENCES_ONLY,
                          4, FILE_LONG_ALIGNMENT, sizeof(KSMUSICFORMAT) + sizeof(ULONG), PAGE_SIZE);

NTSTATUS
NTAPI
IntersectMidi(
    _In_opt_ PVOID Context,
    _In_ PIRP Irp,
    _In_ PKSP_PIN Pin,
    _In_ PKSDATARANGE DataRange,
    _In_ PKSDATARANGE MatchingDataRange,
    _In_ ULONG DataBufferSize,
    _Out_writes_bytes_to_opt_(DataBufferSize, *DataSize) PVOID Data,
    _Out_ PULONG DataSize)
{
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Irp);
    UNREFERENCED_PARAMETER(Pin);
    UNREFERENCED_PARAMETER(DataRange);
    PAGED_CODE();
    *DataSize = sizeof(KSDATAFORMAT);
    if (DataBufferSize == 0)
        return STATUS_BUFFER_OVERFLOW;
    if (DataBufferSize < sizeof(KSDATAFORMAT))
        return STATUS_BUFFER_TOO_SMALL;
    *(PKSDATAFORMAT)Data = *MatchingDataRange;
    ((PKSDATAFORMAT)Data)->FormatSize = sizeof(KSDATAFORMAT);
    return STATUS_SUCCESS;
}
