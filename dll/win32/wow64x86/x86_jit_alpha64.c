/*
 * PROJECT:     LiberNT WoW64 x86-32 CPU backend for Alpha64
 * LICENSE:     LGPL-2.1-or-later
 * PURPOSE:     EV67 Tier 1 JIT compiler for Win32 x86 (ZERO_BASE_32, FS:/TEB32,
 *              16-way SMP thread-local 4 MB arenas, BTCpuNotify* epoch invalidation,
 *              LL/SC LOCK atomics, EV67 MVI MMX, FIX SSE/SSE2 scalar FP, and PC_MAP SEH).
 */

#define WIN32_NO_STATUS
#define NTOS_MODE_USER
#include <windef.h>
#include <winbase.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#include <ndk/ntndk.h>
#include <string.h>
#include "x86_jit.h"
#include "../../../sdk/lib/x86jit/alpha64_emit.h"

#if defined(_M_ALPHA64) || defined(__alpha__)
NTSYSAPI BOOLEAN NTAPI RtlAddFunctionTable(PRUNTIME_FUNCTION FunctionTable, ULONG EntryCount, ULONG64 BaseAddress);
NTSYSAPI BOOLEAN NTAPI RtlDeleteFunctionTable(PRUNTIME_FUNCTION FunctionTable);
#endif

/* =========================================================================
 * Constants & Shared SMP Invalidation Ring
 * ========================================================================= */
#define W64J_ARENA_SIZE        (4U * 1024U * 1024U) /* 4 MB direct-branch arena */
#define W64J_HASH_ENTRIES      65536U               /* 64K * 32B = 2 MB */
#define W64J_PROMOTE_THRESHOLD 4U
#define W64J_UNCOMPILABLE      ((PVOID)(ULONG_PTR)1)
#define W64J_PCMAP_MAX         65536U               /* 64K * 8B = 512 KB PC_MAP side table */
#define W64J_RANGE_LOG_SIZE    256U

#define W64J_FLAG_NONE         0U
#define W64J_FLAG_ADD          1U
#define W64J_FLAG_SUB          2U
#define W64J_FLAG_LOGIC        3U
#define W64J_FLAG_INC          4U
#define W64J_FLAG_DEC          5U
#define W64J_FLAG_SHL          6U
#define W64J_FLAG_SHR          7U
#define W64J_FLAG_SAR          8U
#define W64J_FLAG_SAVED_CF     (1ULL << 16)
#define W64J_FLAG_HAS_SAVED_CF (1ULL << 17)

typedef struct _W64J_RANGE_ENTRY
{
    ULONG Start;
    ULONG End;
    LONG  Epoch;
} W64J_RANGE_ENTRY;

static volatile LONG     g_W64jGlobalEpoch = 0;
static volatile LONG     g_W64jLogHead = 0;
static W64J_RANGE_ENTRY  g_W64jRangeLog[W64J_RANGE_LOG_SIZE];
static BOOLEAN           g_W64jHasBwx = TRUE;
static BOOLEAN           g_W64jHasFix = TRUE;
static BOOLEAN           g_W64jHasCix = TRUE;
static BOOLEAN           g_W64jHasMvi = TRUE;

/* Compact Global Data Pointer (GDP) addressed via s0 ($9) in Tier 1 JIT */
typedef struct _W64J_GDP
{
    ULONG64 FsBase;      /* +0x00 (pinned in s1) */
    ULONG64 BopAddr;     /* +0x08 (pinned in t7) */
    ULONG64 HashTable;   /* +0x10 (pinned in t8) */
    ULONG64 Eax;         /* +0x18 */
    ULONG64 Ecx;         /* +0x20 */
    ULONG64 Edx;         /* +0x28 */
    ULONG64 Ebx;         /* +0x30 */
    ULONG64 Esp;         /* +0x38 */
    ULONG64 Ebp;         /* +0x40 */
    ULONG64 Esi;         /* +0x48 */
    ULONG64 Edi;         /* +0x50 */
    ULONG64 NextIp;      /* +0x58 */
    ULONG64 Flags;       /* +0x60 */
    ULONG64 LazyOp;      /* +0x68 */
    ULONG64 LazyRes;     /* +0x70 */
    ULONG64 LazyA;       /* +0x78 */
    ULONG64 LazyB;       /* +0x80 */
    ULONG64 SliceCount;  /* +0x88 */
    ULONG64 InstrsRan;   /* +0x90 */
    ULONG64 ExitTramp;   /* +0x98 */
    ULONG64 Mm[8];       /* +0xA0: MM0..MM7 (MM0..MM2 pinned in a4/a5/pv) */
    ULONG64 MmxState;    /* +0xE0: 0=none, 1=MMX active, 2=EMMS */
    ULONG64 Mask7F;      /* +0xE8 */
    ULONG64 Mask80;      /* +0xF0 */
    ULONG64 Mask7FFF;    /* +0xF8 */
    ULONG64 Mask8000;    /* +0x100 */
    ULONG64 Mask00FF;    /* +0x108 */
    ULONG64 Xmm[16];     /* +0x110: 8 x 128-bit XMM0..XMM7 */
    ULONG64 XmmDirty;    /* +0x190 */
    ULONG64 RsbGuest[8]; /* +0x198: Shadow RSB guest return EIPs */
    ULONG64 RsbHost[8];  /* +0x1D8: Shadow RSB host Alpha64 return PCs */
    ULONG64 RsbIdx;      /* +0x218 */
    ULONG64 GenShifted;  /* +0x220: (ULONG64)Generation << 32 for 1-insn 64-bit hash tag match */
} W64J_GDP;

typedef struct _W64J_HASH_ENTRY
{
    ULONG   GuestEip;    /* +0x00 */
    ULONG   Generation;  /* +0x04 */
    PVOID   NativeCode;  /* +0x08 */
    USHORT  GuestBytes;  /* +0x10 */
    USHORT  GuestInstrs; /* +0x12 */
    ULONG   PcMapStart;  /* +0x14 */
    USHORT  PcMapCount;  /* +0x18 */
    USHORT  Pad0;        /* +0x1A */
    ULONG   ExecCount;   /* +0x1C */
} W64J_HASH_ENTRY;

C_ASSERT(sizeof(W64J_HASH_ENTRY) == 32);

typedef struct _W64J_PCMAP_ENTRY
{
    ULONG AlphaOff; /* byte offset from ArenaBase */
    ULONG GuestEip; /* exact x86 EIP of instruction */
} W64J_PCMAP_ENTRY;

typedef struct _W64J_THREAD_CTX
{
    PUCHAR            ArenaBase;
    ULONG             ArenaUsed;
    ULONG             ArenaSize;
    ULONG             TrampolineBytes;
    PVOID             EnterTrampoline;
    PVOID             IndirectDispatchTrampoline;
    PVOID             ExitTrampoline;
#if defined(_M_ALPHA64) || defined(__alpha__)
    RUNTIME_FUNCTION  ArenaFuncEntry;
    BOOLEAN           FuncTableRegistered;
#endif
    W64J_HASH_ENTRY  *HashTable;
    USHORT           *HotCount;
    W64J_PCMAP_ENTRY *PcMap;
    ULONG             PcMapUsed;
    ULONG             Generation;
    LONG              SeenEpoch;
    W64J_GDP          Gdp;
    /* Stats */
    ULONG64           BlocksCompiled;
    ULONG64           BlockExecs;
    ULONG64           JitInstrs;
    ULONG64           FaultsRecovered;
} W64J_THREAD_CTX;

typedef ULONG64 (*W64J_ENTER_FN)(W64J_GDP *Gdp, PVOID BlockCode);

static const ULONG g_RegMap[8] = {
    REG_S2, REG_S3, REG_S4, REG_S5, REG_T0, REG_T1, REG_T2, REG_T3
};

static __inline ULONG W64jHash(ULONG Eip)
{
    return (Eip ^ (Eip >> 16)) & (W64J_HASH_ENTRIES - 1);
}

static UCHAR Parity8(UCHAR v)
{
    v ^= v >> 4; v ^= v >> 2; v ^= v >> 1;
    return (UCHAR)((~v) & 1);
}

/* =========================================================================
 * Lazy-EFLAGS Materializer (Exact x86 8/16/32-bit flags)
 * ========================================================================= */
static VOID W64jMaterializeFlags(W64J_GDP *Gdp)
{
    ULONG64 opWord = Gdp->LazyOp;
    ULONG opKind   = (ULONG)((opWord >> 8) & 0x7F);
    ULONG width    = (ULONG)(opWord & 0xFF);
    ULONG64 res    = Gdp->LazyRes;
    ULONG64 a      = Gdp->LazyA;
    ULONG64 b      = Gdp->LazyB;
    ULONG64 flags  = Gdp->Flags;

    if (opKind == W64J_FLAG_NONE)
    {
        if (opWord & W64J_FLAG_HAS_SAVED_CF)
        {
            if (opWord & W64J_FLAG_SAVED_CF) flags |= 1ULL;
            else flags &= ~1ULL;
            Gdp->Flags = flags;
        }
        return;
    }

    ULONG64 mask    = (width == 8) ? 0xFFULL : (width == 16) ? 0xFFFFULL : 0xFFFFFFFFULL;
    ULONG64 signBit = 1ULL << (width - 1);
    ULONG64 r       = res & mask;
    ULONG64 oldCf   = flags & 1ULL;
    ULONG64 oldAf   = flags & 0x10ULL;

    flags &= ~(0x0001ULL | 0x0004ULL | 0x0010ULL | 0x0040ULL | 0x0080ULL | 0x0800ULL);
    if (r == 0) flags |= 0x0040ULL;
    if (r & signBit) flags |= 0x0080ULL;
    if (Parity8((UCHAR)r)) flags |= 0x0004ULL;

    switch (opKind)
    {
        case W64J_FLAG_ADD:
            if ((res >> width) & 1ULL) flags |= 1ULL;
            if ((a ^ b ^ res) & 0x10ULL) flags |= 0x10ULL;
            if (((a ^ res) & (b ^ res)) & signBit) flags |= 0x0800ULL;
            break;
        case W64J_FLAG_SUB:
            if ((res >> width) & 1ULL) flags |= 1ULL;
            if ((a ^ b ^ res) & 0x10ULL) flags |= 0x10ULL;
            if (((a ^ b) & (a ^ res)) & signBit) flags |= 0x0800ULL;
            break;
        case W64J_FLAG_LOGIC:
            flags |= oldAf;
            break;
        case W64J_FLAG_INC:
            flags |= oldCf;
            if ((a ^ 1ULL ^ res) & 0x10ULL) flags |= 0x10ULL;
            if (r == signBit) flags |= 0x0800ULL;
            break;
        case W64J_FLAG_DEC:
            flags |= oldCf;
            if ((a ^ 1ULL ^ res) & 0x10ULL) flags |= 0x10ULL;
            if ((a & mask) == signBit) flags |= 0x0800ULL;
            break;
        case W64J_FLAG_SHL:
            if (b > 0)
            {
                if (b <= width && ((a >> (width - b)) & 1ULL)) flags |= 1ULL;
                if (b == 1 && (((r & signBit) != 0) != ((flags & 1ULL) != 0))) flags |= 0x0800ULL;
            }
            flags |= oldAf;
            break;
        case W64J_FLAG_SHR:
            if (b > 0)
            {
                if (b <= width && ((a >> (b - 1)) & 1ULL)) flags |= 1ULL;
                if (b == 1 && (a & signBit)) flags |= 0x0800ULL;
            }
            flags |= oldAf;
            break;
        case W64J_FLAG_SAR:
            if (b > 0)
            {
                ULONG64 cfBit = (b <= width) ? ((a >> (b - 1)) & 1ULL) : ((a & signBit) ? 1ULL : 0ULL);
                if (cfBit) flags |= 1ULL;
            }
            flags |= oldAf;
            break;
        default:
            break;
    }

    if (opWord & W64J_FLAG_HAS_SAVED_CF)
    {
        flags &= ~1ULL;
        if (opWord & W64J_FLAG_SAVED_CF) flags |= 1ULL;
    }
    Gdp->Flags  = flags;
    Gdp->LazyOp = W64J_FLAG_NONE;
}

/* =========================================================================
 * Shared Enter / Exit Trampolines (Alpha64 ABI + SEH Unwind Safe)
 * ========================================================================= */
