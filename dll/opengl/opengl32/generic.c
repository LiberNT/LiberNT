/*
 * PROJECT:     LiberNT OpenGL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The software driver behind the generic pixel formats, on top of the bundled Mesa rasterizer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <winternl.h>
#include <GL/gl.h>

#include "types.h"
#include "api.h"
#include "context.h"
#include "matrix.h"
#include "misc.h"
#include "scissor.h"
#include "shared.h"
#include "generic.h"

struct generic_image
{
    LONG ref;
    HDC dc;
    HBITMAP bitmap;
    HGDIOBJ previous;
    DWORD *bits;
    GLuint width;
    GLuint height;
};

struct generic_surface
{
    struct generic_surface *next;
    HANDLE owner;
    BOOL window;
    int format;
    BOOL indexed;
    struct generic_image *back;
};

struct generic_context
{
    GLcontext *gl;
    GLvisual *visual;
    GLframebuffer *framebuffer;
    int format;
    HDC hdc;
    struct generic_surface *surface;
    struct generic_image *front;
    struct generic_image *back;
    BOOL draw_front;
    BOOL front_loaded;
    BOOL front_dirty;
    BOOL has_alpha;
    DWORD current;
    DWORD clear;
};

struct generic_color
{
    BYTE type, bits, red, red_shift, green, green_shift, blue, blue_shift, alpha;
    BYTE accum, accum_red, accum_green, accum_blue, accum_alpha;
};

/* Per colour depth: RGB, RGB with alpha, and colour index */
static const struct generic_color generic_colors[][3] =
{
    {
        { PFD_TYPE_RGBA, 32, 8, 16, 8, 8, 8, 0, 0, 64, 16, 16, 16, 0 },
        { PFD_TYPE_RGBA, 32, 8, 16, 8, 8, 8, 0, 8, 64, 16, 16, 16, 16 },
        { PFD_TYPE_COLORINDEX, 32, 8, 16, 8, 8, 8, 0, 0, 0, 0, 0, 0, 0 },
    },
    {
        { PFD_TYPE_RGBA, 24, 8, 16, 8, 8, 8, 0, 0, 64, 16, 16, 16, 0 },
        { PFD_TYPE_RGBA, 24, 8, 16, 8, 8, 8, 0, 8, 64, 16, 16, 16, 16 },
        { PFD_TYPE_COLORINDEX, 24, 8, 16, 8, 8, 8, 0, 0, 0, 0, 0, 0, 0 },
    },
    {
        { PFD_TYPE_RGBA, 16, 5, 10, 5, 5, 5, 0, 0, 32, 11, 11, 10, 0 },
        { PFD_TYPE_RGBA, 16, 5, 10, 5, 5, 5, 0, 8, 32, 8, 8, 8, 8 },
        { PFD_TYPE_COLORINDEX, 16, 5, 10, 5, 5, 5, 0, 0, 0, 0, 0, 0, 0 },
    },
    {
        { PFD_TYPE_RGBA, 8, 3, 0, 3, 3, 2, 6, 0, 32, 11, 11, 10, 0 },
        { PFD_TYPE_RGBA, 8, 3, 0, 3, 3, 2, 6, 8, 32, 8, 8, 8, 8 },
        { PFD_TYPE_COLORINDEX, 8, 3, 0, 3, 3, 2, 6, 0, 0, 0, 0, 0, 0 },
    },
    {
        { PFD_TYPE_RGBA, 4, 1, 0, 1, 1, 1, 2, 0, 16, 5, 6, 5, 0 },
        { PFD_TYPE_RGBA, 4, 1, 0, 1, 1, 1, 2, 8, 16, 4, 4, 4, 4 },
        { PFD_TYPE_COLORINDEX, 4, 1, 0, 1, 1, 1, 2, 0, 0, 0, 0, 0, 0 },
    },
    {
        { PFD_TYPE_RGBA, 16, 5, 11, 6, 5, 5, 0, 0, 32, 11, 11, 10, 0 },
        { PFD_TYPE_RGBA, 16, 5, 11, 6, 5, 5, 0, 8, 32, 8, 8, 8, 8 },
        { PFD_TYPE_COLORINDEX, 16, 5, 11, 6, 5, 5, 0, 0, 0, 0, 0, 0, 0 },
    },
};

enum { generic_colors_32, generic_colors_24, generic_colors_16, generic_colors_8, generic_colors_4, generic_colors_565 };

static const BYTE generic_color_order[] = { generic_colors_24, generic_colors_32, generic_colors_16, generic_colors_8, generic_colors_4 };

