/*
 * PROJECT:     LiberNT Direct2D
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Color contexts made from a color space, an ICC profile, a DXGI color space or a simple profile
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "d2d1_private.h"
#include "wincodec.h"
#include <lcms2.h>

WINE_DEFAULT_DEBUG_CHANNEL(d2d);

#define D2D_ICC_HEADER_SIZE 128
#define D2D_ICC_MODEL_OFFSET 52
#define D2D_ICC_MODEL_SRGB 0x73524742u
#define D2D_EXIF_COLOR_SPACE_SRGB 1
#define D2D_EXIF_COLOR_SPACE_ADOBE_RGB 2
#define D2D_ICC_MANUFACTURER_IEC 0x49454320u

enum d2d_standard_profile
{
    D2D_STANDARD_PROFILE_SRGB,
    D2D_STANDARD_PROFILE_SCRGB,
    D2D_STANDARD_PROFILE_ADOBE_RGB,
    D2D_STANDARD_PROFILE_COUNT,
};

struct d2d_standard_profile_bytes
{
    INIT_ONCE once;
    BYTE *data;
    UINT32 size;
};

static struct d2d_standard_profile_bytes d2d_standard_profiles[D2D_STANDARD_PROFILE_COUNT] =
{
    { INIT_ONCE_STATIC_INIT },
    { INIT_ONCE_STATIC_INIT },
    { INIT_ONCE_STATIC_INIT },
};

static inline struct d2d_color_context *impl_from_ID2D1ColorContext1(ID2D1ColorContext1 *iface)
{
    return CONTAINING_RECORD(iface, struct d2d_color_context, ID2D1ColorContext1_iface);
}

static HRESULT STDMETHODCALLTYPE d2d_color_context_QueryInterface(ID2D1ColorContext1 *iface, REFIID iid, void **out)
{
    TRACE("iface %p, iid %s, out %p.\n", iface, debugstr_guid(iid), out);

    if (IsEqualGUID(iid, &IID_ID2D1ColorContext1)
            || IsEqualGUID(iid, &IID_ID2D1ColorContext)
            || IsEqualGUID(iid, &IID_ID2D1Resource)
            || IsEqualGUID(iid, &IID_IUnknown))
    {
        ID2D1ColorContext1_AddRef(iface);
        *out = iface;
        return S_OK;
    }

    WARN("%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid(iid));

    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE d2d_color_context_AddRef(ID2D1ColorContext1 *iface)
{
    struct d2d_color_context *context = impl_from_ID2D1ColorContext1(iface);
    ULONG refcount = InterlockedIncrement(&context->refcount);

    TRACE("%p increasing refcount to %lu.\n", iface, refcount);

    assert(refcount > 1);
    return refcount;
}

static ULONG STDMETHODCALLTYPE d2d_color_context_Release(ID2D1ColorContext1 *iface)
{
    struct d2d_color_context *context = impl_from_ID2D1ColorContext1(iface);
    ULONG refcount = InterlockedDecrement(&context->refcount);

    TRACE("%p decreasing refcount to %lu.\n", iface, refcount);

    assert(refcount != ~0u);
    if (!refcount)
    {
        assert(!context->profile == !context->profile_size);
        free(context->profile);
        ID2D1Factory_Release(context->factory);
        free(context);
    }

    return refcount;
}

static void STDMETHODCALLTYPE d2d_color_context_GetFactory(ID2D1ColorContext1 *iface, ID2D1Factory **factory)
{
    struct d2d_color_context *context = impl_from_ID2D1ColorContext1(iface);

    TRACE("iface %p, factory %p.\n", iface, factory);

    ID2D1Factory_AddRef(*factory = context->factory);
}

static D2D1_COLOR_SPACE STDMETHODCALLTYPE d2d_color_context_GetColorSpace(ID2D1ColorContext1 *iface)
{
    struct d2d_color_context *context = impl_from_ID2D1ColorContext1(iface);

    TRACE("iface %p.\n", iface);

    return context->space;
}

static UINT32 STDMETHODCALLTYPE d2d_color_context_GetProfileSize(ID2D1ColorContext1 *iface)
{
    struct d2d_color_context *context = impl_from_ID2D1ColorContext1(iface);

    TRACE("iface %p.\n", iface);

    return context->profile_size;
}

static HRESULT STDMETHODCALLTYPE d2d_color_context_GetProfile(ID2D1ColorContext1 *iface, BYTE *profile, UINT32 size)
{
    struct d2d_color_context *context = impl_from_ID2D1ColorContext1(iface);

    TRACE("iface %p, profile %p, size %u.\n", iface, profile, size);

    if (!profile && size)
        return E_INVALIDARG;

    if (size < context->profile_size)
    {
        if (size)
            memset(profile, 0, size);
        return D2DERR_INSUFFICIENT_BUFFER;
    }

    if (context->profile_size)
    {
        assert(profile);
        memcpy(profile, context->profile, context->profile_size);
    }

    return S_OK;
}

static D2D1_COLOR_CONTEXT_TYPE STDMETHODCALLTYPE d2d_color_context_GetColorContextType(ID2D1ColorContext1 *iface)
{
    struct d2d_color_context *context = impl_from_ID2D1ColorContext1(iface);

    TRACE("iface %p.\n", iface);

    return context->type;
}

static DXGI_COLOR_SPACE_TYPE STDMETHODCALLTYPE d2d_color_context_GetDXGIColorSpace(ID2D1ColorContext1 *iface)
{
    struct d2d_color_context *context = impl_from_ID2D1ColorContext1(iface);

    TRACE("iface %p.\n", iface);

    return context->dxgi_space;
}

static HRESULT STDMETHODCALLTYPE d2d_color_context_GetSimpleColorProfile(ID2D1ColorContext1 *iface,
        D2D1_SIMPLE_COLOR_PROFILE *simple_profile)
{
    struct d2d_color_context *context = impl_from_ID2D1ColorContext1(iface);

    TRACE("iface %p, simple_profile %p.\n", iface, simple_profile);

    if (!simple_profile)
        return E_INVALIDARG;

    if (context->type != D2D1_COLOR_CONTEXT_TYPE_SIMPLE)
    {
        memset(simple_profile, 0, sizeof(*simple_profile));
        return E_INVALIDARG;
    }

    *simple_profile = context->simple_profile;
    return S_OK;
}

static const struct ID2D1ColorContext1Vtbl d2d_color_context_vtbl =
{
    d2d_color_context_QueryInterface,
    d2d_color_context_AddRef,
    d2d_color_context_Release,
    d2d_color_context_GetFactory,
    d2d_color_context_GetColorSpace,
    d2d_color_context_GetProfileSize,
    d2d_color_context_GetProfile,
    d2d_color_context_GetColorContextType,
    d2d_color_context_GetDXGIColorSpace,
    d2d_color_context_GetSimpleColorProfile,
};

static HRESULT d2d_color_context_alloc(ID2D1Factory *factory, D2D1_COLOR_CONTEXT_TYPE type,
        struct d2d_color_context **context)
{
    struct d2d_color_context *object;

    assert(factory);

    if (!(object = calloc(1, sizeof(*object))))
        return E_OUTOFMEMORY;

    object->ID2D1ColorContext1_iface.lpVtbl = &d2d_color_context_vtbl;
    object->refcount = 1;
    ID2D1Factory_AddRef(object->factory = factory);
    object->type = type;
    object->space = D2D1_COLOR_SPACE_CUSTOM;
    object->dxgi_space = DXGI_COLOR_SPACE_CUSTOM;

    *context = object;
    return S_OK;
}

static D2D1_COLOR_SPACE d2d_color_context_space_from_profile(const BYTE *profile, UINT32 profile_size)
{
    UINT32 model;

    assert(profile_size >= D2D_ICC_HEADER_SIZE);

    model = ((UINT32)profile[D2D_ICC_MODEL_OFFSET] << 24) | ((UINT32)profile[D2D_ICC_MODEL_OFFSET + 1] << 16)
            | ((UINT32)profile[D2D_ICC_MODEL_OFFSET + 2] << 8) | profile[D2D_ICC_MODEL_OFFSET + 3];
    if (model == D2D_ICC_MODEL_SRGB)
        return D2D1_COLOR_SPACE_SRGB;

    /* TODO: recognize the scRGB profile model; such a profile stays custom */
    return D2D1_COLOR_SPACE_CUSTOM;
}

