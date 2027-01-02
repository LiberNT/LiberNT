/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     GDI engine software pointer for display drivers without a hardware one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "engfullp.h"

#define W32K_ROP4_SRCCOPY 0xCCCC

static
PW32K_POINTER
W32kPointerOf(
    _In_ SURFOBJ *Surface)
{
    PW32K_SURFACE Engine;

    if (Surface == NULL)
        return NULL;
    Engine = W32K_SURFACE_OF(Surface);
    return Engine->Pdev != NULL ? &Engine->Pdev->Pointer : NULL;
}

static
BOOLEAN
W32kIsRectlEmpty(
    _In_ const RECTL *Rect)
{
    return Rect->left >= Rect->right || Rect->top >= Rect->bottom;
}

static
VOID
W32kAddRectl(
    _Inout_ RECTL *Total,
    _In_ const RECTL *Rect)
{
    if (W32kIsRectlEmpty(Rect))
        return;
    if (W32kIsRectlEmpty(Total))
    {
        *Total = *Rect;
        return;
    }
    Total->left = min(Total->left, Rect->left);
    Total->top = min(Total->top, Rect->top);
    Total->right = max(Total->right, Rect->right);
    Total->bottom = max(Total->bottom, Rect->bottom);
}

/* A device that keeps its own copy of the screen shows what was drawn only when it is told to */
static
VOID
W32kSendPointer(
    _In_ SURFOBJ *Screen,
    _Inout_ PW32K_POINTER Pointer)
{
    RECTL Unsent = Pointer->Unsent;

    if (Pointer->Users != 0 || W32kIsRectlEmpty(&Unsent))
        return;
    RtlZeroMemory(&Pointer->Unsent, sizeof(Pointer->Unsent));
    W32kEngFlushSurface(Screen, &Unsent);
}

static
VOID
W32kHidePointer(
    _In_ SURFOBJ *Screen,
    _Inout_ PW32K_POINTER Pointer)
{
    SURFOBJ *Save;
    POINTL Origin = {0, 0};
    RECTL Saved;

    if (!Pointer->Visible)
        return;
    Pointer->Visible = FALSE;
    if (W32kIsRectlEmpty(&Pointer->Saved))
        return;

    Save = EngLockSurface(Pointer->SaveSurface);
    if (Save == NULL)
        return;
    Saved = Pointer->Saved;
    W32kEngSurfaceBitBlt(Screen, Save, NULL, NULL, NULL, &Saved, &Origin, NULL, NULL, NULL, W32K_ROP4_SRCCOPY);
    EngUnlockSurface(Save);
    W32kAddRectl(&Pointer->Unsent, &Saved);
}

static
ULONG
W32kBlendPointerPixel(
    _In_ ULONG Argb,
    _In_ ULONG Destination)
{
    ULONG Alpha = Argb >> 24, Inverse = 255 - Alpha, Result = 0, Shift;

    for (Shift = 0; Shift < 24; Shift += 8)
    {
        ULONG Value = (((Argb >> Shift) & 0xFF) * Alpha + ((Destination >> Shift) & 0xFF) * Inverse + 127) / 255;

        Result |= min(Value, 255) << Shift;
    }
    return Result | (Destination & 0xFF000000);
}

static
VOID
W32kShowPointer(
    _In_ SURFOBJ *Screen,
    _Inout_ PW32K_POINTER Pointer)
{
    LONG X = Pointer->X, Y = Pointer->Y;
    RECTL Area, ScreenRect = {0, 0, Screen->sizlBitmap.cx, Screen->sizlBitmap.cy}, Local;
    SURFOBJ *Save, *Compose;
    POINTL Origin = {0, 0}, From;
    LONG Px, Py;

    ASSERT(!Pointer->Visible);
    if (!Pointer->Placed || Pointer->Users != 0 || Pointer->And == NULL || Pointer->Xor == NULL)
        return;

    Area.left = X - Pointer->HotX;
    Area.top = Y - Pointer->HotY;
    Area.right = Area.left + Pointer->Size.cx;
    Area.bottom = Area.top + Pointer->Size.cy;
    if (!W32kEngIntersectRect(&Pointer->Saved, &Area, &ScreenRect))
        return;

    Save = EngLockSurface(Pointer->SaveSurface);
    Compose = EngLockSurface(Pointer->ComposeSurface);
    if (Save == NULL || Compose == NULL)
    {
        if (Save != NULL)
            EngUnlockSurface(Save);
        if (Compose != NULL)
            EngUnlockSurface(Compose);
        return;
    }

    Local.left = 0;
    Local.top = 0;
    Local.right = Pointer->Saved.right - Pointer->Saved.left;
    Local.bottom = Pointer->Saved.bottom - Pointer->Saved.top;
    From.x = Pointer->Saved.left;
    From.y = Pointer->Saved.top;
    EngCopyBits(Save, Screen, NULL, NULL, &Local, &From);
    EngCopyBits(Compose, Save, NULL, NULL, &Local, &Origin);

    for (Py = 0; Py < Local.bottom; Py++)
    {
        for (Px = 0; Px < Local.right; Px++)
        {
            LONG ShapeX = Pointer->Saved.left - Area.left + Px;
            LONG ShapeY = Pointer->Saved.top - Area.top + Py;
            ULONG Index = (ULONG)ShapeY * (ULONG)Pointer->Size.cx + (ULONG)ShapeX;
            ULONG Destination = W32kEngGetPixel(Compose, Px, Py);

            if (Pointer->Alpha)
                W32kEngPutPixel(Compose, Px, Py, W32kBlendPointerPixel(Pointer->Xor[Index], Destination));
            else
                W32kEngPutPixel(Compose, Px, Py, (Destination & Pointer->And[Index]) ^ Pointer->Xor[Index]);
        }
    }

    Local = Pointer->Saved;
    W32kEngSurfaceBitBlt(Screen, Compose, NULL, NULL, NULL, &Local, &Origin, NULL, NULL, NULL, W32K_ROP4_SRCCOPY);
    EngUnlockSurface(Compose);
    EngUnlockSurface(Save);
    Pointer->Visible = TRUE;
    W32kAddRectl(&Pointer->Unsent, &Pointer->Saved);
}

