/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Component object interfaces of the AVStream objects
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "avstream.h"
#include <ksi.h>

#define KSAV_INTERFACE_TAG 'tIsK'

static const GUID KspIidUnknown = { 0x00000000, 0x0000, 0x0000, { 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };
static const GUID KspIidControl = { 0x28F54685, 0x06FD, 0x11D2, { 0xB2, 0x7A, 0x00, 0xA0, 0xC9, 0x22, 0x31, 0x96 } };
static const GUID KspIidDeviceFunctions = { 0xE234F2E2, 0xBD69, 0x4F8C, { 0xB3, 0xF2, 0x7C, 0xD7, 0x9E, 0xD4, 0x66, 0xBD } };

/* IKsControl */
typedef struct _KSAV_CONTROL_TABLE
{
    KSAV_UNKNOWN_TABLE Unknown;
    NTSTATUS (NTAPI *KsProperty)(_In_ PVOID This, _In_ PKSPROPERTY Property, _In_ ULONG PropertyLength, _Inout_ PVOID Data,
                                 _In_ ULONG DataLength, _Out_ PULONG BytesReturned);
    NTSTATUS (NTAPI *KsMethod)(_In_ PVOID This, _In_ PKSMETHOD Method, _In_ ULONG MethodLength, _Inout_ PVOID Data,
                               _In_ ULONG DataLength, _Out_ PULONG BytesReturned);
    NTSTATUS (NTAPI *KsEvent)(_In_ PVOID This, _In_opt_ PKSEVENT Event, _In_ ULONG EventLength, _Inout_ PVOID Data,
                              _In_ ULONG DataLength, _Out_ PULONG BytesReturned);
} KSAV_CONTROL_TABLE;

/* IKsDeviceFunctions */
typedef struct _KSAV_DEVICE_TABLE
{
    KSAV_UNKNOWN_TABLE Unknown;
    NTSTATUS (NTAPI *RegisterAdapterObjectEx)(_In_ PVOID This, _In_ PADAPTER_OBJECT AdapterObject, _In_ PDEVICE_DESCRIPTION Description,
                                              _In_ ULONG MapRegisters, _In_ ULONG MaximumMapping, _In_ ULONG MappingStride);
} KSAV_DEVICE_TABLE;

/* IKsReferenceClock */
typedef struct _KSAV_CLOCK_TABLE
{
    KSAV_UNKNOWN_TABLE Unknown;
    LONGLONG (NTAPI *GetTime)(_In_ PVOID This);
    LONGLONG (NTAPI *GetPhysicalTime)(_In_ PVOID This);
    LONGLONG (NTAPI *GetCorrelatedTime)(_In_ PVOID This, _Out_ PLONGLONG SystemTime);
    LONGLONG (NTAPI *GetCorrelatedPhysicalTime)(_In_ PVOID This, _Out_ PLONGLONG SystemTime);
    NTSTATUS (NTAPI *GetResolution)(_In_ PVOID This, _Out_ PKSRESOLUTION Resolution);
    NTSTATUS (NTAPI *GetState)(_In_ PVOID This, _Out_ PKSSTATE State);
} KSAV_CLOCK_TABLE;

/* An interface to a file object that is not ours, or to a clock */
typedef struct _KSAV_REMOTE
{
    KSAV_UNKNOWN Unknown;
    LONG References;
    PFILE_OBJECT FileObject;
    PKSIDEFAULTCLOCK Clock;
    KSCLOCK_FUNCTIONTABLE Functions;
} KSAV_REMOTE, *PKSAV_REMOTE;

static
NTSTATUS
KspControlFile(
    _In_opt_ PFILE_OBJECT FileObject,
    _In_ ULONG IoControl,
    _In_reads_bytes_opt_(InSize) PVOID In,
    _In_ ULONG InSize,
    _Inout_updates_bytes_opt_(OutSize) PVOID Out,
    _In_ ULONG OutSize,
    _Out_ PULONG BytesReturned)
{
    *BytesReturned = 0;
    if (FileObject == NULL)
        return STATUS_DEVICE_NOT_CONNECTED;
    return KsSynchronousIoControlDevice(FileObject, KernelMode, IoControl, In, InSize, Out, OutSize, BytesReturned);
}

static
NTSTATUS
KspControlEvent(
    _In_opt_ PFILE_OBJECT FileObject,
    _In_opt_ PKSEVENT Event,
    _In_ ULONG EventLength,
    _Inout_ PVOID Data,
    _In_ ULONG DataLength,
    _Out_ PULONG BytesReturned)
{
    if (Event == NULL)
        return KspControlFile(FileObject, IOCTL_KS_DISABLE_EVENT, Data, DataLength, NULL, 0, BytesReturned);
    return KspControlFile(FileObject, IOCTL_KS_ENABLE_EVENT, Event, EventLength, Data, DataLength, BytesReturned);
}

/* The interface of an object is the first member of the object */
static
ULONG
NTAPI
KspObjectAddRef(
    _In_ PVOID This)
{
    PKSAV_OBJECT Object = This;
    LONG References = InterlockedIncrement(&Object->References);

    ASSERT(References > 1);
    return References;
}

static
ULONG
NTAPI
KspObjectRelease(
    _In_ PVOID This)
{
    PKSAV_OBJECT Object = This;
    LONG References = ReadNoFence(&Object->References);

    KspDereferenceAvObject(Object);
    return References - 1;
}

static
NTSTATUS
NTAPI
KspObjectQueryInterface(
    _In_ PVOID This,
    _In_ const GUID *InterfaceId,
    _Outptr_ PVOID *Interface)
{
    PKSAV_OBJECT Object = This;
    BOOLEAN Known;

    ASSERT(Object->Signature == KSAV_OBJECT_SIGNATURE);
    Known = IsEqualGUID(InterfaceId, &KspIidUnknown);
    if (Object->Type == KsObjectTypeDevice)
        Known = Known || IsEqualGUID(InterfaceId, &KspIidDeviceFunctions);
    if (Object->Type == KsObjectTypeFilter || Object->Type == KsObjectTypePin)
        Known = Known || IsEqualGUID(InterfaceId, &KspIidControl);
    if (Known)
    {
        KspObjectAddRef(Object);
        *Interface = Object;
        return STATUS_SUCCESS;
    }
    if (Object->Client != NULL)
        return Object->Client->Table->QueryInterface(Object->Client, InterfaceId, Interface);
    *Interface = NULL;
    return STATUS_NOINTERFACE;
}

static
PFILE_OBJECT
KspObjectFile(
    _In_ PKSAV_OBJECT Object)
{
    ASSERT(Object->Type == KsObjectTypeFilter || Object->Type == KsObjectTypePin);
    if (Object->Type == KsObjectTypePin)
        return KspPin(KspPublic(Object))->FileObject;
    return KspFilter(KspPublic(Object))->FileObject;
}

static
NTSTATUS
NTAPI
KspObjectProperty(
    _In_ PVOID This,
    _In_ PKSPROPERTY Property,
    _In_ ULONG PropertyLength,
    _Inout_ PVOID Data,
    _In_ ULONG DataLength,
    _Out_ PULONG BytesReturned)
{
    return KspControlFile(KspObjectFile(This), IOCTL_KS_PROPERTY, Property, PropertyLength, Data, DataLength, BytesReturned);
}

static
NTSTATUS
NTAPI
KspObjectMethod(
    _In_ PVOID This,
    _In_ PKSMETHOD Method,
    _In_ ULONG MethodLength,
    _Inout_ PVOID Data,
    _In_ ULONG DataLength,
    _Out_ PULONG BytesReturned)
{
    return KspControlFile(KspObjectFile(This), IOCTL_KS_METHOD, Method, MethodLength, Data, DataLength, BytesReturned);
}

static
NTSTATUS
NTAPI
KspObjectEvent(
    _In_ PVOID This,
    _In_opt_ PKSEVENT Event,
    _In_ ULONG EventLength,
    _Inout_ PVOID Data,
    _In_ ULONG DataLength,
    _Out_ PULONG BytesReturned)
{
    return KspControlEvent(KspObjectFile(This), Event, EventLength, Data, DataLength, BytesReturned);
}

static
NTSTATUS
NTAPI
KspRegisterAdapterEx(
    _In_ PVOID This,
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ PDEVICE_DESCRIPTION Description,
    _In_ ULONG MapRegisters,
    _In_ ULONG MaximumMapping,
    _In_ ULONG MappingStride)
{
    UNREFERENCED_PARAMETER(Description);
    UNREFERENCED_PARAMETER(MapRegisters);

    KsDeviceRegisterAdapterObject(KspPublic(This), AdapterObject, MaximumMapping, MappingStride);
    return STATUS_SUCCESS;
}

static const KSAV_UNKNOWN_TABLE KspFactoryTable =
{
    KspObjectQueryInterface, KspObjectAddRef, KspObjectRelease
};

static const KSAV_CONTROL_TABLE KspControlTable =
{
    { KspObjectQueryInterface, KspObjectAddRef, KspObjectRelease }, KspObjectProperty, KspObjectMethod, KspObjectEvent
};

static const KSAV_DEVICE_TABLE KspDeviceTable =
{
    { KspObjectQueryInterface, KspObjectAddRef, KspObjectRelease }, KspRegisterAdapterEx
};

C_ASSERT(FIELD_OFFSET(KSAV_OBJECT, Unknown) == 0);

VOID
KspInitializeUnknown(
    _Inout_ PKSAV_OBJECT Object)
{
    if (Object->Type == KsObjectTypeDevice)
        Object->Unknown.Table = &KspDeviceTable.Unknown;
    else if (Object->Type == KsObjectTypeFilterFactory)
        Object->Unknown.Table = &KspFactoryTable;
    else
        Object->Unknown.Table = &KspControlTable.Unknown;
}

PVOID
NTAPI
KsGetOuterUnknown(
    _In_ PVOID Object)
{
    return &KspObject(Object)->Unknown;
}

PVOID
NTAPI
KsRegisterAggregatedClientUnknown(
    _In_ PVOID Object,
    _In_ PVOID ClientUnknown)
{
    PKSAV_OBJECT Outer = KspObject(Object);
    PKSAV_UNKNOWN Client = ClientUnknown, Old;

    PAGED_CODE();
    Client->Table->AddRef(Client);
    Old = InterlockedExchangePointer((PVOID *)&Outer->Client, Client);
    if (Old != NULL)
        Old->Table->Release(Old);
    return &Outer->Unknown;
}

/* Interfaces that send requests to a file object */
static
ULONG
NTAPI
KspRemoteAddRef(
    _In_ PVOID This)
{
    PKSAV_REMOTE Remote = This;
    LONG References = InterlockedIncrement(&Remote->References);

    ASSERT(References > 1);
    return References;
}

static
ULONG
NTAPI
KspRemoteRelease(
    _In_ PVOID This)
{
    PKSAV_REMOTE Remote = This;
    LONG References = InterlockedDecrement(&Remote->References);

    ASSERT(References >= 0);
    if (References != 0)
        return References;
    if (Remote->Clock != NULL)
        KspReleaseClock(Remote->Clock);
    if (Remote->FileObject != NULL)
        ObDereferenceObject(Remote->FileObject);
    ExFreePoolWithTag(Remote, KSAV_INTERFACE_TAG);
    return 0;
}

static
const KSAV_UNKNOWN_TABLE *
KspRemoteControlTable(VOID);

static
NTSTATUS
NTAPI
KspRemoteQueryInterface(
    _In_ PVOID This,
    _In_ const GUID *InterfaceId,
    _Outptr_ PVOID *Interface)
{
    PKSAV_REMOTE Remote = This;

    *Interface = NULL;
    if (!IsEqualGUID(InterfaceId, &KspIidUnknown) &&
        (Remote->Unknown.Table != KspRemoteControlTable() || !IsEqualGUID(InterfaceId, &KspIidControl)))
    {
        return STATUS_NOINTERFACE;
    }
    KspRemoteAddRef(Remote);
    *Interface = Remote;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
KspRemoteProperty(
    _In_ PVOID This,
    _In_ PKSPROPERTY Property,
    _In_ ULONG PropertyLength,
    _Inout_ PVOID Data,
    _In_ ULONG DataLength,
    _Out_ PULONG BytesReturned)
{
    return KspControlFile(((PKSAV_REMOTE)This)->FileObject, IOCTL_KS_PROPERTY, Property, PropertyLength, Data, DataLength, BytesReturned);
}

static
NTSTATUS
NTAPI
KspRemoteMethod(
    _In_ PVOID This,
    _In_ PKSMETHOD Method,
    _In_ ULONG MethodLength,
    _Inout_ PVOID Data,
    _In_ ULONG DataLength,
    _Out_ PULONG BytesReturned)
{
    return KspControlFile(((PKSAV_REMOTE)This)->FileObject, IOCTL_KS_METHOD, Method, MethodLength, Data, DataLength, BytesReturned);
}

static
NTSTATUS
NTAPI
KspRemoteEvent(
    _In_ PVOID This,
    _In_opt_ PKSEVENT Event,
    _In_ ULONG EventLength,
    _Inout_ PVOID Data,
    _In_ ULONG DataLength,
    _Out_ PULONG BytesReturned)
{
    return KspControlEvent(((PKSAV_REMOTE)This)->FileObject, Event, EventLength, Data, DataLength, BytesReturned);
}

static const KSAV_CONTROL_TABLE KspRemoteTable =
{
    { KspRemoteQueryInterface, KspRemoteAddRef, KspRemoteRelease }, KspRemoteProperty, KspRemoteMethod, KspRemoteEvent
};

static
const KSAV_UNKNOWN_TABLE *
KspRemoteControlTable(VOID)
{
    return &KspRemoteTable.Unknown;
}

static
PKSAV_REMOTE
KspCreateRemote(
    _In_ const KSAV_UNKNOWN_TABLE *Table,
    _In_opt_ PFILE_OBJECT FileObject)
{
    PKSAV_REMOTE Remote = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Remote), KSAV_INTERFACE_TAG);

    if (Remote == NULL)
        return NULL;
    RtlZeroMemory(Remote, sizeof(*Remote));
    Remote->Unknown.Table = Table;
    Remote->References = 1;
    Remote->FileObject = FileObject;
    if (FileObject != NULL)
        ObReferenceObject(FileObject);
    return Remote;
}

