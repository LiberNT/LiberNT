/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Contract of the MIDI port
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "PcTest.hpp"

#define PIN_OUT 0
#define PIN_IN  2

static struct
{
    UCHAR Written[64];
    ULONG WrittenCount;
    ULONG WriteLimit;
    KEVENT WriteDone;
    ULONG WriteTarget;
    const UCHAR *Incoming;
    ULONG IncomingCount;
    PPORTMIDI Port;
    PSERVICEGROUP Group;
} Midi;

static
VOID
SendMidi(
    _Out_ PKAV_STREAM Stream,
    _In_ const KAV_FILE *Pin,
    _In_ BOOLEAN Write,
    _In_reads_bytes_opt_(Length) const VOID *Data,
    _In_ ULONG Length);

/* A request that comes while the pin is being stopped */
static struct
{
    const KAV_FILE *Pin;
    KAV_STREAM Stream;
} Late;

class CTestStreamMidi : public IMiniportMidiStream, public CUnknown
{
public:
    DECLARE_STD_UNKNOWN();

    CTestStreamMidi() : CUnknown(NULL)
    {
    }

    ~CTestStreamMidi()
    {
        KavLog(PctStreamGone, 0);
    }

    STDMETHODIMP_(NTSTATUS) SetFormat(_In_ PKSDATAFORMAT DataFormat)
    {
        UNREFERENCED_PARAMETER(DataFormat);
        KavLog(PctFormat, 0);
        return STATUS_SUCCESS;
    }

    STDMETHODIMP_(NTSTATUS) SetState(_In_ KSSTATE State)
    {
        static const struct
        {
            KSMUSICFORMAT Format;
            UCHAR Data[4];
        } Packet = { { 0, 3 }, { 0x90, 0x40, 0x7F, 0 } };
        const KAV_FILE *Pin = Late.Pin;

        KavLog(PctState, State);
        if (State == KSSTATE_STOP && Pin != NULL)
        {
            Late.Pin = NULL;
            SendMidi(&Late.Stream, Pin, TRUE, &Packet, sizeof(Packet));
        }
        return STATUS_SUCCESS;
    }

    STDMETHODIMP_(NTSTATUS) Read(_In_ PVOID BufferAddress, _In_ ULONG BufferLength, _Out_ PULONG BytesRead)
    {
        *BytesRead = min(BufferLength, Midi.IncomingCount);
        RtlCopyMemory(BufferAddress, Midi.Incoming, *BytesRead);
        Midi.Incoming += *BytesRead;
        Midi.IncomingCount -= *BytesRead;
        return STATUS_SUCCESS;
    }

    /* Takes no more bytes at a time than the limit, like a device with a small buffer */
    STDMETHODIMP_(NTSTATUS) Write(_In_ PVOID BufferAddress, _In_ ULONG BytesToWrite, _Out_ PULONG BytesWritten)
    {
        ULONG Length = min(min(BytesToWrite, Midi.WriteLimit), sizeof(Midi.Written) - Midi.WrittenCount);

        RtlCopyMemory(Midi.Written + Midi.WrittenCount, BufferAddress, Length);
        Midi.WrittenCount += Length;
        *BytesWritten = Length;
        if (Midi.WrittenCount >= Midi.WriteTarget)
            KeSetEvent(&Midi.WriteDone, IO_NO_INCREMENT, FALSE);
        return STATUS_SUCCESS;
    }
};

TEST_QUERY(CTestStreamMidi, IMiniportMidiStream)

