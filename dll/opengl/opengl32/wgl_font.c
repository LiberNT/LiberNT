/* Window-specific OpenGL functions implementation.
 *
 * Copyright (c) 1999 Lionel Ulmer
 * Copyright (c) 2005 Raphael Junqueira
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

#include "opengl32.h"

#include <math.h>

WINE_DEFAULT_DEBUG_CHANNEL(wgl);

static BOOL is_raster_font( HDC hdc )
{
    TEXTMETRICW metrics;

    return GetTextMetricsW( hdc, &metrics ) && !(metrics.tmPitchAndFamily & (TMPF_VECTOR | TMPF_TRUETYPE));
}

/* GDI gives no glyph outlines or metrics for a raster font, so its letters are drawn and read back */
static BOOL draw_raster_glyph( const GLDISPATCHTABLE *funcs, HDC hdc, unsigned int glyph, DWORD list, BOOL unicode )
{
    struct { BITMAPINFOHEADER header; RGBQUAD colors[2]; } info =
        { { sizeof(info.header), 0, 0, 1, 1, BI_RGB }, { { 0 }, { 255, 255, 255, 0 } } };
    HGDIOBJ old_font, old_bitmap;
    HBITMAP bitmap = NULL;
    void *bits = NULL;
    TEXTMETRICW metrics;
    WCHAR wide = glyph;
    char narrow = glyph;
    BOOL ret = FALSE;
    SIZE extent;
    HDC dc;

    if (!(dc = CreateCompatibleDC( NULL ))) return FALSE;
    old_font = SelectObject( dc, GetCurrentObject( hdc, OBJ_FONT ));
    if (!GetTextMetricsW( dc, &metrics ) ||
        !(unicode ? GetTextExtentPoint32W( dc, &wide, 1, &extent ) : GetTextExtentPoint32A( dc, &narrow, 1, &extent )))
        goto done;

    if (extent.cx > 0 && metrics.tmHeight > 0)
    {
        info.header.biWidth = extent.cx;
        info.header.biHeight = metrics.tmHeight;
        bitmap = CreateDIBSection( dc, (BITMAPINFO *)&info, DIB_RGB_COLORS, &bits, NULL, 0 );
        if (!bitmap) goto done;
        old_bitmap = SelectObject( dc, bitmap );
        SetTextColor( dc, RGB(255, 255, 255) );
        SetBkMode( dc, TRANSPARENT );
        ret = unicode ? TextOutW( dc, 0, 0, &wide, 1 ) : TextOutA( dc, 0, 0, &narrow, 1 );
        GdiFlush();
        SelectObject( dc, old_bitmap );
        if (!ret) goto done;
    }

    funcs->NewList( list, GL_COMPILE );
    if (bits)
        funcs->Bitmap( extent.cx, metrics.tmHeight, 0, metrics.tmDescent, extent.cx, 0, bits );
    else
        funcs->Bitmap( 0, 0, 0, 0, extent.cx, 0, NULL );
    funcs->EndList();
    ret = TRUE;

done:
    SelectObject( dc, old_font );
    DeleteDC( dc );
    if (bitmap) DeleteObject( bitmap );
    return ret;
}

/***********************************************************************
 *		wglUseFontBitmaps_common
 */
