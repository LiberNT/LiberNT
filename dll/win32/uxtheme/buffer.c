/*
 * uxtheme Double-buffered Drawing API
 *
 * Copyright (C) 2008 Reece H. Dunn
 * Copyright 2017 Nikolay Sivov for CodeWeavers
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

#include <stdlib.h>
#include <stdarg.h>
#include <assert.h>

#include "windef.h"
#include "winbase.h"
#include "winuser.h"
#include "wingdi.h"
#include "vfwmsgs.h"
#include "uxtheme.h"

#include "wine/debug.h"
#include "wine/list.h"

WINE_DEFAULT_DEBUG_CHANNEL(uxtheme);

struct paintbuffer
{
    HDC targetdc;
    HDC memorydc;
    HBITMAP bitmap;
    RECT rect;
    void *bits;
#ifdef __LIBERNT__
    BP_BUFFERFORMAT format;
    RECT exclude;
    BLENDFUNCTION blend;
    BOOL has_blend;
#endif
};

static void free_paintbuffer(struct paintbuffer *buffer)
{
    DeleteObject(buffer->bitmap);
    DeleteDC(buffer->memorydc);
    free(buffer);
}

static struct paintbuffer *get_buffer_obj(HPAINTBUFFER handle)
{
    return handle;
}

#ifdef __LIBERNT__
static void clip_to_window(struct paintbuffer *buffer, DWORD flags)
{
    HWND window = WindowFromDC(buffer->targetdc);
    POINT origin = { 0, 0 }, offset = { 0, 0 };
    RECT rect;
    HRGN region;

    if (!window || (flags & BPPF_NOCLIP) || (GetLayout(buffer->targetdc) & LAYOUT_RTL))
        return;

    if (flags & BPPF_NONCLIENT)
    {
        GetWindowRect(window, &rect);
        origin.x = rect.left;
        origin.y = rect.top;
    }
    else
        ClientToScreen(window, &origin);
    LPtoDP(buffer->targetdc, &offset, 1);

    region = CreateRectRgn(0, 0, 0, 0);
    if (GetRandomRgn(buffer->targetdc, region, SYSRGN) == 1)
    {
        OffsetRgn(region, -origin.x - offset.x - buffer->rect.left, -origin.y - offset.y - buffer->rect.top);
        SelectClipRgn(buffer->memorydc, region);
    }
    DeleteObject(region);
}
#endif

/***********************************************************************
 *      BufferedPaintInit                                  (UXTHEME.@)
 */
HRESULT WINAPI BufferedPaintInit(VOID)
{
    FIXME("Stub ()\n");
    return S_OK;
}

/***********************************************************************
 *      BufferedPaintUnInit                                (UXTHEME.@)
 */
HRESULT WINAPI BufferedPaintUnInit(VOID)
{
    FIXME("Stub ()\n");
    return S_OK;
}

/***********************************************************************
 *      BeginBufferedPaint                                 (UXTHEME.@)
 */
