/*
 * PROJECT:     LiberNT Fast486 CPU Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Fast486 Pentium II (P55C/Klamath) + MMX 64-bit SIMD Extensions
 * COPYRIGHT:   Copyright 2026 John Fabienke
 *
 * Implements:
 *   - Pentium (P5): CPUID (0F A2), RDTSC (0F 31), RDMSR/WRMSR (0F 32/30),
 *                   CMPXCHG8B (0F C7 /1)
 *   - P6 (i686):    CMOVcc (0F 40..4F)
 *   - MMX (P55C+):  All 57 MMX instructions (0F 60..7F, 0F D1..FF) + EMMS (0F 77),
 *                   aliased directly to FpuRegisters[0..7].Mantissa.
 */

#include <windef.h>
#include <debug.h>
#include <fast486.h>
#include "opcodes.h"
#include "common.h"
#include "extraops.h"

/* =========================================================================
 * Helpers for x87/MMX aliasing & saturating arithmetic
 * ========================================================================= */
static __inline VOID MmxEnter(PFAST486_STATE State)
{
#ifndef FAST486_NO_FPU
    State->FpuStatus.Top = 0;
    State->FpuTag = 0x0000; /* All 8 MMX/FPU regs valid */
#else
    UNREFERENCED_PARAMETER(State);
#endif
}

static __inline ULONGLONG MmxReadReg(PFAST486_STATE State, UCHAR Reg)
{
#ifndef FAST486_NO_FPU
    return State->FpuRegisters[Reg & 7].Mantissa;
#else
    UNREFERENCED_PARAMETER(State);
    UNREFERENCED_PARAMETER(Reg);
    return 0;
#endif
}

static __inline VOID MmxWriteReg(PFAST486_STATE State, UCHAR Reg, ULONGLONG Val)
{
#ifndef FAST486_NO_FPU
    State->FpuRegisters[Reg & 7].Mantissa = Val;
    State->FpuRegisters[Reg & 7].Exponent = 0xFFFF;
    State->FpuRegisters[Reg & 7].Sign = 0;
#else
    UNREFERENCED_PARAMETER(State);
    UNREFERENCED_PARAMETER(Reg);
    UNREFERENCED_PARAMETER(Val);
#endif
}

static __inline BOOLEAN MmxReadRm64(PFAST486_STATE State, PFAST486_MOD_REG_RM ModRegRm, PULONGLONG OutVal)
{
    if (!ModRegRm->Memory)
    {
        *OutVal = MmxReadReg(State, (UCHAR)ModRegRm->SecondRegister);
        return TRUE;
    }
    return Fast486ReadMemory(State,
                             (State->PrefixFlags & FAST486_PREFIX_SEG) ? State->SegmentOverride : FAST486_REG_DS,
                             ModRegRm->MemoryAddress,
                             FALSE,
                             OutVal,
                             sizeof(ULONGLONG));
}

static __inline BOOLEAN MmxWriteRm64(PFAST486_STATE State, PFAST486_MOD_REG_RM ModRegRm, ULONGLONG Val)
{
    if (!ModRegRm->Memory)
    {
        MmxWriteReg(State, (UCHAR)ModRegRm->SecondRegister, Val);
        return TRUE;
    }
    return Fast486WriteMemory(State,
                              (State->PrefixFlags & FAST486_PREFIX_SEG) ? State->SegmentOverride : FAST486_REG_DS,
                              ModRegRm->MemoryAddress,
                              &Val,
                              sizeof(ULONGLONG));
}

static __inline signed char SatS8(INT v)  { return (v > 127) ? 127 : (v < -128) ? -128 : (signed char)v; }
static __inline UCHAR SatU8(INT v)  { return (v > 255) ? 255 : (v < 0) ? 0 : (UCHAR)v; }
static __inline SHORT SatS16(INT v) { return (v > 32767) ? 32767 : (v < -32768) ? -32768 : (SHORT)v; }
static __inline USHORT SatU16(INT v){ return (v > 65535) ? 65535 : (v < 0) ? 0 : (USHORT)v; }

