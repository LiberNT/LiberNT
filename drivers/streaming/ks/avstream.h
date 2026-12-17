/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Private definitions of the AVStream objects
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "ksp.h"

typedef struct _KSAV_DEVICE KSAV_DEVICE, *PKSAV_DEVICE;
typedef struct _KSAV_FACTORY KSAV_FACTORY, *PKSAV_FACTORY;
typedef struct _KSAV_FILTER KSAV_FILTER, *PKSAV_FILTER;
typedef struct _KSAV_PIN KSAV_PIN, *PKSAV_PIN;
typedef struct _KSAV_QUEUE KSAV_QUEUE, *PKSAV_QUEUE;
typedef struct _KSAV_REQUESTER KSAV_REQUESTER, *PKSAV_REQUESTER;

/* Interfaces in the layout of the component object model; C has no base classes, so every table repeats the first three */
typedef struct _KSAV_UNKNOWN_TABLE
{
    NTSTATUS (NTAPI *QueryInterface)(_In_ PVOID This, _In_ const GUID *InterfaceId, _Outptr_ PVOID *Interface);
    ULONG (NTAPI *AddRef)(_In_ PVOID This);
    ULONG (NTAPI *Release)(_In_ PVOID This);
} KSAV_UNKNOWN_TABLE;

typedef struct _KSAV_UNKNOWN
{
    const KSAV_UNKNOWN_TABLE *Table;
} KSAV_UNKNOWN, *PKSAV_UNKNOWN;

#define KSAV_OBJECT_SIGNATURE 'bOvA'

/* What the file object of a filter, a pin or a topology node points to */
typedef struct _KSAV_FILE
{
    KSOBJECT_HEADER Header;
    struct _KSAV_OBJECT *Object;
    ULONG NodeId;
    PFILE_OBJECT ParentFile;
} KSAV_FILE, *PKSAV_FILE;

/* The structure the driver knows follows this one in memory */
typedef struct DECLSPEC_ALIGN(MEMORY_ALLOCATION_ALIGNMENT) _KSAV_OBJECT
{
    KSAV_UNKNOWN Unknown;
    ULONG Signature;
    KSOBJECTTYPE Type;
    LONG References;
    struct _KSAV_OBJECT *Parent;
    PKSAV_DEVICE Device;
    PLIST_ENTRY Siblings;
    LIST_ENTRY SiblingEntry;
    LIST_ENTRY Children;
    KSP_BAG Bag;
    KSPIN_LOCK EventsLock;
    LIST_ENTRY Events;
    PKSAV_UNKNOWN Client;
    KSAV_FILE File;
    WORK_QUEUE_ITEM FinishItem;
    PIRP FinishIrp;
} KSAV_OBJECT, *PKSAV_OBJECT;

FORCEINLINE
PKSAV_OBJECT
KspObject(
    _In_ PVOID Public)
{
    PKSAV_OBJECT Object = (PKSAV_OBJECT)Public - 1;

    ASSERT(Public != NULL);
    ASSERT(Object->Signature == KSAV_OBJECT_SIGNATURE);
    return Object;
}

FORCEINLINE
PVOID
KspPublic(
    _In_ PKSAV_OBJECT Object)
{
    ASSERT(Object->Signature == KSAV_OBJECT_SIGNATURE);
    return Object + 1;
}

struct _KSAV_DEVICE
{
    KSAV_OBJECT Object;
    KSDEVICE Public;
    PKSP_DEVICE_HEADER Header;
    FAST_MUTEX Mutex;
    KSP_BAG_TABLE Bags;
    DEVICE_POWER_STATE PowerMap[PowerSystemMaximum];

    /* Create requests wait here between the start of the device and the end of its post-start routine */
    KSPIN_LOCK CreatesLock;
    LIST_ENTRY Creates;
    BOOLEAN Accepting;
    BOOLEAN Starting;
    KEVENT StartDone;
    WORK_QUEUE_ITEM StartItem;
    WORK_QUEUE_ITEM PowerItem;
    PIRP PowerIrp;
    BUS_INTERFACE_STANDARD BusInterface;

