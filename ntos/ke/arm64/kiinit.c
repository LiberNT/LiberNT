/*
 * PROJECT:         ReactOS Kernel
 * LICENSE:         BSD - See COPYING.ARM in the top level directory
 * FILE:            ntoskrnl/ke/arm64/kiinit.c
 * PURPOSE:         Kernel initialization stubs for ARM64
 * COPYRIGHT:       Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>
#include <arm64pl011.h>

ARM64_CPU_FEATURES Arm64CpuFeatures;

static LONG KiArm64OnlineProcessorCount;

KSCHEDULER_SUBNODE KiNode0SubNode;

struct _KPCR;

FORCEINLINE
ULONG64
KiArm64TtbrToPa(
    _In_ ULONG64 Ttbr)
{
    return Ttbr & 0x0000FFFFFFFFF000ULL;
}

#define SCTLR_EL1_A     (1ULL << 1)
#define SCTLR_EL1_SA    (1ULL << 3)
#define SCTLR_EL1_SA0   (1ULL << 4)
#define SCTLR_EL1_nAA   (1ULL << 6)
#define SCTLR_EL1_I     (1ULL << 12)
#define SCTLR_EL1_DZE   (1ULL << 14)
#define SCTLR_EL1_nTWE  (1ULL << 18)
#define SCTLR_EL1_UCI   (1ULL << 26)
#define SCTLR_EL1_BT0   (1ULL << 35)
#define SCTLR_EL1_BT1   (1ULL << 36)
#define KI_ARM64_ID_AA64ISAR0_ATOMIC_LSE 2
#define KI_ARM64_CNTKCTL_EL0VCTEN (1ULL << 1)
#define KI_ARM64_PMUSERENR_CR (1ULL << 2)
#define KI_ARM64_QPC_BYPASS_CONFIGURATION 0x0001
#define KI_ARM64_IMPLEMENTER_ARM 0x41
#define KI_ARM64_PART_CORTEX_A73 0xD09

static
ARM64_CPU_FEATURES
KiArm64ReadCpuFeatures(VOID)
{
    ARM64_CPU_FEATURES Features = {0};
    ULONG64 Pfr0, Pfr1, Isar0, Isar1, Mmfr0, Mmfr1, Mmfr2, Ctr;
    ULONG AsidField;

    Pfr0 = ARM64_READ_SYSREG(ID_AA64PFR0_EL1);
    Pfr1 = ARM64_READ_SYSREG(ID_AA64PFR1_EL1);
    Isar0 = ARM64_READ_SYSREG(ID_AA64ISAR0_EL1);
    Isar1 = ARM64_READ_SYSREG(ID_AA64ISAR1_EL1);
    Mmfr0 = ARM64_READ_SYSREG(ID_AA64MMFR0_EL1);
    Mmfr1 = ARM64_READ_SYSREG(ID_AA64MMFR1_EL1);
    Mmfr2 = ARM64_READ_SYSREG(ID_AA64MMFR2_EL1);
    Ctr = ARM64_READ_SYSREG(CTR_EL0);

    Features.HafdbsSupported = (ULONG)(Mmfr1 & 0xFULL);
    Features.PanSupported = (((Mmfr1 >> 20) & 0xFULL) != 0);
    Features.SveSupported = (((Pfr0 >> 32) & 0xFULL) != 0);
    Features.SmeSupported = (((Pfr1 >> 24) & 0xFULL) != 0);
    Features.SsbsSupported = (((Pfr1 >> 4) & 0xFULL) != 0);
    Features.El2Implemented = (((Pfr0 >> 8) & 0xFULL) != 0);
    Features.AtomicSupported = (ULONG)((Isar0 >> 20) & 0xFULL);
    Features.FpSupported = (((Pfr0 >> 16) & 0xFULL) != 0xFULL);
    Features.NeonSupported = (((Pfr0 >> 20) & 0xFULL) != 0xFULL);
    Features.AesSupported = (ULONG)((Isar0 >> 4) & 0xFULL);
    Features.Sha1Supported = (ULONG)((Isar0 >> 8) & 0xFULL);
    Features.Sha2Supported = (ULONG)((Isar0 >> 12) & 0xFULL);
    Features.Crc32Supported = (ULONG)((Isar0 >> 16) & 0xFULL);
    Features.DotProdSupported = (ULONG)((Isar0 >> 44) & 0xFULL);
    Features.JscvtSupported = (ULONG)((Isar1 >> 12) & 0xFULL);
    Features.LrcpcSupported = (ULONG)((Isar1 >> 20) & 0xFULL);
    Features.Lse2Supported = (ULONG)((Mmfr2 >> 32) & 0xFULL);
    AsidField = (ULONG)((Mmfr0 >> 4) & 0xFULL);
    Features.AsidBits = (AsidField >= 2) ? 16 : 8;
    Features.DcacheLineSize = 4u << ((Ctr >> 16) & 0xFULL);
    Features.IcacheLineSize = 4u << (Ctr & 0xFULL);

    return Features;
}

static
ULONG_PTR
KiArm64FeatureSignature(_In_ ARM64_CPU_FEATURES Features)
{
    return (ULONG_PTR)((Features.HafdbsSupported & 0xF) |
                       ((Features.PanSupported & 0x1) << 4) |
                       ((Features.SveSupported & 0x1) << 5) |
                       ((Features.SmeSupported & 0x1) << 6) |
                       ((Features.AtomicSupported & 0xF) << 8) |
                       ((Features.NeonSupported & 0x1) << 12) |
                       ((Features.AsidBits & 0x1F) << 13) |
                       ((Features.HaEnabled & 0x1) << 18) |
                       ((Features.HdEnabled & 0x1) << 19) |
                       ((Features.DcacheLineSize & 0xFF) << 20) |
                       ((Features.IcacheLineSize & 0xFF) << 28));
}

static
VOID
KiArm64ValidateProcessorFeatures(
    _In_ ULONG ProcessorNumber,
    _In_ ARM64_CPU_FEATURES LocalFeatures)
{
    BOOLEAN Mismatch = FALSE;

    if ((Arm64CpuFeatures.NeonSupported && !LocalFeatures.NeonSupported) ||
        (Arm64CpuFeatures.FpSupported && !LocalFeatures.FpSupported) ||
        (Arm64CpuFeatures.PanSupported && !LocalFeatures.PanSupported) ||
        (Arm64CpuFeatures.SveSupported && !LocalFeatures.SveSupported) ||
        (Arm64CpuFeatures.SmeSupported && !LocalFeatures.SmeSupported) ||
        (Arm64CpuFeatures.SsbsSupported && !LocalFeatures.SsbsSupported))
    {
        Mismatch = TRUE;
    }

    if ((Arm64CpuFeatures.HaEnabled && (LocalFeatures.HafdbsSupported < 1)) ||
        (Arm64CpuFeatures.HdEnabled && (LocalFeatures.HafdbsSupported < 2)))
    {
        Mismatch = TRUE;
    }

    if ((Arm64CpuFeatures.AtomicSupported >= KI_ARM64_ID_AA64ISAR0_ATOMIC_LSE) &&
        (LocalFeatures.AtomicSupported < KI_ARM64_ID_AA64ISAR0_ATOMIC_LSE))
    {
        Mismatch = TRUE;
    }

    if ((Arm64CpuFeatures.AesSupported && !LocalFeatures.AesSupported) ||
        (Arm64CpuFeatures.Sha1Supported && !LocalFeatures.Sha1Supported) ||
        (Arm64CpuFeatures.Sha2Supported && !LocalFeatures.Sha2Supported) ||
        (Arm64CpuFeatures.Crc32Supported && !LocalFeatures.Crc32Supported) ||
        (Arm64CpuFeatures.DotProdSupported && !LocalFeatures.DotProdSupported) ||
        (Arm64CpuFeatures.JscvtSupported && !LocalFeatures.JscvtSupported) ||
        (Arm64CpuFeatures.LrcpcSupported && !LocalFeatures.LrcpcSupported))
    {
        Mismatch = TRUE;
    }

    if ((Arm64CpuFeatures.DcacheLineSize != LocalFeatures.DcacheLineSize) ||
        (Arm64CpuFeatures.IcacheLineSize != LocalFeatures.IcacheLineSize) ||
        (Arm64CpuFeatures.AsidBits != LocalFeatures.AsidBits))
    {
        Mismatch = TRUE;
    }

    if (Mismatch)
    {
        KeBugCheckEx(MULTIPROCESSOR_CONFIGURATION_NOT_SUPPORTED,
                     ProcessorNumber,
                     KiArm64FeatureSignature(Arm64CpuFeatures),
                     KiArm64FeatureSignature(LocalFeatures),
                     0);
    }
}

FORCEINLINE
VOID
KiArm64ApplySctlrPolicy(VOID)
{
    ULONG64 Sctlr;
    ULONG64 NewSctlr;

    Sctlr = ARM64_READ_SYSREG(SCTLR_EL1);
    /* Permit the architectural EL0 instructions used by optimized runtimes. */
    NewSctlr = (Sctlr & ~(SCTLR_EL1_A | SCTLR_EL1_BT0 | SCTLR_EL1_BT1)) |
               SCTLR_EL1_SA | SCTLR_EL1_SA0 | SCTLR_EL1_I | SCTLR_EL1_DZE |
               SCTLR_EL1_nTWE | SCTLR_EL1_UCI;
    if (((ARM64_READ_SYSREG(ID_AA64MMFR2_EL1) >> 32) & 0xFULL) != 0)
        NewSctlr |= SCTLR_EL1_nAA;
    if (NewSctlr != Sctlr)
    {
        ARM64_WRITE_SYSREG(SCTLR_EL1, NewSctlr);
        ARM64_ISB();
    }
}

