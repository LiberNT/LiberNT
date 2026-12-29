/*
 * PROJECT:     LiberNT Alpha64 Unified x86 DBT Library (sdk/lib/x86jit)
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     DEC Alpha EV6/EV67 32-bit machine-code emitter for Tier 1/2 JIT.
 */

#ifndef _ALPHA64_EMIT_H_
#define _ALPHA64_EMIT_H_

#pragma once

#include <windef.h>

/* Alpha integer registers ($0..$31) */
enum
{
    REG_V0   = 0,
    REG_T0   = 1,  REG_T1  = 2,  REG_T2  = 3,  REG_T3  = 4,
    REG_T4   = 5,  REG_T5  = 6,  REG_T6  = 7,  REG_T7  = 8,
    REG_S0   = 9,  REG_S1  = 10, REG_S2  = 11, REG_S3  = 12,
    REG_S4   = 13, REG_S5  = 14, REG_FP  = 15,
    REG_A0   = 16, REG_A1  = 17, REG_A2  = 18, REG_A3  = 19,
    REG_A4   = 20, REG_A5  = 21,
    REG_T8   = 22, REG_T9  = 23, REG_T10 = 24, REG_T11 = 25,
    REG_RA   = 26, REG_PV  = 27, REG_AT  = 28, REG_GP  = 29,
    REG_SP   = 30, REG_ZERO = 31
};

typedef struct _ALPHA_EMIT
{
    ULONG *Code;
    ULONG  Count;
    ULONG  Capacity;
    BOOLEAN Overflow;
} ALPHA_EMIT;

static __inline VOID EmitRaw(ALPHA_EMIT *E, ULONG Word)
{
    if (E->Count < E->Capacity)
        E->Code[E->Count++] = Word;
    else
        E->Overflow = TRUE;
}

/* Format encoders */
static __inline ULONG EncMem(ULONG Op, ULONG Ra, ULONG Rb, SHORT Disp)
{
    return (Op << 26) | ((Ra & 31) << 21) | ((Rb & 31) << 16) | ((ULONG)(USHORT)Disp);
}

static __inline ULONG EncOpReg(ULONG Op, ULONG Ra, ULONG Rb, ULONG Func, ULONG Rc)
{
    return (Op << 26) | ((Ra & 31) << 21) | ((Rb & 31) << 16) | ((Func & 0x7F) << 5) | (Rc & 31);
}

static __inline ULONG EncOpLit(ULONG Op, ULONG Ra, UCHAR Lit8, ULONG Func, ULONG Rc)
{
    return (Op << 26) | ((Ra & 31) << 21) | ((ULONG)Lit8 << 13) | (1U << 12) | ((Func & 0x7F) << 5) | (Rc & 31);
}

static __inline ULONG EncBr(ULONG Op, ULONG Ra, LONG Disp21)
{
    return (Op << 26) | ((Ra & 31) << 21) | ((ULONG)Disp21 & 0x1FFFFFU);
}

