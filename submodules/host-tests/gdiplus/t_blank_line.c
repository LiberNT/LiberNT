/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A line of blanks is laid out without looking at the memory before the text
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <string.h>

static void *TestCalloc(size_t Count, size_t Size);
static void TestFree(void *Block);
#define calloc TestCalloc
#define free TestFree
#include "dll/win32/gdiplus/graphics.c"
#undef calloc
#undef free
#include <hostcheck.h>

#define GUARD_BYTES 32
#define ADVANCE 10
#define TEST_OBJECT ((HGDIOBJ)(ULONG_PTR)0x7000)

static WCHAR Before;
static char Lines[256];

static void *TestCalloc(size_t Count, size_t Size)
{
    WCHAR *Block = calloc(1, GUARD_BYTES + Count * Size);
    UINT Index;

    for (Index = 0; Index < GUARD_BYTES / sizeof(WCHAR); Index++)
        Block[Index] = Before;
    return (BYTE *)Block + GUARD_BYTES;
}

static void TestFree(void *Block)
{
    if (Block)
        free((BYTE *)Block - GUARD_BYTES);
}

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
                const char *Function, const int Line, const char *Format, ...)
{
    (void)Class; (void)Channel; (void)File; (void)Function; (void)Line; (void)Format;
    return 0;
}

unsigned char __wine_dbg_get_channel_flags(struct __wine_debug_channel *Channel)
{
    (void)Channel;
    return 0;
}

static HRESULT WINAPI CodePageToCodePages(IMLangFontLink *Link, UINT CodePage, DWORD *CodePages)
{
    (void)Link; (void)CodePage;
    *CodePages = 1;
    return S_OK;
}

static ULONG WINAPI ReleaseLink(IMLangFontLink *Link)
{
    (void)Link;
    return 0;
}

static IMLangFontLinkVtbl LinkMethods = { .Release = ReleaseLink, .CodePageToCodePages = CodePageToCodePages };
static IMLangFontLink Link = { &LinkMethods };

HRESULT WINAPI GetGlobalFontLinkObject(IMLangFontLink **Object)
{
    *Object = &Link;
    return S_OK;
}

DWORD WINAPI GetGlyphIndicesW(HDC Dc, LPCWSTR Text, INT Count, LPWORD Glyphs, DWORD Flags)
{
    (void)Dc; (void)Text; (void)Flags;
    memset(Glyphs, 0, Count * sizeof(*Glyphs));
    return Count;
}

INT WINAPI GetLocaleInfoW(LCID Locale, LCTYPE Type, LPWSTR Data, INT Size)
{
    (void)Locale; (void)Type; (void)Data; (void)Size;
    return 0;
}

INT WINAPI lstrlenW(LPCWSTR Text)
{
    return (INT)wcslen(Text);
}

LPWSTR WINAPI lstrcpyW(LPWSTR Target, LPCWSTR Text)
{
    return wcscpy(Target, Text);
}

UINT WINAPI GetACP(VOID)
{
    return 1252;
}

HDC WINAPI CreateCompatibleDC(HDC Dc)
{
    (void)Dc;
    return TEST_OBJECT;
}

BOOL WINAPI DeleteDC(HDC Dc)
{
    return Dc != NULL;
}

HGDIOBJ WINAPI SelectObject(HDC Dc, HGDIOBJ Object)
{
    (void)Dc; (void)Object;
    return TEST_OBJECT;
}

BOOL WINAPI DeleteObject(HGDIOBJ Object)
{
    return Object != NULL;
}

HFONT WINAPI CreateFontIndirectW(const LOGFONTW *Font)
{
    (void)Font;
    return TEST_OBJECT;
}

BOOL WINAPI GetTextMetricsW(HDC Dc, LPTEXTMETRICW Metrics)
{
    (void)Dc;
    memset(Metrics, 0, sizeof(*Metrics));
    Metrics->tmHeight = 10;
    Metrics->tmAscent = 8;
    Metrics->tmAveCharWidth = ADVANCE;
    return TRUE;
}

BOOL WINAPI GetTextExtentExPointW(HDC Dc, LPCWSTR Text, INT Count, INT Room, LPINT Fit, LPINT Positions, LPSIZE Size)
{
    (void)Dc; (void)Text; (void)Positions;
    if (Fit)
        *Fit = min(Count, Room / ADVANCE);
    Size->cx = Count * ADVANCE;
    Size->cy = 10;
    return TRUE;
}

