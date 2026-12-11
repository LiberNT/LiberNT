/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drawing lands on the target and layer of the device context that issues it
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <d3d11.h>
#include <d2d1_1.h>
#include <float.h>
#include <stdio.h>

#define SIZE 32

typedef struct _CONTEXT_TARGET
{
    ID2D1DeviceContext *Context;
    ID2D1Bitmap1 *Target;
    ID2D1Bitmap1 *Staging;
    ID2D1SolidColorBrush *Base;
    ID2D1SolidColorBrush *Mark;
} CONTEXT_TARGET;

static BOOL CreateTargetMode(ID2D1Device *Device, CONTEXT_TARGET *Target, const D2D1_COLOR_F *Base,
                             D2D1_ALPHA_MODE Mode)
{
    D2D1_BITMAP_PROPERTIES1 target_props = {{DXGI_FORMAT_B8G8R8A8_UNORM, Mode}, 96.0f, 96.0f,
                                            D2D1_BITMAP_OPTIONS_TARGET, NULL};
    D2D1_BITMAP_PROPERTIES1 staging_props = {{DXGI_FORMAT_B8G8R8A8_UNORM, Mode}, 96.0f, 96.0f,
                                             D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, NULL};
    static const D2D1_COLOR_F green = {0.0f, 1.0f, 0.0f, 1.0f};
    D2D1_SIZE_U size = {SIZE, SIZE};
    HRESULT hr;

    hr = ID2D1Device_CreateDeviceContext(Device, D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &Target->Context);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = ID2D1DeviceContext_CreateBitmap(Target->Context, size, NULL, 0, &target_props, &Target->Target);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = ID2D1DeviceContext_CreateBitmap(Target->Context, size, NULL, 0, &staging_props, &Target->Staging);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = ID2D1DeviceContext_CreateSolidColorBrush(Target->Context, Base, NULL, &Target->Base);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = ID2D1DeviceContext_CreateSolidColorBrush(Target->Context, &green, NULL, &Target->Mark);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return FALSE;
    ID2D1DeviceContext_SetTarget(Target->Context, (ID2D1Image *)Target->Target);
    return TRUE;
}

static BOOL CreateTarget(ID2D1Device *Device, CONTEXT_TARGET *Target, const D2D1_COLOR_F *Base)
{
    return CreateTargetMode(Device, Target, Base, D2D1_ALPHA_MODE_PREMULTIPLIED);
}

static void DestroyTarget(CONTEXT_TARGET *Target)
{
    if (Target->Mark)
        ID2D1SolidColorBrush_Release(Target->Mark);
    if (Target->Base)
        ID2D1SolidColorBrush_Release(Target->Base);
    if (Target->Staging)
        ID2D1Bitmap1_Release(Target->Staging);
    if (Target->Target)
        ID2D1Bitmap1_Release(Target->Target);
    if (Target->Context)
        ID2D1DeviceContext_Release(Target->Context);
}

static void Fill(CONTEXT_TARGET *Target, FLOAT Left, FLOAT Top, FLOAT Right, FLOAT Bottom, BOOL Mark)
{
    D2D1_RECT_F rect = {Left, Top, Right, Bottom};

    ID2D1DeviceContext_FillRectangle(Target->Context, &rect,
                                     (ID2D1Brush *)(Mark ? Target->Mark : Target->Base));
}

static void CheckPixel(CONTEXT_TARGET *Target, const char *Name, UINT X, UINT Y, DWORD Expected)
{
    D2D1_MAPPED_RECT mapped;
    DWORD pixel;
    HRESULT hr;

    hr = ID2D1Bitmap1_CopyFromBitmap(Target->Staging, NULL, (ID2D1Bitmap *)Target->Target, NULL);
    ok_hr(hr, S_OK);
    hr = ID2D1Bitmap1_Map(Target->Staging, D2D1_MAP_OPTIONS_READ, &mapped);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;
    pixel = *(const DWORD *)(mapped.bits + Y * mapped.pitch + X * 4);
    ok(pixel == Expected, "%s: pixel (%u,%u) is 0x%08lx, expected 0x%08lx\n", Name, X, Y, pixel, Expected);
    ID2D1Bitmap1_Unmap(Target->Staging);
}

