/*
 * PROJECT:     LiberNT Unified x86 DBT Library (sdk/lib/x86jit)
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Portable RISC-V 64 (RV64IMAFD + Zba/Zbb + RVV 1.0) machine-code
 *              emitter backend for ntvdm64 and wow64x86 on RISC-V LiberNT
 *              (StarFive JH7110 RVA20 baseline + SpacemiT K1 RVA22/RVV 1.0).
 *
 * Register convention on RISC-V 64 (LP64D / Windows RISC-V callee-saved):
 *   x8  (s0)      = Gdp
 *   x9  (s1)      = GuestBase (ntvdm64) / FsBase (wow64x86)
 *   x18..x25      = s2..s9 -> EAX, ECX, EDX, EBX, ESP, EBP, ESI, EDI (zero-ext 32-bit)
 *   x26 (s10)     = SliceCount, x27 (s11) = InstrsRan
 *   x5..x7        = t0..t2 (scratch), x28..x31 = t3..t6 (LazyOp/Res/A/B or LICM masks)
 *   x14..x16      = a4..a6 (pinned MM0..MM2 in RVA20 SWAR mode)
 *   f0..f7        = ft0..ft7 (scalar IEEE-754 SSE/SSE2)
 *   v0            = RVV compare mask register; v1..v7 = scratch
 *   v8..v15       = 64-bit MM0..MM7 (1:1 RVV 1.0); v16..v23 = 128-bit XMM0..XMM7
 *
 * Branch range note:
 *   RV64 JAL reaches +/-1 MB and B-type branches reach +/-4 KB. Direct-branch
 *   arenas on RV64 are capped at 1 MB (or cross-arena edges use AUIPC+JALR).
 */

#ifndef _RISCV64_EMIT_H_
#define _RISCV64_EMIT_H_

#pragma once

#include <stdint.h>

enum
{
    RV_ZERO = 0,  RV_RA  = 1,  RV_SP  = 2,  RV_GP  = 3,  RV_TP  = 4,
    RV_T0   = 5,  RV_T1  = 6,  RV_T2  = 7,
    RV_S0   = 8,  RV_S1  = 9,
    RV_A0   = 10, RV_A1  = 11, RV_A2  = 12, RV_A3  = 13,
    RV_A4   = 14, RV_A5  = 15, RV_A6  = 16, RV_A7  = 17,
    RV_S2   = 18, RV_S3  = 19, RV_S4  = 20, RV_S5  = 21,
    RV_S6   = 22, RV_S7  = 23, RV_S8  = 24, RV_S9  = 25,
    RV_S10  = 26, RV_S11 = 27,
    RV_T3   = 28, RV_T4  = 29, RV_T5  = 30, RV_T6  = 31
};

/* RVV 1.0 vtype SEW encoding (vma=1, vta=1, lmul=m1 -> 0xC0 | (sew << 3)) */
#define RV_VTYPE_E8_MF2  0xC7U
#define RV_VTYPE_E8_M1   0xC0U
#define RV_VTYPE_E16_M1  0xC8U
#define RV_VTYPE_E32_M1  0xD0U
#define RV_VTYPE_E64_M1  0xD8U

/* Runtime ISA feature flags (matches LiberNT JH7110 RVA20 vs SpacemiT K1 RVA22+V) */
typedef struct _RISCV64_CAPS
{
    int HasZba;           /* add.uw / zext.w / sh1add..sh3add */
    int HasZbb;           /* clzw / ctzw / cpopw / andn / orn / rev8 */
    int HasV;             /* RVV 1.0 (VLEN >= 128) */
    int FastUnaligned;    /* RISCV64_FAST_MISALIGNED_ACCESS */
} RISCV64_CAPS;

typedef struct _RISCV64_EMIT
{
    uint32_t *Code;
    uint32_t  Count;
    uint32_t  Capacity;
    int       Overflow;
} RISCV64_EMIT;

