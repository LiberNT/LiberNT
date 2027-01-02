/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <ntifs.h>
#include <ndk/ketypes.h>
#include <reactos/alpha/handoff.h>
#ifdef __cplusplus
extern "C" {
#endif
VOID NTAPI KeInitializeProcess(PKPROCESS,KPRIORITY,const KAFFINITY *,PULONG_PTR,BOOLEAN);
VOID NTAPI KeInitializeThread(PKPROCESS,PKTHREAD,PKSYSTEM_ROUTINE,PKSTART_ROUTINE,PVOID,PCONTEXT,PVOID,PVOID);
DECLSPEC_NORETURN VOID NTAPI KiAlphaInitialStackFailure(VOID);
NTSTATUS NTAPI KiAlphaInitializeKernelObjects(PKPCR,PKPROCESS,PKTHREAD,PLOADER_PARAMETER_BLOCK,
    const AlphaStartupState *,ULONG_PTR,ULONG_PTR);
NTSTATUS NTAPI KiAlphaInitializeValidatedObjects(const AlphaValidatedBoot *);
struct _MI_ALPHA_PLATFORM;
enum AlphaStartupError KiAlphaPrepareKernelMemory(uint64_t,uint64_t,const AlphaStartupOps *,
    const struct _MI_ALPHA_PLATFORM *,AlphaValidatedBoot *,AlphaStartupReport *);
enum AlphaStartupError KiAlphaStartKernel(uint64_t,uint64_t,const AlphaStartupOps *,
    const struct _MI_ALPHA_PLATFORM *,AlphaStartupReport *);
#ifdef __cplusplus
}
#endif
