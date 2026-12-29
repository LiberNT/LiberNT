/*
 * PROJECT:     LiberNT WoW64 x86-32 CPU backend for RISC-V 64
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     3-Tier RV64 JIT backend for Win32 x86 (ZERO_BASE_32, 1 MB
 *              thread-local JAL arenas, 64K hash table, Tier 0 -> Tier 1 ->
 *              Hot Promotion @ 256 -> Tier 2 optimizing pass with DFE/zext/LICM,
 *              runtime Zba/Zbb/RVV 1.0 detection, PC_MAP SEH recovery, and
 *              BTCpuNotify* SMP epoch invalidation).
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <ndk/ntndk.h>
#include <pseh/pseh2.h>
#include <string.h>
#include "x86_jit.h"
#include "../../../sdk/lib/x86jit/x86jit_riscv64.h"

#if defined(__riscv) && (__riscv_xlen == 64)

typedef struct _W64J_RV64_THREAD_CTX
{
    RV64_JIT_ENGINE   Eng;
    RV64_X86_GDP      Gdp;
    PVOID             ArenaBase;
    SIZE_T            ArenaSize;
    RV64_HASH_ENTRY  *HashTable;
    USHORT           *HotCount;
    RV64_PCMAP_ENTRY *PcMap;
} W64J_RV64_THREAD_CTX;

static RISCV64_CAPS g_W64jRvCaps = { 0, 0, 0, 0 };

/* Runtime ISA feature probe (works even when binary is built for RVA20U64 baseline) */
static BOOLEAN ProbeRvInsn(uint32_t insn)
{
    PVOID page = NULL;
    SIZE_T sz = 4096;
    if (!NT_SUCCESS(NtAllocateVirtualMemory(NtCurrentProcess(), &page, 0, &sz,
                                            MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE)))
        return FALSE;

    uint32_t *code = (uint32_t *)page;
    code[0] = insn;
    code[1] = 0x00008067U; /* ret */
    Riscv64MemoryBarrier();
    Riscv64Imb();

    BOOLEAN ok = FALSE;
    _SEH2_TRY
    {
        ((void (*)(uint64_t))page)(1ULL);
        ok = TRUE;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        ok = FALSE;
    }
    _SEH2_END;

    sz = 0;
    NtFreeVirtualMemory(NtCurrentProcess(), &page, &sz, MEM_RELEASE);
    return ok;
}

VOID Wow64X86JitProcessInit(VOID)
{
#ifdef __riscv_zba
    g_W64jRvCaps.HasZba = 1;
#else
    /* zext.w a0, a0 (add.uw a0, a0, zero) */
    g_W64jRvCaps.HasZba = ProbeRvInsn(0x0805053BU) ? 1 : 0;
#endif

#ifdef __riscv_zbb
    g_W64jRvCaps.HasZbb = 1;
#else
    /* ctzw a0, a0 */
    g_W64jRvCaps.HasZbb = ProbeRvInsn(0x6015151BU) ? 1 : 0;
#endif

#ifdef __riscv_v
    g_W64jRvCaps.HasV = 1;
#else
    /* vsetivli zero, 8, e8, m1, ta, ma */
    g_W64jRvCaps.HasV = ProbeRvInsn(0xCC047057U) ? 1 : 0;
#endif

#if defined(RISCV64_FAST_MISALIGNED_ACCESS)
    g_W64jRvCaps.FastUnaligned = 1;
#else
    g_W64jRvCaps.FastUnaligned = g_W64jRvCaps.HasZbb; /* RVA22+ implies fast unaligned */
#endif

    DbgPrint("WOW64X86[JIT-RV64]: caps Zba=%d Zbb=%d RVV=%d FastUnaligned=%d (ZERO_BASE_32, 1MB arena, T1->T2@%u)\n",
             g_W64jRvCaps.HasZba, g_W64jRvCaps.HasZbb, g_W64jRvCaps.HasV,
             g_W64jRvCaps.FastUnaligned, RV64_JIT_T2_THRESHOLD);
}

