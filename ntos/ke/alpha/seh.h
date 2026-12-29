/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private native Alpha frame and scoped-handler contracts
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once
#include <reactos/alpha/runtime.h>
#include <xdk/alpha/ketypes.h>
#include "seh-format.h"

#define ALPHA_SEH_MAX_FRAMES 32
#define ALPHA_SEH_MAX_SCOPES 32

typedef struct AlphaUnwindRecord
{
    uint64_t Magic, Function, FrameBytes, SaveOffset, SaveMask, FrameRegister;
} AlphaUnwindRecord;

typedef struct AlphaPcStateRecord
{
    uint64_t Magic, Function, Begin, End;
} AlphaPcStateRecord;

typedef struct AlphaSehScope
{
    uint64_t Begin, End, Callback, Target;
} AlphaSehScope;

typedef struct AlphaSehScopeHeader
{
    uint64_t Magic, Count;
} AlphaSehScopeHeader;

ALPHA_STATIC_ASSERT(sizeof(AlphaPcStateRecord) == 32 && sizeof(AlphaUnwindRecord) == 48 && sizeof(AlphaSehScope) == 32 &&
    sizeof(AlphaSehScopeHeader) == 16, "private native compiler/runtime record widths");

typedef struct AlphaSehFault
{
    uint64_t Address, Parameters[3];
    uint32_t Code, Flags;
} AlphaSehFault;

typedef int (*AlphaSehRead)(void *, uintptr_t, void *, size_t);
typedef long (*AlphaSehInvoke)(void *, uintptr_t, const AlphaSehFault *, uintptr_t, int);
typedef struct AlphaSehOps
{
    AlphaSehRead Read;
    AlphaSehInvoke Invoke;
    void *Context;
} AlphaSehOps;

struct AlphaSehFrame;
typedef int (*AlphaSehResolveScopes)(void *, const struct AlphaSehFrame *, AlphaSehScope *, size_t *);
typedef int (*AlphaSehResolveCallback)(void *, uint64_t, uint64_t *);

typedef struct AlphaSehImage
{
    AlphaRuntimeView Image;
    const AlphaUnwindRecord *Records;
    const AlphaPcStateRecord *PcStates;
    size_t PcStateCount;
    size_t RecordCount, SectionOffset, SectionCount;
    uint64_t Gp;
} AlphaSehImage;

typedef struct AlphaSehThread
{
    uint64_t StackLow, StackHigh;
    AlphaSehOps Ops;
    AlphaSehResolveScopes ResolveScopes;
    AlphaSehResolveCallback ResolveCallback;
    void *ResolverContext;
    const CONTEXT *FaultContext;
    int (*CommitUnwind)(void *, const CONTEXT *);
} AlphaSehThread;

typedef struct AlphaSehEnvironment
{
    AlphaRuntimeView Image;
    const AlphaUnwindRecord *Records;
    const AlphaPcStateRecord *PcStates;
    size_t PcStateCount;
    size_t RecordCount, SectionOffset, SectionCount;
    uint64_t Gp, StackLow, StackHigh;
    AlphaSehOps Ops;
    AlphaSehResolveScopes ResolveScopes;
    AlphaSehResolveCallback ResolveCallback;
    void *ResolverContext;
    const CONTEXT *FaultContext;
    int (*CommitUnwind)(void *, const CONTEXT *);
} AlphaSehEnvironment;

typedef struct AlphaSehFrame
{
    const AlphaRuntimeFunction *Function;
    const AlphaUnwindRecord *Unwind;
    uint64_t Base, Pc;
} AlphaSehFrame;

typedef struct AlphaSehDecision
{
    uint64_t Target;
    int Action;
} AlphaSehDecision;

typedef enum AlphaSehStatus
{
    AlphaSehSuccess, AlphaSehUnhandled, AlphaSehUnsupported,
    AlphaSehBadImage, AlphaSehBadStack, AlphaSehInvalidArgument,
    AlphaSehContinue
} AlphaSehStatus;

#define ALPHA_SEH_FUNCTION(Name) __attribute__((noinline, noclone, alpha_seh("AlphaSehPersonality", #Name "_scope")))

#ifdef __cplusplus
extern "C" {
#endif
AlphaSehStatus AlphaSehInitialize(const void *, size_t, uint64_t, uint64_t, uint64_t,
                                  const AlphaSehOps *, AlphaSehEnvironment *);
AlphaSehStatus AlphaSehImageInitialize(const void *, size_t, uint64_t, AlphaSehImage *);
AlphaSehStatus AlphaSehImageFromHeader(const void *, size_t, AlphaSehImage *);
AlphaSehStatus AlphaSehVirtualUnwind(const AlphaSehEnvironment *, const CONTEXT *,
                                     AlphaSehFrame *, CONTEXT *);
AlphaSehStatus AlphaSehPersonality(const AlphaSehEnvironment *, const AlphaSehFrame *,
                                  const AlphaSehFault *, int, uint64_t, AlphaSehDecision *);
AlphaSehStatus AlphaSehDispatch(const AlphaSehEnvironment *, const AlphaSehFault *,
                               const CONTEXT *, CONTEXT *);
AlphaSehStatus AlphaSehDispatchImages(const AlphaSehEnvironment *const *, size_t,
                                     const AlphaSehFault *, const CONTEXT *, CONTEXT *);
int AlphaSehImagesValid(const AlphaSehEnvironment *const *, size_t);
int AlphaSehModulesValid(const AlphaSehImage *const *, size_t);
AlphaSehStatus AlphaSehDispatchModules(const AlphaSehImage *const *, size_t,
                                      const AlphaSehThread *, const AlphaSehFault *, const CONTEXT *, CONTEXT *);
AlphaSehEnvironment *KiAlphaGetSehEnvironment(void);
int KiAlphaActivateSehEnvironment(AlphaSehEnvironment *);
struct AlphaSehLease;
struct AlphaTrapStack;
struct _KTRAP_FRAME;
int KiAlphaActivateSehContext(AlphaSehEnvironment *, const struct AlphaSehLease *,
                             struct AlphaTrapStack *, struct AlphaTrapStack *);
typedef int32_t (*AlphaMemoryFaultResolver)(void *, uint64_t, unsigned);
typedef int (*AlphaExceptionDispatchHook)(struct _KTRAP_FRAME *, AlphaSehEnvironment *, const struct AlphaSehLease *);
int KiAlphaSetMemoryFaultResolver(AlphaMemoryFaultResolver, void *);
AlphaMemoryFaultResolver KiAlphaGetMemoryFaultResolver(void **);
const struct AlphaSehLease *KiAlphaGetSehImages(void);
int KiAlphaSetExceptionDispatchHook(AlphaExceptionDispatchHook);
int AlphaSehMemoryAccess(const AlphaSehEnvironment *, const CONTEXT *, uint64_t, unsigned);
unsigned KiAlphaTrapDepth(void);
#ifdef __cplusplus
}
#endif
