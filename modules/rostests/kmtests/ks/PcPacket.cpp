/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Contract of the ports that pass packets: WavePci, WaveCyclic and MIDI
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "PcTest.hpp"

/* For systems that have no DMA adapter for the device of the test: one that takes the addresses of memory as they are, and a channel with a buffer in plain memory */
/* A request that comes while the pin is being stopped */
static struct
{
    const KAV_FILE *Pin;
    KAV_STREAM Stream;
} Late;

static
VOID
SendLate(
    _In_ KSSTATE State)
{
    const KAV_FILE *Pin = Late.Pin;

    if (State != KSSTATE_STOP || Pin == NULL)
        return;
    Late.Pin = NULL;
    KavStream(&Late.Stream, Pin, TRUE, 1, 16);
}

static ULONG PlainRegisters;

static
NTSTATUS
NTAPI
GetList(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PMDL Mdl,
    _In_ PVOID CurrentVa,
    _In_ ULONG Length,
    _In_ PDRIVER_LIST_CONTROL ExecutionRoutine,
    _In_opt_ PVOID Context,
    _In_ BOOLEAN WriteToDevice)
{
    PUCHAR Address = static_cast<PUCHAR>(MmGetSystemAddressForMdlSafe(Mdl, NormalPagePriority | MdlMappingNoExecute)) +
                     (static_cast<PUCHAR>(CurrentVa) - static_cast<PUCHAR>(MmGetMdlVirtualAddress(Mdl)));
    PSCATTER_GATHER_LIST List;
    ULONG Part;

    UNREFERENCED_PARAMETER(DmaAdapter);
    UNREFERENCED_PARAMETER(WriteToDevice);
    List = static_cast<PSCATTER_GATHER_LIST>(ExAllocatePoolZero(NonPagedPoolNx, sizeof(*List) + (Length / PAGE_SIZE + 2) * sizeof(SCATTER_GATHER_ELEMENT), PCT_TAG));
    if (List == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    for (; Length != 0; Length -= Part, Address += Part, List->NumberOfElements++)
    {
        Part = min(Length, PAGE_SIZE - BYTE_OFFSET(Address));
        List->Elements[List->NumberOfElements].Address = MmGetPhysicalAddress(Address);
        List->Elements[List->NumberOfElements].Length = Part;
    }
    ExecutionRoutine(DeviceObject, NULL, List, Context);
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
PutList(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PSCATTER_GATHER_LIST ScatterGather,
    _In_ BOOLEAN WriteToDevice)
{
    UNREFERENCED_PARAMETER(DmaAdapter);
    UNREFERENCED_PARAMETER(WriteToDevice);
    ExFreePoolWithTag(ScatterGather, PCT_TAG);
}

static
VOID
NTAPI
PutAdapter(
    _In_ PDMA_ADAPTER DmaAdapter)
{
    UNREFERENCED_PARAMETER(DmaAdapter);
}

static
NTSTATUS
NTAPI
TakeAdapterChannel(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ ULONG NumberOfMapRegisters,
    _In_ PDRIVER_CONTROL ExecutionRoutine,
    _In_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DmaAdapter);
    UNREFERENCED_PARAMETER(NumberOfMapRegisters);
    (VOID)ExecutionRoutine(DeviceObject, NULL, &PlainRegisters, Context);
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
PutAdapterChannel(
    _In_ PDMA_ADAPTER DmaAdapter)
{
    UNREFERENCED_PARAMETER(DmaAdapter);
}

static
VOID
NTAPI
PutMapRegisters(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PVOID MapRegisterBase,
    _In_ ULONG NumberOfMapRegisters)
{
    UNREFERENCED_PARAMETER(DmaAdapter);
    UNREFERENCED_PARAMETER(MapRegisterBase);
    UNREFERENCED_PARAMETER(NumberOfMapRegisters);
}

static
PHYSICAL_ADDRESS
NTAPI
MapPart(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PMDL Mdl,
    _In_ PVOID MapRegisterBase,
    _In_ PVOID CurrentVa,
    _Inout_ PULONG Length,
    _In_ BOOLEAN WriteToDevice)
{
    PUCHAR Address = static_cast<PUCHAR>(MmGetSystemAddressForMdlSafe(Mdl, NormalPagePriority | MdlMappingNoExecute)) +
                     (static_cast<PUCHAR>(CurrentVa) - static_cast<PUCHAR>(MmGetMdlVirtualAddress(Mdl)));

    UNREFERENCED_PARAMETER(DmaAdapter);
    UNREFERENCED_PARAMETER(MapRegisterBase);
    UNREFERENCED_PARAMETER(WriteToDevice);
    *Length = min(*Length, PAGE_SIZE - BYTE_OFFSET(Address));
    return MmGetPhysicalAddress(Address);
}

static
BOOLEAN
NTAPI
FlushBuffers(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PMDL Mdl,
    _In_ PVOID MapRegisterBase,
    _In_ PVOID CurrentVa,
    _In_ ULONG Length,
    _In_ BOOLEAN WriteToDevice)
{
    UNREFERENCED_PARAMETER(DmaAdapter);
    UNREFERENCED_PARAMETER(Mdl);
    UNREFERENCED_PARAMETER(MapRegisterBase);
    UNREFERENCED_PARAMETER(CurrentVa);
    UNREFERENCED_PARAMETER(Length);
    UNREFERENCED_PARAMETER(WriteToDevice);
    return TRUE;
}

static
ULONG
NTAPI
GetAlignment(
    _In_ PDMA_ADAPTER DmaAdapter)
{
    UNREFERENCED_PARAMETER(DmaAdapter);
    return 1;
}

static DMA_OPERATIONS PlainOperations;
static DMA_ADAPTER PlainAdapter = { 1, sizeof(DMA_ADAPTER), &PlainOperations };

class CTestChannel : public IDmaChannel, public CUnknown
{
private:
    PVOID m_Buffer;
    ULONG m_Size;

public:
    DECLARE_STD_UNKNOWN();

    CTestChannel() : CUnknown(NULL), m_Buffer(NULL), m_Size(0)
    {
    }

    ~CTestChannel()
    {
        FreeBuffer();
    }

    STDMETHODIMP_(NTSTATUS) AllocateBuffer(_In_ ULONG BufferSize, _In_opt_ PPHYSICAL_ADDRESS PhysicalAddressConstraint)
    {
        UNREFERENCED_PARAMETER(PhysicalAddressConstraint);
        m_Buffer = ExAllocatePoolWithTag(NonPagedPoolNx, BufferSize, PCT_TAG);
        m_Size = m_Buffer != NULL ? BufferSize : 0;
        return m_Buffer != NULL ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
    }

    STDMETHODIMP_(void) FreeBuffer()
    {
        if (m_Buffer != NULL)
            ExFreePoolWithTag(m_Buffer, PCT_TAG);
        m_Buffer = NULL;
    }

    STDMETHODIMP_(ULONG) TransferCount() { return m_Size; }
    STDMETHODIMP_(ULONG) MaximumBufferSize() { return 0x4000; }
    STDMETHODIMP_(ULONG) AllocatedBufferSize() { return m_Size; }
    STDMETHODIMP_(ULONG) BufferSize() { return m_Size; }
    STDMETHODIMP_(void) SetBufferSize(_In_ ULONG BufferSize) { m_Size = BufferSize; }
    STDMETHODIMP_(PVOID) SystemAddress() { return m_Buffer; }
    STDMETHODIMP_(PADAPTER_OBJECT) GetAdapterObject() { return reinterpret_cast<PADAPTER_OBJECT>(&PlainAdapter); }
    STDMETHODIMP_(void) CopyTo(_Inout_updates_bytes_(ByteCount) PVOID Destination, _In_reads_bytes_(ByteCount) PVOID Source, _In_ ULONG ByteCount)
    {
        RtlCopyMemory(Destination, Source, ByteCount);
    }
    STDMETHODIMP_(void) CopyFrom(_Inout_updates_bytes_(ByteCount) PVOID Destination, _In_reads_bytes_(ByteCount) PVOID Source, _In_ ULONG ByteCount)
    {
        RtlCopyMemory(Destination, Source, ByteCount);
    }
    IMP_PHYSICAL_ADDRESS(IDmaChannel, PhysicalAddress, ())
    {
        *Result = MmGetPhysicalAddress(m_Buffer);
        return Result;
    }
};

TEST_QUERY(CTestChannel, IDmaChannel)

/* The channel of the port, or else the one above */
static
NTSTATUS
TakeChannel(
    _In_ NTSTATUS Status,
    _Inout_ PDMACHANNEL *DmaChannel)
{
    CTestChannel *Channel;

    if (Status != STATUS_DEVICE_CONFIGURATION_ERROR)
        return Status;
    trace("There is no DMA adapter for the device\n");
    PlainOperations.Size = sizeof(PlainOperations);
    PlainOperations.PutDmaAdapter = PutAdapter;
    PlainOperations.AllocateAdapterChannel = TakeAdapterChannel;
    PlainOperations.FlushAdapterBuffers = FlushBuffers;
    PlainOperations.FreeAdapterChannel = PutAdapterChannel;
    PlainOperations.FreeMapRegisters = PutMapRegisters;
    PlainOperations.MapTransfer = MapPart;
    PlainOperations.GetDmaAlignment = GetAlignment;
    PlainOperations.GetScatterGatherList = GetList;
    PlainOperations.PutScatterGatherList = PutList;
    Channel = new(NonPagedPoolNx, PCT_TAG) CTestChannel();
    if (Channel == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Channel->AddRef();
    *DmaChannel = Channel;
    return STATUS_SUCCESS;
}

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
        SendLate(State);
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
        Status = TakeChannel(Status, DmaChannel);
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
    PDRIVER_CANCEL CancelRoutine;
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
        ok_eq_ulongptr(First.IoStatus.Information, 0);
        KavExpectNothing();

        ok_eq_hex(KavProperty(&Pin, &AudioSetId, KSPROPERTY_AUDIO_POSITION, KSPROPERTY_TYPE_GET, 0, &Position, sizeof(Position), &Returned), STATUS_SUCCESS);
        ok_eq_ulonglong(Position.PlayOffset, 12ULL);
        ok_eq_ulonglong(Position.WriteOffset, 80ULL);

        /* The device gives the last mapping back when the request is already being canceled */
        KavStream(&First, &Pin, TRUE, 1, 16);
        KavClear();
        ok_eq_hex(TakeMapping(6, &Bytes, &Address, &Flags), STATUS_SUCCESS);
        IoAcquireCancelSpinLock(&First.Irp->CancelIrql);
        First.Irp->Cancel = TRUE;
        CancelRoutine = IoSetCancelRoutine(First.Irp, NULL);
        IoReleaseCancelSpinLock(First.Irp->CancelIrql);
        if (!skip(CancelRoutine != NULL, "The request cannot be canceled\n"))
        {
            ok_eq_hex(GiveMapping(6), STATUS_SUCCESS);
            ok_bool_false(KavIsDone(&First), "Done before the cancellation");
            if (!KavIsDone(&First))
            {
                IoAcquireCancelSpinLock(&First.Irp->CancelIrql);
                CancelRoutine(IoGetCurrentIrpStackLocation(First.Irp)->DeviceObject, First.Irp);
            }
            ok_bool_true(KavIsDone(&First), "Done by the cancellation");
            ok_eq_hex(First.IoStatus.Status, STATUS_CANCELLED);
        }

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
        Late.Pin = &Pin;
        ok_eq_hex(KavSetState(&Pin, KSSTATE_STOP), STATUS_SUCCESS);
        ok(Late.Pin == NULL, "No stop\n");
        ok_eq_hex(Late.Stream.Status, STATUS_SUCCESS);
        ok_eq_hex(Late.Stream.IoStatus.Status, STATUS_SUCCESS);
        ok_bool_true(KavIsDone(&Second), "Done by the stop");
        trace("A packet that is left when the pin stops: 0x%lx, %lu\n", Second.IoStatus.Status, static_cast<ULONG>(Second.IoStatus.Information));
        KavExpect({ PctState, KSSTATE_ACQUIRE }, { PctRevoke, 0x0505 }, { PctState, KSSTATE_STOP });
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
        SendLate(State);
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
        Status = TakeChannel(Status, DmaChannel);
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
    static const struct
    {
        ULONG Position;
        BOOLEAN Done;
        UCHAR First;
    } Steps[] = { { 0, FALSE, 0x10 }, { 64, FALSE, 0x10 }, { 124, FALSE, 0x10 }, { 128, TRUE, 0x10 }, { 1920, TRUE, 0x10 }, { 0x2000, TRUE, 0x10 }, { 0x3FFC, TRUE, 0x55 }, { 0, TRUE, 0x55 } };
    KSAUDIO_POSITION Position;
    KAV_FILE Filter, Pin;
    KAV_STREAM Stream;
    PUCHAR Buffer;
    ULONG Returned, i;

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

        /* The request is done when its data has been played, and the first silence is left alone until the device has passed it */
        for (i = 0; i < RTL_NUMBER_OF(Steps); i++)
        {
            Cyclic.Position = Steps[i].Position;
            Cyclic.Port->Notify(Cyclic.Group);
            KeFlushQueuedDpcs();
            ok(KavIsDone(&Stream) == Steps[i].Done, "Position %lu: done %d\n", Steps[i].Position, KavIsDone(&Stream));
            ok(Buffer[0] == Steps[i].First, "Position %lu: the buffer begins with %02x\n", Steps[i].Position, Buffer[0]);
        }
        ok_eq_hex(Stream.IoStatus.Status, STATUS_SUCCESS);
        ok_eq_ulongptr(Stream.IoStatus.Information, 0);
        ok_eq_hex(KavProperty(&Pin, &AudioSetId, KSPROPERTY_AUDIO_POSITION, KSPROPERTY_TYPE_GET, 0, &Position, sizeof(Position), &Returned), STATUS_SUCCESS);
        ok_eq_ulonglong(Position.PlayOffset, 128ULL);
        ok_eq_ulonglong(Position.WriteOffset, 128ULL);

        /* What has not been played yet when the pin stops */
        KavStream(&Stream, &Pin, TRUE, 2, 64);
        Cyclic.Port->Notify(Cyclic.Group);
        KeFlushQueuedDpcs();
        ok_bool_false(KavIsDone(&Stream), "Done before it is played");
        ok_eq_hex(KavProperty(&Pin, &AudioSetId, KSPROPERTY_AUDIO_POSITION, KSPROPERTY_TYPE_GET, 0, &Position, sizeof(Position), &Returned), STATUS_SUCCESS);
        ok_eq_ulonglong(Position.PlayOffset, 128ULL);
        ok_eq_ulonglong(Position.WriteOffset, 256ULL);
        KavClear();
        Late.Pin = &Pin;
        ok_eq_hex(KavSetState(&Pin, KSSTATE_STOP), STATUS_SUCCESS);
        ok(Late.Pin == NULL, "No stop\n");
        ok_eq_hex(Late.Stream.Status, STATUS_INVALID_DEVICE_STATE);
        KavExpect({ PctState, KSSTATE_PAUSE }, { PctState, KSSTATE_ACQUIRE }, { PctState, KSSTATE_STOP });
        ok_bool_true(KavIsDone(&Stream), "Done by the stop");
        ok_eq_hex(Stream.IoStatus.Status, STATUS_CANCELLED);
        KavClose(&Pin);
        KavExpect({ PctStreamGone, 0 });
    }
    AdapterEnd(&Filter);
}
