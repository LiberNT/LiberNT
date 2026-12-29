/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 boot processor entry and loader state validation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#include <ntstrsafe.h>
#include <ioaccess.h>
#include <ndk/ldrtypes.h>
#include <ndk/halfuncs.h>
#include <ndk/rtlfuncs.h>
#include <loongarch64/uart.h>
#include <mm/arch/loongarch64/bootmap.h>

BOOLEAN KiInitializeBootClock(VOID);
BOOLEAN KiTestUserMappings(PLOADER_PARAMETER_BLOCK Block);

C_ASSERT(FIELD_OFFSET(KUSER_SHARED_DATA, SystemTime) == 0x14);
C_ASSERT(FIELD_OFFSET(KUSER_SHARED_DATA, TimeZoneBias) == 0x20);
C_ASSERT(FIELD_OFFSET(KUSER_SHARED_DATA, NtSystemRoot) == 0x30);
C_ASSERT(FIELD_OFFSET(KUSER_SHARED_DATA, NtBuildNumber) == 0x260);
C_ASSERT(FIELD_OFFSET(KUSER_SHARED_DATA, NativeProcessorArchitecture) == 0x26a);
C_ASSERT(FIELD_OFFSET(KUSER_SHARED_DATA, NtMajorVersion) == 0x26c);
C_ASSERT(FIELD_OFFSET(KUSER_SHARED_DATA, NtMinorVersion) == 0x270);
C_ASSERT(FIELD_OFFSET(KUSER_SHARED_DATA, QpcFrequency) == 0x300);
C_ASSERT(FIELD_OFFSET(KUSER_SHARED_DATA, ActiveProcessorCount) == 0x3c0);

extern const UCHAR __ImageBase;
static const UCHAR *volatile KiImageBase = &__ImageBase;
static PUCHAR KiConsole;

static NTSTATUS
KiInitializeSystemRoot(PKUSER_SHARED_DATA Data, PCSTR BootPath)
{
    UNICODE_STRING Root = {0, sizeof(Data->NtSystemRoot) - sizeof(WCHAR), Data->NtSystemRoot};
    UNICODE_STRING Path;
    ANSI_STRING Ansi;
    NTSTATUS Status;

    ASSERT(BootPath != NULL);
    ASSERT(!Data->NtSystemRoot[0]);
    Status = RtlAppendUnicodeToString(&Root, L"C:");
    ASSERT(NT_SUCCESS(Status));
    RtlInitAnsiString(&Ansi, BootPath);
    while (Ansi.Length && Ansi.Buffer[Ansi.Length - 1] == '\\')
        --Ansi.Length;
    Path.Buffer = Root.Buffer + Root.Length / sizeof(WCHAR);
    Path.Length = 0;
    Path.MaximumLength = Root.MaximumLength - Root.Length;
    Status = RtlAnsiStringToUnicodeString(&Path, &Ansi, FALSE);
    if (NT_SUCCESS(Status))
        Root.Length += Path.Length;
    ASSERT(Root.Length < sizeof(Data->NtSystemRoot));
    Data->NtSystemRoot[Root.Length / sizeof(WCHAR)] = UNICODE_NULL;
    return Status;
}

static BOOLEAN
KiInitializeSharedData(PLOADER_PARAMETER_BLOCK Block, LARGE_INTEGER Time, LARGE_INTEGER Frequency)
{
    PKUSER_SHARED_DATA Data = MmWriteableSharedUserData;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(KeGetCurrentProcessorNumber() == 0);
    ASSERT(Data != NULL);
    ASSERT(Data != MiLaBootSharedData);
    ASSERT(Frequency.QuadPart > 0);
    ASSERT(Time.QuadPart > 0);
    ASSERT(Data->NumberOfPhysicalPages != 0);
    Data->NtBuildNumber = VER_PRODUCTBUILD;
    Data->NtMajorVersion = VER_PRODUCTMAJORVERSION;
    Data->NtMinorVersion = VER_PRODUCTMINORVERSION;
    Data->NativeProcessorArchitecture = PROCESSOR_ARCHITECTURE_UNKNOWN;
    Data->QpcFrequency = Frequency.QuadPart;
    Data->ActiveProcessorCount = 1;
    if (!NT_SUCCESS(KiInitializeSystemRoot(Data, Block->NtBootPathName)))
        return FALSE;
    KiSetBootTime(Time);
    ASSERT(MiLaBootSharedData->QpcFrequency == (ULONG64)Frequency.QuadPart);
    ASSERT(MiLaBootSharedData->SystemTime.LowPart == Time.LowPart);
    ASSERT(MiLaBootSharedData->SystemTime.High1Time == Time.HighPart);
    ASSERT(MiLaBootSharedData->SystemTime.High2Time == Time.HighPart);
    return TRUE;
}

