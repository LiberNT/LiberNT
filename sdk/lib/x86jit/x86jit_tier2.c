/*
 * PROJECT:     LiberNT Alpha64 Unified x86 DBT Library (sdk/lib/x86jit)
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tier 2 Optimizing Superblock/Trace JIT Pass:
 *              - Zero-malloc 512-node flat SSA micro-IR (X86IR_NODE)
 *              - Pass 1: Backward Dead-Flag Elimination (DFE)
 *              - Pass 2: 32-bit zapnot 0x0F Coalescing
 *              - Pass 3: Loop-Invariant Code Motion (LICM) hoisting SWAR masks
 *                into reclaimed LazyFlags registers (t4/t5/t6) on flag-free loops!
 *              - Alpha64 EV67 optimizing backend
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <ndk/ntndk.h>
#include <string.h>
#include "x86jit_tier2.h"
#include "alpha64_emit.h"

/* =========================================================================
 * Compact Flat Micro-IR (16 bytes/node, zero heap allocations)
 * ========================================================================= */
typedef enum _X86IR_OP
{
    IR_NOP = 0,
    IR_MOV_IMM32,   /* Dst = Imm */
    IR_ALU32_RR,    /* Dst = Dst <SubOp:0=ADD,1=OR,4=AND,5=SUB,6=XOR,7=CMP> Src */
    IR_INC32,       /* Dst++ */
    IR_DEC32,       /* Dst-- */
    IR_IMUL32_RR,   /* Dst = (u32)(Dst * Src) */
    IR_BSF32,       /* Dst = cttz(Src) */
    IR_BSR32,       /* Dst = 63 - ctlz(Src) */
    IR_LD32_MEM,    /* Dst = *(u32*)(Src + (int32)Imm) */
    IR_ST32_MEM,    /* *(u32*)(Dst + (int32)Imm) = Src */
    IR_MMX_BIN,     /* MM[Dst] = MM[Dst] <SubOp=x86_op2> MM[Src] */
    IR_MMX_SHIFT_I, /* MM[Dst] = shift(MM[Dst], SubOp=op2<<4|sub, Imm=imm8) */
    IR_MMX_LD64,    /* MM[Dst] = *(u64*)(Src + (int32)Imm) */
    IR_MMX_ST64,    /* *(u64*)(Dst + (int32)Imm) = MM[Src] */
    IR_EMMS,
    IR_LOOP_REL8,   /* ECX--; if (ECX != 0) goto Imm else fallthrough */
    IR_JCC_Z,       /* SubOp: 0=JZ, 1=JNZ; goto Imm else fallthrough */
    IR_JMP          /* goto Imm */
} X86IR_OP;

#define IR_F_SETS_FLAGS  0x01U
#define IR_F_SKIP_ZAP    0x02U
#define IR_F_READS_Z     0x04U

#define FL_CF  0x01U
#define FL_PF  0x04U
#define FL_AF  0x10U
#define FL_ZF  0x40U
#define FL_SF  0x80U
#define FL_OF  0x20U
#define FL_ALL (FL_CF | FL_PF | FL_AF | FL_ZF | FL_SF | FL_OF)

typedef struct _X86IR_NODE
{
    UCHAR  Op;
    UCHAR  SubOp;
    UCHAR  Dst;
    UCHAR  Src;
    UCHAR  Flags;
    UCHAR  X86Len;
    USHORT Pad;
    ULONG  Imm;
    ULONG  GuestEip;
} X86IR_NODE;

static const ULONG g_T2RegMap[8] = {
    REG_S2, REG_S3, REG_S4, REG_S5, REG_T0, REG_T1, REG_T2, REG_T3
};

static __inline ULONG T2HashPc(ULONG LinearPc)
{
    return (LinearPc ^ (LinearPc >> 16)) & (X86JIT_HASH_ENTRIES - 1);
}

static __inline ULONG T2MmxPin(ULONG Idx)
{
    if (Idx == 0) return REG_A4;
    if (Idx == 1) return REG_A5;
    if (Idx == 2) return REG_PV;
    return 0xFFU;
}

static __inline ULONG T2MmxRd(ALPHA_EMIT *E, ULONG Idx, ULONG Scratch)
{
    ULONG p = T2MmxPin(Idx);
    if (p != 0xFFU) return p;
    EmitLDQ(E, Scratch, (SHORT)(FIELD_OFFSET(X86JIT_GDP, Mm) + Idx * 8), REG_S0);
    return Scratch;
}

static __inline VOID T2MmxWr(ALPHA_EMIT *E, ULONG Idx, ULONG Val)
{
    ULONG p = T2MmxPin(Idx);
    if (p != 0xFFU) { if (Val != p) EmitMOV(E, Val, p); }
    else EmitSTQ(E, Val, (SHORT)(FIELD_OFFSET(X86JIT_GDP, Mm) + Idx * 8), REG_S0);
}

