/*
 * PROJECT:     LiberNT LoongArch64 HAL
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF
 * PURPOSE:     Fixed platform description and direct-memory-window bookkeeping
 *
 * The addresses are the QEMU LoongArch virt board's, from
 * qemu/hw/loongarch/virt.c and include/hw/loongarch/virt.h:
 *
 *   VIRT_PCH_REG_BASE   0x10000000   size 0x400    (7A1000-style PCH-PIC)
 *   VIRT_PCH_MSI_ADDR   0x2ff00000   size 0x8
 *   VIRT_PCI_CFG_BASE   0x20000000   size 0x08000000 (128 buses x 1 MiB)
 *   VIRT_PCI_IO_BASE    0x18004000   size 0xC000
 *   VIRT_PCI_MEM_BASE   0x40000000   size 0x40000000
 *   VIRT_UART_BASE      0x1fe001e0   size 0x100, four instances
 *   VIRT_RTC_REG_BASE   0x100d0100   size 0x100  (ls7a_rtc)
 *
 * and the interrupt wiring of the same file: UART n is PCH-PIC input 2+n,
 * the RTC is input 6, and PCIe INTA..INTD are inputs 16..19. The PCH-PIC
 * outputs 0..31 feed EIOINTC inputs 0..31, and PCH-MSI supplies 32..255.
 *
 * Provenance: no port source; board addresses only from QEMU
 * hw/loongarch/virt.c and virt.h; no code copied.
 */

#include <ntifs.h>
#include <arc/arc.h>
#include <arc/loongarch64.h>
#include "halp.h"

#define HALP_LA64_CPUCFG2_LLFTP 0x00004000ULL
#define HALP_LA64_CPUCFG3_CCDMA 0x00000001ULL
#define HALP_LA64_CPUCFG1_ADDRESS_WIDTHS 0x000FFFF0ULL

/* CPUCFG4/5, [V1-4.2.6.5]: CC_FREQ in 31:0, CC_MUL in 15:0 and CC_DIV in
 * 31:16 of CPUCFG5. The constant timer runs at CC_FREQ * CC_MUL / CC_DIV. */
#define HALP_LA64_CPUCGF5_MUL_MASK 0x0000FFFFULL
#define HALP_LA64_CPUCGF5_DIV_SHIFT 16
#define HALP_LA64_CPUCGF5_DIV_MASK 0x0000FFFFULL

static const HALP_LA64_PLATFORM HalpLa64QemuVirt =
{
    HALP_LA64_PLATFORM_QEMU_VIRT,
    0x10000000ULL, 0x400, 0,          /* PCH-PIC */
    0x2FF00000ULL, 0x8, 32,        /* PCH-MSI */
    0, 0,                          /* no LIOINTC on QEMU virt */
    0x20000000ULL, 0x08000000ULL,  /* ECAM, 128 buses */
    0x4000, 0x18004000ULL, 0xC000, /* PCI I/O, MMIO-mapped */
    0x40000000ULL, 0x40000000ULL,  /* PCI memory */
    0, 0,
    0, 127, 0,                     /* buses, segment */
    16,                            /* PCIe INTA = PCH-PIC input 16 */
    0x1FE001E0ULL, 0x100, 4, 2,    /* UART(s), first IRQ */
    0x100D0100ULL, 0x100, 6,       /* RTC, IRQ */
    FALSE                          /* filled from CPUCFG3 */
};

const HALP_LA64_PLATFORM HalpLa64Qa612n0 =
{
    HALP_LA64_PLATFORM_QA612N0,
    0xE0010000000ULL, 0x1000, 64,
    0x2FF00000ULL, 8, 64,
    0x1FE01400ULL, 0x80,
    0xEFE00000000ULL, 0x20000000,
    0, 0x18000000ULL, 0x02000000,
    0x30000000ULL, 0x50000000,
    0x4800000000ULL, 0xB500000000ULL,
    0, 255, 0,
    0,
    0x1FE001E0ULL, 8, 1, HALP_LA64_LIOINTC_VECTOR_BASE + 10,
    0x100D0100ULL, 0x100, 44,
    FALSE
};

HALP_LA64_PLATFORM HalpLa64Platform;
ULONG64 HalpLa64TimerFrequency;
ULONG64 HalpLa64BootCpuId;
ULONG64 HalpLa64CpuCfg1;
ULONG64 HalpLa64CpuCfg2;
ULONG64 HalpLa64CpuCfg3;
ULONG64 HalpLa64DirectMapBase;
ULONG64 HalpLa64UncachedBase;
ULONG64 HalpLa64WriteCombineBase;
ULONG64 HalpLa64PhysicalLimit;

ULONG64
HalpLa64ReadCpucfg(
    _In_ ULONG Number)
{
    ULONG64 Value;

    __asm__ __volatile__("cpucfg %0, %1" : "=r"(Value) : "r"((ULONG)Number));
    return Value;
}

ULONG64
HalpLa64ReadTime(VOID)
{
    ULONG64 Counter, TimerId;

    /* RDTIME.D rd, rj: rd = stable counter, rj = timer identity
     * [V1-2.2.10.4]. The counter is consistent on every core of the machine
     * and is not writable, so it is both the QPC source and the clock's
     * time base. */
    __asm__ __volatile__("rdtime.d %0, %1" : "=r"(Counter), "=r"(TimerId));
    UNREFERENCED_PARAMETER(TimerId);
    return Counter;
}

