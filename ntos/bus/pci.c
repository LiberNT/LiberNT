/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     PCI function discovery and resource assignment
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"

BOOLEAN
LbpConfig(PBUS_DEVICE Device, ULONG Offset, PVOID Data, ULONG Size, BOOLEAN Write)
{
    ULONG Done;

    /* Whatever answers in the slot of a function that was pulled out is another one */
    if (Device->Pci && Device->Absent)
        return FALSE;
    if (Write)
        Done = PciHalWriteConfig(Device->Segment, Device->BusNumber, Device->SlotNumber.u.AsULONG, Data, Offset, Size);
    else
        Done = PciHalReadConfig(Device->Segment, Device->BusNumber, Device->SlotNumber.u.AsULONG, Data, Offset, Size);
    return Done == Size;
}

typedef struct _BUS_BAR_PROBE
{
    PBUS_DEVICE Device;
    ULONG Count;
    ULONG Masks[PCI_TYPE0_ADDRESSES];
    volatile LONG Waiting;
    volatile LONG Finished;
    BOOLEAN Success;
} BUS_BAR_PROBE, *PBUS_BAR_PROBE;

static struct
{
    ULONG Bus;
    PCI_SLOT_NUMBER Slot;
} LbpDebuggers[2];
static ULONG LbpDebuggerCount;

VOID
LbpLocateDebugger(VOID)
{
    WCHAR Path[] = L"PCI\\Debug\\0";
    RTL_QUERY_REGISTRY_TABLE Query[3] = {0};
    ULONG Bus, Slot, I;

    PAGED_CODE();
    for (I = 0; I < 2; ++I)
    {
        Query[I].Flags = RTL_QUERY_REGISTRY_DIRECT | RTL_QUERY_REGISTRY_REQUIRED | RTL_QUERY_REGISTRY_TYPECHECK;
        Query[I].DefaultType = (REG_DWORD << RTL_QUERY_REGISTRY_TYPECHECK_SHIFT) | REG_NONE;
    }
    Query[0].Name = L"Bus";
    Query[0].EntryContext = &Bus;
    Query[1].Name = L"Slot";
    Query[1].EntryContext = &Slot;
    LbpDebuggerCount = 0;
    for (I = 0; I < RTL_NUMBER_OF(LbpDebuggers); ++I)
    {
        Path[RTL_NUMBER_OF(Path) - 2] = (WCHAR)(L'0' + I);
        if (!NT_SUCCESS(RtlQueryRegistryValues(RTL_REGISTRY_SERVICES, Path, Query, NULL, NULL)))
            continue;
        LbpDebuggers[LbpDebuggerCount].Bus = Bus;
        LbpDebuggers[LbpDebuggerCount++].Slot.u.AsULONG = Slot;
    }
    ASSERT(LbpDebuggerCount <= RTL_NUMBER_OF(LbpDebuggers));
}

BOOLEAN
LbpDebuggerPath(PBUS_DEVICE Device)
{
    PPCI_COMMON_CONFIG Config = &Device->PciConfig;
    ULONG I;

    /* FIXME: the HAL records no segment for the debugger's device, so segment zero is assumed. */
    if (!Device->Pci || Device->Fdo || Device->Segment)
        return FALSE;
    for (I = 0; I < LbpDebuggerCount; ++I)
    {
        if (LbpDebuggers[I].Bus == Device->BusNumber && LbpDebuggers[I].Slot.u.AsULONG == Device->SlotNumber.u.AsULONG)
            return TRUE;
        if (PCI_CONFIGURATION_TYPE(Config) == PCI_BRIDGE_TYPE && LbpDebuggers[I].Bus >= Config->u.type1.SecondaryBus &&
            LbpDebuggers[I].Bus <= Config->u.type1.SubordinateBus)
            return TRUE;
    }
    return FALSE;
}

