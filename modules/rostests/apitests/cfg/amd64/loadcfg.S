/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     AMD64 load configuration with Control Flow Guard metadata for the CFG test images
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

    .text
    .balign 16
guard_check_icall_local:
    ret

guard_dispatch_icall_local:
    jmp *%rax

    .section .00cfg, "dr"
    .balign 16
    .globl __guard_check_icall_fptr
__guard_check_icall_fptr:
    .quad guard_check_icall_local
    .globl __guard_dispatch_icall_fptr
__guard_dispatch_icall_fptr:
    .quad guard_dispatch_icall_local

    .data
    .balign 8
image_security_cookie:
    .quad 0x00002B992DDFA232

    .section .rdata, "dr"
    .globl _load_config_used
    .balign 16
_load_config_used:
    .long load_config_end - _load_config_used
    .long 0
    .short 0
    .short 0
    .long 0
    .long 0
    .long 0
    .quad 0
    .quad 0
    .quad 0
    .quad 0
    .quad 0
    .quad 0
    .long 0
    .short 0
    .short 0
    .quad 0
    .quad image_security_cookie
    .quad 0
    .quad 0
    .quad __guard_check_icall_fptr
    .quad __guard_dispatch_icall_fptr
    .quad __guard_fids_table
    .quad __guard_fids_count
    .long __guard_flags
    .short 0
    .short 0
    .long 0
    .long 0
    .quad __guard_iat_table
    .quad __guard_iat_count
    .quad __guard_longjmp_table
    .quad __guard_longjmp_count
    .quad 0
    .quad 0
    .quad 0
    .quad 0
    .long 0
    .short 0
    .short 0
    .quad 0
    .long 0
    .long 0
    .quad 0
    .quad 0
    .quad __guard_eh_cont_table
    .quad __guard_eh_cont_count
    .quad 0
    .quad 0
    .quad 0
    .quad 0
    .quad 0
load_config_end:
