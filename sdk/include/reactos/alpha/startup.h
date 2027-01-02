/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <ntdef.h>
#include <ntddk.h>
#include <libernt/arc/arc.h>
#include <reactos/alpha/boot.h>
ALPHA_STATIC_ASSERT(sizeof(void *) == 8 && sizeof(PFN_NUMBER) == 8, "native Alpha64 loader pointers and PFNs");
ALPHA_STATIC_ASSERT(sizeof(ULONG) == 4 && sizeof(TYPE_OF_MEMORY) == 4 && sizeof(LIST_ENTRY) == 16, "NT loader scalar and list widths");

#define ALPHA_BOOT_PCR_MAGIC UINT64_C(0x3152435042544e41)
#define ALPHA_BOOT_MAX_DESCRIPTORS 64u
#ifndef ALPHA_BOOT_STATE_TYPES_DEFINED
#define ALPHA_BOOT_STATE_TYPES_DEFINED
typedef struct AlphaBootPcr
{
    uint64_t Self, Magic;
    uint32_t Version, Size, Number, StartupPalIpl;
    uint64_t HardwareId, BootRootPfn, KernelGpVa, LoaderBlockVa, BootInfoVa;
    uint64_t PanicStackBaseVa, PanicStackTopVa, DpcStackBaseVa, DpcStackTopVa;
    uint64_t KernelStackBaseVa, KernelStackTopVa, Reserved;
} AlphaBootPcr;
typedef struct AlphaStartupState
{
    uint64_t Cpu, RootPfn, Sp, Gp, Ps, Sysval;
} AlphaStartupState;
#endif
ALPHA_STATIC_ASSERT(sizeof(AlphaBootPcr) == 128, "boot processor record width");
ALPHA_STATIC_ASSERT(offsetof(AlphaBootPcr, Number) == 24, "boot logical CPU offset");

typedef struct AlphaLoaderPacket
{
    LOADER_PARAMETER_BLOCK Loader;
    MEMORY_ALLOCATION_DESCRIPTOR Descriptors[ALPHA_BOOT_MAX_DESCRIPTORS];
    uint32_t DescriptorCount;
} AlphaLoaderPacket;

ALPHA_STATIC_ASSERT(sizeof(AlphaStartupState) == 48, "PAL capture width");
ALPHA_STATIC_ASSERT(offsetof(AlphaStartupState, Sp) == 16 && offsetof(AlphaStartupState, Gp) == 24 &&
               offsetof(AlphaStartupState, Ps) == 32 && offsetof(AlphaStartupState, Sysval) == 40, "PAL capture offsets");
typedef struct AlphaStartupOps
{
    void *(*Resolve)(uint64_t Address, uint64_t Bytes);
    void (*Capture)(AlphaStartupState *State);
    void (*WriteSysval)(uint64_t Value);
    uint64_t (*ReadSysval)(void);
    void (*WriteKgp)(uint64_t Value);
    void (*WriteUnique)(uint64_t Value);
    uint64_t (*ReadUnique)(void);
    void (*WriteUserSp)(uint64_t Value);
    uint64_t (*ReadUserSp)(void);
} AlphaStartupOps;
enum AlphaStartupError
{
    AlphaStartupOk, AlphaStartupAddress, AlphaStartupVersion, AlphaStartupProfile,
    AlphaStartupMemory, AlphaStartupList, AlphaStartupStack, AlphaStartupProcessor,
    AlphaStartupStateMismatch, AlphaStartupFirmware, AlphaStartupPublication
};
typedef struct AlphaStartupReport
{
    uint32_t Error, Phase, DescriptorCount, PhysicalBits;
    uint64_t FreePages, ReservedPages;
} AlphaStartupReport;

int AlphaBuildLoaderPacket(AlphaLoaderPacket *Packet, uint64_t PacketVa,
                          const AlphaBootInfo *Info, uint64_t InfoVa,
                          const AlphaMemoryRange *Ranges, uint32_t PhysicalBits,
                          uint64_t PcrVa, uint64_t PanicBase, uint64_t PanicTop,
                          uint64_t DpcBase, uint64_t DpcTop);
enum AlphaStartupError KiAlphaStartBoot(uint64_t LoaderVa, uint64_t InfoVa,
                                       const AlphaStartupOps *Ops, AlphaStartupReport *Report);
