/*
 * PROJECT:     LiberNT Alpha64 Unified x86 DBT Library (sdk/lib/x86jit)
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tier 2 Optimizing Superblock/Trace JIT Pass:
 *              - Zero-malloc 512-node flat SSA micro-IR (X86IR_NODE)
 *              - Pass 1: Backward Dead-Flag Elimination (DFE)
 *              - Pass 2: 32-bit zapnot 0x0F Coalescing
 *              - Pass 3: Loop-Invariant Code Motion (LICM) for SWAR/MVI masks
 *              - Alpha64 EV67 optimizing backend
 */

#ifndef _X86JIT_TIER2_H_
#define _X86JIT_TIER2_H_

#pragma once

#include "x86jit_alpha64.h"

#ifdef __cplusplus
extern "C" {
#endif

#define X86JIT_T2_THRESHOLD 256U
#define X86IR_MAX_NODES     512U

/* Compile a hot MODE_PM32 loop/block via Tier 2 IR + DFE + zapnot coalescing + LICM.
 * Replaces HashTable[h].NativeCode atomically (mb + imb) on success.
 * Returns TRUE if promoted to Tier 2. */
BOOL X86JitTier2PromoteBlock32(PX86JIT_ENGINE Engine,
                               ULONG CsBase,
                               ULONG StartEip,
                               ULONG *OutAlphaInsns,
                               ULONG *OutDeadFlagsElim,
                               ULONG *OutZapsElim);

#ifdef __cplusplus
}
#endif

#endif /* _X86JIT_TIER2_H_ */