static VOID W64jEmitTrampolines(W64J_THREAD_CTX *J)
{
    ALPHA_EMIT em = { (ULONG *)J->ArenaBase, 0, 256, FALSE };

    J->EnterTrampoline = (PVOID)em.Code;
    /* Standard Alpha64 prologue (72 bytes, 16-byte aligned; matches RUNTIME_FUNCTION) */
    EmitLDA(&em, REG_SP, -64, REG_SP);
    EmitSTQ(&em, REG_RA,  0, REG_SP);
    EmitSTQ(&em, REG_FP,  8, REG_SP);
    EmitSTQ(&em, REG_S0, 16, REG_SP);
    EmitSTQ(&em, REG_S1, 24, REG_SP);
    EmitSTQ(&em, REG_S2, 32, REG_SP);
    EmitSTQ(&em, REG_S3, 40, REG_SP);
    EmitSTQ(&em, REG_S4, 48, REG_SP);
    EmitSTQ(&em, REG_S5, 56, REG_SP);

    EmitMOV(&em, REG_A0, REG_S0); /* s0 = Gdp */
    EmitLDQ(&em, REG_S1, (SHORT)FIELD_OFFSET(W64J_GDP, FsBase),    REG_S0);
    EmitLDQ(&em, REG_T7, (SHORT)FIELD_OFFSET(W64J_GDP, BopAddr),   REG_S0);
    EmitLDQ(&em, REG_T8, (SHORT)FIELD_OFFSET(W64J_GDP, HashTable), REG_S0);
    EmitLDQ(&em, REG_S2, (SHORT)FIELD_OFFSET(W64J_GDP, Eax),       REG_S0);
    EmitLDQ(&em, REG_S3, (SHORT)FIELD_OFFSET(W64J_GDP, Ecx),       REG_S0);
    EmitLDQ(&em, REG_S4, (SHORT)FIELD_OFFSET(W64J_GDP, Edx),       REG_S0);
    EmitLDQ(&em, REG_S5, (SHORT)FIELD_OFFSET(W64J_GDP, Ebx),       REG_S0);
    EmitLDQ(&em, REG_T0, (SHORT)FIELD_OFFSET(W64J_GDP, Esp),       REG_S0);
    EmitLDQ(&em, REG_T1, (SHORT)FIELD_OFFSET(W64J_GDP, Ebp),       REG_S0);
    EmitLDQ(&em, REG_T2, (SHORT)FIELD_OFFSET(W64J_GDP, Esi),       REG_S0);
    EmitLDQ(&em, REG_T3, (SHORT)FIELD_OFFSET(W64J_GDP, Edi),       REG_S0);
    EmitLDQ(&em, REG_A4, (SHORT)(FIELD_OFFSET(W64J_GDP, Mm) +  0), REG_S0);
    EmitLDQ(&em, REG_A5, (SHORT)(FIELD_OFFSET(W64J_GDP, Mm) +  8), REG_S0);
    EmitLDQ(&em, REG_PV, (SHORT)(FIELD_OFFSET(W64J_GDP, Mm) + 16), REG_S0);

    /* Seed LazyFlags: t5 = (ZF == 0) ? 1 : 0; t4 = HAS_SAVED_CF | (CF << 16) */
    EmitLDQ(&em, REG_T9, (SHORT)FIELD_OFFSET(W64J_GDP, Flags), REG_S0);
    EmitAND_I(&em, REG_T9, 0x40, REG_T5);
    EmitCMPEQ_I(&em, REG_T5, 0, REG_T5);
    EmitAND_I(&em, REG_T9, 1, REG_T9);
    EmitSLL_I(&em, REG_T9, 16, REG_T4);
    EmitLDA(&em, REG_T9, 2, REG_ZERO);
    EmitSLL_I(&em, REG_T9, 16, REG_T9);
    EmitBIS(&em, REG_T4, REG_T9, REG_T4);

    EmitLDQ(&em, REG_A2, (SHORT)FIELD_OFFSET(W64J_GDP, SliceCount), REG_S0);
    EmitMOV(&em, REG_ZERO, REG_A3);
    EmitLDQ(&em, REG_RA, (SHORT)FIELD_OFFSET(W64J_GDP, ExitTramp), REG_S0);
    EmitJMP(&em, REG_ZERO, REG_A1);

    /* Shared IndirectDispatchTrampoline: expects NextIp in REG_T9!
     * Resolves RET, CALL [IAT], JMP [mem], and late-compiled targets directly in-JIT
     * via the 64K hash table (t8) without exiting to C; falls straight through to
     * ExitTrampoline on miss or slice expiry! Preserves ALL GPRs, LazyFlags (t4..t6),
     * FsBase (s1), and pinned MM0..MM2 (a4/a5/pv)! */
    while ((em.Count & 3) != 0) EmitRaw(&em, 0x47FF041FU);
    J->IndirectDispatchTrampoline = (PVOID)(em.Code + em.Count);

    EmitZAPNOT_I(&em, REG_T9, 0x0F, REG_T9);
    EmitSUBQ_I(&em, REG_A2, 1, REG_A2);
    ULONG brMiss1 = em.Count;
    EmitBEQ(&em, REG_A2, 0);
    EmitSRL_I(&em, REG_T9, 16, REG_T10);
    EmitXOR(&em, REG_T9, REG_T10, REG_T10);
    EmitZAPNOT_I(&em, REG_T10, 0x03, REG_T10); /* hIdx = (eip ^ (eip>>16)) & 0xFFFF */
    EmitSLL_I(&em, REG_T10, 5, REG_T10);       /* hIdx * 32 */
    EmitADDQ(&em, REG_T8, REG_T10, REG_T10);   /* &HashTable[hIdx] */
    EmitLDQ(&em, REG_T11, 0, REG_T10);         /* { GuestEip (lo32), Generation (hi32) } */
    EmitLDQ(&em, REG_A0, (SHORT)FIELD_OFFSET(W64J_GDP, GenShifted), REG_S0);
    EmitBIS(&em, REG_T9, REG_A0, REG_A0);      /* expected 64-bit tag */
    EmitCMPEQ(&em, REG_T11, REG_A0, REG_A1);
    ULONG brMiss2 = em.Count;
    EmitBEQ(&em, REG_A1, 0);
    EmitLDQ(&em, REG_V0, 8, REG_T10);          /* ent->NativeCode */
    EmitRaw(&em, EncOpLit(0x10, REG_V0, 1, 0x3D, REG_A1)); /* cmpule v0, 1, a1 (NULL or UNCOMPILABLE) */
    ULONG brMiss3 = em.Count;
    EmitBNE(&em, REG_A1, 0);
    EmitJMP(&em, REG_ZERO, REG_V0);            /* HIT! Jump straight to target block! */

    /* Shared ExitTrampoline: expects NextIp in REG_T9 */
    while ((em.Count & 3) != 0) EmitRaw(&em, 0x47FF041FU);
    J->ExitTrampoline = (PVOID)(em.Code + em.Count);
    em.Code[brMiss1] = EncBr(0x39, REG_A2, (LONG)(em.Count - brMiss1 - 1));
    em.Code[brMiss2] = EncBr(0x39, REG_A1, (LONG)(em.Count - brMiss2 - 1));
    em.Code[brMiss3] = EncBr(0x3D, REG_A1, (LONG)(em.Count - brMiss3 - 1));

    EmitZAPNOT_I(&em, REG_T9, 0x0F, REG_T9);
    EmitSTQ(&em, REG_T9, (SHORT)FIELD_OFFSET(W64J_GDP, NextIp),    REG_S0);
    EmitSTQ(&em, REG_S2, (SHORT)FIELD_OFFSET(W64J_GDP, Eax),       REG_S0);
    EmitSTQ(&em, REG_S3, (SHORT)FIELD_OFFSET(W64J_GDP, Ecx),       REG_S0);
    EmitSTQ(&em, REG_S4, (SHORT)FIELD_OFFSET(W64J_GDP, Edx),       REG_S0);
    EmitSTQ(&em, REG_S5, (SHORT)FIELD_OFFSET(W64J_GDP, Ebx),       REG_S0);
    EmitSTQ(&em, REG_T0, (SHORT)FIELD_OFFSET(W64J_GDP, Esp),       REG_S0);
    EmitSTQ(&em, REG_T1, (SHORT)FIELD_OFFSET(W64J_GDP, Ebp),       REG_S0);
    EmitSTQ(&em, REG_T2, (SHORT)FIELD_OFFSET(W64J_GDP, Esi),       REG_S0);
    EmitSTQ(&em, REG_T3, (SHORT)FIELD_OFFSET(W64J_GDP, Edi),       REG_S0);
    EmitSTQ(&em, REG_A4, (SHORT)(FIELD_OFFSET(W64J_GDP, Mm) +  0), REG_S0);
    EmitSTQ(&em, REG_A5, (SHORT)(FIELD_OFFSET(W64J_GDP, Mm) +  8), REG_S0);
    EmitSTQ(&em, REG_PV, (SHORT)(FIELD_OFFSET(W64J_GDP, Mm) + 16), REG_S0);
    EmitSTQ(&em, REG_T4, (SHORT)FIELD_OFFSET(W64J_GDP, LazyOp),    REG_S0);
    EmitSTQ(&em, REG_T5, (SHORT)FIELD_OFFSET(W64J_GDP, LazyRes),   REG_S0);
    EmitSTQ(&em, REG_T6, (SHORT)FIELD_OFFSET(W64J_GDP, LazyA),     REG_S0);
    EmitSTQ(&em, REG_A3, (SHORT)FIELD_OFFSET(W64J_GDP, InstrsRan), REG_S0);

    EmitMOV(&em, REG_A3, REG_V0);
    EmitLDQ(&em, REG_RA,  0, REG_SP);
    EmitLDQ(&em, REG_FP,  8, REG_SP);
    EmitLDQ(&em, REG_S0, 16, REG_SP);
    EmitLDQ(&em, REG_S1, 24, REG_SP);
    EmitLDQ(&em, REG_S2, 32, REG_SP);
    EmitLDQ(&em, REG_S3, 40, REG_SP);
    EmitLDQ(&em, REG_S4, 48, REG_SP);
    EmitLDQ(&em, REG_S5, 56, REG_SP);
    EmitLDA(&em, REG_SP, 64, REG_SP);
    EmitRET(&em, REG_ZERO, REG_RA);

    J->TrampolineBytes = (em.Count * 4 + 15) & ~15U;
    J->ArenaUsed = J->TrampolineBytes;
    AlphaMemoryBarrier();
    AlphaImb();
}

/* =========================================================================
 * Emit Helpers (ZERO_BASE_32 + SIB + FS: + MMX + SSE/SSE2 + LL/SC)
 * ========================================================================= */
static __inline VOID EmitWr32(ALPHA_EMIT *E, ULONG Dst, ULONG Val)
{
    EmitZAPNOT_I(E, Val, 0x0F, Dst);
}

static VOID EmitRd8(ALPHA_EMIT *E, UCHAR Reg8, ULONG Dst)
{
    if (Reg8 < 4)
        EmitZAPNOT_I(E, g_RegMap[Reg8], 0x01, Dst);
    else
    {
        EmitSRL_I(E, g_RegMap[Reg8 - 4], 8, Dst);
        EmitZAPNOT_I(E, Dst, 0x01, Dst);
    }
}

static VOID EmitWr8(ALPHA_EMIT *E, UCHAR Reg8, ULONG Val)
{
    if (Reg8 < 4)
    {
        EmitZAP_I(E, g_RegMap[Reg8], 0x01, g_RegMap[Reg8]);
        EmitZAPNOT_I(E, Val, 0x01, REG_T11);
        EmitBIS(E, g_RegMap[Reg8], REG_T11, g_RegMap[Reg8]);
    }
    else
    {
        ULONG r = g_RegMap[Reg8 - 4];
        EmitZAP_I(E, r, 0x02, r);
        EmitZAPNOT_I(E, Val, 0x01, REG_T11);
        EmitSLL_I(E, REG_T11, 8, REG_T11);
        EmitBIS(E, r, REG_T11, r);
    }
}

static VOID EmitChain32(ALPHA_EMIT *E, W64J_THREAD_CTX *J, ULONG TargetEip,
                        ULONG LoopTop, ULONG StartEip, UCHAR MmxSt, UCHAR XmmSt);

/* Emit Jcc (cond 0..15) if provably exact from LazyFlags; returns TRUE if emitted */
static BOOLEAN EmitJcc32(ALPHA_EMIT *E, W64J_THREAD_CTX *J, UCHAR Cond,
                         ULONG TargEip, ULONG FallEip, ULONG LoopTop, ULONG StartEip,
                         UCHAR MmxSt, UCHAR XmmSt, USHORT Instrs, UCHAR LastOp, UCHAR LastW)
{
    ULONG brFall;
    UCHAR fallOp = 0x39; /* BEQ default */

    if (Cond == 0x4 || Cond == 0x5) /* JZ / JNZ */
    {
        EmitADDQ_I(E, REG_A3, (UCHAR)Instrs, REG_A3);
        EmitZAPNOT_I(E, REG_T5, (LastW == 8) ? 0x01 : 0x0F, REG_T9);
        brFall = E->Count;
        fallOp = (Cond == 0x4) ? 0x3D : 0x39;
        if (Cond == 0x4) EmitBNE(E, REG_T9, 0); else EmitBEQ(E, REG_T9, 0);
    }
    else if ((Cond == 0x8 || Cond == 0x9) && LastOp != W64J_FLAG_NONE && LastW == 32) /* JS / JNS */
    {
        EmitADDQ_I(E, REG_A3, (UCHAR)Instrs, REG_A3);
        EmitSRL_I(E, REG_T5, 31, REG_T9);
        EmitAND_I(E, REG_T9, 1, REG_T9);
        brFall = E->Count;
        fallOp = (Cond == 0x8) ? 0x39 : 0x3D;
        if (Cond == 0x8) EmitBEQ(E, REG_T9, 0); else EmitBNE(E, REG_T9, 0);
    }
    else if ((Cond == 0x2 || Cond == 0x3 || Cond == 0x6 || Cond == 0x7 ||
              Cond == 0xC || Cond == 0xD || Cond == 0xE || Cond == 0xF) &&
             LastOp == W64J_FLAG_SUB && (LastW == 32 || LastW == 8))
    {
        /* Exact unsigned/signed comparison directly from CMP/SUB operands (t6 = a, LazyB = b)! */
        EmitADDQ_I(E, REG_A3, (UCHAR)Instrs, REG_A3);
        EmitLDQ(E, REG_T10, (SHORT)FIELD_OFFSET(W64J_GDP, LazyB), REG_S0);
        if (Cond == 0x2 || Cond == 0x3) /* JB / JAE: a <u b */
        {
            EmitCMPULT(E, REG_T6, REG_T10, REG_T9);
            fallOp = (Cond == 0x2) ? 0x39 : 0x3D;
        }
        else if (Cond == 0x6 || Cond == 0x7) /* JBE / JA: a <=u b */
        {
            EmitCMPULE(E, REG_T6, REG_T10, REG_T9);
            fallOp = (Cond == 0x6) ? 0x39 : 0x3D;
        }
        else /* Signed JL/JGE/JLE/JG */
        {
            if (LastW == 32)
            {
                EmitADDL(E, REG_T6,  REG_ZERO, REG_T9);
                EmitADDL(E, REG_T10, REG_ZERO, REG_T11);
            }
            else
            {
                EmitSEXTB(E, REG_T6,  REG_T9);
                EmitSEXTB(E, REG_T10, REG_T11);
            }
            if (Cond == 0xC || Cond == 0xD) { EmitCMPLT(E, REG_T9, REG_T11, REG_T9); fallOp = (Cond == 0xC) ? 0x39 : 0x3D; }
            else                            { EmitCMPLE(E, REG_T9, REG_T11, REG_T9); fallOp = (Cond == 0xE) ? 0x39 : 0x3D; }
        }
        brFall = E->Count;
        EmitRaw(E, EncBr(fallOp, REG_T9, 0));
    }
    else
    {
        return FALSE;
    }

    EmitChain32(E, J, TargEip, LoopTop, StartEip, MmxSt, XmmSt);
    E->Code[brFall] = EncBr(fallOp, REG_T9, (LONG)(E->Count - brFall - 1));
    EmitChain32(E, J, FallEip, LoopTop, StartEip, MmxSt, XmmSt);
    return TRUE;
}

static __inline ULONG MmxPin(ULONG Idx)
{
    if (Idx == 0) return REG_A4;
    if (Idx == 1) return REG_A5;
    if (Idx == 2) return REG_PV;
    return 0xFFU;
}

static __inline ULONG EmitMmxRd(ALPHA_EMIT *E, ULONG Idx, ULONG Scratch)
{
    ULONG p = MmxPin(Idx);
    if (p != 0xFFU) return p;
    EmitLDQ(E, Scratch, (SHORT)(FIELD_OFFSET(W64J_GDP, Mm) + Idx * 8), REG_S0);
    return Scratch;
}

static __inline VOID EmitMmxWr(ALPHA_EMIT *E, ULONG Idx, ULONG Val)
{
    ULONG p = MmxPin(Idx);
    if (p != 0xFFU) { if (Val != p) EmitMOV(E, Val, p); }
    else EmitSTQ(E, Val, (SHORT)(FIELD_OFFSET(W64J_GDP, Mm) + Idx * 8), REG_S0);
}

static VOID EmitFlushMeta(ALPHA_EMIT *E, UCHAR MmxSt, UCHAR XmmSt)
{
    if (MmxSt)
    {
        EmitLDA(E, REG_T11, (SHORT)MmxSt, REG_ZERO);
        EmitSTQ(E, REG_T11, (SHORT)FIELD_OFFSET(W64J_GDP, MmxState), REG_S0);
    }
    if (XmmSt)
    {
        EmitLDA(E, REG_T11, 1, REG_ZERO);
        EmitSTQ(E, REG_T11, (SHORT)FIELD_OFFSET(W64J_GDP, XmmDirty), REG_S0);
    }
}

static VOID EmitIndirectDispatch(ALPHA_EMIT *E, W64J_THREAD_CTX *J, UCHAR MmxSt, UCHAR XmmSt)
{
    EmitFlushMeta(E, MmxSt, XmmSt);
    LONG_PTR diff = ((ULONG *)J->IndirectDispatchTrampoline - (E->Code + E->Count + 1));
    if (diff >= -0xFFFFF && diff <= 0xFFFFF)
        EmitBR(E, REG_ZERO, (LONG)diff);
    else
        EmitJMP(E, REG_ZERO, REG_RA);
}

static VOID EmitExit32(ALPHA_EMIT *E, ULONG NextEip, UCHAR MmxSt, UCHAR XmmSt)
{
    EmitFlushMeta(E, MmxSt, XmmSt);
    EmitMovImm32(E, REG_T9, NextEip);
    EmitJMP(E, REG_ZERO, REG_RA);
}

