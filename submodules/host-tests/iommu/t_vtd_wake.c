/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An attached device reaches the same memory after the VT-d units lost their power in a sleep state
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/io/iommu/dmaremap.c"
#undef NDEBUG
#include "ntos/io/iommu/vtd.c"
#include <hostrt.h>
#include <setjmp.h>

#define DEVICE 0x0310
#define OTHER_DEVICE 0x0410
#define BASE 0x40000000ULL
#define FRAME 0x100000ULL
#define PAGES(Count) ((ULONG64)(Count) << PAGE_SHIFT)
#define BLOCKED MAXULONG64
#define UNITS 2
#define UNIT_ADDRESS(Unit) (0xFED90000ULL + (Unit) * 0x1000)
#define IOTLB_OFFSET 0x100

static struct { ULONG64 Registers[VTD_REGISTER_SPACE / sizeof(ULONG64)] __attribute__((aligned(PAGE_SIZE))); ULONG64 Root; } Units[UNITS];
static struct { DMAR_TABLE Table; struct { DMAR_STRUCTURE Structure; } Unit[UNITS]; } Firmware;
static const IOP_IOMMU_PROVIDER *Provider;
static ULONG Pauses;
static jmp_buf Stuck;

#define UNIT(Index) ((PVTD_REGISTERS)Units[Index].Registers)

/* What the units do with the commands they were given */
static VOID RunUnits(VOID)
{
    PVTD_REGISTERS Registers;
    volatile ULONG64 *Iotlb;
    ULONG Unit, Command;

    for (Unit = 0; Unit < UNITS; Unit++)
    {
        Registers = UNIT(Unit);
        Command = Registers->GlobalCommand;
        if (Command & VTD_COMMAND_SET_ROOT_TABLE)
        {
            Units[Unit].Root = Registers->RootTable;
            Registers->GlobalCommand &= ~VTD_COMMAND_SET_ROOT_TABLE;
            Registers->GlobalStatus |= VTD_COMMAND_SET_ROOT_TABLE;
        }
        Registers->GlobalStatus = (Registers->GlobalStatus & ~VTD_COMMAND_TRANSLATION) | (Command & VTD_COMMAND_TRANSLATION);
        Registers->ContextCommand &= ~VTD_CONTEXT_INVALIDATE;
        Iotlb = (volatile ULONG64 *)((PUCHAR)Registers + IOTLB_OFFSET + 8);
        *Iotlb &= ~VTD_IOTLB_INVALIDATE;
    }
}

static VOID GivePower(VOID)
{
    ULONG Unit;

    memset(Units, 0, sizeof(Units));
    for (Unit = 0; Unit < UNITS; Unit++)
    {
        /* 256 domains, four levels; devices can pass through */
        UNIT(Unit)->Capability = 2 | (4 << 8);
        UNIT(Unit)->ExtendedCapability = (1 << 6) | ((IOTLB_OFFSET / 16) << 8);
    }
}

static ULONG64 Access(ULONG Unit, USHORT RequesterId, ULONG64 Address)
{
    const ULONG64 *Table;
    ULONG64 Entry;
    LONG Level;

    RunUnits();
    if (!(UNIT(Unit)->GlobalStatus & VTD_COMMAND_TRANSLATION))
        return Address;
    Entry = ((const ULONG64 *)Units[Unit].Root)[(RequesterId >> 8) * 2];
    if (!(Entry & VTD_PRESENT))
        return BLOCKED;
    Table = (const ULONG64 *)(Entry & IOP_DMA_ADDRESS_MASK);
    Entry = Table[(RequesterId & 0xFF) * 2];
    if (!(Entry & VTD_PRESENT))
        return BLOCKED;
    if ((Entry & 0xC) == VTD_CONTEXT_TYPE_PASS_THROUGH)
        return Address;
    for (Level = 3; Level >= 0; Level--)
    {
        Entry = ((const ULONG64 *)(Entry & IOP_DMA_ADDRESS_MASK))[(Address >> (PAGE_SHIFT + 9 * Level)) & 511];
        if (!(Entry & (VTD_READ | VTD_WRITE)))
            return BLOCKED;
    }
    return (Entry & IOP_DMA_ADDRESS_MASK) + BYTE_OFFSET(Address);
}

