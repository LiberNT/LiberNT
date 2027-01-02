/*
 * GDI mapping mode functions
 *
 * Copyright 1993 Alexandre Julliard
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include "gdip.h"

#define W32K_MWT_SET (MWT_MAX + 1)

#define W32K_XFORM_WORLD_TO_PAGE 0x203
#define W32K_XFORM_WORLD_TO_DEVICE 0x204
#define W32K_XFORM_PAGE_TO_DEVICE 0x304
#define W32K_XFORM_DEVICE_TO_WORLD 0x402

#define W32K_TRANSFORM_DP_TO_LP 0
#define W32K_TRANSFORM_LP_TO_DP 1
#define W32K_TRANSFORM_LP_TO_FIX 2

#define W32K_TRANSFORM_MAX_POINTS 0x10000000UL

VOID
W32kXformIdentity(
    _Out_ XFORM *Xform)
{
    Xform->eM11 = 1.0f;
    Xform->eM12 = 0.0f;
    Xform->eM21 = 0.0f;
    Xform->eM22 = 1.0f;
    Xform->eDx = 0.0f;
    Xform->eDy = 0.0f;
}

BOOLEAN
W32kXformIsIdentity(
    _In_opt_ const XFORM *Xform)
{
    return Xform == NULL ||
           (Xform->eM11 == 1.0f && Xform->eM12 == 0.0f && Xform->eM21 == 0.0f && Xform->eM22 == 1.0f &&
            Xform->eDx == 0.0f && Xform->eDy == 0.0f);
}

VOID
W32kXformCombine(
    _Out_ XFORM *Result,
    _In_ const XFORM *First,
    _In_ const XFORM *Second)
{
    XFORM r;

    r.eM11 = First->eM11 * Second->eM11 + First->eM12 * Second->eM21;
    r.eM12 = First->eM11 * Second->eM12 + First->eM12 * Second->eM22;
    r.eM21 = First->eM21 * Second->eM11 + First->eM22 * Second->eM21;
    r.eM22 = First->eM21 * Second->eM12 + First->eM22 * Second->eM22;
    r.eDx = First->eDx * Second->eM11 + First->eDy * Second->eM21 + Second->eDx;
    r.eDy = First->eDx * Second->eM12 + First->eDy * Second->eM22 + Second->eDy;
    *Result = r;
}

BOOLEAN
W32kXformInvert(
    _In_ const XFORM *Source,
    _Out_ XFORM *Destination)
{
    double determinant, Diagonal, Cross, Magnitude, Size;

    Diagonal = (double)Source->eM11 * Source->eM22;
    Cross = (double)Source->eM12 * Source->eM21;
    determinant = Diagonal - Cross;
    Magnitude = Diagonal < 0 ? -Diagonal : Diagonal;
    Size = Cross < 0 ? -Cross : Cross;
    if (Size > Magnitude)
        Magnitude = Size;
    Size = determinant < 0 ? -determinant : determinant;
    /* FIXME: the singular threshold (2^-32 of the larger product) fits the measured cases only */
    if (Size <= Magnitude * (1.0 / 4294967296.0))
        return FALSE;

    Destination->eM11 = (FLOAT)(Source->eM22 / determinant);
    Destination->eM12 = (FLOAT)(-Source->eM12 / determinant);
    Destination->eM21 = (FLOAT)(-Source->eM21 / determinant);
    Destination->eM22 = (FLOAT)(Source->eM11 / determinant);
    Destination->eDx = -Source->eDx * Destination->eM11 - Source->eDy * Destination->eM21;
    Destination->eDy = -Source->eDx * Destination->eM12 - Source->eDy * Destination->eM22;
    return TRUE;
}

LONG
W32kXformViewportHeight(
    _In_ const W32K_DC_ATTR *Attr)
{
    double Width, WindowWidth, WindowHeight, Height;
    LONGLONG Rounded;

    if (Attr->MapMode != MM_ISOTROPIC || Attr->WindowExtent.cx == 0 || Attr->ViewportExtent.cy == 0)
        return Attr->ViewportExtent.cy;
    Width = Attr->ViewportExtent.cx < 0 ? -(double)Attr->ViewportExtent.cx : (double)Attr->ViewportExtent.cx;
    WindowWidth = Attr->WindowExtent.cx < 0 ? -(double)Attr->WindowExtent.cx : (double)Attr->WindowExtent.cx;
    WindowHeight = Attr->WindowExtent.cy < 0 ? -(double)Attr->WindowExtent.cy : (double)Attr->WindowExtent.cy;
    /* FIXME: the pixel aspect ratio of the device is not applied to the isotropic y scale */
    Height = Width * WindowHeight / WindowWidth + 0.5;
    Rounded = (LONGLONG)Height;
    if ((double)Rounded > Height)
        Rounded--;
    /* A height that the rounded width would exceed stays as it is */
    if (Rounded > (Attr->ViewportExtent.cy < 0 ? -(LONGLONG)Attr->ViewportExtent.cy : (LONGLONG)Attr->ViewportExtent.cy))
        return Attr->ViewportExtent.cy;
    return Attr->ViewportExtent.cy < 0 ? -(LONG)Rounded : (LONG)Rounded;
}

