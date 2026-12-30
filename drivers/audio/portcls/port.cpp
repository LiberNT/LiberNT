/*
 * PROJECT:     LiberNT Port Class Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The part of a port driver that does not depend on its kind
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "port.hpp"

static DRIVER_DISPATCH PcpControl;
static DRIVER_DISPATCH PcpCloseFilter;
static DRIVER_DISPATCH PcpClosePin;

static const KSDISPATCH_TABLE PcpFilterDispatch =
{
    PcpControl, KsDispatchInvalidDeviceRequest, KsDispatchInvalidDeviceRequest, KsDispatchInvalidDeviceRequest, PcpCloseFilter,
    KsDispatchQuerySecurity, KsDispatchSetSecurity,
    KsDispatchFastIoDeviceControlFailure, KsDispatchFastReadFailure, KsDispatchFastWriteFailure
};

static const KSDISPATCH_TABLE PcpPinDispatch =
{
    PcpControl, KsDispatchInvalidDeviceRequest, KsDispatchInvalidDeviceRequest, KsDispatchInvalidDeviceRequest, PcpClosePin,
    KsDispatchQuerySecurity, KsDispatchSetSecurity,
    KsDispatchFastIoDeviceControlFailure, KsDispatchFastReadFailure, KsDispatchFastWriteFailure
};

/* The client of a wave pin decides whether it sends buffers or shares one with the device */
static const KSPIN_INTERFACE PcpStreamInterface = DEFINE_KSPIN_INTERFACE_ITEM(KSINTERFACESETID_Standard, KSINTERFACE_STANDARD_STREAMING);
static const KSPIN_INTERFACE PcpLoopedInterface = DEFINE_KSPIN_INTERFACE_ITEM(KSINTERFACESETID_Standard, KSINTERFACE_STANDARD_LOOPED_STREAMING);

static const KSPIN_MEDIUM PcpMediums[] =
{
    DEFINE_KSPIN_MEDIUM_ITEM(KSMEDIUMSETID_Standard, KSMEDIUM_TYPE_ANYINSTANCE)
};

CPortBase::CPortBase(
    _In_opt_ PUNKNOWN OuterUnknown)
    : CUnknown(OuterUnknown), m_Descriptor(NULL), m_Pins(NULL), m_GlobalInstances(NULL), m_NodeTypes(NULL), m_PinAutomation(NULL),
      m_NodeAutomation(NULL), m_Stopped(FALSE), m_Suspended(FALSE), m_DeviceObject(NULL)
{
    ExInitializeFastMutex(&m_Mutex);
    InitializeListHead(&m_OpenPins);
    InitializeListHead(&m_Events);
    KeInitializeSpinLock(&m_EventsLock);
    KeInitializeDpc(&m_SignalDpc, SendSignals, this);
    RtlZeroMemory(&m_Topology, sizeof(m_Topology));
    RtlZeroMemory(&m_FilterAutomation, sizeof(m_FilterAutomation));
    RtlZeroMemory(m_Signals, sizeof(m_Signals));
}

CPortBase::~CPortBase()
{
    ULONG i;

    PAGED_CODE();
    ASSERT(IsListEmpty(&m_OpenPins));
    ASSERT(IsListEmpty(&m_Events));
    KeRemoveQueueDpc(&m_SignalDpc);
    KeFlushQueuedDpcs();
    PcpFreeAutomation(&m_FilterAutomation);
    for (i = 0; m_PinAutomation != NULL && i < m_Descriptor->PinCount; i++)
        PcpFreeAutomation(&m_PinAutomation[i]);
    for (i = 0; m_NodeAutomation != NULL && i < m_Descriptor->NodeCount; i++)
        PcpFreeAutomation(&m_NodeAutomation[i]);
    if (m_Pins != NULL)
        ExFreePoolWithTag(m_Pins, PCP_TAG);
}

static
const PCPIN_DESCRIPTOR *
PcpPin(
    _In_ const PCFILTER_DESCRIPTOR *Descriptor,
    _In_ ULONG PinId)
{
    ASSERT(PinId < Descriptor->PinCount);
    return reinterpret_cast<const PCPIN_DESCRIPTOR *>(reinterpret_cast<const UCHAR *>(Descriptor->Pins) + static_cast<SIZE_T>(PinId) * Descriptor->PinSize);
}

static
const PCNODE_DESCRIPTOR *
PcpNode(
    _In_ const PCFILTER_DESCRIPTOR *Descriptor,
    _In_ ULONG NodeId)
{
    ASSERT(NodeId < Descriptor->NodeCount);
    return reinterpret_cast<const PCNODE_DESCRIPTOR *>(reinterpret_cast<const UCHAR *>(Descriptor->Nodes) + static_cast<SIZE_T>(NodeId) * Descriptor->NodeSize);
}

C_ASSERT(sizeof(KSTOPOLOGY_CONNECTION) == sizeof(PCCONNECTION_DESCRIPTOR));
C_ASSERT(FIELD_OFFSET(KSTOPOLOGY_CONNECTION, ToNodePin) == FIELD_OFFSET(PCCONNECTION_DESCRIPTOR, ToNodePin));

