/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PCI resource discovery, bridge windows, firmware INTx routing and BAR restoration
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/bus/pci.c"
#if __has_include("ntos/bus/pciwindow.c")
#include "ntos/bus/pciwindow.c"
#endif
#include "ntos/bus/pcirange.c"
#include <hostrt.h>
#include "memio.h"
#include "bus_query.h"

#define SEGMENT 0
#define BUS 3
#define SLOT 5
#define WIDE (PCI_TYPE_64BIT | PCI_ADDRESS_MEMORY_PREFETCHABLE)
#define DECODES (PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_IO_SPACE)

static PCI_COMMON_CONFIG Config;
static ULONG Masks[PCI_TYPE0_ADDRESSES];
static BOOLEAN FailRead, Routed, FailAllocation;
static ULONG Allocated;

ULONG NTAPI
HalGetBusDataByOffset(BUS_DATA_TYPE Type, ULONG Bus, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    HOST_CHECK(Bus == BUS && Slot == SLOT && Offset + Length <= sizeof(Config));
    if (FailRead)
        return 0;
    memcpy(Buffer, (PUCHAR)&Config + Offset, Length);
    return Length;
}

ULONG NTAPI
HalSetBusDataByOffset(BUS_DATA_TYPE Type, ULONG Bus, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    const ULONG First = FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses);
    ULONG Index = (Offset - First) / sizeof(ULONG);

    HOST_CHECK(Bus == BUS && Slot == SLOT && Offset + Length <= sizeof(Config));
    if (Offset < First || Index >= PCI_TYPE0_ADDRESSES)
    {
        memcpy((PUCHAR)&Config + Offset, Buffer, Length);
        return Length;
    }
    HOST_CHECK(Length == sizeof(ULONG) && !(Config.Command & DECODES));
    Config.u.type0.BaseAddresses[Index] = (*(PULONG)Buffer & Masks[Index]) | (Config.u.type0.BaseAddresses[Index] & ~Masks[Index]);
    return Length;
}

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Size, ULONG Tag)
{
    PVOID Block = FailAllocation ? NULL : malloc(Size);

    if (Block)
        ++Allocated;
    return Block;
}

VOID NTAPI ExFreePoolWithTag(PVOID Block, ULONG Tag) { --Allocated; free(Block); }
ULONG_PTR NTAPI KeIpiGenericCall(PKIPI_BROADCAST_WORKER Function, ULONG_PTR Argument) { return Function(Argument); }
ULONG NTAPI KeQueryActiveProcessorCountEx(USHORT Group) { return 1; }

