/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Private definitions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <ntifs.h>
#include <windef.h>
#include <ks.h>
#include <ksi.h>
#include <pseh/pseh2.h>

#define KSP_DATA_FROM_CALLER 0x1
#define KSP_DATA_TO_CALLER   0x2
#define KSP_DATA_LOCKED      0x4

typedef
NTSTATUS
KSP_DIRECTION(
    _In_ const KSIDENTIFIER *Identifier,
    _In_opt_ const VOID *Context,
    _Out_ PULONG Direction);
typedef KSP_DIRECTION *PKSP_DIRECTION;

/* The node the caller has checked; the identifier that is captured must still name it */
#define KSP_ANY_NODE ((ULONG)-2)

typedef struct _KSP_REQUEST
{
    PKSIDENTIFIER Identifier;
    ULONG IdentifierLength;
    PVOID Data;
    ULONG DataLength;
} KSP_REQUEST, *PKSP_REQUEST;

NTSTATUS
KspCaptureRequest(
    _In_ PIRP Irp,
    _In_ PKSP_DIRECTION GetDirection,
    _In_opt_ const VOID *Context,
    _In_opt_ PFNKSALLOCATOR Allocator,
    _In_ ULONG NodeId,
    _Out_ PKSP_REQUEST Request);

NTSTATUS
KspCheckDataLength(
    _In_ PIRP Irp,
    _In_ ULONG DataLength,
    _In_ ULONG Needed);

typedef struct _KSP_SETS
{
    ULONG Count;
    ULONG SetSize;
    ULONG ItemSize;
    const VOID *Sets;
} KSP_SETS, *PKSP_SETS;

const VOID *
KspFindSet(
    _In_ const KSP_SETS *Sets,
    _In_ const GUID *Set);

const VOID *
KspFindItem(
    _In_ const KSP_SETS *Sets,
    _In_ const VOID *Set,
    _In_ ULONG Id);

NTSTATUS
KspListSets(
    _In_ PIRP Irp,
    _In_ const KSP_SETS *Sets,
    _In_ const KSP_REQUEST *Request);

NTSTATUS
KspHandleProperty(
    _In_ PIRP Irp,
    _In_ ULONG PropertySetsCount,
    _In_reads_(PropertySetsCount) const KSPROPERTY_SET *PropertySet,
    _In_opt_ PFNKSALLOCATOR Allocator,
    _In_ ULONG PropertyItemSize,
    _In_ ULONG NodeId);

NTSTATUS
KspHandleMethod(
    _In_ PIRP Irp,
    _In_ ULONG MethodSetsCount,
    _In_reads_(MethodSetsCount) const KSMETHOD_SET *MethodSet,
    _In_opt_ PFNKSALLOCATOR Allocator,
    _In_ ULONG MethodItemSize,
    _In_ ULONG NodeId);

NTSTATUS
KspHandleEvent(
    _In_ PIRP Irp,
    _In_ ULONG EventSetsCount,
    _In_reads_(EventSetsCount) const KSEVENT_SET *EventSet,
    _Inout_opt_ PLIST_ENTRY EventsList,
    _In_ KSEVENTS_LOCKTYPE EventsFlags,
    _In_opt_ PVOID EventsLock,
    _In_opt_ PFNKSALLOCATOR Allocator,
    _In_ ULONG EventItemSize,
    _In_ ULONG NodeId);

KIRQL
KspAcquireEventsLock(
    _In_ KSEVENTS_LOCKTYPE LockType,
    _In_opt_ PVOID Lock);

VOID
KspReleaseEventsLock(
    _In_ KSEVENTS_LOCKTYPE LockType,
    _In_opt_ PVOID Lock,
    _In_ KIRQL OldIrql);

typedef struct _KSP_CREATE_ENTRY
{
    LIST_ENTRY ListEntry;
    PKSOBJECT_CREATE_ITEM Item;
    PFNKSITEMFREECALLBACK FreeCallback;
    KSOBJECT_CREATE_ITEM Copy;
} KSP_CREATE_ENTRY, *PKSP_CREATE_ENTRY;

