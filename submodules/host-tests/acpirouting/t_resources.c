/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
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
static BOOLEAN FailRead, Routed;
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

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Size, ULONG Tag) { ++Allocated; return malloc(Size); }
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
    ULONG Primaries;

    HOST_CHECK(LbpQueryResources(Device, FALSE, &Information) == STATUS_SUCCESS);
    Boot = (PCM_RESOURCE_LIST)Information;
    HOST_CHECK(Boot && Boot->Count == 1 && Boot->List[0].PartialResourceList.Count == Count);
    if (Boot && Index < Boot->List[0].PartialResourceList.Count)
    {
        Descriptor = &Boot->List[0].PartialResourceList.PartialDescriptors[Index];
        HOST_CHECK(Descriptor->Type == Type && Descriptor->ShareDisposition == CmResourceShareDeviceExclusive);
        HOST_CHECK((Descriptor->Flags & ~CM_RESOURCE_MEMORY_LARGE) == Flags);
        HOST_CHECK(RtlCmDecodeMemIoResource(Descriptor, &Start) == Size && Start == Address);
    }
    if (Boot)
        ExFreePoolWithTag(Boot, BUS_TAG);
    HOST_CHECK(LbpQueryResources(Device, TRUE, &Information) == STATUS_SUCCESS);
    Wanted = (PIO_RESOURCE_REQUIREMENTS_LIST)Information;
    HOST_CHECK(Wanted && Wanted->AlternativeLists == 1);
    Request = Wanted ? Primary(&Wanted->List[0], Index, &Primaries) : NULL;
    HOST_CHECK(Request && Primaries == Count);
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

int main(void)
{
    TestInterrupt();
    TestSizes();
    TestWindows();
    HOST_CHECK(!Allocated);
    return HOST_CHECK_DONE();
}
