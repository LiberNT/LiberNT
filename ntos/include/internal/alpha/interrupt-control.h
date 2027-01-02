/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Bind raw masking ownership to private processor-local state
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once
#include <ndk/ketypes.h>

#ifdef __cplusplus
extern "C" {
#endif

ULONG_PTR NTAPI KiAlphaReadHardwareCpu(VOID);
DECLSPEC_NORETURN VOID NTAPI KiAlphaInterruptControlFailure(NTSTATUS Status);
NTSTATUS NTAPI KiAlphaCheckInterruptControlRegistration(VOID);
NTSTATUS NTAPI KiAlphaRegisterInterruptControl(PKPCR Pcr);
NTSTATUS NTAPI KiAlphaConfigureInterruptPolicy(const ULONG_PTR *IplByIrql);
NTSTATUS NTAPI KiAlphaReleaseBootInterruptMask(VOID);
NTSTATUS NTAPI KiAlphaBeginInterruptScope(PULONG_PTR Token);
NTSTATUS NTAPI KiAlphaEndInterruptScope(ULONG_PTR Token);
NTSTATUS NTAPI KiAlphaQueryLogicalIrql(PKIRQL Irql);
NTSTATUS NTAPI KiAlphaPrepareIrqlFailure(VOID);
NTSTATUS NTAPI KiAlphaCheckBootThreadSwitch(VOID);
NTSTATUS NTAPI KiAlphaCheckThreadSwitch(VOID);
NTSTATUS NTAPI KiAlphaBeginThreadSwitch(VOID);
NTSTATUS NTAPI KiAlphaCheckActiveThreadSwitch(VOID);
NTSTATUS NTAPI KiAlphaFinishThreadSwitch(VOID);
NTSTATUS NTAPI KiAlphaCheckUserReturn(ULONG_PTR PriorIpl);
NTSTATUS NTAPI KiAlphaChangeLogicalIrql(KIRQL NewIrql, BOOLEAN Raise, PKIRQL OldIrql);

typedef BOOLEAN (NTAPI *PKI_ALPHA_INTERRUPT_ROUTINE)(PKTRAP_FRAME Frame, PVOID Context);
NTSTATUS NTAPI KiAlphaRegisterInterruptRoutine(ULONG Class, KIRQL Irql, ULONG_PTR Ipl,
    PKI_ALPHA_INTERRUPT_ROUTINE Routine, PVOID Context);
int NTAPI KiAlphaDispatchInterrupt(PKTRAP_FRAME Frame, ULONG_PTR EntryIpl, PVOID Context);
int KiAlphaSetInterruptHandler(int (*Handler)(PKTRAP_FRAME, ULONG_PTR, PVOID), PVOID Context);

#ifdef __cplusplus
}
#endif