NTSTATUS NTAPI
RtlQueryRegistryValues(ULONG RelativeTo, PCWSTR Path, PRTL_QUERY_REGISTRY_TABLE Table, PVOID Context, PVOID Environment)
{
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

BOOLEAN NTAPI
LbpRoute(ULONG Segment, UCHAR Bus, UCHAR Device, UCHAR Function, UCHAR Pin, PULONG Gsi, PUCHAR Polarity, PUCHAR Trigger)
{
    HOST_CHECK(Segment == SEGMENT && Bus == BUS && Device == SLOT && Function == 0 && Pin == 2);
    if (!Routed)
        return FALSE;
    HOST_CHECK(Polarity == NULL && Trigger != NULL);
    *Trigger = HAL_ACPI_TRIGGER_EDGE;
    *Gsi = 303;
    return TRUE;
}

NTSTATUS LbpCreateChild(PBUS_DEVICE Bus, PBUS_DEVICE *Child) { return STATUS_NOT_SUPPORTED; }
VOID LbpFindMessages(PBUS_DEVICE Device) { }
VOID LbpReadPowerAbility(PBUS_DEVICE Device) { }
VOID LbpReadSlot(PBUS_DEVICE Device) { }
NTSTATUS LbpOfferMessages(PBUS_DEVICE Device, PIO_RESOURCE_REQUIREMENTS_LIST *Requirements) { return STATUS_SUCCESS; }
NTSTATUS LbpWakeFunction(PBUS_DEVICE Device) { return STATUS_SUCCESS; }
VOID LbpMatchPayload(PBUS_DEVICE Device) { }
NTSTATUS LbpStartMessages(PBUS_DEVICE Device, PCM_RESOURCE_LIST Raw, PCM_RESOURCE_LIST Translated) { return STATUS_SUCCESS; }
NTSTATUS LbpFindFunction(AML_NODE *Root, ULONG Address, AML_NODE **Found) { *Found = NULL; return STATUS_SUCCESS; }

static VOID
Function(PBUS_DEVICE Device)
{
    memset(&Config, 0, sizeof(Config));
    memset(Masks, 0, sizeof(Masks));
    memset(Device, 0, sizeof(*Device));
    Config.VendorID = 0x1022;
    Config.Command = DECODES | PCI_ENABLE_BUS_MASTER;
    Device->Pci = TRUE;
    Device->Segment = SEGMENT;
    Device->BusNumber = BUS;
    Device->SlotNumber.u.AsULONG = SLOT;
}

static VOID
AddRange(ULONG Index, ULONGLONG Address, ULONGLONG Size, ULONG Flags)
{
    ULONGLONG Mask = ~(Size - 1);

    Masks[Index] = (ULONG)Mask & ((Flags & PCI_ADDRESS_IO_SPACE) ? PCI_ADDRESS_IO_ADDRESS_MASK : PCI_ADDRESS_MEMORY_ADDRESS_MASK);
    Config.u.type0.BaseAddresses[Index] = (ULONG)Address | Flags;
    if ((Flags & PCI_ADDRESS_IO_SPACE) || (Flags & PCI_ADDRESS_MEMORY_TYPE_MASK) != PCI_TYPE_64BIT)
        return;
    Masks[Index + 1] = (ULONG)(Mask >> 32);
    Config.u.type0.BaseAddresses[Index + 1] = (ULONG)(Address >> 32);
}

static NTSTATUS
Discover(PBUS_DEVICE Device)
{
    PCI_COMMON_CONFIG Before = Config;
    NTSTATUS Status;

    if (Device->Resources)
        ExFreePoolWithTag(Device->Resources, BUS_TAG);
    Device->Resources = NULL;
    Device->RangeCount = 0;
    Device->PciConfig = Config;
    Status = LbpPciResources(Device);
    HOST_CHECK(!memcmp(&Before, &Config, sizeof(Config)));
    return Status;
}

static VOID
TestInterrupt(VOID)
{
    BUS_DEVICE Device;
    PCM_PARTIAL_RESOURCE_LIST List;

    Function(&Device);
    AddRange(0, 0x80000000, PAGE_SIZE, 0);
    Config.u.type0.InterruptPin = 2;
    Config.u.type0.InterruptLine = 0xFF;
    FailRead = TRUE;
    HOST_CHECK(!NT_SUCCESS(Discover(&Device)));
    FailRead = FALSE;
    HOST_CHECK(Discover(&Device) == STATUS_SUCCESS);
    List = &Device.Resources->List->PartialResourceList;
    HOST_CHECK(List->Count == 1 && List->PartialDescriptors[0].u.Memory.Length == PAGE_SIZE);
    Routed = TRUE;
    for (UCHAR Line = 0xFF; Line; Line = Line == 0xFF ? 11 : 0)
    {
        Config.u.type0.InterruptLine = Line;
        HOST_CHECK(Discover(&Device) == STATUS_SUCCESS);
        List = &Device.Resources->List->PartialResourceList;
        HOST_CHECK(List->Count == 2 && List->PartialDescriptors[1].u.Interrupt.Vector == 303);
        HOST_CHECK(List->PartialDescriptors[1].u.Interrupt.Level == 303);
        HOST_CHECK(List->PartialDescriptors[1].Flags == CM_RESOURCE_INTERRUPT_LATCHED);
    }
    Routed = FALSE;
    Config.u.type0.InterruptLine = 11;
    HOST_CHECK(Discover(&Device) == STATUS_SUCCESS);
    List = &Device.Resources->List->PartialResourceList;
    HOST_CHECK(List->Count == 2 && List->PartialDescriptors[1].u.Interrupt.Level == 11);
    ExFreePoolWithTag(Device.Resources, BUS_TAG);
}

/* The test's own idea of a window */
static BOOLEAN
IsWindow(UCHAR Type, USHORT Flags)
{
    return Type == CmResourceTypePort ? !!(Flags & CM_RESOURCE_PORT_WINDOW_DECODE) : !!(Flags & CM_RESOURCE_MEMORY_WINDOW_DECODE);
}

/* Skips the other places a range may have and the marks between the ranges */
static PIO_RESOURCE_DESCRIPTOR
Primary(PIO_RESOURCE_LIST List, ULONG Index, PULONG Count)
{
    PIO_RESOURCE_DESCRIPTOR Found = NULL;

    *Count = 0;
    for (ULONG I = 0; I < List->Count; ++I)
    {
        if ((List->Descriptors[I].Option & IO_RESOURCE_ALTERNATIVE) || List->Descriptors[I].Type == CmResourceTypeDevicePrivate)
            continue;
        if ((*Count)++ == Index)
            Found = &List->Descriptors[I];
    }
    return Found;
}

/* What the device offers and asks for at one place of its lists */
static VOID
CheckRange(PBUS_DEVICE Device, ULONG Index, ULONG Count, UCHAR Type, ULONGLONG Address, ULONGLONG Size, USHORT Flags)
{
    PIO_RESOURCE_REQUIREMENTS_LIST Wanted = NULL;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    PCM_RESOURCE_LIST Boot = NULL;
    PIO_RESOURCE_DESCRIPTOR Request;
    ULONGLONG Start = 0, Alignment = 0, Minimum = 0, Maximum = 0;
    ULONG_PTR Information = 0;
    ULONG Primaries, Position = Index;
    BOOLEAN NullPin = PCI_CONFIGURATION_TYPE(&Config) == PCI_BRIDGE_TYPE && Config.u.type1.InterruptPin && !Device->Messages.Root;

    HOST_CHECK(LbpQueryResources(Device, FALSE, &Information) == STATUS_SUCCESS);
    Boot = (PCM_RESOURCE_LIST)Information;
    HOST_CHECK(Boot && Boot->Count == 1 && Boot->List[0].PartialResourceList.Count == Count);
    if (Boot && Index < Boot->List[0].PartialResourceList.Count)
    {
        Descriptor = &Boot->List[0].PartialResourceList.PartialDescriptors[Index];
        HOST_CHECK(Descriptor->Type == Type && Descriptor->ShareDisposition == CmResourceShareDeviceExclusive);
        HOST_CHECK((Descriptor->Flags & ~CM_RESOURCE_MEMORY_LARGE) == Flags);
        HOST_CHECK(RtlCmDecodeMemIoResource(Descriptor, &Start) == Size && Start == Address);
        if (IsWindow(Type, Flags))
        {
            PCM_PARTIAL_RESOURCE_LIST List = &Boot->List->PartialResourceList;

            Position = 0;
            for (ULONG I = 0; I < List->Count; ++I)
            {
                PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = &List->PartialDescriptors[I];

                if (Item->Type == CmResourceTypeInterrupt || (Item->Type == CmResourceTypePort && IsWindow(Item->Type, Item->Flags)))
                    continue;
                if (Type == CmResourceTypePort || I < Index)
                    ++Position;
            }
        }
    }
    if (Boot)
        ExFreePoolWithTag(Boot, BUS_TAG);
    HOST_CHECK(LbpQueryResources(Device, TRUE, &Information) == STATUS_SUCCESS);
    Wanted = (PIO_RESOURCE_REQUIREMENTS_LIST)Information;
    HOST_CHECK(Wanted && Wanted->AlternativeLists == 1);
    Request = Wanted ? Primary(&Wanted->List[0], Position, &Primaries) : NULL;
    HOST_CHECK(Request && Primaries == Count + NullPin);
    if (Wanted && NullPin && Wanted->List->Count)
    {
        PIO_RESOURCE_DESCRIPTOR Last = &Wanted->List->Descriptors[Wanted->List->Count - 1];

        HOST_CHECK(Last->Type == CmResourceTypeNull && Last->ShareDisposition == CmResourceShareShared);
        HOST_CHECK(!Last->Option && !Last->Flags && !Last->u.Interrupt.MinimumVector && Last->u.Interrupt.MaximumVector == MAXULONG);
    }
    if (Request)
    {
        HOST_CHECK(Request->Type == Type && Request->ShareDisposition == CmResourceShareDeviceExclusive);
        HOST_CHECK(Request->Option == IO_RESOURCE_PREFERRED);
        HOST_CHECK(IsWindow(Type, Flags) || (Request[1].Option == IO_RESOURCE_ALTERNATIVE && Request[2].Type == CmResourceTypeDevicePrivate));
        HOST_CHECK((Request->Flags & ~CM_RESOURCE_MEMORY_LARGE) == Flags);
        HOST_CHECK(RtlIoDecodeMemIoResource(Request, &Alignment, &Minimum, &Maximum) == Size);
        HOST_CHECK(Minimum == Address && Maximum == Address + Size - 1);
        HOST_CHECK(Alignment && !(Address % Alignment));
    }
    if (Wanted)
        ExFreePoolWithTag(Wanted, BUS_TAG);
}

static VOID
TestLineRequest(VOID)
{
    BUS_DEVICE Device;
    ULONG_PTR Information = 0;
    PIO_RESOURCE_REQUIREMENTS_LIST Wanted;

    Function(&Device);
    Config.u.type0.InterruptPin = 2;
    Config.u.type0.InterruptLine = 11;
    HOST_CHECK(Discover(&Device) == STATUS_SUCCESS);
    HOST_CHECK(Device.Resources && Device.Resources->List->PartialResourceList.Count == 1);
    HOST_CHECK(Device.Resources->List->PartialResourceList.PartialDescriptors[0].u.Interrupt.Vector == 11);
    HOST_CHECK(LbpQueryResources(&Device, TRUE, &Information) == STATUS_SUCCESS);
    Wanted = (PVOID)Information;
    HOST_CHECK(Wanted && Wanted->List->Count == 1);
    if (Wanted)
    {
        PIO_RESOURCE_DESCRIPTOR Request = Wanted->List->Descriptors;

        HOST_CHECK(Request->Type == CmResourceTypeInterrupt && Request->ShareDisposition == CmResourceShareShared && !Request->Option);
        HOST_CHECK(!Request->u.Interrupt.MinimumVector && Request->u.Interrupt.MaximumVector == MAXULONG);
        ExFreePoolWithTag(Wanted, BUS_TAG);
    }
    ExFreePoolWithTag(Device.Resources, BUS_TAG);
}

/* A 64-bit range of any size, with an ordinary one and a port range after it */
static VOID
TestSizes(VOID)
{
    const USHORT Wide = CM_RESOURCE_MEMORY_READ_WRITE | CM_RESOURCE_MEMORY_BAR | CM_RESOURCE_MEMORY_PREFETCHABLE;
    BUS_DEVICE Device;
    ULONGLONG Size, Address;
    UCHAR Type;

    for (ULONG Shift = 4; Shift <= 46; ++Shift)
    {
        for (ULONG Others = 0; Others < 2; ++Others)
        {
            Size = 1ULL << Shift;
            Address = 0x380000000000ULL & ~(Size - 1);
            if (!Address)
                Address = Size;
            Type = Size > MAXULONG ? CmResourceTypeMemoryLarge : CmResourceTypeMemory;
            Function(&Device);
            AddRange(0, Address, Size, WIDE);
            if (Others)
            {
                AddRange(2, 0xFE000000, 0x2000000, 0);
                AddRange(3, 0xE000, 0x100, PCI_ADDRESS_IO_SPACE);
            }
            HOST_CHECK(Discover(&Device) == STATUS_SUCCESS);
            CheckRange(&Device, 0, 1 + 2 * Others, Type, Address, Size, Wide);
            if (Others)
            {
                CheckRange(&Device, 1, 3, CmResourceTypeMemory, 0xFE000000, 0x2000000, CM_RESOURCE_MEMORY_READ_WRITE | CM_RESOURCE_MEMORY_BAR);
                CheckRange(&Device, 2, 3, CmResourceTypePort, 0xE000, 0x100,
                           CM_RESOURCE_PORT_IO | CM_RESOURCE_PORT_16_BIT_DECODE | CM_RESOURCE_PORT_POSITIVE_DECODE | CM_RESOURCE_PORT_BAR);
            }
            Config.Command = 0;
            HOST_CHECK(LbpConfigurePci(&Device, NULL, NULL) == STATUS_SUCCESS);
            HOST_CHECK(Config.Command == (PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER | PCI_DISABLE_LEVEL_INTERRUPT | (Others ? PCI_ENABLE_IO_SPACE : 0)));
            ExFreePoolWithTag(Device.Resources, BUS_TAG);
            HOST_CHECK(!Allocated);
        }
    }
}

#define PORT_WINDOW (CM_RESOURCE_PORT_IO | CM_RESOURCE_PORT_POSITIVE_DECODE | CM_RESOURCE_PORT_WINDOW_DECODE)
#define MEMORY_WINDOW (CM_RESOURCE_MEMORY_READ_WRITE | CM_RESOURCE_MEMORY_WINDOW_DECODE)
#define PREFETCH_WINDOW (MEMORY_WINDOW | CM_RESOURCE_MEMORY_PREFETCHABLE)

static VOID
Bridge(PBUS_DEVICE Device)
{
    Function(Device);
    Config.HeaderType = PCI_BRIDGE_TYPE;
    Config.BaseClass = PCI_CLASS_BRIDGE_DEV;
    Config.SubClass = PCI_SUBCLASS_BR_PCI_TO_PCI;
    Config.u.type1.PrimaryBus = BUS;
    Config.u.type1.SecondaryBus = Config.u.type1.SubordinateBus = BUS + 1;
    /* The way a bridge closes its windows (PCI-to-PCI Bridge Architecture Specification 1.2, 3.2.5.6 to 3.2.5.10) */
    Config.u.type1.IOBase = 0xF1;
    Config.u.type1.IOLimit = 0x01;
    Config.u.type1.MemoryBase = 0xFFF0;
    Config.u.type1.PrefetchBase = 0xFFF1;
    Config.u.type1.PrefetchLimit = 0x0001;
}

static VOID
OpenPorts(ULONG Base, ULONG Limit, UCHAR Kind)
{
    Config.u.type1.IOBase = (UCHAR)(((Base >> 8) & 0xF0) | Kind);
    Config.u.type1.IOLimit = (UCHAR)(((Limit >> 8) & 0xF0) | Kind);
    Config.u.type1.IOBaseUpper16 = (USHORT)(Base >> 16);
    Config.u.type1.IOLimitUpper16 = (USHORT)(Limit >> 16);
}

static VOID
OpenMemory(ULONG Base, ULONG Limit)
{
    Config.u.type1.MemoryBase = (USHORT)((Base >> 16) & 0xFFF0);
    Config.u.type1.MemoryLimit = (USHORT)((Limit >> 16) & 0xFFF0);
}

static VOID
OpenPrefetch(ULONGLONG Base, ULONGLONG Limit, USHORT Kind)
{
    Config.u.type1.PrefetchBase = (USHORT)(((ULONG)Base >> 16) & 0xFFF0) | Kind;
    Config.u.type1.PrefetchLimit = (USHORT)(((ULONG)Limit >> 16) & 0xFFF0) | Kind;
    Config.u.type1.PrefetchBaseUpper32 = (ULONG)(Base >> 32);
    Config.u.type1.PrefetchLimitUpper32 = (ULONG)(Limit >> 32);
}

static ULONG
Windows(PBUS_DEVICE Device)
{
    HOST_CHECK(Discover(Device) == STATUS_SUCCESS);
    return Device->Resources->List->PartialResourceList.Count;
}

static VOID
TestWindows(VOID)
{
    BUS_DEVICE Device;

    Bridge(&Device);
    HOST_CHECK(Windows(&Device) == 0);

    /* Registers a bridge does not implement read zero */
    Config.u.type1.IOBase = Config.u.type1.IOLimit = 0;
    Config.u.type1.PrefetchBase = Config.u.type1.PrefetchLimit = 0;
    HOST_CHECK(Windows(&Device) == 0);

    OpenPorts(0x6000, 0x6FFF, 1);
    OpenMemory(0x82300000, 0x823FFFFF);
    OpenPrefetch(0x380000000000, 0x3807FFFFFFFF, 1);
    HOST_CHECK(Windows(&Device) == 3);
    CheckRange(&Device, 0, 3, CmResourceTypePort, 0x6000, 0x1000, PORT_WINDOW);
    CheckRange(&Device, 1, 3, CmResourceTypeMemory, 0x82300000, 0x100000, MEMORY_WINDOW);
    CheckRange(&Device, 2, 3, CmResourceTypeMemoryLarge, 0x380000000000, 0x800000000, PREFETCH_WINDOW);
    Config.Command = 0;
    HOST_CHECK(LbpConfigurePci(&Device, NULL, NULL) == STATUS_SUCCESS);
    HOST_CHECK(Config.Command == (DECODES | PCI_ENABLE_BUS_MASTER | PCI_DISABLE_LEVEL_INTERRUPT));

    /* What the bridge does not decode is not forwarded either */
    Config.Command = PCI_ENABLE_MEMORY_SPACE;
    HOST_CHECK(Windows(&Device) == 2);
    CheckRange(&Device, 0, 2, CmResourceTypeMemory, 0x82300000, 0x100000, MEMORY_WINDOW);
    Config.Command = PCI_ENABLE_IO_SPACE;
    HOST_CHECK(Windows(&Device) == 1);
    CheckRange(&Device, 0, 1, CmResourceTypePort, 0x6000, 0x1000, PORT_WINDOW);
    Config.Command = 0;
    HOST_CHECK(Windows(&Device) == 0);
    Config.Command = DECODES;

    /* The upper halves count only for a bridge that has them */
    OpenPorts(0x16000, 0x18FFF, 1);
    OpenMemory(0, 0);
    Config.u.type1.MemoryBase = 0xFFF0;
    OpenPrefetch(0x1C0000000, 0x1D7FFFFFF, 1);
    HOST_CHECK(Windows(&Device) == 2);
    CheckRange(&Device, 0, 2, CmResourceTypePort, 0x16000, 0x3000, PORT_WINDOW);
    CheckRange(&Device, 1, 2, CmResourceTypeMemory, 0x1C0000000, 0x18000000, PREFETCH_WINDOW);
    OpenPorts(0x16000, 0x18FFF, 0);
    OpenPrefetch(0x1C0000000, 0x1D7FFFFFF, 0);
    HOST_CHECK(Windows(&Device) == 2);
    CheckRange(&Device, 0, 2, CmResourceTypePort, 0x6000, 0x3000, PORT_WINDOW);
    CheckRange(&Device, 1, 2, CmResourceTypeMemory, 0xC0000000, 0x18000000, PREFETCH_WINDOW);

    /* A window of 4 GB and more need not lie at a multiple of its length */
    OpenPorts(0xF000, 0, 1);
    OpenPrefetch(0x33FE000000, 0x37FFFFFFFF, 1);
    HOST_CHECK(Windows(&Device) == 1);
    CheckRange(&Device, 0, 1, CmResourceTypeMemoryLarge, 0x33FE000000, 0x402000000, PREFETCH_WINDOW);
    OpenPrefetch(0x10000100000, 0x2FFFFFFFFFF, 1);
    HOST_CHECK(Windows(&Device) == 1);
    CheckRange(&Device, 0, 1, CmResourceTypeMemoryLarge, 0x10000100000, 0x1FFFFF00000, PREFETCH_WINDOW);

    /* One that no descriptor can hold does not cost the bridge its others */
    OpenMemory(0x82300000, 0x823FFFFF);
    OpenPrefetch(0x100000, MAXULONGLONG, 1);
    HOST_CHECK(Windows(&Device) == 1);
    CheckRange(&Device, 0, 1, CmResourceTypeMemory, 0x82300000, 0x100000, MEMORY_WINDOW);

    /* Between the registers of the bridge itself and its interrupt */
    AddRange(0, 0x82400000, 0x100, 0);
    Config.u.type0.InterruptPin = 2;
    Config.u.type0.InterruptLine = 11;
    Device.Messages.Root = 0x40;
    HOST_CHECK(Windows(&Device) == 3);
    CheckRange(&Device, 0, 3, CmResourceTypeMemory, 0x82400000, 0x100, CM_RESOURCE_MEMORY_READ_WRITE | CM_RESOURCE_MEMORY_BAR);
    CheckRange(&Device, 1, 3, CmResourceTypeMemory, 0x82300000, 0x100000, MEMORY_WINDOW);
    HOST_CHECK(Device.Resources->List->PartialResourceList.PartialDescriptors[2].Type == CmResourceTypeInterrupt);

    /* Nothing answers the interrupt of a bridge without services of its own */
    Device.Messages.Root = 0;
    HOST_CHECK(Windows(&Device) == 2);
    CheckRange(&Device, 0, 2, CmResourceTypeMemory, 0x82400000, 0x100, CM_RESOURCE_MEMORY_READ_WRITE | CM_RESOURCE_MEMORY_BAR);
    CheckRange(&Device, 1, 2, CmResourceTypeMemory, 0x82300000, 0x100000, MEMORY_WINDOW);

    ExFreePoolWithTag(Device.Resources, BUS_TAG);
    HOST_CHECK(!Allocated);
}

static VOID
CheckWindowList(PBUS_DEVICE Device, UCHAR Type, USHORT Flags, ULONG Tag)
{
    ULONG_PTR Information = 0;
    PIO_RESOURCE_REQUIREMENTS_LIST List;
    PIO_RESOURCE_DESCRIPTOR Items;

    HOST_CHECK(Windows(Device) == 1);
    HOST_CHECK(LbpQueryResources(Device, TRUE, &Information) == STATUS_SUCCESS);
    List = (PVOID)Information;
    HOST_CHECK(List && List->List->Count == 3);
    if (!List)
        return;
    HOST_CHECK(List->ListSize == LBP_REQUEST_HEADER + 3 * sizeof(IO_RESOURCE_DESCRIPTOR));
    if (List->List->Count == 3 && List->ListSize == LBP_REQUEST_HEADER + 3 * sizeof(IO_RESOURCE_DESCRIPTOR))
    {
        ULONGLONG Align = 0, Min = 0, Max = 0, Length;

        Items = List->List->Descriptors;
        HOST_CHECK(Items[0].Type == Type && Items[0].Option == IO_RESOURCE_PREFERRED && Items[0].Flags == Flags);
        HOST_CHECK(Items[1].Type == Type && Items[1].Option == IO_RESOURCE_ALTERNATIVE && Items[1].Flags == Flags);
        Length = RtlIoDecodeMemIoResource(Items + 1, &Align, &Min, &Max);
        HOST_CHECK(Length == (Tag == 7 ? 0x200000 : 0x800000000ULL));
        HOST_CHECK(Align == 0x100000 && !Min && Max == (Tag == 7 ? MAXULONG : MAXULONGLONG));
        HOST_CHECK(Items[2].Type == CmResourceTypeDevicePrivate && Items[2].ShareDisposition == CmResourceShareDeviceExclusive);
        HOST_CHECK(Items[2].u.DevicePrivate.Data[0] == 1 && Items[2].u.DevicePrivate.Data[1] == Tag && !Items[2].u.DevicePrivate.Data[2]);
    }
    ExFreePoolWithTag(List, BUS_TAG);
}

static VOID
TestListLimits(VOID)
{
    BUS_DEVICE Device;
    ULONG_PTR Information;
    PIO_RESOURCE_REQUIREMENTS_LIST List;
    PCM_RESOURCE_LIST Boot;

    Bridge(&Device);
    HOST_CHECK(!Windows(&Device));
    for (ULONG I = 0; I < 2; ++I)
    {
        Information = 1;
        HOST_CHECK(LbpQueryResources(&Device, I, &Information) == STATUS_SUCCESS && !Information);
    }
    OpenMemory(0x81600000, 0x817fffff);
    CheckWindowList(&Device, CmResourceTypeMemory, MEMORY_WINDOW, 7);
    Config.u.type1.MemoryBase = 0xfff0;
    OpenPrefetch(0x380000000000, 0x3807ffffffff, 1);
    CheckWindowList(&Device, CmResourceTypeMemoryLarge, PREFETCH_WINDOW | CM_RESOURCE_MEMORY_LARGE_40, 8);
    OpenMemory(0x81600000, 0x817fffff);
    Config.u.type1.InterruptPin = 1;
    HOST_CHECK(Windows(&Device) == 2);
    Boot = Device.Resources;
    Device.EmptyPortWindow = TRUE;
    Device.RestartEmpty = TRUE;
    Information = 0;
    FailAllocation = TRUE;
    HOST_CHECK(LbpQueryResources(&Device, TRUE, &Information) == STATUS_INSUFFICIENT_RESOURCES && !Information);
    HOST_CHECK(Device.Resources == Boot && Allocated == 1);
    FailAllocation = FALSE;
    HOST_CHECK(LbpQueryResources(&Device, TRUE, &Information) == STATUS_SUCCESS);
    List = (PVOID)Information;
    HOST_CHECK(List && List->List->Count == 7 && List->ListSize == LBP_REQUEST_HEADER + 7 * sizeof(IO_RESOURCE_DESCRIPTOR));
    if (List && List->List->Count == 7 && List->ListSize == LBP_REQUEST_HEADER + 7 * sizeof(IO_RESOURCE_DESCRIPTOR))
    {
        PIO_RESOURCE_DESCRIPTOR Items = List->List->Descriptors;

        HOST_CHECK(Items[0].Type == CmResourceTypeMemory && Items[0].Flags == MEMORY_WINDOW && !Items[0].Option);
        HOST_CHECK(Items[0].u.Memory.Length == 0x200000 && Items[0].u.Memory.Alignment == 0x200000);
        HOST_CHECK(Items[2].Type == CmResourceTypeMemory && Items[2].Flags == PREFETCH_WINDOW && !Items[2].Option);
        HOST_CHECK(!Items[2].u.Memory.Length && Items[2].u.Memory.Alignment == 0x100000);
        HOST_CHECK(Items[4].Type == CmResourceTypePort && Items[4].Flags == PORT_WINDOW && !Items[4].u.Port.Length);
        for (ULONG I = 0; I < 3; ++I)
        {
            PIO_RESOURCE_DESCRIPTOR Tag = &Items[I * 2 + 1];

            HOST_CHECK(Tag->Type == CmResourceTypeDevicePrivate && Tag->u.DevicePrivate.Data[0] == 1 && Tag->u.DevicePrivate.Data[1] == 7 + I);
        }
        HOST_CHECK(Items[6].Type == CmResourceTypeNull && Items[6].ShareDisposition == CmResourceShareShared);
        HOST_CHECK(!Items[6].Option && !Items[6].u.Interrupt.MinimumVector && Items[6].u.Interrupt.MaximumVector == MAXULONG);
    }
    if (List)
        ExFreePoolWithTag(List, BUS_TAG);
    HOST_CHECK(Boot == Device.Resources && Boot->List->PartialResourceList.Count == 2);
    ExFreePoolWithTag(Device.Resources, BUS_TAG);

    Function(&Device);
    Config.u.type0.ROMBaseAddress = 0x90000000;
    for (ULONG I = 0; I < PCI_TYPE0_ADDRESSES; ++I)
        AddRange(I, 0x80000000 + I * PAGE_SIZE, PAGE_SIZE, 0);
    FailAllocation = TRUE;
    HOST_CHECK(Discover(&Device) == STATUS_INSUFFICIENT_RESOURCES && !Device.Resources && !Allocated);
    FailAllocation = FALSE;
    HOST_CHECK(Discover(&Device) == STATUS_SUCCESS && Device.RangeCount == PCI_TYPE0_ADDRESSES);
    Boot = Device.Resources;
    HOST_CHECK(Boot && Boot->List->PartialResourceList.Count == PCI_TYPE0_ADDRESSES);
    for (ULONG I = 0; I < 2; ++I)
    {
        Information = 0;
        FailAllocation = TRUE;
        HOST_CHECK(LbpQueryResources(&Device, I, &Information) == STATUS_INSUFFICIENT_RESOURCES && !Information);
        FailAllocation = FALSE;
        HOST_CHECK(Device.Resources == Boot && Allocated == 1);
    }
    HOST_CHECK(LbpQueryResources(&Device, TRUE, &Information) == STATUS_SUCCESS);
    List = (PVOID)Information;
    HOST_CHECK(List && List->List->Count == PCI_TYPE0_ADDRESSES * 3);
    if (List)
    {
        ULONG Size = LBP_REQUEST_HEADER + PCI_TYPE0_ADDRESSES * 3 * sizeof(IO_RESOURCE_DESCRIPTOR);

        HOST_CHECK(List->ListSize == Size);
        if (List->ListSize == Size)
        {
            for (ULONG I = 0; I < PCI_TYPE0_ADDRESSES; ++I)
            {
                PIO_RESOURCE_DESCRIPTOR D = &List->List->Descriptors[I * 3];

                HOST_CHECK(D->Type == CmResourceTypeMemory && D->Option == IO_RESOURCE_PREFERRED);
                HOST_CHECK(D->u.Memory.MinimumAddress.QuadPart == 0x80000000 + I * PAGE_SIZE && D->u.Memory.Length == PAGE_SIZE);
                HOST_CHECK(D[1].Option == IO_RESOURCE_ALTERNATIVE && D[1].u.Memory.Alignment == PAGE_SIZE);
                HOST_CHECK(D[2].Type == CmResourceTypeDevicePrivate && D[2].u.DevicePrivate.Data[0] == 1);
                HOST_CHECK(D[2].u.DevicePrivate.Data[1] == I && !D[2].u.DevicePrivate.Data[2]);
            }
        }
        ExFreePoolWithTag(List, BUS_TAG);
    }
    HOST_CHECK(Config.u.type0.ROMBaseAddress == 0x90000000);
    ExFreePoolWithTag(Boot, BUS_TAG);
}

int main(void)
{
    TestInterrupt();
    TestSizes();
    TestLineRequest();
    TestWindows();
    TestListLimits();
    HOST_CHECK(!Allocated);
    return HOST_CHECK_DONE();
}
