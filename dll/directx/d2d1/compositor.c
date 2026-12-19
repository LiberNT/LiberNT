/*
 * PROJECT:     LiberNT Direct2D
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Private factory, device and device context the compositor of the Windows App SDK draws with
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "device_private.h"
#include <d3d11guard.h>

WINE_DEFAULT_DEBUG_CHANNEL(d2d);

const GUID IID_ID2D1PrivateFactory = {0x6f72c0a2, 0x6db7, 0x46e9, {0x9b, 0x62, 0xb5, 0x8a, 0x23, 0xf4, 0x92, 0x8b}};
const GUID IID_ID2D1PrivateDevice = {0x46fdbfea, 0x53f8, 0x440c, {0xb9, 0xe2, 0x81, 0xdf, 0xec, 0x61, 0x2a, 0x72}};
const GUID IID_ID2D1PrivateCompositorDeviceContext =
        {0x2ea67ed7, 0xd42e, 0x4c07, {0x9d, 0xd5, 0xa9, 0x1e, 0xa2, 0x3e, 0x01, 0xd2}};

/* Factory */

static inline struct d2d_factory *impl_from_ID2D1PrivateFactory(ID2D1PrivateFactory *iface)
{
    return CONTAINING_RECORD(iface, struct d2d_factory, ID2D1PrivateFactory_iface);
}

static HRESULT STDMETHODCALLTYPE d2d_private_factory_QueryInterface(ID2D1PrivateFactory *iface, REFIID iid, void **out)
{
    return ID2D1Factory7_QueryInterface(&impl_from_ID2D1PrivateFactory(iface)->ID2D1Factory7_iface, iid, out);
}

static ULONG STDMETHODCALLTYPE d2d_private_factory_AddRef(ID2D1PrivateFactory *iface)
{
    return ID2D1Factory7_AddRef(&impl_from_ID2D1PrivateFactory(iface)->ID2D1Factory7_iface);
}

static ULONG STDMETHODCALLTYPE d2d_private_factory_Release(ID2D1PrivateFactory *iface)
{
    return ID2D1Factory7_Release(&impl_from_ID2D1PrivateFactory(iface)->ID2D1Factory7_iface);
}

static HRESULT STDMETHODCALLTYPE d2d_private_factory_CreateGeometryFromRectangles(ID2D1PrivateFactory *iface,
        const RECT *rects, UINT32 count, ID2D1Geometry **geometry)
{
    struct d2d_factory *factory = impl_from_ID2D1PrivateFactory(iface);
    ID2D1PathGeometry *path;
    ID2D1GeometrySink *sink;
    UINT32 i;
    HRESULT hr;

    TRACE("iface %p, rects %p, count %u, geometry %p.\n", iface, rects, count, geometry);

    if (FAILED(hr = ID2D1Factory_CreatePathGeometry((ID2D1Factory *)&factory->ID2D1Factory7_iface, &path)))
        return hr;
    if (SUCCEEDED(hr = ID2D1PathGeometry_Open(path, &sink)))
    {
        ID2D1GeometrySink_SetFillMode(sink, D2D1_FILL_MODE_WINDING);
        for (i = 0; i < count; ++i)
        {
            const D2D1_POINT_2F points[] =
            {
                {rects[i].left, rects[i].top}, {rects[i].right, rects[i].top},
                {rects[i].right, rects[i].bottom}, {rects[i].left, rects[i].bottom},
            };

            ID2D1GeometrySink_BeginFigure(sink, points[0], D2D1_FIGURE_BEGIN_FILLED);
            ID2D1GeometrySink_AddLines(sink, &points[1], ARRAY_SIZE(points) - 1);
            ID2D1GeometrySink_EndFigure(sink, D2D1_FIGURE_END_CLOSED);
        }
        hr = ID2D1GeometrySink_Close(sink);
        ID2D1GeometrySink_Release(sink);
    }
    if (FAILED(hr))
    {
        ID2D1PathGeometry_Release(path);
        return hr;
    }
    *geometry = (ID2D1Geometry *)path;
    return S_OK;
}

static BOOL d2d_get_moved_rectangle(ID2D1Geometry *geometry, const D2D1_MATRIX_3X2_F *transform, D2D1_RECT_F *rect)
{
    ID2D1RectangleGeometry *rectangle;

    if (transform && (transform->_11 != 1.0f || transform->_12 != 0.0f || transform->_21 != 0.0f || transform->_22 != 1.0f))
        return FALSE;
    if (FAILED(ID2D1Geometry_QueryInterface(geometry, &IID_ID2D1RectangleGeometry, (void **)&rectangle)))
        return FALSE;
    ID2D1RectangleGeometry_GetRect(rectangle, rect);
    ID2D1RectangleGeometry_Release(rectangle);
    if (transform)
    {
        rect->left += transform->_31;
        rect->right += transform->_31;
        rect->top += transform->_32;
        rect->bottom += transform->_32;
    }
    return TRUE;
}

