/*
 * PROJECT:     LiberNT Port Class Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What all port drivers have in common: filters, pins, properties and events
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "portcls.hpp"

/* The tables of a miniport driver in the form of ks.sys; every item remembers where it came from */
typedef struct _PCP_PROPERTY_ITEM
{
    KSPROPERTY_ITEM Item;
    const PCPROPERTY_ITEM *PcItem;
} PCP_PROPERTY_ITEM, *PPCP_PROPERTY_ITEM;

typedef struct _PCP_EVENT_ITEM
{
    KSEVENT_ITEM Item;
    const PCEVENT_ITEM *PcItem;
} PCP_EVENT_ITEM, *PPCP_EVENT_ITEM;

typedef struct _PCP_AUTOMATION
{
    ULONG PropertySetsCount;
    KSPROPERTY_SET *PropertySets;
    ULONG EventSetsCount;
    KSEVENT_SET *EventSets;
} PCP_AUTOMATION, *PPCP_AUTOMATION;

typedef struct _PCP_PROPERTY_SETS
{
    ULONG Count;
    const KSPROPERTY_SET *Sets;
} PCP_PROPERTY_SETS, *PPCP_PROPERTY_SETS;

class CPortBase;
class CPin;
typedef struct _PCP_FILTER PCP_FILTER, *PPCP_FILTER;

/* What the file objects of filters and pins point to; a filter has no pin */
typedef struct _PCP_FILE
{
    KSOBJECT_HEADER Header;
    CPortBase *Port;
    PPCP_FILTER Filter;
    CPin *Pin;
} PCP_FILE, *PPCP_FILE;

struct _PCP_FILTER
{
    PCP_FILE File;
    KSOBJECT_CREATE_ITEM CreateItem;
    ULONG Instances[ANYSIZE_ARRAY];
};

FORCEINLINE
PPCP_FILE
PcpFile(
    _In_ PIRP Irp)
{
    PPCP_FILE File = static_cast<PPCP_FILE>(IoGetCurrentIrpStackLocation(Irp)->FileObject->FsContext);

    ASSERT(File != NULL);
    ASSERT(File->Port != NULL);
    return File;
}

FORCEINLINE
ULONG
PcpOutputLength(
    _In_ PIRP Irp)
{
    return IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.OutputBufferLength;
}

/* An event can belong to a pin and to a node */
typedef struct _PCP_EVENT_EXTRA
{
    ULONG PinId;
    ULONG NodeId;
} PCP_EVENT_EXTRA, *PPCP_EVENT_EXTRA;

/* Events that a miniport driver signals from its interrupt routine wait here for a DPC */
typedef struct _PCP_SIGNAL
{
    LONG InUse;
    LONG Ready;
    BOOLEAN AnySet;
    GUID Set;
    ULONG EventId;
    BOOL PinEvent;
    ULONG PinId;
    BOOL NodeEvent;
    ULONG NodeId;
} PCP_SIGNAL, *PPCP_SIGNAL;

#define PCP_SIGNALS 16

