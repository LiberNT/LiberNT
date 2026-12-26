/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     ACPI PCI_Config operations on overlapping bus numbers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "aml.h"
#include <string.h>
#include <hostcheck.h>

unsigned int HostChecks, HostCheckFailures;
typedef void *PVOID;
typedef uint32_t ULONG, *PULONG;
typedef uint16_t USHORT;
typedef uint8_t UCHAR, BOOLEAN;
typedef uint64_t ULONGLONG;
#define TRUE 1
#define FALSE 0
#define NTAPI
#define _In_
#define RtlCopyMemory memcpy
#define MAXULONG UINT32_MAX
#include "pci_config_types.h"
#define PCI_COMMON_HDR_LENGTH sizeof(PCI_COMMON_HEADER)
#define FIELD_OFFSET(t,m) offsetof(t,m)
#define PCI_STATUS_CAPABILITIES_LIST 0x10
#define PCI_CAPABILITY_ID_P2P_SSID 0x0d
#define PCIConfiguration 4
#define MAXUSHORT 0xffff
#define MAXUCHAR 0xff
#define _In_reads_bytes_(n)
#define RtlFillMemory(p, n, v) memset(p, v, n)
#define _Out_writes_bytes_(n)
typedef ULONG BUS_DATA_TYPE;
typedef struct _PCI_DEVICE
{
    struct _PCI_DEVICE *NextFunction;
    AML_NODE *Node;
    USHORT Segment;
    ULONG BusNumber;
    PCI_SLOT_NUMBER SlotNumber;
    struct
    {
        USHORT Status;
        union { struct { UCHAR CapabilitiesPtr; } type1; } u;
    } PciConfig;
} PCI_DEVICE, *PPCI_DEVICE, *PBUS_DEVICE;

static PBUS_DEVICE LbpFunctions;

static UCHAR Config[3][PCI_EXTENDED_CONFIG_LENGTH];
static ULONG Reads, Writes, WriteSize;
static BOOLEAN ShortRead, ShortWrite, Missing;

ULONG
NTAPI
HalGetPciConfigDataByOffset(USHORT Segment, ULONG Bus, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    ++Reads;
    if (Missing)
    {
        if (Offset || Length < sizeof(USHORT))
            return 0;
        *(USHORT *)Buffer = PCI_INVALID_VENDORID;
        return sizeof(USHORT);
    }
    if (Segment == MAXUSHORT)
        Segment = 2;
    else if (Segment > 1)
        return 0;
    if (Bus != 3 || Slot != (5 | (2 << 5)) || Offset >= PCI_EXTENDED_CONFIG_LENGTH ||
        Length > PCI_EXTENDED_CONFIG_LENGTH - Offset)
        return 0;
    if (ShortRead && Offset == 0x100 && Length)
        --Length;
    if (ShortRead && !Offset && Length == sizeof(ULONG))
        Length = sizeof(USHORT);
    RtlCopyMemory(Buffer, &Config[Segment][Offset], Length);
    return Length;
}

ULONG
NTAPI
HalSetPciConfigDataByOffset(USHORT Segment, ULONG Bus, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    ++Writes;
    WriteSize = Length;
    if (Segment == MAXUSHORT)
        Segment = 2;
    else if (Segment > 1)
        return 0;
    if (Missing || ShortWrite || Bus != 3 || Slot != (5 | (2 << 5)) || Offset >= PCI_EXTENDED_CONFIG_LENGTH ||
        Length > PCI_EXTENDED_CONFIG_LENGTH - Offset)
        return 0;
    RtlCopyMemory(&Config[Segment][Offset], Buffer, Length);
    return Length;
}

ULONG NTAPI HalGetBusDataByOffset(BUS_DATA_TYPE Type, ULONG Bus, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    return HalGetPciConfigDataByOffset(0, Bus, Slot, Buffer, Offset, Length);
}

ULONG NTAPI HalSetBusDataByOffset(BUS_DATA_TYPE Type, ULONG Bus, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    return HalSetPciConfigDataByOffset(0, Bus, Slot, Buffer, Offset, Length);
}

#define PciHalReadConfig ReadSingleSegment
#define PciHalWriteConfig WriteSingleSegment
#include "hal_config.h"
#undef PciHalReadConfig
#undef PciHalWriteConfig

#define HAL_PCI_HAS_SEGMENT_CONFIG
#include "hal_config.h"
#include "number_fixture.h"
#include "pci_region.h"
#include "pci_ids.h"

static int
AccessConfig(AML_NODE *Node, uint64_t Offset, unsigned Width, int Write, uint64_t *Data)
{
    return LbpRegionPci(Node, (ULONG)(Node->Address + Offset), Width, Write, Data);
}

