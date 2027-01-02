/*
 * PROJECT:     LiberNT WoW64 x86-32 CPU JIT Interface (Multi-Arch)
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Architecture-neutral JIT hook interface for wow64x86.dll
 *              (Alpha64 EV67, ARM64 NEON, AMD64 x86-64, and RISC-V 64 RVA20/RVV 1.0).
 */

#ifndef _WOW64X86_JIT_H_
#define _WOW64X86_JIT_H_

#pragma once

#include "x86_cpu.h"

#ifdef __cplusplus
extern "C" {
#endif

VOID    Wow64X86JitProcessInit(VOID);
VOID    Wow64X86JitThreadInit(X86_CPU *Cpu);
VOID    Wow64X86JitThreadDestroy(X86_CPU *Cpu);

/* Returns non-zero if a compiled Tier 1/2 block executed, 0 to fall back to x86_interp.c */
int     wow64x86_jit_try_exec(X86_CPU *Cpu);

/* Precise SEH recovery when a hardware fault occurs inside the JIT arena */
BOOLEAN Wow64X86JitRecoverFault(X86_CPU *Cpu, PEXCEPTION_POINTERS Ptrs);

/* Cross-thread SMP invalidation hooks called from BTCpuNotify* / BTCpuFlushInstructionCache* */
VOID    Wow64X86JitNotifyInvalidateRange(PVOID Address, SIZE_T Size);
VOID    Wow64X86JitNotifyInvalidateAll(VOID);

VOID    Wow64X86JitLogStats(X86_CPU *Cpu);

#ifdef __cplusplus
}
#endif

#endif /* _WOW64X86_JIT_H_ */
