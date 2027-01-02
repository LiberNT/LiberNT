/*
 * PROJECT:     LiberNT Alpha64 Unified x86 DBT Library (sdk/lib/x86jit)
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Stage 2 EV6/EV67 Tier 1 baseline block JIT compiler, lazy-EFLAGS
 *              materializer (CF-safe INC/DEC/CLC/STC/CMC), 4 MB arena + 64K hash
 *              table, SMC invalidation, and --verify-jit lockstep verifier.
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <ndk/ntndk.h>
#include <string.h>
#include "x86jit_alpha64.h"
#include "alpha64_emit.h"

/* Map x86 16-bit reg index (0..7: AX,CX,DX,BX,SP,BP,SI,DI) -> pinned Alpha reg */
static const ULONG g_X86RegMap[8] = {
    REG_S2, /* 0: AX */
    REG_S3, /* 1: CX */
    REG_S4, /* 2: DX */
    REG_S5, /* 3: BX */
    REG_T0, /* 4: SP */
    REG_T1, /* 5: BP */
    REG_T2, /* 6: SI */
    REG_T3  /* 7: DI */
};

/* Even parity lookup table for low 8 bits (1 = even parity -> PF=1) */
static UCHAR Parity8(UCHAR v)
{
    v ^= v >> 4;
    v ^= v >> 2;
    v ^= v >> 1;
    return (UCHAR)((~v) & 1);
}

/* Materialize exact x86 EFLAGS from LazyFlagOp/Res/A/B (called at block exit) */
static VOID X86JitMaterializeFlags(X86JIT_GDP *Gdp)
{
    ULONG64 opWord = Gdp->LazyOp;
    ULONG opKind   = (ULONG)((opWord >> 8) & 0x7F);
    ULONG width    = (ULONG)(opWord & 0xFF);
    ULONG64 res    = Gdp->LazyRes;
    ULONG64 a      = Gdp->LazyA;
    ULONG64 b      = Gdp->LazyB;
    ULONG64 flags  = Gdp->Flags;

    if (opKind == X86JIT_FLAG_OP_NONE)
    {
        if (opWord & X86JIT_FLAG_HAS_SAVED_CF)
        {
            if (opWord & X86JIT_FLAG_SAVED_CF_BIT) flags |= 0x0001ULL;
            else flags &= ~0x0001ULL;
            Gdp->Flags = flags;
        }
        return;
    }

    ULONG64 mask = (width == 8) ? 0xFFULL : (width == 16) ? 0xFFFFULL : 0xFFFFFFFFULL;
    ULONG64 signBit = 1ULL << (width - 1);
    ULONG64 r = res & mask;

    /* Clear CF(0), PF(2), AF(4), ZF(6), SF(7), OF(11) */
    ULONG64 oldCf = flags & 1ULL;
    ULONG64 oldAf = flags & 0x0010ULL;
    flags &= ~(0x0001ULL | 0x0004ULL | 0x0010ULL | 0x0040ULL | 0x0080ULL | 0x0800ULL);

    /* ZF, SF, PF */
    if (r == 0) flags |= 0x0040ULL;
    if (r & signBit) flags |= 0x0080ULL;
    if (Parity8((UCHAR)r)) flags |= 0x0004ULL;

    /* CF, AF, OF */
    switch (opKind)
    {
        case X86JIT_FLAG_OP_ADD:
            if ((res >> width) & 1ULL) flags |= 0x0001ULL;
            if ((a ^ b ^ res) & 0x10ULL) flags |= 0x0010ULL;
            if (((a ^ res) & (b ^ res)) & signBit) flags |= 0x0800ULL;
            break;

        case X86JIT_FLAG_OP_SUB:
            if ((res >> width) & 1ULL) flags |= 0x0001ULL;
            if ((a ^ b ^ res) & 0x10ULL) flags |= 0x0010ULL;
            if (((a ^ b) & (a ^ res)) & signBit) flags |= 0x0800ULL;
            break;

        case X86JIT_FLAG_OP_LOGIC:
            /* CF=0, OF=0; AF is undefined on x86 (fast486 preserves oldAf) */
            flags |= oldAf;
            break;

        case X86JIT_FLAG_OP_INC:
            /* INC preserves CF! */
            if (opWord & X86JIT_FLAG_HAS_SAVED_CF)
                flags |= ((opWord & X86JIT_FLAG_SAVED_CF_BIT) ? 1ULL : 0ULL);
            else
                flags |= oldCf;
            if ((a ^ 1ULL ^ res) & 0x10ULL) flags |= 0x0010ULL;
            if (((a ^ res) & (1ULL ^ res)) & signBit) flags |= 0x0800ULL;
            break;

        case X86JIT_FLAG_OP_DEC:
            /* DEC preserves CF! */
            if (opWord & X86JIT_FLAG_HAS_SAVED_CF)
                flags |= ((opWord & X86JIT_FLAG_SAVED_CF_BIT) ? 1ULL : 0ULL);
            else
                flags |= oldCf;
            if ((a ^ 1ULL ^ res) & 0x10ULL) flags |= 0x0010ULL;
            if (((a ^ 1ULL) & (a ^ res)) & signBit) flags |= 0x0800ULL;
            break;

        case X86JIT_FLAG_OP_SHL:
            /* a = orig val, b = shift count (>=1), res = a << b */
            if (b > 0)
            {
                ULONG64 cfBit = (b <= width) ? ((a >> (width - b)) & 1ULL) : 0ULL;
                if (cfBit) flags |= 0x0001ULL;
                if (b == 1 && (((res & signBit) != 0) ^ (cfBit != 0)))
                    flags |= 0x0800ULL;
            }
            flags |= oldAf; /* AF undefined on shifts (fast486 preserves/clears; masked in verify) */
            break;

        case X86JIT_FLAG_OP_SHR:
            /* a = orig val (zero-ext), b = shift count (>=1), res = a >> b */
            if (b > 0)
            {
                ULONG64 cfBit = (b <= width) ? ((a >> (b - 1)) & 1ULL) : 0ULL;
                if (cfBit) flags |= 0x0001ULL;
                if (b == 1 && (a & signBit))
                    flags |= 0x0800ULL;
            }
            flags |= oldAf;
            break;

        case X86JIT_FLAG_OP_SAR:
            /* a = orig val, b = shift count (>=1), res = signed(a) >> b */
            if (b > 0)
            {
                ULONG64 cfBit = (b <= width) ? ((a >> (b - 1)) & 1ULL) : ((a & signBit) ? 1ULL : 0ULL);
                if (cfBit) flags |= 0x0001ULL;
                /* OF = 0 for SAR by 1 */
            }
            flags |= oldAf;
            break;

        default:
            break;
    }

    /* If CLC/STC/CMC ran after the ALU op, saved_cf overrides CF */
    if (opWord & X86JIT_FLAG_HAS_SAVED_CF)
    {
        flags &= ~1ULL;
        if (opWord & X86JIT_FLAG_SAVED_CF_BIT) flags |= 1ULL;
    }

    Gdp->Flags  = flags;
    Gdp->LazyOp = X86JIT_FLAG_OP_NONE;
}

static __inline ULONG HashPc(ULONG LinearPc)
{
    return (LinearPc ^ (LinearPc >> 16)) & (X86JIT_HASH_ENTRIES - 1);
}

/* -------------------------------------------------------------------------
 * Tier 1 Emit Helpers (Strict Alpha EV6/EV67 ISA — zero illegal literals!)
 * ------------------------------------------------------------------------- */
/* Shared Enter/Exit Trampolines emitted ONCE at ArenaBase+0 */
static VOID EmitSharedTrampolines(X86JIT_TIER1 *T1)
{
    ALPHA_EMIT em;
    em.Code     = (ULONG *)T1->ArenaBase;
    em.Count    = 0;
    em.Capacity = 256;
    em.Overflow = FALSE;

    T1->EnterTrampoline = (PVOID)em.Code;
    /* EnterTrampoline(a0 = Gdp, a1 = BlockCode) */
    EmitLDA(&em, REG_SP, -64, REG_SP);
    EmitSTQ(&em, REG_RA,  0, REG_SP);
    EmitSTQ(&em, REG_FP,  8, REG_SP);
    EmitSTQ(&em, REG_S0, 16, REG_SP);
    EmitSTQ(&em, REG_S1, 24, REG_SP);
    EmitSTQ(&em, REG_S2, 32, REG_SP);
    EmitSTQ(&em, REG_S3, 40, REG_SP);
    EmitSTQ(&em, REG_S4, 48, REG_SP);
    EmitSTQ(&em, REG_S5, 56, REG_SP);

    EmitMOV(&em, REG_A0, REG_S0); /* s0 = Gdp */
    EmitLDQ(&em, REG_S1, (SHORT)FIELD_OFFSET(X86JIT_GDP, GuestBase), REG_S0);
    EmitLDQ(&em, REG_T7, (SHORT)FIELD_OFFSET(X86JIT_GDP, DsHost),    REG_S0);
    EmitLDQ(&em, REG_T8, (SHORT)FIELD_OFFSET(X86JIT_GDP, SsHost),    REG_S0);
    EmitLDQ(&em, REG_S2, (SHORT)FIELD_OFFSET(X86JIT_GDP, Eax),       REG_S0);
    EmitLDQ(&em, REG_S3, (SHORT)FIELD_OFFSET(X86JIT_GDP, Ecx),       REG_S0);
    EmitLDQ(&em, REG_S4, (SHORT)FIELD_OFFSET(X86JIT_GDP, Edx),       REG_S0);
    EmitLDQ(&em, REG_S5, (SHORT)FIELD_OFFSET(X86JIT_GDP, Ebx),       REG_S0);
    EmitLDQ(&em, REG_T0, (SHORT)FIELD_OFFSET(X86JIT_GDP, Esp),       REG_S0);
    EmitLDQ(&em, REG_T1, (SHORT)FIELD_OFFSET(X86JIT_GDP, Ebp),       REG_S0);
    EmitLDQ(&em, REG_T2, (SHORT)FIELD_OFFSET(X86JIT_GDP, Esi),       REG_S0);
    EmitLDQ(&em, REG_T3, (SHORT)FIELD_OFFSET(X86JIT_GDP, Edi),       REG_S0);
    /* Pin hot MMX registers MM0..MM2 in a4/a5/pv across the entire JIT slice! */
    EmitLDQ(&em, REG_A4, (SHORT)(FIELD_OFFSET(X86JIT_GDP, Mm) +  0), REG_S0);
    EmitLDQ(&em, REG_A5, (SHORT)(FIELD_OFFSET(X86JIT_GDP, Mm) +  8), REG_S0);
    EmitLDQ(&em, REG_PV, (SHORT)(FIELD_OFFSET(X86JIT_GDP, Mm) + 16), REG_S0);

    /* Seed LazyFlags: t5 = (ZF == 0) ? 1 : 0; t4 = HAS_SAVED_CF | (CF << 16) */
    EmitLDQ(&em, REG_T9, (SHORT)FIELD_OFFSET(X86JIT_GDP, Flags), REG_S0);
    EmitAND_I(&em, REG_T9, 0x40, REG_T5);
    EmitCMPEQ_I(&em, REG_T5, 0, REG_T5);
    EmitAND_I(&em, REG_T9, 1, REG_T9);
    EmitSLL_I(&em, REG_T9, 16, REG_T4);
    EmitLDA(&em, REG_T9, 2, REG_ZERO);
    EmitSLL_I(&em, REG_T9, 16, REG_T9);
    EmitBIS(&em, REG_T4, REG_T9, REG_T4);

    /* a2 = slice counter, a3 = total instrs executed in this slice */
    EmitLDQ(&em, REG_A2, (SHORT)FIELD_OFFSET(X86JIT_GDP, SliceCount), REG_S0);
    EmitMOV(&em, REG_ZERO, REG_A3);

    /* Load RA = ExitTrampoline from Gdp->ExitTramp and jump to BlockCode (a1)! */
    EmitLDQ(&em, REG_RA, (SHORT)FIELD_OFFSET(X86JIT_GDP, ExitTramp), REG_S0);
    EmitJMP(&em, REG_ZERO, REG_A1);

    /* Shared ExitTrampoline: expects NextIp in REG_T9! */
    while ((em.Count & 3) != 0) EmitRaw(&em, 0x47FF041FU); /* NOP align to 16 bytes */
    T1->ExitTrampoline = (PVOID)(em.Code + em.Count);

    EmitZAPNOT_I(&em, REG_T9, 0x0F, REG_T9);
    EmitSTQ(&em, REG_T9, (SHORT)FIELD_OFFSET(X86JIT_GDP, NextIp),    REG_S0);
    EmitSTQ(&em, REG_S2, (SHORT)FIELD_OFFSET(X86JIT_GDP, Eax),       REG_S0);
    EmitSTQ(&em, REG_S3, (SHORT)FIELD_OFFSET(X86JIT_GDP, Ecx),       REG_S0);
    EmitSTQ(&em, REG_S4, (SHORT)FIELD_OFFSET(X86JIT_GDP, Edx),       REG_S0);
    EmitSTQ(&em, REG_S5, (SHORT)FIELD_OFFSET(X86JIT_GDP, Ebx),       REG_S0);
    EmitSTQ(&em, REG_T0, (SHORT)FIELD_OFFSET(X86JIT_GDP, Esp),       REG_S0);
    EmitSTQ(&em, REG_T1, (SHORT)FIELD_OFFSET(X86JIT_GDP, Ebp),       REG_S0);
    EmitSTQ(&em, REG_T2, (SHORT)FIELD_OFFSET(X86JIT_GDP, Esi),       REG_S0);
    EmitSTQ(&em, REG_T3, (SHORT)FIELD_OFFSET(X86JIT_GDP, Edi),       REG_S0);
    EmitSTQ(&em, REG_A4, (SHORT)(FIELD_OFFSET(X86JIT_GDP, Mm) +  0), REG_S0);
    EmitSTQ(&em, REG_A5, (SHORT)(FIELD_OFFSET(X86JIT_GDP, Mm) +  8), REG_S0);
    EmitSTQ(&em, REG_PV, (SHORT)(FIELD_OFFSET(X86JIT_GDP, Mm) + 16), REG_S0);
    EmitSTQ(&em, REG_T4, (SHORT)FIELD_OFFSET(X86JIT_GDP, LazyOp),    REG_S0);
    EmitSTQ(&em, REG_T5, (SHORT)FIELD_OFFSET(X86JIT_GDP, LazyRes),   REG_S0);
    EmitSTQ(&em, REG_T6, (SHORT)FIELD_OFFSET(X86JIT_GDP, LazyA),     REG_S0);
    EmitSTQ(&em, REG_A3, (SHORT)FIELD_OFFSET(X86JIT_GDP, InstrsRan), REG_S0);

    EmitMOV(&em, REG_A3, REG_V0);
    EmitLDQ(&em, REG_RA,  0, REG_SP);
    EmitLDQ(&em, REG_FP,  8, REG_SP);
    EmitLDQ(&em, REG_S0, 16, REG_SP);
    EmitLDQ(&em, REG_S1, 24, REG_SP);
    EmitLDQ(&em, REG_S2, 32, REG_SP);
    EmitLDQ(&em, REG_S3, 40, REG_SP);
    EmitLDQ(&em, REG_S4, 48, REG_SP);
    EmitLDQ(&em, REG_S5, 56, REG_SP);
    EmitLDA(&em, REG_SP, 64, REG_SP);
    EmitRET(&em, REG_ZERO, REG_RA);

    T1->TrampolineBytes = (em.Count * 4 + 15) & ~15U;
    T1->ArenaUsed = T1->TrampolineBytes;
    AlphaMemoryBarrier();
    AlphaImb();
}

static VOID EmitEpilogueReg(ALPHA_EMIT *E, ULONG NextIpReg)
{
    if (NextIpReg != REG_T9) EmitMOV(E, NextIpReg, REG_T9);
    EmitJMP(E, REG_ZERO, REG_RA); /* Jump to shared ExitTrampoline! */
}

static VOID EmitEpilogue(ALPHA_EMIT *E, USHORT NextIp)
{
    EmitMovImm16(E, REG_T9, NextIp);
    EmitJMP(E, REG_ZERO, REG_RA); /* Jump to shared ExitTrampoline! */
}

/* Direct native block chaining within the 4 MB arena (1-cycle Alpha br!) */
static VOID EmitChainOrExit(ALPHA_EMIT *E, PX86JIT_ENGINE Engine, ULONG CsBase,
                            USHORT TargetIp, ULONG LoopTop, USHORT StartIp)
{
    if (!Engine->VerifyJit)
    {
        if (TargetIp == StartIp)
        {
            EmitSUBQ_I(E, REG_A2, 1, REG_A2);
            EmitBNE(E, REG_A2, (LONG)(LoopTop - E->Count - 1));
            EmitEpilogue(E, TargetIp);
            return;
        }

        ULONG targLinear = CsBase + TargetIp;
        ULONG modeFlags  = (ULONG)Engine->Mode | (Engine->Sas.A20Enabled ? 0x100U : 0U);
        X86JIT_HASH_ENTRY *te = &Engine->Tier1.HashTable[HashPc(targLinear)];
        if (te->NativeCode != NULL &&
            te->NativeCode != X86JIT_NATIVE_UNCOMPILABLE &&
            te->GuestLinearPc == targLinear &&
            te->ModeFlags == modeFlags &&
            te->Generation == Engine->Tier1.Generation)
        {
            LONG_PTR diffInsns = ((ULONG *)te->NativeCode - (E->Code + E->Count + 2));
            if (diffInsns >= -0xFFFFF && diffInsns <= 0xFFFFF)
            {
                EmitSUBQ_I(E, REG_A2, 1, REG_A2);
                ULONG brSlice = E->Count;
                EmitBEQ(E, REG_A2, 0); /* slice exhausted -> exit */
                EmitBR(E, REG_ZERO, (LONG)(diffInsns - 1));
                E->Code[brSlice] = EncBr(0x39, REG_A2, (LONG)(E->Count - brSlice - 1));
                EmitEpilogue(E, TargetIp);
                return;
            }
        }
    }
    EmitEpilogue(E, TargetIp);
}