static void TestInterleavedDraws(ID2D1Device *Device)
{
    static const D2D1_COLOR_F red = {1.0f, 0.0f, 0.0f, 1.0f}, blue = {0.0f, 0.0f, 1.0f, 1.0f};
    CONTEXT_TARGET first = {0}, second = {0};
    HRESULT hr;

    if (!CreateTarget(Device, &first, &red) || !CreateTarget(Device, &second, &blue))
    {
        DestroyTarget(&second);
        DestroyTarget(&first);
        return;
    }

    ID2D1DeviceContext_BeginDraw(first.Context);
    ID2D1DeviceContext_BeginDraw(second.Context);
    Fill(&first, 0, 0, SIZE, SIZE, FALSE);
    Fill(&second, 0, 0, SIZE, SIZE, FALSE);
    Fill(&first, 0, 0, 8, 8, TRUE);
    hr = ID2D1DeviceContext_Flush(first.Context, NULL, NULL);
    ok_hr(hr, S_OK);
    Fill(&second, 8, 8, 16, 16, TRUE);
    hr = ID2D1DeviceContext_EndDraw(first.Context, NULL, NULL);
    ok_hr(hr, S_OK);
    Fill(&second, 16, 16, 24, 24, TRUE);
    hr = ID2D1DeviceContext_EndDraw(second.Context, NULL, NULL);
    ok_hr(hr, S_OK);

    CheckPixel(&first, "first after drawing over the second", 4, 4, 0xff00ff00);
    CheckPixel(&first, "first under the second's flushed draw", 12, 12, 0xffff0000);
    CheckPixel(&first, "first under the second's last draw", 20, 20, 0xffff0000);
    CheckPixel(&second, "second under the first's draw", 4, 4, 0xff0000ff);
    CheckPixel(&second, "second after the first flushed", 12, 12, 0xff00ff00);
    CheckPixel(&second, "second after the first ended", 20, 20, 0xff00ff00);
    CheckPixel(&second, "second background", 28, 28, 0xff0000ff);

    DestroyTarget(&second);
    DestroyTarget(&first);
}

static void TestTargetInLayer(ID2D1Device *Device, D2D1_ALPHA_MODE Mode, D2D1_LAYER_OPTIONS1 Options)
{
    static const D2D1_COLOR_F red = {1.0f, 0.0f, 0.0f, 1.0f}, blue = {0.0f, 0.0f, 1.0f, 1.0f};
    D2D1_LAYER_PARAMETERS1 params = {{-FLT_MAX, -FLT_MAX, FLT_MAX, FLT_MAX}, NULL, D2D1_ANTIALIAS_MODE_ALIASED,
                                     {{{1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f}}}, 1.0f, NULL, Options};
    D2D1_RECT_F mask_rect = {0, 0, 16, 16};
    ID2D1RectangleGeometry *mask = NULL;
    ID2D1SolidColorBrush *after = NULL;
    ID2D1CommandList *list = NULL;
    CONTEXT_TARGET target = {0};
    ID2D1Factory *factory;
    D2D1_RECT_F rect = {24, 24, 28, 28};
    char name[64];
    HRESULT hr;

    if (!CreateTargetMode(Device, &target, &red, Mode))
    {
        DestroyTarget(&target);
        return;
    }
    ID2D1DeviceContext_GetFactory(target.Context, &factory);
    hr = ID2D1Factory_CreateRectangleGeometry(factory, &mask_rect, &mask);
    ok_hr(hr, S_OK);
    ID2D1Factory_Release(factory);
    if (SUCCEEDED(hr))
        hr = ID2D1DeviceContext_CreateCommandList(target.Context, &list);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = ID2D1DeviceContext_CreateSolidColorBrush(target.Context, &blue, NULL, &after);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
    {
        if (list)
            ID2D1CommandList_Release(list);
        if (mask)
            ID2D1RectangleGeometry_Release(mask);
        DestroyTarget(&target);
        return;
    }

    params.geometricMask = (ID2D1Geometry *)mask;
    ID2D1DeviceContext_BeginDraw(target.Context);
    Fill(&target, 0, 0, SIZE, SIZE, FALSE);
    ID2D1DeviceContext_PushLayer(target.Context, &params, NULL);
    ID2D1DeviceContext_SetTarget(target.Context, (ID2D1Image *)list);
    ID2D1DeviceContext_SetTarget(target.Context, (ID2D1Image *)target.Target);
    Fill(&target, 0, 0, SIZE, SIZE, TRUE);
    ID2D1DeviceContext_PopLayer(target.Context);
    ID2D1DeviceContext_FillRectangle(target.Context, &rect, (ID2D1Brush *)after);
    hr = ID2D1DeviceContext_EndDraw(target.Context, NULL, NULL);
    ok_hr(hr, S_OK);

    sprintf(name, "layer mode %u options %#x inside the mask", Mode, Options);
    CheckPixel(&target, name, 4, 4, 0xff00ff00);
    sprintf(name, "layer mode %u options %#x outside the mask", Mode, Options);
    CheckPixel(&target, name, 20, 20, 0xffff0000);
    sprintf(name, "layer mode %u options %#x after the layer", Mode, Options);
    CheckPixel(&target, name, 26, 26, 0xff0000ff);

    ID2D1SolidColorBrush_Release(after);
    ID2D1CommandList_Release(list);
    ID2D1RectangleGeometry_Release(mask);
    DestroyTarget(&target);
}

