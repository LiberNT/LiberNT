/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The command register, power state and addresses of a PCI function once it is started
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/bus/pci.c"
#include "ntos/bus/pcicap.c"
#include <hostrt.h>

#define MESSAGE_LINE (CM_RESOURCE_INTERRUPT_LATCHED | CM_RESOURCE_INTERRUPT_MESSAGE)

#define PM_OFFSET 0x50
#define PMCSR (PM_OFFSET + FIELD_OFFSET(PCI_PM_CAPABILITY, PMCSR))
#define PMCSR_STATE 3
#define PMCSR_NO_SOFT_RESET 8
#define PMCSR_PME_STATUS 0x8000

static PCI_COMMON_CONFIG Config;
static ULONG Waited, Written, Firmware, Early;
static BOOLEAN Dark;

static PUSHORT
Register(ULONG Offset)
{
    return (PUSHORT)((PUCHAR)&Config + Offset);
}

/* What a function forgets when it loses its power or leaves D3hot with a soft reset */
static VOID
Reset(VOID)
{
    Config.Command = 0;
    Config.CacheLineSize = 0;
    Config.u.type0.InterruptLine = 0;
    memset(&Config.u, 0, FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.CapabilitiesPtr) - FIELD_OFFSET(PCI_COMMON_CONFIG, u));
    Waited = 0;
}

ULONG NTAPI
HalGetBusDataByOffset(BUS_DATA_TYPE Type, ULONG Bus, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    HOST_CHECK(Offset + Length <= sizeof(Config));
    memcpy(Buffer, (PUCHAR)&Config + Offset, Length);
    if (Dark)
        memset(Buffer, 0xFF, Length);
    return Length;
}

ULONG NTAPI
HalSetBusDataByOffset(BUS_DATA_TYPE Type, ULONG Bus, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    USHORT Before = *Register(PMCSR), Value;

    HOST_CHECK(Offset + Length <= sizeof(Config));
    HOST_CHECK(!Dark);
    if (Offset == PMCSR)
    {
        HOST_CHECK(Length == sizeof(USHORT));
        Value = *(PUSHORT)Buffer;
        *Register(PMCSR) = (USHORT)((Value & ~PMCSR_PME_STATUS) | (Before & ~Value & PMCSR_PME_STATUS));
        if ((Before & PMCSR_STATE) == 3 && !(Value & PMCSR_STATE))
        {
            Waited = 0;
            if (!(Before & PMCSR_NO_SOFT_RESET))
                Reset();
        }
        return Length;
    }
    /* A function out of D3hot takes no request for ten milliseconds */
    if (Waited < 10)
        ++Early;
    ++Written;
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

NTSTATUS NTAPI
KeDelayExecutionThread(KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Interval)
{
    HOST_CHECK(Mode == KernelMode && !Alertable && Interval->QuadPart < 0);
    Waited += (ULONG)(-Interval->QuadPart / 10000);
    return STATUS_SUCCESS;
}

NTSTATUS
LbpSetPower(PBUS_DEVICE Device, DEVICE_POWER_STATE State)
{
    HOST_CHECK(Device->Node && State == PowerDeviceD0);
    ++Firmware;
    Dark = FALSE;
    Reset();
    *Register(PMCSR) &= ~PMCSR_STATE;
    Device->PowerState = State;
    return STATUS_SUCCESS;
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

/* A memory function at 0xFE000000 that was left in a power state, started again */
static VOID
Wake(UCHAR Header, USHORT Power, DEVICE_POWER_STATE Tracked)
{
    union { CM_RESOURCE_LIST List; UCHAR Bytes[sizeof(CM_RESOURCE_LIST) + sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR)]; } Assigned = {0};
    const USHORT Command = PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER;
    BUS_DEVICE Device = {0};
    AML_NODE *Node = calloc(1, 4096);
    PPCI_PM_CAPABILITY Capability = (PPCI_PM_CAPABILITY)((PUCHAR)&Config + PM_OFFSET);

    HOST_CHECK(Node != NULL);
    memset(&Config, 0, sizeof(Config));
    Config.VendorID = 0x1022;
    Config.HeaderType = Header;
    Config.Status = PCI_STATUS_CAPABILITIES_LIST;
    Config.CacheLineSize = 16;
    if (Header == PCI_DEVICE_TYPE)
    {
        Config.u.type0.BaseAddresses[0] = 0xFE000000;
        Config.u.type0.BaseAddresses[2] = 0xD000000C;
        Config.u.type0.BaseAddresses[3] = 1;
    }
    else
    {
        Config.u.type1.PrimaryBus = 1;
        Config.u.type1.SecondaryBus = 2;
        Config.u.type1.SubordinateBus = 5;
        Config.u.type1.MemoryBase = 0xFE00;
        Config.u.type1.MemoryLimit = 0xFE10;
    }
    Config.u.type0.CapabilitiesPtr = PM_OFFSET;
    Config.u.type0.InterruptLine = 11;
    Capability->Header.CapabilityID = PCI_CAPABILITY_ID_POWER_MANAGEMENT;
    *Register(PMCSR) = Power;
    Device.Pci = TRUE;
    Device.PciConfig = Config;
    if (Tracked != PowerDeviceUnspecified)
        Device.Node = Node;
    Device.PowerState = Tracked;
    Dark = Tracked == PowerDeviceD3;
    Waited = 10;
    Written = Firmware = Early = 0;
    Assigned.List.Count = 1;
    Assigned.List.List[0].PartialResourceList.Count = 1;
    Assigned.List.List[0].PartialResourceList.PartialDescriptors[0].Type = CmResourceTypeMemory;

    HOST_CHECK(LbpConfigurePci(&Device, &Assigned.List, NULL) == STATUS_SUCCESS);
    HOST_CHECK(!Dark);
    HOST_CHECK(Firmware == (Tracked == PowerDeviceD3));
    HOST_CHECK(!(*Register(PMCSR) & PMCSR_STATE));
    HOST_CHECK((*Register(PMCSR) & ~PMCSR_STATE) == (Power & ~PMCSR_STATE));
    HOST_CHECK(!Early);
    HOST_CHECK(Config.Command == Command);
    HOST_CHECK(Config.CacheLineSize == 16);
    HOST_CHECK(!memcmp(&Config.u, &Device.PciConfig.u, FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.CapabilitiesPtr) - FIELD_OFFSET(PCI_COMMON_CONFIG, u)));
    HOST_CHECK(Config.u.type0.InterruptLine == 11);
    /* Nothing is written back to a function that kept its registers */
    if (Tracked != PowerDeviceD3 && (!(Power & PMCSR_STATE) || (Power & PMCSR_NO_SOFT_RESET)))
        HOST_CHECK(Written == 1);
    free(Node);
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

    Wake(PCI_DEVICE_TYPE, 0, PowerDeviceUnspecified);
    Wake(PCI_DEVICE_TYPE, 0, PowerDeviceD0);
    Wake(PCI_DEVICE_TYPE, 3, PowerDeviceUnspecified);
    Wake(PCI_DEVICE_TYPE, 3 | PMCSR_PME_STATUS, PowerDeviceUnspecified);
    Wake(PCI_DEVICE_TYPE, 3 | PMCSR_NO_SOFT_RESET, PowerDeviceUnspecified);
    Wake(PCI_DEVICE_TYPE, 0, PowerDeviceD3);
    Wake(PCI_DEVICE_TYPE, 3, PowerDeviceD3);
    Wake(PCI_BRIDGE_TYPE, 3, PowerDeviceUnspecified);
    return HOST_CHECK_DONE();
}