    PADAPTER_OBJECT Adapter;
    ULONG MaximumMapping;
    ULONG MappingStride;
    KSDEVICE_THERMAL_DISPATCH Thermal;
};

typedef struct _KSAV_INTERFACE
{
    LIST_ENTRY ListEntry;
    GUID Class;
    UNICODE_STRING Link;
    BOOLEAN Enabled;
} KSAV_INTERFACE, *PKSAV_INTERFACE;

struct _KSAV_FACTORY
{
    KSAV_OBJECT Object;
    KSFILTERFACTORY Public;
    LONG Users;
    LIST_ENTRY Interfaces;
    BOOLEAN FreeOnStop;
    PFNKSFILTERFACTORYPOWER Sleep;
    PFNKSFILTERFACTORYPOWER Wake;
};

/*
 * What calls the process routine of a filter or of a pin, one thread at a time. Descriptors can be in pageable memory, so
 * what is needed at dispatch level is copied.
 */
typedef struct _KSAV_PROCESSOR
{
    KSGATE Gate;
    PKSAV_OBJECT Object;
    PFNKSPIN PinRoutine;
    PFNKSFILTERPROCESS FilterRoutine;
    FAST_MUTEX Mutex;
    ULONG Flags;
    LONG Missed;
    LONG Deferred;
    LONG Queued;
    EX_RUNDOWN_REF Rundown;
    WORK_QUEUE_ITEM WorkItem;
} KSAV_PROCESSOR, *PKSAV_PROCESSOR;

/* One condition of a gate; a condition that holds is an input that is on */
typedef struct _KSAV_INPUT
{
    PKSGATE Gate;
    BOOLEAN Or;
    BOOLEAN On;
} KSAV_INPUT, *PKSAV_INPUT;

typedef struct _KSAV_PIN_TYPE
{
    LIST_ENTRY Pins;
    ULONG Count;
    ULONG Ready;
    ULONG Running;
    KSAV_INPUT Necessary;
    KSAV_INPUT AnyRunning;
    KSGATE AnyFrames;
    PKSPROCESSPIN *ProcessPins;
    ULONG ProcessPinsCount;
    const KSAUTOMATION_TABLE *Automation;
} KSAV_PIN_TYPE, *PKSAV_PIN_TYPE;

struct _KSAV_FILTER
{
    KSAV_OBJECT Object;
    KSFILTER Public;
    PKSAV_FACTORY Factory;
    PFILE_OBJECT FileObject;
    FAST_MUTEX ControlMutex;
    ULONG PinTypesCount;
    PKSAV_PIN_TYPE *PinTypes;
    const KSAUTOMATION_TABLE *Automation;
    KSTOPOLOGY Topology;
    PVOID TopologyData;
    KSOBJECT_CREATE_ITEM CreateItems[2];
    KSAV_PROCESSOR Processor;
    PFNKSFILTERPOWER Sleep;
    PFNKSFILTERPOWER Wake;
    KSPROCESSPIN_INDEXENTRY *ProcessIndex;
    KSPIN_LOCK SplitLock;
};

/* What a source pin sends its frames to */
typedef struct _KSAV_CONNECTION
{
    PFILE_OBJECT File;
    PDEVICE_OBJECT Device;
    PKSAV_PIN Pin;
} KSAV_CONNECTION, *PKSAV_CONNECTION;

struct _KSAV_PIN
{
    KSAV_OBJECT Object;
    KSPIN Public;
    PKSAV_FILTER Filter;
    PKSAV_PIN_TYPE PinType;
    PFILE_OBJECT FileObject;
    KSOBJECT_CREATE_ITEM CreateItems[3];
    KSAV_PROCESSOR Processor;
    ULONG Flags;
    BOOLEAN StandardTransport;
    KSSTATE State;
    KSSTATE ProcessState;

    KSAV_INPUT StateInput;
    KSAV_INPUT FramesInput;
    PKSGATE AttachedGate;
    BOOLEAN AttachedOr;
    PKSAV_PIN CopySource;

