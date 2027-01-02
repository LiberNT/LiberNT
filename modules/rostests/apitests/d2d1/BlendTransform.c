/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests drawing a custom effect whose transform graph is a blend transform
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <d2d1_1.h>
#include <d2d1effectauthor.h>

DEFINE_GUID(CLSID_BlendTestEffect, 0x0b7c1f5e, 0x3a64, 0x4d1b, 0x9e, 0x27, 0x6c, 0x58, 0x1d, 0x93, 0x40, 0xaf);

#define SIDE 32

typedef struct _PIXEL
{
    BYTE Channel[4];
} PIXEL;

typedef struct _BLEND_EFFECT
{
    ID2D1EffectImpl Impl;
    LONG Refs;
    ID2D1BlendTransform *Blend;
} BLEND_EFFECT;

static const WCHAR s_TwoInputs[] =
    L"<?xml version='1.0'?><Effect><Property name='DisplayName' type='string' value='Blend'/>"
    L"<Property name='Author' type='string' value='LiberNT'/><Property name='Category' type='string' value='Test'/>"
    L"<Property name='Description' type='string' value='Test'/>"
    L"<Inputs><Input name='First'/><Input name='Second'/></Inputs></Effect>";
static const WCHAR s_ThreeInputs[] =
    L"<?xml version='1.0'?><Effect><Property name='DisplayName' type='string' value='Blend'/>"
    L"<Property name='Author' type='string' value='LiberNT'/><Property name='Category' type='string' value='Test'/>"
    L"<Property name='Description' type='string' value='Test'/>"
    L"<Inputs><Input name='First'/><Input name='Second'/><Input name='Third'/></Inputs></Effect>";

/* in the order blue, green, red, alpha, premultiplied */
static const PIXEL s_Pixels[] = { { { 40, 120, 200, 255 } }, { { 100, 20, 60, 128 } }, { { 10, 50, 30, 64 } } };

static BLEND_EFFECT s_Effect;
static D2D1_BLEND_DESCRIPTION s_Description;
static ID2D1Factory1 *s_Factory;
static ID2D1Device *s_Device;
static ID2D1DeviceContext *s_Context;
static ID2D1Bitmap1 *s_Target, *s_Staging;

static HRESULT STDMETHODCALLTYPE Effect_QueryInterface(ID2D1EffectImpl *This, REFIID Iid, void **Out)
{
    *Out = NULL;
    if (!IsEqualGUID(Iid, &IID_IUnknown) && !IsEqualGUID(Iid, &IID_ID2D1EffectImpl))
        return E_NOINTERFACE;
    *Out = This;
    InterlockedIncrement(&s_Effect.Refs);
    return S_OK;
}

static ULONG STDMETHODCALLTYPE Effect_AddRef(ID2D1EffectImpl *This)
{
    return InterlockedIncrement(&s_Effect.Refs);
}

static ULONG STDMETHODCALLTYPE Effect_Release(ID2D1EffectImpl *This)
{
    ULONG Refs = InterlockedDecrement(&s_Effect.Refs);

    if (!Refs && s_Effect.Blend)
    {
        ID2D1BlendTransform_Release(s_Effect.Blend);
        s_Effect.Blend = NULL;
    }
    return Refs;
}

static HRESULT STDMETHODCALLTYPE Effect_Initialize(ID2D1EffectImpl *This, ID2D1EffectContext *Context, ID2D1TransformGraph *Graph)
{
    HRESULT hr;

    hr = ID2D1EffectContext_CreateBlendTransform(Context, ID2D1TransformGraph_GetInputCount(Graph), &s_Description, &s_Effect.Blend);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = ID2D1TransformGraph_SetSingleTransformNode(Graph, (ID2D1TransformNode *)s_Effect.Blend);
    ok_hr(hr, S_OK);
    return hr;
}