static void TestOpacityMask(ID2D1Device *Device, D2D1_ALPHA_MODE Mode)
{
    static const D2D1_COLOR_F red = {1.0f, 0.0f, 0.0f, 1.0f};
    static const D2D1_BITMAP_PROPERTIES1 mask_props = {{DXGI_FORMAT_A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED},
                                                       96.0f, 96.0f, D2D1_BITMAP_OPTIONS_NONE, NULL};
    D2D1_RECT_F mask_rect = {0, 0, 16, 16}, dst = {8, 8, 24, 24};
    CONTEXT_TARGET target = {0};
    D2D1_SIZE_U size = {16, 16};
    ID2D1Bitmap1 *mask = NULL;
    BYTE bits[16 * 16];
    char name[64];
    HRESULT hr;
    UINT x, y;

    for (y = 0; y < 16; y++)
        for (x = 0; x < 16; x++)
            bits[y * 16 + x] = x < 8 ? 0xff : 0x00;
    if (!CreateTargetMode(Device, &target, &red, Mode))
    {
        DestroyTarget(&target);
        return;
    }
    hr = ID2D1DeviceContext_CreateBitmap(target.Context, size, bits, 16, &mask_props, &mask);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
    {
        DestroyTarget(&target);
        return;
    }

    ID2D1DeviceContext_BeginDraw(target.Context);
    Fill(&target, 0, 0, SIZE, SIZE, FALSE);
    ID2D1DeviceContext_SetAntialiasMode(target.Context, D2D1_ANTIALIAS_MODE_ALIASED);
    ID2D1RenderTarget_FillOpacityMask((ID2D1RenderTarget *)target.Context, (ID2D1Bitmap *)mask,
                                      (ID2D1Brush *)target.Mark, D2D1_OPACITY_MASK_CONTENT_GRAPHICS, &dst, &mask_rect);
    hr = ID2D1DeviceContext_EndDraw(target.Context, NULL, NULL);
    ok_hr(hr, S_OK);
    sprintf(name, "opacity mask mode %u opaque half", Mode);
    CheckPixel(&target, name, 12, 12, 0xff00ff00);
    sprintf(name, "opacity mask mode %u clear half", Mode);
    CheckPixel(&target, name, 20, 12, 0xffff0000);
    sprintf(name, "opacity mask mode %u outside", Mode);
    CheckPixel(&target, name, 4, 4, 0xffff0000);
    ID2D1Bitmap1_Release(mask);
    DestroyTarget(&target);
}

