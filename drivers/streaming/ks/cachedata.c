/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Description of filters that DirectShow reads without opening them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "avstream.h"

#define KSP_CACHE_TAG 'hCsK'

#define KSP_FILTER_DATA_VERSION 2
#define KSP_FILTER_DATA_MERIT   0x00200000
#define KSP_PIN_SIGNATURE       '3ip0'
#define KSP_TYPE_SIGNATURE      '3yt0'

#define KSP_PIN_NO_INSTANCE   0x1
#define KSP_PIN_MANY          0x4
#define KSP_PIN_OUTPUT        0x8

typedef struct _KSP_FILTER_DATA
{
    ULONG Version;
    ULONG Merit;
    ULONG PinsCount;
    ULONG Reserved;
} KSP_FILTER_DATA, *PKSP_FILTER_DATA;

typedef struct _KSP_PIN_DATA
{
    ULONG Signature;
    ULONG Flags;
    ULONG Instances;
    ULONG TypesCount;
    ULONG MediumsCount;
    ULONG Category;
} KSP_PIN_DATA, *PKSP_PIN_DATA;

typedef struct _KSP_TYPE_DATA
{
    ULONG Signature;
    ULONG Reserved;
    ULONG MajorType;
    ULONG SubType;
} KSP_TYPE_DATA, *PKSP_TYPE_DATA;

/* Identifiers are referred to by their offset, and equal ones are stored once behind the records */
typedef struct _KSP_CACHE
{
    PUCHAR Buffer;
    ULONG Next;
    ULONG Shared;
    ULONG End;
    ULONG Size;
} KSP_CACHE, *PKSP_CACHE;

static
ULONG
KspShare(
    _Inout_ PKSP_CACHE Cache,
    _In_reads_bytes_(Length) const VOID *Item,
    _In_ ULONG Length)
{
    ULONG Offset;

    for (Offset = Cache->Shared; Offset + Length <= Cache->End; Offset += sizeof(ULONGLONG))
    {
        if (RtlEqualMemory(Cache->Buffer + Offset, Item, Length))
            return Offset;
    }
    ASSERT(Cache->End + Length <= Cache->Size);
    Offset = Cache->End;
    RtlCopyMemory(Cache->Buffer + Offset, Item, Length);
    Cache->End += Length;
    return Offset;
}

static
PVOID
KspTakeRecord(
    _Inout_ PKSP_CACHE Cache,
    _In_ ULONG Length)
{
    PVOID Record = Cache->Buffer + Cache->Next;

    Cache->Next += Length;
    ASSERT(Cache->Next <= Cache->Shared);
    return Record;
}

static
ULONG
KspNextRange(
    _In_ const KSPIN_DESCRIPTOR *Pin,
    _In_ ULONG Index)
{
    return Index + ((Pin->DataRanges[Index]->Flags & KSDATARANGE_ATTRIBUTES) != 0 ? 2 : 1);
}

static
ULONG
KspCountRanges(
    _In_ const KSPIN_DESCRIPTOR *Pin)
{
    ULONG Count = 0, i;

    for (i = 0; i < Pin->DataRangesCount; i = KspNextRange(Pin, i))
        Count++;
    return Count;
}

static
VOID
KspStorePin(
    _Inout_ PKSP_CACHE Cache,
    _In_ const KSPIN_DESCRIPTOR_EX *Descriptor,
    _In_ ULONG Number)
{
    const KSPIN_DESCRIPTOR *Pin = &Descriptor->PinDescriptor;
    PKSP_PIN_DATA Record = KspTakeRecord(Cache, sizeof(*Record));
    PKSP_TYPE_DATA Type;
    PULONG Medium;
    ULONG i;

    Record->Signature = KSP_PIN_SIGNATURE + Number;
    Record->Flags = Pin->DataFlow == KSPIN_DATAFLOW_OUT ? KSP_PIN_OUTPUT : 0;
    if (Descriptor->InstancesPossible == 0)
        Record->Flags |= KSP_PIN_NO_INSTANCE;
    if (Descriptor->InstancesPossible > 1)
        Record->Flags |= KSP_PIN_MANY;
    Record->Instances = Descriptor->InstancesPossible;
    Record->TypesCount = KspCountRanges(Pin);
    Record->MediumsCount = Pin->MediumsCount;
    Record->Category = Pin->Category != NULL ? KspShare(Cache, Pin->Category, sizeof(GUID)) : 0;
    for (i = 0; i < Pin->DataRangesCount; i = KspNextRange(Pin, i))
    {
        Type = KspTakeRecord(Cache, sizeof(*Type));
        Type->Signature = KSP_TYPE_SIGNATURE;
        Type->Reserved = 0;
        Type->MajorType = KspShare(Cache, &Pin->DataRanges[i]->MajorFormat, sizeof(GUID));
        Type->SubType = KspShare(Cache, &Pin->DataRanges[i]->SubFormat, sizeof(GUID));
    }
    for (i = 0; i < Pin->MediumsCount; i++)
    {
        Medium = KspTakeRecord(Cache, sizeof(*Medium));
        *Medium = KspShare(Cache, &Pin->Mediums[i], sizeof(KSPIN_MEDIUM));
    }
}

