/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Allocation interposition for the production reg sources
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef REG_INSTRUMENTED_H
#define REG_INSTRUMENTED_H

/* Compile-contract normalization for embedding the production translation
   units: the production target compiles without the legacy unsized swprintf
   prototype and with ARRAY_SIZE visible.  Force-include runs before every
   other header, so undefining here reproduces the production contract even
   when the surrounding build system defines the legacy variant globally. */
#ifdef _CRT_NON_CONFORMING_SWPRINTFS
#undef _CRT_NON_CONFORMING_SWPRINTFS
#endif
#ifndef ARRAY_SIZE
#define ARRAY_SIZE(x) (sizeof(x) / sizeof((x)[0]))
#endif

#include "regalloc.h"

#define malloc RegTrackMalloc
#define calloc RegTrackCalloc
#define realloc RegTrackRealloc
#define free RegTrackFree

/* The production code receives a caller-owned malloc copy from what is
   lntcmd's CmdLoadString at runtime and releases it through free(); the
   interposition routes the call to the driver's exact reproduction of that
   allocation shape (lntcmd.dll is host-locked and cannot load off-LiberNT,
   see ownership.c), so the ledger sees the same allocation/free pairing. */
#define CmdLoadString RegTestCmdLoadString

/* Keep the production entry point available to the test under its own name. */
#define wmain reg_wmain

#endif