/* Read 8-bit x86 reg (0..3=AL,CL,DL,BL; 4..7=AH,CH,DH,BH) zero-extended into DstReg */
static VOID EmitReadReg8(ALPHA_EMIT *E, ULONG Reg8, ULONG DstReg)
{
    ULONG hostReg = g_X86RegMap[Reg8 & 3];
    if (Reg8 & 4)
    {
        EmitSRL_I(E, hostReg, 8, DstReg);
        EmitZAPNOT_I(E, DstReg, 0x01, DstReg);
    }
    else
    {
        EmitZAPNOT_I(E, hostReg, 0x01, DstReg);
    }
}

/* Write low 8 bits of ValReg into 8-bit x86 reg (0..7) */
static VOID EmitWriteReg8(ALPHA_EMIT *E, ULONG Reg8, ULONG ValReg)
{
    ULONG hostReg = g_X86RegMap[Reg8 & 3];
    EmitZAPNOT_I(E, ValReg, 0x01, REG_T11);
    if (Reg8 & 4)
    {
        EmitZAP_I(E, hostReg, 0x02, hostReg);
        EmitSLL_I(E, REG_T11, 8, REG_T11);
        EmitBIS(E, hostReg, REG_T11, hostReg);
    }
    else
    {
        EmitZAP_I(E, hostReg, 0x01, hostReg);
        EmitBIS(E, hostReg, REG_T11, hostReg);
    }
}

/* Alignment-safe 16-bit load from [AddrReg] into DstReg (clobbers t11) */
static VOID EmitLoad16Safe(ALPHA_EMIT *E, ULONG AddrReg, ULONG DstReg)
{
    EmitLDBU(E, DstReg,  0, AddrReg);
    EmitLDBU(E, REG_T11, 1, AddrReg);
    EmitSLL_I(E, REG_T11, 8, REG_T11);
    EmitBIS(E, DstReg, REG_T11, DstReg);
}

/* Alignment-safe 16-bit store of ValReg to [AddrReg] (clobbers t11) */
static VOID EmitStore16Safe(ALPHA_EMIT *E, ULONG AddrReg, ULONG ValReg)
{
    EmitSTB(E, ValReg, 0, AddrReg);
    EmitSRL_I(E, ValReg, 8, REG_T11);
    EmitSTB(E, REG_T11, 1, AddrReg);
}

/* Push 16-bit ValReg onto SS:SP (clobbers t9, t11) */
static VOID EmitPush16(ALPHA_EMIT *E, ULONG ValReg)
{
    EmitZAPNOT_I(E, REG_T0, 0x03, REG_T9);
    EmitSUBQ_I(E, REG_T9, 2, REG_T9);
    EmitZAPNOT_I(E, REG_T9, 0x03, REG_T9);
    EmitZAP_I(E, REG_T0, 0x03, REG_T0);
    EmitBIS(E, REG_T0, REG_T9, REG_T0);
    EmitADDQ(E, REG_T8, REG_T9, REG_T9); /* SS_Host + SP */
    EmitStore16Safe(E, REG_T9, ValReg);
}

/* Pop 16-bit value from SS:SP into DstReg (clobbers t9, t10, t11) */
static VOID EmitPop16(ALPHA_EMIT *E, ULONG DstReg)
{
    EmitZAPNOT_I(E, REG_T0, 0x03, REG_T9);
    EmitADDQ(E, REG_T8, REG_T9, REG_T9); /* SS_Host + SP */
    EmitLoad16Safe(E, REG_T9, REG_T10);
    EmitZAPNOT_I(E, REG_T0, 0x03, REG_T9);
    EmitADDQ_I(E, REG_T9, 2, REG_T9);
    EmitZAPNOT_I(E, REG_T9, 0x03, REG_T9);
    EmitZAP_I(E, REG_T0, 0x03, REG_T0);
    EmitBIS(E, REG_T0, REG_T9, REG_T0);
    if (DstReg != REG_T10)
    {
        EmitZAP_I(E, DstReg, 0x03, DstReg);
        EmitBIS(E, DstReg, REG_T10, DstReg);
    }
}

/*
 * Decode 16-bit Real Mode ModR/M (mod != 3) into REG_T9 = ea16 (when AddSeg==FALSE)
 * or REG_T9 = SegHost + ea16 (when AddSeg==TRUE).
 * SegOverride: -1 = default (DS/SS), 0=ES, 1=CS, 2=SS, 3=DS.
 * Returns extra bytes consumed after the ModR/M byte (0, 1, or 2).
 */
static ULONG EmitDecodeRm16AddrEx(ALPHA_EMIT *E, PX86JIT_ENGINE Engine, ULONG CsBase,
                                  USHORT DispIp, UCHAR Modrm, INT SegOverride, BOOLEAN AddSeg)
{
    UCHAR mod = (Modrm >> 6) & 3;
    UCHAR rm  = Modrm & 7;
    INT segIdx = (SegOverride >= 0) ? SegOverride : 3; /* default DS */
    ULONG extra = 0;

    if (mod == 0 && rm == 6)
    {
        USHORT disp16 = 0;
        X86JitSasRead(&Engine->Sas, CsBase + DispIp, &disp16, 2);
        EmitMovImm16(E, REG_T9, disp16);
        extra = 2;
    }
    else
    {
        switch (rm)
        {
            case 0: EmitADDQ(E, REG_S5, REG_T2, REG_T9); break; /* BX + SI */
            case 1: EmitADDQ(E, REG_S5, REG_T3, REG_T9); break; /* BX + DI */
            case 2: EmitADDQ(E, REG_T1, REG_T2, REG_T9); if (SegOverride < 0) segIdx = 2; break; /* BP + SI */
            case 3: EmitADDQ(E, REG_T1, REG_T3, REG_T9); if (SegOverride < 0) segIdx = 2; break; /* BP + DI */
            case 4: EmitMOV(E, REG_T2, REG_T9); break; /* SI */
            case 5: EmitMOV(E, REG_T3, REG_T9); break; /* DI */
            case 6: EmitMOV(E, REG_T1, REG_T9); if (SegOverride < 0) segIdx = 2; break; /* BP */
            case 7: EmitMOV(E, REG_S5, REG_T9); break; /* BX */
        }

        if (mod == 1)
        {
            CHAR d8 = 0;
            X86JitSasRead(&Engine->Sas, CsBase + DispIp, &d8, 1);
            if (d8 != 0) EmitLDA(E, REG_T9, (SHORT)d8, REG_T9);
            extra = 1;
        }
        else if (mod == 2)
        {
            USHORT d16 = 0;
            X86JitSasRead(&Engine->Sas, CsBase + DispIp, &d16, 2);
            if (d16 != 0)
            {
                EmitMovImm16(E, REG_T11, d16);
                EmitADDQ(E, REG_T9, REG_T11, REG_T9);
            }
            extra = 2;
        }
        EmitZAPNOT_I(E, REG_T9, 0x03, REG_T9); /* 16-bit wrap */
    }

    if (AddSeg)
    {
        if (segIdx == 3)      EmitADDQ(E, REG_T7, REG_T9, REG_T9); /* DS_Host */
        else if (segIdx == 2) EmitADDQ(E, REG_T8, REG_T9, REG_T9); /* SS_Host */
        else if (segIdx == 0) { EmitLDQ(E, REG_T11, (SHORT)FIELD_OFFSET(X86JIT_GDP, EsHost), REG_S0); EmitADDQ(E, REG_T11, REG_T9, REG_T9); }
        else                  { EmitLDQ(E, REG_T11, (SHORT)FIELD_OFFSET(X86JIT_GDP, CsHost), REG_S0); EmitADDQ(E, REG_T11, REG_T9, REG_T9); }
    }
    return extra;
}

static ULONG EmitDecodeRm16Addr(ALPHA_EMIT *E, PX86JIT_ENGINE Engine, ULONG CsBase,
                                USHORT DispIp, UCHAR Modrm)
{
    return EmitDecodeRm16AddrEx(E, Engine, CsBase, DispIp, Modrm, -1, TRUE);
}

/* Write low 16 bits of ValReg into pinned x86 register DstReg (1 insn in pure 16-bit Real Mode!) */
static VOID EmitWriteReg16(ALPHA_EMIT *E, ULONG DstReg, ULONG ValReg)
{
    EmitZAPNOT_I(E, ValReg, 0x03, DstReg);
}

/* Static intra-block CF state tracker (eliminates runtime CF-save branches in INC/DEC!) */
typedef enum _CF_STATE {
    CF_DYNAMIC = 0,       /* Must extract from LazyRes/LazyOp at runtime */
    CF_KNOWN_0 = 1,       /* Statically 0 (after AND/OR/XOR/TEST/CLC) */
    CF_KNOWN_1 = 2,       /* Statically 1 (after STC) */
    CF_ALREADY_SAVED = 3  /* Already saved in t4 bits 17:16 (after INC/DEC or prologue) */
} CF_STATE;

/* Preserve CF into bit 16 + set HAS_SAVED_CF (bit 17) before INC/DEC */
static VOID EmitPreserveCfForIncDec(ALPHA_EMIT *E, ULONG OpKind, ULONG Width, CF_STATE *CfState)
{
    if (*CfState == CF_ALREADY_SAVED)
    {
        /* t4 bits 17:16 already hold valid saved CF! Just update low 16 bits (2 insns, 0 branches!) */
        EmitZAP_I(E, REG_T4, 0x03, REG_T4);
        EmitLDA(E, REG_T9, (SHORT)((OpKind << 8) | Width), REG_ZERO);
        EmitBIS(E, REG_T4, REG_T9, REG_T4);
        return;
    }
    if (*CfState == CF_KNOWN_0 || *CfState == CF_KNOWN_1)
    {
        /* Statically known CF -> 3 insns, 0 branches! */
        ULONG hiBits = (*CfState == CF_KNOWN_1) ? 3U : 2U; /* bit17=1, bit16=CF */
        EmitLDA(E, REG_T9, (SHORT)hiBits, REG_ZERO);
        EmitSLL_I(E, REG_T9, 16, REG_T4);
        EmitLDA(E, REG_T9, (SHORT)((OpKind << 8) | Width), REG_ZERO);
        EmitBIS(E, REG_T4, REG_T9, REG_T4);
        *CfState = CF_ALREADY_SAVED;
        return;
    }

    /* Dynamic fallback: extract CF from prior op if HAS_SAVED_CF == 0 */
    EmitSRL_I(E, REG_T4, 17, REG_T9);
    EmitAND_I(E, REG_T9, 1, REG_T9);
    ULONG brKeep = E->Count;
    EmitBNE(E, REG_T9, 0); /* if HAS_SAVED_CF, jump to keep_cf */

    EmitSRL_I(E, REG_T4, 8, REG_T9);
    EmitAND_I(E, REG_T9, 0x7F, REG_T9);
    EmitCMPEQ_I(E, REG_T9, X86JIT_FLAG_OP_LOGIC, REG_T10);
    EmitSRL_I(E, REG_T5, (UCHAR)Width, REG_T9);
    EmitAND_I(E, REG_T9, 1, REG_T9);
    EmitCMOVNE(E, REG_T10, REG_ZERO, REG_T9); /* LOGIC -> CF=0 */
    EmitSLL_I(E, REG_T9, 16, REG_T4);
    EmitLDA(E, REG_T10, 2, REG_ZERO);
    EmitSLL_I(E, REG_T10, 16, REG_T10); /* HAS_SAVED_CF */
    EmitBIS(E, REG_T4, REG_T10, REG_T4);

    /* keep_cf: preserve bits 17:16 of t4, replace bits 15:0 with (OpKind<<8)|Width */
    E->Code[brKeep] = EncBr(0x3D, REG_T9, (LONG)(E->Count - brKeep - 1));
    EmitZAP_I(E, REG_T4, 0x03, REG_T4);
    EmitLDA(E, REG_T9, (SHORT)((OpKind << 8) | Width), REG_ZERO);
    EmitBIS(E, REG_T4, REG_T9, REG_T4);
    *CfState = CF_ALREADY_SAVED;
}

/* Emit a 16-bit Real Mode ALU op (op: 0=ADD,1=OR,4=AND,5=SUB,6=XOR,7=CMP)
 * P2 optimization: skip GDP->LazyB memory store for logic ops (OR/AND/XOR/TEST)
 * and track static CF_STATE! */
static VOID EmitAlu16(ALPHA_EMIT *E, UCHAR AluOp, ULONG DstReg, ULONG SrcValReg,
                      BOOLEAN WriteBack, CF_STATE *CfState)
{
    BOOLEAN isLogic = (AluOp == 1 || AluOp == 4 || AluOp == 6);
    EmitZAPNOT_I(E, DstReg, 0x03, REG_T6);    /* LazyA = dst16 */
    EmitZAPNOT_I(E, SrcValReg, 0x03, REG_T10); /* src16 */
    if (!isLogic)
        EmitSTQ(E, REG_T10, (SHORT)FIELD_OFFSET(X86JIT_GDP, LazyB), REG_S0);

    switch (AluOp)
    {
        case 0: /* ADD */
            EmitADDQ(E, REG_T6, REG_T10, REG_T5);
            EmitLDA(E, REG_T4, (SHORT)((X86JIT_FLAG_OP_ADD << 8) | 16), REG_ZERO);
            *CfState = CF_DYNAMIC;
            break;
        case 1: /* OR */
            EmitBIS(E, REG_T6, REG_T10, REG_T5);
            EmitLDA(E, REG_T4, (SHORT)((X86JIT_FLAG_OP_LOGIC << 8) | 16), REG_ZERO);
            *CfState = CF_KNOWN_0;
            break;
        case 4: /* AND */
            EmitAND(E, REG_T6, REG_T10, REG_T5);
            EmitLDA(E, REG_T4, (SHORT)((X86JIT_FLAG_OP_LOGIC << 8) | 16), REG_ZERO);
            *CfState = CF_KNOWN_0;
            break;
        case 5: /* SUB */
        case 7: /* CMP */
            EmitSUBQ(E, REG_T6, REG_T10, REG_T5);
            EmitLDA(E, REG_T4, (SHORT)((X86JIT_FLAG_OP_SUB << 8) | 16), REG_ZERO);
            *CfState = CF_DYNAMIC;
            break;
        case 6: /* XOR */
            EmitXOR(E, REG_T6, REG_T10, REG_T5);
            EmitLDA(E, REG_T4, (SHORT)((X86JIT_FLAG_OP_LOGIC << 8) | 16), REG_ZERO);
            *CfState = CF_KNOWN_0;
            break;
        default:
            break;
    }

    if (WriteBack)
        EmitWriteReg16(E, DstReg, REG_T5);
}

/* Emit an 8-bit Real Mode ALU op (op: 0=ADD,1=OR,4=AND,5=SUB,6=XOR,7=CMP) */
static VOID EmitAlu8(ALPHA_EMIT *E, UCHAR AluOp, ULONG DstReg8, ULONG SrcValReg,
                     BOOLEAN WriteBack, CF_STATE *CfState)
{
    BOOLEAN isLogic = (AluOp == 1 || AluOp == 4 || AluOp == 6);
    EmitReadReg8(E, DstReg8, REG_T6);
    EmitZAPNOT_I(E, SrcValReg, 0x01, REG_T10);
    if (!isLogic)
        EmitSTQ(E, REG_T10, (SHORT)FIELD_OFFSET(X86JIT_GDP, LazyB), REG_S0);

    switch (AluOp)
    {
        case 0: EmitADDQ(E, REG_T6, REG_T10, REG_T5); EmitLDA(E, REG_T4, (SHORT)((X86JIT_FLAG_OP_ADD << 8) | 8), REG_ZERO); *CfState = CF_DYNAMIC; break;
        case 1: EmitBIS (E, REG_T6, REG_T10, REG_T5); EmitLDA(E, REG_T4, (SHORT)((X86JIT_FLAG_OP_LOGIC << 8) | 8), REG_ZERO); *CfState = CF_KNOWN_0; break;
        case 4: EmitAND (E, REG_T6, REG_T10, REG_T5); EmitLDA(E, REG_T4, (SHORT)((X86JIT_FLAG_OP_LOGIC << 8) | 8), REG_ZERO); *CfState = CF_KNOWN_0; break;
        case 5:
        case 7: EmitSUBQ(E, REG_T6, REG_T10, REG_T5); EmitLDA(E, REG_T4, (SHORT)((X86JIT_FLAG_OP_SUB << 8) | 8), REG_ZERO); *CfState = CF_DYNAMIC; break;
        case 6: EmitXOR (E, REG_T6, REG_T10, REG_T5); EmitLDA(E, REG_T4, (SHORT)((X86JIT_FLAG_OP_LOGIC << 8) | 8), REG_ZERO); *CfState = CF_KNOWN_0; break;
        default: break;
    }

    if (WriteBack)
        EmitWriteReg8(E, DstReg8, REG_T5);
}

/* Emit code to compute current CF (0 or 1) into REG_T9 */
static VOID EmitComputeCf(ALPHA_EMIT *E, CF_STATE CfState)
{
    if (CfState == CF_KNOWN_0) { EmitMOV(E, REG_ZERO, REG_T9); return; }
    if (CfState == CF_KNOWN_1) { EmitLDA(E, REG_T9, 1, REG_ZERO); return; }
    if (CfState == CF_ALREADY_SAVED)
    {
        EmitSRL_I(E, REG_T4, 16, REG_T9);
        EmitAND_I(E, REG_T9, 1, REG_T9);
        return;
    }
    /* Dynamic: check HAS_SAVED_CF (bit 17), else extract (t5 >> (t4 & 0xFF)) & 1 */
    EmitSRL_I(E, REG_T4, 17, REG_T9);
    EmitAND_I(E, REG_T9, 1, REG_T9);
    ULONG brSaved = E->Count;
    EmitBNE(E, REG_T9, 0);

    EmitAND_I(E, REG_T4, 0xFF, REG_T10); /* width (8 or 16) */
    EmitSRL(E, REG_T5, REG_T10, REG_T9);
    EmitAND_I(E, REG_T9, 1, REG_T9);
    EmitSRL_I(E, REG_T4, 8, REG_T10);
    EmitAND_I(E, REG_T10, 0x7F, REG_T10);
    EmitCMPEQ_I(E, REG_T10, X86JIT_FLAG_OP_LOGIC, REG_T10);
    EmitCMOVNE(E, REG_T10, REG_ZERO, REG_T9);
    ULONG brDone = E->Count;
    EmitBR(E, REG_ZERO, 0);

    E->Code[brSaved] = EncBr(0x3D, REG_T9, (LONG)(E->Count - brSaved - 1));
    EmitSRL_I(E, REG_T4, 16, REG_T9);
    EmitAND_I(E, REG_T9, 1, REG_T9);

    E->Code[brDone] = EncBr(0x30, REG_ZERO, (LONG)(E->Count - brDone - 1));
}

