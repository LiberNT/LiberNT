/*
 * PROJECT:     LiberNT AMD64 emulation host (Alpha64 EV67 JIT)
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shared RWX EV67 code arena, block table, L1 cache, and fault PC map
 */

#include "jit.h"
#include "jit_emit.h"
#include <string.h>

#define JIT_TABLE_BITS  21
#define JIT_TABLE_SIZE  (1u << JIT_TABLE_BITS)
#define JIT_TABLE_MASK  (JIT_TABLE_SIZE - 1u)
#define JIT_MAX_BLOCKS  786432u

EMU_JIT_OFFSETS EmuJitOff;

static PUCHAR       JitArenaBase = NULL;
static PUCHAR       JitArenaEnd  = NULL;
static SIZE_T       JitArenaUsed = 0;

static EMU_JIT_BLOCK *JitBlocks   = NULL;
static ULONG          JitBlockCnt = 0;
static EMU_JIT_PCMAP *JitPcMaps   = NULL;
static ULONG          JitPcMapCnt = 0;
#define JIT_MAX_PCMAPS (JIT_MAX_BLOCKS * 8u)

/* Open-addressed hash table: GuestRip -> 1-based index into JitBlocks (0 = empty) */
static PULONG       JitHashIdx   = NULL;
static volatile LONG JitLock     = 0;
static volatile LONG JitEpoch    = 1;
static volatile LONG JitReady    = 0;

/* Lock-free 4 KB guest-page Bloom filter (65,536 bytes = 524,288 bits):
   lets EmuJitInvalidateRange reject heap/stack VirtualFree/VirtualProtect in O(1) without locking! */
#define JIT_BLOOM_WORDS 8192u
#define JIT_BLOOM_BITS  (JIT_BLOOM_WORDS * 64u)
static volatile ULONG64 JitCodePageBloom[JIT_BLOOM_WORDS];

static __inline ULONG JitPageBloomBit(ULONG64 PageNum)
{
    ULONG64 h = PageNum ^ (PageNum >> 19) ^ (PageNum >> 37);
    return (ULONG)(h & (JIT_BLOOM_BITS - 1u));
}

static __inline VOID JitBloomMarkRange(ULONG64 Base, ULONG Len)
{
    if (Len == 0) return;
    ULONG64 p0 = Base >> 12;
    ULONG64 p1 = (Base + Len - 1u) >> 12;
    for (ULONG64 p = p0; p <= p1; ++p)
    {
        ULONG bit = JitPageBloomBit(p);
        __atomic_fetch_or(&JitCodePageBloom[bit >> 6], 1ULL << (bit & 63u), __ATOMIC_RELEASE);
    }
}

static __inline BOOLEAN JitBloomMayContainRange(ULONG64 Base, ULONG64 End)
{
    ULONG64 p0 = Base >> 12;
    ULONG64 p1 = (End - 1u) >> 12;
    for (ULONG64 p = p0; p <= p1; ++p)
    {
        ULONG bit = JitPageBloomBit(p);
        if (__atomic_load_n(&JitCodePageBloom[bit >> 6], __ATOMIC_ACQUIRE) & (1ULL << (bit & 63u)))
            return TRUE;
    }
    return FALSE;
}

/* Scratch buffer for compilation (guarded by JitLock) */
static ULONG         JitScratchCode[2048];
static EMU_JIT_PCMAP JitScratchMap[EMU_JIT_MAX_PCMAP];

static __inline VOID JitAcquireLock(VOID)
{
    ULONG spins = 0;
    for (;;)
    {
        if (__atomic_load_n(&JitLock, __ATOMIC_RELAXED) == 0 &&
            __atomic_exchange_n(&JitLock, 1, __ATOMIC_ACQUIRE) == 0)
        {
            return;
        }
        spins++;
        if (spins < 64)
        {
            /* short spin */
        }
        else if (spins < 128)
        {
            NtYieldExecution();
        }
        else
        {
            LARGE_INTEGER delay;
            delay.QuadPart = -10000LL; /* 1 ms: prevents SMP priority-inversion deadlock */
            NtDelayExecution(FALSE, &delay);
        }
    }
}

