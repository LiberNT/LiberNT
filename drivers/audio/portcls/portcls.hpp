/*
 * PROJECT:     LiberNT Port Class Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Private definitions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define PC_IMPLEMENTATION
#define PC_NO_IMPORTS
extern "C"
{
#include <ntifs.h>
}
#include <pseh/pseh2.h>
#include <portcls.h>
#include <dmusicks.h>
#include <stdunk.h>

#define PCP_TAG 'cPcP'

/* The memory of a new object is zero */
PVOID
__cdecl
operator new(
    size_t Size,
    POOL_TYPE PoolType,
    ULONG Tag) noexcept;

/* Holds a spin lock for the rest of the block */
class CLockGuard
{
private:
    PKSPIN_LOCK m_Lock;
    KIRQL m_OldIrql;

public:
    explicit CLockGuard(_In_ PKSPIN_LOCK Lock) : m_Lock(Lock)
    {
        KeAcquireSpinLock(m_Lock, &m_OldIrql);
    }

    ~CLockGuard()
    {
        KeReleaseSpinLock(m_Lock, m_OldIrql);
    }

    CLockGuard(const CLockGuard &) = delete;
    CLockGuard &operator=(const CLockGuard &) = delete;
};

/* Miniport drivers are called with these held and expect passive level, which an ordinary fast mutex does not leave them */
FORCEINLINE
VOID
PcpLock(
    _Inout_ PFAST_MUTEX Mutex)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Mutex->Owner != KeGetCurrentThread());
    KeEnterCriticalRegion();
    ExAcquireFastMutexUnsafe(Mutex);
}

FORCEINLINE
VOID
PcpUnlock(
    _Inout_ PFAST_MUTEX Mutex)
{
    ASSERT(Mutex->Owner == KeGetCurrentThread());
    ExReleaseFastMutexUnsafe(Mutex);
    KeLeaveCriticalRegion();
}

/* Holds a reference on an object, or none */
template<typename Interface>
class CReference
{
private:
    Interface *m_Object;

public:
    CReference() : m_Object(NULL)
    {
    }

    ~CReference()
    {
        Clear();
    }

    CReference(const CReference &) = delete;
    CReference &operator=(const CReference &) = delete;

    VOID Clear()
    {
        Interface *Object = m_Object;

        m_Object = NULL;
        if (Object != NULL)
            Object->Release();
    }

    /* Takes a reference of its own */
    VOID Set(_In_opt_ Interface *Object)
    {
        if (Object != NULL)
            Object->AddRef();
        Clear();
        m_Object = Object;
    }

    /* Where a function puts an object that the caller has to release */
    Interface **Out()
    {
        ASSERT(m_Object == NULL);
        return &m_Object;
    }

    NTSTATUS Query(_In_ PUNKNOWN Unknown, _In_ REFIID InterfaceId)
    {
        Clear();
        return Unknown->QueryInterface(InterfaceId, reinterpret_cast<PVOID *>(&m_Object));
    }

    Interface *Detach()
    {
        Interface *Object = m_Object;

        m_Object = NULL;
        return Object;
    }

    Interface *Get() const
    {
        return m_Object;
    }

    Interface *operator->() const
    {
        ASSERT(m_Object != NULL);
        return m_Object;
    }

    explicit operator bool() const
    {
        return m_Object != NULL;
    }
};

/* Most objects have one interface of their own; the unknown one is that of the object itself, which an outer object needs */
template<typename Interface, typename Class>
NTSTATUS
PcpQueryInterface(
    _In_ Class *Object,
    _In_ REFIID Own,
    _In_ REFIID InterfaceId,
    _COM_Outptr_ PVOID *Result)
{
    if (!IsEqualGUIDAligned(InterfaceId, Own))
        return Object->CUnknown::NonDelegatingQueryInterface(InterfaceId, Result);
    *Result = static_cast<Interface *>(Object);
    Object->AddRef();
    return STATUS_SUCCESS;
}

