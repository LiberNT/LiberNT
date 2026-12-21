/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Builds the composited pointer's image and placement
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#pragma once

#define DWM_POINTER_MAX_SIZE 256

typedef struct _DWM_POINTER
{
    BOOL GpuActive, Composed, Valid;
    BOOL NoHardware, Software;
    ULONGLONG Handle;
    ULONG Step;
    LONG HotX, HotY, Width, Height;
    RECT Rect, Drawn;
} DWM_POINTER;

static __inline VOID
DwmPointerOutputChanged(DWM_POINTER *Pointer)
{
    Pointer->GpuActive = FALSE;
    Pointer->Composed = FALSE;
    Pointer->NoHardware = FALSE;
}

/* TRUE when the caller has to ask the displays whether the compositor draws the pointer */
static __inline BOOL
DwmPointerDeviceChanged(DWM_POINTER *Pointer, BOOL Active)
{
    if (Active == Pointer->GpuActive)
        return FALSE;
    Pointer->GpuActive = Active;
    Pointer->Composed = FALSE;
    Pointer->NoHardware = FALSE;
    Pointer->Handle = 0;
    Pointer->Valid = FALSE;
    return Active;
}

/* The compositor draws the pointer when the displays have none, or when the kernel asks for it in screen captures */
static __inline BOOL
DwmPointerComposed(const DWM_POINTER *Pointer)
{
    return Pointer->GpuActive && (Pointer->NoHardware || Pointer->Software);
}

static __inline BOOL
DwmPointerImageChanged(const DWM_POINTER *Pointer, ULONGLONG Handle, ULONG Step, BOOL HasImage)
{
    return Handle != Pointer->Handle || Step != Pointer->Step || (Pointer->Valid && !HasImage);
}

static __inline VOID
DwmPointerRect(RECT *Rect, LONG X, LONG Y, LONG HotX, LONG HotY, LONG Width, LONG Height)
{
    Rect->left = X - HotX;
    Rect->top = Y - HotY;
    Rect->right = Rect->left + Width;
    Rect->bottom = Rect->top + Height;
}

/* The black/white difference gives coverage; a pixel darker over white inverts. */
static __inline BOOL
DwmPointerConvert(const ULONG *OnBlack, const ULONG *OnWhite, ULONG Count, ULONG *Image, ULONG *Invert)
{
    BOOL Inverts = FALSE;
    ULONG Index;

    for (Index = 0; Index < Count; ++Index)
    {
        ULONG Black = OnBlack[Index] & 0x00FFFFFF, White = OnWhite[Index] & 0x00FFFFFF;
        LONG Red = (LONG)((White >> 16) & 0xFF) - (LONG)((Black >> 16) & 0xFF);
        LONG Green = (LONG)((White >> 8) & 0xFF) - (LONG)((Black >> 8) & 0xFF);
        LONG Blue = (LONG)(White & 0xFF) - (LONG)(Black & 0xFF);
        LONG Coverage = Red > Green ? Red : Green;

        Coverage = Coverage > Blue ? Coverage : Blue;
        if (Coverage < 0)
        {
            Image[Index] = 0;
            Invert[Index] = 0xFFFFFFFF;
            Inverts = TRUE;
        }
        else
        {
            Image[Index] = ((ULONG)(255 - Coverage) << 24) | Black;
            Invert[Index] = 0;
        }
    }
    return Inverts;
}
