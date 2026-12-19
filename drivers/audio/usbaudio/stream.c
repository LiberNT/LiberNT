/*
 * PROJECT:     LiberNT USB Audio Class 1 Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sound streams
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbaudio.h"

static const GUID PcmSubtype = { STATIC_KSDATAFORMAT_SUBTYPE_PCM };
static const GUID FloatSubtype = { STATIC_KSDATAFORMAT_SUBTYPE_IEEE_FLOAT };
static const GUID DigitalSubtype = { STATIC_KSDATAFORMAT_SUBTYPE_IEC61937_DOLBY_DIGITAL };
static const GUID WaveSpecifier = { STATIC_KSDATAFORMAT_SPECIFIER_WAVEFORMATEX };
static const GUID AudioSet = { STATIC_KSPROPSETID_Audio };

/* A device that refuses this many transfers in a row has stopped working */
#define MAXIMUM_FAILURES 16

/* With fewer transfers than this under way, silence fills what the program has not sent in time */
#define MINIMUM_TRANSFERS 2

C_ASSERT(TRANSFERS < 32);
#define ALL_TRANSFERS ((1UL << TRANSFERS) - 1)

typedef struct _STREAM
{
    PKSPIN Pin;
    PUA_DEVICE Usb;
    const UA_SETTING *Setting;
    ULONG Rate;
    ULONG BytesPerSecond;
    ULONG FrameBytes;
    PUA_PIPE Pipe;
    KSPIN_LOCK Lock;
    BOOLEAN Running;
    /* Set while nothing is processed; a stop waits for it, because the transfers are gone afterwards */
    KEVENT Quiet;
    ULONG Failures;
    /* Transfers that are neither under way nor hold data, one bit for each */
    ULONG Free;
    /* Output: the bytes of the program in each transfer, and clones of the frames that end in it */
    ULONG DataBytes[TRANSFERS];
    LIST_ENTRY Clones[TRANSFERS];
    /* Input: transfers with data in the order in which they came, and what is read already of the first one */
    LIST_ENTRY Ready;
    ULONG ReadOffset;
    BOOLEAN Lost;
    /* Bytes that went between the program and the transfers, and bytes that the device has played, which were this many at that time */
    ULONGLONG Taken;
    ULONGLONG Played;
    ULONGLONG Reported;
    LARGE_INTEGER PlayedTime;
} STREAM, *PSTREAM;

const GUID *
SettingSubtype(
    _In_ const UA_SETTING *Setting)
{
    switch (Setting->Encoding)
    {
        /* Samples of one byte are unsigned in Windows, and signed ones of this length do not occur */
        case UaPcm: return Setting->ContainerBytes > 1 ? &PcmSubtype : NULL;
        case UaPcm8: return &PcmSubtype;
        case UaFloat: return &FloatSubtype;
        case UaAc3: return &DigitalSubtype;
        default: return NULL;
    }
}

static
ULONG
IndexOf(
    _In_ PSTREAM Stream,
    _In_ PUA_TRANSFER Transfer)
{
    ASSERT(Transfer >= Stream->Pipe->Transfers && Transfer < Stream->Pipe->Transfers + TRANSFERS);
    return (ULONG)(Transfer - Stream->Pipe->Transfers);
}

/* Moves data of the program into a transfer and returns the number of bytes */
static
ULONG
TakeData(
    _Inout_ PSTREAM Stream,
    _Inout_ PUA_TRANSFER Transfer,
    _In_ ULONG Index)
{
    PKSSTREAM_POINTER Pointer;
    ULONG Done = 0, Count;

    Pointer = KsPinGetLeadingEdgeStreamPointer(Stream->Pin, KSSTREAM_POINTER_STATE_LOCKED);
    while (Pointer != NULL && Done < Transfer->Bytes)
    {
        Count = min(Pointer->OffsetIn.Remaining, Transfer->Bytes - Done);
        RtlCopyMemory(Transfer->Buffer + Done, Pointer->OffsetIn.Data, Count);
        Done += Count;
        if (Count < Pointer->OffsetIn.Remaining)
        {
            KsStreamPointerAdvanceOffsetsAndUnlock(Pointer, Count, 0, FALSE);
            return Done;
        }
        HoldFrame(&Stream->Clones[Index], &Stream->Lock, Pointer);
        if (!NT_SUCCESS(KsStreamPointerAdvance(Pointer)))
            return Done;
    }
    if (Pointer != NULL)
        KsStreamPointerUnlock(Pointer, FALSE);
    return Done;
}

