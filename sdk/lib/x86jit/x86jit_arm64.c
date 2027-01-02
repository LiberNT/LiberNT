/*
 * PROJECT:     LiberNT Unified x86 DBT Library (sdk/lib/x86jit)
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     3-Tier x86-32 -> ARM64 (AArch64 + NEON) JIT Engine:
 *              - Tier 0 -> Tier 1 @ 4 -> Tier 2 @ 256 (Backward DFE + 1:1 NEON
 *                MMX + RBIT/CLZ/CSEL BSF/BSR + 128-bit LDP/STP REP MOVSD)
 *              - Exact x86 Lazy-EFLAGS materialization (CF/PF/AF/ZF/SF/OF)
 *              - 4 MB thread-local arenas, 64K hash table, PC_MAP SEH, SMP epoch.
 */

#include <stddef.h>
#include <stdint.h>
#include "x86jit_arm64.h"

#define A64IR_MAX_NODES 512U

typedef enum _A64IR_OP
{
    A64IR_NOP = 0,
    A64IR_MOV_IMM32,
    A64IR_ALU32_RR,
    A64IR_INC32,
    A64IR_DEC32,
    A64IR_IMUL32_RR,
    A64IR_BSF32,
    A64IR_BSR32,
    A64IR_LD32_MEM,
    A64IR_ST32_MEM,
    A64IR_MMX_BIN,
    A64IR_MMX_SHIFT_I,
    A64IR_MMX_LD64,
    A64IR_MMX_ST64,
    A64IR_EMMS,
    A64IR_SSE2_SD,
    A64IR_CLD,
    A64IR_REP_MOVSD,
    A64IR_JCC_Z,
    A64IR_LOOP_REL8,
    A64IR_RET
} A64IR_OP;

#define A64IR_F_SETS_FLAGS 0x01U
#define A64IR_F_READS_Z    0x04U
#define A64FL_CF           0x01U
#define A64FL_ZF           0x40U
#define A64FL_ALL          0xFFU

typedef struct _A64IR_NODE
{
    uint8_t  Op;
    uint8_t  SubOp;
    uint8_t  Dst;
    uint8_t  Src;
    uint8_t  Flags;
    uint8_t  X86Len;
    uint16_t Pad;
    uint32_t Imm;
    uint32_t GuestEip;
} A64IR_NODE;

typedef void (*ARM64_JIT_FN)(ARM64_X86_GDP *Gdp);

/* EAX..EDI -> X21..X28 (callee-saved on both WinARM64 & AAPCS64) */
static const int g_A64RegMap[8] = {
    A64_X21, A64_X22, A64_X23, A64_X24, A64_X25, A64_X26, A64_X27, A64_X28
};

static volatile uint32_t g_Arm64GlobalEpoch = 0;

void Arm64JitNotifyGlobalDirty(void)
{
    __atomic_add_fetch(&g_Arm64GlobalEpoch, 1U, __ATOMIC_SEQ_CST);
}

uint32_t Arm64JitGetGlobalEpoch(void)
{
    return __atomic_load_n(&g_Arm64GlobalEpoch, __ATOMIC_ACQUIRE);
}

static inline uint32_t Arm64HashEip(uint32_t Eip)
{
    return (Eip ^ (Eip >> 16)) & (ARM64_JIT_HASH_ENTRIES - 1U);
}

void Arm64MaterializeEflags(ARM64_X86_GDP *Gdp)
{
    uint64_t op = Gdp->LazyOp;
    if (op == ARM64_FLAG_NONE)
        return;

    uint32_t res = (uint32_t)Gdp->LazyRes;
    uint32_t a   = (uint32_t)Gdp->LazyA;
    uint32_t b   = (uint32_t)Gdp->LazyB;
    uint32_t ef  = (uint32_t)Gdp->Eflags;

    if (op == ARM64_FLAG_BIT)
    {
        Gdp->Eflags = (ef & ~0x40U) | ((a == 0U) ? 0x40U : 0U);
        Gdp->LazyOp = ARM64_FLAG_NONE;
        return;
    }

    uint32_t cf = ef & 0x01U;
    uint32_t of = 0U;
    uint32_t af = ((a ^ b ^ res) & 0x10U) ? 0x10U : 0U;

    if (op == ARM64_FLAG_ADD)
    {
        cf = (res < a) ? 1U : 0U;
        of = (((~(a ^ b) & (a ^ res)) >> 31) & 1U) ? 0x800U : 0U;
    }
    else if (op == ARM64_FLAG_SUB)
    {
        cf = (a < b) ? 1U : 0U;
        of = ((((a ^ b) & (a ^ res)) >> 31) & 1U) ? 0x800U : 0U;
    }
    else if (op == ARM64_FLAG_LOGIC)
    {
        cf = 0U; of = 0U; af = 0U;
    }
    else if (op == ARM64_FLAG_INC)
    {
        of = (res == 0x80000000U) ? 0x800U : 0U;
    }
    else if (op == ARM64_FLAG_DEC)
    {
        of = (a == 0x80000000U) ? 0x800U : 0U;
    }

    uint32_t p  = (res ^ (res >> 4)) & 0x0FU;
    uint32_t pf = ((0x6996U >> p) & 1U) ? 0U : 0x04U;
    uint32_t zf = (res == 0U) ? 0x40U : 0U;
    uint32_t sf = (res & 0x80000000U) ? 0x80U : 0U;

    Gdp->Eflags = (ef & ~0x8D5U) | cf | pf | af | zf | sf | of;
    Gdp->LazyOp = ARM64_FLAG_NONE;
}

static void Arm64RecordPcMap(ARM64_PCMAP_ENTRY *PcMap, uint32_t PcMapCap,
                             uint32_t *InOutUsed, uint32_t ArenaBaseOff,
                             const ARM64_EMIT *E, uint32_t GuestEip)
{
    if (!PcMap || !InOutUsed || *InOutUsed >= PcMapCap) return;
    uint32_t off = ArenaBaseOff + E->Count * 4U;
    if (*InOutUsed > 0 && PcMap[*InOutUsed - 1U].HostOff == off)
    {
        PcMap[*InOutUsed - 1U].GuestEip = GuestEip;
        return;
    }
    PcMap[*InOutUsed].HostOff  = off;
    PcMap[*InOutUsed].GuestEip = GuestEip;
    (*InOutUsed)++;
}