static HRESULT STDMETHODCALLTYPE d2d_private_factory_CreateCombinedGeometry(ID2D1PrivateFactory *iface,
        D2D1_COMBINE_MODE mode, ID2D1Geometry *geometry1, const D2D1_MATRIX_3X2_F *transform1, ID2D1Geometry *geometry2,
        const D2D1_MATRIX_3X2_F *transform2, float tolerance, ID2D1Geometry **geometry)
{
    ID2D1Factory *factory = (ID2D1Factory *)&impl_from_ID2D1PrivateFactory(iface)->ID2D1Factory7_iface;
    ID2D1TransformedGeometry *moved = NULL;
    ID2D1PathGeometry *path = NULL;
    ID2D1GeometrySink *sink;
    D2D1_RECT_F a, b;
    HRESULT hr;

    TRACE("iface %p, mode %#x, geometry1 %p, transform1 %p, geometry2 %p, transform2 %p, tolerance %.8e, geometry %p.\n",
            iface, mode, geometry1, transform1, geometry2, transform2, tolerance, geometry);

    if (mode > D2D1_COMBINE_MODE_EXCLUDE)
        return E_INVALIDARG;

    if (mode == D2D1_COMBINE_MODE_INTERSECT && d2d_get_moved_rectangle(geometry1, transform1, &a) &&
            d2d_get_moved_rectangle(geometry2, transform2, &b))
    {
        a.left = max(a.left, b.left);
        a.top = max(a.top, b.top);
        a.right = min(a.right, b.right);
        a.bottom = min(a.bottom, b.bottom);
        if (a.left < a.right && a.top < a.bottom)
            return ID2D1Factory_CreateRectangleGeometry(factory, &a, (ID2D1RectangleGeometry **)geometry);
    }

    if (transform1)
    {
        if (FAILED(hr = ID2D1Factory_CreateTransformedGeometry(factory, geometry1, transform1, &moved)))
            return hr;
        geometry1 = (ID2D1Geometry *)moved;
    }
    if (SUCCEEDED(hr = ID2D1Factory_CreatePathGeometry(factory, &path)) && SUCCEEDED(hr = ID2D1PathGeometry_Open(path, &sink)))
    {
        hr = ID2D1Geometry_CombineWithGeometry(geometry1, geometry2, mode, transform2, tolerance,
                (ID2D1SimplifiedGeometrySink *)sink);
        if (SUCCEEDED(hr))
            hr = ID2D1GeometrySink_Close(sink);
        ID2D1GeometrySink_Release(sink);
    }
    if (moved)
        ID2D1TransformedGeometry_Release(moved);
    if (FAILED(hr))
    {
        if (path)
            ID2D1PathGeometry_Release(path);
        return hr;
    }
    *geometry = (ID2D1Geometry *)path;
    return S_OK;
}

static float d2d_srgb_to_linear(float c)
{
    return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
}

static float d2d_linear_to_srgb(float c)
{
    return (float)(c <= 0.0031308f ? c * 12.92 : 1.055 * pow(c, 1.0 / 2.4) - 0.055);
}

static float d2d_clamp_unit(float c)
{
    return min(max(c, 0.0f), 1.0f);
}

static WORD d2d_float_to_half(float value)
{
    union { float f; UINT32 u; } v;
    UINT32 sign, mantissa, shift, half;
    int exponent;

    v.f = value;
    sign = (v.u >> 16) & 0x8000;
    exponent = (int)((v.u >> 23) & 0xff) - 112;
    mantissa = v.u & 0x7fffff;
    if (exponent >= 31)
        return sign | (((v.u >> 23) & 0xff) == 0xff && mantissa ? 0x7e00 : 0x7c00);
    if (exponent < -10)
        return sign;
    if (exponent <= 0)
    {
        mantissa |= 0x800000;
        shift = 14 - exponent;
        exponent = 0;
    }
    else
    {
        shift = 13;
    }
    half = (exponent << 10) + (mantissa >> shift);
    mantissa &= (1u << shift) - 1;
    if (mantissa > (1u << (shift - 1)) || (mantissa == (1u << (shift - 1)) && (half & 1)))
        ++half;
    return sign | half;
}

static void d2d_convert_color(float *c, BOOL decode)
{
    unsigned int i;

    for (i = 0; i < 3; ++i)
        c[i] = decode ? d2d_srgb_to_linear(c[i]) : d2d_linear_to_srgb(c[i]);
}

struct d2d_gradient_color
{
    float position;
    float c[4];
};

static void d2d_lerp_color(const float *a, const float *b, float f, float *out)
{
    unsigned int i;

    for (i = 0; i < 4; ++i)
        out[i] = a[i] + (b[i] - a[i]) * f;
}

/* A position that several stops share has the mean color of the first and the last of them */
static void d2d_gradient_color_at(const struct d2d_gradient_color *colors, UINT32 count, float t, float *out)
{
    UINT32 first, last;

    for (first = 0; first < count && colors[first].position < t; ++first)
        ;
    for (last = first; last < count && colors[last].position == t; ++last)
        ;
    if (last > first)
        d2d_lerp_color(colors[first].c, colors[last - 1].c, 0.5f, out);
    else if (!first)
        memcpy(out, colors[0].c, sizeof(colors[0].c));
    else if (first == count)
        memcpy(out, colors[count - 1].c, sizeof(colors[0].c));
    else
        d2d_lerp_color(colors[first - 1].c, colors[first].c,
                (t - colors[first - 1].position) / (colors[first].position - colors[first - 1].position), out);
}

