/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Device references when PCI functions appear while the Linux subsystem lists them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/linux/lxcore/sysdev.c"
#include <hostrt.h>

POBJECT_TYPE IoDriverObjectType;

static DRIVER_OBJECT Driver;
static DEVICE_OBJECT Functions[400];
static const ULONG *Totals;
static ULONG Calls;

/* The devices are listed under a spin lock */
NTSTATUS NTAPI
IoEnumerateDeviceObjectList(PDRIVER_OBJECT Owner, PDEVICE_OBJECT *List, ULONG Bytes, PULONG Count)
{
    ULONG Index;

    HOST_CHECK(Owner == &Driver && !(HostPoolLastType & PagedPool));
    *Count = Totals[Calls++];
    for (Index = 0; Index < *Count && Index < Bytes / sizeof(*List); Index++)
    {
        List[Index] = &Functions[Index];
        ObReferenceObject(List[Index]);
    }
    return Index == *Count ? STATUS_SUCCESS : STATUS_BUFFER_TOO_SMALL;
}

NTSTATUS NTAPI
ObReferenceObjectByName(PUNICODE_STRING Name, ULONG Attributes, PACCESS_STATE State, ACCESS_MASK Access, POBJECT_TYPE Type,
                        KPROCESSOR_MODE Mode, PVOID Context, PVOID *Object)
{
    *Object = &Driver;
    ObReferenceObject(&Driver);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
IoGetDeviceProperty(PDEVICE_OBJECT Device, DEVICE_REGISTRY_PROPERTY Property, ULONG Size, PVOID Value, PULONG Length)
{
    ULONG Index = (ULONG)(Device - Functions);

    HOST_CHECK(Size == sizeof(ULONG));
    *(PULONG)Value = Property == DevicePropertyBusNumber ? Index >> 5 : (Index & 31) << 16;
    *Length = sizeof(ULONG);
    return STATUS_SUCCESS;
}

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