static BOOL wglUseFontBitmaps_common( HDC hdc, DWORD first, DWORD count, DWORD listBase, BOOL unicode )
{
    const GLDISPATCHTABLE * funcs = IntGetCurrentDispatchTable();
    GLYPHMETRICS gm;
    unsigned int glyph, size = 0;
    void *bitmap = NULL, *gl_bitmap = NULL;
    int org_alignment;
    BOOL ret = TRUE;
    BOOL raster = is_raster_font(hdc);

    funcs->GetIntegerv(GL_UNPACK_ALIGNMENT, &org_alignment);
    funcs->PixelStorei(GL_UNPACK_ALIGNMENT, 4);

    for (glyph = first; glyph < first + count; glyph++) {
        static const MAT2 identity = { {0,1},{0,0},{0,0},{0,1} };
        unsigned int needed_size, height, width, width_int;

        if (raster)
        {
            ret = draw_raster_glyph(funcs, hdc, glyph, listBase++, unicode);
            if (!ret) break;
            continue;
        }

        if (unicode)
            needed_size = GetGlyphOutlineW(hdc, glyph, GGO_BITMAP, &gm, 0, NULL, &identity);
        else
            needed_size = GetGlyphOutlineA(hdc, glyph, GGO_BITMAP, &gm, 0, NULL, &identity);

        TRACE("Glyph: %3d / List: %d size %d\n", glyph, listBase, needed_size);
        if (needed_size == GDI_ERROR) {
            ret = FALSE;
            break;
        }

        if (needed_size > size) {
            size = needed_size;
            HeapFree(GetProcessHeap(), 0, bitmap);
            HeapFree(GetProcessHeap(), 0, gl_bitmap);
            bitmap = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size);
            gl_bitmap = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size);
            if (!bitmap || !gl_bitmap) {
                ret = FALSE;
                break;
            }
        }
        if (unicode)
            ret = (GetGlyphOutlineW(hdc, glyph, GGO_BITMAP, &gm, size, bitmap, &identity) != GDI_ERROR);
        else
            ret = (GetGlyphOutlineA(hdc, glyph, GGO_BITMAP, &gm, size, bitmap, &identity) != GDI_ERROR);
        if (!ret) break;

        if (TRACE_ON(wgl)) {
            unsigned int bitmask;
            unsigned char *bitmap_ = bitmap;

            TRACE("  - bbox: %d x %d\n", gm.gmBlackBoxX, gm.gmBlackBoxY);
            TRACE("  - origin: (%d, %d)\n", gm.gmptGlyphOrigin.x, gm.gmptGlyphOrigin.y);
            TRACE("  - increment: %d - %d\n", gm.gmCellIncX, gm.gmCellIncY);
            if (needed_size != 0) {
                TRACE("  - bitmap:\n");
                for (height = 0; height < gm.gmBlackBoxY; height++) {
                    TRACE("      ");
                    for (width = 0, bitmask = 0x80; width < gm.gmBlackBoxX; width++, bitmask >>= 1) {
                        if (bitmask == 0) {
                            bitmap_ += 1;
                            bitmask = 0x80;
                        }
                        if (*bitmap_ & bitmask)
                            TRACE("*");
                        else
                            TRACE(" ");
                    }
                    bitmap_ += (4 - ((UINT_PTR)bitmap_ & 0x03));
                    TRACE("\n");
                }
            }
        }

         /* In OpenGL, the bitmap is drawn from the bottom to the top... So we need to invert the
         * glyph for it to be drawn properly.
         */
        if (needed_size != 0) {
            width_int = (gm.gmBlackBoxX + 31) / 32;
            for (height = 0; height < gm.gmBlackBoxY; height++) {
                for (width = 0; width < width_int; width++) {
                    ((int *) gl_bitmap)[(gm.gmBlackBoxY - height - 1) * width_int + width] =
                    ((int *) bitmap)[height * width_int + width];
                }
            }
        }

        funcs->NewList(listBase++, GL_COMPILE);
        if (needed_size != 0) {
            funcs->Bitmap(gm.gmBlackBoxX, gm.gmBlackBoxY,
                    0 - gm.gmptGlyphOrigin.x, (int) gm.gmBlackBoxY - gm.gmptGlyphOrigin.y,
                    gm.gmCellIncX, gm.gmCellIncY,
                    gl_bitmap);
        } else {
            /* This is the case of 'empty' glyphs like the space character */
            funcs->Bitmap(0, 0, 0, 0, gm.gmCellIncX, gm.gmCellIncY, NULL);
        }
        funcs->EndList();
    }

    funcs->PixelStorei(GL_UNPACK_ALIGNMENT, org_alignment);
    HeapFree(GetProcessHeap(), 0, bitmap);
    HeapFree(GetProcessHeap(), 0, gl_bitmap);
    return ret;
}

/***********************************************************************
 *		wglUseFontBitmapsA (OPENGL32.@)
 */
BOOL WINAPI wglUseFontBitmapsA(HDC hdc, DWORD first, DWORD count, DWORD listBase)
{
    return wglUseFontBitmaps_common( hdc, first, count, listBase, FALSE );
}

/***********************************************************************
 *		wglUseFontBitmapsW (OPENGL32.@)
 */
BOOL WINAPI wglUseFontBitmapsW(HDC hdc, DWORD first, DWORD count, DWORD listBase)
{
    return wglUseFontBitmaps_common( hdc, first, count, listBase, TRUE );
}