BOOLEAN
HalpLa64ReadTimerFrequency(
    _Out_ PULONG64 Frequency)
{
    ULONG64 Crystal, Scale, Multiply, Divide;

    if (!Frequency || !(HalpLa64ReadCpucfg(2) & HALP_LA64_CPUCFG2_LLFTP))
        return FALSE;
    Crystal = HalpLa64ReadCpucfg(4);
    Scale = HalpLa64ReadCpucfg(5);
    Multiply = Scale & HALP_LA64_CPUCGF5_MUL_MASK;
    Divide = (Scale >> HALP_LA64_CPUCGF5_DIV_SHIFT) & HALP_LA64_CPUCGF5_DIV_MASK;
    if (!Crystal || !Multiply || !Divide || Crystal > MAXULONGLONG / Multiply)
        return FALSE;

    *Frequency = Crystal * Multiply / Divide;
    return (*Frequency != 0);
}

/*
 * Decode the three direct-mapping windows the loader already programmed. The
 * loader block carries both the raw DMW values and the three VA bases; the
 * values are checked against the bases so a mismatch is a loader contract
 * failure rather than a silent wrong address.
 */
static
BOOLEAN
HalpLa64AdoptDirectMap(
    _In_ const LOONGARCH64_LOADER_BLOCK *Block)
{
    if (Block->Dmw[0] != (Block->UncachedBase | 0x01ULL) ||
        Block->Dmw[1] != (Block->DirectMapBase | 0x11ULL) ||
        Block->Dmw[2] != (Block->WriteCombineBase | 0x21ULL) ||
        Block->Dmw[3] != 0)
        return FALSE;

    if (Block->DirectMapBase != LOONGARCH64_LOADER_DIRECT_MAP_BASE ||
        Block->UncachedBase != LOONGARCH64_LOADER_UNCACHED_BASE ||
        Block->WriteCombineBase != LOONGARCH64_LOADER_WRITE_COMBINE_BASE ||
        Block->PhysicalLimit != La64PhysicalLimitFromCpuCfg1(Block->CpuCfg1))
        return FALSE;

    HalpLa64DirectMapBase = Block->DirectMapBase;
    HalpLa64UncachedBase = Block->UncachedBase;
    HalpLa64WriteCombineBase = Block->WriteCombineBase;
    HalpLa64PhysicalLimit = Block->PhysicalLimit;
    return TRUE;
}

BOOLEAN
HalpLa64AdoptLoaderBlock(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    const LOONGARCH64_LOADER_BLOCK *Block = &LoaderBlock->u.LoongArch64;

    if ((Block->Version != LOONGARCH64_LOADER_BLOCK_VERSION) ||
        (Block->Size != sizeof(*Block)) ||
        ((Block->Flags & LOONGARCH64_LOADER_REQUIRED_FLAGS) !=
         LOONGARCH64_LOADER_REQUIRED_FLAGS) ||
        (Block->Flags &
         ~(LOONGARCH64_LOADER_REQUIRED_FLAGS | LOONGARCH64_LOADER_OPTIONAL_FLAGS)) ||
        (Block->PageDirectoryRoot == 0) ||
        (Block->PageDirectoryRoot >= Block->PhysicalLimit))
        return FALSE;

    HalpLa64BootCpuId = Block->CpuId;
    HalpLa64CpuCfg1 = Block->CpuCfg1;
    HalpLa64CpuCfg2 = Block->CpuCfg2;
    HalpLa64CpuCfg3 = HalpLa64ReadCpucfg(3);

    if ((Block->CpuCfg1 ^ HalpLa64ReadCpucfg(1)) & HALP_LA64_CPUCFG1_ADDRESS_WIDTHS)
        return FALSE;
    return HalpLa64AdoptDirectMap(Block);
}

BOOLEAN
HalpLa64SelectPlatform(VOID)
{
    HalpLa64Platform = HalpLa64QemuVirt;
    HalpLa64Platform.DmaCoherent = (HalpLa64CpuCfg3 & HALP_LA64_CPUCFG3_CCDMA) != 0;
    return TRUE;
}

ULONG
HalpLa64IrqlForVector(
    _In_ ULONG Vector)
{
    if (Vector < HALP_LA64_EIOINTC_SOURCES)
    {
        if (HalpLa64Platform.Kind == HALP_LA64_PLATFORM_QA612N0)
            return HALP_LA64_IRQL_HWI(1);
        return HALP_LA64_IRQL_HWI(Vector / 32);
    }
    if (HalpLa64Platform.LioIntcBase && Vector >= HALP_LA64_LIOINTC_VECTOR_BASE &&
        Vector < HALP_LA64_LIOINTC_VECTOR_BASE + HALP_LA64_LIOINTC_SOURCES)
        return HALP_LA64_IRQL_HWI(0);
    return HALP_LA64_EXTERNAL_IRQL;
}

BOOLEAN
HalpLa64ValidVector(
    _In_ ULONG Vector)
{
    return (Vector < HALP_LA64_EIOINTC_SOURCES) ||
           (HalpLa64Platform.LioIntcBase &&
            Vector >= HALP_LA64_LIOINTC_VECTOR_BASE &&
            Vector < HALP_LA64_LIOINTC_VECTOR_BASE + HALP_LA64_LIOINTC_SOURCES);
}