VOID Wow64X86JitThreadInit(X86_CPU *Cpu)
{
    W64J_RV64_THREAD_CTX *Ctx;
    PVOID arena = NULL;
    SIZE_T arenaSz = RV64_JIT_ARENA_SIZE;
    PVOID heap = RtlGetProcessHeap();

    if (!Cpu) return;
    Ctx = (W64J_RV64_THREAD_CTX *)RtlAllocateHeap(heap, HEAP_ZERO_MEMORY, sizeof(*Ctx));
    if (!Ctx) return;

    if (!NT_SUCCESS(NtAllocateVirtualMemory(NtCurrentProcess(), &arena, 0, &arenaSz,
                                            MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE)))
    {
        RtlFreeHeap(heap, 0, Ctx);
        return;
    }

    Ctx->HashTable = (RV64_HASH_ENTRY *)RtlAllocateHeap(heap, HEAP_ZERO_MEMORY,
                                                        RV64_JIT_HASH_ENTRIES * sizeof(RV64_HASH_ENTRY));
    Ctx->HotCount  = (USHORT *)RtlAllocateHeap(heap, HEAP_ZERO_MEMORY,
                                               RV64_JIT_HASH_ENTRIES * sizeof(USHORT));
    Ctx->PcMap     = (RV64_PCMAP_ENTRY *)RtlAllocateHeap(heap, HEAP_ZERO_MEMORY,
                                                         RV64_JIT_PCMAP_MAX * sizeof(RV64_PCMAP_ENTRY));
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
    Rv64JitEngineInit(&Ctx->Eng, &g_W64jRvCaps,
                      (uint8_t *)arena, (uint32_t)arenaSz,
                      Ctx->HashTable, Ctx->HotCount,
                      Ctx->PcMap, RV64_JIT_PCMAP_MAX);

    Ctx->Gdp.Mask7F     = 0x7F7F7F7F7F7F7F7FULL;
    Ctx->Gdp.Mask80     = 0x8080808080808080ULL;
    Ctx->Gdp.Mask7FFF   = 0x7FFF7FFF7FFF7FFFULL;
    Ctx->Gdp.Mask8000   = 0x8000800080008000ULL;
    Ctx->Gdp.Mask00FF   = 0x00FF00FF00FF00FFULL;
    Ctx->Gdp.GuestBase  = 0ULL; /* ZERO_BASE_32 */
    Ctx->Gdp.SliceCount = Ctx->Eng.DefaultSlice;

    Cpu->jit_ctx = Ctx;
}

VOID Wow64X86JitThreadDestroy(X86_CPU *Cpu)
{
    if (!Cpu || !Cpu->jit_ctx) return;
    W64J_RV64_THREAD_CTX *Ctx = (W64J_RV64_THREAD_CTX *)Cpu->jit_ctx;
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
    W64J_RV64_THREAD_CTX *Ctx;
    RV64_X86_GDP *gdp;
    ULONG eip;
    int tier;

    if (!Cpu || !Cpu->jit_ctx) return 0;
    eip = Cpu->eip;
    if (eip == Cpu->bop_addr || eip < 0x10000U) return 0;

    Ctx = (W64J_RV64_THREAD_CTX *)Cpu->jit_ctx;
    gdp = &Ctx->Gdp;

    for (int r = 0; r < 8; r++)
        gdp->Gpr[r] = Cpu->gpr[r];
    gdp->Eflags     = Cpu->eflags;
    gdp->FsBase     = Cpu->fs_base;
    gdp->GuestBase  = 0ULL;
    gdp->SliceCount = Ctx->Eng.DefaultSlice;
    memcpy(gdp->Mm, Cpu->st, sizeof(gdp->Mm));
    memcpy(gdp->Xmm, Cpu->xmm, sizeof(gdp->Xmm));

    Cpu->cur_eip = eip;
    tier = Rv64JitEngineTryExec(&Ctx->Eng, gdp,
                                (const uint8_t *)(ULONG_PTR)eip,
                                512U, eip);
    if (tier == 0)
        return 0;

    for (int r = 0; r < 8; r++)
        Cpu->gpr[r] = (uint32_t)gdp->Gpr[r];
    Cpu->eip    = (uint32_t)gdp->NextEip;
    Cpu->eflags = (uint32_t)gdp->Eflags;
    if (gdp->MmxDirty == 1)
    {
        memcpy(Cpu->st, gdp->Mm, sizeof(gdp->Mm));
        Cpu->fpu_top = 0;
        Cpu->fpu_tw  = 0x0000;
    }
    else if (gdp->MmxDirty == 2)
    {
        memcpy(Cpu->st, gdp->Mm, sizeof(gdp->Mm));
        Cpu->fpu_tw = 0xFFFF;
    }
    if (gdp->XmmDirty)
        memcpy(Cpu->xmm, gdp->Xmm, sizeof(gdp->Xmm));

    Cpu->insn_count += gdp->InstrsRan;
    return 1;
}