static
BOOLEAN
KiArm64EnableUserPerformanceCounter(
    _Out_ PULONG64 CounterFrequency)
{
    ULONG64 CounterControl, Dfr0, Frequency, Midr, PmuUserEnable;
    ULONG Implementer, PartNumber, PmuVersion;

    Dfr0 = ARM64_READ_SYSREG(ID_AA64DFR0_EL1);
    PmuVersion = (ULONG)((Dfr0 >> 8) & 0xF);
    if ((PmuVersion != 0) && (PmuVersion != 0xF))
    {
        PmuUserEnable = ARM64_READ_SYSREG(PMUSERENR_EL0);
        PmuUserEnable |= KI_ARM64_PMUSERENR_CR;
        ARM64_WRITE_SYSREG(PMUSERENR_EL0, PmuUserEnable);
        ARM64_ISB();
    }

    Frequency = ARM64_READ_SYSREG(CNTFRQ_EL0);
    *CounterFrequency = Frequency;
    if ((Frequency == 0) || (Frequency > 10000000000ULL))
        return FALSE;

    Midr = ARM64_READ_SYSREG(MIDR_EL1);
    Implementer = (ULONG)((Midr >> 24) & 0xFF);
    PartNumber = (ULONG)((Midr >> 4) & 0xFFF);
    if ((Implementer == KI_ARM64_IMPLEMENTER_ARM) &&
        (PartNumber == KI_ARM64_PART_CORTEX_A73))
    {
        /* Keep the syscall path until its counter-read erratum is handled. */
        return FALSE;
    }

    CounterControl = ARM64_READ_SYSREG(CNTKCTL_EL1);
    CounterControl |= KI_ARM64_CNTKCTL_EL0VCTEN;
    ARM64_WRITE_SYSREG(CNTKCTL_EL1, CounterControl);
    ARM64_ISB();
    return TRUE;
}

#ifndef KE_ARM64_TTBR1_L0_OFFSET
#define KE_ARM64_TTBR1_L0_OFFSET 0x800ULL
#endif

#ifndef PCR_MAJOR_VERSION
#define PCR_MAJOR_VERSION 1
#endif

#ifndef PCR_MINOR_VERSION
#define PCR_MINOR_VERSION 1
#endif

#ifndef PRCB_BUILD_UNIPROCESSOR
#define PRCB_BUILD_UNIPROCESSOR 0x0001
#endif

#ifndef PRCB_BUILD_DEBUG
#define PRCB_BUILD_DEBUG 0x0002
#endif

#ifndef PRCB_MAJOR_VERSION
#define PRCB_MAJOR_VERSION 1
#endif

#ifndef PRCB_MINOR_VERSION
#define PRCB_MINOR_VERSION 1
#endif

#define ARM64_STUB() UNIMPLEMENTED_DBGBREAK()

VOID
KdpDprintf(
    _In_z_ PCSTR Format,
    ...);
extern ULONGLONG KdpTimeStampOffsetMicroseconds;

extern BOOLEAN KdDebuggerNotPresent;
extern BOOLEAN RtlpUse16ByteSLists;
extern VOID NTAPI ExInitPoolLookasidePointers(VOID);
extern PVOID KiArm64P0BootStack;
extern PVOID KiArm64P0BootStackLimit;

KINTERRUPT KxUnexpectedInterrupt;
ULONG KeNumberProcessIds;
ULONG KeNumberTbEntries;
PKIPCR KeArm64CurrentPcr;
PKTHREAD KeArm64CurrentThread;
KIRQL KeArm64CurrentIrql;
BOOLEAN KeArm64DpcRoutineActive;
PVOID KiArm64InterruptStack;

static KIPCR KiArm64PcrStub;
static KIPCR KiArm64BootPcr;

extern const UINT64 KiArm64EarlyVectorTable[];

typedef enum _ARM64_PRCB_CACHE_INDEX
{
    Arm64CacheL1D = 0,
    Arm64CacheL2D,
    Arm64CacheL1I,
    Arm64CacheL2I,
    Arm64CacheUnified,
    Arm64CacheDescriptorCount
} ARM64_PRCB_CACHE_INDEX;

static
VOID
KiArm64InitCacheDescriptor(_Out_ PCACHE_DESCRIPTOR Cache,
                           _In_ UCHAR Level,
                           _In_ PROCESSOR_CACHE_TYPE Type,
                           _In_ ULONG Size,
                           _In_ ULONG LineSize)
{
    RtlZeroMemory(Cache, sizeof(*Cache));
    Cache->Level = Level;
    Cache->Associativity = 0;
    Cache->LineSize = (USHORT)LineSize;
    Cache->Size = Size;
    Cache->Type = Type;
}

static VOID NTAPI KiArm64SystemStartupWrapper(PKSTART_ROUTINE StartRoutine,
                                          PVOID StartContext);

static VOID NTAPI
KiArm64IdleStartRoutine(PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    KiIdleLoop();
}

static VOID NTAPI
KiArm64SystemStartupWrapper(PKSTART_ROUTINE StartRoutine,
                            PVOID StartContext)
{
    if (StartRoutine != NULL)
    {
        StartRoutine(StartContext);
    }
    KiIdleLoop();
}

static
VOID
KiArm64PrepareBootPcr(_Inout_opt_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    PKIPCR Pcr;

    RtlZeroMemory(&KiArm64BootPcr, sizeof(KiArm64BootPcr));

    Pcr = &KiArm64BootPcr;
    KeArm64CurrentPcr = Pcr;
    Pcr->Self = (struct _KPCR *)Pcr;
    Pcr->CurrentPrcb = &Pcr->Prcb;
    Pcr->Prcb.Context = &Pcr->Prcb.ProcessorState.ContextFrame;
    Pcr->LockArray = Pcr->Prcb.LockQueue;
    Pcr->CurrentIrql = PASSIVE_LEVEL;

    KeArm64CurrentIrql = PASSIVE_LEVEL;
    KeArm64DpcRoutineActive = FALSE;

    if (LoaderBlock)
    {
        KeArm64CurrentThread = (PKTHREAD)LoaderBlock->Thread;
        Pcr->Prcb.CurrentThread = KeArm64CurrentThread;
        Pcr->Prcb.IdleThread = KeArm64CurrentThread;
        Pcr->Prcb.NextThread = NULL;
        Pcr->Prcb.SpBase = (PVOID)LoaderBlock->KernelStack;
    }
    else
    {
        KeArm64CurrentThread = NULL;
    }
}

static VOID
KiArm64InitializeStubPcr(VOID)
{
    RtlZeroMemory(&KiArm64PcrStub, sizeof(KiArm64PcrStub));
    KeArm64CurrentPcr = &KiArm64PcrStub;
    KeArm64CurrentPcr->CurrentPrcb = &KeArm64CurrentPcr->Prcb;
    KeArm64CurrentPcr->LockArray = KeArm64CurrentPcr->Prcb.LockQueue;
    KeArm64CurrentPcr->Self = (struct _KPCR *)KeArm64CurrentPcr;
    KeArm64CurrentPcr->CurrentIrql = PASSIVE_LEVEL;
    RtlZeroMemory(&KeArm64CurrentPcr->Prcb, sizeof(KeArm64CurrentPcr->Prcb));
    KeArm64CurrentIrql = PASSIVE_LEVEL;
    KeArm64DpcRoutineActive = FALSE;
}

CODE_SEG("INIT")
VOID
NTAPI
KiInitMachineDependent(VOID)
{
    /* Only initialize stub PCR if we don't have a real PCR yet.
     * During normal boot, KiInitializeSystem already set up the real PCR
     * via KiInitializePcr before calling KiInitializeKernel, which in turn
     * calls KiInitSpinLocks to initialize the PRCB LockQueue.
     * We must NOT overwrite KeArm64CurrentPcr with the stub if it's already
     * pointing to a real, initialized PCR/PRCB. */
    if (KeArm64CurrentPcr == NULL ||
        KeArm64CurrentPcr == &KiArm64PcrStub ||
        KeArm64CurrentPcr->Prcb.LockQueue[LockQueuePfnLock].Lock == NULL)
    {
        /* PCR not initialized yet, use stub */
        KiArm64InitializeStubPcr();
    }
    KiInitializeMachineType();
}

