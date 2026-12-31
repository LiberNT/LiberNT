/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A glyph the font driver host cannot answer for has no width, and a string asks for its glyphs at once
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <wdm.h>
#include <hostcheck.h>
#include <hostrt.h>
#include <string.h>
#include <stdint.h>

typedef uint32_t UINT;
typedef uint32_t DWORD;
typedef uint16_t WORD;
typedef int32_t INT;
typedef int BOOL;

#define GDI_ERROR ((DWORD)~0u)
#define GGO_METRICS 0
#define GGO_GLYPH_INDEX 0x80
#define TRACE(...) do { } while (0)
#define GET_NEXT_PHYSDEV(Device, Function) (Device)
#define W32kFontLock(Lock) ((void)(Lock), Held++)
#define W32kFontUnlock(Lock) ((void)(Lock), Held--)

typedef struct { INT abcA; UINT abcB; INT abcC; } ABC;
typedef struct { UINT gmBlackBoxX, gmBlackBoxY; INT x, y; INT16 gmCellIncX, gmCellIncY; } GLYPHMETRICS;
typedef struct { INT eM11, eM12, eM21, eM22; } MAT2;

struct gdi_font { WCHAR Name[4]; };
struct font_backend_funcs
{
    BOOL (*get_glyph_index)(struct gdi_font *, UINT *, BOOL);
    DWORD (*get_glyph_outline)(struct gdi_font *, UINT, UINT, GLYPHMETRICS *, ABC *, DWORD, void *, const MAT2 *, BOOL);
};
struct dev_funcs;
typedef struct dev { const struct dev_funcs *funcs; } *PHYSDEV;
struct dev_funcs
{
    BOOL (*pGetTextExtentExPoint)(PHYSDEV, const WCHAR *, INT, INT *);
    BOOL (*pGetTextExtentExPointI)(PHYSDEV, const WORD *, INT, INT *);
    BOOL (*pGetCharABCWidths)(PHYSDEV, UINT, UINT, WCHAR *, ABC *);
    BOOL (*pGetCharABCWidthsI)(PHYSDEV, UINT, UINT, WORD *, ABC *);
};
struct font_physdev { struct dev dev; struct gdi_font *font; };

#define ARRAY_SIZE(Array) RTL_NUMBER_OF(Array)
#define W32K_UMFD_MAX_CHARS 16
typedef struct { ULONG Code, Glyph; BOOLEAN Found, HasMetrics; GLYPHMETRICS Metrics; ABC Abc; } W32K_UMFD_CHAR, *PW32K_UMFD_CHAR;

static const MAT2 identity = { 1, 0, 0, 1 };
static INT font_lock, Held;
static UINT Failing, Kept, Batches, Outlines;
static struct { BOOLEAN Index, Metrics; GLYPHMETRICS Gm; ABC Widths; } Known[64];

static struct font_physdev *get_font_dev(PHYSDEV Device) { return (struct font_physdev *)Device; }
static const WCHAR *get_gdi_font_name(struct gdi_font *Font) { return Font->Name; }
static UINT get_glyph_index_linked(struct gdi_font **Font, UINT Glyph) { (void)Font; return Glyph; }
static UINT get_GSUB_vert_glyph(struct gdi_font *Font, UINT Glyph) { (void)Font; return Glyph; }
static BOOL check_unicode_tategaki(UINT Glyph) { (void)Glyph; return FALSE; }

static BOOL get_gdi_font_glyph_metrics(struct gdi_font *Font, UINT Index, GLYPHMETRICS *Metrics, ABC *Widths)
{
    (void)Font;
    if (!Known[Index].Metrics)
        return FALSE;
    *Metrics = Known[Index].Gm;
    *Widths = Known[Index].Widths;
    return TRUE;
}

static void set_gdi_font_glyph_metrics(struct gdi_font *Font, UINT Index, const GLYPHMETRICS *Metrics, const ABC *Widths)
{
    (void)Font;
    HOST_CHECK(Index != Failing);
    HOST_CHECK(Index < RTL_NUMBER_OF(Known));
    Known[Index].Metrics = TRUE;
    Known[Index].Gm = *Metrics;
    Known[Index].Widths = *Widths;
    Kept++;
}

static BOOLEAN W32kGlyphCacheFindIndex(struct gdi_font *Font, UINT *Glyph, BOOL Encoding, BOOL *Result)
{
    (void)Font;
    HOST_CHECK(Encoding);
    *Result = Known[*Glyph].Index;
    return Known[*Glyph].Index;
}

static BOOL GetIndex(struct gdi_font *Font, UINT *Glyph, BOOL Symbol)
{
    (void)Font; (void)Glyph; (void)Symbol;
    return TRUE;
}

static DWORD GetOutline(struct gdi_font *Font, UINT Glyph, UINT Format, GLYPHMETRICS *Metrics, ABC *Widths, DWORD Size,
                        void *Buffer, const MAT2 *Matrix, BOOL Vertical)
{
    (void)Font; (void)Format; (void)Size; (void)Buffer; (void)Matrix; (void)Vertical;
    Outlines++;
    memset(Metrics, 0xcc, sizeof(*Metrics));
    memset(Widths, 0xcc, sizeof(*Widths));
    if (Glyph == Failing)
        return GDI_ERROR;
    Widths->abcA = 1;
    Widths->abcB = Glyph;
    Widths->abcC = 2;
    return 1;
}