/* Writes a one-dimensional texture of a gradient, its rules were measured on Windows 11 */
static HRESULT STDMETHODCALLTYPE d2d_private_factory_GenerateGradientPixels(ID2D1PrivateFactory *iface,
        const D2D1_GRADIENT_STOP *stops, UINT32 stop_count, UINT32 usage, D2D1_COLOR_SPACE pre_interpolation,
        D2D1_COLOR_SPACE interpolation, D2D1_COLOR_SPACE post_interpolation, D2D1_EXTEND_MODE extend_mode,
        D2D1_COLOR_INTERPOLATION_MODE interpolation_mode, DXGI_FORMAT format, void *pixels, UINT32 size)
{
    BOOL premultiplied = interpolation_mode == D2D1_COLOR_INTERPOLATION_MODE_PREMULTIPLIED;
    BOOL clamp = format != DXGI_FORMAT_R32G32B32A32_FLOAT && format != DXGI_FORMAT_R16G16B16A16_FLOAT;
    struct d2d_gradient_color *colors, color;
    UINT32 pixel_size, width, i, j;
    float c[4], other[4], t;

    TRACE("iface %p, stops %p, stop_count %u, usage %u, pre_interpolation %#x, interpolation %#x, post_interpolation %#x, "
            "extend_mode %#x, interpolation_mode %#x, format %#x, pixels %p, size %u.\n", iface, stops, stop_count, usage,
            pre_interpolation, interpolation, post_interpolation, extend_mode, interpolation_mode, format, pixels, size);

    switch (format)
    {
        case DXGI_FORMAT_R32G32B32A32_FLOAT: pixel_size = 16; break;
        case DXGI_FORMAT_R16G16B16A16_FLOAT:
        case DXGI_FORMAT_R16G16B16A16_UNORM: pixel_size = 8; break;
        case DXGI_FORMAT_B8G8R8A8_UNORM:
        case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: pixel_size = 4; break;
        default: return E_INVALIDARG;
    }
    width = size / pixel_size;
    if (!stop_count || !width || (width & (width - 1)) || usage > 3 || extend_mode > D2D1_EXTEND_MODE_MIRROR ||
            interpolation_mode > D2D1_COLOR_INTERPOLATION_MODE_PREMULTIPLIED ||
            (pre_interpolation != D2D1_COLOR_SPACE_SRGB && pre_interpolation != D2D1_COLOR_SPACE_SCRGB) ||
            (interpolation != D2D1_COLOR_SPACE_SRGB && interpolation != D2D1_COLOR_SPACE_SCRGB) ||
            (post_interpolation != D2D1_COLOR_SPACE_SRGB && post_interpolation != D2D1_COLOR_SPACE_SCRGB))
    {
        return E_INVALIDARG;
    }

    if (!(colors = malloc(stop_count * sizeof(*colors))))
        return E_OUTOFMEMORY;
    for (i = 0; i < stop_count; ++i)
    {
        color.position = stops[i].position;
        memcpy(color.c, &stops[i].color, sizeof(color.c));
        if (clamp)
        {
            for (j = 0; j < 4; ++j)
                color.c[j] = d2d_clamp_unit(color.c[j]);
        }
        if (pre_interpolation != interpolation)
            d2d_convert_color(color.c, TRUE);
        if (premultiplied)
        {
            for (j = 0; j < 3; ++j)
                color.c[j] *= color.c[3];
        }
        for (j = i; j && colors[j - 1].position > color.position; --j)
            colors[j] = colors[j - 1];
        colors[j] = color;
    }

    for (i = 0; i < width; ++i)
    {
        if (!usage && width == 1)
        {
            d2d_gradient_color_at(colors, stop_count, 0.0f, c);
            d2d_gradient_color_at(colors, stop_count, 1.0f, other);
            d2d_lerp_color(c, other, 0.5f, c);
        }
        else
        {
            if (usage)
                t = width == 1 ? 1.0f : min((i + 0.5f) / (width - 1), 1.0f);
            else
                t = !i ? 0.0f : i == width - 1 ? 1.0f : (i - 0.5f) / (width - 2);
            d2d_gradient_color_at(colors, stop_count, t, c);
        }

        if (interpolation != post_interpolation)
        {
            if (premultiplied)
            {
                for (j = 0; j < 3; ++j)
                    c[j] = c[3] != 0.0f ? c[j] / c[3] : 0.0f;
            }
            d2d_convert_color(c, interpolation == D2D1_COLOR_SPACE_SRGB);
        }
        if (!premultiplied || interpolation != post_interpolation)
        {
            for (j = 0; j < 3; ++j)
                c[j] *= c[3];
        }
        if (format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB)
            d2d_convert_color(c, FALSE);
        if (clamp)
        {
            for (j = 0; j < 4; ++j)
                c[j] = d2d_clamp_unit(c[j]);
        }

        switch (format)
        {
            case DXGI_FORMAT_R32G32B32A32_FLOAT:
                memcpy((float *)pixels + i * 4, c, sizeof(c));
                break;
            case DXGI_FORMAT_R16G16B16A16_FLOAT:
                for (j = 0; j < 4; ++j)
                    ((WORD *)pixels)[i * 4 + j] = d2d_float_to_half(c[j]);
                break;
            case DXGI_FORMAT_R16G16B16A16_UNORM:
                for (j = 0; j < 4; ++j)
                    ((WORD *)pixels)[i * 4 + j] = (WORD)(c[j] * 65535.0f + 0.5f);
                break;
            default:
                for (j = 0; j < 4; ++j)
                    ((BYTE *)pixels)[i * 4 + (j < 3 ? 2 - j : 3)] = (BYTE)(c[j] * 255.0f + 0.5f);
                break;
        }
    }
    free(colors);
    return S_OK;
}

static void STDMETHODCALLTYPE d2d_private_factory_ControlOfferReclaim(ID2D1PrivateFactory *iface, BOOL enable)
{
    TRACE("iface %p, enable %#x.\n", iface, enable);
}