VOID
NTAPI
KiInitializeKernel(_Inout_ PKPROCESS InitProcess,
                   _Inout_ PKTHREAD InitThread,
                   _In_ PVOID IdleStack,
                   _Inout_ PKPRCB Prcb,
                   _In_ CCHAR Number,
                   _Inout_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    PKTHREAD Thread;
    ULONG_PTR DirectoryTableBase[2] = {0, 0};
    /* Quiet bring-up: suppress verbose kernel init traces */


    if ((InitProcess == NULL) ||
        (InitThread == NULL) ||
        (Prcb == NULL) ||
        (LoaderBlock == NULL))
    {
        KdPrintEx((DPFLTR_DEFAULT_ID, DPFLTR_ERROR_LEVEL,
                   "[arm64] KiInitializeKernel missing arguments\n"));
        return;
    }

    /* Initialize spin locks and DPC bookkeeping */
    KiInitSpinLocks(Prcb, Number);

    /* Initialize the Power Management Support for this PRCB */
    PoInitializePrcb(Prcb);

    /* Bind the idle stack */
    Prcb->SpBase = IdleStack;

    KiArm64SaveProcessorClock((ULONG)Number);

    /* Boot CPU only work */
    if (Number == 0)
    {
        {
            ULONG64 Ttbr0;
            ULONG64 Ttbr1;

            Ttbr0 = ARM64_READ_SYSREG(TTBR0_EL1);
            Ttbr1 = ARM64_READ_SYSREG(TTBR1_EL1);

            DirectoryTableBase[0] = (ULONG_PTR)KiArm64TtbrToPa(Ttbr0);
            DirectoryTableBase[1] = (ULONG_PTR)KiArm64TtbrToPa(Ttbr1);
        }

        /*
         * Match the NT ARM64 translation contract: a shared 4 KB L0 root is
         * split between 47-bit TTBR0 and TTBR1 walks. TTBR0 starts at the page
         * base and TTBR1 starts at the upper-half L0 slot offset.
         */
        {
            ULONG64 TcrEl1;
            ULONG64 T0sz;
            ULONG64 T1sz;
            ULONG64 Ips;
            ULONG64 NewTcr;
            ULONG64 Ttbr1;
            ULONG64 Ttbr1Root;

            TcrEl1 = ARM64_READ_SYSREG(TCR_EL1);
            T0sz = TcrEl1 & 0x3FULL;
            T1sz = (TcrEl1 >> 16) & 0x3FULL;
            Ips = (TcrEl1 >> 32) & 0x7ULL;

            if ((T0sz != 17) || (T1sz != 17) || (Ips != 5))
            {
                Ttbr1 = ARM64_READ_SYSREG(TTBR1_EL1);
                Ttbr1Root = KiArm64TtbrToPa(Ttbr1);

                if ((Ttbr1Root != 0) && (T1sz != 17))
                {
                    ULONG64 Ttbr1Upper = Ttbr1Root + KE_ARM64_TTBR1_L0_OFFSET;

                    ARM64_DSB(ISHST);
                    ARM64_WRITE_SYSREG(TTBR1_EL1, Ttbr1Upper);
                    ARM64_ISB();
                }

                NewTcr = TcrEl1;

                /* T0SZ/T1SZ = 17 gives the Win11-visible 47-bit VA geometry. */
                NewTcr &= ~0x3FULL;
                NewTcr |= 17ULL;
                NewTcr &= ~(0x3FULL << 16);
                NewTcr |= (17ULL << 16);

                /* IPS = 0b101 exposes a 48-bit physical address size. */
                NewTcr &= ~(0x7ULL << 32);
                NewTcr |= (5ULL << 32);

                /* Ensure proper TTBR0 attributes for 4KB granule. */
                NewTcr &= ~(0x3ULL << 14);   /* TG0 = 0b00 (4KB) */
                NewTcr |= (0x3ULL << 12);    /* SH0 = Inner Shareable */
                NewTcr &= ~(0x3ULL << 10);
                NewTcr |= (0x1ULL << 10);    /* ORGN0 = Write-Back Write-Allocate */
                NewTcr &= ~(0x3ULL << 8);
                NewTcr |= (0x1ULL << 8);     /* IRGN0 = Write-Back Write-Allocate */
                NewTcr &= ~(0x3ULL << 30);   /* TG1 = 0b10 (4KB) */
                NewTcr |= (0x2ULL << 30);
                NewTcr &= ~(0x3ULL << 28);
                NewTcr |= (0x3ULL << 28);    /* SH1 = Inner Shareable */
                NewTcr &= ~(0x3ULL << 26);
                NewTcr |= (0x1ULL << 26);    /* ORGN1 = Write-Back Write-Allocate */
                NewTcr &= ~(0x3ULL << 24);
                NewTcr |= (0x1ULL << 24);    /* IRGN1 = Write-Back Write-Allocate */
                NewTcr |= (1ULL << 22);      /* A1=1: TTBR1 defines the current ASID (matches Win11 + the AP path) */
                NewTcr &= ~((1ULL << 36) |   /* AS */
                            (1ULL << 37) |   /* TBI0 */
                            (1ULL << 38) |   /* TBI1 */
                            (1ULL << 39) |   /* HA */
                            (1ULL << 40));   /* HD */

                /* Feature policy was selected before this geometry fixup. */
                if (Arm64CpuFeatures.HaEnabled)
                    NewTcr |= (1ULL << 39);

                ARM64_DSB(ISH);
                ARM64_WRITE_SYSREG(TCR_EL1, NewTcr);
                ARM64_ISB();
                ARM64_TLBI_ALL(VMALLE1IS);
                ARM64_DSB(ISH);
                ARM64_ISB();
            }
        }

        /*
         * Force TCR_EL1.A1=1 (TTBR1 defines the current ASID) on the BSP,
         * independent of the geometry fixup above, which only runs when
         * firmware leaves the wrong VA/PA sizes. Otherwise the BSP keeps
         * firmware's arbitrary A1 while every AP sets A1=1 (secondary path
         * below), so MmSelfMap's A1 check passes or fails depending on which
         * CPU it ran on. Generation-tagged switching uses the ASID from
         * TTBR1, so keeping A1 set on every CPU is part of the address-space
         * contract and matches Windows ARM64.
         */
        {
            ULONG64 CurrentTcr, FixedTcr;

            CurrentTcr = ARM64_READ_SYSREG(TCR_EL1);
            FixedTcr = CurrentTcr | (1ULL << 22);
            if (Arm64CpuFeatures.AsidBits == 16)
                FixedTcr |= (1ULL << 36);
            else
                FixedTcr &= ~(1ULL << 36);
            if (FixedTcr != CurrentTcr)
            {
                ARM64_DSB(ISH);
                ARM64_WRITE_SYSREG(TCR_EL1, FixedTcr);
                ARM64_ISB();
                ARM64_TLBI_ALL(VMALLE1IS);
                ARM64_DSB(ISH);
                ARM64_ISB();
            }
            if ((LoaderBlock && LoaderBlock->LoadOptions && strstr(LoaderBlock->LoadOptions, "KVASHADOW")) ||
                KiArm64CpuNeedsKvaShadow())
            {
                KiArm64KvaShadow = TRUE;
                MiArm64ForceKernelNonGlobal();
            }
            KiArm64InitializeAsidSpace(Arm64CpuFeatures.AsidBits);
        }

        KxUnexpectedInterrupt.DispatchAddress = KiUnexpectedInterrupt;
        RtlZeroMemory(&KxUnexpectedInterrupt.DispatchCode,
                      sizeof(KxUnexpectedInterrupt.DispatchCode));

        KiDmaIoCoherency = 0;

        KeProcessorArchitecture = 12; /* PROCESSOR_ARCHITECTURE_ARM64 */
        KeFeatureBits = 0;
        KeProcessorLevel = 0;
        KeProcessorRevision = 0;

        /* ARM64 uses 16-byte SLIST headers and 128-bit CAS */
        RtlpUse16ByteSLists = TRUE;
        MmWriteableSharedUserData->ProcessorFeatures[PF_COMPARE_EXCHANGE128] = TRUE;
        MmWriteableSharedUserData->NXSupportPolicy = NX_SUPPORT_POLICY_OPTIN;

        /* Publish the architectural instruction features exposed by NT. */
        MmWriteableSharedUserData->ProcessorFeatures[PF_ARM_VFP_32_REGISTERS_AVAILABLE] =
            Arm64CpuFeatures.FpSupported;
        MmWriteableSharedUserData->ProcessorFeatures[PF_ARM_NEON_INSTRUCTIONS_AVAILABLE] =
            Arm64CpuFeatures.NeonSupported;
        MmWriteableSharedUserData->ProcessorFeatures[PF_ARM_DIVIDE_INSTRUCTION_AVAILABLE] = TRUE;
        MmWriteableSharedUserData->ProcessorFeatures[PF_ARM_64BIT_LOADSTORE_ATOMIC] = TRUE;
        MmWriteableSharedUserData->ProcessorFeatures[PF_ARM_FMAC_INSTRUCTIONS_AVAILABLE] =
            Arm64CpuFeatures.FpSupported;
        MmWriteableSharedUserData->ProcessorFeatures[PF_ARM_V8_INSTRUCTIONS_AVAILABLE] = TRUE;
        MmWriteableSharedUserData->ProcessorFeatures[PF_ARM_V8_CRYPTO_INSTRUCTIONS_AVAILABLE] =
            ((Arm64CpuFeatures.AesSupported != 0) &&
             (Arm64CpuFeatures.Sha1Supported != 0) &&
             (Arm64CpuFeatures.Sha2Supported != 0));
        MmWriteableSharedUserData->ProcessorFeatures[PF_ARM_V8_CRC32_INSTRUCTIONS_AVAILABLE] =
            (Arm64CpuFeatures.Crc32Supported != 0);
        MmWriteableSharedUserData->ProcessorFeatures[PF_ARM_V81_ATOMIC_INSTRUCTIONS_AVAILABLE] =
            (Arm64CpuFeatures.AtomicSupported >= KI_ARM64_ID_AA64ISAR0_ATOMIC_LSE);
        MmWriteableSharedUserData->ProcessorFeatures[PF_ARM_V82_DP_INSTRUCTIONS_AVAILABLE] =
            (Arm64CpuFeatures.DotProdSupported != 0);
        MmWriteableSharedUserData->ProcessorFeatures[PF_ARM_V83_JSCVT_INSTRUCTIONS_AVAILABLE] =
            (Arm64CpuFeatures.JscvtSupported != 0);
        MmWriteableSharedUserData->ProcessorFeatures[PF_ARM_V83_LRCPC_INSTRUCTIONS_AVAILABLE] =
            (Arm64CpuFeatures.LrcpcSupported != 0);
        MmWriteableSharedUserData->ProcessorFeatures[PF_ARM_LSE2_AVAILABLE] =
            (Arm64CpuFeatures.Lse2Supported != 0);
        MmWriteableSharedUserData->ProcessorFeatures[PF_COMPARE_EXCHANGE_DOUBLE] = TRUE;
        MmWriteableSharedUserData->ProcessorFeatures[PF_NX_ENABLED] = TRUE;
        MmWriteableSharedUserData->ProcessorFeatures[PF_FASTFAIL_AVAILABLE] = TRUE;

        /* x86 code run by the emulator reads its instruction set from the shared page, as on Windows 11 */
        MmWriteableSharedUserData->ProcessorFeatures[PF_MMX_INSTRUCTIONS_AVAILABLE] = TRUE;
        MmWriteableSharedUserData->ProcessorFeatures[PF_XMMI_INSTRUCTIONS_AVAILABLE] = TRUE;
        MmWriteableSharedUserData->ProcessorFeatures[PF_RDTSC_INSTRUCTION_AVAILABLE] = TRUE;
        MmWriteableSharedUserData->ProcessorFeatures[PF_XMMI64_INSTRUCTIONS_AVAILABLE] = TRUE;
        MmWriteableSharedUserData->ProcessorFeatures[PF_SSE3_INSTRUCTIONS_AVAILABLE] = TRUE;
        MmWriteableSharedUserData->ProcessorFeatures[PF_RDTSCP_INSTRUCTION_AVAILABLE] = TRUE;
        MmWriteableSharedUserData->ProcessorFeatures[PF_SSSE3_INSTRUCTIONS_AVAILABLE] = TRUE;
        MmWriteableSharedUserData->ProcessorFeatures[PF_SSE4_1_INSTRUCTIONS_AVAILABLE] = TRUE;
        MmWriteableSharedUserData->ProcessorFeatures[PF_SSE4_2_INSTRUCTIONS_AVAILABLE] = TRUE;
        /* TODO: report PF_ARM_SVE_* and PF_ARM_SME_* once CPACR_EL1.ZEN/SMEN state is enabled and switched per thread */

        /* Report firmware virtualization support when EL2 is implemented */
        if (Arm64CpuFeatures.El2Implemented)
        {
            MmWriteableSharedUserData->ProcessorFeatures[PF_VIRT_FIRMWARE_ENABLED] = TRUE;
        }

        KeLowerIrql(APC_LEVEL);

        /* Initialize the kernel VA layout (needs IRQL <= APC_LEVEL because
         * the random number generator lives in pageable code) */
        MiInitializeKernelVaLayout(LoaderBlock);

        KiInitSystem();

#if DBG
        /* Print CPU features banner using KD (parity with amd64) */
        KiReportCpuFeatures(Prcb);
#endif

        KeInitializeProcess(InitProcess,
                            0,
                            NULL,
                            DirectoryTableBase,
                            FALSE);
        InitProcess->QuantumReset = MAXCHAR;
    }
    else
    {
        ULONGLONG UserRoot;
        ULONGLONG KernelRoot;

        /* The HAL trampoline enters with an identity-map TTBR0 and may copy a
           tagged BSP TTBR1. Install the idle process roots under ASID 0 before
           this CPU can enter the scheduler; same-process switches can then be
           a true no-op. */
        ASSERT(KPROCESS_DTB0(InitProcess) != 0);
        UserRoot = KPROCESS_DTB0(InitProcess) & ARM64_PTE_ADDR_MASK;
        KernelRoot = KiArm64KernelTtbrBase(KPROCESS_DTB0(InitProcess));
        KiArm64WriteUserTtbr(UserRoot, KernelRoot, 0, TRUE);
    }
    /* quiet */
    ASSERT(Prcb->Number == (UCHAR)Number);
    KiInitializeStartupThread(Prcb,
                              InitThread,
                              InitProcess,
                              IdleStack,
                              KiArm64SystemStartupWrapper,
                              KiArm64IdleStartRoutine);

    if ((IdleStack == KiArm64P0BootStack) && (KiArm64P0BootStackLimit != NULL))
    {
        PKSTACK_CONTROL StackControl = (PKSTACK_CONTROL)InitThread->InitialStack;

        /* KiInitializeContextThread reserved the persistent VFP image here. */
        InitThread->StackBase = KiArm64P0BootStack;
        InitThread->StackLimit = (ULONG_PTR)KiArm64P0BootStackLimit;
        StackControl->StackBase = (ULONG_PTR)KiArm64P0BootStack;
        StackControl->ActualLimit = (ULONG_PTR)KiArm64P0BootStackLimit;
    }
    /* quiet */

    Prcb->CurrentThread = InitThread;
    Prcb->NextThread = NULL;
    Prcb->IdleThread = InitThread;
    KeArm64CurrentThread = InitThread;
    /* quiet */

    /* Clear SP_EL0 to a known value so we can detect if it's being used */
    ARM64_WRITE_SYSREG(SP_EL0, (UINT64)0xDEAD0000DEAD0000ULL);
    ARM64_ISB();

    ExpInitializeExecutive(Number, LoaderBlock);

    /*
     * ARM64 parity with amd64: Do NOT invoke Phase1Initialization directly
     * from the Idle thread. PsInitSystem (phase 0) creates a dedicated
     * system thread to run Phase1Initialization. The scheduler will pick it
     * up after we drop Idle's priority below normal.
     */
    if (Number == 0)
    {
        KiTimeIncrementReciprocal =
            KiComputeReciprocal(KeMaximumIncrement,
                                &KiTimeIncrementShiftCount);

        Prcb->MaximumDpcQueueDepth = KiMaximumDpcQueueDepth;
        Prcb->MinimumDpcRate = KiMinimumDpcRate;
        Prcb->AdjustDpcThreshold = KiAdjustDpcThreshold;
    }

    /*
     * ExpInitializeExecutive may run the first system thread before returning
     * here. Re-read the boot idle thread from the current PRCB instead of using
     * the original argument state after that scheduler handoff.
     */
    Prcb = KeGetCurrentPrcb();
    Thread = (Prcb != NULL) ? Prcb->IdleThread : NULL;
    if ((Thread == NULL) && (Prcb != NULL))
    {
        Thread = Prcb->CurrentThread;
    }
    if (Thread == NULL)
    {
        Thread = KeArm64CurrentThread;
    }
    if (Thread == NULL)
    {
        Thread = InitThread;
    }

    KiYieldStartupProcessor(Prcb, Thread);

    if (Number != 0)
    {
        _disable();
        KeStartArm64ProcessorTimer();
        InterlockedOr64((PLONG64)&KeActiveProcessors.Bitmap[0], (LONG64)((KAFFINITY)1 << Number));
        KiSetProcessorCount((ULONG)InterlockedIncrement((PLONG)&KiArm64OnlineProcessorCount));
    }

    KfRaiseIrql(HIGH_LEVEL);
    LoaderBlock->Prcb = 0;

    Thread = KeGetCurrentThread();
    if (Thread != NULL)
    {
        Thread->WaitIrql = DISPATCH_LEVEL;
    }
    KiIdleLoop();
}

