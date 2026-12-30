/*
 * PROJECT:     LiberNT DirectWrite
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     COLR paint tree reader (IDWritePaintReader)
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#define COBJMACROS

#include <assert.h>
#include <math.h>
#include "dwrite_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(dwrite);

#define MS_COLR_TAG DWRITE_MAKE_OPENTYPE_TAG('C','O','L','R')
#define MS_CPAL_TAG DWRITE_MAKE_OPENTYPE_TAG('C','P','A','L')

#define COLR_MAX_DEPTH 256
#define COLR_PI 3.14159265358979323846

enum paint_node_kind
{
    PAINT_NODE_PAINT,
    PAINT_NODE_V0_GLYPH,
    PAINT_NODE_V0_LAYER,
};

struct paint_node
{
    enum paint_node_kind kind;
    UINT32 offset;
    UINT32 count;
};

struct paint_frame
{
    struct paint_node node;
    UINT32 child;
};

struct colr_data
{
    const BYTE *data;
    UINT32 size;
    UINT16 version;
    UINT16 v0_base_count;
    UINT32 v0_base_offset;
    UINT32 v0_layer_offset;
    UINT16 v0_layer_count;
    UINT32 base_list;
    UINT32 layer_list;
    UINT32 clip_list;
};

struct paint_reader
{
    IDWritePaintReader IDWritePaintReader_iface;
    LONG refcount;

    IDWriteFontFace7 *fontface;
    struct dwrite_fonttable colr_table;
    struct dwrite_fonttable cpal_table;
    struct colr_data colr;
    DWRITE_PAINT_FEATURE_LEVEL level;
    double upem;

    UINT32 palette_count;
    UINT32 entry_count;
    DWRITE_COLOR_F *palette;
    DWRITE_COLOR_F text_color;

    struct paint_frame *stack;
    UINT32 depth;
    UINT32 capacity;
};

static inline struct paint_reader *impl_from_IDWritePaintReader(IDWritePaintReader *iface)
{
    return CONTAINING_RECORD(iface, struct paint_reader, IDWritePaintReader_iface);
}

static BOOL colr_read(const struct colr_data *colr, UINT32 offset, UINT32 size, const BYTE **ptr)
{
    if (offset > colr->size || size > colr->size - offset)
        return FALSE;
    *ptr = colr->data + offset;
    return TRUE;
}

static BOOL colr_u8(const struct colr_data *colr, UINT32 offset, UINT32 *value)
{
    const BYTE *p;

    if (!colr_read(colr, offset, 1, &p))
        return FALSE;
    *value = p[0];
    return TRUE;
}

static BOOL colr_u16(const struct colr_data *colr, UINT32 offset, UINT32 *value)
{
    const BYTE *p;

    if (!colr_read(colr, offset, 2, &p))
        return FALSE;
    *value = (p[0] << 8) | p[1];
    return TRUE;
}

static BOOL colr_s16(const struct colr_data *colr, UINT32 offset, double *value)
{
    UINT32 v;

    if (!colr_u16(colr, offset, &v))
        return FALSE;
    *value = (INT16)v;
    return TRUE;
}

static BOOL colr_f2dot14(const struct colr_data *colr, UINT32 offset, double *value)
{
    UINT32 v;

    if (!colr_u16(colr, offset, &v))
        return FALSE;
    *value = (INT16)v / 16384.0;
    return TRUE;
}

static BOOL colr_u24(const struct colr_data *colr, UINT32 offset, UINT32 *value)
{
    const BYTE *p;

    if (!colr_read(colr, offset, 3, &p))
        return FALSE;
    *value = (p[0] << 16) | (p[1] << 8) | p[2];
    return TRUE;
}

static BOOL colr_u32(const struct colr_data *colr, UINT32 offset, UINT32 *value)
{
    const BYTE *p;

    if (!colr_read(colr, offset, 4, &p))
        return FALSE;
    *value = ((UINT32)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3];
    return TRUE;
}

static BOOL colr_fixed(const struct colr_data *colr, UINT32 offset, double *value)
{
    UINT32 v;

    if (!colr_u32(colr, offset, &v))
        return FALSE;
    *value = (INT32)v / 65536.0;
    return TRUE;
}

static BOOL colr_offset(UINT32 base, UINT32 relative, UINT32 *absolute)
{
    if (!relative || relative > ~base)
        return FALSE;
    *absolute = base + relative;
    return TRUE;
}

static BOOL colr_init(struct colr_data *colr, const BYTE *data, UINT32 size)
{
    UINT32 v;

    memset(colr, 0, sizeof(*colr));
    colr->data = data;
    colr->size = size;
    if (!data || !colr_u16(colr, 0, &v))
        return FALSE;
    colr->version = v;
    if (!colr_u16(colr, 2, &v))
        return FALSE;
    colr->v0_base_count = v;
    if (!colr_u32(colr, 4, &colr->v0_base_offset) || !colr_u32(colr, 8, &colr->v0_layer_offset) ||
        !colr_u16(colr, 12, &v))
        return FALSE;
    colr->v0_layer_count = v;
    if (colr->version >= 1)
    {
        if (!colr_u32(colr, 14, &colr->base_list) || !colr_u32(colr, 18, &colr->layer_list) ||
            !colr_u32(colr, 22, &colr->clip_list))
            return FALSE;
    }
    return TRUE;
}

static BOOL colr_find_v1_glyph(const struct colr_data *colr, UINT32 glyph, UINT32 *paint)
{
    UINT32 count, low = 0, high, mid, id, offset;

    if (!colr->base_list || !colr_u32(colr, colr->base_list, &count))
        return FALSE;
    high = count;
    while (low < high)
    {
        mid = low + (high - low) / 2;
        if (!colr_u16(colr, colr->base_list + 4 + mid * 6, &id))
            return FALSE;
        if (id == glyph)
        {
            if (!colr_u32(colr, colr->base_list + 4 + mid * 6 + 2, &offset))
                return FALSE;
            return colr_offset(colr->base_list, offset, paint);
        }
        if (id < glyph)
            low = mid + 1;
        else
            high = mid;
    }
    return FALSE;
}

static BOOL colr_find_v0_glyph(const struct colr_data *colr, UINT32 glyph, UINT32 *first, UINT32 *count)
{
    UINT32 low = 0, high = colr->v0_base_count, mid, id, base = colr->v0_base_offset;

    while (low < high)
    {
        mid = low + (high - low) / 2;
        if (!colr_u16(colr, base + mid * 6, &id))
            return FALSE;
        if (id == glyph)
            return colr_u16(colr, base + mid * 6 + 2, first) && colr_u16(colr, base + mid * 6 + 4, count) &&
                   *first + *count <= colr->v0_layer_count;
        if (id < glyph)
            low = mid + 1;
        else
            high = mid;
    }
    return FALSE;
}

static void colr_get_clip(const struct colr_data *colr, double upem, UINT32 glyph, D2D_RECT_F *rect)
{
    UINT32 count, i, start, end, offset, box, format;
    double xmin, ymin, xmax, ymax;

    memset(rect, 0, sizeof(*rect));
    if (!colr->clip_list || !colr_u32(colr, colr->clip_list + 1, &count))
        return;
    for (i = 0; i < count; i++)
    {
        if (!colr_u16(colr, colr->clip_list + 5 + i * 7, &start) || !colr_u16(colr, colr->clip_list + 7 + i * 7, &end))
            return;
        if (glyph < start || glyph > end)
            continue;
        if (!colr_u24(colr, colr->clip_list + 9 + i * 7, &offset) || !colr_offset(colr->clip_list, offset, &box) ||
            !colr_u8(colr, box, &format) || (format != 1 && format != 2) || !colr_s16(colr, box + 1, &xmin) ||
            !colr_s16(colr, box + 3, &ymin) || !colr_s16(colr, box + 5, &xmax) || !colr_s16(colr, box + 7, &ymax))
            return;
        rect->left = xmin / upem;
        rect->top = -ymax / upem;
        rect->right = xmax / upem;
        rect->bottom = -ymin / upem;
        return;
    }
}

static BOOL colr_paint_format(const struct colr_data *colr, UINT32 offset, UINT32 *format)
{
    return colr_u8(colr, offset, format) && *format >= 1 && *format <= 32;
}

static BOOL colr_is_solid(UINT32 format)
{
    return format == 2 || format == 3;
}

static BOOL colr_is_gradient(UINT32 format)
{
    return format >= 4 && format <= 9;
}

static BOOL colr_child_paint(const struct colr_data *colr, UINT32 offset, UINT32 at, UINT32 *child)
{
    UINT32 relative;

    return colr_u24(colr, offset + at, &relative) && colr_offset(offset, relative, child);
}

static BOOL colr_child_count(const struct colr_data *colr, const struct paint_node *node, UINT32 *count)
{
    UINT32 format, child, child_format;

    if (node->kind == PAINT_NODE_V0_GLYPH)
    {
        *count = node->count;
        return TRUE;
    }
    *count = 0;
    if (node->kind == PAINT_NODE_V0_LAYER)
        return TRUE;
    if (!colr_paint_format(colr, node->offset, &format))
        return FALSE;
    if (format == 1)
        return colr_u8(colr, node->offset + 1, count);
    if (format == 10)
    {
        if (!colr_child_paint(colr, node->offset, 1, &child) || !colr_paint_format(colr, child, &child_format))
            return FALSE;
        *count = colr_is_solid(child_format) ? 0 : 1;
        return TRUE;
    }
    if (format >= 11 && format <= 31)
        *count = 1;
    else if (format == 32)
        *count = 2;
    return TRUE;
}

static BOOL colr_get_child(const struct colr_data *colr, const struct paint_node *node, UINT32 index,
                           struct paint_node *child)
{
    UINT32 format, first, relative, glyph;

    child->count = 0;
    if (node->kind == PAINT_NODE_V0_GLYPH)
    {
        child->kind = PAINT_NODE_V0_LAYER;
        child->offset = node->offset + index;
        return TRUE;
    }
    child->kind = PAINT_NODE_PAINT;
    if (node->kind != PAINT_NODE_PAINT || !colr_paint_format(colr, node->offset, &format))
        return FALSE;
    switch (format)
    {
    case 1:
        if (!colr->layer_list || !colr_u32(colr, colr->layer_list, &glyph) || !colr_u32(colr, node->offset + 2, &first) ||
            first >= glyph || index >= glyph - first ||
            !colr_u32(colr, colr->layer_list + 4 + (first + index) * 4, &relative))
            return FALSE;
        return colr_offset(colr->layer_list, relative, &child->offset);
    case 11:
        return colr_u16(colr, node->offset + 1, &glyph) && colr_find_v1_glyph(colr, glyph, &child->offset);
    case 32:
        return colr_child_paint(colr, node->offset, index ? 5 : 1, &child->offset);
    default:
        return colr_child_paint(colr, node->offset, 1, &child->offset);
    }
}

static BOOL colr_color_line(const struct colr_data *colr, UINT32 paint, UINT32 *line, UINT32 *extend, UINT32 *count,
                            UINT32 *stride)
{
    const BYTE *stops;
    UINT32 format;

    if (!colr_paint_format(colr, paint, &format) || !colr_is_gradient(format) ||
        !colr_child_paint(colr, paint, 1, line) || !colr_u8(colr, *line, extend) || !colr_u16(colr, *line + 1, count))
        return FALSE;
    *stride = (format & 1) ? 10 : 6;
    return colr_read(colr, *line + 3, *count * *stride, &stops);
}

static void reader_color(const struct paint_reader *reader, UINT32 index, double alpha, DWRITE_PAINT_COLOR *color)
{
    if (index == 0xffff)
    {
        color->value = reader->text_color;
        color->colorAttributes = DWRITE_PAINT_ATTRIBUTES_USES_TEXT_COLOR;
    }
    else
    {
        if (index < reader->entry_count)
            color->value = reader->palette[index];
        else
            memset(&color->value, 0, sizeof(color->value));
        color->colorAttributes = DWRITE_PAINT_ATTRIBUTES_USES_PALETTE;
    }
    color->value.a = (float)(color->value.a * (float)alpha);
    color->paletteEntryIndex = index;
    color->alphaMultiplier = alpha;
}

static BOOL colr_read_solid(const struct colr_data *colr, UINT32 offset, UINT32 *index, double *alpha)
{
    return colr_u16(colr, offset + 1, index) && colr_f2dot14(colr, offset + 3, alpha);
}

static void matrix_set(DWRITE_MATRIX *m, double xx, double yx, double xy, double yy, double dx, double dy, double upem)
{
    m->m11 = xx;
    m->m12 = -yx;
    m->m21 = -xy;
    m->m22 = yy;
    m->dx = dx / upem;
    m->dy = -dy / upem;
}

static BOOL colr_transform(const struct colr_data *colr, UINT32 offset, UINT32 format, double upem, DWRITE_MATRIX *m)
{
    double xx = 1.0, yx = 0.0, xy = 0.0, yy = 1.0, dx = 0.0, dy = 0.0, sx, sy, cx = 0.0, cy = 0.0, a, c, s;
    UINT32 affine;
    BOOL centered = FALSE;

    switch (format)
    {
    case 12:
    case 13:
        if (!colr_child_paint(colr, offset, 4, &affine) || !colr_fixed(colr, affine, &xx) ||
            !colr_fixed(colr, affine + 4, &yx) || !colr_fixed(colr, affine + 8, &xy) ||
            !colr_fixed(colr, affine + 12, &yy) || !colr_fixed(colr, affine + 16, &dx) ||
            !colr_fixed(colr, affine + 20, &dy))
            return FALSE;
        break;
    case 14:
    case 15:
        if (!colr_s16(colr, offset + 4, &dx) || !colr_s16(colr, offset + 6, &dy))
            return FALSE;
        break;
    case 16:
    case 17:
    case 18:
    case 19:
        if (!colr_f2dot14(colr, offset + 4, &sx) || !colr_f2dot14(colr, offset + 6, &sy))
            return FALSE;
        if (format >= 18 && (!colr_s16(colr, offset + 8, &cx) || !colr_s16(colr, offset + 10, &cy)))
            return FALSE;
        xx = sx;
        yy = sy;
        dx = cx - sx * cx;
        dy = cy - sy * cy;
        break;
    case 20:
    case 21:
    case 22:
    case 23:
        if (!colr_f2dot14(colr, offset + 4, &sx))
            return FALSE;
        if (format >= 22 && (!colr_s16(colr, offset + 6, &cx) || !colr_s16(colr, offset + 8, &cy)))
            return FALSE;
        xx = yy = sx;
        dx = cx - sx * cx;
        dy = cy - sx * cy;
        break;
    case 24:
    case 25:
    case 26:
    case 27:
        if (!colr_f2dot14(colr, offset + 4, &a))
            return FALSE;
        if (format >= 26 && (!colr_s16(colr, offset + 6, &cx) || !colr_s16(colr, offset + 8, &cy)))
            return FALSE;
        a = a * COLR_PI;
        c = cos(a);
        s = sin(a);
        xx = c;
        yx = s;
        xy = -s;
        yy = c;
        centered = TRUE;
        break;
    case 28:
    case 29:
    case 30:
    case 31:
        if (!colr_f2dot14(colr, offset + 4, &sx) || !colr_f2dot14(colr, offset + 6, &sy))
            return FALSE;
        if (format >= 30 && (!colr_s16(colr, offset + 8, &cx) || !colr_s16(colr, offset + 10, &cy)))
            return FALSE;
        xy = -tan(sx * COLR_PI);
        yx = tan(sy * COLR_PI);
        centered = TRUE;
        break;
    default:
        return FALSE;
    }
    if (centered)
    {
        dx = cx - (xx * cx + xy * cy);
        dy = cy - (yx * cx + yy * cy);
    }
    matrix_set(m, xx, yx, xy, yy, dx, dy, upem);
    return TRUE;
}

static BOOL reader_fill(const struct paint_reader *reader, const struct paint_node *node, DWRITE_PAINT_ELEMENT *element)
{
    const struct colr_data *colr = &reader->colr;
    UINT32 format, index, glyph, child, child_format, line, extend, stops, stride, mode;
    double alpha, v[6];

    memset(element, 0, sizeof(*element));
    if (node->kind == PAINT_NODE_V0_GLYPH)
    {
        element->paintType = DWRITE_PAINT_TYPE_LAYERS;
        element->paint.layers.childCount = node->count;
        return TRUE;
    }
    if (node->kind == PAINT_NODE_V0_LAYER)
    {
        if (!colr_u16(colr, colr->v0_layer_offset + node->offset * 4, &glyph) ||
            !colr_u16(colr, colr->v0_layer_offset + node->offset * 4 + 2, &index))
            return FALSE;
        element->paintType = DWRITE_PAINT_TYPE_SOLID_GLYPH;
        element->paint.solidGlyph.glyphIndex = glyph;
        reader_color(reader, index, 1.0, &element->paint.solidGlyph.color);
        return TRUE;
    }
    if (!colr_paint_format(colr, node->offset, &format))
        return FALSE;
    switch (format)
    {
    case 1:
        element->paintType = DWRITE_PAINT_TYPE_LAYERS;
        return colr_u8(colr, node->offset + 1, &element->paint.layers.childCount);
    case 2:
    case 3:
        if (!colr_read_solid(colr, node->offset, &index, &alpha))
            return FALSE;
        element->paintType = DWRITE_PAINT_TYPE_SOLID;
        reader_color(reader, index, alpha, &element->paint.solid);
        return TRUE;
    case 4:
    case 5:
        if (!colr_color_line(colr, node->offset, &line, &extend, &stops, &stride) ||
            !colr_s16(colr, node->offset + 4, &v[0]) || !colr_s16(colr, node->offset + 6, &v[1]) ||
            !colr_s16(colr, node->offset + 8, &v[2]) || !colr_s16(colr, node->offset + 10, &v[3]) ||
            !colr_s16(colr, node->offset + 12, &v[4]) || !colr_s16(colr, node->offset + 14, &v[5]))
            return FALSE;
        element->paintType = DWRITE_PAINT_TYPE_LINEAR_GRADIENT;
        element->paint.linearGradient.extendMode = extend;
        element->paint.linearGradient.gradientStopCount = stops;
        element->paint.linearGradient.x0 = v[0] / reader->upem;
        element->paint.linearGradient.y0 = -v[1] / reader->upem;
        element->paint.linearGradient.x1 = v[2] / reader->upem;
        element->paint.linearGradient.y1 = -v[3] / reader->upem;
        element->paint.linearGradient.x2 = v[4] / reader->upem;
        element->paint.linearGradient.y2 = -v[5] / reader->upem;
        return TRUE;
    case 6:
    case 7:
        if (!colr_color_line(colr, node->offset, &line, &extend, &stops, &stride) ||
            !colr_s16(colr, node->offset + 4, &v[0]) || !colr_s16(colr, node->offset + 6, &v[1]) ||
            !colr_u16(colr, node->offset + 8, &index) || !colr_s16(colr, node->offset + 10, &v[3]) ||
            !colr_s16(colr, node->offset + 12, &v[4]) || !colr_u16(colr, node->offset + 14, &mode))
            return FALSE;
        element->paintType = DWRITE_PAINT_TYPE_RADIAL_GRADIENT;
        element->paint.radialGradient.extendMode = extend;
        element->paint.radialGradient.gradientStopCount = stops;
        element->paint.radialGradient.x0 = v[0] / reader->upem;
        element->paint.radialGradient.y0 = -v[1] / reader->upem;
        element->paint.radialGradient.radius0 = index / reader->upem;
        element->paint.radialGradient.x1 = v[3] / reader->upem;
        element->paint.radialGradient.y1 = -v[4] / reader->upem;
        element->paint.radialGradient.radius1 = mode / reader->upem;
        return TRUE;
    case 8:
    case 9:
        if (!colr_color_line(colr, node->offset, &line, &extend, &stops, &stride) ||
            !colr_s16(colr, node->offset + 4, &v[0]) || !colr_s16(colr, node->offset + 6, &v[1]) ||
            !colr_f2dot14(colr, node->offset + 8, &v[2]) || !colr_f2dot14(colr, node->offset + 10, &v[3]))
            return FALSE;
        element->paintType = DWRITE_PAINT_TYPE_SWEEP_GRADIENT;
        element->paint.sweepGradient.extendMode = extend;
        element->paint.sweepGradient.gradientStopCount = stops;
        element->paint.sweepGradient.centerX = v[0] / reader->upem;
        element->paint.sweepGradient.centerY = -v[1] / reader->upem;
        element->paint.sweepGradient.startAngle = (v[2] + 1.0) * 180.0;
        element->paint.sweepGradient.endAngle = (v[3] + 1.0) * 180.0;
        return TRUE;
    case 10:
        if (!colr_u16(colr, node->offset + 4, &glyph) || !colr_child_paint(colr, node->offset, 1, &child) ||
            !colr_paint_format(colr, child, &child_format))
            return FALSE;
        if (colr_is_solid(child_format))
        {
            if (!colr_read_solid(colr, child, &index, &alpha))
                return FALSE;
            element->paintType = DWRITE_PAINT_TYPE_SOLID_GLYPH;
            element->paint.solidGlyph.glyphIndex = glyph;
            reader_color(reader, index, alpha, &element->paint.solidGlyph.color);
        }
        else
        {
            element->paintType = DWRITE_PAINT_TYPE_GLYPH;
            element->paint.glyph.glyphIndex = glyph;
        }
        return TRUE;
    case 11:
        if (!colr_u16(colr, node->offset + 1, &glyph))
            return FALSE;
        element->paintType = DWRITE_PAINT_TYPE_COLOR_GLYPH;
        element->paint.colorGlyph.glyphIndex = glyph;
        colr_get_clip(colr, reader->upem, glyph, &element->paint.colorGlyph.clipBox);
        return TRUE;
    case 32:
        if (!colr_u8(colr, node->offset + 4, &mode))
            return FALSE;
        element->paintType = DWRITE_PAINT_TYPE_COMPOSITE;
        element->paint.composite.mode = mode;
        return TRUE;
    default:
        element->paintType = DWRITE_PAINT_TYPE_TRANSFORM;
        return colr_transform(colr, node->offset, format, reader->upem, &element->paint.transform);
    }
}

static BOOL colr_validate(const struct paint_reader *reader, const struct paint_node *node, UINT32 depth,
                          UINT32 *glyphs, UINT32 nglyphs, DWRITE_PAINT_ATTRIBUTES *attributes)
{
    const struct colr_data *colr = &reader->colr;
    UINT32 format, count, i, index, line, extend, stops, stride, glyph;
    struct paint_node child;
    double alpha;

    if (depth > COLR_MAX_DEPTH)
        return FALSE;
    {
        DWRITE_PAINT_ELEMENT element;

        if (!reader_fill(reader, node, &element))
            return FALSE;
    }
    if (node->kind == PAINT_NODE_V0_LAYER)
    {
        if (!colr_u16(colr, colr->v0_layer_offset + node->offset * 4 + 2, &index))
            return FALSE;
        *attributes |= index == 0xffff ? DWRITE_PAINT_ATTRIBUTES_USES_TEXT_COLOR : DWRITE_PAINT_ATTRIBUTES_USES_PALETTE;
        return TRUE;
    }
    if (node->kind == PAINT_NODE_PAINT)
    {
        if (!colr_paint_format(colr, node->offset, &format))
            return FALSE;
        if (colr_is_solid(format))
        {
            if (!colr_read_solid(colr, node->offset, &index, &alpha))
                return FALSE;
            *attributes |= index == 0xffff ? DWRITE_PAINT_ATTRIBUTES_USES_TEXT_COLOR : DWRITE_PAINT_ATTRIBUTES_USES_PALETTE;
        }
        else if (colr_is_gradient(format))
        {
            if (!colr_color_line(colr, node->offset, &line, &extend, &stops, &stride))
                return FALSE;
            for (i = 0; i < stops; i++)
            {
                colr_u16(colr, line + 3 + i * stride + 2, &index);
                *attributes |= index == 0xffff ? DWRITE_PAINT_ATTRIBUTES_USES_TEXT_COLOR
                                               : DWRITE_PAINT_ATTRIBUTES_USES_PALETTE;
            }
        }
        else if (format == 10)
        {
            UINT32 child_offset, child_format;

            if (!colr_child_paint(colr, node->offset, 1, &child_offset) ||
                !colr_paint_format(colr, child_offset, &child_format))
                return FALSE;
            if (colr_is_solid(child_format))
            {
                if (!colr_read_solid(colr, child_offset, &index, &alpha))
                    return FALSE;
                *attributes |= index == 0xffff ? DWRITE_PAINT_ATTRIBUTES_USES_TEXT_COLOR
                                               : DWRITE_PAINT_ATTRIBUTES_USES_PALETTE;
            }
        }
        else if (format == 11)
        {
            if (!colr_u16(colr, node->offset + 1, &glyph))
                return FALSE;
            for (i = 0; i < nglyphs; i++)
            {
                if (glyphs[i] == glyph)
                    return FALSE;
            }
            glyphs[nglyphs++] = glyph;
        }
    }
    if (!colr_child_count(colr, node, &count))
        return FALSE;
    for (i = 0; i < count; i++)
    {
        if (!colr_get_child(colr, node, i, &child) ||
            !colr_validate(reader, &child, depth + 1, glyphs, nglyphs, attributes))
            return FALSE;
    }
    return TRUE;
}

static BOOL reader_push(struct paint_reader *reader, const struct paint_node *node, UINT32 child)
{
    struct paint_frame *stack;
    UINT32 capacity;

    if (reader->depth == reader->capacity)
    {
        capacity = reader->capacity ? reader->capacity * 2 : 16;
        if (!(stack = realloc(reader->stack, capacity * sizeof(*stack))))
            return FALSE;
        reader->stack = stack;
        reader->capacity = capacity;
    }
    reader->stack[reader->depth].node = *node;
    reader->stack[reader->depth].child = child;
    reader->depth++;
    return TRUE;
}

static void reader_output(const DWRITE_PAINT_ELEMENT *element, DWRITE_PAINT_ELEMENT *out, UINT32 size)
{
    memcpy(out, element, min(size, sizeof(*element)));
}

static HRESULT reader_load_palette(struct paint_reader *reader, UINT32 index)
{
    HRESULT hr;

    if (index >= reader->palette_count)
        return DWRITE_E_NOCOLOR;
    if (!reader->entry_count)
        return S_OK;
    hr = opentype_get_cpal_entries(&reader->cpal_table, index, 0, reader->entry_count, reader->palette);
    return hr;
}

static HRESULT WINAPI paintreader_QueryInterface(IDWritePaintReader *iface, REFIID riid, void **obj)
{
    TRACE("%p, %s, %p.\n", iface, debugstr_guid(riid), obj);

    if (IsEqualIID(riid, &IID_IDWritePaintReader) || IsEqualIID(riid, &IID_IUnknown))
    {
        *obj = iface;
        IDWritePaintReader_AddRef(iface);
        return S_OK;
    }

    WARN("%s not implemented.\n", debugstr_guid(riid));
    *obj = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI paintreader_AddRef(IDWritePaintReader *iface)
{
    struct paint_reader *reader = impl_from_IDWritePaintReader(iface);
    ULONG refcount = InterlockedIncrement(&reader->refcount);

    TRACE("%p, refcount %lu.\n", iface, refcount);
    assert(refcount > 1);

    return refcount;
}

static ULONG WINAPI paintreader_Release(IDWritePaintReader *iface)
{
    struct paint_reader *reader = impl_from_IDWritePaintReader(iface);
    ULONG refcount = InterlockedDecrement(&reader->refcount);

    TRACE("%p, refcount %lu.\n", iface, refcount);
    assert(refcount != ~0u);

    if (!refcount)
    {
        if (reader->colr_table.context)
            IDWriteFontFace7_ReleaseFontTable(reader->fontface, reader->colr_table.context);
        if (reader->cpal_table.context)
            IDWriteFontFace7_ReleaseFontTable(reader->fontface, reader->cpal_table.context);
        IDWriteFontFace7_Release(reader->fontface);
        free(reader->palette);
        free(reader->stack);
        free(reader);
    }

    return refcount;
}

static HRESULT WINAPI paintreader_SetCurrentGlyph(IDWritePaintReader *iface, UINT32 glyph,
                                                  DWRITE_PAINT_ELEMENT *paint_element, UINT32 struct_size,
                                                  D2D_RECT_F *clip_box, DWRITE_PAINT_ATTRIBUTES *glyph_attributes)
{
    struct paint_reader *reader = impl_from_IDWritePaintReader(iface);
    DWRITE_PAINT_ATTRIBUTES attributes = DWRITE_PAINT_ATTRIBUTES_NONE;
    DWRITE_PAINT_ELEMENT element;
    UINT32 glyphs[COLR_MAX_DEPTH + 1];
    struct paint_node root;
    UINT32 first, count;

    TRACE("%p, %u, %p, %u, %p, %p.\n", iface, glyph, paint_element, struct_size, clip_box, glyph_attributes);

    if (!paint_element || !clip_box)
        return E_INVALIDARG;

    reader->depth = 0;
    memset(&element, 0, sizeof(element));

    root.count = 0;
    if (reader->level >= DWRITE_PAINT_FEATURE_LEVEL_COLR_V1 && colr_find_v1_glyph(&reader->colr, glyph, &root.offset))
    {
        root.kind = PAINT_NODE_PAINT;
        glyphs[0] = glyph;
        if (!colr_validate(reader, &root, 0, glyphs, 1, &attributes) || !reader_fill(reader, &root, &element))
            return DWRITE_E_FILEFORMAT;
        colr_get_clip(&reader->colr, reader->upem, glyph, clip_box);
    }
    else if (colr_find_v0_glyph(&reader->colr, glyph, &first, &count))
    {
        root.kind = PAINT_NODE_V0_GLYPH;
        root.offset = first;
        root.count = count;
        if (!colr_validate(reader, &root, 0, glyphs, 0, &attributes) || !reader_fill(reader, &root, &element))
            return DWRITE_E_FILEFORMAT;
        memset(clip_box, 0, sizeof(*clip_box));
    }
    else
    {
        memset(clip_box, 0, sizeof(*clip_box));
        reader_output(&element, paint_element, struct_size);
        if (glyph_attributes)
            *glyph_attributes = DWRITE_PAINT_ATTRIBUTES_NONE;
        return S_OK;
    }

    if (!reader_push(reader, &root, 0))
        return E_OUTOFMEMORY;
    reader_output(&element, paint_element, struct_size);
    if (glyph_attributes)
        *glyph_attributes = attributes;
    return S_OK;
}

static HRESULT WINAPI paintreader_SetTextColor(IDWritePaintReader *iface, const DWRITE_COLOR_F *text_color)
{
    struct paint_reader *reader = impl_from_IDWritePaintReader(iface);

    TRACE("%p, %p.\n", iface, text_color);

    if (!text_color)
        return E_INVALIDARG;
    reader->text_color = *text_color;
    return S_OK;
}

static HRESULT WINAPI paintreader_SetColorPaletteIndex(IDWritePaintReader *iface, UINT32 index)
{
    struct paint_reader *reader = impl_from_IDWritePaintReader(iface);

    TRACE("%p, %u.\n", iface, index);

    return reader_load_palette(reader, index);
}

static HRESULT WINAPI paintreader_SetCustomColorPalette(IDWritePaintReader *iface, const DWRITE_COLOR_F *entries,
                                                        UINT32 count)
{
    struct paint_reader *reader = impl_from_IDWritePaintReader(iface);

    TRACE("%p, %p, %u.\n", iface, entries, count);

    if (!entries || count != reader->entry_count)
        return E_INVALIDARG;
    memcpy(reader->palette, entries, count * sizeof(*entries));
    return S_OK;
}

static HRESULT WINAPI paintreader_MoveToFirstChild(IDWritePaintReader *iface, DWRITE_PAINT_ELEMENT *paint_element,
                                                   UINT32 struct_size)
{
    struct paint_reader *reader = impl_from_IDWritePaintReader(iface);
    DWRITE_PAINT_ELEMENT element;
    struct paint_node child;
    UINT32 count;

    TRACE("%p, %p, %u.\n", iface, paint_element, struct_size);

    memset(&element, 0, sizeof(element));
    if (!reader->depth || !colr_child_count(&reader->colr, &reader->stack[reader->depth - 1].node, &count) || !count ||
        !colr_get_child(&reader->colr, &reader->stack[reader->depth - 1].node, 0, &child) ||
        !reader_fill(reader, &child, &element))
    {
        reader_output(&element, paint_element, struct_size);
        return E_INVALIDARG;
    }
    if (!reader_push(reader, &child, 0))
        return E_OUTOFMEMORY;
    reader_output(&element, paint_element, struct_size);
    return S_OK;
}

static HRESULT WINAPI paintreader_MoveToNextSibling(IDWritePaintReader *iface, DWRITE_PAINT_ELEMENT *paint_element,
                                                    UINT32 struct_size)
{
    struct paint_reader *reader = impl_from_IDWritePaintReader(iface);
    DWRITE_PAINT_ELEMENT element;
    struct paint_frame *frame;
    struct paint_node child;
    UINT32 count;

    TRACE("%p, %p, %u.\n", iface, paint_element, struct_size);

    memset(&element, 0, sizeof(element));
    if (reader->depth < 2)
    {
        reader_output(&element, paint_element, struct_size);
        return E_INVALIDARG;
    }
    frame = &reader->stack[reader->depth - 1];
    if (!colr_child_count(&reader->colr, &reader->stack[reader->depth - 2].node, &count) || frame->child + 1 >= count ||
        !colr_get_child(&reader->colr, &reader->stack[reader->depth - 2].node, frame->child + 1, &child) ||
        !reader_fill(reader, &child, &element))
    {
        memset(&element, 0, sizeof(element));
        reader_output(&element, paint_element, struct_size);
        return E_INVALIDARG;
    }
    frame->node = child;
    frame->child++;
    reader_output(&element, paint_element, struct_size);
    return S_OK;
}

static HRESULT WINAPI paintreader_MoveToParent(IDWritePaintReader *iface)
{
    struct paint_reader *reader = impl_from_IDWritePaintReader(iface);

    TRACE("%p.\n", iface);

    if (reader->depth < 2)
        return E_INVALIDARG;
    reader->depth--;
    return S_OK;
}

static void reader_sort_stops(const struct paint_reader *reader, UINT32 line, UINT32 stride, UINT32 total,
                              UINT32 *order)
{
    UINT32 i, j, key, a, b;

    for (i = 0; i < total; i++)
    {
        key = i;
        colr_u16(&reader->colr, line + 3 + key * stride, &a);
        for (j = i; j > 0; j--)
        {
            colr_u16(&reader->colr, line + 3 + order[j - 1] * stride, &b);
            if ((INT16)b <= (INT16)a)
                break;
            order[j] = order[j - 1];
        }
        order[j] = key;
    }
}

static HRESULT reader_get_stops(const struct paint_reader *reader, UINT32 first, UINT32 count,
                                D2D1_GRADIENT_STOP *stops, DWRITE_PAINT_COLOR *colors)
{
    UINT32 line, stride, total, extend, i, index, *order;
    DWRITE_PAINT_COLOR color;
    double offset, alpha;

    if (!reader->depth || reader->stack[reader->depth - 1].node.kind != PAINT_NODE_PAINT ||
        !colr_color_line(&reader->colr, reader->stack[reader->depth - 1].node.offset, &line, &extend, &total,
                         &stride) ||
        first > total || count > total - first)
        return E_INVALIDARG;
    if (!(order = malloc(max(total, 1) * sizeof(*order))))
        return E_OUTOFMEMORY;
    reader_sort_stops(reader, line, stride, total, order);
    for (i = 0; i < count; i++)
    {
        UINT32 at = line + 3 + order[first + i] * stride;

        colr_f2dot14(&reader->colr, at, &offset);
        colr_u16(&reader->colr, at + 2, &index);
        colr_f2dot14(&reader->colr, at + 4, &alpha);
        reader_color(reader, index, alpha, &color);
        if (stops)
        {
            stops[i].position = offset;
            stops[i].color.r = color.value.r;
            stops[i].color.g = color.value.g;
            stops[i].color.b = color.value.b;
            stops[i].color.a = color.value.a;
        }
        if (colors)
            colors[i] = color;
    }
    free(order);
    return S_OK;
}

static HRESULT WINAPI paintreader_GetGradientStops(IDWritePaintReader *iface, UINT32 first, UINT32 count,
                                                   D2D1_GRADIENT_STOP *stops)
{
    struct paint_reader *reader = impl_from_IDWritePaintReader(iface);

    TRACE("%p, %u, %u, %p.\n", iface, first, count, stops);

    if (!stops && count)
        return E_INVALIDARG;
    return reader_get_stops(reader, first, count, stops, NULL);
}

static HRESULT WINAPI paintreader_GetGradientStopColors(IDWritePaintReader *iface, UINT32 first, UINT32 count,
                                                        DWRITE_PAINT_COLOR *colors)
{
    struct paint_reader *reader = impl_from_IDWritePaintReader(iface);

    TRACE("%p, %u, %u, %p.\n", iface, first, count, colors);

    if (!colors && count)
        return E_INVALIDARG;
    return reader_get_stops(reader, first, count, NULL, colors);
}

static const IDWritePaintReaderVtbl paintreadervtbl =
{
    paintreader_QueryInterface,
    paintreader_AddRef,
    paintreader_Release,
    paintreader_SetCurrentGlyph,
    paintreader_SetTextColor,
    paintreader_SetColorPaletteIndex,
    paintreader_SetCustomColorPalette,
    paintreader_MoveToFirstChild,
    paintreader_MoveToNextSibling,
    paintreader_MoveToParent,
    paintreader_GetGradientStops,
    paintreader_GetGradientStopColors,
};

DWRITE_PAINT_FEATURE_LEVEL fontface_get_paint_feature_level(IDWriteFontFace7 *fontface,
                                                            DWRITE_GLYPH_IMAGE_FORMATS format)
{
    struct dwrite_fonttable table = { .exists = TRUE };
    DWRITE_PAINT_FEATURE_LEVEL level = DWRITE_PAINT_FEATURE_LEVEL_NONE;
    struct colr_data colr;

    if (format != DWRITE_GLYPH_IMAGE_FORMATS_COLR_PAINT_TREE)
        return DWRITE_PAINT_FEATURE_LEVEL_NONE;
    if (!get_fontface_table(fontface, MS_COLR_TAG, &table))
        return DWRITE_PAINT_FEATURE_LEVEL_NONE;
    if (colr_init(&colr, table.data, table.size))
        level = colr.version >= 1 ? DWRITE_PAINT_FEATURE_LEVEL_COLR_V1 : DWRITE_PAINT_FEATURE_LEVEL_COLR_V0;
    IDWriteFontFace7_ReleaseFontTable(fontface, table.context);
    return level;
}

HRESULT create_paint_reader(IDWriteFontFace7 *fontface, DWRITE_GLYPH_IMAGE_FORMATS format,
                            DWRITE_PAINT_FEATURE_LEVEL level, IDWritePaintReader **ret)
{
    DWRITE_FONT_METRICS1 metrics;
    struct paint_reader *reader;
    HRESULT hr;

    if (!ret)
        return E_INVALIDARG;
    *ret = NULL;

    if (format != DWRITE_GLYPH_IMAGE_FORMATS_COLR_PAINT_TREE ||
        fontface_get_paint_feature_level(fontface, format) == DWRITE_PAINT_FEATURE_LEVEL_NONE)
        return DWRITE_E_NOCOLOR;
    if (level != DWRITE_PAINT_FEATURE_LEVEL_COLR_V0 && level != DWRITE_PAINT_FEATURE_LEVEL_COLR_V1)
        return E_INVALIDARG;

    if (!(reader = calloc(1, sizeof(*reader))))
        return E_OUTOFMEMORY;
    reader->IDWritePaintReader_iface.lpVtbl = &paintreadervtbl;
    reader->refcount = 1;
    reader->fontface = fontface;
    IDWriteFontFace7_AddRef(fontface);
    reader->level = level;
    IDWriteFontFace7_GetMetrics(fontface, &metrics);
    reader->upem = metrics.designUnitsPerEm ? metrics.designUnitsPerEm : 1;

    reader->colr_table.exists = TRUE;
    reader->cpal_table.exists = TRUE;
    get_fontface_table(fontface, MS_COLR_TAG, &reader->colr_table);
    get_fontface_table(fontface, MS_CPAL_TAG, &reader->cpal_table);
    if (!colr_init(&reader->colr, reader->colr_table.data, reader->colr_table.size))
    {
        IDWritePaintReader_Release(&reader->IDWritePaintReader_iface);
        return DWRITE_E_NOCOLOR;
    }

    reader->palette_count = opentype_get_cpal_palettecount(&reader->cpal_table);
    reader->entry_count = opentype_get_cpal_paletteentrycount(&reader->cpal_table);
    if (reader->entry_count && !(reader->palette = calloc(reader->entry_count, sizeof(*reader->palette))))
    {
        IDWritePaintReader_Release(&reader->IDWritePaintReader_iface);
        return E_OUTOFMEMORY;
    }
    if (reader->palette_count && FAILED(hr = reader_load_palette(reader, 0)))
    {
        IDWritePaintReader_Release(&reader->IDWritePaintReader_iface);
        return hr;
    }

    *ret = &reader->IDWritePaintReader_iface;
    return S_OK;
}