static
NTSTATUS
KspBuildCache(
    _In_ const KSFILTER_DESCRIPTOR *Descriptor,
    _Out_ PKSP_CACHE Cache)
{
    ULONG Records = sizeof(KSP_FILTER_DATA), Shared = 0, Ranges, i;
    const KSPIN_DESCRIPTOR_EX *Pin;
    PKSP_FILTER_DATA Filter;

    RtlZeroMemory(Cache, sizeof(*Cache));
    for (i = 0; i < Descriptor->PinDescriptorsCount; i++)
    {
        Pin = KspPinDescriptor(Descriptor, i);
        Ranges = KspCountRanges(&Pin->PinDescriptor);
        Records += sizeof(KSP_PIN_DATA) + Ranges * sizeof(KSP_TYPE_DATA) + Pin->PinDescriptor.MediumsCount * sizeof(ULONG);
        Shared += sizeof(GUID) + Ranges * 2 * sizeof(GUID) + Pin->PinDescriptor.MediumsCount * sizeof(KSPIN_MEDIUM);
    }
    Cache->Shared = Cache->End = ALIGN_UP_BY(Records, sizeof(GUID));
    Cache->Size = Cache->Shared + Shared;
    Cache->Buffer = ExAllocatePoolWithTag(PagedPool, Cache->Size, KSP_CACHE_TAG);
    if (Cache->Buffer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Cache->Buffer, Cache->Size);

    Filter = KspTakeRecord(Cache, sizeof(*Filter));
    Filter->Version = KSP_FILTER_DATA_VERSION;
    Filter->Merit = KSP_FILTER_DATA_MERIT;
    Filter->PinsCount = Descriptor->PinDescriptorsCount;
    for (i = 0; i < Descriptor->PinDescriptorsCount; i++)
        KspStorePin(Cache, KspPinDescriptor(Descriptor, i), i);
    return STATUS_SUCCESS;
}

/* Pins with a medium of their own are found by it, the standard one connects to everything */
static
NTSTATUS
KspCacheMediums(
    _In_ PUNICODE_STRING Link,
    _In_ const KSFILTER_DESCRIPTOR *Descriptor)
{
    const KSPIN_DESCRIPTOR *Pin;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG i, j;

    for (i = 0; i < Descriptor->PinDescriptorsCount && NT_SUCCESS(Status); i++)
    {
        Pin = &KspPinDescriptor(Descriptor, i)->PinDescriptor;
        for (j = 0; j < Pin->MediumsCount && NT_SUCCESS(Status); j++)
        {
            if (!IsEqualGUID(&Pin->Mediums[j].Set, &KSMEDIUMSETID_Standard))
                Status = KsCacheMedium(Link, (PKSPIN_MEDIUM)&Pin->Mediums[j], Pin->DataFlow == KSPIN_DATAFLOW_OUT);
        }
    }
    return Status;
}

static
NTSTATUS
KspStoreCache(
    _In_ PUNICODE_STRING Link,
    _In_ const KSFILTER_DESCRIPTOR *Descriptor,
    _In_ const KSP_CACHE *Cache)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"FilterData");
    NTSTATUS Status;
    HANDLE Key;

    Status = IoOpenDeviceInterfaceRegistryKey(Link, KEY_SET_VALUE, &Key);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = ZwSetValueKey(Key, &Name, 0, REG_BINARY, Cache->Buffer, Cache->End);
    ZwClose(Key);
    return NT_SUCCESS(Status) ? KspCacheMediums(Link, Descriptor) : Status;
}