static
VOID
FillSilence(
    _In_ PSTREAM Stream,
    _Out_writes_bytes_(Length) PUCHAR Data,
    _In_ ULONG Length)
{
    RtlFillMemory(Data, Length, Stream->Setting->Encoding == UaPcm8 ? 0x80 : 0);
}

static
VOID
ProcessOutput(
    _Inout_ PSTREAM Stream)
{
    PUA_TRANSFER Transfer;
    ULONG Index, Busy;
    LONG Available;
    KIRQL OldIrql;

    for (;;)
    {
        KeAcquireSpinLock(&Stream->Lock, &OldIrql);
        for (Index = 0; Index < TRANSFERS && !(Stream->Running && (Stream->Free & (1UL << Index))); Index++)
            ;
        Busy = TRANSFERS - RtlNumberOfSetBitsUlongPtr(Stream->Free);
        KeReleaseSpinLock(&Stream->Lock, OldIrql);
        if (Index == TRANSFERS)
            return;

        /* More data may come before the device needs it */
        if (!NT_SUCCESS(KsPinGetAvailableByteCount(Stream->Pin, &Available, NULL)))
            Available = 0;
        if (Busy >= MINIMUM_TRANSFERS && (ULONG)max(Available, 0) < Stream->Pipe->NominalBytes)
            return;

        Transfer = &Stream->Pipe->Transfers[Index];
        UaPrepareTransfer(Transfer);
        ASSERT(IsListEmpty(&Stream->Clones[Index]));
        Stream->DataBytes[Index] = TakeData(Stream, Transfer, Index);
        FillSilence(Stream, Transfer->Buffer + Stream->DataBytes[Index], Transfer->Bytes - Stream->DataBytes[Index]);
        KeAcquireSpinLock(&Stream->Lock, &OldIrql);
        ASSERT(Stream->Free & (1UL << Index));
        Stream->Free &= ~(1UL << Index);
        Stream->Taken += Stream->DataBytes[Index];
        KeReleaseSpinLock(&Stream->Lock, OldIrql);
        if (!UaSubmitTransfer(Transfer))
        {
            /* The stream is stopping, and this data is not played */
            ReleaseFrames(&Stream->Clones[Index], &Stream->Lock);
            KeAcquireSpinLock(&Stream->Lock, &OldIrql);
            Stream->Played += Stream->DataBytes[Index];
            Stream->Free |= 1UL << Index;
            KeReleaseSpinLock(&Stream->Lock, OldIrql);
            return;
        }
    }
}

static
VOID
SubmitInput(
    _Inout_ PSTREAM Stream,
    _Inout_ PUA_TRANSFER Transfer)
{
    KIRQL OldIrql;

    if (UaSubmitTransfer(Transfer))
        return;
    KeAcquireSpinLock(&Stream->Lock, &OldIrql);
    Stream->Free |= 1UL << IndexOf(Stream, Transfer);
    KeReleaseSpinLock(&Stream->Lock, OldIrql);
}

