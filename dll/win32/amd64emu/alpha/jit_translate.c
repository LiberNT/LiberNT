/*
 * PROJECT:     LiberNT AMD64 emulation host (Alpha64 EV67 JIT)
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Stage 2 x86-64 -> Alpha64 EV67 basic-block translator
 *              (MOV/MOVZX/SX/SXD/LEA/PUSH/POP/NOT/NEG/CDQ/CQO,
 *               ADD/SUB/AND/OR/XOR/CMP/TEST with Lazy EFLAGS in $t8/$t9/$t10,
 *               fused Jcc/SETcc/CMOVcc, direct & indirect JMP/CALL/RET)
 */

#include "jit.h"
#include "jit_emit.h"

/* Scratch registers reserved for in-block deferred EFLAGS (untouched by A_T0..A_T5) */
#define JIT_FL_REG_A    A_T8
#define JIT_FL_REG_B    A_T9
#define JIT_FL_REG_RES  A_T10

typedef struct _JIT_DEC
{
    ULONG64 StartRip;
    ULONG64 Rip;
    UCHAR   Rex;
    UCHAR   Seg;
    BOOLEAN P66, P67, PF2, PF3, Lock;
    UCHAR   Mod, Reg, Rm;
    BOOLEAN IsMem;
    BOOLEAN RipRel;
    int     Base, Index, Scale;
    LONG64  Disp;
} JIT_DEC;

static __inline UCHAR JFetchU8(JIT_DEC *D)
{
    UCHAR v = *(const UCHAR *)(ULONG_PTR)D->Rip;
    D->Rip += 1;
    return v;
}

static __inline USHORT JFetchU16(JIT_DEC *D)
{
    USHORT v;
    memcpy(&v, (const void *)(ULONG_PTR)D->Rip, 2);
    D->Rip += 2;
    return v;
}

static __inline ULONG JFetchU32(JIT_DEC *D)
{
    ULONG v;
    memcpy(&v, (const void *)(ULONG_PTR)D->Rip, 4);
    D->Rip += 4;
    return v;
}

static __inline ULONG64 JFetchU64(JIT_DEC *D)
{
    ULONG64 v;
    memcpy(&v, (const void *)(ULONG_PTR)D->Rip, 8);
    D->Rip += 8;
    return v;
}

static __inline ULONG64 JFetchImm(JIT_DEC *D, int Sz)
{
    if (Sz == 1) return (ULONG64)JFetchU8(D);
    if (Sz == 2) return (ULONG64)JFetchU16(D);
    if (Sz == 4) return (ULONG64)JFetchU32(D);
    return (ULONG64)(LONG64)(LONG)JFetchU32(D);
}

static __inline int JOpSize(const JIT_DEC *D)
{
    if (D->Rex & 8) return 8;
    if (D->P66) return 2;
    return 4;
}

static BOOLEAN JDecodeModRm(JIT_DEC *D)
{
    UCHAR m = JFetchU8(D);
    D->Mod = (m >> 6) & 3;
    D->Reg = ((m >> 3) & 7) | ((D->Rex & 4) ? 8 : 0);
    D->Rm  = (m & 7) | ((D->Rex & 1) ? 8 : 0);
    D->IsMem = (D->Mod != 3);
    D->RipRel = FALSE;
    D->Base = -1;
    D->Index = -1;
    D->Scale = 0;
    D->Disp = 0;

    if (!D->IsMem) return TRUE;
    if (D->P67) return FALSE;

    if ((m & 7) == 4)
    {
        UCHAR sib = JFetchU8(D);
        D->Scale = (sib >> 6) & 3;
        int idx = ((sib >> 3) & 7) | ((D->Rex & 2) ? 8 : 0);
        int base = (sib & 7) | ((D->Rex & 1) ? 8 : 0);
        D->Index = (idx == 4) ? -1 : idx;
        if (D->Mod == 0 && (sib & 7) == 5)
        {
            D->Base = -1;
            D->Disp = (LONG64)(LONG)JFetchU32(D);
        }
        else
        {
            D->Base = base;
            if (D->Mod == 1) D->Disp = (LONG64)(CHAR)JFetchU8(D);
            else if (D->Mod == 2) D->Disp = (LONG64)(LONG)JFetchU32(D);
        }
    }
    else if (D->Mod == 0 && (m & 7) == 5)
    {
        D->RipRel = TRUE;
        D->Disp = (LONG64)(LONG)JFetchU32(D);
    }
    else
    {
        D->Base = D->Rm;
        if (D->Mod == 1) D->Disp = (LONG64)(CHAR)JFetchU8(D);
        else if (D->Mod == 2) D->Disp = (LONG64)(LONG)JFetchU32(D);
    }
    return TRUE;
}

static __inline int PinnedReg(int gpr)
{
    if (gpr == EmuRax) return JIT_REG_RAX;
    if (gpr == EmuRcx) return JIT_REG_RCX;
    if (gpr == EmuRdx) return JIT_REG_RDX;
    if (gpr == EmuRsp) return JIT_REG_RSP;
    return -1;
}

static __inline LONG GprOff(int gpr)
{
    return EmuJitOff.GprBase + gpr * 8;
}

static __inline LONG XmmOff(int xmm)
{
    return EmuJitOff.XmmBase + xmm * 16;
}

static __inline BOOLEAN IsAlignedStack8(const JIT_DEC *D)
{
    return D->IsMem && D->Base == EmuRsp && D->Index == -1 &&
           !D->RipRel && D->Seg == 0 && (D->Disp & 7) == 0 &&
           D->Disp >= -32768 && D->Disp <= 32760;
}

static VOID EmitMaskSz(EV67_BUF *B, int Reg, int Sz)
{
    if (Sz == 1) EmitZAPNOTi(B, Reg, 0x1, Reg);
    else if (Sz == 2) EmitZAPNOTi(B, Reg, 0x3, Reg);
    else if (Sz == 4) EmitZAPNOTi(B, Reg, 0xF, Reg);
}

static VOID EmitSignExtSz(EV67_BUF *B, int Src, int Sz, int Dst)
{
    if (Sz == 1) EmitSEXTB(B, Src, Dst);
    else if (Sz == 2) EmitSEXTW(B, Src, Dst);
    else if (Sz == 4) EmitADDL(B, Src, A_ZERO, Dst);
    else if (Dst != Src) EmitMOV(B, Src, Dst);
}

static VOID EmitLoadGpr(EV67_BUF *B, int Dst, int gpr, int Sz, BOOLEAN HasRex)
{
    if (Sz == 1 && !HasRex && gpr >= 4 && gpr <= 7)
    {
        int p = PinnedReg(gpr - 4);
        if (p >= 0)
            EmitSRLi(B, p, 8, Dst);
        else
        {
            EmitLDQ(B, Dst, GprOff(gpr - 4), JIT_REG_CPU);
            EmitSRLi(B, Dst, 8, Dst);
        }
        EmitZAPNOTi(B, Dst, 0x1, Dst);
        return;
    }
    int p = PinnedReg(gpr);
    if (p >= 0)
    {
        if (Sz == 8) { if (Dst != p) EmitMOV(B, p, Dst); }
        else if (Sz == 4) EmitZAPNOTi(B, p, 0xF, Dst);
        else if (Sz == 2) EmitZAPNOTi(B, p, 0x3, Dst);
        else EmitZAPNOTi(B, p, 0x1, Dst);
        return;
    }
    EmitLDQ(B, Dst, GprOff(gpr), JIT_REG_CPU);
    EmitMaskSz(B, Dst, Sz);
}

static VOID EmitStoreGpr(EV67_BUF *B, int gpr, int Sz, BOOLEAN HasRex, int Src, int T1, int T2)
{
    if (Sz == 1 && !HasRex && gpr >= 4 && gpr <= 7)
    {
        int p = PinnedReg(gpr - 4);
        if (p >= 0)
        {
            EmitZAPNOTi(B, p, 0xFD, p);
            EmitZAPNOTi(B, Src, 0x01, T2);
            EmitSLLi(B, T2, 8, T2);
            EmitBIS(B, p, T2, p);
        }
        else
        {
            EmitLDQ(B, T1, GprOff(gpr - 4), JIT_REG_CPU);
            EmitZAPNOTi(B, T1, 0xFD, T1);
            EmitZAPNOTi(B, Src, 0x01, T2);
            EmitSLLi(B, T2, 8, T2);
            EmitBIS(B, T1, T2, T1);
            EmitSTQ(B, T1, GprOff(gpr - 4), JIT_REG_CPU);
        }
        return;
    }
    int p = PinnedReg(gpr);
    if (p >= 0)
    {
        if (Sz == 8)
        {
            if (Src != p) EmitMOV(B, Src, p);
        }
        else if (Sz == 4)
        {
            EmitZAPNOTi(B, Src, 0xF, p);
        }
        else if (Sz == 2)
        {
            EmitZAPNOTi(B, Src, 0x03, T2);
            EmitZAPNOTi(B, p, 0xFC, p);
            EmitBIS(B, p, T2, p);
        }
        else
        {
            EmitZAPNOTi(B, Src, 0x01, T2);
            EmitZAPNOTi(B, p, 0xFE, p);
            EmitBIS(B, p, T2, p);
        }
        return;
    }
    if (Sz == 8)
    {
        EmitSTQ(B, Src, GprOff(gpr), JIT_REG_CPU);
    }
    else if (Sz == 4)
    {
        EmitZAPNOTi(B, Src, 0xF, T1);
        EmitSTQ(B, T1, GprOff(gpr), JIT_REG_CPU);
    }
    else if (Sz == 2)
    {
        EmitLDQ(B, T1, GprOff(gpr), JIT_REG_CPU);
        EmitZAPNOTi(B, T1, 0xFC, T1);
        EmitZAPNOTi(B, Src, 0x03, T2);
        EmitBIS(B, T1, T2, T1);
        EmitSTQ(B, T1, GprOff(gpr), JIT_REG_CPU);
    }
    else
    {
        EmitLDQ(B, T1, GprOff(gpr), JIT_REG_CPU);
        EmitZAPNOTi(B, T1, 0xFE, T1);
        EmitZAPNOTi(B, Src, 0x01, T2);
        EmitBIS(B, T1, T2, T1);
        EmitSTQ(B, T1, GprOff(gpr), JIT_REG_CPU);
    }
}