    PKSAV_QUEUE Queue;
    PKSAV_REQUESTER Requester;
    KSPROCESSPIN ProcessPin;

    KSAV_CONNECTION Connection;
    PKSAV_PIN Source;
    PFILE_OBJECT AllocatorFile;
    PKSIDEFAULTCLOCK Clock;
    PFILE_OBJECT ClockFile;

    PFNKSPINHANDSHAKE Handshake;
    PFNKSPINFRAMERETURN FrameReturn;
    PFNKSPINIRPCOMPLETION IrpCompletion;
    PFNKSPINPOWER Sleep;
    PFNKSPINPOWER Wake;
};

C_ASSERT(FIELD_OFFSET(KSAV_DEVICE, Public) == sizeof(KSAV_OBJECT));
C_ASSERT(FIELD_OFFSET(KSAV_FACTORY, Public) == sizeof(KSAV_OBJECT));
C_ASSERT(FIELD_OFFSET(KSAV_FILTER, Public) == sizeof(KSAV_OBJECT));
C_ASSERT(FIELD_OFFSET(KSAV_PIN, Public) == sizeof(KSAV_OBJECT));

FORCEINLINE
PKSAV_DEVICE
KspDevice(
    _In_ PVOID Public)
{
    ASSERT(KspObject(Public)->Type == KsObjectTypeDevice);
    return CONTAINING_RECORD(Public, KSAV_DEVICE, Public);
}

FORCEINLINE
PKSAV_FACTORY
KspFactory(
    _In_ PVOID Public)
{
    ASSERT(KspObject(Public)->Type == KsObjectTypeFilterFactory);
    return CONTAINING_RECORD(Public, KSAV_FACTORY, Public);
}

FORCEINLINE
PKSAV_FILTER
KspFilter(
    _In_ PVOID Public)
{
    ASSERT(KspObject(Public)->Type == KsObjectTypeFilter);
    return CONTAINING_RECORD(Public, KSAV_FILTER, Public);
}

FORCEINLINE
PKSAV_PIN
KspPin(
    _In_ PVOID Public)
{
    ASSERT(KspObject(Public)->Type == KsObjectTypePin);
    return CONTAINING_RECORD(Public, KSAV_PIN, Public);
}

/* A driver that says nothing about the size of its headers takes the plain ones */
FORCEINLINE
ULONG
KspHeaderSize(
    _In_ const KSAV_PIN *Pin)
{
    return Pin->Public.StreamHeaderSize != 0 ? Pin->Public.StreamHeaderSize : sizeof(KSSTREAM_HEADER);
}

FORCEINLINE
PKSAV_DEVICE
KspDeviceFromObject(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    return KspDeviceHeader(DeviceObject)->AvDevice;
}

/* The mutexes of the objects cannot be acquired twice by one thread and leave the thread at passive level */
FORCEINLINE
VOID
KspAcquireMutex(
    _Inout_ PFAST_MUTEX Mutex)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Mutex->Owner != KeGetCurrentThread());
    KeEnterCriticalRegion();
    ExAcquireFastMutexUnsafe(Mutex);
}

FORCEINLINE
VOID
KspReleaseMutex(
    _Inout_ PFAST_MUTEX Mutex)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Mutex->Owner == KeGetCurrentThread());
    ExReleaseFastMutexUnsafe(Mutex);
    KeLeaveCriticalRegion();
}

FORCEINLINE
BOOLEAN
KspOwnsMutex(
    _In_ const FAST_MUTEX *Mutex)
{
    return Mutex->Owner == KeGetCurrentThread();
}

/* For routines whose callers may hold a control mutex already; TRUE when KspLeaveControl has to release it */
FORCEINLINE
BOOLEAN
KspEnterControl(
    _Inout_ PFAST_MUTEX Mutex)
{
    if (KspOwnsMutex(Mutex))
        return FALSE;
    KspAcquireMutex(Mutex);
    return TRUE;
}

FORCEINLINE
VOID
KspLeaveControl(
    _Inout_ PFAST_MUTEX Mutex,
    _In_ BOOLEAN Entered)
{
    ASSERT(KspOwnsMutex(Mutex));
    if (Entered)
        KspReleaseMutex(Mutex);
}

