/*
 * PROJECT:     LiberNT WoW64 x86-32 CPU backend for Alpha64
 * LICENSE:     LGPL-2.1-or-later
 * PURPOSE:     Portable x86-32 (i686 + x87 + SSE2) interpreter
 */

#include "x86_cpu.h"
#include <stddef.h>
#include <string.h>

/* Memory access helpers — flat 32-bit guest address space (low 2 GB) */
static inline uint8_t rd8(uint32_t addr)
{
    return *(volatile uint8_t *)(uintptr_t)addr;
}

static inline uint16_t rd16(uint32_t addr)
{
    uint16_t v;
    memcpy(&v, (const void *)(uintptr_t)addr, 2);
    return v;
}

static inline uint32_t rd32(uint32_t addr)
{
    uint32_t v;
    memcpy(&v, (const void *)(uintptr_t)addr, 4);
    return v;
}

static inline uint64_t rd64(uint32_t addr)
{
    uint64_t v;
    memcpy(&v, (const void *)(uintptr_t)addr, 8);
    return v;
}

static inline void wr8(uint32_t addr, uint8_t v)
{
    *(volatile uint8_t *)(uintptr_t)addr = v;
}

static inline void wr16(uint32_t addr, uint16_t v)
{
    memcpy((void *)(uintptr_t)addr, &v, 2);
}

static inline void wr32(uint32_t addr, uint32_t v)
{
    memcpy((void *)(uintptr_t)addr, &v, 4);
}

static inline void wr64(uint32_t addr, uint64_t v)
{
    memcpy((void *)(uintptr_t)addr, &v, 8);
}

static inline void rd128(uint32_t addr, X86_XMM *out)
{
    memcpy(out, (const void *)(uintptr_t)addr, 16);
}

static inline void wr128(uint32_t addr, const X86_XMM *in)
{
    memcpy((void *)(uintptr_t)addr, in, 16);
}

/* Instruction fetch helpers */
static inline uint8_t fetch8(X86_CPU *c)
{
    uint8_t v = rd8(c->eip);
    c->eip += 1;
    return v;
}

static inline uint16_t fetch16(X86_CPU *c)
{
    uint16_t v = rd16(c->eip);
    c->eip += 2;
    return v;
}

static inline uint32_t fetch32(X86_CPU *c)
{
    uint32_t v = rd32(c->eip);
    c->eip += 4;
    return v;
}

/* 8-bit register access (AL, CL, DL, BL, AH, CH, DH, BH) */
static inline uint8_t get_r8(const X86_CPU *c, int idx)
{
    if (idx < 4) return (uint8_t)(c->gpr[idx] & 0xFFu);
    return (uint8_t)((c->gpr[idx - 4] >> 8) & 0xFFu);
}

static inline void set_r8(X86_CPU *c, int idx, uint8_t v)
{
    if (idx < 4) c->gpr[idx] = (c->gpr[idx] & ~0xFFu) | v;
    else c->gpr[idx - 4] = (c->gpr[idx - 4] & ~0xFF00u) | ((uint32_t)v << 8);
}

static inline uint16_t get_r16(const X86_CPU *c, int idx)
{
    return (uint16_t)(c->gpr[idx] & 0xFFFFu);
}

static inline void set_r16(X86_CPU *c, int idx, uint16_t v)
{
    c->gpr[idx] = (c->gpr[idx] & ~0xFFFFu) | v;
}

static inline void push32(X86_CPU *c, uint32_t v)
{
    c->gpr[X86_REG_ESP] -= 4;
    wr32(c->gpr[X86_REG_ESP], v);
}

static inline uint32_t pop32(X86_CPU *c)
{
    uint32_t v = rd32(c->gpr[X86_REG_ESP]);
    c->gpr[X86_REG_ESP] += 4;
    return v;
}

static inline void push16(X86_CPU *c, uint16_t v)
{
    c->gpr[X86_REG_ESP] -= 2;
    wr16(c->gpr[X86_REG_ESP], v);
}

static inline uint16_t pop16(X86_CPU *c)
{
    uint16_t v = rd16(c->gpr[X86_REG_ESP]);
    c->gpr[X86_REG_ESP] += 2;
    return v;
}

/* Parity lookup table (1 = even parity of low 8 bits) */
static const uint8_t parity_tbl[256] = {
    1,0,0,1,0,1,1,0,0,1,1,0,1,0,0,1, 0,1,1,0,1,0,0,1,1,0,0,1,0,1,1,0,
    0,1,1,0,1,0,0,1,1,0,0,1,0,1,1,0, 1,0,0,1,0,1,1,0,0,1,1,0,1,0,0,1,
    0,1,1,0,1,0,0,1,1,0,0,1,0,1,1,0, 1,0,0,1,0,1,1,0,0,1,1,0,1,0,0,1,
    1,0,0,1,0,1,1,0,0,1,1,0,1,0,0,1, 0,1,1,0,1,0,0,1,1,0,0,1,0,1,1,0,
    0,1,1,0,1,0,0,1,1,0,0,1,0,1,1,0, 1,0,0,1,0,1,1,0,0,1,1,0,1,0,0,1,
    1,0,0,1,0,1,1,0,0,1,1,0,1,0,0,1, 0,1,1,0,1,0,0,1,1,0,0,1,0,1,1,0,
    1,0,0,1,0,1,1,0,0,1,1,0,1,0,0,1, 0,1,1,0,1,0,0,1,1,0,0,1,0,1,1,0,
    0,1,1,0,1,0,0,1,1,0,0,1,0,1,1,0, 1,0,0,1,0,1,1,0,0,1,1,0,1,0,0,1,
};

static inline void set_szp(X86_CPU *c, uint32_t res, int bits)
{
    uint32_t mask = (bits == 8) ? 0xFFu : (bits == 16) ? 0xFFFFu : 0xFFFFFFFFu;
    uint32_t sign = (bits == 8) ? 0x80u : (bits == 16) ? 0x8000u : 0x80000000u;
    uint32_t v = res & mask;
    uint32_t f = c->eflags & ~(X86_SF | X86_ZF | X86_PF);
    if (v == 0) f |= X86_ZF;
    if (v & sign) f |= X86_SF;
    if (parity_tbl[v & 0xFFu]) f |= X86_PF;
    c->eflags = f;
}

static inline int eval_cc(const X86_CPU *c, int cc)
{
    uint32_t f = c->eflags;
    int cf = (f & X86_CF) != 0;
    int pf = (f & X86_PF) != 0;
    int zf = (f & X86_ZF) != 0;
    int sf = (f & X86_SF) != 0;
    int of = (f & X86_OF) != 0;
    switch (cc & 0xF)
    {
        case 0x0: return of;
        case 0x1: return !of;
        case 0x2: return cf;
        case 0x3: return !cf;
        case 0x4: return zf;
        case 0x5: return !zf;
        case 0x6: return cf || zf;
        case 0x7: return !cf && !zf;
        case 0x8: return sf;
        case 0x9: return !sf;
        case 0xA: return pf;
        case 0xB: return !pf;
        case 0xC: return sf != of;
        case 0xD: return sf == of;
        case 0xE: return zf || (sf != of);
        case 0xF: return !zf && (sf == of);
    }
    return 0;
}

/* ALU operations with exact CF/OF/AF/SF/ZF/PF */
static uint32_t alu_op(X86_CPU *c, int op, uint32_t a, uint32_t b, int bits)
{
    uint32_t mask = (bits == 8) ? 0xFFu : (bits == 16) ? 0xFFFFu : 0xFFFFFFFFu;
    uint32_t sign = (bits == 8) ? 0x80u : (bits == 16) ? 0x8000u : 0x80000000u;
    uint32_t cf_in = (c->eflags & X86_CF) ? 1u : 0u;
    uint64_t r64;
    uint32_t r;
    uint32_t f = c->eflags & ~(X86_CF | X86_PF | X86_AF | X86_ZF | X86_SF | X86_OF);

    a &= mask;
    b &= mask;

    switch (op)
    {
        case 0: /* ADD */
            r64 = (uint64_t)a + (uint64_t)b;
            r = (uint32_t)r64 & mask;
            if (r64 > mask) f |= X86_CF;
            if (((a ^ r) & (b ^ r)) & sign) f |= X86_OF;
            if (((a ^ b ^ r) & 0x10u)) f |= X86_AF;
            break;
        case 1: /* OR */
            r = (a | b) & mask;
            break;
        case 2: /* ADC */
            r64 = (uint64_t)a + (uint64_t)b + cf_in;
            r = (uint32_t)r64 & mask;
            if (r64 > mask) f |= X86_CF;
            if (((a ^ r) & (b ^ r)) & sign) f |= X86_OF;
            if (((a ^ b ^ r) & 0x10u)) f |= X86_AF;
            break;
        case 3: /* SBB */
            r64 = (uint64_t)a - (uint64_t)b - cf_in;
            r = (uint32_t)r64 & mask;
            if ((uint64_t)a < (uint64_t)b + cf_in) f |= X86_CF;
            if (((a ^ b) & (a ^ r)) & sign) f |= X86_OF;
            if (((a ^ b ^ r) & 0x10u)) f |= X86_AF;
            break;
        case 4: /* AND */
            r = (a & b) & mask;
            break;
        case 5: /* SUB */
        case 7: /* CMP */
            r64 = (uint64_t)a - (uint64_t)b;
            r = (uint32_t)r64 & mask;
            if (a < b) f |= X86_CF;
            if (((a ^ b) & (a ^ r)) & sign) f |= X86_OF;
            if (((a ^ b ^ r) & 0x10u)) f |= X86_AF;
            break;
        case 6: /* XOR */
        default:
            r = (a ^ b) & mask;
            break;
    }

    if (r == 0) f |= X86_ZF;
    if (r & sign) f |= X86_SF;
    if (parity_tbl[r & 0xFFu]) f |= X86_PF;
    c->eflags = f;
    return r;
}

static uint32_t shift_op(X86_CPU *c, int op, uint32_t val, uint32_t cnt, int bits)
{
    uint32_t mask = (bits == 8) ? 0xFFu : (bits == 16) ? 0xFFFFu : 0xFFFFFFFFu;
    uint32_t sign = (bits == 8) ? 0x80u : (bits == 16) ? 0x8000u : 0x80000000u;
    uint32_t r = val & mask;
    uint32_t cf = (c->eflags & X86_CF) ? 1u : 0u;
    uint32_t of = (c->eflags & X86_OF) ? 1u : 0u;

    cnt &= 31u;
    if (cnt == 0) return r;

    switch (op)
    {
        case 0: /* ROL */
        {
            uint32_t s = cnt % (uint32_t)bits;
            if (s) r = ((r << s) | (r >> (bits - s))) & mask;
            cf = r & 1u;
            of = ((r & sign) != 0) ^ cf;
            c->eflags = (c->eflags & ~(X86_CF | X86_OF)) | (cf ? X86_CF : 0) | (of ? X86_OF : 0);
            return r;
        }
        case 1: /* ROR */
        {
            uint32_t s = cnt % (uint32_t)bits;
            if (s) r = ((r >> s) | (r << (bits - s))) & mask;
            cf = (r & sign) != 0;
            of = ((r & sign) != 0) ^ ((r & (sign >> 1)) != 0);
            c->eflags = (c->eflags & ~(X86_CF | X86_OF)) | (cf ? X86_CF : 0) | (of ? X86_OF : 0);
            return r;
        }
        case 2: /* RCL */
        {
            uint32_t s = cnt % (uint32_t)(bits + 1);
            for (uint32_t i = 0; i < s; i++)
            {
                uint32_t new_cf = (r & sign) != 0;
                r = ((r << 1) | cf) & mask;
                cf = new_cf;
            }
            of = ((r & sign) != 0) ^ cf;
            c->eflags = (c->eflags & ~(X86_CF | X86_OF)) | (cf ? X86_CF : 0) | (of ? X86_OF : 0);
            return r;
        }
        case 3: /* RCR */
        {
            uint32_t s = cnt % (uint32_t)(bits + 1);
            of = ((r & sign) != 0) ^ cf;
            for (uint32_t i = 0; i < s; i++)
            {
                uint32_t new_cf = r & 1u;
                r = (r >> 1) | (cf ? sign : 0u);
                cf = new_cf;
            }
            c->eflags = (c->eflags & ~(X86_CF | X86_OF)) | (cf ? X86_CF : 0) | (of ? X86_OF : 0);
            return r;
        }
        case 4: /* SHL / SAL */
        case 6:
            if (cnt < (uint32_t)bits)
            {
                cf = (r >> (bits - cnt)) & 1u;
                r = (r << cnt) & mask;
            }
            else if (cnt == (uint32_t)bits)
            {
                cf = r & 1u;
                r = 0;
            }
            else
            {
                cf = 0;
                r = 0;
            }
            of = ((r & sign) != 0) ^ cf;
            c->eflags = (c->eflags & ~(X86_CF | X86_OF)) | (cf ? X86_CF : 0) | (of ? X86_OF : 0);
            set_szp(c, r, bits);
            return r;
        case 5: /* SHR */
            of = (r & sign) != 0;
            if (cnt < (uint32_t)bits)
            {
                cf = (r >> (cnt - 1)) & 1u;
                r = r >> cnt;
            }
            else if (cnt == (uint32_t)bits)
            {
                cf = (r & sign) != 0;
                r = 0;
            }
            else
            {
                cf = 0;
                r = 0;
            }
            c->eflags = (c->eflags & ~(X86_CF | X86_OF)) | (cf ? X86_CF : 0) | (of ? X86_OF : 0);
            set_szp(c, r, bits);
            return r;
        case 7: /* SAR */
        {
            int32_t sr = (bits == 8) ? (int8_t)r : (bits == 16) ? (int16_t)r : (int32_t)r;
            if (cnt < (uint32_t)bits)
            {
                cf = ((uint32_t)sr >> (cnt - 1)) & 1u;
                r = (uint32_t)(sr >> cnt) & mask;
            }
            else
            {
                cf = (sr < 0) ? 1u : 0u;
                r = (sr < 0) ? mask : 0u;
            }
            c->eflags = (c->eflags & ~(X86_CF | X86_OF)) | (cf ? X86_CF : 0);
            set_szp(c, r, bits);
            return r;
        }
    }
    return r;
}

/* ModR/M + SIB decoder */
typedef struct _MODRM
{
    uint8_t  mod;
    uint8_t  reg;
    uint8_t  rm;
    uint32_t ea;
} MODRM;