BOOLEAN Wow64X86JitRecoverFault(X86_CPU *Cpu, PEXCEPTION_POINTERS Ptrs)
{
    W64J_RV64_THREAD_CTX *Ctx;
    PCONTEXT C;
    uint32_t faultEip = 0;

    if (!Cpu || !Cpu->jit_ctx || !Ptrs || !Ptrs->ContextRecord)
        return FALSE;

    Ctx = (W64J_RV64_THREAD_CTX *)Cpu->jit_ctx;
    C   = Ptrs->ContextRecord;
    if (!Rv64JitLookupFaultPc(&Ctx->Eng, (uintptr_t)C->Pc, &faultEip))
        return FALSE;

    /* Recover live guest GPRs directly from RV64 callee-saved registers s2..s9 (X[18..25]) */
    Cpu->gpr[X86_REG_EAX] = (uint32_t)C->S2;
    Cpu->gpr[X86_REG_ECX] = (uint32_t)C->S3;
    Cpu->gpr[X86_REG_EDX] = (uint32_t)C->S4;
    Cpu->gpr[X86_REG_EBX] = (uint32_t)C->S5;
    Cpu->gpr[X86_REG_ESP] = (uint32_t)C->S6;
    Cpu->gpr[X86_REG_EBP] = (uint32_t)C->S7;
    Cpu->gpr[X86_REG_ESI] = (uint32_t)C->S8;
    Cpu->gpr[X86_REG_EDI] = (uint32_t)C->S9;
    Cpu->eip     = faultEip;
    Cpu->cur_eip = faultEip;
    Ctx->Eng.FaultRecoveries++;
    return TRUE;
}

VOID Wow64X86JitNotifyInvalidateRange(PVOID Address, SIZE_T Size)
{
    (void)Address;
    (void)Size;
    Rv64JitNotifyGlobalDirty();
}

VOID Wow64X86JitNotifyInvalidateAll(VOID)
{
    Rv64JitNotifyGlobalDirty();
}

VOID Wow64X86JitLogStats(X86_CPU *Cpu)
{
    if (!Cpu || !Cpu->jit_ctx) return;
    W64J_RV64_THREAD_CTX *Ctx = (W64J_RV64_THREAD_CTX *)Cpu->jit_ctx;
    DbgPrint("WOW64X86[JIT-RV64]: t1_blocks=%llu t2_promos=%llu t1_execs=%llu t2_execs=%llu "
             "jit_insns=%llu total_insns=%llu dfe=%llu zext=%llu licm=%llu flushes=%llu faults=%llu\n",
             (unsigned long long)Ctx->Eng.Tier1Compiles,
             (unsigned long long)Ctx->Eng.Tier2Promotions,
             (unsigned long long)Ctx->Eng.Tier1Execs,
             (unsigned long long)Ctx->Eng.Tier2Execs,
             (unsigned long long)Ctx->Eng.JitInstrs,
             (unsigned long long)Cpu->insn_count,
             (unsigned long long)Ctx->Eng.TotalDeadFlagsElim,
             (unsigned long long)Ctx->Eng.TotalZextsElim,
             (unsigned long long)Ctx->Eng.TotalLicmHoisted,
             (unsigned long long)Ctx->Eng.EpochFlushes,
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