static VOID EmitChain32(ALPHA_EMIT *E, W64J_THREAD_CTX *J, ULONG TargetEip,
                        ULONG LoopTop, ULONG StartEip, UCHAR MmxSt, UCHAR XmmSt)
{
    if (TargetEip == StartEip)
    {
        EmitSUBQ_I(E, REG_A2, 1, REG_A2);
        EmitBNE(E, REG_A2, (LONG)(LoopTop - E->Count - 1));
        EmitExit32(E, TargetEip, MmxSt, XmmSt);
        return;
    }
    W64J_HASH_ENTRY *te = &J->HashTable[W64jHash(TargetEip)];
    if (te->NativeCode != NULL && te->NativeCode != W64J_UNCOMPILABLE &&
        te->GuestEip == TargetEip && te->Generation == J->Generation)
    {
        LONG extra = (MmxSt ? 2 : 0) + (XmmSt ? 2 : 0);
        LONG_PTR diff = ((ULONG *)te->NativeCode - (E->Code + E->Count + 2 + extra));
        if (diff >= -0xFFFFF && diff <= 0xFFFFF)
        {
            EmitFlushMeta(E, MmxSt, XmmSt);
            EmitSUBQ_I(E, REG_A2, 1, REG_A2);
            ULONG brSlice = E->Count;
            EmitBEQ(E, REG_A2, 0);
            EmitBR(E, REG_ZERO, (LONG)(diff - 1));
            E->Code[brSlice] = EncBr(0x39, REG_A2, (LONG)(E->Count - brSlice - 1));
            EmitExit32(E, TargetEip, 0, 0);
            return;
        }
    }
    /* Route uncompiled targets through IndirectDispatchTrampoline so they automatically
     * chain in-JIT as soon as TargetEip warms up (zero backpatching needed)! */
    EmitMovImm32(E, REG_T9, TargetEip);
    EmitIndirectDispatch(E, J, MmxSt, XmmSt);
}

/* Full 32-bit ModR/M + SIB + FS: address decoder -> REG_T9 = flat 32-bit host addr */
static INT EmitDecodeAddr32(ALPHA_EMIT *E, ULONG DispEip, UCHAR Modrm, BOOLEAN UseFs)
{
    UCHAR mod = (Modrm >> 6) & 3;
    UCHAR rm  = Modrm & 7;
    INT extra = 0;

    if (rm == 4) /* SIB byte! */
    {
        UCHAR sib = *(const UCHAR *)(ULONG_PTR)DispEip;
        UCHAR scale = (sib >> 6) & 3;
        UCHAR idx   = (sib >> 3) & 7;
        UCHAR base  = sib & 7;
        extra = 1;

        if (mod == 0 && base == 5)
        {
            ULONG d32;
            memcpy(&d32, (const void *)(ULONG_PTR)(DispEip + 1), 4);
            EmitMovImm32(E, REG_T9, d32);
            extra += 4;
        }
        else
        {
            EmitMOV(E, g_RegMap[base], REG_T9);
        }

        if (idx != 4)
        {
            if (scale == 0) EmitADDQ(E, REG_T9, g_RegMap[idx], REG_T9);
            else
            {
                EmitSLL_I(E, g_RegMap[idx], scale, REG_T11);
                EmitADDQ(E, REG_T9, REG_T11, REG_T9);
            }
        }

        if (mod == 1)
        {
            CHAR d8 = *(const CHAR *)(ULONG_PTR)(DispEip + 1);
            if (d8 != 0) EmitLDA(E, REG_T9, (SHORT)d8, REG_T9);
            extra += 1;
        }
        else if (mod == 2)
        {
            ULONG d32;
            memcpy(&d32, (const void *)(ULONG_PTR)(DispEip + 1), 4);
            if (d32 != 0) { EmitMovImm32(E, REG_T11, d32); EmitADDQ(E, REG_T9, REG_T11, REG_T9); }
            extra += 4;
        }
    }
    else if (mod == 0 && rm == 5)
    {
        ULONG d32;
        memcpy(&d32, (const void *)(ULONG_PTR)DispEip, 4);
        EmitMovImm32(E, REG_T9, d32);
        extra = 4;
    }
    else
    {
        EmitMOV(E, g_RegMap[rm], REG_T9);
        if (mod == 1)
        {
            CHAR d8 = *(const CHAR *)(ULONG_PTR)DispEip;
            if (d8 != 0) EmitLDA(E, REG_T9, (SHORT)d8, REG_T9);
            extra = 1;
        }
        else if (mod == 2)
        {
            ULONG d32;
            memcpy(&d32, (const void *)(ULONG_PTR)DispEip, 4);
            if (d32 != 0) { EmitMovImm32(E, REG_T11, d32); EmitADDQ(E, REG_T9, REG_T11, REG_T9); }
            extra = 4;
        }
    }

    if (UseFs)
        EmitADDQ(E, REG_T9, REG_S1, REG_T9);
    EmitZAPNOT_I(E, REG_T9, 0x0F, REG_T9);
    return extra;
}

static VOID EmitAlu32(ALPHA_EMIT *E, UCHAR Alu, ULONG Dst, ULONG Src, BOOLEAN WriteBack)
{
    EmitZAPNOT_I(E, Dst, 0x0F, REG_T6);
    EmitZAPNOT_I(E, Src, 0x0F, REG_T10);
    EmitSTQ(E, REG_T10, (SHORT)FIELD_OFFSET(W64J_GDP, LazyB), REG_S0);
    switch (Alu)
    {
        case 0: EmitADDQ(E, REG_T6, REG_T10, REG_T5); EmitLDA(E, REG_T4, (SHORT)((W64J_FLAG_ADD << 8) | 32), REG_ZERO); break;
        case 1: EmitBIS (E, REG_T6, REG_T10, REG_T5); EmitLDA(E, REG_T4, (SHORT)((W64J_FLAG_LOGIC << 8) | 32), REG_ZERO); break;
        case 4: EmitAND (E, REG_T6, REG_T10, REG_T5); EmitLDA(E, REG_T4, (SHORT)((W64J_FLAG_LOGIC << 8) | 32), REG_ZERO); break;
        case 5:
        case 7: EmitSUBQ(E, REG_T6, REG_T10, REG_T5); EmitLDA(E, REG_T4, (SHORT)((W64J_FLAG_SUB << 8) | 32), REG_ZERO); break;
        case 6: EmitXOR (E, REG_T6, REG_T10, REG_T5); EmitLDA(E, REG_T4, (SHORT)((W64J_FLAG_LOGIC << 8) | 32), REG_ZERO); break;
        default: break;
    }
    if (WriteBack) EmitWr32(E, Dst, REG_T5);
}

static VOID RecordPcMap(W64J_THREAD_CTX *J, ALPHA_EMIT *E, ULONG BaseOff, ULONG GuestEip)
{
    if (J->PcMapUsed < W64J_PCMAP_MAX)
    {
        J->PcMap[J->PcMapUsed].AlphaOff = BaseOff + E->Count * 4;
        J->PcMap[J->PcMapUsed].GuestEip = GuestEip;
        J->PcMapUsed++;
    }
}

/* =========================================================================
 * Block Compiler (Win32 i686 + FS: + SIB + LOCK LL/SC + MMX/MVI + SSE/SSE2)
 * ========================================================================= */
static VOID W64jInvalidateAllLocal(W64J_THREAD_CTX *J)
{
    J->Generation++;
    if (J->Generation == 0)
    {
        RtlZeroMemory(J->HashTable, W64J_HASH_ENTRIES * sizeof(W64J_HASH_ENTRY));
        J->Generation = 1;
    }
    RtlZeroMemory(J->HotCount, W64J_HASH_ENTRIES * sizeof(USHORT));
    J->ArenaUsed = J->TrampolineBytes;
    J->PcMapUsed = 0;
}

