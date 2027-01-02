/*
 * PROJECT:     LiberNT AMD64 emulation host (Alpha64 EV67 JIT)
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Alpha64 EV67 32-bit instruction encoder & macro-emit helpers
 */

#pragma once

#include <windef.h>

/* Alpha64 integer registers */
enum
{
    A_V0  = 0,
    A_T0  = 1,  A_T1  = 2,  A_T2  = 3,  A_T3  = 4,
    A_T4  = 5,  A_T5  = 6,  A_T6  = 7,  A_T7  = 8,
    A_S0  = 9,  A_S1  = 10, A_S2  = 11, A_S3  = 12,
    A_S4  = 13, A_S5  = 14, A_FP  = 15, /* S6 / FP */
    A_A0  = 16, A_A1  = 17, A_A2  = 18, A_A3  = 19,
    A_A4  = 20, A_A5  = 21,
    A_T8  = 22, A_T9  = 23, A_T10 = 24, A_T11 = 25,
    A_RA  = 26, A_T12 = 27, A_AT  = 28, A_GP  = 29,
    A_SP  = 30, A_ZERO = 31
};

/* Pinned JIT execution registers */
#define JIT_REG_CPU   A_S0  /* EMU_CPU *Cpu */
#define JIT_REG_L1    A_S1  /* EMU_JIT_L1_ENTRY *L1 */
#define JIT_REG_RSP   A_S3  /* Guest RSP (offset 32) */
#define JIT_REG_RAX   A_S4  /* Guest RAX (offset 0)  */
#define JIT_REG_RCX   A_S5  /* Guest RCX (offset 8)  */
#define JIT_REG_RDX   A_FP  /* Guest RDX (offset 16) */

typedef struct _EV67_BUF
{
    ULONG *Code;
    ULONG Count;
    ULONG Capacity;
    BOOLEAN Overflow;
    BOOLEAN HasMemWrite;
} EV67_BUF;

static __inline VOID Ev67Emit(EV67_BUF *B, ULONG Insn)
{
    if (B->Count < B->Capacity)
        B->Code[B->Count++] = Insn;
    else
        B->Overflow = TRUE;
}

/* Format encoders */
static __inline ULONG Ev67Mem(ULONG Op, int Ra, int Rb, LONG Disp16)
{
    return (Op << 26) | ((ULONG)(Ra & 31) << 21) | ((ULONG)(Rb & 31) << 16) | ((ULONG)Disp16 & 0xFFFFu);
}

static __inline ULONG Ev67Br(ULONG Op, int Ra, LONG Disp21)
{
    return (Op << 26) | ((ULONG)(Ra & 31) << 21) | ((ULONG)Disp21 & 0x1FFFFFu);
}

static __inline ULONG Ev67Opr(ULONG Op, int Ra, int Rb, ULONG Func, int Rc)
{
    return (Op << 26) | ((ULONG)(Ra & 31) << 21) | ((ULONG)(Rb & 31) << 16) |
           ((Func & 0x7Fu) << 5) | (ULONG)(Rc & 31);
}

static __inline ULONG Ev67OprLit(ULONG Op, int Ra, ULONG Lit8, ULONG Func, int Rc)
{
    return (Op << 26) | ((ULONG)(Ra & 31) << 21) | ((Lit8 & 0xFFu) << 13) |
           (1u << 12) | ((Func & 0x7Fu) << 5) | (ULONG)(Rc & 31);
}

