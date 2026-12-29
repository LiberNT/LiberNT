/*
 * PROJECT:     LiberNT boot loader
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Map the LoongArch64 kernel and transfer the loader block
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <blefi.h>
#include "../../winload/winload.h"
#include "firmware.h"
#include <mm/arch/loongarch64/bootmap.h>

static MI_LA_BOOT_MAP OslMap;

const PCSTR OslArchSystemIdentifier = "LoongArch64";

VOID
OslArchAddConfiguration(PCONFIGURATION_COMPONENT_DATA System)
{
    ASSERT(System != NULL);
    OslCreateComponent(System, ProcessorClass, CentralProcessor, 0, OslArchSystemIdentifier, NULL, 0);
}

PVOID
PaToVa(PVOID Address)
{
    ASSERT((ULONG_PTR)Address < (1ULL << (MI_LA_VA_BITS - 1)));
    return Address ? (PVOID)(MI_LA_KERNEL_BASE | (ULONG_PTR)Address) : NULL;
}

PVOID
VaToPa(PVOID Address)
{
    ASSERT(!Address || (ULONG_PTR)Address >= MI_LA_KERNEL_BASE);
    return (PVOID)((ULONG_PTR)Address & ~MI_LA_KERNEL_BASE);
}

static BOOLEAN
OslInitializePaging(VOID)
{
    ULONG64 Low, High, PageSize, Root;
    SIZE_T Capacity = 1 + 3, Pages, Level;
    PVOID Tables, Shared;

    __asm__ volatile ("csrrd %0, 0x1C" : "=r"(Low));
    __asm__ volatile ("csrrd %0, 0x1D" : "=r"(High));
    __asm__ volatile ("csrrd %0, 0x1E" : "=r"(PageSize));
    __asm__ volatile ("csrrd %0, 0x1A" : "=r"(Root));
    if (Low != MI_LA_PWCL || High != MI_LA_PWCH || PageSize != PAGE_SHIFT || Root)
        return FALSE;

    Pages = min(MmHighestPhysicalPage, MmArchMaxLoaderPage);
    for (Level = 0; Level < 3; ++Level)
    {
        Pages = (Pages + MI_LA_INDEX_MASK) >> MI_LA_TABLE_BITS;
        Capacity += Pages;
    }

    Tables = MmAllocateMemoryWithType(Capacity << PAGE_SHIFT, LoaderStartupPdrPage);
    if (!MiLaBootInitialize(&OslMap, Tables, Capacity))
        return FALSE;

    Shared = MmAllocateMemoryWithType(PAGE_SIZE, LoaderMemoryData);
    if (!Shared || ((ULONG_PTR)Shared & MM_PAGE_MASK))
        return FALSE;
    RtlZeroMemory(Shared, PAGE_SIZE);
    return MiLaBootMapAlias(&OslMap,
                            (MI_LA_BOOT_SHARED_DATA & ~MI_LA_KERNEL_BASE) >> PAGE_SHIFT,
                            (ULONG_PTR)Shared >> PAGE_SHIFT,
                            MI_LA_VALID | MI_LA_DIRTY | MI_LA_CACHED | MI_LA_NX);
}

BOOLEAN
MempSetupPaging(PFN_NUMBER Page, PFN_NUMBER Count, BOOLEAN KernelMapping)
{
    if (!Count || Page >= MmArchMaxLoaderPage || Count > MmArchMaxLoaderPage - Page)
        return FALSE;

    if (KernelMapping)
    {
        for (; Count; --Count, ++Page)
        {
            if (!MiLaBootMapPage(&OslMap, Page, MI_LA_VALID | MI_LA_DIRTY | MI_LA_CACHED | MI_LA_NX))
                return FALSE;
        }
    }

    return TRUE;
}

static BOOLEAN
OslMapPhysicalMemory(PLOADER_PARAMETER_BLOCK Block)
{
    PPAGE_LOOKUP_TABLE_ITEM Table;
    PFN_NUMBER Count, Index, Page;
    PLOADER_PARAMETER_EXTENSION Extension = VaToPa(Block->Extension);
    PLOADER_PARAMETER_FRAMEBUFFER Video = &Extension->GopFramebuffer;
    ULONG64 Base = Video->FrameBufferBase.QuadPart, Limit = MmArchMaxLoaderPage << PAGE_SHIFT;

    Table = MmGetMemoryMap(&Count);
    if (!Table)
        return FALSE;

    for (Index = 0; Index < Count; ++Index)
    {
        TYPE_OF_MEMORY Type = Table[Index].PageAllocated;

        Page = MmLowestPhysicalPage + Index;
        if ((Type != LoaderFree && Type != LoaderFirmwareTemporary && Type != LoaderLoadedProgram &&
             Type != LoaderOsloaderStack) || !Page || Page >= MmArchMaxLoaderPage)
        {
            continue;
        }
        if (!MiLaBootMapPage(&OslMap, Page, MI_LA_VALID | MI_LA_DIRTY | MI_LA_CACHED | MI_LA_NX))
            return FALSE;
    }

    if (!Base || Base >= Limit || !Video->FrameBufferSize || Video->FrameBufferSize > Limit - Base)
        return FALSE;
    return MempSetupPaging(Base >> PAGE_SHIFT,
                           MM_SIZE_TO_PAGES((Base & MM_PAGE_MASK) + Video->FrameBufferSize),
                           TRUE);
}

static BOOLEAN
OslProtectImage(PKLDR_DATA_TABLE_ENTRY Module)
{
    PUCHAR Base = VaToPa(Module->DllBase);
    PIMAGE_NT_HEADERS Headers = RtlImageNtHeader(Base);
    PIMAGE_SECTION_HEADER Section;
    ULONG Offset, Index, Size;
    ULONG64 Frame, *Slot, Flags;

    ASSERT(Headers != NULL);
    ASSERT(Headers->OptionalHeader.SizeOfImage == Module->SizeOfImage);
    if (Headers->OptionalHeader.SectionAlignment != PAGE_SIZE || (Module->SizeOfImage & MM_PAGE_MASK))
        return FALSE;

    for (Offset = 0; Offset < Module->SizeOfImage; Offset += PAGE_SIZE)
    {
        Frame = (ULONG_PTR)(Base + Offset) >> PAGE_SHIFT;
        Slot = MiLaBootSlot(&OslMap, Frame);
        if (!Slot || !(*Slot & MI_LA_VALID))
            return FALSE;

        Flags = MI_LA_VALID | MI_LA_CACHED | MI_LA_NX;
        Section = IMAGE_FIRST_SECTION(Headers);
        for (Index = 0; Index < Headers->FileHeader.NumberOfSections; ++Index, ++Section)
        {
            Size = Section->Misc.VirtualSize ? Section->Misc.VirtualSize : Section->SizeOfRawData;
            if (Section->VirtualAddress & MM_PAGE_MASK)
                return FALSE;
            if (Offset < Section->VirtualAddress || Offset - Section->VirtualAddress >= Size)
                continue;

            if (Section->Characteristics & IMAGE_SCN_MEM_WRITE)
                Flags |= MI_LA_DIRTY;
            if (Section->Characteristics & IMAGE_SCN_MEM_EXECUTE)
                Flags &= ~MI_LA_NX;
        }

        if ((Flags & MI_LA_DIRTY) && !(Flags & MI_LA_NX))
            return FALSE;
        *Slot = (Frame << PAGE_SHIFT) | Flags;
    }

    return TRUE;
}

static BOOLEAN
OslProtectModules(PLOADER_PARAMETER_BLOCK Block)
{
    PLIST_ENTRY Head = &Block->LoadOrderListHead;
    PLIST_ENTRY Entry;

    for (Entry = VaToPa(Head->Flink); Entry != Head; Entry = VaToPa(Entry->Flink))
    {
        if (!OslProtectImage(CONTAINING_RECORD(Entry, KLDR_DATA_TABLE_ENTRY, InLoadOrderLinks)))
            return FALSE;
    }
    return TRUE;
}

BOOLEAN
OslArchMapFirmwareRuntime(ULONGLONG PhysicalStart,
                          ULONGLONG PageCount,
                          BOOLEAN Device,
                          BOOLEAN Executable,
                          PULONGLONG VirtualStart)
{
    ASSERT(VirtualStart != NULL);
    if ((PhysicalStart & MM_PAGE_MASK) || (Device && Executable) ||
        !MempSetupPaging(PhysicalStart >> PAGE_SHIFT, PageCount, FALSE))
    {
        return FALSE;
    }

    *VirtualStart = (ULONG_PTR)PaToVa((PVOID)PhysicalStart);
    for (; PageCount; --PageCount, PhysicalStart += PAGE_SIZE)
    {
        ULONG64 Frame = PhysicalStart >> PAGE_SHIFT;
        ULONG64 *Slot = MiLaBootWalk(&OslMap, Frame, TRUE);
        ULONG64 Flags = MI_LA_VALID | MI_LA_DIRTY;

        if (!Slot || (*Slot && (*Slot & ~(MI_LA_NX | (PAGE_SIZE - 1))) != PhysicalStart))
            return FALSE;

        if (!Device)
            Flags |= MI_LA_CACHED;
        /* TODO: split runtime code from data with the EFI memory attributes table */
        if (!Executable)
            Flags |= MI_LA_NX;
        *Slot = PhysicalStart | Flags;
    }
    return TRUE;
}