/* =========================================================================
 * Pentium II (i686) Scalar Instructions
 * ========================================================================= */
static ULONGLONG g_Fast486TscFallback = 0;

static ULONGLONG ReadHostTsc(VOID)
{
#if defined(__alpha__)
    ULONG64 cc;
    __asm__ __volatile__("rpcc %0" : "=r"(cc));
    /* Alpha rpcc returns (offset<<32 | cycle_counter_32); add monotonic high bits */
    g_Fast486TscFallback += 1;
    return ((ULONGLONG)(cc & 0xFFFFFFFFULL)) | (g_Fast486TscFallback << 32);
#else
    g_Fast486TscFallback += 100;
    return g_Fast486TscFallback;
#endif
}

FAST486_OPCODE_HANDLER(Fast486ExtOpcodeWrmsr)
{
    UNREFERENCED_PARAMETER(Opcode);
    NO_LOCK_PREFIX();
    /* Stubbed cleanly: accept WRMSR at CPL 0 */
    if (Fast486GetCurrentPrivLevel(State) != 0)
    {
        Fast486ExceptionWithErrorCode(State, FAST486_EXCEPTION_GP, 0);
        return;
    }
}

FAST486_OPCODE_HANDLER(Fast486ExtOpcodeRdmsr)
{
    UNREFERENCED_PARAMETER(Opcode);
    NO_LOCK_PREFIX();
    if (Fast486GetCurrentPrivLevel(State) != 0)
    {
        Fast486ExceptionWithErrorCode(State, FAST486_EXCEPTION_GP, 0);
        return;
    }
    if (State->GeneralRegs[FAST486_REG_ECX].Long == 0x10)
    {
        ULONGLONG tsc = ReadHostTsc();
        State->GeneralRegs[FAST486_REG_EAX].Long = (ULONG)(tsc & 0xFFFFFFFFULL);
        State->GeneralRegs[FAST486_REG_EDX].Long = (ULONG)(tsc >> 32);
    }
    else
    {
        State->GeneralRegs[FAST486_REG_EAX].Long = 0;
        State->GeneralRegs[FAST486_REG_EDX].Long = 0;
    }
}

FAST486_OPCODE_HANDLER(Fast486ExtOpcodeRdtsc)
{
    ULONGLONG tsc;
    UNREFERENCED_PARAMETER(Opcode);
    NO_LOCK_PREFIX();
    tsc = ReadHostTsc();
    State->GeneralRegs[FAST486_REG_EAX].Long = (ULONG)(tsc & 0xFFFFFFFFULL);
    State->GeneralRegs[FAST486_REG_EDX].Long = (ULONG)(tsc >> 32);
}

FAST486_OPCODE_HANDLER(Fast486ExtOpcodeCpuid)
{
    ULONG leaf = State->GeneralRegs[FAST486_REG_EAX].Long;
    UNREFERENCED_PARAMETER(Opcode);
    NO_LOCK_PREFIX();

    if (leaf == 0)
    {
        /* Max standard leaf = 1, Vendor = "GenuineIntel" */
        State->GeneralRegs[FAST486_REG_EAX].Long = 1;
        State->GeneralRegs[FAST486_REG_EBX].Long = 0x756E6547U; /* "Genu" */
        State->GeneralRegs[FAST486_REG_EDX].Long = 0x49656E69U; /* "ineI" */
        State->GeneralRegs[FAST486_REG_ECX].Long = 0x6C65746EU; /* "ntel" */
    }
    else if (leaf == 1)
    {
        /* Pentium II (Deschutes): Family 6, Model 5, Stepping 0 */
        State->GeneralRegs[FAST486_REG_EAX].Long = 0x00000650U;
        State->GeneralRegs[FAST486_REG_EBX].Long = 0x00000000U;
        State->GeneralRegs[FAST486_REG_ECX].Long = 0x00000000U;
        /* EDX: FPU(0) | TSC(4) | MSR(5) | CX8(8) | CMOV(15) | MMX(23) */
        State->GeneralRegs[FAST486_REG_EDX].Long =
            (1U << 0) | (1U << 4) | (1U << 5) | (1U << 8) | (1U << 15) | (1U << 23);
    }
    else
    {
        State->GeneralRegs[FAST486_REG_EAX].Long = 0;
        State->GeneralRegs[FAST486_REG_EBX].Long = 0;
        State->GeneralRegs[FAST486_REG_ECX].Long = 0;
        State->GeneralRegs[FAST486_REG_EDX].Long = 0;
    }
}

