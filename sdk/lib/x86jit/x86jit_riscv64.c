/*
 * PROJECT:     LiberNT Unified x86 DBT Library (sdk/lib/x86jit)
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Complete 3-Tier x86-32 -> RISC-V 64 JIT Engine:
 *              - Tier 0 (interpreter) -> Tier 1 (fast baseline, slice-counted) ->
 *                Hot Promotion @ 256 -> Tier 2 Optimizing Pass (DFE + zext.w
 *                coalescing + LICM + RVV 1.0 / Zba / Zbb)
 *              - Full IR parity with Alpha64 Tier 2: ALU, IMUL, BSF/BSR,
 *                [reg+disp] 32/64-bit loads/stores (with JH7110 unaligned-safe
 *                guard), MMX ALU + immediate shifts (PSLL/PSRL W/D/Q), scalar
 *                IEEE-754 SSE2 FP, CLD, REP MOVSD, JZ/JNZ, LOOP, RET
 *              - 1 MB thread-local arenas (RV64 JAL +/-1 MB reach), 64K hash
 *                table, PC_MAP SEH recovery, and SMP epoch invalidation.
 */

#include <stddef.h>
#include <stdint.h>
#include "x86jit_riscv64.h"

#define RVIR_MAX_NODES 512U

typedef enum _RVIR_OP
{
    RVIR_NOP = 0,
    RVIR_MOV_IMM32,
    RVIR_ALU32_RR,   /* SubOp: 0=ADD, 1=OR, 4=AND, 5=SUB, 6=XOR, 7=CMP */
    RVIR_INC32,
    RVIR_DEC32,
    RVIR_IMUL32_RR,
    RVIR_BSF32,
    RVIR_BSR32,
    RVIR_LD32_MEM,   /* Dst = *(u32*)(GuestBase + Src + (int32)Imm) */
    RVIR_ST32_MEM,   /* *(u32*)(GuestBase + Dst + (int32)Imm) = Src */
    RVIR_MMX_BIN,    /* SubOp: 0F op2 */
    RVIR_MMX_SHIFT_I,/* SubOp: ((op2-0x71)<<4) | reg (2=SRL, 6=SLL), Imm=imm8 */
    RVIR_MMX_LD64,   /* MM[Dst] = *(u64*)(GuestBase + Src + (int32)Imm) */
    RVIR_MMX_ST64,   /* *(u64*)(GuestBase + Dst + (int32)Imm) = MM[Src] */
    RVIR_EMMS,
    RVIR_SSE2_SD,    /* SubOp: F2 0F op2 (51,58,59,5C,5E) */
    RVIR_CLD,
    RVIR_REP_MOVSD,
    RVIR_JCC_Z,      /* SubOp: 0=JZ, 1=JNZ; Imm = target EIP */
    RVIR_LOOP_REL8,
    RVIR_RET
} RVIR_OP;

#define RVIR_F_SETS_FLAGS 0x01U
#define RVIR_F_SKIP_ZEXT  0x02U
#define RVIR_F_READS_Z    0x04U

#define RVFL_CF  0x01U
#define RVFL_ZF  0x40U
#define RVFL_ALL 0xFFU

typedef struct _RVIR_NODE
{
    uint8_t  Op;
    uint8_t  SubOp;
    uint8_t  Dst;
    uint8_t  Src;
    uint8_t  Flags;
    uint8_t  X86Len;
    uint16_t Pad;
    uint32_t Imm;
    uint32_t GuestEip;
} RVIR_NODE;

typedef void (*RV64_JIT_FN)(RV64_X86_GDP *Gdp);

/* EAX..EDI -> s2..s9 (callee-saved) */
static const int g_RvRegMap[8] = {
    RV_S2, RV_S3, RV_S4, RV_S5, RV_S6, RV_S7, RV_S8, RV_S9
};

/* Global SMP invalidation epoch (mirrors Alpha64 BTCpuNotify* epoch design) */
static volatile uint32_t g_Rv64GlobalEpoch = 0;

void Rv64JitNotifyGlobalDirty(void)
{
    __atomic_add_fetch(&g_Rv64GlobalEpoch, 1U, __ATOMIC_SEQ_CST);
}

uint32_t Rv64JitGetGlobalEpoch(void)
{
    return __atomic_load_n(&g_Rv64GlobalEpoch, __ATOMIC_ACQUIRE);
}

/* Exact x86 32-bit EFLAGS materialization (CF, PF, AF, ZF, SF, OF) */
void Rv64MaterializeEflags(RV64_X86_GDP *Gdp)
{
    uint64_t op = Gdp->LazyOp;
    if (op == RV64_FLAG_NONE)
        return;

    uint32_t res = (uint32_t)Gdp->LazyRes;
    uint32_t a   = (uint32_t)Gdp->LazyA;
    uint32_t b   = (uint32_t)Gdp->LazyB;
    uint32_t ef  = (uint32_t)Gdp->Eflags;

    if (op == RV64_FLAG_BIT)
    {
        ef = (ef & ~0x40U) | ((a == 0U) ? 0x40U : 0U);
        Gdp->Eflags = ef;
        Gdp->LazyOp = RV64_FLAG_NONE;
        return;
    }

    uint32_t cf = ef & 0x01U;
    uint32_t of = 0;
    uint32_t af = ((a ^ b ^ res) & 0x10U) ? 0x10U : 0U;

    if (op == RV64_FLAG_ADD)
    {
        cf = (res < a) ? 1U : 0U;
        of = (((~(a ^ b) & (a ^ res)) >> 31) & 1U) ? 0x800U : 0U;
    }
    else if (op == RV64_FLAG_SUB)
    {
        cf = (a < b) ? 1U : 0U;
        of = ((((a ^ b) & (a ^ res)) >> 31) & 1U) ? 0x800U : 0U;
    }
    else if (op == RV64_FLAG_LOGIC)
    {
        cf = 0U;
        of = 0U;
        af = 0U;
    }
    else if (op == RV64_FLAG_INC)
    {
        /* INC preserves CF */
        of = (res == 0x80000000U) ? 0x800U : 0U;
    }
    else if (op == RV64_FLAG_DEC)
    {
        /* DEC preserves CF */
        of = (a == 0x80000000U) ? 0x800U : 0U;
    }

    uint32_t p = (res ^ (res >> 4)) & 0x0FU;
    uint32_t pf = ((0x6996U >> p) & 1U) ? 0U : 0x04U; /* PF=1 on even parity */
    uint32_t zf = (res == 0U) ? 0x40U : 0U;
    uint32_t sf = (res & 0x80000000U) ? 0x80U : 0U;

    ef = (ef & ~0x8D5U) | cf | pf | af | zf | sf | of;
    Gdp->Eflags = ef;
    Gdp->LazyOp = RV64_FLAG_NONE;
}

static inline uint32_t Rv64HashEip(uint32_t Eip)
{
    return (Eip ^ (Eip >> 16)) & (RV64_JIT_HASH_ENTRIES - 1U);
}

static void Rv64RecordPcMap(RV64_PCMAP_ENTRY *PcMap, uint32_t PcMapCap,
                            uint32_t *InOutUsed, uint32_t ArenaBaseOff,
                            const RISCV64_EMIT *E, uint32_t GuestEip)
{
    if (!PcMap || !InOutUsed || *InOutUsed >= PcMapCap)
        return;
    uint32_t off = ArenaBaseOff + E->Count * 4U;
    if (*InOutUsed > 0 && PcMap[*InOutUsed - 1U].HostOff == off)
    {
        PcMap[*InOutUsed - 1U].GuestEip = GuestEip;
        return;
    }
    PcMap[*InOutUsed].HostOff  = off;
    PcMap[*InOutUsed].GuestEip = GuestEip;
    (*InOutUsed)++;
}

/* Pinned MM0..MM2 in a4..a6 for RVA20 SWAR mode */
static int RvMmxPinGpr(int idx)
{
    if (idx == 0) return RV_A4;
    if (idx == 1) return RV_A5;
    if (idx == 2) return RV_A6;
    return -1;
}

static int RvMmxGprRd(RISCV64_EMIT *E, int idx, int scratch)
{
    int p = RvMmxPinGpr(idx);
    if (p >= 0) return p;
    RvLd(E, scratch, RV_S0, (int32_t)(offsetof(RV64_X86_GDP, Mm) + (size_t)idx * 8));
    return scratch;
}

static void RvMmxGprWr(RISCV64_EMIT *E, int idx, int val)
{
    int p = RvMmxPinGpr(idx);
    if (p >= 0) { if (val != p) RvMov(E, p, val); }
    else RvSd(E, val, RV_S0, (int32_t)(offsetof(RV64_X86_GDP, Mm) + (size_t)idx * 8));
}

/* Compute effective host address into RV_T0 = GuestBase (s1) + g_RvRegMap[baseReg] + disp */
static void EmitRvCalcEa(RISCV64_EMIT *E, int baseReg, int32_t disp, int hasZba)
{
    RvAdd(E, RV_T0, RV_S1, g_RvRegMap[baseReg]);
    if (disp != 0)
    {
        if (disp >= -2048 && disp <= 2047)
        {
            RvAddi(E, RV_T0, RV_T0, disp);
        }
        else
        {
            /* Sign-extended 32-bit displacement */
            uint32_t u = (uint32_t)disp;
            uint32_t hi = (u + 0x800U) >> 12;
            int32_t  lo = (int32_t)(u - (hi << 12));
            if (hi != 0) RvLui(E, RV_T1, hi & 0xFFFFFU);
            else         RvAddi(E, RV_T1, RV_ZERO, 0);
            if (lo != 0) RvAddiw(E, RV_T1, RV_T1, lo);
            RvAdd(E, RV_T0, RV_T0, RV_T1);
        }
    }
    (void)hasZba;
}

/* Unaligned-safe 32-bit load from (addrReg) -> dstReg (clobbers t1, t2) */
static void EmitRvLoad32Safe(RISCV64_EMIT *E, int dstReg, int addrReg, int fastUnaligned)
{
    if (fastUnaligned)
    {
        RvLwu(E, dstReg, addrReg, 0);
        return;
    }
    /* JH7110 (RISCV64_FAST_MISALIGNED_ACCESS=OFF): 1-load fast path when 4B-aligned,
     * byte-composed fallback when unaligned (zero hardware alignment traps!). */
    RvAndi(E, RV_T1, addrReg, 3);
    uint32_t brSlow = E->Count;
    RvBne(E, RV_T1, RV_ZERO, 0);
    RvLwu(E, dstReg, addrReg, 0);
    uint32_t brDone = E->Count;
    RvJal(E, RV_ZERO, 0);

    E->Code[brSlow] = RvEncB((int32_t)((E->Count - brSlow) * 4), RV_ZERO, RV_T1, 1);
    RvLbu(E, RV_T1, addrReg, 0);
    RvLbu(E, RV_T2, addrReg, 1); RvSlli(E, RV_T2, RV_T2, 8);  RvOr(E, RV_T1, RV_T1, RV_T2);
    RvLbu(E, RV_T2, addrReg, 2); RvSlli(E, RV_T2, RV_T2, 16); RvOr(E, RV_T1, RV_T1, RV_T2);
    RvLbu(E, RV_T2, addrReg, 3); RvSlli(E, RV_T2, RV_T2, 24); RvOr(E, dstReg, RV_T1, RV_T2);
    E->Code[brDone] = RvEncJ((int32_t)((E->Count - brDone) * 4), RV_ZERO);
}