static inline void RvEmit(RISCV64_EMIT *E, uint32_t insn)
{
    if (E->Count < E->Capacity) E->Code[E->Count++] = insn;
    else E->Overflow = 1;
}

/* Base instruction format helpers */
static inline uint32_t RvEncR(uint32_t f7, int rs2, int rs1, uint32_t f3, int rd, uint32_t op)
{
    return ((f7 & 0x7FU) << 25) | (((uint32_t)rs2 & 31U) << 20) |
           (((uint32_t)rs1 & 31U) << 15) | ((f3 & 7U) << 12) |
           (((uint32_t)rd & 31U) << 7) | (op & 0x7FU);
}

static inline uint32_t RvEncI(int32_t imm12, int rs1, uint32_t f3, int rd, uint32_t op)
{
    return (((uint32_t)imm12 & 0xFFFU) << 20) | (((uint32_t)rs1 & 31U) << 15) |
           ((f3 & 7U) << 12) | (((uint32_t)rd & 31U) << 7) | (op & 0x7FU);
}

static inline uint32_t RvEncS(int32_t imm12, int rs2, int rs1, uint32_t f3, uint32_t op)
{
    uint32_t u = (uint32_t)imm12 & 0xFFFU;
    return ((u >> 5) << 25) | (((uint32_t)rs2 & 31U) << 20) |
           (((uint32_t)rs1 & 31U) << 15) | ((f3 & 7U) << 12) |
           ((u & 0x1FU) << 7) | (op & 0x7FU);
}

static inline uint32_t RvEncB(int32_t offBytes, int rs2, int rs1, uint32_t f3)
{
    uint32_t u = (uint32_t)offBytes;
    return (((u >> 12) & 1U) << 31) | (((u >> 5) & 0x3FU) << 25) |
           (((uint32_t)rs2 & 31U) << 20) | (((uint32_t)rs1 & 31U) << 15) |
           ((f3 & 7U) << 12) | (((u >> 1) & 0xFU) << 8) |
           (((u >> 11) & 1U) << 7) | 0x63U;
}

static inline uint32_t RvEncU(uint32_t imm20, int rd, uint32_t op)
{
    return (imm20 << 12) | (((uint32_t)rd & 31U) << 7) | (op & 0x7FU);
}

static inline uint32_t RvEncJ(int32_t offBytes, int rd)
{
    uint32_t u = (uint32_t)offBytes;
    return (((u >> 20) & 1U) << 31) | (((u >> 1) & 0x3FFU) << 21) |
           (((u >> 11) & 1U) << 20) | (((u >> 12) & 0xFFU) << 12) |
           (((uint32_t)rd & 31U) << 7) | 0x6FU;
}

/* =========================================================================
 * RV64I + M: Core 64-bit / 32-bit Integer ALU & Shifts
 * ========================================================================= */
static inline void RvAdd(RISCV64_EMIT *E, int rd, int rs1, int rs2)    { RvEmit(E, RvEncR(0x00, rs2, rs1, 0, rd, 0x33)); }
static inline void RvSub(RISCV64_EMIT *E, int rd, int rs1, int rs2)    { RvEmit(E, RvEncR(0x20, rs2, rs1, 0, rd, 0x33)); }
static inline void RvSll(RISCV64_EMIT *E, int rd, int rs1, int rs2)    { RvEmit(E, RvEncR(0x00, rs2, rs1, 1, rd, 0x33)); }
static inline void RvSlt(RISCV64_EMIT *E, int rd, int rs1, int rs2)    { RvEmit(E, RvEncR(0x00, rs2, rs1, 2, rd, 0x33)); }
static inline void RvSltu(RISCV64_EMIT *E, int rd, int rs1, int rs2)   { RvEmit(E, RvEncR(0x00, rs2, rs1, 3, rd, 0x33)); }
static inline void RvXor(RISCV64_EMIT *E, int rd, int rs1, int rs2)    { RvEmit(E, RvEncR(0x00, rs2, rs1, 4, rd, 0x33)); }
static inline void RvSrl(RISCV64_EMIT *E, int rd, int rs1, int rs2)    { RvEmit(E, RvEncR(0x00, rs2, rs1, 5, rd, 0x33)); }
static inline void RvSra(RISCV64_EMIT *E, int rd, int rs1, int rs2)    { RvEmit(E, RvEncR(0x20, rs2, rs1, 5, rd, 0x33)); }
static inline void RvOr(RISCV64_EMIT *E, int rd, int rs1, int rs2)     { RvEmit(E, RvEncR(0x00, rs2, rs1, 6, rd, 0x33)); }
static inline void RvAnd(RISCV64_EMIT *E, int rd, int rs1, int rs2)    { RvEmit(E, RvEncR(0x00, rs2, rs1, 7, rd, 0x33)); }
static inline void RvMul(RISCV64_EMIT *E, int rd, int rs1, int rs2)    { RvEmit(E, RvEncR(0x01, rs2, rs1, 0, rd, 0x33)); }