/* Memory instructions */
static __inline VOID EmitLDA(EV67_BUF *B, int Ra, LONG Disp, int Rb)   { Ev67Emit(B, Ev67Mem(0x08, Ra, Rb, Disp)); }
static __inline VOID EmitLDAH(EV67_BUF *B, int Ra, LONG Disp, int Rb)  { Ev67Emit(B, Ev67Mem(0x09, Ra, Rb, Disp)); }
static __inline VOID EmitLDBU(EV67_BUF *B, int Ra, LONG Disp, int Rb)  { Ev67Emit(B, Ev67Mem(0x0A, Ra, Rb, Disp)); }
static __inline VOID EmitLDQU(EV67_BUF *B, int Ra, LONG Disp, int Rb)  { Ev67Emit(B, Ev67Mem(0x0B, Ra, Rb, Disp)); }
static __inline VOID EmitLDWU(EV67_BUF *B, int Ra, LONG Disp, int Rb)  { Ev67Emit(B, Ev67Mem(0x0C, Ra, Rb, Disp)); }
static __inline VOID EmitSTW(EV67_BUF *B, int Ra, LONG Disp, int Rb)   { Ev67Emit(B, Ev67Mem(0x0D, Ra, Rb, Disp)); }
static __inline VOID EmitSTB(EV67_BUF *B, int Ra, LONG Disp, int Rb)   { Ev67Emit(B, Ev67Mem(0x0E, Ra, Rb, Disp)); }
static __inline VOID EmitSTQU(EV67_BUF *B, int Ra, LONG Disp, int Rb)  { Ev67Emit(B, Ev67Mem(0x0F, Ra, Rb, Disp)); }
static __inline VOID EmitLDL(EV67_BUF *B, int Ra, LONG Disp, int Rb)   { Ev67Emit(B, Ev67Mem(0x28, Ra, Rb, Disp)); }
static __inline VOID EmitLDQ(EV67_BUF *B, int Ra, LONG Disp, int Rb)   { Ev67Emit(B, Ev67Mem(0x29, Ra, Rb, Disp)); }
static __inline VOID EmitLDLL(EV67_BUF *B, int Ra, LONG Disp, int Rb)  { Ev67Emit(B, Ev67Mem(0x2A, Ra, Rb, Disp)); }
static __inline VOID EmitLDQL(EV67_BUF *B, int Ra, LONG Disp, int Rb)  { Ev67Emit(B, Ev67Mem(0x2B, Ra, Rb, Disp)); }
static __inline VOID EmitSTL(EV67_BUF *B, int Ra, LONG Disp, int Rb)   { Ev67Emit(B, Ev67Mem(0x2C, Ra, Rb, Disp)); }
static __inline VOID EmitSTQ(EV67_BUF *B, int Ra, LONG Disp, int Rb)   { Ev67Emit(B, Ev67Mem(0x2D, Ra, Rb, Disp)); }
static __inline VOID EmitSTLC(EV67_BUF *B, int Ra, LONG Disp, int Rb)  { Ev67Emit(B, Ev67Mem(0x2E, Ra, Rb, Disp)); }
static __inline VOID EmitSTQC(EV67_BUF *B, int Ra, LONG Disp, int Rb)  { Ev67Emit(B, Ev67Mem(0x2F, Ra, Rb, Disp)); }