static
ULONG64
KiArm64MeasureCpuClockHz(_In_ ULONG64 CounterFrequency)
{
    ULONG64 Dfr0, Pmcr, StartTicks, NowTicks, StartCycles, EndCycles;
    ULONG64 WindowTicks, Cycles, Ticks, PmuVer;

    Dfr0 = ARM64_READ_SYSREG(ID_AA64DFR0_EL1);
    PmuVer = (Dfr0 >> 8) & 0xF;
    if (PmuVer == 0 || PmuVer == 0xF)
    {
        return 0;
    }

    Pmcr = ARM64_READ_SYSREG(PMCR_EL0);
    ARM64_WRITE_SYSREG(PMCCFILTR_EL0, 0ULL);
    ARM64_WRITE_SYSREG(PMCNTENSET_EL0, 1ULL << 31);
    Pmcr = (Pmcr | 0x45ULL) & ~0x8ULL;
    ARM64_WRITE_SYSREG(PMCR_EL0, Pmcr);
    ARM64_ISB();

    WindowTicks = (CounterFrequency + 499ULL) / 500ULL;
    StartTicks = ARM64_READ_SYSREG(CNTVCT_EL0);
    StartCycles = ARM64_READ_SYSREG(PMCCNTR_EL0);
    do
    {
        NowTicks = ARM64_READ_SYSREG(CNTVCT_EL0);
    } while ((NowTicks - StartTicks) < WindowTicks);
    ARM64_ISB();
    EndCycles = ARM64_READ_SYSREG(PMCCNTR_EL0);

    Cycles = EndCycles - StartCycles;
    Ticks = NowTicks - StartTicks;
    if (Cycles == 0 || Ticks == 0)
    {
        return 0;
    }

    return (Cycles * CounterFrequency) / Ticks;
}