/* The slots the driver passed in, then the items allocated one by one */
typedef struct _KSP_CREATE_ITEMS
{
    FAST_MUTEX Mutex;
    ULONG SlotsCount;
    PKSOBJECT_CREATE_ITEM Slots;
    LIST_ENTRY Entries;
} KSP_CREATE_ITEMS, *PKSP_CREATE_ITEMS;

typedef struct _KSP_DEVICE_HEADER
{
    ULONG Type;
    KSP_CREATE_ITEMS CreateItems;
    ERESOURCE SecurityLock;
    PDEVICE_OBJECT PnpDeviceObject;
    PDEVICE_OBJECT BaseObject;
    KSPIN_LOCK TargetLock;
    LIST_ENTRY Targets;
    KMUTEX PowerMutex;
    LIST_ENTRY PowerDispatches;
    struct _KSAV_DEVICE *AvDevice;
    PBUS_INTERFACE_REFERENCE BusReference;
} KSP_DEVICE_HEADER, *PKSP_DEVICE_HEADER;

typedef struct _KSP_OBJECT_HEADER
{
    const KSDISPATCH_TABLE *DispatchTable;
    ULONG Type;
    KSP_CREATE_ITEMS CreateItems;
    PKSOBJECT_CREATE_ITEM CreateItem;
    ACCESS_MASK AccessMask;
    PDEVICE_OBJECT DeviceObject;
    LIST_ENTRY TargetEntry;
    PDEVICE_OBJECT TargetDevice;
    KSTARGET_STATE TargetState;
    LIST_ENTRY PowerEntry;
    PFNKSCONTEXT_DISPATCH PowerDispatch;
    PVOID PowerContext;
} KSP_OBJECT_HEADER, *PKSP_OBJECT_HEADER;

#define KSP_DEVICE_HEADER_TYPE 'HDsK'
#define KSP_OBJECT_HEADER_TYPE 'HOsK'

FORCEINLINE
PKSP_DEVICE_HEADER
KspDeviceHeader(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PKSP_DEVICE_HEADER Header = *(PKSP_DEVICE_HEADER *)DeviceObject->DeviceExtension;

    ASSERT(Header != NULL);
    ASSERT(Header->Type == KSP_DEVICE_HEADER_TYPE);
    return Header;
}

FORCEINLINE
PKSP_OBJECT_HEADER
KspObjectHeader(
    _In_ PFILE_OBJECT FileObject)
{
    PKSP_OBJECT_HEADER Header = *(PKSP_OBJECT_HEADER *)FileObject->FsContext;

    ASSERT(Header != NULL);
    ASSERT(Header->Type == KSP_OBJECT_HEADER_TYPE);
    return Header;
}

/* For those who can do nothing about a failure, which is only logged */
VOID
KspSetInterfaceState(
    _In_ PUNICODE_STRING Link,
    _In_ BOOLEAN Enable);

NTSTATUS
KspCompleteIrp(
    _In_ PIRP Irp,
    _In_ NTSTATUS Status);

PKSOBJECT_CREATE_ITEM
KspFindCreateItem(
    _In_ PKSP_CREATE_ITEMS Items,
    _In_ PCUNICODE_STRING Name);

NTSTATUS
KspCreateParameters(
    _In_ PIRP Irp,
    _In_ ULONG MinimumLength,
    _Outptr_result_bytebuffer_(*Length) PVOID *Parameters,
    _Out_ PULONG Length);

/* Data ranges and formats are both followed by their attributes when their flag says so */
NTSTATUS
KspMeasureRange(
    _In_reads_bytes_(Available) const KSDATARANGE *Range,
    _In_ ULONG Available,
    _Out_ PULONG Length);