/* Unaligned-safe 32-bit store valReg -> (addrReg) (clobbers t1, t2) */
static void EmitRvStore32Safe(RISCV64_EMIT *E, int valReg, int addrReg, int fastUnaligned)
{
    if (fastUnaligned)
    {
        RvSw(E, valReg, addrReg, 0);
        return;
    }
    RvAndi(E, RV_T1, addrReg, 3);
    uint32_t brSlow = E->Count;
    RvBne(E, RV_T1, RV_ZERO, 0);
    RvSw(E, valReg, addrReg, 0);
    uint32_t brDone = E->Count;
    RvJal(E, RV_ZERO, 0);

    E->Code[brSlow] = RvEncB((int32_t)((E->Count - brSlow) * 4), RV_ZERO, RV_T1, 1);
    RvSb(E, valReg, addrReg, 0);
    RvSrli(E, RV_T2, valReg, 8);  RvSb(E, RV_T2, addrReg, 1);
    RvSrli(E, RV_T2, valReg, 16); RvSb(E, RV_T2, addrReg, 2);
    RvSrli(E, RV_T2, valReg, 24); RvSb(E, RV_T2, addrReg, 3);
    E->Code[brDone] = RvEncJ((int32_t)((E->Count - brDone) * 4), RV_ZERO);
}

/* Unaligned-safe 64-bit load from (addrReg) -> dstReg (clobbers t1, t2, a7) */
static void EmitRvLoad64Safe(RISCV64_EMIT *E, int dstReg, int addrReg, int fastUnaligned)
{
    if (fastUnaligned)
    {
        RvLd(E, dstReg, addrReg, 0);
        return;
    }
    RvAndi(E, RV_T1, addrReg, 7);
    uint32_t brSlow = E->Count;
    RvBne(E, RV_T1, RV_ZERO, 0);
    RvLd(E, dstReg, addrReg, 0);
    uint32_t brDone = E->Count;
    RvJal(E, RV_ZERO, 0);

    E->Code[brSlow] = RvEncB((int32_t)((E->Count - brSlow) * 4), RV_ZERO, RV_T1, 1);
    RvLbu(E, RV_A7, addrReg, 0);
    for (int b = 1; b < 8; b++)
    {
        RvLbu(E, RV_T2, addrReg, b);
        RvSlli(E, RV_T2, RV_T2, (uint32_t)(b * 8));
        RvOr(E, RV_A7, RV_A7, RV_T2);
    }
    if (dstReg != RV_A7) RvMov(E, dstReg, RV_A7);
    E->Code[brDone] = RvEncJ((int32_t)((E->Count - brDone) * 4), RV_ZERO);
}

/* Unaligned-safe 64-bit store valReg -> (addrReg) (clobbers t1, t2) */
static void EmitRvStore64Safe(RISCV64_EMIT *E, int valReg, int addrReg, int fastUnaligned)
{
    if (fastUnaligned)
    {
        RvSd(E, valReg, addrReg, 0);
        return;
    }
    RvAndi(E, RV_T1, addrReg, 7);
    uint32_t brSlow = E->Count;
    RvBne(E, RV_T1, RV_ZERO, 0);
    RvSd(E, valReg, addrReg, 0);
    uint32_t brDone = E->Count;
    RvJal(E, RV_ZERO, 0);

    E->Code[brSlow] = RvEncB((int32_t)((E->Count - brSlow) * 4), RV_ZERO, RV_T1, 1);
    RvSb(E, valReg, addrReg, 0);
    for (int b = 1; b < 8; b++)
    {
        RvSrli(E, RV_T2, valReg, (uint32_t)(b * 8));
        RvSb(E, RV_T2, addrReg, b);
    }
    E->Code[brDone] = RvEncJ((int32_t)((E->Count - brDone) * 4), RV_ZERO);
}

/* =========================================================================
 * Frontend: Decode x86-32 byte stream into flat RVIR_NODE[]
 * ========================================================================= */
static uint32_t RvIrDecode(const uint8_t *Code, uint32_t Len, uint32_t StartEip,
                           RVIR_NODE *Nodes, uint32_t MaxNodes,
                           uint32_t *OutEndEip, int *OutIsSelfLoop)
{
    uint32_t pos = 0;
    uint32_t n = 0;
    int ended = 0;
    int selfLoop = 0;

    while (!ended && pos < Len && n < MaxNodes)
    {
        uint8_t op = Code[pos];
        RVIR_NODE *nd = &Nodes[n];
        nd->Op = RVIR_NOP; nd->SubOp = 0; nd->Dst = 0; nd->Src = 0;
        nd->Flags = 0; nd->X86Len = 0; nd->Pad = 0; nd->Imm = 0;
        nd->GuestEip = StartEip + pos;

        if (op == 0x90) { nd->Op = RVIR_NOP; nd->X86Len = 1; pos++; n++; continue; }
        if (op == 0xFC) { nd->Op = RVIR_CLD; nd->X86Len = 1; pos++; n++; continue; }
        if (op == 0xC3) { nd->Op = RVIR_RET; nd->X86Len = 1; pos++; n++; ended = 1; break; }

        if (op >= 0xB8 && op <= 0xBF && pos + 5 <= Len)
        {
            uint32_t imm = (uint32_t)Code[pos+1] | ((uint32_t)Code[pos+2] << 8) |
                           ((uint32_t)Code[pos+3] << 16) | ((uint32_t)Code[pos+4] << 24);
            nd->Op = RVIR_MOV_IMM32; nd->Dst = (uint8_t)(op - 0xB8); nd->Imm = imm; nd->X86Len = 5;
            pos += 5; n++; continue;
        }

        if (op >= 0x40 && op <= 0x4F)
        {
            nd->Op = (op < 0x48) ? RVIR_INC32 : RVIR_DEC32;
            nd->Dst = (uint8_t)(op & 7);
            nd->Flags = RVIR_F_SETS_FLAGS;
            nd->X86Len = 1;
            pos++; n++; continue;
        }

        if ((op == 0x01 || op == 0x03 || op == 0x09 || op == 0x0B ||
             op == 0x21 || op == 0x23 || op == 0x29 || op == 0x2B ||
             op == 0x31 || op == 0x33 || op == 0x39 || op == 0x3B) && pos + 2 <= Len)
        {
            uint8_t modrm = Code[pos + 1];
            if ((modrm & 0xC0) == 0xC0)
            {
                nd->Op = RVIR_ALU32_RR;
                nd->SubOp = (uint8_t)((op >> 3) & 7);
                nd->Dst = (op & 2) ? (uint8_t)((modrm >> 3) & 7) : (uint8_t)(modrm & 7);
                nd->Src = (op & 2) ? (uint8_t)(modrm & 7)        : (uint8_t)((modrm >> 3) & 7);
                nd->Flags = RVIR_F_SETS_FLAGS;
                nd->X86Len = 2;
                pos += 2; n++; continue;
            }
            break;
        }

        /* MOV r32, [r32+disp] (0x8B) and MOV [r32+disp], r32 (0x89) */
        if ((op == 0x89 || op == 0x8B) && pos + 2 <= Len)
        {
            uint8_t modrm = Code[pos + 1];
            uint8_t mod = (uint8_t)((modrm >> 6) & 3);
            uint8_t reg = (uint8_t)((modrm >> 3) & 7);
            uint8_t rm  = (uint8_t)(modrm & 7);
            if (mod == 3)
            {
                /* MOV r32, r32 -> ALU OR with same or dedicated MOV via ADD? Encode as MOV via OR?
                 * Better: encode as ALU32_RR SubOp=0xFE? Keep simple: MOV r,r as RVIR_ALU32_RR SubOp=8 */
                nd->Op = RVIR_ALU32_RR;
                nd->SubOp = 8; /* MOV r32, r32 */
                nd->Dst = (op == 0x8B) ? reg : rm;
                nd->Src = (op == 0x8B) ? rm  : reg;
                nd->X86Len = 2;
                pos += 2; n++; continue;
            }
            if (rm != 4 && !(mod == 0 && rm == 5))
            {
                int32_t disp = 0; uint32_t extra = 0;
                if (mod == 1)
                {
                    if (pos + 3 > Len) break;
                    disp = (int8_t)Code[pos + 2]; extra = 1;
                }
                else if (mod == 2)
                {
                    if (pos + 6 > Len) break;
                    disp = (int32_t)((uint32_t)Code[pos+2] | ((uint32_t)Code[pos+3] << 8) |
                                     ((uint32_t)Code[pos+4] << 16) | ((uint32_t)Code[pos+5] << 24));
                    extra = 4;
                }
                if (op == 0x89) { nd->Op = RVIR_ST32_MEM; nd->Dst = rm; nd->Src = reg; }
                else            { nd->Op = RVIR_LD32_MEM; nd->Dst = reg; nd->Src = rm; }
                nd->Imm = (uint32_t)disp;
                nd->X86Len = (uint8_t)(2 + extra);
                pos += 2 + extra; n++; continue;
            }
            break;
        }

        if (op == 0xF3 && pos + 2 <= Len && Code[pos + 1] == 0xA5)
        {
            nd->Op = RVIR_REP_MOVSD; nd->X86Len = 2;
            pos += 2; n++; continue;
        }

        if (op == 0xF2 && pos + 4 <= Len && Code[pos + 1] == 0x0F)
        {
            uint8_t op2 = Code[pos + 2], modrm = Code[pos + 3];
            if ((modrm & 0xC0) == 0xC0 &&
                (op2 == 0x51 || op2 == 0x58 || op2 == 0x59 || op2 == 0x5C || op2 == 0x5E))
            {
                nd->Op = RVIR_SSE2_SD; nd->SubOp = op2;
                nd->Dst = (uint8_t)((modrm >> 3) & 7);
                nd->Src = (uint8_t)(modrm & 7);
                nd->X86Len = 4;
                pos += 4; n++; continue;
            }
            break;
        }

        if (op == 0x0F && pos + 2 <= Len)
        {
            uint8_t op2 = Code[pos + 1];
            if (op2 == 0x77) { nd->Op = RVIR_EMMS; nd->X86Len = 2; pos += 2; n++; continue; }
            if (pos + 3 <= Len)
            {
                uint8_t modrm = Code[pos + 2];
                uint8_t mod = (uint8_t)((modrm >> 6) & 3);
                uint8_t reg = (uint8_t)((modrm >> 3) & 7);
                uint8_t rm  = (uint8_t)(modrm & 7);

                /* MOVQ mm, [r32+disp] (0F 6F) and MOVQ [r32+disp], mm (0F 7F) */
                if ((op2 == 0x6F || op2 == 0x7F) && mod != 3 && rm != 4 && !(mod == 0 && rm == 5))
                {
                    int32_t disp = 0; uint32_t extra = 0;
                    if (mod == 1)
                    {
                        if (pos + 4 > Len) break;
                        disp = (int8_t)Code[pos + 3]; extra = 1;
                    }
                    else if (mod == 2)
                    {
                        if (pos + 7 > Len) break;
                        disp = (int32_t)((uint32_t)Code[pos+3] | ((uint32_t)Code[pos+4] << 8) |
                                         ((uint32_t)Code[pos+5] << 16) | ((uint32_t)Code[pos+6] << 24));
                        extra = 4;
                    }
                    if (op2 == 0x6F) { nd->Op = RVIR_MMX_LD64; nd->Dst = reg; nd->Src = rm; }
                    else             { nd->Op = RVIR_MMX_ST64; nd->Dst = rm;  nd->Src = reg; }
                    nd->Imm = (uint32_t)disp;
                    nd->X86Len = (uint8_t)(3 + extra);
                    pos += 3 + extra; n++; continue;
                }

                /* PSRLW/D/Q (/2) and PSLLW/D/Q (/6) imm8 (0F 71/72/73) */
                if ((op2 == 0x71 || op2 == 0x72 || op2 == 0x73) && mod == 3 &&
                    (reg == 2 || reg == 6) && pos + 4 <= Len)
                {
                    nd->Op = RVIR_MMX_SHIFT_I;
                    nd->SubOp = (uint8_t)(((op2 - 0x71) << 4) | reg);
                    nd->Dst = rm;
                    nd->Imm = Code[pos + 3];
                    nd->X86Len = 4;
                    pos += 4; n++; continue;
                }

                if (mod == 3)
                {
                    if (op2 == 0xAF)
                    {
                        nd->Op = RVIR_IMUL32_RR; nd->Dst = reg; nd->Src = rm; nd->X86Len = 3;
                        pos += 3; n++; continue;
                    }
                    if (op2 == 0xBC || op2 == 0xBD)
                    {
                        nd->Op = (op2 == 0xBC) ? RVIR_BSF32 : RVIR_BSR32;
                        nd->Dst = reg; nd->Src = rm; nd->Flags = RVIR_F_SETS_FLAGS; nd->X86Len = 3;
                        pos += 3; n++; continue;
                    }
                    if (op2 == 0x60 || op2 == 0x74 || op2 == 0xD5 || op2 == 0xD8 ||
                        op2 == 0xDB || op2 == 0xDC || op2 == 0xDF || op2 == 0xEB ||
                        op2 == 0xEF || op2 == 0xF8 || op2 == 0xF9 || op2 == 0xFA ||
                        op2 == 0xFC || op2 == 0xFD || op2 == 0xFE)
                    {
                        nd->Op = RVIR_MMX_BIN; nd->SubOp = op2; nd->Dst = reg; nd->Src = rm; nd->X86Len = 3;
                        pos += 3; n++; continue;
                    }
                }
            }
            break;
        }

        if ((op == 0x74 || op == 0x75) && pos + 2 <= Len)
        {
            int8_t rel = (int8_t)Code[pos + 1];
            uint32_t fall = StartEip + pos + 2;
            uint32_t targ = (uint32_t)((int32_t)fall + (int32_t)rel);
            nd->Op = RVIR_JCC_Z; nd->SubOp = (uint8_t)(op == 0x75);
            nd->Flags = RVIR_F_READS_Z; nd->Imm = targ; nd->X86Len = 2;
            if (targ == StartEip) selfLoop = 1;
            pos += 2; n++; ended = 1; break;
        }

        if (op == 0xE2 && pos + 2 <= Len)
        {
            int8_t rel = (int8_t)Code[pos + 1];
            uint32_t fall = StartEip + pos + 2;
            uint32_t targ = (uint32_t)((int32_t)fall + (int32_t)rel);
            nd->Op = RVIR_LOOP_REL8; nd->Imm = targ; nd->X86Len = 2;
            if (targ == StartEip) selfLoop = 1;
            pos += 2; n++; ended = 1; break;
        }

        break;
    }

    if (OutEndEip)     *OutEndEip = StartEip + pos;
    if (OutIsSelfLoop) *OutIsSelfLoop = selfLoop;
    return n;
}