static void TestCopyFormats(ID2D1Device *Device)
{
    static const struct
    {
        DXGI_FORMAT Format;
        D2D1_ALPHA_MODE Mode;
        HRESULT Expected;
    } tests[] =
    {
        {DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE, S_OK},
        {DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED, E_INVALIDARG},
        {DXGI_FORMAT_R8G8B8A8_UNORM, D2D1_ALPHA_MODE_IGNORE, E_INVALIDARG},
    };
    D2D1_BITMAP_PROPERTIES1 src_props = {{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE}, 96.0f, 96.0f,
                                         D2D1_BITMAP_OPTIONS_NONE, NULL};
    D2D1_BITMAP_PROPERTIES1 dst_props = {{DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_UNKNOWN}, 96.0f, 96.0f,
                                         D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, NULL};
    ID2D1DeviceContext *context;
    ID2D1Bitmap1 *src, *dst;
    D2D1_MAPPED_RECT mapped;
    D2D1_SIZE_U size = {4, 4};
    DWORD src_bits[16], dst_bits[16];
    HRESULT hr;
    UINT i, j;

    for (j = 0; j < 16; j++)
    {
        src_bits[j] = 0xff00ff00;
        dst_bits[j] = 0x11111111;
    }
    hr = ID2D1Device_CreateDeviceContext(Device, D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &context);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = ID2D1DeviceContext_CreateBitmap(context, size, src_bits, 16, &src_props, &src);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
    {
        ID2D1DeviceContext_Release(context);
        return;
    }
    for (i = 0; i < ARRAYSIZE(tests); i++)
    {
        dst_props.pixelFormat.format = tests[i].Format;
        dst_props.pixelFormat.alphaMode = tests[i].Mode;
        hr = ID2D1DeviceContext_CreateBitmap(context, size, dst_bits, 16, &dst_props, &dst);
        ok(hr == S_OK, "%u: CreateBitmap returned 0x%08lx\n", i, hr);
        if (FAILED(hr))
            continue;
        hr = ID2D1Bitmap1_CopyFromBitmap(dst, NULL, (ID2D1Bitmap *)src, NULL);
        ok(hr == tests[i].Expected, "%u: CopyFromBitmap returned 0x%08lx, expected 0x%08lx\n", i, hr,
           tests[i].Expected);
        hr = ID2D1Bitmap1_Map(dst, D2D1_MAP_OPTIONS_READ, &mapped);
        ok(hr == S_OK, "%u: Map returned 0x%08lx\n", i, hr);
        if (SUCCEEDED(hr))
        {
            DWORD pixel = *(const DWORD *)mapped.bits;
            DWORD expected = tests[i].Expected == S_OK ? 0xff00ff00 : 0x11111111;

            ok(pixel == expected, "%u: pixel is 0x%08lx, expected 0x%08lx\n", i, pixel, expected);
            ID2D1Bitmap1_Unmap(dst);
        }
        ID2D1Bitmap1_Release(dst);
    }
    ID2D1Bitmap1_Release(src);
    ID2D1DeviceContext_Release(context);
}

typedef struct _CONTEXT_SINK
{
    ID2D1CommandSink ID2D1CommandSink_iface;
    ID2D1DeviceContext *Context;
} CONTEXT_SINK;

static ID2D1DeviceContext *SinkContext(ID2D1CommandSink *iface)
{
    return CONTAINING_RECORD(iface, CONTEXT_SINK, ID2D1CommandSink_iface)->Context;
}

