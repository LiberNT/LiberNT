/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Native Alpha64 runtime-function table views
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct AlphaRuntimeFunction
{
    uint64_t BeginAddress;
    uint64_t EndAddress;
    uint64_t ExceptionHandler;
    uint64_t HandlerData;
    uint64_t PrologEndAddress;
} AlphaRuntimeFunction;

typedef struct AlphaRuntimeView
{
    uintptr_t ImageBase;
    size_t ImageSize;
    const AlphaRuntimeFunction *Entries;
    size_t Count;
} AlphaRuntimeView;

typedef enum AlphaRuntimeStatus
{
    AlphaRuntimeSuccess,
    AlphaRuntimeInvalidArgument,
    AlphaRuntimeBadImage,
    AlphaRuntimeNotFound
} AlphaRuntimeStatus;

#ifdef __cplusplus
static_assert(sizeof(AlphaRuntimeFunction) == 40, "SDK Alpha64 function record");
extern "C" {
#else
_Static_assert(sizeof(AlphaRuntimeFunction) == 40, "SDK Alpha64 function record");
#endif

AlphaRuntimeStatus AlphaRuntimeInitialize(const void *Image, size_t MappedBytes, AlphaRuntimeView *View);
AlphaRuntimeStatus AlphaRuntimeLookup(const AlphaRuntimeView *View, uintptr_t ControlPc,
                                      const AlphaRuntimeFunction **Entry);

#ifdef __cplusplus
}
#endif
