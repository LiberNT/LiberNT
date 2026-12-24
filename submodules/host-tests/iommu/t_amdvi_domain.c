/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a device reaches through its domain on an AMD-Vi unit: all of a mapping or nothing of it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/io/iommu/dmaremap.c"
#include "ntos/io/iommu/amdvi.c"
#include <hostrt.h>
#include <setjmp.h>
#include "amdvi_unit.h"

#define DEVICE 0x0310
#define OTHER_DEVICE 0x0410
#define QUIET_DEVICE 0x0510
#define HANDED_OVER 0x80000000ULL
#define BASE 0x40000000ULL
#define PAGES(Count) ((ULONG64)(Count) << PAGE_SHIFT)
#define FRAME 0x100000ULL
#define LARGE 512

static const IOP_IOMMU_PROVIDER *Provider;
static LONG TablesUntilFailure = -1;
static CHAR Messages[0x4000];
/* All devices, then one that must not ask for translations */
static struct { IVRS_TABLE Table; IVRS_BLOCK Block; UCHAR Entry[12]; } Firmware;

const IOP_DMA_HARDWARE *IopFindIntelRemapping(VOID) { return NULL; }
static ULONG Pauses;
static jmp_buf Stuck;
VOID _mm_pause(VOID)
{
    if (++Pauses > 1000000)
    {
        HOST_CHECK_MSG(FALSE, "the unit never finished a command");
        longjmp(Stuck, 1);
    }
    UnitRun();
}
ULONG vDbgPrintEx(ULONG Component, ULONG Level, PCSTR Format, va_list Arguments)
{
    SIZE_T Length = strlen(Messages);

    vsnprintf(Messages + Length, sizeof(Messages) - Length, Format, Arguments);
    return 0;
}
PHYSICAL_ADDRESS NTAPI MmGetPhysicalAddress(PVOID Address) { return (PHYSICAL_ADDRESS){ .QuadPart = (LONG64)Address }; }
PVOID NTAPI MmGetVirtualForPhysical(PHYSICAL_ADDRESS Address) { return (PVOID)Address.QuadPart; }

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Size, ULONG Tag)
{
    PVOID Block;

    if (Size == PAGE_SIZE && TablesUntilFailure >= 0 && TablesUntilFailure-- == 0)
        return NULL;
    Block = aligned_alloc(PAGE_SIZE, ROUND_TO_PAGES(Size));
    memset(Block, 0xA5, Size);
    return Block;
}

PVOID NTAPI MmAllocateContiguousMemory(SIZE_T Size, PHYSICAL_ADDRESS Highest)
{
    return aligned_alloc(PAGE_SIZE, ROUND_TO_PAGES(Size));
}

PVOID NTAPI MmMapIoSpace(PHYSICAL_ADDRESS Address, SIZE_T Size, MEMORY_CACHING_TYPE Type)
{
    HOST_CHECK(Address.QuadPart == 0xFEB80000 && Size == 0x4000 && Type == MmNonCached);
    return UnitRegisters();
}

