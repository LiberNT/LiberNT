/*
 * PROJECT:     LiberNT Unified x86 DBT Library (sdk/lib/x86jit)
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     3-Tier x86-32 -> RISC-V 64 JIT Engine (Tier 0 -> Tier 1 ->
 *              Hot Promotion @ 256 -> Tier 2 Optimizing Pass) with 1 MB
 *              thread-local arenas, 64K hash table, PC_MAP SEH recovery, and
 *              SMP epoch invalidation (StarFive JH7110 RVA20 + SpacemiT K1 RVV 1.0).
 */

#ifndef _X86JIT_RISCV64_H_
#define _X86JIT_RISCV64_H_

#pragma once

#include <stdint.h>
#include "riscv64_emit.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RV64_JIT_ARENA_SIZE    (1024U * 1024U) /* 1 MB direct-branch JAL arena */
#define RV64_JIT_HASH_ENTRIES  65536U          /* 64K hash slots (XOR-folded) */
#define RV64_JIT_PCMAP_MAX     16384U          /* Precise SEH fault recovery map */
#define RV64_JIT_T1_THRESHOLD  4U              /* Tier 0 -> Tier 1 promotion */
#define RV64_JIT_T2_THRESHOLD  256U            /* Tier 1 -> Tier 2 promotion */
#define RV64_JIT_UNCOMPILABLE  ((void *)(uintptr_t)1)

/* Portable Guest Dispatch Page layout for RV64 JIT execution (s0 = Gdp) */
typedef struct _RV64_X86_GDP
{
    uint64_t Gpr[8];       /* +0x00: EAX, ECX, EDX, EBX, ESP, EBP, ESI, EDI */
    uint64_t Eflags;       /* +0x40 */
    uint64_t NextEip;      /* +0x48 */
    uint64_t Mm[8];        /* +0x50: 64-bit MM0..MM7 */
    double   Xmm[8][2];    /* +0x90: 128-bit XMM0..XMM7 (low double at +0x90 + i*16) */
    uint64_t Mask7F;       /* +0x110 */
    uint64_t Mask80;       /* +0x118 */
    uint64_t Mask7FFF;     /* +0x120 */
    uint64_t Mask8000;     /* +0x128 */
    uint64_t Mask00FF;     /* +0x130 */
    uint64_t SliceCount;   /* +0x138: max loop iterations per entry (0 = unlimited) */
    uint64_t InstrsRan;    /* +0x140: guest x86 instructions executed in call */
    uint64_t GuestBase;    /* +0x148: 0 for ZERO_BASE_32 (wow64x86), base for ntvdm64 */
    uint64_t FsBase;       /* +0x150: TEB32 base for FS: */
    uint32_t MmxDirty;     /* +0x158: 0=clean, 1=dirty, 2=EMMS */
    uint32_t XmmDirty;     /* +0x15C: 0=clean, 1=dirty */
    uint64_t LazyOp;       /* +0x160: 0=NONE,1=ADD,2=SUB/CMP,3=LOGIC,4=INC,5=DEC,6=BSF/BSR */
    uint64_t LazyRes;      /* +0x168 */
    uint64_t LazyA;        /* +0x170 */
    uint64_t LazyB;        /* +0x178 */
} RV64_X86_GDP;

#define RV64_FLAG_NONE   0ULL
#define RV64_FLAG_ADD    1ULL
#define RV64_FLAG_SUB    2ULL
#define RV64_FLAG_LOGIC  3ULL
#define RV64_FLAG_INC    4ULL
#define RV64_FLAG_DEC    5ULL
#define RV64_FLAG_BIT    6ULL

/* Materialize exact x86 EFLAGS (CF, PF, AF, ZF, SF, OF) from Gdp->Lazy* */
void Rv64MaterializeEflags(RV64_X86_GDP *Gdp);

typedef struct _RV64_T2_STATS
{
    uint32_t GuestInsns;
    uint32_t RvInsns;
    uint32_t DeadFlagsElim;
    uint32_t ZextsElim;
    uint32_t LicmHoisted;
    int      UsedRvv;
} RV64_T2_STATS;

typedef struct _RV64_HASH_ENTRY
{
    uint32_t GuestEip;
    uint32_t Generation;
    void    *NativeCode;
    uint32_t ExecCount;
    uint16_t GuestBytes;
    uint16_t GuestInstrs;
    uint32_t RvInsns;
    uint8_t  Tier;         /* 1 = Tier 1 baseline, 2 = Tier 2 optimized */
    uint8_t  IsSelfLoop;
    uint8_t  Pad[2];
} RV64_HASH_ENTRY;

typedef struct _RV64_PCMAP_ENTRY
{
    uint32_t HostOff;
    uint32_t GuestEip;
} RV64_PCMAP_ENTRY;