static __inline VOID JitReleaseLock(VOID)
{
    __atomic_store_n(&JitLock, 0, __ATOMIC_RELEASE);
}

static __inline ULONG JitHashRip(ULONG64 Rip)
{
    ULONG64 h = Rip ^ (Rip >> 17) ^ (Rip >> 31);
    return (ULONG)h;
}

VOID EmuJitInit(VOID)
{
    if (__atomic_load_n(&JitReady, __ATOMIC_ACQUIRE))
        return;

    JitAcquireLock();
    if (!__atomic_load_n(&JitReady, __ATOMIC_RELAXED))
    {
        PVOID Base = NULL;
        SIZE_T Size = EMU_JIT_ARENA_SIZE;
        NTSTATUS Status = NtAllocateVirtualMemory(NtCurrentProcess(), &Base, 0, &Size,
                                                  MEM_RESERVE | MEM_COMMIT,
                                                  PAGE_EXECUTE_READWRITE);
        if (NT_SUCCESS(Status) && Base)
        {
            JitArenaBase = (PUCHAR)Base;
            JitArenaEnd  = JitArenaBase + Size;
            JitArenaUsed = 0;

            SIZE_T MetaSz = JIT_MAX_BLOCKS * sizeof(EMU_JIT_BLOCK) +
                            JIT_TABLE_SIZE * sizeof(ULONG) +
                            JIT_MAX_PCMAPS * sizeof(EMU_JIT_PCMAP);
            PVOID MetaBase = NULL;
            Status = NtAllocateVirtualMemory(NtCurrentProcess(), &MetaBase, 0, &MetaSz,
                                             MEM_RESERVE | MEM_COMMIT,
                                             PAGE_READWRITE);
            if (NT_SUCCESS(Status) && MetaBase)
            {
                PUCHAR p = (PUCHAR)MetaBase;
                JitBlocks  = (EMU_JIT_BLOCK *)p; p += JIT_MAX_BLOCKS * sizeof(EMU_JIT_BLOCK);
                JitHashIdx = (PULONG)p;          p += JIT_TABLE_SIZE * sizeof(ULONG);
                JitPcMaps  = (EMU_JIT_PCMAP *)p;
                __atomic_store_n(&JitReady, 1, __ATOMIC_RELEASE);
            }
        }
    }
    JitReleaseLock();
}

EMU_JIT_L1_ENTRY *EmuJitAllocL1(VOID)
{
    PVOID Base = NULL;
    SIZE_T Size = EMU_JIT_L1_SIZE * sizeof(EMU_JIT_L1_ENTRY);
    if (!NT_SUCCESS(NtAllocateVirtualMemory(NtCurrentProcess(), &Base, 0, &Size,
                                            MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)))
        return NULL;
    return (EMU_JIT_L1_ENTRY *)Base;
}

VOID EmuJitFreeL1(EMU_JIT_L1_ENTRY *L1)
{
    if (L1)
    {
        PVOID Base = L1;
        SIZE_T Size = 0;
        NtFreeVirtualMemory(NtCurrentProcess(), &Base, &Size, MEM_RELEASE);
    }
}

ULONG EmuJitGetEpoch(VOID)
{
    return (ULONG)__atomic_load_n(&JitEpoch, __ATOMIC_ACQUIRE);
}

static EMU_JIT_BLOCK *JitFindLocked(ULONG64 Rip)
{
    ULONG slot = JitHashRip(Rip) & JIT_TABLE_MASK;
    for (ULONG probe = 0; probe < 64; ++probe)
    {
        ULONG idx = JitHashIdx[(slot + probe) & JIT_TABLE_MASK];
        if (idx == 0) return NULL;
        EMU_JIT_BLOCK *blk = &JitBlocks[idx - 1];
        if (blk->GuestRip == Rip && blk->Epoch != 0)
            return blk;
    }
    return NULL;
}

