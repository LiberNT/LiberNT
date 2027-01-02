/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Where i386 changes stacks: thread switches, DPCs, callouts and V86 mode
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <asm.inc>
#include <ks386.inc>

EXTERN @KiSwapContextEntry@8:PROC
EXTERN @KiSwapContextExit@8:PROC
EXTERN @KiRetireDpcList@4:PROC
EXTERN @KiRunStackCallout@4:PROC
EXTERN @KiEnterV86Mode@4:PROC
EXTERN @KiExitV86Mode@4:PROC
EXTERN _KeI386FxsrPresent:DWORD

/* KSWITCHFRAME without its return address: the exception list and the APC bypass */
#define SWITCH_STATE_LENGTH 8

/* What KiEnterV86Mode builds on: a callout frame, a trap frame and the FPU state, with room to align them */
#define V86_ENTRY_LENGTH (12 + 16 + KTRAP_FRAME_LENGTH + NPX_FRAME_LENGTH)

#define CR0_PG_BIT  31
#define CR4_PSE_BIT 4

.code

/*
 * BOOLEAN FASTCALL KiSwapContext(KIRQL WaitIrql, PKTHREAD OldThread)
 *
 * The old thread sleeps with a switch frame on top of its stack. A thread that
 * is switched to returns to the address in its frame: here when it slept in
 * this routine, KiThreadStartup when it never ran.
 */
PUBLIC @KiSwapContext@8
@KiSwapContext@8:
    push ebx
    push esi
    push edi
    push ebp

    /* A thread is aligned, so the IRQL travels in the low bits of its address */
    or dl, cl
    PUSH_OFFSET ThreadRunsAgain
    sub esp, SWITCH_STATE_LENGTH
    mov ecx, esp
    jmp @KiSwapContextEntry@8

ThreadRunsAgain:
    pop ebp
    pop edi
    pop esi
    pop ebx
    ret

/* VOID FASTCALL KiSwitchThreads(PKTHREAD OldThread, PVOID NewThreadStack) */
PUBLIC @KiSwitchThreads@8
@KiSwitchThreads@8:
    mov esp, edx
#if DBG
    /* Lets a debugger walk the stack of the new thread from here on */
    mov ebp, [edx + SWITCH_STATE_LENGTH + 4]
#endif
    call @KiSwapContextExit@8
    lea esp, [esp + SWITCH_STATE_LENGTH]
    ret

/* VOID FASTCALL KiRetireDpcListInDpcStack(PKPRCB Prcb, PVOID DpcStack). The old stack pointer waits on the new stack. */
PUBLIC @KiRetireDpcListInDpcStack@8
@KiRetireDpcListInDpcStack@8:
    xchg esp, edx
    push edx
    call @KiRetireDpcList@4
    pop esp
    ret

/* VOID FASTCALL KiCallOnKernelStack(PVOID Context, PVOID StackTop) */
PUBLIC @KiCallOnKernelStack@8
@KiCallOnKernelStack@8:
    xchg esp, edx
    push edx
    call @KiRunStackCallout@4
    pop esp
    ret

/*
 * VOID NTAPI Ki386EnableCurrentLargePage(ULONG_PTR StartAddress, ULONG Cr3)
 *
 * Large pages can only be turned on with paging off, so this part of the code
 * runs from an identity map: StartAddress is where Cr3 maps this routine.
 */
PUBLIC _Ki386EnableCurrentLargePage@8
_Ki386EnableCurrentLargePage@8:
    mov edx, [esp + 8]
    mov ecx, offset InIdentityMap
    sub ecx, offset _Ki386EnableCurrentLargePage@8
    add ecx, [esp + 4]

    pushfd
    push ebx
    cli
    mov ebx, cr3
    mov cr3, edx
    jmp ecx

InIdentityMap:
    mov edx, cr0
    btr edx, CR0_PG_BIT
    mov cr0, edx
    jmp PagingIsOff

PagingIsOff:
    mov eax, cr4
    bts eax, CR4_PSE_BIT
    mov cr4, eax
    bts edx, CR0_PG_BIT
    mov cr0, edx

    mov ecx, offset InKernelMap
    jmp ecx

InKernelMap:
    mov cr3, ebx
    pop ebx
    popfd
    ret 8

/* VOID NTAPI Ki386SetupAndExitToV86Mode(PTEB VdmTeb): comes back through Ki386BiosCallReturnAddress */
PUBLIC _Ki386SetupAndExitToV86Mode@4
_Ki386SetupAndExitToV86Mode@4:
    pushad
    lea ecx, [esp - V86_ENTRY_LENGTH]
    mov esp, ecx
    call @KiEnterV86Mode@4
    int 3

/* VOID FASTCALL Ki386BiosCallReturnAddress(PKTRAP_FRAME TrapFrame) */
PUBLIC @Ki386BiosCallReturnAddress@4
@Ki386BiosCallReturnAddress@4:
    call @KiExitV86Mode@4
    lea esp, [eax + V86_ENTRY_LENGTH]
    popad
    ret 4

/*
 * VOID FASTCALL Ke386LoadFpuState(PFX_SAVE_AREA SaveArea)
 *
 * KiNpxHandler knows the older of the two loads by its label.
 */
PUBLIC @Ke386LoadFpuState@4
PUBLIC _FrRestore
@Ke386LoadFpuState@4:
    cmp dword ptr [_KeI386FxsrPresent], 0
    je _FrRestore
    fxrstor [ecx]
    ret

_FrRestore:
    frstor [ecx]
    ret

END
