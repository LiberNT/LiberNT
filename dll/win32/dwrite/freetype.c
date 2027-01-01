/*
 *    FreeType integration
 *
 * Copyright 2014-2017 Nikolay Sivov for CodeWeavers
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

#if 0
#pragma makedep unix
#endif

#include "config.h"

#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <sys/types.h>
#ifndef __LIBERNT__
#include <dlfcn.h>
#else
#include <stdarg.h>
#include <stdio.h>
#endif

#if defined(HAVE_FT2BUILD_H) || defined(__LIBERNT__)
#include <ft2build.h>
#include FT_ADVANCES_H
#include FT_BBOX_H
#include FT_GLYPH_H
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#include FT_TRUETYPE_TABLES_H
#include FT_TRIGONOMETRY_H
#include FT_SIZES_H
#include FT_MULTIPLE_MASTERS_H
#ifdef __LIBERNT__
#include FT_DRIVER_H
#include FT_PARAMETER_TAGS_H
#endif
#endif /* HAVE_FT2BUILD_H */

#include "ntstatus.h"
#include "windef.h"
#include "wine/debug.h"
#include "unixlib.h"

#include "dwrite_private.h"

#if defined(SONAME_LIBFREETYPE) || defined(__LIBERNT__)

WINE_DEFAULT_DEBUG_CHANNEL(dwrite);

#ifdef __LIBERNT__
void FT_Message(const char *format, ...)
{
    char buffer[1024];
    va_list args;

    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    wine_dbg_printf("FreeType: %s", buffer);
}

void FT_Panic(const char *format, ...)
{
    char buffer[1024];
    va_list args;

    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    wine_dbg_printf("FreeType panic: %s", buffer);
    abort();
}

/* FT_New_Memory_Face and FT_Done_Face mutate lists owned by FT_Library. */
static CRITICAL_SECTION library_cs;
#endif

static FT_Library library = 0;
typedef struct
{
    FT_Int major;
    FT_Int minor;
    FT_Int patch;
} FT_Version_t;

#ifdef __LIBERNT__
#define pFT_Activate_Size FT_Activate_Size
#define pFT_Done_Face FT_Done_Face
#define pFT_Done_FreeType FT_Done_FreeType
#define pFT_Done_Glyph FT_Done_Glyph
#define pFT_Done_MM_Var FT_Done_MM_Var
#define pFT_Done_Size FT_Done_Size
#define pFT_Get_Advance FT_Get_Advance
#define pFT_Get_First_Char FT_Get_First_Char
#define pFT_Get_Glyph FT_Get_Glyph
#define pFT_Get_Kerning FT_Get_Kerning
#define pFT_Get_MM_Var FT_Get_MM_Var
#define pFT_Get_Sfnt_Table FT_Get_Sfnt_Table
#define pFT_Glyph_Copy FT_Glyph_Copy
#define pFT_Glyph_Get_CBox FT_Glyph_Get_CBox
#define pFT_Glyph_Transform FT_Glyph_Transform
#define pFT_Init_FreeType FT_Init_FreeType
#define pFT_Library_Version FT_Library_Version
#define pFT_Load_Glyph FT_Load_Glyph
#define pFT_Matrix_Multiply FT_Matrix_Multiply
#define pFT_MulDiv FT_MulDiv
#define pFT_New_Size FT_New_Size
#define pFT_Outline_Copy FT_Outline_Copy
#define pFT_Outline_Decompose FT_Outline_Decompose
#define pFT_Outline_Done FT_Outline_Done
#define pFT_Outline_EmboldenXY FT_Outline_EmboldenXY
#define pFT_Outline_Get_BBox FT_Outline_Get_BBox
#define pFT_Outline_Get_Bitmap FT_Outline_Get_Bitmap
#define pFT_Outline_Get_Orientation FT_Outline_Get_Orientation
#define pFT_Outline_New FT_Outline_New
#define pFT_Outline_Transform FT_Outline_Transform
#define pFT_Outline_Translate FT_Outline_Translate
#define pFT_Set_Char_Size FT_Set_Char_Size
#define pFT_Set_Var_Design_Coordinates FT_Set_Var_Design_Coordinates
#define pFT_Set_Pixel_Sizes FT_Set_Pixel_Sizes
#define pFT_Vector_Length FT_Vector_Length
#else
static void *ft_handle = NULL;
#define MAKE_FUNCPTR(f) static typeof(f) * p##f = NULL
MAKE_FUNCPTR(FT_Activate_Size);
MAKE_FUNCPTR(FT_Done_Face);
MAKE_FUNCPTR(FT_Done_FreeType);
MAKE_FUNCPTR(FT_Done_Glyph);
MAKE_FUNCPTR(FT_Done_MM_Var);
MAKE_FUNCPTR(FT_Done_Size);
MAKE_FUNCPTR(FT_Get_Advance);
MAKE_FUNCPTR(FT_Get_First_Char);
MAKE_FUNCPTR(FT_Get_Glyph);
MAKE_FUNCPTR(FT_Get_Kerning);
MAKE_FUNCPTR(FT_Get_MM_Var);
MAKE_FUNCPTR(FT_Get_Sfnt_Table);
MAKE_FUNCPTR(FT_Glyph_Copy);
MAKE_FUNCPTR(FT_Glyph_Get_CBox);
MAKE_FUNCPTR(FT_Glyph_Transform);
MAKE_FUNCPTR(FT_Init_FreeType);
MAKE_FUNCPTR(FT_Library_Version);
MAKE_FUNCPTR(FT_Load_Glyph);
MAKE_FUNCPTR(FT_Matrix_Multiply);
MAKE_FUNCPTR(FT_MulDiv);
MAKE_FUNCPTR(FT_New_Memory_Face);
MAKE_FUNCPTR(FT_New_Size);
MAKE_FUNCPTR(FT_Outline_Copy);
MAKE_FUNCPTR(FT_Outline_Decompose);
MAKE_FUNCPTR(FT_Outline_Done);
MAKE_FUNCPTR(FT_Outline_EmboldenXY);
MAKE_FUNCPTR(FT_Outline_Get_BBox);
MAKE_FUNCPTR(FT_Outline_Get_Bitmap);
MAKE_FUNCPTR(FT_Outline_Get_Orientation);
MAKE_FUNCPTR(FT_Outline_New);
MAKE_FUNCPTR(FT_Outline_Transform);
MAKE_FUNCPTR(FT_Outline_Translate);
MAKE_FUNCPTR(FT_Set_Char_Size);
MAKE_FUNCPTR(FT_Set_Var_Design_Coordinates);
MAKE_FUNCPTR(FT_Set_Pixel_Sizes);
MAKE_FUNCPTR(FT_Vector_Length);
#undef MAKE_FUNCPTR
#endif

#define FaceFromObject(o) ((FT_Face)(ULONG_PTR)(o))

/* A face keeps the size it was last scaled to: a hinted size runs the font's prep program on its first glyph only. */
static FT_Size freetype_set_face_size(FT_Face face, float emsize)
{
    ULONG_PTR key;
    FT_Size size;
    FT_Error error;

#ifdef __LIBERNT__
    if (!face)
        return NULL;
#endif
    key = FT_IS_SCALABLE(face) ? (ULONG_PTR)(FT_F26Dot6)(emsize * 64.0f + 0.5f) : (ULONG_PTR)(FT_UInt)emsize;
    size = face->generic.data;

    if (size && (ULONG_PTR)size->generic.data == key)
    {
        pFT_Activate_Size(size);
        return size;
    }

    if (pFT_New_Size(face, &size)) return NULL;

    pFT_Activate_Size(size);

    if (FT_IS_SCALABLE(face))
        error = pFT_Set_Char_Size(face, 0, (FT_F26Dot6)(emsize * 64.0f + 0.5f), 0, 0);
    else
        error = pFT_Set_Pixel_Sizes(face, emsize, emsize);
    if (error)
    {
        pFT_Done_Size(size);
        return NULL;
    }

    if (face->generic.data)
        pFT_Done_Size(face->generic.data);
    size->generic.data = (void *)key;
    face->generic.data = size;
    return size;
}

static BOOL freetype_glyph_has_contours(FT_Face face)
{
    return face->glyph->format == FT_GLYPH_FORMAT_OUTLINE && face->glyph->outline.n_contours;
}

static NTSTATUS process_attach(void *args)
{
    FT_Version_t FT_Version;

#ifdef __LIBERNT__
    InitializeCriticalSection(&library_cs);
#endif
#ifndef __LIBERNT__
    ft_handle = dlopen(SONAME_LIBFREETYPE, RTLD_NOW);
    if (!ft_handle)
    {
        WINE_MESSAGE("Wine cannot find the FreeType font library.\n");
        return STATUS_DLL_NOT_FOUND;
    }

#define LOAD_FUNCPTR(f) if((p##f = dlsym(ft_handle, #f)) == NULL){WARN("Can't find symbol %s\n", #f); goto sym_not_found;}
    LOAD_FUNCPTR(FT_Activate_Size)
    LOAD_FUNCPTR(FT_Done_Face)
    LOAD_FUNCPTR(FT_Done_FreeType)
    LOAD_FUNCPTR(FT_Done_Glyph)
    LOAD_FUNCPTR(FT_Done_Size)
    LOAD_FUNCPTR(FT_Get_Advance)
    LOAD_FUNCPTR(FT_Get_First_Char)
    LOAD_FUNCPTR(FT_Get_Glyph)
    LOAD_FUNCPTR(FT_Get_Kerning)
    LOAD_FUNCPTR(FT_Get_Sfnt_Table)
    LOAD_FUNCPTR(FT_Glyph_Copy)
    LOAD_FUNCPTR(FT_Glyph_Get_CBox)
    LOAD_FUNCPTR(FT_Glyph_Transform)
    LOAD_FUNCPTR(FT_Init_FreeType)
    LOAD_FUNCPTR(FT_Library_Version)
    LOAD_FUNCPTR(FT_Load_Glyph)
    LOAD_FUNCPTR(FT_Matrix_Multiply)
    LOAD_FUNCPTR(FT_MulDiv)
    LOAD_FUNCPTR(FT_New_Memory_Face)
    LOAD_FUNCPTR(FT_New_Size)
    LOAD_FUNCPTR(FT_Outline_Copy)
    LOAD_FUNCPTR(FT_Outline_Decompose)
    LOAD_FUNCPTR(FT_Outline_Done)
    LOAD_FUNCPTR(FT_Outline_EmboldenXY)
    LOAD_FUNCPTR(FT_Outline_Get_BBox)
    LOAD_FUNCPTR(FT_Outline_Get_Bitmap)
    LOAD_FUNCPTR(FT_Outline_Get_Orientation)
    LOAD_FUNCPTR(FT_Outline_New)
    LOAD_FUNCPTR(FT_Outline_Transform)
    LOAD_FUNCPTR(FT_Outline_Translate)
    LOAD_FUNCPTR(FT_Set_Char_Size)
    LOAD_FUNCPTR(FT_Set_Pixel_Sizes)
    LOAD_FUNCPTR(FT_Vector_Length)
#undef LOAD_FUNCPTR
    pFT_Done_MM_Var = dlsym(ft_handle, "FT_Done_MM_Var");
    pFT_Get_MM_Var = dlsym(ft_handle, "FT_Get_MM_Var");
    pFT_Set_Var_Design_Coordinates = dlsym(ft_handle, "FT_Set_Var_Design_Coordinates");
#endif

    if (pFT_Init_FreeType(&library) != 0)
    {
        ERR("Can't init FreeType library\n");
#ifndef __LIBERNT__
        dlclose(ft_handle);
        ft_handle = NULL;
#else
        DeleteCriticalSection(&library_cs);
#endif
        return STATUS_UNSUCCESSFUL;
    }
    pFT_Library_Version(library, &FT_Version.major, &FT_Version.minor, &FT_Version.patch);

    TRACE("FreeType version is %d.%d.%d\n", FT_Version.major, FT_Version.minor, FT_Version.patch);
    return STATUS_SUCCESS;

#ifndef __LIBERNT__
sym_not_found:
    WINE_MESSAGE("Wine cannot find certain functions that it needs from FreeType library.\n");
    dlclose(ft_handle);
    ft_handle = NULL;
    return STATUS_UNSUCCESSFUL;
#endif
}