PVOID EmuJitLookupOrCompile(PVOID Cpu, EMU_JIT_L1_ENTRY *L1, ULONG64 GuestRip, PULONG OutEpoch)
{
    UNREFERENCED_PARAMETER(Cpu);

    if (!__atomic_load_n(&JitReady, __ATOMIC_ACQUIRE))
        return NULL;

    ULONG CurEpoch = EmuJitGetEpoch();
    if (OutEpoch && *OutEpoch != CurEpoch)
    {
        if (L1)
        {
            ULONG64 *p = (ULONG64 *)L1;
            for (SIZE_T i = 0; i < (SIZE_T)EMU_JIT_L1_SIZE * 2u; ++i)
                p[i] = 0;
        }
        *OutEpoch = CurEpoch;
    }

    if (L1)
    {
        EMU_JIT_L1_ENTRY *e = &L1[JitHashRip(GuestRip) & EMU_JIT_L1_MASK];
        if (e->GuestRip == GuestRip)
        {
            if (e->HostPc == 1)
                return NULL; /* Negative cache hit: avoid lock + SEH + re-decode */
            if (e->HostPc != 0)
                return (PVOID)(ULONG_PTR)e->HostPc;
        }
    }

    JitAcquireLock();
    EMU_JIT_BLOCK *blk = JitFindLocked(GuestRip);
    if (blk)
    {
        PVOID host = blk->Code;
        JitReleaseLock();
        if (L1)
        {
            EMU_JIT_L1_ENTRY *e = &L1[JitHashRip(GuestRip) & EMU_JIT_L1_MASK];
            e->GuestRip = GuestRip;
            e->HostPc   = (ULONG64)(ULONG_PTR)host;
        }
        return host;
    }

    /* Fast check BEFORE compiling: if arena/table is full, negative-cache in L1 so we never thrash JitLock! */
    if (JitArenaUsed + 8192u > (SIZE_T)(JitArenaEnd - JitArenaBase) ||
        JitBlockCnt >= JIT_MAX_BLOCKS ||
        JitPcMapCnt + EMU_JIT_MAX_PCMAP > JIT_MAX_PCMAPS)
    {
        JitReleaseLock();
        if (L1)
        {
            EMU_JIT_L1_ENTRY *e = &L1[JitHashRip(GuestRip) & EMU_JIT_L1_MASK];
            e->GuestRip = GuestRip;
            e->HostPc   = 1; /* Negative cache sentinel: avoid re-acquiring JitLock on every iteration! */
        }
        return NULL;
    }

    ULONG words = 0, guestLen = 0;
    USHORT mapCnt = 0, blkFlags = 0;
    BOOLEAN ok = EmuJitTranslateBlock(GuestRip,
                                      JitScratchCode,
                                      RTL_NUMBER_OF(JitScratchCode),
                                      &words,
                                      &guestLen,
                                      JitScratchMap,
                                      &mapCnt,
                                      &blkFlags);
    if (!ok || words == 0)
    {
        JitReleaseLock();
        if (L1)
        {
            EMU_JIT_L1_ENTRY *e = &L1[JitHashRip(GuestRip) & EMU_JIT_L1_MASK];
            e->GuestRip = GuestRip;
            e->HostPc   = 1; /* Negative cache sentinel */
        }
        return NULL;
    }

    SIZE_T byteLen = ((SIZE_T)words * 4u + 15u) & ~(SIZE_T)15u;
    if (JitArenaUsed + byteLen > (SIZE_T)(JitArenaEnd - JitArenaBase) ||
        JitBlockCnt >= JIT_MAX_BLOCKS ||
        JitPcMapCnt + mapCnt > JIT_MAX_PCMAPS)
    {
        JitReleaseLock();
        if (L1)
        {
            EMU_JIT_L1_ENTRY *e = &L1[JitHashRip(GuestRip) & EMU_JIT_L1_MASK];
            e->GuestRip = GuestRip;
            e->HostPc   = 1;
        }
        return NULL;
    }

    ULONG *dst = (ULONG *)(JitArenaBase + JitArenaUsed);
    memcpy(dst, JitScratchCode, words * 4u);
    JitArenaUsed += byteLen;

    EMU_JIT_PCMAP *mapDst = &JitPcMaps[JitPcMapCnt];
    if (mapCnt)
    {
        memcpy(mapDst, JitScratchMap, mapCnt * sizeof(EMU_JIT_PCMAP));
        JitPcMapCnt += mapCnt;
    }

    /* Fresh monotonic arena memory: release barrier (IMB only needed on actual invalidation) */
    __asm__ __volatile__("mb" ::: "memory");

    ULONG bidx = JitBlockCnt++;
    blk = &JitBlocks[bidx];
    blk->GuestRip   = GuestRip;
    blk->GuestLen   = guestLen;
    blk->CodeWords  = words;
    blk->Epoch      = 1;
    blk->PcMapCount = mapCnt;
    blk->Flags      = blkFlags;
    blk->Code       = dst;
    blk->PcMap      = mapDst;
    JitBloomMarkRange(GuestRip, guestLen);

    ULONG slot = JitHashRip(GuestRip) & JIT_TABLE_MASK;
    for (ULONG probe = 0; probe < 64; ++probe)
    {
        ULONG s = (slot + probe) & JIT_TABLE_MASK;
        if (JitHashIdx[s] == 0 || JitBlocks[JitHashIdx[s] - 1].Epoch == 0)
        {
            JitHashIdx[s] = bidx + 1;
            break;
        }
    }

    JitReleaseLock();

    if (L1)
    {
        EMU_JIT_L1_ENTRY *e = &L1[JitHashRip(GuestRip) & EMU_JIT_L1_MASK];
        e->GuestRip = GuestRip;
        e->HostPc   = (ULONG64)(ULONG_PTR)dst;
    }
    return dst;
}

