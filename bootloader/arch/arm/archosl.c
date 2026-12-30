/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     ARMv7 OS loader hooks: short-descriptor address space and kernel entry
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <blefi.h>
#include <fdtacpi.h>
#include <edk2/Fdt.h>
#include <libernt/fdtlib.h>
#include "../../winload/winload.h"

#define ARM_PTE_XN           0x00000001UL
#define ARM_PTE_SMALL        0x00000002UL
#define ARM_PTE_DEVICE_TYPE  0x00000004UL
#define ARM_PTE_AF           0x00000010UL
#define ARM_PTE_SW_WRITE     0x00000080UL
#define ARM_PTE_S            0x00000400UL
#define ARM_PTE_FRAME        0xFFFFF000UL

#define ARM_PTE_KERNEL       (ARM_PTE_SMALL | ARM_PTE_AF | ARM_PTE_S | ARM_PTE_SW_WRITE)
#define ARM_PTE_DATA         (ARM_PTE_KERNEL | ARM_PTE_XN)
#define ARM_PTE_DEVICE       (ARM_PTE_SMALL | ARM_PTE_AF | ARM_PTE_DEVICE_TYPE | ARM_PTE_XN | ARM_PTE_SW_WRITE)
#define ARM_PTE_HANDOFF      (ARM_PTE_SMALL | ARM_PTE_AF | ARM_PTE_S)

#define ARM_PDE_TYPE_MASK    0x00000003UL
#define ARM_PDE_TABLE        0x00000001UL
#define ARM_PDE_SECTION      0x00000002UL
#define ARM_PDE_TABLE_BASE   0xFFFFFC00UL
#define ARM_SECTION_DEVICE   0x00000004UL
#define ARM_SECTION_XN       0x00000010UL
#define ARM_SECTION_AF       0x00000400UL
#define ARM_SECTION_S        0x00010000UL
#define ARM_SECTION_SIZE     0x00100000UL
#define ARM_SECTION_DATA     (ARM_PDE_SECTION | ARM_SECTION_AF | ARM_SECTION_S | ARM_SECTION_XN)
#define ARM_SECTION_DEVICE_MAP (ARM_PDE_SECTION | ARM_SECTION_AF | ARM_SECTION_DEVICE | ARM_SECTION_XN)

#define ARM_ROOT_WORDS       4096
#define ARM_ROOT_PAGES       4
#define ARM_ROOT_ALIGNMENT   (ARM_ROOT_PAGES * MM_PAGE_SIZE)
#define ARM_SLOT_WORDS       4
#define ARM_SLOT_SHIFT       22
#define ARM_L2_TABLE_BYTES   0x400
#define ARM_TABLE_ENTRIES    1024
#define ARM_KSEG0_PAGES      (ARM_LOADER_KSEG0_SIZE >> MM_PAGE_SHIFT)
#define ARM_KSEG0_ALIGNMENT  0x200000ULL
#define ARM_MAX_PHYSICAL     0x100000000ULL
#define ARM_EXTRA_TABLES     18
#define ARM_SWITCH_PAGES     (2 * ARM_ROOT_PAGES)

typedef struct _ARM_LOADER_STATE
{
    ULONGLONG Kseg0PhysicalBase;
    PULONG Root;
    PULONG SwitchRoot;
    PULONG Pool;
    ULONG PoolCount;
    ULONG PoolUsed;
    PVOID KernelStack;
    PVOID DpcStack;
    PVOID PanicStack;
    PVOID Pcr;
    PVOID Process;
    PVOID Thread;
    PVOID SharedPage;
    PVOID Handoff;
    ULONG DeviceWindowUsed;
    ULONGLONG EarlyUartPhysical;
    ULONG EarlyUartAddress;
    ULONG FramebufferAddress;
    const VOID *DeviceTree;
    ULONG DeviceTreeSize;
    BOOLEAN Ready;
} ARM_LOADER_STATE;

DECLSPEC_NORETURN
VOID
ArmEnterKernel(
    _In_ ULONG EntryPoint,
    _In_ ULONG LoaderBlock,
    _In_ ULONG KernelStack,
    _In_ ULONG Root,
    _In_ ULONG Stub,
    _In_ ULONG SwitchRoot,
    _In_ ULONG StubAlias);

extern UCHAR ArmEnterKernelStart[];
extern UCHAR ArmEnterKernelEnd[];

void _changestack(VOID);
void _exituefi(VOID);

PFN_NUMBER MmArchMaxLoaderPage;
const PFN_NUMBER MmArchMaxRamdiskPage = (PFN_NUMBER)(ARM_MAX_PHYSICAL >> MM_PAGE_SHIFT);
const PCSTR OslArchSystemIdentifier = "ARM processor family";

static ARM_LOADER_STATE ArmLoader;

PVOID
VaToPa(
    PVOID Va)
{
    ULONG_PTR Address = (ULONG_PTR)Va;

    if (Address >= ARM_LOADER_KSEG0_BASE && Address < ARM_LOADER_KSEG0_BASE + ARM_LOADER_KSEG0_SIZE)
        return (PVOID)(ULONG_PTR)(Address - ARM_LOADER_KSEG0_BASE + ArmLoader.Kseg0PhysicalBase);
    return Va;
}