static HRESULT STDMETHODCALLTYPE Effect_PrepareForRender(ID2D1EffectImpl *This, D2D1_CHANGE_TYPE Type)
{
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE Effect_SetGraph(ID2D1EffectImpl *This, ID2D1TransformGraph *Graph)
{
    return E_NOTIMPL;
}

static const ID2D1EffectImplVtbl s_EffectVtbl =
{
    Effect_QueryInterface,
    Effect_AddRef,
    Effect_Release,
    Effect_Initialize,
    Effect_PrepareForRender,
    Effect_SetGraph,
};

static HRESULT CALLBACK CreateBlendEffect(IUnknown **Out)
{
    s_Effect.Impl.lpVtbl = (ID2D1EffectImplVtbl *)&s_EffectVtbl;
    s_Effect.Refs = 1;
    *Out = (IUnknown *)&s_Effect.Impl;
    return S_OK;
}

static
float
Factor(
    _In_ D2D1_BLEND Blend,
    _In_ const float *S,
    _In_ const float *D,
    _In_ const float *Constant,
    _In_ UINT i)
{
    /* the blend factor is in the order red, green, blue, alpha */
    float C = Constant[i == 3 ? 3 : 2 - i];

    switch (Blend)
    {
        case D2D1_BLEND_ONE: return 1.0f;
        case D2D1_BLEND_SRC_COLOR: return S[i];
        case D2D1_BLEND_INV_SRC_COLOR: return 1.0f - S[i];
        case D2D1_BLEND_SRC_ALPHA: return S[3];
        case D2D1_BLEND_INV_SRC_ALPHA: return 1.0f - S[3];
        case D2D1_BLEND_DEST_ALPHA: return D[3];
        case D2D1_BLEND_INV_DEST_ALPHA: return 1.0f - D[3];
        case D2D1_BLEND_DEST_COLOR: return D[i];
        case D2D1_BLEND_INV_DEST_COLOR: return 1.0f - D[i];
        case D2D1_BLEND_BLEND_FACTOR: return C;
        case D2D1_BLEND_INV_BLEND_FACTOR: return 1.0f - C;
        default: return 0.0f;
    }
}

static
void
Blend(
    _In_ const D2D1_BLEND_DESCRIPTION *Desc,
    _In_ const PIXEL *Source,
    _Inout_ float *D)
{
    float S[4], Out[4], s, d;
    UINT i;

    for (i = 0; i < 4; i++)
        S[i] = Source->Channel[i] / 255.0f;
    for (i = 0; i < 4; i++)
    {
        s = S[i] * Factor(i == 3 ? Desc->sourceBlendAlpha : Desc->sourceBlend, S, D, Desc->blendFactor, i);
        d = D[i] * Factor(i == 3 ? Desc->destinationBlendAlpha : Desc->destinationBlend, S, D, Desc->blendFactor, i);
        switch (i == 3 ? Desc->blendOperationAlpha : Desc->blendOperation)
        {
            case D2D1_BLEND_OPERATION_SUBTRACT: Out[i] = s - d; break;
            case D2D1_BLEND_OPERATION_REV_SUBTRACT: Out[i] = d - s; break;
            case D2D1_BLEND_OPERATION_MIN: Out[i] = min(S[i], D[i]); break;
            case D2D1_BLEND_OPERATION_MAX: Out[i] = max(S[i], D[i]); break;
            default: Out[i] = s + d; break;
        }
        Out[i] = min(max(Out[i], 0.0f), 1.0f);
    }
    CopyMemory(D, Out, sizeof(Out));
}

static
ID2D1Bitmap1 *
CreateInput(
    _In_ const PIXEL *Pixel,
    _In_ UINT Width,
    _In_ UINT Height)
{
    D2D1_BITMAP_PROPERTIES1 Props = { { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED }, 96.0f, 96.0f, D2D1_BITMAP_OPTIONS_NONE, NULL };
    D2D1_SIZE_U Size = { Width, Height };
    ID2D1Bitmap1 *Bitmap = NULL;
    PIXEL Bits[16 * 16];
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Bits); i++)
        Bits[i] = *Pixel;
    hr = ID2D1DeviceContext_CreateBitmap(s_Context, Size, Bits, Width * sizeof(PIXEL), &Props, &Bitmap);
    ok_hr(hr, S_OK);
    return Bitmap;
}

