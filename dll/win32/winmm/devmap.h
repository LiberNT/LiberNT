/*
 * PROJECT:     LiberNT Multimedia API
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Move the default device to the front of a wave device map
 * COPYRIGHT:   Copyright 2011 Andrew Eikum for CodeWeavers
 *              Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#include <assert.h>

typedef const WCHAR *(*WINMM_DEVMAP_ID)(const void *entry);

static inline BOOL WINMM_DevMapSameId(const WCHAR *a, const WCHAR *b)
{
    while (*a && *a == *b)
    {
        a++;
        b++;
    }
    return *a == *b;
}

static inline BOOL WINMM_DevMapSetDefault(void **map, UINT count, const WCHAR *default_id, WINMM_DEVMAP_ID id_of)
{
    void *prev;
    UINT i;

    assert(id_of != NULL);
    if (!count || !default_id)
        return FALSE;
    assert(map != NULL);

    prev = map[0];
    for (i = 0; i < count; ++i)
    {
        void *tmp;

        if (WINMM_DevMapSameId(id_of(map[i]), default_id))
        {
            map[0] = map[i];
            map[i] = prev;
            return TRUE;
        }

        tmp = map[i];
        map[i] = prev;
        prev = tmp;
    }

    map[0] = prev;
    return FALSE;
}