static NTSTATUS process_detach(void *args)
{
#ifdef __LIBERNT__
    EnterCriticalSection(&library_cs);
#endif
    pFT_Done_FreeType(library);
#ifdef __LIBERNT__
    library = NULL;
    LeaveCriticalSection(&library_cs);
    DeleteCriticalSection(&library_cs);
#endif
    return STATUS_SUCCESS;
}

static FT_Error set_font_axis_coordinates(FT_Face face, const DWRITE_FONT_AXIS_VALUE *values, UINT32 count)
{
    FT_MM_Var *variation;
    FT_Fixed *coords;
    FT_Error error;
    UINT32 i, j;

#ifndef __LIBERNT__
    if (!pFT_Get_MM_Var || !pFT_Done_MM_Var || !pFT_Set_Var_Design_Coordinates)
        return FT_Err_Unimplemented_Feature;
#endif
    if ((error = pFT_Get_MM_Var(face, &variation)))
        return error;
    if (!(coords = calloc(variation->num_axis, sizeof(*coords))))
    {
        pFT_Done_MM_Var(library, variation);
        return FT_Err_Out_Of_Memory;
    }

    for (i = 0; i < variation->num_axis; ++i)
    {
        const FT_Var_Axis *axis = &variation->axis[i];

        coords[i] = axis->def;
        for (j = 0; j < count; ++j)
        {
            UINT32 tag = values[j].axisTag;
            double scaled;
            if (axis->tag != FT_MAKE_TAG(tag & 0xff, (tag >> 8) & 0xff, (tag >> 16) & 0xff, tag >> 24))
                continue;

            scaled = values[j].value * 65536.0;
            if (scaled <= axis->minimum)
                coords[i] = axis->minimum;
            else if (scaled >= axis->maximum)
                coords[i] = axis->maximum;
            else
                coords[i] = scaled < 0.0 ? (FT_Fixed)(scaled - 0.5) : (FT_Fixed)(scaled + 0.5);
            break;
        }
    }
    error = pFT_Set_Var_Design_Coordinates(face, variation->num_axis, coords);
    free(coords);
    pFT_Done_MM_Var(library, variation);
    return error;
}

static NTSTATUS create_font_object(void *args)
{
    struct create_font_object_params *params = args;
    FT_Face face = NULL;
    FT_Error fterror;

#ifdef __LIBERNT__
    FT_Parameter parameter = {FT_PARAM_TAG_IGNORE_TRUETYPE_VVAR, NULL};
    const FT_Open_Args open_args =
    {
        .flags = FT_OPEN_MEMORY | FT_OPEN_PARAMS,
        .memory_base = params->data,
        .memory_size = params->size,
        .num_params = 1,
        .params = &parameter,
    };

    EnterCriticalSection(&library_cs);
    fterror = FT_Open_Face(library, &open_args, params->index, &face);
#else
    fterror = pFT_New_Memory_Face(library, params->data, params->size, params->index, &face);
#endif
    if (!fterror && params->axis_value_count)
    {
        fterror = set_font_axis_coordinates(face, params->axis_values, params->axis_value_count);
        if (fterror)
            pFT_Done_Face(face);
    }
#ifdef __LIBERNT__
    LeaveCriticalSection(&library_cs);
#endif
    if (fterror != FT_Err_Ok)
    {
        WARN("Failed to create a face object, error %d.\n", fterror);
        return STATUS_UNSUCCESSFUL;
    }

    *params->object = (ULONG_PTR)face;

    return STATUS_SUCCESS;
}

static NTSTATUS release_font_object(void *args)
{
    struct release_font_object_params *params = args;
#ifdef __LIBERNT__
    EnterCriticalSection(&library_cs);
#endif
    pFT_Done_Face(FaceFromObject(params->object));
#ifdef __LIBERNT__
    LeaveCriticalSection(&library_cs);
#endif
    return STATUS_SUCCESS;
}

static void freetype_get_cff_oblique_bounds(const FT_Outline *outline, struct dwrite_glyph_metrics *metrics)
{
    INT64 ymin, ymax;
    unsigned int i;

    if (!outline->n_points)
        return;

    ymin = ymax = (INT64)outline->points[0].y * 256 - (INT64)outline->points[0].x * 87;
    for (i = 1; i < outline->n_points; ++i)
    {
        INT64 y = (INT64)outline->points[i].y * 256 - (INT64)outline->points[i].x * 87;

        ymin = min(ymin, y);
        ymax = max(ymax, y);
    }

    metrics->cff_oblique_ymin = ymin >> 14;
    metrics->cff_oblique_ymax = (ymax + 0x3fff) >> 14;
}

static void freetype_round_cff_design_metrics(FT_Glyph_Metrics *metrics)
{
    INT64 right = ((INT64)metrics->horiBearingX + metrics->width + 63) >> 6;
    INT64 bottom = ((INT64)metrics->horiBearingY - metrics->height) >> 6;

    metrics->horiBearingX >>= 6;
    metrics->horiBearingY = ((INT64)metrics->horiBearingY + 63) >> 6;
    metrics->width = right - metrics->horiBearingX;
    metrics->height = metrics->horiBearingY - bottom;
    metrics->horiAdvance >>= 6;
    metrics->vertAdvance >>= 6;
    metrics->vertBearingY >>= 6;
}

static NTSTATUS get_design_glyph_metrics(void *args)
{
    struct get_design_glyph_metrics_params *params = args;
    FT_Face face = FaceFromObject(params->object);
    DWRITE_GLYPH_METRICS *design = &params->metrics->design;
    BOOL truetype = !!(params->glyph_image_formats & DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE);
    BOOL cff = !!(params->glyph_image_formats & DWRITE_GLYPH_IMAGE_FORMATS_CFF);
    FT_Int32 flags = cff ? FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP : FT_LOAD_NO_SCALE;
#ifdef __LIBERNT__
    if (cff)
        flags |= FT_LOAD_CFF_FRACTIONAL;
    else if (truetype && FT_HAS_MULTIPLE_MASTERS(face) && FT_HAS_VERTICAL(face))
        flags |= FT_LOAD_TT_PARENT_VERTICAL_METRICS;
#endif

    if (!freetype_set_face_size(face, params->upem))
        return STATUS_UNSUCCESSFUL;

    if (!pFT_Load_Glyph(face, params->glyph, flags))
    {
        FT_Glyph_Metrics metrics = face->glyph->metrics;
        BOOL outlines = truetype || cff;
        BOOL has_vertical_metrics = outlines && FT_HAS_VERTICAL(face);

        params->metrics->cff_oblique_ymin = params->metrics->cff_oblique_ymax = 0;
        if (cff)
        {
            if (params->simulations & DWRITE_FONT_SIMULATIONS_OBLIQUE && face->glyph->format == FT_GLYPH_FORMAT_OUTLINE)
                freetype_get_cff_oblique_bounds(&face->glyph->outline, params->metrics);
            freetype_round_cff_design_metrics(&metrics);
        }
        design->leftSideBearing = metrics.horiBearingX;
        params->metrics->gdi_advance_width = design->advanceWidth = metrics.horiAdvance;
        design->rightSideBearing = metrics.horiAdvance - metrics.horiBearingX - metrics.width;

        params->metrics->gdi_advance_height = design->advanceHeight = metrics.vertAdvance;
        design->verticalOriginY = params->ascent;
        if (has_vertical_metrics)
            design->verticalOriginY = metrics.horiBearingY + metrics.vertBearingY;
        params->metrics->gdi_vertical_origin = design->verticalOriginY;
        params->metrics->has_vertical_metrics = has_vertical_metrics;
        params->metrics->gdi_top_side_bearing = (INT32)params->ascent - metrics.horiBearingY;
        design->topSideBearing = design->verticalOriginY - metrics.horiBearingY;
        design->bottomSideBearing = metrics.vertAdvance - metrics.height - design->topSideBearing;
        params->metrics->gdi_bottom_side_bearing = design->bottomSideBearing + design->topSideBearing -
                params->metrics->gdi_top_side_bearing;

        /* Adjust in case of bold simulation, glyphs without contours are ignored. */
        if (params->simulations & DWRITE_FONT_SIMULATIONS_BOLD && freetype_glyph_has_contours(face))
        {
            unsigned int adjustment = (params->upem + (outlines ? 25 : 49)) / 50;

            if (design->advanceWidth)
                design->advanceWidth += adjustment;
            if (outlines)
            {
                if (design->advanceHeight)
                {
                    design->advanceHeight += adjustment;
                    design->verticalOriginY += adjustment;
                }
                else if (has_vertical_metrics)
                    design->topSideBearing -= adjustment;
            }
        }
    }

    return STATUS_SUCCESS;
}

