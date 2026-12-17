/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Contract of the ports that pass packets: WavePci, WaveCyclic and MIDI
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "PcTest.hpp"

/* ---- WavePci ---- */

class CTestStreamPci : public IMiniportWavePciStream, public CUnknown
{
public:
    PPORTWAVEPCISTREAM Port;

    DECLARE_STD_UNKNOWN();

    CTestStreamPci(_In_ PPORTWAVEPCISTREAM PortStream) : CUnknown(NULL), Port(PortStream)
    {
        Port->AddRef();
    }

    ~CTestStreamPci()
    {
        KavLog(PctStreamGone, 0);
        Port->Release();
    }

    STDMETHODIMP_(NTSTATUS) SetFormat(_In_ PKSDATAFORMAT DataFormat)
    {
        UNREFERENCED_PARAMETER(DataFormat);
        KavLog(PctFormat, 0);
        return STATUS_SUCCESS;
    }

    STDMETHODIMP_(NTSTATUS) SetState(_In_ KSSTATE State)
    {
        KavLog(PctState, State);
        return STATUS_SUCCESS;
    }

    STDMETHODIMP_(NTSTATUS) GetPosition(_Out_ PULONGLONG Position)
    {
        *Position = 12;
        return STATUS_SUCCESS;
    }

    STDMETHODIMP_(NTSTATUS) NormalizePhysicalPosition(_Inout_ PLONGLONG PhysicalPosition)
    {
        UNREFERENCED_PARAMETER(PhysicalPosition);
        return STATUS_SUCCESS;
    }

    STDMETHODIMP_(NTSTATUS) GetAllocatorFraming(_Out_ PKSALLOCATOR_FRAMING AllocatorFraming)
    {
        AllocatorFraming->Frames = 8;
        AllocatorFraming->FrameSize = 1920;
        AllocatorFraming->FileAlignment = FILE_LONG_ALIGNMENT;
        AllocatorFraming->PoolType = NonPagedPool;
        return STATUS_SUCCESS;
    }

    STDMETHODIMP_(NTSTATUS) RevokeMappings(_In_ PVOID FirstTag, _In_ PVOID LastTag, _Out_ PULONG MappingsRevoked)
    {
        KavLog(PctRevoke, static_cast<ULONG>(reinterpret_cast<ULONG_PTR>(FirstTag) << 8 | reinterpret_cast<ULONG_PTR>(LastTag)));
        *MappingsRevoked = static_cast<ULONG>(reinterpret_cast<ULONG_PTR>(LastTag) - reinterpret_cast<ULONG_PTR>(FirstTag) + 1);
        return STATUS_SUCCESS;
    }

    STDMETHODIMP_(void) MappingAvailable()
    {
        KavLog(PctMapping, 0);
    }

    STDMETHODIMP_(void) Service()
    {
        KavLog(PctService, 1);
    }
};

TEST_QUERY(CTestStreamPci, IMiniportWavePciStream)

static CTestStreamPci *PciStream;

class CTestWavePci : public IMiniportWavePci, public CUnknown
{
private:
    PPORTWAVEPCI m_Port;

public:
    DECLARE_STD_UNKNOWN();

    CTestWavePci() : CUnknown(NULL), m_Port(NULL)
    {
    }

    ~CTestWavePci()
    {
        if (m_Port != NULL)
            m_Port->Release();
    }

    TEST_MINIPORT_BASICS()

    STDMETHODIMP_(NTSTATUS) Init(_In_ PUNKNOWN UnknownAdapter, _In_ PRESOURCELIST ResourceList, _In_ PPORTWAVEPCI Port, _Out_ PSERVICEGROUP *ServiceGroup)
    {
        UNREFERENCED_PARAMETER(UnknownAdapter);
        UNREFERENCED_PARAMETER(ResourceList);
        KavLog(PctInit, 0);
        m_Port = Port;
        m_Port->AddRef();
        return PcNewServiceGroup(ServiceGroup, NULL);
    }