/* =========================================================================
 * Pass 1: Backward Dead-Flag Elimination (DFE)
 * ========================================================================= */
static uint32_t RvIrPassDeadFlags(RVIR_NODE *Nodes, uint32_t Count, int IsSelfLoop)
{
    uint32_t elim = 0;
    uint8_t live = RVFL_ALL;

    if (IsSelfLoop && Count > 0)
    {
        uint8_t lastOp = Nodes[Count - 1].Op;
        if (lastOp == RVIR_LOOP_REL8 || lastOp == RVIR_JCC_Z)
            live = 0;
    }

    for (int32_t i = (int32_t)Count - 1; i >= 0; i--)
    {
        RVIR_NODE *nd = &Nodes[i];
        if (nd->Flags & RVIR_F_READS_Z)
            live |= RVFL_ZF;
        if (nd->Flags & RVIR_F_SETS_FLAGS)
        {
            uint8_t writes = (nd->Op == RVIR_INC32 || nd->Op == RVIR_DEC32)
                             ? (uint8_t)(RVFL_ALL & ~RVFL_CF) : RVFL_ALL;
            if ((writes & live) == 0)
            {
                nd->Flags &= (uint8_t)~RVIR_F_SETS_FLAGS;
                elim++;
            }
            else
            {
                live &= (uint8_t)~writes;
            }
        }
    }
    return elim;
}

/* =========================================================================
 * Pass 2: 32-bit Zero-Extension Coalescing (eliminates redundant zext.w)
 * ========================================================================= */
static uint32_t RvIrPassCoalesceZext(RVIR_NODE *Nodes, uint32_t Count)
{
    uint32_t elim = 0;
    for (uint32_t i = 0; i < Count; i++)
    {
        RVIR_NODE *nd = &Nodes[i];
        if (nd->Op != RVIR_ALU32_RR && nd->Op != RVIR_IMUL32_RR &&
            nd->Op != RVIR_INC32 && nd->Op != RVIR_DEC32)
            continue;
        if (nd->Op == RVIR_ALU32_RR && (nd->SubOp == 7 || nd->SubOp == 8)) continue;
        if (nd->Op == RVIR_ALU32_RR && (nd->Flags & RVIR_F_SETS_FLAGS) &&
            (nd->SubOp == 1 || nd->SubOp == 4 || nd->SubOp == 6))
            continue;

        uint8_t dst = nd->Dst;
        int safe = 0;
        for (uint32_t j = i + 1; j < Count; j++)
        {
            RVIR_NODE *nx = &Nodes[j];
            /* Never skip zext if dst is used as a memory base pointer (64-bit add!) */
            if ((nx->Op == RVIR_LD32_MEM && nx->Src == dst) ||
                (nx->Op == RVIR_ST32_MEM && nx->Dst == dst) ||
                (nx->Op == RVIR_MMX_LD64 && nx->Src == dst) ||
                (nx->Op == RVIR_MMX_ST64 && nx->Dst == dst) ||
                nx->Op == RVIR_REP_MOVSD)
            {
                safe = 0;
                break;
            }
            if (nx->Op == RVIR_ALU32_RR || nx->Op == RVIR_IMUL32_RR ||
                nx->Op == RVIR_INC32 || nx->Op == RVIR_DEC32)
            {
                if (nx->Dst == dst && nx->SubOp != 7) { safe = 1; break; }
                continue;
            }
            if (nx->Op == RVIR_BSF32 || nx->Op == RVIR_BSR32)
            {
                if (nx->Dst == dst) { safe = 1; break; }
                continue;
            }
            if (nx->Op == RVIR_ST32_MEM && nx->Src == dst)
            {
                /* sw only stores low 32 bits, keep scanning */
                continue;
            }
            if (nx->Op == RVIR_JCC_Z || nx->Op == RVIR_LOOP_REL8 || nx->Op == RVIR_RET)
            {
                safe = 1;
                break;
            }
            break;
        }
        if (safe)
        {
            nd->Flags |= RVIR_F_SKIP_ZEXT;
            elim++;
        }
    }
    return elim;
}

/* Software 32-bit BSF (trailing zero count) for RVA20 without Zbb */
static void EmitRvSoftBsf32(RISCV64_EMIT *E, int rd, int srcReg)
{
    RvZeroExt32(E, RV_T0, srcReg, 0);
    uint32_t brZero = E->Count;
    RvBeq(E, RV_T0, RV_ZERO, 0);
    RvSub(E, RV_T1, RV_ZERO, RV_T0);
    RvAnd(E, RV_T0, RV_T0, RV_T1);
    RvAddi(E, rd, RV_ZERO, 0);

    RvSrli(E, RV_T1, RV_T0, 16);
    RvAndi(E, RV_T2, RV_T0, 0xFF);
    RvSrli(E, RV_A7, RV_T0, 8);
    RvAndi(E, RV_A7, RV_A7, 0xFF);
    RvOr(E, RV_T2, RV_T2, RV_A7);
    RvBne(E, RV_T2, RV_ZERO, 12);
    RvAddi(E, rd, rd, 16);
    RvMov(E, RV_T0, RV_T1);

    RvAndi(E, RV_T2, RV_T0, 0xFF);
    RvBne(E, RV_T2, RV_ZERO, 12);
    RvAddi(E, rd, rd, 8);
    RvSrli(E, RV_T0, RV_T0, 8);

    RvAndi(E, RV_T2, RV_T0, 0x0F);
    RvBne(E, RV_T2, RV_ZERO, 12);
    RvAddi(E, rd, rd, 4);
    RvSrli(E, RV_T0, RV_T0, 4);

    RvAndi(E, RV_T2, RV_T0, 0x03);
    RvBne(E, RV_T2, RV_ZERO, 12);
    RvAddi(E, rd, rd, 2);
    RvSrli(E, RV_T0, RV_T0, 2);

    RvAndi(E, RV_T2, RV_T0, 1);
    RvBne(E, RV_T2, RV_ZERO, 8);
    RvAddi(E, rd, rd, 1);

    E->Code[brZero] = RvEncB((int32_t)((E->Count - brZero) * 4), RV_ZERO, RV_T0, 0);
}

/* Software 32-bit BSR (highest set bit index) for RVA20 without Zbb */
static void EmitRvSoftBsr32(RISCV64_EMIT *E, int rd, int srcReg)
{
    RvZeroExt32(E, RV_T0, srcReg, 0);
    uint32_t brZero = E->Count;
    RvBeq(E, RV_T0, RV_ZERO, 0);
    RvAddi(E, rd, RV_ZERO, 0);

    RvSrli(E, RV_T1, RV_T0, 16);
    RvBeq(E, RV_T1, RV_ZERO, 12);
    RvAddi(E, rd, rd, 16);
    RvMov(E, RV_T0, RV_T1);

    RvSrli(E, RV_T1, RV_T0, 8);
    RvBeq(E, RV_T1, RV_ZERO, 12);
    RvAddi(E, rd, rd, 8);
    RvMov(E, RV_T0, RV_T1);

    RvSrli(E, RV_T1, RV_T0, 4);
    RvBeq(E, RV_T1, RV_ZERO, 12);
    RvAddi(E, rd, rd, 4);
    RvMov(E, RV_T0, RV_T1);

    RvSrli(E, RV_T1, RV_T0, 2);
    RvBeq(E, RV_T1, RV_ZERO, 12);
    RvAddi(E, rd, rd, 2);
    RvMov(E, RV_T0, RV_T1);

    RvSrli(E, RV_T1, RV_T0, 1);
    RvBeq(E, RV_T1, RV_ZERO, 8);
    RvAddi(E, rd, rd, 1);

    E->Code[brZero] = RvEncB((int32_t)((E->Count - brZero) * 4), RV_ZERO, RV_T0, 0);
}

static void EmitRvEnsureVtype(RISCV64_EMIT *E, uint32_t avl, uint32_t vtype,
                              uint32_t *curAvl, uint32_t *curVtype)
{
    if (*curAvl != avl || *curVtype != vtype)
    {
        RvVsetivli(E, RV_ZERO, avl, vtype);
        *curAvl = avl;
        *curVtype = vtype;
    }
}

