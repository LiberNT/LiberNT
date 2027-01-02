/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The GDI engine objects that win32kbase and win32kfull share
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "w32kbase.h"

typedef struct _W32K_PDEV W32K_PDEV, *PW32K_PDEV;
typedef struct _W32K_PALETTE W32K_PALETTE, *PW32K_PALETTE;

typedef struct _W32K_SURFACE
{
    W32K_GDI_OBJECT Header;
    SURFOBJ SurfObj;
    FLONG Hooks;
    FLONG SurfaceFlags;
    PVOID OwnedBits;
    SIZE_T OwnedSize;
    PEPROCESS UserBitsProcess;
    PW32K_PDEV Pdev;
    PW32K_GDI_CLEANUP BitmapCleanup;
    PVOID Redirection;
    HANDLE WindowProcessId;
    LONG Protected;
    BOOLEAN Display;
} W32K_SURFACE, *PW32K_SURFACE;

#define W32K_SURFACE_OF(pso) CONTAINING_RECORD((pso), W32K_SURFACE, SurfObj)

typedef struct _W32K_BITMAP_DIB
{
    BOOLEAN Present;
    BOOLEAN External;
    HANDLE Section;
    ULONG Offset;
    PVOID View;
    PVOID Bits;
    SIZE_T Size;
    HANDLE Secure;
    PEPROCESS Process;
    BITMAPINFOHEADER Header;
    DWORD Bitfields[3];
} W32K_BITMAP_DIB, *PW32K_BITMAP_DIB;

/* Every surface with a handle has this layout: its handle is a bitmap handle to a program */
typedef struct _W32K_BITMAP
{
    W32K_SURFACE Surface;
    BITMAP Info;
    SIZE Dimension;
    HDC SelectedDc;
    HPALETTE Palette;
    W32K_BITMAP_DIB Dib;
} W32K_BITMAP, *PW32K_BITMAP;

typedef struct _W32K_PALETTE
{
    W32K_GDI_OBJECT Header;
    PALOBJ PalObj;
    ULONG Mode;
    ULONG Count;
    FLONG Red;
    FLONG Green;
    FLONG Blue;
    ULONG Flags;
    PULONG Entries;
    ULONG Storage[ANYSIZE_ARRAY];
} W32K_PALETTE;

#define W32K_PALETTE_LOGICAL 0x00000001UL
/* The black and white of a monochrome bitmap, which has no color table of its own */
#define W32K_PALETTE_MONO_DDB 0x00000002UL
#define W32K_PALETTE_SOLID_COLOR 0x00000004UL

#define W32K_PALETTE_OF(ppalo) CONTAINING_RECORD((ppalo), W32K_PALETTE, PalObj)

/* How a channel gets from one set of masks to another: W32kExpandChannel and W32kPackChannel as shifts */
typedef struct _W32K_CHANNEL_PATH
{
    ULONG Mask;
    ULONG Down;
    ULONG WidenUp;
    ULONG WidenDown;
    ULONG Repeat;
    ULONG PackUp;
    ULONG PackDown;
    ULONG Up;
    BOOLEAN Kept;
    ULONG KeptMask;
    ULONG KeptDown;
} W32K_CHANNEL_PATH, *PW32K_CHANNEL_PATH;

typedef struct _W32K_XLATE
{
    XLATEOBJ XlateObj;
    ULONG SourceFormat;
    FLONG SourceRed;
    FLONG SourceGreen;
    FLONG SourceBlue;
    ULONG DestinationFormat;
    FLONG DestinationRed;
    FLONG DestinationGreen;
    FLONG DestinationBlue;
    PW32K_PALETTE SourcePalette;
    PW32K_PALETTE DestinationPalette;
    /* Worked out by the first run that needs them */
    BOOLEAN PathsKnown;
    W32K_CHANNEL_PATH Paths[3];
    ULONG Table[256];
} W32K_XLATE, *PW32K_XLATE;

#define W32K_CLIP_MAX_RECTS_INLINE 8

