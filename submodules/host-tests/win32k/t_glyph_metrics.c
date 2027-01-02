/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A glyph the font driver host cannot answer for has no width, and a string asks for its glyphs at once
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/font/font.c"
#include <hostrt.h>

static UCHAR Session[0x4000] __attribute__((aligned(16)));
static W32K_SESSION_STATE State = { .FullState = Session };
static LONG Held;
static UINT Failing, Batches, Outlines;
static BOOLEAN KnownIndex[64];

PW32K_SESSION_STATE NTAPI W32GetSessionState(VOID) { return &State; }

BOOLEAN NTAPI ExAcquireResourceExclusiveLite(PERESOURCE Resource, BOOLEAN Wait)
{
    HOST_CHECK(Resource == &font_lock && Wait);
    Held++;
    return TRUE;
}

VOID FASTCALL ExReleaseResourceLite(PERESOURCE Resource)
{
    HOST_CHECK(Resource == &font_lock);
    Held--;
}

PVOID W32kFontAlloc(SIZE_T Size, BOOLEAN Zero)
{
    PVOID Block = malloc(Size);

    if (Block != NULL && Zero)
        memset(Block, 0, Size);
    return Block;
}

PVOID W32kFontRealloc(PVOID Block, SIZE_T Size) { return realloc(Block, Size); }
VOID W32kFontFree(PVOID Block) { free(Block); }

BOOLEAN W32kGlyphCacheFindIndex(struct gdi_font *Font, UINT *Glyph, BOOL Encoding, BOOL *Result)
{
    (void)Font;
    HOST_CHECK(Encoding);
    *Result = KnownIndex[*Glyph];
    return KnownIndex[*Glyph];
}

static BOOL GetIndex(struct gdi_font *Font, UINT *Glyph, BOOL Symbol)
{
    (void)Font; (void)Glyph; (void)Symbol;
    return TRUE;
}

static UINT GetOutline(struct gdi_font *Font, UINT Glyph, UINT Format, GLYPHMETRICS *Metrics, ABC *Widths, UINT Size,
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

BOOLEAN W32kUmfdGetCharMetricsOf(struct gdi_font *Font, PW32K_UMFD_CHAR Chars, ULONG Count)
{
    GLYPHMETRICS Metrics;
    ABC Widths;
    ULONG Index;

    HOST_CHECK(Held == 1);
    HOST_CHECK(Count != 0 && Count <= W32K_UMFD_MAX_CHARS);
    for (Index = 0; Index < Count; Index++)
    {
        HOST_CHECK(!get_gdi_font_glyph_metrics(Font, Chars[Index].Code, &Metrics, &Widths));
        Chars[Index].Found = TRUE;
        Chars[Index].Glyph = Chars[Index].Code;
        KnownIndex[Chars[Index].Code] = TRUE;
        Chars[Index].HasMetrics = GetOutline(Font, Chars[Index].Glyph, GGO_METRICS, &Chars[Index].Metrics,
                                             &Chars[Index].Abc, 0, NULL, NULL, FALSE) != GDI_ERROR;
        Outlines--;
    }
    Batches++;
    return TRUE;
}

static const struct font_backend_funcs Backend = { .get_glyph_index = GetIndex, .get_glyph_outline = GetOutline };

static VOID Forget(struct gdi_font *Font)
{
    UINT Block;

    for (Block = 0; Block < Font->gm_size; Block++)
        free(Font->gm[Block]);
    free(Font->gm);
    Font->gm = NULL;
    Font->gm_size = 0;
    memset(KnownIndex, 0, sizeof(KnownIndex));
}

static UINT CountKept(struct gdi_font *Font)
{
    GLYPHMETRICS Metrics;
    ABC Widths;
    UINT Index, Kept = 0;

    for (Index = 0; Index < RTL_NUMBER_OF(KnownIndex); Index++)
    {
        if (!get_gdi_font_glyph_metrics(Font, Index, &Metrics, &Widths))
            continue;
        HOST_CHECK(Index != Failing);
        Kept++;
    }
    return Kept;
}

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
    Forget(Device->font);
    for (Index = 0; Index < RTL_NUMBER_OF(Text); Index++)
        Text[Index] = (WCHAR)(1 + Index);
    for (Round = 0; Round < 2; Round++)
    {
        Batches = Outlines = 0;
        HOST_CHECK(font_GetTextExtentExPoint(&Device->dev, Text, RTL_NUMBER_OF(Text), Ends));
        HOST_CHECK_MSG(Batches == (Round == 0 ? 3 : 0) && Outlines == 0, "round %u: %u batches, %u glyphs alone", Round,
                       Batches, Outlines);
    }
    Forget(Device->font);
    for (Index = 0; Index < RTL_NUMBER_OF(Text); Index++)
        Text[Index] = (WCHAR)(1 + Index % 3);
    Batches = Outlines = 0;
    HOST_CHECK(font_GetTextExtentExPoint(&Device->dev, Text, RTL_NUMBER_OF(Text), Ends));
    HOST_CHECK_MSG(Batches == 1 && Outlines == 0, "repeated characters: %u batches, %u glyphs alone", Batches, Outlines);
}

int main(void)
{
    static WCHAR Glyphs[] = { 10, 20, 30, 40 };
    static struct gdi_font Font = { .use_logfont_name = TRUE, .lf.lfFaceName = L"F" };
    struct font_physdev Device = { .font = &Font };
    ABC Widths[RTL_NUMBER_OF(Glyphs)];
    INT Ends[RTL_NUMBER_OF(Glyphs)], Position;
    ULONG Case, Index, Form;

    font_funcs = &Backend;
    /* Each glyph fails once, and no glyph in the last round */
    for (Case = 0; Case <= RTL_NUMBER_OF(Glyphs); Case++)
    {
        Failing = Case < RTL_NUMBER_OF(Glyphs) ? Glyphs[Case] : 0;
        for (Form = 0; Form < 2; Form++)
        {
            memset(Ends, 0xcc, sizeof(Ends));
            Forget(&Font);
            HOST_CHECK(Form == 0 ? font_GetTextExtentExPoint(&Device.dev, Glyphs, RTL_NUMBER_OF(Glyphs), Ends) :
                                   font_GetTextExtentExPointI(&Device.dev, Glyphs, RTL_NUMBER_OF(Glyphs), Ends));
            for (Index = 0, Position = 0; Index < RTL_NUMBER_OF(Glyphs); Index++)
            {
                if (Glyphs[Index] != Failing)
                    Position += Glyphs[Index] + 3;
                HOST_CHECK_MSG(Ends[Index] == Position, "form %u, glyph %u fails: glyph %u ends at %d, not %d", Form, Case,
                               Index, Ends[Index], Position);
            }
            HOST_CHECK(CountKept(&Font) == (Failing ? 3 : 4) && Held == 0);
            memset(Widths, 0xcc, sizeof(Widths));
            Forget(&Font);
            HOST_CHECK(Form == 0 ? font_GetCharABCWidths(&Device.dev, 0, RTL_NUMBER_OF(Glyphs), Glyphs, Widths) :
                                   font_GetCharABCWidthsI(&Device.dev, 0, RTL_NUMBER_OF(Glyphs), Glyphs, Widths));
            CheckWidths(Widths, Glyphs, RTL_NUMBER_OF(Glyphs), Form == 0 ? "characters" : "glyph indices");
            HOST_CHECK(CountKept(&Font) == (Failing ? 3 : 4) && Held == 0);
        }
    }
    CheckRequests(&Device);
    return HOST_CHECK_DONE();
}