__attribute__((naked, aligned(PAGE_SIZE)))
static VOID
OslTlbRefill(VOID)
{
    __asm__ volatile (
        "csrwr $t0, 0x8B\n"
        "csrrd $t0, 0x1B\n"
        "lddir $t0, $t0, 3\n"
        "beqz $t0, 1f\n"
        "lddir $t0, $t0, 2\n"
        "beqz $t0, 1f\n"
        "lddir $t0, $t0, 1\n"
        "beqz $t0, 1f\n"
        "ldpte $t0, 0\n"
        "ldpte $t0, 1\n"
        "b 2f\n"
        "1:\n"
        "csrwr $zero, 0x8C\n"
        "csrwr $zero, 0x8D\n"
        "2:\n"
        "tlbfill\n"
        "csrrd $t0, 0x8B\n"
        "ertn");
}

TYPE_OF_MEMORY
OslArchDescriptorType(PFN_NUMBER Page, TYPE_OF_MEMORY Type)
{
    ASSERT(Page >= MmLowestPhysicalPage);
    ASSERT(Page < MmHighestPhysicalPage);
    return Page < MmArchMaxLoaderPage ? Type : LoaderReserve;
}

VOID
OslArchReserveFirmwareMemory(PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    if (LoaderBlock)
    {
        ASSERT(!((ULONG_PTR)OslTlbRefill & MM_PAGE_MASK));
        MmSetMemoryType((PVOID)OslTlbRefill, PAGE_SIZE, LoaderExceptionBlock);
    }
}