static
VOID
ProcessInput(
    _Inout_ PSTREAM Stream)
{
    PKSSTREAM_POINTER Pointer;
    PUA_TRANSFER Transfer;
    ULONG Waiting, Count;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    for (;;)
    {
        KeAcquireSpinLock(&Stream->Lock, &OldIrql);
        Transfer = Stream->Running && !IsListEmpty(&Stream->Ready) ? CONTAINING_RECORD(Stream->Ready.Flink, UA_TRANSFER, Link) : NULL;
        for (Waiting = 0, Entry = Stream->Ready.Flink; Entry != &Stream->Ready; Entry = Entry->Flink)
            Waiting++;
        KeReleaseSpinLock(&Stream->Lock, OldIrql);
        if (Transfer == NULL)
            return;

        Pointer = KsPinGetLeadingEdgeStreamPointer(Stream->Pin, KSSTREAM_POINTER_STATE_LOCKED);
        if (Pointer != NULL)
        {
            Count = min(Pointer->OffsetOut.Remaining, Transfer->Bytes - Stream->ReadOffset);
            RtlCopyMemory(Pointer->OffsetOut.Data, Transfer->Buffer + Stream->ReadOffset, Count);
            if (Stream->Lost)
                Pointer->StreamHeader->OptionsFlags |= KSSTREAM_HEADER_OPTIONSF_DATADISCONTINUITY;
            Stream->Lost = FALSE;
            KsStreamPointerAdvanceOffsetsAndUnlock(Pointer, 0, Count, FALSE);
            Stream->ReadOffset += Count;
            KeAcquireSpinLock(&Stream->Lock, &OldIrql);
            Stream->Taken += Count;
            KeReleaseSpinLock(&Stream->Lock, OldIrql);
            if (Stream->ReadOffset < Transfer->Bytes)
                continue;
        }
        else if (Waiting < TRANSFERS)
        {
            return;
        }
        else
        {
            /* Nobody has asked for data in time; the oldest makes room, so that the device is not kept waiting */
            Stream->Lost = TRUE;
        }
        KeAcquireSpinLock(&Stream->Lock, &OldIrql);
        RemoveEntryList(&Transfer->Link);
        KeReleaseSpinLock(&Stream->Lock, OldIrql);
        Stream->ReadOffset = 0;
        SubmitInput(Stream, Transfer);
    }
}

static
NTSTATUS
NTAPI
SoundProcess(
    _In_ PKSPIN Pin)
{
    PSTREAM Stream = Pin->Context;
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
    else if (Stream->Setting->Input)
        ProcessInput(Stream);
    else
        ProcessOutput(Stream);
    KeAcquireSpinLock(&Stream->Lock, &OldIrql);
    KeSetEvent(&Stream->Quiet, IO_NO_INCREMENT, FALSE);
    KeReleaseSpinLock(&Stream->Lock, OldIrql);

    /* The next transfer that comes back, or the next frame, goes on from here */
    return STATUS_PENDING;
}

static
VOID
SoundCompleted(
    _In_ PVOID Context,
    _In_ PUA_TRANSFER Transfer)
{
    PSTREAM Stream = Context;
    const ULONG Index = IndexOf(Stream, Transfer);
    BOOLEAN Working;
    KIRQL OldIrql;

    if (!Stream->Setting->Input)
        ReleaseFrames(&Stream->Clones[Index], &Stream->Lock);
    KeAcquireSpinLock(&Stream->Lock, &OldIrql);
    Stream->Failures = NT_SUCCESS(Transfer->Status) ? 0 : Stream->Failures + 1;
    Working = Stream->Failures < MAXIMUM_FAILURES;
    ASSERT(!(Stream->Free & (1UL << Index)));
    if (!Stream->Setting->Input)
    {
        Stream->Played += Stream->DataBytes[Index];
        ASSERT(Stream->Played <= Stream->Taken);
        Stream->PlayedTime = KeQueryPerformanceCounter(NULL);
        Stream->Free |= 1UL << Index;
    }
    else if (Working)
    {
        /* One without data still has to go out again */
        InsertTailList(&Stream->Ready, &Transfer->Link);
    }
    else
    {
        Stream->Free |= 1UL << Index;
    }
    KeReleaseSpinLock(&Stream->Lock, OldIrql);
    KsPinAttemptProcessing(Stream->Pin, FALSE);
}