struct decompose_context
{
    struct dwrite_outline *outline;
    float scale;
    BOOL figure_started;
    BOOL move_to;     /* last call was 'move_to' */
    FT_Vector start;
    FT_Vector origin; /* 'pen' position from last call */
};

static inline void ft_vector_to_d2d_point(const FT_Vector *v, float scale, D2D1_POINT_2F *p)
{
    p->x = v->x * scale;
    p->y = v->y * scale;
}

static int dwrite_outline_push_tag(struct dwrite_outline *outline, unsigned char tag)
{
    if (outline->tags.size < outline->tags.count + 1)
        return 1;

    outline->tags.values[outline->tags.count++] = tag;

    return 0;
}

static int dwrite_outline_push_points(struct dwrite_outline *outline, const D2D1_POINT_2F *points, unsigned int count)
{
    if (outline->points.size < outline->points.count + count)
        return 1;

    memcpy(&outline->points.values[outline->points.count], points, sizeof(*points) * count);
    outline->points.count += count;

    return 0;
}

static int decompose_beginfigure(struct decompose_context *ctxt)
{
    D2D1_POINT_2F point;
    int ret;

    if (!ctxt->move_to)
        return 0;

    ft_vector_to_d2d_point(&ctxt->origin, ctxt->scale, &point);
    if ((ret = dwrite_outline_push_tag(ctxt->outline, OUTLINE_BEGIN_FIGURE))) return ret;
    if ((ret = dwrite_outline_push_points(ctxt->outline, &point, 1))) return ret;

    ctxt->figure_started = TRUE;
    ctxt->move_to = FALSE;

    return 0;
}

static int decompose_endfigure(struct decompose_context *ctxt)
{
    struct dwrite_outline *outline = ctxt->outline;

    if (!ctxt->figure_started)
        return 0;

    if (outline->tags.values[outline->tags.count - 1] == OUTLINE_LINE &&
            ctxt->origin.x == ctxt->start.x && ctxt->origin.y == ctxt->start.y)
    {
        --outline->tags.count;
        --outline->points.count;
    }

    ctxt->figure_started = FALSE;
    return dwrite_outline_push_tag(outline, OUTLINE_END_FIGURE);
}

static int decompose_move_to(const FT_Vector *to, void *user)
{
    struct decompose_context *ctxt = (struct decompose_context *)user;
    int ret;

    if ((ret = decompose_endfigure(ctxt)))
        return ret;
    ctxt->move_to = TRUE;
    ctxt->origin = ctxt->start = *to;

    return 0;
}

static int decompose_line_to(const FT_Vector *to, void *user)
{
    struct decompose_context *ctxt = (struct decompose_context *)user;
    D2D1_POINT_2F point;
    int ret;

    /* Special case for empty contours, in a way freetype returns them. */
    if (ctxt->move_to && !memcmp(to, &ctxt->origin, sizeof(*to)))
        return 0;

    ft_vector_to_d2d_point(to, ctxt->scale, &point);

    if ((ret = decompose_beginfigure(ctxt))) return ret;
    if ((ret = dwrite_outline_push_points(ctxt->outline, &point, 1))) return ret;
    if ((ret = dwrite_outline_push_tag(ctxt->outline, OUTLINE_LINE))) return ret;

    ctxt->origin = *to;
    return 0;
}

static int decompose_conic_to(const FT_Vector *control, const FT_Vector *to, void *user)
{
    struct decompose_context *ctxt = (struct decompose_context *)user;
    D2D1_POINT_2F origin, control_point, points[3];
    int ret;

    if ((ret = decompose_beginfigure(ctxt)))
        return ret;

    /* convert from quadratic to cubic */

    /*
       The parametric eqn for a cubic Bezier is, from PLRM:
       r(t) = at^3 + bt^2 + ct + r0
       with the control points:
       r1 = r0 + c/3
       r2 = r1 + (c + b)/3
       r3 = r0 + c + b + a

       A quadratic Bezier has the form:
       p(t) = (1-t)^2 p0 + 2(1-t)t p1 + t^2 p2

       So equating powers of t leads to:
       r1 = 2/3 p1 + 1/3 p0
       r2 = 2/3 p1 + 1/3 p2
       and of course r0 = p0, r3 = p2
    */

    /* r1 = 1/3 p0 + 2/3 p1
       r2 = 1/3 p2 + 2/3 p1 */
    ft_vector_to_d2d_point(&ctxt->origin, ctxt->scale, &origin);
    ft_vector_to_d2d_point(control, ctxt->scale, &control_point);
    ft_vector_to_d2d_point(to, ctxt->scale, points + 2);
    points[0].x = (origin.x + 2.0f * control_point.x) / 3.0f;
    points[0].y = (origin.y + 2.0f * control_point.y) / 3.0f;
    points[1].x = (points[2].x + 2.0f * control_point.x) / 3.0f;
    points[1].y = (points[2].y + 2.0f * control_point.y) / 3.0f;
    if ((ret = dwrite_outline_push_points(ctxt->outline, points, 3))) return ret;
    if ((ret = dwrite_outline_push_tag(ctxt->outline, OUTLINE_BEZIER))) return ret;
    ctxt->origin = *to;
    return 0;
}

static int decompose_cubic_to(const FT_Vector *control1, const FT_Vector *control2,
    const FT_Vector *to, void *user)
{
    struct decompose_context *ctxt = (struct decompose_context *)user;
    D2D1_POINT_2F points[3];
    int ret;

    if ((ret = decompose_beginfigure(ctxt)))
        return ret;

    ft_vector_to_d2d_point(control1, ctxt->scale, points);
    ft_vector_to_d2d_point(control2, ctxt->scale, points + 1);
    ft_vector_to_d2d_point(to, ctxt->scale, points + 2);
    ctxt->origin = *to;

    if ((ret = dwrite_outline_push_points(ctxt->outline, points, 3))) return ret;
    if ((ret = dwrite_outline_push_tag(ctxt->outline, OUTLINE_BEZIER))) return ret;

    return 0;
}

static int decompose_outline(FT_Outline *ft_outline, float scale, struct dwrite_outline *outline)
{
    static const FT_Outline_Funcs decompose_funcs =
    {
        decompose_move_to,
        decompose_line_to,
        decompose_conic_to,
        decompose_cubic_to,
        0,
        0
    };
    struct decompose_context context = { 0 };
    int ret;

    context.outline = outline;
    context.scale = scale;

    ret = pFT_Outline_Decompose(ft_outline, &decompose_funcs, &context);

    if (!ret)
        ret = decompose_endfigure(&context);

    return ret;
}

static void embolden_glyph_outline(FT_Outline *outline, FLOAT emsize)
{
    FT_Pos strength;

    strength = pFT_MulDiv(emsize, 1 << 6, 24);
    pFT_Outline_EmboldenXY(outline, strength, 0);
}

static FT_Pos cff_embolden_offset(double in, double out, double in_cross, double out_cross, FT_Pos strength)
{
    double in_weight, out_weight, weight;

    if (!in && !out)
        return strength / 2;
    if (in <= 0.0 && out <= 0.0)
        return 0;
    if (in >= 0.0 && out >= 0.0)
        return strength;

    in_weight = in * out_cross;
    out_weight = out * in_cross;
    if (in_weight < 0.0)
        in_weight = -in_weight;
    if (out_weight < 0.0)
        out_weight = -out_weight;
    weight = in_weight + out_weight;
    return weight ? (FT_Pos)(strength * (in > 0.0 ? in_weight : out_weight) / weight + 0.5) : strength / 2;
}

static void embolden_cff_outline(FT_Outline *outline, FT_Pos strength_x, FT_Pos strength_y)
{
    FT_Orientation orientation = pFT_Outline_Get_Orientation(outline);
    unsigned int contour, first = 0, last, i;
    double winding;

    if (orientation == FT_ORIENTATION_NONE)
        return;
    winding = orientation == FT_ORIENTATION_TRUETYPE ? 1.0 : -1.0;

    for (contour = 0; contour < outline->n_contours; ++contour)
    {
        FT_Vector start = outline->points[first];
        FT_Vector previous;

        last = outline->contours[contour];
        previous = outline->points[last];
        for (i = first; i <= last; ++i)
        {
            FT_Vector current = outline->points[i];
            FT_Vector next = i == last ? start : outline->points[i + 1];
            double in_x = winding * ((double)current.x - previous.x);
            double in_y = winding * ((double)current.y - previous.y);
            double out_x = winding * ((double)next.x - current.x);
            double out_y = winding * ((double)next.y - current.y);
            double turn = in_x * out_y - in_y * out_x;

            if (in_x * out_x < 0.0 && in_y * out_y < 0.0 && turn)
            {
                BOOL convex = winding * turn < 0.0;

                if ((winding * in_x > 0.0) == convex)
                    outline->points[i].x += strength_x;
                if ((winding * in_y > 0.0) == convex)
                    outline->points[i].y += strength_y;
            }
            else
            {
                outline->points[i].x += cff_embolden_offset(-in_y, -out_y, in_x, out_x, strength_x);
                outline->points[i].y += cff_embolden_offset(in_x, out_x, in_y, out_y, strength_y);
            }
            previous = current;
        }
        first = last + 1;
    }
}

static void embolden_cff_glyph(FT_Outline *outline, FT_UShort upem, FT_Fixed oblique, BOOL sideways)
{
    FT_Pos strength_x = pFT_MulDiv(upem, 1310, 1 << 10), strength_y = strength_x;

    if (oblique)
    {
        FT_Matrix shear = { 1 << 16, 0, 0, 1 << 16 };
        FT_Pos oblique_strength = pFT_MulDiv(upem, 373699, 1 << 18);

        if (sideways)
        {
            shear.yx = -oblique;
            strength_x = oblique_strength;
        }
        else
        {
            shear.xy = oblique;
            strength_y = oblique_strength;
        }
        pFT_Outline_Transform(outline, &shear);
    }

    embolden_cff_outline(outline, strength_x, strength_y);
}

struct truetype_bold_edge
{
    FT_Vector normal, shift;
    double projection;
};

