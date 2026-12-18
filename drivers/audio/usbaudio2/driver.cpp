/*
 * PROJECT:     LiberNT USB Audio Class 2 Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start and stop of a device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbaudio2.hpp"

/* The third pointer of the device extension of port class devices is the physical device object. The adapter driver owns the fifth to the eighth one */
#define EXTENSION_PHYSICAL 2
#define EXTENSION_FUNCTION 4
#define EXTENSION_LOWER 5

/* One filter for the controls and one for the streams */
#define SUBDEVICES 2

PVOID
__cdecl
operator new(
    size_t Size,
    POOL_TYPE PoolType,
    ULONG Tag) noexcept
{
    return ExAllocatePoolZero(PoolType, Size, Tag);
}

void
__cdecl
operator delete(
    PVOID Memory) noexcept
{
    if (Memory != NULL)
        ExFreePoolWithTag(Memory, UA_TAG);
}

void
__cdecl
operator delete(
    PVOID Memory,
    size_t Size) noexcept
{
    UNREFERENCED_PARAMETER(Size);
    operator delete(Memory);
}

static
PVOID *
DriverExtension(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    return static_cast<PVOID *>(DeviceObject->DeviceExtension);
}

#pragma code_seg("PAGE")

STDMETHODIMP
CFunction::NonDelegatingQueryInterface(
    _In_ REFIID InterfaceId,
    _COM_Outptr_ PVOID *Object)
{
    PAGED_CODE();
    *Object = NULL;
    if (!IsEqualGUIDAligned(InterfaceId, IID_IUnknown))
        return STATUS_INVALID_PARAMETER;
    *Object = static_cast<PUNKNOWN>(this);
    static_cast<PUNKNOWN>(*Object)->AddRef();
    return STATUS_SUCCESS;
}

CFunction::~CFunction()
{
    PAGED_CODE();
    ASSERT(m_Streams == 0);
    if (m_Topology != NULL)
        ExFreePoolWithTag(m_Topology, 'duAU');
    if (m_Usb != NULL)
        UaCloseDevice(m_Usb);
}

NTSTATUS
CFunction::Open(
    _In_ PDEVICE_OBJECT PhysicalDevice,
    _In_ PDEVICE_OBJECT Lower)
{
    NTSTATUS Status;

    PAGED_CODE();
    m_PhysicalDevice = PhysicalDevice;
    KeInitializeMutex(&m_Mutex, 0);
    Status = UaOpenDevice(Lower, &m_Usb);
    if (!NT_SUCCESS(Status))
        return Status;
    return UaCreateTopology(m_Usb->Function, 0, IsOffered, &m_Topology);
}

NTSTATUS
CFunction::HoldRate(
    _In_ ULONG Rate)
{
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();
    KeWaitForSingleObject(&m_Mutex, Executive, KernelMode, FALSE, NULL);
    if (m_Streams != 0 && m_Rate != Rate)
        Status = STATUS_DEVICE_BUSY;
    else
        m_Streams++;
    if (NT_SUCCESS(Status))
        m_Rate = Rate;
    KeReleaseMutex(&m_Mutex, FALSE);
    return Status;
}

VOID
CFunction::ReleaseRate()
{
    PAGED_CODE();
    KeWaitForSingleObject(&m_Mutex, Executive, KernelMode, FALSE, NULL);
    ASSERT(m_Streams != 0);
    m_Streams--;
    KeReleaseMutex(&m_Mutex, FALSE);
}

/* Makes a port for a miniport driver and shows both as a filter */
static
NTSTATUS
InstallSubdevice(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ CFunction *Function,
    _In_ PWSTR Name,
    _In_ REFGUID PortClass,
    _In_ PUNKNOWN Miniport,
    _In_ PRESOURCELIST ResourceList,
    _Outptr_ PUNKNOWN *PortUnknown)
{
    PPCFILTER_DESCRIPTOR Description;
    PMINIPORT Filter = NULL;
    PPORT Port = NULL;
    NTSTATUS Status;

    PAGED_CODE();
    *PortUnknown = NULL;
    Status = Miniport->QueryInterface(IID_IMiniport, reinterpret_cast<PVOID *>(&Filter));
    if (!NT_SUCCESS(Status))
        return Status;
    Status = Filter->GetDescription(&Description);
    if (NT_SUCCESS(Status))
        UaNameInterfaces(Function->Usb(), Function->PhysicalDevice(), Name, Description->Categories, Description->CategoryCount);
    Filter->Release();
    Status = PcNewPort(&Port, PortClass);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = Port->Init(DeviceObject, Irp, Miniport, NULL, ResourceList);
    if (NT_SUCCESS(Status))
        Status = PcRegisterSubdevice(DeviceObject, Name, Port);
    if (NT_SUCCESS(Status))
        Status = Port->QueryInterface(IID_IUnknown, reinterpret_cast<PVOID *>(PortUnknown));
    Port->Release();
    return Status;
}