static CRITICAL_SECTION generic_lock;
static CRITICAL_SECTION_DEBUG generic_lock_debug =
{
    0, 0, &generic_lock,
    { &generic_lock_debug.ProcessLocksList, &generic_lock_debug.ProcessLocksList },
    0, 0, { (DWORD_PTR)(__FILE__ ": generic_lock") }
};
static CRITICAL_SECTION generic_lock = { &generic_lock_debug, -1, 0, 0, 0, 0 };
static struct generic_surface *generic_surfaces;

static struct generic_context *generic_current( void )
{
    return NtCurrentTeb()->glContext;
}

GLcontext *gl_get_thread_context( void )
{
    struct generic_context *context = generic_current();

    assert( context );
    return context->gl;
}

static int generic_screen_colors( int bits )
{
    switch (bits)
    {
    case 24: return generic_colors_24;
    case 16: return generic_colors_565;
    case 8: return generic_colors_8;
    default: return generic_colors_32;
    }
}

/* The first 12 formats have the colour depth of the screen, the other 24 draw only to bitmaps of another depth */
static void generic_describe( int format, int screen_bits, PIXELFORMATDESCRIPTOR *descr )
{
    int screen = generic_screen_colors( screen_bits ), index = format - 1, group = 0, i;
    const struct generic_color *color;
    BOOL doubled = FALSE;

    assert( format >= 1 );
    assert( format <= GENERIC_FORMAT_COUNT );

    memset( descr, 0, sizeof(*descr) );
    descr->nSize = sizeof(*descr);
    descr->nVersion = 1;
    descr->dwFlags = PFD_SUPPORT_OPENGL | PFD_GENERIC_FORMAT;
    if (index < 12)
    {
        color = &generic_colors[screen][index / 4];
        doubled = (index & 2) != 0;
        descr->dwFlags |= PFD_DRAW_TO_WINDOW;
        if (color->bits <= 8 && color->type == PFD_TYPE_RGBA) descr->dwFlags |= PFD_NEED_PALETTE;
    }
    else
    {
        index -= 12;
        for (i = 0; i < ARRAYSIZE(generic_color_order); i++)
        {
            if (generic_colors[generic_color_order[i]][0].bits == generic_colors[screen][0].bits) continue;
            if (group++ == index / 6) break;
        }
        assert( i < ARRAYSIZE(generic_color_order) );
        color = &generic_colors[generic_color_order[i]][index % 6 / 2];
    }
    descr->dwFlags |= doubled ? PFD_DOUBLEBUFFER | PFD_SWAP_COPY : PFD_DRAW_TO_BITMAP | PFD_SUPPORT_GDI;
    descr->iPixelType = color->type;
    descr->cColorBits = color->bits;
    descr->cRedBits = color->red;
    descr->cRedShift = color->red_shift;
    descr->cGreenBits = color->green;
    descr->cGreenShift = color->green_shift;
    descr->cBlueBits = color->blue;
    descr->cBlueShift = color->blue_shift;
    descr->cAlphaBits = color->alpha;
    descr->cAccumBits = color->accum;
    descr->cAccumRedBits = color->accum_red;
    descr->cAccumGreenBits = color->accum_green;
    descr->cAccumBlueBits = color->accum_blue;
    descr->cAccumAlphaBits = color->accum_alpha;
    descr->cDepthBits = index & 1 ? 16 : 32;
    descr->cStencilBits = 8;
}

static int generic_screen_bits( void )
{
    HDC screen = GetDC( NULL );
    int bits = GetDeviceCaps( screen, BITSPIXEL ) * GetDeviceCaps( screen, PLANES );

    ReleaseDC( NULL, screen );
    return bits;
}

static struct generic_image *generic_create_image( GLuint width, GLuint height )
{
    struct generic_image *image;
    BITMAPINFO info;

    assert( width );
    assert( height );

    if (!(image = calloc( 1, sizeof(*image) ))) return NULL;
    memset( &info, 0, sizeof(info) );
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    image->ref = 1;
    image->width = width;
    image->height = height;
    if ((image->dc = CreateCompatibleDC( NULL )))
        image->bitmap = CreateDIBSection( image->dc, &info, DIB_RGB_COLORS, (void **)&image->bits, NULL, 0 );
    if (!image->bitmap)
    {
        if (image->dc) DeleteDC( image->dc );
        free( image );
        return NULL;
    }
    image->previous = SelectObject( image->dc, image->bitmap );
    return image;
}

static void generic_release_image( struct generic_image *image )
{
    LONG ref;

    if (!image) return;
    ref = InterlockedDecrement( &image->ref );
    assert( ref >= 0 );
    if (ref) return;
    SelectObject( image->dc, image->previous );
    DeleteObject( image->bitmap );
    DeleteDC( image->dc );
    free( image );
}