static FT_Pos truetype_bold_edge_shift(FT_Pos normal, FT_Pos length, FT_Pos center, FT_Pos strength)
{
    double unit = (double)normal * 64.0 / length;
    FT_Pos quantized = (FT_Pos)unit;

    if (quantized > unit) --quantized;
    return quantized * (quantized < 0 ? center : strength - center);
}

static struct truetype_bold_edge truetype_bold_edge(const FT_Vector *from, const FT_Vector *to,
        FT_Pos winding, const FT_Vector *center, const FT_Vector *strength)
{
    struct truetype_bold_edge edge;
    FT_Pos length;

    edge.normal.x = winding * (from->y - to->y);
    edge.normal.y = winding * (to->x - from->x);
    length = pFT_Vector_Length(&edge.normal);
    edge.shift.x = truetype_bold_edge_shift(edge.normal.x, length, center->x, strength->x);
    edge.shift.y = truetype_bold_edge_shift(edge.normal.y, length, center->y, strength->y);
    edge.projection = (double)edge.normal.x * edge.shift.x + (double)edge.normal.y * edge.shift.y;
    return edge;
}

static FT_Vector truetype_bold_join(const struct truetype_bold_edge *in, const struct truetype_bold_edge *out,
        const FT_Vector *center, const FT_Vector *strength)
{
    double det = (double)in->normal.x * out->normal.y - (double)in->normal.y * out->normal.x;
    double x, y;
    FT_Vector shift;

    if (det)
    {
        x = (in->projection * out->normal.y - in->normal.y * out->projection) / det;
        y = (in->normal.x * out->projection - in->projection * out->normal.x) / det;
    }
    else
    {
        x = (in->shift.x + out->shift.x) * 0.5;
        y = (in->shift.y + out->shift.y) * 0.5;
    }
    shift.x = (FT_Pos)(min(max(x + center->x * 64.0, 0.0), strength->x * 64.0) + 0.5);
    y += center->y * 64.0;
    shift.y = y > strength->y * 64.0 ? center->y * 128 : (FT_Pos)(max(y, 0.0) + 0.5);
    return shift;
}

static BOOL outline_points_equal(const FT_Vector *a, const FT_Vector *b)
{
    return a->x == b->x && a->y == b->y;
}

static void embolden_truetype_outline(FT_Outline *outline, FT_UShort upem)
{
    FT_Orientation orientation = pFT_Outline_Get_Orientation(outline);
    FT_Pos weight = (FT_Pos)upem * 1310, winding;
    FT_Vector strength = { (weight + 0xffff) >> 16, weight >> 16 };
    FT_Vector center = { strength.x / 2, (strength.y + 1) / 2 };
    FT_Vector *points = outline->points;
    unsigned int contour, first = 0;

    if (orientation == FT_ORIENTATION_NONE)
        return;
    winding = orientation == FT_ORIENTATION_TRUETYPE ? 1 : -1;

    for (contour = 0; contour < outline->n_contours; ++contour)
    {
        unsigned int end = outline->contours[contour], last = end, i;
        struct truetype_bold_edge in, out;
        FT_Vector start = points[first];

        while (last > first && outline_points_equal(&start, &points[last]))
            --last;
        if (last > first)
        {
            in = truetype_bold_edge(&points[last], &start, winding, &center, &strength);
            for (i = first; i <= last;)
            {
                FT_Vector current = points[i], shift;
                unsigned int next = i + 1;

                while (next <= last && outline_points_equal(&current, &points[next]))
                    ++next;
                out = truetype_bold_edge(&current, next <= last ? &points[next] : &start, winding, &center, &strength);
                shift = truetype_bold_join(&in, &out, &center, &strength);
                current.x += shift.x;
                current.y += shift.y;
                while (i < next)
                    points[i++] = current;
                in = out;
            }
            for (; i <= end; ++i)
                points[i] = points[first];
        }
        first = end + 1;
    }
}

static void embolden_glyph(FT_Glyph glyph, FLOAT emsize)
{
    FT_OutlineGlyph outline_glyph = (FT_OutlineGlyph)glyph;

    if (glyph->format != FT_GLYPH_FORMAT_OUTLINE)
        return;

    embolden_glyph_outline(&outline_glyph->outline, emsize);
}

static NTSTATUS get_glyph_outline(void *args)
{
    struct get_glyph_outline_params *params = args;
    FT_Face face = FaceFromObject(params->object);
    FT_Int32 load_flags = FT_LOAD_NO_BITMAP;
    float load_size = params->emsize, scale = 1.0f / 64.0f;
    BOOL bold = !!(params->simulations & DWRITE_FONT_SIMULATIONS_BOLD);
    BOOL cff = !!(params->glyph_image_formats & DWRITE_GLYPH_IMAGE_FORMATS_CFF);
    BOOL truetype = !!(params->glyph_image_formats & DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE);
    BOOL design = face && face->units_per_EM && params->emsize > 0.0f &&
            (cff || truetype);

    if (design)
    {
        load_size = face->units_per_EM;
        scale *= params->emsize / load_size;
        load_flags |= FT_LOAD_NO_HINTING;
#ifdef __LIBERNT__
        if (cff)
        {
            load_flags |= FT_LOAD_CFF_FRACTIONAL;
            if (!params->simulations)
            {
                load_flags |= FT_LOAD_CFF_EXTENDED_FRACTION;
                scale *= 64.0f / (1u << FT_CFF_EXTENDED_FRACTION_BITS);
            }
        }
        else if (truetype)
            load_flags |= FT_LOAD_TT_FRACTIONAL_OFFSETS;
#endif
    }

    if (!freetype_set_face_size(face, load_size))
        return STATUS_UNSUCCESSFUL;

    if (!pFT_Load_Glyph(face, params->glyph, load_flags))
    {
        FT_Outline *ft_outline = &face->glyph->outline;
        FT_Fixed oblique = params->simulations & DWRITE_FONT_SIMULATIONS_OBLIQUE ? 87 << 8 : 0;
        FT_Matrix m;

#ifdef __LIBERNT__
        if (ft_outline->flags & FT_OUTLINE_LIBERNT_CFF2_DESIGN)
            scale *= 1.0f / (1u << (FT_CFF2_DESIGN_FRACTION_BITS - FT_CFF_EXTENDED_FRACTION_BITS));
#endif

        if (params->outline->points.values)
        {
            if (bold)
            {
                if (cff && design)
                {
                    embolden_cff_glyph(ft_outline, face->units_per_EM, oblique, params->sideways);
                    oblique = 0;
                }
                else if (truetype && design)
                    embolden_truetype_outline(ft_outline, face->units_per_EM);
                else
                    embolden_glyph_outline(ft_outline, params->emsize);
            }

            if (params->sideways)
            {
                m.xx = oblique;
                m.xy = -(1 << 16);
                m.yx = -(1 << 16);
                m.yy = 0;
            }
            else
            {
                m.xx = 1 << 16;
                m.xy = oblique;
                m.yx = 0;
                m.yy = -(1 << 16); /* flip Y axis */
            }

            pFT_Outline_Transform(ft_outline, &m);
            decompose_outline(ft_outline, scale, params->outline);
        }
        else
        {
            /* Intentionally overestimate numbers to keep it simple. */
            params->outline->points.count = ft_outline->n_points * 3;
            params->outline->tags.count = ft_outline->n_points + ft_outline->n_contours * 2;
        }
    }

    return STATUS_SUCCESS;
}

static NTSTATUS get_glyph_count(void *args)
{
    struct get_glyph_count_params *params = args;
    FT_Face face = FaceFromObject(params->object);

    *params->count = face ? face->num_glyphs : 0;

    return STATUS_SUCCESS;
}

static inline void ft_matrix_from_matrix_2x2(const MATRIX_2X2 *m, FT_Matrix *ft_matrix)
{
    ft_matrix->xx =  m->m11 * 0x10000;
    ft_matrix->xy = -m->m21 * 0x10000;
    ft_matrix->yx = -m->m12 * 0x10000;
    ft_matrix->yy =  m->m22 * 0x10000;
}

static BOOL get_glyph_transform(unsigned int simulations, const MATRIX_2X2 *m, FT_Matrix *ret)
{
    FT_Matrix ftm;

    ret->xx = 1 << 16;
    ret->xy = 0;
    ret->yx = 0;
    ret->yy = 1 << 16;

    /* Some fonts provide mostly bitmaps and very few outlines, for example for .notdef.
       Disable transform if that's the case. */
    if (!memcmp(m, &identity_2x2, sizeof(*m)) && !simulations)
        return FALSE;

    if (simulations & DWRITE_FONT_SIMULATIONS_OBLIQUE)
    {
        ftm.xx =  1 << 16;
        ftm.xy = (1 << 16) / 3;
        ftm.yx =  0;
        ftm.yy =  1 << 16;
        pFT_Matrix_Multiply(&ftm, ret);
    }

    ft_matrix_from_matrix_2x2(m, &ftm);
    pFT_Matrix_Multiply(&ftm, ret);

    return TRUE;
}

static BOOL is_natural_sample_grid(struct dwrite_sample_grid grid)
{
    return grid.vertical == 1 && grid.horizontal > 1;
}

static FT_Int32 get_glyph_load_flags(unsigned int gridfit, BOOL needs_transform, struct dwrite_sample_grid grid)
{
    FT_Int32 flags = FT_LOAD_NO_AUTOHINT;

#ifdef __LIBERNT__
    if (is_natural_sample_grid(grid))
        flags |= FT_LOAD_TT_ASYMMETRIC_SMOOTHING;
#endif
    if (grid.horizontal == 1)
        flags |= FT_LOAD_TARGET_MONO;
    if (!gridfit)
        flags |= FT_LOAD_NO_HINTING;
    if (needs_transform)
        flags |= FT_LOAD_NO_BITMAP;
    return flags;
}

static void translate_glyph(FT_Glyph glyph, float offset_x, float offset_y)
{
    if (glyph->format != FT_GLYPH_FORMAT_OUTLINE || (!offset_x && !offset_y))
        return;

    pFT_Outline_Translate(&((FT_OutlineGlyph)glyph)->outline,
            (FT_Pos)(offset_x * 64.0f + 0.5f), -(FT_Pos)(offset_y * 64.0f + 0.5f));
}