PVOID
PaToVa(
    PVOID Pa)
{
    ULONGLONG Address = (ULONG_PTR)Pa;

    if (!Pa)
        return NULL;
    ASSERT(Address >= ArmLoader.Kseg0PhysicalBase &&
           Address < ArmLoader.Kseg0PhysicalBase + ARM_LOADER_KSEG0_SIZE);
    return (PVOID)(ULONG_PTR)(Address - ArmLoader.Kseg0PhysicalBase + ARM_LOADER_KSEG0_BASE);
}

static
BOOLEAN
ArmIsRamType(
    _In_ TYPE_OF_MEMORY Type)
{
    return Type != LoaderReserve && Type != LoaderBad && Type != LoaderMaximum;
}

VOID
OslArchInitialize(VOID)
{
    PFW_MEMORY_DESCRIPTOR Map;
    ULONGLONG Lowest = ARM_MAX_PHYSICAL;
    ULONGLONG Limit;
    ULONG Count, Index;

    Map = FwGetMemoryMap(&Count);
    for (Index = 0; Map && Index < Count; Index++)
    {
        if (ArmIsRamType(Map[Index].MemoryType) && Map[Index].PageCount != 0)
            Lowest = min(Lowest, (ULONGLONG)Map[Index].BasePage << MM_PAGE_SHIFT);
    }

    if (Lowest >= ARM_MAX_PHYSICAL)
        Lowest = 0;

    ArmLoader.Kseg0PhysicalBase = Lowest & ~(ARM_KSEG0_ALIGNMENT - 1);
    Limit = min(ArmLoader.Kseg0PhysicalBase + ARM_LOADER_KSEG0_SIZE, ARM_MAX_PHYSICAL);
    MmArchMaxLoaderPage = (PFN_NUMBER)(Limit >> MM_PAGE_SHIFT);
    OslTrace("OS loader: KSEG0 maps physical %I64x-%I64x",
             ArmLoader.Kseg0PhysicalBase,
             Limit - 1);

    FwDescribeDeviceTreePlatform();
}

static
BOOLEAN
ArmIsInKseg0(
    _In_ ULONGLONG Address,
    _In_ ULONGLONG Length)
{
    return Address >= ArmLoader.Kseg0PhysicalBase && Length <= ARM_LOADER_KSEG0_SIZE &&
           Address - ArmLoader.Kseg0PhysicalBase <= ARM_LOADER_KSEG0_SIZE - Length;
}

static
PVOID
ArmAcpiPointer(
    _In_ ULONGLONG Address)
{
    return (PVOID)(ULONG_PTR)Address;
}

static
ULONGLONG
ArmAcpiAddress(
    _In_ PVOID Pointer)
{
    return (ULONG_PTR)Pointer;
}

static
VOID
ArmAcpiChecksum(
    _In_ PVOID Table,
    _In_ ULONG Length,
    _Out_ PUCHAR Checksum)
{
    PUCHAR Byte = Table;
    UCHAR Sum = 0;
    ULONG Index;

    ASSERT(Checksum >= Byte && Checksum < Byte + Length);
    *Checksum = 0;
    for (Index = 0; Index < Length; Index++)
        Sum += Byte[Index];
    *Checksum = (UCHAR)(0 - Sum);
}

static
ULONGLONG
ArmAcpiEntry(
    _In_ PDESCRIPTION_HEADER Root,
    _In_ BOOLEAN Extended,
    _In_ ULONG Index)
{
    PUCHAR Entry = (PUCHAR)(Root + 1) + Index * (Extended ? sizeof(ULONGLONG) : sizeof(ULONG));
    ULONGLONG Address = 0;

    RtlCopyMemory(&Address, Entry, Extended ? sizeof(ULONGLONG) : sizeof(ULONG));
    return Address;
}

static
ULONGLONG
ArmAcpiDsdt(
    _In_ PFADT Fadt)
{
    if (Fadt->Header.Length >= FIELD_OFFSET(FADT, x_dsdt) + sizeof(Fadt->x_dsdt) && Fadt->x_dsdt.QuadPart != 0)
        return Fadt->x_dsdt.QuadPart;
    return Fadt->dsdt;
}

