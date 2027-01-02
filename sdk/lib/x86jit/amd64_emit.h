/*
 * PROJECT:     LiberNT Unified x86 DBT Library (sdk/lib/x86jit)
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Portable AMD64 (x86-64) machine-code emitter backend for ntvdm64
 *              (16-bit Real/PM16 + DPMI on x86-64 without VM86).
 *
 * Register convention on AMD64 (Windows x64 ABI callee-saved):
 *   R12 = GuestBase, R13 = DsHost, R14 = SsHost, R15 = Gdp
 *   RBX/RBP/RSI/RDI/R8..R11 = guest GPRs & scratch
 *   Native x86-64 EFLAGS & hardware I-cache self-snoop eliminate software
 *   Lazy-EFLAGS and cross-CPU imb overhead!
 */

#ifndef _AMD64_EMIT_H_
#define _AMD64_EMIT_H_

#pragma once

#include <stdint.h>

enum
{
    X64_RAX = 0,  X64_RCX = 1,  X64_RDX = 2,  X64_RBX = 3,
    X64_RSP = 4,  X64_RBP = 5,  X64_RSI = 6,  X64_RDI = 7,
    X64_R8  = 8,  X64_R9  = 9,  X64_R10 = 10, X64_R11 = 11,
    X64_R12 = 12, X64_R13 = 13, X64_R14 = 14, X64_R15 = 15
};

typedef struct _AMD64_EMIT
{
    uint8_t *Code;
    uint32_t Count;
    uint32_t Capacity;
    int      Overflow;
} AMD64_EMIT;

static inline void X64Emit8(AMD64_EMIT *E, uint8_t b)
{
    if (E->Count < E->Capacity) E->Code[E->Count++] = b;
    else E->Overflow = 1;
}

static inline void X64Emit32(AMD64_EMIT *E, uint32_t v)
{
    X64Emit8(E, (uint8_t)(v & 0xFF));
    X64Emit8(E, (uint8_t)((v >> 8) & 0xFF));
    X64Emit8(E, (uint8_t)((v >> 16) & 0xFF));
    X64Emit8(E, (uint8_t)((v >> 24) & 0xFF));
}

static inline void X64Emit64(AMD64_EMIT *E, uint64_t v)
{
    X64Emit32(E, (uint32_t)(v & 0xFFFFFFFFULL));
    X64Emit32(E, (uint32_t)(v >> 32));
}

static inline void X64EmitRex(AMD64_EMIT *E, int w, int reg, int idx, int rm)
{
    uint8_t rex = 0x40 | (w ? 8 : 0) | ((reg & 8) ? 4 : 0) | ((idx & 8) ? 2 : 0) | ((rm & 8) ? 1 : 0);
    if (rex != 0x40) X64Emit8(E, rex);
}

static inline uint8_t X64ModRM(int mod, int reg, int rm)
{
    return (uint8_t)(((mod & 3) << 6) | ((reg & 7) << 3) | (rm & 7));
}

/* Core GPR moves & arithmetic */
static inline void X64Mov64(AMD64_EMIT *E, int dst, int src)
{
    X64EmitRex(E, 1, src, 0, dst);
    X64Emit8(E, 0x89);
    X64Emit8(E, X64ModRM(3, src, dst));
}

static inline void X64MovImm32(AMD64_EMIT *E, int dst, uint32_t imm)
{
    X64EmitRex(E, 0, 0, 0, dst);
    X64Emit8(E, (uint8_t)(0xB8 + (dst & 7)));
    X64Emit32(E, imm);
}

static inline void X64MovImm64(AMD64_EMIT *E, int dst, uint64_t imm)
{
    X64EmitRex(E, 1, 0, 0, dst);
    X64Emit8(E, (uint8_t)(0xB8 + (dst & 7)));
    X64Emit64(E, imm);
}

/* Load/Store [base + disp32] */
static inline void X64LoadMem32(AMD64_EMIT *E, int dst, int base, int32_t disp)
{
    X64EmitRex(E, 0, dst, 0, base);
    X64Emit8(E, 0x8B);
    X64Emit8(E, X64ModRM(2, dst, base));
    if ((base & 7) == 4) X64Emit8(E, 0x24); /* SIB for RSP/R12 */
    X64Emit32(E, (uint32_t)disp);
}