static LONG floor_divide(LONGLONG value, LONG divisor)
{
    return value / divisor - (value % divisor < 0);
}

static LONGLONG round_subpixel(LONGLONG scaled)
{
    LONGLONG base = floor_divide(scaled, 64);
    unsigned int fraction = scaled - base * 64;

    return base + (fraction > 32 || (fraction == 32 && (base & 1)));
}

static BOOL use_cff_downsampled_origin(unsigned int sampling, unsigned int formats, BOOL transformed)
{
    return (sampling == DWRITE_GLYPH_BBOX_GRAYSCALE_DOWNSAMPLED ||
            sampling == DWRITE_GLYPH_BBOX_GRAYSCALE_DOWNSAMPLED_RUN) &&
            (formats & DWRITE_GLYPH_IMAGE_FORMATS_CFF) && !transformed;
}

static BOOL use_cff_cleartype(unsigned int sampling, unsigned int formats, BOOL gridfit,
        const MATRIX_2X2 *transform, unsigned int simulations)
{
    return (sampling == DWRITE_GLYPH_BBOX_CLEARTYPE_SYMMETRIC ||
            sampling == DWRITE_GLYPH_BBOX_CLEARTYPE_NATURAL) &&
            (formats & DWRITE_GLYPH_IMAGE_FORMATS_CFF) && !gridfit &&
            (!transform || (!simulations && !transform->m12 && !transform->m21 &&
             transform->m11 > 0.0f && isfinite(transform->m11) && transform->m22 > 0.0f && isfinite(transform->m22)));
}

static BOOL use_truetype_samples(struct dwrite_sample_grid grid, unsigned int formats)
{
    return grid.horizontal && !grid.downsampled && (formats & DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE);
}

static BOOL use_cff_cleartype_area(struct dwrite_sample_grid grid, BOOL cff_cleartype, float emsize)
{
    return cff_cleartype && grid.vertical == CLEARTYPE_NATURAL_VERTICAL_SAMPLES &&
            (double)emsize * grid.horizontal * 64.0 + 0.5 >= 400.0 * 64.0;
}

static unsigned int get_sampled_glyph_vertical_scale(BOOL area_coverage)
{
#ifdef __LIBERNT__
    if (area_coverage)
        return 1u << (FT_OUTLINE_LIBERNT_COVERAGE_Y_BITS - 6);
#else
    (void)area_coverage;
#endif
    return 1;
}

static BOOL prepare_sampled_glyph(FT_Glyph glyph, float offset_x, float offset_y,
        struct dwrite_sample_grid grid, BOOL run, BOOL cff_origin, BOOL cff_cleartype, BOOL area_coverage,
        BOOL prescaled, BOOL truetype, unsigned int *phase)
{
    unsigned int scale_y = get_sampled_glyph_vertical_scale(area_coverage);
    unsigned int vertical = grid.vertical * scale_y;
    LONG origin_x = offset_x * grid.horizontal + 0.5f;
    LONG origin_y = offset_y * grid.vertical + 0.5f;
    FT_Outline *outline;
    unsigned int i;

    if (glyph->format != FT_GLYPH_FORMAT_OUTLINE)
        return FALSE;

    outline = &((FT_OutlineGlyph)glyph)->outline;
    if (grid.downsampled)
    {
        LONG half_x = offset_x * 2.0f + 0.5f;
        LONG half_y = offset_y * 2.0f + 0.5f;
        FT_BBox bounds;
        LONG left;

        if (pFT_Outline_Get_BBox(outline, &bounds))
            return FALSE;
        left = floor_divide((LONGLONG)bounds.xMin * (prescaled ? 1 : grid.horizontal) + 31, 64);
        /* Place the first sample on the half-pixel grid. */
        origin_x = 2 * half_x - (!cff_origin && (left & 1));
        origin_y = 2 * half_y;
        if (phase)
        {
            /* CFF runs use the same filter phase for each glyph. */
            if (!run)
                *phase = (half_x ^ half_y) & 1;
            else if (!cff_origin)
            {
                LONG top = floor_divide(31 - (LONGLONG)bounds.yMax * (prescaled ? 1 : grid.vertical), 64);

                *phase = (floor_divide(left, 2) ^ floor_divide(top, 2)) & 1;
            }
        }
    }
    for (i = 0; i < outline->n_points; ++i)
    {
        LONGLONG x = outline->points[i].x;
        LONGLONG y = outline->points[i].y;

        if (!prescaled)
        {
            x *= grid.horizontal;
            y *= vertical;
        }
        else if (grid.horizontal != vertical)
            y = y * vertical / grid.horizontal;

        if (!grid.grayscale && !cff_cleartype && !truetype)
        {
            x = round_subpixel(x) * 64;
            y = round_subpixel(y) * 64;
        }
        x += (LONGLONG)origin_x * 64;
        y -= (LONGLONG)origin_y * 64 * scale_y;
        if (x < LONG_MIN || x > LONG_MAX || y < LONG_MIN || y > LONG_MAX)
            return FALSE;
        outline->points[i].x = x;
        outline->points[i].y = y;
    }
    return TRUE;
}

static int get_cff_sample_darkening(FT_Face face, unsigned int glyph, unsigned int sampling,
        BOOL gridfit, BOOL transformed, float emsize)
{
#ifdef __LIBERNT__
    FT_UInt units_per_em;
    FT_Pos stem_width;
    float width;

    if ((sampling != DWRITE_GLYPH_BBOX_GRAYSCALE_SYMMETRIC &&
            sampling != DWRITE_GLYPH_BBOX_GRAYSCALE_DOWNSAMPLED &&
            sampling != DWRITE_GLYPH_BBOX_GRAYSCALE_DOWNSAMPLED_RUN &&
            sampling != DWRITE_GLYPH_BBOX_CLEARTYPE_SYMMETRIC) || gridfit || transformed ||
            !FT_Get_CFF_Standard_Vertical_Width(face, glyph, &stem_width, &units_per_em))
        return -1;

    if (sampling == DWRITE_GLYPH_BBOX_CLEARTYPE_SYMMETRIC)
    {
        const double scale = CLEARTYPE_HORIZONTAL_SAMPLES * 65536.0;
        double stem = stem_width > 0 ? floor(emsize * scale / units_per_em + 0.5) * stem_width / scale :
                emsize * (1.0 / 20.0);
        double amount = min(max(11.0, 20.5 - 10.0 * stem), 35.5 - 15.0 * stem);
        int samples;

        if (!(amount > 1.0))
            return 0;
        if (amount > 15.0)
            return 15;
        samples = amount;
        return samples - (samples == amount);
    }

    width = emsize * (stem_width > 0 ? (float)stem_width / units_per_em : 52.0f / 1024.0f);
    if (width <= 0.5f)
        return 8;
    if (width < 1.0f)
        return 8.5f - (width - 0.5f) * 6.0f;
    if (width <= 1.75f)
        return 5;
    if (width < 2.25f)
        return 5.5f - (width - 1.75f) * 10.0f;
    return 0;
#else
    return -1;
#endif
}

static NTSTATUS get_sampled_glyph_bbox(FT_Glyph glyph, const struct get_glyph_bbox_params *params,
        struct dwrite_sample_grid grid, BOOL transformed, int darkening, BOOL cff_cleartype, BOOL prescaled)
{
    BOOL cff_downsampled = use_cff_downsampled_origin(params->rounding, params->glyph_image_formats, transformed);
    BOOL cff_symmetric = darkening >= 0 && grid.grayscale && !grid.downsampled;
    BOOL truetype = use_truetype_samples(grid, params->glyph_image_formats);
    BOOL area_coverage = use_cff_cleartype_area(grid, cff_cleartype,
            params->emsize * (transformed ? params->m.m11 : 1.0f));
    BOOL apply_x_phase = cff_downsampled || cff_symmetric || cff_cleartype;
    BOOL apply_y_phase = (cff_downsampled && !params->gridfit) || cff_symmetric || cff_cleartype;
    unsigned int phase_count = cff_cleartype || cff_symmetric ? grid.horizontal : 2;
    unsigned int vertical_phase_count = cff_cleartype ? grid.vertical : phase_count;
    unsigned int x_phase = apply_x_phase ? params->offset_x * phase_count + 0.5f : 0;
    unsigned int y_phase = apply_y_phase ? params->offset_y * vertical_phase_count + 0.5f : 0;
    LONGLONG left, top, right, bottom;
    FT_Outline *outline;
    FT_BBox bbox;

    if (!prepare_sampled_glyph(glyph, apply_x_phase ? 0.0f : params->offset_x,
            apply_y_phase ? 0.0f : params->offset_y, grid, FALSE, cff_downsampled, cff_cleartype,
            area_coverage, prescaled, truetype, NULL))
        return STATUS_UNSUCCESSFUL;

    outline = &((FT_OutlineGlyph)glyph)->outline;
    if (!outline->n_points)
        return STATUS_SUCCESS;
    if (pFT_Outline_Get_BBox(outline, &bbox))
        return STATUS_UNSUCCESSFUL;

    left = bbox.xMin;
    top = -(LONGLONG)bbox.yMax;
    right = bbox.xMax;
    bottom = -(LONGLONG)bbox.yMin;
    if (cff_cleartype)
    {
        if (area_coverage)
        {
            LONG vertical_precision = 64 * get_sampled_glyph_vertical_scale(area_coverage);

            left = 64ll * floor_divide(left, 64) + x_phase * 64;
            right = -64ll * floor_divide(-right, 64) + x_phase * 64;
            top = 64ll * floor_divide(top, vertical_precision);
            bottom = -64ll * floor_divide(-bottom, vertical_precision);
        }
        else
        {
            left = 64ll * grid.vertical * floor_divide(round_subpixel(left), grid.vertical) + x_phase * 64;
            right = -64ll * grid.vertical * floor_divide(-round_subpixel(right), grid.vertical) + x_phase * 64;
            if (grid.vertical == CLEARTYPE_NATURAL_VERTICAL_SAMPLES)
            {
                top = 64ll * floor_divide(top + 31, 64);
                bottom = 64ll * floor_divide(bottom + 31, 64);
            }
            else
            {
                top = round_subpixel(top) * 64;
                bottom = round_subpixel(bottom) * 64;
            }
        }
        x_phase = 0;
        if (darkening > 0)
            right += 64ll * ((darkening + grid.vertical - 1) / grid.vertical);
    }
    if (grid.grayscale || truetype)
    {
        left = -64ll * floor_divide(32 - left, 64);
        top = -64ll * floor_divide(32 - top, 64);
        right = 64ll * floor_divide(right + 32, 64);
        bottom = 64ll * floor_divide(bottom + 32, 64);
    }
    if (truetype)
    {
        /* An outline between two samples still covers one. */
        if (left == right)
            right += 64;
        if (top == bottom)
            top -= 64;
    }
    SetRect(params->bbox, floor_divide(left - grid.padding * 64, grid.horizontal * 64) + x_phase / phase_count,
            floor_divide(top, grid.vertical * 64) + y_phase / vertical_phase_count,
            -floor_divide(-right - grid.padding * 64, grid.horizontal * 64) + (x_phase + phase_count - 1) / phase_count,
            -floor_divide(-bottom, grid.vertical * 64) + (y_phase + vertical_phase_count - 1) / vertical_phase_count);
    if (grid.grayscale && darkening > 0 && (grid.downsampled ? !(x_phase & 1) : ((x_phase + 1) & 3) < 2))
        ++params->bbox->right;
    return STATUS_SUCCESS;
}

