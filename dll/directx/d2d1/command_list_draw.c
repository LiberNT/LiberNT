/*
 * PROJECT:     LiberNT Direct2D
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Drawing a recorded command list as an image
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <float.h>

#include "device_private.h"

struct d2d_image_sink
{
    ID2D1CommandSink ID2D1CommandSink_iface;
    ID2D1DeviceContext *context;
    D2D1_MATRIX_3X2_F transform;
    BOOL isolated;
};

static inline struct d2d_image_sink *impl_from_ID2D1CommandSink(ID2D1CommandSink *iface)
{
    return CONTAINING_RECORD(iface, struct d2d_image_sink, ID2D1CommandSink_iface);
}

static HRESULT STDMETHODCALLTYPE d2d_image_sink_QueryInterface(ID2D1CommandSink *iface, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_ID2D1CommandSink) || IsEqualGUID(iid, &IID_IUnknown))
    {
        *out = iface;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE d2d_image_sink_AddRef(ID2D1CommandSink *iface)
{
    return 2;
}

static ULONG STDMETHODCALLTYPE d2d_image_sink_Release(ID2D1CommandSink *iface)
{
    return 1;
}

static HRESULT STDMETHODCALLTYPE d2d_image_sink_BeginDraw(ID2D1CommandSink *iface)
{
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_image_sink_EndDraw(ID2D1CommandSink *iface)
{
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_image_sink_SetAntialiasMode(ID2D1CommandSink *iface, D2D1_ANTIALIAS_MODE mode)
{
    ID2D1DeviceContext_SetAntialiasMode(impl_from_ID2D1CommandSink(iface)->context, mode);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_image_sink_SetTags(ID2D1CommandSink *iface, D2D1_TAG tag1, D2D1_TAG tag2)
{
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_image_sink_SetTextAntialiasMode(ID2D1CommandSink *iface, D2D1_TEXT_ANTIALIAS_MODE mode)
{
    ID2D1DeviceContext_SetTextAntialiasMode(impl_from_ID2D1CommandSink(iface)->context, mode);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_image_sink_SetTextRenderingParams(ID2D1CommandSink *iface, IDWriteRenderingParams *params)
{
    ID2D1DeviceContext_SetTextRenderingParams(impl_from_ID2D1CommandSink(iface)->context, params);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_image_sink_SetTransform(ID2D1CommandSink *iface, const D2D1_MATRIX_3X2_F *transform)
{
    struct d2d_image_sink *sink = impl_from_ID2D1CommandSink(iface);
    D2D1_MATRIX_3X2_F matrix = *transform;

    d2d_matrix_multiply(&matrix, &sink->transform);
    ID2D1DeviceContext_SetTransform(sink->context, &matrix);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_image_sink_SetPrimitiveBlend(ID2D1CommandSink *iface, D2D1_PRIMITIVE_BLEND blend)
{
    ID2D1DeviceContext_SetPrimitiveBlend(impl_from_ID2D1CommandSink(iface)->context, blend);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_image_sink_SetUnitMode(ID2D1CommandSink *iface, D2D1_UNIT_MODE mode)
{
    ID2D1DeviceContext_SetUnitMode(impl_from_ID2D1CommandSink(iface)->context, mode);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_image_sink_Clear(ID2D1CommandSink *iface, const D2D1_COLOR_F *color)
{
    struct d2d_image_sink *sink = impl_from_ID2D1CommandSink(iface);

    if (sink->isolated)
        ID2D1DeviceContext_Clear(sink->context, color);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_image_sink_DrawGlyphRun(ID2D1CommandSink *iface, D2D1_POINT_2F origin,
        const DWRITE_GLYPH_RUN *run, const DWRITE_GLYPH_RUN_DESCRIPTION *desc, ID2D1Brush *brush, DWRITE_MEASURING_MODE mode)
{
    ID2D1DeviceContext *context = impl_from_ID2D1CommandSink(iface)->context;

    context->lpVtbl->ID2D1DeviceContext_DrawGlyphRun(context, origin, run, desc, brush, mode);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_image_sink_DrawLine(ID2D1CommandSink *iface, D2D1_POINT_2F p0, D2D1_POINT_2F p1,
        ID2D1Brush *brush, float width, ID2D1StrokeStyle *style)
{
    ID2D1DeviceContext_DrawLine(impl_from_ID2D1CommandSink(iface)->context, p0, p1, brush, width, style);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_image_sink_DrawGeometry(ID2D1CommandSink *iface, ID2D1Geometry *geometry,
        ID2D1Brush *brush, float width, ID2D1StrokeStyle *style)
{
    ID2D1DeviceContext_DrawGeometry(impl_from_ID2D1CommandSink(iface)->context, geometry, brush, width, style);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_image_sink_DrawRectangle(ID2D1CommandSink *iface, const D2D1_RECT_F *rect,
        ID2D1Brush *brush, float width, ID2D1StrokeStyle *style)
{
    ID2D1DeviceContext_DrawRectangle(impl_from_ID2D1CommandSink(iface)->context, rect, brush, width, style);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_image_sink_DrawBitmap(ID2D1CommandSink *iface, ID2D1Bitmap *bitmap,
        const D2D1_RECT_F *dst_rect, float opacity, D2D1_INTERPOLATION_MODE mode, const D2D1_RECT_F *src_rect,
        const D2D1_MATRIX_4X4_F *perspective)
{
    ID2D1DeviceContext *context = impl_from_ID2D1CommandSink(iface)->context;

    context->lpVtbl->ID2D1DeviceContext_DrawBitmap(context, bitmap, dst_rect, opacity, mode, src_rect, perspective);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_image_sink_DrawImage(ID2D1CommandSink *iface, ID2D1Image *image,
        const D2D1_POINT_2F *offset, const D2D1_RECT_F *rect, D2D1_INTERPOLATION_MODE mode, D2D1_COMPOSITE_MODE composite)
{
    ID2D1DeviceContext_DrawImage(impl_from_ID2D1CommandSink(iface)->context, image, offset, rect, mode, composite);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_image_sink_DrawGdiMetafile(ID2D1CommandSink *iface, ID2D1GdiMetafile *metafile,
        const D2D1_POINT_2F *offset)
{
    ID2D1DeviceContext_DrawGdiMetafile(impl_from_ID2D1CommandSink(iface)->context, metafile, offset);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_image_sink_FillMesh(ID2D1CommandSink *iface, ID2D1Mesh *mesh, ID2D1Brush *brush)
{
    ID2D1DeviceContext_FillMesh(impl_from_ID2D1CommandSink(iface)->context, mesh, brush);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_image_sink_FillOpacityMask(ID2D1CommandSink *iface, ID2D1Bitmap *mask,
        ID2D1Brush *brush, const D2D1_RECT_F *dst_rect, const D2D1_RECT_F *src_rect)
{
    ID2D1DeviceContext *context = impl_from_ID2D1CommandSink(iface)->context;

    context->lpVtbl->ID2D1DeviceContext_FillOpacityMask(context, mask, brush, dst_rect, src_rect);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_image_sink_FillGeometry(ID2D1CommandSink *iface, ID2D1Geometry *geometry,
        ID2D1Brush *brush, ID2D1Brush *opacity_brush)
{
    ID2D1DeviceContext_FillGeometry(impl_from_ID2D1CommandSink(iface)->context, geometry, brush, opacity_brush);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_image_sink_FillRectangle(ID2D1CommandSink *iface, const D2D1_RECT_F *rect, ID2D1Brush *brush)
{
    ID2D1DeviceContext_FillRectangle(impl_from_ID2D1CommandSink(iface)->context, rect, brush);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_image_sink_PushAxisAlignedClip(ID2D1CommandSink *iface, const D2D1_RECT_F *rect,
        D2D1_ANTIALIAS_MODE mode)
{
    ID2D1DeviceContext_PushAxisAlignedClip(impl_from_ID2D1CommandSink(iface)->context, rect, mode);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_image_sink_PushLayer(ID2D1CommandSink *iface, const D2D1_LAYER_PARAMETERS1 *parameters,
        ID2D1Layer *layer)
{
    ID2D1DeviceContext *context = impl_from_ID2D1CommandSink(iface)->context;

    context->lpVtbl->ID2D1DeviceContext_PushLayer(context, parameters, layer);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_image_sink_PopAxisAlignedClip(ID2D1CommandSink *iface)
{
    ID2D1DeviceContext_PopAxisAlignedClip(impl_from_ID2D1CommandSink(iface)->context);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_image_sink_PopLayer(ID2D1CommandSink *iface)
{
    ID2D1DeviceContext_PopLayer(impl_from_ID2D1CommandSink(iface)->context);
    return S_OK;
}

static const ID2D1CommandSinkVtbl d2d_image_sink_vtbl =
{
    d2d_image_sink_QueryInterface,
    d2d_image_sink_AddRef,
    d2d_image_sink_Release,
    d2d_image_sink_BeginDraw,
    d2d_image_sink_EndDraw,
    d2d_image_sink_SetAntialiasMode,
    d2d_image_sink_SetTags,
    d2d_image_sink_SetTextAntialiasMode,
    d2d_image_sink_SetTextRenderingParams,
    d2d_image_sink_SetTransform,
    d2d_image_sink_SetPrimitiveBlend,
    d2d_image_sink_SetUnitMode,
    d2d_image_sink_Clear,
    d2d_image_sink_DrawGlyphRun,
    d2d_image_sink_DrawLine,
    d2d_image_sink_DrawGeometry,
    d2d_image_sink_DrawRectangle,
    d2d_image_sink_DrawBitmap,
    d2d_image_sink_DrawImage,
    d2d_image_sink_DrawGdiMetafile,
    d2d_image_sink_FillMesh,
    d2d_image_sink_FillOpacityMask,
    d2d_image_sink_FillGeometry,
    d2d_image_sink_FillRectangle,
    d2d_image_sink_PushAxisAlignedClip,
    d2d_image_sink_PushLayer,
    d2d_image_sink_PopAxisAlignedClip,
    d2d_image_sink_PopLayer,
};

void d2d_device_context_draw_command_list(struct d2d_device_context *context, struct d2d_command_list *list,
        const D2D1_POINT_2F *offset, const D2D1_RECT_F *image_rect)
{
    ID2D1DeviceContext *iface = (ID2D1DeviceContext *)&context->ID2D1DeviceContext6_iface;
    const D2D1_DRAWING_STATE_DESCRIPTION1 state = context->drawing_state;
    IDWriteRenderingParams *params = context->text_rendering_params;
    struct d2d_image_sink sink = { { &d2d_image_sink_vtbl }, iface };
    ID3D11BlendState *image_blend = context->image_blend;
    D2D1_LAYER_PARAMETERS1 layer;
    HRESULT hr;

    if (list->state != D2D_COMMAND_LIST_STATE_CLOSED)
    {
        d2d_device_context_set_error(context, D2DERR_WRONG_STATE);
        return;
    }

    sink.transform = identity;
    if (offset)
    {
        sink.transform._31 = offset->x;
        sink.transform._32 = offset->y;
    }
    if (image_rect)
    {
        sink.transform._31 -= image_rect->left;
        sink.transform._32 -= image_rect->top;
    }
    d2d_matrix_multiply(&sink.transform, &state.transform);
    sink.isolated = list->isolated || state.primitiveBlend != D2D1_PRIMITIVE_BLEND_SOURCE_OVER || image_blend;
    context->image_blend = NULL;

    if (params)
        IDWriteRenderingParams_AddRef(params);
    ID2D1DeviceContext_SetTransform(iface, &sink.transform);
    /* FIXME: a rotated or skewed image rectangle clips to its bounds */
    if (image_rect)
        ID2D1DeviceContext_PushAxisAlignedClip(iface, image_rect, D2D1_ANTIALIAS_MODE_ALIASED);
    if (sink.isolated)
    {
        memset(&layer, 0, sizeof(layer));
        layer.contentBounds.left = layer.contentBounds.top = -FLT_MAX;
        layer.contentBounds.right = layer.contentBounds.bottom = FLT_MAX;
        layer.maskTransform = identity;
        layer.opacity = 1.0f;
        iface->lpVtbl->ID2D1DeviceContext_PushLayer(iface, &layer, NULL);
    }

    ID2D1DeviceContext_SetTextRenderingParams(iface, NULL);
    if (FAILED(hr = ID2D1CommandList_Stream(&list->ID2D1CommandList_iface, &sink.ID2D1CommandSink_iface)))
        d2d_device_context_set_error(context, hr);

    ID2D1DeviceContext_SetPrimitiveBlend(iface, state.primitiveBlend);
    context->image_blend = image_blend;
    if (sink.isolated)
        ID2D1DeviceContext_PopLayer(iface);
    context->image_blend = NULL;
    if (image_rect)
        ID2D1DeviceContext_PopAxisAlignedClip(iface);
    ID2D1DeviceContext_SetTextRenderingParams(iface, params);
    if (params)
        IDWriteRenderingParams_Release(params);
    context->drawing_state = state;
}
