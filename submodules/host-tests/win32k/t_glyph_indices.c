/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The glyph indices of a string are asked from the font driver host together
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <wdm.h>
#include <hostcheck.h>
#include <hostrt.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

typedef uint32_t UINT;
typedef uint32_t DWORD;
typedef uint16_t WORD;
typedef int32_t INT;
typedef int BOOL;

#define CP_SYMBOL 42
#define GGI_MARK_NONEXISTING_GLYPHS 1
#define GET_NEXT_PHYSDEV(Device, Function) (Device)
#define W32kFontLock(Lock) ((void)(Lock), Held++)
#define W32kFontUnlock(Lock) ((void)(Lock), Held--)
#define W32K_UMFD_MAX_INDICES 4096
#define DEFAULT_GLYPH 7

typedef struct { ULONG Code, Glyph; BOOLEAN Found; } W32K_UMFD_INDEX, *PW32K_UMFD_INDEX;

struct gdi_font { UINT codepage; };
struct font_backend_funcs
{
    BOOL (*get_glyph_index)(struct gdi_font *, UINT *, BOOL);
    UINT (*get_default_glyph)(struct gdi_font *);
};
struct dev_funcs;
typedef struct dev { const struct dev_funcs *funcs; } *PHYSDEV;
struct dev_funcs { DWORD (*pGetGlyphIndices)(PHYSDEV, const WCHAR *, INT, WORD *, DWORD); };
struct font_physdev { struct dev dev; struct gdi_font *font; };

static INT font_lock, Held;
static UINT Requests, Blocks, Cached;
static BOOLEAN NoMemory, Refuses;

static struct font_physdev *get_font_dev(PHYSDEV Device) { return (struct font_physdev *)Device; }
static UINT get_GSUB_vert_glyph(struct gdi_font *Font, UINT Glyph) { (void)Font; return Glyph; }
static BOOL wc_to_index(UINT CodePage, WCHAR Char, unsigned char *Index, BOOL Any)
{
    (void)CodePage; (void)Char; (void)Index; (void)Any;
    return FALSE;
}

static PVOID W32kFontAlloc(SIZE_T Size, BOOLEAN Zero)
{
    HOST_CHECK(Size != 0);
    if (NoMemory)
        return NULL;
    Blocks++;
    return Zero ? calloc(1, Size) : malloc(Size);
}

static VOID W32kFontFree(PVOID Block)
{
    if (Block == NULL)
        return;
    Blocks--;
    free(Block);
}

/* The font has a glyph for every code but each seventh */
static BOOLEAN Answer(ULONG Code, ULONG *Glyph)
{
    *Glyph = Code % 7 == 0 ? Code : (Code ^ 0x55) | 0x100;
    return Code % 7 != 0;
}

static BOOLEAN W32kGlyphCacheFindIndex(struct gdi_font *Font, UINT *Glyph, BOOL Encoding, BOOL *Result)
{
    ULONG Found;

    (void)Font;
    HOST_CHECK(Encoding);
    if (*Glyph >= Cached)
        return FALSE;
    *Result = Answer(*Glyph, &Found);
    *Glyph = Found;
    return TRUE;
}

static BOOL GetIndex(struct gdi_font *Font, UINT *Glyph, BOOL Encoding)
{
    BOOL Result;
    ULONG Found;

    if (W32kGlyphCacheFindIndex(Font, Glyph, Encoding, &Result))
        return Result;
    Requests++;
    Result = Answer(*Glyph, &Found);
    *Glyph = Found;
    return Result;
}

static UINT GetDefault(struct gdi_font *Font) { (void)Font; return DEFAULT_GLYPH; }

static inline BOOLEAN W32kUmfdGetGlyphIndicesOf(struct gdi_font *Font, PW32K_UMFD_INDEX Chars, ULONG Count)
{
    ULONG Index;

    (void)Font;
    HOST_CHECK(Count != 0 && Count <= W32K_UMFD_MAX_INDICES);
    if (Refuses)
        return FALSE;
    Requests++;
    for (Index = 0; Index < Count; Index++)
        Chars[Index].Found = Answer(Chars[Index].Code, &Chars[Index].Glyph);
    return TRUE;
}

static const struct font_backend_funcs Backend = { GetIndex, GetDefault };
static const struct font_backend_funcs *font_funcs = &Backend;

#include "glyph_indices.h"

static VOID Check(INT Count, DWORD Flags, UINT Expected, PCSTR What)
{
    static WCHAR Text[0x10000];
    static WORD Indices[0x10001];
    struct gdi_font Font = { 1252 };
    struct font_physdev Device = { { NULL }, &Font };
    ULONG Glyph, Wrong = 0;
    INT Index;

    for (Index = 0; Index < Count; Index++)
        Text[Index] = (WCHAR)(Index * 3 + 1);
    memset(Indices, 0xcc, sizeof(Indices));
    Requests = 0;
    HOST_CHECK(font_GetGlyphIndices(&Device.dev, Text, Count, Indices, Flags) == (DWORD)Count);
    for (Index = 0; Index < Count; Index++)
    {
        if (!Answer(Text[Index], &Glyph))
            Glyph = (Flags & GGI_MARK_NONEXISTING_GLYPHS) ? 0xffff : DEFAULT_GLYPH;
        Wrong += Indices[Index] != (WORD)Glyph;
    }
    HOST_CHECK_MSG(Wrong == 0, "%s: %u of %d indices are wrong", What, Wrong, Count);
    HOST_CHECK_MSG(Indices[Count] == 0xcccc, "%s: wrote past the %d indices", What, Count);
    HOST_CHECK_MSG(Requests == Expected, "%s: %d characters took %u requests, not %u", What, Count, Requests, Expected);
    HOST_CHECK(Held == 0 && Blocks == 0);
}

int main(void)
{
    static const INT Counts[] = { 1, 2, 16, 4095, 4096, 4097, 8192, 65535 };
    ULONG Index, Flags;

    for (Index = 0; Index < RTL_NUMBER_OF(Counts); Index++)
    {
        for (Flags = 0; Flags <= GGI_MARK_NONEXISTING_GLYPHS; Flags++)
            Check(Counts[Index], Flags, (Counts[Index] + W32K_UMFD_MAX_INDICES - 1) / W32K_UMFD_MAX_INDICES, "nothing known");
    }
    Check(0, 0, 0, "no characters");
    Cached = 0x10000;
    Check(4097, 0, 0, "all known");
    Cached = 0;
    NoMemory = TRUE;
    Check(5, 0, 5, "no memory");
    NoMemory = FALSE;
    Refuses = TRUE;
    Check(5, 0, 5, "no answer");
    return HOST_CHECK_DONE();
}