HRESULT WINAPI ScriptIsComplex(const WCHAR *Text, int Count, DWORD Flags)
{
    (void)Text; (void)Count; (void)Flags;
    return S_FALSE;
}

GpStatus WINGDIPAPI GdipGetFontStyle(GpFont *Font, INT *Style)
{
    (void)Font; (void)Style;
    return GenericError;
}

REAL units_to_pixels(REAL Units, GpUnit Unit, REAL Dpi, BOOL Printer)
{
    (void)Unit; (void)Dpi; (void)Printer;
    return Units;
}

REAL units_scale(GpUnit From, GpUnit To, REAL Dpi, BOOL Printer)
{
    (void)From; (void)To; (void)Dpi; (void)Printer;
    return 1.0f;
}

REAL gdiplus_atan2(REAL Dy, REAL Dx)
{
    (void)Dy; (void)Dx;
    return 0.0f;
}

GpStatus WINGDIPAPI GdipSetMatrixElements(GpMatrix *Matrix, REAL M11, REAL M12, REAL M21, REAL M22, REAL Dx, REAL Dy)
{
    (void)Matrix; (void)M11; (void)M12; (void)M21; (void)M22; (void)Dx; (void)Dy;
    return Ok;
}

GpStatus WINGDIPAPI GdipMultiplyMatrix(GpMatrix *Matrix, GDIPCONST GpMatrix *Other, GpMatrixOrder Order)
{
    (void)Matrix; (void)Other; (void)Order;
    return Ok;
}

GpStatus WINGDIPAPI GdipScaleMatrix(GpMatrix *Matrix, REAL X, REAL Y, GpMatrixOrder Order)
{
    (void)Matrix; (void)X; (void)Y; (void)Order;
    return Ok;
}

GpStatus WINGDIPAPI GdipTransformMatrixPoints(GpMatrix *Matrix, GpPointF *Points, INT Count)
{
    (void)Matrix; (void)Points; (void)Count;
    return Ok;
}

static GpStatus RecordLine(struct gdip_format_string_info *Line)
{
    size_t Length = strlen(Lines);

    snprintf(Lines + Length, sizeof(Lines) - Length, "%d+%d:%d ", Line->index, Line->length,
             (int)Line->bounds->Width);
    return Ok;
}

static VOID CheckText(PCWSTR Text, REAL Width, const char *Wanted)
{
    static const WCHAR Memory[] = L"x \t";
    static GpFontFamily Family;
    static GpGraphics Graphics;
    static GpStringFormat Format;
    static GpFont Font;
    RectF Layout = { 0.0f, 0.0f, Width, 1000.0f };
    GpStatus Status;
    UINT Index;

    Font.family = &Family;
    Font.emSize = 10.0f;
    Font.unit = UnitPixel;
    Graphics.unit = UnitPixel;
    Graphics.scale = 1.0f;
    Graphics.xres = Graphics.yres = 96.0f;
    for (Index = 0; Memory[Index]; Index++)
    {
        Before = Memory[Index];
        Lines[0] = 0;
        Status = gdip_format_string(&Graphics, TEST_OBJECT, Text, -1, &Font, &Layout, &Format, TRUE, RecordLine, NULL);
        HOST_CHECK(Status == Ok);
        HOST_CHECK_MSG(!strcmp(Lines, Wanted), "U+%04X before the text: lines '%s', not '%s'", Before, Lines, Wanted);
    }
}

int main(void)
{
    CheckText(L"ab cd", 100.0f, "0+5:50 ");
    CheckText(L"ab cd", 35.0f, "0+2:20 3+2:20 ");
    CheckText(L"ab   cd", 25.0f, "0+2:20 5+2:20 ");
    CheckText(L"   ab", 25.0f, "0+0:0 3+2:20 ");
    CheckText(L" ab", 25.0f, "0+0:0 1+2:20 ");
    CheckText(L"     ", 25.0f, "0+0:0 ");
    CheckText(L"ab\n   cd", 25.0f, "0+2:20 3+0:0 6+2:20 ");
    return HOST_CHECK_DONE();
}
