/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Let a test refuse the memory the lwIP core asks for
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stddef.h>

void *WfpTestMalloc(size_t Size);
#define mem_clib_malloc WfpTestMalloc