/* Memory instructions (EV56+ BWX + standard) */
static __inline VOID EmitLDA (ALPHA_EMIT *E, ULONG Ra, SHORT D, ULONG Rb) { EmitRaw(E, EncMem(0x08, Ra, Rb, D)); }
static __inline VOID EmitLDAH(ALPHA_EMIT *E, ULONG Ra, SHORT D, ULONG Rb) { EmitRaw(E, EncMem(0x09, Ra, Rb, D)); }
static __inline VOID EmitLDBU(ALPHA_EMIT *E, ULONG Ra, SHORT D, ULONG Rb) { EmitRaw(E, EncMem(0x0A, Ra, Rb, D)); }
static __inline VOID EmitLDWU(ALPHA_EMIT *E, ULONG Ra, SHORT D, ULONG Rb) { EmitRaw(E, EncMem(0x0C, Ra, Rb, D)); }
static __inline VOID EmitSTW (ALPHA_EMIT *E, ULONG Ra, SHORT D, ULONG Rb) { EmitRaw(E, EncMem(0x0D, Ra, Rb, D)); }
static __inline VOID EmitSTB (ALPHA_EMIT *E, ULONG Ra, SHORT D, ULONG Rb) { EmitRaw(E, EncMem(0x0E, Ra, Rb, D)); }
static __inline VOID EmitLDL (ALPHA_EMIT *E, ULONG Ra, SHORT D, ULONG Rb) { EmitRaw(E, EncMem(0x28, Ra, Rb, D)); }
static __inline VOID EmitLDQ (ALPHA_EMIT *E, ULONG Ra, SHORT D, ULONG Rb) { EmitRaw(E, EncMem(0x29, Ra, Rb, D)); }
static __inline VOID EmitLDL_L(ALPHA_EMIT *E, ULONG Ra, SHORT D, ULONG Rb){ EmitRaw(E, EncMem(0x2A, Ra, Rb, D)); }
static __inline VOID EmitLDQ_L(ALPHA_EMIT *E, ULONG Ra, SHORT D, ULONG Rb){ EmitRaw(E, EncMem(0x2B, Ra, Rb, D)); }
static __inline VOID EmitSTL (ALPHA_EMIT *E, ULONG Ra, SHORT D, ULONG Rb) { EmitRaw(E, EncMem(0x2C, Ra, Rb, D)); }
static __inline VOID EmitSTQ (ALPHA_EMIT *E, ULONG Ra, SHORT D, ULONG Rb) { EmitRaw(E, EncMem(0x2D, Ra, Rb, D)); }
static __inline VOID EmitSTL_C(ALPHA_EMIT *E, ULONG Ra, SHORT D, ULONG Rb){ EmitRaw(E, EncMem(0x2E, Ra, Rb, D)); }
static __inline VOID EmitSTQ_C(ALPHA_EMIT *E, ULONG Ra, SHORT D, ULONG Rb){ EmitRaw(E, EncMem(0x2F, Ra, Rb, D)); }
static __inline VOID EmitLDS (ALPHA_EMIT *E, ULONG Fa, SHORT D, ULONG Rb) { EmitRaw(E, EncMem(0x22, Fa, Rb, D)); }
static __inline VOID EmitLDT (ALPHA_EMIT *E, ULONG Fa, SHORT D, ULONG Rb) { EmitRaw(E, EncMem(0x23, Fa, Rb, D)); }
static __inline VOID EmitSTS (ALPHA_EMIT *E, ULONG Fa, SHORT D, ULONG Rb) { EmitRaw(E, EncMem(0x26, Fa, Rb, D)); }
static __inline VOID EmitSTT (ALPHA_EMIT *E, ULONG Fa, SHORT D, ULONG Rb) { EmitRaw(E, EncMem(0x27, Fa, Rb, D)); }

/* Arithmetic (0x10) */
static __inline VOID EmitADDL   (ALPHA_EMIT *E, ULONG Ra, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x10, Ra, Rb, 0x00, Rc)); }
static __inline VOID EmitADDQ   (ALPHA_EMIT *E, ULONG Ra, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x10, Ra, Rb, 0x20, Rc)); }
static __inline VOID EmitADDQ_I (ALPHA_EMIT *E, ULONG Ra, UCHAR Imm, ULONG Rc){ EmitRaw(E, EncOpLit(0x10, Ra, Imm, 0x20, Rc)); }
static __inline VOID EmitSUBQ   (ALPHA_EMIT *E, ULONG Ra, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x10, Ra, Rb, 0x29, Rc)); }
static __inline VOID EmitSUBQ_I (ALPHA_EMIT *E, ULONG Ra, UCHAR Imm, ULONG Rc){ EmitRaw(E, EncOpLit(0x10, Ra, Imm, 0x29, Rc)); }
static __inline VOID EmitCMPEQ  (ALPHA_EMIT *E, ULONG Ra, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x10, Ra, Rb, 0x2D, Rc)); }
static __inline VOID EmitCMPEQ_I(ALPHA_EMIT *E, ULONG Ra, UCHAR Imm, ULONG Rc){ EmitRaw(E, EncOpLit(0x10, Ra, Imm, 0x2D, Rc)); }
static __inline VOID EmitCMPLT  (ALPHA_EMIT *E, ULONG Ra, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x10, Ra, Rb, 0x4D, Rc)); }
static __inline VOID EmitCMPLE  (ALPHA_EMIT *E, ULONG Ra, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x10, Ra, Rb, 0x6D, Rc)); }
static __inline VOID EmitCMPULT (ALPHA_EMIT *E, ULONG Ra, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x10, Ra, Rb, 0x1D, Rc)); }
static __inline VOID EmitCMPULE (ALPHA_EMIT *E, ULONG Ra, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x10, Ra, Rb, 0x3D, Rc)); }
static __inline VOID EmitCMPBGE (ALPHA_EMIT *E, ULONG Ra, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x10, Ra, Rb, 0x0F, Rc)); }