static void decode_modrm(X86_CPU *c, uint32_t seg_base, int addr16, MODRM *m)
{
    uint8_t b = fetch8(c);
    m->mod = (b >> 6) & 3u;
    m->reg = (b >> 3) & 7u;
    m->rm  = b & 7u;
    m->ea  = 0;

    if (m->mod == 3)
        return;

    if (!addr16)
    {
        uint32_t ea = 0;
        if (m->rm == 4)
        {
            uint8_t sib = fetch8(c);
            uint8_t scale = (sib >> 6) & 3u;
            uint8_t index = (sib >> 3) & 7u;
            uint8_t base  = sib & 7u;
            if (base == 5 && m->mod == 0)
                ea = fetch32(c);
            else
                ea = c->gpr[base];
            if (index != 4)
                ea += c->gpr[index] << scale;
        }
        else if (m->rm == 5 && m->mod == 0)
        {
            ea = fetch32(c);
        }
        else
        {
            ea = c->gpr[m->rm];
        }

        if (m->mod == 1)
            ea += (uint32_t)(int32_t)(int8_t)fetch8(c);
        else if (m->mod == 2)
            ea += fetch32(c);

        m->ea = seg_base + ea;
    }
    else
    {
        uint16_t ea = 0;
        switch (m->rm)
        {
            case 0: ea = (uint16_t)(c->gpr[X86_REG_EBX] + c->gpr[X86_REG_ESI]); break;
            case 1: ea = (uint16_t)(c->gpr[X86_REG_EBX] + c->gpr[X86_REG_EDI]); break;
            case 2: ea = (uint16_t)(c->gpr[X86_REG_EBP] + c->gpr[X86_REG_ESI]); break;
            case 3: ea = (uint16_t)(c->gpr[X86_REG_EBP] + c->gpr[X86_REG_EDI]); break;
            case 4: ea = (uint16_t)c->gpr[X86_REG_ESI]; break;
            case 5: ea = (uint16_t)c->gpr[X86_REG_EDI]; break;
            case 6: ea = (m->mod == 0) ? fetch16(c) : (uint16_t)c->gpr[X86_REG_EBP]; break;
            case 7: ea = (uint16_t)c->gpr[X86_REG_EBX]; break;
        }
        if (m->mod == 1) ea = (uint16_t)(ea + (int16_t)(int8_t)fetch8(c));
        else if (m->mod == 2) ea = (uint16_t)(ea + fetch16(c));
        m->ea = seg_base + (uint32_t)ea;
    }
}

static inline uint32_t get_rm(const X86_CPU *c, const MODRM *m, int bits)
{
    if (m->mod == 3)
    {
        if (bits == 8) return get_r8(c, m->rm);
        if (bits == 16) return get_r16(c, m->rm);
        return c->gpr[m->rm];
    }
    if (bits == 8) return rd8(m->ea);
    if (bits == 16) return rd16(m->ea);
    return rd32(m->ea);
}

static inline void set_rm(X86_CPU *c, const MODRM *m, uint32_t v, int bits)
{
    if (m->mod == 3)
    {
        if (bits == 8) set_r8(c, m->rm, (uint8_t)v);
        else if (bits == 16) set_r16(c, m->rm, (uint16_t)v);
        else c->gpr[m->rm] = v;
        return;
    }
    if (bits == 8) wr8(m->ea, (uint8_t)v);
    else if (bits == 16) wr16(m->ea, (uint16_t)v);
    else wr32(m->ea, v);
}

static inline uint32_t get_reg(const X86_CPU *c, int reg, int bits)
{
    if (bits == 8) return get_r8(c, reg);
    if (bits == 16) return get_r16(c, reg);
    return c->gpr[reg];
}

static inline void set_reg(X86_CPU *c, int reg, uint32_t v, int bits)
{
    if (bits == 8) set_r8(c, reg, (uint8_t)v);
    else if (bits == 16) set_r16(c, reg, (uint16_t)v);
    else c->gpr[reg] = v;
}

/* Simple IEEE-754 helpers (no libm dependency) */
static double x86_sqrt_f64(double x)
{
    if (x <= 0.0) return (x == 0.0) ? x : (0.0 / 0.0);
    if (!(x == x)) return x;
    double g = x;
    uint64_t u;
    memcpy(&u, &x, 8);
    u = (u >> 1) + (0x3FF0000000000000ULL >> 1);
    memcpy(&g, &u, 8);
    for (int i = 0; i < 6; i++) g = 0.5 * (g + x / g);
    return g;
}

static double x86_fabs(double x)
{
    uint64_t u;
    memcpy(&u, &x, 8);
    u &= 0x7FFFFFFFFFFFFFFFULL;
    memcpy(&x, &u, 8);
    return x;
}

static double x86_trunc(double x)
{
    uint64_t u;
    memcpy(&u, &x, 8);
    int exp = (int)((u >> 52) & 0x7FF) - 1023;
    if (exp >= 52) return x;
    if (exp < 0) { u &= 0x8000000000000000ULL; memcpy(&x, &u, 8); return x; }
    uint64_t mask = (1ULL << (52 - exp)) - 1ULL;
    u &= ~mask;
    memcpy(&x, &u, 8);
    return x;
}

static double x86_rint(double x, uint16_t rc)
{
    double t = x86_trunc(x);
    double frac = x - t;
    if (frac == 0.0) return t;
    switch (rc & 3u)
    {
        case 0: /* nearest even */
            if (frac > 0.5) return t + 1.0;
            if (frac < -0.5) return t - 1.0;
            if (frac == 0.5) return (((int64_t)t & 1) ? t + 1.0 : t);
            if (frac == -0.5) return (((int64_t)t & 1) ? t - 1.0 : t);
            return t;
        case 1: /* floor */
            return (frac < 0.0) ? t - 1.0 : t;
        case 2: /* ceil */
            return (frac > 0.0) ? t + 1.0 : t;
        case 3: /* trunc */
        default:
            return t;
    }
}

/* 80-bit extended <-> IEEE double conversion */
static double f80_to_f64(const uint8_t b[10])
{
    uint64_t mant;
    uint16_t se;
    memcpy(&mant, b, 8);
    memcpy(&se, b + 8, 2);
    uint64_t sign = (uint64_t)(se >> 15) << 63;
    int exp = (se & 0x7FFF) - 16383;
    if ((se & 0x7FFF) == 0)
    {
        uint64_t u = sign;
        double d;
        memcpy(&d, &u, 8);
        return d;
    }
    if ((se & 0x7FFF) == 0x7FFF)
    {
        uint64_t u = sign | 0x7FF0000000000000ULL | ((mant & 0x7FFFFFFFFFFFFFFFULL) ? 0x0008000000000000ULL : 0ULL);
        double d;
        memcpy(&d, &u, 8);
        return d;
    }
    int d_exp = exp + 1023;
    if (d_exp <= 0)
    {
        uint64_t u = sign;
        double d;
        memcpy(&d, &u, 8);
        return d;
    }
    if (d_exp >= 0x7FF)
    {
        uint64_t u = sign | 0x7FF0000000000000ULL;
        double d;
        memcpy(&d, &u, 8);
        return d;
    }
    uint64_t u = sign | ((uint64_t)d_exp << 52) | ((mant >> 11) & 0x000FFFFFFFFFFFFFULL);
    double d;
    memcpy(&d, &u, 8);
    return d;
}

static void f64_to_f80(double d, uint8_t b[10])
{
    uint64_t u;
    memcpy(&u, &d, 8);
    uint16_t sign = (uint16_t)((u >> 48) & 0x8000u);
    int d_exp = (int)((u >> 52) & 0x7FF);
    uint64_t frac = u & 0x000FFFFFFFFFFFFFULL;
    uint64_t mant = 0;
    uint16_t se = sign;

    if (d_exp == 0)
    {
        se = sign;
        mant = 0;
    }
    else if (d_exp == 0x7FF)
    {
        se = sign | 0x7FFFu;
        mant = 0x8000000000000000ULL | (frac << 11);
    }
    else
    {
        se = sign | (uint16_t)(d_exp - 1023 + 16383);
        mant = 0x8000000000000000ULL | (frac << 11);
    }
    memcpy(b, &mant, 8);
    memcpy(b + 8, &se, 2);
}

/* x87 FPU stack helpers */
static inline double *fpu_st(X86_CPU *c, int i)
{
    return &c->st[(c->fpu_top + i) & 7];
}

static inline void fpu_push(X86_CPU *c, double v)
{
    c->fpu_top = (c->fpu_top - 1) & 7;
    c->st[c->fpu_top] = v;
    c->fpu_tw &= ~(3u << (c->fpu_top * 2));
}

static inline double fpu_pop(X86_CPU *c)
{
    double v = c->st[c->fpu_top];
    c->fpu_tw |= (3u << (c->fpu_top * 2));
    c->fpu_top = (c->fpu_top + 1) & 7;
    return v;
}

static inline void fpu_compare(X86_CPU *c, double a, double b)
{
    c->fpu_sw &= ~0x4500u;
    if (!(a == a) || !(b == b)) c->fpu_sw |= 0x4500u;
    else if (a < b) c->fpu_sw |= 0x0100u;
    else if (a == b) c->fpu_sw |= 0x4000u;
}

static inline void fpu_compare_eflags(X86_CPU *c, double a, double b)
{
    c->eflags &= ~(X86_ZF | X86_PF | X86_CF | X86_OF | X86_SF | X86_AF);
    if (!(a == a) || !(b == b)) c->eflags |= (X86_ZF | X86_PF | X86_CF);
    else if (a < b) c->eflags |= X86_CF;
    else if (a == b) c->eflags |= X86_ZF;
}