/* Emit shared epilogue sequence writing NextEip, InstrsRan, GPR/MMX/XMM state */
static void EmitRvEpilogue(RISCV64_EMIT *E, uint32_t nextEip, int hasRepMovsd,
                           uint8_t mmxMask, uint8_t xmmMask, uint32_t mmxDirtyVal,
                           int useRvv, int hasZba)
{
    for (int r = 0; r < 8; r++)
    {
        if (!hasRepMovsd)
            RvZeroExt32(E, g_RvRegMap[r], g_RvRegMap[r], hasZba);
        RvSd(E, g_RvRegMap[r], RV_S0, (int32_t)(offsetof(RV64_X86_GDP, Gpr) + (size_t)r * 8));
    }

    if (mmxMask)
    {
        if (useRvv)
        {
            RvVsetivli(E, RV_ZERO, 8, RV_VTYPE_E8_M1);
            for (int m = 0; m < 8; m++)
            {
                if (mmxMask & (1U << m))
                {
                    RvAddi(E, RV_T0, RV_S0, (int32_t)(offsetof(RV64_X86_GDP, Mm) + (size_t)m * 8));
                    RvVse8V(E, 8 + m, RV_T0);
                }
            }
        }
        else
        {
            for (int m = 0; m < 3; m++)
            {
                if (mmxMask & (1U << m))
                    RvSd(E, RvMmxPinGpr(m), RV_S0, (int32_t)(offsetof(RV64_X86_GDP, Mm) + (size_t)m * 8));
            }
        }
    }
    if (mmxDirtyVal)
    {
        RvAddi(E, RV_T0, RV_ZERO, (int32_t)mmxDirtyVal);
        RvSw(E, RV_T0, RV_S0, (int32_t)offsetof(RV64_X86_GDP, MmxDirty));
    }
    if (xmmMask)
    {
        for (int x = 0; x < 8; x++)
        {
            if (xmmMask & (1U << x))
                RvFsd(E, x, RV_S0, (int32_t)(offsetof(RV64_X86_GDP, Xmm) + (size_t)x * 16));
        }
        RvAddi(E, RV_T0, RV_ZERO, 1);
        RvSw(E, RV_T0, RV_S0, (int32_t)offsetof(RV64_X86_GDP, XmmDirty));
    }

    RvSd(E, RV_S11, RV_S0, (int32_t)offsetof(RV64_X86_GDP, InstrsRan));
    RvMovImm32(E, RV_T0, nextEip, hasZba);
    RvSd(E, RV_T0, RV_S0, (int32_t)offsetof(RV64_X86_GDP, NextEip));

    /* Restore callee-saved registers & return */
    RvLd(E, RV_RA,  RV_SP, 0);
    RvLd(E, RV_S0,  RV_SP, 8);
    RvLd(E, RV_S1,  RV_SP, 16);
    for (int r = 0; r < 8; r++)
        RvLd(E, g_RvRegMap[r], RV_SP, 24 + r * 8);
    RvLd(E, RV_S10, RV_SP, 88);
    RvLd(E, RV_S11, RV_SP, 96);
    RvAddi(E, RV_SP, RV_SP, 112);
    RvRet(E);
}

/* =========================================================================
 * Core Compiler (shared by Tier 1 Baseline & Tier 2 Optimizing Pass)
 * ========================================================================= */