class CPortBase : public IPcpPort, public IPortEvents, public IDrmPort2, public IPortClsVersion, public IUnregisterSubdevice,
                  public IUnregisterPhysicalConnection, public IPortClsPower, public IPortClsPnp, public IPortClsStreamResourceManager2,
                  public IPortClsEtwHelper, public IPortClsRuntimePower, public CUnknown
{
private:
    const PCFILTER_DESCRIPTOR *m_Descriptor;
    KSPIN_DESCRIPTOR *m_Pins;
    PULONG m_GlobalInstances;
    KSTOPOLOGY m_Topology;
    PGUID m_NodeTypes;
    PCP_AUTOMATION m_FilterAutomation;
    PPCP_AUTOMATION m_PinAutomation;
    PPCP_AUTOMATION m_NodeAutomation;

    CReference<IPinCount> m_PinCount;
    CReference<IPinName> m_PinName;
    CReference<IPowerNotify> m_PowerNotify;

    /* Protects the instance counts and the list of pins */
    FAST_MUTEX m_Mutex;
    LIST_ENTRY m_OpenPins;
    BOOLEAN m_Stopped;
    BOOLEAN m_Suspended;

    LIST_ENTRY m_Events;
    KSPIN_LOCK m_EventsLock;
    PCP_SIGNAL m_Signals[PCP_SIGNALS];
    KDPC m_SignalDpc;

    static KDEFERRED_ROUTINE SendSignals;
    static DRIVER_DISPATCH CreatePin;

    NTSTATUS BuildTables();
    VOID Signal(_In_opt_ const GUID *Set, _In_ ULONG EventId, _In_ BOOL PinEvent, _In_ ULONG PinId, _In_ BOOL NodeEvent, _In_ ULONG NodeId);
    NTSTATUS ConnectPin(_In_ PPCP_FILTER Filter, _In_ PIRP Irp);
    VOID GetCounts(_In_opt_ PPCP_FILTER Filter, _In_ ULONG PinId, _Out_writes_(5) PULONG Counts);

protected:
    CPortBase(_In_opt_ PUNKNOWN OuterUnknown);
    ~CPortBase();

    PDEVICE_OBJECT m_DeviceObject;
    CReference<IUnknown> m_MiniportUnknown;
    CReference<IMiniport> m_Miniport;

    /* The rest of IPort::Init, after the miniport driver has been initialized */
    NTSTATUS FinishInit(_In_ PDEVICE_OBJECT DeviceObject, _In_ PUNKNOWN UnknownMiniport, _In_ PMINIPORT Miniport);
    NTSTATUS QueryBase(_In_ REFIID InterfaceId, _COM_Outptr_ PVOID *Interface);
    NTSTATUS OpenKey(_Out_ PREGISTRYKEY *OutRegistryKey, _In_opt_ PUNKNOWN OuterUnknown, _In_ ULONG RegistryKeyType, _In_ ACCESS_MASK DesiredAccess,
                     _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes, _In_ ULONG CreateOptions, _Out_opt_ PULONG Disposition);

    virtual NTSTATUS NewPin(_In_ ULONG PinId, _In_ PKSDATAFORMAT Format, _Outptr_ CPin **Pin) = 0;
    virtual VOID GetPinSets(_Out_ PPCP_PROPERTY_SETS Sets) const = 0;

    /* What a filter is when the miniport driver does not say it */
    virtual BOOLEAN IsTopologyPort() const
    {
        return FALSE;
    }

    virtual BOOLEAN IsRealTimePort() const
    {
        return FALSE;
    }

    /* The client and the device use the same buffer again and again */
    virtual BOOLEAN HasSharedBuffer() const
    {
        return FALSE;
    }

    /* Wave ports know how to choose a format when the miniport driver leaves it to them */
    virtual BOOLEAN IsWavePort() const
    {
        return FALSE;
    }

public:
    PDEVICE_OBJECT DeviceObject() const
    {
        return m_DeviceObject;
    }

    PUNKNOWN MajorTarget() const
    {
        return m_MiniportUnknown.Get();
    }

    const PCFILTER_DESCRIPTOR *Descriptor() const
    {
        return m_Descriptor;
    }

    const KSPIN_DESCRIPTOR *PinDescriptor(_In_ ULONG PinId) const
    {
        ASSERT(PinId < m_Descriptor->PinCount);
        return &m_Pins[PinId];
    }

    BOOLEAN IsStopped() const
    {
        return m_Stopped;
    }

    BOOLEAN IsSuspended() const
    {
        return m_Suspended;
    }

    NTSTATUS DispatchControl(_In_ PIRP Irp);
    VOID ClosePin(_In_ CPin *Pin);
    VOID CloseFilter(_In_ PPCP_FILTER Filter);
    VOID FreeEvents(_In_ PFILE_OBJECT FileObject);

    /* Handlers of the properties that every filter has */
    NTSTATUS PinProperty(_In_ PIRP Irp, _In_ PKSP_PIN Request, _Inout_ PVOID Data);
    NTSTATUS IntersectRange(_In_ PIRP Irp, _In_ PKSP_PIN Request, _In_ PKSDATARANGE Range, _Out_opt_ PVOID Data);
    NTSTATUS CheckFormat(_In_ ULONG PinId, _In_reads_bytes_(Length) const KSDATAFORMAT *Format, _In_ ULONG Length) const;
    NTSTATUS TopologyProperty(_In_ PIRP Irp, _In_ PKSIDENTIFIER Request, _Inout_ PVOID Data);

    /* IPcpPort */
    STDMETHODIMP_(const PCFILTER_DESCRIPTOR *) GetFilterDescriptor();
    STDMETHODIMP_(const GUID *) GetCategories(_Out_ PULONG Count);
    STDMETHODIMP_(NTSTATUS) CreateFilter(_In_ PIRP Irp);
    STDMETHODIMP_(VOID) PowerChange(_In_ POWER_STATE State);
    STDMETHODIMP_(VOID) StopStreams();

    IMP_IPortEvents;
    IMP_IDrmPort2;
    STDMETHODIMP_(DWORD) GetVersion(VOID);
    IMP_IUnregisterSubdevice;
    IMP_IUnregisterPhysicalConnection;

    /* IPortClsPower */
    STDMETHODIMP_(NTSTATUS) RegisterAdapterPowerManagement(_In_ PUNKNOWN Unknown, _In_ PDEVICE_OBJECT DeviceObject);
    STDMETHODIMP_(NTSTATUS) UnregisterAdapterPowerManagement(_In_ PDEVICE_OBJECT DeviceObject);
    STDMETHODIMP_(NTSTATUS) SetIdlePowerManagement(_In_ PDEVICE_OBJECT DeviceObject, _In_ BOOLEAN Enabled);

    /* IPortClsPnp */
    STDMETHODIMP_(NTSTATUS) RegisterAdapterPnpManagement(_In_ PUNKNOWN pUnknown, _In_ PDEVICE_OBJECT DeviceObject);
    STDMETHODIMP_(NTSTATUS) UnregisterAdapterPnpManagement(_In_ PDEVICE_OBJECT DeviceObject);

    /* IPortClsStreamResourceManager2 */
    STDMETHODIMP_(NTSTATUS) AddStreamResource(_In_opt_ PVOID ResourceSet, _In_ PPCSTREAMRESOURCE_DESCRIPTOR ResourceDescriptor,
                                              _Out_ PCSTREAMRESOURCE *ResourceHandle);
    STDMETHODIMP_(NTSTATUS) RemoveStreamResource(_In_ PCSTREAMRESOURCE ResourceHandle);
    STDMETHODIMP_(NTSTATUS) AddStreamResource2(_In_ PDEVICE_OBJECT PhysicalDeviceObject, _In_opt_ PVOID ResourceSet,
                                               _In_ PPCSTREAMRESOURCE_DESCRIPTOR ResourceDescriptor, _Out_ PCSTREAMRESOURCE *ResourceHandle);

    /* IPortClsRuntimePower */
    STDMETHODIMP_(NTSTATUS) SendPowerControl(_In_ PDEVICE_OBJECT DeviceObject, _In_ LPCGUID PowerControlCode, _In_opt_ PVOID InBuffer,
                                             _In_ SIZE_T InBufferSize, _Out_opt_ PVOID OutBuffer, _In_ SIZE_T OutBufferSize,
                                             _Out_opt_ PSIZE_T BytesReturned);
    STDMETHODIMP_(NTSTATUS) RegisterPowerControlCallback(_In_ PDEVICE_OBJECT DeviceObject, _In_ PCPFNRUNTIME_POWER_CONTROL_CALLBACK Callback,
                                                         _In_opt_ PVOID Context);
    STDMETHODIMP_(NTSTATUS) UnregisterPowerControlCallback(_In_ PDEVICE_OBJECT DeviceObject);

    /* IPortClsEtwHelper */
    STDMETHODIMP_(NTSTATUS) MiniportWriteEtwEvent(_In_ EPcMiniportEngineEvent MiniportEventType, _In_ ULONGLONG Data1, _In_ ULONGLONG Data2,
                                                  _In_ ULONGLONG Data3, _In_ ULONGLONG Data4);
};

