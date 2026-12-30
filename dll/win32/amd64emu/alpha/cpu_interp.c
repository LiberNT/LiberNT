/*
 * PROJECT:     LiberNT AMD64 emulation host (Alpha64)
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Portable x86-64 (AMD64 + SSE/SSE2/SSSE3/SSE4.1/SSE4.2) CPU core for Alpha64
 */

#include "../amd64emu.h"
#include "jit.h"
#include <math.h>
#include <string.h>

/* EFLAGS bits */
#define CF_BIT 0x0001u
#define PF_BIT 0x0004u
#define AF_BIT 0x0010u
#define ZF_BIT 0x0040u
#define SF_BIT 0x0080u
#define TF_BIT 0x0100u
#define IF_BIT 0x0200u
#define DF_BIT 0x0400u
#define OF_BIT 0x0800u

typedef union _EMU_XMM
{
    UCHAR  u8[16];
    CHAR   i8[16];
    USHORT u16[8];
    SHORT  i16[8];
    ULONG  u32[4];
    LONG   i32[4];
    ULONG64 u64[2];
    LONG64  i64[2];
    float  f32[4];
    double f64[2];
} EMU_XMM;

typedef struct _EMU_CPU
{
    EMU_REGISTERS Regs;
    EMU_XMM Xmm[16];
    ULONG EFlags;
    ULONG MxCsr;
    USHORT Fcw;
    USHORT Fsw;
    USHORT Ftw;
    int FpTop;
    double St[8];
    PVOID Owner;
    PVOID GuestTeb;
    ULONG64 Frame;
    ULONG64 InsnRip;
    volatile LONG ParkRequested;
    BOOLEAN InRunLoop;
    ULONG64 RunLoopJump[EMU_JUMP_BUFFER_SIZE];
    EMU_JIT_L1_ENTRY *JitL1;
    ULONG JitEpoch;
    ULONG LazyOp;
    ULONG LazySz;
    ULONG64 LazyRes;
    ULONG64 LazyA;
    ULONG64 LazyB;
} EMU_CPU;

static volatile LONG Emu128Lock;
static volatile LONG EmuTerminating;
volatile LONG EmuTraceWorker = 0;
volatile LONG EmuStartedThreads = 0;

static const UCHAR ParityTable[256] =
{
    1,0,0,1,0,1,1,0,0,1,1,0,1,0,0,1,0,1,1,0,1,0,0,1,1,0,0,1,0,1,1,0,
    0,1,1,0,1,0,0,1,1,0,0,1,0,1,1,0,1,0,0,1,0,1,1,0,0,1,1,0,1,0,0,1,
    0,1,1,0,1,0,0,1,1,0,0,1,0,1,1,0,1,0,0,1,0,1,1,0,0,1,1,0,1,0,0,1,
    1,0,0,1,0,1,1,0,0,1,1,0,1,0,0,1,0,1,1,0,1,0,0,1,1,0,0,1,0,1,1,0,
    0,1,1,0,1,0,0,1,1,0,0,1,0,1,1,0,1,0,0,1,0,1,1,0,0,1,1,0,1,0,0,1,
    1,0,0,1,0,1,1,0,0,1,1,0,1,0,0,1,0,1,1,0,1,0,0,1,1,0,0,1,0,1,1,0,
    1,0,0,1,0,1,1,0,0,1,1,0,1,0,0,1,0,1,1,0,1,0,0,1,1,0,0,1,0,1,1,0,
    0,1,1,0,1,0,0,1,1,0,0,1,0,1,1,0,1,0,0,1,0,1,1,0,0,1,1,0,1,0,0,1
};

/* --- Safe unaligned memory helpers (Alpha64 requires natural alignment) --- */

static __inline UCHAR ReadU8(ULONG64 Addr)
{
    return *(const volatile UCHAR *)(ULONG_PTR)Addr;
}

static __inline USHORT ReadU16(ULONG64 Addr)
{
    USHORT v;
    memcpy(&v, (const void *)(ULONG_PTR)Addr, 2);
    return v;
}

static __inline ULONG ReadU32(ULONG64 Addr)
{
    ULONG v;
    memcpy(&v, (const void *)(ULONG_PTR)Addr, 4);
    return v;
}

static __inline ULONG64 ReadU64(ULONG64 Addr)
{
    ULONG64 v;
    memcpy(&v, (const void *)(ULONG_PTR)Addr, 8);
    return v;
}

static __inline EMU_XMM ReadXmm(ULONG64 Addr)
{
    EMU_XMM v;
    memcpy(&v, (const void *)(ULONG_PTR)Addr, 16);
    return v;
}

static __inline VOID WriteU8(ULONG64 Addr, UCHAR v)
{
    *(volatile UCHAR *)(ULONG_PTR)Addr = v;
}

static __inline VOID WriteU16(ULONG64 Addr, USHORT v)
{
    memcpy((void *)(ULONG_PTR)Addr, &v, 2);
}

static __inline VOID WriteU32(ULONG64 Addr, ULONG v)
{
    memcpy((void *)(ULONG_PTR)Addr, &v, 4);
}

static __inline VOID WriteU64(ULONG64 Addr, ULONG64 v)
{
    memcpy((void *)(ULONG_PTR)Addr, &v, 8);
}

static __inline VOID WriteXmm(ULONG64 Addr, EMU_XMM v)
{
    memcpy((void *)(ULONG_PTR)Addr, &v, 16);
}

static __inline ULONG64 ReadSized(ULONG64 Addr, int Sz)
{
    switch (Sz)
    {
        case 1: return ReadU8(Addr);
        case 2: return ReadU16(Addr);
        case 4: return ReadU32(Addr);
        default: return ReadU64(Addr);
    }
}

static __inline VOID WriteSized(ULONG64 Addr, int Sz, ULONG64 Val)
{
    switch (Sz)
    {
        case 1: WriteU8(Addr, (UCHAR)Val); break;
        case 2: WriteU16(Addr, (USHORT)Val); break;
        case 4: WriteU32(Addr, (ULONG)Val); break;
        default: WriteU64(Addr, Val); break;
    }
}

/* --- Register accessors --- */

static __inline ULONG64 GetReg8(const EMU_CPU *Cpu, int r, int HasRex)
{
    if (!HasRex && r >= 4 && r <= 7)
        return (Cpu->Regs.Gpr[r - 4] >> 8) & 0xFFu;
    return Cpu->Regs.Gpr[r] & 0xFFu;
}

static __inline VOID SetReg8(EMU_CPU *Cpu, int r, int HasRex, UCHAR v)
{
    if (!HasRex && r >= 4 && r <= 7)
        Cpu->Regs.Gpr[r - 4] = (Cpu->Regs.Gpr[r - 4] & ~0xFF00ULL) | ((ULONG64)v << 8);
    else
        Cpu->Regs.Gpr[r] = (Cpu->Regs.Gpr[r] & ~0xFFULL) | v;
}

static __inline ULONG64 GetReg(const EMU_CPU *Cpu, int r, int Sz, int HasRex)
{
    switch (Sz)
    {
        case 1: return GetReg8(Cpu, r, HasRex);
        case 2: return Cpu->Regs.Gpr[r] & 0xFFFFu;
        case 4: return Cpu->Regs.Gpr[r] & 0xFFFFFFFFULL;
        default: return Cpu->Regs.Gpr[r];
    }
}

static __inline VOID SetReg(EMU_CPU *Cpu, int r, int Sz, int HasRex, ULONG64 v)
{
    switch (Sz)
    {
        case 1: SetReg8(Cpu, r, HasRex, (UCHAR)v); break;
        case 2: Cpu->Regs.Gpr[r] = (Cpu->Regs.Gpr[r] & ~0xFFFFULL) | (v & 0xFFFFu); break;
        case 4: Cpu->Regs.Gpr[r] = (ULONG64)(ULONG)v; break; /* 32-bit write zero-extends to 64! */
        default: Cpu->Regs.Gpr[r] = v; break;
    }
}

static __inline LONG64 SignExt(ULONG64 v, int Sz)
{
    switch (Sz)
    {
        case 1: return (LONG64)(CHAR)v;
        case 2: return (LONG64)(SHORT)v;
        case 4: return (LONG64)(LONG)v;
        default: return (LONG64)v;
    }
}

static __inline ULONG64 MaskSize(ULONG64 v, int Sz)
{
    switch (Sz)
    {
        case 1: return v & 0xFFULL;
        case 2: return v & 0xFFFFULL;
        case 4: return v & 0xFFFFFFFFULL;
        default: return v;
    }
}

/* --- Flags helpers --- */

static __inline VOID SetFlagsSZP(EMU_CPU *Cpu, ULONG64 Res, int Sz)
{
    ULONG64 Mask = (Sz == 1) ? 0xFFULL : (Sz == 2) ? 0xFFFFULL : (Sz == 4) ? 0xFFFFFFFFULL : ~0ULL;
    ULONG64 Sign = (Sz == 1) ? 0x80ULL : (Sz == 2) ? 0x8000ULL : (Sz == 4) ? 0x80000000ULL : 0x8000000000000000ULL;
    ULONG f = Cpu->EFlags & ~(ZF_BIT | SF_BIT | PF_BIT);
    Res &= Mask;
    if (Res == 0) f |= ZF_BIT;
    if (Res & Sign) f |= SF_BIT;
    if (ParityTable[Res & 0xFFu]) f |= PF_BIT;
    Cpu->EFlags = f;
}

static __inline ULONG64 DoAdd(EMU_CPU *Cpu, ULONG64 a, ULONG64 b, int Sz, ULONG CarryIn)
{
    ULONG64 Mask = (Sz == 1) ? 0xFFULL : (Sz == 2) ? 0xFFFFULL : (Sz == 4) ? 0xFFFFFFFFULL : ~0ULL;
    ULONG64 Sign = (Sz == 1) ? 0x80ULL : (Sz == 2) ? 0x8000ULL : (Sz == 4) ? 0x80000000ULL : 0x8000000000000000ULL;
    a &= Mask;
    b &= Mask;
    ULONG64 r = (a + b + CarryIn) & Mask;
    ULONG f = Cpu->EFlags & ~(CF_BIT | OF_BIT | AF_BIT | ZF_BIT | SF_BIT | PF_BIT);
    if (Sz == 8)
    {
        ULONG64 s1 = a + b;
        if (s1 < a || (s1 + CarryIn) < s1) f |= CF_BIT;
    }
    else
    {
        if (a + b + CarryIn > Mask) f |= CF_BIT;
    }
    if (~(a ^ b) & (a ^ r) & Sign) f |= OF_BIT;
    if (((a ^ b ^ r) & 0x10u) != 0) f |= AF_BIT;
    if (r == 0) f |= ZF_BIT;
    if (r & Sign) f |= SF_BIT;
    if (ParityTable[r & 0xFFu]) f |= PF_BIT;
    Cpu->EFlags = f;
    return r;
}

static __inline ULONG64 DoSub(EMU_CPU *Cpu, ULONG64 a, ULONG64 b, int Sz, ULONG BorrowIn)
{
    ULONG64 Mask = (Sz == 1) ? 0xFFULL : (Sz == 2) ? 0xFFFFULL : (Sz == 4) ? 0xFFFFFFFFULL : ~0ULL;
    ULONG64 Sign = (Sz == 1) ? 0x80ULL : (Sz == 2) ? 0x8000ULL : (Sz == 4) ? 0x80000000ULL : 0x8000000000000000ULL;
    a &= Mask;
    b &= Mask;
    ULONG64 r = (a - b - BorrowIn) & Mask;
    ULONG f = Cpu->EFlags & ~(CF_BIT | OF_BIT | AF_BIT | ZF_BIT | SF_BIT | PF_BIT);
    if (a < b || (BorrowIn && a == b)) f |= CF_BIT;
    if ((a ^ b) & (a ^ r) & Sign) f |= OF_BIT;
    if (((a ^ b ^ r) & 0x10u) != 0) f |= AF_BIT;
    if (r == 0) f |= ZF_BIT;
    if (r & Sign) f |= SF_BIT;
    if (ParityTable[r & 0xFFu]) f |= PF_BIT;
    Cpu->EFlags = f;
    return r;
}

static __inline ULONG64 DoLogic(EMU_CPU *Cpu, ULONG64 r, int Sz)
{
    Cpu->EFlags &= ~(CF_BIT | OF_BIT | AF_BIT);
    SetFlagsSZP(Cpu, r, Sz);
    return MaskSize(r, Sz);
}

static __inline BOOLEAN EvalCC(const EMU_CPU *Cpu, int cc)
{
    ULONG f = Cpu->EFlags;
    BOOLEAN res;
    switch (cc & 0xE)
    {
        case 0x0: res = (f & OF_BIT) != 0; break;
        case 0x2: res = (f & CF_BIT) != 0; break;
        case 0x4: res = (f & ZF_BIT) != 0; break;
        case 0x6: res = ((f & CF_BIT) != 0) || ((f & ZF_BIT) != 0); break;
        case 0x8: res = (f & SF_BIT) != 0; break;
        case 0xA: res = (f & PF_BIT) != 0; break;
        case 0xC: res = ((f & SF_BIT) != 0) != ((f & OF_BIT) != 0); break;
        default:  res = ((f & ZF_BIT) != 0) || (((f & SF_BIT) != 0) != ((f & OF_BIT) != 0)); break;
    }
    return (cc & 1) ? !res : res;
}

/* --- Instruction fetch & ModR/M decoding --- */

typedef struct _EMU_DECODE
{
    ULONG64 Rip;
    UCHAR Rex;
    BOOLEAN P66, P67, PF2, PF3, Lock;
    UCHAR Seg; /* 0=none, 0x64=FS, 0x65=GS */
    int Mod, Reg, Rm;
    BOOLEAN IsMem;
    ULONG64 Ea;
    BOOLEAN RipRel;
    LONG RipDisp;
} EMU_DECODE;

static __inline UCHAR FetchU8(EMU_DECODE *D)
{
    UCHAR v = ReadU8(D->Rip);
    D->Rip += 1;
    return v;
}

static __inline USHORT FetchU16(EMU_DECODE *D)
{
    USHORT v = ReadU16(D->Rip);
    D->Rip += 2;
    return v;
}

static __inline ULONG FetchU32(EMU_DECODE *D)
{
    ULONG v = ReadU32(D->Rip);
    D->Rip += 4;
    return v;
}

static __inline ULONG64 FetchU64(EMU_DECODE *D)
{
    ULONG64 v = ReadU64(D->Rip);
    D->Rip += 8;
    return v;
}

static __inline ULONG64 FetchImm(EMU_DECODE *D, int Sz)
{
    switch (Sz)
    {
        case 1: return FetchU8(D);
        case 2: return FetchU16(D);
        case 4: return FetchU32(D);
        default: return (ULONG64)(LONG64)(LONG)FetchU32(D); /* imm32 sign-extended to 64 */
    }
}

static __inline ULONG64 SegBase(const EMU_CPU *Cpu, UCHAR Seg)
{
    if (Seg == 0x65) return (ULONG64)(ULONG_PTR)Cpu->GuestTeb;
    return 0;
}

static VOID DecodeModRm(const EMU_CPU *Cpu, EMU_DECODE *D)
{
    UCHAR m = FetchU8(D);
    int mod = (m >> 6) & 3;
    int reg = ((m >> 3) & 7) | ((D->Rex & 4) ? 8 : 0);
    int rm  = (m & 7) | ((D->Rex & 1) ? 8 : 0);
    D->Mod = mod;
    D->Reg = reg;
    D->Rm  = rm;
    D->RipRel = FALSE;
    if (mod == 3)
    {
        D->IsMem = FALSE;
        D->Ea = 0;
        return;
    }
    D->IsMem = TRUE;
    ULONG64 addr = 0;
    if ((m & 7) == 4) /* SIB */
    {
        UCHAR sib = FetchU8(D);
        int scale = (sib >> 6) & 3;
        int index = ((sib >> 3) & 7) | ((D->Rex & 2) ? 8 : 0);
        int base  = (sib & 7) | ((D->Rex & 1) ? 8 : 0);
        if (base == 5 && mod == 0)
            addr = (ULONG64)(LONG64)(LONG)FetchU32(D);
        else
            addr = Cpu->Regs.Gpr[base];
        if (index != 4) /* RSP/none never indexed */
            addr += Cpu->Regs.Gpr[index] << scale;
    }
    else if ((m & 7) == 5 && mod == 0) /* RIP-relative! */
    {
        D->RipRel = TRUE;
        D->RipDisp = (LONG)FetchU32(D);
        addr = 0; /* finalized after any trailing immediate! */
    }
    else
    {
        addr = Cpu->Regs.Gpr[rm];
    }

    if (mod == 1)
        addr += (ULONG64)(LONG64)(CHAR)FetchU8(D);
    else if (mod == 2)
        addr += (ULONG64)(LONG64)(LONG)FetchU32(D);

    if (D->P67 && !D->RipRel)
        addr = (ULONG)addr;
    D->Ea = addr;
}

static __inline ULONG64 FinalEa(const EMU_CPU *Cpu, const EMU_DECODE *D)
{
    ULONG64 base = D->RipRel ? (D->Rip + (LONG64)D->RipDisp) : D->Ea;
    if (D->P67 && D->RipRel) base = (ULONG)base;
    return base + SegBase(Cpu, D->Seg);
}

static __inline ULONG64 ReadRm(const EMU_CPU *Cpu, const EMU_DECODE *D, int Sz)
{
    if (!D->IsMem) return GetReg(Cpu, D->Rm, Sz, D->Rex != 0);
    return ReadSized(FinalEa(Cpu, D), Sz);
}

static __inline VOID WriteRm(EMU_CPU *Cpu, const EMU_DECODE *D, int Sz, ULONG64 Val)
{
    if (!D->IsMem) SetReg(Cpu, D->Rm, Sz, D->Rex != 0, Val);
    else WriteSized(FinalEa(Cpu, D), Sz, Val);
}

static __inline EMU_XMM ReadXmmRm(const EMU_CPU *Cpu, const EMU_DECODE *D)
{
    if (!D->IsMem) return Cpu->Xmm[D->Rm];
    return ReadXmm(FinalEa(Cpu, D));
}

static __inline VOID WriteXmmRm(EMU_CPU *Cpu, const EMU_DECODE *D, EMU_XMM Val)
{
    if (!D->IsMem) Cpu->Xmm[D->Rm] = Val;
    else WriteXmm(FinalEa(Cpu, D), Val);
}

static __inline VOID Push64(EMU_CPU *Cpu, ULONG64 Val)
{
    Cpu->Regs.Gpr[EmuRsp] -= 8;
    WriteU64(Cpu->Regs.Gpr[EmuRsp], Val);
}

static __inline ULONG64 Pop64(EMU_CPU *Cpu)
{
    ULONG64 Val = ReadU64(Cpu->Regs.Gpr[EmuRsp]);
    Cpu->Regs.Gpr[EmuRsp] += 8;
    return Val;
}

static __inline int OpSize(const EMU_DECODE *D)
{
    if (D->Rex & 8) return 8;
    if (D->P66) return 2;
    return 4;
}

/* --- ALU dispatch --- */

static ULONG64 DoAlu(EMU_CPU *Cpu, int Op, ULONG64 a, ULONG64 b, int Sz)
{
    switch (Op)
    {
        case 0: return DoAdd(Cpu, a, b, Sz, 0);
        case 1: return DoLogic(Cpu, a | b, Sz);
        case 2: return DoAdd(Cpu, a, b, Sz, (Cpu->EFlags & CF_BIT) ? 1u : 0u);
        case 3: return DoSub(Cpu, a, b, Sz, (Cpu->EFlags & CF_BIT) ? 1u : 0u);
        case 4: return DoLogic(Cpu, a & b, Sz);
        case 5: return DoSub(Cpu, a, b, Sz, 0);
        case 6: return DoLogic(Cpu, a ^ b, Sz);
        default: DoSub(Cpu, a, b, Sz, 0); return a; /* CMP */
    }
}

/* --- Shift/Rotate dispatch --- */

static VOID AtomicAluMem(EMU_CPU *Cpu, ULONG64 Addr, int Op, int Sz, ULONG64 Rhs, BOOLEAN KeepCf)
{
    ULONG oldCf = Cpu->EFlags & CF_BIT;
    for (;;)
    {
        ULONG64 cur = ReadSized(Addr, Sz);
        ULONG64 res = DoAlu(Cpu, Op, cur, Rhs, Sz);
        BOOLEAN ok = FALSE;
        if (Sz == 1) { UCHAR e = (UCHAR)cur; ok = __atomic_compare_exchange_n((volatile UCHAR *)(ULONG_PTR)Addr, &e, (UCHAR)res, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); }
        else if (Sz == 2) { USHORT e = (USHORT)cur; ok = __atomic_compare_exchange_n((volatile USHORT *)(ULONG_PTR)Addr, &e, (USHORT)res, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); }
        else if (Sz == 4) { ULONG e = (ULONG)cur; ok = __atomic_compare_exchange_n((volatile ULONG *)(ULONG_PTR)Addr, &e, (ULONG)res, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); }
        else { ULONG64 e = cur; ok = __atomic_compare_exchange_n((volatile ULONG64 *)(ULONG_PTR)Addr, &e, res, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); }
        if (ok)
        {
            if (KeepCf) Cpu->EFlags = (Cpu->EFlags & ~CF_BIT) | oldCf;
            return;
        }
    }
}