/* Two AVStream objects talk directly; anything else is reached through its file object */
static
NTSTATUS
KspQueryFile(
    _In_opt_ PFILE_OBJECT FileObject,
    _In_opt_ PKSAV_OBJECT Object,
    _In_ const GUID *InterfaceId,
    _Out_ PVOID *Interface)
{
    PKSAV_REMOTE Remote;
    NTSTATUS Status;

    *Interface = NULL;
    if (Object != NULL)
        return Object->Unknown.Table->QueryInterface(&Object->Unknown, InterfaceId, Interface);
    if (FileObject == NULL)
        return STATUS_NOINTERFACE;
    Remote = KspCreateRemote(&KspRemoteTable.Unknown, FileObject);
    if (Remote == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = KspRemoteQueryInterface(Remote, InterfaceId, Interface);
    KspRemoteRelease(Remote);
    return Status;
}

NTSTATUS
NTAPI
KsPinGetConnectedPinInterface(
    _In_ PKSPIN Pin,
    _In_ const GUID *InterfaceId,
    _Out_ PVOID *Interface)
{
    PKSAV_PIN Source = KspPin(Pin);

    PAGED_CODE();
    return KspQueryFile(Source->Connection.File, Source->Connection.Pin != NULL ? &Source->Connection.Pin->Object : NULL, InterfaceId, Interface);
}

NTSTATUS
NTAPI
KsPinGetConnectedFilterInterface(
    _In_ PKSPIN Pin,
    _In_ const GUID *InterfaceId,
    _Out_ PVOID *Interface)
{
    PKSAV_PIN Source = KspPin(Pin);
    PFILE_OBJECT FilterFile = Source->Connection.File != NULL ? Source->Connection.File->RelatedFileObject : NULL;

    PAGED_CODE();
    return KspQueryFile(FilterFile, Source->Connection.Pin != NULL ? &Source->Connection.Pin->Filter->Object : NULL, InterfaceId, Interface);
}

static
NTSTATUS
NTAPI
KspClockQueryInterface(
    _In_ PVOID This,
    _In_ const GUID *InterfaceId,
    _Outptr_ PVOID *Interface)
{
    *Interface = NULL;
    if (!IsEqualGUID(InterfaceId, &KspIidUnknown))
        return STATUS_NOINTERFACE;
    KspRemoteAddRef(This);
    *Interface = This;
    return STATUS_SUCCESS;
}

static
LONGLONG
NTAPI
KspClockGetTime(
    _In_ PVOID This)
{
    PKSAV_REMOTE Remote = This;
    LONGLONG Physical;

    if (Remote->Clock != NULL)
        return KspClockTime(Remote->Clock, &Physical);
    return Remote->Functions.GetTime(Remote->FileObject);
}

static
LONGLONG
NTAPI
KspClockGetPhysicalTime(
    _In_ PVOID This)
{
    PKSAV_REMOTE Remote = This;
    LONGLONG Physical;

    if (Remote->Clock == NULL)
        return Remote->Functions.GetPhysicalTime(Remote->FileObject);
    KspClockTime(Remote->Clock, &Physical);
    return Physical;
}

static
LONGLONG
NTAPI
KspClockGetCorrelatedTime(
    _In_ PVOID This,
    _Out_ PLONGLONG SystemTime)
{
    PKSAV_REMOTE Remote = This;

    if (Remote->Clock != NULL)
        return KspClockTime(Remote->Clock, SystemTime);
    return Remote->Functions.GetCorrelatedTime(Remote->FileObject, SystemTime);
}

static
LONGLONG
NTAPI
KspClockGetCorrelatedPhysicalTime(
    _In_ PVOID This,
    _Out_ PLONGLONG SystemTime)
{
    PKSAV_REMOTE Remote = This;
    LONGLONG Physical;

    if (Remote->Clock == NULL)
        return Remote->Functions.GetCorrelatedPhysicalTime(Remote->FileObject, SystemTime);
    KspClockTime(Remote->Clock, &Physical);
    *SystemTime = Physical;
    return Physical;
}

static
NTSTATUS
KspQueryClock(
    _In_ PFILE_OBJECT FileObject,
    _In_ ULONG Id,
    _Out_writes_bytes_(Size) PVOID Value,
    _In_ ULONG Size)
{
    KSPROPERTY Property;
    ULONG BytesReturned;

    Property.Set = KSPROPSETID_Clock;
    Property.Id = Id;
    Property.Flags = KSPROPERTY_TYPE_GET;
    return KsSynchronousIoControlDevice(FileObject, KernelMode, IOCTL_KS_PROPERTY, &Property, sizeof(Property), Value, Size, &BytesReturned);
}

static
NTSTATUS
NTAPI
KspClockGetResolution(
    _In_ PVOID This,
    _Out_ PKSRESOLUTION Resolution)
{
    PKSAV_REMOTE Remote = This;

    if (Remote->Clock == NULL)
        return KspQueryClock(Remote->FileObject, KSPROPERTY_CLOCK_RESOLUTION, Resolution, sizeof(*Resolution));
    *Resolution = Remote->Clock->Resolution;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
KspClockGetState(
    _In_ PVOID This,
    _Out_ PKSSTATE State)
{
    PKSAV_REMOTE Remote = This;

    if (Remote->Clock == NULL)
        return KspQueryClock(Remote->FileObject, KSPROPERTY_CLOCK_STATE, State, sizeof(*State));
    *State = KsGetDefaultClockState(Remote->Clock);
    return STATUS_SUCCESS;
}

static const KSAV_CLOCK_TABLE KspClockTable =
{
    { KspClockQueryInterface, KspRemoteAddRef, KspRemoteRelease }, KspClockGetTime, KspClockGetPhysicalTime,
    KspClockGetCorrelatedTime, KspClockGetCorrelatedPhysicalTime, KspClockGetResolution, KspClockGetState
};

NTSTATUS
NTAPI
KsPinGetReferenceClockInterface(
    _In_ PKSPIN Pin,
    _Out_ PVOID *Interface)
{
    PKSAV_PIN Source = KspPin(Pin);
    PKSAV_REMOTE Remote;
    NTSTATUS Status;

    PAGED_CODE();
    *Interface = NULL;
    if (Source->ClockFile == NULL && Source->Clock == NULL)
        return STATUS_DEVICE_NOT_READY;

    Remote = KspCreateRemote(&KspClockTable.Unknown, Source->ClockFile);
    if (Remote == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    if (Source->ClockFile != NULL)
    {
        Status = KspQueryClock(Source->ClockFile, KSPROPERTY_CLOCK_FUNCTIONTABLE, &Remote->Functions, sizeof(Remote->Functions));
        if (!NT_SUCCESS(Status))
        {
            KspRemoteRelease(Remote);
            return Status;
        }
    }
    else
    {
        Remote->Clock = KspReferenceClock(Source->Clock);
    }
    *Interface = Remote;
    return STATUS_SUCCESS;
}

VOID
NTAPI
KsPinSetPinClockTime(
    _In_ PKSPIN Pin,
    _In_ LONGLONG Time)
{
    PKSAV_PIN Source = KspPin(Pin);

    PAGED_CODE();
    if (Source->Clock != NULL)
        KsSetDefaultClockTime(Source->Clock, Time);
}
