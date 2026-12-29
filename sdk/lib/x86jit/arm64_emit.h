/*
 * PROJECT:     LiberNT Unified x86 DBT Library (sdk/lib/x86jit)
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Portable ARM64 (AArch64 + NEON + LSE) machine-code emitter backend
 *              for ntvdm64 and wow64x86 on ARM64 LiberNT.
 *
 * Register convention on ARM64 (Windows ARM64 ABI):
 *   X19 = Gdp, X20 = GuestBase/FsBase, X21..X28 = EAX..EDI (zero-extended 32-bit)
 *   V0..V7 = 128-bit XMM0..XMM7 (1:1 NEON), V8..V15 = 64-bit MM0..MM7 (1:1 NEON!)
 *   X9..X15 = scratch, X16/X17 = IP0/IP1, X29 = FP, X30 = LR
 */

#ifndef _ARM64_EMIT_H_
#define _ARM64_EMIT_H_

#pragma once

#include <stdint.h>

enum
{
    A64_X0  = 0,  A64_X1  = 1,  A64_X2  = 2,  A64_X3  = 3,
    A64_X4  = 4,  A64_X5  = 5,  A64_X6  = 6,  A64_X7  = 7,  A64_X8  = 8,
    A64_X9  = 9,  A64_X10 = 10, A64_X11 = 11, A64_X12 = 12, A64_X13 = 13,
    A64_X14 = 14, A64_X15 = 15, A64_X16 = 16, A64_X17 = 17,
    A64_X19 = 19, A64_X20 = 20, A64_X21 = 21, A64_X22 = 22,
    A64_X23 = 23, A64_X24 = 24, A64_X25 = 25, A64_X26 = 26,
    A64_X27 = 27, A64_X28 = 28, A64_FP  = 29, A64_LR  = 30,
    A64_XZR = 31, A64_SP  = 31
};

typedef struct _ARM64_EMIT
{
    uint32_t *Code;
    uint32_t  Count;
    uint32_t  Capacity;
    int       Overflow;
} ARM64_EMIT;

static inline void A64Emit(ARM64_EMIT *E, uint32_t insn)
{
    if (E->Count < E->Capacity) E->Code[E->Count++] = insn;
    else E->Overflow = 1;
}