static ULONG64 DoShift(EMU_CPU *Cpu, int Op, ULONG64 Val, ULONG Count, int Sz)
{
    int Bits = Sz * 8;
    ULONG MaskC = (Sz == 8) ? 63u : 31u;
    ULONG c = Count & MaskC;
    if (c == 0) return MaskSize(Val, Sz);
    ULONG64 Mask = (Sz == 1) ? 0xFFULL : (Sz == 2) ? 0xFFFFULL : (Sz == 4) ? 0xFFFFFFFFULL : ~0ULL;
    ULONG64 Sign = 1ULL << (Bits - 1);
    ULONG64 v = Val & Mask;
    ULONG64 res = v;
    ULONG cf = (Cpu->EFlags & CF_BIT) ? 1u : 0u;
    ULONG of = (Cpu->EFlags & OF_BIT) ? 1u : 0u;

    switch (Op)
    {
        case 0: /* ROL */
        {
            ULONG r = c % Bits;
            res = r ? (((v << r) | (v >> (Bits - r))) & Mask) : v;
            cf = (ULONG)(res & 1u);
            if (c == 1) of = ((res & Sign) ? 1u : 0u) ^ cf;
            Cpu->EFlags = (Cpu->EFlags & ~(CF_BIT | OF_BIT)) | (cf ? CF_BIT : 0) | (of ? OF_BIT : 0);
            return res;
        }
        case 1: /* ROR */
        {
            ULONG r = c % Bits;
            res = r ? (((v >> r) | (v << (Bits - r))) & Mask) : v;
            cf = (res & Sign) ? 1u : 0u;
            if (c == 1) of = cf ^ (((res >> (Bits - 2)) & 1u) ? 1u : 0u);
            Cpu->EFlags = (Cpu->EFlags & ~(CF_BIT | OF_BIT)) | (cf ? CF_BIT : 0) | (of ? OF_BIT : 0);
            return res;
        }
        case 2: /* RCL */
        {
            ULONG r = c % (Bits + 1);
            for (ULONG i = 0; i < r; ++i)
            {
                ULONG newCf = (res & Sign) ? 1u : 0u;
                res = ((res << 1) | cf) & Mask;
                cf = newCf;
            }
            if (c == 1) of = ((res & Sign) ? 1u : 0u) ^ cf;
            Cpu->EFlags = (Cpu->EFlags & ~(CF_BIT | OF_BIT)) | (cf ? CF_BIT : 0) | (of ? OF_BIT : 0);
            return res;
        }
        case 3: /* RCR */
        {
            ULONG r = c % (Bits + 1);
            if (c == 1) of = ((v & Sign) ? 1u : 0u) ^ cf;
            for (ULONG i = 0; i < r; ++i)
            {
                ULONG newCf = (ULONG)(res & 1u);
                res = (res >> 1) | ((ULONG64)cf << (Bits - 1));
                cf = newCf;
            }
            Cpu->EFlags = (Cpu->EFlags & ~(CF_BIT | OF_BIT)) | (cf ? CF_BIT : 0) | (of ? OF_BIT : 0);
            return res;
        }
        case 4:
        case 6: /* SHL / SAL */
            if (c < (ULONG)Bits)
            {
                cf = (ULONG)((v >> (Bits - c)) & 1u);
                res = (v << c) & Mask;
            }
            else
            {
                cf = (c == (ULONG)Bits) ? (ULONG)(v & 1u) : 0u;
                res = 0;
            }
            if (c == 1) of = ((res & Sign) ? 1u : 0u) ^ cf;
            Cpu->EFlags = (Cpu->EFlags & ~(CF_BIT | OF_BIT)) | (cf ? CF_BIT : 0) | (of ? OF_BIT : 0);
            SetFlagsSZP(Cpu, res, Sz);
            return res;
        case 5: /* SHR */
            if (c < (ULONG)Bits)
            {
                cf = (ULONG)((v >> (c - 1)) & 1u);
                res = v >> c;
            }
            else
            {
                cf = (c == (ULONG)Bits) ? ((v & Sign) ? 1u : 0u) : 0u;
                res = 0;
            }
            if (c == 1) of = (v & Sign) ? 1u : 0u;
            Cpu->EFlags = (Cpu->EFlags & ~(CF_BIT | OF_BIT)) | (cf ? CF_BIT : 0) | (of ? OF_BIT : 0);
            SetFlagsSZP(Cpu, res, Sz);
            return res;
        default: /* SAR */
        {
            LONG64 sv = SignExt(v, Sz);
            if (c < (ULONG)Bits)
            {
                cf = (ULONG)((sv >> (c - 1)) & 1);
                res = ((ULONG64)(sv >> c)) & Mask;
            }
            else
            {
                cf = (sv < 0) ? 1u : 0u;
                res = (sv < 0) ? Mask : 0;
            }
            if (c == 1) of = 0;
            Cpu->EFlags = (Cpu->EFlags & ~(CF_BIT | OF_BIT)) | (cf ? CF_BIT : 0) | (of ? OF_BIT : 0);
            SetFlagsSZP(Cpu, res, Sz);
            return res;
        }
    }
}

/* --- Guest exception helper --- */

static VOID RaiseGuestException(EMU_CPU *Cpu, NTSTATUS Code, ULONG_PTR Info0, ULONG_PTR Info1, ULONG NumParams)
{
    EXCEPTION_RECORD Rec;
    RtlZeroMemory(&Rec, sizeof(Rec));
    Rec.ExceptionCode = Code;
    Rec.ExceptionAddress = (PVOID)(ULONG_PTR)Cpu->InsnRip;
    Rec.NumberParameters = NumParams;
    Rec.ExceptionInformation[0] = Info0;
    Rec.ExceptionInformation[1] = Info1;
    Cpu->Regs.Rip = Cpu->InsnRip;
    if (!NT_SUCCESS(EmuDispatchException((PEMU_THREAD)Cpu->Owner, &Rec)))
        EmuFatal(Code, "unhandled guest exception");
}

/* --- SSE / SSE2 / SSSE3 / SSE4.1 / SSE4.2 helpers --- */

static __inline BOOLEAN EvalFpCmp(double a, double b, UCHAR imm)
{
    int ord = !(isnan(a) || isnan(b));
    switch (imm & 7)
    {
        case 0: return ord && a == b;
        case 1: return ord && a < b;
        case 2: return ord && a <= b;
        case 3: return !ord;
        case 4: return !ord || a != b;
        case 5: return !ord || !(a < b);
        case 6: return !ord || !(a <= b);
        default: return ord;
    }
}

static __inline VOID SetComiFlags(EMU_CPU *Cpu, double a, double b)
{
    ULONG f = Cpu->EFlags & ~(CF_BIT | PF_BIT | ZF_BIT | OF_BIT | SF_BIT | AF_BIT);
    if (isnan(a) || isnan(b)) f |= ZF_BIT | PF_BIT | CF_BIT;
    else if (a == b) f |= ZF_BIT;
    else if (a < b) f |= CF_BIT;
    Cpu->EFlags = f;
}

int * __cdecl _errno(void)
{
    static int EmuErrno = 0;
    return &EmuErrno;
}

static __inline double EmuRint(double x)
{
    double t;
    if (isnan(x) || fabs(x) >= 4503599627370496.0) return x;
    t = (x >= 0.0) ? (x + 4503599627370496.0) - 4503599627370496.0
                   : (x - 4503599627370496.0) + 4503599627370496.0;
    return t;
}

static __inline double RoundByMode(double x, int imm, ULONG mxcsr)
{
    int mode = (imm & 4) ? ((mxcsr >> 13) & 3) : (imm & 3);
    switch (mode)
    {
        case 0: return EmuRint(x);
        case 1: return floor(x);
        case 2: return ceil(x);
        default: return trunc(x);
    }
}

static __inline LONG64 CvtFpToInt(double x, ULONG mxcsr, BOOLEAN Trunc)
{
    if (Trunc) return (LONG64)x;
    return (LONG64)RoundByMode(x, 4, mxcsr);
}

static __inline SHORT SatI16(LONG v) { return (v > 32767) ? 32767 : (v < -32768) ? -32768 : (SHORT)v; }
static __inline CHAR  SatI8(LONG v)  { return (v > 127) ? 127 : (v < -128) ? -128 : (CHAR)v; }
static __inline UCHAR SatU8(LONG v)  { return (v > 255) ? 255 : (v < 0) ? 0 : (UCHAR)v; }
static __inline USHORT SatU16(LONG v){ return (v > 65535) ? 65535 : (v < 0) ? 0 : (USHORT)v; }

/* --- Two-byte 0F 38 / 0F 3A (SSSE3 / SSE4.1 / SSE4.2) --- */

static BOOLEAN Exec0F38(EMU_CPU *Cpu, EMU_DECODE *D)
{
    UCHAR op = FetchU8(D);
    DecodeModRm(Cpu, D);
    if (op == 0xF0 || op == 0xF1) /* CRC32 (F2 0F 38 F0/F1) or MOVBE */
    {
        if (D->PF2)
        {
            ULONG crc = (ULONG)GetReg(Cpu, D->Reg, 4, 1);
            int sz = (op == 0xF0) ? 1 : OpSize(D);
            ULONG64 v = ReadRm(Cpu, D, sz);
            for (int i = 0; i < sz; ++i)
            {
                crc ^= (UCHAR)(v >> (i * 8));
                for (int b = 0; b < 8; ++b)
                    crc = (crc & 1) ? ((crc >> 1) ^ 0x82F63B78u) : (crc >> 1);
            }
            SetReg(Cpu, D->Reg, 4, 1, crc);
            return TRUE;
        }
        else if (D->IsMem) /* MOVBE */
        {
            int sz = OpSize(D);
            if (op == 0xF0)
            {
                ULONG64 v = ReadRm(Cpu, D, sz);
                if (sz == 2) v = __builtin_bswap16((USHORT)v);
                else if (sz == 4) v = __builtin_bswap32((ULONG)v);
                else v = __builtin_bswap64(v);
                SetReg(Cpu, D->Reg, sz, 1, v);
            }
            else
            {
                ULONG64 v = GetReg(Cpu, D->Reg, sz, 1);
                if (sz == 2) v = __builtin_bswap16((USHORT)v);
                else if (sz == 4) v = __builtin_bswap32((ULONG)v);
                else v = __builtin_bswap64(v);
                WriteRm(Cpu, D, sz, v);
            }
            return TRUE;
        }
    }

    EMU_XMM dst = Cpu->Xmm[D->Reg];
    EMU_XMM src = ReadXmmRm(Cpu, D);
    EMU_XMM res;
    RtlZeroMemory(&res, sizeof(res));

    switch (op)
    {
        case 0x00: /* PSHUFB */
            for (int i = 0; i < 16; ++i)
                res.u8[i] = (src.u8[i] & 0x80) ? 0 : dst.u8[src.u8[i] & 0x0F];
            Cpu->Xmm[D->Reg] = res;
            return TRUE;
        case 0x01: /* PHADDW */
            for (int i = 0; i < 4; ++i) { res.i16[i] = dst.i16[2*i] + dst.i16[2*i+1]; res.i16[i+4] = src.i16[2*i] + src.i16[2*i+1]; }
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x02: /* PHADDD */
            for (int i = 0; i < 2; ++i) { res.i32[i] = dst.i32[2*i] + dst.i32[2*i+1]; res.i32[i+2] = src.i32[2*i] + src.i32[2*i+1]; }
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x04: /* PMADDUBSW */
            for (int i = 0; i < 8; ++i)
                res.i16[i] = SatI16((LONG)dst.u8[2*i]*src.i8[2*i] + (LONG)dst.u8[2*i+1]*src.i8[2*i+1]);
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x0B: /* PMULHRSW */
            for (int i = 0; i < 8; ++i)
                res.i16[i] = (SHORT)((((LONG)dst.i16[i] * src.i16[i]) + 0x4000) >> 15);
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x10: /* PBLENDVB (XMM0 mask) */
            for (int i = 0; i < 16; ++i) res.u8[i] = (Cpu->Xmm[0].u8[i] & 0x80) ? src.u8[i] : dst.u8[i];
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x14: /* BLENDVPS */
            for (int i = 0; i < 4; ++i) res.u32[i] = (Cpu->Xmm[0].u32[i] & 0x80000000u) ? src.u32[i] : dst.u32[i];
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x15: /* BLENDVPD */
            for (int i = 0; i < 2; ++i) res.u64[i] = (Cpu->Xmm[0].u64[i] & 0x8000000000000000ULL) ? src.u64[i] : dst.u64[i];
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x17: /* PTEST */
        {
            ULONG64 z = (dst.u64[0] & src.u64[0]) | (dst.u64[1] & src.u64[1]);
            ULONG64 c = (~dst.u64[0] & src.u64[0]) | (~dst.u64[1] & src.u64[1]);
            ULONG f = Cpu->EFlags & ~(ZF_BIT | CF_BIT | OF_BIT | SF_BIT | AF_BIT | PF_BIT);
            if (z == 0) f |= ZF_BIT;
            if (c == 0) f |= CF_BIT;
            Cpu->EFlags = f;
            return TRUE;
        }
        case 0x1C: /* PABSB */
            for (int i = 0; i < 16; ++i) res.u8[i] = (UCHAR)(src.i8[i] < 0 ? -src.i8[i] : src.i8[i]);
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x1D: /* PABSW */
            for (int i = 0; i < 8; ++i) res.u16[i] = (USHORT)(src.i16[i] < 0 ? -src.i16[i] : src.i16[i]);
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x1E: /* PABSD */
            for (int i = 0; i < 4; ++i) res.u32[i] = (ULONG)(src.i32[i] < 0 ? -(LONG64)src.i32[i] : src.i32[i]);
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x20: /* PMOVSXBW */
            for (int i = 0; i < 8; ++i) res.i16[i] = src.i8[i];
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x21: /* PMOVSXBD */
            for (int i = 0; i < 4; ++i) res.i32[i] = src.i8[i];
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x22: /* PMOVSXBQ */
            for (int i = 0; i < 2; ++i) res.i64[i] = src.i8[i];
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x23: /* PMOVSXWD */
            for (int i = 0; i < 4; ++i) res.i32[i] = src.i16[i];
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x24: /* PMOVSXWQ */
            for (int i = 0; i < 2; ++i) res.i64[i] = src.i16[i];
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x25: /* PMOVSXDQ */
            for (int i = 0; i < 2; ++i) res.i64[i] = src.i32[i];
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x28: /* PMULDQ */
            for (int i = 0; i < 2; ++i) res.i64[i] = (LONG64)dst.i32[2*i] * (LONG64)src.i32[2*i];
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x29: /* PCMPEQQ */
            for (int i = 0; i < 2; ++i) res.u64[i] = (dst.u64[i] == src.u64[i]) ? ~0ULL : 0ULL;
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x2A: /* MOVNTDQA */
            Cpu->Xmm[D->Reg] = src; return TRUE;
        case 0x2B: /* PACKUSDW */
            for (int i = 0; i < 4; ++i) { res.u16[i] = SatU16(dst.i32[i]); res.u16[i+4] = SatU16(src.i32[i]); }
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x30: /* PMOVZXBW */
            for (int i = 0; i < 8; ++i) res.u16[i] = src.u8[i];
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x31: /* PMOVZXBD */
            for (int i = 0; i < 4; ++i) res.u32[i] = src.u8[i];
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x32: /* PMOVZXBQ */
            for (int i = 0; i < 2; ++i) res.u64[i] = src.u8[i];
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x33: /* PMOVZXWD */
            for (int i = 0; i < 4; ++i) res.u32[i] = src.u16[i];
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x34: /* PMOVZXWQ */
            for (int i = 0; i < 2; ++i) res.u64[i] = src.u16[i];
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x35: /* PMOVZXDQ */
            for (int i = 0; i < 2; ++i) res.u64[i] = src.u32[i];
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x37: /* PCMPGTQ */
            for (int i = 0; i < 2; ++i) res.u64[i] = (dst.i64[i] > src.i64[i]) ? ~0ULL : 0ULL;
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x38: /* PMINSB */
            for (int i = 0; i < 16; ++i) res.i8[i] = dst.i8[i] < src.i8[i] ? dst.i8[i] : src.i8[i];
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x39: /* PMINSD */
            for (int i = 0; i < 4; ++i) res.i32[i] = dst.i32[i] < src.i32[i] ? dst.i32[i] : src.i32[i];
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x3A: /* PMINUW */
            for (int i = 0; i < 8; ++i) res.u16[i] = dst.u16[i] < src.u16[i] ? dst.u16[i] : src.u16[i];
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x3B: /* PMINUD */
            for (int i = 0; i < 4; ++i) res.u32[i] = dst.u32[i] < src.u32[i] ? dst.u32[i] : src.u32[i];
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x3C: /* PMAXSB */
            for (int i = 0; i < 16; ++i) res.i8[i] = dst.i8[i] > src.i8[i] ? dst.i8[i] : src.i8[i];
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x3D: /* PMAXSD */
            for (int i = 0; i < 4; ++i) res.i32[i] = dst.i32[i] > src.i32[i] ? dst.i32[i] : src.i32[i];
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x3E: /* PMAXUW */
            for (int i = 0; i < 8; ++i) res.u16[i] = dst.u16[i] > src.u16[i] ? dst.u16[i] : src.u16[i];
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x3F: /* PMAXUD */
            for (int i = 0; i < 4; ++i) res.u32[i] = dst.u32[i] > src.u32[i] ? dst.u32[i] : src.u32[i];
            Cpu->Xmm[D->Reg] = res; return TRUE;
        case 0x40: /* PMULLD */
            for (int i = 0; i < 4; ++i) res.u32[i] = dst.u32[i] * src.u32[i];
            Cpu->Xmm[D->Reg] = res; return TRUE;
        default:
            return FALSE;
    }
}

static BOOLEAN Exec0F3A(EMU_CPU *Cpu, EMU_DECODE *D)
{
    UCHAR op = FetchU8(D);
    DecodeModRm(Cpu, D);
    UCHAR imm = FetchU8(D);
    EMU_XMM dst = Cpu->Xmm[D->Reg];
    EMU_XMM res;
    RtlZeroMemory(&res, sizeof(res));

    switch (op)
    {
        case 0x08: /* ROUNDPS */
        {
            EMU_XMM src = ReadXmmRm(Cpu, D);
            for (int i = 0; i < 4; ++i) res.f32[i] = (float)RoundByMode(src.f32[i], imm, Cpu->MxCsr);
            Cpu->Xmm[D->Reg] = res; return TRUE;
        }
        case 0x09: /* ROUNDPD */
        {
            EMU_XMM src = ReadXmmRm(Cpu, D);
            for (int i = 0; i < 2; ++i) res.f64[i] = RoundByMode(src.f64[i], imm, Cpu->MxCsr);
            Cpu->Xmm[D->Reg] = res; return TRUE;
        }
        case 0x0A: /* ROUNDSS */
        {
            float v = D->IsMem ? *(const float *)(ULONG_PTR)FinalEa(Cpu, D) : Cpu->Xmm[D->Rm].f32[0];
            dst.f32[0] = (float)RoundByMode(v, imm, Cpu->MxCsr);
            Cpu->Xmm[D->Reg] = dst; return TRUE;
        }
        case 0x0B: /* ROUNDSD */
        {
            double v = D->IsMem ? *(const double *)(ULONG_PTR)FinalEa(Cpu, D) : Cpu->Xmm[D->Rm].f64[0];
            dst.f64[0] = RoundByMode(v, imm, Cpu->MxCsr);
            Cpu->Xmm[D->Reg] = dst; return TRUE;
        }
        case 0x0C: /* BLENDPS */
        {
            EMU_XMM src = ReadXmmRm(Cpu, D);
            for (int i = 0; i < 4; ++i) res.u32[i] = (imm & (1 << i)) ? src.u32[i] : dst.u32[i];
            Cpu->Xmm[D->Reg] = res; return TRUE;
        }
        case 0x0D: /* BLENDPD */
        {
            EMU_XMM src = ReadXmmRm(Cpu, D);
            for (int i = 0; i < 2; ++i) res.u64[i] = (imm & (1 << i)) ? src.u64[i] : dst.u64[i];
            Cpu->Xmm[D->Reg] = res; return TRUE;
        }
        case 0x0E: /* PBLENDW */
        {
            EMU_XMM src = ReadXmmRm(Cpu, D);
            for (int i = 0; i < 8; ++i) res.u16[i] = (imm & (1 << i)) ? src.u16[i] : dst.u16[i];
            Cpu->Xmm[D->Reg] = res; return TRUE;
        }
        case 0x0F: /* PALIGNR */
        {
            EMU_XMM src = ReadXmmRm(Cpu, D);
            UCHAR tmp[32];
            memcpy(tmp, src.u8, 16);
            memcpy(tmp + 16, dst.u8, 16);
            for (int i = 0; i < 16; ++i)
                res.u8[i] = (i + imm < 32) ? tmp[i + imm] : 0;
            Cpu->Xmm[D->Reg] = res; return TRUE;
        }
        case 0x14: /* PEXTRB */
            WriteRm(Cpu, D, D->IsMem ? 1 : 4, dst.u8[imm & 15]);
            return TRUE;
        case 0x15: /* PEXTRW */
            WriteRm(Cpu, D, D->IsMem ? 2 : 4, dst.u16[imm & 7]);
            return TRUE;
        case 0x16: /* PEXTRD / PEXTRQ */
            if (D->Rex & 8) WriteRm(Cpu, D, 8, dst.u64[imm & 1]);
            else WriteRm(Cpu, D, 4, dst.u32[imm & 3]);
            return TRUE;
        case 0x17: /* EXTRACTPS */
            WriteRm(Cpu, D, 4, dst.u32[imm & 3]);
            return TRUE;
        case 0x20: /* PINSRB */
            dst.u8[imm & 15] = (UCHAR)ReadRm(Cpu, D, 1);
            Cpu->Xmm[D->Reg] = dst; return TRUE;
        case 0x21: /* INSERTPS */
        {
            ULONG s = D->IsMem ? ReadU32(FinalEa(Cpu, D)) : Cpu->Xmm[D->Rm].u32[(imm >> 6) & 3];
            dst.u32[(imm >> 4) & 3] = s;
            for (int i = 0; i < 4; ++i) if (imm & (1 << i)) dst.u32[i] = 0;
            Cpu->Xmm[D->Reg] = dst; return TRUE;
        }
        case 0x22: /* PINSRD / PINSRQ */
            if (D->Rex & 8) dst.u64[imm & 1] = ReadRm(Cpu, D, 8);
            else dst.u32[imm & 3] = (ULONG)ReadRm(Cpu, D, 4);
            Cpu->Xmm[D->Reg] = dst; return TRUE;
        case 0x61: /* PCMPESTRI */
        case 0x63: /* PCMPISTRI */
        {
            EMU_XMM src = ReadXmmRm(Cpu, D);
            int is16 = (imm & 1) != 0;
            int count = is16 ? 8 : 16;
            int lenA = 0, lenB = 0;
            if (op == 0x63) /* implicit null-terminated */
            {
                while (lenA < count && (is16 ? dst.u16[lenA] : dst.u8[lenA]) != 0) lenA++;
                while (lenB < count && (is16 ? src.u16[lenB] : src.u8[lenB]) != 0) lenB++;
            }
            else
            {
                LONG a = (LONG)Cpu->Regs.Gpr[EmuRax];
                LONG b = (LONG)Cpu->Regs.Gpr[EmuRdx];
                if (a < 0) a = -a;
                if (b < 0) b = -b;
                lenA = a > count ? count : a;
                lenB = b > count ? count : b;
            }
            ULONG resMask = 0;
            int agg = (imm >> 2) & 3;
            for (int j = 0; j < count; ++j)
            {
                BOOLEAN bValid = j < lenB;
                BOOLEAN match = FALSE;
                ULONG bv = is16 ? src.u16[j] : src.u8[j];
                if (agg == 0) /* equal any */
                {
                    if (bValid)
                        for (int i = 0; i < lenA; ++i)
                            if ((is16 ? dst.u16[i] : dst.u8[i]) == bv) { match = TRUE; break; }
                }
                else if (agg == 1) /* ranges */
                {
                    if (bValid)
                        for (int i = 0; i + 1 < lenA; i += 2)
                        {
                            ULONG lo = is16 ? dst.u16[i] : dst.u8[i];
                            ULONG hi = is16 ? dst.u16[i+1] : dst.u8[i+1];
                            if (bv >= lo && bv <= hi) { match = TRUE; break; }
                        }
                }
                else if (agg == 2) /* equal each */
                {
                    BOOLEAN aValid = j < lenA;
                    if (!aValid && !bValid) match = TRUE;
                    else if (aValid && bValid) match = ((is16 ? dst.u16[j] : dst.u8[j]) == bv);
                }
                else /* equal ordered */
                {
                    match = TRUE;
                    for (int i = 0; i < lenA; ++i)
                    {
                        if (j + i >= count) break;
                        if (j + i >= lenB || (is16 ? dst.u16[i] : dst.u8[i]) != (is16 ? src.u16[j+i] : src.u8[j+i]))
                        { match = FALSE; break; }
                    }
                }
                if (match) resMask |= (1u << j);
            }
            int pol = (imm >> 4) & 3;
            ULONG fullMask = (1u << count) - 1u;
            if (pol == 1) resMask = (~resMask) & fullMask;
            else if (pol == 3) resMask = (~resMask) & ((lenB < count) ? ((1u << lenB) - 1u) : fullMask);

            int idx = count;
            if (resMask != 0)
            {
                if (imm & 0x40) /* MSB */
                {
                    for (int k = count - 1; k >= 0; --k) if (resMask & (1u << k)) { idx = k; break; }
                }
                else /* LSB */
                {
                    for (int k = 0; k < count; ++k) if (resMask & (1u << k)) { idx = k; break; }
                }
            }
            Cpu->Regs.Gpr[EmuRcx] = (ULONG64)idx;
            ULONG f = Cpu->EFlags & ~(CF_BIT | ZF_BIT | SF_BIT | OF_BIT | AF_BIT | PF_BIT);
            if (resMask != 0) f |= CF_BIT;
            if (lenB < count) f |= ZF_BIT;
            if (lenA < count) f |= SF_BIT;
            if (resMask & 1u) f |= OF_BIT;
            Cpu->EFlags = f;
            return TRUE;
        }
        default:
            return FALSE;
    }
}

