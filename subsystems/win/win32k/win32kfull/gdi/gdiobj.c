/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     GDI stock objects, brushes, pens, fonts and bitmaps
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "draw.h"
#include "dibinfo.h"

static const LOGBRUSH W32kStockBrushes[] =
{
    { BS_SOLID, RGB(255, 255, 255), 0 },
    { BS_SOLID, RGB(192, 192, 192), 0 },
    { BS_SOLID, RGB(128, 128, 128), 0 },
    { BS_SOLID, RGB(64, 64, 64), 0 },
    { BS_SOLID, RGB(0, 0, 0), 0 },
    { BS_NULL, 0, 0 },
};

static const LOGFONTW W32kOemFixedFont =
    { 12, 8, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, OEM_CHARSET, 0, 0, DEFAULT_QUALITY, FIXED_PITCH | FF_MODERN,
      L"Terminal" };
static const LOGFONTW W32kAnsiFixedFont =
    { 12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, ANSI_CHARSET, 0, 0, DEFAULT_QUALITY, FIXED_PITCH | FF_MODERN,
      L"Courier" };
static const LOGFONTW W32kAnsiVarFont =
    { 12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, ANSI_CHARSET, 0, 0, DEFAULT_QUALITY, VARIABLE_PITCH | FF_SWISS,
      L"MS Sans Serif" };
static const LOGFONTW W32kSystemFont =
    { 16, 7, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, ANSI_CHARSET, 0, 0, DEFAULT_QUALITY, VARIABLE_PITCH | FF_SWISS,
      L"System" };
static const LOGFONTW W32kDeviceDefaultFont =
    { 16, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, ANSI_CHARSET, 0, 0, DEFAULT_QUALITY, VARIABLE_PITCH | FF_SWISS,
      L"System" };
static const LOGFONTW W32kSystemFixedFont =
    { 15, 8, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, ANSI_CHARSET, 0, 0, DEFAULT_QUALITY, FIXED_PITCH | FF_MODERN,
      L"Fixedsys" };
static const LOGFONTW W32kDefaultGuiFont =
    { -11, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, ANSI_CHARSET, 0, 0, DEFAULT_QUALITY, VARIABLE_PITCH | FF_SWISS,
      L"MS Shell Dlg" };

static
ULONG
W32kBitmapFormat(
    _In_ ULONG BitsPerPixel)
{
    switch (BitsPerPixel)
    {
        case 1:
            return BMF_1BPP;
        case 4:
            return BMF_4BPP;
        case 8:
            return BMF_8BPP;
        case 16:
            return BMF_16BPP;
        case 24:
            return BMF_24BPP;
        case 32:
            return BMF_32BPP;
        default:
            return 0;
    }
}

static
ULONG
W32kDdbStride(
    _In_ LONG Width,
    _In_ ULONG BitsPerPixel)
{
    return (ULONG)((((ULONGLONG)(ULONG)Width * BitsPerPixel + 15) >> 3) & ~(ULONGLONG)1);
}

static
VOID
NTAPI
W32kCleanupBrush(
    _Inout_ PW32K_GDI_OBJECT Object)
{
    PW32K_GDI_BRUSH Brush = CONTAINING_RECORD(Object, W32K_GDI_BRUSH, Header);

    PAGED_CODE();

    if (Brush->Pattern != NULL)
    {
        W32kDereferenceGdiObject(Brush->Pattern);
        Brush->Pattern = NULL;
    }
    if (Brush->PaletteIndices != NULL)
    {
        ExFreePoolWithTag(Brush->PaletteIndices, W32K_TAG_GDIFULL);
        Brush->PaletteIndices = NULL;
        Brush->PaletteIndexCount = 0;
    }
    ASSERT(Brush->PaletteIndexCount == 0);
}

static
VOID
NTAPI
W32kCleanupPen(
    _Inout_ PW32K_GDI_OBJECT Object)
{
    PW32K_GDI_PEN Pen = CONTAINING_RECORD(Object, W32K_GDI_PEN, Header);

    PAGED_CODE();

    if (Pen->PaintBrush != NULL)
    {
        W32kDereferenceGdiObject(Pen->PaintBrush);
        Pen->PaintBrush = NULL;
    }
}

VOID
NTAPI
W32kCleanupBitmap(
    _Inout_ PW32K_GDI_OBJECT Object)
{
    PW32K_BITMAP Bitmap = CONTAINING_RECORD(Object, W32K_BITMAP, Surface.Header);

    PAGED_CODE();
    ASSERT(Bitmap->Surface.BitmapCleanup == W32kCleanupBitmap);
    ASSERT(Bitmap->Surface.Header.Selections == 0);
    ASSERT(Bitmap->SelectedDc == NULL);

    if (Bitmap->Surface.OwnedBits != NULL)
    {
        ExFreePoolWithTag(Bitmap->Surface.OwnedBits, W32K_TAG_GDIFULL);
        Bitmap->Surface.OwnedBits = NULL;
    }
    if (Bitmap->Dib.Present)
        W32kFreeDibBits(Bitmap);
    if (Bitmap->Palette != NULL)
    {
        EngDeletePalette(Bitmap->Palette);
        Bitmap->Palette = NULL;
    }
}

#define W32K_NOT_STOCK MAXULONG

static
PW32K_BITMAP
W32kAllocateBitmap(
    _In_ LONG Width,
    _In_ LONG Height,
    _In_ ULONG BitsPerPixel,
    _In_ ULONG CreateFlags,
    _In_ ULONG StockIndex,
    _Out_ HBITMAP *Handle)
{
    PW32K_BITMAP Bitmap;
    ULONG Format = W32kBitmapFormat(BitsPerPixel);
    ULONG Stride;
    SIZE_T Size;
    PVOID Bits;
    HANDLE Object;

    PAGED_CODE();
    ASSERT(Width > 0);
    ASSERT(Height > 0);
    ASSERT(Format != 0);

    *Handle = NULL;
    Stride = W32kEngStride(Format, Width);
    if (Stride == 0)
        return NULL;
    Size = (SIZE_T)Stride * (SIZE_T)(ULONG)Height;
    if (Size / (ULONG)Height != Stride || Size > MAXULONG)
        return NULL;

    Bits = ExAllocatePoolZero(PagedPool, Size, W32K_TAG_GDIFULL);
    if (Bits == NULL)
        return NULL;

    if (StockIndex != W32K_NOT_STOCK)
        Bitmap = W32kCreateStockGdiObject(W32kGdiTypeBitmap, sizeof(W32K_BITMAP), StockIndex, &Object);
    else
        Bitmap = W32kCreateGdiObject(W32kGdiTypeBitmap, sizeof(W32K_BITMAP), CreateFlags, &Object);
    if (Bitmap == NULL)
    {
        ExFreePoolWithTag(Bits, W32K_TAG_GDIFULL);
        return NULL;
    }
    Bitmap->Surface.BitmapCleanup = W32kCleanupBitmap;

    Bitmap->Surface.OwnedBits = Bits;
    Bitmap->Surface.OwnedSize = Size;
    Bitmap->Surface.SurfObj.hsurf = (HSURF)Bitmap->Surface.Header.Handle;
    Bitmap->Surface.SurfObj.sizlBitmap.cx = Width;
    Bitmap->Surface.SurfObj.sizlBitmap.cy = Height;
    Bitmap->Surface.SurfObj.iUniq = 1;
    Bitmap->Surface.SurfObj.iBitmapFormat = Format;
    Bitmap->Surface.SurfObj.iType = STYPE_BITMAP;
    Bitmap->Surface.SurfObj.fjBitmap = BMF_TOPDOWN;
    Bitmap->Surface.SurfObj.pvBits = Bits;
    Bitmap->Surface.SurfObj.pvScan0 = Bits;
    Bitmap->Surface.SurfObj.lDelta = (LONG)Stride;
    Bitmap->Surface.SurfObj.cjBits = (ULONG)Size;
    Bitmap->Info.bmType = 0;
    Bitmap->Info.bmWidth = Width;
    Bitmap->Info.bmHeight = Height;
    Bitmap->Info.bmWidthBytes = (LONG)W32kDdbStride(Width, BitsPerPixel);
    Bitmap->Info.bmPlanes = 1;
    Bitmap->Info.bmBitsPixel = (WORD)BitsPerPixel;
    Bitmap->Info.bmBits = NULL;

    *Handle = (HBITMAP)Object;
    return Bitmap;
}

PW32K_BITMAP
W32kCreateBitmapObject(
    _In_ LONG Width,
    _In_ LONG Height,
    _In_ ULONG BitsPerPixel,
    _In_ ULONG CreateFlags,
    _Out_ HBITMAP *Handle)
{
    return W32kAllocateBitmap(Width, Height, BitsPerPixel, CreateFlags, W32K_NOT_STOCK, Handle);
}

