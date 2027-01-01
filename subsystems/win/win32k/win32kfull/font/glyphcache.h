/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Glyphs of a realized font that the font driver host has already answered
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _W32K_GLYPH_CACHE W32K_GLYPH_CACHE, *PW32K_GLYPH_CACHE;

typedef struct _W32K_GLYPH_KEY
{
    UINT Glyph;
    UINT Format;
    BOOLEAN Vertical;
} W32K_GLYPH_KEY, *PW32K_GLYPH_KEY;

VOID
W32kGlyphCacheFree(
    _Inout_ struct gdi_font *Font);

BOOLEAN
W32kGlyphCacheFindSmoothing(
    _Inout_ struct gdi_font *Font,
    _In_ UINT Asked,
    _In_ BOOL Fakes,
    _Out_ UINT *Answer);

VOID
W32kGlyphCacheAddSmoothing(
    _Inout_ struct gdi_font *Font,
    _In_ UINT Asked,
    _In_ BOOL Fakes,
    _In_ UINT Answer);

BOOLEAN
W32kGlyphCacheFindIndex(
    _Inout_ struct gdi_font *Font,
    _Inout_ UINT *Glyph,
    _In_ BOOL UseEncoding,
    _Out_ BOOL *Result);

VOID
W32kGlyphCacheAddIndex(
    _Inout_ struct gdi_font *Font,
    _In_ UINT Code,
    _In_ BOOL UseEncoding,
    _In_ BOOL Result,
    _In_ UINT Glyph);

BOOLEAN
W32kGlyphCacheTakesFormat(
    _In_ UINT Format);

BOOLEAN
W32kGlyphCacheFind(
    _Inout_ struct gdi_font *Font,
    _In_ const W32K_GLYPH_KEY *Key,
    _Out_opt_ GLYPHMETRICS *Metrics,
    _Out_opt_ ABC *Abc,
    _In_ UINT Room,
    _Out_writes_bytes_opt_(Room) PVOID Buffer,
    _Out_ UINT *Result);

VOID
W32kGlyphCacheAdd(
    _Inout_ struct gdi_font *Font,
    _In_ const W32K_GLYPH_KEY *Key,
    _In_ const GLYPHMETRICS *Metrics,
    _In_ const ABC *Abc,
    _In_ ULONG Size,
    _In_reads_bytes_(Size) const VOID *Bits);
