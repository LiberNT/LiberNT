/*
 * PROJECT:     LiberNT WoW64 x86-32 CPU backend for AMD64 (x86-64)
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     3-Tier AMD64 JIT backend for Win32 x86 (ZERO_BASE_32, 4 MB
 *              thread-local arenas, 64K hash table, 1:1 native ALU/MMX/SSE2/
 *              REP MOVSD + hardware PUSHFQ EFLAGS, PC_MAP SEH, SMP epoch flush).
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <ndk/ntndk.h>
#include <string.h>
#include "x86_jit.h"
#include "../../../sdk/lib/x86jit/x86jit_amd64.h"

#if defined(_M_AMD64) || defined(__x86_64__)

typedef struct _W64J_AMD64_THREAD_CTX
{
    AMD64_JIT_ENGINE   Eng;
    AMD64_X86_GDP      Gdp;
    PVOID              ArenaBase;
    SIZE_T             ArenaSize;
    AMD64_HASH_ENTRY  *HashTable;
    USHORT            *HotCount;
    AMD64_PCMAP_ENTRY *PcMap;
} W64J_AMD64_THREAD_CTX;

VOID Wow64X86JitProcessInit(VOID)
{
    DbgPrint("WOW64X86[JIT-AMD64]: x86-64 1:1 3-Tier JIT ready (ZERO_BASE_32, 4MB arena, T1->T2@%u)\n",
             AMD64_JIT_T2_THRESHOLD);
}

VOID Wow64X86JitThreadInit(X86_CPU *Cpu)
{
    W64J_AMD64_THREAD_CTX *Ctx;
    PVOID arena = NULL;
    SIZE_T arenaSz = AMD64_JIT_ARENA_SIZE;
    PVOID heap = RtlGetProcessHeap();

    if (!Cpu) return;
    Ctx = (W64J_AMD64_THREAD_CTX *)RtlAllocateHeap(heap, HEAP_ZERO_MEMORY, sizeof(*Ctx));
    if (!Ctx) return;

    if (!NT_SUCCESS(NtAllocateVirtualMemory(NtCurrentProcess(), &arena, 0, &arenaSz,
                                            MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE)))
    {
        RtlFreeHeap(heap, 0, Ctx);
        return;
    }

    Ctx->HashTable = (AMD64_HASH_ENTRY *)RtlAllocateHeap(heap, HEAP_ZERO_MEMORY,
                                                         AMD64_JIT_HASH_ENTRIES * sizeof(AMD64_HASH_ENTRY));
    Ctx->HotCount  = (USHORT *)RtlAllocateHeap(heap, HEAP_ZERO_MEMORY,
                                               AMD64_JIT_HASH_ENTRIES * sizeof(USHORT));
    Ctx->PcMap     = (AMD64_PCMAP_ENTRY *)RtlAllocateHeap(heap, HEAP_ZERO_MEMORY,
                                                          AMD64_JIT_PCMAP_MAX * sizeof(AMD64_PCMAP_ENTRY));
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
    Amd64JitEngineInit(&Ctx->Eng, (uint8_t *)arena, (uint32_t)arenaSz,
                       Ctx->HashTable, Ctx->HotCount, Ctx->PcMap, AMD64_JIT_PCMAP_MAX);
    Ctx->Gdp.GuestBase  = 0ULL;
    Ctx->Gdp.SliceCount = Ctx->Eng.DefaultSlice;
    Cpu->jit_ctx = Ctx;
}

VOID Wow64X86JitThreadDestroy(X86_CPU *Cpu)
{
    if (!Cpu || !Cpu->jit_ctx) return;
    W64J_AMD64_THREAD_CTX *Ctx = (W64J_AMD64_THREAD_CTX *)Cpu->jit_ctx;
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
    W64J_AMD64_THREAD_CTX *Ctx;
    AMD64_X86_GDP *gdp;
    ULONG eip;
    int tier;

    if (!Cpu || !Cpu->jit_ctx) return 0;
    eip = Cpu->eip;
    if (eip == Cpu->bop_addr || eip < 0x10000U) return 0;

    Ctx = (W64J_AMD64_THREAD_CTX *)Cpu->jit_ctx;
    gdp = &Ctx->Gdp;

    for (int r = 0; r < 8; r++) gdp->Gpr[r] = Cpu->gpr[r];
    gdp->Eflags     = Cpu->eflags;
    gdp->FsBase     = Cpu->fs_base;
    gdp->GuestBase  = 0ULL;
    gdp->SliceCount = Ctx->Eng.DefaultSlice;
    memcpy(gdp->Mm, Cpu->st, sizeof(gdp->Mm));
    memcpy(gdp->Xmm, Cpu->xmm, sizeof(gdp->Xmm));

    Cpu->cur_eip = eip;
    tier = Amd64JitEngineTryExec(&Ctx->Eng, gdp, (const uint8_t *)(ULONG_PTR)eip, 512U, eip);
    if (tier == 0) return 0;

    for (int r = 0; r < 8; r++) Cpu->gpr[r] = (uint32_t)gdp->Gpr[r];
    Cpu->eip    = (uint32_t)gdp->NextEip;
    Cpu->eflags = (uint32_t)((Cpu->eflags & ~0x8D5U) | (gdp->Eflags & 0x8D5U));
    if (gdp->MmxDirty == 1)      { memcpy(Cpu->st, gdp->Mm, sizeof(gdp->Mm)); Cpu->fpu_top = 0; Cpu->fpu_tw = 0x0000; }
    else if (gdp->MmxDirty == 2) { memcpy(Cpu->st, gdp->Mm, sizeof(gdp->Mm)); Cpu->fpu_tw = 0xFFFF; }
    if (gdp->XmmDirty) memcpy(Cpu->xmm, gdp->Xmm, sizeof(gdp->Xmm));

    Cpu->insn_count += gdp->InstrsRan;
    return 1;
}

BOOLEAN Wow64X86JitRecoverFault(X86_CPU *Cpu, PEXCEPTION_POINTERS Ptrs)
{
    W64J_AMD64_THREAD_CTX *Ctx;
    PCONTEXT C;
    uint32_t faultEip = 0;

    if (!Cpu || !Cpu->jit_ctx || !Ptrs || !Ptrs->ContextRecord) return FALSE;
    Ctx = (W64J_AMD64_THREAD_CTX *)Cpu->jit_ctx;
    C   = Ptrs->ContextRecord;
    if (!Amd64JitLookupFaultPc(&Ctx->Eng, (uintptr_t)C->Rip, &faultEip)) return FALSE;

    Cpu->gpr[X86_REG_EAX] = (uint32_t)C->Rax;
    Cpu->gpr[X86_REG_ECX] = (uint32_t)C->Rcx;
    Cpu->gpr[X86_REG_EDX] = (uint32_t)C->Rdx;
    Cpu->gpr[X86_REG_EBX] = (uint32_t)C->Rbx;
    Cpu->gpr[X86_REG_ESP] = (uint32_t)C->R8;
    Cpu->gpr[X86_REG_EBP] = (uint32_t)C->R9;
    Cpu->gpr[X86_REG_ESI] = (uint32_t)C->Rsi;
    Cpu->gpr[X86_REG_EDI] = (uint32_t)C->Rdi;
    Cpu->eip     = faultEip;
    Cpu->cur_eip = faultEip;
    Ctx->Eng.FaultRecoveries++;
    return TRUE;
}

VOID Wow64X86JitNotifyInvalidateRange(PVOID Address, SIZE_T Size) { (void)Address; (void)Size; Amd64JitNotifyGlobalDirty(); }
VOID Wow64X86JitNotifyInvalidateAll(VOID)                         { Amd64JitNotifyGlobalDirty(); }

VOID Wow64X86JitLogStats(X86_CPU *Cpu)
{
    if (!Cpu || !Cpu->jit_ctx) return;
    W64J_AMD64_THREAD_CTX *Ctx = (W64J_AMD64_THREAD_CTX *)Cpu->jit_ctx;
    DbgPrint("WOW64X86[JIT-AMD64]: t1_blocks=%llu t2_promos=%llu t1_execs=%llu t2_execs=%llu "
             "jit_insns=%llu total_insns=%llu flushes=%llu faults=%llu\n",
             (unsigned long long)Ctx->Eng.Tier1Compiles, (unsigned long long)Ctx->Eng.Tier2Promotions,
             (unsigned long long)Ctx->Eng.Tier1Execs, (unsigned long long)Ctx->Eng.Tier2Execs,
             (unsigned long long)Ctx->Eng.JitInstrs, (unsigned long long)Cpu->insn_count,
             (unsigned long long)Ctx->Eng.EpochFlushes, (unsigned long long)Ctx->Eng.FaultRecoveries);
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