/* One open stream. The client's state and the state of the miniport driver differ while the device sleeps */
class CPin
{
    friend class CPortBase;

private:
    LIST_ENTRY m_ListEntry;
    PFILE_OBJECT m_FilterFile;
    KSSTATE m_State;

    NTSTATUS MoveStream(_In_ KSSTATE Target);

protected:
    PCP_FILE m_File;
    ULONG m_PinId;
    BOOLEAN m_Capture;
    KSSTATE m_StreamState;
    PKSDATAFORMAT m_Format;

    /* Serializes everything that changes the stream */
    FAST_MUTEX m_Mutex;

    CPin(_In_ ULONG PinId, _In_ BOOLEAN Capture);

    virtual NTSTATUS SetStreamState(_In_ KSSTATE State) = 0;
    virtual NTSTATUS SetStreamFormat(_In_ PKSDATAFORMAT Format) = 0;

public:
    virtual ~CPin();

    /* The stream object of the miniport driver */
    virtual PUNKNOWN MinorTarget() const = 0;

    virtual NTSTATUS GetPosition(_Out_ PKSAUDIO_POSITION Position)
    {
        UNREFERENCED_PARAMETER(Position);
        return STATUS_NOT_SUPPORTED;
    }

    virtual NTSTATUS SetPosition(_In_ const KSAUDIO_POSITION *Position)
    {
        UNREFERENCED_PARAMETER(Position);
        return STATUS_NOT_SUPPORTED;
    }