static FT_Pos get_grid_fitted_bold_top_growth(FT_Glyph glyph, FT_Pos top, unsigned int ppem)
{
    FT_Outline *outline;
    unsigned int steps;
    FT_Pos growth;

    if (glyph->format != FT_GLYPH_FORMAT_OUTLINE || ppem <= 50)
        return 0;

    outline = &((FT_OutlineGlyph)glyph)->outline;
    if (!outline->n_points)
        return 0;

    steps = (ppem - 1) / 50;
    growth = steps & ~1;
    if ((steps & 1) && !pFT_Outline_EmboldenXY(outline, 0, 64))
    {
        FT_BBox bold;

        pFT_Glyph_Get_CBox(glyph, FT_GLYPH_BBOX_SUBPIXELS, &bold);
        growth += (bold.yMax - top + 63) >> 6;
    }
    return growth;
}

static NTSTATUS get_glyph_bbox(void *args)
{
    struct get_glyph_bbox_params *params = args;
    struct dwrite_sample_grid grid = dwrite_get_sample_grid(params->rounding);
    FT_Face face = FaceFromObject(params->object);
    FT_Glyph glyph = NULL;
    FT_BBox bbox = { 0 };
    BOOL needs_transform, fit_bold_top, prescaled, cff_cleartype;
    FT_Pos bold_top_growth = 0;
    FT_Int32 load_flags;
    int darkening;
    FT_Matrix m;

    SetRectEmpty(params->bbox);

    if (!face)
        return STATUS_UNSUCCESSFUL;

    needs_transform = FT_IS_SCALABLE(face) && get_glyph_transform(params->simulations, &params->m, &m);
    cff_cleartype = use_cff_cleartype(params->rounding, params->glyph_image_formats, params->gridfit,
            needs_transform ? &params->m : NULL, params->simulations);
    darkening = get_cff_sample_darkening(face, params->glyph, params->rounding, params->gridfit,
            needs_transform && !cff_cleartype, cff_cleartype && needs_transform ? params->emsize * params->m.m11 : params->emsize);
    prescaled = (darkening >= 0 || cff_cleartype) && freetype_set_face_size(face, params->emsize * grid.horizontal);
    if (!prescaled && !freetype_set_face_size(face, params->emsize))
        return STATUS_UNSUCCESSFUL;
    fit_bold_top = (params->rounding == DWRITE_GLYPH_BBOX_PIXEL || params->rounding == DWRITE_GLYPH_BBOX_SIXTH_PIXEL) &&
            params->simulations == DWRITE_FONT_SIMULATIONS_BOLD;
    load_flags = get_glyph_load_flags(params->gridfit, needs_transform, grid);
    if (params->rounding)
        load_flags |= FT_LOAD_NO_BITMAP;
#ifdef __LIBERNT__
    if (use_cff_cleartype_area(grid, cff_cleartype, params->emsize * (needs_transform ? params->m.m11 : 1.0f)))
        load_flags |= FT_LOAD_CFF_FRACTIONAL;
#endif

    if (pFT_Load_Glyph(face, params->glyph, load_flags))
    {
        WARN("Failed to load glyph %u.\n", params->glyph);
        return STATUS_UNSUCCESSFUL;
    }

    if (pFT_Get_Glyph(face->glyph, &glyph))
        return STATUS_UNSUCCESSFUL;
    if (needs_transform)
    {
        if ((params->simulations & DWRITE_FONT_SIMULATIONS_BOLD) && !fit_bold_top)
            embolden_glyph(glyph, params->emsize);

        /* Includes oblique and user transform. */
        pFT_Glyph_Transform(glyph, &m, NULL);
    }

    if (grid.horizontal)
    {
        NTSTATUS status = get_sampled_glyph_bbox(glyph, params, grid, needs_transform, darkening, cff_cleartype, prescaled);

        pFT_Done_Glyph(glyph);
        return status;
    }

    translate_glyph(glyph, params->offset_x, params->offset_y);
    pFT_Glyph_Get_CBox(glyph, params->rounding ? FT_GLYPH_BBOX_SUBPIXELS : FT_GLYPH_BBOX_PIXELS, &bbox);
    if (fit_bold_top)
        bold_top_growth = get_grid_fitted_bold_top_growth(glyph, bbox.yMax, face->size->metrics.y_ppem);
    pFT_Done_Glyph(glyph);
    if (params->rounding)
    {
        int scale = params->rounding == DWRITE_GLYPH_BBOX_SIXTH_PIXEL ? 6 : 1;

        bbox.xMin = ((LONGLONG)bbox.xMin * scale + 32) >> 6;
        bbox.yMin = ((LONGLONG)bbox.yMin * scale + 31) >> 6;
        bbox.xMax = ((LONGLONG)bbox.xMax * scale + 32) >> 6;
        bbox.yMax = (((LONGLONG)bbox.yMax * scale + 32) >> 6) + bold_top_growth * scale;
    }

    /* flip Y axis */
    SetRect(params->bbox, bbox.xMin, -bbox.yMax, bbox.xMax, -bbox.yMin);

    return STATUS_SUCCESS;
}

static NTSTATUS freetype_get_aliased_glyph_bitmap(struct get_glyph_bitmap_params *params, FT_Glyph glyph)
{
    const RECT *bbox = &params->bbox;
    int width = bbox->right - bbox->left;
    int height = bbox->bottom - bbox->top;

    *params->is_1bpp = 1;

    if (glyph->format == FT_GLYPH_FORMAT_OUTLINE) {
        FT_OutlineGlyph outline = (FT_OutlineGlyph)glyph;
        const FT_Outline *src = &outline->outline;
        FT_Bitmap ft_bitmap;
        FT_Outline copy;

        ft_bitmap.width = width;
        ft_bitmap.rows = height;
        ft_bitmap.pitch = params->pitch;
        ft_bitmap.pixel_mode = FT_PIXEL_MODE_MONO;
        ft_bitmap.buffer = params->bitmap;

        /* Note: FreeType will only set 'black' bits for us. */
        if (pFT_Outline_New(library, src->n_points, src->n_contours, &copy) == 0) {
            pFT_Outline_Copy(src, &copy);
            pFT_Outline_Translate(&copy, -bbox->left << 6, bbox->bottom << 6);
            pFT_Outline_Get_Bitmap(library, &copy, &ft_bitmap);
            pFT_Outline_Done(library, &copy);
        }
    }
    else if (glyph->format == FT_GLYPH_FORMAT_BITMAP) {
        FT_Bitmap *ft_bitmap = &((FT_BitmapGlyph)glyph)->bitmap;
        BYTE *src = ft_bitmap->buffer, *dst = params->bitmap;
        int w = min(params->pitch, (ft_bitmap->width + 7) >> 3);
        int h = min(height, ft_bitmap->rows);

        while (h--) {
            memcpy(dst, src, w);
            src += ft_bitmap->pitch;
            dst += params->pitch;
        }
    }
    else
        FIXME("format %x not handled\n", glyph->format);

    return STATUS_SUCCESS;
}

static NTSTATUS freetype_get_aa_glyph_bitmap(struct get_glyph_bitmap_params *params, FT_Glyph glyph)
{
    const RECT *bbox = &params->bbox;
    int width = bbox->right - bbox->left;
    int height = bbox->bottom - bbox->top;

    *params->is_1bpp = 0;

    if (glyph->format == FT_GLYPH_FORMAT_OUTLINE) {
        FT_OutlineGlyph outline = (FT_OutlineGlyph)glyph;
        const FT_Outline *src = &outline->outline;
        FT_Bitmap ft_bitmap;
        FT_Outline copy;

        ft_bitmap.width = width;
        ft_bitmap.rows = height;
        ft_bitmap.pitch = params->pitch;
        ft_bitmap.pixel_mode = FT_PIXEL_MODE_GRAY;
        ft_bitmap.buffer = params->bitmap;

        /* Note: FreeType will only set 'black' bits for us. */
        if (pFT_Outline_New(library, src->n_points, src->n_contours, &copy) == 0) {
            pFT_Outline_Copy(src, &copy);
            pFT_Outline_Translate(&copy, -bbox->left << 6, bbox->bottom << 6);
            pFT_Outline_Get_Bitmap(library, &copy, &ft_bitmap);
            pFT_Outline_Done(library, &copy);
        }
    }
    else if (glyph->format == FT_GLYPH_FORMAT_BITMAP) {
        FT_Bitmap *ft_bitmap = &((FT_BitmapGlyph)glyph)->bitmap;
        BYTE *src = ft_bitmap->buffer, *dst = params->bitmap;
        int w = min(params->pitch, (ft_bitmap->width + 7) >> 3);
        int h = min(height, ft_bitmap->rows);

        while (h--) {
            memcpy(dst, src, w);
            src += ft_bitmap->pitch;
            dst += params->pitch;
        }

        *params->is_1bpp = 1;
    }
    else
    {
        FIXME("format %x not handled\n", glyph->format);
        return STATUS_NOT_IMPLEMENTED;
    }

    return STATUS_SUCCESS;
}