/* The wave format inside a data format, or NULL if it is none or its parts do not fit each other */
static
const WAVEFORMATEX *
ReadWaveFormat(
    _In_ const KSDATAFORMAT *Format,
    _Out_ PGUID Subtype)
{
    const WAVEFORMATEX *Wave = (const WAVEFORMATEX *)(Format + 1);

    if (Format->FormatSize < sizeof(*Format) + sizeof(*Wave) || !IsEqualGUID(&Format->Specifier, &WaveSpecifier))
        return NULL;
    if (Wave->nChannels == 0 || Wave->nSamplesPerSec == 0 || Wave->wBitsPerSample % 8 != 0 ||
        Wave->nBlockAlign != Wave->nChannels * (Wave->wBitsPerSample / 8))
    {
        return NULL;
    }
    if (Wave->wFormatTag == WAVE_FORMAT_EXTENSIBLE)
    {
        if (Format->FormatSize < sizeof(*Format) + sizeof(WAVEFORMATEXTENSIBLE) || Wave->cbSize < sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX))
            return NULL;
        *Subtype = ((const WAVEFORMATEXTENSIBLE *)Wave)->SubFormat;
        return Wave;
    }
    *Subtype = PcmSubtype;
    Subtype->Data1 = Wave->wFormatTag;
    return Wave;
}

/* The setting with the smallest packets that carries a format */
static
const UA_SETTING *
FindSetting(
    _In_ PUA_DEVICE Usb,
    _In_ UCHAR Terminal,
    _In_ const KSDATAFORMAT *Format,
    _Out_ PULONG Rate)
{
    const UA_SETTING *Setting, *Best = NULL;
    const WAVEFORMATEX *Wave;
    GUID Subtype;
    ULONG i;

    *Rate = 0;
    Wave = ReadWaveFormat(Format, &Subtype);
    if (Wave == NULL)
        return NULL;
    for (i = 0; i < Usb->Function->SettingCount; i++)
    {
        Setting = &Usb->Function->Settings[i];
        if (Setting->Terminal != Terminal || SettingSubtype(Setting) == NULL || !IsEqualGUID(SettingSubtype(Setting), &Subtype))
            continue;
        if (Setting->Channels != Wave->nChannels || 8UL * Setting->ContainerBytes != Wave->wBitsPerSample || !UaSettingHasRate(Setting, Wave->nSamplesPerSec))
            continue;
        if (!UaSettingCarries(Usb, Setting, Wave->nSamplesPerSec) || (Best != NULL && Best->MaximumPacket <= Setting->MaximumPacket))
            continue;
        Best = Setting;
    }
    if (Best != NULL)
        *Rate = Wave->nSamplesPerSec;
    return Best;
}

static
NTSTATUS
NTAPI
SoundSetFormat(
    _In_ PKSPIN Pin,
    _In_opt_ PKSDATAFORMAT OldFormat,
    _In_opt_ PKSMULTIPLE_ITEM OldAttributeList,
    _In_ const KSDATARANGE *DataRange,
    _In_opt_ const KSATTRIBUTE_LIST *AttributeRange)
{
    PDEVICE Device = GetDevice(Pin);
    PSTREAM Stream = Pin->Context;
    const UA_SETTING *Setting;
    ULONG Rate;

    UNREFERENCED_PARAMETER(OldAttributeList);
    UNREFERENCED_PARAMETER(DataRange);
    UNREFERENCED_PARAMETER(AttributeRange);
    PAGED_CODE();
    ASSERT(Pin->Id < Device->Topology->Shape->PinCount);
    Setting = FindSetting(Device->Usb, Device->Topology->Shape->Pins[Pin->Id].Terminal->Id, Pin->ConnectionFormat, &Rate);
    if (Setting == NULL)
        return STATUS_NO_MATCH;

    /* The first call comes before the stream exists */
    if (OldFormat == NULL || Stream == NULL)
        return STATUS_SUCCESS;
    if (Stream->Pipe != NULL)
        return STATUS_INVALID_DEVICE_STATE;
    Stream->Setting = Setting;
    Stream->Rate = Rate;
    Stream->FrameBytes = (ULONG)Setting->Channels * Setting->ContainerBytes;
    Stream->BytesPerSecond = Rate * Stream->FrameBytes;
    return STATUS_SUCCESS;
}