static BOOLEAN
LbpSizeBars(PBUS_BAR_PROBE Probe)
{
    PBUS_DEVICE Device = Probe->Device;
    PPCI_COMMON_CONFIG Config = &Device->PciConfig;
    USHORT Command = Config->Command, Quiet = Command & ~(PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_IO_SPACE);
    ULONG Index, Offset, Ones = MAXULONG;
    BOOLEAN Success = TRUE;

    /* A host bridge carries the processors' own accesses. */
    if (!Probe->Count || (Config->BaseClass == PCI_CLASS_BRIDGE_DEV && Config->SubClass == PCI_SUBCLASS_BR_HOST))
        Quiet = Command;
    if (Command != Quiet &&
        !LbpConfig(Device, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), &Quiet, sizeof(Quiet), TRUE))
        return FALSE;
    for (Index = 0; Index < Probe->Count && Success; ++Index)
    {
        Offset = FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses) + Index * sizeof(ULONG);
        if (!LbpConfig(Device, Offset, &Ones, sizeof(Ones), TRUE))
        {
            Success = FALSE;
            break;
        }
        Success = LbpConfig(Device, Offset, &Probe->Masks[Index], sizeof(ULONG), FALSE);
        if (!LbpConfig(Device, Offset, &Config->u.type0.BaseAddresses[Index], sizeof(ULONG), TRUE))
            Success = FALSE;
    }
    if (Command != Quiet &&
        !LbpConfig(Device, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), &Command, sizeof(Command), TRUE))
        Success = FALSE;
    return Success;
}

static ULONG_PTR NTAPI
LbpSizeBarsAlone(ULONG_PTR Argument)
{
    PBUS_BAR_PROBE Probe = (PBUS_BAR_PROBE)Argument;
    LONG Waiting = InterlockedDecrement(&Probe->Waiting);

    ASSERT(Waiting >= 0);
    if (!Waiting)
    {
        Probe->Success = LbpSizeBars(Probe);
        InterlockedExchange(&Probe->Finished, TRUE);
        return 0;
    }
    while (!ReadAcquire(&Probe->Finished))
        YieldProcessor();
    return 0;
}

/* A bus without an entry of its own takes the pins of the bridge above it, rotated by the device number. */
static BOOLEAN
LbpPciRoute(PBUS_DEVICE Device, UCHAR Pin, PULONG Gsi, PUCHAR Trigger)
{
    ASSERT(Pin >= 1 && Pin <= 4);
    while (!LbpRoute(Device->Segment, (UCHAR)Device->BusNumber, (UCHAR)Device->SlotNumber.u.bits.DeviceNumber,
                     (UCHAR)Device->SlotNumber.u.bits.FunctionNumber, Pin, Gsi, NULL, Trigger))
    {
        if (!Device->Bridge)
            return FALSE;
        Pin = (UCHAR)((Pin - 1 + Device->SlotNumber.u.bits.DeviceNumber) % 4 + 1);
        ASSERT(Device->Bridge->BusNumber < Device->BusNumber);
        Device = Device->Bridge;
    }
    return TRUE;
}

