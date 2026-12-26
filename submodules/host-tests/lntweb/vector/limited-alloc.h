/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Allocation functions that fail when the test asks for it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdlib.h>

void *LimitedAlloc(void *Old, size_t Size, int Clear);

#define malloc(Size) LimitedAlloc(NULL, Size, 0)
#define calloc(Count, Size) LimitedAlloc(NULL, (Count) * (Size), 1)
#define realloc(Old, Size) LimitedAlloc(Old, Size, 0)