static BOOLEAN EmitEa(EV67_BUF *B, const JIT_DEC *D, ULONG64 NextRip, int Dst, int T1, int T2)
{
    if (D->Seg == 0x64) return FALSE;

    if (D->RipRel)
    {
        EmitImm64(B, Dst, NextRip + (ULONG64)D->Disp, T1);
    }
    else
    {
        BOOLEAN hasVal = FALSE;
        if (D->Base >= 0)
        {
            int pb = PinnedReg(D->Base);
            if (pb >= 0) EmitMOV(B, pb, Dst);
            else         EmitLDQ(B, Dst, GprOff(D->Base), JIT_REG_CPU);
            hasVal = TRUE;
        }
        if (D->Index >= 0)
        {
            int pi = PinnedReg(D->Index);
            int idxReg = (pi >= 0) ? pi : T1;
            if (pi < 0) EmitLDQ(B, T1, GprOff(D->Index), JIT_REG_CPU);
            if (!hasVal)
            {
                if (D->Scale == 0) EmitMOV(B, idxReg, Dst);
                else EmitSLLi(B, idxReg, (ULONG)D->Scale, Dst);
                hasVal = TRUE;
            }
            else
            {
                if (D->Scale == 0) EmitADDQ(B, Dst, idxReg, Dst);
                else if (D->Scale == 1) { EmitSLLi(B, idxReg, 1, T1); EmitADDQ(B, Dst, T1, Dst); }
                else if (D->Scale == 2) EmitS4ADDQ(B, idxReg, Dst, Dst);
                else EmitS8ADDQ(B, idxReg, Dst, Dst);
            }
        }
        if (!hasVal)
        {
            EmitImm64(B, Dst, (ULONG64)D->Disp, T1);
        }
        else if (D->Disp != 0)
        {
            if (D->Disp >= -32768 && D->Disp <= 32767)
                EmitLDA(B, Dst, (LONG)D->Disp, Dst);
            else
            {
                EmitImm64(B, T1, (ULONG64)D->Disp, T2);
                EmitADDQ(B, Dst, T1, Dst);
            }
        }
    }

    if (D->Seg == 0x65)
    {
        EmitLDQ(B, T1, EmuJitOff.GuestTebOff, JIT_REG_CPU);
        EmitADDQ(B, Dst, T1, Dst);
    }
    return TRUE;
}

static VOID RecordPcMap(EMU_JIT_PCMAP *PcMap, PUSHORT Count, ULONG HostOff, ULONG64 GuestOff)
{
    if (*Count < EMU_JIT_MAX_PCMAP)
    {
        PcMap[*Count].HostOff  = (USHORT)HostOff;
        PcMap[*Count].GuestOff = (USHORT)GuestOff;
        (*Count)++;
    }
}

/* Flush in-block lazy flags ($t8/$t9/$t10) into EMU_CPU before exiting the block */
static VOID EmitSaveLazyFlags(EV67_BUF *B, ULONG FlOp, int FlSz)
{
    if (FlOp == JIT_FL_NONE) return;
    EmitLDA(B, A_T6, (LONG)FlOp, A_ZERO);
    EmitSTL(B, A_T6, EmuJitOff.LazyOpOff, JIT_REG_CPU);
    EmitLDA(B, A_T6, (LONG)FlSz, A_ZERO);
    EmitSTL(B, A_T6, EmuJitOff.LazySzOff, JIT_REG_CPU);
    EmitSTQ(B, JIT_FL_REG_RES, EmuJitOff.LazyResOff, JIT_REG_CPU);
    if (FlOp == JIT_FL_ADD || FlOp == JIT_FL_SUB ||
        FlOp == JIT_FL_INC || FlOp == JIT_FL_DEC ||
        FlOp == JIT_FL_SHL || FlOp == JIT_FL_SHR || FlOp == JIT_FL_SAR ||
        FlOp == JIT_FL_IMUL || FlOp == JIT_FL_FPCMP)
    {
        EmitSTQ(B, JIT_FL_REG_A, EmuJitOff.LazyAOff, JIT_REG_CPU);
        EmitSTQ(B, JIT_FL_REG_B, EmuJitOff.LazyBOff, JIT_REG_CPU);
    }
}

/* Emit core ALU (alu = 0:ADD, 1:OR, 4:AND, 5:SUB, 6:XOR, 7:CMP).
   Inputs: JIT_FL_REG_A = a (masked to Sz), JIT_FL_REG_B = b (masked to Sz).
   Output: JIT_FL_REG_RES = result (masked to Sz), sets *OutFlOp and *OutFlSz. */
static __attribute__((unused)) VOID EmitCoreAlu(EV67_BUF *B, int alu, int Sz, PULONG OutFlOp, int *OutFlSz)
{
    switch (alu)
    {
        case 0: /* ADD */
            EmitADDQ(B, JIT_FL_REG_A, JIT_FL_REG_B, JIT_FL_REG_RES);
            EmitMaskSz(B, JIT_FL_REG_RES, Sz);
            *OutFlOp = JIT_FL_ADD;
            *OutFlSz = Sz;
            break;
        case 1: /* OR */
            EmitBIS(B, JIT_FL_REG_A, JIT_FL_REG_B, JIT_FL_REG_RES);
            EmitMaskSz(B, JIT_FL_REG_RES, Sz);
            *OutFlOp = JIT_FL_LOGIC;
            *OutFlSz = Sz;
            break;
        case 4: /* AND */
            EmitAND(B, JIT_FL_REG_A, JIT_FL_REG_B, JIT_FL_REG_RES);
            EmitMaskSz(B, JIT_FL_REG_RES, Sz);
            *OutFlOp = JIT_FL_LOGIC;
            *OutFlSz = Sz;
            break;
        case 5: /* SUB */
        case 7: /* CMP */
            EmitSUBQ(B, JIT_FL_REG_A, JIT_FL_REG_B, JIT_FL_REG_RES);
            EmitMaskSz(B, JIT_FL_REG_RES, Sz);
            *OutFlOp = JIT_FL_SUB;
            *OutFlSz = Sz;
            break;
        case 6: /* XOR */
            EmitXOR(B, JIT_FL_REG_A, JIT_FL_REG_B, JIT_FL_REG_RES);
            EmitMaskSz(B, JIT_FL_REG_RES, Sz);
            *OutFlOp = JIT_FL_LOGIC;
            *OutFlSz = Sz;
            break;
    }
}

/* Evaluate fused x86-64 condition code cc (0..15) from in-block lazy flags into Dst (0 or 1).
   Returns FALSE if cc cannot be fused for this FlOp (caller terminates block cleanly). */
static BOOLEAN EmitEvalFusedCC(EV67_BUF *B, ULONG FlOp, int FlSz, int cc, int Dst, int T1, int T2)
{
    if (FlOp == JIT_FL_SUB)
    {
        switch (cc)
        {
            case 2: EmitCMPULT(B, JIT_FL_REG_A, JIT_FL_REG_B, Dst); return TRUE;                         /* B/CF */
            case 3: EmitCMPULT(B, JIT_FL_REG_A, JIT_FL_REG_B, Dst); EmitXORi(B, Dst, 1, Dst); return TRUE; /* AE */
            case 4: EmitCMPEQ(B, JIT_FL_REG_A, JIT_FL_REG_B, Dst); return TRUE;                          /* E/Z */
            case 5: EmitCMPEQ(B, JIT_FL_REG_A, JIT_FL_REG_B, Dst); EmitXORi(B, Dst, 1, Dst); return TRUE;  /* NE */
            case 6: EmitCMPULE(B, JIT_FL_REG_A, JIT_FL_REG_B, Dst); return TRUE;                         /* BE */
            case 7: EmitCMPULE(B, JIT_FL_REG_A, JIT_FL_REG_B, Dst); EmitXORi(B, Dst, 1, Dst); return TRUE; /* A */
            case 8: EmitSignExtSz(B, JIT_FL_REG_RES, FlSz, T1); EmitCMPLT(B, T1, A_ZERO, Dst); return TRUE; /* S */
            case 9: EmitSignExtSz(B, JIT_FL_REG_RES, FlSz, T1); EmitCMPLT(B, T1, A_ZERO, Dst); EmitXORi(B, Dst, 1, Dst); return TRUE; /* NS */
            case 12: EmitSignExtSz(B, JIT_FL_REG_A, FlSz, T1); EmitSignExtSz(B, JIT_FL_REG_B, FlSz, T2); EmitCMPLT(B, T1, T2, Dst); return TRUE; /* L */
            case 13: EmitSignExtSz(B, JIT_FL_REG_A, FlSz, T1); EmitSignExtSz(B, JIT_FL_REG_B, FlSz, T2); EmitCMPLT(B, T1, T2, Dst); EmitXORi(B, Dst, 1, Dst); return TRUE; /* GE */
            case 14: EmitSignExtSz(B, JIT_FL_REG_A, FlSz, T1); EmitSignExtSz(B, JIT_FL_REG_B, FlSz, T2); EmitCMPLE(B, T1, T2, Dst); return TRUE; /* LE */
            case 15: EmitSignExtSz(B, JIT_FL_REG_A, FlSz, T1); EmitSignExtSz(B, JIT_FL_REG_B, FlSz, T2); EmitCMPLE(B, T1, T2, Dst); EmitXORi(B, Dst, 1, Dst); return TRUE; /* G */
            default: return FALSE;
        }
    }
    if (FlOp == JIT_FL_LOGIC)
    {
        switch (cc)
        {
            case 4: case 6: EmitCMPEQ(B, JIT_FL_REG_RES, A_ZERO, Dst); return TRUE;                          /* E, BE (CF=0) */
            case 5: case 7: EmitCMPEQ(B, JIT_FL_REG_RES, A_ZERO, Dst); EmitXORi(B, Dst, 1, Dst); return TRUE;  /* NE, A (CF=0) */
            case 8: case 12: EmitSignExtSz(B, JIT_FL_REG_RES, FlSz, T1); EmitCMPLT(B, T1, A_ZERO, Dst); return TRUE; /* S, L (OF=0) */
            case 9: case 13: EmitSignExtSz(B, JIT_FL_REG_RES, FlSz, T1); EmitCMPLT(B, T1, A_ZERO, Dst); EmitXORi(B, Dst, 1, Dst); return TRUE; /* NS, GE */
            case 14: EmitSignExtSz(B, JIT_FL_REG_RES, FlSz, T1); EmitCMPLE(B, T1, A_ZERO, Dst); return TRUE; /* LE (OF=0) */
            case 15: EmitSignExtSz(B, JIT_FL_REG_RES, FlSz, T1); EmitCMPLE(B, T1, A_ZERO, Dst); EmitXORi(B, Dst, 1, Dst); return TRUE; /* G (OF=0) */
            default: return FALSE;
        }
    }
    if (FlOp == JIT_FL_ADD)
    {
        switch (cc)
        {
            case 2: EmitCMPULT(B, JIT_FL_REG_RES, JIT_FL_REG_A, Dst); return TRUE;                          /* B/CF */
            case 3: EmitCMPULT(B, JIT_FL_REG_RES, JIT_FL_REG_A, Dst); EmitXORi(B, Dst, 1, Dst); return TRUE; /* AE */
            case 4: EmitCMPEQ(B, JIT_FL_REG_RES, A_ZERO, Dst); return TRUE;                                 /* E/Z */
            case 5: EmitCMPEQ(B, JIT_FL_REG_RES, A_ZERO, Dst); EmitXORi(B, Dst, 1, Dst); return TRUE;       /* NE */
            case 8: EmitSignExtSz(B, JIT_FL_REG_RES, FlSz, T1); EmitCMPLT(B, T1, A_ZERO, Dst); return TRUE; /* S */
            case 9: EmitSignExtSz(B, JIT_FL_REG_RES, FlSz, T1); EmitCMPLT(B, T1, A_ZERO, Dst); EmitXORi(B, Dst, 1, Dst); return TRUE; /* NS */
            default: return FALSE;
        }
    }
    if (FlOp == JIT_FL_SHL || FlOp == JIT_FL_SHR || FlOp == JIT_FL_SAR ||
        FlOp == JIT_FL_INC || FlOp == JIT_FL_DEC)
    {
        switch (cc)
        {
            case 4: EmitCMPEQ(B, JIT_FL_REG_RES, A_ZERO, Dst); return TRUE;
            case 5: EmitCMPEQ(B, JIT_FL_REG_RES, A_ZERO, Dst); EmitXORi(B, Dst, 1, Dst); return TRUE;
            case 8: EmitSignExtSz(B, JIT_FL_REG_RES, FlSz, T1); EmitCMPLT(B, T1, A_ZERO, Dst); return TRUE;
            case 9: EmitSignExtSz(B, JIT_FL_REG_RES, FlSz, T1); EmitCMPLT(B, T1, A_ZERO, Dst); EmitXORi(B, Dst, 1, Dst); return TRUE;
            default: return FALSE;
        }
    }
    if (FlOp == JIT_FL_FPCMP)
    {
        /* A = lt (0 or 2.0), B = eq (0 or 2.0), RES = un (0 or 2.0); OF=SF=AF=0 */
        switch (cc)
        {
            case 2: EmitBIS(B, JIT_FL_REG_A, JIT_FL_REG_RES, T1); EmitCMPEQ(B, T1, A_ZERO, Dst); EmitXORi(B, Dst, 1, Dst); return TRUE; /* B/CF: lt|un */
            case 3: EmitBIS(B, JIT_FL_REG_A, JIT_FL_REG_RES, T1); EmitCMPEQ(B, T1, A_ZERO, Dst); return TRUE;                           /* AE: !(lt|un) */
            case 4: EmitBIS(B, JIT_FL_REG_B, JIT_FL_REG_RES, T1); EmitCMPEQ(B, T1, A_ZERO, Dst); EmitXORi(B, Dst, 1, Dst); return TRUE; /* E/ZF: eq|un */
            case 5: EmitBIS(B, JIT_FL_REG_B, JIT_FL_REG_RES, T1); EmitCMPEQ(B, T1, A_ZERO, Dst); return TRUE;                           /* NE: !(eq|un) */
            case 6: EmitBIS(B, JIT_FL_REG_A, JIT_FL_REG_B, T1); EmitBIS(B, T1, JIT_FL_REG_RES, T1); EmitCMPEQ(B, T1, A_ZERO, Dst); EmitXORi(B, Dst, 1, Dst); return TRUE; /* BE: lt|eq|un */
            case 7: EmitBIS(B, JIT_FL_REG_A, JIT_FL_REG_B, T1); EmitBIS(B, T1, JIT_FL_REG_RES, T1); EmitCMPEQ(B, T1, A_ZERO, Dst); return TRUE; /* A: !(lt|eq|un) */
            case 10: EmitCMPEQ(B, JIT_FL_REG_RES, A_ZERO, Dst); EmitXORi(B, Dst, 1, Dst); return TRUE;                                  /* P/PF: un */
            case 11: EmitCMPEQ(B, JIT_FL_REG_RES, A_ZERO, Dst); return TRUE;                                                            /* NP: !un */
            default: return FALSE;
        }
    }
    return FALSE;
}