/* FIXME: should probably have a glu.h header */

typedef struct GLUtesselator GLUtesselator;
typedef void (WINAPI *_GLUfuncptr)(void);

#define GLU_TESS_BEGIN  100100
#define GLU_TESS_VERTEX 100101
#define GLU_TESS_END    100102

static GLUtesselator * (WINAPI *pgluNewTess)(void);
static void (WINAPI *pgluDeleteTess)(GLUtesselator *tess);
static void (WINAPI *pgluTessNormal)(GLUtesselator *tess, GLdouble x, GLdouble y, GLdouble z);
static void (WINAPI *pgluTessBeginPolygon)(GLUtesselator *tess, void *polygon_data);
static void (WINAPI *pgluTessEndPolygon)(GLUtesselator *tess);
static void (WINAPI *pgluTessCallback)(GLUtesselator *tess, GLenum which, _GLUfuncptr fn);
static void (WINAPI *pgluTessBeginContour)(GLUtesselator *tess);
static void (WINAPI *pgluTessEndContour)(GLUtesselator *tess);
static void (WINAPI *pgluTessVertex)(GLUtesselator *tess, GLdouble *location, GLvoid* data);

static HMODULE load_libglu(void)
{
    static const WCHAR glu32W[] = {'g','l','u','3','2','.','d','l','l',0};
    static int already_loaded;
    static HMODULE module;

    if (already_loaded) return module;
    already_loaded = 1;

    TRACE("Trying to load GLU library\n");
    module = LoadLibraryW( glu32W );
    if (!module)
    {
        WARN("Failed to load glu32\n");
        return NULL;
    }
#define LOAD_FUNCPTR(f) p##f = (void *)GetProcAddress( module, #f )
    LOAD_FUNCPTR(gluNewTess);
    LOAD_FUNCPTR(gluDeleteTess);
    LOAD_FUNCPTR(gluTessBeginContour);
    LOAD_FUNCPTR(gluTessNormal);
    LOAD_FUNCPTR(gluTessBeginPolygon);
    LOAD_FUNCPTR(gluTessCallback);
    LOAD_FUNCPTR(gluTessEndContour);
    LOAD_FUNCPTR(gluTessEndPolygon);
    LOAD_FUNCPTR(gluTessVertex);
#undef LOAD_FUNCPTR
    return module;
}

static void fixed_to_double(POINTFX fixed, UINT em_size, GLdouble vertex[3])
{
    vertex[0] = (fixed.x.value + (GLdouble)fixed.x.fract / (1 << 16)) / em_size;  
    vertex[1] = (fixed.y.value + (GLdouble)fixed.y.fract / (1 << 16)) / em_size;  
    vertex[2] = 0.0;
}

static void WINAPI tess_callback_vertex(GLvoid *vertex)
{
    const GLDISPATCHTABLE * funcs = IntGetCurrentDispatchTable();
    GLdouble *dbl = vertex;
    TRACE("%f, %f, %f\n", dbl[0], dbl[1], dbl[2]);
    funcs->Vertex3dv(vertex);
}

static void WINAPI tess_callback_begin(GLenum which)
{
    const GLDISPATCHTABLE * funcs = IntGetCurrentDispatchTable();
    TRACE("%d\n", which);
    funcs->Begin(which);
}

static void WINAPI tess_callback_end(void)
{
    const GLDISPATCHTABLE * funcs = IntGetCurrentDispatchTable();
    TRACE("\n");
    funcs->End();
}

typedef struct _bezier_vector {
    GLdouble x;
    GLdouble y;
} bezier_vector;

static double bezier_deviation_squared(const bezier_vector *p)
{
    bezier_vector deviation;
    bezier_vector vertex;
    bezier_vector base;
    double base_length;
    double dot;

    vertex.x = (p[0].x + p[1].x*2 + p[2].x)/4 - p[0].x;
    vertex.y = (p[0].y + p[1].y*2 + p[2].y)/4 - p[0].y;

    base.x = p[2].x - p[0].x;
    base.y = p[2].y - p[0].y;

    base_length = sqrt(base.x*base.x + base.y*base.y);
    base.x /= base_length;
    base.y /= base_length;

    dot = base.x*vertex.x + base.y*vertex.y;
    dot = min(max(dot, 0.0), base_length);
    base.x *= dot;
    base.y *= dot;

    deviation.x = vertex.x-base.x;
    deviation.y = vertex.y-base.y;

    return deviation.x*deviation.x + deviation.y*deviation.y;
}