/* Data that waits from before a pause is not wanted any more */
static
VOID
StartStream(
    _Inout_ PSTREAM Stream)
{
    KIRQL OldIrql;
    ULONG i;

    KeAcquireSpinLock(&Stream->Lock, &OldIrql);
    ASSERT(!Stream->Running);
    InitializeListHead(&Stream->Ready);
    Stream->ReadOffset = 0;
    Stream->Failures = 0;
    Stream->Free = Stream->Setting->Input ? 0 : ALL_TRANSFERS;
    Stream->PlayedTime = KeQueryPerformanceCounter(NULL);
    Stream->Running = TRUE;
    KeReleaseSpinLock(&Stream->Lock, OldIrql);
    UaStartPipe(Stream->Pipe);
    for (i = 0; Stream->Setting->Input && i < TRANSFERS; i++)
        SubmitInput(Stream, &Stream->Pipe->Transfers[i]);
}

static
VOID
PauseStream(
    _Inout_ PSTREAM Stream)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&Stream->Lock, &OldIrql);
    Stream->Running = FALSE;
    KeReleaseSpinLock(&Stream->Lock, OldIrql);

    KeWaitForSingleObject(&Stream->Quiet, Executive, KernelMode, FALSE, NULL);

    /* What the device has been given is played to its end; a later start goes on behind it */
    UaStopPipe(Stream->Pipe, Stream->Setting->Input);
    ASSERT(Stream->Setting->Input || Stream->Free == ALL_TRANSFERS);
}

static
NTSTATUS
NTAPI
SoundSetState(
    _In_ PKSPIN Pin,
    _In_ KSSTATE ToState,
    _In_ KSSTATE FromState)
{
    PSTREAM Stream = Pin->Context;
    NTSTATUS Status;
    KIRQL OldIrql;

    PAGED_CODE();
    if (FromState == KSSTATE_RUN && ToState != KSSTATE_RUN)
        PauseStream(Stream);
    if (ToState == KSSTATE_STOP && Stream->Pipe != NULL)
    {
        UaClosePipe(Stream->Pipe);
        Stream->Pipe = NULL;
        KeAcquireSpinLock(&Stream->Lock, &OldIrql);
        Stream->Taken = 0;
        Stream->Played = 0;
        Stream->Reported = 0;
        KeReleaseSpinLock(&Stream->Lock, OldIrql);
    }
    if (ToState != KSSTATE_STOP && Stream->Pipe == NULL)
    {
        Status = UaOpenPipe(Stream->Usb, Stream->Setting, Stream->Rate, TRANSFERS, TRANSFER_MILLISECONDS, SoundCompleted, Stream, &Stream->Pipe);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    if (ToState == KSSTATE_RUN && FromState != KSSTATE_RUN)
        StartStream(Stream);
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
SoundSleep(
    _In_ PKSPIN Pin,
    _In_ DEVICE_POWER_STATE State)
{
    PSTREAM Stream = Pin->Context;

    UNREFERENCED_PARAMETER(State);
    if (Pin->DeviceState == KSSTATE_RUN && Stream->Pipe != NULL)
        PauseStream(Stream);
}

static
VOID
NTAPI
SoundWake(
    _In_ PKSPIN Pin,
    _In_ DEVICE_POWER_STATE State)
{
    PSTREAM Stream = Pin->Context;

    UNREFERENCED_PARAMETER(State);
    if (Pin->DeviceState != KSSTATE_RUN || Stream->Pipe == NULL)
        return;
    StartStream(Stream);
    KsPinAttemptProcessing(Pin, TRUE);
}

static
NTSTATUS
NTAPI
SoundCreate(
    _In_ PKSPIN Pin,
    _In_ PIRP Irp)
{
    PDEVICE Device = GetDevice(Pin);
    PSTREAM Stream;
    NTSTATUS Status;
    ULONG i;

    UNREFERENCED_PARAMETER(Irp);
    PAGED_CODE();
    ASSERT(Pin->Id < Device->Topology->Shape->PinCount);
    ASSERT(Device->Topology->Shape->Pins[Pin->Id].Kind == UaPinSound);
    Stream = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Stream), UA_TAG);
    if (Stream == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = KsAddItemToObjectBag(Pin->Bag, Stream, NULL);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Stream, UA_TAG);
        return Status;
    }
    Stream->Pin = Pin;
    Stream->Usb = Device->Usb;
    KeInitializeSpinLock(&Stream->Lock);
    KeInitializeEvent(&Stream->Quiet, NotificationEvent, TRUE);
    InitializeListHead(&Stream->Ready);
    for (i = 0; i < TRANSFERS; i++)
        InitializeListHead(&Stream->Clones[i]);
    Stream->Setting = FindSetting(Device->Usb, Device->Topology->Shape->Pins[Pin->Id].Terminal->Id, Pin->ConnectionFormat, &Stream->Rate);
    if (Stream->Setting == NULL)
        return STATUS_NO_MATCH;
    Stream->FrameBytes = (ULONG)Stream->Setting->Channels * Stream->Setting->ContainerBytes;
    Stream->BytesPerSecond = Stream->Rate * Stream->FrameBytes;
    Pin->Context = Stream;
    KsPinRegisterPowerCallbacks(Pin, SoundSleep, SoundWake);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