static cmsHPROFILE d2d_create_standard_profile(enum d2d_standard_profile index)
{
    static const cmsCIExyY d65 = { 0.3127, 0.3290, 1.0 };
    static const cmsCIExyYTRIPLE srgb_primaries =
    {
        { 0.6400, 0.3300, 1.0 },
        { 0.3000, 0.6000, 1.0 },
        { 0.1500, 0.0600, 1.0 },
    };
    static const cmsCIExyYTRIPLE adobe_rgb_primaries =
    {
        { 0.6400, 0.3300, 1.0 },
        { 0.2100, 0.7100, 1.0 },
        { 0.1500, 0.0600, 1.0 },
    };
    cmsToneCurve *curves[3];
    cmsHPROFILE profile;

    if (index == D2D_STANDARD_PROFILE_SRGB)
    {
        if ((profile = cmsCreate_sRGBProfile()))
        {
            cmsSetHeaderManufacturer(profile, D2D_ICC_MANUFACTURER_IEC);
            cmsSetHeaderModel(profile, D2D_ICC_MODEL_SRGB);
        }
        return profile;
    }

    assert(index == D2D_STANDARD_PROFILE_SCRGB || index == D2D_STANDARD_PROFILE_ADOBE_RGB);
    /* FIXME: INFO_NEEDED the scRGB profile Windows reports; this one is linear with sRGB primaries and no model */
    if (!(curves[0] = cmsBuildGamma(NULL, index == D2D_STANDARD_PROFILE_SCRGB ? 1.0 : 563.0 / 256.0)))
        return NULL;
    curves[1] = curves[0];
    curves[2] = curves[0];
    profile = cmsCreateRGBProfile(&d65, index == D2D_STANDARD_PROFILE_SCRGB ? &srgb_primaries : &adobe_rgb_primaries,
            curves);
    cmsFreeToneCurve(curves[0]);
    return profile;
}

