/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     AMD64 OS loader hooks: address space, descriptor tables and kernel entry
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "../../winload/winload.h"
#include <libernt/imageprotection.h>

#define AMD64_LOADER_PAGES   0x100000
#define AMD64_RAMDISK_PAGES  0x8000000
#define AMD64_GDT_ENTRIES    128
#define AMD64_IDT_ENTRIES    256
#define AMD64_TABLE_MASK     0x1FF
#define AMD64_TABLE_BITS     9
#define AMD64_PML4_SHIFT     39
#define AMD64_LARGE_PAGE     0x200000
#define AMD64_APIC_FEATURE   0x200
#define AMD64_APIC_MSR       0x1B
#define AMD64_COM1           0x3F8
#define AMD64_COM_STATUS     5
#define AMD64_COM_READY      0x20
#define AMD64_COM_SPINS      0x10000
#define AMD64_HIBER_CODE     0x100
#define AMD64_HIBER_STACK    0x100
#define AMD64_PAGES_PER_GB   0x40000
#define AMD64_PDE_LARGE      0x83
#define AMD64_PTE_TABLE      0x3

#define AMD64_KERNEL_CODE    0x00209B0000000000ULL
#define AMD64_KERNEL_DATA    0x00CF93000000FFFFULL
#define AMD64_USER_CODE32    0x00CFFB000000FFFFULL
#define AMD64_USER_DATA      0x00CFF3000000FFFFULL
#define AMD64_USER_CODE      0x0020FB0000000000ULL
#define AMD64_USER_TEB32     0xFF40F3FD50003C00ULL

typedef VOID (NTAPI *PAMD64_KERNEL_ENTRY)(PLOADER_PARAMETER_BLOCK LoaderBlock);

typedef struct _AMD64_HIBER_JUMP
{
    ULONG64 Cr3;
    ULONG64 Operations;
    ULONG64 Reserved0;
    ULONG64 StubBase;
    ULONG64 StubEntry;
    USHORT Reserved[3];
    USHORT StubGdtLimit;
    ULONG64 StubGdtBase;
} AMD64_HIBER_JUMP, *PAMD64_HIBER_JUMP;

C_ASSERT(FIELD_OFFSET(AMD64_HIBER_JUMP, Operations) == 8);
C_ASSERT(FIELD_OFFSET(AMD64_HIBER_JUMP, StubBase) == 24);
C_ASSERT(FIELD_OFFSET(AMD64_HIBER_JUMP, StubEntry) == 32);
C_ASSERT(FIELD_OFFSET(AMD64_HIBER_JUMP, StubGdtLimit) == 46);
C_ASSERT(sizeof(AMD64_HIBER_JUMP) <= AMD64_HIBER_CODE);

typedef VOID (*PAMD64_HIBER_TRAMPOLINE)(PAMD64_HIBER_JUMP Jump);

extern UCHAR OslHiberTrampoline[];
extern UCHAR OslHiberTrampolineEnd[];

void _changestack(VOID);

VOID
Amd64LoadDescriptorTables(
    _In_ PVOID Gdtr,
    _In_ PVOID Idtr);

PFN_NUMBER MmArchMaxLoaderPage = AMD64_LOADER_PAGES;
const PFN_NUMBER MmArchMaxRamdiskPage = AMD64_RAMDISK_PAGES;
const PCSTR OslArchSystemIdentifier = "AT/AT COMPATIBLE";

static PHARDWARE_PTE Amd64Pml4;
static PUCHAR Amd64Gdt;
static PKTSS64 Amd64Tss;
static BOOLEAN Amd64Ready;
static HARDWARE_PTE Amd64FirmwareLow[256];
static HARDWARE_PTE Amd64LoaderLow[256];
static PAMD64_HIBER_JUMP Amd64HiberJump;

PVOID
VaToPa(
    PVOID Va)
{
    return (PVOID)((ULONG_PTR)Va & ~(ULONG_PTR)KSEG0_BASE);
}