HPAINTBUFFER WINAPI BeginBufferedPaint(HDC targetdc, const RECT *rect,
        BP_BUFFERFORMAT format, BP_PAINTPARAMS *params, HDC *retdc)
{
    char bmibuf[FIELD_OFFSET(BITMAPINFO, bmiColors) + 256 * sizeof(RGBQUAD)];
    BITMAPINFO *bmi = (BITMAPINFO *)bmibuf;
    struct paintbuffer *buffer;

    TRACE("(%p %s %d %p %p)\n", targetdc, wine_dbgstr_rect(rect), format,
          params, retdc);

    if (retdc)
        *retdc = NULL;

    if (!targetdc || IsRectEmpty(rect))
        return NULL;

#ifdef __LIBERNT__
    if (params && (params->cbSize != sizeof(*params) ||
                   (params->prcExclude && IsRectEmpty(params->prcExclude))))
        return NULL;
#else
    if (params)
        FIXME("painting parameters are ignored\n");
#endif

    buffer = malloc(sizeof(*buffer));
#ifdef __LIBERNT__
    if (!buffer)
        RaiseException(STATUS_NO_MEMORY, EXCEPTION_NONCONTINUABLE, 0, NULL);
#endif
    buffer->targetdc = targetdc;
    buffer->rect = *rect;
#ifdef __LIBERNT__
    buffer->format = format;
    if (params && params->prcExclude)
        buffer->exclude = *params->prcExclude;
    else
        SetRectEmpty(&buffer->exclude);
    buffer->has_blend = params && params->pBlendFunction;
    if (buffer->has_blend)
        buffer->blend = *params->pBlendFunction;
#endif
    buffer->memorydc = CreateCompatibleDC(targetdc);

    switch (format)
    {
    case BPBF_COMPATIBLEBITMAP:
        buffer->bitmap = CreateCompatibleBitmap(targetdc, rect->right - rect->left, rect->bottom - rect->top);
        buffer->bits = NULL;
        break;
    case BPBF_DIB:
    case BPBF_TOPDOWNDIB:
    case BPBF_TOPDOWNMONODIB:
        /* create DIB section */
        memset(bmi, 0, sizeof(bmibuf));
        bmi->bmiHeader.biSize = sizeof(bmi->bmiHeader);
        bmi->bmiHeader.biHeight = format == BPBF_DIB ? rect->bottom - rect->top :
                -(rect->bottom - rect->top);
        bmi->bmiHeader.biWidth = rect->right - rect->left;
        bmi->bmiHeader.biBitCount = format == BPBF_TOPDOWNMONODIB ? 1 : 32;
        bmi->bmiHeader.biPlanes = 1;
        bmi->bmiHeader.biCompression = BI_RGB;
#ifdef __LIBERNT__
        if (format == BPBF_TOPDOWNMONODIB)
            bmi->bmiColors[0].rgbRed = bmi->bmiColors[0].rgbGreen = bmi->bmiColors[0].rgbBlue = 0xff;
#endif
        buffer->bitmap = CreateDIBSection(buffer->memorydc, bmi, DIB_RGB_COLORS, &buffer->bits, NULL, 0);
        break;
    default:
        WARN("Unknown buffer format %d\n", format);
        buffer->bitmap = NULL;
        free_paintbuffer(buffer);
        return NULL;
    }

    if (!buffer->bitmap)
    {
        WARN("Failed to create buffer bitmap\n");
        free_paintbuffer(buffer);
        return NULL;
    }

    /* a mirrored DC maps its coordinates with the width of its bitmap */
    DeleteObject(SelectObject(buffer->memorydc, buffer->bitmap));
    SetWindowOrgEx(buffer->memorydc, rect->left, rect->top, NULL);
#ifdef __LIBERNT__
    clip_to_window(buffer, params ? params->dwFlags : 0);
#else
    IntersectClipRect(buffer->memorydc, rect->left, rect->top, rect->right, rect->bottom);
#endif

    *retdc = buffer->memorydc;

    return (HPAINTBUFFER)buffer;
}

/***********************************************************************
 *      EndBufferedPaint                                   (UXTHEME.@)
 */
HRESULT WINAPI EndBufferedPaint(HPAINTBUFFER bufferhandle, BOOL update)
{
    struct paintbuffer *buffer = get_buffer_obj(bufferhandle);
#ifdef __LIBERNT__
    int saved = 0, width, height;
    BOOL drawn;
#endif

    TRACE("(%p %d)\n", bufferhandle, update);

    if (!buffer)
        return E_INVALIDARG;

    if (update)
    {
#ifdef __LIBERNT__
        width = buffer->rect.right - buffer->rect.left;
        height = buffer->rect.bottom - buffer->rect.top;
        if (!IsRectEmpty(&buffer->exclude) &&
            (!(saved = SaveDC(buffer->targetdc)) ||
             ExcludeClipRect(buffer->targetdc, buffer->exclude.left, buffer->exclude.top,
                             buffer->exclude.right, buffer->exclude.bottom) == ERROR))
            drawn = FALSE;
        else if (buffer->has_blend)
            drawn = GdiAlphaBlend(buffer->targetdc, buffer->rect.left, buffer->rect.top, width, height,
                                  buffer->memorydc, buffer->rect.left, buffer->rect.top, width, height,
                                  buffer->blend);
        else
            drawn = BitBlt(buffer->targetdc, buffer->rect.left, buffer->rect.top, width, height,
                           buffer->memorydc, buffer->rect.left, buffer->rect.top, SRCCOPY);
        if (!drawn)
            WARN("Failed to update the target\n");
        if (saved)
            RestoreDC(buffer->targetdc, saved);
#else
        if (!BitBlt(buffer->targetdc, buffer->rect.left, buffer->rect.top,
                buffer->rect.right - buffer->rect.left, buffer->rect.bottom - buffer->rect.top,
                buffer->memorydc, buffer->rect.left, buffer->rect.top, SRCCOPY))
        {
            WARN("BitBlt() failed\n");
        }
#endif
    }

    free_paintbuffer(buffer);
    return S_OK;
}