static
VOID
W32kPlacePointer(
    _Inout_ PW32K_POINTER Pointer,
    _In_ LONG X,
    _In_ LONG Y)
{
    Pointer->Placed = (X != -1);
    if (!Pointer->Placed)
        return;
    Pointer->X = X;
    Pointer->Y = Y;
}

/* Takes the pointer off the part of the screen that is drawn or read; without bounds that is the whole screen */
BOOLEAN
W32kOpenScreenSurface(
    _In_ SURFOBJ *Surface,
    _In_opt_ const RECTL *Bounds)
{
    PW32K_PDEV Pdev = W32K_SURFACE_OF(Surface)->Pdev;
    PW32K_POINTER Pointer;
    RECTL Met;

    PAGED_CODE();

    if (Pdev == NULL || Pdev->PrimarySurface != W32K_SURFACE_OF(Surface))
        return FALSE;
    Pointer = &Pdev->Pointer;
    EngAcquireSemaphore(Pdev->Lock);
    Pointer->Users++;
    ASSERT(Pointer->Users != 0);
    if (Pointer->Visible && (Bounds == NULL || W32kEngIntersectRect(&Met, &Pointer->Saved, Bounds)))
        W32kHidePointer(Surface, Pointer);
    EngReleaseSemaphore(Pdev->Lock);
    return TRUE;
}

VOID
W32kCloseScreenSurface(
    _In_ SURFOBJ *Surface,
    _In_opt_ const RECTL *Drawn)
{
    PW32K_PDEV Pdev = W32K_SURFACE_OF(Surface)->Pdev;
    PW32K_POINTER Pointer = &Pdev->Pointer;
    RECTL Changed = {0, 0, 0, 0};

    PAGED_CODE();
    ASSERT(Pdev->PrimarySurface == W32K_SURFACE_OF(Surface));

    EngAcquireSemaphore(Pdev->Lock);
    ASSERT(Pointer->Users != 0);
    Pointer->Users--;
    if (Pointer->Users == 0)
    {
        if (!Pointer->Visible)
            W32kShowPointer(Surface, Pointer);
        Changed = Pointer->Unsent;
        RtlZeroMemory(&Pointer->Unsent, sizeof(Pointer->Unsent));
    }
    if (Drawn != NULL)
        W32kAddRectl(&Changed, Drawn);
    if (!W32kIsRectlEmpty(&Changed))
        W32kEngFlushSurface(Surface, &Changed);
    EngReleaseSemaphore(Pdev->Lock);
}

static
VOID
W32kFreePointerShape(
    _Inout_ PW32K_POINTER Pointer)
{
    if (Pointer->And != NULL)
        ExFreePoolWithTag(Pointer->And, W32K_TAG_DRAW);
    if (Pointer->Xor != NULL)
        ExFreePoolWithTag(Pointer->Xor, W32K_TAG_DRAW);
    if (Pointer->SaveSurface != NULL)
        EngDeleteSurface(Pointer->SaveSurface);
    if (Pointer->ComposeSurface != NULL)
        EngDeleteSurface(Pointer->ComposeSurface);
    Pointer->And = NULL;
    Pointer->Xor = NULL;
    Pointer->SaveSurface = NULL;
    Pointer->ComposeSurface = NULL;
    Pointer->Size.cx = 0;
    Pointer->Size.cy = 0;
}