NTSTATUS
NTAPI
KsFilterFactoryUpdateCacheData(
    _In_ PKSFILTERFACTORY FilterFactory,
    _In_opt_ const KSFILTER_DESCRIPTOR *FilterDescriptor)
{
    const KSFILTER_DESCRIPTOR *Descriptor = FilterDescriptor != NULL ? FilterDescriptor : FilterFactory->FilterDescriptor;
    PKSAV_FACTORY Factory = KspFactory(FilterFactory);
    PKSAV_INTERFACE Interface;
    PLIST_ENTRY Current;
    BOOLEAN Found = FALSE;
    NTSTATUS Status;
    KSP_CACHE Cache;
    ULONG i;

    PAGED_CODE();
    Status = KspBuildCache(Descriptor, &Cache);
    if (!NT_SUCCESS(Status))
        return Status;
    for (i = 0; i < Descriptor->CategoriesCount && NT_SUCCESS(Status); i++)
    {
        for (Current = Factory->Interfaces.Flink; Current != &Factory->Interfaces && NT_SUCCESS(Status); Current = Current->Flink)
        {
            Interface = CONTAINING_RECORD(Current, KSAV_INTERFACE, ListEntry);
            if (!IsEqualGUID(&Interface->Class, &Descriptor->Categories[i]))
                continue;
            Found = TRUE;
            Status = KspStoreCache(&Interface->Link, Descriptor, &Cache);
        }
    }
    ExFreePoolWithTag(Cache.Buffer, KSP_CACHE_TAG);
    return NT_SUCCESS(Status) && !Found ? STATUS_INVALID_PARAMETER : Status;
}

static
VOID
KspDescribeBarePins(
    _Out_writes_(PinCount) PKSPIN_DESCRIPTOR_EX Pins,
    _In_ ULONG PinCount,
    _In_reads_(PinCount) const BOOL *PinDirection,
    _In_reads_(PinCount) const KSPIN_MEDIUM *MediumList,
    _In_reads_opt_(PinCount) const GUID *CategoryList)
{
    ULONG i;

    RtlZeroMemory(Pins, PinCount * sizeof(*Pins));
    for (i = 0; i < PinCount; i++)
    {
        Pins[i].PinDescriptor.DataFlow = PinDirection[i] ? KSPIN_DATAFLOW_OUT : KSPIN_DATAFLOW_IN;
        Pins[i].PinDescriptor.MediumsCount = 1;
        Pins[i].PinDescriptor.Mediums = &MediumList[i];
        Pins[i].PinDescriptor.Category = CategoryList != NULL ? &CategoryList[i] : NULL;
        Pins[i].InstancesPossible = 1;
    }
}

NTSTATUS
NTAPI
KsRegisterFilterWithNoKSPins(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ const GUID *InterfaceClassGUID,
    _In_ ULONG PinCount,
    _In_reads_(PinCount) BOOL *PinDirection,
    _In_reads_(PinCount) KSPIN_MEDIUM *MediumList,
    _In_reads_opt_(PinCount) GUID *CategoryList)
{
    KSFILTER_DESCRIPTOR Descriptor;
    PKSPIN_DESCRIPTOR_EX Pins;
    UNICODE_STRING Link;
    NTSTATUS Status;
    KSP_CACHE Cache;
    PWSTR Links;

    PAGED_CODE();
    if (PinCount == 0)
        return STATUS_INVALID_PARAMETER;
    Status = IoGetDeviceInterfaces(InterfaceClassGUID, DeviceObject, DEVICE_INTERFACE_INCLUDE_NONACTIVE, &Links);
    if (!NT_SUCCESS(Status))
        return Status;
    RtlInitUnicodeString(&Link, Links);
    Pins = ExAllocatePoolWithTag(PagedPool, PinCount * sizeof(*Pins), KSP_CACHE_TAG);
    if (Link.Length == 0)
        Status = STATUS_NO_SUCH_DEVICE;
    else if (Pins == NULL)
        Status = STATUS_INSUFFICIENT_RESOURCES;
    if (NT_SUCCESS(Status))
    {
        KspDescribeBarePins(Pins, PinCount, PinDirection, MediumList, CategoryList);
        RtlZeroMemory(&Descriptor, sizeof(Descriptor));
        Descriptor.PinDescriptorsCount = PinCount;
        Descriptor.PinDescriptorSize = sizeof(*Pins);
        Descriptor.PinDescriptors = Pins;
        Status = KspBuildCache(&Descriptor, &Cache);
        if (NT_SUCCESS(Status))
        {
            Status = KspStoreCache(&Link, &Descriptor, &Cache);
            ExFreePoolWithTag(Cache.Buffer, KSP_CACHE_TAG);
        }
    }
    if (Pins != NULL)
        ExFreePoolWithTag(Pins, KSP_CACHE_TAG);
    ExFreePool(Links);
    return Status;
}