/* FIXME: a surface outlives its window or memory DC, like the pixel format entries of opengl32 */
static struct generic_surface *generic_get_surface( HDC hdc, BOOL create )
{
    struct generic_surface *surface;
    HWND window = WindowFromDC( hdc );
    HANDLE owner = window ? (HANDLE)window : (HANDLE)hdc;

    EnterCriticalSection( &generic_lock );
    for (surface = generic_surfaces; surface; surface = surface->next)
        if (surface->owner == owner && surface->window == (window != NULL)) break;
    if (!surface && create && (surface = calloc( 1, sizeof(*surface) )))
    {
        surface->owner = owner;
        surface->window = window != NULL;
        surface->next = generic_surfaces;
        generic_surfaces = surface;
    }
    LeaveCriticalSection( &generic_lock );
    return surface;
}

/* FIXME: the rasterizer handles spans of at most MAX_WIDTH pixels, so a larger drawable is drawn only up to that */
static void generic_drawable_size( const struct generic_surface *surface, HDC hdc, GLuint *width, GLuint *height )
{
    BITMAP bitmap;
    RECT rect;

    *width = *height = 1;
    if (surface->window)
    {
        if (!GetClientRect( surface->owner, &rect )) return;
        *width = rect.right;
        *height = rect.bottom;
    }
    else if (GetObjectW( GetCurrentObject( hdc, OBJ_BITMAP ), sizeof(bitmap), &bitmap ))
    {
        *width = bitmap.bmWidth;
        *height = abs( bitmap.bmHeight );
    }
    *width = max( 1, min( *width, MAX_WIDTH ) );
    *height = max( 1, min( *height, MAX_HEIGHT ) );
}

static HDC generic_begin_gdi( const struct generic_surface *surface, HDC hdc, int *saved )
{
    *saved = 0;
    if (surface->window)
        return GetDCEx( surface->owner, NULL, DCX_CACHE | DCX_CLIPCHILDREN | DCX_CLIPSIBLINGS );
    if (!(*saved = SaveDC( hdc ))) return NULL;
    SetGraphicsMode( hdc, GM_ADVANCED );
    ModifyWorldTransform( hdc, NULL, MWT_IDENTITY );
    SetGraphicsMode( hdc, GM_COMPATIBLE );
    SetMapMode( hdc, MM_TEXT );
    SetViewportOrgEx( hdc, 0, 0, NULL );
    SetWindowOrgEx( hdc, 0, 0, NULL );
    return hdc;
}

static void generic_end_gdi( const struct generic_surface *surface, HDC hdc, int saved )
{
    if (surface->window) ReleaseDC( surface->owner, hdc );
    else RestoreDC( hdc, saved );
}

/* A colour index picture gets its colours from the palette of the drawable */
static BOOL generic_blt_indexed( HDC target, struct generic_image *image, HDC palette_dc )
{
    PALETTEENTRY entries[256];
    struct generic_image *colors;
    DWORD table[256];
    size_t i;
    UINT count;
    BOOL ret;

    count = GetPaletteEntries( GetCurrentObject( palette_dc, OBJ_PAL ), 0, ARRAYSIZE(entries), entries );
    memset( table, 0, sizeof(table) );
    for (i = 0; i < count; i++) table[i] = entries[i].peRed << 16 | entries[i].peGreen << 8 | entries[i].peBlue;
    if (!(colors = generic_create_image( image->width, image->height ))) return FALSE;
    for (i = 0; i < (size_t)image->width * image->height; i++) colors->bits[i] = table[image->bits[i] & 0xff];
    ret = BitBlt( target, 0, 0, image->width, image->height, colors->dc, 0, 0, SRCCOPY );
    generic_release_image( colors );
    return ret;
}

static BOOL generic_blt_image( const struct generic_surface *surface, HDC hdc, struct generic_image *image )
{
    int saved;
    HDC target = generic_begin_gdi( surface, hdc, &saved );
    BOOL ret;

    if (!target) return FALSE;
    if (surface->indexed) ret = generic_blt_indexed( target, image, hdc );
    else ret = BitBlt( target, 0, 0, image->width, image->height, image->dc, 0, 0, SRCCOPY );
    generic_end_gdi( surface, target, saved );
    GdiFlush();
    return ret;
}

