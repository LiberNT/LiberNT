/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The command register of a PCI function once it is started
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/bus/pci.c"
#include <hostrt.h>

#define MESSAGE_LINE (CM_RESOURCE_INTERRUPT_LATCHED | CM_RESOURCE_INTERRUPT_MESSAGE)

static PCI_COMMON_CONFIG Config;

ULONG NTAPI
HalGetBusDataByOffset(BUS_DATA_TYPE Type, ULONG Bus, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    HOST_CHECK(Offset + Length <= sizeof(Config));
    memcpy(Buffer, (PUCHAR)&Config + Offset, Length);
    return Length;
}

ULONG NTAPI
HalSetBusDataByOffset(BUS_DATA_TYPE Type, ULONG Bus, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    HOST_CHECK(Offset + Length <= sizeof(Config));
    memcpy((PUCHAR)&Config + Offset, Buffer, Length);
    return Length;
}

ULONG_PTR NTAPI KeIpiGenericCall(PKIPI_BROADCAST_WORKER Function, ULONG_PTR Argument) { return Function(Argument); }
ULONG NTAPI KeQueryActiveProcessorCountEx(USHORT Group) { return 1; }

NTSTATUS NTAPI
RtlQueryRegistryValues(ULONG RelativeTo, PCWSTR Path, PRTL_QUERY_REGISTRY_TABLE Table, PVOID Context, PVOID Environment)
{
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

PCM_RESOURCE_LIST LbpResources(ULONG Count, INTERFACE_TYPE Type, ULONG BusNumber) { return NULL; }
NTSTATUS LbpCreateChild(PBUS_DEVICE Bus, PBUS_DEVICE *Child) { return STATUS_NOT_SUPPORTED; }
VOID LbpFindMessages(PBUS_DEVICE Device) { }
NTSTATUS LbpStartMessages(PBUS_DEVICE Device, PCM_RESOURCE_LIST Raw, PCM_RESOURCE_LIST Translated) { return STATUS_SUCCESS; }
AML_NODE *LbpFindFunction(AML_NODE *Root, ULONG Address) { return NULL; }
BOOLEAN NTAPI LbpRoute(ULONG Segment, UCHAR Bus, UCHAR Device, UCHAR Function, UCHAR Pin, PULONG Gsi, PUCHAR Polarity, PUCHAR Trigger) { return FALSE; }

static USHORT
Start(UCHAR Header, USHORT Command, UCHAR Space, UCHAR Interrupt, USHORT Flags)
{
    union { CM_RESOURCE_LIST List; UCHAR Bytes[sizeof(CM_RESOURCE_LIST) + 2 * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR)]; } Assigned = {0};
    PCM_PARTIAL_RESOURCE_LIST Partial = &Assigned.List.List[0].PartialResourceList;
    BUS_DEVICE Device = {0};

    memset(&Config, 0, sizeof(Config));
    Config.VendorID = 0x1022;
    Config.HeaderType = Header;
    Config.Command = Command;
    Device.Pci = TRUE;
    Device.PciConfig.HeaderType = Header;
    Assigned.List.Count = 1;
    if (Space != CmResourceTypeNull)
        Partial->PartialDescriptors[Partial->Count++].Type = Space;
    if (Interrupt != CmResourceTypeNull)
    {
        Partial->PartialDescriptors[Partial->Count].Type = Interrupt;
        Partial->PartialDescriptors[Partial->Count++].Flags = Flags;
    }
    HOST_CHECK(LbpConfigurePci(&Device, Partial->Count ? &Assigned.List : NULL, NULL) == STATUS_SUCCESS);
    return Config.Command;
}

int
main(void)
{
    const USHORT Memory = PCI_ENABLE_MEMORY_SPACE, Master = PCI_ENABLE_BUS_MASTER, Quiet = PCI_DISABLE_LEVEL_INTERRUPT;

    HOST_CHECK(Start(PCI_DEVICE_TYPE, 0, CmResourceTypeMemory, CmResourceTypeInterrupt, 0) == (Memory | Master));
    HOST_CHECK(Start(PCI_DEVICE_TYPE, Quiet, CmResourceTypeMemory, CmResourceTypeInterrupt, 0) == (Memory | Master));
    HOST_CHECK(Start(PCI_DEVICE_TYPE, 0, CmResourceTypePort, CmResourceTypeNull, 0) == (PCI_ENABLE_IO_SPACE | Master));
    HOST_CHECK(Start(PCI_DEVICE_TYPE, 0, CmResourceTypeMemory, CmResourceTypeInterrupt, MESSAGE_LINE) == (Memory | Master | Quiet));
    HOST_CHECK(Start(PCI_DEVICE_TYPE, Memory | Master, CmResourceTypeMemory, CmResourceTypeInterrupt, 0) == (Memory | Master));
    HOST_CHECK(Start(PCI_BRIDGE_TYPE, 0, CmResourceTypeNull, CmResourceTypeNull, 0) == Master);
    HOST_CHECK(Start(PCI_BRIDGE_TYPE, Memory, CmResourceTypeMemory, CmResourceTypeNull, 0) == (Memory | Master));
    HOST_CHECK(Start(PCI_DEVICE_TYPE, PCI_ENABLE_SERR, CmResourceTypeMemory, CmResourceTypeNull, 0) == (Memory | Master | PCI_ENABLE_SERR));
    return HOST_CHECK_DONE();
}