static inline void RvAddw(RISCV64_EMIT *E, int rd, int rs1, int rs2)   { RvEmit(E, RvEncR(0x00, rs2, rs1, 0, rd, 0x3B)); }
static inline void RvSubw(RISCV64_EMIT *E, int rd, int rs1, int rs2)   { RvEmit(E, RvEncR(0x20, rs2, rs1, 0, rd, 0x3B)); }
static inline void RvMulw(RISCV64_EMIT *E, int rd, int rs1, int rs2)   { RvEmit(E, RvEncR(0x01, rs2, rs1, 0, rd, 0x3B)); }

static inline void RvAddi(RISCV64_EMIT *E, int rd, int rs1, int32_t imm)  { RvEmit(E, RvEncI(imm, rs1, 0, rd, 0x13)); }
static inline void RvAddiw(RISCV64_EMIT *E, int rd, int rs1, int32_t imm) { RvEmit(E, RvEncI(imm, rs1, 0, rd, 0x1B)); }
static inline void RvSltiu(RISCV64_EMIT *E, int rd, int rs1, int32_t imm) { RvEmit(E, RvEncI(imm, rs1, 3, rd, 0x13)); }
static inline void RvXori(RISCV64_EMIT *E, int rd, int rs1, int32_t imm)  { RvEmit(E, RvEncI(imm, rs1, 4, rd, 0x13)); }
static inline void RvOri(RISCV64_EMIT *E, int rd, int rs1, int32_t imm)   { RvEmit(E, RvEncI(imm, rs1, 6, rd, 0x13)); }
static inline void RvAndi(RISCV64_EMIT *E, int rd, int rs1, int32_t imm)  { RvEmit(E, RvEncI(imm, rs1, 7, rd, 0x13)); }
static inline void RvSlli(RISCV64_EMIT *E, int rd, int rs1, uint32_t sh)  { RvEmit(E, RvEncI((int32_t)(sh & 63U), rs1, 1, rd, 0x13)); }
static inline void RvSrli(RISCV64_EMIT *E, int rd, int rs1, uint32_t sh)  { RvEmit(E, RvEncI((int32_t)(sh & 63U), rs1, 5, rd, 0x13)); }
static inline void RvSrai(RISCV64_EMIT *E, int rd, int rs1, uint32_t sh)  { RvEmit(E, RvEncI((int32_t)(0x400U | (sh & 63U)), rs1, 5, rd, 0x13)); }
static inline void RvLui(RISCV64_EMIT *E, int rd, uint32_t imm20)         { RvEmit(E, RvEncU(imm20, rd, 0x37)); }
static inline void RvAuipc(RISCV64_EMIT *E, int rd, uint32_t imm20)       { RvEmit(E, RvEncU(imm20, rd, 0x17)); }
static inline void RvMov(RISCV64_EMIT *E, int rd, int rs1)                { RvAddi(E, rd, rs1, 0); }