/* GDI may have drawn since the last flush, so the front picture is read again before OpenGL touches it */
static void generic_load_front( struct generic_context *context )
{
    int saved;
    HDC hdc;

    assert( context->front );
    /* TODO: map the colours of the drawable back to palette indexes */
    if (context->visual->RGBAflag && (hdc = generic_begin_gdi( context->surface, context->hdc, &saved )))
    {
        BitBlt( context->front->dc, 0, 0, context->front->width, context->front->height, hdc, 0, 0, SRCCOPY );
        generic_end_gdi( context->surface, hdc, saved );
        GdiFlush();
    }
    context->front_loaded = TRUE;
}

static void generic_present_front( struct generic_context *context )
{
    assert( !context->front_dirty || context->front_loaded );
    context->front_loaded = FALSE;
    if (!context->front_dirty) return;
    assert( context->front );
    context->front_dirty = FALSE;
    generic_blt_image( context->surface, context->hdc, context->front );
}

static struct generic_image *generic_target( struct generic_context *context, BOOL write )
{
    struct generic_image *image;

    if (!context->draw_front)
    {
        assert( context->back );
        return context->back;
    }
    image = context->front;
    assert( image );
    if (!context->front_loaded) generic_load_front( context );
    if (write) context->front_dirty = TRUE;
    return image;
}

static DWORD *generic_row( struct generic_image *image, GLint y )
{
    assert( y >= 0 );
    assert( (GLuint)y < image->height );
    return image->bits + (size_t)y * image->width;
}

static BOOL generic_inside( const struct generic_image *image, GLint x, GLint y )
{
    return x >= 0 && y >= 0 && (GLuint)x < image->width && (GLuint)y < image->height;
}

/* The first pixel of a span inside the picture, with the part of the span that is there */
static DWORD *generic_span( struct generic_image *image, GLint x, GLint y, GLuint n, GLuint *first, GLuint *last )
{
    *first = *last = 0;
    if (y < 0 || (GLuint)y >= image->height || x >= (GLint)image->width || (x < 0 && (GLuint)-x >= n)) return image->bits;
    *first = x < 0 ? -x : 0;
    *last = min( n, (GLuint)((GLint)image->width - x) );
    assert( *first <= *last );
    return generic_row( image, y ) + x + *first;
}

static DWORD generic_pack( GLubyte red, GLubyte green, GLubyte blue, GLubyte alpha )
{
    return (DWORD)alpha << 24 | (DWORD)red << 16 | (DWORD)green << 8 | blue;
}

static BOOL generic_resize( struct generic_context *context )
{
    struct generic_surface *surface = context->surface;
    struct generic_image *image, *old = NULL;
    GLuint width, height;

    generic_drawable_size( surface, context->hdc, &width, &height );
    if (!context->front || context->front->width != width || context->front->height != height)
    {
        if (!(image = generic_create_image( width, height ))) return FALSE;
        generic_present_front( context );
        generic_release_image( context->front );
        context->front = image;
        context->front_loaded = FALSE;
    }
    if (!context->visual->DBflag) return TRUE;

    EnterCriticalSection( &generic_lock );
    image = surface->back;
    if (!image || image->width != width || image->height != height)
    {
        old = image;
        if (!(image = generic_create_image( width, height )))
        {
            LeaveCriticalSection( &generic_lock );
            return FALSE;
        }
        surface->back = image;
    }
    if (context->back != image)
    {
        InterlockedIncrement( &image->ref );
        generic_release_image( context->back );
        context->back = image;
    }
    LeaveCriticalSection( &generic_lock );
    generic_release_image( old );
    return TRUE;
}

static const char *generic_renderer_string( void )
{
    return "GDI Generic";
}

static void generic_clear_index( GLcontext *gl, GLuint index )
{
    ((struct generic_context *)gl->DriverCtx)->clear = index;
}

static void generic_clear_color( GLcontext *gl, GLubyte red, GLubyte green, GLubyte blue, GLubyte alpha )
{
    ((struct generic_context *)gl->DriverCtx)->clear = generic_pack( red, green, blue, alpha );
}

static void generic_clear( GLcontext *gl, GLboolean all, GLint x, GLint y, GLint width, GLint height )
{
    struct generic_context *context = gl->DriverCtx;
    struct generic_image *image = generic_target( context, TRUE );
    GLint right, bottom, column;
    DWORD *row;

    if (all)
    {
        x = y = 0;
        width = image->width;
        height = image->height;
    }
    right = min( x + width, (GLint)image->width );
    bottom = min( y + height, (GLint)image->height );
    x = max( x, 0 );
    for (y = max( y, 0 ); y < bottom; y++)
    {
        row = generic_row( image, y );
        for (column = x; column < right; column++) row[column] = context->clear;
    }
}

static void generic_index( GLcontext *gl, GLuint index )
{
    ((struct generic_context *)gl->DriverCtx)->current = index;
}