static W64J_HASH_ENTRY *W64jCompileBlock(W64J_THREAD_CTX *J, ULONG StartEip, ULONG BopAddr)
{
    ULONG hIdx = W64jHash(StartEip);
    W64J_HASH_ENTRY *ent = &J->HashTable[hIdx];

    if (StartEip == BopAddr || StartEip < 0x10000U || StartEip >= 0x7FFF0000U)
        return NULL;

    if (J->ArenaUsed + 16384 > J->ArenaSize || J->PcMapUsed + 64 >= W64J_PCMAP_MAX)
        W64jInvalidateAllLocal(J);

    ULONG baseOff = J->ArenaUsed;
    ALPHA_EMIT em = { (ULONG *)(J->ArenaBase + baseOff), 0, (J->ArenaSize - baseOff) / 4, FALSE };
    ULONG pcMapStart = J->PcMapUsed;
    ULONG loopTop = 0;
    ULONG eip = StartEip;
    USHORT instrs = 0;
    BOOLEAN ended = FALSE;
    UCHAR mmxSt = 0, xmmSt = 0;
    UCHAR lastAluOp = W64J_FLAG_NONE, lastAluW = 32;

    while (!ended && instrs < 48 && em.Count + 64 < em.Capacity)
    {
        if (eip == BopAddr) break;
        UCHAR op = *(const UCHAR *)(ULONG_PTR)eip;
        BOOLEAN useFs = FALSE;
        BOOLEAN hasLock = FALSE;
        ULONG insnStart = eip;

        /* Handle FS: (0x64) and LOCK (0xF0) prefixes */
        if (op == 0x64) { useFs = TRUE; eip++; op = *(const UCHAR *)(ULONG_PTR)eip; }
        else if (op == 0xF0) { hasLock = TRUE; eip++; op = *(const UCHAR *)(ULONG_PTR)eip; }

        /* 0xF0 LOCK prefix: atomic LL/SC (XADD, CMPXCHG, INC/DEC) */
        if (hasLock)
        {
            if (op == 0x0F)
            {
                UCHAR op2 = *(const UCHAR *)(ULONG_PTR)(eip + 1);
                if (op2 == 0xC1 || op2 == 0xB1) /* LOCK XADD / LOCK CMPXCHG [mem], r32 */
                {
                    UCHAR modrm = *(const UCHAR *)(ULONG_PTR)(eip + 2);
                    if ((modrm & 0xC0) != 0xC0)
                    {
                        ULONG src = g_RegMap[(modrm >> 3) & 7];
                        RecordPcMap(J, &em, baseOff, insnStart);
                        INT extra = EmitDecodeAddr32(&em, eip + 3, modrm, useFs);
                        EmitMB(&em);
                        ULONG retry = em.Count;
                        EmitLDL_L(&em, REG_T10, 0, REG_T9);
                        EmitZAPNOT_I(&em, REG_T10, 0x0F, REG_T6); /* old value */
                        if (op2 == 0xC1) /* LOCK XADD */
                        {
                            EmitZAPNOT_I(&em, src, 0x0F, REG_T11);
                            EmitSTQ(&em, REG_T11, (SHORT)FIELD_OFFSET(W64J_GDP, LazyB), REG_S0);
                            EmitADDQ(&em, REG_T6, REG_T11, REG_T5);
                            EmitMOV(&em, REG_T5, REG_V0);
                            EmitSTL_C(&em, REG_V0, 0, REG_T9);
                            EmitBEQ(&em, REG_V0, (LONG)(retry - em.Count - 1));
                            EmitMB(&em);
                            EmitWr32(&em, src, REG_T6);
                            EmitLDA(&em, REG_T4, (SHORT)((W64J_FLAG_ADD << 8) | 32), REG_ZERO);
                        }
                        else /* LOCK CMPXCHG */
                        {
                            EmitZAPNOT_I(&em, REG_S2, 0x0F, REG_T11); /* EAX */
                            EmitSUBQ(&em, REG_T11, REG_T6, REG_T5);
                            EmitSTQ(&em, REG_T6, (SHORT)FIELD_OFFSET(W64J_GDP, LazyB), REG_S0);
                            EmitMOV(&em, REG_T11, REG_T6);
                            ULONG brNe = em.Count;
                            EmitBNE(&em, REG_T5, 0);
                            EmitMOV(&em, src, REG_V0);
                            EmitSTL_C(&em, REG_V0, 0, REG_T9);
                            EmitBEQ(&em, REG_V0, (LONG)(retry - em.Count - 1));
                            ULONG brDone = em.Count;
                            EmitBR(&em, REG_ZERO, 0);
                            em.Code[brNe] = EncBr(0x3D, REG_T5, (LONG)(em.Count - brNe - 1));
                            EmitWr32(&em, REG_S2, REG_T10); /* EAX = old */
                            em.Code[brDone] = EncBr(0x30, REG_ZERO, (LONG)(em.Count - brDone - 1));
                            EmitMB(&em);
                            EmitLDA(&em, REG_T4, (SHORT)((W64J_FLAG_SUB << 8) | 32), REG_ZERO);
                        }
                        eip += (ULONG)(3 + extra); instrs++; continue;
                    }
                }
            }
            eip = insnStart; break;
        }

        if (op == 0x90 && !useFs) { eip++; instrs++; continue; }

        /* FC: CLD (clear DF bit 0x400 in GDP->Flags) */
        if (op == 0xFC && !useFs)
        {
            EmitLDQ(&em, REG_T9, (SHORT)FIELD_OFFSET(W64J_GDP, Flags), REG_S0);
            EmitLDA(&em, REG_T10, 0x0400, REG_ZERO);
            EmitBIC(&em, REG_T9, REG_T10, REG_T9);
            EmitSTQ(&em, REG_T9, (SHORT)FIELD_OFFSET(W64J_GDP, Flags), REG_S0);
            eip++; instrs++; continue;
        }

        /* F3 A4/A5 (REP MOVSB/D) & F3 AA/AB (REP STOSB/D) native EV67 fast path! */
        if (op == 0xF3 && !useFs)
        {
            UCHAR b1 = *(const UCHAR *)(ULONG_PTR)(eip + 1);
            if (b1 == 0xA4 || b1 == 0xA5 || b1 == 0xAA || b1 == 0xAB)
            {
                /* Fast skip if ECX == 0 */
                ULONG brZero = em.Count;
                EmitBEQ(&em, REG_S3, 0);
                /* Check DF == 0; if DF == 1, exit cleanly to Tier 0 at insnStart */
                EmitLDQ(&em, REG_T10, (SHORT)FIELD_OFFSET(W64J_GDP, Flags), REG_S0);
                EmitSRL_I(&em, REG_T10, 10, REG_T10);
                ULONG brDf0 = em.Count;
                EmitBLBC(&em, REG_T10, 0);
                if (instrs > 0) EmitADDQ_I(&em, REG_A3, (UCHAR)instrs, REG_A3);
                EmitExit32(&em, insnStart, mmxSt, xmmSt);
                em.Code[brDf0] = EncBr(0x38, REG_T10, (LONG)(em.Count - brDf0 - 1));

                /* Record precise PC_MAP before memory accesses (guard-page / SEH resumable!) */
                RecordPcMap(J, &em, baseOff, insnStart);
                EmitZAPNOT_I(&em, REG_T3, 0x0F, REG_T3);
                if (b1 == 0xA4 || b1 == 0xA5)
                    EmitZAPNOT_I(&em, REG_T2, 0x0F, REG_T2);

                ULONG repLoop = em.Count;
                if (b1 == 0xA4) /* REP MOVSB */
                {
                    EmitLDBU(&em, REG_T10, 0, REG_T2);
                    EmitSTB (&em, REG_T10, 0, REG_T3);
                    EmitADDQ_I(&em, REG_T2, 1, REG_T2);
                    EmitADDQ_I(&em, REG_T3, 1, REG_T3);
                }
                else if (b1 == 0xA5) /* REP MOVSD */
                {
                    EmitLDL(&em, REG_T10, 0, REG_T2);
                    EmitSTL(&em, REG_T10, 0, REG_T3);
                    EmitADDQ_I(&em, REG_T2, 4, REG_T2);
                    EmitADDQ_I(&em, REG_T3, 4, REG_T3);
                }
                else if (b1 == 0xAA) /* REP STOSB */
                {
                    EmitSTB(&em, REG_S2, 0, REG_T3);
                    EmitADDQ_I(&em, REG_T3, 1, REG_T3);
                }
                else /* 0xAB: REP STOSD */
                {
                    EmitSTL(&em, REG_S2, 0, REG_T3);
                    EmitADDQ_I(&em, REG_T3, 4, REG_T3);
                }
                EmitSUBQ_I(&em, REG_S3, 1, REG_S3);
                EmitBNE(&em, REG_S3, (LONG)(repLoop - em.Count - 1));
                EmitZAPNOT_I(&em, REG_T3, 0x0F, REG_T3);
                if (b1 == 0xA4 || b1 == 0xA5)
                    EmitZAPNOT_I(&em, REG_T2, 0x0F, REG_T2);
                em.Code[brZero] = EncBr(0x39, REG_S3, (LONG)(em.Count - brZero - 1));
                eip += 2; instrs++; continue;
            }
        }

        /* 66 0F: Packed 128-bit SSE2 (MOVDQA/MOVDQU, PXOR/PAND/POR/PANDN, PADDB/W/D, PSUBB/W/D, PADDUSB/PSUBUSB MVI, PCMPEQB) */
        if (op == 0x66 && !useFs)
        {
            UCHAR b1 = *(const UCHAR *)(ULONG_PTR)(eip + 1);
            UCHAR b2 = *(const UCHAR *)(ULONG_PTR)(eip + 2);
            if (b1 == 0x0F && (b2 == 0x6F || b2 == 0x7F || b2 == 0xDB || b2 == 0xDF || b2 == 0xEB || b2 == 0xEF ||
                               b2 == 0xFC || b2 == 0xFD || b2 == 0xFE || b2 == 0xF8 || b2 == 0xF9 || b2 == 0xFA ||
                               b2 == 0xDC || b2 == 0xD8 || b2 == 0x74))
            {
                UCHAR modrm = *(const UCHAR *)(ULONG_PTR)(eip + 3);
                ULONG rReg = (modrm >> 3) & 7;
                SHORT offDst = (SHORT)(FIELD_OFFSET(W64J_GDP, Xmm) + rReg * 16);
                if ((b2 == 0x6F || b2 == 0x7F) && (modrm & 0xC0) != 0xC0)
                {
                    RecordPcMap(J, &em, baseOff, insnStart);
                    INT extra = EmitDecodeAddr32(&em, eip + 4, modrm, FALSE);
                    if (b2 == 0x6F)
                    {
                        EmitLDQ(&em, REG_T10, 0, REG_T9); EmitSTQ(&em, REG_T10, offDst, REG_S0);
                        EmitLDQ(&em, REG_T10, 8, REG_T9); EmitSTQ(&em, REG_T10, (SHORT)(offDst + 8), REG_S0);
                    }
                    else
                    {
                        EmitLDQ(&em, REG_T10, offDst, REG_S0);             EmitSTQ(&em, REG_T10, 0, REG_T9);
                        EmitLDQ(&em, REG_T10, (SHORT)(offDst + 8), REG_S0); EmitSTQ(&em, REG_T10, 8, REG_T9);
                    }
                    xmmSt = 1; eip += (ULONG)(4 + extra); instrs++; continue;
                }
                if ((modrm & 0xC0) == 0xC0 && !((b2 == 0xDC || b2 == 0xD8) && !g_W64jHasMvi))
                {
                    ULONG rRm = modrm & 7;
                    SHORT offSrc = (SHORT)(FIELD_OFFSET(W64J_GDP, Xmm) + rRm * 16);
                    for (int half = 0; half < 2; half++)
                    {
                        SHORT oD = (SHORT)(offDst + half * 8);
                        SHORT oS = (SHORT)(offSrc + half * 8);
                        if (b2 == 0x6F) { EmitLDQ(&em, REG_T9, oS, REG_S0); EmitSTQ(&em, REG_T9, oD, REG_S0); continue; }
                        if (b2 == 0x7F) { EmitLDQ(&em, REG_T9, oD, REG_S0); EmitSTQ(&em, REG_T9, oS, REG_S0); continue; }
                        EmitLDQ(&em, REG_T9,  oD, REG_S0);
                        EmitLDQ(&em, REG_T10, oS, REG_S0);
                        if      (b2 == 0xDB) EmitAND(&em, REG_T9, REG_T10, REG_T9);
                        else if (b2 == 0xDF) EmitBIC(&em, REG_T10, REG_T9, REG_T9);
                        else if (b2 == 0xEB) EmitBIS(&em, REG_T9, REG_T10, REG_T9);
                        else if (b2 == 0xEF) EmitXOR(&em, REG_T9, REG_T10, REG_T9);
                        else if (b2 == 0xDC) { EmitORNOT(&em, REG_ZERO, REG_T9, REG_T11); EmitMINUB8(&em, REG_T10, REG_T11, REG_T11); EmitADDQ(&em, REG_T9, REG_T11, REG_T9); }
                        else if (b2 == 0xD8) { EmitMAXUB8(&em, REG_T9, REG_T10, REG_T11); EmitSUBQ(&em, REG_T11, REG_T10, REG_T9); }
                        else if (b2 == 0x74) { EmitXOR(&em, REG_T9, REG_T10, REG_T11); EmitCMPBGE(&em, REG_ZERO, REG_T11, REG_A0); EmitLDA(&em, REG_A1, -1, REG_ZERO); EmitZAPNOT(&em, REG_A1, REG_A0, REG_T9); }
                        else if (b2 == 0xFC || b2 == 0xFD || b2 == 0xF8 || b2 == 0xF9)
                        {
                            SHORT offLo = (SHORT)((b2 == 0xFC || b2 == 0xF8) ? FIELD_OFFSET(W64J_GDP, Mask7F) : FIELD_OFFSET(W64J_GDP, Mask7FFF));
                            SHORT offHi = (SHORT)((b2 == 0xFC || b2 == 0xF8) ? FIELD_OFFSET(W64J_GDP, Mask80) : FIELD_OFFSET(W64J_GDP, Mask8000));
                            EmitLDQ(&em, REG_A0, offLo, REG_S0); EmitLDQ(&em, REG_A1, offHi, REG_S0);
                            EmitXOR(&em, REG_T9, REG_T10, REG_V0); EmitAND(&em, REG_V0, REG_A1, REG_V0);
                            if (b2 == 0xFC || b2 == 0xFD) { EmitAND(&em, REG_T9, REG_A0, REG_T11); EmitAND(&em, REG_T10, REG_A0, REG_A0); EmitADDQ(&em, REG_T11, REG_A0, REG_T9); EmitXOR(&em, REG_T9, REG_V0, REG_T9); }
                            else                          { EmitBIS(&em, REG_T9, REG_A1, REG_T11); EmitAND(&em, REG_T10, REG_A0, REG_A0); EmitSUBQ(&em, REG_T11, REG_A0, REG_T9); EmitXOR(&em, REG_T9, REG_V0, REG_T9); EmitXOR(&em, REG_T9, REG_A1, REG_T9); }
                        }
                        else /* 0xFE PADDD / 0xFA PSUBD */
                        {
                            EmitZAPNOT_I(&em, REG_T9, 0x0F, REG_T11); EmitZAPNOT_I(&em, REG_T10, 0x0F, REG_A0);
                            if (b2 == 0xFE) EmitADDQ(&em, REG_T11, REG_A0, REG_T11); else EmitSUBQ(&em, REG_T11, REG_A0, REG_T11);
                            EmitZAPNOT_I(&em, REG_T11, 0x0F, REG_T11);
                            EmitSRL_I(&em, REG_T9, 32, REG_A0); EmitSRL_I(&em, REG_T10, 32, REG_A1);
                            if (b2 == 0xFE) EmitADDQ(&em, REG_A0, REG_A1, REG_A0); else EmitSUBQ(&em, REG_A0, REG_A1, REG_A0);
                            EmitSLL_I(&em, REG_A0, 32, REG_A0); EmitBIS(&em, REG_T11, REG_A0, REG_T9);
                        }
                        EmitSTQ(&em, REG_T9, oD, REG_S0);
                    }
                    xmmSt = 1; eip += 4; instrs++; continue;
                }
            }
            eip = insnStart; break;
        }

        /* F3 / F2 Scalar SSE / SSE2 FP via EV67 FIX & IEEE FP! */
        if ((op == 0xF3 || op == 0xF2) && !useFs && g_W64jHasFix)
        {
            UCHAR b1 = *(const UCHAR *)(ULONG_PTR)(eip + 1);
            UCHAR b2 = *(const UCHAR *)(ULONG_PTR)(eip + 2);
            if (b1 == 0x0F && (b2 == 0x10 || b2 == 0x11 || b2 == 0x51 || b2 == 0x58 || b2 == 0x59 || b2 == 0x5C || b2 == 0x5E))
            {
                UCHAR modrm = *(const UCHAR *)(ULONG_PTR)(eip + 3);
                ULONG rReg = (modrm >> 3) & 7;
                SHORT offDst = (SHORT)(FIELD_OFFSET(W64J_GDP, Xmm) + rReg * 16);
                BOOLEAN isDouble = (op == 0xF2);
                if ((modrm & 0xC0) == 0xC0)
                {
                    ULONG rRm = modrm & 7;
                    SHORT offSrc = (SHORT)(FIELD_OFFSET(W64J_GDP, Xmm) + rRm * 16);
                    if (isDouble)
                    {
                        EmitLDT(&em, 1, offSrc, REG_S0);
                        if (b2 == 0x10) { EmitSTT(&em, 1, offDst, REG_S0); }
                        else if (b2 == 0x11) { EmitLDT(&em, 0, offDst, REG_S0); EmitSTT(&em, 0, offSrc, REG_S0); }
                        else if (b2 == 0x51) { EmitSQRTT(&em, 1, 0); EmitSTT(&em, 0, offDst, REG_S0); }
                        else
                        {
                            EmitLDT(&em, 0, offDst, REG_S0);
                            if      (b2 == 0x58) EmitADDT(&em, 0, 1, 0);
                            else if (b2 == 0x59) EmitMULT(&em, 0, 1, 0);
                            else if (b2 == 0x5C) EmitSUBT(&em, 0, 1, 0);
                            else                 EmitDIVT(&em, 0, 1, 0);
                            EmitSTT(&em, 0, offDst, REG_S0);
                        }
                    }
                    else
                    {
                        EmitLDS(&em, 1, offSrc, REG_S0);
                        if (b2 == 0x10) { EmitSTS(&em, 1, offDst, REG_S0); }
                        else if (b2 == 0x11) { EmitLDS(&em, 0, offDst, REG_S0); EmitSTS(&em, 0, offSrc, REG_S0); }
                        else if (b2 == 0x51) { EmitSQRTS(&em, 1, 0); EmitSTS(&em, 0, offDst, REG_S0); }
                        else
                        {
                            EmitLDS(&em, 0, offDst, REG_S0);
                            if      (b2 == 0x58) EmitADDS(&em, 0, 1, 0);
                            else if (b2 == 0x59) EmitMULS(&em, 0, 1, 0);
                            else if (b2 == 0x5C) EmitSUBS(&em, 0, 1, 0);
                            else                 EmitDIVS(&em, 0, 1, 0);
                            EmitSTS(&em, 0, offDst, REG_S0);
                        }
                    }
                    xmmSt = 1;
                    eip += 4; instrs++; continue;
                }
                else if (b2 == 0x10 || b2 == 0x11) /* MOVSS/MOVSD xmm, [mem] / [mem], xmm */
                {
                    RecordPcMap(J, &em, baseOff, insnStart);
                    INT extra = EmitDecodeAddr32(&em, eip + 4, modrm, FALSE);
                    if (b2 == 0x10)
                    {
                        if (isDouble) { EmitLDQ(&em, REG_T10, 0, REG_T9); EmitSTQ(&em, REG_T10, offDst, REG_S0); EmitSTQ(&em, REG_ZERO, (SHORT)(offDst + 8), REG_S0); }
                        else          { EmitLDL(&em, REG_T10, 0, REG_T9); EmitZAPNOT_I(&em, REG_T10, 0x0F, REG_T10); EmitSTQ(&em, REG_T10, offDst, REG_S0); EmitSTQ(&em, REG_ZERO, (SHORT)(offDst + 8), REG_S0); }
                    }
                    else
                    {
                        if (isDouble) { EmitLDQ(&em, REG_T10, offDst, REG_S0); EmitSTQ(&em, REG_T10, 0, REG_T9); }
                        else          { EmitLDL(&em, REG_T10, offDst, REG_S0); EmitSTL(&em, REG_T10, 0, REG_T9); }
                    }
                    xmmSt = 1;
                    eip += (ULONG)(4 + extra); instrs++; continue;
                }
            }
            eip = insnStart; break;
        }

        /* 68 PUSH imm32 / 6A PUSH imm8 */
        if ((op == 0x68 || op == 0x6A) && !useFs)
        {
            ULONG imm;
            if (op == 0x6A) { imm = (ULONG)(LONG)(*(const CHAR *)(ULONG_PTR)(eip + 1)); eip += 2; }
            else            { memcpy(&imm, (const void *)(ULONG_PTR)(eip + 1), 4); eip += 5; }
            RecordPcMap(J, &em, baseOff, insnStart);
            EmitSUBQ_I(&em, REG_T0, 4, REG_T0);
            EmitZAPNOT_I(&em, REG_T0, 0x0F, REG_T0);
            EmitMovImm32(&em, REG_T9, imm);
            EmitSTL(&em, REG_T9, 0, REG_T0);
            instrs++; continue;
        }

        /* C9 LEAVE (MOV ESP, EBP; POP EBP) */
        if (op == 0xC9 && !useFs)
        {
            RecordPcMap(J, &em, baseOff, insnStart);
            EmitMOV(&em, REG_T1, REG_T0);
            EmitLDL(&em, REG_T9, 0, REG_T0);
            EmitADDQ_I(&em, REG_T0, 4, REG_T0);
            EmitZAPNOT_I(&em, REG_T0, 0x0F, REG_T0);
            EmitWr32(&em, REG_T1, REG_T9);
            eip++; instrs++; continue;
        }

        /* 99 CDQ (EDX = sign-extend EAX) */
        if (op == 0x99 && !useFs)
        {
            EmitADDL(&em, REG_S2, REG_ZERO, REG_T9);
            EmitSRA_I(&em, REG_T9, 32, REG_T9);
            EmitWr32(&em, REG_S4, REG_T9);
            eip++; instrs++; continue;
        }

        /* B0..B7: MOV r8, imm8 */
        if (op >= 0xB0 && op <= 0xB7 && !useFs)
        {
            UCHAR imm8 = *(const UCHAR *)(ULONG_PTR)(eip + 1);
            EmitLDA(&em, REG_T9, imm8, REG_ZERO);
            EmitWr8(&em, (UCHAR)(op - 0xB0), REG_T9);
            eip += 2; instrs++; continue;
        }

        /* 88 MOV r/m8, r8 | 8A MOV r8, r/m8 | C6 /0 MOV r/m8, imm8 */
        if ((op == 0x88 || op == 0x8A || op == 0xC6) && !useFs)
        {
            UCHAR modrm = *(const UCHAR *)(ULONG_PTR)(eip + 1);
            UCHAR reg8 = (modrm >> 3) & 7;
            if (op == 0xC6 && reg8 != 0) { eip = insnStart; break; }
            if ((modrm & 0xC0) == 0xC0)
            {
                if (op == 0x88) { EmitRd8(&em, reg8, REG_T9); EmitWr8(&em, modrm & 7, REG_T9); eip += 2; }
                else if (op == 0x8A) { EmitRd8(&em, modrm & 7, REG_T9); EmitWr8(&em, reg8, REG_T9); eip += 2; }
                else { UCHAR imm8 = *(const UCHAR *)(ULONG_PTR)(eip + 2); EmitLDA(&em, REG_T9, imm8, REG_ZERO); EmitWr8(&em, modrm & 7, REG_T9); eip += 3; }
                instrs++; continue;
            }
            RecordPcMap(J, &em, baseOff, insnStart);
            INT extra = EmitDecodeAddr32(&em, eip + 2, modrm, FALSE);
            if (op == 0x88) { EmitRd8(&em, reg8, REG_T10); EmitSTB(&em, REG_T10, 0, REG_T9); eip += (ULONG)(2 + extra); }
            else if (op == 0x8A) { EmitLDBU(&em, REG_T10, 0, REG_T9); EmitWr8(&em, reg8, REG_T10); eip += (ULONG)(2 + extra); }
            else { UCHAR imm8 = *(const UCHAR *)(ULONG_PTR)(eip + 2 + extra); EmitLDA(&em, REG_T10, imm8, REG_ZERO); EmitSTB(&em, REG_T10, 0, REG_T9); eip += (ULONG)(3 + extra); }
            instrs++; continue;
        }

        /* 05/0D/25/2D/35/3D/A9: ALU/TEST EAX, imm32 */
        if ((op == 0x05 || op == 0x0D || op == 0x25 || op == 0x2D || op == 0x35 || op == 0x3D || op == 0xA9) && !useFs)
        {
            ULONG imm; memcpy(&imm, (const void *)(ULONG_PTR)(eip + 1), 4);
            UCHAR alu = (op == 0xA9) ? 4 : ((op >> 3) & 7);
            EmitMovImm32(&em, REG_T9, imm);
            EmitAlu32(&em, alu, REG_S2, REG_T9, op != 0x3D && op != 0xA9);
            lastAluOp = (alu == 0) ? W64J_FLAG_ADD : (alu == 5 || alu == 7) ? W64J_FLAG_SUB : W64J_FLAG_LOGIC;
            lastAluW = 32;
            eip += 5; instrs++; continue;
        }

        /* 3C CMP AL, imm8 | A8 TEST AL, imm8 */
        if ((op == 0x3C || op == 0xA8) && !useFs)
        {
            UCHAR imm8 = *(const UCHAR *)(ULONG_PTR)(eip + 1);
            EmitZAPNOT_I(&em, REG_S2, 0x01, REG_T6);
            EmitLDA(&em, REG_T10, imm8, REG_ZERO);
            EmitSTQ(&em, REG_T10, (SHORT)FIELD_OFFSET(W64J_GDP, LazyB), REG_S0);
            if (op == 0x3C)
            {
                EmitSUBQ(&em, REG_T6, REG_T10, REG_T5);
                EmitLDA(&em, REG_T4, (SHORT)((W64J_FLAG_SUB << 8) | 8), REG_ZERO);
                lastAluOp = W64J_FLAG_SUB;
            }
            else
            {
                EmitAND(&em, REG_T6, REG_T10, REG_T5);
                EmitLDA(&em, REG_T4, (SHORT)((W64J_FLAG_LOGIC << 8) | 8), REG_ZERO);
                lastAluOp = W64J_FLAG_LOGIC;
            }
            lastAluW = 8;
            eip += 2; instrs++; continue;
        }

        /* 80: CMP/TEST/AND/OR/XOR r/m8, imm8 */
        if (op == 0x80 && !useFs)
        {
            UCHAR modrm = *(const UCHAR *)(ULONG_PTR)(eip + 1);
            UCHAR alu = (modrm >> 3) & 7;
            if (alu == 7) /* CMP r/m8, imm8 (very hot in string/UTF loops!) */
            {
                UCHAR imm8;
                if ((modrm & 0xC0) == 0xC0)
                {
                    imm8 = *(const UCHAR *)(ULONG_PTR)(eip + 2);
                    EmitRd8(&em, modrm & 7, REG_T6);
                    eip += 3;
                }
                else
                {
                    RecordPcMap(J, &em, baseOff, insnStart);
                    INT extra = EmitDecodeAddr32(&em, eip + 2, modrm, FALSE);
                    imm8 = *(const UCHAR *)(ULONG_PTR)(eip + 2 + extra);
                    EmitLDBU(&em, REG_T6, 0, REG_T9);
                    eip += (ULONG)(3 + extra);
                }
                EmitLDA(&em, REG_T10, imm8, REG_ZERO);
                EmitSTQ(&em, REG_T10, (SHORT)FIELD_OFFSET(W64J_GDP, LazyB), REG_S0);
                EmitSUBQ(&em, REG_T6, REG_T10, REG_T5);
                EmitLDA(&em, REG_T4, (SHORT)((W64J_FLAG_SUB << 8) | 8), REG_ZERO);
                lastAluOp = W64J_FLAG_SUB; lastAluW = 8;
                instrs++; continue;
            }
            eip = insnStart; break;
        }

        /* C1 / D1: SHL/SHR/SAR r32, imm8 / 1 */
        if ((op == 0xC1 || op == 0xD1) && !useFs)
        {
            UCHAR modrm = *(const UCHAR *)(ULONG_PTR)(eip + 1);
            UCHAR sub = (modrm >> 3) & 7;
            if ((modrm & 0xC0) == 0xC0 && (sub == 4 || sub == 5 || sub == 7))
            {
                UCHAR cnt = (op == 0xD1) ? 1 : (*(const UCHAR *)(ULONG_PTR)(eip + 2) & 31);
                ULONG r = g_RegMap[modrm & 7];
                if (cnt > 0)
                {
                    EmitZAPNOT_I(&em, r, 0x0F, REG_T6);
                    EmitLDA(&em, REG_T10, cnt, REG_ZERO);
                    EmitSTQ(&em, REG_T10, (SHORT)FIELD_OFFSET(W64J_GDP, LazyB), REG_S0);
                    if (sub == 4)      { EmitSLL_I(&em, REG_T6, cnt, REG_T5); EmitLDA(&em, REG_T4, (SHORT)((W64J_FLAG_SHL << 8) | 32), REG_ZERO); }
                    else if (sub == 5) { EmitSRL_I(&em, REG_T6, cnt, REG_T5); EmitLDA(&em, REG_T4, (SHORT)((W64J_FLAG_SHR << 8) | 32), REG_ZERO); }
                    else               { EmitADDL(&em, REG_T6, REG_ZERO, REG_T5); EmitSRA_I(&em, REG_T5, cnt, REG_T5); EmitLDA(&em, REG_T4, (SHORT)((W64J_FLAG_SAR << 8) | 32), REG_ZERO); }
                    EmitWr32(&em, r, REG_T5);
                    lastAluOp = W64J_FLAG_NONE; lastAluW = 32;
                }
                eip += (op == 0xD1) ? 2 : 3; instrs++; continue;
            }
            eip = insnStart; break;
        }

        /* F7: TEST r/m32, imm32 (/0), NOT r32 (/2), NEG r32 (/3) */
        if (op == 0xF7 && !useFs)
        {
            UCHAR modrm = *(const UCHAR *)(ULONG_PTR)(eip + 1);
            UCHAR sub = (modrm >> 3) & 7;
            if ((modrm & 0xC0) == 0xC0)
            {
                ULONG r = g_RegMap[modrm & 7];
                if (sub == 0)
                {
                    ULONG imm; memcpy(&imm, (const void *)(ULONG_PTR)(eip + 2), 4);
                    EmitMovImm32(&em, REG_T9, imm);
                    EmitAlu32(&em, 4, r, REG_T9, FALSE);
                    lastAluOp = W64J_FLAG_LOGIC; lastAluW = 32;
                    eip += 6; instrs++; continue;
                }
                if (sub == 2) /* NOT r32 (preserves flags) */
                {
                    EmitORNOT(&em, REG_ZERO, r, REG_T9);
                    EmitWr32(&em, r, REG_T9);
                    eip += 2; instrs++; continue;
                }
                if (sub == 3) /* NEG r32 */
                {
                    EmitAlu32(&em, 5, REG_ZERO, r, FALSE);
                    EmitWr32(&em, r, REG_T5);
                    lastAluOp = W64J_FLAG_SUB; lastAluW = 32;
                    eip += 2; instrs++; continue;
                }
            }
            else if (sub == 0) /* TEST [mem], imm32 */
            {
                RecordPcMap(J, &em, baseOff, insnStart);
                INT extra = EmitDecodeAddr32(&em, eip + 2, modrm, FALSE);
                ULONG imm; memcpy(&imm, (const void *)(ULONG_PTR)(eip + 2 + extra), 4);
                EmitLDL(&em, REG_T11, 0, REG_T9);
                EmitMovImm32(&em, REG_T9, imm);
                EmitAlu32(&em, 4, REG_T11, REG_T9, FALSE);
                lastAluOp = W64J_FLAG_LOGIC; lastAluW = 32;
                eip += (ULONG)(6 + extra); instrs++; continue;
            }
            eip = insnStart; break;
        }

        /* FF: /2 CALL r/m32, /4 JMP r/m32, /6 PUSH [mem] */
        if (op == 0xFF && !useFs)
        {
            UCHAR modrm = *(const UCHAR *)(ULONG_PTR)(eip + 1);
            UCHAR sub = (modrm >> 3) & 7;
            if (sub == 2 || sub == 4)
            {
                ULONG nextEip;
                if ((modrm & 0xC0) == 0xC0)
                {
                    EmitMOV(&em, g_RegMap[modrm & 7], REG_T9);
                    nextEip = eip + 2;
                }
                else
                {
                    RecordPcMap(J, &em, baseOff, insnStart);
                    INT extra = EmitDecodeAddr32(&em, eip + 2, modrm, FALSE);
                    EmitLDL(&em, REG_T9, 0, REG_T9);
                    EmitZAPNOT_I(&em, REG_T9, 0x0F, REG_T9);
                    nextEip = eip + (ULONG)(2 + extra);
                }
                if (sub == 2)
                {
                    RecordPcMap(J, &em, baseOff, insnStart);
                    EmitSUBQ_I(&em, REG_T0, 4, REG_T0);
                    EmitZAPNOT_I(&em, REG_T0, 0x0F, REG_T0);
                    EmitMovImm32(&em, REG_T10, nextEip);
                    EmitSTL(&em, REG_T10, 0, REG_T0);
                }
                instrs++;
                EmitADDQ_I(&em, REG_A3, (UCHAR)instrs, REG_A3);
                EmitIndirectDispatch(&em, J, mmxSt, xmmSt); /* NextIp in REG_T9 -> inline 64K hash dispatch! */
                ended = TRUE; break;
            }
            if (sub == 6 && (modrm & 0xC0) != 0xC0)
            {
                RecordPcMap(J, &em, baseOff, insnStart);
                INT extra = EmitDecodeAddr32(&em, eip + 2, modrm, FALSE);
                EmitLDL(&em, REG_T10, 0, REG_T9);
                EmitSUBQ_I(&em, REG_T0, 4, REG_T0);
                EmitZAPNOT_I(&em, REG_T0, 0x0F, REG_T0);
                EmitSTL(&em, REG_T10, 0, REG_T0);
                eip += (ULONG)(2 + extra); instrs++; continue;
            }
            eip = insnStart; break;
        }

        /* B8..BF: MOV r32, imm32 */
        if (op >= 0xB8 && op <= 0xBF && !useFs)
        {
            ULONG imm; memcpy(&imm, (const void *)(ULONG_PTR)(eip + 1), 4);
            EmitMovImm32(&em, g_RegMap[op - 0xB8], imm);
            eip += 5; instrs++; continue;
        }

        /* 50..57 PUSH r32 / 58..5F POP r32 */
        if (op >= 0x50 && op <= 0x5F && !useFs)
        {
            RecordPcMap(J, &em, baseOff, insnStart);
            if (op < 0x58)
            {
                EmitSUBQ_I(&em, REG_T0, 4, REG_T0);
                EmitZAPNOT_I(&em, REG_T0, 0x0F, REG_T0);
                EmitSTL(&em, g_RegMap[op - 0x50], 0, REG_T0);
            }
            else
            {
                EmitLDL(&em, REG_T9, 0, REG_T0);
                EmitADDQ_I(&em, REG_T0, 4, REG_T0);
                EmitZAPNOT_I(&em, REG_T0, 0x0F, REG_T0);
                EmitWr32(&em, g_RegMap[op - 0x58], REG_T9);
            }
            eip++; instrs++; continue;
        }

        /* 40..4F: INC/DEC r32 (CF-preserving!) */
        if (op >= 0x40 && op <= 0x4F && !useFs)
        {
            ULONG r = g_RegMap[op & 7];
            BOOLEAN isDec = (op >= 0x48);
            /* Preserve prior CF into t4 bit 16..17 before overwriting t5/t6 */
            EmitSRL_I(&em, REG_T4, 17, REG_T11);
            ULONG brHaveCf = em.Count;
            EmitBLBS(&em, REG_T11, 0);
            EmitSRL_I(&em, REG_T4, 8, REG_T11);
            EmitAND_I(&em, REG_T11, 0x7F, REG_T11);
            EmitCMPEQ_I(&em, REG_T11, W64J_FLAG_ADD, REG_T9);
            EmitCMPEQ_I(&em, REG_T11, W64J_FLAG_SUB, REG_T10);
            EmitBIS(&em, REG_T9, REG_T10, REG_T9);
            ULONG brNotAddSub = em.Count;
            EmitBEQ(&em, REG_T9, 0);
            EmitSRL_I(&em, REG_T5, 32, REG_T11);
            EmitAND_I(&em, REG_T11, 1, REG_T11);
            EmitSLL_I(&em, REG_T11, 16, REG_T4);
            EmitLDA(&em, REG_T11, 2, REG_ZERO);
            EmitSLL_I(&em, REG_T11, 16, REG_T11);
            EmitBIS(&em, REG_T4, REG_T11, REG_T4);
            em.Code[brNotAddSub] = EncBr(0x39, REG_T9, (LONG)(em.Count - brNotAddSub - 1));
            em.Code[brHaveCf]    = EncBr(0x3C, REG_T11, (LONG)(em.Count - brHaveCf - 1));

            EmitZAPNOT_I(&em, r, 0x0F, REG_T6);
            if (isDec) EmitSUBQ_I(&em, REG_T6, 1, REG_T5);
            else       EmitADDQ_I(&em, REG_T6, 1, REG_T5);
            EmitWr32(&em, r, REG_T5);
            EmitSRL_I(&em, REG_T4, 16, REG_T11);
            EmitAND_I(&em, REG_T11, 3, REG_T11);
            EmitSLL_I(&em, REG_T11, 16, REG_T4);
            EmitLDA(&em, REG_T11, (SHORT)(((isDec ? W64J_FLAG_DEC : W64J_FLAG_INC) << 8) | 32), REG_ZERO);
            EmitBIS(&em, REG_T4, REG_T11, REG_T4);
            lastAluOp = isDec ? W64J_FLAG_DEC : W64J_FLAG_INC; lastAluW = 32;
            eip++; instrs++; continue;
        }

        /* 89 MOV r/m32, r32 | 8B MOV r32, r/m32 | 8D LEA r32, m */
        if (op == 0x89 || op == 0x8B || op == 0x8D)
        {
            UCHAR modrm = *(const UCHAR *)(ULONG_PTR)(eip + 1);
            ULONG reg = g_RegMap[(modrm >> 3) & 7];
            if ((modrm & 0xC0) == 0xC0)
            {
                if (op == 0x8D) { eip = insnStart; break; }
                if (op == 0x89) EmitWr32(&em, g_RegMap[modrm & 7], reg);
                else            EmitWr32(&em, reg, g_RegMap[modrm & 7]);
                eip += 2; instrs++; continue;
            }
            if (op != 0x8D) RecordPcMap(J, &em, baseOff, insnStart);
            INT extra = EmitDecodeAddr32(&em, eip + 2, modrm, (op == 0x8D) ? FALSE : useFs);
            if      (op == 0x8D) EmitWr32(&em, reg, REG_T9);
            else if (op == 0x89) EmitSTL(&em, reg, 0, REG_T9);
            else               { EmitLDL(&em, REG_T10, 0, REG_T9); EmitWr32(&em, reg, REG_T10); }
            eip += (ULONG)(2 + extra); instrs++; continue;
        }

        /* A1 MOV EAX, [moffs32] | A3 MOV [moffs32], EAX (huge for FS:[0] / FS:[0x18]!) */
        if (op == 0xA1 || op == 0xA3)
        {
            ULONG d32; memcpy(&d32, (const void *)(ULONG_PTR)(eip + 1), 4);
            RecordPcMap(J, &em, baseOff, insnStart);
            EmitMovImm32(&em, REG_T9, d32);
            if (useFs) { EmitADDQ(&em, REG_T9, REG_S1, REG_T9); EmitZAPNOT_I(&em, REG_T9, 0x0F, REG_T9); }
            if (op == 0xA1) { EmitLDL(&em, REG_T10, 0, REG_T9); EmitWr32(&em, REG_S2, REG_T10); }
            else            { EmitSTL(&em, REG_S2, 0, REG_T9); }
            eip += 5; instrs++; continue;
        }

        /* C7 /0: MOV r/m32, imm32 */
        if (op == 0xC7)
        {
            UCHAR modrm = *(const UCHAR *)(ULONG_PTR)(eip + 1);
            if (((modrm >> 3) & 7) == 0)
            {
                if ((modrm & 0xC0) == 0xC0)
                {
                    ULONG imm; memcpy(&imm, (const void *)(ULONG_PTR)(eip + 2), 4);
                    EmitMovImm32(&em, g_RegMap[modrm & 7], imm);
                    eip += 6; instrs++; continue;
                }
                RecordPcMap(J, &em, baseOff, insnStart);
                INT extra = EmitDecodeAddr32(&em, eip + 2, modrm, useFs);
                ULONG imm; memcpy(&imm, (const void *)(ULONG_PTR)(eip + 2 + extra), 4);
                EmitMovImm32(&em, REG_T10, imm);
                EmitSTL(&em, REG_T10, 0, REG_T9);
                eip += (ULONG)(6 + extra); instrs++; continue;
            }
            eip = insnStart; break;
        }

        /* 32-bit ALU reg, reg/mem & reg/mem, reg (ADD 01/03, OR 09/0B, AND 21/23, SUB 29/2B, XOR 31/33, CMP 39/3B) */
        if ((op == 0x01 || op == 0x03 || op == 0x09 || op == 0x0B ||
             op == 0x21 || op == 0x23 || op == 0x29 || op == 0x2B ||
             op == 0x31 || op == 0x33 || op == 0x39 || op == 0x3B) && !useFs)
        {
            UCHAR modrm = *(const UCHAR *)(ULONG_PTR)(eip + 1);
            UCHAR alu = (op >> 3) & 7;
            if ((modrm & 0xC0) == 0xC0)
            {
                ULONG dst = (op & 2) ? g_RegMap[(modrm >> 3) & 7] : g_RegMap[modrm & 7];
                ULONG src = (op & 2) ? g_RegMap[modrm & 7]        : g_RegMap[(modrm >> 3) & 7];
                EmitAlu32(&em, alu, dst, src, alu != 7);
                lastAluOp = (alu == 0) ? W64J_FLAG_ADD : (alu == 5 || alu == 7) ? W64J_FLAG_SUB : W64J_FLAG_LOGIC;
                lastAluW = 32;
                eip += 2; instrs++; continue;
            }
            if (op & 2) /* ALU r32, [mem] */
            {
                RecordPcMap(J, &em, baseOff, insnStart);
                INT extra = EmitDecodeAddr32(&em, eip + 2, modrm, FALSE);
                EmitLDL(&em, REG_T11, 0, REG_T9);
                EmitAlu32(&em, alu, g_RegMap[(modrm >> 3) & 7], REG_T11, alu != 7);
                lastAluOp = (alu == 0) ? W64J_FLAG_ADD : (alu == 5 || alu == 7) ? W64J_FLAG_SUB : W64J_FLAG_LOGIC;
                lastAluW = 32;
                eip += (ULONG)(2 + extra); instrs++; continue;
            }
            if (alu == 7) /* CMP [mem], r32 */
            {
                RecordPcMap(J, &em, baseOff, insnStart);
                INT extra = EmitDecodeAddr32(&em, eip + 2, modrm, FALSE);
                EmitLDL(&em, REG_T11, 0, REG_T9);
                EmitAlu32(&em, 7, REG_T11, g_RegMap[(modrm >> 3) & 7], FALSE);
                lastAluOp = W64J_FLAG_SUB; lastAluW = 32;
                eip += (ULONG)(2 + extra); instrs++; continue;
            }
            eip = insnStart; break;
        }

        /* 81 / 83: ALU r/m32, imm32/imm8 */
        if ((op == 0x81 || op == 0x83) && !useFs)
        {
            UCHAR modrm = *(const UCHAR *)(ULONG_PTR)(eip + 1);
            UCHAR alu = (modrm >> 3) & 7;
            if ((modrm & 0xC0) == 0xC0 && alu != 2 && alu != 3)
            {
                ULONG imm = 0;
                if (op == 0x83) { imm = (ULONG)(LONG)(*(const CHAR *)(ULONG_PTR)(eip + 2)); eip += 3; }
                else            { memcpy(&imm, (const void *)(ULONG_PTR)(eip + 2), 4); eip += 6; }
                EmitMovImm32(&em, REG_T9, imm);
                EmitAlu32(&em, alu, g_RegMap[modrm & 7], REG_T9, alu != 7);
                lastAluOp = (alu == 0) ? W64J_FLAG_ADD : (alu == 5 || alu == 7) ? W64J_FLAG_SUB : W64J_FLAG_LOGIC;
                lastAluW = 32;
                instrs++; continue;
            }
            if ((modrm & 0xC0) != 0xC0 && alu != 2 && alu != 3)
            {
                RecordPcMap(J, &em, baseOff, insnStart);
                INT extra = EmitDecodeAddr32(&em, eip + 2, modrm, FALSE);
                ULONG imm = 0;
                if (op == 0x83) { imm = (ULONG)(LONG)(*(const CHAR *)(ULONG_PTR)(eip + 2 + extra)); eip += (ULONG)(3 + extra); }
                else            { memcpy(&imm, (const void *)(ULONG_PTR)(eip + 2 + extra), 4); eip += (ULONG)(6 + extra); }
                EmitLDL(&em, REG_T11, 0, REG_T9);
                EmitMovImm32(&em, REG_A0, imm);
                EmitAlu32(&em, alu, REG_T11, REG_A0, FALSE);
                if (alu != 7) EmitSTL(&em, REG_T5, 0, REG_T9);
                lastAluOp = (alu == 0) ? W64J_FLAG_ADD : (alu == 5 || alu == 7) ? W64J_FLAG_SUB : W64J_FLAG_LOGIC;
                lastAluW = 32;
                instrs++; continue;
            }
            eip = insnStart; break;
        }

        /* 85: TEST r32, r32 */
        if (op == 0x85 && !useFs)
        {
            UCHAR modrm = *(const UCHAR *)(ULONG_PTR)(eip + 1);
            if ((modrm & 0xC0) == 0xC0)
            {
                EmitAlu32(&em, 4, g_RegMap[modrm & 7], g_RegMap[(modrm >> 3) & 7], FALSE);
                lastAluOp = W64J_FLAG_LOGIC; lastAluW = 32;
                eip += 2; instrs++; continue;
            }
            eip = insnStart; break;
        }

        /* 0F two-byte opcodes: RDTSC, CMOVcc, MMX/MVI, IMUL, BSF/BSR, MOVZX, JZ/JNZ rel32 */
        if (op == 0x0F && !useFs)
        {
            UCHAR op2 = *(const UCHAR *)(ULONG_PTR)(eip + 1);
            if (op2 == 0x31) /* RDTSC -> Alpha RPCC */
            {
                EmitRPCC(&em, REG_T9);
                EmitZAPNOT_I(&em, REG_T9, 0x0F, REG_S2);
                EmitSRL_I(&em, REG_T9, 32, REG_S4);
                EmitZAPNOT_I(&em, REG_S4, 0x0F, REG_S4);
                eip += 2; instrs++; continue;
            }
            if (op2 == 0x77) /* EMMS */
            {
                mmxSt = 2; eip += 2; instrs++; continue;
            }
            if (op2 == 0x60 || op2 == 0x67 || op2 == 0x68 ||
                op2 == 0x6E || op2 == 0x7E || op2 == 0x6F || op2 == 0x7F ||
                op2 == 0x71 || op2 == 0x72 || op2 == 0x73 || op2 == 0x74 ||
                op2 == 0xD5 || op2 == 0xD8 || op2 == 0xD9 || op2 == 0xDB ||
                op2 == 0xDC || op2 == 0xDD || op2 == 0xDF || op2 == 0xEB ||
                op2 == 0xEF || op2 == 0xF5 || op2 == 0xF8 || op2 == 0xF9 ||
                op2 == 0xFA || op2 == 0xFC || op2 == 0xFD || op2 == 0xFE)
            {
                UCHAR modrm = *(const UCHAR *)(ULONG_PTR)(eip + 2);
                if ((op2 == 0x6F || op2 == 0x7F) && (modrm & 0xC0) != 0xC0)
                {
                    ULONG rReg = (modrm >> 3) & 7;
                    RecordPcMap(J, &em, baseOff, insnStart);
                    INT extra = EmitDecodeAddr32(&em, eip + 3, modrm, FALSE);
                    if (op2 == 0x6F)
                    {
                        ULONG pDst = MmxPin(rReg);
                        if (pDst != 0xFFU) EmitLDQ(&em, pDst, 0, REG_T9);
                        else { EmitLDQ(&em, REG_T10, 0, REG_T9); EmitMmxWr(&em, rReg, REG_T10); }
                    }
                    else
                    {
                        ULONG rSrc = EmitMmxRd(&em, rReg, REG_T10);
                        EmitSTQ(&em, rSrc, 0, REG_T9);
                    }
                    mmxSt = 1; eip += (ULONG)(3 + extra); instrs++; continue;
                }
                if ((modrm & 0xC0) == 0xC0)
                {
                    ULONG rReg = (modrm >> 3) & 7;
                    ULONG rRm  = modrm & 7;
                    if ((op2 == 0x60 || op2 == 0x67 || op2 == 0x68 ||
                         op2 == 0xD8 || op2 == 0xD9 || op2 == 0xDC || op2 == 0xDD) && !g_W64jHasMvi)
                    { eip = insnStart; break; }

                    if (op2 == 0x71 || op2 == 0x72 || op2 == 0x73)
                    {
                        UCHAR imm8 = *(const UCHAR *)(ULONG_PTR)(eip + 3);
                        if (rReg == 2 || rReg == 6)
                        {
                            ULONG rVal = EmitMmxRd(&em, rRm, REG_T9);
                            ULONG pDst = MmxPin(rRm);
                            ULONG rOut = (pDst != 0xFFU) ? pDst : REG_T9;
                            if (op2 == 0x73)
                            {
                                if (imm8 >= 64) EmitMOV(&em, REG_ZERO, rOut);
                                else if (rReg == 2) EmitSRL_I(&em, rVal, imm8, rOut);
                                else EmitSLL_I(&em, rVal, imm8, rOut);
                            }
                            else if (op2 == 0x71)
                            {
                                if (imm8 >= 16) EmitMOV(&em, REG_ZERO, rOut);
                                else if (imm8 > 0)
                                {
                                    USHORT keep = (rReg == 2) ? (USHORT)(0xFFFFU >> imm8) : (USHORT)((0xFFFFU << imm8) & 0xFFFFU);
                                    EmitMovImm16(&em, REG_T10, keep);
                                    EmitSLL_I(&em, REG_T10, 16, REG_T11); EmitBIS(&em, REG_T10, REG_T11, REG_T10);
                                    EmitSLL_I(&em, REG_T10, 32, REG_T11); EmitBIS(&em, REG_T10, REG_T11, REG_T10);
                                    if (rReg == 2) EmitSRL_I(&em, rVal, imm8, rOut);
                                    else           EmitSLL_I(&em, rVal, imm8, rOut);
                                    EmitAND(&em, rOut, REG_T10, rOut);
                                }
                            }
                            else
                            {
                                if (imm8 >= 32) EmitMOV(&em, REG_ZERO, rOut);
                                else if (imm8 > 0)
                                {
                                    ULONG keep = (rReg == 2) ? (0xFFFFFFFFU >> imm8) : (0xFFFFFFFFU << imm8);
                                    EmitMovImm32(&em, REG_T10, keep);
                                    EmitSLL_I(&em, REG_T10, 32, REG_T11); EmitBIS(&em, REG_T10, REG_T11, REG_T10);
                                    if (rReg == 2) EmitSRL_I(&em, rVal, imm8, rOut);
                                    else           EmitSLL_I(&em, rVal, imm8, rOut);
                                    EmitAND(&em, rOut, REG_T10, rOut);
                                }
                            }
                            EmitMmxWr(&em, rRm, rOut);
                            mmxSt = 1; eip += 4; instrs++; continue;
                        }
                        eip = insnStart; break;
                    }

                    if (op2 == 0x6E)
                    {
                        ULONG pDst = MmxPin(rReg);
                        ULONG rOut = (pDst != 0xFFU) ? pDst : REG_T9;
                        EmitZAPNOT_I(&em, g_RegMap[rRm], 0x0F, rOut);
                        EmitMmxWr(&em, rReg, rOut);
                    }
                    else if (op2 == 0x7E)
                    {
                        ULONG rSrc = EmitMmxRd(&em, rReg, REG_T9);
                        EmitWr32(&em, g_RegMap[rRm], rSrc);
                    }
                    else if (op2 == 0x6F) { EmitMmxWr(&em, rReg, EmitMmxRd(&em, rRm, REG_T9)); }
                    else if (op2 == 0x7F) { EmitMmxWr(&em, rRm,  EmitMmxRd(&em, rReg, REG_T9)); }
                    else
                    {
                        ULONG rA = EmitMmxRd(&em, rReg, REG_T9);
                        ULONG rB = EmitMmxRd(&em, rRm,  REG_T10);
                        ULONG pDst = MmxPin(rReg);
                        ULONG rOut = (pDst != 0xFFU) ? pDst : REG_T9;

                        if      (op2 == 0xDB) EmitAND(&em, rA, rB, rOut);
                        else if (op2 == 0xDF) EmitBIC(&em, rB, rA, rOut);
                        else if (op2 == 0xEB) EmitBIS(&em, rA, rB, rOut);
                        else if (op2 == 0xEF) EmitXOR(&em, rA, rB, rOut);
                        else if (op2 == 0xDC) { EmitORNOT(&em, REG_ZERO, rA, REG_T11); EmitMINUB8(&em, rB, REG_T11, REG_T11); EmitADDQ(&em, rA, REG_T11, rOut); }
                        else if (op2 == 0xD8) { EmitMAXUB8(&em, rA, rB, REG_T11); EmitSUBQ(&em, REG_T11, rB, rOut); }
                        else if (op2 == 0xDD) { EmitORNOT(&em, REG_ZERO, rA, REG_T11); EmitMINUW4(&em, rB, REG_T11, REG_T11); EmitADDQ(&em, rA, REG_T11, rOut); }
                        else if (op2 == 0xD9) { EmitMAXUW4(&em, rA, rB, REG_T11); EmitSUBQ(&em, REG_T11, rB, rOut); }
                        else if (op2 == 0x74) { EmitXOR(&em, rA, rB, REG_T11); EmitCMPBGE(&em, REG_ZERO, REG_T11, REG_A0); EmitLDA(&em, REG_A1, -1, REG_ZERO); EmitZAPNOT(&em, REG_A1, REG_A0, rOut); }
                        else if (op2 == 0x60) { EmitUNPKBW(&em, rA, REG_T11); EmitUNPKBW(&em, rB, REG_A0); EmitSLL_I(&em, REG_A0, 8, REG_A0); EmitBIS(&em, REG_T11, REG_A0, rOut); }
                        else if (op2 == 0x68) { EmitSRL_I(&em, rA, 32, REG_T11); EmitSRL_I(&em, rB, 32, REG_A0); EmitUNPKBW(&em, REG_T11, REG_T11); EmitUNPKBW(&em, REG_A0, REG_A0); EmitSLL_I(&em, REG_A0, 8, REG_A0); EmitBIS(&em, REG_T11, REG_A0, rOut); }
                        else if (op2 == 0x67)
                        {
                            EmitLDQ(&em, REG_A0, (SHORT)FIELD_OFFSET(W64J_GDP, Mask00FF), REG_S0);
                            EmitMAXSW4(&em, rA, REG_ZERO, REG_T11); EmitMINUW4(&em, REG_T11, REG_A0, REG_T11); EmitPKWB(&em, REG_T11, REG_T11);
                            EmitMAXSW4(&em, rB, REG_ZERO, REG_A1);  EmitMINUW4(&em, REG_A1,  REG_A0, REG_A1);  EmitPKWB(&em, REG_A1,  REG_A1);
                            EmitSLL_I(&em, REG_A1, 32, REG_A1); EmitBIS(&em, REG_T11, REG_A1, rOut);
                        }
                        else if (op2 == 0xFC || op2 == 0xFD || op2 == 0xF8 || op2 == 0xF9)
                        {
                            SHORT offLo = (SHORT)((op2 == 0xFC || op2 == 0xF8) ? FIELD_OFFSET(W64J_GDP, Mask7F) : FIELD_OFFSET(W64J_GDP, Mask7FFF));
                            SHORT offHi = (SHORT)((op2 == 0xFC || op2 == 0xF8) ? FIELD_OFFSET(W64J_GDP, Mask80) : FIELD_OFFSET(W64J_GDP, Mask8000));
                            EmitLDQ(&em, REG_A0, offLo, REG_S0); EmitLDQ(&em, REG_A1, offHi, REG_S0);
                            EmitXOR(&em, rA, rB, REG_V0); EmitAND(&em, REG_V0, REG_A1, REG_V0);
                            if (op2 == 0xFC || op2 == 0xFD) { EmitAND(&em, rA, REG_A0, REG_T11); EmitAND(&em, rB, REG_A0, REG_A0); EmitADDQ(&em, REG_T11, REG_A0, rOut); EmitXOR(&em, rOut, REG_V0, rOut); }
                            else                            { EmitBIS(&em, rA, REG_A1, REG_T11); EmitAND(&em, rB, REG_A0, REG_A0); EmitSUBQ(&em, REG_T11, REG_A0, rOut); EmitXOR(&em, rOut, REG_V0, rOut); EmitXOR(&em, rOut, REG_A1, rOut); }
                        }
                        else if (op2 == 0xFE || op2 == 0xFA)
                        {
                            EmitZAPNOT_I(&em, rA, 0x0F, REG_T11); EmitZAPNOT_I(&em, rB, 0x0F, REG_A0);
                            if (op2 == 0xFE) EmitADDQ(&em, REG_T11, REG_A0, REG_T11); else EmitSUBQ(&em, REG_T11, REG_A0, REG_T11);
                            EmitZAPNOT_I(&em, REG_T11, 0x0F, REG_T11);
                            EmitSRL_I(&em, rA, 32, REG_A0); EmitSRL_I(&em, rB, 32, REG_A1);
                            if (op2 == 0xFE) EmitADDQ(&em, REG_A0, REG_A1, REG_A0); else EmitSUBQ(&em, REG_A0, REG_A1, REG_A0);
                            EmitSLL_I(&em, REG_A0, 32, REG_A0); EmitBIS(&em, REG_T11, REG_A0, rOut);
                        }
                        else if (op2 == 0xD5)
                        {
                            EmitMOV(&em, REG_ZERO, REG_V0);
                            for (UCHAR lane = 0; lane < 4; lane++)
                            {
                                EmitEXTWL_I(&em, rA, (UCHAR)(lane * 2), REG_T11);
                                EmitEXTWL_I(&em, rB, (UCHAR)(lane * 2), REG_A0);
                                EmitMULQ(&em, REG_T11, REG_A0, REG_T11);
                                EmitINSWL_I(&em, REG_T11, (UCHAR)(lane * 2), REG_T11);
                                EmitBIS(&em, REG_V0, REG_T11, REG_V0);
                            }
                            EmitMOV(&em, REG_V0, rOut);
                        }
                        else if (op2 == 0xF5)
                        {
                            EmitEXTWL_I(&em, rA, 0, REG_T11); EmitSEXTW(&em, REG_T11, REG_T11);
                            EmitEXTWL_I(&em, rB, 0, REG_A0);  EmitSEXTW(&em, REG_A0,  REG_A0);
                            EmitMULQ(&em, REG_T11, REG_A0, REG_V0);
                            EmitEXTWL_I(&em, rA, 2, REG_T11); EmitSEXTW(&em, REG_T11, REG_T11);
                            EmitEXTWL_I(&em, rB, 2, REG_A0);  EmitSEXTW(&em, REG_A0,  REG_A0);
                            EmitMULQ(&em, REG_T11, REG_A0, REG_T11);
                            EmitADDQ(&em, REG_V0, REG_T11, REG_V0); EmitZAPNOT_I(&em, REG_V0, 0x0F, REG_V0);
                            EmitEXTWL_I(&em, rA, 4, REG_T11); EmitSEXTW(&em, REG_T11, REG_T11);
                            EmitEXTWL_I(&em, rB, 4, REG_A0);  EmitSEXTW(&em, REG_A0,  REG_A0);
                            EmitMULQ(&em, REG_T11, REG_A0, REG_A1);
                            EmitEXTWL_I(&em, rA, 6, REG_T11); EmitSEXTW(&em, REG_T11, REG_T11);
                            EmitEXTWL_I(&em, rB, 6, REG_A0);  EmitSEXTW(&em, REG_A0,  REG_A0);
                            EmitMULQ(&em, REG_T11, REG_A0, REG_T11);
                            EmitADDQ(&em, REG_A1, REG_T11, REG_A1); EmitSLL_I(&em, REG_A1, 32, REG_A1);
                            EmitBIS(&em, REG_V0, REG_A1, rOut);
                        }
                        EmitMmxWr(&em, rReg, rOut);
                    }
                    mmxSt = 1; eip += 3; instrs++; continue;
                }
                eip = insnStart; break;
            }
            if (op2 == 0xAF) /* IMUL r32, r32 */
            {
                UCHAR modrm = *(const UCHAR *)(ULONG_PTR)(eip + 2);
                if ((modrm & 0xC0) == 0xC0)
                {
                    EmitMULQ(&em, g_RegMap[(modrm >> 3) & 7], g_RegMap[modrm & 7], REG_T9);
                    EmitWr32(&em, g_RegMap[(modrm >> 3) & 7], REG_T9);
                    eip += 3; instrs++; continue;
                }
                eip = insnStart; break;
            }
            if ((op2 == 0xBC || op2 == 0xBD) && g_W64jHasCix) /* BSF / BSR via CIX */
            {
                UCHAR modrm = *(const UCHAR *)(ULONG_PTR)(eip + 2);
                if ((modrm & 0xC0) == 0xC0)
                {
                    ULONG dst = g_RegMap[(modrm >> 3) & 7];
                    EmitZAPNOT_I(&em, g_RegMap[modrm & 7], 0x0F, REG_T5);
                    if (op2 == 0xBC) EmitCTTZ(&em, REG_T5, REG_T9);
                    else { EmitCTLZ(&em, REG_T5, REG_T9); EmitLDA(&em, REG_T10, 63, REG_ZERO); EmitSUBQ(&em, REG_T10, REG_T9, REG_T9); }
                    EmitCMOVNE(&em, REG_T5, REG_T9, dst);
                    EmitLDA(&em, REG_T4, (SHORT)((W64J_FLAG_LOGIC << 8) | 32), REG_ZERO);
                    eip += 3; instrs++; continue;
                }
                eip = insnStart; break;
            }
            if (op2 == 0x44 || op2 == 0x45) /* CMOVE / CMOVNE */
            {
                UCHAR modrm = *(const UCHAR *)(ULONG_PTR)(eip + 2);
                if ((modrm & 0xC0) == 0xC0)
                {
                    EmitZAPNOT_I(&em, REG_T5, 0x0F, REG_T9);
                    if (op2 == 0x44) EmitCMOVEQ(&em, REG_T9, g_RegMap[modrm & 7], g_RegMap[(modrm >> 3) & 7]);
                    else             EmitCMOVNE(&em, REG_T9, g_RegMap[modrm & 7], g_RegMap[(modrm >> 3) & 7]);
                    eip += 3; instrs++; continue;
                }
                eip = insnStart; break;
            }
            if (op2 == 0xB6 || op2 == 0xB7) /* MOVZX r32, r8/r16/[mem] */
            {
                UCHAR modrm = *(const UCHAR *)(ULONG_PTR)(eip + 2);
                ULONG dst = g_RegMap[(modrm >> 3) & 7];
                if ((modrm & 0xC0) != 0xC0)
                {
                    RecordPcMap(J, &em, baseOff, insnStart);
                    INT extra = EmitDecodeAddr32(&em, eip + 3, modrm, FALSE);
                    if (op2 == 0xB6) EmitLDBU(&em, dst, 0, REG_T9);
                    else             EmitLDWU(&em, dst, 0, REG_T9);
                    eip += (ULONG)(3 + extra); instrs++; continue;
                }
                if (op2 == 0xB7) { EmitZAPNOT_I(&em, g_RegMap[modrm & 7], 0x03, dst); eip += 3; instrs++; continue; }
                eip = insnStart; break;
            }
            if (op2 == 0xBE || op2 == 0xBF) /* MOVSX r32, r/m8 / r/m16 via BWX sextb/sextw */
            {
                UCHAR modrm = *(const UCHAR *)(ULONG_PTR)(eip + 2);
                ULONG dst = g_RegMap[(modrm >> 3) & 7];
                if ((modrm & 0xC0) != 0xC0)
                {
                    RecordPcMap(J, &em, baseOff, insnStart);
                    INT extra = EmitDecodeAddr32(&em, eip + 3, modrm, FALSE);
                    if (op2 == 0xBE) { EmitLDBU(&em, REG_T10, 0, REG_T9); EmitSEXTB(&em, REG_T10, REG_T10); }
                    else             { EmitLDWU(&em, REG_T10, 0, REG_T9); EmitSEXTW(&em, REG_T10, REG_T10); }
                    EmitWr32(&em, dst, REG_T10);
                    eip += (ULONG)(3 + extra); instrs++; continue;
                }
                if (op2 == 0xBE) { EmitRd8(&em, modrm & 7, REG_T10); EmitSEXTB(&em, REG_T10, REG_T10); EmitWr32(&em, dst, REG_T10); }
                else             { EmitSEXTW(&em, g_RegMap[modrm & 7], REG_T10); EmitWr32(&em, dst, REG_T10); }
                eip += 3; instrs++; continue;
            }
            if (op2 == 0x94 || op2 == 0x95) /* SETE / SETNE r8 */
            {
                UCHAR modrm = *(const UCHAR *)(ULONG_PTR)(eip + 2);
                if ((modrm & 0xC0) == 0xC0)
                {
                    EmitZAPNOT_I(&em, REG_T5, (lastAluW == 8) ? 0x01 : 0x0F, REG_T9);
                    EmitCMPEQ_I(&em, REG_T9, 0, REG_T9);
                    if (op2 == 0x95) EmitXOR_I(&em, REG_T9, 1, REG_T9);
                    EmitWr8(&em, modrm & 7, REG_T9);
                    eip += 3; instrs++; continue;
                }
                eip = insnStart; break;
            }
            if (op2 >= 0x80 && op2 <= 0x8F) /* Jcc rel32 */
            {
                LONG rel32; memcpy(&rel32, (const void *)(ULONG_PTR)(eip + 2), 4);
                ULONG fallEip = eip + 6;
                ULONG targEip = (ULONG)((LONG)fallEip + rel32);
                if (EmitJcc32(&em, J, (UCHAR)(op2 & 0x0F), targEip, fallEip, loopTop, StartEip,
                              mmxSt, xmmSt, (USHORT)(instrs + 1), lastAluOp, lastAluW))
                {
                    instrs++; ended = TRUE; break;
                }
                eip = insnStart; break;
            }
            eip = insnStart; break;
        }

        /* E8 CALL rel32 */
        if (op == 0xE8 && !useFs)
        {
            LONG rel32; memcpy(&rel32, (const void *)(ULONG_PTR)(eip + 1), 4);
            ULONG retEip  = eip + 5;
            ULONG targEip = (ULONG)((LONG)retEip + rel32);
            RecordPcMap(J, &em, baseOff, insnStart);
            EmitSUBQ_I(&em, REG_T0, 4, REG_T0);
            EmitZAPNOT_I(&em, REG_T0, 0x0F, REG_T0);
            EmitMovImm32(&em, REG_T9, retEip);
            EmitSTL(&em, REG_T9, 0, REG_T0);
            instrs++;
            EmitADDQ_I(&em, REG_A3, (UCHAR)instrs, REG_A3);
            EmitChain32(&em, J, targEip, loopTop, StartEip, mmxSt, xmmSt);
            ended = TRUE; break;
        }

        /* C3 RET / C2 imm16 RET imm16 */
        if ((op == 0xC3 || op == 0xC2) && !useFs)
        {
            USHORT popImm = 0;
            if (op == 0xC2) memcpy(&popImm, (const void *)(ULONG_PTR)(eip + 1), 2);
            RecordPcMap(J, &em, baseOff, insnStart);
            EmitLDL(&em, REG_T9, 0, REG_T0);
            EmitLDA(&em, REG_T0, (SHORT)(4 + popImm), REG_T0);
            EmitZAPNOT_I(&em, REG_T0, 0x0F, REG_T0);
            instrs++;
            EmitADDQ_I(&em, REG_A3, (UCHAR)instrs, REG_A3);
            EmitIndirectDispatch(&em, J, mmxSt, xmmSt); /* NextIp in REG_T9 -> inline 64K hash dispatch! */
            ended = TRUE; break;
        }

        /* E2 LOOP rel8 */
        if (op == 0xE2 && !useFs)
        {
            CHAR rel = *(const CHAR *)(ULONG_PTR)(eip + 1);
            ULONG fallEip = eip + 2;
            ULONG targEip = (ULONG)((LONG)fallEip + (LONG)rel);
            instrs++;
            EmitADDQ_I(&em, REG_A3, (UCHAR)instrs, REG_A3);
            EmitZAPNOT_I(&em, REG_S3, 0x0F, REG_T9);
            EmitSUBQ_I(&em, REG_T9, 1, REG_T9);
            EmitWr32(&em, REG_S3, REG_T9);
            ULONG brFall = em.Count;
            EmitBEQ(&em, REG_S3, 0);
            EmitChain32(&em, J, targEip, loopTop, StartEip, mmxSt, xmmSt);
            em.Code[brFall] = EncBr(0x39, REG_S3, (LONG)(em.Count - brFall - 1));
            EmitChain32(&em, J, fallEip, loopTop, StartEip, mmxSt, xmmSt);
            ended = TRUE; break;
        }

        /* 70..7F: Jcc rel8 */
        if (op >= 0x70 && op <= 0x7F && !useFs)
        {
            CHAR rel = *(const CHAR *)(ULONG_PTR)(eip + 1);
            ULONG fallEip = eip + 2;
            ULONG targEip = (ULONG)((LONG)fallEip + (LONG)rel);
            if (EmitJcc32(&em, J, (UCHAR)(op & 0x0F), targEip, fallEip, loopTop, StartEip,
                          mmxSt, xmmSt, (USHORT)(instrs + 1), lastAluOp, lastAluW))
            {
                instrs++; ended = TRUE; break;
            }
            eip = insnStart; break;
        }

        /* EB JMP rel8 / E9 JMP rel32 */
        if ((op == 0xEB || op == 0xE9) && !useFs)
        {
            ULONG targEip;
            if (op == 0xEB) targEip = (ULONG)((LONG)(eip + 2) + (LONG)(*(const CHAR *)(ULONG_PTR)(eip + 1)));
            else { LONG r32; memcpy(&r32, (const void *)(ULONG_PTR)(eip + 1), 4); targEip = (ULONG)((LONG)(eip + 5) + r32); }
            instrs++;
            EmitADDQ_I(&em, REG_A3, (UCHAR)instrs, REG_A3);
            EmitChain32(&em, J, targEip, loopTop, StartEip, mmxSt, xmmSt);
            ended = TRUE; break;
        }

        eip = insnStart;
        break;
    }

    if (instrs == 0 || em.Overflow)
    {
        J->PcMapUsed = pcMapStart;
        return NULL;
    }

    if (!ended)
    {
        EmitADDQ_I(&em, REG_A3, (UCHAR)instrs, REG_A3);
        EmitChain32(&em, J, eip, loopTop, StartEip, mmxSt, xmmSt);
    }

    AlphaMemoryBarrier();
    AlphaImb();

    ULONG codeBytes = (em.Count * 4 + 15) & ~15U;
    J->ArenaUsed = baseOff + codeBytes;

    ent->GuestEip    = StartEip;
    ent->Generation  = J->Generation;
    ent->NativeCode  = (PVOID)(J->ArenaBase + baseOff);
    ent->GuestBytes  = (USHORT)(eip - StartEip);
    ent->GuestInstrs = instrs;
    ent->PcMapStart  = pcMapStart;
    ent->PcMapCount  = (USHORT)(J->PcMapUsed - pcMapStart);
    ent->ExecCount   = 0;

    J->BlocksCompiled++;
    return ent;
}