static BOOL WINAPI d2d_standard_profile_initonce(INIT_ONCE *once, void *param, void **context)
{
    enum d2d_standard_profile index = (enum d2d_standard_profile)(ULONG_PTR)param;
    struct d2d_standard_profile_bytes *bytes = &d2d_standard_profiles[index];
    cmsUInt32Number size = 0;
    cmsHPROFILE profile;
    BYTE *data = NULL;
    BOOL ret = FALSE;

    assert(index < D2D_STANDARD_PROFILE_COUNT);
    assert(!bytes->data);
    if (!(profile = d2d_create_standard_profile(index)))
        return FALSE;
    if (cmsSaveProfileToMem(profile, NULL, &size) && size >= D2D_ICC_HEADER_SIZE && (data = malloc(size))
            && cmsSaveProfileToMem(profile, data, &size))
    {
        assert(size >= D2D_ICC_HEADER_SIZE);
        bytes->data = data;
        bytes->size = size;
        ret = TRUE;
    }
    else
    {
        free(data);
    }
    cmsCloseProfile(profile);
    return ret;
}

static HRESULT d2d_get_standard_profile(enum d2d_standard_profile index, const BYTE **data, UINT32 *size)
{
    struct d2d_standard_profile_bytes *bytes = &d2d_standard_profiles[index];

    assert(index < D2D_STANDARD_PROFILE_COUNT);
    if (!InitOnceExecuteOnce(&bytes->once, d2d_standard_profile_initonce, (void *)(ULONG_PTR)index, NULL))
        return E_OUTOFMEMORY;
    assert(bytes->data);
    assert(bytes->size >= D2D_ICC_HEADER_SIZE);
    *data = bytes->data;
    *size = bytes->size;
    return S_OK;
}