static int Rv64CompileCore(const uint8_t *GuestCode,
                           uint32_t CodeLen,
                           uint32_t StartEip,
                           const RISCV64_CAPS *Caps,
                           int IsTier2,
                           uint32_t *OutBuf,
                           uint32_t OutCap,
                           RV64_PCMAP_ENTRY *PcMap,
                           uint32_t PcMapCap,
                           uint32_t *InOutPcMapUsed,
                           uint32_t ArenaBaseOff,
                           uint32_t *OutEndEip,
                           int *OutIsSelfLoop,
                           RV64_T2_STATS *OutStats)
{
    RVIR_NODE nodes[RVIR_MAX_NODES];
    uint32_t endEip = StartEip;
    int isSelfLoop = 0;

    if (!GuestCode || !Caps || !OutBuf || OutCap < 64)
        return 0;

    uint32_t count = RvIrDecode(GuestCode, CodeLen, StartEip, nodes, RVIR_MAX_NODES, &endEip, &isSelfLoop);
    if (count == 0)
        return 0;

    uint32_t deadFlags = 0, zextsElim = 0, licmCount = 0;
    if (IsTier2)
    {
        /* Tier 2 Passes 1 & 2: DFE + 32-bit zero-extension coalescing */
        deadFlags = RvIrPassDeadFlags(nodes, count, isSelfLoop);
        zextsElim = RvIrPassCoalesceZext(nodes, count);
    }

    /* Scan touched MMX/XMM registers and features */
    uint8_t mmxMask = 0, xmmMask = 0;
    int hasEmms = 0, hasRepMovsd = 0;
    int usesMmxMask7F = 0, usesMmxMask7FFF = 0, usesPcmpeqb = 0;
    for (uint32_t i = 0; i < count; i++)
    {
        RVIR_NODE *nd = &nodes[i];
        if (nd->Op == RVIR_MMX_BIN)
        {
            mmxMask |= (uint8_t)((1U << nd->Dst) | (1U << nd->Src));
            uint8_t op2 = nd->SubOp;
            if (op2 == 0xFC || op2 == 0xF8 || op2 == 0xDC || op2 == 0xD8 || op2 == 0x74)
                usesMmxMask7F = 1;
            if (op2 == 0xFD || op2 == 0xF9)
                usesMmxMask7FFF = 1;
            if (op2 == 0x74)
                usesPcmpeqb = 1;
        }
        else if (nd->Op == RVIR_MMX_SHIFT_I)
        {
            mmxMask |= (uint8_t)(1U << nd->Dst);
        }
        else if (nd->Op == RVIR_MMX_LD64)
        {
            mmxMask |= (uint8_t)(1U << nd->Dst);
        }
        else if (nd->Op == RVIR_MMX_ST64)
        {
            mmxMask |= (uint8_t)(1U << nd->Src);
        }
        else if (nd->Op == RVIR_EMMS)
        {
            hasEmms = 1;
        }
        else if (nd->Op == RVIR_SSE2_SD)
        {
            xmmMask |= (uint8_t)((1U << nd->Dst) | (1U << nd->Src));
        }
        else if (nd->Op == RVIR_REP_MOVSD)
        {
            hasRepMovsd = 1;
        }
    }

    /* Tier 1 always compiles fast baseline (no LICM, SWAR MMX, scalar REP MOVSD).
     * Tier 2 activates LICM + Zba/Zbb + RVV 1.0 when supported in Caps! */
    int useRvv        = (IsTier2 && Caps->HasV != 0);
    int hasZba        = (Caps->HasZba != 0);
    int hasZbb        = (IsTier2 && Caps->HasZbb != 0);
    int fastUnaligned = (Caps->FastUnaligned != 0);
    int hoistSwar     = (IsTier2 && mmxMask != 0 && !useRvv);

    RISCV64_EMIT em = { OutBuf, 0, OutCap, 0 };

    /* ---- Prologue: save ra + s0..s11 on 16-byte aligned stack (112 bytes) ---- */
    RvAddi(&em, RV_SP, RV_SP, -112);
    RvSd(&em, RV_RA,  RV_SP, 0);
    RvSd(&em, RV_S0,  RV_SP, 8);
    RvSd(&em, RV_S1,  RV_SP, 16);
    for (int r = 0; r < 8; r++)
        RvSd(&em, g_RvRegMap[r], RV_SP, 24 + r * 8);
    RvSd(&em, RV_S10, RV_SP, 88);
    RvSd(&em, RV_S11, RV_SP, 96);

    RvMov(&em, RV_S0, RV_A0); /* s0 = Gdp */
    RvLd(&em, RV_S1,  RV_S0, (int32_t)offsetof(RV64_X86_GDP, GuestBase));
    RvLd(&em, RV_S10, RV_S0, (int32_t)offsetof(RV64_X86_GDP, SliceCount));
    RvMov(&em, RV_S11, RV_ZERO); /* InstrsRan = 0 */

    for (int r = 0; r < 8; r++)
        RvLd(&em, g_RvRegMap[r], RV_S0, (int32_t)(offsetof(RV64_X86_GDP, Gpr) + (size_t)r * 8));

    /* Preheader: load live MMX / XMM registers & hoist LICM invariants */
    uint32_t curAvl = 0, curVtype = 0;
    if (mmxMask)
    {
        if (useRvv)
        {
            EmitRvEnsureVtype(&em, 8, RV_VTYPE_E8_M1, &curAvl, &curVtype);
            for (int m = 0; m < 8; m++)
            {
                if (mmxMask & (1U << m))
                {
                    RvAddi(&em, RV_T0, RV_S0, (int32_t)(offsetof(RV64_X86_GDP, Mm) + (size_t)m * 8));
                    RvVle8V(&em, 8 + m, RV_T0);
                }
            }
            if (usesPcmpeqb)
            {
                RvVmvVI(&em, 1, 0);
                licmCount++;
            }
        }
        else
        {
            for (int m = 0; m < 3; m++)
            {
                if (mmxMask & (1U << m))
                    RvLd(&em, RvMmxPinGpr(m), RV_S0, (int32_t)(offsetof(RV64_X86_GDP, Mm) + (size_t)m * 8));
            }
            if (hoistSwar)
            {
                if (usesMmxMask7F)
                {
                    RvLd(&em, RV_T3, RV_S0, (int32_t)offsetof(RV64_X86_GDP, Mask7F));
                    RvLd(&em, RV_T4, RV_S0, (int32_t)offsetof(RV64_X86_GDP, Mask80));
                    licmCount += 2;
                }
                if (usesMmxMask7FFF)
                {
                    RvLd(&em, RV_T5, RV_S0, (int32_t)offsetof(RV64_X86_GDP, Mask7FFF));
                    RvLd(&em, RV_T6, RV_S0, (int32_t)offsetof(RV64_X86_GDP, Mask8000));
                    licmCount += 2;
                }
            }
        }
    }
    if (xmmMask)
    {
        for (int x = 0; x < 8; x++)
        {
            if (xmmMask & (1U << x))
                RvFld(&em, x, RV_S0, (int32_t)(offsetof(RV64_X86_GDP, Xmm) + (size_t)x * 16));
        }
    }

    /* Precompute final live flag writer & preceding CF writer for exact exit EFLAGS
     * without slowing down earlier ops or flag-free self-loops! */
    int32_t lastFlagIdx = -1, lastCfIdx = -1;
    int epilogueDecFlags = 0;
    if (isSelfLoop && count >= 2 &&
        nodes[count - 1].Op == RVIR_JCC_Z && nodes[count - 2].Op == RVIR_DEC32)
    {
        /* Hot self-loop ending in DEC r32; Jcc: capture DEC flags in epilogue (0 loop overhead!) */
        epilogueDecFlags = 1;
    }
    else
    {
        for (uint32_t i = 0; i < count; i++)
        {
            RVIR_NODE *nd = &nodes[i];
            if (nd->Op == RVIR_ALU32_RR && nd->SubOp != 8)
            {
                lastFlagIdx = (int32_t)i;
                lastCfIdx   = (int32_t)i;
            }
            else if (nd->Op == RVIR_INC32 || nd->Op == RVIR_DEC32 ||
                     nd->Op == RVIR_BSF32 || nd->Op == RVIR_BSR32)
            {
                lastFlagIdx = (int32_t)i;
            }
        }
    }

    /* ---- Loop Body Top ---- */
    uint32_t loopTop = em.Count;
    if (isSelfLoop) { curAvl = 0; curVtype = 0; }

    int zfReg = -1;
    int needAltExit = 0;
    uint32_t brAltExit = 0;
    uint32_t altNextEip = StartEip;

    for (uint32_t i = 0; i < count; i++)
    {
        RVIR_NODE *nd = &nodes[i];
        int needFlags = (nd->Flags & RVIR_F_SETS_FLAGS) != 0;
        int skipZext  = (nd->Flags & RVIR_F_SKIP_ZEXT) != 0;
        int saveFull  = ((int32_t)i == lastFlagIdx);
        int saveCfOnly= ((int32_t)i == lastCfIdx && lastCfIdx < lastFlagIdx);

        switch (nd->Op)
        {
            case RVIR_NOP:
            case RVIR_CLD:
            case RVIR_EMMS:
                break;

            case RVIR_MOV_IMM32:
                RvMovImm32(&em, g_RvRegMap[nd->Dst], nd->Imm, hasZba);
                break;

            case RVIR_ALU32_RR:
            {
                int rd = g_RvRegMap[nd->Dst], rs = g_RvRegMap[nd->Src];
                if (nd->SubOp == 8) { if (rd != rs) RvMov(&em, rd, rs); break; }

                if (saveFull)
                {
                    RvZeroExt32(&em, RV_T1, rd, hasZba);
                    RvZeroExt32(&em, RV_T2, rs, hasZba);
                    RvSd(&em, RV_T1, RV_S0, (int32_t)offsetof(RV64_X86_GDP, LazyA));
                    RvSd(&em, RV_T2, RV_S0, (int32_t)offsetof(RV64_X86_GDP, LazyB));
                }
                else if (saveCfOnly)
                {
                    RvZeroExt32(&em, RV_T1, rd, hasZba);
                    RvZeroExt32(&em, RV_T2, rs, hasZba);
                }

                if      (nd->SubOp == 0) RvAddw(&em, rd, rd, rs);
                else if (nd->SubOp == 1) RvOr(&em, rd, rd, rs);
                else if (nd->SubOp == 4) RvAnd(&em, rd, rd, rs);
                else if (nd->SubOp == 5) RvSubw(&em, rd, rd, rs);
                else if (nd->SubOp == 6) RvXor(&em, rd, rd, rs);
                else if (nd->SubOp == 7) { RvSubw(&em, RV_T0, rd, rs); zfReg = RV_T0; }

                int resReg = (nd->SubOp == 7) ? RV_T0 : rd;
                if (nd->SubOp != 7 && !skipZext) RvZeroExt32(&em, rd, rd, hasZba);
                if (nd->SubOp != 7 && needFlags) zfReg = rd;

                if (saveFull)
                {
                    uint32_t lOp = (nd->SubOp == 0) ? (uint32_t)RV64_FLAG_ADD :
                                   ((nd->SubOp == 5 || nd->SubOp == 7) ? (uint32_t)RV64_FLAG_SUB : (uint32_t)RV64_FLAG_LOGIC);
                    RvZeroExt32(&em, RV_T1, resReg, hasZba);
                    RvSd(&em, RV_T1, RV_S0, (int32_t)offsetof(RV64_X86_GDP, LazyRes));
                    RvAddi(&em, RV_T2, RV_ZERO, (int32_t)lOp);
                    RvSd(&em, RV_T2, RV_S0, (int32_t)offsetof(RV64_X86_GDP, LazyOp));
                }
                else if (saveCfOnly)
                {
                    /* Update bit 0 (CF) of Gdp->Eflags so trailing INC/DEC preserves it! */
                    if (nd->SubOp == 0)
                    {
                        RvZeroExt32(&em, RV_A7, resReg, hasZba);
                        RvSltu(&em, RV_A7, RV_A7, RV_T1); /* CF = (res < a) */
                    }
                    else if (nd->SubOp == 5 || nd->SubOp == 7)
                    {
                        RvSltu(&em, RV_A7, RV_T1, RV_T2); /* CF = (a < b) */
                    }
                    else
                    {
                        RvMov(&em, RV_A7, RV_ZERO);       /* LOGIC clears CF */
                    }
                    RvLd(&em, RV_T1, RV_S0, (int32_t)offsetof(RV64_X86_GDP, Eflags));
                    RvAndi(&em, RV_T1, RV_T1, -2);        /* clear bit 0 */
                    RvOr(&em, RV_T1, RV_T1, RV_A7);
                    RvSd(&em, RV_T1, RV_S0, (int32_t)offsetof(RV64_X86_GDP, Eflags));
                }
                break;
            }

            case RVIR_INC32:
            case RVIR_DEC32:
            {
                int rd = g_RvRegMap[nd->Dst];
                if (saveFull)
                {
                    RvZeroExt32(&em, RV_T1, rd, hasZba);
                    RvSd(&em, RV_T1, RV_S0, (int32_t)offsetof(RV64_X86_GDP, LazyA));
                    RvAddi(&em, RV_T2, RV_ZERO, 1);
                    RvSd(&em, RV_T2, RV_S0, (int32_t)offsetof(RV64_X86_GDP, LazyB));
                }
                RvAddiw(&em, rd, rd, (nd->Op == RVIR_INC32) ? 1 : -1);
                if (!skipZext) RvZeroExt32(&em, rd, rd, hasZba);
                if (needFlags) zfReg = rd;
                if (saveFull)
                {
                    RvZeroExt32(&em, RV_T1, rd, hasZba);
                    RvSd(&em, RV_T1, RV_S0, (int32_t)offsetof(RV64_X86_GDP, LazyRes));
                    RvAddi(&em, RV_T2, RV_ZERO, (int32_t)((nd->Op == RVIR_INC32) ? RV64_FLAG_INC : RV64_FLAG_DEC));
                    RvSd(&em, RV_T2, RV_S0, (int32_t)offsetof(RV64_X86_GDP, LazyOp));
                }
                break;
            }

            case RVIR_IMUL32_RR:
            {
                int rd = g_RvRegMap[nd->Dst], rs = g_RvRegMap[nd->Src];
                RvMulw(&em, rd, rd, rs);
                if (!skipZext) RvZeroExt32(&em, rd, rd, hasZba);
                break;
            }

            case RVIR_BSF32:
            {
                int rd = g_RvRegMap[nd->Dst], rs = g_RvRegMap[nd->Src];
                if (saveFull)
                {
                    RvZeroExt32(&em, RV_T1, rs, hasZba);
                    RvSd(&em, RV_T1, RV_S0, (int32_t)offsetof(RV64_X86_GDP, LazyA));
                    RvAddi(&em, RV_T2, RV_ZERO, (int32_t)RV64_FLAG_BIT);
                    RvSd(&em, RV_T2, RV_S0, (int32_t)offsetof(RV64_X86_GDP, LazyOp));
                }
                if (hasZbb)
                {
                    RvZeroExt32(&em, RV_T0, rs, hasZba);
                    uint32_t brZ = em.Count;
                    RvBeq(&em, RV_T0, RV_ZERO, 0);
                    RvCtzw(&em, rd, RV_T0);
                    em.Code[brZ] = RvEncB((int32_t)((em.Count - brZ) * 4), RV_ZERO, RV_T0, 0);
                }
                else
                {
                    EmitRvSoftBsf32(&em, rd, rs);
                }
                if (needFlags) zfReg = RV_T0;
                break;
            }

            case RVIR_BSR32:
            {
                int rd = g_RvRegMap[nd->Dst], rs = g_RvRegMap[nd->Src];
                if (saveFull)
                {
                    RvZeroExt32(&em, RV_T1, rs, hasZba);
                    RvSd(&em, RV_T1, RV_S0, (int32_t)offsetof(RV64_X86_GDP, LazyA));
                    RvAddi(&em, RV_T2, RV_ZERO, (int32_t)RV64_FLAG_BIT);
                    RvSd(&em, RV_T2, RV_S0, (int32_t)offsetof(RV64_X86_GDP, LazyOp));
                }
                if (hasZbb)
                {
                    RvZeroExt32(&em, RV_T0, rs, hasZba);
                    uint32_t brZ = em.Count;
                    RvBeq(&em, RV_T0, RV_ZERO, 0);
                    RvClzw(&em, RV_T1, RV_T0);
                    RvAddi(&em, RV_T2, RV_ZERO, 31);
                    RvSub(&em, rd, RV_T2, RV_T1);
                    em.Code[brZ] = RvEncB((int32_t)((em.Count - brZ) * 4), RV_ZERO, RV_T0, 0);
                }
                else
                {
                    EmitRvSoftBsr32(&em, rd, rs);
                }
                if (needFlags) zfReg = RV_T0;
                break;
            }

            case RVIR_LD32_MEM:
            {
                EmitRvCalcEa(&em, nd->Src, (int32_t)nd->Imm, hasZba);
                Rv64RecordPcMap(PcMap, PcMapCap, InOutPcMapUsed, ArenaBaseOff, &em, nd->GuestEip);
                EmitRvLoad32Safe(&em, g_RvRegMap[nd->Dst], RV_T0, fastUnaligned);
                break;
            }

            case RVIR_ST32_MEM:
            {
                EmitRvCalcEa(&em, nd->Dst, (int32_t)nd->Imm, hasZba);
                Rv64RecordPcMap(PcMap, PcMapCap, InOutPcMapUsed, ArenaBaseOff, &em, nd->GuestEip);
                EmitRvStore32Safe(&em, g_RvRegMap[nd->Src], RV_T0, fastUnaligned);
                break;
            }

            case RVIR_MMX_LD64:
            {
                EmitRvCalcEa(&em, nd->Src, (int32_t)nd->Imm, hasZba);
                Rv64RecordPcMap(PcMap, PcMapCap, InOutPcMapUsed, ArenaBaseOff, &em, nd->GuestEip);
                if (useRvv)
                {
                    EmitRvEnsureVtype(&em, 8, RV_VTYPE_E8_M1, &curAvl, &curVtype);
                    RvVle8V(&em, 8 + nd->Dst, RV_T0);
                }
                else
                {
                    int pD = RvMmxPinGpr(nd->Dst);
                    int dstR = (pD >= 0) ? pD : RV_A7;
                    EmitRvLoad64Safe(&em, dstR, RV_T0, fastUnaligned);
                    RvMmxGprWr(&em, nd->Dst, dstR);
                }
                break;
            }

            case RVIR_MMX_ST64:
            {
                EmitRvCalcEa(&em, nd->Dst, (int32_t)nd->Imm, hasZba);
                Rv64RecordPcMap(PcMap, PcMapCap, InOutPcMapUsed, ArenaBaseOff, &em, nd->GuestEip);
                if (useRvv)
                {
                    EmitRvEnsureVtype(&em, 8, RV_VTYPE_E8_M1, &curAvl, &curVtype);
                    RvVse8V(&em, 8 + nd->Src, RV_T0);
                }
                else
                {
                    int srcR = RvMmxGprRd(&em, nd->Src, RV_A7);
                    EmitRvStore64Safe(&em, srcR, RV_T0, fastUnaligned);
                }
                break;
            }

            case RVIR_MMX_SHIFT_I:
            {
                uint8_t widthIdx = (uint8_t)(nd->SubOp >> 4); /* 0=W(16), 1=D(32), 2=Q(64) */
                uint8_t dirReg   = (uint8_t)(nd->SubOp & 0x0F); /* 2=SRL, 6=SLL */
                uint32_t sh      = nd->Imm & 0xFFU;
                uint32_t laneBits = (widthIdx == 0) ? 16U : ((widthIdx == 1) ? 32U : 64U);

                if (useRvv)
                {
                    int vd = 8 + nd->Dst;
                    uint32_t avl   = (widthIdx == 0) ? 4U : ((widthIdx == 1) ? 2U : 1U);
                    uint32_t vtype = (widthIdx == 0) ? RV_VTYPE_E16_M1 :
                                     ((widthIdx == 1) ? RV_VTYPE_E32_M1 : RV_VTYPE_E64_M1);
                    EmitRvEnsureVtype(&em, avl, vtype, &curAvl, &curVtype);
                    if (sh >= laneBits)
                    {
                        RvVmvVI(&em, vd, 0);
                    }
                    else if (sh > 0)
                    {
                        if (sh < 32U)
                        {
                            if (dirReg == 6) RvVsllVI(&em, vd, vd, sh);
                            else             RvVsrlVI(&em, vd, vd, sh);
                        }
                        else
                        {
                            RvAddi(&em, RV_T0, RV_ZERO, (int32_t)sh);
                            if (dirReg == 6) RvVsllVX(&em, vd, vd, RV_T0);
                            else             RvVsrlVX(&em, vd, vd, RV_T0);
                        }
                    }
                }
                else
                {
                    int rA = RvMmxGprRd(&em, nd->Dst, RV_T0);
                    int pD = RvMmxPinGpr(nd->Dst);
                    int rOut = (pD >= 0) ? pD : RV_T0;

                    if (sh >= laneBits)
                    {
                        RvMov(&em, rOut, RV_ZERO);
                    }
                    else if (sh == 0)
                    {
                        if (rOut != rA) RvMov(&em, rOut, rA);
                    }
                    else if (widthIdx == 2) /* PSLLQ / PSRLQ */
                    {
                        if (dirReg == 6) RvSlli(&em, rOut, rA, sh);
                        else             RvSrli(&em, rOut, rA, sh);
                    }
                    else if (widthIdx == 1) /* PSLLD / PSRLD */
                    {
                        RvZeroExt32(&em, RV_T1, rA, hasZba);
                        RvSrli(&em, RV_T2, rA, 32);
                        if (dirReg == 6) { RvSlli(&em, RV_T1, RV_T1, sh); RvZeroExt32(&em, RV_T1, RV_T1, hasZba); RvSlli(&em, RV_T2, RV_T2, sh); }
                        else             { RvSrli(&em, RV_T1, RV_T1, sh); RvSrli(&em, RV_T2, RV_T2, sh); }
                        RvSlli(&em, RV_T2, RV_T2, 32);
                        RvOr(&em, rOut, RV_T1, RV_T2);
                    }
                    else /* PSLLW / PSRLW: 4x16-bit masked shift */
                    {
                        uint16_t laneMask = (dirReg == 6) ? (uint16_t)(0xFFFFU << sh) : (uint16_t)(0xFFFFU >> sh);
                        uint64_t mask64 = (uint64_t)laneMask | ((uint64_t)laneMask << 16) |
                                          ((uint64_t)laneMask << 32) | ((uint64_t)laneMask << 48);
                        RvMovImm64(&em, RV_T2, mask64, RV_A7, hasZba);
                        if (dirReg == 6) { RvSlli(&em, RV_T1, rA, sh); RvAnd(&em, rOut, RV_T1, RV_T2); }
                        else             { RvSrli(&em, RV_T1, rA, sh); RvAnd(&em, rOut, RV_T1, RV_T2); }
                    }
                    RvMmxGprWr(&em, nd->Dst, rOut);
                }
                break;
            }

            case RVIR_MMX_BIN:
            {
                uint8_t op2 = nd->SubOp;
                if (useRvv)
                {
                    int vd = 8 + nd->Dst, vs = 8 + nd->Src;
                    if      (op2 == 0xFC) { EmitRvEnsureVtype(&em, 8, RV_VTYPE_E8_M1,  &curAvl, &curVtype); RvVaddVV(&em, vd, vd, vs); }
                    else if (op2 == 0xF8) { EmitRvEnsureVtype(&em, 8, RV_VTYPE_E8_M1,  &curAvl, &curVtype); RvVsubVV(&em, vd, vd, vs); }
                    else if (op2 == 0xFD) { EmitRvEnsureVtype(&em, 4, RV_VTYPE_E16_M1, &curAvl, &curVtype); RvVaddVV(&em, vd, vd, vs); }
                    else if (op2 == 0xF9) { EmitRvEnsureVtype(&em, 4, RV_VTYPE_E16_M1, &curAvl, &curVtype); RvVsubVV(&em, vd, vd, vs); }
                    else if (op2 == 0xFE) { EmitRvEnsureVtype(&em, 2, RV_VTYPE_E32_M1, &curAvl, &curVtype); RvVaddVV(&em, vd, vd, vs); }
                    else if (op2 == 0xFA) { EmitRvEnsureVtype(&em, 2, RV_VTYPE_E32_M1, &curAvl, &curVtype); RvVsubVV(&em, vd, vd, vs); }
                    else if (op2 == 0xDC) { EmitRvEnsureVtype(&em, 8, RV_VTYPE_E8_M1,  &curAvl, &curVtype); RvVsadduVV(&em, vd, vd, vs); }
                    else if (op2 == 0xD8) { EmitRvEnsureVtype(&em, 8, RV_VTYPE_E8_M1,  &curAvl, &curVtype); RvVssubuVV(&em, vd, vd, vs); }
                    else if (op2 == 0xD5) { EmitRvEnsureVtype(&em, 4, RV_VTYPE_E16_M1, &curAvl, &curVtype); RvVmulVV(&em, vd, vd, vs); }
                    else if (op2 == 0xDB) { EmitRvEnsureVtype(&em, 8, RV_VTYPE_E8_M1,  &curAvl, &curVtype); RvVandVV(&em, vd, vd, vs); }
                    else if (op2 == 0xEB) { EmitRvEnsureVtype(&em, 8, RV_VTYPE_E8_M1,  &curAvl, &curVtype); RvVorVV(&em, vd, vd, vs); }
                    else if (op2 == 0xEF) { EmitRvEnsureVtype(&em, 8, RV_VTYPE_E8_M1,  &curAvl, &curVtype); RvVxorVV(&em, vd, vd, vs); }
                    else if (op2 == 0x74)
                    {
                        EmitRvEnsureVtype(&em, 8, RV_VTYPE_E8_M1, &curAvl, &curVtype);
                        RvVmseqVV(&em, 0, vd, vs);
                        RvVmergeVIM(&em, vd, 1, -1);
                    }
                    else if (op2 == 0x60)
                    {
                        EmitRvEnsureVtype(&em, 4, RV_VTYPE_E8_MF2, &curAvl, &curVtype);
                        RvVwadduVX(&em, 2, vd, RV_ZERO);
                        RvVwadduVX(&em, 3, vs, RV_ZERO);
                        EmitRvEnsureVtype(&em, 4, RV_VTYPE_E16_M1, &curAvl, &curVtype);
                        RvVsllVI(&em, 3, 3, 8);
                        RvVorVV(&em, vd, 2, 3);
                    }
                    else return 0;
                }
                else
                {
                    /* SWAR MMX (RVA20 Tier 2 with LICM masks in t3..t6, or Tier 1 inline loads) */
                    int rA = RvMmxGprRd(&em, nd->Dst, RV_T0);
                    int rB = RvMmxGprRd(&em, nd->Src, RV_T1);
                    int pD = RvMmxPinGpr(nd->Dst);
                    int rOut = (pD >= 0) ? pD : RV_T0;

                    if (!hoistSwar && (op2 == 0xFC || op2 == 0xF8 || op2 == 0xDC || op2 == 0xD8 || op2 == 0x74))
                    {
                        RvLd(&em, RV_T3, RV_S0, (int32_t)offsetof(RV64_X86_GDP, Mask7F));
                        RvLd(&em, RV_T4, RV_S0, (int32_t)offsetof(RV64_X86_GDP, Mask80));
                    }
                    if (!hoistSwar && (op2 == 0xFD || op2 == 0xF9))
                    {
                        RvLd(&em, RV_T5, RV_S0, (int32_t)offsetof(RV64_X86_GDP, Mask7FFF));
                        RvLd(&em, RV_T6, RV_S0, (int32_t)offsetof(RV64_X86_GDP, Mask8000));
                    }

                    if (op2 == 0xDB)      RvAnd(&em, rOut, rA, rB);
                    else if (op2 == 0xEB) RvOr(&em, rOut, rA, rB);
                    else if (op2 == 0xEF) RvXor(&em, rOut, rA, rB);
                    else if (op2 == 0xFC || op2 == 0xFD || op2 == 0xF8 || op2 == 0xF9)
                    {
                        int mLo = (op2 == 0xFC || op2 == 0xF8) ? RV_T3 : RV_T5;
                        int mHi = (op2 == 0xFC || op2 == 0xF8) ? RV_T4 : RV_T6;
                        RvXor(&em, RV_A7, rA, rB); RvAnd(&em, RV_A7, RV_A7, mHi);
                        if (op2 == 0xFC || op2 == 0xFD)
                        {
                            RvAnd(&em, RV_T0, rA, mLo); RvAnd(&em, RV_T1, rB, mLo);
                            RvAdd(&em, rOut, RV_T0, RV_T1); RvXor(&em, rOut, rOut, RV_A7);
                        }
                        else
                        {
                            RvOr(&em, RV_T0, rA, mHi); RvAnd(&em, RV_T1, rB, mLo);
                            RvSub(&em, rOut, RV_T0, RV_T1); RvXor(&em, rOut, rOut, RV_A7);
                            RvXor(&em, rOut, rOut, mHi);
                        }
                    }
                    else if (op2 == 0xFE || op2 == 0xFA)
                    {
                        if (op2 == 0xFE) RvAddw(&em, RV_T0, rA, rB);
                        else             RvSubw(&em, RV_T0, rA, rB);
                        RvZeroExt32(&em, RV_T0, RV_T0, hasZba);
                        RvSrli(&em, RV_T1, rA, 32); RvSrli(&em, RV_T2, rB, 32);
                        if (op2 == 0xFE) RvAdd(&em, RV_T1, RV_T1, RV_T2);
                        else             RvSub(&em, RV_T1, RV_T1, RV_T2);
                        RvSlli(&em, RV_T1, RV_T1, 32);
                        RvOr(&em, rOut, RV_T0, RV_T1);
                    }
                    else if (op2 == 0xDC)
                    {
                        RvAnd(&em, RV_T0, rA, RV_T3);
                        RvAnd(&em, RV_T1, rB, RV_T3);
                        RvAdd(&em, RV_T0, RV_T0, RV_T1);
                        RvAnd(&em, RV_T1, rA, RV_T4);
                        RvAnd(&em, RV_T2, rB, RV_T4);
                        RvAnd(&em, RV_A7, RV_T1, RV_T2);
                        RvOr(&em, RV_A2, RV_T1, RV_T2);
                        RvAnd(&em, RV_A2, RV_A2, RV_T0);
                        RvOr(&em, RV_A7, RV_A7, RV_A2);
                        RvXor(&em, RV_T0, RV_T0, RV_T1);
                        RvXor(&em, RV_T0, RV_T0, RV_T2);
                        RvSrli(&em, RV_A2, RV_A7, 7);
                        RvSub(&em, RV_A2, RV_A7, RV_A2);
                        RvOr(&em, RV_A2, RV_A2, RV_A7);
                        RvOr(&em, rOut, RV_T0, RV_A2);
                    }
                    else if (op2 == 0xD8)
                    {
                        RvOr(&em, RV_T0, rA, RV_T4);
                        RvAnd(&em, RV_T1, rB, RV_T3);
                        RvSub(&em, RV_T0, RV_T0, RV_T1);
                        RvXori(&em, RV_T2, RV_T0, -1);
                        RvAnd(&em, RV_T2, RV_T2, RV_T4);
                        RvXor(&em, RV_A7, rA, rB);
                        RvAnd(&em, RV_A7, RV_A7, RV_T4);
                        RvXor(&em, RV_T0, RV_T0, RV_A7);
                        RvXor(&em, RV_T0, RV_T0, RV_T4);
                        RvXori(&em, RV_A2, rA, -1);
                        RvAnd(&em, RV_A2, RV_A2, rB);
                        RvAnd(&em, RV_A2, RV_A2, RV_T4);
                        RvXor(&em, RV_A3, RV_A7, RV_T4);
                        RvAnd(&em, RV_A3, RV_A3, RV_T2);
                        RvOr(&em, RV_A2, RV_A2, RV_A3);
                        RvSrli(&em, RV_A3, RV_A2, 7);
                        RvSub(&em, RV_A3, RV_A2, RV_A3);
                        RvOr(&em, RV_A3, RV_A3, RV_A2);
                        RvXori(&em, RV_A3, RV_A3, -1);
                        RvAnd(&em, rOut, RV_T0, RV_A3);
                    }
                    else if (op2 == 0x74)
                    {
                        RvXor(&em, RV_T0, rA, rB);
                        RvAnd(&em, RV_T1, RV_T0, RV_T3);
                        RvAdd(&em, RV_T1, RV_T1, RV_T3);
                        RvOr(&em, RV_T1, RV_T1, RV_T0);
                        RvAnd(&em, RV_T1, RV_T1, RV_T4);
                        RvXor(&em, RV_T1, RV_T1, RV_T4);
                        RvSrli(&em, RV_T2, RV_T1, 7);
                        RvSub(&em, RV_T2, RV_T1, RV_T2);
                        RvOr(&em, rOut, RV_T2, RV_T1);
                    }
                    else if (op2 == 0xD5)
                    {
                        RvMov(&em, RV_A7, RV_ZERO);
                        RvMovImm32(&em, RV_A2, 0xFFFFU, hasZba);
                        for (int lane = 0; lane < 4; lane++)
                        {
                            if (lane == 0) { RvAnd(&em, RV_T0, rA, RV_A2); RvAnd(&em, RV_T1, rB, RV_A2); }
                            else
                            {
                                RvSrli(&em, RV_T0, rA, (uint32_t)(lane * 16)); RvAnd(&em, RV_T0, RV_T0, RV_A2);
                                RvSrli(&em, RV_T1, rB, (uint32_t)(lane * 16)); RvAnd(&em, RV_T1, RV_T1, RV_A2);
                            }
                            RvMul(&em, RV_T0, RV_T0, RV_T1);
                            RvAnd(&em, RV_T0, RV_T0, RV_A2);
                            if (lane > 0) RvSlli(&em, RV_T0, RV_T0, (uint32_t)(lane * 16));
                            RvOr(&em, RV_A7, RV_A7, RV_T0);
                        }
                        RvMov(&em, rOut, RV_A7);
                    }
                    else if (op2 == 0x60)
                    {
                        RvMov(&em, RV_A7, RV_ZERO);
                        for (int b = 0; b < 4; b++)
                        {
                            if (b == 0) { RvAndi(&em, RV_T0, rA, 0xFF); RvAndi(&em, RV_T1, rB, 0xFF); }
                            else
                            {
                                RvSrli(&em, RV_T0, rA, (uint32_t)(b * 8)); RvAndi(&em, RV_T0, RV_T0, 0xFF);
                                RvSrli(&em, RV_T1, rB, (uint32_t)(b * 8)); RvAndi(&em, RV_T1, RV_T1, 0xFF);
                            }
                            RvSlli(&em, RV_T1, RV_T1, 8);
                            RvOr(&em, RV_T0, RV_T0, RV_T1);
                            if (b > 0) RvSlli(&em, RV_T0, RV_T0, (uint32_t)(b * 16));
                            RvOr(&em, RV_A7, RV_A7, RV_T0);
                        }
                        RvMov(&em, rOut, RV_A7);
                    }
                    else return 0;

                    RvMmxGprWr(&em, nd->Dst, rOut);
                }
                break;
            }

            case RVIR_SSE2_SD:
            {
                int fd = nd->Dst, fs = nd->Src;
                if      (nd->SubOp == 0x58) RvFaddD(&em, fd, fd, fs);
                else if (nd->SubOp == 0x59) RvFmulD(&em, fd, fd, fs);
                else if (nd->SubOp == 0x5C) RvFsubD(&em, fd, fd, fs);
                else if (nd->SubOp == 0x5E) RvFdivD(&em, fd, fd, fs);
                else if (nd->SubOp == 0x51) RvFsqrtD(&em, fd, fs);
                else return 0;
                break;
            }

            case RVIR_REP_MOVSD:
            {
                uint32_t brDone = em.Count;
                RvBeq(&em, RV_S3, RV_ZERO, 0);
                Rv64RecordPcMap(PcMap, PcMapCap, InOutPcMapUsed, ArenaBaseOff, &em, nd->GuestEip);
                uint32_t repLoop = em.Count;
                if (useRvv)
                {
                    RvVsetvli(&em, RV_T0, RV_S3, RV_VTYPE_E32_M1);
                    RvVle32V(&em, 16, RV_S8);
                    RvVse32V(&em, 16, RV_S9);
                    if (hasZba)
                    {
                        RvSh2Add(&em, RV_S8, RV_T0, RV_S8);
                        RvSh2Add(&em, RV_S9, RV_T0, RV_S9);
                    }
                    else
                    {
                        RvSlli(&em, RV_T1, RV_T0, 2);
                        RvAdd(&em, RV_S8, RV_S8, RV_T1);
                        RvAdd(&em, RV_S9, RV_S9, RV_T1);
                    }
                    RvSub(&em, RV_S3, RV_S3, RV_T0);
                    RvBne(&em, RV_S3, RV_ZERO, (int32_t)((int32_t)repLoop - (int32_t)em.Count) * 4);
                    curAvl = 0; curVtype = 0;
                }
                else
                {
                    RvLwu(&em, RV_T0, RV_S8, 0);
                    RvSw(&em, RV_T0, RV_S9, 0);
                    RvAddi(&em, RV_S8, RV_S8, 4);
                    RvAddi(&em, RV_S9, RV_S9, 4);
                    RvAddi(&em, RV_S3, RV_S3, -1);
                    RvBne(&em, RV_S3, RV_ZERO, (int32_t)((int32_t)repLoop - (int32_t)em.Count) * 4);
                }
                em.Code[brDone] = RvEncB((int32_t)((em.Count - brDone) * 4), RV_ZERO, RV_S3, 0);
                break;
            }

            case RVIR_JCC_Z:
            {
                if (zfReg < 0) return 0;
                RvAddi(&em, RV_S11, RV_S11, (int32_t)count);
                if (isSelfLoop)
                {
                    /* If condition NOT taken -> fall through to done epilogue */
                    uint32_t brDone = em.Count;
                    if (nd->SubOp) RvBeq(&em, zfReg, RV_ZERO, 0);
                    else           RvBne(&em, zfReg, RV_ZERO, 0);

                    /* Condition taken -> decrement SliceCount; if 0 -> slice exit (StartEip) */
                    RvAddi(&em, RV_S10, RV_S10, -1);
                    needAltExit = 1;
                    altNextEip  = StartEip;
                    brAltExit   = em.Count;
                    RvBeq(&em, RV_S10, RV_ZERO, 0);

                    int32_t off = ((int32_t)loopTop - (int32_t)em.Count) * 4;
                    RvJal(&em, RV_ZERO, off);

                    em.Code[brDone] = RvEncB((int32_t)((em.Count - brDone) * 4),
                                             RV_ZERO, zfReg, nd->SubOp ? 0 : 1);
                }
                else
                {
                    /* Cross-block JZ/JNZ: branch to alt epilogue with NextEip = nd->Imm */
                    needAltExit = 1;
                    altNextEip  = nd->Imm;
                    brAltExit   = em.Count;
                    if (nd->SubOp) RvBne(&em, zfReg, RV_ZERO, 0);
                    else           RvBeq(&em, zfReg, RV_ZERO, 0);
                }
                break;
            }

            case RVIR_LOOP_REL8:
            {
                RvAddi(&em, RV_S11, RV_S11, (int32_t)count);
                RvAddiw(&em, RV_S3, RV_S3, -1);
                if (isSelfLoop)
                {
                    uint32_t brDone = em.Count;
                    RvBeq(&em, RV_S3, RV_ZERO, 0);

                    RvAddi(&em, RV_S10, RV_S10, -1);
                    needAltExit = 1;
                    altNextEip  = StartEip;
                    brAltExit   = em.Count;
                    RvBeq(&em, RV_S10, RV_ZERO, 0);

                    RvJal(&em, RV_ZERO, ((int32_t)loopTop - (int32_t)em.Count) * 4);
                    em.Code[brDone] = RvEncB((int32_t)((em.Count - brDone) * 4), RV_ZERO, RV_S3, 0);
                }
                else
                {
                    needAltExit = 1;
                    altNextEip  = nd->Imm;
                    brAltExit   = em.Count;
                    RvBne(&em, RV_S3, RV_ZERO, 0);
                }
                break;
            }

            case RVIR_RET:
                break;

            default:
                return 0;
        }
    }

    if (!isSelfLoop && nodes[count - 1].Op != RVIR_JCC_Z && nodes[count - 1].Op != RVIR_LOOP_REL8)
        RvAddi(&em, RV_S11, RV_S11, (int32_t)count);

    uint32_t mmxDirtyVal = hasEmms ? 2U : (mmxMask ? 1U : 0U);

    /* Fallthrough / loop-done epilogue (NextEip = endEip) */
    if (epilogueDecFlags)
    {
        int decR = g_RvRegMap[nodes[count - 2].Dst];
        RvZeroExt32(&em, RV_T1, decR, hasZba);
        RvSd(&em, RV_T1, RV_S0, (int32_t)offsetof(RV64_X86_GDP, LazyRes));
        RvAddiw(&em, RV_T2, decR, 1);
        RvZeroExt32(&em, RV_T2, RV_T2, hasZba);
        RvSd(&em, RV_T2, RV_S0, (int32_t)offsetof(RV64_X86_GDP, LazyA));
        RvAddi(&em, RV_T1, RV_ZERO, 1);
        RvSd(&em, RV_T1, RV_S0, (int32_t)offsetof(RV64_X86_GDP, LazyB));
        RvAddi(&em, RV_T2, RV_ZERO, (int32_t)RV64_FLAG_DEC);
        RvSd(&em, RV_T2, RV_S0, (int32_t)offsetof(RV64_X86_GDP, LazyOp));
    }
    EmitRvEpilogue(&em, endEip, hasRepMovsd, mmxMask, xmmMask, mmxDirtyVal, useRvv, hasZba);

    /* Slice-expired or branch-taken epilogue (NextEip = altNextEip) */
    if (needAltExit)
    {
        uint32_t origInsn = em.Code[brAltExit];
        uint32_t origF3   = (origInsn >> 12) & 7U;
        int      origRs1  = (int)((origInsn >> 15) & 31U);
        int      origRs2  = (int)((origInsn >> 20) & 31U);
        em.Code[brAltExit] = RvEncB((int32_t)((em.Count - brAltExit) * 4), origRs2, origRs1, origF3);
        if (epilogueDecFlags)
        {
            int decR = g_RvRegMap[nodes[count - 2].Dst];
            RvZeroExt32(&em, RV_T1, decR, hasZba);
            RvSd(&em, RV_T1, RV_S0, (int32_t)offsetof(RV64_X86_GDP, LazyRes));
            RvAddiw(&em, RV_T2, decR, 1);
            RvZeroExt32(&em, RV_T2, RV_T2, hasZba);
            RvSd(&em, RV_T2, RV_S0, (int32_t)offsetof(RV64_X86_GDP, LazyA));
            RvAddi(&em, RV_T1, RV_ZERO, 1);
            RvSd(&em, RV_T1, RV_S0, (int32_t)offsetof(RV64_X86_GDP, LazyB));
            RvAddi(&em, RV_T2, RV_ZERO, (int32_t)RV64_FLAG_DEC);
            RvSd(&em, RV_T2, RV_S0, (int32_t)offsetof(RV64_X86_GDP, LazyOp));
        }
        EmitRvEpilogue(&em, altNextEip, hasRepMovsd, mmxMask, xmmMask, mmxDirtyVal, useRvv, hasZba);
    }

    if (em.Overflow)
        return 0;

    Riscv64MemoryBarrier();
    Riscv64Imb();

    if (OutEndEip)     *OutEndEip = endEip;
    if (OutIsSelfLoop) *OutIsSelfLoop = isSelfLoop;
    if (OutStats)
    {
        OutStats->GuestInsns    = count;
        OutStats->RvInsns       = em.Count;
        OutStats->DeadFlagsElim = deadFlags;
        OutStats->ZextsElim     = zextsElim;
        OutStats->LicmHoisted   = licmCount;
        OutStats->UsedRvv       = useRvv;
    }
    return 1;
}