static void set_truetype_dropout_mode(FT_Face face, const struct get_glyph_bitmap_params *params,
        struct dwrite_sample_grid grid, FT_Outline *outline)
{
    static const int modes = FT_OUTLINE_IGNORE_DROPOUTS | FT_OUTLINE_SMART_DROPOUTS | FT_OUTLINE_INCLUDE_STUBS;
    int flags = outline->flags;

    /* Only a hinted load runs the font program that selects the dropout mode. */
    if (!params->gridfit)
        flags = pFT_Load_Glyph(face, params->glyph, get_glyph_load_flags(TRUE, TRUE, grid)) ||
                face->glyph->format != FT_GLYPH_FORMAT_OUTLINE ? FT_OUTLINE_IGNORE_DROPOUTS : face->glyph->outline.flags;
    if (flags & FT_OUTLINE_IGNORE_DROPOUTS)
        flags = FT_OUTLINE_INCLUDE_STUBS;
    outline->flags = (outline->flags & ~(modes | FT_OUTLINE_SINGLE_PASS)) | (flags & modes) | FT_OUTLINE_HIGH_PRECISION;
}

static void set_subsample_dropout_mode(FT_Outline *outline)
{
    unsigned int contour, first = 0;
    unsigned char scan_mode = 2;

    outline->flags |= FT_OUTLINE_IGNORE_DROPOUTS;
    for (contour = 0; contour < outline->n_contours; ++contour)
    {
        unsigned int last = outline->contours[contour], i;
        FT_Vector minimum = outline->points[first], maximum = minimum;
        unsigned char tag = outline->tags[first], mode;

        for (i = first + 1; i <= last; ++i)
        {
            const FT_Vector *point = &outline->points[i];
            minimum.x = min(minimum.x, point->x);
            maximum.x = max(maximum.x, point->x);
            minimum.y = min(minimum.y, point->y);
            maximum.y = max(maximum.y, point->y);
        }
        if (tag & FT_CURVE_TAG_HAS_SCANMODE)
            scan_mode = tag >> 5;
        /* Keep small contours that can fall between samples on either axis. */
        if (maximum.x - (LONGLONG)minimum.x < 64 && maximum.y - (LONGLONG)minimum.y < 64)
        {
            outline->flags &= ~FT_OUTLINE_SINGLE_PASS;
            mode = 4; /* Smart dropouts, including stubs. */
        }
        else
            mode = scan_mode;
        outline->tags[first] = (tag & 0x1f) | FT_CURVE_TAG_HAS_SCANMODE | (mode << 5);
        first = last + 1;
    }
}

static void downsample_glyph(const FT_Bitmap *bitmap, unsigned int phase)
{
    unsigned int x, y, column, row;

    for (y = 0; y < bitmap->rows; y += 4)
    {
        BYTE *samples = bitmap->buffer + (size_t)y * bitmap->pitch;

        for (x = 0; x < bitmap->width; x += 4)
        {
            BYTE quadrants[4];

            /* Store independent quarter-pixel coverage in the first row for run blending. */
            for (row = 0; row < 2; ++row)
            {
                const BYTE *upper = samples + (size_t)row * 2 * bitmap->pitch + x;
                const BYTE *lower = upper + bitmap->pitch;

                for (column = 0; column < 2; ++column)
                {
                    unsigned int i = column * 2;
                    unsigned int minimum = 2 + !((row + column + phase) & 1);
                    unsigned int sum = upper[i] + upper[i + 1] + lower[i] + lower[i + 1];

                    quadrants[row * 2 + column] = sum >= minimum * 255 ? 255 : 0;
                }
            }
            memcpy(samples + x, quadrants, sizeof(quadrants));
        }
    }
}

static void darken_sample_row(BYTE *row, unsigned int width, unsigned int columns)
{
    unsigned int x, remaining = 0;

    for (x = 0; x < width; ++x)
    {
        if (row[x])
            remaining = columns;
        else if (remaining)
        {
            row[x] = 255;
            --remaining;
        }
    }
}

static NTSTATUS freetype_get_sampled_glyph_bitmap(FT_Face face, struct get_glyph_bitmap_params *params, FT_Glyph glyph,
        BOOL transformed, int darkening, BOOL cff_cleartype, BOOL prescaled)
{
    const RECT *bbox = &params->bbox;
    struct dwrite_sample_grid grid = dwrite_get_sample_grid(params->sampling);
    BOOL truetype = use_truetype_samples(grid, params->glyph_image_formats);
    BOOL monochrome = grid.grayscale || cff_cleartype || truetype;
    BOOL area_coverage = use_cff_cleartype_area(grid, cff_cleartype,
            params->emsize * (transformed ? params->m.m11 : 1.0f));
    LONGLONG dx = ((LONGLONG)grid.padding - (LONGLONG)bbox->left * grid.horizontal) * 64 +
            (cff_cleartype && !area_coverage && grid.vertical == CLEARTYPE_NATURAL_VERTICAL_SAMPLES);
    LONGLONG dy = (LONGLONG)bbox->bottom * grid.vertical * 64 * get_sampled_glyph_vertical_scale(area_coverage) +
            (cff_cleartype && !area_coverage);
    FT_Outline *outline;
    FT_Bitmap bitmap = {0};
    unsigned int y, phase = 0, y_origin = 0;

    if (darkening > 0)
    {
        unsigned int samples = grid.downsampled ? 2 : grid.vertical;

        y_origin = (unsigned int)(params->offset_y * samples + 0.5f) * (grid.vertical / samples);
    }

    if (dx < LONG_MIN || dx > LONG_MAX || dy < LONG_MIN || dy > LONG_MAX)
        return STATUS_UNSUCCESSFUL;
    if (!prepare_sampled_glyph(glyph, params->offset_x, params->offset_y, grid,
            params->sampling == DWRITE_GLYPH_BBOX_GRAYSCALE_DOWNSAMPLED_RUN,
            use_cff_downsampled_origin(params->sampling, params->glyph_image_formats, transformed),
            cff_cleartype, area_coverage, prescaled, truetype, &phase))
        return STATUS_UNSUCCESSFUL;

    bitmap.width = bitmap.pitch = params->pitch;
    bitmap.rows = (bbox->bottom - bbox->top) * grid.vertical;
    bitmap.pixel_mode = monochrome && !area_coverage ? FT_PIXEL_MODE_MONO : FT_PIXEL_MODE_GRAY;
    bitmap.num_grays = monochrome && !area_coverage ? 2 : 256;
    bitmap.buffer = params->bitmap;
    outline = &((FT_OutlineGlyph)glyph)->outline;
    if (monochrome)
    {
        if (truetype)
            set_truetype_dropout_mode(face, params, grid, outline);
        else if (cff_cleartype || grid.downsampled || params->gridfit || transformed)
            outline->flags |= FT_OUTLINE_IGNORE_DROPOUTS;
        else
            set_subsample_dropout_mode(outline);
    }
#ifdef __LIBERNT__
    if (area_coverage)
        outline->flags |= FT_OUTLINE_LIBERNT_BINARY_COVERAGE;
#endif
    pFT_Outline_Translate(outline, dx, dy);
    if (pFT_Outline_Get_Bitmap(library, outline, &bitmap))
        return STATUS_UNSUCCESSFUL;
    if (monochrome)
    {
        for (y = 0; y < bitmap.rows; ++y)
        {
            BYTE *row = params->bitmap + (size_t)y * params->pitch;
            unsigned int x = bitmap.width;

            if (area_coverage)
            {
                while (x--)
                    row[x] = row[x] ? 255 : 0;
            }
            else
            {
                while (x--)
                    row[x] = row[x / 8] & (0x80 >> (x % 8)) ? 255 : 0;
            }
            if (darkening > 0)
            {
                unsigned int row_phase = (y + grid.vertical - y_origin % grid.vertical) % grid.vertical;
                unsigned int columns = darkening / grid.vertical + (row_phase < darkening % grid.vertical);

                if (columns)
                    darken_sample_row(row, bitmap.width, columns);
            }
        }
    }
    if (grid.downsampled)
        downsample_glyph(&bitmap, phase);
    return STATUS_SUCCESS;
}

static NTSTATUS get_glyph_bitmap(void *args)
{
    struct get_glyph_bitmap_params *params = args;
    struct dwrite_sample_grid grid = dwrite_get_sample_grid(params->sampling);
    FT_Face face = FaceFromObject(params->object);
    BOOL needs_transform, prescaled, cff_cleartype;
    NTSTATUS status = STATUS_UNSUCCESSFUL;
    FT_Int32 load_flags;
    FT_Glyph glyph;
    FT_Matrix m;
    int darkening;

    *params->is_1bpp = 0;

    if (!face)
        return STATUS_UNSUCCESSFUL;

    needs_transform = FT_IS_SCALABLE(face) && get_glyph_transform(params->simulations, &params->m, &m);
    cff_cleartype = use_cff_cleartype(params->sampling, params->glyph_image_formats, params->gridfit,
            needs_transform ? &params->m : NULL, params->simulations);
    darkening = get_cff_sample_darkening(face, params->glyph, params->sampling, params->gridfit,
            needs_transform && !cff_cleartype, cff_cleartype && needs_transform ? params->emsize * params->m.m11 : params->emsize);
    prescaled = (darkening >= 0 || cff_cleartype) && freetype_set_face_size(face, params->emsize * grid.horizontal);
    if (!prescaled && !freetype_set_face_size(face, params->emsize))
        return STATUS_UNSUCCESSFUL;

    load_flags = get_glyph_load_flags(params->gridfit, needs_transform, grid);
    if (params->sampling)
        load_flags |= FT_LOAD_NO_BITMAP;
#ifdef __LIBERNT__
    if (use_cff_cleartype_area(grid, cff_cleartype, params->emsize * (needs_transform ? params->m.m11 : 1.0f)))
        load_flags |= FT_LOAD_CFF_FRACTIONAL;
#endif

    if (!pFT_Load_Glyph(face, params->glyph, load_flags) && !pFT_Get_Glyph(face->glyph, &glyph))
    {
        if (needs_transform)
        {
            if (params->simulations & DWRITE_FONT_SIMULATIONS_BOLD)
                embolden_glyph(glyph, params->emsize);

            /* Includes oblique and user transform. */
            pFT_Glyph_Transform(glyph, &m, NULL);
        }

        if (params->sampling)
            status = freetype_get_sampled_glyph_bitmap(face, params, glyph, needs_transform, darkening, cff_cleartype, prescaled);
        else
        {
            translate_glyph(glyph, params->offset_x, params->offset_y);

            if (params->mode == DWRITE_RENDERING_MODE1_ALIASED)
                status = freetype_get_aliased_glyph_bitmap(params, glyph);
            else
                status = freetype_get_aa_glyph_bitmap(params, glyph);
        }
        pFT_Done_Glyph(glyph);
    }

    return status;
}