    STDMETHODIMP_(NTSTATUS) NewStream(_Out_ PMINIPORTWAVEPCISTREAM *Stream, _In_opt_ PUNKNOWN OuterUnknown, _In_ POOL_TYPE PoolType, _In_ PPORTWAVEPCISTREAM PortStream,
                                      _In_ ULONG Pin, _In_ BOOLEAN Capture, _In_ PKSDATAFORMAT DataFormat, _Out_ PDMACHANNEL *DmaChannel, _Out_ PSERVICEGROUP *ServiceGroup)
    {
        NTSTATUS Status;

        UNREFERENCED_PARAMETER(OuterUnknown);
        UNREFERENCED_PARAMETER(DataFormat);
        KavLog(PctNewStream, Pin << 1 | Capture);
        *ServiceGroup = NULL;
        Status = m_Port->NewMasterDmaChannel(DmaChannel, NULL, PoolType, NULL, TRUE, TRUE, FALSE, FALSE, Width32Bits, MaximumDmaSpeed, 0x10000, 0);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
            return Status;
        PciStream = new(NonPagedPoolNx, PCT_TAG) CTestStreamPci(PortStream);
        if (PciStream == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        PciStream->AddRef();
        *Stream = PciStream;
        return STATUS_SUCCESS;
    }

    STDMETHODIMP_(void) Service()
    {
        KavLog(PctService, 0);
    }
};

TEST_QUERY(CTestWavePci, IMiniportWavePci)

static
NTSTATUS
StartWavePci(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PRESOURCELIST ResourceList)
{
    return InstallTest<CTestWavePci, IMiniportWavePci>(CLSID_PortWavePci, DeviceObject, Irp, ResourceList);
}

static
NTSTATUS
TakeMapping(
    _In_ ULONG Tag,
    _Out_ PULONG Bytes,
    _Outptr_ PUCHAR *Address,
    _Out_ PULONG Flags)
{
    PHYSICAL_ADDRESS Physical;
    PVOID Virtual = NULL;
    NTSTATUS Status;
    KIRQL OldIrql;

    *Bytes = *Flags = 0;
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    Status = PciStream->Port->GetMapping(ULongToPtr(Tag), &Physical, &Virtual, Bytes, Flags);
    KeLowerIrql(OldIrql);
    *Address = static_cast<PUCHAR>(Virtual);
    return Status;
}

static
NTSTATUS
GiveMapping(
    _In_ ULONG Tag)
{
    NTSTATUS Status;
    KIRQL OldIrql;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    Status = PciStream->Port->ReleaseMapping(ULongToPtr(Tag));
    KeLowerIrql(OldIrql);
    return Status;
}

START_TEST(PcWavePci)
{
    KSALLOCATOR_FRAMING Framing;
    KSAUDIO_POSITION Position;
    KAV_FILE Filter, Pin;
    KAV_STREAM First, Second;
    ULONG Bytes, Flags, Returned;
    PUCHAR Address;

    PciStream = NULL;
    if (!AdapterBegin(StartWavePci, &Filter))
    {
        AdapterEnd(&Filter);
        return;
    }
    KavExpect({ PctAdapterStart, 0 }, { PctInit, 0 });
    CheckFilter(&Filter, MAXULONG);
    ok_eq_hex(WaveConnect(&Filter, PIN_STREAM, KSINTERFACE_STANDARD_STREAMING, 48000, &Pin), STATUS_SUCCESS);
    if (!skip(Pin.Object != NULL && PciStream != NULL, "The pin does not open\n"))
    {
        KavExpect({ PctNewStream, PIN_STREAM << 1 });
        ok_eq_hex(KavProperty(&Pin, &KSPROPSETID_Connection, KSPROPERTY_CONNECTION_ALLOCATORFRAMING, KSPROPERTY_TYPE_GET, 0, &Framing, sizeof(Framing), &Returned), STATUS_SUCCESS);
        ok_eq_ulong(Framing.FrameSize, 1920UL);
        KavStream(&First, &Pin, TRUE, 1, 64);
        trace("A packet in the stop state: 0x%lx\n", First.Status);
        ok(!NT_SUCCESS(First.Status), "A stopped pin takes a packet\n");
        ok_eq_hex(KavSetState(&Pin, KSSTATE_PAUSE), STATUS_SUCCESS);
        KavExpect({ PctState, KSSTATE_ACQUIRE }, { PctState, KSSTATE_PAUSE });

        /* Nothing is there, so the miniport driver hears of the next packet */
        ok_eq_hex(TakeMapping(1, &Bytes, &Address, &Flags), STATUS_NOT_FOUND);
        KavStream(&First, &Pin, TRUE, 2, 40);
        ok_eq_hex(First.Status, STATUS_PENDING);
        KavExpect({ PctMapping, 0 });
        ok_eq_hex(TakeMapping(1, &Bytes, &Address, &Flags), STATUS_SUCCESS);
        ok_eq_ulong(Bytes, 40UL);
        ok(Address != NULL && Address[0] == 0x10, "Not the first frame\n");
        trace("Flags of a frame that is not the last of its request: 0x%lx\n", Flags);
        ok_eq_hex(TakeMapping(2, &Bytes, &Address, &Flags), STATUS_SUCCESS);
        ok(Address != NULL && Address[0] == 0x11, "Not the second frame\n");
        ok(Flags != 0, "The packet does not end\n");
        ok_eq_hex(TakeMapping(3, &Bytes, &Address, &Flags), STATUS_NOT_FOUND);

        /* A request is done when all its mappings are back */
        ok_eq_hex(GiveMapping(1), STATUS_SUCCESS);
        ok_bool_false(KavIsDone(&First), "Done with a mapping left");
        ok_eq_hex(GiveMapping(2), STATUS_SUCCESS);
        ok_bool_true(KavIsDone(&First), "Done");
        ok_eq_hex(First.IoStatus.Status, STATUS_SUCCESS);
        ok_eq_ulongptr(First.IoStatus.Information, 2 * sizeof(KSSTREAM_HEADER));
        KavExpectNothing();

        ok_eq_hex(KavProperty(&Pin, &AudioSetId, KSPROPERTY_AUDIO_POSITION, KSPROPERTY_TYPE_GET, 0, &Position, sizeof(Position), &Returned), STATUS_SUCCESS);
        ok_eq_ulonglong(Position.PlayOffset, 12ULL);
        ok_eq_ulonglong(Position.WriteOffset, 80ULL);

        /* The device has to give back what is canceled */
        KavStream(&First, &Pin, TRUE, 1, 16);
        KavStream(&Second, &Pin, TRUE, 1, 16);
        KavClear();
        ok_eq_hex(TakeMapping(4, &Bytes, &Address, &Flags), STATUS_SUCCESS);
        ok_eq_hex(TakeMapping(5, &Bytes, &Address, &Flags), STATUS_SUCCESS);
        ok_bool_true(IoCancelIrp(First.Irp), "Canceled");
        KavExpect({ PctRevoke, 0x0404 });
        ok_bool_true(KavIsDone(&First), "Done by cancellation");
        ok_eq_hex(First.IoStatus.Status, STATUS_CANCELLED);
        ok_bool_false(KavIsDone(&Second), "The other request");
        ok_eq_hex(KavSetState(&Pin, KSSTATE_STOP), STATUS_SUCCESS);
        ok_bool_true(KavIsDone(&Second), "Done by the stop");
        trace("A packet that is left when the pin stops: 0x%lx, %lu\n", Second.IoStatus.Status, static_cast<ULONG>(Second.IoStatus.Information));
        KavExpect({ PctState, KSSTATE_ACQUIRE }, { PctState, KSSTATE_STOP }, { PctRevoke, 0x0505 });
        KavClose(&Pin);
        KavExpect({ PctStreamGone, 0 });
    }
    AdapterEnd(&Filter);
}

/* ---- WaveCyclic ---- */

static struct
{
    PSERVICEGROUP Group;
    PPORTWAVECYCLIC Port;
    PDMACHANNEL Channel;
    ULONG Position;
} Cyclic;

class CTestStreamCyclic : public IMiniportWaveCyclicStream, public CUnknown
{
public:
    DECLARE_STD_UNKNOWN();