static void generic_color( GLcontext *gl, GLubyte red, GLubyte green, GLubyte blue, GLubyte alpha )
{
    ((struct generic_context *)gl->DriverCtx)->current = generic_pack( red, green, blue, alpha );
}

static GLboolean generic_set_buffer( GLcontext *gl, GLenum mode )
{
    struct generic_context *context = gl->DriverCtx;

    if (mode == GL_BACK && !context->visual->DBflag) return GL_FALSE;
    if (mode != GL_BACK && mode != GL_FRONT) return GL_FALSE;
    context->draw_front = mode == GL_FRONT;
    return GL_TRUE;
}

static void generic_get_buffer_size( GLcontext *gl, GLuint *width, GLuint *height )
{
    struct generic_context *context = gl->DriverCtx;

    generic_resize( context );
    assert( context->front );
    *width = context->front->width;
    *height = context->front->height;
    if (!context->back) return;
    *width = min( *width, context->back->width );
    *height = min( *height, context->back->height );
}

static void generic_write_color_span( GLcontext *gl, GLuint n, GLint x, GLint y, const GLubyte red[], const GLubyte green[],
                                      const GLubyte blue[], const GLubyte alpha[], const GLubyte mask[] )
{
    GLuint first, last, i;
    DWORD *row = generic_span( generic_target( gl->DriverCtx, TRUE ), x, y, n, &first, &last );

    for (i = first; i < last; i++)
        if (!mask || mask[i]) row[i - first] = generic_pack( red[i], green[i], blue[i], alpha[i] );
}

static void generic_write_mono_span( GLcontext *gl, GLuint n, GLint x, GLint y, const GLubyte mask[] )
{
    struct generic_context *context = gl->DriverCtx;
    GLuint first, last, i;
    DWORD *row = generic_span( generic_target( context, TRUE ), x, y, n, &first, &last );

    for (i = first; i < last; i++)
        if (!mask || mask[i]) row[i - first] = context->current;
}

static void generic_write_color_pixels( GLcontext *gl, GLuint n, const GLint x[], const GLint y[], const GLubyte red[],
                                        const GLubyte green[], const GLubyte blue[], const GLubyte alpha[], const GLubyte mask[] )
{
    struct generic_image *image = generic_target( gl->DriverCtx, TRUE );
    GLuint i;

    for (i = 0; i < n; i++)
        if ((!mask || mask[i]) && generic_inside( image, x[i], y[i] ))
            generic_row( image, y[i] )[x[i]] = generic_pack( red[i], green[i], blue[i], alpha[i] );
}

static void generic_write_mono_pixels( GLcontext *gl, GLuint n, const GLint x[], const GLint y[], const GLubyte mask[] )
{
    struct generic_context *context = gl->DriverCtx;
    struct generic_image *image = generic_target( context, TRUE );
    GLuint i;

    for (i = 0; i < n; i++)
        if ((!mask || mask[i]) && generic_inside( image, x[i], y[i] )) generic_row( image, y[i] )[x[i]] = context->current;
}

static void generic_write_index_span( GLcontext *gl, GLuint n, GLint x, GLint y, const GLuint index[], const GLubyte mask[] )
{
    GLuint first, last, i;
    DWORD *row = generic_span( generic_target( gl->DriverCtx, TRUE ), x, y, n, &first, &last );

    for (i = first; i < last; i++)
        if (!mask || mask[i]) row[i - first] = index[i];
}

static void generic_write_index_pixels( GLcontext *gl, GLuint n, const GLint x[], const GLint y[], const GLuint index[],
                                        const GLubyte mask[] )
{
    struct generic_image *image = generic_target( gl->DriverCtx, TRUE );
    GLuint i;

    for (i = 0; i < n; i++)
        if ((!mask || mask[i]) && generic_inside( image, x[i], y[i] )) generic_row( image, y[i] )[x[i]] = index[i];
}

static void generic_read_index_span( GLcontext *gl, GLuint n, GLint x, GLint y, GLuint index[] )
{
    GLuint first, last, i;
    const DWORD *row = generic_span( generic_target( gl->DriverCtx, FALSE ), x, y, n, &first, &last );

    for (i = first; i < last; i++) index[i] = row[i - first];
}

static void generic_read_index_pixels( GLcontext *gl, GLuint n, const GLint x[], const GLint y[], GLuint index[],
                                       const GLubyte mask[] )
{
    struct generic_image *image = generic_target( gl->DriverCtx, FALSE );
    GLuint i;

    for (i = 0; i < n; i++)
        if ((!mask || mask[i]) && generic_inside( image, x[i], y[i] )) index[i] = generic_row( image, y[i] )[x[i]];
}

