/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     PCI resource discovery, firmware INTx routing and BAR restoration
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void *PVOID;
typedef uint32_t ULONG, *PULONG;
typedef uint16_t USHORT;
typedef uint8_t UCHAR, BOOLEAN, *PUCHAR;
typedef uint64_t ULONGLONG, KAFFINITY;
typedef int64_t LONGLONG;
typedef uintptr_t ULONG_PTR;
typedef int32_t LONG;
typedef int NTSTATUS;

#define ASSERT(x) do { if (!(x)) { fprintf(stderr, "%d: %s\n", __LINE__, #x); exit(1); } } while (0)
#define FIELD_OFFSET(t,m) offsetof(t,m)
#define MAXULONG UINT32_MAX
#define MAXULONGLONG UINT64_MAX
#define MAXUCHAR UINT8_MAX
#define NT_SUCCESS(x) ((x) >= 0)
#define KeGetCurrentIrql() PASSIVE_LEVEL
#define PCI_CONFIGURATION_TYPE(c) ((c)->HeaderType)
#define PCI_ADDRESS_IO_ADDRESS_MASK 0xfffffffcU
#define PCI_ADDRESS_MEMORY_ADDRESS_MASK 0xfffffff0U

enum { FALSE, TRUE };
enum { HAL_ACPI_TRIGGER_EDGE, HAL_ACPI_TRIGGER_LEVEL };
enum { STATUS_SUCCESS, STATUS_INSUFFICIENT_RESOURCES = -1, STATUS_DEVICE_CONFIGURATION_ERROR = -2 };
enum { PASSIVE_LEVEL, PCIBus, CmResourceTypeMemory, CmResourceTypePort, CmResourceTypeInterrupt,
       CmResourceShareShared, CmResourceShareDeviceExclusive, CM_RESOURCE_PORT_IO, CM_RESOURCE_MEMORY_READ_WRITE,
       CM_RESOURCE_MEMORY_PREFETCHABLE, CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE, CM_RESOURCE_INTERRUPT_LATCHED };
enum { PCI_DEVICE_TYPE, PCI_BRIDGE_TYPE, PCI_TYPE0_ADDRESSES = 6, PCI_TYPE1_ADDRESSES = 2,
       PCI_ENABLE_IO_SPACE = 1, PCI_ENABLE_MEMORY_SPACE = 2, PCI_ADDRESS_IO_SPACE = 1,
       PCI_CLASS_BRIDGE_DEV = 6, PCI_SUBCLASS_BR_HOST = 0,
       PCI_ADDRESS_MEMORY_TYPE_MASK = 6, PCI_TYPE_64BIT = 4, PCI_ADDRESS_MEMORY_PREFETCHABLE = 8 };

typedef struct
{
    ULONG Type, ShareDisposition, Flags;
    union
    {
        struct { struct { LONGLONG QuadPart; } Start; ULONG Length; } Memory;
        struct { ULONG Level, Vector; KAFFINITY Affinity; } Interrupt;
    } u;
} DESCRIPTOR, *PCM_PARTIAL_RESOURCE_DESCRIPTOR;
typedef struct { ULONG Count; DESCRIPTOR PartialDescriptors[7]; } LIST, *PCM_PARTIAL_RESOURCE_LIST;
typedef struct { struct { LIST PartialResourceList; } List[1]; } RESOURCES;
typedef struct
{
    USHORT Command;
    UCHAR SubClass, BaseClass, HeaderType;
    union { struct { ULONG BaseAddresses[6]; UCHAR InterruptLine, InterruptPin; } type0; } u;
} PCI_COMMON_CONFIG, *PPCI_COMMON_CONFIG;
typedef struct _BUS_DEVICE
{
    struct _BUS_DEVICE *Bridge;
    PCI_COMMON_CONFIG PciConfig;
    RESOURCES *Resources;
    USHORT Segment;
    ULONG BusNumber;
    struct { union { ULONG AsULONG; struct { ULONG DeviceNumber : 5, FunctionNumber : 3; } bits; } u; } SlotNumber;
} BUS_DEVICE, *PBUS_DEVICE;

static PCI_COMMON_CONFIG Config;
static RESOURCES Resources;
static int FailRead, Routed;

static RESOURCES *
LbpResources(ULONG Count, ULONG Type, ULONG Bus)
{
    ASSERT(Count == 7 && Type == PCIBus && Bus == 3);
    memset(&Resources, 0, sizeof(Resources));
    return &Resources;
}

