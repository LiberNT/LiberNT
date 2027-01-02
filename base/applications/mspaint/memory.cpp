/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Memory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "memory.h"

#if DBG
long AllocationsLeft = NeverFail;
long LiveBlocks;
long Refusals;
bool RefuseOnce;
#endif

namespace Paint
{

static bool Refused(size_t count, size_t size)
{
    if (!count || !size || count > (size_t)-1 / size)
        return true;
#if DBG
    if (AllocationsLeft > 0)
        AllocationsLeft--;
    if (!AllocationsLeft)
    {
        Refusals++;
        if (RefuseOnce)
            AllocationsLeft = NeverFail;
        return true;
    }
#endif
    return false;
}

void *Allocate(size_t count, size_t size)
{
    void *block = Refused(count, size) ? NULL : calloc(count, size);

#if DBG
    LiveBlocks += block != NULL;
#endif
    return block;
}

void *Regrow(void *old, size_t count, size_t size)
{
    void *block = Refused(count, size) ? NULL : realloc(old, count * size);

#if DBG
    LiveBlocks += block && !old;
#endif
    return block;
}

void Free(void *memory)
{
#if DBG
    LiveBlocks -= memory != NULL;
#endif
    free(memory);
}

}