/* A mirrored DC counts from its last column, whose place is a whole logical unit */
LONGLONG
W32kXformMirrorOrigin(
    _In_ const W32K_DC_ATTR *Attr)
{
    LONG Last = Attr->VisRect.right - Attr->VisRect.left - 1;

    ASSERT(Attr->Layout & LAYOUT_RTL);
    if (Attr->ViewportExtent.cx == 0)
        return Last;
    return (LONGLONG)Last * Attr->WindowExtent.cx / Attr->ViewportExtent.cx;
}

VOID
W32kXformPageToDevice(
    _In_ const W32K_DC_ATTR *Attr,
    _Out_ XFORM *Xform)
{
    double scaleX, scaleY;

    scaleX = Attr->WindowExtent.cx != 0 ? (double)Attr->ViewportExtent.cx / (double)Attr->WindowExtent.cx : 1.0;
    scaleY = Attr->WindowExtent.cy != 0 ? (double)W32kXformViewportHeight(Attr) / (double)Attr->WindowExtent.cy : 1.0;

    if (Attr->Layout & LAYOUT_RTL)
        scaleX = -scaleX;
    Xform->eM11 = (FLOAT)scaleX;
    Xform->eM12 = 0.0f;
    Xform->eM21 = 0.0f;
    Xform->eM22 = (FLOAT)scaleY;
    Xform->eDx = (FLOAT)((double)Attr->ViewportOrigin.x - scaleX * (double)Attr->WindowOrigin.x);
    Xform->eDy = (FLOAT)((double)Attr->ViewportOrigin.y - scaleY * (double)Attr->WindowOrigin.y);
    if (Attr->Layout & LAYOUT_RTL)
        Xform->eDx = (FLOAT)(-(double)Attr->ViewportOrigin.x -
                             scaleX * (double)(W32kXformMirrorOrigin(Attr) + Attr->WindowOrigin.x));
}

LONGLONG
W32kXformFloor(
    _In_ double Value)
{
    LONGLONG Result = (LONGLONG)Value;

    if ((double)Result > Value)
        Result--;
    return Result;
}

static
LONG
W32kXformToFix(
    _In_ double Value)
{
    double Scaled = Value * 16.0;
    LONGLONG Fix;

    if (!(Scaled > -4294967296.0 && Scaled < 4294967296.0))
        return 0;
    Fix = W32kXformFloor(Scaled + 0.5);
    if (Fix <= -4294967296LL || Fix >= 4294967296LL)
        return 0;
    return (LONG)(ULONG)(ULONGLONG)Fix;
}

static
LONG
W32kXformFixToDevice(
    _In_ double Value)
{
    return (LONG)W32kXformFloor(((double)W32kXformToFix(Value) + 8.0) / 16.0);
}

VOID
W32kXformPointsFix(
    _In_ const XFORM *Xform,
    _Inout_updates_(Count) PPOINT Points,
    _In_ ULONG Count)
{
    double x, y;
    ULONG Index;

    for (Index = 0; Index < Count; Index++)
    {
        x = Points[Index].x;
        y = Points[Index].y;
        Points[Index].x = W32kXformToFix(x * Xform->eM11 + y * Xform->eM21 + Xform->eDx);
        Points[Index].y = W32kXformToFix(x * Xform->eM12 + y * Xform->eM22 + Xform->eDy);
    }
}

static
LONG
W32kXformTranslation(
    _In_ double Value)
{
    if (!(Value > -2147483649.0 && Value < 2147483648.0))
        return MINLONG;
    return (LONG)Value;
}

