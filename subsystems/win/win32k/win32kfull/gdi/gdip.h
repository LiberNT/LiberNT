/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private declarations of the GDI objects and DCs in win32kfull.sys
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "../userp.h"
#include <winddi.h>
#include "../../include/w32keng.h"

#define W32K_TAG_GDIFULL 'gK3W'
#define W32K_TAG_DCATTR 'aK3W'

typedef struct _W32K_GDI_BRUSH
{
    W32K_GDI_OBJECT Header;
    ULONG Style;
    COLORREF Color;
    ULONG_PTR Hatch;
    ULONG Flags;
    struct _W32K_BITMAP *Pattern;
    PUSHORT PaletteIndices;
    ULONG PaletteIndexCount;
} W32K_GDI_BRUSH, *PW32K_GDI_BRUSH;

#define W32K_BRUSH_PEN 0x00000001UL
#define W32K_BRUSH_DC 0x00000002UL
#define W32K_BRUSH_PAL_INDICES 0x00000004UL

#define W32K_PEN_DC 0x00000001UL

typedef struct _LOGCOLORSPACEEXW
{
    LOGCOLORSPACEW lcsColorSpace;
    DWORD dwFlags;
} LOGCOLORSPACEEXW, *PLOGCOLORSPACEEXW;

typedef struct _W32K_COLORSPACE
{
    W32K_GDI_OBJECT Header;
    LOGCOLORSPACEEXW Logical;
} W32K_COLORSPACE, *PW32K_COLORSPACE;

typedef struct _W32K_GDI_PEN
{
    W32K_GDI_OBJECT Header;
    ULONG Flags;
    ULONG Style;
    ULONG Width;
    LOGBRUSH Brush;
    BOOLEAN Extended;
    ULONG StyleCount;
    ULONG StyleEntries[16];
    PW32K_GDI_BRUSH PaintBrush;
} W32K_GDI_PEN, *PW32K_GDI_PEN;

typedef struct _W32K_GDI_FONT
{
    W32K_GDI_OBJECT Header;
    ENUMLOGFONTEXDVW Logical;
} W32K_GDI_FONT, *PW32K_GDI_FONT;

typedef enum _W32K_DC_KIND
{
    W32kDcDisplay = 0,
    W32kDcMemory,
    W32kDcInfo,
    W32kDcPrinter
} W32K_DC_KIND;

#define W32K_OPEN_DC_DIRECT 0
#define W32K_OPEN_DC_MEMORY 1
#define W32K_OPEN_DC_INFO 2

typedef struct _W32K_GDI_PROCESS
{
    LONG References;
    BOOLEAN Exited;
    LIST_ENTRY Buckets;
} W32K_GDI_PROCESS, *PW32K_GDI_PROCESS;

typedef struct _W32K_DC_SAVE
{
    LIST_ENTRY Link;
    W32K_DC_ATTR Attr;
    PW32K_GDI_BRUSH Brush;
    PW32K_GDI_PEN Pen;
    PW32K_GDI_FONT Font;
    PW32K_PALETTE Palette;
    PW32K_BITMAP Bitmap;
    XFORM World;
    BOOLEAN HasClip;
    W32K_RGN Clip;
    BOOLEAN HasMeta;
    W32K_RGN Meta;
    struct _W32K_GDI_PATH *Path;
    BOOLEAN PathOpen;
} W32K_DC_SAVE, *PW32K_DC_SAVE;

typedef struct _W32K_DC_FONT
{
    PVOID Realized;
    PW32K_GDI_FONT RealizedFor;
    XFORM Xform;
    LONG GraphicsMode;
    ULONG AaFlags;
    LONG BreakExtra;
    PKTHREAD Owner;
    PVOID Engine;
    ULONG Nesting;
} W32K_DC_FONT, *PW32K_DC_FONT;

typedef struct _W32K_PRINTER_PDEV
{
    LONG References;
    GDIINFO Info;
} W32K_PRINTER_PDEV, *PW32K_PRINTER_PDEV;