/* =========================================================================
 * Public Standalone Compilers (Tier 1 & Tier 2)
 * ========================================================================= */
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
                              RV64_T2_STATS *OutStats)
{
    return Rv64CompileCore(GuestCode, CodeLen, StartEip, Caps, 0 /* Tier 1 */,
                           OutBuf, OutCap, PcMap, PcMapCap, InOutPcMapUsed,
                           ArenaBaseOff, NULL, NULL, OutStats);
}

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
                                RV64_T2_STATS *OutStats)
{
    return Rv64CompileCore(GuestCode, CodeLen, StartEip, Caps, 1 /* Tier 2 */,
                           OutBuf, OutCap, PcMap, PcMapCap, InOutPcMapUsed,
                           ArenaBaseOff, NULL, NULL, OutStats);
}

int X86JitTier2CompileRiscv64(const uint8_t *GuestCode,
                              uint32_t CodeLen,
                              uint32_t StartEip,
                              const RISCV64_CAPS *Caps,
                              uint32_t *OutBuf,
                              uint32_t OutCap,
                              RV64_T2_STATS *OutStats)
{
    return Rv64CompileCore(GuestCode, CodeLen, StartEip, Caps, 1 /* Tier 2 */,
                           OutBuf, OutCap, NULL, 0, NULL, 0, NULL, NULL, OutStats);
}