static void STDMETHODCALLTYPE d2d_private_factory_SetFastStrokeTessellatorEnabled(ID2D1PrivateFactory *iface, BOOL enable)
{
    TRACE("iface %p, enable %#x.\n", iface, enable);
}

static void STDMETHODCALLTYPE d2d_private_factory_SetDpiDependentOptimizationsEnabled(ID2D1PrivateFactory *iface,
        BOOL enable)
{
    TRACE("iface %p, enable %#x.\n", iface, enable);
}

static void STDMETHODCALLTYPE d2d_private_factory_SetVisualVerificationTestFeatures(ID2D1PrivateFactory *iface,
        BOOL enable1, BOOL enable2, float value)
{
    TRACE("iface %p, enable1 %#x, enable2 %#x, value %.8e.\n", iface, enable1, enable2, value);
}

/* TODO: effects described by a parameter block */
static HRESULT STDMETHODCALLTYPE d2d_private_factory_RegisterParameterizedEffect(ID2D1PrivateFactory *iface, REFGUID id,
        const BYTE *data, UINT32 size)
{
    FIXME("iface %p, id %s, size %u stub!\n", iface, debugstr_guid(id), size);

    return E_NOTIMPL;
}

static void STDMETHODCALLTYPE d2d_private_factory_SetInternalDeviceCreationFlags(ID2D1PrivateFactory *iface, UINT32 flags)
{
    TRACE("iface %p, flags %#x.\n", iface, flags);

    impl_from_ID2D1PrivateFactory(iface)->device_creation_flags = flags;
}

static UINT32 STDMETHODCALLTYPE d2d_private_factory_GetInternalDeviceCreationFlags(ID2D1PrivateFactory *iface)
{
    return impl_from_ID2D1PrivateFactory(iface)->device_creation_flags;
}

static void STDMETHODCALLTYPE d2d_private_factory_SetEtwEnableBits(ID2D1PrivateFactory *iface, UINT32 bits)
{
    impl_from_ID2D1PrivateFactory(iface)->etw_enable_bits = bits;
}

static UINT32 STDMETHODCALLTYPE d2d_private_factory_GetEtwEnableBits(ID2D1PrivateFactory *iface)
{
    return impl_from_ID2D1PrivateFactory(iface)->etw_enable_bits;
}

static HRESULT STDMETHODCALLTYPE d2d_private_factory_CreatePrivateDevice(ID2D1PrivateFactory *iface, UINT32 options,
        IDXGIDevice *dxgi_device, ID2D1PrivateDevice **device)
{
    struct d2d_factory *factory = impl_from_ID2D1PrivateFactory(iface);
    HRESULT hr;

    TRACE("iface %p, options %#x, dxgi_device %p, device %p.\n", iface, options, dxgi_device, device);

    *device = NULL;
    if (FAILED(hr = d2d_factory_create_device((ID2D1Factory1 *)&factory->ID2D1Factory7_iface, dxgi_device, true,
            &IID_ID2D1PrivateDevice, (void **)device)))
        return hr;
    CONTAINING_RECORD(*device, struct d2d_device, ID2D1PrivateDevice_iface)->private_options = options;
    return S_OK;
}

static UINT32 STDMETHODCALLTYPE d2d_private_factory_GetDXGIFormatSize(ID2D1PrivateFactory *iface, DXGI_FORMAT format)
{
    switch (format)
    {
        case DXGI_FORMAT_R16G16B16A16_FLOAT:
        case DXGI_FORMAT_R16G16B16A16_UNORM:
            return 8;
        case DXGI_FORMAT_R32G32B32A32_FLOAT:
            return 16;
        case DXGI_FORMAT_A8_UNORM:
        case DXGI_FORMAT_R8_UNORM:
            return 1;
        case DXGI_FORMAT_R10G10B10A2_UNORM:
        case DXGI_FORMAT_R8G8B8A8_UNORM:
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        case DXGI_FORMAT_B8G8R8A8_UNORM:
        case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        case DXGI_FORMAT_B8G8R8X8_UNORM:
            return 4;
        default:
            FIXME("Unhandled format %#x.\n", format);
            return 0;
    }
}

/* FIXME: the glyph style and the palette are ignored */
static void STDMETHODCALLTYPE d2d_private_factory_DrawText(ID2D1PrivateFactory *iface, ID2D1RenderTarget *target,
        const WCHAR *text, UINT32 length, IDWriteTextFormat *format, const D2D1_RECT_F *rect, ID2D1Brush *brush,
        IUnknown *glyph_style, UINT32 palette, D2D1_DRAW_TEXT_OPTIONS options, DWRITE_MEASURING_MODE measuring_mode)
{
    ID2D1RenderTarget_DrawText(target, text, length, format, rect, brush, options, measuring_mode);
}

static void STDMETHODCALLTYPE d2d_private_factory_DrawTextLayout(ID2D1PrivateFactory *iface, ID2D1RenderTarget *target,
        D2D1_POINT_2F origin, IDWriteTextLayout *layout, ID2D1Brush *brush, IUnknown *glyph_style, UINT32 palette,
        D2D1_DRAW_TEXT_OPTIONS options)
{
    ID2D1RenderTarget_DrawTextLayout(target, origin, layout, brush, options);
}

static void STDMETHODCALLTYPE d2d_private_factory_EnterLock(ID2D1PrivateFactory *iface)
{
    ID2D1Multithread_Enter(&impl_from_ID2D1PrivateFactory(iface)->ID2D1Multithread_iface);
}