/* Logical (0x11) */
static __inline VOID EmitAND    (ALPHA_EMIT *E, ULONG Ra, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x11, Ra, Rb, 0x00, Rc)); }
static __inline VOID EmitAND_I  (ALPHA_EMIT *E, ULONG Ra, UCHAR Imm, ULONG Rc){ EmitRaw(E, EncOpLit(0x11, Ra, Imm, 0x00, Rc)); }
static __inline VOID EmitBIC    (ALPHA_EMIT *E, ULONG Ra, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x11, Ra, Rb, 0x08, Rc)); }
static __inline VOID EmitBIC_I  (ALPHA_EMIT *E, ULONG Ra, UCHAR Imm, ULONG Rc){ EmitRaw(E, EncOpLit(0x11, Ra, Imm, 0x08, Rc)); }
static __inline VOID EmitBIS    (ALPHA_EMIT *E, ULONG Ra, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x11, Ra, Rb, 0x20, Rc)); }
static __inline VOID EmitBIS_I  (ALPHA_EMIT *E, ULONG Ra, UCHAR Imm, ULONG Rc){ EmitRaw(E, EncOpLit(0x11, Ra, Imm, 0x20, Rc)); }
static __inline VOID EmitORNOT  (ALPHA_EMIT *E, ULONG Ra, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x11, Ra, Rb, 0x28, Rc)); }
static __inline VOID EmitXOR    (ALPHA_EMIT *E, ULONG Ra, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x11, Ra, Rb, 0x40, Rc)); }
static __inline VOID EmitXOR_I  (ALPHA_EMIT *E, ULONG Ra, UCHAR Imm, ULONG Rc){ EmitRaw(E, EncOpLit(0x11, Ra, Imm, 0x40, Rc)); }
static __inline VOID EmitMOV    (ALPHA_EMIT *E, ULONG Src, ULONG Dst)         { EmitBIS(E, REG_ZERO, Src, Dst); }
static __inline VOID EmitCMOVEQ (ALPHA_EMIT *E, ULONG Cond, ULONG Val, ULONG Dst) { EmitRaw(E, EncOpReg(0x11, Cond, Val, 0x24, Dst)); }
static __inline VOID EmitCMOVNE (ALPHA_EMIT *E, ULONG Cond, ULONG Val, ULONG Dst) { EmitRaw(E, EncOpReg(0x11, Cond, Val, 0x26, Dst)); }
static __inline VOID EmitCMOVLT (ALPHA_EMIT *E, ULONG Cond, ULONG Val, ULONG Dst) { EmitRaw(E, EncOpReg(0x11, Cond, Val, 0x44, Dst)); }
static __inline VOID EmitCMOVGE (ALPHA_EMIT *E, ULONG Cond, ULONG Val, ULONG Dst) { EmitRaw(E, EncOpReg(0x11, Cond, Val, 0x46, Dst)); }
static __inline VOID EmitCMOVLBC(ALPHA_EMIT *E, ULONG Cond, ULONG Val, ULONG Dst) { EmitRaw(E, EncOpReg(0x11, Cond, Val, 0x14, Dst)); }
static __inline VOID EmitCMOVLBS(ALPHA_EMIT *E, ULONG Cond, ULONG Val, ULONG Dst) { EmitRaw(E, EncOpReg(0x11, Cond, Val, 0x16, Dst)); }