static int exec_x87(X86_CPU *c, uint8_t op, uint32_t seg_base, int addr16)
{
    MODRM m;
    decode_modrm(c, seg_base, addr16, &m);
    uint16_t rc = (c->fpu_cw >> 10) & 3u;

    switch (op)
    {
        case 0xD8:
        {
            double val;
            if (m.mod == 3) val = *fpu_st(c, m.rm);
            else { float f; uint32_t u = rd32(m.ea); memcpy(&f, &u, 4); val = (double)f; }
            double *st0 = fpu_st(c, 0);
            switch (m.reg)
            {
                case 0: *st0 = *st0 + val; break;
                case 1: *st0 = *st0 * val; break;
                case 2: fpu_compare(c, *st0, val); break;
                case 3: fpu_compare(c, *st0, val); fpu_pop(c); break;
                case 4: *st0 = *st0 - val; break;
                case 5: *st0 = val - *st0; break;
                case 6: *st0 = *st0 / val; break;
                case 7: *st0 = val / *st0; break;
            }
            return 1;
        }
        case 0xD9:
            if (m.mod != 3)
            {
                switch (m.reg)
                {
                    case 0: { float f; uint32_t u = rd32(m.ea); memcpy(&f, &u, 4); fpu_push(c, (double)f); break; }
                    case 2: { float f = (float)*fpu_st(c, 0); uint32_t u; memcpy(&u, &f, 4); wr32(m.ea, u); break; }
                    case 3: { float f = (float)fpu_pop(c); uint32_t u; memcpy(&u, &f, 4); wr32(m.ea, u); break; }
                    case 5: c->fpu_cw = rd16(m.ea); break;
                    case 7: wr16(m.ea, c->fpu_cw); break;
                    default: break;
                }
            }
            else
            {
                uint8_t modrm = (uint8_t)((m.mod << 6) | (m.reg << 3) | m.rm);
                if (m.reg == 0) fpu_push(c, *fpu_st(c, m.rm)); /* FLD ST(i) */
                else if (m.reg == 1) { double t = *fpu_st(c, 0); *fpu_st(c, 0) = *fpu_st(c, m.rm); *fpu_st(c, m.rm) = t; } /* FXCH */
                else if (modrm == 0xD0) { /* FNOP */ }
                else if (modrm == 0xE0) { *fpu_st(c, 0) = -*fpu_st(c, 0); } /* FCHS */
                else if (modrm == 0xE1) { *fpu_st(c, 0) = x86_fabs(*fpu_st(c, 0)); } /* FABS */
                else if (modrm == 0xE4) { fpu_compare(c, *fpu_st(c, 0), 0.0); } /* FTST */
                else if (modrm == 0xE8) { fpu_push(c, 1.0); } /* FLD1 */
                else if (modrm == 0xE9) { fpu_push(c, 3.32192809488736234787); } /* FLDL2T */
                else if (modrm == 0xEA) { fpu_push(c, 1.44269504088896340736); } /* FLDL2E */
                else if (modrm == 0xEB) { fpu_push(c, 3.14159265358979323846); } /* FLDPI */
                else if (modrm == 0xEC) { fpu_push(c, 0.30102999566398119521); } /* FLDLG2 */
                else if (modrm == 0xED) { fpu_push(c, 0.69314718055994530942); } /* FLDLN2 */
                else if (modrm == 0xEE) { fpu_push(c, 0.0); } /* FLDZ */
                else if (modrm == 0xFA) { *fpu_st(c, 0) = x86_sqrt_f64(*fpu_st(c, 0)); } /* FSQRT */
                else if (modrm == 0xFC) { *fpu_st(c, 0) = x86_rint(*fpu_st(c, 0), rc); } /* FRNDINT */
                else if (modrm == 0xFD) { /* FSCALE */
                    int s = (int)x86_trunc(*fpu_st(c, 1));
                    double v = *fpu_st(c, 0);
                    while (s > 0) { v *= 2.0; s--; }
                    while (s < 0) { v *= 0.5; s++; }
                    *fpu_st(c, 0) = v;
                }
            }
            return 1;
        case 0xDA:
            if (m.mod != 3)
            {
                double val = (double)(int32_t)rd32(m.ea);
                double *st0 = fpu_st(c, 0);
                switch (m.reg)
                {
                    case 0: *st0 += val; break;
                    case 1: *st0 *= val; break;
                    case 2: fpu_compare(c, *st0, val); break;
                    case 3: fpu_compare(c, *st0, val); fpu_pop(c); break;
                    case 4: *st0 -= val; break;
                    case 5: *st0 = val - *st0; break;
                    case 6: *st0 /= val; break;
                    case 7: *st0 = val / *st0; break;
                }
            }
            else
            {
                if (m.reg == 5 && m.rm == 1) { fpu_compare(c, *fpu_st(c, 0), *fpu_st(c, 1)); fpu_pop(c); fpu_pop(c); } /* FUCOMPP */
                else if (m.reg == 0 && (c->eflags & X86_CF)) *fpu_st(c, 0) = *fpu_st(c, m.rm); /* FCMOVB */
                else if (m.reg == 1 && (c->eflags & X86_ZF)) *fpu_st(c, 0) = *fpu_st(c, m.rm); /* FCMOVE */
                else if (m.reg == 2 && (c->eflags & (X86_CF | X86_ZF))) *fpu_st(c, 0) = *fpu_st(c, m.rm); /* FCMOVBE */
                else if (m.reg == 3 && (c->eflags & X86_PF)) *fpu_st(c, 0) = *fpu_st(c, m.rm); /* FCMOVU */
            }
            return 1;
        case 0xDB:
            if (m.mod != 3)
            {
                switch (m.reg)
                {
                    case 0: fpu_push(c, (double)(int32_t)rd32(m.ea)); break; /* FILD m32 */
                    case 1: wr32(m.ea, (uint32_t)(int32_t)x86_trunc(fpu_pop(c))); break; /* FISTTP m32 */
                    case 2: wr32(m.ea, (uint32_t)(int32_t)x86_rint(*fpu_st(c, 0), rc)); break; /* FIST m32 */
                    case 3: wr32(m.ea, (uint32_t)(int32_t)x86_rint(fpu_pop(c), rc)); break; /* FISTP m32 */
                    case 5: { uint8_t b[10]; memcpy(b, (const void *)(uintptr_t)m.ea, 10); fpu_push(c, f80_to_f64(b)); break; } /* FLD m80 */
                    case 7: { uint8_t b[10]; f64_to_f80(fpu_pop(c), b); memcpy((void *)(uintptr_t)m.ea, b, 10); break; } /* FSTP m80 */
                    default: break;
                }
            }
            else
            {
                uint8_t modrm = (uint8_t)((m.mod << 6) | (m.reg << 3) | m.rm);
                if (modrm == 0xE2) { c->fpu_sw &= 0x7F00u; } /* FNCLEX */
                else if (modrm == 0xE3) { c->fpu_cw = 0x037Fu; c->fpu_sw = 0; c->fpu_tw = 0xFFFFu; c->fpu_top = 0; } /* FNINIT */
                else if (m.reg == 5) { fpu_compare_eflags(c, *fpu_st(c, 0), *fpu_st(c, m.rm)); } /* FUCOMI */
                else if (m.reg == 6) { fpu_compare_eflags(c, *fpu_st(c, 0), *fpu_st(c, m.rm)); } /* FCOMI */
                else if (m.reg == 0 && !(c->eflags & X86_CF)) *fpu_st(c, 0) = *fpu_st(c, m.rm); /* FCMOVNB */
                else if (m.reg == 1 && !(c->eflags & X86_ZF)) *fpu_st(c, 0) = *fpu_st(c, m.rm); /* FCMOVNE */
                else if (m.reg == 2 && !(c->eflags & (X86_CF | X86_ZF))) *fpu_st(c, 0) = *fpu_st(c, m.rm); /* FCMOVNBE */
                else if (m.reg == 3 && !(c->eflags & X86_PF)) *fpu_st(c, 0) = *fpu_st(c, m.rm); /* FCMOVNU */
            }
            return 1;
        case 0xDC:
            if (m.mod != 3)
            {
                double val;
                uint64_t u = rd64(m.ea);
                memcpy(&val, &u, 8);
                double *st0 = fpu_st(c, 0);
                switch (m.reg)
                {
                    case 0: *st0 += val; break;
                    case 1: *st0 *= val; break;
                    case 2: fpu_compare(c, *st0, val); break;
                    case 3: fpu_compare(c, *st0, val); fpu_pop(c); break;
                    case 4: *st0 -= val; break;
                    case 5: *st0 = val - *st0; break;
                    case 6: *st0 /= val; break;
                    case 7: *st0 = val / *st0; break;
                }
            }
            else
            {
                double st0 = *fpu_st(c, 0);
                double *sti = fpu_st(c, m.rm);
                switch (m.reg)
                {
                    case 0: *sti = *sti + st0; break;
                    case 1: *sti = *sti * st0; break;
                    case 4: *sti = st0 - *sti; break;
                    case 5: *sti = *sti - st0; break;
                    case 6: *sti = st0 / *sti; break;
                    case 7: *sti = *sti / st0; break;
                }
            }
            return 1;
        case 0xDD:
            if (m.mod != 3)
            {
                switch (m.reg)
                {
                    case 0: { double d; uint64_t u = rd64(m.ea); memcpy(&d, &u, 8); fpu_push(c, d); break; } /* FLD m64 */
                    case 1: wr64(m.ea, (uint64_t)(int64_t)x86_trunc(fpu_pop(c))); break; /* FISTTP m64 */
                    case 2: { double d = *fpu_st(c, 0); uint64_t u; memcpy(&u, &d, 8); wr64(m.ea, u); break; } /* FST m64 */
                    case 3: { double d = fpu_pop(c); uint64_t u; memcpy(&u, &d, 8); wr64(m.ea, u); break; } /* FSTP m64 */
                    case 7: wr16(m.ea, (uint16_t)((c->fpu_sw & ~0x3800u) | ((c->fpu_top & 7u) << 11))); break; /* FNSTSW m16 */
                    default: break;
                }
            }
            else
            {
                switch (m.reg)
                {
                    case 0: c->fpu_tw |= (3u << (((c->fpu_top + m.rm) & 7) * 2)); break; /* FFREE */
                    case 2: *fpu_st(c, m.rm) = *fpu_st(c, 0); break; /* FST ST(i) */
                    case 3: *fpu_st(c, m.rm) = *fpu_st(c, 0); fpu_pop(c); break; /* FSTP ST(i) */
                    case 4: fpu_compare(c, *fpu_st(c, 0), *fpu_st(c, m.rm)); break; /* FUCOM */
                    case 5: fpu_compare(c, *fpu_st(c, 0), *fpu_st(c, m.rm)); fpu_pop(c); break; /* FUCOMP */
                    default: break;
                }
            }
            return 1;
        case 0xDE:
            if (m.mod != 3)
            {
                double val = (double)(int16_t)rd16(m.ea);
                double *st0 = fpu_st(c, 0);
                switch (m.reg)
                {
                    case 0: *st0 += val; break;
                    case 1: *st0 *= val; break;
                    case 2: fpu_compare(c, *st0, val); break;
                    case 3: fpu_compare(c, *st0, val); fpu_pop(c); break;
                    case 4: *st0 -= val; break;
                    case 5: *st0 = val - *st0; break;
                    case 6: *st0 /= val; break;
                    case 7: *st0 = val / *st0; break;
                }
            }
            else
            {
                double st0 = *fpu_st(c, 0);
                double *sti = fpu_st(c, m.rm);
                switch (m.reg)
                {
                    case 0: *sti = *sti + st0; fpu_pop(c); break;
                    case 1: *sti = *sti * st0; fpu_pop(c); break;
                    case 3: fpu_compare(c, st0, *fpu_st(c, 1)); fpu_pop(c); fpu_pop(c); break; /* FCOMPP */
                    case 4: *sti = st0 - *sti; fpu_pop(c); break;
                    case 5: *sti = *sti - st0; fpu_pop(c); break;
                    case 6: *sti = st0 / *sti; fpu_pop(c); break;
                    case 7: *sti = *sti / st0; fpu_pop(c); break;
                }
            }
            return 1;
        case 0xDF:
            if (m.mod != 3)
            {
                switch (m.reg)
                {
                    case 0: fpu_push(c, (double)(int16_t)rd16(m.ea)); break; /* FILD m16 */
                    case 1: wr16(m.ea, (uint16_t)(int16_t)x86_trunc(fpu_pop(c))); break; /* FISTTP m16 */
                    case 2: wr16(m.ea, (uint16_t)(int16_t)x86_rint(*fpu_st(c, 0), rc)); break; /* FIST m16 */
                    case 3: wr16(m.ea, (uint16_t)(int16_t)x86_rint(fpu_pop(c), rc)); break; /* FISTP m16 */
                    case 5: fpu_push(c, (double)(int64_t)rd64(m.ea)); break; /* FILD m64 */
                    case 7: wr64(m.ea, (uint64_t)(int64_t)x86_rint(fpu_pop(c), rc)); break; /* FISTP m64 */
                    default: break;
                }
            }
            else
            {
                uint8_t modrm = (uint8_t)((m.mod << 6) | (m.reg << 3) | m.rm);
                if (modrm == 0xE0) /* FNSTSW AX */
                {
                    set_r16(c, X86_REG_EAX, (uint16_t)((c->fpu_sw & ~0x3800u) | ((c->fpu_top & 7u) << 11)));
                }
                else if (m.reg == 5) { fpu_compare_eflags(c, *fpu_st(c, 0), *fpu_st(c, m.rm)); fpu_pop(c); } /* FUCOMIP */
                else if (m.reg == 6) { fpu_compare_eflags(c, *fpu_st(c, 0), *fpu_st(c, m.rm)); fpu_pop(c); } /* FCOMIP */
            }
            return 1;
    }
    return 0;
}

void x86_cpuid_query(uint32_t leaf, uint32_t subleaf, uint32_t out[4])
{
    (void)subleaf;
    out[0] = out[1] = out[2] = out[3] = 0;
    if (leaf == 0)
    {
        out[0] = 1;
        out[1] = 0x756E6547u; /* "Genu" */
        out[3] = 0x49656E69u; /* "ineI" */
        out[2] = 0x6C65746Eu; /* "ntel" */
    }
    else if (leaf == 1)
    {
        out[0] = 0x00000F27u; /* Family 15 / Pentium 4 */
        out[1] = 0x00010800u; /* CLFLUSH 64B, 1 logical proc */
        out[2] = 0;
        /* FPU(0), TSC(4), CX8(8), CMOV(15), CLFSH(19), MMX(23), FXSR(24), SSE(25), SSE2(26) */
        out[3] = (1u << 0) | (1u << 4) | (1u << 8) | (1u << 15) | (1u << 19) |
                 (1u << 23) | (1u << 24) | (1u << 25) | (1u << 26);
    }
    else if (leaf == 0x80000000u)
    {
        out[0] = 0x80000001u;
    }
    else if (leaf == 0x80000001u)
    {
        out[3] = (1u << 20); /* NX */
    }
}

void x86_cpu_init(X86_CPU *cpu, uint32_t fs_base, uint32_t bop_addr)
{
    memset(cpu, 0, sizeof(*cpu));
    cpu->fs_base = fs_base;
    cpu->bop_addr = bop_addr;
    cpu->eflags = 0x00000202u;
    cpu->fpu_cw = 0x027Fu;
    cpu->fpu_tw = 0xFFFFu;
    cpu->mxcsr  = 0x1F80u;
}

/* Helper for XMM operand load */
static inline void get_xmm_rm(const X86_CPU *c, const MODRM *m, X86_XMM *out)
{
    if (m->mod == 3) *out = c->xmm[m->rm];
    else rd128(m->ea, out);
}

static uint64_t mmx_rd_reg(const X86_CPU *c, int r)
{
    uint64_t v;
    memcpy(&v, &c->st[r & 7], 8);
    return v;
}

static void mmx_wr_reg(X86_CPU *c, int r, uint64_t v)
{
    memcpy(&c->st[r & 7], &v, 8);
    c->fpu_top = 0;
    c->fpu_tw  = 0x0000u;
}

static int exec_mmx(X86_CPU *c, uint8_t op, int addr16, uint32_t seg_base)
{
    MODRM m;
    uint64_t a, b, res = 0;
    if (op == 0x77) { c->fpu_tw = 0xFFFFu; return 1; } /* EMMS */

    decode_modrm(c, seg_base, addr16, &m);
    if (op == 0x6E) { mmx_wr_reg(c, m.reg, (uint64_t)get_rm(c, &m, 32)); return 1; }
    if (op == 0x7E) { set_rm(c, &m, (uint32_t)mmx_rd_reg(c, m.reg), 32); return 1; }
    if (op == 0x7F)
    {
        uint64_t v = mmx_rd_reg(c, m.reg);
        if (m.mod == 3) mmx_wr_reg(c, m.rm, v); else wr64(m.ea, v);
        return 1;
    }
    if (op == 0x71 || op == 0x72 || op == 0x73)
    {
        uint8_t imm = fetch8(c);
        a = mmx_rd_reg(c, m.rm);
        if (op == 0x71)
        {
            for (int i = 0; i < 4; i++)
            {
                uint16_t w = (uint16_t)((a >> (i * 16)) & 0xFFFFu), r = 0;
                if (m.reg == 2) r = (imm < 16) ? (uint16_t)(w >> imm) : 0;
                else if (m.reg == 4) r = (uint16_t)((int16_t)w >> (imm < 16 ? imm : 15));
                else if (m.reg == 6) r = (imm < 16) ? (uint16_t)(w << imm) : 0;
                res |= ((uint64_t)r) << (i * 16);
            }
        }
        else if (op == 0x72)
        {
            for (int i = 0; i < 2; i++)
            {
                uint32_t d = (uint32_t)((a >> (i * 32)) & 0xFFFFFFFFu), r = 0;
                if (m.reg == 2) r = (imm < 32) ? (d >> imm) : 0;
                else if (m.reg == 4) r = (uint32_t)((int32_t)d >> (imm < 32 ? imm : 31));
                else if (m.reg == 6) r = (imm < 32) ? (d << imm) : 0;
                res |= ((uint64_t)r) << (i * 32);
            }
        }
        else
        {
            if (m.reg == 2) res = (imm < 64) ? (a >> imm) : 0;
            else if (m.reg == 6) res = (imm < 64) ? (a << imm) : 0;
        }
        mmx_wr_reg(c, m.rm, res);
        return 1;
    }

    a = mmx_rd_reg(c, m.reg);
    b = (m.mod == 3) ? mmx_rd_reg(c, m.rm) : rd64(m.ea);

    switch (op)
    {
        case 0x6F: res = b; break;
        case 0x60: for (int i=0;i<4;i++) { res |= ((a>>(i*8))&0xFFULL)<<(i*16); res |= ((b>>(i*8))&0xFFULL)<<(i*16+8); } break;
        case 0x61: for (int i=0;i<2;i++) { res |= ((a>>(i*16))&0xFFFFULL)<<(i*32); res |= ((b>>(i*16))&0xFFFFULL)<<(i*32+16); } break;
        case 0x62: res = (a & 0xFFFFFFFFULL) | ((b & 0xFFFFFFFFULL) << 32); break;
        case 0x68: for (int i=0;i<4;i++) { res |= ((a>>(32+i*8))&0xFFULL)<<(i*16); res |= ((b>>(32+i*8))&0xFFULL)<<(i*16+8); } break;
        case 0x67: for (int i=0;i<4;i++) { int x=(int16_t)((a>>(i*16))&0xFFFFu), y=(int16_t)((b>>(i*16))&0xFFFFu);
                   res |= ((uint64_t)(x<0?0:x>255?255:x))<<(i*8); res |= ((uint64_t)(y<0?0:y>255?255:y))<<(32+i*8); } break;
        case 0x74: for (int i=0;i<8;i++) if (((a>>(i*8))&0xFF)==((b>>(i*8))&0xFF)) res |= 0xFFULL<<(i*8); break;
        case 0x75: for (int i=0;i<4;i++) if (((a>>(i*16))&0xFFFF)==((b>>(i*16))&0xFFFF)) res |= 0xFFFFULL<<(i*16); break;
        case 0x76: for (int i=0;i<2;i++) if (((a>>(i*32))&0xFFFFFFFFULL)==((b>>(i*32))&0xFFFFFFFFULL)) res |= 0xFFFFFFFFULL<<(i*32); break;
        case 0xDB: res = a & b; break;
        case 0xDF: res = ~a & b; break;
        case 0xEB: res = a | b; break;
        case 0xEF: res = a ^ b; break;
        case 0xFC: for (int i=0;i<8;i++) res |= ((uint64_t)(uint8_t)(((a>>(i*8))&0xFF)+((b>>(i*8))&0xFF)))<<(i*8); break;
        case 0xFD: for (int i=0;i<4;i++) res |= ((uint64_t)(uint16_t)(((a>>(i*16))&0xFFFF)+((b>>(i*16))&0xFFFF)))<<(i*16); break;
        case 0xFE: for (int i=0;i<2;i++) res |= ((uint64_t)(uint32_t)(((a>>(i*32))&0xFFFFFFFFULL)+((b>>(i*32))&0xFFFFFFFFULL)))<<(i*32); break;
        case 0xF8: for (int i=0;i<8;i++) res |= ((uint64_t)(uint8_t)(((a>>(i*8))&0xFF)-((b>>(i*8))&0xFF)))<<(i*8); break;
        case 0xF9: for (int i=0;i<4;i++) res |= ((uint64_t)(uint16_t)(((a>>(i*16))&0xFFFF)-((b>>(i*16))&0xFFFF)))<<(i*16); break;
        case 0xFA: for (int i=0;i<2;i++) res |= ((uint64_t)(uint32_t)(((a>>(i*32))&0xFFFFFFFFULL)-((b>>(i*32))&0xFFFFFFFFULL)))<<(i*32); break;
        case 0xDC: for (int i=0;i<8;i++) { int s=(int)((a>>(i*8))&0xFF)+(int)((b>>(i*8))&0xFF); res |= ((uint64_t)(s>255?255:s))<<(i*8); } break;
        case 0xDD: for (int i=0;i<4;i++) { int s=(int)((a>>(i*16))&0xFFFF)+(int)((b>>(i*16))&0xFFFF); res |= ((uint64_t)(s>65535?65535:s))<<(i*16); } break;
        case 0xD8: for (int i=0;i<8;i++) { int s=(int)((a>>(i*8))&0xFF)-(int)((b>>(i*8))&0xFF); res |= ((uint64_t)(s<0?0:s))<<(i*8); } break;
        case 0xD9: for (int i=0;i<4;i++) { int s=(int)((a>>(i*16))&0xFFFF)-(int)((b>>(i*16))&0xFFFF); res |= ((uint64_t)(s<0?0:s))<<(i*16); } break;
        case 0xD5: for (int i=0;i<4;i++) { int p=(int16_t)((a>>(i*16))&0xFFFF)*(int16_t)((b>>(i*16))&0xFFFF); res |= ((uint64_t)(uint16_t)p)<<(i*16); } break;
        case 0xE5: for (int i=0;i<4;i++) { int p=(int16_t)((a>>(i*16))&0xFFFF)*(int16_t)((b>>(i*16))&0xFFFF); res |= ((uint64_t)(uint16_t)(p>>16))<<(i*16); } break;
        case 0xF5: for (int i=0;i<2;i++) { int p0=(int16_t)((a>>(i*32))&0xFFFF)*(int16_t)((b>>(i*32))&0xFFFF);
                   int p1=(int16_t)((a>>(i*32+16))&0xFFFF)*(int16_t)((b>>(i*32+16))&0xFFFF); res |= ((uint64_t)(uint32_t)(p0+p1))<<(i*32); } break;
        default: return 0;
    }
    mmx_wr_reg(c, m.reg, res);
    return 1;
}