/* One block holds everything that depends on the number of pins and nodes */
NTSTATUS
CPortBase::BuildTables()
{
    ULONG Pins = m_Descriptor->PinCount, Nodes = m_Descriptor->NodeCount, i;
    static const PCP_PROPERTY_SETS Nothing = { 0, NULL };
    PCP_PROPERTY_SETS PinSets;
    NTSTATUS Status;
    PUCHAR Memory;
    SIZE_T Size;

    PAGED_CODE();
    Size = Pins * (sizeof(KSPIN_DESCRIPTOR) + sizeof(PCP_AUTOMATION) + sizeof(ULONG)) + Nodes * (sizeof(PCP_AUTOMATION) + 2 * sizeof(GUID)) + sizeof(ULONGLONG);
    Memory = static_cast<PUCHAR>(ExAllocatePoolWithTag(NonPagedPoolNx, Size, PCP_TAG));
    if (Memory == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Memory, Size);
    m_Pins = reinterpret_cast<KSPIN_DESCRIPTOR *>(Memory);
    m_PinAutomation = reinterpret_cast<PPCP_AUTOMATION>(m_Pins + Pins);
    m_NodeAutomation = m_PinAutomation + Pins;
    m_NodeTypes = reinterpret_cast<PGUID>(m_NodeAutomation + Nodes);
    m_GlobalInstances = reinterpret_cast<PULONG>(m_NodeTypes + 2 * static_cast<SIZE_T>(Nodes));

    for (i = 0; i < Pins; i++)
    {
        m_Pins[i] = PcpPin(m_Descriptor, i)->KsPinDescriptor;
        m_Pins[i].InterfacesCount = 1;
        m_Pins[i].Interfaces = HasSharedBuffer() && (m_Pins[i].Communication == KSPIN_COMMUNICATION_SINK || m_Pins[i].Communication == KSPIN_COMMUNICATION_BOTH)
                                   ? &PcpLoopedInterface : &PcpStreamInterface;
        if (m_Pins[i].MediumsCount == 0)
        {
            m_Pins[i].MediumsCount = RTL_NUMBER_OF(PcpMediums);
            m_Pins[i].Mediums = PcpMediums;
        }
    }
    for (i = 0; i < Nodes; i++)
    {
        m_NodeTypes[i] = PcpNode(m_Descriptor, i)->Type != NULL ? *PcpNode(m_Descriptor, i)->Type : GUID_NULL;
        m_NodeTypes[Nodes + i] = PcpNode(m_Descriptor, i)->Name != NULL ? *PcpNode(m_Descriptor, i)->Name : m_NodeTypes[i];
    }
    m_Topology.Categories = GetCategories(&m_Topology.CategoriesCount);
    m_Topology.TopologyNodesCount = Nodes;
    m_Topology.TopologyNodes = m_NodeTypes;
    m_Topology.TopologyNodesNames = m_NodeTypes + Nodes;
    m_Topology.TopologyConnectionsCount = m_Descriptor->ConnectionCount;
    m_Topology.TopologyConnections = reinterpret_cast<const KSTOPOLOGY_CONNECTION *>(m_Descriptor->Connections);

    GetPinSets(&PinSets);
    Status = PcpBuildAutomation(&PcpFilterSets, m_Descriptor->AutomationTable, &m_FilterAutomation);
    for (i = 0; i < Pins && NT_SUCCESS(Status); i++)
        Status = PcpBuildAutomation(&PinSets, PcpPin(m_Descriptor, i)->AutomationTable, &m_PinAutomation[i]);
    for (i = 0; i < Nodes && NT_SUCCESS(Status); i++)
        Status = PcpBuildAutomation(&Nothing, PcpNode(m_Descriptor, i)->AutomationTable, &m_NodeAutomation[i]);
    return Status;
}

NTSTATUS
CPortBase::FinishInit(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PUNKNOWN UnknownMiniport,
    _In_ PMINIPORT Miniport)
{
    PPCFILTER_DESCRIPTOR Descriptor = NULL;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(m_Descriptor == NULL);
    Status = Miniport->GetDescription(&Descriptor);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Descriptor == NULL || (Descriptor->PinCount != 0 && Descriptor->PinSize < sizeof(PCPIN_DESCRIPTOR)) ||
        (Descriptor->NodeCount != 0 && Descriptor->NodeSize < sizeof(PCNODE_DESCRIPTOR)))
    {
        return STATUS_INVALID_PARAMETER;
    }
    m_DeviceObject = DeviceObject;
    m_MiniportUnknown.Set(UnknownMiniport);
    m_Miniport.Set(Miniport);
    m_Descriptor = Descriptor;
    if (!NT_SUCCESS(m_PinCount.Query(UnknownMiniport, IID_IPinCount)))
        (VOID)m_PinCount.Detach();
    if (!NT_SUCCESS(m_PinName.Query(UnknownMiniport, IID_IPinName)))
        (VOID)m_PinName.Detach();
    if (!NT_SUCCESS(m_PowerNotify.Query(UnknownMiniport, IID_IPowerNotify)))
        (VOID)m_PowerNotify.Detach();
    return BuildTables();
}

NTSTATUS
CPortBase::QueryBase(
    _In_ REFIID InterfaceId,
    _COM_Outptr_ PVOID *Interface)
{
    *Interface = NULL;
    if (IsEqualGUIDAligned(InterfaceId, IID_IPcpPort))
        *Interface = static_cast<IPcpPort *>(this);
    else if (IsEqualGUIDAligned(InterfaceId, IID_IPortEvents))
        *Interface = static_cast<IPortEvents *>(this);
    else if (IsEqualGUIDAligned(InterfaceId, IID_IDrmPort) || IsEqualGUIDAligned(InterfaceId, IID_IDrmPort2))
        *Interface = static_cast<IDrmPort2 *>(this);
    else if (IsEqualGUIDAligned(InterfaceId, IID_IPortClsVersion))
        *Interface = static_cast<IPortClsVersion *>(this);
    else if (IsEqualGUIDAligned(InterfaceId, IID_IUnregisterSubdevice))
        *Interface = static_cast<IUnregisterSubdevice *>(this);
    else if (IsEqualGUIDAligned(InterfaceId, IID_IUnregisterPhysicalConnection))
        *Interface = static_cast<IUnregisterPhysicalConnection *>(this);
    else if (IsEqualGUIDAligned(InterfaceId, IID_IPortClsPower))
        *Interface = static_cast<IPortClsPower *>(this);
    else if (!HasSharedBuffer())
        return CUnknown::NonDelegatingQueryInterface(InterfaceId, Interface);
    else if (IsEqualGUIDAligned(InterfaceId, IID_IPortClsPnp))
        *Interface = static_cast<IPortClsPnp *>(this);
    else if (IsEqualGUIDAligned(InterfaceId, IID_IPortClsStreamResourceManager) || IsEqualGUIDAligned(InterfaceId, IID_IPortClsStreamResourceManager2))
        *Interface = static_cast<IPortClsStreamResourceManager2 *>(this);
    else if (IsEqualGUIDAligned(InterfaceId, IID_IPortClsRuntimePower))
        *Interface = static_cast<IPortClsRuntimePower *>(this);
    else if (IsEqualGUIDAligned(InterfaceId, IID_IPortClsEtwHelper))
        *Interface = static_cast<IPortClsEtwHelper *>(this);
    if (*Interface == NULL)
        return CUnknown::NonDelegatingQueryInterface(InterfaceId, Interface);
    static_cast<IPcpPort *>(this)->AddRef();
    return STATUS_SUCCESS;
}