static VOID
KiPrint(PCSTR Text)
{
    while (*Text)
        La64SerialWrite(KiConsole, *Text++);
}

static VOID
KiPrintHex(ULONG64 Value)
{
    LONG Shift;

    KiPrint("0x");
    for (Shift = 60; Shift >= 0; Shift -= 4)
        La64SerialWrite(KiConsole, "0123456789ABCDEF"[(Value >> Shift) & 15]);
}

static DECLSPEC_NORETURN VOID
KiHaltProcessor(VOID)
{
    for (;;)
        __asm__ volatile ("idle 0" ::: "memory");
}

VOID
NTAPI
RtlAssert(PVOID FailedAssertion, PVOID FileName, ULONG LineNumber, PSTR Message)
{
    DbgPrint("LA64 ERROR assertion %s at %s line %lu %s\r\n",
             (PCSTR)FailedAssertion,
             (PCSTR)FileName,
             LineNumber,
             Message ? Message : "");
    KiHaltProcessor();
}

static ULONG
KiVPrint(PCSTR Format, va_list Args)
{
    CHAR Buffer[512];
    NTSTATUS Status;

    ASSERT(Format != NULL);
    Status = RtlStringCbVPrintfA(Buffer, sizeof(Buffer), Format, Args);
    if (NT_SUCCESS(Status) || Status == STATUS_BUFFER_OVERFLOW)
        KiPrint(Buffer);
    return Status;
}

ULONG
__cdecl
DbgPrint(PCSTR Format, ...)
{
    va_list Args;
    ULONG Status;

    va_start(Args, Format);
    Status = KiVPrint(Format, Args);
    va_end(Args);
    return Status;
}

ULONG
__cdecl
DbgPrintEx(ULONG ComponentId, ULONG Level, PCSTR Format, ...)
{
    va_list Args;
    ULONG Status;
    ULONG Mask = Level < 32 ? 1UL << Level : Level;

    UNREFERENCED_PARAMETER(ComponentId);
    if (!(Mask & 1))
        return STATUS_SUCCESS;
    va_start(Args, Format);
    Status = KiVPrint(Format, Args);
    va_end(Args);
    return Status;
}

