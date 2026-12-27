/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The ranges a PCI-to-PCI bridge forwards to the bus below it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"

/* Low bits of the base and limit registers (PCI-to-PCI Bridge Architecture Specification 1.2, 3.2.5.6 and 3.2.5.9) */
#define WINDOW_KIND_MASK 0xF
#define WINDOW_KIND_WIDE 1

#define PORT_WINDOW_UNIT 0x1000

static VOID
LbpAddWindow(PBUS_DEVICE Device, PCM_PARTIAL_RESOURCE_LIST List, UCHAR Type, USHORT Flags, ULONGLONG Base, ULONGLONG Limit)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Window = &List->PartialDescriptors[List->Count];
    ULONGLONG Length;
    NTSTATUS Status;

    /* A closed window has its base above its limit, and one the bridge does not implement reads zero */
    if (Base > Limit || !Base)
        return;
    Length = Limit - Base + 1;
    ASSERT(Length);
    Window->ShareDisposition = CmResourceShareDeviceExclusive;
    Window->Flags = Flags;
    Status = Length > CM_RESOURCE_MEMORY_LARGE_48_MAXLEN ? STATUS_INVALID_PARAMETER : RtlCmEncodeMemIoResource(Window, Type, Length, Base);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("PCI: bridge %lx:%lx.%lx forwards 0x%I64x-0x%I64x, which no resource can describe\n", Device->BusNumber,
                (ULONG)Device->SlotNumber.u.bits.DeviceNumber, (ULONG)Device->SlotNumber.u.bits.FunctionNumber, Base, Limit);
        RtlZeroMemory(Window, sizeof(*Window));
        return;
    }
    ASSERT(LbpIsWindow(Window->Type, Window->Flags));
    List->Count++;
}

/* TODO: the windows of a CardBus bridge, and the VGA ranges that Bridge Control forwards */
VOID
LbpAddWindows(PBUS_DEVICE Device, PCM_PARTIAL_RESOURCE_LIST List)
{
    PPCI_COMMON_CONFIG Config = &Device->PciConfig;
    ULONGLONG Base, Limit;

    ASSERT(Device->Pci && !Device->Fdo);
    ASSERT(PCI_CONFIGURATION_TYPE(Config) == PCI_BRIDGE_TYPE);
    if (Config->Command & PCI_ENABLE_IO_SPACE)
    {
        Base = (Config->u.type1.IOBase & ~WINDOW_KIND_MASK) << 8;
        Limit = ((Config->u.type1.IOLimit & ~WINDOW_KIND_MASK) << 8) | (PORT_WINDOW_UNIT - 1);
        if ((Config->u.type1.IOBase & WINDOW_KIND_MASK) == WINDOW_KIND_WIDE)
        {
            Base |= (ULONG)Config->u.type1.IOBaseUpper16 << 16;
            Limit |= (ULONG)Config->u.type1.IOLimitUpper16 << 16;
        }
        LbpAddWindow(Device, List, CmResourceTypePort,
                     CM_RESOURCE_PORT_IO | CM_RESOURCE_PORT_POSITIVE_DECODE | CM_RESOURCE_PORT_WINDOW_DECODE, Base, Limit);
    }
    if (!(Config->Command & PCI_ENABLE_MEMORY_SPACE))
        return;
    Base = (ULONG)(Config->u.type1.MemoryBase & ~WINDOW_KIND_MASK) << 16;
    Limit = ((ULONG)(Config->u.type1.MemoryLimit & ~WINDOW_KIND_MASK) << 16) | (LBP_MEMORY_WINDOW_UNIT - 1);
    LbpAddWindow(Device, List, CmResourceTypeMemory, CM_RESOURCE_MEMORY_READ_WRITE | CM_RESOURCE_MEMORY_WINDOW_DECODE, Base, Limit);

    Base = (ULONG)(Config->u.type1.PrefetchBase & ~WINDOW_KIND_MASK) << 16;
    Limit = ((ULONG)(Config->u.type1.PrefetchLimit & ~WINDOW_KIND_MASK) << 16) | (LBP_MEMORY_WINDOW_UNIT - 1);
    if ((Config->u.type1.PrefetchBase & WINDOW_KIND_MASK) == WINDOW_KIND_WIDE)
    {
        Base |= (ULONGLONG)Config->u.type1.PrefetchBaseUpper32 << 32;
        Limit |= (ULONGLONG)Config->u.type1.PrefetchLimitUpper32 << 32;
    }
    LbpAddWindow(Device, List, CmResourceTypeMemory,
                 CM_RESOURCE_MEMORY_READ_WRITE | CM_RESOURCE_MEMORY_WINDOW_DECODE | CM_RESOURCE_MEMORY_PREFETCHABLE, Base, Limit);
}

enum { WindowMemory, WindowPrefetch, WindowPort };

static ULONG
LbpWindowIndex(UCHAR Type, USHORT Flags)
{
    ASSERT(LbpIsWindow(Type, Flags));
    if (Type == CmResourceTypePort)
        return WindowPort;
    return (Flags & CM_RESOURCE_MEMORY_PREFETCHABLE) ? WindowPrefetch : WindowMemory;
}

