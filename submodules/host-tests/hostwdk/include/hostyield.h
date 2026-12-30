/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Routes every spin of the included kernel source to the _mm_pause the test defines
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <ntddk.h>

void _mm_pause(void);

/* The ARM64 headers inline the instruction */
#ifdef _M_ARM64
#define YieldProcessor() _mm_pause()
#endif