static
PVOID
W32kCreateStockBrush(
    _In_ ULONG Index,
    _In_ const LOGBRUSH *Logical,
    _In_ ULONG Flags)
{
    PW32K_GDI_BRUSH Brush;
    HANDLE Handle;

    Brush = W32kCreateStockGdiObject(W32kGdiTypeBrush, sizeof(*Brush), Index, &Handle);
    if (Brush == NULL)
        return NULL;
    Brush->Style = Logical->lbStyle;
    Brush->Color = Logical->lbColor;
    Brush->Hatch = Logical->lbHatch;
    Brush->Flags = Flags;
    return Brush;
}

static
PVOID
W32kCreateStockPen(
    _In_ ULONG Index,
    _In_ ULONG Style,
    _In_ COLORREF Color)
{
    PW32K_GDI_PEN Pen;
    HANDLE Handle;

    Pen = W32kCreateStockGdiObject(W32kGdiTypePen, sizeof(*Pen), Index, &Handle);
    if (Pen == NULL)
        return NULL;
    Pen->Style = Style;
    Pen->Width = Style == PS_NULL ? 1 : 0;
    Pen->Brush.lbStyle = BS_SOLID;
    Pen->Brush.lbColor = Color;
    return Pen;
}

static
PVOID
W32kCreateStockFont(
    _In_ ULONG Index,
    _In_ const LOGFONTW *Logical)
{
    PW32K_GDI_FONT Font;
    HANDLE Handle;

    Font = W32kCreateStockGdiObject(W32kGdiTypeFont, sizeof(*Font), Index, &Handle);
    if (Font == NULL)
        return NULL;
    Font->Logical.elfEnumLogfontEx.elfLogFont = *Logical;
    return Font;
}

static
PVOID
W32kCreateStockPalette(VOID)
{
    PW32K_PALETTE Palette;
    HANDLE Handle;
    ULONG Index;
    static const ULONG Colors[20] =
    {
        0x000000, 0x000080, 0x008000, 0x008080, 0x800000, 0x800080, 0x808000, 0xC0C0C0, 0xC0DCC0, 0xF0CAA6,
        0xF0FBFF, 0xA4A0A0, 0x808080, 0x0000FF, 0x00FF00, 0x00FFFF, 0xFF0000, 0xFF00FF, 0xFFFF00, 0xFFFFFF,
    };

    Palette = W32kCreateStockGdiObject(W32kGdiTypePalette, FIELD_OFFSET(W32K_PALETTE, Storage[RTL_NUMBER_OF(Colors)]),
                                       DEFAULT_PALETTE, &Handle);
    if (Palette == NULL)
        return NULL;
    Palette->Mode = PAL_INDEXED;
    Palette->Flags = W32K_PALETTE_LOGICAL;
    Palette->Count = RTL_NUMBER_OF(Colors);
    Palette->Entries = Palette->Storage;
    for (Index = 0; Index < RTL_NUMBER_OF(Colors); Index++)
        Palette->Entries[Index] = Colors[Index];
    return Palette;
}

static
PVOID
W32kCreateStockColorSpace(VOID)
{
    PW32K_COLORSPACE ColorSpace;
    HANDLE Handle;

    ColorSpace = W32kCreateStockGdiObject(W32kGdiTypeColorSpace, sizeof(*ColorSpace), STOCK_LAST + 1, &Handle);
    if (ColorSpace == NULL)
        return NULL;
    RtlZeroMemory(&ColorSpace->Logical, sizeof(ColorSpace->Logical));
    ColorSpace->Logical.lcsColorSpace.lcsSignature = LCS_SIGNATURE;
    ColorSpace->Logical.lcsColorSpace.lcsVersion = 0x400;
    ColorSpace->Logical.lcsColorSpace.lcsSize = sizeof(LOGCOLORSPACEW);
    ColorSpace->Logical.lcsColorSpace.lcsCSType = LCS_sRGB;
    /* FIXME: the rendering intent of the default colour space is not measured */
    ColorSpace->Logical.lcsColorSpace.lcsIntent = LCS_GM_IMAGES;
    return ColorSpace;
}

NTSTATUS
W32kInitializeGdiObjects(VOID)
{
    PVOID Bitmap;
    PVOID Objects[W32K_GDI_STOCK_COUNT];
    HANDLE Handle;
    ULONG Index;

    PAGED_CODE();

    W32kRegisterGdiCleanup(W32kGdiTypeBrush, W32kCleanupBrush);
    W32kRegisterGdiCleanup(W32kGdiTypePen, W32kCleanupPen);
    W32kRegisterGdiCleanup(W32kGdiTypeExtPen, W32kCleanupPen);
    W32kRegisterGdiCleanup(W32kGdiTypePalette, W32kCleanupPalette);

    RtlZeroMemory(Objects, sizeof(Objects));
    for (Index = WHITE_BRUSH; Index <= NULL_BRUSH; Index++)
        Objects[Index] = W32kCreateStockBrush(Index, &W32kStockBrushes[Index], 0);
    Objects[WHITE_PEN] = W32kCreateStockPen(WHITE_PEN, PS_SOLID, RGB(255, 255, 255));
    Objects[BLACK_PEN] = W32kCreateStockPen(BLACK_PEN, PS_SOLID, RGB(0, 0, 0));
    Objects[NULL_PEN] = W32kCreateStockPen(NULL_PEN, PS_NULL, 0);
    /* TODO: the scaled stock fonts (slots 9, 22 to 24) once the system DPI is not 96 */
    Objects[9] = W32kCreateStockFont(9, &W32kOemFixedFont);
    Objects[OEM_FIXED_FONT] = W32kCreateStockFont(OEM_FIXED_FONT, &W32kOemFixedFont);
    Objects[ANSI_FIXED_FONT] = W32kCreateStockFont(ANSI_FIXED_FONT, &W32kAnsiFixedFont);
    Objects[ANSI_VAR_FONT] = W32kCreateStockFont(ANSI_VAR_FONT, &W32kAnsiVarFont);
    Objects[SYSTEM_FONT] = W32kCreateStockFont(SYSTEM_FONT, &W32kSystemFont);
    Objects[DEVICE_DEFAULT_FONT] = W32kCreateStockFont(DEVICE_DEFAULT_FONT, &W32kDeviceDefaultFont);
    Objects[DEFAULT_PALETTE] = W32kCreateStockPalette();
    Objects[SYSTEM_FIXED_FONT] = W32kCreateStockFont(SYSTEM_FIXED_FONT, &W32kSystemFixedFont);
    Objects[DEFAULT_GUI_FONT] = W32kCreateStockFont(DEFAULT_GUI_FONT, &W32kDefaultGuiFont);
    Objects[DC_BRUSH] = W32kCreateStockBrush(DC_BRUSH, &W32kStockBrushes[WHITE_BRUSH], W32K_BRUSH_DC);
    Objects[DC_PEN] = W32kCreateStockPen(DC_PEN, PS_SOLID, RGB(0, 0, 0));
    if (Objects[DC_PEN] != NULL)
        ((PW32K_GDI_PEN)Objects[DC_PEN])->Flags |= W32K_PEN_DC;

    Objects[STOCK_LAST + 1] = W32kCreateStockColorSpace();
    Bitmap = W32kAllocateBitmap(1, 1, 1, W32K_GDI_CREATE_PUBLIC, W32K_DEFAULT_BITMAP, (HBITMAP *)&Handle);
    Objects[W32K_DEFAULT_BITMAP] = Bitmap;
    Objects[W32K_DEFAULT_BITMAP + 1] = W32kCreateStockFont(W32K_DEFAULT_BITMAP + 1, &W32kSystemFont);
    Objects[W32K_DEFAULT_BITMAP + 2] = W32kCreateStockFont(W32K_DEFAULT_BITMAP + 2, &W32kSystemFixedFont);
    Objects[W32K_DEFAULT_BITMAP + 3] = W32kCreateStockFont(W32K_DEFAULT_BITMAP + 3, &W32kDefaultGuiFont);

    for (Index = 0; Index < RTL_NUMBER_OF(Objects); Index++)
    {
        if (Objects[Index] == NULL)
            return STATUS_NO_MEMORY;
        W32kDereferenceGdiObject(Objects[Index]);
    }
    return STATUS_SUCCESS;
}

typedef struct _W32K_SYSTEM_OBJECT_SESSION
{
    PW32K_GDI_BRUSH W32kSystemBrushes[W32K_SYSTEM_COLOR_COUNT];
    PW32K_GDI_PEN W32kSystemPens[W32K_SYSTEM_COLOR_COUNT];
    PW32K_GDI_BRUSH W32kLightBrushes[W32K_SYSTEM_COLOR_COUNT];
    HBRUSH W32kGrayBrush;
} W32K_SYSTEM_OBJECT_SESSION;

W32K_DEFINE_SESSION_PART(W32kSystemObjectSession, W32K_SYSTEM_OBJECT_SESSION, NULL);

