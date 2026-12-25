/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the remembered fonts for missing characters are good for, and when they are not
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <windef.h>
#include <wingdi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <hostcheck.h>

#define _WINBASE_

typedef struct { int Readers, Writers; } TEST_LOCK;

static DWORD Now;
static int Locked;

#define SRWLOCK TEST_LOCK
#undef SRWLOCK_INIT
#define SRWLOCK_INIT { 0, 0 }
#define GetTickCount() Now
#undef ASSERT
#define ASSERT(Condition) HOST_CHECK(Condition)

static void AcquireSRWLockShared(TEST_LOCK *Lock) { HOST_CHECK(!Lock->Readers && !Lock->Writers); Lock->Readers++; Locked++; }
static void ReleaseSRWLockShared(TEST_LOCK *Lock) { HOST_CHECK(Lock->Readers == 1); Lock->Readers--; Locked--; }
static void AcquireSRWLockExclusive(TEST_LOCK *Lock) { HOST_CHECK(!Lock->Readers && !Lock->Writers); Lock->Writers++; Locked++; }
static void ReleaseSRWLockExclusive(TEST_LOCK *Lock) { HOST_CHECK(Lock->Writers == 1); Lock->Writers--; Locked--; }

#include "subsystems/win/win32k/gdi/gdi32/wine/uniscribe/fallback_cache.c"

static const WCHAR Segoe[] = { 'S', 'e', 'g', 'o', 'e', 0 }, Arial[] = { 'A', 'r', 'i', 'a', 'l', 0 }, None[] = { 0 };

static struct fallback_cache_entry
MakeKey(const WCHAR *Face, LONG Height, const WCHAR *Actual, int Script, WCHAR Letter, int Count)
{
    struct fallback_cache_entry Key;
    WCHAR Text[FALLBACK_CACHE_CHARS];
    LOGFONTW Font;
    int i;

    /* what is behind the end of the name is not part of the font */
    memset(&Font, rand() & 0xff, sizeof(Font));
    memset(&Font, 0, FIELD_OFFSET(LOGFONTW, lfFaceName));
    Font.lfHeight = Height;
    for (i = 0; (Font.lfFaceName[i] = Face[i]) != 0; i++)
        ;
    for (i = 0; i < Count; i++)
        Text[i] = Letter;
    fallback_cache_key(&Key, &Font, Actual, Script, Text, Count);
    return Key;
}

static BOOL
Finds(struct fallback_cache_entry Key, const WCHAR *Face)
{
    BOOL Found = fallback_cache_find(&Key);

    HOST_CHECK(Locked == 0);
    return Found && !memcmp(Key.face, Face, Face == None ? sizeof(WCHAR) : 6 * sizeof(WCHAR));
}

static void
Add(struct fallback_cache_entry Key, const WCHAR *Face)
{
    fallback_cache_add(&Key, Face);
    HOST_CHECK(Locked == 0);
}

int main(void)
{
    struct fallback_cache_entry Key, Early;
    int i;

    Now = 0xffffff00;
    Key = MakeKey(Segoe, 12, Segoe, 3, 0x5d0, 4);
    HOST_CHECK(!fallback_cache_find(&Key));
    Add(Key, Arial);
    HOST_CHECK(Finds(Key, Arial));
    HOST_CHECK(Finds(MakeKey(Segoe, 12, Segoe, 3, 0x5d0, 4), Arial));

    HOST_CHECK(!Finds(MakeKey(Arial, 12, Segoe, 3, 0x5d0, 4), Arial));
    HOST_CHECK(!Finds(MakeKey(Segoe, 13, Segoe, 3, 0x5d0, 4), Arial));
    HOST_CHECK(!Finds(MakeKey(Segoe, 12, Arial, 3, 0x5d0, 4), Arial));
    HOST_CHECK(!Finds(MakeKey(Segoe, 12, Segoe, 4, 0x5d0, 4), Arial));
    HOST_CHECK(!Finds(MakeKey(Segoe, 12, Segoe, 3, 0x5d1, 4), Arial));
    HOST_CHECK(!Finds(MakeKey(Segoe, 12, Segoe, 3, 0x5d0, 3), Arial));

    /* that no font is better is remembered too */
    Add(MakeKey(Segoe, 12, Segoe, 3, 0x1980, FALLBACK_CACHE_CHARS), None);
    HOST_CHECK(Finds(MakeKey(Segoe, 12, Segoe, 3, 0x1980, FALLBACK_CACHE_CHARS), None));

    /* the clock may start again from zero */
    Now += FALLBACK_CACHE_LIFETIME - 1;
    HOST_CHECK(Now < 0x1000);
    HOST_CHECK(Finds(Key, Arial));
    Now++;
    HOST_CHECK(!Finds(Key, Arial));
    Add(Key, Segoe);
    HOST_CHECK(Finds(Key, Segoe));

    /* a font that comes during a search makes the result of that search old */
    Early = MakeKey(Segoe, 20, Segoe, 3, 0x5d0, 4);
    uniscribe_fonts_changed();
    HOST_CHECK(!Finds(MakeKey(Segoe, 12, Segoe, 3, 0x5d0, 4), Segoe));
    Add(Early, Arial);
    HOST_CHECK(!Finds(MakeKey(Segoe, 20, Segoe, 3, 0x5d0, 4), Arial));

    /* the oldest result gives way */
    for (i = 0; i <= FALLBACK_CACHE_SIZE; i++)
    {
        Add(MakeKey(Segoe, 100 + i, Segoe, 3, 0x5d0, 4), Arial);
        Add(MakeKey(Segoe, 100 + i, Segoe, 3, 0x5d0, 4), Arial);
    }
    HOST_CHECK(!Finds(MakeKey(Segoe, 100, Segoe, 3, 0x5d0, 4), Arial));
    for (i = 1; i <= FALLBACK_CACHE_SIZE; i++)
        HOST_CHECK(Finds(MakeKey(Segoe, 100 + i, Segoe, 3, 0x5d0, 4), Arial));
    return HOST_CHECK_DONE();
}