/* IEEE floating-point memory & trap-free /su arithmetic (opcode 0x16, NO /i inexact trap!) */
static __inline ULONG Ev67Fp(ULONG Func11, int Fa, int Fb, int Fc)
{
    return (0x16u << 26) | ((ULONG)(Fa & 31) << 21) | ((ULONG)(Fb & 31) << 16) |
           ((Func11 & 0x7FFu) << 5) | (ULONG)(Fc & 31);
}
static __inline VOID EmitLDS(EV67_BUF *B, int Fa, LONG Disp, int Rb)   { Ev67Emit(B, Ev67Mem(0x22, Fa, Rb, Disp)); }
static __inline VOID EmitLDT(EV67_BUF *B, int Fa, LONG Disp, int Rb)   { Ev67Emit(B, Ev67Mem(0x23, Fa, Rb, Disp)); }
static __inline VOID EmitSTS(EV67_BUF *B, int Fa, LONG Disp, int Rb)   { Ev67Emit(B, Ev67Mem(0x26, Fa, Rb, Disp)); }
static __inline VOID EmitSTT(EV67_BUF *B, int Fa, LONG Disp, int Rb)   { Ev67Emit(B, Ev67Mem(0x27, Fa, Rb, Disp)); }
static __inline VOID EmitADDS(EV67_BUF *B, int Fa, int Fb, int Fc)     { Ev67Emit(B, Ev67Fp(0x580, Fa, Fb, Fc)); }
static __inline VOID EmitSUBS(EV67_BUF *B, int Fa, int Fb, int Fc)     { Ev67Emit(B, Ev67Fp(0x581, Fa, Fb, Fc)); }
static __inline VOID EmitMULS(EV67_BUF *B, int Fa, int Fb, int Fc)     { Ev67Emit(B, Ev67Fp(0x582, Fa, Fb, Fc)); }
static __inline VOID EmitDIVS(EV67_BUF *B, int Fa, int Fb, int Fc)     { Ev67Emit(B, Ev67Fp(0x583, Fa, Fb, Fc)); }
static __inline VOID EmitADDT(EV67_BUF *B, int Fa, int Fb, int Fc)     { Ev67Emit(B, Ev67Fp(0x5A0, Fa, Fb, Fc)); }
static __inline VOID EmitSUBT(EV67_BUF *B, int Fa, int Fb, int Fc)     { Ev67Emit(B, Ev67Fp(0x5A1, Fa, Fb, Fc)); }
static __inline VOID EmitMULT(EV67_BUF *B, int Fa, int Fb, int Fc)     { Ev67Emit(B, Ev67Fp(0x5A2, Fa, Fb, Fc)); }
static __inline VOID EmitDIVT(EV67_BUF *B, int Fa, int Fb, int Fc)     { Ev67Emit(B, Ev67Fp(0x5A3, Fa, Fb, Fc)); }
static __inline VOID EmitCVTST(EV67_BUF *B, int Fb, int Fc)            { Ev67Emit(B, Ev67Fp(0x6AC, 31, Fb, Fc)); }
static __inline VOID EmitCVTTS(EV67_BUF *B, int Fb, int Fc)            { Ev67Emit(B, Ev67Fp(0x5AC, 31, Fb, Fc)); }
static __inline VOID EmitCVTQS(EV67_BUF *B, int Fb, int Fc)            { Ev67Emit(B, Ev67Fp(0x0BC, 31, Fb, Fc)); }
static __inline VOID EmitCVTQT(EV67_BUF *B, int Fb, int Fc)            { Ev67Emit(B, Ev67Fp(0x0BE, 31, Fb, Fc)); }
static __inline VOID EmitCVTTQ(EV67_BUF *B, int Fb, int Fc)            { Ev67Emit(B, Ev67Fp(0x52F, 31, Fb, Fc)); }
static __inline VOID EmitCMPTUN(EV67_BUF *B, int Fa, int Fb, int Fc)   { Ev67Emit(B, Ev67Fp(0x5A4, Fa, Fb, Fc)); }
static __inline VOID EmitCMPTEQ(EV67_BUF *B, int Fa, int Fb, int Fc)   { Ev67Emit(B, Ev67Fp(0x5A5, Fa, Fb, Fc)); }
static __inline VOID EmitCMPTLT(EV67_BUF *B, int Fa, int Fb, int Fc)   { Ev67Emit(B, Ev67Fp(0x5A6, Fa, Fb, Fc)); }

/* Control & barrier instructions */
static __inline VOID EmitMB(EV67_BUF *B)                               { Ev67Emit(B, (0x18u << 26) | 0x4000u); }
static __inline VOID EmitJMP(EV67_BUF *B, int Ra, int Rb)              { Ev67Emit(B, (0x1Au << 26) | ((ULONG)Ra << 21) | ((ULONG)Rb << 16)); }
static __inline VOID EmitJSR(EV67_BUF *B, int Ra, int Rb)              { Ev67Emit(B, (0x1Au << 26) | ((ULONG)Ra << 21) | ((ULONG)Rb << 16) | (1u << 14)); }
static __inline VOID EmitRET(EV67_BUF *B, int Ra, int Rb)              { Ev67Emit(B, (0x1Au << 26) | ((ULONG)Ra << 21) | ((ULONG)Rb << 16) | (2u << 14) | 1u); }