static NTSTATUS
LbpPciResources(PBUS_DEVICE Device)
{
    PPCI_COMMON_CONFIG Config = &Device->PciConfig;
    BUS_BAR_PROBE Probe = {0};
    ULONG Count, Room, Index, Value;
    BOOLEAN Port, Wide;
    ULONG Line;
    UCHAR Pin, Trigger = HAL_ACPI_TRIGGER_LEVEL;
    ULONGLONG Address, Size, Mask;
    PCM_PARTIAL_RESOURCE_LIST List;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Resource;
    PBUS_RANGE Range;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!Device->Resources && !Device->RangeCount);
    Count = PCI_CONFIGURATION_TYPE(Config) == PCI_DEVICE_TYPE ? PCI_TYPE0_ADDRESSES :
            PCI_CONFIGURATION_TYPE(Config) == PCI_BRIDGE_TYPE ? PCI_TYPE1_ADDRESSES : 0;
    Room = Count + 1 + (PCI_CONFIGURATION_TYPE(Config) == PCI_BRIDGE_TYPE ? LBP_MAX_WINDOWS : 0);
    Device->Resources = LbpResources(Room, PCIBus, Device->BusNumber);
    if (!Device->Resources)
        return STATUS_INSUFFICIENT_RESOURCES;
    List = &Device->Resources->List->PartialResourceList;
    Probe.Device = Device;
    Probe.Count = Count;
    if (LbpDebuggerPath(Device))
    {
        /* The debugger uses its device from any processor. */
        Probe.Waiting = (LONG)KeQueryActiveProcessorCountEx(ALL_PROCESSOR_GROUPS);
        KeIpiGenericCall(LbpSizeBarsAlone, (ULONG_PTR)&Probe);
        ASSERT(!Probe.Waiting);
        ASSERT(Probe.Finished);
    }
    else
        Probe.Success = LbpSizeBars(&Probe);
    if (!Probe.Success)
        return STATUS_DEVICE_CONFIGURATION_ERROR;

    for (Index = 0; Index < Count; ++Index)
    {
        Value = Config->u.type0.BaseAddresses[Index];
        Port = !!(Value & PCI_ADDRESS_IO_SPACE);
        Wide = !Port && (Value & PCI_ADDRESS_MEMORY_TYPE_MASK) == PCI_TYPE_64BIT;
        if (Wide && Index + 1 == Count)
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        Address = Value & (Port ? PCI_ADDRESS_IO_ADDRESS_MASK : PCI_ADDRESS_MEMORY_ADDRESS_MASK);
        Mask = Probe.Masks[Index] & (Port ? PCI_ADDRESS_IO_ADDRESS_MASK : PCI_ADDRESS_MEMORY_ADDRESS_MASK);
        Range = &Device->Ranges[Device->RangeCount];
        Range->Index = (UCHAR)Index;
        if (Wide)
        {
            Address |= (ULONGLONG)Config->u.type0.BaseAddresses[++Index] << 32;
            Mask |= (ULONGLONG)Probe.Masks[Index] << 32;
        }
        if (!Mask)
            continue;
        Size = Mask & (0ULL - Mask);
        if (Address > MAXULONGLONG - (Size - 1))
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        Range->Length = Size;
        Range->Start = Range->Home = Address;
        Range->Port = Port;
        Range->Prefetchable = !Port && (Value & PCI_ADDRESS_MEMORY_PREFETCHABLE);
        Range->Wide = Wide;
        ++Device->RangeCount;
    }
    Status = LbpListRanges(Device);
    if (!NT_SUCCESS(Status))
        return Status;
    if (PCI_CONFIGURATION_TYPE(Config) == PCI_BRIDGE_TYPE)
        LbpAddWindows(Device, List);

    Line = Config->u.type0.InterruptLine;
    Pin = Config->u.type0.InterruptPin;
    if (Pin && Pin <= 4)
    {
        /* A _PRT GSI need not fit in the eight-bit Interrupt Line register. */
        if (!LbpPciRoute(Device, Pin, &Line, &Trigger) &&
            (!Line || Line == MAXUCHAR))
            return STATUS_SUCCESS;
        Resource = &List->PartialDescriptors[List->Count++];
        Resource->Type = CmResourceTypeInterrupt;
        Resource->ShareDisposition = CmResourceShareShared;
        Resource->Flags = Trigger == HAL_ACPI_TRIGGER_EDGE ? CM_RESOURCE_INTERRUPT_LATCHED : CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE;
        Resource->u.Interrupt.Level = Line;
        Resource->u.Interrupt.Vector = Line;
        Resource->u.Interrupt.Affinity = (KAFFINITY)-1;
    }
    ASSERT(List->Count <= Room);
    return STATUS_SUCCESS;
}

NTSTATUS
LbpConfigurePci(PBUS_DEVICE Device, PCM_RESOURCE_LIST Resources, PCM_RESOURCE_LIST Translated)
{
    USHORT Command, Enabled;
    ULONG Index;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    NTSTATUS Status;

    PAGED_CODE();
    Status = LbpWakeFunction(Device);
    if (!NT_SUCCESS(Status))
        return Status;
    LbpMatchPayload(Device);
    if (!LbpConfig(Device, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), &Command, sizeof(Command), FALSE))
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    if (!Resources)
        Resources = Device->Resources;
    if (Resources && Resources->Count)
    {
        Status = LbpPlaceRanges(Device, Resources, &Command);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    /* A function's DMA, its messages and every transfer from behind a bridge need it, and firmware may leave it off */
    Enabled = Command | PCI_ENABLE_BUS_MASTER;
    if (Resources && Resources->Count)
    {
        for (Index = 0; Index < Resources->List->PartialResourceList.Count; ++Index)
        {
            Descriptor = &Resources->List->PartialResourceList.PartialDescriptors[Index];
            if (Descriptor->Type == CmResourceTypeMemory || Descriptor->Type == CmResourceTypeMemoryLarge)
                Enabled |= PCI_ENABLE_MEMORY_SPACE;
            else if (Descriptor->Type == CmResourceTypePort)
                Enabled |= PCI_ENABLE_IO_SPACE;
            else if (Descriptor->Type == CmResourceTypeInterrupt && (Descriptor->Flags & CM_RESOURCE_INTERRUPT_MESSAGE))
                Enabled |= PCI_DISABLE_LEVEL_INTERRUPT;
            else if (Descriptor->Type == CmResourceTypeInterrupt)
                Enabled &= ~PCI_DISABLE_LEVEL_INTERRUPT;
        }
    }
    ASSERT(Enabled & PCI_ENABLE_BUS_MASTER);
    if (Enabled != Command && !LbpConfig(Device, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), &Enabled, sizeof(Enabled), TRUE))
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    return LbpStartMessages(Device, Resources, Translated);
}