ULONG64 KiArm64CpuClockHz[MAXIMUM_PROCESSORS];
DECLSPEC_ALIGN(PAGE_SIZE) static ULONG64 KiArm64EmptyUserRoot[PAGE_SIZE / sizeof(ULONG64)];
ULONGLONG KiArm64EmptyUserRootPhysical;

VOID
NTAPI
KiArm64SaveProcessorClock(_In_ ULONG ProcessorNumber)
{
    ULONG64 CounterFrequency = 0;
    ULONG64 CpuClock;

    if (ProcessorNumber >= MAXIMUM_PROCESSORS)
    {
        return;
    }

    CounterFrequency = ARM64_READ_SYSREG(CNTFRQ_EL0);
    if (CounterFrequency == 0)
    {
        CounterFrequency = 62500000ULL;
    }

    CpuClock = KiArm64MeasureCpuClockHz(CounterFrequency);
    if (CpuClock >= 10000000ULL)
    {
        KiArm64CpuClockHz[ProcessorNumber] = CpuClock;
        if (KiProcessorBlock[ProcessorNumber] != NULL)
        {
            KiProcessorBlock[ProcessorNumber]->MHz =
                (ULONG)((CpuClock + 500000ULL) / 1000000ULL);
        }
        DPRINT("[arm64] CPU%u clock %u MHz\n",
                ProcessorNumber,
                (ULONG)((CpuClock + 500000ULL) / 1000000ULL));
    }
}

/* Zero where the processor has no cycle counter */
ULONG64
NTAPI
KiArm64QueryProcessorCycles(VOID)
{
    if (KiArm64CpuClockHz[KeGetCurrentProcessorNumber()] == 0)
        return 0;

    ARM64_ISB();
    return ARM64_READ_SYSREG(PMCCNTR_EL0);
}

ULONG64 KiArm64IdleCounterTicks[MAXIMUM_PROCESSORS];

static struct
{
    ULONG64 Cycles;
    ULONG64 Ref;
    ULONG64 Idle;
    ULONG Mhz;
} KiArm64ClockSample[MAXIMUM_PROCESSORS];

ULONG
NTAPI
KiArm64QueryEffectiveClockMHz(_In_ ULONG ProcessorNumber)
{
    ULONG64 Cycles, Ref, Idle, CounterFrequency;
    ULONG64 DeltaCycles, DeltaRef, DeltaIdle, BusyRef, EffectiveHz;
    ULONG MaxMhz, Mhz;

    if ((ProcessorNumber >= MAXIMUM_PROCESSORS) ||
        (KiProcessorBlock[ProcessorNumber] == NULL))
    {
        return 0;
    }

    MaxMhz = KiProcessorBlock[ProcessorNumber]->MHz;
    if (KiArm64CpuClockHz[ProcessorNumber] == 0)
    {
        return MaxMhz;
    }

    CounterFrequency = ARM64_READ_SYSREG(CNTFRQ_EL0);
    if (CounterFrequency == 0)
    {
        return MaxMhz;
    }

    ARM64_ISB();
    Cycles = ARM64_READ_SYSREG(PMCCNTR_EL0);
    Ref = ARM64_READ_SYSREG(CNTVCT_EL0);
    Idle = KiArm64IdleCounterTicks[ProcessorNumber];

    DeltaCycles = Cycles - KiArm64ClockSample[ProcessorNumber].Cycles;
    DeltaRef = Ref - KiArm64ClockSample[ProcessorNumber].Ref;
    DeltaIdle = Idle - KiArm64ClockSample[ProcessorNumber].Idle;

    if (DeltaRef < (CounterFrequency / 50))
    {
        Mhz = KiArm64ClockSample[ProcessorNumber].Mhz;
        return Mhz ? Mhz : MaxMhz;
    }

    KiArm64ClockSample[ProcessorNumber].Cycles = Cycles;
    KiArm64ClockSample[ProcessorNumber].Ref = Ref;
    KiArm64ClockSample[ProcessorNumber].Idle = Idle;

    BusyRef = (DeltaIdle < DeltaRef) ? (DeltaRef - DeltaIdle) : 0;
    if ((BusyRef < (CounterFrequency / 1000)) || (DeltaCycles == 0))
    {
        Mhz = KiArm64ClockSample[ProcessorNumber].Mhz;
        if (Mhz == 0)
        {
            Mhz = MaxMhz;
        }
    }
    else
    {
        EffectiveHz = (DeltaCycles * CounterFrequency) / BusyRef;
        Mhz = (ULONG)((EffectiveHz + 500000ULL) / 1000000ULL);
        if (Mhz > MaxMhz)
        {
            Mhz = MaxMhz;
        }
    }

    KiArm64ClockSample[ProcessorNumber].Mhz = Mhz;
    return Mhz;
}