/* =========================================================================
 * Public API: Init, Destroy, Execute, Precise SEH Recovery, SMP Invalidation
 * ========================================================================= */
VOID Wow64X86JitProcessInit(VOID)
{
#if defined(__alpha__)
    ULONG64 raw = 0;
    __asm__ __volatile__("amask %1, %0" : "=r"(raw) : "r"(0x107ULL));
    g_W64jHasBwx = ((raw & 0x001ULL) == 0);
    g_W64jHasFix = ((raw & 0x002ULL) == 0);
    g_W64jHasCix = ((raw & 0x004ULL) == 0);
    g_W64jHasMvi = ((raw & 0x100ULL) == 0);
    DbgPrint("WOW64X86[JIT]: Alpha64 caps amask=0x%llx BWX=%d FIX=%d CIX=%d MVI=%d (ZERO_BASE_32)\n",
             (unsigned long long)raw, g_W64jHasBwx, g_W64jHasFix, g_W64jHasCix, g_W64jHasMvi);
#endif
}

VOID Wow64X86JitThreadInit(X86_CPU *Cpu)
{
    W64J_THREAD_CTX *J;
    PVOID arena = NULL;
    SIZE_T arenaSz = W64J_ARENA_SIZE;
    PVOID tbl = NULL;
    SIZE_T tblSz = W64J_HASH_ENTRIES * sizeof(W64J_HASH_ENTRY) +
                   W64J_HASH_ENTRIES * sizeof(USHORT) +
                   W64J_PCMAP_MAX * sizeof(W64J_PCMAP_ENTRY);

    if (!Cpu || !g_W64jHasBwx) return;

    J = (W64J_THREAD_CTX *)RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*J));
    if (!J) return;

    if (!NT_SUCCESS(NtAllocateVirtualMemory(NtCurrentProcess(), &arena, 0, &arenaSz,
                                            MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE)))
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, J);
        return;
    }
    if (!NT_SUCCESS(NtAllocateVirtualMemory(NtCurrentProcess(), &tbl, 0, &tblSz,
                                            MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)))
    {
        SIZE_T freeSz = 0;
        NtFreeVirtualMemory(NtCurrentProcess(), &arena, &freeSz, MEM_RELEASE);
        RtlFreeHeap(RtlGetProcessHeap(), 0, J);
        return;
    }

    J->ArenaBase  = (PUCHAR)arena;
    J->ArenaSize  = W64J_ARENA_SIZE;
    J->HashTable  = (W64J_HASH_ENTRY *)tbl;
    J->HotCount   = (USHORT *)((PUCHAR)tbl + W64J_HASH_ENTRIES * sizeof(W64J_HASH_ENTRY));
    J->PcMap      = (W64J_PCMAP_ENTRY *)((PUCHAR)J->HotCount + W64J_HASH_ENTRIES * sizeof(USHORT));
    J->Generation = 1;
    J->SeenEpoch  = g_W64jGlobalEpoch;

    W64jEmitTrampolines(J);