static NTSTATUS
LbpAddFunction(PBUS_DEVICE Bus, PCI_SLOT_NUMBER Slot, const PCI_COMMON_HEADER *Header)
{
    PBUS_DEVICE Child;
    NTSTATUS Status;

    Status = LbpCreateChild(Bus, &Child);
    if (!NT_SUCCESS(Status))
        return Status;
    Child->SlotNumber = Slot;
    Child->Address = ((ULONG)Slot.u.bits.DeviceNumber << 16) | Slot.u.bits.FunctionNumber;
    Child->Node = LbpFindFunction(Bus->Node, Child->Address);
    C_ASSERT(sizeof(*Header) == PCI_COMMON_HDR_LENGTH);
    RtlCopyMemory(&Child->PciConfig, Header, sizeof(*Header));
    Status = LbpPciResources(Child);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("PCI: %02lx:%02x.%u is left out, its ranges cannot be read, 0x%08lx\n", Bus->BusNumber, Slot.u.bits.DeviceNumber,
                Slot.u.bits.FunctionNumber, Status);
        LbpDeleteChild(Child);
        return Status == STATUS_INSUFFICIENT_RESOURCES ? Status : STATUS_SUCCESS;
    }
    LbpFindMessages(Child);
    LbpReadPowerAbility(Child);
    LbpReadSlot(Child);
    return STATUS_SUCCESS;
}

/* The function in a slot; Gone: one of the same model that was pulled out and is not removed yet */
static PBUS_DEVICE
LbpFindChild(PBUS_DEVICE Bus, PCI_SLOT_NUMBER Slot, const PCI_COMMON_HEADER *Gone)
{
    PLIST_ENTRY Link;

    ASSERT(Bus->Lock.OwnerThread == KeGetCurrentThread());
    for (Link = Bus->Children.Flink; Link != &Bus->Children; Link = Link->Flink)
    {
        PBUS_DEVICE Child = CONTAINING_RECORD(Link, BUS_DEVICE, Link);

        if (Child->SlotNumber.u.AsULONG == Slot.u.AsULONG && Child->Absent == (Gone != NULL) &&
            (!Gone || (Child->PciConfig.VendorID == Gone->VendorID && Child->PciConfig.DeviceID == Gone->DeviceID)))
            return Child;
    }
    return NULL;
}

/* Adds the functions that have no device yet */
static NTSTATUS
LbpScanPci(PBUS_DEVICE Bus)
{
    PCI_SLOT_NUMBER Slot = {0};
    PCI_COMMON_HEADER Header;
    ULONG Device, Function;
    PBUS_DEVICE Child;
    UCHAR Type;
    NTSTATUS Status;

    for (Device = 0; Device < PCI_MAX_DEVICES; ++Device)
    {
        Slot.u.bits.DeviceNumber = Device;
        for (Function = 0; Function < PCI_MAX_FUNCTION; ++Function)
        {
            Slot.u.bits.FunctionNumber = Function;
            Child = LbpFindChild(Bus, Slot, NULL);
            if (Child)
                Type = Child->PciConfig.HeaderType;
            else if (PciHalReadConfig(Bus->Segment, Bus->BusNumber, Slot.u.AsULONG, &Header, 0, sizeof(ULONG)) != sizeof(ULONG) ||
                     !Header.VendorID || Header.VendorID == PCI_INVALID_VENDORID ||
                     PciHalReadConfig(Bus->Segment, Bus->BusNumber, Slot.u.AsULONG, &Header, 0, sizeof(Header)) != sizeof(Header) ||
                     Header.VendorID == PCI_INVALID_VENDORID)
            {
                if (!Function)
                    break;
                continue;
            }
            else
            {
                Type = Header.HeaderType;
                /* It has the name of the one before it, which has to go first */
                if (LbpFindChild(Bus, Slot, &Header))
                    Bus->Rescan = TRUE;
                else
                {
                    Status = LbpAddFunction(Bus, Slot, &Header);
                    if (!NT_SUCCESS(Status))
                        return Status;
                }
            }
            if (!Function && !(Type & PCI_MULTIFUNCTION))
                break;
        }
    }
    return STATUS_SUCCESS;
}