/* Per-thread 3-tier RV64 JIT runtime context (caller supplies Arena + tables) */
typedef struct _RV64_JIT_ENGINE
{
    RISCV64_CAPS      Caps;
    uint8_t          *ArenaBase;
    uint32_t          ArenaSize;
    uint32_t          ArenaUsed;
    RV64_HASH_ENTRY  *HashTable;   /* RV64_JIT_HASH_ENTRIES entries */
    uint16_t         *HotCount;    /* RV64_JIT_HASH_ENTRIES entries */
    RV64_PCMAP_ENTRY *PcMap;       /* RV64_JIT_PCMAP_MAX entries (optional) */
    uint32_t          PcMapCap;
    uint32_t          PcMapUsed;
    uint32_t          Generation;
    uint32_t          SeenEpoch;
    uint32_t          Tier1Threshold;
    uint32_t          Tier2Threshold;
    uint64_t          DefaultSlice;
    /* Telemetry */
    uint64_t          Tier1Compiles;
    uint64_t          Tier2Promotions;
    uint64_t          Tier1Execs;
    uint64_t          Tier2Execs;
    uint64_t          JitInstrs;
    uint64_t          EpochFlushes;
    uint64_t          FaultRecoveries;
    uint64_t          TotalDeadFlagsElim;
    uint64_t          TotalZextsElim;
    uint64_t          TotalLicmHoisted;
} RV64_JIT_ENGINE;

/* Initialize per-thread RV64 JIT engine over caller-provided executable arena & tables */
void Rv64JitEngineInit(RV64_JIT_ENGINE *Eng,
                       const RISCV64_CAPS *Caps,
                       uint8_t *ArenaBase,
                       uint32_t ArenaSize,
                       RV64_HASH_ENTRY *HashTable,
                       uint16_t *HotCount,
                       RV64_PCMAP_ENTRY *PcMap,
                       uint32_t PcMapCap);

/* Reset thread-local 1 MB arena & bump Generation (fence rw,rw + fence.i) */
void Rv64JitEngineInvalidateLocal(RV64_JIT_ENGINE *Eng);

/* Global SMP epoch invalidation (called from BTCpuNotify* / SMC handlers) */
void     Rv64JitNotifyGlobalDirty(void);
uint32_t Rv64JitGetGlobalEpoch(void);

/* Lookup exact faulting x86 EIP from host PC inside Eng->ArenaBase */
int Rv64JitLookupFaultPc(const RV64_JIT_ENGINE *Eng, uintptr_t HostPc, uint32_t *OutGuestEip);

/* Standalone Tier 1 baseline compiler (fast 1-pass emitter, slice-counted loops) */
int X86JitTier1CompileRiscv64(const uint8_t *GuestCode,
                              uint32_t CodeLen,
                              uint32_t StartEip,
                              const RISCV64_CAPS *Caps,
                              uint32_t *OutBuf,
                              uint32_t OutCap,
                              RV64_PCMAP_ENTRY *PcMap,
                              uint32_t PcMapCap,
                              uint32_t *InOutPcMapUsed,
                              uint32_t ArenaBaseOff,
                              RV64_T2_STATS *OutStats);

/* Standalone Tier 2 optimizing compiler (DFE + zext coalescing + LICM + RVV/Zbb) */
int X86JitTier2CompileRiscv64(const uint8_t *GuestCode,
                              uint32_t CodeLen,
                              uint32_t StartEip,
                              const RISCV64_CAPS *Caps,
                              uint32_t *OutBuf,
                              uint32_t OutCap,
                              RV64_T2_STATS *OutStats);

/* Tier 2 compiler with optional PC_MAP recording for SEH-safe arena emission */
int X86JitTier2CompileRiscv64Ex(const uint8_t *GuestCode,
                                uint32_t CodeLen,
                                uint32_t StartEip,
                                const RISCV64_CAPS *Caps,
                                uint32_t *OutBuf,
                                uint32_t OutCap,
                                RV64_PCMAP_ENTRY *PcMap,
                                uint32_t PcMapCap,
                                uint32_t *InOutPcMapUsed,
                                uint32_t ArenaBaseOff,
                                RV64_T2_STATS *OutStats);

/* Full 3-tier execution dispatcher:
 *   - Syncs global SMP epoch (invalidates local arena if dirty)
 *   - Returns 0 while cold (< Tier1Threshold) or uncompilable -> Tier 0 fallback
 *   - Compiles Tier 1 on hit == Tier1Threshold
 *   - Atomically promotes Tier 1 -> Tier 2 when ExecCount >= Tier2Threshold
 *   - Executes compiled RV64 native block on Gdp and returns 1 (Tier 1) or 2 (Tier 2). */
int Rv64JitEngineTryExec(RV64_JIT_ENGINE *Eng,
                         RV64_X86_GDP *Gdp,
                         const uint8_t *GuestCode,
                         uint32_t CodeLen,
                         uint32_t StartEip);

#ifdef __cplusplus
}
#endif

#endif /* _X86JIT_RISCV64_H_ */