#if defined(_M_ALPHA64) || defined(__alpha__)
    J->ArenaFuncEntry.BeginAddress     = (ULONG_PTR)J->ArenaBase;
    J->ArenaFuncEntry.EndAddress       = (ULONG_PTR)(J->ArenaBase + J->ArenaSize);
    J->ArenaFuncEntry.ExceptionHandler = 0;
    J->ArenaFuncEntry.HandlerData      = 0;
    J->ArenaFuncEntry.PrologEndAddress = (ULONG_PTR)(J->ArenaBase + 9 * 4);
    J->FuncTableRegistered = RtlAddFunctionTable(&J->ArenaFuncEntry, 1, 0);
#endif

    Cpu->jit_ctx = J;
}

VOID Wow64X86JitThreadDestroy(X86_CPU *Cpu)
{
    W64J_THREAD_CTX *J;
    SIZE_T freeSz = 0;
    PVOID p;

    if (!Cpu || !Cpu->jit_ctx) return;
    J = (W64J_THREAD_CTX *)Cpu->jit_ctx;
    Cpu->jit_ctx = NULL;

    Wow64X86JitLogStats(Cpu);

#if defined(_M_ALPHA64) || defined(__alpha__)
    if (J->FuncTableRegistered)
        RtlDeleteFunctionTable(&J->ArenaFuncEntry);
#endif
    if (J->ArenaBase) { p = J->ArenaBase; NtFreeVirtualMemory(NtCurrentProcess(), &p, &freeSz, MEM_RELEASE); }
    if (J->HashTable) { p = J->HashTable; NtFreeVirtualMemory(NtCurrentProcess(), &p, &freeSz, MEM_RELEASE); }
    RtlFreeHeap(RtlGetProcessHeap(), 0, J);
}