/* =========================================================================
 * Frontend: Decode hot MODE_PM32 block/loop into flat X86IR_NODE[]
 * ========================================================================= */
static ULONG X86IrDecodeBlock32(PX86JIT_ENGINE Engine, ULONG CsBase, ULONG StartEip,
                                X86IR_NODE *Nodes, ULONG MaxNodes,
                                ULONG *OutEndEip, BOOLEAN *OutIsSelfLoop)
{
    ULONG eip = StartEip;
    ULONG n = 0;
    BOOLEAN ended = FALSE;
    BOOLEAN selfLoop = FALSE;

    while (!ended && n < MaxNodes)
    {
        UCHAR op = 0;
        ULONG curAddr = CsBase + eip;
        if (curAddr + 12 >= Engine->Sas.GuestSize) break;
        X86JitSasRead(&Engine->Sas, curAddr, &op, 1);

        X86IR_NODE *nd = &Nodes[n];
        memset(nd, 0, sizeof(*nd));
        nd->GuestEip = eip;

        if (op == 0x90) { nd->Op = IR_NOP; nd->X86Len = 1; eip += 1; n++; continue; }

        if (op >= 0xB8 && op <= 0xBF)
        {
            ULONG imm = 0; X86JitSasRead(&Engine->Sas, curAddr + 1, &imm, 4);
            nd->Op = IR_MOV_IMM32; nd->Dst = (UCHAR)(op - 0xB8); nd->Imm = imm; nd->X86Len = 5;
            eip += 5; n++; continue;
        }

        if (op >= 0x40 && op <= 0x4F)
        {
            nd->Op = (op < 0x48) ? IR_INC32 : IR_DEC32;
            nd->Dst = (UCHAR)(op & 7);
            nd->Flags = IR_F_SETS_FLAGS;
            nd->X86Len = 1;
            eip += 1; n++; continue;
        }

        if (op == 0x01 || op == 0x03 || op == 0x09 || op == 0x0B ||
            op == 0x21 || op == 0x23 || op == 0x29 || op == 0x2B ||
            op == 0x31 || op == 0x33 || op == 0x39 || op == 0x3B)
        {
            UCHAR modrm = 0; X86JitSasRead(&Engine->Sas, curAddr + 1, &modrm, 1);
            if ((modrm & 0xC0) == 0xC0)
            {
                nd->Op = IR_ALU32_RR;
                nd->SubOp = (UCHAR)((op >> 3) & 7);
                nd->Dst = (op & 2) ? (UCHAR)((modrm >> 3) & 7) : (UCHAR)(modrm & 7);
                nd->Src = (op & 2) ? (UCHAR)(modrm & 7)        : (UCHAR)((modrm >> 3) & 7);
                nd->Flags = IR_F_SETS_FLAGS;
                nd->X86Len = 2;
                eip += 2; n++; continue;
            }
            break;
        }

        if (op == 0x89 || op == 0x8B)
        {
            UCHAR modrm = 0; X86JitSasRead(&Engine->Sas, curAddr + 1, &modrm, 1);
            UCHAR mod = (modrm >> 6) & 3, reg = (modrm >> 3) & 7, rm = modrm & 7;
            if (mod != 3 && rm != 4 && !(mod == 0 && rm == 5))
            {
                LONG disp = 0; ULONG extra = 0;
                if (mod == 1) { CHAR d8 = 0; X86JitSasRead(&Engine->Sas, curAddr + 2, &d8, 1); disp = d8; extra = 1; }
                else if (mod == 2) { X86JitSasRead(&Engine->Sas, curAddr + 2, &disp, 4); extra = 4; }
                if (op == 0x89) { nd->Op = IR_ST32_MEM; nd->Dst = rm; nd->Src = reg; }
                else            { nd->Op = IR_LD32_MEM; nd->Dst = reg; nd->Src = rm; }
                nd->Imm = (ULONG)disp;
                nd->X86Len = (UCHAR)(2 + extra);
                eip += 2 + extra; n++; continue;
            }
            break;
        }

        if (op == 0x0F)
        {
            UCHAR op2 = 0, modrm = 0;
            X86JitSasRead(&Engine->Sas, curAddr + 1, &op2, 1);
            if (op2 == 0x77) { nd->Op = IR_EMMS; nd->X86Len = 2; eip += 2; n++; continue; }
            X86JitSasRead(&Engine->Sas, curAddr + 2, &modrm, 1);
            UCHAR mod = (modrm >> 6) & 3, reg = (modrm >> 3) & 7, rm = modrm & 7;

            if (op2 == 0xAF && mod == 3)
            {
                nd->Op = IR_IMUL32_RR; nd->Dst = reg; nd->Src = rm; nd->X86Len = 3;
                eip += 3; n++; continue;
            }
            if ((op2 == 0xBC || op2 == 0xBD) && mod == 3 && Engine->AlphaCaps.HasCix)
            {
                nd->Op = (op2 == 0xBC) ? IR_BSF32 : IR_BSR32;
                nd->Dst = reg; nd->Src = rm; nd->Flags = IR_F_SETS_FLAGS; nd->X86Len = 3;
                eip += 3; n++; continue;
            }
            if ((op2 == 0x6F || op2 == 0x7F) && mod != 3 && rm != 4 && !(mod == 0 && rm == 5))
            {
                LONG disp = 0; ULONG extra = 0;
                if (mod == 1) { CHAR d8 = 0; X86JitSasRead(&Engine->Sas, curAddr + 3, &d8, 1); disp = d8; extra = 1; }
                else if (mod == 2) { X86JitSasRead(&Engine->Sas, curAddr + 3, &disp, 4); extra = 4; }
                if (op2 == 0x6F) { nd->Op = IR_MMX_LD64; nd->Dst = reg; nd->Src = rm; }
                else             { nd->Op = IR_MMX_ST64; nd->Dst = rm;  nd->Src = reg; }
                nd->Imm = (ULONG)disp; nd->X86Len = (UCHAR)(3 + extra);
                eip += 3 + extra; n++; continue;
            }
            if ((op2 == 0x71 || op2 == 0x72 || op2 == 0x73) && mod == 3 && (reg == 2 || reg == 6))
            {
                UCHAR imm8 = 0; X86JitSasRead(&Engine->Sas, curAddr + 3, &imm8, 1);
                nd->Op = IR_MMX_SHIFT_I; nd->SubOp = (UCHAR)(((op2 - 0x71) << 4) | reg);
                nd->Dst = rm; nd->Imm = imm8; nd->X86Len = 4;
                eip += 4; n++; continue;
            }
            if (mod == 3 && (op2 == 0x60 || op2 == 0x67 || op2 == 0x68 || op2 == 0x74 ||
                             op2 == 0xD5 || op2 == 0xD8 || op2 == 0xD9 || op2 == 0xDB ||
                             op2 == 0xDC || op2 == 0xDD || op2 == 0xDF || op2 == 0xEB ||
                             op2 == 0xEF || op2 == 0xF5 || op2 == 0xF8 || op2 == 0xF9 ||
                             op2 == 0xFA || op2 == 0xFC || op2 == 0xFD || op2 == 0xFE))
            {
                if ((op2 == 0x60 || op2 == 0x67 || op2 == 0x68 ||
                     op2 == 0xD8 || op2 == 0xD9 || op2 == 0xDC || op2 == 0xDD) && !Engine->AlphaCaps.HasMvi)
                    break;
                nd->Op = IR_MMX_BIN; nd->SubOp = op2; nd->Dst = reg; nd->Src = rm; nd->X86Len = 3;
                eip += 3; n++; continue;
            }
            break;
        }

        if (op == 0xE2) /* LOOP rel8 */
        {
            CHAR rel = 0; X86JitSasRead(&Engine->Sas, curAddr + 1, &rel, 1);
            ULONG fall = eip + 2;
            ULONG targ = (ULONG)((LONG)fall + (LONG)rel);
            nd->Op = IR_LOOP_REL8; nd->Imm = targ; nd->X86Len = 2;
            if (targ == StartEip) selfLoop = TRUE;
            eip = fall; n++; ended = TRUE; break;
        }

        if (op == 0x74 || op == 0x75) /* JZ / JNZ rel8 */
        {
            CHAR rel = 0; X86JitSasRead(&Engine->Sas, curAddr + 1, &rel, 1);
            ULONG fall = eip + 2;
            ULONG targ = (ULONG)((LONG)fall + (LONG)rel);
            nd->Op = IR_JCC_Z; nd->SubOp = (UCHAR)(op == 0x75); nd->Flags = IR_F_READS_Z;
            nd->Imm = targ; nd->X86Len = 2;
            if (targ == StartEip) selfLoop = TRUE;
            eip = fall; n++; ended = TRUE; break;
        }

        break;
    }

    if (OutEndEip) *OutEndEip = eip;
    if (OutIsSelfLoop) *OutIsSelfLoop = selfLoop;
    return n;
}