/* =========================================================================
 * Full 3-Tier Runtime Engine (Tier 0 -> Tier 1 -> Hot Promotion @ 256 -> Tier 2)
 * ========================================================================= */
void Rv64JitEngineInit(RV64_JIT_ENGINE *Eng,
                       const RISCV64_CAPS *Caps,
                       uint8_t *ArenaBase,
                       uint32_t ArenaSize,
                       RV64_HASH_ENTRY *HashTable,
                       uint16_t *HotCount,
                       RV64_PCMAP_ENTRY *PcMap,
                       uint32_t PcMapCap)
{
    uint8_t *p = (uint8_t *)Eng;
    for (size_t i = 0; i < sizeof(*Eng); i++) p[i] = 0;
    Eng->Caps           = *Caps;
    Eng->ArenaBase      = ArenaBase;
    Eng->ArenaSize      = ArenaSize;
    Eng->HashTable      = HashTable;
    Eng->HotCount       = HotCount;
    Eng->PcMap          = PcMap;
    Eng->PcMapCap       = PcMapCap;
    Eng->Generation     = 1U;
    Eng->SeenEpoch      = Rv64JitGetGlobalEpoch();
    Eng->Tier1Threshold = RV64_JIT_T1_THRESHOLD;
    Eng->Tier2Threshold = RV64_JIT_T2_THRESHOLD;
    Eng->DefaultSlice   = 65536ULL;
}