ULONG EmuJitGetBlockInfo(ULONG64 GuestRip, PBOOLEAN OutHasMemWrite)
{
    JitAcquireLock();
    EMU_JIT_BLOCK *blk = JitFindLocked(GuestRip);
    USHORT fl = blk ? blk->Flags : 0;
    JitReleaseLock();
    if (OutHasMemWrite) *OutHasMemWrite = (fl & 0x8000u) != 0;
    return fl & 0x7FFFu;
}

VOID EmuJitGetStats(PULONG OutBlocks, PSIZE_T OutArenaUsed)
{
    if (OutBlocks) *OutBlocks = JitBlockCnt;
    if (OutArenaUsed) *OutArenaUsed = JitArenaUsed;
}

VOID EmuJitInvalidateRange(ULONG64 Base, SIZE_T Size)
{
    if (!__atomic_load_n(&JitReady, __ATOMIC_ACQUIRE) || Size == 0)
        return;

    ULONG64 End = (Base + Size < Base) ? ~0ULL : (Base + Size);
    /* Fast lock-free O(1) rejection for heap/stack pages that never held compiled code */
    if (Size <= (4u * 1024u * 1024u) && !JitBloomMayContainRange(Base, End))
        return;

    JitAcquireLock();
    BOOLEAN Hit = FALSE;
    for (ULONG i = 0; i < JitBlockCnt; ++i)
    {
        EMU_JIT_BLOCK *b = &JitBlocks[i];
        if (b->Epoch != 0 &&
            b->GuestRip < End && (b->GuestRip + b->GuestLen) > Base)
        {
            b->Epoch = 0;
            Hit = TRUE;
        }
    }
    if (Hit)
    {
        /* Bump epoch so per-thread L1 caches flush stale entries; keep all other blocks compiled! */
        __atomic_add_fetch(&JitEpoch, 1, __ATOMIC_SEQ_CST);
        EmuJitImb();
    }
    JitReleaseLock();
}