PVOID
PaToVa(
    PVOID Pa)
{
    return Pa ? (PVOID)((ULONG_PTR)Pa | (ULONG_PTR)KSEG0_BASE) : NULL;
}

static
VOID
Amd64LateDebugPutChar(
    UCHAR Character)
{
    ULONG Spins;

    for (Spins = 0; Spins < AMD64_COM_SPINS; Spins++)
    {
        if (__inbyte(AMD64_COM1 + AMD64_COM_STATUS) & AMD64_COM_READY)
            break;
    }

    __outbyte(AMD64_COM1, Character);
}

static
PHARDWARE_PTE
Amd64GetPte(
    _In_ ULONG64 VirtualAddress)
{
    PHARDWARE_PTE Table = Amd64Pml4;
    PHARDWARE_PTE Entry, Next;
    ULONG Shift;

    for (Shift = AMD64_PML4_SHIFT; Shift > MM_PAGE_SHIFT; Shift -= AMD64_TABLE_BITS)
    {
        Entry = &Table[(VirtualAddress >> Shift) & AMD64_TABLE_MASK];
        if (!Entry->Valid)
        {
            Next = MmAllocateMemoryWithType(MM_PAGE_SIZE, LoaderMemoryData);
            if (!Next)
                return NULL;

            RtlZeroMemory(Next, MM_PAGE_SIZE);
            Entry->Valid = 1;
            Entry->Write = 1;
            Entry->PageFrameNumber = (ULONG_PTR)Next >> MM_PAGE_SHIFT;
        }

        Table = (PHARDWARE_PTE)((ULONG_PTR)Entry->PageFrameNumber << MM_PAGE_SHIFT);
    }

    return &Table[(VirtualAddress >> MM_PAGE_SHIFT) & AMD64_TABLE_MASK];
}

static
BOOLEAN
Amd64MapPages(
    _In_ ULONG64 VirtualAddress,
    _In_ ULONG64 PhysicalAddress,
    _In_ PFN_NUMBER Pages)
{
    PHARDWARE_PTE Pte;

    for (; Pages; Pages--, VirtualAddress += MM_PAGE_SIZE, PhysicalAddress += MM_PAGE_SIZE)
    {
        Pte = Amd64GetPte(VirtualAddress);
        if (!Pte)
            return FALSE;

        Pte->Valid = 1;
        Pte->Write = 1;
        Pte->PageFrameNumber = PhysicalAddress >> MM_PAGE_SHIFT;
    }

    return TRUE;
}

/* The loader needs to write each image while binding it. Seal both aliases
 * once those writes are complete and before entering the kernel. */