static
void
Draw(
    _In_ const char *Name,
    _In_ ID2D1Effect *Effect,
    _In_ const D2D1_BLEND_DESCRIPTION *Desc,
    _In_ UINT Inputs)
{
    static const D2D1_COLOR_F Clear;
    static const D2D1_POINT_2F Offset = { 4.0f, 6.0f };
    D2D1_MAPPED_RECT Mapped;
    ID2D1Image *Output;
    const BYTE *Bits;
    float D[4];
    HRESULT hr;
    UINT i;

    for (i = 0; i < 4; i++)
        D[i] = s_Pixels[0].Channel[i] / 255.0f;
    for (i = 1; i < Inputs; i++)
        Blend(Desc, &s_Pixels[i], D);

    ID2D1Effect_GetOutput(Effect, &Output);
    ID2D1DeviceContext_SetTarget(s_Context, (ID2D1Image *)s_Target);
    ID2D1DeviceContext_BeginDraw(s_Context);
    ID2D1DeviceContext_Clear(s_Context, &Clear);
    ID2D1DeviceContext_DrawImage(s_Context, Output, &Offset, NULL, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR, D2D1_COMPOSITE_MODE_SOURCE_OVER);
    hr = ID2D1DeviceContext_EndDraw(s_Context, NULL, NULL);
    ok_hr(hr, S_OK);
    ID2D1DeviceContext_SetTarget(s_Context, NULL);
    ID2D1Image_Release(Output);

    hr = ID2D1Bitmap1_CopyFromBitmap(s_Staging, NULL, (ID2D1Bitmap *)s_Target, NULL);
    ok_hr(hr, S_OK);
    hr = ID2D1Bitmap1_Map(s_Staging, D2D1_MAP_OPTIONS_READ, &Mapped);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;
    Bits = Mapped.bits + 10 * Mapped.pitch + 8 * 4;
    for (i = 0; i < 4; i++)
    {
        INT Expected = (INT)(D[i] * 255.0f + 0.5f);

        ok(abs(Bits[i] - Expected) <= 2, "%s, channel %u: %u, expected %d\n", Name, i, Bits[i], Expected);
        ok(Mapped.bits[30 * Mapped.pitch + 30 * 4 + i] == 0, "%s, channel %u outside: %u\n", Name, i, Mapped.bits[30 * Mapped.pitch + 30 * 4 + i]);
    }
    ID2D1Bitmap1_Unmap(s_Staging);
}

static
void
TestBlend(
    _In_ const char *Name,
    _In_ const D2D1_BLEND_DESCRIPTION *Desc,
    _In_ UINT Inputs)
{
    ID2D1Effect *Effect = NULL;
    HRESULT hr;
    UINT i;

    s_Description = *Desc;
    hr = ID2D1Factory1_RegisterEffectFromString(s_Factory, &CLSID_BlendTestEffect, Inputs == 3 ? s_ThreeInputs : s_TwoInputs, NULL, 0, CreateBlendEffect);
    ok_hr(hr, S_OK);
    hr = ID2D1DeviceContext_CreateEffect(s_Context, &CLSID_BlendTestEffect, &Effect);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        for (i = 0; i < Inputs; i++)
        {
            ID2D1Bitmap1 *Input = CreateInput(&s_Pixels[i], 8, 8);

            ID2D1Effect_SetInput(Effect, i, (ID2D1Image *)Input, TRUE);
            ID2D1Bitmap1_Release(Input);
        }
        Draw(Name, Effect, Desc, Inputs);
        ID2D1Effect_Release(Effect);
    }
    hr = ID2D1Factory1_UnregisterEffect(s_Factory, &CLSID_BlendTestEffect);
    ok_hr(hr, S_OK);
}