/***********************************************************************
 *      BufferedPaintClear                                 (UXTHEME.@)
 */
HRESULT WINAPI BufferedPaintClear(HPAINTBUFFER hBufferedPaint, const RECT *prc)
{
    struct paintbuffer *buffer = get_buffer_obj(hBufferedPaint);
    RECT rc;

    TRACE("(%p %s)\n", hBufferedPaint, wine_dbgstr_rect(prc));

    if (!buffer)
        return E_FAIL;

    if (!prc || !IntersectRect(&rc, prc, &buffer->rect))
        rc = buffer->rect;

    PatBlt(buffer->memorydc, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, BLACKNESS);
    return S_OK;
}

/***********************************************************************
 *      BufferedPaintSetAlpha                              (UXTHEME.@)
 */
HRESULT WINAPI BufferedPaintSetAlpha(HPAINTBUFFER hBufferedPaint, const RECT *prc, BYTE alpha)
{
    struct paintbuffer *buffer = get_buffer_obj(hBufferedPaint);
    DIBSECTION ds;
    RECT rc;
    LONG y, x, row;
    BYTE *line;

    TRACE("(%p %s %u)\n", hBufferedPaint, wine_dbgstr_rect(prc), alpha);

    if (!buffer)
        return E_FAIL;

    if (!buffer->bits || GetObjectW(buffer->bitmap, sizeof(ds), &ds) != sizeof(ds) || ds.dsBm.bmBitsPixel != 32)
        return E_FAIL;

    if (!prc || !IntersectRect(&rc, prc, &buffer->rect))
        rc = buffer->rect;

    OffsetRect(&rc, -buffer->rect.left, -buffer->rect.top);
    for (y = rc.top; y < rc.bottom; y++)
    {
#ifdef __LIBERNT__
        row = buffer->format == BPBF_DIB ? ds.dsBm.bmHeight - 1 - y : y;
#else
        row = ds.dsBmih.biHeight < 0 ? y : ds.dsBm.bmHeight - 1 - y;
#endif
        line = (BYTE *)buffer->bits + row * ds.dsBm.bmWidthBytes;
        for (x = rc.left; x < rc.right; x++)
            line[x * 4 + 3] = alpha;
    }
    return S_OK;
}

/***********************************************************************
 *      GetBufferedPaintBits                               (UXTHEME.@)
 */
HRESULT WINAPI GetBufferedPaintBits(HPAINTBUFFER bufferhandle, RGBQUAD **bits, int *width)
{
    struct paintbuffer *buffer = get_buffer_obj(bufferhandle);

    TRACE("(%p %p %p)\n", buffer, bits, width);

    if (!bits || !width)
        return E_POINTER;

    if (!buffer || !buffer->bits)
        return E_FAIL;

    *bits = buffer->bits;
    *width = buffer->rect.right - buffer->rect.left;

    return S_OK;
}

/***********************************************************************
 *      GetBufferedPaintDC                                 (UXTHEME.@)
 */
HDC WINAPI GetBufferedPaintDC(HPAINTBUFFER bufferhandle)
{
    struct paintbuffer *buffer = get_buffer_obj(bufferhandle);

    TRACE("(%p)\n", buffer);

    return buffer ? buffer->memorydc : NULL;
}

/***********************************************************************
 *      GetBufferedPaintTargetDC                           (UXTHEME.@)
 */
HDC WINAPI GetBufferedPaintTargetDC(HPAINTBUFFER bufferhandle)
{
    struct paintbuffer *buffer = get_buffer_obj(bufferhandle);

    TRACE("(%p)\n", buffer);

    return buffer ? buffer->targetdc : NULL;
}

/***********************************************************************
 *      GetBufferedPaintTargetRect                         (UXTHEME.@)
 */
HRESULT WINAPI GetBufferedPaintTargetRect(HPAINTBUFFER bufferhandle, RECT *rect)
{
    struct paintbuffer *buffer = get_buffer_obj(bufferhandle);

    TRACE("(%p %p)\n", buffer, rect);

    if (!rect)
        return E_POINTER;

    if (!buffer)
        return E_FAIL;

    *rect = buffer->rect;
    return S_OK;
}

#ifdef __LIBERNT__
enum animbuffer_state
{
    ANIMBUFFER_FREE,
    ANIMBUFFER_PAINTING,
    ANIMBUFFER_RUNNING,
};