/* Compile one 16-bit Real Mode basic block starting at (CsBase, StartIp) */
static X86JIT_HASH_ENTRY *X86JitCompileBlock16(PX86JIT_ENGINE Engine, ULONG CsBase, USHORT StartIp)
{
    X86JIT_TIER1 *t1 = &Engine->Tier1;
    ULONG linearPc = CsBase + StartIp;
    ULONG hIdx = HashPc(linearPc);
    X86JIT_HASH_ENTRY *ent = &t1->HashTable[hIdx];

    /* Ensure room in 4 MB arena (if full, flush cleanly) */
    if (t1->ArenaUsed + 16384 > t1->ArenaSize)
        X86JitTier1InvalidateAll(Engine);

    ALPHA_EMIT em;
    em.Code     = (ULONG *)(t1->ArenaBase + t1->ArenaUsed);
    em.Count    = 0;
    em.Capacity = (t1->ArenaSize - t1->ArenaUsed) / 4;
    em.Overflow = FALSE;

    /* No per-block prologue needed — shared EnterTrampoline sets up all pinned regs! */
    ULONG loopTop = 0;

    USHORT ip = StartIp;
    USHORT instrs = 0;
    BOOLEAN ended = FALSE;
    CF_STATE cfState = CF_DYNAMIC;

    while (!ended && instrs < 48 && em.Count + 64 < em.Capacity)
    {
        UCHAR op = 0;
        ULONG curAddr = CsBase + ip;
        if (curAddr + 8 >= Engine->Sas.GuestSize) break;
        X86JitSasRead(&Engine->Sas, curAddr, &op, 1);

        /* 0x90: NOP */
        if (op == 0x90)
        {
            ip++; instrs++;
            continue;
        }

        /* 0xB8..0xBF: MOV r16, imm16 */
        if (op >= 0xB8 && op <= 0xBF)
        {
            USHORT imm = 0;
            X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 1), &imm, 2);
            EmitMovImm16(&em, REG_T9, imm);
            EmitWriteReg16(&em, g_X86RegMap[op - 0xB8], REG_T9);
            ip += 3; instrs++;
            continue;
        }

        /* 0x40..0x47: INC r16 */
        if (op >= 0x40 && op <= 0x47)
        {
            ULONG r = g_X86RegMap[op - 0x40];
            EmitPreserveCfForIncDec(&em, X86JIT_FLAG_OP_INC, 16, &cfState);
            EmitZAPNOT_I(&em, r, 0x03, REG_T6);
            EmitADDQ_I(&em, REG_T6, 1, REG_T5);
            EmitWriteReg16(&em, r, REG_T5);
            ip++; instrs++;
            continue;
        }

        /* 0x48..0x4F: DEC r16 */
        if (op >= 0x48 && op <= 0x4F)
        {
            ULONG r = g_X86RegMap[op - 0x48];
            EmitPreserveCfForIncDec(&em, X86JIT_FLAG_OP_DEC, 16, &cfState);
            EmitZAPNOT_I(&em, r, 0x03, REG_T6);
            EmitSUBQ_I(&em, REG_T6, 1, REG_T5);
            EmitWriteReg16(&em, r, REG_T5);
            ip++; instrs++;
            continue;
        }

        /* 0xF8 CLC / 0xF9 STC */
        if (op == 0xF8 || op == 0xF9)
        {
            EmitLDA(&em, REG_T9, 2, REG_ZERO); /* HAS_SAVED_CF */
            EmitSLL_I(&em, REG_T9, 16, REG_T9);
            EmitBIS(&em, REG_T4, REG_T9, REG_T4);
            EmitLDA(&em, REG_T9, 1, REG_ZERO);
            EmitSLL_I(&em, REG_T9, 16, REG_T9);
            if (op == 0xF8) { EmitBIC(&em, REG_T4, REG_T9, REG_T4); cfState = CF_KNOWN_0; }
            else            { EmitBIS(&em, REG_T4, REG_T9, REG_T4); cfState = CF_KNOWN_1; }
            ip++; instrs++;
            continue;
        }

        /* 0x91..0x97: XCHG AX, r16 */
        if (op >= 0x91 && op <= 0x97)
        {
            ULONG r = g_X86RegMap[op - 0x90];
            EmitZAPNOT_I(&em, REG_S2, 0x03, REG_T9);
            EmitWriteReg16(&em, REG_S2, r);
            EmitWriteReg16(&em, r, REG_T9);
            ip++; instrs++;
            continue;
        }

        /* 0x50..0x57: PUSH r16 */
        if (op >= 0x50 && op <= 0x57)
        {
            EmitPush16(&em, g_X86RegMap[op - 0x50]);
            ip++; instrs++;
            continue;
        }

        /* 0x58..0x5F: POP r16 */
        if (op >= 0x58 && op <= 0x5F)
        {
            EmitPop16(&em, g_X86RegMap[op - 0x58]);
            ip++; instrs++;
            continue;
        }

        /* 0xB0..0xB7: MOV r8, imm8 */
        if (op >= 0xB0 && op <= 0xB7)
        {
            UCHAR imm8 = 0;
            X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 1), &imm8, 1);
            EmitLDA(&em, REG_T9, (SHORT)imm8, REG_ZERO);
            EmitWriteReg8(&em, op - 0xB0, REG_T9);
            ip += 2; instrs++;
            continue;
        }

        /* 0xA0..0xA3: MOV AL/AX, [moffs16] and MOV [moffs16], AL/AX */
        if (op >= 0xA0 && op <= 0xA3)
        {
            USHORT moffs = 0;
            X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 1), &moffs, 2);
            EmitMovImm16(&em, REG_T9, moffs);
            EmitADDQ(&em, REG_T7, REG_T9, REG_T9);
            if (op == 0xA0)      { EmitLDBU(&em, REG_T10, 0, REG_T9); EmitWriteReg8(&em, 0, REG_T10); }
            else if (op == 0xA1) { EmitLoad16Safe(&em, REG_T9, REG_T10); EmitWriteReg16(&em, REG_S2, REG_T10); }
            else if (op == 0xA2) { EmitSTB(&em, REG_S2, 0, REG_T9); }
            else                 { EmitStore16Safe(&em, REG_T9, REG_S2); }
            ip += 3; instrs++;
            continue;
        }

        /* 0x88 / 0x8A: MOV r/m8, r8 and MOV r8, r/m8 */
        if (op == 0x88 || op == 0x8A)
        {
            UCHAR modrm = 0;
            X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 1), &modrm, 1);
            UCHAR reg = (modrm >> 3) & 7;
            if ((modrm & 0xC0) == 0xC0)
            {
                UCHAR rm = modrm & 7;
                if (op == 0x88) { EmitReadReg8(&em, reg, REG_T9); EmitWriteReg8(&em, rm, REG_T9); }
                else            { EmitReadReg8(&em, rm, REG_T9);  EmitWriteReg8(&em, reg, REG_T9); }
                ip += 2; instrs++;
                continue;
            }
            else
            {
                ULONG extra = EmitDecodeRm16Addr(&em, Engine, CsBase, (USHORT)(ip + 2), modrm);
                if (op == 0x88) { EmitReadReg8(&em, reg, REG_T10); EmitSTB(&em, REG_T10, 0, REG_T9); }
                else            { EmitLDBU(&em, REG_T10, 0, REG_T9); EmitWriteReg8(&em, reg, REG_T10); }
                ip += (USHORT)(2 + extra); instrs++;
                continue;
            }
        }

        /* 0x89 / 0x8B: MOV r/m16, r16 and MOV r16, r/m16 */
        if (op == 0x89 || op == 0x8B)
        {
            UCHAR modrm = 0;
            X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 1), &modrm, 1);
            ULONG reg = g_X86RegMap[(modrm >> 3) & 7];
            if ((modrm & 0xC0) == 0xC0)
            {
                ULONG rm = g_X86RegMap[modrm & 7];
                if (op == 0x89) EmitWriteReg16(&em, rm, reg);
                else            EmitWriteReg16(&em, reg, rm);
                ip += 2; instrs++;
                continue;
            }
            else
            {
                ULONG extra = EmitDecodeRm16Addr(&em, Engine, CsBase, (USHORT)(ip + 2), modrm);
                if (op == 0x89) { EmitStore16Safe(&em, REG_T9, reg); }
                else            { EmitLoad16Safe(&em, REG_T9, REG_T10); EmitWriteReg16(&em, reg, REG_T10); }
                ip += (USHORT)(2 + extra); instrs++;
                continue;
            }
        }

        /* 0x84/0x85 TEST r8/r16, r8/r16 (mod==11) & 0xA8/0xA9 TEST AL/AX, imm */
        if (op == 0x85)
        {
            UCHAR modrm = 0;
            X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 1), &modrm, 1);
            if ((modrm & 0xC0) == 0xC0)
            {
                EmitAlu16(&em, 4 /* AND */, g_X86RegMap[modrm & 7], g_X86RegMap[(modrm >> 3) & 7], FALSE, &cfState);
                ip += 2; instrs++;
                continue;
            }
            break;
        }
        if (op == 0xA9)
        {
            USHORT imm = 0;
            X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 1), &imm, 2);
            EmitMovImm16(&em, REG_T9, imm);
            EmitAlu16(&em, 4 /* AND */, REG_S2, REG_T9, FALSE, &cfState);
            ip += 3; instrs++;
            continue;
        }
        if (op == 0x84)
        {
            UCHAR modrm = 0;
            X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 1), &modrm, 1);
            if ((modrm & 0xC0) == 0xC0)
            {
                EmitReadReg8(&em, modrm & 7, REG_T6);
                EmitReadReg8(&em, (modrm >> 3) & 7, REG_T10);
                EmitAND(&em, REG_T6, REG_T10, REG_T5);
                EmitLDA(&em, REG_T4, (SHORT)((X86JIT_FLAG_OP_LOGIC << 8) | 8), REG_ZERO);
                cfState = CF_KNOWN_0;
                ip += 2; instrs++;
                continue;
            }
            break;
        }
        if (op == 0xA8)
        {
            UCHAR imm8 = 0;
            X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 1), &imm8, 1);
            EmitReadReg8(&em, 0, REG_T6);
            EmitLDA(&em, REG_T10, (SHORT)imm8, REG_ZERO);
            EmitAND(&em, REG_T6, REG_T10, REG_T5);
            EmitLDA(&em, REG_T4, (SHORT)((X86JIT_FLAG_OP_LOGIC << 8) | 8), REG_ZERO);
            cfState = CF_KNOWN_0;
            ip += 2; instrs++;
            continue;
        }

        /* 0x01/0x03 ADD, 0x09/0x0B OR, 0x21/0x23 AND, 0x29/0x2B SUB, 0x31/0x33 XOR, 0x39/0x3B CMP */
        if ((op & 0xC5) == 0x01 && ((op >> 3) & 7) != 2 && ((op >> 3) & 7) != 3)
        {
            UCHAR modrm = 0;
            X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 1), &modrm, 1);
            UCHAR alu = (op >> 3) & 7;
            ULONG reg = g_X86RegMap[(modrm >> 3) & 7];
            BOOLEAN dirReg = (op & 0x02) != 0;
            if ((modrm & 0xC0) == 0xC0)
            {
                ULONG rm = g_X86RegMap[modrm & 7];
                EmitAlu16(&em, alu, dirReg ? reg : rm, dirReg ? rm : reg, alu != 7, &cfState);
                ip += 2; instrs++;
                continue;
            }
            else if (dirReg) /* ALU r16, [m16] */
            {
                ULONG extra = EmitDecodeRm16Addr(&em, Engine, CsBase, (USHORT)(ip + 2), modrm);
                EmitLoad16Safe(&em, REG_T9, REG_T10);
                EmitAlu16(&em, alu, reg, REG_T10, alu != 7, &cfState);
                ip += (USHORT)(2 + extra); instrs++;
                continue;
            }
            break;
        }

        /* 0x81 / 0x83: ALU r16, imm16 / imm8-sext (mod==11) */
        if (op == 0x81 || op == 0x83)
        {
            UCHAR modrm = 0;
            X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 1), &modrm, 1);
            UCHAR alu = (modrm >> 3) & 7;
            if ((modrm & 0xC0) == 0xC0 && alu != 2 && alu != 3)
            {
                USHORT imm = 0;
                if (op == 0x83)
                {
                    CHAR s8 = 0;
                    X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 2), &s8, 1);
                    imm = (USHORT)(SHORT)s8;
                    ip += 3;
                }
                else
                {
                    X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 2), &imm, 2);
                    ip += 4;
                }
                EmitMovImm16(&em, REG_T9, imm);
                EmitAlu16(&em, alu, g_X86RegMap[modrm & 7], REG_T9, alu != 7, &cfState);
                instrs++;
                continue;
            }
            break;
        }

        /* 0x05/0x0D/0x25/0x2D/0x35/0x3D: ALU AX, imm16 */
        if ((op & 0xC7) == 0x05 && ((op >> 3) & 7) != 2 && ((op >> 3) & 7) != 3)
        {
            USHORT imm = 0;
            UCHAR alu = (op >> 3) & 7;
            X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 1), &imm, 2);
            EmitMovImm16(&em, REG_T9, imm);
            EmitAlu16(&em, alu, REG_S2, REG_T9, alu != 7, &cfState);
            ip += 3; instrs++;
            continue;
        }

        /* 0xF5: CMC (complement CF) */
        if (op == 0xF5)
        {
            EmitComputeCf(&em, cfState);
            EmitXOR_I(&em, REG_T9, 1, REG_T9);
            EmitSLL_I(&em, REG_T9, 16, REG_T9);
            EmitLDA(&em, REG_T10, 3, REG_ZERO);
            EmitSLL_I(&em, REG_T10, 16, REG_T10);
            EmitBIC(&em, REG_T4, REG_T10, REG_T4);
            EmitLDA(&em, REG_T10, 2, REG_ZERO);
            EmitSLL_I(&em, REG_T10, 16, REG_T10);
            EmitBIS(&em, REG_T4, REG_T10, REG_T4);
            EmitBIS(&em, REG_T4, REG_T9, REG_T4);
            cfState = CF_ALREADY_SAVED;
            ip++; instrs++;
            continue;
        }

        /* 0xC6 / 0xC7: MOV r/m8, imm8 and MOV r/m16, imm16 (/0) */
        if (op == 0xC6 || op == 0xC7)
        {
            UCHAR modrm = 0;
            X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 1), &modrm, 1);
            if (((modrm >> 3) & 7) == 0 && (modrm & 0xC0) != 0xC0)
            {
                ULONG extra = EmitDecodeRm16Addr(&em, Engine, CsBase, (USHORT)(ip + 2), modrm);
                if (op == 0xC6)
                {
                    UCHAR imm8 = 0;
                    X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 2 + extra), &imm8, 1);
                    EmitLDA(&em, REG_T10, (SHORT)imm8, REG_ZERO);
                    EmitSTB(&em, REG_T10, 0, REG_T9);
                    ip += (USHORT)(3 + extra);
                }
                else
                {
                    USHORT imm16 = 0;
                    X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 2 + extra), &imm16, 2);
                    EmitMovImm16(&em, REG_T10, imm16);
                    EmitStore16Safe(&em, REG_T9, REG_T10);
                    ip += (USHORT)(4 + extra);
                }
                instrs++;
                continue;
            }
            break;
        }

        /* 0x00/0x02/0x08/0x0A/0x20/0x22/0x28/0x2A/0x30/0x32/0x38/0x3A: ALU r8, r8 (mod==11) */
        if ((op & 0xC5) == 0x00 && ((op >> 3) & 7) != 2 && ((op >> 3) & 7) != 3)
        {
            UCHAR modrm = 0;
            X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 1), &modrm, 1);
            if ((modrm & 0xC0) == 0xC0)
            {
                UCHAR alu = (op >> 3) & 7;
                UCHAR reg = (modrm >> 3) & 7;
                UCHAR rm  = modrm & 7;
                BOOLEAN dirReg = (op & 0x02) != 0;
                EmitReadReg8(&em, dirReg ? rm : reg, REG_T9);
                EmitAlu8(&em, alu, dirReg ? reg : rm, REG_T9, alu != 7, &cfState);
                ip += 2; instrs++;
                continue;
            }
            break;
        }

        /* 0x04/0x0C/0x24/0x2C/0x34/0x3C: ALU AL, imm8 */
        if ((op & 0xC7) == 0x04 && ((op >> 3) & 7) != 2 && ((op >> 3) & 7) != 3)
        {
            UCHAR imm8 = 0;
            UCHAR alu = (op >> 3) & 7;
            X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 1), &imm8, 1);
            EmitLDA(&em, REG_T9, (SHORT)imm8, REG_ZERO);
            EmitAlu8(&em, alu, 0, REG_T9, alu != 7, &cfState);
            ip += 2; instrs++;
            continue;
        }

        /* 0x80: ALU r8, imm8 (mod==11) */
        if (op == 0x80)
        {
            UCHAR modrm = 0;
            X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 1), &modrm, 1);
            UCHAR alu = (modrm >> 3) & 7;
            if ((modrm & 0xC0) == 0xC0 && alu != 2 && alu != 3)
            {
                UCHAR imm8 = 0;
                X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 2), &imm8, 1);
                EmitLDA(&em, REG_T9, (SHORT)imm8, REG_ZERO);
                EmitAlu8(&em, alu, modrm & 7, REG_T9, alu != 7, &cfState);
                ip += 3; instrs++;
                continue;
            }
            break;
        }

        /* 0x72 JC/JB / 0x73 JNC/JAE rel8 (block terminator — with direct native chaining!) */
        if (op == 0x72 || op == 0x73)
        {
            CHAR rel = 0;
            X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 1), &rel, 1);
            USHORT fallIp = (USHORT)(ip + 2);
            USHORT targIp = (USHORT)(fallIp + (SHORT)rel);
            instrs++;

            EmitADDQ_I(&em, REG_A3, (UCHAR)instrs, REG_A3);
            EmitComputeCf(&em, cfState);
            ULONG brFall = em.Count;
            if (op == 0x72) EmitBEQ(&em, REG_T9, 0); /* JC: if CF == 0 -> fall */
            else            EmitBNE(&em, REG_T9, 0); /* JNC: if CF != 0 -> fall */
            EmitChainOrExit(&em, Engine, CsBase, targIp, loopTop, StartIp);

            em.Code[brFall] = EncBr(op == 0x72 ? 0x39 : 0x3D, REG_T9, (LONG)(em.Count - brFall - 1));
            EmitChainOrExit(&em, Engine, CsBase, fallIp, loopTop, StartIp);
            ended = TRUE;
            break;
        }

        /* 0x8D: LEA r16, [m16] */
        if (op == 0x8D)
        {
            UCHAR modrm = 0;
            X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 1), &modrm, 1);
            if ((modrm & 0xC0) != 0xC0)
            {
                ULONG extra = EmitDecodeRm16AddrEx(&em, Engine, CsBase, (USHORT)(ip + 2), modrm, -1, FALSE);
                EmitWriteReg16(&em, g_X86RegMap[(modrm >> 3) & 7], REG_T9);
                ip += (USHORT)(2 + extra); instrs++;
                continue;
            }
            break;
        }

        /* 0x8C: MOV r16, Sreg (mod==11, sreg 0..3 = ES,CS,SS,DS) */
        if (op == 0x8C)
        {
            UCHAR modrm = 0;
            X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 1), &modrm, 1);
            UCHAR sreg = (modrm >> 3) & 7;
            if ((modrm & 0xC0) == 0xC0 && sreg < 4)
            {
                EmitLDQ(&em, REG_T9, (SHORT)(FIELD_OFFSET(X86JIT_GDP, Sregs) + sreg * 8), REG_S0);
                EmitWriteReg16(&em, g_X86RegMap[modrm & 7], REG_T9);
                ip += 2; instrs++;
                continue;
            }
            break;
        }

        /* 0x98: CBW (AL sign-extended to AX) */
        if (op == 0x98)
        {
            EmitSLL_I(&em, REG_S2, 56, REG_T9);
            EmitSRA_I(&em, REG_T9, 56, REG_T9);
            EmitWriteReg16(&em, REG_S2, REG_T9);
            ip++; instrs++;
            continue;
        }

        /* 0x99: CWD (AX sign-extended to DX:AX) */
        if (op == 0x99)
        {
            EmitSLL_I(&em, REG_S2, 48, REG_T9);
            EmitSRA_I(&em, REG_T9, 63, REG_T9);
            EmitWriteReg16(&em, REG_S4, REG_T9);
            ip++; instrs++;
            continue;
        }

        /* 0xD0/0xD1 (shift by 1) & 0xC0/0xC1 (shift by imm8): SHL(/4), SHR(/5), SAR(/7) */
        if (op == 0xD0 || op == 0xD1 || op == 0xC0 || op == 0xC1)
        {
            UCHAR modrm = 0;
            X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 1), &modrm, 1);
            UCHAR sub = (modrm >> 3) & 7;
            if ((modrm & 0xC0) == 0xC0 && (sub == 4 || sub == 5 || sub == 7))
            {
                BOOLEAN is16 = (op & 1) != 0;
                UCHAR cnt = 1;
                USHORT len = 2;
                if (op == 0xC0 || op == 0xC1)
                {
                    X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 2), &cnt, 1);
                    cnt &= 0x1F;
                    len = 3;
                }
                if (cnt == 0)
                {
                    /* Shift by 0 leaves operand and all flags untouched! */
                    ip += len; instrs++;
                    continue;
                }
                if (cnt <= 16)
                {
                    ULONG rm = modrm & 7;
                    ULONG flagKind = (sub == 4) ? X86JIT_FLAG_OP_SHL :
                                     (sub == 5) ? X86JIT_FLAG_OP_SHR : X86JIT_FLAG_OP_SAR;
                    if (is16)
                    {
                        ULONG r = g_X86RegMap[rm];
                        EmitZAPNOT_I(&em, r, 0x03, REG_T6); /* LazyA = orig16 */
                        EmitLDA(&em, REG_T10, (SHORT)cnt, REG_ZERO);
                        EmitSTQ(&em, REG_T10, (SHORT)FIELD_OFFSET(X86JIT_GDP, LazyB), REG_S0);
                        if (sub == 4)      EmitSLL_I(&em, REG_T6, cnt, REG_T5);
                        else if (sub == 5) EmitSRL_I(&em, REG_T6, cnt, REG_T5);
                        else { EmitSLL_I(&em, REG_T6, 48, REG_T5); EmitSRA_I(&em, REG_T5, (UCHAR)(48 + cnt), REG_T5); }
                        EmitZAPNOT_I(&em, REG_T5, 0x03, REG_T5);
                        EmitWriteReg16(&em, r, REG_T5);
                        EmitLDA(&em, REG_T4, (SHORT)((flagKind << 8) | 16), REG_ZERO);
                    }
                    else
                    {
                        EmitReadReg8(&em, rm, REG_T6);
                        EmitLDA(&em, REG_T10, (SHORT)cnt, REG_ZERO);
                        EmitSTQ(&em, REG_T10, (SHORT)FIELD_OFFSET(X86JIT_GDP, LazyB), REG_S0);
                        if (sub == 4)      EmitSLL_I(&em, REG_T6, cnt, REG_T5);
                        else if (sub == 5) EmitSRL_I(&em, REG_T6, cnt, REG_T5);
                        else { EmitSLL_I(&em, REG_T6, 56, REG_T5); EmitSRA_I(&em, REG_T5, (UCHAR)(56 + cnt), REG_T5); }
                        EmitZAPNOT_I(&em, REG_T5, 0x01, REG_T5);
                        EmitWriteReg8(&em, rm, REG_T5);
                        EmitLDA(&em, REG_T4, (SHORT)((flagKind << 8) | 8), REG_ZERO);
                    }
                    cfState = CF_DYNAMIC;
                    ip += len; instrs++;
                    continue;
                }
            }
            break;
        }

        /* 0xF6/0xF7: /0 TEST r, imm; /2 NOT r; /3 NEG r (mod==11) */
        if (op == 0xF6 || op == 0xF7)
        {
            UCHAR modrm = 0;
            X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 1), &modrm, 1);
            UCHAR sub = (modrm >> 3) & 7;
            if ((modrm & 0xC0) == 0xC0)
            {
                BOOLEAN is16 = (op & 1) != 0;
                ULONG rm = modrm & 7;
                if (sub == 0) /* TEST r, imm */
                {
                    if (is16)
                    {
                        USHORT imm = 0;
                        X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 2), &imm, 2);
                        EmitMovImm16(&em, REG_T9, imm);
                        EmitAlu16(&em, 4, g_X86RegMap[rm], REG_T9, FALSE, &cfState);
                        ip += 4; instrs++; continue;
                    }
                    else
                    {
                        UCHAR imm8 = 0;
                        X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 2), &imm8, 1);
                        EmitLDA(&em, REG_T9, (SHORT)imm8, REG_ZERO);
                        EmitAlu8(&em, 4, rm, REG_T9, FALSE, &cfState);
                        ip += 3; instrs++; continue;
                    }
                }
                else if (sub == 2) /* NOT r (does not affect flags!) */
                {
                    if (is16)
                    {
                        ULONG r = g_X86RegMap[rm];
                        EmitXOR_I(&em, r, 0xFF, REG_T9);
                        EmitLDA(&em, REG_T10, -1, REG_ZERO);
                        EmitXOR(&em, r, REG_T10, REG_T9);
                        EmitWriteReg16(&em, r, REG_T9);
                    }
                    else
                    {
                        EmitReadReg8(&em, rm, REG_T9);
                        EmitXOR_I(&em, REG_T9, 0xFF, REG_T9);
                        EmitWriteReg8(&em, rm, REG_T9);
                    }
                    ip += 2; instrs++; continue;
                }
                else if (sub == 3) /* NEG r (0 - r, SUB flags!) */
                {
                    if (is16)
                    {
                        ULONG r = g_X86RegMap[rm];
                        EmitMOV(&em, REG_ZERO, REG_T6);
                        EmitZAPNOT_I(&em, r, 0x03, REG_T10);
                        EmitSTQ(&em, REG_T10, (SHORT)FIELD_OFFSET(X86JIT_GDP, LazyB), REG_S0);
                        EmitSUBQ(&em, REG_ZERO, REG_T10, REG_T5);
                        EmitWriteReg16(&em, r, REG_T5);
                        EmitLDA(&em, REG_T4, (SHORT)((X86JIT_FLAG_OP_SUB << 8) | 16), REG_ZERO);
                        cfState = CF_DYNAMIC;
                    }
                    else
                    {
                        EmitMOV(&em, REG_ZERO, REG_T6);
                        EmitReadReg8(&em, rm, REG_T10);
                        EmitSTQ(&em, REG_T10, (SHORT)FIELD_OFFSET(X86JIT_GDP, LazyB), REG_S0);
                        EmitSUBQ(&em, REG_ZERO, REG_T10, REG_T5);
                        EmitWriteReg8(&em, rm, REG_T5);
                        EmitLDA(&em, REG_T4, (SHORT)((X86JIT_FLAG_OP_SUB << 8) | 8), REG_ZERO);
                        cfState = CF_DYNAMIC;
                    }
                    ip += 2; instrs++; continue;
                }
            }
            break;
        }

        /* 0xFF: /2 CALL r16, /4 JMP r16, /6 PUSH [m16] */
        if (op == 0xFF)
        {
            UCHAR modrm = 0;
            X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 1), &modrm, 1);
            UCHAR sub = (modrm >> 3) & 7;
            if ((modrm & 0xC0) == 0xC0 && (sub == 2 || sub == 4))
            {
                ULONG r = g_X86RegMap[modrm & 7];
                if (sub == 2)
                {
                    EmitMovImm16(&em, REG_T10, (USHORT)(ip + 2));
                    EmitPush16(&em, REG_T10);
                }
                instrs++;
                EmitADDQ_I(&em, REG_A3, (UCHAR)instrs, REG_A3);
                EmitEpilogueReg(&em, r);
                ended = TRUE;
                break;
            }
            if ((modrm & 0xC0) != 0xC0 && sub == 6)
            {
                ULONG extra = EmitDecodeRm16Addr(&em, Engine, CsBase, (USHORT)(ip + 2), modrm);
                EmitLoad16Safe(&em, REG_T9, REG_T10);
                EmitPush16(&em, REG_T10);
                ip += (USHORT)(2 + extra); instrs++;
                continue;
            }
            break;
        }

        /* 0x76 JBE / 0x77 JA rel8 (CF==1 || ZF==1 vs CF==0 && ZF==0) */
        if (op == 0x76 || op == 0x77)
        {
            CHAR rel = 0;
            X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 1), &rel, 1);
            USHORT fallIp = (USHORT)(ip + 2);
            USHORT targIp = (USHORT)(fallIp + (SHORT)rel);
            instrs++;

            EmitADDQ_I(&em, REG_A3, (UCHAR)instrs, REG_A3);
            EmitComputeCf(&em, cfState);          /* t9 = CF (0/1) */
            EmitZAPNOT_I(&em, REG_T5, 0x03, REG_T10);
            EmitCMPEQ_I(&em, REG_T10, 0, REG_T10); /* t10 = ZF (0/1) */
            EmitBIS(&em, REG_T9, REG_T10, REG_T9); /* t9 = CF | ZF */
            ULONG brFall = em.Count;
            if (op == 0x76) EmitBEQ(&em, REG_T9, 0); /* JBE: if !(CF|ZF) -> fall */
            else            EmitBNE(&em, REG_T9, 0); /* JA:  if  (CF|ZF) -> fall */
            EmitChainOrExit(&em, Engine, CsBase, targIp, loopTop, StartIp);

            em.Code[brFall] = EncBr(op == 0x76 ? 0x39 : 0x3D, REG_T9, (LONG)(em.Count - brFall - 1));
            EmitChainOrExit(&em, Engine, CsBase, fallIp, loopTop, StartIp);
            ended = TRUE;
            break;
        }

        /* 0xEB: JMP rel8 (block terminator — with direct native chaining!) */
        if (op == 0xEB)
        {
            CHAR rel = 0;
            X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 1), &rel, 1);
            USHORT target = (USHORT)(ip + 2 + (SHORT)rel);
            instrs++;
            EmitADDQ_I(&em, REG_A3, (UCHAR)instrs, REG_A3);
            EmitChainOrExit(&em, Engine, CsBase, target, loopTop, StartIp);
            ended = TRUE;
            break;
        }

        /* 0xE9: JMP rel16 (block terminator — with direct native chaining!) */
        if (op == 0xE9)
        {
            SHORT rel16 = 0;
            X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 1), &rel16, 2);
            USHORT target = (USHORT)(ip + 3 + rel16);
            instrs++;
            EmitADDQ_I(&em, REG_A3, (UCHAR)instrs, REG_A3);
            EmitChainOrExit(&em, Engine, CsBase, target, loopTop, StartIp);
            ended = TRUE;
            break;
        }

        /* 0xE8: CALL rel16 (block terminator — with direct native chaining!) */
        if (op == 0xE8)
        {
            SHORT rel16 = 0;
            X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 1), &rel16, 2);
            USHORT fallIp = (USHORT)(ip + 3);
            USHORT target = (USHORT)(fallIp + rel16);
            EmitMovImm16(&em, REG_T10, fallIp);
            EmitPush16(&em, REG_T10);
            instrs++;
            EmitADDQ_I(&em, REG_A3, (UCHAR)instrs, REG_A3);
            EmitChainOrExit(&em, Engine, CsBase, target, loopTop, StartIp);
            ended = TRUE;
            break;
        }

        /* 0xC3: RET near (block terminator) */
        if (op == 0xC3)
        {
            EmitPop16(&em, REG_T10);
            instrs++;
            EmitADDQ_I(&em, REG_A3, (UCHAR)instrs, REG_A3);
            EmitEpilogueReg(&em, REG_T10);
            ended = TRUE;
            break;
        }

        /* 0xE2: LOOP rel8 (block terminator — with direct native chaining!) */
        if (op == 0xE2)
        {
            CHAR rel = 0;
            X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 1), &rel, 1);
            USHORT fallIp = (USHORT)(ip + 2);
            USHORT targIp = (USHORT)(fallIp + (SHORT)rel);
            instrs++;

            EmitADDQ_I(&em, REG_A3, (UCHAR)instrs, REG_A3);
            /* CX = (CX - 1) & 0xFFFF (does not modify flags!) */
            EmitZAPNOT_I(&em, REG_S3, 0x03, REG_T9);
            EmitSUBQ_I(&em, REG_T9, 1, REG_T9);
            EmitWriteReg16(&em, REG_S3, REG_T9);
            EmitZAPNOT_I(&em, REG_S3, 0x03, REG_T9);

            ULONG brFall = em.Count;
            EmitBEQ(&em, REG_T9, 0); /* if CX == 0 -> fallthrough */
            EmitChainOrExit(&em, Engine, CsBase, targIp, loopTop, StartIp);

            em.Code[brFall] = EncBr(0x39, REG_T9, (LONG)(em.Count - brFall - 1));
            EmitChainOrExit(&em, Engine, CsBase, fallIp, loopTop, StartIp);
            ended = TRUE;
            break;
        }

        /* 0x74 JZ / 0x75 JNZ rel8 (block terminator — with direct native chaining!) */
        if (op == 0x74 || op == 0x75)
        {
            CHAR rel = 0;
            X86JitSasRead(&Engine->Sas, CsBase + (USHORT)(ip + 1), &rel, 1);
            USHORT fallIp = (USHORT)(ip + 2);
            USHORT targIp = (USHORT)(fallIp + (SHORT)rel);
            instrs++;

            EmitADDQ_I(&em, REG_A3, (UCHAR)instrs, REG_A3);
            EmitZAPNOT_I(&em, REG_T5, 0x03, REG_T9);
            ULONG brFall = em.Count;
            if (op == 0x74) EmitBNE(&em, REG_T9, 0); /* JZ: if res != 0 -> fall */
            else            EmitBEQ(&em, REG_T9, 0); /* JNZ: if res == 0 -> fall */
            EmitChainOrExit(&em, Engine, CsBase, targIp, loopTop, StartIp);

            em.Code[brFall] = EncBr(op == 0x74 ? 0x3D : 0x39, REG_T9, (LONG)(em.Count - brFall - 1));
            EmitChainOrExit(&em, Engine, CsBase, fallIp, loopTop, StartIp);
            ended = TRUE;
            break;
        }

        /* Unhandled opcode: stop block before this instruction (Tier 0 executes it!) */
        break;
    }

    if (instrs == 0 || em.Overflow)
        return NULL;

    if (!ended)
    {
        EmitADDQ_I(&em, REG_A3, (UCHAR)instrs, REG_A3);
        EmitEpilogue(&em, ip);
    }

    /* Publish compiled block with Alpha SMP memory barrier + user-mode imb */
    AlphaMemoryBarrier();
    AlphaImb();

    ULONG codeBytes = (em.Count * 4 + 15) & ~15U;
    PVOID nativeFn = (PVOID)(t1->ArenaBase + t1->ArenaUsed);
    t1->ArenaUsed += codeBytes;

    ent->GuestLinearPc = linearPc;
    ent->ModeFlags     = (ULONG)Engine->Mode | (Engine->Sas.A20Enabled ? 0x100U : 0U);
    ent->NativeCode    = nativeFn;
    ent->GuestBytes    = (USHORT)(ip - StartIp);
    ent->GuestInstrs   = instrs;
    ent->Generation    = t1->Generation;
    ent->ExecCount     = 0;

    /* Mark guest 8 KB page(s) and exact [min, max] byte interval for false-sharing-free SMC */
    ULONG codeEnd = linearPc + (ent->GuestBytes ? (ent->GuestBytes - 1U) : 0U);
    ULONG pStart  = linearPc / X86JIT_SAS64_PAGE_SIZE;
    ULONG pEnd    = codeEnd / X86JIT_SAS64_PAGE_SIZE;
    for (ULONG p = pStart; p <= pEnd && p < X86JIT_SAS64_NUM_PAGES; p++)
    {
        USHORT lo = (p == pStart) ? (USHORT)(linearPc % X86JIT_SAS64_PAGE_SIZE) : 0;
        USHORT hi = (p == pEnd)   ? (USHORT)(codeEnd % X86JIT_SAS64_PAGE_SIZE)  : (X86JIT_SAS64_PAGE_SIZE - 1);
        if (!Engine->Sas.PageHasJit[p])
        {
            Engine->Sas.PageHasJit[p]  = 1;
            Engine->Sas.PageCodeMin[p] = lo;
            Engine->Sas.PageCodeMax[p] = hi;
        }
        else
        {
            if (lo < Engine->Sas.PageCodeMin[p]) Engine->Sas.PageCodeMin[p] = lo;
            if (hi > Engine->Sas.PageCodeMax[p]) Engine->Sas.PageCodeMax[p] = hi;
        }
        /* Arm hardware PAGE_READONLY SMC protection unless page has frequent false sharing */
        if (!Engine->Sas.PageProtected[p] && Engine->Sas.FalseShareCount[p] < 4)
        {
            DWORD oldProt = 0;
            VirtualProtect(Engine->Sas.GuestBase + p * X86JIT_SAS64_PAGE_SIZE,
                           X86JIT_SAS64_PAGE_SIZE, PAGE_READONLY, &oldProt);
            Engine->Sas.PageProtected[p] = 1;
            if (!Engine->Sas.A20Enabled && p < 8)
            {
                VirtualProtect(Engine->Sas.GuestBase + X86JIT_SAS64_HMA_START + p * X86JIT_SAS64_PAGE_SIZE,
                               X86JIT_SAS64_PAGE_SIZE, PAGE_READONLY, &oldProt);
            }
        }
    }

    t1->BlocksCompiled++;
    return ent;
}