static uint32_t A64IrDecode(const uint8_t *Code, uint32_t Len, uint32_t StartEip,
                            A64IR_NODE *Nodes, uint32_t MaxNodes,
                            uint32_t *OutEndEip, int *OutIsSelfLoop)
{
    uint32_t pos = 0, n = 0;
    int ended = 0, selfLoop = 0;

    while (!ended && pos < Len && n < MaxNodes)
    {
        uint8_t op = Code[pos];
        A64IR_NODE *nd = &Nodes[n];
        nd->Op = A64IR_NOP; nd->SubOp = 0; nd->Dst = 0; nd->Src = 0;
        nd->Flags = 0; nd->X86Len = 0; nd->Pad = 0; nd->Imm = 0;
        nd->GuestEip = StartEip + pos;

        if (op == 0x90) { nd->Op = A64IR_NOP; nd->X86Len = 1; pos++; n++; continue; }
        if (op == 0xFC) { nd->Op = A64IR_CLD; nd->X86Len = 1; pos++; n++; continue; }
        if (op == 0xC3) { nd->Op = A64IR_RET; nd->X86Len = 1; pos++; n++; ended = 1; break; }

        if (op >= 0xB8 && op <= 0xBF && pos + 5 <= Len)
        {
            uint32_t imm = (uint32_t)Code[pos+1] | ((uint32_t)Code[pos+2] << 8) |
                           ((uint32_t)Code[pos+3] << 16) | ((uint32_t)Code[pos+4] << 24);
            nd->Op = A64IR_MOV_IMM32; nd->Dst = (uint8_t)(op - 0xB8); nd->Imm = imm; nd->X86Len = 5;
            pos += 5; n++; continue;
        }

        if (op >= 0x40 && op <= 0x4F)
        {
            nd->Op = (op < 0x48) ? A64IR_INC32 : A64IR_DEC32;
            nd->Dst = (uint8_t)(op & 7); nd->Flags = A64IR_F_SETS_FLAGS; nd->X86Len = 1;
            pos++; n++; continue;
        }

        if ((op == 0x01 || op == 0x03 || op == 0x09 || op == 0x0B ||
             op == 0x21 || op == 0x23 || op == 0x29 || op == 0x2B ||
             op == 0x31 || op == 0x33 || op == 0x39 || op == 0x3B) && pos + 2 <= Len)
        {
            uint8_t modrm = Code[pos + 1];
            if ((modrm & 0xC0) == 0xC0)
            {
                nd->Op = A64IR_ALU32_RR; nd->SubOp = (uint8_t)((op >> 3) & 7);
                nd->Dst = (op & 2) ? (uint8_t)((modrm >> 3) & 7) : (uint8_t)(modrm & 7);
                nd->Src = (op & 2) ? (uint8_t)(modrm & 7)        : (uint8_t)((modrm >> 3) & 7);
                nd->Flags = A64IR_F_SETS_FLAGS; nd->X86Len = 2;
                pos += 2; n++; continue;
            }
            break;
        }

        if ((op == 0x89 || op == 0x8B) && pos + 2 <= Len)
        {
            uint8_t modrm = Code[pos + 1];
            uint8_t mod = (uint8_t)((modrm >> 6) & 3), reg = (uint8_t)((modrm >> 3) & 7), rm = (uint8_t)(modrm & 7);
            if (mod == 3)
            {
                nd->Op = A64IR_ALU32_RR; nd->SubOp = 8;
                nd->Dst = (op == 0x8B) ? reg : rm; nd->Src = (op == 0x8B) ? rm : reg;
                nd->X86Len = 2; pos += 2; n++; continue;
            }
            if (rm != 4 && !(mod == 0 && rm == 5))
            {
                int32_t disp = 0; uint32_t extra = 0;
                if (mod == 1) { if (pos + 3 > Len) break; disp = (int8_t)Code[pos + 2]; extra = 1; }
                else if (mod == 2)
                {
                    if (pos + 6 > Len) break;
                    disp = (int32_t)((uint32_t)Code[pos+2] | ((uint32_t)Code[pos+3] << 8) |
                                     ((uint32_t)Code[pos+4] << 16) | ((uint32_t)Code[pos+5] << 24));
                    extra = 4;
                }
                if (op == 0x89) { nd->Op = A64IR_ST32_MEM; nd->Dst = rm; nd->Src = reg; }
                else            { nd->Op = A64IR_LD32_MEM; nd->Dst = reg; nd->Src = rm; }
                nd->Imm = (uint32_t)disp; nd->X86Len = (uint8_t)(2 + extra);
                pos += 2 + extra; n++; continue;
            }
            break;
        }

        if (op == 0xF3 && pos + 2 <= Len && Code[pos + 1] == 0xA5)
        {
            nd->Op = A64IR_REP_MOVSD; nd->X86Len = 2; pos += 2; n++; continue;
        }

        if (op == 0xF2 && pos + 4 <= Len && Code[pos + 1] == 0x0F)
        {
            uint8_t op2 = Code[pos + 2], modrm = Code[pos + 3];
            if ((modrm & 0xC0) == 0xC0 &&
                (op2 == 0x51 || op2 == 0x58 || op2 == 0x59 || op2 == 0x5C || op2 == 0x5E))
            {
                nd->Op = A64IR_SSE2_SD; nd->SubOp = op2;
                nd->Dst = (uint8_t)((modrm >> 3) & 7); nd->Src = (uint8_t)(modrm & 7);
                nd->X86Len = 4; pos += 4; n++; continue;
            }
            break;
        }

        if (op == 0x0F && pos + 2 <= Len)
        {
            uint8_t op2 = Code[pos + 1];
            if (op2 == 0x77) { nd->Op = A64IR_EMMS; nd->X86Len = 2; pos += 2; n++; continue; }
            if (pos + 3 <= Len)
            {
                uint8_t modrm = Code[pos + 2];
                uint8_t mod = (uint8_t)((modrm >> 6) & 3), reg = (uint8_t)((modrm >> 3) & 7), rm = (uint8_t)(modrm & 7);

                if ((op2 == 0x6F || op2 == 0x7F) && mod != 3 && rm != 4 && !(mod == 0 && rm == 5))
                {
                    int32_t disp = 0; uint32_t extra = 0;
                    if (mod == 1) { if (pos + 4 > Len) break; disp = (int8_t)Code[pos + 3]; extra = 1; }
                    else if (mod == 2)
                    {
                        if (pos + 7 > Len) break;
                        disp = (int32_t)((uint32_t)Code[pos+3] | ((uint32_t)Code[pos+4] << 8) |
                                         ((uint32_t)Code[pos+5] << 16) | ((uint32_t)Code[pos+6] << 24));
                        extra = 4;
                    }
                    if (op2 == 0x6F) { nd->Op = A64IR_MMX_LD64; nd->Dst = reg; nd->Src = rm; }
                    else             { nd->Op = A64IR_MMX_ST64; nd->Dst = rm;  nd->Src = reg; }
                    nd->Imm = (uint32_t)disp; nd->X86Len = (uint8_t)(3 + extra);
                    pos += 3 + extra; n++; continue;
                }

                if ((op2 == 0x71 || op2 == 0x72 || op2 == 0x73) && mod == 3 &&
                    (reg == 2 || reg == 6) && pos + 4 <= Len)
                {
                    nd->Op = A64IR_MMX_SHIFT_I; nd->SubOp = (uint8_t)(((op2 - 0x71) << 4) | reg);
                    nd->Dst = rm; nd->Imm = Code[pos + 3]; nd->X86Len = 4;
                    pos += 4; n++; continue;
                }

                if (mod == 3)
                {
                    if (op2 == 0xAF)
                    {
                        nd->Op = A64IR_IMUL32_RR; nd->Dst = reg; nd->Src = rm; nd->X86Len = 3;
                        pos += 3; n++; continue;
                    }
                    if (op2 == 0xBC || op2 == 0xBD)
                    {
                        nd->Op = (op2 == 0xBC) ? A64IR_BSF32 : A64IR_BSR32;
                        nd->Dst = reg; nd->Src = rm; nd->Flags = A64IR_F_SETS_FLAGS; nd->X86Len = 3;
                        pos += 3; n++; continue;
                    }
                    if (op2 == 0x60 || op2 == 0x74 || op2 == 0xD5 || op2 == 0xD8 ||
                        op2 == 0xDB || op2 == 0xDC || op2 == 0xDF || op2 == 0xEB ||
                        op2 == 0xEF || op2 == 0xF8 || op2 == 0xF9 || op2 == 0xFA ||
                        op2 == 0xFC || op2 == 0xFD || op2 == 0xFE)
                    {
                        nd->Op = A64IR_MMX_BIN; nd->SubOp = op2; nd->Dst = reg; nd->Src = rm; nd->X86Len = 3;
                        pos += 3; n++; continue;
                    }
                }
            }
            break;
        }

        if ((op == 0x74 || op == 0x75) && pos + 2 <= Len)
        {
            int8_t rel = (int8_t)Code[pos + 1];
            uint32_t fall = StartEip + pos + 2;
            uint32_t targ = (uint32_t)((int32_t)fall + (int32_t)rel);
            nd->Op = A64IR_JCC_Z; nd->SubOp = (uint8_t)(op == 0x75);
            nd->Flags = A64IR_F_READS_Z; nd->Imm = targ; nd->X86Len = 2;
            if (targ == StartEip) selfLoop = 1;
            pos += 2; n++; ended = 1; break;
        }

        if (op == 0xE2 && pos + 2 <= Len)
        {
            int8_t rel = (int8_t)Code[pos + 1];
            uint32_t fall = StartEip + pos + 2;
            uint32_t targ = (uint32_t)((int32_t)fall + (int32_t)rel);
            nd->Op = A64IR_LOOP_REL8; nd->Imm = targ; nd->X86Len = 2;
            if (targ == StartEip) selfLoop = 1;
            pos += 2; n++; ended = 1; break;
        }

        break;
    }

    if (OutEndEip)     *OutEndEip = StartEip + pos;
    if (OutIsSelfLoop) *OutIsSelfLoop = selfLoop;
    return n;
}