static
void
TestBounds(void)
{
    static const D2D1_BLEND_DESCRIPTION Over = { D2D1_BLEND_ONE, D2D1_BLEND_INV_SRC_ALPHA, D2D1_BLEND_OPERATION_ADD,
                                                 D2D1_BLEND_ONE, D2D1_BLEND_INV_SRC_ALPHA, D2D1_BLEND_OPERATION_ADD };
    ID2D1Bitmap1 *First = CreateInput(&s_Pixels[0], 8, 12), *Second = CreateInput(&s_Pixels[1], 14, 6);
    D2D1_RECT_F Bounds = { 0 };
    ID2D1Effect *Effect = NULL;
    ID2D1Image *Output;
    HRESULT hr;

    s_Description = Over;
    hr = ID2D1Factory1_RegisterEffectFromString(s_Factory, &CLSID_BlendTestEffect, s_TwoInputs, NULL, 0, CreateBlendEffect);
    ok_hr(hr, S_OK);
    hr = ID2D1DeviceContext_CreateEffect(s_Context, &CLSID_BlendTestEffect, &Effect);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        ID2D1Effect_SetInput(Effect, 0, (ID2D1Image *)First, TRUE);
        ID2D1Effect_SetInput(Effect, 1, (ID2D1Image *)Second, TRUE);
        ID2D1Effect_GetOutput(Effect, &Output);
        ID2D1DeviceContext_SetTarget(s_Context, (ID2D1Image *)s_Target);
        hr = ID2D1DeviceContext_GetImageLocalBounds(s_Context, Output, &Bounds);
        ok_hr(hr, S_OK);
        ok(Bounds.left == 0.0f && Bounds.top == 0.0f && Bounds.right == 14.0f && Bounds.bottom == 12.0f,
           "the bounds are %f,%f,%f,%f\n", Bounds.left, Bounds.top, Bounds.right, Bounds.bottom);
        ID2D1DeviceContext_SetTarget(s_Context, NULL);
        ID2D1Image_Release(Output);
        ID2D1Effect_Release(Effect);
    }
    hr = ID2D1Factory1_UnregisterEffect(s_Factory, &CLSID_BlendTestEffect);
    ok_hr(hr, S_OK);
    ID2D1Bitmap1_Release(First);
    ID2D1Bitmap1_Release(Second);
}

static
BOOL
Setup(void)
{
    static const D3D_DRIVER_TYPE Types[] = { D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP };
    D2D1_BITMAP_PROPERTIES1 Props = { { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED }, 96.0f, 96.0f, D2D1_BITMAP_OPTIONS_TARGET, NULL };
    D2D1_SIZE_U Size = { SIDE, SIDE };
    ID3D11Device *Device = NULL;
    IDXGIDevice *Dxgi;
    HRESULT hr = E_FAIL;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Types) && FAILED(hr); i++)
        hr = D3D11CreateDevice(NULL, Types[i], NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, NULL);
    if (FAILED(hr))
    {
        skip("no Direct3D device, hr %#lx\n", hr);
        return FALSE;
    }
    hr = ID3D11Device_QueryInterface(Device, &IID_IDXGIDevice, (void **)&Dxgi);
    ok_hr(hr, S_OK);
    hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &IID_ID2D1Factory1, NULL, (void **)&s_Factory);
    ok_hr(hr, S_OK);
    hr = ID2D1Factory1_CreateDevice(s_Factory, Dxgi, &s_Device);
    ok_hr(hr, S_OK);
    IDXGIDevice_Release(Dxgi);
    ID3D11Device_Release(Device);
    hr = ID2D1Device_CreateDeviceContext(s_Device, D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &s_Context);
    ok_hr(hr, S_OK);
    hr = ID2D1DeviceContext_CreateBitmap(s_Context, Size, NULL, 0, &Props, &s_Target);
    ok_hr(hr, S_OK);
    Props.bitmapOptions = D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW;
    hr = ID2D1DeviceContext_CreateBitmap(s_Context, Size, NULL, 0, &Props, &s_Staging);
    ok_hr(hr, S_OK);
    return SUCCEEDED(hr) && s_Target;
}