/* Only the port driver knows the interface key: it is the one of the first interface of the subdevice */
NTSTATUS
CPortBase::OpenKey(
    _Out_ PREGISTRYKEY *OutRegistryKey,
    _In_opt_ PUNKNOWN OuterUnknown,
    _In_ ULONG RegistryKeyType,
    _In_ ACCESS_MASK DesiredAccess,
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ ULONG CreateOptions,
    _Out_opt_ PULONG Disposition)
{
    PPCP_SUBDEVICE Subdevice;
    NTSTATUS Status = STATUS_UNSUCCESSFUL;
    PLIST_ENTRY Current;
    PPCP_DEVICE Device;
    HANDLE Key;

    PAGED_CODE();
    if (RegistryKeyType != DeviceInterfaceRegistryKey)
        return PcNewRegistryKey(OutRegistryKey, OuterUnknown, RegistryKeyType, DesiredAccess, m_DeviceObject, NULL, ObjectAttributes, CreateOptions,
                                Disposition);
    *OutRegistryKey = NULL;
    if (m_DeviceObject == NULL)
        return STATUS_DEVICE_NOT_READY;
    Device = PcpDevice(m_DeviceObject);
    PcpAcquireDevice(Device);
    for (Current = Device->Subdevices.Flink; Current != &Device->Subdevices; Current = Current->Flink)
    {
        Subdevice = CONTAINING_RECORD(Current, PCP_SUBDEVICE, ListEntry);
        if (Subdevice->Port != static_cast<IPcpPort *>(this) || IsListEmpty(&Subdevice->Interfaces))
            continue;
        Status = IoOpenDeviceInterfaceRegistryKey(&CONTAINING_RECORD(Subdevice->Interfaces.Flink, PCP_INTERFACE, ListEntry)->Link, DesiredAccess, &Key);
        break;
    }
    PcpReleaseDevice(Device);
    return NT_SUCCESS(Status) ? PcpWrapRegistryKey(OutRegistryKey, OuterUnknown, Key) : Status;
}

/* Every filter is an audio filter first */
STDMETHODIMP_(const GUID *)
CPortBase::GetCategories(
    _Out_ PULONG Count)
{
    static const GUID WaveCategories[] = { { STATICGUIDOF(KSCATEGORY_AUDIO) }, { STATICGUIDOF(KSCATEGORY_RENDER) }, { STATICGUIDOF(KSCATEGORY_CAPTURE) } };
    static const GUID RealTimeCategories[] =
    {
        { STATICGUIDOF(KSCATEGORY_AUDIO) }, { STATICGUIDOF(KSCATEGORY_RENDER) }, { STATICGUIDOF(KSCATEGORY_CAPTURE) }, { STATIC_KSCATEGORY_REALTIME }
    };
    static const GUID TopologyCategories[] = { { STATICGUIDOF(KSCATEGORY_AUDIO) }, { STATICGUIDOF(KSCATEGORY_TOPOLOGY) } };

    if (m_Descriptor->CategoryCount != 0 && m_Descriptor->Categories != NULL)
    {
        *Count = m_Descriptor->CategoryCount;
        return m_Descriptor->Categories;
    }
    if (IsTopologyPort())
    {
        *Count = RTL_NUMBER_OF(TopologyCategories);
        return TopologyCategories;
    }
    *Count = IsRealTimePort() ? RTL_NUMBER_OF(RealTimeCategories) : RTL_NUMBER_OF(WaveCategories);
    return IsRealTimePort() ? RealTimeCategories : WaveCategories;
}

STDMETHODIMP_(const PCFILTER_DESCRIPTOR *)
CPortBase::GetFilterDescriptor()
{
    return m_Descriptor;
}

STDMETHODIMP_(NTSTATUS)
CPortBase::CreateFilter(
    _In_ PIRP Irp)
{
    PPCP_FILTER Filter;
    NTSTATUS Status;
    SIZE_T Size;

    PAGED_CODE();
    if (m_Stopped)
        return STATUS_DEVICE_NOT_READY;
    Size = FIELD_OFFSET(PCP_FILTER, Instances) + max(m_Descriptor->PinCount, 1) * sizeof(ULONG);
    Filter = static_cast<PPCP_FILTER>(ExAllocatePoolWithTag(NonPagedPoolNx, Size, PCP_TAG));
    if (Filter == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Filter, Size);
    Filter->File.Port = this;
    Filter->File.Filter = Filter;
    Filter->CreateItem.Create = CreatePin;
    Filter->CreateItem.Context = Filter;
    RtlInitUnicodeString(&Filter->CreateItem.ObjectClass, KSSTRING_Pin);
    Status = KsAllocateObjectHeader(&Filter->File.Header, 1, &Filter->CreateItem, Irp, &PcpFilterDispatch);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Filter, PCP_TAG);
        return Status;
    }
    static_cast<IPcpPort *>(this)->AddRef();
    IoGetCurrentIrpStackLocation(Irp)->FileObject->FsContext = &Filter->File;
    return STATUS_SUCCESS;
}

VOID
CPortBase::CloseFilter(
    _In_ PPCP_FILTER Filter)
{
    PAGED_CODE();
    KsFreeObjectHeader(Filter->File.Header);
    ExFreePoolWithTag(Filter, PCP_TAG);
    static_cast<IPcpPort *>(this)->Release();
}

VOID
CPortBase::FreeEvents(
    _In_ PFILE_OBJECT FileObject)
{
    KsFreeEventList(FileObject, &m_Events, KSEVENTS_SPINLOCK, &m_EventsLock);
}

static
NTSTATUS
NTAPI
PcpCloseFilter(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PFILE_OBJECT FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    PPCP_FILE File = PcpFile(Irp);

    PAGED_CODE();
    UNREFERENCED_PARAMETER(DeviceObject);
    File->Port->FreeEvents(FileObject);
    FileObject->FsContext = NULL;
    File->Port->CloseFilter(File->Filter);
    return PcpCompleteIrp(Irp, STATUS_SUCCESS);
}

static
NTSTATUS
NTAPI
PcpClosePin(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PFILE_OBJECT FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    PPCP_FILE File = PcpFile(Irp);

    PAGED_CODE();
    UNREFERENCED_PARAMETER(DeviceObject);
    File->Port->FreeEvents(FileObject);
    File->Port->ClosePin(File->Pin);
    FileObject->FsContext = NULL;
    return PcpCompleteIrp(Irp, STATUS_SUCCESS);
}