/* Branch instructions */
static __inline VOID EmitBR(EV67_BUF *B, int Ra, LONG Disp21)          { Ev67Emit(B, Ev67Br(0x30, Ra, Disp21)); }
static __inline VOID EmitBEQ(EV67_BUF *B, int Ra, LONG Disp21)         { Ev67Emit(B, Ev67Br(0x39, Ra, Disp21)); }
static __inline VOID EmitBLT(EV67_BUF *B, int Ra, LONG Disp21)         { Ev67Emit(B, Ev67Br(0x3A, Ra, Disp21)); }
static __inline VOID EmitBLE(EV67_BUF *B, int Ra, LONG Disp21)         { Ev67Emit(B, Ev67Br(0x3B, Ra, Disp21)); }
static __inline VOID EmitBNE(EV67_BUF *B, int Ra, LONG Disp21)         { Ev67Emit(B, Ev67Br(0x3D, Ra, Disp21)); }
static __inline VOID EmitBGE(EV67_BUF *B, int Ra, LONG Disp21)         { Ev67Emit(B, Ev67Br(0x3E, Ra, Disp21)); }
static __inline VOID EmitBGT(EV67_BUF *B, int Ra, LONG Disp21)         { Ev67Emit(B, Ev67Br(0x3F, Ra, Disp21)); }

/* Integer arithmetic (0x10) */
static __inline VOID EmitADDL(EV67_BUF *B, int Ra, int Rb, int Rc)     { Ev67Emit(B, Ev67Opr(0x10, Ra, Rb, 0x00, Rc)); }
static __inline VOID EmitSUBL(EV67_BUF *B, int Ra, int Rb, int Rc)     { Ev67Emit(B, Ev67Opr(0x10, Ra, Rb, 0x09, Rc)); }
static __inline VOID EmitADDQ(EV67_BUF *B, int Ra, int Rb, int Rc)     { Ev67Emit(B, Ev67Opr(0x10, Ra, Rb, 0x20, Rc)); }
static __inline VOID EmitADDQi(EV67_BUF *B, int Ra, ULONG Lit, int Rc) { Ev67Emit(B, Ev67OprLit(0x10, Ra, Lit, 0x20, Rc)); }
static __inline VOID EmitSUBQ(EV67_BUF *B, int Ra, int Rb, int Rc)     { Ev67Emit(B, Ev67Opr(0x10, Ra, Rb, 0x29, Rc)); }
static __inline VOID EmitSUBQi(EV67_BUF *B, int Ra, ULONG Lit, int Rc) { Ev67Emit(B, Ev67OprLit(0x10, Ra, Lit, 0x29, Rc)); }
static __inline VOID EmitS4ADDQ(EV67_BUF *B, int Ra, int Rb, int Rc)   { Ev67Emit(B, Ev67Opr(0x10, Ra, Rb, 0x22, Rc)); }
static __inline VOID EmitS8ADDQ(EV67_BUF *B, int Ra, int Rb, int Rc)   { Ev67Emit(B, Ev67Opr(0x10, Ra, Rb, 0x32, Rc)); }
static __inline VOID EmitCMPEQ(EV67_BUF *B, int Ra, int Rb, int Rc)    { Ev67Emit(B, Ev67Opr(0x10, Ra, Rb, 0x2D, Rc)); }
static __inline VOID EmitCMPEQi(EV67_BUF *B, int Ra, ULONG Lit, int Rc){ Ev67Emit(B, Ev67OprLit(0x10, Ra, Lit, 0x2D, Rc)); }
static __inline VOID EmitCMPLT(EV67_BUF *B, int Ra, int Rb, int Rc)    { Ev67Emit(B, Ev67Opr(0x10, Ra, Rb, 0x4D, Rc)); }
static __inline VOID EmitCMPLE(EV67_BUF *B, int Ra, int Rb, int Rc)    { Ev67Emit(B, Ev67Opr(0x10, Ra, Rb, 0x6D, Rc)); }
static __inline VOID EmitCMPULT(EV67_BUF *B, int Ra, int Rb, int Rc)   { Ev67Emit(B, Ev67Opr(0x10, Ra, Rb, 0x1D, Rc)); }
static __inline VOID EmitCMPULE(EV67_BUF *B, int Ra, int Rb, int Rc)   { Ev67Emit(B, Ev67Opr(0x10, Ra, Rb, 0x3D, Rc)); }