/* Core 32/64-bit Integer ALU */
static inline void A64Add64(ARM64_EMIT *E, int rd, int rn, int rm)  { A64Emit(E, 0x8B000000U | ((rm&31)<<16) | ((rn&31)<<5) | (rd&31)); }
static inline void A64Sub64(ARM64_EMIT *E, int rd, int rn, int rm)  { A64Emit(E, 0xCB000000U | ((rm&31)<<16) | ((rn&31)<<5) | (rd&31)); }
static inline void A64Add32(ARM64_EMIT *E, int rd, int rn, int rm)  { A64Emit(E, 0x0B000000U | ((rm&31)<<16) | ((rn&31)<<5) | (rd&31)); }
static inline void A64Sub32(ARM64_EMIT *E, int rd, int rn, int rm)  { A64Emit(E, 0x4B000000U | ((rm&31)<<16) | ((rn&31)<<5) | (rd&31)); }
static inline void A64And32(ARM64_EMIT *E, int rd, int rn, int rm)  { A64Emit(E, 0x0A000000U | ((rm&31)<<16) | ((rn&31)<<5) | (rd&31)); }
static inline void A64Orr32(ARM64_EMIT *E, int rd, int rn, int rm)  { A64Emit(E, 0x2A000000U | ((rm&31)<<16) | ((rn&31)<<5) | (rd&31)); }
static inline void A64Eor32(ARM64_EMIT *E, int rd, int rn, int rm)  { A64Emit(E, 0x4A000000U | ((rm&31)<<16) | ((rn&31)<<5) | (rd&31)); }
static inline void A64AddImm32(ARM64_EMIT *E, int rd, int rn, uint16_t imm12) { A64Emit(E, 0x11000000U | (((uint32_t)(imm12&0xFFF))<<10) | ((rn&31)<<5) | (rd&31)); }
static inline void A64SubImm32(ARM64_EMIT *E, int rd, int rn, uint16_t imm12) { A64Emit(E, 0x51000000U | (((uint32_t)(imm12&0xFFF))<<10) | ((rn&31)<<5) | (rd&31)); }
static inline void A64CmpImm32(ARM64_EMIT *E, int rn, uint16_t imm12)         { A64Emit(E, 0x7100001FU | (((uint32_t)(imm12&0xFFF))<<10) | ((rn&31)<<5)); }
static inline void A64Subs32(ARM64_EMIT *E, int rd, int rn, int rm)           { A64Emit(E, 0x6B000000U | ((rm&31)<<16) | ((rn&31)<<5) | (rd&31)); }
static inline void A64Adds32(ARM64_EMIT *E, int rd, int rn, int rm)           { A64Emit(E, 0x2B000000U | ((rm&31)<<16) | ((rn&31)<<5) | (rd&31)); }
static inline void A64Cset32(ARM64_EMIT *E, int rd, uint8_t cond)             { A64Emit(E, 0x1A9F07E0U | ((((uint32_t)(cond^1))&15)<<12) | (rd&31)); }
static inline void A64And64(ARM64_EMIT *E, int rd, int rn, int rm)  { A64Emit(E, 0x8A000000U | ((rm&31)<<16) | ((rn&31)<<5) | (rd&31)); }
static inline void A64Orr64(ARM64_EMIT *E, int rd, int rn, int rm)  { A64Emit(E, 0xAA000000U | ((rm&31)<<16) | ((rn&31)<<5) | (rd&31)); }
static inline void A64Eor64(ARM64_EMIT *E, int rd, int rn, int rm)  { A64Emit(E, 0xCA000000U | ((rm&31)<<16) | ((rn&31)<<5) | (rd&31)); }
static inline void A64Mov64(ARM64_EMIT *E, int rd, int rm)                    { A64Orr64(E, rd, A64_XZR, rm); }
static inline void A64Mov32(ARM64_EMIT *E, int rd, int rm)                    { A64Orr32(E, rd, A64_XZR, rm); }
static inline void A64Sxtw(ARM64_EMIT *E, int rd, int rn)                     { A64Emit(E, 0x93407C00U | ((rn&31)<<5) | (rd&31)); }
static inline void A64AddImm64(ARM64_EMIT *E, int rd, int rn, uint16_t imm12) { A64Emit(E, 0x91000000U | (((uint32_t)(imm12&0xFFF))<<10) | ((rn&31)<<5) | (rd&31)); }
static inline void A64SubImm64(ARM64_EMIT *E, int rd, int rn, uint16_t imm12) { A64Emit(E, 0xD1000000U | (((uint32_t)(imm12&0xFFF))<<10) | ((rn&31)<<5) | (rd&31)); }
static inline void A64Cbz64(ARM64_EMIT *E, int rt, int32_t i19)               { A64Emit(E, 0xB4000000U | (((uint32_t)i19 & 0x7FFFFU) << 5) | (rt & 31)); }
static inline void A64Cbnz64(ARM64_EMIT *E, int rt, int32_t i19)              { A64Emit(E, 0xB5000000U | (((uint32_t)i19 & 0x7FFFFU) << 5) | (rt & 31)); }
static inline void A64Stp64(ARM64_EMIT *E, int rt, int rt2, int rn, int32_t offBytes) { A64Emit(E, 0xA9000000U | (((uint32_t)((offBytes>>3)&0x7F))<<15) | ((rt2&31)<<10) | ((rn&31)<<5) | (rt&31)); }
static inline void A64Ldp64(ARM64_EMIT *E, int rt, int rt2, int rn, int32_t offBytes) { A64Emit(E, 0xA9400000U | (((uint32_t)((offBytes>>3)&0x7F))<<15) | ((rt2&31)<<10) | ((rn&31)<<5) | (rt&31)); }
static inline void A64StpD(ARM64_EMIT *E, int dt, int dt2, int rn, int32_t offBytes)  { A64Emit(E, 0x6D000000U | (((uint32_t)((offBytes>>3)&0x7F))<<15) | ((dt2&31)<<10) | ((rn&31)<<5) | (dt&31)); }
static inline void A64LdpD(ARM64_EMIT *E, int dt, int dt2, int rn, int32_t offBytes)  { A64Emit(E, 0x6D400000U | (((uint32_t)((offBytes>>3)&0x7F))<<15) | ((dt2&31)<<10) | ((rn&31)<<5) | (dt&31)); }
static inline void A64LdrD(ARM64_EMIT *E, int dt, int rn, uint16_t offBytes)          { A64Emit(E, 0xFD400000U | ((((uint32_t)(offBytes>>3))&0xFFF)<<10) | ((rn&31)<<5) | (dt&31)); }
static inline void A64StrD(ARM64_EMIT *E, int dt, int rn, uint16_t offBytes)          { A64Emit(E, 0xFD000000U | ((((uint32_t)(offBytes>>3))&0xFFF)<<10) | ((rn&31)<<5) | (dt&31)); }
static inline void A64LdpQPost(ARM64_EMIT *E, int qt, int qt2, int rn, int32_t offBytes) { A64Emit(E, 0xACC00000U | (((uint32_t)((offBytes>>4)&0x7F))<<15) | ((qt2&31)<<10) | ((rn&31)<<5) | (qt&31)); }
static inline void A64StpQPost(ARM64_EMIT *E, int qt, int qt2, int rn, int32_t offBytes) { A64Emit(E, 0xAC800000U | (((uint32_t)((offBytes>>4)&0x7F))<<15) | ((qt2&31)<<10) | ((rn&31)<<5) | (qt&31)); }
static inline void A64Ldr32Post(ARM64_EMIT *E, int rt, int rn, int32_t simm9)         { A64Emit(E, 0xB8400400U | (((uint32_t)simm9 & 0x1FFU) << 12) | ((rn&31)<<5) | (rt&31)); }
static inline void A64Str32Post(ARM64_EMIT *E, int rt, int rn, int32_t simm9)         { A64Emit(E, 0xB8000400U | (((uint32_t)simm9 & 0x1FFU) << 12) | ((rn&31)<<5) | (rt&31)); }
static inline void A64NeonSub8B(ARM64_EMIT *E, int vd, int vn, int vm)  { A64Emit(E, 0x2E208400U | ((vm&31)<<16) | ((vn&31)<<5) | (vd&31)); }
static inline void A64NeonSub4H(ARM64_EMIT *E, int vd, int vn, int vm)  { A64Emit(E, 0x2E608400U | ((vm&31)<<16) | ((vn&31)<<5) | (vd&31)); }
static inline void A64NeonSub2S(ARM64_EMIT *E, int vd, int vn, int vm)  { A64Emit(E, 0x2EA08400U | ((vm&31)<<16) | ((vn&31)<<5) | (vd&31)); }
static inline void A64NeonAnd8B(ARM64_EMIT *E, int vd, int vn, int vm)  { A64Emit(E, 0x0E201C00U | ((vm&31)<<16) | ((vn&31)<<5) | (vd&31)); }
static inline void A64NeonBic8B(ARM64_EMIT *E, int vd, int vn, int vm)  { A64Emit(E, 0x0E601C00U | ((vm&31)<<16) | ((vn&31)<<5) | (vd&31)); }
static inline void A64NeonOrr8B(ARM64_EMIT *E, int vd, int vn, int vm)  { A64Emit(E, 0x0EA01C00U | ((vm&31)<<16) | ((vn&31)<<5) | (vd&31)); }
static inline void A64NeonEor8B(ARM64_EMIT *E, int vd, int vn, int vm)  { A64Emit(E, 0x2E201C00U | ((vm&31)<<16) | ((vn&31)<<5) | (vd&31)); }
static inline void A64NeonShl4H(ARM64_EMIT *E, int vd, int vn, uint32_t sh)  { A64Emit(E, 0x0F105400U | (((sh & 15U) << 16)) | ((vn&31)<<5) | (vd&31)); }
static inline void A64NeonUshr4H(ARM64_EMIT *E, int vd, int vn, uint32_t sh) { A64Emit(E, 0x2F100400U | ((((16U - sh) & 15U) << 16)) | ((vn&31)<<5) | (vd&31)); }
static inline void A64NeonShl2S(ARM64_EMIT *E, int vd, int vn, uint32_t sh)  { A64Emit(E, 0x0F205400U | (((sh & 31U) << 16)) | ((vn&31)<<5) | (vd&31)); }
static inline void A64NeonUshr2S(ARM64_EMIT *E, int vd, int vn, uint32_t sh) { A64Emit(E, 0x2F200400U | ((((32U - sh) & 31U) << 16)) | ((vn&31)<<5) | (vd&31)); }
static inline void A64NeonShlD(ARM64_EMIT *E, int vd, int vn, uint32_t sh)   { A64Emit(E, 0x5F405400U | (((sh & 63U) << 16)) | ((vn&31)<<5) | (vd&31)); }
static inline void A64NeonUshrD(ARM64_EMIT *E, int vd, int vn, uint32_t sh)  { A64Emit(E, 0x7F400400U | ((((64U - sh) & 63U) << 16)) | ((vn&31)<<5) | (vd&31)); }
static inline void A64FsubD(ARM64_EMIT *E, int dd, int dn, int dm)           { A64Emit(E, 0x1E603800U | ((dm&31)<<16) | ((dn&31)<<5) | (dd&31)); }
static inline void A64FdivD(ARM64_EMIT *E, int dd, int dn, int dm)           { A64Emit(E, 0x1E601800U | ((dm&31)<<16) | ((dn&31)<<5) | (dd&31)); }
static inline void A64Mul32(ARM64_EMIT *E, int rd, int rn, int rm)  { A64Emit(E, 0x1B007C00U | ((rm&31)<<16) | ((rn&31)<<5) | (rd&31)); }
static inline void A64Clz32(ARM64_EMIT *E, int rd, int rn)          { A64Emit(E, 0x5AC01000U | ((rn&31)<<5) | (rd&31)); }
static inline void A64Rbit32(ARM64_EMIT *E, int rd, int rn)         { A64Emit(E, 0x5AC00000U | ((rn&31)<<5) | (rd&31)); }
static inline void A64Csel32(ARM64_EMIT *E, int rd, int rn, int rm, uint8_t cond) { A64Emit(E, 0x1A800000U | ((rm&31)<<16) | ((cond&15)<<12) | ((rn&31)<<5) | (rd&31)); }

