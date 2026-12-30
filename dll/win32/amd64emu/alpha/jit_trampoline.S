/*
 * PROJECT:     LiberNT AMD64 emulation host (Alpha64 EV67 JIT)
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Alpha64 JIT entry trampoline, inline L1 block-chaining dispatcher,
 *              and PALcode IMB helper
 */

        .text
        .set noreorder

/*
 * ULONG64 EmuJitEnter(PVOID Cpu [$16], PVOID HostPc [$17], PVOID L1Base [$18])
 *
 * Saves callee-saved registers, pins:
 *   $9  ($s0) = Cpu
 *   $10 ($s1) = L1Base (16384-entry direct-mapped cache, 16 bytes/entry)
 *   $11 ($s2) = block budget (1024 blocks before returning to C for park/epoch check)
 *
 * Chains consecutive EV67 blocks directly via the inline L1 probe without
 * returning to C. Exits to C with $0 = next guest RIP on L1 miss or budget=0.
 */
        .globl EmuJitEnter
        .align 4
EmuJitEnter:
        ldgp    $29, 0($27)
        lda     $30, -80($30)
        stq     $26, 0($30)
        stq     $29, 8($30)
        stq     $9, 16($30)
        stq     $10, 24($30)
        stq     $11, 32($30)
        stq     $12, 40($30)
        stq     $13, 48($30)
        stq     $14, 56($30)
        stq     $15, 64($30)

        mov     $16, $9         /* JIT_REG_CPU = Cpu */
        mov     $18, $10        /* JIT_REG_L1  = L1Base */
        lda     $11, 4096($31)  /* budget = 4096 blocks */
        ldq     $13, 0($9)      /* JIT_REG_RAX = Cpu->Regs.Gpr[EmuRax] */
        ldq     $14, 8($9)      /* JIT_REG_RCX = Cpu->Regs.Gpr[EmuRcx] */
        ldq     $15, 16($9)     /* JIT_REG_RDX = Cpu->Regs.Gpr[EmuRdx] */
        ldq     $12, 32($9)     /* JIT_REG_RSP = Cpu->Regs.Gpr[EmuRsp] */
        mov     $17, $27        /* $t12 = HostPc */
        jsr     $26, ($27), 0

.Ljit_dispatch:
        beq     $10, .Ljit_exit /* NULL L1 (self-test) -> exit */
        subq    $11, 1, $11
        beq     $11, .Ljit_exit /* budget exhausted -> check park/epoch in C */

        /* Hash $0 (next guest RIP): (rip ^ (rip >> 17) ^ (rip >> 31)) & 0x3FFF */
        srl     $0, 17, $1
        srl     $0, 31, $2
        xor     $0, $1, $1
        xor     $1, $2, $1
        lda     $2, 0x3FFF($31)
        and     $1, $2, $1
        sll     $1, 4, $1       /* * sizeof(EMU_JIT_L1_ENTRY) == 16 */
        addq    $10, $1, $1     /* $1 = &L1[slot] */

        ldq     $2, 0($1)       /* e->GuestRip */
        cmpeq   $2, $0, $3
        beq     $3, .Ljit_exit  /* L1 miss -> return $0 to C */

        ldq     $27, 8($1)      /* e->HostPc (0=empty, 1=negative cache) */
        cmpule  $27, 1, $3
        bne     $3, .Ljit_exit
        jsr     $26, ($27), 0
        br      $31, .Ljit_dispatch

.Ljit_exit:
        stq     $13, 0($9)      /* Spill JIT_REG_RAX */
        stq     $14, 8($9)      /* Spill JIT_REG_RCX */
        stq     $15, 16($9)     /* Spill JIT_REG_RDX */
        stq     $12, 32($9)     /* Spill JIT_REG_RSP */
        ldq     $26, 0($30)
        ldq     $29, 8($30)
        ldq     $9, 16($30)
        ldq     $10, 24($30)
        ldq     $11, 32($30)
        ldq     $12, 40($30)
        ldq     $13, 48($30)
        ldq     $14, 56($30)
        ldq     $15, 64($30)
        lda     $30, 80($30)
        ret     $31, ($26), 1

/*
 * VOID EmuJitImb(VOID)
 * Memory barrier + PALcode Instruction Memory Barrier (call_pal 0x86).
 */
        .globl EmuJitImb
        .align 4
EmuJitImb:
        mb
        call_pal 0x86
        ret     $31, ($26), 1