/* The HAL reads the ACPI tables through KSEG0 until the memory manager runs; tables left above it are copied into it. */
PRSDP
OslArchPlaceAcpiTables(
    _In_opt_ PRSDP Rsdp)
{
    BOOLEAN Extended, Outside;
    ULONG RsdpLength, Count, Index, Size;
    ULONGLONG RootAddress, Address, DsdtAddress = 0, DsdtCopy = 0;
    PDESCRIPTION_HEADER Root, Table, NewRoot;
    PUCHAR Copy, Next;
    PRSDP NewRsdp;
    PFADT Fadt;

    if (!Rsdp)
        return NULL;

    Extended = Rsdp->Revision > 0;
    RsdpLength = Extended ? Rsdp->Length : FIELD_OFFSET(RSDP, Length);
    RootAddress = Extended ? (ULONGLONG)Rsdp->XsdtAddress.QuadPart : Rsdp->RsdtAddress;
    if (RsdpLength < FIELD_OFFSET(RSDP, Length) || (Extended && RsdpLength < FIELD_OFFSET(RSDP, XChecksum) + 1) ||
        RootAddress == 0 || RootAddress >= ARM_MAX_PHYSICAL)
    {
        return Rsdp;
    }

    Root = ArmAcpiPointer(RootAddress);
    if (Root->Length < sizeof(*Root))
        return Rsdp;
    Count = (Root->Length - sizeof(*Root)) / (Extended ? sizeof(ULONGLONG) : sizeof(ULONG));
    Outside = !ArmIsInKseg0(ArmAcpiAddress(Rsdp), RsdpLength) || !ArmIsInKseg0(RootAddress, Root->Length);
    Size = ALIGN_UP_BY(RsdpLength, 8) + ALIGN_UP_BY(Root->Length, 8);
    for (Index = 0; Index < Count; Index++)
    {
        Address = ArmAcpiEntry(Root, Extended, Index);
        if (Address == 0 || Address >= ARM_MAX_PHYSICAL)
            return Rsdp;
        Table = ArmAcpiPointer(Address);
        if (Table->Length < sizeof(*Table))
            return Rsdp;
        Outside |= !ArmIsInKseg0(Address, Table->Length);
        Size += ALIGN_UP_BY(Table->Length, 8);
        if (Table->Signature != FADT_SIGNATURE || DsdtAddress != 0)
            continue;

        DsdtAddress = ArmAcpiDsdt((PFADT)Table);
        if (DsdtAddress == 0)
            continue;
        if (DsdtAddress >= ARM_MAX_PHYSICAL || ((PDESCRIPTION_HEADER)ArmAcpiPointer(DsdtAddress))->Length < sizeof(*Table))
            return Rsdp;
        Table = ArmAcpiPointer(DsdtAddress);
        Outside |= !ArmIsInKseg0(DsdtAddress, Table->Length);
        Size += ALIGN_UP_BY(Table->Length, 8);
    }

    if (!Outside)
        return Rsdp;

    Copy = MmAllocateMemoryWithType(Size, LoaderSpecialMemory);
    if (!Copy)
    {
        OslTrace("OS loader: no memory to copy the ACPI tables into KSEG0");
        return Rsdp;
    }
    ASSERT(ArmIsInKseg0(ArmAcpiAddress(Copy), Size));

    NewRsdp = (PRSDP)Copy;
    RtlCopyMemory(NewRsdp, Rsdp, RsdpLength);
    NewRoot = (PDESCRIPTION_HEADER)(Copy + ALIGN_UP_BY(RsdpLength, 8));
    RtlCopyMemory(NewRoot, Root, Root->Length);
    Next = (PUCHAR)NewRoot + ALIGN_UP_BY(Root->Length, 8);
    if (DsdtAddress != 0)
    {
        Table = ArmAcpiPointer(DsdtAddress);
        RtlCopyMemory(Next, Table, Table->Length);
        DsdtCopy = ArmAcpiAddress(Next);
        Next += ALIGN_UP_BY(Table->Length, 8);
    }

    for (Index = 0; Index < Count; Index++)
    {
        Table = ArmAcpiPointer(ArmAcpiEntry(Root, Extended, Index));
        RtlCopyMemory(Next, Table, Table->Length);
        Address = ArmAcpiAddress(Next);
        RtlCopyMemory((PUCHAR)(NewRoot + 1) + Index * (Extended ? sizeof(ULONGLONG) : sizeof(ULONG)),
                      &Address,
                      Extended ? sizeof(ULONGLONG) : sizeof(ULONG));

        Fadt = (PFADT)Next;
        if (Fadt->Header.Signature == FADT_SIGNATURE && ArmAcpiDsdt(Fadt) == DsdtAddress && DsdtAddress != 0)
        {
            if (Fadt->dsdt == DsdtAddress)
                Fadt->dsdt = (ULONG)DsdtCopy;
            if (Fadt->Header.Length >= FIELD_OFFSET(FADT, x_dsdt) + sizeof(Fadt->x_dsdt) &&
                Fadt->x_dsdt.QuadPart != 0)
            {
                Fadt->x_dsdt.QuadPart = (LONGLONG)DsdtCopy;
            }
            ArmAcpiChecksum(Fadt, Fadt->Header.Length, &Fadt->Header.Checksum);
        }
        Next += ALIGN_UP_BY(Table->Length, 8);
    }
    ASSERT(Next == Copy + Size);

    ArmAcpiChecksum(NewRoot, NewRoot->Length, &NewRoot->Checksum);
    if (Extended)
        NewRsdp->XsdtAddress.QuadPart = (LONGLONG)ArmAcpiAddress(NewRoot);
    else
        NewRsdp->RsdtAddress = (ULONG)ArmAcpiAddress(NewRoot);
    ArmAcpiChecksum(NewRsdp, FIELD_OFFSET(RSDP, Length), &NewRsdp->Checksum);
    if (Extended)
        ArmAcpiChecksum(NewRsdp, RsdpLength, &NewRsdp->XChecksum);

    OslTrace("OS loader: ACPI tables copied into KSEG0 at %I64x", ArmAcpiAddress(Copy));
    return NewRsdp;
}

VOID
OslArchAddConfiguration(
    _In_ PCONFIGURATION_COMPONENT_DATA System)
{
    UNREFERENCED_PARAMETER(System);
}

static
PULONG
ArmAllocateTable(VOID)
{
    PULONG Table;

    do
    {
        if (ArmLoader.PoolUsed >= ArmLoader.PoolCount)
            return NULL;
        Table = ArmLoader.Pool + (SIZE_T)ArmLoader.PoolUsed++ * ARM_TABLE_ENTRIES;
    } while (Table >= ArmLoader.Root && Table < ArmLoader.Root + ARM_ROOT_WORDS);

    RtlZeroMemory(Table, MM_PAGE_SIZE);
    return Table;
}