/* Immediate 32-bit constant via MOVZ + MOVK */
static inline void A64MovImm32(ARM64_EMIT *E, int rd, uint32_t imm)
{
    A64Emit(E, 0x52800000U | (((imm & 0xFFFFU) << 5)) | (rd & 31));
    if (imm >> 16)
        A64Emit(E, 0x72A00000U | ((((imm >> 16) & 0xFFFFU) << 5)) | (rd & 31));
}

/* Load / Store (unsigned scaled offset) */
static inline void A64Ldr32(ARM64_EMIT *E, int rt, int rn, uint16_t offBytes) { A64Emit(E, 0xB9400000U | ((((uint32_t)(offBytes>>2))&0xFFF)<<10) | ((rn&31)<<5) | (rt&31)); }
static inline void A64Str32(ARM64_EMIT *E, int rt, int rn, uint16_t offBytes) { A64Emit(E, 0xB9000000U | ((((uint32_t)(offBytes>>2))&0xFFF)<<10) | ((rn&31)<<5) | (rt&31)); }
static inline void A64Ldr64(ARM64_EMIT *E, int rt, int rn, uint16_t offBytes) { A64Emit(E, 0xF9400000U | ((((uint32_t)(offBytes>>3))&0xFFF)<<10) | ((rn&31)<<5) | (rt&31)); }
static inline void A64Str64(ARM64_EMIT *E, int rt, int rn, uint16_t offBytes) { A64Emit(E, 0xF9000000U | ((((uint32_t)(offBytes>>3))&0xFFF)<<10) | ((rn&31)<<5) | (rt&31)); }