/* =========================================================================
 * MODE_PM32 (32-bit Protected Mode / Flat 32-bit) Tier 1 EV67 JIT Compiler
 *   - Strict zero-extended 32-bit GPR invariant (addq/subq + zapnot 0x0F;
 *     NEVER addl/subl which sign-extend bit 31!)
 *   - Parameterized over X86JIT_MEM_POLICY (OFFSET_BASE / ZERO_BASE_32 / DIRECT_64)
 *   - Uses EV67 CIX (cttz/ctlz) for BSF/BSR, CMOVcc, IMUL, MOVZX, 1-cycle br chain
 * ========================================================================= */
static VOID EmitWriteReg32(ALPHA_EMIT *E, ULONG DstReg, ULONG ValReg)
{
    EmitZAPNOT_I(E, ValReg, 0x0F, DstReg);
}

static VOID EmitApplyMemPolicy32(ALPHA_EMIT *E, PX86JIT_ENGINE Engine, ULONG AddrReg)
{
    EmitZAPNOT_I(E, AddrReg, 0x0F, AddrReg);
    if (Engine->MemPolicy == X86JIT_MEM_POLICY_OFFSET_BASE)
        EmitADDQ(E, REG_S1, AddrReg, AddrReg); /* GuestBase + ea32 */
}