static
PULONG
ArmGetLeaf(
    _In_ ULONG VirtualAddress)
{
    PULONG Slot = &ArmLoader.Root[(VirtualAddress >> ARM_SLOT_SHIFT) * ARM_SLOT_WORDS];
    PULONG Table;
    ULONG Index;

    if ((Slot[0] & ARM_PDE_TYPE_MASK) == 0)
    {
        Table = ArmAllocateTable();
        if (!Table)
            return NULL;
        for (Index = 0; Index < ARM_SLOT_WORDS; Index++)
        {
            ASSERT(Slot[Index] == 0);
            Slot[Index] = ((ULONG_PTR)Table + Index * ARM_L2_TABLE_BYTES) | ARM_PDE_TABLE;
        }
    }

    for (Index = 0; Index < ARM_SLOT_WORDS; Index++)
        ASSERT((Slot[Index] & ARM_PDE_TYPE_MASK) == ARM_PDE_TABLE);
    ASSERT((Slot[0] & ~ARM_PTE_FRAME) == ARM_PDE_TABLE);
    Table = (PULONG)(ULONG_PTR)(Slot[0] & ARM_PTE_FRAME);
    return &Table[(VirtualAddress >> MM_PAGE_SHIFT) & (ARM_TABLE_ENTRIES - 1)];
}

static
BOOLEAN
ArmMapPages(
    _In_ ULONG VirtualAddress,
    _In_ ULONGLONG PhysicalAddress,
    _In_ ULONG Pages,
    _In_ ULONG Attributes)
{
    PULONG Leaf;

    for (; Pages; Pages--, VirtualAddress += MM_PAGE_SIZE, PhysicalAddress += MM_PAGE_SIZE)
    {
        if (PhysicalAddress >= ARM_MAX_PHYSICAL)
            return FALSE;
        Leaf = ArmGetLeaf(VirtualAddress);
        if (!Leaf)
            return FALSE;
        if (*Leaf != 0 && (*Leaf & ARM_PTE_FRAME) != ((ULONG)PhysicalAddress & ARM_PTE_FRAME))
            return FALSE;
        *Leaf = Attributes | ((ULONG)PhysicalAddress & ARM_PTE_FRAME);
    }

    return TRUE;
}

BOOLEAN
MempSetupPaging(
    _In_ PFN_NUMBER StartPage,
    _In_ PFN_NUMBER NumberOfPages,
    _In_ BOOLEAN KernelMapping)
{
    ULONGLONG Start = (ULONGLONG)StartPage << MM_PAGE_SHIFT;
    ULONGLONG End = Start + ((ULONGLONG)NumberOfPages << MM_PAGE_SHIFT);

    if (!KernelMapping)
        return TRUE;

    return Start >= ArmLoader.Kseg0PhysicalBase &&
           End <= ArmLoader.Kseg0PhysicalBase + ARM_LOADER_KSEG0_SIZE;
}

VOID
MempDump(VOID)
{
}

static
ULONG
ArmReserveDeviceWindow(
    _In_ ULONGLONG PhysicalAddress,
    _In_ ULONG Pages,
    _In_ ULONG Attributes)
{
    ULONG Address = ARM_LOADER_DEVICE_WINDOW_BASE + (ArmLoader.DeviceWindowUsed << MM_PAGE_SHIFT);

    if (Pages > (ARM_LOADER_DEVICE_WINDOW_SIZE >> MM_PAGE_SHIFT) - ArmLoader.DeviceWindowUsed)
        return 0;
    if (!ArmMapPages(Address, PhysicalAddress & ~(ULONGLONG)(MM_PAGE_SIZE - 1), Pages, Attributes))
        return 0;

    ArmLoader.DeviceWindowUsed += Pages;
    return Address + (ULONG)(PhysicalAddress & (MM_PAGE_SIZE - 1));
}

BOOLEAN
OslArchMapFirmwareRuntime(
    _In_ ULONGLONG PhysicalStart,
    _In_ ULONGLONG PageCount,
    _In_ BOOLEAN Device,
    _In_ BOOLEAN Executable,
    _Out_ PULONGLONG VirtualStart)
{
    ULONG Address;

    if (!Device &&
        PhysicalStart >= ArmLoader.Kseg0PhysicalBase &&
        PhysicalStart + (PageCount << MM_PAGE_SHIFT) <= ArmLoader.Kseg0PhysicalBase + ARM_LOADER_KSEG0_SIZE)
    {
        *VirtualStart = (ULONG_PTR)PaToVa((PVOID)(ULONG_PTR)PhysicalStart);
        return TRUE;
    }

    if (PageCount > MAXULONG)
        return FALSE;

    Address = ArmReserveDeviceWindow(PhysicalStart,
                                     (ULONG)PageCount,
                                     Device ? ARM_PTE_DEVICE : (Executable ? ARM_PTE_KERNEL : ARM_PTE_DATA));
    *VirtualStart = Address;
    return Address != 0;
}

TYPE_OF_MEMORY
OslArchDescriptorType(
    _In_ PFN_NUMBER Page,
    _In_ TYPE_OF_MEMORY Type)
{
    UNREFERENCED_PARAMETER(Page);
    return Type;
}

VOID
OslArchPlaceRamdisk(VOID)
{
}

VOID
OslArchReserveFirmwareMemory(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    UNREFERENCED_PARAMETER(LoaderBlock);
}

VOID
OslArchSwitchStack(VOID)
{
    _changestack();
}

VOID
FwExitBootServices(VOID)
{
    _exituefi();
}