/* Necessary, current and possible instances of the filter, then current and possible ones of the driver */
VOID
CPortBase::GetCounts(
    _In_opt_ PPCP_FILTER Filter,
    _In_ ULONG PinId,
    _Out_writes_(5) PULONG Counts)
{
    const PCPIN_DESCRIPTOR *Pin = PcpPin(m_Descriptor, PinId);

    Counts[0] = Pin->MinFilterInstanceCount;
    Counts[1] = Filter != NULL ? Filter->Instances[PinId] : 0;
    Counts[2] = Pin->MaxFilterInstanceCount;
    Counts[3] = m_GlobalInstances[PinId];
    Counts[4] = Pin->MaxGlobalInstanceCount;
    if (m_PinCount)
        m_PinCount->PinCount(PinId, &Counts[0], &Counts[1], &Counts[2], &Counts[3], &Counts[4]);
}

NTSTATUS
CPortBase::ConnectPin(
    _In_ PPCP_FILTER Filter,
    _In_ PIRP Irp)
{
    PFILE_OBJECT FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    ULONG Counts[5], PinId;
    PKSPIN_CONNECT Connect;
    PKSDATAFORMAT Format;
    CPin *Pin = NULL;
    NTSTATUS Status;

    PAGED_CODE();
    Status = KsValidateConnectRequest(Irp, m_Descriptor->PinCount, m_Pins, &Connect);
    if (!NT_SUCCESS(Status))
        return Status;
    PinId = Connect->PinId;
    Format = reinterpret_cast<PKSDATAFORMAT>(Connect + 1);

    PcpLock(&m_Mutex);
    GetCounts(Filter, PinId, Counts);
    if (m_Stopped)
        Status = STATUS_DEVICE_NOT_READY;
    else if (Counts[1] >= Counts[2] || Counts[3] >= Counts[4])
        Status = STATUS_INSUFFICIENT_RESOURCES;
    if (NT_SUCCESS(Status))
    {
        Filter->Instances[PinId]++;
        m_GlobalInstances[PinId]++;
    }
    PcpUnlock(&m_Mutex);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = NewPin(PinId, Format, &Pin);
    if (NT_SUCCESS(Status))
        Status = PcpCopyFormat(Format, Format->FormatSize, &Pin->m_Format);
    if (NT_SUCCESS(Status))
        Status = KsAllocateObjectHeader(&Pin->m_File.Header, 0, NULL, Irp, &PcpPinDispatch);
    if (!NT_SUCCESS(Status))
    {
        if (Pin != NULL)
            delete Pin;
        PcpLock(&m_Mutex);
        Filter->Instances[PinId]--;
        m_GlobalInstances[PinId]--;
        PcpUnlock(&m_Mutex);
        return Status;
    }
    Pin->m_File.Port = this;
    Pin->m_File.Filter = Filter;
    Pin->m_File.Pin = Pin;
    ObReferenceObject(FileObject->RelatedFileObject);
    Pin->m_FilterFile = FileObject->RelatedFileObject;
    FileObject->FsContext = &Pin->m_File;
    PcpLock(&m_Mutex);
    InsertTailList(&m_OpenPins, &Pin->m_ListEntry);
    PcpUnlock(&m_Mutex);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
CPortBase::CreatePin(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PPCP_FILTER Filter = static_cast<PPCP_FILTER>(KSCREATE_ITEM_IRP_STORAGE(Irp)->Context);

    UNREFERENCED_PARAMETER(DeviceObject);
    return PcpCompleteIrp(Irp, Filter->File.Port->ConnectPin(Filter, Irp));
}

/* The file object of the filter is let go last: it can be the only thing that keeps the port */
VOID
CPortBase::ClosePin(
    _In_ CPin *Pin)
{
    PFILE_OBJECT FilterFile = Pin->m_FilterFile;
    PPCP_FILTER Filter = Pin->m_File.Filter;
    ULONG PinId = Pin->m_PinId;

    PAGED_CODE();
    PcpLock(&m_Mutex);
    RemoveEntryList(&Pin->m_ListEntry);
    PcpUnlock(&m_Mutex);
    Pin->SetState(KSSTATE_STOP);
    Pin->Flush();
    KsFreeObjectHeader(Pin->m_File.Header);
    delete Pin;

    PcpLock(&m_Mutex);
    ASSERT(Filter->Instances[PinId] != 0);
    ASSERT(m_GlobalInstances[PinId] != 0);
    Filter->Instances[PinId]--;
    m_GlobalInstances[PinId]--;
    PcpUnlock(&m_Mutex);
    ObDereferenceObject(FilterFile);
}

/* The node a request names decides which table is searched; ks.sys captures the request again */
static
NTSTATUS
PcpPeekNode(
    _In_ PIRP Irp,
    _Out_ PULONG NodeId)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    const KSP_NODE *Request = static_cast<const KSP_NODE *>(IoStack->Parameters.DeviceIoControl.Type3InputBuffer);
    ULONG Length = IoStack->Parameters.DeviceIoControl.InputBufferLength;
    NTSTATUS Status = STATUS_SUCCESS;

    *NodeId = MAXULONG;
    if (Length < sizeof(KSPROPERTY))
        return STATUS_SUCCESS;
    _SEH2_TRY
    {
        if (Irp->RequestorMode != KernelMode)
            ProbeForRead(const_cast<KSP_NODE *>(Request), Length, sizeof(ULONG));
        if ((Request->Property.Flags & KSPROPERTY_TYPE_TOPOLOGY) != 0)
        {
            if (Length < sizeof(*Request))
                Status = STATUS_INVALID_BUFFER_SIZE;
            else
                *NodeId = Request->NodeId;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

NTSTATUS
CPortBase::DispatchControl(
    _In_ PIRP Irp)
{
    ULONG ControlCode = IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.IoControlCode, NodeId;
    const PCP_AUTOMATION *Automation;
    PPCP_FILE File = PcpFile(Irp);
    NTSTATUS Status;

    if (ControlCode == IOCTL_KS_DISABLE_EVENT)
        return KsDisableEvent(Irp, &m_Events, KSEVENTS_SPINLOCK, &m_EventsLock);
    Status = PcpPeekNode(Irp, &NodeId);
    if (!NT_SUCCESS(Status))
        return Status;
    if (NodeId != MAXULONG && NodeId >= m_Descriptor->NodeCount)
        return STATUS_INVALID_PARAMETER;
    if (NodeId != MAXULONG)
        Automation = &m_NodeAutomation[NodeId];
    else
        Automation = File->Pin != NULL ? &m_PinAutomation[File->Pin->PinId()] : &m_FilterAutomation;
    if (ControlCode == IOCTL_KS_PROPERTY)
        return KsPropertyHandlerWithAllocator(Irp, Automation->PropertySetsCount, Automation->PropertySets, NULL, sizeof(PCP_PROPERTY_ITEM));
    ASSERT(ControlCode == IOCTL_KS_ENABLE_EVENT);
    return KsEnableEventWithAllocator(Irp, Automation->EventSetsCount, Automation->EventSets, &m_Events, KSEVENTS_SPINLOCK, &m_EventsLock, NULL,
                                      sizeof(PCP_EVENT_ITEM));
}

static
NTSTATUS
NTAPI
PcpControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    ULONG ControlCode = IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.IoControlCode;
    PPCP_FILE File = PcpFile(Irp);
    KSRESET Reset;
    NTSTATUS Status;

    Irp->IoStatus.Information = 0;
    switch (ControlCode)
    {
        case IOCTL_KS_PROPERTY:
        case IOCTL_KS_ENABLE_EVENT:
        case IOCTL_KS_DISABLE_EVENT:
            Status = File->Port->DispatchControl(Irp);
            break;

        case IOCTL_KS_READ_STREAM:
        case IOCTL_KS_WRITE_STREAM:
            if (File->Pin == NULL || File->Pin->IsCapture() != (ControlCode == IOCTL_KS_READ_STREAM))
                Status = STATUS_INVALID_DEVICE_REQUEST;
            else
                Status = File->Pin->Stream(Irp);
            break;

        case IOCTL_KS_RESET_STATE:
            Status = File->Pin != NULL ? KsAcquireResetValue(Irp, &Reset) : STATUS_INVALID_DEVICE_REQUEST;
            if (NT_SUCCESS(Status))
                Status = File->Pin->Reset(Reset);
            break;

        default:
            return KsDefaultDeviceIoCompletion(DeviceObject, Irp);
    }
    return Status == STATUS_PENDING ? Status : PcpCompleteIrp(Irp, Status);
}

/* The streams are held while the device is not in its working state, and the miniport driver hears of it in between */
STDMETHODIMP_(VOID)
CPortBase::PowerChange(
    _In_ POWER_STATE State)
{
    BOOLEAN Suspend = State.DeviceState != PowerDeviceD0;
    PLIST_ENTRY Current;

    PAGED_CODE();
    if (!Suspend && m_PowerNotify)
        m_PowerNotify->PowerChangeNotify(State);
    PcpLock(&m_Mutex);
    m_Suspended = Suspend;
    for (Current = m_OpenPins.Flink; Current != &m_OpenPins; Current = Current->Flink)
    {
        if (Suspend)
            CONTAINING_RECORD(Current, CPin, m_ListEntry)->Suspend();
        else
            CONTAINING_RECORD(Current, CPin, m_ListEntry)->Resume();
    }
    PcpUnlock(&m_Mutex);
    if (Suspend && m_PowerNotify)
        m_PowerNotify->PowerChangeNotify(State);
}

STDMETHODIMP_(VOID)
CPortBase::StopStreams()
{
    PLIST_ENTRY Current;
    CPin *Pin;

    PAGED_CODE();
    PcpLock(&m_Mutex);
    m_Stopped = TRUE;
    for (Current = m_OpenPins.Flink; Current != &m_OpenPins; Current = Current->Flink)
    {
        Pin = CONTAINING_RECORD(Current, CPin, m_ListEntry);
        Pin->SetState(KSSTATE_STOP);
        Pin->Flush();
    }
    PcpUnlock(&m_Mutex);
}

STDMETHODIMP_(void)
CPortBase::AddEventToEventList(
    _In_ PKSEVENT_ENTRY EventEntry)
{
    ExInterlockedInsertTailList(&m_Events, &EventEntry->ListEntry, &m_EventsLock);
}

VOID
CPortBase::Signal(
    _In_opt_ const GUID *Set,
    _In_ ULONG EventId,
    _In_ BOOL PinEvent,
    _In_ ULONG PinId,
    _In_ BOOL NodeEvent,
    _In_ ULONG NodeId)
{
    const PCP_EVENT_EXTRA *Extra;
    PLIST_ENTRY Current, Next;
    PKSEVENT_ENTRY Entry;
    CLockGuard Guard(&m_EventsLock);

    for (Current = m_Events.Flink; Current != &m_Events; Current = Next)
    {
        Next = Current->Flink;
        Entry = CONTAINING_RECORD(Current, KSEVENT_ENTRY, ListEntry);
        Extra = reinterpret_cast<const PCP_EVENT_EXTRA *>(Entry + 1);
        if (Entry->EventItem->EventId != EventId || (Set != NULL && !IsEqualGUIDAligned(*Entry->EventSet->Set, *Set)))
            continue;
        if ((PinEvent && Extra->PinId != PinId) || (NodeEvent && Extra->NodeId != NodeId))
            continue;
        KsGenerateEvent(Entry);
    }
}

VOID
NTAPI
CPortBase::SendSignals(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    CPortBase *Port = static_cast<CPortBase *>(DeferredContext);
    PPCP_SIGNAL Signal;
    ULONG i;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    for (i = 0; i < PCP_SIGNALS; i++)
    {
        Signal = &Port->m_Signals[i];
        if (InterlockedExchange(&Signal->Ready, 0) == 0)
            continue;
        Port->Signal(Signal->AnySet ? NULL : &Signal->Set, Signal->EventId, Signal->PinEvent, Signal->PinId, Signal->NodeEvent, Signal->NodeId);
        InterlockedExchange(&Signal->InUse, 0);
    }
}

/* FIXME: a signal from an interrupt routine is lost when all slots are taken */
STDMETHODIMP_(void)
CPortBase::GenerateEventList(
    _In_opt_ GUID *Set,
    _In_ ULONG EventId,
    _In_ BOOL PinEvent,
    _In_ ULONG PinId,
    _In_ BOOL NodeEvent,
    _In_ ULONG NodeId)
{
    PPCP_SIGNAL Slot;
    ULONG i;

    if (KeGetCurrentIrql() <= DISPATCH_LEVEL)
    {
        Signal(Set, EventId, PinEvent, PinId, NodeEvent, NodeId);
        return;
    }
    for (i = 0; i < PCP_SIGNALS; i++)
    {
        Slot = &m_Signals[i];
        if (InterlockedCompareExchange(&Slot->InUse, 1, 0) != 0)
            continue;
        Slot->AnySet = Set == NULL;
        if (Set != NULL)
            Slot->Set = *Set;
        Slot->EventId = EventId;
        Slot->PinEvent = PinEvent;
        Slot->PinId = PinId;
        Slot->NodeEvent = NodeEvent;
        Slot->NodeId = NodeId;
        InterlockedExchange(&Slot->Ready, 1);
        KeInsertQueueDpc(&m_SignalDpc, NULL, NULL);
        return;
    }
}

STDMETHODIMP_(NTSTATUS)
CPortBase::CreateContentMixed(
    _In_ PULONG paContentId,
    _In_ ULONG cContentId,
    _Out_ PULONG pMixedContentId)
{
    return DrmCreateContentMixed(paContentId, cContentId, pMixedContentId);
}

STDMETHODIMP_(NTSTATUS)
CPortBase::DestroyContent(
    _In_ ULONG ContentId)
{
    return DrmDestroyContent(ContentId);
}

STDMETHODIMP_(NTSTATUS)
CPortBase::ForwardContentToFileObject(
    _In_ ULONG ContentId,
    _In_ PFILE_OBJECT FileObject)
{
    return DrmForwardContentToFileObject(ContentId, FileObject);
}

STDMETHODIMP_(NTSTATUS)
CPortBase::ForwardContentToInterface(
    _In_ ULONG ContentId,
    _In_ PUNKNOWN pUnknown,
    _In_ ULONG NumMethods)
{
    return DrmForwardContentToInterface(ContentId, pUnknown, NumMethods);
}

STDMETHODIMP_(NTSTATUS)
CPortBase::GetContentRights(
    _In_ ULONG ContentId,
    _Out_ PDRMRIGHTS DrmRights)
{
    return DrmGetContentRights(ContentId, DrmRights);
}

STDMETHODIMP_(NTSTATUS)
CPortBase::AddContentHandlers(
    _In_ ULONG ContentId,
    _In_ PVOID *paHandlers,
    _In_ ULONG NumHandlers)
{
    return DrmAddContentHandlers(ContentId, paHandlers, NumHandlers);
}

STDMETHODIMP_(NTSTATUS)
CPortBase::ForwardContentToDeviceObject(
    _In_ ULONG ContentId,
    _In_opt_ PVOID Reserved,
    _In_ PCDRMFORWARD DrmForward)
{
    return DrmForwardContentToDeviceObject(ContentId, Reserved, DrmForward);
}

STDMETHODIMP_(DWORD)
CPortBase::GetVersion()
{
    return kVersionWindowsLonghorn;
}

STDMETHODIMP_(NTSTATUS)
CPortBase::UnregisterSubdevice(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PUNKNOWN Unknown)
{
    if (DeviceObject == NULL || Unknown == NULL)
        return STATUS_INVALID_PARAMETER;
    return PcpUnregisterSubdevice(DeviceObject, Unknown);
}

STDMETHODIMP_(NTSTATUS)
CPortBase::UnregisterPhysicalConnection(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PUNKNOWN FromUnknown,
    _In_ ULONG FromPin,
    _In_ PUNKNOWN ToUnknown,
    _In_ ULONG ToPin)
{
    return PcpUnregisterConnection(DeviceObject, FromUnknown, NULL, FromPin, ToUnknown, NULL, ToPin);
}

STDMETHODIMP_(NTSTATUS)
CPortBase::UnregisterPhysicalConnectionToExternal(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PUNKNOWN FromUnknown,
    _In_ ULONG FromPin,
    _In_ PUNICODE_STRING ToString,
    _In_ ULONG ToPin)
{
    return PcpUnregisterConnection(DeviceObject, FromUnknown, NULL, FromPin, NULL, ToString, ToPin);
}

STDMETHODIMP_(NTSTATUS)
CPortBase::UnregisterPhysicalConnectionFromExternal(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PUNICODE_STRING FromString,
    _In_ ULONG FromPin,
    _In_ PUNKNOWN ToUnknown,
    _In_ ULONG ToPin)
{
    return PcpUnregisterConnection(DeviceObject, NULL, FromString, FromPin, ToUnknown, NULL, ToPin);
}

STDMETHODIMP_(NTSTATUS)
CPortBase::RegisterAdapterPowerManagement(
    _In_ PUNKNOWN Unknown,
    _In_ PDEVICE_OBJECT DeviceObject)
{
    return PcRegisterAdapterPowerManagement(Unknown, DeviceObject);
}

STDMETHODIMP_(NTSTATUS)
CPortBase::UnregisterAdapterPowerManagement(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    return PcUnregisterAdapterPowerManagement(DeviceObject);
}

/* TODO: an idle adapter is not put to sleep, so there is nothing to switch off */
STDMETHODIMP_(NTSTATUS)
CPortBase::SetIdlePowerManagement(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ BOOLEAN Enabled)
{
    UNREFERENCED_PARAMETER(Enabled);
    return DeviceObject != NULL ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}

/* TODO: the device is not registered with the power framework, so no request reaches the platform */
STDMETHODIMP_(NTSTATUS)
CPortBase::SendPowerControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ LPCGUID PowerControlCode,
    _In_opt_ PVOID InBuffer,
    _In_ SIZE_T InBufferSize,
    _Out_opt_ PVOID OutBuffer,
    _In_ SIZE_T OutBufferSize,
    _Out_opt_ PSIZE_T BytesReturned)
{
    UNREFERENCED_PARAMETER(InBuffer);
    UNREFERENCED_PARAMETER(InBufferSize);
    UNREFERENCED_PARAMETER(OutBuffer);
    UNREFERENCED_PARAMETER(OutBufferSize);
    ASSERT(DeviceObject != NULL);
    ASSERT(PowerControlCode != NULL);
    if (BytesReturned != NULL)
        *BytesReturned = 0;
    return STATUS_NOT_SUPPORTED;
}

/* TODO: the device is not registered with the power framework, so nothing calls the routine and it is not kept */
STDMETHODIMP_(NTSTATUS)
CPortBase::RegisterPowerControlCallback(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PCPFNRUNTIME_POWER_CONTROL_CALLBACK Callback,
    _In_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    ASSERT(DeviceObject != NULL);
    return Callback != NULL ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}

STDMETHODIMP_(NTSTATUS)
CPortBase::UnregisterPowerControlCallback(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    ASSERT(DeviceObject != NULL);
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS)
CPortBase::RegisterAdapterPnpManagement(
    _In_ PUNKNOWN pUnknown,
    _In_ PDEVICE_OBJECT DeviceObject)
{
    return PcRegisterAdapterPnpManagement(pUnknown, DeviceObject);
}

STDMETHODIMP_(NTSTATUS)
CPortBase::UnregisterAdapterPnpManagement(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    return PcUnregisterAdapterPnpManagement(DeviceObject);
}

STDMETHODIMP_(NTSTATUS)
CPortBase::AddStreamResource(
    _In_opt_ PVOID ResourceSet,
    _In_ PPCSTREAMRESOURCE_DESCRIPTOR ResourceDescriptor,
    _Out_ PCSTREAMRESOURCE *ResourceHandle)
{
    return m_DeviceObject != NULL ? PcAddStreamResource(PcpDevice(m_DeviceObject)->PhysicalDevice, ResourceSet, ResourceDescriptor, ResourceHandle)
                                  : STATUS_DEVICE_NOT_READY;
}

STDMETHODIMP_(NTSTATUS)
CPortBase::RemoveStreamResource(
    _In_ PCSTREAMRESOURCE ResourceHandle)
{
    return PcRemoveStreamResource(ResourceHandle);
}

STDMETHODIMP_(NTSTATUS)
CPortBase::AddStreamResource2(
    _In_ PDEVICE_OBJECT PhysicalDeviceObject,
    _In_opt_ PVOID ResourceSet,
    _In_ PPCSTREAMRESOURCE_DESCRIPTOR ResourceDescriptor,
    _Out_ PCSTREAMRESOURCE *ResourceHandle)
{
    return PcAddStreamResource(PhysicalDeviceObject, ResourceSet, ResourceDescriptor, ResourceHandle);
}

/* TODO: the events of miniport drivers do not go to the event log */
STDMETHODIMP_(NTSTATUS)
CPortBase::MiniportWriteEtwEvent(
    _In_ EPcMiniportEngineEvent MiniportEventType,
    _In_ ULONGLONG Data1,
    _In_ ULONGLONG Data2,
    _In_ ULONGLONG Data3,
    _In_ ULONGLONG Data4)
{
    UNREFERENCED_PARAMETER(MiniportEventType);
    UNREFERENCED_PARAMETER(Data1);
    UNREFERENCED_PARAMETER(Data2);
    UNREFERENCED_PARAMETER(Data3);
    UNREFERENCED_PARAMETER(Data4);
    return STATUS_SUCCESS;
}

/* Handlers of the properties that every filter has */
NTSTATUS
CPortBase::IntersectRange(
    _In_ PIRP Irp,
    _In_ PKSP_PIN Request,
    _In_ PKSDATARANGE Range,
    _Out_opt_ PVOID Data)
{
    const KSPIN_DESCRIPTOR *Pin = PinDescriptor(Request->PinId);
    ULONG Length = PcpOutputLength(Irp), Size = 0, i;
    NTSTATUS Status = STATUS_NO_MATCH;

    for (i = 0; i < Pin->DataRangesCount && Status == STATUS_NO_MATCH; i++)
    {
        Status = m_Miniport->DataRangeIntersection(Request->PinId, Range, Pin->DataRanges[i], Length, Data, &Size);
        if (Status == STATUS_NOT_IMPLEMENTED && IsWavePort())
            Status = PcpIntersectWave(Range, Pin->DataRanges[i], Length, Data, &Size);
        if ((Pin->DataRanges[i]->Flags & KSDATARANGE_ATTRIBUTES) != 0)
            i++;
    }
    if (NT_SUCCESS(Status) || Status == STATUS_BUFFER_OVERFLOW)
        Irp->IoStatus.Information = Size;
    return Status;
}

static
NTSTATUS
NTAPI
PcpIntersect(
    _In_ PIRP Irp,
    _In_ PKSP_PIN Request,
    _In_ PKSDATARANGE Range,
    _Out_opt_ PVOID Data)
{
    return PcpFile(Irp)->Port->IntersectRange(Irp, Request, Range, Data);
}

NTSTATUS
CPortBase::CheckFormat(
    _In_ ULONG PinId,
    _In_reads_bytes_(Length) const KSDATAFORMAT *Format,
    _In_ ULONG Length) const
{
    const KSPIN_DESCRIPTOR *Pin = PinDescriptor(PinId);
    ULONG i;

    for (i = 0; i < Pin->DataRangesCount; i++)
    {
        if (PcpIsFormatInRange(Format, Length, Pin->DataRanges[i], IsWavePort()))
            return STATUS_SUCCESS;
        if ((Pin->DataRanges[i]->Flags & KSDATARANGE_ATTRIBUTES) != 0)
            i++;
    }
    return STATUS_NO_MATCH;
}

static
NTSTATUS
PcpReturnConnection(
    _In_ PIRP Irp,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ IPcpPort *Port,
    _In_ ULONG PinId,
    _Out_opt_ PVOID Data)
{
    PKSPIN_PHYSICALCONNECTION Connection;
    UNICODE_STRING Name;
    ULONG Size, OtherPin;
    NTSTATUS Status;

    Status = PcpFindConnection(DeviceObject, Port, PinId, &Name, &OtherPin);
    if (!NT_SUCCESS(Status))
        return Status;
    Size = FIELD_OFFSET(KSPIN_PHYSICALCONNECTION, SymbolicLinkName) + Name.Length + sizeof(WCHAR);
    Connection = static_cast<PKSPIN_PHYSICALCONNECTION>(ExAllocatePoolWithTag(PagedPool, Size, PCP_TAG));
    Status = STATUS_INSUFFICIENT_RESOURCES;
    if (Connection != NULL)
    {
        RtlZeroMemory(Connection, Size);
        Connection->Size = Size;
        Connection->Pin = OtherPin;
        RtlCopyMemory(Connection->SymbolicLinkName, Name.Buffer, Name.Length);
        Status = PcpReturnData(Irp, Data, Connection, Size);
        ExFreePoolWithTag(Connection, PCP_TAG);
    }
    RtlFreeUnicodeString(&Name);
    return Status;
}

NTSTATUS
CPortBase::PinProperty(
    _In_ PIRP Irp,
    _In_ PKSP_PIN Request,
    _Inout_ PVOID Data)
{
    PKSPIN_CINSTANCES Instances = static_cast<PKSPIN_CINSTANCES>(Data);
    ULONG Counts[5];

    PAGED_CODE();
    if (Request->Property.Id != KSPROPERTY_PIN_CTYPES && Request->PinId >= m_Descriptor->PinCount)
        return STATUS_INVALID_PARAMETER;
    switch (Request->Property.Id)
    {
        case KSPROPERTY_PIN_CINSTANCES:
        case KSPROPERTY_PIN_GLOBALCINSTANCES:
        case KSPROPERTY_PIN_NECESSARYINSTANCES:
            PcpLock(&m_Mutex);
            GetCounts(PcpFile(Irp)->Filter, Request->PinId, Counts);
            PcpUnlock(&m_Mutex);
            if (Request->Property.Id == KSPROPERTY_PIN_NECESSARYINSTANCES)
            {
                *static_cast<PULONG>(Data) = Counts[0];
                Irp->IoStatus.Information = sizeof(ULONG);
                return STATUS_SUCCESS;
            }
            Instances->CurrentCount = Request->Property.Id == KSPROPERTY_PIN_CINSTANCES ? Counts[1] : Counts[3];
            Instances->PossibleCount = Request->Property.Id == KSPROPERTY_PIN_CINSTANCES ? Counts[2] : Counts[4];
            Irp->IoStatus.Information = sizeof(*Instances);
            return STATUS_SUCCESS;

        case KSPROPERTY_PIN_DATAINTERSECTION:
            return KsPinDataIntersection(Irp, Request, Data, m_Descriptor->PinCount, m_Pins, PcpIntersect);

        case KSPROPERTY_PIN_PHYSICALCONNECTION:
            return PcpReturnConnection(Irp, m_DeviceObject, this, Request->PinId, Data);

        case KSPROPERTY_PIN_PROPOSEDATAFORMAT:
            return CheckFormat(Request->PinId, static_cast<PKSDATAFORMAT>(Data), PcpOutputLength(Irp));

        case KSPROPERTY_PIN_NAME:
            if (m_PinName)
                return m_PinName->GetPinName(Irp, Request, Data);
            break;
    }
    return KsPinPropertyHandler(Irp, &Request->Property, Data, m_Descriptor->PinCount, m_Pins);
}

NTSTATUS
CPortBase::TopologyProperty(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    return KsTopologyPropertyHandler(Irp, Request, Data, &m_Topology);
}

static
NTSTATUS
NTAPI
PcpPinProperty(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    return PcpFile(Irp)->Port->PinProperty(Irp, reinterpret_cast<PKSP_PIN>(Request), Data);
}

static
NTSTATUS
NTAPI
PcpTopologyProperty(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    return PcpFile(Irp)->Port->TopologyProperty(Irp, Request, Data);
}

static DEFINE_KSPROPERTY_TABLE(PcpPinItems)
{
    DEFINE_KSPROPERTY_ITEM_PIN_CINSTANCES(PcpPinProperty),
    DEFINE_KSPROPERTY_ITEM_PIN_CTYPES(PcpPinProperty),
    DEFINE_KSPROPERTY_ITEM_PIN_DATAFLOW(PcpPinProperty),
    DEFINE_KSPROPERTY_ITEM_PIN_DATARANGES(PcpPinProperty),
    DEFINE_KSPROPERTY_ITEM_PIN_DATAINTERSECTION(PcpPinProperty),
    DEFINE_KSPROPERTY_ITEM_PIN_INTERFACES(PcpPinProperty),
    DEFINE_KSPROPERTY_ITEM_PIN_MEDIUMS(PcpPinProperty),
    DEFINE_KSPROPERTY_ITEM_PIN_COMMUNICATION(PcpPinProperty),
    DEFINE_KSPROPERTY_ITEM_PIN_GLOBALCINSTANCES(PcpPinProperty),
    DEFINE_KSPROPERTY_ITEM_PIN_NECESSARYINSTANCES(PcpPinProperty),
    DEFINE_KSPROPERTY_ITEM_PIN_PHYSICALCONNECTION(PcpPinProperty),
    DEFINE_KSPROPERTY_ITEM_PIN_CATEGORY(PcpPinProperty),
    DEFINE_KSPROPERTY_ITEM_PIN_NAME(PcpPinProperty),
    DEFINE_KSPROPERTY_ITEM_PIN_CONSTRAINEDDATARANGES(PcpPinProperty),
    { KSPROPERTY_PIN_PROPOSEDATAFORMAT, { NULL }, sizeof(KSP_PIN), sizeof(KSDATAFORMAT), { PcpPinProperty }, NULL, 0, NULL, NULL, 0 }
};

static DEFINE_KSPROPERTY_TOPOLOGYSET(PcpTopologyItems, PcpTopologyProperty);

static const GUID PcpPinSet = { STATICGUIDOF(KSPROPSETID_Pin) };
static const GUID PcpTopologySet = { STATICGUIDOF(KSPROPSETID_Topology) };

static const KSPROPERTY_SET PcpFilterPropertySets[] =
{
    { &PcpPinSet, RTL_NUMBER_OF(PcpPinItems), PcpPinItems, 0, NULL },
    { &PcpTopologySet, RTL_NUMBER_OF(PcpTopologyItems), PcpTopologyItems, 0, NULL }
};

const PCP_PROPERTY_SETS PcpFilterSets = { RTL_NUMBER_OF(PcpFilterPropertySets), PcpFilterPropertySets };

PORTCLASSAPI
NTSTATUS
NTAPI
PcNewPort(
    _Out_ PPORT *OutPort,
    _In_ REFCLSID ClassId)
{
    static const GUID EventPort = { 0xb7902fe9, 0xfb0a, 0x11d1, { 0x81, 0xb0, 0x00, 0x60, 0x08, 0x33, 0x16, 0xc1 } };

    PAGED_CODE();
    if (OutPort == NULL)
        return STATUS_INVALID_PARAMETER;
    *OutPort = NULL;
    if (IsEqualGUIDAligned(ClassId, CLSID_PortTopology))
        return PcpNewPortTopology(OutPort);
    if (IsEqualGUIDAligned(ClassId, CLSID_PortWaveRT))
        return PcpNewPortWaveRT(OutPort);
    if (IsEqualGUIDAligned(ClassId, CLSID_PortWaveCyclic))
        return PcpNewPortWaveCyclic(OutPort);
    if (IsEqualGUIDAligned(ClassId, CLSID_PortWavePci))
        return PcpNewPortWavePci(OutPort);
    if (IsEqualGUIDAligned(ClassId, CLSID_PortMidi) || IsEqualGUIDAligned(ClassId, EventPort))
        return PcpNewPortMidi(OutPort);
    return STATUS_NOT_FOUND;
}
