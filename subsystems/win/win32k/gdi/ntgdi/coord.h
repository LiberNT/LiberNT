#pragma once

/* Maximum extend of coordinate space */
#define MIN_COORD (INT_MIN / 16)
#define MAX_COORD (INT_MAX / 16)

/* A stretch extent above this fails when its span reaches the surface */
#define MAX_STRETCH_EXTENT 127999999

/* Stretch spans are added with 32-bit wraparound and ordered after the add */
FORCEINLINE
VOID
IntWrapStretchSpan(
    _In_ LONG lStart,
    _In_ LONG lExtent,
    _Out_ PLONG plFirst,
    _Out_ PLONG plLast)
{
    LONG lLast = (LONG)((ULONG)lStart + (ULONG)lExtent);

    if (lLast < lStart)
    {
        *plFirst = (LONG)((ULONG)lLast + 1);
        *plLast = (LONG)((ULONG)lStart + 1);
    }
    else
    {
        *plFirst = lStart;
        *plLast = lLast;
    }
}

FORCEINLINE
BOOL
IntStretchSpanOverlaps(
    _In_ LONG lFirst,
    _In_ LONG lLast,
    _In_ LONG lStart,
    _In_ LONG lEnd)
{
    return (lFirst < lLast) && (lFirst < lEnd) && (lLast > lStart);
}

BOOL
IntClipStretchSourceSpan(
    _Inout_ LONG *plDst0,
    _Inout_ LONG *plDst1,
    _Inout_ LONG *plSrc0,
    _Inout_ LONG *plSrc1,
    _In_ LONG lSize);

FORCEINLINE
LONG
IntStretchSpanWidth(
    _In_ LONG lFirst,
    _In_ LONG lLast)
{
    return (LONG)((ULONG)lLast - (ULONG)lFirst);
}

/*
 * Applies matrix (which is made of FLOATOBJs) to the points array, which are made of integers.
 */
static
inline
BOOLEAN
INTERNAL_APPLY_MATRIX_EX(PMATRIX matrix, LPPOINT points, UINT count, BOOLEAN bRound)
{
    while (count--)
    {
        FLOATOBJ x, y;
        FLOATOBJ tmp;

        /* x = x * matrix->efM11 + y * matrix->efM21 + matrix->efDx; */
        FLOATOBJ_SetLong(&x, points[count].x);
        FLOATOBJ_Mul(&x, &matrix->efM11);
        tmp = matrix->efM21;
        FLOATOBJ_MulLong(&tmp, points[count].y);
        FLOATOBJ_Add(&x, &tmp);
        FLOATOBJ_Add(&x, &matrix->efDx);

        /* y = x * matrix->efM12 + y * matrix->efM22 + matrix->efDy; */
        FLOATOBJ_SetLong(&y, points[count].y);
        FLOATOBJ_Mul(&y, &matrix->efM22);
        tmp = matrix->efM12;
        FLOATOBJ_MulLong(&tmp, points[count].x);
        FLOATOBJ_Add(&y, &tmp);
        FLOATOBJ_Add(&y, &matrix->efDy);

        if (bRound ? !FLOATOBJ_bRoundToLong(&x, &points[count].x) : !FLOATOBJ_bConvertToLong(&x, &points[count].x))
            return FALSE;
        if (bRound ? !FLOATOBJ_bRoundToLong(&y, &points[count].y) : !FLOATOBJ_bConvertToLong(&y, &points[count].y))
            return FALSE;
    }
    return TRUE;
}

#define INTERNAL_APPLY_MATRIX(matrix, points, count) INTERNAL_APPLY_MATRIX_EX(matrix, points, count, TRUE)

/* A scaled device coordinate is a 28.4 value: past 32 bits it becomes 0, past 2^27 pixels it wraps */
static
inline
LONG
INTERNAL_WRAP_DEVICE_COORD(LONG lValue)
{
    if (lValue >= (1L << 28) || lValue <= -(1L << 28))
        return 0;
    if (lValue >= (1L << 27))
        return lValue - (1L << 28);
    if (lValue < -(1L << 27))
        return lValue + (1L << 28);
    return lValue;
}

static
inline
BOOLEAN
INTERNAL_LPTODP(DC *dc, LPPOINT points, UINT count)
{
    PMATRIX pmx = &dc->pdcattr->mxWorldToDevice;

    /* Only translation keeps the logical coordinates as they are */
    if ((pmx->flAccel & (XFORM_SCALE | XFORM_UNITY)) == (XFORM_SCALE | XFORM_UNITY))
        return INTERNAL_APPLY_MATRIX(pmx, points, count);

    while (count--)
    {
        FLOATOBJ x, y, tmp;
        LONG lx, ly;

        FLOATOBJ_SetLong(&x, points[count].x);
        FLOATOBJ_Mul(&x, &pmx->efM11);
        tmp = pmx->efM21;
        FLOATOBJ_MulLong(&tmp, points[count].y);
        FLOATOBJ_Add(&x, &tmp);
        FLOATOBJ_Add(&x, &pmx->efDx);

        FLOATOBJ_SetLong(&y, points[count].y);
        FLOATOBJ_Mul(&y, &pmx->efM22);
        tmp = pmx->efM12;
        FLOATOBJ_MulLong(&tmp, points[count].x);
        FLOATOBJ_Add(&y, &tmp);
        FLOATOBJ_Add(&y, &pmx->efDy);

        /* Past the LONG range the fixed point value cannot fit 32 bits either */
        if (!FLOATOBJ_bRoundToLong(&x, &lx))
            lx = 0;
        if (!FLOATOBJ_bRoundToLong(&y, &ly))
            ly = 0;
        points[count].x = INTERNAL_WRAP_DEVICE_COORD(lx);
        points[count].y = INTERNAL_WRAP_DEVICE_COORD(ly);
    }
    return TRUE;
}