/* Integer logical & conditional move (0x11) */
static __inline VOID EmitAND(EV67_BUF *B, int Ra, int Rb, int Rc)      { Ev67Emit(B, Ev67Opr(0x11, Ra, Rb, 0x00, Rc)); }
static __inline VOID EmitANDi(EV67_BUF *B, int Ra, ULONG Lit, int Rc)  { Ev67Emit(B, Ev67OprLit(0x11, Ra, Lit, 0x00, Rc)); }
static __inline VOID EmitBIC(EV67_BUF *B, int Ra, int Rb, int Rc)      { Ev67Emit(B, Ev67Opr(0x11, Ra, Rb, 0x08, Rc)); }
static __inline VOID EmitBICi(EV67_BUF *B, int Ra, ULONG Lit, int Rc)  { Ev67Emit(B, Ev67OprLit(0x11, Ra, Lit, 0x08, Rc)); }
static __inline VOID EmitBIS(EV67_BUF *B, int Ra, int Rb, int Rc)      { Ev67Emit(B, Ev67Opr(0x11, Ra, Rb, 0x20, Rc)); }
static __inline VOID EmitBISi(EV67_BUF *B, int Ra, ULONG Lit, int Rc)  { Ev67Emit(B, Ev67OprLit(0x11, Ra, Lit, 0x20, Rc)); }
static __inline VOID EmitORNOT(EV67_BUF *B, int Ra, int Rb, int Rc)    { Ev67Emit(B, Ev67Opr(0x11, Ra, Rb, 0x28, Rc)); }
static __inline VOID EmitXOR(EV67_BUF *B, int Ra, int Rb, int Rc)      { Ev67Emit(B, Ev67Opr(0x11, Ra, Rb, 0x40, Rc)); }
static __inline VOID EmitXORi(EV67_BUF *B, int Ra, ULONG Lit, int Rc)  { Ev67Emit(B, Ev67OprLit(0x11, Ra, Lit, 0x40, Rc)); }
static __inline VOID EmitMOV(EV67_BUF *B, int Src, int Dst)            { EmitBIS(B, A_ZERO, Src, Dst); }
static __inline VOID EmitCMOVEQ(EV67_BUF *B, int Ra, int Rb, int Rc)   { Ev67Emit(B, Ev67Opr(0x11, Ra, Rb, 0x24, Rc)); }
static __inline VOID EmitCMOVNE(EV67_BUF *B, int Ra, int Rb, int Rc)   { Ev67Emit(B, Ev67Opr(0x11, Ra, Rb, 0x26, Rc)); }
static __inline VOID EmitCMOVLT(EV67_BUF *B, int Ra, int Rb, int Rc)   { Ev67Emit(B, Ev67Opr(0x11, Ra, Rb, 0x44, Rc)); }
static __inline VOID EmitCMOVGE(EV67_BUF *B, int Ra, int Rb, int Rc)   { Ev67Emit(B, Ev67Opr(0x11, Ra, Rb, 0x46, Rc)); }
static __inline VOID EmitCMOVLE(EV67_BUF *B, int Ra, int Rb, int Rc)   { Ev67Emit(B, Ev67Opr(0x11, Ra, Rb, 0x64, Rc)); }
static __inline VOID EmitCMOVGT(EV67_BUF *B, int Ra, int Rb, int Rc)   { Ev67Emit(B, Ev67Opr(0x11, Ra, Rb, 0x66, Rc)); }