static
const VOID *
ArmFindDeviceTree(
    _Out_ PULONG Size)
{
    EFI_GUID DeviceTreeGuid = FDT_TABLE_GUID;
    UINTN Index;

    *Size = 0;
    if (!GlobalSystemTable || !GlobalSystemTable->ConfigurationTable)
        return NULL;

    for (Index = 0; Index < GlobalSystemTable->NumberOfTableEntries; Index++)
    {
        EFI_CONFIGURATION_TABLE *Entry = &GlobalSystemTable->ConfigurationTable[Index];

        if (!memcmp(&Entry->VendorGuid, &DeviceTreeGuid, sizeof(DeviceTreeGuid)))
        {
            if (!FdtValidateHeader(Entry->VendorTable, FDT_MAXIMUM_SIZE, Size))
                return NULL;
            return Entry->VendorTable;
        }
    }

    return NULL;
}

static
VOID
ArmDiscoverEarlyUart(VOID)
{
    const CHAR *Path, *Compatible;
    ULONGLONG Address, Length;
    ULONG Chosen, Node, Parent, PathLength, CompatibleLength;
    FDT Fdt;

    ArmLoader.DeviceTree = ArmFindDeviceTree(&ArmLoader.DeviceTreeSize);
    if (ArmLoader.DeviceTree &&
        ((ULONG_PTR)ArmLoader.DeviceTree < ArmLoader.Kseg0PhysicalBase ||
         (ULONGLONG)(ULONG_PTR)ArmLoader.DeviceTree + ArmLoader.DeviceTreeSize >
             ArmLoader.Kseg0PhysicalBase + ARM_LOADER_KSEG0_SIZE))
    {
        /* The kernel reads the tree through KSEG0, which does not reach where the firmware left it. */
        PVOID Copy = MmAllocateMemoryWithType(ArmLoader.DeviceTreeSize, LoaderMemoryData);

        if (Copy)
            RtlCopyMemory(Copy, ArmLoader.DeviceTree, ArmLoader.DeviceTreeSize);
        ArmLoader.DeviceTree = Copy;
    }

    if (!ArmLoader.DeviceTree || !FdtOpen(ArmLoader.DeviceTree, ArmLoader.DeviceTreeSize, &Fdt))
        return;
    if (!FdtFindNode(&Fdt, "/chosen", &Chosen, NULL))
        return;

    Path = (const CHAR *)FdtGetProperty(&Fdt, Chosen, "stdout-path", &PathLength);
    if (!Path || PathLength == 0 || Path[PathLength - 1] != '\0' ||
        !FdtResolvePath(&Fdt, Path, &Node, &Parent, NULL))
    {
        return;
    }

    Compatible = (const CHAR *)FdtGetProperty(&Fdt, Node, "compatible", &CompatibleLength);
    if (!Compatible || !FdtStringListContains(Compatible, CompatibleLength, "arm,pl011") ||
        !FdtReadReg(&Fdt, Node, Parent, 0, &Address, &Length) ||
        !FdtTranslateAddress(&Fdt, Parent, &Address) ||
        Address + MM_PAGE_SIZE > ARM_MAX_PHYSICAL)
    {
        return;
    }

    ArmLoader.EarlyUartAddress = ArmReserveDeviceWindow(Address, 1, ARM_PTE_DEVICE);
    if (ArmLoader.EarlyUartAddress)
        ArmLoader.EarlyUartPhysical = Address;
}

/* A screen debug boot has no log once the kernel runs: the kernel marks its progress on the framebuffer through this view. */
static
VOID
ArmMapScreen(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    PLOADER_PARAMETER_EXTENSION Extension;
    PLOADER_PARAMETER_FRAMEBUFFER Screen;
    ULONGLONG Base, Size;

    if (!FwDebugScreen || !LoaderBlock->Extension)
        return;

    Extension = VaToPa(LoaderBlock->Extension);
    if (Extension->Size < RTL_SIZEOF_THROUGH_FIELD(LOADER_PARAMETER_EXTENSION, GopFramebuffer))
        return;

    Screen = &Extension->GopFramebuffer;
    Base = (ULONGLONG)Screen->FrameBufferBase.QuadPart;
    Size = (ULONGLONG)Screen->PixelsPerScanLine * Screen->VerticalResolution * sizeof(ULONG);
    if (Base == 0 || Screen->PixelFormat != 32 || Screen->PixelsPerScanLine < Screen->HorizontalResolution ||
        Size == 0 || Size > Screen->FrameBufferSize || Base + Size > ARM_MAX_PHYSICAL)
    {
        return;
    }

    ArmLoader.FramebufferAddress =
        ArmReserveDeviceWindow(Base,
                               (ULONG)(((Base & (MM_PAGE_SIZE - 1)) + Size + MM_PAGE_SIZE - 1) >> MM_PAGE_SHIFT),
                               ARM_PTE_DEVICE);
    OslTrace("OS loader: framebuffer %I64x mapped for the kernel at %lx", Base, ArmLoader.FramebufferAddress);
}

static
PVOID
ArmAllocateResident(
    _In_ SIZE_T Size,
    _In_ TYPE_OF_MEMORY Type)
{
    PVOID Memory = MmAllocateMemoryWithType(Size, Type);

    if (Memory)
        RtlZeroMemory(Memory, ALIGN_UP_BY(Size, MM_PAGE_SIZE));
    return Memory;
}

