/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Drawing calls the window manager makes with kernel buffers: rectangles, colors, bitmaps and text
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "draw.h"

#define W32K_TAG_KGDI 'gK3W'

HBRUSH
W32kKSysBrush(
    _In_opt_ HBRUSH Brush)
{
    if ((ULONG_PTR)Brush != 0 && (ULONG_PTR)Brush <= (ULONG_PTR)(COLOR_MENUBAR + 1))
        return W32kGetSysColorBrush((INT)((ULONG_PTR)Brush - 1));
    return Brush;
}

BOOL
W32kKFillRect(
    _In_ HDC Dc,
    _In_ const RECT *Rect,
    _In_opt_ HBRUSH Brush)
{
    HGDIOBJ Previous;

    Previous = NtGdiSelectBrush(Dc, W32kKSysBrush(Brush));
    NtGdiPatBlt(Dc, Rect->left, Rect->top, Rect->right - Rect->left, Rect->bottom - Rect->top, PATCOPY);
    if (Previous != NULL)
        NtGdiSelectBrush(Dc, Previous);
    return TRUE;
}

BOOL
W32kKFrameRect(
    _In_ HDC Dc,
    _In_ const RECT *Rect,
    _In_opt_ HBRUSH Brush)
{
    HGDIOBJ Previous;

    if (Rect->left >= Rect->right || Rect->top >= Rect->bottom)
        return FALSE;
    Previous = NtGdiSelectBrush(Dc, W32kKSysBrush(Brush));
    if (Previous == NULL)
        return FALSE;
    NtGdiPatBlt(Dc, Rect->left, Rect->top, 1, Rect->bottom - Rect->top, PATCOPY);
    NtGdiPatBlt(Dc, Rect->right - 1, Rect->top, 1, Rect->bottom - Rect->top, PATCOPY);
    NtGdiPatBlt(Dc, Rect->left, Rect->top, Rect->right - Rect->left, 1, PATCOPY);
    NtGdiPatBlt(Dc, Rect->left, Rect->bottom - 1, Rect->right - Rect->left, 1, PATCOPY);
    NtGdiSelectBrush(Dc, Previous);
    return TRUE;
}

BOOL
W32kKInvertRect(
    _In_ HDC Dc,
    _In_ const RECT *Rect)
{
    return NtGdiPatBlt(Dc, Rect->left, Rect->top, Rect->right - Rect->left, Rect->bottom - Rect->top, DSTINVERT);
}

static
ULONG
W32kKExchangeAttr(
    _In_ HDC Handle,
    _In_ ULONG Field,
    _In_ ULONG Value,
    _In_ ULONG Failure)
{
    W32K_DC_ATTR Attr;
    PW32K_DC Dc;
    ULONG Previous;

    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return Failure;
    W32kDcReadAttr(Dc, &Attr);
    switch (Field)
    {
        case 0:
            Previous = Attr.TextColor;
            Attr.TextColor = Value;
            break;
        case 1:
            Previous = Attr.BackgroundColor;
            Attr.BackgroundColor = Value;
            break;
        case 2:
            Previous = Attr.BackgroundMode;
            Attr.BackgroundMode = (USHORT)Value;
            break;
        default:
            ASSERT(Field == 3);
            Previous = Attr.TextAlign;
            Attr.TextAlign = (USHORT)Value;
            break;
    }
    W32kDcWriteAttr(Dc, &Attr);
    W32kUnlockDc(Dc);
    return Previous;
}

COLORREF
W32kKSetTextColor(
    _In_ HDC Dc,
    _In_ COLORREF Color)
{
    return W32kKExchangeAttr(Dc, 0, Color, CLR_INVALID);
}

COLORREF
W32kKSetBkColor(
    _In_ HDC Dc,
    _In_ COLORREF Color)
{
    return W32kKExchangeAttr(Dc, 1, Color, CLR_INVALID);
}

INT
W32kKSetBkMode(
    _In_ HDC Dc,
    _In_ INT Mode)
{
    if (Mode != TRANSPARENT && Mode != OPAQUE)
        return 0;
    return (INT)W32kKExchangeAttr(Dc, 2, (ULONG)Mode, 0);
}

UINT
W32kKSetTextAlign(
    _In_ HDC Dc,
    _In_ UINT Align)
{
    return W32kKExchangeAttr(Dc, 3, Align, GDI_ERROR);
}

