/*
 * PROJECT:     LiberNT Direct2D
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drawing of command lists on bitmap targets
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "device_private.h"
#include <float.h>

struct d2d_replay_sink
{
    ID2D1CommandSink4 ID2D1CommandSink4_iface;
    ID2D1DeviceContext *context;
    D2D1_MATRIX_3X2_F transform;
};

static struct d2d_replay_sink *impl_from_ID2D1CommandSink4(ID2D1CommandSink4 *iface)
{
    return CONTAINING_RECORD(iface, struct d2d_replay_sink, ID2D1CommandSink4_iface);
}

static ID2D1DeviceContext *replay_context(ID2D1CommandSink4 *iface)
{
    return impl_from_ID2D1CommandSink4(iface)->context;
}

static HRESULT STDMETHODCALLTYPE d2d_replay_sink_QueryInterface(ID2D1CommandSink4 *iface, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_ID2D1CommandSink4)
            || IsEqualGUID(iid, &IID_ID2D1CommandSink3)
            || IsEqualGUID(iid, &IID_ID2D1CommandSink2)
            || IsEqualGUID(iid, &IID_ID2D1CommandSink1)
            || IsEqualGUID(iid, &IID_ID2D1CommandSink)
            || IsEqualGUID(iid, &IID_IUnknown))
    {
        *out = iface;
        return S_OK;
    }

    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE d2d_replay_sink_AddRef(ID2D1CommandSink4 *iface)
{
    return 2;
}

static ULONG STDMETHODCALLTYPE d2d_replay_sink_Release(ID2D1CommandSink4 *iface)
{
    return 1;
}

static HRESULT STDMETHODCALLTYPE d2d_replay_sink_BeginDraw(ID2D1CommandSink4 *iface)
{
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_replay_sink_EndDraw(ID2D1CommandSink4 *iface)
{
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_replay_sink_SetAntialiasMode(ID2D1CommandSink4 *iface, D2D1_ANTIALIAS_MODE mode)
{
    ID2D1DeviceContext_SetAntialiasMode(replay_context(iface), mode);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_replay_sink_SetTags(ID2D1CommandSink4 *iface, D2D1_TAG tag1, D2D1_TAG tag2)
{
    ID2D1DeviceContext_SetTags(replay_context(iface), tag1, tag2);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_replay_sink_SetTextAntialiasMode(ID2D1CommandSink4 *iface,
        D2D1_TEXT_ANTIALIAS_MODE mode)
{
    ID2D1DeviceContext_SetTextAntialiasMode(replay_context(iface), mode);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_replay_sink_SetTextRenderingParams(ID2D1CommandSink4 *iface,
        IDWriteRenderingParams *params)
{
    ID2D1DeviceContext_SetTextRenderingParams(replay_context(iface), params);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_replay_sink_SetTransform(ID2D1CommandSink4 *iface,
        const D2D1_MATRIX_3X2_F *transform)
{
    struct d2d_replay_sink *sink = impl_from_ID2D1CommandSink4(iface);
    D2D1_MATRIX_3X2_F combined = *transform;

    d2d_matrix_multiply(&combined, &sink->transform);
    ID2D1DeviceContext_SetTransform(sink->context, &combined);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_replay_sink_SetPrimitiveBlend(ID2D1CommandSink4 *iface,
        D2D1_PRIMITIVE_BLEND primitive_blend)
{
    ID2D1DeviceContext_SetPrimitiveBlend(replay_context(iface), primitive_blend);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_replay_sink_SetUnitMode(ID2D1CommandSink4 *iface, D2D1_UNIT_MODE unit_mode)
{
    ID2D1DeviceContext_SetUnitMode(replay_context(iface), unit_mode);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_replay_sink_Clear(ID2D1CommandSink4 *iface, const D2D1_COLOR_F *color)
{
    ID2D1DeviceContext_Clear(replay_context(iface), color);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_replay_sink_DrawGlyphRun(ID2D1CommandSink4 *iface, D2D1_POINT_2F origin,
        const DWRITE_GLYPH_RUN *run, const DWRITE_GLYPH_RUN_DESCRIPTION *description, ID2D1Brush *brush,
        DWRITE_MEASURING_MODE measuring_mode)
{
    replay_context(iface)->lpVtbl->ID2D1DeviceContext_DrawGlyphRun(replay_context(iface), origin, run, description,
            brush, measuring_mode);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_replay_sink_DrawLine(ID2D1CommandSink4 *iface, D2D1_POINT_2F p0,
        D2D1_POINT_2F p1, ID2D1Brush *brush, float stroke_width, ID2D1StrokeStyle *stroke_style)
{
    ID2D1DeviceContext_DrawLine(replay_context(iface), p0, p1, brush, stroke_width, stroke_style);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_replay_sink_DrawGeometry(ID2D1CommandSink4 *iface, ID2D1Geometry *geometry,
        ID2D1Brush *brush, float stroke_width, ID2D1StrokeStyle *stroke_style)
{
    ID2D1DeviceContext_DrawGeometry(replay_context(iface), geometry, brush, stroke_width, stroke_style);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_replay_sink_DrawRectangle(ID2D1CommandSink4 *iface, const D2D1_RECT_F *rect,
        ID2D1Brush *brush, float stroke_width, ID2D1StrokeStyle *stroke_style)
{
    ID2D1DeviceContext_DrawRectangle(replay_context(iface), rect, brush, stroke_width, stroke_style);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_replay_sink_DrawBitmap(ID2D1CommandSink4 *iface, ID2D1Bitmap *bitmap,
        const D2D1_RECT_F *dst_rect, float opacity, D2D1_INTERPOLATION_MODE interpolation_mode,
        const D2D1_RECT_F *src_rect, const D2D1_MATRIX_4X4_F *perspective_transform)
{
    replay_context(iface)->lpVtbl->ID2D1DeviceContext_DrawBitmap(replay_context(iface), bitmap, dst_rect, opacity,
            interpolation_mode, src_rect, perspective_transform);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_replay_sink_DrawImage(ID2D1CommandSink4 *iface, ID2D1Image *image,
        const D2D1_POINT_2F *target_offset, const D2D1_RECT_F *image_rect, D2D1_INTERPOLATION_MODE interpolation_mode,
        D2D1_COMPOSITE_MODE composite_mode)
{
    ID2D1DeviceContext_DrawImage(replay_context(iface), image, target_offset, image_rect, interpolation_mode,
            composite_mode);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_replay_sink_DrawGdiMetafile(ID2D1CommandSink4 *iface,
        ID2D1GdiMetafile *metafile, const D2D1_POINT_2F *target_offset)
{
    ID2D1DeviceContext_DrawGdiMetafile(replay_context(iface), metafile, target_offset);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_replay_sink_FillMesh(ID2D1CommandSink4 *iface, ID2D1Mesh *mesh,
        ID2D1Brush *brush)
{
    ID2D1DeviceContext_FillMesh(replay_context(iface), mesh, brush);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_replay_sink_FillOpacityMask(ID2D1CommandSink4 *iface, ID2D1Bitmap *bitmap,
        ID2D1Brush *brush, const D2D1_RECT_F *dst_rect, const D2D1_RECT_F *src_rect)
{
    replay_context(iface)->lpVtbl->ID2D1DeviceContext_FillOpacityMask(replay_context(iface), bitmap, brush,
            dst_rect, src_rect);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_replay_sink_FillGeometry(ID2D1CommandSink4 *iface, ID2D1Geometry *geometry,
        ID2D1Brush *brush, ID2D1Brush *opacity_brush)
{
    ID2D1DeviceContext_FillGeometry(replay_context(iface), geometry, brush, opacity_brush);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_replay_sink_FillRectangle(ID2D1CommandSink4 *iface, const D2D1_RECT_F *rect,
        ID2D1Brush *brush)
{
    ID2D1DeviceContext_FillRectangle(replay_context(iface), rect, brush);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_replay_sink_PushAxisAlignedClip(ID2D1CommandSink4 *iface,
        const D2D1_RECT_F *clip_rect, D2D1_ANTIALIAS_MODE antialias_mode)
{
    ID2D1DeviceContext_PushAxisAlignedClip(replay_context(iface), clip_rect, antialias_mode);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_replay_sink_PushLayer(ID2D1CommandSink4 *iface,
        const D2D1_LAYER_PARAMETERS1 *parameters, ID2D1Layer *layer)
{
    replay_context(iface)->lpVtbl->ID2D1DeviceContext_PushLayer(replay_context(iface), parameters, layer);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_replay_sink_PopAxisAlignedClip(ID2D1CommandSink4 *iface)
{
    ID2D1DeviceContext_PopAxisAlignedClip(replay_context(iface));
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_replay_sink_PopLayer(ID2D1CommandSink4 *iface)
{
    ID2D1DeviceContext_PopLayer(replay_context(iface));
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_replay_sink_DrawInk(ID2D1CommandSink4 *iface, ID2D1Ink *ink, ID2D1Brush *brush,
        ID2D1InkStyle *ink_style)
{
    /* TODO: command lists do not record ink yet */
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE d2d_replay_sink_DrawGradientMesh(ID2D1CommandSink4 *iface,
        ID2D1GradientMesh *gradient_mesh)
{
    /* TODO: command lists do not record gradient meshes yet */
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE d2d_replay_sink_ID2D1CommandSink2_DrawGdiMetafile(ID2D1CommandSink4 *iface,
        ID2D1GdiMetafile *metafile, const D2D1_RECT_F *dst_rect, const D2D1_RECT_F *src_rect)
{
    /* TODO: command lists do not record metafiles with rectangles yet */
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE d2d_replay_sink_DrawSpriteBatch(ID2D1CommandSink4 *iface,
        ID2D1SpriteBatch *sprite_batch, UINT32 start_index, UINT32 sprite_count, ID2D1Bitmap *bitmap,
        D2D1_BITMAP_INTERPOLATION_MODE interpolation_mode, D2D1_SPRITE_OPTIONS sprite_options)
{
    /* TODO: command lists do not record sprite batches yet */
    return E_NOTIMPL;
}

static const ID2D1CommandSink4Vtbl d2d_replay_sink_vtbl =
{
    d2d_replay_sink_QueryInterface,
    d2d_replay_sink_AddRef,
    d2d_replay_sink_Release,
    d2d_replay_sink_BeginDraw,
    d2d_replay_sink_EndDraw,
    d2d_replay_sink_SetAntialiasMode,
    d2d_replay_sink_SetTags,
    d2d_replay_sink_SetTextAntialiasMode,
    d2d_replay_sink_SetTextRenderingParams,
    d2d_replay_sink_SetTransform,
    d2d_replay_sink_SetPrimitiveBlend,
    d2d_replay_sink_SetUnitMode,
    d2d_replay_sink_Clear,
    d2d_replay_sink_DrawGlyphRun,
    d2d_replay_sink_DrawLine,
    d2d_replay_sink_DrawGeometry,
    d2d_replay_sink_DrawRectangle,
    d2d_replay_sink_DrawBitmap,
    d2d_replay_sink_DrawImage,
    d2d_replay_sink_DrawGdiMetafile,
    d2d_replay_sink_FillMesh,
    d2d_replay_sink_FillOpacityMask,
    d2d_replay_sink_FillGeometry,
    d2d_replay_sink_FillRectangle,
    d2d_replay_sink_PushAxisAlignedClip,
    d2d_replay_sink_PushLayer,
    d2d_replay_sink_PopAxisAlignedClip,
    d2d_replay_sink_PopLayer,
    d2d_replay_sink_SetPrimitiveBlend,
    d2d_replay_sink_DrawInk,
    d2d_replay_sink_DrawGradientMesh,
    d2d_replay_sink_ID2D1CommandSink2_DrawGdiMetafile,
    d2d_replay_sink_DrawSpriteBatch,
    d2d_replay_sink_SetPrimitiveBlend,
};

void d2d_device_context_draw_command_list(struct d2d_device_context *context, ID2D1CommandList *command_list,
        const D2D1_POINT_2F *target_offset, const D2D1_RECT_F *image_rect)
{
    static const D2D1_LAYER_PARAMETERS1 group =
    {
        .contentBounds = {-FLT_MAX, -FLT_MAX, FLT_MAX, FLT_MAX},
        .maskAntialiasMode = D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
        .maskTransform = {{{1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f}}},
        .opacity = 1.0f,
    };
    struct d2d_command_list *list = unsafe_impl_from_ID2D1CommandList(command_list);
    const D2D1_DRAWING_STATE_DESCRIPTION1 state = context->drawing_state;
    IDWriteRenderingParams *params = context->text_rendering_params;
    D2D1_MATRIX_3X2_F shift = identity;
    struct d2d_replay_sink sink;
    BOOL grouped;
    HRESULT hr;

    if (list->state != D2D_COMMAND_LIST_STATE_CLOSED)
    {
        d2d_device_context_set_error(context, D2DERR_WRONG_STATE);
        return;
    }

    if (target_offset)
    {
        shift._31 += target_offset->x;
        shift._32 += target_offset->y;
    }
    if (image_rect)
    {
        shift._31 -= image_rect->left;
        shift._32 -= image_rect->top;
    }

    sink.ID2D1CommandSink4_iface.lpVtbl = &d2d_replay_sink_vtbl;
    sink.context = (ID2D1DeviceContext *)&context->ID2D1DeviceContext6_iface;
    sink.transform = shift;
    d2d_matrix_multiply(&sink.transform, &state.transform);

    if (params)
        IDWriteRenderingParams_AddRef(params);
    ID2D1DeviceContext_SetTransform(sink.context, &sink.transform);
    ID2D1DeviceContext_SetAntialiasMode(sink.context, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    ID2D1DeviceContext_SetTextAntialiasMode(sink.context, D2D1_TEXT_ANTIALIAS_MODE_DEFAULT);
    ID2D1DeviceContext_SetTextRenderingParams(sink.context, NULL);
    ID2D1DeviceContext_SetUnitMode(sink.context, D2D1_UNIT_MODE_DIPS);
    ID2D1DeviceContext_SetPrimitiveBlend(sink.context, D2D1_PRIMITIVE_BLEND_SOURCE_OVER);

    if (image_rect)
        ID2D1DeviceContext_PushAxisAlignedClip(sink.context, image_rect, D2D1_ANTIALIAS_MODE_ALIASED);
    if ((grouped = d2d_command_list_needs_group(list)))
        sink.context->lpVtbl->ID2D1DeviceContext_PushLayer(sink.context, &group, NULL);

    hr = ID2D1CommandList_Stream(command_list, (ID2D1CommandSink *)&sink.ID2D1CommandSink4_iface);

    ID2D1DeviceContext_SetTransform(sink.context, &sink.transform);
    if (grouped)
        ID2D1DeviceContext_PopLayer(sink.context);
    if (image_rect)
        ID2D1DeviceContext_PopAxisAlignedClip(sink.context);

    ID2D1DeviceContext_SetTextRenderingParams(sink.context, params);
    if (params)
        IDWriteRenderingParams_Release(params);
    context->drawing_state = state;
    if (FAILED(hr))
        d2d_device_context_set_error(context, hr);
}
