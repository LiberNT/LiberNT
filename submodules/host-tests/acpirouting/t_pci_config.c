/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     ACPI PCI_Config operations on overlapping bus numbers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <hostcheck.h>

unsigned int HostChecks, HostCheckFailures;
int HostTestFailures;

#define PCI_EXTENDED_CONFIG_LENGTH 4096
#define PCI_COMMON_HDR_LENGTH 64
#define PCI_STATUS_CAPABILITIES_LIST 0x10
#define PCI_CAPABILITY_ID_P2P_SSID 0x0d
#define PCIConfiguration 4
#define MAXUSHORT 0xffff
#define MAXUCHAR 0xff
#define _In_reads_bytes_(n)
#define RtlFillMemory(p, n, v) memset(p, v, n)
#define _Out_writes_bytes_(n)
typedef ULONG BUS_DATA_TYPE;
typedef struct
{
    union
    {
        ULONG AsULONG;
        struct { ULONG DeviceNumber : 5, FunctionNumber : 3, Reserved : 24; } bits;
    } u;
} PCI_SLOT_NUMBER;
typedef struct
{
    USHORT Segment;
    ULONG BusNumber;
    PCI_SLOT_NUMBER SlotNumber;
    struct
    {
        USHORT Status;
        union { struct { UCHAR CapabilitiesPtr; } type1; } u;
    } PciConfig;
} PCI_DEVICE, *PPCI_DEVICE;

static UCHAR Config[3][PCI_EXTENDED_CONFIG_LENGTH];
static ULONG Reads, Writes, WriteSize;
static BOOLEAN ShortRead, ShortWrite;