    /* Reads and writes; the request is finished unless it is pending */
    virtual NTSTATUS Stream(_In_ PIRP Irp)
    {
        UNREFERENCED_PARAMETER(Irp);
        return STATUS_INVALID_DEVICE_REQUEST;
    }

    /* Gives back the requests that are in the queue */
    virtual VOID Flush()
    {
    }

    virtual NTSTATUS Reset(_In_ KSRESET Reset)
    {
        if (Reset == KSRESET_BEGIN)
            Flush();
        return STATUS_SUCCESS;
    }

    ULONG PinId() const
    {
        return m_PinId;
    }

    BOOLEAN IsCapture() const
    {
        return m_Capture;
    }

    KSSTATE State() const
    {
        return m_State;
    }

    CPortBase *Port() const
    {
        return m_File.Port;
    }

    VOID Lock();
    VOID Unlock();
    NTSTATUS SetState(_In_ KSSTATE State);
    NTSTATUS SetFormat(_In_reads_bytes_(Length) PKSDATAFORMAT Format, _In_ ULONG Length);
    NTSTATUS GetFormat(_In_ PIRP Irp, _Out_opt_ PVOID Data);
    NTSTATUS SetContentId(_In_ const KSDRMAUDIOSTREAM_CONTENTID *Content);
    VOID Suspend();
    VOID Resume();
};

/* Stream requests whose frames a port copies from or to; every request remembers how far it is */
class CPacketQueue
{
private:
    LIST_ENTRY m_Requests;
    KSPIN_LOCK m_Lock;

    static VOID Finish(_In_ PIRP Irp, _In_ NTSTATUS Status);

public:
    CPacketQueue()
    {
        InitializeListHead(&m_Requests);
        KeInitializeSpinLock(&m_Lock);
    }

    ~CPacketQueue()
    {
        ASSERT(IsListEmpty(&m_Requests));
    }

    /* Pending when the request is in the queue; Bytes is what its frames hold or have room for */
    NTSTATUS Add(_In_ PIRP Irp, _In_ BOOLEAN Write, _Out_ PULONGLONG Bytes);

    /* Data that a client has written, or room for data that it wants to read; no more than one frame at a time */
    BOOLEAN Peek(_Outptr_ PIRP *Irp, _Outptr_ PUCHAR *Data, _Out_ PULONG Length);

    /* The time of the header that a request is at, in units of 100 ns */
    static LONGLONG GetTime(_In_ PIRP Irp);
    static VOID SetTime(_In_ PIRP Irp, _In_ LONGLONG Time);

    /* Every successful Peek ends with this. A request that is through goes on to the other queue, if there is one, with the place at which it is done there */
    VOID Advance(_In_ PIRP Irp, _In_ ULONG Length, _In_ BOOLEAN EndFrame, _Inout_opt_ CPacketQueue *Next = NULL, _In_ ULONGLONG End = 0);

    /* Finishes the requests that are done at this place */
    VOID Reach(_In_ ULONGLONG Place);

    VOID Flush();
};

/* Gets the notifications of an interrupt for a pin or a port; its owner takes it out of the group before it goes */
template<typename Owner>
class CServiceSink : public IServiceSink, public CUnknown
{
private:
    Owner *m_Owner;

public:
    DECLARE_STD_UNKNOWN();

    CServiceSink(_In_ Owner *ServiceOwner) : CUnknown(NULL), m_Owner(ServiceOwner)
    {
    }

    ~CServiceSink()
    {
    }

    STDMETHODIMP_(void) RequestService()
    {
        m_Owner->Service();
    }
};

template<typename Owner>
STDMETHODIMP_(NTSTATUS)
CServiceSink<Owner>::NonDelegatingQueryInterface(
    _In_ REFIID InterfaceId,
    _COM_Outptr_ PVOID *Interface)
{
    return PcpQueryInterface<IServiceSink>(this, IID_IServiceSink, InterfaceId, Interface);
}

/* Membership in a group of the miniport driver */
template<typename Owner>
class CServiceMember
{
private:
    CReference<IServiceGroup> m_Group;
    CReference<CServiceSink<Owner>> m_Sink;

public:
    /* Takes over the reference on the group */
    NTSTATUS Join(_In_opt_ PSERVICEGROUP Group, _In_ Owner *ServiceOwner)
    {
        NTSTATUS Status;

        if (Group == NULL)
            return STATUS_SUCCESS;
        m_Sink.Set(new(NonPagedPoolNx, PCP_TAG) CServiceSink<Owner>(ServiceOwner));
        Status = m_Sink ? Group->AddMember(m_Sink.Get()) : STATUS_INSUFFICIENT_RESOURCES;
        if (NT_SUCCESS(Status))
            *m_Group.Out() = Group;
        else
            Group->Release();
        return Status;
    }