FAST486_OPCODE_HANDLER(Fast486ExtOpcodeCmov)
{
    BOOLEAN Size = State->SegmentRegs[FAST486_REG_CS].Size;
    BOOLEAN Cond = FALSE;
    FAST486_MOD_REG_RM ModRegRm;
    ULONG Value = 0;

    NO_LOCK_PREFIX();
    TOGGLE_OPSIZE(Size);

    if (!Fast486ParseModRegRm(State, State->SegmentRegs[FAST486_REG_CS].Size ^ ((State->PrefixFlags & FAST486_PREFIX_ADSIZE) != 0), &ModRegRm))
        return;

    /* Always read source operand (architectural fault semantics) */
    if (Size)
    {
        if (!Fast486ReadModrmDwordOperands(State, &ModRegRm, NULL, &Value)) return;
    }
    else
    {
        USHORT v16 = 0;
        if (!Fast486ReadModrmWordOperands(State, &ModRegRm, NULL, &v16)) return;
        Value = v16;
    }

    switch (Opcode & 0x0F)
    {
        case 0x0: Cond = State->Flags.Of; break;
        case 0x1: Cond = !State->Flags.Of; break;
        case 0x2: Cond = State->Flags.Cf; break;
        case 0x3: Cond = !State->Flags.Cf; break;
        case 0x4: Cond = State->Flags.Zf; break;
        case 0x5: Cond = !State->Flags.Zf; break;
        case 0x6: Cond = State->Flags.Cf || State->Flags.Zf; break;
        case 0x7: Cond = !State->Flags.Cf && !State->Flags.Zf; break;
        case 0x8: Cond = State->Flags.Sf; break;
        case 0x9: Cond = !State->Flags.Sf; break;
        case 0xA: Cond = State->Flags.Pf; break;
        case 0xB: Cond = !State->Flags.Pf; break;
        case 0xC: Cond = (State->Flags.Sf != State->Flags.Of); break;
        case 0xD: Cond = (State->Flags.Sf == State->Flags.Of); break;
        case 0xE: Cond = State->Flags.Zf || (State->Flags.Sf != State->Flags.Of); break;
        case 0xF: Cond = !State->Flags.Zf && (State->Flags.Sf == State->Flags.Of); break;
    }

    if (Cond)
    {
        if (Size) State->GeneralRegs[ModRegRm.Register].Long = Value;
        else      State->GeneralRegs[ModRegRm.Register].LowWord = (USHORT)Value;
    }
}