struct animbuffer
{
    struct list entry;
    DWORD thread;
    enum animbuffer_state state;
    HWND hwnd;
    HDC targetdc;
    RECT rect;
    RECT exclude;
    BP_BUFFERFORMAT format;
    BOOL nonclient;
    BP_ANIMATIONPARAMS params;
    BP_ANIMATIONPARAMS pending;
    struct paintbuffer *from;
    struct paintbuffer *to;
    DWORD start;
    SIZE window;
    BOOL updating;
    BOOL rendering;
    BOOL timer;
};

#define ANIMBUFFER_TIMER_INTERVAL 50

/* TODO: running animation buffers of a window destroyed before its timer ends are not pruned */
static struct list animbuffers = LIST_INIT(animbuffers);
static CRITICAL_SECTION animbuffers_cs;
static CRITICAL_SECTION_DEBUG animbuffers_cs_debug =
{
    0, 0, &animbuffers_cs,
    { &animbuffers_cs_debug.ProcessLocksList, &animbuffers_cs_debug.ProcessLocksList },
      0, 0, { (DWORD_PTR)(__FILE__ ": animbuffers_cs") }
};
static CRITICAL_SECTION animbuffers_cs = { &animbuffers_cs_debug, -1, 0, 0, 0, 0 };

static struct paintbuffer *create_animation_paintbuffer(HDC targetdc, const RECT *rect,
                                                        BP_BUFFERFORMAT format, DWORD flags)
{
    struct paintbuffer *buffer;
    HDC memorydc;

    buffer = get_buffer_obj(BeginBufferedPaint(targetdc, rect, format, NULL, &memorydc));
    if (buffer && (flags & BPPF_ERASE))
        BufferedPaintClear((HPAINTBUFFER)buffer, NULL);
    return buffer;
}

static struct animbuffer *find_animbuffer(const struct animbuffer *handle)
{
    struct animbuffer *buffer, *found = NULL;
    DWORD thread = GetCurrentThreadId();

    EnterCriticalSection(&animbuffers_cs);
    LIST_FOR_EACH_ENTRY(buffer, &animbuffers, struct animbuffer, entry)
    {
        if (buffer == handle && buffer->thread == thread)
        {
            found = buffer;
            break;
        }
    }
    LeaveCriticalSection(&animbuffers_cs);
    return found;
}

static struct animbuffer *find_running_animbuffer(HWND hwnd, BOOL rendering)
{
    struct animbuffer *buffer, *found = NULL;
    DWORD thread = GetCurrentThreadId();

    EnterCriticalSection(&animbuffers_cs);
    LIST_FOR_EACH_ENTRY(buffer, &animbuffers, struct animbuffer, entry)
    {
        if (buffer->thread == thread && buffer->state == ANIMBUFFER_RUNNING &&
            buffer->hwnd == hwnd && (!rendering || buffer->rendering))
        {
            found = buffer;
            break;
        }
    }
    LeaveCriticalSection(&animbuffers_cs);
    return found;
}

static struct animbuffer *find_conflicting_animbuffer(HWND hwnd, const RECT *rect)
{
    struct animbuffer *buffer, *found = NULL;
    DWORD thread = GetCurrentThreadId();
    RECT overlap;

    EnterCriticalSection(&animbuffers_cs);
    LIST_FOR_EACH_ENTRY(buffer, &animbuffers, struct animbuffer, entry)
    {
        if (buffer->thread == thread && buffer->state == ANIMBUFFER_RUNNING &&
            buffer->hwnd == hwnd && !EqualRect(rect, &buffer->rect) &&
            IntersectRect(&overlap, rect, &buffer->rect))
        {
            found = buffer;
            break;
        }
    }
    LeaveCriticalSection(&animbuffers_cs);
    return found;
}

static struct animbuffer *find_updatable_animbuffer(HWND hwnd, const RECT *rect, const RECT *exclude,
                                                    BP_BUFFERFORMAT format,
                                                    const BP_ANIMATIONPARAMS *params)
{
    struct animbuffer *buffer, *found = NULL;
    DWORD thread = GetCurrentThreadId();

    if (!hwnd)
        return NULL;

    EnterCriticalSection(&animbuffers_cs);
    LIST_FOR_EACH_ENTRY(buffer, &animbuffers, struct animbuffer, entry)
    {
        if (buffer->thread == thread && buffer->state == ANIMBUFFER_RUNNING &&
            buffer->format == format && buffer->hwnd == hwnd &&
            EqualRect(rect, &buffer->rect) && EqualRect(exclude, &buffer->exclude) &&
            !(params->dwFlags & 1) == !buffer->nonclient)
        {
            found = buffer;
            break;
        }
    }
    LeaveCriticalSection(&animbuffers_cs);
    return found;
}