/* --- Two-byte 0F xx instructions --- */

static BOOLEAN Exec0F(EMU_CPU *Cpu, EMU_DECODE *D)
{
    UCHAR op = FetchU8(D);
    int sz = OpSize(D);

    /* Jcc rel32 (0F 80..8F) */
    if ((op & 0xF0) == 0x80)
    {
        LONG disp = (LONG)FetchU32(D);
        if (EvalCC(Cpu, op & 0xF))
            D->Rip += (LONG64)disp;
        return TRUE;
    }

    /* CMOVcc (0F 40..4F) */
    if ((op & 0xF0) == 0x40)
    {
        DecodeModRm(Cpu, D);
        ULONG64 v = ReadRm(Cpu, D, sz);
        if (EvalCC(Cpu, op & 0xF))
            SetReg(Cpu, D->Reg, sz, 1, v);
        else if (sz == 4)
            Cpu->Regs.Gpr[D->Reg] = (ULONG64)(ULONG)Cpu->Regs.Gpr[D->Reg]; /* zero-extend upper 32 even on false! */
        return TRUE;
    }

    /* SETcc (0F 90..9F) */
    if ((op & 0xF0) == 0x90)
    {
        DecodeModRm(Cpu, D);
        WriteRm(Cpu, D, 1, EvalCC(Cpu, op & 0xF) ? 1 : 0);
        return TRUE;
    }

    /* BSWAP (0F C8..CF) */
    if ((op & 0xF8) == 0xC8)
    {
        int r = (op & 7) | ((D->Rex & 1) ? 8 : 0);
        if (D->Rex & 8) Cpu->Regs.Gpr[r] = __builtin_bswap64(Cpu->Regs.Gpr[r]);
        else Cpu->Regs.Gpr[r] = (ULONG64)__builtin_bswap32((ULONG)Cpu->Regs.Gpr[r]);
        return TRUE;
    }

    switch (op)
    {
        case 0x01: /* RDTSCP / XGETBV / LFENCE/MFENCE/SFENCE */
        {
            UCHAR m = FetchU8(D);
            if (m == 0xD0) /* XGETBV */
            {
                Cpu->Regs.Gpr[EmuRax] = 0x3; /* x87 + SSE */
                Cpu->Regs.Gpr[EmuRdx] = 0;
                return TRUE;
            }
            if (m == 0xF9) /* RDTSCP */
            {
                ULONG64 t = SharedUserData->InterruptTime.LowPart | ((ULONG64)SharedUserData->InterruptTime.High1Time << 32);
                Cpu->Regs.Gpr[EmuRax] = (ULONG)t;
                Cpu->Regs.Gpr[EmuRdx] = (ULONG)(t >> 32);
                Cpu->Regs.Gpr[EmuRcx] = 0;
                return TRUE;
            }
            return FALSE;
        }
        case 0x05: /* SYSCALL */
            Cpu->Regs.Rip = D->Rip;
            EmuSystemService(Cpu->Owner, &Cpu->Regs);
            D->Rip = Cpu->Regs.Rip;
            return TRUE;
        case 0x0B: /* UD2 */
            RaiseGuestException(Cpu, STATUS_ILLEGAL_INSTRUCTION, 0, 0, 0);
            D->Rip = Cpu->Regs.Rip;
            return TRUE;
        case 0x18: /* PREFETCH* */
        case 0x1F: /* Multi-byte NOP */
            DecodeModRm(Cpu, D);
            return TRUE;
        case 0x31: /* RDTSC */
        {
            ULONG64 t = SharedUserData->InterruptTime.LowPart | ((ULONG64)SharedUserData->InterruptTime.High1Time << 32);
            Cpu->Regs.Gpr[EmuRax] = (ULONG)t;
            Cpu->Regs.Gpr[EmuRdx] = (ULONG)(t >> 32);
            return TRUE;
        }
        case 0x38:
            return Exec0F38(Cpu, D);
        case 0x3A:
            return Exec0F3A(Cpu, D);
        case 0xA2: /* CPUID */
        {
            ULONG leaf = (ULONG)Cpu->Regs.Gpr[EmuRax];
            ULONG sub  = (ULONG)Cpu->Regs.Gpr[EmuRcx];
            ULONG eax = 0, ebx = 0, ecx = 0, edx = 0;
            if (leaf == 0)
            {
                eax = 7;
                ebx = 0x756E6547u; /* GenuineIntel */
                edx = 0x49656E69u;
                ecx = 0x6C65746Eu;
            }
            else if (leaf == 1)
            {
                eax = 0x000206A7u; /* Sandy Bridge-era family/model */
                ebx = 0x00010800u; /* CLFLUSH 64B, 1 logical */
                ecx = (1u << 0) | (1u << 9) | (1u << 13) | (1u << 19) | (1u << 20) | (1u << 23); /* SSE3, SSSE3, CMPXCHG16B, SSE4.1, SSE4.2, POPCNT */
                edx = (1u << 0) | (1u << 4) | (1u << 8) | (1u << 15) | (1u << 19) | (1u << 23) | (1u << 24) | (1u << 25) | (1u << 26); /* FPU, TSC, CX8, CMOV, CLFSH, MMX, FXSR, SSE, SSE2 */
            }
            else if (leaf == 7 && sub == 0)
            {
                eax = 0; ebx = 0; ecx = 0; edx = 0;
            }
            else if (leaf == 0x80000000u)
            {
                eax = 0x80000008u;
            }
            else if (leaf == 0x80000001u)
            {
                ecx = (1u << 0); /* LAHF/SAHF */
                edx = (1u << 11) | (1u << 20) | (1u << 27) | (1u << 29); /* SYSCALL, NX, RDTSCP, LM */
            }
            else if (leaf == 0x80000008u)
            {
                eax = 0x00003028u; /* 40-bit phys, 48-bit linear */
            }
            Cpu->Regs.Gpr[EmuRax] = eax;
            Cpu->Regs.Gpr[EmuRbx] = ebx;
            Cpu->Regs.Gpr[EmuRcx] = ecx;
            Cpu->Regs.Gpr[EmuRdx] = edx;
            return TRUE;
        }
        case 0xA3: /* BT r/m, r */
        case 0xAB: /* BTS r/m, r */
        case 0xB3: /* BTR r/m, r */
        case 0xBB: /* BTC r/m, r */
        {
            DecodeModRm(Cpu, D);
            LONG64 bit = SignExt(GetReg(Cpu, D->Reg, sz, 1), sz);
            int bits = sz * 8;
            if (!D->IsMem)
            {
                ULONG idx = (ULONG)(bit & (bits - 1));
                ULONG64 v = GetReg(Cpu, D->Rm, sz, 1);
                ULONG old = (ULONG)((v >> idx) & 1u);
                Cpu->EFlags = (Cpu->EFlags & ~CF_BIT) | (old ? CF_BIT : 0);
                if (op == 0xAB) v |= (1ULL << idx);
                else if (op == 0xB3) v &= ~(1ULL << idx);
                else if (op == 0xBB) v ^= (1ULL << idx);
                if (op != 0xA3) SetReg(Cpu, D->Rm, sz, 1, v);
            }
            else
            {
                LONG64 byteOff = (bit >= 0) ? (bit >> 3) : -((-bit + 7) >> 3);
                ULONG bitIdx = (ULONG)(bit - (byteOff << 3));
                ULONG64 addr = FinalEa(Cpu, D) + byteOff;
                UCHAR mask = (UCHAR)(1u << bitIdx);
                UCHAR old;
                if (op == 0xA3)
                    old = ReadU8(addr);
                else if (op == 0xAB)
                    old = __atomic_fetch_or((volatile UCHAR *)(ULONG_PTR)addr, mask, __ATOMIC_SEQ_CST);
                else if (op == 0xB3)
                    old = __atomic_fetch_and((volatile UCHAR *)(ULONG_PTR)addr, (UCHAR)~mask, __ATOMIC_SEQ_CST);
                else
                    old = __atomic_fetch_xor((volatile UCHAR *)(ULONG_PTR)addr, mask, __ATOMIC_SEQ_CST);
                Cpu->EFlags = (Cpu->EFlags & ~CF_BIT) | ((old & mask) ? CF_BIT : 0);
            }
            return TRUE;
        }
        case 0xBA: /* BT/BTS/BTR/BTC r/m, imm8 */
        {
            DecodeModRm(Cpu, D);
            UCHAR imm = FetchU8(D);
            int bits = sz * 8;
            ULONG idx = imm & (bits - 1);
            if (D->IsMem && D->Lock && D->Reg >= 5)
            {
                ULONG64 addr = FinalEa(Cpu, D) + (idx >> 3);
                UCHAR mask = (UCHAR)(1u << (idx & 7));
                UCHAR oldb;
                if (D->Reg == 5) oldb = __atomic_fetch_or((volatile UCHAR *)(ULONG_PTR)addr, mask, __ATOMIC_SEQ_CST);
                else if (D->Reg == 6) oldb = __atomic_fetch_and((volatile UCHAR *)(ULONG_PTR)addr, (UCHAR)~mask, __ATOMIC_SEQ_CST);
                else oldb = __atomic_fetch_xor((volatile UCHAR *)(ULONG_PTR)addr, mask, __ATOMIC_SEQ_CST);
                Cpu->EFlags = (Cpu->EFlags & ~CF_BIT) | ((oldb & mask) ? CF_BIT : 0);
            }
            else
            {
                ULONG64 v = ReadRm(Cpu, D, sz);
                ULONG old = (ULONG)((v >> idx) & 1u);
                Cpu->EFlags = (Cpu->EFlags & ~CF_BIT) | (old ? CF_BIT : 0);
                if (D->Reg == 5) v |= (1ULL << idx);
                else if (D->Reg == 6) v &= ~(1ULL << idx);
                else if (D->Reg == 7) v ^= (1ULL << idx);
                if (D->Reg >= 5) WriteRm(Cpu, D, sz, v);
            }
            return TRUE;
        }
        case 0xA4: /* SHLD r/m, r, imm8 */
        case 0xA5: /* SHLD r/m, r, CL */
        case 0xAC: /* SHRD r/m, r, imm8 */
        case 0xAD: /* SHRD r/m, r, CL */
        {
            DecodeModRm(Cpu, D);
            ULONG c = (op == 0xA4 || op == 0xAC) ? FetchU8(D) : (ULONG)(Cpu->Regs.Gpr[EmuRcx] & 0xFFu);
            int bits = sz * 8;
            c &= (sz == 8) ? 63u : 31u;
            if (sz == 2) c %= 16u;
            if (c == 0) return TRUE;
            ULONG64 dst = ReadRm(Cpu, D, sz);
            ULONG64 src = GetReg(Cpu, D->Reg, sz, 1);
            ULONG64 mask = (sz == 2) ? 0xFFFFULL : (sz == 4) ? 0xFFFFFFFFULL : ~0ULL;
            ULONG64 res;
            ULONG cf;
            if (op == 0xA4 || op == 0xA5)
            {
                cf = (ULONG)((dst >> (bits - c)) & 1u);
                res = ((dst << c) | (src >> (bits - c))) & mask;
            }
            else
            {
                cf = (ULONG)((dst >> (c - 1)) & 1u);
                res = ((dst >> c) | (src << (bits - c))) & mask;
            }
            WriteRm(Cpu, D, sz, res);
            Cpu->EFlags = (Cpu->EFlags & ~CF_BIT) | (cf ? CF_BIT : 0);
            SetFlagsSZP(Cpu, res, sz);
            return TRUE;
        }
        case 0xAE: /* LDMXCSR / STMXCSR / SFENCE / LFENCE / MFENCE / CLFLUSH */
        {
            DecodeModRm(Cpu, D);
            if (!D->IsMem)
            {
                __asm__ __volatile__("mb" ::: "memory");
                return TRUE;
            }
            int sub = D->Reg & 7;
            if (sub == 2) Cpu->MxCsr = ReadU32(FinalEa(Cpu, D));
            else if (sub == 3) WriteU32(FinalEa(Cpu, D), Cpu->MxCsr);
            else __asm__ __volatile__("mb" ::: "memory");
            return TRUE;
        }
        case 0xAF: /* IMUL r, r/m */
        {
            DecodeModRm(Cpu, D);
            LONG64 a = SignExt(GetReg(Cpu, D->Reg, sz, 1), sz);
            LONG64 b = SignExt(ReadRm(Cpu, D, sz), sz);
            __int128 prod = (__int128)a * (__int128)b;
            ULONG64 r = MaskSize((ULONG64)prod, sz);
            BOOLEAN ovf = ((__int128)SignExt(r, sz) != prod);
            SetReg(Cpu, D->Reg, sz, 1, r);
            Cpu->EFlags = (Cpu->EFlags & ~(CF_BIT | OF_BIT)) | (ovf ? (CF_BIT | OF_BIT) : 0);
            return TRUE;
        }
        case 0xB0: /* CMPXCHG r/m8, r8 */
        case 0xB1: /* CMPXCHG r/m, r */
        {
            int csz = (op == 0xB0) ? 1 : sz;
            DecodeModRm(Cpu, D);
            ULONG64 acc = GetReg(Cpu, EmuRax, csz, D->Rex != 0);
            ULONG64 src = GetReg(Cpu, D->Reg, csz, D->Rex != 0);
            if (D->IsMem && D->Lock)
            {
                ULONG64 addr = FinalEa(Cpu, D);
                BOOLEAN ok = FALSE;
                ULONG64 cur = acc;
                if (csz == 1)
                {
                    UCHAR exp = (UCHAR)acc;
                    ok = __atomic_compare_exchange_n((volatile UCHAR *)(ULONG_PTR)addr, &exp, (UCHAR)src, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
                    cur = exp;
                }
                else if (csz == 2)
                {
                    USHORT exp = (USHORT)acc;
                    ok = __atomic_compare_exchange_n((volatile USHORT *)(ULONG_PTR)addr, &exp, (USHORT)src, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
                    cur = exp;
                }
                else if (csz == 4)
                {
                    ULONG exp = (ULONG)acc;
                    ok = __atomic_compare_exchange_n((volatile ULONG *)(ULONG_PTR)addr, &exp, (ULONG)src, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
                    cur = exp;
                }
                else
                {
                    ULONG64 exp = acc;
                    ok = __atomic_compare_exchange_n((volatile ULONG64 *)(ULONG_PTR)addr, &exp, src, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
                    cur = exp;
                }
                DoSub(Cpu, acc, cur, csz, 0);
                if (!ok) SetReg(Cpu, EmuRax, csz, D->Rex != 0, cur);
            }
            else
            {
                ULONG64 cur = ReadRm(Cpu, D, csz);
                DoSub(Cpu, acc, cur, csz, 0);
                if (acc == cur) WriteRm(Cpu, D, csz, src);
                else SetReg(Cpu, EmuRax, csz, D->Rex != 0, cur);
            }
            return TRUE;
        }
        case 0xB6: /* MOVZX r, r/m8 */
            DecodeModRm(Cpu, D);
            SetReg(Cpu, D->Reg, sz, 1, ReadRm(Cpu, D, 1));
            return TRUE;
        case 0xB7: /* MOVZX r, r/m16 */
            DecodeModRm(Cpu, D);
            SetReg(Cpu, D->Reg, sz, 1, ReadRm(Cpu, D, 2));
            return TRUE;
        case 0xBE: /* MOVSX r, r/m8 */
            DecodeModRm(Cpu, D);
            SetReg(Cpu, D->Reg, sz, 1, (ULONG64)SignExt(ReadRm(Cpu, D, 1), 1));
            return TRUE;
        case 0xBF: /* MOVSX r, r/m16 */
            DecodeModRm(Cpu, D);
            SetReg(Cpu, D->Reg, sz, 1, (ULONG64)SignExt(ReadRm(Cpu, D, 2), 2));
            return TRUE;
        case 0xB8: /* POPCNT (F3 0F B8) */
            if (!D->PF3) return FALSE;
            DecodeModRm(Cpu, D);
            {
                ULONG64 v = ReadRm(Cpu, D, sz);
                ULONG cnt = (ULONG)__builtin_popcountll(v);
                SetReg(Cpu, D->Reg, sz, 1, cnt);
                Cpu->EFlags = (Cpu->EFlags & ~(CF_BIT | OF_BIT | SF_BIT | AF_BIT | PF_BIT | ZF_BIT)) | (v == 0 ? ZF_BIT : 0);
            }
            return TRUE;
        case 0xBC: /* BSF / TZCNT */
            DecodeModRm(Cpu, D);
            {
                ULONG64 v = ReadRm(Cpu, D, sz);
                if (v == 0)
                {
                    Cpu->EFlags = (Cpu->EFlags & ~CF_BIT) | ZF_BIT | (D->PF3 ? CF_BIT : 0);
                    if (D->PF3) SetReg(Cpu, D->Reg, sz, 1, (ULONG64)(sz * 8));
                }
                else
                {
                    Cpu->EFlags &= ~(ZF_BIT | CF_BIT);
                    SetReg(Cpu, D->Reg, sz, 1, (ULONG64)__builtin_ctzll(v));
                }
            }
            return TRUE;
        case 0xBD: /* BSR / LZCNT */
            DecodeModRm(Cpu, D);
            {
                ULONG64 v = ReadRm(Cpu, D, sz);
                if (v == 0)
                {
                    Cpu->EFlags = (Cpu->EFlags & ~CF_BIT) | ZF_BIT | (D->PF3 ? CF_BIT : 0);
                    if (D->PF3) SetReg(Cpu, D->Reg, sz, 1, (ULONG64)(sz * 8));
                }
                else
                {
                    int idx = 63 - __builtin_clzll(v);
                    Cpu->EFlags &= ~(ZF_BIT | CF_BIT);
                    SetReg(Cpu, D->Reg, sz, 1, (ULONG64)(D->PF3 ? (sz * 8 - 1 - idx) : idx));
                }
            }
            return TRUE;
        case 0xC0: /* XADD r/m8, r8 */
        case 0xC1: /* XADD r/m, r */
        {
            int xsz = (op == 0xC0) ? 1 : sz;
            DecodeModRm(Cpu, D);
            ULONG64 src = GetReg(Cpu, D->Reg, xsz, D->Rex != 0);
            if (D->IsMem && D->Lock)
            {
                ULONG64 addr = FinalEa(Cpu, D);
                ULONG64 old;
                if (xsz == 1) old = __atomic_fetch_add((volatile UCHAR *)(ULONG_PTR)addr, (UCHAR)src, __ATOMIC_SEQ_CST);
                else if (xsz == 2) old = __atomic_fetch_add((volatile USHORT *)(ULONG_PTR)addr, (USHORT)src, __ATOMIC_SEQ_CST);
                else if (xsz == 4) old = __atomic_fetch_add((volatile ULONG *)(ULONG_PTR)addr, (ULONG)src, __ATOMIC_SEQ_CST);
                else old = __atomic_fetch_add((volatile ULONG64 *)(ULONG_PTR)addr, src, __ATOMIC_SEQ_CST);
                DoAdd(Cpu, old, src, xsz, 0);
                SetReg(Cpu, D->Reg, xsz, D->Rex != 0, old);
            }
            else
            {
                ULONG64 old = ReadRm(Cpu, D, xsz);
                ULONG64 sum = DoAdd(Cpu, old, src, xsz, 0);
                WriteRm(Cpu, D, xsz, sum);
                SetReg(Cpu, D->Reg, xsz, D->Rex != 0, old);
            }
            return TRUE;
        }
        case 0xC7: /* CMPXCHG8B / CMPXCHG16B */
        {
            DecodeModRm(Cpu, D);
            if ((D->Reg & 7) != 1 || !D->IsMem) return FALSE;
            ULONG64 addr = FinalEa(Cpu, D);
            while (__atomic_exchange_n(&Emu128Lock, 1, __ATOMIC_ACQUIRE) != 0)
                __asm__ __volatile__("mb" ::: "memory");
            if (D->Rex & 8) /* CMPXCHG16B */
            {
                ULONG64 lo = ReadU64(addr), hi = ReadU64(addr + 8);
                if (lo == Cpu->Regs.Gpr[EmuRax] && hi == Cpu->Regs.Gpr[EmuRdx])
                {
                    WriteU64(addr, Cpu->Regs.Gpr[EmuRbx]);
                    WriteU64(addr + 8, Cpu->Regs.Gpr[EmuRcx]);
                    Cpu->EFlags |= ZF_BIT;
                }
                else
                {
                    Cpu->Regs.Gpr[EmuRax] = lo;
                    Cpu->Regs.Gpr[EmuRdx] = hi;
                    Cpu->EFlags &= ~ZF_BIT;
                }
            }
            else /* CMPXCHG8B */
            {
                ULONG lo = ReadU32(addr), hi = ReadU32(addr + 4);
                if (lo == (ULONG)Cpu->Regs.Gpr[EmuRax] && hi == (ULONG)Cpu->Regs.Gpr[EmuRdx])
                {
                    WriteU32(addr, (ULONG)Cpu->Regs.Gpr[EmuRbx]);
                    WriteU32(addr + 4, (ULONG)Cpu->Regs.Gpr[EmuRcx]);
                    Cpu->EFlags |= ZF_BIT;
                }
                else
                {
                    Cpu->Regs.Gpr[EmuRax] = lo;
                    Cpu->Regs.Gpr[EmuRdx] = hi;
                    Cpu->EFlags &= ~ZF_BIT;
                }
            }
            __atomic_store_n(&Emu128Lock, 0, __ATOMIC_RELEASE);
            return TRUE;
        }

        /* --- SSE / SSE2 Moves --- */
        case 0x10: /* MOVUPS / MOVUPD / MOVSS / MOVSD (load) */
            DecodeModRm(Cpu, D);
            if (D->PF3)
            {
                ULONG v = D->IsMem ? ReadU32(FinalEa(Cpu, D)) : Cpu->Xmm[D->Rm].u32[0];
                if (D->IsMem) RtlZeroMemory(&Cpu->Xmm[D->Reg], 16);
                Cpu->Xmm[D->Reg].u32[0] = v;
            }
            else if (D->PF2)
            {
                ULONG64 v = D->IsMem ? ReadU64(FinalEa(Cpu, D)) : Cpu->Xmm[D->Rm].u64[0];
                if (D->IsMem) RtlZeroMemory(&Cpu->Xmm[D->Reg], 16);
                Cpu->Xmm[D->Reg].u64[0] = v;
            }
            else
            {
                Cpu->Xmm[D->Reg] = ReadXmmRm(Cpu, D);
            }
            return TRUE;
        case 0x11: /* MOVUPS / MOVUPD / MOVSS / MOVSD (store) */
            DecodeModRm(Cpu, D);
            if (D->PF3)
            {
                if (D->IsMem) WriteU32(FinalEa(Cpu, D), Cpu->Xmm[D->Reg].u32[0]);
                else Cpu->Xmm[D->Rm].u32[0] = Cpu->Xmm[D->Reg].u32[0];
            }
            else if (D->PF2)
            {
                if (D->IsMem) WriteU64(FinalEa(Cpu, D), Cpu->Xmm[D->Reg].u64[0]);
                else Cpu->Xmm[D->Rm].u64[0] = Cpu->Xmm[D->Reg].u64[0];
            }
            else
            {
                WriteXmmRm(Cpu, D, Cpu->Xmm[D->Reg]);
            }
            return TRUE;
        case 0x12: /* MOVLPS / MOVLPD / MOVHLPS / MOVSLDUP / MOVDDUP */
            DecodeModRm(Cpu, D);
            if (D->PF3) /* MOVSLDUP */
            {
                EMU_XMM s = ReadXmmRm(Cpu, D);
                Cpu->Xmm[D->Reg].u32[0] = s.u32[0]; Cpu->Xmm[D->Reg].u32[1] = s.u32[0];
                Cpu->Xmm[D->Reg].u32[2] = s.u32[2]; Cpu->Xmm[D->Reg].u32[3] = s.u32[2];
            }
            else if (D->PF2) /* MOVDDUP */
            {
                ULONG64 v = D->IsMem ? ReadU64(FinalEa(Cpu, D)) : Cpu->Xmm[D->Rm].u64[0];
                Cpu->Xmm[D->Reg].u64[0] = v; Cpu->Xmm[D->Reg].u64[1] = v;
            }
            else if (D->IsMem)
                Cpu->Xmm[D->Reg].u64[0] = ReadU64(FinalEa(Cpu, D));
            else
                Cpu->Xmm[D->Reg].u64[0] = Cpu->Xmm[D->Rm].u64[1];
            return TRUE;
        case 0x13: /* MOVLPS / MOVLPD (store) */
            DecodeModRm(Cpu, D);
            WriteU64(FinalEa(Cpu, D), Cpu->Xmm[D->Reg].u64[0]);
            return TRUE;
        case 0x14: /* UNPCKLPS / UNPCKLPD */
        {
            DecodeModRm(Cpu, D);
            EMU_XMM a = Cpu->Xmm[D->Reg], b = ReadXmmRm(Cpu, D), r;
            if (D->P66) { r.u64[0] = a.u64[0]; r.u64[1] = b.u64[0]; }
            else { r.u32[0] = a.u32[0]; r.u32[1] = b.u32[0]; r.u32[2] = a.u32[1]; r.u32[3] = b.u32[1]; }
            Cpu->Xmm[D->Reg] = r; return TRUE;
        }
        case 0x15: /* UNPCKHPS / UNPCKHPD */
        {
            DecodeModRm(Cpu, D);
            EMU_XMM a = Cpu->Xmm[D->Reg], b = ReadXmmRm(Cpu, D), r;
            if (D->P66) { r.u64[0] = a.u64[1]; r.u64[1] = b.u64[1]; }
            else { r.u32[0] = a.u32[2]; r.u32[1] = b.u32[2]; r.u32[2] = a.u32[3]; r.u32[3] = b.u32[3]; }
            Cpu->Xmm[D->Reg] = r; return TRUE;
        }
        case 0x16: /* MOVHPS / MOVHPD / MOVLHPS / MOVSHDUP */
            DecodeModRm(Cpu, D);
            if (D->PF3)
            {
                EMU_XMM s = ReadXmmRm(Cpu, D);
                Cpu->Xmm[D->Reg].u32[0] = s.u32[1]; Cpu->Xmm[D->Reg].u32[1] = s.u32[1];
                Cpu->Xmm[D->Reg].u32[2] = s.u32[3]; Cpu->Xmm[D->Reg].u32[3] = s.u32[3];
            }
            else if (D->IsMem)
                Cpu->Xmm[D->Reg].u64[1] = ReadU64(FinalEa(Cpu, D));
            else
                Cpu->Xmm[D->Reg].u64[1] = Cpu->Xmm[D->Rm].u64[0];
            return TRUE;
        case 0x17: /* MOVHPS / MOVHPD (store) */
            DecodeModRm(Cpu, D);
            WriteU64(FinalEa(Cpu, D), Cpu->Xmm[D->Reg].u64[1]);
            return TRUE;
        case 0x28: /* MOVAPS / MOVAPD (load) */
        case 0x6F: /* MOVDQA / MOVDQU (load) */
            DecodeModRm(Cpu, D);
            Cpu->Xmm[D->Reg] = ReadXmmRm(Cpu, D);
            return TRUE;
        case 0x29: /* MOVAPS / MOVAPD (store) */
        case 0x2B: /* MOVNTPS / MOVNTPD */
        case 0x7F: /* MOVDQA / MOVDQU (store) */
        case 0xE7: /* MOVNTDQ */
            DecodeModRm(Cpu, D);
            WriteXmmRm(Cpu, D, Cpu->Xmm[D->Reg]);
            return TRUE;
        case 0xF0: /* LDDQU */
            DecodeModRm(Cpu, D);
            Cpu->Xmm[D->Reg] = ReadXmmRm(Cpu, D);
            return TRUE;
        case 0x6E: /* MOVD / MOVQ xmm, r/m */
            DecodeModRm(Cpu, D);
            RtlZeroMemory(&Cpu->Xmm[D->Reg], 16);
            if (D->Rex & 8) Cpu->Xmm[D->Reg].u64[0] = ReadRm(Cpu, D, 8);
            else Cpu->Xmm[D->Reg].u32[0] = (ULONG)ReadRm(Cpu, D, 4);
            return TRUE;
        case 0x7E: /* MOVD / MOVQ r/m, xmm OR F3 0F 7E MOVQ xmm, xmm/m64 */
            DecodeModRm(Cpu, D);
            if (D->PF3)
            {
                ULONG64 v = D->IsMem ? ReadU64(FinalEa(Cpu, D)) : Cpu->Xmm[D->Rm].u64[0];
                RtlZeroMemory(&Cpu->Xmm[D->Reg], 16);
                Cpu->Xmm[D->Reg].u64[0] = v;
            }
            else if (D->Rex & 8)
                WriteRm(Cpu, D, 8, Cpu->Xmm[D->Reg].u64[0]);
            else
                WriteRm(Cpu, D, 4, Cpu->Xmm[D->Reg].u32[0]);
            return TRUE;
        case 0xD6: /* MOVQ xmm/m64, xmm (66 0F D6) */
            DecodeModRm(Cpu, D);
            if (D->IsMem) WriteU64(FinalEa(Cpu, D), Cpu->Xmm[D->Reg].u64[0]);
            else { Cpu->Xmm[D->Rm].u64[0] = Cpu->Xmm[D->Reg].u64[0]; Cpu->Xmm[D->Rm].u64[1] = 0; }
            return TRUE;
        case 0x50: /* MOVMSKPS / MOVMSKPD */
        {
            DecodeModRm(Cpu, D);
            EMU_XMM s = Cpu->Xmm[D->Rm];
            ULONG m = 0;
            if (D->P66)
                m = ((s.u64[0] >> 63) & 1u) | (((s.u64[1] >> 63) & 1u) << 1);
            else
                for (int i = 0; i < 4; ++i) if (s.u32[i] & 0x80000000u) m |= (1u << i);
            SetReg(Cpu, D->Reg, 4, 1, m);
            return TRUE;
        }
        case 0xD7: /* PMOVMSKB */
        {
            DecodeModRm(Cpu, D);
            EMU_XMM s = Cpu->Xmm[D->Rm];
            ULONG m = 0;
            for (int i = 0; i < 16; ++i) if (s.u8[i] & 0x80u) m |= (1u << i);
            SetReg(Cpu, D->Reg, 4, 1, m);
            return TRUE;
        }

        /* --- SSE / SSE2 Conversions & Comparisons --- */
        case 0x2A: /* CVTSI2SS / CVTSI2SD */
        {
            DecodeModRm(Cpu, D);
            int csz = (D->Rex & 8) ? 8 : 4;
            LONG64 iv = SignExt(ReadRm(Cpu, D, csz), csz);
            if (D->PF3) Cpu->Xmm[D->Reg].f32[0] = (float)iv;
            else if (D->PF2) Cpu->Xmm[D->Reg].f64[0] = (double)iv;
            return TRUE;
        }
        case 0x2C: /* CVTTSS2SI / CVTTSD2SI */
        case 0x2D: /* CVTSS2SI / CVTSD2SI */
        {
            DecodeModRm(Cpu, D);
            int csz = (D->Rex & 8) ? 8 : 4;
            double v;
            if (D->PF3)
            {
                ULONG bits = D->IsMem ? ReadU32(FinalEa(Cpu, D)) : Cpu->Xmm[D->Rm].u32[0];
                float f; memcpy(&f, &bits, 4); v = f;
            }
            else
            {
                ULONG64 bits = D->IsMem ? ReadU64(FinalEa(Cpu, D)) : Cpu->Xmm[D->Rm].u64[0];
                memcpy(&v, &bits, 8);
            }
            SetReg(Cpu, D->Reg, csz, 1, (ULONG64)CvtFpToInt(v, Cpu->MxCsr, op == 0x2C));
            return TRUE;
        }
        case 0x2E: /* UCOMISS / UCOMISD */
        case 0x2F: /* COMISS / COMISD */
        {
            DecodeModRm(Cpu, D);
            if (D->P66)
            {
                ULONG64 bits = D->IsMem ? ReadU64(FinalEa(Cpu, D)) : Cpu->Xmm[D->Rm].u64[0];
                double b; memcpy(&b, &bits, 8);
                SetComiFlags(Cpu, Cpu->Xmm[D->Reg].f64[0], b);
            }
            else
            {
                ULONG bits = D->IsMem ? ReadU32(FinalEa(Cpu, D)) : Cpu->Xmm[D->Rm].u32[0];
                float b; memcpy(&b, &bits, 4);
                SetComiFlags(Cpu, Cpu->Xmm[D->Reg].f32[0], b);
            }
            return TRUE;
        }
        case 0x5A: /* CVTPS2PD / CVTPD2PS / CVTSS2SD / CVTSD2SS */
        {
            DecodeModRm(Cpu, D);
            if (D->PF3) /* CVTSS2SD */
            {
                ULONG bits = D->IsMem ? ReadU32(FinalEa(Cpu, D)) : Cpu->Xmm[D->Rm].u32[0];
                float f; memcpy(&f, &bits, 4);
                Cpu->Xmm[D->Reg].f64[0] = (double)f;
            }
            else if (D->PF2) /* CVTSD2SS */
            {
                ULONG64 bits = D->IsMem ? ReadU64(FinalEa(Cpu, D)) : Cpu->Xmm[D->Rm].u64[0];
                double d; memcpy(&d, &bits, 8);
                Cpu->Xmm[D->Reg].f32[0] = (float)d;
            }
            else if (D->P66) /* CVTPD2PS */
            {
                EMU_XMM s = ReadXmmRm(Cpu, D), r;
                RtlZeroMemory(&r, 16);
                r.f32[0] = (float)s.f64[0]; r.f32[1] = (float)s.f64[1];
                Cpu->Xmm[D->Reg] = r;
            }
            else /* CVTPS2PD */
            {
                ULONG64 lo = D->IsMem ? ReadU64(FinalEa(Cpu, D)) : Cpu->Xmm[D->Rm].u64[0];
                float f[2]; memcpy(f, &lo, 8);
                Cpu->Xmm[D->Reg].f64[0] = f[0]; Cpu->Xmm[D->Reg].f64[1] = f[1];
            }
            return TRUE;
        }
        case 0x5B: /* CVTDQ2PS / CVTPS2DQ / CVTTPS2DQ */
        {
            DecodeModRm(Cpu, D);
            EMU_XMM s = ReadXmmRm(Cpu, D), r;
            if (D->PF3) for (int i = 0; i < 4; ++i) r.i32[i] = (LONG)s.f32[i];
            else if (D->P66) for (int i = 0; i < 4; ++i) r.i32[i] = (LONG)CvtFpToInt(s.f32[i], Cpu->MxCsr, FALSE);
            else for (int i = 0; i < 4; ++i) r.f32[i] = (float)s.i32[i];
            Cpu->Xmm[D->Reg] = r; return TRUE;
        }
        case 0xE6: /* CVTDQ2PD / CVTPD2DQ / CVTTPD2DQ */
        {
            DecodeModRm(Cpu, D);
            EMU_XMM r; RtlZeroMemory(&r, 16);
            if (D->PF3) /* CVTDQ2PD */
            {
                ULONG64 lo = D->IsMem ? ReadU64(FinalEa(Cpu, D)) : Cpu->Xmm[D->Rm].u64[0];
                LONG v[2]; memcpy(v, &lo, 8);
                r.f64[0] = (double)v[0]; r.f64[1] = (double)v[1];
            }
            else
            {
                EMU_XMM s = ReadXmmRm(Cpu, D);
                BOOLEAN tr = D->P66;
                r.i32[0] = (LONG)CvtFpToInt(s.f64[0], Cpu->MxCsr, tr);
                r.i32[1] = (LONG)CvtFpToInt(s.f64[1], Cpu->MxCsr, tr);
            }
            Cpu->Xmm[D->Reg] = r; return TRUE;
        }

        /* --- SSE / SSE2 FP Arithmetic & Bitwise --- */
        case 0x51: case 0x52: case 0x53:
        case 0x58: case 0x59: case 0x5C: case 0x5D: case 0x5E: case 0x5F:
        {
            DecodeModRm(Cpu, D);
            if (D->PF3) /* scalar float */
            {
                ULONG bits = D->IsMem ? ReadU32(FinalEa(Cpu, D)) : Cpu->Xmm[D->Rm].u32[0];
                float b; memcpy(&b, &bits, 4);
                float a = Cpu->Xmm[D->Reg].f32[0], r = a;
                if (op == 0x51) r = sqrtf(b);
                else if (op == 0x52) r = 1.0f / sqrtf(b);
                else if (op == 0x53) r = 1.0f / b;
                else if (op == 0x58) r = a + b;
                else if (op == 0x59) r = a * b;
                else if (op == 0x5C) r = a - b;
                else if (op == 0x5D) r = (a < b) ? a : b;
                else if (op == 0x5E) r = a / b;
                else if (op == 0x5F) r = (a > b) ? a : b;
                Cpu->Xmm[D->Reg].f32[0] = r;
            }
            else if (D->PF2) /* scalar double */
            {
                ULONG64 bits = D->IsMem ? ReadU64(FinalEa(Cpu, D)) : Cpu->Xmm[D->Rm].u64[0];
                double b; memcpy(&b, &bits, 8);
                double a = Cpu->Xmm[D->Reg].f64[0], r = a;
                if (op == 0x51) r = sqrt(b);
                else if (op == 0x58) r = a + b;
                else if (op == 0x59) r = a * b;
                else if (op == 0x5C) r = a - b;
                else if (op == 0x5D) r = (a < b) ? a : b;
                else if (op == 0x5E) r = a / b;
                else if (op == 0x5F) r = (a > b) ? a : b;
                Cpu->Xmm[D->Reg].f64[0] = r;
            }
            else if (D->P66) /* packed double */
            {
                EMU_XMM a = Cpu->Xmm[D->Reg], b = ReadXmmRm(Cpu, D), r;
                for (int i = 0; i < 2; ++i)
                {
                    if (op == 0x51) r.f64[i] = sqrt(b.f64[i]);
                    else if (op == 0x58) r.f64[i] = a.f64[i] + b.f64[i];
                    else if (op == 0x59) r.f64[i] = a.f64[i] * b.f64[i];
                    else if (op == 0x5C) r.f64[i] = a.f64[i] - b.f64[i];
                    else if (op == 0x5D) r.f64[i] = (a.f64[i] < b.f64[i]) ? a.f64[i] : b.f64[i];
                    else if (op == 0x5E) r.f64[i] = a.f64[i] / b.f64[i];
                    else r.f64[i] = (a.f64[i] > b.f64[i]) ? a.f64[i] : b.f64[i];
                }
                Cpu->Xmm[D->Reg] = r;
            }
            else /* packed float */
            {
                EMU_XMM a = Cpu->Xmm[D->Reg], b = ReadXmmRm(Cpu, D), r;
                for (int i = 0; i < 4; ++i)
                {
                    if (op == 0x51) r.f32[i] = sqrtf(b.f32[i]);
                    else if (op == 0x52) r.f32[i] = 1.0f / sqrtf(b.f32[i]);
                    else if (op == 0x53) r.f32[i] = 1.0f / b.f32[i];
                    else if (op == 0x58) r.f32[i] = a.f32[i] + b.f32[i];
                    else if (op == 0x59) r.f32[i] = a.f32[i] * b.f32[i];
                    else if (op == 0x5C) r.f32[i] = a.f32[i] - b.f32[i];
                    else if (op == 0x5D) r.f32[i] = (a.f32[i] < b.f32[i]) ? a.f32[i] : b.f32[i];
                    else if (op == 0x5E) r.f32[i] = a.f32[i] / b.f32[i];
                    else r.f32[i] = (a.f32[i] > b.f32[i]) ? a.f32[i] : b.f32[i];
                }
                Cpu->Xmm[D->Reg] = r;
            }
            return TRUE;
        }
        case 0x54: case 0xDB: /* ANDPS/PD / PAND */
        {
            DecodeModRm(Cpu, D);
            EMU_XMM b = ReadXmmRm(Cpu, D);
            Cpu->Xmm[D->Reg].u64[0] &= b.u64[0];
            Cpu->Xmm[D->Reg].u64[1] &= b.u64[1];
            return TRUE;
        }
        case 0x55: case 0xDF: /* ANDNPS/PD / PANDN */
        {
            DecodeModRm(Cpu, D);
            EMU_XMM b = ReadXmmRm(Cpu, D);
            Cpu->Xmm[D->Reg].u64[0] = ~Cpu->Xmm[D->Reg].u64[0] & b.u64[0];
            Cpu->Xmm[D->Reg].u64[1] = ~Cpu->Xmm[D->Reg].u64[1] & b.u64[1];
            return TRUE;
        }
        case 0x56: case 0xEB: /* ORPS/PD / POR */
        {
            DecodeModRm(Cpu, D);
            EMU_XMM b = ReadXmmRm(Cpu, D);
            Cpu->Xmm[D->Reg].u64[0] |= b.u64[0];
            Cpu->Xmm[D->Reg].u64[1] |= b.u64[1];
            return TRUE;
        }
        case 0x57: case 0xEF: /* XORPS/PD / PXOR */
        {
            DecodeModRm(Cpu, D);
            EMU_XMM b = ReadXmmRm(Cpu, D);
            Cpu->Xmm[D->Reg].u64[0] ^= b.u64[0];
            Cpu->Xmm[D->Reg].u64[1] ^= b.u64[1];
            return TRUE;
        }
        case 0xC2: /* CMPSS/SD/PS/PD */
        {
            DecodeModRm(Cpu, D);
            UCHAR imm = FetchU8(D);
            if (D->PF3)
            {
                ULONG bits = D->IsMem ? ReadU32(FinalEa(Cpu, D)) : Cpu->Xmm[D->Rm].u32[0];
                float b; memcpy(&b, &bits, 4);
                Cpu->Xmm[D->Reg].u32[0] = EvalFpCmp(Cpu->Xmm[D->Reg].f32[0], b, imm) ? 0xFFFFFFFFu : 0;
            }
            else if (D->PF2)
            {
                ULONG64 bits = D->IsMem ? ReadU64(FinalEa(Cpu, D)) : Cpu->Xmm[D->Rm].u64[0];
                double b; memcpy(&b, &bits, 8);
                Cpu->Xmm[D->Reg].u64[0] = EvalFpCmp(Cpu->Xmm[D->Reg].f64[0], b, imm) ? ~0ULL : 0;
            }
            else if (D->P66)
            {
                EMU_XMM a = Cpu->Xmm[D->Reg], b = ReadXmmRm(Cpu, D);
                for (int i = 0; i < 2; ++i) Cpu->Xmm[D->Reg].u64[i] = EvalFpCmp(a.f64[i], b.f64[i], imm) ? ~0ULL : 0;
            }
            else
            {
                EMU_XMM a = Cpu->Xmm[D->Reg], b = ReadXmmRm(Cpu, D);
                for (int i = 0; i < 4; ++i) Cpu->Xmm[D->Reg].u32[i] = EvalFpCmp(a.f32[i], b.f32[i], imm) ? 0xFFFFFFFFu : 0;
            }
            return TRUE;
        }
        case 0xC6: /* SHUFPS / SHUFPD */
        {
            DecodeModRm(Cpu, D);
            UCHAR imm = FetchU8(D);
            EMU_XMM a = Cpu->Xmm[D->Reg], b = ReadXmmRm(Cpu, D), r;
            if (D->P66)
            {
                r.u64[0] = a.u64[imm & 1];
                r.u64[1] = b.u64[(imm >> 1) & 1];
            }
            else
            {
                r.u32[0] = a.u32[imm & 3];
                r.u32[1] = a.u32[(imm >> 2) & 3];
                r.u32[2] = b.u32[(imm >> 4) & 3];
                r.u32[3] = b.u32[(imm >> 6) & 3];
            }
            Cpu->Xmm[D->Reg] = r; return TRUE;
        }
        case 0x70: /* PSHUFD / PSHUFHW / PSHUFLW */
        {
            DecodeModRm(Cpu, D);
            UCHAR imm = FetchU8(D);
            EMU_XMM s = ReadXmmRm(Cpu, D), r = s;
            if (D->PF3) /* PSHUFHW */
                for (int i = 0; i < 4; ++i) r.u16[4 + i] = s.u16[4 + ((imm >> (2 * i)) & 3)];
            else if (D->PF2) /* PSHUFLW */
                for (int i = 0; i < 4; ++i) r.u16[i] = s.u16[(imm >> (2 * i)) & 3];
            else /* PSHUFD */
                for (int i = 0; i < 4; ++i) r.u32[i] = s.u32[(imm >> (2 * i)) & 3];
            Cpu->Xmm[D->Reg] = r; return TRUE;
        }
        case 0x71: case 0x72: case 0x73: /* PSRL/PSRA/PSLL imm8 */
        {
            DecodeModRm(Cpu, D);
            UCHAR imm = FetchU8(D);
            EMU_XMM v = Cpu->Xmm[D->Rm], r;
            RtlZeroMemory(&r, 16);
            int sub = D->Reg & 7;
            if (op == 0x71) /* word */
            {
                for (int i = 0; i < 8; ++i)
                {
                    if (sub == 2) r.u16[i] = (imm < 16) ? (v.u16[i] >> imm) : 0;
                    else if (sub == 4) r.i16[i] = (imm < 16) ? (v.i16[i] >> imm) : (v.i16[i] < 0 ? -1 : 0);
                    else if (sub == 6) r.u16[i] = (imm < 16) ? (USHORT)(v.u16[i] << imm) : 0;
                }
            }
            else if (op == 0x72) /* dword */
            {
                for (int i = 0; i < 4; ++i)
                {
                    if (sub == 2) r.u32[i] = (imm < 32) ? (v.u32[i] >> imm) : 0;
                    else if (sub == 4) r.i32[i] = (imm < 32) ? (v.i32[i] >> imm) : (v.i32[i] < 0 ? -1 : 0);
                    else if (sub == 6) r.u32[i] = (imm < 32) ? (v.u32[i] << imm) : 0;
                }
            }
            else /* qword / dqword */
            {
                if (sub == 2) for (int i = 0; i < 2; ++i) r.u64[i] = (imm < 64) ? (v.u64[i] >> imm) : 0;
                else if (sub == 6) for (int i = 0; i < 2; ++i) r.u64[i] = (imm < 64) ? (v.u64[i] << imm) : 0;
                else if (sub == 3) { int sh = imm > 16 ? 16 : imm; for (int i = 0; i + sh < 16; ++i) r.u8[i] = v.u8[i + sh]; }
                else if (sub == 7) { int sh = imm > 16 ? 16 : imm; for (int i = sh; i < 16; ++i) r.u8[i] = v.u8[i - sh]; }
            }
            Cpu->Xmm[D->Rm] = r; return TRUE;
        }
        /* --- Packed Integer SSE2 --- */
        case 0x60: /* PUNPCKLBW */
        {
            DecodeModRm(Cpu, D); EMU_XMM a = Cpu->Xmm[D->Reg], b = ReadXmmRm(Cpu, D), r;
            for (int i = 0; i < 8; ++i) { r.u8[2*i] = a.u8[i]; r.u8[2*i+1] = b.u8[i]; }
            Cpu->Xmm[D->Reg] = r; return TRUE;
        }
        case 0x61: /* PUNPCKLWD */
        {
            DecodeModRm(Cpu, D); EMU_XMM a = Cpu->Xmm[D->Reg], b = ReadXmmRm(Cpu, D), r;
            for (int i = 0; i < 4; ++i) { r.u16[2*i] = a.u16[i]; r.u16[2*i+1] = b.u16[i]; }
            Cpu->Xmm[D->Reg] = r; return TRUE;
        }
        case 0x62: /* PUNPCKLDQ */
        {
            DecodeModRm(Cpu, D); EMU_XMM a = Cpu->Xmm[D->Reg], b = ReadXmmRm(Cpu, D), r;
            for (int i = 0; i < 2; ++i) { r.u32[2*i] = a.u32[i]; r.u32[2*i+1] = b.u32[i]; }
            Cpu->Xmm[D->Reg] = r; return TRUE;
        }
        case 0x6C: /* PUNPCKLQDQ */
        {
            DecodeModRm(Cpu, D); EMU_XMM a = Cpu->Xmm[D->Reg], b = ReadXmmRm(Cpu, D), r;
            r.u64[0] = a.u64[0]; r.u64[1] = b.u64[0];
            Cpu->Xmm[D->Reg] = r; return TRUE;
        }
        case 0x68: /* PUNPCKHBW */
        {
            DecodeModRm(Cpu, D); EMU_XMM a = Cpu->Xmm[D->Reg], b = ReadXmmRm(Cpu, D), r;
            for (int i = 0; i < 8; ++i) { r.u8[2*i] = a.u8[8+i]; r.u8[2*i+1] = b.u8[8+i]; }
            Cpu->Xmm[D->Reg] = r; return TRUE;
        }
        case 0x69: /* PUNPCKHWD */
        {
            DecodeModRm(Cpu, D); EMU_XMM a = Cpu->Xmm[D->Reg], b = ReadXmmRm(Cpu, D), r;
            for (int i = 0; i < 4; ++i) { r.u16[2*i] = a.u16[4+i]; r.u16[2*i+1] = b.u16[4+i]; }
            Cpu->Xmm[D->Reg] = r; return TRUE;
        }
        case 0x6A: /* PUNPCKHDQ */
        {
            DecodeModRm(Cpu, D); EMU_XMM a = Cpu->Xmm[D->Reg], b = ReadXmmRm(Cpu, D), r;
            for (int i = 0; i < 2; ++i) { r.u32[2*i] = a.u32[2+i]; r.u32[2*i+1] = b.u32[2+i]; }
            Cpu->Xmm[D->Reg] = r; return TRUE;
        }
        case 0x6D: /* PUNPCKHQDQ */
        {
            DecodeModRm(Cpu, D); EMU_XMM a = Cpu->Xmm[D->Reg], b = ReadXmmRm(Cpu, D), r;
            r.u64[0] = a.u64[1]; r.u64[1] = b.u64[1];
            Cpu->Xmm[D->Reg] = r; return TRUE;
        }
        case 0x63: /* PACKSSWB */
        {
            DecodeModRm(Cpu, D); EMU_XMM a = Cpu->Xmm[D->Reg], b = ReadXmmRm(Cpu, D), r;
            for (int i = 0; i < 8; ++i) { r.i8[i] = SatI8(a.i16[i]); r.i8[8+i] = SatI8(b.i16[i]); }
            Cpu->Xmm[D->Reg] = r; return TRUE;
        }
        case 0x67: /* PACKUSWB */
        {
            DecodeModRm(Cpu, D); EMU_XMM a = Cpu->Xmm[D->Reg], b = ReadXmmRm(Cpu, D), r;
            for (int i = 0; i < 8; ++i) { r.u8[i] = SatU8(a.i16[i]); r.u8[8+i] = SatU8(b.i16[i]); }
            Cpu->Xmm[D->Reg] = r; return TRUE;
        }
        case 0x6B: /* PACKSSDW */
        {
            DecodeModRm(Cpu, D); EMU_XMM a = Cpu->Xmm[D->Reg], b = ReadXmmRm(Cpu, D), r;
            for (int i = 0; i < 4; ++i) { r.i16[i] = SatI16(a.i32[i]); r.i16[4+i] = SatI16(b.i32[i]); }
            Cpu->Xmm[D->Reg] = r; return TRUE;
        }
        case 0x64: case 0x65: case 0x66: /* PCMPGTB/W/D */
        case 0x74: case 0x75: case 0x76: /* PCMPEQB/W/D */
        {
            DecodeModRm(Cpu, D); EMU_XMM a = Cpu->Xmm[D->Reg], b = ReadXmmRm(Cpu, D), r;
            if (op == 0x74) for (int i = 0; i < 16; ++i) r.u8[i] = (a.u8[i] == b.u8[i]) ? 0xFF : 0;
            else if (op == 0x75) for (int i = 0; i < 8; ++i) r.u16[i] = (a.u16[i] == b.u16[i]) ? 0xFFFF : 0;
            else if (op == 0x76) for (int i = 0; i < 4; ++i) r.u32[i] = (a.u32[i] == b.u32[i]) ? 0xFFFFFFFFu : 0;
            else if (op == 0x64) for (int i = 0; i < 16; ++i) r.u8[i] = (a.i8[i] > b.i8[i]) ? 0xFF : 0;
            else if (op == 0x65) for (int i = 0; i < 8; ++i) r.u16[i] = (a.i16[i] > b.i16[i]) ? 0xFFFF : 0;
            else for (int i = 0; i < 4; ++i) r.u32[i] = (a.i32[i] > b.i32[i]) ? 0xFFFFFFFFu : 0;
            Cpu->Xmm[D->Reg] = r; return TRUE;
        }
        case 0xC4: /* PINSRW */
        {
            DecodeModRm(Cpu, D); UCHAR imm = FetchU8(D);
            Cpu->Xmm[D->Reg].u16[imm & 7] = (USHORT)ReadRm(Cpu, D, 2);
            return TRUE;
        }
        case 0xC5: /* PEXTRW r, xmm, imm8 */
        {
            DecodeModRm(Cpu, D); UCHAR imm = FetchU8(D);
            SetReg(Cpu, D->Reg, 4, 1, Cpu->Xmm[D->Rm].u16[imm & 7]);
            return TRUE;
        }
        case 0xD4: /* PADDQ */
        case 0xFC: case 0xFD: case 0xFE: /* PADDB/W/D */
        case 0xF8: case 0xF9: case 0xFA: case 0xFB: /* PSUBB/W/D/Q */
        case 0xDC: case 0xDD: case 0xD8: case 0xD9: /* PADDUS / PSUBUS */
        case 0xEC: case 0xED: case 0xE8: case 0xE9: /* PADDS / PSUBS */
        case 0xD5: case 0xE4: case 0xE5: case 0xF4: case 0xF5: /* PMULLW/HUW/HW/UDQ/ADDWD */
        case 0xDA: case 0xDE: case 0xEA: case 0xEE: /* PMINUB/MAXUB/MINSW/MAXSW */
        case 0xE0: case 0xE3: /* PAVGB/W */
        {
            DecodeModRm(Cpu, D); EMU_XMM a = Cpu->Xmm[D->Reg], b = ReadXmmRm(Cpu, D), r;
            switch (op)
            {
                case 0xFC: for (int i=0;i<16;++i) r.u8[i]=a.u8[i]+b.u8[i]; break;
                case 0xFD: for (int i=0;i<8;++i)  r.u16[i]=a.u16[i]+b.u16[i]; break;
                case 0xFE: for (int i=0;i<4;++i)  r.u32[i]=a.u32[i]+b.u32[i]; break;
                case 0xD4: for (int i=0;i<2;++i)  r.u64[i]=a.u64[i]+b.u64[i]; break;
                case 0xF8: for (int i=0;i<16;++i) r.u8[i]=a.u8[i]-b.u8[i]; break;
                case 0xF9: for (int i=0;i<8;++i)  r.u16[i]=a.u16[i]-b.u16[i]; break;
                case 0xFA: for (int i=0;i<4;++i)  r.u32[i]=a.u32[i]-b.u32[i]; break;
                case 0xFB: for (int i=0;i<2;++i)  r.u64[i]=a.u64[i]-b.u64[i]; break;
                case 0xDC: for (int i=0;i<16;++i) r.u8[i]=SatU8((LONG)a.u8[i]+b.u8[i]); break;
                case 0xDD: for (int i=0;i<8;++i)  r.u16[i]=SatU16((LONG)a.u16[i]+b.u16[i]); break;
                case 0xD8: for (int i=0;i<16;++i) r.u8[i]=SatU8((LONG)a.u8[i]-b.u8[i]); break;
                case 0xD9: for (int i=0;i<8;++i)  r.u16[i]=SatU16((LONG)a.u16[i]-b.u16[i]); break;
                case 0xEC: for (int i=0;i<16;++i) r.i8[i]=SatI8((LONG)a.i8[i]+b.i8[i]); break;
                case 0xED: for (int i=0;i<8;++i)  r.i16[i]=SatI16((LONG)a.i16[i]+b.i16[i]); break;
                case 0xE8: for (int i=0;i<16;++i) r.i8[i]=SatI8((LONG)a.i8[i]-b.i8[i]); break;
                case 0xE9: for (int i=0;i<8;++i)  r.i16[i]=SatI16((LONG)a.i16[i]-b.i16[i]); break;
                case 0xD5: for (int i=0;i<8;++i)  r.u16[i]=a.u16[i]*b.u16[i]; break;
                case 0xE4: for (int i=0;i<8;++i)  r.u16[i]=(USHORT)(((ULONG)a.u16[i]*b.u16[i])>>16); break;
                case 0xE5: for (int i=0;i<8;++i)  r.i16[i]=(SHORT)(((LONG)a.i16[i]*b.i16[i])>>16); break;
                case 0xF4: for (int i=0;i<2;++i)  r.u64[i]=(ULONG64)a.u32[2*i]*b.u32[2*i]; break;
                case 0xF5: for (int i=0;i<4;++i)  r.i32[i]=(LONG)a.i16[2*i]*b.i16[2*i]+(LONG)a.i16[2*i+1]*b.i16[2*i+1]; break;
                case 0xDA: for (int i=0;i<16;++i) r.u8[i]=a.u8[i]<b.u8[i]?a.u8[i]:b.u8[i]; break;
                case 0xDE: for (int i=0;i<16;++i) r.u8[i]=a.u8[i]>b.u8[i]?a.u8[i]:b.u8[i]; break;
                case 0xEA: for (int i=0;i<8;++i)  r.i16[i]=a.i16[i]<b.i16[i]?a.i16[i]:b.i16[i]; break;
                case 0xEE: for (int i=0;i<8;++i)  r.i16[i]=a.i16[i]>b.i16[i]?a.i16[i]:b.i16[i]; break;
                case 0xE0: for (int i=0;i<16;++i) r.u8[i]=(UCHAR)(((ULONG)a.u8[i]+b.u8[i]+1)>>1); break;
                default:   for (int i=0;i<8;++i)  r.u16[i]=(USHORT)(((ULONG)a.u16[i]+b.u16[i]+1)>>1); break;
            }
            Cpu->Xmm[D->Reg] = r; return TRUE;
        }
        case 0xD1: case 0xD2: case 0xD3: case 0xE1: case 0xE2: case 0xF1: case 0xF2: case 0xF3: /* PSRL/PSRA/PSLL xmm, xmm/m128 */
        {
            DecodeModRm(Cpu, D);
            EMU_XMM a = Cpu->Xmm[D->Reg], b = ReadXmmRm(Cpu, D), r;
            RtlZeroMemory(&r, 16);
            ULONG64 sh = b.u64[0];
            if (op == 0xD1) for (int i=0;i<8;++i) r.u16[i] = (sh < 16) ? (a.u16[i] >> sh) : 0;
            else if (op == 0xD2) for (int i=0;i<4;++i) r.u32[i] = (sh < 32) ? (a.u32[i] >> sh) : 0;
            else if (op == 0xD3) for (int i=0;i<2;++i) r.u64[i] = (sh < 64) ? (a.u64[i] >> sh) : 0;
            else if (op == 0xE1) for (int i=0;i<8;++i) r.i16[i] = (sh < 16) ? (a.i16[i] >> sh) : (a.i16[i] < 0 ? -1 : 0);
            else if (op == 0xE2) for (int i=0;i<4;++i) r.i32[i] = (sh < 32) ? (a.i32[i] >> sh) : (a.i32[i] < 0 ? -1 : 0);
            else if (op == 0xF1) for (int i=0;i<8;++i) r.u16[i] = (sh < 16) ? (USHORT)(a.u16[i] << sh) : 0;
            else if (op == 0xF2) for (int i=0;i<4;++i) r.u32[i] = (sh < 32) ? (a.u32[i] << sh) : 0;
            else for (int i=0;i<2;++i) r.u64[i] = (sh < 64) ? (a.u64[i] << sh) : 0;
            Cpu->Xmm[D->Reg] = r; return TRUE;
        }
        default:
            return FALSE;
    }
}

/* --- Main single-instruction step --- */

static VOID StepOne(EMU_CPU *Cpu)
{
    EMU_DECODE D;
    RtlZeroMemory(&D, sizeof(D));
    D.Rip = Cpu->Regs.Rip;
    Cpu->InsnRip = D.Rip;

    UCHAR op;
    for (;;)
    {
        op = FetchU8(&D);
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

    int sz = OpSize(&D);

    /* ALU r/m, r / r, r/m / AL/rAX, imm (0x00..0x3D) */
    if (op < 0x40 && (op & 7) < 6)
    {
        int alu = (op >> 3) & 7;
        int mode = op & 7;
        if (mode == 0) /* r/m8, r8 */
        {
            DecodeModRm(Cpu, &D);
            ULONG64 b = GetReg(Cpu, D.Reg, 1, D.Rex != 0);
            if (D.IsMem && D.Lock && alu != 7)
                AtomicAluMem(Cpu, FinalEa(Cpu, &D), alu, 1, b, FALSE);
            else
            {
                ULONG64 r = DoAlu(Cpu, alu, ReadRm(Cpu, &D, 1), b, 1);
                if (alu != 7) WriteRm(Cpu, &D, 1, r);
            }
        }
        else if (mode == 1) /* r/m, r */
        {
            DecodeModRm(Cpu, &D);
            ULONG64 b = GetReg(Cpu, D.Reg, sz, 1);
            if (D.IsMem && D.Lock && alu != 7)
                AtomicAluMem(Cpu, FinalEa(Cpu, &D), alu, sz, b, FALSE);
            else
            {
                ULONG64 r = DoAlu(Cpu, alu, ReadRm(Cpu, &D, sz), b, sz);
                if (alu != 7) WriteRm(Cpu, &D, sz, r);
            }
        }
        else if (mode == 2) /* r8, r/m8 */
        {
            DecodeModRm(Cpu, &D);
            ULONG64 r = DoAlu(Cpu, alu, GetReg(Cpu, D.Reg, 1, D.Rex != 0), ReadRm(Cpu, &D, 1), 1);
            if (alu != 7) SetReg(Cpu, D.Reg, 1, D.Rex != 0, r);
        }
        else if (mode == 3) /* r, r/m */
        {
            DecodeModRm(Cpu, &D);
            ULONG64 r = DoAlu(Cpu, alu, GetReg(Cpu, D.Reg, sz, 1), ReadRm(Cpu, &D, sz), sz);
            if (alu != 7) SetReg(Cpu, D.Reg, sz, 1, r);
        }
        else if (mode == 4) /* AL, imm8 */
        {
            ULONG64 imm = FetchU8(&D);
            ULONG64 r = DoAlu(Cpu, alu, GetReg(Cpu, EmuRax, 1, 0), imm, 1);
            if (alu != 7) SetReg(Cpu, EmuRax, 1, 0, r);
        }
        else /* rAX, imm32 */
        {
            ULONG64 imm = FetchImm(&D, sz);
            ULONG64 r = DoAlu(Cpu, alu, GetReg(Cpu, EmuRax, sz, 1), imm, sz);
            if (alu != 7) SetReg(Cpu, EmuRax, sz, 1, r);
        }
        Cpu->Regs.Rip = D.Rip;
        return;
    }

    /* PUSH r64 (50..57) */
    if ((op & 0xF8) == 0x50)
    {
        int r = (op & 7) | ((D.Rex & 1) ? 8 : 0);
        Push64(Cpu, Cpu->Regs.Gpr[r]);
        Cpu->Regs.Rip = D.Rip;
        return;
    }

    /* POP r64 (58..5F) */
    if ((op & 0xF8) == 0x58)
    {
        int r = (op & 7) | ((D.Rex & 1) ? 8 : 0);
        Cpu->Regs.Gpr[r] = Pop64(Cpu);
        Cpu->Regs.Rip = D.Rip;
        return;
    }

    /* Jcc rel8 (70..7F) */
    if ((op & 0xF0) == 0x70)
    {
        CHAR disp = (CHAR)FetchU8(&D);
        if (EvalCC(Cpu, op & 0xF)) D.Rip += (LONG64)disp;
        Cpu->Regs.Rip = D.Rip;
        return;
    }

    /* XCHG rAX, r (90..97) */
    if ((op & 0xF8) == 0x90)
    {
        int r = (op & 7) | ((D.Rex & 1) ? 8 : 0);
        if (r != 0 || D.P66 || (D.Rex & 8))
        {
            if (r != 0)
            {
                ULONG64 t = GetReg(Cpu, EmuRax, sz, 1);
                SetReg(Cpu, EmuRax, sz, 1, GetReg(Cpu, r, sz, 1));
                SetReg(Cpu, r, sz, 1, t);
            }
        }
        Cpu->Regs.Rip = D.Rip;
        return;
    }

    /* MOV r8, imm8 (B0..B7) */
    if ((op & 0xF8) == 0xB0)
    {
        int r = (op & 7) | ((D.Rex & 1) ? 8 : 0);
        SetReg(Cpu, r, 1, D.Rex != 0, FetchU8(&D));
        Cpu->Regs.Rip = D.Rip;
        return;
    }

    /* MOV r, imm16/32/64 (B8..BF) */
    if ((op & 0xF8) == 0xB8)
    {
        int r = (op & 7) | ((D.Rex & 1) ? 8 : 0);
        ULONG64 v = (sz == 8) ? FetchU64(&D) : (sz == 2 ? FetchU16(&D) : FetchU32(&D));
        SetReg(Cpu, r, sz, 1, v);
        Cpu->Regs.Rip = D.Rip;
        return;
    }

    switch (op)
    {
        case 0x0F:
            if (!Exec0F(Cpu, &D)) goto illegal;
            Cpu->Regs.Rip = D.Rip;
            return;

        case 0x63: /* MOVSXD r, r/m32 */
            DecodeModRm(Cpu, &D);
            SetReg(Cpu, D.Reg, sz, 1, (ULONG64)(LONG64)(LONG)ReadRm(Cpu, &D, 4));
            Cpu->Regs.Rip = D.Rip;
            return;

        case 0x68: /* PUSH imm32 */
            Push64(Cpu, (ULONG64)(LONG64)(LONG)FetchU32(&D));
            Cpu->Regs.Rip = D.Rip;
            return;

        case 0x6A: /* PUSH imm8 */
            Push64(Cpu, (ULONG64)(LONG64)(CHAR)FetchU8(&D));
            Cpu->Regs.Rip = D.Rip;
            return;

        case 0x69: /* IMUL r, r/m, imm32 */
        case 0x6B: /* IMUL r, r/m, imm8 */
        {
            DecodeModRm(Cpu, &D);
            LONG64 imm = (op == 0x6B) ? (LONG64)(CHAR)FetchU8(&D) : SignExt(FetchImm(&D, sz), sz);
            LONG64 a = SignExt(ReadRm(Cpu, &D, sz), sz);
            __int128 prod = (__int128)a * (__int128)imm;
            ULONG64 r = MaskSize((ULONG64)prod, sz);
            BOOLEAN ovf = ((__int128)SignExt(r, sz) != prod);
            SetReg(Cpu, D.Reg, sz, 1, r);
            Cpu->EFlags = (Cpu->EFlags & ~(CF_BIT | OF_BIT)) | (ovf ? (CF_BIT | OF_BIT) : 0);
            Cpu->Regs.Rip = D.Rip;
            return;
        }

        case 0x80: case 0x81: case 0x83: /* ALU r/m, imm */
        {
            int asz = (op == 0x80) ? 1 : sz;
            DecodeModRm(Cpu, &D);
            ULONG64 imm = (op == 0x80) ? FetchU8(&D) : (op == 0x83 ? (ULONG64)(LONG64)(CHAR)FetchU8(&D) : FetchImm(&D, sz));
            int alu = D.Reg & 7;
            if (D.IsMem && D.Lock && alu != 7)
                AtomicAluMem(Cpu, FinalEa(Cpu, &D), alu, asz, imm, FALSE);
            else
            {
                ULONG64 r = DoAlu(Cpu, alu, ReadRm(Cpu, &D, asz), imm, asz);
                if (alu != 7) WriteRm(Cpu, &D, asz, r);
            }
            Cpu->Regs.Rip = D.Rip;
            return;
        }

        case 0x84: /* TEST r/m8, r8 */
            DecodeModRm(Cpu, &D);
            DoLogic(Cpu, ReadRm(Cpu, &D, 1) & GetReg(Cpu, D.Reg, 1, D.Rex != 0), 1);
            Cpu->Regs.Rip = D.Rip;
            return;

        case 0x85: /* TEST r/m, r */
            DecodeModRm(Cpu, &D);
            DoLogic(Cpu, ReadRm(Cpu, &D, sz) & GetReg(Cpu, D.Reg, sz, 1), sz);
            Cpu->Regs.Rip = D.Rip;
            return;

        case 0x86: /* XCHG r/m8, r8 */
        case 0x87: /* XCHG r/m, r */
        {
            int xsz = (op == 0x86) ? 1 : sz;
            DecodeModRm(Cpu, &D);
            ULONG64 v = GetReg(Cpu, D.Reg, xsz, D.Rex != 0);
            if (D.IsMem)
            {
                ULONG64 addr = FinalEa(Cpu, &D);
                ULONG64 old;
                if (xsz == 1) old = __atomic_exchange_n((volatile UCHAR *)(ULONG_PTR)addr, (UCHAR)v, __ATOMIC_SEQ_CST);
                else if (xsz == 2) old = __atomic_exchange_n((volatile USHORT *)(ULONG_PTR)addr, (USHORT)v, __ATOMIC_SEQ_CST);
                else if (xsz == 4) old = __atomic_exchange_n((volatile ULONG *)(ULONG_PTR)addr, (ULONG)v, __ATOMIC_SEQ_CST);
                else old = __atomic_exchange_n((volatile ULONG64 *)(ULONG_PTR)addr, v, __ATOMIC_SEQ_CST);
                SetReg(Cpu, D.Reg, xsz, D.Rex != 0, old);
            }
            else
            {
                ULONG64 old = GetReg(Cpu, D.Rm, xsz, D.Rex != 0);
                SetReg(Cpu, D.Rm, xsz, D.Rex != 0, v);
                SetReg(Cpu, D.Reg, xsz, D.Rex != 0, old);
            }
            Cpu->Regs.Rip = D.Rip;
            return;
        }

        case 0x88: /* MOV r/m8, r8 */
            DecodeModRm(Cpu, &D);
            WriteRm(Cpu, &D, 1, GetReg(Cpu, D.Reg, 1, D.Rex != 0));
            Cpu->Regs.Rip = D.Rip;
            return;

        case 0x89: /* MOV r/m, r */
            DecodeModRm(Cpu, &D);
            WriteRm(Cpu, &D, sz, GetReg(Cpu, D.Reg, sz, 1));
            Cpu->Regs.Rip = D.Rip;
            return;

        case 0x8A: /* MOV r8, r/m8 */
            DecodeModRm(Cpu, &D);
            SetReg(Cpu, D.Reg, 1, D.Rex != 0, ReadRm(Cpu, &D, 1));
            Cpu->Regs.Rip = D.Rip;
            return;

        case 0x8B: /* MOV r, r/m */
            DecodeModRm(Cpu, &D);
            SetReg(Cpu, D.Reg, sz, 1, ReadRm(Cpu, &D, sz));
            Cpu->Regs.Rip = D.Rip;
            return;

        case 0x8C: /* MOV r/m16, Sreg */
            DecodeModRm(Cpu, &D);
            WriteRm(Cpu, &D, 2, (D.Reg & 7) == 1 ? EMU_SEG_CODE : EMU_SEG_DATA);
            Cpu->Regs.Rip = D.Rip;
            return;

        case 0x8D: /* LEA r, m */
            DecodeModRm(Cpu, &D);
            SetReg(Cpu, D.Reg, sz, 1, FinalEa(Cpu, &D) - SegBase(Cpu, D.Seg));
            Cpu->Regs.Rip = D.Rip;
            return;

        case 0x8F: /* POP r/m64: Intel SDM computes EA using RSP AFTER RSP += 8 */
        {
            ULONG64 val = Pop64(Cpu);
            DecodeModRm(Cpu, &D);
            WriteRm(Cpu, &D, 8, val);
            Cpu->Regs.Rip = D.Rip;
            return;
        }

        case 0x98: /* CBW / CWDE / CDQE */
            if (sz == 2) SetReg(Cpu, EmuRax, 2, 1, (ULONG64)(SHORT)(CHAR)Cpu->Regs.Gpr[EmuRax]);
            else if (sz == 4) SetReg(Cpu, EmuRax, 4, 1, (ULONG64)(LONG)(SHORT)Cpu->Regs.Gpr[EmuRax]);
            else Cpu->Regs.Gpr[EmuRax] = (ULONG64)(LONG64)(LONG)Cpu->Regs.Gpr[EmuRax];
            Cpu->Regs.Rip = D.Rip;
            return;

        case 0x99: /* CWD / CDQ / CQO */
            if (sz == 2) SetReg(Cpu, EmuRdx, 2, 1, ((SHORT)Cpu->Regs.Gpr[EmuRax] < 0) ? 0xFFFFu : 0);
            else if (sz == 4) SetReg(Cpu, EmuRdx, 4, 1, ((LONG)Cpu->Regs.Gpr[EmuRax] < 0) ? 0xFFFFFFFFu : 0);
            else Cpu->Regs.Gpr[EmuRdx] = ((LONG64)Cpu->Regs.Gpr[EmuRax] < 0) ? ~0ULL : 0ULL;
            Cpu->Regs.Rip = D.Rip;
            return;

        case 0x9C: /* PUSHFQ */
            Push64(Cpu, Cpu->EFlags);
            Cpu->Regs.Rip = D.Rip;
            return;

        case 0x9D: /* POPFQ */
            Cpu->EFlags = ((ULONG)Pop64(Cpu) & 0x00240DD5u) | 0x202u;
            Cpu->Regs.Rip = D.Rip;
            return;

        case 0x9E: /* SAHF */
            Cpu->EFlags = (Cpu->EFlags & ~0xD5u) | (((ULONG)(Cpu->Regs.Gpr[EmuRax] >> 8)) & 0xD5u);
            Cpu->Regs.Rip = D.Rip;
            return;

        case 0x9F: /* LAHF */
            SetReg8(Cpu, 4, 0, (UCHAR)((Cpu->EFlags & 0xD5u) | 2u));
            Cpu->Regs.Rip = D.Rip;
            return;

        case 0xA0: case 0xA1: /* MOV AL/rAX, moffs */
        {
            int msz = (op == 0xA0) ? 1 : sz;
            ULONG64 addr = (D.P67 ? FetchU32(&D) : FetchU64(&D)) + SegBase(Cpu, D.Seg);
            SetReg(Cpu, EmuRax, msz, 1, ReadSized(addr, msz));
            Cpu->Regs.Rip = D.Rip;
            return;
        }

        case 0xA2: case 0xA3: /* MOV moffs, AL/rAX */
        {
            int msz = (op == 0xA2) ? 1 : sz;
            ULONG64 addr = (D.P67 ? FetchU32(&D) : FetchU64(&D)) + SegBase(Cpu, D.Seg);
            WriteSized(addr, msz, GetReg(Cpu, EmuRax, msz, 1));
            Cpu->Regs.Rip = D.Rip;
            return;
        }

        case 0xA4: case 0xA5: /* MOVS */
        case 0xA6: case 0xA7: /* CMPS */
        case 0xAA: case 0xAB: /* STOS */
        case 0xAC: case 0xAD: /* LODS */
        case 0xAE: case 0xAF: /* SCAS */
        {
            int ssz = (op & 1) ? sz : 1;
            LONG64 step = (Cpu->EFlags & DF_BIT) ? -(LONG64)ssz : (LONG64)ssz;
            BOOLEAN rep = D.PF3 || D.PF2;
            ULONG64 count = rep ? Cpu->Regs.Gpr[EmuRcx] : 1;

            /* Fast 64-bit bulk paths for forward REP MOVS* and REP STOSB/STOSQ */
            if (rep && !(Cpu->EFlags & DF_BIT) && count > 0)
            {
                if (op == 0xA4 || op == 0xA5)
                {
                    ULONG64 total = count * (ULONG64)ssz;
                    PUCHAR dst = (PUCHAR)(ULONG_PTR)Cpu->Regs.Gpr[EmuRdi];
                    const UCHAR *src = (const UCHAR *)(ULONG_PTR)Cpu->Regs.Gpr[EmuRsi];
                    if (dst < src || dst >= src + total)
                    {
                        ULONG64 n = total;
                        if ((((ULONG_PTR)dst | (ULONG_PTR)src) & 7u) == 0)
                        {
                            ULONG64 *dq = (ULONG64 *)dst;
                            const ULONG64 *sq = (const ULONG64 *)src;
                            while (n >= 8) { *dq++ = *sq++; n -= 8; }
                            dst = (PUCHAR)dq;
                            src = (const UCHAR *)sq;
                        }
                        while (n--) *dst++ = *src++;
                    }
                    else
                    {
                        for (ULONG64 i = 0; i < total; ++i) dst[i] = src[i];
                    }
                    Cpu->Regs.Gpr[EmuRsi] += total;
                    Cpu->Regs.Gpr[EmuRdi] += total;
                    Cpu->Regs.Gpr[EmuRcx] = 0;
                    Cpu->Regs.Rip = D.Rip;
                    return;
                }
                if (op == 0xAA) /* REP STOSB */
                {
                    PUCHAR dst = (PUCHAR)(ULONG_PTR)Cpu->Regs.Gpr[EmuRdi];
                    UCHAR b = (UCHAR)Cpu->Regs.Gpr[EmuRax];
                    ULONG64 n = count;
                    while (n > 0 && ((ULONG_PTR)dst & 7u) != 0) { *dst++ = b; n--; }
                    if (n >= 8)
                    {
                        ULONG64 fill = (ULONG64)b * 0x0101010101010101ULL;
                        ULONG64 *dq = (ULONG64 *)dst;
                        while (n >= 8) { *dq++ = fill; n -= 8; }
                        dst = (PUCHAR)dq;
                    }
                    while (n--) *dst++ = b;
                    Cpu->Regs.Gpr[EmuRdi] += count;
                    Cpu->Regs.Gpr[EmuRcx] = 0;
                    Cpu->Regs.Rip = D.Rip;
                    return;
                }
                if (op == 0xAB && ssz == 8 && (Cpu->Regs.Gpr[EmuRdi] & 7u) == 0) /* aligned REP STOSQ */
                {
                    ULONG64 *dq = (ULONG64 *)(ULONG_PTR)Cpu->Regs.Gpr[EmuRdi];
                    ULONG64 fill = Cpu->Regs.Gpr[EmuRax];
                    for (ULONG64 i = 0; i < count; ++i) dq[i] = fill;
                    Cpu->Regs.Gpr[EmuRdi] += count * 8u;
                    Cpu->Regs.Gpr[EmuRcx] = 0;
                    Cpu->Regs.Rip = D.Rip;
                    return;
                }
            }
            while (count--)
            {
                if (op == 0xA4 || op == 0xA5)
                {
                    ULONG64 v = ReadSized(Cpu->Regs.Gpr[EmuRsi], ssz);
                    WriteSized(Cpu->Regs.Gpr[EmuRdi], ssz, v);
                    Cpu->Regs.Gpr[EmuRsi] += step;
                    Cpu->Regs.Gpr[EmuRdi] += step;
                }
                else if (op == 0xAA || op == 0xAB)
                {
                    WriteSized(Cpu->Regs.Gpr[EmuRdi], ssz, GetReg(Cpu, EmuRax, ssz, 1));
                    Cpu->Regs.Gpr[EmuRdi] += step;
                }
                else if (op == 0xAC || op == 0xAD)
                {
                    SetReg(Cpu, EmuRax, ssz, 1, ReadSized(Cpu->Regs.Gpr[EmuRsi], ssz));
                    Cpu->Regs.Gpr[EmuRsi] += step;
                }
                else if (op == 0xA6 || op == 0xA7)
                {
                    ULONG64 a = ReadSized(Cpu->Regs.Gpr[EmuRsi], ssz);
                    ULONG64 b = ReadSized(Cpu->Regs.Gpr[EmuRdi], ssz);
                    Cpu->Regs.Gpr[EmuRsi] += step;
                    Cpu->Regs.Gpr[EmuRdi] += step;
                    DoSub(Cpu, a, b, ssz, 0);
                    if (rep)
                    {
                        if (D.PF3 && !(Cpu->EFlags & ZF_BIT)) break;
                        if (D.PF2 && (Cpu->EFlags & ZF_BIT)) break;
                    }
                }
                else /* SCAS */
                {
                    ULONG64 a = GetReg(Cpu, EmuRax, ssz, 1);
                    ULONG64 b = ReadSized(Cpu->Regs.Gpr[EmuRdi], ssz);
                    Cpu->Regs.Gpr[EmuRdi] += step;
                    DoSub(Cpu, a, b, ssz, 0);
                    if (rep)
                    {
                        if (D.PF3 && !(Cpu->EFlags & ZF_BIT)) break;
                        if (D.PF2 && (Cpu->EFlags & ZF_BIT)) break;
                    }
                }
            }
            if (rep) Cpu->Regs.Gpr[EmuRcx] = count + 1;
            if (rep && (op == 0xA4 || op == 0xA5 || op == 0xAA || op == 0xAB || op == 0xAC || op == 0xAD))
                Cpu->Regs.Gpr[EmuRcx] = 0;
            Cpu->Regs.Rip = D.Rip;
            return;
        }

        case 0xA8: /* TEST AL, imm8 */
            DoLogic(Cpu, GetReg(Cpu, EmuRax, 1, 0) & FetchU8(&D), 1);
            Cpu->Regs.Rip = D.Rip;
            return;

        case 0xA9: /* TEST rAX, imm32 */
            DoLogic(Cpu, GetReg(Cpu, EmuRax, sz, 1) & FetchImm(&D, sz), sz);
            Cpu->Regs.Rip = D.Rip;
            return;

        case 0xC0: case 0xC1: /* Shift r/m, imm8 */
        {
            int ssz = (op == 0xC0) ? 1 : sz;
            DecodeModRm(Cpu, &D);
            UCHAR imm = FetchU8(&D);
            ULONG64 r = DoShift(Cpu, D.Reg & 7, ReadRm(Cpu, &D, ssz), imm, ssz);
            WriteRm(Cpu, &D, ssz, r);
            Cpu->Regs.Rip = D.Rip;
            return;
        }

        case 0xC2: /* RET imm16 */
        {
            USHORT imm = FetchU16(&D);
            Cpu->Regs.Rip = Pop64(Cpu);
            Cpu->Regs.Gpr[EmuRsp] += imm;
            return;
        }

        case 0xC3: /* RET */
            Cpu->Regs.Rip = Pop64(Cpu);
            return;

        case 0xC6: /* MOV r/m8, imm8 */
            DecodeModRm(Cpu, &D);
            WriteRm(Cpu, &D, 1, FetchU8(&D));
            Cpu->Regs.Rip = D.Rip;
            return;

        case 0xC7: /* MOV r/m, imm32 */
            DecodeModRm(Cpu, &D);
            WriteRm(Cpu, &D, sz, FetchImm(&D, sz));
            Cpu->Regs.Rip = D.Rip;
            return;

        case 0xC8: /* ENTER */
        {
            USHORT alloc = FetchU16(&D);
            UCHAR level = FetchU8(&D) & 31;
            Push64(Cpu, Cpu->Regs.Gpr[EmuRbp]);
            ULONG64 frame = Cpu->Regs.Gpr[EmuRsp];
            if (level > 0)
            {
                for (int i = 1; i < level; ++i)
                {
                    Cpu->Regs.Gpr[EmuRbp] -= 8;
                    Push64(Cpu, ReadU64(Cpu->Regs.Gpr[EmuRbp]));
                }
                Push64(Cpu, frame);
            }
            Cpu->Regs.Gpr[EmuRbp] = frame;
            Cpu->Regs.Gpr[EmuRsp] -= alloc;
            Cpu->Regs.Rip = D.Rip;
            return;
        }

        case 0xC9: /* LEAVE */
            Cpu->Regs.Gpr[EmuRsp] = Cpu->Regs.Gpr[EmuRbp];
            Cpu->Regs.Gpr[EmuRbp] = Pop64(Cpu);
            Cpu->Regs.Rip = D.Rip;
            return;

        case 0xCC: /* INT 3 */
            RaiseGuestException(Cpu, STATUS_BREAKPOINT, 0, 0, 0);
            return;

        case 0xCD: /* INT imm8 */
        {
            UCHAR vec = FetchU8(&D);
            EXCEPTION_RECORD Rec;
            RtlZeroMemory(&Rec, sizeof(Rec));
            Rec.ExceptionAddress = (PVOID)(ULONG_PTR)Cpu->InsnRip;
            Rec.ExceptionCode = STATUS_PRIVILEGED_INSTRUCTION;
            Cpu->Regs.Rip = Cpu->InsnRip;
            if (!EmuSoftwareInterrupt((PEMU_THREAD)Cpu->Owner, vec, &Rec))
                RaiseGuestException(Cpu, Rec.ExceptionCode, 0, 0, 0);
            return;
        }

        case 0xD0: case 0xD1: case 0xD2: case 0xD3: /* Shift r/m, 1 / CL */
        {
            int ssz = (op & 1) ? sz : 1;
            DecodeModRm(Cpu, &D);
            ULONG c = (op >= 0xD2) ? (ULONG)(Cpu->Regs.Gpr[EmuRcx] & 0xFFu) : 1u;
            ULONG64 r = DoShift(Cpu, D.Reg & 7, ReadRm(Cpu, &D, ssz), c, ssz);
            WriteRm(Cpu, &D, ssz, r);
            Cpu->Regs.Rip = D.Rip;
            return;
        }

        case 0xE8: /* CALL rel32 */
        {
            LONG disp = (LONG)FetchU32(&D);
            Push64(Cpu, D.Rip);
            Cpu->Regs.Rip = D.Rip + (LONG64)disp;
            return;
        }

        case 0xE9: /* JMP rel32 */
        {
            LONG disp = (LONG)FetchU32(&D);
            Cpu->Regs.Rip = D.Rip + (LONG64)disp;
            return;
        }

        case 0xEB: /* JMP rel8 */
        {
            CHAR disp = (CHAR)FetchU8(&D);
            Cpu->Regs.Rip = D.Rip + (LONG64)disp;
            return;
        }

        case 0xE3: /* JRCXZ / JECXZ */
        {
            CHAR disp = (CHAR)FetchU8(&D);
            ULONG64 c = D.P67 ? (ULONG)Cpu->Regs.Gpr[EmuRcx] : Cpu->Regs.Gpr[EmuRcx];
            if (c == 0) D.Rip += (LONG64)disp;
            Cpu->Regs.Rip = D.Rip;
            return;
        }

        case 0xF5: Cpu->EFlags ^= CF_BIT; Cpu->Regs.Rip = D.Rip; return;
        case 0xF8: Cpu->EFlags &= ~CF_BIT; Cpu->Regs.Rip = D.Rip; return;
        case 0xF9: Cpu->EFlags |= CF_BIT; Cpu->Regs.Rip = D.Rip; return;
        case 0xFC: Cpu->EFlags &= ~DF_BIT; Cpu->Regs.Rip = D.Rip; return;
        case 0xFD: Cpu->EFlags |= DF_BIT; Cpu->Regs.Rip = D.Rip; return;

        case 0xF6: case 0xF7: /* TEST / NOT / NEG / MUL / IMUL / DIV / IDIV */
        {
            int gsz = (op == 0xF6) ? 1 : sz;
            DecodeModRm(Cpu, &D);
            int sub = D.Reg & 7;
            if (sub == 0 || sub == 1) /* TEST r/m, imm */
            {
                ULONG64 imm = (op == 0xF6) ? FetchU8(&D) : FetchImm(&D, sz);
                DoLogic(Cpu, ReadRm(Cpu, &D, gsz) & imm, gsz);
            }
            else if (sub == 2) /* NOT */
            {
                WriteRm(Cpu, &D, gsz, ~ReadRm(Cpu, &D, gsz));
            }
            else if (sub == 3) /* NEG */
            {
                ULONG64 v = ReadRm(Cpu, &D, gsz);
                ULONG64 r = DoSub(Cpu, 0, v, gsz, 0);
                Cpu->EFlags = (Cpu->EFlags & ~CF_BIT) | (v != 0 ? CF_BIT : 0);
                WriteRm(Cpu, &D, gsz, r);
            }
            else if (sub == 4) /* MUL */
            {
                ULONG64 a = GetReg(Cpu, EmuRax, gsz, 0);
                ULONG64 b = ReadRm(Cpu, &D, gsz);
                unsigned __int128 prod = (unsigned __int128)a * (unsigned __int128)b;
                BOOLEAN ovf;
                if (gsz == 1) { SetReg(Cpu, EmuRax, 2, 0, (ULONG64)prod); ovf = ((prod >> 8) != 0); }
                else if (gsz == 2) { SetReg(Cpu, EmuRax, 2, 0, (ULONG64)prod); SetReg(Cpu, EmuRdx, 2, 0, (ULONG64)(prod >> 16)); ovf = ((prod >> 16) != 0); }
                else if (gsz == 4) { SetReg(Cpu, EmuRax, 4, 1, (ULONG64)prod); SetReg(Cpu, EmuRdx, 4, 1, (ULONG64)(prod >> 32)); ovf = ((prod >> 32) != 0); }
                else { Cpu->Regs.Gpr[EmuRax] = (ULONG64)prod; Cpu->Regs.Gpr[EmuRdx] = (ULONG64)(prod >> 64); ovf = ((prod >> 64) != 0); }
                Cpu->EFlags = (Cpu->EFlags & ~(CF_BIT | OF_BIT)) | (ovf ? (CF_BIT | OF_BIT) : 0);
            }
            else if (sub == 5) /* IMUL */
            {
                LONG64 a = SignExt(GetReg(Cpu, EmuRax, gsz, 0), gsz);
                LONG64 b = SignExt(ReadRm(Cpu, &D, gsz), gsz);
                __int128 prod = (__int128)a * (__int128)b;
                BOOLEAN ovf = ((__int128)SignExt((ULONG64)prod, gsz) != prod);
                if (gsz == 1) SetReg(Cpu, EmuRax, 2, 0, (ULONG64)prod);
                else if (gsz == 2) { SetReg(Cpu, EmuRax, 2, 0, (ULONG64)prod); SetReg(Cpu, EmuRdx, 2, 0, (ULONG64)(prod >> 16)); }
                else if (gsz == 4) { SetReg(Cpu, EmuRax, 4, 1, (ULONG64)prod); SetReg(Cpu, EmuRdx, 4, 1, (ULONG64)(prod >> 32)); }
                else { Cpu->Regs.Gpr[EmuRax] = (ULONG64)prod; Cpu->Regs.Gpr[EmuRdx] = (ULONG64)(prod >> 64); }
                Cpu->EFlags = (Cpu->EFlags & ~(CF_BIT | OF_BIT)) | (ovf ? (CF_BIT | OF_BIT) : 0);
            }
            else if (sub == 6) /* DIV */
            {
                ULONG64 d = ReadRm(Cpu, &D, gsz);
                if (d == 0) { RaiseGuestException(Cpu, STATUS_INTEGER_DIVIDE_BY_ZERO, 0, 0, 0); return; }
                if (gsz == 1)
                {
                    ULONG num = (USHORT)Cpu->Regs.Gpr[EmuRax];
                    SetReg8(Cpu, EmuRax, 0, (UCHAR)(num / d));
                    SetReg8(Cpu, 4, 0, (UCHAR)(num % d));
                }
                else if (gsz == 2)
                {
                    ULONG num = ((ULONG)(USHORT)Cpu->Regs.Gpr[EmuRdx] << 16) | (USHORT)Cpu->Regs.Gpr[EmuRax];
                    SetReg(Cpu, EmuRax, 2, 0, num / d);
                    SetReg(Cpu, EmuRdx, 2, 0, num % d);
                }
                else if (gsz == 4)
                {
                    ULONG64 num = ((ULONG64)(ULONG)Cpu->Regs.Gpr[EmuRdx] << 32) | (ULONG)Cpu->Regs.Gpr[EmuRax];
                    SetReg(Cpu, EmuRax, 4, 1, num / d);
                    SetReg(Cpu, EmuRdx, 4, 1, num % d);
                }
                else
                {
                    unsigned __int128 num = ((unsigned __int128)Cpu->Regs.Gpr[EmuRdx] << 64) | Cpu->Regs.Gpr[EmuRax];
                    Cpu->Regs.Gpr[EmuRax] = (ULONG64)(num / d);
                    Cpu->Regs.Gpr[EmuRdx] = (ULONG64)(num % d);
                }
            }
            else /* IDIV */
            {
                LONG64 d = SignExt(ReadRm(Cpu, &D, gsz), gsz);
                if (d == 0) { RaiseGuestException(Cpu, STATUS_INTEGER_DIVIDE_BY_ZERO, 0, 0, 0); return; }
                if (gsz == 1)
                {
                    LONG num = (SHORT)Cpu->Regs.Gpr[EmuRax];
                    SetReg8(Cpu, EmuRax, 0, (UCHAR)(num / d));
                    SetReg8(Cpu, 4, 0, (UCHAR)(num % d));
                }
                else if (gsz == 2)
                {
                    LONG num = (LONG)(((ULONG)(USHORT)Cpu->Regs.Gpr[EmuRdx] << 16) | (USHORT)Cpu->Regs.Gpr[EmuRax]);
                    SetReg(Cpu, EmuRax, 2, 0, (ULONG64)(num / d));
                    SetReg(Cpu, EmuRdx, 2, 0, (ULONG64)(num % d));
                }
                else if (gsz == 4)
                {
                    LONG64 num = (LONG64)(((ULONG64)(ULONG)Cpu->Regs.Gpr[EmuRdx] << 32) | (ULONG)Cpu->Regs.Gpr[EmuRax]);
                    SetReg(Cpu, EmuRax, 4, 1, (ULONG64)(num / d));
                    SetReg(Cpu, EmuRdx, 4, 1, (ULONG64)(num % d));
                }
                else
                {
                    __int128 num = ((__int128)(LONG64)Cpu->Regs.Gpr[EmuRdx] << 64) | Cpu->Regs.Gpr[EmuRax];
                    Cpu->Regs.Gpr[EmuRax] = (ULONG64)(LONG64)(num / d);
                    Cpu->Regs.Gpr[EmuRdx] = (ULONG64)(LONG64)(num % d);
                }
            }
            Cpu->Regs.Rip = D.Rip;
            return;
        }

        case 0xFE: /* INC / DEC r/m8 */
        {
            DecodeModRm(Cpu, &D);
            int sub = D.Reg & 7;
            if (D.IsMem && D.Lock)
                AtomicAluMem(Cpu, FinalEa(Cpu, &D), (sub == 0) ? 0 : 5, 1, 1, TRUE);
            else
            {
                ULONG oldCf = Cpu->EFlags & CF_BIT;
                ULONG64 v = ReadRm(Cpu, &D, 1);
                ULONG64 r = (sub == 0) ? DoAdd(Cpu, v, 1, 1, 0) : DoSub(Cpu, v, 1, 1, 0);
                Cpu->EFlags = (Cpu->EFlags & ~CF_BIT) | oldCf;
                WriteRm(Cpu, &D, 1, r);
            }
            Cpu->Regs.Rip = D.Rip;
            return;
        }

        case 0xFF: /* INC / DEC / CALL / JMP / PUSH */
        {
            DecodeModRm(Cpu, &D);
            int sub = D.Reg & 7;
            if (sub == 0 || sub == 1)
            {
                if (D.IsMem && D.Lock)
                    AtomicAluMem(Cpu, FinalEa(Cpu, &D), (sub == 0) ? 0 : 5, sz, 1, TRUE);
                else
                {
                    ULONG oldCf = Cpu->EFlags & CF_BIT;
                    ULONG64 v = ReadRm(Cpu, &D, sz);
                    ULONG64 r = (sub == 0) ? DoAdd(Cpu, v, 1, sz, 0) : DoSub(Cpu, v, 1, sz, 0);
                    Cpu->EFlags = (Cpu->EFlags & ~CF_BIT) | oldCf;
                    WriteRm(Cpu, &D, sz, r);
                }
                Cpu->Regs.Rip = D.Rip;
                return;
            }
            else if (sub == 2) /* CALL r/m64 */
            {
                ULONG64 target = ReadRm(Cpu, &D, 8);
                if (EmuTraceWorker > 0 && EmuTraceWorker <= 25)
                {
                    LONG c = InterlockedIncrement(&EmuTraceWorker);
                    DbgPrint("EMU-ICALL #%ld: from=%p -> %p (rcx=%p rdx=%p)\n",
                             c, (PVOID)(ULONG_PTR)Cpu->InsnRip, (PVOID)(ULONG_PTR)target,
                             (PVOID)(ULONG_PTR)Cpu->Regs.Gpr[EmuRcx], (PVOID)(ULONG_PTR)Cpu->Regs.Gpr[EmuRdx]);
                }
                Push64(Cpu, D.Rip);
                Cpu->Regs.Rip = target;
                return;
            }
            else if (sub == 4) /* JMP r/m64 */
            {
                Cpu->Regs.Rip = ReadRm(Cpu, &D, 8);
                return;
            }
            else if (sub == 6) /* PUSH r/m64 */
            {
                Push64(Cpu, ReadRm(Cpu, &D, 8));
                Cpu->Regs.Rip = D.Rip;
                return;
            }
            goto illegal;
        }

        case 0x8E: /* MOV Sreg, r/m16 (no-op in flat 64-bit user mode) */
        {
            DecodeModRm(Cpu, &D);
            (void)ReadRm(Cpu, &D, 2);
            Cpu->Regs.Rip = D.Rip;
            return;
        }
        case 0x9B: /* WAIT / FWAIT */
            Cpu->Regs.Rip = D.Rip;
            return;

        case 0xD8: case 0xD9: case 0xDA: case 0xDB:
        case 0xDC: case 0xDD: case 0xDE: case 0xDF:
        {
            DecodeModRm(Cpu, &D);
            int reg = D.Reg & 7;
            int rm = D.Rm & 7;
            #define ST(i) (Cpu->St[(Cpu->FpTop + (i)) & 7])
            #define FPPUSH(v) do { Cpu->FpTop = (Cpu->FpTop - 1) & 7; Cpu->St[Cpu->FpTop] = (v); Cpu->Fsw = (USHORT)((Cpu->Fsw & ~0x3800u) | ((Cpu->FpTop & 7) << 11)); } while (0)
            #define FPPOP() do { Cpu->FpTop = (Cpu->FpTop + 1) & 7; Cpu->Fsw = (USHORT)((Cpu->Fsw & ~0x3800u) | ((Cpu->FpTop & 7) << 11)); } while (0)
            if (D.Mod != 3)
            {
                ULONG64 ea = D.Ea;
                if (op == 0xD8) /* m32fp */
                {
                    float fv; ULONG u = ReadU32(ea); memcpy(&fv, &u, 4); double v = (double)fv;
                    switch (reg)
                    {
                        case 0: ST(0) += v; break;
                        case 1: ST(0) *= v; break;
                        case 2: case 3:
                            Cpu->Fsw &= ~0x4500u;
                            if (isnan(ST(0)) || isnan(v)) Cpu->Fsw |= 0x4500u;
                            else if (ST(0) == v) Cpu->Fsw |= 0x4000u;
                            else if (ST(0) < v) Cpu->Fsw |= 0x0100u;
                            if (reg == 3) FPPOP();
                            break;
                        case 4: ST(0) -= v; break;
                        case 5: ST(0) = v - ST(0); break;
                        case 6: ST(0) /= v; break;
                        case 7: ST(0) = v / ST(0); break;
                    }
                }
                else if (op == 0xD9)
                {
                    if (reg == 0) { float fv; ULONG u = ReadU32(ea); memcpy(&fv, &u, 4); FPPUSH((double)fv); }
                    else if (reg == 2 || reg == 3) { float fv = (float)ST(0); ULONG u; memcpy(&u, &fv, 4); WriteU32(ea, u); if (reg == 3) FPPOP(); }
                    else if (reg == 4) { Cpu->Fcw = ReadU16(ea); Cpu->Fsw = ReadU16(ea + 4); Cpu->Ftw = ReadU16(ea + 8); }
                    else if (reg == 5) { Cpu->Fcw = ReadU16(ea); }
                    else if (reg == 6) { WriteU32(ea, Cpu->Fcw); WriteU32(ea + 4, Cpu->Fsw); WriteU32(ea + 8, Cpu->Ftw); }
                    else if (reg == 7) { WriteU16(ea, Cpu->Fcw); }
                }
                else if (op == 0xDA) /* m32int */
                {
                    double v = (double)(LONG)ReadU32(ea);
                    switch (reg)
                    {
                        case 0: ST(0) += v; break;
                        case 1: ST(0) *= v; break;
                        case 2: case 3:
                            Cpu->Fsw &= ~0x4500u;
                            if (isnan(ST(0))) Cpu->Fsw |= 0x4500u;
                            else if (ST(0) == v) Cpu->Fsw |= 0x4000u;
                            else if (ST(0) < v) Cpu->Fsw |= 0x0100u;
                            if (reg == 3) FPPOP();
                            break;
                        case 4: ST(0) -= v; break;
                        case 5: ST(0) = v - ST(0); break;
                        case 6: ST(0) /= v; break;
                        case 7: ST(0) = v / ST(0); break;
                    }
                }
                else if (op == 0xDB)
                {
                    if (reg == 0) FPPUSH((double)(LONG)ReadU32(ea));
                    else if (reg == 1) { WriteU32(ea, (ULONG)(LONG)ST(0)); FPPOP(); }
                    else if (reg == 2 || reg == 3) { WriteU32(ea, (ULONG)(LONG)EmuRint(ST(0))); if (reg == 3) FPPOP(); }
                    else if (reg == 5) /* FLD m80fp -> approximate as double */
                    {
                        ULONG64 sig = ReadU64(ea);
                        USHORT se = ReadU16(ea + 8);
                        int sign = (se >> 15) & 1;
                        int exp = (se & 0x7FFF) - 16383;
                        double v = (exp == -16383 && sig == 0) ? 0.0 : ldexp((double)sig, exp - 63);
                        if (sign) v = -v;
                        FPPUSH(v);
                    }
                    else if (reg == 7) /* FSTP m80fp */
                    {
                        double v = ST(0); FPPOP();
                        USHORT se = 0; ULONG64 sig = 0;
                        if (v != 0.0)
                        {
                            int sign = (v < 0.0);
                            if (sign) v = -v;
                            int exp = 0;
                            double m = frexp(v, &exp);
                            sig = (ULONG64)(m * 18446744073709551616.0);
                            se = (USHORT)((sign << 15) | ((exp - 1 + 16383) & 0x7FFF));
                        }
                        WriteU64(ea, sig); WriteU16(ea + 8, se);
                    }
                }
                else if (op == 0xDC) /* m64fp */
                {
                    double v; ULONG64 u = ReadU64(ea); memcpy(&v, &u, 8);
                    switch (reg)
                    {
                        case 0: ST(0) += v; break;
                        case 1: ST(0) *= v; break;
                        case 2: case 3:
                            Cpu->Fsw &= ~0x4500u;
                            if (isnan(ST(0)) || isnan(v)) Cpu->Fsw |= 0x4500u;
                            else if (ST(0) == v) Cpu->Fsw |= 0x4000u;
                            else if (ST(0) < v) Cpu->Fsw |= 0x0100u;
                            if (reg == 3) FPPOP();
                            break;
                        case 4: ST(0) -= v; break;
                        case 5: ST(0) = v - ST(0); break;
                        case 6: ST(0) /= v; break;
                        case 7: ST(0) = v / ST(0); break;
                    }
                }
                else if (op == 0xDD)
                {
                    if (reg == 0) { double v; ULONG64 u = ReadU64(ea); memcpy(&v, &u, 8); FPPUSH(v); }
                    else if (reg == 1) { WriteU64(ea, (ULONG64)(LONG64)ST(0)); FPPOP(); }
                    else if (reg == 2 || reg == 3) { ULONG64 u; double v = ST(0); memcpy(&u, &v, 8); WriteU64(ea, u); if (reg == 3) FPPOP(); }
                    else if (reg == 4) { Cpu->Fcw = ReadU16(ea); Cpu->Fsw = ReadU16(ea + 4); Cpu->Ftw = ReadU16(ea + 8); }
                    else if (reg == 6) { WriteU32(ea, Cpu->Fcw); WriteU32(ea + 4, Cpu->Fsw); WriteU32(ea + 8, Cpu->Ftw); }
                    else if (reg == 7) { WriteU16(ea, Cpu->Fsw); }
                }
                else if (op == 0xDE) /* m16int */
                {
                    double v = (double)(SHORT)ReadU16(ea);
                    switch (reg)
                    {
                        case 0: ST(0) += v; break;
                        case 1: ST(0) *= v; break;
                        case 2: case 3:
                            Cpu->Fsw &= ~0x4500u;
                            if (isnan(ST(0))) Cpu->Fsw |= 0x4500u;
                            else if (ST(0) == v) Cpu->Fsw |= 0x4000u;
                            else if (ST(0) < v) Cpu->Fsw |= 0x0100u;
                            if (reg == 3) FPPOP();
                            break;
                        case 4: ST(0) -= v; break;
                        case 5: ST(0) = v - ST(0); break;
                        case 6: ST(0) /= v; break;
                        case 7: ST(0) = v / ST(0); break;
                    }
                }
                else if (op == 0xDF)
                {
                    if (reg == 0) FPPUSH((double)(SHORT)ReadU16(ea));
                    else if (reg == 1) { WriteU16(ea, (USHORT)(SHORT)ST(0)); FPPOP(); }
                    else if (reg == 2 || reg == 3) { WriteU16(ea, (USHORT)(SHORT)EmuRint(ST(0))); if (reg == 3) FPPOP(); }
                    else if (reg == 5) FPPUSH((double)(LONG64)ReadU64(ea));
                    else if (reg == 7) { WriteU64(ea, (ULONG64)(LONG64)EmuRint(ST(0))); FPPOP(); }
                }
            }
            else
            {
                UCHAR modrm = (UCHAR)(0xC0 | (reg << 3) | rm);
                if (op == 0xD8)
                {
                    double v = ST(rm);
                    switch (reg)
                    {
                        case 0: ST(0) += v; break;
                        case 1: ST(0) *= v; break;
                        case 2: case 3:
                            Cpu->Fsw &= ~0x4500u;
                            if (isnan(ST(0)) || isnan(v)) Cpu->Fsw |= 0x4500u;
                            else if (ST(0) == v) Cpu->Fsw |= 0x4000u;
                            else if (ST(0) < v) Cpu->Fsw |= 0x0100u;
                            if (reg == 3) FPPOP();
                            break;
                        case 4: ST(0) -= v; break;
                        case 5: ST(0) = v - ST(0); break;
                        case 6: ST(0) /= v; break;
                        case 7: ST(0) = v / ST(0); break;
                    }
                }
                else if (op == 0xD9)
                {
                    if (reg == 0) { double v = ST(rm); FPPUSH(v); }
                    else if (reg == 1) { double t = ST(0); ST(0) = ST(rm); ST(rm) = t; }
                    else if (modrm == 0xD0) { /* FNOP */ }
                    else if (modrm == 0xE0) ST(0) = -ST(0);
                    else if (modrm == 0xE1) ST(0) = fabs(ST(0));
                    else if (modrm == 0xE4) { Cpu->Fsw &= ~0x4500u; if (isnan(ST(0))) Cpu->Fsw |= 0x4500u; else if (ST(0) == 0.0) Cpu->Fsw |= 0x4000u; else if (ST(0) < 0.0) Cpu->Fsw |= 0x0100u; }
                    else if (modrm == 0xE8) FPPUSH(1.0);
                    else if (modrm == 0xE9) FPPUSH(3.32192809488736234787);
                    else if (modrm == 0xEA) FPPUSH(1.44269504088896340736);
                    else if (modrm == 0xEB) FPPUSH(3.14159265358979323846);
                    else if (modrm == 0xEC) FPPUSH(0.30102999566398119521);
                    else if (modrm == 0xED) FPPUSH(0.69314718055994530942);
                    else if (modrm == 0xEE) FPPUSH(0.0);
                    else if (modrm == 0xFA) ST(0) = sqrt(ST(0));
                    else if (modrm == 0xFC) ST(0) = EmuRint(ST(0));
                    else if (modrm == 0xFD) ST(0) = ldexp(ST(0), (int)ST(1));
                    else if (modrm == 0xFE) ST(0) = sin(ST(0));
                    else if (modrm == 0xFF) ST(0) = cos(ST(0));
                    else if (modrm == 0xFB) { double a = ST(0); ST(0) = sin(a); FPPUSH(cos(a)); }
                }
                else if (op == 0xDA)
                {
                    if (modrm == 0xE9) /* FUCOMPP */
                    {
                        double a = ST(0), b = ST(1);
                        Cpu->Fsw &= ~0x4500u;
                        if (isnan(a) || isnan(b)) Cpu->Fsw |= 0x4500u;
                        else if (a == b) Cpu->Fsw |= 0x4000u;
                        else if (a < b) Cpu->Fsw |= 0x0100u;
                        FPPOP(); FPPOP();
                    }
                    else if (reg == 0 && (Cpu->EFlags & CF_BIT)) ST(0) = ST(rm);
                    else if (reg == 1 && (Cpu->EFlags & ZF_BIT)) ST(0) = ST(rm);
                    else if (reg == 2 && (Cpu->EFlags & (CF_BIT | ZF_BIT))) ST(0) = ST(rm);
                    else if (reg == 3 && (Cpu->EFlags & PF_BIT)) ST(0) = ST(rm);
                }
                else if (op == 0xDB)
                {
                    if (modrm == 0xE2) Cpu->Fsw &= ~0x80FFu; /* FNCLEX */
                    else if (modrm == 0xE3) { Cpu->Fcw = 0x037Fu; Cpu->Fsw = 0; Cpu->Ftw = 0xFFFFu; Cpu->FpTop = 0; } /* FNINIT */
                    else if (reg == 0 && !(Cpu->EFlags & CF_BIT)) ST(0) = ST(rm);
                    else if (reg == 1 && !(Cpu->EFlags & ZF_BIT)) ST(0) = ST(rm);
                    else if (reg == 2 && !(Cpu->EFlags & (CF_BIT | ZF_BIT))) ST(0) = ST(rm);
                    else if (reg == 3 && !(Cpu->EFlags & PF_BIT)) ST(0) = ST(rm);
                    else if (reg == 5 || reg == 6) /* FUCOMI / FCOMI */
                        SetComiFlags(Cpu, ST(0), ST(rm));
                }
                else if (op == 0xDC)
                {
                    switch (reg)
                    {
                        case 0: ST(rm) += ST(0); break;
                        case 1: ST(rm) *= ST(0); break;
                        case 4: ST(rm) = ST(0) - ST(rm); break;
                        case 5: ST(rm) -= ST(0); break;
                        case 6: ST(rm) = ST(0) / ST(rm); break;
                        case 7: ST(rm) /= ST(0); break;
                    }
                }
                else if (op == 0xDD)
                {
                    if (reg == 0) { /* FFREE */ }
                    else if (reg == 2) ST(rm) = ST(0);
                    else if (reg == 3) { ST(rm) = ST(0); FPPOP(); }
                    else if (reg == 4 || reg == 5)
                    {
                        double a = ST(0), b = ST(rm);
                        Cpu->Fsw &= ~0x4500u;
                        if (isnan(a) || isnan(b)) Cpu->Fsw |= 0x4500u;
                        else if (a == b) Cpu->Fsw |= 0x4000u;
                        else if (a < b) Cpu->Fsw |= 0x0100u;
                        if (reg == 5) FPPOP();
                    }
                }
                else if (op == 0xDE)
                {
                    if (modrm == 0xD9) /* FCOMPP */
                    {
                        double a = ST(0), b = ST(1);
                        Cpu->Fsw &= ~0x4500u;
                        if (isnan(a) || isnan(b)) Cpu->Fsw |= 0x4500u;
                        else if (a == b) Cpu->Fsw |= 0x4000u;
                        else if (a < b) Cpu->Fsw |= 0x0100u;
                        FPPOP(); FPPOP();
                    }
                    else
                    {
                        switch (reg)
                        {
                            case 0: ST(rm) += ST(0); FPPOP(); break;
                            case 1: ST(rm) *= ST(0); FPPOP(); break;
                            case 4: ST(rm) = ST(0) - ST(rm); FPPOP(); break;
                            case 5: ST(rm) -= ST(0); FPPOP(); break;
                            case 6: ST(rm) = ST(0) / ST(rm); FPPOP(); break;
                            case 7: ST(rm) /= ST(0); FPPOP(); break;
                        }
                    }
                }
                else if (op == 0xDF)
                {
                    if (modrm == 0xE0) SetReg(Cpu, EmuRax, 2, 0, Cpu->Fsw); /* FNSTSW AX */
                    else if (reg == 5 || reg == 6) { SetComiFlags(Cpu, ST(0), ST(rm)); FPPOP(); } /* FUCOMIP / FCOMIP */
                }
            }
            #undef ST
            #undef FPPUSH
            #undef FPPOP
            Cpu->Regs.Rip = D.Rip;
            return;
        }

        default:
            goto illegal;
    }

illegal:
    DbgPrint("AMD64EMU-ALPHA: unimplemented opcode %02x at RIP=%p (bytes: %02x %02x %02x %02x)\n",
             op, (PVOID)(ULONG_PTR)Cpu->InsnRip,
             ReadU8(Cpu->InsnRip), ReadU8(Cpu->InsnRip + 1),
             ReadU8(Cpu->InsnRip + 2), ReadU8(Cpu->InsnRip + 3));
    RaiseGuestException(Cpu, STATUS_ILLEGAL_INSTRUCTION, 0, 0, 0);
}

/* --- cpu.h interface implementation --- */

static VOID EmuJitFlushFlags(EMU_CPU *Cpu)
{
    ULONG op = Cpu->LazyOp;
    if (op == JIT_FL_NONE) return;
    int sz = (int)Cpu->LazySz;
    Cpu->LazyOp = JIT_FL_NONE;
    switch (op)
    {
        case JIT_FL_ADD:
            DoAdd(Cpu, Cpu->LazyA, Cpu->LazyB, sz, 0);
            break;
        case JIT_FL_SUB:
            DoSub(Cpu, Cpu->LazyA, Cpu->LazyB, sz, 0);
            break;
        case JIT_FL_LOGIC:
            DoLogic(Cpu, Cpu->LazyRes, sz);
            break;
        case JIT_FL_INC:
        {
            ULONG oldCf = Cpu->EFlags & CF_BIT;
            DoAdd(Cpu, Cpu->LazyA, 1, sz, 0);
            Cpu->EFlags = (Cpu->EFlags & ~CF_BIT) | oldCf;
            break;
        }
        case JIT_FL_DEC:
        {
            ULONG oldCf = Cpu->EFlags & CF_BIT;
            DoSub(Cpu, Cpu->LazyA, 1, sz, 0);
            Cpu->EFlags = (Cpu->EFlags & ~CF_BIT) | oldCf;
            break;
        }
        case JIT_FL_SHL:
            DoShift(Cpu, 4, Cpu->LazyA, (ULONG)Cpu->LazyB, sz);
            break;
        case JIT_FL_SHR:
            DoShift(Cpu, 5, Cpu->LazyA, (ULONG)Cpu->LazyB, sz);
            break;
        case JIT_FL_SAR:
            DoShift(Cpu, 7, Cpu->LazyA, (ULONG)Cpu->LazyB, sz);
            break;
        case JIT_FL_IMUL:
        {
            BOOLEAN ov;
            if (sz == 8)
            {
                __int128 p = (__int128)(LONG64)Cpu->LazyA * (__int128)(LONG64)Cpu->LazyB;
                ov = (p != (__int128)(LONG64)Cpu->LazyRes);
            }
            else if (sz == 4)
            {
                LONG64 p = (LONG64)(LONG)Cpu->LazyA * (LONG64)(LONG)Cpu->LazyB;
                ov = (p != (LONG64)(LONG)Cpu->LazyRes);
            }
            else
            {
                LONG p = (LONG)(SHORT)Cpu->LazyA * (LONG)(SHORT)Cpu->LazyB;
                ov = (p != (LONG)(SHORT)Cpu->LazyRes);
            }
            Cpu->EFlags = (Cpu->EFlags & ~(CF_BIT | OF_BIT)) | (ov ? (CF_BIT | OF_BIT) : 0);
            break;
        }
        case JIT_FL_FPCMP:
        {
            ULONG fl = Cpu->EFlags & ~(CF_BIT | PF_BIT | AF_BIT | ZF_BIT | SF_BIT | OF_BIT);
            if (Cpu->LazyRes)            fl |= (ZF_BIT | PF_BIT | CF_BIT);
            else if (Cpu->LazyA)         fl |= CF_BIT;
            else if (Cpu->LazyB)         fl |= ZF_BIT;
            Cpu->EFlags = fl;
            break;
        }
    }
}

NTSTATUS EmuCoreInitialize(VOID)
{
    C_ASSERT(FIELD_OFFSET(EMU_CPU, Regs.Gpr[0]) == 0);
    C_ASSERT(EmuRax == 0 && EmuRcx == 1 && EmuRdx == 2 && EmuRsp == 4);
    EmuJitOff.GprBase     = (LONG)FIELD_OFFSET(EMU_CPU, Regs.Gpr[0]);
    EmuJitOff.XmmBase     = (LONG)FIELD_OFFSET(EMU_CPU, Xmm[0]);
    EmuJitOff.RipOff      = (LONG)FIELD_OFFSET(EMU_CPU, Regs.Rip);
    EmuJitOff.EFlagsOff   = (LONG)FIELD_OFFSET(EMU_CPU, EFlags);
    EmuJitOff.GuestTebOff = (LONG)FIELD_OFFSET(EMU_CPU, GuestTeb);
    EmuJitOff.InsnRipOff  = (LONG)FIELD_OFFSET(EMU_CPU, InsnRip);
    EmuJitOff.ParkOff     = (LONG)FIELD_OFFSET(EMU_CPU, ParkRequested);
    EmuJitOff.LazyOpOff   = (LONG)FIELD_OFFSET(EMU_CPU, LazyOp);
    EmuJitOff.LazySzOff   = (LONG)FIELD_OFFSET(EMU_CPU, LazySz);
    EmuJitOff.LazyResOff  = (LONG)FIELD_OFFSET(EMU_CPU, LazyRes);
    EmuJitOff.LazyAOff    = (LONG)FIELD_OFFSET(EMU_CPU, LazyA);
    EmuJitOff.LazyBOff    = (LONG)FIELD_OFFSET(EMU_CPU, LazyB);
    EmuJitInit();
    EmuJitSelfTest();
    return STATUS_SUCCESS;
}

NTSTATUS EmuCoreCreateCpu(_In_ PVOID Owner, _In_ PVOID GuestTeb, _Out_ PEMU_CPU *OutCpu)
{
    PEMU_CPU Cpu = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Cpu));
    if (!Cpu) return STATUS_NO_MEMORY;
    Cpu->Owner = Owner;
    Cpu->GuestTeb = GuestTeb;
    Cpu->EFlags = 0x202u;
    Cpu->MxCsr = 0x1F80u;
    Cpu->Fcw = 0x027Fu;
    Cpu->JitL1 = EmuJitAllocL1();
    Cpu->JitEpoch = EmuJitGetEpoch();
    *OutCpu = Cpu;
    return STATUS_SUCCESS;
}

VOID EmuCoreDestroyCpu(_In_ PEMU_CPU Cpu)
{
    if (Cpu)
    {
        EmuJitFreeL1(Cpu->JitL1);
        RtlFreeHeap(RtlGetProcessHeap(), 0, Cpu);
    }
}

PEMU_REGISTERS EmuCoreGetRegisters(_In_ PEMU_CPU Cpu)
{
    return &Cpu->Regs;
}

PULONG64 EmuCoreGetVectors(_In_ PEMU_CPU Cpu, _Out_ PULONG Stride)
{
    *Stride = sizeof(EMU_XMM);
    return &Cpu->Xmm[0].u64[0];
}

VOID EmuCoreGetContext(_In_ PEMU_CPU Cpu, _Inout_ AMD64_CONTEXT *Context)
{
    ULONG Flags = Context->ContextFlags;
    if (Cpu->LazyOp != JIT_FL_NONE) EmuJitFlushFlags(Cpu);
    if ((Flags & CONTEXT_AMD64_INTEGER) == CONTEXT_AMD64_INTEGER)
    {
        Context->Rax = Cpu->Regs.Gpr[EmuRax];
        Context->Rcx = Cpu->Regs.Gpr[EmuRcx];
        Context->Rdx = Cpu->Regs.Gpr[EmuRdx];
        Context->Rbx = Cpu->Regs.Gpr[EmuRbx];
        Context->Rbp = Cpu->Regs.Gpr[EmuRbp];
        Context->Rsi = Cpu->Regs.Gpr[EmuRsi];
        Context->Rdi = Cpu->Regs.Gpr[EmuRdi];
        Context->R8  = Cpu->Regs.Gpr[EmuR8];
        Context->R9  = Cpu->Regs.Gpr[EmuR9];
        Context->R10 = Cpu->Regs.Gpr[EmuR10];
        Context->R11 = Cpu->Regs.Gpr[EmuR11];
        Context->R12 = Cpu->Regs.Gpr[EmuR12];
        Context->R13 = Cpu->Regs.Gpr[EmuR13];
        Context->R14 = Cpu->Regs.Gpr[EmuR14];
        Context->R15 = Cpu->Regs.Gpr[EmuR15];
    }
    if ((Flags & CONTEXT_AMD64_CONTROL) == CONTEXT_AMD64_CONTROL)
    {
        Context->Rip = Cpu->Regs.Rip;
        Context->Rsp = Cpu->Regs.Gpr[EmuRsp];
        Context->EFlags = Cpu->EFlags;
        Context->SegCs = EMU_SEG_CODE;
        Context->SegSs = EMU_SEG_DATA;
    }
    if ((Flags & CONTEXT_AMD64_SEGMENTS) == CONTEXT_AMD64_SEGMENTS)
    {
        Context->SegDs = EMU_SEG_DATA;
        Context->SegEs = EMU_SEG_DATA;
        Context->SegFs = EMU_SEG_TEB;
        Context->SegGs = EMU_SEG_DATA;
    }
    if ((Flags & CONTEXT_AMD64_FLOATING_POINT) == CONTEXT_AMD64_FLOATING_POINT)
    {
        Context->MxCsr = Cpu->MxCsr;
        Context->FltSave.ControlWord = Cpu->Fcw;
        Context->FltSave.StatusWord = Cpu->Fsw;
        Context->FltSave.MxCsr = Cpu->MxCsr;
        memcpy(&Context->Xmm0, Cpu->Xmm, sizeof(Cpu->Xmm));
    }
}

VOID EmuCoreSetContext(_In_ PEMU_CPU Cpu, _In_ const AMD64_CONTEXT *Context)
{
    ULONG Flags = Context->ContextFlags;
    if ((Flags & CONTEXT_AMD64_INTEGER) == CONTEXT_AMD64_INTEGER)
    {
        Cpu->Regs.Gpr[EmuRax] = Context->Rax;
        Cpu->Regs.Gpr[EmuRcx] = Context->Rcx;
        Cpu->Regs.Gpr[EmuRdx] = Context->Rdx;
        Cpu->Regs.Gpr[EmuRbx] = Context->Rbx;
        Cpu->Regs.Gpr[EmuRbp] = Context->Rbp;
        Cpu->Regs.Gpr[EmuRsi] = Context->Rsi;
        Cpu->Regs.Gpr[EmuRdi] = Context->Rdi;
        Cpu->Regs.Gpr[EmuR8]  = Context->R8;
        Cpu->Regs.Gpr[EmuR9]  = Context->R9;
        Cpu->Regs.Gpr[EmuR10] = Context->R10;
        Cpu->Regs.Gpr[EmuR11] = Context->R11;
        Cpu->Regs.Gpr[EmuR12] = Context->R12;
        Cpu->Regs.Gpr[EmuR13] = Context->R13;
        Cpu->Regs.Gpr[EmuR14] = Context->R14;
        Cpu->Regs.Gpr[EmuR15] = Context->R15;
    }
    if ((Flags & CONTEXT_AMD64_CONTROL) == CONTEXT_AMD64_CONTROL)
    {
        Cpu->Regs.Rip = Context->Rip;
        Cpu->Regs.Gpr[EmuRsp] = Context->Rsp;
        Cpu->EFlags = (Context->EFlags & 0x00240DD5u) | 0x202u;
        Cpu->LazyOp = JIT_FL_NONE;
    }
    if ((Flags & CONTEXT_AMD64_FLOATING_POINT) == CONTEXT_AMD64_FLOATING_POINT)
    {
        Cpu->MxCsr = Context->MxCsr;
        Cpu->Fcw = Context->FltSave.ControlWord;
        Cpu->Fsw = Context->FltSave.StatusWord;
        memcpy(Cpu->Xmm, &Context->Xmm0, sizeof(Cpu->Xmm));
    }
}

ULONG64 EmuCoreGetFrame(_In_ PEMU_CPU Cpu) { return Cpu->Frame; }
VOID EmuCoreSetFrame(_In_ PEMU_CPU Cpu, _In_ ULONG64 Frame) { Cpu->Frame = Frame; }

extern int Felix86NtSetJump(ULONG64 *JumpBuffer);
extern DECLSPEC_NORETURN void Felix86NtLongJump(ULONG64 *JumpBuffer, int Value);

DECLSPEC_NORETURN VOID EmuCoreRun(_In_ PEMU_CPU Cpu)
{
    volatile PEMU_CPU SavedCpu = Cpu;
    volatile ULONG64 Steps = 0;
    volatile ULONG64 JitCalls = 0, StepCalls = 0;
    Felix86NtSetJump(SavedCpu->RunLoopJump);
    Cpu = SavedCpu;
    Cpu->InRunLoop = TRUE;
    for (;;)
    {
        if (__atomic_load_n(&Cpu->ParkRequested, __ATOMIC_ACQUIRE))
        {
            __atomic_store_n(&Cpu->ParkRequested, 0, __ATOMIC_RELEASE);
            EmuParkThread((PEMU_THREAD)Cpu->Owner);
        }
#if 0
        if (((++Steps & 0xFFFFFULL) == 0 && (Steps >> 20) <= 8) || (Steps & 0xFFFFFFULL) == 0)
        {
            UCHAR b[8] = {0};
            ULONG jBlks = 0; SIZE_T jArena = 0;
            EmuJitGetStats(&jBlks, &jArena);
            _SEH2_TRY { memcpy(b, (const void *)(ULONG_PTR)Cpu->Regs.Rip, 8); }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {} _SEH2_END;
            DbgPrint("EMU-HB tid=%p steps=%lluM jit=%lluM stp=%lluM blks=%lu ar=%luMB rip=%p op=%02x %02x %02x %02x %02x %02x\n",
                     NtCurrentTeb()->ClientId.UniqueThread,
                     (unsigned long long)(Steps >> 20),
                     (unsigned long long)(JitCalls >> 20),
                     (unsigned long long)(StepCalls >> 20),
                     jBlks, (ULONG)(jArena >> 20),
                     (PVOID)(ULONG_PTR)Cpu->Regs.Rip,
                     b[0], b[1], b[2], b[3], b[4], b[5]);
        }
#endif
        {
            PVOID HostPc = EmuJitLookupOrCompile(Cpu, Cpu->JitL1, Cpu->Regs.Rip, &Cpu->JitEpoch);
            if (HostPc)
            {
                JitCalls++;
                Cpu->Regs.Rip = EmuJitEnter(Cpu, HostPc, Cpu->JitL1);
            }
            else
            {
                StepCalls++;
                if (Cpu->LazyOp != JIT_FL_NONE) EmuJitFlushFlags(Cpu);
                StepOne(Cpu);
            }
        }
    }
}

VOID EmuCoreInvalidate(_In_ PVOID Base, _In_ SIZE_T Size)
{
    EmuJitInvalidateRange((ULONG64)(ULONG_PTR)Base, Size);
}

ULONG EmuCoreForgetCode(_In_ PVOID Base, _In_ SIZE_T Size)
{
    EmuJitInvalidateRange((ULONG64)(ULONG_PTR)Base, Size);
    return 0;
}

VOID EmuCoreExcludeCode(_In_ PVOID Base, _In_ SIZE_T Size)
{
    UNREFERENCED_PARAMETER(Base);
    UNREFERENCED_PARAMETER(Size);
}

VOID EmuCoreProtectCode(_In_ PVOID Base, _In_ SIZE_T Size, _In_ ULONG NewProtect)
{
    UNREFERENCED_PARAMETER(NewProtect);
    EmuJitInvalidateRange((ULONG64)(ULONG_PTR)Base, Size);
}

EMU_FAULT EmuCoreFault(
    _In_ PEMU_CPU Cpu,
    _In_ BOOLEAN InService,
    _In_ const EXCEPTION_RECORD *NativeRecord,
    _Inout_ PCONTEXT NativeContext,
    _Out_ PEXCEPTION_RECORD GuestRecord,
    _Out_ PULONG Interrupt)
{
    *Interrupt = EMU_NO_INTERRUPT;
    if (InService || !Cpu->InRunLoop)
        return EmuFaultUnrelated;

    {
        ULONG64 JitRip = 0;
        if (EmuJitResolveFaultRip((ULONG64)(ULONG_PTR)NativeRecord->ExceptionAddress, &JitRip))
        {
            static volatile LONG jitFaultLog = 0;
            if (__atomic_add_fetch(&jitFaultLog, 1, __ATOMIC_RELAXED) <= 20)
                DbgPrint("JIT-FAULT code=%08x addr=%p guestRip=%p\n",
                         NativeRecord->ExceptionCode,
                         NativeRecord->NumberParameters >= 2 ? (PVOID)(ULONG_PTR)NativeRecord->ExceptionInformation[1] : NULL,
                         (PVOID)(ULONG_PTR)JitRip);
            /* Spill pinned hot GPRs ($s3=RSP, $s4=RAX, $s5=RCX, $fp=RDX) from native fault context */
            Cpu->Regs.Gpr[EmuRsp] = NativeContext->IntS3;
            Cpu->Regs.Gpr[EmuRax] = NativeContext->IntS4;
            Cpu->Regs.Gpr[EmuRcx] = NativeContext->IntS5;
            Cpu->Regs.Gpr[EmuRdx] = NativeContext->IntFp;
            Cpu->InsnRip = JitRip;
        }
    }
    if (Cpu->LazyOp != JIT_FL_NONE) EmuJitFlushFlags(Cpu);

    /* Auto-grow guest stack when guest code touches its guard/uncommitted stack pages */
    if ((NativeRecord->ExceptionCode == STATUS_GUARD_PAGE_VIOLATION ||
         NativeRecord->ExceptionCode == STATUS_ACCESS_VIOLATION) &&
        NativeRecord->NumberParameters >= 2 && Cpu->GuestTeb)
    {
        PTEB GuestTeb = (PTEB)Cpu->GuestTeb;
        ULONG64 FaultAddr = (ULONG64)NativeRecord->ExceptionInformation[1];
        ULONG64 Dealloc = (ULONG64)(ULONG_PTR)GuestTeb->DeallocationStack;
        ULONG64 Limit = (ULONG64)(ULONG_PTR)GuestTeb->NtTib.StackLimit;
        ULONG64 Base = (ULONG64)(ULONG_PTR)GuestTeb->NtTib.StackBase;
        if (Dealloc && FaultAddr >= Dealloc + 0x4000 && FaultAddr < Base &&
            (FaultAddr < Limit || NativeRecord->ExceptionCode == STATUS_GUARD_PAGE_VIOLATION))
        {
            ULONG64 NewLimit = FaultAddr & ~(ULONG64)0x1FFF;
            PVOID CommitBase = (PVOID)(ULONG_PTR)NewLimit;
            SIZE_T CommitSize = (SIZE_T)((Limit > NewLimit ? Limit : (NewLimit + 0x2000)) - NewLimit);
            NTSTATUS st = NtAllocateVirtualMemory(NtCurrentProcess(), &CommitBase, 0, &CommitSize,
                                                  MEM_COMMIT, PAGE_READWRITE);
            if (NT_SUCCESS(st))
            {
                if (NewLimit < Limit)
                    GuestTeb->NtTib.StackLimit = (PVOID)(ULONG_PTR)NewLimit;
                if (NewLimit >= Dealloc + 0x4000)
                {
                    PVOID GuardBase = (PVOID)(ULONG_PTR)(NewLimit - 0x2000);
                    SIZE_T GuardSize = 0x2000;
                    NtAllocateVirtualMemory(NtCurrentProcess(), &GuardBase, 0, &GuardSize,
                                            MEM_COMMIT, PAGE_READWRITE | PAGE_GUARD);
                }
                Cpu->Regs.Rip = Cpu->InsnRip;
                NativeContext->Fir = (ULONG64)(ULONG_PTR)Felix86NtLongJump;
                NativeContext->IntT12 = (ULONG64)(ULONG_PTR)Felix86NtLongJump;
                NativeContext->IntA0 = (ULONG64)(ULONG_PTR)Cpu->RunLoopJump;
                NativeContext->IntA1 = 1;
                return EmuFaultResume;
            }
        }
    }

    *GuestRecord = *NativeRecord;
    GuestRecord->ExceptionAddress = (PVOID)(ULONG_PTR)Cpu->InsnRip;
    {
        static LONG FaultLogCount = 0;
        if (FaultLogCount < 10)
        {
            FaultLogCount++;
            DbgPrint("AMD64EMU-FAULT #%ld: code=%08lx rip=%p rsp=%p fault=%p (op=%02x %02x %02x %02x) native_pc=%p\n",
                     FaultLogCount,
                     NativeRecord->ExceptionCode,
                     (PVOID)(ULONG_PTR)Cpu->InsnRip,
                     (PVOID)(ULONG_PTR)Cpu->Regs.Gpr[EmuRsp],
                     NativeRecord->NumberParameters >= 2 ? (PVOID)NativeRecord->ExceptionInformation[1] : NULL,
                     Cpu->InsnRip >= 0x10000 ? ReadU8(Cpu->InsnRip) : 0,
                     Cpu->InsnRip >= 0x10000 ? ReadU8(Cpu->InsnRip + 1) : 0,
                     Cpu->InsnRip >= 0x10000 ? ReadU8(Cpu->InsnRip + 2) : 0,
                     Cpu->InsnRip >= 0x10000 ? ReadU8(Cpu->InsnRip + 3) : 0,
                     NativeRecord->ExceptionAddress);
        }
    }
    Cpu->Regs.Rip = Cpu->InsnRip;
    NativeContext->Fir = (ULONG64)(ULONG_PTR)Felix86NtLongJump;
    NativeContext->IntT12 = (ULONG64)(ULONG_PTR)Felix86NtLongJump;
    NativeContext->IntA0 = (ULONG64)(ULONG_PTR)Cpu->RunLoopJump;
    NativeContext->IntA1 = 1;
    return EmuFaultGuest;
}

VOID EmuCoreRequestPark(_In_ PEMU_CPU Cpu)
{
    __atomic_store_n(&Cpu->ParkRequested, 1, __ATOMIC_RELEASE);
}

BOOLEAN EmuCoreCancelPark(_In_ PEMU_CPU Cpu)
{
    return __atomic_exchange_n(&Cpu->ParkRequested, 0, __ATOMIC_ACQ_REL) != 0;
}

VOID EmuCoreBeginTermination(VOID)
{
    __atomic_store_n(&EmuTerminating, 1, __ATOMIC_RELEASE);
}

VOID EmuCoreEndTermination(_In_ BOOLEAN Terminated)
{
    if (!Terminated) __atomic_store_n(&EmuTerminating, 0, __ATOMIC_RELEASE);
}

VOID EmuCoreGetProcessor(_Out_ PUSHORT Level, _Out_ PUSHORT Revision)
{
    *Level = 6;
    *Revision = 0x2A07;
}
