/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Paint memory with a planned failure
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "image.h"
#include "memory.h"

#include <stdlib.h>

long AllocationsLeft = NeverFail;
long LiveBlocks;
long Refusals;
bool RefuseOnce;

namespace Paint
{

static bool
Refused(size_t Count, size_t Size)
{
    if (Size && Count > (size_t)-1 / Size)
        return true;
    if (AllocationsLeft > 0)
        AllocationsLeft--;
    if (AllocationsLeft != 0)
        return false;
    Refusals++;
    if (RefuseOnce)
        AllocationsLeft = NeverFail;
    return true;
}

void *
Allocate(size_t count, size_t size)
{
    void *Block = Refused(count, size) ? NULL : calloc(count ? count : 1, size ? size : 1);

    LiveBlocks += Block != NULL;
    return Block;
}

void *
Regrow(void *old, size_t count, size_t size)
{
    void *Block = Refused(count, size) ? NULL : realloc(old, count * size);

    LiveBlocks += Block && !old;
    return Block;
}

void
Free(void *memory)
{
    LiveBlocks -= memory != NULL;
    free(memory);
}

}