static void free_animbuffer(struct animbuffer *buffer)
{
    assert(buffer->state == ANIMBUFFER_FREE);
    assert(!buffer->timer);

    EnterCriticalSection(&animbuffers_cs);
    list_remove(&buffer->entry);
    LeaveCriticalSection(&animbuffers_cs);

    if (buffer->from)
        free_paintbuffer(buffer->from);
    if (buffer->to)
        free_paintbuffer(buffer->to);
    free(buffer);
}

static int clip_animbuffer_target(const struct animbuffer *buffer, HDC hdc)
{
    int saved = SaveDC(hdc);

    IntersectClipRect(hdc, buffer->rect.left, buffer->rect.top, buffer->rect.right, buffer->rect.bottom);
    if (!IsRectEmpty(&buffer->exclude))
        ExcludeClipRect(hdc, buffer->exclude.left, buffer->exclude.top,
                        buffer->exclude.right, buffer->exclude.bottom);
    return saved;
}

static void copy_paintbuffer(const struct animbuffer *buffer, HDC hdc, const struct paintbuffer *source)
{
    BitBlt(hdc, buffer->rect.left, buffer->rect.top,
           buffer->rect.right - buffer->rect.left, buffer->rect.bottom - buffer->rect.top,
           source->memorydc, buffer->rect.left, buffer->rect.top, SRCCOPY);
}

static BOOL fade_paintbuffer(const struct animbuffer *buffer, HDC hdc, const struct paintbuffer *source,
                             DWORD elapsed)
{
    BLENDFUNCTION blend = { AC_SRC_OVER, 0, 0, 0 };
    DWORD duration = buffer->params.dwDuration;

    if (!hdc || !source || !duration)
        return FALSE;

    blend.SourceConstantAlpha = (BYTE)(min(elapsed, duration) * 255 / duration);
    return GdiAlphaBlend(hdc, buffer->rect.left, buffer->rect.top,
                         buffer->rect.right - buffer->rect.left, buffer->rect.bottom - buffer->rect.top,
                         source->memorydc, buffer->rect.left, buffer->rect.top,
                         buffer->rect.right - buffer->rect.left, buffer->rect.bottom - buffer->rect.top,
                         blend);
}

static void get_animbuffer_window_size(HWND hwnd, SIZE *size)
{
    RECT rc;

    GetWindowRect(hwnd, &rc);
    size->cx = rc.right - rc.left;
    size->cy = rc.bottom - rc.top;
}

static BOOL animbuffer_window_size_matches(const struct animbuffer *buffer)
{
    SIZE size;

    if (!IsWindow(buffer->hwnd))
        return FALSE;

    get_animbuffer_window_size(buffer->hwnd, &size);
    return size.cx == buffer->window.cx && size.cy == buffer->window.cy;
}

static void redraw_animbuffer_target(struct animbuffer *buffer)
{
    UINT flags = RDW_INVALIDATE | RDW_UPDATENOW;
    HRGN region, exclude;
    RECT rc;

    region = CreateRectRgnIndirect(&buffer->rect);
    if (!region)
        return;

    if (!IsRectEmpty(&buffer->exclude))
    {
        exclude = CreateRectRgnIndirect(&buffer->exclude);
        if (exclude)
        {
            CombineRgn(region, region, exclude, RGN_DIFF);
            DeleteObject(exclude);
        }
    }

    if (buffer->nonclient)
    {
        GetWindowRect(buffer->hwnd, &rc);
        MapWindowPoints(NULL, buffer->hwnd, (POINT *)&rc, 2);
        OffsetRgn(region, rc.left, rc.top);
        flags |= RDW_FRAME;
    }

    buffer->rendering = TRUE;
    RedrawWindow(buffer->hwnd, NULL, region, flags);
    buffer->rendering = FALSE;
    DeleteObject(region);
}

static void CALLBACK animbuffer_timer_proc(HWND hwnd, UINT message, UINT_PTR id, DWORD time);

static void destroy_animbuffer_animation(struct animbuffer *buffer)
{
    if (!buffer->timer)
        return;

    KillTimer(buffer->hwnd, (UINT_PTR)buffer);
    buffer->timer = FALSE;
}