/* =========================================================================
 * Zba + Zbb (RVA22 / SpacemiT K1)
 * ========================================================================= */
static inline void RvAddUw(RISCV64_EMIT *E, int rd, int rs1, int rs2)  { RvEmit(E, RvEncR(0x04, rs2, rs1, 0, rd, 0x3B)); }
static inline void RvZextW(RISCV64_EMIT *E, int rd, int rs1)           { RvAddUw(E, rd, rs1, RV_ZERO); } /* zext.w */
static inline void RvSh1Add(RISCV64_EMIT *E, int rd, int rs1, int rs2) { RvEmit(E, RvEncR(0x10, rs2, rs1, 2, rd, 0x33)); }
static inline void RvSh2Add(RISCV64_EMIT *E, int rd, int rs1, int rs2) { RvEmit(E, RvEncR(0x10, rs2, rs1, 4, rd, 0x33)); }
static inline void RvSh3Add(RISCV64_EMIT *E, int rd, int rs1, int rs2) { RvEmit(E, RvEncR(0x10, rs2, rs1, 6, rd, 0x33)); }
static inline void RvClzw(RISCV64_EMIT *E, int rd, int rs1)            { RvEmit(E, RvEncI(0x600, rs1, 1, rd, 0x1B)); }
static inline void RvCtzw(RISCV64_EMIT *E, int rd, int rs1)            { RvEmit(E, RvEncI(0x601, rs1, 1, rd, 0x1B)); }
static inline void RvCpopw(RISCV64_EMIT *E, int rd, int rs1)           { RvEmit(E, RvEncI(0x602, rs1, 1, rd, 0x1B)); }
static inline void RvAndn(RISCV64_EMIT *E, int rd, int rs1, int rs2)   { RvEmit(E, RvEncR(0x20, rs2, rs1, 7, rd, 0x33)); }
static inline void RvOrn(RISCV64_EMIT *E, int rd, int rs1, int rs2)    { RvEmit(E, RvEncR(0x20, rs2, rs1, 6, rd, 0x33)); }
static inline void RvRev8(RISCV64_EMIT *E, int rd, int rs1)            { RvEmit(E, RvEncI(0x6B8, rs1, 5, rd, 0x13)); }

/* Portable zero-extension of low 32 bits (1 insn with Zba, 2 insns on RVA20) */
static inline void RvZeroExt32(RISCV64_EMIT *E, int rd, int rs1, int hasZba)
{
    if (hasZba) { RvZextW(E, rd, rs1); }
    else        { RvSlli(E, rd, rs1, 32); RvSrli(E, rd, rd, 32); }
}

/* Materialize zero-extended 32-bit immediate into rd */
static inline void RvMovImm32(RISCV64_EMIT *E, int rd, uint32_t imm, int hasZba)
{
    if (imm <= 2047U)
    {
        RvAddi(E, rd, RV_ZERO, (int32_t)imm);
        return;
    }
    uint32_t hi = (imm + 0x800U) >> 12;
    int32_t  lo = (int32_t)(imm - (hi << 12));
    if (hi != 0) RvLui(E, rd, hi & 0xFFFFFU);
    else         RvAddi(E, rd, RV_ZERO, 0);
    if (lo != 0) RvAddiw(E, rd, rd, lo);
    if (imm & 0x80000000U)
        RvZeroExt32(E, rd, rd, hasZba);
}

/* Materialize arbitrary 64-bit constant into rd using scratch */
static inline void RvMovImm64(RISCV64_EMIT *E, int rd, uint64_t val, int scratch, int hasZba)
{
    uint32_t hi = (uint32_t)(val >> 32);
    uint32_t lo = (uint32_t)(val & 0xFFFFFFFFULL);
    if (hi == 0) { RvMovImm32(E, rd, lo, hasZba); return; }
    RvMovImm32(E, rd, hi, hasZba);
    RvSlli(E, rd, rd, 32);
    if (lo != 0)
    {
        RvMovImm32(E, scratch, lo, hasZba);
        RvOr(E, rd, rd, scratch);
    }
}