typedef struct _W32K_CLIP
{
    CLIPOBJ ClipObj;
    ULONG Count;
    ULONG Next;
    ULONG Direction;
    PRECTL Rects;
    RECTL Inline[W32K_CLIP_MAX_RECTS_INLINE];
} W32K_CLIP, *PW32K_CLIP;

#define W32K_CLIP_OF(pco) CONTAINING_RECORD((pco), W32K_CLIP, ClipObj)

typedef struct _W32K_BRUSH
{
    BRUSHOBJ BrushObj;
    ULONG Rgb;
    PVOID Realized;
    SIZE_T RealizedSize;
    SURFOBJ *Pattern;
    W32K_XLATE PatternXlate;
    SURFOBJ *PatternMask;
} W32K_BRUSH, *PW32K_BRUSH;

#define W32K_BRUSH_OF(pbo) CONTAINING_RECORD((pbo), W32K_BRUSH, BrushObj)

typedef struct _W32K_PATH_RECORD
{
    FLONG Flags;
    ULONG Start;
    ULONG Count;
} W32K_PATH_RECORD, *PW32K_PATH_RECORD;

#define W32K_MAX_LINE_STYLE 16

typedef struct _W32K_LINE_STYLE
{
    LONG Lengths[W32K_MAX_LINE_STYLE];
    ULONG Count;
    ULONGLONG Total;
    BOOLEAN StartGap;
    ULONG XStep;
    ULONG YStep;
    ULONG Denominator;
    ULONGLONG Position;
} W32K_LINE_STYLE, *PW32K_LINE_STYLE;

typedef struct _W32K_CLIP_LINES
{
    CLIPOBJ *Clip;
    W32K_LINE_STYLE Style;
    ULONGLONG StyleStart;
    BOOLEAN Styled;
    BOOLEAN Started;
    BOOLEAN Closed;
    BOOLEAN HavePrevious;
    BOOLEAN SegmentOpen;
    ULONG Record;
    ULONG Point;
    POINTFIX Previous;
    POINTFIX FigureStart;
    POINTFIX SegmentStart;
    POINTFIX SegmentEnd;
    LONG SegmentStyleState;
    LONGLONG Resume;
} W32K_CLIP_LINES, *PW32K_CLIP_LINES;

typedef struct _W32K_PATH
{
    PATHOBJ PathObj;
    POINTFIX *Points;
    ULONG PointCount;
    PW32K_PATH_RECORD Records;
    ULONG RecordCount;
    ULONG Next;
    RECTFX Bounds;
    ULONG PointCapacity;
    ULONG RecordCapacity;
    ULONG FigureStart;
    BOOLEAN FigureOpen;
    BOOLEAN EngineOwned;
    W32K_CLIP_LINES ClipLines;
} W32K_PATH, *PW32K_PATH;

#define W32K_PATH_OF(ppo) CONTAINING_RECORD((ppo), W32K_PATH, PathObj)

typedef struct _W32K_STRING
{
    STROBJ StrObj;
    GLYPHPOS *Glyphs;
    ULONG Next;
    PW32K_PALETTE Palette;
} W32K_STRING, *PW32K_STRING;

#define W32K_STRING_OF(pstro) CONTAINING_RECORD((pstro), W32K_STRING, StrObj)

/* The pointer the engine draws into the primary surface, guarded by the lock of the device: while Users drawings and
 * readers have the surface open none of them meets its pixels, and Unsent is the area the display does not show yet */
typedef struct _W32K_POINTER
{
    BOOLEAN Visible;
    BOOLEAN Placed;
    BOOLEAN Alpha;
    LONG X;
    LONG Y;
    LONG HotX;
    LONG HotY;
    SIZEL Size;
    PULONG And;
    PULONG Xor;
    HSURF SaveSurface;
    HSURF ComposeSurface;
    RECTL Saved;
    RECTL Unsent;
    ULONG Users;
} W32K_POINTER, *PW32K_POINTER;

typedef struct _W32K_DRIVER
{
    LIST_ENTRY Link;
    UNICODE_STRING Name;
    PFILE_OBJECT FileObject;
    PDEVICE_OBJECT DeviceObject;
    ULONG Version;
    ULONG References;
    PFN Functions[INDEX_LAST];
} W32K_DRIVER, *PW32K_DRIVER;