static BOOLEAN
LbpSetBusNumbers(PBUS_DEVICE Bridge, UCHAR First, UCHAR Last)
{
    const ULONG Offset = FIELD_OFFSET(PCI_COMMON_CONFIG, u.type1.PrimaryBus);
    PPCI_COMMON_CONFIG Config = &Bridge->PciConfig;
    UCHAR Buses[4] = {(UCHAR)Bridge->BusNumber, First, Last, Config->u.type1.SecondaryLatency}, Read[4];

    ASSERT(Bridge->Parent->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(!Bridge->Reported && !Bridge->Started);
    ASSERT(First <= Last);
    ASSERT(Last <= Bridge->Parent->LastBus);
    if (!LbpConfig(Bridge, Offset, Buses, sizeof(Buses), TRUE) || !LbpConfig(Bridge, Offset, Read, sizeof(Read), FALSE) ||
        (Read[0] && Read[0] != Buses[0]) || Read[1] != First || Read[2] != Last)
    {
        PUCHAR Old = (PUCHAR)Config + Offset;

        if (!LbpConfig(Bridge, Offset, Old, sizeof(Buses), TRUE) || !LbpConfig(Bridge, Offset, Read, sizeof(Read), FALSE) ||
            (Read[0] && Read[0] != Old[0]) || Read[1] != Old[1] || Read[2] != Old[2])
        {
            DPRINT1("PCI: cannot restore bus numbers at %lx:%lx\n", Bridge->BusNumber, Bridge->Address);
            if (First)
            {
                Config->u.type1.SecondaryBus = First;
                Config->u.type1.SubordinateBus = Last;
            }
        }
        return FALSE;
    }
    Config->u.type1.PrimaryBus = Read[0];
    Config->u.type1.SecondaryBus = First;
    Config->u.type1.SubordinateBus = Last;
    return TRUE;
}

static ULONG
LbpFreeBus(PBUS_DEVICE Bus, const BOOLEAN *Used)
{
    ULONG First = Bus->BusNumber + 1, Best = 0, Length = 0, I;

    ASSERT(Bus->LastBus <= MAXUCHAR);
    for (I = First; I <= Bus->LastBus + 1; ++I)
    {
        if (I <= Bus->LastBus && !Used[I])
            continue;
        if (I - First > Length)
        {
            Length = I - First;
            Best = First + (Length - 1) / 2;
        }
        First = I + 1;
    }
    return Best;
}

static BOOLEAN
LbpHasWindows(PBUS_DEVICE Bridge)
{
    PCM_PARTIAL_RESOURCE_LIST List = &Bridge->Resources->List->PartialResourceList;

    for (ULONG I = 0; I < List->Count; ++I)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = &List->PartialDescriptors[I];

        if (LbpIsWindow(Item->Type, Item->Flags))
            return TRUE;
    }
    return FALSE;
}

static BOOLEAN
LbpDisableBridge(PBUS_DEVICE Bridge)
{
    PPCI_COMMON_CONFIG Config = &Bridge->PciConfig;
    USHORT Quiet = Config->Command & ~(LBP_DECODES | PCI_ENABLE_BUS_MASTER);

    if (Quiet != Config->Command && !LbpWriteCommand(Bridge, Quiet, LBP_DECODES))
        return FALSE;
    Config->Command = Quiet;
    return !Config->u.type1.SecondaryBus || LbpSetBusNumbers(Bridge, 0, 0);
}