int main(void)
{
    PCI_DEVICE Device = {0};
    AML_NODE Root = {0}, Function = {0}, Region = {0};
    AML_NODE Segment = {0}, Bus = {0}, Address = {0};
    uint64_t Value = 0, Guard[2] = {0, 0};
    ULONG Before;
    UCHAR Byte = 0;

    Region.Parent = &Function;
    Function.Parent = &Root;
    Function.Child = &Address;
    Root.Child = &Segment;
    Segment.Next = &Bus;
    memcpy(Segment.Name, "_SEG", 4);
    memcpy(Bus.Name, "_BBN", 4);
    memcpy(Address.Name, "_ADR", 4);
    Segment.Value.Kind = Bus.Value.Kind = Address.Value.Kind = AmlInteger;
    Segment.Value.Number = 1;
    Bus.Value.Number = 3;
    Address.Value.Number = (5 << 16) | 2;
    RtlFillMemory(Config[0], sizeof(Config[0]), 0x12);
    RtlFillMemory(Config[1], sizeof(Config[1]), 0x34);
    HOST_CHECK(LbpRegionPci(&Region, 0x100, 4, FALSE, &Value));
    HOST_CHECK(Value == 0x34343434);
    Value = 0x9a;
    HOST_CHECK(LbpRegionPci(&Region, 0x101, 1, TRUE, &Value));
    HOST_CHECK(Writes == 1 && WriteSize == 1);
    HOST_CHECK(Config[1][0x101] == 0x9a && Config[0][0x101] == 0x12);
    HOST_CHECK(Config[1][0x100] == 0x34 && Config[1][0x102] == 0x34);
    Value = 0xba98;
    HOST_CHECK(LbpRegionPci(&Region, 0xffe, 2, TRUE, &Value));
    HOST_CHECK(WriteSize == 2 && Config[1][0xffe] == 0x98 && Config[1][0xfff] == 0xba);
    Value = 0;
    HOST_CHECK(LbpRegionPci(&Region, 0xfff, 1, FALSE, &Value) && Value == 0xba);
    ShortRead = TRUE;
    HOST_CHECK(!LbpRegionPci(&Region, 0x100, 4, FALSE, &Value));
    HOST_CHECK(!LbpRegionPci(&Region, 0, 4, FALSE, &Value));
    Config[1][0] = Config[1][1] = 0xff;
    Value = UINT64_MAX;
    HOST_CHECK(LbpRegionPci(&Region, 0, 4, FALSE, &Value) && Value == PCI_INVALID_VENDORID);
    ShortRead = FALSE;
    Config[1][0] = Config[1][1] = 0x34;
    ShortWrite = TRUE;
    HOST_CHECK(!LbpRegionPci(&Region, 0x100, 4, TRUE, &Value));
    ShortWrite = FALSE;
    Segment.Value.Number = 2;
    HOST_CHECK(!LbpRegionPci(&Region, 0, 2, FALSE, &Value));
    HOST_CHECK(!LbpRegionPci(&Region, 0, 2, TRUE, &Value));
    /* A segment counts with its lower 16 bits, a bus with all of them */
    Segment.Value.Number = 0x10001;
    Value = 0;
    HOST_CHECK(LbpRegionPci(&Region, 0x200, 1, FALSE, &Value) && Value == 0x34);
    Before = Reads + Writes;
    Segment.Value.Number = 1;
    HOST_CHECK(!LbpRegionPci(&Region, 0xfff, 2, FALSE, &Value));
    HOST_CHECK(!LbpRegionPci(&Region, MAXULONG, 4, TRUE, &Value));
    Bus.Value.Number = 256;
    HOST_CHECK(LbpRegionPci(&Region, 0, 2, FALSE, &Value) && (USHORT)Value == PCI_INVALID_VENDORID);
    HOST_CHECK(LbpRegionPci(&Region, 0, 4, FALSE, &Value) && Value == PCI_INVALID_VENDORID);
    HOST_CHECK(LbpRegionPci(&Region, 8, 4, FALSE, &Value) && Value == MAXULONG);
    HOST_CHECK(LbpRegionPci(&Region, 0x40, 4, TRUE, &Value));
    Bus.Value.Number = 3;
    Address.Value.Number = PCI_MAX_DEVICES << 16;
    HOST_CHECK(LbpRegionPci(&Region, 0, 1, TRUE, &Value));
    Address.Value.Number = (5 << 16) | PCI_MAX_FUNCTION;
    Value = 0;
    HOST_CHECK(LbpRegionPci(&Region, 0, 2, FALSE, &Value) && Value == 0xffff);
    HOST_CHECK(Reads + Writes == Before);

    /* A function that is not there reads as ones and takes every write, and so does one behind it */
    Address.Value.Number = (5 << 16) | 2;
    Missing = TRUE;
    for (ULONG Behind = 0; Behind < 2; ++Behind)
    {
        AML_NODE Below = {0};

        Below.Parent = &Function;
        Below.Child = &Address;
        Region.Parent = Behind ? &Below : &Function;
        for (ULONG Width = 1; Width <= 8; Width *= 2)
        {
            Value = 0;
            HOST_CHECK(LbpRegionPci(&Region, 0, Width, FALSE, &Value));
            HOST_CHECK(Value == (Width == 4 ? PCI_INVALID_VENDORID : UINT64_MAX >> (64 - 8 * Width)));
            Value = 0;
            HOST_CHECK(LbpRegionPci(&Region, 8, Width, FALSE, &Value) && Value == UINT64_MAX >> (64 - 8 * Width));
            HOST_CHECK(LbpRegionPci(&Region, 0x3c, Width, TRUE, &Value));
            HOST_CHECK(LbpRegionPci(&Region, 0x40, Width, TRUE, &Value));
        }
    }
    Missing = FALSE;
    Region.Parent = &Function;
    Device.Segment = 1;
    Device.BusNumber = 3;
    Device.SlotNumber.u.AsULONG = 5 | (2 << 5);
    Device.PciConfig.Status = PCI_STATUS_CAPABILITIES_LIST;
    Device.PciConfig.u.type1.CapabilitiesPtr = 0x40;
    Config[1][0x40] = PCI_CAPABILITY_ID_P2P_SSID;
    Config[0][0x40] = Config[0][0x41] = 0;
    HOST_CHECK(PciIdsBridgeSubsystem(&Device) == 0x34343434);
    Device.Segment = 0;
    HOST_CHECK(PciIdsBridgeSubsystem(&Device) == 0);
    Device.Segment = 1;
    Device.Node = &Function;
    LbpFunctions = &Device;
    Segment.Value.Number = 0;
    HOST_CHECK(LbpRegionPci(&Region, 0x200, 8, FALSE, &Value) && Value == 0x3434343434343434ULL);
    Device.Segment = MAXUSHORT;
    RtlFillMemory(Config[2], sizeof(Config[2]), 0x78);
    Value = 0;
    HOST_CHECK(LbpRegionPci(&Region, 0, 4, FALSE, &Value) && Value == 0x78787878);
    Value = 0;
    HOST_CHECK(LbpRegionPci(&Region, 0x100, 1, TRUE, &Value));
    HOST_CHECK(Config[2][0x100] == 0 && Config[0][0x100] == 0x12 && Config[1][0x100] == 0x34);
    Config[2][offsetof(PCI_COMMON_HEADER, HeaderType)] = PCI_DEVICE_TYPE | PCI_MULTIFUNCTION;
    Value = UINT64_MAX;
    Before = Writes;
    HOST_CHECK(LbpRegionPci(&Region, 0x04, 2, TRUE, &Value));
    HOST_CHECK(LbpRegionPci(&Region, 0x10, 4, TRUE, &Value));
    HOST_CHECK(LbpRegionPci(&Region, 0x2b, 2, TRUE, &Value));
    HOST_CHECK(LbpRegionPci(&Region, 0x2f, 2, TRUE, &Value));
    HOST_CHECK(LbpRegionPci(&Region, 0x3b, 2, TRUE, &Value));
    HOST_CHECK(Writes == Before && Config[2][0x10] == 0x78 && Config[2][0x30] == 0x78);
    HOST_CHECK(LbpRegionPci(&Region, 0x2c, 4, TRUE, &Value));
    HOST_CHECK(LbpRegionPci(&Region, 0x3c, 4, TRUE, &Value));
    HOST_CHECK(Writes == Before + 2 && Config[2][0x2c] == 0xff && Config[2][0x3f] == 0xff);
    Config[2][offsetof(PCI_COMMON_HEADER, HeaderType)] = PCI_BRIDGE_TYPE;
    HOST_CHECK(LbpRegionPci(&Region, 0x2c, 4, TRUE, &Value));
    HOST_CHECK(LbpRegionPci(&Region, 0x3c, 4, TRUE, &Value));
    HOST_CHECK(Writes == Before + 2);
    HOST_CHECK(LbpRegionPci(&Region, 0x40, 4, TRUE, &Value));
    HOST_CHECK(Writes == Before + 3);
    HOST_CHECK(!LbpRegionPci(&Region, 0, 0, FALSE, &Value));
    HOST_CHECK(!LbpRegionPci(&Region, 0, 9, FALSE, Guard));
    HOST_CHECK(!Guard[0] && !Guard[1]);
    LbpFunctions = NULL;
    Before = Reads + Writes;
    HOST_CHECK(!ReadSingleSegment(1, 3, Device.SlotNumber.u.AsULONG, &Value, 0, 1));
    HOST_CHECK(!WriteSingleSegment(1, 3, Device.SlotNumber.u.AsULONG, &Value, 0, 1));
    HOST_CHECK(Reads + Writes == Before);
    HOST_CHECK(ReadSingleSegment(0, 3, Device.SlotNumber.u.AsULONG, &Byte, 0, 1) == 1 && Byte == 0x12);
    Byte = 9;
    HOST_CHECK(WriteSingleSegment(0, 3, Device.SlotNumber.u.AsULONG, &Byte, 0x100, 1) == 1);
    HOST_CHECK(Config[0][0x100] == 9 && Config[1][0x100] == 0x34);
    return HOST_CHECK_DONE();
}
