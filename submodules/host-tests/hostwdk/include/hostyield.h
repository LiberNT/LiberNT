/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Routes every spin of the included kernel source to the _mm_pause the test defines
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* The ARM64 headers inline the instruction; those of amd64 call _mm_pause, and the kernel renames their routines first */
#ifdef _M_ARM64
#include <ntddk.h>

void _mm_pause(void);
#define YieldProcessor() _mm_pause()
#endif