SoundClose(
    _In_ PKSPIN Pin,
    _In_ PIRP Irp)
{
    PSTREAM Stream = Pin->Context;

    UNREFERENCED_PARAMETER(Irp);
    PAGED_CODE();

    /* A pin that is closed in another state has stopped already */
    if (Stream != NULL && Stream->Pipe != NULL)
        SoundSetState(Pin, KSSTATE_STOP, Stream->Running ? KSSTATE_RUN : KSSTATE_PAUSE);
    return STATUS_SUCCESS;
}

const KSPIN_DISPATCH SoundPinDispatch =
{
    .Create = SoundCreate,
    .Close = SoundClose,
    .Process = SoundProcess,
    .SetDataFormat = SoundSetFormat,
    .SetDeviceState = SoundSetState
};

/* The device reports after each transfer; between two reports the clock of the system goes on from the last one */
static
NTSTATUS
NTAPI
GetPosition(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    PKSPIN Pin = KsGetPinFromIrp(Irp);
    PKSAUDIO_POSITION Position = Data;
    LONG Input = 0, Output = 0;
    LARGE_INTEGER Frequency, Now;
    ULONGLONG Moved;
    PSTREAM Stream;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(Request);
    if (Pin == NULL || Pin->Context == NULL)
        return STATUS_INVALID_DEVICE_REQUEST;
    Stream = Pin->Context;
    if (!NT_SUCCESS(KsPinGetAvailableByteCount(Pin, &Input, &Output)))
        Input = Output = 0;
    KeAcquireSpinLock(&Stream->Lock, &OldIrql);
    if (Stream->Setting->Input)
    {
        Position->PlayOffset = Stream->Taken;
        Position->WriteOffset = Stream->Taken + max(Output, 0);
    }
    else
    {
        Now = KeQueryPerformanceCounter(&Frequency);
        Moved = 0;
        if (Stream->Running && Stream->Played < Stream->Taken)
        {
            Moved = (ULONGLONG)(Now.QuadPart - Stream->PlayedTime.QuadPart) * Stream->BytesPerSecond / (ULONGLONG)Frequency.QuadPart;
            Moved = min(Moved - Moved % Stream->FrameBytes, min(Stream->Pipe->NominalBytes, Stream->Taken - Stream->Played));
        }
        Stream->Reported = max(Stream->Reported, Stream->Played + Moved);
        Position->PlayOffset = Stream->Reported;
        Position->WriteOffset = Stream->Taken + max(Input, 0);
    }
    KeReleaseSpinLock(&Stream->Lock, OldIrql);
    return STATUS_SUCCESS;
}

static DEFINE_KSPROPERTY_TABLE(PinAudioItems)
{
    DEFINE_KSPROPERTY_ITEM(KSPROPERTY_AUDIO_POSITION, GetPosition, sizeof(KSPROPERTY), sizeof(KSAUDIO_POSITION), NULL, NULL, 0, NULL, NULL, 0)
};
static DEFINE_KSPROPERTY_SET_TABLE(PinSets) { DEFINE_KSPROPERTY_SET(&AudioSet, SIZEOF_ARRAY(PinAudioItems), PinAudioItems, 0, NULL) };
DEFINE_KSAUTOMATION_TABLE(SoundPinAutomation) { DEFINE_KSAUTOMATION_PROPERTIES(PinSets), DEFINE_KSAUTOMATION_METHODS_NULL, DEFINE_KSAUTOMATION_EVENTS_NULL };