PRSDP
OslArchPlaceAcpiTables(_In_opt_ PRSDP Rsdp)
{
    return Rsdp;
}

VOID
OslArchPlaceRamdisk(VOID)
{
    ASSERT(!FsMemoryReader);
}

VOID
MempDump(VOID)
{
    OslTrace("OS loader: kernel root %p, %I64u table pages", OslMap.Root, (ULONG64)OslMap.Used);
    OslTrace("OS loader: %I64u pages in the physical memory map, %I64u pages spanned",
             (ULONG64)MmGetTotalPagesInLookupTable(),
             (ULONG64)MmGetLoaderPagesSpanned());
}

__attribute__((naked, noinline, used, noreturn))
static VOID
OslJumpToKernel(PLOADER_PARAMETER_BLOCK Block, ULONG_PTR Stack, PVOID EntryPoint)
{
    __asm__ volatile ("move $sp, $a1\n\t"
                      "jirl $zero, $a2, 0");
}

DECLSPEC_NORETURN
VOID
OslArchStartKernel(PVOID EntryPoint, PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    ULONG_PTR Stack = ((PLOADER_PARAMETER_BLOCK)VaToPa(LoaderBlock))->KernelStack;
    ULONG_PTR Mode = 0, Root = (ULONG_PTR)OslMap.Root, Refill = (ULONG_PTR)OslTlbRefill;
    PCSTR Text = "LA64 boot services exited\r\n";

    ASSERT(EntryPoint != NULL);
    ASSERT(Stack != 0);
    ASSERT(!(Stack & (CPU_STACK_ALIGNMENT - 1)));
    UefiLeaveBootServices();
    ASSERT(BootServicesExitedFlag);
    while (*Text)
        FwArchDebugPutChar(*Text++);

    __asm__ volatile ("csrxchg %0, %3, 0x0\n\t"
                      "dbar 0\n\t"
                      "csrwr %1, 0x1A\n\t"
                      "csrwr %2, 0x88\n\t"
                      "invtlb 0, $zero, $zero\n\t"
                      "ibar 0"
                      : "+&r"(Mode), "+&r"(Root), "+&r"(Refill)
                      : "r"(4)
                      : "memory");
    FwSetVirtualAddressMap();
    OslJumpToKernel(LoaderBlock, Stack, EntryPoint);
}