    CTestStreamCyclic() : CUnknown(NULL)
    {
    }

    ~CTestStreamCyclic()
    {
        KavLog(PctStreamGone, 0);
    }

    STDMETHODIMP_(NTSTATUS) SetFormat(_In_ PKSDATAFORMAT DataFormat)
    {
        UNREFERENCED_PARAMETER(DataFormat);
        KavLog(PctFormat, 0);
        return STATUS_SUCCESS;
    }

    STDMETHODIMP_(ULONG) SetNotificationFreq(_In_ ULONG Interval, _Out_ PULONG FrameSize)
    {
        *FrameSize = Interval * 48 * 4;
        return Interval;
    }

    STDMETHODIMP_(NTSTATUS) SetState(_In_ KSSTATE State)
    {
        KavLog(PctState, State);
        return STATUS_SUCCESS;
    }

    STDMETHODIMP_(NTSTATUS) GetPosition(_Out_ PULONG Position)
    {
        *Position = Cyclic.Position;
        return STATUS_SUCCESS;
    }

    STDMETHODIMP_(NTSTATUS) NormalizePhysicalPosition(_Inout_ PLONGLONG PhysicalPosition)
    {
        UNREFERENCED_PARAMETER(PhysicalPosition);
        return STATUS_SUCCESS;
    }