static BOOLEAN
KiCheckLoaderMemory(PLOADER_PARAMETER_BLOCK Block, PKLDR_DATA_TABLE_ENTRY Kernel)
{
    PLIST_ENTRY Head = &Block->MemoryDescriptorListHead;
    PLIST_ENTRY Link;
    PFN_NUMBER End = 0, Free = 0;
    ULONG Count = 0;
    BOOLEAN HaveStack = FALSE, HaveImage = FALSE, HaveBlock = FALSE;
    BOOLEAN HaveHive = FALSE, HaveNls = FALSE;
    PNLS_DATA_BLOCK Data = Block->NlsData;

    if (!Data || !Block->RegistryBase || !Block->RegistryLength)
        return FALSE;

    for (Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        PMEMORY_ALLOCATION_DESCRIPTOR Region;
        ULONG_PTR Base, Limit;

        if (!Link || !Link->Flink || Link->Flink->Blink != Link)
            return FALSE;

        Region = CONTAINING_RECORD(Link, MEMORY_ALLOCATION_DESCRIPTOR, ListEntry);
        if (!Region->PageCount || Region->BasePage < End ||
            Region->BasePage > (MAXULONG_PTR >> PAGE_SHIFT) ||
            Region->PageCount > (MAXULONG_PTR >> PAGE_SHIFT) - Region->BasePage)
        {
            return FALSE;
        }

        End = Region->BasePage + Region->PageCount;
        if (End >= MI_LA_PAGE_LIMIT)
            return FALSE;
        Base = MI_LA_KERNEL_BASE | (Region->BasePage << PAGE_SHIFT);
        Limit = MI_LA_KERNEL_BASE | (End << PAGE_SHIFT);
        ++Count;
        switch (Region->MemoryType)
        {
            case LoaderFree:
                Free += Region->PageCount;
                break;
            case LoaderStartupKernelStack:
                HaveStack |= Block->KernelStack <= Limit &&
                             Block->KernelStack - Block->KernelStackSize >= Base;
                break;
            case LoaderSystemCode:
                HaveImage |= (ULONG_PTR)Kernel->DllBase >= Base && (ULONG_PTR)Kernel->DllBase < Limit &&
                             Kernel->SizeOfImage <= Limit - (ULONG_PTR)Kernel->DllBase;
                break;
            case LoaderRegistryData:
                HaveHive |= (ULONG_PTR)Block->RegistryBase >= Base && (ULONG_PTR)Block->RegistryBase < Limit &&
                            Block->RegistryLength <= Limit - (ULONG_PTR)Block->RegistryBase;
                break;
            case LoaderNlsData:
                HaveNls |= (ULONG_PTR)Data->AnsiCodePageData >= Base && (ULONG_PTR)Data->AnsiCodePageData < Limit &&
                           (ULONG_PTR)Data->OemCodePageData >= Base && (ULONG_PTR)Data->OemCodePageData < Limit &&
                           (ULONG_PTR)Data->UnicodeCodePageData >= Base && (ULONG_PTR)Data->UnicodeCodePageData < Limit;
                break;
            case LoaderSystemBlock:
                HaveBlock |= (ULONG_PTR)Block >= Base && (ULONG_PTR)Block < Limit &&
                             sizeof(*Block) <= Limit - (ULONG_PTR)Block;
                break;
            default:
                break;
        }
    }

    if (!HaveStack || !HaveImage || !HaveBlock || !HaveHive || !HaveNls || !Free)
        return FALSE;

    KiPrint("LA64 kernel memory descriptors=");
    KiPrintHex(Count);
    KiPrint(" free pages=");
    KiPrintHex(Free);
    KiPrint("\r\n");
    return TRUE;
}

static BOOLEAN
KiCheckFrameBuffer(const LOADER_PARAMETER_FRAMEBUFFER *Display)
{
    ULONG_PTR Base = Display->FrameBufferBase.QuadPart;
    ULONG Mask = Display->RedMask | Display->GreenMask | Display->BlueMask;
    PULONG Pixel;
    ULONG Saved, Readback, Restored;

    if (!Mask || (Base & (sizeof(ULONG) - 1)) || Base > MAXULONG_PTR - Display->FrameBufferSize)
        return FALSE;

    if (Base >= (1ULL << (MI_LA_VA_BITS - 1)) ||
        Display->FrameBufferSize > (1ULL << (MI_LA_VA_BITS - 1)) - Base)
        return FALSE;

    Pixel = (PULONG)(MI_LA_KERNEL_BASE | Base) + (SIZE_T)(Display->VerticalResolution - 1) * Display->PixelsPerScanLine +
            Display->HorizontalResolution - 1;
    Saved = READ_REGISTER_ULONG(Pixel);
    WRITE_REGISTER_ULONG(Pixel, Saved ^ Mask);
    Readback = READ_REGISTER_ULONG(Pixel);
    WRITE_REGISTER_ULONG(Pixel, Saved);
    Restored = READ_REGISTER_ULONG(Pixel);
    return Readback == (Saved ^ Mask) && Saved == Restored;
}

static VOID
KiInitializeNls(PLOADER_PARAMETER_BLOCK Block)
{
    NLSTABLEINFO Tables;
    USHORT Ansi, Oem;
    PNLS_DATA_BLOCK Data = Block->NlsData;
    WCHAR Upper;

    ASSERT(Data != NULL);
    ASSERT(Data->AnsiCodePageData != NULL);
    ASSERT(Data->OemCodePageData != NULL);
    ASSERT(Data->UnicodeCodePageData != NULL);
    RtlInitNlsTables(Data->AnsiCodePageData,
                     Data->OemCodePageData,
                     Data->UnicodeCodePageData,
                     &Tables);
    RtlResetRtlTranslations(&Tables);
    RtlGetDefaultCodePage(&Ansi, &Oem);
    ASSERT(Ansi == Tables.AnsiTableInfo.CodePage);
    ASSERT(Oem == Tables.OemTableInfo.CodePage);
    Upper = RtlUpcaseUnicodeChar(L'\x00E9');
    DbgPrint("LA64 SYSTEM bytes=0x%016I64X ANSI=0x%016I64X OEM=0x%016I64X uppercase=0x%016I64X\r\n",
             (ULONG64)Block->RegistryLength,
             (ULONG64)Ansi,
             (ULONG64)Oem,
             (ULONG64)Upper);
}