static
BOOLEAN
ArmAllocateTables(VOID)
{
    PFW_MEMORY_DESCRIPTOR Map;
    ULONGLONG Highest = ArmLoader.Kseg0PhysicalBase;
    ULONG Count, Index, Tables;

    Map = FwGetMemoryMap(&Count);
    for (Index = 0; Map && Index < Count; Index++)
    {
        ULONGLONG End = ((ULONGLONG)Map[Index].BasePage + Map[Index].PageCount) << MM_PAGE_SHIFT;

        if (ArmIsRamType(Map[Index].MemoryType))
            Highest = max(Highest, End);
    }

    Highest = min(Highest, ArmLoader.Kseg0PhysicalBase + ARM_LOADER_KSEG0_SIZE);
    Tables = (ULONG)((Highest - ArmLoader.Kseg0PhysicalBase + (MM_PAGE_SIZE * ARM_TABLE_ENTRIES) - 1) /
                     (MM_PAGE_SIZE * ARM_TABLE_ENTRIES));
    /* TTBR0 needs the 16 KB root aligned to its size; the pages around it hold tables. */
    ArmLoader.PoolCount = Tables + ARM_EXTRA_TABLES + 2 * ARM_ROOT_PAGES - 1;
    ArmLoader.Pool = ArmAllocateResident((SIZE_T)ArmLoader.PoolCount * MM_PAGE_SIZE, LoaderMemoryData);
    if (!ArmLoader.Pool)
        return FALSE;

    ArmLoader.Root = (PULONG)ALIGN_UP_POINTER_BY(ArmLoader.Pool, ARM_ROOT_ALIGNMENT);
    ASSERT(ArmLoader.Root + ARM_ROOT_WORDS <= ArmLoader.Pool + (SIZE_T)ArmLoader.PoolCount * ARM_TABLE_ENTRIES);

    /* The switch root and the page after it, which holds its second-level tables; used only until the kernel runs. */
    ArmLoader.SwitchRoot = ArmAllocateResident(ARM_SWITCH_PAGES * MM_PAGE_SIZE, LoaderLoadedProgram);
    if (!ArmLoader.SwitchRoot)
        return FALSE;
    ArmLoader.SwitchRoot = (PULONG)ALIGN_UP_POINTER_BY(ArmLoader.SwitchRoot, ARM_ROOT_ALIGNMENT);
    return TRUE;
}

VOID
WinLdrSetupMachineDependent(
    _Inout_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    PARM_LOADER_BLOCK Payload = &LoaderBlock->u.Arm;

    RtlZeroMemory(Payload, sizeof(*Payload));
    if (!ArmAllocateTables())
        return;

    ArmLoader.KernelStack = ArmAllocateResident(KERNEL_STACK_SIZE, LoaderStartupKernelStack);
    ArmLoader.DpcStack = ArmAllocateResident(KERNEL_STACK_SIZE, LoaderStartupDpcStack);
    ArmLoader.PanicStack = ArmAllocateResident(KERNEL_STACK_SIZE, LoaderStartupPanicStack);
    ArmLoader.Pcr = ArmAllocateResident(ALIGN_UP_BY(sizeof(KIPCR), MM_PAGE_SIZE), LoaderStartupPcrPage);
    ArmLoader.Process = ArmAllocateResident(MM_PAGE_SIZE, LoaderMemoryData);
    ArmLoader.Thread = ArmAllocateResident(MM_PAGE_SIZE, LoaderMemoryData);
    ArmLoader.SharedPage = ArmAllocateResident(MM_PAGE_SIZE, LoaderStartupPcrPage);
    ArmLoader.Handoff = ArmAllocateResident(MM_PAGE_SIZE, LoaderLoadedProgram);
    if (!ArmLoader.KernelStack || !ArmLoader.DpcStack || !ArmLoader.PanicStack || !ArmLoader.Pcr ||
        !ArmLoader.Process || !ArmLoader.Thread || !ArmLoader.SharedPage || !ArmLoader.Handoff)
    {
        return;
    }

    if (!ArmMapPages(KI_USER_SHARED_DATA, (ULONG_PTR)ArmLoader.SharedPage, 1, ARM_PTE_DATA))
        return;

    ArmDiscoverEarlyUart();
    ArmMapScreen(LoaderBlock);

    LoaderBlock->KernelStack = (ULONG_PTR)PaToVa((PUCHAR)ArmLoader.KernelStack + KERNEL_STACK_SIZE);
    LoaderBlock->Prcb = (ULONG_PTR)PaToVa((PUCHAR)ArmLoader.Pcr + FIELD_OFFSET(KIPCR, Prcb));
    LoaderBlock->Process = (ULONG_PTR)PaToVa(ArmLoader.Process);
    LoaderBlock->Thread = (ULONG_PTR)PaToVa(ArmLoader.Thread);
#if (NTDDI_VERSION >= NTDDI_WIN8)
    LoaderBlock->KernelStackSize = KERNEL_STACK_SIZE;
#endif

    Payload->Version = ARM_LOADER_BLOCK_VERSION;
    Payload->Size = sizeof(*Payload);
    Payload->Kseg0PhysicalBase = ArmLoader.Kseg0PhysicalBase;
    Payload->PageTableRoot = (ULONG_PTR)ArmLoader.Root;
    Payload->PcrPage = (ULONG_PTR)PaToVa(ArmLoader.Pcr);
    Payload->InterruptStack = (ULONG_PTR)PaToVa((PUCHAR)ArmLoader.DpcStack + KERNEL_STACK_SIZE);
    Payload->PanicStack = (ULONG_PTR)PaToVa((PUCHAR)ArmLoader.PanicStack + KERNEL_STACK_SIZE);
    Payload->DpcStack = Payload->InterruptStack;
    Payload->SharedUserDataPage = (ULONG_PTR)ArmLoader.SharedPage;
    Payload->EarlyUartPhysical = ArmLoader.EarlyUartPhysical;
    Payload->EarlyUartAddress = ArmLoader.EarlyUartAddress;
    Payload->EarlyUartInterface = ArmLoader.EarlyUartAddress ? ARM_EARLY_UART_PL011 : ARM_EARLY_UART_NONE;
    Payload->FramebufferAddress = ArmLoader.FramebufferAddress;
    if (ArmLoader.DeviceTree)
    {
        Payload->DeviceTree = (ULONG_PTR)PaToVa((PVOID)ArmLoader.DeviceTree);
        Payload->DeviceTreeSize = ArmLoader.DeviceTreeSize;
    }

    ArmLoader.Ready = TRUE;
}

