/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the WDK headers ask of the compiler for amd64, before they define their base types
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define _VCRT_X86_INTRINSICS 1
#define _VCRT_AMD64_INTRINSICS 1
#include <immintrin.h>