static VOID EmitLoad32Safe(ALPHA_EMIT *E, ULONG AddrReg, ULONG DstReg)
{
    /* Alignment-safe 32-bit load (zero STATUS_DATATYPE_MISALIGNMENT on odd offsets) */
    EmitLDBU(E, DstReg,  0, AddrReg);
    EmitLDBU(E, REG_T11, 1, AddrReg); EmitSLL_I(E, REG_T11, 8,  REG_T11); EmitBIS(E, DstReg, REG_T11, DstReg);
    EmitLDBU(E, REG_T11, 2, AddrReg); EmitSLL_I(E, REG_T11, 16, REG_T11); EmitBIS(E, DstReg, REG_T11, DstReg);
    EmitLDBU(E, REG_T11, 3, AddrReg); EmitSLL_I(E, REG_T11, 24, REG_T11); EmitBIS(E, DstReg, REG_T11, DstReg);
}

static VOID EmitStore32Safe(ALPHA_EMIT *E, ULONG AddrReg, ULONG ValReg)
{
    EmitSTB(E, ValReg, 0, AddrReg);
    EmitSRL_I(E, ValReg, 8,  REG_T11); EmitSTB(E, REG_T11, 1, AddrReg);
    EmitSRL_I(E, ValReg, 16, REG_T11); EmitSTB(E, REG_T11, 2, AddrReg);
    EmitSRL_I(E, ValReg, 24, REG_T11); EmitSTB(E, REG_T11, 3, AddrReg);
}

static VOID EmitAlu32(ALPHA_EMIT *E, UCHAR AluOp, ULONG DstReg, ULONG SrcValReg,
                      BOOLEAN WriteBack, CF_STATE *CfState)
{
    BOOLEAN isLogic = (AluOp == 1 || AluOp == 4 || AluOp == 6);
    EmitZAPNOT_I(E, DstReg, 0x0F, REG_T6);
    EmitZAPNOT_I(E, SrcValReg, 0x0F, REG_T10);
    if (!isLogic)
        EmitSTQ(E, REG_T10, (SHORT)FIELD_OFFSET(X86JIT_GDP, LazyB), REG_S0);

    switch (AluOp)
    {
        case 0: EmitADDQ(E, REG_T6, REG_T10, REG_T5); EmitLDA(E, REG_T4, (SHORT)((X86JIT_FLAG_OP_ADD << 8) | 32), REG_ZERO); *CfState = CF_DYNAMIC; break;
        case 1: EmitBIS (E, REG_T6, REG_T10, REG_T5); EmitLDA(E, REG_T4, (SHORT)((X86JIT_FLAG_OP_LOGIC << 8) | 32), REG_ZERO); *CfState = CF_KNOWN_0; break;
        case 4: EmitAND (E, REG_T6, REG_T10, REG_T5); EmitLDA(E, REG_T4, (SHORT)((X86JIT_FLAG_OP_LOGIC << 8) | 32), REG_ZERO); *CfState = CF_KNOWN_0; break;
        case 5:
        case 7: EmitSUBQ(E, REG_T6, REG_T10, REG_T5); EmitLDA(E, REG_T4, (SHORT)((X86JIT_FLAG_OP_SUB << 8) | 32), REG_ZERO); *CfState = CF_DYNAMIC; break;
        case 6: EmitXOR (E, REG_T6, REG_T10, REG_T5); EmitLDA(E, REG_T4, (SHORT)((X86JIT_FLAG_OP_LOGIC << 8) | 32), REG_ZERO); *CfState = CF_KNOWN_0; break;
        default: break;
    }

    if (WriteBack)
        EmitWriteReg32(E, DstReg, REG_T5);
}

static __inline ULONG MmxPinnedReg(ULONG Idx)
{
    if (Idx == 0) return REG_A4;
    if (Idx == 1) return REG_A5;
    if (Idx == 2) return REG_PV;
    return 0xFFU;
}

static __inline ULONG EmitMmxRead(ALPHA_EMIT *E, ULONG Idx, ULONG ScratchReg)
{
    ULONG p = MmxPinnedReg(Idx);
    if (p != 0xFFU) return p;
    EmitLDQ(E, ScratchReg, (SHORT)(FIELD_OFFSET(X86JIT_GDP, Mm) + Idx * 8), REG_S0);
    return ScratchReg;
}

static __inline VOID EmitMmxWrite(ALPHA_EMIT *E, ULONG Idx, ULONG ValReg)
{
    ULONG p = MmxPinnedReg(Idx);
    if (p != 0xFFU)
    {
        if (ValReg != p) EmitMOV(E, ValReg, p);
    }
    else
    {
        EmitSTQ(E, ValReg, (SHORT)(FIELD_OFFSET(X86JIT_GDP, Mm) + Idx * 8), REG_S0);
    }
}

static VOID EmitFlushMmxState(ALPHA_EMIT *E, UCHAR MmxState)
{
    if (MmxState != 0)
    {
        EmitLDA(E, REG_T11, (SHORT)MmxState, REG_ZERO);
        EmitSTQ(E, REG_T11, (SHORT)FIELD_OFFSET(X86JIT_GDP, MmxState), REG_S0);
    }
}

static VOID EmitEpilogue32Ex(ALPHA_EMIT *E, ULONG NextEip, UCHAR MmxState)
{
    EmitFlushMmxState(E, MmxState);
    EmitMovImm32(E, REG_T9, NextEip);
    EmitJMP(E, REG_ZERO, REG_RA);
}

static VOID EmitChainOrExit32Ex(ALPHA_EMIT *E, PX86JIT_ENGINE Engine, ULONG CsBase,
                                ULONG TargetEip, ULONG LoopTop, ULONG StartEip, UCHAR MmxState)
{
    if (!Engine->VerifyJit)
    {
        if (TargetEip == StartEip)
        {
            EmitSUBQ_I(E, REG_A2, 1, REG_A2);
            EmitBNE(E, REG_A2, (LONG)(LoopTop - E->Count - 1));
            EmitEpilogue32Ex(E, TargetEip, MmxState);
            return;
        }
        ULONG targLinear = CsBase + TargetEip;
        ULONG modeFlags  = (ULONG)Engine->Mode | (Engine->Sas.A20Enabled ? 0x100U : 0U);
        X86JIT_HASH_ENTRY *te = &Engine->Tier1.HashTable[HashPc(targLinear)];
        if (te->NativeCode != NULL &&
            te->NativeCode != X86JIT_NATIVE_UNCOMPILABLE &&
            te->GuestLinearPc == targLinear &&
            te->ModeFlags == modeFlags &&
            te->Generation == Engine->Tier1.Generation)
        {
            LONG_PTR diffInsns = ((ULONG *)te->NativeCode - (E->Code + E->Count + 2 + (MmxState ? 2 : 0)));
            if (diffInsns >= -0xFFFFF && diffInsns <= 0xFFFFF)
            {
                EmitFlushMmxState(E, MmxState);
                EmitSUBQ_I(E, REG_A2, 1, REG_A2);
                ULONG brSlice = E->Count;
                EmitBEQ(E, REG_A2, 0);
                EmitBR(E, REG_ZERO, (LONG)(diffInsns - 1));
                E->Code[brSlice] = EncBr(0x39, REG_A2, (LONG)(E->Count - brSlice - 1));
                EmitEpilogue32Ex(E, TargetEip, 0);
                return;
            }
        }
    }
    EmitEpilogue32Ex(E, TargetEip, MmxState);
}

/* Decode simple 32-bit ModR/M (no SIB, rm != 4) into REG_T9 = host addr */
static INT EmitDecodeRm32Addr(ALPHA_EMIT *E, PX86JIT_ENGINE Engine, ULONG CsBase,
                              ULONG DispEip, UCHAR Modrm)
{
    UCHAR mod = (Modrm >> 6) & 3;
    UCHAR rm  = Modrm & 7;
    if (rm == 4) return -1; /* SIB byte -> fallback to Tier 0 */
    if (mod == 0 && rm == 5)
    {
        ULONG d32 = 0;
        X86JitSasRead(&Engine->Sas, CsBase + DispEip, &d32, 4);
        EmitMovImm32(E, REG_T9, d32);
        EmitApplyMemPolicy32(E, Engine, REG_T9);
        return 4;
    }
    EmitMOV(E, g_X86RegMap[rm], REG_T9);
    INT extra = 0;
    if (mod == 1)
    {
        CHAR d8 = 0;
        X86JitSasRead(&Engine->Sas, CsBase + DispEip, &d8, 1);
        if (d8 != 0) EmitLDA(E, REG_T9, (SHORT)d8, REG_T9);
        extra = 1;
    }
    else if (mod == 2)
    {
        ULONG d32 = 0;
        X86JitSasRead(&Engine->Sas, CsBase + DispEip, &d32, 4);
        if (d32 != 0) { EmitMovImm32(E, REG_T11, d32); EmitADDQ(E, REG_T9, REG_T11, REG_T9); }
        extra = 4;
    }
    EmitApplyMemPolicy32(E, Engine, REG_T9);
    return extra;
}