VOID
W32kXformPoints(
    _In_ const XFORM *Xform,
    _Inout_updates_(Count) PPOINT Points,
    _In_ ULONG Count)
{
    double x, y;
    LONG Dx, Dy;
    ULONG Index;

    if (Xform->eM11 == 1.0f && Xform->eM22 == 1.0f && Xform->eM12 == 0.0f && Xform->eM21 == 0.0f)
    {
        Dx = W32kXformTranslation(Xform->eDx);
        Dy = W32kXformTranslation(Xform->eDy);
        for (Index = 0; Index < Count; Index++)
        {
            Points[Index].x = (LONG)((ULONG)Points[Index].x + (ULONG)Dx);
            Points[Index].y = (LONG)((ULONG)Points[Index].y + (ULONG)Dy);
        }
        return;
    }
    for (Index = 0; Index < Count; Index++)
    {
        x = Points[Index].x;
        y = Points[Index].y;
        Points[Index].x = W32kXformFixToDevice(x * Xform->eM11 + y * Xform->eM21 + Xform->eDx);
        Points[Index].y = W32kXformFixToDevice(x * Xform->eM12 + y * Xform->eM22 + Xform->eDy);
    }
}

static
BOOL
W32kCaptureXform(
    _In_ const XFORM *User,
    _Out_ XFORM *Xform)
{
    BOOL Captured = TRUE;

    _SEH2_TRY
    {
        ProbeForRead(User, sizeof(*User), sizeof(ULONG));
        *Xform = *User;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Captured = FALSE;
    }
    _SEH2_END;
    return Captured;
}

BOOL
APIENTRY
NtGdiModifyWorldTransform(
    _In_ HDC hdc,
    _In_opt_ LPXFORM pxf,
    _In_ DWORD iXform)
{
    W32K_DC_ATTR Attr;
    XFORM Xform, Inverse;
    BOOL Result = FALSE;
    PW32K_DC Dc;

    if (pxf == NULL && iXform != MWT_IDENTITY)
        return FALSE;
    if (pxf != NULL && !W32kCaptureXform(pxf, &Xform))
        return FALSE;
    Dc = W32kLockDc(hdc);
    if (Dc == NULL)
        return FALSE;
    switch (iXform)
    {
        case MWT_IDENTITY:
            W32kXformIdentity(&Dc->World);
            Result = TRUE;
            break;
        case MWT_LEFTMULTIPLY:
            W32kXformCombine(&Dc->World, &Xform, &Dc->World);
            Result = TRUE;
            break;
        case MWT_RIGHTMULTIPLY:
            W32kXformCombine(&Dc->World, &Dc->World, &Xform);
            Result = TRUE;
            break;
        case W32K_MWT_SET:
            W32kDcReadAttr(Dc, &Attr);
            Result = Attr.GraphicsMode == GM_ADVANCED && W32kXformInvert(&Xform, &Inverse);
            if (Result)
                Dc->World = Xform;
            break;
        default:
            break;
    }
    /* TODO: realize the selected font and pen again when the linear part of the transform changes */
    W32kUnlockDc(Dc);
    return Result;
}