static inline void X64StoreMem32(AMD64_EMIT *E, int base, int32_t disp, int src)
{
    X64EmitRex(E, 0, src, 0, base);
    X64Emit8(E, 0x89);
    X64Emit8(E, X64ModRM(2, src, base));
    if ((base & 7) == 4) X64Emit8(E, 0x24);
    X64Emit32(E, (uint32_t)disp);
}

static inline void X64LoadMem64(AMD64_EMIT *E, int dst, int base, int32_t disp)
{
    X64EmitRex(E, 1, dst, 0, base);
    X64Emit8(E, 0x8B);
    X64Emit8(E, X64ModRM(2, dst, base));
    if ((base & 7) == 4) X64Emit8(E, 0x24);
    X64Emit32(E, (uint32_t)disp);
}

static inline void X64StoreMem64(AMD64_EMIT *E, int base, int32_t disp, int src)
{
    X64EmitRex(E, 1, src, 0, base);
    X64Emit8(E, 0x89);
    X64Emit8(E, X64ModRM(2, src, base));
    if ((base & 7) == 4) X64Emit8(E, 0x24);
    X64Emit32(E, (uint32_t)disp);
}

/* Native 32-bit ALU (ADD=0x01, OR=0x09, AND=0x21, SUB=0x29, XOR=0x31, CMP=0x39) */
static inline void X64Alu32RR(AMD64_EMIT *E, uint8_t op, int dst, int src)
{
    X64EmitRex(E, 0, src, 0, dst);
    X64Emit8(E, op);
    X64Emit8(E, X64ModRM(3, src, dst));
}

/* Control flow */
static inline void X64JmpRel32(AMD64_EMIT *E, int32_t rel) { X64Emit8(E, 0xE9); X64Emit32(E, (uint32_t)rel); }
static inline void X64JccRel32(AMD64_EMIT *E, uint8_t cc, int32_t rel) { X64Emit8(E, 0x0F); X64Emit8(E, (uint8_t)(0x80 | (cc & 0x0F))); X64Emit32(E, (uint32_t)rel); }
static inline void X64CallRel32(AMD64_EMIT *E, int32_t rel){ X64Emit8(E, 0xE8); X64Emit32(E, (uint32_t)rel); }
static inline void X64Ret(AMD64_EMIT *E)                   { X64Emit8(E, 0xC3); }
static inline void X64Push64(AMD64_EMIT *E, int r)         { X64EmitRex(E, 0, 0, 0, r); X64Emit8(E, (uint8_t)(0x50 + (r & 7))); }
static inline void X64Pop64(AMD64_EMIT *E, int r)          { X64EmitRex(E, 0, 0, 0, r); X64Emit8(E, (uint8_t)(0x58 + (r & 7))); }