static VOID W64jSyncEpoch(W64J_THREAD_CTX *J)
{
    LONG cur = g_W64jGlobalEpoch;
    if (cur == J->SeenEpoch) return;

    LONG delta = cur - J->SeenEpoch;
    if (delta < 0 || delta > 32)
    {
        W64jInvalidateAllLocal(J);
    }
    else
    {
        /* Selective range invalidation for recent BTCpuNotify* events */
        LONG head = g_W64jLogHead;
        for (LONG k = 0; k < delta; k++)
        {
            W64J_RANGE_ENTRY r = g_W64jRangeLog[(head - 1 - k) & (W64J_RANGE_LOG_SIZE - 1)];
            if (r.End <= r.Start) { W64jInvalidateAllLocal(J); break; }
            for (ULONG i = 0; i < W64J_HASH_ENTRIES; i++)
            {
                W64J_HASH_ENTRY *e = &J->HashTable[i];
                if (e->Generation == J->Generation && e->NativeCode != NULL)
                {
                    ULONG bStart = e->GuestEip;
                    ULONG bEnd   = e->GuestEip + e->GuestBytes;
                    if (bEnd > r.Start && bStart < r.End)
                        e->Generation = 0;
                }
            }
        }
    }
    J->SeenEpoch = cur;
}