#define W32kSystemObjectSessionOf() W32K_FULL_SESSION(W32kSystemObjectSession, W32K_SYSTEM_OBJECT_SESSION)
#define W32kSystemBrushes (W32kSystemObjectSessionOf()->W32kSystemBrushes)
#define W32kSystemPens (W32kSystemObjectSessionOf()->W32kSystemPens)
#define W32kLightBrushes (W32kSystemObjectSessionOf()->W32kLightBrushes)
#define W32kGrayBrush (W32kSystemObjectSessionOf()->W32kGrayBrush)

static
NTSTATUS
W32kCreateGrayBrush(VOID)
{
    PW32K_GDI_BRUSH Brush;
    PW32K_BITMAP Pattern;
    HBITMAP PatternHandle;
    HANDLE Handle;
    PUCHAR Scan;
    LONG Row;

    PAGED_CODE();
    ASSERT(W32kGrayBrush == NULL);

    Pattern = W32kCreateBitmapObject(8, 8, 1, W32K_GDI_CREATE_PUBLIC | W32K_GDI_CREATE_SYSTEM, &PatternHandle);
    if (Pattern == NULL)
        return STATUS_NO_MEMORY;
    ASSERT(Pattern->Surface.SurfObj.pvScan0 != NULL);
    for (Row = 0; Row < 8; Row++)
    {
        Scan = (PUCHAR)Pattern->Surface.SurfObj.pvScan0 + (LONG_PTR)Row * Pattern->Surface.SurfObj.lDelta;
        Scan[0] = (Row & 1) ? 0xAA : 0x55;
    }

    Brush = W32kCreateGdiObject(W32kGdiTypeBrush, sizeof(*Brush), W32K_GDI_CREATE_PUBLIC | W32K_GDI_CREATE_SYSTEM,
                                &Handle);
    if (Brush == NULL)
    {
        W32kDereferenceGdiObject(Pattern);
        return STATUS_NO_MEMORY;
    }
    Brush->Style = BS_PATTERN;
    Brush->Hatch = (ULONG_PTR)PatternHandle;
    Brush->Pattern = Pattern;
    W32kGrayBrush = (HBRUSH)Handle;
    W32kDereferenceGdiObject(Brush);
    return STATUS_SUCCESS;
}

HBRUSH
W32kGetGrayBrush(VOID)
{
    ASSERT(W32kGrayBrush != NULL);
    return W32kGrayBrush;
}

NTSTATUS
W32kCreateSystemColorObjects(VOID)
{
    HBRUSH Brushes[W32K_SYSTEM_COLOR_COUNT];
    HBRUSH LightBrushes[W32K_SYSTEM_COLOR_COUNT];
    HPEN Pens[W32K_SYSTEM_COLOR_COUNT];
    HANDLE Handle;
    ULONG Index;
    NTSTATUS Status;

    PAGED_CODE();

    for (Index = 0; Index < W32K_SYSTEM_COLOR_COUNT; Index++)
    {
        ASSERT(W32kSystemBrushes[Index] == NULL);
        ASSERT(W32kSystemPens[Index] == NULL);
        W32kSystemBrushes[Index] = W32kCreateGdiObject(W32kGdiTypeBrush, sizeof(W32K_GDI_BRUSH),
                                                       W32K_GDI_CREATE_PUBLIC | W32K_GDI_CREATE_SYSTEM, &Handle);
        if (W32kSystemBrushes[Index] == NULL)
            return STATUS_NO_MEMORY;
        W32kSystemBrushes[Index]->Style = BS_SOLID;
        Brushes[Index] = (HBRUSH)Handle;

        ASSERT(W32kLightBrushes[Index] == NULL);
        W32kLightBrushes[Index] = W32kCreateGdiObject(W32kGdiTypeBrush, sizeof(W32K_GDI_BRUSH),
                                                      W32K_GDI_CREATE_PUBLIC | W32K_GDI_CREATE_SYSTEM, &Handle);
        if (W32kLightBrushes[Index] == NULL)
            return STATUS_NO_MEMORY;
        W32kLightBrushes[Index]->Style = BS_SOLID;
        LightBrushes[Index] = (HBRUSH)Handle;

        W32kSystemPens[Index] = W32kCreateGdiObject(W32kGdiTypePen, sizeof(W32K_GDI_PEN),
                                                    W32K_GDI_CREATE_PUBLIC | W32K_GDI_CREATE_SYSTEM, &Handle);
        if (W32kSystemPens[Index] == NULL)
            return STATUS_NO_MEMORY;
        W32kSystemPens[Index]->Style = PS_SOLID;
        W32kSystemPens[Index]->Width = 1;
        W32kSystemPens[Index]->Brush.lbStyle = BS_SOLID;
        Pens[Index] = (HPEN)Handle;
    }

    Status = W32kCreateGrayBrush();
    if (!NT_SUCCESS(Status))
        return Status;

    W32kSetSystemColorObjects(Brushes, Pens, LightBrushes, W32K_SYSTEM_COLOR_COUNT);
    return STATUS_SUCCESS;
}

VOID
NTAPI
W32kUpdateSystemColorObjects(
    _In_reads_(Count) const COLORREF *Colors,
    _In_reads_(Count) const COLORREF *LightColors,
    _In_ ULONG Count)
{
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Count == W32K_SYSTEM_COLOR_COUNT);

    for (Index = 0; Index < Count && Index < W32K_SYSTEM_COLOR_COUNT; Index++)
    {
        if (W32kSystemBrushes[Index] != NULL)
            WriteULongNoFence(&W32kSystemBrushes[Index]->Color, Colors[Index]);
        if (W32kSystemPens[Index] != NULL)
            WriteULongNoFence(&W32kSystemPens[Index]->Brush.lbColor, Colors[Index]);
        if (W32kLightBrushes[Index] != NULL)
            WriteULongNoFence(&W32kLightBrushes[Index]->Color, LightColors[Index]);
    }
}

PVOID
W32kReferenceStock(
    _In_ ULONG Index)
{
    PVOID Object = W32kGetStockGdiObject(Index);

    ASSERT(Object != NULL);
    return Object;
}

PW32K_GDI_BRUSH
W32kReferenceBrush(
    _In_opt_ HBRUSH Handle)
{
    PW32K_GDI_OBJECT Object = W32kReferenceGdiHandle(Handle, W32kGdiTypeBrush);

    return Object != NULL ? CONTAINING_RECORD(Object, W32K_GDI_BRUSH, Header) : NULL;
}

PW32K_GDI_BRUSH
W32kReferenceClassBrush(
    _In_ ULONG_PTR Background)
{
    PW32K_GDI_BRUSH System;

    if (Background == 0)
        return NULL;
    if (Background <= W32K_SYSTEM_COLOR_COUNT)
    {
        System = W32kUsesLightColor((ULONG)(Background - 1)) ? W32kLightBrushes[Background - 1]
                                                             : W32kSystemBrushes[Background - 1];
        return System != NULL ? W32kReferenceBrush((HBRUSH)System->Header.Handle) : NULL;
    }
    return W32kReferenceBrush((HBRUSH)Background);
}

PW32K_GDI_PEN
W32kReferencePen(
    _In_opt_ HPEN Handle)
{
    PW32K_GDI_OBJECT Object;

    Object = W32kReferenceGdiHandle(Handle, (W32K_GDI_HANDLE_TYPE(Handle) == W32kGdiTypeExtPen) ? W32kGdiTypeExtPen
                                                                                               : W32kGdiTypePen);
    return Object != NULL ? CONTAINING_RECORD(Object, W32K_GDI_PEN, Header) : NULL;
}

PW32K_GDI_FONT
W32kReferenceFont(
    _In_opt_ HFONT Handle)
{
    PW32K_GDI_OBJECT Object = W32kReferenceGdiHandle(Handle, W32kGdiTypeFont);

    return Object != NULL ? CONTAINING_RECORD(Object, W32K_GDI_FONT, Header) : NULL;
}

/* The picture of a window or of a display: a bitmap whose bits belong to the engine */
static
BOOLEAN
W32kIsPicture(
    _In_ const W32K_BITMAP *Bitmap)
{
    return Bitmap->Surface.Display || Bitmap->Surface.WindowProcessId != NULL;
}

/* A bitmap or the picture of a window or display, for functions that do not touch its bits */
PW32K_BITMAP
W32kReferenceBitmapInfo(
    _In_opt_ HBITMAP Handle)
{
    PW32K_GDI_OBJECT Object = W32kReferenceGdiHandle(Handle, W32kGdiTypeBitmap);
    PW32K_BITMAP Bitmap;

    if (Object == NULL)
        return NULL;
    Bitmap = CONTAINING_RECORD(Object, W32K_BITMAP, Surface.Header);
    if (Bitmap->Surface.BitmapCleanup == W32kCleanupBitmap || W32kIsPicture(Bitmap))
        return Bitmap;
    W32kDereferenceGdiObject(Object);
    return NULL;
}