__attribute__((used, noreturn))
VOID
KiContinueStartup(PLOADER_PARAMETER_BLOCK Block, ULONG64 Top, LONGLONG Hertz)
{
    TIME_FIELDS Rtc;
    LARGE_INTEGER Time, Frequency;
    ULONG64 Stack, Guard;

    __asm__ volatile ("move %0, $sp" : "=r"(Stack));
    Guard = Top - Block->KernelStackSize - PAGE_SIZE;
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Top != Block->KernelStack);
    ASSERT(!(Stack & 15));
    ASSERT(Stack >= Guard + PAGE_SIZE);
    ASSERT(Stack < Top);
    DbgPrint("LA64 kernel stack guard=0x%016I64X top=0x%016I64X sp=0x%016I64X\r\n",
             Guard,
             Top,
             Stack);
    Frequency.QuadPart = Hertz;
    if (!HalQueryRealTimeClock(&Rtc) || !RtlTimeFieldsToTime(&Rtc, &Time))
    {
        KiPrint("LA64 ERROR runtime clock\r\n");
        KiHaltProcessor();
    }

    DbgPrint("LA64 EFI GetTime=0x%016I64X system time=0x%016I64X weekday=0x%016I64X\r\n",
             Block->FirmwareInformation.u.EfiInformation.VirtualEfiRuntimeServices->GetTime,
             Time.QuadPart,
             (ULONG64)Rtc.Weekday);
    KiPrint("LA64 runtime clock ready\r\n");
    if (!KiInitializeSharedData(Block, Time, Frequency))
    {
        KiPrint("LA64 ERROR system root\r\n");
        KiHaltProcessor();
    }
    if (!KiTestUserMappings(Block))
    {
        KiPrint("LA64 ERROR user mappings\r\n");
        KiHaltProcessor();
    }

    KiPrint("LA64 user mappings released\r\n");
    KiHaltProcessor();
}

__attribute__((naked, noreturn))
static VOID
KiSwitchBootStack(PLOADER_PARAMETER_BLOCK Block, ULONG64 Top, LONGLONG Hertz)
{
    __asm__ volatile ("move $sp, $a1\n\t"
                      "move $fp, $zero\n\t"
                      "move $ra, $zero\n\t"
                      "b KiContinueStartup");
}