FAST486_OPCODE_HANDLER(Fast486ExtOpcodeGroup0FC7)
{
    FAST486_MOD_REG_RM ModRegRm;
    BOOLEAN AddrSize = State->SegmentRegs[FAST486_REG_CS].Size ^ ((State->PrefixFlags & FAST486_PREFIX_ADSIZE) != 0);
    ULONGLONG MemVal = 0, Expected, Desired;

    UNREFERENCED_PARAMETER(Opcode);

    if (!Fast486ParseModRegRm(State, AddrSize, &ModRegRm)) return;

    /* Only /1 (CMPXCHG8B m64) is valid on Pentium II */
    if (ModRegRm.Register != 1 || !ModRegRm.Memory)
    {
        Fast486Exception(State, FAST486_EXCEPTION_UD);
        return;
    }

    if (!MmxReadRm64(State, &ModRegRm, &MemVal)) return;

    Expected = ((ULONGLONG)State->GeneralRegs[FAST486_REG_EDX].Long << 32) |
                (ULONGLONG)State->GeneralRegs[FAST486_REG_EAX].Long;
    Desired  = ((ULONGLONG)State->GeneralRegs[FAST486_REG_ECX].Long << 32) |
                (ULONGLONG)State->GeneralRegs[FAST486_REG_EBX].Long;

    if (MemVal == Expected)
    {
        if (!MmxWriteRm64(State, &ModRegRm, Desired)) return;
        State->Flags.Zf = TRUE;
    }
    else
    {
        /* CMPXCHG8B writes the original value even on mismatch (Intel SDM Vol. 2A). */
        if (!MmxWriteRm64(State, &ModRegRm, MemVal)) return;
        State->GeneralRegs[FAST486_REG_EAX].Long = (ULONG)(MemVal & 0xFFFFFFFFULL);
        State->GeneralRegs[FAST486_REG_EDX].Long = (ULONG)(MemVal >> 32);
        State->Flags.Zf = FALSE;
    }
}

/* =========================================================================
 * MMX Instructions (0F 60..7F, 0F D1..FF) + EMMS (0F 77)
 * ========================================================================= */
FAST486_OPCODE_HANDLER(Fast486ExtOpcodeEmms)
{
    UNREFERENCED_PARAMETER(Opcode);
    NO_LOCK_PREFIX();
#ifndef FAST486_NO_FPU
    State->FpuTag = 0xFFFF; /* Mark all x87/MMX registers empty */
#endif
}