/* Shifts & byte/word/long/quad extract-insert-mask (0x12) */
static __inline VOID EmitZAPNOTi(EV67_BUF *B, int Ra, ULONG Mask, int Rc){ Ev67Emit(B, Ev67OprLit(0x12, Ra, Mask, 0x31, Rc)); }
static __inline VOID EmitSRL(EV67_BUF *B, int Ra, int Rb, int Rc)      { Ev67Emit(B, Ev67Opr(0x12, Ra, Rb, 0x34, Rc)); }
static __inline VOID EmitSRLi(EV67_BUF *B, int Ra, ULONG Lit, int Rc)  { Ev67Emit(B, Ev67OprLit(0x12, Ra, Lit, 0x34, Rc)); }
static __inline VOID EmitSLL(EV67_BUF *B, int Ra, int Rb, int Rc)      { Ev67Emit(B, Ev67Opr(0x12, Ra, Rb, 0x39, Rc)); }
static __inline VOID EmitSLLi(EV67_BUF *B, int Ra, ULONG Lit, int Rc)  { Ev67Emit(B, Ev67OprLit(0x12, Ra, Lit, 0x39, Rc)); }
static __inline VOID EmitSRA(EV67_BUF *B, int Ra, int Rb, int Rc)      { Ev67Emit(B, Ev67Opr(0x12, Ra, Rb, 0x3C, Rc)); }
static __inline VOID EmitSRAi(EV67_BUF *B, int Ra, ULONG Lit, int Rc)  { Ev67Emit(B, Ev67OprLit(0x12, Ra, Lit, 0x3C, Rc)); }
static __inline VOID EmitEXTWL(EV67_BUF *B, int Ra, int Rb, int Rc)    { Ev67Emit(B, Ev67Opr(0x12, Ra, Rb, 0x16, Rc)); }
static __inline VOID EmitEXTWH(EV67_BUF *B, int Ra, int Rb, int Rc)    { Ev67Emit(B, Ev67Opr(0x12, Ra, Rb, 0x5A, Rc)); }
static __inline VOID EmitEXTLL(EV67_BUF *B, int Ra, int Rb, int Rc)    { Ev67Emit(B, Ev67Opr(0x12, Ra, Rb, 0x26, Rc)); }
static __inline VOID EmitEXTLH(EV67_BUF *B, int Ra, int Rb, int Rc)    { Ev67Emit(B, Ev67Opr(0x12, Ra, Rb, 0x6A, Rc)); }
static __inline VOID EmitEXTQL(EV67_BUF *B, int Ra, int Rb, int Rc)    { Ev67Emit(B, Ev67Opr(0x12, Ra, Rb, 0x36, Rc)); }
static __inline VOID EmitEXTQH(EV67_BUF *B, int Ra, int Rb, int Rc)    { Ev67Emit(B, Ev67Opr(0x12, Ra, Rb, 0x7A, Rc)); }
static __inline VOID EmitINSWL(EV67_BUF *B, int Ra, int Rb, int Rc)    { Ev67Emit(B, Ev67Opr(0x12, Ra, Rb, 0x1B, Rc)); }
static __inline VOID EmitINSWH(EV67_BUF *B, int Ra, int Rb, int Rc)    { Ev67Emit(B, Ev67Opr(0x12, Ra, Rb, 0x57, Rc)); }
static __inline VOID EmitINSLL(EV67_BUF *B, int Ra, int Rb, int Rc)    { Ev67Emit(B, Ev67Opr(0x12, Ra, Rb, 0x2B, Rc)); }
static __inline VOID EmitINSLH(EV67_BUF *B, int Ra, int Rb, int Rc)    { Ev67Emit(B, Ev67Opr(0x12, Ra, Rb, 0x67, Rc)); }
static __inline VOID EmitINSQL(EV67_BUF *B, int Ra, int Rb, int Rc)    { Ev67Emit(B, Ev67Opr(0x12, Ra, Rb, 0x3B, Rc)); }
static __inline VOID EmitINSQH(EV67_BUF *B, int Ra, int Rb, int Rc)    { Ev67Emit(B, Ev67Opr(0x12, Ra, Rb, 0x77, Rc)); }
static __inline VOID EmitMSKWL(EV67_BUF *B, int Ra, int Rb, int Rc)    { Ev67Emit(B, Ev67Opr(0x12, Ra, Rb, 0x12, Rc)); }
static __inline VOID EmitMSKWH(EV67_BUF *B, int Ra, int Rb, int Rc)    { Ev67Emit(B, Ev67Opr(0x12, Ra, Rb, 0x52, Rc)); }
static __inline VOID EmitMSKLL(EV67_BUF *B, int Ra, int Rb, int Rc)    { Ev67Emit(B, Ev67Opr(0x12, Ra, Rb, 0x22, Rc)); }
static __inline VOID EmitMSKLH(EV67_BUF *B, int Ra, int Rb, int Rc)    { Ev67Emit(B, Ev67Opr(0x12, Ra, Rb, 0x62, Rc)); }
static __inline VOID EmitMSKQL(EV67_BUF *B, int Ra, int Rb, int Rc)    { Ev67Emit(B, Ev67Opr(0x12, Ra, Rb, 0x32, Rc)); }
static __inline VOID EmitMSKQH(EV67_BUF *B, int Ra, int Rb, int Rc)    { Ev67Emit(B, Ev67Opr(0x12, Ra, Rb, 0x72, Rc)); }

