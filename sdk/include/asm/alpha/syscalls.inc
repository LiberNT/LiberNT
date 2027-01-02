/*
 * PROJECT:     LiberNT Native Runtime
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Native Alpha64 user service veneers for the OSF PAL interface
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#ifndef _M_ALPHA64
#error Alpha syscall veneers require the native Alpha64 ABI
#endif

#define SYSCALLS_GNU_AS_STUBS

    SyscallId = 0

    .macro STUB_U Name, ArgCount
    .if (SyscallId < 0) || (SyscallId > 32767)
    .error "Alpha syscall number exceeds the supported unsigned immediate range"
    .endif
    .if \ArgCount < 0
    .error "Alpha syscall argument count must be nonnegative"
    .endif
    .text
    .p2align 2
    .globl Nt\Name
    .globl Zw\Name
Nt\Name:
Zw\Name:
    lda $0, SyscallId($31)
    call_pal 0x83
    ret $31, ($26), 1
.Lalpha_service_end_\@:
    .section .pdata,"dr"
    .p2align 3
    .quad Nt\Name, .Lalpha_service_end_\@, 0, 0, Nt\Name
    .text
    SyscallId = SyscallId + 1
    .endm

    .macro STUB_WRAP Name, ArgCount
    STUB_U \Name, \ArgCount
    .endm

    .macro STUB_K Name, ArgCount
#ifndef _NTOSKRNL_
    .error "Alpha kernel Zw wrappers require kernel compilation"
#else
    .if (\ArgCount < 0) || (\ArgCount > 31)
    .error "Alpha kernel Zw argument count exceeds the supported ABI range"
    .endif
    .text
    .p2align 2
    .globl Zw\Name
Zw\Name:
    ldgp $29, 0($27)
    lda $0, Nt\Name
    lda $1, \ArgCount($31)
    lda $27, KiAlphaZwSystemService
    jmp $31, ($27), KiAlphaZwSystemService
.Lalpha_zw_end_\@:
    .section .pdata,"dr"
    .p2align 3
    .quad Zw\Name, .Lalpha_zw_end_\@, 0, 0, Zw\Name
    .section .aunwind,"dr"
    .p2align 3
    .quad 0x31574e5541505841, Zw\Name, 0, 0, 0, 30
    .text
    SyscallId = SyscallId + 1
#endif
    .endm