static BOOLEAN
LbpProbeWindow(PBUS_DEVICE Bridge, ULONG Index)
{
    BOOLEAN Port = Index == WindowPort;
    ULONG Offset = Port ? FIELD_OFFSET(PCI_COMMON_HEADER, u.type1.IOBase) : FIELD_OFFSET(PCI_COMMON_HEADER, u.type1.PrefetchBase);
    ULONG Size = Port ? sizeof(USHORT) : sizeof(ULONG);
    ULONG Test = Port ? 0xF0 : 0xFFF0, Read = 0, Saved = 0, Restored = 0;
    BOOLEAN Success;

    ASSERT(Index == WindowPort || Index == WindowPrefetch);
    ASSERT(Bridge->Parent->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(!Bridge->Reported && !Bridge->Started);
    RtlCopyMemory(&Saved, (PUCHAR)&Bridge->PciConfig + Offset, Size);
    if (Saved)
    {
        ASSERT(Port);
        Test = Saved ^ 0xF0F0;
    }
    Success = LbpConfig(Bridge, Offset, &Test, Size, TRUE) && LbpConfig(Bridge, Offset, &Read, Size, FALSE);
    if (!LbpConfig(Bridge, Offset, &Saved, Size, TRUE) || !LbpConfig(Bridge, Offset, &Restored, Size, FALSE) || Restored != Saved)
        return FALSE;
    if (Saved)
    {
        Bridge->FixedPortWindow = Success && Read == Saved;
        Bridge->EmptyPortWindow = Success && Read == Test;
    }
    else if (!(Read & Test))
        Bridge->Windows[Index].Maximum = 0;
    return Success;
}

static NTSTATUS
LbpProbeWindows(PBUS_DEVICE Bridge, BOOLEAN ClosedPort)
{
    PPCI_COMMON_CONFIG Config = &Bridge->PciConfig;
    BOOLEAN Port = ClosedPort || (!Config->u.type1.IOBase && !Config->u.type1.IOLimit);
    BOOLEAN Prefetch = !ClosedPort && !Config->u.type1.PrefetchBase && !Config->u.type1.PrefetchLimit;
    USHORT Command = Config->Command, Quiet = Command & ~LBP_DECODES;
    BOOLEAN Success;

    ASSERT(!LbpBootPath(Bridge));
    if (!Port && !Prefetch)
        return STATUS_SUCCESS;
    Success = Command == Quiet || LbpWriteCommand(Bridge, Quiet, LBP_DECODES);
    if (Success && Port)
        Success = LbpProbeWindow(Bridge, WindowPort);
    if (Success && Prefetch)
        Success = LbpProbeWindow(Bridge, WindowPrefetch);
    if (!Success && ClosedPort)
    {
        USHORT Read;

        /* Never re-enable decoding across an unverified window. */
        if (!LbpConfig(Bridge, FIELD_OFFSET(PCI_COMMON_HEADER, u.type1.IOBase), &Read, sizeof(Read), FALSE) ||
            !RtlEqualMemory(&Read, &Config->u.type1.IOBase, sizeof(Read)))
            return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    if (Command != Quiet && !LbpWriteCommand(Bridge, Command, LBP_DECODES))
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    return Success ? STATUS_SUCCESS : STATUS_DEVICE_CONFIGURATION_ERROR;
}

static BOOLEAN
LbpClosedPort(PPCI_COMMON_CONFIG Config)
{
    ULONG Base = Config->u.type1.IOBase & ~WINDOW_KIND_MASK;
    ULONG Limit = Config->u.type1.IOLimit & ~WINDOW_KIND_MASK;

    if ((Config->u.type1.IOBase & WINDOW_KIND_MASK) == WINDOW_KIND_WIDE)
    {
        Base |= (ULONG)Config->u.type1.IOBaseUpper16 << 8;
        Limit |= (ULONG)Config->u.type1.IOLimitUpper16 << 8;
    }
    return Base > Limit;
}

typedef struct _BUS_SCAN
{
    struct _BUS_SCAN *Above;
    PBUS_DEVICE Bridge;
    ULONG Next;
    BUS_DEVICE Probe;
} BUS_SCAN, *PBUS_SCAN;

static PBUS_SCAN
LbpBeginScan(PBUS_DEVICE Bridge, PBUS_SCAN Above)
{
    PPCI_COMMON_CONFIG Config = &Bridge->PciConfig;
    PBUS_SCAN Scan;

    ASSERT(Config->u.type1.SecondaryBus > Bridge->BusNumber);
    Scan = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Scan), BUS_TAG);
    if (!Scan)
        return NULL;
    RtlZeroMemory(Scan, sizeof(*Scan));
    Scan->Bridge = Bridge;
    Scan->Above = Above;
    Scan->Probe.Pci = TRUE;
    Scan->Probe.Parent = Bridge->Parent;
    Scan->Probe.Segment = Bridge->Segment;
    Scan->Probe.BusNumber = Config->u.type1.SecondaryBus;
    RtlZeroMemory(Bridge->Windows, sizeof(Bridge->Windows));
    Bridge->Windows[WindowMemory].Maximum = MAXULONG;
    Bridge->Windows[WindowPrefetch].Maximum = (Config->u.type1.PrefetchBase & WINDOW_KIND_MASK) == WINDOW_KIND_WIDE ? MAXULONGLONG : MAXULONG;
    Bridge->Windows[WindowPort].Maximum = (Config->u.type1.IOBase & WINDOW_KIND_MASK) == WINDOW_KIND_WIDE ? MAXULONG : MAXUSHORT;
    return Scan;
}

static BOOLEAN
LbpNextProbe(PBUS_SCAN Scan)
{
    PBUS_DEVICE Probe = &Scan->Probe;

    while (Scan->Next < PCI_MAX_DEVICES * PCI_MAX_FUNCTION)
    {
        ULONG Slot = Scan->Next / PCI_MAX_FUNCTION, Function = Scan->Next % PCI_MAX_FUNCTION;
        BOOLEAN Present;

        Probe->SlotNumber.u.bits.DeviceNumber = Slot;
        Probe->SlotNumber.u.bits.FunctionNumber = Function;
        Probe->Address = (Slot << 16) | Function;
        Present = LbpConfig(Probe, 0, &Probe->PciConfig, PCI_COMMON_HDR_LENGTH, FALSE) &&
                  Probe->PciConfig.VendorID && Probe->PciConfig.VendorID != PCI_INVALID_VENDORID;
        Scan->Next += !Function && (!Present || !PCI_MULTIFUNCTION_DEVICE(&Probe->PciConfig)) ? PCI_MAX_FUNCTION : 1;
        if (Present)
        {
            Probe->RangeCount = 0;
            return TRUE;
        }
    }
    return FALSE;
}

