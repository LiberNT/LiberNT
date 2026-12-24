/*
 * PROJECT:     LiberNT OpenGL library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Swapping the buffers and the layer planes of a window
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "opengl32.h"

static struct wgl_dc_data *
IntGetFormattedDcData(HDC hdc)
{
    struct wgl_dc_data *DcData = IntGetDcData(hdc);

    return DcData != NULL && DcData->pixelformat != 0 ? DcData : NULL;
}

static BOOL
IntSwapPlanes(HDC hdc, struct wgl_dc_data *DcData, UINT Planes)
{
    DWORD Error = GetLastError();
    BOOL Ret;

    if (DcData->icd_data != NULL)
        Ret = DcData->icd_data->DrvSwapLayerBuffers(hdc, Planes);
    /* The software formats have no layer planes. */
    else
        Ret = !(Planes & WGL_SWAP_MAIN_PLANE) || sw_SwapBuffers(hdc, DcData);
    if (Ret)
        SetLastError(Error);
    return Ret;
}

BOOL
WINAPI
DECLSPEC_HOTPATCH
wglSwapBuffers(HDC hdc)
{
    DWORD Error = GetLastError();
    struct wgl_dc_data *DcData = IntGetFormattedDcData(hdc);
    BOOL Ret;

    if (DcData == NULL)
    {
        if (GetObjectType(hdc) == OBJ_MEMDC)
            return TRUE;
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (DcData->icd_data != NULL)
        Ret = DcData->icd_data->DrvSwapBuffers(hdc);
    else
        Ret = sw_SwapBuffers(hdc, DcData);
    if (Ret)
        SetLastError(Error);
    return Ret;
}

BOOL
WINAPI
wglSwapLayerBuffers(HDC hdc, UINT fuPlanes)
{
    struct wgl_dc_data *DcData = IntGetFormattedDcData(hdc);

    if (DcData == NULL)
    {
        SetLastError(ERROR_INVALID_PIXEL_FORMAT);
        return FALSE;
    }
    return IntSwapPlanes(hdc, DcData, fuPlanes);
}

DWORD
WINAPI
wglSwapMultipleBuffers(UINT count, CONST WGLSWAP *toSwap)
{
    struct wgl_dc_data *DcData;
    DWORD Swapped = 0;
    DWORD Type;
    BOOL Done;

    if (count > WGL_SWAPMULTIPLE_MAX)
    {
        SetLastError(ERROR_INVALID_FUNCTION);
        return 0;
    }
    while (count-- != 0)
    {
        Type = GetObjectType(toSwap[count].hdc);
        if (Type != OBJ_DC && Type != OBJ_MEMDC)
        {
            SetLastError(ERROR_INVALID_HANDLE);
            continue;
        }
        DcData = IntGetFormattedDcData(toSwap[count].hdc);
        if (DcData != NULL)
            Done = IntSwapPlanes(toSwap[count].hdc, DcData, toSwap[count].uiFlags);
        else
            Done = Type == OBJ_MEMDC;
        if (Done)
            Swapped |= 1u << count;
    }
    return Swapped;
}