HRESULT d2d_color_context_create_from_profile(ID2D1Factory *factory, D2D1_COLOR_SPACE space,
        const BYTE *profile, UINT32 profile_size, ID2D1ColorContext **color_context)
{
    struct d2d_color_context *object;
    HRESULT hr;

    *color_context = NULL;

    switch (space)
    {
        case D2D1_COLOR_SPACE_SRGB:
        case D2D1_COLOR_SPACE_SCRGB:
            break;

        case D2D1_COLOR_SPACE_CUSTOM:
            if (!profile || profile_size < D2D_ICC_HEADER_SIZE)
            {
                WARN("Invalid profile %p, size %u.\n", profile, profile_size);
                return E_INVALIDARG;
            }
            break;

        default:
            WARN("Invalid color space %#x.\n", space);
            return E_INVALIDARG;
    }

    if (space != D2D1_COLOR_SPACE_CUSTOM && FAILED(hr = d2d_get_standard_profile(space == D2D1_COLOR_SPACE_SRGB
            ? D2D_STANDARD_PROFILE_SRGB : D2D_STANDARD_PROFILE_SCRGB, &profile, &profile_size)))
        return hr;

    if (FAILED(hr = d2d_color_context_alloc(factory, D2D1_COLOR_CONTEXT_TYPE_ICC, &object)))
        return hr;

    if (!(object->profile = malloc(profile_size)))
    {
        ID2D1ColorContext1_Release(&object->ID2D1ColorContext1_iface);
        return E_OUTOFMEMORY;
    }
    memcpy(object->profile, profile, profile_size);
    object->profile_size = profile_size;

    if (space == D2D1_COLOR_SPACE_CUSTOM)
        object->space = d2d_color_context_space_from_profile(profile, profile_size);
    else
        object->space = space;

    TRACE("Created color context %p, space %#x, profile size %u.\n", object, object->space, object->profile_size);
    *color_context = (ID2D1ColorContext *)&object->ID2D1ColorContext1_iface;
    return S_OK;
}

