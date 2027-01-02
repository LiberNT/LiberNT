/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Allocation tracking for the reg.exe query ownership test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef REGALLOC_H
#define REGALLOC_H

#include <windows.h>

void *RegTrackMalloc(SIZE_T Size);
void *RegTrackCalloc(SIZE_T Count, SIZE_T Size);
void *RegTrackRealloc(void *Memory, SIZE_T Size);
void RegTrackFree(void *Memory);

void RegTrackReset(void);
UINT RegTrackCount(void);
UINT RegTrackFreeCount(void);
UINT RegTrackActiveCount(void);
UINT RegTrackInvalidFrees(void);
UINT RegTrackDoubleFrees(void);
UINT RegTrackOverflows(void);

#endif