typedef struct _outline_point {
    GLdouble pos[3];
    bezier_vector in;   /* direction of the outline before the point */
    bezier_vector out;  /* direction of the outline after the point */
} outline_point;

static int bezier_approximate(const bezier_vector *p, outline_point *points, FLOAT deviation)
{
    bezier_vector first_curve[3];
    bezier_vector second_curve[3];
    bezier_vector vertex;
    int total_vertices;

    if(bezier_deviation_squared(p) <= deviation*deviation)
    {
        if(points)
        {
            points->pos[0] = p[2].x;
            points->pos[1] = p[2].y;
            points->pos[2] = 0.0;
            points->in.x = p[2].x - p[1].x;
            points->in.y = p[2].y - p[1].y;
            points->out = points->in;
        }
        return 1;
    }

    vertex.x = (p[0].x + p[1].x*2 + p[2].x)/4;
    vertex.y = (p[0].y + p[1].y*2 + p[2].y)/4;

    first_curve[0] = p[0];
    first_curve[1].x = (p[0].x + p[1].x)/2;
    first_curve[1].y = (p[0].y + p[1].y)/2;
    first_curve[2] = vertex;

    second_curve[0] = vertex;
    second_curve[1].x = (p[2].x + p[1].x)/2;
    second_curve[1].y = (p[2].y + p[1].y)/2;
    second_curve[2] = p[2];

    total_vertices = bezier_approximate(first_curve, points, deviation);
    if(points)
        points += total_vertices;
    total_vertices += bezier_approximate(second_curve, points, deviation);
    return total_vertices;
}

static bezier_vector fixed_to_vector(POINTFX fixed, UINT em_size)
{
    GLdouble vertex[3];
    bezier_vector vector;

    fixed_to_double(fixed, em_size, vertex);
    vector.x = vertex[0];
    vector.y = vertex[1];
    return vector;
}

static BOOL same_position(const outline_point *a, const outline_point *b)
{
    return a->pos[0] == b->pos[0] && a->pos[1] == b->pos[1];
}

/* Returns the number of points, or -1 when the contour has an unknown curve type.
 * Without a buffer, points at the same position are still counted separately. */
static int read_contour(const TTPOLYGONHEADER *pph, UINT em_size, FLOAT deviation, outline_point *points)
{
    const TTPOLYCURVE *ppc = (const TTPOLYCURVE *)(pph + 1);
    const BYTE *end = (const BYTE *)pph + pph->cb;
    bezier_vector previous = fixed_to_vector(pph->pfxStart, em_size);
    int total = 1, kept, i, num;

    if(points)
    {
        memset(points, 0, sizeof(*points));
        points->pos[0] = previous.x;
        points->pos[1] = previous.y;
    }

    for(; (const BYTE *)ppc < end;
        ppc = (const TTPOLYCURVE *)((const BYTE *)ppc + sizeof(*ppc) + (ppc->cpfx - 1) * sizeof(POINTFX)))
    {
        if(ppc->wType != TT_PRIM_LINE && ppc->wType != TT_PRIM_QSPLINE)
        {
            ERR("\t\tcurve type = %d\n", ppc->wType);
            return -1;
        }
        for(i = 0; i < (ppc->wType == TT_PRIM_LINE ? ppc->cpfx : ppc->cpfx - 1); i++)
        {
            bezier_vector curve[3];

            curve[0] = previous;
            curve[1] = fixed_to_vector(ppc->apfx[i], em_size);
            if(ppc->wType == TT_PRIM_LINE)
            {
                curve[2] = curve[1];
                curve[1] = curve[0];
                num = 1;
                if(points)
                {
                    points[total].pos[0] = curve[2].x;
                    points[total].pos[1] = curve[2].y;
                    points[total].pos[2] = 0.0;
                    points[total].in.x = curve[2].x - curve[0].x;
                    points[total].in.y = curve[2].y - curve[0].y;
                    points[total - 1].out = points[total].in;
                }
            }
            else
            {
                curve[2] = fixed_to_vector(ppc->apfx[i + 1], em_size);
                if(i < ppc->cpfx - 2)
                {
                    curve[2].x = (curve[1].x + curve[2].x)/2;
                    curve[2].y = (curve[1].y + curve[2].y)/2;
                }
                num = bezier_approximate(curve, points ? points + total : NULL, deviation);
                if(points)
                {
                    points[total - 1].out.x = curve[1].x - curve[0].x;
                    points[total - 1].out.y = curve[1].y - curve[0].y;
                }
            }
            total += num;
            previous = curve[2];
        }
    }
    if(!points)
        return total;

    for(i = kept = 1; i < total; i++)
    {
        if(same_position(&points[i], &points[kept - 1]))
            points[kept - 1].out = points[i].out;
        else
            points[kept++] = points[i];
    }
    if(kept > 1 && same_position(&points[0], &points[kept - 1]))
    {
        points[0].in = points[kept - 1].in;
        kept--;
    }
    else
    {
        points[0].in.x = points[0].pos[0] - points[kept - 1].pos[0];
        points[0].in.y = points[0].pos[1] - points[kept - 1].pos[1];
        points[kept - 1].out = points[0].in;
    }
    return kept;
}

