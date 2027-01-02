/*
 * PROJECT:     LiberNT GDI client
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Hands text that needs shaping or reordering to the language pack
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "gdi_private.h"

typedef BOOL (WINAPI *LPK_EXT_TEXT_OUT)( HDC, INT, INT, UINT, const RECT *, const WCHAR *, UINT, const INT *, INT );
typedef DWORD (WINAPI *LPK_GET_CHARACTER_PLACEMENT)( HDC, const WCHAR *, INT, INT, GCP_RESULTSW *, DWORD, DWORD );
typedef BOOL (WINAPI *LPK_GET_TEXT_EXTENT)( HDC, const WCHAR *, INT, INT, INT *, INT *, SIZE *, DWORD, INT );

typedef struct _LANGUAGE_PACK
{
    LPK_EXT_TEXT_OUT ExtTextOut;
    LPK_GET_CHARACTER_PLACEMENT GetCharacterPlacement;
    LPK_GET_TEXT_EXTENT GetTextExtent;
} LANGUAGE_PACK;

static LANGUAGE_PACK LanguagePack;
static INIT_ONCE LanguagePackOnce = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK LoadLanguagePack( INIT_ONCE *Once, void *Parameter, void **Context )
{
    HMODULE Module = LoadLibraryW( L"lpk.dll" );
    LANGUAGE_PACK Pack;

    if (!Module) return TRUE;
    Pack.ExtTextOut = (LPK_EXT_TEXT_OUT)GetProcAddress( Module, "LpkExtTextOut" );
    Pack.GetCharacterPlacement = (LPK_GET_CHARACTER_PLACEMENT)GetProcAddress( Module, "LpkGetCharacterPlacement" );
    Pack.GetTextExtent = (LPK_GET_TEXT_EXTENT)GetProcAddress( Module, "LpkGetTextExtentExPoint" );
    if (Pack.ExtTextOut && Pack.GetCharacterPlacement && Pack.GetTextExtent)
    {
        LanguagePack = Pack;
        *Context = &LanguagePack;
    }
    return TRUE;
}

static const LANGUAGE_PACK *GetLanguagePack(void)
{
    void *Context = NULL;

    if (!InitOnceExecuteOnce( &LanguagePackOnce, LoadLanguagePack, NULL, &Context )) return NULL;
    return Context;
}

static BOOL IsPlainText( const WCHAR *Text, UINT Count )
{
    UINT Index;

    if (!Text) return TRUE;
    for (Index = 0; Index < Count; Index++)
        if (Text[Index] < ' ' || Text[Index] > 0x7f) return FALSE;
    return TRUE;
}

/* The caller has recorded the text in a metafile already: the steps that draw it are not recorded again */
BOOL LangPackExtTextOut( DC_ATTR *Attr, HDC Dc, INT x, INT y, UINT Flags, const RECT *Rect, const WCHAR *Text,
                         UINT Count, const INT *Dx, BOOL *Result )
{
    const LANGUAGE_PACK *Pack;
    UINT64 Metafile = Attr->emf;

    if (!Count || !Text || (Flags & (ETO_GLYPH_INDEX | ETO_IGNORELANGUAGE))) return FALSE;
    if (!(Flags & ETO_RTLREADING) && !(Attr->layout & LAYOUT_RTL) && !(Attr->text_align & TA_RTLREADING) &&
        IsPlainText( Text, Count ))
        return FALSE;
    if (!(Pack = GetLanguagePack())) return FALSE;
    Attr->emf = 0;
    *Result = Pack->ExtTextOut( Dc, x, y, Flags, Rect, Text, Count, Dx, 0 );
    Attr->emf = Metafile;
    return TRUE;
}

BOOL LangPackGetTextExtent( HDC Dc, const WCHAR *Text, INT Count, INT MaxExtent, INT *Fit, INT *Dx, SIZE *Size,
                            BOOL *Result )
{
    const LANGUAGE_PACK *Pack;

    if (Count <= 0 || IsPlainText( Text, Count ) || !(Pack = GetLanguagePack())) return FALSE;
    *Result = Pack->GetTextExtent( Dc, Text, Count, MaxExtent, Fit, Dx, Size, 0, 0 );
    return TRUE;
}

BOOL LangPackGetCharacterPlacement( HDC Dc, const WCHAR *Text, INT Count, INT MaxExtent, GCP_RESULTSW *Results,
                                    DWORD Flags, DWORD *Result )
{
    const LANGUAGE_PACK *Pack;

    if (!(Flags & GCP_REORDER) || !(Pack = GetLanguagePack())) return FALSE;
    *Result = Pack->GetCharacterPlacement( Dc, Text, Count, MaxExtent, Results, Flags, 0 );
    return TRUE;
}