static
BOOLEAN
Amd64ProtectBootImages(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    PLIST_ENTRY Head = &LoaderBlock->LoadOrderListHead;
    PLIST_ENTRY Link;

    for (Link = VaToPa(Head->Flink); Link != Head; Link = VaToPa(Link->Flink))
    {
        PKLDR_DATA_TABLE_ENTRY Entry = CONTAINING_RECORD(Link, KLDR_DATA_TABLE_ENTRY, InLoadOrderLinks);
        ULONG64 VirtualBase = (ULONG_PTR)Entry->DllBase;
        ULONG64 PhysicalBase = (ULONG_PTR)VaToPa(Entry->DllBase);
        PIMAGE_NT_HEADERS Headers = RtlImageNtHeader((PVOID)(ULONG_PTR)PhysicalBase);
        ULONG64 Page;

        if (!Headers || !Entry->SizeOfImage ||
            (VirtualBase & MM_PAGE_MASK) || (PhysicalBase & MM_PAGE_MASK))
            return FALSE;

        for (Page = 0; Page < Entry->SizeOfImage; Page += MM_PAGE_SIZE)
        {
            PIMAGE_SECTION_HEADER Section = IMAGE_FIRST_SECTION(Headers);
            ULONG Index, Flags = 0;
            PHARDWARE_PTE Identity, Kernel;

            for (Index = 0; Index < Headers->FileHeader.NumberOfSections; Index++, Section++)
            {
                ULONG64 Start = Section->VirtualAddress;
                ULONG Size = max(Section->Misc.VirtualSize, Section->SizeOfRawData);

                if (Size && Start < Page + MM_PAGE_SIZE && Start + Size > Page)
                    Flags |= LntFinalImageSectionCharacteristics(Section, MM_PAGE_SIZE);
            }

            if ((Flags & (IMAGE_SCN_MEM_WRITE | IMAGE_SCN_MEM_EXECUTE)) ==
                (IMAGE_SCN_MEM_WRITE | IMAGE_SCN_MEM_EXECUTE))
            {
                OslTrace("W^X: boot image at %p has a writable executable page at RVA 0x%lx",
                         Entry->DllBase, (ULONG)Page);
                return FALSE;
            }

            Identity = Amd64GetPte(PhysicalBase + Page);
            Kernel = Amd64GetPte(VirtualBase + Page);
            if (!Identity || !Kernel || !Identity->Valid || !Kernel->Valid ||
                Identity->PageFrameNumber != (PhysicalBase + Page) >> MM_PAGE_SHIFT ||
                Kernel->PageFrameNumber != Identity->PageFrameNumber)
                return FALSE;

            Identity->Write = Kernel->Write = !!(Flags & IMAGE_SCN_MEM_WRITE);
            /* Only the kernel mapping is used to execute the loaded image. */
            Identity->NoExecute = 1;
            Kernel->NoExecute = !(Flags & IMAGE_SCN_MEM_EXECUTE);
        }
    }

    return TRUE;
}

BOOLEAN
MempSetupPaging(
    _In_ PFN_NUMBER StartPage,
    _In_ PFN_NUMBER NumberOfPages,
    _In_ BOOLEAN KernelMapping)
{
    ULONG64 Address = (ULONG64)StartPage << MM_PAGE_SHIFT;

    if (!Amd64MapPages(Address, Address, NumberOfPages))
        return FALSE;

    return !KernelMapping || Amd64MapPages(KSEG0_BASE + Address, Address, NumberOfPages);
}

VOID
MempDump(VOID)
{
}

VOID
OslArchAddConfiguration(
    _In_ PCONFIGURATION_COMPONENT_DATA System)
{
    UNREFERENCED_PARAMETER(System);
}

TYPE_OF_MEMORY
OslArchDescriptorType(
    _In_ PFN_NUMBER Page,
    _In_ TYPE_OF_MEMORY Type)
{
    UNREFERENCED_PARAMETER(Page);
    return Type;
}

BOOLEAN
OslArchMapFirmwareRuntime(
    _In_ ULONGLONG PhysicalStart,
    _In_ ULONGLONG PageCount,
    _In_ BOOLEAN Device,
    _In_ BOOLEAN Executable,
    _Out_ PULONGLONG VirtualStart)
{
    ULONG64 VirtualAddress = KSEG0_BASE + PhysicalStart;
    PHARDWARE_PTE Pte;

    UNREFERENCED_PARAMETER(Executable);

    *VirtualStart = VirtualAddress;
    for (; PageCount; PageCount--, VirtualAddress += MM_PAGE_SIZE, PhysicalStart += MM_PAGE_SIZE)
    {
        Pte = Amd64GetPte(VirtualAddress);
        if (!Pte)
            return FALSE;

        Pte->Valid = 1;
        Pte->Write = 1;
        Pte->CacheDisable = Device;
        Pte->WriteThrough = Device;
        Pte->PageFrameNumber = PhysicalStart >> MM_PAGE_SHIFT;
    }

    return TRUE;
}