NTSTATUS NTAPI ExGetSystemFirmwareTable(ULONG Provider, ULONG Id, PVOID Buffer, ULONG Length, PULONG Returned)
{
    HOST_CHECK(Provider == 'ACPI' && Id == 'SRVI');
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

    *(PULONG)Buffer = Property == DevicePropertyBusNumber ? RequesterId >> 8 : ((RequesterId & 0xF8) << 13) | (RequesterId & 7);
    *Returned = sizeof(ULONG);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IopRegisterIommuProvider(const IOP_IOMMU_PROVIDER *New)
{
    Provider = New;
    return STATUS_SUCCESS;
}

static NTSTATUS MapFrames(PIOMMU_DMA_DOMAIN Domain, ULONG64 Logical, PPFN_NUMBER Frames, ULONG64 Count, ULONG Access)
{
    IOMMU_MAP_PHYSICAL_ADDRESS Memory = { .MapType = MapPhysicalAddressTypePfn };
    IOMMU_DMA_LOGICAL_ADDRESS Mapped;

    Memory.PfnArray.PageFrame = Frames;
    Memory.PfnArray.NumberOfPages = Count;
    return Provider->Extended.MapLogicalRangeEx(Domain, Access, &Memory, &Logical, NULL, NULL, &Mapped);
}

static NTSTATUS Map(PIOMMU_DMA_DOMAIN Domain, ULONG64 Logical, PFN_NUMBER First, ULONG Count, ULONG Access)
{
    PPFN_NUMBER Frames = malloc(Count * sizeof(*Frames));
    NTSTATUS Status;
    ULONG Index;

    for (Index = 0; Index < Count; Index++)
        Frames[Index] = First + Index;
    Status = MapFrames(Domain, Logical, Frames, Count, Access);
    free(Frames);
    return Status;
}

static NTSTATUS MapRange(PIOMMU_DMA_DOMAIN Domain, ULONG64 Logical, ULONG64 Physical, SIZE_T Size)
{
    IOMMU_MAP_PHYSICAL_ADDRESS Memory = { .MapType = MapPhysicalAddressTypeContiguousRange };
    IOMMU_DMA_LOGICAL_ADDRESS Mapped = 0;
    NTSTATUS Status;

    Memory.ContiguousRange.Base.QuadPart = Physical;
    Memory.ContiguousRange.Size = Size;
    Status = Provider->Extended.MapLogicalRangeEx(Domain, IOMMU_ACCESS_READ | IOMMU_ACCESS_WRITE, &Memory, &Logical, NULL,
                                                  NULL, &Mapped);
    HOST_CHECK(!NT_SUCCESS(Status) || Mapped == Logical);
    return Status;
}

#define READ IOMMU_ACCESS_READ
#define WRITE IOMMU_ACCESS_WRITE
#define UNMAP(Domain, Logical, Count) Provider->Extended.UnmapLogicalRange(Domain, Logical, Count)
#define REACHES(Logical, Frame) HOST_CHECK(UnitAccess(DEVICE, (Logical) + 0x123, UNIT_READ | UNIT_WRITE) == PAGES(Frame) + 0x123)
#define BLOCKED(Logical) HOST_CHECK(UnitAccess(DEVICE, Logical, UNIT_READ) == UNIT_BLOCKED)

static VOID CheckMapping(PIOMMU_DMA_DOMAIN Domain)
{
    HOST_CHECK(Map(Domain, BASE, FRAME, 3, READ | WRITE) == STATUS_SUCCESS);
    REACHES(BASE, FRAME);
    REACHES(BASE + PAGES(2), FRAME + 2);
    BLOCKED(BASE + PAGES(3));
    HOST_CHECK(Map(Domain, BASE + PAGES(8), FRAME + 8, 1, READ) == STATUS_SUCCESS);
    HOST_CHECK(UnitAccess(DEVICE, BASE + PAGES(8), UNIT_READ) == PAGES(FRAME + 8));
    HOST_CHECK(UnitAccess(DEVICE, BASE + PAGES(8), UNIT_WRITE) == UNIT_BLOCKED);
    HOST_CHECK(UnitAccess(OTHER_DEVICE, BASE, UNIT_READ | UNIT_WRITE) == BASE);

    HOST_CHECK(UNMAP(Domain, BASE + PAGES(1), 1) == STATUS_SUCCESS);
    REACHES(BASE, FRAME);
    BLOCKED(BASE + PAGES(1));
    REACHES(BASE + PAGES(2), FRAME + 2);
    HOST_CHECK(UNMAP(Domain, BASE, 9) == STATUS_SUCCESS);
    BLOCKED(BASE);
    BLOCKED(BASE + PAGES(8));
}

/* A failed mapping leaves nothing behind: its caller gives the memory to someone else */
static VOID CheckFailedMapping(PIOMMU_DMA_DOMAIN Domain)
{
    ULONG Index;

    HOST_CHECK(Map(Domain, BASE + PAGES(3), FRAME + 0x5000, 1, READ | WRITE) == STATUS_SUCCESS);
    HOST_CHECK(Map(Domain, BASE, FRAME, 5, READ | WRITE) == STATUS_RESOURCE_IN_USE);
    for (Index = 0; Index < 5; Index++)
    {
        if (Index != 3)
            BLOCKED(BASE + PAGES(Index));
    }
    REACHES(BASE + PAGES(3), FRAME + 0x5000);
    HOST_CHECK(UNMAP(Domain, BASE, 5) == STATUS_SUCCESS);

    /* The second half of this one needs a table there is no memory for */
    TablesUntilFailure = 0;
    HOST_CHECK(Map(Domain, BASE + PAGES(LARGE - 2), FRAME + 1, 4, READ | WRITE) == STATUS_INSUFFICIENT_RESOURCES);
    TablesUntilFailure = -1;
    for (Index = 0; Index < 4; Index++)
        BLOCKED(BASE + PAGES(LARGE - 2 + Index));
    HOST_CHECK(Map(Domain, BASE + PAGES(LARGE - 2), FRAME + 1, 4, READ | WRITE) == STATUS_SUCCESS);
    HOST_CHECK(UNMAP(Domain, BASE + PAGES(LARGE - 2), 4) == STATUS_SUCCESS);
}

/* Four levels of tables translate 48 bits; an address above them is not one of the addresses below */
static VOID CheckLimits(PIOMMU_DMA_DOMAIN Domain)
{
    const ULONG64 Limit = 1ULL << 48;
    PFN_NUMBER Frame = FRAME;

    HOST_CHECK(Map(Domain, 0, FRAME, 1, READ | WRITE) == STATUS_SUCCESS);
    HOST_CHECK(Map(Domain, Limit, FRAME + 1, 1, READ | WRITE) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Map(Domain, Limit - PAGES(1), FRAME + 1, 2, READ | WRITE) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Map(Domain, 0 - PAGES(1), FRAME + 1, 1, READ | WRITE) == STATUS_INVALID_PARAMETER);
    BLOCKED(Limit - PAGES(1));
    HOST_CHECK(MapFrames(Domain, 0, &Frame, 1ULL << 52, READ | WRITE) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Map(Domain, BASE, FRAME, 0, READ | WRITE) == STATUS_INVALID_PARAMETER);

    HOST_CHECK(UNMAP(Domain, Limit, 1) == STATUS_INVALID_PARAMETER);
    REACHES(0, FRAME);
    HOST_CHECK(UNMAP(Domain, 0, 1ULL << 52) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(UNMAP(Domain, 0 - PAGES(1), 2) == STATUS_INVALID_PARAMETER);
    REACHES(0, FRAME);
    HOST_CHECK(UNMAP(Domain, 0, 1) == STATUS_SUCCESS);
    BLOCKED(0);
}

/* Which page size the tables use is not the caller's business */
static VOID CheckPartOfLargePage(PIOMMU_DMA_DOMAIN Domain)
{
    /* No mapping was here before, so no smaller table is in the way */
    ULONG64 Large = 1ULL << 38, Huge = 1ULL << 39;

    HOST_CHECK(MapRange(Domain, Large, PAGES(FRAME), PAGES(2 * LARGE)) == STATUS_SUCCESS);
    REACHES(Large + PAGES(LARGE - 1), FRAME + LARGE - 1);
    REACHES(Large, FRAME);
    HOST_CHECK(UnitCached(1, Large) == 1);
    /* Finding an address taken changes nothing either, and needs no memory */
    TablesUntilFailure = 0;
    HOST_CHECK(Map(Domain, Large + PAGES(10), FRAME, 1, READ | WRITE) == STATUS_RESOURCE_IN_USE);
    HOST_CHECK(TablesUntilFailure == 0);
    TablesUntilFailure = -1;
    REACHES(Large + PAGES(10), FRAME + 10);

    HOST_CHECK(UNMAP(Domain, Large + PAGES(10), 2) == STATUS_SUCCESS);
    REACHES(Large + PAGES(9), FRAME + 9);
    BLOCKED(Large + PAGES(10));
    BLOCKED(Large + PAGES(11));
    REACHES(Large + PAGES(12), FRAME + 12);
    REACHES(Large + PAGES(LARGE), FRAME + LARGE);

    /* Without memory for the smaller pages nothing changes */
    TablesUntilFailure = 0;
    HOST_CHECK(UNMAP(Domain, Large + PAGES(12), LARGE) == STATUS_INSUFFICIENT_RESOURCES);
    TablesUntilFailure = -1;
    REACHES(Large + PAGES(12), FRAME + 12);
    REACHES(Large + PAGES(LARGE + 11), FRAME + LARGE + 11);
    HOST_CHECK(UNMAP(Domain, Large + PAGES(12), LARGE) == STATUS_SUCCESS);
    BLOCKED(Large + PAGES(12));
    BLOCKED(Large + PAGES(LARGE + 11));
    REACHES(Large + PAGES(LARGE + 12), FRAME + LARGE + 12);
    HOST_CHECK(UNMAP(Domain, Large, 2 * LARGE) == STATUS_SUCCESS);
    BLOCKED(Large);

    HOST_CHECK(MapRange(Domain, Huge, 0x40000000, 0x40000000) == STATUS_SUCCESS);
    HOST_CHECK(UNMAP(Domain, Huge + PAGES(LARGE + 1), 1) == STATUS_SUCCESS);
    REACHES(Huge, 0x40000);
    REACHES(Huge + PAGES(LARGE), 0x40000 + LARGE);
    BLOCKED(Huge + PAGES(LARGE + 1));
    REACHES(Huge + PAGES(LARGE + 2), 0x40000 + LARGE + 2);
    REACHES(Huge + PAGES(LARGE * LARGE - 1), 0x40000 + LARGE * LARGE - 1);
    HOST_CHECK(UNMAP(Domain, Huge, LARGE * LARGE) == STATUS_SUCCESS);
    BLOCKED(Huge);
}

/* What a device was refused is told with the next change of its domain, and a full log does not end that */
static VOID CheckFaults(PIOMMU_DMA_DOMAIN Domain)
{
    ULONG Index;

    HOST_CHECK(Provider->Extended.FlushDomain(Domain) == STATUS_SUCCESS);
    HOST_CHECK(UnitEvents() == 0);
    Messages[0] = 0;
    HOST_CHECK(Provider->Extended.FlushDomain(Domain) == STATUS_SUCCESS);
    HOST_CHECK(Messages[0] == 0);

    HOST_CHECK(UnitAccess(DEVICE, BASE + 0x123, UNIT_WRITE) == UNIT_BLOCKED);
    HOST_CHECK(Provider->Extended.FlushDomain(Domain) == STATUS_SUCCESS);
    HOST_CHECK(strstr(Messages, "device 0310") != NULL);
    HOST_CHECK(strstr(Messages, "write") != NULL);
    HOST_CHECK(strstr(Messages, "40000123") != NULL);
    HOST_CHECK(UnitEvents() == 0);

    for (Index = 0; Index < 300; Index++)
        BLOCKED(BASE + PAGES(Index));
    HOST_CHECK(UnitOverflow() == 1);
    HOST_CHECK(Provider->Extended.FlushDomain(Domain) == STATUS_SUCCESS);
    HOST_CHECK(UnitOverflow() == 0);
    HOST_CHECK(UnitEvents() == 0);

    Messages[0] = 0;
    BLOCKED(BASE + 0x456);
    HOST_CHECK(Provider->Extended.FlushDomain(Domain) == STATUS_SUCCESS);
    HOST_CHECK(strstr(Messages, "40000456") != NULL);
    HOST_CHECK(strstr(Messages, "read") != NULL);

    UnitHoldEvents(1);
    for (Index = 0; Index < 300; Index++)
        BLOCKED(BASE + PAGES(Index));
    HOST_CHECK(Provider->Extended.FlushDomain(Domain) == STATUS_SUCCESS);
    HOST_CHECK(UnitOverflow() == 1);
    HOST_CHECK(UnitErrors() == 0);
    UnitHoldEvents(0);
    HOST_CHECK(Provider->Extended.FlushDomain(Domain) == STATUS_SUCCESS);
    HOST_CHECK(UnitOverflow() == 0);
    Messages[0] = 0;
    BLOCKED(BASE + 0x789);
    HOST_CHECK(Provider->Extended.FlushDomain(Domain) == STATUS_SUCCESS);
    HOST_CHECK(strstr(Messages, "40000789") != NULL);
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

/*
 * A unit forgets its registers in a sleep state that takes its power, and lets every address through as it is. The
 * addresses of an attached device are not physical ones, so the unit has to be back before the device is.
 */
/* Devices that are not assigned keep all they could do while the unit was off, and that includes asking for translations */
static VOID CheckOtherDevices(VOID)
{
    ULONG Events = UnitEvents();

    HOST_CHECK(UnitAccess(OTHER_DEVICE, BASE, UNIT_READ | UNIT_WRITE) == BASE);
    HOST_CHECK(UnitTranslate(OTHER_DEVICE, BASE) == BASE);
    HOST_CHECK(UnitTranslate(OTHER_DEVICE, 0xFFFFFFFFFF000ULL) == 0xFFFFFFFFFF000ULL);
    HOST_CHECK(UnitAccessTranslated(OTHER_DEVICE, BASE) == BASE);
    HOST_CHECK(UnitForwardsPort(OTHER_DEVICE));
    HOST_CHECK(UnitForwardsSystemManagement(OTHER_DEVICE));
    HOST_CHECK(UnitEvents() == Events);
}

/* A device in a domain must not get around its table with an address it says is translated */
static VOID CheckTranslationRequests(PIOMMU_DMA_DOMAIN Domain)
{
    CheckOtherDevices();
    HOST_CHECK(Provider->Extended.FlushDomain(Domain) == STATUS_SUCCESS);

    HOST_CHECK(Map(Domain, BASE, FRAME, 1, READ | WRITE) == STATUS_SUCCESS);
    REACHES(BASE, FRAME);
    HOST_CHECK(UnitTranslate(DEVICE, BASE) == UNIT_BLOCKED);
    HOST_CHECK(UnitAccessTranslated(DEVICE, PAGES(FRAME)) == UNIT_BLOCKED);
    HOST_CHECK(UnitEvents() == 2);
    HOST_CHECK(UNMAP(Domain, BASE, 1) == STATUS_SUCCESS);
    HOST_CHECK(Provider->Extended.FlushDomain(Domain) == STATUS_SUCCESS);

    /* The firmware can forbid a device to ask */
    HOST_CHECK(UnitAccess(QUIET_DEVICE, BASE, UNIT_READ | UNIT_WRITE) == BASE);
    HOST_CHECK(UnitTranslate(QUIET_DEVICE, BASE) == UNIT_BLOCKED);
    HOST_CHECK(UnitEvents() == 1);
    HOST_CHECK(Provider->Extended.FlushDomain(Domain) == STATUS_SUCCESS);

    /* A unit that cannot answer such requests must not be told to */
    ((PIVRS_BLOCK)(IopAmdviTable + 1))->Flags = 0;
    IopAmdviSetDevice(OTHER_DEVICE, NULL);
    HOST_CHECK(UnitAccess(OTHER_DEVICE, BASE, UNIT_READ | UNIT_WRITE) == BASE);
    HOST_CHECK(UnitTranslate(OTHER_DEVICE, BASE) == UNIT_BLOCKED);
    ((PIVRS_BLOCK)(IopAmdviTable + 1))->Flags = Firmware.Block.Flags;
    IopAmdviSetDevice(OTHER_DEVICE, NULL);
    CheckOtherDevices();
}

/* The firmware can hand the unit over with translation on, and the unit then remembers what the firmware's tables said */
static VOID CheckHandOver(PIOMMU_DMA_DOMAIN Domain, BOOLEAN InvalidateAll)
{
    PULONG64 Devices = aligned_alloc(PAGE_SIZE, 512 * PAGE_SIZE), Table = aligned_alloc(PAGE_SIZE, PAGE_SIZE);

    memset(Devices, 0, 512 * PAGE_SIZE);
    memset(Table, 0, PAGE_SIZE);
    UnitKnowsInvalidateAll(InvalidateAll);
    Sleep();
    UnitLosePower();

    /* One large page of its own for the assigned device, under the number the driver's domain has as well */
    Table[BASE >> 30] = HANDED_OVER | AMDVI_PAGE_PRESENT | AMDVI_PAGE_READ | AMDVI_PAGE_WRITE;
    Devices[4 * DEVICE] = (ULONG64)Table | AMDVI_DEVICE_LEVELS(3) | AMDVI_DEVICE_VALID | AMDVI_DEVICE_TRANSLATION |
                          AMDVI_DEVICE_READ | AMDVI_DEVICE_WRITE;
    Devices[4 * DEVICE + 1] = Domain->Id;
    ((volatile ULONG64 *)UnitRegisters())[0] = (ULONG64)Devices | 511;
    ((volatile ULONG64 *)UnitRegisters())[3] = 1;
    HOST_CHECK(UnitAccess(DEVICE, BASE, UNIT_READ) == HANDED_OVER);
    HOST_CHECK(UnitAccess(OTHER_DEVICE, BASE, UNIT_READ) == BASE);
    HOST_CHECK(UnitCached(Domain->Id, BASE) == 1);

    Wake();
    HOST_CHECK(UnitCached(Domain->Id, BASE) == 0);
    REACHES(BASE, FRAME);
    REACHES(BASE + PAGES(1), FRAME + 1);
    BLOCKED(BASE + PAGES(2));
    HOST_CHECK(Provider->Extended.FlushDomain(Domain) == STATUS_SUCCESS);
    CheckOtherDevices();
    free(Table);
    free(Devices);
}

static VOID CheckWake(PIOMMU_DMA_DOMAIN Domain)
{
    ULONG Index;

    HOST_CHECK(Map(Domain, BASE, FRAME, 2, READ | WRITE) == STATUS_SUCCESS);
    REACHES(BASE, FRAME);
    /* This refusal is not taken before the power goes, and is gone with it */
    BLOCKED(BASE + PAGES(7));
    HOST_CHECK(UnitEvents() == 1);

    for (Index = 0; Index < 3; Index++)
    {
        Sleep();
        UnitLosePower();
        Messages[0] = 0;
        Wake();
        REACHES(BASE, FRAME);
        REACHES(BASE + PAGES(1), FRAME + 1);
        BLOCKED(BASE + PAGES(2));
        HOST_CHECK(UnitAccess(OTHER_DEVICE, BASE, UNIT_READ | UNIT_WRITE) == BASE);
        HOST_CHECK(UnitTranslate(OTHER_DEVICE, BASE) == BASE);
        HOST_CHECK(UnitEvents() == 1);
        HOST_CHECK(Provider->Extended.FlushDomain(Domain) == STATUS_SUCCESS);
        HOST_CHECK(UnitEvents() == 0);
        HOST_CHECK(strstr(Messages, "40002000") != NULL);
        HOST_CHECK(strstr(Messages, "40007000") == NULL);
        HOST_CHECK(Map(Domain, BASE + PAGES(2), FRAME + 2, 1, READ | WRITE) == STATUS_SUCCESS);
        REACHES(BASE + PAGES(2), FRAME + 2);
        HOST_CHECK(UNMAP(Domain, BASE + PAGES(2), 1) == STATUS_SUCCESS);
        BLOCKED(BASE + PAGES(2));
        HOST_CHECK(Provider->Extended.FlushDomain(Domain) == STATUS_SUCCESS);
    }

    /* A lighter sleep state leaves the unit as it was, with the refusals the driver did not take yet */
    BLOCKED(BASE + PAGES(9));
    Messages[0] = 0;
    Sleep();
    Wake();
    HOST_CHECK(UnitEvents() == 1);
    REACHES(BASE, FRAME);
    HOST_CHECK(Provider->Extended.FlushDomain(Domain) == STATUS_SUCCESS);
    HOST_CHECK(strstr(Messages, "40009000") != NULL);

    CheckHandOver(Domain, FALSE);
    CheckHandOver(Domain, TRUE);
    HOST_CHECK(UNMAP(Domain, BASE, 2) == STATUS_SUCCESS);
    BLOCKED(BASE);
    HOST_CHECK(Provider->Extended.FlushDomain(Domain) == STATUS_SUCCESS);
}

static VOID CheckStatuses(PIOMMU_DMA_DOMAIN Domain, PIOMMU_DMA_DEVICE Device, PDEVICE_OBJECT Object)
{
    IOMMU_DEVICE_CREATION_CONFIGURATION Configuration = { 0 };
    PIOMMU_DMA_DEVICE Second = NULL;

    HOST_CHECK(Map(Domain, BASE + 0x10, FRAME, 1, READ) == STATUS_INVALID_PARAMETER_4);
    HOST_CHECK(MapRange(Domain, BASE, PAGES(FRAME) + 0x10, PAGE_SIZE) == STATUS_INVALID_PARAMETER_3);
    HOST_CHECK(MapRange(Domain, BASE, PAGES(FRAME), PAGE_SIZE + 0x10) == STATUS_INVALID_PARAMETER_3);
    HOST_CHECK(Provider->Extended.AttachDeviceEx(Domain, Device) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Provider->Extended.DeleteDevice(Device) == STATUS_RESOURCE_IN_USE);
    HOST_CHECK(Provider->Extended.DeleteDomain(Domain) == STATUS_DEVICE_BUSY);
    HOST_CHECK(Provider->Extended.CreateDevice(Object, &Configuration, &Second) == STATUS_INVALID_PARAMETER_2);
    HOST_CHECK(Provider->Extended.CreateDevice(Object, NULL, &Second) == STATUS_SUCCESS);
    HOST_CHECK(Provider->Extended.DetachDeviceEx(Second) == STATUS_INVALID_PARAMETER_1);
    HOST_CHECK(Provider->Extended.DeleteDevice(Second) == STATUS_SUCCESS);
}

int main(void)
{
    IOMMU_DMA_DOMAIN_CREATION_FLAGS Flags = { 0 };
    DEVICE_OBJECT Object = { .DeviceExtension = (PVOID)DEVICE };
    PIOMMU_DMA_DOMAIN Domain = NULL;
    PIOMMU_DMA_DEVICE Device = NULL;

    if (setjmp(Stuck) != 0)
        return HOST_CHECK_DONE();

    Firmware.Table.Header.Length = sizeof(Firmware);
    Firmware.Table.Information = 1;
    Firmware.Block.Type = IVRS_HARDWARE;
    Firmware.Block.Length = sizeof(Firmware.Block) + sizeof(Firmware.Entry);
    Firmware.Block.DeviceId = 2;
    Firmware.Block.Hardware.Address = 0xFEB80000;
    Firmware.Block.Flags = 0x10;
    Firmware.Entry[0] = IVRS_DEVICE_ALL;
    Firmware.Entry[4] = IVRS_DEVICE_EXTENDED_SELECT;
    *(UNALIGNED USHORT *)&Firmware.Entry[5] = QUIET_DEVICE;
    *(UNALIGNED ULONG *)&Firmware.Entry[8] = 0x80000000;

    HOST_CHECK(IopInitializeDmaRemapping() == STATUS_SUCCESS);
    HOST_CHECK(Provider->Extended.CreateDomainEx(DomainTypeTranslate, Flags, NULL, NULL, &Domain) == STATUS_SUCCESS);
    HOST_CHECK(Provider->Extended.CreateDevice(&Object, NULL, &Device) == STATUS_SUCCESS);
    HOST_CHECK(UnitAccess(DEVICE, BASE, UNIT_READ) == BASE);
    /* A unit nobody uses stays off */
    Sleep();
    Wake();
    HOST_CHECK(((volatile ULONG64 *)UnitRegisters())[3] == 0);
    HOST_CHECK(Provider->Extended.AttachDeviceEx(Domain, Device) == STATUS_SUCCESS);
    BLOCKED(BASE);

    CheckTranslationRequests(Domain);
    CheckMapping(Domain);
    CheckFailedMapping(Domain);
    CheckLimits(Domain);
    CheckPartOfLargePage(Domain);
    CheckFaults(Domain);
    CheckWake(Domain);
    CheckStatuses(Domain, Device, &Object);

    HOST_CHECK(Provider->Extended.DetachDeviceEx(Device) == STATUS_SUCCESS);
    HOST_CHECK(UnitAccess(DEVICE, BASE, UNIT_READ) == BASE);
    HOST_CHECK(UnitTranslate(DEVICE, BASE) == BASE);
    HOST_CHECK(UnitAccessTranslated(DEVICE, BASE) == BASE);
    CheckOtherDevices();
    HOST_CHECK(Provider->Extended.DeleteDevice(Device) == STATUS_SUCCESS);
    HOST_CHECK(Provider->Extended.DeleteDomain(Domain) == STATUS_SUCCESS);
    HOST_CHECK(UnitErrors() == 0);
    return HOST_CHECK_DONE();
}
