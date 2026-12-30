/*
 * PROJECT:     LiberNT AMD64 emulation host (Alpha64)
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Alpha64 syscall, native invoke, and guest run trampolines
 */

        .text
        .set noreorder

/*
 * ULONG_PTR EmuInvokeSystemService(ULONG Service, PULONG_PTR Arguments)
 *   $16 = Service
 *   $17 = Arguments (up to 32 qwords: [0..5] -> $16..$21, [6..31] -> 0($30)..200($30))
 */
        .globl EmuInvokeSystemService
        .align 4
EmuInvokeSystemService:
        lda     $30, -240($30)
        stq     $26, 224($30)
        stq     $29, 232($30)

        mov     $16, $0         /* syscall number in $0 */
        mov     $17, $1         /* base of Arguments[] */

        /* Copy Arguments[6..31] -> 0($30)..200($30) */
        lda     $2, 48($1)
        mov     $30, $3
        lda     $4, 26($31)
.Lsys_loop:
        ldq     $5, 0($2)
        stq     $5, 0($3)
        lda     $2, 8($2)
        lda     $3, 8($3)
        subq    $4, 1, $4
        bne     $4, .Lsys_loop

        /* Load Arguments[0..5] -> $16..$21 */
        ldq     $16, 0($1)
        ldq     $17, 8($1)
        ldq     $18, 16($1)
        ldq     $19, 24($1)
        ldq     $20, 32($1)
        ldq     $21, 40($1)

        call_pal 0x83

        ldq     $26, 224($30)
        ldq     $29, 232($30)
        lda     $30, 240($30)
        ret     $31, ($26), 1

/*
 * ULONG64 EmuInvokeNative(PVOID Function, const ULONG64 *Registers,
 *                         const ULONG64 *Stack, ULONG StackCount)
 *   $16 = Function
 *   $17 = Registers[8] (first 6 -> $16..$21; [6..7] -> stack slots 0..1)
 *   $18 = Stack[StackCount]
 *   $19 = StackCount
 */
        .globl EmuInvokeNative
        .align 4
EmuInvokeNative:
        ldgp    $29, 0($27)
        lda     $30, -32($30)
        stq     $26, 0($30)
        stq     $15, 8($30)
        stq     $29, 16($30)
        mov     $30, $15

        /* Allocate aligned stack space for (StackCount + 2) qwords */
        addq    $19, 3, $1
        bic     $1, 1, $1
        s8addq  $1, $31, $1
        subq    $30, $1, $30

        /* Copy Stack[0..StackCount-1] -> 16($30)... */
        mov     $31, $2
.Lnat_loop:
        cmpult  $2, $19, $3
        beq     $3, .Lnat_done
        s8addq  $2, $18, $4
        ldq     $5, 0($4)
        s8addq  $2, $30, $4
        stq     $5, 16($4)
        addq    $2, 1, $2
        br      $31, .Lnat_loop

.Lnat_done:
        /* Registers[6..7] -> 0($30), 8($30) */
        ldq     $4, 48($17)
        stq     $4, 0($30)
        ldq     $4, 56($17)
        stq     $4, 8($30)

        mov     $16, $27
        mov     $17, $1
        ldq     $16, 0($1)
        ldq     $17, 8($1)
        ldq     $18, 16($1)
        ldq     $19, 24($1)
        ldq     $20, 32($1)
        ldq     $21, 40($1)
        jsr     $26, ($27), 0
        ldgp    $29, 0($26)

        mov     $15, $30
        ldq     $26, 0($30)
        ldq     $15, 8($30)
        ldq     $29, 16($30)
        lda     $30, 32($30)
        ret     $31, ($26), 1

/*
 * DECLSPEC_NORETURN VOID EmuRunGuest(PEMU_CPU Cpu, PULONG64 RunFrame, ULONG64 EmulatorSp)
 *   $16 = Cpu
 *   $17 = RunFrame
 *   $18 = EmulatorSp (optional)
 */
        .globl EmuRunGuest
        .align 4
EmuRunGuest:
        ldgp    $29, 0($27)
        lda     $30, -96($30)
        stq     $26, 0($30)
        stq     $9,  8($30)
        stq     $10, 16($30)
        stq     $11, 24($30)
        stq     $12, 32($30)
        stq     $13, 40($30)
        stq     $14, 48($30)
        stq     $15, 56($30)
        stq     $29, 64($30)
        stq     $30, 0($17)
        beq     $18, .Lrun_go
        mov     $18, $30
.Lrun_go:
        lda     $27, EmuCoreRun
        jsr     $26, ($27), 0
        call_pal 0x80

/*
 * VOID EmuEnterBoundary(PEMU_BOUNDARY Boundary)
 * Simple Alpha64 boundary wrapper for standalone amd64host mode.
 */
        .globl EmuEnterBoundary
        .align 4
EmuEnterBoundary:
        ldgp    $29, 0($27)
        lda     $30, -32($30)
        stq     $26, 0($30)
        stq     $29, 8($30)
        stq     $16, 16($30)
        lda     $27, EmuBoundaryRoutine
        jsr     $26, ($27), 0
        ldgp    $29, 0($26)
        ldq     $26, 0($30)
        ldq     $29, 8($30)
        lda     $30, 32($30)
        ret     $31, ($26), 1

        .globl EmuBoundaryResume
        .align 4
EmuBoundaryResume:
        ldgp    $29, 0($27)
        lda     $27, EmuBoundaryContinue
        jmp     $31, ($27), 0

/*
 * int Felix86NtSetJump(ULONG64 *JumpBuffer)
 *   $16 = JumpBuffer (26 qwords)
 */
        .globl Felix86NtSetJump
        .align 4
Felix86NtSetJump:
        stq     $9,   0($16)
        stq     $10,  8($16)
        stq     $11, 16($16)
        stq     $12, 24($16)
        stq     $13, 32($16)
        stq     $14, 40($16)
        stq     $15, 48($16)
        stq     $26, 56($16)
        stq     $29, 64($16)
        stq     $30, 72($16)
        stt     $f2, 80($16)
        stt     $f3, 88($16)
        stt     $f4, 96($16)
        stt     $f5, 104($16)
        stt     $f6, 112($16)
        stt     $f7, 120($16)
        stt     $f8, 128($16)
        stt     $f9, 136($16)
        mov     $31, $0
        ret     $31, ($26), 1

/*
 * DECLSPEC_NORETURN void Felix86NtLongJump(ULONG64 *JumpBuffer, int Value)
 *   $16 = JumpBuffer
 *   $17 = Value
 */
        .globl Felix86NtLongJump
        .align 4
Felix86NtLongJump:
        ldq     $9,   0($16)
        ldq     $10,  8($16)
        ldq     $11, 16($16)
        ldq     $12, 24($16)
        ldq     $13, 32($16)
        ldq     $14, 40($16)
        ldq     $15, 48($16)
        ldq     $26, 56($16)
        ldq     $29, 64($16)
        ldq     $30, 72($16)
        ldt     $f2, 80($16)
        ldt     $f3, 88($16)
        ldt     $f4, 96($16)
        ldt     $f5, 104($16)
        ldt     $f6, 112($16)
        ldt     $f7, 120($16)
        ldt     $f8, 128($16)
        ldt     $f9, 136($16)
        mov     $17, $0
        cmoveq  $0, 1, $0
        ret     $31, ($26), 1