static HRESULT create_animbuffer_animation(struct animbuffer *buffer)
{
    assert(!buffer->timer);

    if (!buffer->hwnd || buffer->params.dwDuration == 0 ||
        (buffer->params.style != BPAS_LINEAR && buffer->params.style != BPAS_CUBIC &&
         buffer->params.style != BPAS_SINE))
        return E_FAIL;

    /* TODO: BPAS_CUBIC and BPAS_SINE fade with the linear curve */
    buffer->start = GetTickCount();
    if (!SetTimer(buffer->hwnd, (UINT_PTR)buffer, ANIMBUFFER_TIMER_INTERVAL, animbuffer_timer_proc))
        return E_FAIL;

    buffer->timer = TRUE;
    return S_OK;
}

static HRESULT start_animbuffer_animation(struct animbuffer *buffer)
{
    HRESULT hr;

    assert(buffer->state == ANIMBUFFER_PAINTING);

    buffer->rendering = FALSE;
    if (buffer->hwnd)
    {
        get_animbuffer_window_size(buffer->hwnd, &buffer->window);
        hr = create_animbuffer_animation(buffer);
        if (SUCCEEDED(hr))
        {
            buffer->state = ANIMBUFFER_RUNNING;
            return hr;
        }
    }
    else
    {
        hr = E_FAIL;
    }

    buffer->hwnd = NULL;
    buffer->state = ANIMBUFFER_FREE;
    return hr;
}

static void end_animbuffer_animation(struct animbuffer *buffer)
{
    assert(buffer->state == ANIMBUFFER_RUNNING);

    buffer->start = 0;
    redraw_animbuffer_target(buffer);
    destroy_animbuffer_animation(buffer);
    buffer->hwnd = NULL;
    buffer->rendering = FALSE;
    buffer->state = ANIMBUFFER_FREE;
}

static HRESULT update_animbuffer_animation(struct animbuffer *buffer)
{
    HRESULT hr = S_OK;

    assert(buffer->state == ANIMBUFFER_PAINTING);

    get_animbuffer_window_size(buffer->hwnd, &buffer->window);
    if (buffer->pending.style != BPAS_NONE && buffer->pending.dwDuration != 0)
    {
        destroy_animbuffer_animation(buffer);
        buffer->params = buffer->pending;
        hr = create_animbuffer_animation(buffer);
    }
    buffer->state = ANIMBUFFER_RUNNING;
    return hr;
}

static void paint_animbuffer_immediate(const struct animbuffer *buffer, const struct paintbuffer *source)
{
    int saved;

    if (!buffer->targetdc || !source)
        return;

    saved = clip_animbuffer_target(buffer, buffer->targetdc);
    copy_paintbuffer(buffer, buffer->targetdc, source);
    RestoreDC(buffer->targetdc, saved);
}

static void paint_animbuffer_frame(const struct animbuffer *buffer, HDC hdc, DWORD elapsed)
{
    int saved;

    if (buffer->state != ANIMBUFFER_RUNNING || !buffer->hwnd || !buffer->timer ||
        !buffer->from || !buffer->to || !animbuffer_window_size_matches(buffer))
        return;

    saved = clip_animbuffer_target(buffer, hdc);
    copy_paintbuffer(buffer, hdc, buffer->from);
    fade_paintbuffer(buffer, hdc, buffer->to, elapsed);
    RestoreDC(hdc, saved);
}

static void CALLBACK animbuffer_timer_proc(HWND hwnd, UINT message, UINT_PTR id, DWORD time)
{
    struct animbuffer *buffer = find_animbuffer((const struct animbuffer *)id);

    if (!buffer || buffer->state != ANIMBUFFER_RUNNING)
    {
        KillTimer(hwnd, id);
        return;
    }

    if (GetTickCount() - buffer->start < buffer->params.dwDuration &&
        animbuffer_window_size_matches(buffer))
    {
        redraw_animbuffer_target(buffer);
        return;
    }

    end_animbuffer_animation(buffer);
    free_animbuffer(buffer);
}
#endif

/***********************************************************************
 *      BeginBufferedAnimation                             (UXTHEME.@)
 */