ULONG
NTAPI
HalGetPciConfigDataByOffset(USHORT Segment, ULONG Bus, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    ++Reads;
    if (Segment == MAXUSHORT)
        Segment = 2;
    else if (Segment > 1)
        return 0;
    if (Bus != 3 || Slot != (5 | (2 << 5)) || Offset >= PCI_EXTENDED_CONFIG_LENGTH ||
        Length > PCI_EXTENDED_CONFIG_LENGTH - Offset)
        return 0;
    if (ShortRead && Offset == 0x100 && Length)
        --Length;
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
    if (ShortWrite || Bus != 3 || Slot != (5 | (2 << 5)) || Offset >= PCI_EXTENDED_CONFIG_LENGTH ||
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
#include "acpi_config.h"
#include "pci_ids.h"
#include "bridge.h"

int main(void)
{
    PCI_DEVICE Device = {0};
    ACPI_PCI_ID Id = {1, 3, 5, 2};
    UINT64 Value = 0;
    ULONG Before;
    UCHAR Secondary = 0, Subordinate = 0;

    RtlFillMemory(Config[0], sizeof(Config[0]), 0x12);
    RtlFillMemory(Config[1], sizeof(Config[1]), 0x34);
    HOST_CHECK(AcpiOsReadPciConfiguration(&Id, 0x100, &Value, 32) == AE_OK);
    HOST_CHECK(Value == 0x34343434);
    HOST_CHECK(AcpiOsWritePciConfiguration(&Id, 0x101, 0x9a, 8) == AE_OK);
    HOST_CHECK(Writes == 1 && WriteSize == 1);
    HOST_CHECK(Config[1][0x101] == 0x9a && Config[0][0x101] == 0x12);
    HOST_CHECK(Config[1][0x100] == 0x34 && Config[1][0x102] == 0x34);
    HOST_CHECK(AcpiOsWritePciConfiguration(&Id, 0xffe, 0xba98, 16) == AE_OK);
    HOST_CHECK(WriteSize == 2 && Config[1][0xffe] == 0x98 && Config[1][0xfff] == 0xba);
    HOST_CHECK(AcpiOsReadPciConfiguration(&Id, 0xfff, &Value, 8) == AE_OK && Value == 0xba);

    ShortRead = TRUE;
    HOST_CHECK(AcpiOsReadPciConfiguration(&Id, 0x100, &Value, 32) == AE_OK && Value == 0xffffffff);
    ShortRead = FALSE;
    ShortWrite = TRUE;
    HOST_CHECK(AcpiOsWritePciConfiguration(&Id, 0x100, 1, 32) == AE_ERROR);
    ShortWrite = FALSE;
    Before = Writes;
    Id.Segment = 2;
    HOST_CHECK(AcpiOsReadPciConfiguration(&Id, 0, &Value, 16) == AE_OK && Value == 0xffff);
    HOST_CHECK(AcpiOsWritePciConfiguration(&Id, 0, 0, 16) == AE_OK);
    HOST_CHECK(Writes == Before);

    Id.Segment = 1;
    Before = Reads + Writes;
    HOST_CHECK(AcpiOsReadPciConfiguration(&Id, 0xfff, &Value, 16) == AE_BAD_PARAMETER);
    HOST_CHECK(AcpiOsWritePciConfiguration(&Id, 0xffffffff, 0, 32) == AE_BAD_PARAMETER);
    HOST_CHECK(AcpiOsWritePciConfiguration(&Id, 0, 0, 24) == AE_BAD_PARAMETER);
    Id.Bus = 256;
    HOST_CHECK(AcpiOsReadPciConfiguration(&Id, 0, &Value, 8) == AE_BAD_PARAMETER);
    Id.Bus = 3;
    Id.Device = PCI_MAX_DEVICES;
    HOST_CHECK(AcpiOsWritePciConfiguration(&Id, 0, 0, 8) == AE_BAD_PARAMETER);
    Id.Device = 5;
    Id.Function = PCI_MAX_FUNCTION;
    HOST_CHECK(AcpiOsReadPciConfiguration(&Id, 0, &Value, 8) == AE_BAD_PARAMETER);
    HOST_CHECK(Reads + Writes == Before);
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
    Config[1][0x0e] = PCI_BRIDGE_TYPE | PCI_MULTIFUNCTION;
    Config[1][0x19] = 4;
    Config[1][0x1a] = 9;
    HOST_CHECK(AcpiReadPciBridgeBuses(1, 3, 5, 2, &Secondary, &Subordinate));
    HOST_CHECK(Secondary == 4 && Subordinate == 9);
    HOST_CHECK(!AcpiReadPciBridgeBuses(0, 3, 5, 2, &Secondary, &Subordinate));
    Id.Function = 2;
    HOST_CHECK(AcpiOsReadPciConfiguration(&Id, 0x200, &Value, 64) == AE_OK && Value == 0x3434343434343434ULL);
    HOST_CHECK(AcpiOsReadPciConfiguration(NULL, 0, &Value, 8) == AE_BAD_PARAMETER);
    HOST_CHECK(AcpiOsReadPciConfiguration(&Id, 0, NULL, 8) == AE_BAD_PARAMETER);
    Id.Segment = MAXUSHORT;
    RtlFillMemory(Config[2], sizeof(Config[2]), 0x78);
    HOST_CHECK(AcpiOsReadPciConfiguration(&Id, 0, &Value, 32) == AE_OK && Value == 0x78787878);
    HOST_CHECK(AcpiOsWritePciConfiguration(&Id, 0x100, 0, 8) == AE_OK);
    HOST_CHECK(Config[2][0x100] == 0 && Config[0][0x100] == 0x12 && Config[1][0x100] == 0x34);
    Before = Reads + Writes;
    HOST_CHECK(!ReadSingleSegment(1, 3, Device.SlotNumber.u.AsULONG, &Value, 0, 1));
    HOST_CHECK(!WriteSingleSegment(1, 3, Device.SlotNumber.u.AsULONG, &Value, 0, 1));
    HOST_CHECK(Reads + Writes == Before);
    HOST_CHECK(ReadSingleSegment(0, 3, Device.SlotNumber.u.AsULONG, &Secondary, 0, 1) == 1 && Secondary == 0x12);
    HOST_CHECK(WriteSingleSegment(0, 3, Device.SlotNumber.u.AsULONG, &Subordinate, 0x100, 1) == 1);
    HOST_CHECK(Config[0][0x100] == 9 && Config[1][0x100] == 0x34);
    HOST_CHECK(!HostTestFailures);
    return HOST_CHECK_DONE();
}
