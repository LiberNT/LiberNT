/*
 * PROJECT:     LiberNT GDI32
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Remembers which font has the characters that the selected font lacks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#pragma once

#ifndef ASSERT
#if DBG
NTSYSAPI void WINAPI RtlAssert(void *FailedAssertion, void *FileName, ULONG LineNumber, char *Message);
#define ASSERT(x) do { if (!(x)) RtlAssert((void *)#x, (void *)__FILE__, __LINE__, NULL); } while (0)
#else
#define ASSERT(x) ((void)0)
#endif
#endif

#define FALLBACK_CACHE_SIZE 128
#define FALLBACK_CACHE_CHARS 32
#define FALLBACK_CACHE_LIFETIME 1000

struct fallback_cache_entry
{
    LOGFONTW lf;
    WCHAR actual[LF_FACESIZE];      /* what the font mapper made of lf */
    WCHAR str[FALLBACK_CACHE_CHARS];
    WCHAR face[LF_FACESIZE];        /* empty when no other font does better */
    int script;
    int count;
    LONG generation;
    DWORD time;
};

void fallback_cache_key(struct fallback_cache_entry *key, const LOGFONTW *lf, const WCHAR *actual, int script,
                        const WCHAR *str, int count);
BOOL fallback_cache_find(struct fallback_cache_entry *key);
void fallback_cache_add(struct fallback_cache_entry *key, const WCHAR *face);
void uniscribe_fonts_changed(void);