/* Only a bitmap a program or the window manager created */
PW32K_BITMAP
W32kReferenceBitmap(
    _In_opt_ HBITMAP Handle)
{
    PW32K_BITMAP Bitmap = W32kReferenceBitmapInfo(Handle);

    if (Bitmap == NULL)
        return NULL;
    if (Bitmap->Surface.BitmapCleanup != W32kCleanupBitmap)
    {
        W32kDereferenceGdiObject(Bitmap);
        return NULL;
    }
    ASSERT(!W32kIsPicture(Bitmap));
    return Bitmap;
}

/*
 * The same for functions that read or write the bits. A display, and to another process a window that is protected from
 * capture, shows an empty bitmap of its size.
 */
PW32K_BITMAP
W32kReferenceBitmapBits(
    _In_opt_ HBITMAP Handle)
{
    PW32K_BITMAP Bitmap = W32kReferenceBitmapInfo(Handle);
    PW32K_BITMAP Empty;
    HBITMAP EmptyHandle;

    PAGED_CODE();
    if (Bitmap == NULL || Bitmap->Surface.BitmapCleanup == W32kCleanupBitmap)
        return Bitmap;
    ASSERT(W32kIsPicture(Bitmap));
    if (!Bitmap->Surface.Display &&
        (!ReadAcquire(&Bitmap->Surface.Protected) || Bitmap->Surface.WindowProcessId == PsGetCurrentProcessId()))
    {
        ASSERT(Bitmap->Surface.SurfObj.pvScan0 != NULL);
        return Bitmap;
    }

    /* FIXME: what a program writes into the bitmap of a display is lost */
    Empty = NULL;
    if (Bitmap->Info.bmWidth > 0 && Bitmap->Info.bmHeight > 0)
        Empty = W32kCreateBitmapObject(Bitmap->Info.bmWidth, Bitmap->Info.bmHeight, Bitmap->Info.bmBitsPixel,
                                       W32K_GDI_CREATE_PUBLIC, &EmptyHandle);
    W32kDereferenceGdiObject(Bitmap);
    if (Empty != NULL && !W32kDeleteGdiHandle(EmptyHandle, W32kGdiTypeBitmap))
        ASSERT(FALSE);
    return Empty;
}