/* =========================================================================
 * Pass 1: Backward Dead-Flag Elimination (DFE)
 * ========================================================================= */
static ULONG X86IrPassDeadFlags(X86IR_NODE *Nodes, ULONG Count, BOOLEAN IsSelfLoop)
{
    ULONG eliminated = 0;
    UCHAR live = FL_ALL;

    /* On a self-loop ending in LOOP (which doesn't read flags), check if the loop body
     * overwrites flags on re-entry before any flag-reader; if so, flags are DEAD on the back-edge! */
    if (IsSelfLoop && Count > 0 && Nodes[Count - 1].Op == IR_LOOP_REL8)
    {
        BOOLEAN anyRead = FALSE;
        for (ULONG i = 0; i < Count; i++)
            if (Nodes[i].Flags & IR_F_READS_Z) { anyRead = TRUE; break; }
        if (!anyRead)
            live = 0;
    }

    for (LONG i = (LONG)Count - 1; i >= 0; i--)
    {
        X86IR_NODE *nd = &Nodes[i];
        if (nd->Flags & IR_F_READS_Z)
            live |= FL_ZF;

        if (nd->Flags & IR_F_SETS_FLAGS)
        {
            UCHAR writes = FL_ALL;
            if (nd->Op == IR_INC32 || nd->Op == IR_DEC32)
                writes = FL_ALL & ~FL_CF; /* INC/DEC preserve CF */
            if ((writes & live) == 0)
            {
                nd->Flags &= ~IR_F_SETS_FLAGS;
                eliminated++;
            }
            else
            {
                live &= ~writes;
            }
        }
    }
    return eliminated;
}