BOOL
APIENTRY
NtGdiCombineTransform(
    _Out_ LPXFORM pxfDst,
    _In_ LPXFORM pxfSrc1,
    _In_ LPXFORM pxfSrc2)
{
    XFORM First, Second, r;
    FLOAT dx, dy;
    BOOL scale;

    if (!W32kCaptureXform(pxfSrc1, &First) || !W32kCaptureXform(pxfSrc2, &Second))
        return FALSE;

    scale = First.eM12 == 0.0f && First.eM21 == 0.0f && Second.eM12 == 0.0f && Second.eM21 == 0.0f;
    if (scale)
    {
        r.eM11 = First.eM11 * Second.eM11;
        r.eM12 = 0.0f;
        r.eM21 = 0.0f;
        r.eM22 = First.eM22 * Second.eM22;
    }
    else
    {
        r.eM11 = First.eM11 * Second.eM11 + First.eM12 * Second.eM21;
        r.eM12 = First.eM11 * Second.eM12 + First.eM12 * Second.eM22;
        r.eM21 = First.eM21 * Second.eM11 + First.eM22 * Second.eM21;
        r.eM22 = First.eM21 * Second.eM12 + First.eM22 * Second.eM22;
    }
    if (First.eDx == 0.0f && First.eDy == 0.0f)
    {
        r.eDx = Second.eDx;
        r.eDy = Second.eDy;
    }
    else
    {
        dx = scale ? First.eDx * Second.eM11 : First.eDx * Second.eM11 + First.eDy * Second.eM21;
        dy = scale ? First.eDy * Second.eM22 : First.eDx * Second.eM12 + First.eDy * Second.eM22;
        /* 64-bit Windows 11 refuses a combined translation of 2^32 or more */
        if (!(dx > -4294967296.0f && dx < 4294967296.0f && dy > -4294967296.0f && dy < 4294967296.0f))
            return FALSE;
        r.eDx = dx + Second.eDx;
        r.eDy = dy + Second.eDy;
    }

    _SEH2_TRY
    {
        ProbeForWrite(pxfDst, sizeof(*pxfDst), sizeof(ULONG));
        *pxfDst = r;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    return TRUE;
}

BOOL
APIENTRY
NtGdiGetTransform(
    _In_ HDC hdc,
    _In_ DWORD iXform,
    _Out_ LPXFORM pxf)
{
    W32K_DC_ATTR Attr;
    XFORM Xform, Page;
    BOOL Result = TRUE;
    PW32K_DC Dc;

    Dc = W32kLockDc(hdc);
    if (Dc == NULL)
        return FALSE;
    W32kDcReadAttr(Dc, &Attr);
    W32kXformPageToDevice(&Attr, &Page);
    switch (iXform)
    {
        case W32K_XFORM_WORLD_TO_PAGE:
            Xform = Dc->World;
            break;
        case W32K_XFORM_PAGE_TO_DEVICE:
            Xform = Page;
            break;
        case W32K_XFORM_WORLD_TO_DEVICE:
            W32kXformCombine(&Xform, &Dc->World, &Page);
            break;
        case W32K_XFORM_DEVICE_TO_WORLD:
            W32kXformCombine(&Page, &Dc->World, &Page);
            if (!W32kXformInvert(&Page, &Xform))
                W32kXformIdentity(&Xform);
            break;
        default:
            Result = FALSE;
            break;
    }
    W32kUnlockDc(Dc);
    if (!Result)
        return FALSE;
    _SEH2_TRY
    {
        ProbeForWrite(pxf, sizeof(*pxf), sizeof(ULONG));
        *pxf = Xform;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Result = FALSE;
    }
    _SEH2_END;
    return Result;
}

BOOL
APIENTRY
NtGdiTransformPoints(
    _In_ HDC hdc,
    _In_reads_(c) PPOINT pptIn,
    _Out_writes_(c) PPOINT pptOut,
    _In_ INT c,
    _In_ INT iMode)
{
    W32K_DC_ATTR Attr;
    XFORM World;
    PPOINT Points;
    SIZE_T Size;
    BOOL Result = TRUE;
    PW32K_DC Dc;

    if (c <= 0)
        return TRUE;
    if ((ULONG)c > W32K_TRANSFORM_MAX_POINTS)
        return FALSE;
    if (iMode != W32K_TRANSFORM_LP_TO_DP && iMode != W32K_TRANSFORM_DP_TO_LP && iMode != W32K_TRANSFORM_LP_TO_FIX)
        return FALSE;
    Dc = W32kLockDcQuiet(hdc);
    if (Dc == NULL)
        return FALSE;
    W32kDcReadAttr(Dc, &Attr);
    World = Dc->World;
    W32kUnlockDc(Dc);

    Size = (SIZE_T)c * sizeof(POINT);
    Points = ExAllocatePoolWithTag(PagedPool, Size, W32K_TAG_GDIFULL);
    if (Points == NULL)
        return FALSE;
    _SEH2_TRY
    {
        ProbeForRead(pptIn, Size, sizeof(ULONG));
        RtlCopyMemory(Points, pptIn, Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Result = FALSE;
    }
    _SEH2_END;
    if (Result)
    {
        if (iMode == W32K_TRANSFORM_LP_TO_DP)
            W32kDcLogicalToDevice(&Attr, &World, Points, (ULONG)c);
        else if (iMode == W32K_TRANSFORM_LP_TO_FIX)
            W32kDcLogicalToDeviceFix(&Attr, &World, Points, (ULONG)c);
        else
            Result = W32kDcDeviceToLogical(&Attr, &World, Points, (ULONG)c);
    }
    if (Result)
    {
        _SEH2_TRY
        {
            ProbeForWrite(pptOut, Size, sizeof(ULONG));
            RtlCopyMemory(pptOut, Points, Size);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Result = FALSE;
        }
        _SEH2_END;
    }
    ExFreePoolWithTag(Points, W32K_TAG_GDIFULL);
    return Result;
}
