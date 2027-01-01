/*
 * GDI device-independent bitmaps
 *
 * Copyright 1993,1994  Alexandre Julliard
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

#include "dibinfo.h"

UINT
W32kDibStride(
    _In_ LONG Width,
    _In_ UINT BitCount)
{
    return (UINT)((((ULONGLONG)(ULONG)Width * BitCount + 31) >> 3) & ~3ULL);
}

UINT
W32kDibImageSize(
    _In_ const BITMAPINFOHEADER *Header)
{
    ULONGLONG Size = (ULONGLONG)W32kDibStride(Header->biWidth, Header->biBitCount) * W32kDibRows(Header->biHeight);

    return (Size <= MAXULONG) ? (UINT)Size : 0;
}

BOOL
W32kDibValidFormat(
    _In_ const BITMAPINFOHEADER *info,
    _In_ ULONG flags)
{
    if (info->biWidth <= 0) return FALSE;
    if (info->biHeight == 0) return FALSE;

    if ((flags & W32K_DIB_ALLOW_COMPRESSION) && (info->biCompression == BI_RLE4 || info->biCompression == BI_RLE8))
    {
        if (info->biHeight < 0) return FALSE;
        if (!info->biSizeImage && !(flags & W32K_DIB_ANY_RLE_SIZE)) return FALSE;
        if (info->biBitCount != (info->biCompression == BI_RLE4 ? 4 : 8)) return FALSE;
        /* FIXME: a picture that is larger than 4 GB once it is unpacked is refused */
        return (UINT)info->biWidth <= UINT_MAX / info->biBitCount && W32kDibImageSize(info) != 0;
    }

    if (!info->biPlanes && !(flags & W32K_DIB_ANY_PLANES)) return FALSE;

    if (!info->biBitCount) return FALSE;
    if (UINT_MAX / info->biBitCount < (UINT)info->biWidth) return FALSE;
    if (!(flags & W32K_DIB_ANY_HEIGHT) &&
        UINT_MAX / W32kDibStride(info->biWidth, info->biBitCount) < W32kDibRows(info->biHeight)) return FALSE;

    switch (info->biBitCount)
    {
    case 1:
    case 4:
    case 8:
    case 24:
        return (info->biCompression == BI_RGB);
    case 16:
    case 32:
        return (info->biCompression == BI_BITFIELDS || info->biCompression == BI_RGB);
    default:
        return FALSE;
    }
}

static BOOL bitmapinfoheader_from_user_bitmapinfo( BITMAPINFOHEADER *dst, const BITMAPINFOHEADER *info )
{
    if (info->biSize == sizeof(BITMAPCOREHEADER))
    {
        const BITMAPCOREHEADER *core = (const BITMAPCOREHEADER *)info;
        dst->biWidth         = core->bcWidth;
        dst->biHeight        = core->bcHeight;
        dst->biPlanes        = core->bcPlanes;
        dst->biBitCount      = core->bcBitCount;
        dst->biCompression   = BI_RGB;
        dst->biXPelsPerMeter = 0;
        dst->biYPelsPerMeter = 0;
        dst->biClrUsed       = 0;
        dst->biClrImportant  = 0;
    }
    else if (info->biSize >= sizeof(BITMAPINFOHEADER))
    {
        *dst = *info;
    }
    else
    {
        return FALSE;
    }

    dst->biSize = sizeof(*dst);
    if (dst->biCompression == BI_RGB || dst->biCompression == BI_BITFIELDS)
        dst->biSizeImage = W32kDibImageSize( dst );
    return TRUE;
}

BOOL
W32kDibHeaderFromUser(
    _Out_ BITMAPINFOHEADER *dst,
    _In_ const BITMAPINFOHEADER *info)
{
    return bitmapinfoheader_from_user_bitmapinfo( dst, info );
}

BOOL
W32kDibInfoFromUser(
    _Out_ BITMAPINFO *dst,
    _In_ const BITMAPINFO *info,
    _In_ UINT coloruse,
    _In_ ULONG flags)
{
    const void *src_colors;

    if (coloruse > DIB_PAL_INDICES) return FALSE;
    if (!bitmapinfoheader_from_user_bitmapinfo( &dst->bmiHeader, &info->bmiHeader )) return FALSE;
    if (!W32kDibValidFormat( &dst->bmiHeader, flags )) return FALSE;
    if (coloruse == DIB_PAL_INDICES && (dst->bmiHeader.biBitCount != 1 ||
                dst->bmiHeader.biCompression != BI_RGB)) return FALSE;

    src_colors = (const char *)info + info->bmiHeader.biSize;

    if (dst->bmiHeader.biCompression == BI_BITFIELDS)
    {
        memcpy( dst->bmiColors, info->bmiColors, 3 * sizeof(DWORD) );
        dst->bmiHeader.biClrUsed = 0;
    }
    else if (dst->bmiHeader.biBitCount <= 8)
    {
        unsigned int colors = dst->bmiHeader.biClrUsed;
        unsigned int max_colors = 1 << dst->bmiHeader.biBitCount;

        if (!colors) colors = max_colors;
        else colors = min( colors, max_colors );

        if (coloruse == DIB_PAL_COLORS)
        {
            memcpy( dst->bmiColors, src_colors, colors * sizeof(WORD) );
            max_colors = colors;
        }
        else if (coloruse == DIB_PAL_INDICES)
        {
            dst->bmiColors[0].rgbRed = 0;
            dst->bmiColors[0].rgbGreen = 0;
            dst->bmiColors[0].rgbBlue = 0;
            dst->bmiColors[0].rgbReserved = 0;
            dst->bmiColors[1].rgbRed = 0xff;
            dst->bmiColors[1].rgbGreen = 0xff;
            dst->bmiColors[1].rgbBlue = 0xff;
            dst->bmiColors[1].rgbReserved = 0;
            colors = max_colors;
        }
        else if (info->bmiHeader.biSize != sizeof(BITMAPCOREHEADER))
        {
            memcpy( dst->bmiColors, src_colors, colors * sizeof(RGBQUAD) );
        }
        else
        {
            unsigned int i;
            const RGBTRIPLE *triple = (const RGBTRIPLE *)src_colors;
            for (i = 0; i < colors; i++)
            {
                dst->bmiColors[i].rgbRed      = triple[i].rgbtRed;
                dst->bmiColors[i].rgbGreen    = triple[i].rgbtGreen;
                dst->bmiColors[i].rgbBlue     = triple[i].rgbtBlue;
                dst->bmiColors[i].rgbReserved = 0;
            }
        }
        memset( dst->bmiColors + colors, 0, (max_colors - colors) * sizeof(RGBQUAD) );
        dst->bmiHeader.biClrUsed = max_colors;
    }
    else dst->bmiHeader.biClrUsed = 0;

    return TRUE;
}