static ULONG
PciHalWriteConfig(USHORT Segment, ULONG Bus, ULONG Slot, PVOID Data, ULONG Offset, ULONG Size)
{
    ASSERT(Segment == 2 && Bus == 3 && Slot == 5 && Offset + Size <= sizeof(Config));
    memcpy((UCHAR *)&Config + Offset, Data, Size);
    return Size;
}

static ULONG
PciHalReadConfig(USHORT Segment, ULONG Bus, ULONG Slot, PVOID Data, ULONG Offset, ULONG Size)
{
    ASSERT(Segment == 2 && Bus == 3 && Slot == 5 && Offset + Size <= sizeof(Config));
    ASSERT(!(Config.Command & 3));
    ASSERT(Size == sizeof(ULONG));
    if (FailRead)
        return 0;
    *(PULONG)Data = Offset == offsetof(PCI_COMMON_CONFIG, u.type0.BaseAddresses) ? 0xfffff000U : 0;
    return Size;
}

static BOOLEAN
LbpRoute(ULONG Segment, UCHAR Bus, UCHAR Device, UCHAR Function, UCHAR Pin, PULONG Gsi, UCHAR *Polarity, UCHAR *Trigger)
{
    ASSERT(Segment == 2 && Bus == 3 && Device == 5 && Function == 0 && Pin == 2);
    if (!Routed)
        return FALSE;
    ASSERT(Polarity == NULL && Trigger != NULL);
    *Trigger = HAL_ACPI_TRIGGER_EDGE;
    *Gsi = 303;
    return TRUE;
}

#define ALL_PROCESSOR_GROUPS 0xffff
static BOOLEAN LbpDebuggerPath(PBUS_DEVICE Device) { return Device->BusNumber != 3; }
static ULONG KeQueryActiveProcessorCountEx(USHORT Group) { return Group == ALL_PROCESSOR_GROUPS; }
static ULONG_PTR LbpSizeBarsAlone(ULONG_PTR Argument) { return Argument; }
static ULONG_PTR KeIpiGenericCall(ULONG_PTR (*Function)(ULONG_PTR), ULONG_PTR Argument) { return Function(Argument); }

#include "bus_pci.h"

int main(void)
{
    BUS_DEVICE Device = {0};
    LIST *List = &Resources.List->PartialResourceList;

    Device.Segment = 2;
    Device.BusNumber = 3;
    Device.SlotNumber.u.AsULONG = 5;
    Config.Command = 7;
    Config.u.type0.BaseAddresses[0] = 0x80000000;
    Config.u.type0.InterruptPin = 2;
    Config.u.type0.InterruptLine = 0xff;
    Device.PciConfig = Config;
    FailRead = 1;
    ASSERT(!NT_SUCCESS(LbpPciResources(&Device)));
    ASSERT(Config.Command == Device.PciConfig.Command);
    ASSERT(!memcmp(Config.u.type0.BaseAddresses, Device.PciConfig.u.type0.BaseAddresses, sizeof(Config.u.type0.BaseAddresses)));
    FailRead = 0;
    ASSERT(NT_SUCCESS(LbpPciResources(&Device)));
    ASSERT(List->Count == 1 && List->PartialDescriptors[0].u.Memory.Length == 4096);
    ASSERT(Config.Command == Device.PciConfig.Command);
    ASSERT(!memcmp(Config.u.type0.BaseAddresses, Device.PciConfig.u.type0.BaseAddresses, sizeof(Config.u.type0.BaseAddresses)));
    Routed = 1;
    ASSERT(NT_SUCCESS(LbpPciResources(&Device)));
    ASSERT(List->Count == 2 && List->PartialDescriptors[1].u.Interrupt.Vector == 303);
    ASSERT(List->PartialDescriptors[1].Flags == CM_RESOURCE_INTERRUPT_LATCHED);
    Device.PciConfig.u.type0.InterruptLine = 11;
    ASSERT(NT_SUCCESS(LbpPciResources(&Device)));
    ASSERT(List->Count == 2 && List->PartialDescriptors[1].u.Interrupt.Level == 303);
    Routed = 0;
    ASSERT(NT_SUCCESS(LbpPciResources(&Device)));
    ASSERT(List->Count == 2 && List->PartialDescriptors[1].u.Interrupt.Level == 11);
    puts("BAR rollback, 32-bit firmware route and line fallback passed");
    return 0;
}
