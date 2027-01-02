/*
 * PROJECT:     LiberNT OpenGL library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Swapping the buffers and the layer planes of a window
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include "unix_private.h"
#include "winuser.h"
#include "icdp.h"

BOOL WINAPI wglSwapBuffers( HDC hdc );

static struct icd_dc *icd_get_formatted_dc( HDC hdc )
{
    struct icd_dc *dc = icd_get_dc( hdc );

    return dc && dc->format ? dc : NULL;
}

static BOOL icd_swap_planes( HDC hdc, struct icd_dc *dc, UINT planes )
{
    if (planes == WGL_SWAP_MAIN_PLANE) return wglSwapBuffers( hdc );
    return icd_dc_driver( dc )->DrvSwapLayerBuffers( hdc, planes );
}

BOOL WINAPI wglSwapLayerBuffers( HDC hdc, UINT planes )
{
    struct icd_dc *dc = icd_get_formatted_dc( hdc );

    if (!dc)
    {
        SetLastError( ERROR_INVALID_PIXEL_FORMAT );
        return FALSE;
    }
    return icd_swap_planes( hdc, dc, planes );
}

DWORD WINAPI wglSwapMultipleBuffers( UINT count, const WGLSWAP *swaps )
{
    DWORD type, swapped = 0;
    struct icd_dc *dc;

    if (count > WGL_SWAPMULTIPLE_MAX)
    {
        SetLastError( ERROR_INVALID_FUNCTION );
        return 0;
    }
    while (count--)
    {
        type = GetObjectType( swaps[count].hdc );
        if (type != OBJ_DC && type != OBJ_MEMDC)
        {
            SetLastError( ERROR_INVALID_HANDLE );
            continue;
        }
        if ((dc = icd_get_formatted_dc( swaps[count].hdc )) ?
                icd_swap_planes( swaps[count].hdc, dc, swaps[count].uiFlags ) : type == OBJ_MEMDC)
            swapped |= 1u << count;
    }
    return swapped;
}
