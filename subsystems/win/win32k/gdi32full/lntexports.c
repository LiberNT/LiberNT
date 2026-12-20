/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The gdi32.dll exports Windows has beyond those of the Wine sources
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "gdi_private.h"

#define GDI_ATTRIBUTE_STOCK 0x00000001UL

static
DWORD
GdiStockAttributes(
    _In_opt_ HGDIOBJ Object,
    _In_ DWORD Type)
{
    if (Object == NULL || gdi_handle_type(Object) != Type)
        return 0;
    return (HandleToULong(Object) & NTGDI_HANDLE_STOCK_OBJECT) ? GDI_ATTRIBUTE_STOCK : 0;
}

DWORD
WINAPI
GetBitmapAttributes(
    _In_opt_ HBITMAP Bitmap)
{
    return GdiStockAttributes(Bitmap, NTGDI_OBJ_BITMAP);
}

DWORD
WINAPI
GetBrushAttributes(
    _In_opt_ HBRUSH Brush)
{
    return GdiStockAttributes(Brush, NTGDI_OBJ_BRUSH);
}

INT
WINAPI
GetTextFaceAliasW(
    _In_ HDC Dc,
    _In_ INT Count,
    _Out_writes_to_opt_(Count, return) LPWSTR AliasName)
{
    return NtGdiGetTextFaceW(Dc, Count, AliasName, TRUE);
}

/* The handle conversions of 16-bit GDI give back the 32-bit handle itself */
HBITMAP
WINAPI
GdiConvertBitmap(
    _In_opt_ HBITMAP Bitmap)
{
    return Bitmap;
}

HBRUSH
WINAPI
GdiConvertBrush(
    _In_opt_ HBRUSH Brush)
{
    return Brush;
}

HDC
WINAPI
GdiConvertDC(
    _In_opt_ HDC Dc)
{
    return Dc;
}

HFONT
WINAPI
GdiConvertFont(
    _In_opt_ HFONT Font)
{
    return Font;
}

HPALETTE
WINAPI
GdiConvertPalette(
    _In_opt_ HPALETTE Palette)
{
    return Palette;
}

HRGN
WINAPI
GdiConvertRegion(
    _In_opt_ HRGN Region)
{
    return Region;
}

HBRUSH
WINAPI
GdiGetLocalBrush(
    _In_opt_ HBRUSH Brush)
{
    return Brush;
}

HDC
WINAPI
GdiGetLocalDC(
    _In_opt_ HDC Dc)
{
    return Dc;
}

BOOL
WINAPI
GdiDeleteLocalDC(
    _In_opt_ HDC Dc)
{
    UNREFERENCED_PARAMETER(Dc);
    return TRUE;
}

BOOL
WINAPI
GdiReleaseLocalDC(
    _In_opt_ HDC Dc)
{
    UNREFERENCED_PARAMETER(Dc);
    return TRUE;
}

BOOL
WINAPI
GdiSetAttrs(
    _In_opt_ HDC Dc)
{
    UNREFERENCED_PARAMETER(Dc);
    return TRUE;
}