NTSTATUS
LbpDiscoverPci(PBUS_DEVICE Bus)
{
    PAGED_CODE();
    ASSERT(Bus->Pci && Bus->Fdo);
    ASSERT(Bus->Lock.OwnerThread == KeGetCurrentThread());
    /* TODO: a bridge that is plugged in while the system runs gets no bus numbers */
    if (Bus->BusNumber > Bus->LastBus || Bus->LastBus > MAXUCHAR ||
        (Bus->Bridge && Bus->BusNumber <= Bus->Bridge->BusNumber))
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    return LbpScanPci(Bus);
}

static BOOLEAN
LbpAnswers(PBUS_DEVICE Child)
{
    USHORT Id[2];

    return LbpConfig(Child, 0, Id, sizeof(Id), FALSE) && Id[0] == Child->PciConfig.VendorID && Id[1] == Child->PciConfig.DeviceID;
}

/* One that was switched off does not answer, and one in a reset does so only once its lock is free */
static BOOLEAN
LbpStillThere(PBUS_DEVICE Child)
{
    BOOLEAN There;

    if (LbpAnswers(Child))
        return TRUE;
    KeWaitForSingleObject(&Child->Lock, Executive, KernelMode, FALSE, NULL);
    There = Child->PowerLost || LbpAnswers(Child);
    KeReleaseMutex(&Child->Lock, FALSE);
    return There;
}

/* Finds out what was plugged in and pulled out since the last time */
VOID
LbpRefreshPci(PBUS_DEVICE Bus)
{
    PLIST_ENTRY Last, Link, Next;
    BOOLEAN Awake = TRUE;

    PAGED_CODE();
    ASSERT(Bus->Pci && Bus->Fdo && Bus->Started);
    ASSERT(Bus->Lock.OwnerThread == KeGetCurrentThread());
    if (Bus->Bridge)
    {
        KeWaitForSingleObject(&Bus->Bridge->Lock, Executive, KernelMode, FALSE, NULL);
        Awake = LbpAwake(Bus->Bridge);
        KeReleaseMutex(&Bus->Bridge->Lock, FALSE);
    }
    /* Nothing answers behind a bridge that sleeps */
    if (!Awake)
        return;
    for (Link = Bus->Children.Flink; Link != &Bus->Children; Link = Next)
    {
        PBUS_DEVICE Child = CONTAINING_RECORD(Link, BUS_DEVICE, Link);

        Next = Link->Flink;
        if (Child->Absent || LbpStillThere(Child))
            continue;
        Child->Absent = TRUE;
        if (!Child->Reported)
            LbpDeleteChild(Child);
    }
    Last = Bus->Children.Blink;
    if (!NT_SUCCESS(LbpScanPci(Bus)))
        DPRINT1("PCI: not every device on bus %02lx could be added\n", Bus->BusNumber);
    for (Link = Last->Flink; Link != &Bus->Children; Link = Link->Flink)
    {
        PBUS_DEVICE Child = CONTAINING_RECORD(Link, BUS_DEVICE, Link);

        ASSERT(!Child->Reported && !Child->Absent);
        if (Child->Node)
            LbpBindFunction(Child);
        Child->Self->Flags &= ~DO_DEVICE_INITIALIZING;
    }
}

/* A device waits for the one before it to be removed */
VOID
LbpAnnounceSlot(PBUS_DEVICE Bus)
{
    ASSERT(Bus->Lock.OwnerThread == KeGetCurrentThread());
    if (!Bus->Pci || !Bus->Rescan)
        return;
    Bus->Rescan = FALSE;
    if (!Bus->Missing)
        IoInvalidateDeviceRelations(Bus->Physical, BusRelations);
}