const IOP_DMA_HARDWARE *IopFindAmdRemapping(VOID) { return NULL; }
BOOLEAN NTAPI KeInvalidateAllCaches(VOID) { return TRUE; }
VOID _mm_pause(VOID)
{
    if (++Pauses > 1000000)
    {
        HOST_CHECK_MSG(FALSE, "a unit never finished a command");
        longjmp(Stuck, 1);
    }
    RunUnits();
}
PHYSICAL_ADDRESS NTAPI MmGetPhysicalAddress(PVOID Address) { return (PHYSICAL_ADDRESS){ .QuadPart = (LONG64)Address }; }
PVOID NTAPI MmGetVirtualForPhysical(PHYSICAL_ADDRESS Address) { return (PVOID)Address.QuadPart; }
PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Size, ULONG Tag)
{
    (void)Type; (void)Tag;
    return aligned_alloc(PAGE_SIZE, ROUND_TO_PAGES(Size));
}

PVOID NTAPI MmMapIoSpace(PHYSICAL_ADDRESS Address, SIZE_T Size, MEMORY_CACHING_TYPE Type)
{
    ULONG Unit = (ULONG)((Address.QuadPart - UNIT_ADDRESS(0)) / 0x1000);

    HOST_CHECK(Unit < UNITS && Size == VTD_REGISTER_SPACE && Type == MmNonCached);
    return Units[Unit].Registers;
}