void Rv64JitEngineInvalidateLocal(RV64_JIT_ENGINE *Eng)
{
    if (!Eng) return;
    Eng->ArenaUsed  = 0;
    Eng->PcMapUsed  = 0;
    Eng->Generation++;
    if (Eng->Generation == 0)
    {
        /* Rare 2^32 wrap: wipe hash table */
        for (uint32_t i = 0; i < RV64_JIT_HASH_ENTRIES; i++)
            Eng->HashTable[i].Generation = 0;
        Eng->Generation = 1U;
    }
    Riscv64MemoryBarrier();
    Riscv64Imb();
    Eng->EpochFlushes++;
}

int Rv64JitLookupFaultPc(const RV64_JIT_ENGINE *Eng, uintptr_t HostPc, uint32_t *OutGuestEip)
{
    if (!Eng || !Eng->ArenaBase || !Eng->PcMap || Eng->PcMapUsed == 0)
        return 0;
    uintptr_t base = (uintptr_t)Eng->ArenaBase;
    if (HostPc < base || HostPc >= base + Eng->ArenaUsed)
        return 0;

    uint32_t off = (uint32_t)(HostPc - base);
    /* Binary search largest PcMap[mid].HostOff <= off */
    uint32_t lo = 0, hi = Eng->PcMapUsed;
    while (lo < hi)
    {
        uint32_t mid = lo + ((hi - lo) >> 1);
        if (Eng->PcMap[mid].HostOff <= off) lo = mid + 1U;
        else hi = mid;
    }
    if (lo == 0)
        return 0;
    if (OutGuestEip)
        *OutGuestEip = Eng->PcMap[lo - 1U].GuestEip;
    return 1;
}

int Rv64JitEngineTryExec(RV64_JIT_ENGINE *Eng,
                         RV64_X86_GDP *Gdp,
                         const uint8_t *GuestCode,
                         uint32_t CodeLen,
                         uint32_t StartEip)
{
    if (!Eng || !Eng->ArenaBase || !Eng->HashTable || !Gdp || !GuestCode || CodeLen == 0)
        return 0;

    /* 1. Cross-thread SMP epoch sync */
    uint32_t curEpoch = Rv64JitGetGlobalEpoch();
    if (Eng->SeenEpoch != curEpoch)
    {
        Eng->SeenEpoch = curEpoch;
        Rv64JitEngineInvalidateLocal(Eng);
    }

    uint32_t hIdx = Rv64HashEip(StartEip);
    RV64_HASH_ENTRY *ent = &Eng->HashTable[hIdx];

    if (ent->GuestEip == StartEip && ent->Generation == Eng->Generation &&
        ent->NativeCode == RV64_JIT_UNCOMPILABLE)
        return 0;

    /* 2. Cold block -> Tier 0 interpreter until Tier1Threshold */
    if (!(ent->GuestEip == StartEip && ent->Generation == Eng->Generation && ent->NativeCode != NULL))
    {
        if (Eng->HotCount && ++Eng->HotCount[hIdx] < Eng->Tier1Threshold)
            return 0;

        /* Ensure room in 1 MB direct-branch arena */
        if (Eng->ArenaUsed + 16384U > Eng->ArenaSize ||
            (Eng->PcMap && Eng->PcMapUsed + 64U >= Eng->PcMapCap))
            Rv64JitEngineInvalidateLocal(Eng);

        uint32_t baseOff = Eng->ArenaUsed;
        uint32_t endEip = StartEip;
        int isSelfLoop = 0;
        RV64_T2_STATS st;
        if (!Rv64CompileCore(GuestCode, CodeLen, StartEip, &Eng->Caps, 0 /* Tier 1 */,
                             (uint32_t *)(Eng->ArenaBase + baseOff),
                             (Eng->ArenaSize - baseOff) / 4U,
                             Eng->PcMap, Eng->PcMapCap, &Eng->PcMapUsed, baseOff,
                             &endEip, &isSelfLoop, &st))
        {
            ent->GuestEip   = StartEip;
            ent->Generation = Eng->Generation;
            ent->NativeCode = RV64_JIT_UNCOMPILABLE;
            return 0;
        }

        uint32_t bytes = (st.RvInsns * 4U + 15U) & ~15U;
        Eng->ArenaUsed  = baseOff + bytes;
        ent->GuestEip   = StartEip;
        ent->Generation = Eng->Generation;
        ent->NativeCode = (void *)(Eng->ArenaBase + baseOff);
        ent->ExecCount  = 0;
        ent->GuestBytes = (uint16_t)(endEip - StartEip);
        ent->GuestInstrs= (uint16_t)st.GuestInsns;
        ent->RvInsns    = st.RvInsns;
        ent->Tier       = 1;
        ent->IsSelfLoop = (uint8_t)isSelfLoop;
        Eng->Tier1Compiles++;
    }
    /* 3. Live Hot Promotion: Tier 1 -> Tier 2 @ ExecCount >= Tier2Threshold (256) */
    else if (ent->Tier == 1 && ent->ExecCount >= Eng->Tier2Threshold)
    {
        if (Eng->ArenaUsed + 16384U <= Eng->ArenaSize &&
            (!Eng->PcMap || Eng->PcMapUsed + 64U < Eng->PcMapCap))
        {
            uint32_t baseOff = Eng->ArenaUsed;
            uint32_t endEip = StartEip;
            int isSelfLoop = 0;
            RV64_T2_STATS st;
            if (Rv64CompileCore(GuestCode, CodeLen, StartEip, &Eng->Caps, 1 /* Tier 2 */,
                                (uint32_t *)(Eng->ArenaBase + baseOff),
                                (Eng->ArenaSize - baseOff) / 4U,
                                Eng->PcMap, Eng->PcMapCap, &Eng->PcMapUsed, baseOff,
                                &endEip, &isSelfLoop, &st))
            {
                uint32_t bytes = (st.RvInsns * 4U + 15U) & ~15U;
                Eng->ArenaUsed = baseOff + bytes;
                /* Atomic publish after fence rw,rw + fence.i already emitted by Rv64CompileCore */
                __atomic_store_n(&ent->NativeCode, (void *)(Eng->ArenaBase + baseOff), __ATOMIC_RELEASE);
                ent->RvInsns = st.RvInsns;
                ent->Tier    = 2;
                Eng->Tier2Promotions++;
                Eng->TotalDeadFlagsElim += st.DeadFlagsElim;
                Eng->TotalZextsElim     += st.ZextsElim;
                Eng->TotalLicmHoisted   += st.LicmHoisted;
            }
            else
            {
                ent->Tier = 2; /* Don't re-attempt on every subsequent hit */
            }
        }
    }

    /* 4. Execute compiled RV64 native block */
    Gdp->InstrsRan = 0;
    Gdp->MmxDirty  = 0;
    Gdp->XmmDirty  = 0;
    Gdp->LazyOp    = RV64_FLAG_NONE;
    ((RV64_JIT_FN)ent->NativeCode)(Gdp);
    Rv64MaterializeEflags(Gdp);

    ent->ExecCount++;
    Eng->JitInstrs += Gdp->InstrsRan;
    if (ent->Tier >= 2) Eng->Tier2Execs++;
    else                Eng->Tier1Execs++;
    return (int)ent->Tier;
}