static
inline
BOOLEAN
INTERNAL_DPTOLP(DC *dc, LPPOINT points, UINT count)
{
    return INTERNAL_APPLY_MATRIX(&dc->pdcattr->mxDeviceToWorld, points, count);
}

FORCEINLINE
void
XFormToMatrix(
    MATRIX *pmx,
    const XFORML *pxform)
{
    XFORMOBJ xo;
    XFORMOBJ_vInit(&xo, pmx);
    XFORMOBJ_iSetXform(&xo, pxform);
}

FORCEINLINE
void
MatrixToXForm(
    XFORML *pxform,
    const MATRIX *pmx)
{
    XFORMOBJ xo;
    XFORMOBJ_vInit(&xo, (MATRIX*)pmx);
    XFORMOBJ_iGetXform(&xo, pxform);
}

FORCEINLINE
void
InvertXform(
    XFORML *pxformDest,
    const XFORML *pxformSource)
{
    XFORMOBJ xo;
    MATRIX mx;

    XFORMOBJ_vInit(&xo, &mx);
    XFORMOBJ_iSetXform(&xo, pxformSource);
    XFORMOBJ_iInverse(&xo, &xo);
    XFORMOBJ_iGetXform(&xo, pxformDest);
}

VOID
FASTCALL
DC_vFixIsotropicMapping(PDC pdc);

VOID
FASTCALL
DC_vUpdateWorldToDevice(PDC pdc);

VOID
FASTCALL
DC_vUpdateDeviceToWorld(PDC pdc);

FORCEINLINE
PSIZEL
DC_pszlViewportExt(PDC pdc)
{
    PDC_ATTR pdcattr = pdc->pdcattr;

    /* Check if we need isotropic fixup */
    if ((pdcattr->flXform & PAGE_EXTENTS_CHANGED) &&
        (pdcattr->iMapMode == MM_ISOTROPIC))
    {
        /* Fixup viewport extension */
        DC_vFixIsotropicMapping(pdc);
    }

    return &pdcattr->szlViewportExt;
}

FORCEINLINE
PMATRIX
DC_pmxWorldToPage(PDC pdc)
{
    return &pdc->pdcattr->mxWorldToPage;
}

FORCEINLINE
PMATRIX
DC_pmxWorldToDevice(PDC pdc)
{
    /* Check if world or page xform was changed */
    if (pdc->pdcattr->flXform & (PAGE_XLATE_CHANGED|PAGE_EXTENTS_CHANGED|WORLD_XFORM_CHANGED))
    {
        /* Update the world-to-device xform */
         DC_vUpdateWorldToDevice(pdc);
    }

    return &pdc->pdcattr->mxWorldToDevice;
}

FORCEINLINE
PMATRIX
DC_pmxDeviceToWorld(PDC pdc)
{
    /* Check if the device-to-world xform is invalid */
    if (pdc->pdcattr->flXform & DEVICE_TO_WORLD_INVALID)
    {
        /* Update the world-to-device xform */
         DC_vUpdateDeviceToWorld(pdc);
    }

    return &pdc->pdcattr->mxDeviceToWorld;
}

BOOL
NTAPI
GreModifyWorldTransform(
    PDC pdc,
    const XFORML *pXForm,
    DWORD dwMode);

VOID FASTCALL IntMirrorWindowOrg(PDC);
VOID NTAPI DC_vSetLayout(_In_ PDC pdc, _In_ LONG wox, _In_ DWORD dwLayout);
int APIENTRY IntGdiSetMapMode(PDC, int);
BOOL FASTCALL GreLPtoDP(HDC, LPPOINT, INT);
BOOL FASTCALL GreDPtoLP(HDC, LPPOINT, INT);
BOOL APIENTRY GreGetDCPoint(HDC,UINT,PPOINTL);
BOOL WINAPI GreGetWindowExtEx( _In_ HDC hdc, _Out_ LPSIZE lpSize);
BOOL WINAPI GreGetViewportExtEx( _In_ HDC hdc, _Out_ LPSIZE lpSize);
BOOL FASTCALL GreSetViewportOrgEx(HDC,int,int,LPPOINT);
BOOL WINAPI GreGetDCOrgEx(_In_ HDC, _Out_ PPOINTL, _Out_ PRECTL);
BOOL WINAPI GreSetDCOrg(_In_  HDC, _In_ LONG, _In_ LONG, _In_opt_ PRECTL);

static
inline
BOOLEAN
IntLPtoDP(DC* pdc, PPOINTL ppt, UINT count)
{
    DC_vUpdateWorldToDevice(pdc);
    return INTERNAL_LPTODP(pdc, (LPPOINT)ppt, count);
}
#define CoordLPtoDP(pdc, ppt) INTERNAL_LPTODP(pdc, ppt, 1)

static
inline
BOOLEAN
IntDPtoLP(DC* pdc, PPOINTL ppt, UINT count)
{
    DC_vUpdateDeviceToWorld(pdc);
    return INTERNAL_DPTOLP(pdc, (LPPOINT)ppt, count);
}
#define CoordDPtoLP(pdc, ppt) INTERNAL_DPTOLP(pdc, ppt, 1)

#define XForm2MatrixS(m, x) XFormToMatrix(m, (XFORML*)x)
#define MatrixS2XForm(x, m) MatrixToXForm((XFORML*)x, m)