    STDMETHODIMP_(void) Silence(_In_ PVOID Buffer, _In_ ULONG ByteCount)
    {
        RtlFillMemory(Buffer, ByteCount, 0x55);
    }
};

TEST_QUERY(CTestStreamCyclic, IMiniportWaveCyclicStream)

class CTestWaveCyclic : public IMiniportWaveCyclic, public CUnknown
{
public:
    DECLARE_STD_UNKNOWN();

    CTestWaveCyclic() : CUnknown(NULL)
    {
    }

    ~CTestWaveCyclic()
    {
    }

    TEST_MINIPORT_BASICS()

    STDMETHODIMP_(NTSTATUS) Init(_In_ PUNKNOWN UnknownAdapter, _In_ PRESOURCELIST ResourceList, _In_ PPORTWAVECYCLIC Port)
    {
        UNREFERENCED_PARAMETER(UnknownAdapter);
        UNREFERENCED_PARAMETER(ResourceList);
        KavLog(PctInit, 0);
        Cyclic.Port = Port;
        return STATUS_SUCCESS;
    }

    STDMETHODIMP_(NTSTATUS) NewStream(_Out_ PMINIPORTWAVECYCLICSTREAM *Stream, _In_opt_ PUNKNOWN OuterUnknown, _In_ POOL_TYPE PoolType, _In_ ULONG Pin, _In_ BOOLEAN Capture,
                                      _In_ PKSDATAFORMAT DataFormat, _Out_ PDMACHANNEL *DmaChannel, _Out_ PSERVICEGROUP *ServiceGroup)
    {
        CTestStreamCyclic *Object;
        NTSTATUS Status;

        UNREFERENCED_PARAMETER(OuterUnknown);
        UNREFERENCED_PARAMETER(PoolType);
        UNREFERENCED_PARAMETER(DataFormat);
        KavLog(PctNewStream, Pin << 1 | Capture);
        Status = Cyclic.Port->NewMasterDmaChannel(DmaChannel, NULL, NULL, 0x4000, TRUE, FALSE, Width32Bits, MaximumDmaSpeed);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
            return Status;
        ok_eq_hex((*DmaChannel)->AllocateBuffer(0x4000, NULL), STATUS_SUCCESS);
        ok_eq_ulong((*DmaChannel)->BufferSize(), 0x4000UL);
        Cyclic.Channel = *DmaChannel;
        Cyclic.Position = 0;
        ok_eq_hex(PcNewServiceGroup(ServiceGroup, NULL), STATUS_SUCCESS);
        Cyclic.Group = *ServiceGroup;
        Object = new(NonPagedPoolNx, PCT_TAG) CTestStreamCyclic();
        if (Object == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        Object->AddRef();
        *Stream = Object;
        return STATUS_SUCCESS;
    }
};

TEST_QUERY(CTestWaveCyclic, IMiniportWaveCyclic)

static
NTSTATUS
StartWaveCyclic(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PRESOURCELIST ResourceList)
{
    return InstallTest<CTestWaveCyclic, IMiniportWaveCyclic>(CLSID_PortWaveCyclic, DeviceObject, Irp, ResourceList);
}

START_TEST(PcWaveCyclic)
{
    KSAUDIO_POSITION Position;
    KAV_FILE Filter, Pin;
    KAV_STREAM Stream;
    PUCHAR Buffer;
    ULONG Returned;

    RtlZeroMemory(&Cyclic, sizeof(Cyclic));
    if (!AdapterBegin(StartWaveCyclic, &Filter))
    {
        AdapterEnd(&Filter);
        return;
    }
    KavExpect({ PctAdapterStart, 0 }, { PctInit, 0 });
    CheckFilter(&Filter, MAXULONG);
    ok_eq_hex(WaveConnect(&Filter, PIN_STREAM, KSINTERFACE_STANDARD_STREAMING, 48000, &Pin), STATUS_SUCCESS);
    if (!skip(Pin.Object != NULL && Cyclic.Channel != NULL, "The pin does not open\n"))
    {
        KavExpect({ PctNewStream, PIN_STREAM << 1 });
        Buffer = static_cast<PUCHAR>(Cyclic.Channel->SystemAddress());
        ok_eq_hex(KavSetState(&Pin, KSSTATE_PAUSE), STATUS_SUCCESS);
        KavExpect({ PctState, KSSTATE_ACQUIRE }, { PctState, KSSTATE_PAUSE });
        KavStream(&Stream, &Pin, TRUE, 2, 64);
        ok_eq_hex(KavSetState(&Pin, KSSTATE_RUN), STATUS_SUCCESS);
        KavExpect({ PctState, KSSTATE_RUN });

        /* The data is in the buffer of the device, and silence is behind it */
        ok_eq_hex(Buffer[0], 0x10UL);
        ok_eq_hex(Buffer[64], 0x11UL);
        ok_eq_hex(Buffer[128], 0x55UL);
        ok_bool_true(KavIsDone(&Stream), "The data has been copied");
        ok_eq_hex(Stream.IoStatus.Status, STATUS_SUCCESS);

        /* Nothing more than the data counts as played */
        Cyclic.Position = 32;
        ok_eq_hex(KavProperty(&Pin, &AudioSetId, KSPROPERTY_AUDIO_POSITION, KSPROPERTY_TYPE_GET, 0, &Position, sizeof(Position), &Returned), STATUS_SUCCESS);
        ok_eq_ulonglong(Position.PlayOffset, 32ULL);
        ok_eq_ulonglong(Position.WriteOffset, 128ULL);
        Cyclic.Position = 1920;
        Cyclic.Port->Notify(Cyclic.Group);
        KeFlushQueuedDpcs();
        ok_eq_hex(KavProperty(&Pin, &AudioSetId, KSPROPERTY_AUDIO_POSITION, KSPROPERTY_TYPE_GET, 0, &Position, sizeof(Position), &Returned), STATUS_SUCCESS);
        ok_eq_ulonglong(Position.PlayOffset, 128ULL);
        KavClose(&Pin);
        KavExpect({ PctState, KSSTATE_PAUSE }, { PctState, KSSTATE_ACQUIRE }, { PctState, KSSTATE_STOP }, { PctStreamGone, 0 });
    }
    AdapterEnd(&Filter);
}