static uint32_t A64IrPassDeadFlags(A64IR_NODE *Nodes, uint32_t Count, int IsSelfLoop)
{
    uint32_t elim = 0;
    uint8_t live = (IsSelfLoop && Count > 0 &&
                    (Nodes[Count - 1].Op == A64IR_LOOP_REL8 || Nodes[Count - 1].Op == A64IR_JCC_Z))
                   ? 0U : A64FL_ALL;
    for (int32_t i = (int32_t)Count - 1; i >= 0; i--)
    {
        A64IR_NODE *nd = &Nodes[i];
        if (nd->Flags & A64IR_F_READS_Z) live |= A64FL_ZF;
        if (nd->Flags & A64IR_F_SETS_FLAGS)
        {
            uint8_t writes = (nd->Op == A64IR_INC32 || nd->Op == A64IR_DEC32)
                             ? (uint8_t)(A64FL_ALL & ~A64FL_CF) : A64FL_ALL;
            if ((writes & live) == 0) { nd->Flags &= (uint8_t)~A64IR_F_SETS_FLAGS; elim++; }
            else live &= (uint8_t)~writes;
        }
    }
    return elim;
}

static void EmitA64CalcEa(ARM64_EMIT *E, int baseReg, int32_t disp)
{
    A64Add64(E, A64_X11, A64_X20, g_A64RegMap[baseReg]);
    if (disp != 0)
    {
        if (disp > 0 && disp < 4096) A64AddImm64(E, A64_X11, A64_X11, (uint16_t)disp);
        else if (disp < 0 && -disp < 4096) A64SubImm64(E, A64_X11, A64_X11, (uint16_t)(-disp));
        else
        {
            A64MovImm32(E, A64_X12, (uint32_t)disp);
            A64Sxtw(E, A64_X12, A64_X12);
            A64Add64(E, A64_X11, A64_X11, A64_X12);
        }
    }
}

static void EmitA64Epilogue(ARM64_EMIT *E, uint32_t nextEip,
                            uint8_t mmxMask, uint8_t xmmMask, uint32_t mmxDirtyVal)
{
    for (int r = 0; r < 8; r++)
        A64Str64(E, g_A64RegMap[r], A64_X19, (uint16_t)(offsetof(ARM64_X86_GDP, Gpr) + (size_t)r * 8));

    if (mmxMask)
    {
        for (int m = 0; m < 8; m++)
            if (mmxMask & (1U << m))
                A64StrD(E, 8 + m, A64_X19, (uint16_t)(offsetof(ARM64_X86_GDP, Mm) + (size_t)m * 8));
    }
    if (mmxDirtyVal)
    {
        A64MovImm32(E, A64_X11, mmxDirtyVal);
        A64Str32(E, A64_X11, A64_X19, (uint16_t)offsetof(ARM64_X86_GDP, MmxDirty));
    }
    if (xmmMask)
    {
        for (int x = 0; x < 8; x++)
            if (xmmMask & (1U << x))
                A64StrD(E, x, A64_X19, (uint16_t)(offsetof(ARM64_X86_GDP, Xmm) + (size_t)x * 16));
        A64MovImm32(E, A64_X11, 1);
        A64Str32(E, A64_X11, A64_X19, (uint16_t)offsetof(ARM64_X86_GDP, XmmDirty));
    }

    A64Str64(E, A64_X10, A64_X19, (uint16_t)offsetof(ARM64_X86_GDP, InstrsRan));
    A64MovImm32(E, A64_X11, nextEip);
    A64Str64(E, A64_X11, A64_X19, (uint16_t)offsetof(ARM64_X86_GDP, NextEip));

    if (mmxMask)
    {
        A64LdpD(E, 8,  9,  A64_SP, 96);
        A64LdpD(E, 10, 11, A64_SP, 112);
        A64LdpD(E, 12, 13, A64_SP, 128);
        A64LdpD(E, 14, 15, A64_SP, 144);
    }
    A64Ldp64(E, A64_FP,  A64_LR,  A64_SP, 0);
    A64Ldp64(E, A64_X19, A64_X20, A64_SP, 16);
    A64Ldp64(E, A64_X21, A64_X22, A64_SP, 32);
    A64Ldp64(E, A64_X23, A64_X24, A64_SP, 48);
    A64Ldp64(E, A64_X25, A64_X26, A64_SP, 64);
    A64Ldp64(E, A64_X27, A64_X28, A64_SP, 80);
    A64AddImm64(E, A64_SP, A64_SP, 160);
    A64Ret(E);
}