static
BOOLEAN
Amd64MapSpecialPages(
    _In_ PVOID SharedData)
{
    PVOID ImageBase;
    SIZE_T ImageSize;
    int Info[4];

    if (!Amd64MapPages(KI_USER_SHARED_DATA, (ULONG_PTR)SharedData, 1) ||
        !Amd64GetPte(MM_HAL_VA_START) ||
        !Amd64GetPte(MM_HAL_VA_START + AMD64_LARGE_PAGE))
    {
        return FALSE;
    }

    __cpuid(Info, 1);
    if ((Info[3] & AMD64_APIC_FEATURE) &&
        !Amd64MapPages(APIC_BASE, __readmsr(AMD64_APIC_MSR) & ~(ULONG64)MM_PAGE_MASK, 1))
    {
        return FALSE;
    }

    return !FwGetLoaderImage(&ImageBase, &ImageSize) ||
           MempSetupPaging((PFN_NUMBER)((ULONG_PTR)ImageBase >> MM_PAGE_SHIFT),
                           MM_SIZE_TO_PAGES(ImageSize),
                           FALSE);
}

VOID
WinLdrSetupMachineDependent(
    _Inout_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    SIZE_T TableSize = AMD64_GDT_ENTRIES * sizeof(KGDTENTRY64) +
                       AMD64_IDT_ENTRIES * sizeof(KIDTENTRY64);
    PVOID SharedData;

    LoaderBlock->u.I386.CommonDataArea = (PVOID)DbgPrint;
    LoaderBlock->u.I386.MachineType = MACHINE_TYPE_ISA;

    MmAllocateMemoryAtAddress(MM_PAGE_SIZE, NULL, LoaderFirmwarePermanent);

    Amd64Pml4 = MmAllocateMemoryWithType(MM_PAGE_SIZE, LoaderMemoryData);
    Amd64Tss = MmAllocateMemoryWithType(sizeof(KTSS64), LoaderMemoryData);
    Amd64Gdt = MmAllocateMemoryWithType(TableSize, LoaderMemoryData);
    SharedData = MmAllocateMemoryWithType(MM_PAGE_SIZE, LoaderStartupPcrPage);
    if (!Amd64Pml4 || !Amd64Tss || !Amd64Gdt || !SharedData)
        return;

    RtlZeroMemory(Amd64Pml4, MM_PAGE_SIZE);
    RtlZeroMemory(Amd64Tss, sizeof(KTSS64));
    RtlZeroMemory(Amd64Gdt, TableSize);
    RtlZeroMemory(SharedData, MM_PAGE_SIZE);

    Amd64Pml4[(PXE_BASE >> AMD64_PML4_SHIFT) & AMD64_TABLE_MASK].Valid = 1;
    Amd64Pml4[(PXE_BASE >> AMD64_PML4_SHIFT) & AMD64_TABLE_MASK].Write = 1;
    Amd64Pml4[(PXE_BASE >> AMD64_PML4_SHIFT) & AMD64_TABLE_MASK].PageFrameNumber =
        (ULONG_PTR)Amd64Pml4 >> MM_PAGE_SHIFT;

    Amd64Ready = Amd64MapSpecialPages(SharedData);
}

static
VOID
Amd64SetSegment(
    _In_ USHORT Selector,
    _In_ ULONG64 Descriptor)
{
    *(PULONG64)(Amd64Gdt + Selector) = Descriptor;
}

