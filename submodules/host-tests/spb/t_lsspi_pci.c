/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Replay QA612N0 SPI PCI resources through KMDF prepare and release
 * COPYRIGHT:   Copyright 2026 Zhou Ji Yang <yinglanxing@gmail.com>
 */

#include "drivers/bus/lsspi/lsspi.c"
#include <hostrt.h>
#include <hostwdf.h>

static LSSPI_CONTROLLER Controller;
static PCI_COMMON_CONFIG Pci;
static UCHAR Registers[7];
static ULONG Maps, Unmaps, Dereferences;

static PVOID NTAPI
Context(PWDF_DRIVER_GLOBALS Globals, WDFOBJECT Object, PCWDF_OBJECT_CONTEXT_TYPE_INFO Type)
{
    return &Controller;
}

static ULONG NTAPI
GetBusData(PVOID Bus, ULONG Space, PVOID Buffer, ULONG Offset, ULONG Length)
{
    HOST_CHECK(Space == PCI_WHICHSPACE_CONFIG && !Offset && Length == PCI_COMMON_HDR_LENGTH);
    RtlCopyMemory(Buffer, &Pci, Length);
    return Length;
}

static VOID NTAPI
Dereference(PVOID Bus)
{
    Dereferences++;
}

static NTSTATUS NTAPI
QueryBus(PWDF_DRIVER_GLOBALS Globals, WDFDEVICE Device, LPCGUID Guid, PINTERFACE Interface,
         USHORT Size, USHORT Version, PVOID Data)
{
    PBUS_INTERFACE_STANDARD Bus = (PBUS_INTERFACE_STANDARD)Interface;
    Bus->GetBusData = GetBusData;
    Bus->InterfaceDereference = Dereference;
    return STATUS_SUCCESS;
}

static ULONG NTAPI
Count(PWDF_DRIVER_GLOBALS Globals, WDFCMRESLIST List)
{
    return 2;
}

static PCM_PARTIAL_RESOURCE_DESCRIPTOR NTAPI
Resource(PWDF_DRIVER_GLOBALS Globals, WDFCMRESLIST List, ULONG Index)
{
    return (PCM_PARTIAL_RESOURCE_DESCRIPTOR)List + Index;
}

static NTSTATUS NTAPI
OpenKey(PWDF_DRIVER_GLOBALS Globals, WDFDEVICE Device, ULONG Type, ACCESS_MASK Access,
        PWDF_OBJECT_ATTRIBUTES Attributes, WDFKEY *Key)
{
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

PVOID NTAPI
MmMapIoSpace(PHYSICAL_ADDRESS Address, SIZE_T Length, MEMORY_CACHING_TYPE Cache)
{
    HOST_CHECK(Address.QuadPart == 0xe481116c000ull && Length == sizeof(Registers) && Cache == MmNonCached);
    Maps++;
    return Registers;
}

VOID NTAPI
MmUnmapIoSpace(PVOID Mapping, SIZE_T Size)
{
    HOST_CHECK(Mapping == Registers && Size == sizeof(Registers));
    Unmaps++;
}

int
main(void)
{
    CM_PARTIAL_RESOURCE_DESCRIPTOR Raw[2] = {0}, Translated[2] = {0};
    WDFCMRESLIST Bus = (WDFCMRESLIST)Raw, System = (WDFCMRESLIST)Translated;
    WDFDEVICE Device = (WDFDEVICE)&Controller;

    HostWdfSet(WdfObjectGetTypedContextWorker, Context);
    HostWdfSet(WdfFdoQueryForInterface, QueryBus);
    HostWdfSet(WdfCmResourceListGetCount, Count);
    HostWdfSet(WdfCmResourceListGetDescriptor, Resource);
    HostWdfSet(WdfDeviceOpenRegistryKey, OpenKey);
    Pci.VendorID = 0x14;
    Pci.DeviceID = 0x7a1b;
    Pci.Command = 0x67;
    Pci.u.type0.BaseAddresses[0] = 0x1116c004;
    Pci.u.type0.BaseAddresses[1] = 0x48;
    Raw[0].Type = Raw[1].Type = CmResourceTypeMemory;
    Raw[0].u.Memory.Start.QuadPart = 0x4810000000ull;
    Raw[1].u.Memory.Start.QuadPart = 0x481116c000ull;
    Raw[0].u.Memory.Length = 0x1000000;
    Raw[1].u.Memory.Length = 4096;
    RtlCopyMemory(Translated, Raw, sizeof(Raw));
    Translated[0].u.Memory.Start.QuadPart = 0xe4810000000ull;
    Translated[1].u.Memory.Start.QuadPart = 0xe481116c000ull;
    Translated[1].u.Memory.Length = 6;
    HOST_CHECK(LsSpiPrepare(Device, Bus, System) == STATUS_DEVICE_CONFIGURATION_ERROR);
    Translated[1].u.Memory.Length = 4096;
    Pci.u.type0.BaseAddresses[1] = 0;
    HOST_CHECK(LsSpiPrepare(Device, Bus, System) == STATUS_DEVICE_CONFIGURATION_ERROR);
    Pci.u.type0.BaseAddresses[1] = 0x48;
    HOST_CHECK(Maps == 0);
    HOST_CHECK(LsSpiPrepare(Device, Bus, System) == STATUS_SUCCESS);
    HOST_CHECK(Maps == 1 && Dereferences == 3 && Controller.Base == Registers);
    HOST_CHECK(!Controller.InputClockHz && !Controller.ChipSelectMask);
    HOST_CHECK(LsSpiRelease(Device, System) == STATUS_SUCCESS);
    HOST_CHECK(LsSpiRelease(Device, System) == STATUS_SUCCESS);
    HOST_CHECK(!Controller.Base && Unmaps == 1);
    return HOST_CHECK_DONE();
}