BOOL
W32kKGetBitmap(
    _In_ HBITMAP Handle,
    _Out_ BITMAP *Info)
{
    PW32K_BITMAP Bitmap;

    RtlZeroMemory(Info, sizeof(*Info));
    Bitmap = W32kReferenceBitmap(Handle);
    if (Bitmap == NULL)
        return FALSE;
    *Info = Bitmap->Info;
    Info->bmBits = NULL;
    W32kDereferenceGdiObject(Bitmap);
    return TRUE;
}

/* DrawText runs in user32: the user lock is released for the call, so the caller revalidates what it holds */
INT
W32kKDrawText(
    _In_ HDC Dc,
    _In_reads_(Count) PCWSTR String,
    _In_ INT Count,
    _Inout_ PRECT Rect,
    _In_ UINT Flags)
{
    PW32K_DRAW_TEXT_PARAMS Params;
    W32K_DRAW_TEXT_RESULT Result;
    W32K_POOL_LOCK ParamsLock;
    ULONG OutputLength;
    PVOID Output;
    ULONG Size;
    NTSTATUS Status;
    INT Height = 0;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(String != NULL || Count == 0);

    if (Count < 0)
        Count = (INT)min(wcslen(String), (SIZE_T)0x7FFFFFF);
    Size = FIELD_OFFSET(W32K_DRAW_TEXT_PARAMS, String) + (ULONG)Count * sizeof(WCHAR);
    Params = ExAllocatePoolZero(PagedPool, max(Size, (ULONG)sizeof(*Params)), W32K_TAG_KGDI);
    if (Params == NULL)
        return 0;
    Params->Dc = Dc;
    Params->Count = Count;
    Params->Rect = *Rect;
    Params->Flags = Flags;
    if (Count != 0)
        RtlCopyMemory(Params->String, String, (SIZE_T)Count * sizeof(WCHAR));
    W32kPushPoolLock(Params, W32K_TAG_KGDI, &ParamsLock);
    Status = W32kCallClient(W32kCallbackDrawText, Params, Size, &Output, &OutputLength);
    ASSERT(W32kIsUserLockedExclusive());
    W32kPopAndFreePoolLock(&ParamsLock);
    if (!NT_SUCCESS(Status) || Output == NULL || OutputLength != sizeof(Result))
        return 0;
    _SEH2_TRY
    {
        ProbeForRead(Output, sizeof(Result), sizeof(UCHAR));
        RtlCopyMemory(&Result, Output, sizeof(Result));
        *Rect = Result.Rect;
        Height = Result.Height;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Height = 0;
    }
    _SEH2_END;
    return Height;
}

BOOL
W32kKGetTextMetrics(
    _In_ HDC Dc,
    _Out_ TEXTMETRICW *Metrics)
{
    RtlZeroMemory(Metrics, sizeof(*Metrics));
    return GreGetTextMetricsW(Dc, Metrics, 0);
}

BOOL
W32kKGetTextExtent(
    _In_ HDC Dc,
    _In_reads_(Count) PCWSTR String,
    _In_ INT Count,
    _Out_ PSIZE Size)
{
    Size->cx = Size->cy = 0;
    return GreGetTextExtentExW(Dc, String, Count, 0, NULL, NULL, Size, 0);
}

VOID
W32kPublishDialogBaseUnits(VOID)
{
    PW32K_DC Dc;
    HDC Handle;
    LONG Width, Height;

    PAGED_CODE();

    Dc = W32kCreateDc(W32kDcMemory, W32kGetPrimaryPdev(), TRUE, &Handle);
    if (Dc == NULL)
        return;
    W32kDereferenceGdiObject(Dc);
    Width = W32kGetCharDimensions(Handle, &Height);
    if (Width > 0 && Width <= MAXUSHORT && Height > 0 && Height <= MAXUSHORT)
        W32kSetDialogBaseUnits(MAKELONG(Width, Height));
    if (!W32kDeleteGdiHandle(Handle, W32kGdiTypeMemoryDc))
        ASSERT(FALSE);
}