VOID
WinLdrSetProcessorContext(
    _In_ USHORT OperatingSystemVersion)
{
    PKGDTENTRY64 TssEntry = (PKGDTENTRY64)(Amd64Gdt + KGDT64_SYS_TSS);
    ULONG64 TssBase = (ULONG64)PaToVa(Amd64Tss);
    KDESCRIPTOR Gdtr, Idtr;

    UNREFERENCED_PARAMETER(OperatingSystemVersion);

    Amd64SetSegment(KGDT64_R0_CODE, AMD64_KERNEL_CODE);
    Amd64SetSegment(KGDT64_R0_DATA, AMD64_KERNEL_DATA);
    Amd64SetSegment(KGDT64_R3_CMCODE, AMD64_USER_CODE32);
    Amd64SetSegment(KGDT64_R3_DATA, AMD64_USER_DATA);
    Amd64SetSegment(KGDT64_R3_CODE, AMD64_USER_CODE);
    Amd64SetSegment(KGDT64_R3_CMTEB, AMD64_USER_TEB32);

    TssEntry->LimitLow = sizeof(KTSS64) - 1;
    TssEntry->BaseLow = (USHORT)TssBase;
    TssEntry->Bits.BaseMiddle = (UCHAR)(TssBase >> 16);
    TssEntry->Bits.Type = I386_TSS;
    TssEntry->Bits.Present = 1;
    TssEntry->Bits.BaseHigh = (UCHAR)(TssBase >> 24);
    TssEntry->BaseUpper = (ULONG)(TssBase >> 32);

    Gdtr.Limit = AMD64_GDT_ENTRIES * sizeof(KGDTENTRY64) - 1;
    Gdtr.Base = PaToVa(Amd64Gdt);
    Idtr.Limit = AMD64_IDT_ENTRIES * sizeof(KIDTENTRY64) - 1;
    Idtr.Base = PaToVa(Amd64Gdt + AMD64_GDT_ENTRIES * sizeof(KGDTENTRY64));

    _disable();
    __writeeflags(0);
    __writemsr(MSR_EFER, __readmsr(MSR_EFER) | MSR_NXE);
    __writecr3((ULONG64)Amd64Pml4);
    Amd64LoadDescriptorTables(&Gdtr.Limit, &Idtr.Limit);
}

VOID
OslArchInitialize(VOID)
{
    FwLateDebugPutChar = Amd64LateDebugPutChar;
}

VOID
OslArchPlaceRamdisk(VOID)
{
}

PRSDP
OslArchPlaceAcpiTables(
    _In_opt_ PRSDP Rsdp)
{
    return Rsdp;
}

VOID
OslArchSwitchStack(VOID)
{
    _changestack();
}

VOID
OslArchReserveFirmwareMemory(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    UNREFERENCED_PARAMETER(LoaderBlock);
}

static
VOID
Amd64SaveFirmwareIdentity(VOID)
{
    PHARDWARE_PTE Pml4 = (PHARDWARE_PTE)(ULONG_PTR)(__readcr3() & 0x000FFFFFFFFFF000ULL);

    RtlCopyMemory(Amd64FirmwareLow, Pml4, sizeof(Amd64FirmwareLow));
}

static
VOID
Amd64UseFirmwareIdentity(
    _In_ BOOLEAN Enable)
{
    ULONG64 Cr4;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Amd64FirmwareLow); i++)
    {
        if (!Enable)
        {
            Amd64Pml4[i] = Amd64LoaderLow[i];
        }
        else
        {
            Amd64LoaderLow[i] = Amd64Pml4[i];
            if (Amd64FirmwareLow[i].Valid)
                Amd64Pml4[i] = Amd64FirmwareLow[i];
        }
    }

    Cr4 = __readcr4();
    __writecr4(Cr4 & ~(ULONG64)CR4_PGE);
    __writecr4(Cr4);
    __writecr3(__readcr3());
}

#define AMD64_HANDOFF_MARKS         4
#define AMD64_HANDOFF_MARK_ROWS     24
#define AMD64_HANDOFF_MARK_COLUMNS  160

static
VOID
Amd64HandoffMark(
    _In_ ULONG64 FrameBuffer,
    _In_ ULONG Pitch,
    _In_ ULONG Width,
    _In_ ULONG Height,
    _In_ ULONG Mark)
{
    static const ULONG Colours[AMD64_HANDOFF_MARKS] =
        { 0x00FF0000, 0x0000FF00, 0x000000FF, 0x00FFFF00 };
    volatile ULONG* Pixels = (volatile ULONG*)(ULONG_PTR)FrameBuffer;
    ULONG Row, Col, Left, Top;

    if (FrameBuffer == 0 || Mark >= AMD64_HANDOFF_MARKS)
        return;

    Left = Width - AMD64_HANDOFF_MARK_COLUMNS;
    Top = Height - (AMD64_HANDOFF_MARKS - Mark) * AMD64_HANDOFF_MARK_ROWS;

    for (Row = 0; Row < AMD64_HANDOFF_MARK_ROWS; Row++)
    {
        for (Col = 0; Col < AMD64_HANDOFF_MARK_COLUMNS; Col++)
            Pixels[(Top + Row) * Pitch + Left + Col] = Colours[Mark];
    }
}