VOID
NTAPI
KiInitializePcr(_In_ ULONG ProcessorNumber,
                _Inout_ PKIPCR Pcr,
                _Inout_ PKTHREAD IdleThread,
                _In_ BOOLEAN SetCurrentPcr,
                _In_opt_ PVOID PanicStack,
                _In_opt_ PVOID InterruptStack,
                _In_opt_ PVOID DpcStack)
{
    ULONG CacheCount = 0;
    PARM64_LOADER_BLOCK Arm64Block;
    PCACHE_DESCRIPTOR Cache;
    PKIPCR EntryPcr;

    EntryPcr = KeGetPcr();
    RtlZeroMemory(Pcr, sizeof(*Pcr));

    Pcr->Self = (struct _KPCR *)Pcr;
    Pcr->CurrentPrcb = &Pcr->Prcb;
    Pcr->Prcb.Context = &Pcr->Prcb.ProcessorState.ContextFrame;
    Pcr->LockArray = Pcr->Prcb.LockQueue;
    Pcr->CurrentIrql = PASSIVE_LEVEL;
    Pcr->Prcb.CurrentThread = IdleThread;
    Pcr->Prcb.IdleThread = IdleThread;
    Pcr->Prcb.NextThread = NULL;
    Pcr->Prcb.PanicStackBase = (ULONG_PTR)PanicStack;
    Pcr->Prcb.IsrStack = InterruptStack;
    Pcr->Prcb.DpcStack = DpcStack;
    if (KeLoaderBlock != NULL)
    {
        Pcr->Prcb.SpBase = (PVOID)KeLoaderBlock->KernelStack;
    }

    if (SetCurrentPcr)
    {
        KiArm64InterruptStack = InterruptStack;
    }

    if (SetCurrentPcr)
    {
        /*
         * ARM64 CRITICAL: initialize TPIDR_EL1 before any code that may call
         * KeGetPcr(). This path is only valid when we are bringing up the
         * currently running CPU.
         */
        ARM64_WRITE_SYSREG(TPIDR_EL1, Pcr);
        ARM64_WRITE_SYSREG(TPIDRRO_EL0, (ULONG64)ProcessorNumber);
#if defined(_MSC_VER) && !defined(__clang__)
        KiArm64SetPcrRegister(Pcr);
#else
        __asm__ __volatile__("mov x18, %0" : : "r"(Pcr) : "memory");
#endif
        ARM64_ISB();

        /*
         * Set global early-boot current CPU state.
         *
         * SMP CRITICAL: These globals are only valid for the BSP (CPU 0).
         * APs must NOT overwrite them - doing so corrupts the BSP's IRQL
         * tracking, breaking spinlocks and pool operations on the BSP.
         * APs rely on TPIDR_EL1 → PCR for per-CPU state.
         */
        if (ProcessorNumber == 0)
        {
            KeArm64CurrentPcr = Pcr;
            KeArm64CurrentIrql = PASSIVE_LEVEL;
            KeArm64DpcRoutineActive = FALSE;
            KeArm64CurrentThread = IdleThread;
        }
        ARM64_DMB(ISH);
    }
    else
    {
        /* Offline AP setup must not switch the currently executing CPU context. */
        ASSERT(KeGetPcr() == EntryPcr);
    }

    Pcr->Self = (struct _KPCR *)Pcr;
    Pcr->CurrentPrcb = &Pcr->Prcb;
    Pcr->Prcb.Context = &Pcr->Prcb.ProcessorState.ContextFrame;
    Pcr->LockArray = Pcr->Prcb.LockQueue;
    Pcr->CurrentIrql = PASSIVE_LEVEL;

    Pcr->MajorVersion = PCR_MAJOR_VERSION;
    Pcr->MinorVersion = PCR_MINOR_VERSION;

    Pcr->Prcb.MajorVersion = PRCB_MAJOR_VERSION;
    Pcr->Prcb.MinorVersion = PRCB_MINOR_VERSION;
    Pcr->Prcb.BuildType = 0;
#ifndef CONFIG_SMP
    Pcr->Prcb.BuildType |= PRCB_BUILD_UNIPROCESSOR;
#endif
#if DBG
    Pcr->Prcb.BuildType |= PRCB_BUILD_DEBUG;
#endif

    Pcr->Prcb.Number = (UCHAR)ProcessorNumber;
    Pcr->Prcb.Group = 0;
    Pcr->Prcb.GroupIndex = (UCHAR)ProcessorNumber;
    Pcr->Prcb.SetMember = 1ULL << ProcessorNumber;
    Pcr->Prcb.MultiThreadProcessorSet = Pcr->Prcb.SetMember;
    Pcr->Prcb.MultiThreadSetMaster = &Pcr->Prcb;
    Pcr->Prcb.CoresPerPhysicalProcessor = 1;
    Pcr->Prcb.LogicalProcessorsPerCore = 1;
    KiArm64InitializeProcessorNumaTopology(ProcessorNumber, &Pcr->Prcb, KeLoaderBlock);

    Pcr->Prcb.SchedulerSubNode = &KiNode0SubNode;
    KiNode0SubNode.ParentNodeNumber = 0;
    KiNode0SubNode.SubNodeNumber = 0;
    KiNode0SubNode.Affinity |= Pcr->Prcb.SetMember;
    KiNode0SubNode.SiblingMask |= Pcr->Prcb.SetMember;
    KiNode0SubNode.NonParkedSet |= Pcr->Prcb.SetMember;
    if (ProcessorNumber > KiNode0SubNode.Highest)
        KiNode0SubNode.Highest = ProcessorNumber;

    Pcr->Prcb.CurrentThread = IdleThread;
    Pcr->Prcb.IdleThread = IdleThread;
    Pcr->Prcb.NextThread = NULL;

    KiProcessorBlock[ProcessorNumber] = Pcr->CurrentPrcb;

    Pcr->StallScaleFactor = 50;
    Pcr->SecondLevelCacheSize = 0;
    Pcr->SecondLevelCacheAssociativity = 0;

    {
        ULONG64 CounterFrequency = KiArm64GetCounterFrequency();

        Pcr->Prcb.CycleCounterFrequency = CounterFrequency;
    }

    {
        ULONG64 CntKctl;

        /* Allow EL0 (user mode) to read CNTPCT/CNTVCT and CNTFRQ, as Windows does */
        CntKctl = ARM64_READ_SYSREG(CNTKCTL_EL1);
        CntKctl |= 0x3; /* EL0PCTEN | EL0VCTEN */
        ARM64_WRITE_SYSREG(CNTKCTL_EL1, CntKctl);
        ARM64_ISB();
    }

    Arm64Block = (KeLoaderBlock != NULL) ? &KeLoaderBlock->u.Arm64 : NULL;

    if (Arm64Block != NULL)
    {
        if (Arm64Block->SecondLevelDcacheSize != 0)
        {
            Pcr->SecondLevelCacheSize = Arm64Block->SecondLevelDcacheSize;
        }

        Cache = &Pcr->Prcb.Cache[Arm64CacheL1D];
        if (Arm64Block->FirstLevelDcacheSize != 0)
        {
            KiArm64InitCacheDescriptor(Cache,
                                       1,
                                       CacheData,
                                       Arm64Block->FirstLevelDcacheSize,
                                       Arm64Block->FirstLevelDcacheFillSize);
            CacheCount++;
        }

        Cache = &Pcr->Prcb.Cache[Arm64CacheL2D];
        if (Arm64Block->SecondLevelDcacheSize != 0)
        {
            KiArm64InitCacheDescriptor(Cache,
                                       2,
                                       CacheData,
                                       Arm64Block->SecondLevelDcacheSize,
                                       Arm64Block->SecondLevelDcacheFillSize);
            CacheCount++;
        }

        Cache = &Pcr->Prcb.Cache[Arm64CacheL1I];
        if (Arm64Block->FirstLevelIcacheSize != 0)
        {
            KiArm64InitCacheDescriptor(Cache,
                                       1,
                                       CacheInstruction,
                                       Arm64Block->FirstLevelIcacheSize,
                                       Arm64Block->FirstLevelIcacheFillSize);
            CacheCount++;
        }

        Cache = &Pcr->Prcb.Cache[Arm64CacheL2I];
        if (Arm64Block->SecondLevelIcacheSize != 0)
        {
            KiArm64InitCacheDescriptor(Cache,
                                       2,
                                       CacheInstruction,
                                       Arm64Block->SecondLevelIcacheSize,
                                       Arm64Block->SecondLevelIcacheFillSize);
            CacheCount++;
        }

        Cache = &Pcr->Prcb.Cache[Arm64CacheUnified];
        if (Arm64Block->SecondLevelDcacheSize != 0)
        {
            KiArm64InitCacheDescriptor(Cache,
                                       2,
                                       CacheUnified,
                                       Arm64Block->SecondLevelDcacheSize,
                                       Arm64Block->SecondLevelDcacheFillSize);
            CacheCount++;
        }
        else if (Arm64Block->FirstLevelDcacheSize != 0)
        {
            KiArm64InitCacheDescriptor(Cache,
                                       1,
                                       CacheUnified,
                                       Arm64Block->FirstLevelDcacheSize,
                                       Arm64Block->FirstLevelDcacheFillSize);
            CacheCount++;
        }
    }
    Pcr->Prcb.CacheCount = (UCHAR)CacheCount;
}

CODE_SEG("INIT")
VOID
KiInitializeMachineType(VOID)
{
    ULONGLONG Midr = 0;
    PARM64_LOADER_BLOCK Arm64Info;

    Arm64Info = (KeLoaderBlock != NULL) ? &KeLoaderBlock->u.Arm64 : NULL;

    Midr = ARM64_READ_SYSREG(MIDR_EL1);

    KeNumberTbEntries = 64;
    KeNumberProcessIds = 256;

    KeProcessorLevel = (USHORT)((Midr >> 4) & 0x0FFFU);
    KeProcessorRevision = (USHORT)(Midr & 0x0FU);

    if (Arm64Info != NULL)
    {
        DbgPrintEx(DPFLTR_DEFAULT_ID,
                   DPFLTR_TRACE_LEVEL,
                   "[arm64] cache L1D=%lu L1I=%lu L2D=%lu L2I=%lu\n",
                   Arm64Info->FirstLevelDcacheSize,
                   Arm64Info->FirstLevelIcacheSize,
                   Arm64Info->SecondLevelDcacheSize,
                   Arm64Info->SecondLevelIcacheSize);
    }
}