static void STDMETHODCALLTYPE d2d_private_factory_LeaveLock(ID2D1PrivateFactory *iface)
{
    ID2D1Multithread_Leave(&impl_from_ID2D1PrivateFactory(iface)->ID2D1Multithread_iface);
}

static BOOL STDMETHODCALLTYPE d2d_private_factory_IsOwnedByCurrentThreadInternal(ID2D1PrivateFactory *iface)
{
    const struct d2d_factory *factory = impl_from_ID2D1PrivateFactory(iface);

    return factory->cs.OwningThread == ULongToHandle(GetCurrentThreadId());
}

const struct ID2D1PrivateFactoryVtbl d2d_private_factory_vtbl =
{
    d2d_private_factory_QueryInterface,
    d2d_private_factory_AddRef,
    d2d_private_factory_Release,
    d2d_private_factory_CreateGeometryFromRectangles,
    d2d_private_factory_CreateCombinedGeometry,
    d2d_private_factory_GenerateGradientPixels,
    d2d_private_factory_ControlOfferReclaim,
    d2d_private_factory_SetFastStrokeTessellatorEnabled,
    d2d_private_factory_SetDpiDependentOptimizationsEnabled,
    d2d_private_factory_SetVisualVerificationTestFeatures,
    d2d_private_factory_RegisterParameterizedEffect,
    d2d_private_factory_SetInternalDeviceCreationFlags,
    d2d_private_factory_GetInternalDeviceCreationFlags,
    d2d_private_factory_SetEtwEnableBits,
    d2d_private_factory_GetEtwEnableBits,
    d2d_private_factory_CreatePrivateDevice,
    d2d_private_factory_GetDXGIFormatSize,
    d2d_private_factory_DrawText,
    d2d_private_factory_DrawTextLayout,
    d2d_private_factory_EnterLock,
    d2d_private_factory_LeaveLock,
    d2d_private_factory_IsOwnedByCurrentThreadInternal,
};

/* Device */

static inline struct d2d_device *impl_from_ID2D1PrivateDevice(ID2D1PrivateDevice *iface)
{
    return CONTAINING_RECORD(iface, struct d2d_device, ID2D1PrivateDevice_iface);
}

static HRESULT STDMETHODCALLTYPE d2d_private_device_QueryInterface(ID2D1PrivateDevice *iface, REFIID iid, void **out)
{
    return ID2D1Device6_QueryInterface(&impl_from_ID2D1PrivateDevice(iface)->ID2D1Device6_iface, iid, out);
}

static ULONG STDMETHODCALLTYPE d2d_private_device_AddRef(ID2D1PrivateDevice *iface)
{
    return ID2D1Device6_AddRef(&impl_from_ID2D1PrivateDevice(iface)->ID2D1Device6_iface);
}

static ULONG STDMETHODCALLTYPE d2d_private_device_Release(ID2D1PrivateDevice *iface)
{
    return ID2D1Device6_Release(&impl_from_ID2D1PrivateDevice(iface)->ID2D1Device6_iface);
}

/* TODO: the layout of the resource usage is unknown */
static void STDMETHODCALLTYPE d2d_private_device_GetResourceUsage(ID2D1PrivateDevice *iface, void *usage)
{
    FIXME("iface %p, usage %p stub!\n", iface, usage);
}

static void STDMETHODCALLTYPE d2d_private_device_FlushD3DDevice(ID2D1PrivateDevice *iface)
{
    struct d2d_device *device = impl_from_ID2D1PrivateDevice(iface);
    ID3D11DeviceContext *context;
    ID3D11Device *d3d_device;

    TRACE("iface %p.\n", iface);

    if (FAILED(IDXGIDevice_QueryInterface(device->dxgi_device, &IID_ID3D11Device, (void **)&d3d_device)))
        return;
    ID3D11Device_GetImmediateContext(d3d_device, &context);
    ID3D11DeviceContext_Flush(context);
    ID3D11DeviceContext_Release(context);
    ID3D11Device_Release(d3d_device);
}

/* Nothing is kept for later use, so nothing can be freed */
static void STDMETHODCALLTYPE d2d_private_device_ClearResources(ID2D1PrivateDevice *iface, UINT32 msec_since_use,
        UINT64 size, BOOL *more)
{
    TRACE("iface %p, msec_since_use %u, size %s, more %p.\n", iface, msec_since_use, wine_dbgstr_longlong(size), more);

    if (more)
        *more = FALSE;
}

static void STDMETHODCALLTYPE d2d_private_device_ClearProtectedResources(ID2D1PrivateDevice *iface)
{
    TRACE("iface %p.\n", iface);
}

/* TODO: depth buffers of the compositor */
static HRESULT STDMETHODCALLTYPE d2d_private_device_CreateDepthBuffer(ID2D1PrivateDevice *iface, D2D1_SIZE_U size,
        BOOL flag, IUnknown **buffer)
{
    FIXME("iface %p, size %ux%u stub!\n", iface, size.width, size.height);

    *buffer = NULL;
    return E_NOTIMPL;
}

static void STDMETHODCALLTYPE d2d_private_device_SetMapDefaultTextureEnabled(ID2D1PrivateDevice *iface, BOOL enable)
{
    TRACE("iface %p, enable %#x.\n", iface, enable);
}