static X86JIT_HASH_ENTRY *X86JitCompileBlock32(PX86JIT_ENGINE Engine, ULONG CsBase, ULONG StartEip)
{
    X86JIT_TIER1 *t1 = &Engine->Tier1;
    ULONG linearPc = CsBase + StartEip;
    ULONG hIdx = HashPc(linearPc);
    X86JIT_HASH_ENTRY *ent = &t1->HashTable[hIdx];

    if (t1->ArenaUsed + 16384 > t1->ArenaSize)
        X86JitTier1InvalidateAll(Engine);

    ALPHA_EMIT em;
    em.Code     = (ULONG *)(t1->ArenaBase + t1->ArenaUsed);
    em.Count    = 0;
    em.Capacity = (t1->ArenaSize - t1->ArenaUsed) / 4;
    em.Overflow = FALSE;

    ULONG loopTop = 0;
    ULONG eip = StartEip;
    USHORT instrs = 0;
    BOOLEAN ended = FALSE;
    CF_STATE cfState = CF_DYNAMIC;
    UCHAR blockMmxState = 0; /* 0=none, 1=MMX active, 2=EMMS */

    while (!ended && instrs < 48 && em.Count + 64 < em.Capacity)
    {
        UCHAR op = 0;
        ULONG curAddr = CsBase + eip;
        if (curAddr + 12 >= Engine->Sas.GuestSize) break;
        X86JitSasRead(&Engine->Sas, curAddr, &op, 1);

        if (op == 0x90) { eip++; instrs++; continue; }

        /* B8..BF: MOV r32, imm32 */
        if (op >= 0xB8 && op <= 0xBF)
        {
            ULONG imm32 = 0;
            X86JitSasRead(&Engine->Sas, curAddr + 1, &imm32, 4);
            EmitMovImm32(&em, g_X86RegMap[op - 0xB8], imm32);
            eip += 5; instrs++; continue;
        }

        /* 40..47: INC r32; 48..4F: DEC r32 */
        if (op >= 0x40 && op <= 0x4F)
        {
            ULONG r = g_X86RegMap[op & 7];
            BOOLEAN isDec = (op >= 0x48);
            EmitPreserveCfForIncDec(&em, isDec ? X86JIT_FLAG_OP_DEC : X86JIT_FLAG_OP_INC, 32, &cfState);
            EmitZAPNOT_I(&em, r, 0x0F, REG_T6);
            if (isDec) EmitSUBQ_I(&em, REG_T6, 1, REG_T5);
            else       EmitADDQ_I(&em, REG_T6, 1, REG_T5);
            EmitWriteReg32(&em, r, REG_T5);
            eip++; instrs++; continue;
        }

        /* 89 / 8B: MOV r/m32, r32 and MOV r32, r/m32 */
        if (op == 0x89 || op == 0x8B)
        {
            UCHAR modrm = 0;
            X86JitSasRead(&Engine->Sas, curAddr + 1, &modrm, 1);
            ULONG reg = g_X86RegMap[(modrm >> 3) & 7];
            if ((modrm & 0xC0) == 0xC0)
            {
                ULONG rm = g_X86RegMap[modrm & 7];
                if (op == 0x89) EmitWriteReg32(&em, rm, reg);
                else            EmitWriteReg32(&em, reg, rm);
                eip += 2; instrs++; continue;
            }
            INT extra = EmitDecodeRm32Addr(&em, Engine, CsBase, eip + 2, modrm);
            if (extra < 0) break;
            if (op == 0x89) EmitStore32Safe(&em, REG_T9, reg);
            else            { EmitLoad32Safe(&em, REG_T9, REG_T10); EmitWriteReg32(&em, reg, REG_T10); }
            eip += (ULONG)(2 + extra); instrs++; continue;
        }

        /* 01/03..3B: ALU r32, r32 (mod==11) */
        if ((op & 0xC5) == 0x01 && ((op >> 3) & 7) != 2 && ((op >> 3) & 7) != 3)
        {
            UCHAR modrm = 0;
            X86JitSasRead(&Engine->Sas, curAddr + 1, &modrm, 1);
            if ((modrm & 0xC0) == 0xC0)
            {
                UCHAR alu = (op >> 3) & 7;
                ULONG reg = g_X86RegMap[(modrm >> 3) & 7];
                ULONG rm  = g_X86RegMap[modrm & 7];
                BOOLEAN dirReg = (op & 0x02) != 0;
                EmitAlu32(&em, alu, dirReg ? reg : rm, dirReg ? rm : reg, alu != 7, &cfState);
                eip += 2; instrs++; continue;
            }
            break;
        }

        /* 81 / 83: ALU r32, imm32 / imm8-sext (mod==11) */
        if (op == 0x81 || op == 0x83)
        {
            UCHAR modrm = 0;
            X86JitSasRead(&Engine->Sas, curAddr + 1, &modrm, 1);
            UCHAR alu = (modrm >> 3) & 7;
            if ((modrm & 0xC0) == 0xC0 && alu != 2 && alu != 3)
            {
                ULONG imm = 0;
                if (op == 0x83) { CHAR s8 = 0; X86JitSasRead(&Engine->Sas, curAddr + 2, &s8, 1); imm = (ULONG)(LONG)s8; eip += 3; }
                else            { X86JitSasRead(&Engine->Sas, curAddr + 2, &imm, 4); eip += 6; }
                EmitMovImm32(&em, REG_T9, imm);
                EmitAlu32(&em, alu, g_X86RegMap[modrm & 7], REG_T9, alu != 7, &cfState);
                instrs++; continue;
            }
            break;
        }

        /* 0F two-byte opcodes: RDTSC (31), CMOVcc (44/45), MMX (6E/6F/71..73/77/7E/7F/D5/D8/D9/DB/DC/DD/DF/EB/EF/F8..FA/FC..FE),
         * IMUL (AF), BSF (BC), BSR (BD), MOVZX (B6/B7), JZ/JNZ rel32 (84/85) */
        if (op == 0x0F)
        {
            UCHAR op2 = 0;
            X86JitSasRead(&Engine->Sas, curAddr + 1, &op2, 1);

            /* 0F 31: RDTSC -> native Alpha RPCC (skip under VerifyJit for lockstep determinism) */
            if (op2 == 0x31 && !Engine->VerifyJit)
            {
                EmitRPCC(&em, REG_T9);
                EmitZAPNOT_I(&em, REG_T9, 0x0F, REG_S2); /* EAX = low 32 bits of cycle counter */
                EmitSRL_I(&em, REG_T9, 32, REG_S4);      /* EDX = high 32 bits */
                EmitZAPNOT_I(&em, REG_S4, 0x0F, REG_S4);
                eip += 2; instrs++; continue;
            }

            /* 0F 77: EMMS */
            if (op2 == 0x77)
            {
                blockMmxState = 2;
                eip += 2; instrs++; continue;
            }

            /* MMX fast paths in MODE_PM32: pinned MM0..MM2 (a4/a5/pv), hoisted MmxState,
             * pre-materialized SWAR masks, EV67 MVI (minub8/maxub8/minuw4/maxuw4/unpkbw/pkwb),
             * Alpha cmpbge+zapnot (PCMPEQB), and memory-operand MOVQ! */
            if (op2 == 0x60 || op2 == 0x67 || op2 == 0x68 ||
                op2 == 0x6E || op2 == 0x7E || op2 == 0x6F || op2 == 0x7F ||
                op2 == 0x71 || op2 == 0x72 || op2 == 0x73 || op2 == 0x74 ||
                op2 == 0xD5 || op2 == 0xD8 || op2 == 0xD9 || op2 == 0xDB ||
                op2 == 0xDC || op2 == 0xDD || op2 == 0xDF || op2 == 0xEB ||
                op2 == 0xEF || op2 == 0xF5 || op2 == 0xF8 || op2 == 0xF9 ||
                op2 == 0xFA || op2 == 0xFC || op2 == 0xFD || op2 == 0xFE)
            {
                UCHAR modrm = 0;
                X86JitSasRead(&Engine->Sas, curAddr + 2, &modrm, 1);

                /* Memory-operand MOVQ mm, [mem] (0F 6F) / MOVQ [mem], mm (0F 7F) */
                if ((op2 == 0x6F || op2 == 0x7F) && (modrm & 0xC0) != 0xC0)
                {
                    ULONG rReg = (modrm >> 3) & 7;
                    INT extra = EmitDecodeRm32Addr(&em, Engine, CsBase, eip + 3, modrm);
                    if (extra >= 0)
                    {
                        if (op2 == 0x6F)
                        {
                            ULONG pDst = MmxPinnedReg(rReg);
                            if (pDst != 0xFFU) EmitLDQ(&em, pDst, 0, REG_T9);
                            else { EmitLDQ(&em, REG_T10, 0, REG_T9); EmitMmxWrite(&em, rReg, REG_T10); }
                        }
                        else
                        {
                            ULONG rSrc = EmitMmxRead(&em, rReg, REG_T10);
                            EmitSTQ(&em, rSrc, 0, REG_T9);
                        }
                        blockMmxState = 1;
                        eip += (ULONG)(3 + extra); instrs++; continue;
                    }
                    break;
                }

                if ((modrm & 0xC0) == 0xC0)
                {
                    ULONG rReg = (modrm >> 3) & 7;
                    ULONG rRm  = modrm & 7;

                    /* Immediate MMX shifts: 0F 71/72/73 /2(PSRL) /6(PSLL) mm, imm8 */
                    if (op2 == 0x71 || op2 == 0x72 || op2 == 0x73)
                    {
                        UCHAR imm8 = 0;
                        X86JitSasRead(&Engine->Sas, curAddr + 3, &imm8, 1);
                        if (rReg == 2 || rReg == 6)
                        {
                            ULONG rVal = EmitMmxRead(&em, rRm, REG_T9);
                            ULONG pDst = MmxPinnedReg(rRm);
                            ULONG rOut = (pDst != 0xFFU) ? pDst : REG_T9;
                            if (op2 == 0x73)
                            {
                                if (imm8 >= 64)      EmitMOV(&em, REG_ZERO, rOut);
                                else if (rReg == 2)  EmitSRL_I(&em, rVal, imm8, rOut);
                                else                 EmitSLL_I(&em, rVal, imm8, rOut);
                            }
                            else if (op2 == 0x71) /* Word shift */
                            {
                                if (imm8 >= 16) EmitMOV(&em, REG_ZERO, rOut);
                                else if (imm8 > 0)
                                {
                                    USHORT keep = (rReg == 2) ? (USHORT)(0xFFFFU >> imm8) : (USHORT)((0xFFFFU << imm8) & 0xFFFFU);
                                    EmitMovImm16(&em, REG_T10, keep);
                                    EmitSLL_I(&em, REG_T10, 16, REG_T11); EmitBIS(&em, REG_T10, REG_T11, REG_T10);
                                    EmitSLL_I(&em, REG_T10, 32, REG_T11); EmitBIS(&em, REG_T10, REG_T11, REG_T10);
                                    if (rReg == 2) EmitSRL_I(&em, rVal, imm8, rOut);
                                    else           EmitSLL_I(&em, rVal, imm8, rOut);
                                    EmitAND(&em, rOut, REG_T10, rOut);
                                }
                            }
                            else /* 0x72: Dword shift */
                            {
                                if (imm8 >= 32) EmitMOV(&em, REG_ZERO, rOut);
                                else if (imm8 > 0)
                                {
                                    ULONG keep = (rReg == 2) ? (0xFFFFFFFFU >> imm8) : (0xFFFFFFFFU << imm8);
                                    EmitMovImm32(&em, REG_T10, keep);
                                    EmitSLL_I(&em, REG_T10, 32, REG_T11); EmitBIS(&em, REG_T10, REG_T11, REG_T10);
                                    if (rReg == 2) EmitSRL_I(&em, rVal, imm8, rOut);
                                    else           EmitSLL_I(&em, rVal, imm8, rOut);
                                    EmitAND(&em, rOut, REG_T10, rOut);
                                }
                            }
                            EmitMmxWrite(&em, rRm, rOut);
                            blockMmxState = 1;
                            eip += 4; instrs++; continue;
                        }
                        break;
                    }

                    /* Ops requiring EV67 MVI */
                    if ((op2 == 0x60 || op2 == 0x67 || op2 == 0x68 ||
                         op2 == 0xD8 || op2 == 0xD9 || op2 == 0xDC || op2 == 0xDD) &&
                        !Engine->AlphaCaps.HasMvi)
                        break;

                    if (op2 == 0x6E) /* MOVD mm, r32 */
                    {
                        ULONG pDst = MmxPinnedReg(rReg);
                        ULONG rOut = (pDst != 0xFFU) ? pDst : REG_T9;
                        EmitZAPNOT_I(&em, g_X86RegMap[rRm], 0x0F, rOut);
                        EmitMmxWrite(&em, rReg, rOut);
                    }
                    else if (op2 == 0x7E) /* MOVD r32, mm */
                    {
                        ULONG rSrc = EmitMmxRead(&em, rReg, REG_T9);
                        EmitWriteReg32(&em, g_X86RegMap[rRm], rSrc);
                    }
                    else if (op2 == 0x6F) /* MOVQ mm, mm */
                    {
                        ULONG rSrc = EmitMmxRead(&em, rRm, REG_T9);
                        EmitMmxWrite(&em, rReg, rSrc);
                    }
                    else if (op2 == 0x7F) /* MOVQ mm/rm, mm/reg */
                    {
                        ULONG rSrc = EmitMmxRead(&em, rReg, REG_T9);
                        EmitMmxWrite(&em, rRm, rSrc);
                    }
                    else
                    {
                        /* Binary MMX op: direct pinned register operands (ZERO ldq/stq for MM0..MM2!) */
                        ULONG rA   = EmitMmxRead(&em, rReg, REG_T9);
                        ULONG rB   = EmitMmxRead(&em, rRm,  REG_T10);
                        ULONG pDst = MmxPinnedReg(rReg);
                        ULONG rOut = (pDst != 0xFFU) ? pDst : REG_T9;

                        if      (op2 == 0xDB) { EmitAND(&em, rA, rB, rOut); } /* PAND (1 insn!) */
                        else if (op2 == 0xDF) { EmitBIC(&em, rB, rA, rOut); } /* PANDN (1 insn!) */
                        else if (op2 == 0xEB) { EmitBIS(&em, rA, rB, rOut); } /* POR (1 insn!) */
                        else if (op2 == 0xEF) { EmitXOR(&em, rA, rB, rOut); } /* PXOR (1 insn!) */
                        else if (op2 == 0xDC) /* PADDUSB via EV67 MVI minub8 (3 insns!) */
                        {
                            EmitORNOT(&em, REG_ZERO, rA, REG_T11);
                            EmitMINUB8(&em, rB, REG_T11, REG_T11);
                            EmitADDQ(&em, rA, REG_T11, rOut);
                        }
                        else if (op2 == 0xD8) /* PSUBUSB via EV67 MVI maxub8 (2 insns!) */
                        {
                            EmitMAXUB8(&em, rA, rB, REG_T11);
                            EmitSUBQ(&em, REG_T11, rB, rOut);
                        }
                        else if (op2 == 0xDD) /* PADDUSW via EV67 MVI minuw4 (3 insns!) */
                        {
                            EmitORNOT(&em, REG_ZERO, rA, REG_T11);
                            EmitMINUW4(&em, rB, REG_T11, REG_T11);
                            EmitADDQ(&em, rA, REG_T11, rOut);
                        }
                        else if (op2 == 0xD9) /* PSUBUSW via EV67 MVI maxuw4 (2 insns!) */
                        {
                            EmitMAXUW4(&em, rA, rB, REG_T11);
                            EmitSUBQ(&em, REG_T11, rB, rOut);
                        }
                        else if (op2 == 0x74) /* PCMPEQB via Alpha cmpbge + zapnot (4 insns!) */
                        {
                            EmitXOR(&em, rA, rB, REG_T11);
                            EmitCMPBGE(&em, REG_ZERO, REG_T11, REG_A0);
                            EmitLDA(&em, REG_A1, -1, REG_ZERO);
                            EmitZAPNOT(&em, REG_A1, REG_A0, rOut);
                        }
                        else if (op2 == 0x60) /* PUNPCKLBW via EV67 MVI unpkbw (4 insns!) */
                        {
                            EmitUNPKBW(&em, rA, REG_T11);
                            EmitUNPKBW(&em, rB, REG_A0);
                            EmitSLL_I(&em, REG_A0, 8, REG_A0);
                            EmitBIS(&em, REG_T11, REG_A0, rOut);
                        }
                        else if (op2 == 0x68) /* PUNPCKHBW via EV67 MVI unpkbw (6 insns!) */
                        {
                            EmitSRL_I(&em, rA, 32, REG_T11);
                            EmitSRL_I(&em, rB, 32, REG_A0);
                            EmitUNPKBW(&em, REG_T11, REG_T11);
                            EmitUNPKBW(&em, REG_A0,  REG_A0);
                            EmitSLL_I(&em, REG_A0, 8, REG_A0);
                            EmitBIS(&em, REG_T11, REG_A0, rOut);
                        }
                        else if (op2 == 0x67) /* PACKUSWB via EV67 MVI maxsw4+minuw4+pkwb (9 insns!) */
                        {
                            EmitLDQ(&em, REG_A0, (SHORT)FIELD_OFFSET(X86JIT_GDP, Mask00FF), REG_S0);
                            EmitMAXSW4(&em, rA, REG_ZERO, REG_T11);
                            EmitMINUW4(&em, REG_T11, REG_A0, REG_T11);
                            EmitPKWB(&em, REG_T11, REG_T11);
                            EmitMAXSW4(&em, rB, REG_ZERO, REG_A1);
                            EmitMINUW4(&em, REG_A1, REG_A0, REG_A1);
                            EmitPKWB(&em, REG_A1, REG_A1);
                            EmitSLL_I(&em, REG_A1, 32, REG_A1);
                            EmitBIS(&em, REG_T11, REG_A1, rOut);
                        }
                        else if (op2 == 0xFC || op2 == 0xFD || op2 == 0xF8 || op2 == 0xF9)
                        {
                            /* Pre-materialized GDP SWAR masks: 8 insns total (down from 14!) */
                            SHORT offLo = (SHORT)((op2 == 0xFC || op2 == 0xF8) ? FIELD_OFFSET(X86JIT_GDP, Mask7F) : FIELD_OFFSET(X86JIT_GDP, Mask7FFF));
                            SHORT offHi = (SHORT)((op2 == 0xFC || op2 == 0xF8) ? FIELD_OFFSET(X86JIT_GDP, Mask80) : FIELD_OFFSET(X86JIT_GDP, Mask8000));
                            EmitLDQ(&em, REG_A0, offLo, REG_S0);
                            EmitLDQ(&em, REG_A1, offHi, REG_S0);
                            EmitXOR(&em, rA, rB, REG_V0);
                            EmitAND(&em, REG_V0, REG_A1, REG_V0);
                            if (op2 == 0xFC || op2 == 0xFD)
                            {
                                EmitAND(&em, rA, REG_A0, REG_T11);
                                EmitAND(&em, rB, REG_A0, REG_A0);
                                EmitADDQ(&em, REG_T11, REG_A0, rOut);
                                EmitXOR(&em, rOut, REG_V0, rOut);
                            }
                            else
                            {
                                EmitBIS(&em, rA, REG_A1, REG_T11);
                                EmitAND(&em, rB, REG_A0, REG_A0);
                                EmitSUBQ(&em, REG_T11, REG_A0, rOut);
                                EmitXOR(&em, rOut, REG_V0, rOut);
                                EmitXOR(&em, rOut, REG_A1, rOut);
                            }
                        }
                        else if (op2 == 0xFE || op2 == 0xFA) /* PADDD / PSUBD */
                        {
                            EmitZAPNOT_I(&em, rA, 0x0F, REG_T11);
                            EmitZAPNOT_I(&em, rB, 0x0F, REG_A0);
                            if (op2 == 0xFE) EmitADDQ(&em, REG_T11, REG_A0, REG_T11);
                            else             EmitSUBQ(&em, REG_T11, REG_A0, REG_T11);
                            EmitZAPNOT_I(&em, REG_T11, 0x0F, REG_T11);
                            EmitSRL_I(&em, rA, 32, REG_A0);
                            EmitSRL_I(&em, rB, 32, REG_A1);
                            if (op2 == 0xFE) EmitADDQ(&em, REG_A0, REG_A1, REG_A0);
                            else             EmitSUBQ(&em, REG_A0, REG_A1, REG_A0);
                            EmitSLL_I(&em, REG_A0, 32, REG_A0);
                            EmitBIS(&em, REG_T11, REG_A0, rOut);
                        }
                        else if (op2 == 0xD5) /* PMULLW: 4-lane unrolled mulq + inswl */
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
                        else if (op2 == 0xF5) /* PMADDWD: 2 x (a0*b0 + a1*b1) signed 16->32 */
                        {
                            /* Low dword: lane 0 + lane 1 */
                            EmitEXTWL_I(&em, rA, 0, REG_T11); EmitSEXTW(&em, REG_T11, REG_T11);
                            EmitEXTWL_I(&em, rB, 0, REG_A0);  EmitSEXTW(&em, REG_A0,  REG_A0);
                            EmitMULQ(&em, REG_T11, REG_A0, REG_V0);
                            EmitEXTWL_I(&em, rA, 2, REG_T11); EmitSEXTW(&em, REG_T11, REG_T11);
                            EmitEXTWL_I(&em, rB, 2, REG_A0);  EmitSEXTW(&em, REG_A0,  REG_A0);
                            EmitMULQ(&em, REG_T11, REG_A0, REG_T11);
                            EmitADDQ(&em, REG_V0, REG_T11, REG_V0);
                            EmitZAPNOT_I(&em, REG_V0, 0x0F, REG_V0);
                            /* High dword: lane 2 + lane 3 */
                            EmitEXTWL_I(&em, rA, 4, REG_T11); EmitSEXTW(&em, REG_T11, REG_T11);
                            EmitEXTWL_I(&em, rB, 4, REG_A0);  EmitSEXTW(&em, REG_A0,  REG_A0);
                            EmitMULQ(&em, REG_T11, REG_A0, REG_A1);
                            EmitEXTWL_I(&em, rA, 6, REG_T11); EmitSEXTW(&em, REG_T11, REG_T11);
                            EmitEXTWL_I(&em, rB, 6, REG_A0);  EmitSEXTW(&em, REG_A0,  REG_A0);
                            EmitMULQ(&em, REG_T11, REG_A0, REG_T11);
                            EmitADDQ(&em, REG_A1, REG_T11, REG_A1);
                            EmitSLL_I(&em, REG_A1, 32, REG_A1);
                            EmitBIS(&em, REG_V0, REG_A1, rOut);
                        }
                        EmitMmxWrite(&em, rReg, rOut);
                    }
                    blockMmxState = 1;
                    eip += 3; instrs++; continue;
                }
                break;
            }

            if (op2 == 0xAF) /* IMUL r32, r32 */
            {
                UCHAR modrm = 0;
                X86JitSasRead(&Engine->Sas, curAddr + 2, &modrm, 1);
                if ((modrm & 0xC0) == 0xC0)
                {
                    ULONG dst = g_X86RegMap[(modrm >> 3) & 7];
                    ULONG src = g_X86RegMap[modrm & 7];
                    EmitMULQ(&em, dst, src, REG_T9);
                    EmitWriteReg32(&em, dst, REG_T9);
                    eip += 3; instrs++; continue;
                }
                break;
            }
            if ((op2 == 0xBC || op2 == 0xBD) && Engine->AlphaCaps.HasCix) /* BSF / BSR r32, r32 via EV67 CIX! */
            {
                UCHAR modrm = 0;
                X86JitSasRead(&Engine->Sas, curAddr + 2, &modrm, 1);
                if ((modrm & 0xC0) == 0xC0)
                {
                    ULONG dst = g_X86RegMap[(modrm >> 3) & 7];
                    ULONG src = g_X86RegMap[modrm & 7];
                    EmitZAPNOT_I(&em, src, 0x0F, REG_T5); /* ZF = (src == 0) */
                    if (op2 == 0xBC)
                    {
                        EmitCTTZ(&em, REG_T5, REG_T9);
                    }
                    else
                    {
                        EmitCTLZ(&em, REG_T5, REG_T9);
                        EmitLDA(&em, REG_T10, 63, REG_ZERO);
                        EmitSUBQ(&em, REG_T10, REG_T9, REG_T9);
                    }
                    EmitCMOVNE(&em, REG_T5, REG_T9, dst);
                    EmitLDA(&em, REG_T4, (SHORT)((X86JIT_FLAG_OP_LOGIC << 8) | 32), REG_ZERO);
                    cfState = CF_KNOWN_0;
                    eip += 3; instrs++; continue;
                }
                break;
            }
            if (op2 == 0x44 || op2 == 0x45) /* CMOVE / CMOVNE r32, r32 */
            {
                UCHAR modrm = 0;
                X86JitSasRead(&Engine->Sas, curAddr + 2, &modrm, 1);
                if ((modrm & 0xC0) == 0xC0)
                {
                    ULONG dst = g_X86RegMap[(modrm >> 3) & 7];
                    ULONG src = g_X86RegMap[modrm & 7];
                    EmitZAPNOT_I(&em, REG_T5, 0x0F, REG_T9);
                    if (op2 == 0x44) EmitCMOVEQ(&em, REG_T9, src, dst);
                    else             EmitCMOVNE(&em, REG_T9, src, dst);
                    eip += 3; instrs++; continue;
                }
                break;
            }
            if (op2 == 0xB6 || op2 == 0xB7) /* MOVZX r32, r8/r16 */
            {
                UCHAR modrm = 0;
                X86JitSasRead(&Engine->Sas, curAddr + 2, &modrm, 1);
                if ((modrm & 0xC0) == 0xC0)
                {
                    ULONG dst = g_X86RegMap[(modrm >> 3) & 7];
                    if (op2 == 0xB6) { EmitReadReg8(&em, modrm & 7, REG_T9); EmitWriteReg32(&em, dst, REG_T9); }
                    else             { EmitZAPNOT_I(&em, g_X86RegMap[modrm & 7], 0x03, dst); }
                    eip += 3; instrs++; continue;
                }
                break;
            }
            if (op2 == 0x84 || op2 == 0x85) /* JZ / JNZ rel32 */
            {
                LONG rel32 = 0;
                X86JitSasRead(&Engine->Sas, curAddr + 2, &rel32, 4);
                ULONG fallEip = eip + 6;
                ULONG targEip = (ULONG)((LONG)fallEip + rel32);
                instrs++;
                EmitADDQ_I(&em, REG_A3, (UCHAR)instrs, REG_A3);
                EmitZAPNOT_I(&em, REG_T5, 0x0F, REG_T9);
                ULONG brFall = em.Count;
                if (op2 == 0x84) EmitBNE(&em, REG_T9, 0);
                else             EmitBEQ(&em, REG_T9, 0);
                EmitChainOrExit32Ex(&em, Engine, CsBase, targEip, loopTop, StartEip, blockMmxState);
                em.Code[brFall] = EncBr(op2 == 0x84 ? 0x3D : 0x39, REG_T9, (LONG)(em.Count - brFall - 1));
                EmitChainOrExit32Ex(&em, Engine, CsBase, fallEip, loopTop, StartEip, blockMmxState);
                ended = TRUE; break;
            }
            break;
        }

        /* E2: LOOP rel8 (32-bit ECX) */
        if (op == 0xE2)
        {
            CHAR rel = 0;
            X86JitSasRead(&Engine->Sas, curAddr + 1, &rel, 1);
            ULONG fallEip = eip + 2;
            ULONG targEip = (ULONG)((LONG)fallEip + (LONG)rel);
            instrs++;
            EmitADDQ_I(&em, REG_A3, (UCHAR)instrs, REG_A3);
            EmitZAPNOT_I(&em, REG_S3, 0x0F, REG_T9);
            EmitSUBQ_I(&em, REG_T9, 1, REG_T9);
            EmitWriteReg32(&em, REG_S3, REG_T9);
            ULONG brFall = em.Count;
            EmitBEQ(&em, REG_S3, 0);
            EmitChainOrExit32Ex(&em, Engine, CsBase, targEip, loopTop, StartEip, blockMmxState);
            em.Code[brFall] = EncBr(0x39, REG_S3, (LONG)(em.Count - brFall - 1));
            EmitChainOrExit32Ex(&em, Engine, CsBase, fallEip, loopTop, StartEip, blockMmxState);
            ended = TRUE; break;
        }

        /* 74 JZ / 75 JNZ rel8 */
        if (op == 0x74 || op == 0x75)
        {
            CHAR rel = 0;
            X86JitSasRead(&Engine->Sas, curAddr + 1, &rel, 1);
            ULONG fallEip = eip + 2;
            ULONG targEip = (ULONG)((LONG)fallEip + (LONG)rel);
            instrs++;
            EmitADDQ_I(&em, REG_A3, (UCHAR)instrs, REG_A3);
            EmitZAPNOT_I(&em, REG_T5, 0x0F, REG_T9);
            ULONG brFall = em.Count;
            if (op == 0x74) EmitBNE(&em, REG_T9, 0);
            else            EmitBEQ(&em, REG_T9, 0);
            EmitChainOrExit32Ex(&em, Engine, CsBase, targEip, loopTop, StartEip, blockMmxState);
            em.Code[brFall] = EncBr(op == 0x74 ? 0x3D : 0x39, REG_T9, (LONG)(em.Count - brFall - 1));
            EmitChainOrExit32Ex(&em, Engine, CsBase, fallEip, loopTop, StartEip, blockMmxState);
            ended = TRUE; break;
        }

        /* EB JMP rel8 / E9 JMP rel32 */
        if (op == 0xEB || op == 0xE9)
        {
            ULONG targEip;
            if (op == 0xEB) { CHAR r8 = 0; X86JitSasRead(&Engine->Sas, curAddr + 1, &r8, 1); targEip = (ULONG)((LONG)(eip + 2) + (LONG)r8); }
            else            { LONG r32 = 0; X86JitSasRead(&Engine->Sas, curAddr + 1, &r32, 4); targEip = (ULONG)((LONG)(eip + 5) + r32); }
            instrs++;
            EmitADDQ_I(&em, REG_A3, (UCHAR)instrs, REG_A3);
            EmitChainOrExit32Ex(&em, Engine, CsBase, targEip, loopTop, StartEip, blockMmxState);
            ended = TRUE; break;
        }

        break;
    }

    if (instrs == 0 || em.Overflow)
        return NULL;

    if (!ended)
    {
        EmitADDQ_I(&em, REG_A3, (UCHAR)instrs, REG_A3);
        EmitChainOrExit32Ex(&em, Engine, CsBase, eip, loopTop, StartEip, blockMmxState);
    }

    AlphaMemoryBarrier();
    AlphaImb();

    ULONG codeBytes = (em.Count * 4 + 15) & ~15U;
    PVOID nativeFn = (PVOID)(t1->ArenaBase + t1->ArenaUsed);
    t1->ArenaUsed += codeBytes;

    ent->GuestLinearPc = linearPc;
    ent->ModeFlags     = (ULONG)Engine->Mode | (Engine->Sas.A20Enabled ? 0x100U : 0U);
    ent->NativeCode    = nativeFn;
    ent->GuestBytes    = (USHORT)(eip - StartEip);
    ent->GuestInstrs   = instrs;
    ent->Generation    = t1->Generation;
    ent->ExecCount     = 0;

    ULONG codeEnd = linearPc + (ent->GuestBytes ? (ent->GuestBytes - 1U) : 0U);
    ULONG pStart  = linearPc / X86JIT_SAS64_PAGE_SIZE;
    ULONG pEnd    = codeEnd / X86JIT_SAS64_PAGE_SIZE;
    for (ULONG p = pStart; p <= pEnd && p < X86JIT_SAS64_NUM_PAGES; p++)
    {
        USHORT lo = (p == pStart) ? (USHORT)(linearPc % X86JIT_SAS64_PAGE_SIZE) : 0;
        USHORT hi = (p == pEnd)   ? (USHORT)(codeEnd % X86JIT_SAS64_PAGE_SIZE)  : (X86JIT_SAS64_PAGE_SIZE - 1);
        if (!Engine->Sas.PageHasJit[p])
        {
            Engine->Sas.PageHasJit[p]  = 1;
            Engine->Sas.PageCodeMin[p] = lo;
            Engine->Sas.PageCodeMax[p] = hi;
        }
        else
        {
            if (lo < Engine->Sas.PageCodeMin[p]) Engine->Sas.PageCodeMin[p] = lo;
            if (hi > Engine->Sas.PageCodeMax[p]) Engine->Sas.PageCodeMax[p] = hi;
        }
    }

    t1->BlocksCompiled++;
    return ent;
}