static
HBRUSH
W32kCreateBrush(
    _In_ ULONG Style,
    _In_ COLORREF Color,
    _In_ ULONG_PTR Hatch,
    _In_opt_ PW32K_BITMAP Pattern,
    _In_opt_ PUSHORT PaletteIndices,
    _In_ ULONG PaletteIndexCount,
    _In_ ULONG Flags)
{
    PW32K_GDI_BRUSH Brush;
    HANDLE Handle;

    PAGED_CODE();
    ASSERT((PaletteIndices != NULL) == (PaletteIndexCount != 0));
    ASSERT(PaletteIndices == NULL || Pattern != NULL);
    ASSERT(!(Flags & ~(W32K_BRUSH_PEN | W32K_BRUSH_PAL_INDICES)));

    Brush = W32kCreateGdiObject(W32kGdiTypeBrush, sizeof(*Brush), 0, &Handle);
    if (Brush == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    Brush->Style = Style;
    Brush->Color = Color;
    Brush->Hatch = Hatch;
    Brush->Flags = Flags;
    Brush->Pattern = Pattern;
    Brush->PaletteIndices = PaletteIndices;
    Brush->PaletteIndexCount = PaletteIndexCount;
    W32kDereferenceGdiObject(Brush);
    return (HBRUSH)Handle;
}

HBRUSH
APIENTRY
NtGdiCreateSolidBrush(
    _In_ COLORREF Color,
    _In_opt_ HBRUSH Reuse)
{
    /* TODO: reuse the brush the client cached when it passes one */
    UNREFERENCED_PARAMETER(Reuse);
    return W32kCreateBrush(BS_SOLID, Color, 0, NULL, NULL, 0, 0);
}

HBRUSH
APIENTRY
NtGdiCreateHatchBrushInternal(
    _In_ ULONG Style,
    _In_ COLORREF Color,
    _In_ BOOL Pen)
{
    if (Style > HS_DIAGCROSS)
    {
        if (Style >= HS_API_MAX)
            return NULL;
        return W32kCreateBrush(BS_SOLID, Color, 0, NULL, NULL, 0, Pen ? W32K_BRUSH_PEN : 0);
    }
    return W32kCreateBrush(BS_HATCHED, Color, Style, NULL, NULL, 0, Pen ? W32K_BRUSH_PEN : 0);
}

static
PW32K_BITMAP
W32kCopyBitmap(
    _In_ PW32K_BITMAP Source)
{
    SURFOBJ *From = &Source->Surface.SurfObj, *To;
    PW32K_PALETTE Palette;
    PW32K_BITMAP Copy;
    HBITMAP Handle;
    ULONG Length;
    W32K_DRAW Draw;
    LONG Row;

    PAGED_CODE();

    Copy = W32kCreateBitmapObject(Source->Info.bmWidth, Source->Info.bmHeight, Source->Info.bmBitsPixel,
                                  W32K_GDI_CREATE_PUBLIC, &Handle);
    if (Copy == NULL)
        return NULL;
    To = &Copy->Surface.SurfObj;
    ASSERT(To->iBitmapFormat == From->iBitmapFormat);
    ASSERT(To->sizlBitmap.cy == From->sizlBitmap.cy);
    Length = (ULONG)min(abs(To->lDelta), abs(From->lDelta));
    for (Row = 0; Row < To->sizlBitmap.cy; Row++)
    {
        RtlCopyMemory((PUCHAR)To->pvScan0 + (LONG_PTR)Row * To->lDelta,
                      (const UCHAR *)From->pvScan0 + (LONG_PTR)Row * From->lDelta, Length);
    }
    /* Only a monochrome DDB has no colors of its own */
    W32kDrawBeginBitmap(Source, &Draw);
    if (!W32kDrawIsMonoDdb(&Draw))
    {
        Palette = Draw.Palette;
        Copy->Palette = EngCreatePalette(Palette->Mode, Palette->Count, Palette->Entries, Palette->Red, Palette->Green,
                                         Palette->Blue);
        if (Copy->Palette == NULL)
        {
            W32kDereferenceGdiObject(Copy);
            Copy = NULL;
        }
    }
    W32kDrawEnd(&Draw);
    if (!W32kDeleteGdiHandle(Handle, W32kGdiTypeBitmap))
        ASSERT(FALSE);
    return Copy;
}

HBRUSH
APIENTRY
NtGdiCreatePatternBrushInternal(
    _In_ HBITMAP BitmapHandle,
    _In_ BOOL Pen,
    _In_ BOOL Is8x8)
{
    PW32K_BITMAP Bitmap, Pattern;
    HBRUSH Brush;

    UNREFERENCED_PARAMETER(Is8x8);

    Bitmap = W32kReferenceBitmapBits(BitmapHandle);
    if (Bitmap == NULL)
        return NULL;
    Pattern = W32kCopyBitmap(Bitmap);
    W32kDereferenceGdiObject(Bitmap);
    if (Pattern == NULL)
        return NULL;

    Brush = W32kCreateBrush(BS_PATTERN, 0, (ULONG_PTR)BitmapHandle, Pattern, NULL, 0, Pen ? W32K_BRUSH_PEN : 0);
    if (Brush == NULL)
        W32kDereferenceGdiObject(Pattern);
    return Brush;
}

HBRUSH
APIENTRY
NtGdiCreateDIBBrush(
    _In_reads_bytes_(Size) PVOID Data,
    _In_ FLONG Usage,
    _In_ UINT Size,
    _In_ BOOL Is8x8,
    _In_ BOOL Pen,
    _In_ PVOID Client)
{
    PW32K_BITMAP Pattern;
    PUSHORT Indices;
    ULONG IndexCount;
    HBITMAP Bitmap;
    HBRUSH Brush;

    UNREFERENCED_PARAMETER(Size);
    UNREFERENCED_PARAMETER(Is8x8);
    UNREFERENCED_PARAMETER(Client);
    if (Data == NULL)
        return NULL;
    if (Usage > DIB_PAL_INDICES)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    Bitmap = W32kCreatePackedDibBitmap(Data, Usage, &Indices, &IndexCount);
    if (Bitmap == NULL)
        return NULL;
    Pattern = W32kReferenceBitmap(Bitmap);
    W32kDeleteGdiHandle(Bitmap, W32kGdiTypeBitmap);
    if (Pattern == NULL)
    {
        if (Indices != NULL)
            ExFreePoolWithTag(Indices, W32K_TAG_GDIFULL);
        return NULL;
    }
    Brush = W32kCreateBrush(BS_DIBPATTERN, 0, (ULONG_PTR)Data, Pattern, Indices, IndexCount,
                            (Pen ? W32K_BRUSH_PEN : 0) | (Usage == DIB_PAL_INDICES ? W32K_BRUSH_PAL_INDICES : 0));
    if (Brush == NULL)
    {
        W32kDereferenceGdiObject(Pattern);
        if (Indices != NULL)
            ExFreePoolWithTag(Indices, W32K_TAG_GDIFULL);
    }
    return Brush;
}

static
HPEN
W32kCreatePen(
    _In_ W32K_GDI_TYPE Type,
    _In_ ULONG Style,
    _In_ ULONG Width,
    _In_ const LOGBRUSH *Brush,
    _In_ ULONG StyleCount,
    _In_reads_opt_(StyleCount) const ULONG *StyleEntries,
    _In_opt_ PW32K_GDI_BRUSH PaintBrush)
{
    PW32K_GDI_PEN Pen;
    HANDLE Handle;

    PAGED_CODE();
    ASSERT(StyleCount <= RTL_NUMBER_OF(Pen->StyleEntries));
    ASSERT(PaintBrush == NULL || Type == W32kGdiTypeExtPen);

    Pen = W32kCreateGdiObject(Type, sizeof(*Pen), 0, &Handle);
    if (Pen == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    Pen->Style = Style;
    Pen->Width = Width;
    Pen->Brush = *Brush;
    Pen->Extended = Type == W32kGdiTypeExtPen;
    Pen->StyleCount = StyleCount;
    if (StyleCount != 0)
        RtlCopyMemory(Pen->StyleEntries, StyleEntries, StyleCount * sizeof(ULONG));
    Pen->PaintBrush = PaintBrush;
    W32kDereferenceGdiObject(Pen);
    return (HPEN)Handle;
}

/* The brush that paints a geometric pen's pattern, kept by the pen without a handle of its own */
static
PW32K_GDI_BRUSH
W32kCreatePenBrush(
    _In_ ULONG BrushStyle,
    _In_ COLORREF Color,
    _In_ ULONG_PTR Hatch)
{
    PW32K_GDI_BRUSH Brush;
    HBRUSH Handle;

    PAGED_CODE();

    switch (BrushStyle)
    {
        case BS_HATCHED:
            ASSERT(Hatch <= HS_DIAGCROSS);
            Handle = NtGdiCreateHatchBrushInternal((ULONG)Hatch, Color, TRUE);
            break;
        case BS_PATTERN:
            Handle = NtGdiCreatePatternBrushInternal((HBITMAP)Hatch, TRUE, FALSE);
            break;
        case BS_DIBPATTERNPT:
            Handle = NtGdiCreateDIBBrush((PVOID)Hatch, Color, 0, FALSE, TRUE, NULL);
            break;
        default:
            ASSERT(FALSE);
            return NULL;
    }
    if (Handle == NULL)
        return NULL;
    Brush = W32kReferenceBrush(Handle);
    ASSERT(Brush != NULL);
    if (!W32kDeleteGdiHandle(Handle, W32kGdiTypeBrush))
        ASSERT(FALSE);
    return Brush;
}

HPEN
APIENTRY
NtGdiCreatePen(
    _In_ INT Style,
    _In_ INT Width,
    _In_ COLORREF Color,
    _In_opt_ HBRUSH Brush)
{
    LOGBRUSH Logical = { BS_SOLID, Color, 0 };
    HANDLE Handle;
    PVOID Stock;

    /* TODO: the brush a pen may be created from */
    UNREFERENCED_PARAMETER(Brush);

    switch (Style)
    {
        case PS_SOLID:
        case PS_DASH:
        case PS_DOT:
        case PS_DASHDOT:
        case PS_DASHDOTDOT:
        case PS_INSIDEFRAME:
            break;
        case PS_NULL:
            Stock = W32kReferenceStock(NULL_PEN);
            Handle = ((PW32K_GDI_OBJECT)Stock)->Handle;
            W32kDereferenceGdiObject(Stock);
            return (HPEN)((ULONG_PTR)Handle | W32K_GDI_HANDLE_STOCK);
        default:
            return NULL;
    }

    return W32kCreatePen(W32kGdiTypePen, (ULONG)Style, (ULONG)(Width < 0 ? -(LONGLONG)Width : Width), &Logical, 0,
                         NULL, NULL);
}

HPEN
APIENTRY
NtGdiExtCreatePen(
    _In_ ULONG Style,
    _In_ ULONG Width,
    _In_ ULONG BrushStyle,
    _In_ ULONG Color,
    _In_ ULONG_PTR ClientHatch,
    _In_ ULONG_PTR Hatch,
    _In_ ULONG StyleCount,
    _In_reads_opt_(StyleCount) const ULONG *StyleBits,
    _In_ ULONG DibSize,
    _In_ BOOL OldStyle,
    _In_opt_ HBRUSH Brush)
{
    ULONG Entries[16];
    LOGBRUSH Logical;
    BOOLEAN HasNegative = FALSE, AllZero = TRUE;
    ULONG Index;
    ULONG Magnitude = (ULONG)((LONG)Width < 0 ? -(LONGLONG)(LONG)Width : Width);
    PW32K_GDI_BRUSH Paint = NULL;
    HPEN Pen;

    UNREFERENCED_PARAMETER(DibSize);
    UNREFERENCED_PARAMETER(OldStyle);
    UNREFERENCED_PARAMETER(Brush);

    if ((StyleCount != 0 || StyleBits != NULL) && (Style & PS_STYLE_MASK) != PS_USERSTYLE)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    if ((Style & PS_ENDCAP_MASK) > PS_ENDCAP_FLAT || (Style & PS_JOIN_MASK) > PS_JOIN_MITER ||
        (Style & PS_TYPE_MASK) > PS_GEOMETRIC)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    switch (Style & PS_STYLE_MASK)
    {
        case PS_NULL:
            return NtGdiCreatePen(PS_NULL, 0, Color, NULL);
        case PS_SOLID:
        case PS_DASH:
        case PS_DOT:
        case PS_DASHDOT:
        case PS_DASHDOTDOT:
            break;
        case PS_USERSTYLE:
            if ((LONG)StyleCount <= 0)
                return NULL;
            if (StyleCount > RTL_NUMBER_OF(Entries) || StyleBits == NULL)
            {
                W32kSetLastError(ERROR_INVALID_PARAMETER);
                return NULL;
            }
            _SEH2_TRY
            {
                ProbeForRead((PVOID)StyleBits, StyleCount * sizeof(ULONG), sizeof(ULONG));
                RtlCopyMemory(Entries, StyleBits, StyleCount * sizeof(ULONG));
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                _SEH2_YIELD(return NULL);
            }
            _SEH2_END;
            if ((Style & PS_TYPE_MASK) == PS_GEOMETRIC)
            {
                for (Index = 0; Index < StyleCount; Index++)
                {
                    HasNegative = HasNegative || (LONG)Entries[Index] < 0;
                    AllZero = AllZero && Entries[Index] == 0;
                }
                if (AllZero || HasNegative)
                {
                    W32kSetLastError(ERROR_INVALID_PARAMETER);
                    return NULL;
                }
            }
            break;
        case PS_INSIDEFRAME:
            if ((Style & PS_TYPE_MASK) != PS_GEOMETRIC)
            {
                W32kSetLastError(ERROR_INVALID_PARAMETER);
                return NULL;
            }
            break;
        case PS_ALTERNATE:
            if ((Style & PS_TYPE_MASK) == PS_GEOMETRIC)
            {
                W32kSetLastError(ERROR_INVALID_PARAMETER);
                return NULL;
            }
            break;
        default:
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            return NULL;
    }

    if ((Style & PS_TYPE_MASK) == PS_GEOMETRIC)
    {
        if (BrushStyle == BS_NULL)
            return NtGdiCreatePen(PS_NULL, 0, 0, NULL);
    }
    else if (Magnitude != 1 || BrushStyle != BS_SOLID)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    if (BrushStyle == BS_PATTERN8X8)
        BrushStyle = BS_PATTERN;
    Logical.lbStyle = BrushStyle;
    Logical.lbColor = Color;
    Logical.lbHatch = ClientHatch;
    switch (BrushStyle)
    {
        case BS_SOLID:
        case BS_HOLLOW:
            break;
        case BS_HATCHED:
            if (Hatch >= HS_API_MAX)
            {
                W32kSetLastError(ERROR_INVALID_PARAMETER);
                return NULL;
            }
            if (Hatch > HS_DIAGCROSS)
            {
                Logical.lbStyle = BS_SOLID;
                break;
            }
            Paint = W32kCreatePenBrush(BS_HATCHED, Color, Hatch);
            if (Paint == NULL)
                return NULL;
            break;
        case BS_PATTERN:
        case BS_DIBPATTERNPT:
            Logical.lbColor = 0;
            Paint = W32kCreatePenBrush(BrushStyle, Color, Hatch);
            if (Paint == NULL)
            {
                W32kSetLastError(ERROR_INVALID_PARAMETER);
                return NULL;
            }
            break;
        default:
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            return NULL;
    }

    Pen = W32kCreatePen(W32kGdiTypeExtPen, Style, Magnitude, &Logical,
                        (Style & PS_STYLE_MASK) == PS_USERSTYLE ? StyleCount : 0, Entries, Paint);
    if (Pen == NULL && Paint != NULL)
        W32kDereferenceGdiObject(Paint);
    return Pen;
}

HFONT
APIENTRY
NtGdiHfontCreate(
    _In_reads_bytes_(Size) const VOID *Logical,
    _In_ ULONG Size,
    _In_ ULONG Type,
    _In_ ULONG Flags,
    _In_opt_ PVOID Data)
{
    PW32K_GDI_FONT Font;
    ENUMLOGFONTEXDVW Local;
    HANDLE Handle;

    UNREFERENCED_PARAMETER(Type);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(Data);

    if (Logical == NULL)
        return NULL;
    if (Size != sizeof(ENUMLOGFONTEXDVW) && Size != sizeof(ENUMLOGFONTEXW) && Size != sizeof(LOGFONTW))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    RtlZeroMemory(&Local, sizeof(Local));
    _SEH2_TRY
    {
        ProbeForRead((PVOID)Logical, Size, sizeof(ULONG));
        if (Size == sizeof(LOGFONTW))
            Local.elfEnumLogfontEx.elfLogFont = *(const LOGFONTW *)Logical;
        else if (Size == sizeof(ENUMLOGFONTEXW))
            Local.elfEnumLogfontEx = *(const ENUMLOGFONTEXW *)Logical;
        else
            Local = *(const ENUMLOGFONTEXDVW *)Logical;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return NULL);
    }
    _SEH2_END;
    if (Local.elfDesignVector.dvNumAxes > MM_MAX_NUMAXES)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    RtlZeroMemory(&Local.elfDesignVector.dvValues[Local.elfDesignVector.dvNumAxes],
                  (MM_MAX_NUMAXES - Local.elfDesignVector.dvNumAxes) * sizeof(LONG));

    /* TODO: the design vector axes are kept but not applied when the font is realized */
    Font = W32kCreateGdiObject(W32kGdiTypeFont, sizeof(*Font), 0, &Handle);
    if (Font == NULL)
        return NULL;
    Font->Logical = Local;
    W32kDereferenceGdiObject(Font);
    return (HFONT)Handle;
}

HBITMAP
APIENTRY
NtGdiCreateBitmap(
    _In_ INT Width,
    _In_ INT Height,
    _In_ UINT Planes,
    _In_ UINT BitsPerPixel,
    _In_opt_ PBYTE Bits)
{
    PW32K_BITMAP Bitmap;
    HBITMAP Handle;
    ULONG Stride, Row, Ddb;
    PUCHAR Target;

    if (Height < 0 && Bits != NULL)
        return NULL;
    if (Width <= 0 || Width > 0x7FFFFFF || Height <= 0)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    if ((ULONGLONG)Planes * BitsPerPixel > 32)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    BitsPerPixel *= Planes;

    if (BitsPerPixel <= 1)
        BitsPerPixel = 1;
    else if (BitsPerPixel <= 4)
        BitsPerPixel = 4;
    else if (BitsPerPixel <= 8)
        BitsPerPixel = 8;
    else if (BitsPerPixel <= 16)
        BitsPerPixel = 16;
    else if (BitsPerPixel <= 24)
        BitsPerPixel = 24;
    else if (BitsPerPixel <= 32)
        BitsPerPixel = 32;
    else
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    /* The rows of a surface are aligned to 32 bits; together with the object they stay below 2 GB */
    if ((((ULONGLONG)Width * BitsPerPixel + 31) / 32 * sizeof(ULONG)) * (ULONG)Height > MAXLONG - sizeof(*Bitmap))
        return NULL;

    Bitmap = W32kCreateBitmapObject(Width, Height, BitsPerPixel, 0, &Handle);
    if (Bitmap == NULL)
        return NULL;

    if (Bits != NULL)
    {
        Stride = (ULONG)Bitmap->Surface.SurfObj.lDelta;
        Ddb = (ULONG)Bitmap->Info.bmWidthBytes;
        ASSERT(Ddb <= Stride);
        Target = Bitmap->Surface.SurfObj.pvScan0;
        _SEH2_TRY
        {
            ProbeForRead(Bits, (SIZE_T)Ddb * (ULONG)Height, 1);
            for (Row = 0; Row < (ULONG)Height; Row++)
                RtlCopyMemory(Target + (SIZE_T)Row * Stride, Bits + (SIZE_T)Row * Ddb, Ddb);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            NOTHING;
        }
        _SEH2_END;
    }

    W32kDereferenceGdiObject(Bitmap);
    return Handle;
}

static
INT
W32kGetObjectSize(
    _In_ HANDLE Handle)
{
    PW32K_GDI_PEN Pen;
    INT Size;

    switch (W32K_GDI_HANDLE_TYPE(Handle))
    {
        case W32kGdiTypeBrush:
            return sizeof(LOGBRUSH);
        case W32kGdiTypePen:
            return sizeof(LOGPEN);
        case W32kGdiTypeFont:
            return sizeof(LOGFONTW);
        case W32kGdiTypeBitmap:
            return sizeof(BITMAP);
        case W32kGdiTypePalette:
            return sizeof(WORD);
        case W32kGdiTypeExtPen:
            Pen = W32kReferencePen(Handle);
            if (Pen == NULL)
            {
                W32kSetLastError(ERROR_INVALID_PARAMETER);
                return 0;
            }
            Size = (INT)(FIELD_OFFSET(EXTLOGPEN, elpStyleEntry) + Pen->StyleCount * sizeof(ULONG));
            W32kDereferenceGdiObject(Pen);
            return Size;
        case W32kGdiTypeColorSpace:
            W32kSetLastError(ERROR_INSUFFICIENT_BUFFER);
            return 0;
        default:
            return 0;
    }
}

static
INT
W32kGetObject(
    _In_ HANDLE Handle,
    _In_ INT Count,
    _Out_writes_bytes_opt_(Count) PVOID Buffer)
{
    union
    {
        LOGBRUSH Brush;
        LOGPEN Pen;
        EXTLOGPEN ExtPen;
        ULONG ExtPenBuffer[(sizeof(EXTLOGPEN) + 16 * sizeof(ULONG)) / sizeof(ULONG)];
        ENUMLOGFONTEXDVW Font;
        DIBSECTION Section;
        WORD PaletteCount;
        LOGCOLORSPACEW ColorSpace;
    } Local;
    PW32K_GDI_BRUSH Brush;
    PW32K_GDI_PEN Pen;
    PW32K_GDI_FONT Font;
    PW32K_BITMAP Bitmap;
    PW32K_GDI_OBJECT Object;
    INT Result;
    INT Size;

    switch (W32K_GDI_HANDLE_TYPE(Handle))
    {
        case W32kGdiTypeDc:
        case W32kGdiTypeRegion:
        case W32kGdiTypeEnhMetaDc:
        case W32kGdiTypeMetafile:
        case W32kGdiTypeEnhMetafile:
            W32kSetLastError(ERROR_INVALID_HANDLE);
            return 0;
        default:
            break;
    }
    if (Buffer == NULL)
        return W32kGetObjectSize(Handle);
    if (Count < 0)
        Count = MAXLONG;

    RtlZeroMemory(&Local, sizeof(Local));
    switch (W32K_GDI_HANDLE_TYPE(Handle))
    {
        case W32kGdiTypeBrush:
            Brush = W32kReferenceBrush(Handle);
            if (Brush == NULL)
            {
                W32kSetLastError(ERROR_INVALID_PARAMETER);
                return 0;
            }
            Local.Brush.lbStyle = Brush->Style;
            Local.Brush.lbColor = Brush->Color;
            Local.Brush.lbHatch = Brush->Hatch;
            W32kDereferenceGdiObject(Brush);
            Result = sizeof(LOGBRUSH);
            Size = min(Count, (INT)sizeof(LOGBRUSH));
            break;
        case W32kGdiTypePen:
            Pen = W32kReferencePen(Handle);
            if (Pen == NULL)
            {
                W32kSetLastError(ERROR_INVALID_PARAMETER);
                return 0;
            }
            if (Count < (INT)sizeof(LOGPEN))
                Size = 0;
            else if ((Pen->Style & PS_STYLE_MASK) == PS_NULL && Count == (INT)sizeof(EXTLOGPEN))
            {
                Local.ExtPen.elpPenStyle = Pen->Style;
                Local.ExtPen.elpBrushStyle = Pen->Brush.lbStyle;
                Local.ExtPen.elpColor = Pen->Brush.lbColor;
                Local.ExtPen.elpHatch = Pen->Brush.lbHatch;
                Size = sizeof(EXTLOGPEN);
            }
            else
            {
                Local.Pen.lopnStyle = Pen->Style;
                Local.Pen.lopnColor = Pen->Brush.lbColor;
                Local.Pen.lopnWidth.x = (LONG)Pen->Width;
                Size = sizeof(LOGPEN);
            }
            W32kDereferenceGdiObject(Pen);
            Result = Size;
            break;
        case W32kGdiTypeExtPen:
            Pen = W32kReferencePen(Handle);
            if (Pen == NULL)
            {
                W32kSetLastError(ERROR_INVALID_PARAMETER);
                return 0;
            }
            ASSERT(Pen->StyleCount <= 16);
            Size = (INT)(FIELD_OFFSET(EXTLOGPEN, elpStyleEntry) + Pen->StyleCount * sizeof(ULONG));
            Local.ExtPen.elpPenStyle = Pen->Style;
            Local.ExtPen.elpWidth = Pen->Width;
            Local.ExtPen.elpBrushStyle = Pen->Brush.lbStyle;
            Local.ExtPen.elpColor = Pen->Brush.lbColor;
            Local.ExtPen.elpHatch = Pen->Brush.lbHatch;
            Local.ExtPen.elpNumEntries = Pen->StyleCount;
            RtlCopyMemory(Local.ExtPen.elpStyleEntry, Pen->StyleEntries, Pen->StyleCount * sizeof(ULONG));
            W32kDereferenceGdiObject(Pen);
            if (Count < Size)
                return 0;
            Result = Size;
            break;
        case W32kGdiTypeFont:
            Font = W32kReferenceFont(Handle);
            if (Font == NULL)
                return 0;
            Local.Font = Font->Logical;
            W32kDereferenceGdiObject(Font);
            ASSERT(Local.Font.elfDesignVector.dvNumAxes <= MM_MAX_NUMAXES);
            Size = (INT)(FIELD_OFFSET(ENUMLOGFONTEXDVW, elfDesignVector.dvValues) +
                         Local.Font.elfDesignVector.dvNumAxes * sizeof(LONG));
            Size = min(Count, Size);
            Result = Size;
            break;
        case W32kGdiTypeBitmap:
            Bitmap = W32kReferenceBitmapInfo(Handle);
            if (Bitmap == NULL)
                return 0;
            Local.Section.dsBm = Bitmap->Info;
            if (Bitmap->Dib.Present && Count >= (INT)sizeof(DIBSECTION))
            {
                Local.Section.dsBmih = Bitmap->Dib.Header;
                Local.Section.dsBmih.biHeight = abs(Local.Section.dsBmih.biHeight);
                RtlCopyMemory(Local.Section.dsBitfields, Bitmap->Dib.Bitfields, sizeof(Bitmap->Dib.Bitfields));
                Local.Section.dshSection = Bitmap->Dib.Section;
                Local.Section.dsOffset = Bitmap->Dib.Offset;
                Size = sizeof(DIBSECTION);
            }
            else
            {
                Size = sizeof(BITMAP);
            }
            W32kDereferenceGdiObject(Bitmap);
            if (Count < (INT)sizeof(BITMAP))
                return 0;
            Result = Size;
            break;
        case W32kGdiTypePalette:
            Object = W32kReferenceGdiHandle(Handle, W32kGdiTypePalette);
            if (Object == NULL)
                return 0;
            Local.PaletteCount = (WORD)CONTAINING_RECORD(Object, W32K_PALETTE, Header)->Count;
            W32kDereferenceGdiObject(Object);
            if (Count < (INT)sizeof(WORD))
                return 0;
            Size = sizeof(WORD);
            Result = Size;
            break;
        case W32kGdiTypeColorSpace:
            if (Count < (INT)sizeof(LOGCOLORSPACEW))
            {
                W32kSetLastError(ERROR_INSUFFICIENT_BUFFER);
                return 0;
            }
            Object = W32kReferenceGdiHandle(Handle, W32kGdiTypeColorSpace);
            if (Object == NULL)
            {
                W32kSetLastError(ERROR_INVALID_PARAMETER);
                return 0;
            }
            Local.ColorSpace = CONTAINING_RECORD(Object, W32K_COLORSPACE, Header)->Logical.lcsColorSpace;
            W32kDereferenceGdiObject(Object);
            Size = sizeof(LOGCOLORSPACEW);
            Result = Size;
            break;
        default:
            return 0;
    }

    if (Size <= 0)
        return 0;
    ASSERT(Size <= (INT)sizeof(Local));
    ASSERT(Size <= Count);
    _SEH2_TRY
    {
        ProbeForWrite(Buffer, (SIZE_T)Size, 1);
        RtlCopyMemory(Buffer, &Local, (SIZE_T)Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return 0);
    }
    _SEH2_END;
    return Result;
}

INT
APIENTRY
NtGdiExtGetObjectW(
    _In_ HANDLE Handle,
    _In_ INT Count,
    _Out_writes_bytes_opt_(Count) PVOID Buffer)
{
    return W32kGetObject((HANDLE)((ULONG_PTR)Handle & ~(ULONG_PTR)W32K_GDI_HANDLE_STOCK), Count, Buffer);
}

HANDLE
APIENTRY
NtGdiCreateClientObj(
    _In_ ULONG Type)
{
    PW32K_GDI_OBJECT Object;
    HANDLE Handle;

    if ((Type & 0xFFFF) != 0)
        return NULL;
    switch ((Type >> 16) & 0x7F)
    {
        case W32kGdiTypeMetafile:
        case W32kGdiTypeEnhMetafile:
        case W32kGdiTypeMetaDc:
            break;
        default:
            return NULL;
    }
    Object = W32kCreateGdiObject((W32K_GDI_TYPE)((Type >> 16) & 0x7F), sizeof(*Object), 0, &Handle);
    if (Object == NULL)
        return NULL;
    W32kDereferenceGdiObject(Object);
    return Handle;
}

BOOL
APIENTRY
NtGdiDeleteClientObj(
    _In_ HANDLE Handle)
{
    switch (W32K_GDI_HANDLE_TYPE(Handle))
    {
        case W32kGdiTypeMetafile:
        case W32kGdiTypeEnhMetafile:
        case W32kGdiTypeMetaDc:
            return W32kDeleteGdiHandle(Handle, (W32K_GDI_TYPE)W32K_GDI_HANDLE_TYPE(Handle));
        default:
            return FALSE;
    }
}

BOOL
APIENTRY
NtGdiUnrealizeObject(
    _In_ HANDLE Handle)
{
    PW32K_GDI_OBJECT Object;
    ULONG Type;

    Handle = (HANDLE)((ULONG_PTR)Handle & ~(ULONG_PTR)W32K_GDI_HANDLE_STOCK);
    Type = W32K_GDI_HANDLE_TYPE(Handle);
    switch (Type)
    {
        case W32kGdiTypeDc:
        case W32kGdiTypeRegion:
        case W32kGdiTypePalette:
        case W32kGdiTypeBitmap:
        case W32kGdiTypeFont:
        case W32kGdiTypeBrush:
        case W32kGdiTypeEnhMetaDc:
        case W32kGdiTypeMetafile:
        case W32kGdiTypePen:
        case W32kGdiTypeEnhMetafile:
        case W32kGdiTypeExtPen:
        case W32kGdiTypeMetaDc:
            break;
        default:
            return FALSE;
    }
    Object = W32kReferenceGdiHandle(Handle, (W32K_GDI_TYPE)Type);
    if (Object == NULL)
        return FALSE;
    /* TODO: map a palette again on its next realization once palette-managed devices exist */
    W32kDereferenceGdiObject(Object);
    return TRUE;
}

BOOL
APIENTRY
NtGdiFlush(VOID)
{
    return TRUE;
}

BOOL
APIENTRY
NtGdiInit(VOID)
{
    return W32kGetCurrentProcess() != NULL;
}

HBITMAP
APIENTRY
NtGdiGetObjectBitmapHandle(
    _In_ HBRUSH Handle,
    _Out_ UINT *Usage)
{
    PW32K_GDI_BRUSH Brush;
    HBITMAP Result = NULL;

    Brush = W32kReferenceBrush(Handle);
    if (Brush == NULL)
        return NULL;
    if (Brush->Style == BS_PATTERN)
        Result = (HBITMAP)Brush->Hatch;
    /* FIXME: a DIB pattern brush keeps no bitmap handle, so it returns none */
    W32kDereferenceGdiObject(Brush);
    if (Result == NULL)
        return NULL;
    _SEH2_TRY
    {
        ProbeForWrite(Usage, sizeof(*Usage), sizeof(ULONG));
        *Usage = DIB_RGB_COLORS;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Result = NULL;
    }
    _SEH2_END;
    return Result;
}

static const COLORREF W32kEnumColors[] =
{
    RGB(0x00, 0x00, 0x00), RGB(0xFF, 0xFF, 0xFF), RGB(0xFF, 0x00, 0x00), RGB(0x00, 0xFF, 0x00),
    RGB(0x00, 0x00, 0xFF), RGB(0xFF, 0xFF, 0x00), RGB(0xFF, 0x00, 0xFF), RGB(0x00, 0xFF, 0xFF),
    RGB(0x80, 0x00, 0x00), RGB(0x00, 0x80, 0x00), RGB(0x80, 0x80, 0x00), RGB(0x00, 0x00, 0x80),
    RGB(0x80, 0x00, 0x80), RGB(0x00, 0x80, 0x80), RGB(0x80, 0x80, 0x80), RGB(0xC0, 0xC0, 0xC0)
};

#define W32K_ENUM_HATCHES (HS_DIAGCROSS - HS_HORIZONTAL + 1)

/* FIXME: the sixteen solid colours and the black hatches stand in for the objects the device enumerates */
ULONG
APIENTRY
NtGdiEnumObjects(
    _In_ HDC Handle,
    _In_ INT ObjectType,
    _In_ ULONG Size,
    _Out_writes_bytes_opt_(Size) PVOID Buffer)
{
    ULONG Count, Element, Fit, Index;
    PW32K_DC Dc;

    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return 0;
    W32kUnlockDc(Dc);
    switch (ObjectType)
    {
        case OBJ_PEN:
            Count = RTL_NUMBER_OF(W32kEnumColors);
            Element = sizeof(LOGPEN);
            break;
        case OBJ_BRUSH:
            Count = RTL_NUMBER_OF(W32kEnumColors) + W32K_ENUM_HATCHES;
            Element = sizeof(LOGBRUSH);
            break;
        default:
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            return 0;
    }
    if (Buffer == NULL)
        return Count;
    Fit = min(Count, Size / Element);
    _SEH2_TRY
    {
        ProbeForWrite(Buffer, (SIZE_T)Fit * Element, sizeof(ULONG));
        for (Index = 0; Index < Fit; Index++)
        {
            if (ObjectType == OBJ_PEN)
            {
                LOGPEN *Pen = (LOGPEN *)Buffer + Index;

                Pen->lopnStyle = PS_SOLID;
                Pen->lopnWidth.x = 1;
                Pen->lopnWidth.y = 0;
                Pen->lopnColor = W32kEnumColors[Index];
            }
            else
            {
                LOGBRUSH *Brush = (LOGBRUSH *)Buffer + Index;

                if (Index < RTL_NUMBER_OF(W32kEnumColors))
                {
                    Brush->lbStyle = BS_SOLID;
                    Brush->lbColor = W32kEnumColors[Index];
                    Brush->lbHatch = 0;
                }
                else
                {
                    Brush->lbStyle = BS_HATCHED;
                    Brush->lbColor = RGB(0, 0, 0);
                    Brush->lbHatch = HS_HORIZONTAL + (Index - RTL_NUMBER_OF(W32kEnumColors));
                }
            }
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Fit = 0;
    }
    _SEH2_END;
    return Fit;
}

/* FIXME: the results of the services below stand in until measured */
ULONG_PTR
APIENTRY
NtGdiInit2(VOID)
{
    return (ULONG_PTR)NtGdiInit();
}

BOOL
APIENTRY
NtGdiDisableUMPDSandboxing(VOID)
{
    /* TODO: sandbox the user-mode printer drivers; none runs sandboxed yet, so there is nothing to turn off */
    return TRUE;
}

NTSTATUS
APIENTRY
NtGdiSetUMPDSandboxState(
    _In_ BOOL Enabled)
{
    UNREFERENCED_PARAMETER(Enabled);
    return STATUS_SUCCESS;
}

BOOL
APIENTRY
NtGdiDrawStream(
    _In_ HDC Handle,
    _In_ ULONG Size,
    _In_reads_bytes_(Size) PVOID Stream)
{
    /* TODO: draw the theme draw streams uxtheme builds */
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Size);
    UNREFERENCED_PARAMETER(Stream);
    return FALSE;
}

NTSTATUS
APIENTRY
NtGdiGetStats(
    _In_ HANDLE Process,
    _In_ INT Index,
    _In_ INT PidType,
    _Out_writes_bytes_(Size) PVOID Results,
    _In_ UINT Size)
{
    /* TODO: the GDI object statistics */
    UNREFERENCED_PARAMETER(Process);
    UNREFERENCED_PARAMETER(Index);
    UNREFERENCED_PARAMETER(PidType);
    UNREFERENCED_PARAMETER(Results);
    UNREFERENCED_PARAMETER(Size);
    return STATUS_NOT_SUPPORTED;
}

/* FIXME: the object type and the size limit of a server metafile stand in until measured */
#define W32K_SERVER_METAFILE_MAX_DATA (64UL * 1024UL * 1024UL)

typedef struct _W32K_SERVER_METAFILE
{
    W32K_GDI_OBJECT Header;
    DWORD Type;
    DWORD MapMode;
    DWORD XExtent;
    DWORD YExtent;
    ULONG Size;
    UCHAR Data[ANYSIZE_ARRAY];
} W32K_SERVER_METAFILE, *PW32K_SERVER_METAFILE;

HANDLE
APIENTRY
NtGdiCreateServerMetaFile(
    _In_ DWORD Type,
    _In_ ULONG Size,
    _In_reads_bytes_(Size) LPBYTE Data,
    _In_ DWORD MapMode,
    _In_ DWORD XExtent,
    _In_ DWORD YExtent)
{
    PW32K_SERVER_METAFILE Metafile;
    NTSTATUS Status = STATUS_SUCCESS;
    HANDLE Handle;

    PAGED_CODE();

    if (Size == 0 || Size > W32K_SERVER_METAFILE_MAX_DATA || Data == NULL)
        return NULL;
    Metafile = W32kCreateGdiObject(W32kGdiTypeMetafile,
                                   FIELD_OFFSET(W32K_SERVER_METAFILE, Data) + Size,
                                   0,
                                   &Handle);
    if (Metafile == NULL)
        return NULL;
    Metafile->Type = Type;
    Metafile->MapMode = MapMode;
    Metafile->XExtent = XExtent;
    Metafile->YExtent = YExtent;
    Metafile->Size = Size;
    _SEH2_TRY
    {
        ProbeForRead(Data, Size, sizeof(UCHAR));
        RtlCopyMemory(Metafile->Data, Data, Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    W32kDereferenceGdiObject(Metafile);
    if (!NT_SUCCESS(Status))
    {
        W32kDeleteGdiHandle(Handle, W32kGdiTypeMetafile);
        return NULL;
    }
    return Handle;
}

ULONG
APIENTRY
NtGdiGetServerMetaFileBits(
    _In_ HANDLE Handle,
    _In_ ULONG Size,
    _Out_writes_bytes_opt_(Size) LPBYTE Data,
    _Out_ PDWORD Type,
    _Out_ PDWORD MapMode,
    _Out_ PDWORD XExtent,
    _Out_ PDWORD YExtent)
{
    PW32K_SERVER_METAFILE Metafile;
    ULONG Result;

    PAGED_CODE();

    Metafile = W32kReferenceGdiHandle(Handle, W32kGdiTypeMetafile);
    if (Metafile == NULL)
        return 0;
    Result = Metafile->Size;
    _SEH2_TRY
    {
        if (Data != NULL)
        {
            if (Size < Metafile->Size)
            {
                Result = 0;
            }
            else
            {
                ProbeForWrite(Data, Metafile->Size, sizeof(UCHAR));
                RtlCopyMemory(Data, Metafile->Data, Metafile->Size);
            }
        }
        if (Result != 0)
        {
            ProbeForWrite(Type, sizeof(*Type), sizeof(DWORD));
            ProbeForWrite(MapMode, sizeof(*MapMode), sizeof(DWORD));
            ProbeForWrite(XExtent, sizeof(*XExtent), sizeof(DWORD));
            ProbeForWrite(YExtent, sizeof(*YExtent), sizeof(DWORD));
            *Type = Metafile->Type;
            *MapMode = Metafile->MapMode;
            *XExtent = Metafile->XExtent;
            *YExtent = Metafile->YExtent;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Result = 0;
    }
    _SEH2_END;
    W32kDereferenceGdiObject(Metafile);
    return Result;
}

NTSTATUS
APIENTRY
NtGdiEnsureDpiDepDefaultGuiFontForPlateau(
    _In_ INT Dpi)
{
    /* TODO: a DEFAULT_GUI_FONT for each DPI plateau; every plateau shares the 96 DPI font */
    if (Dpi <= 0)
        return STATUS_INVALID_PARAMETER;
    return STATUS_SUCCESS;
}

NTSTATUS
APIENTRY
NtGdiGetCurrentDpiInfo(
    _In_ HMONITOR Monitor,
    _Out_ PVOID Information)
{
    /* TODO: DPI_INFORMATION has no published layout */
    UNREFERENCED_PARAMETER(Monitor);
    UNREFERENCED_PARAMETER(Information);
    return STATUS_NOT_SUPPORTED;
}