static HRESULT d2d_read_profile_file(const WCHAR *filename, BYTE **data, UINT32 *size)
{
    LARGE_INTEGER length;
    HANDLE file;
    HRESULT hr = S_OK;
    DWORD read = 0;
    BYTE *buffer;

    *data = NULL;
    *size = 0;

    file = CreateFileW(filename, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return HRESULT_FROM_WIN32(GetLastError());

    if (!GetFileSizeEx(file, &length))
        hr = HRESULT_FROM_WIN32(GetLastError());
    else if (length.QuadPart < D2D_ICC_HEADER_SIZE || length.QuadPart > MAXDWORD)
        hr = E_INVALIDARG;

    if (FAILED(hr))
    {
        CloseHandle(file);
        return hr;
    }

    if (!(buffer = malloc(length.LowPart)))
    {
        CloseHandle(file);
        return E_OUTOFMEMORY;
    }

    if (!ReadFile(file, buffer, length.LowPart, &read, NULL))
        hr = HRESULT_FROM_WIN32(GetLastError());
    else if (read != length.LowPart)
        hr = HRESULT_FROM_WIN32(ERROR_HANDLE_EOF);
    CloseHandle(file);

    if (FAILED(hr))
    {
        free(buffer);
        return hr;
    }

    *data = buffer;
    *size = length.LowPart;
    return S_OK;
}

HRESULT d2d_color_context_create_from_file(ID2D1Factory *factory, const WCHAR *filename,
        ID2D1ColorContext **color_context)
{
    UINT32 size;
    BYTE *data;
    HRESULT hr;

    *color_context = NULL;

    if (!filename)
        return E_INVALIDARG;

    if (FAILED(hr = d2d_read_profile_file(filename, &data, &size)))
    {
        WARN("Failed to read profile %s, hr %#lx.\n", debugstr_w(filename), hr);
        return hr;
    }

    hr = d2d_color_context_create_from_profile(factory, D2D1_COLOR_SPACE_CUSTOM, data, size, color_context);
    free(data);
    return hr;
}

HRESULT d2d_color_context_create_from_wic(ID2D1Factory *factory, IWICColorContext *wic_color_context,
        ID2D1ColorContext **color_context)
{
    const BYTE *standard_profile;
    UINT32 standard_size;
    WICColorContextType type;
    UINT exif_space;
    UINT size = 0;
    BYTE *data;
    HRESULT hr;

    *color_context = NULL;

    if (!wic_color_context)
        return E_INVALIDARG;

    if (FAILED(hr = IWICColorContext_GetType(wic_color_context, &type)))
        return hr;

    if (type == WICColorContextExifColorSpace)
    {
        if (FAILED(hr = IWICColorContext_GetExifColorSpace(wic_color_context, &exif_space)))
            return hr;
        if (exif_space == D2D_EXIF_COLOR_SPACE_SRGB)
            return d2d_color_context_create_from_profile(factory, D2D1_COLOR_SPACE_SRGB, NULL, 0, color_context);
        if (exif_space == D2D_EXIF_COLOR_SPACE_ADOBE_RGB)
        {
            if (FAILED(hr = d2d_get_standard_profile(D2D_STANDARD_PROFILE_ADOBE_RGB, &standard_profile,
                    &standard_size)))
                return hr;
            return d2d_color_context_create_from_profile(factory, D2D1_COLOR_SPACE_CUSTOM, standard_profile,
                    standard_size, color_context);
        }

        WARN("Reserved EXIF color space %u.\n", exif_space);
        return E_INVALIDARG;
    }

    if (type != WICColorContextProfile)
    {
        WARN("Invalid WIC color context type %#x.\n", type);
        return E_INVALIDARG;
    }

    if (FAILED(hr = IWICColorContext_GetProfileBytes(wic_color_context, 0, NULL, &size)))
        return hr;
    if (size < D2D_ICC_HEADER_SIZE)
        return E_INVALIDARG;
    if (!(data = malloc(size)))
        return E_OUTOFMEMORY;

    if (SUCCEEDED(hr = IWICColorContext_GetProfileBytes(wic_color_context, size, data, &size)))
        hr = d2d_color_context_create_from_profile(factory, D2D1_COLOR_SPACE_CUSTOM, data, size, color_context);
    free(data);
    return hr;
}

HRESULT d2d_color_context_create_from_dxgi(ID2D1Factory *factory, DXGI_COLOR_SPACE_TYPE dxgi_space,
        ID2D1ColorContext1 **color_context)
{
    struct d2d_color_context *object;
    HRESULT hr;

    *color_context = NULL;

    if (dxgi_space == DXGI_COLOR_SPACE_RESERVED || dxgi_space > DXGI_COLOR_SPACE_YCBCR_STUDIO_G24_TOPLEFT_P2020)
    {
        WARN("Invalid DXGI color space %#x.\n", dxgi_space);
        return E_INVALIDARG;
    }

    if (FAILED(hr = d2d_color_context_alloc(factory, D2D1_COLOR_CONTEXT_TYPE_DXGI, &object)))
        return hr;
    object->dxgi_space = dxgi_space;

    *color_context = &object->ID2D1ColorContext1_iface;
    return S_OK;
}

HRESULT d2d_color_context_create_from_simple(ID2D1Factory *factory, const D2D1_SIMPLE_COLOR_PROFILE *simple_profile,
        ID2D1ColorContext1 **color_context)
{
    struct d2d_color_context *object;
    HRESULT hr;

    *color_context = NULL;

    if (!simple_profile)
        return E_INVALIDARG;

    switch (simple_profile->gamma)
    {
        case D2D1_GAMMA1_G22:
        case D2D1_GAMMA1_G10:
        case D2D1_GAMMA1_G2084:
            break;

        default:
            WARN("Invalid gamma %#x.\n", simple_profile->gamma);
            return E_INVALIDARG;
    }

    if (FAILED(hr = d2d_color_context_alloc(factory, D2D1_COLOR_CONTEXT_TYPE_SIMPLE, &object)))
        return hr;
    object->simple_profile = *simple_profile;

    *color_context = &object->ID2D1ColorContext1_iface;
    return S_OK;
}
