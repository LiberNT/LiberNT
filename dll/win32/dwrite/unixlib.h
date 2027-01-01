/*
 * Copyright 2021 Nikolay Sivov for CodeWeavers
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

#include <stdarg.h>
#include "windef.h"
#include "winternl.h"
#include "dwrite.h"
#include "dwrite_private.h"
#ifndef __LIBERNT__
#include "wine/unixlib.h"
#endif

struct create_font_object_params
{
    const void *data;
    UINT64 size;
    unsigned int index;
    const DWRITE_FONT_AXIS_VALUE *axis_values;
    UINT32 axis_value_count;
    UINT64 *object;
};

struct release_font_object_params
{
    UINT64 object;
};

struct get_glyph_outline_params
{
    UINT64 object;
    unsigned int simulations;
    unsigned int glyph;
    unsigned int glyph_image_formats;
    float emsize;
    BOOL sideways;
    struct dwrite_outline *outline;
};

struct get_glyph_count_params
{
    UINT64 object;
    unsigned int *count;
};

#define DWRITE_GLYPH_ADVANCE_HINT_DELTA 3

struct get_glyph_advance_params
{
    UINT64 object;
    unsigned int glyph;
    unsigned int mode;
    float emsize;
    BOOL use_hvar;
    int *advance;
    unsigned int *has_contours;
};

enum dwrite_glyph_bbox_rounding
{
    DWRITE_GLYPH_BBOX_DEFAULT,
    DWRITE_GLYPH_BBOX_PIXEL,
    DWRITE_GLYPH_BBOX_SIXTH_PIXEL,
    DWRITE_GLYPH_BBOX_CLEARTYPE_NATURAL,
    DWRITE_GLYPH_BBOX_CLEARTYPE_SYMMETRIC,
    DWRITE_GLYPH_BBOX_GRAYSCALE_NATURAL,
    DWRITE_GLYPH_BBOX_GRAYSCALE_SYMMETRIC,
    DWRITE_GLYPH_BBOX_GRAYSCALE_DOWNSAMPLED,
    DWRITE_GLYPH_BBOX_GRAYSCALE_DOWNSAMPLED_RUN,
    DWRITE_GLYPH_BBOX_ALIASED,
};

enum
{
    CLEARTYPE_HORIZONTAL_SAMPLES = 6,
    CLEARTYPE_CHANNEL_STEP = 2,
    CLEARTYPE_NATURAL_VERTICAL_SAMPLES = 1,
    CLEARTYPE_SYMMETRIC_VERTICAL_SAMPLES = 5,
    GRAYSCALE_NATURAL_HORIZONTAL_SAMPLES = 8,
};

struct dwrite_sample_grid
{
    unsigned int horizontal;
    unsigned int vertical;
    unsigned int padding;
    BOOL grayscale;
    BOOL downsampled;
};

static inline struct dwrite_sample_grid dwrite_get_sample_grid(unsigned int rounding)
{
    switch (rounding)
    {
    case DWRITE_GLYPH_BBOX_CLEARTYPE_NATURAL:
        return (struct dwrite_sample_grid){CLEARTYPE_HORIZONTAL_SAMPLES, CLEARTYPE_NATURAL_VERTICAL_SAMPLES,
                CLEARTYPE_CHANNEL_STEP};
    case DWRITE_GLYPH_BBOX_CLEARTYPE_SYMMETRIC:
        return (struct dwrite_sample_grid){CLEARTYPE_HORIZONTAL_SAMPLES, CLEARTYPE_SYMMETRIC_VERTICAL_SAMPLES,
                CLEARTYPE_CHANNEL_STEP};
    case DWRITE_GLYPH_BBOX_GRAYSCALE_NATURAL:
        return (struct dwrite_sample_grid){GRAYSCALE_NATURAL_HORIZONTAL_SAMPLES, 1, 0, TRUE};
    case DWRITE_GLYPH_BBOX_GRAYSCALE_SYMMETRIC:
        return (struct dwrite_sample_grid){4, 4, 0, TRUE};
    case DWRITE_GLYPH_BBOX_ALIASED:
        return (struct dwrite_sample_grid){1, 1, 0, TRUE};
    case DWRITE_GLYPH_BBOX_GRAYSCALE_DOWNSAMPLED:
    case DWRITE_GLYPH_BBOX_GRAYSCALE_DOWNSAMPLED_RUN:
        return (struct dwrite_sample_grid){4, 4, 0, TRUE, TRUE};
    default:
        return (struct dwrite_sample_grid){0};
    }
}

struct get_glyph_bbox_params
{
    UINT64 object;
    unsigned int glyph_image_formats;
    unsigned int simulations;
    unsigned int glyph;
    unsigned int gridfit;
    unsigned int rounding;
    float emsize;
    float offset_x;
    float offset_y;
    MATRIX_2X2 m;
    RECT *bbox;
};

struct get_glyph_bitmap_params
{
    UINT64 object;
    unsigned int glyph_image_formats;
    unsigned int simulations;
    unsigned int glyph;
    unsigned int mode;
    unsigned int gridfit;
    float emsize;
    float offset_x;
    float offset_y;
    MATRIX_2X2 m;
    RECT bbox;
    unsigned int sampling;
    int pitch;
    BYTE *bitmap;
    unsigned int *is_1bpp;
};

struct dwrite_glyph_metrics
{
    DWRITE_GLYPH_METRICS design;
    INT32 gdi_advance_width;
    INT32 gdi_top_side_bearing;
    INT32 gdi_bottom_side_bearing;
    UINT32 gdi_advance_height;
    INT32 gdi_vertical_origin;
    INT32 cff_oblique_ymin;
    INT32 cff_oblique_ymax;
    BOOL has_vertical_metrics;
};

struct get_design_glyph_metrics_params
{
    UINT64 object;
    unsigned int simulations;
    unsigned int glyph;
    unsigned int upem;
    unsigned int ascent;
    unsigned int glyph_image_formats;
    struct dwrite_glyph_metrics *metrics;
};

enum font_backend_funcs
{
    unix_process_attach,
    unix_process_detach,
    unix_create_font_object,
    unix_release_font_object,
    unix_get_glyph_outline,
    unix_get_glyph_count,
    unix_get_glyph_advance,
    unix_get_glyph_bbox,
    unix_get_glyph_bitmap,
    unix_get_design_glyph_metrics,
    unix_funcs_count,
};

#ifdef __LIBERNT__
NTSTATUS dwrite_backend_call(enum font_backend_funcs func, void *params);
#define UNIX_CALL( func, params ) dwrite_backend_call( unix_ ## func, params )
#else
#define UNIX_CALL( func, params ) WINE_UNIX_CALL( unix_ ## func, params )
#endif
