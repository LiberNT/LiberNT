/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private native Alpha service-entry ownership and routing
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once
#include <ntifs.h>
#include <ndk/ketypes.h>

typedef int (*AlphaServiceHandler)(PKTRAP_FRAME, void *);
typedef void (*AlphaUserApcHook)(PKTRAP_FRAME);

#ifdef __cplusplus
extern "C" {
#endif
int NTAPI KiAlphaSetServiceHandler(AlphaServiceHandler, void *);
int NTAPI KiAlphaSetUserApcHook(AlphaUserApcHook);
void NTAPI KiAlphaDeliverPendingUserApcs(PKTRAP_FRAME);
int NTAPI KiAlphaServiceFrameActive(PKTHREAD, PKTRAP_FRAME);
int NTAPI KiAlphaMarkContinuePending(void);
int NTAPI KiAlphaConsumeContinuePending(PKTRAP_FRAME);
int NTAPI KiAlphaEnterZwMode(PKTHREAD, KPROCESSOR_MODE *);
int NTAPI KiAlphaLeaveZwMode(PKTHREAD, KPROCESSOR_MODE);
int NTAPI KiAlphaSystemServiceHandler(PKTRAP_FRAME, void *);
int NTAPI KiAlphaInstallSystemServiceHandler(void);
int NTAPI KiAlphaEnableExceptionDispatch(void);
NTSTATUS NTAPI KiAlphaCopyFromUser(PVOID, const VOID *, SIZE_T);
NTSTATUS NTAPI KiAlphaCopyToUser(PVOID, const VOID *, SIZE_T);
NTSTATUS NTAPI KiAlphaInitializeUserApc(PKEXCEPTION_FRAME, PKTRAP_FRAME, PKNORMAL_ROUTINE, PVOID, PVOID, PVOID);
DECLSPEC_NORETURN VOID NTAPI KiAlphaRaiseStatus(NTSTATUS);
#ifdef __cplusplus
}
#endif