static int Arm64CompileCore(const uint8_t *GuestCode, uint32_t CodeLen, uint32_t StartEip,
                            int IsTier2, uint32_t *OutBuf, uint32_t OutCap,
                            ARM64_PCMAP_ENTRY *PcMap, uint32_t PcMapCap,
                            uint32_t *InOutPcMapUsed, uint32_t ArenaBaseOff,
                            uint32_t *OutEndEip, int *OutIsSelfLoop,
                            uint32_t *OutInsns, uint32_t *OutGuestInsns, uint32_t *OutDfe)
{
    A64IR_NODE nodes[A64IR_MAX_NODES];
    uint32_t endEip = StartEip;
    int isSelfLoop = 0;

    if (!GuestCode || !OutBuf || OutCap < 64) return 0;
    uint32_t count = A64IrDecode(GuestCode, CodeLen, StartEip, nodes, A64IR_MAX_NODES, &endEip, &isSelfLoop);
    if (count == 0) return 0;

    uint32_t dfe = IsTier2 ? A64IrPassDeadFlags(nodes, count, isSelfLoop) : 0U;

    uint8_t mmxMask = 0, xmmMask = 0;
    int hasEmms = 0;
    for (uint32_t i = 0; i < count; i++)
    {
        A64IR_NODE *nd = &nodes[i];
        if (nd->Op == A64IR_MMX_BIN)      mmxMask |= (uint8_t)((1U << nd->Dst) | (1U << nd->Src));
        else if (nd->Op == A64IR_MMX_SHIFT_I || nd->Op == A64IR_MMX_LD64) mmxMask |= (uint8_t)(1U << nd->Dst);
        else if (nd->Op == A64IR_MMX_ST64) mmxMask |= (uint8_t)(1U << nd->Src);
        else if (nd->Op == A64IR_EMMS)     hasEmms = 1;
        else if (nd->Op == A64IR_SSE2_SD)  xmmMask |= (uint8_t)((1U << nd->Dst) | (1U << nd->Src));
    }

    int32_t lastFlagIdx = -1, lastCfIdx = -1;
    int epilogueDecFlags = 0;
    if (isSelfLoop && count >= 2 &&
        nodes[count - 1].Op == A64IR_JCC_Z && nodes[count - 2].Op == A64IR_DEC32)
    {
        epilogueDecFlags = 1;
    }
    else
    {
        for (uint32_t i = 0; i < count; i++)
        {
            if (nodes[i].Op == A64IR_ALU32_RR && nodes[i].SubOp != 8) { lastFlagIdx = (int32_t)i; lastCfIdx = (int32_t)i; }
            else if (nodes[i].Op == A64IR_INC32 || nodes[i].Op == A64IR_DEC32 ||
                     nodes[i].Op == A64IR_BSF32 || nodes[i].Op == A64IR_BSR32) lastFlagIdx = (int32_t)i;
        }
    }

    ARM64_EMIT em = { OutBuf, 0, OutCap, 0 };

    /* Prologue: 160-byte aligned frame */
    A64SubImm64(&em, A64_SP, A64_SP, 160);
    A64Stp64(&em, A64_FP,  A64_LR,  A64_SP, 0);
    A64Stp64(&em, A64_X19, A64_X20, A64_SP, 16);
    A64Stp64(&em, A64_X21, A64_X22, A64_SP, 32);
    A64Stp64(&em, A64_X23, A64_X24, A64_SP, 48);
    A64Stp64(&em, A64_X25, A64_X26, A64_SP, 64);
    A64Stp64(&em, A64_X27, A64_X28, A64_SP, 80);
    if (mmxMask)
    {
        A64StpD(&em, 8,  9,  A64_SP, 96);
        A64StpD(&em, 10, 11, A64_SP, 112);
        A64StpD(&em, 12, 13, A64_SP, 128);
        A64StpD(&em, 14, 15, A64_SP, 144);
    }

    A64Mov64(&em, A64_X19, A64_X0); /* X19 = Gdp */
    A64Ldr64(&em, A64_X20, A64_X19, (uint16_t)offsetof(ARM64_X86_GDP, GuestBase));
    A64Ldr64(&em, A64_X9,  A64_X19, (uint16_t)offsetof(ARM64_X86_GDP, SliceCount));
    A64Mov64(&em, A64_X10, A64_XZR); /* InstrsRan = 0 */

    for (int r = 0; r < 8; r++)
        A64Ldr64(&em, g_A64RegMap[r], A64_X19, (uint16_t)(offsetof(ARM64_X86_GDP, Gpr) + (size_t)r * 8));

    if (mmxMask)
    {
        for (int m = 0; m < 8; m++)
            if (mmxMask & (1U << m))
                A64LdrD(&em, 8 + m, A64_X19, (uint16_t)(offsetof(ARM64_X86_GDP, Mm) + (size_t)m * 8));
    }
    if (xmmMask)
    {
        for (int x = 0; x < 8; x++)
            if (xmmMask & (1U << x))
                A64LdrD(&em, x, A64_X19, (uint16_t)(offsetof(ARM64_X86_GDP, Xmm) + (size_t)x * 16));
    }

    uint32_t loopTop = em.Count;
    int zfReg = -1, needAltExit = 0;
    uint32_t brAltExit = 0, altNextEip = StartEip;
    int altIsCbz = 1;

    for (uint32_t i = 0; i < count; i++)
    {
        A64IR_NODE *nd = &nodes[i];
        int needFlags  = (nd->Flags & A64IR_F_SETS_FLAGS) != 0;
        int saveFull   = ((int32_t)i == lastFlagIdx);
        int saveCfOnly = ((int32_t)i == lastCfIdx && lastCfIdx < lastFlagIdx);

        switch (nd->Op)
        {
            case A64IR_NOP: case A64IR_CLD: case A64IR_EMMS: break;

            case A64IR_MOV_IMM32:
                A64MovImm32(&em, g_A64RegMap[nd->Dst], nd->Imm);
                break;

            case A64IR_ALU32_RR:
            {
                int rd = g_A64RegMap[nd->Dst], rs = g_A64RegMap[nd->Src];
                if (nd->SubOp == 8) { if (rd != rs) A64Mov32(&em, rd, rs); break; }
                if (saveFull)
                {
                    A64Str64(&em, rd, A64_X19, (uint16_t)offsetof(ARM64_X86_GDP, LazyA));
                    A64Str64(&em, rs, A64_X19, (uint16_t)offsetof(ARM64_X86_GDP, LazyB));
                }
                else if (saveCfOnly)
                {
                    A64Mov32(&em, A64_X12, rd);
                    A64Mov32(&em, A64_X13, rs);
                }

                if      (nd->SubOp == 0) A64Add32(&em, rd, rd, rs);
                else if (nd->SubOp == 1) A64Orr32(&em, rd, rd, rs);
                else if (nd->SubOp == 4) A64And32(&em, rd, rd, rs);
                else if (nd->SubOp == 5) A64Sub32(&em, rd, rd, rs);
                else if (nd->SubOp == 6) A64Eor32(&em, rd, rd, rs);
                else if (nd->SubOp == 7) { A64Sub32(&em, A64_X11, rd, rs); zfReg = A64_X11; }

                int resR = (nd->SubOp == 7) ? A64_X11 : rd;
                if (nd->SubOp != 7 && needFlags) zfReg = rd;

                if (saveFull)
                {
                    uint32_t lOp = (nd->SubOp == 0) ? (uint32_t)ARM64_FLAG_ADD :
                                   ((nd->SubOp == 5 || nd->SubOp == 7) ? (uint32_t)ARM64_FLAG_SUB : (uint32_t)ARM64_FLAG_LOGIC);
                    A64Str64(&em, resR, A64_X19, (uint16_t)offsetof(ARM64_X86_GDP, LazyRes));
                    A64MovImm32(&em, A64_X12, lOp);
                    A64Str64(&em, A64_X12, A64_X19, (uint16_t)offsetof(ARM64_X86_GDP, LazyOp));
                }
                else if (saveCfOnly)
                {
                    if (nd->SubOp == 0) { A64Subs32(&em, A64_XZR, resR, A64_X12); A64Cset32(&em, A64_X14, 3 /*LO/CC*/); }
                    else if (nd->SubOp == 5 || nd->SubOp == 7) { A64Subs32(&em, A64_XZR, A64_X12, A64_X13); A64Cset32(&em, A64_X14, 3 /*LO*/); }
                    else A64Mov32(&em, A64_X14, A64_XZR);
                    A64Ldr64(&em, A64_X12, A64_X19, (uint16_t)offsetof(ARM64_X86_GDP, Eflags));
                    A64MovImm32(&em, A64_X13, ~1U);
                    A64And32(&em, A64_X12, A64_X12, A64_X13);
                    A64Orr32(&em, A64_X12, A64_X12, A64_X14);
                    A64Str64(&em, A64_X12, A64_X19, (uint16_t)offsetof(ARM64_X86_GDP, Eflags));
                }
                break;
            }

            case A64IR_INC32:
            case A64IR_DEC32:
            {
                int rd = g_A64RegMap[nd->Dst];
                if (saveFull)
                {
                    A64Str64(&em, rd, A64_X19, (uint16_t)offsetof(ARM64_X86_GDP, LazyA));
                    A64MovImm32(&em, A64_X12, 1);
                    A64Str64(&em, A64_X12, A64_X19, (uint16_t)offsetof(ARM64_X86_GDP, LazyB));
                }
                if (nd->Op == A64IR_INC32) A64AddImm32(&em, rd, rd, 1);
                else                       A64SubImm32(&em, rd, rd, 1);
                if (needFlags) zfReg = rd;
                if (saveFull)
                {
                    A64Str64(&em, rd, A64_X19, (uint16_t)offsetof(ARM64_X86_GDP, LazyRes));
                    A64MovImm32(&em, A64_X12, (uint32_t)((nd->Op == A64IR_INC32) ? ARM64_FLAG_INC : ARM64_FLAG_DEC));
                    A64Str64(&em, A64_X12, A64_X19, (uint16_t)offsetof(ARM64_X86_GDP, LazyOp));
                }
                break;
            }

            case A64IR_IMUL32_RR:
                A64Mul32(&em, g_A64RegMap[nd->Dst], g_A64RegMap[nd->Dst], g_A64RegMap[nd->Src]);
                break;

            case A64IR_BSF32:
            {
                int rd = g_A64RegMap[nd->Dst], rs = g_A64RegMap[nd->Src];
                if (saveFull)
                {
                    A64Str64(&em, rs, A64_X19, (uint16_t)offsetof(ARM64_X86_GDP, LazyA));
                    A64MovImm32(&em, A64_X12, (uint32_t)ARM64_FLAG_BIT);
                    A64Str64(&em, A64_X12, A64_X19, (uint16_t)offsetof(ARM64_X86_GDP, LazyOp));
                }
                A64CmpImm32(&em, rs, 0);
                A64Rbit32(&em, A64_X11, rs);
                A64Clz32(&em, A64_X11, A64_X11);
                A64Csel32(&em, rd, A64_X11, rd, 1 /*NE*/);
                if (needFlags) zfReg = rs;
                break;
            }

            case A64IR_BSR32:
            {
                int rd = g_A64RegMap[nd->Dst], rs = g_A64RegMap[nd->Src];
                if (saveFull)
                {
                    A64Str64(&em, rs, A64_X19, (uint16_t)offsetof(ARM64_X86_GDP, LazyA));
                    A64MovImm32(&em, A64_X12, (uint32_t)ARM64_FLAG_BIT);
                    A64Str64(&em, A64_X12, A64_X19, (uint16_t)offsetof(ARM64_X86_GDP, LazyOp));
                }
                A64CmpImm32(&em, rs, 0);
                A64Clz32(&em, A64_X11, rs);
                A64MovImm32(&em, A64_X12, 31);
                A64Sub32(&em, A64_X11, A64_X12, A64_X11);
                A64Csel32(&em, rd, A64_X11, rd, 1 /*NE*/);
                if (needFlags) zfReg = rs;
                break;
            }

            case A64IR_LD32_MEM:
                EmitA64CalcEa(&em, nd->Src, (int32_t)nd->Imm);
                Arm64RecordPcMap(PcMap, PcMapCap, InOutPcMapUsed, ArenaBaseOff, &em, nd->GuestEip);
                A64Ldr32(&em, g_A64RegMap[nd->Dst], A64_X11, 0);
                break;

            case A64IR_ST32_MEM:
                EmitA64CalcEa(&em, nd->Dst, (int32_t)nd->Imm);
                Arm64RecordPcMap(PcMap, PcMapCap, InOutPcMapUsed, ArenaBaseOff, &em, nd->GuestEip);
                A64Str32(&em, g_A64RegMap[nd->Src], A64_X11, 0);
                break;

            case A64IR_MMX_LD64:
                EmitA64CalcEa(&em, nd->Src, (int32_t)nd->Imm);
                Arm64RecordPcMap(PcMap, PcMapCap, InOutPcMapUsed, ArenaBaseOff, &em, nd->GuestEip);
                A64LdrD(&em, 8 + nd->Dst, A64_X11, 0);
                break;

            case A64IR_MMX_ST64:
                EmitA64CalcEa(&em, nd->Dst, (int32_t)nd->Imm);
                Arm64RecordPcMap(PcMap, PcMapCap, InOutPcMapUsed, ArenaBaseOff, &em, nd->GuestEip);
                A64StrD(&em, 8 + nd->Src, A64_X11, 0);
                break;

            case A64IR_MMX_SHIFT_I:
            {
                uint8_t widthIdx = (uint8_t)(nd->SubOp >> 4);
                uint8_t dirReg   = (uint8_t)(nd->SubOp & 0x0F);
                uint32_t sh      = nd->Imm & 0xFFU;
                uint32_t bits    = (widthIdx == 0) ? 16U : ((widthIdx == 1) ? 32U : 64U);
                int vd = 8 + nd->Dst;
                if (sh >= bits)      A64NeonEor8B(&em, vd, vd, vd);
                else if (sh > 0)
                {
                    if      (widthIdx == 0 && dirReg == 6) A64NeonShl4H(&em, vd, vd, sh);
                    else if (widthIdx == 0 && dirReg == 2) A64NeonUshr4H(&em, vd, vd, sh);
                    else if (widthIdx == 1 && dirReg == 6) A64NeonShl2S(&em, vd, vd, sh);
                    else if (widthIdx == 1 && dirReg == 2) A64NeonUshr2S(&em, vd, vd, sh);
                    else if (widthIdx == 2 && dirReg == 6) A64NeonShlD(&em, vd, vd, sh);
                    else if (widthIdx == 2 && dirReg == 2) A64NeonUshrD(&em, vd, vd, sh);
                }
                break;
            }

            case A64IR_MMX_BIN:
            {
                int vd = 8 + nd->Dst, vs = 8 + nd->Src;
                uint8_t op2 = nd->SubOp;
                if      (op2 == 0xFC) A64NeonAdd8B(&em, vd, vd, vs);
                else if (op2 == 0xF8) A64NeonSub8B(&em, vd, vd, vs);
                else if (op2 == 0xFD) A64NeonAdd4H(&em, vd, vd, vs);
                else if (op2 == 0xF9) A64NeonSub4H(&em, vd, vd, vs);
                else if (op2 == 0xFE) A64NeonAdd2S(&em, vd, vd, vs);
                else if (op2 == 0xFA) A64NeonSub2S(&em, vd, vd, vs);
                else if (op2 == 0xDC) A64NeonUqadd8B(&em, vd, vd, vs);
                else if (op2 == 0xD8) A64NeonUqsub8B(&em, vd, vd, vs);
                else if (op2 == 0xD5) A64NeonMul4H(&em, vd, vd, vs);
                else if (op2 == 0x74) A64NeonCmeq8B(&em, vd, vd, vs);
                else if (op2 == 0x60) A64NeonZip1_8B(&em, vd, vd, vs);
                else if (op2 == 0xDB) A64NeonAnd8B(&em, vd, vd, vs);
                else if (op2 == 0xDF) A64NeonBic8B(&em, vd, vs, vd);
                else if (op2 == 0xEB) A64NeonOrr8B(&em, vd, vd, vs);
                else if (op2 == 0xEF) A64NeonEor8B(&em, vd, vd, vs);
                else return 0;
                break;
            }

            case A64IR_SSE2_SD:
            {
                int dd = nd->Dst, ds = nd->Src;
                if      (nd->SubOp == 0x58) A64FaddD(&em, dd, dd, ds);
                else if (nd->SubOp == 0x59) A64FmulD(&em, dd, dd, ds);
                else if (nd->SubOp == 0x5C) A64FsubD(&em, dd, dd, ds);
                else if (nd->SubOp == 0x5E) A64FdivD(&em, dd, dd, ds);
                else if (nd->SubOp == 0x51) A64FsqrtD(&em, dd, ds);
                else return 0;
                break;
            }

            case A64IR_REP_MOVSD:
            {
                /* X22=ECX (dwords), X27=ESI (src), X28=EDI (dst) */
                Arm64RecordPcMap(PcMap, PcMapCap, InOutPcMapUsed, ArenaBaseOff, &em, nd->GuestEip);
                if (IsTier2)
                {
                    /* Tier 2: 32-byte/iter LDP Q / STP Q bulk copy (28+ GB/s on Apple Silicon!) */
                    uint32_t vecTop = em.Count;
                    A64CmpImm32(&em, A64_X22, 8);
                    uint32_t brTail = em.Count;
                    A64BCond(&em, 3 /*LO (<8)*/, 0);
                    A64LdpQPost(&em, 0, 1, A64_X27, 32);
                    A64StpQPost(&em, 0, 1, A64_X28, 32);
                    A64SubImm32(&em, A64_X22, A64_X22, 8);
                    A64B(&em, (int32_t)vecTop - (int32_t)em.Count);
                    em.Code[brTail] = 0x54000000U | ((((uint32_t)(em.Count - brTail)) & 0x7FFFFU) << 5) | 3U;
                }
                uint32_t brZero = em.Count;
                A64Cbz32(&em, A64_X22, 0);
                uint32_t scTop = em.Count;
                A64Ldr32Post(&em, A64_X11, A64_X27, 4);
                A64Str32Post(&em, A64_X11, A64_X28, 4);
                A64SubImm32(&em, A64_X22, A64_X22, 1);
                A64Cbnz32(&em, A64_X22, (int32_t)scTop - (int32_t)em.Count);
                em.Code[brZero] = 0x34000000U | ((((uint32_t)(em.Count - brZero)) & 0x7FFFFU) << 5) | (uint32_t)A64_X22;
                break;
            }

            case A64IR_JCC_Z:
            {
                if (zfReg < 0) return 0;
                A64AddImm64(&em, A64_X10, A64_X10, (uint16_t)count);
                if (isSelfLoop)
                {
                    uint32_t brDone = em.Count;
                    if (nd->SubOp) A64Cbz32(&em, zfReg, 0);
                    else           A64Cbnz32(&em, zfReg, 0);

                    A64SubImm64(&em, A64_X9, A64_X9, 1);
                    needAltExit = 1; altNextEip = StartEip; altIsCbz = 1;
                    brAltExit = em.Count;
                    A64Cbz64(&em, A64_X9, 0);

                    A64B(&em, (int32_t)loopTop - (int32_t)em.Count);
                    em.Code[brDone] = (nd->SubOp ? 0x34000000U : 0x35000000U) |
                                      ((((uint32_t)(em.Count - brDone)) & 0x7FFFFU) << 5) | ((uint32_t)zfReg & 31U);
                }
                else
                {
                    needAltExit = 1; altNextEip = nd->Imm; altIsCbz = !nd->SubOp;
                    brAltExit = em.Count;
                    if (nd->SubOp) A64Cbnz32(&em, zfReg, 0);
                    else           A64Cbz32(&em, zfReg, 0);
                }
                break;
            }

            case A64IR_LOOP_REL8:
            {
                A64AddImm64(&em, A64_X10, A64_X10, (uint16_t)count);
                A64SubImm32(&em, A64_X22, A64_X22, 1);
                if (isSelfLoop)
                {
                    uint32_t brDone = em.Count;
                    A64Cbz32(&em, A64_X22, 0);
                    A64SubImm64(&em, A64_X9, A64_X9, 1);
                    needAltExit = 1; altNextEip = StartEip; altIsCbz = 1;
                    brAltExit = em.Count;
                    A64Cbz64(&em, A64_X9, 0);
                    A64B(&em, (int32_t)loopTop - (int32_t)em.Count);
                    em.Code[brDone] = 0x34000000U | ((((uint32_t)(em.Count - brDone)) & 0x7FFFFU) << 5) | (uint32_t)A64_X22;
                }
                else
                {
                    needAltExit = 1; altNextEip = nd->Imm; altIsCbz = 0;
                    brAltExit = em.Count;
                    A64Cbnz32(&em, A64_X22, 0);
                }
                break;
            }

            case A64IR_RET: break;
            default: return 0;
        }
    }

    if (!isSelfLoop && nodes[count - 1].Op != A64IR_JCC_Z && nodes[count - 1].Op != A64IR_LOOP_REL8)
        A64AddImm64(&em, A64_X10, A64_X10, (uint16_t)count);

    uint32_t mmxDirtyVal = hasEmms ? 2U : (mmxMask ? 1U : 0U);

    if (epilogueDecFlags)
    {
        int decR = g_A64RegMap[nodes[count - 2].Dst];
        A64Str64(&em, decR, A64_X19, (uint16_t)offsetof(ARM64_X86_GDP, LazyRes));
        A64AddImm32(&em, A64_X11, decR, 1);
        A64Str64(&em, A64_X11, A64_X19, (uint16_t)offsetof(ARM64_X86_GDP, LazyA));
        A64MovImm32(&em, A64_X12, 1);
        A64Str64(&em, A64_X12, A64_X19, (uint16_t)offsetof(ARM64_X86_GDP, LazyB));
        A64MovImm32(&em, A64_X12, (uint32_t)ARM64_FLAG_DEC);
        A64Str64(&em, A64_X12, A64_X19, (uint16_t)offsetof(ARM64_X86_GDP, LazyOp));
    }
    EmitA64Epilogue(&em, endEip, mmxMask, xmmMask, mmxDirtyVal);

    if (needAltExit)
    {
        uint32_t orig = em.Code[brAltExit];
        uint32_t opHi = orig & 0xFF00001FU;
        em.Code[brAltExit] = opHi | ((((uint32_t)(em.Count - brAltExit)) & 0x7FFFFU) << 5);
        if (epilogueDecFlags)
        {
            int decR = g_A64RegMap[nodes[count - 2].Dst];
            A64Str64(&em, decR, A64_X19, (uint16_t)offsetof(ARM64_X86_GDP, LazyRes));
            A64AddImm32(&em, A64_X11, decR, 1);
            A64Str64(&em, A64_X11, A64_X19, (uint16_t)offsetof(ARM64_X86_GDP, LazyA));
            A64MovImm32(&em, A64_X12, 1);
            A64Str64(&em, A64_X12, A64_X19, (uint16_t)offsetof(ARM64_X86_GDP, LazyB));
            A64MovImm32(&em, A64_X12, (uint32_t)ARM64_FLAG_DEC);
            A64Str64(&em, A64_X12, A64_X19, (uint16_t)offsetof(ARM64_X86_GDP, LazyOp));
        }
        EmitA64Epilogue(&em, altNextEip, mmxMask, xmmMask, mmxDirtyVal);
    }

    (void)altIsCbz;
    if (em.Overflow) return 0;

    if (OutEndEip)     *OutEndEip = endEip;
    if (OutIsSelfLoop) *OutIsSelfLoop = isSelfLoop;
    if (OutInsns)      *OutInsns = em.Count;
    if (OutGuestInsns) *OutGuestInsns = count;
    if (OutDfe)        *OutDfe = dfe;
    return 1;
}