EFI_STATUS
OslLoadKernel(UINT8 *Uart)
{
    static const CHAR KernelFile[] = "\\LiberNT\\System32\\ntoskrnl.exe";
    static const GUID BasicData = {0xebd0a0a2, 0xb9e5, 0x4433, {0x87, 0xc0, 0x68, 0xb6, 0xb7, 0x26, 0x99, 0xc7}};
    PLOADER_PARAMETER_BLOCK Block;
    PHEADLESS_LOADER_BLOCK Console;
    PKLDR_DATA_TABLE_ENTRY Kernel, Hal;
    PIMAGE_NT_HEADERS Headers;
    DK_DEVICE Boot, Disk, Device;
    ULONG64 StackSize;
    PUCHAR Stack;
    PVOID Base;

    if (!OslInitializePaging())
        return EFI_UNSUPPORTED;
    if (!DkLocateBootPartition(&Boot) || !FwGetDisk(Boot.DiskIndex, &Disk))
        return EFI_NOT_FOUND;
    Disk.DiskIndex = Boot.DiskIndex;
    if (!GptFindPartitionByType(&Disk, (const UCHAR *)&BasicData, &Device))
        return EFI_NOT_FOUND;
    BlHeapAllocator = MmHeapAllocate;
    Block = OslAllocateLoaderBlock();
    if (!Block)
        return EFI_OUT_OF_RESOURCES;

    Block->Size = sizeof(*Block);
    Block->ConfigurationRoot = OslBuildConfigurationTree(Block);
    if (!Block->ConfigurationRoot)
        return EFI_OUT_OF_RESOURCES;

    if (Uart)
    {
        Console = MmHeapAllocate(sizeof(*Console));
        if (!Console)
            return EFI_OUT_OF_RESOURCES;

        if (!MiLaBootMapPage(&OslMap, (ULONG_PTR)Uart >> PAGE_SHIFT, MI_LA_VALID | MI_LA_DIRTY | MI_LA_NX))
            return EFI_OUT_OF_RESOURCES;
        Console->PortAddress = PaToVa(Uart);
        Console->IsMMIODevice = TRUE;
        Block->Extension->HeadlessLoaderBlock = PaToVa(Console);
    }

    if (!OslLoadSystemHive(Block, &Device, "\\LiberNT\\"))
        return EFI_VOLUME_CORRUPTED;
    if (!OslLoadNlsData(Block, &Device, "\\LiberNT\\"))
        return EFI_NOT_FOUND;

    Base = PeLoadImage(&Device, KernelFile, LoaderSystemCode);
    if (!Base)
        return EFI_LOAD_ERROR;
    Headers = RtlImageNtHeader(Base);
    ASSERT(Headers != NULL);
    if (Headers->OptionalHeader.Subsystem != IMAGE_SUBSYSTEM_NATIVE ||
        !Headers->OptionalHeader.AddressOfEntryPoint ||
        Headers->OptionalHeader.AddressOfEntryPoint % 4)
    {
        return EFI_UNSUPPORTED;
    }

    if (!PeLdrAllocateDataTableEntry(&Block->LoadOrderListHead,
                                     "ntoskrnl.exe",
                                     KernelFile,
                                     PaToVa(Base),
                                     &Kernel))
    {
        return EFI_OUT_OF_RESOURCES;
    }

    PeInitializeSecurityCookie(Kernel);
    PeSetSystemRoot("\\LiberNT\\");
    if (!PeLoadModule(&Block->LoadOrderListHead,
                      &Device,
                      "\\LiberNT\\System32\\",
                      "hal.dll",
                      "hal.dll",
                      LoaderHalCode,
                      0,
                      &Hal) ||
        !PeResolveImports(&Block->LoadOrderListHead, &Device, "\\LiberNT\\System32\\", Kernel))
    {
        return EFI_LOAD_ERROR;
    }

    ASSERT(Hal != NULL);
    ASSERT(Hal != Kernel);
    if (!OslLoadBootDrivers(Block, &Device, "\\LiberNT\\"))
        return EFI_LOAD_ERROR;
    StackSize = Headers->OptionalHeader.SizeOfStackReserve;
    if (!StackSize || StackSize > MAXULONG || (StackSize & MM_PAGE_MASK) ||
        StackSize < Headers->OptionalHeader.SizeOfStackCommit)
    {
        return EFI_LOAD_ERROR;
    }

    Stack = MmAllocateMemoryWithType(StackSize, LoaderStartupKernelStack);
    if (!Stack)
        return EFI_OUT_OF_RESOURCES;
    Block->KernelStack = (ULONG_PTR)PaToVa(Stack + StackSize);
    Block->KernelStackSize = (ULONG)StackSize;
    if (!OslFinalizeLoaderBlock(Block, &Device, "\\LiberNT\\", "DEBUG DEBUGPORT=COM1"))
        return EFI_NOT_FOUND;
    if (!WinLdrSetupMemoryLayout(Block))
        return EFI_OUT_OF_RESOURCES;

    if (!OslMapPhysicalMemory(Block))
        return EFI_OUT_OF_RESOURCES;
    if (!OslProtectModules(Block))
        return EFI_LOAD_ERROR;
    BlPrint(GlobalSystemTable, L"LA64 kernel mapped base=");
    BlPrintHex(GlobalSystemTable, (UINTN)Kernel->DllBase);
    BlPrint(GlobalSystemTable, L" entry=");
    BlPrintHex(GlobalSystemTable, (UINTN)Kernel->EntryPoint);
    BlPrint(GlobalSystemTable, L" stack=");
    BlPrintHex(GlobalSystemTable, Block->KernelStack);
    BlPrint(GlobalSystemTable, L" tables=");
    BlPrintHex(GlobalSystemTable, OslMap.Used);
    BlPrint(GlobalSystemTable, L"\r\n");
    OslArchStartKernel(Kernel->EntryPoint, PaToVa(Block));
}