/* Shows where the streams go into the topology and where they come out of it */
static
NTSTATUS
ConnectFilters(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ const UA_TOPOLOGY *Topology,
    _In_ PUNKNOWN TopologyPort,
    _In_ PUNKNOWN WavePort)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG i, Stream = 0;

    PAGED_CODE();
    for (i = 0; NT_SUCCESS(Status) && i < Topology->PinCount; i++)
    {
        if (Topology->Pins[i].Kind != UaPinSound)
            continue;
        if (Topology->Pins[i].In)
            Status = PcRegisterPhysicalConnection(DeviceObject, WavePort, INNER_PIN(Stream), TopologyPort, i);
        else
            Status = PcRegisterPhysicalConnection(DeviceObject, TopologyPort, i, WavePort, INNER_PIN(Stream));
        Stream++;
    }
    return Status;
}

static
NTSTATUS
InstallFilters(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ CFunction *Function,
    _In_ PRESOURCELIST ResourceList)
{
    WCHAR TopologyName[] = L"Topology", WaveName[] = L"Wave";
    PUNKNOWN Miniport, TopologyPort = NULL, WavePort = NULL;
    NTSTATUS Status;

    PAGED_CODE();
    Status = CreateTopologyMiniport(Function, &Miniport);
    if (NT_SUCCESS(Status))
    {
        Status = InstallSubdevice(DeviceObject, Irp, Function, TopologyName, CLSID_PortTopology, Miniport, ResourceList, &TopologyPort);
        Miniport->Release();
    }
    if (NT_SUCCESS(Status))
        Status = CreateWaveMiniport(Function, &Miniport);
    if (NT_SUCCESS(Status))
    {
        Status = InstallSubdevice(DeviceObject, Irp, Function, WaveName, CLSID_PortWaveRT, Miniport, ResourceList, &WavePort);
        Miniport->Release();
    }
    if (NT_SUCCESS(Status))
        Status = ConnectFilters(DeviceObject, Function->Topology(), TopologyPort, WavePort);
    if (WavePort != NULL)
        WavePort->Release();
    if (TopologyPort != NULL)
        TopologyPort->Release();
    return Status;
}

static
NTSTATUS
NTAPI
StartDevice(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PRESOURCELIST ResourceList)
{
    PVOID *Extension = DriverExtension(DeviceObject);
    CFunction *Function;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Extension[EXTENSION_FUNCTION] == NULL);
    Function = new (NonPagedPoolNx, UA_TAG) CFunction(NULL);
    if (Function == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Function->AddRef();
    Status = Function->Open(static_cast<PDEVICE_OBJECT>(Extension[EXTENSION_PHYSICAL]), static_cast<PDEVICE_OBJECT>(Extension[EXTENSION_LOWER]));
    if (!NT_SUCCESS(Status))
    {
        Function->Release();
        return Status;
    }

    /* The removal of the device gives this reference back, after a start that failed too */
    Extension[EXTENSION_FUNCTION] = Function;
    return InstallFilters(DeviceObject, Irp, Function, ResourceList);
}

static
NTSTATUS
NTAPI
AddDevice(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDEVICE_OBJECT PhysicalDeviceObject)
{
    PDEVICE_OBJECT Lower, DeviceObject;
    NTSTATUS Status;

    PAGED_CODE();

    /* The port class device goes on top of this one, which takes the requests for the device */
    Lower = IoGetAttachedDeviceReference(PhysicalDeviceObject);
    Status = PcAddAdapterDevice(DriverObject, PhysicalDeviceObject, StartDevice, SUBDEVICES, 0);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(Lower);
        return Status;
    }
    DeviceObject = IoGetAttachedDeviceReference(PhysicalDeviceObject);
    ASSERT(DeviceObject->DriverObject == DriverObject);
    DriverExtension(DeviceObject)[EXTENSION_LOWER] = Lower;
    ObDereferenceObject(DeviceObject);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
DispatchPnp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    const UCHAR MinorFunction = IoGetCurrentIrpStackLocation(Irp)->MinorFunction;
    PVOID *Extension = DriverExtension(DeviceObject);
    CFunction *Function = NULL;
    PDEVICE_OBJECT Lower = NULL;
    NTSTATUS Status;

    PAGED_CODE();
    switch (MinorFunction)
    {
        case IRP_MN_SURPRISE_REMOVAL:
            if (Extension[EXTENSION_FUNCTION] != NULL)
                static_cast<CFunction *>(Extension[EXTENSION_FUNCTION])->Leave();
            break;

        case IRP_MN_REMOVE_DEVICE:
            Lower = static_cast<PDEVICE_OBJECT>(Extension[EXTENSION_LOWER]);
            __fallthrough;

        case IRP_MN_STOP_DEVICE:
            Function = static_cast<CFunction *>(Extension[EXTENSION_FUNCTION]);
            Extension[EXTENSION_FUNCTION] = NULL;
            break;
    }

    /* The device object is gone after its removal. The function stays until its last stream is gone */
    Status = PcDispatchIrp(DeviceObject, Irp);
    if (Function != NULL)
    {
        Function->Leave();
        Function->Release();
    }
    if (Lower != NULL)
        ObDereferenceObject(Lower);
    return Status;
}

#pragma code_seg("INIT")

EXTERN_C
NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    NTSTATUS Status;

    Status = PcInitializeAdapterDriver(DriverObject, RegistryPath, AddDevice);
    if (NT_SUCCESS(Status))
        DriverObject->MajorFunction[IRP_MJ_PNP] = DispatchPnp;
    return Status;
}

#pragma code_seg()