/* 2-byte 0x0F opcode handler (returns 1 if handled, 0 if UD, -1 if exited) */
static int exec_0f(X86_CPU *c, int op16, int addr16, int rep, int lock, uint32_t seg_base, X86_EXIT_INFO *ex)
{
    uint8_t op = fetch8(c);
    int bits = op16 ? 16 : 32;
    MODRM m;

    /* Jcc rel32/rel16 */
    if ((op & 0xF0u) == 0x80u)
    {
        int32_t rel = op16 ? (int32_t)(int16_t)fetch16(c) : (int32_t)fetch32(c);
        if (eval_cc(c, op & 0xF))
            c->eip = (uint32_t)(c->eip + rel);
        return 1;
    }

    /* SETcc r/m8 */
    if ((op & 0xF0u) == 0x90u)
    {
        decode_modrm(c, seg_base, addr16, &m);
        set_rm(c, &m, eval_cc(c, op & 0xF) ? 1u : 0u, 8);
        return 1;
    }

    /* CMOVcc r, r/m */
    if ((op & 0xF0u) == 0x40u)
    {
        decode_modrm(c, seg_base, addr16, &m);
        uint32_t v = get_rm(c, &m, bits);
        if (eval_cc(c, op & 0xF))
            set_reg(c, m.reg, v, bits);
        return 1;
    }

    /* MMX instructions (non-66/F2/F3 prefix 0F 60..7F, 0F D1..FE) */
    if (!op16 && rep == 0 &&
        ((op >= 0x60 && op <= 0x7F && op != 0x6C && op != 0x6D && op != 0x70 && (op <= 0x77 || op >= 0x7E)) ||
         (op >= 0xD1 && op <= 0xFE)))
    {
        int r = exec_mmx(c, op, addr16, seg_base);
        if (r) return r;
    }

    /* BSWAP r32 */
    if ((op & 0xF8u) == 0xC8u)
    {
        uint32_t v = c->gpr[op & 7u];
        c->gpr[op & 7u] = ((v & 0xFFu) << 24) | ((v & 0xFF00u) << 8) |
                          ((v & 0xFF0000u) >> 8) | ((v >> 24) & 0xFFu);
        return 1;
    }

    switch (op)
    {
        case 0x0B: /* UD2 */
            ex->reason = X86_EXIT_UD;
            return -1;

        case 0x18: /* PREFETCH* / hint NOP */
        case 0x1F: /* Multi-byte NOP */
            decode_modrm(c, seg_base, addr16, &m);
            return 1;

        case 0x31: /* RDTSC */
        {
            uint64_t t = c->insn_count * 10ULL;
            c->gpr[X86_REG_EAX] = (uint32_t)t;
            c->gpr[X86_REG_EDX] = (uint32_t)(t >> 32);
            return 1;
        }

        case 0xA2: /* CPUID */
        {
            uint32_t res[4];
            x86_cpuid_query(c->gpr[X86_REG_EAX], c->gpr[X86_REG_ECX], res);
            c->gpr[X86_REG_EAX] = res[0];
            c->gpr[X86_REG_EBX] = res[1];
            c->gpr[X86_REG_ECX] = res[2];
            c->gpr[X86_REG_EDX] = res[3];
            return 1;
        }

        case 0xA0: push32(c, X86_SEG_FS); return 1; /* PUSH FS */
        case 0xA1: (void)pop32(c); return 1;        /* POP FS */
        case 0xA8: push32(c, X86_SEG_DS); return 1; /* PUSH GS */
        case 0xA9: (void)pop32(c); return 1;        /* POP GS */

        case 0xA3: /* BT r/m, r */
        case 0xAB: /* BTS r/m, r */
        case 0xB3: /* BTR r/m, r */
        case 0xBB: /* BTC r/m, r */
        {
            decode_modrm(c, seg_base, addr16, &m);
            int32_t bit = op16 ? (int16_t)get_r16(c, m.reg) : (int32_t)c->gpr[m.reg];
            uint32_t bpos = (uint32_t)bit & (uint32_t)(bits - 1);
            uint32_t val;
            if (m.mod == 3)
            {
                val = get_rm(c, &m, bits);
            }
            else
            {
                int32_t byte_off = (bit >> 3) & ~((bits / 8) - 1);
                if (bit < 0 && (bit & (bits - 1))) byte_off = ((bit - (bits - 1)) / bits) * (bits / 8);
                else byte_off = (bit / bits) * (bits / 8);
                m.ea = (uint32_t)(m.ea + byte_off);
                val = get_rm(c, &m, bits);
            }
            if ((val >> bpos) & 1u) c->eflags |= X86_CF;
            else c->eflags &= ~X86_CF;
            if (op == 0xAB) set_rm(c, &m, val | (1u << bpos), bits);
            else if (op == 0xB3) set_rm(c, &m, val & ~(1u << bpos), bits);
            else if (op == 0xBB) set_rm(c, &m, val ^ (1u << bpos), bits);
            return 1;
        }

        case 0xBA: /* BT/BTS/BTR/BTC r/m, imm8 */
        {
            decode_modrm(c, seg_base, addr16, &m);
            uint32_t bpos = fetch8(c) & (uint32_t)(bits - 1);
            uint32_t val = get_rm(c, &m, bits);
            if ((val >> bpos) & 1u) c->eflags |= X86_CF;
            else c->eflags &= ~X86_CF;
            if (m.reg == 5) set_rm(c, &m, val | (1u << bpos), bits);
            else if (m.reg == 6) set_rm(c, &m, val & ~(1u << bpos), bits);
            else if (m.reg == 7) set_rm(c, &m, val ^ (1u << bpos), bits);
            return 1;
        }

        case 0xA4: /* SHLD r/m, r, imm8 */
        case 0xA5: /* SHLD r/m, r, CL */
        {
            decode_modrm(c, seg_base, addr16, &m);
            uint32_t cnt = ((op == 0xA4) ? fetch8(c) : (c->gpr[X86_REG_ECX] & 0xFFu)) & 31u;
            if (op16) cnt %= 16u;
            if (cnt != 0)
            {
                uint32_t dst = get_rm(c, &m, bits);
                uint32_t src = get_reg(c, m.reg, bits);
                uint32_t cf = (dst >> (bits - cnt)) & 1u;
                uint32_t res = (bits == 16)
                    ? (((dst << cnt) | (src >> (16 - cnt))) & 0xFFFFu)
                    : ((dst << cnt) | (src >> (32 - cnt)));
                uint32_t of = ((res >> (bits - 1)) & 1u) ^ cf;
                c->eflags = (c->eflags & ~(X86_CF | X86_OF)) | (cf ? X86_CF : 0) | (of ? X86_OF : 0);
                set_szp(c, res, bits);
                set_rm(c, &m, res, bits);
            }
            return 1;
        }

        case 0xAC: /* SHRD r/m, r, imm8 */
        case 0xAD: /* SHRD r/m, r, CL */
        {
            decode_modrm(c, seg_base, addr16, &m);
            uint32_t cnt = ((op == 0xAC) ? fetch8(c) : (c->gpr[X86_REG_ECX] & 0xFFu)) & 31u;
            if (op16) cnt %= 16u;
            if (cnt != 0)
            {
                uint32_t dst = get_rm(c, &m, bits);
                uint32_t src = get_reg(c, m.reg, bits);
                uint32_t cf = (dst >> (cnt - 1)) & 1u;
                uint32_t res = (bits == 16)
                    ? (((dst >> cnt) | (src << (16 - cnt))) & 0xFFFFu)
                    : ((dst >> cnt) | (src << (32 - cnt)));
                uint32_t of = ((res ^ dst) >> (bits - 1)) & 1u;
                c->eflags = (c->eflags & ~(X86_CF | X86_OF)) | (cf ? X86_CF : 0) | (of ? X86_OF : 0);
                set_szp(c, res, bits);
                set_rm(c, &m, res, bits);
            }
            return 1;
        }

        case 0xAE: /* LDMXCSR / STMXCSR / SFENCE / LFENCE / MFENCE */
            decode_modrm(c, seg_base, addr16, &m);
            if (m.mod != 3)
            {
                if (m.reg == 2) c->mxcsr = rd32(m.ea);
                else if (m.reg == 3) wr32(m.ea, c->mxcsr);
            }
            else
            {
                __atomic_thread_fence(__ATOMIC_SEQ_CST);
            }
            return 1;

        case 0xAF: /* IMUL r, r/m */
        {
            decode_modrm(c, seg_base, addr16, &m);
            if (op16)
            {
                int32_t prod = (int32_t)(int16_t)get_r16(c, m.reg) * (int32_t)(int16_t)get_rm(c, &m, 16);
                set_r16(c, m.reg, (uint16_t)prod);
                int ov = (prod != (int16_t)prod);
                c->eflags = (c->eflags & ~(X86_CF | X86_OF)) | (ov ? (X86_CF | X86_OF) : 0);
            }
            else
            {
                int64_t prod = (int64_t)(int32_t)c->gpr[m.reg] * (int64_t)(int32_t)get_rm(c, &m, 32);
                c->gpr[m.reg] = (uint32_t)prod;
                int ov = (prod != (int32_t)prod);
                c->eflags = (c->eflags & ~(X86_CF | X86_OF)) | (ov ? (X86_CF | X86_OF) : 0);
            }
            return 1;
        }

        case 0xB0: /* CMPXCHG r/m8, r8 */
        {
            decode_modrm(c, seg_base, addr16, &m);
            uint8_t acc = get_r8(c, X86_REG_EAX);
            uint8_t src = get_r8(c, m.reg);
            uint8_t dst;
            if (lock && m.mod != 3)
            {
                uint8_t expected = acc;
                if (__atomic_compare_exchange_n((uint8_t *)(uintptr_t)m.ea, &expected, src, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
                {
                    alu_op(c, 7, acc, acc, 8);
                }
                else
                {
                    alu_op(c, 7, acc, expected, 8);
                    set_r8(c, X86_REG_EAX, expected);
                }
            }
            else
            {
                dst = (uint8_t)get_rm(c, &m, 8);
                alu_op(c, 7, acc, dst, 8);
                if (acc == dst) set_rm(c, &m, src, 8);
                else set_r8(c, X86_REG_EAX, dst);
            }
            return 1;
        }

        case 0xB1: /* CMPXCHG r/m, r */
        {
            decode_modrm(c, seg_base, addr16, &m);
            uint32_t acc = get_reg(c, X86_REG_EAX, bits);
            uint32_t src = get_reg(c, m.reg, bits);
            if (lock && m.mod != 3 && bits == 32 && (m.ea & 3u) == 0)
            {
                uint32_t expected = acc;
                if (__atomic_compare_exchange_n((uint32_t *)(uintptr_t)m.ea, &expected, src, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
                {
                    alu_op(c, 7, acc, acc, 32);
                }
                else
                {
                    alu_op(c, 7, acc, expected, 32);
                    c->gpr[X86_REG_EAX] = expected;
                }
            }
            else
            {
                uint32_t dst = get_rm(c, &m, bits);
                alu_op(c, 7, acc, dst, bits);
                if (acc == dst) set_rm(c, &m, src, bits);
                else set_reg(c, X86_REG_EAX, dst, bits);
            }
            return 1;
        }

        case 0xB6: /* MOVZX r, r/m8 */
            decode_modrm(c, seg_base, addr16, &m);
            set_reg(c, m.reg, get_rm(c, &m, 8), bits);
            return 1;

        case 0xB7: /* MOVZX r32, r/m16 */
            decode_modrm(c, seg_base, addr16, &m);
            c->gpr[m.reg] = get_rm(c, &m, 16);
            return 1;

        case 0xBE: /* MOVSX r, r/m8 */
            decode_modrm(c, seg_base, addr16, &m);
            set_reg(c, m.reg, (uint32_t)(int32_t)(int8_t)get_rm(c, &m, 8), bits);
            return 1;

        case 0xBF: /* MOVSX r32, r/m16 */
            decode_modrm(c, seg_base, addr16, &m);
            c->gpr[m.reg] = (uint32_t)(int32_t)(int16_t)get_rm(c, &m, 16);
            return 1;

        case 0xBC: /* BSF */
        case 0xBD: /* BSR */
        {
            decode_modrm(c, seg_base, addr16, &m);
            uint32_t v = get_rm(c, &m, bits);
            if (v == 0)
            {
                c->eflags |= X86_ZF;
            }
            else
            {
                c->eflags &= ~X86_ZF;
                uint32_t idx = (op == 0xBC) ? (uint32_t)__builtin_ctz(v) : (uint32_t)(31 - __builtin_clz(v));
                set_reg(c, m.reg, idx, bits);
            }
            return 1;
        }

        case 0xC0: /* XADD r/m8, r8 */
        {
            decode_modrm(c, seg_base, addr16, &m);
            uint8_t src = get_r8(c, m.reg);
            uint8_t dst;
            if (lock && m.mod != 3)
            {
                dst = __atomic_fetch_add((uint8_t *)(uintptr_t)m.ea, src, __ATOMIC_SEQ_CST);
                alu_op(c, 0, dst, src, 8);
            }
            else
            {
                dst = (uint8_t)get_rm(c, &m, 8);
                uint32_t res = alu_op(c, 0, dst, src, 8);
                set_rm(c, &m, res, 8);
            }
            set_r8(c, m.reg, dst);
            return 1;
        }

        case 0xC1: /* XADD r/m, r */
        {
            decode_modrm(c, seg_base, addr16, &m);
            uint32_t src = get_reg(c, m.reg, bits);
            uint32_t dst;
            if (lock && m.mod != 3 && bits == 32 && (m.ea & 3u) == 0)
            {
                dst = __atomic_fetch_add((uint32_t *)(uintptr_t)m.ea, src, __ATOMIC_SEQ_CST);
                alu_op(c, 0, dst, src, 32);
            }
            else
            {
                dst = get_rm(c, &m, bits);
                uint32_t res = alu_op(c, 0, dst, src, bits);
                set_rm(c, &m, res, bits);
            }
            set_reg(c, m.reg, dst, bits);
            return 1;
        }

        case 0xC7: /* CMPXCHG8B m64 */
        {
            decode_modrm(c, seg_base, addr16, &m);
            if (m.reg == 1 && m.mod != 3)
            {
                uint64_t expected = ((uint64_t)c->gpr[X86_REG_EDX] << 32) | c->gpr[X86_REG_EAX];
                uint64_t desired  = ((uint64_t)c->gpr[X86_REG_ECX] << 32) | c->gpr[X86_REG_EBX];
                if (lock && (m.ea & 7u) == 0)
                {
                    if (__atomic_compare_exchange_n((uint64_t *)(uintptr_t)m.ea, &expected, desired, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
                    {
                        c->eflags |= X86_ZF;
                    }
                    else
                    {
                        c->eflags &= ~X86_ZF;
                        c->gpr[X86_REG_EAX] = (uint32_t)expected;
                        c->gpr[X86_REG_EDX] = (uint32_t)(expected >> 32);
                    }
                }
                else
                {
                    uint64_t cur = rd64(m.ea);
                    if (cur == expected)
                    {
                        wr64(m.ea, desired);
                        c->eflags |= X86_ZF;
                    }
                    else
                    {
                        c->eflags &= ~X86_ZF;
                        c->gpr[X86_REG_EAX] = (uint32_t)cur;
                        c->gpr[X86_REG_EDX] = (uint32_t)(cur >> 32);
                    }
                }
                return 1;
            }
            return 0;
        }

        /* ---- Core SSE / SSE2 instructions ---- */
        case 0x10: /* MOVUPS/MOVUPD/MOVSS/MOVSD xmm, xmm/m */
            decode_modrm(c, seg_base, addr16, &m);
            if (rep == 0xF3) /* MOVSS */
            {
                if (m.mod == 3) c->xmm[m.reg].u32[0] = c->xmm[m.rm].u32[0];
                else { memset(&c->xmm[m.reg], 0, 16); c->xmm[m.reg].u32[0] = rd32(m.ea); }
            }
            else if (rep == 0xF2) /* MOVSD */
            {
                if (m.mod == 3) c->xmm[m.reg].u64[0] = c->xmm[m.rm].u64[0];
                else { memset(&c->xmm[m.reg], 0, 16); c->xmm[m.reg].u64[0] = rd64(m.ea); }
            }
            else get_xmm_rm(c, &m, &c->xmm[m.reg]);
            return 1;

        case 0x11: /* MOVUPS/MOVUPD/MOVSS/MOVSD xmm/m, xmm */
            decode_modrm(c, seg_base, addr16, &m);
            if (rep == 0xF3)
            {
                if (m.mod == 3) c->xmm[m.rm].u32[0] = c->xmm[m.reg].u32[0];
                else wr32(m.ea, c->xmm[m.reg].u32[0]);
            }
            else if (rep == 0xF2)
            {
                if (m.mod == 3) c->xmm[m.rm].u64[0] = c->xmm[m.reg].u64[0];
                else wr64(m.ea, c->xmm[m.reg].u64[0]);
            }
            else
            {
                if (m.mod == 3) c->xmm[m.rm] = c->xmm[m.reg];
                else wr128(m.ea, &c->xmm[m.reg]);
            }
            return 1;

        case 0x28: /* MOVAPS/MOVAPD xmm, xmm/m */
        case 0x6F: /* MOVDQA/MOVDQU xmm, xmm/m */
            decode_modrm(c, seg_base, addr16, &m);
            get_xmm_rm(c, &m, &c->xmm[m.reg]);
            return 1;

        case 0x29: /* MOVAPS/MOVAPD xmm/m, xmm */
        case 0x7F: /* MOVDQA/MOVDQU xmm/m, xmm */
        case 0x2B: /* MOVNTPS/MOVNTPD */
        case 0xE7: /* MOVNTDQ */
            decode_modrm(c, seg_base, addr16, &m);
            if (m.mod == 3) c->xmm[m.rm] = c->xmm[m.reg];
            else wr128(m.ea, &c->xmm[m.reg]);
            return 1;

        case 0x6E: /* MOVD xmm, r/m32 */
            decode_modrm(c, seg_base, addr16, &m);
            memset(&c->xmm[m.reg], 0, 16);
            c->xmm[m.reg].u32[0] = get_rm(c, &m, 32);
            return 1;

        case 0x7E: /* MOVD r/m32, xmm (66) or MOVQ xmm, xmm/m64 (F3) */
            decode_modrm(c, seg_base, addr16, &m);
            if (rep == 0xF3)
            {
                uint64_t q = (m.mod == 3) ? c->xmm[m.rm].u64[0] : rd64(m.ea);
                memset(&c->xmm[m.reg], 0, 16);
                c->xmm[m.reg].u64[0] = q;
            }
            else set_rm(c, &m, c->xmm[m.reg].u32[0], 32);
            return 1;

        case 0xD6: /* MOVQ xmm/m64, xmm (66) */
            decode_modrm(c, seg_base, addr16, &m);
            if (m.mod == 3) { c->xmm[m.rm].u64[0] = c->xmm[m.reg].u64[0]; c->xmm[m.rm].u64[1] = 0; }
            else wr64(m.ea, c->xmm[m.reg].u64[0]);
            return 1;

        case 0x2E: /* UCOMISS/UCOMISD */
        case 0x2F: /* COMISS/COMISD */
        {
            decode_modrm(c, seg_base, addr16, &m);
            if (op16)
            {
                double b;
                if (m.mod == 3) b = c->xmm[m.rm].f64[0];
                else { uint64_t u = rd64(m.ea); memcpy(&b, &u, 8); }
                fpu_compare_eflags(c, c->xmm[m.reg].f64[0], b);
            }
            else
            {
                float b;
                if (m.mod == 3) b = c->xmm[m.rm].f32[0];
                else { uint32_t u = rd32(m.ea); memcpy(&b, &u, 4); }
                fpu_compare_eflags(c, (double)c->xmm[m.reg].f32[0], (double)b);
            }
            return 1;
        }

        case 0x2A: /* CVTSI2SS (F3) / CVTSI2SD (F2) */
        {
            decode_modrm(c, seg_base, addr16, &m);
            int32_t v = (int32_t)get_rm(c, &m, 32);
            if (rep == 0xF3) c->xmm[m.reg].f32[0] = (float)v;
            else if (rep == 0xF2) c->xmm[m.reg].f64[0] = (double)v;
            return 1;
        }

        case 0x2C: /* CVTTSS2SI (F3) / CVTTSD2SI (F2) */
        case 0x2D: /* CVTSS2SI (F3) / CVTSD2SI (F2) */
        {
            decode_modrm(c, seg_base, addr16, &m);
            double v;
            if (rep == 0xF3)
            {
                float f;
                if (m.mod == 3) f = c->xmm[m.rm].f32[0];
                else { uint32_t u = rd32(m.ea); memcpy(&f, &u, 4); }
                v = (double)f;
            }
            else
            {
                if (m.mod == 3) v = c->xmm[m.rm].f64[0];
                else { uint64_t u = rd64(m.ea); memcpy(&v, &u, 8); }
            }
            c->gpr[m.reg] = (uint32_t)(int32_t)((op == 0x2C) ? x86_trunc(v) : x86_rint(v, (c->mxcsr >> 13) & 3u));
            return 1;
        }

        case 0x5A: /* CVTSS2SD (F3) / CVTSD2SS (F2) */
            decode_modrm(c, seg_base, addr16, &m);
            if (rep == 0xF3)
            {
                float f;
                if (m.mod == 3) f = c->xmm[m.rm].f32[0];
                else { uint32_t u = rd32(m.ea); memcpy(&f, &u, 4); }
                c->xmm[m.reg].f64[0] = (double)f;
            }
            else if (rep == 0xF2)
            {
                double d;
                if (m.mod == 3) d = c->xmm[m.rm].f64[0];
                else { uint64_t u = rd64(m.ea); memcpy(&d, &u, 8); }
                c->xmm[m.reg].f32[0] = (float)d;
            }
            return 1;

        case 0x58: /* ADD */
        case 0x5C: /* SUB */
        case 0x59: /* MUL */
        case 0x5E: /* DIV */
        case 0x51: /* SQRT */
        case 0x5D: /* MIN */
        case 0x5F: /* MAX */
        {
            decode_modrm(c, seg_base, addr16, &m);
            if (rep == 0xF3) /* scalar float */
            {
                float a = c->xmm[m.reg].f32[0];
                float b;
                if (m.mod == 3) b = c->xmm[m.rm].f32[0];
                else { uint32_t u = rd32(m.ea); memcpy(&b, &u, 4); }
                float r = b;
                if (op == 0x58) r = a + b;
                else if (op == 0x5C) r = a - b;
                else if (op == 0x59) r = a * b;
                else if (op == 0x5E) r = a / b;
                else if (op == 0x51) r = (float)x86_sqrt_f64((double)b);
                else if (op == 0x5D) r = (a < b) ? a : b;
                else if (op == 0x5F) r = (a > b) ? a : b;
                c->xmm[m.reg].f32[0] = r;
            }
            else if (rep == 0xF2) /* scalar double */
            {
                double a = c->xmm[m.reg].f64[0];
                double b;
                if (m.mod == 3) b = c->xmm[m.rm].f64[0];
                else { uint64_t u = rd64(m.ea); memcpy(&b, &u, 8); }
                double r = b;
                if (op == 0x58) r = a + b;
                else if (op == 0x5C) r = a - b;
                else if (op == 0x59) r = a * b;
                else if (op == 0x5E) r = a / b;
                else if (op == 0x51) r = x86_sqrt_f64(b);
                else if (op == 0x5D) r = (a < b) ? a : b;
                else if (op == 0x5F) r = (a > b) ? a : b;
                c->xmm[m.reg].f64[0] = r;
            }
            else if (op16) /* packed double */
            {
                X86_XMM b; get_xmm_rm(c, &m, &b);
                for (int i = 0; i < 2; i++)
                {
                    double a = c->xmm[m.reg].f64[i], bv = b.f64[i];
                    if (op == 0x58) c->xmm[m.reg].f64[i] = a + bv;
                    else if (op == 0x5C) c->xmm[m.reg].f64[i] = a - bv;
                    else if (op == 0x59) c->xmm[m.reg].f64[i] = a * bv;
                    else if (op == 0x5E) c->xmm[m.reg].f64[i] = a / bv;
                    else if (op == 0x51) c->xmm[m.reg].f64[i] = x86_sqrt_f64(bv);
                    else if (op == 0x5D) c->xmm[m.reg].f64[i] = (a < bv) ? a : bv;
                    else if (op == 0x5F) c->xmm[m.reg].f64[i] = (a > bv) ? a : bv;
                }
            }
            else /* packed float */
            {
                X86_XMM b; get_xmm_rm(c, &m, &b);
                for (int i = 0; i < 4; i++)
                {
                    float a = c->xmm[m.reg].f32[i], bv = b.f32[i];
                    if (op == 0x58) c->xmm[m.reg].f32[i] = a + bv;
                    else if (op == 0x5C) c->xmm[m.reg].f32[i] = a - bv;
                    else if (op == 0x59) c->xmm[m.reg].f32[i] = a * bv;
                    else if (op == 0x5E) c->xmm[m.reg].f32[i] = a / bv;
                    else if (op == 0x51) c->xmm[m.reg].f32[i] = (float)x86_sqrt_f64((double)bv);
                    else if (op == 0x5D) c->xmm[m.reg].f32[i] = (a < bv) ? a : bv;
                    else if (op == 0x5F) c->xmm[m.reg].f32[i] = (a > bv) ? a : bv;
                }
            }
            return 1;
        }

        case 0x54: /* ANDPS/ANDPD */
        case 0xDB: /* PAND */
        {
            X86_XMM b; decode_modrm(c, seg_base, addr16, &m); get_xmm_rm(c, &m, &b);
            c->xmm[m.reg].u64[0] &= b.u64[0];
            c->xmm[m.reg].u64[1] &= b.u64[1];
            return 1;
        }
        case 0x55: /* ANDNPS/ANDNPD */
        case 0xDF: /* PANDN */
        {
            X86_XMM b; decode_modrm(c, seg_base, addr16, &m); get_xmm_rm(c, &m, &b);
            c->xmm[m.reg].u64[0] = (~c->xmm[m.reg].u64[0]) & b.u64[0];
            c->xmm[m.reg].u64[1] = (~c->xmm[m.reg].u64[1]) & b.u64[1];
            return 1;
        }
        case 0x56: /* ORPS/ORPD */
        case 0xEB: /* POR */
        {
            X86_XMM b; decode_modrm(c, seg_base, addr16, &m); get_xmm_rm(c, &m, &b);
            c->xmm[m.reg].u64[0] |= b.u64[0];
            c->xmm[m.reg].u64[1] |= b.u64[1];
            return 1;
        }
        case 0x57: /* XORPS/XORPD */
        case 0xEF: /* PXOR */
        {
            X86_XMM b; decode_modrm(c, seg_base, addr16, &m); get_xmm_rm(c, &m, &b);
            c->xmm[m.reg].u64[0] ^= b.u64[0];
            c->xmm[m.reg].u64[1] ^= b.u64[1];
            return 1;
        }

        case 0x70: /* PSHUFD (66) / PSHUFLW (F2) / PSHUFHW (F3) */
        {
            X86_XMM b, r;
            decode_modrm(c, seg_base, addr16, &m);
            get_xmm_rm(c, &m, &b);
            uint8_t imm = fetch8(c);
            if (rep == 0xF2)
            {
                r = b;
                for (int i = 0; i < 4; i++) r.u16[i] = b.u16[(imm >> (i * 2)) & 3];
            }
            else if (rep == 0xF3)
            {
                r = b;
                for (int i = 0; i < 4; i++) r.u16[4 + i] = b.u16[4 + ((imm >> (i * 2)) & 3)];
            }
            else
            {
                for (int i = 0; i < 4; i++) r.u32[i] = b.u32[(imm >> (i * 2)) & 3];
            }
            c->xmm[m.reg] = r;
            return 1;
        }

        case 0x74: /* PCMPEQB */
        {
            X86_XMM b; decode_modrm(c, seg_base, addr16, &m); get_xmm_rm(c, &m, &b);
            for (int i = 0; i < 16; i++) c->xmm[m.reg].u8[i] = (c->xmm[m.reg].u8[i] == b.u8[i]) ? 0xFFu : 0u;
            return 1;
        }
        case 0x75: /* PCMPEQW */
        {
            X86_XMM b; decode_modrm(c, seg_base, addr16, &m); get_xmm_rm(c, &m, &b);
            for (int i = 0; i < 8; i++) c->xmm[m.reg].u16[i] = (c->xmm[m.reg].u16[i] == b.u16[i]) ? 0xFFFFu : 0u;
            return 1;
        }
        case 0x76: /* PCMPEQD */
        {
            X86_XMM b; decode_modrm(c, seg_base, addr16, &m); get_xmm_rm(c, &m, &b);
            for (int i = 0; i < 4; i++) c->xmm[m.reg].u32[i] = (c->xmm[m.reg].u32[i] == b.u32[i]) ? 0xFFFFFFFFu : 0u;
            return 1;
        }
        case 0xD7: /* PMOVMSKB r32, xmm */
        {
            decode_modrm(c, seg_base, addr16, &m);
            uint32_t mask = 0;
            for (int i = 0; i < 16; i++)
                if (c->xmm[m.rm].u8[i] & 0x80u) mask |= (1u << i);
            c->gpr[m.reg] = mask;
            return 1;
        }
        case 0x60: /* PUNPCKLBW */
        {
            X86_XMM a, b, r; decode_modrm(c, seg_base, addr16, &m); a = c->xmm[m.reg]; get_xmm_rm(c, &m, &b);
            for (int i = 0; i < 8; i++) { r.u8[2*i] = a.u8[i]; r.u8[2*i+1] = b.u8[i]; }
            c->xmm[m.reg] = r;
            return 1;
        }
        case 0x61: /* PUNPCKLWD */
        {
            X86_XMM a, b, r; decode_modrm(c, seg_base, addr16, &m); a = c->xmm[m.reg]; get_xmm_rm(c, &m, &b);
            for (int i = 0; i < 4; i++) { r.u16[2*i] = a.u16[i]; r.u16[2*i+1] = b.u16[i]; }
            c->xmm[m.reg] = r;
            return 1;
        }
        case 0x62: /* PUNPCKLDQ */
        {
            X86_XMM a, b, r; decode_modrm(c, seg_base, addr16, &m); a = c->xmm[m.reg]; get_xmm_rm(c, &m, &b);
            r.u32[0] = a.u32[0]; r.u32[1] = b.u32[0]; r.u32[2] = a.u32[1]; r.u32[3] = b.u32[1];
            c->xmm[m.reg] = r;
            return 1;
        }
        case 0x6C: /* PUNPCKLQDQ */
        {
            X86_XMM b; decode_modrm(c, seg_base, addr16, &m); get_xmm_rm(c, &m, &b);
            c->xmm[m.reg].u64[1] = b.u64[0];
            return 1;
        }
        case 0x71: /* PSRLW/PSRAW/PSLLW imm8 */
        case 0x72: /* PSRLD/PSRAD/PSLLD imm8 */
        case 0x73: /* PSRLQ/PSRLDQ/PSLLQ/PSLLDQ imm8 */
        {
            decode_modrm(c, seg_base, addr16, &m);
            uint8_t imm = fetch8(c);
            X86_XMM *x = &c->xmm[m.rm];
            if (op == 0x71)
            {
                for (int i = 0; i < 8; i++)
                {
                    if (m.reg == 2) x->u16[i] = (imm >= 16) ? 0 : (uint16_t)(x->u16[i] >> imm);
                    else if (m.reg == 4) x->s16[i] = (imm >= 16) ? (x->s16[i] < 0 ? -1 : 0) : (int16_t)(x->s16[i] >> imm);
                    else if (m.reg == 6) x->u16[i] = (imm >= 16) ? 0 : (uint16_t)(x->u16[i] << imm);
                }
            }
            else if (op == 0x72)
            {
                for (int i = 0; i < 4; i++)
                {
                    if (m.reg == 2) x->u32[i] = (imm >= 32) ? 0 : (x->u32[i] >> imm);
                    else if (m.reg == 4) x->s32[i] = (imm >= 32) ? (x->s32[i] < 0 ? -1 : 0) : (x->s32[i] >> imm);
                    else if (m.reg == 6) x->u32[i] = (imm >= 32) ? 0 : (x->u32[i] << imm);
                }
            }
            else
            {
                if (m.reg == 2) { for (int i = 0; i < 2; i++) x->u64[i] = (imm >= 64) ? 0 : (x->u64[i] >> imm); }
                else if (m.reg == 6) { for (int i = 0; i < 2; i++) x->u64[i] = (imm >= 64) ? 0 : (x->u64[i] << imm); }
                else if (m.reg == 3) { X86_XMM r; memset(&r, 0, 16); if (imm < 16) memcpy(r.u8, x->u8 + imm, 16 - imm); *x = r; }
                else if (m.reg == 7) { X86_XMM r; memset(&r, 0, 16); if (imm < 16) memcpy(r.u8 + imm, x->u8, 16 - imm); *x = r; }
            }
            return 1;
        }
        case 0xFC: /* PADDB */
        {
            X86_XMM b; decode_modrm(c, seg_base, addr16, &m); get_xmm_rm(c, &m, &b);
            for (int i = 0; i < 16; i++) c->xmm[m.reg].u8[i] += b.u8[i];
            return 1;
        }
        case 0xFD: /* PADDW */
        {
            X86_XMM b; decode_modrm(c, seg_base, addr16, &m); get_xmm_rm(c, &m, &b);
            for (int i = 0; i < 8; i++) c->xmm[m.reg].u16[i] += b.u16[i];
            return 1;
        }
        case 0xFE: /* PADDD */
        {
            X86_XMM b; decode_modrm(c, seg_base, addr16, &m); get_xmm_rm(c, &m, &b);
            for (int i = 0; i < 4; i++) c->xmm[m.reg].u32[i] += b.u32[i];
            return 1;
        }
        case 0xD4: /* PADDQ */
        {
            X86_XMM b; decode_modrm(c, seg_base, addr16, &m); get_xmm_rm(c, &m, &b);
            for (int i = 0; i < 2; i++) c->xmm[m.reg].u64[i] += b.u64[i];
            return 1;
        }
        case 0xF8: /* PSUBB */
        {
            X86_XMM b; decode_modrm(c, seg_base, addr16, &m); get_xmm_rm(c, &m, &b);
            for (int i = 0; i < 16; i++) c->xmm[m.reg].u8[i] -= b.u8[i];
            return 1;
        }
        case 0xF9: /* PSUBW */
        {
            X86_XMM b; decode_modrm(c, seg_base, addr16, &m); get_xmm_rm(c, &m, &b);
            for (int i = 0; i < 8; i++) c->xmm[m.reg].u16[i] -= b.u16[i];
            return 1;
        }
        case 0xFA: /* PSUBD */
        {
            X86_XMM b; decode_modrm(c, seg_base, addr16, &m); get_xmm_rm(c, &m, &b);
            for (int i = 0; i < 4; i++) c->xmm[m.reg].u32[i] -= b.u32[i];
            return 1;
        }
        case 0xFB: /* PSUBQ */
        {
            X86_XMM b; decode_modrm(c, seg_base, addr16, &m); get_xmm_rm(c, &m, &b);
            for (int i = 0; i < 2; i++) c->xmm[m.reg].u64[i] -= b.u64[i];
            return 1;
        }
        case 0x77: /* EMMS */
            c->fpu_tw = 0xFFFFu;
            return 1;
    }

    return 0;
}

void x86_cpu_run(X86_CPU *c, X86_EXIT_INFO *ex)
{
    for (;;)
    {
        if (c->jit_ctx && !(c->eflags & X86_TF))
        {
            if (wow64x86_jit_try_exec(c))
                continue;
        }

        c->cur_eip = c->eip;
        c->hist_eip[c->hist_idx & 7] = c->eip;
        c->hist_idx++;
        c->insn_count++;

        int op16 = 0, addr16 = 0, rep = 0, lock = 0;
        uint32_t seg_base = 0;
        int tf_before = (c->eflags & X86_TF) != 0;
        uint8_t op;

        /* Decode prefixes */
        for (;;)
        {
            op = fetch8(c);
            switch (op)
            {
                case 0x26: case 0x2E: case 0x36: case 0x3E: case 0x65:
                    seg_base = 0; continue;
                case 0x64:
                    seg_base = c->fs_base; continue;
                case 0x66:
                    op16 = 1; continue;
                case 0x67:
                    addr16 = 1; continue;
                case 0xF0:
                    lock = 1; continue;
                case 0xF2:
                case 0xF3:
                    rep = op; continue;
                default:
                    break;
            }
            break;
        }

        int bits = op16 ? 16 : 32;
        MODRM m;

        /* 0x00..0x3F: Standard ALU ops */
        if ((op & 0xC0u) == 0x00u && (op & 7u) < 6u)
        {
            int alu = (op >> 3) & 7u;
            int kind = op & 7u;
            if (kind == 0) /* ALU r/m8, r8 */
            {
                decode_modrm(c, seg_base, addr16, &m);
                uint32_t a = get_rm(c, &m, 8);
                uint32_t b = get_r8(c, m.reg);
                uint32_t r = alu_op(c, alu, a, b, 8);
                if (alu != 7) set_rm(c, &m, r, 8);
            }
            else if (kind == 1) /* ALU r/m, r */
            {
                decode_modrm(c, seg_base, addr16, &m);
                uint32_t a = get_rm(c, &m, bits);
                uint32_t b = get_reg(c, m.reg, bits);
                uint32_t r = alu_op(c, alu, a, b, bits);
                if (alu != 7) set_rm(c, &m, r, bits);
            }
            else if (kind == 2) /* ALU r8, r/m8 */
            {
                decode_modrm(c, seg_base, addr16, &m);
                uint32_t a = get_r8(c, m.reg);
                uint32_t b = get_rm(c, &m, 8);
                uint32_t r = alu_op(c, alu, a, b, 8);
                if (alu != 7) set_r8(c, m.reg, (uint8_t)r);
            }
            else if (kind == 3) /* ALU r, r/m */
            {
                decode_modrm(c, seg_base, addr16, &m);
                uint32_t a = get_reg(c, m.reg, bits);
                uint32_t b = get_rm(c, &m, bits);
                uint32_t r = alu_op(c, alu, a, b, bits);
                if (alu != 7) set_reg(c, m.reg, r, bits);
            }
            else if (kind == 4) /* ALU AL, imm8 */
            {
                uint32_t imm = fetch8(c);
                uint32_t r = alu_op(c, alu, get_r8(c, X86_REG_EAX), imm, 8);
                if (alu != 7) set_r8(c, X86_REG_EAX, (uint8_t)r);
            }
            else /* kind == 5: ALU EAX/AX, imm */
            {
                uint32_t imm = op16 ? fetch16(c) : fetch32(c);
                uint32_t r = alu_op(c, alu, get_reg(c, X86_REG_EAX, bits), imm, bits);
                if (alu != 7) set_reg(c, X86_REG_EAX, r, bits);
            }
            goto check_tf;
        }

        /* 0x40..0x47: INC r; 0x48..0x4F: DEC r */
        if ((op & 0xF0u) == 0x40u)
        {
            int reg = op & 7u;
            uint32_t saved_cf = c->eflags & X86_CF;
            uint32_t r = alu_op(c, (op & 8u) ? 5 : 0, get_reg(c, reg, bits), 1, bits);
            c->eflags = (c->eflags & ~X86_CF) | saved_cf;
            set_reg(c, reg, r, bits);
            goto check_tf;
        }

        /* 0x50..0x57: PUSH r; 0x58..0x5F: POP r */
        if ((op & 0xF0u) == 0x50u)
        {
            int reg = op & 7u;
            if ((op & 8u) == 0)
            {
                if (op16) push16(c, get_r16(c, reg));
                else push32(c, c->gpr[reg]);
            }
            else
            {
                if (op16) set_r16(c, reg, pop16(c));
                else c->gpr[reg] = pop32(c);
            }
            goto check_tf;
        }

        /* 0x70..0x7F: Jcc rel8 */
        if ((op & 0xF0u) == 0x70u)
        {
            int8_t rel = (int8_t)fetch8(c);
            if (eval_cc(c, op & 0xF))
                c->eip = (uint32_t)(c->eip + (int32_t)rel);
            goto check_tf;
        }

        /* 0x90..0x97: NOP / XCHG EAX, r */
        if ((op & 0xF8u) == 0x90u)
        {
            int reg = op & 7u;
            if (reg != 0)
            {
                uint32_t t = get_reg(c, X86_REG_EAX, bits);
                set_reg(c, X86_REG_EAX, get_reg(c, reg, bits), bits);
                set_reg(c, reg, t, bits);
            }
            goto check_tf;
        }

        /* 0xB0..0xB7: MOV r8, imm8; 0xB8..0xBF: MOV r, imm */
        if ((op & 0xF8u) == 0xB0u)
        {
            set_r8(c, op & 7u, fetch8(c));
            goto check_tf;
        }
        if ((op & 0xF8u) == 0xB8u)
        {
            set_reg(c, op & 7u, op16 ? fetch16(c) : fetch32(c), bits);
            goto check_tf;
        }

        /* 0xD8..0xDF: x87 FPU */
        if ((op & 0xF8u) == 0xD8u)
        {
            if (!exec_x87(c, op, seg_base, addr16))
            {
                ex->reason = X86_EXIT_UD;
                return;
            }
            goto check_tf;
        }

        switch (op)
        {
            case 0x0F:
            {
                int rc = exec_0f(c, op16, addr16, rep, lock, seg_base, ex);
                if (rc < 0) return;
                if (rc == 0) { ex->reason = X86_EXIT_UD; return; }
                break;
            }

            case 0x06: case 0x0E: case 0x16: case 0x1E: /* PUSH ES/CS/SS/DS */
                push32(c, (op == 0x0E) ? X86_SEG_CS : X86_SEG_DS);
                break;
            case 0x07: case 0x17: case 0x1F: /* POP ES/SS/DS */
                (void)pop32(c);
                break;

            case 0x60: /* PUSHAD */
            {
                uint32_t sp = c->gpr[X86_REG_ESP];
                push32(c, c->gpr[X86_REG_EAX]);
                push32(c, c->gpr[X86_REG_ECX]);
                push32(c, c->gpr[X86_REG_EDX]);
                push32(c, c->gpr[X86_REG_EBX]);
                push32(c, sp);
                push32(c, c->gpr[X86_REG_EBP]);
                push32(c, c->gpr[X86_REG_ESI]);
                push32(c, c->gpr[X86_REG_EDI]);
                break;
            }
            case 0x61: /* POPAD */
                c->gpr[X86_REG_EDI] = pop32(c);
                c->gpr[X86_REG_ESI] = pop32(c);
                c->gpr[X86_REG_EBP] = pop32(c);
                (void)pop32(c); /* skip ESP */
                c->gpr[X86_REG_EBX] = pop32(c);
                c->gpr[X86_REG_EDX] = pop32(c);
                c->gpr[X86_REG_ECX] = pop32(c);
                c->gpr[X86_REG_EAX] = pop32(c);
                break;

            case 0x68: /* PUSH imm32/16 */
                if (op16) push16(c, fetch16(c));
                else push32(c, fetch32(c));
                break;

            case 0x6A: /* PUSH imm8 (sign-extended) */
            {
                int32_t v = (int8_t)fetch8(c);
                if (op16) push16(c, (uint16_t)v);
                else push32(c, (uint32_t)v);
                break;
            }

            case 0x69: /* IMUL r, r/m, imm */
            case 0x6B: /* IMUL r, r/m, imm8 */
            {
                decode_modrm(c, seg_base, addr16, &m);
                int32_t imm = (op == 0x6B) ? (int32_t)(int8_t)fetch8(c)
                            : (op16 ? (int32_t)(int16_t)fetch16(c) : (int32_t)fetch32(c));
                if (op16)
                {
                    int32_t prod = (int32_t)(int16_t)get_rm(c, &m, 16) * imm;
                    set_r16(c, m.reg, (uint16_t)prod);
                    int ov = (prod != (int16_t)prod);
                    c->eflags = (c->eflags & ~(X86_CF | X86_OF)) | (ov ? (X86_CF | X86_OF) : 0);
                }
                else
                {
                    int64_t prod = (int64_t)(int32_t)get_rm(c, &m, 32) * (int64_t)imm;
                    c->gpr[m.reg] = (uint32_t)prod;
                    int ov = (prod != (int32_t)prod);
                    c->eflags = (c->eflags & ~(X86_CF | X86_OF)) | (ov ? (X86_CF | X86_OF) : 0);
                }
                break;
            }

            case 0x80: /* Group 1 r/m8, imm8 */
            case 0x82:
            {
                decode_modrm(c, seg_base, addr16, &m);
                uint32_t imm = fetch8(c);
                uint32_t r = alu_op(c, m.reg, get_rm(c, &m, 8), imm, 8);
                if (m.reg != 7) set_rm(c, &m, r, 8);
                break;
            }
            case 0x81: /* Group 1 r/m, imm */
            case 0x83: /* Group 1 r/m, sign-ext imm8 */
            {
                decode_modrm(c, seg_base, addr16, &m);
                uint32_t imm = (op == 0x83) ? (uint32_t)(int32_t)(int8_t)fetch8(c)
                             : (op16 ? fetch16(c) : fetch32(c));
                uint32_t r = alu_op(c, m.reg, get_rm(c, &m, bits), imm, bits);
                if (m.reg != 7) set_rm(c, &m, r, bits);
                break;
            }

            case 0x84: /* TEST r/m8, r8 */
                decode_modrm(c, seg_base, addr16, &m);
                alu_op(c, 4, get_rm(c, &m, 8), get_r8(c, m.reg), 8);
                break;
            case 0x85: /* TEST r/m, r */
                decode_modrm(c, seg_base, addr16, &m);
                alu_op(c, 4, get_rm(c, &m, bits), get_reg(c, m.reg, bits), bits);
                break;

            case 0x86: /* XCHG r/m8, r8 */
            {
                decode_modrm(c, seg_base, addr16, &m);
                uint8_t src = get_r8(c, m.reg);
                uint8_t dst;
                if (m.mod != 3)
                    dst = __atomic_exchange_n((uint8_t *)(uintptr_t)m.ea, src, __ATOMIC_SEQ_CST);
                else
                {
                    dst = (uint8_t)get_rm(c, &m, 8);
                    set_rm(c, &m, src, 8);
                }
                set_r8(c, m.reg, dst);
                break;
            }
            case 0x87: /* XCHG r/m, r */
            {
                decode_modrm(c, seg_base, addr16, &m);
                uint32_t src = get_reg(c, m.reg, bits);
                uint32_t dst;
                if (m.mod != 3 && bits == 32 && (m.ea & 3u) == 0)
                    dst = __atomic_exchange_n((uint32_t *)(uintptr_t)m.ea, src, __ATOMIC_SEQ_CST);
                else
                {
                    dst = get_rm(c, &m, bits);
                    set_rm(c, &m, src, bits);
                }
                set_reg(c, m.reg, dst, bits);
                break;
            }

            case 0x88: /* MOV r/m8, r8 */
                decode_modrm(c, seg_base, addr16, &m);
                set_rm(c, &m, get_r8(c, m.reg), 8);
                break;
            case 0x89: /* MOV r/m, r */
                decode_modrm(c, seg_base, addr16, &m);
                set_rm(c, &m, get_reg(c, m.reg, bits), bits);
                break;
            case 0x8A: /* MOV r8, r/m8 */
                decode_modrm(c, seg_base, addr16, &m);
                set_r8(c, m.reg, (uint8_t)get_rm(c, &m, 8));
                break;
            case 0x8B: /* MOV r, r/m */
                decode_modrm(c, seg_base, addr16, &m);
                set_reg(c, m.reg, get_rm(c, &m, bits), bits);
                break;
            case 0x8C: /* MOV r/m16, Sreg */
                decode_modrm(c, seg_base, addr16, &m);
                set_rm(c, &m, (m.reg == 1) ? X86_SEG_CS : (m.reg == 4) ? X86_SEG_FS : X86_SEG_DS, op16 ? 16 : (m.mod == 3 ? 32 : 16));
                break;
            case 0x8E: /* MOV Sreg, r/m16 */
                decode_modrm(c, seg_base, addr16, &m);
                break;

            case 0x8D: /* LEA r, m */
                decode_modrm(c, 0, addr16, &m);
                set_reg(c, m.reg, m.ea, bits);
                break;

            case 0x8F: /* POP r/m */
                decode_modrm(c, seg_base, addr16, &m);
                if (op16) set_rm(c, &m, pop16(c), 16);
                else set_rm(c, &m, pop32(c), 32);
                break;

            case 0x98: /* CBW / CWDE */
                if (op16) set_r16(c, X86_REG_EAX, (uint16_t)(int16_t)(int8_t)get_r8(c, X86_REG_EAX));
                else c->gpr[X86_REG_EAX] = (uint32_t)(int32_t)(int16_t)get_r16(c, X86_REG_EAX);
                break;

            case 0x99: /* CWD / CDQ */
                if (op16) set_r16(c, X86_REG_EDX, (get_r16(c, X86_REG_EAX) & 0x8000u) ? 0xFFFFu : 0u);
                else c->gpr[X86_REG_EDX] = (c->gpr[X86_REG_EAX] & 0x80000000u) ? 0xFFFFFFFFu : 0u;
                break;

            case 0x9B: /* FWAIT */
                break;

            case 0x9C: /* PUSHFD / PUSHF */
                if (op16) push16(c, (uint16_t)c->eflags);
                else push32(c, c->eflags & 0x00FCFFFFu);
                break;
            case 0x9D: /* POPFD / POPF */
                if (op16) c->eflags = (c->eflags & ~0xFFFFu) | ((pop16(c) & 0x7FD5u) | 0x202u);
                else c->eflags = (pop32(c) & 0x003F7FD5u) | 0x202u;
                break;
            case 0x9E: /* SAHF */
                c->eflags = (c->eflags & ~0xD5u) | (get_r8(c, 4) & 0xD5u);
                break;
            case 0x9F: /* LAHF */
                set_r8(c, 4, (uint8_t)((c->eflags & 0xD5u) | 0x02u));
                break;

            case 0xA0: /* MOV AL, [moffs] */
                set_r8(c, X86_REG_EAX, rd8(seg_base + (addr16 ? fetch16(c) : fetch32(c))));
                break;
            case 0xA1: /* MOV EAX/AX, [moffs] */
            {
                uint32_t a = seg_base + (addr16 ? fetch16(c) : fetch32(c));
                set_reg(c, X86_REG_EAX, op16 ? rd16(a) : rd32(a), bits);
                break;
            }
            case 0xA2: /* MOV [moffs], AL */
                wr8(seg_base + (addr16 ? fetch16(c) : fetch32(c)), get_r8(c, X86_REG_EAX));
                break;
            case 0xA3: /* MOV [moffs], EAX/AX */
            {
                uint32_t a = seg_base + (addr16 ? fetch16(c) : fetch32(c));
                if (op16) wr16(a, get_r16(c, X86_REG_EAX));
                else wr32(a, c->gpr[X86_REG_EAX]);
                break;
            }

            case 0xA4: case 0xA5: /* MOVSB / MOVSW / MOVSD */
            {
                int sz = (op == 0xA4) ? 1 : (op16 ? 2 : 4);
                int32_t step = (c->eflags & X86_DF) ? -sz : sz;
                uint32_t cnt = rep ? c->gpr[X86_REG_ECX] : 1u;
                while (cnt--)
                {
                    uint32_t s = seg_base + c->gpr[X86_REG_ESI];
                    uint32_t d = c->gpr[X86_REG_EDI];
                    if (sz == 1) wr8(d, rd8(s));
                    else if (sz == 2) wr16(d, rd16(s));
                    else wr32(d, rd32(s));
                    c->gpr[X86_REG_ESI] += (uint32_t)step;
                    c->gpr[X86_REG_EDI] += (uint32_t)step;
                }
                if (rep) c->gpr[X86_REG_ECX] = 0;
                break;
            }

            case 0xA6: case 0xA7: /* CMPSB / CMPSW / CMPSD */
            {
                int sz = (op == 0xA6) ? 1 : (op16 ? 2 : 4);
                int bsz = sz * 8;
                int32_t step = (c->eflags & X86_DF) ? -sz : sz;
                uint32_t cnt = rep ? c->gpr[X86_REG_ECX] : 1u;
                while (cnt)
                {
                    uint32_t s = seg_base + c->gpr[X86_REG_ESI];
                    uint32_t d = c->gpr[X86_REG_EDI];
                    uint32_t va = (sz == 1) ? rd8(s) : (sz == 2) ? rd16(s) : rd32(s);
                    uint32_t vb = (sz == 1) ? rd8(d) : (sz == 2) ? rd16(d) : rd32(d);
                    alu_op(c, 7, va, vb, bsz);
                    c->gpr[X86_REG_ESI] += (uint32_t)step;
                    c->gpr[X86_REG_EDI] += (uint32_t)step;
                    cnt--;
                    if (rep == 0xF3 && !(c->eflags & X86_ZF)) break;
                    if (rep == 0xF2 && (c->eflags & X86_ZF)) break;
                }
                if (rep) c->gpr[X86_REG_ECX] = cnt;
                break;
            }

            case 0xA8: /* TEST AL, imm8 */
                alu_op(c, 4, get_r8(c, X86_REG_EAX), fetch8(c), 8);
                break;
            case 0xA9: /* TEST EAX/AX, imm */
                alu_op(c, 4, get_reg(c, X86_REG_EAX, bits), op16 ? fetch16(c) : fetch32(c), bits);
                break;

            case 0xAA: case 0xAB: /* STOSB / STOSW / STOSD */
            {
                int sz = (op == 0xAA) ? 1 : (op16 ? 2 : 4);
                int32_t step = (c->eflags & X86_DF) ? -sz : sz;
                uint32_t val = c->gpr[X86_REG_EAX];
                uint32_t cnt = rep ? c->gpr[X86_REG_ECX] : 1u;
                while (cnt--)
                {
                    uint32_t d = c->gpr[X86_REG_EDI];
                    if (sz == 1) wr8(d, (uint8_t)val);
                    else if (sz == 2) wr16(d, (uint16_t)val);
                    else wr32(d, val);
                    c->gpr[X86_REG_EDI] += (uint32_t)step;
                }
                if (rep) c->gpr[X86_REG_ECX] = 0;
                break;
            }

            case 0xAC: case 0xAD: /* LODSB / LODSW / LODSD */
            {
                int sz = (op == 0xAC) ? 1 : (op16 ? 2 : 4);
                int32_t step = (c->eflags & X86_DF) ? -sz : sz;
                uint32_t cnt = rep ? c->gpr[X86_REG_ECX] : 1u;
                while (cnt--)
                {
                    uint32_t s = seg_base + c->gpr[X86_REG_ESI];
                    if (sz == 1) set_r8(c, X86_REG_EAX, rd8(s));
                    else if (sz == 2) set_r16(c, X86_REG_EAX, rd16(s));
                    else c->gpr[X86_REG_EAX] = rd32(s);
                    c->gpr[X86_REG_ESI] += (uint32_t)step;
                }
                if (rep) c->gpr[X86_REG_ECX] = 0;
                break;
            }

            case 0xAE: case 0xAF: /* SCASB / SCASW / SCASD */
            {
                int sz = (op == 0xAE) ? 1 : (op16 ? 2 : 4);
                int bsz = sz * 8;
                int32_t step = (c->eflags & X86_DF) ? -sz : sz;
                uint32_t va = get_reg(c, X86_REG_EAX, bsz);
                uint32_t cnt = rep ? c->gpr[X86_REG_ECX] : 1u;
                while (cnt)
                {
                    uint32_t d = c->gpr[X86_REG_EDI];
                    uint32_t vb = (sz == 1) ? rd8(d) : (sz == 2) ? rd16(d) : rd32(d);
                    alu_op(c, 7, va, vb, bsz);
                    c->gpr[X86_REG_EDI] += (uint32_t)step;
                    cnt--;
                    if (rep == 0xF3 && !(c->eflags & X86_ZF)) break;
                    if (rep == 0xF2 && (c->eflags & X86_ZF)) break;
                }
                if (rep) c->gpr[X86_REG_ECX] = cnt;
                break;
            }

            case 0xC0: /* Shift r/m8, imm8 */
            {
                decode_modrm(c, seg_base, addr16, &m);
                uint32_t cnt = fetch8(c);
                set_rm(c, &m, shift_op(c, m.reg, get_rm(c, &m, 8), cnt, 8), 8);
                break;
            }
            case 0xC1: /* Shift r/m, imm8 */
            {
                decode_modrm(c, seg_base, addr16, &m);
                uint32_t cnt = fetch8(c);
                set_rm(c, &m, shift_op(c, m.reg, get_rm(c, &m, bits), cnt, bits), bits);
                break;
            }
            case 0xD0: /* Shift r/m8, 1 */
                decode_modrm(c, seg_base, addr16, &m);
                set_rm(c, &m, shift_op(c, m.reg, get_rm(c, &m, 8), 1, 8), 8);
                break;
            case 0xD1: /* Shift r/m, 1 */
                decode_modrm(c, seg_base, addr16, &m);
                set_rm(c, &m, shift_op(c, m.reg, get_rm(c, &m, bits), 1, bits), bits);
                break;
            case 0xD2: /* Shift r/m8, CL */
                decode_modrm(c, seg_base, addr16, &m);
                set_rm(c, &m, shift_op(c, m.reg, get_rm(c, &m, 8), c->gpr[X86_REG_ECX], 8), 8);
                break;
            case 0xD3: /* Shift r/m, CL */
                decode_modrm(c, seg_base, addr16, &m);
                set_rm(c, &m, shift_op(c, m.reg, get_rm(c, &m, bits), c->gpr[X86_REG_ECX], bits), bits);
                break;

            case 0xC2: /* RET imm16 */
            {
                uint16_t imm = fetch16(c);
                c->eip = pop32(c);
                c->gpr[X86_REG_ESP] += imm;
                break;
            }
            case 0xC3: /* RET */
                c->eip = pop32(c);
                break;

            case 0xC6: /* MOV r/m8, imm8 */
                decode_modrm(c, seg_base, addr16, &m);
                set_rm(c, &m, fetch8(c), 8);
                break;
            case 0xC7: /* MOV r/m, imm */
                decode_modrm(c, seg_base, addr16, &m);
                set_rm(c, &m, op16 ? fetch16(c) : fetch32(c), bits);
                break;

            case 0xC8: /* ENTER imm16, imm8 */
            {
                uint16_t alloc_sz = fetch16(c);
                uint8_t nest = fetch8(c) & 31u;
                push32(c, c->gpr[X86_REG_EBP]);
                uint32_t frame = c->gpr[X86_REG_ESP];
                if (nest > 0)
                {
                    for (uint8_t i = 1; i < nest; i++)
                    {
                        c->gpr[X86_REG_EBP] -= 4;
                        push32(c, rd32(c->gpr[X86_REG_EBP]));
                    }
                    push32(c, frame);
                }
                c->gpr[X86_REG_EBP] = frame;
                c->gpr[X86_REG_ESP] -= alloc_sz;
                break;
            }
            case 0xC9: /* LEAVE */
                c->gpr[X86_REG_ESP] = c->gpr[X86_REG_EBP];
                c->gpr[X86_REG_EBP] = pop32(c);
                break;

            case 0xCC: /* INT3 */
                ex->reason = X86_EXIT_INT3;
                ex->next_eip = c->eip;
                return;

            case 0xCD: /* INT imm8 */
            {
                uint8_t vec = fetch8(c);
                if (vec == 0x80 && c->cur_eip == c->bop_addr)
                {
                    ex->reason = X86_EXIT_SYSCALL;
                    ex->next_eip = c->eip;
                    return;
                }
                ex->reason = X86_EXIT_INT;
                ex->vector = vec;
                ex->next_eip = c->eip;
                return;
            }

            case 0xCE: /* INTO */
                if (c->eflags & X86_OF) { ex->reason = X86_EXIT_OVERFLOW; ex->next_eip = c->eip; return; }
                break;

            case 0xD7: /* XLATB */
                set_r8(c, X86_REG_EAX, rd8(seg_base + c->gpr[X86_REG_EBX] + get_r8(c, X86_REG_EAX)));
                break;

            case 0xE0: /* LOOPNE */
            case 0xE1: /* LOOPE */
            case 0xE2: /* LOOP */
            {
                int8_t rel = (int8_t)fetch8(c);
                c->gpr[X86_REG_ECX]--;
                int take = (c->gpr[X86_REG_ECX] != 0);
                if (op == 0xE0) take = take && !(c->eflags & X86_ZF);
                else if (op == 0xE1) take = take && (c->eflags & X86_ZF);
                if (take) c->eip = (uint32_t)(c->eip + (int32_t)rel);
                break;
            }
            case 0xE3: /* JECXZ */
            {
                int8_t rel = (int8_t)fetch8(c);
                if (c->gpr[X86_REG_ECX] == 0)
                    c->eip = (uint32_t)(c->eip + (int32_t)rel);
                break;
            }

            case 0xE8: /* CALL rel32/16 */
            {
                int32_t rel = op16 ? (int32_t)(int16_t)fetch16(c) : (int32_t)fetch32(c);
                push32(c, c->eip);
                c->eip = (uint32_t)(c->eip + rel);
                break;
            }
            case 0xE9: /* JMP rel32/16 */
            {
                int32_t rel = op16 ? (int32_t)(int16_t)fetch16(c) : (int32_t)fetch32(c);
                c->eip = (uint32_t)(c->eip + rel);
                break;
            }
            case 0xEB: /* JMP rel8 */
            {
                int8_t rel = (int8_t)fetch8(c);
                c->eip = (uint32_t)(c->eip + (int32_t)rel);
                break;
            }

            case 0xF5: c->eflags ^= X86_CF; break; /* CMC */
            case 0xF8: c->eflags &= ~X86_CF; break; /* CLC */
            case 0xF9: c->eflags |= X86_CF; break;  /* STC */
            case 0xFC: c->eflags &= ~X86_DF; break; /* CLD */
            case 0xFD: c->eflags |= X86_DF; break;  /* STD */

            case 0xF6: /* Group 3 (8-bit) */
            {
                decode_modrm(c, seg_base, addr16, &m);
                uint8_t v = (uint8_t)get_rm(c, &m, 8);
                switch (m.reg)
                {
                    case 0: case 1: alu_op(c, 4, v, fetch8(c), 8); break; /* TEST */
                    case 2: set_rm(c, &m, ~v, 8); break;                  /* NOT */
                    case 3: set_rm(c, &m, alu_op(c, 5, 0, v, 8), 8); break; /* NEG */
                    case 4: /* MUL */
                    {
                        uint16_t prod = (uint16_t)get_r8(c, X86_REG_EAX) * (uint16_t)v;
                        set_r16(c, X86_REG_EAX, prod);
                        int ov = (prod >> 8) != 0;
                        c->eflags = (c->eflags & ~(X86_CF | X86_OF)) | (ov ? (X86_CF | X86_OF) : 0);
                        break;
                    }
                    case 5: /* IMUL */
                    {
                        int16_t prod = (int16_t)(int8_t)get_r8(c, X86_REG_EAX) * (int16_t)(int8_t)v;
                        set_r16(c, X86_REG_EAX, (uint16_t)prod);
                        int ov = (prod != (int8_t)prod);
                        c->eflags = (c->eflags & ~(X86_CF | X86_OF)) | (ov ? (X86_CF | X86_OF) : 0);
                        break;
                    }
                    case 6: /* DIV */
                    {
                        if (v == 0) { ex->reason = X86_EXIT_DIV0; return; }
                        uint16_t num = get_r16(c, X86_REG_EAX);
                        uint16_t q = num / v, rem = num % v;
                        if (q > 0xFFu) { ex->reason = X86_EXIT_DIV0; return; }
                        set_r8(c, X86_REG_EAX, (uint8_t)q);
                        set_r8(c, 4, (uint8_t)rem);
                        break;
                    }
                    case 7: /* IDIV */
                    {
                        int8_t d = (int8_t)v;
                        if (d == 0) { ex->reason = X86_EXIT_DIV0; return; }
                        int16_t num = (int16_t)get_r16(c, X86_REG_EAX);
                        int16_t q = num / d, rem = num % d;
                        if (q < -128 || q > 127) { ex->reason = X86_EXIT_DIV0; return; }
                        set_r8(c, X86_REG_EAX, (uint8_t)q);
                        set_r8(c, 4, (uint8_t)rem);
                        break;
                    }
                }
                break;
            }

            case 0xF7: /* Group 3 (16/32-bit) */
            {
                decode_modrm(c, seg_base, addr16, &m);
                uint32_t v = get_rm(c, &m, bits);
                switch (m.reg)
                {
                    case 0: case 1: alu_op(c, 4, v, op16 ? fetch16(c) : fetch32(c), bits); break;
                    case 2: set_rm(c, &m, ~v, bits); break;
                    case 3: set_rm(c, &m, alu_op(c, 5, 0, v, bits), bits); break;
                    case 4: /* MUL */
                        if (op16)
                        {
                            uint32_t prod = (uint32_t)get_r16(c, X86_REG_EAX) * v;
                            set_r16(c, X86_REG_EAX, (uint16_t)prod);
                            set_r16(c, X86_REG_EDX, (uint16_t)(prod >> 16));
                            int ov = (prod >> 16) != 0;
                            c->eflags = (c->eflags & ~(X86_CF | X86_OF)) | (ov ? (X86_CF | X86_OF) : 0);
                        }
                        else
                        {
                            uint64_t prod = (uint64_t)c->gpr[X86_REG_EAX] * (uint64_t)v;
                            c->gpr[X86_REG_EAX] = (uint32_t)prod;
                            c->gpr[X86_REG_EDX] = (uint32_t)(prod >> 32);
                            int ov = (prod >> 32) != 0;
                            c->eflags = (c->eflags & ~(X86_CF | X86_OF)) | (ov ? (X86_CF | X86_OF) : 0);
                        }
                        break;
                    case 5: /* IMUL */
                        if (op16)
                        {
                            int32_t prod = (int32_t)(int16_t)get_r16(c, X86_REG_EAX) * (int32_t)(int16_t)v;
                            set_r16(c, X86_REG_EAX, (uint16_t)prod);
                            set_r16(c, X86_REG_EDX, (uint16_t)(prod >> 16));
                            int ov = (prod != (int16_t)prod);
                            c->eflags = (c->eflags & ~(X86_CF | X86_OF)) | (ov ? (X86_CF | X86_OF) : 0);
                        }
                        else
                        {
                            int64_t prod = (int64_t)(int32_t)c->gpr[X86_REG_EAX] * (int64_t)(int32_t)v;
                            c->gpr[X86_REG_EAX] = (uint32_t)prod;
                            c->gpr[X86_REG_EDX] = (uint32_t)(prod >> 32);
                            int ov = (prod != (int32_t)prod);
                            c->eflags = (c->eflags & ~(X86_CF | X86_OF)) | (ov ? (X86_CF | X86_OF) : 0);
                        }
                        break;
                    case 6: /* DIV */
                        if (v == 0) { ex->reason = X86_EXIT_DIV0; return; }
                        if (op16)
                        {
                            uint32_t num = ((uint32_t)get_r16(c, X86_REG_EDX) << 16) | get_r16(c, X86_REG_EAX);
                            uint32_t q = num / v, rem = num % v;
                            if (q > 0xFFFFu) { ex->reason = X86_EXIT_DIV0; return; }
                            set_r16(c, X86_REG_EAX, (uint16_t)q);
                            set_r16(c, X86_REG_EDX, (uint16_t)rem);
                        }
                        else
                        {
                            uint64_t num = ((uint64_t)c->gpr[X86_REG_EDX] << 32) | c->gpr[X86_REG_EAX];
                            uint64_t q = num / v, rem = num % v;
                            if (q > 0xFFFFFFFFULL) { ex->reason = X86_EXIT_DIV0; return; }
                            c->gpr[X86_REG_EAX] = (uint32_t)q;
                            c->gpr[X86_REG_EDX] = (uint32_t)rem;
                        }
                        break;
                    case 7: /* IDIV */
                        if (v == 0) { ex->reason = X86_EXIT_DIV0; return; }
                        if (op16)
                        {
                            int32_t num = (int32_t)(((uint32_t)get_r16(c, X86_REG_EDX) << 16) | get_r16(c, X86_REG_EAX));
                            int16_t d = (int16_t)v;
                            if (num == INT32_MIN && d == -1) { ex->reason = X86_EXIT_DIV0; return; }
                            int32_t q = num / d, rem = num % d;
                            if (q < -32768 || q > 32767) { ex->reason = X86_EXIT_DIV0; return; }
                            set_r16(c, X86_REG_EAX, (uint16_t)q);
                            set_r16(c, X86_REG_EDX, (uint16_t)rem);
                        }
                        else
                        {
                            int64_t num = (int64_t)(((uint64_t)c->gpr[X86_REG_EDX] << 32) | c->gpr[X86_REG_EAX]);
                            int32_t d = (int32_t)v;
                            if (num == INT64_MIN && d == -1) { ex->reason = X86_EXIT_DIV0; return; }
                            int64_t q = num / d, rem = num % d;
                            if (q < INT32_MIN || q > INT32_MAX) { ex->reason = X86_EXIT_DIV0; return; }
                            c->gpr[X86_REG_EAX] = (uint32_t)q;
                            c->gpr[X86_REG_EDX] = (uint32_t)rem;
                        }
                        break;
                }
                break;
            }

            case 0xFE: /* Group 4 (INC/DEC r/m8) */
            {
                decode_modrm(c, seg_base, addr16, &m);
                if (m.reg == 0 || m.reg == 1)
                {
                    uint32_t saved_cf = c->eflags & X86_CF;
                    uint32_t r = alu_op(c, (m.reg == 1) ? 5 : 0, get_rm(c, &m, 8), 1, 8);
                    c->eflags = (c->eflags & ~X86_CF) | saved_cf;
                    set_rm(c, &m, r, 8);
                }
                else { ex->reason = X86_EXIT_UD; return; }
                break;
            }

            case 0xFF: /* Group 5 (INC/DEC/CALL/JMP/PUSH) */
            {
                decode_modrm(c, seg_base, addr16, &m);
                switch (m.reg)
                {
                    case 0: /* INC r/m */
                    case 1: /* DEC r/m */
                    {
                        uint32_t saved_cf = c->eflags & X86_CF;
                        uint32_t r;
                        if (lock && m.mod != 3 && bits == 32 && (m.ea & 3u) == 0)
                        {
                            uint32_t delta = (m.reg == 0) ? 1u : 0xFFFFFFFFu;
                            uint32_t old = __atomic_fetch_add((uint32_t *)(uintptr_t)m.ea, delta, __ATOMIC_SEQ_CST);
                            r = alu_op(c, (m.reg == 1) ? 5 : 0, old, 1, 32);
                        }
                        else
                        {
                            r = alu_op(c, (m.reg == 1) ? 5 : 0, get_rm(c, &m, bits), 1, bits);
                            set_rm(c, &m, r, bits);
                        }
                        c->eflags = (c->eflags & ~X86_CF) | saved_cf;
                        break;
                    }
                    case 2: /* CALL r/m32 */
                    {
                        uint32_t target = get_rm(c, &m, bits);
                        push32(c, c->eip);
                        c->eip = target;
                        break;
                    }
                    case 4: /* JMP r/m32 */
                        c->eip = get_rm(c, &m, bits);
                        break;
                    case 6: /* PUSH r/m */
                        if (op16) push16(c, (uint16_t)get_rm(c, &m, 16));
                        else push32(c, get_rm(c, &m, 32));
                        break;
                    default:
                        ex->reason = X86_EXIT_UD;
                        return;
                }
                break;
            }

            default:
                ex->reason = X86_EXIT_UD;
                return;
        }

    check_tf:
        if (tf_before)
        {
            ex->reason = X86_EXIT_SINGLESTEP;
            ex->next_eip = c->eip;
            return;
        }
    }
}