BOOLEAN EmuJitIsCodeAddress(ULONG64 NativePc)
{
    if (!__atomic_load_n(&JitReady, __ATOMIC_ACQUIRE))
        return FALSE;
    return NativePc >= (ULONG64)(ULONG_PTR)JitArenaBase &&
           NativePc <  (ULONG64)(ULONG_PTR)JitArenaEnd;
}

BOOLEAN EmuJitResolveFaultRip(ULONG64 NativePc, PULONG64 OutGuestRip)
{
    if (!EmuJitIsCodeAddress(NativePc))
        return FALSE;

    /* Binary search JitBlocks (Code pointers are monotonically increasing in arena) */
    ULONG lo = 0, hi = JitBlockCnt;
    while (lo < hi)
    {
        ULONG mid = lo + ((hi - lo) >> 1);
        ULONG64 bStart = (ULONG64)(ULONG_PTR)JitBlocks[mid].Code;
        ULONG64 bEnd   = bStart + (ULONG64)JitBlocks[mid].CodeWords * 4u;
        if (NativePc < bStart)
            hi = mid;
        else if (NativePc >= bEnd)
            lo = mid + 1;
        else
        {
            EMU_JIT_BLOCK *b = &JitBlocks[mid];
            ULONG off = (ULONG)((NativePc - bStart) >> 2);
            USHORT guestOff = 0;
            for (USHORT i = 0; i < b->PcMapCount; ++i)
            {
                if (b->PcMap[i].HostOff <= off)
                    guestOff = b->PcMap[i].GuestOff;
                else
                    break;
            }
            *OutGuestRip = b->GuestRip + guestOff;
            return TRUE;
        }
    }
    return FALSE;
}

/* Stage 0 self-test: emit a tiny EV67 function that sets Cpu->Regs.Gpr[0] = Gpr[1] + Gpr[2] and returns 0x123456789ABCDEF0 */
BOOLEAN EmuJitSelfTest(VOID)
{
    if (!__atomic_load_n(&JitReady, __ATOMIC_ACQUIRE))
        return FALSE;

    ULONG testCode[32];
    EV67_BUF B = { testCode, 0, RTL_NUMBER_OF(testCode), FALSE };
    /* Verify pinned hot GPRs: $s4 (RAX) = $s5 (RCX) + $fp (RDX) */
    EmitADDQ(&B, JIT_REG_RCX, JIT_REG_RDX, JIT_REG_RAX);
    EmitImm64(&B, A_V0, 0x123456789ABCDEF0ULL, A_T3);
    EmitRET(&B, A_ZERO, A_RA);

    JitAcquireLock();
    ULONG *dst = (ULONG *)(JitArenaBase + JitArenaUsed);
    memcpy(dst, testCode, B.Count * 4u);
    JitArenaUsed += ((SIZE_T)B.Count * 4u + 15u) & ~(SIZE_T)15u;
    EmuJitImb();
    JitReleaseLock();

    ULONG64 fakeCpu[32];
    RtlZeroMemory(fakeCpu, sizeof(fakeCpu));
    fakeCpu[1] = 100;
    fakeCpu[2] = 234;
    ULONG64 ret = EmuJitEnter(fakeCpu, dst, NULL);
    BOOLEAN ok = (fakeCpu[0] == 334 && ret == 0x123456789ABCDEF0ULL);
    DbgPrint("AMD64EMU-JIT: Stage 0 self-test %s (rax=%llu ret=%p)\n",
             ok ? "PASS" : "FAIL", (unsigned long long)fakeCpu[0], (PVOID)(ULONG_PTR)ret);
    return ok;
}
