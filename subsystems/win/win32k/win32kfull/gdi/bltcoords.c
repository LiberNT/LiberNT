/*
 * GDI bit-blit operations
 *
 * Copyright 1993, 1994  Alexandre Julliard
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

#include "bltcoords.h"
#include <stdlib.h>

static void w32k_offset_rect( RECT *rect, INT x, INT y )
{
    rect->left += x;
    rect->right += x;
    rect->top += y;
    rect->bottom += y;
}

static void w32k_order_rect( RECT *rect )
{
    INT tmp;

    if (rect->left > rect->right)
    {
        tmp = rect->left;
        rect->left = rect->right;
        rect->right = tmp;
    }
    if (rect->top > rect->bottom)
    {
        tmp = rect->top;
        rect->top = rect->bottom;
        rect->bottom = tmp;
    }
}

static BOOL w32k_intersect_rect( RECT *dst, const RECT *src1, const RECT *src2 )
{
    dst->left   = max( src1->left, src2->left );
    dst->top    = max( src1->top, src2->top );
    dst->right  = min( src1->right, src2->right );
    dst->bottom = min( src1->bottom, src2->bottom );
    return dst->left < dst->right && dst->top < dst->bottom;
}

void W32kBltBoundingRect( RECT *rect, int x, int y, int width, int height )
{
    rect->left   = x;
    rect->right  = (LONG)((ULONG)x + (ULONG)width);
    rect->top    = y;
    rect->bottom = (LONG)((ULONG)y + (ULONG)height);
    if (rect->left > rect->right)
    {
        int tmp = rect->left;
        rect->left = (LONG)((ULONG)rect->right + 1);
        rect->right = (LONG)((ULONG)tmp + 1);
    }
    if (rect->top > rect->bottom)
    {
        int tmp = rect->top;
        rect->top = (LONG)((ULONG)rect->bottom + 1);
        rect->bottom = (LONG)((ULONG)tmp + 1);
    }
}

/* A span can be as small as one pixel and the other one as large as the coordinates allow */
static LONG w32k_scale( LONG value, LONG target, LONG source )
{
    LONGLONG scaled = (LONGLONG)value * target / source;

    return (LONG)max( min( scaled, MAXLONG / 4 ), -(MAXLONG / 4) );
}

BOOL W32kBltIntersectVisRectangles( W32K_BLT_COORDS *dst, W32K_BLT_COORDS *src )
{
    RECT rect;

    if ((src->width == dst->width) && (src->height == dst->height))
    {
        w32k_offset_rect( &src->visrect, dst->x - src->x, dst->y - src->y );
        if (!w32k_intersect_rect( &rect, &src->visrect, &dst->visrect )) return FALSE;
        src->visrect = dst->visrect = rect;
        w32k_offset_rect( &src->visrect, src->x - dst->x, src->y - dst->y );
    }
    else
    {
        rect = src->visrect;
        w32k_offset_rect( &rect,
                          -src->x - (src->width < 0 ? 1 : 0),
                          -src->y - (src->height < 0 ? 1 : 0) );
        rect.left   = w32k_scale( rect.left, dst->width, src->width );
        rect.top    = w32k_scale( rect.top, dst->height, src->height );
        rect.right  = w32k_scale( rect.right, dst->width, src->width );
        rect.bottom = w32k_scale( rect.bottom, dst->height, src->height );
        w32k_order_rect( &rect );

        if (src->width < 0 && dst->width > 0 &&
            (src->x + src->width + 1 < src->visrect.left || src->x > src->visrect.right))
            dst->x += (dst->width - rect.right) - rect.left;
        else if (src->width > 0 && dst->width < 0 &&
                 (src->x < src->visrect.left || src->x + src->width > src->visrect.right))
            dst->x -= rect.right - (dst->width - rect.left);

        if (src->height < 0 && dst->height > 0 &&
            (src->y + src->height + 1 < src->visrect.top || src->y > src->visrect.bottom))
            dst->y += (dst->height - rect.bottom) - rect.top;
        else if (src->height > 0 && dst->height < 0 &&
                 (src->y < src->visrect.top || src->y + src->height > src->visrect.bottom))
            dst->y -= rect.bottom - (dst->height - rect.top);

        w32k_offset_rect( &rect, dst->x, dst->y );

        rect.left--;
        rect.top--;
        rect.right++;
        rect.bottom++;
        if (!w32k_intersect_rect( &dst->visrect, &rect, &dst->visrect )) return FALSE;

        rect = dst->visrect;
        w32k_offset_rect( &rect,
                          -dst->x - (dst->width < 0 ? 1 : 0),
                          -dst->y - (dst->height < 0 ? 1 : 0) );
        rect.left   = src->x + w32k_scale( rect.left, src->width, dst->width );
        rect.top    = src->y + w32k_scale( rect.top, src->height, dst->height );
        rect.right  = src->x + w32k_scale( rect.right, src->width, dst->width );
        rect.bottom = src->y + w32k_scale( rect.bottom, src->height, dst->height );
        w32k_order_rect( &rect );

        rect.left--;
        rect.top--;
        rect.right++;
        rect.bottom++;
        if (!w32k_intersect_rect( &src->visrect, &rect, &src->visrect )) return FALSE;
    }
    return TRUE;
}

/* the source rectangle rules of nulldrv_StretchDIBits; returns FALSE when no source pixel is visible */
BOOL W32kBltDibSource( W32K_BLT_COORDS *dst, W32K_BLT_COORDS *src, const BITMAPINFOHEADER *info, DWORD rop,
                       INT *lines )
{
    INT height = abs( info->biHeight );
    BOOL top_down = info->biHeight < 0, non_stretch_from_origin = FALSE;
    RECT rect;

    if (src->x == 0 && src->y == 0 && src->width == dst->width && src->height == dst->height)
        non_stretch_from_origin = TRUE;

    if (rop != SRCCOPY || non_stretch_from_origin)
    {
        if (dst->width == 1 && src->width > 1) src->width--;
        if (dst->height == 1 && src->height > 1) src->height--;
    }

    if (rop != SRCCOPY)
    {
        if (dst->width < 0 && dst->width == src->width)
        {
            /* This is off-by-one, but that's what Windows does */
            dst->x += dst->width;
            src->x += src->width;
            dst->width = -dst->width;
            src->width = -src->width;
        }
        if (dst->height < 0 && dst->height == src->height)
        {
            dst->y += dst->height;
            src->y += src->height;
            dst->height = -dst->height;
            src->height = -src->height;
        }
    }

    if (!top_down || (rop == SRCCOPY && !non_stretch_from_origin)) src->y = height - src->y - src->height;
    if (src->y >= height && src->y + src->height + 1 < height)
        src->y = height - 1;
    else if (src->y > 0 && src->y + src->height + 1 < 0)
        src->y = -src->height - 1;

    W32kBltBoundingRect( &rect, src->x, src->y, src->width, src->height );
    src->visrect.left   = 0;
    src->visrect.right  = info->biWidth;
    src->visrect.top    = 0;
    src->visrect.bottom = height;
    if (!w32k_intersect_rect( &src->visrect, &src->visrect, &rect )) return FALSE;
    *lines = rop == SRCCOPY ? height : info->biHeight;
    return TRUE;
}
