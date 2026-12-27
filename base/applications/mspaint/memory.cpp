/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Memory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "image.h"

namespace Paint
{

void *Allocate(size_t count, size_t size)
{
    if (!count || !size || count > (size_t)-1 / size)
        return NULL;
    return calloc(count, size);
}

void *Regrow(void *old, size_t count, size_t size)
{
    if (!count || !size || count > (size_t)-1 / size)
        return NULL;
    return realloc(old, count * size);
}

void Free(void *memory)
{
    free(memory);
}

}