FAST486_OPCODE_HANDLER(Fast486ExtOpcodeMmx)
{
    FAST486_MOD_REG_RM ModRegRm;
    BOOLEAN AddrSize = State->SegmentRegs[FAST486_REG_CS].Size ^ ((State->PrefixFlags & FAST486_PREFIX_ADSIZE) != 0);
    ULONGLONG dst = 0, src = 0, res = 0;
    UCHAR dstReg;

    NO_LOCK_PREFIX();

    if (!Fast486ParseModRegRm(State, AddrSize, &ModRegRm)) return;
    dstReg = (UCHAR)ModRegRm.Register;

    /* Special cases: MOVD (6E/7E), MOVQ store (7F), and Immediate Shifts (71/72/73) */
    if (Opcode == 0x6E) /* MOVD mm, r/m32 */
    {
        ULONG v32 = 0;
        if (!Fast486ReadModrmDwordOperands(State, &ModRegRm, NULL, &v32)) return;
        MmxWriteReg(State, dstReg, (ULONGLONG)v32);
        goto Complete;
    }
    if (Opcode == 0x7E) /* MOVD r/m32, mm */
    {
        ULONG v32 = (ULONG)(MmxReadReg(State, dstReg) & 0xFFFFFFFFULL);
        if (!Fast486WriteModrmDwordOperands(State, &ModRegRm, FALSE, v32))
            return;
        goto Complete;
    }
    if (Opcode == 0x7F) /* MOVQ mm/m64, mm */
    {
        if (!MmxWriteRm64(State, &ModRegRm, MmxReadReg(State, dstReg)))
            return;
        goto Complete;
    }
    if (Opcode == 0x71 || Opcode == 0x72 || Opcode == 0x73) /* PSRL/PSRA/PSLL mm, imm8 */
    {
        UCHAR imm8 = 0;
        UCHAR subop = (UCHAR)ModRegRm.Register;
        UCHAR mmReg = (UCHAR)ModRegRm.SecondRegister;
        if (ModRegRm.Memory) { Fast486Exception(State, FAST486_EXCEPTION_UD); return; }
        if (!Fast486FetchByte(State, &imm8)) return;
        dst = MmxReadReg(State, mmReg);
        res = 0;
        if (Opcode == 0x71) /* Word shifts */
        {
            for (int i = 0; i < 4; i++)
            {
                USHORT w = (USHORT)((dst >> (i * 16)) & 0xFFFFU);
                USHORT r = 0;
                if (subop == 2)      r = (imm8 < 16) ? (USHORT)(w >> imm8) : 0;
                else if (subop == 4) r = (USHORT)((SHORT)w >> (imm8 < 16 ? imm8 : 15));
                else if (subop == 6) r = (imm8 < 16) ? (USHORT)(w << imm8) : 0;
                else { Fast486Exception(State, FAST486_EXCEPTION_UD); return; }
                res |= ((ULONGLONG)r) << (i * 16);
            }
        }
        else if (Opcode == 0x72) /* Dword shifts */
        {
            for (int i = 0; i < 2; i++)
            {
                ULONG d = (ULONG)((dst >> (i * 32)) & 0xFFFFFFFFULL);
                ULONG r = 0;
                if (subop == 2)      r = (imm8 < 32) ? (d >> imm8) : 0;
                else if (subop == 4) r = (ULONG)((LONG)d >> (imm8 < 32 ? imm8 : 31));
                else if (subop == 6) r = (imm8 < 32) ? (d << imm8) : 0;
                else { Fast486Exception(State, FAST486_EXCEPTION_UD); return; }
                res |= ((ULONGLONG)r) << (i * 32);
            }
        }
        else /* 0x73: Qword shifts */
        {
            if (subop == 2)      res = (imm8 < 64) ? (dst >> imm8) : 0;
            else if (subop == 6) res = (imm8 < 64) ? (dst << imm8) : 0;
            else { Fast486Exception(State, FAST486_EXCEPTION_UD); return; }
        }
        MmxWriteReg(State, mmReg, res);
        goto Complete;
    }

    dst = MmxReadReg(State, dstReg);
    if (ModRegRm.Memory && Opcode >= 0x60 && Opcode <= 0x62)
    {
        ULONG Low;
        if (!Fast486ReadModrmDwordOperands(State, &ModRegRm, NULL, &Low))
            return;
        src = Low;
    }
    else if (!MmxReadRm64(State, &ModRegRm, &src))
    {
        return;
    }

    switch (Opcode)
    {
        case 0x6F: /* MOVQ mm, mm/m64 */
            res = src;
            break;

        /* Unpack Low / High */
        case 0x60: /* PUNPCKLBW */
            for (int i = 0; i < 4; i++)
            {
                res |= ((dst >> (i * 8)) & 0xFFULL) << (i * 16);
                res |= ((src >> (i * 8)) & 0xFFULL) << (i * 16 + 8);
            }
            break;
        case 0x61: /* PUNPCKLWD */
            for (int i = 0; i < 2; i++)
            {
                res |= ((dst >> (i * 16)) & 0xFFFFULL) << (i * 32);
                res |= ((src >> (i * 16)) & 0xFFFFULL) << (i * 32 + 16);
            }
            break;
        case 0x62: /* PUNPCKLDQ */
            res = (dst & 0xFFFFFFFFULL) | ((src & 0xFFFFFFFFULL) << 32);
            break;
        case 0x68: /* PUNPCKHBW */
            for (int i = 0; i < 4; i++)
            {
                res |= ((dst >> (32 + i * 8)) & 0xFFULL) << (i * 16);
                res |= ((src >> (32 + i * 8)) & 0xFFULL) << (i * 16 + 8);
            }
            break;
        case 0x69: /* PUNPCKHWD */
            for (int i = 0; i < 2; i++)
            {
                res |= ((dst >> (32 + i * 16)) & 0xFFFFULL) << (i * 32);
                res |= ((src >> (32 + i * 16)) & 0xFFFFULL) << (i * 32 + 16);
            }
            break;
        case 0x6A: /* PUNPCKHDQ */
            res = (dst >> 32) | (src & 0xFFFFFFFF00000000ULL);
            break;

        /* Pack with saturation */
        case 0x63: /* PACKSSWB */
            for (int i = 0; i < 4; i++)
            {
                SHORT a = (SHORT)((dst >> (i * 16)) & 0xFFFFU);
                SHORT b = (SHORT)((src >> (i * 16)) & 0xFFFFU);
                res |= ((ULONGLONG)(UCHAR)SatS8(a)) << (i * 8);
                res |= ((ULONGLONG)(UCHAR)SatS8(b)) << (32 + i * 8);
            }
            break;
        case 0x67: /* PACKUSWB */
            for (int i = 0; i < 4; i++)
            {
                SHORT a = (SHORT)((dst >> (i * 16)) & 0xFFFFU);
                SHORT b = (SHORT)((src >> (i * 16)) & 0xFFFFU);
                res |= ((ULONGLONG)SatU8(a)) << (i * 8);
                res |= ((ULONGLONG)SatU8(b)) << (32 + i * 8);
            }
            break;
        case 0x6B: /* PACKSSDW */
            for (int i = 0; i < 2; i++)
            {
                LONG a = (LONG)((dst >> (i * 32)) & 0xFFFFFFFFULL);
                LONG b = (LONG)((src >> (i * 32)) & 0xFFFFFFFFULL);
                res |= ((ULONGLONG)(USHORT)SatS16(a)) << (i * 16);
                res |= ((ULONGLONG)(USHORT)SatS16(b)) << (32 + i * 16);
            }
            break;

        /* Packed Compare */
        case 0x64: /* PCMPGTB */
            for (int i = 0; i < 8; i++)
                if ((signed char)((dst >> (i * 8)) & 0xFF) > (signed char)((src >> (i * 8)) & 0xFF))
                    res |= 0xFFULL << (i * 8);
            break;
        case 0x65: /* PCMPGTW */
            for (int i = 0; i < 4; i++)
                if ((SHORT)((dst >> (i * 16)) & 0xFFFF) > (SHORT)((src >> (i * 16)) & 0xFFFF))
                    res |= 0xFFFFULL << (i * 16);
            break;
        case 0x66: /* PCMPGTD */
            for (int i = 0; i < 2; i++)
                if ((LONG)((dst >> (i * 32)) & 0xFFFFFFFFULL) > (LONG)((src >> (i * 32)) & 0xFFFFFFFFULL))
                    res |= 0xFFFFFFFFULL << (i * 32);
            break;
        case 0x74: /* PCMPEQB */
            for (int i = 0; i < 8; i++)
                if (((dst >> (i * 8)) & 0xFF) == ((src >> (i * 8)) & 0xFF))
                    res |= 0xFFULL << (i * 8);
            break;
        case 0x75: /* PCMPEQW */
            for (int i = 0; i < 4; i++)
                if (((dst >> (i * 16)) & 0xFFFF) == ((src >> (i * 16)) & 0xFFFF))
                    res |= 0xFFFFULL << (i * 16);
            break;
        case 0x76: /* PCMPEQD */
            for (int i = 0; i < 2; i++)
                if (((dst >> (i * 32)) & 0xFFFFFFFFULL) == ((src >> (i * 32)) & 0xFFFFFFFFULL))
                    res |= 0xFFFFFFFFULL << (i * 32);
            break;

        /* Bitwise */
        case 0xDB: res = dst & src;  break; /* PAND */
        case 0xDF: res = ~dst & src; break; /* PANDN */
        case 0xEB: res = dst | src;  break; /* POR */
        case 0xEF: res = dst ^ src;  break; /* PXOR */

        /* Register-count Shifts */
        case 0xD1: /* PSRLW */
            for (int i = 0; i < 4; i++)
            {
                USHORT w = (USHORT)((dst >> (i * 16)) & 0xFFFFU);
                res |= (src < 16 ? ((ULONGLONG)(w >> src)) : 0ULL) << (i * 16);
            }
            break;
        case 0xD2: /* PSRLD */
            for (int i = 0; i < 2; i++)
            {
                ULONG d = (ULONG)((dst >> (i * 32)) & 0xFFFFFFFFULL);
                res |= (src < 32 ? ((ULONGLONG)(d >> src)) : 0ULL) << (i * 32);
            }
            break;
        case 0xD3: /* PSRLQ */
            res = (src < 64) ? (dst >> src) : 0ULL;
            break;
        case 0xE1: /* PSRAW */
            for (int i = 0; i < 4; i++)
            {
                SHORT w = (SHORT)((dst >> (i * 16)) & 0xFFFFU);
                USHORT r = (USHORT)(w >> (src < 16 ? src : 15));
                res |= ((ULONGLONG)r) << (i * 16);
            }
            break;
        case 0xE2: /* PSRAD */
            for (int i = 0; i < 2; i++)
            {
                LONG d = (LONG)((dst >> (i * 32)) & 0xFFFFFFFFULL);
                ULONG r = (ULONG)(d >> (src < 32 ? src : 31));
                res |= ((ULONGLONG)r) << (i * 32);
            }
            break;
        case 0xF1: /* PSLLW */
            for (int i = 0; i < 4; i++)
            {
                USHORT w = (USHORT)((dst >> (i * 16)) & 0xFFFFU);
                res |= (src < 16 ? ((ULONGLONG)(USHORT)(w << src)) : 0ULL) << (i * 16);
            }
            break;
        case 0xF2: /* PSLLD */
            for (int i = 0; i < 2; i++)
            {
                ULONG d = (ULONG)((dst >> (i * 32)) & 0xFFFFFFFFULL);
                res |= (src < 32 ? ((ULONGLONG)(ULONG)(d << src)) : 0ULL) << (i * 32);
            }
            break;
        case 0xF3: /* PSLLQ */
            res = (src < 64) ? (dst << src) : 0ULL;
            break;

        /* Wrapping Add / Sub */
        case 0xFC: /* PADDB */
            for (int i = 0; i < 8; i++)
                res |= ((ULONGLONG)(UCHAR)(((dst >> (i * 8)) & 0xFF) + ((src >> (i * 8)) & 0xFF))) << (i * 8);
            break;
        case 0xFD: /* PADDW */
            for (int i = 0; i < 4; i++)
                res |= ((ULONGLONG)(USHORT)(((dst >> (i * 16)) & 0xFFFF) + ((src >> (i * 16)) & 0xFFFF))) << (i * 16);
            break;
        case 0xFE: /* PADDD */
            for (int i = 0; i < 2; i++)
                res |= ((ULONGLONG)(ULONG)(((dst >> (i * 32)) & 0xFFFFFFFFULL) + ((src >> (i * 32)) & 0xFFFFFFFFULL))) << (i * 32);
            break;
        case 0xF8: /* PSUBB */
            for (int i = 0; i < 8; i++)
                res |= ((ULONGLONG)(UCHAR)(((dst >> (i * 8)) & 0xFF) - ((src >> (i * 8)) & 0xFF))) << (i * 8);
            break;
        case 0xF9: /* PSUBW */
            for (int i = 0; i < 4; i++)
                res |= ((ULONGLONG)(USHORT)(((dst >> (i * 16)) & 0xFFFF) - ((src >> (i * 16)) & 0xFFFF))) << (i * 16);
            break;
        case 0xFA: /* PSUBD */
            for (int i = 0; i < 2; i++)
                res |= ((ULONGLONG)(ULONG)(((dst >> (i * 32)) & 0xFFFFFFFFULL) - ((src >> (i * 32)) & 0xFFFFFFFFULL))) << (i * 32);
            break;

        /* Unsigned Saturating Add / Sub */
        case 0xDC: /* PADDUSB */
            for (int i = 0; i < 8; i++)
                res |= ((ULONGLONG)SatU8((INT)((dst >> (i * 8)) & 0xFF) + (INT)((src >> (i * 8)) & 0xFF))) << (i * 8);
            break;
        case 0xDD: /* PADDUSW */
            for (int i = 0; i < 4; i++)
                res |= ((ULONGLONG)SatU16((INT)((dst >> (i * 16)) & 0xFFFF) + (INT)((src >> (i * 16)) & 0xFFFF))) << (i * 16);
            break;
        case 0xD8: /* PSUBUSB */
            for (int i = 0; i < 8; i++)
                res |= ((ULONGLONG)SatU8((INT)((dst >> (i * 8)) & 0xFF) - (INT)((src >> (i * 8)) & 0xFF))) << (i * 8);
            break;
        case 0xD9: /* PSUBUSW */
            for (int i = 0; i < 4; i++)
                res |= ((ULONGLONG)SatU16((INT)((dst >> (i * 16)) & 0xFFFF) - (INT)((src >> (i * 16)) & 0xFFFF))) << (i * 16);
            break;

        /* Signed Saturating Add / Sub */
        case 0xEC: /* PADDSB */
            for (int i = 0; i < 8; i++)
                res |= ((ULONGLONG)(UCHAR)SatS8((INT)(signed char)((dst >> (i * 8)) & 0xFF) + (INT)(signed char)((src >> (i * 8)) & 0xFF))) << (i * 8);
            break;
        case 0xED: /* PADDSW */
            for (int i = 0; i < 4; i++)
                res |= ((ULONGLONG)(USHORT)SatS16((INT)(SHORT)((dst >> (i * 16)) & 0xFFFF) + (INT)(SHORT)((src >> (i * 16)) & 0xFFFF))) << (i * 16);
            break;
        case 0xE8: /* PSUBSB */
            for (int i = 0; i < 8; i++)
                res |= ((ULONGLONG)(UCHAR)SatS8((INT)(signed char)((dst >> (i * 8)) & 0xFF) - (INT)(signed char)((src >> (i * 8)) & 0xFF))) << (i * 8);
            break;
        case 0xE9: /* PSUBSW */
            for (int i = 0; i < 4; i++)
                res |= ((ULONGLONG)(USHORT)SatS16((INT)(SHORT)((dst >> (i * 16)) & 0xFFFF) - (INT)(SHORT)((src >> (i * 16)) & 0xFFFF))) << (i * 16);
            break;

        /* Packed Multiply */
        case 0xD5: /* PMULLW */
            for (int i = 0; i < 4; i++)
            {
                INT p = (INT)(SHORT)((dst >> (i * 16)) & 0xFFFF) * (INT)(SHORT)((src >> (i * 16)) & 0xFFFF);
                res |= ((ULONGLONG)(USHORT)(p & 0xFFFF)) << (i * 16);
            }
            break;
        case 0xE5: /* PMULHW */
            for (int i = 0; i < 4; i++)
            {
                INT p = (INT)(SHORT)((dst >> (i * 16)) & 0xFFFF) * (INT)(SHORT)((src >> (i * 16)) & 0xFFFF);
                res |= ((ULONGLONG)(USHORT)((p >> 16) & 0xFFFF)) << (i * 16);
            }
            break;
        case 0xF5: /* PMADDWD */
            for (int i = 0; i < 2; i++)
            {
                INT p0 = (INT)(SHORT)((dst >> (i * 32)) & 0xFFFF) * (INT)(SHORT)((src >> (i * 32)) & 0xFFFF);
                INT p1 = (INT)(SHORT)((dst >> (i * 32 + 16)) & 0xFFFF) * (INT)(SHORT)((src >> (i * 32 + 16)) & 0xFFFF);
                res |= ((ULONGLONG)((ULONG)p0 + (ULONG)p1)) << (i * 32);
            }
            break;

        default:
            Fast486Exception(State, FAST486_EXCEPTION_UD);
            return;
    }

    MmxWriteReg(State, dstReg, res);

Complete:
    MmxEnter(State);
}
