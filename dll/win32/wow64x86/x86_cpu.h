/*
 * PROJECT:     LiberNT WoW64 x86-32 CPU backend for Alpha64
 * LICENSE:     LGPL-2.1-or-later
 * PURPOSE:     Portable x86-32 CPU state and interpreter interface
 */

#ifndef _WOW64X86_CPU_H_
#define _WOW64X86_CPU_H_

#include <stdint.h>

#define X86_REG_EAX 0
#define X86_REG_ECX 1
#define X86_REG_EDX 2
#define X86_REG_EBX 3
#define X86_REG_ESP 4
#define X86_REG_EBP 5
#define X86_REG_ESI 6
#define X86_REG_EDI 7

#define X86_CF (1u << 0)
#define X86_PF (1u << 2)
#define X86_AF (1u << 4)
#define X86_ZF (1u << 6)
#define X86_SF (1u << 7)
#define X86_TF (1u << 8)
#define X86_IF (1u << 9)
#define X86_DF (1u << 10)
#define X86_OF (1u << 11)
#define X86_ID (1u << 21)

#define X86_SEG_CS 0x23
#define X86_SEG_DS 0x2B
#define X86_SEG_FS 0x53

typedef union _X86_XMM
{
    uint8_t  u8[16];
    int8_t   s8[16];
    uint16_t u16[8];
    int16_t  s16[8];
    uint32_t u32[4];
    int32_t  s32[4];
    uint64_t u64[2];
    int64_t  s64[2];
    float    f32[4];
    double   f64[2];
} X86_XMM;

typedef struct _X86_CPU
{
    uint32_t gpr[8];
    uint32_t eip;
    uint32_t eflags;
    uint32_t fs_base;
    uint32_t bop_addr;

    /* x87 FPU state */
    double   st[8];
    uint16_t fpu_cw;
    uint16_t fpu_sw;
    uint16_t fpu_tw; /* 2 bits per reg: 11 = empty, 00 = valid */
    uint8_t  fpu_top;
    uint8_t  _pad0;

    /* SSE / SSE2 state */
    X86_XMM  xmm[8];
    uint32_t mxcsr;

    /* Last instruction start EIP (for precise exception reporting) */
    uint32_t cur_eip;
    uint32_t hist_eip[8];
    uint32_t hist_idx;
    uint64_t insn_count;
    void    *jit_ctx;
} X86_CPU;

/* Step return codes */
#define X86_EXIT_OK          0
#define X86_EXIT_SYSCALL     1
#define X86_EXIT_INT3        2
#define X86_EXIT_INT         3
#define X86_EXIT_SINGLESTEP  4
#define X86_EXIT_UD          5
#define X86_EXIT_DIV0        6
#define X86_EXIT_OVERFLOW    7
#define X86_EXIT_BOUND       8

typedef struct _X86_EXIT_INFO
{
    int      reason;
    uint32_t vector;    /* for X86_EXIT_INT */
    uint32_t next_eip;  /* EIP after trapping instruction */
} X86_EXIT_INFO;

void x86_cpu_init(X86_CPU *cpu, uint32_t fs_base, uint32_t bop_addr);
void x86_cpu_run(X86_CPU *cpu, X86_EXIT_INFO *exit_info);
void x86_cpuid_query(uint32_t leaf, uint32_t subleaf, uint32_t out[4]);
int  wow64x86_jit_try_exec(X86_CPU *cpu);

#endif /* _WOW64X86_CPU_H_ */