/* =========================================================================
 * Load / Store (RV64I)
 * ========================================================================= */
static inline void RvLbu(RISCV64_EMIT *E, int rd, int rs1, int32_t off)  { RvEmit(E, RvEncI(off, rs1, 4, rd, 0x03)); }
static inline void RvLhu(RISCV64_EMIT *E, int rd, int rs1, int32_t off)  { RvEmit(E, RvEncI(off, rs1, 5, rd, 0x03)); }
static inline void RvLw(RISCV64_EMIT *E, int rd, int rs1, int32_t off)   { RvEmit(E, RvEncI(off, rs1, 2, rd, 0x03)); }
static inline void RvLwu(RISCV64_EMIT *E, int rd, int rs1, int32_t off)  { RvEmit(E, RvEncI(off, rs1, 6, rd, 0x03)); }
static inline void RvLd(RISCV64_EMIT *E, int rd, int rs1, int32_t off)   { RvEmit(E, RvEncI(off, rs1, 3, rd, 0x03)); }
static inline void RvSb(RISCV64_EMIT *E, int rs2, int rs1, int32_t off)  { RvEmit(E, RvEncS(off, rs2, rs1, 0, 0x23)); }
static inline void RvSh(RISCV64_EMIT *E, int rs2, int rs1, int32_t off)  { RvEmit(E, RvEncS(off, rs2, rs1, 1, 0x23)); }
static inline void RvSw(RISCV64_EMIT *E, int rs2, int rs1, int32_t off)  { RvEmit(E, RvEncS(off, rs2, rs1, 2, 0x23)); }
static inline void RvSd(RISCV64_EMIT *E, int rs2, int rs1, int32_t off)  { RvEmit(E, RvEncS(off, rs2, rs1, 3, 0x23)); }

/* =========================================================================
 * Control Flow (B-type +/-4 KB, JAL +/-1 MB, JALR)
 * ========================================================================= */
static inline void RvBeq(RISCV64_EMIT *E, int rs1, int rs2, int32_t offBytes)  { RvEmit(E, RvEncB(offBytes, rs2, rs1, 0)); }
static inline void RvBne(RISCV64_EMIT *E, int rs1, int rs2, int32_t offBytes)  { RvEmit(E, RvEncB(offBytes, rs2, rs1, 1)); }
static inline void RvBlt(RISCV64_EMIT *E, int rs1, int rs2, int32_t offBytes)  { RvEmit(E, RvEncB(offBytes, rs2, rs1, 4)); }
static inline void RvBge(RISCV64_EMIT *E, int rs1, int rs2, int32_t offBytes)  { RvEmit(E, RvEncB(offBytes, rs2, rs1, 5)); }
static inline void RvBltu(RISCV64_EMIT *E, int rs1, int rs2, int32_t offBytes) { RvEmit(E, RvEncB(offBytes, rs2, rs1, 6)); }
static inline void RvBgeu(RISCV64_EMIT *E, int rs1, int rs2, int32_t offBytes) { RvEmit(E, RvEncB(offBytes, rs2, rs1, 7)); }
static inline void RvJal(RISCV64_EMIT *E, int rd, int32_t offBytes)            { RvEmit(E, RvEncJ(offBytes, rd)); }
static inline void RvJalr(RISCV64_EMIT *E, int rd, int rs1, int32_t off)       { RvEmit(E, RvEncI(off, rs1, 0, rd, 0x67)); }
static inline void RvRet(RISCV64_EMIT *E)                                      { RvJalr(E, RV_ZERO, RV_RA, 0); }

/* =========================================================================
 * Atomics (RV64A for x86 LOCK XADD / LOCK CMPXCHG) & Barriers & Counters
 * ========================================================================= */