BOOLEAN
NTAPI
W32kMeasureFont(
    _In_ const LOGFONTW *Font,
    _Out_ PLONG Height,
    _Out_ PLONG AverageWidth)
{
    PW32K_PDEV Pdev = W32kGetPrimaryPdev();
    PW32K_DC Dc;
    HFONT Created, Previous;
    HDC Handle;

    PAGED_CODE();

    *Height = *AverageWidth = 0;
    Dc = W32kCreateDc(W32kDcMemory, Pdev, TRUE, &Handle);
    if (Dc == NULL)
        return FALSE;
    W32kDereferenceGdiObject(Dc);
    Created = W32kKCreateFont(Font);
    if (Created != NULL)
    {
        Previous = W32kKSelectFont(Handle, Created);
        if (Previous != NULL)
        {
            *AverageWidth = W32kGetCharDimensions(Handle, Height);
            W32kKSelectFont(Handle, Previous);
        }
        if (!W32kDeleteGdiHandle(Created, W32kGdiTypeFont))
            ASSERT(FALSE);
    }
    if (!W32kDeleteGdiHandle(Handle, W32kGdiTypeMemoryDc))
        ASSERT(FALSE);
    return *Height > 0 && *AverageWidth > 0;
}

BOOL
W32kKTextOut(
    _In_ HDC Dc,
    _In_ INT X,
    _In_ INT Y,
    _In_ UINT Flags,
    _In_opt_ const RECT *Rect,
    _In_reads_(Count) PCWSTR String,
    _In_ UINT Count)
{
    return GreExtTextOutW(Dc, X, Y, Flags, Rect, String, Count, NULL, 0);
}

static
HFONT
W32kKCreateFontObject(
    _In_ const LOGFONTW *Logical,
    _In_ ULONG Flags)
{
    PW32K_GDI_FONT Font;
    HANDLE Handle;

    Font = W32kCreateGdiObject(W32kGdiTypeFont, sizeof(*Font), Flags, &Handle);
    if (Font == NULL)
        return NULL;
    Font->Logical.elfEnumLogfontEx.elfLogFont = *Logical;
    W32kDereferenceGdiObject(Font);
    return (HFONT)Handle;
}

HFONT
W32kKCreateFont(
    _In_ const LOGFONTW *Logical)
{
    return W32kKCreateFontObject(Logical, 0);
}

/* A font the session keeps for every process, such as the menu fonts */
HFONT
W32kKCreateSessionFont(
    _In_ const LOGFONTW *Logical)
{
    return W32kKCreateFontObject(Logical, W32K_GDI_CREATE_PUBLIC);
}

HFONT
W32kKSelectFont(
    _In_ HDC Dc,
    _In_ HFONT Font)
{
    return (HFONT)NtGdiSelectFont(Dc, Font);
}

HGDIOBJ
W32kKStockObject(
    _In_ INT Index)
{
    PW32K_GDI_OBJECT Object;
    HGDIOBJ Handle;

    Object = W32kReferenceStock((ULONG)Index);
    if (Object == NULL)
        return NULL;
    Handle = W32kStockAwareHandle(Object);
    W32kDereferenceGdiObject(Object);
    return Handle;
}

HBITMAP
W32kKCreateMonoBitmap(
    _In_ LONG Width,
    _In_ LONG Height,
    _In_reads_bytes_(Size) const VOID *Bits,
    _In_ SIZE_T Size)
{
    PW32K_BITMAP Bitmap;
    HBITMAP Handle;
    PUCHAR Target;
    ULONG Stride, Row, Ddb;

    Bitmap = W32kCreateBitmapObject(Width, Height, 1, 0, &Handle);
    if (Bitmap == NULL)
        return NULL;
    Stride = (ULONG)Bitmap->Surface.SurfObj.lDelta;
    Ddb = (ULONG)Bitmap->Info.bmWidthBytes;
    ASSERT(Ddb <= Stride);
    Target = Bitmap->Surface.SurfObj.pvScan0;
    if ((SIZE_T)Ddb * (ULONG)Height <= Size)
    {
        for (Row = 0; Row < (ULONG)Height; Row++)
            RtlCopyMemory(Target + (SIZE_T)Row * Stride, (const UCHAR *)Bits + (SIZE_T)Row * Ddb, Ddb);
    }
    W32kDereferenceGdiObject(Bitmap);
    return Handle;
}

/* A 32-bit DIB section holds premultiplied alpha; a device-dependent bitmap of that depth does not */
BOOLEAN
W32kKIsAlphaBitmap(
    _In_ HBITMAP Handle)
{
    PW32K_BITMAP Bitmap = W32kReferenceBitmap(Handle);
    BOOLEAN Result;

    if (Bitmap == NULL)
        return FALSE;
    Result = Bitmap->Dib.Present && Bitmap->Info.bmBitsPixel == 32;
    W32kDereferenceGdiObject(Bitmap);
    return Result;
}