/* =========================================================================
 * Pass 2: 32-bit zapnot 0x0F Coalescing
 * ========================================================================= */
static ULONG X86IrPassCoalesceZap(X86IR_NODE *Nodes, ULONG Count)
{
    ULONG zapsElim = 0;
    for (ULONG i = 0; i < Count; i++)
    {
        X86IR_NODE *nd = &Nodes[i];
        if (nd->Op != IR_ALU32_RR && nd->Op != IR_IMUL32_RR && nd->Op != IR_INC32 && nd->Op != IR_DEC32)
            continue;
        if (nd->Op == IR_ALU32_RR && nd->SubOp == 7) continue;
        UCHAR dst = nd->Dst;

        /* Look ahead for next use of dst: if next use only consumes low 32 bits
         * (ADD/SUB/XOR/OR/AND/IMUL/ST32 value) AND dst is later zapped or overwritten before exit, skip zap! */
        BOOLEAN safeToSkip = FALSE;
        for (ULONG j = i + 1; j < Count; j++)
        {
            X86IR_NODE *u = &Nodes[j];
            /* High-bit sensitive readers */
            if ((u->Op == IR_BSF32 || u->Op == IR_BSR32) && u->Src == dst) break;
            if ((u->Op == IR_LD32_MEM || u->Op == IR_MMX_LD64) && u->Src == dst) break;
            if ((u->Op == IR_ST32_MEM || u->Op == IR_MMX_ST64) && u->Dst == dst) break;
            if (u->Op == IR_LOOP_REL8 && dst == 1 /* ECX */) break;
            if (u->Flags & IR_F_SETS_FLAGS)
            {
                if ((u->Op == IR_ALU32_RR && (u->Dst == dst || u->Src == dst)) ||
                    ((u->Op == IR_INC32 || u->Op == IR_DEC32) && u->Dst == dst))
                    break;
            }
            /* Low-32-only overwrite/producer -> our zap was completely redundant! */
            if (u->Op == IR_ALU32_RR || u->Op == IR_IMUL32_RR || u->Op == IR_INC32 || u->Op == IR_DEC32)
            {
                if (u->Dst == dst && !(u->Op == IR_ALU32_RR && u->SubOp == 7))
                {
                    safeToSkip = TRUE;
                    break;
                }
            }
        }
        if (safeToSkip)
        {
            nd->Flags |= IR_F_SKIP_ZAP;
            zapsElim++;
        }
    }
    return zapsElim;
}

/* =========================================================================
 * Pass 3 + Alpha64 EV67 Optimizing Codegen (LICM + Reclaimed LazyFlag Regs)
 * ========================================================================= */
