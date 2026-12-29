/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Configuration space for the QEMU and uACPI PCI fixtures
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stddef.h>

typedef void *PVOID;
typedef uint8_t UCHAR;
typedef uint16_t USHORT;
typedef uint32_t ULONG;
#include "pci_config_types.h"

#define PCI_COMMON_HDR_LENGTH sizeof(PCI_COMMON_HEADER)
#define MAXUCHAR UINT8_MAX
#define MAXUSHORT UINT16_MAX
#define MAXULONG UINT32_MAX
#define FIELD_OFFSET(t,m) offsetof(t,m)

typedef struct _PCI_BINDING
{
    struct _PCI_BINDING *NextFunction, *Bridge;
    AML_NODE *Node;
    USHORT Segment;
    ULONG BusNumber;
    PCI_SLOT_NUMBER SlotNumber;
} PCI_BINDING, *PBUS_DEVICE;

static PBUS_DEVICE LbpFunctions;

typedef struct
{
    USHORT Segment;
    UCHAR Bus, Device, Function;
    UCHAR Data[PCI_EXTENDED_CONFIG_LENGTH];
} TEST_PCI_DEVICE;

static TEST_PCI_DEVICE Devices[16];
static unsigned DeviceCount;

static void
AddFunction(USHORT Segment, UCHAR Bus, UCHAR Device, UCHAR Function, ULONG Id, UCHAR Type, UCHAR Secondary)
{
    TEST_PCI_DEVICE *Entry;

    if (DeviceCount == sizeof(Devices) / sizeof(*Devices))
        abort();
    Entry = &Devices[DeviceCount++];
    memset(Entry, 0, sizeof(*Entry));
    Entry->Segment = Segment;
    Entry->Bus = Bus;
    Entry->Device = Device;
    Entry->Function = Function;
    memcpy(Entry->Data, &Id, sizeof(Id));
    Entry->Data[offsetof(PCI_COMMON_HEADER, HeaderType)] = Type;
    if (Type == PCI_BRIDGE_TYPE || Type == PCI_CARDBUS_BRIDGE_TYPE)
        Entry->Data[offsetof(PCI_COMMON_HEADER, u.type1.SecondaryBus)] = Secondary;
}

static TEST_PCI_DEVICE *
FindFunction(USHORT Segment, ULONG Bus, ULONG Slot)
{
    unsigned I;
    PCI_SLOT_NUMBER Index = {.u.AsULONG = Slot};
    for (I = 0; I < DeviceCount; ++I)
    {
        TEST_PCI_DEVICE *Entry = &Devices[I];
        if (Segment == Entry->Segment && Bus == Entry->Bus && Index.u.bits.DeviceNumber == Entry->Device &&
            Index.u.bits.FunctionNumber == Entry->Function)
            return Entry;
    }
    return NULL;
}

static ULONG
PciHalReadConfig(USHORT Segment, ULONG Bus, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    TEST_PCI_DEVICE *Entry = FindFunction(Segment, Bus, Slot);
    if (!Length || Offset >= PCI_EXTENDED_CONFIG_LENGTH || Length > PCI_EXTENDED_CONFIG_LENGTH - Offset)
        return 0;
    if (Segment == 0xcafe && Bus == 0x1b)
        return 0;
    if (!Entry)
        memset(Buffer, 0xff, Length);
    else
        memcpy(Buffer, Entry->Data + Offset, Length);
    return Length;
}

static ULONG
PciHalWriteConfig(USHORT Segment, ULONG Bus, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    TEST_PCI_DEVICE *Entry = FindFunction(Segment, Bus, Slot);
    if (!Length || Offset >= PCI_EXTENDED_CONFIG_LENGTH || Length > PCI_EXTENDED_CONFIG_LENGTH - Offset)
        return 0;
    if (Segment == 0xcafe && Bus == 0x1b)
        return 0;
    if (!Entry)
        return Length;
    memcpy(Entry->Data + Offset, Buffer, Length);
    if (Segment == 0xcafe && Bus == 0x10 && (Entry->Device == 0x18 || Entry->Device == 0x19) && Offset == 0x40)
        Entry->Data[offsetof(PCI_COMMON_HEADER, u.type1.SecondaryBus)] = Entry->Data[0x40];
    return Length;
}

#include "number_fixture.h"
#include "pci_region.h"

static int
AccessConfig(AML_NODE *Node, uint64_t Offset, unsigned Width, int Write, uint64_t *Data)
{
    if (Node->Space != 2 || Offset > MAXULONG || Node->Address > MAXULONG - Offset)
        return 0;
    return LbpRegionPci(Node, (ULONG)(Node->Address + Offset), Width, Write, Data);
}
