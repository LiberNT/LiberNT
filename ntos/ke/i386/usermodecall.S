/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Calls from the i386 kernel to user mode, and the move to a larger stack
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <asm.inc>
#include <ks386.inc>

EXTERN @KiUserModeCallout@4:PROC
EXTERN @KiMoveActiveStack@12:PROC

/* KCALLOUT_FRAME up to the return address. ke/i386/stackmove.c checks these. */
#define CALLOUT_EDI    12
#define CALLOUT_ESI    16
#define CALLOUT_EBX    20
#define CALLOUT_EBP    24
#define CALLOUT_RETURN 28

/* The trap frame and FPU state the callback starts with, and room to align them */
#define CALLOUT_ENTRY_LENGTH (16 + KTRAP_FRAME_LENGTH + NPX_FRAME_LENGTH)

.code

/* NTSTATUS NTAPI KiCallUserMode(PVOID *OutputBuffer, PULONG OutputLength) */
PUBLIC _KiCallUserMode@8
_KiCallUserMode@8:
    lea ecx, [esp - CALLOUT_RETURN]
    lea esp, [ecx - CALLOUT_ENTRY_LENGTH]
    mov [ecx + CALLOUT_EBP], ebp
    mov [ecx + CALLOUT_EBX], ebx
    mov [ecx + CALLOUT_ESI], esi
    mov [ecx + CALLOUT_EDI], edi
    call @KiUserModeCallout@4

    /* It only returns when user mode was never entered */
    lea ecx, [esp + CALLOUT_ENTRY_LENGTH + CALLOUT_EDI]
    mov edx, eax

/*
 * VOID FASTCALL KiCallbackReturn(PVOID SavedRegisters, NTSTATUS Status)
 *
 * Returns from KiCallUserMode. SavedRegisters points at Edi in its frame.
 */
PUBLIC @KiCallbackReturn@8
@KiCallbackReturn@8:
    mov eax, edx
    mov edi, [ecx]
    mov esi, [ecx + CALLOUT_ESI - CALLOUT_EDI]
    mov ebx, [ecx + CALLOUT_EBX - CALLOUT_EDI]
    mov ebp, [ecx + CALLOUT_EBP - CALLOUT_EDI]
    /* Last: an interrupt may overwrite everything below the stack pointer */
    lea esp, [ecx + CALLOUT_RETURN - CALLOUT_EDI]
    ret 8

/*
 * PVOID NTAPI KeSwitchKernelStack(PVOID StackBase, PVOID StackLimit)
 *
 * Goes on in the copy of the current stack and returns the base of the old one.
 */
PUBLIC _KeSwitchKernelStack@8
_KeSwitchKernelStack@8:
    mov eax, esp
    mov ecx, [esp + 4]
    mov edx, [esp + 8]
    push eax
    call @KiMoveActiveStack@12

    add ebp, eax
    add esp, eax
    sti

    neg eax
    add eax, [esp + 4]
    ret 8

END