/* Direct 1-to-1 MMX, SSE2, Bitmanip, and Hardware EFLAGS pass-through on AMD64 */
static inline void X64MmxRR(AMD64_EMIT *E, uint8_t op2, int dstMm, int srcMm)
{
    X64Emit8(E, 0x0F); X64Emit8(E, op2); X64Emit8(E, X64ModRM(3, dstMm, srcMm));
}
static inline void X64MmxLoad64(AMD64_EMIT *E, int mm, int base, int32_t disp)
{
    X64EmitRex(E, 0, 0, 0, base);
    X64Emit8(E, 0x0F); X64Emit8(E, 0x6F); X64Emit8(E, X64ModRM(2, mm, base));
    if ((base & 7) == 4) X64Emit8(E, 0x24);
    X64Emit32(E, (uint32_t)disp);
}
static inline void X64MmxStore64(AMD64_EMIT *E, int base, int32_t disp, int mm)
{
    X64EmitRex(E, 0, 0, 0, base);
    X64Emit8(E, 0x0F); X64Emit8(E, 0x7F); X64Emit8(E, X64ModRM(2, mm, base));
    if ((base & 7) == 4) X64Emit8(E, 0x24);
    X64Emit32(E, (uint32_t)disp);
}
static inline void X64MmxShiftI(AMD64_EMIT *E, uint8_t op2, int subReg, int mm, uint8_t imm8)
{
    X64Emit8(E, 0x0F); X64Emit8(E, op2); X64Emit8(E, X64ModRM(3, subReg, mm)); X64Emit8(E, imm8);
}
static inline void X64Sse2SdRR(AMD64_EMIT *E, uint8_t op2, int dst, int src)
{
    X64Emit8(E, 0xF2); X64Emit8(E, 0x0F); X64Emit8(E, op2); X64Emit8(E, X64ModRM(3, dst, src));
}
static inline void X64Sse2SdLoad(AMD64_EMIT *E, int xmm, int base, int32_t disp)
{
    X64Emit8(E, 0xF2); X64EmitRex(E, 0, xmm, 0, base);
    X64Emit8(E, 0x0F); X64Emit8(E, 0x10); X64Emit8(E, X64ModRM(2, xmm, base));
    if ((base & 7) == 4) X64Emit8(E, 0x24);
    X64Emit32(E, (uint32_t)disp);
}
static inline void X64Sse2SdStore(AMD64_EMIT *E, int base, int32_t disp, int xmm)
{
    X64Emit8(E, 0xF2); X64EmitRex(E, 0, xmm, 0, base);
    X64Emit8(E, 0x0F); X64Emit8(E, 0x11); X64Emit8(E, X64ModRM(2, xmm, base));
    if ((base & 7) == 4) X64Emit8(E, 0x24);
    X64Emit32(E, (uint32_t)disp);
}
static inline void X64TwoByte32RR(AMD64_EMIT *E, uint8_t op2, int dst, int src)
{
    X64EmitRex(E, 0, dst, 0, src);
    X64Emit8(E, 0x0F); X64Emit8(E, op2); X64Emit8(E, X64ModRM(3, dst, src));
}
static inline void X64Inc32(AMD64_EMIT *E, int r) { X64EmitRex(E, 0, 0, 0, r); X64Emit8(E, 0xFF); X64Emit8(E, X64ModRM(3, 0, r)); }
static inline void X64Dec32(AMD64_EMIT *E, int r) { X64EmitRex(E, 0, 0, 0, r); X64Emit8(E, 0xFF); X64Emit8(E, X64ModRM(3, 1, r)); }
static inline void X64Add64(AMD64_EMIT *E, int dst, int src) { X64EmitRex(E, 1, src, 0, dst); X64Emit8(E, 0x01); X64Emit8(E, X64ModRM(3, src, dst)); }
static inline void X64AddImm64(AMD64_EMIT *E, int dst, int32_t imm32) { X64EmitRex(E, 1, 0, 0, dst); X64Emit8(E, 0x81); X64Emit8(E, X64ModRM(3, 0, dst)); X64Emit32(E, (uint32_t)imm32); }
static inline void X64SubImm64(AMD64_EMIT *E, int dst, int32_t imm32) { X64EmitRex(E, 1, 0, 0, dst); X64Emit8(E, 0x81); X64Emit8(E, X64ModRM(3, 5, dst)); X64Emit32(E, (uint32_t)imm32); }
static inline void X64Mov32(AMD64_EMIT *E, int dst, int src) { X64EmitRex(E, 0, src, 0, dst); X64Emit8(E, 0x89); X64Emit8(E, X64ModRM(3, src, dst)); }
static inline void X64Pushfq(AMD64_EMIT *E) { X64Emit8(E, 0x9C); }
static inline void X64Popfq(AMD64_EMIT *E)  { X64Emit8(E, 0x9D); }
static inline void X64Cld(AMD64_EMIT *E)    { X64Emit8(E, 0xFC); }
static inline void X64RepMovsd(AMD64_EMIT *E) { X64Emit8(E, 0xF3); X64Emit8(E, 0xA5); }
static inline void X64Emms(AMD64_EMIT *E)   { X64Emit8(E, 0x0F); X64Emit8(E, 0x77); }
static inline void X64Rdtsc(AMD64_EMIT *E)  { X64Emit8(E, 0x0F); X64Emit8(E, 0x31); }

/* Host memory & I-cache barriers (x86-64 has hardware I-cache self-snoop) */
static inline void Amd64MemoryBarrier(void)
{
#if defined(__x86_64__) || defined(_M_AMD64)
    __asm__ __volatile__("mfence" ::: "memory");
#endif
}

static inline void Amd64Imb(void)
{
    /* No-op on x86-64: coherent instruction cache */
}

#endif /* _AMD64_EMIT_H_ */