/* Shifts & Byte Zap (0x12) */
static __inline VOID EmitSLL    (ALPHA_EMIT *E, ULONG Ra, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x12, Ra, Rb, 0x39, Rc)); }
static __inline VOID EmitSLL_I  (ALPHA_EMIT *E, ULONG Ra, UCHAR Sh, ULONG Rc) { EmitRaw(E, EncOpLit(0x12, Ra, Sh, 0x39, Rc)); }
static __inline VOID EmitSRL    (ALPHA_EMIT *E, ULONG Ra, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x12, Ra, Rb, 0x34, Rc)); }
static __inline VOID EmitSRL_I  (ALPHA_EMIT *E, ULONG Ra, UCHAR Sh, ULONG Rc) { EmitRaw(E, EncOpLit(0x12, Ra, Sh, 0x34, Rc)); }
static __inline VOID EmitSRA    (ALPHA_EMIT *E, ULONG Ra, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x12, Ra, Rb, 0x3C, Rc)); }
static __inline VOID EmitSRA_I  (ALPHA_EMIT *E, ULONG Ra, UCHAR Sh, ULONG Rc) { EmitRaw(E, EncOpLit(0x12, Ra, Sh, 0x3C, Rc)); }
static __inline VOID EmitZAP_I  (ALPHA_EMIT *E, ULONG Ra, UCHAR Mask, ULONG Rc){ EmitRaw(E, EncOpLit(0x12, Ra, Mask, 0x30, Rc)); }
static __inline VOID EmitZAPNOT (ALPHA_EMIT *E, ULONG Ra, ULONG Rb, ULONG Rc)  { EmitRaw(E, EncOpReg(0x12, Ra, Rb,   0x31, Rc)); }
static __inline VOID EmitZAPNOT_I(ALPHA_EMIT *E, ULONG Ra, UCHAR Mask, ULONG Rc){ EmitRaw(E, EncOpLit(0x12, Ra, Mask, 0x31, Rc)); }
static __inline VOID EmitEXTWL_I(ALPHA_EMIT *E, ULONG Ra, UCHAR Pos, ULONG Rc) { EmitRaw(E, EncOpLit(0x12, Ra, Pos, 0x16, Rc)); }
static __inline VOID EmitINSWL_I(ALPHA_EMIT *E, ULONG Ra, UCHAR Pos, ULONG Rc) { EmitRaw(E, EncOpLit(0x12, Ra, Pos, 0x1B, Rc)); }
static __inline VOID EmitINSLL_I(ALPHA_EMIT *E, ULONG Ra, UCHAR Pos, ULONG Rc) { EmitRaw(E, EncOpLit(0x12, Ra, Pos, 0x2B, Rc)); }

/* Multiply (0x13) */
static __inline VOID EmitMULQ   (ALPHA_EMIT *E, ULONG Ra, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x13, Ra, Rb, 0x20, Rc)); }

/* Misc (0x18): MB (Memory Barrier) & RPCC (Read Process Cycle Counter) */
static __inline VOID EmitMB     (ALPHA_EMIT *E)          { EmitRaw(E, (0x18U << 26) | 0x4000U); }
static __inline VOID EmitRPCC   (ALPHA_EMIT *E, ULONG Ra) { EmitRaw(E, (0x18U << 26) | ((Ra & 31U) << 21) | 0xC000U); }

/* BWX Sign-Extend & EV67 CIX (opcode 0x1C, Ra=31) */
static __inline VOID EmitSEXTB  (ALPHA_EMIT *E, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x1C, REG_ZERO, Rb, 0x00, Rc)); }
static __inline VOID EmitSEXTW  (ALPHA_EMIT *E, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x1C, REG_ZERO, Rb, 0x01, Rc)); }
static __inline VOID EmitCTPOP  (ALPHA_EMIT *E, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x1C, REG_ZERO, Rb, 0x30, Rc)); }
static __inline VOID EmitCTLZ   (ALPHA_EMIT *E, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x1C, REG_ZERO, Rb, 0x32, Rc)); }
static __inline VOID EmitCTTZ   (ALPHA_EMIT *E, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x1C, REG_ZERO, Rb, 0x33, Rc)); }