BOOLEAN
EmuJitTranslateBlock(
    ULONG64 GuestRip,
    ULONG *CodeOut,
    ULONG CodeCap,
    PULONG OutWords,
    PULONG OutGuestLen,
    EMU_JIT_PCMAP *PcMapOut,
    PUSHORT OutPcMapCount,
    PUSHORT OutFlags)
{
    EV67_BUF B = { CodeOut, 0, CodeCap, FALSE, FALSE };
    ULONG64 CurRip = GuestRip;
    ULONG Translated = 0;
    USHORT MapCnt = 0;
    BOOLEAN BlockEnded = FALSE;
    BOOLEAN HasMemWrite = FALSE;
    ULONG FlOp = JIT_FL_NONE;
    int   FlSz = 4;
    BOOLEAN PartialFl = FALSE;
    ULONG   cpCount = 0, cpTrans = 0, cpFlOp = JIT_FL_NONE;
    USHORT  cpMap = 0;
    ULONG64 cpRip = GuestRip;
    int     cpFlSz = 4;
    #define SAVE_PARTIAL_CP() do { \
        if (!PartialFl) { \
            cpCount = insnHostOff; cpMap = insnMapCnt; cpRip = CurRip; \
            cpTrans = Translated; cpFlOp = FlOp; cpFlSz = FlSz; \
            PartialFl = TRUE; \
        } \
    } while (0)
    #define ROLLBACK_PARTIAL() do { \
        if (PartialFl) { \
            B.Count = cpCount; MapCnt = cpMap; CurRip = cpRip; \
            Translated = cpTrans; FlOp = cpFlOp; FlSz = cpFlSz; \
            PartialFl = FALSE; BlockEnded = FALSE; \
        } \
    } while (0)

    _SEH2_TRY
    {
        while (Translated < EMU_JIT_MAX_INSNS && !BlockEnded)
        {
            if (B.Count + 64 >= B.Capacity) break;

            JIT_DEC D;
            RtlZeroMemory(&D, sizeof(D));
            D.StartRip = CurRip;
            D.Rip = CurRip;

            UCHAR op;
            for (;;)
            {
                op = JFetchU8(&D);
                if (op == 0x66) { D.P66 = TRUE; continue; }
                if (op == 0x67) { D.P67 = TRUE; continue; }
                if (op == 0xF2) { D.PF2 = TRUE; continue; }
                if (op == 0xF3) { D.PF3 = TRUE; continue; }
                if (op == 0xF0) { D.Lock = TRUE; continue; }
                if (op == 0x64 || op == 0x65) { D.Seg = op; continue; }
                if (op == 0x2E || op == 0x3E || op == 0x26 || op == 0x36) continue;
                if ((op & 0xF0) == 0x40) { D.Rex = op; continue; }
                break;
            }
            int sz = JOpSize(&D);
            if (D.Lock) break;

            ULONG insnHostOff = B.Count;
            USHORT insnMapCnt = MapCnt;
            ULONG64 insnGuestOff = D.StartRip - GuestRip;
            if (insnGuestOff > 0xFFFFu) break;
            #define BAIL_INSN() do { B.Count = insnHostOff; MapCnt = insnMapCnt; goto done_block; } while (0)

            /* --- ALU r/m, r / r, r/m / AL/rAX, imm (0x00..0x3D) --- */
            if (op < 0x40 && (op & 7) < 6)
            {
                int alu = (op >> 3) & 7;
                int mode = op & 7;
                if (alu == 2 || alu == 3) break; /* ADC/SBB: fallback */

                if (mode == 0 || mode == 1) /* r/m, r */
                {
                    int asz = (mode == 0) ? 1 : sz;
                    if (!JDecodeModRm(&D)) break;
                    if (D.IsMem)
                    {
                        RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                        if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) break;
                        EmitLoadMem(&B, JIT_FL_REG_A, A_T1, asz, A_T2, A_T3);
                        EmitLoadGpr(&B, JIT_FL_REG_B, D.Reg, asz, D.Rex != 0);
                        EmitCoreAlu(&B, alu, asz, &FlOp, &FlSz);
                        if (alu != 7) { HasMemWrite = TRUE; EmitStoreMem(&B, JIT_FL_REG_RES, A_T1, asz, A_T2, A_T3, A_T4, A_T5); }
                    }
                    else
                    {
                        EmitLoadGpr(&B, JIT_FL_REG_A, D.Rm, asz, D.Rex != 0);
                        EmitLoadGpr(&B, JIT_FL_REG_B, D.Reg, asz, D.Rex != 0);
                        EmitCoreAlu(&B, alu, asz, &FlOp, &FlSz);
                        if (alu != 7) EmitStoreGpr(&B, D.Rm, asz, D.Rex != 0, JIT_FL_REG_RES, A_T1, A_T2);
                    }
                }
                else if (mode == 2 || mode == 3) /* r, r/m */
                {
                    int asz = (mode == 2) ? 1 : sz;
                    if (!JDecodeModRm(&D)) break;
                    EmitLoadGpr(&B, JIT_FL_REG_A, D.Reg, asz, D.Rex != 0);
                    if (D.IsMem)
                    {
                        RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                        if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) break;
                        EmitLoadMem(&B, JIT_FL_REG_B, A_T1, asz, A_T2, A_T3);
                    }
                    else
                    {
                        EmitLoadGpr(&B, JIT_FL_REG_B, D.Rm, asz, D.Rex != 0);
                    }
                    EmitCoreAlu(&B, alu, asz, &FlOp, &FlSz);
                    if (alu != 7) EmitStoreGpr(&B, D.Reg, asz, D.Rex != 0, JIT_FL_REG_RES, A_T1, A_T2);
                }
                else /* mode 4 (AL, imm8) / mode 5 (rAX, imm) */
                {
                    int asz = (mode == 4) ? 1 : sz;
                    ULONG64 imm = JFetchImm(&D, asz);
                    EmitLoadGpr(&B, JIT_FL_REG_A, EmuRax, asz, FALSE);
                    EmitImm64(&B, JIT_FL_REG_B, imm, A_T1);
                    EmitMaskSz(&B, JIT_FL_REG_B, asz);
                    EmitCoreAlu(&B, alu, asz, &FlOp, &FlSz);
                    if (alu != 7) EmitStoreGpr(&B, EmuRax, asz, FALSE, JIT_FL_REG_RES, A_T1, A_T2);
                }
                PartialFl = FALSE;
                CurRip = D.Rip;
                Translated++;
                continue;
            }

            /* --- PUSH r64 (50..57) --- */
            if ((op & 0xF8) == 0x50 && !D.P66)
            {
                int r = (op & 7) | ((D.Rex & 1) ? 8 : 0);
                int pr = PinnedReg(r);
                B.HasMemWrite = TRUE;
                RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                if (pr >= 0)
                {
                    EmitSTQ(&B, pr, -8, JIT_REG_RSP);
                }
                else
                {
                    EmitLDQ(&B, A_T0, GprOff(r), JIT_REG_CPU);
                    EmitSTQ(&B, A_T0, -8, JIT_REG_RSP);
                }
                EmitLDA(&B, JIT_REG_RSP, -8, JIT_REG_RSP);
                CurRip = D.Rip;
                Translated++;
                continue;
            }

            /* --- POP r64 (58..5F) --- */
            if ((op & 0xF8) == 0x58 && !D.P66)
            {
                int r = (op & 7) | ((D.Rex & 1) ? 8 : 0);
                int pr = PinnedReg(r);
                RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                if (pr >= 0 && pr != JIT_REG_RSP)
                {
                    EmitLDQ(&B, pr, 0, JIT_REG_RSP);
                    EmitLDA(&B, JIT_REG_RSP, 8, JIT_REG_RSP);
                }
                else
                {
                    EmitLDQ(&B, A_T0, 0, JIT_REG_RSP);
                    EmitLDA(&B, JIT_REG_RSP, 8, JIT_REG_RSP);
                    EmitStoreGpr(&B, r, 8, TRUE, A_T0, A_T1, A_T2);
                }
                CurRip = D.Rip;
                Translated++;
                continue;
            }

            /* --- IMUL r, r/m, imm32/imm8 (69 / 6B) --- */
            if ((op == 0x69 || op == 0x6B) && !D.P66)
            {
                if (!JDecodeModRm(&D)) BAIL_INSN();
                ULONG64 imm = (op == 0x6B) ? (ULONG64)(LONG64)(CHAR)JFetchU8(&D)
                                           : (ULONG64)(LONG64)(LONG)JFetchU32(&D);
                if (D.IsMem)
                {
                    RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                    if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) BAIL_INSN();
                    EmitLoadMem(&B, JIT_FL_REG_A, A_T1, sz, A_T2, A_T3);
                }
                else
                {
                    EmitLoadGpr(&B, JIT_FL_REG_A, D.Rm, sz, TRUE);
                }
                EmitImm64(&B, JIT_FL_REG_B, imm, A_T1);
                if (sz == 8) EmitMULQ(&B, JIT_FL_REG_A, JIT_FL_REG_B, JIT_FL_REG_RES);
                else         { EmitMULL(&B, JIT_FL_REG_A, JIT_FL_REG_B, JIT_FL_REG_RES); EmitZAPNOTi(&B, JIT_FL_REG_RES, 0xF, JIT_FL_REG_RES); }
                EmitStoreGpr(&B, D.Reg, sz, TRUE, JIT_FL_REG_RES, A_T1, A_T2);
                FlOp = JIT_FL_IMUL;
                FlSz = sz;
                PartialFl = FALSE;
                CurRip = D.Rip;
                Translated++;
                continue;
            }

            /* --- PUSH imm8 / imm32 (6A / 68) --- */
            if ((op == 0x6A || op == 0x68) && !D.P66)
            {
                ULONG64 imm = (op == 0x6A) ? (ULONG64)(LONG64)(CHAR)JFetchU8(&D)
                                           : (ULONG64)(LONG64)(LONG)JFetchU32(&D);
                B.HasMemWrite = TRUE;
                RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                EmitImm64(&B, A_T0, imm, A_T2);
                EmitSTQ(&B, A_T0, -8, JIT_REG_RSP);
                EmitLDA(&B, JIT_REG_RSP, -8, JIT_REG_RSP);
                CurRip = D.Rip;
                Translated++;
                continue;
            }

            /* --- Jcc rel8 (70..7F) --- */
            if ((op & 0xF0) == 0x70)
            {
                int cc = op & 0xF;
                if (FlOp == JIT_FL_NONE || PartialFl) break;
                LONG64 disp = (LONG64)(CHAR)JFetchU8(&D);
                ULONG64 takenRip = D.Rip + (ULONG64)disp;
                ULONG64 fallRip  = D.Rip;
                if (!EmitEvalFusedCC(&B, FlOp, FlSz, cc, A_T0, A_T1, A_T2)) BAIL_INSN();
                EmitSaveLazyFlags(&B, FlOp, FlSz);
                EmitImm64(&B, A_V0, fallRip, A_T1);
                EmitImm64(&B, A_T2, takenRip, A_T1);
                EmitCMOVNE(&B, A_T0, A_T2, A_V0);
                EmitRET(&B, A_ZERO, A_RA);
                CurRip = D.Rip;
                Translated++;
                BlockEnded = TRUE;
                continue;
            }

            /* --- ALU r/m, imm (80, 81, 83) --- */
            if (op == 0x80 || op == 0x81 || op == 0x83)
            {
                int asz = (op == 0x80) ? 1 : sz;
                if (!JDecodeModRm(&D)) break;
                int alu = D.Reg & 7;
                if (alu == 2 || alu == 3) break; /* ADC/SBB */
                ULONG64 imm = (op == 0x80) ? JFetchU8(&D)
                            : (op == 0x83 ? (ULONG64)(LONG64)(CHAR)JFetchU8(&D) : JFetchImm(&D, sz));
                if (D.IsMem)
                {
                    RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                    if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) break;
                    EmitLoadMem(&B, JIT_FL_REG_A, A_T1, asz, A_T2, A_T3);
                    EmitImm64(&B, JIT_FL_REG_B, imm, A_T2);
                    EmitMaskSz(&B, JIT_FL_REG_B, asz);
                    EmitCoreAlu(&B, alu, asz, &FlOp, &FlSz);
                    if (alu != 7) EmitStoreMem(&B, JIT_FL_REG_RES, A_T1, asz, A_T2, A_T3, A_T4, A_T5);
                }
                else
                {
                    EmitLoadGpr(&B, JIT_FL_REG_A, D.Rm, asz, D.Rex != 0);
                    EmitImm64(&B, JIT_FL_REG_B, imm, A_T1);
                    EmitMaskSz(&B, JIT_FL_REG_B, asz);
                    EmitCoreAlu(&B, alu, asz, &FlOp, &FlSz);
                    if (alu != 7) EmitStoreGpr(&B, D.Rm, asz, D.Rex != 0, JIT_FL_REG_RES, A_T1, A_T2);
                }
                PartialFl = FALSE;
                CurRip = D.Rip;
                Translated++;
                continue;
            }

            /* --- TEST r/m, r (84, 85) --- */
            if (op == 0x84 || op == 0x85)
            {
                int asz = (op == 0x84) ? 1 : sz;
                if (!JDecodeModRm(&D)) break;
                if (D.IsMem)
                {
                    RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                    if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) break;
                    EmitLoadMem(&B, JIT_FL_REG_A, A_T1, asz, A_T2, A_T3);
                }
                else
                {
                    EmitLoadGpr(&B, JIT_FL_REG_A, D.Rm, asz, D.Rex != 0);
                }
                EmitLoadGpr(&B, JIT_FL_REG_B, D.Reg, asz, D.Rex != 0);
                EmitCoreAlu(&B, 4 /* AND */, asz, &FlOp, &FlSz);
                PartialFl = FALSE;
                CurRip = D.Rip;
                Translated++;
                continue;
            }

            /* --- TEST AL/rAX, imm (A8, A9) --- */
            if (op == 0xA8 || op == 0xA9)
            {
                int asz = (op == 0xA8) ? 1 : sz;
                ULONG64 imm = JFetchImm(&D, asz);
                EmitLoadGpr(&B, JIT_FL_REG_A, EmuRax, asz, FALSE);
                EmitImm64(&B, JIT_FL_REG_B, imm, A_T1);
                EmitMaskSz(&B, JIT_FL_REG_B, asz);
                EmitCoreAlu(&B, 4 /* AND */, asz, &FlOp, &FlSz);
                PartialFl = FALSE;
                CurRip = D.Rip;
                Translated++;
                continue;
            }

            /* --- MOV r, imm (B0..BF) --- */
            if ((op & 0xF8) == 0xB0)
            {
                int r = (op & 7) | ((D.Rex & 1) ? 8 : 0);
                UCHAR imm = JFetchU8(&D);
                EmitImm64(&B, A_T0, imm, A_T1);
                EmitStoreGpr(&B, r, 1, D.Rex != 0, A_T0, A_T1, A_T2);
                CurRip = D.Rip;
                Translated++;
                continue;
            }
            if ((op & 0xF8) == 0xB8)
            {
                int r = (op & 7) | ((D.Rex & 1) ? 8 : 0);
                ULONG64 imm = (sz == 8) ? JFetchU64(&D) : (sz == 2 ? JFetchU16(&D) : JFetchU32(&D));
                EmitImm64(&B, A_T0, imm, A_T1);
                EmitStoreGpr(&B, r, sz, TRUE, A_T0, A_T1, A_T2);
                CurRip = D.Rip;
                Translated++;
                continue;
            }

            /* --- XCHG r, rAX (91..97) & reg-reg XCHG (87) --- */
            if ((op >= 0x91 && op <= 0x97) || (op == 0x90 && (D.Rex & 1)))
            {
                int r = (op & 7) | ((D.Rex & 1) ? 8 : 0);
                EmitLoadGpr(&B, A_T0, EmuRax, sz, TRUE);
                EmitLoadGpr(&B, A_T1, r, sz, TRUE);
                EmitStoreGpr(&B, EmuRax, sz, TRUE, A_T1, A_T2, A_T3);
                EmitStoreGpr(&B, r, sz, TRUE, A_T0, A_T2, A_T3);
                CurRip = D.Rip;
                Translated++;
                continue;
            }
            if (op == 0x87)
            {
                if (!JDecodeModRm(&D)) BAIL_INSN();
                if (!D.IsMem)
                {
                    EmitLoadGpr(&B, A_T0, D.Reg, sz, TRUE);
                    EmitLoadGpr(&B, A_T1, D.Rm, sz, TRUE);
                    EmitStoreGpr(&B, D.Reg, sz, TRUE, A_T1, A_T2, A_T3);
                    EmitStoreGpr(&B, D.Rm, sz, TRUE, A_T0, A_T2, A_T3);
                    CurRip = D.Rip;
                    Translated++;
                    continue;
                }
                BAIL_INSN();
            }

            /* --- NOP (90) / PAUSE (F3 90) --- */
            if (op == 0x90 && !(D.Rex & 1))
            {
                CurRip = D.Rip;
                Translated++;
                continue;
            }

            /* --- CDQ / CQO (99) --- */
            if (op == 0x99 && !D.P66)
            {
                if (sz == 8)
                {
                    EmitSRAi(&B, JIT_REG_RAX, 63, JIT_REG_RDX);
                }
                else
                {
                    EmitADDL(&B, JIT_REG_RAX, A_ZERO, A_T0);
                    EmitSRAi(&B, A_T0, 63, A_T0);
                    EmitZAPNOTi(&B, A_T0, 0xF, JIT_REG_RDX);
                }
                CurRip = D.Rip;
                Translated++;
                continue;
            }

            /* --- MOV r/m, r (88, 89) --- */
            if (op == 0x88 || op == 0x89)
            {
                int msz = (op == 0x88) ? 1 : sz;
                if (!JDecodeModRm(&D)) break;
                if (D.IsMem)
                {
                    RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                    if (msz == 8 && IsAlignedStack8(&D))
                    {
                        int pr = PinnedReg(D.Reg);
                        B.HasMemWrite = TRUE;
                        if (pr >= 0)
                            EmitSTQ(&B, pr, (LONG)D.Disp, JIT_REG_RSP);
                        else
                        {
                            EmitLDQ(&B, A_T0, GprOff(D.Reg), JIT_REG_CPU);
                            EmitSTQ(&B, A_T0, (LONG)D.Disp, JIT_REG_RSP);
                        }
                    }
                    else
                    {
                        if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) break;
                        EmitLoadGpr(&B, A_T0, D.Reg, msz, D.Rex != 0);
                        EmitStoreMem(&B, A_T0, A_T1, msz, A_T2, A_T3, A_T4, A_T5);
                    }
                }
                else
                {
                    EmitLoadGpr(&B, A_T0, D.Reg, msz, D.Rex != 0);
                    EmitStoreGpr(&B, D.Rm, msz, D.Rex != 0, A_T0, A_T1, A_T2);
                }
                CurRip = D.Rip;
                Translated++;
                continue;
            }

            /* --- MOV r, r/m (8A, 8B) --- */
            if (op == 0x8A || op == 0x8B)
            {
                int msz = (op == 0x8A) ? 1 : sz;
                if (!JDecodeModRm(&D)) break;
                if (D.IsMem)
                {
                    RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                    if (msz == 8 && IsAlignedStack8(&D))
                    {
                        int pr = PinnedReg(D.Reg);
                        B.HasMemWrite = TRUE;
                        if (pr >= 0)
                            EmitLDQ(&B, pr, (LONG)D.Disp, JIT_REG_RSP);
                        else
                        {
                            EmitLDQ(&B, A_T0, (LONG)D.Disp, JIT_REG_RSP);
                            EmitSTQ(&B, A_T0, GprOff(D.Reg), JIT_REG_CPU);
                        }
                        CurRip = D.Rip;
                        Translated++;
                        continue;
                    }
                    if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) break;
                    EmitLoadMem(&B, A_T0, A_T1, msz, A_T2, A_T3);
                }
                else
                {
                    EmitLoadGpr(&B, A_T0, D.Rm, msz, D.Rex != 0);
                }
                EmitStoreGpr(&B, D.Reg, msz, D.Rex != 0, A_T0, A_T1, A_T2);
                CurRip = D.Rip;
                Translated++;
                continue;
            }

            /* --- Shifts/Rotates: C0/C1/D0/D1 (/0 ROL, /1 ROR, /4 SHL, /5 SHR, /7 SAR) & D3 (/4,/5,/7 by CL) --- */
            if (op == 0xC0 || op == 0xC1 || op == 0xD0 || op == 0xD1 || op == 0xD3)
            {
                int ssz = (op == 0xC0 || op == 0xD0) ? 1 : sz;
                if (!JDecodeModRm(&D)) BAIL_INSN();
                int sub = D.Reg & 7;
                if (op == 0xD3)
                {
                    BAIL_INSN();
                }
#if 0
                if ((sub == 0 || sub == 1) && (ssz == 4 || ssz == 8)) /* ROL / ROR */
                {
                    ULONG bits = (ssz == 8) ? 64u : 32u;
                    ULONG c = (op < 0xD0) ? (ULONG)JFetchU8(&D) : 1u;
                    c &= (bits - 1u);
                    if (c == 0) { CurRip = D.Rip; Translated++; continue; }
                    SAVE_PARTIAL_CP();
                    if (D.IsMem)
                    {
                        RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                        if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) BAIL_INSN();
                        EmitLoadMem(&B, A_T0, A_T1, ssz, A_T2, A_T3);
                    }
                    else
                    {
                        EmitLoadGpr(&B, A_T0, D.Rm, ssz, TRUE);
                    }
                    if (sub == 0) /* ROL */
                    {
                        EmitSLLi(&B, A_T0, c, A_T2);
                        EmitSRLi(&B, A_T0, bits - c, A_T3);
                    }
                    else /* ROR */
                    {
                        EmitSRLi(&B, A_T0, c, A_T2);
                        EmitSLLi(&B, A_T0, bits - c, A_T3);
                    }
                    EmitBIS(&B, A_T2, A_T3, A_T0);
                    EmitMaskSz(&B, A_T0, ssz);
                    if (D.IsMem) { HasMemWrite = TRUE; EmitStoreMem(&B, A_T0, A_T1, ssz, A_T2, A_T3, A_T4, A_T5); }
                    else         EmitStoreGpr(&B, D.Rm, ssz, TRUE, A_T0, A_T1, A_T2);
                    CurRip = D.Rip;
                    Translated++;
                    continue;
                }