typedef struct _W32K_DC
{
    W32K_GDI_OBJECT Header;
    ULONG_PTR Lock;
    W32K_DC_KIND Kind;
    ULONG Flags;
    PW32K_PDEV Pdev;
    PW32K_PRINTER_PDEV Printer;
    PW32K_PRINTER_PDEV ResetPrinter;
    PW32K_SURFACE ResetSurface;
    INT PrintJob;
    BOOLEAN PrintPageOpen;
    BOOLEAN PrintAborted;
    PW32K_DC_ATTR Attr;
    PW32K_GDI_PROCESS AttrOwner;
    W32K_DC_ATTR KernelAttr;
    PW32K_SURFACE Surface;
    PW32K_SURFACE Redirection;
    /* Only compared with the input desktop, never followed */
    PVOID Desktop;
    BOOLEAN OffScreen;
    POINT ScreenOffset;
    /* The system DPI while a scaled program draws the frame of its window */
    ULONG FrameDpi;
    ULONG ModeGeneration;
    PW32K_BITMAP Bitmap;
    PW32K_GDI_BRUSH Brush;
    PW32K_GDI_PEN Pen;
    PW32K_GDI_FONT Font;
    PW32K_PALETTE Palette;
    XFORM World;
    W32K_DC_FONT FontState;
    POINT Origin;
    W32K_RGN Vis;
    BOOLEAN HasClip;
    W32K_RGN Clip;
    BOOLEAN HasMeta;
    W32K_RGN Meta;
    W32K_RGN Rao;
    BOOLEAN RaoDirty;
    LIST_ENTRY Saves;
    ULONG SaveCount;
    struct _W32K_DCE *Dce;
    struct _W32K_GDI_PATH *Path;
    BOOLEAN PathOpen;
    BOOLEAN BoundsEnabled;
    BOOLEAN IsotropicFitPending;
    RECT Bounds;
    COLORADJUSTMENT ColorAdjustment;
    volatile LONG PixelFormat;
    PW32K_COLORSPACE ColorSpace;
} W32K_DC, *PW32K_DC;

#define W32K_RANDOM_RGN_CLIP 1
#define W32K_RANDOM_RGN_META 2
#define W32K_RANDOM_RGN_API 3

#define W32K_DC_DISABLED 0x00000001UL
#define W32K_DC_MODE_LOCKED 0x00000002UL
/* The DC is of the main display, whichever that is, not of one display */
#define W32K_DC_FOLLOWS_PRIMARY 0x00000004UL

#define W32K_DEFAULT_BITMAP (STOCK_LAST + 2)
C_ASSERT(STOCK_LAST + 6 == W32K_GDI_STOCK_COUNT);

PW32K_GDI_BRUSH W32kReferenceBrush(_In_opt_ HBRUSH Handle);
PW32K_GDI_PEN W32kReferencePen(_In_opt_ HPEN Handle);
PW32K_GDI_BRUSH W32kReferenceClassBrush(_In_ ULONG_PTR Background);
PW32K_GDI_FONT W32kReferenceFont(_In_opt_ HFONT Handle);
PW32K_COLORSPACE W32kReferenceColorSpace(_In_opt_ HANDLE Handle);
PW32K_BITMAP W32kReferenceBitmap(_In_opt_ HBITMAP Handle);
PW32K_BITMAP W32kReferenceBitmapInfo(_In_opt_ HBITMAP Handle);
PW32K_BITMAP W32kReferenceBitmapBits(_In_opt_ HBITMAP Handle);
VOID NTAPI W32kCleanupBitmap(_Inout_ PW32K_GDI_OBJECT Object);
HBITMAP W32kCreatePackedDibBitmap(_In_ const BITMAPINFO *User, _In_ UINT ColorUse, _Outptr_opt_result_maybenull_ PUSHORT *Indices, _Out_opt_ PULONG IndexCount);
HBITMAP W32kCreateDibOverMemory(_In_ const BITMAPINFO *Info, _In_ PVOID Memory, _In_ UINT Pitch);

typedef struct _W32K_ICON_FRAME
{
    PW32K_BITMAP Mask;
    PW32K_BITMAP Color;
    PW32K_BITMAP Alpha;
    LONG Width;
    LONG Height;
} W32K_ICON_FRAME, *PW32K_ICON_FRAME;

BOOLEAN W32kGetDcSurfaceBounds(_In_ HDC Handle, _Out_ PRECT Bounds, _Out_ PPOINT ScreenOffset);
BOOL W32kDrawBitmapOnSurface(_In_ HDC Handle, _In_ PW32K_BITMAP Bitmap, _In_ const RECT *Target, _In_ const RECT *Source);
BOOL W32kDrawIconFrame(_In_ HDC Handle, _In_ INT X, _In_ INT Y, _In_ INT Width, _In_ INT Height, _In_ const W32K_ICON_FRAME *Frame, _In_opt_ PW32K_GDI_BRUSH Brush, _In_ UINT Flags);
PVOID W32kReferenceStock(_In_ ULONG Index);
VOID W32kFreeDibBits(_Inout_ PW32K_BITMAP Bitmap);
PW32K_BITMAP W32kCreateBitmapObject(_In_ LONG Width, _In_ LONG Height, _In_ ULONG BitsPerPixel, _In_ ULONG CreateFlags, _Out_ HBITMAP *Handle);