/* object.c */
PKSAV_OBJECT
KspCreateAvObject(
    _In_ KSOBJECTTYPE Type,
    _In_ SIZE_T Size,
    _In_opt_ PKSAV_OBJECT Parent,
    _In_opt_ PKSAV_DEVICE Device);

VOID
KspLinkObject(
    _Inout_ PKSAV_OBJECT Object,
    _Inout_ PLIST_ENTRY Siblings);

VOID
KspUnlinkObject(
    _Inout_ PKSAV_OBJECT Object);

VOID
KspDereferenceAvObject(
    _Inout_ PKSAV_OBJECT Object);

VOID
KspDeleteAvObject(
    _Inout_ PKSAV_OBJECT Object);

PKSAV_FILE
KspFile(
    _In_ PFILE_OBJECT FileObject);

/* interface.c */
VOID
KspInitializeUnknown(
    _Inout_ PKSAV_OBJECT Object);

/* device.c */
NTSTATUS
KspHoldCreate(
    _In_ PKSAV_DEVICE Device,
    _In_ PIRP Irp);

NTSTATUS
KspDispatchDevicePnp(
    _In_ PKSAV_DEVICE Device,
    _In_ PIRP Irp);

NTSTATUS
KspDispatchDevicePower(
    _In_ PKSAV_DEVICE Device,
    _In_ PIRP Irp);

/* factory.c */
NTSTATUS
KspSetInterfaces(
    _In_ PKSAV_FACTORY Factory,
    _In_ BOOLEAN Enable);

VOID
KspDeleteFactory(
    _In_ PKSAV_FACTORY Factory);

VOID
KspReleaseFactory(
    _In_ PKSAV_FACTORY Factory);

/* filter.c */
NTSTATUS
NTAPI
KspCreateFilter(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp);

VOID
KspPowerFilter(
    _In_ PKSAV_FILTER Filter,
    _In_ DEVICE_POWER_STATE State,
    _In_ BOOLEAN Wake);

NTSTATUS
KspObjectIoControl(
    _In_ PKSAV_OBJECT Object,
    _In_ PKSAV_FILTER Filter,
    _In_ const KSAUTOMATION_TABLE *Automation,
    _In_ PIRP Irp);

NTSTATUS
NTAPI
KspCreateNode(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp);

BOOLEAN
KspIsFilterCentric(
    _In_ PKSAV_FILTER Filter);

VOID
KspDescribePins(
    _In_ PKSAV_FILTER Filter,
    _Out_ PKSP_PINS Pins);

const KSPIN_DESCRIPTOR_EX *
KspPinDescriptor(
    _In_ const KSFILTER_DESCRIPTOR *Descriptor,
    _In_ ULONG PinId);

/* pin.c */
NTSTATUS
NTAPI
KspCreatePinObject(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp);

VOID
KspDestroyFilter(
    _In_ PKSAV_FILTER Filter);

/* The end of a create or close routine that had returned STATUS_PENDING */
VOID
KspFinishPin(
    _In_ PKSAV_PIN Pin,
    _In_ PIRP Irp,
    _In_ NTSTATUS Status,
    _In_ BOOLEAN Create);

VOID
KspPowerPin(
    _In_ PKSAV_PIN Pin,
    _In_ DEVICE_POWER_STATE State,
    _In_ BOOLEAN Wake);

extern const KSAUTOMATION_TABLE KspPinAutomation;
extern const KSAUTOMATION_TABLE KspFilterAutomation;

/* process.c */
VOID
KspInitializeProcessor(
    _Out_ PKSAV_PROCESSOR Processor,
    _In_ PKSAV_OBJECT Object,
    _In_ ULONG Flags);

VOID
KspDeleteProcessor(
    _Inout_ PKSAV_PROCESSOR Processor);

VOID
KspConnectInput(
    _Inout_ PKSAV_INPUT Input,
    _In_ PKSGATE Gate,
    _In_ BOOLEAN Or);