int wow64x86_jit_try_exec(X86_CPU *Cpu)
{
    W64J_THREAD_CTX *J = (W64J_THREAD_CTX *)Cpu->jit_ctx;
    ULONG eip = Cpu->eip;
    ULONG hIdx;
    W64J_HASH_ENTRY *ent;
    W64J_GDP *gdp;

    if (!J || eip == Cpu->bop_addr) return 0;
    if (J->SeenEpoch != g_W64jGlobalEpoch) W64jSyncEpoch(J);

    hIdx = W64jHash(eip);
    ent  = &J->HashTable[hIdx];

    if (ent->GuestEip == eip && ent->Generation == J->Generation && ent->NativeCode == W64J_UNCOMPILABLE)
        return 0;

    if (!(ent->GuestEip == eip && ent->Generation == J->Generation && ent->NativeCode != NULL))
    {
        if (++J->HotCount[hIdx] < W64J_PROMOTE_THRESHOLD)
            return 0;
        ent = W64jCompileBlock(J, eip, Cpu->bop_addr);
        if (!ent)
        {
            J->HashTable[hIdx].GuestEip   = eip;
            J->HashTable[hIdx].Generation = J->Generation;
            J->HashTable[hIdx].NativeCode = W64J_UNCOMPILABLE;
            return 0;
        }
    }

    gdp = &J->Gdp;
    gdp->FsBase     = Cpu->fs_base;
    gdp->BopAddr    = Cpu->bop_addr;
    gdp->HashTable  = (ULONG64)(ULONG_PTR)J->HashTable;
    gdp->Eax        = Cpu->gpr[X86_REG_EAX];
    gdp->Ecx        = Cpu->gpr[X86_REG_ECX];
    gdp->Edx        = Cpu->gpr[X86_REG_EDX];
    gdp->Ebx        = Cpu->gpr[X86_REG_EBX];
    gdp->Esp        = Cpu->gpr[X86_REG_ESP];
    gdp->Ebp        = Cpu->gpr[X86_REG_EBP];
    gdp->Esi        = Cpu->gpr[X86_REG_ESI];
    gdp->Edi        = Cpu->gpr[X86_REG_EDI];
    gdp->Flags      = Cpu->eflags;
    gdp->LazyOp     = W64J_FLAG_NONE;
    gdp->LazyRes    = 0;
    gdp->LazyA      = 0;
    gdp->LazyB      = 0;
    gdp->SliceCount = 65536ULL;
    gdp->InstrsRan  = 0;
    gdp->ExitTramp  = (ULONG64)(ULONG_PTR)J->ExitTrampoline;
    gdp->GenShifted = ((ULONG64)J->Generation) << 32;
    memcpy(gdp->Mm, Cpu->st, sizeof(gdp->Mm));
    gdp->MmxState   = 0;
    gdp->Mask7F     = 0x7F7F7F7F7F7F7F7FULL;
    gdp->Mask80     = 0x8080808080808080ULL;
    gdp->Mask7FFF   = 0x7FFF7FFF7FFF7FFFULL;
    gdp->Mask8000   = 0x8000800080008000ULL;
    gdp->Mask00FF   = 0x00FF00FF00FF00FFULL;
    memcpy(gdp->Xmm, Cpu->xmm, sizeof(gdp->Xmm));
    gdp->XmmDirty   = 0;

    Cpu->cur_eip = eip;
    ULONG64 ran = ((W64J_ENTER_FN)J->EnterTrampoline)(gdp, ent->NativeCode);
    W64jMaterializeFlags(gdp);

    Cpu->gpr[X86_REG_EAX] = (uint32_t)gdp->Eax;
    Cpu->gpr[X86_REG_ECX] = (uint32_t)gdp->Ecx;
    Cpu->gpr[X86_REG_EDX] = (uint32_t)gdp->Edx;
    Cpu->gpr[X86_REG_EBX] = (uint32_t)gdp->Ebx;
    Cpu->gpr[X86_REG_ESP] = (uint32_t)gdp->Esp;
    Cpu->gpr[X86_REG_EBP] = (uint32_t)gdp->Ebp;
    Cpu->gpr[X86_REG_ESI] = (uint32_t)gdp->Esi;
    Cpu->gpr[X86_REG_EDI] = (uint32_t)gdp->Edi;
    Cpu->eip              = (uint32_t)gdp->NextIp;
    Cpu->eflags           = (uint32_t)gdp->Flags;
    if (gdp->MmxState == 1)
    {
        memcpy(Cpu->st, gdp->Mm, sizeof(gdp->Mm));
        Cpu->fpu_top = 0;
        Cpu->fpu_tw  = 0x0000;
    }
    else if (gdp->MmxState == 2)
    {
        memcpy(Cpu->st, gdp->Mm, sizeof(gdp->Mm));
        Cpu->fpu_tw = 0xFFFF;
    }
    if (gdp->XmmDirty)
        memcpy(Cpu->xmm, gdp->Xmm, sizeof(gdp->Xmm));

    Cpu->insn_count += ran;
    ent->ExecCount++;
    J->BlockExecs++;
    J->JitInstrs += ran;
    return 1;
}

BOOLEAN Wow64X86JitRecoverFault(X86_CPU *Cpu, PEXCEPTION_POINTERS Ptrs)
{
    W64J_THREAD_CTX *J;
    ULONG_PTR fir;
    ULONG relOff;

    if (!Cpu || !Cpu->jit_ctx || !Ptrs || !Ptrs->ContextRecord) return FALSE;
    J = (W64J_THREAD_CTX *)Cpu->jit_ctx;

#if defined(_M_ALPHA64) || defined(__alpha__)
    fir = (ULONG_PTR)Ptrs->ContextRecord->Fir;
    if (fir < (ULONG_PTR)J->ArenaBase || fir >= (ULONG_PTR)(J->ArenaBase + J->ArenaSize))
        return FALSE;

    relOff = (ULONG)(fir - (ULONG_PTR)J->ArenaBase);
    /* Binary-search PC_MAP for exact faulting guest EIP */
    ULONG lo = 0, hi = J->PcMapUsed, bestEip = Cpu->cur_eip;
    while (lo < hi)
    {
        ULONG mid = (lo + hi) >> 1;
        if (J->PcMap[mid].AlphaOff <= relOff) { bestEip = J->PcMap[mid].GuestEip; lo = mid + 1; }
        else hi = mid;
    }

    /* Extract live guest GPRs & LazyFlags from faulting Alpha64 CONTEXT */
    PCONTEXT ctx = Ptrs->ContextRecord;
    Cpu->gpr[X86_REG_EAX] = (uint32_t)ctx->IntS2;
    Cpu->gpr[X86_REG_ECX] = (uint32_t)ctx->IntS3;
    Cpu->gpr[X86_REG_EDX] = (uint32_t)ctx->IntS4;
    Cpu->gpr[X86_REG_EBX] = (uint32_t)ctx->IntS5;
    Cpu->gpr[X86_REG_ESP] = (uint32_t)ctx->IntT0;
    Cpu->gpr[X86_REG_EBP] = (uint32_t)ctx->IntT1;
    Cpu->gpr[X86_REG_ESI] = (uint32_t)ctx->IntT2;
    Cpu->gpr[X86_REG_EDI] = (uint32_t)ctx->IntT3;
    J->Gdp.LazyOp  = ctx->IntT4;
    J->Gdp.LazyRes = ctx->IntT5;
    J->Gdp.LazyA   = ctx->IntT6;
    W64jMaterializeFlags(&J->Gdp);
    Cpu->eflags  = (uint32_t)J->Gdp.Flags;
    Cpu->cur_eip = bestEip;
    Cpu->eip     = bestEip;
    J->FaultsRecovered++;
    return TRUE;
#else
    UNREFERENCED_PARAMETER(fir);
    UNREFERENCED_PARAMETER(relOff);
    return FALSE;
#endif
}

VOID Wow64X86JitNotifyInvalidateRange(PVOID Address, SIZE_T Size)
{
    ULONG start = (ULONG)(ULONG_PTR)Address;
    ULONG end   = (Size == 0) ? 0xFFFFFFFFU : (start + (ULONG)Size);
    LONG  slot  = (InterlockedIncrement(&g_W64jLogHead) - 1) & (W64J_RANGE_LOG_SIZE - 1);
    g_W64jRangeLog[slot].Start = start;
    g_W64jRangeLog[slot].End   = end;
    AlphaMemoryBarrier();
    g_W64jRangeLog[slot].Epoch = InterlockedIncrement(&g_W64jGlobalEpoch);
}

VOID Wow64X86JitNotifyInvalidateAll(VOID)
{
    LONG slot = (InterlockedIncrement(&g_W64jLogHead) - 1) & (W64J_RANGE_LOG_SIZE - 1);
    g_W64jRangeLog[slot].Start = 0;
    g_W64jRangeLog[slot].End   = 0; /* sentinel: full flush */
    AlphaMemoryBarrier();
    g_W64jRangeLog[slot].Epoch = InterlockedIncrement(&g_W64jGlobalEpoch);
}

VOID Wow64X86JitLogStats(X86_CPU *Cpu)
{
    W64J_THREAD_CTX *J = Cpu ? (W64J_THREAD_CTX *)Cpu->jit_ctx : NULL;
    if (!J || J->BlocksCompiled == 0) return;
    DbgPrint("WOW64X86[JIT]: blocks=%llu execs=%llu jit_insns=%llu total_insns=%llu faults=%llu\n",
             (unsigned long long)J->BlocksCompiled,
             (unsigned long long)J->BlockExecs,
             (unsigned long long)J->JitInstrs,
             (unsigned long long)Cpu->insn_count,
             (unsigned long long)J->FaultsRecovered);
}