static BOOLEAN
LbpFitRange(PBUS_DEVICE Bridge, ULONG Index, ULONGLONG Length, ULONGLONG Alignment, ULONGLONG Maximum)
{
    PBUS_WINDOW Window = &Bridge->Windows[Index];
    ULONGLONG Mask = Alignment - 1;

    ASSERT(Length && Alignment);
    ASSERT(!(Alignment & Mask));
    if (Index == WindowPort && !Window->Maximum)
        return TRUE;
    if (Index == WindowPrefetch && !Window->Maximum)
        Window = &Bridge->Windows[WindowMemory];
    /* The bridge cannot forward it anywhere, so only its own function goes without. */
    if (Length > min(Window->Maximum, Maximum))
        return TRUE;
    Window->Maximum = min(Window->Maximum, Maximum);
    Window->Alignment = max(Window->Alignment, Alignment);
    if (Mask > MAXULONGLONG - Window->Length)
        return FALSE;
    Window->Length = (Window->Length + Mask) & ~Mask;
    if (Length > MAXULONGLONG - Window->Length)
        return FALSE;
    Window->Length += Length;
    return TRUE;
}

static NTSTATUS
LbpFinishScan(PBUS_SCAN Scan)
{
    ULONG Count = 0;

    for (ULONG I = 0; I < LBP_MAX_WINDOWS; ++I)
    {
        PBUS_WINDOW Window = &Scan->Bridge->Windows[I];
        ULONGLONG Unit = I == WindowPort ? PORT_WINDOW_UNIT : LBP_MEMORY_WINDOW_UNIT;

        if (!Window->Length)
            continue;
        Window->Alignment = max(Window->Alignment, Unit);
        if (Window->Length > MAXULONGLONG - (Window->Alignment - 1))
            return STATUS_INTEGER_OVERFLOW;
        Window->Length = (Window->Length + Window->Alignment - 1) & ~(Window->Alignment - 1);
        if (Window->Length > Window->Maximum)
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        if (Scan->Above && !LbpFitRange(Scan->Above->Bridge, I, Window->Length, Window->Alignment, Window->Maximum))
            return STATUS_INTEGER_OVERFLOW;
        ++Count;
    }
    Scan->Bridge->WindowCount = Count;
    return STATUS_SUCCESS;
}