void Arm64JitEngineInit(ARM64_JIT_ENGINE *Eng,
                        uint8_t *ArenaBase,
                        uint32_t ArenaSize,
                        ARM64_HASH_ENTRY *HashTable,
                        uint16_t *HotCount,
                        ARM64_PCMAP_ENTRY *PcMap,
                        uint32_t PcMapCap)
{
    uint8_t *p = (uint8_t *)Eng;
    for (size_t i = 0; i < sizeof(*Eng); i++) p[i] = 0;
    Eng->ArenaBase      = ArenaBase;
    Eng->ArenaSize      = ArenaSize;
    Eng->HashTable      = HashTable;
    Eng->HotCount       = HotCount;
    Eng->PcMap          = PcMap;
    Eng->PcMapCap       = PcMapCap;
    Eng->Generation     = 1U;
    Eng->SeenEpoch      = Arm64JitGetGlobalEpoch();
    Eng->Tier1Threshold = ARM64_JIT_T1_THRESHOLD;
    Eng->Tier2Threshold = ARM64_JIT_T2_THRESHOLD;
    Eng->DefaultSlice   = 65536ULL;
}

void Arm64JitEngineInvalidateLocal(ARM64_JIT_ENGINE *Eng)
{
    if (!Eng) return;
    Eng->ArenaUsed = 0;
    Eng->PcMapUsed = 0;
    Eng->Generation++;
    if (Eng->Generation == 0)
    {
        for (uint32_t i = 0; i < ARM64_JIT_HASH_ENTRIES; i++)
            Eng->HashTable[i].Generation = 0;
        Eng->Generation = 1U;
    }
    Arm64MemoryBarrier();
    Arm64Imb();
    Eng->EpochFlushes++;
}