static void generic_unpack( const struct generic_context *context, DWORD pixel, GLubyte *red, GLubyte *green, GLubyte *blue,
                            GLubyte *alpha )
{
    *red = pixel >> 16;
    *green = pixel >> 8;
    *blue = pixel;
    *alpha = context->has_alpha ? pixel >> 24 : 0xff;
}

static void generic_read_color_span( GLcontext *gl, GLuint n, GLint x, GLint y, GLubyte red[], GLubyte green[], GLubyte blue[],
                                     GLubyte alpha[] )
{
    struct generic_context *context = gl->DriverCtx;
    GLuint first, last, i;
    const DWORD *row = generic_span( generic_target( context, FALSE ), x, y, n, &first, &last );

    for (i = first; i < last; i++) generic_unpack( context, row[i - first], &red[i], &green[i], &blue[i], &alpha[i] );
}

static void generic_read_color_pixels( GLcontext *gl, GLuint n, const GLint x[], const GLint y[], GLubyte red[], GLubyte green[],
                                       GLubyte blue[], GLubyte alpha[], const GLubyte mask[] )
{
    struct generic_context *context = gl->DriverCtx;
    struct generic_image *image = generic_target( context, FALSE );
    GLuint i;

    for (i = 0; i < n; i++)
        if ((!mask || mask[i]) && generic_inside( image, x[i], y[i] ))
            generic_unpack( context, generic_row( image, y[i] )[x[i]], &red[i], &green[i], &blue[i], &alpha[i] );
}

static void generic_finish( GLcontext *gl )
{
    generic_present_front( gl->DriverCtx );
}

static void generic_update_state( GLcontext *gl )
{
    gl->Driver.RendererString = generic_renderer_string;
    gl->Driver.UpdateState = generic_update_state;
    gl->Driver.ClearIndex = generic_clear_index;
    gl->Driver.ClearColor = generic_clear_color;
    gl->Driver.Clear = generic_clear;
    gl->Driver.Index = generic_index;
    gl->Driver.Color = generic_color;
    gl->Driver.SetBuffer = generic_set_buffer;
    gl->Driver.GetBufferSize = generic_get_buffer_size;
    gl->Driver.WriteColorSpan = generic_write_color_span;
    gl->Driver.WriteMonocolorSpan = generic_write_mono_span;
    gl->Driver.WriteColorPixels = generic_write_color_pixels;
    gl->Driver.WriteMonocolorPixels = generic_write_mono_pixels;
    gl->Driver.WriteIndexSpan = generic_write_index_span;
    gl->Driver.WriteMonoindexSpan = generic_write_mono_span;
    gl->Driver.WriteIndexPixels = generic_write_index_pixels;
    gl->Driver.WriteMonoindexPixels = generic_write_mono_pixels;
    gl->Driver.ReadIndexSpan = generic_read_index_span;
    gl->Driver.ReadColorSpan = generic_read_color_span;
    gl->Driver.ReadIndexPixels = generic_read_index_pixels;
    gl->Driver.ReadColorPixels = generic_read_color_pixels;
    gl->Driver.Finish = generic_finish;
    gl->Driver.Flush = generic_finish;
}

static const GLubyte *generic_get_string( GLcontext *gl, GLenum name )
{
    if (name == GL_VENDOR) return (const GLubyte *)"Microsoft Corporation";
    if (name == GL_RENDERER) return (const GLubyte *)"GDI Generic";
    return gl_GetString( gl, name );
}

/* TODO: limit the next buffer swap to the hinted rectangles */
static void WINAPI generic_add_swap_hint_rect( GLint x, GLint y, GLsizei width, GLsizei height )
{
}

extern void APIENTRY _mesa_ColorTableEXT( GLenum, GLenum, GLsizei, GLenum, GLenum, const GLvoid * );
extern void APIENTRY _mesa_ColorSubTableEXT( GLenum, GLsizei, GLsizei, GLenum, GLenum, const GLvoid * );
extern void APIENTRY _mesa_GetColorTableEXT( GLenum, GLenum, GLenum, GLvoid * );
extern void APIENTRY _mesa_GetColorTableParameterivEXT( GLenum, GLenum, GLint * );
extern void APIENTRY _mesa_GetColorTableParameterfvEXT( GLenum, GLenum, GLfloat * );