/* Multiply (0x13) & BWX sign-extend (0x1C) */
static __inline VOID EmitMULL(EV67_BUF *B, int Ra, int Rb, int Rc)     { Ev67Emit(B, Ev67Opr(0x13, Ra, Rb, 0x00, Rc)); }
static __inline VOID EmitMULQ(EV67_BUF *B, int Ra, int Rb, int Rc)     { Ev67Emit(B, Ev67Opr(0x13, Ra, Rb, 0x20, Rc)); }
static __inline VOID EmitSEXTB(EV67_BUF *B, int Rb, int Rc)            { Ev67Emit(B, Ev67Opr(0x1C, A_ZERO, Rb, 0x00, Rc)); }
static __inline VOID EmitSEXTW(EV67_BUF *B, int Rb, int Rc)            { Ev67Emit(B, Ev67Opr(0x1C, A_ZERO, Rb, 0x01, Rc)); }

/* Materialize any 64-bit constant into Dst (1..6 insns, clobbers Tmp if > 32-bit) */
static __inline VOID EmitImm64(EV67_BUF *B, int Dst, ULONG64 Val, int Tmp)
{
    LONG64 s = (LONG64)Val;
    if (s >= -32768 && s <= 32767)
    {
        EmitLDA(B, Dst, (LONG)s, A_ZERO);
        return;
    }
    if (s >= -2147483648LL && s <= 2147450879LL)
    {
        LONG lo = (SHORT)(Val & 0xFFFFu);
        LONG hi = (LONG)((s - lo) >> 16);
        EmitLDAH(B, Dst, hi, A_ZERO);
        if (lo) EmitLDA(B, Dst, lo, Dst);
        return;
    }
    /* Full 64-bit: split into signed high 32 and unsigned low 32 */
    ULONG lo32 = (ULONG)(Val & 0xFFFFFFFFULL);
    LONG lo16 = (SHORT)(lo32 & 0xFFFFu);
    LONG hi16 = (SHORT)(((LONG)(lo32 - (ULONG)(LONG)lo16)) >> 16);
    ULONG64 rem = Val - (ULONG64)(LONG64)lo16 - ((ULONG64)(LONG64)hi16 << 16);
    LONG64 top = (LONG64)rem >> 32;
    LONG top_lo = (SHORT)(top & 0xFFFFu);
    LONG top_hi = (LONG)((top - top_lo) >> 16);
    if (top_hi)
    {
        EmitLDAH(B, Dst, top_hi, A_ZERO);
        if (top_lo) EmitLDA(B, Dst, top_lo, Dst);
    }
    else
    {
        EmitLDA(B, Dst, top_lo, A_ZERO);
    }
    EmitSLLi(B, Dst, 32, Dst);
    if (hi16) EmitLDAH(B, Dst, hi16, Dst);
    if (lo16) EmitLDA(B, Dst, lo16, Dst);
    (void)Tmp;
}

/* Safe inline memory load: aligned fast path (atomic LDWU/LDL/LDQ) + unaligned slow path.
   Addr in RegAddr -> result in Dst (zero-extended for 1/2/4).
   Clobbers T1, T2 (must be distinct from RegAddr and Dst). */