static
BOOLEAN
ArmMapKseg0(VOID)
{
    PPAGE_LOOKUP_TABLE_ITEM Table;
    PFN_NUMBER Count, Index, First, Last;

    Table = MmGetMemoryMap(&Count);
    if (!Table)
        return FALSE;

    First = (PFN_NUMBER)(ArmLoader.Kseg0PhysicalBase >> MM_PAGE_SHIFT);
    Last = First + ARM_KSEG0_PAGES;
    for (Index = 0; Index < Count; Index++)
    {
        PFN_NUMBER Page = MmLowestPhysicalPage + Index;

        if (Page < First || Page >= Last || !ArmIsRamType(Table[Index].PageAllocated))
            continue;
        if (!ArmMapPages(ARM_LOADER_KSEG0_BASE + (ULONG)((Page - First) << MM_PAGE_SHIFT),
                         (ULONGLONG)Page << MM_PAGE_SHIFT,
                         1,
                         ARM_PTE_KERNEL))
        {
            return FALSE;
        }
    }

    return TRUE;
}

static
VOID
ArmMapSwitchPage(
    _In_ ULONG VirtualAddress,
    _In_ ULONG PhysicalAddress,
    _In_ ULONG TableIndex)
{
    PULONG Entry = &ArmLoader.SwitchRoot[VirtualAddress / ARM_SECTION_SIZE];
    PULONG Table;

    ASSERT((VirtualAddress & (MM_PAGE_SIZE - 1)) == 0);
    ASSERT((PhysicalAddress & (MM_PAGE_SIZE - 1)) == 0);
    ASSERT(TableIndex < MM_PAGE_SIZE / ARM_L2_TABLE_BYTES);
    if ((*Entry & ARM_PDE_TYPE_MASK) == 0)
    {
        Table = ArmLoader.SwitchRoot + ARM_ROOT_WORDS + TableIndex * (ARM_L2_TABLE_BYTES / sizeof(ULONG));
        *Entry = (ULONG_PTR)Table | ARM_PDE_TABLE;
    }

    ASSERT((*Entry & ~ARM_PDE_TABLE_BASE) == ARM_PDE_TABLE);
    Table = (PULONG)(ULONG_PTR)(*Entry & ARM_PDE_TABLE_BASE);
    Entry = &Table[(VirtualAddress / MM_PAGE_SIZE) % (ARM_L2_TABLE_BYTES / sizeof(ULONG))];
    ASSERT(*Entry == 0 || *Entry == (ARM_PTE_HANDOFF | PhysicalAddress));
    *Entry = ARM_PTE_HANDOFF | PhysicalAddress;
}

/* The stub turns translation on where it runs (ARM ARM B3.2.4) through a root mapping only its page there and at its KSEG0 alias. */
static
BOOLEAN
ArmMapHandoff(VOID)
{
    ULONG Stub = (ULONG)(ULONG_PTR)ArmLoader.Handoff;
    ULONG Alias = (ULONG)(ULONG_PTR)PaToVa((PVOID)(ULONG_PTR)Stub);
    /* The address of a label in Thumb code has its low bit set. */
    PUCHAR Code = (PUCHAR)((ULONG_PTR)ArmEnterKernelStart & ~(ULONG_PTR)1);
    SIZE_T Length = (SIZE_T)(((ULONG_PTR)ArmEnterKernelEnd & ~(ULONG_PTR)1) - (ULONG_PTR)Code);

    ASSERT(Length != 0 && Length <= MM_PAGE_SIZE);
    ASSERT((Stub & (MM_PAGE_SIZE - 1)) == 0);
    ASSERT(((ULONG_PTR)ArmLoader.SwitchRoot & (ARM_ROOT_ALIGNMENT - 1)) == 0);
    ASSERT(Alias - ARM_LOADER_KSEG0_BASE < ARM_LOADER_KSEG0_SIZE);
    /* KSEG0 moves addresses by a multiple of its 2 MB alignment: the two pages share a section only when they are one. */
    ASSERT((Alias / ARM_SECTION_SIZE != Stub / ARM_SECTION_SIZE) || (Alias == Stub));

    RtlCopyMemory(ArmLoader.Handoff, Code, Length);
    RtlZeroMemory(ArmLoader.SwitchRoot, ARM_ROOT_ALIGNMENT + MM_PAGE_SIZE);
    ArmMapSwitchPage(Stub, Stub, 0);
    ArmMapSwitchPage(Alias, Stub, 1);
    return ArmMapPages(Alias, Stub, 1, ARM_PTE_KERNEL);
}