/* Control Flow */
static inline void A64B(ARM64_EMIT *E, int32_t imm26)               { A64Emit(E, 0x14000000U | ((uint32_t)imm26 & 0x03FFFFFFU)); }
static inline void A64BCond(ARM64_EMIT *E, uint8_t cc, int32_t i19) { A64Emit(E, 0x54000000U | (((uint32_t)i19 & 0x7FFFFU) << 5) | (cc & 15)); }
static inline void A64Cbz32(ARM64_EMIT *E, int rt, int32_t i19)     { A64Emit(E, 0x34000000U | (((uint32_t)i19 & 0x7FFFFU) << 5) | (rt & 31)); }
static inline void A64Cbnz32(ARM64_EMIT *E, int rt, int32_t i19)    { A64Emit(E, 0x35000000U | (((uint32_t)i19 & 0x7FFFFU) << 5) | (rt & 31)); }
static inline void A64Ret(ARM64_EMIT *E)                            { A64Emit(E, 0xD65F03C0U); }

/* Atomics (LSE LDADDAL / CASAL for x86 LOCK XADD / LOCK CMPXCHG) & RDTSC (CNTVCT_EL0) */
static inline void A64Ldaddal32(ARM64_EMIT *E, int rs, int rt, int rn) { A64Emit(E, 0xB8E00000U | ((rs&31)<<16) | ((rn&31)<<5) | (rt&31)); }
static inline void A64Casal32(ARM64_EMIT *E, int rs, int rt, int rn)   { A64Emit(E, 0x88E0FC00U | ((rs&31)<<16) | ((rn&31)<<5) | (rt&31)); }
static inline void A64MrsCntvct(ARM64_EMIT *E, int rt)                 { A64Emit(E, 0xD53BE040U | (rt & 31)); }
static inline void A64DmbIsh(ARM64_EMIT *E)                            { A64Emit(E, 0xD5033BBFU); }