static NTSTATUS get_glyph_advance(void *args)
{
    struct get_glyph_advance_params *params = args;
    FT_Face face = FaceFromObject(params->object);

    *params->advance = 0;
    *params->has_contours = FALSE;

    if (!freetype_set_face_size(face, params->emsize))
        return STATUS_UNSUCCESSFUL;

    if (params->mode == DWRITE_GLYPH_ADVANCE_HINT_DELTA)
    {
#ifdef __LIBERNT__
        FT_Int32 flags = FT_LOAD_NO_AUTOHINT | FT_LOAD_TARGET_MONO | FT_LOAD_NO_BITMAP | FT_LOAD_NO_SVG |
                FT_LOAD_COMPUTE_METRICS | FT_LOAD_TT_HINT_ADVANCE_DELTA;

        if (!pFT_Load_Glyph(face, params->glyph, flags))
            *params->advance = face->glyph->advance.x;
#endif
        return STATUS_SUCCESS;
    }

    if (!pFT_Load_Glyph(face, params->glyph, params->mode == DWRITE_MEASURING_MODE_NATURAL ? FT_LOAD_NO_HINTING : FT_LOAD_NO_AUTOHINT))
    {
        FT_Fixed advance;

        if (params->use_hvar && !pFT_Get_Advance(face, params->glyph,
                FT_LOAD_NO_SCALE | FT_ADVANCE_FLAG_FAST_ONLY, &advance))
            *params->advance = advance;
        else
            *params->advance = face->glyph->advance.x >> 6;
        *params->has_contours = freetype_glyph_has_contours(face);
    }

    return STATUS_SUCCESS;
}

#else /* SONAME_LIBFREETYPE || __LIBERNT__ */

static NTSTATUS process_attach(void *args)
{
    return STATUS_NOT_IMPLEMENTED;
}

static NTSTATUS process_detach(void *args)
{
    return STATUS_NOT_IMPLEMENTED;
}

static NTSTATUS create_font_object(void *args)
{
    return STATUS_NOT_IMPLEMENTED;
}

static NTSTATUS release_font_object(void *args)
{
    return STATUS_NOT_IMPLEMENTED;
}

static NTSTATUS get_glyph_outline(void *args)
{
    return STATUS_NOT_IMPLEMENTED;
}

static NTSTATUS get_glyph_count(void *args)
{
    return STATUS_NOT_IMPLEMENTED;
}

static NTSTATUS get_glyph_advance(void *args)
{
    struct get_glyph_advance_params *params = args;

    *params->has_contours = 0;
    *params->advance = 0;

    return STATUS_NOT_IMPLEMENTED;
}

static NTSTATUS get_glyph_bbox(void *args)
{
    struct get_glyph_bbox_params *params = args;
    SetRectEmpty(params->bbox);
    return STATUS_NOT_IMPLEMENTED;
}

static NTSTATUS get_glyph_bitmap(void *args)
{
    return STATUS_NOT_IMPLEMENTED;
}

static NTSTATUS get_design_glyph_metrics(void *args)
{
    return STATUS_NOT_IMPLEMENTED;
}

#endif /* SONAME_LIBFREETYPE || __LIBERNT__ */

#ifdef __LIBERNT__
NTSTATUS dwrite_backend_call(enum font_backend_funcs func, void *params)
{
    static NTSTATUS (*const funcs[])(void *) =
    {
        process_attach,
        process_detach,
        create_font_object,
        release_font_object,
        get_glyph_outline,
        get_glyph_count,
        get_glyph_advance,
        get_glyph_bbox,
        get_glyph_bitmap,
        get_design_glyph_metrics,
    };

    if ((unsigned int)func >= ARRAY_SIZE(funcs))
        return STATUS_INVALID_PARAMETER;
    return funcs[func](params);
}
#else
const unixlib_entry_t __wine_unix_call_funcs[] =
{
    process_attach,
    process_detach,
    create_font_object,
    release_font_object,
    get_glyph_outline,
    get_glyph_count,
    get_glyph_advance,
    get_glyph_bbox,
    get_glyph_bitmap,
    get_design_glyph_metrics,
};

C_ASSERT( ARRAYSIZE(__wine_unix_call_funcs) == unix_funcs_count );

#ifdef _WIN64

typedef ULONG PTR32;

static NTSTATUS wow64_create_font_object(void *args)
{
    struct
    {
        PTR32 data;
        UINT64 size;
        ULONG index;
        PTR32 axis_values;
        ULONG axis_value_count;
        PTR32 object;
    } const *params32 = args;
    struct create_font_object_params params =
    {
        ULongToPtr(params32->data),
        params32->size,
        params32->index,
        ULongToPtr(params32->axis_values),
        params32->axis_value_count,
        ULongToPtr(params32->object),
    };

    return create_font_object(&params);
}

static NTSTATUS wow64_release_font_object(void *args)
{
    struct
    {
        UINT64 object;
    } const *params32 = args;
    struct release_font_object_params params =
    {
        params32->object
    };

    return release_font_object(&params);
}

struct dwrite_outline32
{
    struct
    {
        PTR32 values;
        ULONG count;
        ULONG size;
    } tags;

    struct
    {
        PTR32 values;
        ULONG count;
        ULONG size;
    } points;
};

static NTSTATUS wow64_get_glyph_outline(void *args)
{
    struct
    {
        UINT64 object;
        ULONG simulations;
        ULONG glyph;
        ULONG glyph_image_formats;
        float emsize;
        BOOL sideways;
        PTR32 outline;
    } const *params32 = args;
    struct dwrite_outline32 *outline32 = ULongToPtr(params32->outline);
    struct dwrite_outline outline =
    {
        .tags.values = ULongToPtr(outline32->tags.values),
        .tags.count = outline32->tags.count,
        .tags.size = outline32->tags.size,
        .points.values = ULongToPtr(outline32->points.values),
        .points.count = outline32->points.count,
        .points.size = outline32->points.size,
    };

    struct get_glyph_outline_params params =
    {
        params32->object,
        params32->simulations,
        params32->glyph,
        params32->glyph_image_formats,
        params32->emsize,
        params32->sideways,
        &outline,
    };
    NTSTATUS status;

    status = get_glyph_outline(&params);
    outline32->points.count = outline.points.count;
    outline32->tags.count = outline.tags.count;
    return status;
}

static NTSTATUS wow64_get_glyph_count(void *args)
{
    struct
    {
        UINT64 object;
        PTR32 count;
    } const *params32 = args;
    struct get_glyph_count_params params =
    {
        params32->object,
        ULongToPtr(params32->count),
    };

    return get_glyph_count(&params);
}

static NTSTATUS wow64_get_glyph_advance(void *args)
{
    struct
    {
        UINT64 object;
        ULONG glyph;
        ULONG mode;
        float emsize;
        BOOL use_hvar;
        PTR32 advance;
        PTR32 has_contours;
    } const *params32 = args;
    struct get_glyph_advance_params params =
    {
        params32->object,
        params32->glyph,
        params32->mode,
        params32->emsize,
        params32->use_hvar,
        ULongToPtr(params32->advance),
        ULongToPtr(params32->has_contours),
    };

    return get_glyph_advance(&params);
}

static NTSTATUS wow64_get_glyph_bbox(void *args)
{
    struct
    {
        UINT64 object;
        ULONG simulations;
        ULONG glyph;
        ULONG gridfit;
        ULONG rounding;
        float emsize;
        float offset_x;
        float offset_y;
        MATRIX_2X2 m;
        PTR32 bbox;
    } const *params32 = args;
    struct get_glyph_bbox_params params =
    {
        params32->object,
        params32->simulations,
        params32->glyph,
        params32->gridfit,
        params32->rounding,
        params32->emsize,
        params32->offset_x,
        params32->offset_y,
        params32->m,
        ULongToPtr(params32->bbox),
    };

    return get_glyph_bbox(&params);
}

static NTSTATUS wow64_get_glyph_bitmap(void *args)
{
    struct
    {
        UINT64 object;
        ULONG simulations;
        ULONG glyph;
        ULONG mode;
        ULONG gridfit;
        float emsize;
        float offset_x;
        float offset_y;
        MATRIX_2X2 m;
        RECT bbox;
        unsigned int sampling;
        int pitch;
        PTR32 bitmap;
        PTR32 is_1bpp;
    } const *params32 = args;
    struct get_glyph_bitmap_params params =
    {
        params32->object,
        params32->simulations,
        params32->glyph,
        params32->mode,
        params32->gridfit,
        params32->emsize,
        params32->offset_x,
        params32->offset_y,
        params32->m,
        params32->bbox,
        params32->sampling,
        params32->pitch,
        ULongToPtr(params32->bitmap),
        ULongToPtr(params32->is_1bpp),
    };

    return get_glyph_bitmap(&params);
}

static NTSTATUS wow64_get_design_glyph_metrics(void *args)
{
    struct
    {
        UINT64 object;
        ULONG simulations;
        ULONG glyph;
        ULONG upem;
        ULONG ascent;
        ULONG glyph_image_formats;
        PTR32 metrics;
    } const *params32 = args;
    struct get_design_glyph_metrics_params params =
    {
        params32->object,
        params32->simulations,
        params32->glyph,
        params32->upem,
        params32->ascent,
        params32->glyph_image_formats,
        ULongToPtr(params32->metrics),
    };

    return get_design_glyph_metrics(&params);
};

const unixlib_entry_t __wine_unix_call_wow64_funcs[] =
{
    process_attach,
    process_detach,
    wow64_create_font_object,
    wow64_release_font_object,
    wow64_get_glyph_outline,
    wow64_get_glyph_count,
    wow64_get_glyph_advance,
    wow64_get_glyph_bbox,
    wow64_get_glyph_bitmap,
    wow64_get_design_glyph_metrics,
};

C_ASSERT( ARRAYSIZE(__wine_unix_call_wow64_funcs) == unix_funcs_count );

#endif  /* _WIN64 */
#endif /* __LIBERNT__ */