PW32K_DC W32kReferenceDc(_In_opt_ HDC Handle);
BOOL W32kAssociatePrinterSurface(_In_ HDC Handle, _In_ HSURF Surface, _In_ FLONG Hooks);
PW32K_DC W32kCreatePrimaryDc(_In_ W32K_DC_KIND Kind, _In_ BOOLEAN Public, _Out_ HDC *Handle);
PW32K_DC W32kCreateDc(_In_ W32K_DC_KIND Kind, _In_opt_ PW32K_PDEV Pdev, _In_ ULONG Flags, _In_ BOOLEAN Public, _Out_ HDC *Handle);
VOID W32kSetDcVisibleRegion(_Inout_ PW32K_DC Dc, _In_opt_ const W32K_RGN *Vis, _In_ const RECT *Device);
BOOLEAN W32kSetDcOwner(_Inout_ PW32K_DC Dc, _In_ BOOLEAN Current);
VOID W32kResetDc(_Inout_ PW32K_DC Dc);
BOOLEAN W32kResetDcSpace(_In_ HDC Handle);
VOID W32kMergeFramesInWindow(_In_ HWND Handle);
VOID W32kMergeFramesUnder(_In_ HDC Target, _In_opt_ const RECT *Bounds);
VOID W32kMergeFramesUnderRect(_In_ HDC Target, _In_ INT X, _In_ INT Y, _In_ INT Width, _In_ INT Height);
VOID W32kEnableDc(_Inout_ PW32K_DC Dc, _In_ BOOLEAN Enable);
VOID W32kSetDcLayout(_Inout_ PW32K_DC Dc, _In_ DWORD Layout);
BOOLEAN W32kScaleDc(_In_ HDC Handle, _In_ ULONG FromDpi, _In_ ULONG ToDpi);
VOID W32kSetDcFrameDpi(_In_ HDC Handle, _In_ ULONG Dpi);
VOID W32kRedirectDc(_Inout_ PW32K_DC Dc, _In_opt_ PW32K_SURFACE Surface, _In_opt_ const W32K_RGN *Vis, _In_ const RECT *Device, _In_ POINT ScreenOffset);
BOOLEAN W32kIsDcRedirectedTo(_In_ PW32K_DC Dc, _In_ PW32K_SURFACE Surface);
VOID W32kCompositionSurfaceDrawn(_In_ SURFOBJ *Surface, _In_ const RECTL *Drawn);
INT W32kGetAppClipBox(_In_ HDC Handle, _Out_ PRECT Result, _Out_opt_ PRECT VisRect);
INT W32kSelectDcClipRegion(_In_ HDC Handle, _In_opt_ const W32K_RGN *Region, _In_ INT Mode);
const W32K_RGN *W32kDcClipRegion(_Inout_ PW32K_DC Dc);
BOOLEAN W32kDcReadAttr(_In_ PW32K_DC Dc, _Out_ PW32K_DC_ATTR Attr);
VOID W32kDcWriteAttr(_Inout_ PW32K_DC Dc, _In_ const W32K_DC_ATTR *Attr);
PW32K_DC W32kLockDc(_In_opt_ HDC Handle);
PW32K_DC W32kLockDcQuiet(_In_opt_ HDC Handle);
VOID W32kUnlockDc(_In_ PW32K_DC Dc);
BOOLEAN W32kLockDcPair(_In_ HDC TargetHandle, _In_ HDC SourceHandle, _Out_ PW32K_DC *Target, _Out_ PW32K_DC *Source);
VOID W32kUnlockDcPair(_In_ PW32K_DC Target, _In_ PW32K_DC Source);
HBITMAP APIENTRY NtGdiCreateBitmap(_In_ INT Width, _In_ INT Height, _In_ UINT Planes, _In_ UINT BitsPerPixel, _In_opt_ PBYTE Bits);
BOOL APIENTRY NtGdiPatBlt(_In_ HDC Handle, _In_ INT Left, _In_ INT Top, _In_ INT Width, _In_ INT Height, _In_ DWORD Rop);
HDC APIENTRY NtGdiCreateCompatibleDC(_In_opt_ HDC Handle);
HGDIOBJ APIENTRY NtGdiSelectBrush(_In_ HDC Handle, _In_ HBRUSH BrushHandle);
HGDIOBJ APIENTRY NtGdiSelectBitmap(_In_ HDC Handle, _In_ HBITMAP BitmapHandle);
HGDIOBJ APIENTRY NtGdiSelectFont(_In_ HDC Handle, _In_ HFONT FontHandle);
BOOL APIENTRY NtGdiBitBlt(_In_ HDC TargetHandle, _In_ INT TargetX, _In_ INT TargetY, _In_ INT Width, _In_ INT Height, _In_opt_ HDC SourceHandle, _In_ INT SourceX, _In_ INT SourceY, _In_ DWORD Rop, _In_ DWORD BackColor, _In_ FLONG Flags);
W32KBASEAPI BOOL APIENTRY NtGdiDeleteObjectApp(_In_ HANDLE Object);
W32KBASEAPI HRGN NTAPI NtGdiCreateEllipticRgn(_In_ INT Left, _In_ INT Top, _In_ INT Right, _In_ INT Bottom);
INT APIENTRY NtGdiExtSelectClipRgn(_In_ HDC Handle, _In_opt_ HRGN RegionHandle, _In_ INT Mode);
VOID W32kFontReleaseDc(_Inout_ PW32K_DC Dc);
VOID W32kFreeGdiPath(_In_opt_ struct _W32K_GDI_PATH *Path);
struct _W32K_GDI_PATH *W32kCopyGdiPath(_In_ const struct _W32K_GDI_PATH *Path);
VOID W32kResetDcBounds(_Out_ PRECT Bounds);
INT W32kDcGetDeviceCaps(_In_ PW32K_DC Dc, _In_ INT Index);
HGDIOBJ W32kStockAwareHandle(_In_ PW32K_GDI_OBJECT Object);