static const struct
{
    const char *name;
    PROC proc;
} generic_procs[] =
{
    { "glAddSwapHintRectWIN", (PROC)generic_add_swap_hint_rect },
    { "glColorSubTableEXT", (PROC)_mesa_ColorSubTableEXT },
    { "glColorTableEXT", (PROC)_mesa_ColorTableEXT },
    { "glGetColorTableEXT", (PROC)_mesa_GetColorTableEXT },
    { "glGetColorTableParameterfvEXT", (PROC)_mesa_GetColorTableParameterfvEXT },
    { "glGetColorTableParameterivEXT", (PROC)_mesa_GetColorTableParameterivEXT },
};

#define USE_GL_FUNC(name, prototype, arguments, offset, stack) extern void APIENTRY _mesa_##name prototype;
#define USE_GL_FUNC_RET(name, type, prototype, arguments, offset, stack) extern type APIENTRY _mesa_##name prototype;
#include "../rpi5vc4ogl/glfuncs.h"
#undef USE_GL_FUNC
#undef USE_GL_FUNC_RET

static const struct
{
    int count;
    PROC entries[OPENGL_VERSION_110_ENTRIES];
} generic_table =
{
    OPENGL_VERSION_110_ENTRIES,
    {
#define USE_GL_FUNC(name, prototype, arguments, offset, stack) (PROC)_mesa_##name,
#define USE_GL_FUNC_RET(name, type, prototype, arguments, offset, stack) (PROC)_mesa_##name,
#include "../rpi5vc4ogl/glfuncs.h"
#undef USE_GL_FUNC
#undef USE_GL_FUNC_RET
    }
};

C_ASSERT( sizeof(generic_table) == sizeof(GLCLTPROCTABLE) );
C_ASSERT( FIELD_OFFSET(GLCLTPROCTABLE, glDispatchTable) == sizeof(PROC) );

static void generic_leave_drawable( struct generic_context *context )
{
    if (context->surface) generic_present_front( context );
    generic_release_image( context->front );
    generic_release_image( context->back );
    context->front = context->back = NULL;
    context->front_loaded = FALSE;
    context->surface = NULL;
}

DHGLRC WINAPI generic_create_context( HDC hdc )
{
    struct generic_surface *surface = generic_get_surface( hdc, FALSE );
    struct generic_context *context;
    PIXELFORMATDESCRIPTOR descr;
    BOOL indexed;

    if (!surface || !surface->format)
    {
        SetLastError( ERROR_INVALID_PIXEL_FORMAT );
        return 0;
    }
    if (!(context = calloc( 1, sizeof(*context) ))) return 0;

    generic_describe( surface->format, generic_screen_bits(), &descr );
    indexed = descr.iPixelType == PFD_TYPE_COLORINDEX;
    context->format = surface->format;
    context->has_alpha = descr.cAlphaBits != 0;
    context->draw_front = !(descr.dwFlags & PFD_DOUBLEBUFFER);
    context->visual = gl_create_visual( !indexed, GL_FALSE, !context->draw_front, descr.cDepthBits, descr.cStencilBits,
                                        descr.cAccumBits ? 16 : 0, indexed ? min( descr.cColorBits, 8 ) : 0,
                                        255.0f, 255.0f, 255.0f, 255.0f,
                                        descr.cRedBits, descr.cGreenBits, descr.cBlueBits, descr.cAlphaBits );
    if (context->visual) context->framebuffer = gl_create_framebuffer( context->visual );
    if (context->framebuffer) context->gl = gl_create_context( context->visual, NULL, context );
    if (!context->gl)
    {
        if (context->framebuffer) gl_destroy_framebuffer( context->framebuffer );
        if (context->visual) gl_destroy_visual( context->visual );
        free( context );
        SetLastError( ERROR_NOT_ENOUGH_MEMORY );
        return 0;
    }
    context->gl->API.GetString = generic_get_string;
    generic_update_state( context->gl );
    return (DHGLRC)context;
}

DHGLRC WINAPI generic_create_layer_context( HDC hdc, int plane )
{
    return plane ? 0 : generic_create_context( hdc );
}

BOOL WINAPI generic_release_context( DHGLRC handle )
{
    struct generic_context *context = (struct generic_context *)handle;

    if (generic_current() != context) return FALSE;
    generic_leave_drawable( context );
    NtCurrentTeb()->glContext = NULL;
    return TRUE;
}

BOOL WINAPI generic_delete_context( DHGLRC handle )
{
    struct generic_context *context = (struct generic_context *)handle;

    if (generic_current() == context) generic_release_context( handle );
    assert( !context->surface );
    gl_destroy_context( context->gl );
    gl_destroy_framebuffer( context->framebuffer );
    gl_destroy_visual( context->visual );
    free( context );
    return TRUE;
}

BOOL WINAPI generic_copy_context( DHGLRC source, DHGLRC target, UINT mask )
{
    gl_copy_context( ((struct generic_context *)source)->gl, ((struct generic_context *)target)->gl, mask );
    return TRUE;
}