static NTSTATUS
LbpMeasureWindows(PBUS_DEVICE Bridge, ULONG Limit)
{
    PBUS_SCAN Scan;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();
    ASSERT(Bridge->Parent->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(!Bridge->Reported && !Bridge->WindowCount);
    ASSERT(Limit <= Bridge->Parent->LastBus);
    Scan = LbpBeginScan(Bridge, NULL);
    if (!Scan)
        return STATUS_INSUFFICIENT_RESOURCES;
    while (Scan)
    {
        PBUS_DEVICE Probe = &Scan->Probe;
        PPCI_COMMON_CONFIG Config = &Probe->PciConfig;
        PBUS_SCAN Next;

        if (NT_SUCCESS(Status) && !Scan->Next)
            Status = LbpProbeWindows(Scan->Bridge, FALSE);
        if (!NT_SUCCESS(Status) || !LbpNextProbe(Scan))
        {
            if (NT_SUCCESS(Status))
                Status = LbpFinishScan(Scan);
            Next = Scan->Above;
            ExFreePoolWithTag(Scan, BUS_TAG);
            Scan = Next;
            continue;
        }
        if (!NT_SUCCESS(LbpReadRanges(Probe)))
            continue;
        for (ULONG I = 0; I < Probe->RangeCount; ++I)
        {
            PBUS_RANGE Range = &Probe->Ranges[I];
            ULONG Index = Range->Port ? WindowPort : Range->Prefetchable ? WindowPrefetch : WindowMemory;

            if (!LbpFitRange(Scan->Bridge, Index, Range->Length, Range->Length, Range->Maximum))
                Status = STATUS_INTEGER_OVERFLOW;
        }
        if (!NT_SUCCESS(Status) || PCI_CONFIGURATION_TYPE(Config) != PCI_BRIDGE_TYPE || LbpBootPath(Probe))
            continue;
        if (!Config->u.type1.SecondaryBus)
        {
            ULONG Number = Bridge->PciConfig.u.type1.SubordinateBus + 1;

            if (Number > Limit || !LbpDisableBridge(Probe))
                continue;
            for (Next = Scan; Next; Next = Next->Above)
            {
                if (!LbpSetBusNumbers(Next->Bridge, Next->Bridge->PciConfig.u.type1.SecondaryBus, (UCHAR)Number))
                {
                    Status = STATUS_DEVICE_CONFIGURATION_ERROR;
                    break;
                }
            }
            if (!NT_SUCCESS(Status) || !LbpSetBusNumbers(Probe, (UCHAR)Number, (UCHAR)Number))
                continue;
        }
        else if ((Config->u.type1.PrimaryBus && Config->u.type1.PrimaryBus != Probe->BusNumber) || Config->u.type1.SecondaryBus <= Probe->BusNumber ||
                 Config->u.type1.SecondaryBus > Config->u.type1.SubordinateBus ||
                 Config->u.type1.SubordinateBus > Scan->Bridge->PciConfig.u.type1.SubordinateBus ||
                 (Config->Command & (PCI_ENABLE_IO_SPACE | PCI_ENABLE_MEMORY_SPACE)))
            continue;
        Next = LbpBeginScan(Probe, Scan);
        if (Next)
            Scan = Next;
        else
            Status = STATUS_INSUFFICIENT_RESOURCES;
    }
    return Status;
}

VOID
LbpPrepareBridges(PBUS_DEVICE Bus, PLIST_ENTRY Last)
{
    BOOLEAN Used[PCI_MAX_BRIDGE_NUMBER + 1] = {0};
    BOOLEAN New = FALSE;
    PLIST_ENTRY Link;
    ULONG I;

    PAGED_CODE();
    ASSERT(Bus->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(Bus->BusNumber <= Bus->LastBus && Bus->LastBus <= MAXUCHAR);
    for (Link = Bus->Children.Flink; Link != &Bus->Children; Link = Link->Flink)
    {
        PBUS_DEVICE Bridge = CONTAINING_RECORD(Link, BUS_DEVICE, Link);
        PPCI_COMMON_CONFIG Config = &Bridge->PciConfig;

        if (Link == Last->Flink)
            New = TRUE;
        if (PCI_CONFIGURATION_TYPE(Config) != PCI_BRIDGE_TYPE && PCI_CONFIGURATION_TYPE(Config) != PCI_CARDBUS_BRIDGE_TYPE)
            continue;
        if (New && PCI_CONFIGURATION_TYPE(Config) == PCI_BRIDGE_TYPE && !LbpBootPath(Bridge))
            continue;
        for (I = Config->u.type1.SecondaryBus; I <= Config->u.type1.SubordinateBus; ++I)
            Used[I] = TRUE;
    }
    for (Link = Last->Flink; Link != &Bus->Children; Link = Link->Flink)
    {
        PBUS_DEVICE Bridge = CONTAINING_RECORD(Link, BUS_DEVICE, Link);
        PPCI_COMMON_CONFIG Config = &Bridge->PciConfig;
        ULONG First, End;
        BOOLEAN Valid;

        ASSERT(!Bridge->Reported && !Bridge->Absent);
        if (PCI_CONFIGURATION_TYPE(Config) != PCI_BRIDGE_TYPE || LbpBootPath(Bridge))
            continue;
        First = Config->u.type1.SecondaryBus;
        End = Config->u.type1.SubordinateBus;
        Valid = (!Config->u.type1.PrimaryBus || Config->u.type1.PrimaryBus == Bus->BusNumber) && First > Bus->BusNumber && First <= End && End <= Bus->LastBus;
        for (I = First; Valid && I <= End; ++I)
            Valid = !Used[I];
        if (!Valid)
        {
            if (LbpDisableBridge(Bridge))
                continue;
            Bridge->BridgeStatus = STATUS_DEVICE_CONFIGURATION_ERROR;
            DPRINT1("PCI: cannot disable bridge %lx:%lx with invalid bus numbers\n", Bus->BusNumber, Bridge->Address);
        }
        for (I = First; I <= End; ++I)
            Used[I] = TRUE;
    }
    for (Link = Last->Flink; Link != &Bus->Children; Link = Link->Flink)
    {
        PBUS_DEVICE Bridge = CONTAINING_RECORD(Link, BUS_DEVICE, Link);
        PPCI_COMMON_CONFIG Config = &Bridge->PciConfig;
        ULONG Limit = Config->u.type1.SubordinateBus;
        BOOLEAN Numbered = Config->u.type1.SecondaryBus != 0;
        NTSTATUS Status;

        if (PCI_CONFIGURATION_TYPE(Config) != PCI_BRIDGE_TYPE || !NT_SUCCESS(Bridge->BridgeStatus) || LbpBootPath(Bridge))
            continue;
        if (!Config->u.type1.SecondaryBus)
        {
            ULONG Number = LbpFreeBus(Bus, Used);

            if (!Number || !LbpSetBusNumbers(Bridge, (UCHAR)Number, (UCHAR)Number))
            {
                DPRINT1("PCI: cannot number bridge %02lx:%02x.%u\n", Bus->BusNumber, Bridge->SlotNumber.u.bits.DeviceNumber,
                        Bridge->SlotNumber.u.bits.FunctionNumber);
                Bridge->BridgeStatus = STATUS_DEVICE_CONFIGURATION_ERROR;
                if (Config->u.type1.SecondaryBus)
                    Used[Config->u.type1.SecondaryBus] = TRUE;
                continue;
            }
            ASSERT(!Used[Number]);
            Limit = Number;
            while (Limit < Bus->LastBus && !Used[Limit + 1])
                ++Limit;
        }
        if (!LbpHasWindows(Bridge))
        {
            Status = LbpMeasureWindows(Bridge, Limit);
            if (!NT_SUCCESS(Status))
                DPRINT1("PCI: cannot size the windows of bridge %02lx:%02x.%u, 0x%lx\n", Bus->BusNumber,
                        Bridge->SlotNumber.u.bits.DeviceNumber, Bridge->SlotNumber.u.bits.FunctionNumber, Status);
            /* A bridge that the firmware numbered starts as it is. */
            if (!Numbered)
                Bridge->BridgeStatus = Status;
        }
        else if (Numbered && LbpClosedPort(Config))
        {
            Bridge->BridgeStatus = LbpProbeWindows(Bridge, TRUE);
            if (!NT_SUCCESS(Bridge->BridgeStatus))
                DPRINT1("PCI: cannot probe I/O window at %lx:%lx\n", Bus->BusNumber, Bridge->Address);
        }
        for (I = Config->u.type1.SecondaryBus; I <= Config->u.type1.SubordinateBus; ++I)
            Used[I] = TRUE;
    }
}

/* A writable but closed window is queried as a zero-length port and assigned as a null resource. */
BOOLEAN
LbpFilterEmptyWindow(PBUS_DEVICE Device, PIO_RESOURCE_REQUIREMENTS_LIST Requirements)
{
    ULONG Header = FIELD_OFFSET(IO_RESOURCE_LIST, Descriptors);
    ULONG Remaining, Index, I;
    PIO_RESOURCE_LIST List;
    BOOLEAN Changed = FALSE;

    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(Device->Pci);
    ASSERT(!Device->Fdo);
    if (!Device->EmptyPortWindow || !Requirements || Requirements->ListSize < LBP_REQUEST_HEADER)
        return FALSE;
    ASSERT(!Device->FixedPortWindow);
    ASSERT(!Device->WindowCount);
    Remaining = Requirements->ListSize - FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List);
    List = Requirements->List;
    for (Index = 0; Index < Requirements->AlternativeLists; ++Index)
    {
        if (Remaining < Header || List->Count > (Remaining - Header) / sizeof(IO_RESOURCE_DESCRIPTOR))
            return Changed;
        for (I = 1; I < List->Count; ++I)
        {
            PIO_RESOURCE_DESCRIPTOR Request = &List->Descriptors[I - 1];

            if (Request->Type != CmResourceTypePort || !(Request->Flags & CM_RESOURCE_PORT_WINDOW_DECODE) ||
                Request->u.Port.Length || Request->Option != IO_RESOURCE_PREFERRED ||
                Request[1].Type != CmResourceTypeDevicePrivate || Request[1].u.DevicePrivate.Data[0] != LBP_PRIVATE_RANGE ||
                Request[1].u.DevicePrivate.Data[1] != LBP_FIRST_WINDOW + WindowPort)
                continue;
            Request->Type = CmResourceTypeNull;
            RtlZeroMemory(&Request->u, sizeof(Request->u));
            Changed = TRUE;
            break;
        }
        Remaining -= Header + List->Count * sizeof(IO_RESOURCE_DESCRIPTOR);
        List = (PVOID)&List->Descriptors[List->Count];
    }
    return Changed;
}

NTSTATUS
LbpOfferWindows(PBUS_DEVICE Device, PIO_RESOURCE_DESCRIPTOR Request, PULONG Count)
{
    ULONG I;

    if (Device->EmptyPortWindow)
    {
        ASSERT(!Device->WindowCount && !Device->FixedPortWindow);
        Request->Type = CmResourceTypePort;
        Request->Option = IO_RESOURCE_PREFERRED;
        Request->Flags = CM_RESOURCE_PORT_IO | CM_RESOURCE_PORT_POSITIVE_DECODE | CM_RESOURCE_PORT_WINDOW_DECODE;
        Request->ShareDisposition = CmResourceShareDeviceExclusive;
        Request->u.Port.Alignment = PORT_WINDOW_UNIT;
        Request->u.Port.MaximumAddress.QuadPart = (Device->PciConfig.u.type1.IOBase & WINDOW_KIND_MASK) == WINDOW_KIND_WIDE ? MAXULONG : MAXUSHORT;
        Request[1].Type = CmResourceTypeDevicePrivate;
        Request[1].ShareDisposition = CmResourceShareDeviceExclusive;
        Request[1].u.DevicePrivate.Data[0] = LBP_PRIVATE_RANGE;
        Request[1].u.DevicePrivate.Data[1] = LBP_FIRST_WINDOW + WindowPort;
        *Count += 2;
    }
    if (!Device->WindowCount)
        return STATUS_SUCCESS;
    ASSERT(Device->WindowCount <= LBP_MAX_WINDOWS);
    for (I = 0; I < LBP_MAX_WINDOWS; ++I)
    {
        PBUS_WINDOW Window = &Device->Windows[I];
        NTSTATUS Status;

        if (!Window->Length)
            continue;
        Request->Option = IO_RESOURCE_PREFERRED;
        Request->ShareDisposition = CmResourceShareDeviceExclusive;
        if (I == WindowPort)
            Request->Flags = CM_RESOURCE_PORT_IO | CM_RESOURCE_PORT_POSITIVE_DECODE | CM_RESOURCE_PORT_WINDOW_DECODE;
        else
            Request->Flags = CM_RESOURCE_MEMORY_WINDOW_DECODE | (I == WindowPrefetch ? CM_RESOURCE_MEMORY_PREFETCHABLE : 0);
        Status = RtlIoEncodeMemIoResource(Request, I == WindowPort ? CmResourceTypePort : CmResourceTypeMemory, Window->Length,
                                         Window->Alignment, Window->Alignment, Window->Maximum);
        if (!NT_SUCCESS(Status))
            return Status;
        ++Request;
        if (I == WindowPort)
        {
            Request->Option = IO_RESOURCE_ALTERNATIVE;
            Request++->Type = CmResourceTypeNull;
            ++*Count;
        }
        Request->Type = CmResourceTypeDevicePrivate;
        Request->ShareDisposition = CmResourceShareDeviceExclusive;
        Request->u.DevicePrivate.Data[0] = LBP_PRIVATE_RANGE;
        Request++->u.DevicePrivate.Data[1] = LBP_FIRST_WINDOW + I;
        *Count += 2;
    }
    return STATUS_SUCCESS;
}

static VOID
LbpEncodeWindow(PPCI_COMMON_HEADER Header, ULONG Index, ULONGLONG Base, ULONGLONG Limit)
{
    ULONG Kind;

    ASSERT(Base && Base <= Limit);
    if (Index == WindowPort)
    {
        Kind = Header->u.type1.IOBase & WINDOW_KIND_MASK;
        Header->u.type1.IOBase = (UCHAR)((Base >> 8) | Kind);
        Header->u.type1.IOLimit = (UCHAR)(((Limit >> 8) & ~WINDOW_KIND_MASK) | Kind);
        if (Kind == WINDOW_KIND_WIDE)
        {
            Header->u.type1.IOBaseUpper16 = (USHORT)(Base >> 16);
            Header->u.type1.IOLimitUpper16 = (USHORT)(Limit >> 16);
        }
    }
    else if (Index == WindowPrefetch)
    {
        Kind = Header->u.type1.PrefetchBase & WINDOW_KIND_MASK;
        Header->u.type1.PrefetchBase = (USHORT)((Base >> 16) | Kind);
        Header->u.type1.PrefetchLimit = (USHORT)(((Limit >> 16) & ~WINDOW_KIND_MASK) | Kind);
        if (Kind == WINDOW_KIND_WIDE)
        {
            Header->u.type1.PrefetchBaseUpper32 = (ULONG)(Base >> 32);
            Header->u.type1.PrefetchLimitUpper32 = (ULONG)(Limit >> 32);
        }
    }
    else
    {
        ASSERT(Index == WindowMemory);
        Header->u.type1.MemoryBase = (USHORT)(Base >> 16);
        Header->u.type1.MemoryLimit = (USHORT)((Limit >> 16) & ~WINDOW_KIND_MASK);
    }
}

static BOOLEAN
LbpWriteWindows(PBUS_DEVICE Device, PPCI_COMMON_HEADER New, PPCI_COMMON_HEADER Old)
{
    ULONG Offset, Size, Read;
    BOOLEAN Success = TRUE;

    for (Offset = FIELD_OFFSET(PCI_COMMON_HEADER, u.type1.IOBase); Offset <= FIELD_OFFSET(PCI_COMMON_HEADER, u.type1.IOBaseUpper16);
         Offset += sizeof(ULONG))
    {
        PUCHAR Value = (PUCHAR)New + Offset;

        Size = Offset == FIELD_OFFSET(PCI_COMMON_HEADER, u.type1.IOBase) ? sizeof(USHORT) : sizeof(ULONG);
        if (RtlEqualMemory(Value, (PUCHAR)Old + Offset, Size))
            continue;
        if (!LbpConfig(Device, Offset, Value, Size, TRUE) || !LbpConfig(Device, Offset, &Read, Size, FALSE) || !RtlEqualMemory(&Read, Value, Size))
            Success = FALSE;
    }
    return Success;
}

NTSTATUS
LbpPlaceWindows(PBUS_DEVICE Device, PCM_RESOURCE_LIST Resources, PUSHORT Command)
{
    PCM_PARTIAL_RESOURCE_LIST List = &Resources->List->PartialResourceList;
    PCM_PARTIAL_RESOURCE_LIST Boot = &Device->Resources->List->PartialResourceList;
    PCI_COMMON_HEADER Old, New;
    USHORT Quiet = *Command & ~LBP_DECODES, Moving = 0;
    ULONG I, Seen = 0, Count = 0;
    CM_PARTIAL_RESOURCE_DESCRIPTOR Interrupt = {0};

    PAGED_CODE();
    ASSERT(Device->WindowCount && Device->WindowCount <= LBP_MAX_WINDOWS);
    ASSERT(PCI_CONFIGURATION_TYPE(&Device->PciConfig) == PCI_BRIDGE_TYPE);
    ASSERT(!LbpBootPath(Device));
    RtlCopyMemory(&Old, &Device->PciConfig, sizeof(Old));
    New = Old;
    for (I = 0; I < List->Count; ++I)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = &List->PartialDescriptors[I];
        ULONGLONG Base, Length;
        PBUS_WINDOW Window;
        ULONG Index;

        if (!LbpIsWindow(Item->Type, Item->Flags))
            continue;
        Index = LbpWindowIndex(Item->Type, Item->Flags);
        Window = &Device->Windows[Index];
        if (!Window->Length)
            continue;
        Length = RtlCmDecodeMemIoResource(Item, &Base);
        if ((Seen & (1u << Index)) || Length != Window->Length || !Base || (Base & (Window->Alignment - 1)) ||
            Base > Window->Maximum - (Length - 1))
            return STATUS_INVALID_PARAMETER;
        Seen |= 1u << Index;
        ++Count;
        Moving |= Index == WindowPort ? PCI_ENABLE_IO_SPACE : PCI_ENABLE_MEMORY_SPACE;
        LbpEncodeWindow(&New, Index, Base, Base + Length - 1);
    }
    if (Device->Windows[WindowPort].Length && !(Seen & (1u << WindowPort)))
    {
        ++Count;
        if (Old.u.type1.IOBase || Old.u.type1.IOLimit || Old.u.type1.IOBaseUpper16 || Old.u.type1.IOLimitUpper16)
        {
            New.u.type1.IOBase |= 0xF0;
            New.u.type1.IOLimit &= WINDOW_KIND_MASK;
            New.u.type1.IOBaseUpper16 = New.u.type1.IOLimitUpper16 = 0;
            Moving |= PCI_ENABLE_IO_SPACE;
        }
    }
    if (Count != Device->WindowCount)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    if (!(Seen & (1u << WindowMemory)) && (Seen & (1u << WindowPrefetch)))
    {
        New.u.type1.MemoryBase = 0xFFF0;
        New.u.type1.MemoryLimit = 0;
    }
    if (!(Seen & (1u << WindowPrefetch)) && (Seen & (1u << WindowMemory)) &&
        Device->Windows[WindowPrefetch].Maximum)
    {
        New.u.type1.PrefetchBase |= 0xFFF0;
        New.u.type1.PrefetchLimit &= WINDOW_KIND_MASK;
        New.u.type1.PrefetchBaseUpper32 = New.u.type1.PrefetchLimitUpper32 = 0;
    }
    if (Moving && !LbpWriteCommand(Device, Quiet, Moving))
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    if (Moving)
        *Command = Quiet;
    if (!LbpWriteWindows(Device, &New, &Old))
    {
        DPRINT1("PCI: bridge %lx:%lx refused its assigned windows\n", Device->BusNumber, Device->Address);
        if (!LbpWriteWindows(Device, &Old, &New))
            DPRINT1("PCI: bridge %lx:%lx could not restore its windows\n", Device->BusNumber, Device->Address);
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    New.Command = Quiet;
    for (I = 0; I < List->Count; ++I)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = &List->PartialDescriptors[I];

        if (LbpIsWindow(Item->Type, Item->Flags))
            New.Command |= Item->Type == CmResourceTypePort ? PCI_ENABLE_IO_SPACE : PCI_ENABLE_MEMORY_SPACE;
    }
    RtlCopyMemory(&Device->PciConfig.u.type1.IOBase, &New.u.type1.IOBase,
                  FIELD_OFFSET(PCI_COMMON_HEADER, u.type1.CapabilitiesPtr) - FIELD_OFFSET(PCI_COMMON_HEADER, u.type1.IOBase));
    Device->PciConfig.Command = New.Command;
    if (Boot->Count && Boot->PartialDescriptors[Boot->Count - 1].Type == CmResourceTypeInterrupt)
        Interrupt = Boot->PartialDescriptors[--Boot->Count];
    while (Boot->Count && LbpIsWindow(Boot->PartialDescriptors[Boot->Count - 1].Type, Boot->PartialDescriptors[Boot->Count - 1].Flags))
        --Boot->Count;
    LbpAddWindows(Device, Boot);
    if (Interrupt.Type)
        Boot->PartialDescriptors[Boot->Count++] = Interrupt;
    ASSERT(Boot->Count <= PCI_TYPE1_ADDRESSES + LBP_MAX_WINDOWS + 1);
    Device->WindowCount = 0;
    return STATUS_SUCCESS;
}