VOID W32kAcquirePaletteLock(_In_ BOOLEAN Exclusive);
VOID W32kReleasePaletteLock(_In_ BOOLEAN Exclusive);
VOID NTAPI W32kCleanupPalette(_Inout_ PW32K_GDI_OBJECT Object);
ULONG W32kCopyLogicalPalette(_In_ PW32K_PALETTE Palette, _In_ ULONG Start, _In_ ULONG Count, _Out_writes_(Count) PULONG Entries);
ULONG W32kLogicalPaletteCount(_In_ PW32K_PALETTE Palette);
PW32K_PALETTE W32kReferenceDcPalette(_In_opt_ HDC Handle);
const RGBQUAD *W32kDefaultColorTable(_In_ UINT BitCount);
HGDIOBJ GreSelectFont(HDC hdc, HGDIOBJ handle);
void GreRemoveProcessMemoryFonts(HANDLE process_id);
VOID W32kRemoveProcessType1Fonts(_In_ HANDLE ProcessId);
BOOL GreExtTextOutW(HDC hdc, INT x, INT y, UINT flags, const RECT *lprect, const WCHAR *str, UINT count,
                    const INT *lpDx, DWORD cp);
BOOL GreGetTextExtentExW(HDC hdc, const WCHAR *str, INT count, INT max_ext, INT *nfit, INT *dxs, SIZE *size,
                         UINT flags);
BOOL GreGetTextMetricsW(HDC hdc, TEXTMETRICW *metrics, ULONG flags);
LONG W32kXformViewportHeight(_In_ const W32K_DC_ATTR *Attr);
VOID W32kDcLogicalToDevice(_In_ const W32K_DC_ATTR *Attr, _In_opt_ const XFORM *World, _Inout_updates_(Count) PPOINT Points, _In_ ULONG Count);
VOID W32kDcLogicalToDeviceFix(_In_ const W32K_DC_ATTR *Attr, _In_opt_ const XFORM *World, _Inout_updates_(Count) PPOINT Points, _In_ ULONG Count);
BOOLEAN W32kDcDeviceToLogical(_In_ const W32K_DC_ATTR *Attr, _In_opt_ const XFORM *World, _Inout_updates_(Count) PPOINT Points, _In_ ULONG Count);
VOID W32kXformIdentity(_Out_ XFORM *Xform);
BOOLEAN W32kXformIsIdentity(_In_opt_ const XFORM *Xform);
VOID W32kXformCombine(_Out_ XFORM *Result, _In_ const XFORM *First, _In_ const XFORM *Second);
BOOLEAN W32kXformInvert(_In_ const XFORM *Source, _Out_ XFORM *Destination);
LONGLONG W32kXformFloor(_In_ double Value);
LONGLONG W32kXformMirrorOrigin(_In_ const W32K_DC_ATTR *Attr);
VOID W32kXformPageToDevice(_In_ const W32K_DC_ATTR *Attr, _Out_ XFORM *Xform);
VOID W32kXformPoints(_In_ const XFORM *Xform, _Inout_updates_(Count) PPOINT Points, _In_ ULONG Count);
VOID W32kXformPointsFix(_In_ const XFORM *Xform, _Inout_updates_(Count) PPOINT Points, _In_ ULONG Count);
INT W32kCallDriverEscape(_In_ PW32K_PDEV Pdev, _In_opt_ PEPROCESS Compositor, _In_ ULONG Escape, _In_ ULONG InputSize, _In_reads_bytes_opt_(InputSize) PVOID Input, _In_ ULONG OutputSize, _Out_writes_bytes_opt_(OutputSize) PVOID Output);