BOOLEAN
OslArchPrepareHandoff(
    _Inout_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    PLOADER_PARAMETER_EXTENSION Extension = VaToPa(LoaderBlock->Extension);
    ULONG64 FbPhysical = 0, FbVirtual = 0;
    ULONG FbPitch = 0, FbWidth = 0, FbHeight = 0;

    WinLdrSetupMachineDependent(LoaderBlock);
    OslTrace("OS loader: machine-dependent state built, amd64 %s",
             Amd64Ready ? "ready" : "NOT ready");

    if (!Amd64Ready || !WinLdrSetupMemoryLayout(LoaderBlock) || !Amd64ProtectBootImages(LoaderBlock))
    {
        OslTrace("OS loader: the kernel memory layout could not be built");
        return FALSE;
    }

    OslTrace("OS loader: kernel memory layout built, its pml4 at %p, firmware cr3 still %p",
             Amd64Pml4, (PVOID)__readcr3());

    /* A screen debug boot loses every log at this point, so the steps left are marked on the framebuffer, which the kernel goes on doing through the view made here */
    if (FwDebugScreen &&
        Extension != NULL &&
        Extension->GopFramebuffer.FrameBufferBase.QuadPart != 0 &&
        Extension->GopFramebuffer.PixelFormat == 32 &&
        Extension->GopFramebuffer.PixelsPerScanLine >= Extension->GopFramebuffer.HorizontalResolution &&
        Extension->GopFramebuffer.HorizontalResolution >= AMD64_HANDOFF_MARK_COLUMNS &&
        Extension->GopFramebuffer.VerticalResolution >= AMD64_HANDOFF_MARKS * AMD64_HANDOFF_MARK_ROWS &&
        (ULONG64)Extension->GopFramebuffer.PixelsPerScanLine * Extension->GopFramebuffer.VerticalResolution *
        sizeof(ULONG) <= Extension->GopFramebuffer.FrameBufferSize &&
        OslArchMapFirmwareRuntime(Extension->GopFramebuffer.FrameBufferBase.QuadPart,
                                  (Extension->GopFramebuffer.FrameBufferSize + MM_PAGE_SIZE - 1) / MM_PAGE_SIZE,
                                  TRUE,
                                  FALSE,
                                  &FbVirtual))
    {
        FbPhysical = Extension->GopFramebuffer.FrameBufferBase.QuadPart;
        FbPitch = Extension->GopFramebuffer.PixelsPerScanLine;
        FbWidth = Extension->GopFramebuffer.HorizontalResolution;
        FbHeight = Extension->GopFramebuffer.VerticalResolution;
    }
    else
    {
        FbVirtual = 0;
    }

    OslTrace("OS loader: leaving the firmware boot services");
    Amd64HandoffMark(FbPhysical, FbPitch, FbWidth, FbHeight, 0);
    FwExitBootServices();
    Amd64HandoffMark(FbPhysical, FbPitch, FbWidth, FbHeight, 1);
    OslTrace("OS loader: firmware boot services exited");

    Amd64SaveFirmwareIdentity();
    WinLdrSetProcessorContext(OSL_NT_VERSION);
    Amd64HandoffMark(FbVirtual, FbPitch, FbWidth, FbHeight, 2);
    OslTrace("OS loader: processor context set, cr3 %p cr4 %p",
             (PVOID)__readcr3(), (PVOID)__readcr4());

    Amd64UseFirmwareIdentity(TRUE);
    FwSetVirtualAddressMap();
    Amd64UseFirmwareIdentity(FALSE);
    Amd64HandoffMark(FbVirtual, FbPitch, FbWidth, FbHeight, 3);
    OslTrace("OS loader: firmware runtime moved to its virtual addresses");
    return TRUE;
}