BOOL X86JitTier2PromoteBlock32(PX86JIT_ENGINE Engine,
                               ULONG CsBase,
                               ULONG StartEip,
                               ULONG *OutAlphaInsns,
                               ULONG *OutDeadFlagsElim,
                               ULONG *OutZapsElim)
{
    X86JIT_TIER1 *t1 = &Engine->Tier1;
    X86IR_NODE nodes[X86IR_MAX_NODES];
    ULONG endEip = StartEip;
    BOOLEAN isSelfLoop = FALSE;

    ULONG count = X86IrDecodeBlock32(Engine, CsBase, StartEip, nodes, X86IR_MAX_NODES, &endEip, &isSelfLoop);
    if (count == 0) return FALSE;

    ULONG deadFlags = X86IrPassDeadFlags(nodes, count, isSelfLoop);
    ULONG zapsElim  = X86IrPassCoalesceZap(nodes, count);

    /* Check if the entire loop is flag-free and uses SWAR byte/word masks -> LICM into t4/t5/t6! */
    BOOLEAN anyFlagWrite = FALSE;
    BOOLEAN usesMask7F = FALSE, usesMask7FFF = FALSE, usesMmx = FALSE;
    UCHAR mmxState = 0;
    for (ULONG i = 0; i < count; i++)
    {
        if (nodes[i].Flags & (IR_F_SETS_FLAGS | IR_F_READS_Z)) anyFlagWrite = TRUE;
        if (nodes[i].Op == IR_MMX_BIN)
        {
            usesMmx = TRUE; mmxState = 1;
            if (nodes[i].SubOp == 0xFC || nodes[i].SubOp == 0xF8) usesMask7F = TRUE;
            if (nodes[i].SubOp == 0xFD || nodes[i].SubOp == 0xF9) usesMask7FFF = TRUE;
        }
        else if (nodes[i].Op == IR_MMX_SHIFT_I || nodes[i].Op == IR_MMX_LD64 || nodes[i].Op == IR_MMX_ST64)
        {
            usesMmx = TRUE; mmxState = 1;
        }
        else if (nodes[i].Op == IR_EMMS)
        {
            mmxState = 2;
        }
    }
    BOOLEAN hoistMasks = (isSelfLoop && !anyFlagWrite && (usesMask7F || usesMask7FFF));

    if (t1->ArenaUsed + 16384 > t1->ArenaSize)
        return FALSE;

    ULONG baseOff = t1->ArenaUsed;
    ALPHA_EMIT em = { (ULONG *)(t1->ArenaBase + baseOff), 0, (t1->ArenaSize - baseOff) / 4, FALSE };

    /* Preheader (runs ONCE per slice before loopTop!): LICM hoisted SWAR masks into reclaimed t4/t5/t6! */
    if (hoistMasks)
    {
        if (usesMask7F)
        {
            EmitLDQ(&em, REG_T4, (SHORT)FIELD_OFFSET(X86JIT_GDP, Mask7F), REG_S0);
            EmitLDQ(&em, REG_T5, (SHORT)FIELD_OFFSET(X86JIT_GDP, Mask80), REG_S0);
        }
        if (usesMask7FFF)
        {
            EmitLDQ(&em, REG_T6, (SHORT)FIELD_OFFSET(X86JIT_GDP, Mask7FFF), REG_S0);
        }
    }

    ULONG loopTop = em.Count;
    BOOLEAN ended = FALSE;

    for (ULONG i = 0; i < count; i++)
    {
        X86IR_NODE *nd = &nodes[i];
        switch (nd->Op)
        {
            case IR_NOP: break;

            case IR_MOV_IMM32:
                EmitMovImm32(&em, g_T2RegMap[nd->Dst], nd->Imm);
                break;

            case IR_INC32:
            case IR_DEC32:
            {
                ULONG r = g_T2RegMap[nd->Dst];
                if (!(nd->Flags & IR_F_SETS_FLAGS))
                {
                    if (nd->Op == IR_INC32) EmitADDQ_I(&em, r, 1, r);
                    else                    EmitSUBQ_I(&em, r, 1, r);
                    if (!(nd->Flags & IR_F_SKIP_ZAP)) EmitZAPNOT_I(&em, r, 0x0F, r);
                }
                else
                {
                    EmitZAPNOT_I(&em, r, 0x0F, REG_T6);
                    if (nd->Op == IR_INC32) EmitADDQ_I(&em, REG_T6, 1, REG_T5);
                    else                    EmitSUBQ_I(&em, REG_T6, 1, REG_T5);
                    EmitZAPNOT_I(&em, REG_T5, 0x0F, r);
                    EmitLDA(&em, REG_T4, (SHORT)(((nd->Op == IR_INC32 ? X86JIT_FLAG_OP_INC : X86JIT_FLAG_OP_DEC) << 8) | 32), REG_ZERO);
                }
                break;
            }

            case IR_ALU32_RR:
            {
                ULONG d = g_T2RegMap[nd->Dst], s = g_T2RegMap[nd->Src];
                if (!(nd->Flags & IR_F_SETS_FLAGS))
                {
                    /* Flag-free 1-cycle Alpha ALU!! */
                    if      (nd->SubOp == 0) EmitADDQ(&em, d, s, d);
                    else if (nd->SubOp == 1) EmitBIS (&em, d, s, d);
                    else if (nd->SubOp == 4) EmitAND (&em, d, s, d);
                    else if (nd->SubOp == 5) EmitSUBQ(&em, d, s, d);
                    else if (nd->SubOp == 6) EmitXOR (&em, d, s, d);
                    if (!(nd->Flags & IR_F_SKIP_ZAP)) EmitZAPNOT_I(&em, d, 0x0F, d);
                }
                else
                {
                    EmitZAPNOT_I(&em, d, 0x0F, REG_T6);
                    EmitZAPNOT_I(&em, s, 0x0F, REG_T10);
                    EmitSTQ(&em, REG_T10, (SHORT)FIELD_OFFSET(X86JIT_GDP, LazyB), REG_S0);
                    if      (nd->SubOp == 0) { EmitADDQ(&em, REG_T6, REG_T10, REG_T5); EmitLDA(&em, REG_T4, (SHORT)((X86JIT_FLAG_OP_ADD << 8) | 32), REG_ZERO); }
                    else if (nd->SubOp == 1) { EmitBIS (&em, REG_T6, REG_T10, REG_T5); EmitLDA(&em, REG_T4, (SHORT)((X86JIT_FLAG_OP_LOGIC << 8) | 32), REG_ZERO); }
                    else if (nd->SubOp == 4) { EmitAND (&em, REG_T6, REG_T10, REG_T5); EmitLDA(&em, REG_T4, (SHORT)((X86JIT_FLAG_OP_LOGIC << 8) | 32), REG_ZERO); }
                    else if (nd->SubOp == 5 || nd->SubOp == 7) { EmitSUBQ(&em, REG_T6, REG_T10, REG_T5); EmitLDA(&em, REG_T4, (SHORT)((X86JIT_FLAG_OP_SUB << 8) | 32), REG_ZERO); }
                    else if (nd->SubOp == 6) { EmitXOR (&em, REG_T6, REG_T10, REG_T5); EmitLDA(&em, REG_T4, (SHORT)((X86JIT_FLAG_OP_LOGIC << 8) | 32), REG_ZERO); }
                    if (nd->SubOp != 7) EmitZAPNOT_I(&em, REG_T5, 0x0F, d);
                }
                break;
            }

            case IR_IMUL32_RR:
            {
                ULONG d = g_T2RegMap[nd->Dst], s = g_T2RegMap[nd->Src];
                EmitMULQ(&em, d, s, d);
                if (!(nd->Flags & IR_F_SKIP_ZAP)) EmitZAPNOT_I(&em, d, 0x0F, d);
                break;
            }

            case IR_BSF32:
            case IR_BSR32:
            {
                ULONG d = g_T2RegMap[nd->Dst], s = g_T2RegMap[nd->Src];
                ULONG tmp = (nd->Flags & IR_F_SETS_FLAGS) ? REG_T5 : REG_T11;
                EmitZAPNOT_I(&em, s, 0x0F, tmp);
                if (nd->Op == IR_BSF32) EmitCTTZ(&em, tmp, REG_T9);
                else { EmitCTLZ(&em, tmp, REG_T9); EmitLDA(&em, REG_T10, 63, REG_ZERO); EmitSUBQ(&em, REG_T10, REG_T9, REG_T9); }
                EmitCMOVNE(&em, tmp, REG_T9, d);
                if (nd->Flags & IR_F_SETS_FLAGS)
                    EmitLDA(&em, REG_T4, (SHORT)((X86JIT_FLAG_OP_LOGIC << 8) | 32), REG_ZERO);
                break;
            }

            case IR_LD32_MEM:
            case IR_ST32_MEM:
            {
                ULONG base = g_T2RegMap[(nd->Op == IR_LD32_MEM) ? nd->Src : nd->Dst];
                EmitZAPNOT_I(&em, base, 0x0F, REG_T9);
                if (nd->Imm != 0)
                {
                    if ((LONG)nd->Imm >= -32768 && (LONG)nd->Imm <= 32767)
                        EmitLDA(&em, REG_T9, (SHORT)(LONG)nd->Imm, REG_T9);
                    else { EmitMovImm32(&em, REG_T11, nd->Imm); EmitADDQ(&em, REG_T9, REG_T11, REG_T9); EmitZAPNOT_I(&em, REG_T9, 0x0F, REG_T9); }
                }
                if (Engine->MemPolicy == X86JIT_MEM_POLICY_OFFSET_BASE)
                    EmitADDQ(&em, REG_T9, REG_S1, REG_T9);
                if (nd->Op == IR_LD32_MEM) { EmitLDL(&em, g_T2RegMap[nd->Dst], 0, REG_T9); EmitZAPNOT_I(&em, g_T2RegMap[nd->Dst], 0x0F, g_T2RegMap[nd->Dst]); }
                else                       { EmitSTL(&em, g_T2RegMap[nd->Src], 0, REG_T9); }
                break;
            }

            case IR_MMX_LD64:
            case IR_MMX_ST64:
            {
                ULONG base = g_T2RegMap[(nd->Op == IR_MMX_LD64) ? nd->Src : nd->Dst];
                EmitZAPNOT_I(&em, base, 0x0F, REG_T9);
                if (nd->Imm != 0) EmitLDA(&em, REG_T9, (SHORT)(LONG)nd->Imm, REG_T9);
                if (Engine->MemPolicy == X86JIT_MEM_POLICY_OFFSET_BASE)
                    EmitADDQ(&em, REG_T9, REG_S1, REG_T9);
                if (nd->Op == IR_MMX_LD64)
                {
                    ULONG p = T2MmxPin(nd->Dst);
                    if (p != 0xFFU) EmitLDQ(&em, p, 0, REG_T9);
                    else { EmitLDQ(&em, REG_T10, 0, REG_T9); T2MmxWr(&em, nd->Dst, REG_T10); }
                }
                else
                {
                    ULONG s = T2MmxRd(&em, nd->Src, REG_T10);
                    EmitSTQ(&em, s, 0, REG_T9);
                }
                break;
            }

            case IR_MMX_SHIFT_I:
            {
                UCHAR kind = (nd->SubOp >> 4) & 3, sub = nd->SubOp & 7, imm8 = (UCHAR)nd->Imm;
                ULONG rVal = T2MmxRd(&em, nd->Dst, REG_T9);
                ULONG p = T2MmxPin(nd->Dst), rOut = (p != 0xFFU) ? p : REG_T9;
                if (kind == 2) /* Qword */
                {
                    if (imm8 >= 64) EmitMOV(&em, REG_ZERO, rOut);
                    else if (sub == 2) EmitSRL_I(&em, rVal, imm8, rOut);
                    else               EmitSLL_I(&em, rVal, imm8, rOut);
                }
                else if (kind == 0) /* Word */
                {
                    if (imm8 >= 16) EmitMOV(&em, REG_ZERO, rOut);
                    else if (imm8 > 0)
                    {
                        /* If imm8==1 && sub==2 && hoistMasks && usesMask7FFF -> Mask7FFF is ALREADY in REG_T6!! */
                        if (imm8 == 1 && sub == 2 && hoistMasks && usesMask7FFF)
                        {
                            EmitSRL_I(&em, rVal, 1, rOut);
                            EmitAND(&em, rOut, REG_T6, rOut); /* 2 Alpha insns instead of 8!! */
                        }
                        else
                        {
                            USHORT keep = (sub == 2) ? (USHORT)(0xFFFFU >> imm8) : (USHORT)((0xFFFFU << imm8) & 0xFFFFU);
                            EmitMovImm16(&em, REG_T10, keep);
                            EmitSLL_I(&em, REG_T10, 16, REG_T11); EmitBIS(&em, REG_T10, REG_T11, REG_T10);
                            EmitSLL_I(&em, REG_T10, 32, REG_T11); EmitBIS(&em, REG_T10, REG_T11, REG_T10);
                            if (sub == 2) EmitSRL_I(&em, rVal, imm8, rOut); else EmitSLL_I(&em, rVal, imm8, rOut);
                            EmitAND(&em, rOut, REG_T10, rOut);
                        }
                    }
                }
                else /* Dword */
                {
                    if (imm8 >= 32) EmitMOV(&em, REG_ZERO, rOut);
                    else if (imm8 > 0)
                    {
                        ULONG keep = (sub == 2) ? (0xFFFFFFFFU >> imm8) : (0xFFFFFFFFU << imm8);
                        EmitMovImm32(&em, REG_T10, keep);
                        EmitSLL_I(&em, REG_T10, 32, REG_T11); EmitBIS(&em, REG_T10, REG_T11, REG_T10);
                        if (sub == 2) EmitSRL_I(&em, rVal, imm8, rOut); else EmitSLL_I(&em, rVal, imm8, rOut);
                        EmitAND(&em, rOut, REG_T10, rOut);
                    }
                }
                T2MmxWr(&em, nd->Dst, rOut);
                break;
            }

            case IR_MMX_BIN:
            {
                UCHAR op2 = nd->SubOp;
                ULONG rA = T2MmxRd(&em, nd->Dst, REG_T9);
                ULONG rB = T2MmxRd(&em, nd->Src, REG_T10);
                ULONG p  = T2MmxPin(nd->Dst), rOut = (p != 0xFFU) ? p : REG_T9;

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
                    EmitLDQ(&em, REG_A0, (SHORT)FIELD_OFFSET(X86JIT_GDP, Mask00FF), REG_S0);
                    EmitMAXSW4(&em, rA, REG_ZERO, REG_T11); EmitMINUW4(&em, REG_T11, REG_A0, REG_T11); EmitPKWB(&em, REG_T11, REG_T11);
                    EmitMAXSW4(&em, rB, REG_ZERO, REG_A1);  EmitMINUW4(&em, REG_A1,  REG_A0, REG_A1);  EmitPKWB(&em, REG_A1,  REG_A1);
                    EmitSLL_I(&em, REG_A1, 32, REG_A1); EmitBIS(&em, REG_T11, REG_A1, rOut);
                }
                else if (op2 == 0xFC || op2 == 0xFD || op2 == 0xF8 || op2 == 0xF9)
                {
                    /* LICM win: use preheader-hoisted t4/t5 (Mask7F/Mask80) or t6 (Mask7FFF) with ZERO ldq! */
                    ULONG mLo, mHi;
                    if (hoistMasks && (op2 == 0xFC || op2 == 0xF8) && usesMask7F)
                    {
                        mLo = REG_T4; mHi = REG_T5; /* ZERO loads! */
                    }
                    else if (hoistMasks && (op2 == 0xFD || op2 == 0xF9) && usesMask7FFF)
                    {
                        mLo = REG_T6; EmitORNOT(&em, REG_ZERO, REG_T6, REG_A1); mHi = REG_A1; /* ZERO loads! */
                    }
                    else
                    {
                        SHORT offLo = (SHORT)((op2 == 0xFC || op2 == 0xF8) ? FIELD_OFFSET(X86JIT_GDP, Mask7F) : FIELD_OFFSET(X86JIT_GDP, Mask7FFF));
                        SHORT offHi = (SHORT)((op2 == 0xFC || op2 == 0xF8) ? FIELD_OFFSET(X86JIT_GDP, Mask80) : FIELD_OFFSET(X86JIT_GDP, Mask8000));
                        EmitLDQ(&em, REG_A0, offLo, REG_S0); EmitLDQ(&em, REG_A1, offHi, REG_S0);
                        mLo = REG_A0; mHi = REG_A1;
                    }
                    EmitXOR(&em, rA, rB, REG_V0); EmitAND(&em, REG_V0, mHi, REG_V0);
                    if (op2 == 0xFC || op2 == 0xFD) { EmitAND(&em, rA, mLo, REG_T11); EmitAND(&em, rB, mLo, REG_A0); EmitADDQ(&em, REG_T11, REG_A0, rOut); EmitXOR(&em, rOut, REG_V0, rOut); }
                    else                            { EmitBIS(&em, rA, mHi, REG_T11); EmitAND(&em, rB, mLo, REG_A0); EmitSUBQ(&em, REG_T11, REG_A0, rOut); EmitXOR(&em, rOut, REG_V0, rOut); EmitXOR(&em, rOut, mHi, rOut); }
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
                T2MmxWr(&em, nd->Dst, rOut);
                break;
            }

            case IR_EMMS: break;

            case IR_LOOP_REL8:
            {
                EmitADDQ_I(&em, REG_A3, (UCHAR)count, REG_A3);
                EmitSUBQ_I(&em, REG_S3, 1, REG_S3);
                EmitZAPNOT_I(&em, REG_S3, 0x0F, REG_S3);
                ULONG brFall = em.Count;
                EmitBEQ(&em, REG_S3, 0);
                if (isSelfLoop && !Engine->VerifyJit)
                {
                    EmitSUBQ_I(&em, REG_A2, 1, REG_A2);
                    EmitBNE(&em, REG_A2, (LONG)(loopTop - em.Count - 1));
                }
                /* Slice-expired exit (at StartEip) */
                if (hoistMasks) EmitMOV(&em, REG_ZERO, REG_T4); /* Restore clean LazyOp=NONE */
                for (int r = 0; r < 8; r++) EmitZAPNOT_I(&em, g_T2RegMap[r], 0x0F, g_T2RegMap[r]);
                if (mmxState) { EmitLDA(&em, REG_T11, mmxState, REG_ZERO); EmitSTQ(&em, REG_T11, (SHORT)FIELD_OFFSET(X86JIT_GDP, MmxState), REG_S0); }
                EmitMovImm32(&em, REG_T9, nd->Imm);
                EmitJMP(&em, REG_ZERO, REG_RA);

                /* Loop-done fallthrough (at endEip) */
                em.Code[brFall] = EncBr(0x39, REG_S3, (LONG)(em.Count - brFall - 1));
                if (hoistMasks) EmitMOV(&em, REG_ZERO, REG_T4);
                for (int r = 0; r < 8; r++) EmitZAPNOT_I(&em, g_T2RegMap[r], 0x0F, g_T2RegMap[r]);
                if (mmxState) { EmitLDA(&em, REG_T11, mmxState, REG_ZERO); EmitSTQ(&em, REG_T11, (SHORT)FIELD_OFFSET(X86JIT_GDP, MmxState), REG_S0); }
                EmitMovImm32(&em, REG_T9, endEip);
                EmitJMP(&em, REG_ZERO, REG_RA);
                ended = TRUE;
                break;
            }

            default:
                return FALSE;
        }
    }

    if (!ended || em.Overflow)
        return FALSE;

    AlphaMemoryBarrier();
    AlphaImb();

    ULONG codeBytes = (em.Count * 4 + 15) & ~15U;
    PVOID nativeFn  = (PVOID)(t1->ArenaBase + baseOff);
    t1->ArenaUsed   = baseOff + codeBytes;

    ULONG linearPc = CsBase + StartEip;
    X86JIT_HASH_ENTRY *ent = &t1->HashTable[T2HashPc(linearPc)];
    ent->GuestLinearPc = linearPc;
    ent->ModeFlags     = (ULONG)Engine->Mode | (Engine->Sas.A20Enabled ? 0x100U : 0U);
    ent->NativeCode    = nativeFn;
    ent->GuestBytes    = (USHORT)(endEip - StartEip);
    ent->GuestInstrs   = (USHORT)count;
    ent->Generation    = t1->Generation;

    if (OutAlphaInsns)    *OutAlphaInsns    = em.Count;
    if (OutDeadFlagsElim) *OutDeadFlagsElim = deadFlags;
    if (OutZapsElim)      *OutZapsElim      = zapsElim;
    (void)usesMmx;
    return TRUE;
}
