/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private ownership of resident Alpha trap chains
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once
#include <ntifs.h>
#include <ndk/ketypes.h>

enum
{
    AlphaServiceNormal = 0,
    AlphaServiceEntered = 1,
    AlphaServiceLeaving = 2
};

typedef struct AlphaTrapEntry
{
    PKTRAP_FRAME Frame, PreviousThreadFrame;
    ULONG Kind;
    KPROCESSOR_MODE Mode, PreviousMode;
    BOOLEAN Published, ContinuePending;
    UCHAR ServiceState;
} AlphaTrapEntry;

typedef struct AlphaTrapStack
{
    PKTHREAD Owner;
    uint64_t Low, High;
    unsigned Depth, ZwDepth;
    AlphaTrapEntry Entries[32];
} AlphaTrapStack;

#ifdef __cplusplus
extern "C" {
#endif
int KiAlphaSelectTrapStack(AlphaTrapStack *, AlphaTrapStack *);
int KiAlphaTrapStackBound(const AlphaTrapStack *);
int KiAlphaTrapStackValid(const AlphaTrapStack *);
#ifdef __cplusplus
}
#endif