static void STDMETHODCALLTYPE d2d_private_device_LogEncodeEvent(ID2D1PrivateDevice *iface, UINT32 event, ID2D1Image *image,
        RECT rect)
{
    TRACE("iface %p, event %#x.\n", iface, event);
}

static void STDMETHODCALLTYPE d2d_private_device_SetPrivateDxgiFormatSupportOverrides(ID2D1PrivateDevice *iface,
        const DXGI_FORMAT *formats, const UINT32 *support, UINT32 count)
{
    FIXME("iface %p, count %u stub!\n", iface, count);
}

static UINT32 STDMETHODCALLTYPE d2d_private_device_GetPrivateDeviceOptions(ID2D1PrivateDevice *iface)
{
    return impl_from_ID2D1PrivateDevice(iface)->private_options;
}

static void STDMETHODCALLTYPE d2d_private_device_SetPixelCountingThreshold(ID2D1PrivateDevice *iface,
        const UINT32 *threshold)
{
    TRACE("iface %p, threshold %p.\n", iface, threshold);
}

/* TODO: weak references to resources */
static HRESULT STDMETHODCALLTYPE d2d_private_device_CreateResourceWeakReference(ID2D1PrivateDevice *iface,
        ID2D1Resource *resource, IUnknown **reference)
{
    FIXME("iface %p, resource %p stub!\n", iface, resource);

    *reference = NULL;
    return E_NOTIMPL;
}

const struct ID2D1PrivateDeviceVtbl d2d_private_device_vtbl =
{
    d2d_private_device_QueryInterface,
    d2d_private_device_AddRef,
    d2d_private_device_Release,
    d2d_private_device_GetResourceUsage,
    d2d_private_device_FlushD3DDevice,
    d2d_private_device_ClearResources,
    d2d_private_device_ClearProtectedResources,
    d2d_private_device_CreateDepthBuffer,
    d2d_private_device_SetMapDefaultTextureEnabled,
    d2d_private_device_LogEncodeEvent,
    d2d_private_device_SetPrivateDxgiFormatSupportOverrides,
    d2d_private_device_GetPrivateDeviceOptions,
    d2d_private_device_SetPixelCountingThreshold,
    d2d_private_device_CreateResourceWeakReference,
};

/* Device context */

static inline struct d2d_device_context *impl_from_compositor_context(ID2D1PrivateCompositorDeviceContext *iface)
{
    return CONTAINING_RECORD(iface, struct d2d_device_context, ID2D1PrivateCompositorDeviceContext_iface);
}

void d2d_device_context_discard_compositor(struct d2d_device_context *context)
{
    struct d2d_compositor_state *state = &context->compositor;

    while (state->renderer_count)
    {
        ID2D1PrivateCompositorRenderer *renderer = state->renderers[--state->renderer_count].renderer;

        renderer->lpVtbl->Release(renderer);
    }
    free(state->renderers);
    state->renderers = NULL;
    state->renderers_size = 0;
}

static void d2d_clip_rect(D3D11_RECT *rect, const D2D1_RECT_F *clip)
{
    rect->left = max(rect->left, (LONG)floorf(clip->left));
    rect->top = max(rect->top, (LONG)floorf(clip->top));
    rect->right = max(rect->left, min(rect->right, (LONG)ceilf(clip->right)));
    rect->bottom = max(rect->top, min(rect->bottom, (LONG)ceilf(clip->bottom)));
}

/* The clip of the compositor's primitives also holds for the Direct2D calls between them */
void d2d_device_context_clip_to_compositor(const struct d2d_device_context *context, D3D11_RECT *rect)
{
    if (context->compositor.clipped)
        d2d_clip_rect(rect, &context->compositor.clip);
}

/* The compositor draws through Direct3D itself, it finds the target, the viewport and the clip already set */
HRESULT d2d_device_context_render_compositor(struct d2d_device_context *context)
{
    struct d2d_compositor_state *state = &context->compositor;
    const struct d2d_bitmap *bitmap = context->target.bitmap;
    ID3D11DeviceContext1 *d3d_context;
    D3D11_VIEWPORT viewport = {0};
    D3D11_RECT scissor;
    HRESULT hr = S_OK;
    size_t i;

    if (!state->renderer_count)
        return S_OK;
    if (context->target.type != D2D_TARGET_BITMAP || !bitmap->rtv)
    {
        d2d_device_context_discard_compositor(context);
        return D2DERR_WRONG_STATE;
    }

    d2d_device_context_state_out(context);

    viewport.Width = bitmap->pixel_size.width;
    viewport.Height = bitmap->pixel_size.height;
    viewport.MaxDepth = 1.0f;

    ID3D11Device1_GetImmediateContext1(context->d3d_device, &d3d_context);
    for (i = 0; i < state->renderer_count && SUCCEEDED(hr); ++i)
    {
        const struct d2d_compositor_primitives *primitives = &state->renderers[i];

        SetRect(&scissor, 0, 0, bitmap->pixel_size.width, bitmap->pixel_size.height);
        if (primitives->clipped)
            d2d_clip_rect(&scissor, &primitives->clip);
        ID3D11DeviceContext1_OMSetRenderTargets(d3d_context, 1, &bitmap->rtv, NULL);
        ID3D11DeviceContext1_RSSetViewports(d3d_context, 1, &viewport);
        ID3D11DeviceContext1_RSSetScissorRects(d3d_context, 1, &scissor);
        hr = primitives->renderer->lpVtbl->Render(primitives->renderer);
    }
    if (FAILED(hr))
        WARN("The compositor failed to draw, hr %#lx.\n", hr);
    ID3D11DeviceContext1_OMSetRenderTargets(d3d_context, 0, NULL, NULL);
    ID3D11DeviceContext1_Release(d3d_context);

    d2d_device_context_discard_compositor(context);
    return hr;
}

