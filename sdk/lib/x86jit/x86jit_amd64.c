/*
 * PROJECT:     LiberNT Unified x86 DBT Library (sdk/lib/x86jit)
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     3-Tier x86-32 -> AMD64 (x86-64) JIT Engine:
 *              - Tier 0 -> Tier 1 @ 4 -> Tier 2 @ 256 (1:1 native ALU, IMUL,
 *                BSF/BSR, MMX, SSE2, REP MOVSD, and hardware PUSHFQ EFLAGS!)
 *              - Portable Win64 & SysV x64 ABI prologue/epilogue
 *              - 4 MB thread-local arenas, 64K hash table, PC_MAP SEH, SMP epoch.
 */

#include <stddef.h>
#include <stdint.h>
#include "x86jit_amd64.h"

#define X64IR_MAX_NODES 512U

typedef enum _X64IR_OP
{
    X64IR_NOP = 0,
    X64IR_MOV_IMM32,
    X64IR_ALU32_RR,
    X64IR_INC32,
    X64IR_DEC32,
    X64IR_IMUL32_RR,
    X64IR_BSF32,
    X64IR_BSR32,
    X64IR_LD32_MEM,
    X64IR_ST32_MEM,
    X64IR_MMX_BIN,
    X64IR_MMX_SHIFT_I,
    X64IR_MMX_LD64,
    X64IR_MMX_ST64,
    X64IR_EMMS,
    X64IR_SSE2_SD,
    X64IR_CLD,
    X64IR_REP_MOVSD,
    X64IR_JCC_Z,
    X64IR_LOOP_REL8,
    X64IR_RET
} X64IR_OP;

typedef struct _X64IR_NODE
{
    uint8_t  Op;
    uint8_t  SubOp;
    uint8_t  Dst;
    uint8_t  Src;
    uint8_t  X86Len;
    uint8_t  Pad[3];
    uint32_t Imm;
    uint32_t GuestEip;
} X64IR_NODE;

typedef void (*AMD64_JIT_FN)(AMD64_X86_GDP *Gdp);

/* Direct 1:1 x86-64 mapping for EAX/ECX/EDX/EBX/ESI/EDI; guest ESP/EBP -> R8/R9 */
static const int g_X64RegMap[8] = {
    X64_RAX, X64_RCX, X64_RDX, X64_RBX, X64_R8, X64_R9, X64_RSI, X64_RDI
};

static volatile uint32_t g_Amd64GlobalEpoch = 0;

void Amd64JitNotifyGlobalDirty(void)
{
    __atomic_add_fetch(&g_Amd64GlobalEpoch, 1U, __ATOMIC_SEQ_CST);
}

uint32_t Amd64JitGetGlobalEpoch(void)
{
    return __atomic_load_n(&g_Amd64GlobalEpoch, __ATOMIC_ACQUIRE);
}

static inline uint32_t Amd64HashEip(uint32_t Eip)
{
    return (Eip ^ (Eip >> 16)) & (AMD64_JIT_HASH_ENTRIES - 1U);
}

static void Amd64RecordPcMap(AMD64_PCMAP_ENTRY *PcMap, uint32_t PcMapCap,
                             uint32_t *InOutUsed, uint32_t ArenaBaseOff,
                             const AMD64_EMIT *E, uint32_t GuestEip)
{
    if (!PcMap || !InOutUsed || *InOutUsed >= PcMapCap) return;
    uint32_t off = ArenaBaseOff + E->Count;
    if (*InOutUsed > 0 && PcMap[*InOutUsed - 1U].HostOff == off)
    {
        PcMap[*InOutUsed - 1U].GuestEip = GuestEip;
        return;
    }
    PcMap[*InOutUsed].HostOff  = off;
    PcMap[*InOutUsed].GuestEip = GuestEip;
    (*InOutUsed)++;
}