ENGAPI
ULONG
APIENTRY
EngSetPointerShape(
    _In_ SURFOBJ *Screen,
    _In_opt_ SURFOBJ *Mask,
    _In_opt_ SURFOBJ *Color,
    _In_opt_ XLATEOBJ *Xlate,
    _In_ LONG HotX,
    _In_ LONG HotY,
    _In_ LONG X,
    _In_ LONG Y,
    _In_ RECTL *Bounds,
    _In_ FLONG Flags)
{
    PW32K_POINTER Pointer = W32kPointerOf(Screen);
    LONG Width, Height, Px, Py;
    SIZE_T Pixels;
    SIZEL Size;

    if (Pointer == NULL || Screen->pvScan0 == NULL || W32kEngBitsPerPixel(Screen->iBitmapFormat) == 0)
        return SPS_ERROR;

    W32kHidePointer(Screen, Pointer);
    W32kFreePointerShape(Pointer);
    W32kPlacePointer(Pointer, X, Y);
    if (Mask == NULL && Color == NULL)
    {
        W32kSendPointer(Screen, Pointer);
        return SPS_ACCEPT_NOEXCLUDE;
    }

    if (Color != NULL)
    {
        Width = Color->sizlBitmap.cx;
        Height = Color->sizlBitmap.cy;
    }
    else
    {
        Width = Mask->sizlBitmap.cx;
        Height = Mask->sizlBitmap.cy / 2;
    }
    if (Width <= 0 || Height <= 0 || Width > 256 || Height > 256 ||
        (Mask != NULL && (Mask->pvScan0 == NULL || Mask->iBitmapFormat != BMF_1BPP || Mask->sizlBitmap.cx < Width ||
                          Mask->sizlBitmap.cy < (Color != NULL ? Height : Height * 2))) ||
        (Color != NULL && Color->pvScan0 == NULL))
        return SPS_ERROR;

    Pixels = (SIZE_T)Width * (SIZE_T)Height;
    Pointer->And = ExAllocatePoolWithTag(PagedPool, Pixels * sizeof(ULONG), W32K_TAG_DRAW);
    Pointer->Xor = ExAllocatePoolWithTag(PagedPool, Pixels * sizeof(ULONG), W32K_TAG_DRAW);
    Size.cx = Width;
    Size.cy = Height;
    Pointer->SaveSurface = (HSURF)EngCreateBitmap(Size, 0, Screen->iBitmapFormat, BMF_TOPDOWN, NULL);
    Pointer->ComposeSurface = (HSURF)EngCreateBitmap(Size, 0, Screen->iBitmapFormat, BMF_TOPDOWN, NULL);
    if (Pointer->And == NULL || Pointer->Xor == NULL || Pointer->SaveSurface == NULL || Pointer->ComposeSurface == NULL)
    {
        W32kFreePointerShape(Pointer);
        return SPS_ERROR;
    }

    Pointer->Size = Size;
    Pointer->HotX = HotX;
    Pointer->HotY = HotY;
    Pointer->Alpha = (Flags & SPS_ALPHA) != 0 && Color != NULL && Color->iBitmapFormat == BMF_32BPP;
    for (Py = 0; Py < Height; Py++)
    {
        for (Px = 0; Px < Width; Px++)
        {
            ULONG Index = (ULONG)Py * (ULONG)Width + (ULONG)Px;
            BOOLEAN AndBit = Mask != NULL ? W32kEngGetPixel(Mask, Px, Py) != 0 : !Pointer->Alpha;

            Pointer->And[Index] = AndBit ? MAXULONG : 0;
            if (Pointer->Alpha)
                Pointer->Xor[Index] = W32kEngGetPixel(Color, Px, Py);
            else if (Color != NULL)
                Pointer->Xor[Index] = W32kEngTranslate(Xlate, W32kEngGetPixel(Color, Px, Py));
            else
                Pointer->Xor[Index] = W32kEngGetPixel(Mask, Px, Py + Height) ? MAXULONG : 0;
        }
    }

    W32kShowPointer(Screen, Pointer);
    W32kSendPointer(Screen, Pointer);
    if (Bounds != NULL)
        *Bounds = Pointer->Saved;
    return SPS_ACCEPT_NOEXCLUDE;
}

ENGAPI
VOID
APIENTRY
EngMovePointer(
    _In_ SURFOBJ *Screen,
    _In_ LONG X,
    _In_ LONG Y,
    _In_ RECTL *Bounds)
{
    PW32K_POINTER Pointer = W32kPointerOf(Screen);

    if (Pointer == NULL)
        return;

    W32kHidePointer(Screen, Pointer);
    W32kPlacePointer(Pointer, X, Y);
    W32kShowPointer(Screen, Pointer);
    W32kSendPointer(Screen, Pointer);
    if (Bounds != NULL)
        *Bounds = Pointer->Saved;
}