typedef struct _W32K_PDEV
{
    LIST_ENTRY Link;
    LONG References;
    PW32K_DRIVER Driver;
    PDEVICE_OBJECT Device;
    PFILE_OBJECT DeviceFile;
    UNICODE_STRING DeviceName;
    WCHAR DeviceNameBuffer[24];
    ULONG DeviceNumber;
    DHPDEV DriverPdev;
    HSURF Primary;
    PW32K_SURFACE PrimarySurface;
    HPALETTE Palette;
    GDIINFO GdiInfo;
    DEVINFO DevInfo;
    DEVMODEW DevMode;
    HSEMAPHORE Lock;
    W32K_POINTER Pointer;
    ULONG ModeGeneration;
    BOOLEAN Enabled;
    BOOLEAN Watched;
    /* A display that joined without a monitor has none to lose */
    BOOLEAN HadMonitor;
} W32K_PDEV;

#define W32K_PDEV_FUNCTION(Pdev, Index) ((Pdev)->Driver->Functions[(Index)])

/* The device whose driver has to do a blit: the one of the target, or of the source when only that one is a device's */
FORCEINLINE
PW32K_PDEV
W32kEngBlitDevice(
    _In_ SURFOBJ *Target,
    _In_opt_ SURFOBJ *Source,
    _In_ FLONG Hook)
{
    PW32K_SURFACE Surface = W32K_SURFACE_OF(Target);

    if ((Surface->Hooks & Hook) && Surface->Pdev != NULL)
        return Surface->Pdev;
    if (Source == NULL)
        return NULL;
    Surface = W32K_SURFACE_OF(Source);
    return (Surface->Hooks & Hook) ? Surface->Pdev : NULL;
}

W32KBASEAPI ULONG NTAPI W32kEngBitsPerPixel(_In_ ULONG Format);
W32KBASEAPI ULONG NTAPI W32kEngStride(_In_ ULONG Format, _In_ LONG Width);
W32KBASEAPI ULONG NTAPI W32kEngGetPixel(_In_ SURFOBJ *Surface, _In_ LONG X, _In_ LONG Y);
W32KBASEAPI VOID NTAPI W32kEngPutPixel(_In_ SURFOBJ *Surface, _In_ LONG X, _In_ LONG Y, _In_ ULONG Color);
/* A loop over pixels: the checks of a debug build would keep it from being vectorized. It stays a function of its own, because its caller keeps them. */
#if defined(__clang__) || defined(__GNUC__)
#define W32K_PIXEL_STEP __attribute__((no_sanitize("undefined", "bounds")))
#define W32K_PIXEL_LOOP __attribute__((noinline)) W32K_PIXEL_STEP
#else
#define W32K_PIXEL_STEP
#define W32K_PIXEL_LOOP
#endif

