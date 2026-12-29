/*
 * PROJECT:     LiberNT WoW64 x86-32 CPU backend for ARM64 (AArch64 + NEON)
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     3-Tier ARM64 JIT backend for Win32 x86 (ZERO_BASE_32, 4 MB
 *              thread-local arenas, 64K hash table, Tier 0 -> Tier 1 @ 4 ->
 *              Tier 2 @ 256 with DFE + 1:1 NEON MMX + 128-bit LDP/STP REP MOVSD,
 *              exact Lazy-EFLAGS, PC_MAP SEH recovery, and BTCpuNotify* epoch flush).
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <ndk/ntndk.h>
#include <string.h>
#include "x86_jit.h"
#include "../../../sdk/lib/x86jit/x86jit_arm64.h"

#if defined(_M_ARM64) || defined(__aarch64__)

typedef struct _W64J_ARM64_THREAD_CTX
{
    ARM64_JIT_ENGINE   Eng;
    ARM64_X86_GDP      Gdp;
    PVOID              ArenaBase;
    SIZE_T             ArenaSize;
    ARM64_HASH_ENTRY  *HashTable;
    USHORT            *HotCount;
    ARM64_PCMAP_ENTRY *PcMap;
} W64J_ARM64_THREAD_CTX;

static void W64jArm64FlushICache(void *Addr, uint32_t Len)
{
    NtFlushInstructionCache(NtCurrentProcess(), Addr, Len);
}

VOID Wow64X86JitProcessInit(VOID)
{
    DbgPrint("WOW64X86[JIT-ARM64]: AArch64+NEON 3-Tier JIT ready (ZERO_BASE_32, 4MB arena, T1->T2@%u)\n",
             ARM64_JIT_T2_THRESHOLD);
}

VOID Wow64X86JitThreadInit(X86_CPU *Cpu)
{
    W64J_ARM64_THREAD_CTX *Ctx;
    PVOID arena = NULL;
    SIZE_T arenaSz = ARM64_JIT_ARENA_SIZE;
    PVOID heap = RtlGetProcessHeap();

    if (!Cpu) return;
    Ctx = (W64J_ARM64_THREAD_CTX *)RtlAllocateHeap(heap, HEAP_ZERO_MEMORY, sizeof(*Ctx));
    if (!Ctx) return;

    if (!NT_SUCCESS(NtAllocateVirtualMemory(NtCurrentProcess(), &arena, 0, &arenaSz,
                                            MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE)))
    {
        RtlFreeHeap(heap, 0, Ctx);
        return;
    }

    Ctx->HashTable = (ARM64_HASH_ENTRY *)RtlAllocateHeap(heap, HEAP_ZERO_MEMORY,
                                                         ARM64_JIT_HASH_ENTRIES * sizeof(ARM64_HASH_ENTRY));
    Ctx->HotCount  = (USHORT *)RtlAllocateHeap(heap, HEAP_ZERO_MEMORY,
                                               ARM64_JIT_HASH_ENTRIES * sizeof(USHORT));
    Ctx->PcMap     = (ARM64_PCMAP_ENTRY *)RtlAllocateHeap(heap, HEAP_ZERO_MEMORY,
                                                          ARM64_JIT_PCMAP_MAX * sizeof(ARM64_PCMAP_ENTRY));
    if (!Ctx->HashTable || !Ctx->HotCount || !Ctx->PcMap)
    {
        if (Ctx->HashTable) RtlFreeHeap(heap, 0, Ctx->HashTable);
        if (Ctx->HotCount)  RtlFreeHeap(heap, 0, Ctx->HotCount);
        if (Ctx->PcMap)     RtlFreeHeap(heap, 0, Ctx->PcMap);
        arenaSz = 0;
        NtFreeVirtualMemory(NtCurrentProcess(), &arena, &arenaSz, MEM_RELEASE);
        RtlFreeHeap(heap, 0, Ctx);
        return;
    }

    Ctx->ArenaBase = arena;
    Ctx->ArenaSize = arenaSz;
    Arm64JitEngineInit(&Ctx->Eng, (uint8_t *)arena, (uint32_t)arenaSz,
                       Ctx->HashTable, Ctx->HotCount, Ctx->PcMap, ARM64_JIT_PCMAP_MAX);
    Ctx->Eng.FlushICacheCb = W64jArm64FlushICache;
    Ctx->Gdp.GuestBase     = 0ULL;
    Ctx->Gdp.SliceCount    = Ctx->Eng.DefaultSlice;
    Cpu->jit_ctx = Ctx;
}

VOID Wow64X86JitThreadDestroy(X86_CPU *Cpu)
{
    if (!Cpu || !Cpu->jit_ctx) return;
    W64J_ARM64_THREAD_CTX *Ctx = (W64J_ARM64_THREAD_CTX *)Cpu->jit_ctx;
    PVOID heap = RtlGetProcessHeap();
    SIZE_T sz = 0;
    if (Ctx->ArenaBase) NtFreeVirtualMemory(NtCurrentProcess(), &Ctx->ArenaBase, &sz, MEM_RELEASE);
    if (Ctx->HashTable) RtlFreeHeap(heap, 0, Ctx->HashTable);
    if (Ctx->HotCount)  RtlFreeHeap(heap, 0, Ctx->HotCount);
    if (Ctx->PcMap)     RtlFreeHeap(heap, 0, Ctx->PcMap);
    RtlFreeHeap(heap, 0, Ctx);
    Cpu->jit_ctx = NULL;
}

int wow64x86_jit_try_exec(X86_CPU *Cpu)
{
    W64J_ARM64_THREAD_CTX *Ctx;
    ARM64_X86_GDP *gdp;
    ULONG eip;
    int tier;

    if (!Cpu || !Cpu->jit_ctx) return 0;
    eip = Cpu->eip;
    if (eip == Cpu->bop_addr || eip < 0x10000U) return 0;

    Ctx = (W64J_ARM64_THREAD_CTX *)Cpu->jit_ctx;
    gdp = &Ctx->Gdp;

    for (int r = 0; r < 8; r++) gdp->Gpr[r] = Cpu->gpr[r];
    gdp->Eflags     = Cpu->eflags;
    gdp->FsBase     = Cpu->fs_base;
    gdp->GuestBase  = 0ULL;
    gdp->SliceCount = Ctx->Eng.DefaultSlice;
    memcpy(gdp->Mm, Cpu->st, sizeof(gdp->Mm));
    memcpy(gdp->Xmm, Cpu->xmm, sizeof(gdp->Xmm));

    Cpu->cur_eip = eip;
    tier = Arm64JitEngineTryExec(&Ctx->Eng, gdp, (const uint8_t *)(ULONG_PTR)eip, 512U, eip);
    if (tier == 0) return 0;

    for (int r = 0; r < 8; r++) Cpu->gpr[r] = (uint32_t)gdp->Gpr[r];
    Cpu->eip    = (uint32_t)gdp->NextEip;
    Cpu->eflags = (uint32_t)gdp->Eflags;
    if (gdp->MmxDirty == 1)      { memcpy(Cpu->st, gdp->Mm, sizeof(gdp->Mm)); Cpu->fpu_top = 0; Cpu->fpu_tw = 0x0000; }
    else if (gdp->MmxDirty == 2) { memcpy(Cpu->st, gdp->Mm, sizeof(gdp->Mm)); Cpu->fpu_tw = 0xFFFF; }
    if (gdp->XmmDirty) memcpy(Cpu->xmm, gdp->Xmm, sizeof(gdp->Xmm));

    Cpu->insn_count += gdp->InstrsRan;
    return 1;
}

BOOLEAN Wow64X86JitRecoverFault(X86_CPU *Cpu, PEXCEPTION_POINTERS Ptrs)
{
    W64J_ARM64_THREAD_CTX *Ctx;
    PCONTEXT C;
    uint32_t faultEip = 0;

    if (!Cpu || !Cpu->jit_ctx || !Ptrs || !Ptrs->ContextRecord) return FALSE;
    Ctx = (W64J_ARM64_THREAD_CTX *)Cpu->jit_ctx;
    C   = Ptrs->ContextRecord;
    if (!Arm64JitLookupFaultPc(&Ctx->Eng, (uintptr_t)C->Pc, &faultEip)) return FALSE;

    Cpu->gpr[X86_REG_EAX] = (uint32_t)C->X21;
    Cpu->gpr[X86_REG_ECX] = (uint32_t)C->X22;
    Cpu->gpr[X86_REG_EDX] = (uint32_t)C->X23;
    Cpu->gpr[X86_REG_EBX] = (uint32_t)C->X24;
    Cpu->gpr[X86_REG_ESP] = (uint32_t)C->X25;
    Cpu->gpr[X86_REG_EBP] = (uint32_t)C->X26;
    Cpu->gpr[X86_REG_ESI] = (uint32_t)C->X27;
    Cpu->gpr[X86_REG_EDI] = (uint32_t)C->X28;
    Cpu->eip     = faultEip;
    Cpu->cur_eip = faultEip;
    Ctx->Eng.FaultRecoveries++;
    return TRUE;
}

VOID Wow64X86JitNotifyInvalidateRange(PVOID Address, SIZE_T Size) { (void)Address; (void)Size; Arm64JitNotifyGlobalDirty(); }
VOID Wow64X86JitNotifyInvalidateAll(VOID)                         { Arm64JitNotifyGlobalDirty(); }

VOID Wow64X86JitLogStats(X86_CPU *Cpu)
{
    if (!Cpu || !Cpu->jit_ctx) return;
    W64J_ARM64_THREAD_CTX *Ctx = (W64J_ARM64_THREAD_CTX *)Cpu->jit_ctx;
    DbgPrint("WOW64X86[JIT-ARM64]: t1_blocks=%llu t2_promos=%llu t1_execs=%llu t2_execs=%llu "
             "jit_insns=%llu total_insns=%llu dfe=%llu flushes=%llu faults=%llu\n",
             (unsigned long long)Ctx->Eng.Tier1Compiles, (unsigned long long)Ctx->Eng.Tier2Promotions,
             (unsigned long long)Ctx->Eng.Tier1Execs, (unsigned long long)Ctx->Eng.Tier2Execs,
             (unsigned long long)Ctx->Eng.JitInstrs, (unsigned long long)Cpu->insn_count,
             (unsigned long long)Ctx->Eng.TotalDeadFlagsElim, (unsigned long long)Ctx->Eng.EpochFlushes,
             (unsigned long long)Ctx->Eng.FaultRecoveries);
}

#else

VOID Wow64X86JitProcessInit(VOID) {}
VOID Wow64X86JitThreadInit(X86_CPU *Cpu) { (void)Cpu; }
VOID Wow64X86JitThreadDestroy(X86_CPU *Cpu) { (void)Cpu; }
int  wow64x86_jit_try_exec(X86_CPU *Cpu) { (void)Cpu; return 0; }
BOOLEAN Wow64X86JitRecoverFault(X86_CPU *Cpu, PEXCEPTION_POINTERS Ptrs) { (void)Cpu; (void)Ptrs; return FALSE; }
VOID Wow64X86JitNotifyInvalidateRange(PVOID Address, SIZE_T Size) { (void)Address; (void)Size; }
VOID Wow64X86JitNotifyInvalidateAll(VOID) {}
VOID Wow64X86JitLogStats(X86_CPU *Cpu) { (void)Cpu; }

#endif