static inline void RvLrWAqRl(RISCV64_EMIT *E, int rd, int rs1)
{
    RvEmit(E, (0x02U << 27) | (3U << 25) | (((uint32_t)rs1 & 31U) << 15) |
              (2U << 12) | (((uint32_t)rd & 31U) << 7) | 0x2FU);
}
static inline void RvScWAqRl(RISCV64_EMIT *E, int rd, int rs2, int rs1)
{
    RvEmit(E, (0x03U << 27) | (3U << 25) | (((uint32_t)rs2 & 31U) << 20) |
              (((uint32_t)rs1 & 31U) << 15) | (2U << 12) | (((uint32_t)rd & 31U) << 7) | 0x2FU);
}
static inline void RvAmoaddWAqRl(RISCV64_EMIT *E, int rd, int rs2, int rs1)
{
    RvEmit(E, (0x00U << 27) | (3U << 25) | (((uint32_t)rs2 & 31U) << 20) |
              (((uint32_t)rs1 & 31U) << 15) | (2U << 12) | (((uint32_t)rd & 31U) << 7) | 0x2FU);
}
static inline void RvFenceRwRw(RISCV64_EMIT *E) { RvEmit(E, 0x0330000FU); }
static inline void RvFenceI(RISCV64_EMIT *E)    { RvEmit(E, 0x0000100FU); }
static inline void RvRdcycle(RISCV64_EMIT *E, int rd) { RvEmit(E, (0xC00U << 20) | (2U << 12) | (((uint32_t)rd & 31U) << 7) | 0x73U); }
static inline void RvRdtime(RISCV64_EMIT *E, int rd)  { RvEmit(E, (0xC01U << 20) | (2U << 12) | (((uint32_t)rd & 31U) << 7) | 0x73U); }

/* =========================================================================
 * Scalar IEEE-754 Single/Double FP (RV64F / RV64D -> SSE / SSE2)
 * ========================================================================= */
static inline void RvFlw(RISCV64_EMIT *E, int fd, int rs1, int32_t off) { RvEmit(E, RvEncI(off, rs1, 2, fd, 0x07)); }
static inline void RvFld(RISCV64_EMIT *E, int fd, int rs1, int32_t off) { RvEmit(E, RvEncI(off, rs1, 3, fd, 0x07)); }
static inline void RvFsw(RISCV64_EMIT *E, int fs2, int rs1, int32_t off){ RvEmit(E, RvEncS(off, fs2, rs1, 2, 0x27)); }
static inline void RvFsd(RISCV64_EMIT *E, int fs2, int rs1, int32_t off){ RvEmit(E, RvEncS(off, fs2, rs1, 3, 0x27)); }
static inline void RvFaddS(RISCV64_EMIT *E, int fd, int fs1, int fs2)   { RvEmit(E, RvEncR(0x00, fs2, fs1, 7, fd, 0x53)); }
static inline void RvFsubS(RISCV64_EMIT *E, int fd, int fs1, int fs2)   { RvEmit(E, RvEncR(0x04, fs2, fs1, 7, fd, 0x53)); }
static inline void RvFmulS(RISCV64_EMIT *E, int fd, int fs1, int fs2)   { RvEmit(E, RvEncR(0x08, fs2, fs1, 7, fd, 0x53)); }
static inline void RvFdivS(RISCV64_EMIT *E, int fd, int fs1, int fs2)   { RvEmit(E, RvEncR(0x0C, fs2, fs1, 7, fd, 0x53)); }
static inline void RvFsqrtS(RISCV64_EMIT *E, int fd, int fs1)           { RvEmit(E, RvEncR(0x2C, 0,   fs1, 7, fd, 0x53)); }
static inline void RvFaddD(RISCV64_EMIT *E, int fd, int fs1, int fs2)   { RvEmit(E, RvEncR(0x01, fs2, fs1, 7, fd, 0x53)); }
static inline void RvFsubD(RISCV64_EMIT *E, int fd, int fs1, int fs2)   { RvEmit(E, RvEncR(0x05, fs2, fs1, 7, fd, 0x53)); }
static inline void RvFmulD(RISCV64_EMIT *E, int fd, int fs1, int fs2)   { RvEmit(E, RvEncR(0x09, fs2, fs1, 7, fd, 0x53)); }
static inline void RvFdivD(RISCV64_EMIT *E, int fd, int fs1, int fs2)   { RvEmit(E, RvEncR(0x0D, fs2, fs1, 7, fd, 0x53)); }
static inline void RvFsqrtD(RISCV64_EMIT *E, int fd, int fs1)           { RvEmit(E, RvEncR(0x2D, 0,   fs1, 7, fd, 0x53)); }