NTSTATUS NTAPI ExGetSystemFirmwareTable(ULONG ProviderId, ULONG Id, PVOID Buffer, ULONG Length, PULONG Returned)
{
    HOST_CHECK(ProviderId == 'ACPI' && Id == 'RAMD');
    *Returned = sizeof(Firmware);
    if (Length < sizeof(Firmware))
        return STATUS_BUFFER_TOO_SMALL;
    memcpy(Buffer, &Firmware, sizeof(Firmware));
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoGetDeviceProperty(PDEVICE_OBJECT Device, DEVICE_REGISTRY_PROPERTY Property, ULONG Length, PVOID Buffer,
                                   PULONG Returned)
{
    ULONG_PTR RequesterId = (ULONG_PTR)Device->DeviceExtension;

    (void)Length;
    *(PULONG)Buffer = Property == DevicePropertyBusNumber ? RequesterId >> 8 : ((RequesterId & 0xF8) << 13) | (RequesterId & 7);
    *Returned = sizeof(ULONG);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IopRegisterIommuProvider(const IOP_IOMMU_PROVIDER *New)
{
    Provider = New;
    return STATUS_SUCCESS;
}

/* Nothing can begin to change a domain while its unit has no power */
static VOID Sleep(VOID)
{
    if (Provider->Sleep == NULL)
        return;
    HOST_CHECK(!IopDmaLock.Locked);
    Provider->Sleep();
    HOST_CHECK(IopDmaLock.Locked);
}

static VOID Wake(VOID)
{
    if (Provider->Wake == NULL)
        return;
    Provider->Wake();
    HOST_CHECK(!IopDmaLock.Locked);
}

static NTSTATUS Map(PIOMMU_DMA_DOMAIN Domain, ULONG64 Logical, ULONG64 Physical, ULONG Count)
{
    IOMMU_MAP_PHYSICAL_ADDRESS Memory = { .MapType = MapPhysicalAddressTypeContiguousRange };
    IOMMU_DMA_LOGICAL_ADDRESS Mapped = 0;

    Memory.ContiguousRange.Base.QuadPart = Physical;
    Memory.ContiguousRange.Size = PAGES(Count);
    return Provider->Extended.MapLogicalRangeEx(Domain, IOMMU_ACCESS_READ | IOMMU_ACCESS_WRITE, &Memory, &Logical, NULL, NULL,
                                                &Mapped);
}

static VOID Check(const char *When)
{
    ULONG Unit;

    for (Unit = 0; Unit < UNITS; Unit++)
    {
        HOST_CHECK_MSG(Access(Unit, DEVICE, BASE + 0x123) == PAGES(FRAME) + 0x123, "%s: unit %u leads the device to 0x%llx", When,
                       (unsigned)Unit, (unsigned long long)Access(Unit, DEVICE, BASE + 0x123));
        HOST_CHECK_MSG(Access(Unit, DEVICE, BASE + PAGES(4)) == BLOCKED, "%s: unit %u lets the device reach unmapped memory",
                       When, (unsigned)Unit);
        HOST_CHECK(Access(Unit, OTHER_DEVICE, BASE) == BASE);
    }
}

int main(void)
{
    IOMMU_DMA_DOMAIN_CREATION_FLAGS Flags = { 0 };
    DEVICE_OBJECT Object = { .DeviceExtension = (PVOID)DEVICE };
    PIOMMU_DMA_DOMAIN Domain = NULL;
    PIOMMU_DMA_DEVICE Device = NULL;
    ULONG64 *Table;
    ULONG Unit;

    if (setjmp(Stuck) != 0)
        return HOST_CHECK_DONE();

    Firmware.Table.Header.Length = sizeof(Firmware);
    for (Unit = 0; Unit < UNITS; Unit++)
    {
        Firmware.Unit[Unit].Structure.Type = DMAR_TYPE_HARDWARE_UNIT;
        Firmware.Unit[Unit].Structure.Length = sizeof(Firmware.Unit[Unit]);
        Firmware.Unit[Unit].Structure.HardwareUnit.Flags = DMAR_INCLUDE_ALL;
        Firmware.Unit[Unit].Structure.HardwareUnit.Address = UNIT_ADDRESS(Unit);
    }

    GivePower();
    HOST_CHECK(IopInitializeDmaRemapping() == STATUS_SUCCESS);
    HOST_CHECK(Provider->Extended.CreateDomainEx(DomainTypeTranslate, Flags, NULL, NULL, &Domain) == STATUS_SUCCESS);
    HOST_CHECK(Provider->Extended.CreateDevice(&Object, NULL, &Device) == STATUS_SUCCESS);
    /* Units nobody uses stay off */
    Sleep();
    Wake();
    HOST_CHECK(UNIT(0)->GlobalCommand == 0 && UNIT(1)->GlobalCommand == 0);
    HOST_CHECK(Provider->Extended.AttachDeviceEx(Domain, Device) == STATUS_SUCCESS);
    HOST_CHECK(Map(Domain, BASE, PAGES(FRAME), 1) == STATUS_SUCCESS);
    Check("attached");

    Sleep();
    GivePower();
    Wake();
    Check("awake");
    HOST_CHECK(Map(Domain, BASE + PAGES(1), PAGES(FRAME + 1), 1) == STATUS_SUCCESS);
    HOST_CHECK(Access(1, DEVICE, BASE + PAGES(1)) == PAGES(FRAME + 1));

    /* A lighter sleep state leaves the units on */
    Sleep();
    Wake();
    Check("still on");

    /* The firmware can hand a unit over with translation on and tables of its own */
    Sleep();
    GivePower();
    Table = aligned_alloc(PAGE_SIZE, PAGE_SIZE);
    memset(Table, 0, PAGE_SIZE);
    UNIT(1)->RootTable = (ULONG64)Table;
    UNIT(1)->GlobalCommand = VTD_COMMAND_SET_ROOT_TABLE | VTD_COMMAND_TRANSLATION;
    HOST_CHECK(Access(1, OTHER_DEVICE, BASE) == BLOCKED);
    Wake();
    Check("handed over");
    free(Table);

    HOST_CHECK(Provider->Extended.DetachDeviceEx(Device) == STATUS_SUCCESS);
    HOST_CHECK(Access(0, DEVICE, BASE) == BASE && Access(1, DEVICE, BASE) == BASE);
    HOST_CHECK(Provider->Extended.DeleteDevice(Device) == STATUS_SUCCESS);
    HOST_CHECK(Provider->Extended.DeleteDomain(Domain) == STATUS_SUCCESS);
    return HOST_CHECK_DONE();
}