static HRESULT STDMETHODCALLTYPE Sink_QueryInterface(ID2D1CommandSink *iface, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_ID2D1CommandSink))
    {
        *out = iface;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE Sink_AddRef(ID2D1CommandSink *iface) { return 2; }
static ULONG STDMETHODCALLTYPE Sink_Release(ID2D1CommandSink *iface) { return 1; }
static HRESULT STDMETHODCALLTYPE Sink_BeginDraw(ID2D1CommandSink *iface) { return S_OK; }
static HRESULT STDMETHODCALLTYPE Sink_EndDraw(ID2D1CommandSink *iface) { return S_OK; }

static HRESULT STDMETHODCALLTYPE Sink_SetAntialiasMode(ID2D1CommandSink *iface, D2D1_ANTIALIAS_MODE mode)
{
    ID2D1DeviceContext_SetAntialiasMode(SinkContext(iface), mode);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE Sink_SetTags(ID2D1CommandSink *iface, D2D1_TAG tag1, D2D1_TAG tag2)
{
    ID2D1DeviceContext_SetTags(SinkContext(iface), tag1, tag2);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE Sink_SetTextAntialiasMode(ID2D1CommandSink *iface, D2D1_TEXT_ANTIALIAS_MODE mode)
{
    ID2D1DeviceContext_SetTextAntialiasMode(SinkContext(iface), mode);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE Sink_SetTextRenderingParams(ID2D1CommandSink *iface, IDWriteRenderingParams *params)
{
    ID2D1DeviceContext_SetTextRenderingParams(SinkContext(iface), params);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE Sink_SetTransform(ID2D1CommandSink *iface, const D2D1_MATRIX_3X2_F *transform)
{
    ID2D1DeviceContext_SetTransform(SinkContext(iface), transform);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE Sink_SetPrimitiveBlend(ID2D1CommandSink *iface, D2D1_PRIMITIVE_BLEND blend)
{
    ID2D1DeviceContext_SetPrimitiveBlend(SinkContext(iface), blend);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE Sink_SetUnitMode(ID2D1CommandSink *iface, D2D1_UNIT_MODE mode)
{
    ID2D1DeviceContext_SetUnitMode(SinkContext(iface), mode);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE Sink_Clear(ID2D1CommandSink *iface, const D2D1_COLOR_F *color) { return E_NOTIMPL; }

static HRESULT STDMETHODCALLTYPE Sink_DrawGlyphRun(ID2D1CommandSink *iface, D2D1_POINT_2F origin,
        const DWRITE_GLYPH_RUN *run, const DWRITE_GLYPH_RUN_DESCRIPTION *desc, ID2D1Brush *brush,
        DWRITE_MEASURING_MODE mode)
{
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE Sink_DrawLine(ID2D1CommandSink *iface, D2D1_POINT_2F p0, D2D1_POINT_2F p1,
        ID2D1Brush *brush, float width, ID2D1StrokeStyle *style)
{
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE Sink_DrawGeometry(ID2D1CommandSink *iface, ID2D1Geometry *geometry,
        ID2D1Brush *brush, float width, ID2D1StrokeStyle *style)
{
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE Sink_DrawRectangle(ID2D1CommandSink *iface, const D2D1_RECT_F *rect,
        ID2D1Brush *brush, float width, ID2D1StrokeStyle *style)
{
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE Sink_DrawBitmap(ID2D1CommandSink *iface, ID2D1Bitmap *bitmap,
        const D2D1_RECT_F *dst, float opacity, D2D1_INTERPOLATION_MODE mode, const D2D1_RECT_F *src,
        const D2D1_MATRIX_4X4_F *perspective)
{
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE Sink_DrawImage(ID2D1CommandSink *iface, ID2D1Image *image,
        const D2D1_POINT_2F *offset, const D2D1_RECT_F *rect, D2D1_INTERPOLATION_MODE mode,
        D2D1_COMPOSITE_MODE composite)
{
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE Sink_DrawGdiMetafile(ID2D1CommandSink *iface, ID2D1GdiMetafile *metafile,
        const D2D1_POINT_2F *offset)
{
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE Sink_FillMesh(ID2D1CommandSink *iface, ID2D1Mesh *mesh, ID2D1Brush *brush)
{
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE Sink_FillOpacityMask(ID2D1CommandSink *iface, ID2D1Bitmap *bitmap,
        ID2D1Brush *brush, const D2D1_RECT_F *dst, const D2D1_RECT_F *src)
{
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE Sink_FillGeometry(ID2D1CommandSink *iface, ID2D1Geometry *geometry,
        ID2D1Brush *brush, ID2D1Brush *opacity)
{
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE Sink_FillRectangle(ID2D1CommandSink *iface, const D2D1_RECT_F *rect,
        ID2D1Brush *brush)
{
    ID2D1DeviceContext_FillRectangle(SinkContext(iface), rect, brush);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE Sink_PushAxisAlignedClip(ID2D1CommandSink *iface, const D2D1_RECT_F *rect,
        D2D1_ANTIALIAS_MODE mode)
{
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE Sink_PushLayer(ID2D1CommandSink *iface, const D2D1_LAYER_PARAMETERS1 *params,
        ID2D1Layer *layer)
{
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE Sink_PopAxisAlignedClip(ID2D1CommandSink *iface) { return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE Sink_PopLayer(ID2D1CommandSink *iface) { return E_NOTIMPL; }

static ID2D1CommandSinkVtbl SinkVtbl =
{
    Sink_QueryInterface, Sink_AddRef, Sink_Release, Sink_BeginDraw, Sink_EndDraw, Sink_SetAntialiasMode,
    Sink_SetTags, Sink_SetTextAntialiasMode, Sink_SetTextRenderingParams, Sink_SetTransform,
    Sink_SetPrimitiveBlend, Sink_SetUnitMode, Sink_Clear, Sink_DrawGlyphRun, Sink_DrawLine, Sink_DrawGeometry,
    Sink_DrawRectangle, Sink_DrawBitmap, Sink_DrawImage, Sink_DrawGdiMetafile, Sink_FillMesh,
    Sink_FillOpacityMask, Sink_FillGeometry, Sink_FillRectangle, Sink_PushAxisAlignedClip, Sink_PushLayer,
    Sink_PopAxisAlignedClip, Sink_PopLayer,
};

static void TestListTargetInDraw(ID2D1Device *Device)
{
    static const D2D1_COLOR_F red = {1.0f, 0.0f, 0.0f, 1.0f};
    CONTEXT_SINK sink = {{&SinkVtbl}, NULL};
    ID2D1CommandList *list = NULL;
    CONTEXT_TARGET target = {0};
    HRESULT hr;

    if (!CreateTarget(Device, &target, &red))
    {
        DestroyTarget(&target);
        return;
    }
    hr = ID2D1DeviceContext_CreateCommandList(target.Context, &list);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
    {
        DestroyTarget(&target);
        return;
    }
    ID2D1DeviceContext_BeginDraw(target.Context);
    Fill(&target, 0, 0, SIZE, SIZE, FALSE);
    ID2D1DeviceContext_SetTarget(target.Context, (ID2D1Image *)list);
    Fill(&target, 0, 0, 8, 8, TRUE);
    ID2D1DeviceContext_SetTarget(target.Context, (ID2D1Image *)target.Target);
    hr = ID2D1CommandList_Close(list);
    ok_hr(hr, S_OK);
    sink.Context = target.Context;
    hr = ID2D1CommandList_Stream(list, &sink.ID2D1CommandSink_iface);
    ok_hr(hr, S_OK);
    hr = ID2D1DeviceContext_EndDraw(target.Context, NULL, NULL);
    ok_hr(hr, S_OK);
    CheckPixel(&target, "list set as the target while drawing", 4, 4, 0xff00ff00);
    CheckPixel(&target, "outside the list drawing", 12, 12, 0xffff0000);
    ID2D1CommandList_Release(list);
    DestroyTarget(&target);
}

START_TEST(DrawTargets)
{
    ID2D1Factory1 *factory = NULL;
    ID3D11Device *d3d_device = NULL;
    ID2D1Device *device = NULL;
    IDXGIDevice *dxgi = NULL;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
                           D3D11_SDK_VERSION, &d3d_device, NULL, NULL);
    if (FAILED(hr))
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
                               D3D11_SDK_VERSION, &d3d_device, NULL, NULL);
    if (FAILED(hr))
    {
        skip("No Direct3D 11 device, hr 0x%lx\n", hr);
        return;
    }

    hr = ID3D11Device_QueryInterface(d3d_device, &IID_IDXGIDevice, (void **)&dxgi);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &IID_ID2D1Factory1, NULL, (void **)&factory);
    if (SUCCEEDED(hr))
        hr = ID2D1Factory1_CreateDevice(factory, dxgi, &device);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        TestInterleavedDraws(device);
        TestTargetInLayer(device, D2D1_ALPHA_MODE_PREMULTIPLIED, D2D1_LAYER_OPTIONS1_NONE);
        TestTargetInLayer(device, D2D1_ALPHA_MODE_IGNORE,
                          D2D1_LAYER_OPTIONS1_INITIALIZE_FROM_BACKGROUND | D2D1_LAYER_OPTIONS1_IGNORE_ALPHA);
        TestOpacityMask(device, D2D1_ALPHA_MODE_PREMULTIPLIED);
        TestOpacityMask(device, D2D1_ALPHA_MODE_IGNORE);
        TestListTargetInDraw(device);
        TestCopyFormats(device);
    }

    if (device)
        ID2D1Device_Release(device);
    if (factory)
        ID2D1Factory1_Release(factory);
    if (dxgi)
        IDXGIDevice_Release(dxgi);
    ID3D11Device_Release(d3d_device);
}