/* Finds the next range that matches, beginning with *Index, and moves *Index behind it */
const KSDATARANGE *
KspNextMatch(
    _In_ const KSDATARANGE *Range,
    _In_ BOOLEAN IsFormat,
    _In_ ULONG RangesCount,
    _In_reads_(RangesCount) const PKSDATARANGE *Ranges,
    _Inout_ PULONG Index);

/* Pin descriptors that are Size bytes apart, the first of them at First */
typedef struct _KSP_PINS
{
    ULONG Count;
    ULONG Size;
    const KSPIN_DESCRIPTOR *First;
} KSP_PINS, *PKSP_PINS;

FORCEINLINE
const KSPIN_DESCRIPTOR *
KspPinOfId(
    _In_ const KSP_PINS *Pins,
    _In_ ULONG PinId)
{
    ASSERT(PinId < Pins->Count);
    return (const KSPIN_DESCRIPTOR *)((const UCHAR *)Pins->First + (SIZE_T)PinId * Pins->Size);
}

NTSTATUS
KspPinProperty(
    _In_ PIRP Irp,
    _In_ PKSPROPERTY Property,
    _Inout_ PVOID Data,
    _In_ const KSP_PINS *Pins);

typedef
NTSTATUS
KSP_INTERSECT(
    _In_ PIRP Irp,
    _In_ PKSP_PIN Pin,
    _In_ PKSDATARANGE Range,
    _In_ PKSDATARANGE MatchingRange,
    _Out_opt_ PVOID Data,
    _In_ PVOID Context);

NTSTATUS
KspIntersectRanges(
    _In_ PIRP Irp,
    _In_ PKSP_PIN Pin,
    _Out_opt_ PVOID Data,
    _In_ const KSP_PINS *Pins,
    _In_ KSP_INTERSECT *Intersect,
    _In_ PVOID Context);

NTSTATUS
KspValidateConnect(
    _In_ PIRP Irp,
    _In_ const KSP_PINS *Pins,
    _Out_ PKSPIN_CONNECT *Connect,
    _Out_ PULONG Length);

/* Items are shared by all the bags of a device and freed when the last bag drops them */
#define KSP_BAG_BUCKETS 32

typedef struct _KSP_BAG_TABLE
{
    FAST_MUTEX Mutex;
    LIST_ENTRY Buckets[KSP_BAG_BUCKETS];
} KSP_BAG_TABLE, *PKSP_BAG_TABLE;

typedef struct _KSP_BAG
{
    PKSP_BAG_TABLE Table;
    LIST_ENTRY Entries;
} KSP_BAG, *PKSP_BAG;

VOID
KspInitializeBagTable(
    _Out_ PKSP_BAG_TABLE Table);

VOID
KspInitializeBag(
    _Out_ PKSP_BAG Bag,
    _In_ PKSP_BAG_TABLE Table);

VOID
KspEmptyBag(
    _Inout_ PKSP_BAG Bag);

BOOLEAN
KspIsInBag(
    _In_ PKSP_BAG Bag,
    _In_ PVOID Item);

NTSTATUS
KspQueryRegistryValue(
    _In_ HANDLE Key,
    _In_ PCWSTR Name,
    _Outptr_ PKEY_VALUE_PARTIAL_INFORMATION *Value);

NTSTATUS
KspSendPnp(
    _In_ PDEVICE_OBJECT Target,
    _In_ const IO_STACK_LOCATION *Request,
    _Out_opt_ PULONG_PTR Information);

VOID
KspFreeBusReference(
    _In_ PBUS_INTERFACE_REFERENCE Reference);

PKSIDEFAULTCLOCK
KspReferenceClock(
    _In_ PKSIDEFAULTCLOCK Clock);

VOID
KspReleaseClock(
    _In_ PKSIDEFAULTCLOCK Clock);

LONGLONG
KspClockTime(
    _In_ PKSIDEFAULTCLOCK Clock,
    _Out_ PLONGLONG PhysicalTime);

NTSTATUS
KspAllocateBag(
    _In_ PKSP_BAG_TABLE Table,
    _Outptr_ PKSP_BAG *Bag);
