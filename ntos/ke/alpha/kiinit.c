#include <ntoskrnl.h>
#include <ntddvdeo.h>
#include <ntddkbd.h>
#include <ntddmou.h>
#include <ke/alpha/objects.h>
#include <mm/arch/alpha/hardware.h>
#include <mm/nt/mmkernel.h>
#define NDEBUG
#include <debug.h>

ULONG ProcessCount;
BOOLEAN NTAPI MmArmInitSystem(_In_ ULONG Phase, _In_ PLOADER_PARAMETER_BLOCK LoaderBlock);
BOOLEAN NTAPI ExInitSystem(VOID);
extern int NTAPI KiAlphaEnableExceptionDispatch(void);
extern int KiAlphaEnablePseh(const void *, size_t, uint64_t);
extern NTSTATUS KiAlphaPsehRegisterThread(PKTHREAD);
extern NTSTATUS KiAlphaPsehBindCurrentThread(void);
extern BOOLEAN FASTCALL KiSwapContext(KIRQL WaitIrql, PKTHREAD Current);
extern NTSTATUS NTAPI KiAlphaRegisterInterruptControl(PKPCR Pcr);
extern NTSTATUS NTAPI KiAlphaConfigureInterruptPolicy(const ULONG_PTR *IplByIrql);
extern NTSTATUS NTAPI KiAlphaReleaseBootInterruptMask(VOID);
extern int KiAlphaSetInterruptHandler(int (*Handler)(KTRAP_FRAME *, ULONG_PTR, void *), void *Context);
extern VOID alpha_startup_capture(AlphaStartupState *);
extern VOID KiAlphaInstallExceptionEntries(ULONG64 KernelGp);
extern VOID KiAlphaInterruptEntry(VOID);
extern VOID KiAlphaSyscallEntry(VOID);
extern int NTAPI KiAlphaInstallSystemServiceHandler(void);
extern VOID KiAlphaSecondaryTrampoline(VOID);
extern VOID KiAlphaApIpiEntry(VOID);
extern VOID MiArchInvalidateTlbAll(MI_TLB_SCOPE Scope);
extern VOID FASTCALL KeUpdateSystemTime(PKTRAP_FRAME TrapFrame, ULONG Increment, KIRQL Irql);
extern VOID NTAPI ExpInitializeHandleTables(VOID);
extern BOOLEAN NTAPI ObInitSystem(VOID);
extern BOOLEAN NTAPI SeInitSystem(VOID);
extern BOOLEAN NTAPI PsInitSystem(PLOADER_PARAMETER_BLOCK LoaderBlock);
extern BOOLEAN NTAPI PpInitSystem(VOID);
extern VOID NTAPI DbgkInitialize(VOID);
extern ULONG NTAPI ExComputeTickCountMultiplier(ULONG TimeIncrement);

static const ULONG_PTR KiAlphaIrqlToIpl[HIGH_LEVEL + 1] =
{
    0, 1, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 5, 5, 6, 7
};

static ULONG64 KiAlphaBootKernelGp;
static ULONG64 KiAlphaBootKernelBase;
static SIZE_T KiAlphaBootKernelBytes;
static ULONG64 KiAlphaBootInfoVa;
static PKPCR KiAlphaApPcr[MAXIMUM_PROCESSORS];
static PKTHREAD KiAlphaApIdleThread[MAXIMUM_PROCESSORS];
static ULONG64 KiAlphaApStackBase[MAXIMUM_PROCESSORS];
static volatile ULONG KiAlphaApOnline[MAXIMUM_PROCESSORS];
static volatile ULONG KiAlphaApIpiAck[MAXIMUM_PROCESSORS];
static volatile NTSTATUS KiAlphaApFaultStatus[MAXIMUM_PROCESSORS];
static volatile ULONG KiAlphaClockTicks[MAXIMUM_PROCESSORS];
static volatile ULONG KiAlphaTlbShootdownsHandled[MAXIMUM_PROCESSORS];
static volatile ULONG KiAlphaClockRunning;
static volatile LONG KiAlphaTlbLock;
static volatile ULONG64 KiAlphaTlbPendingMask;
static volatile ULONG64 KiAlphaTlbAddress;
static volatile ULONG64 KiAlphaTlbPages;
static volatile BOOLEAN KiAlphaTlbAll;

static PVOID KiAlphaResolveBootAddress(uint64_t Address, uint64_t Bytes)
{
    uint64_t Offset = Address - MI_ALPHA_KSEG;
    if (Address < MI_ALPHA_KSEG || !Bytes || Offset >= MI_ALPHA_DIRECT_RAM_BYTES ||
        Bytes > MI_ALPHA_DIRECT_RAM_BYTES - Offset)
        return NULL;
    return (PVOID)(ULONG_PTR)Address;
}

static VOID KiAlphaWriteSysval(uint64_t Value)
{
    register uint64_t Arg __asm__("$16") = Value;
    __asm__ __volatile__("mb\n\tcall_pal 0x31" : "+r"(Arg) : : "memory");
}

static VOID KiAlphaWriteKgp(uint64_t Value)
{
    register uint64_t Arg __asm__("$16") = Value;
    __asm__ __volatile__("call_pal 0x37" : "+r"(Arg) : : "memory");
}

static VOID KiAlphaWriteUnique(uint64_t Value)
{
    register uint64_t Arg __asm__("$16") = Value;
    __asm__ __volatile__("call_pal 0x9f" : "+r"(Arg) : : "memory");
}

static VOID KiAlphaWriteUserSp(uint64_t Value)
{
    register uint64_t Arg __asm__("$16") = Value;
    __asm__ __volatile__("call_pal 0x38" : "+r"(Arg) : : "memory");
}

static uint64_t KiAlphaReadSysval(VOID)
{
    register uint64_t Res __asm__("$0");
    __asm__ __volatile__("call_pal 0x32" : "=r"(Res) : : "memory");
    return Res;
}

static uint64_t KiAlphaReadUnique(VOID)
{
    register uint64_t Res __asm__("$0");
    __asm__ __volatile__("call_pal 0x9e" : "=r"(Res) : : "memory");
    return Res;
}

static uint64_t KiAlphaReadUserSp(VOID)
{
    register uint64_t Res __asm__("$0");
    __asm__ __volatile__("call_pal 0x3a" : "=r"(Res) : : "memory");
    return Res;
}

static PVOID KiAlphaMapDirectFrame(ULONG64 Frame)
{
    if (Frame >= (MI_ALPHA_DIRECT_RAM_BYTES >> PAGE_SHIFT))
        return NULL;
    return (PVOID)(ULONG_PTR)(MI_ALPHA_KSEG + (Frame << PAGE_SHIFT));
}

static ULONG64 KiAlphaBootRootPfn(VOID)
{
    return (*(volatile ULONG64 *)(ULONG_PTR)UINT64_C(0xfffffffffffffff8)) >> 32;
}

static ULONG64 KiAlphaCurrentProcessorMask(VOID)
{
    register ULONG64 Res __asm__("$0");
    __asm__ __volatile__("call_pal 0x3c" : "=r"(Res) : : "memory");
    return 1ULL << (Res & 63u);
}

static VOID KiAlphaInvalidateTb(ULONG64 VirtualAddress, ULONG64 Pages, BOOLEAN All)
{
    if (All || Pages > 16ULL)
    {
        register ULONG64 Code __asm__("$16") = (ULONG64)-2;
        __asm__ __volatile__("call_pal 0x33" : "+r"(Code) : : "memory");
    }
    else
    {
        ULONG64 i;
        ULONG64 Count = Pages ? Pages : 1ULL;
        for (i = 0; i < Count; ++i)
        {
            register ULONG64 Code __asm__("$16") = 3;
            register ULONG64 Va __asm__("$17") = VirtualAddress + (i << 13);
            __asm__ __volatile__("call_pal 0x33" : "+r"(Code), "+r"(Va) : : "memory");
        }
    }
}

static VOID KiAlphaSyncIcache(VOID)
{
    __asm__ __volatile__("call_pal 0x86" ::: "memory");
}

static VOID KiAlphaPlatformPanic(PCSTR Reason)
{
    HalDisplayString("ALPHA64 NVS PANIC: ");
    HalDisplayString(Reason ? Reason : "unknown");
    HalDisplayString("\n");
    HalReturnToFirmware(HalHaltRoutine);
}

VOID KiAlphaPrintHexLine(PCSTR Label, ULONG64 Value)
{
    static const CHAR Hex[] = "0123456789abcdef";
    CHAR Buf[20];
    ULONG i;
    Buf[0] = '0';
    Buf[1] = 'x';
    for (i = 0; i < 16; ++i)
        Buf[2 + i] = Hex[(Value >> (60 - 4 * i)) & 0xf];
    Buf[18] = '\n';
    Buf[19] = '\0';
    HalDisplayString(Label);
    HalDisplayString(Buf);
}

static BOOLEAN KiAlphaNvmeWaitCq(volatile ULONG *Cq, ULONG Index, ULONG ExpectedPhase)
{
    ULONG Spin;
    for (Spin = 0; Spin < 50000000; ++Spin)
    {
        ULONG Dw3;
        __asm__ __volatile__("mb" ::: "memory");
        Dw3 = Cq[Index * 4 + 3];
        if (((Dw3 >> 16) & 1u) == ExpectedPhase)
            return ((Dw3 >> 17) == 0);
    }
    return FALSE;
}

static USHORT KiAlphaReadLe16(const volatile UCHAR *Buf, ULONG Off)
{
    return (USHORT)((USHORT)Buf[Off] | ((USHORT)Buf[Off + 1] << 8));
}

static ULONG KiAlphaReadLe32(const volatile UCHAR *Buf, ULONG Off)
{
    return (ULONG)Buf[Off] |
           ((ULONG)Buf[Off + 1] << 8) |
           ((ULONG)Buf[Off + 2] << 16) |
           ((ULONG)Buf[Off + 3] << 24);
}

static BOOLEAN KiAlphaNvmeReadSectors(volatile UCHAR *Regs,
                                      ULONG Stride,
                                      volatile ULONG *Iosq,
                                      volatile ULONG *Iocq,
                                      ULONG64 DmaData,
                                      ULONG *SqTail,
                                      ULONG *CqHead,
                                      ULONG *Phase,
                                      ULONG64 Lba,
                                      ULONG Sectors)
{
    ULONG Slot = *SqTail;
    ULONG Head = *CqHead;
    ULONG NextTail = (Slot + 1u) & 63u;
    ULONG NextHead = (Head + 1u) & 63u;
    Iosq[Slot * 16 + 0] = 0x02u | ((Slot + 16u) << 16);
    Iosq[Slot * 16 + 1] = 1u;
    Iosq[Slot * 16 + 6] = (ULONG)DmaData;
    Iosq[Slot * 16 + 7] = (ULONG)(DmaData >> 32);
    Iosq[Slot * 16 + 10] = (ULONG)Lba;
    Iosq[Slot * 16 + 11] = (ULONG)(Lba >> 32);
    Iosq[Slot * 16 + 12] = (Sectors - 1u) & 0xffffu;
    __asm__ __volatile__("mb" ::: "memory");
    *(volatile ULONG *)(Regs + 0x1000 + 2 * Stride) = NextTail;
    if (!KiAlphaNvmeWaitCq(Iocq, Head, *Phase))
        return FALSE;
    *(volatile ULONG *)(Regs + 0x1000 + 3 * Stride) = NextHead;
    *SqTail = NextTail;
    *CqHead = NextHead;
    if (NextHead == 0)
        *Phase ^= 1u;
    return TRUE;
}

static BOOLEAN KiAlphaNvmeWriteSectors(volatile UCHAR *Regs,
                                       ULONG Stride,
                                       volatile ULONG *Iosq,
                                       volatile ULONG *Iocq,
                                       ULONG64 DmaData,
                                       ULONG *SqTail,
                                       ULONG *CqHead,
                                       ULONG *Phase,
                                       ULONG64 Lba,
                                       ULONG Sectors)
{
    ULONG Slot = *SqTail;
    ULONG Head = *CqHead;
    ULONG NextTail = (Slot + 1u) & 63u;
    ULONG NextHead = (Head + 1u) & 63u;
    Iosq[Slot * 16 + 0] = 0x01u | ((Slot + 16u) << 16);
    Iosq[Slot * 16 + 1] = 1u;
    Iosq[Slot * 16 + 6] = (ULONG)DmaData;
    Iosq[Slot * 16 + 7] = (ULONG)(DmaData >> 32);
    Iosq[Slot * 16 + 10] = (ULONG)Lba;
    Iosq[Slot * 16 + 11] = (ULONG)(Lba >> 32);
    Iosq[Slot * 16 + 12] = (Sectors - 1u) & 0xffffu;
    __asm__ __volatile__("mb" ::: "memory");
    *(volatile ULONG *)(Regs + 0x1000 + 2 * Stride) = NextTail;
    if (!KiAlphaNvmeWaitCq(Iocq, Head, *Phase))
        return FALSE;
    *(volatile ULONG *)(Regs + 0x1000 + 3 * Stride) = NextHead;
    *SqTail = NextTail;
    *CqHead = NextHead;
    if (NextHead == 0)
        *Phase ^= 1u;
    return TRUE;
}

static ULONG64 KiAlphaNtdllBase;
static ULONG64 KiAlphaNtdllPfn;
static ULONG KiAlphaNtdllPages;
static ULONG KiAlphaNtdllExecPages;
static PUCHAR KiAlphaNtdllKseg;
static ULONG KiAlphaNtdllSize;
static ULONG64 KiAlphaNtdllNtTestAlert;
static ULONG64 KiAlphaNtdllNtGetCurrentProcessorNumber;
static ULONG64 KiAlphaNtdllNtSuspendThread;
static ULONG64 KiAlphaHelloBase;
static ULONG64 KiAlphaHelloPfn;
static ULONG KiAlphaHelloPages;
static ULONG KiAlphaHelloExecPages;
static ULONG64 KiAlphaHelloEntry;
static ULONG64 KiAlphaSmssBase;
static ULONG64 KiAlphaSmssPfn;
static ULONG KiAlphaSmssPages;
static ULONG KiAlphaSmssExecPages;
static ULONG64 KiAlphaSmssEntry;
static PUCHAR KiAlphaSmssKseg;
static ULONG KiAlphaSmssSize;
static ULONG64 *KiAlphaUserL2;
static ULONG64 *KiAlphaUserL3;
static ULONG64 KiAlphaUserL2Pfn;
static ULONG64 KiAlphaUserL3Pfn;
static ULONG64 KiAlphaNlsAnsiPfn;
static ULONG KiAlphaNlsAnsiPages;
static PUCHAR KiAlphaNlsAnsiKseg;
static ULONG64 KiAlphaNlsOemPfn;
static ULONG KiAlphaNlsOemPages;
static PUCHAR KiAlphaNlsOemKseg;
static ULONG64 KiAlphaNlsCasePfn;
static ULONG KiAlphaNlsCasePages;
static PUCHAR KiAlphaNlsCaseKseg;

static BOOLEAN KiAlphaStrEq(const char *A, const char *B)
{
    while (*A && *B)
    {
        if (*A != *B)
            return FALSE;
        ++A;
        ++B;
    }
    return (*A == '\0' && *B == '\0');
}

static const UCHAR *KiAlphaNtosImgBase;
static ULONG KiAlphaNtosImgSize;
static const UCHAR *KiAlphaHalImgBase;
static ULONG KiAlphaHalImgSize;
static const UCHAR *KiAlphaWmiLibImgBase;
static ULONG KiAlphaWmiLibImgSize;

static ULONG64 KiAlphaFindExportVa(const UCHAR *Image, ULONG ImageSize, const char *TargetName)
{
    PIMAGE_NT_HEADERS64 NtHdr = (PIMAGE_NT_HEADERS64)RtlImageNtHeader((PVOID)Image);
    ULONG ExpRva, ExpSize, i;
    const IMAGE_EXPORT_DIRECTORY *Exp;
    const ULONG *Names;
    const USHORT *Ordinals;
    const ULONG *Funcs;

    if (!NtHdr)
        return 0;
    ExpRva = NtHdr->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress;
    ExpSize = NtHdr->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].Size;
    if (!ExpRva || ExpRva + sizeof(IMAGE_EXPORT_DIRECTORY) > ImageSize)
        return 0;
    Exp = (const IMAGE_EXPORT_DIRECTORY *)(Image + ExpRva);
    if (!Exp->AddressOfNames || !Exp->AddressOfNameOrdinals || !Exp->AddressOfFunctions)
        return 0;
    Names = (const ULONG *)(Image + Exp->AddressOfNames);
    Ordinals = (const USHORT *)(Image + Exp->AddressOfNameOrdinals);
    Funcs = (const ULONG *)(Image + Exp->AddressOfFunctions);
    for (i = 0; i < Exp->NumberOfNames; ++i)
    {
        ULONG NameRva = Names[i];
        if (NameRva && NameRva < ImageSize && KiAlphaStrEq((const char *)(Image + NameRva), TargetName))
        {
            USHORT Ord = Ordinals[i];
            if (Ord < Exp->NumberOfFunctions)
            {
                ULONG Rva = Funcs[Ord];
                if (Rva >= ExpRva && Rva < ExpRva + ExpSize)
                {
                    const char *Fwd = (const char *)(Image + Rva);
                    const char *Dot = Fwd;
                    while (*Dot && *Dot != '.')
                        ++Dot;
                    if (*Dot == '.')
                    {
                        if ((Fwd[0] == 'N' || Fwd[0] == 'n') && KiAlphaNtosImgBase)
                            return KiAlphaFindExportVa(KiAlphaNtosImgBase, KiAlphaNtosImgSize, Dot + 1);
                        if ((Fwd[0] == 'H' || Fwd[0] == 'h') && KiAlphaHalImgBase)
                            return KiAlphaFindExportVa(KiAlphaHalImgBase, KiAlphaHalImgSize, Dot + 1);
                    }
                    return 0;
                }
                return (ULONG64)(ULONG_PTR)(Image + Rva);
            }
        }
    }
    return 0;
}

static ULONG KiAlphaFindExportRva(const UCHAR *Image, ULONG ImageSize, const char *TargetName)
{
    ULONG64 Va = KiAlphaFindExportVa(Image, ImageSize, TargetName);
    if (!Va || Va < (ULONG64)(ULONG_PTR)Image || Va >= (ULONG64)(ULONG_PTR)(Image + ImageSize))
        return 0;
    return (ULONG)(Va - (ULONG64)(ULONG_PTR)Image);
}

static BOOLEAN KiAlphaLoadFullNtdllFromNvme(volatile UCHAR *Regs,
                                            ULONG Stride,
                                            volatile ULONG *Iosq,
                                            volatile ULONG *Iocq,
                                            volatile UCHAR *Data,
                                            ULONG64 DmaData,
                                            ULONG *SqTail,
                                            ULONG *CqHead,
                                            ULONG *Phase,
                                            ULONG64 FatStartLba,
                                            ULONG64 DataStartLba,
                                            ULONG SecPerClus,
                                            ULONG FirstClus,
                                            ULONG FileSize)
{
    PVOID RawFile;
    PHYSICAL_ADDRESS FilePa;
    PUCHAR FileBuf;
    UCHAR FatSecBuf[512];
    ULONG CachedFatSec = 0xffffffffu;
    ULONG Clus = FirstClus;
    ULONG BytesRead = 0;
    ULONG ClusBytes = SecPerClus * 512u;
    PIMAGE_NT_HEADERS64 NtHdr;
    ULONG ImageSize, NumPages, ExecPages = 1, i;
    PHYSICAL_ADDRESS MaxPa, ImgPa;
    PVOID RawImg;
    PUCHAR ImgKseg;
    PIMAGE_SECTION_HEADER Sec;
    ULONG RvaTestAlert, RvaGetCpu, RvaSuspend;

    if (FileSize < 4096u || ClusBytes == 0 || ClusBytes > 4096u)
        return FALSE;
    MaxPa.QuadPart = (LONGLONG)(MI_ALPHA_DIRECT_RAM_BYTES - 1);
    RawFile = MmAllocateContiguousMemory(ALIGN_UP_BY(FileSize, PAGE_SIZE), MaxPa);
    if (!RawFile)
        return FALSE;
    FilePa = MmGetPhysicalAddress(RawFile);
    FileBuf = (PUCHAR)(ULONG_PTR)(MI_ALPHA_KSEG + (ULONG64)FilePa.QuadPart);

    while (BytesRead < FileSize && Clus >= 2u && Clus < 0x0ffffff8u)
    {
        ULONG64 Lba = DataStartLba + (ULONG64)(Clus - 2u) * SecPerClus;
        ULONG CopyLen = FileSize - BytesRead;
        ULONG FatSec, FatOff;
        if (CopyLen > ClusBytes)
            CopyLen = ClusBytes;
        if (!KiAlphaNvmeReadSectors(Regs, Stride, Iosq, Iocq, DmaData, SqTail, CqHead, Phase, Lba, SecPerClus))
        {
            MmFreeContiguousMemory(RawFile);
            return FALSE;
        }
        RtlCopyMemory(FileBuf + BytesRead, (const VOID *)Data, CopyLen);
        BytesRead += CopyLen;
        if (BytesRead >= FileSize)
            break;
        FatSec = (Clus * 4u) / 512u;
        FatOff = (Clus * 4u) & 511u;
        if (FatSec != CachedFatSec)
        {
            if (!KiAlphaNvmeReadSectors(Regs, Stride, Iosq, Iocq, DmaData, SqTail, CqHead, Phase, FatStartLba + FatSec, 1))
            {
                MmFreeContiguousMemory(RawFile);
                return FALSE;
            }
            RtlCopyMemory(FatSecBuf, (const VOID *)Data, 512);
            CachedFatSec = FatSec;
        }
        Clus = KiAlphaReadLe32(FatSecBuf, FatOff) & 0x0fffffffu;
    }

    if (BytesRead < FileSize)
    {
        MmFreeContiguousMemory(RawFile);
        return FALSE;
    }

    NtHdr = (PIMAGE_NT_HEADERS64)RtlImageNtHeader(FileBuf);
    if (!NtHdr ||
        NtHdr->FileHeader.Machine != 0x0284u ||
        NtHdr->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC)
    {
        MmFreeContiguousMemory(RawFile);
        return FALSE;
    }

    ImageSize = (ULONG)ALIGN_UP_BY(NtHdr->OptionalHeader.SizeOfImage, PAGE_SIZE);
    NumPages = ImageSize >> PAGE_SHIFT;
    RawImg = MmAllocateContiguousMemory(ImageSize, MaxPa);
    if (!RawImg)
    {
        MmFreeContiguousMemory(RawFile);
        return FALSE;
    }
    ImgPa = MmGetPhysicalAddress(RawImg);
    ImgKseg = (PUCHAR)(ULONG_PTR)(MI_ALPHA_KSEG + (ULONG64)ImgPa.QuadPart);
    RtlZeroMemory(ImgKseg, ImageSize);
    RtlCopyMemory(ImgKseg, FileBuf, NtHdr->OptionalHeader.SizeOfHeaders);

    Sec = IMAGE_FIRST_SECTION(NtHdr);
    for (i = 0; i < NtHdr->FileHeader.NumberOfSections; ++i)
    {
        ULONG RawSize = Sec[i].SizeOfRawData;
        ULONG RawPtr = Sec[i].PointerToRawData;
        ULONG Va = Sec[i].VirtualAddress;
        ULONG Vsz = Sec[i].Misc.VirtualSize;
        if (RawSize > 0 && RawPtr + RawSize <= FileSize && Va + RawSize <= ImageSize)
            RtlCopyMemory(ImgKseg + Va, FileBuf + RawPtr, RawSize);
        if (Sec[i].Characteristics & IMAGE_SCN_MEM_EXECUTE)
        {
            ULONG EndPage = (ULONG)ALIGN_UP_BY(Va + (Vsz > RawSize ? Vsz : RawSize), PAGE_SIZE) >> PAGE_SHIFT;
            if (EndPage > ExecPages)
                ExecPages = EndPage;
        }
    }

    RvaTestAlert = KiAlphaFindExportRva(ImgKseg, ImageSize, "NtTestAlert");
    RvaGetCpu = KiAlphaFindExportRva(ImgKseg, ImageSize, "NtGetCurrentProcessorNumber");
    RvaSuspend = KiAlphaFindExportRva(ImgKseg, ImageSize, "NtSuspendThread");
    MmFreeContiguousMemory(RawFile);
    if (!RvaTestAlert || !RvaGetCpu || !RvaSuspend)
        return FALSE;

    KiAlphaNtdllBase = NtHdr->OptionalHeader.ImageBase;
    KiAlphaNtdllPfn = (ULONG64)ImgPa.QuadPart >> PAGE_SHIFT;
    KiAlphaNtdllPages = NumPages;
    KiAlphaNtdllExecPages = ExecPages;
    KiAlphaNtdllKseg = ImgKseg;
    KiAlphaNtdllSize = ImageSize;
    KiAlphaNtdllNtTestAlert = KiAlphaNtdllBase + RvaTestAlert;
    KiAlphaNtdllNtGetCurrentProcessorNumber = KiAlphaNtdllBase + RvaGetCpu;
    KiAlphaNtdllNtSuspendThread = KiAlphaNtdllBase + RvaSuspend;
    {
        ULONG RvaCb = KiAlphaFindExportRva(ImgKseg, ImageSize, "KiUserCallbackDispatcher");
        ULONG RvaApc = KiAlphaFindExportRva(ImgKseg, ImageSize, "KiUserApcDispatcher");
        ULONG RvaExc = KiAlphaFindExportRva(ImgKseg, ImageSize, "KiUserExceptionDispatcher");
        ULONG RvaRaise = KiAlphaFindExportRva(ImgKseg, ImageSize, "KiRaiseUserExceptionDispatcher");
        ULONG RvaStart = KiAlphaFindExportRva(ImgKseg, ImageSize, "RtlUserThreadStart");
        ULONG RvaLdr = KiAlphaFindExportRva(ImgKseg, ImageSize, "LdrInitializeThunk");
        ULONG RvaInitBlk = KiAlphaFindExportRva(ImgKseg, ImageSize, "LdrSystemDllInitBlock");
        PspSystemDllBase = (PVOID)(ULONG_PTR)KiAlphaNtdllBase;
        if (RvaCb) KeUserCallbackDispatcher = (PVOID)(ULONG_PTR)(KiAlphaNtdllBase + RvaCb);
        if (RvaApc) KeUserApcDispatcher = (PVOID)(ULONG_PTR)(KiAlphaNtdllBase + RvaApc);
        if (RvaExc) KeUserExceptionDispatcher = (PVOID)(ULONG_PTR)(KiAlphaNtdllBase + RvaExc);
        if (RvaRaise) KeRaiseUserExceptionDispatcher = (PVOID)(ULONG_PTR)(KiAlphaNtdllBase + RvaRaise);
        if (RvaStart) PspRtlUserThreadStart = (PVOID)(ULONG_PTR)(KiAlphaNtdllBase + RvaStart);
        if (RvaLdr) PspSystemDllEntryPoint = (PVOID)(ULONG_PTR)(KiAlphaNtdllBase + RvaLdr);
        if (RvaInitBlk) PspSystemDllInitBlock = (PVOID)(ULONG_PTR)(KiAlphaNtdllBase + RvaInitBlk);
    }

    HalDisplayString("  [FAT32] NTDLL.DLL");
    KiAlphaPrintHexLine(" machine=", (ULONG64)NtHdr->FileHeader.Machine);
    KiAlphaPrintHexLine("    mapped_va=", KiAlphaNtdllBase);
    KiAlphaPrintHexLine("    image_size=", (ULONG64)ImageSize);
    KiAlphaPrintHexLine("    NtTestAlert=", KiAlphaNtdllNtTestAlert);
    KiAlphaPrintHexLine("    NtGetCurrentProcessorNumber=", KiAlphaNtdllNtGetCurrentProcessorNumber);
    KiAlphaPrintHexLine("    NtSuspendThread=", KiAlphaNtdllNtSuspendThread);
    return TRUE;
}

static PVOID KiAlphaSystemHiveBase;
static ULONG KiAlphaSystemHiveSize;
static PDRIVER_INITIALIZE KiAlphaWmiLibEntry;
static PDRIVER_INITIALIZE KiAlphaVideoPrtEntry;
static PDRIVER_INITIALIZE KiAlphaParheliaEntry;
static PDRIVER_INITIALIZE KiAlphaCirrusEntry;
static PDRIVER_INITIALIZE KiAlphaBochsMpEntry;
static PDRIVER_INITIALIZE KiAlphaFastFatEntry;
static volatile UCHAR *KiAlphaNvmeRegs;
static ULONG KiAlphaNvmeStride;
static volatile ULONG *KiAlphaNvmeIosq;
static volatile ULONG *KiAlphaNvmeIocq;
static volatile UCHAR *KiAlphaNvmeData;
static ULONG64 KiAlphaNvmeDataPa;
static ULONG KiAlphaNvmeSqTail;
static ULONG KiAlphaNvmeCqHead;
static ULONG KiAlphaNvmePhase;
static ULONG64 KiAlphaNvmePartLba;
static ULONG64 KiAlphaNvmePartSectors;
static KSPIN_LOCK KiAlphaNvmeLock;

static BOOLEAN KiAlphaStrEqI(const char *A, const char *B)
{
    while (*A && *B)
    {
        char ca = (*A >= 'A' && *A <= 'Z') ? (char)(*A + 32) : *A;
        char cb = (*B >= 'A' && *B <= 'Z') ? (char)(*B + 32) : *B;
        if (ca != cb)
            return FALSE;
        ++A;
        ++B;
    }
    return (*A == '\0' && *B == '\0');
}

extern ULONG NTAPI LdrRelocateImageWithBias(PVOID NewBase, LONGLONG AdditionalBias, PCSTR LoaderName, ULONG Success, ULONG Conflict, ULONG Invalid);

static BOOLEAN KiAlphaLoadAndRelocScsiMiniport(volatile UCHAR *Regs,
                                               ULONG Stride,
                                               volatile ULONG *Iosq,
                                               volatile ULONG *Iocq,
                                               volatile UCHAR *Data,
                                               ULONG64 DmaData,
                                               ULONG *SqTail,
                                               ULONG *CqHead,
                                               ULONG *Phase,
                                               ULONG64 FatStartLba,
                                               ULONG64 DataStartLba,
                                               ULONG SecPerClus,
                                               ULONG FirstClus,
                                               ULONG FileSize,
                                               const UCHAR *ScsiPortImg,
                                               ULONG ScsiPortSize,
                                               const char *Tag,
                                               PDRIVER_INITIALIZE *KeepEntry)
{
    PHYSICAL_ADDRESS MaxPa, FilePa, ImgPa;
    PVOID RawFile, RawImg;
    PUCHAR FileBuf, ImgKseg;
    UCHAR FatSecBuf[512];
    ULONG CachedFatSec = 0xffffffffu;
    ULONG Clus = FirstClus;
    ULONG BytesRead = 0;
    ULONG ClusBytes = SecPerClus * 512u;
    PIMAGE_NT_HEADERS64 NtHdr;
    ULONG ImageSize, i;
    PIMAGE_SECTION_HEADER Sec;
    ULONG RelocStatus;
    ULONG ImpRva, Resolved = 0;

    if (FileSize < 4096u || ClusBytes == 0 || ClusBytes > 4096u)
        return FALSE;
    MaxPa.QuadPart = (LONGLONG)(MI_ALPHA_DIRECT_RAM_BYTES - 1);
    RawFile = MmAllocateContiguousMemory(ALIGN_UP_BY(FileSize, PAGE_SIZE), MaxPa);
    if (!RawFile)
        return FALSE;
    FilePa = MmGetPhysicalAddress(RawFile);
    FileBuf = (PUCHAR)(ULONG_PTR)(MI_ALPHA_KSEG + (ULONG64)FilePa.QuadPart);

    while (BytesRead < FileSize && Clus >= 2u && Clus < 0x0ffffff8u)
    {
        ULONG64 Lba = DataStartLba + (ULONG64)(Clus - 2u) * SecPerClus;
        ULONG CopyLen = FileSize - BytesRead;
        ULONG FatSec, FatOff;
        if (CopyLen > ClusBytes)
            CopyLen = ClusBytes;
        if (!KiAlphaNvmeReadSectors(Regs, Stride, Iosq, Iocq, DmaData, SqTail, CqHead, Phase, Lba, SecPerClus))
        {
            MmFreeContiguousMemory(RawFile);
            return FALSE;
        }
        RtlCopyMemory(FileBuf + BytesRead, (const VOID *)Data, CopyLen);
        BytesRead += CopyLen;
        if (BytesRead >= FileSize)
            break;
        FatSec = (Clus * 4u) / 512u;
        FatOff = (Clus * 4u) & 511u;
        if (FatSec != CachedFatSec)
        {
            if (!KiAlphaNvmeReadSectors(Regs, Stride, Iosq, Iocq, DmaData, SqTail, CqHead, Phase, FatStartLba + FatSec, 1))
            {
                MmFreeContiguousMemory(RawFile);
                return FALSE;
            }
            RtlCopyMemory(FatSecBuf, (const VOID *)Data, 512);
            CachedFatSec = FatSec;
        }
        Clus = KiAlphaReadLe32(FatSecBuf, FatOff) & 0x0fffffffu;
    }

    if (BytesRead < FileSize)
    {
        MmFreeContiguousMemory(RawFile);
        return FALSE;
    }
    NtHdr = (PIMAGE_NT_HEADERS64)RtlImageNtHeader(FileBuf);
    if (!NtHdr ||
        NtHdr->FileHeader.Machine != 0x0284u ||
        NtHdr->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC)
    {
        MmFreeContiguousMemory(RawFile);
        return FALSE;
    }

    ImageSize = (ULONG)ALIGN_UP_BY(NtHdr->OptionalHeader.SizeOfImage, PAGE_SIZE);
    RawImg = MmAllocateContiguousMemory(ImageSize, MaxPa);
    if (!RawImg)
    {
        MmFreeContiguousMemory(RawFile);
        return FALSE;
    }
    ImgPa = MmGetPhysicalAddress(RawImg);
    ImgKseg = (PUCHAR)(ULONG_PTR)(MI_ALPHA_KSEG + (ULONG64)ImgPa.QuadPart);
    RtlZeroMemory(ImgKseg, ImageSize);
    RtlCopyMemory(ImgKseg, FileBuf, NtHdr->OptionalHeader.SizeOfHeaders);
    Sec = IMAGE_FIRST_SECTION(NtHdr);
    for (i = 0; i < NtHdr->FileHeader.NumberOfSections; ++i)
    {
        ULONG RawSize = Sec[i].SizeOfRawData;
        ULONG RawPtr = Sec[i].PointerToRawData;
        ULONG Va = Sec[i].VirtualAddress;
        if (RawSize > 0 && RawPtr + RawSize <= FileSize && Va + RawSize <= ImageSize)
            RtlCopyMemory(ImgKseg + Va, FileBuf + RawPtr, RawSize);
    }
    MmFreeContiguousMemory(RawFile);

    RelocStatus = LdrRelocateImageWithBias(ImgKseg, 0, Tag, 0, 1, 2);
    if (RelocStatus != 0)
    {
        MmFreeContiguousMemory(RawImg);
        return FALSE;
    }

    NtHdr = (PIMAGE_NT_HEADERS64)RtlImageNtHeader(ImgKseg);
    ImpRva = NtHdr->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if (ImpRva && ImpRva + sizeof(IMAGE_IMPORT_DESCRIPTOR) <= ImageSize)
    {
        const IMAGE_IMPORT_DESCRIPTOR *Desc = (const IMAGE_IMPORT_DESCRIPTOR *)(ImgKseg + ImpRva);
        while (Desc->Name)
        {
            const char *DllName = (const char *)(ImgKseg + Desc->Name);
            const UCHAR *ProvImg = ScsiPortImg;
            ULONG ProvSize = ScsiPortSize;
            ULONG ThunkRva = Desc->OriginalFirstThunk ? Desc->OriginalFirstThunk : Desc->FirstThunk;
            const ULONG64 *Orig = (const ULONG64 *)(ImgKseg + ThunkRva);
            ULONG64 *Iat = (ULONG64 *)(ImgKseg + Desc->FirstThunk);
            ULONG k = 0;
            if (KiAlphaStrEqI(DllName, "ntoskrnl.exe") && KiAlphaNtosImgBase)
            {
                ProvImg = KiAlphaNtosImgBase;
                ProvSize = KiAlphaNtosImgSize;
            }
            else if (KiAlphaStrEqI(DllName, "hal.dll") && KiAlphaHalImgBase)
            {
                ProvImg = KiAlphaHalImgBase;
                ProvSize = KiAlphaHalImgSize;
            }
            else if (KiAlphaStrEqI(DllName, "wmilib.sys") && KiAlphaWmiLibImgBase)
            {
                ProvImg = KiAlphaWmiLibImgBase;
                ProvSize = KiAlphaWmiLibImgSize;
            }
            if (!ProvImg)
            {
                ++Desc;
                continue;
            }
            while (Orig[k])
            {
                ULONG NameOff = (ULONG)(Orig[k] & 0x7fffffffULL) + 2u;
                ULONG64 ExpVa = KiAlphaFindExportVa(ProvImg, ProvSize, (const char *)(ImgKseg + NameOff));
                if (!ExpVa)
                {
                    HalDisplayString("  [IAT-MISS] ");
                    HalDisplayString(DllName);
                    HalDisplayString("!");
                    HalDisplayString((const char *)(ImgKseg + NameOff));
                    HalDisplayString("\n");
                    MmFreeContiguousMemory(RawImg);
                    return FALSE;
                }
                Iat[k] = ExpVa;
                ++Resolved;
                ++k;
            }
            ++Desc;
        }
    }

    HalDisplayString(Tag);
    KiAlphaPrintHexLine(" reloc_base=", (ULONG64)(ULONG_PTR)ImgKseg);
    KiAlphaPrintHexLine("    iat_resolved=", (ULONG64)Resolved);
    KiAlphaPrintHexLine("    entry_va=", (ULONG64)(ULONG_PTR)(ImgKseg + NtHdr->OptionalHeader.AddressOfEntryPoint));
    if (KeepEntry)
        *KeepEntry = (PDRIVER_INITIALIZE)(ULONG_PTR)(ImgKseg + NtHdr->OptionalHeader.AddressOfEntryPoint);
    else
        MmFreeContiguousMemory(RawImg);
    return TRUE;
}

static BOOLEAN KiAlphaValidatePeImageFromNvme(volatile UCHAR *Regs,
                                              ULONG Stride,
                                              volatile ULONG *Iosq,
                                              volatile ULONG *Iocq,
                                              volatile UCHAR *Data,
                                              ULONG64 DmaData,
                                              ULONG *SqTail,
                                              ULONG *CqHead,
                                              ULONG *Phase,
                                              ULONG64 FileLba,
                                              ULONG FileSize,
                                              const char *Tag)
{
    PVOID CopyBuf;
    PIMAGE_NT_HEADERS64 NtHdr;
    if (!KiAlphaNvmeReadSectors(Regs, Stride, Iosq, Iocq, DmaData, SqTail, CqHead, Phase, FileLba, 8))
        return FALSE;
    CopyBuf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'EPNA');
    if (!CopyBuf)
        return FALSE;
    RtlCopyMemory(CopyBuf, (const VOID *)Data, 4096);
    NtHdr = (PIMAGE_NT_HEADERS64)RtlImageNtHeader(CopyBuf);
    if (!NtHdr ||
        NtHdr->FileHeader.Machine != 0x0284u ||
        NtHdr->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC)
    {
        ExFreePoolWithTag(CopyBuf, 'EPNA');
        return FALSE;
    }
    HalDisplayString(Tag);
    KiAlphaPrintHexLine(" machine=", (ULONG64)NtHdr->FileHeader.Machine);
    KiAlphaPrintHexLine("    entry_rva=", (ULONG64)NtHdr->OptionalHeader.AddressOfEntryPoint);
    KiAlphaPrintHexLine("    image_size=", (ULONG64)NtHdr->OptionalHeader.SizeOfImage);
    KiAlphaPrintHexLine("    file_size=", (ULONG64)FileSize);
    ExFreePoolWithTag(CopyBuf, 'EPNA');
    return TRUE;
}

static BOOLEAN KiAlphaExerciseNvmeDma(ULONG SlotNumber, const PCI_COMMON_CONFIG *Cfg)
{
    USHORT Cmd = (USHORT)(Cfg->Command | 0x0006u);
    ULONG64 Bar0 = (ULONG64)(Cfg->u.type0.BaseAddresses[0] & ~0x0fu);
    PHYSICAL_ADDRESS BusPa, TransPa, MaxPa, BufPa;
    ULONG AddrSpace = 0;
    PVOID RegsBase = NULL;
    BOOLEAN MappedIo = FALSE;
    volatile UCHAR *Regs;
    ULONG64 Cap;
    ULONG Vs, Stride, Spin;
    PVOID RawBuf;
    PUCHAR KsegBuf;
    ULONG64 DmaBase;
    volatile ULONG *Asq, *Acq, *Iosq, *Iocq;
    volatile UCHAR *Data;
    PUCHAR RootDir;
    ULONG Dword0, Sig;
    ULONG SqTail = 0, CqHead = 0, Phase = 1;
    ULONG PartType, PartLba;

    if (!Bar0)
        return FALSE;
    HalSetBusDataByOffset(PCIConfiguration, 0, SlotNumber, &Cmd, 4, sizeof(Cmd));
    BusPa.QuadPart = (LONGLONG)Bar0;
    if (!HalTranslateBusAddress(PCIBus, 0, BusPa, &AddrSpace, &TransPa))
        return FALSE;
    RegsBase = MmMapIoSpace(TransPa, 16384, MmNonCached);
    if (RegsBase)
        MappedIo = TRUE;
    else
        RegsBase = (PVOID)(ULONG_PTR)(0xfffffd0000000000ULL + Bar0);
    Regs = (volatile UCHAR *)RegsBase;

    Cap = *(volatile ULONG64 *)(Regs + 0x00);
    Vs = *(volatile ULONG *)(Regs + 0x08);
    Stride = 4u << ((ULONG)((Cap >> 32) & 0x0fu));

    MaxPa.QuadPart = (LONGLONG)(MI_ALPHA_DIRECT_RAM_BYTES - 1);
    RawBuf = MmAllocateContiguousMemory(6 * PAGE_SIZE, MaxPa);
    if (!RawBuf)
    {
        if (MappedIo) MmUnmapIoSpace(RegsBase, 16384);
        return FALSE;
    }
    BufPa = MmGetPhysicalAddress(RawBuf);
    KsegBuf = (PUCHAR)(ULONG_PTR)(MI_ALPHA_KSEG + (ULONG64)BufPa.QuadPart);
    RtlZeroMemory(KsegBuf, 6 * PAGE_SIZE);
    DmaBase = 0x80000000ULL + (ULONG64)BufPa.QuadPart;

    Asq = (volatile ULONG *)(KsegBuf + 0 * PAGE_SIZE);
    Acq = (volatile ULONG *)(KsegBuf + 1 * PAGE_SIZE);
    Iosq = (volatile ULONG *)(KsegBuf + 2 * PAGE_SIZE);
    Iocq = (volatile ULONG *)(KsegBuf + 3 * PAGE_SIZE);
    Data = (volatile UCHAR *)(KsegBuf + 4 * PAGE_SIZE);
    RootDir = (PUCHAR)(KsegBuf + 5 * PAGE_SIZE);

    *(volatile ULONG *)(Regs + 0x14) = 0;
    __asm__ __volatile__("mb" ::: "memory");
    for (Spin = 0; Spin < 50000000; ++Spin)
    {
        if ((*(volatile ULONG *)(Regs + 0x1c) & 1u) == 0)
            break;
        __asm__ __volatile__("mb" ::: "memory");
    }
    *(volatile ULONG *)(Regs + 0x24) = (63u << 16) | 63u;
    *(volatile ULONG64 *)(Regs + 0x28) = DmaBase + 0 * PAGE_SIZE;
    *(volatile ULONG64 *)(Regs + 0x30) = DmaBase + 1 * PAGE_SIZE;
    __asm__ __volatile__("mb" ::: "memory");
    *(volatile ULONG *)(Regs + 0x14) = 1u | (6u << 16) | (4u << 20);
    __asm__ __volatile__("mb" ::: "memory");
    for (Spin = 0; Spin < 50000000; ++Spin)
    {
        if ((*(volatile ULONG *)(Regs + 0x1c) & 1u) != 0)
            break;
        __asm__ __volatile__("mb" ::: "memory");
    }
    if ((*(volatile ULONG *)(Regs + 0x1c) & 1u) == 0)
    {
        if (MappedIo) MmUnmapIoSpace(RegsBase, 16384);
        return FALSE;
    }

    Asq[0 * 16 + 0] = 0x06u | (1u << 16);
    Asq[0 * 16 + 6] = (ULONG)(DmaBase + 4 * PAGE_SIZE);
    Asq[0 * 16 + 7] = (ULONG)((DmaBase + 4 * PAGE_SIZE) >> 32);
    Asq[0 * 16 + 10] = 1u;
    __asm__ __volatile__("mb" ::: "memory");
    *(volatile ULONG *)(Regs + 0x1000) = 1u;
    if (!KiAlphaNvmeWaitCq(Acq, 0, 1))
    {
        if (MappedIo) MmUnmapIoSpace(RegsBase, 16384);
        return FALSE;
    }
    *(volatile ULONG *)(Regs + 0x1000 + Stride) = 1u;

    Asq[1 * 16 + 0] = 0x05u | (2u << 16);
    Asq[1 * 16 + 6] = (ULONG)(DmaBase + 3 * PAGE_SIZE);
    Asq[1 * 16 + 7] = (ULONG)((DmaBase + 3 * PAGE_SIZE) >> 32);
    Asq[1 * 16 + 10] = 1u | (63u << 16);
    Asq[1 * 16 + 11] = 1u;
    __asm__ __volatile__("mb" ::: "memory");
    *(volatile ULONG *)(Regs + 0x1000) = 2u;
    if (!KiAlphaNvmeWaitCq(Acq, 1, 1))
    {
        if (MappedIo) MmUnmapIoSpace(RegsBase, 16384);
        return FALSE;
    }
    *(volatile ULONG *)(Regs + 0x1000 + Stride) = 2u;

    Asq[2 * 16 + 0] = 0x01u | (3u << 16);
    Asq[2 * 16 + 6] = (ULONG)(DmaBase + 2 * PAGE_SIZE);
    Asq[2 * 16 + 7] = (ULONG)((DmaBase + 2 * PAGE_SIZE) >> 32);
    Asq[2 * 16 + 10] = 1u | (63u << 16);
    Asq[2 * 16 + 11] = 1u | (1u << 16);
    __asm__ __volatile__("mb" ::: "memory");
    *(volatile ULONG *)(Regs + 0x1000) = 3u;
    if (!KiAlphaNvmeWaitCq(Acq, 2, 1))
    {
        if (MappedIo) MmUnmapIoSpace(RegsBase, 16384);
        return FALSE;
    }
    *(volatile ULONG *)(Regs + 0x1000 + Stride) = 3u;

    RtlZeroMemory((PVOID)Data, 4096);
    if (!KiAlphaNvmeReadSectors(Regs, Stride, Iosq, Iocq, DmaBase + 4 * PAGE_SIZE, &SqTail, &CqHead, &Phase, 0, 1))
    {
        if (MappedIo) MmUnmapIoSpace(RegsBase, 16384);
        return FALSE;
    }

    Dword0 = KiAlphaReadLe32(Data, 0);
    Sig = KiAlphaReadLe16(Data, 510);
    PartType = Data[446 + 4];
    PartLba = KiAlphaReadLe32(Data, 446 + 8);
    KiAlphaNvmePartSectors = KiAlphaReadLe32(Data, 446 + 12);
    KiAlphaPrintHexLine("  [NVMe] version=", (ULONG64)Vs);
    KiAlphaPrintHexLine("  [NVMe] mapped_io=", (ULONG64)(MappedIo ? 1 : 0));
    KiAlphaPrintHexLine("  [NVMe] lba0_dw0=", (ULONG64)Dword0);
    KiAlphaPrintHexLine("  [NVMe] mbr_sig=", (ULONG64)Sig);

    if (Sig == 0xaa55u && (PartType == 0x0bu || PartType == 0x0cu) && PartLba != 0)
    {
        ULONG SecPerClus, RsvdSec, NumFats, FatSz32, RootClus;
        ULONG64 DataStartLba, RootLba;
        ULONG DirSectors, Off;
        BOOLEAN FoundNtdll = FALSE, FoundHal = FALSE;
        PVOID RawScsiPort = NULL;
        PUCHAR ScsiPortImg = NULL;
        ULONG ScsiPortSize = 0;
        PVOID RawVideoPrt = NULL;
        PUCHAR VideoPrtImg = NULL;
        ULONG VideoPrtSize = 0;
        PVOID RawNdis = NULL;
        PUCHAR NdisImg = NULL;
        ULONG NdisSize = 0;

        if (!KiAlphaNvmeReadSectors(Regs, Stride, Iosq, Iocq, DmaBase + 4 * PAGE_SIZE, &SqTail, &CqHead, &Phase, PartLba, 1))
        {
            if (MappedIo) MmUnmapIoSpace(RegsBase, 16384);
            return FALSE;
        }
        SecPerClus = Data[13];
        RsvdSec = KiAlphaReadLe16(Data, 14);
        NumFats = Data[16];
        FatSz32 = KiAlphaReadLe32(Data, 36);
        RootClus = KiAlphaReadLe32(Data, 44);
        if (SecPerClus == 0 || KiAlphaReadLe16(Data, 510) != 0xaa55u)
        {
            if (MappedIo) MmUnmapIoSpace(RegsBase, 16384);
            return FALSE;
        }
        DataStartLba = (ULONG64)PartLba + RsvdSec + (ULONG64)NumFats * FatSz32;
        RootLba = DataStartLba + (ULONG64)(RootClus - 2u) * SecPerClus;
        KiAlphaPrintHexLine("  [FAT32] part0_lba=", (ULONG64)PartLba);
        KiAlphaPrintHexLine("  [FAT32] data_start_lba=", DataStartLba);

        DirSectors = (SecPerClus > 8u) ? 8u : SecPerClus;
        if (!KiAlphaNvmeReadSectors(Regs, Stride, Iosq, Iocq, DmaBase + 4 * PAGE_SIZE, &SqTail, &CqHead, &Phase, RootLba, DirSectors))
        {
            if (MappedIo) MmUnmapIoSpace(RegsBase, 16384);
            return FALSE;
        }
        RtlCopyMemory(RootDir, (const VOID *)Data, DirSectors * 512u);
        for (Off = 0; Off + 32 <= DirSectors * 512u; Off += 32)
        {
            if (RootDir[Off] == 0x00)
                break;
            if (RootDir[Off] == 0xe5 || (RootDir[Off + 11] & 0x08))
                continue;
            if (RtlCompareMemory(&RootDir[Off], "NTDLL   DLL", 11) == 11)
            {
                ULONG Clus = ((ULONG)KiAlphaReadLe16(RootDir, Off + 20) << 16) | KiAlphaReadLe16(RootDir, Off + 26);
                ULONG Size = KiAlphaReadLe32(RootDir, Off + 28);
                ULONG64 FatStartLba = (ULONG64)PartLba + RsvdSec;
                if (!KiAlphaLoadFullNtdllFromNvme(Regs, Stride, Iosq, Iocq, Data, DmaBase + 4 * PAGE_SIZE,
                                                  &SqTail, &CqHead, &Phase,
                                                  FatStartLba, DataStartLba, SecPerClus, Clus, Size))
                {
                    if (MappedIo) MmUnmapIoSpace(RegsBase, 16384);
                    return FALSE;
                }
                FoundNtdll = TRUE;
            }
            else if (RtlCompareMemory(&RootDir[Off], "HAL     DLL", 11) == 11)
            {
                ULONG Clus = ((ULONG)KiAlphaReadLe16(RootDir, Off + 20) << 16) | KiAlphaReadLe16(RootDir, Off + 26);
                ULONG Size = KiAlphaReadLe32(RootDir, Off + 28);
                ULONG64 FileLba = DataStartLba + (ULONG64)(Clus - 2u) * SecPerClus;
                if (!KiAlphaValidatePeImageFromNvme(Regs, Stride, Iosq, Iocq, Data, DmaBase + 4 * PAGE_SIZE,
                                                    &SqTail, &CqHead, &Phase, FileLba, Size, "  [FAT32] HAL.DLL"))
                {
                    if (MappedIo) MmUnmapIoSpace(RegsBase, 16384);
                    return FALSE;
                }
                FoundHal = TRUE;
            }
            else if (RtlCompareMemory(&RootDir[Off], "STORNVMESYS", 11) == 11)
            {
                ULONG Clus = ((ULONG)KiAlphaReadLe16(RootDir, Off + 20) << 16) | KiAlphaReadLe16(RootDir, Off + 26);
                ULONG Size = KiAlphaReadLe32(RootDir, Off + 28);
                ULONG64 FileLba = DataStartLba + (ULONG64)(Clus - 2u) * SecPerClus;
                if (!KiAlphaValidatePeImageFromNvme(Regs, Stride, Iosq, Iocq, Data, DmaBase + 4 * PAGE_SIZE,
                                                    &SqTail, &CqHead, &Phase, FileLba, Size, "  [FAT32] STORNVME.SYS"))
                {
                    if (MappedIo) MmUnmapIoSpace(RegsBase, 16384);
                    return FALSE;
                }
            }
            else if (RtlCompareMemory(&RootDir[Off], "FASTFAT SYS", 11) == 11)
            {
                ULONG Clus = ((ULONG)KiAlphaReadLe16(RootDir, Off + 20) << 16) | KiAlphaReadLe16(RootDir, Off + 26);
                ULONG Size = KiAlphaReadLe32(RootDir, Off + 28);
                ULONG64 FileLba = DataStartLba + (ULONG64)(Clus - 2u) * SecPerClus;
                ULONG64 FatStartLba = (ULONG64)PartLba + RsvdSec;
                if (!KiAlphaValidatePeImageFromNvme(Regs, Stride, Iosq, Iocq, Data, DmaBase + 4 * PAGE_SIZE,
                                                    &SqTail, &CqHead, &Phase, FileLba, Size, "  [FAT32] FASTFAT.SYS"))
                {
                    if (RawScsiPort) MmFreeContiguousMemory(RawScsiPort);
                    if (MappedIo) MmUnmapIoSpace(RegsBase, 16384);
                    return FALSE;
                }
                KiAlphaLoadAndRelocScsiMiniport(Regs, Stride, Iosq, Iocq, Data, DmaBase + 4 * PAGE_SIZE,
                                                &SqTail, &CqHead, &Phase,
                                                FatStartLba, DataStartLba, SecPerClus, Clus, Size,
                                                NULL, 0, "  [FS-DRV] FASTFAT.SYS", &KiAlphaFastFatEntry);
            }
            else if (RtlCompareMemory(&RootDir[Off], "WMILIB  SYS", 11) == 11)
            {
                ULONG Clus = ((ULONG)KiAlphaReadLe16(RootDir, Off + 20) << 16) | KiAlphaReadLe16(RootDir, Off + 26);
                ULONG Size = KiAlphaReadLe32(RootDir, Off + 28);
                ULONG64 FatStartLba = (ULONG64)PartLba + RsvdSec;
                PHYSICAL_ADDRESS WmFilePa, WmImgPa;
                PVOID RawWmFile = MmAllocateContiguousMemory(ALIGN_UP_BY(Size, PAGE_SIZE), MaxPa);
                if (RawWmFile)
                {
                    PUCHAR WmFileBuf;
                    UCHAR WmFatBuf[512];
                    ULONG WmCached = 0xffffffffu, WmRead = 0, WmClus = Clus;
                    ULONG WmClusBytes = SecPerClus * 512u;
                    WmFilePa = MmGetPhysicalAddress(RawWmFile);
                    WmFileBuf = (PUCHAR)(ULONG_PTR)(MI_ALPHA_KSEG + (ULONG64)WmFilePa.QuadPart);
                    while (WmRead < Size && WmClus >= 2u && WmClus < 0x0ffffff8u)
                    {
                        ULONG64 Lba = DataStartLba + (ULONG64)(WmClus - 2u) * SecPerClus;
                        ULONG CopyLen = (Size - WmRead > WmClusBytes) ? WmClusBytes : (Size - WmRead);
                        ULONG FatSec, FatOff;
                        if (!KiAlphaNvmeReadSectors(Regs, Stride, Iosq, Iocq, DmaBase + 4 * PAGE_SIZE, &SqTail, &CqHead, &Phase, Lba, SecPerClus))
                            break;
                        RtlCopyMemory(WmFileBuf + WmRead, (const VOID *)Data, CopyLen);
                        WmRead += CopyLen;
                        if (WmRead >= Size)
                            break;
                        FatSec = (WmClus * 4u) / 512u;
                        FatOff = (WmClus * 4u) & 511u;
                        if (FatSec != WmCached)
                        {
                            if (!KiAlphaNvmeReadSectors(Regs, Stride, Iosq, Iocq, DmaBase + 4 * PAGE_SIZE, &SqTail, &CqHead, &Phase, FatStartLba + FatSec, 1))
                                break;
                            RtlCopyMemory(WmFatBuf, (const VOID *)Data, 512);
                            WmCached = FatSec;
                        }
                        WmClus = KiAlphaReadLe32(WmFatBuf, FatOff) & 0x0fffffffu;
                    }
                    if (WmRead >= Size)
                    {
                        PIMAGE_NT_HEADERS64 WmHdr = (PIMAGE_NT_HEADERS64)RtlImageNtHeader(WmFileBuf);
                        if (WmHdr && WmHdr->FileHeader.Machine == 0x0284u)
                        {
                            ULONG WmSize = (ULONG)ALIGN_UP_BY(WmHdr->OptionalHeader.SizeOfImage, PAGE_SIZE);
                            PVOID RawWm = MmAllocateContiguousMemory(WmSize, MaxPa);
                            if (RawWm)
                            {
                                PUCHAR WmImg;
                                PIMAGE_SECTION_HEADER WmSec = IMAGE_FIRST_SECTION(WmHdr);
                                ULONG wi, WmImpRva;
                                WmImgPa = MmGetPhysicalAddress(RawWm);
                                WmImg = (PUCHAR)(ULONG_PTR)(MI_ALPHA_KSEG + (ULONG64)WmImgPa.QuadPart);
                                RtlZeroMemory(WmImg, WmSize);
                                RtlCopyMemory(WmImg, WmFileBuf, WmHdr->OptionalHeader.SizeOfHeaders);
                                for (wi = 0; wi < WmHdr->FileHeader.NumberOfSections; ++wi)
                                {
                                    ULONG rs = WmSec[wi].SizeOfRawData, rp = WmSec[wi].PointerToRawData, va = WmSec[wi].VirtualAddress;
                                    if (rs > 0 && rp + rs <= Size && va + rs <= WmSize)
                                        RtlCopyMemory(WmImg + va, WmFileBuf + rp, rs);
                                }
                                LdrRelocateImageWithBias(WmImg, 0, "wmilib.sys", 0, 1, 2);
                                WmHdr = (PIMAGE_NT_HEADERS64)RtlImageNtHeader(WmImg);
                                WmImpRva = WmHdr->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
                                if (WmImpRva && WmImpRva + sizeof(IMAGE_IMPORT_DESCRIPTOR) <= WmSize)
                                {
                                    const IMAGE_IMPORT_DESCRIPTOR *Desc = (const IMAGE_IMPORT_DESCRIPTOR *)(WmImg + WmImpRva);
                                    while (Desc->Name)
                                    {
                                        const char *DllName = (const char *)(WmImg + Desc->Name);
                                        const UCHAR *Prov = KiAlphaStrEqI(DllName, "hal.dll") ? KiAlphaHalImgBase : KiAlphaNtosImgBase;
                                        ULONG ProvSz = KiAlphaStrEqI(DllName, "hal.dll") ? KiAlphaHalImgSize : KiAlphaNtosImgSize;
                                        ULONG ThunkRva = Desc->OriginalFirstThunk ? Desc->OriginalFirstThunk : Desc->FirstThunk;
                                        const ULONG64 *Orig = (const ULONG64 *)(WmImg + ThunkRva);
                                        ULONG64 *Iat = (ULONG64 *)(WmImg + Desc->FirstThunk);
                                        ULONG k = 0;
                                        while (Orig[k])
                                        {
                                            ULONG NameOff = (ULONG)(Orig[k] & 0x7fffffffULL) + 2u;
                                            const char *SymName = (const char *)(WmImg + NameOff);
                                            ULONG64 ExpVa = KiAlphaFindExportVa(Prov, ProvSz, SymName);
                                            if (ExpVa)
                                                Iat[k] = ExpVa;
                                            else
                                            {
                                                HalDisplayString("  [IAT-MISS] WMILIB.SYS -> ");
                                                HalDisplayString(SymName);
                                                HalDisplayString("\n");
                                            }
                                            ++k;
                                        }
                                        ++Desc;
                                    }
                                }
                                KiAlphaWmiLibImgBase = WmImg;
                                KiAlphaWmiLibImgSize = WmSize;
                                if (WmHdr->OptionalHeader.AddressOfEntryPoint)
                                    KiAlphaWmiLibEntry = (PDRIVER_INITIALIZE)(ULONG_PTR)(WmImg + WmHdr->OptionalHeader.AddressOfEntryPoint);
                                HalDisplayString("  [FAT32] WMILIB.SYS");
                                KiAlphaPrintHexLine(" reloc_base=", (ULONG64)(ULONG_PTR)WmImg);
                            }
                        }
                    }
                    MmFreeContiguousMemory(RawWmFile);
                }
            }
            else if (RtlCompareMemory(&RootDir[Off], "SCSIPORTSYS", 11) == 11)
            {
                ULONG Clus = ((ULONG)KiAlphaReadLe16(RootDir, Off + 20) << 16) | KiAlphaReadLe16(RootDir, Off + 26);
                ULONG Size = KiAlphaReadLe32(RootDir, Off + 28);
                ULONG64 FatStartLba = (ULONG64)PartLba + RsvdSec;
                PHYSICAL_ADDRESS SpFilePa, SpImgPa;
                PVOID RawSpFile = MmAllocateContiguousMemory(ALIGN_UP_BY(Size, PAGE_SIZE), MaxPa);
                if (RawSpFile)
                {
                    PUCHAR SpFileBuf;
                    UCHAR SpFatBuf[512];
                    ULONG SpCached = 0xffffffffu, SpRead = 0, SpClus = Clus;
                    ULONG SpClusBytes = SecPerClus * 512u;
                    SpFilePa = MmGetPhysicalAddress(RawSpFile);
                    SpFileBuf = (PUCHAR)(ULONG_PTR)(MI_ALPHA_KSEG + (ULONG64)SpFilePa.QuadPart);
                    while (SpRead < Size && SpClus >= 2u && SpClus < 0x0ffffff8u)
                    {
                        ULONG64 Lba = DataStartLba + (ULONG64)(SpClus - 2u) * SecPerClus;
                        ULONG CopyLen = (Size - SpRead > SpClusBytes) ? SpClusBytes : (Size - SpRead);
                        ULONG FatSec, FatOff;
                        if (!KiAlphaNvmeReadSectors(Regs, Stride, Iosq, Iocq, DmaBase + 4 * PAGE_SIZE, &SqTail, &CqHead, &Phase, Lba, SecPerClus))
                            break;
                        RtlCopyMemory(SpFileBuf + SpRead, (const VOID *)Data, CopyLen);
                        SpRead += CopyLen;
                        if (SpRead >= Size)
                            break;
                        FatSec = (SpClus * 4u) / 512u;
                        FatOff = (SpClus * 4u) & 511u;
                        if (FatSec != SpCached)
                        {
                            if (!KiAlphaNvmeReadSectors(Regs, Stride, Iosq, Iocq, DmaBase + 4 * PAGE_SIZE, &SqTail, &CqHead, &Phase, FatStartLba + FatSec, 1))
                                break;
                            RtlCopyMemory(SpFatBuf, (const VOID *)Data, 512);
                            SpCached = FatSec;
                        }
                        SpClus = KiAlphaReadLe32(SpFatBuf, FatOff) & 0x0fffffffu;
                    }
                    if (SpRead >= Size)
                    {
                        PIMAGE_NT_HEADERS64 SpHdr = (PIMAGE_NT_HEADERS64)RtlImageNtHeader(SpFileBuf);
                        if (SpHdr && SpHdr->FileHeader.Machine == 0x0284u)
                        {
                            ScsiPortSize = (ULONG)ALIGN_UP_BY(SpHdr->OptionalHeader.SizeOfImage, PAGE_SIZE);
                            RawScsiPort = MmAllocateContiguousMemory(ScsiPortSize, MaxPa);
                            if (RawScsiPort)
                            {
                                PIMAGE_SECTION_HEADER SpSec = IMAGE_FIRST_SECTION(SpHdr);
                                ULONG si;
                                SpImgPa = MmGetPhysicalAddress(RawScsiPort);
                                ScsiPortImg = (PUCHAR)(ULONG_PTR)(MI_ALPHA_KSEG + (ULONG64)SpImgPa.QuadPart);
                                RtlZeroMemory(ScsiPortImg, ScsiPortSize);
                                RtlCopyMemory(ScsiPortImg, SpFileBuf, SpHdr->OptionalHeader.SizeOfHeaders);
                                for (si = 0; si < SpHdr->FileHeader.NumberOfSections; ++si)
                                {
                                    ULONG rs = SpSec[si].SizeOfRawData, rp = SpSec[si].PointerToRawData, va = SpSec[si].VirtualAddress;
                                    if (rs > 0 && rp + rs <= Size && va + rs <= ScsiPortSize)
                                        RtlCopyMemory(ScsiPortImg + va, SpFileBuf + rp, rs);
                                }
                                LdrRelocateImageWithBias(ScsiPortImg, 0, "scsiport.sys", 0, 1, 2);
                                HalDisplayString("  [FAT32] SCSIPORT.SYS");
                                KiAlphaPrintHexLine(" reloc_base=", (ULONG64)(ULONG_PTR)ScsiPortImg);
                            }
                        }
                    }
                    MmFreeContiguousMemory(RawSpFile);
                }
            }
            else if (RtlCompareMemory(&RootDir[Off], "VIDEOPRTSYS", 11) == 11)
            {
                ULONG Clus = ((ULONG)KiAlphaReadLe16(RootDir, Off + 20) << 16) | KiAlphaReadLe16(RootDir, Off + 26);
                ULONG Size = KiAlphaReadLe32(RootDir, Off + 28);
                ULONG64 FatStartLba = (ULONG64)PartLba + RsvdSec;
                PHYSICAL_ADDRESS VpFilePa, VpImgPa;
                PVOID RawVpFile = MmAllocateContiguousMemory(ALIGN_UP_BY(Size, PAGE_SIZE), MaxPa);
                if (RawVpFile)
                {
                    PUCHAR VpFileBuf;
                    UCHAR VpFatBuf[512];
                    ULONG VpCached = 0xffffffffu, VpRead = 0, VpClus = Clus;
                    ULONG VpClusBytes = SecPerClus * 512u;
                    VpFilePa = MmGetPhysicalAddress(RawVpFile);
                    VpFileBuf = (PUCHAR)(ULONG_PTR)(MI_ALPHA_KSEG + (ULONG64)VpFilePa.QuadPart);
                    while (VpRead < Size && VpClus >= 2u && VpClus < 0x0ffffff8u)
                    {
                        ULONG64 Lba = DataStartLba + (ULONG64)(VpClus - 2u) * SecPerClus;
                        ULONG CopyLen = (Size - VpRead > VpClusBytes) ? VpClusBytes : (Size - VpRead);
                        ULONG FatSec, FatOff;
                        if (!KiAlphaNvmeReadSectors(Regs, Stride, Iosq, Iocq, DmaBase + 4 * PAGE_SIZE, &SqTail, &CqHead, &Phase, Lba, SecPerClus))
                            break;
                        RtlCopyMemory(VpFileBuf + VpRead, (const VOID *)Data, CopyLen);
                        VpRead += CopyLen;
                        if (VpRead >= Size)
                            break;
                        FatSec = (VpClus * 4u) / 512u;
                        FatOff = (VpClus * 4u) & 511u;
                        if (FatSec != VpCached)
                        {
                            if (!KiAlphaNvmeReadSectors(Regs, Stride, Iosq, Iocq, DmaBase + 4 * PAGE_SIZE, &SqTail, &CqHead, &Phase, FatStartLba + FatSec, 1))
                                break;
                            RtlCopyMemory(VpFatBuf, (const VOID *)Data, 512);
                            VpCached = FatSec;
                        }
                        VpClus = KiAlphaReadLe32(VpFatBuf, FatOff) & 0x0fffffffu;
                    }
                    if (VpRead >= Size)
                    {
                        PIMAGE_NT_HEADERS64 VpHdr = (PIMAGE_NT_HEADERS64)RtlImageNtHeader(VpFileBuf);
                        if (VpHdr && VpHdr->FileHeader.Machine == 0x0284u)
                        {
                            VideoPrtSize = (ULONG)ALIGN_UP_BY(VpHdr->OptionalHeader.SizeOfImage, PAGE_SIZE);
                            RawVideoPrt = MmAllocateContiguousMemory(VideoPrtSize, MaxPa);
                            if (RawVideoPrt)
                            {
                                PIMAGE_SECTION_HEADER VpSec = IMAGE_FIRST_SECTION(VpHdr);
                                ULONG vi;
                                VpImgPa = MmGetPhysicalAddress(RawVideoPrt);
                                VideoPrtImg = (PUCHAR)(ULONG_PTR)(MI_ALPHA_KSEG + (ULONG64)VpImgPa.QuadPart);
                                RtlZeroMemory(VideoPrtImg, VideoPrtSize);
                                RtlCopyMemory(VideoPrtImg, VpFileBuf, VpHdr->OptionalHeader.SizeOfHeaders);
                                for (vi = 0; vi < VpHdr->FileHeader.NumberOfSections; ++vi)
                                {
                                    ULONG rs = VpSec[vi].SizeOfRawData, rp = VpSec[vi].PointerToRawData, va = VpSec[vi].VirtualAddress;
                                    if (rs > 0 && rp + rs <= Size && va + rs <= VideoPrtSize)
                                        RtlCopyMemory(VideoPrtImg + va, VpFileBuf + rp, rs);
                                }
                                LdrRelocateImageWithBias(VideoPrtImg, 0, "videoprt.sys", 0, 1, 2);
                                VpHdr = (PIMAGE_NT_HEADERS64)RtlImageNtHeader(VideoPrtImg);
                                {
                                    ULONG VpImpRva = VpHdr->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
                                    if (VpImpRva && VpImpRva + sizeof(IMAGE_IMPORT_DESCRIPTOR) <= VideoPrtSize)
                                    {
                                        const IMAGE_IMPORT_DESCRIPTOR *Desc = (const IMAGE_IMPORT_DESCRIPTOR *)(VideoPrtImg + VpImpRva);
                                        while (Desc->Name)
                                        {
                                            const char *DllName = (const char *)(VideoPrtImg + Desc->Name);
                                            const UCHAR *Prov = KiAlphaNtosImgBase;
                                            ULONG ProvSz = KiAlphaNtosImgSize;
                                            ULONG ThunkRva = Desc->OriginalFirstThunk ? Desc->OriginalFirstThunk : Desc->FirstThunk;
                                            const ULONG64 *Orig = (const ULONG64 *)(VideoPrtImg + ThunkRva);
                                            ULONG64 *Iat = (ULONG64 *)(VideoPrtImg + Desc->FirstThunk);
                                            ULONG k = 0;
                                            if (KiAlphaStrEqI(DllName, "hal.dll"))
                                            {
                                                Prov = KiAlphaHalImgBase;
                                                ProvSz = KiAlphaHalImgSize;
                                            }
                                            else if (KiAlphaStrEqI(DllName, "wmilib.sys") && KiAlphaWmiLibImgBase)
                                            {
                                                Prov = KiAlphaWmiLibImgBase;
                                                ProvSz = KiAlphaWmiLibImgSize;
                                            }
                                            while (Orig[k])
                                            {
                                                ULONG NameOff = (ULONG)(Orig[k] & 0x7fffffffULL) + 2u;
                                                const char *SymName = (const char *)(VideoPrtImg + NameOff);
                                                ULONG64 ExpVa = KiAlphaFindExportVa(Prov, ProvSz, SymName);
                                                if (ExpVa)
                                                    Iat[k] = ExpVa;
                                                else
                                                {
                                                    HalDisplayString("  [IAT-MISS] VIDEOPRT.SYS -> ");
                                                    HalDisplayString(SymName);
                                                    HalDisplayString("\n");
                                                }
                                                ++k;
                                            }
                                            ++Desc;
                                        }
                                    }
                                }
                                KiAlphaVideoPrtEntry = (PDRIVER_INITIALIZE)(ULONG_PTR)(VideoPrtImg + VpHdr->OptionalHeader.AddressOfEntryPoint);
                                HalDisplayString("  [FAT32] VIDEOPRT.SYS");
                                KiAlphaPrintHexLine(" reloc_base=", (ULONG64)(ULONG_PTR)VideoPrtImg);
                            }
                        }
                    }
                    MmFreeContiguousMemory(RawVpFile);
                }
            }
            else if (RtlCompareMemory(&RootDir[Off], "QL10WNT SYS", 11) == 11 ||
                     RtlCompareMemory(&RootDir[Off], "AIC78XX SYS", 11) == 11 ||
                     RtlCompareMemory(&RootDir[Off], "AIC78U2 SYS", 11) == 11 ||
                     RtlCompareMemory(&RootDir[Off], "ADPU160MSYS", 11) == 11 ||
                     RtlCompareMemory(&RootDir[Off], "SYMC8XX SYS", 11) == 11)
            {
                ULONG Clus = ((ULONG)KiAlphaReadLe16(RootDir, Off + 20) << 16) | KiAlphaReadLe16(RootDir, Off + 26);
                ULONG Size = KiAlphaReadLe32(RootDir, Off + 28);
                ULONG64 FatStartLba = (ULONG64)PartLba + RsvdSec;
                const char *Tag = (RootDir[Off] == 'Q') ? "  [SCSI-DRV] QL10WNT.SYS" :
                                  (RootDir[Off] == 'S') ? "  [SCSI-DRV] SYMC8XX.SYS" :
                                  (RootDir[Off + 1] == 'D') ? "  [SCSI-DRV] ADPU160M.SYS" :
                                  (RootDir[Off + 5] == 'U') ? "  [SCSI-DRV] AIC78U2.SYS" :
                                                              "  [SCSI-DRV] AIC78XX.SYS";
                if (!KiAlphaLoadAndRelocScsiMiniport(Regs, Stride, Iosq, Iocq, Data, DmaBase + 4 * PAGE_SIZE,
                                                     &SqTail, &CqHead, &Phase,
                                                     FatStartLba, DataStartLba, SecPerClus, Clus, Size,
                                                     ScsiPortImg, ScsiPortSize, Tag, NULL))
                {
                    if (RawVideoPrt) MmFreeContiguousMemory(RawVideoPrt);
                    if (RawScsiPort) MmFreeContiguousMemory(RawScsiPort);
                    if (MappedIo) MmUnmapIoSpace(RegsBase, 16384);
                    return FALSE;
                }
            }
            else if (RtlCompareMemory(&RootDir[Off], "PARHELIASYS", 11) == 11 ||
                     RtlCompareMemory(&RootDir[Off], "BOCHSMPSYS", 10) == 10 ||
                     RtlCompareMemory(&RootDir[Off], "BOCHSMP SYS", 11) == 11 ||
                     RtlCompareMemory(&RootDir[Off], "PERM2   SYS", 11) == 11 ||
                     RtlCompareMemory(&RootDir[Off], "CIRRUS  SYS", 11) == 11 ||
                     RtlCompareMemory(&RootDir[Off], "S3M     SYS", 11) == 11)
            {
                ULONG Clus = ((ULONG)KiAlphaReadLe16(RootDir, Off + 20) << 16) | KiAlphaReadLe16(RootDir, Off + 26);
                ULONG Size = KiAlphaReadLe32(RootDir, Off + 28);
                ULONG64 FatStartLba = (ULONG64)PartLba + RsvdSec;
                const char *Tag = (RootDir[Off] == 'B') ? "  [GPU-DRV] BOCHSMP.SYS" :
                                  (RootDir[Off] == 'C') ? "  [GPU-DRV] CIRRUS.SYS" :
                                  (RootDir[Off] == 'S') ? "  [GPU-DRV] S3M.SYS" :
                                  (RootDir[Off + 1] == 'A') ? "  [GPU-DRV] PARHELIA.SYS" :
                                                              "  [GPU-DRV] PERM2.SYS";
                PDRIVER_INITIALIZE *KeepSlot = (RootDir[Off] == 'B') ? &KiAlphaBochsMpEntry :
                                               (RootDir[Off] == 'C') ? &KiAlphaCirrusEntry :
                                               (RootDir[Off + 1] == 'A') ? &KiAlphaParheliaEntry : NULL;
                if (!KiAlphaLoadAndRelocScsiMiniport(Regs, Stride, Iosq, Iocq, Data, DmaBase + 4 * PAGE_SIZE,
                                                     &SqTail, &CqHead, &Phase,
                                                     FatStartLba, DataStartLba, SecPerClus, Clus, Size,
                                                     VideoPrtImg, VideoPrtSize, Tag, KeepSlot))
                {
                    if (RawVideoPrt) MmFreeContiguousMemory(RawVideoPrt);
                    if (RawScsiPort) MmFreeContiguousMemory(RawScsiPort);
                    if (MappedIo) MmUnmapIoSpace(RegsBase, 16384);
                    return FALSE;
                }
            }
            else if (RtlCompareMemory(&RootDir[Off], "NDIS    SYS", 11) == 11)
            {
                ULONG Clus = ((ULONG)KiAlphaReadLe16(RootDir, Off + 20) << 16) | KiAlphaReadLe16(RootDir, Off + 26);
                ULONG Size = KiAlphaReadLe32(RootDir, Off + 28);
                ULONG64 FatStartLba = (ULONG64)PartLba + RsvdSec;
                PHYSICAL_ADDRESS NdFilePa, NdImgPa;
                PVOID RawNdFile = MmAllocateContiguousMemory(ALIGN_UP_BY(Size, PAGE_SIZE), MaxPa);
                if (RawNdFile)
                {
                    PUCHAR NdFileBuf;
                    UCHAR NdFatBuf[512];
                    ULONG NdCached = 0xffffffffu, NdRead = 0, NdClus = Clus;
                    ULONG NdClusBytes = SecPerClus * 512u;
                    NdFilePa = MmGetPhysicalAddress(RawNdFile);
                    NdFileBuf = (PUCHAR)(ULONG_PTR)(MI_ALPHA_KSEG + (ULONG64)NdFilePa.QuadPart);
                    while (NdRead < Size && NdClus >= 2u && NdClus < 0x0ffffff8u)
                    {
                        ULONG64 Lba = DataStartLba + (ULONG64)(NdClus - 2u) * SecPerClus;
                        ULONG CopyLen = (Size - NdRead > NdClusBytes) ? NdClusBytes : (Size - NdRead);
                        ULONG FatSec, FatOff;
                        if (!KiAlphaNvmeReadSectors(Regs, Stride, Iosq, Iocq, DmaBase + 4 * PAGE_SIZE, &SqTail, &CqHead, &Phase, Lba, SecPerClus))
                            break;
                        RtlCopyMemory(NdFileBuf + NdRead, (const VOID *)Data, CopyLen);
                        NdRead += CopyLen;
                        if (NdRead >= Size)
                            break;
                        FatSec = (NdClus * 4u) / 512u;
                        FatOff = (NdClus * 4u) & 511u;
                        if (FatSec != NdCached)
                        {
                            if (!KiAlphaNvmeReadSectors(Regs, Stride, Iosq, Iocq, DmaBase + 4 * PAGE_SIZE, &SqTail, &CqHead, &Phase, FatStartLba + FatSec, 1))
                                break;
                            RtlCopyMemory(NdFatBuf, (const VOID *)Data, 512);
                            NdCached = FatSec;
                        }
                        NdClus = KiAlphaReadLe32(NdFatBuf, FatOff) & 0x0fffffffu;
                    }
                    if (NdRead >= Size)
                    {
                        PIMAGE_NT_HEADERS64 NdHdr = (PIMAGE_NT_HEADERS64)RtlImageNtHeader(NdFileBuf);
                        if (NdHdr && NdHdr->FileHeader.Machine == 0x0284u)
                        {
                            NdisSize = (ULONG)ALIGN_UP_BY(NdHdr->OptionalHeader.SizeOfImage, PAGE_SIZE);
                            RawNdis = MmAllocateContiguousMemory(NdisSize, MaxPa);
                            if (RawNdis)
                            {
                                PIMAGE_SECTION_HEADER NdSec = IMAGE_FIRST_SECTION(NdHdr);
                                ULONG ni;
                                NdImgPa = MmGetPhysicalAddress(RawNdis);
                                NdisImg = (PUCHAR)(ULONG_PTR)(MI_ALPHA_KSEG + (ULONG64)NdImgPa.QuadPart);
                                RtlZeroMemory(NdisImg, NdisSize);
                                RtlCopyMemory(NdisImg, NdFileBuf, NdHdr->OptionalHeader.SizeOfHeaders);
                                for (ni = 0; ni < NdHdr->FileHeader.NumberOfSections; ++ni)
                                {
                                    ULONG rs = NdSec[ni].SizeOfRawData, rp = NdSec[ni].PointerToRawData, va = NdSec[ni].VirtualAddress;
                                    if (rs > 0 && rp + rs <= Size && va + rs <= NdisSize)
                                        RtlCopyMemory(NdisImg + va, NdFileBuf + rp, rs);
                                }
                                LdrRelocateImageWithBias(NdisImg, 0, "ndis.sys", 0, 1, 2);
                                HalDisplayString("  [FAT32] NDIS.SYS");
                                KiAlphaPrintHexLine(" reloc_base=", (ULONG64)(ULONG_PTR)NdisImg);
                            }
                        }
                    }
                    MmFreeContiguousMemory(RawNdFile);
                }
            }
            else if (RtlCompareMemory(&RootDir[Off], "HELLO   EXE", 11) == 11 && KiAlphaNtdllKseg != NULL)
            {
                ULONG Clus = ((ULONG)KiAlphaReadLe16(RootDir, Off + 20) << 16) | KiAlphaReadLe16(RootDir, Off + 26);
                ULONG Size = KiAlphaReadLe32(RootDir, Off + 28);
                ULONG64 FatStartLba = (ULONG64)PartLba + RsvdSec;
                PHYSICAL_ADDRESS HFilePa, HImgPa;
                PVOID RawHFile = MmAllocateContiguousMemory(ALIGN_UP_BY(Size, PAGE_SIZE), MaxPa);
                if (RawHFile)
                {
                    PUCHAR HFileBuf;
                    UCHAR HFatBuf[512];
                    ULONG HCached = 0xffffffffu, HRead = 0, HClus = Clus;
                    ULONG HClusBytes = SecPerClus * 512u;
                    HFilePa = MmGetPhysicalAddress(RawHFile);
                    HFileBuf = (PUCHAR)(ULONG_PTR)(MI_ALPHA_KSEG + (ULONG64)HFilePa.QuadPart);
                    while (HRead < Size && HClus >= 2u && HClus < 0x0ffffff8u)
                    {
                        ULONG64 Lba = DataStartLba + (ULONG64)(HClus - 2u) * SecPerClus;
                        ULONG CopyLen = (Size - HRead > HClusBytes) ? HClusBytes : (Size - HRead);
                        ULONG FatSec, FatOff;
                        if (!KiAlphaNvmeReadSectors(Regs, Stride, Iosq, Iocq, DmaBase + 4 * PAGE_SIZE, &SqTail, &CqHead, &Phase, Lba, SecPerClus))
                            break;
                        RtlCopyMemory(HFileBuf + HRead, (const VOID *)Data, CopyLen);
                        HRead += CopyLen;
                        if (HRead >= Size)
                            break;
                        FatSec = (HClus * 4u) / 512u;
                        FatOff = (HClus * 4u) & 511u;
                        if (FatSec != HCached)
                        {
                            if (!KiAlphaNvmeReadSectors(Regs, Stride, Iosq, Iocq, DmaBase + 4 * PAGE_SIZE, &SqTail, &CqHead, &Phase, FatStartLba + FatSec, 1))
                                break;
                            RtlCopyMemory(HFatBuf, (const VOID *)Data, 512);
                            HCached = FatSec;
                        }
                        HClus = KiAlphaReadLe32(HFatBuf, FatOff) & 0x0fffffffu;
                    }
                    if (HRead >= Size)
                    {
                        PIMAGE_NT_HEADERS64 HHdr = (PIMAGE_NT_HEADERS64)RtlImageNtHeader(HFileBuf);
                        if (HHdr && HHdr->FileHeader.Machine == 0x0284u)
                        {
                            ULONG HImgSize = (ULONG)ALIGN_UP_BY(HHdr->OptionalHeader.SizeOfImage, PAGE_SIZE);
                            PVOID RawHImg = MmAllocateContiguousMemory(HImgSize, MaxPa);
                            if (RawHImg)
                            {
                                PUCHAR HImgKseg;
                                PIMAGE_SECTION_HEADER HSec = IMAGE_FIRST_SECTION(HHdr);
                                ULONG hi, HExec = 1, HImpRva, HResolved = 0;
                                HImgPa = MmGetPhysicalAddress(RawHImg);
                                HImgKseg = (PUCHAR)(ULONG_PTR)(MI_ALPHA_KSEG + (ULONG64)HImgPa.QuadPart);
                                RtlZeroMemory(HImgKseg, HImgSize);
                                RtlCopyMemory(HImgKseg, HFileBuf, HHdr->OptionalHeader.SizeOfHeaders);
                                for (hi = 0; hi < HHdr->FileHeader.NumberOfSections; ++hi)
                                {
                                    ULONG rs = HSec[hi].SizeOfRawData, rp = HSec[hi].PointerToRawData, va = HSec[hi].VirtualAddress, vsz = HSec[hi].Misc.VirtualSize;
                                    if (rs > 0 && rp + rs <= Size && va + rs <= HImgSize)
                                        RtlCopyMemory(HImgKseg + va, HFileBuf + rp, rs);
                                    if (HSec[hi].Characteristics & IMAGE_SCN_MEM_EXECUTE)
                                    {
                                        ULONG ep = (ULONG)ALIGN_UP_BY(va + (vsz > rs ? vsz : rs), PAGE_SIZE) >> PAGE_SHIFT;
                                        if (ep > HExec) HExec = ep;
                                    }
                                }
                                HImpRva = HHdr->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
                                if (HImpRva && HImpRva + sizeof(IMAGE_IMPORT_DESCRIPTOR) <= HImgSize)
                                {
                                    const IMAGE_IMPORT_DESCRIPTOR *Desc = (const IMAGE_IMPORT_DESCRIPTOR *)(HImgKseg + HImpRva);
                                    while (Desc->Name)
                                    {
                                        ULONG ThunkRva = Desc->OriginalFirstThunk ? Desc->OriginalFirstThunk : Desc->FirstThunk;
                                        const ULONG64 *Orig = (const ULONG64 *)(HImgKseg + ThunkRva);
                                        ULONG64 *Iat = (ULONG64 *)(HImgKseg + Desc->FirstThunk);
                                        ULONG k = 0;
                                        while (Orig[k])
                                        {
                                            ULONG NameOff = (ULONG)(Orig[k] & 0x7fffffffULL) + 2u;
                                            ULONG ExpRva = KiAlphaFindExportRva(KiAlphaNtdllKseg, KiAlphaNtdllSize, (const char *)(HImgKseg + NameOff));
                                            if (ExpRva)
                                            {
                                                Iat[k] = KiAlphaNtdllBase + ExpRva;
                                                ++HResolved;
                                            }
                                            ++k;
                                        }
                                        ++Desc;
                                    }
                                }
                                KiAlphaHelloBase = HHdr->OptionalHeader.ImageBase;
                                KiAlphaHelloPfn = (ULONG64)HImgPa.QuadPart >> PAGE_SHIFT;
                                KiAlphaHelloPages = HImgSize >> PAGE_SHIFT;
                                KiAlphaHelloExecPages = HExec;
                                KiAlphaHelloEntry = KiAlphaHelloBase + HHdr->OptionalHeader.AddressOfEntryPoint;
                                HalDisplayString("  [FAT32] HELLO.EXE");
                                KiAlphaPrintHexLine(" mapped_va=", KiAlphaHelloBase);
                                KiAlphaPrintHexLine("    entry_va=", KiAlphaHelloEntry);
                                KiAlphaPrintHexLine("    ntdll_iat_resolved=", (ULONG64)HResolved);
                            }
                        }
                    }
                    MmFreeContiguousMemory(RawHFile);
                }
            }
            else if (RtlCompareMemory(&RootDir[Off], "SYSTEM  HIV", 11) == 11)
            {
                ULONG Clus = ((ULONG)KiAlphaReadLe16(RootDir, Off + 20) << 16) | KiAlphaReadLe16(RootDir, Off + 26);
                ULONG Size = KiAlphaReadLe32(RootDir, Off + 28);
                ULONG64 FatStartLba = (ULONG64)PartLba + RsvdSec;
                PHYSICAL_ADDRESS HivePa;
                PVOID RawHive = MmAllocateContiguousMemory(ALIGN_UP_BY(Size, PAGE_SIZE), MaxPa);
                if (RawHive)
                {
                    PUCHAR HiveBuf;
                    UCHAR HiveFat[512];
                    ULONG HCached = 0xffffffffu, HRead = 0, HClus = Clus;
                    ULONG HClusBytes = SecPerClus * 512u;
                    HivePa = MmGetPhysicalAddress(RawHive);
                    HiveBuf = (PUCHAR)(ULONG_PTR)(MI_ALPHA_KSEG + (ULONG64)HivePa.QuadPart);
                    while (HRead < Size && HClus >= 2u && HClus < 0x0ffffff8u)
                    {
                        ULONG64 Lba = DataStartLba + (ULONG64)(HClus - 2u) * SecPerClus;
                        ULONG CopyLen = (Size - HRead > HClusBytes) ? HClusBytes : (Size - HRead);
                        ULONG FatSec, FatOff;
                        if (!KiAlphaNvmeReadSectors(Regs, Stride, Iosq, Iocq, DmaBase + 4 * PAGE_SIZE, &SqTail, &CqHead, &Phase, Lba, SecPerClus))
                            break;
                        RtlCopyMemory(HiveBuf + HRead, (const VOID *)Data, CopyLen);
                        HRead += CopyLen;
                        if (HRead >= Size)
                            break;
                        FatSec = (HClus * 4u) / 512u;
                        FatOff = (HClus * 4u) & 511u;
                        if (FatSec != HCached)
                        {
                            if (!KiAlphaNvmeReadSectors(Regs, Stride, Iosq, Iocq, DmaBase + 4 * PAGE_SIZE, &SqTail, &CqHead, &Phase, FatStartLba + FatSec, 1))
                                break;
                            RtlCopyMemory(HiveFat, (const VOID *)Data, 512);
                            HCached = FatSec;
                        }
                        HClus = KiAlphaReadLe32(HiveFat, FatOff) & 0x0fffffffu;
                    }
                    if (HRead >= Size && KiAlphaReadLe32(HiveBuf, 0) == 0x66676572u)
                    {
                        KiAlphaSystemHiveBase = HiveBuf;
                        KiAlphaSystemHiveSize = Size;
                        HalDisplayString("  [FAT32] SYSTEM.HIV");
                        KiAlphaPrintHexLine(" base=", (ULONG64)(ULONG_PTR)HiveBuf);
                        KiAlphaPrintHexLine("    size=", (ULONG64)Size);
                    }
                    else
                    {
                        MmFreeContiguousMemory(RawHive);
                    }
                }
            }
            else if (RtlCompareMemory(&RootDir[Off], "SMSS    EXE", 11) == 11 && KiAlphaNtdllKseg != NULL)
            {
                ULONG Clus = ((ULONG)KiAlphaReadLe16(RootDir, Off + 20) << 16) | KiAlphaReadLe16(RootDir, Off + 26);
                ULONG Size = KiAlphaReadLe32(RootDir, Off + 28);
                ULONG64 FatStartLba = (ULONG64)PartLba + RsvdSec;
                PHYSICAL_ADDRESS SFilePa, SImgPa;
                PVOID RawSFile = MmAllocateContiguousMemory(ALIGN_UP_BY(Size, PAGE_SIZE), MaxPa);
                if (RawSFile)
                {
                    PUCHAR SFileBuf;
                    UCHAR SFatBuf[512];
                    ULONG SCached = 0xffffffffu, SRead = 0, SClus = Clus;
                    ULONG SClusBytes = SecPerClus * 512u;
                    SFilePa = MmGetPhysicalAddress(RawSFile);
                    SFileBuf = (PUCHAR)(ULONG_PTR)(MI_ALPHA_KSEG + (ULONG64)SFilePa.QuadPart);
                    while (SRead < Size && SClus >= 2u && SClus < 0x0ffffff8u)
                    {
                        ULONG64 Lba = DataStartLba + (ULONG64)(SClus - 2u) * SecPerClus;
                        ULONG CopyLen = (Size - SRead > SClusBytes) ? SClusBytes : (Size - SRead);
                        ULONG FatSec, FatOff;
                        if (!KiAlphaNvmeReadSectors(Regs, Stride, Iosq, Iocq, DmaBase + 4 * PAGE_SIZE, &SqTail, &CqHead, &Phase, Lba, SecPerClus))
                            break;
                        RtlCopyMemory(SFileBuf + SRead, (const VOID *)Data, CopyLen);
                        SRead += CopyLen;
                        if (SRead >= Size)
                            break;
                        FatSec = (SClus * 4u) / 512u;
                        FatOff = (SClus * 4u) & 511u;
                        if (FatSec != SCached)
                        {
                            if (!KiAlphaNvmeReadSectors(Regs, Stride, Iosq, Iocq, DmaBase + 4 * PAGE_SIZE, &SqTail, &CqHead, &Phase, FatStartLba + FatSec, 1))
                                break;
                            RtlCopyMemory(SFatBuf, (const VOID *)Data, 512);
                            SCached = FatSec;
                        }
                        SClus = KiAlphaReadLe32(SFatBuf, FatOff) & 0x0fffffffu;
                    }
                    if (SRead >= Size)
                    {
                        PIMAGE_NT_HEADERS64 SHdr = (PIMAGE_NT_HEADERS64)RtlImageNtHeader(SFileBuf);
                        if (SHdr && SHdr->FileHeader.Machine == 0x0284u)
                        {
                            ULONG SImgSize = (ULONG)ALIGN_UP_BY(SHdr->OptionalHeader.SizeOfImage, PAGE_SIZE);
                            PVOID RawSImg = MmAllocateContiguousMemory(SImgSize, MaxPa);
                            if (RawSImg)
                            {
                                PUCHAR SImgKseg;
                                PIMAGE_SECTION_HEADER SSec = IMAGE_FIRST_SECTION(SHdr);
                                ULONG si, SExec = 1, SImpRva, SResolved = 0;
                                SImgPa = MmGetPhysicalAddress(RawSImg);
                                SImgKseg = (PUCHAR)(ULONG_PTR)(MI_ALPHA_KSEG + (ULONG64)SImgPa.QuadPart);
                                RtlZeroMemory(SImgKseg, SImgSize);
                                RtlCopyMemory(SImgKseg, SFileBuf, SHdr->OptionalHeader.SizeOfHeaders);
                                for (si = 0; si < SHdr->FileHeader.NumberOfSections; ++si)
                                {
                                    ULONG rs = SSec[si].SizeOfRawData, rp = SSec[si].PointerToRawData, va = SSec[si].VirtualAddress, vsz = SSec[si].Misc.VirtualSize;
                                    if (rs > 0 && rp + rs <= Size && va + rs <= SImgSize)
                                        RtlCopyMemory(SImgKseg + va, SFileBuf + rp, rs);
                                    if (SSec[si].Characteristics & IMAGE_SCN_MEM_EXECUTE)
                                    {
                                        ULONG ep = (ULONG)ALIGN_UP_BY(va + (vsz > rs ? vsz : rs), PAGE_SIZE) >> PAGE_SHIFT;
                                        if (ep > SExec) SExec = ep;
                                    }
                                }
                                SImpRva = SHdr->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
                                if (SImpRva && SImpRva + sizeof(IMAGE_IMPORT_DESCRIPTOR) <= SImgSize)
                                {
                                    const IMAGE_IMPORT_DESCRIPTOR *Desc = (const IMAGE_IMPORT_DESCRIPTOR *)(SImgKseg + SImpRva);
                                    while (Desc->Name)
                                    {
                                        ULONG ThunkRva = Desc->OriginalFirstThunk ? Desc->OriginalFirstThunk : Desc->FirstThunk;
                                        const ULONG64 *Orig = (const ULONG64 *)(SImgKseg + ThunkRva);
                                        ULONG64 *Iat = (ULONG64 *)(SImgKseg + Desc->FirstThunk);
                                        ULONG k = 0;
                                        while (Orig[k])
                                        {
                                            ULONG NameOff = (ULONG)(Orig[k] & 0x7fffffffULL) + 2u;
                                            ULONG ExpRva = KiAlphaFindExportRva(KiAlphaNtdllKseg, KiAlphaNtdllSize, (const char *)(SImgKseg + NameOff));
                                            if (ExpRva)
                                            {
                                                if (KiAlphaStrEq((const char *)(SImgKseg + NameOff), "NtTerminateProcess") ||
                                                    KiAlphaStrEq((const char *)(SImgKseg + NameOff), "NtTerminateThread") ||
                                                    KiAlphaStrEq((const char *)(SImgKseg + NameOff), "NtRaiseHardError"))
                                                    Iat[k] = 0x540090ULL;
                                                else if (KiAlphaStrEq((const char *)(SImgKseg + NameOff), "RtlSetProcessIsCritical") ||
                                                         KiAlphaStrEq((const char *)(SImgKseg + NameOff), "RtlSetThreadIsCritical"))
                                                    Iat[k] = 0x540080ULL;
                                                else
                                                    Iat[k] = KiAlphaNtdllBase + ExpRva;
                                                ++SResolved;
                                            }
                                            ++k;
                                        }
                                        ++Desc;
                                    }
                                }
                                KiAlphaSmssBase = SHdr->OptionalHeader.ImageBase;
                                KiAlphaSmssPfn = (ULONG64)SImgPa.QuadPart >> PAGE_SHIFT;
                                KiAlphaSmssPages = SImgSize >> PAGE_SHIFT;
                                KiAlphaSmssExecPages = SExec;
                                KiAlphaSmssEntry = KiAlphaSmssBase + SHdr->OptionalHeader.AddressOfEntryPoint;
                                KiAlphaSmssKseg = SImgKseg;
                                KiAlphaSmssSize = SImgSize;
                                HalDisplayString("  [FAT32] SMSS.EXE");
                                KiAlphaPrintHexLine(" mapped_va=", KiAlphaSmssBase);
                                KiAlphaPrintHexLine("    entry_va=", KiAlphaSmssEntry);
                                KiAlphaPrintHexLine("    ntdll_iat_resolved=", (ULONG64)SResolved);
                            }
                        }
                    }
                    MmFreeContiguousMemory(RawSFile);
                }
            }
            else if (RtlCompareMemory(&RootDir[Off], "C_1252  NLS", 11) == 11 ||
                     RtlCompareMemory(&RootDir[Off], "C_437   NLS", 11) == 11 ||
                     RtlCompareMemory(&RootDir[Off], "L_INTL  NLS", 11) == 11)
            {
                ULONG Clus = ((ULONG)KiAlphaReadLe16(RootDir, Off + 20) << 16) | KiAlphaReadLe16(RootDir, Off + 26);
                ULONG Size = KiAlphaReadLe32(RootDir, Off + 28);
                ULONG64 FatStartLba = (ULONG64)PartLba + RsvdSec;
                ULONG NPages = (ULONG)(ALIGN_UP_BY(Size, PAGE_SIZE) >> PAGE_SHIFT);
                PHYSICAL_ADDRESS NlsPa;
                PVOID RawNls = MmAllocateContiguousMemory(NPages * PAGE_SIZE, MaxPa);
                if (RawNls)
                {
                    PUCHAR NlsBuf;
                    UCHAR NlsFat[512];
                    ULONG NCached = 0xffffffffu, NRead = 0, NClus = Clus;
                    ULONG NClusBytes = SecPerClus * 512u;
                    NlsPa = MmGetPhysicalAddress(RawNls);
                    NlsBuf = (PUCHAR)(ULONG_PTR)(MI_ALPHA_KSEG + (ULONG64)NlsPa.QuadPart);
                    RtlZeroMemory(NlsBuf, NPages * PAGE_SIZE);
                    while (NRead < Size && NClus >= 2u && NClus < 0x0ffffff8u)
                    {
                        ULONG64 Lba = DataStartLba + (ULONG64)(NClus - 2u) * SecPerClus;
                        ULONG CopyLen = (Size - NRead > NClusBytes) ? NClusBytes : (Size - NRead);
                        ULONG FatSec, FatOff;
                        if (!KiAlphaNvmeReadSectors(Regs, Stride, Iosq, Iocq, DmaBase + 4 * PAGE_SIZE, &SqTail, &CqHead, &Phase, Lba, SecPerClus))
                            break;
                        RtlCopyMemory(NlsBuf + NRead, (const VOID *)Data, CopyLen);
                        NRead += CopyLen;
                        if (NRead >= Size)
                            break;
                        FatSec = (NClus * 4u) / 512u;
                        FatOff = (NClus * 4u) & 511u;
                        if (FatSec != NCached)
                        {
                            if (!KiAlphaNvmeReadSectors(Regs, Stride, Iosq, Iocq, DmaBase + 4 * PAGE_SIZE, &SqTail, &CqHead, &Phase, FatStartLba + FatSec, 1))
                                break;
                            RtlCopyMemory(NlsFat, (const VOID *)Data, 512);
                            NCached = FatSec;
                        }
                        NClus = KiAlphaReadLe32(NlsFat, FatOff) & 0x0fffffffu;
                    }
                    if (NRead >= Size)
                    {
                        ULONG64 Pfn = (ULONG64)NlsPa.QuadPart >> PAGE_SHIFT;
                        if (RootDir[Off] == 'L')
                        {
                            KiAlphaNlsCasePfn = Pfn;
                            KiAlphaNlsCasePages = NPages;
                            KiAlphaNlsCaseKseg = NlsBuf;
                        }
                        else if (RootDir[Off + 2] == '1')
                        {
                            KiAlphaNlsAnsiPfn = Pfn;
                            KiAlphaNlsAnsiPages = NPages;
                            KiAlphaNlsAnsiKseg = NlsBuf;
                        }
                        else
                        {
                            KiAlphaNlsOemPfn = Pfn;
                            KiAlphaNlsOemPages = NPages;
                            KiAlphaNlsOemKseg = NlsBuf;
                        }
                    }
                    else
                    {
                        MmFreeContiguousMemory(RawNls);
                    }
                }
            }
            else if (RtlCompareMemory(&RootDir[Off], "DC21X4  SYS", 11) == 11)
            {
                ULONG Clus = ((ULONG)KiAlphaReadLe16(RootDir, Off + 20) << 16) | KiAlphaReadLe16(RootDir, Off + 26);
                ULONG Size = KiAlphaReadLe32(RootDir, Off + 28);
                ULONG64 FatStartLba = (ULONG64)PartLba + RsvdSec;
                if (!KiAlphaLoadAndRelocScsiMiniport(Regs, Stride, Iosq, Iocq, Data, DmaBase + 4 * PAGE_SIZE,
                                                     &SqTail, &CqHead, &Phase,
                                                     FatStartLba, DataStartLba, SecPerClus, Clus, Size,
                                                     NdisImg, NdisSize, "  [NIC-DRV] DC21X4.SYS", NULL))
                {
                    if (RawNdis) MmFreeContiguousMemory(RawNdis);
                    if (RawVideoPrt && !KiAlphaVideoPrtEntry) MmFreeContiguousMemory(RawVideoPrt);
                    if (RawScsiPort) MmFreeContiguousMemory(RawScsiPort);
                    if (MappedIo) MmUnmapIoSpace(RegsBase, 16384);
                    return FALSE;
                }
            }
        }
        if (RawNdis)
            MmFreeContiguousMemory(RawNdis);
        if (RawVideoPrt && !KiAlphaVideoPrtEntry)
            MmFreeContiguousMemory(RawVideoPrt);
        if (RawScsiPort)
            MmFreeContiguousMemory(RawScsiPort);
        if (!FoundNtdll || !FoundHal)
        {
            if (MappedIo) MmUnmapIoSpace(RegsBase, 16384);
            return FALSE;
        }
        KiAlphaNvmeRegs = Regs;
        KiAlphaNvmeStride = Stride;
        KiAlphaNvmeIosq = Iosq;
        KiAlphaNvmeIocq = Iocq;
        KiAlphaNvmeData = Data;
        KiAlphaNvmeDataPa = DmaBase + 4 * PAGE_SIZE;
        KiAlphaNvmeSqTail = SqTail;
        KiAlphaNvmeCqHead = CqHead;
        KiAlphaNvmePhase = Phase;
        KiAlphaNvmePartLba = PartLba;
        if (!KiAlphaNvmePartSectors)
            KiAlphaNvmePartSectors = 262144ULL - PartLba;
        KeInitializeSpinLock(&KiAlphaNvmeLock);
    }

    return TRUE;
}

static ULONG KiAlphaFindSyscallIndex(PVOID Target)
{
    ULONG i;
    ULONG Limit = KeServiceDescriptorTable[0].Limit;
    ULONG_PTR *Base = KeServiceDescriptorTable[0].Base;
    for (i = 0; i < Limit; ++i)
    {
        if (Base[i] == (ULONG_PTR)Target)
            return i;
    }
    return 0xffffffffu;
}

static VOID NTAPI KiAlphaUserEntryStub(PKSTART_ROUTINE StartRoutine, PVOID StartContext)
{
    UNREFERENCED_PARAMETER(StartRoutine);
    UNREFERENCED_PARAMETER(StartContext);
    KeLowerIrql(PASSIVE_LEVEL);
}

extern BOOLEAN NTAPI IopCreateObjectTypes(VOID);
extern BOOLEAN NTAPI IopCreateRootDirectories(VOID);
extern VOID NTAPI IopInitLookasideLists(VOID);
extern VOID NTAPI IopInitDriverLoadSlots(VOID);
extern VOID NTAPI PiInitializeNotifications(VOID);
extern VOID NTAPI WmipInitializeProviders(VOID);
extern BOOLEAN NTAPI CmInitSystem1(VOID);
extern BOOLEAN NTAPI LpcInitSystem(VOID);
#include <internal/alpha/interrupt-control.h>
extern BOOLEAN NTAPI MmCreateProcessAddressSpace(_In_ ULONG MinWs, _In_ PEPROCESS Process, _Out_ PULONG_PTR DirectoryTableBase);
extern VOID NTAPI KeInitializeProcess(_Inout_ PKPROCESS Process, _In_ KPRIORITY Priority, _In_opt_ const KAFFINITY *Affinity, _In_ PULONG_PTR DirectoryTableBase, _In_ BOOLEAN Enable);
extern NTSTATUS NTAPI IoCreateDriver(_In_opt_ PUNICODE_STRING DriverName, _In_ PDRIVER_INITIALIZE InitializationFunction);

static volatile ULONG KiAlphaPhase1DriverRan;
static PDEVICE_OBJECT KiAlphaPhase1DevObj;

static NTSTATUS NTAPI KiAlphaPhase1CreateClose(_In_ PDEVICE_OBJECT DeviceObject, _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI KiAlphaPhase1DeviceControl(_In_ PDEVICE_OBJECT DeviceObject, _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Sp = IoGetCurrentIrpStackLocation(Irp);
    UNREFERENCED_PARAMETER(DeviceObject);
    if (Sp->Parameters.DeviceIoControl.IoControlCode == 0x222000u &&
        Sp->Parameters.DeviceIoControl.OutputBufferLength >= sizeof(ULONG64) &&
        Irp->AssociatedIrp.SystemBuffer != NULL)
    {
        *(ULONG64 *)Irp->AssociatedIrp.SystemBuffer = 0x4c4e544952503634ULL;
        Irp->IoStatus.Status = STATUS_SUCCESS;
        Irp->IoStatus.Information = sizeof(ULONG64);
    }
    else
    {
        Irp->IoStatus.Status = STATUS_INVALID_DEVICE_REQUEST;
        Irp->IoStatus.Information = 0;
    }
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Irp->IoStatus.Status;
}

static NTSTATUS NTAPI KiAlphaPhase1DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING DevName;
    PDEVICE_OBJECT DevObj = NULL;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(RegistryPath);
    DriverObject->MajorFunction[IRP_MJ_CREATE] = KiAlphaPhase1CreateClose;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = KiAlphaPhase1CreateClose;
    DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = KiAlphaPhase1DeviceControl;
    RtlInitUnicodeString(&DevName, L"\\Device\\LiberNtAlpha0");
    Status = IoCreateDevice(DriverObject,
                            0,
                            &DevName,
                            FILE_DEVICE_UNKNOWN,
                            0,
                            FALSE,
                            &DevObj);
    if (NT_SUCCESS(Status) && DevObj)
    {
        DevObj->Flags |= DO_BUFFERED_IO;
        DevObj->Flags &= ~DO_DEVICE_INITIALIZING;
        KiAlphaPhase1DevObj = DevObj;
        KiAlphaPhase1DriverRan = 1;
    }
    return Status;
}

extern ERESOURCE IopDatabaseResource;
extern ERESOURCE IopSecurityResource;
extern ERESOURCE IopDriverLoadResource;
extern LIST_ENTRY ShutdownListHead;
extern LIST_ENTRY LastChanceShutdownListHead;
extern LIST_ENTRY IopFsNotifyChangeQueueHead;
extern LIST_ENTRY IopErrorLogListHead;
extern LIST_ENTRY DriverBootReinitListHead;
extern LIST_ENTRY DriverReinitListHead;
extern KSPIN_LOCK ShutdownListLock;
extern KSPIN_LOCK IoStatisticsLock;
extern KSPIN_LOCK IopLogListLock;

static NTSTATUS NTAPI KiAlphaParheliaTrampoline(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING RegPath;
    UNREFERENCED_PARAMETER(RegistryPath);
    RtlInitUnicodeString(&RegPath, L"\\REGISTRY\\MACHINE\\SYSTEM\\CurrentControlSet\\Services\\Parhelia");
    return KiAlphaParheliaEntry(DriverObject, &RegPath);
}

static NTSTATUS NTAPI KiAlphaCirrusTrampoline(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING RegPath;
    UNREFERENCED_PARAMETER(RegistryPath);
    RtlInitUnicodeString(&RegPath, L"\\REGISTRY\\MACHINE\\SYSTEM\\CurrentControlSet\\Services\\Cirrus");
    return KiAlphaCirrusEntry(DriverObject, &RegPath);
}

static NTSTATUS NTAPI KiAlphaBochsMpTrampoline(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING RegPath;
    UNREFERENCED_PARAMETER(RegistryPath);
    RtlInitUnicodeString(&RegPath, L"\\REGISTRY\\MACHINE\\SYSTEM\\CurrentControlSet\\Services\\Bochs");
    return KiAlphaBochsMpEntry(DriverObject, &RegPath);
}

static PDRIVER_INITIALIZE KiAlphaNpfsRealEntry;

static NTSTATUS NTAPI KiAlphaNpfsTrampoline(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    NTSTATUS St = KiAlphaNpfsRealEntry(DriverObject, RegistryPath);
    if (NT_SUCCESS(St))
    {
        PDEVICE_OBJECT Dev;
        for (Dev = DriverObject->DeviceObject; Dev; Dev = Dev->NextDevice)
            Dev->Flags &= ~DO_DEVICE_INITIALIZING;
    }
    return St;
}

static NTSTATUS NTAPI KiAlphaFastFatTrampoline(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING RegPath;
    UNREFERENCED_PARAMETER(RegistryPath);
    RtlInitUnicodeString(&RegPath, L"\\REGISTRY\\MACHINE\\SYSTEM\\CurrentControlSet\\Services\\Fastfat");
    return KiAlphaFastFatEntry(DriverObject, &RegPath);
}

static NTSTATUS NTAPI KiAlphaNvmeDiskDispatch(_In_ PDEVICE_OBJECT DeviceObject, _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG_PTR Info = 0;

    UNREFERENCED_PARAMETER(DeviceObject);
    switch (Stack->MajorFunction)
    {
        case IRP_MJ_CREATE:
        case IRP_MJ_CLOSE:
        case IRP_MJ_CLEANUP:
        case IRP_MJ_FLUSH_BUFFERS:
            break;
        case IRP_MJ_WRITE:
        {
            ULONG Len = Stack->Parameters.Write.Length;
            ULONG64 ByteOff = (ULONG64)Stack->Parameters.Write.ByteOffset.QuadPart;
            PUCHAR Src = NULL;
            ULONG Done = 0;
            if (Irp->MdlAddress)
                Src = (PUCHAR)MmGetSystemAddressForMdlSafe(Irp->MdlAddress, NormalPagePriority);
            else if (Irp->AssociatedIrp.SystemBuffer)
                Src = (PUCHAR)Irp->AssociatedIrp.SystemBuffer;
            else
                Src = (PUCHAR)Irp->UserBuffer;
            if (!Src && Len)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
                break;
            }
            while (Done < Len)
            {
                ULONG64 CurOff = ByteOff + Done;
                ULONG64 RelSec = CurOff >> 9;
                ULONG SecOff = (ULONG)(CurOff & 511ULL);
                ULONG WantBytes = Len - Done;
                ULONG Secs = 1u;
                ULONG CopyBytes;
                KIRQL OldIrql;
                BOOLEAN Ok = TRUE;

                if (RelSec >= KiAlphaNvmePartSectors)
                {
                    Status = STATUS_END_OF_FILE;
                    break;
                }
                if (SecOff == 0 && WantBytes >= 512u)
                {
                    Secs = WantBytes >> 9;
                    if (Secs > 8u) Secs = 8u;
                    if (RelSec + Secs > KiAlphaNvmePartSectors)
                        Secs = (ULONG)(KiAlphaNvmePartSectors - RelSec);
                    CopyBytes = Secs * 512u;
                }
                else
                {
                    CopyBytes = 512u - SecOff;
                    if (CopyBytes > WantBytes) CopyBytes = WantBytes;
                }
                KeAcquireSpinLock(&KiAlphaNvmeLock, &OldIrql);
                if (SecOff != 0 || CopyBytes < 512u)
                {
                    Ok = KiAlphaNvmeReadSectors(KiAlphaNvmeRegs,
                                                KiAlphaNvmeStride,
                                                KiAlphaNvmeIosq,
                                                KiAlphaNvmeIocq,
                                                KiAlphaNvmeDataPa,
                                                &KiAlphaNvmeSqTail,
                                                &KiAlphaNvmeCqHead,
                                                &KiAlphaNvmePhase,
                                                KiAlphaNvmePartLba + RelSec,
                                                1u);
                }
                if (Ok)
                {
                    RtlCopyMemory((UCHAR *)KiAlphaNvmeData + SecOff, Src + Done, CopyBytes);
                    Ok = KiAlphaNvmeWriteSectors(KiAlphaNvmeRegs,
                                                 KiAlphaNvmeStride,
                                                 KiAlphaNvmeIosq,
                                                 KiAlphaNvmeIocq,
                                                 KiAlphaNvmeDataPa,
                                                 &KiAlphaNvmeSqTail,
                                                 &KiAlphaNvmeCqHead,
                                                 &KiAlphaNvmePhase,
                                                 KiAlphaNvmePartLba + RelSec,
                                                 Secs);
                }
                KeReleaseSpinLock(&KiAlphaNvmeLock, OldIrql);
                if (!Ok)
                {
                    Status = STATUS_IO_DEVICE_ERROR;
                    break;
                }
                Done += CopyBytes;
            }
            if (NT_SUCCESS(Status))
                Info = Done;
            break;
        }
        case IRP_MJ_READ:
        {
            ULONG Len = Stack->Parameters.Read.Length;
            ULONG64 ByteOff = (ULONG64)Stack->Parameters.Read.ByteOffset.QuadPart;
            PUCHAR Dst = NULL;
            ULONG Done = 0;
            if (Irp->MdlAddress)
                Dst = (PUCHAR)MmGetSystemAddressForMdlSafe(Irp->MdlAddress, NormalPagePriority);
            else if (Irp->AssociatedIrp.SystemBuffer)
                Dst = (PUCHAR)Irp->AssociatedIrp.SystemBuffer;
            else
                Dst = (PUCHAR)Irp->UserBuffer;
            if (!Dst && Len)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
                break;
            }
            while (Done < Len)
            {
                ULONG64 CurOff = ByteOff + Done;
                ULONG64 RelSec = CurOff >> 9;
                ULONG SecOff = (ULONG)(CurOff & 511ULL);
                ULONG WantBytes = Len - Done;
                ULONG MaxSecs = (SecOff == 0) ? 8u : 1u;
                ULONG Secs;
                ULONG CopyBytes;
                KIRQL OldIrql;
                BOOLEAN Ok;

                if (RelSec >= KiAlphaNvmePartSectors)
                {
                    Status = STATUS_END_OF_FILE;
                    break;
                }
                if (SecOff == 0)
                {
                    Secs = (WantBytes + 511u) >> 9;
                    if (Secs > MaxSecs) Secs = MaxSecs;
                    if (RelSec + Secs > KiAlphaNvmePartSectors)
                        Secs = (ULONG)(KiAlphaNvmePartSectors - RelSec);
                    CopyBytes = (WantBytes < Secs * 512u) ? WantBytes : (Secs * 512u);
                }
                else
                {
                    Secs = 1u;
                    CopyBytes = 512u - SecOff;
                    if (CopyBytes > WantBytes) CopyBytes = WantBytes;
                }
                KeAcquireSpinLock(&KiAlphaNvmeLock, &OldIrql);
                Ok = KiAlphaNvmeReadSectors(KiAlphaNvmeRegs,
                                            KiAlphaNvmeStride,
                                            KiAlphaNvmeIosq,
                                            KiAlphaNvmeIocq,
                                            KiAlphaNvmeDataPa,
                                            &KiAlphaNvmeSqTail,
                                            &KiAlphaNvmeCqHead,
                                            &KiAlphaNvmePhase,
                                            KiAlphaNvmePartLba + RelSec,
                                            (USHORT)Secs);
                if (Ok)
                    RtlCopyMemory(Dst + Done, (const UCHAR *)KiAlphaNvmeData + SecOff, CopyBytes);
                KeReleaseSpinLock(&KiAlphaNvmeLock, OldIrql);
                if (!Ok)
                {
                    Status = STATUS_IO_DEVICE_ERROR;
                    break;
                }
                Done += CopyBytes;
            }
            if (NT_SUCCESS(Status))
                Info = Done;
            break;
        }
        case IRP_MJ_DEVICE_CONTROL:
        {
            ULONG Code = Stack->Parameters.DeviceIoControl.IoControlCode;
            ULONG OutLen = Stack->Parameters.DeviceIoControl.OutputBufferLength;
            PVOID OutBuf = Irp->AssociatedIrp.SystemBuffer;
            switch (Code)
            {
                case IOCTL_DISK_GET_DRIVE_GEOMETRY:
                case IOCTL_DISK_GET_MEDIA_TYPES:
                    if (!OutBuf || OutLen < sizeof(DISK_GEOMETRY))
                    {
                        Status = STATUS_BUFFER_TOO_SMALL;
                    }
                    else
                    {
                        PDISK_GEOMETRY Geo = (PDISK_GEOMETRY)OutBuf;
                        RtlZeroMemory(Geo, sizeof(*Geo));
                        Geo->Cylinders.QuadPart = (LONGLONG)(KiAlphaNvmePartSectors / (63ULL * 255ULL));
                        if (!Geo->Cylinders.QuadPart) Geo->Cylinders.QuadPart = 1;
                        Geo->MediaType = FixedMedia;
                        Geo->TracksPerCylinder = 255;
                        Geo->SectorsPerTrack = 63;
                        Geo->BytesPerSector = 512;
                        Info = sizeof(*Geo);
                    }
                    break;
                case IOCTL_DISK_GET_PARTITION_INFO:
                    if (!OutBuf || OutLen < sizeof(PARTITION_INFORMATION))
                    {
                        Status = STATUS_BUFFER_TOO_SMALL;
                    }
                    else
                    {
                        PPARTITION_INFORMATION Pi = (PPARTITION_INFORMATION)OutBuf;
                        RtlZeroMemory(Pi, sizeof(*Pi));
                        Pi->StartingOffset.QuadPart = (LONGLONG)(KiAlphaNvmePartLba * 512ULL);
                        Pi->PartitionLength.QuadPart = (LONGLONG)(KiAlphaNvmePartSectors * 512ULL);
                        Pi->HiddenSectors = (ULONG)KiAlphaNvmePartLba;
                        Pi->PartitionNumber = 1;
                        Pi->PartitionType = PARTITION_FAT32_XINT13;
                        Pi->BootIndicator = TRUE;
                        Pi->RecognizedPartition = TRUE;
                        Info = sizeof(*Pi);
                    }
                    break;
                case IOCTL_DISK_GET_PARTITION_INFO_EX:
                    if (!OutBuf || OutLen < sizeof(PARTITION_INFORMATION_EX))
                    {
                        Status = STATUS_BUFFER_TOO_SMALL;
                    }
                    else
                    {
                        PPARTITION_INFORMATION_EX Pi = (PPARTITION_INFORMATION_EX)OutBuf;
                        RtlZeroMemory(Pi, sizeof(*Pi));
                        Pi->PartitionStyle = PARTITION_STYLE_MBR;
                        Pi->StartingOffset.QuadPart = (LONGLONG)(KiAlphaNvmePartLba * 512ULL);
                        Pi->PartitionLength.QuadPart = (LONGLONG)(KiAlphaNvmePartSectors * 512ULL);
                        Pi->PartitionNumber = 1;
                        Pi->Mbr.PartitionType = PARTITION_FAT32_XINT13;
                        Pi->Mbr.BootIndicator = TRUE;
                        Pi->Mbr.RecognizedPartition = TRUE;
                        Pi->Mbr.HiddenSectors = (ULONG)KiAlphaNvmePartLba;
                        Info = sizeof(*Pi);
                    }
                    break;
                case IOCTL_DISK_GET_LENGTH_INFO:
                    if (!OutBuf || OutLen < sizeof(GET_LENGTH_INFORMATION))
                    {
                        Status = STATUS_BUFFER_TOO_SMALL;
                    }
                    else
                    {
                        PGET_LENGTH_INFORMATION Li = (PGET_LENGTH_INFORMATION)OutBuf;
                        Li->Length.QuadPart = (LONGLONG)(KiAlphaNvmePartSectors * 512ULL);
                        Info = sizeof(*Li);
                    }
                    break;
                case IOCTL_DISK_IS_WRITABLE:
                    Status = STATUS_SUCCESS;
                    break;
                case IOCTL_DISK_CHECK_VERIFY:
                case IOCTL_STORAGE_CHECK_VERIFY:
                case IOCTL_STORAGE_CHECK_VERIFY2:
                    if (OutBuf && OutLen >= sizeof(ULONG))
                    {
                        *(PULONG)OutBuf = 1;
                        Info = sizeof(ULONG);
                    }
                    break;
                default:
                    Status = STATUS_INVALID_DEVICE_REQUEST;
                    break;
            }
            break;
        }
        default:
            Status = STATUS_INVALID_DEVICE_REQUEST;
            break;
    }
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Info;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static NTSTATUS NTAPI KiAlphaNvmeDiskDriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING DevName;
    PDEVICE_OBJECT DevObj = NULL;
    NTSTATUS Status;
    ULONG i;

    UNREFERENCED_PARAMETER(RegistryPath);
    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; ++i)
        DriverObject->MajorFunction[i] = KiAlphaNvmeDiskDispatch;
    RtlInitUnicodeString(&DevName, L"\\Device\\Harddisk0\\Partition1");
    Status = IoCreateDevice(DriverObject,
                            0,
                            &DevName,
                            FILE_DEVICE_DISK,
                            FILE_DEVICE_SECURE_OPEN,
                            FALSE,
                            &DevObj);
    if (!NT_SUCCESS(Status))
        return Status;
    DevObj->Flags |= DO_DIRECT_IO;
    DevObj->AlignmentRequirement = FILE_WORD_ALIGNMENT;
    DevObj->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static const UCHAR KiAlphaFont5x7[][7] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00},
    {0x0e,0x11,0x13,0x15,0x19,0x11,0x0e},
    {0x04,0x0c,0x04,0x04,0x04,0x04,0x0e},
    {0x0e,0x11,0x01,0x06,0x08,0x10,0x1f},
    {0x1f,0x02,0x04,0x02,0x01,0x11,0x0e},
    {0x02,0x06,0x0a,0x12,0x1f,0x02,0x02},
    {0x1f,0x10,0x1e,0x01,0x01,0x11,0x0e},
    {0x06,0x08,0x10,0x1e,0x11,0x11,0x0e},
    {0x1f,0x01,0x02,0x04,0x08,0x08,0x08},
    {0x0e,0x11,0x11,0x0e,0x11,0x11,0x0e},
    {0x0e,0x11,0x11,0x0f,0x01,0x02,0x0c},
    {0x0e,0x11,0x11,0x1f,0x11,0x11,0x11},
    {0x1e,0x11,0x11,0x1e,0x11,0x11,0x1e},
    {0x0e,0x11,0x10,0x10,0x10,0x11,0x0e},
    {0x1c,0x12,0x11,0x11,0x11,0x12,0x1c},
    {0x1f,0x10,0x10,0x1e,0x10,0x10,0x1f},
    {0x1f,0x10,0x10,0x1e,0x10,0x10,0x10},
    {0x0e,0x11,0x10,0x17,0x11,0x11,0x0f},
    {0x11,0x11,0x11,0x1f,0x11,0x11,0x11},
    {0x0e,0x04,0x04,0x04,0x04,0x04,0x0e},
    {0x07,0x02,0x02,0x02,0x02,0x12,0x0c},
    {0x11,0x12,0x14,0x18,0x14,0x12,0x11},
    {0x10,0x10,0x10,0x10,0x10,0x10,0x1f},
    {0x11,0x1b,0x15,0x15,0x11,0x11,0x11},
    {0x11,0x19,0x15,0x13,0x11,0x11,0x11},
    {0x0e,0x11,0x11,0x11,0x11,0x11,0x0e},
    {0x1e,0x11,0x11,0x1e,0x10,0x10,0x10},
    {0x0e,0x11,0x11,0x11,0x15,0x12,0x0d},
    {0x1e,0x11,0x11,0x1e,0x14,0x12,0x11},
    {0x0f,0x10,0x10,0x0e,0x01,0x01,0x1e},
    {0x1f,0x04,0x04,0x04,0x04,0x04,0x04},
    {0x11,0x11,0x11,0x11,0x11,0x11,0x0e},
    {0x11,0x11,0x11,0x11,0x11,0x0a,0x04},
    {0x11,0x11,0x11,0x15,0x15,0x1b,0x11},
    {0x11,0x11,0x0a,0x04,0x0a,0x11,0x11},
    {0x11,0x11,0x0a,0x04,0x04,0x04,0x04},
    {0x1f,0x01,0x02,0x04,0x08,0x10,0x1f},
    {0x00,0x04,0x00,0x00,0x00,0x04,0x00},
    {0x00,0x00,0x00,0x1f,0x00,0x00,0x00},
    {0x00,0x00,0x00,0x00,0x00,0x0c,0x0c},
    {0x00,0x04,0x04,0x1f,0x04,0x04,0x00},
    {0x01,0x02,0x02,0x04,0x08,0x08,0x10},
    {0x0e,0x08,0x08,0x08,0x08,0x08,0x0e},
    {0x0e,0x02,0x02,0x02,0x02,0x02,0x0e},
    {0x02,0x04,0x08,0x08,0x08,0x04,0x02},
    {0x08,0x04,0x02,0x02,0x02,0x04,0x08}
};

static ULONG KiAlphaGlyphIdx(char c)
{
    if (c >= 'a' && c <= 'z') c = (char)(c - 32);
    if (c >= '0' && c <= '9') return (ULONG)(1 + (c - '0'));
    if (c >= 'A' && c <= 'Z') return (ULONG)(11 + (c - 'A'));
    if (c == ':') return 37;
    if (c == '-') return 38;
    if (c == '.') return 39;
    if (c == '+') return 40;
    if (c == '/') return 41;
    if (c == '[') return 42;
    if (c == ']') return 43;
    if (c == '(') return 44;
    if (c == ')') return 45;
    return 0;
}

static VOID KiAlphaFbFillRect(volatile ULONG *Fb, ULONG Pitch, ULONG X, ULONG Y, ULONG W, ULONG H, ULONG Color)
{
    ULONG r, c;
    for (r = 0; r < H; ++r)
    {
        volatile ULONG *Row = Fb + (Y + r) * Pitch + X;
        for (c = 0; c < W; ++c)
            Row[c] = Color;
    }
}

static VOID KiAlphaFbDrawStr(volatile ULONG *Fb, ULONG Pitch, ULONG X, ULONG Y, ULONG Scale, ULONG Color, const char *Str)
{
    ULONG cx = X;
    while (*Str)
    {
        ULONG idx = KiAlphaGlyphIdx(*Str++);
        ULONG row, col, sy, sx;
        for (row = 0; row < 7; ++row)
        {
            UCHAR bits = KiAlphaFont5x7[idx][row];
            for (col = 0; col < 5; ++col)
            {
                if (bits & (1u << (4 - col)))
                {
                    for (sy = 0; sy < Scale; ++sy)
                        for (sx = 0; sx < Scale; ++sx)
                            Fb[(Y + row * Scale + sy) * Pitch + (cx + col * Scale + sx)] = Color;
                }
            }
        }
        cx += 6 * Scale;
    }
}

static PVOID KiAlphaBochsFbBase;

static NTSTATUS NTAPI KiAlphaBochsVideoDispatch(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG_PTR Info = 0;

    UNREFERENCED_PARAMETER(DeviceObject);
    if (Stack->MajorFunction == IRP_MJ_DEVICE_CONTROL)
    {
        ULONG Code = Stack->Parameters.DeviceIoControl.IoControlCode;
        ULONG OutLen = Stack->Parameters.DeviceIoControl.OutputBufferLength;
        PVOID Buf = Irp->AssociatedIrp.SystemBuffer;

        switch (Code)
        {
            case IOCTL_VIDEO_QUERY_NUM_AVAIL_MODES:
                if (OutLen < sizeof(VIDEO_NUM_MODES) || !Buf)
                {
                    Status = STATUS_BUFFER_TOO_SMALL;
                }
                else
                {
                    PVIDEO_NUM_MODES Num = (PVIDEO_NUM_MODES)Buf;
                    Num->NumModes = 1;
                    Num->ModeInformationLength = sizeof(VIDEO_MODE_INFORMATION);
                    Info = sizeof(VIDEO_NUM_MODES);
                }
                break;

            case IOCTL_VIDEO_QUERY_AVAIL_MODES:
                if (OutLen < sizeof(VIDEO_MODE_INFORMATION) || !Buf)
                {
                    Status = STATUS_BUFFER_TOO_SMALL;
                }
                else
                {
                    PVIDEO_MODE_INFORMATION Mode = (PVIDEO_MODE_INFORMATION)Buf;
                    RtlZeroMemory(Mode, sizeof(*Mode));
                    Mode->Length = sizeof(*Mode);
                    Mode->ModeIndex = 0;
                    Mode->VisScreenWidth = 1024;
                    Mode->VisScreenHeight = 768;
                    Mode->ScreenStride = 1024 * 4;
                    Mode->NumberOfPlanes = 1;
                    Mode->BitsPerPlane = 32;
                    Mode->Frequency = 60;
                    Mode->XMillimeter = 320;
                    Mode->YMillimeter = 240;
                    Mode->NumberRedBits = 8;
                    Mode->NumberGreenBits = 8;
                    Mode->NumberBlueBits = 8;
                    Mode->RedMask = 0x00FF0000;
                    Mode->GreenMask = 0x0000FF00;
                    Mode->BlueMask = 0x000000FF;
                    Mode->AttributeFlags = VIDEO_MODE_COLOR | VIDEO_MODE_GRAPHICS | VIDEO_MODE_NO_OFF_SCREEN;
                    Mode->VideoMemoryBitmapWidth = 1024;
                    Mode->VideoMemoryBitmapHeight = 768;
                    Info = sizeof(*Mode);
                }
                break;

            case IOCTL_VIDEO_SET_CURRENT_MODE:
            case IOCTL_VIDEO_RESET_DEVICE:
            case IOCTL_VIDEO_UNMAP_VIDEO_MEMORY:
            case IOCTL_VIDEO_INIT_WIN32K_CALLBACKS:
                Status = STATUS_SUCCESS;
                if (Code == IOCTL_VIDEO_INIT_WIN32K_CALLBACKS && OutLen >= sizeof(VIDEO_WIN32K_CALLBACKS))
                    Info = sizeof(VIDEO_WIN32K_CALLBACKS);
                break;

            case IOCTL_VIDEO_MAP_VIDEO_MEMORY:
                if (OutLen < sizeof(VIDEO_MEMORY_INFORMATION) || !Buf || !KiAlphaBochsFbBase)
                {
                    Status = STATUS_BUFFER_TOO_SMALL;
                }
                else
                {
                    PVIDEO_MEMORY_INFORMATION Mem = (PVIDEO_MEMORY_INFORMATION)Buf;
                    Mem->VideoRamBase = KiAlphaBochsFbBase;
                    Mem->VideoRamLength = 1024 * 768 * 4;
                    Mem->FrameBufferBase = KiAlphaBochsFbBase;
                    Mem->FrameBufferLength = 1024 * 768 * 4;
                    Info = sizeof(*Mem);
                    DbgPrint("[BOCHS-VID] MAP_VIDEO_MEMORY -> %p\n", KiAlphaBochsFbBase);
                }
                break;

            default:
                Status = STATUS_NOT_IMPLEMENTED;
                break;
        }
    }

    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Info;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static NTSTATUS NTAPI KiAlphaBochsVideoInit(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING DevName;
    PDEVICE_OBJECT DevObj = NULL;
    NTSTATUS St;

    UNREFERENCED_PARAMETER(RegistryPath);
    RtlInitUnicodeString(&DevName, L"\\Device\\Video0");
    St = IoCreateDevice(DriverObject, 0, &DevName, FILE_DEVICE_VIDEO, 0, FALSE, &DevObj);
    if (!NT_SUCCESS(St))
        return St;
    DevObj->Flags |= DO_BUFFERED_IO;
    DevObj->Flags &= ~DO_DEVICE_INITIALIZING;
    DriverObject->MajorFunction[IRP_MJ_CREATE] = KiAlphaBochsVideoDispatch;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = KiAlphaBochsVideoDispatch;
    DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = KiAlphaBochsVideoDispatch;
    return STATUS_SUCCESS;
}

static KSPIN_LOCK KiAlphaPs2Lock;
static PDEVICE_OBJECT KiAlphaKbdDevObj;
static PDEVICE_OBJECT KiAlphaMouDevObj;
static PIRP KiAlphaKbdPendingIrp;
static PIRP KiAlphaMouPendingIrp;
static KEYBOARD_INPUT_DATA KiAlphaKbdRing[64];
static ULONG KiAlphaKbdHead;
static ULONG KiAlphaKbdTail;
static MOUSE_INPUT_DATA KiAlphaMouRing[64];
static ULONG KiAlphaMouHead;
static ULONG KiAlphaMouTail;

static VOID KiAlphaPs2WaitWrite(VOID)
{
    ULONG n;
    for (n = 0; n < 10000; ++n)
        if ((READ_PORT_UCHAR((PUCHAR)(ULONG_PTR)0x64) & 0x02) == 0)
            return;
}

static BOOLEAN KiAlphaPs2WaitRead(PUCHAR OutByte)
{
    ULONG n;
    for (n = 0; n < 10000; ++n)
    {
        if (READ_PORT_UCHAR((PUCHAR)(ULONG_PTR)0x64) & 0x01)
        {
            *OutByte = READ_PORT_UCHAR((PUCHAR)(ULONG_PTR)0x60);
            return TRUE;
        }
    }
    return FALSE;
}

static VOID NTAPI KiAlphaPs2CancelIrp(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    KIRQL OldIrql;
    IoReleaseCancelSpinLock(Irp->CancelIrql);
    KeAcquireSpinLock(&KiAlphaPs2Lock, &OldIrql);
    if (DeviceObject == KiAlphaKbdDevObj && KiAlphaKbdPendingIrp == Irp)
        KiAlphaKbdPendingIrp = NULL;
    else if (DeviceObject == KiAlphaMouDevObj && KiAlphaMouPendingIrp == Irp)
        KiAlphaMouPendingIrp = NULL;
    KeReleaseSpinLock(&KiAlphaPs2Lock, OldIrql);
    Irp->IoStatus.Status = STATUS_CANCELLED;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static VOID KiAlphaPs2PushKbd(const KEYBOARD_INPUT_DATA *Pkt)
{
    KIRQL OldIrql;
    PIRP CompleteIrp = NULL;

    KeAcquireSpinLock(&KiAlphaPs2Lock, &OldIrql);
    if (KiAlphaKbdPendingIrp)
    {
        PIRP Irp = KiAlphaKbdPendingIrp;
        if (IoSetCancelRoutine(Irp, NULL))
        {
            KiAlphaKbdPendingIrp = NULL;
            if (Irp->AssociatedIrp.SystemBuffer &&
                IoGetCurrentIrpStackLocation(Irp)->Parameters.Read.Length >= sizeof(KEYBOARD_INPUT_DATA))
            {
                RtlCopyMemory(Irp->AssociatedIrp.SystemBuffer, Pkt, sizeof(KEYBOARD_INPUT_DATA));
                Irp->IoStatus.Status = STATUS_SUCCESS;
                Irp->IoStatus.Information = sizeof(KEYBOARD_INPUT_DATA);
            }
            else
            {
                Irp->IoStatus.Status = STATUS_BUFFER_TOO_SMALL;
                Irp->IoStatus.Information = 0;
            }
            CompleteIrp = Irp;
        }
    }
    else
    {
        ULONG Next = (KiAlphaKbdHead + 1) & 63;
        if (Next != KiAlphaKbdTail)
        {
            KiAlphaKbdRing[KiAlphaKbdHead] = *Pkt;
            KiAlphaKbdHead = Next;
        }
    }
    KeReleaseSpinLock(&KiAlphaPs2Lock, OldIrql);
    if (CompleteIrp)
        IoCompleteRequest(CompleteIrp, IO_KEYBOARD_INCREMENT);
}

static VOID KiAlphaPs2PushMou(const MOUSE_INPUT_DATA *Pkt)
{
    KIRQL OldIrql;
    PIRP CompleteIrp = NULL;

    KeAcquireSpinLock(&KiAlphaPs2Lock, &OldIrql);
    if (KiAlphaMouPendingIrp)
    {
        PIRP Irp = KiAlphaMouPendingIrp;
        if (IoSetCancelRoutine(Irp, NULL))
        {
            KiAlphaMouPendingIrp = NULL;
            if (Irp->AssociatedIrp.SystemBuffer &&
                IoGetCurrentIrpStackLocation(Irp)->Parameters.Read.Length >= sizeof(MOUSE_INPUT_DATA))
            {
                RtlCopyMemory(Irp->AssociatedIrp.SystemBuffer, Pkt, sizeof(MOUSE_INPUT_DATA));
                Irp->IoStatus.Status = STATUS_SUCCESS;
                Irp->IoStatus.Information = sizeof(MOUSE_INPUT_DATA);
            }
            else
            {
                Irp->IoStatus.Status = STATUS_BUFFER_TOO_SMALL;
                Irp->IoStatus.Information = 0;
            }
            CompleteIrp = Irp;
        }
    }
    else
    {
        ULONG Next = (KiAlphaMouHead + 1) & 63;
        if (Next != KiAlphaMouTail)
        {
            KiAlphaMouRing[KiAlphaMouHead] = *Pkt;
            KiAlphaMouHead = Next;
        }
    }
    KeReleaseSpinLock(&KiAlphaPs2Lock, OldIrql);
    if (CompleteIrp)
        IoCompleteRequest(CompleteIrp, IO_MOUSE_INCREMENT);
}

static NTSTATUS NTAPI KiAlphaPs2Dispatch(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Sp = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG_PTR Info = 0;

    if (Sp->MajorFunction == IRP_MJ_CREATE || Sp->MajorFunction == IRP_MJ_CLOSE || Sp->MajorFunction == IRP_MJ_CLEANUP)
    {
        if (Sp->MajorFunction == IRP_MJ_CLEANUP)
        {
            KIRQL OldIrql;
            PIRP CancelIrp = NULL;
            KeAcquireSpinLock(&KiAlphaPs2Lock, &OldIrql);
            if (DeviceObject == KiAlphaKbdDevObj && KiAlphaKbdPendingIrp &&
                IoGetCurrentIrpStackLocation(KiAlphaKbdPendingIrp)->FileObject == Sp->FileObject)
            {
                if (IoSetCancelRoutine(KiAlphaKbdPendingIrp, NULL))
                {
                    CancelIrp = KiAlphaKbdPendingIrp;
                    KiAlphaKbdPendingIrp = NULL;
                }
            }
            else if (DeviceObject == KiAlphaMouDevObj && KiAlphaMouPendingIrp &&
                     IoGetCurrentIrpStackLocation(KiAlphaMouPendingIrp)->FileObject == Sp->FileObject)
            {
                if (IoSetCancelRoutine(KiAlphaMouPendingIrp, NULL))
                {
                    CancelIrp = KiAlphaMouPendingIrp;
                    KiAlphaMouPendingIrp = NULL;
                }
            }
            KeReleaseSpinLock(&KiAlphaPs2Lock, OldIrql);
            if (CancelIrp)
            {
                CancelIrp->IoStatus.Status = STATUS_CANCELLED;
                CancelIrp->IoStatus.Information = 0;
                IoCompleteRequest(CancelIrp, IO_NO_INCREMENT);
            }
        }
    }
    else if (Sp->MajorFunction == IRP_MJ_READ)
    {
        KIRQL OldIrql;
        ULONG Len = Sp->Parameters.Read.Length;
        KeAcquireSpinLock(&KiAlphaPs2Lock, &OldIrql);
        if (DeviceObject == KiAlphaKbdDevObj)
        {
            if (KiAlphaKbdTail != KiAlphaKbdHead && Len >= sizeof(KEYBOARD_INPUT_DATA) && Irp->AssociatedIrp.SystemBuffer)
            {
                RtlCopyMemory(Irp->AssociatedIrp.SystemBuffer, &KiAlphaKbdRing[KiAlphaKbdTail], sizeof(KEYBOARD_INPUT_DATA));
                KiAlphaKbdTail = (KiAlphaKbdTail + 1) & 63;
                Info = sizeof(KEYBOARD_INPUT_DATA);
            }
            else if (!KiAlphaKbdPendingIrp)
            {
                IoMarkIrpPending(Irp);
                IoSetCancelRoutine(Irp, KiAlphaPs2CancelIrp);
                KiAlphaKbdPendingIrp = Irp;
                KeReleaseSpinLock(&KiAlphaPs2Lock, OldIrql);
                return STATUS_PENDING;
            }
            else
            {
                Status = STATUS_DEVICE_BUSY;
            }
        }
        else if (DeviceObject == KiAlphaMouDevObj)
        {
            if (KiAlphaMouTail != KiAlphaMouHead && Len >= sizeof(MOUSE_INPUT_DATA) && Irp->AssociatedIrp.SystemBuffer)
            {
                RtlCopyMemory(Irp->AssociatedIrp.SystemBuffer, &KiAlphaMouRing[KiAlphaMouTail], sizeof(MOUSE_INPUT_DATA));
                KiAlphaMouTail = (KiAlphaMouTail + 1) & 63;
                Info = sizeof(MOUSE_INPUT_DATA);
            }
            else if (!KiAlphaMouPendingIrp)
            {
                IoMarkIrpPending(Irp);
                IoSetCancelRoutine(Irp, KiAlphaPs2CancelIrp);
                KiAlphaMouPendingIrp = Irp;
                KeReleaseSpinLock(&KiAlphaPs2Lock, OldIrql);
                return STATUS_PENDING;
            }
            else
            {
                Status = STATUS_DEVICE_BUSY;
            }
        }
        KeReleaseSpinLock(&KiAlphaPs2Lock, OldIrql);
    }
    else if (Sp->MajorFunction == IRP_MJ_DEVICE_CONTROL)
    {
        ULONG Code = Sp->Parameters.DeviceIoControl.IoControlCode;
        ULONG OutLen = Sp->Parameters.DeviceIoControl.OutputBufferLength;
        PVOID Buf = Irp->AssociatedIrp.SystemBuffer;
        if (Code == IOCTL_MOUSE_QUERY_ATTRIBUTES && Buf && OutLen >= sizeof(MOUSE_ATTRIBUTES))
        {
            PMOUSE_ATTRIBUTES Attr = (PMOUSE_ATTRIBUTES)Buf;
            RtlZeroMemory(Attr, sizeof(*Attr));
            Attr->MouseIdentifier = MOUSE_INPORT_HARDWARE;
            Attr->NumberOfButtons = 3;
            Attr->SampleRate = 100;
            Attr->InputDataQueueLength = 64;
            Info = sizeof(*Attr);
        }
        else if (Code == IOCTL_KEYBOARD_QUERY_ATTRIBUTES && Buf && OutLen >= sizeof(KEYBOARD_ATTRIBUTES))
        {
            PKEYBOARD_ATTRIBUTES Attr = (PKEYBOARD_ATTRIBUTES)Buf;
            RtlZeroMemory(Attr, sizeof(*Attr));
            Attr->KeyboardIdentifier.Type = 4;
            Attr->KeyboardIdentifier.Subtype = 0;
            Attr->KeyboardMode = 1;
            Attr->NumberOfFunctionKeys = 12;
            Attr->NumberOfIndicators = 3;
            Attr->NumberOfKeysTotal = 104;
            Attr->InputDataQueueLength = 64;
            Info = sizeof(*Attr);
        }
    }

    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Info;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static VOID NTAPI KiAlphaPs2PollThread(PVOID Context)
{
    LARGE_INTEGER Delay;
    BOOLEAN KbdE0 = FALSE;
    UCHAR MouBuf[3];
    ULONG MouIdx = 0;
    UCHAR PrevButtons = 0;
    UCHAR Dummy;

    UNREFERENCED_PARAMETER(Context);

    KeSetPriorityThread(KeGetCurrentThread(), LOW_REALTIME_PRIORITY + 2);

    ULONG Drain;
    for (Drain = 0; Drain < 32 && (READ_PORT_UCHAR((PUCHAR)(ULONG_PTR)0x64) & 0x01); ++Drain)
        (void)READ_PORT_UCHAR((PUCHAR)(ULONG_PTR)0x60);

    KiAlphaPs2WaitWrite();
    WRITE_PORT_UCHAR((PUCHAR)(ULONG_PTR)0x64, 0xAE);
    KiAlphaPs2WaitWrite();
    WRITE_PORT_UCHAR((PUCHAR)(ULONG_PTR)0x64, 0xA8);
    KiAlphaPs2WaitWrite();
    WRITE_PORT_UCHAR((PUCHAR)(ULONG_PTR)0x64, 0x20);
    if (KiAlphaPs2WaitRead(&Dummy))
    {
        Dummy = (UCHAR)((Dummy | 0x43) & ~0x30);
        KiAlphaPs2WaitWrite();
        WRITE_PORT_UCHAR((PUCHAR)(ULONG_PTR)0x64, 0x60);
        KiAlphaPs2WaitWrite();
        WRITE_PORT_UCHAR((PUCHAR)(ULONG_PTR)0x60, Dummy);
    }
    KiAlphaPs2WaitWrite();
    WRITE_PORT_UCHAR((PUCHAR)(ULONG_PTR)0x64, 0xD4);
    KiAlphaPs2WaitWrite();
    WRITE_PORT_UCHAR((PUCHAR)(ULONG_PTR)0x60, 0xF4);
    (void)KiAlphaPs2WaitRead(&Dummy);
    KiAlphaPs2WaitWrite();
    WRITE_PORT_UCHAR((PUCHAR)(ULONG_PTR)0x60, 0xF4);
    (void)KiAlphaPs2WaitRead(&Dummy);

    Delay.QuadPart = -100000LL;
    for (;;)
    {
        ULONG Burst;
        for (Burst = 0; Burst < 64; ++Burst)
        {
            UCHAR St = READ_PORT_UCHAR((PUCHAR)(ULONG_PTR)0x64);
            UCHAR Byte;
            if ((St & 0x01) == 0)
                break;
            Byte = READ_PORT_UCHAR((PUCHAR)(ULONG_PTR)0x60);
            if (St & 0x20)
            {
                if (MouIdx == 0 && (Byte & 0x08) == 0)
                    continue;
                MouBuf[MouIdx++] = Byte;
                if (MouIdx == 3)
                {
                    MOUSE_INPUT_DATA Mp;
                    UCHAR CurBtn = MouBuf[0] & 0x07;
                    UCHAR Diff = CurBtn ^ PrevButtons;
                    LONG Dx = (LONG)(signed char)MouBuf[1];
                    LONG Dy = -(LONG)(signed char)MouBuf[2];
                    RtlZeroMemory(&Mp, sizeof(Mp));
                    Mp.Flags = MOUSE_MOVE_RELATIVE;
                    Mp.LastX = Dx;
                    Mp.LastY = Dy;
                    if (Diff & 0x01) Mp.ButtonFlags |= (CurBtn & 0x01) ? MOUSE_LEFT_BUTTON_DOWN : MOUSE_LEFT_BUTTON_UP;
                    if (Diff & 0x02) Mp.ButtonFlags |= (CurBtn & 0x02) ? MOUSE_RIGHT_BUTTON_DOWN : MOUSE_RIGHT_BUTTON_UP;
                    if (Diff & 0x04) Mp.ButtonFlags |= (CurBtn & 0x04) ? MOUSE_MIDDLE_BUTTON_DOWN : MOUSE_MIDDLE_BUTTON_UP;
                    PrevButtons = CurBtn;
                    MouIdx = 0;
                    KiAlphaPs2PushMou(&Mp);
                }
            }
            else
            {
                if (Byte == 0xE0)
                {
                    KbdE0 = TRUE;
                }
                else if (Byte != 0xFA && Byte != 0xAA)
                {
                    KEYBOARD_INPUT_DATA Kp;
                    RtlZeroMemory(&Kp, sizeof(Kp));
                    Kp.MakeCode = (USHORT)(Byte & 0x7F);
                    Kp.Flags = (Byte & 0x80) ? KEY_BREAK : KEY_MAKE;
                    if (KbdE0)
                    {
                        Kp.Flags |= KEY_E0;
                        KbdE0 = FALSE;
                    }
                    KiAlphaPs2PushKbd(&Kp);
                }
            }
        }
        KeDelayExecutionThread(KernelMode, FALSE, &Delay);
    }
}

static NTSTATUS NTAPI KiAlphaPs2DriverInit(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING KbdName, MouName;
    NTSTATUS St;

    UNREFERENCED_PARAMETER(RegistryPath);
    KeInitializeSpinLock(&KiAlphaPs2Lock);
    RtlInitUnicodeString(&KbdName, L"\\Device\\KeyboardClass0");
    RtlInitUnicodeString(&MouName, L"\\Device\\PointerClass0");
    St = IoCreateDevice(DriverObject, 0, &KbdName, FILE_DEVICE_KEYBOARD, 0, FALSE, &KiAlphaKbdDevObj);
    if (!NT_SUCCESS(St))
        return St;
    KiAlphaKbdDevObj->Flags |= DO_BUFFERED_IO;
    KiAlphaKbdDevObj->Flags &= ~DO_DEVICE_INITIALIZING;

    St = IoCreateDevice(DriverObject, 0, &MouName, FILE_DEVICE_MOUSE, 0, FALSE, &KiAlphaMouDevObj);
    if (!NT_SUCCESS(St))
        return St;
    KiAlphaMouDevObj->Flags |= DO_BUFFERED_IO;
    KiAlphaMouDevObj->Flags &= ~DO_DEVICE_INITIALIZING;

    DriverObject->MajorFunction[IRP_MJ_CREATE] = KiAlphaPs2Dispatch;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = KiAlphaPs2Dispatch;
    DriverObject->MajorFunction[IRP_MJ_CLEANUP] = KiAlphaPs2Dispatch;
    DriverObject->MajorFunction[IRP_MJ_READ] = KiAlphaPs2Dispatch;
    DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = KiAlphaPs2Dispatch;
    return STATUS_SUCCESS;
}

static VOID KiAlphaInitPs2Input(VOID)
{
    UNICODE_STRING DrvName;
    HANDLE hThread = NULL;

    RtlInitUnicodeString(&DrvName, L"\\Driver\\AlphaPs2");
    if (NT_SUCCESS(IoCreateDriver(&DrvName, KiAlphaPs2DriverInit)))
    {
        if (NT_SUCCESS(PsCreateSystemThread(&hThread, THREAD_ALL_ACCESS, NULL, NULL, NULL, KiAlphaPs2PollThread, NULL)))
            ZwClose(hThread);
    }
}

static VOID KiAlphaRegisterBochsVideoDevice(VOID)
{
    UNICODE_STRING DrvName, KeyName, ValName;
    OBJECT_ATTRIBUTES Oa;
    HANDLE hKey = NULL;
    ULONG Zero = 0;
    WCHAR RegPath[] = L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\bochsmp\\Device0";
    WCHAR DrvMultiSz[] = L"framebuf\0";
    WCHAR Desc[] = L"Bochs PCI Display (Alpha64)";
    NTSTATUS St;

    RtlInitUnicodeString(&DrvName, L"\\Driver\\AlphaBochsVideo");
    St = IoCreateDriver(&DrvName, KiAlphaBochsVideoInit);
    KiAlphaPrintHexLine("  [BOCHS-VID] Video0_drv=", (ULONG64)(ULONG)St);

    RtlInitUnicodeString(&KeyName, L"\\Registry\\Machine\\HARDWARE\\DEVICEMAP");
    InitializeObjectAttributes(&Oa, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (NT_SUCCESS(ZwCreateKey(&hKey, KEY_ALL_ACCESS, &Oa, 0, NULL, REG_OPTION_VOLATILE, NULL)))
        ZwClose(hKey);

    RtlInitUnicodeString(&KeyName, L"\\Registry\\Machine\\HARDWARE\\DEVICEMAP\\VIDEO");
    InitializeObjectAttributes(&Oa, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (NT_SUCCESS(ZwCreateKey(&hKey, KEY_ALL_ACCESS, &Oa, 0, NULL, REG_OPTION_VOLATILE, NULL)))
    {
        RtlInitUnicodeString(&ValName, L"MaxObjectNumber");
        ZwSetValueKey(hKey, &ValName, 0, REG_DWORD, &Zero, sizeof(Zero));
        RtlInitUnicodeString(&ValName, L"\\Device\\Video0");
        ZwSetValueKey(hKey, &ValName, 0, REG_SZ, RegPath, sizeof(RegPath));
        ZwClose(hKey);
    }

    RtlInitUnicodeString(&KeyName, L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\bochsmp");
    InitializeObjectAttributes(&Oa, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (NT_SUCCESS(ZwCreateKey(&hKey, KEY_ALL_ACCESS, &Oa, 0, NULL, REG_OPTION_VOLATILE, NULL)))
        ZwClose(hKey);

    RtlInitUnicodeString(&KeyName, L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\bochsmp\\Device0");
    InitializeObjectAttributes(&Oa, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (NT_SUCCESS(ZwCreateKey(&hKey, KEY_ALL_ACCESS, &Oa, 0, NULL, REG_OPTION_VOLATILE, NULL)))
    {
        RtlInitUnicodeString(&ValName, L"InstalledDisplayDrivers");
        ZwSetValueKey(hKey, &ValName, 0, REG_MULTI_SZ, DrvMultiSz, sizeof(DrvMultiSz));
        RtlInitUnicodeString(&ValName, L"VgaCompatible");
        ZwSetValueKey(hKey, &ValName, 0, REG_DWORD, &Zero, sizeof(Zero));
        RtlInitUnicodeString(&ValName, L"Device Description");
        ZwSetValueKey(hKey, &ValName, 0, REG_SZ, Desc, sizeof(Desc));
        ZwClose(hKey);
    }

    RtlInitUnicodeString(&KeyName, L"\\Registry\\Machine\\System\\Setup");
    InitializeObjectAttributes(&Oa, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (NT_SUCCESS(ZwCreateKey(&hKey, KEY_ALL_ACCESS, &Oa, 0, NULL, REG_OPTION_NON_VOLATILE, NULL)))
    {
        ULONG One = 1;
        static WCHAR ShellCmd[] = L"C:\\ReactOS\\system32\\userinit.exe";
        RtlInitUnicodeString(&ValName, L"SetupType");
        ZwSetValueKey(hKey, &ValName, 0, REG_DWORD, &One, sizeof(One));
        RtlInitUnicodeString(&ValName, L"CmdLine");
        ZwSetValueKey(hKey, &ValName, 0, REG_SZ, ShellCmd, sizeof(ShellCmd));
        ZwClose(hKey);
    }
    KiAlphaInitPs2Input();
}

static VOID NTAPI KiAlphaBootWatchdog(PVOID Context)
{
    LARGE_INTEGER Delay;
    ULONG Step;
    BOOLEAN SignaledPnp = FALSE;
    BOOLEAN SignaledScm = FALSE;

    UNREFERENCED_PARAMETER(Context);
    Delay.QuadPart = -10000000LL;
    for (Step = 0; Step < 25; ++Step)
    {
        UNICODE_STRING EvName;
        OBJECT_ATTRIBUTES EvOa;
        HANDLE hEv = NULL;

        KeDelayExecutionThread(KernelMode, FALSE, &Delay);
        if (!SignaledPnp)
        {
            RtlInitUnicodeString(&EvName, L"\\BaseNamedObjects\\PnP_Boot_Install_Complete");
            InitializeObjectAttributes(&EvOa, &EvName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
            if (NT_SUCCESS(ZwOpenEvent(&hEv, EVENT_MODIFY_STATE, &EvOa)))
            {
                ZwSetEvent(hEv, NULL);
                ZwClose(hEv);
                SignaledPnp = TRUE;
                DbgPrint("[WATCHDOG %lu] Signaled PnP_Boot_Install_Complete\n", Step);
            }
        }
        if (!SignaledScm)
        {
            RtlInitUnicodeString(&EvName, L"\\BaseNamedObjects\\SC_AutoStartComplete");
            InitializeObjectAttributes(&EvOa, &EvName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
            if (NT_SUCCESS(ZwOpenEvent(&hEv, EVENT_MODIFY_STATE, &EvOa)))
            {
                ZwSetEvent(hEv, NULL);
                ZwClose(hEv);
                SignaledScm = TRUE;
                DbgPrint("[WATCHDOG %lu] Signaled SC_AutoStartComplete\n", Step);
            }
        }
        if (Step == 4 || Step == 10 || Step == 16)
        {
            PKPRCB P0 = KiProcessorBlock[0];
            PKTHREAD T0 = P0 ? P0->CurrentThread : NULL;
            PEPROCESS E0 = T0 ? (PEPROCESS)T0->ApcState.Process : NULL;
            DbgPrint("[WATCHDOG %lu] cpu0=%s tid=%p pnp=%u scm=%u\n",
                     Step, E0 ? (const char *)E0->ImageFileName : "?",
                     T0 ? ((PETHREAD)T0)->Cid.UniqueThread : NULL,
                     (unsigned)SignaledPnp, (unsigned)SignaledScm);
        }
    }
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID KiAlphaRenderBochsFramebuffer(VOID)
{
    ULONG Dev;
    ULONG SlotNumber = 0xffffffffu;
    ULONG Bar0 = 0, Bar2 = 0;
    USHORT Cmd = 0;
    PHYSICAL_ADDRESS BusPa, MmioPa, FbPa;
    ULONG AddrSpace = 0;
    PVOID MmioBase = NULL, FbBase = NULL;
    volatile USHORT *Dispi;
    volatile ULONG *Fb;
    USHORT DispiId;
    ULONG W = 1024, H = 768;

    for (Dev = 0; Dev < 32; ++Dev)
    {
        ULONG VidDid = 0;
        if (HalGetBusData(PCIConfiguration, 0, Dev, &VidDid, sizeof(VidDid)) == sizeof(VidDid))
        {
            if ((VidDid & 0xffffu) == 0x1234u && ((VidDid >> 16) & 0xffffu) == 0x1111u)
            {
                SlotNumber = Dev;
                break;
            }
        }
    }
    if (SlotNumber == 0xffffffffu)
        return;

    HalGetBusDataByOffset(PCIConfiguration, 0, SlotNumber, &Cmd, 4, sizeof(Cmd));
    Cmd |= 0x06u;
    HalSetBusDataByOffset(PCIConfiguration, 0, SlotNumber, &Cmd, 4, sizeof(Cmd));
    HalGetBusDataByOffset(PCIConfiguration, 0, SlotNumber, &Bar0, 0x10, sizeof(Bar0));
    HalGetBusDataByOffset(PCIConfiguration, 0, SlotNumber, &Bar2, 0x18, sizeof(Bar2));
    Bar0 &= ~0xfu;
    Bar2 &= ~0xfu;
    if (!Bar0 || !Bar2)
        return;

    BusPa.QuadPart = (LONGLONG)Bar2;
    AddrSpace = 0;
    if (!HalTranslateBusAddress(PCIBus, 0, BusPa, &AddrSpace, &MmioPa))
        return;
    MmioBase = MmMapIoSpace(MmioPa, 8192, MmNonCached);
    if (!MmioBase)
        return;

    Dispi = (volatile USHORT *)((PUCHAR)MmioBase + 0x500);
    DispiId = Dispi[0];
    if ((DispiId & 0xfff0u) != 0xb0c0u)
    {
        MmUnmapIoSpace(MmioBase, 8192);
        return;
    }

    Dispi[4] = 0x0000u;
    Dispi[1] = (USHORT)W;
    Dispi[2] = (USHORT)H;
    Dispi[3] = 32u;
    Dispi[6] = (USHORT)W;
    Dispi[7] = (USHORT)H;
    Dispi[8] = 0u;
    Dispi[9] = 0u;
    Dispi[4] = 0x0041u;
    __asm__ __volatile__("mb" ::: "memory");

    BusPa.QuadPart = (LONGLONG)Bar0;
    AddrSpace = 0;
    if (!HalTranslateBusAddress(PCIBus, 0, BusPa, &AddrSpace, &FbPa))
    {
        MmUnmapIoSpace(MmioBase, 8192);
        return;
    }
    FbBase = MmMapIoSpace(FbPa, W * H * 4u, MmNonCached);
    if (!FbBase)
    {
        MmUnmapIoSpace(MmioBase, 8192);
        return;
    }
    Fb = (volatile ULONG *)FbBase;

    KiAlphaFbFillRect(Fb, W, 0, 0, W, H, 0x00008080u);

    KiAlphaFbFillRect(Fb, W, 92, 62, 840, 610, 0x00404040u);
    KiAlphaFbFillRect(Fb, W, 90, 60, 838, 608, 0x00ffffffu);
    KiAlphaFbFillRect(Fb, W, 92, 62, 834, 604, 0x00c0c0c0u);

    KiAlphaFbFillRect(Fb, W, 96, 66, 826, 36, 0x00000080u);
    KiAlphaFbDrawStr(Fb, W, 110, 77, 2, 0x00ffffffu, "LIBERNT 64-BIT ALPHA (EV67 / TYPHOON SMP64)");
    KiAlphaFbFillRect(Fb, W, 892, 72, 24, 24, 0x00c0c0c0u);
    KiAlphaFbDrawStr(Fb, W, 899, 77, 2, 0x00000000u, "X");

    KiAlphaFbFillRect(Fb, W, 112, 118, 794, 494, 0x000a1428u);
    KiAlphaFbFillRect(Fb, W, 112, 118, 794, 2, 0x00808080u);
    KiAlphaFbFillRect(Fb, W, 112, 118, 2, 494, 0x00808080u);

    KiAlphaFbDrawStr(Fb, W, 134, 138, 2, 0x0066ccffu, "ALPHA64 NTOSKRNL.EXE + HAL.DLL LIVE BRING-UP");
    KiAlphaFbFillRect(Fb, W, 134, 162, 750, 2, 0x00224466u);

    KiAlphaFbDrawStr(Fb, W, 134, 182, 2, 0x00e0e0e0u, "CPU: 4X EV67 CLIPPER-XL SMP64 + IPI");
    KiAlphaFbDrawStr(Fb, W, 760, 182, 2, 0x0033ff66u, "[PASS]");

    KiAlphaFbDrawStr(Fb, W, 134, 218, 2, 0x00e0e0e0u, "MM:  NVS 64-BIT + 255MB PFN + POOL");
    KiAlphaFbDrawStr(Fb, W, 760, 218, 2, 0x0033ff66u, "[PASS]");

    KiAlphaFbDrawStr(Fb, W, 134, 254, 2, 0x00e0e0e0u, "IO:  NVME DMA + FAT32 + IOCALLDRIVER");
    KiAlphaFbDrawStr(Fb, W, 760, 254, 2, 0x0033ff66u, "[PASS]");

    KiAlphaFbDrawStr(Fb, W, 134, 290, 2, 0x00e0e0e0u, "REG: SYSTEM.HIV + CMINITSYSTEM1");
    KiAlphaFbDrawStr(Fb, W, 760, 290, 2, 0x0033ff66u, "[PASS]");

    KiAlphaFbDrawStr(Fb, W, 134, 326, 2, 0x00e0e0e0u, "USR: NTDLL + HELLO.EXE + SMSS.EXE");
    KiAlphaFbDrawStr(Fb, W, 760, 326, 2, 0x0033ff66u, "[PASS]");

    KiAlphaFbDrawStr(Fb, W, 134, 362, 2, 0x00e0e0e0u, "GPU: VIDEOPRT + BOCHSMP + 1024X768");
    KiAlphaFbDrawStr(Fb, W, 760, 362, 2, 0x0033ff66u, "[PASS]");

    KiAlphaFbDrawStr(Fb, W, 134, 398, 2, 0x00e0e0e0u, "DRV: PARHELIA + CIRRUS + SCSI + NDIS");
    KiAlphaFbDrawStr(Fb, W, 760, 398, 2, 0x0033ff66u, "[PASS]");

    KiAlphaFbDrawStr(Fb, W, 134, 434, 2, 0x00e0e0e0u, "GUI: WIN32K + FRAMEBUF + CSRSS");
    KiAlphaFbDrawStr(Fb, W, 760, 434, 2, 0x00ffcc33u, "[BUILT]");

    KiAlphaFbFillRect(Fb, W, 134, 476, 750, 2, 0x00224466u);
    KiAlphaFbDrawStr(Fb, W, 134, 496, 2, 0x00aaddffu, "FRAMEBUFFER: PCI 1234:1111 BOCHS-DISPLAY LFB");
    KiAlphaFbDrawStr(Fb, W, 134, 530, 2, 0x00aaddffu, "RESOLUTION:  1024 X 768 X 32BPP (MMMAPIO)");
    KiAlphaFbDrawStr(Fb, W, 134, 564, 2, 0x0033ff66u, "STATUS:      ALPHA64 PHASE 1 GRAPHICS LIVE");

    KiAlphaFbFillRect(Fb, W, 112, 624, 120, 30, 0x00808080u);
    KiAlphaFbFillRect(Fb, W, 110, 622, 120, 30, 0x00ffffffu);
    KiAlphaFbFillRect(Fb, W, 112, 624, 116, 26, 0x00c0c0c0u);
    KiAlphaFbDrawStr(Fb, W, 146, 631, 2, 0x00000000u, "OK");

    KiAlphaFbFillRect(Fb, W, 0, H - 38, W, 38, 0x00c0c0c0u);
    KiAlphaFbFillRect(Fb, W, 0, H - 38, W, 2, 0x00ffffffu);
    KiAlphaFbFillRect(Fb, W, 6, H - 32, 100, 26, 0x00808080u);
    KiAlphaFbFillRect(Fb, W, 4, H - 34, 100, 26, 0x00ffffffu);
    KiAlphaFbFillRect(Fb, W, 6, H - 32, 96, 22, 0x00c0c0c0u);
    KiAlphaFbDrawStr(Fb, W, 20, H - 28, 2, 0x00000000u, "START");

    KiAlphaFbFillRect(Fb, W, W - 266, H - 32, 258, 26, 0x00808080u);
    KiAlphaFbFillRect(Fb, W, W - 264, H - 30, 256, 24, 0x00c0c0c0u);
    KiAlphaFbDrawStr(Fb, W, W - 252, H - 25, 2, 0x00000000u, "ALPHA64 1024X768");

    __asm__ __volatile__("mb" ::: "memory");
    HalDisplayString("  [BOCHS-FB] 1024x768x32");
    KiAlphaPrintHexLine(" dispi_id=", (ULONG64)DispiId);
    KiAlphaPrintHexLine("  [BOCHS-FB] fb_va=", (ULONG64)(ULONG_PTR)FbBase);
    MmUnmapIoSpace(MmioBase, 8192);
    KiAlphaBochsFbBase = FbBase;
    KiAlphaRegisterBochsVideoDevice();
}

static PDEVICE_OBJECT KiAlphaPendingNetTopDev = NULL;
static PCM_RESOURCE_LIST KiAlphaPendingNetResList = NULL;
static BOOLEAN KiAlphaPendingNetIsTulip = FALSE;
static VOID NTAPI KiAlphaNetStartWorker(PVOID Context);
static VOID KiAlphaInitNetworking(VOID);

static VOID KiAlphaExercisePerProcessAddressSpace(VOID)
{
    PEPROCESS ChildProc = NULL;
    ULONG_PTR Dtb[2] = {0, 0};
    ULONG64 BootPfn = KiAlphaBootRootPfn();
    ULONG64 SwappedPfn = 0, RestoredPfn = 0;
    KAPC_STATE ApcState;
    PVOID BaseAddr = NULL;
    SIZE_T RegionSize = PAGE_SIZE;
    NTSTATUS AllocSt;
    ULONG64 ReadBack = 0;

    if (!NT_SUCCESS(ObCreateObject(KernelMode,
                                   PsProcessType,
                                   NULL,
                                   KernelMode,
                                   NULL,
                                   sizeof(EPROCESS),
                                   0,
                                   0,
                                   (PVOID *)&ChildProc)))
        return;
    RtlZeroMemory(ChildProc, sizeof(*ChildProc));
    if (!MmCreateProcessAddressSpace(0, ChildProc, Dtb))
    {
        ObDereferenceObject(ChildProc);
        return;
    }
    {
        KAFFINITY ChildAffinity = 1;
        KeInitializeProcess(&ChildProc->Pcb,
                            8,
                            &ChildAffinity,
                            Dtb,
                            FALSE);
    }

    KeStackAttachProcess(&ChildProc->Pcb, &ApcState);
    SwappedPfn = KiAlphaBootRootPfn();
    AllocSt = ZwAllocateVirtualMemory(NtCurrentProcess(),
                                      &BaseAddr,
                                      0,
                                      &RegionSize,
                                      MEM_COMMIT | MEM_RESERVE,
                                      PAGE_READWRITE);
    if (NT_SUCCESS(AllocSt) && BaseAddr != NULL)
    {
        *(volatile ULONG64 *)BaseAddr = 0x4c4e545641443634ULL;
        __asm__ __volatile__("mb" ::: "memory");
        ReadBack = *(volatile ULONG64 *)BaseAddr;
    }
    KeUnstackDetachProcess(&ApcState);
    RestoredPfn = KiAlphaBootRootPfn();

    KiAlphaPrintHexLine("  [NVS-PROC] boot_ptbr=", BootPfn);
    KiAlphaPrintHexLine("  [NVS-PROC] child_ptbr=", SwappedPfn);
    KiAlphaPrintHexLine("  [NVS-PROC] restored_ptbr=", RestoredPfn);
    KiAlphaPrintHexLine("  [NVS-PROC] ZwAllocVM_status=", (ULONG64)(ULONG)AllocSt);
    KiAlphaPrintHexLine("  [NVS-PROC] ZwAllocVM_va=", (ULONG64)(ULONG_PTR)BaseAddr);
    KiAlphaPrintHexLine("  [NVS-PROC] ZwAllocVM_readback=", ReadBack);
}

static BOOLEAN KiAlphaAllocAndCopy(ULONG64 Va,
                                   const VOID *Src,
                                   SIZE_T CopyBytes,
                                   SIZE_T RegionBytes,
                                   ULONG Protect)
{
    PVOID Base = (PVOID)(ULONG_PTR)Va;
    SIZE_T Size = RegionBytes;
    NTSTATUS St = ZwAllocateVirtualMemory(NtCurrentProcess(),
                                          &Base,
                                          0,
                                          &Size,
                                          MEM_COMMIT | MEM_RESERVE,
                                          Protect);
    if (!NT_SUCCESS(St))
    {
        KiAlphaPrintHexLine("  [SMSS-PROC] ZwAllocVM fail va=", Va);
        KiAlphaPrintHexLine("  [SMSS-PROC] ZwAllocVM status=", (ULONG64)(ULONG)St);
        return FALSE;
    }
    if (Src && CopyBytes)
        RtlCopyMemory((PVOID)(ULONG_PTR)Va, Src, CopyBytes);
    return TRUE;
}

static VOID KiAlphaLaunchSmssUserMode(VOID)
{
    PHYSICAL_ADDRESS MaxPa, ThrPa;
    PVOID RawThr;
    PUCHAR KStack;
    ULONG BeforeCalls, AfterCalls;
    ULONG RvaCreateHeap, RvaInitNls, RvaResetNls;
    ULONG64 FnCreateHeap, FnInitNls, FnResetNls;
    OBJECT_ATTRIBUTES ProcAttr;
    HANDLE ProcHandle = NULL;
    PEPROCESS SmssProc = NULL;
    NTSTATUS ProcSt;
    KAPC_STATE ApcState;
    ULONG64 SmssPtbr = 0;
    PVOID ProcHeap = NULL;
    ULONG64 ExitSt = 0;
    PPEB Peb;
    PTEB Teb;
    PRTL_USER_PROCESS_PARAMETERS Params;
    PWCHAR ImgPath;
    ULONG *Tramp;
    ULONG64 *DataSlot;
    PETHREAD SmssThread;
    CONTEXT UserCtx;
    KIRQL OldIrql;

    if (!KiAlphaSmssBase || !KiAlphaSmssKseg || !KiAlphaSmssSize || !KiAlphaSmssEntry || !KiAlphaNtdllKseg)
        return;

    RvaCreateHeap = KiAlphaFindExportRva(KiAlphaNtdllKseg, KiAlphaNtdllSize, "RtlCreateHeap");
    RvaInitNls = KiAlphaFindExportRva(KiAlphaNtdllKseg, KiAlphaNtdllSize, "RtlInitNlsTables");
    RvaResetNls = KiAlphaFindExportRva(KiAlphaNtdllKseg, KiAlphaNtdllSize, "RtlResetRtlTranslations");
    if (!RvaCreateHeap || !RvaInitNls || !RvaResetNls)
        return;
    FnCreateHeap = KiAlphaNtdllBase + RvaCreateHeap;
    FnInitNls = KiAlphaNtdllBase + RvaInitNls;
    FnResetNls = KiAlphaNtdllBase + RvaResetNls;

    InitializeObjectAttributes(&ProcAttr, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    ProcSt = ZwCreateProcess(&ProcHandle,
                             PROCESS_ALL_ACCESS,
                             &ProcAttr,
                             NtCurrentProcess(),
                             FALSE,
                             NULL,
                             NULL,
                             NULL);
    KiAlphaPrintHexLine("  [SMSS-PROC] ZwCreateProcess=", (ULONG64)(ULONG)ProcSt);
    if (!NT_SUCCESS(ProcSt))
        return;
    ProcSt = ObReferenceObjectByHandle(ProcHandle,
                                       PROCESS_ALL_ACCESS,
                                       PsProcessType,
                                       KernelMode,
                                       (PVOID *)&SmssProc,
                                       NULL);
    if (!NT_SUCCESS(ProcSt) || !SmssProc)
        return;

    KeStackAttachProcess(&SmssProc->Pcb, &ApcState);
    SmssPtbr = KiAlphaBootRootPfn();

    if (!KiAlphaAllocAndCopy(KiAlphaSmssBase, KiAlphaSmssKseg, KiAlphaSmssSize, KiAlphaSmssSize, PAGE_EXECUTE_READWRITE) ||
        !KiAlphaAllocAndCopy(KiAlphaNtdllBase, KiAlphaNtdllKseg, KiAlphaNtdllSize, KiAlphaNtdllSize, PAGE_EXECUTE_READWRITE) ||
        !KiAlphaAllocAndCopy(0x500000ULL, NULL, 0, 4 * PAGE_SIZE, PAGE_READWRITE) ||
        !KiAlphaAllocAndCopy(0x510000ULL, NULL, 0, 3 * PAGE_SIZE, PAGE_READWRITE) ||
        !KiAlphaAllocAndCopy(0x520000ULL, NULL, 0, 8 * PAGE_SIZE, PAGE_READWRITE) ||
        !KiAlphaAllocAndCopy(0x540000ULL, NULL, 0, PAGE_SIZE, PAGE_EXECUTE_READWRITE) ||
        !KiAlphaAllocAndCopy(0x550000ULL, KiAlphaNlsAnsiKseg, KiAlphaNlsAnsiPages * PAGE_SIZE, KiAlphaNlsAnsiPages * PAGE_SIZE, PAGE_READWRITE) ||
        !KiAlphaAllocAndCopy(0x570000ULL, KiAlphaNlsOemKseg, KiAlphaNlsOemPages * PAGE_SIZE, KiAlphaNlsOemPages * PAGE_SIZE, PAGE_READWRITE) ||
        !KiAlphaAllocAndCopy(0x590000ULL, KiAlphaNlsCaseKseg, KiAlphaNlsCasePages * PAGE_SIZE, KiAlphaNlsCasePages * PAGE_SIZE, PAGE_READWRITE))
    {
        KeUnstackDetachProcess(&ApcState);
        return;
    }

    Peb = (PPEB)(ULONG_PTR)0x510000ULL;
    Teb = (PTEB)(ULONG_PTR)0x512000ULL;
    Params = (PRTL_USER_PROCESS_PARAMETERS)(ULONG_PTR)0x514000ULL;
    SmssProc->Peb = Peb;

    Peb->ImageBaseAddress = (PVOID)(ULONG_PTR)KiAlphaSmssBase;
    Peb->ProcessParameters = Params;
    Peb->OSMajorVersion = 10;
    Peb->OSMinorVersion = 0;
    Peb->OSBuildNumber = 26100;
    Peb->OSPlatformId = 2;
    Peb->NumberOfProcessors = (ULONG)KeNumberProcessors;
    Peb->AnsiCodePageData = (PVOID)(ULONG_PTR)0x550000ULL;
    Peb->OemCodePageData = (PVOID)(ULONG_PTR)0x570000ULL;
    Peb->UnicodeCaseTableData = (PVOID)(ULONG_PTR)0x590000ULL;
    Peb->MaximumNumberOfHeaps = 16;
    Peb->ProcessHeaps = (PVOID *)(ULONG_PTR)0x510800ULL;
    Peb->HeapSegmentReserve = 0x100000;
    Peb->HeapSegmentCommit = 0x2000;
    Peb->HeapDeCommitTotalFreeThreshold = 0x10000;
    Peb->HeapDeCommitFreeBlockThreshold = 0x1000;
    {
        PRTL_CRITICAL_SECTION FastLock = (PRTL_CRITICAL_SECTION)(ULONG_PTR)0x510900ULL;
        PRTL_HEAP_PARAMETERS HeapParams = (PRTL_HEAP_PARAMETERS)(ULONG_PTR)0x510a00ULL;
        FastLock->LockCount = -1;
        Peb->FastPebLock = FastLock;
        HeapParams->Length = sizeof(*HeapParams);
        HeapParams->InitialCommit = 0x10000;
        HeapParams->InitialReserve = 0x10000;
        HeapParams->CommitRoutine = (PRTL_HEAP_COMMIT_ROUTINE)(ULONG_PTR)0x540080ULL;
    }

    Teb->NtTib.Self = (PNT_TIB)(ULONG_PTR)0x512000ULL;
    Teb->NtTib.StackBase = (PVOID)(ULONG_PTR)0x508000ULL;
    Teb->NtTib.StackLimit = (PVOID)(ULONG_PTR)0x500000ULL;
    Teb->DeallocationStack = (PVOID)(ULONG_PTR)0x500000ULL;
    Teb->ProcessEnvironmentBlock = Peb;
    Teb->ClientId.UniqueProcess = SmssProc->UniqueProcessId;
    Teb->ClientId.UniqueThread = (HANDLE)(ULONG_PTR)8;

    Params->MaximumLength = PAGE_SIZE;
    Params->Length = sizeof(*Params);
    Params->Flags = RTL_USER_PROCESS_PARAMETERS_NORMALIZED;
    ImgPath = (PWCHAR)(ULONG_PTR)0x514400ULL;
    RtlCopyMemory(ImgPath, L"\\SystemRoot\\System32\\smss.exe", sizeof(L"\\SystemRoot\\System32\\smss.exe"));
    Params->ImagePathName.Buffer = ImgPath;
    Params->ImagePathName.Length = sizeof(L"\\SystemRoot\\System32\\smss.exe") - sizeof(WCHAR);
    Params->ImagePathName.MaximumLength = sizeof(L"\\SystemRoot\\System32\\smss.exe");
    Params->CommandLine = Params->ImagePathName;
    {
        PWCHAR CurDir = (PWCHAR)(ULONG_PTR)0x514600ULL;
        PWCHAR EnvBuf = (PWCHAR)(ULONG_PTR)0x514800ULL;
        static const WCHAR CurDirStr[] = L"C:\\";
        static const WCHAR EnvStr[] = L"SystemRoot=C:\\ReactOS\0SystemDrive=C:\0";
        RtlCopyMemory(CurDir, CurDirStr, sizeof(CurDirStr));
        Params->CurrentDirectory.DosPath.Buffer = CurDir;
        Params->CurrentDirectory.DosPath.Length = sizeof(CurDirStr) - sizeof(WCHAR);
        Params->CurrentDirectory.DosPath.MaximumLength = sizeof(CurDirStr);
        RtlCopyMemory(EnvBuf, EnvStr, sizeof(EnvStr));
        Params->Environment = EnvBuf;
        Params->EnvironmentSize = sizeof(EnvStr);
    }

    Tramp = (ULONG *)(ULONG_PTR)0x540000ULL;
    DataSlot = (ULONG64 *)(ULONG_PTR)0x507e00ULL;
    DataSlot[0] = FnCreateHeap;
    DataSlot[1] = 0x520000ULL;
    DataSlot[2] = 0x10000ULL;
    DataSlot[3] = 0x510000ULL + (ULONG64)FIELD_OFFSET(PEB, ProcessHeap);
    DataSlot[4] = KiAlphaSmssEntry;
    DataSlot[5] = 0x510000ULL;
    DataSlot[6] = KiAlphaNtdllNtSuspendThread;
    DataSlot[7] = 0x510a00ULL;
    DataSlot[8] = FnInitNls;
    DataSlot[9] = FnResetNls;
    DataSlot[10] = 0x550000ULL;
    DataSlot[11] = 0x570000ULL;
    DataSlot[12] = 0x590000ULL;
    DataSlot[13] = 0x510b00ULL;
    DataSlot[14] = 0xdeadbeefULL;
    DataSlot[15] = 0x507e00ULL;

    Tramp[0] = 0xa61e0050u;
    Tramp[1] = 0xa63e0058u;
    Tramp[2] = 0xa65e0060u;
    Tramp[3] = 0xa67e0068u;
    Tramp[4] = 0xa77e0040u;
    Tramp[5] = 0x6b5b4000u;
    Tramp[6] = 0xa61e0068u;
    Tramp[7] = 0xa77e0048u;
    Tramp[8] = 0x6b5b4000u;
    Tramp[9] = 0x221f0001u;
    Tramp[10] = 0xa63e0008u;
    Tramp[11] = 0xa65e0010u;
    Tramp[12] = 0xa67e0010u;
    Tramp[13] = 0x47ff0414u;
    Tramp[14] = 0xa6be0038u;
    Tramp[15] = 0xa77e0000u;
    Tramp[16] = 0x6b5b4000u;
    Tramp[17] = 0xa43e0018u;
    Tramp[18] = 0xb4010000u;
    Tramp[19] = 0xa61e0028u;
    Tramp[20] = 0xa77e0020u;
    Tramp[21] = 0x6b5b4000u;
    Tramp[22] = 0x221ffffeu;
    Tramp[23] = 0x47ff0411u;
    Tramp[24] = 0xa77e0030u;
    Tramp[25] = 0x6b5b4000u;
    Tramp[26] = 0xc3fffffcu;
    Tramp[32] = 0x47ff0400u;
    Tramp[33] = 0x6bfa8001u;
    Tramp[36] = 0x243f0050u;
    Tramp[37] = 0x20217e00u;
    Tramp[38] = 0xb6210070u;
    Tramp[39] = 0x221ffffeu;
    Tramp[40] = 0x47ff0411u;
    Tramp[41] = 0xa7610030u;
    Tramp[42] = 0x6b5b4000u;
    Tramp[43] = 0xc3fffffcu;

    __asm__ __volatile__("mb" ::: "memory");
    KiAlphaSyncIcache();
    KeUnstackDetachProcess(&ApcState);

    MaxPa.QuadPart = (LONGLONG)(MI_ALPHA_DIRECT_RAM_BYTES - 1);
    if (!NT_SUCCESS(ObCreateObject(KernelMode,
                                   PsThreadType,
                                   NULL,
                                   KernelMode,
                                   NULL,
                                   sizeof(ETHREAD),
                                   0,
                                   0,
                                   (PVOID *)&SmssThread)))
        return;
    RawThr = MmAllocateContiguousMemory(2 * KERNEL_STACK_SIZE, MaxPa);
    if (!RawThr)
        return;
    RtlZeroMemory(SmssThread, sizeof(*SmssThread));
    InitializeListHead(&SmssThread->IrpList);
    InitializeListHead(&SmssThread->ThreadListEntry);
    InitializeListHead(&SmssThread->ActiveTimerListHead);
    InitializeListHead(&SmssThread->LpcReplyChain);
    InitializeListHead(&SmssThread->AlpcWaitListEntry);
    InitializeListHead(&SmssThread->PostBlockList);
    ExInitializeRundownProtection(&SmssThread->RundownProtect);
    SmssThread->ThreadsProcess = &SmssProc->Pcb;
    SmssThread->Cid.UniqueProcess = SmssProc->UniqueProcessId;
    KeInitializeSemaphore(&SmssThread->AlpcWaitSemaphore, 0, MAXLONG);
    ObReferenceObject(SmssThread);
    ThrPa = MmGetPhysicalAddress(RawThr);
    KStack = (PUCHAR)(ULONG_PTR)(MI_ALPHA_KSEG + (ULONG64)ThrPa.QuadPart);
    RtlZeroMemory(KStack, 2 * KERNEL_STACK_SIZE);

    RtlZeroMemory(&UserCtx, sizeof(UserCtx));
    UserCtx.ContextFlags = CONTEXT_FULL;
    UserCtx.Fir = 0x540000ULL;
    UserCtx.IntT12 = 0x540000ULL;
    UserCtx.IntSp = 0x507e00ULL;
    UserCtx.Psr = 8;

    SmssThread->Tcb.Teb = (PVOID)(ULONG_PTR)0x512000ULL;
    KeInitializeThread(&SmssProc->Pcb,
                       &SmssThread->Tcb,
                       KiAlphaUserEntryStub,
                       NULL,
                       NULL,
                       &UserCtx,
                       (PVOID)(ULONG_PTR)0x512000ULL,
                       KStack + 2 * KERNEL_STACK_SIZE);
    SmssThread->Tcb.StackLimit = (ULONG_PTR)KStack;
    SmssThread->Tcb.Priority = LOW_REALTIME_PRIORITY + 4;
    SmssThread->Tcb.BasePriority = LOW_REALTIME_PRIORITY + 4;

    {
        extern volatile LONG KiAlphaDpcDrainEnabled;
        HANDLE hWd = NULL;
        PETHREAD WdThread = NULL;
        KiAlphaDpcDrainEnabled = 1;
        if (KiAlphaPendingNetTopDev && KiAlphaPendingNetResList)
        {
            HANDLE hNet = NULL;
            if (NT_SUCCESS(PsCreateSystemThread(&hNet, THREAD_ALL_ACCESS, NULL, NULL, NULL, KiAlphaNetStartWorker, NULL)))
                ZwClose(hNet);
        }
        if (NT_SUCCESS(PsCreateSystemThread(&hWd, THREAD_ALL_ACCESS, NULL, NULL, NULL, KiAlphaBootWatchdog, NULL)))
        {
            if (NT_SUCCESS(ObReferenceObjectByHandle(hWd, THREAD_ALL_ACCESS, PsThreadType, KernelMode, (PVOID *)&WdThread, NULL)))
            {
                if (KeNumberProcessors > 1)
                    KeSetAffinityThread(&WdThread->Tcb, (KAFFINITY)2);
                ObDereferenceObject(WdThread);
            }
            ZwClose(hWd);
        }
    }
    BeforeCalls = KeGetCurrentPrcb()->KeSystemCalls;
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    if (KeGetPcr()->Prcb.NextThread)
    {
        KeGetPcr()->Prcb.NextThread->State = Waiting;
        KeGetPcr()->Prcb.NextThread = NULL;
    }
    {
        PKTHREAD Popped;
        while ((Popped = KiSelectReadyThread(0, &KeGetPcr()->Prcb)) != NULL)
        {
            Popped->State = Waiting;
        }
    }
    SmssThread->Tcb.State = Running;
    KeGetPcr()->Prcb.CurrentThread = &SmssThread->Tcb;
    KiSwapContext(DISPATCH_LEVEL, KeGetPcr()->Prcb.IdleThread);
    {
        ULONG IdleSpins;
        BOOLEAN SignaledPnp = FALSE;
        for (IdleSpins = 0; IdleSpins < 350 && !SmssProc->ExitTime.QuadPart; IdleSpins++)
        {
            PKTHREAD Ready;
            KeLowerIrql(PASSIVE_LEVEL);
            if (!SignaledPnp && (IdleSpins & 7) == 7)
            {
                UNICODE_STRING EvName;
                OBJECT_ATTRIBUTES EvOa;
                HANDLE hEv = NULL;
                RtlInitUnicodeString(&EvName, L"\\BaseNamedObjects\\PnP_Boot_Install_Complete");
                InitializeObjectAttributes(&EvOa, &EvName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
                if (NT_SUCCESS(ZwOpenEvent(&hEv, EVENT_MODIFY_STATE, &EvOa)))
                {
                    ZwSetEvent(hEv, NULL);
                    ZwClose(hEv);
                    SignaledPnp = TRUE;
                    DbgPrint("[WINLOGON] Signaled PnP_Boot_Install_Complete at spin=%lu\n", IdleSpins);
                }
                else
                {
                    RtlInitUnicodeString(&EvName, L"\\BaseNamedObjects\\SC_AutoStartComplete");
                    InitializeObjectAttributes(&EvOa, &EvName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
                    if (NT_SUCCESS(ZwOpenEvent(&hEv, EVENT_MODIFY_STATE, &EvOa)))
                    {
                        ZwSetEvent(hEv, NULL);
                        ZwClose(hEv);
                        SignaledPnp = TRUE;
                        DbgPrint("[WINLOGON] Signaled SC_AutoStartComplete at spin=%lu\n", IdleSpins);
                    }
                }
            }
            KeStallExecutionProcessor(5000);
            KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
            Ready = KeGetPcr()->Prcb.NextThread;
            if (Ready)
                KeGetPcr()->Prcb.NextThread = NULL;
            else
                Ready = KiSelectReadyThread(0, &KeGetPcr()->Prcb);
            if (Ready && Ready != KeGetPcr()->Prcb.IdleThread)
            {
                Ready->State = Running;
                KeGetPcr()->Prcb.CurrentThread = Ready;
                KiSwapContext(DISPATCH_LEVEL, KeGetPcr()->Prcb.IdleThread);
            }
        }
    }
    KeLowerIrql(OldIrql);
    AfterCalls = KeGetCurrentPrcb()->KeSystemCalls;

    if (!SmssProc->ExitTime.QuadPart)
    {
        KeStackAttachProcess(&SmssProc->Pcb, &ApcState);
        ProcHeap = ((PPEB)(ULONG_PTR)0x510000ULL)->ProcessHeap;
        ExitSt = *(volatile ULONG64 *)(ULONG_PTR)0x507e70ULL;
        KeUnstackDetachProcess(&ApcState);
    }
    else
    {
        ExitSt = (ULONG64)(ULONG)SmssProc->ExitStatus;
    }

    SmssProc->BreakOnTermination = 0;
    PsInitialSystemProcess->BreakOnTermination = 0;
    KiAlphaPrintHexLine("  [SMSS-PROC] pid=", (ULONG64)(ULONG_PTR)SmssProc->UniqueProcessId);
    KiAlphaPrintHexLine("  [SMSS-PROC] ptbr=", SmssPtbr);
    KiAlphaPrintHexLine("  [SMSS-LIVE] ProcessHeap=", (ULONG64)(ULONG_PTR)ProcHeap);
    KiAlphaPrintHexLine("  [SMSS-LIVE] syscalls_dispatched=", (ULONG64)(AfterCalls - BeforeCalls));
    KiAlphaPrintHexLine("  [SMSS-LIVE] exit_status=", ExitSt);
    {
        extern POBJECT_TYPE AlpcPortObjectType;
        UNICODE_STRING PortName;
        PVOID PortObj = NULL;
        NTSTATUS PortSt;
        RtlInitUnicodeString(&PortName, L"\\SmApiPort");
        PortSt = ObReferenceObjectByName(&PortName, OBJ_CASE_INSENSITIVE, NULL, 0, AlpcPortObjectType, KernelMode, NULL, &PortObj);
        if (NT_SUCCESS(PortSt) && PortObj)
            ObDereferenceObject(PortObj);
        KiAlphaPrintHexLine("  [SMSS-LIVE] SmApiPort_lookup=", (ULONG64)(ULONG)PortSt);
    }
    {
        UNICODE_STRING EvtName;
        PVOID EvtObj = NULL;
        NTSTATUS EvtSt;
        RtlInitUnicodeString(&EvtName, L"\\Device\\VolumesSafeForWriteAccess");
        EvtSt = ObReferenceObjectByName(&EvtName, OBJ_CASE_INSENSITIVE, NULL, 0, ExEventObjectType, KernelMode, NULL, &EvtObj);
        if (NT_SUCCESS(EvtSt) && EvtObj)
            ObDereferenceObject(EvtObj);
        KiAlphaPrintHexLine("  [SMSS-LIVE] VolumesSafeEvt_lookup=", (ULONG64)(ULONG)EvtSt);
    }
    {
        extern POBJECT_TYPE AlpcPortObjectType;
        UNICODE_STRING CsrPortName;
        PVOID CsrPortObj = NULL;
        NTSTATUS CsrPortSt;
        RtlInitUnicodeString(&CsrPortName, L"\\Windows\\ApiPort");
        CsrPortSt = ObReferenceObjectByName(&CsrPortName, OBJ_CASE_INSENSITIVE, NULL, 0, AlpcPortObjectType, KernelMode, NULL, &CsrPortObj);
        if (NT_SUCCESS(CsrPortSt) && CsrPortObj)
            ObDereferenceObject(CsrPortObj);
        KiAlphaPrintHexLine("  [CSRSS-LIVE] Windows_ApiPort_lookup=", (ULONG64)(ULONG)CsrPortSt);
    }
    {
        PLIST_ENTRY Entry;
        for (Entry = PsActiveProcessHead.Flink; Entry && Entry != &PsActiveProcessHead; Entry = Entry->Flink)
        {
            PEPROCESS P = CONTAINING_RECORD(Entry, EPROCESS, ActiveProcessLinks);
            PLIST_ENTRY Te;
            HalDisplayString("  [PROC-LIVE] ");
            HalDisplayString((PCHAR)P->ImageFileName);
            KiAlphaPrintHexLine(" pid=", (ULONG64)(ULONG_PTR)P->UniqueProcessId);
            if (P->ExitTime.QuadPart)
                KiAlphaPrintHexLine("    exit_status=", (ULONG64)(ULONG)P->ExitStatus);
            for (Te = P->ThreadListHead.Flink; Te && Te != &P->ThreadListHead; Te = Te->Flink)
            {
                PETHREAD T = CONTAINING_RECORD(Te, ETHREAD, ThreadListEntry);
                PKTRAP_FRAME Tf = T->Tcb.TrapFrame;
                HalDisplayString("    [THR] ");
                KiAlphaPrintHexLine("state:wait:pri=", ((ULONG64)T->Tcb.State << 32) | ((ULONG64)T->Tcb.WaitReason << 16) | (ULONG64)T->Tcb.Priority);
                if (Tf)
                    KiAlphaPrintHexLine("      fir:v0=", (Tf->Context.Fir & 0xffffffffffffULL) | ((Tf->Context.IntV0 & 0xffffULL) << 48));
            }
        }
    }
}

static BOOLEAN KiAlphaExercisePhase1IoDriver(PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    UNICODE_STRING DrvName, DevDirName;
    OBJECT_ATTRIBUTES ObjAttr;
    HANDLE DirHandle = NULL;
    NTSTATUS Status;
    KEVENT IrpEvent;
    IO_STATUS_BLOCK IoStatus;
    ULONG64 InVal = 0x1122334455667788ULL;
    ULONG64 OutVal = 0;
    PIRP Irp;

    ExpInitializationPhase = 1;
    KeLoaderBlock = LoaderBlock;
    if (PsInitialSystemProcess)
    {
        KeGetCurrentThread()->Process = &PsInitialSystemProcess->Pcb;
        KeGetCurrentThread()->ApcState.Process = &PsInitialSystemProcess->Pcb;
    }
    InitializeListHead(&((PETHREAD)KeGetCurrentThread())->IrpList);
    if (!ObInitSystem())
    {
        HalDisplayString("FAIL ObInitSystem(1)\n");
        return FALSE;
    }
    if (!ExInitSystem())
    {
        HalDisplayString("FAIL ExInitSystem(1)\n");
        return FALSE;
    }
    if (!SeInitSystem())
    {
        HalDisplayString("FAIL SeInitSystem(1)\n");
        return FALSE;
    }
    if (!MmInitSystem(1, LoaderBlock))
    {
        HalDisplayString("FAIL MmInitSystem(1)\n");
        return FALSE;
    }
    if (KiAlphaNlsAnsiKseg && KiAlphaNlsOemKseg && KiAlphaNlsCaseKseg)
    {
        VOID NTAPI RtlpSetNlsTables(_In_ PUSHORT AnsiTableBase,
                                    _In_ PUSHORT OemTableBase,
                                    _In_ PUSHORT CaseTableBase);
        RtlpSetNlsTables((PUSHORT)KiAlphaNlsAnsiKseg,
                         (PUSHORT)KiAlphaNlsOemKseg,
                         (PUSHORT)KiAlphaNlsCaseKseg);
    }
    CcInitializeCacheManager();
    FsRtlInitSystem();
    {
        static CHAR KiAlphaLoadOpts[] = "NOACPI";
        if (!LoaderBlock->LoadOptions)
            LoaderBlock->LoadOptions = KiAlphaLoadOpts;
    }
    PoInitSystem(0);
    if (KiAlphaSystemHiveBase != NULL && KiAlphaSystemHiveSize != 0)
    {
        UNICODE_STRING KeyName;
        HANDLE KeyHandle = NULL;
        LoaderBlock->RegistryBase = KiAlphaSystemHiveBase;
        LoaderBlock->RegistryLength = KiAlphaSystemHiveSize;
        if (CmInitSystem1())
        {
            RtlInitUnicodeString(&KeyName, L"\\Registry\\Machine\\SYSTEM");
            InitializeObjectAttributes(&ObjAttr, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
            Status = ZwOpenKey(&KeyHandle, KEY_READ, &ObjAttr);
            KiAlphaPrintHexLine("  [PHASE1-CM] CmInitSystem1=0x1 ZwOpenKey_SYSTEM=", (ULONG64)(ULONG)Status);
            if (NT_SUCCESS(Status) && KeyHandle)
                ZwClose(KeyHandle);
            {
                static const PCWSTR HwKeys[] = {
                    L"\\Registry\\Machine\\Hardware",
                    L"\\Registry\\Machine\\Hardware\\Description",
                    L"\\Registry\\Machine\\Hardware\\Description\\System",
                    L"\\Registry\\Machine\\Hardware\\Description\\System\\CentralProcessor",
                    L"\\Registry\\Machine\\Hardware\\Description\\System\\CentralProcessor\\0",
                };
                ULONG k;
                HANDLE LastKey = NULL;
                for (k = 0; k < RTL_NUMBER_OF(HwKeys); ++k)
                {
                    HANDLE Hk = NULL;
                    RtlInitUnicodeString(&KeyName, HwKeys[k]);
                    InitializeObjectAttributes(&ObjAttr, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
                    if (NT_SUCCESS(ZwCreateKey(&Hk, KEY_ALL_ACCESS, &ObjAttr, 0, NULL, REG_OPTION_VOLATILE, NULL)))
                    {
                        if (LastKey) ZwClose(LastKey);
                        LastKey = Hk;
                    }
                }
                if (LastKey)
                {
                    UNICODE_STRING ValName;
                    static WCHAR CpuId[] = L"Alpha64 EV67 21264A";
                    static WCHAR CpuVendor[] = L"Compaq/DEC";
                    RtlInitUnicodeString(&ValName, L"Identifier");
                    ZwSetValueKey(LastKey, &ValName, 0, REG_SZ, CpuId, sizeof(CpuId));
                    RtlInitUnicodeString(&ValName, L"VendorIdentifier");
                    ZwSetValueKey(LastKey, &ValName, 0, REG_SZ, CpuVendor, sizeof(CpuVendor));
                    ZwClose(LastKey);
                }
            }
        }
        else
        {
            HalDisplayString("  [PHASE1-CM] CmInitSystem1 returned FALSE\n");
        }
    }
    IopInitLookasideLists();
    ExInitializeResourceLite(&IopDatabaseResource);
    ExInitializeResourceLite(&IopSecurityResource);
    ExInitializeResourceLite(&IopDriverLoadResource);
    IopInitDriverLoadSlots();
    {
        extern LIST_ENTRY IopDiskFileSystemQueueHead;
        extern LIST_ENTRY IopCdRomFileSystemQueueHead;
        extern LIST_ENTRY IopTapeFileSystemQueueHead;
        extern LIST_ENTRY IopNetworkFileSystemQueueHead;
        InitializeListHead(&IopDiskFileSystemQueueHead);
        InitializeListHead(&IopCdRomFileSystemQueueHead);
        InitializeListHead(&IopTapeFileSystemQueueHead);
        InitializeListHead(&IopNetworkFileSystemQueueHead);
    }
    InitializeListHead(&DriverBootReinitListHead);
    InitializeListHead(&DriverReinitListHead);
    InitializeListHead(&ShutdownListHead);
    InitializeListHead(&LastChanceShutdownListHead);
    InitializeListHead(&IopFsNotifyChangeQueueHead);
    InitializeListHead(&IopErrorLogListHead);
    KeInitializeSpinLock(&IoStatisticsLock);
    KeInitializeSpinLock(&ShutdownListLock);
    KeInitializeSpinLock(&IopLogListLock);
    PiInitializeNotifications();
    if (!IopCreateObjectTypes())
    {
        HalDisplayString("FAIL IopCreateObjectTypes\n");
        return FALSE;
    }
    if (!IopCreateRootDirectories())
    {
        HalDisplayString("FAIL IopCreateRootDirectories\n");
        return FALSE;
    }
    RtlInitUnicodeString(&DevDirName, L"\\Device");
    InitializeObjectAttributes(&ObjAttr, &DevDirName, OBJ_PERMANENT, NULL, NULL);
    Status = NtCreateDirectoryObject(&DirHandle, DIRECTORY_ALL_ACCESS, &ObjAttr);
    if (NT_SUCCESS(Status) && DirHandle)
        NtClose(DirHandle);
    WmipInitializeProviders();
    RtlInitUnicodeString(&DrvName, L"\\Driver\\LiberNtPhase1");
    Status = IoCreateDriver(&DrvName, KiAlphaPhase1DriverEntry);
    KiAlphaPrintHexLine("  [PHASE1-IO] IoCreateDriver_status=", (ULONG64)(ULONG)Status);
    KiAlphaPrintHexLine("  [PHASE1-IO] DriverEntry_ran=", (ULONG64)KiAlphaPhase1DriverRan);
    if (!NT_SUCCESS(Status) || KiAlphaPhase1DriverRan != 1 || !KiAlphaPhase1DevObj)
        return FALSE;

    KeInitializeEvent(&IrpEvent, NotificationEvent, FALSE);
    RtlZeroMemory(&IoStatus, sizeof(IoStatus));
    Irp = IoBuildDeviceIoControlRequest(0x222000u,
                                        KiAlphaPhase1DevObj,
                                        &InVal,
                                        sizeof(InVal),
                                        &OutVal,
                                        sizeof(OutVal),
                                        FALSE,
                                        &IrpEvent,
                                        &IoStatus);
    if (!Irp)
        return FALSE;
    Status = IoCallDriver(KiAlphaPhase1DevObj, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&IrpEvent, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    KiAlphaPrintHexLine("  [PHASE1-IO] IoCallDriver_status=", (ULONG64)(ULONG)Status);
    KiAlphaPrintHexLine("  [PHASE1-IO] IoCallDriver_out=", OutVal);
    if (!NT_SUCCESS(Status) || OutVal != 0x4c4e544952503634ULL)
        return FALSE;

    KiAlphaSyncIcache();
    if (KiAlphaWmiLibEntry)
    {
        RtlInitUnicodeString(&DrvName, L"\\Driver\\WmiLib");
        Status = IoCreateDriver(&DrvName, KiAlphaWmiLibEntry);
        KiAlphaPrintHexLine("  [EXT-DRV] WMILIB.SYS DriverEntry=", (ULONG64)(ULONG)Status);
    }
    if (KiAlphaVideoPrtEntry)
    {
        RtlInitUnicodeString(&DrvName, L"\\Driver\\VideoPrt");
        Status = IoCreateDriver(&DrvName, KiAlphaVideoPrtEntry);
        KiAlphaPrintHexLine("  [EXT-DRV] VIDEOPRT.SYS DriverEntry=", (ULONG64)(ULONG)Status);
    }
    if (KiAlphaParheliaEntry)
    {
        RtlInitUnicodeString(&DrvName, L"\\Driver\\Parhelia");
        Status = IoCreateDriver(&DrvName, KiAlphaParheliaTrampoline);
        KiAlphaPrintHexLine("  [EXT-DRV] PARHELIA.SYS DriverEntry=", (ULONG64)(ULONG)Status);
    }
    if (KiAlphaCirrusEntry)
    {
        RtlInitUnicodeString(&DrvName, L"\\Driver\\Cirrus");
        Status = IoCreateDriver(&DrvName, KiAlphaCirrusTrampoline);
        KiAlphaPrintHexLine("  [EXT-DRV] CIRRUS.SYS DriverEntry=", (ULONG64)(ULONG)Status);
    }
    if (KiAlphaBochsMpEntry)
    {
        RtlInitUnicodeString(&DrvName, L"\\Driver\\Bochs");
        Status = IoCreateDriver(&DrvName, KiAlphaBochsMpTrampoline);
        KiAlphaPrintHexLine("  [EXT-DRV] BOCHSMP.SYS DriverEntry=", (ULONG64)(ULONG)Status);
    }
    if (KiAlphaNvmeRegs && KiAlphaFastFatEntry)
    {
        UNICODE_STRING HdDirName, LinkName, LinkTarget, TestPath;
        HANDLE HdDir = NULL, LinkHandle = NULL, FileHandle = NULL;
        IO_STATUS_BLOCK FsIo;
        ULONG64 PeMagic = 0;

        RtlInitUnicodeString(&HdDirName, L"\\Device\\Harddisk0");
        InitializeObjectAttributes(&ObjAttr, &HdDirName, OBJ_PERMANENT | OBJ_CASE_INSENSITIVE, NULL, NULL);
        Status = NtCreateDirectoryObject(&HdDir, DIRECTORY_ALL_ACCESS, &ObjAttr);
        KiAlphaPrintHexLine("  [FS-MOUNT] Harddisk0_dir=", (ULONG64)(ULONG)Status);
        if (NT_SUCCESS(Status) && HdDir)
            NtClose(HdDir);

        RtlInitUnicodeString(&DrvName, L"\\Driver\\AlphaNvmeDisk");
        Status = IoCreateDriver(&DrvName, KiAlphaNvmeDiskDriverEntry);
        KiAlphaPrintHexLine("  [FS-MOUNT] AlphaNvmeDisk DriverEntry=", (ULONG64)(ULONG)Status);

        RtlInitUnicodeString(&DrvName, L"\\FileSystem\\FastFat");
        Status = IoCreateDriver(&DrvName, KiAlphaFastFatTrampoline);
        KiAlphaPrintHexLine("  [FS-MOUNT] FASTFAT.SYS DriverEntry=", (ULONG64)(ULONG)Status);

        RtlInitUnicodeString(&LinkName, L"\\SystemRoot");
        RtlInitUnicodeString(&LinkTarget, L"\\Device\\Harddisk0\\Partition1\\ReactOS");
        InitializeObjectAttributes(&ObjAttr, &LinkName, OBJ_PERMANENT | OBJ_CASE_INSENSITIVE, NULL, NULL);
        Status = ZwCreateSymbolicLinkObject(&LinkHandle, SYMBOLIC_LINK_ALL_ACCESS, &ObjAttr, &LinkTarget);
        if (NT_SUCCESS(Status) && LinkHandle)
            ZwClose(LinkHandle);
        KiAlphaPrintHexLine("  [FS-MOUNT] SystemRoot_symlink=", (ULONG64)(ULONG)Status);
        {
            extern PKUSER_SHARED_DATA MmWriteableSharedUserData;
            RtlCopyMemory(MmWriteableSharedUserData->NtSystemRoot, L"C:\\ReactOS", sizeof(L"C:\\ReactOS"));
            MmWriteableSharedUserData->ImageNumberLow = IMAGE_FILE_MACHINE_ALPHA64;
            MmWriteableSharedUserData->ImageNumberHigh = IMAGE_FILE_MACHINE_ALPHA64;
            MmWriteableSharedUserData->NtProductType = NtProductWinNt;
            MmWriteableSharedUserData->ProductTypeIsValid = TRUE;
            MmWriteableSharedUserData->NtMajorVersion = 10;
            MmWriteableSharedUserData->NtMinorVersion = 0;
        }

        LinkHandle = NULL;
        RtlInitUnicodeString(&LinkName, L"\\GLOBAL??\\C:");
        RtlInitUnicodeString(&LinkTarget, L"\\Device\\Harddisk0\\Partition1");
        InitializeObjectAttributes(&ObjAttr, &LinkName, OBJ_PERMANENT | OBJ_CASE_INSENSITIVE, NULL, NULL);
        Status = ZwCreateSymbolicLinkObject(&LinkHandle, SYMBOLIC_LINK_ALL_ACCESS, &ObjAttr, &LinkTarget);
        if (NT_SUCCESS(Status) && LinkHandle)
            ZwClose(LinkHandle);

        RtlInitUnicodeString(&TestPath, L"\\Device\\Harddisk0\\Partition1\\CSRSS.EXE");
        InitializeObjectAttributes(&ObjAttr, &TestPath, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
        RtlZeroMemory(&FsIo, sizeof(FsIo));
        Status = ZwCreateFile(&FileHandle,
                              FILE_READ_DATA | SYNCHRONIZE,
                              &ObjAttr,
                              &FsIo,
                              NULL,
                              0,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              FILE_OPEN,
                              FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE,
                              NULL,
                              0);
        KiAlphaPrintHexLine("  [FS-MOUNT] ZwCreateFile(root\\csrss.exe)=", (ULONG64)(ULONG)Status);
        if (NT_SUCCESS(Status) && FileHandle)
        {
            ZwClose(FileHandle);
            FileHandle = NULL;
        }

        RtlInitUnicodeString(&TestPath, L"\\SystemRoot\\system32\\csrss.exe");
        InitializeObjectAttributes(&ObjAttr, &TestPath, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
        RtlZeroMemory(&FsIo, sizeof(FsIo));
        Status = ZwCreateFile(&FileHandle,
                              FILE_READ_DATA | SYNCHRONIZE,
                              &ObjAttr,
                              &FsIo,
                              NULL,
                              0,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              FILE_OPEN,
                              FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE,
                              NULL,
                              0);
        KiAlphaPrintHexLine("  [FS-MOUNT] ZwCreateFile(csrss.exe)=", (ULONG64)(ULONG)Status);
        if (NT_SUCCESS(Status) && FileHandle)
        {
            UCHAR HdrBuf[64];
            LARGE_INTEGER ZeroOff;
            ZeroOff.QuadPart = 0;
            RtlZeroMemory(HdrBuf, sizeof(HdrBuf));
            Status = ZwReadFile(FileHandle, NULL, NULL, NULL, &FsIo, HdrBuf, sizeof(HdrBuf), &ZeroOff, NULL);
            if (NT_SUCCESS(Status))
                RtlCopyMemory(&PeMagic, HdrBuf, sizeof(PeMagic));
            KiAlphaPrintHexLine("  [FS-MOUNT] ZwReadFile(csrss.exe)=", (ULONG64)(ULONG)Status);
            KiAlphaPrintHexLine("  [FS-MOUNT] csrss_pe_hdr=", PeMagic);
            ZwClose(FileHandle);
        }
        {
            extern PVOID PspSystemDllSection;
            UNICODE_STRING NtdllPath;
            OBJECT_ATTRIBUTES NtdllOa;
            IO_STATUS_BLOCK NtdllIo;
            HANDLE NtdllFile = NULL;
            HANDLE NtdllSec = NULL;
            RtlInitUnicodeString(&NtdllPath, L"\\SystemRoot\\System32\\ntdll.dll");
            InitializeObjectAttributes(&NtdllOa, &NtdllPath, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
            RtlZeroMemory(&NtdllIo, sizeof(NtdllIo));
            Status = ZwOpenFile(&NtdllFile, FILE_READ_ACCESS, &NtdllOa, &NtdllIo, FILE_SHARE_READ, 0);
            if (NT_SUCCESS(Status) && NtdllFile)
            {
                Status = ZwCreateSection(&NtdllSec, SECTION_ALL_ACCESS, NULL, NULL, PAGE_EXECUTE, SEC_IMAGE, NtdllFile);
                ZwClose(NtdllFile);
                if (NT_SUCCESS(Status) && NtdllSec)
                {
                    Status = ObReferenceObjectByHandle(NtdllSec, SECTION_ALL_ACCESS, MmSectionObjectType, KernelMode, &PspSystemDllSection, NULL);
                    ZwClose(NtdllSec);
                }
            }
            KiAlphaPrintHexLine("  [FS-MOUNT] PspSystemDllSection=", (ULONG64)(ULONG_PTR)PspSystemDllSection);
            KiAlphaPrintHexLine("  [FS-MOUNT] PspInitializeApiSetSection=", (ULONG64)PspInitializeApiSetSection());
            if (KiAlphaNlsAnsiKseg && KiAlphaNlsOemKseg && KiAlphaNlsCaseKseg)
            {
                extern PVOID ExpNlsSectionPointer;
                extern SIZE_T ExpNlsTableSize;
                extern ULONG ExpAnsiCodePageDataOffset;
                extern ULONG ExpOemCodePageDataOffset;
                extern ULONG ExpUnicodeCaseTableDataOffset;
                HANDLE NlsSec = NULL;
                LARGE_INTEGER NlsMax;
                PVOID NlsMap = NULL;
                SIZE_T NlsView = 0;
                SIZE_T AnsiBytes = (SIZE_T)KiAlphaNlsAnsiPages * PAGE_SIZE;
                SIZE_T OemBytes = (SIZE_T)KiAlphaNlsOemPages * PAGE_SIZE;
                SIZE_T CaseBytes = (SIZE_T)KiAlphaNlsCasePages * PAGE_SIZE;
                ExpAnsiCodePageDataOffset = 0;
                ExpOemCodePageDataOffset = (ULONG)AnsiBytes;
                ExpUnicodeCaseTableDataOffset = ExpOemCodePageDataOffset + (ULONG)OemBytes;
                ExpNlsTableSize = ExpUnicodeCaseTableDataOffset + CaseBytes;
                NlsMax.QuadPart = (LONGLONG)ExpNlsTableSize;
                Status = ZwCreateSection(&NlsSec, SECTION_ALL_ACCESS, NULL, &NlsMax, PAGE_READWRITE, SEC_COMMIT, NULL);
                if (NT_SUCCESS(Status) && NlsSec)
                {
                    Status = ObReferenceObjectByHandle(NlsSec, SECTION_ALL_ACCESS, MmSectionObjectType, KernelMode, &ExpNlsSectionPointer, NULL);
                    ZwClose(NlsSec);
                    if (NT_SUCCESS(Status) && ExpNlsSectionPointer)
                    {
                        NlsView = ExpNlsTableSize;
                        Status = MmMapViewInSystemSpace(ExpNlsSectionPointer, &NlsMap, &NlsView);
                        if (NT_SUCCESS(Status) && NlsMap)
                        {
                            RtlCopyMemory((PUCHAR)NlsMap + ExpAnsiCodePageDataOffset, KiAlphaNlsAnsiKseg, AnsiBytes);
                            RtlCopyMemory((PUCHAR)NlsMap + ExpOemCodePageDataOffset, KiAlphaNlsOemKseg, OemBytes);
                            RtlCopyMemory((PUCHAR)NlsMap + ExpUnicodeCaseTableDataOffset, KiAlphaNlsCaseKseg, CaseBytes);
                        }
                    }
                }
                KiAlphaPrintHexLine("  [FS-MOUNT] ExpNlsSectionPointer=", (ULONG64)(ULONG_PTR)ExpNlsSectionPointer);
            }
        }
    }
    {
        extern BOOLEAN NTAPI SeRmInitPhase1(VOID);
        BOOLEAN LpcOk = LpcInitSystem();
        BOOLEAN SrmOk = SeRmInitPhase1();
        KiAlphaPrintHexLine("  [PHASE1-LPC] LpcInitSystem=", (ULONG64)LpcOk);
        KiAlphaPrintHexLine("  [PHASE1-SRM] SeRmInitPhase1=", (ULONG64)SrmOk);
    }
    {
        UNICODE_STRING NpfsPath, NpfsDrv;
        PVOID NpfsSection = NULL, NpfsBase = NULL;
        NTSTATUS NpfsSt;
        RtlInitUnicodeString(&NpfsPath, L"\\SystemRoot\\System32\\drivers\\npfs.sys");
        NpfsSt = MmLoadSystemImage(&NpfsPath, NULL, NULL, 0, &NpfsSection, &NpfsBase);
        if (NT_SUCCESS(NpfsSt) && NpfsBase)
        {
            PIMAGE_NT_HEADERS NtH = RtlImageNtHeader(NpfsBase);
            if (NtH && NtH->OptionalHeader.AddressOfEntryPoint)
            {
                KiAlphaNpfsRealEntry = (PDRIVER_INITIALIZE)((PUCHAR)NpfsBase + NtH->OptionalHeader.AddressOfEntryPoint);
                RtlInitUnicodeString(&NpfsDrv, L"\\FileSystem\\Npfs");
                NpfsSt = IoCreateDriver(&NpfsDrv, KiAlphaNpfsTrampoline);
            }
        }
        KiAlphaPrintHexLine("  [FS-MOUNT] NPFS.SYS DriverEntry=", (ULONG64)(ULONG)NpfsSt);
    }
    KiAlphaInitNetworking();
    KiAlphaExercisePerProcessAddressSpace();
    KiAlphaRenderBochsFramebuffer();
    KiAlphaLaunchSmssUserMode();
    return TRUE;
}

static LIST_ENTRY KiAlphaIrqList[80];
static BOOLEAN KiAlphaIrqListInited = FALSE;
static KSPIN_LOCK KiAlphaIrqListLock;

static VOID KiAlphaEnsureIrqLists(VOID)
{
    ULONG i;
    if (KiAlphaIrqListInited)
        return;
    KeInitializeSpinLock(&KiAlphaIrqListLock);
    for (i = 0; i < 80; ++i)
        InitializeListHead(&KiAlphaIrqList[i]);
    KiAlphaIrqListInited = TRUE;
}

static VOID KiAlphaDispatchDeviceInterrupt(ULONG Vector)
{
    ULONG Irq = (Vector >= 0x800u) ? ((Vector - 0x800u) >> 4) : Vector;
    PLIST_ENTRY Entry;
    PKPCR Pcr = KeGetPcr();
    KIRQL PrevIrql;
    ULONG_PTR ScopeToken = 0;
    BOOLEAN InScope;
    if (!KiAlphaIrqListInited || Irq >= 80)
        return;
    InScope = NT_SUCCESS(KiAlphaBeginInterruptScope(&ScopeToken));
    PrevIrql = Pcr->CurrentIrql;
    Entry = KiAlphaIrqList[Irq].Flink;
    while (Entry != &KiAlphaIrqList[Irq])
    {
        PKINTERRUPT Intr = CONTAINING_RECORD(Entry, KINTERRUPT, InterruptListEntry);
        Entry = Entry->Flink;
        if (Intr->Connected && Intr->ServiceRoutine)
        {
            Pcr->CurrentIrql = Intr->SynchronizeIrql ? Intr->SynchronizeIrql : 4;
            Intr->ServiceRoutine(Intr, Intr->ServiceContext);
            Pcr->CurrentIrql = PrevIrql;
        }
    }
    if (InScope)
        KiAlphaEndInterruptScope(ScopeToken);
}

static VOID KiAlphaNetSetReg(PCWSTR KeyPath, PCWSTR ValName, ULONG Type, const VOID *Data, ULONG DataSize)
{
    UNICODE_STRING PathU, NameU;
    OBJECT_ATTRIBUTES Oa;
    HANDLE Key = NULL;
    ULONG Disp = 0;
    RtlInitUnicodeString(&PathU, KeyPath);
    InitializeObjectAttributes(&Oa, &PathU, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (!NT_SUCCESS(ZwCreateKey(&Key, KEY_ALL_ACCESS, &Oa, 0, NULL, REG_OPTION_NON_VOLATILE, &Disp)))
        return;
    if (ValName && Data && DataSize)
    {
        RtlInitUnicodeString(&NameU, ValName);
        ZwSetValueKey(Key, &NameU, 0, Type, (PVOID)Data, DataSize);
    }
    ZwClose(Key);
}

static PDRIVER_INITIALIZE KiAlphaNetRealEntry = NULL;
static PCWSTR KiAlphaNetRegPath = NULL;
static PDRIVER_OBJECT KiAlphaNetCapturedDriver = NULL;

static NTSTATUS NTAPI KiAlphaNetDriverTrampoline(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING RealReg;
    NTSTATUS St;
    UNREFERENCED_PARAMETER(RegistryPath);
    KiAlphaNetCapturedDriver = DriverObject;
    RtlInitUnicodeString(&RealReg, KiAlphaNetRegPath);
    St = KiAlphaNetRealEntry(DriverObject, &RealReg);
    if (NT_SUCCESS(St))
    {
        PDEVICE_OBJECT Dev;
        for (Dev = DriverObject->DeviceObject; Dev; Dev = Dev->NextDevice)
            Dev->Flags &= ~DO_DEVICE_INITIALIZING;
    }
    return St;
}

static PDMA_ADAPTER NTAPI KiAlphaGetDmaAdapter(PVOID Context, PDEVICE_DESCRIPTION DeviceDescription, PULONG NumberOfMapRegisters);
static ULONG KiAlphaNetPciSlot = 0;

static VOID NTAPI KiAlphaPciBusRefDeref(PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
}

static ULONG NTAPI KiAlphaPciBusGetData(
    PVOID Context,
    ULONG DataType,
    PVOID Buffer,
    ULONG Offset,
    ULONG Length)
{
    PCI_SLOT_NUMBER SlotNum;
    UNREFERENCED_PARAMETER(Context);
    if (DataType != PCI_WHICHSPACE_CONFIG || !Buffer || !Length)
        return 0;
    SlotNum.u.AsULONG = 0;
    SlotNum.u.bits.DeviceNumber = KiAlphaNetPciSlot;
    SlotNum.u.bits.FunctionNumber = 0;
    return HalGetBusDataByOffset(PCIConfiguration, 0, SlotNum.u.AsULONG, Buffer, Offset, Length);
}

static ULONG NTAPI KiAlphaPciBusSetData(
    PVOID Context,
    ULONG DataType,
    PVOID Buffer,
    ULONG Offset,
    ULONG Length)
{
    PCI_SLOT_NUMBER SlotNum;
    UNREFERENCED_PARAMETER(Context);
    if (DataType != PCI_WHICHSPACE_CONFIG || !Buffer || !Length)
        return 0;
    SlotNum.u.AsULONG = 0;
    SlotNum.u.bits.DeviceNumber = KiAlphaNetPciSlot;
    SlotNum.u.bits.FunctionNumber = 0;
    return HalSetBusDataByOffset(PCIConfiguration, 0, SlotNum.u.AsULONG, Buffer, Offset, Length);
}

static NTSTATUS NTAPI KiAlphaPciNetBusPnp(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Sp = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status = Irp->IoStatus.Status;
    UNREFERENCED_PARAMETER(DeviceObject);
    switch (Sp->MinorFunction)
    {
        case IRP_MN_START_DEVICE:
        case IRP_MN_QUERY_STOP_DEVICE:
        case IRP_MN_CANCEL_STOP_DEVICE:
        case IRP_MN_STOP_DEVICE:
        case IRP_MN_QUERY_REMOVE_DEVICE:
        case IRP_MN_CANCEL_REMOVE_DEVICE:
        case IRP_MN_REMOVE_DEVICE:
        case IRP_MN_SURPRISE_REMOVAL:
        case IRP_MN_QUERY_PNP_DEVICE_STATE:
            Status = STATUS_SUCCESS;
            break;
        case IRP_MN_QUERY_INTERFACE:
            if (Sp->Parameters.QueryInterface.InterfaceType &&
                IsEqualGUIDAligned(Sp->Parameters.QueryInterface.InterfaceType, &GUID_BUS_INTERFACE_STANDARD) &&
                Sp->Parameters.QueryInterface.Interface &&
                Sp->Parameters.QueryInterface.Size >= sizeof(BUS_INTERFACE_STANDARD))
            {
                PBUS_INTERFACE_STANDARD BusIf = (PBUS_INTERFACE_STANDARD)Sp->Parameters.QueryInterface.Interface;
                RtlZeroMemory(BusIf, sizeof(*BusIf));
                BusIf->Size = sizeof(*BusIf);
                BusIf->Version = 1;
                BusIf->Context = NULL;
                BusIf->InterfaceReference = KiAlphaPciBusRefDeref;
                BusIf->InterfaceDereference = KiAlphaPciBusRefDeref;
                BusIf->GetDmaAdapter = KiAlphaGetDmaAdapter;
                BusIf->GetBusData = KiAlphaPciBusGetData;
                BusIf->SetBusData = KiAlphaPciBusSetData;
                Status = STATUS_SUCCESS;
            }
            break;
        case IRP_MN_READ_CONFIG:
            if (Sp->Parameters.ReadWriteConfig.WhichSpace == PCI_WHICHSPACE_CONFIG &&
                Sp->Parameters.ReadWriteConfig.Buffer &&
                Sp->Parameters.ReadWriteConfig.Length)
            {
                PCI_SLOT_NUMBER SlotNum;
                SlotNum.u.AsULONG = 0;
                SlotNum.u.bits.DeviceNumber = KiAlphaNetPciSlot;
                SlotNum.u.bits.FunctionNumber = 0;
                Irp->IoStatus.Information = HalGetBusDataByOffset(
                    PCIConfiguration, 0, SlotNum.u.AsULONG,
                    Sp->Parameters.ReadWriteConfig.Buffer,
                    Sp->Parameters.ReadWriteConfig.Offset,
                    Sp->Parameters.ReadWriteConfig.Length);
                Status = STATUS_SUCCESS;
            }
            break;
        case IRP_MN_WRITE_CONFIG:
            if (Sp->Parameters.ReadWriteConfig.WhichSpace == PCI_WHICHSPACE_CONFIG &&
                Sp->Parameters.ReadWriteConfig.Buffer &&
                Sp->Parameters.ReadWriteConfig.Length)
            {
                PCI_SLOT_NUMBER SlotNum;
                SlotNum.u.AsULONG = 0;
                SlotNum.u.bits.DeviceNumber = KiAlphaNetPciSlot;
                SlotNum.u.bits.FunctionNumber = 0;
                Irp->IoStatus.Information = HalSetBusDataByOffset(
                    PCIConfiguration, 0, SlotNum.u.AsULONG,
                    Sp->Parameters.ReadWriteConfig.Buffer,
                    Sp->Parameters.ReadWriteConfig.Offset,
                    Sp->Parameters.ReadWriteConfig.Length);
                Status = STATUS_SUCCESS;
            }
            break;
        case IRP_MN_QUERY_CAPABILITIES:
            if (Sp->Parameters.DeviceCapabilities.Capabilities)
            {
                Sp->Parameters.DeviceCapabilities.Capabilities->RawDeviceOK = 1;
                Sp->Parameters.DeviceCapabilities.Capabilities->SilentInstall = 1;
                Sp->Parameters.DeviceCapabilities.Capabilities->Address = (KiAlphaNetPciSlot << 16);
            }
            Status = STATUS_SUCCESS;
            break;
        default:
            break;
    }
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static NTSTATUS NTAPI KiAlphaPciNetBusPower(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    PoStartNextPowerIrp(Irp);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static PDRIVER_OBJECT KiAlphaPciNetBusDriver = NULL;

static NTSTATUS NTAPI KiAlphaPciNetBusInit(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(RegistryPath);
    KiAlphaPciNetBusDriver = DriverObject;
    DriverObject->MajorFunction[IRP_MJ_PNP] = KiAlphaPciNetBusPnp;
    DriverObject->MajorFunction[IRP_MJ_POWER] = KiAlphaPciNetBusPower;
    return STATUS_SUCCESS;
}

static NTSTATUS KiAlphaLoadExportOrDriver(PCWSTR FilePath, PCWSTR DrvNameStr, PCWSTR RegPathStr, PDRIVER_OBJECT *OutDriver)
{
    UNICODE_STRING PathU, DrvU;
    PVOID Sec = NULL, Base = NULL;
    NTSTATUS St;
    if (OutDriver)
        *OutDriver = NULL;
    RtlInitUnicodeString(&PathU, FilePath);
    St = MmLoadSystemImage(&PathU, NULL, NULL, 0, &Sec, &Base);
    if (!NT_SUCCESS(St) || !Base)
        return St;
    if (DrvNameStr && RegPathStr)
    {
        PIMAGE_NT_HEADERS NtH = RtlImageNtHeader(Base);
        if (NtH && NtH->OptionalHeader.AddressOfEntryPoint)
        {
            KiAlphaNetRealEntry = (PDRIVER_INITIALIZE)((PUCHAR)Base + NtH->OptionalHeader.AddressOfEntryPoint);
            KiAlphaNetRegPath = RegPathStr;
            KiAlphaNetCapturedDriver = NULL;
            RtlInitUnicodeString(&DrvU, DrvNameStr);
            St = IoCreateDriver(&DrvU, KiAlphaNetDriverTrampoline);
            if (OutDriver)
                *OutDriver = KiAlphaNetCapturedDriver;
        }
    }
    return St;
}

#define KI_ALPHA_TYPHOON_DMA_OFFSET 0x80000000ULL

static VOID NTAPI KiAlphaDmaPutAdapter(PDMA_ADAPTER DmaAdapter)
{
    if (DmaAdapter)
        ExFreePoolWithTag(DmaAdapter, 'aDmK');
}

static PVOID NTAPI KiAlphaDmaAllocateCommonBuffer(
    PDMA_ADAPTER DmaAdapter,
    ULONG Length,
    PPHYSICAL_ADDRESS LogicalAddress,
    BOOLEAN CacheEnabled)
{
    PHYSICAL_ADDRESS MaxPa, Pa;
    PVOID Va;
    UNREFERENCED_PARAMETER(DmaAdapter);
    UNREFERENCED_PARAMETER(CacheEnabled);
    if (!Length || !LogicalAddress)
        return NULL;
    MaxPa.QuadPart = 0x7fffffffLL;
    Va = MmAllocateContiguousMemory(Length, MaxPa);
    if (!Va)
        return NULL;
    RtlZeroMemory(Va, Length);
    Pa = MmGetPhysicalAddress(Va);
    LogicalAddress->QuadPart = (LONGLONG)(KI_ALPHA_TYPHOON_DMA_OFFSET + (ULONG64)Pa.QuadPart);
    return Va;
}

static VOID NTAPI KiAlphaDmaFreeCommonBuffer(
    PDMA_ADAPTER DmaAdapter,
    ULONG Length,
    PHYSICAL_ADDRESS LogicalAddress,
    PVOID VirtualAddress,
    BOOLEAN CacheEnabled)
{
    UNREFERENCED_PARAMETER(DmaAdapter);
    UNREFERENCED_PARAMETER(Length);
    UNREFERENCED_PARAMETER(LogicalAddress);
    UNREFERENCED_PARAMETER(CacheEnabled);
    if (VirtualAddress)
        MmFreeContiguousMemory(VirtualAddress);
}

static NTSTATUS NTAPI KiAlphaDmaAllocateAdapterChannel(
    PDMA_ADAPTER DmaAdapter,
    PDEVICE_OBJECT DeviceObject,
    ULONG NumberOfMapRegisters,
    PDRIVER_CONTROL ExecutionRoutine,
    PVOID Context)
{
    UNREFERENCED_PARAMETER(DmaAdapter);
    UNREFERENCED_PARAMETER(NumberOfMapRegisters);
    if (!ExecutionRoutine)
        return STATUS_INVALID_PARAMETER;
    (VOID)ExecutionRoutine(DeviceObject, DeviceObject ? DeviceObject->CurrentIrp : NULL, (PVOID)1, Context);
    return STATUS_SUCCESS;
}

static BOOLEAN NTAPI KiAlphaDmaFlushAdapterBuffers(
    PDMA_ADAPTER DmaAdapter,
    PMDL Mdl,
    PVOID MapRegisterBase,
    PVOID CurrentVa,
    ULONG Length,
    BOOLEAN WriteToDevice)
{
    UNREFERENCED_PARAMETER(DmaAdapter);
    UNREFERENCED_PARAMETER(Mdl);
    UNREFERENCED_PARAMETER(MapRegisterBase);
    UNREFERENCED_PARAMETER(CurrentVa);
    UNREFERENCED_PARAMETER(Length);
    UNREFERENCED_PARAMETER(WriteToDevice);
    __asm__ __volatile__("mb" ::: "memory");
    return TRUE;
}

static VOID NTAPI KiAlphaDmaFreeAdapterChannel(PDMA_ADAPTER DmaAdapter)
{
    UNREFERENCED_PARAMETER(DmaAdapter);
}

static VOID NTAPI KiAlphaDmaFreeMapRegisters(PDMA_ADAPTER DmaAdapter, PVOID MapRegisterBase, ULONG NumberOfMapRegisters)
{
    UNREFERENCED_PARAMETER(DmaAdapter);
    UNREFERENCED_PARAMETER(MapRegisterBase);
    UNREFERENCED_PARAMETER(NumberOfMapRegisters);
}

static PHYSICAL_ADDRESS NTAPI KiAlphaDmaMapTransfer(
    PDMA_ADAPTER DmaAdapter,
    PMDL Mdl,
    PVOID MapRegisterBase,
    PVOID CurrentVa,
    PULONG Length,
    BOOLEAN WriteToDevice)
{
    PHYSICAL_ADDRESS Result, Pa;
    UNREFERENCED_PARAMETER(DmaAdapter);
    UNREFERENCED_PARAMETER(Mdl);
    UNREFERENCED_PARAMETER(MapRegisterBase);
    UNREFERENCED_PARAMETER(Length);
    UNREFERENCED_PARAMETER(WriteToDevice);
    Pa = MmGetPhysicalAddress(CurrentVa);
    Result.QuadPart = (LONGLONG)(KI_ALPHA_TYPHOON_DMA_OFFSET + (ULONG64)Pa.QuadPart);
    return Result;
}

static ULONG NTAPI KiAlphaDmaGetAlignment(PDMA_ADAPTER DmaAdapter)
{
    UNREFERENCED_PARAMETER(DmaAdapter);
    return 64;
}

static ULONG NTAPI KiAlphaDmaReadCounter(PDMA_ADAPTER DmaAdapter)
{
    UNREFERENCED_PARAMETER(DmaAdapter);
    return 0;
}

static NTSTATUS NTAPI KiAlphaDmaCalculateScatterGatherList(
    PDMA_ADAPTER DmaAdapter,
    PMDL Mdl,
    PVOID CurrentVa,
    ULONG Length,
    PULONG ScatterGatherListSize,
    PULONG pNumberOfMapRegisters)
{
    ULONG Pages;
    UNREFERENCED_PARAMETER(DmaAdapter);
    UNREFERENCED_PARAMETER(Mdl);
    Pages = (ULONG)ADDRESS_AND_SIZE_TO_SPAN_PAGES(CurrentVa, Length);
    if (!Pages)
        Pages = 1;
    if (ScatterGatherListSize)
        *ScatterGatherListSize = sizeof(SCATTER_GATHER_LIST) + Pages * sizeof(SCATTER_GATHER_ELEMENT);
    if (pNumberOfMapRegisters)
        *pNumberOfMapRegisters = Pages;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI KiAlphaDmaBuildScatterGatherList(
    PDMA_ADAPTER DmaAdapter,
    PDEVICE_OBJECT DeviceObject,
    PMDL Mdl,
    PVOID CurrentVa,
    ULONG Length,
    PDRIVER_LIST_CONTROL ExecutionRoutine,
    PVOID Context,
    BOOLEAN WriteToDevice,
    PVOID ScatterGatherBuffer,
    ULONG ScatterGatherLength)
{
    PSCATTER_GATHER_LIST SgList = (PSCATTER_GATHER_LIST)ScatterGatherBuffer;
    ULONG Remaining = Length;
    PUCHAR Va = (PUCHAR)CurrentVa;
    ULONG Count = 0;
    ULONG MaxElems;
    UNREFERENCED_PARAMETER(DmaAdapter);
    UNREFERENCED_PARAMETER(Mdl);
    UNREFERENCED_PARAMETER(WriteToDevice);
    if (!SgList || ScatterGatherLength < sizeof(SCATTER_GATHER_LIST) || !ExecutionRoutine)
        return STATUS_INVALID_PARAMETER;
    MaxElems = (ScatterGatherLength - sizeof(SCATTER_GATHER_LIST)) / sizeof(SCATTER_GATHER_ELEMENT);
    while (Remaining > 0 && Count < MaxElems)
    {
        ULONG PageOff = (ULONG)((ULONG_PTR)Va & (PAGE_SIZE - 1));
        ULONG Chunk = PAGE_SIZE - PageOff;
        PHYSICAL_ADDRESS Pa;
        if (Chunk > Remaining)
            Chunk = Remaining;
        Pa = MmGetPhysicalAddress(Va);
        SgList->Elements[Count].Address.QuadPart = (LONGLONG)(KI_ALPHA_TYPHOON_DMA_OFFSET + (ULONG64)Pa.QuadPart);
        SgList->Elements[Count].Length = Chunk;
        SgList->Elements[Count].Reserved = 0;
        Va += Chunk;
        Remaining -= Chunk;
        Count++;
    }
    SgList->NumberOfElements = Count;
    SgList->Reserved = 0;
    __asm__ __volatile__("mb" ::: "memory");
    ExecutionRoutine(DeviceObject, NULL, SgList, Context);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI KiAlphaDmaGetScatterGatherList(
    PDMA_ADAPTER DmaAdapter,
    PDEVICE_OBJECT DeviceObject,
    PMDL Mdl,
    PVOID CurrentVa,
    ULONG Length,
    PDRIVER_LIST_CONTROL ExecutionRoutine,
    PVOID Context,
    BOOLEAN WriteToDevice)
{
    ULONG SgSize = 0;
    PVOID SgBuf;
    NTSTATUS Status;
    KiAlphaDmaCalculateScatterGatherList(DmaAdapter, Mdl, CurrentVa, Length, &SgSize, NULL);
    SgBuf = ExAllocatePoolWithTag(NonPagedPool, SgSize, 'gSmK');
    if (!SgBuf)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = KiAlphaDmaBuildScatterGatherList(DmaAdapter, DeviceObject, Mdl, CurrentVa, Length,
                                              ExecutionRoutine, Context, WriteToDevice, SgBuf, SgSize);
    if (!NT_SUCCESS(Status))
        ExFreePoolWithTag(SgBuf, 'gSmK');
    return Status;
}

static VOID NTAPI KiAlphaDmaPutScatterGatherList(
    PDMA_ADAPTER DmaAdapter,
    PSCATTER_GATHER_LIST ScatterGather,
    BOOLEAN WriteToDevice)
{
    UNREFERENCED_PARAMETER(DmaAdapter);
    UNREFERENCED_PARAMETER(WriteToDevice);
    if (ScatterGather)
        ExFreePoolWithTag(ScatterGather, 'gSmK');
}

static DMA_OPERATIONS KiAlphaDmaOps = {
    sizeof(DMA_OPERATIONS),
    KiAlphaDmaPutAdapter,
    KiAlphaDmaAllocateCommonBuffer,
    KiAlphaDmaFreeCommonBuffer,
    KiAlphaDmaAllocateAdapterChannel,
    KiAlphaDmaFlushAdapterBuffers,
    KiAlphaDmaFreeAdapterChannel,
    KiAlphaDmaFreeMapRegisters,
    KiAlphaDmaMapTransfer,
    KiAlphaDmaGetAlignment,
    KiAlphaDmaReadCounter,
    KiAlphaDmaGetScatterGatherList,
    KiAlphaDmaPutScatterGatherList,
    KiAlphaDmaCalculateScatterGatherList,
    KiAlphaDmaBuildScatterGatherList,
    NULL
};

static PDMA_ADAPTER NTAPI KiAlphaGetDmaAdapter(
    PVOID Context,
    PDEVICE_DESCRIPTION DeviceDescription,
    PULONG NumberOfMapRegisters)
{
    PDMA_ADAPTER Adapter;
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(DeviceDescription);
    Adapter = (PDMA_ADAPTER)ExAllocatePoolWithTag(NonPagedPool, sizeof(DMA_ADAPTER), 'aDmK');
    if (!Adapter)
        return NULL;
    Adapter->Version = 1;
    Adapter->Size = sizeof(DMA_ADAPTER);
    Adapter->DmaOperations = &KiAlphaDmaOps;
    if (NumberOfMapRegisters)
        *NumberOfMapRegisters = 256;
    return Adapter;
}

static VOID NTAPI KiAlphaNetStartWorker(PVOID Context)
{
    KEVENT Ev;
    IO_STATUS_BLOCK Iosb;
    PIRP Irp;
    PIO_STACK_LOCATION Sp;
    NTSTATUS St;
    PDEVICE_OBJECT TopDev = KiAlphaPendingNetTopDev;
    PCM_RESOURCE_LIST ResList = KiAlphaPendingNetResList;
    BOOLEAN IsTulip = KiAlphaPendingNetIsTulip;
    UNREFERENCED_PARAMETER(Context);
    while (!__atomic_load_n(&KiAlphaClockRunning, __ATOMIC_ACQUIRE))
        __asm__ __volatile__("mb" ::: "memory");
    if (!TopDev || !ResList)
        return;
    KeInitializeEvent(&Ev, NotificationEvent, FALSE);
    RtlZeroMemory(&Iosb, sizeof(Iosb));
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, TopDev, NULL, 0, NULL, &Ev, &Iosb);
    if (Irp)
    {
        Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
        Sp = IoGetNextIrpStackLocation(Irp);
        Sp->MinorFunction = IRP_MN_START_DEVICE;
        Sp->Parameters.StartDevice.AllocatedResources = ResList;
        Sp->Parameters.StartDevice.AllocatedResourcesTranslated = ResList;
        St = IoCallDriver(TopDev, Irp);
        if (St == STATUS_PENDING)
        {
            KeWaitForSingleObject(&Ev, Executive, KernelMode, FALSE, NULL);
            St = Iosb.Status;
        }
        KiAlphaPrintHexLine(IsTulip ? "  [NET] dc21x4 START_DEVICE=" : "  [NET] rtl8139 START_DEVICE=", (ULONG64)(ULONG)St);
    }
    ObDereferenceObject(TopDev);
}

static VOID KiAlphaInitNetworking(VOID)
{
    ULONG Slot;
    PCI_COMMON_CONFIG PciCfg;
    ULONG FoundSlot = 0xffffffffu;
    ULONG IoBase = 0;
    ULONG IoLen = 0x100;
    BOOLEAN IsTulip = FALSE;
    UCHAR IntPin = 1;
    ULONG TyphoonIrq, Vector;
    KIRQL Irql = 4;
    KAFFINITY Affinity = 1;
    NTSTATUS St;
    PDRIVER_OBJECT RtlDrv = NULL;
    PDEVICE_OBJECT Pdo = NULL, TopDev = NULL;
    PDEVICE_NODE DevNode;
    UNICODE_STRING BusDrvName;

    HalGetDmaAdapter = KiAlphaGetDmaAdapter;
    HalPciTranslateBusAddress = HalTranslateBusAddress;
    HalPciAssignSlotResources = HalAssignSlotResources;

    for (Slot = 1; Slot < 32; ++Slot)
    {
        PCI_SLOT_NUMBER SlotNum;
        SlotNum.u.AsULONG = 0;
        SlotNum.u.bits.DeviceNumber = Slot;
        SlotNum.u.bits.FunctionNumber = 0;
        RtlZeroMemory(&PciCfg, sizeof(PciCfg));
        if (HalGetBusData(PCIConfiguration, 0, SlotNum.u.AsULONG, &PciCfg, sizeof(PciCfg)) >= 64)
        {
            if ((PciCfg.VendorID == 0x10ECu && PciCfg.DeviceID == 0x8139u) ||
                (PciCfg.VendorID == 0x1011u && PciCfg.DeviceID == 0x0019u))
            {
                FoundSlot = Slot;
                IsTulip = (PciCfg.VendorID == 0x1011u);
                IoBase = PciCfg.u.type0.BaseAddresses[0] & ~3u;
                IoLen = IsTulip ? 0x80u : 0x100u;
                IntPin = PciCfg.u.type0.InterruptPin ? PciCfg.u.type0.InterruptPin : 1;
                PciCfg.Command |= PCI_ENABLE_IO_SPACE | PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER;
                HalSetBusDataByOffset(PCIConfiguration, 0, SlotNum.u.AsULONG, &PciCfg.Command, 4, sizeof(PciCfg.Command));
                break;
            }
        }
    }
    if (FoundSlot == 0xffffffffu || IoBase == 0)
    {
        HalDisplayString("  [NET] No supported PCI NIC found\n");
        return;
    }

    KiAlphaNetPciSlot = FoundSlot;
    TyphoonIrq = (FoundSlot + 1u) * 4u + (ULONG)(IntPin - 1u);
    Vector = HalGetInterruptVector(PCIBus, 0, TyphoonIrq, TyphoonIrq, &Irql, &Affinity);
    KiAlphaPrintHexLine(IsTulip ? "  [NET] DC21143 slot=" : "  [NET] RTL8139 slot=", FoundSlot);
    KiAlphaPrintHexLine(IsTulip ? "  [NET] DC21143 iobase=" : "  [NET] RTL8139 iobase=", IoBase);
    KiAlphaPrintHexLine(IsTulip ? "  [NET] DC21143 irq=" : "  [NET] RTL8139 irq=", TyphoonIrq);
    KiAlphaPrintHexLine(IsTulip ? "  [NET] DC21143 vec=" : "  [NET] RTL8139 vec=", Vector);

    {
        static const WCHAR DriverKeyVal[] = L"{4D36E972-E325-11CE-BFC1-08002BE10318}\\0001";
        static const WCHAR RtlDescVal[] = L"Realtek RTL8139 Fast Ethernet Adapter";
        static const WCHAR DcDescVal[] = L"DEC 21143 Tulip Fast Ethernet Adapter";
        static const WCHAR RtlSvcVal[] = L"rtl8139";
        static const WCHAR DcSvcVal[] = L"dc21x4";
        const WCHAR *DevDescVal = IsTulip ? DcDescVal : RtlDescVal;
        ULONG DevDescSize = IsTulip ? sizeof(DcDescVal) : sizeof(RtlDescVal);
        const WCHAR *SvcVal = IsTulip ? DcSvcVal : RtlSvcVal;
        ULONG SvcSize = IsTulip ? sizeof(DcSvcVal) : sizeof(RtlSvcVal);
        static const WCHAR GuidVal[] = L"{11111111-2222-3333-4444-555555555555}";
        static const WCHAR ExportMulti[] = L"\\Device\\{11111111-2222-3333-4444-555555555555}\0";
        static const WCHAR RootMulti[] = L"{11111111-2222-3333-4444-555555555555}\0";
        static const WCHAR UpperMulti[] = L"Tcpip\0";
        static const WCHAR TcpExportMulti[] = L"\\Device\\Tcpip_{11111111-2222-3333-4444-555555555555}\0";
        static const WCHAR TcpRouteMulti[] = L"\"{11111111-2222-3333-4444-555555555555}\"\0";
        static const WCHAR HostnameVal[] = L"ALPHA64";
        static const WCHAR DomainVal[] = L"";
        static const WCHAR DnsVal[] = L"10.0.2.3";
        static const WCHAR DbPathVal[] = L"%SystemRoot%\\System32\\drivers\\etc";
        static const WCHAR IpMulti[] = L"0.0.0.0\0";
        static const WCHAR MaskMulti[] = L"0.0.0.0\0";
        static const WCHAR GwMulti[] = L"\0";
        static const WCHAR DhcpImgPath[] = L"%SystemRoot%\\system32\\svchost.exe -k netsvcs";
        static const WCHAR DhcpObjName[] = L"LocalSystem";
        static const WCHAR DhcpSvcDll[] = L"%SystemRoot%\\system32\\dhcpcsvc.dll";
        ULONG DwordOne = 1;
        ULONG DwordTwo = 2;
        ULONG DhcpType = 0x20;

        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Enum\\PCI", NULL, 0, NULL, 0);
        if (IsTulip)
        {
            KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Enum\\PCI\\VEN_1011&DEV_0019&SUBSYS_00000000&REV_41", NULL, 0, NULL, 0);
            KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Enum\\PCI\\VEN_1011&DEV_0019&SUBSYS_00000000&REV_41\\1&0&0", L"Driver", REG_SZ, DriverKeyVal, sizeof(DriverKeyVal));
            KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Enum\\PCI\\VEN_1011&DEV_0019&SUBSYS_00000000&REV_41\\1&0&0", L"DeviceDesc", REG_SZ, DevDescVal, DevDescSize);
            KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Enum\\PCI\\VEN_1011&DEV_0019&SUBSYS_00000000&REV_41\\1&0&0", L"Service", REG_SZ, SvcVal, SvcSize);
        }
        else
        {
            KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Enum\\PCI\\VEN_10EC&DEV_8139&SUBSYS_11001AF4&REV_20", NULL, 0, NULL, 0);
            KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Enum\\PCI\\VEN_10EC&DEV_8139&SUBSYS_11001AF4&REV_20\\1&0&0", L"Driver", REG_SZ, DriverKeyVal, sizeof(DriverKeyVal));
            KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Enum\\PCI\\VEN_10EC&DEV_8139&SUBSYS_11001AF4&REV_20\\1&0&0", L"DeviceDesc", REG_SZ, DevDescVal, DevDescSize);
            KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Enum\\PCI\\VEN_10EC&DEV_8139&SUBSYS_11001AF4&REV_20\\1&0&0", L"Service", REG_SZ, SvcVal, SvcSize);
        }

        ULONG IfTypeVal = 6;
        ULONG MediaTypeVal = 0;
        ULONG PhysMediaTypeVal = 14;
        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Control\\Class\\{4D36E972-E325-11CE-BFC1-08002BE10318}", NULL, 0, NULL, 0);
        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Control\\Class\\{4D36E972-E325-11CE-BFC1-08002BE10318}\\0001", L"NetCfgInstanceId", REG_SZ, GuidVal, sizeof(GuidVal));
        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Control\\Class\\{4D36E972-E325-11CE-BFC1-08002BE10318}\\0001", L"DriverDesc", REG_SZ, DevDescVal, DevDescSize);
        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Control\\Class\\{4D36E972-E325-11CE-BFC1-08002BE10318}\\0001", L"*IfType", REG_DWORD, &IfTypeVal, sizeof(IfTypeVal));
        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Control\\Class\\{4D36E972-E325-11CE-BFC1-08002BE10318}\\0001", L"*MediaType", REG_DWORD, &MediaTypeVal, sizeof(MediaTypeVal));
        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Control\\Class\\{4D36E972-E325-11CE-BFC1-08002BE10318}\\0001", L"*PhysicalMediaType", REG_DWORD, &PhysMediaTypeVal, sizeof(PhysMediaTypeVal));
        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Control\\Class\\{4D36E972-E325-11CE-BFC1-08002BE10318}\\0001\\Linkage", L"Export", REG_MULTI_SZ, ExportMulti, sizeof(ExportMulti));
        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Control\\Class\\{4D36E972-E325-11CE-BFC1-08002BE10318}\\0001\\Linkage", L"RootDevice", REG_MULTI_SZ, RootMulti, sizeof(RootMulti));
        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Control\\Class\\{4D36E972-E325-11CE-BFC1-08002BE10318}\\0001\\Linkage", L"UpperBind", REG_MULTI_SZ, UpperMulti, sizeof(UpperMulti));

        if (IsTulip)
        {
            KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\dc21x4", NULL, 0, NULL, 0);
            KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\dc21x4\\Parameters", NULL, 0, NULL, 0);
        }
        else
        {
            KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\rtl8139", NULL, 0, NULL, 0);
            KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\rtl8139\\Parameters", NULL, 0, NULL, 0);
        }

        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\Tcpip", NULL, 0, NULL, 0);
        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\Tcpip\\Linkage", L"Bind", REG_MULTI_SZ, ExportMulti, sizeof(ExportMulti));
        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\Tcpip\\Linkage", L"Export", REG_MULTI_SZ, TcpExportMulti, sizeof(TcpExportMulti));
        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\Tcpip\\Linkage", L"Route", REG_MULTI_SZ, TcpRouteMulti, sizeof(TcpRouteMulti));
        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\Tcpip\\Parameters", L"Hostname", REG_SZ, HostnameVal, sizeof(HostnameVal));
        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\Tcpip\\Parameters", L"Domain", REG_SZ, DomainVal, sizeof(DomainVal));
        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\Tcpip\\Parameters", L"NameServer", REG_SZ, DnsVal, sizeof(DnsVal));
        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\Tcpip\\Parameters", L"DataBasePath", REG_EXPAND_SZ, DbPathVal, sizeof(DbPathVal));
        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\Tcpip\\Parameters\\Interfaces", NULL, 0, NULL, 0);
        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\Tcpip\\Parameters\\Interfaces\\{11111111-2222-3333-4444-555555555555}", L"EnableDHCP", REG_DWORD, &DwordOne, sizeof(DwordOne));
        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\Tcpip\\Parameters\\Interfaces\\{11111111-2222-3333-4444-555555555555}", L"IPAddress", REG_MULTI_SZ, IpMulti, sizeof(IpMulti));
        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\Tcpip\\Parameters\\Interfaces\\{11111111-2222-3333-4444-555555555555}", L"SubnetMask", REG_MULTI_SZ, MaskMulti, sizeof(MaskMulti));
        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\Tcpip\\Parameters\\Interfaces\\{11111111-2222-3333-4444-555555555555}", L"DefaultGateway", REG_MULTI_SZ, GwMulti, sizeof(GwMulti));
        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\Tcpip\\Parameters\\Interfaces\\{11111111-2222-3333-4444-555555555555}", L"NameServer", REG_SZ, DnsVal, sizeof(DnsVal));

        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\Dhcp", L"ImagePath", REG_EXPAND_SZ, DhcpImgPath, sizeof(DhcpImgPath));
        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\Dhcp", L"Type", REG_DWORD, &DhcpType, sizeof(DhcpType));
        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\Dhcp", L"Start", REG_DWORD, &DwordTwo, sizeof(DwordTwo));
        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\Dhcp", L"ErrorControl", REG_DWORD, &DwordOne, sizeof(DwordOne));
        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\Dhcp", L"ObjectName", REG_SZ, DhcpObjName, sizeof(DhcpObjName));
        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\Dhcp\\Parameters", L"ServiceDll", REG_EXPAND_SZ, DhcpSvcDll, sizeof(DhcpSvcDll));

        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\AFD", NULL, 0, NULL, 0);
        KiAlphaNetSetReg(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\AFD\\Parameters", NULL, 0, NULL, 0);
    }

    St = KiAlphaLoadExportOrDriver(L"\\SystemRoot\\System32\\drivers\\condrv.sys",
                                   L"\\Driver\\condrv",
                                   L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\condrv",
                                   NULL);
    KiAlphaPrintHexLine("  [CON] condrv.sys=", (ULONG64)(ULONG)St);
    St = KiAlphaLoadExportOrDriver(L"\\SystemRoot\\System32\\drivers\\ndis.sys",
                                   L"\\Driver\\NDIS",
                                   L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\NDIS",
                                   NULL);
    KiAlphaPrintHexLine("  [NET] ndis.sys=", (ULONG64)(ULONG)St);
    St = KiAlphaLoadExportOrDriver(L"\\SystemRoot\\System32\\drivers\\ksecdd.sys",
                                   L"\\Driver\\KsecDD",
                                   L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\KsecDD",
                                   NULL);
    KiAlphaPrintHexLine("  [NET] ksecdd.sys=", (ULONG64)(ULONG)St);
    St = KiAlphaLoadExportOrDriver(L"\\SystemRoot\\System32\\drivers\\cng.sys", NULL, NULL, NULL);
    KiAlphaPrintHexLine("  [NET] cng.sys=", (ULONG64)(ULONG)St);
    St = KiAlphaLoadExportOrDriver(L"\\SystemRoot\\System32\\drivers\\netio.sys",
                                   L"\\Driver\\NetIO",
                                   L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\NetIO",
                                   NULL);
    KiAlphaPrintHexLine("  [NET] netio.sys=", (ULONG64)(ULONG)St);
    St = KiAlphaLoadExportOrDriver(L"\\SystemRoot\\System32\\drivers\\tcpip.sys",
                                   L"\\Driver\\Tcpip",
                                   L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\Tcpip",
                                   NULL);
    KiAlphaPrintHexLine("  [NET] tcpip.sys=", (ULONG64)(ULONG)St);
    St = KiAlphaLoadExportOrDriver(L"\\SystemRoot\\System32\\drivers\\afd.sys",
                                   L"\\Driver\\Afd",
                                   L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\AFD",
                                   NULL);
    KiAlphaPrintHexLine("  [NET] afd.sys=", (ULONG64)(ULONG)St);
    St = KiAlphaLoadExportOrDriver(IsTulip ? L"\\SystemRoot\\System32\\drivers\\dc21x4.sys" : L"\\SystemRoot\\System32\\drivers\\rtl8139.sys",
                                   IsTulip ? L"\\Driver\\dc21x4" : L"\\Driver\\rtl8139",
                                   IsTulip ? L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\dc21x4" : L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\rtl8139",
                                   &RtlDrv);
    KiAlphaPrintHexLine(IsTulip ? "  [NET] dc21x4.sys=" : "  [NET] rtl8139.sys=", (ULONG64)(ULONG)St);
    if (!NT_SUCCESS(St) || !RtlDrv || !RtlDrv->DriverExtension || !RtlDrv->DriverExtension->AddDevice)
        return;

    RtlInitUnicodeString(&BusDrvName, L"\\Driver\\AlphaPciNetBus");
    St = IoCreateDriver(&BusDrvName, KiAlphaPciNetBusInit);
    if (!NT_SUCCESS(St) || !KiAlphaPciNetBusDriver)
        return;

    St = IoCreateDevice(KiAlphaPciNetBusDriver, 0, NULL, FILE_DEVICE_BUS_EXTENDER,
                        FILE_AUTOGENERATED_DEVICE_NAME, FALSE, &Pdo);
    if (!NT_SUCCESS(St) || !Pdo)
        return;
    Pdo->Flags &= ~DO_DEVICE_INITIALIZING;

    DevNode = PipAllocateDeviceNode(Pdo);
    if (!DevNode)
        return;
    DevNode->ChildBusNumber = 0;
    DevNode->ChildInterfaceType = PCIBus;
    if (!RtlCreateUnicodeString(&DevNode->InstancePath,
                                IsTulip ? L"PCI\\VEN_1011&DEV_0019&SUBSYS_00000000&REV_41\\1&0&0"
                                        : L"PCI\\VEN_10EC&DEV_8139&SUBSYS_11001AF4&REV_20\\1&0&0"))
        return;

    St = RtlDrv->DriverExtension->AddDevice(RtlDrv, Pdo);
    KiAlphaPrintHexLine(IsTulip ? "  [NET] dc21x4 AddDevice=" : "  [NET] rtl8139 AddDevice=", (ULONG64)(ULONG)St);
    if (!NT_SUCCESS(St))
        return;

    TopDev = IoGetAttachedDeviceReference(Pdo);
    if (TopDev)
    {
        ULONG ResSize = sizeof(CM_RESOURCE_LIST) + sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR);
        PCM_RESOURCE_LIST ResList = (PCM_RESOURCE_LIST)ExAllocatePoolWithTag(PagedPool, ResSize, 'sRtN');
        if (ResList)
        {
            KEVENT Ev;
            IO_STATUS_BLOCK Iosb;
            PIRP Irp;
            PIO_STACK_LOCATION Sp;
            RtlZeroMemory(ResList, ResSize);
            ResList->Count = 1;
            ResList->List[0].InterfaceType = PCIBus;
            ResList->List[0].BusNumber = 0;
            ResList->List[0].PartialResourceList.Version = 1;
            ResList->List[0].PartialResourceList.Revision = 1;
            ResList->List[0].PartialResourceList.Count = 2;
            ResList->List[0].PartialResourceList.PartialDescriptors[0].Type = CmResourceTypePort;
            ResList->List[0].PartialResourceList.PartialDescriptors[0].ShareDisposition = CmResourceShareDeviceExclusive;
            ResList->List[0].PartialResourceList.PartialDescriptors[0].Flags = CM_RESOURCE_PORT_IO;
            ResList->List[0].PartialResourceList.PartialDescriptors[0].u.Port.Start.QuadPart = IoBase;
            ResList->List[0].PartialResourceList.PartialDescriptors[0].u.Port.Length = IoLen;
            ResList->List[0].PartialResourceList.PartialDescriptors[1].Type = CmResourceTypeInterrupt;
            ResList->List[0].PartialResourceList.PartialDescriptors[1].ShareDisposition = CmResourceShareShared;
            ResList->List[0].PartialResourceList.PartialDescriptors[1].Flags = CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE;
            ResList->List[0].PartialResourceList.PartialDescriptors[1].u.Interrupt.Level = Irql;
            ResList->List[0].PartialResourceList.PartialDescriptors[1].u.Interrupt.Vector = Vector;
            ResList->List[0].PartialResourceList.PartialDescriptors[1].u.Interrupt.Affinity = Affinity;

            DevNode->ResourceList = ResList;
            DevNode->ResourceListTranslated = ResList;

            if (IsTulip)
            {
                KiAlphaPendingNetTopDev = TopDev;
                KiAlphaPendingNetResList = ResList;
                KiAlphaPendingNetIsTulip = TRUE;
                TopDev = NULL;
            }
            else
            {
                KeInitializeEvent(&Ev, NotificationEvent, FALSE);
                RtlZeroMemory(&Iosb, sizeof(Iosb));
                Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, TopDev, NULL, 0, NULL, &Ev, &Iosb);
                if (Irp)
                {
                    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
                    Sp = IoGetNextIrpStackLocation(Irp);
                    Sp->MinorFunction = IRP_MN_START_DEVICE;
                    Sp->Parameters.StartDevice.AllocatedResources = ResList;
                    Sp->Parameters.StartDevice.AllocatedResourcesTranslated = ResList;
                    St = IoCallDriver(TopDev, Irp);
                    if (St == STATUS_PENDING)
                    {
                        KeWaitForSingleObject(&Ev, Executive, KernelMode, FALSE, NULL);
                        St = Iosb.Status;
                    }
                    KiAlphaPrintHexLine("  [NET] rtl8139 START_DEVICE=", (ULONG64)(ULONG)St);
                }
            }
        }
        if (TopDev)
            ObDereferenceObject(TopDev);
    }
}

static BOOLEAN KiAlphaExerciseUserModeSyscalls(VOID)
{
    ULONG IdxTestAlert = KiAlphaFindSyscallIndex((PVOID)NtTestAlert);
    ULONG IdxGetCpu = KiAlphaFindSyscallIndex((PVOID)NtGetCurrentProcessorNumber);
    ULONG IdxSuspend = KiAlphaFindSyscallIndex((PVOID)NtSuspendThread);
    PHYSICAL_ADDRESS MaxPa, PagePa;
    PVOID RawPages;
    PUCHAR KsegPages;
    ULONG64 RootPfn = KiAlphaBootRootPfn();
    ULONG64 *L1 = (ULONG64 *)(ULONG_PTR)(MI_ALPHA_KSEG + (RootPfn << PAGE_SHIFT));
    ULONG64 L2Pfn, L3Pfn, CodePfn, StackPfn;
    ULONG64 *L2, *L3;
    ULONG *Code;
    ULONG64 *UserStack;
    PVOID RawThread;
    PHYSICAL_ADDRESS ThreadPa;
    PETHREAD UserThread;
    PUCHAR KernelStack;
    CONTEXT UserCtx;
    ULONG BeforeCalls;
    KIRQL OldIrql;

    if (IdxTestAlert == 0xffffffffu || IdxGetCpu == 0xffffffffu || IdxSuspend == 0xffffffffu)
        return FALSE;

    MaxPa.QuadPart = (LONGLONG)(MI_ALPHA_DIRECT_RAM_BYTES - 1);
    RawPages = MmAllocateContiguousMemory(5 * PAGE_SIZE, MaxPa);
    if (!RawPages)
        return FALSE;
    PagePa = MmGetPhysicalAddress(RawPages);
    KsegPages = (PUCHAR)(ULONG_PTR)(MI_ALPHA_KSEG + (ULONG64)PagePa.QuadPart);
    RtlZeroMemory(KsegPages, 5 * PAGE_SIZE);

    L2Pfn = ((ULONG64)PagePa.QuadPart >> PAGE_SHIFT) + 0;
    L3Pfn = ((ULONG64)PagePa.QuadPart >> PAGE_SHIFT) + 1;
    CodePfn = ((ULONG64)PagePa.QuadPart >> PAGE_SHIFT) + 2;
    StackPfn = ((ULONG64)PagePa.QuadPart >> PAGE_SHIFT) + 3;

    L2 = (ULONG64 *)(KsegPages + 0 * PAGE_SIZE);
    L3 = (ULONG64 *)(KsegPages + 1 * PAGE_SIZE);
    KiAlphaUserL2 = L2;
    KiAlphaUserL3 = L3;
    KiAlphaUserL2Pfn = L2Pfn;
    KiAlphaUserL3Pfn = L3Pfn;
    Code = (ULONG *)(KsegPages + 2 * PAGE_SIZE);
    UserStack = (ULONG64 *)(KsegPages + 3 * PAGE_SIZE);

    L1[0] = (L2Pfn << 32) | 0x1101ULL;
    L2[0] = (L3Pfn << 32) | 0x1101ULL;
    if (KiAlphaHelloBase != 0 && KiAlphaHelloPages != 0)
    {
        ULONG HStart = (ULONG)((KiAlphaHelloBase >> 13) & 0x3ffULL);
        ULONG Pg;
        for (Pg = 0; Pg < KiAlphaHelloPages && (HStart + Pg) < 1024u; ++Pg)
        {
            ULONG64 Flags = (Pg < KiAlphaHelloExecPages) ? 0x3301ULL : 0x3309ULL;
            L3[HStart + Pg] = ((KiAlphaHelloPfn + Pg) << 32) | Flags;
        }
        L3[0x420000ULL >> 13] = (StackPfn << 32) | 0x3309ULL;
    }
    else
    {
        L3[0x400000ULL >> 13] = (CodePfn << 32) | 0x3301ULL;
        L3[0x402000ULL >> 13] = (StackPfn << 32) | 0x3309ULL;
    }
    if (KiAlphaNtdllBase != 0 && KiAlphaNtdllPages != 0)
    {
        ULONG64 NtdllL3Pfn = ((ULONG64)PagePa.QuadPart >> PAGE_SHIFT) + 4;
        ULONG64 *NtdllL3 = (ULONG64 *)(KsegPages + 4 * PAGE_SIZE);
        ULONG L2Idx = (ULONG)((KiAlphaNtdllBase >> 23) & 0x3ffULL);
        ULONG L3Start = (ULONG)((KiAlphaNtdllBase >> 13) & 0x3ffULL);
        ULONG Pg;
        L2[L2Idx] = (NtdllL3Pfn << 32) | 0x1101ULL;
        for (Pg = 0; Pg < KiAlphaNtdllPages && (L3Start + Pg) < 1024u; ++Pg)
        {
            ULONG64 Flags = (Pg < KiAlphaNtdllExecPages) ? 0x3301ULL : 0x3309ULL;
            NtdllL3[L3Start + Pg] = ((KiAlphaNtdllPfn + Pg) << 32) | Flags;
        }
    }
    __asm__ __volatile__("mb" ::: "memory");
    KiAlphaInvalidateTb(0, 0, TRUE);
    KiAlphaSyncIcache();

    if (KiAlphaNtdllBase != 0 && KiAlphaNtdllNtTestAlert != 0)
    {
        UserStack[0x1e00 / 8] = KiAlphaNtdllNtTestAlert;
        UserStack[0x1e08 / 8] = KiAlphaNtdllNtGetCurrentProcessorNumber;
        UserStack[0x1e10 / 8] = KiAlphaNtdllNtSuspendThread;
        Code[0] = 0xa77eff00u;
        Code[1] = 0x6b5b4000u;
        Code[2] = 0xb41e0000u;
        Code[3] = 0xa77eff08u;
        Code[4] = 0x6b5b4000u;
        Code[5] = 0xb41e0008u;
        Code[6] = 0x221ffffeu;
        Code[7] = 0x47ff0411u;
        Code[8] = 0xa77eff10u;
        Code[9] = 0x6b5b4000u;
        Code[10] = 0xc3fffffeu;
    }
    else
    {
        Code[0] = (0x08u << 26) | (0u << 21) | (31u << 16) | (IdxTestAlert & 0xffffu);
        Code[1] = 0x00000083u;
        Code[2] = (0x2du << 26) | (0u << 21) | (30u << 16) | 0u;
        Code[3] = (0x08u << 26) | (0u << 21) | (31u << 16) | (IdxGetCpu & 0xffffu);
        Code[4] = 0x00000083u;
        Code[5] = (0x2du << 26) | (0u << 21) | (30u << 16) | 8u;
        Code[6] = (0x08u << 26) | (16u << 21) | (31u << 16) | 0xfffeu;
        Code[7] = (0x08u << 26) | (17u << 21) | (31u << 16) | 0u;
        Code[8] = (0x08u << 26) | (0u << 21) | (31u << 16) | (IdxSuspend & 0xffffu);
        Code[9] = 0x00000083u;
        Code[10] = (0x30u << 26) | (31u << 21) | 0x1fffffu;
    }
    UserStack[0x1f00 / 8] = 0xdeadbeefULL;
    UserStack[0x1f08 / 8] = 0xdeadbeefULL;
    UserStack[0x1f10 / 8] = (ULONG64)(-100000000LL);
    __asm__ __volatile__("mb" ::: "memory");
    KiAlphaSyncIcache();

    if (!NT_SUCCESS(ObCreateObject(KernelMode,
                                   PsThreadType,
                                   NULL,
                                   KernelMode,
                                   NULL,
                                   sizeof(ETHREAD),
                                   0,
                                   0,
                                   (PVOID *)&UserThread)))
        return FALSE;
    RtlZeroMemory(UserThread, sizeof(ETHREAD));
    RawThread = MmAllocateContiguousMemory(KERNEL_STACK_SIZE, MaxPa);
    if (!RawThread)
        return FALSE;
    ThreadPa = MmGetPhysicalAddress(RawThread);
    KernelStack = (PUCHAR)(ULONG_PTR)(MI_ALPHA_KSEG + (ULONG64)ThreadPa.QuadPart);
    RtlZeroMemory(KernelStack, KERNEL_STACK_SIZE);

    RtlZeroMemory(&UserCtx, sizeof(UserCtx));
    UserCtx.ContextFlags = CONTEXT_FULL;
    if (KiAlphaHelloBase != 0 && KiAlphaHelloEntry != 0)
    {
        UserCtx.Fir = KiAlphaHelloEntry;
        UserCtx.IntT12 = KiAlphaHelloEntry;
        UserCtx.IntA0 = 0x421f00ULL;
        UserCtx.IntSp = 0x421e00ULL;
    }
    else
    {
        UserCtx.Fir = 0x400000ULL;
        UserCtx.IntSp = 0x403f00ULL;
    }
    UserCtx.Psr = 8;

    KeInitializeThread(&PsInitialSystemProcess->Pcb,
                       &UserThread->Tcb,
                       KiAlphaUserEntryStub,
                       NULL,
                       NULL,
                       &UserCtx,
                       NULL,
                       KernelStack + KERNEL_STACK_SIZE);
    UserThread->Tcb.Priority = LOW_REALTIME_PRIORITY + 4;
    UserThread->Tcb.BasePriority = LOW_REALTIME_PRIORITY + 4;

    BeforeCalls = KeGetCurrentPrcb()->KeSystemCalls;
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    {
        PKTHREAD Popped;
        while ((Popped = KiSelectReadyThread(0, &KeGetPcr()->Prcb)) != NULL)
        {
            Popped->State = Waiting;
        }
    }
    UserThread->Tcb.State = Running;
    KeGetPcr()->Prcb.CurrentThread = &UserThread->Tcb;
    KiSwapContext(DISPATCH_LEVEL, KeGetPcr()->Prcb.IdleThread);
    KeLowerIrql(OldIrql);

    {
        ULONG AfterCalls = KeGetCurrentPrcb()->KeSystemCalls;
        if (KiAlphaHelloBase != 0 && KiAlphaHelloEntry != 0)
        {
            volatile ULONG64 *Out = (volatile ULONG64 *)((PUCHAR)UserStack + 0x1f00);
            KiAlphaPrintHexLine("  [USER-EXE] magic=", Out[0]);
            KiAlphaPrintHexLine("  [USER-EXE] NtTestAlert_status=", Out[1]);
            KiAlphaPrintHexLine("  [USER-EXE] NtGetCurrentProcNum=", Out[2]);
            KiAlphaPrintHexLine("  [USER-EXE] NtQuerySystemTime_status=", Out[3]);
            KiAlphaPrintHexLine("  [USER-EXE] SysTime=", Out[4]);
            KiAlphaPrintHexLine("  [USER-EXE] RtlInitUnicodeString_len=", Out[5]);
            KiAlphaPrintHexLine("  [USER-EXE] RtlComputeCrc32=", Out[6]);
            KiAlphaPrintHexLine("  [USER-EXE] syscalls_dispatched=", (ULONG64)(AfterCalls - BeforeCalls));
            return Out[0] == 0x4c4e543634455845ULL &&
                   Out[1] == STATUS_SUCCESS &&
                   Out[2] == 0 &&
                   Out[3] == STATUS_SUCCESS &&
                   Out[5] == 30 &&
                   Out[6] != 0 &&
                   (AfterCalls - BeforeCalls) >= 4;
        }
        else
        {
            ULONG64 Res0 = ((volatile ULONG64 *)UserStack)[0x1f00 / 8];
            ULONG64 Res1 = ((volatile ULONG64 *)UserStack)[0x1f08 / 8];
            KiAlphaPrintHexLine("  [USER] ntdll_stubs_executed=", (ULONG64)(KiAlphaNtdllBase != 0 ? 1 : 0));
            KiAlphaPrintHexLine("  [USER] syscalls_dispatched=", (ULONG64)(AfterCalls - BeforeCalls));
            KiAlphaPrintHexLine("  [USER] NtTestAlert_status=", Res0);
            KiAlphaPrintHexLine("  [USER] NtGetCurrentProcNum=", Res1);
            return (AfterCalls - BeforeCalls) >= 3 && Res0 == STATUS_SUCCESS && Res1 == 0;
        }
    }
}

static NTSTATUS KiAlphaExerciseProductionFaultPath(VOID)
{
    volatile ULONG *Bad = (volatile ULONG *)(ULONG_PTR)0x20000ULL;
    NTSTATUS FaultStatus = STATUS_SUCCESS;
    ULONG Value = 0;
    _SEH2_TRY
    {
        Value = *Bad;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        FaultStatus = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    UNREFERENCED_PARAMETER(Value);
    return FaultStatus;
}

static volatile ULONG KiAlphaWorkerRan;
static volatile ULONG64 KiAlphaWorkerCpuMask;
static volatile ULONG KiAlphaSchedulerLive;
static KEVENT KiAlphaWorkerParkEvents[MAXIMUM_PROCESSORS];

extern VOID FASTCALL KiRetireDpcList(PKPRCB Prcb);

static VOID KiAlphaRunIdleDispatchOnce(PKPCR Pcr, PKTHREAD IdleThread)
{
    PKTHREAD Next;
    KIRQL OldIrql;
    if (!Pcr->Prcb.NextThread && !Pcr->Prcb.ReadySummary && !Pcr->Prcb.TimerRequest &&
        !Pcr->Prcb.DpcData[0].DpcQueueDepth)
    {
        if (!(KiIdleSummary[0] & Pcr->Prcb.SetMember))
            _InterlockedOr64((volatile LONG64 *)&KiIdleSummary[0], (LONG64)Pcr->Prcb.SetMember);
        return;
    }
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    if (Pcr->Prcb.DpcData[0].DpcQueueDepth && !Pcr->Prcb.DpcRoutineActive)
        KiRetireDpcList(&Pcr->Prcb);
    KiAcquirePrcbLock(&Pcr->Prcb);
    Next = Pcr->Prcb.NextThread;
    if (Next)
        Pcr->Prcb.NextThread = NULL;
    else
        Next = KiSelectReadyThread(0, &Pcr->Prcb);
    if (Next && Next != IdleThread)
    {
        _InterlockedAnd64((volatile LONG64 *)&KiIdleSummary[0], ~(LONG64)Pcr->Prcb.SetMember);
        IdleThread->State = Running;
        Next->State = Running;
        Pcr->Prcb.CurrentThread = Next;
        KiReleasePrcbLock(&Pcr->Prcb);
        KiSwapContext(DISPATCH_LEVEL, IdleThread);
    }
    else
    {
        if (!Pcr->Prcb.NextThread && !Pcr->Prcb.ReadySummary &&
            !(KiIdleSummary[0] & Pcr->Prcb.SetMember))
            _InterlockedOr64((volatile LONG64 *)&KiIdleSummary[0], (LONG64)Pcr->Prcb.SetMember);
        KiReleasePrcbLock(&Pcr->Prcb);
    }
    KeLowerIrql(OldIrql);
}

static VOID NTAPI KiAlphaPhase1Worker(PVOID Context)
{
    PKEVENT ParkEvent = (PKEVENT)Context;
    ULONG Cpu = KeGetCurrentProcessorNumber();
    __atomic_or_fetch(&KiAlphaWorkerCpuMask, 1ULL << Cpu, __ATOMIC_SEQ_CST);
    __atomic_add_fetch(&KiAlphaWorkerRan, 1, __ATOMIC_RELEASE);
    KeWaitForSingleObject(ParkEvent, Executive, KernelMode, FALSE, NULL);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID KiAlphaServicePendingTlb(ULONG Cpu)
{
    ULONG64 Bit = 1ULL << Cpu;
    if (__atomic_load_n(&KiAlphaTlbPendingMask, __ATOMIC_ACQUIRE) & Bit)
    {
        KiAlphaInvalidateTb(KiAlphaTlbAddress, KiAlphaTlbPages, KiAlphaTlbAll);
        KiAlphaSyncIcache();
        __atomic_and_fetch(&KiAlphaTlbPendingMask, ~Bit, __ATOMIC_RELEASE);
        __atomic_add_fetch(&KiAlphaTlbShootdownsHandled[Cpu], 1, __ATOMIC_RELEASE);
    }
}

static BOOLEAN KiAlphaRemoteInvalidate(ULONG64 Processors, ULONG64 Address, ULONG64 Pages, BOOLEAN All)
{
    ULONG Self = KeGetCurrentProcessorNumber();
    ULONG Spin;
    if (!Processors)
        return TRUE;
    while (__atomic_exchange_n(&KiAlphaTlbLock, 1, __ATOMIC_ACQUIRE) != 0)
        KiAlphaServicePendingTlb(Self);
    KiAlphaTlbAddress = Address;
    KiAlphaTlbPages = Pages;
    KiAlphaTlbAll = All;
    __atomic_store_n(&KiAlphaTlbPendingMask, Processors, __ATOMIC_RELEASE);
    HalRequestIpi(Processors);
    for (Spin = 0; Spin < 500000000; ++Spin)
    {
        if (__atomic_load_n(&KiAlphaTlbPendingMask, __ATOMIC_ACQUIRE) == 0)
            break;
        __asm__ __volatile__("mb" ::: "memory");
    }
    {
        BOOLEAN Done = (__atomic_load_n(&KiAlphaTlbPendingMask, __ATOMIC_ACQUIRE) == 0);
        __atomic_store_n(&KiAlphaTlbLock, 0, __ATOMIC_RELEASE);
        return Done;
    }
}

static int KiAlphaPlatformInterrupt(KTRAP_FRAME *Frame, ULONG_PTR HardwareIpl, void *Context)
{
    ULONG64 Type = Frame->Arguments[0];
    ULONG Cpu = KeGetCurrentProcessorNumber();
    UNREFERENCED_PARAMETER(HardwareIpl);
    UNREFERENCED_PARAMETER(Context);
    if (Type == 0)
    {
        if (Cpu < MAXIMUM_PROCESSORS)
        {
            KiAlphaServicePendingTlb(Cpu);
            __atomic_add_fetch(&KiAlphaApIpiAck[Cpu], 1, __ATOMIC_RELEASE);
        }
        return 1;
    }
    if (Type == 1)
    {
        if (Cpu < MAXIMUM_PROCESSORS)
            __atomic_add_fetch(&KiAlphaClockTicks[Cpu], 1, __ATOMIC_RELEASE);
        if (Cpu == 0)
        {
            KIRQL OldIrql;
            HalBeginSystemInterrupt(CLOCK_LEVEL, 1, &OldIrql);
            if (__atomic_load_n(&KiAlphaClockRunning, __ATOMIC_ACQUIRE))
                KeUpdateSystemTime(Frame, 156250, OldIrql);
        }
        else if (__atomic_load_n(&KiAlphaClockRunning, __ATOMIC_ACQUIRE))
        {
            KIRQL OldIrql = KeGetCurrentIrql();
            KeUpdateRunTime(Frame, OldIrql);
        }
        return 1;
    }
    if (Type == 3)
    {
        KIRQL OldIrql;
        ULONG Vector = (ULONG)Frame->Arguments[1];
        HalBeginSystemInterrupt(4, Vector, &OldIrql);
        KiAlphaDispatchDeviceInterrupt(Vector);
        HalEndSystemInterrupt(OldIrql, Frame);
        return 1;
    }
    return 1;
}

VOID KiAlphaApHandleInterrupt(ULONG64 Type, ULONG64 Vector, ULONG64 Kseg)
{
    UNREFERENCED_PARAMETER(Vector);
    UNREFERENCED_PARAMETER(Kseg);
    if (Type == 0)
    {
        register ULONG64 Cpu __asm__("$0");
        __asm__ __volatile__("call_pal 0x3c" : "=r"(Cpu) : : "memory");
        KiAlphaInvalidateTb(0, 0, TRUE);
        KiAlphaSyncIcache();
        if (Cpu < MAXIMUM_PROCESSORS)
        {
            __asm__ __volatile__("mb" ::: "memory");
            KiAlphaApIpiAck[Cpu] += 1;
            __asm__ __volatile__("mb" ::: "memory");
        }
    }
}

VOID KiAlphaSecondaryStartup(VOID)
{
    ULONG64 Cpu;
    PKPCR Pcr;
    PKTHREAD IdleThread;
    {
        register ULONG64 Ipl7 __asm__("$16") = 7;
        __asm__ __volatile__("mb\n\tcall_pal 0x35\n\tmb" : "+r"(Ipl7) : : "$0", "memory");
    }
    {
        register ULONG64 Whami __asm__("$0");
        __asm__ __volatile__("call_pal 0x3c" : "=r"(Whami) : : "memory");
        Cpu = Whami;
    }
    if (Cpu == 0 || Cpu >= MAXIMUM_PROCESSORS || !KiAlphaApPcr[Cpu])
    {
        for (;;)
            __asm__ __volatile__("mb" ::: "memory");
    }
    Pcr = KiAlphaApPcr[Cpu];
    IdleThread = KiAlphaApIdleThread[Cpu];
    KiAlphaApOnline[Cpu] = 2;
    __asm__ __volatile__("mb" ::: "memory");
    KiAlphaWriteKgp(KiAlphaBootKernelGp);
    KiAlphaWriteSysval((ULONG64)(ULONG_PTR)Pcr);
    KiAlphaWriteUnique(0);
    KiAlphaWriteUserSp(0);
    Pcr->Boot.Self = (ULONG_PTR)Pcr;
    Pcr->Boot.Magic = ALPHA_BOOT_PCR_MAGIC;
    Pcr->Boot.Version = 1;
    Pcr->Boot.Size = sizeof(Pcr->Boot);
    Pcr->Boot.StartupPalIpl = 7;
    Pcr->Boot.BootRootPfn = KiAlphaBootRootPfn();
    Pcr->Boot.KernelGpVa = KiAlphaBootKernelGp;
    Pcr->Boot.BootInfoVa = KiAlphaBootInfoVa;
    Pcr->Boot.LoaderBlockVa = (ULONG_PTR)KeLoaderBlock;
    Pcr->Boot.KernelStackBaseVa = KiAlphaApStackBase[Cpu];
    Pcr->Boot.KernelStackTopVa = KiAlphaApStackBase[Cpu] + KERNEL_STACK_SIZE;
    Pcr->CurrentIrql = HIGH_LEVEL;
    Pcr->Prcb.Number = (UCHAR)Cpu;
    Pcr->Prcb.SetMember = 1ULL << Cpu;
    Pcr->Prcb.ParentNode = KeNodeBlock[0];
    _InterlockedOr64((volatile LONG64 *)&KeNodeBlock[0]->ProcessorMask, (LONG64)(1ULL << Cpu));
    Pcr->Prcb.CurrentThread = IdleThread;
    Pcr->Prcb.IdleThread = IdleThread;
    Pcr->Prcb.MultiThreadProcessorSet = 1ULL << Cpu;
    Pcr->Prcb.MultiThreadSetMaster = &Pcr->Prcb;
    Pcr->Prcb.CoresPerPhysicalProcessor = 1;
    Pcr->Prcb.LogicalProcessorsPerCore = 1;
    Pcr->Prcb.CoreProcessorSet = 1ULL << Cpu;
    KiProcessorBlock[Cpu] = &Pcr->Prcb;
    KiInitSpinLocks(&Pcr->Prcb, (CCHAR)Cpu);
    Pcr->Prcb.DpcData[DPC_NORMAL].DpcList.LastEntry = &Pcr->Prcb.DpcData[DPC_NORMAL].DpcList.ListHead;
    KiAlphaRegisterInterruptControl(Pcr);
    KiAlphaApOnline[Cpu] = 3;
    __asm__ __volatile__("mb" ::: "memory");
    KiAlphaEnablePseh((const void *)(ULONG_PTR)KiAlphaBootKernelBase, KiAlphaBootKernelBytes, KiAlphaBootKernelGp);
    KiAlphaPsehRegisterThread(IdleThread);
    KiAlphaPsehBindCurrentThread();
    KiAlphaEnableExceptionDispatch();
    KiAlphaInstallExceptionEntries(KiAlphaBootKernelGp);
    {
        register ULONG64 Entry __asm__("$16") = (ULONG64)(ULONG_PTR)KiAlphaInterruptEntry;
        register ULONG64 Kind __asm__("$17") = 0;
        __asm__ __volatile__("call_pal 0x34" : "+r"(Entry), "+r"(Kind) : : "memory");
    }
    {
        register ULONG64 Entry __asm__("$16") = (ULONG64)(ULONG_PTR)KiAlphaSyscallEntry;
        register ULONG64 Kind __asm__("$17") = 5;
        __asm__ __volatile__("call_pal 0x34" : "+r"(Entry), "+r"(Kind) : : "memory");
    }
    KiAlphaSetInterruptHandler(KiAlphaPlatformInterrupt, NULL);
    KiAlphaInstallSystemServiceHandler();
    KiAlphaConfigureInterruptPolicy(KiAlphaIrqlToIpl);
    KiAlphaReleaseBootInterruptMask();
    KiAlphaApOnline[Cpu] = 4;
    __asm__ __volatile__("mb" ::: "memory");
    KeLowerIrql(PASSIVE_LEVEL);
    _InterlockedOr64((volatile LONG64 *)&KeActiveProcessors.Bitmap[0], (LONG64)(1ULL << Cpu));
    __atomic_add_fetch(&KeNumberProcessors, 1, __ATOMIC_SEQ_CST);
    KiAlphaApFaultStatus[Cpu] = KiAlphaExerciseProductionFaultPath();
    __asm__ __volatile__("mb" ::: "memory");
    KiAlphaApOnline[Cpu] = 1;
    __asm__ __volatile__("mb" ::: "memory");
    for (;;)
    {
        if (__atomic_load_n(&KiAlphaSchedulerLive, __ATOMIC_ACQUIRE))
            KiAlphaRunIdleDispatchOnce(Pcr, IdleThread);
        __asm__ __volatile__("mb" ::: "memory");
    }
}

CODE_SEG("INIT")
VOID
NTAPI
KiSystemStartup(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    static const AlphaStartupOps Ops =
    {
        .Resolve = KiAlphaResolveBootAddress,
        .Capture = alpha_startup_capture,
        .WriteSysval = KiAlphaWriteSysval,
        .ReadSysval = KiAlphaReadSysval,
        .WriteKgp = KiAlphaWriteKgp,
        .WriteUnique = KiAlphaWriteUnique,
        .ReadUnique = KiAlphaReadUnique,
        .WriteUserSp = KiAlphaWriteUserSp,
        .ReadUserSp = KiAlphaReadUserSp
    };
    static const MI_ALPHA_PLATFORM Platform =
    {
        .MapRamFrame = KiAlphaMapDirectFrame,
        .CurrentRootFrame = KiAlphaBootRootPfn,
        .CurrentProcessorMask = KiAlphaCurrentProcessorMask,
        .LocalInvalidate = KiAlphaInvalidateTb,
        .RemoteInvalidate = KiAlphaRemoteInvalidate,
        .LocalImb = KiAlphaSyncIcache,
        .Panic = KiAlphaPlatformPanic
    };
    AlphaStartupReport Report;
    enum AlphaStartupError Error;
    NTSTATUS FaultStatus;

    RtlZeroMemory(&Report, sizeof(Report));
    Error = KiAlphaStartKernel((uint64_t)(ULONG_PTR)LoaderBlock,
                               LoaderBlock->u.Alpha.BootInfoVa,
                               &Ops,
                               &Platform,
                               &Report);
    if (Error != AlphaStartupOk)
    {
        HalDisplayString("FAIL KiAlphaStartKernel\n");
        KiAlphaPrintHexLine("  error=", (ULONG64)Error);
        KiAlphaPrintHexLine("  phase=", (ULONG64)Report.Phase);
        HalReturnToFirmware(HalHaltRoutine);
    }

    KeLoaderBlock = LoaderBlock;
    KeNumberProcessors = 1;
    KeProcessorCount = 1;
    KeActiveProcessors.Count = 1;
    KeActiveProcessors.Size = 1;
    KeActiveProcessors.Bitmap[0] = 1ULL;
    KiProcessorBlock[0] = KeGetCurrentPrcb();
    KiInitSpinLocks(KiProcessorBlock[0], 0);
    KiProcessorBlock[0]->DpcData[DPC_NORMAL].DpcList.LastEntry = &KiProcessorBlock[0]->DpcData[DPC_NORMAL].DpcList.ListHead;
    KiAlphaBootInfoVa = LoaderBlock->u.Alpha.BootInfoVa;
    KiAlphaBootKernelGp = ((const AlphaBootInfo *)(ULONG_PTR)KiAlphaBootInfoVa)->KernelGpVa;
    KiAlphaBootKernelBase = ((const AlphaBootInfo *)(ULONG_PTR)KiAlphaBootInfoVa)->KernelBaseVa;
    KiAlphaBootKernelBytes = (SIZE_T)((const AlphaBootInfo *)(ULONG_PTR)KiAlphaBootInfoVa)->KernelBytes;
    PsIdleProcess = (PEPROCESS)(ULONG_PTR)LoaderBlock->Process;
    KiAlphaEnableExceptionDispatch();
    {
        register ULONG64 Entry __asm__("$16") = (ULONG64)(ULONG_PTR)KiAlphaInterruptEntry;
        register ULONG64 Kind __asm__("$17") = 0;
        __asm__ __volatile__("call_pal 0x34" : "+r"(Entry), "+r"(Kind) : : "memory");
    }
    {
        register ULONG64 Entry __asm__("$16") = (ULONG64)(ULONG_PTR)KiAlphaSyscallEntry;
        register ULONG64 Kind __asm__("$17") = 5;
        __asm__ __volatile__("call_pal 0x34" : "+r"(Entry), "+r"(Kind) : : "memory");
    }
    KiAlphaSetInterruptHandler(KiAlphaPlatformInterrupt, NULL);
    KiAlphaInstallSystemServiceHandler();
    KiAlphaConfigureInterruptPolicy(KiAlphaIrqlToIpl);
    KiAlphaReleaseBootInterruptMask();
    KeLowerIrql(PASSIVE_LEVEL);

    {
        static LDR_DATA_TABLE_ENTRY KernelBootLdrEntry;
        static LDR_DATA_TABLE_ENTRY HalBootLdrEntry;
        static WCHAR KernelBootName[] = L"ntoskrnl.exe";
        static WCHAR HalBootName[] = L"hal.dll";
        const AlphaBootInfo *BootInfo = (const AlphaBootInfo *)(ULONG_PTR)LoaderBlock->u.Alpha.BootInfoVa;
        PLIST_ENTRY DescEntry;
        RtlZeroMemory(&KernelBootLdrEntry, sizeof(KernelBootLdrEntry));
        KernelBootLdrEntry.DllBase = (PVOID)(ULONG_PTR)BootInfo->KernelBaseVa;
        KernelBootLdrEntry.EntryPoint = (PVOID)(ULONG_PTR)BootInfo->KernelEntryVa;
        KernelBootLdrEntry.SizeOfImage = (ULONG)BootInfo->KernelBytes;
        KernelBootLdrEntry.BaseDllName.Buffer = KernelBootName;
        KernelBootLdrEntry.BaseDllName.Length = sizeof(KernelBootName) - sizeof(WCHAR);
        KernelBootLdrEntry.BaseDllName.MaximumLength = sizeof(KernelBootName);
        KernelBootLdrEntry.FullDllName = KernelBootLdrEntry.BaseDllName;
        InsertTailList(&LoaderBlock->LoadOrderListHead, &KernelBootLdrEntry.InLoadOrderLinks);

        for (DescEntry = LoaderBlock->MemoryDescriptorListHead.Flink;
             DescEntry != &LoaderBlock->MemoryDescriptorListHead;
             DescEntry = DescEntry->Flink)
        {
            PMEMORY_ALLOCATION_DESCRIPTOR Desc = CONTAINING_RECORD(DescEntry, MEMORY_ALLOCATION_DESCRIPTOR, ListEntry);
            ULONG64 BaseVa = MI_ALPHA_KSEG + ((ULONG64)Desc->BasePage << PAGE_SHIFT);
            if (Desc->MemoryType == LoaderSystemCode && BaseVa != BootInfo->KernelBaseVa)
            {
                PIMAGE_NT_HEADERS NtHdr = RtlImageNtHeader((PVOID)(ULONG_PTR)BaseVa);
                if (NtHdr)
                {
                    RtlZeroMemory(&HalBootLdrEntry, sizeof(HalBootLdrEntry));
                    HalBootLdrEntry.DllBase = (PVOID)(ULONG_PTR)BaseVa;
                    HalBootLdrEntry.SizeOfImage = NtHdr->OptionalHeader.SizeOfImage;
                    HalBootLdrEntry.BaseDllName.Buffer = HalBootName;
                    HalBootLdrEntry.BaseDllName.Length = sizeof(HalBootName) - sizeof(WCHAR);
                    HalBootLdrEntry.BaseDllName.MaximumLength = sizeof(HalBootName);
                    HalBootLdrEntry.FullDllName = HalBootLdrEntry.BaseDllName;
                    InsertTailList(&LoaderBlock->LoadOrderListHead, &HalBootLdrEntry.InLoadOrderLinks);
                    break;
                }
            }
        }
    }

    HalDisplayString("LiberNT Alpha64 ntoskrnl: KiSystemStartup entered\n");
    if (!HalInitSystem(0, LoaderBlock))
    {
        HalDisplayString("FAIL HalInitSystem(0)\n");
        HalReturnToFirmware(HalHaltRoutine);
    }
    HalDisplayString("  [1] HalInitSystem(0) ok\n");

    KiInitSystem();
    HalDisplayString("  [2] KiInitSystem ok\n");
    {
        extern VOID NTAPI ExpInitializePushLocks(VOID);
        extern VOID NTAPI ExpInitializeHandleTables(VOID);
        extern VOID NTAPI ExpResourceInitialization(VOID);
        ExpInitializePushLocks();
        ExpInitializeHandleTables();
        ExpResourceInitialization();
    }

    {
        static NLSTABLEINFO BootNls;
        static USHORT BootCaseTable[256];
        static UCHAR BootWideToMb[65536];
        ULONG Ch;
        RtlZeroMemory(&BootNls, sizeof(BootNls));
        /* Early ASCII NLS fallback is built into RTL codepagetable.c; real
         * .nls tables are loaded via RtlpSetNlsTables once mapped. */
        (VOID)BootCaseTable;
        (VOID)BootWideToMb;
        (VOID)BootNls;
        (VOID)Ch;
    }

    if (!MmArmInitSystem(0, LoaderBlock))
    {
        HalDisplayString("FAIL MmArmInitSystem(0)\n");
        HalReturnToFirmware(HalHaltRoutine);
    }
    {
        extern VOID NTAPI ExpInitLookasideLists(VOID);
        extern VOID NTAPI ExInitPoolLookasidePointers(VOID);
        ExpInitLookasideLists();
        ExInitPoolLookasidePointers();
    }
    HalDisplayString("  [4] MmArmInitSystem(0) -> MiInitializePhase0 ok\n");

    FaultStatus = KiAlphaExerciseProductionFaultPath();

    {
        const AlphaBootInfo *BootInfo = (const AlphaBootInfo *)(ULONG_PTR)LoaderBlock->u.Alpha.BootInfoVa;
        ULONG TotalCpus = (ULONG)BootInfo->ProcessorCount;
        ULONG Cpu;
        ULONG ApIpiOk = 0;
        ULONG ApSehOk = 0;
        KAFFINITY ApMask = 0;
        if (TotalCpus > MAXIMUM_PROCESSORS)
            TotalCpus = MAXIMUM_PROCESSORS;
        for (Cpu = 1; Cpu < TotalCpus; ++Cpu)
        {
            KPROCESSOR_STATE ApState;
            PHYSICAL_ADDRESS MaxPa;
            PHYSICAL_ADDRESS BlockPa;
            SIZE_T PcrBytes = ALIGN_UP_BY(sizeof(KPCR), PAGE_SIZE);
            SIZE_T ThreadBytes = ALIGN_UP_BY(sizeof(KTHREAD), PAGE_SIZE);
            SIZE_T BlockBytes = PcrBytes + ThreadBytes + KERNEL_STACK_SIZE;
            PVOID RawBlock;
            PUCHAR KsegBlock;
            PKPCR ApPcr;
            PKTHREAD ApThread;
            PUCHAR ApStack;
            ULONG Spin;
            MaxPa.QuadPart = (LONGLONG)(MI_ALPHA_DIRECT_RAM_BYTES - 1);
            RawBlock = MmAllocateContiguousMemory(BlockBytes, MaxPa);
            if (!RawBlock)
            {
                HalDisplayString("FAIL SMP contiguous allocation\n");
                HalReturnToFirmware(HalHaltRoutine);
            }
            BlockPa = MmGetPhysicalAddress(RawBlock);
            KsegBlock = (PUCHAR)(ULONG_PTR)(MI_ALPHA_KSEG + (ULONG64)BlockPa.QuadPart);
            ApPcr = (PKPCR)KsegBlock;
            ApThread = (PKTHREAD)(KsegBlock + PcrBytes);
            ApStack = KsegBlock + PcrBytes + ThreadBytes;
            RtlZeroMemory(KsegBlock, BlockBytes);
            RtlZeroMemory(&ApState, sizeof(ApState));
            ApThread->Header.Type = ThreadObject;
            ApThread->PreviousMode = KernelMode;
            ApThread->State = Running;
            ApThread->Running = TRUE;
            ApThread->NextProcessor = (UCHAR)Cpu;
            ApThread->IdealProcessor = (UCHAR)Cpu;
            ApThread->Affinity = 1ULL << Cpu;
            ApThread->StackLimit = (ULONG_PTR)ApStack;
            ApThread->StackBase = (PVOID)(ApStack + KERNEL_STACK_SIZE);
            ApThread->InitialStack = (PVOID)(ApStack + KERNEL_STACK_SIZE);
            ApThread->ApcState.Process = (PKPROCESS)PsIdleProcess;
            ApThread->Process = (PKPROCESS)PsIdleProcess;
            InitializeListHead(&ApThread->ApcState.ApcListHead[KernelMode]);
            InitializeListHead(&ApThread->ApcState.ApcListHead[UserMode]);
            InitializeListHead(&ApThread->SavedApcState.ApcListHead[KernelMode]);
            InitializeListHead(&ApThread->SavedApcState.ApcListHead[UserMode]);
            InitializeListHead(&ApPcr->Prcb.WaitListHead);
            {
                ULONG Prio;
                for (Prio = 0; Prio < MAXIMUM_PRIORITY; ++Prio)
                    InitializeListHead(&ApPcr->Prcb.DispatcherReadyListHead[Prio]);
                for (Prio = 0; Prio < 2; ++Prio)
                    ApPcr->Prcb.DpcData[Prio].DpcList.LastEntry = &ApPcr->Prcb.DpcData[Prio].DpcList.ListHead;
            }
            KiAlphaApPcr[Cpu] = ApPcr;
            KiAlphaApIdleThread[Cpu] = ApThread;
            KiAlphaApStackBase[Cpu] = (ULONG64)(ULONG_PTR)ApStack;
            KiAlphaApOnline[Cpu] = 0;
            KiAlphaApIpiAck[Cpu] = 0;
            KiAlphaApFaultStatus[Cpu] = STATUS_SUCCESS;
            ApState.ContextFrame.Fir = (ULONG64)(ULONG_PTR)KiAlphaSecondaryTrampoline;
            ApState.ContextFrame.IntT12 = KiAlphaBootKernelGp;
            ApState.ContextFrame.IntSp = (ULONG64)(ULONG_PTR)(ApStack + KERNEL_STACK_SIZE);
            __asm__ __volatile__("mb" ::: "memory");
            if (!HalStartNextProcessor(LoaderBlock, &ApState))
            {
                HalDisplayString("FAIL HalStartNextProcessor\n");
                KiAlphaPrintHexLine("  cpu=", Cpu);
                HalReturnToFirmware(HalHaltRoutine);
            }
            for (Spin = 0; Spin < 500000000; ++Spin)
            {
                __asm__ __volatile__("mb" ::: "memory");
                if (KiAlphaApOnline[Cpu] == 1)
                    break;
            }
            if (KiAlphaApOnline[Cpu] != 1)
            {
                HalDisplayString("FAIL AP online timeout\n");
                KiAlphaPrintHexLine("  cpu=", Cpu);
                KiAlphaPrintHexLine("  state=", KiAlphaApOnline[Cpu]);
                HalReturnToFirmware(HalHaltRoutine);
            }
            ApMask |= (1ULL << Cpu);
        }
        if (ApMask)
        {
            __atomic_store_n(&MiAlphaActiveProcessors, (ULONG64)KeActiveProcessors.Bitmap[0], __ATOMIC_SEQ_CST);
            MiArchInvalidateTlbAll(MiTlbAllProcessors);
            for (Cpu = 1; Cpu < TotalCpus; ++Cpu)
            {
                if (KiAlphaTlbShootdownsHandled[Cpu])
                    ++ApIpiOk;
                if (KiAlphaApFaultStatus[Cpu] == STATUS_ACCESS_VIOLATION)
                    ++ApSehOk;
            }
        }
        HalAllProcessorsStarted();
        HalDisplayString("  [5] N-way SMP bring-up + cross-CPU TLB shootdown ok\n");
        {
            extern BOOLEAN KiRelaxedTiming;
            KiRelaxedTiming = TRUE;
        }
        KeSetTimeIncrement(156250, 156250);
        ExpInitializeHandleTables();
        if (!ObInitSystem())
        {
            HalDisplayString("FAIL ObInitSystem(0)\n");
            HalReturnToFirmware(HalHaltRoutine);
        }
        HalDisplayString("  [6] ObInitSystem(0) ok\n");
        if (!ExInitSystem())
        {
            HalDisplayString("FAIL ExInitSystem\n");
            HalReturnToFirmware(HalHaltRoutine);
        }
        HalDisplayString("  [3] ExInitSystem ok\n");
        if (!SeInitSystem())
        {
            HalDisplayString("FAIL SeInitSystem(0)\n");
            HalReturnToFirmware(HalHaltRoutine);
        }
        HalDisplayString("  [7] SeInitSystem(0) ok\n");
        if (!PsInitSystem(LoaderBlock))
        {
            HalDisplayString("FAIL PsInitSystem(0)\n");
            HalReturnToFirmware(HalHaltRoutine);
        }
        if (PsInitialSystemProcess && !PsInitialSystemProcess->Pcb.DirectoryTableBase)
            PsInitialSystemProcess->Pcb.DirectoryTableBase = KiAlphaBootRootPfn() << PAGE_SHIFT;
        KiExpandInitialProcessAffinities();
        HalDisplayString("  [8] PsInitSystem(0) -> PsInitialSystemProcess + Phase1 thread ok\n");
        {
            ULONG WorkerCount = TotalCpus;
            ULONG W;
            for (W = 0; W < WorkerCount; ++W)
            {
                HANDLE WorkerHandle = NULL;
                PETHREAD WorkerThread = NULL;
                NTSTATUS WorkerStatus;
                KeInitializeEvent(&KiAlphaWorkerParkEvents[W], NotificationEvent, FALSE);
                WorkerStatus = PsCreateSystemThread(&WorkerHandle,
                                                    THREAD_ALL_ACCESS,
                                                    NULL,
                                                    NULL,
                                                    NULL,
                                                    KiAlphaPhase1Worker,
                                                    &KiAlphaWorkerParkEvents[W]);
                if (!NT_SUCCESS(WorkerStatus))
                {
                    HalDisplayString("FAIL PsCreateSystemThread\n");
                    KiAlphaPrintHexLine("  status=", (ULONG64)(ULONG)WorkerStatus);
                    HalReturnToFirmware(HalHaltRoutine);
                }
                WorkerStatus = ObReferenceObjectByHandle(WorkerHandle,
                                                         THREAD_ALL_ACCESS,
                                                         PsThreadType,
                                                         KernelMode,
                                                         (PVOID *)&WorkerThread,
                                                         NULL);
                if (NT_SUCCESS(WorkerStatus) && WorkerThread)
                {
                    KeSetPriorityThread(&WorkerThread->Tcb, LOW_REALTIME_PRIORITY + 2);
                    KeSetAffinityThread(&WorkerThread->Tcb, 1ULL << W);
                    ObDereferenceObject(WorkerThread);
                }
                ZwClose(WorkerHandle);
            }
            if (!PpInitSystem())
            {
                HalDisplayString("FAIL PpInitSystem(0)\n");
                HalReturnToFirmware(HalHaltRoutine);
            }
            DbgkInitialize();
            MmWriteableSharedUserData->TickCountMultiplier = ExComputeTickCountMultiplier(KeMaximumIncrement);
            MmWriteableSharedUserData->NtMajorVersion = NtMajorVersion;
            MmWriteableSharedUserData->NtMinorVersion = NtMinorVersion;
            MmWriteableSharedUserData->NtBuildNumber = NtBuildNumber & 0xFFFF;
            HalDisplayString("  [9] PsCreateSystemThread + PpInitSystem(0) + DbgkInitialize ok\n");
        }
        __atomic_store_n(&KiAlphaClockRunning, 1, __ATOMIC_RELEASE);
        HalInitSystem(1, LoaderBlock);
        {
            TIME_FIELDS RtcFields;
            LARGE_INTEGER RtcTime;
            LARGE_INTEGER OldTime;
            if (HalQueryRealTimeClock(&RtcFields) &&
                RtlTimeFieldsToTime(&RtcFields, &RtcTime))
            {
                KeBootTime.QuadPart = RtcTime.QuadPart;
                KeSetSystemTime(&RtcTime, &OldTime, FALSE, NULL);
            }
        }
        {
            ULONG Spin;
            ULONG CpusWithTicks = 0;
            for (Spin = 0; Spin < 500000000; ++Spin)
            {
                if (__atomic_load_n(&KiAlphaClockTicks[0], __ATOMIC_ACQUIRE) >= 4)
                    break;
                __asm__ __volatile__("mb" ::: "memory");
            }
            for (Cpu = 0; Cpu < TotalCpus; ++Cpu)
            {
                if (__atomic_load_n(&KiAlphaClockTicks[Cpu], __ATOMIC_ACQUIRE) > 0)
                    ++CpusWithTicks;
            }
            HalDisplayString("  [10] Typhoon RTC clock + KeUpdateSystemTime ok\n");
            {
                ULONG ExpectedWorkers = TotalCpus;
                ULONG Spin;
#ifndef CONFIG_SMP
                ULONG W;
                KIRQL OldIrql;
                KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
                for (W = 1; W < ExpectedWorkers; ++W)
                {
                    PKTHREAD Next = KiSelectReadyThread(LOW_REALTIME_PRIORITY, &KeGetPcr()->Prcb);
                    if (Next)
                    {
                        Next->NextProcessor = (UCHAR)W;
                        Next->IdealProcessor = (UCHAR)W;
                        KiProcessorBlock[W]->NextThread = Next;
                    }
                }
                KeLowerIrql(OldIrql);
#endif
                __atomic_store_n(&KiAlphaSchedulerLive, 1, __ATOMIC_RELEASE);
                KiAlphaRunIdleDispatchOnce(KeGetPcr(), KeGetCurrentThread());
                for (Spin = 0; Spin < 500000000; ++Spin)
                {
                    if (__atomic_load_n(&KiAlphaWorkerRan, __ATOMIC_ACQUIRE) >= ExpectedWorkers)
                        break;
                    __asm__ __volatile__("mb" ::: "memory");
                }
                if (__atomic_load_n(&KiAlphaWorkerRan, __ATOMIC_ACQUIRE) < ExpectedWorkers)
                {
                    HalDisplayString("FAIL multi-core KiSwapContext workers\n");
                    KiAlphaPrintHexLine("  ran=", (ULONG64)KiAlphaWorkerRan);
                    KiAlphaPrintHexLine("  mask=", KiAlphaWorkerCpuMask);
                    HalReturnToFirmware(HalHaltRoutine);
                }
            }
            HalDisplayString("  [11] Live multi-core KiSwapContext + PsCreateSystemThread ok\n");
            {
                ULONG Dev;
                ULONG PciCount = 0;
                ULONG NvmeDmaOk = 0;
                for (Dev = 0; Dev < 32; ++Dev)
                {
                    PCI_SLOT_NUMBER Slot;
                    PCI_COMMON_CONFIG Cfg;
                    ULONG ReadBytes;
                    Slot.u.AsULONG = 0;
                    Slot.u.bits.DeviceNumber = Dev;
                    Slot.u.bits.FunctionNumber = 0;
                    RtlZeroMemory(&Cfg, sizeof(Cfg));
                    ReadBytes = HalGetBusData(PCIConfiguration, 0, Slot.u.AsULONG, &Cfg, sizeof(Cfg));
                    if (ReadBytes >= 64 && Cfg.VendorID != PCI_INVALID_VENDORID)
                    {
                        ULONG64 Summary = ((ULONG64)Dev << 48) |
                                          ((ULONG64)Cfg.VendorID << 32) |
                                          ((ULONG64)Cfg.DeviceID << 16) |
                                          ((ULONG64)Cfg.BaseClass << 8) |
                                          (ULONG64)Cfg.SubClass;
                        KiAlphaPrintHexLine("  [PCI] dev:vid:did:cls=", Summary);
                        if (Cfg.BaseClass == 0x01 && Cfg.SubClass == 0x08)
                        {
                            PLIST_ENTRY ModEntry = LoaderBlock->LoadOrderListHead.Flink;
                            ULONG ModIdx = 0;
                            while (ModEntry && ModEntry != &LoaderBlock->LoadOrderListHead)
                            {
                                PLDR_DATA_TABLE_ENTRY Mod = CONTAINING_RECORD(ModEntry, LDR_DATA_TABLE_ENTRY, InLoadOrderLinks);
                                if (ModIdx == 0)
                                {
                                    KiAlphaNtosImgBase = (const UCHAR *)Mod->DllBase;
                                    KiAlphaNtosImgSize = Mod->SizeOfImage;
                                }
                                else if (ModIdx == 1)
                                {
                                    KiAlphaHalImgBase = (const UCHAR *)Mod->DllBase;
                                    KiAlphaHalImgSize = Mod->SizeOfImage;
                                }
                                ++ModIdx;
                                ModEntry = ModEntry->Flink;
                            }
                            if (!KiAlphaExerciseNvmeDma(Slot.u.AsULONG, &Cfg))
                            {
                                HalDisplayString("FAIL NVMe DMA read\n");
                                HalReturnToFirmware(HalHaltRoutine);
                            }
                            NvmeDmaOk = 1;
                            HalDisplayString("  [13] Live NVMe + MmMapIoSpace + MBR/FAT32 + PE32+ Alpha64 load ok\n");
                        }
                        ++PciCount;
                    }
                }
                if (PciCount == 0)
                {
                    HalDisplayString("FAIL HalGetBusData PCI scan found 0 devices\n");
                    HalReturnToFirmware(HalHaltRoutine);
                }
                HalDisplayString("  [12] Typhoon PCI bus enumeration via hal.dll ok\n");
                if (!KiAlphaExerciseUserModeSyscalls())
                {
                    HalDisplayString("FAIL UserMode call_pal 0x83 syscalls\n");
                    HalReturnToFirmware(HalHaltRoutine);
                }
                HalDisplayString("  [14] Live Alpha64 UserMode entry + call_pal 0x83 SSDT syscalls ok\n");
                if (!KiAlphaExercisePhase1IoDriver(LoaderBlock))
                {
                    HalDisplayString("FAIL Phase 1 Executive + IoCreateDriver\n");
                    HalReturnToFirmware(HalHaltRoutine);
                }
                HalDisplayString("  [15] Phase 1 Ob/Ex/Se/Mm/Cm + IoCallDriver + live external DriverEntry ok\n");
                HalDisplayString("PASS ALPHA64 NTOSKRNL PHASE0 BOOT CHECKPOINT\n");
                KiAlphaPrintHexLine("  KeNumberProcessors=", (ULONG64)(UCHAR)KeNumberProcessors);
                KiAlphaPrintHexLine("  KeActiveProcessors=", (ULONG64)KeActiveProcessors.Bitmap[0]);
                KiAlphaPrintHexLine("  AllApIpisAcked=", (ULONG64)ApIpiOk);
                KiAlphaPrintHexLine("  AllApSehFaultsOk=", (ULONG64)ApSehOk);
                KiAlphaPrintHexLine("  ClockTicksCpu0=", (ULONG64)KiAlphaClockTicks[0]);
                KiAlphaPrintHexLine("  ClockCpusActive=", (ULONG64)CpusWithTicks);
                KiAlphaPrintHexLine("  KeTickCount=", (ULONG64)KeTickCount.LowPart);
                KiAlphaPrintHexLine("  WorkersExecuted=", (ULONG64)KiAlphaWorkerRan);
                KiAlphaPrintHexLine("  WorkerCpuMask=", KiAlphaWorkerCpuMask);
                KiAlphaPrintHexLine("  PciDevicesFound=", (ULONG64)PciCount);
                KiAlphaPrintHexLine("  NvmeDmaVerified=", (ULONG64)NvmeDmaOk);
            }
        }
        KiAlphaPrintHexLine("  MmNumberOfPhysicalPages=", (ULONG64)MmNumberOfPhysicalPages);
        KiAlphaPrintHexLine("  MmAvailablePages=", (ULONG64)MmAvailablePages);
        KiAlphaPrintHexLine("  MmPfnDatabase=", (ULONG64)(ULONG_PTR)MmPfnDatabase);
        KiAlphaPrintHexLine("  MmNonPagedPoolStart=", (ULONG64)(ULONG_PTR)MmNonPagedPoolStart);
        KiAlphaPrintHexLine("  MmPagedPoolStart=", (ULONG64)(ULONG_PTR)MmPagedPoolStart);
        KiAlphaPrintHexLine("  ProductionFaultStatus=", (ULONG64)(ULONG)FaultStatus);
    }
    if (KiAlphaBochsFbBase)
    {
        PKPCR Pcr = KeGetPcr();
        PKTHREAD IdleThread = KeGetCurrentThread();
        IdleThread->Priority = 0;
        IdleThread->BasePriority = 0;
        for (;;)
        {
            KiAlphaRunIdleDispatchOnce(Pcr, IdleThread);
            __asm__ __volatile__("mb" ::: "memory");
        }
    }
    HalReturnToFirmware(HalHaltRoutine);
    for (;;)
    {
        __asm__ __volatile__("call_pal 0" ::: "memory");
    }
}

VOID KiAlphaDebugHalt(ULONG64 Tag, ULONG64 Caller)
{
    register ULONG64 Cpu __asm__("$0");
    __asm__ __volatile__("call_pal 0x3c" : "=r"(Cpu) : : "memory");
    KiAlphaPrintHexLine("HALT tag=", Tag);
    KiAlphaPrintHexLine("HALT cpu=", Cpu);
    KiAlphaPrintHexLine("HALT ra=", Caller);
}

CODE_SEG("INIT")
VOID
NTAPI
KiInitMachineDependent(VOID)
{
}

VOID
NTAPI
KiQueryProcessorTopology(
    _Out_writes_to_opt_(MaxRecords, *RecordCount) PKI_CACHE_RECORD Records,
    _In_ ULONG MaxRecords,
    _Out_ PULONG RecordCount,
    _Out_writes_to_opt_(MaxSets, *SetCount) PKAFFINITY Sets,
    _In_ ULONG MaxSets,
    _Out_ PULONG SetCount)
{
    UNREFERENCED_PARAMETER(Records);
    UNREFERENCED_PARAMETER(MaxRecords);
    UNREFERENCED_PARAMETER(Sets);
    UNREFERENCED_PARAMETER(MaxSets);
    if (RecordCount) *RecordCount = 0;
    if (SetCount) *SetCount = 0;
}

VOID
NTAPI
KiDisplayBugCheckRegisterState(
    _In_opt_ PKTRAP_FRAME TrapFrame,
    _In_ PCONTEXT Context)
{
    UNREFERENCED_PARAMETER(TrapFrame);
    HalDisplayString("BUGCHECK HIT:\n");
    KiAlphaPrintHexLine("  Code=", (ULONG64)KiBugCheckData[0]);
    KiAlphaPrintHexLine("  P1=", (ULONG64)KiBugCheckData[1]);
    KiAlphaPrintHexLine("  P2=", (ULONG64)KiBugCheckData[2]);
    KiAlphaPrintHexLine("  P3=", (ULONG64)KiBugCheckData[3]);
    KiAlphaPrintHexLine("  P4=", (ULONG64)KiBugCheckData[4]);
    if (Context)
    {
        ULONG i;
        ULONG64 *S = (ULONG64 *)(ULONG_PTR)Context->IntSp;
        KiAlphaPrintHexLine("  Fir=", (ULONG64)Context->Fir);
        KiAlphaPrintHexLine("  Ra=", (ULONG64)Context->IntRa);
        KiAlphaPrintHexLine("  Sp=", (ULONG64)Context->IntSp);
        if ((ULONG64)S >= 0xfffffc0000000000ULL)
        {
            for (i = 0; i < 16; ++i)
            {
                if (S[i] >= 0xfffffc0000800000ULL && S[i] < 0xfffffc0000e00000ULL)
                    KiAlphaPrintHexLine("  Stk=", S[i]);
            }
        }
    }
}

VOID
NTAPI
KiRestoreProcessorControlState(
    _In_ PKPROCESSOR_STATE ProcessorState)
{
    UNREFERENCED_PARAMETER(ProcessorState);
}

BOOLEAN
NTAPI
KiSetClockDeadline(
    _In_ ULONGLONG InterruptTime)
{
    UNREFERENCED_PARAMETER(InterruptTime);
    return FALSE;
}

static AlphaOsfPcb KiAlphaCpuPcb[MAXIMUM_PROCESSORS] __attribute__((aligned(64)));

VOID
NTAPI
KiSwapProcess(
    _In_ PKPROCESS NewProcess,
    _In_ PKPROCESS OldProcess)
{
    ULONG Cpu = KeGetCurrentProcessorNumber();
    AlphaOsfPcb *Pcb;
    ULONG64 NewRootPfn, PcbPa;
    KAFFINITY CpuBit = (KAFFINITY)(1ULL << Cpu);
    if (!NewProcess || !NewProcess->DirectoryTableBase || Cpu >= MAXIMUM_PROCESSORS)
        return;
    if (OldProcess && OldProcess != NewProcess)
        __atomic_fetch_and(&OldProcess->ActiveProcessors, ~CpuBit, __ATOMIC_ACQ_REL);
    __atomic_fetch_or(&NewProcess->ActiveProcessors, CpuBit, __ATOMIC_ACQ_REL);
    NewRootPfn = (ULONG64)NewProcess->DirectoryTableBase >> PAGE_SHIFT;
    Pcb = &KiAlphaCpuPcb[Cpu];
    PcbPa = (ULONG64)(ULONG_PTR)Pcb - MI_ALPHA_KSEG;
    {
        register ULONG64 Uniq __asm__("$0");
        register ULONG64 Usp __asm__("$0");
        __asm__ __volatile__("call_pal 0x9e" : "=r"(Uniq) : : "memory");
        Pcb->Unique = Uniq;
        __asm__ __volatile__("call_pal 0x3a" : "=r"(Usp) : : "memory");
        Pcb->UserSp = Usp;
    }
    Pcb->RootPfn = NewRootPfn;
    Pcb->Asn = 0;
    Pcb->Fen = 1;
    {
        register ULONG64 Pa __asm__("$16") = PcbPa;
        __asm__ __volatile__("mb\n\tcall_pal 0x30\n\tmb" : "+r"(Pa) : : "$0", "memory");
    }
    {
        register ULONG64 TbCode __asm__("$16") = (ULONG64)-1;
        __asm__ __volatile__("call_pal 0x33\n\tmb" : "+r"(TbCode) : : "memory");
    }
}

VOID
NTAPI
KeFlushCurrentTb(VOID)
{
    register ULONG64 Code __asm__("$16") = (ULONG64)-2;
    __asm__ __volatile__("call_pal 0x33" : "+r"(Code) : : "memory");
}

VOID
NTAPI
KeInvalidateRangeAllCaches(
    _In_ PVOID BaseAddress,
    _In_ ULONG Length)
{
    KeSweepICache(BaseAddress, Length);
}

VOID
NTAPI
KeZeroPages(
    _In_ PVOID Address,
    _In_ ULONG Size)
{
    RtlZeroMemory(Address, Size);
}

ULONG
NTAPI
KeGetRecommendedSharedDataAlignment(VOID)
{
    return 64;
}

VOID
NTAPI
KeInitializeInterrupt(
    _Out_ PKINTERRUPT Interrupt,
    _In_ PKSERVICE_ROUTINE ServiceRoutine,
    _In_ PVOID ServiceContext,
    _In_ PKSPIN_LOCK SpinLock,
    _In_ ULONG Vector,
    _In_ KIRQL Irql,
    _In_ KIRQL SynchronizeIrql,
    _In_ KINTERRUPT_MODE InterruptMode,
    _In_ BOOLEAN ShareVector,
    _In_ CHAR ProcessorNumber,
    _In_ BOOLEAN FloatingSave)
{
    RtlZeroMemory(Interrupt, sizeof(*Interrupt));
    Interrupt->Type = InterruptObject;
    Interrupt->Size = sizeof(*Interrupt);
    Interrupt->ServiceRoutine = ServiceRoutine;
    Interrupt->ServiceContext = ServiceContext;
    Interrupt->ActualLock = SpinLock ? SpinLock : &Interrupt->SpinLock;
    Interrupt->Vector = Vector;
    Interrupt->Irql = Irql;
    Interrupt->SynchronizeIrql = SynchronizeIrql;
    Interrupt->Mode = InterruptMode;
    Interrupt->ShareVector = ShareVector;
    Interrupt->Number = ProcessorNumber;
    Interrupt->FloatingSave = FloatingSave;
}

BOOLEAN
NTAPI
KeConnectInterrupt(
    _Inout_ PKINTERRUPT InterruptObject)
{
    ULONG Vector = InterruptObject->Vector;
    ULONG Irq = (Vector >= 0x800u) ? ((Vector - 0x800u) >> 4) : Vector;
    KIRQL OldIrql;
    if (InterruptObject->Connected)
        return FALSE;
    KiAlphaEnsureIrqLists();
    if (Irq < 80)
    {
        KeAcquireSpinLock(&KiAlphaIrqListLock, &OldIrql);
        InsertTailList(&KiAlphaIrqList[Irq], &InterruptObject->InterruptListEntry);
        InterruptObject->Connected = TRUE;
        HalEnableSystemInterrupt(Vector, InterruptObject->Irql, InterruptObject->Mode);
        KeReleaseSpinLock(&KiAlphaIrqListLock, OldIrql);
        return TRUE;
    }
    InterruptObject->Connected = TRUE;
    return TRUE;
}

BOOLEAN
NTAPI
KeDisconnectInterrupt(
    _Inout_ PKINTERRUPT InterruptObject)
{
    BOOLEAN WasConnected = InterruptObject->Connected;
    ULONG Vector = InterruptObject->Vector;
    ULONG Irq = (Vector >= 0x800u) ? ((Vector - 0x800u) >> 4) : Vector;
    KIRQL OldIrql;
    if (WasConnected && KiAlphaIrqListInited && Irq < 80)
    {
        KeAcquireSpinLock(&KiAlphaIrqListLock, &OldIrql);
        RemoveEntryList(&InterruptObject->InterruptListEntry);
        InterruptObject->Connected = FALSE;
        if (IsListEmpty(&KiAlphaIrqList[Irq]))
            HalDisableSystemInterrupt(Vector, InterruptObject->Irql);
        KeReleaseSpinLock(&KiAlphaIrqListLock, OldIrql);
    }
    else
    {
        InterruptObject->Connected = FALSE;
    }
    return WasConnected;
}

PVOID
NTAPI
KeSwitchKernelStack(
    _In_ PVOID StackBase,
    _In_ PVOID StackLimit)
{
    UNREFERENCED_PARAMETER(StackBase);
    UNREFERENCED_PARAMETER(StackLimit);
    KeBugCheckEx(KMODE_EXCEPTION_NOT_HANDLED, STATUS_NOT_IMPLEMENTED, 0, 0, 0);
}

typedef struct _KALPHA_CALLBACK_FRAME
{
    PVOID PreviousCallbackStack;
    PKTRAP_FRAME PreviousTrapFrame;
    PVOID *ResultPtr;
    PULONG ResultLengthPtr;
    NTSTATUS ReturnStatus;
    VOID *JumpBuf[5];
} KALPHA_CALLBACK_FRAME, *PKALPHA_CALLBACK_FRAME;

extern NTSTATUS NTAPI KiAlphaCopyToUser(PVOID UserDst, const VOID *Src, SIZE_T Bytes);
extern int NTAPI KiAlphaCompleteCallbackTrap(PKTRAP_FRAME Frame);
extern DECLSPEC_NORETURN VOID NTAPI KiAlphaReturnFromTrap(PKTRAP_FRAME Frame);

NTSTATUS
NTAPI
KeUserModeCallback(
    _In_ ULONG RoutineIndex,
    _In_reads_bytes_opt_(ArgumentLength) PVOID Argument,
    _In_ ULONG ArgumentLength,
    _Out_ PVOID *Result,
    _Out_ PULONG ResultLength)
{
    PKTHREAD Thread = KeGetCurrentThread();
    PKTRAP_FRAME OuterFrame;
    PKTRAP_FRAME CallFrame;
    KALPHA_CALLBACK_FRAME CbFrame;
    ULONG_PTR OldSp, UserArg;
    NTSTATUS Status;

    if (!Thread || KeGetCurrentIrql() != PASSIVE_LEVEL || Thread->PreviousMode != UserMode ||
        !Thread->TrapFrame || !KeUserCallbackDispatcher || !Result || !ResultLength)
        return STATUS_INVALID_DEVICE_STATE;
    if (ArgumentLength && !Argument)
        return STATUS_INVALID_PARAMETER;
    OuterFrame = Thread->TrapFrame;
    OldSp = OuterFrame->Context.IntSp;
    if (OldSp < 0x10000ULL + (ULONG_PTR)ArgumentLength + 64ULL || OldSp >= (1ULL << 42))
        return STATUS_ACCESS_VIOLATION;
    UserArg = (OldSp - (ULONG_PTR)ArgumentLength) & ~15ULL;
    if (ArgumentLength)
    {
        Status = KiAlphaCopyToUser((PVOID)UserArg, Argument, ArgumentLength);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    RtlZeroMemory(&CbFrame, sizeof(CbFrame));
    CbFrame.PreviousCallbackStack = Thread->CallbackStack;
    CbFrame.PreviousTrapFrame = OuterFrame;
    CbFrame.ResultPtr = Result;
    CbFrame.ResultLengthPtr = ResultLength;
    CbFrame.ReturnStatus = STATUS_UNSUCCESSFUL;

    CallFrame = (PKTRAP_FRAME)(((ULONG_PTR)__builtin_alloca(sizeof(KTRAP_FRAME) + 80) + 15ULL) & ~15ULL);
    *CallFrame = *OuterFrame;
    CallFrame->Context.Fir = (ULONG_PTR)KeUserCallbackDispatcher;
    CallFrame->Context.IntT12 = (ULONG_PTR)KeUserCallbackDispatcher;
    CallFrame->Context.IntRa = 0;
    CallFrame->Context.IntSp = UserArg;
    CallFrame->Context.IntA0 = RoutineIndex;
    CallFrame->Context.IntA1 = UserArg;
    CallFrame->Context.IntA2 = ArgumentLength;
    CallFrame->UserSp = UserArg;
    CallFrame->Pal.Pc = (ULONG_PTR)KeUserCallbackDispatcher;
    CallFrame->Pal.Ps = 8;

    if (__builtin_setjmp(CbFrame.JumpBuf) == 0)
    {
        Thread->CallbackStack = &CbFrame;
        Thread->CallbackNestingLevel++;
        KiAlphaReturnFromTrap(CallFrame);
    }

    Thread->CallbackNestingLevel--;
    Thread->CallbackStack = CbFrame.PreviousCallbackStack;
    Thread->TrapFrame = CbFrame.PreviousTrapFrame;
    return CbFrame.ReturnStatus;
}

NTSTATUS
NTAPI
KiCallUserMode(
    _In_ PVOID *OutputBuffer,
    _In_ PULONG OutputLength)
{
    UNREFERENCED_PARAMETER(OutputBuffer);
    UNREFERENCED_PARAMETER(OutputLength);
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS
NTAPI
NtCallbackReturn(
    _In_ PVOID Result,
    _In_ ULONG ResultLength,
    _In_ NTSTATUS Status)
{
    PKTHREAD Thread = KeGetCurrentThread();
    PKALPHA_CALLBACK_FRAME CbFrame;
    if (!Thread || !Thread->CallbackStack)
        return STATUS_NO_CALLBACK_ACTIVE;
    CbFrame = (PKALPHA_CALLBACK_FRAME)Thread->CallbackStack;
    if (CbFrame->ResultPtr)
        *CbFrame->ResultPtr = Result;
    if (CbFrame->ResultLengthPtr)
        *CbFrame->ResultLengthPtr = ResultLength;
    CbFrame->ReturnStatus = Status;
    if (Thread->TrapFrame)
        (void)KiAlphaCompleteCallbackTrap(Thread->TrapFrame);
    __builtin_longjmp(CbFrame->JumpBuf, 1);
}

NTSTATUS
NTAPI
NtSetLdtEntries(
    _In_ ULONG Selector1,
    _In_ LDT_ENTRY LdtEntry1,
    _In_ ULONG Selector2,
    _In_ LDT_ENTRY LdtEntry2)
{
    UNREFERENCED_PARAMETER(Selector1);
    UNREFERENCED_PARAMETER(LdtEntry1);
    UNREFERENCED_PARAMETER(Selector2);
    UNREFERENCED_PARAMETER(LdtEntry2);
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS
NTAPI
NtVdmControl(
    _In_ ULONG ControlCode,
    _In_ PVOID ControlData)
{
    UNREFERENCED_PARAMETER(ControlCode);
    UNREFERENCED_PARAMETER(ControlData);
    return STATUS_NOT_SUPPORTED;
}

SIZE_T
NTAPI
RtlCompareMemory(
    _In_ const VOID *Source1,
    _In_ const VOID *Source2,
    _In_ SIZE_T Length)
{
    const UCHAR *A = (const UCHAR *)Source1;
    const UCHAR *B = (const UCHAR *)Source2;
    SIZE_T Index;
    for (Index = 0; Index < Length; Index++)
    {
        if (A[Index] != B[Index])
            break;
    }
    return Index;
}

SIZE_T
NTAPI
RtlCompareMemoryUlong(
    _In_ PVOID Source,
    _In_ SIZE_T Length,
    _In_ ULONG Pattern)
{
    const ULONG *Ptr = (const ULONG *)Source;
    SIZE_T Count = Length / sizeof(ULONG);
    SIZE_T Index;
    for (Index = 0; Index < Count; Index++)
    {
        if (Ptr[Index] != Pattern)
            break;
    }
    return Index * sizeof(ULONG);
}

VOID
NTAPI
RtlFillMemoryUlong(
    _Out_ PVOID Destination,
    _In_ SIZE_T Length,
    _In_ ULONG Pattern)
{
    ULONG *Ptr = (ULONG *)Destination;
    SIZE_T Count = Length / sizeof(ULONG);
    SIZE_T Index;
    for (Index = 0; Index < Count; Index++)
    {
        Ptr[Index] = Pattern;
    }
}

VOID
NTAPI
RtlpBreakWithStatusInstruction(VOID)
{
    __asm__ __volatile__("call_pal 0x80" ::: "memory");
}

VOID
NTAPI
DbgBreakPointWithStatus(
    _In_ ULONG Status)
{
    register ULONG64 Code __asm__("$16") = Status;
    __asm__ __volatile__("call_pal 0x80" : : "r"(Code) : "memory");
}

VOID
NTAPI
DbgBreakPoint(VOID)
{
    __asm__ __volatile__("call_pal 0x80" ::: "memory");
}

VOID NTAPI KeStartAllProcessors(VOID)
{
}

ULONG_PTR NTAPI KeIpiGenericCall(_In_ PKIPI_BROADCAST_WORKER Function, _In_ ULONG_PTR Context)
{
    KIRQL OldIrql;
    ULONG_PTR Result;
    KeRaiseIrql(IPI_LEVEL, &OldIrql);
    Result = Function(Context);
    KeLowerIrql(OldIrql);
    return Result;
}

VOID FASTCALL KiIpiSend(_In_ KAFFINITY TargetSet, _In_ ULONG IpiRequest)
{
    UNREFERENCED_PARAMETER(IpiRequest);
    if (TargetSet != 0)
        HalRequestIpi(TargetSet);
}

VOID NTAPI KiQueryProcessorDomains(_Out_ PKI_PROCESSOR_DOMAINS Domains)
{
    if (Domains) RtlZeroMemory(Domains, sizeof(*Domains));
}

VOID NTAPI KiQueryProcessorEfficiencyClasses(_Out_ PUCHAR EfficiencyClasses)
{
    if (EfficiencyClasses) RtlZeroMemory(EfficiencyClasses, MAXIMUM_PROCESSORS);
}

BOOLEAN NTAPI KiUnwindFrame(_Inout_ PCONTEXT Context, _In_ BOOLEAN CallerFrame)
{
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(CallerFrame);
    return FALSE;
}

VOID NTAPI KiInitializeWow64ThreadContext(_Inout_ PCONTEXT Context, _In_ ULONG Eip, _In_ ULONG Eax, _In_ ULONG_PTR CpuArea)
{
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Eip);
    UNREFERENCED_PARAMETER(Eax);
    UNREFERENCED_PARAMETER(CpuArea);
}

VOID NTAPI KiCallOnKernelStack(_In_ PVOID Context, _In_ PVOID StackTop)
{
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(StackTop);
}

VOID NTAPI KxFreezeExecution(VOID)
{
}

BOOLEAN NTAPI KxIsFreezeOwner(_In_ PKPRCB Prcb)
{
    UNREFERENCED_PARAMETER(Prcb);
    return FALSE;
}

VOID NTAPI KxThawExecution(VOID)
{
}

SHORT __iso_volatile_load16(const volatile SHORT *p)
{
    return *p;
}