/* =========================================================================
 * RVV 1.0 Vector Encoders (SpacemiT K1: 1:1 MMX, 128-bit SSE2, REP MOVSD)
 * ========================================================================= */
static inline void RvVsetivli(RISCV64_EMIT *E, int rd, uint32_t avl5, uint32_t vtype10)
{
    RvEmit(E, (3U << 30) | ((vtype10 & 0x3FFU) << 20) | ((avl5 & 31U) << 15) |
              (7U << 12) | (((uint32_t)rd & 31U) << 7) | 0x57U);
}
static inline void RvVsetvli(RISCV64_EMIT *E, int rd, int rs1, uint32_t vtype11)
{
    RvEmit(E, ((vtype11 & 0x7FFU) << 20) | (((uint32_t)rs1 & 31U) << 15) |
              (7U << 12) | (((uint32_t)rd & 31U) << 7) | 0x57U);
}
static inline uint32_t RvEncV(uint32_t f6, uint32_t vm, int vs2, int vs1, uint32_t f3, int vd)
{
    return ((f6 & 0x3FU) << 26) | ((vm & 1U) << 25) |
           (((uint32_t)vs2 & 31U) << 20) | (((uint32_t)vs1 & 31U) << 15) |
           ((f3 & 7U) << 12) | (((uint32_t)vd & 31U) << 7) | 0x57U;
}
/* Unit-stride vector loads/stores (unmasked vm=1) */
static inline void RvVle8V(RISCV64_EMIT *E, int vd, int rs1)   { RvEmit(E, (1U << 25) | (((uint32_t)rs1 & 31U) << 15) | (0U << 12) | (((uint32_t)vd & 31U) << 7) | 0x07U); }
static inline void RvVse8V(RISCV64_EMIT *E, int vs3, int rs1)  { RvEmit(E, (1U << 25) | (((uint32_t)rs1 & 31U) << 15) | (0U << 12) | (((uint32_t)vs3 & 31U) << 7) | 0x27U); }
static inline void RvVle32V(RISCV64_EMIT *E, int vd, int rs1)  { RvEmit(E, (1U << 25) | (((uint32_t)rs1 & 31U) << 15) | (6U << 12) | (((uint32_t)vd & 31U) << 7) | 0x07U); }
static inline void RvVse32V(RISCV64_EMIT *E, int vs3, int rs1) { RvEmit(E, (1U << 25) | (((uint32_t)rs1 & 31U) << 15) | (6U << 12) | (((uint32_t)vs3 & 31U) << 7) | 0x27U); }
static inline void RvVle64V(RISCV64_EMIT *E, int vd, int rs1)  { RvEmit(E, (1U << 25) | (((uint32_t)rs1 & 31U) << 15) | (7U << 12) | (((uint32_t)vd & 31U) << 7) | 0x07U); }
static inline void RvVse64V(RISCV64_EMIT *E, int vs3, int rs1) { RvEmit(E, (1U << 25) | (((uint32_t)rs1 & 31U) << 15) | (7U << 12) | (((uint32_t)vs3 & 31U) << 7) | 0x27U); }

