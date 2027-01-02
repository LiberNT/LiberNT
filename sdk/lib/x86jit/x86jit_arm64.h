/*
 * PROJECT:     LiberNT Unified x86 DBT Library (sdk/lib/x86jit)
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     3-Tier x86-32 -> ARM64 (AArch64 + NEON) JIT Engine:
 *              Tier 0 -> Tier 1 @ 4 -> Tier 2 @ 256 (DFE + 1:1 NEON MMX +
 *              RBIT/CLZ/CSEL BSF/BSR + 128-bit LDP/STP REP MOVSD + Lazy-EFLAGS),
 *              4 MB thread-local arenas, 64K hash table, PC_MAP SEH, SMP epoch.
 */

#ifndef _X86JIT_ARM64_H_
#define _X86JIT_ARM64_H_

#pragma once

#include <stdint.h>
#include "arm64_emit.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ARM64_JIT_ARENA_SIZE    (4U * 1024U * 1024U)
#define ARM64_JIT_HASH_ENTRIES  65536U
#define ARM64_JIT_PCMAP_MAX     16384U
#define ARM64_JIT_T1_THRESHOLD  4U
#define ARM64_JIT_T2_THRESHOLD  256U
#define ARM64_JIT_UNCOMPILABLE  ((void *)(uintptr_t)1)

typedef struct _ARM64_X86_GDP
{
    uint64_t Gpr[8];       /* +0x00: EAX..EDI */
    uint64_t Eflags;       /* +0x40 */
    uint64_t NextEip;      /* +0x48 */
    uint64_t Mm[8];        /* +0x50: 64-bit MM0..MM7 */
    double   Xmm[8][2];    /* +0x90: 128-bit XMM0..XMM7 */
    uint64_t SliceCount;   /* +0x110 */
    uint64_t InstrsRan;    /* +0x118 */
    uint64_t GuestBase;    /* +0x120 */
    uint64_t FsBase;       /* +0x128 */
    uint32_t MmxDirty;     /* +0x130 */
    uint32_t XmmDirty;     /* +0x134 */
    uint64_t LazyOp;       /* +0x138 */
    uint64_t LazyRes;      /* +0x140 */
    uint64_t LazyA;        /* +0x148 */
    uint64_t LazyB;        /* +0x150 */
} ARM64_X86_GDP;

#define ARM64_FLAG_NONE   0ULL
#define ARM64_FLAG_ADD    1ULL
#define ARM64_FLAG_SUB    2ULL
#define ARM64_FLAG_LOGIC  3ULL
#define ARM64_FLAG_INC    4ULL
#define ARM64_FLAG_DEC    5ULL
#define ARM64_FLAG_BIT    6ULL

typedef struct _ARM64_HASH_ENTRY
{
    uint32_t GuestEip;
    uint32_t Generation;
    void    *NativeCode;
    uint32_t ExecCount;
    uint16_t GuestBytes;
    uint16_t GuestInstrs;
    uint32_t ArmInsns;
    uint8_t  Tier;
    uint8_t  IsSelfLoop;
    uint8_t  Pad[2];
} ARM64_HASH_ENTRY;

typedef struct _ARM64_PCMAP_ENTRY
{
    uint32_t HostOff;
    uint32_t GuestEip;
} ARM64_PCMAP_ENTRY;

typedef void (*ARM64_JIT_WRITE_ENABLE_FN)(int EnableWrite);
typedef void (*ARM64_JIT_FLUSH_ICACHE_FN)(void *Addr, uint32_t Len);

typedef struct _ARM64_JIT_ENGINE
{
    uint8_t                    *ArenaBase;
    uint32_t                    ArenaSize;
    uint32_t                    ArenaUsed;
    ARM64_HASH_ENTRY           *HashTable;
    uint16_t                   *HotCount;
    ARM64_PCMAP_ENTRY          *PcMap;
    uint32_t                    PcMapCap;
    uint32_t                    PcMapUsed;
    uint32_t                    Generation;
    uint32_t                    SeenEpoch;
    uint32_t                    Tier1Threshold;
    uint32_t                    Tier2Threshold;
    uint64_t                    DefaultSlice;
    ARM64_JIT_WRITE_ENABLE_FN   WriteEnableCb; /* Optional (e.g. Apple MAP_JIT W^X toggle) */
    ARM64_JIT_FLUSH_ICACHE_FN   FlushICacheCb; /* Optional (e.g. FlushInstructionCache / sys_icache_invalidate) */
    /* Telemetry */
    uint64_t                    Tier1Compiles;
    uint64_t                    Tier2Promotions;
    uint64_t                    Tier1Execs;
    uint64_t                    Tier2Execs;
    uint64_t                    JitInstrs;
    uint64_t                    EpochFlushes;
    uint64_t                    FaultRecoveries;
    uint64_t                    TotalDeadFlagsElim;
} ARM64_JIT_ENGINE;

void     Arm64MaterializeEflags(ARM64_X86_GDP *Gdp);
void     Arm64JitEngineInit(ARM64_JIT_ENGINE *Eng,
                            uint8_t *ArenaBase,
                            uint32_t ArenaSize,
                            ARM64_HASH_ENTRY *HashTable,
                            uint16_t *HotCount,
                            ARM64_PCMAP_ENTRY *PcMap,
                            uint32_t PcMapCap);
void     Arm64JitEngineInvalidateLocal(ARM64_JIT_ENGINE *Eng);
void     Arm64JitNotifyGlobalDirty(void);
uint32_t Arm64JitGetGlobalEpoch(void);
int      Arm64JitLookupFaultPc(const ARM64_JIT_ENGINE *Eng, uintptr_t HostPc, uint32_t *OutGuestEip);
int      Arm64JitEngineTryExec(ARM64_JIT_ENGINE *Eng,
                               ARM64_X86_GDP *Gdp,
                               const uint8_t *GuestCode,
                               uint32_t CodeLen,
                               uint32_t StartEip);

#ifdef __cplusplus
}
#endif

#endif /* _X86JIT_ARM64_H_ */