VOID
KspSetInput(
    _Inout_ PKSAV_INPUT Input,
    _In_ BOOLEAN On);

VOID
KspDisconnectInput(
    _Inout_ PKSAV_INPUT Input);

VOID
KspAttemptProcessing(
    _Inout_ PKSAV_PROCESSOR Processor,
    _In_ BOOLEAN Asynchronous);

VOID
KspInitializePinType(
    _In_ PKSAV_FILTER Filter,
    _Inout_ PKSAV_PIN_TYPE PinType,
    _In_ const KSPIN_DESCRIPTOR_EX *Descriptor);

/* Nothing is processed while a thread holds this */
VOID
KspAcquireProcessing(
    _Inout_ PKSAV_PROCESSOR Processor);

VOID
KspReleaseProcessing(
    _Inout_ PKSAV_PROCESSOR Processor);

PKSAV_PROCESSOR
KspPinProcessor(
    _In_ PKSAV_PIN Pin);

NTSTATUS
KspSetProcessState(
    _In_ PKSAV_PIN Pin,
    _In_ KSSTATE State);

/* Gives the other pins of a splitter their copy of a frame */
VOID
KspSplitFrame(
    _In_ PKSAV_PIN Pin,
    _In_ const KSSTREAM_HEADER *Header,
    _In_reads_bytes_(Header->DataUsed) const VOID *Data);

/* queue.c */
NTSTATUS
KspCreateQueue(
    _In_ PKSAV_PIN Pin);

VOID
KspDeleteQueue(
    _In_ PKSAV_PIN Pin);

VOID
KspStartQueue(
    _Inout_ PKSAV_QUEUE Queue);

VOID
KspFlushQueue(
    _Inout_ PKSAV_QUEUE Queue,
    _In_ BOOLEAN Stop);

/* The packet of a client, or the carrier of a requester; pending once the queue has it */
NTSTATUS
KspQueueFrames(
    _In_ PKSAV_QUEUE Queue,
    _In_ PIRP Irp,
    _In_opt_ PVOID Carrier,
    _In_reads_bytes_(Length) PKSSTREAM_HEADER Headers,
    _In_ ULONG Length);

/* The queue stays as long as it is held, even when its pin is closed */
VOID
KspHoldQueue(
    _Inout_ PKSAV_QUEUE Queue,
    _In_ BOOLEAN Hold);

/* The input that is on while the leading edge has a frame */
VOID
KspConnectFramesInput(
    _In_ PKSAV_PIN Pin,
    _In_opt_ PKSGATE Gate,
    _In_ BOOLEAN Or);

BOOLEAN
KspQueueHasFrames(
    _In_ PKSAV_QUEUE Queue);

BOOLEAN
KspIsFrameEmpty(
    _In_ PKSAV_QUEUE Queue,
    _Out_ PULONG Options);

VOID
KspForwardEmptyFrame(
    _In_ PKSAV_QUEUE Queue,
    _In_ ULONG Options);

BOOLEAN
KspReceiveCopy(
    _In_ PKSAV_QUEUE Queue,
    _In_ const KSSTREAM_HEADER *Header,
    _In_reads_bytes_(Header->DataUsed) const VOID *Data);

/* requester.c */
VOID
KspFirstFraming(
    _In_ const KSALLOCATOR_FRAMING_EX *Framing,
    _Out_ PKSALLOCATOR_FRAMING First);

NTSTATUS
KspCreateRequester(
    _In_ PKSAV_PIN Pin);

VOID
KspDeleteRequester(
    _In_ PKSAV_PIN Pin);

/* Allocates the frames when the pin leaves the stop state */
NTSTATUS
KspCreateCarriers(
    _In_ PKSAV_PIN Pin);

VOID
KspStartRequester(
    _In_ PKSAV_PIN Pin);

VOID
KspStopRequester(
    _In_ PKSAV_PIN Pin);

VOID
KspSendCarrier(
    _In_ PKSAV_PIN Pin,
    _In_ PVOID Carrier,
    _In_ NTSTATUS Status);
