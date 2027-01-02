/*
 * PROJECT:     LiberNT GDI32
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Remembers which font has the characters that the selected font lacks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include "fallback_cache.h"

static SRWLOCK fallback_lock = SRWLOCK_INIT;
static struct fallback_cache_entry fallback_cache[FALLBACK_CACHE_SIZE];
static unsigned int fallback_next;
static LONG fallback_generation = 1;

void uniscribe_fonts_changed(void)
{
    InterlockedIncrement(&fallback_generation);
}

static void copy_face(WCHAR *to, const WCHAR *from)
{
    unsigned int i;

    for (i = 0; i < LF_FACESIZE - 1 && from[i]; i++)
        to[i] = from[i];
    for (; i < LF_FACESIZE; i++)
        to[i] = 0;
}

/* The generation is read before the search, so that a font that comes during the search makes its result old */
void fallback_cache_key(struct fallback_cache_entry *key, const LOGFONTW *lf, const WCHAR *actual, int script,
                        const WCHAR *str, int count)
{
    ASSERT(count > 0);
    ASSERT(count <= FALLBACK_CACHE_CHARS);
    memset(key, 0, sizeof(*key));
    key->lf = *lf;
    copy_face(key->lf.lfFaceName, lf->lfFaceName);
    copy_face(key->actual, actual);
    memcpy(key->str, str, count * sizeof(WCHAR));
    key->script = script;
    key->count = count;
    key->generation = InterlockedCompareExchange(&fallback_generation, 0, 0);
}

static BOOL same_key(const struct fallback_cache_entry *entry, const struct fallback_cache_entry *key)
{
    return entry->count == key->count && entry->script == key->script && entry->generation == key->generation &&
           !memcmp(entry->str, key->str, sizeof(key->str)) && !memcmp(&entry->lf, &key->lf, sizeof(key->lf)) &&
           !memcmp(entry->actual, key->actual, sizeof(key->actual));
}

BOOL fallback_cache_find(struct fallback_cache_entry *key)
{
    DWORD now = GetTickCount();
    BOOL found = FALSE;
    unsigned int i;

    ASSERT(key->count > 0);
    AcquireSRWLockShared(&fallback_lock);
    for (i = 0; i < FALLBACK_CACHE_SIZE && !found; i++)
    {
        /* Another process can add or remove a font, which nothing tells this one */
        if (!same_key(&fallback_cache[i], key) || now - fallback_cache[i].time >= FALLBACK_CACHE_LIFETIME)
            continue;
        memcpy(key->face, fallback_cache[i].face, sizeof(key->face));
        found = TRUE;
    }
    ReleaseSRWLockShared(&fallback_lock);
    return found;
}

void fallback_cache_add(struct fallback_cache_entry *key, const WCHAR *face)
{
    unsigned int i;

    ASSERT(key->count > 0);
    copy_face(key->face, face);
    key->time = GetTickCount();
    AcquireSRWLockExclusive(&fallback_lock);
    ASSERT(fallback_next < FALLBACK_CACHE_SIZE);
    for (i = 0; i < FALLBACK_CACHE_SIZE && !same_key(&fallback_cache[i], key); i++)
        ;
    if (i == FALLBACK_CACHE_SIZE)
    {
        i = fallback_next;
        fallback_next = (fallback_next + 1) % FALLBACK_CACHE_SIZE;
    }
    fallback_cache[i] = *key;
    ReleaseSRWLockExclusive(&fallback_lock);
}