/* EV67 MVI (Motion Video Instructions, opcode 0x1C) */
static __inline VOID EmitPERR   (ALPHA_EMIT *E, ULONG Ra, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x1C, Ra, Rb, 0x31, Rc)); }
static __inline VOID EmitUNPKBW (ALPHA_EMIT *E, ULONG Rb, ULONG Rc)           { EmitRaw(E, EncOpReg(0x1C, REG_ZERO, Rb, 0x34, Rc)); }
static __inline VOID EmitUNPKBL (ALPHA_EMIT *E, ULONG Rb, ULONG Rc)           { EmitRaw(E, EncOpReg(0x1C, REG_ZERO, Rb, 0x35, Rc)); }
static __inline VOID EmitPKWB   (ALPHA_EMIT *E, ULONG Rb, ULONG Rc)           { EmitRaw(E, EncOpReg(0x1C, REG_ZERO, Rb, 0x36, Rc)); }
static __inline VOID EmitPKLB   (ALPHA_EMIT *E, ULONG Rb, ULONG Rc)           { EmitRaw(E, EncOpReg(0x1C, REG_ZERO, Rb, 0x37, Rc)); }
static __inline VOID EmitMINSB8 (ALPHA_EMIT *E, ULONG Ra, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x1C, Ra, Rb, 0x38, Rc)); }
static __inline VOID EmitMINSW4 (ALPHA_EMIT *E, ULONG Ra, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x1C, Ra, Rb, 0x39, Rc)); }
static __inline VOID EmitMINUB8 (ALPHA_EMIT *E, ULONG Ra, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x1C, Ra, Rb, 0x3A, Rc)); }
static __inline VOID EmitMINUW4 (ALPHA_EMIT *E, ULONG Ra, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x1C, Ra, Rb, 0x3B, Rc)); }
static __inline VOID EmitMAXUB8 (ALPHA_EMIT *E, ULONG Ra, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x1C, Ra, Rb, 0x3C, Rc)); }
static __inline VOID EmitMAXUW4 (ALPHA_EMIT *E, ULONG Ra, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x1C, Ra, Rb, 0x3D, Rc)); }
static __inline VOID EmitMAXSB8 (ALPHA_EMIT *E, ULONG Ra, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x1C, Ra, Rb, 0x3E, Rc)); }
static __inline VOID EmitMAXSW4 (ALPHA_EMIT *E, ULONG Ra, ULONG Rb, ULONG Rc) { EmitRaw(E, EncOpReg(0x1C, Ra, Rb, 0x3F, Rc)); }

/* EV6/EV67 FIX (FP/Int transfer & HW IEEE square root, opcodes 0x14 / 0x1C) */
static __inline ULONG EncFp(ULONG Op, ULONG Fa, ULONG Fb, ULONG Funct11, ULONG Fc)
{
    return ((Op & 0x3FU) << 26) | ((Fa & 31U) << 21) | ((Fb & 31U) << 16) |
           ((Funct11 & 0x7FFU) << 5) | (Fc & 31U);
}
static __inline VOID EmitITOFS  (ALPHA_EMIT *E, ULONG Ra, ULONG Fc) { EmitRaw(E, EncFp(0x14, Ra, 31, 0x004, Fc)); }
static __inline VOID EmitITOFT  (ALPHA_EMIT *E, ULONG Ra, ULONG Fc) { EmitRaw(E, EncFp(0x14, Ra, 31, 0x024, Fc)); }
static __inline VOID EmitFTOIS  (ALPHA_EMIT *E, ULONG Fa, ULONG Rc) { EmitRaw(E, EncFp(0x1C, Fa, 31, 0x078, Rc)); }
static __inline VOID EmitFTOIT  (ALPHA_EMIT *E, ULONG Fa, ULONG Rc) { EmitRaw(E, EncFp(0x1C, Fa, 31, 0x070, Rc)); }
static __inline VOID EmitSQRTS  (ALPHA_EMIT *E, ULONG Fb, ULONG Fc) { EmitRaw(E, EncFp(0x14, 31, Fb, 0x08B, Fc)); }
static __inline VOID EmitSQRTT  (ALPHA_EMIT *E, ULONG Fb, ULONG Fc) { EmitRaw(E, EncFp(0x14, 31, Fb, 0x0AB, Fc)); }
/* IEEE FP Operate (opcode 0x16, round-to-nearest normal) & CPYS (0x17) */
static __inline VOID EmitADDS   (ALPHA_EMIT *E, ULONG Fa, ULONG Fb, ULONG Fc) { EmitRaw(E, EncFp(0x16, Fa, Fb, 0x080, Fc)); }
static __inline VOID EmitSUBS   (ALPHA_EMIT *E, ULONG Fa, ULONG Fb, ULONG Fc) { EmitRaw(E, EncFp(0x16, Fa, Fb, 0x081, Fc)); }
static __inline VOID EmitMULS   (ALPHA_EMIT *E, ULONG Fa, ULONG Fb, ULONG Fc) { EmitRaw(E, EncFp(0x16, Fa, Fb, 0x082, Fc)); }
static __inline VOID EmitDIVS   (ALPHA_EMIT *E, ULONG Fa, ULONG Fb, ULONG Fc) { EmitRaw(E, EncFp(0x16, Fa, Fb, 0x083, Fc)); }
static __inline VOID EmitADDT   (ALPHA_EMIT *E, ULONG Fa, ULONG Fb, ULONG Fc) { EmitRaw(E, EncFp(0x16, Fa, Fb, 0x0A0, Fc)); }
static __inline VOID EmitSUBT   (ALPHA_EMIT *E, ULONG Fa, ULONG Fb, ULONG Fc) { EmitRaw(E, EncFp(0x16, Fa, Fb, 0x0A1, Fc)); }
static __inline VOID EmitMULT   (ALPHA_EMIT *E, ULONG Fa, ULONG Fb, ULONG Fc) { EmitRaw(E, EncFp(0x16, Fa, Fb, 0x0A2, Fc)); }
static __inline VOID EmitDIVT   (ALPHA_EMIT *E, ULONG Fa, ULONG Fb, ULONG Fc) { EmitRaw(E, EncFp(0x16, Fa, Fb, 0x0A3, Fc)); }
static __inline VOID EmitFMOV   (ALPHA_EMIT *E, ULONG Fa, ULONG Fc)           { EmitRaw(E, EncFp(0x17, Fa, Fa, 0x020, Fc)); }

