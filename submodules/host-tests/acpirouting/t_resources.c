/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     PCI resource discovery, firmware INTx routing and BAR restoration
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/bus/pci.c"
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
NTSTATUS LbpOfferMessages(PBUS_DEVICE Device, PIO_RESOURCE_REQUIREMENTS_LIST *Requirements) { return STATUS_SUCCESS; }
NTSTATUS LbpWakeFunction(PBUS_DEVICE Device) { return STATUS_SUCCESS; }
VOID LbpMatchPayload(PBUS_DEVICE Device) { }
NTSTATUS LbpStartMessages(PBUS_DEVICE Device, PCM_RESOURCE_LIST Raw, PCM_RESOURCE_LIST Translated) { return STATUS_SUCCESS; }
AML_NODE *LbpFindFunction(AML_NODE *Root, ULONG Address) { return NULL; }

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
    HOST_CHECK(Wanted && Wanted->AlternativeLists == 1 && Wanted->List[0].Count == Count);
    if (Wanted && Index < Wanted->List[0].Count)
    {
        Request = &Wanted->List[0].Descriptors[Index];
        HOST_CHECK(Request->Type == Type && Request->ShareDisposition == CmResourceShareDeviceExclusive && !Request->Option);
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
    const USHORT Wide = CM_RESOURCE_MEMORY_READ_WRITE | CM_RESOURCE_MEMORY_PREFETCHABLE;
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
                CheckRange(&Device, 1, 3, CmResourceTypeMemory, 0xFE000000, 0x2000000, CM_RESOURCE_MEMORY_READ_WRITE);
                CheckRange(&Device, 2, 3, CmResourceTypePort, 0xE000, 0x100, CM_RESOURCE_PORT_IO);
            }
            Config.Command = 0;
            HOST_CHECK(LbpConfigurePci(&Device, NULL, NULL) == STATUS_SUCCESS);
            HOST_CHECK(Config.Command == (PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER | (Others ? PCI_ENABLE_IO_SPACE : 0)));
            ExFreePoolWithTag(Device.Resources, BUS_TAG);
            HOST_CHECK(!Allocated);
        }
    }
}

int main(void)
{
    TestInterrupt();
    TestSizes();
    HOST_CHECK(!Allocated);
    return HOST_CHECK_DONE();
}
