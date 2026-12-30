/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Device references when PCI functions appear while the Linux subsystem lists them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <hostrt.h>

#define LX_TAG 'xcxL'
#define LX_SYSDEV_MAX_PCI_FUNCTIONS 256
#define LX_SYSDEV_PCI_LOCATION(Bus, Device, Function) (((Bus) << 8) | ((Device) << 3) | (Function))

typedef struct _LX_SYSDEV_PCI_FUNCTIONS
{
    ULONG Count;
    ULONG Location[LX_SYSDEV_MAX_PCI_FUNCTIONS];
} LX_SYSDEV_PCI_FUNCTIONS, *PLX_SYSDEV_PCI_FUNCTIONS;

static DRIVER_OBJECT Driver;
static DEVICE_OBJECT Functions[400];
static const ULONG *Totals;
static ULONG Calls;
static PVOID Paged;

PVOID
LxAllocPaged(SIZE_T Size)
{
    Paged = ExAllocatePoolZero(PagedPool, Size, LX_TAG);
    return Paged;
}

VOID
LxFreePaged(PVOID Buffer)
{
    ExFreePoolWithTag(Buffer, LX_TAG);
    Paged = NULL;
}

/* The devices are listed under a spin lock */
NTSTATUS NTAPI
IoEnumerateDeviceObjectList(PDRIVER_OBJECT Owner, PDEVICE_OBJECT *List, ULONG Bytes, PULONG Count)
{
    ULONG Index;

    HOST_CHECK(Owner == &Driver);
    HOST_CHECK(List != Paged);
    *Count = Totals[Calls++];
    for (Index = 0; Index < *Count && Index < Bytes / sizeof(*List); Index++)
    {
        List[Index] = &Functions[Index];
        ObReferenceObject(List[Index]);
    }
    return Index == *Count ? STATUS_SUCCESS : STATUS_BUFFER_TOO_SMALL;
}

static NTSTATUS
FindDriver(PVOID *Object)
{
    *Object = &Driver;
    ObReferenceObject(&Driver);
    return STATUS_SUCCESS;
}

static NTSTATUS
ReadProperty(PDEVICE_OBJECT Device, DEVICE_REGISTRY_PROPERTY Property, PULONG Value, PULONG Length)
{
    ULONG Index = (ULONG)(Device - Functions);

    *Value = Property == DevicePropertyBusNumber ? Index >> 5 : (Index & 31) << 16;
    *Length = sizeof(*Value);
    return STATUS_SUCCESS;
}

#define IoDriverObjectType NULL
#define ObReferenceObjectByName(Name, Attributes, State, Access, Type, Mode, Context, Object) FindDriver(Object)
#define IoGetDeviceProperty(Device, Property, Size, Value, Length) ReadProperty(Device, Property, Value, Length)
#include "pci_functions.inc"

static VOID
Collect(const ULONG *Sizes, ULONG Expected, ULONG Found)
{
    static LX_SYSDEV_PCI_FUNCTIONS List;
    ULONG Used = HostPoolAllocations - HostPoolFrees, Index;
    LONG References = HostObjectReferences;

    Totals = Sizes;
    Calls = 0;
    LxSysDevCollectPciFunctions(&List);
    HOST_CHECK(Calls == Expected);
    HOST_CHECK(List.Count == Found);
    for (Index = 0; Index < List.Count; Index++)
        HOST_CHECK(List.Location[Index] == LX_SYSDEV_PCI_LOCATION(Index >> 5, Index & 31, 0));
    HOST_CHECK(HostObjectReferences == References);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Used);
}

int
main(void)
{
    static const ULONG Few[] = { 3 }, Grows[] = { 300, 320, 320 }, Races[] = { 300, 320, 340, 360 };
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Functions); Index++)
        Functions[Index].Flags = DO_BUS_ENUMERATED_DEVICE;
    Collect(Few, 1, 3);
    Collect(Grows, 3, LX_SYSDEV_MAX_PCI_FUNCTIONS);
    Collect(Races, 4, 0);
    return HOST_CHECK_DONE();
}