    /* Nothing calls the owner any more when this returns */
    VOID Leave()
    {
        if (m_Group)
            m_Group->RemoveMember(m_Sink.Get());
        m_Group.Clear();
        m_Sink.Clear();
    }

    ~CServiceMember()
    {
        ASSERT(!m_Group);
    }
};

/* The properties that every stream has, to be put into the sets of a port */
NTSTATUS NTAPI PcpConnectionProperty(_In_ PIRP Irp, _In_ PKSIDENTIFIER Request, _Inout_ PVOID Data);
NTSTATUS NTAPI PcpPositionProperty(_In_ PIRP Irp, _In_ PKSIDENTIFIER Request, _Inout_ PVOID Data);
NTSTATUS NTAPI PcpContentProperty(_In_ PIRP Irp, _In_ PKSIDENTIFIER Request, _Inout_ PVOID Data);

extern const KSPROPERTY_ITEM PcpConnectionItems[3];
extern const KSPROPERTY_ITEM PcpContentItems[1];

/* A value of any size in the way of ks.sys: without a buffer the caller learns how much is needed */
NTSTATUS
PcpReturnData(
    _In_ PIRP Irp,
    _Out_writes_bytes_opt_(Length) PVOID Data,
    _In_reads_bytes_(Length) const VOID *Source,
    _In_ ULONG Length);

NTSTATUS
PcpCopyFormat(
    _In_reads_bytes_(Length) const KSDATAFORMAT *Format,
    _In_ ULONG Length,
    _Outptr_ PKSDATAFORMAT *Copy);

/* automation.cpp */
NTSTATUS
PcpBuildAutomation(
    _In_ const PCP_PROPERTY_SETS *Defaults,
    _In_opt_ const PCAUTOMATION_TABLE *Table,
    _Out_ PPCP_AUTOMATION Automation);

VOID
PcpFreeAutomation(
    _Inout_ PPCP_AUTOMATION Automation);

extern const PCP_PROPERTY_SETS PcpFilterSets;

/* format.cpp */
NTSTATUS
PcpIntersectWave(
    _In_ const KSDATARANGE *Range,
    _In_ const KSDATARANGE *Known,
    _In_ ULONG Length,
    _Out_writes_bytes_to_opt_(Length, *Size) PVOID Data,
    _Out_ PULONG Size);

BOOLEAN
PcpIsFormatInRange(
    _In_reads_bytes_(Length) const KSDATAFORMAT *Format,
    _In_ ULONG Length,
    _In_ const KSDATARANGE *Range,
    _In_ BOOLEAN Wave);

ULONG
PcpBlockAlign(
    _In_ const KSDATAFORMAT *Format);

/* The ports themselves */
NTSTATUS
PcpNewPortTopology(
    _Outptr_ PPORT *Port);

NTSTATUS
PcpNewPortWaveRT(
    _Outptr_ PPORT *Port);

NTSTATUS
PcpNewPortWaveCyclic(
    _Outptr_ PPORT *Port);

NTSTATUS
PcpNewPortWavePci(
    _Outptr_ PPORT *Port);

NTSTATUS
PcpNewPortMidi(
    _Outptr_ PPORT *Port);

#define IMPLEMENT_PORT_BASICS(Class) \
    STDMETHODIMP_(NTSTATUS) Class::GetDeviceProperty(_In_ DEVICE_REGISTRY_PROPERTY DeviceProperty, _In_ ULONG BufferLength, _Out_ PVOID PropertyBuffer, \
                                                     _Out_ PULONG ResultLength) \
    { \
        return m_DeviceObject != NULL ? PcGetDeviceProperty(m_DeviceObject, DeviceProperty, BufferLength, PropertyBuffer, ResultLength) \
                                      : STATUS_DEVICE_NOT_READY; \
    } \
    STDMETHODIMP_(NTSTATUS) Class::NewRegistryKey(_Out_ PREGISTRYKEY *OutRegistryKey, _In_opt_ PUNKNOWN OuterUnknown, _In_ ULONG RegistryKeyType, \
                                                  _In_ ACCESS_MASK DesiredAccess, _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes, \
                                                  _In_opt_ ULONG CreateOptions, _Out_opt_ PULONG Disposition) \
    { \
        return OpenKey(OutRegistryKey, OuterUnknown, RegistryKeyType, DesiredAccess, ObjectAttributes, CreateOptions, Disposition); \
    }