/* 1-to-1 MMX & SSE2 vector ALU ops (vd = vs2 op vs1) */
static inline void RvVaddVV(RISCV64_EMIT *E, int vd, int vs2, int vs1)   { RvEmit(E, RvEncV(0x00, 1, vs2, vs1, 0, vd)); } /* PADDB/W/D */
static inline void RvVsubVV(RISCV64_EMIT *E, int vd, int vs2, int vs1)   { RvEmit(E, RvEncV(0x02, 1, vs2, vs1, 0, vd)); } /* PSUBB/W/D */
static inline void RvVandVV(RISCV64_EMIT *E, int vd, int vs2, int vs1)   { RvEmit(E, RvEncV(0x09, 1, vs2, vs1, 0, vd)); } /* PAND */
static inline void RvVorVV(RISCV64_EMIT *E, int vd, int vs2, int vs1)    { RvEmit(E, RvEncV(0x0A, 1, vs2, vs1, 0, vd)); } /* POR */
static inline void RvVxorVV(RISCV64_EMIT *E, int vd, int vs2, int vs1)   { RvEmit(E, RvEncV(0x0B, 1, vs2, vs1, 0, vd)); } /* PXOR */
static inline void RvVmvVI(RISCV64_EMIT *E, int vd, int32_t simm5)       { RvEmit(E, RvEncV(0x17, 1, 0, simm5 & 31, 3, vd)); }
static inline void RvVmergeVIM(RISCV64_EMIT *E, int vd, int vs2, int32_t simm5) { RvEmit(E, RvEncV(0x17, 0, vs2, simm5 & 31, 3, vd)); }
static inline void RvVmseqVV(RISCV64_EMIT *E, int vd, int vs2, int vs1)  { RvEmit(E, RvEncV(0x18, 1, vs2, vs1, 0, vd)); } /* PCMPEQB/W/D -> v0 */
static inline void RvVsadduVV(RISCV64_EMIT *E, int vd, int vs2, int vs1) { RvEmit(E, RvEncV(0x20, 1, vs2, vs1, 0, vd)); } /* PADDUSB/W (1 insn!) */
static inline void RvVssubuVV(RISCV64_EMIT *E, int vd, int vs2, int vs1) { RvEmit(E, RvEncV(0x22, 1, vs2, vs1, 0, vd)); } /* PSUBUSB/W (1 insn!) */
static inline void RvVsllVI(RISCV64_EMIT *E, int vd, int vs2, uint32_t sh) { RvEmit(E, RvEncV(0x25, 1, vs2, (int)(sh & 31U), 3, vd)); }
static inline void RvVsrlVI(RISCV64_EMIT *E, int vd, int vs2, uint32_t sh) { RvEmit(E, RvEncV(0x28, 1, vs2, (int)(sh & 31U), 3, vd)); }
static inline void RvVsllVX(RISCV64_EMIT *E, int vd, int vs2, int rs1)     { RvEmit(E, RvEncV(0x25, 1, vs2, rs1, 4, vd)); }
static inline void RvVsrlVX(RISCV64_EMIT *E, int vd, int vs2, int rs1)     { RvEmit(E, RvEncV(0x28, 1, vs2, rs1, 4, vd)); }
static inline void RvVmulVV(RISCV64_EMIT *E, int vd, int vs2, int vs1)   { RvEmit(E, RvEncV(0x25, 1, vs2, vs1, 2, vd)); } /* PMULLW (1 insn!) */
static inline void RvVwadduVX(RISCV64_EMIT *E, int vd, int vs2, int rs1) { RvEmit(E, RvEncV(0x30, 1, vs2, rs1, 6, vd)); } /* PUNPCKLBW helper */

/* Host memory & I-cache barriers (RV64 fence.i is hart-local, like Alpha imb) */
static inline void Riscv64MemoryBarrier(void)
{
#if defined(__riscv)
    __asm__ __volatile__("fence rw, rw" ::: "memory");
#endif
}

static inline void Riscv64Imb(void)
{
#if defined(__riscv)
    __asm__ __volatile__("fence.i" ::: "memory");
#endif
}

#endif /* _RISCV64_EMIT_H_ */