/* Until the HAL has mapped its devices and firmware tables it reaches them at their physical addresses. */
static
BOOLEAN
ArmMapIdentity(VOID)
{
    PPAGE_LOOKUP_TABLE_ITEM Lookup;
    PULONG Entry, Table;
    PFN_NUMBER Count, Page, First;
    ULONG Address, Index;
    BOOLEAN Ram;

    Lookup = MmGetMemoryMap(&Count);
    if (!Lookup)
        return FALSE;

    for (Address = 0; Address < ARM_LOADER_KSEG0_BASE; Address += ARM_SECTION_SIZE)
    {
        Entry = &ArmLoader.Root[Address / ARM_SECTION_SIZE];
        ASSERT((*Entry & ARM_PDE_TYPE_MASK) != ARM_PDE_SECTION);

        Ram = FALSE;
        First = Address >> MM_PAGE_SHIFT;
        for (Page = First; !Ram && Page < First + (ARM_SECTION_SIZE >> MM_PAGE_SHIFT); Page++)
        {
            Ram = Page >= MmLowestPhysicalPage && Page - MmLowestPhysicalPage < Count &&
                  ArmIsRamType(Lookup[Page - MmLowestPhysicalPage].PageAllocated);
        }

        if ((*Entry & ARM_PDE_TYPE_MASK) == 0)
        {
            *Entry = (Ram ? ARM_SECTION_DATA : ARM_SECTION_DEVICE_MAP) | Address;
            continue;
        }

        ASSERT((*Entry & ARM_PDE_TYPE_MASK) == ARM_PDE_TABLE);
        Table = (PULONG)(ULONG_PTR)(*Entry & ARM_PDE_TABLE_BASE);
        for (Index = 0; Index < ARM_L2_TABLE_BYTES / sizeof(ULONG); Index++)
        {
            if (!(Table[Index] & ARM_PDE_TYPE_MASK))
                Table[Index] = (Ram ? ARM_PTE_DATA : ARM_PTE_DEVICE) | (Address + (Index << MM_PAGE_SHIFT));
        }
    }

    return TRUE;
}

static
VOID
ArmCleanRange(
    _In_ ULONG_PTR Start,
    _In_ SIZE_T Length)
{
    ULONG Ctr = _MoveFromCoprocessor(15, 0, 0, 0, 1);
    ULONG Line = 4UL << ((Ctr >> 16) & 0xF);
    ULONG_PTR Address = Start & ~(ULONG_PTR)(Line - 1);

    for (; Address < Start + Length; Address += Line)
        _MoveToCoprocessor((ULONG)Address, 15, 0, 7, 10, 1);
    __dsb(_ARM_BARRIER_SY);
}

static
VOID
ArmCleanLoadedImages(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    PLIST_ENTRY Head = VaToPa(&LoaderBlock->LoadOrderListHead);
    PLIST_ENTRY Entry;

    for (Entry = VaToPa(Head->Flink); Entry != Head; Entry = VaToPa(Entry->Flink))
    {
        PKLDR_DATA_TABLE_ENTRY Module = CONTAINING_RECORD(Entry, KLDR_DATA_TABLE_ENTRY, InLoadOrderLinks);

        ArmCleanRange((ULONG_PTR)VaToPa(Module->DllBase), Module->SizeOfImage);
    }
}

BOOLEAN
OslArchPrepareHandoff(
    _Inout_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    WinLdrSetupMachineDependent(LoaderBlock);

    if (!ArmLoader.Ready || !WinLdrSetupMemoryLayout(LoaderBlock) || !ArmMapKseg0() || !ArmMapHandoff() ||
        !ArmMapIdentity())
    {
        return FALSE;
    }

    ArmCleanLoadedImages(LoaderBlock);
    FwExitBootServices();
    OslFinishRamdiskMove();
    return TRUE;
}

DECLSPEC_NORETURN
VOID
OslArchStartKernel(
    _In_ PVOID EntryPoint,
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    PLOADER_PARAMETER_BLOCK Physical = VaToPa(LoaderBlock);

    ArmCleanRange((ULONG_PTR)ArmLoader.Pool, (SIZE_T)ArmLoader.PoolCount * MM_PAGE_SIZE);
    ArmCleanRange((ULONG_PTR)ArmLoader.Handoff, MM_PAGE_SIZE);
    ArmCleanRange((ULONG_PTR)ArmLoader.SwitchRoot, ARM_ROOT_ALIGNMENT + MM_PAGE_SIZE);
    ArmEnterKernel((ULONG)(ULONG_PTR)EntryPoint,
                   (ULONG)(ULONG_PTR)LoaderBlock,
                   (ULONG)Physical->KernelStack,
                   (ULONG)(ULONG_PTR)ArmLoader.Root,
                   (ULONG)(ULONG_PTR)ArmLoader.Handoff,
                   (ULONG)(ULONG_PTR)ArmLoader.SwitchRoot,
                   (ULONG)(ULONG_PTR)PaToVa(ArmLoader.Handoff));
}

BOOLEAN
OslArchPrepareResume(
    _In_ PLNT_HIBER_HEADER Header,
    _In_ ULONG64 HighestPage)
{
    UNREFERENCED_PARAMETER(Header);
    UNREFERENCED_PARAMETER(HighestPage);
    return FALSE;
}

DECLSPEC_NORETURN
VOID
OslArchResume(
    _In_ ULONG64 Operations)
{
    UNREFERENCED_PARAMETER(Operations);

    for (;;)
        __wfi();
}