static __inline VOID EmitLoadMem(EV67_BUF *B, int Dst, int RegAddr, int Sz, int T1, int T2)
{
    if (Sz == 1)
    {
        EmitLDBU(B, Dst, 0, RegAddr);
    }
    else if (Sz == 2)
    {
        EmitANDi(B, RegAddr, 1, T1);
        EmitBNE(B, T1, 2);
        EmitLDWU(B, Dst, 0, RegAddr);
        EmitBR(B, A_ZERO, 5);
        EmitLDQU(B, T1, 0, RegAddr);
        EmitLDQU(B, T2, 1, RegAddr);
        EmitEXTWL(B, T1, RegAddr, T1);
        EmitEXTWH(B, T2, RegAddr, T2);
        EmitBIS(B, T1, T2, Dst);
    }
    else if (Sz == 4)
    {
        EmitANDi(B, RegAddr, 3, T1);
        EmitBNE(B, T1, 3);
        EmitLDL(B, Dst, 0, RegAddr);
        EmitZAPNOTi(B, Dst, 0xF, Dst);
        EmitBR(B, A_ZERO, 5);
        EmitLDQU(B, T1, 0, RegAddr);
        EmitLDQU(B, T2, 3, RegAddr);
        EmitEXTLL(B, T1, RegAddr, T1);
        EmitEXTLH(B, T2, RegAddr, T2);
        EmitBIS(B, T1, T2, Dst);
    }
    else
    {
        EmitANDi(B, RegAddr, 7, T1);
        EmitBNE(B, T1, 2);
        EmitLDQ(B, Dst, 0, RegAddr);
        EmitBR(B, A_ZERO, 5);
        EmitLDQU(B, T1, 0, RegAddr);
        EmitLDQU(B, T2, 7, RegAddr);
        EmitEXTQL(B, T1, RegAddr, T1);
        EmitEXTQH(B, T2, RegAddr, T2);
        EmitBIS(B, T1, T2, Dst);
    }
}

/* Safe inline memory store: aligned fast path (SMP-safe atomic STW/STL/STQ) + unaligned slow path.
   Val in RegVal -> [RegAddr]. Clobbers T1, T2, T3, T4 (distinct from RegAddr and RegVal). */
static __inline VOID EmitStoreMem(EV67_BUF *B, int RegVal, int RegAddr, int Sz, int T1, int T2, int T3, int T4)
{
    B->HasMemWrite = TRUE;
    if (Sz == 1)
    {
        EmitSTB(B, RegVal, 0, RegAddr);
    }
    else if (Sz == 2)
    {
        EmitANDi(B, RegAddr, 1, T1);
        EmitBNE(B, T1, 2);
        EmitSTW(B, RegVal, 0, RegAddr);
        EmitBR(B, A_ZERO, 10);
        EmitLDQU(B, T1, 0, RegAddr);
        EmitLDQU(B, T2, 1, RegAddr);
        EmitINSWL(B, RegVal, RegAddr, T3);
        EmitINSWH(B, RegVal, RegAddr, T4);
        EmitMSKWL(B, T1, RegAddr, T1);
        EmitMSKWH(B, T2, RegAddr, T2);
        EmitBIS(B, T1, T3, T1);
        EmitBIS(B, T2, T4, T2);
        EmitSTQU(B, T2, 1, RegAddr);
        EmitSTQU(B, T1, 0, RegAddr);
    }
    else if (Sz == 4)
    {
        EmitANDi(B, RegAddr, 3, T1);
        EmitBNE(B, T1, 2);
        EmitSTL(B, RegVal, 0, RegAddr);
        EmitBR(B, A_ZERO, 10);
        EmitLDQU(B, T1, 0, RegAddr);
        EmitLDQU(B, T2, 3, RegAddr);
        EmitINSLL(B, RegVal, RegAddr, T3);
        EmitINSLH(B, RegVal, RegAddr, T4);
        EmitMSKLL(B, T1, RegAddr, T1);
        EmitMSKLH(B, T2, RegAddr, T2);
        EmitBIS(B, T1, T3, T1);
        EmitBIS(B, T2, T4, T2);
        EmitSTQU(B, T2, 3, RegAddr);
        EmitSTQU(B, T1, 0, RegAddr);
    }
    else
    {
        EmitANDi(B, RegAddr, 7, T1);
        EmitBNE(B, T1, 2);
        EmitSTQ(B, RegVal, 0, RegAddr);
        EmitBR(B, A_ZERO, 10);
        EmitLDQU(B, T1, 0, RegAddr);
        EmitLDQU(B, T2, 7, RegAddr);
        EmitINSQL(B, RegVal, RegAddr, T3);
        EmitINSQH(B, RegVal, RegAddr, T4);
        EmitMSKQL(B, T1, RegAddr, T1);
        EmitMSKQH(B, T2, RegAddr, T2);
        EmitBIS(B, T1, T3, T1);
        EmitBIS(B, T2, T4, T2);
        EmitSTQU(B, T2, 7, RegAddr);
        EmitSTQU(B, T1, 0, RegAddr);
    }
}