static KSDATARANGE_MUSIC MusicRange =
{
    {
        {
            sizeof(KSDATARANGE_MUSIC), 0, 0, 0, { STATICGUIDOF(KSDATAFORMAT_TYPE_MUSIC) }, { STATICGUIDOF(KSDATAFORMAT_SUBTYPE_MIDI) },
            { STATICGUIDOF(KSDATAFORMAT_SPECIFIER_NONE) }
        }
    },
    { STATICGUIDOF(KSMUSIC_TECHNOLOGY_PORT) }, 0, 0, 0xFFFF
};
static KSDATARANGE CableRange =
{
    {
        sizeof(KSDATARANGE), 0, 0, 0, { STATICGUIDOF(KSDATAFORMAT_TYPE_MUSIC) }, { STATICGUIDOF(KSDATAFORMAT_SUBTYPE_MIDI_BUS) },
        { STATICGUIDOF(KSDATAFORMAT_SPECIFIER_NONE) }
    }
};
static PKSDATARANGE MusicRanges[] = { &MusicRange.DataRange };
static PKSDATARANGE CableRanges[] = { &CableRange };
static PCPIN_DESCRIPTOR MidiPins[] =
{
    { 1, 1, 0, NULL, { 0, NULL, 0, NULL, 1, MusicRanges, KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_SINK, NULL, NULL, { 0 } } },
    { 0, 0, 0, NULL, { 0, NULL, 0, NULL, 1, CableRanges, KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_NONE, NULL, NULL, { 0 } } },
    { 1, 1, 0, NULL, { 0, NULL, 0, NULL, 1, MusicRanges, KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_SINK, NULL, NULL, { 0 } } },
    { 0, 0, 0, NULL, { 0, NULL, 0, NULL, 1, CableRanges, KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_NONE, NULL, NULL, { 0 } } }
};
static PCCONNECTION_DESCRIPTOR MidiConnections[] = { { PCFILTER_NODE, 0, PCFILTER_NODE, 1 }, { PCFILTER_NODE, 3, PCFILTER_NODE, 2 } };
static PCFILTER_DESCRIPTOR MidiFilter =
{
    0, NULL, sizeof(PCPIN_DESCRIPTOR), RTL_NUMBER_OF(MidiPins), MidiPins, sizeof(PCNODE_DESCRIPTOR), 0, NULL, RTL_NUMBER_OF(MidiConnections), MidiConnections, 0, NULL
};

class CTestMidi : public IMiniportMidi, public CUnknown
{
public:
    DECLARE_STD_UNKNOWN();

    CTestMidi() : CUnknown(NULL)
    {
    }

    ~CTestMidi()
    {
    }

    STDMETHODIMP_(NTSTATUS) GetDescription(_Out_ PPCFILTER_DESCRIPTOR *Description)
    {
        *Description = &MidiFilter;
        return STATUS_SUCCESS;
    }

    STDMETHODIMP_(NTSTATUS) DataRangeIntersection(_In_ ULONG PinId, _In_ PKSDATARANGE DataRange, _In_ PKSDATARANGE MatchingDataRange, _In_ ULONG OutputBufferLength,
                                                  _Out_writes_bytes_to_opt_(OutputBufferLength, *ResultantFormatLength) PVOID ResultantFormat, _Out_ PULONG ResultantFormatLength)
    {
        UNREFERENCED_PARAMETER(PinId);
        UNREFERENCED_PARAMETER(DataRange);
        UNREFERENCED_PARAMETER(MatchingDataRange);
        UNREFERENCED_PARAMETER(OutputBufferLength);
        UNREFERENCED_PARAMETER(ResultantFormat);
        UNREFERENCED_PARAMETER(ResultantFormatLength);
        return STATUS_NOT_IMPLEMENTED;
    }

    STDMETHODIMP_(NTSTATUS) Init(_In_ PUNKNOWN UnknownAdapter, _In_ PRESOURCELIST ResourceList, _In_ PPORTMIDI Port, _Out_ PSERVICEGROUP *ServiceGroup)
    {
        UNREFERENCED_PARAMETER(UnknownAdapter);
        UNREFERENCED_PARAMETER(ResourceList);
        KavLog(PctInit, 0);
        Midi.Port = Port;
        return PcNewServiceGroup(ServiceGroup, NULL);
    }

    STDMETHODIMP_(void) Service()
    {
    }