/* Finishes a creation function; a new object starts without references */
template<typename Class, typename Interface>
NTSTATUS
PcpReturnNew(
    _In_opt_ Class *Object,
    _In_ NTSTATUS Status,
    _COM_Outptr_ Interface **Result)
{
    *Result = NULL;
    if (Object == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Object->AddRef();
    if (!NT_SUCCESS(Status))
    {
        Object->Release();
        return Status;
    }
    *Result = Object;
    return STATUS_SUCCESS;
}

NTSTATUS
PcpWrapRegistryKey(
    _Out_ PREGISTRYKEY *OutRegistryKey,
    _In_opt_ PUNKNOWN OuterUnknown,
    _In_ HANDLE Key);

/* What every port driver here offers to the adapter code besides its public interfaces */
DECLARE_INTERFACE_(IPcpPort, IUnknown)
{
    DEFINE_ABSTRACT_UNKNOWN()

    STDMETHOD_(const PCFILTER_DESCRIPTOR *, GetFilterDescriptor)(THIS) PURE;
    STDMETHOD_(const GUID *, GetCategories)(THIS_ _Out_ PULONG Count) PURE;
    STDMETHOD_(NTSTATUS, CreateFilter)(THIS_ _In_ PIRP Irp) PURE;

    /* Streams do not move while the device is not in its working state, or once it is gone */
    STDMETHOD_(VOID, PowerChange)(THIS_ _In_ POWER_STATE State) PURE;
    STDMETHOD_(VOID, StopStreams)(THIS) PURE;
};

extern const GUID IID_IPcpPort;

typedef struct _PCP_INTERFACE
{
    LIST_ENTRY ListEntry;
    UNICODE_STRING Link;
    BOOLEAN Enabled;
} PCP_INTERFACE, *PPCP_INTERFACE;

typedef struct _PCP_DEVICE PCP_DEVICE, *PPCP_DEVICE;

typedef struct _PCP_SUBDEVICE
{
    LIST_ENTRY ListEntry;
    PPCP_DEVICE Device;
    IPcpPort *Port;
    PWSTR Name;
    LIST_ENTRY Interfaces;
} PCP_SUBDEVICE, *PPCP_SUBDEVICE;

/* One end of a connection is a pin of a port, or of a filter outside the driver that is known by its name */
typedef struct _PCP_CONNECTION_END
{
    IPcpPort *Port;
    UNICODE_STRING Name;
    ULONG Pin;
} PCP_CONNECTION_END, *PPCP_CONNECTION_END;

typedef struct _PCP_CONNECTION
{
    LIST_ENTRY ListEntry;
    PCP_CONNECTION_END From;
    PCP_CONNECTION_END To;
} PCP_CONNECTION, *PPCP_CONNECTION;

struct _PCP_DEVICE
{
    KSDEVICE_HEADER Header;
    PDEVICE_OBJECT DeviceObject;
    PDEVICE_OBJECT PhysicalDevice;
    PDEVICE_OBJECT LowerDevice;
    PCPFNSTARTDEVICE StartDevice;
    ULONG MaximumSubdevices;
    ULONG SubdevicesCount;
    IO_REMOVE_LOCK RemoveLock;

    /* Protects everything that the adapter driver registers */
    FAST_MUTEX Mutex;
    LIST_ENTRY Subdevices;
    LIST_ENTRY Connections;
    BOOLEAN Started;
    BOOLEAN InterfacesEnabled;

    KSPIN_LOCK TimeoutsLock;
    LIST_ENTRY Timeouts;
    BOOLEAN TimerReady;

    PADAPTERPOWERMANAGEMENT Power;
    IAdapterPowerManagement2 *Power2;
    IAdapterPowerManagement3 *Power3;
    IAdapterPnpManagement *Pnp;
    DEVICE_POWER_STATE PowerState;
    SYSTEM_POWER_STATE SystemState;
    DEVICE_POWER_STATE PowerMap[PowerSystemMaximum];
    WORK_QUEUE_ITEM PowerItem;
    PIRP PowerIrp;
    PIO_WORKITEM WakeWork;
};

/* ks.sys owns the first pointer; adapter drivers read the third and the fourth, and own the fifth to the eighth */
typedef struct _PCP_EXTENSION
{
    KSDEVICE_HEADER Header;
    PPCP_DEVICE Device;
    PDEVICE_OBJECT PhysicalDevice;
    PCPFNSTARTDEVICE StartDevice;
    PVOID DriverUse[4];
} PCP_EXTENSION, *PPCP_EXTENSION;

C_ASSERT(sizeof(PCP_EXTENSION) <= PORT_CLASS_DEVICE_EXTENSION_SIZE);
C_ASSERT(FIELD_OFFSET(PCP_EXTENSION, PhysicalDevice) == 2 * sizeof(ULONG_PTR));
C_ASSERT(FIELD_OFFSET(PCP_EXTENSION, StartDevice) == 3 * sizeof(ULONG_PTR));
C_ASSERT(FIELD_OFFSET(PCP_EXTENSION, DriverUse) == 4 * sizeof(ULONG_PTR));

FORCEINLINE
PPCP_DEVICE
PcpDevice(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PPCP_DEVICE Device = static_cast<PPCP_EXTENSION>(DeviceObject->DeviceExtension)->Device;

    ASSERT(Device != NULL);
    ASSERT(Device->DeviceObject == DeviceObject);
    return Device;
}

/* adapter.cpp */
NTSTATUS
PcpCompleteIrp(
    _In_ PIRP Irp,
    _In_ NTSTATUS Status);

VOID
PcpAcquireDevice(
    _Inout_ PPCP_DEVICE Device);

VOID
PcpReleaseDevice(
    _Inout_ PPCP_DEVICE Device);

NTSTATUS
PcpUnregisterSubdevice(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PUNKNOWN Unknown);

/* A NULL port or name stands for the other kind of end */
NTSTATUS
PcpUnregisterConnection(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_opt_ PUNKNOWN FromUnknown,
    _In_opt_ PUNICODE_STRING FromString,
    _In_ ULONG FromPin,
    _In_opt_ PUNKNOWN ToUnknown,
    _In_opt_ PUNICODE_STRING ToString,
    _In_ ULONG ToPin);

/* The name of the filter and the pin that a pin of the port is wired to; the caller frees the name */
NTSTATUS
PcpFindConnection(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ IPcpPort *Port,
    _In_ ULONG PinId,
    _Out_ PUNICODE_STRING Name,
    _Out_ PULONG OtherPin);

/* power.cpp */
NTSTATUS
PcpDispatchPower(
    _In_ PPCP_DEVICE Device,
    _In_ PIRP Irp);

NTSTATUS
PcpQueryCapabilities(
    _In_ PPCP_DEVICE Device,
    _In_ PIRP Irp);

/* The header names this interface only for systems before NT6 */
static const GUID PcpSlaveInterface = { 0x22C6AC62, 0x851B, 0x11D0, { 0x9A, 0x7F, 0x00, 0xAA, 0x00, 0x38, 0xAC, 0xFE } };

#undef INTERFACE
#define INTERFACE IPcpDmaChannelSlave
DECLARE_INTERFACE_(IPcpDmaChannelSlave, IDmaChannel)
{
    DEFINE_ABSTRACT_UNKNOWN()
    DEFINE_ABSTRACT_DMACHANNEL()
    STDMETHOD_(NTSTATUS, Start)(THIS_ _In_ ULONG MapSize, _In_ BOOLEAN WriteToDevice) PURE;
    STDMETHOD_(NTSTATUS, Stop)(THIS) PURE;
    STDMETHOD_(ULONG, ReadCounter)(THIS) PURE;
    STDMETHOD_(NTSTATUS, WaitForTC)(THIS_ _In_ ULONG Timeout) PURE;
};
#undef INTERFACE

/* dma.cpp */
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
    _In_ ULONG DmaPort);

NTSTATUS
PcpDescribeSlave(
    _Out_ PDEVICE_DESCRIPTION Description,
    _In_opt_ PRESOURCELIST ResourceList,
    _In_ ULONG DmaIndex,
    _In_ ULONG MaximumLength,
    _In_ BOOLEAN DemandMode,
    _In_ DMA_SPEED DmaSpeed);