BOOL WINAPI generic_share_lists( DHGLRC source, DHGLRC target )
{
    return gl_share_lists( ((struct generic_context *)source)->gl, ((struct generic_context *)target)->gl );
}

const GLCLTPROCTABLE *WINAPI generic_set_context( HDC hdc, DHGLRC handle, PFN_SETPROCTABLE set_table )
{
    struct generic_context *context = (struct generic_context *)handle;
    struct generic_surface *surface = generic_get_surface( hdc, FALSE );

    if (!surface || surface->format != context->format)
    {
        SetLastError( ERROR_INVALID_PIXEL_FORMAT );
        return NULL;
    }
    if (context->surface != surface) generic_leave_drawable( context );
    context->hdc = hdc;
    context->surface = surface;
    if (!generic_resize( context ))
    {
        generic_leave_drawable( context );
        SetLastError( ERROR_NOT_ENOUGH_MEMORY );
        return NULL;
    }
    NtCurrentTeb()->glContext = context;
    gl_make_current( context->gl, context->framebuffer );
    if (!context->gl->Viewport.Width && !context->gl->Viewport.Height)
    {
        gl_Viewport( context->gl, 0, 0, context->front->width, context->front->height );
        gl_Scissor( context->gl, 0, 0, context->front->width, context->front->height );
    }
    else gl_ResizeBuffersMESA( context->gl );
    return (const GLCLTPROCTABLE *)&generic_table;
}

int WINAPI generic_describe_pixel_format( HDC hdc, int format, UINT size, PIXELFORMATDESCRIPTOR *descr )
{
    PIXELFORMATDESCRIPTOR full;

    if (!descr) return GENERIC_FORMAT_COUNT;
    if (format < 1 || format > GENERIC_FORMAT_COUNT) return 0;
    generic_describe( format, generic_screen_bits(), &full );
    memcpy( descr, &full, min( size, sizeof(full) ) );
    return GENERIC_FORMAT_COUNT;
}

BOOL WINAPI generic_set_pixel_format( HDC hdc, int format )
{
    struct generic_surface *surface;
    PIXELFORMATDESCRIPTOR descr;

    if (!generic_describe_pixel_format( hdc, format, sizeof(descr), &descr )) return FALSE;
    if (!(surface = generic_get_surface( hdc, TRUE ))) return FALSE;
    if (!(descr.dwFlags & (surface->window ? PFD_DRAW_TO_WINDOW : PFD_DRAW_TO_BITMAP)))
    {
        SetLastError( ERROR_INVALID_PIXEL_FORMAT );
        return FALSE;
    }
    surface->format = format;
    surface->indexed = descr.iPixelType == PFD_TYPE_COLORINDEX;
    return TRUE;
}

BOOL WINAPI generic_swap_buffers( HDC hdc )
{
    struct generic_surface *surface = generic_get_surface( hdc, FALSE );
    struct generic_context *context = generic_current();
    struct generic_image *image;
    BOOL ret;

    if (!surface) return FALSE;
    if (context && context->surface == surface) generic_present_front( context );
    EnterCriticalSection( &generic_lock );
    if ((image = surface->back)) InterlockedIncrement( &image->ref );
    LeaveCriticalSection( &generic_lock );
    if (!image) return TRUE;
    ret = generic_blt_image( surface, hdc, image );
    generic_release_image( image );
    if (context && context->surface == surface) context->front_loaded = FALSE;
    return ret;
}

BOOL WINAPI generic_swap_layer_buffers( HDC hdc, UINT planes )
{
    return (planes & WGL_SWAP_MAIN_PLANE) ? generic_swap_buffers( hdc ) : TRUE;
}

PROC WINAPI generic_get_proc_address( LPCSTR name )
{
    size_t i;

    for (i = 0; i < ARRAYSIZE(generic_procs); i++)
        if (!strcmp( generic_procs[i].name, name )) return generic_procs[i].proc;
    return NULL;
}

BOOL WINAPI generic_describe_layer_plane( HDC hdc, int format, int plane, UINT size, LPLAYERPLANEDESCRIPTOR descr )
{
    return FALSE;
}

int WINAPI generic_get_layer_palette_entries( HDC hdc, int plane, int start, int count, COLORREF *colors )
{
    return 0;
}

int WINAPI generic_set_layer_palette_entries( HDC hdc, int plane, int start, int count, const COLORREF *colors )
{
    return 0;
}

BOOL WINAPI generic_realize_layer_palette( HDC hdc, int plane, BOOL realize )
{
    return FALSE;
}