static HRESULT STDMETHODCALLTYPE d2d_compositor_context_QueryInterface(ID2D1PrivateCompositorDeviceContext *iface,
        REFIID iid, void **out)
{
    return ID2D1DeviceContext6_QueryInterface(&impl_from_compositor_context(iface)->ID2D1DeviceContext6_iface, iid, out);
}

static ULONG STDMETHODCALLTYPE d2d_compositor_context_AddRef(ID2D1PrivateCompositorDeviceContext *iface)
{
    return ID2D1DeviceContext6_AddRef(&impl_from_compositor_context(iface)->ID2D1DeviceContext6_iface);
}

static ULONG STDMETHODCALLTYPE d2d_compositor_context_Release(ID2D1PrivateCompositorDeviceContext *iface)
{
    return ID2D1DeviceContext6_Release(&impl_from_compositor_context(iface)->ID2D1DeviceContext6_iface);
}

/* TODO: command lists of the compositor */
static HRESULT STDMETHODCALLTYPE d2d_compositor_context_CreateCompositorCommandList(
        ID2D1PrivateCompositorDeviceContext *iface, IUnknown *vertices, IUnknown *indices, ID2D1Bitmap **bitmaps1,
        UINT32 count1, ID2D1Bitmap **bitmaps2, UINT32 count2, IUnknown **properties, UINT32 property_count, IUnknown **list)
{
    FIXME("iface %p stub!\n", iface);

    *list = NULL;
    return E_NOTIMPL;
}

static void STDMETHODCALLTYPE d2d_compositor_context_DrawCompositorCommandList(ID2D1PrivateCompositorDeviceContext *iface,
        IUnknown *list, float opacity, const D2D1_MATRIX_4X4_F *transform, UINT32 options, UINT32 count)
{
    FIXME("iface %p, list %p stub!\n", iface, list);
}

static HRESULT STDMETHODCALLTYPE d2d_compositor_context_CreatePrimitiveProperties(
        ID2D1PrivateCompositorDeviceContext *iface, IUnknown **properties)
{
    FIXME("iface %p stub!\n", iface);

    *properties = NULL;
    return E_NOTIMPL;
}

static void STDMETHODCALLTYPE d2d_compositor_context_SetPrimitiveColor(ID2D1PrivateCompositorDeviceContext *iface,
        IUnknown *properties, const D2D1_COLOR_F *color)
{
    FIXME("iface %p, properties %p stub!\n", iface, properties);
}

static void STDMETHODCALLTYPE d2d_compositor_context_SetTargetAndDepthBuffer(ID2D1PrivateCompositorDeviceContext *iface,
        ID2D1Image *target, IUnknown *depth_buffer)
{
    struct d2d_device_context *context = impl_from_compositor_context(iface);

    TRACE("iface %p, target %p, depth_buffer %p.\n", iface, target, depth_buffer);

    if (depth_buffer)
        FIXME("Ignoring depth buffer %p.\n", depth_buffer);
    ID2D1DeviceContext6_SetTarget(&context->ID2D1DeviceContext6_iface, target);
}

static void STDMETHODCALLTYPE d2d_compositor_context_GetDepthBuffer(ID2D1PrivateCompositorDeviceContext *iface,
        IUnknown **depth_buffer)
{
    TRACE("iface %p, depth_buffer %p.\n", iface, depth_buffer);

    *depth_buffer = NULL;
}

static void STDMETHODCALLTYPE d2d_compositor_context_SetGuardRect(ID2D1PrivateCompositorDeviceContext *iface,
        ID2D1Bitmap *bitmap, const RECT *rect)
{
    struct d2d_device_context *context = impl_from_compositor_context(iface);
    struct d2d_bitmap *object = unsafe_impl_from_ID2D1Bitmap(bitmap);
    ILiberNTGuardedDevice *device;
    ID3D11Texture2D *texture;

    TRACE("iface %p, bitmap %p, rect %s.\n", iface, bitmap, wine_dbgstr_rect(rect));

    if (!object || FAILED(ID3D11Resource_QueryInterface(object->resource, &IID_ID3D11Texture2D, (void **)&texture)))
        return;
    if (SUCCEEDED(ID3D11Device1_QueryInterface(context->d3d_device, &IID_ILiberNTGuardedDevice, (void **)&device)))
    {
        device->lpVtbl->SetGuardRect(device, texture, rect);
        device->lpVtbl->Release(device);
    }
    ID3D11Texture2D_Release(texture);
}

static void STDMETHODCALLTYPE d2d_compositor_context_SetPrimitiveClip(ID2D1PrivateCompositorDeviceContext *iface,
        const D2D1_RECT_F *rect, D2D1_ANTIALIAS_MODE mode)
{
    struct d2d_device_context *context = impl_from_compositor_context(iface);

    TRACE("iface %p, rect %s, mode %#x.\n", iface, debug_d2d_rect_f(rect), mode);

    context->compositor.clipped = rect != NULL;
    if (rect)
        context->compositor.clip = *rect;
}

static void STDMETHODCALLTYPE d2d_compositor_context_QueryBatchingState(ID2D1PrivateCompositorDeviceContext *iface,
        void *state)
{
    FIXME("iface %p, state %p stub!\n", iface, state);
}