    STDMETHODIMP_(NTSTATUS) NewStream(_Out_ PMINIPORTMIDISTREAM *Stream, _In_opt_ PUNKNOWN OuterUnknown, _In_ POOL_TYPE PoolType, _In_ ULONG Pin, _In_ BOOLEAN Capture,
                                      _In_ PKSDATAFORMAT DataFormat, _Out_ PSERVICEGROUP *ServiceGroup)
    {
        CTestStreamMidi *Object = new(NonPagedPoolNx, PCT_TAG) CTestStreamMidi();

        UNREFERENCED_PARAMETER(OuterUnknown);
        UNREFERENCED_PARAMETER(PoolType);
        UNREFERENCED_PARAMETER(DataFormat);
        KavLog(PctNewStream, Pin << 1 | Capture);
        if (Object == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        ok_eq_hex(PcNewServiceGroup(ServiceGroup, NULL), STATUS_SUCCESS);
        Midi.Group = *ServiceGroup;
        Object->AddRef();
        *Stream = Object;
        return STATUS_SUCCESS;
    }
};

TEST_QUERY(CTestMidi, IMiniportMidi)

static
NTSTATUS
StartMidi(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PRESOURCELIST ResourceList)
{
    return InstallTest<CTestMidi, IMiniportMidi>(CLSID_PortMidi, DeviceObject, Irp, ResourceList);
}

static
NTSTATUS
MidiConnect(
    _In_ const KAV_FILE *Filter,
    _In_ ULONG PinId,
    _Out_ PKAV_FILE File)
{
    struct
    {
        KSPIN_CONNECT Connect;
        KSDATAFORMAT Format;
    } Request;
    NTSTATUS Status;

    RtlZeroMemory(File, sizeof(*File));
    RtlZeroMemory(&Request, sizeof(Request));
    Request.Connect.Interface.Set = KSINTERFACESETID_Standard;
    Request.Connect.Interface.Id = KSINTERFACE_STANDARD_STREAMING;
    Request.Connect.Medium.Set = KSMEDIUMSETID_Standard;
    Request.Connect.PinId = PinId;
    Request.Connect.Priority.PriorityClass = KSPRIORITY_NORMAL;
    Request.Connect.Priority.PrioritySubClass = 1;
    Request.Format = MusicRange.DataRange;
    Request.Format.FormatSize = sizeof(Request.Format);
    Status = KsCreatePin(Filter->Handle, &Request.Connect, GENERIC_READ | GENERIC_WRITE, &File->Handle);
    if (!NT_SUCCESS(Status))
    {
        File->Handle = NULL;
        return Status;
    }
    return ObReferenceObjectByHandle(File->Handle, 0, *IoFileObjectType, KernelMode, reinterpret_cast<PVOID *>(&File->Object), NULL);
}

/* A request whose data is one packet for each of the two messages */
static
VOID
SendMidi(
    _Out_ PKAV_STREAM Stream,
    _In_ const KAV_FILE *Pin,
    _In_ BOOLEAN Write,
    _In_reads_bytes_opt_(Length) const VOID *Data,
    _In_ ULONG Length)
{
    PDEVICE_OBJECT DeviceObject = IoGetRelatedDeviceObject(Pin->Object);

    RtlZeroMemory(Stream, sizeof(*Stream));
    KeInitializeEvent(&Stream->Event, NotificationEvent, FALSE);
    if (Data != NULL)
        RtlCopyMemory(Stream->Data[0], Data, Length);
    Stream->Headers[0].Size = sizeof(Stream->Headers[0]);
    Stream->Headers[0].PresentationTime.Numerator = Stream->Headers[0].PresentationTime.Denominator = 1;
    Stream->Headers[0].Data = Stream->Data[0];
    Stream->Headers[0].FrameExtent = sizeof(Stream->Data[0]);
    Stream->Headers[0].DataUsed = Write ? Length : 0;
    Stream->Status = STATUS_INSUFFICIENT_RESOURCES;
    Stream->Irp = IoBuildDeviceIoControlRequest(Write ? IOCTL_KS_WRITE_STREAM : IOCTL_KS_READ_STREAM, DeviceObject, NULL, 0, Stream->Headers, sizeof(Stream->Headers[0]),
                                                FALSE, &Stream->Event, &Stream->IoStatus);
    if (Stream->Irp == NULL)
        return;
    IoGetNextIrpStackLocation(Stream->Irp)->FileObject = Pin->Object;
    Stream->Status = IoCallDriver(DeviceObject, Stream->Irp);
}

START_TEST(PcMidi)
{
    static const struct
    {
        KSMUSICFORMAT First;
        UCHAR FirstData[4];
        KSMUSICFORMAT Second;
        UCHAR SecondData[8];
    } Packets = { { 0, 3 }, { 0x90, 0x40, 0x7F, 0 }, { 0, 5 }, { 0xF0, 1, 2, 3, 0xF7 } };
    static const UCHAR Expected[] = { 0x90, 0x40, 0x7F, 0xF0, 1, 2, 3, 0xF7 };
    static const UCHAR Incoming[] = { 0x80, 0x40, 0x00 };
    PKSMUSICFORMAT Format;
    LARGE_INTEGER Limit;
    KAV_FILE Filter, Pin;
    KAV_STREAM Stream;

    RtlZeroMemory(&Midi, sizeof(Midi));
    KeInitializeEvent(&Midi.WriteDone, NotificationEvent, FALSE);
    Limit.QuadPart = -50000000LL;
    if (!AdapterBegin(StartMidi, &Filter))
    {
        AdapterEnd(&Filter);
        return;
    }
    KavExpect({ PctAdapterStart, 0 }, { PctInit, 0 });

    ok_eq_hex(MidiConnect(&Filter, PIN_OUT, &Pin), STATUS_SUCCESS);
    if (!skip(Pin.Object != NULL, "The output pin does not open\n"))
    {
        KavExpect({ PctNewStream, PIN_OUT << 1 });
        ok_eq_hex(KavSetState(&Pin, KSSTATE_RUN), STATUS_SUCCESS);
        KavExpect({ PctState, KSSTATE_ACQUIRE }, { PctState, KSSTATE_PAUSE }, { PctState, KSSTATE_RUN });
        Midi.WriteLimit = 2;
        Midi.WriteTarget = sizeof(Expected);
        SendMidi(&Stream, &Pin, TRUE, &Packets, sizeof(Packets));
        ok_eq_hex(KeWaitForSingleObject(&Midi.WriteDone, Executive, KernelMode, FALSE, &Limit), STATUS_SUCCESS);
        ok_eq_ulong(Midi.WrittenCount, static_cast<ULONG>(sizeof(Expected)));
        ok_eq_size(RtlCompareMemory(Midi.Written, Expected, sizeof(Expected)), sizeof(Expected));
        Late.Pin = &Pin;
        ok_eq_hex(KavSetState(&Pin, KSSTATE_STOP), STATUS_SUCCESS);
        ok(Late.Pin == NULL, "No stop\n");
        ok_eq_hex(Late.Stream.Status, STATUS_SUCCESS);
        ok_eq_hex(Late.Stream.IoStatus.Status, STATUS_SUCCESS);
        SendMidi(&Late.Stream, &Pin, TRUE, &Packets, sizeof(Packets));
        ok_eq_hex(Late.Stream.Status, STATUS_INVALID_DEVICE_STATE);
        ok_bool_true(KavIsDone(&Stream), "Done");
        ok_eq_hex(Stream.IoStatus.Status, STATUS_SUCCESS);
        ok_eq_ulongptr(Stream.IoStatus.Information, 0);
        KavClose(&Pin);
        KavClear();
    }

    ok_eq_hex(MidiConnect(&Filter, PIN_IN, &Pin), STATUS_SUCCESS);
    if (!skip(Pin.Object != NULL && Midi.Port != NULL && Midi.Group != NULL, "The input pin does not open\n"))
    {
        KavExpect({ PctNewStream, PIN_IN << 1 | 1 });
        ok_eq_hex(KavSetState(&Pin, KSSTATE_RUN), STATUS_SUCCESS);
        SendMidi(&Stream, &Pin, FALSE, NULL, 0);
        ok_eq_hex(Stream.Status, STATUS_PENDING);
        ok_bool_false(KavIsDone(&Stream), "Done without data");
        Midi.Incoming = Incoming;
        Midi.IncomingCount = sizeof(Incoming);
        Midi.Port->Notify(Midi.Group);
        ok_eq_hex(KeWaitForSingleObject(&Stream.Event, Executive, KernelMode, FALSE, &Limit), STATUS_SUCCESS);
        ok_eq_hex(Stream.IoStatus.Status, STATUS_SUCCESS);
        ok_eq_ulongptr(Stream.IoStatus.Information, sizeof(KSSTREAM_HEADER));
        Format = reinterpret_cast<PKSMUSICFORMAT>(Stream.Data[0]);
        trace("Received %lu bytes: delta %lu, count %lu\n", Stream.Headers[0].DataUsed, Format->TimeDeltaMs, Format->ByteCount);
        ok_eq_ulong(Format->ByteCount, 3UL);
        ok_eq_ulong(Stream.Headers[0].DataUsed, static_cast<ULONG>(sizeof(*Format) + 4));
        ok_eq_size(RtlCompareMemory(Format + 1, Incoming, sizeof(Incoming)), sizeof(Incoming));
        KavClose(&Pin);
    }
    AdapterEnd(&Filter);
}