static BOOLEAN W32kUmfdGetCharMetricsOf(struct gdi_font *Font, PW32K_UMFD_CHAR Chars, ULONG Count)
{
    ULONG Index;

    HOST_CHECK(Count != 0 && Count <= W32K_UMFD_MAX_CHARS);
    for (Index = 0; Index < Count; Index++)
    {
        HOST_CHECK(!Known[Chars[Index].Code].Metrics);
        Chars[Index].Found = TRUE;
        Chars[Index].Glyph = Chars[Index].Code;
        Known[Chars[Index].Code].Index = TRUE;
        Chars[Index].HasMetrics = GetOutline(Font, Chars[Index].Glyph, GGO_METRICS, &Chars[Index].Metrics,
                                             &Chars[Index].Abc, 0, NULL, NULL, FALSE) != GDI_ERROR;
        Outlines--;
    }
    Batches++;
    return TRUE;
}

static const struct font_backend_funcs Backend = { GetIndex, GetOutline };
static const struct font_backend_funcs *font_funcs = &Backend;

#include "glyph_metrics.h"

static VOID CheckWidths(const ABC *Widths, const WCHAR *Glyphs, ULONG Count, PCSTR What)
{
    static const ABC None;
    ULONG Index;

    for (Index = 0; Index < Count; Index++)
    {
        ABC Expected = { 1, Glyphs[Index], 2 };

        if (Glyphs[Index] == Failing)
            Expected = None;
        HOST_CHECK_MSG(!memcmp(&Widths[Index], &Expected, sizeof(Expected)), "%s: glyph %u of %u is %d %u %d", What, Index,
                       Count, Widths[Index].abcA, Widths[Index].abcB, Widths[Index].abcC);
    }
}

static VOID CheckRequests(struct font_physdev *Device)
{
    WCHAR Text[2 * W32K_UMFD_MAX_CHARS + 6];
    INT Ends[RTL_NUMBER_OF(Text)];
    ULONG Index, Round;

    Failing = 0;
    memset(Known, 0, sizeof(Known));
    for (Index = 0; Index < RTL_NUMBER_OF(Text); Index++)
        Text[Index] = (WCHAR)(1 + Index);
    for (Round = 0; Round < 2; Round++)
    {
        Batches = Outlines = 0;
        HOST_CHECK(font_GetTextExtentExPoint(&Device->dev, Text, RTL_NUMBER_OF(Text), Ends));
        HOST_CHECK_MSG(Batches == (Round == 0 ? 3 : 0) && Outlines == 0, "round %u: %u batches, %u glyphs alone", Round,
                       Batches, Outlines);
    }
    memset(Known, 0, sizeof(Known));
    for (Index = 0; Index < RTL_NUMBER_OF(Text); Index++)
        Text[Index] = (WCHAR)(1 + Index % 3);
    Batches = Outlines = 0;
    HOST_CHECK(font_GetTextExtentExPoint(&Device->dev, Text, RTL_NUMBER_OF(Text), Ends));
    HOST_CHECK_MSG(Batches == 1 && Outlines == 0, "repeated characters: %u batches, %u glyphs alone", Batches, Outlines);
}

int main(void)
{
    static WCHAR Glyphs[] = { 10, 20, 30, 40 };
    struct gdi_font Font = { { 'F' } };
    struct font_physdev Device = { { NULL }, &Font };
    ABC Widths[RTL_NUMBER_OF(Glyphs)];
    INT Ends[RTL_NUMBER_OF(Glyphs)], Position;
    ULONG Case, Index, Form;

    /* Each glyph fails once, and no glyph in the last round */
    for (Case = 0; Case <= RTL_NUMBER_OF(Glyphs); Case++)
    {
        Failing = Case < RTL_NUMBER_OF(Glyphs) ? Glyphs[Case] : 0;
        Kept = 0;
        for (Form = 0; Form < 2; Form++)
        {
            memset(Ends, 0xcc, sizeof(Ends));
            memset(Known, 0, sizeof(Known));
            HOST_CHECK(Form == 0 ? font_GetTextExtentExPoint(&Device.dev, Glyphs, RTL_NUMBER_OF(Glyphs), Ends) :
                                   font_GetTextExtentExPointI(&Device.dev, Glyphs, RTL_NUMBER_OF(Glyphs), Ends));
            for (Index = 0, Position = 0; Index < RTL_NUMBER_OF(Glyphs); Index++)
            {
                if (Glyphs[Index] != Failing)
                    Position += Glyphs[Index] + 3;
                HOST_CHECK_MSG(Ends[Index] == Position, "form %u, glyph %u fails: glyph %u ends at %d, not %d", Form, Case,
                               Index, Ends[Index], Position);
            }
            memset(Widths, 0xcc, sizeof(Widths));
            memset(Known, 0, sizeof(Known));
            HOST_CHECK(Form == 0 ? font_GetCharABCWidths(&Device.dev, 0, RTL_NUMBER_OF(Glyphs), Glyphs, Widths) :
                                   font_GetCharABCWidthsI(&Device.dev, 0, RTL_NUMBER_OF(Glyphs), Glyphs, Widths));
            CheckWidths(Widths, Glyphs, RTL_NUMBER_OF(Glyphs), Form == 0 ? "characters" : "glyph indices");
        }
        HOST_CHECK(Kept == (Failing ? 3 : 4) * 4 && Held == 0);
    }
    CheckRequests(&Device);
    return HOST_CHECK_DONE();
}