/* Runs of pixels inside one row; what a pixel has beyond the depth of the surface is ignored */
#define W32K_ENG_RUN 128
W32KBASEAPI VOID NTAPI W32kEngReadRun(_In_ SURFOBJ *Surface, _In_ LONG X, _In_ LONG Y, _In_ LONG Count, _Out_writes_(Count) PULONG Colors);
W32KBASEAPI VOID NTAPI W32kEngWriteRun(_In_ SURFOBJ *Surface, _In_ LONG X, _In_ LONG Y, _In_ LONG Count, _In_reads_(Count) const ULONG *Colors);
W32KBASEAPI VOID NTAPI W32kEngTranslateRun(_In_opt_ XLATEOBJ *Xlate, _Inout_updates_(Count) PULONG Colors, _In_ LONG Count);
W32KBASEAPI ULONG NTAPI W32kEngTranslate(_In_opt_ XLATEOBJ *Xlate, _In_ ULONG Color);
W32KBASEAPI ULONG NTAPI W32kEngPaletteToRgb(_In_ PW32K_PALETTE Palette, _In_ ULONG Color);
W32KBASEAPI ULONG NTAPI W32kEngPaletteFromRgb(_In_ PW32K_PALETTE Palette, _In_ COLORREF Rgb);
W32KBASEAPI BOOLEAN NTAPI W32kEngIntersectRect(_Out_ PRECTL Result, _In_ const RECTL *First, _In_ const RECTL *Second);
W32KBASEAPI VOID NTAPI W32kEngInitClip(_Out_ PW32K_CLIP Clip, _In_ const RECTL *Bounds);
W32KBASEAPI BOOLEAN NTAPI W32kEngInitLineStyle(_In_opt_ SURFOBJ *Surface, _In_ const LINEATTRS *LineAttributes, _Out_ PW32K_LINE_STYLE Style);
W32KBASEAPI ULONG NTAPI W32kEngLineStyleAdvance(_In_ const W32K_LINE_STYLE *Style, _In_ LONGLONG Ax, _In_ LONGLONG Ay);
W32KBASEAPI LONG NTAPI W32kEngLineStyleState(_In_ const W32K_LINE_STYLE *Style);
W32KBASEAPI VOID NTAPI W32kEngInitXlate(_Out_ PW32K_XLATE Xlate, _In_opt_ PW32K_PALETTE Source, _In_opt_ PW32K_PALETTE Destination);
W32KBASEAPI PW32K_PALETTE NTAPI W32kEngReferencePalette(_In_opt_ HPALETTE Palette);
W32KBASEAPI ULONG NTAPI W32kEngBrushColor(_In_opt_ BRUSHOBJ *Brush, _In_opt_ const POINTL *Origin, _In_ LONG X, _In_ LONG Y);
W32KBASEAPI BOOLEAN NTAPI W32kEngBrushTransparent(_In_opt_ BRUSHOBJ *Brush, _In_opt_ const POINTL *Origin, _In_ LONG X, _In_ LONG Y);
/* Valid while the user lock or the mode change lock is held; whoever keeps it longer takes a reference */
W32KBASEAPI PW32K_PDEV NTAPI W32kGetPrimaryPdev(VOID);
W32KBASEAPI VOID NTAPI W32kReferencePdev(_Inout_ PW32K_PDEV Pdev);
W32KBASEAPI VOID NTAPI W32kDereferencePdev(_Inout_ PW32K_PDEV Pdev);
W32KBASEAPI VOID NTAPI W32kAcquireDynamicModeChangeLockShared(VOID);
W32KBASEAPI VOID NTAPI W32kReleaseDynamicModeChangeLockShared(VOID);
W32KBASEAPI PW32K_PDEV NTAPI W32kReferenceDisplayPdev(_In_opt_ PCUNICODE_STRING Name, _Out_opt_ PBOOLEAN FollowsPrimary);
BOOLEAN W32kOpenScreenSurface(_In_ SURFOBJ *Surface, _In_opt_ const RECTL *Bounds);
VOID W32kCloseScreenSurface(_In_ SURFOBJ *Surface, _In_opt_ const RECTL *Drawn);
W32KBASEAPI VOID NTAPI W32kEngFlushSurface(_In_ SURFOBJ *Surface, _In_opt_ RECTL *Bounds);
W32KBASEAPI BOOL NTAPI W32kEngSurfaceBitBlt(_Inout_ SURFOBJ *Target, _In_opt_ SURFOBJ *Source, _In_opt_ SURFOBJ *Mask, _In_opt_ CLIPOBJ *Clip, _In_opt_ XLATEOBJ *Xlate, _In_ RECTL *TargetRect, _In_opt_ POINTL *SourcePoint, _In_opt_ POINTL *MaskPoint, _In_opt_ BRUSHOBJ *Brush, _In_opt_ POINTL *BrushOrigin, _In_ ROP4 Rop4);
W32KBASEAPI ULONG NTAPI W32kEngRop2ToRop3(_In_ ULONG Rop2);
W32KBASEAPI BOOLEAN NTAPI W32kEngClipContains(_In_opt_ CLIPOBJ *Clip, _In_ LONG X, _In_ LONG Y);
W32KBASEAPI BOOLEAN NTAPI W32kEngClipNext(_In_opt_ CLIPOBJ *Clip, _In_ const RECTL *Bounds, _In_ ULONG Direction, _Inout_ PULONG State, _Out_ PRECTL Rect);