/* Load unsigned 32-bit constant into Dst (zero-extended, <= 4 Alpha insns) */
static __inline VOID EmitMovImm32(ALPHA_EMIT *E, ULONG Dst, ULONG Imm)
{
    SHORT lo = (SHORT)(Imm & 0xFFFFU);
    SHORT hi = (SHORT)((Imm >> 16) + ((lo < 0) ? 1 : 0));
    EmitLDA(E, Dst, lo, REG_ZERO);
    if (hi != 0)
        EmitLDAH(E, Dst, hi, Dst);
    EmitZAPNOT_I(E, Dst, 0x0F, Dst);
}

/* Branches & Jumps */
static __inline VOID EmitBR  (ALPHA_EMIT *E, ULONG Ra, LONG Disp21) { EmitRaw(E, EncBr(0x30, Ra, Disp21)); }
static __inline VOID EmitBEQ (ALPHA_EMIT *E, ULONG Ra, LONG Disp21) { EmitRaw(E, EncBr(0x39, Ra, Disp21)); }
static __inline VOID EmitBNE (ALPHA_EMIT *E, ULONG Ra, LONG Disp21) { EmitRaw(E, EncBr(0x3D, Ra, Disp21)); }
static __inline VOID EmitBLT (ALPHA_EMIT *E, ULONG Ra, LONG Disp21) { EmitRaw(E, EncBr(0x3A, Ra, Disp21)); }
static __inline VOID EmitBGE (ALPHA_EMIT *E, ULONG Ra, LONG Disp21) { EmitRaw(E, EncBr(0x3E, Ra, Disp21)); }
static __inline VOID EmitBLBC(ALPHA_EMIT *E, ULONG Ra, LONG Disp21) { EmitRaw(E, EncBr(0x38, Ra, Disp21)); }
static __inline VOID EmitBLBS(ALPHA_EMIT *E, ULONG Ra, LONG Disp21) { EmitRaw(E, EncBr(0x3C, Ra, Disp21)); }
static __inline VOID EmitJMP (ALPHA_EMIT *E, ULONG Ra, ULONG Rb)    { EmitRaw(E, (0x1AU << 26) | ((Ra & 31) << 21) | ((Rb & 31) << 16)); }
static __inline VOID EmitRET (ALPHA_EMIT *E, ULONG Ra, ULONG Rb)    { EmitRaw(E, (0x1AU << 26) | ((Ra & 31) << 21) | ((Rb & 31) << 16) | (2U << 14)); }

/* Load unsigned 16-bit constant into Dst (zero-extended) */
static __inline VOID EmitMovImm16(ALPHA_EMIT *E, ULONG Dst, USHORT Imm)
{
    if (Imm <= 0x7FFF)
    {
        EmitLDA(E, Dst, (SHORT)Imm, REG_ZERO);
    }
    else
    {
        EmitLDA(E, Dst, (SHORT)Imm, REG_ZERO);
        EmitZAPNOT_I(E, Dst, 0x03, Dst);
    }
}

/* Host memory & instruction barriers (callable from C) */
static __inline VOID AlphaMemoryBarrier(VOID)
{
#if defined(__alpha__)
    __asm__ __volatile__("mb" ::: "memory");
#endif
}

static __inline VOID AlphaImb(VOID)
{
#if defined(__alpha__)
    __asm__ __volatile__("call_pal 0x86" ::: "memory");
#endif
}

#endif /* _ALPHA64_EMIT_H_ */
