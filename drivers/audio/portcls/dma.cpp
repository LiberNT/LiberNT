/*
 * PROJECT:     LiberNT Port Class Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DMA channels with the buffer that driver and device share
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "portcls.hpp"

class CDmaChannel : public IPcpDmaChannelSlave, public CUnknown
{
private:
    PDMA_ADAPTER m_Adapter;
    PDEVICE_OBJECT m_DeviceObject;
    BOOLEAN m_Master;
    ULONG m_MapRegisters;
    ULONG m_MaximumBufferSize;
    ULONG m_AllocatedSize;
    ULONG m_BufferSize;
    PVOID m_Buffer;
    PHYSICAL_ADDRESS m_PhysicalAddress;

    PMDL m_Mdl;
    PVOID m_MapRegisterBase;
    BOOLEAN m_Started;
    BOOLEAN m_WriteToDevice;
    ULONG m_TransferCount;
    ULONG m_LastCounter;

    static DRIVER_CONTROL StartTransfer;

public:
    DECLARE_STD_UNKNOWN();

    CDmaChannel(_In_opt_ PUNKNOWN OuterUnknown, _In_ PDMA_ADAPTER Adapter, _In_ PDEVICE_OBJECT DeviceObject, _In_ const DEVICE_DESCRIPTION *Description,
                _In_ ULONG MapRegisters)
        : CUnknown(OuterUnknown), m_Adapter(Adapter), m_DeviceObject(DeviceObject), m_Master(Description->Master), m_MapRegisters(MapRegisters),
          m_MaximumBufferSize(Description->MaximumLength), m_AllocatedSize(0), m_BufferSize(0), m_Buffer(NULL), m_Mdl(NULL), m_MapRegisterBase(NULL),
          m_Started(FALSE), m_WriteToDevice(FALSE), m_TransferCount(0), m_LastCounter(0)
    {
        m_PhysicalAddress.QuadPart = 0;
    }

    ~CDmaChannel()
    {
        if (m_Started)
            Stop();
        FreeBuffer();
        m_Adapter->DmaOperations->PutDmaAdapter(m_Adapter);
    }

    IMP_IDmaChannel;

    STDMETHODIMP_(NTSTATUS) Start(_In_ ULONG MapSize, _In_ BOOLEAN WriteToDevice);
    STDMETHODIMP_(NTSTATUS) Stop(VOID);
    STDMETHODIMP_(ULONG) ReadCounter(VOID);
    STDMETHODIMP_(NTSTATUS) WaitForTC(_In_ ULONG Timeout);
};

STDMETHODIMP_(NTSTATUS)
CDmaChannel::NonDelegatingQueryInterface(
    _In_ REFIID InterfaceId,
    _COM_Outptr_ PVOID *Interface)
{
    if (!m_Master && IsEqualGUIDAligned(InterfaceId, PcpSlaveInterface))
        return PcpQueryInterface<IPcpDmaChannelSlave>(this, PcpSlaveInterface, InterfaceId, Interface);
    return PcpQueryInterface<IDmaChannel>(this, IID_IDmaChannel, InterfaceId, Interface);
}

/* The bits outside the constraint have to be the same from the first to the last byte; a larger buffer always has such a part */
STDMETHODIMP_(NTSTATUS)
CDmaChannel::AllocateBuffer(
    _In_ ULONG BufferSize,
    _In_opt_ PPHYSICAL_ADDRESS PhysicalAddressConstraint)
{
    PHYSICAL_ADDRESS Address;
    PVOID Buffer;

    PAGED_CODE();
    if (m_Buffer != NULL)
        return STATUS_UNSUCCESSFUL;
    if (BufferSize == 0 || BufferSize > m_MaximumBufferSize)
        return STATUS_INVALID_PARAMETER;
    BufferSize = static_cast<ULONG>(ROUND_TO_PAGES(BufferSize));
    Buffer = m_Adapter->DmaOperations->AllocateCommonBuffer(m_Adapter, BufferSize, &Address, FALSE);
    if (Buffer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    if (PhysicalAddressConstraint != NULL && ((Address.QuadPart ^ (Address.QuadPart + BufferSize - 1)) & ~PhysicalAddressConstraint->QuadPart) != 0)
    {
        m_Adapter->DmaOperations->FreeCommonBuffer(m_Adapter, BufferSize, Address, Buffer, FALSE);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    m_Buffer = Buffer;
    m_PhysicalAddress = Address;
    m_AllocatedSize = m_BufferSize = BufferSize;
    return STATUS_SUCCESS;
}

STDMETHODIMP_(void)
CDmaChannel::FreeBuffer()
{
    PAGED_CODE();
    ASSERT(!m_Started);
    if (m_Buffer == NULL)
        return;
    m_Adapter->DmaOperations->FreeCommonBuffer(m_Adapter, m_AllocatedSize, m_PhysicalAddress, m_Buffer, FALSE);
    m_Buffer = NULL;
    m_AllocatedSize = m_BufferSize = 0;
}

STDMETHODIMP_(ULONG)
CDmaChannel::TransferCount()
{
    return m_TransferCount;
}

STDMETHODIMP_(ULONG)
CDmaChannel::MaximumBufferSize()
{
    return m_MaximumBufferSize;
}

STDMETHODIMP_(ULONG)
CDmaChannel::AllocatedBufferSize()
{
    return m_AllocatedSize;
}

STDMETHODIMP_(ULONG)
CDmaChannel::BufferSize()
{
    return m_BufferSize;
}

STDMETHODIMP_(void)
CDmaChannel::SetBufferSize(
    _In_ ULONG BufferSize)
{
    ASSERT(BufferSize <= m_AllocatedSize);
    m_BufferSize = BufferSize;
}

STDMETHODIMP_(PVOID)
CDmaChannel::SystemAddress()
{
    return m_Buffer;
}

#ifdef _MSC_VER
STDMETHODIMP_(PHYSICAL_ADDRESS)
CDmaChannel::PhysicalAddress()
{
    return m_PhysicalAddress;
}
#else
STDMETHODIMP_(PHYSICAL_ADDRESS *)
CDmaChannel::PhysicalAddress(
    _Out_ PHYSICAL_ADDRESS *Result)
{
    *Result = m_PhysicalAddress;
    return Result;
}
#endif

STDMETHODIMP_(PADAPTER_OBJECT)
CDmaChannel::GetAdapterObject()
{
    return reinterpret_cast<PADAPTER_OBJECT>(m_Adapter);
}

STDMETHODIMP_(void)
CDmaChannel::CopyTo(
    _In_ PVOID Destination,
    _In_ PVOID Source,
    _In_ ULONG ByteCount)
{
    RtlCopyMemory(Destination, Source, ByteCount);
}

STDMETHODIMP_(void)
CDmaChannel::CopyFrom(
    _In_ PVOID Destination,
    _In_ PVOID Source,
    _In_ ULONG ByteCount)
{
    RtlCopyMemory(Destination, Source, ByteCount);
}

IO_ALLOCATION_ACTION
NTAPI
CDmaChannel::StartTransfer(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PVOID MapRegisterBase,
    _In_ PVOID Context)
{
    CDmaChannel *Channel = static_cast<CDmaChannel *>(Context);
    ULONG Length = Channel->m_TransferCount;

    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);

    Channel->m_MapRegisterBase = MapRegisterBase;
    Channel->m_Adapter->DmaOperations->MapTransfer(Channel->m_Adapter, Channel->m_Mdl, MapRegisterBase, MmGetMdlVirtualAddress(Channel->m_Mdl), &Length,
                                                   Channel->m_WriteToDevice);
    return KeepObject;
}

STDMETHODIMP_(NTSTATUS)
CDmaChannel::Start(
    _In_ ULONG MapSize,
    _In_ BOOLEAN WriteToDevice)
{
    NTSTATUS Status;
    KIRQL OldIrql;

    ASSERT(!m_Master);
    if (m_Started || m_Buffer == NULL || MapSize > m_AllocatedSize)
        return STATUS_UNSUCCESSFUL;
    m_Mdl = IoAllocateMdl(m_Buffer, MapSize, FALSE, FALSE, NULL);
    if (m_Mdl == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    MmBuildMdlForNonPagedPool(m_Mdl);
    m_WriteToDevice = WriteToDevice;
    m_TransferCount = m_LastCounter = MapSize;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    Status = m_Adapter->DmaOperations->AllocateAdapterChannel(m_Adapter, m_DeviceObject, m_MapRegisters, StartTransfer, this);
    KeLowerIrql(OldIrql);
    if (!NT_SUCCESS(Status))
    {
        IoFreeMdl(m_Mdl);
        m_Mdl = NULL;
        m_TransferCount = 0;
        return Status;
    }
    m_Started = TRUE;
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS)
CDmaChannel::Stop()
{
    KIRQL OldIrql;

    if (!m_Started)
        return STATUS_SUCCESS;
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    m_Adapter->DmaOperations->FlushAdapterBuffers(m_Adapter, m_Mdl, m_MapRegisterBase, MmGetMdlVirtualAddress(m_Mdl), m_TransferCount, m_WriteToDevice);
    m_Adapter->DmaOperations->FreeAdapterChannel(m_Adapter);
    KeLowerIrql(OldIrql);
    IoFreeMdl(m_Mdl);
    m_Mdl = NULL;
    m_MapRegisterBase = NULL;
    m_TransferCount = 0;
    m_Started = FALSE;
    return STATUS_SUCCESS;
}

/* The bytes that the controller still has to move before it begins again */
STDMETHODIMP_(ULONG)
CDmaChannel::ReadCounter()
{
    ASSERT(!m_Master);
    if (!m_Started)
        return 0;
    m_LastCounter = m_Adapter->DmaOperations->ReadDmaCounter(m_Adapter);
    return m_LastCounter;
}

STDMETHODIMP_(NTSTATUS)
CDmaChannel::WaitForTC(
    _In_ ULONG Timeout)
{
    ULONG Waits;

    for (Waits = Timeout / 10; ReadCounter() != 0; Waits--)
    {
        if (Waits == 0)
            return STATUS_UNSUCCESSFUL;
        KeStallExecutionProcessor(10);
    }
    return STATUS_SUCCESS;
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcNewDmaChannel(
    _Out_ PDMACHANNEL *OutDmaChannel,
    _In_opt_ PUNKNOWN OuterUnknown,
    _In_ POOL_TYPE PoolType,
    _In_ PDEVICE_DESCRIPTION DeviceDescription,
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PDEVICE_OBJECT Pdo;
    PDMA_ADAPTER Adapter;
    CDmaChannel *Object;
    ULONG MapRegisters;
    NTSTATUS Status;

    PAGED_CODE();
    *OutDmaChannel = NULL;
    Status = PcGetPhysicalDeviceObject(DeviceObject, &Pdo);
    if (!NT_SUCCESS(Status))
        return Status;
    Adapter = IoGetDmaAdapter(Pdo, DeviceDescription, &MapRegisters);
    if (Adapter == NULL)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    Object = new(PoolType, PCP_TAG) CDmaChannel(OuterUnknown, Adapter, DeviceObject, DeviceDescription, MapRegisters);
    if (Object == NULL)
        Adapter->DmaOperations->PutDmaAdapter(Adapter);
    return PcpReturnNew<CDmaChannel, IDmaChannel>(Object, STATUS_SUCCESS, OutDmaChannel);
}

VOID
PcpDescribeMaster(
    _Out_ PDEVICE_DESCRIPTION Description,
    _In_ BOOLEAN ScatterGather,
    _In_ BOOLEAN Dma32BitAddresses,
    _In_ BOOLEAN Dma64BitAddresses,
    _In_ BOOLEAN IgnoreCount,
    _In_ DMA_WIDTH DmaWidth,
    _In_ DMA_SPEED DmaSpeed,
    _In_ ULONG MaximumLength,
    _In_ ULONG DmaPort)
{
    RtlZeroMemory(Description, sizeof(*Description));
    Description->Version = DEVICE_DESCRIPTION_VERSION;
    Description->Master = TRUE;
    Description->ScatterGather = ScatterGather;
    Description->Dma32BitAddresses = Dma32BitAddresses;
    Description->Dma64BitAddresses = Dma64BitAddresses;
    Description->IgnoreCount = IgnoreCount;
    Description->InterfaceType = PCIBus;
    Description->DmaWidth = DmaWidth;
    Description->DmaSpeed = DmaSpeed;
    Description->MaximumLength = MaximumLength;
    Description->DmaPort = DmaPort;
}

/* The width of the channel follows from its number: the upper ones of the two controllers move words */
NTSTATUS
PcpDescribeSlave(
    _Out_ PDEVICE_DESCRIPTION Description,
    _In_opt_ PRESOURCELIST ResourceList,
    _In_ ULONG DmaIndex,
    _In_ ULONG MaximumLength,
    _In_ BOOLEAN DemandMode,
    _In_ DMA_SPEED DmaSpeed)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Resource;

    RtlZeroMemory(Description, sizeof(*Description));
    if (ResourceList == NULL)
        return STATUS_INVALID_PARAMETER;
    Resource = ResourceList->FindTranslatedDma(DmaIndex);
    if (Resource == NULL)
        return STATUS_INVALID_PARAMETER;
    Description->Version = DEVICE_DESCRIPTION_VERSION;
    Description->DemandMode = DemandMode;
    Description->AutoInitialize = TRUE;
    Description->DmaChannel = Resource->u.Dma.Channel;
    Description->InterfaceType = Isa;
    Description->DmaWidth = Resource->u.Dma.Channel >= 4 ? Width16Bits : Width8Bits;
    Description->DmaSpeed = DmaSpeed;
    Description->MaximumLength = MaximumLength;
    Description->DmaPort = Resource->u.Dma.Port;
    return STATUS_SUCCESS;
}