BOOL
W32kKDrawAlphaPixels(
    _In_ HDC Dc,
    _In_ LONG X,
    _In_ LONG Y,
    _In_ LONG Width,
    _In_ LONG Height,
    _In_reads_(Width * Height) const ULONG *Pixels)
{
    static const BLENDFUNCTION Blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    PW32K_BITMAP Bitmap;
    HGDIOBJ Previous;
    HBITMAP Handle;
    BOOL Result = FALSE;
    PUCHAR Target;
    HDC Memory;
    LONG Row;

    ASSERT(Width > 0);
    ASSERT(Height > 0);

    Bitmap = W32kCreateBitmapObject(Width, Height, 32, 0, &Handle);
    if (Bitmap == NULL)
        return FALSE;
    ASSERT(Bitmap->Surface.SurfObj.lDelta >= (LONG)(Width * sizeof(ULONG)));
    Target = Bitmap->Surface.SurfObj.pvScan0;
    for (Row = 0; Row < Height; Row++)
        RtlCopyMemory(Target + (SIZE_T)Row * Bitmap->Surface.SurfObj.lDelta, Pixels + (SIZE_T)Row * Width, Width * sizeof(ULONG));
    W32kDereferenceGdiObject(Bitmap);

    Memory = NtGdiCreateCompatibleDC(Dc);
    if (Memory != NULL)
    {
        Previous = NtGdiSelectBitmap(Memory, Handle);
        if (Previous != NULL)
        {
            Result = NtGdiAlphaBlend(Dc, X, Y, Width, Height, Memory, 0, 0, Width, Height, Blend, NULL);
            NtGdiSelectBitmap(Memory, Previous);
        }
        NtGdiDeleteObjectApp(Memory);
    }
    NtGdiDeleteObjectApp(Handle);
    return Result;
}

BOOL
W32kKGradientFillH(
    _In_ HDC Handle,
    _In_ const RECT *Rect,
    _In_ COLORREF Left,
    _In_ COLORREF Right)
{
    GRADIENT_RECT Mesh = { 0, 1 };
    TRIVERTEX Vertices[2];
    POINT Points[2];
    W32K_DRAW Draw;
    RECTL Extents;
    PW32K_DC Dc;
    BOOL Result = TRUE;

    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return FALSE;
    if (W32kDrawBegin(Dc, &Draw, NULL))
    {
        Points[0].x = Rect->left;
        Points[0].y = Rect->top;
        Points[1].x = Rect->right;
        Points[1].y = Rect->bottom;
        W32kDrawLogicalToSurface(&Draw, Points, 2);
        RtlZeroMemory(Vertices, sizeof(Vertices));
        Vertices[0].x = Points[0].x;
        Vertices[0].y = Points[0].y;
        Vertices[0].Red = (COLOR16)(GetRValue(Left) << 8);
        Vertices[0].Green = (COLOR16)(GetGValue(Left) << 8);
        Vertices[0].Blue = (COLOR16)(GetBValue(Left) << 8);
        Vertices[0].Alpha = 0xFF00;
        Vertices[1].x = Points[1].x;
        Vertices[1].y = Points[1].y;
        Vertices[1].Red = (COLOR16)(GetRValue(Right) << 8);
        Vertices[1].Green = (COLOR16)(GetGValue(Right) << 8);
        Vertices[1].Blue = (COLOR16)(GetBValue(Right) << 8);
        Vertices[1].Alpha = 0xFF00;
        Extents.left = min(Points[0].x, Points[1].x);
        Extents.top = min(Points[0].y, Points[1].y);
        Extents.right = max(Points[0].x, Points[1].x);
        Extents.bottom = max(Points[0].y, Points[1].y);
        Result = W32kDrawGradientFill(&Draw, Vertices, 2, &Mesh, 1, &Extents, GRADIENT_FILL_RECT_H);
        W32kDrawEnd(&Draw);
    }
    W32kUnlockDc(Dc);
    return Result;
}

BOOL
W32kKSetViewportOrg(
    _In_ HDC Handle,
    _In_ INT X,
    _In_ INT Y,
    _Out_opt_ PPOINT Previous)
{
    W32K_DC_ATTR Attr;
    PW32K_DC Dc;

    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return FALSE;
    W32kDcReadAttr(Dc, &Attr);
    if (Previous != NULL)
        *Previous = Attr.ViewportOrigin;
    Attr.ViewportOrigin.x = X;
    Attr.ViewportOrigin.y = Y;
    W32kDcWriteAttr(Dc, &Attr);
    W32kUnlockDc(Dc);
    return TRUE;
}