static void normalize(bezier_vector *vector)
{
    double length = sqrt(vector->x*vector->x + vector->y*vector->y);

    if(length > 0.0)
    {
        vector->x /= length;
        vector->y /= length;
    }
}

/* Directions that differ by less than about 25 degrees belong to one smooth side. */
static void smooth_contour(outline_point *points, int count)
{
    int i;

    for(i = 0; i < count; i++)
    {
        normalize(&points[i].in);
        normalize(&points[i].out);
        if(points[i].in.x*points[i].out.x + points[i].in.y*points[i].out.y > 0.9)
        {
            points[i].in.x += points[i].out.x;
            points[i].in.y += points[i].out.y;
            normalize(&points[i].in);
            points[i].out = points[i].in;
        }
    }
}

static void draw_side(const GLDISPATCHTABLE *funcs, const outline_point *points, int count, FLOAT extrusion)
{
    int i;

    funcs->Begin(GL_QUADS);
    for(i = 0; i < count; i++)
    {
        const outline_point *a = &points[i], *b = &points[(i + 1) % count];

        funcs->Normal3d(-a->out.y, a->out.x, 0.0);
        funcs->Vertex3d(a->pos[0], a->pos[1], 0.0);
        funcs->Vertex3d(a->pos[0], a->pos[1], -extrusion);
        funcs->Normal3d(-b->in.y, b->in.x, 0.0);
        funcs->Vertex3d(b->pos[0], b->pos[1], -extrusion);
        funcs->Vertex3d(b->pos[0], b->pos[1], 0.0);
    }
    funcs->End();
}

static void draw_loop(const GLDISPATCHTABLE *funcs, const outline_point *points, int count, FLOAT z)
{
    int i;

    funcs->Begin(GL_LINE_LOOP);
    for(i = 0; i < count; i++)
        funcs->Vertex3d(points[i].pos[0], points[i].pos[1], z);
    funcs->End();
}

static void draw_depth_lines(const GLDISPATCHTABLE *funcs, const outline_point *points, int count, FLOAT extrusion)
{
    int i;

    funcs->Begin(GL_LINES);
    for(i = 0; i < count; i++)
    {
        funcs->Vertex3d(points[i].pos[0], points[i].pos[1], 0.0);
        funcs->Vertex3d(points[i].pos[0], points[i].pos[1], -extrusion);
    }
    funcs->End();
}

static void draw_face(GLUtesselator *tess, outline_point *points, const int *counts, int contours, GLdouble z)
{
    int i, j;

    pgluTessNormal(tess, 0, 0, 1);
    pgluTessBeginPolygon(tess, NULL);
    for(i = 0; i < contours; points += counts[i++])
    {
        pgluTessBeginContour(tess);
        for(j = 0; j < counts[i]; j++)
        {
            points[j].pos[2] = z;
            pgluTessVertex(tess, points[j].pos, points[j].pos);
        }
        pgluTessEndContour(tess);
    }
    pgluTessEndPolygon(tess);
}

