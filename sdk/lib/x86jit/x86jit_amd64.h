/*
 * PROJECT:     LiberNT Unified x86 DBT Library (sdk/lib/x86jit)
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     3-Tier x86-32 -> AMD64 (x86-64) JIT Engine:
 *              Tier 0 -> Tier 1 @ 4 -> Tier 2 @ 256 (1:1 native ALU/IMUL/
 *              BSF/BSR/MMX/SSE2/REP MOVSD + native hardware PUSHFQ EFLAGS),
 *              4 MB thread-local arenas, 64K hash table, PC_MAP SEH, SMP epoch.
 */

#ifndef _X86JIT_AMD64_H_
#define _X86JIT_AMD64_H_

#pragma once

#include <stdint.h>
#include "amd64_emit.h"

#ifdef __cplusplus
extern "C" {
#endif

#define AMD64_JIT_ARENA_SIZE    (4U * 1024U * 1024U)
#define AMD64_JIT_HASH_ENTRIES  65536U
#define AMD64_JIT_PCMAP_MAX     16384U
#define AMD64_JIT_T1_THRESHOLD  4U
#define AMD64_JIT_T2_THRESHOLD  256U
#define AMD64_JIT_UNCOMPILABLE  ((void *)(uintptr_t)1)

typedef struct _AMD64_X86_GDP
{
    uint64_t Gpr[8];       /* +0x00: EAX..EDI */
    uint64_t Eflags;       /* +0x40: native hardware RFLAGS low 32 bits */
    uint64_t NextEip;      /* +0x48 */
    uint64_t Mm[8];        /* +0x50: 64-bit MM0..MM7 */
    double   Xmm[8][2];    /* +0x90: 128-bit XMM0..XMM7 */
    uint64_t SliceCount;   /* +0x110 */
    uint64_t InstrsRan;    /* +0x118 */
    uint64_t GuestBase;    /* +0x120 */
    uint64_t FsBase;       /* +0x128 */
    uint32_t MmxDirty;     /* +0x130 */
    uint32_t XmmDirty;     /* +0x134 */
} AMD64_X86_GDP;

typedef struct _AMD64_HASH_ENTRY
{
    uint32_t GuestEip;
    uint32_t Generation;
    void    *NativeCode;
    uint32_t ExecCount;
    uint16_t GuestBytes;
    uint16_t GuestInstrs;
    uint32_t HostBytes;
    uint8_t  Tier;
    uint8_t  IsSelfLoop;
    uint8_t  Pad[2];
} AMD64_HASH_ENTRY;

typedef struct _AMD64_PCMAP_ENTRY
{
    uint32_t HostOff;
    uint32_t GuestEip;
} AMD64_PCMAP_ENTRY;

typedef struct _AMD64_JIT_ENGINE
{
    uint8_t            *ArenaBase;
    uint32_t            ArenaSize;
    uint32_t            ArenaUsed;
    AMD64_HASH_ENTRY   *HashTable;
    uint16_t           *HotCount;
    AMD64_PCMAP_ENTRY  *PcMap;
    uint32_t            PcMapCap;
    uint32_t            PcMapUsed;
    uint32_t            Generation;
    uint32_t            SeenEpoch;
    uint32_t            Tier1Threshold;
    uint32_t            Tier2Threshold;
    uint64_t            DefaultSlice;
    /* Telemetry */
    uint64_t            Tier1Compiles;
    uint64_t            Tier2Promotions;
    uint64_t            Tier1Execs;
    uint64_t            Tier2Execs;
    uint64_t            JitInstrs;
    uint64_t            EpochFlushes;
    uint64_t            FaultRecoveries;
} AMD64_JIT_ENGINE;

void     Amd64JitEngineInit(AMD64_JIT_ENGINE *Eng,
                            uint8_t *ArenaBase,
                            uint32_t ArenaSize,
                            AMD64_HASH_ENTRY *HashTable,
                            uint16_t *HotCount,
                            AMD64_PCMAP_ENTRY *PcMap,
                            uint32_t PcMapCap);
void     Amd64JitEngineInvalidateLocal(AMD64_JIT_ENGINE *Eng);
void     Amd64JitNotifyGlobalDirty(void);
uint32_t Amd64JitGetGlobalEpoch(void);
int      Amd64JitLookupFaultPc(const AMD64_JIT_ENGINE *Eng, uintptr_t HostPc, uint32_t *OutGuestEip);
int      Amd64JitEngineTryExec(AMD64_JIT_ENGINE *Eng,
                               AMD64_X86_GDP *Gdp,
                               const uint8_t *GuestCode,
                               uint32_t CodeLen,
                               uint32_t StartEip);

#ifdef __cplusplus
}
#endif

#endif /* _X86JIT_AMD64_H_ */
