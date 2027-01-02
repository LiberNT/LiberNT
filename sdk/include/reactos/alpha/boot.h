#ifndef LIBERNT_ALPHA_BOOT_H
#define LIBERNT_ALPHA_BOOT_H

#include <stddef.h>
#include <stdint.h>

#ifndef ALPHA_STATIC_ASSERT
#ifdef __cplusplus
#define ALPHA_STATIC_ASSERT static_assert
#define ALPHA_ALIGNOF alignof
#else
#define ALPHA_STATIC_ASSERT _Static_assert
#define ALPHA_ALIGNOF _Alignof
#endif
#endif

/* Native LiberNT proposal, not the historical Microsoft loader block. All
 * addresses are integers of explicit width; this layout crosses LP64/LLP64. */
#define ALPHA_BOOT_VERSION 1u
#define ALPHA_BOOT_MAGIC UINT64_C(0x31464f53544e4241)
#define ALPHA_PAGE_SHIFT 13u
#define ALPHA_PAGE_SIZE (1u << ALPHA_PAGE_SHIFT)
#define ALPHA_BOOT_DIAGNOSTIC 1u
#define ALPHA_BOOT_PANIC_VECTORS 2u
#define ALPHA_BOOT_KSEG_IMAGE 4u
#define ALPHA_BOOT_SYNTHETIC_MEMORY 8u
#define ALPHA_FIRMWARE_QEMU 1u
#define ALPHA_FIRMWARE_SRM 2u
#define ALPHA_PAL_OSF 2u
#define ALPHA_MAX_MEMORY_RANGES 32u

typedef struct AlphaOsfPcb {
    uint64_t KernelSp, UserSp, RootPfn;
    uint32_t CycleCounter, Asn;
    uint64_t Unique, Fen, Reserved[2];
} AlphaOsfPcb;

typedef struct AlphaOsfFrame {
    uint64_t Ps, Pc, Gp, A0, A1, A2;
} AlphaOsfFrame;

enum AlphaMemoryKind {
    AlphaMemoryUsable = 1,
    AlphaMemoryFirmware,
    AlphaMemoryBootstrap,
    AlphaMemoryKernel
};

typedef struct AlphaMemoryRange {
    uint64_t BasePage, PageCount;
    uint32_t Kind, Flags;
} AlphaMemoryRange;

typedef struct AlphaBootInfo {
    uint32_t Size, Version;
    uint64_t Magic;
    uint32_t Flags, PalInterface, FirmwareInterface, PageShift;
    uint64_t HwrpbPa, HwrpbVa, PrimaryCpuId, ProcessorCount;
    uint64_t RootPfn, VptbVa, PcbPa, PcrVa;
    uint64_t KernelBaseVa, KernelBytes, KernelEntryVa, KernelGpVa;
    uint64_t KernelStackBaseVa, KernelStackTopVa, LoaderBlockVa;
    uint64_t MemoryRangesVa;
    uint32_t MemoryRangeCount, MemoryRangeStride;
    uint64_t SourcePeVa, SourcePeBytes;
    uint64_t Reserved[9];
} AlphaBootInfo;

ALPHA_STATIC_ASSERT(sizeof(AlphaOsfPcb) == 64, "OSF PCB width");
ALPHA_STATIC_ASSERT(offsetof(AlphaOsfPcb, UserSp) == 8, "OSF USP offset");
ALPHA_STATIC_ASSERT(offsetof(AlphaOsfPcb, RootPfn) == 16, "OSF PTBR offset");
ALPHA_STATIC_ASSERT(offsetof(AlphaOsfPcb, CycleCounter) == 24, "OSF cycle offset");
ALPHA_STATIC_ASSERT(offsetof(AlphaOsfPcb, Asn) == 28, "OSF ASN offset");
ALPHA_STATIC_ASSERT(offsetof(AlphaOsfPcb, Unique) == 32, "OSF UNIQUE offset");
ALPHA_STATIC_ASSERT(offsetof(AlphaOsfPcb, Fen) == 40, "OSF FEN offset");
ALPHA_STATIC_ASSERT(sizeof(AlphaOsfFrame) == 48, "OSF frame width");
ALPHA_STATIC_ASSERT(offsetof(AlphaOsfFrame, Pc) == 8, "OSF frame PC offset");
ALPHA_STATIC_ASSERT(offsetof(AlphaOsfFrame, Gp) == 16, "OSF frame GP offset");
ALPHA_STATIC_ASSERT(offsetof(AlphaOsfFrame, A0) == 24, "OSF frame argument offset");
ALPHA_STATIC_ASSERT(sizeof(AlphaMemoryRange) == 24, "boot range width");
ALPHA_STATIC_ASSERT(offsetof(AlphaBootInfo, HwrpbPa) == 32, "boot prefix width");
ALPHA_STATIC_ASSERT(sizeof(AlphaBootInfo) == 256, "boot info width");
ALPHA_STATIC_ASSERT(ALPHA_ALIGNOF(AlphaBootInfo) == 8, "boot info alignment");

#endif