DECLSPEC_NORETURN
VOID
NTAPI
KiSystemStartup(PLOADER_PARAMETER_BLOCK Block)
{
    PKLDR_DATA_TABLE_ENTRY Kernel, Hal;
    LARGE_INTEGER Frequency, Counter, Next;
    PLOADER_PARAMETER_FRAMEBUFFER Display;
    ULONG_PTR Stack, Mode;
    ULONG64 StackTop;

    if (!Block || Block->Size != sizeof(*Block) || !Block->Extension ||
        Block->Extension->Size != sizeof(*Block->Extension))
    {
        KiHaltProcessor();
    }

    if (Block->Extension->HeadlessLoaderBlock && Block->Extension->HeadlessLoaderBlock->IsMMIODevice)
        KiConsole = Block->Extension->HeadlessLoaderBlock->PortAddress;

    if (!KiInitializeBootProcessor(0))
    {
        KiPrint("LA64 ERROR boot processor state\r\n");
        KiHaltProcessor();
    }

    __asm__ volatile ("move %0, $sp" : "=r"(Stack));
    __asm__ volatile ("csrrd %0, 0x0" : "=r"(Mode));
    ASSERT(!(Mode & 7));
    ASSERT((ULONG_PTR)Block >= MI_LA_KERNEL_BASE);
    ASSERT((ULONG_PTR)KiImageBase >= MI_LA_KERNEL_BASE);
    ASSERT(!(Stack & 15));
    ASSERT(Block->KernelStackSize != 0);
    ASSERT(Block->KernelStack >= Block->KernelStackSize);
    ASSERT(Stack <= Block->KernelStack);
    ASSERT(Stack >= Block->KernelStack - Block->KernelStackSize);
    ASSERT(Block->FirmwareInformation.FirmwareTypeEfi);
    ASSERT(Block->ConfigurationRoot != NULL);
    ASSERT(!IsListEmpty(&Block->LoadOrderListHead));
    Kernel = CONTAINING_RECORD(Block->LoadOrderListHead.Flink, KLDR_DATA_TABLE_ENTRY, InLoadOrderLinks);
    if (Kernel->DllBase != KiImageBase || KiImageBase != &__ImageBase ||
        Kernel->EntryPoint != (PVOID)KiSystemStartup)
    {
        KiPrint("LA64 ERROR kernel relocation\r\n");
        KiHaltProcessor();
    }

    KiPrint("LA64 KiSystemStartup base=");
    KiPrintHex((ULONG_PTR)KiImageBase);
    KiPrint(" stack=");
    KiPrintHex(Block->KernelStack);
    KiPrint("\r\n");
    KiPrint("LA64 processor block pcr=");
    KiPrintHex((ULONG_PTR)KeGetPcr());
    KiPrint(" save0=");
    KiPrintHex(KiQueryProcessorBlock());
    KiPrint(" self=");
    KiPrintHex((ULONG_PTR)KeGetPcr()->Self);
    KiPrint(" prcb=");
    KiPrintHex((ULONG_PTR)KeGetCurrentPrcb());
    KiPrint(" cpu=");
    KiPrintHex(KeGetCurrentProcessorNumber());
    KiPrint(" irql=");
    KiPrintHex(KeGetCurrentIrql());
    KiPrint("\r\n");
    if (!KiCheckLoaderMemory(Block, Kernel))
    {
        KiPrint("LA64 ERROR kernel memory map\r\n");
        KiHaltProcessor();
    }

    if (!HalInitSystem(0, Block))
    {
        KiPrint("LA64 ERROR HAL initialization\r\n");
        KiHaltProcessor();
    }

    Hal = CONTAINING_RECORD(Kernel->InLoadOrderLinks.Flink, KLDR_DATA_TABLE_ENTRY, InLoadOrderLinks);
    Counter = KeQueryPerformanceCounter(&Frequency);
    Next = KeQueryPerformanceCounter(NULL);
    ASSERT(Frequency.QuadPart > 0);
    ASSERT(Next.QuadPart >= Counter.QuadPart);
    if (Frequency.QuadPart <= 0 || Next.QuadPart < Counter.QuadPart)
    {
        KiPrint("LA64 ERROR HAL performance counter\r\n");
        KiHaltProcessor();
    }
    KiPrint("LA64 HAL base=");
    KiPrintHex((ULONG_PTR)Hal->DllBase);
    KiPrint(" frequency=");
    KiPrintHex(Frequency.QuadPart);
    KiPrint(" counter=");
    KiPrintHex(Counter.QuadPart);
    KiPrint("\r\n");

    if (!KiInitializeBootClock())
    {
        KiPrint("LA64 ERROR timer initialization\r\n");
        KiHaltProcessor();
    }

    Display = &Block->Extension->GopFramebuffer;
    if (!Display->FrameBufferBase.QuadPart || Display->PixelFormat != 32 ||
        !Display->HorizontalResolution || !Display->VerticalResolution ||
        Display->PixelsPerScanLine < Display->HorizontalResolution ||
        Display->VerticalResolution > Display->FrameBufferSize / sizeof(ULONG) / Display->PixelsPerScanLine)
    {
        KiPrint("LA64 ERROR framebuffer geometry\r\n");
        KiHaltProcessor();
    }

    KiPrint("LA64 kernel framebuffer width=");
    KiPrintHex(Display->HorizontalResolution);
    KiPrint(" height=");
    KiPrintHex(Display->VerticalResolution);
    KiPrint(" stride=");
    KiPrintHex(Display->PixelsPerScanLine);
    KiPrint("\r\n");
    if (!KiCheckFrameBuffer(Display))
    {
        KiPrint("LA64 ERROR framebuffer readback\r\n");
        KiHaltProcessor();
    }
    KiPrint("LA64 framebuffer readback restored\r\n");
    KiInitializeNls(Block);
    if (!MiLaInitializeMemory(Block, &StackTop))
    {
        KiPrint("LA64 ERROR NVS boot memory\r\n");
        KiHaltProcessor();
    }

    if (!KiCheckFrameBuffer(Display))
    {
        KiPrint("LA64 ERROR virtual framebuffer\r\n");
        KiHaltProcessor();
    }
    KiPrint("LA64 user root installed\r\n");
    KiSwitchBootStack(Block, StackTop, Frequency.QuadPart);
}