DECLSPEC_NORETURN
VOID
NTAPI
KiInitializeSystem(_Inout_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    PKIPCR Pcr;
    PKPROCESS InitialProcess;
    PKTHREAD InitialThread;
    PARM64_LOADER_BLOCK Arm64Block;
    KAFFINITY ProcessorMask;
    ULONG ProcessorNumber;

    BOOLEAN IsBsp;
    BOOLEAN QpcBypassSafe;
    ULONG64 QpcFrequency;


    if (LoaderBlock == NULL)
    {
        KeBugCheckEx(PHASE0_INITIALIZATION_FAILED, 'A64K', ('L' << 16 | 'D' << 8 | 'R'), 0, 0);
    }

    /*
     * Detect BSP vs AP: the BSP calls this first (KeNumberProcessors == 0).
     * APs call this after KeStartAllProcessors has incremented the count.
     */
    IsBsp = (KeNumberProcessors == 0);

    if (IsBsp)
    {
        /*
         * BSP path: set up bootstrap PCR and convert FreeLdr physical
         * addresses to KSEG0 virtual addresses.
         */
        KiArm64PrepareBootPcr(LoaderBlock);
    }
    else
    {
        /*
         * AP path: do NOT overwrite BSP globals (KeArm64CurrentPcr, etc.)
         * and do NOT call KiArm64PrepareBootPcr. The AP's PCR is pre-allocated
         * by KeStartAllProcessors and passed via Arm64Block->PcrPage.
         * Addresses are already in kernel VA space - no KSEG0 conversion needed.
         */
    }

    KeLoaderBlock = LoaderBlock;
    Arm64Block = &LoaderBlock->u.Arm64;

    if (IsBsp)
    {
        /*
         * BSP only: FreeLdr passes physical addresses that need KSEG0 conversion.
         * AP addresses are already kernel VAs set by KeStartAllProcessors.
         */
#define ARM64_LDR_TO_VIRT(Value) \
    (((ULONG_PTR)(Value) < (ULONG_PTR)KSEG0_BASE) ? \
        ((ULONG_PTR)(Value) + (ULONG_PTR)KSEG0_BASE) : \
        (ULONG_PTR)(Value))

        LoaderBlock->Thread = ARM64_LDR_TO_VIRT(LoaderBlock->Thread);
        LoaderBlock->Process = (ULONG_PTR)&KiInitialProcess.Pcb;
        if (LoaderBlock->KernelStack != 0)
        {
            LoaderBlock->KernelStack = ARM64_LDR_TO_VIRT(LoaderBlock->KernelStack);
        }
        Arm64Block->PcrPage = ARM64_LDR_TO_VIRT(Arm64Block->PcrPage);
        Arm64Block->PanicStack = ARM64_LDR_TO_VIRT(Arm64Block->PanicStack);
        Arm64Block->InterruptStack = ARM64_LDR_TO_VIRT(Arm64Block->InterruptStack);
        Arm64Block->DpcStack = ARM64_LDR_TO_VIRT(Arm64Block->DpcStack);

#undef ARM64_LDR_TO_VIRT
    }

    InitialThread = (PKTHREAD)(ULONG_PTR)LoaderBlock->Thread;
    InitialProcess = (PKPROCESS)(ULONG_PTR)LoaderBlock->Process;

    if (IsBsp && InitialThread != NULL)
    {
        /* BSP only: Convert stack addresses from FreeLdr physical to KSEG0 */
        if ((ULONG_PTR)InitialThread->InitialStack < (ULONG_PTR)KSEG0_BASE)
        {
            InitialThread->InitialStack = (PVOID)((ULONG_PTR)InitialThread->InitialStack +
                                                  (ULONG_PTR)KSEG0_BASE);
        }

        if (InitialThread->StackLimit < (ULONG_PTR)KSEG0_BASE)
        {
            InitialThread->StackLimit += (ULONG_PTR)KSEG0_BASE;
        }

        if ((ULONG_PTR)InitialThread->KernelStack < (ULONG_PTR)KSEG0_BASE)
        {
            InitialThread->KernelStack = (PVOID)((ULONG_PTR)InitialThread->KernelStack +
                                                 (ULONG_PTR)KSEG0_BASE);
        }
    }

    if (InitialThread != NULL)
    {
        InitializeListHead(&InitialThread->ApcState.ApcListHead[KernelMode]);
    }

    ProcessorNumber = (ULONG)(UCHAR)KeNumberProcessors;

    Pcr = (Arm64Block->PcrPage != 0) ?
          (PKIPCR)(ULONG_PTR)Arm64Block->PcrPage :
          KeArm64CurrentPcr;

    if (Pcr != NULL)
    {
        KiInitializePcr(ProcessorNumber,
                        Pcr,
                        InitialThread,
                        TRUE,
                        (PVOID)(ULONG_PTR)Arm64Block->PanicStack,
                        (PVOID)(ULONG_PTR)Arm64Block->InterruptStack,
                        (PVOID)(ULONG_PTR)Arm64Block->DpcStack);

        if (LoaderBlock->KernelStack != 0)
        {
            Pcr->Prcb.SpBase = (PVOID)LoaderBlock->KernelStack;
        }
    }

    ExInitPoolLookasidePointers();

    if (ProcessorNumber == 0)
    {
        KeFlushTb();
        HalSweepIcache();
        HalSweepDcache();

        if ((InitialThread != NULL) && (InitialProcess != NULL))
        {
            InitialThread->ApcState.Process = InitialProcess;
        }
    }

    HalInitializeProcessor(ProcessorNumber, KeLoaderBlock);
    KiInitializeDebugMonitors();
    /* Skip DbgPrintEx for now, KD not yet initialized */

    QpcBypassSafe = KiArm64EnableUserPerformanceCounter(&QpcFrequency);
    if (ProcessorNumber == 0)
    {
        *(volatile USHORT *)&MmWriteableSharedUserData->QpcData = 0;
        MmWriteableSharedUserData->QpcFrequency = QpcFrequency;
        MmWriteableSharedUserData->QpcBias = 0;
        ARM64_DMB(ISHST);
        if (QpcBypassSafe)
            *(volatile USHORT *)&MmWriteableSharedUserData->QpcData = KI_ARM64_QPC_BYPASS_CONFIGURATION;
    }
    else if (!QpcBypassSafe ||
             (QpcFrequency != MmWriteableSharedUserData->QpcFrequency))
    {
        *(volatile USHORT *)&MmWriteableSharedUserData->QpcData = 0;
        ARM64_DMB(ISHST);
    }

    /*
     * Configure per-CPU architectural policy after reading the hardware ID
     * registers. FP/NEON is enabled and eagerly preserved. SVE and SME remain
     * trapped because Windows exposes no kernel/driver ABI for their state.
     */
    KiArm64ApplySctlrPolicy();

    if (ProcessorNumber == 0)
    {
        ULONG64 Cpacr;
        ULONG64 EmptyRootPar;

        /* Read and publish the BSP hardware capability policy once. */
        Arm64CpuFeatures = KiArm64ReadCpuFeatures();

        ASSERT(((ULONG_PTR)KiArm64EmptyUserRoot & (PAGE_SIZE - 1)) == 0);
        RtlZeroMemory(KiArm64EmptyUserRoot, sizeof(KiArm64EmptyUserRoot));
        ARM64_DSB(ISHST);
        ARM64_AT(S1E1R, (ULONG_PTR)KiArm64EmptyUserRoot);
        ARM64_ISB();
        EmptyRootPar = ARM64_READ_SYSREG(PAR_EL1);
        ASSERT((EmptyRootPar & 1) == 0);
        if ((EmptyRootPar & 1) == 0)
            KiArm64EmptyUserRootPhysical = EmptyRootPar & KI_ARM64_TTBR_ADDR_MASK;

        /*
         * PAN (Privileged Access Never):
         *
         * ReactOS currently performs a number of kernel-mode accesses to user
         * virtual addresses (e.g. ProbeForWrite) without explicit uaccess guards.
         * If PAN is enabled, these accesses will repeatedly fault with a
         * permission fault (DFSC=0xB) and can wedge early boot.
         *
         * Disable PAN globally for now when the CPU advertises the feature.
         * Follow-up work should implement proper uaccess enable/disable around
         * all user-pointer dereferences (Windows 10/11 behavior).
         */
        if (Arm64CpuFeatures.PanSupported)
        {
            ULONG64 PanVal = 0;
            ULONG64 Sctlr;

            /*
             * LLVM's assembler rejects the architectural "msr pan, #imm"
             * syntax when building for -march=armv8-a. Use the encoded sysreg
             * form for PSTATE.PAN instead (op0=3, op1=0, CRn=4, CRm=2, op2=3).
             */
            ARM64_WRITE_SYSREG(S3_0_C4_C2_3, PanVal);

            /*
             * CRITICAL: Set SCTLR_EL1.SPAN (bit 23) to prevent the CPU from
             * automatically re-enabling PAN on every exception entry.  Without
             * this, the PSTATE.PAN clear above is immediately undone by the
             * first interrupt or syscall, and all kernel-mode accesses to user
             * memory (ProbeForWrite, memmove in APC delivery, etc.) fault with
             * a PAN permission fault that the fault handler cannot resolve.
             */
            Sctlr = ARM64_READ_SYSREG(SCTLR_EL1);
            Sctlr |= (1ULL << 23);  /* SPAN = 1 */
            ARM64_WRITE_SYSREG(SCTLR_EL1, Sctlr);
            ARM64_ISB();

        }

        /*
         * Match the NT ARM64 policy: use hardware Access Flag updates when
         * FEAT_HAFDBS is present, but keep dirty-state accounting under MM's
         * software control even when the processor implements hardware dirty
         * management.
         */
        {
            BOOLEAN EnableHa = (Arm64CpuFeatures.HafdbsSupported >= 1);
            BOOLEAN EnableHd = FALSE;
            ULONG64 CurrentTcr, NewTcr;

            CurrentTcr = ARM64_READ_SYSREG(TCR_EL1);
            NewTcr = CurrentTcr & ~((1ULL << 39) | (1ULL << 40));
            if (EnableHa)
                NewTcr |= (1ULL << 39);
            if (EnableHd)
                NewTcr |= (1ULL << 40);
            if (NewTcr != CurrentTcr)
            {
                ARM64_DSB(ISH);
                ARM64_WRITE_SYSREG(TCR_EL1, NewTcr);
                ARM64_ISB();
                ARM64_TLBI_ALL(VMALLE1IS);
                ARM64_DSB(ISH);
                ARM64_ISB();
            }
            Arm64CpuFeatures.HaEnabled = EnableHa;
            Arm64CpuFeatures.HdEnabled = EnableHd;
        }

        /* Read current CPACR_EL1 */
        Cpacr = ARM64_READ_SYSREG(CPACR_EL1);

        /* Windows ARM64 keeps base FP/ASIMD enabled and switches it eagerly. */
        Cpacr |= (3ULL << 20); /* FPEN = 11 (no trap on FP) */

        /* SVE stays unavailable until all Z/P/FFR state is preserved. */
        if (Arm64CpuFeatures.SveSupported)
        {
            Cpacr &= ~(3ULL << 16); /* ZEN = 00 (trap SVE) */
        }

        /*
         * SME additionally requires streaming-SVE mode, ZA state and
         * PSTATE.SM/ZA preservation, so it remains unavailable too.
         */
        if (Arm64CpuFeatures.SmeSupported)
        {
            Cpacr &= ~(3ULL << 24); /* SMEN = 00 (trap SME instructions) */
        }

        /* Apply configuration */
        ARM64_WRITE_SYSREG(CPACR_EL1, Cpacr);
        ARM64_ISB();
    }
    else
    {
        /*
         * AP (secondary processor) initialization:
         *
         * Per-CPU system registers (CPACR_EL1, SCTLR_EL1, TCR_EL1, PSTATE.PAN)
         * are NOT shared across CPUs. Each AP starts with reset defaults after
         * PSCI CPU_ON and must be configured independently.
         */
        ARM64_CPU_FEATURES LocalFeatures;
        ULONG64 Cpacr;

        LocalFeatures = KiArm64ReadCpuFeatures();
        KiArm64ValidateProcessorFeatures(ProcessorNumber, LocalFeatures);
        KiArm64InitializeBranchPredictorHardening();
        KiArm64NoteKvaShadowNeed();

        /*
         * Match BSP alignment policy. Ordinary unaligned data accesses are
         * permitted; EL1/EL0 SP alignment checking remains enabled. BTI
         * enforcement is disabled because loaded images do not carry BTI pads.
         */
        KiArm64ApplySctlrPolicy();

        /*
         * PAN: Disable on this AP (same as BSP).
         * Without this, kernel accesses to user addresses fault with DFSC=0xB.
         */
        if (Arm64CpuFeatures.PanSupported)
        {
            ULONG64 PanVal = 0;
            ULONG64 Sctlr;

            ARM64_WRITE_SYSREG(S3_0_C4_C2_3, PanVal);

            /* SCTLR_EL1.SPAN = 1 to prevent PAN auto-enable on exception entry */
            Sctlr = ARM64_READ_SYSREG(SCTLR_EL1);
            Sctlr |= (1ULL << 23);
            ARM64_WRITE_SYSREG(SCTLR_EL1, Sctlr);
            ARM64_ISB();
        }

        /* Apply the same HA/HD TCR_EL1 bits configured by the BSP. */
        {
            ULONG64 CurrentTcr, NewTcr;

            CurrentTcr = ARM64_READ_SYSREG(TCR_EL1);
            NewTcr = CurrentTcr & ~((1ULL << 39) | (1ULL << 40));
            NewTcr |= (1ULL << 22); /* A1: TTBR1 ASID selector */
            NewTcr &= ~(1ULL << 36);
            if (Arm64CpuFeatures.AsidBits == 16)
                NewTcr |= (1ULL << 36);
            if (Arm64CpuFeatures.HaEnabled)
                NewTcr |= (1ULL << 39);
            if (Arm64CpuFeatures.HdEnabled)
                NewTcr |= (1ULL << 40);
            if (NewTcr != CurrentTcr)
            {
                ARM64_DSB(ISH);
                ARM64_WRITE_SYSREG(TCR_EL1, NewTcr);
                ARM64_ISB();
                ARM64_TLBI_ALL(VMALLE1IS);
                ARM64_DSB(ISH);
                ARM64_ISB();
            }
        }

        /*
         * CPACR_EL1: Configure FP/SVE/SME access on this AP.
         * Without this, FPEN=00 (reset default) causes EC=0x7 (FP trap) on
         * the first FP/SIMD instruction, which triggers recursive trap reentry
         * because the trap handler itself may use compiler-generated SIMD code.
         */
        Cpacr = ARM64_READ_SYSREG(CPACR_EL1);
        Cpacr |= (3ULL << 20); /* FPEN = 11 (no trap on FP) */

        if (Arm64CpuFeatures.SveSupported)
        {
            Cpacr &= ~(3ULL << 16); /* ZEN = 00 (trap SVE) */
        }

        if (Arm64CpuFeatures.SmeSupported)
        {
            Cpacr &= ~(3ULL << 24); /* SMEN = 00 (trap SME) */
        }

        ARM64_WRITE_SYSREG(CPACR_EL1, Cpacr);
        ARM64_ISB();

        DPRINT("CPU %lu: Per-CPU registers configured (CPACR, PAN, HA)\n",
                ProcessorNumber);
    }


    ProcessorMask = (Pcr != NULL) ?
                    Pcr->Prcb.SetMember :
                    ((KAFFINITY)1 << ProcessorNumber);

    if (ProcessorNumber == 0)
    {
        KeActiveProcessors.Bitmap[0] |= ProcessorMask;
        KiSetProcessorCount(KeProcessorCount + 1);
        KiArm64OnlineProcessorCount = 1;
    }

    KfRaiseIrql(HIGH_LEVEL);

    if (ProcessorNumber == 0)
    {
        /* Pre-seed core modules for KD banner parity (mirror amd64 minimal) */
        {
            PLIST_ENTRY Entry;
            PKLDR_DATA_TABLE_ENTRY LdrEntry;
            static KLDR_DATA_TABLE_ENTRY LdrCoreCopy[3];
            ULONG i = 0;

            InitializeListHead(&PsLoadedModuleList);
            for (Entry = LoaderBlock->LoadOrderListHead.Flink, i = 0;
                 Entry != &LoaderBlock->LoadOrderListHead && i < 3;
                 Entry = Entry->Flink, ++i)
            {
                LdrEntry = CONTAINING_RECORD(Entry, KLDR_DATA_TABLE_ENTRY, InLoadOrderLinks);
                LdrCoreCopy[i] = *LdrEntry;
                InsertTailList(&PsLoadedModuleList, &LdrCoreCopy[i].InLoadOrderLinks);
            }
        }

        /* Initialize interrupts (arch/HAL stub), then install final vectors */
        KeInitInterrupts();
        /* Install final exception vectors and configure traps before KD */
        KeInitExceptions();

        /*
         * Initialize debug register counts from ID_AA64DFR0_EL1 before KD init.
         * This must happen before any code path that calls KiSaveProcessorControlState,
         * which occurs during KD symbol loading.
         */
        KiInitializeDebugRegisterCounts();

        KdInitSystem(0, KeLoaderBlock);

        ARM64_DAIFCLR(0x4);

        /* KD is present right after banner; continue */
        if (KdPollBreakIn())
        {
            DbgBreakPointWithStatus(DBG_STATUS_CONTROL_C);
        }
    }

    KfLowerIrql(DISPATCH_LEVEL);
    if (Pcr != NULL)
    {
        Pcr->CurrentIrql = DISPATCH_LEVEL;
    }

    /* Base FP/NEON stays enabled; SVE and SME stay trapped on every CPU. */

    if (Pcr == NULL)
    {
        Pcr = KeArm64CurrentPcr;
    }

    if ((InitialThread != NULL) && (Pcr != NULL))
    {
        KiInitializeKernel((PKPROCESS)(ULONG_PTR)LoaderBlock->Process,
                           InitialThread,
                           (PVOID)(ULONG_PTR)LoaderBlock->KernelStack,
                           &Pcr->Prcb,
                           (CCHAR)ProcessorNumber,
                           KeLoaderBlock);
    }
    {
        PKTHREAD Thread = KeGetCurrentThread();

        if (Thread != NULL)
        {
            KeSetPriorityThread(Thread, 0);
            Thread->WaitIrql = DISPATCH_LEVEL;
        }
    }

    KiIdleLoop();
}