/* Any size of frames will do */
DECLARE_SIMPLE_FRAMING_EX(SoundFraming, STATIC_KSMEMORY_TYPE_KERNEL_NONPAGED, KSALLOCATOR_REQUIREMENTF_SYSTEM_MEMORY | KSALLOCATOR_REQUIREMENTF_PREFERENCES_ONLY,
                          8, FILE_LONG_ALIGNMENT, 1, PAGE_SIZE);

NTSTATUS
NTAPI
IntersectSound(
    _In_opt_ PVOID Context,
    _In_ PIRP Irp,
    _In_ PKSP_PIN Pin,
    _In_ PKSDATARANGE DataRange,
    _In_ PKSDATARANGE MatchingDataRange,
    _In_ ULONG DataBufferSize,
    _Out_writes_bytes_to_opt_(DataBufferSize, *DataSize) PVOID Data,
    _Out_ PULONG DataSize)
{
    const KSDATARANGE_AUDIO *Wanted = (const KSDATARANGE_AUDIO *)DataRange, *Own = (const KSDATARANGE_AUDIO *)MatchingDataRange;
    PKSDATAFORMAT Format = Data;
    PWAVEFORMATEXTENSIBLE Wave;
    ULONG Rate, Size, Bytes;
    BOOLEAN Extensible;

    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Irp);
    UNREFERENCED_PARAMETER(Pin);
    PAGED_CODE();
    *DataSize = 0;
    if (DataRange->FormatSize < sizeof(*Wanted) || !IsEqualGUID(&DataRange->Specifier, &WaveSpecifier))
        return STATUS_NO_MATCH;
    Rate = min(Wanted->MaximumSampleFrequency, Own->MaximumSampleFrequency);
    if (Rate < Wanted->MinimumSampleFrequency || Rate < Own->MinimumSampleFrequency || Wanted->MaximumChannels < Own->MaximumChannels ||
        Own->MaximumBitsPerSample < Wanted->MinimumBitsPerSample || Own->MaximumBitsPerSample > Wanted->MaximumBitsPerSample)
    {
        return STATUS_NO_MATCH;
    }

    Extensible = Own->MaximumChannels > 2 || Own->MaximumBitsPerSample > 16;
    Size = sizeof(*Format) + (Extensible ? sizeof(WAVEFORMATEXTENSIBLE) : sizeof(WAVEFORMATEX));
    *DataSize = Size;
    if (DataBufferSize == 0)
        return STATUS_BUFFER_OVERFLOW;
    if (DataBufferSize < Size)
        return STATUS_BUFFER_TOO_SMALL;
    Bytes = Own->MaximumChannels * Own->MaximumBitsPerSample / 8;
    RtlZeroMemory(Data, Size);
    Format->FormatSize = Size;
    Format->SampleSize = Bytes;
    Format->MajorFormat = Own->DataRange.MajorFormat;
    Format->SubFormat = Own->DataRange.SubFormat;
    Format->Specifier = WaveSpecifier;
    Wave = (PWAVEFORMATEXTENSIBLE)(Format + 1);
    Wave->Format.wFormatTag = Extensible ? WAVE_FORMAT_EXTENSIBLE : (USHORT)Own->DataRange.SubFormat.Data1;
    Wave->Format.nChannels = (USHORT)Own->MaximumChannels;
    Wave->Format.nSamplesPerSec = Rate;
    Wave->Format.wBitsPerSample = (USHORT)Own->MaximumBitsPerSample;
    Wave->Format.nBlockAlign = (USHORT)Bytes;
    Wave->Format.nAvgBytesPerSec = Rate * Bytes;
    if (Extensible)
    {
        Wave->Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
        Wave->Samples.wValidBitsPerSample = Wave->Format.wBitsPerSample;
        Wave->dwChannelMask = Own->MaximumChannels < 32 ? (1UL << Own->MaximumChannels) - 1 : 0;
        Wave->SubFormat = Own->DataRange.SubFormat;
    }
    return STATUS_SUCCESS;
}