static HRESULT STDMETHODCALLTYPE d2d_compositor_context_CreateSharedAtlasBitmap(ID2D1PrivateCompositorDeviceContext *iface,
        ID2D1Bitmap1 *atlas, const D2D1_BITMAP_PROPERTIES1 *desc, ID2D1Bitmap1 **bitmap)
{
    struct d2d_device_context *context = impl_from_compositor_context(iface);
    IDXGISurface *surface;
    HRESULT hr;

    TRACE("iface %p, atlas %p, desc %p, bitmap %p.\n", iface, atlas, desc, bitmap);

    *bitmap = NULL;
    if (FAILED(hr = ID2D1Bitmap1_GetSurface(atlas, &surface)))
        return hr;
    hr = ID2D1DeviceContext6_CreateBitmapFromDxgiSurface(&context->ID2D1DeviceContext6_iface, surface, desc, bitmap);
    IDXGISurface_Release(surface);
    if (FAILED(hr))
        WARN("Failed to share the atlas, hr %#lx.\n", hr);
    return hr;
}

static HRESULT STDMETHODCALLTYPE d2d_compositor_context_PresentDWM(ID2D1PrivateCompositorDeviceContext *iface,
        IUnknown *swapchain, UINT32 interval, UINT32 flags, const RECT *dirty, UINT32 dirty_count, const void *scroll,
        UINT32 scroll_count, IDXGIResource *resource, UINT32 present_flags)
{
    FIXME("iface %p, swapchain %p stub!\n", iface, swapchain);

    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE d2d_compositor_context_PresentMultiplaneOverlay(ID2D1PrivateCompositorDeviceContext *iface,
        IUnknown *swapchain, UINT32 interval, UINT32 flags, UINT32 metadata_type, const void *metadata, const void *planes,
        UINT32 plane_count)
{
    FIXME("iface %p, swapchain %p stub!\n", iface, swapchain);

    return E_NOTIMPL;
}

static void STDMETHODCALLTYPE d2d_compositor_context_DrawCompositorPrimitives(ID2D1PrivateCompositorDeviceContext *iface,
        ID2D1PrivateCompositorRenderer *renderer)
{
    struct d2d_device_context *context = impl_from_compositor_context(iface);
    struct d2d_compositor_state *state = &context->compositor;

    TRACE("iface %p, renderer %p.\n", iface, renderer);

    if (!d2d_array_reserve((void **)&state->renderers, &state->renderers_size, state->renderer_count + 1,
            sizeof(*state->renderers)))
    {
        d2d_device_context_set_error(context, E_OUTOFMEMORY);
        return;
    }
    renderer->lpVtbl->AddRef(renderer);
    state->renderers[state->renderer_count].renderer = renderer;
    state->renderers[state->renderer_count].clip = state->clip;
    state->renderers[state->renderer_count++].clipped = state->clipped;
}

static HRESULT STDMETHODCALLTYPE d2d_compositor_context_CreateCompositorCommandListWithBounds(
        ID2D1PrivateCompositorDeviceContext *iface, IUnknown *vertices, IUnknown *indices, ID2D1Bitmap **bitmaps1,
        UINT32 count1, ID2D1Bitmap **bitmaps2, UINT32 count2, IUnknown **properties, UINT32 property_count,
        const D2D1_RECT_F *bounds, IUnknown **list)
{
    FIXME("iface %p stub!\n", iface);

    *list = NULL;
    return E_NOTIMPL;
}

static void STDMETHODCALLTYPE d2d_compositor_context_SetInkRenderingHint(ID2D1PrivateCompositorDeviceContext *iface,
        UINT32 hint)
{
    TRACE("iface %p, hint %#x.\n", iface, hint);
}

static UINT32 STDMETHODCALLTYPE d2d_compositor_context_GetInkRenderingHint(ID2D1PrivateCompositorDeviceContext *iface)
{
    return 0;
}

static HRESULT STDMETHODCALLTYPE d2d_compositor_context_SignalFence(ID2D1PrivateCompositorDeviceContext *iface,
        IUnknown *fence, UINT64 value)
{
    FIXME("iface %p, fence %p, value %s stub!\n", iface, fence, wine_dbgstr_longlong(value));

    return E_NOTIMPL;
}

const struct ID2D1PrivateCompositorDeviceContextVtbl d2d_compositor_context_vtbl =
{
    d2d_compositor_context_QueryInterface,
    d2d_compositor_context_AddRef,
    d2d_compositor_context_Release,
    d2d_compositor_context_CreateCompositorCommandList,
    d2d_compositor_context_DrawCompositorCommandList,
    d2d_compositor_context_CreatePrimitiveProperties,
    d2d_compositor_context_SetPrimitiveColor,
    d2d_compositor_context_SetTargetAndDepthBuffer,
    d2d_compositor_context_GetDepthBuffer,
    d2d_compositor_context_SetGuardRect,
    d2d_compositor_context_SetPrimitiveClip,
    d2d_compositor_context_QueryBatchingState,
    d2d_compositor_context_CreateSharedAtlasBitmap,
    d2d_compositor_context_PresentDWM,
    d2d_compositor_context_PresentMultiplaneOverlay,
    d2d_compositor_context_DrawCompositorPrimitives,
    d2d_compositor_context_CreateCompositorCommandListWithBounds,
    d2d_compositor_context_SetInkRenderingHint,
    d2d_compositor_context_GetInkRenderingHint,
    d2d_compositor_context_SignalFence,
};