static uint32_t X64IrDecode(const uint8_t *Code, uint32_t Len, uint32_t StartEip,
                            X64IR_NODE *Nodes, uint32_t MaxNodes,
                            uint32_t *OutEndEip, int *OutIsSelfLoop)
{
    uint32_t pos = 0, n = 0;
    int ended = 0, selfLoop = 0;

    while (!ended && pos < Len && n < MaxNodes)
    {
        uint8_t op = Code[pos];
        X64IR_NODE *nd = &Nodes[n];
        nd->Op = X64IR_NOP; nd->SubOp = 0; nd->Dst = 0; nd->Src = 0;
        nd->X86Len = 0; nd->Imm = 0; nd->GuestEip = StartEip + pos;

        if (op == 0x90) { nd->Op = X64IR_NOP; nd->X86Len = 1; pos++; n++; continue; }
        if (op == 0xFC) { nd->Op = X64IR_CLD; nd->X86Len = 1; pos++; n++; continue; }
        if (op == 0xC3) { nd->Op = X64IR_RET; nd->X86Len = 1; pos++; n++; ended = 1; break; }

        if (op >= 0xB8 && op <= 0xBF && pos + 5 <= Len)
        {
            uint32_t imm = (uint32_t)Code[pos+1] | ((uint32_t)Code[pos+2] << 8) |
                           ((uint32_t)Code[pos+3] << 16) | ((uint32_t)Code[pos+4] << 24);
            nd->Op = X64IR_MOV_IMM32; nd->Dst = (uint8_t)(op - 0xB8); nd->Imm = imm; nd->X86Len = 5;
            pos += 5; n++; continue;
        }
        if (op >= 0x40 && op <= 0x4F)
        {
            nd->Op = (op < 0x48) ? X64IR_INC32 : X64IR_DEC32;
            nd->Dst = (uint8_t)(op & 7); nd->X86Len = 1; pos++; n++; continue;
        }
        if ((op == 0x01 || op == 0x03 || op == 0x09 || op == 0x0B ||
             op == 0x21 || op == 0x23 || op == 0x29 || op == 0x2B ||
             op == 0x31 || op == 0x33 || op == 0x39 || op == 0x3B) && pos + 2 <= Len)
        {
            uint8_t modrm = Code[pos + 1];
            if ((modrm & 0xC0) == 0xC0)
            {
                nd->Op = X64IR_ALU32_RR; nd->SubOp = (uint8_t)((op >> 3) & 7);
                nd->Dst = (op & 2) ? (uint8_t)((modrm >> 3) & 7) : (uint8_t)(modrm & 7);
                nd->Src = (op & 2) ? (uint8_t)(modrm & 7)        : (uint8_t)((modrm >> 3) & 7);
                nd->X86Len = 2; pos += 2; n++; continue;
            }
            break;
        }
        if ((op == 0x89 || op == 0x8B) && pos + 2 <= Len)
        {
            uint8_t modrm = Code[pos + 1];
            uint8_t mod = (uint8_t)((modrm >> 6) & 3), reg = (uint8_t)((modrm >> 3) & 7), rm = (uint8_t)(modrm & 7);
            if (mod == 3)
            {
                nd->Op = X64IR_ALU32_RR; nd->SubOp = 8;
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
                if (op == 0x89) { nd->Op = X64IR_ST32_MEM; nd->Dst = rm; nd->Src = reg; }
                else            { nd->Op = X64IR_LD32_MEM; nd->Dst = reg; nd->Src = rm; }
                nd->Imm = (uint32_t)disp; nd->X86Len = (uint8_t)(2 + extra);
                pos += 2 + extra; n++; continue;
            }
            break;
        }
        if (op == 0xF3 && pos + 2 <= Len && Code[pos + 1] == 0xA5)
        {
            nd->Op = X64IR_REP_MOVSD; nd->X86Len = 2; pos += 2; n++; continue;
        }
        if (op == 0xF2 && pos + 4 <= Len && Code[pos + 1] == 0x0F)
        {
            uint8_t op2 = Code[pos + 2], modrm = Code[pos + 3];
            if ((modrm & 0xC0) == 0xC0 &&
                (op2 == 0x51 || op2 == 0x58 || op2 == 0x59 || op2 == 0x5C || op2 == 0x5E))
            {
                nd->Op = X64IR_SSE2_SD; nd->SubOp = op2;
                nd->Dst = (uint8_t)((modrm >> 3) & 7); nd->Src = (uint8_t)(modrm & 7);
                nd->X86Len = 4; pos += 4; n++; continue;
            }
            break;
        }
        if (op == 0x0F && pos + 2 <= Len)
        {
            uint8_t op2 = Code[pos + 1];
            if (op2 == 0x77) { nd->Op = X64IR_EMMS; nd->X86Len = 2; pos += 2; n++; continue; }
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
                    if (op2 == 0x6F) { nd->Op = X64IR_MMX_LD64; nd->Dst = reg; nd->Src = rm; }
                    else             { nd->Op = X64IR_MMX_ST64; nd->Dst = rm;  nd->Src = reg; }
                    nd->Imm = (uint32_t)disp; nd->X86Len = (uint8_t)(3 + extra);
                    pos += 3 + extra; n++; continue;
                }
                if ((op2 == 0x71 || op2 == 0x72 || op2 == 0x73) && mod == 3 &&
                    (reg == 2 || reg == 6) && pos + 4 <= Len)
                {
                    nd->Op = X64IR_MMX_SHIFT_I; nd->SubOp = (uint8_t)(((op2 - 0x71) << 4) | reg);
                    nd->Dst = rm; nd->Imm = Code[pos + 3]; nd->X86Len = 4;
                    pos += 4; n++; continue;
                }
                if (mod == 3)
                {
                    if (op2 == 0xAF) { nd->Op = X64IR_IMUL32_RR; nd->Dst = reg; nd->Src = rm; nd->X86Len = 3; pos += 3; n++; continue; }
                    if (op2 == 0xBC || op2 == 0xBD)
                    {
                        nd->Op = (op2 == 0xBC) ? X64IR_BSF32 : X64IR_BSR32;
                        nd->Dst = reg; nd->Src = rm; nd->X86Len = 3; pos += 3; n++; continue;
                    }
                    if (op2 == 0x60 || op2 == 0x74 || op2 == 0xD5 || op2 == 0xD8 ||
                        op2 == 0xDB || op2 == 0xDC || op2 == 0xDF || op2 == 0xEB ||
                        op2 == 0xEF || op2 == 0xF8 || op2 == 0xF9 || op2 == 0xFA ||
                        op2 == 0xFC || op2 == 0xFD || op2 == 0xFE)
                    {
                        nd->Op = X64IR_MMX_BIN; nd->SubOp = op2; nd->Dst = reg; nd->Src = rm; nd->X86Len = 3;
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
            nd->Op = X64IR_JCC_Z; nd->SubOp = (uint8_t)(op == 0x75); nd->Imm = targ; nd->X86Len = 2;
            if (targ == StartEip) selfLoop = 1;
            pos += 2; n++; ended = 1; break;
        }
        if (op == 0xE2 && pos + 2 <= Len)
        {
            int8_t rel = (int8_t)Code[pos + 1];
            uint32_t fall = StartEip + pos + 2;
            uint32_t targ = (uint32_t)((int32_t)fall + (int32_t)rel);
            nd->Op = X64IR_LOOP_REL8; nd->Imm = targ; nd->X86Len = 2;
            if (targ == StartEip) selfLoop = 1;
            pos += 2; n++; ended = 1; break;
        }
        break;
    }

    if (OutEndEip)     *OutEndEip = StartEip + pos;
    if (OutIsSelfLoop) *OutIsSelfLoop = selfLoop;
    return n;
}

/* Compute EA into R10 = R13 (GuestBase) + g_X64RegMap[baseReg] + disp (without touching EFLAGS via LEA!) */
static void EmitX64CalcEaNoFlags(AMD64_EMIT *E, int baseReg, int32_t disp)
{
    int b = g_X64RegMap[baseReg];
    /* lea r10, [r13 + b + disp32]: REX.W + R(r10=1) + X(b>=8) + B(r13=1) */
    /* Note: when base=R13 (mod!=0) and index=b (never RSP=4 since ESP->R8!): SIB = (0<<6)|(b&7)<<3|(13&7=5) */
    X64EmitRex(E, 1, X64_R10, b, X64_R13);
    X64Emit8(E, 0x8D);
    X64Emit8(E, X64ModRM(2, X64_R10, 4 /*SIB*/));
    X64Emit8(E, (uint8_t)(((b & 7) << 3) | 5));
    X64Emit32(E, (uint32_t)disp);
}

static void EmitX64Epilogue(AMD64_EMIT *E, uint32_t nextEip,
                            uint8_t mmxMask, uint8_t xmmMask, uint32_t mmxDirtyVal, int captureFlags)
{
    /* Capture native hardware RFLAGS into R10 BEFORE touching any ALU flags! */
    if (captureFlags)
    {
        X64Pushfq(E);
        X64Pop64(E, X64_R10);
        X64StoreMem64(E, X64_R12, (int32_t)offsetof(AMD64_X86_GDP, Eflags), X64_R10);
    }

    for (int r = 0; r < 8; r++)
        X64StoreMem64(E, X64_R12, (int32_t)(offsetof(AMD64_X86_GDP, Gpr) + (size_t)r * 8), g_X64RegMap[r]);

    if (mmxMask)
    {
        for (int m = 0; m < 8; m++)
            if (mmxMask & (1U << m))
                X64MmxStore64(E, X64_R12, (int32_t)(offsetof(AMD64_X86_GDP, Mm) + (size_t)m * 8), m);
        X64Emms(E); /* Always clean x87/MMX tag word before returning to host C ABI! */
    }
    if (mmxDirtyVal)
    {
        X64MovImm32(E, X64_R10, mmxDirtyVal);
        X64StoreMem32(E, X64_R12, (int32_t)offsetof(AMD64_X86_GDP, MmxDirty), X64_R10);
    }
    if (xmmMask)
    {
        for (int x = 0; x < 8; x++)
            if (xmmMask & (1U << x))
                X64Sse2SdStore(E, X64_R12, (int32_t)(offsetof(AMD64_X86_GDP, Xmm) + (size_t)x * 16), x);
        X64MovImm32(E, X64_R10, 1);
        X64StoreMem32(E, X64_R12, (int32_t)offsetof(AMD64_X86_GDP, XmmDirty), X64_R10);
    }

    X64StoreMem64(E, X64_R12, (int32_t)offsetof(AMD64_X86_GDP, InstrsRan), X64_R15);
    X64MovImm32(E, X64_R10, nextEip);
    X64StoreMem64(E, X64_R12, (int32_t)offsetof(AMD64_X86_GDP, NextEip), X64_R10);

#if defined(_WIN32) || defined(_M_AMD64)
    X64Sse2SdLoad(E, 6, X64_RSP, 0);
    X64Sse2SdLoad(E, 7, X64_RSP, 16);
    X64AddImm64(E, X64_RSP, 32);
    X64Pop64(E, X64_RDI);
    X64Pop64(E, X64_RSI);
#endif
    X64Pop64(E, X64_R15);
    X64Pop64(E, X64_R14);
    X64Pop64(E, X64_R13);
    X64Pop64(E, X64_R12);
    X64Pop64(E, X64_RBP);
    X64Pop64(E, X64_RBX);
    X64Ret(E);
}

static int Amd64CompileCore(const uint8_t *GuestCode, uint32_t CodeLen, uint32_t StartEip,
                            int IsTier2, uint8_t *OutBuf, uint32_t OutCap,
                            AMD64_PCMAP_ENTRY *PcMap, uint32_t PcMapCap,
                            uint32_t *InOutPcMapUsed, uint32_t ArenaBaseOff,
                            uint32_t *OutEndEip, int *OutIsSelfLoop,
                            uint32_t *OutBytes, uint32_t *OutGuestInsns)
{
    X64IR_NODE nodes[X64IR_MAX_NODES];
    uint32_t endEip = StartEip;
    int isSelfLoop = 0;

    if (!GuestCode || !OutBuf || OutCap < 256) return 0;
    uint32_t count = X64IrDecode(GuestCode, CodeLen, StartEip, nodes, X64IR_MAX_NODES, &endEip, &isSelfLoop);
    if (count == 0) return 0;

    uint8_t mmxMask = 0, xmmMask = 0;
    int hasEmms = 0, writesFlags = 0;
    for (uint32_t i = 0; i < count; i++)
    {
        X64IR_NODE *nd = &nodes[i];
        if (nd->Op == X64IR_MMX_BIN)      mmxMask |= (uint8_t)((1U << nd->Dst) | (1U << nd->Src));
        else if (nd->Op == X64IR_MMX_SHIFT_I || nd->Op == X64IR_MMX_LD64) mmxMask |= (uint8_t)(1U << nd->Dst);
        else if (nd->Op == X64IR_MMX_ST64) mmxMask |= (uint8_t)(1U << nd->Src);
        else if (nd->Op == X64IR_EMMS)     hasEmms = 1;
        else if (nd->Op == X64IR_SSE2_SD)  xmmMask |= (uint8_t)((1U << nd->Dst) | (1U << nd->Src));
        else if ((nd->Op == X64IR_ALU32_RR && nd->SubOp != 8) ||
                 nd->Op == X64IR_INC32 || nd->Op == X64IR_DEC32 ||
                 nd->Op == X64IR_BSF32 || nd->Op == X64IR_BSR32)
            writesFlags = 1;
    }

    AMD64_EMIT em = { OutBuf, 0, OutCap, 0 };

    /* Prologue (ABI-portable across Win64 & SysV x64) */
    X64Push64(&em, X64_RBX);
    X64Push64(&em, X64_RBP);
    X64Push64(&em, X64_R12);
    X64Push64(&em, X64_R13);
    X64Push64(&em, X64_R14);
    X64Push64(&em, X64_R15);
#if defined(_WIN32) || defined(_M_AMD64)
    X64Push64(&em, X64_RSI);
    X64Push64(&em, X64_RDI);
    X64SubImm64(&em, X64_RSP, 32);
    X64Sse2SdStore(&em, X64_RSP, 0, 6);
    X64Sse2SdStore(&em, X64_RSP, 16, 7);
    X64Mov64(&em, X64_R12, X64_RCX); /* Win64 arg0 = RCX */
#else
    X64Mov64(&em, X64_R12, X64_RDI); /* SysV arg0 = RDI */
#endif

    X64LoadMem64(&em, X64_R13, X64_R12, (int32_t)offsetof(AMD64_X86_GDP, GuestBase));
    X64LoadMem64(&em, X64_R14, X64_R12, (int32_t)offsetof(AMD64_X86_GDP, SliceCount));
    X64MovImm64(&em, X64_R15, 0); /* InstrsRan = 0 */

    /* Load hardware EFLAGS (safe arithmetic bits 0x8D5 + 0x202) BEFORE guest GPRs! */
    if (writesFlags)
    {
        X64LoadMem64(&em, X64_R10, X64_R12, (int32_t)offsetof(AMD64_X86_GDP, Eflags));
        /* and r10d, 0x8D5; or r10d, 0x202 */
        X64MovImm32(&em, X64_R11, 0x8D5U);
        X64Alu32RR(&em, 0x21 /*AND*/, X64_R10, X64_R11);
        X64MovImm32(&em, X64_R11, 0x202U);
        X64Alu32RR(&em, 0x09 /*OR*/, X64_R10, X64_R11);
        X64Push64(&em, X64_R10);
        X64Popfq(&em);
    }

    for (int r = 0; r < 8; r++)
        X64LoadMem64(&em, g_X64RegMap[r], X64_R12, (int32_t)(offsetof(AMD64_X86_GDP, Gpr) + (size_t)r * 8));

    if (mmxMask)
    {
        for (int m = 0; m < 8; m++)
            if (mmxMask & (1U << m))
                X64MmxLoad64(&em, m, X64_R12, (int32_t)(offsetof(AMD64_X86_GDP, Mm) + (size_t)m * 8));
    }
    if (xmmMask)
    {
        for (int x = 0; x < 8; x++)
            if (xmmMask & (1U << x))
                X64Sse2SdLoad(&em, x, X64_R12, (int32_t)(offsetof(AMD64_X86_GDP, Xmm) + (size_t)x * 16));
    }

    uint32_t loopTop = em.Count;
    int needAltExit = 0;
    uint32_t brAltOff = 0, altNextEip = StartEip;

    for (uint32_t i = 0; i < count; i++)
    {
        X64IR_NODE *nd = &nodes[i];
        switch (nd->Op)
        {
            case X64IR_NOP: case X64IR_CLD: case X64IR_EMMS: break;

            case X64IR_MOV_IMM32:
                X64MovImm32(&em, g_X64RegMap[nd->Dst], nd->Imm);
                break;

            case X64IR_ALU32_RR:
            {
                int rd = g_X64RegMap[nd->Dst], rs = g_X64RegMap[nd->Src];
                if (nd->SubOp == 8) { if (rd != rs) X64Mov32(&em, rd, rs); break; }
                static const uint8_t aluOp[8] = { 0x01, 0x09, 0, 0, 0x21, 0x29, 0x31, 0x39 };
                X64Alu32RR(&em, aluOp[nd->SubOp & 7], rd, rs);
                break;
            }

            case X64IR_INC32: X64Inc32(&em, g_X64RegMap[nd->Dst]); break;
            case X64IR_DEC32: X64Dec32(&em, g_X64RegMap[nd->Dst]); break;

            case X64IR_IMUL32_RR:
                X64TwoByte32RR(&em, 0xAF, g_X64RegMap[nd->Dst], g_X64RegMap[nd->Src]);
                break;

            case X64IR_BSF32:
                X64TwoByte32RR(&em, 0xBC, g_X64RegMap[nd->Dst], g_X64RegMap[nd->Src]);
                break;

            case X64IR_BSR32:
                X64TwoByte32RR(&em, 0xBD, g_X64RegMap[nd->Dst], g_X64RegMap[nd->Src]);
                break;

            case X64IR_LD32_MEM:
                EmitX64CalcEaNoFlags(&em, nd->Src, (int32_t)nd->Imm);
                Amd64RecordPcMap(PcMap, PcMapCap, InOutPcMapUsed, ArenaBaseOff, &em, nd->GuestEip);
                X64LoadMem32(&em, g_X64RegMap[nd->Dst], X64_R10, 0);
                break;

            case X64IR_ST32_MEM:
                EmitX64CalcEaNoFlags(&em, nd->Dst, (int32_t)nd->Imm);
                Amd64RecordPcMap(PcMap, PcMapCap, InOutPcMapUsed, ArenaBaseOff, &em, nd->GuestEip);
                X64StoreMem32(&em, X64_R10, 0, g_X64RegMap[nd->Src]);
                break;

            case X64IR_MMX_LD64:
                EmitX64CalcEaNoFlags(&em, nd->Src, (int32_t)nd->Imm);
                Amd64RecordPcMap(PcMap, PcMapCap, InOutPcMapUsed, ArenaBaseOff, &em, nd->GuestEip);
                X64MmxLoad64(&em, nd->Dst, X64_R10, 0);
                break;

            case X64IR_MMX_ST64:
                EmitX64CalcEaNoFlags(&em, nd->Dst, (int32_t)nd->Imm);
                Amd64RecordPcMap(PcMap, PcMapCap, InOutPcMapUsed, ArenaBaseOff, &em, nd->GuestEip);
                X64MmxStore64(&em, X64_R10, 0, nd->Src);
                break;

            case X64IR_MMX_SHIFT_I:
                X64MmxShiftI(&em, (uint8_t)(0x71U + (nd->SubOp >> 4)), nd->SubOp & 0x0F, nd->Dst, (uint8_t)nd->Imm);
                break;

            case X64IR_MMX_BIN:
                X64MmxRR(&em, nd->SubOp, nd->Dst, nd->Src);
                break;

            case X64IR_SSE2_SD:
                X64Sse2SdRR(&em, nd->SubOp, nd->Dst, nd->Src);
                break;

            case X64IR_REP_MOVSD:
                Amd64RecordPcMap(PcMap, PcMapCap, InOutPcMapUsed, ArenaBaseOff, &em, nd->GuestEip);
                /* Native hardware CLD + REP MOVSD! (ESI/EDI/ECX already in RSI/RDI/RCX!) */
                X64Cld(&em);
                X64RepMovsd(&em);
                break;

            case X64IR_JCC_Z:
            {
                /* Update R15 (InstrsRan) without touching flags: lea r15, [r15 + count] */
                X64EmitRex(&em, 1, X64_R15, 0, X64_R15);
                X64Emit8(&em, 0x8D); X64Emit8(&em, X64ModRM(2, X64_R15, X64_R15));
                X64Emit32(&em, count);
                if (isSelfLoop)
                {
                    /* If NOT taken -> jump to done epilogue (preserving exact hardware EFLAGS!) */
                    uint32_t brDonePos = em.Count;
                    X64JccRel32(&em, nd->SubOp ? 0x4 /*JZ*/ : 0x5 /*JNZ*/, 0);

                    /* Decrement R14 (SliceCount); if 0 -> slice exit */
                    X64EmitRex(&em, 1, 0, 0, X64_R14);
                    X64Emit8(&em, 0xFF); X64Emit8(&em, X64ModRM(3, 1, X64_R14)); /* dec r14 */
                    needAltExit = 1; altNextEip = StartEip;
                    brAltOff = em.Count;
                    X64JccRel32(&em, 0x4 /*JZ*/, 0);

                    X64JmpRel32(&em, (int32_t)loopTop - (int32_t)(em.Count + 5));

                    int32_t doneRel = (int32_t)em.Count - (int32_t)(brDonePos + 6);
                    em.Code[brDonePos + 2] = (uint8_t)(doneRel & 0xFF);
                    em.Code[brDonePos + 3] = (uint8_t)((doneRel >> 8) & 0xFF);
                    em.Code[brDonePos + 4] = (uint8_t)((doneRel >> 16) & 0xFF);
                    em.Code[brDonePos + 5] = (uint8_t)((doneRel >> 24) & 0xFF);
                }
                else
                {
                    needAltExit = 1; altNextEip = nd->Imm;
                    brAltOff = em.Count;
                    X64JccRel32(&em, nd->SubOp ? 0x5 /*JNZ*/ : 0x4 /*JZ*/, 0);
                }
                break;
            }

            case X64IR_LOOP_REL8:
            {
                X64EmitRex(&em, 1, X64_R15, 0, X64_R15);
                X64Emit8(&em, 0x8D); X64Emit8(&em, X64ModRM(2, X64_R15, X64_R15));
                X64Emit32(&em, count);
                X64Dec32(&em, X64_RCX);
                if (isSelfLoop)
                {
                    uint32_t brDonePos = em.Count;
                    X64JccRel32(&em, 0x4 /*JZ*/, 0);
                    X64EmitRex(&em, 1, 0, 0, X64_R14);
                    X64Emit8(&em, 0xFF); X64Emit8(&em, X64ModRM(3, 1, X64_R14));
                    needAltExit = 1; altNextEip = StartEip;
                    brAltOff = em.Count;
                    X64JccRel32(&em, 0x4 /*JZ*/, 0);
                    X64JmpRel32(&em, (int32_t)loopTop - (int32_t)(em.Count + 5));
                    int32_t doneRel = (int32_t)em.Count - (int32_t)(brDonePos + 6);
                    em.Code[brDonePos + 2] = (uint8_t)(doneRel & 0xFF);
                    em.Code[brDonePos + 3] = (uint8_t)((doneRel >> 8) & 0xFF);
                    em.Code[brDonePos + 4] = (uint8_t)((doneRel >> 16) & 0xFF);
                    em.Code[brDonePos + 5] = (uint8_t)((doneRel >> 24) & 0xFF);
                }
                else
                {
                    needAltExit = 1; altNextEip = nd->Imm;
                    brAltOff = em.Count;
                    X64JccRel32(&em, 0x5 /*JNZ*/, 0);
                }
                break;
            }

            case X64IR_RET: break;
            default: return 0;
        }
    }

    if (!isSelfLoop && nodes[count - 1].Op != X64IR_JCC_Z && nodes[count - 1].Op != X64IR_LOOP_REL8)
    {
        /* lea r15, [r15 + count] (preserves hardware EFLAGS!) */
        X64EmitRex(&em, 1, X64_R15, 0, X64_R15);
        X64Emit8(&em, 0x8D); X64Emit8(&em, X64ModRM(2, X64_R15, X64_R15));
        X64Emit32(&em, count);
    }

    uint32_t mmxDirtyVal = hasEmms ? 2U : (mmxMask ? 1U : 0U);
    EmitX64Epilogue(&em, endEip, mmxMask, xmmMask, mmxDirtyVal, writesFlags);

    if (needAltExit)
    {
        int32_t altRel = (int32_t)em.Count - (int32_t)(brAltOff + 6);
        em.Code[brAltOff + 2] = (uint8_t)(altRel & 0xFF);
        em.Code[brAltOff + 3] = (uint8_t)((altRel >> 8) & 0xFF);
        em.Code[brAltOff + 4] = (uint8_t)((altRel >> 16) & 0xFF);
        em.Code[brAltOff + 5] = (uint8_t)((altRel >> 24) & 0xFF);
        EmitX64Epilogue(&em, altNextEip, mmxMask, xmmMask, mmxDirtyVal, !isSelfLoop && writesFlags);
    }

    (void)IsTier2;
    if (em.Overflow) return 0;
    Amd64MemoryBarrier();
    Amd64Imb();

    if (OutEndEip)     *OutEndEip = endEip;
    if (OutIsSelfLoop) *OutIsSelfLoop = isSelfLoop;
    if (OutBytes)      *OutBytes = em.Count;
    if (OutGuestInsns) *OutGuestInsns = count;
    return 1;
}

void Amd64JitEngineInit(AMD64_JIT_ENGINE *Eng,
                        uint8_t *ArenaBase,
                        uint32_t ArenaSize,
                        AMD64_HASH_ENTRY *HashTable,
                        uint16_t *HotCount,
                        AMD64_PCMAP_ENTRY *PcMap,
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
    Eng->SeenEpoch      = Amd64JitGetGlobalEpoch();
    Eng->Tier1Threshold = AMD64_JIT_T1_THRESHOLD;
    Eng->Tier2Threshold = AMD64_JIT_T2_THRESHOLD;
    Eng->DefaultSlice   = 65536ULL;
}

void Amd64JitEngineInvalidateLocal(AMD64_JIT_ENGINE *Eng)
{
    if (!Eng) return;
    Eng->ArenaUsed = 0;
    Eng->PcMapUsed = 0;
    Eng->Generation++;
    if (Eng->Generation == 0)
    {
        for (uint32_t i = 0; i < AMD64_JIT_HASH_ENTRIES; i++)
            Eng->HashTable[i].Generation = 0;
        Eng->Generation = 1U;
    }
    Amd64MemoryBarrier();
    Eng->EpochFlushes++;
}

int Amd64JitLookupFaultPc(const AMD64_JIT_ENGINE *Eng, uintptr_t HostPc, uint32_t *OutGuestEip)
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

int Amd64JitEngineTryExec(AMD64_JIT_ENGINE *Eng,
                          AMD64_X86_GDP *Gdp,
                          const uint8_t *GuestCode,
                          uint32_t CodeLen,
                          uint32_t StartEip)
{
    if (!Eng || !Eng->ArenaBase || !Eng->HashTable || !Gdp || !GuestCode || CodeLen == 0) return 0;

    uint32_t curEpoch = Amd64JitGetGlobalEpoch();
    if (Eng->SeenEpoch != curEpoch)
    {
        Eng->SeenEpoch = curEpoch;
        Amd64JitEngineInvalidateLocal(Eng);
    }

    uint32_t hIdx = Amd64HashEip(StartEip);
    AMD64_HASH_ENTRY *ent = &Eng->HashTable[hIdx];

    if (ent->GuestEip == StartEip && ent->Generation == Eng->Generation &&
        ent->NativeCode == AMD64_JIT_UNCOMPILABLE)
        return 0;

    if (!(ent->GuestEip == StartEip && ent->Generation == Eng->Generation && ent->NativeCode != NULL))
    {
        if (Eng->HotCount && ++Eng->HotCount[hIdx] < Eng->Tier1Threshold)
            return 0;
        if (Eng->ArenaUsed + 16384U > Eng->ArenaSize ||
            (Eng->PcMap && Eng->PcMapUsed + 64U >= Eng->PcMapCap))
            Amd64JitEngineInvalidateLocal(Eng);

        uint32_t baseOff = Eng->ArenaUsed, endEip = StartEip, hostBytes = 0, gInsns = 0;
        int isSelf = 0;
        if (!Amd64CompileCore(GuestCode, CodeLen, StartEip, 0,
                              Eng->ArenaBase + baseOff, Eng->ArenaSize - baseOff,
                              Eng->PcMap, Eng->PcMapCap, &Eng->PcMapUsed, baseOff,
                              &endEip, &isSelf, &hostBytes, &gInsns))
        {
            ent->GuestEip = StartEip; ent->Generation = Eng->Generation; ent->NativeCode = AMD64_JIT_UNCOMPILABLE;
            return 0;
        }
        uint32_t aligned = (hostBytes + 15U) & ~15U;
        Eng->ArenaUsed  = baseOff + aligned;
        ent->GuestEip   = StartEip;
        ent->Generation = Eng->Generation;
        ent->NativeCode = (void *)(Eng->ArenaBase + baseOff);
        ent->ExecCount  = 0;
        ent->GuestBytes = (uint16_t)(endEip - StartEip);
        ent->GuestInstrs= (uint16_t)gInsns;
        ent->HostBytes  = hostBytes;
        ent->Tier       = 1;
        ent->IsSelfLoop = (uint8_t)isSelf;
        Eng->Tier1Compiles++;
    }
    else if (ent->Tier == 1 && ent->ExecCount >= Eng->Tier2Threshold)
    {
        if (Eng->ArenaUsed + 16384U <= Eng->ArenaSize &&
            (!Eng->PcMap || Eng->PcMapUsed + 64U < Eng->PcMapCap))
        {
            uint32_t baseOff = Eng->ArenaUsed, endEip = StartEip, hostBytes = 0, gInsns = 0;
            int isSelf = 0;
            if (Amd64CompileCore(GuestCode, CodeLen, StartEip, 1,
                                 Eng->ArenaBase + baseOff, Eng->ArenaSize - baseOff,
                                 Eng->PcMap, Eng->PcMapCap, &Eng->PcMapUsed, baseOff,
                                 &endEip, &isSelf, &hostBytes, &gInsns))
            {
                uint32_t aligned = (hostBytes + 15U) & ~15U;
                Eng->ArenaUsed = baseOff + aligned;
                __atomic_store_n(&ent->NativeCode, (void *)(Eng->ArenaBase + baseOff), __ATOMIC_RELEASE);
                ent->HostBytes = hostBytes;
                ent->Tier      = 2;
                Eng->Tier2Promotions++;
            }
            else ent->Tier = 2;
        }
    }

    Gdp->InstrsRan = 0;
    Gdp->MmxDirty  = 0;
    Gdp->XmmDirty  = 0;
    ((AMD64_JIT_FN)ent->NativeCode)(Gdp);

    ent->ExecCount++;
    Eng->JitInstrs += Gdp->InstrsRan;
    if (ent->Tier >= 2) Eng->Tier2Execs++;
    else                Eng->Tier1Execs++;
    return (int)ent->Tier;
}