#endif
                if (sub != 4 && sub != 5 && sub != 7) BAIL_INSN();
                ULONG c = (op < 0xD0) ? (ULONG)JFetchU8(&D) : 1u;
                c &= (ssz == 8) ? 63u : 31u;
                if (c == 0)
                {
                    /* Shift by 0: no-op, flags unchanged! */
                    CurRip = D.Rip;
                    Translated++;
                    continue;
                }
                if (D.IsMem)
                {
                    RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                    if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) BAIL_INSN();
                    EmitLoadMem(&B, JIT_FL_REG_A, A_T1, ssz, A_T2, A_T3);
                }
                else
                {
                    EmitLoadGpr(&B, JIT_FL_REG_A, D.Rm, ssz, D.Rex != 0);
                }
                EmitLDA(&B, JIT_FL_REG_B, (LONG)c, A_ZERO);
                if (sub == 4) /* SHL */
                {
                    EmitSLLi(&B, JIT_FL_REG_A, c, JIT_FL_REG_RES);
                    EmitMaskSz(&B, JIT_FL_REG_RES, ssz);
                    FlOp = JIT_FL_SHL;
                }
                else if (sub == 5) /* SHR */
                {
                    EmitSRLi(&B, JIT_FL_REG_A, c, JIT_FL_REG_RES);
                    FlOp = JIT_FL_SHR;
                }
                else /* SAR */
                {
                    EmitSignExtSz(&B, JIT_FL_REG_A, ssz, JIT_FL_REG_RES);
                    EmitSRAi(&B, JIT_FL_REG_RES, c, JIT_FL_REG_RES);
                    EmitMaskSz(&B, JIT_FL_REG_RES, ssz);
                    FlOp = JIT_FL_SAR;
                }
                FlSz = ssz;
                if (D.IsMem)
                {
                    HasMemWrite = TRUE;
                    EmitStoreMem(&B, JIT_FL_REG_RES, A_T1, ssz, A_T2, A_T3, A_T4, A_T5);
                }
                else
                    EmitStoreGpr(&B, D.Rm, ssz, D.Rex != 0, JIT_FL_REG_RES, A_T1, A_T2);
                PartialFl = FALSE;
                CurRip = D.Rip;
                Translated++;
                continue;
            }

            /* --- MOV r/m, imm (C6 /0, C7 /0) --- */
            if (op == 0xC6 || op == 0xC7)
            {
                int msz = (op == 0xC6) ? 1 : sz;
                if (!JDecodeModRm(&D) || (D.Reg & 7) != 0) break;
                ULONG64 imm = (op == 0xC6) ? JFetchU8(&D)
                            : (sz == 2 ? JFetchU16(&D) : (ULONG64)(LONG64)(LONG)JFetchU32(&D));
                if (D.IsMem)
                {
                    RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                    if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) break;
                    EmitImm64(&B, A_T0, imm, A_T2);
                    EmitStoreMem(&B, A_T0, A_T1, msz, A_T2, A_T3, A_T4, A_T5);
                }
                else
                {
                    EmitImm64(&B, A_T0, imm, A_T1);
                    EmitStoreGpr(&B, D.Rm, msz, D.Rex != 0, A_T0, A_T1, A_T2);
                }
                CurRip = D.Rip;
                Translated++;
                continue;
            }

            /* --- LEA r, m (8D) --- */
            if (op == 0x8D)
            {
                if (!JDecodeModRm(&D) || !D.IsMem) break;
                UCHAR savedSeg = D.Seg;
                D.Seg = 0;
                if (!EmitEa(&B, &D, D.Rip, A_T0, A_T1, A_T2)) break;
                D.Seg = savedSeg;
                EmitStoreGpr(&B, D.Reg, sz, TRUE, A_T0, A_T1, A_T2);
                CurRip = D.Rip;
                Translated++;
                continue;
            }

            /* --- MOVSXD r, r/m32 (63) --- */
            if (op == 0x63)
            {
                if (!JDecodeModRm(&D)) break;
                if (D.IsMem)
                {
                    RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                    if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) break;
                    EmitLoadMem(&B, A_T0, A_T1, 4, A_T2, A_T3);
                }
                else
                {
                    EmitLoadGpr(&B, A_T0, D.Rm, 4, TRUE);
                }
                if (sz == 8) EmitADDL(&B, A_T0, A_ZERO, A_T0);
                EmitStoreGpr(&B, D.Reg, sz, TRUE, A_T0, A_T1, A_T2);
                CurRip = D.Rip;
                Translated++;
                continue;
            }

            /* --- F6 / F7: TEST r/m, imm (/0,/1), NOT (/2), NEG (/3) --- */
            if (op == 0xF6 || op == 0xF7)
            {
                int gsz = (op == 0xF6) ? 1 : sz;
                if (!JDecodeModRm(&D)) break;
                int sub = D.Reg & 7;
                if (sub == 0 || sub == 1) /* TEST r/m, imm */
                {
                    ULONG64 imm = (op == 0xF6) ? JFetchU8(&D) : JFetchImm(&D, sz);
                    if (D.IsMem)
                    {
                        RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                        if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) break;
                        EmitLoadMem(&B, JIT_FL_REG_A, A_T1, gsz, A_T2, A_T3);
                    }
                    else
                    {
                        EmitLoadGpr(&B, JIT_FL_REG_A, D.Rm, gsz, D.Rex != 0);
                    }
                    EmitImm64(&B, JIT_FL_REG_B, imm, A_T1);
                    EmitMaskSz(&B, JIT_FL_REG_B, gsz);
                    EmitCoreAlu(&B, 4 /* AND */, gsz, &FlOp, &FlSz);
                    PartialFl = FALSE;
                    CurRip = D.Rip;
                    Translated++;
                    continue;
                }
                if (sub == 2) /* NOT r/m (does not modify flags!) */
                {
                    if (D.IsMem)
                    {
                        RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                        if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) break;
                        EmitLoadMem(&B, A_T0, A_T1, gsz, A_T2, A_T3);
                        EmitORNOT(&B, A_ZERO, A_T0, A_T0);
                        HasMemWrite = TRUE;
                        EmitStoreMem(&B, A_T0, A_T1, gsz, A_T2, A_T3, A_T4, A_T5);
                    }
                    else
                    {
                        EmitLoadGpr(&B, A_T0, D.Rm, gsz, D.Rex != 0);
                        EmitORNOT(&B, A_ZERO, A_T0, A_T0);
                        EmitStoreGpr(&B, D.Rm, gsz, D.Rex != 0, A_T0, A_T1, A_T2);
                    }
                    CurRip = D.Rip;
                    Translated++;
                    continue;
                }
                if (sub == 3) /* NEG r/m -> SUB 0, v */
                {
                    EmitMOV(&B, A_ZERO, JIT_FL_REG_A);
                    if (D.IsMem)
                    {
                        RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                        if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) break;
                        EmitLoadMem(&B, JIT_FL_REG_B, A_T1, gsz, A_T2, A_T3);
                        EmitCoreAlu(&B, 5 /* SUB */, gsz, &FlOp, &FlSz);
                        HasMemWrite = TRUE;
                        EmitStoreMem(&B, JIT_FL_REG_RES, A_T1, gsz, A_T2, A_T3, A_T4, A_T5);
                    }
                    else
                    {
                        EmitLoadGpr(&B, JIT_FL_REG_B, D.Rm, gsz, D.Rex != 0);
                        EmitCoreAlu(&B, 5 /* SUB */, gsz, &FlOp, &FlSz);
                        EmitStoreGpr(&B, D.Rm, gsz, D.Rex != 0, JIT_FL_REG_RES, A_T1, A_T2);
                    }
                    PartialFl = FALSE;
                    CurRip = D.Rip;
                    Translated++;
                    continue;
                }
                break;
            }

            /* --- FE/FF: INC (/0), DEC (/1) with CF-safe checkpoint; CALL (/2), JMP (/4), PUSH (/6) --- */
            if ((op == 0xFE || op == 0xFF) && !D.P66)
            {
                if (!JDecodeModRm(&D)) BAIL_INSN();
                int sub = D.Reg & 7;
                if (sub == 0 || sub == 1) /* INC / DEC */
                {
                    BAIL_INSN();
                }
                if (op == 0xFE) BAIL_INSN();
                if (sub == 2 || sub == 4) /* indirect CALL / JMP */
                {
                    if (PartialFl) break;
                    if (D.IsMem)
                    {
                        RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                        if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) break;
                        EmitLoadMem(&B, A_V0, A_T1, 8, A_T2, A_T3);
                    }
                    else
                    {
                        EmitLoadGpr(&B, A_V0, D.Rm, 8, TRUE);
                    }
                    if (sub == 2)
                    {
                        B.HasMemWrite = TRUE;
                        RecordPcMap(PcMapOut, &MapCnt, B.Count, insnGuestOff);
                        EmitImm64(&B, A_T0, D.Rip, A_T2);
                        EmitSTQ(&B, A_T0, -8, JIT_REG_RSP);
                        EmitLDA(&B, JIT_REG_RSP, -8, JIT_REG_RSP);
                    }
                    EmitSaveLazyFlags(&B, FlOp, FlSz);
                    EmitRET(&B, A_ZERO, A_RA);
                    CurRip = D.Rip;
                    Translated++;
                    BlockEnded = TRUE;
                    continue;
                }
                if (sub == 6) /* PUSH r/m64 */
                {
                    B.HasMemWrite = TRUE;
                    RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                    if (D.IsMem)
                    {
                        if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) break;
                        EmitLoadMem(&B, A_T0, A_T1, 8, A_T2, A_T3);
                    }
                    else
                    {
                        EmitLoadGpr(&B, A_T0, D.Rm, 8, TRUE);
                    }
                    EmitSTQ(&B, A_T0, -8, JIT_REG_RSP);
                    EmitLDA(&B, JIT_REG_RSP, -8, JIT_REG_RSP);
                    CurRip = D.Rip;
                    Translated++;
                    continue;
                }
                break;
            }

            /* --- Two-byte 0x0F ops --- */
            if (op == 0x0F)
            {
                UCHAR op2 = JFetchU8(&D);
                if (op2 == 0x1F) /* multi-byte NOP */
                {
                    if (!JDecodeModRm(&D)) break;
                    CurRip = D.Rip;
                    Translated++;
                    continue;
                }
                if ((op2 & 0xF0) == 0x80) /* Jcc rel32 */
                {
                    int cc = op2 & 0xF;
                    if (FlOp == JIT_FL_NONE || PartialFl) break;
                    LONG64 disp = (LONG64)(LONG)JFetchU32(&D);
                    ULONG64 takenRip = D.Rip + (ULONG64)disp;
                    ULONG64 fallRip  = D.Rip;
                    if (!EmitEvalFusedCC(&B, FlOp, FlSz, cc, A_T0, A_T1, A_T2)) BAIL_INSN();
                    EmitSaveLazyFlags(&B, FlOp, FlSz);
                    EmitImm64(&B, A_V0, fallRip, A_T1);
                    EmitImm64(&B, A_T2, takenRip, A_T1);
                    EmitCMOVNE(&B, A_T0, A_T2, A_V0);
                    EmitRET(&B, A_ZERO, A_RA);
                    CurRip = D.Rip;
                    Translated++;
                    BlockEnded = TRUE;
                    continue;
                }
                if ((op2 & 0xF0) == 0x90) /* SETcc r/m8 */
                {
                    int cc = op2 & 0xF;
                    if (FlOp == JIT_FL_NONE || PartialFl) break;
                    if (!JDecodeModRm(&D)) break;
                    if (!EmitEvalFusedCC(&B, FlOp, FlSz, cc, A_T0, A_T1, A_T2)) BAIL_INSN();
                    if (D.IsMem)
                    {
                        RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                        if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) break;
                        EmitStoreMem(&B, A_T0, A_T1, 1, A_T2, A_T3, A_T4, A_T5);
                    }
                    else
                    {
                        EmitStoreGpr(&B, D.Rm, 1, D.Rex != 0, A_T0, A_T1, A_T2);
                    }
                    CurRip = D.Rip;
                    Translated++;
                    continue;
                }
                if ((op2 & 0xF0) == 0x40) /* CMOVcc r, r/m */
                {
                    int cc = op2 & 0xF;
                    if (FlOp == JIT_FL_NONE || PartialFl) break;
                    if (!JDecodeModRm(&D)) break;
                    if (D.IsMem)
                    {
                        RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                        if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) break;
                        EmitLoadMem(&B, A_T3, A_T1, sz, A_T2, A_T4);
                    }
                    else
                    {
                        EmitLoadGpr(&B, A_T3, D.Rm, sz, TRUE);
                    }
                    if (!EmitEvalFusedCC(&B, FlOp, FlSz, cc, A_T0, A_T1, A_T2)) BAIL_INSN();
                    EmitLoadGpr(&B, A_T4, D.Reg, sz, TRUE);
                    EmitCMOVNE(&B, A_T0, A_T3, A_T4);
                    EmitStoreGpr(&B, D.Reg, sz, TRUE, A_T4, A_T1, A_T2);
                    CurRip = D.Rip;
                    Translated++;
                    continue;
                }
                /* --- SSE/SSE2 XMM loads/stores & bitwise ops (100% flag-preserving) --- */
                if (op2 == 0x10 || op2 == 0x28 || op2 == 0x6F) /* MOVUPS/UPD/SS/SD / MOVAPS/APD / MOVDQA/DQU load */
                {
                    if (!JDecodeModRm(&D)) BAIL_INSN();
                    if (op2 == 0x10 && D.PF3) /* MOVSS xmm, xmm/m32 */
                    {
                        if (D.IsMem)
                        {
                            RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                            if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) BAIL_INSN();
                            EmitLoadMem(&B, A_T0, A_T1, 4, A_T2, A_T3);
                            EmitSTQ(&B, A_T0, XmmOff(D.Reg), JIT_REG_CPU);
                            EmitSTQ(&B, A_ZERO, XmmOff(D.Reg) + 8, JIT_REG_CPU);
                        }
                        else
                        {
                            EmitLDL(&B, A_T0, XmmOff(D.Rm), JIT_REG_CPU);
                            EmitSTL(&B, A_T0, XmmOff(D.Reg), JIT_REG_CPU);
                        }
                    }
                    else if (op2 == 0x10 && D.PF2) /* MOVSD xmm, xmm/m64 */
                    {
                        if (D.IsMem)
                        {
                            RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                            if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) BAIL_INSN();
                            EmitLoadMem(&B, A_T0, A_T1, 8, A_T2, A_T3);
                            EmitSTQ(&B, A_T0, XmmOff(D.Reg), JIT_REG_CPU);
                            EmitSTQ(&B, A_ZERO, XmmOff(D.Reg) + 8, JIT_REG_CPU);
                        }
                        else
                        {
                            EmitLDQ(&B, A_T0, XmmOff(D.Rm), JIT_REG_CPU);
                            EmitSTQ(&B, A_T0, XmmOff(D.Reg), JIT_REG_CPU);
                        }
                    }
                    else /* 128-bit load */
                    {
                        if (D.IsMem)
                        {
                            RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                            if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) BAIL_INSN();
                            EmitLoadMem(&B, A_T0, A_T1, 8, A_T2, A_T3);
                            EmitSTQ(&B, A_T0, XmmOff(D.Reg), JIT_REG_CPU);
                            EmitLDA(&B, A_T1, 8, A_T1);
                            EmitLoadMem(&B, A_T0, A_T1, 8, A_T2, A_T3);
                            EmitSTQ(&B, A_T0, XmmOff(D.Reg) + 8, JIT_REG_CPU);
                        }
                        else
                        {
                            EmitLDQ(&B, A_T0, XmmOff(D.Rm), JIT_REG_CPU);
                            EmitLDQ(&B, A_T1, XmmOff(D.Rm) + 8, JIT_REG_CPU);
                            EmitSTQ(&B, A_T0, XmmOff(D.Reg), JIT_REG_CPU);
                            EmitSTQ(&B, A_T1, XmmOff(D.Reg) + 8, JIT_REG_CPU);
                        }
                    }
                    CurRip = D.Rip;
                    Translated++;
                    continue;
                }
                if (op2 == 0x11 || op2 == 0x29 || op2 == 0x7F) /* MOVUPS/UPD/SS/SD / MOVAPS/APD / MOVDQA/DQU store */
                {
                    if (!JDecodeModRm(&D)) BAIL_INSN();
                    if (op2 == 0x11 && D.PF3) /* MOVSS xmm/m32, xmm */
                    {
                        if (D.IsMem)
                        {
                            RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                            if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) BAIL_INSN();
                            EmitLDL(&B, A_T0, XmmOff(D.Reg), JIT_REG_CPU);
                            EmitStoreMem(&B, A_T0, A_T1, 4, A_T2, A_T3, A_T4, A_T5);
                        }
                        else
                        {
                            EmitLDL(&B, A_T0, XmmOff(D.Reg), JIT_REG_CPU);
                            EmitSTL(&B, A_T0, XmmOff(D.Rm), JIT_REG_CPU);
                        }
                    }
                    else if (op2 == 0x11 && D.PF2) /* MOVSD xmm/m64, xmm */
                    {
                        if (D.IsMem)
                        {
                            RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                            if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) BAIL_INSN();
                            EmitLDQ(&B, A_T0, XmmOff(D.Reg), JIT_REG_CPU);
                            EmitStoreMem(&B, A_T0, A_T1, 8, A_T2, A_T3, A_T4, A_T5);
                        }
                        else
                        {
                            EmitLDQ(&B, A_T0, XmmOff(D.Reg), JIT_REG_CPU);
                            EmitSTQ(&B, A_T0, XmmOff(D.Rm), JIT_REG_CPU);
                        }
                    }
                    else /* 128-bit store */
                    {
                        if (D.IsMem)
                        {
                            RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                            if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) BAIL_INSN();
                            EmitLDQ(&B, A_T0, XmmOff(D.Reg), JIT_REG_CPU);
                            EmitStoreMem(&B, A_T0, A_T1, 8, A_T2, A_T3, A_T4, A_T5);
                            EmitLDA(&B, A_T1, 8, A_T1);
                            EmitLDQ(&B, A_T0, XmmOff(D.Reg) + 8, JIT_REG_CPU);
                            EmitStoreMem(&B, A_T0, A_T1, 8, A_T2, A_T3, A_T4, A_T5);
                        }
                        else
                        {
                            EmitLDQ(&B, A_T0, XmmOff(D.Reg), JIT_REG_CPU);
                            EmitLDQ(&B, A_T1, XmmOff(D.Reg) + 8, JIT_REG_CPU);
                            EmitSTQ(&B, A_T0, XmmOff(D.Rm), JIT_REG_CPU);
                            EmitSTQ(&B, A_T1, XmmOff(D.Rm) + 8, JIT_REG_CPU);
                        }
                    }
                    CurRip = D.Rip;
                    Translated++;
                    continue;
                }
                if (op2 == 0x6E) /* MOVD / MOVQ xmm, r/m */
                {
                    int msz = (D.Rex & 8) ? 8 : 4;
                    if (!JDecodeModRm(&D)) BAIL_INSN();
                    if (D.IsMem)
                    {
                        RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                        if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) BAIL_INSN();
                        EmitLoadMem(&B, A_T0, A_T1, msz, A_T2, A_T3);
                    }
                    else
                    {
                        EmitLoadGpr(&B, A_T0, D.Rm, msz, TRUE);
                    }
                    EmitSTQ(&B, A_T0, XmmOff(D.Reg), JIT_REG_CPU);
                    EmitSTQ(&B, A_ZERO, XmmOff(D.Reg) + 8, JIT_REG_CPU);
                    CurRip = D.Rip;
                    Translated++;
                    continue;
                }
                if (op2 == 0x7E) /* MOVD/MOVQ r/m, xmm OR F3 0F 7E MOVQ xmm, xmm/m64 */
                {
                    if (!JDecodeModRm(&D)) BAIL_INSN();
                    if (D.PF3)
                    {
                        if (D.IsMem)
                        {
                            RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                            if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) BAIL_INSN();
                            EmitLoadMem(&B, A_T0, A_T1, 8, A_T2, A_T3);
                        }
                        else
                        {
                            EmitLDQ(&B, A_T0, XmmOff(D.Rm), JIT_REG_CPU);
                        }
                        EmitSTQ(&B, A_T0, XmmOff(D.Reg), JIT_REG_CPU);
                        EmitSTQ(&B, A_ZERO, XmmOff(D.Reg) + 8, JIT_REG_CPU);
                    }
                    else
                    {
                        int msz = (D.Rex & 8) ? 8 : 4;
                        EmitLDQ(&B, A_T0, XmmOff(D.Reg), JIT_REG_CPU);
                        if (D.IsMem)
                        {
                            RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                            if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) BAIL_INSN();
                            EmitStoreMem(&B, A_T0, A_T1, msz, A_T2, A_T3, A_T4, A_T5);
                        }
                        else
                        {
                            EmitStoreGpr(&B, D.Rm, msz, TRUE, A_T0, A_T1, A_T2);
                        }
                    }
                    CurRip = D.Rip;
                    Translated++;
                    continue;
                }
                if (op2 == 0xEF || op2 == 0x57 || op2 == 0xEB || op2 == 0x56 ||
                    op2 == 0xDB || op2 == 0x54 || op2 == 0xDF || op2 == 0x55) /* PXOR/XORPS, POR/ORPS, PAND/ANDPS, PANDN/ANDNPS */
                {
                    if (!JDecodeModRm(&D)) BAIL_INSN();
                    if ((op2 == 0xEF || op2 == 0x57) && !D.IsMem && D.Reg == D.Rm)
                    {
                        /* PXOR xmm, xmm -> zero */
                        EmitSTQ(&B, A_ZERO, XmmOff(D.Reg), JIT_REG_CPU);
                        EmitSTQ(&B, A_ZERO, XmmOff(D.Reg) + 8, JIT_REG_CPU);
                    }
                    else
                    {
                        if (D.IsMem)
                        {
                            RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                            if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) BAIL_INSN();
                            EmitLoadMem(&B, A_T2, A_T1, 8, A_T4, A_T5);
                            EmitLDA(&B, A_T1, 8, A_T1);
                            EmitLoadMem(&B, A_T3, A_T1, 8, A_T4, A_T5);
                        }
                        else
                        {
                            EmitLDQ(&B, A_T2, XmmOff(D.Rm), JIT_REG_CPU);
                            EmitLDQ(&B, A_T3, XmmOff(D.Rm) + 8, JIT_REG_CPU);
                        }
                        EmitLDQ(&B, A_T0, XmmOff(D.Reg), JIT_REG_CPU);
                        EmitLDQ(&B, A_T1, XmmOff(D.Reg) + 8, JIT_REG_CPU);
                        if (op2 == 0xEF || op2 == 0x57) { EmitXOR(&B, A_T0, A_T2, A_T0); EmitXOR(&B, A_T1, A_T3, A_T1); }
                        else if (op2 == 0xEB || op2 == 0x56) { EmitBIS(&B, A_T0, A_T2, A_T0); EmitBIS(&B, A_T1, A_T3, A_T1); }
                        else if (op2 == 0xDB || op2 == 0x54) { EmitAND(&B, A_T0, A_T2, A_T0); EmitAND(&B, A_T1, A_T3, A_T1); }
                        else { EmitBIC(&B, A_T2, A_T0, A_T0); EmitBIC(&B, A_T3, A_T1, A_T1); } /* PANDN: (~dst) & src */
                        EmitSTQ(&B, A_T0, XmmOff(D.Reg), JIT_REG_CPU);
                        EmitSTQ(&B, A_T1, XmmOff(D.Reg) + 8, JIT_REG_CPU);
                    }
                    CurRip = D.Rip;
                    Translated++;
                    continue;
                }
                if (op2 == 0xAF && !D.P66) /* IMUL r, r/m */
                {
                    if (!JDecodeModRm(&D)) BAIL_INSN();
                    EmitLoadGpr(&B, JIT_FL_REG_A, D.Reg, sz, TRUE);
                    if (D.IsMem)
                    {
                        RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                        if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) BAIL_INSN();
                        EmitLoadMem(&B, JIT_FL_REG_B, A_T1, sz, A_T2, A_T3);
                    }
                    else
                    {
                        EmitLoadGpr(&B, JIT_FL_REG_B, D.Rm, sz, TRUE);
                    }
                    if (sz == 8) EmitMULQ(&B, JIT_FL_REG_A, JIT_FL_REG_B, JIT_FL_REG_RES);
                    else         { EmitMULL(&B, JIT_FL_REG_A, JIT_FL_REG_B, JIT_FL_REG_RES); EmitZAPNOTi(&B, JIT_FL_REG_RES, 0xF, JIT_FL_REG_RES); }
                    EmitStoreGpr(&B, D.Reg, sz, TRUE, JIT_FL_REG_RES, A_T1, A_T2);
                    FlOp = JIT_FL_IMUL;
                    FlSz = sz;
                    PartialFl = FALSE;
                    CurRip = D.Rip;
                    Translated++;
                    continue;
                }
                /* --- UCOMISS/UCOMISD/COMISS/COMISD (0F 2E / 0F 2F) --- */
                if (!D.PF2 && !D.PF3 && (op2 == 0x2E || op2 == 0x2F))
                {
                    if (!JDecodeModRm(&D)) BAIL_INSN();
                    BOOLEAN isDbl = D.P66;
                    int msz = isDbl ? 8 : 4;
                    if (D.IsMem)
                    {
                        RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                        if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) BAIL_INSN();
                        EmitLoadMem(&B, A_T0, A_T1, msz, A_T2, A_T3);
                        if (isDbl) { EmitSTQ(&B, A_T0, 72, A_SP); EmitLDT(&B, 1, 72, A_SP); }
                        else       { EmitSTL(&B, A_T0, 72, A_SP); EmitLDS(&B, 1, 72, A_SP); }
                    }
                    else
                    {
                        if (isDbl) EmitLDT(&B, 1, XmmOff(D.Rm), JIT_REG_CPU);
                        else       EmitLDS(&B, 1, XmmOff(D.Rm), JIT_REG_CPU);
                    }
                    if (isDbl) EmitLDT(&B, 0, XmmOff(D.Reg), JIT_REG_CPU);
                    else       EmitLDS(&B, 0, XmmOff(D.Reg), JIT_REG_CPU);
                    EmitCMPTLT(&B, 0, 1, 2); EmitSTT(&B, 2, 72, A_SP); EmitLDQ(&B, JIT_FL_REG_A, 72, A_SP);
                    EmitCMPTEQ(&B, 0, 1, 2); EmitSTT(&B, 2, 72, A_SP); EmitLDQ(&B, JIT_FL_REG_B, 72, A_SP);
                    EmitCMPTUN(&B, 0, 1, 2); EmitSTT(&B, 2, 72, A_SP); EmitLDQ(&B, JIT_FL_REG_RES, 72, A_SP);
                    FlOp = JIT_FL_FPCMP;
                    FlSz = msz;
                    PartialFl = FALSE;
                    CurRip = D.Rip;
                    Translated++;
                    continue;
                }
                /* --- Stage 5: Trap-free EV67 /sui scalar SSE/SSE2 FP (ADD/SUB/MUL/DIV/CVT) --- */
                if ((D.PF3 || D.PF2) &&
                    (op2 == 0x58 || op2 == 0x5C || op2 == 0x59 || op2 == 0x5E ||
                     op2 == 0x5A || op2 == 0x2A))
                {
                    if (!JDecodeModRm(&D)) BAIL_INSN();
                    BOOLEAN isDbl = D.PF2;
                    if (op2 == 0x2A) /* CVTSI2SS / CVTSI2SD */
                    {
                        int isz = (D.Rex & 8) ? 8 : 4;
                        if (D.IsMem)
                        {
                            RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                            if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) BAIL_INSN();
                            EmitLoadMem(&B, A_T0, A_T1, isz, A_T2, A_T3);
                        }
                        else
                        {
                            EmitLoadGpr(&B, A_T0, D.Rm, isz, TRUE);
                        }
                        if (isz == 4) EmitADDL(&B, A_T0, A_ZERO, A_T0);
                        EmitSTQ(&B, A_T0, 72, A_SP);
                        EmitLDT(&B, 1, 72, A_SP);
                        if (isDbl) { EmitCVTQT(&B, 1, 0); EmitSTT(&B, 0, XmmOff(D.Reg), JIT_REG_CPU); }
                        else       { EmitCVTQS(&B, 1, 0); EmitSTS(&B, 0, XmmOff(D.Reg), JIT_REG_CPU); }
                    }
                    else if (op2 == 0x5A) /* CVTSS2SD (F3) / CVTSD2SS (F2) */
                    {
                        int msz = isDbl ? 8 : 4;
                        if (D.IsMem)
                        {
                            RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                            if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) BAIL_INSN();
                            EmitLoadMem(&B, A_T0, A_T1, msz, A_T2, A_T3);
                            if (isDbl) { EmitSTQ(&B, A_T0, 72, A_SP); EmitLDT(&B, 1, 72, A_SP); }
                            else       { EmitSTL(&B, A_T0, 72, A_SP); EmitLDS(&B, 1, 72, A_SP); }
                        }
                        else
                        {
                            if (isDbl) EmitLDT(&B, 1, XmmOff(D.Rm), JIT_REG_CPU);
                            else       EmitLDS(&B, 1, XmmOff(D.Rm), JIT_REG_CPU);
                        }
                        if (isDbl) { EmitCVTTS(&B, 1, 0); EmitSTS(&B, 0, XmmOff(D.Reg), JIT_REG_CPU); }
                        else       { EmitCVTST(&B, 1, 0); EmitSTT(&B, 0, XmmOff(D.Reg), JIT_REG_CPU); }
                    }
                    else /* ADDSS/ADDSD, SUBSS/SUBSD, MULSS/MULSD, DIVSS/DIVSD */
                    {
                        int msz = isDbl ? 8 : 4;
                        if (D.IsMem)
                        {
                            RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                            if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) BAIL_INSN();
                            EmitLoadMem(&B, A_T0, A_T1, msz, A_T2, A_T3);
                            if (isDbl) { EmitSTQ(&B, A_T0, 72, A_SP); EmitLDT(&B, 1, 72, A_SP); }
                            else       { EmitSTL(&B, A_T0, 72, A_SP); EmitLDS(&B, 1, 72, A_SP); }
                        }
                        else
                        {
                            if (isDbl) EmitLDT(&B, 1, XmmOff(D.Rm), JIT_REG_CPU);
                            else       EmitLDS(&B, 1, XmmOff(D.Rm), JIT_REG_CPU);
                        }
                        if (isDbl) EmitLDT(&B, 0, XmmOff(D.Reg), JIT_REG_CPU);
                        else       EmitLDS(&B, 0, XmmOff(D.Reg), JIT_REG_CPU);
                        if (op2 == 0x58)      { if (isDbl) EmitADDT(&B, 0, 1, 0); else EmitADDS(&B, 0, 1, 0); }
                        else if (op2 == 0x5C) { if (isDbl) EmitSUBT(&B, 0, 1, 0); else EmitSUBS(&B, 0, 1, 0); }
                        else if (op2 == 0x59) { if (isDbl) EmitMULT(&B, 0, 1, 0); else EmitMULS(&B, 0, 1, 0); }
                        else                  { if (isDbl) EmitDIVT(&B, 0, 1, 0); else EmitDIVS(&B, 0, 1, 0); }
                        if (isDbl) EmitSTT(&B, 0, XmmOff(D.Reg), JIT_REG_CPU);
                        else       EmitSTS(&B, 0, XmmOff(D.Reg), JIT_REG_CPU);
                    }
                    CurRip = D.Rip;
                    Translated++;
                    continue;
                }
                if (op2 == 0xB6 || op2 == 0xB7 || op2 == 0xBE || op2 == 0xBF)
                {
                    int srcSz = (op2 == 0xB6 || op2 == 0xBE) ? 1 : 2;
                    BOOLEAN signExt = (op2 == 0xBE || op2 == 0xBF);
                    if (!JDecodeModRm(&D)) break;
                    if (D.IsMem)
                    {
                        RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                        if (!EmitEa(&B, &D, D.Rip, A_T1, A_T2, A_T3)) break;
                        EmitLoadMem(&B, A_T0, A_T1, srcSz, A_T2, A_T3);
                    }
                    else
                    {
                        EmitLoadGpr(&B, A_T0, D.Rm, srcSz, D.Rex != 0);
                    }
                    if (signExt)
                    {
                        if (srcSz == 1) EmitSEXTB(&B, A_T0, A_T0);
                        else EmitSEXTW(&B, A_T0, A_T0);
                    }
                    EmitStoreGpr(&B, D.Reg, sz, TRUE, A_T0, A_T1, A_T2);
                    CurRip = D.Rip;
                    Translated++;
                    continue;
                }
                break;
            }

            /* --- Direct control flow: JMP rel8/rel32, CALL rel32, RET --- */
            if (op == 0xEB || op == 0xE9)
            {
                if (PartialFl) break;
                LONG64 disp = (op == 0xEB) ? (LONG64)(CHAR)JFetchU8(&D) : (LONG64)(LONG)JFetchU32(&D);
                ULONG64 target = D.Rip + (ULONG64)disp;
                EmitSaveLazyFlags(&B, FlOp, FlSz);
                EmitImm64(&B, A_V0, target, A_T0);
                EmitRET(&B, A_ZERO, A_RA);
                CurRip = D.Rip;
                Translated++;
                BlockEnded = TRUE;
                continue;
            }
            if (op == 0xE8)
            {
                if (PartialFl) break;
                B.HasMemWrite = TRUE;
                LONG64 disp = (LONG64)(LONG)JFetchU32(&D);
                ULONG64 target = D.Rip + (ULONG64)disp;
                RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                EmitImm64(&B, A_T0, D.Rip, A_T2);
                EmitSTQ(&B, A_T0, -8, JIT_REG_RSP);
                EmitLDA(&B, JIT_REG_RSP, -8, JIT_REG_RSP);
                EmitSaveLazyFlags(&B, FlOp, FlSz);
                EmitImm64(&B, A_V0, target, A_T0);
                EmitRET(&B, A_ZERO, A_RA);
                CurRip = D.Rip;
                Translated++;
                BlockEnded = TRUE;
                continue;
            }
            if (op == 0xC3 || op == 0xC2)
            {
                if (PartialFl) break;
                USHORT popBytes = (op == 0xC2) ? JFetchU16(&D) : 0;
                RecordPcMap(PcMapOut, &MapCnt, insnHostOff, insnGuestOff);
                EmitLDQ(&B, A_V0, 0, JIT_REG_RSP);
                LONG adj = 8 + (LONG)popBytes;
                if (adj <= 32767)
                    EmitLDA(&B, JIT_REG_RSP, adj, JIT_REG_RSP);
                else
                {
                    EmitImm64(&B, A_T2, (ULONG64)adj, A_T3);
                    EmitADDQ(&B, JIT_REG_RSP, A_T2, JIT_REG_RSP);
                }
                EmitSaveLazyFlags(&B, FlOp, FlSz);
                EmitRET(&B, A_ZERO, A_RA);
                CurRip = D.Rip;
                Translated++;
                BlockEnded = TRUE;
                continue;
            }

            break;
        }
    done_block:
        ROLLBACK_PARTIAL();
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        return FALSE;
    }
    _SEH2_END;

    if (Translated == 0 || B.Overflow)
        return FALSE;

    if (!BlockEnded)
    {
        EmitSaveLazyFlags(&B, FlOp, FlSz);
        EmitImm64(&B, A_V0, CurRip, A_T0);
        EmitRET(&B, A_ZERO, A_RA);
        if (B.Overflow) return FALSE;
    }

    *OutWords      = B.Count;
    *OutGuestLen   = (ULONG)(CurRip - GuestRip);
    *OutPcMapCount = MapCnt;
    if (OutFlags) *OutFlags = (USHORT)((Translated & 0x7FFFu) | ((HasMemWrite || B.HasMemWrite) ? 0x8000u : 0u));
    return TRUE;
}