DECLSPEC_NORETURN
VOID
OslArchStartKernel(
    _In_ PVOID EntryPoint,
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    ((PAMD64_KERNEL_ENTRY)EntryPoint)(LoaderBlock);

    for (;;)
        ;
}

static
PULONG64
Amd64HiberTablePage(VOID)
{
    ULONG64 Frame;
    PULONG64 Table;

    if (!OslHiberAllocatePage(&Frame))
        return NULL;

    Table = (PULONG64)(ULONG_PTR)(Frame << PAGE_SHIFT);
    RtlZeroMemory(Table, PAGE_SIZE);
    return Table;
}

BOOLEAN
OslArchPrepareResume(
    _In_ PLNT_HIBER_HEADER Header,
    _In_ ULONG64 HighestPage)
{
    ULONG64 Gigabytes = (HighestPage + AMD64_PAGES_PER_GB - 1) / AMD64_PAGES_PER_GB;
    SIZE_T CodeSize = (SIZE_T)(OslHiberTrampolineEnd - OslHiberTrampoline);
    PAMD64_HIBER_JUMP Jump;
    PULONG64 Pml4, Pdpt = NULL, Pd;
    ULONG64 Frame;
    PUCHAR Page;
    ULONG64 i, j;

    if (Gigabytes == 0 || Gigabytes > 512 * 512 || CodeSize > PAGE_SIZE - AMD64_HIBER_CODE - AMD64_HIBER_STACK)
        return FALSE;

    if (!OslHiberAllocatePage(&Frame) || Frame >= (0x100000000ULL >> PAGE_SHIFT))
        return FALSE;
    Page = (PUCHAR)(ULONG_PTR)(Frame << PAGE_SHIFT);

    Pml4 = Amd64HiberTablePage();
    if (!Pml4)
        return FALSE;

    for (i = 0; i < Gigabytes; i++)
    {
        if ((i % 512) == 0)
        {
            Pdpt = Amd64HiberTablePage();
            if (!Pdpt)
                return FALSE;
            Pml4[i / 512] = (ULONG_PTR)Pdpt | AMD64_PTE_TABLE;
        }

        Pd = Amd64HiberTablePage();
        if (!Pd)
            return FALSE;
        Pdpt[i % 512] = (ULONG_PTR)Pd | AMD64_PTE_TABLE;
        for (j = 0; j < 512; j++)
            Pd[j] = ((i * 512 + j) * AMD64_LARGE_PAGE) | AMD64_PDE_LARGE;
    }

    RtlZeroMemory(Page, PAGE_SIZE);
    RtlCopyMemory(Page + AMD64_HIBER_CODE, OslHiberTrampoline, CodeSize);

    Jump = (PAMD64_HIBER_JUMP)Page;
    Jump->Cr3 = (ULONG_PTR)Pml4;
    Jump->StubBase = Header->LowStubPhysical;
    Jump->StubEntry = Header->LowStubPhysical + Header->LowStubProt32Offset;
    Jump->StubGdtLimit = (USHORT)Header->LowStubGdtLimit;
    Jump->StubGdtBase = Header->LowStubPhysical + Header->LowStubGdtOffset;
    Amd64HiberJump = Jump;
    return TRUE;
}

DECLSPEC_NORETURN
VOID
OslArchResume(
    _In_ ULONG64 Operations)
{
    Amd64HiberJump->Operations = Operations;
    ((PAMD64_HIBER_TRAMPOLINE)((PUCHAR)Amd64HiberJump + AMD64_HIBER_CODE))(Amd64HiberJump);

    for (;;)
        ;
}