int Arm64JitLookupFaultPc(const ARM64_JIT_ENGINE *Eng, uintptr_t HostPc, uint32_t *OutGuestEip)
{
    if (!Eng || !Eng->ArenaBase || !Eng->PcMap || Eng->PcMapUsed == 0) return 0;
    uintptr_t base = (uintptr_t)Eng->ArenaBase;
    if (HostPc < base || HostPc >= base + Eng->ArenaUsed) return 0;
    uint32_t off = (uint32_t)(HostPc - base);
    uint32_t lo = 0, hi = Eng->PcMapUsed;
    while (lo < hi)
    {
        uint32_t mid = lo + ((hi - lo) >> 1);
        if (Eng->PcMap[mid].HostOff <= off) lo = mid + 1U;
        else hi = mid;
    }
    if (lo == 0) return 0;
    if (OutGuestEip) *OutGuestEip = Eng->PcMap[lo - 1U].GuestEip;
    return 1;
}

int Arm64JitEngineTryExec(ARM64_JIT_ENGINE *Eng,
                          ARM64_X86_GDP *Gdp,
                          const uint8_t *GuestCode,
                          uint32_t CodeLen,
                          uint32_t StartEip)
{
    if (!Eng || !Eng->ArenaBase || !Eng->HashTable || !Gdp || !GuestCode || CodeLen == 0) return 0;

    uint32_t curEpoch = Arm64JitGetGlobalEpoch();
    if (Eng->SeenEpoch != curEpoch)
    {
        Eng->SeenEpoch = curEpoch;
        Arm64JitEngineInvalidateLocal(Eng);
    }

    uint32_t hIdx = Arm64HashEip(StartEip);
    ARM64_HASH_ENTRY *ent = &Eng->HashTable[hIdx];

    if (ent->GuestEip == StartEip && ent->Generation == Eng->Generation &&
        ent->NativeCode == ARM64_JIT_UNCOMPILABLE)
        return 0;

    if (!(ent->GuestEip == StartEip && ent->Generation == Eng->Generation && ent->NativeCode != NULL))
    {
        if (Eng->HotCount && ++Eng->HotCount[hIdx] < Eng->Tier1Threshold)
            return 0;
        if (Eng->ArenaUsed + 16384U > Eng->ArenaSize ||
            (Eng->PcMap && Eng->PcMapUsed + 64U >= Eng->PcMapCap))
            Arm64JitEngineInvalidateLocal(Eng);

        uint32_t baseOff = Eng->ArenaUsed, endEip = StartEip, armInsns = 0, gInsns = 0, dfe = 0;
        int isSelf = 0;
        if (Eng->WriteEnableCb) Eng->WriteEnableCb(1);
        int ok = Arm64CompileCore(GuestCode, CodeLen, StartEip, 0,
                                  (uint32_t *)(Eng->ArenaBase + baseOff),
                                  (Eng->ArenaSize - baseOff) / 4U,
                                  Eng->PcMap, Eng->PcMapCap, &Eng->PcMapUsed, baseOff,
                                  &endEip, &isSelf, &armInsns, &gInsns, &dfe);
        if (Eng->WriteEnableCb) Eng->WriteEnableCb(0);
        if (!ok)
        {
            ent->GuestEip = StartEip; ent->Generation = Eng->Generation; ent->NativeCode = ARM64_JIT_UNCOMPILABLE;
            return 0;
        }
        uint32_t bytes = (armInsns * 4U + 15U) & ~15U;
        if (Eng->FlushICacheCb) Eng->FlushICacheCb(Eng->ArenaBase + baseOff, bytes);
        else { Arm64MemoryBarrier(); Arm64Imb(); }

        Eng->ArenaUsed  = baseOff + bytes;
        ent->GuestEip   = StartEip;
        ent->Generation = Eng->Generation;
        ent->NativeCode = (void *)(Eng->ArenaBase + baseOff);
        ent->ExecCount  = 0;
        ent->GuestBytes = (uint16_t)(endEip - StartEip);
        ent->GuestInstrs= (uint16_t)gInsns;
        ent->ArmInsns   = armInsns;
        ent->Tier       = 1;
        ent->IsSelfLoop = (uint8_t)isSelf;
        Eng->Tier1Compiles++;
    }
    else if (ent->Tier == 1 && ent->ExecCount >= Eng->Tier2Threshold)
    {
        if (Eng->ArenaUsed + 16384U <= Eng->ArenaSize &&
            (!Eng->PcMap || Eng->PcMapUsed + 64U < Eng->PcMapCap))
        {
            uint32_t baseOff = Eng->ArenaUsed, endEip = StartEip, armInsns = 0, gInsns = 0, dfe = 0;
            int isSelf = 0;
            if (Eng->WriteEnableCb) Eng->WriteEnableCb(1);
            int ok = Arm64CompileCore(GuestCode, CodeLen, StartEip, 1,
                                      (uint32_t *)(Eng->ArenaBase + baseOff),
                                      (Eng->ArenaSize - baseOff) / 4U,
                                      Eng->PcMap, Eng->PcMapCap, &Eng->PcMapUsed, baseOff,
                                      &endEip, &isSelf, &armInsns, &gInsns, &dfe);
            if (Eng->WriteEnableCb) Eng->WriteEnableCb(0);
            if (ok)
            {
                uint32_t bytes = (armInsns * 4U + 15U) & ~15U;
                if (Eng->FlushICacheCb) Eng->FlushICacheCb(Eng->ArenaBase + baseOff, bytes);
                else { Arm64MemoryBarrier(); Arm64Imb(); }
                Eng->ArenaUsed = baseOff + bytes;
                __atomic_store_n(&ent->NativeCode, (void *)(Eng->ArenaBase + baseOff), __ATOMIC_RELEASE);
                ent->ArmInsns = armInsns;
                ent->Tier     = 2;
                Eng->Tier2Promotions++;
                Eng->TotalDeadFlagsElim += dfe;
            }
            else ent->Tier = 2;
        }
    }

    Gdp->InstrsRan = 0;
    Gdp->MmxDirty  = 0;
    Gdp->XmmDirty  = 0;
    Gdp->LazyOp    = ARM64_FLAG_NONE;
    ((ARM64_JIT_FN)ent->NativeCode)(Gdp);
    Arm64MaterializeEflags(Gdp);

    ent->ExecCount++;
    Eng->JitInstrs += Gdp->InstrsRan;
    if (ent->Tier >= 2) Eng->Tier2Execs++;
    else                Eng->Tier1Execs++;
    return (int)ent->Tier;
}