/* Draws the outline of one glyph into the open display list. */
static BOOL draw_outline(const GLDISPATCHTABLE *funcs, GLUtesselator *tess, const BYTE *outline, DWORD size,
                         UINT em_size, FLOAT deviation, FLOAT extrusion)
{
    const TTPOLYGONHEADER *pph;
    const BYTE *end = outline + size;
    outline_point *points, *contour;
    int *counts, contours = 0, total = 0, num, i;

    for(pph = (const TTPOLYGONHEADER *)outline; (const BYTE *)pph < end;
        pph = (const TTPOLYGONHEADER *)((const BYTE *)pph + pph->cb))
    {
        num = read_contour(pph, em_size, deviation, NULL);
        if(num < 0)
            return FALSE;
        total += num;
        contours++;
    }
    if(!contours)
    {
        if(tess && extrusion > 0.0)
            funcs->FrontFace(GL_CW);
        return TRUE;
    }

    points = HeapAlloc(GetProcessHeap(), 0, total * sizeof(*points));
    counts = HeapAlloc(GetProcessHeap(), 0, contours * sizeof(*counts));
    if(!points || !counts)
    {
        HeapFree(GetProcessHeap(), 0, points);
        HeapFree(GetProcessHeap(), 0, counts);
        return FALSE;
    }

    contour = points;
    pph = (const TTPOLYGONHEADER *)outline;
    for(i = 0; i < contours; i++)
    {
        counts[i] = read_contour(pph, em_size, deviation, contour);
        smooth_contour(contour, counts[i]);
        contour += counts[i];
        pph = (const TTPOLYGONHEADER *)((const BYTE *)pph + pph->cb);
    }

    if(tess)
    {
        if(extrusion > 0.0)
        {
            funcs->FrontFace(GL_CW);
            for(i = 0, contour = points; i < contours; contour += counts[i++])
                draw_side(funcs, contour, counts[i], extrusion);
            funcs->FrontFace(GL_CCW);
        }
        funcs->Normal3d(0.0, 0.0, 1.0);
        draw_face(tess, points, counts, contours, 0.0);
        if(extrusion > 0.0)
        {
            funcs->FrontFace(GL_CW);
            funcs->Normal3d(0.0, 0.0, -1.0);
            draw_face(tess, points, counts, contours, -extrusion);
        }
    }
    else
    {
        for(i = 0, contour = points; i < contours; contour += counts[i++])
        {
            draw_loop(funcs, contour, counts[i], 0.0);
            if(extrusion > 0.0)
            {
                draw_loop(funcs, contour, counts[i], -extrusion);
                draw_depth_lines(funcs, contour, counts[i], extrusion);
            }
        }
    }

    HeapFree(GetProcessHeap(), 0, points);
    HeapFree(GetProcessHeap(), 0, counts);
    return TRUE;
}

/***********************************************************************
 *		wglUseFontOutlines_common
 */