/* Active engine pointer for process-wide Vectored Exception Handler (SMC PAGE_READONLY) */
static PX86JIT_ENGINE g_ActiveSmcEngine = NULL;

static LONG WINAPI VdmGuestFaultHandler(PEXCEPTION_POINTERS Ep)
{
    PX86JIT_ENGINE eng = g_ActiveSmcEngine;
    if (!eng || !Ep || !Ep->ExceptionRecord)
        return EXCEPTION_CONTINUE_SEARCH;

    if (Ep->ExceptionRecord->ExceptionCode != STATUS_ACCESS_VIOLATION ||
        Ep->ExceptionRecord->NumberParameters < 2 ||
        Ep->ExceptionRecord->ExceptionInformation[0] != 1) /* write fault only */
    {
        return EXCEPTION_CONTINUE_SEARCH;
    }

    ULONG_PTR faultAddr = Ep->ExceptionRecord->ExceptionInformation[1];
    ULONG_PTR base      = (ULONG_PTR)eng->Sas.GuestBase;
    if (faultAddr < base || faultAddr >= base + eng->Sas.GuestSize)
        return EXCEPTION_CONTINUE_SEARCH;

    ULONG physOff = (ULONG)(faultAddr - base);
    ULONG norm    = X86JitSasNormalizeAddr(&eng->Sas, physOff);
    ULONG p       = norm / X86JIT_SAS64_PAGE_SIZE;
    USHORT pOff   = (USHORT)(norm % X86JIT_SAS64_PAGE_SIZE);

    if (p < X86JIT_SAS64_NUM_PAGES && eng->Sas.PageProtected[p])
    {
        DWORD oldProt = 0;
        VirtualProtect(eng->Sas.GuestBase + p * X86JIT_SAS64_PAGE_SIZE,
                       X86JIT_SAS64_PAGE_SIZE, PAGE_READWRITE, &oldProt);
        eng->Sas.PageProtected[p] = 0;
        if (p < 8)
        {
            VirtualProtect(eng->Sas.GuestBase + X86JIT_SAS64_HMA_START + p * X86JIT_SAS64_PAGE_SIZE,
                           X86JIT_SAS64_PAGE_SIZE, PAGE_READWRITE, &oldProt);
        }

        if (eng->Sas.PageHasJit[p] &&
            pOff >= eng->Sas.PageCodeMin[p] &&
            pOff <= eng->Sas.PageCodeMax[p])
        {
            /* TRUE self-modifying code inside compiled byte range! */
            eng->Sas.TrueSmcCount[p]++;
            X86JitTier1InvalidateAll(eng);
        }
        else
        {
            /* Data write on same 8 KB page outside compiled code (false sharing) */
            eng->Sas.FalseShareCount[p]++;
        }
        return EXCEPTION_CONTINUE_EXECUTION;
    }

    return EXCEPTION_CONTINUE_SEARCH;
}