/* 1-to-1 NEON MMX (64-bit .8B/.4H/.2S) & SSE/SSE2 (128-bit .16B/.4S/.2D) Encoders */
static inline void A64NeonAdd8B(ARM64_EMIT *E, int vd, int vn, int vm)   { A64Emit(E, 0x0E208400U | ((vm&31)<<16) | ((vn&31)<<5) | (vd&31)); } /* PADDB */
static inline void A64NeonAdd4H(ARM64_EMIT *E, int vd, int vn, int vm)   { A64Emit(E, 0x0E608400U | ((vm&31)<<16) | ((vn&31)<<5) | (vd&31)); } /* PADDW */
static inline void A64NeonAdd2S(ARM64_EMIT *E, int vd, int vn, int vm)   { A64Emit(E, 0x0EA08400U | ((vm&31)<<16) | ((vn&31)<<5) | (vd&31)); } /* PADDD */
static inline void A64NeonUqadd8B(ARM64_EMIT *E, int vd, int vn, int vm) { A64Emit(E, 0x2E200C00U | ((vm&31)<<16) | ((vn&31)<<5) | (vd&31)); } /* PADDUSB (1 insn!) */
static inline void A64NeonUqsub8B(ARM64_EMIT *E, int vd, int vn, int vm) { A64Emit(E, 0x2E202C00U | ((vm&31)<<16) | ((vn&31)<<5) | (vd&31)); } /* PSUBUSB (1 insn!) */
static inline void A64NeonCmeq8B(ARM64_EMIT *E, int vd, int vn, int vm)  { A64Emit(E, 0x2E208C00U | ((vm&31)<<16) | ((vn&31)<<5) | (vd&31)); } /* PCMPEQB (1 insn!) */
static inline void A64NeonZip1_8B(ARM64_EMIT *E, int vd, int vn, int vm) { A64Emit(E, 0x0E003800U | ((vm&31)<<16) | ((vn&31)<<5) | (vd&31)); } /* PUNPCKLBW (1 insn!) */
static inline void A64NeonMul4H(ARM64_EMIT *E, int vd, int vn, int vm)   { A64Emit(E, 0x0E609C00U | ((vm&31)<<16) | ((vn&31)<<5) | (vd&31)); } /* PMULLW (1 insn!) */
static inline void A64NeonEor16B(ARM64_EMIT *E, int vd, int vn, int vm)  { A64Emit(E, 0x6E201C00U | ((vm&31)<<16) | ((vn&31)<<5) | (vd&31)); } /* PXOR 128 */

/* Scalar IEEE FP (SSE/SSE2 ADDSS/MULSS/SQRTSS & ADDSD/MULSD/SQRTSD) */
static inline void A64FaddS(ARM64_EMIT *E, int sd, int sn, int sm)  { A64Emit(E, 0x1E202800U | ((sm&31)<<16) | ((sn&31)<<5) | (sd&31)); }
static inline void A64FmulS(ARM64_EMIT *E, int sd, int sn, int sm)  { A64Emit(E, 0x1E200800U | ((sm&31)<<16) | ((sn&31)<<5) | (sd&31)); }
static inline void A64FsqrtS(ARM64_EMIT *E, int sd, int sn)         { A64Emit(E, 0x1E21C000U | ((sn&31)<<5) | (sd&31)); }
static inline void A64FaddD(ARM64_EMIT *E, int dd, int dn, int dm)  { A64Emit(E, 0x1E602800U | ((dm&31)<<16) | ((dn&31)<<5) | (dd&31)); }
static inline void A64FmulD(ARM64_EMIT *E, int dd, int dn, int dm)  { A64Emit(E, 0x1E600800U | ((dm&31)<<16) | ((dn&31)<<5) | (dd&31)); }
static inline void A64FsqrtD(ARM64_EMIT *E, int dd, int dn)         { A64Emit(E, 0x1E61C000U | ((dn&31)<<5) | (dd&31)); }

/* Host memory & I-cache barriers */
static inline void Arm64MemoryBarrier(void)
{
#if defined(__aarch64__) || defined(_M_ARM64)
    __asm__ __volatile__("dmb ish" ::: "memory");
#endif
}

static inline void Arm64Imb(void)
{
#if defined(__aarch64__) || defined(_M_ARM64)
    __asm__ __volatile__("dsb ish; isb" ::: "memory");
#endif
}

#endif /* _ARM64_EMIT_H_ */