HANIMATIONBUFFER WINAPI BeginBufferedAnimation(HWND hwnd, HDC hdcTarget, const RECT *rcTarget,
                                               BP_BUFFERFORMAT dwFormat, BP_PAINTPARAMS *pPaintParams,
                                               BP_ANIMATIONPARAMS *pAnimationParams, HDC *phdcFrom,
                                               HDC *phdcTo)
{
#ifdef __LIBERNT__
    struct animbuffer *buffer, *conflict;
    DWORD flags;
    RECT exclude;

    TRACE("(%p %p %s %u %p %p %p %p)\n", hwnd, hdcTarget, wine_dbgstr_rect(rcTarget), dwFormat,
          pPaintParams, pAnimationParams, phdcFrom, phdcTo);

    if (phdcFrom)
        *phdcFrom = NULL;
    if (phdcTo)
        *phdcTo = NULL;
    if (!phdcFrom || !phdcTo || !pAnimationParams)
        return NULL;

    if ((pPaintParams && pPaintParams->cbSize != sizeof(*pPaintParams)) ||
        pAnimationParams->cbSize != sizeof(*pAnimationParams) ||
        !hdcTarget || !rcTarget || IsRectEmpty(rcTarget) ||
        (int)dwFormat > BPBF_TOPDOWNMONODIB || (int)pAnimationParams->style > BPAS_SINE ||
        (pPaintParams && pPaintParams->prcExclude && IsRectEmpty(pPaintParams->prcExclude)))
    {
        SetLastError(E_INVALIDARG);
        return NULL;
    }

    /* TODO: pPaintParams->pBlendFunction is not applied when the target is updated */
    flags = pPaintParams ? pPaintParams->dwFlags : 0;
    if (pPaintParams && pPaintParams->prcExclude)
        exclude = *pPaintParams->prcExclude;
    else
        SetRectEmpty(&exclude);

    if (!hwnd && !(flags & BPPF_NOCLIP) && GetObjectType(hdcTarget) == OBJ_DC)
        hwnd = WindowFromDC(hdcTarget);

    if (hwnd)
    {
        while ((conflict = find_conflicting_animbuffer(hwnd, rcTarget)))
        {
            end_animbuffer_animation(conflict);
            free_animbuffer(conflict);
        }
    }

    buffer = find_updatable_animbuffer(hwnd, rcTarget, &exclude, dwFormat, pAnimationParams);
    if (buffer)
    {
        assert(buffer->from);
        assert(buffer->to);

        buffer->updating = TRUE;
        buffer->pending = *pAnimationParams;
        SelectClipRgn(buffer->from->memorydc, NULL);
        if (!fade_paintbuffer(buffer, buffer->from->memorydc, buffer->to, GetTickCount() - buffer->start))
        {
            BufferedPaintClear((HPAINTBUFFER)buffer->from, NULL);
            *phdcFrom = buffer->from->memorydc;
        }
        SelectClipRgn(buffer->to->memorydc, NULL);
        if (flags & BPPF_ERASE)
            BufferedPaintClear((HPAINTBUFFER)buffer->to, NULL);
        *phdcTo = buffer->to->memorydc;
    }
    else
    {
        buffer = calloc(1, sizeof(*buffer));
        if (!buffer)
        {
            SetLastError(E_OUTOFMEMORY);
            return NULL;
        }

        buffer->thread = GetCurrentThreadId();
        buffer->format = dwFormat;
        buffer->params = *pAnimationParams;
        buffer->nonclient = !!(flags & BPPF_NONCLIENT);
        if (hwnd && GetObjectType(hdcTarget) == OBJ_DC &&
            pAnimationParams->style != BPAS_NONE && pAnimationParams->dwDuration != 0)
        {
            buffer->to = create_animation_paintbuffer(hdcTarget, rcTarget, dwFormat, flags | BPPF_NOCLIP);
            buffer->from = create_animation_paintbuffer(hdcTarget, rcTarget, dwFormat, flags | BPPF_NOCLIP);
            if (!buffer->to || !buffer->from)
            {
                if (buffer->to)
                    free_paintbuffer(buffer->to);
                if (buffer->from)
                    free_paintbuffer(buffer->from);
                free(buffer);
                SetLastError(E_OUTOFMEMORY);
                return NULL;
            }
            *phdcFrom = buffer->from->memorydc;
        }
        else
        {
            buffer->to = create_animation_paintbuffer(hdcTarget, rcTarget, dwFormat, flags);
            if (!buffer->to)
            {
                free(buffer);
                SetLastError(E_OUTOFMEMORY);
                return NULL;
            }
        }
        *phdcTo = buffer->to->memorydc;

        EnterCriticalSection(&animbuffers_cs);
        list_add_tail(&animbuffers, &buffer->entry);
        LeaveCriticalSection(&animbuffers_cs);
    }

    buffer->targetdc = hdcTarget;
    buffer->hwnd = hwnd;
    buffer->rect = *rcTarget;
    buffer->exclude = exclude;
    buffer->window.cx = 0;
    buffer->window.cy = 0;
    buffer->state = ANIMBUFFER_PAINTING;
    return (HANIMATIONBUFFER)buffer;
#else
    FIXME("Stub (%p %p %p %u %p %p %p %p)\n", hwnd, hdcTarget, rcTarget, dwFormat,
          pPaintParams, pAnimationParams, phdcFrom, phdcTo);

    return NULL;
#endif
}