static BOOL wglUseFontOutlines_common(HDC hdc,
                                      DWORD first,
                                      DWORD count,
                                      DWORD listBase,
                                      FLOAT deviation,
                                      FLOAT extrusion,
                                      int format,
                                      LPGLYPHMETRICSFLOAT lpgmf,
                                      BOOL unicode)
{
    const GLDISPATCHTABLE * funcs = IntGetCurrentDispatchTable();
    UINT glyph;
    const MAT2 identity = {{0,1},{0,0},{0,0},{0,1}};
    GLUtesselator *tess = NULL;
    LOGFONTW lf;
    HFONT old_font, unscaled_font;
    UINT em_size = 1024;
    BOOL ret = TRUE;
    RECT rc;

    TRACE("(%p, %d, %d, %d, %f, %f, %d, %p, %s)\n", hdc, first, count,
          listBase, deviation, extrusion, format, lpgmf, unicode ? "W" : "A");

    if(!wglGetCurrentContext())
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if(deviation < 0.0 || extrusion < 0.0 || (format != WGL_FONT_POLYGONS && format != WGL_FONT_LINES) ||
       is_raster_font(hdc))
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }

    if(deviation == 0.0)
        deviation = 1.0/em_size;

    if(format == WGL_FONT_POLYGONS)
    {
        if (!load_libglu())
        {
            ERR("glu32 is required for this function but isn't available\n");
            return FALSE;
        }

        tess = pgluNewTess();
        if(!tess) return FALSE;
        pgluTessCallback(tess, GLU_TESS_VERTEX, (_GLUfuncptr)tess_callback_vertex);
        pgluTessCallback(tess, GLU_TESS_BEGIN, (_GLUfuncptr)tess_callback_begin);
        pgluTessCallback(tess, GLU_TESS_END, tess_callback_end);
    }

    GetObjectW(GetCurrentObject(hdc, OBJ_FONT), sizeof(lf), &lf);
    rc.left = rc.right = rc.bottom = 0;
    rc.top = em_size;
    DPtoLP(hdc, (POINT*)&rc, 2);
    lf.lfHeight = -abs(rc.top - rc.bottom);
    lf.lfOrientation = lf.lfEscapement = 0;
    unscaled_font = CreateFontIndirectW(&lf);
    old_font = SelectObject(hdc, unscaled_font);

    for (glyph = first; ret && glyph < first + count; glyph++)
    {
        DWORD needed;
        GLYPHMETRICS gm;
        BYTE *buf;

        if(unicode)
            needed = GetGlyphOutlineW(hdc, glyph, GGO_NATIVE, &gm, 0, NULL, &identity);
        else
            needed = GetGlyphOutlineA(hdc, glyph, GGO_NATIVE, &gm, 0, NULL, &identity);

        buf = needed == GDI_ERROR ? NULL : HeapAlloc(GetProcessHeap(), 0, needed);
        if(!buf)
        {
            ret = FALSE;
            break;
        }

        if(unicode)
            needed = GetGlyphOutlineW(hdc, glyph, GGO_NATIVE, &gm, needed, buf, &identity);
        else
            needed = GetGlyphOutlineA(hdc, glyph, GGO_NATIVE, &gm, needed, buf, &identity);
        if(needed == GDI_ERROR)
        {
            HeapFree(GetProcessHeap(), 0, buf);
            ret = FALSE;
            break;
        }

        TRACE("glyph %d\n", glyph);

        if(lpgmf)
        {
            lpgmf->gmfBlackBoxX = (float)gm.gmBlackBoxX / em_size;
            lpgmf->gmfBlackBoxY = (float)gm.gmBlackBoxY / em_size;
            lpgmf->gmfptGlyphOrigin.x = (float)gm.gmptGlyphOrigin.x / em_size;
            lpgmf->gmfptGlyphOrigin.y = (float)gm.gmptGlyphOrigin.y / em_size;
            lpgmf->gmfCellIncX = (float)gm.gmCellIncX / em_size;
            lpgmf->gmfCellIncY = (float)gm.gmCellIncY / em_size;

            TRACE("%fx%f at %f,%f inc %f,%f\n", lpgmf->gmfBlackBoxX, lpgmf->gmfBlackBoxY,
                  lpgmf->gmfptGlyphOrigin.x, lpgmf->gmfptGlyphOrigin.y, lpgmf->gmfCellIncX, lpgmf->gmfCellIncY); 
            lpgmf++;
        }

        funcs->NewList(listBase++, GL_COMPILE);
        funcs->FrontFace(GL_CCW);
        ret = draw_outline(funcs, tess, buf, needed, em_size, deviation, extrusion);
        funcs->Translated((GLdouble)gm.gmCellIncX / em_size, (GLdouble)gm.gmCellIncY / em_size, 0.0);
        funcs->EndList();

        HeapFree(GetProcessHeap(), 0, buf);
    }

    DeleteObject(SelectObject(hdc, old_font));
    if(tess)
        pgluDeleteTess(tess);
    if(!ret)
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    return ret;
}

/***********************************************************************
 *		wglUseFontOutlinesA (OPENGL32.@)
 */
BOOL WINAPI wglUseFontOutlinesA(HDC hdc,
				DWORD first,
				DWORD count,
				DWORD listBase,
				FLOAT deviation,
				FLOAT extrusion,
				int format,
				LPGLYPHMETRICSFLOAT lpgmf)
{
    return wglUseFontOutlines_common(hdc, first, count, listBase, deviation, extrusion, format, lpgmf, FALSE);
}

/***********************************************************************
 *		wglUseFontOutlinesW (OPENGL32.@)
 */
BOOL WINAPI wglUseFontOutlinesW(HDC hdc,
				DWORD first,
				DWORD count,
				DWORD listBase,
				FLOAT deviation,
				FLOAT extrusion,
				int format,
				LPGLYPHMETRICSFLOAT lpgmf)
{
    return wglUseFontOutlines_common(hdc, first, count, listBase, deviation, extrusion, format, lpgmf, TRUE);
}