BOOL X86JitTier1Init(PX86JIT_ENGINE Engine)
{
    X86JIT_TIER1 *t1;
    if (!Engine) return FALSE;
    t1 = &Engine->Tier1;
    memset(t1, 0, sizeof(*t1));

    /* Per v3 spec: Tier 1 requires BWX ((amask(1) & 1) == 0); bail cleanly to Tier 0 if absent */
    if (!Engine->AlphaCaps.HasBwx)
        return FALSE;

    t1->ArenaSize = X86JIT_ARENA_SIZE;
    t1->ArenaBase = (PUCHAR)VirtualAlloc(NULL, t1->ArenaSize, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    if (!t1->ArenaBase)
        return FALSE;

    t1->HashTable = (X86JIT_HASH_ENTRY *)VirtualAlloc(NULL,
                                                      X86JIT_HASH_ENTRIES * sizeof(X86JIT_HASH_ENTRY),
                                                      MEM_RESERVE | MEM_COMMIT,
                                                      PAGE_READWRITE);
    if (!t1->HashTable)
    {
        VirtualFree(t1->ArenaBase, 0, MEM_RELEASE);
        t1->ArenaBase = NULL;
        return FALSE;
    }

    t1->Generation = 1;
    EmitSharedTrampolines(t1);

#if defined(_M_ALPHA64) || defined(__alpha__)
    /* Register Alpha64 SEH RUNTIME_FUNCTION covering EnterTrampoline prologue + 4 MB arena */
    t1->ArenaFuncEntry.BeginAddress     = (ULONG64)(ULONG_PTR)t1->ArenaBase;
    t1->ArenaFuncEntry.EndAddress       = (ULONG64)(ULONG_PTR)(t1->ArenaBase + t1->ArenaSize);
    t1->ArenaFuncEntry.ExceptionHandler = 0;
    t1->ArenaFuncEntry.HandlerData      = 0;
    t1->ArenaFuncEntry.PrologEndAddress = (ULONG64)(ULONG_PTR)(t1->ArenaBase + 36); /* lda sp,-64 + 8 stq */
    {
        typedef BOOLEAN (NTAPI *PFN_RTL_ADD_FT)(PRUNTIME_FUNCTION, ULONG, ULONG64);
        HMODULE hNtdll = GetModuleHandleA("ntdll.dll");
        PFN_RTL_ADD_FT pAddFt = hNtdll ? (PFN_RTL_ADD_FT)GetProcAddress(hNtdll, "RtlAddFunctionTable") : NULL;
        if (pAddFt)
            t1->FuncTableRegistered = pAddFt(&t1->ArenaFuncEntry, 1, 0);
    }
#endif

    g_ActiveSmcEngine = Engine;
    t1->VehHandle = AddVectoredExceptionHandler(1, VdmGuestFaultHandler);
    return TRUE;
}

VOID X86JitTier1Destroy(PX86JIT_ENGINE Engine)
{
    if (!Engine) return;
    if (Engine->Tier1.VehHandle)
    {
        RemoveVectoredExceptionHandler(Engine->Tier1.VehHandle);
        Engine->Tier1.VehHandle = NULL;
    }
    if (g_ActiveSmcEngine == Engine)
        g_ActiveSmcEngine = NULL;

#if defined(_M_ALPHA64) || defined(__alpha__)
    if (Engine->Tier1.FuncTableRegistered)
    {
        typedef BOOLEAN (NTAPI *PFN_RTL_DEL_FT)(PRUNTIME_FUNCTION);
        HMODULE hNtdll = GetModuleHandleA("ntdll.dll");
        PFN_RTL_DEL_FT pDelFt = hNtdll ? (PFN_RTL_DEL_FT)GetProcAddress(hNtdll, "RtlDeleteFunctionTable") : NULL;
        if (pDelFt)
            pDelFt(&Engine->Tier1.ArenaFuncEntry);
        Engine->Tier1.FuncTableRegistered = FALSE;
    }
#endif

    if (Engine->Tier1.VerifyDsSnap)
    {
        HeapFree(GetProcessHeap(), 0, Engine->Tier1.VerifyDsSnap);
        Engine->Tier1.VerifyDsSnap = NULL;
    }
    if (Engine->Tier1.VerifySsSnap)
    {
        HeapFree(GetProcessHeap(), 0, Engine->Tier1.VerifySsSnap);
        Engine->Tier1.VerifySsSnap = NULL;
    }
    if (Engine->Tier1.HashTable)
    {
        VirtualFree(Engine->Tier1.HashTable, 0, MEM_RELEASE);
        Engine->Tier1.HashTable = NULL;
    }
    if (Engine->Tier1.ArenaBase)
    {
        VirtualFree(Engine->Tier1.ArenaBase, 0, MEM_RELEASE);
        Engine->Tier1.ArenaBase = NULL;
    }
}

VOID X86JitTier1InvalidateAll(PX86JIT_ENGINE Engine)
{
    DWORD oldProt = 0;
    if (!Engine || !Engine->Tier1.HashTable) return;
    for (ULONG p = 0; p < X86JIT_SAS64_NUM_PAGES; p++)
    {
        if (Engine->Sas.PageProtected[p])
        {
            VirtualProtect(Engine->Sas.GuestBase + p * X86JIT_SAS64_PAGE_SIZE,
                           X86JIT_SAS64_PAGE_SIZE, PAGE_READWRITE, &oldProt);
            Engine->Sas.PageProtected[p] = 0;
            if (p < 8)
            {
                VirtualProtect(Engine->Sas.GuestBase + X86JIT_SAS64_HMA_START + p * X86JIT_SAS64_PAGE_SIZE,
                               X86JIT_SAS64_PAGE_SIZE, PAGE_READWRITE, &oldProt);
            }
        }
    }
    Engine->Tier1.Generation++;
    Engine->Tier1.ArenaUsed = Engine->Tier1.TrampolineBytes;
    memset(Engine->Tier1.HashTable, 0, X86JIT_HASH_ENTRIES * sizeof(X86JIT_HASH_ENTRY));
    memset(Engine->Sas.PageHasJit, 0, sizeof(Engine->Sas.PageHasJit));
    Engine->Tier1.SmcInvalidations++;
    AlphaMemoryBarrier();
    AlphaImb();
}

VOID X86JitTier1InvalidateRange(PX86JIT_ENGINE Engine, ULONG PhysAddr, ULONG Length)
{
    if (!Engine || !Engine->Tier1.HashTable || Length == 0) return;
    ULONG norm   = X86JitSasNormalizeAddr(&Engine->Sas, PhysAddr);
    ULONG endAdr = norm + Length - 1;
    ULONG pStart = norm / X86JIT_SAS64_PAGE_SIZE;
    ULONG pEnd   = endAdr / X86JIT_SAS64_PAGE_SIZE;
    BOOLEAN hit  = FALSE;
    for (ULONG p = pStart; p <= pEnd && p < X86JIT_SAS64_NUM_PAGES; p++)
    {
        if (!Engine->Sas.PageHasJit[p]) continue;
        USHORT wLo = (p == pStart) ? (USHORT)(norm % X86JIT_SAS64_PAGE_SIZE)   : 0;
        USHORT wHi = (p == pEnd)   ? (USHORT)(endAdr % X86JIT_SAS64_PAGE_SIZE) : (X86JIT_SAS64_PAGE_SIZE - 1);
        if (wHi < Engine->Sas.PageCodeMin[p] || wLo > Engine->Sas.PageCodeMax[p])
        {
            Engine->Sas.FalseShareCount[p]++;
            continue; /* Data write on same 8 KB page outside compiled code interval! */
        }
        Engine->Sas.TrueSmcCount[p]++;
        hit = TRUE;
        break;
    }
    if (hit)
        X86JitTier1InvalidateAll(Engine);
}

typedef ULONG64 (*X86JIT_ENTER_FN)(X86JIT_GDP *Gdp, PVOID BlockCode);

BOOLEAN X86JitTier1TryExec(PX86JIT_ENGINE Engine)
{
    X86JIT_TIER1 *t1 = &Engine->Tier1;
    PFAST486_STATE cpu = &Engine->Cpu;

    if (!Engine->JitEnabled || !t1->ArenaBase || !t1->HashTable)
        return FALSE;
    if ((Engine->Mode != X86JIT_MODE_REAL16 && Engine->Mode != X86JIT_MODE_PM32) || cpu->Flags.Tf)
        return FALSE;

    ULONG csBase = cpu->SegmentRegs[FAST486_REG_CS].Base;
    ULONG startIp = (Engine->Mode == X86JIT_MODE_PM32) ? cpu->InstPtr.Long : (ULONG)cpu->InstPtr.LowWord;
    ULONG linearPc = csBase + startIp;
    ULONG modeFlags = (ULONG)Engine->Mode | (Engine->Sas.A20Enabled ? 0x100U : 0U);
    ULONG hIdx = HashPc(linearPc);
    X86JIT_HASH_ENTRY *ent = &t1->HashTable[hIdx];

    if (ent->GuestLinearPc == linearPc &&
        ent->ModeFlags == modeFlags &&
        ent->Generation == t1->Generation)
    {
        if (ent->NativeCode == X86JIT_NATIVE_UNCOMPILABLE)
            return FALSE; /* O(1) negative cache hit */
    }
    else
    {
        if (!Engine->VerifyJit && ++t1->HotCount[hIdx] < X86JIT_PROMOTE_THRESHOLD)
            return FALSE;
        ent = (Engine->Mode == X86JIT_MODE_PM32)
              ? X86JitCompileBlock32(Engine, csBase, startIp)
              : X86JitCompileBlock16(Engine, csBase, (USHORT)startIp);
        if (!ent)
        {
            X86JIT_HASH_ENTRY *neg = &t1->HashTable[hIdx];
            neg->GuestLinearPc = linearPc;
            neg->ModeFlags     = modeFlags;
            neg->Generation    = t1->Generation;
            neg->NativeCode    = X86JIT_NATIVE_UNCOMPILABLE;
            return FALSE;
        }
    }

    /* If --verify-jit is enabled, snapshot Tier 0 CPU + DS/SS memory before running Tier 1 */
    FAST486_STATE shadowCpu;
    ULONG dsBase = cpu->SegmentRegs[FAST486_REG_DS].Base;
    ULONG ssBase = cpu->SegmentRegs[FAST486_REG_SS].Base;
    if (Engine->VerifyJit)
    {
        shadowCpu = *cpu;
        if (!t1->VerifyDsSnap) t1->VerifyDsSnap = (PUCHAR)HeapAlloc(GetProcessHeap(), 0, 65536);
        if (!t1->VerifySsSnap) t1->VerifySsSnap = (PUCHAR)HeapAlloc(GetProcessHeap(), 0, 65536);
        if (t1->VerifyDsSnap && dsBase + 65536 <= Engine->Sas.GuestSize)
            memcpy(t1->VerifyDsSnap, Engine->Sas.GuestBase + dsBase, 65536);
        if (t1->VerifySsSnap && ssBase != dsBase && ssBase + 65536 <= Engine->Sas.GuestSize)
            memcpy(t1->VerifySsSnap, Engine->Sas.GuestBase + ssBase, 65536);
    }

    /* Sync fast486 -> GDP */
    X86JIT_GDP *gdp = &t1->Gdp;
    gdp->GuestBase  = (ULONG64)(ULONG_PTR)Engine->Sas.GuestBase;
    gdp->DsHost     = gdp->GuestBase + cpu->SegmentRegs[FAST486_REG_DS].Base;
    gdp->SsHost     = gdp->GuestBase + cpu->SegmentRegs[FAST486_REG_SS].Base;
    gdp->EsHost     = gdp->GuestBase + cpu->SegmentRegs[FAST486_REG_ES].Base;
    gdp->CsHost     = gdp->GuestBase + csBase;
    gdp->Sregs[0]   = cpu->SegmentRegs[FAST486_REG_ES].Selector;
    gdp->Sregs[1]   = cpu->SegmentRegs[FAST486_REG_CS].Selector;
    gdp->Sregs[2]   = cpu->SegmentRegs[FAST486_REG_SS].Selector;
    gdp->Sregs[3]   = cpu->SegmentRegs[FAST486_REG_DS].Selector;
    gdp->Eax        = cpu->GeneralRegs[FAST486_REG_EAX].Long;
    gdp->Ecx        = cpu->GeneralRegs[FAST486_REG_ECX].Long;
    gdp->Edx        = cpu->GeneralRegs[FAST486_REG_EDX].Long;
    gdp->Ebx        = cpu->GeneralRegs[FAST486_REG_EBX].Long;
    gdp->Esp        = cpu->GeneralRegs[FAST486_REG_ESP].Long;
    gdp->Ebp        = cpu->GeneralRegs[FAST486_REG_EBP].Long;
    gdp->Esi        = cpu->GeneralRegs[FAST486_REG_ESI].Long;
    gdp->Edi        = cpu->GeneralRegs[FAST486_REG_EDI].Long;
    gdp->Flags      = cpu->Flags.Long;
    gdp->LazyOp     = X86JIT_FLAG_OP_NONE;
    gdp->LazyRes    = 0;
    gdp->LazyA      = 0;
    gdp->LazyB      = 0;
    gdp->SliceCount = Engine->VerifyJit ? 1ULL : 65536ULL;
    gdp->InstrsRan  = 0;
    gdp->CsBase     = csBase;
    gdp->ExitTramp  = (ULONG64)(ULONG_PTR)t1->ExitTrampoline;
    for (int m = 0; m < 8; m++)
        gdp->Mm[m] = cpu->FpuRegisters[m].Mantissa;
    gdp->MmxState   = 0;
    gdp->Mask7F     = 0x7F7F7F7F7F7F7F7FULL;
    gdp->Mask80     = 0x8080808080808080ULL;
    gdp->Mask7FFF   = 0x7FFF7FFF7FFF7FFFULL;
    gdp->Mask8000   = 0x8000800080008000ULL;
    gdp->Mask00FF   = 0x00FF00FF00FF00FFULL;

    /* Execute native EV6/EV67 machine code via shared EnterTrampoline! */
    ULONG64 ran = ((X86JIT_ENTER_FN)t1->EnterTrampoline)(gdp, ent->NativeCode);
    ULONG lastOpKind = (ULONG)((gdp->LazyOp >> 8) & 0x7F);
    X86JitMaterializeFlags(gdp);

    /* Sync GDP -> fast486 */
    cpu->GeneralRegs[FAST486_REG_EAX].Long = (ULONG)gdp->Eax;
    cpu->GeneralRegs[FAST486_REG_ECX].Long = (ULONG)gdp->Ecx;
    cpu->GeneralRegs[FAST486_REG_EDX].Long = (ULONG)gdp->Edx;
    cpu->GeneralRegs[FAST486_REG_EBX].Long = (ULONG)gdp->Ebx;
    cpu->GeneralRegs[FAST486_REG_ESP].Long = (ULONG)gdp->Esp;
    cpu->GeneralRegs[FAST486_REG_EBP].Long = (ULONG)gdp->Ebp;
    cpu->GeneralRegs[FAST486_REG_ESI].Long = (ULONG)gdp->Esi;
    cpu->GeneralRegs[FAST486_REG_EDI].Long = (ULONG)gdp->Edi;
    if (gdp->MmxState == 1)
    {
        for (int m = 0; m < 8; m++)
        {
            cpu->FpuRegisters[m].Mantissa = gdp->Mm[m];
            cpu->FpuRegisters[m].Exponent = 0xFFFF;
            cpu->FpuRegisters[m].Sign     = 0;
        }
        cpu->FpuStatus.Top = 0;
        cpu->FpuTag = 0x0000;
    }
    else if (gdp->MmxState == 2)
    {
        for (int m = 0; m < 8; m++)
            cpu->FpuRegisters[m].Mantissa = gdp->Mm[m];
        cpu->FpuTag = 0xFFFF;
    }
    if (Engine->Mode == X86JIT_MODE_PM32)
        cpu->InstPtr.Long = (ULONG)gdp->NextIp;
    else
        cpu->InstPtr.LowWord = (USHORT)gdp->NextIp;
    cpu->Flags.Long = (ULONG)gdp->Flags;

    ent->ExecCount++;
    t1->BlockExecs++;
    t1->JitInstrsExecuted += ran;
    Engine->StepsExecuted += ran;

    /* Lockstep verification against Tier 0 fast486 (with DS/SS memory rollback)! */
    if (Engine->VerifyJit)
    {
        FAST486_STATE jitResult = *cpu;
        /* Restore pre-block DS/SS RAM so Tier 0 executes on identical memory state */
        if (t1->VerifyDsSnap && dsBase + 65536 <= Engine->Sas.GuestSize)
        {
            X86JitUnprotectPages(Engine, dsBase, 65536);
            memcpy(Engine->Sas.GuestBase + dsBase, t1->VerifyDsSnap, 65536);
        }
        if (t1->VerifySsSnap && ssBase != dsBase && ssBase + 65536 <= Engine->Sas.GuestSize)
        {
            X86JitUnprotectPages(Engine, ssBase, 65536);
            memcpy(Engine->Sas.GuestBase + ssBase, t1->VerifySsSnap, 65536);
        }

        *cpu = shadowCpu;
        for (ULONG64 s = 0; s < ran; s++)
            Fast486StepInto(cpu);

        /* Mask undefined AF (0x10) after LOGIC/SHIFT ops and OF after multi-bit shifts */
        ULONG flagMask = 0x08D5U;
        if (lastOpKind == X86JIT_FLAG_OP_LOGIC ||
            lastOpKind == X86JIT_FLAG_OP_SHL ||
            lastOpKind == X86JIT_FLAG_OP_SHR ||
            lastOpKind == X86JIT_FLAG_OP_SAR)
            flagMask &= ~0x0010U;
        if (lastOpKind == X86JIT_FLAG_OP_SHL ||
            lastOpKind == X86JIT_FLAG_OP_SHR ||
            lastOpKind == X86JIT_FLAG_OP_SAR)
            flagMask &= ~0x0800U;
        BOOLEAN mismatch = FALSE;
        for (int r = 0; r < 8; r++)
            if (cpu->GeneralRegs[r].Long != jitResult.GeneralRegs[r].Long) mismatch = TRUE;
        if (gdp->MmxState != 0)
        {
            for (int m = 0; m < 8; m++)
                if (cpu->FpuRegisters[m].Mantissa != jitResult.FpuRegisters[m].Mantissa) mismatch = TRUE;
            if (cpu->FpuTag != jitResult.FpuTag) mismatch = TRUE;
        }
        if (cpu->InstPtr.LowWord != jitResult.InstPtr.LowWord) mismatch = TRUE;
        if ((cpu->Flags.Long & flagMask) != (jitResult.Flags.Long & flagMask)) mismatch = TRUE;

        t1->VerifyBlocksChecked++;
        if (mismatch)
        {
            t1->VerifyDivergences++;
            if (t1->VerifyDivergences <= 8)
            {
                DbgPrint("X86JIT[VERIFY DIVERGENCE #%llu] at %04X:%04X (ran=%llu):\n"
                         "  T0: AX=%04X CX=%04X DX=%04X BX=%04X IP=%04X FL=%04X\n"
                         "  T1: AX=%04X CX=%04X DX=%04X BX=%04X IP=%04X FL=%04X\n",
                         (unsigned long long)t1->VerifyDivergences,
                         shadowCpu.SegmentRegs[FAST486_REG_CS].Selector, startIp,
                         (unsigned long long)ran,
                         cpu->GeneralRegs[0].LowWord, cpu->GeneralRegs[1].LowWord,
                         cpu->GeneralRegs[2].LowWord, cpu->GeneralRegs[3].LowWord,
                         cpu->InstPtr.LowWord, (USHORT)(cpu->Flags.Long & flagMask),
                         jitResult.GeneralRegs[0].LowWord, jitResult.GeneralRegs[1].LowWord,
                         jitResult.GeneralRegs[2].LowWord, jitResult.GeneralRegs[3].LowWord,
                         jitResult.InstPtr.LowWord, (USHORT)(jitResult.Flags.Long & flagMask));
            }
        }
        *cpu = jitResult;
    }

    return TRUE;
}

/* Stage 2 Bring-Up Gate: Cross-CPU thread-migration imb verification */
BOOL X86JitTestCrossCpuImb(VOID)
{
    typedef ULONG64 (*FN_RET_CONST)(VOID);
    ULONG *buf = (ULONG *)VirtualAlloc(NULL, 8192, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    if (!buf) return FALSE;

    DWORD_PTR procMask = 0, sysMask = 0;
    GetProcessAffinityMask(GetCurrentProcess(), &procMask, &sysMask);

    /* Emit `lda v0, 0x1234(zero); ret zero, (ra)` on CPU 0 */
    SetThreadAffinityMask(GetCurrentThread(), 1);
    ALPHA_EMIT em = { buf, 0, 16, FALSE };
    EmitLDA(&em, REG_V0, 0x1234, REG_ZERO);
    EmitRET(&em, REG_ZERO, REG_RA);
    AlphaMemoryBarrier();
    AlphaImb();
    ULONG64 v1 = ((FN_RET_CONST)buf)();

    /* Overwrite with `lda v0, 0x5678(zero); ret` on CPU 0, migrate to CPU 1 (if available) */
    em.Count = 0;
    EmitLDA(&em, REG_V0, 0x5678, REG_ZERO);
    EmitRET(&em, REG_ZERO, REG_RA);
    AlphaMemoryBarrier();
    AlphaImb();
    if (procMask & 2)
        SetThreadAffinityMask(GetCurrentThread(), 2);
    ULONG64 v2 = ((FN_RET_CONST)buf)();

    SetThreadAffinityMask(GetCurrentThread(), procMask);
    VirtualFree(buf, 0, MEM_RELEASE);
    return (v1 == 0x1234 && v2 == 0x5678);
}

/* EV67 FIX (sqrtt/itoft/ftoit) & CIX (cttz/ctlz/ctpop) live hardware gate */
BOOL X86JitTestEv67FixCix(PX86JIT_ENGINE Engine)
{
    typedef ULONG64 (*FN_U64)(ULONG64);
    ULONG *buf;
    BOOL ok = TRUE;

    if (!Engine || !Engine->AlphaCaps.HasFix || !Engine->AlphaCaps.HasCix)
        return FALSE;

    buf = (ULONG *)VirtualAlloc(NULL, 8192, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    if (!buf) return FALSE;

    /* 1) FIX: sqrtt(a0 as IEEE double) -> v0 (using itoft a0, f0; sqrtt f0, f0; ftoit f0, v0; ret) */
    {
        ALPHA_EMIT em = { buf, 0, 16, FALSE };
        EmitITOFT(&em, REG_A0, 0);
        EmitSQRTT(&em, 0, 0);
        EmitFTOIT(&em, 0, REG_V0);
        EmitRET(&em, REG_ZERO, REG_RA);
        AlphaMemoryBarrier();
        AlphaImb();
        /* 2.0 in IEEE-754 double = 0x4000000000000000 -> sqrt(2.0) = 0x3FF6A09E667F3BCD */
        ULONG64 sq2 = ((FN_U64)buf)(0x4000000000000000ULL);
        if (sq2 != 0x3FF6A09E667F3BCDULL) ok = FALSE;
    }

    /* 2) CIX: cttz(0x00100000)==20, ctlz(0x00100000)==43, ctpop(0xA55A0FF0)==16 */
    {
        ALPHA_EMIT em = { buf, 0, 16, FALSE };
        EmitCTTZ(&em, REG_A0, REG_V0);
        EmitRET(&em, REG_ZERO, REG_RA);
        AlphaMemoryBarrier(); AlphaImb();
        if (((FN_U64)buf)(0x00100000ULL) != 20ULL) ok = FALSE;

        em.Count = 0;
        EmitCTLZ(&em, REG_A0, REG_V0);
        EmitRET(&em, REG_ZERO, REG_RA);
        AlphaMemoryBarrier(); AlphaImb();
        if (((FN_U64)buf)(0x00100000ULL) != 43ULL) ok = FALSE;

        em.Count = 0;
        EmitCTPOP(&em, REG_A0, REG_V0);
        EmitRET(&em, REG_ZERO, REG_RA);
        AlphaMemoryBarrier(); AlphaImb();
        if (((FN_U64)buf)(0xA55A0FF0ULL) != 16ULL) ok = FALSE;
    }

    /* 3) MVI (if present): minub8 & maxub8 (used by PADDUSB/PSUBUSB!) */
    if (Engine->AlphaCaps.HasMvi)
    {
        typedef ULONG64 (*FN_U64_2)(ULONG64, ULONG64);
        ALPHA_EMIT em = { buf, 0, 16, FALSE };
        EmitMINUB8(&em, REG_A0, REG_A1, REG_V0);
        EmitRET(&em, REG_ZERO, REG_RA);
        AlphaMemoryBarrier(); AlphaImb();
        if (((FN_U64_2)buf)(0xFF80401001020304ULL, 0x1090202005010402ULL) != 0x1080201001010302ULL) ok = FALSE;

        em.Count = 0;
        EmitMAXUB8(&em, REG_A0, REG_A1, REG_V0);
        EmitRET(&em, REG_ZERO, REG_RA);
        AlphaMemoryBarrier(); AlphaImb();
        if (((FN_U64_2)buf)(0xFF80401001020304ULL, 0x1090202005010402ULL) != 0xFF90402005020404ULL) ok = FALSE;
    }

    VirtualFree(buf, 0, MEM_RELEASE);
    return ok;
}