/***********************************************************************
 *      BufferedPaintRenderAnimation                       (UXTHEME.@)
 */
BOOL WINAPI BufferedPaintRenderAnimation(HWND hwnd, HDC hdcTarget)
{
#ifdef __LIBERNT__
    struct animbuffer *buffer;
    DWORD thread = GetCurrentThreadId();
    DWORD elapsed;

    TRACE("(%p %p)\n", hwnd, hdcTarget);

    if (!find_running_animbuffer(hwnd, TRUE))
        return FALSE;

    EnterCriticalSection(&animbuffers_cs);
    LIST_FOR_EACH_ENTRY(buffer, &animbuffers, struct animbuffer, entry)
    {
        if (buffer->thread != thread || buffer->state != ANIMBUFFER_RUNNING || buffer->hwnd != hwnd)
            continue;

        elapsed = min(GetTickCount() - buffer->start, buffer->params.dwDuration);
        paint_animbuffer_frame(buffer, hdcTarget, elapsed);
    }
    LeaveCriticalSection(&animbuffers_cs);
    return TRUE;
#else
    FIXME("Stub (%p %p)\n", hwnd, hdcTarget);

    return FALSE;
#endif
}

/***********************************************************************
 *      BufferedPaintStopAllAnimations                     (UXTHEME.@)
 */
HRESULT WINAPI BufferedPaintStopAllAnimations(HWND hwnd)
{
#ifdef __LIBERNT__
    struct animbuffer *buffer;

    TRACE("(%p)\n", hwnd);

    while ((buffer = find_running_animbuffer(hwnd, FALSE)))
    {
        end_animbuffer_animation(buffer);
        free_animbuffer(buffer);
    }
    return S_OK;
#else
    FIXME("Stub (%p)\n", hwnd);

    return E_NOTIMPL;
#endif
}

/***********************************************************************
 *      EndBufferedAnimation                               (UXTHEME.@)
 */
HRESULT WINAPI EndBufferedAnimation(HANIMATIONBUFFER hbpAnimation, BOOL fUpdateTarget)
{
#ifdef __LIBERNT__
    struct animbuffer *buffer;
    HRESULT hr = S_OK;

    TRACE("(%p %u)\n", hbpAnimation, fUpdateTarget);

    if (!hbpAnimation)
        return E_INVALIDARG;

    buffer = find_animbuffer(hbpAnimation);
    if (!buffer)
        return E_INVALIDARG;

    if (buffer->state != ANIMBUFFER_PAINTING)
        return E_FAIL;

    GdiFlush();
    if (buffer->updating)
    {
        hr = update_animbuffer_animation(buffer);
        if (SUCCEEDED(hr))
        {
            paint_animbuffer_immediate(buffer, buffer->from);
            buffer->targetdc = NULL;
            return hr;
        }

        end_animbuffer_animation(buffer);
        paint_animbuffer_immediate(buffer, buffer->to);
    }
    else if (fUpdateTarget)
    {
        if (buffer->from && GetObjectType(buffer->targetdc) == OBJ_DC)
        {
            hr = start_animbuffer_animation(buffer);
            paint_animbuffer_immediate(buffer, SUCCEEDED(hr) ? buffer->from : buffer->to);
            buffer->targetdc = NULL;
            if (SUCCEEDED(hr))
                return hr;
        }
        else
        {
            paint_animbuffer_immediate(buffer, buffer->to);
        }
    }

    buffer->targetdc = NULL;
    buffer->state = ANIMBUFFER_FREE;
    free_animbuffer(buffer);
    return hr;
#else
    FIXME("Stub (%p %u)\n", hbpAnimation, fUpdateTarget);

    return E_NOTIMPL;
#endif
}