START_TEST(BlendTransform)
{
    static const struct
    {
        const char *Name;
        UINT Inputs;
        D2D1_BLEND_DESCRIPTION Desc;
    }
    Tests[] =
    {
        { "over", 2, { D2D1_BLEND_ONE, D2D1_BLEND_INV_SRC_ALPHA, D2D1_BLEND_OPERATION_ADD, D2D1_BLEND_ONE, D2D1_BLEND_INV_SRC_ALPHA, D2D1_BLEND_OPERATION_ADD } },
        { "three inputs", 3, { D2D1_BLEND_ONE, D2D1_BLEND_INV_SRC_ALPHA, D2D1_BLEND_OPERATION_ADD, D2D1_BLEND_ONE, D2D1_BLEND_INV_SRC_ALPHA, D2D1_BLEND_OPERATION_ADD } },
        { "mask", 2, { D2D1_BLEND_ZERO, D2D1_BLEND_SRC_ALPHA, D2D1_BLEND_OPERATION_ADD, D2D1_BLEND_ZERO, D2D1_BLEND_SRC_ALPHA, D2D1_BLEND_OPERATION_ADD } },
        { "inverse mask", 2, { D2D1_BLEND_INV_DEST_ALPHA, D2D1_BLEND_INV_SRC_ALPHA, D2D1_BLEND_OPERATION_ADD, D2D1_BLEND_ZERO, D2D1_BLEND_INV_SRC_ALPHA, D2D1_BLEND_OPERATION_ADD } },
        { "multiply", 2, { D2D1_BLEND_DEST_COLOR, D2D1_BLEND_ZERO, D2D1_BLEND_OPERATION_ADD, D2D1_BLEND_ONE, D2D1_BLEND_INV_SRC_ALPHA, D2D1_BLEND_OPERATION_ADD } },
        { "screen", 2, { D2D1_BLEND_ONE, D2D1_BLEND_INV_SRC_COLOR, D2D1_BLEND_OPERATION_ADD, D2D1_BLEND_ONE, D2D1_BLEND_ZERO, D2D1_BLEND_OPERATION_ADD } },
        { "invert", 2, { D2D1_BLEND_INV_DEST_COLOR, D2D1_BLEND_SRC_COLOR, D2D1_BLEND_OPERATION_ADD, D2D1_BLEND_ZERO, D2D1_BLEND_ONE, D2D1_BLEND_OPERATION_ADD } },
        { "factor", 2, { D2D1_BLEND_BLEND_FACTOR, D2D1_BLEND_INV_BLEND_FACTOR, D2D1_BLEND_OPERATION_ADD, D2D1_BLEND_BLEND_FACTOR, D2D1_BLEND_INV_BLEND_FACTOR, D2D1_BLEND_OPERATION_ADD, { 0.2f, 0.4f, 0.6f, 0.8f } } },
        { "subtract", 2, { D2D1_BLEND_ONE, D2D1_BLEND_ONE, D2D1_BLEND_OPERATION_SUBTRACT, D2D1_BLEND_ZERO, D2D1_BLEND_ONE, D2D1_BLEND_OPERATION_ADD } },
        { "reverse subtract", 2, { D2D1_BLEND_ONE, D2D1_BLEND_ONE, D2D1_BLEND_OPERATION_REV_SUBTRACT, D2D1_BLEND_ZERO, D2D1_BLEND_ONE, D2D1_BLEND_OPERATION_ADD } },
        { "minimum", 2, { D2D1_BLEND_ONE, D2D1_BLEND_ONE, D2D1_BLEND_OPERATION_MIN, D2D1_BLEND_ONE, D2D1_BLEND_ONE, D2D1_BLEND_OPERATION_MAX } },
        { "maximum", 2, { D2D1_BLEND_ONE, D2D1_BLEND_ONE, D2D1_BLEND_OPERATION_MAX, D2D1_BLEND_ONE, D2D1_BLEND_ONE, D2D1_BLEND_OPERATION_MIN } },
    };
    UINT i;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (Setup())
    {
        for (i = 0; i < ARRAYSIZE(Tests); i++)
            TestBlend(Tests[i].Name, &Tests[i].Desc, Tests[i].Inputs);
        TestBounds();
        ok(s_Effect.Refs == 0, "%ld references left\n", s_Effect.Refs);
        ID2D1Bitmap1_Release(s_Staging);
        ID2D1Bitmap1_Release(s_Target);
        ID2D1DeviceContext_Release(s_Context);
        ID2D1Device_Release(s_Device);
        ID2D1Factory1_Release(s_Factory);
    }
    CoUninitialize();
}
