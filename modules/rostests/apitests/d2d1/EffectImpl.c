/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests how Direct2D talks to a custom effect whose IUnknown is not its ID2D1EffectImpl
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <d2d1_1.h>
#include <d2d1_3.h>
#include <d2d1effectauthor.h>
#include <d2d1effectauthor_1.h>
#include <wincodec.h>

DEFINE_GUID(CLSID_TearOffEffect, 0x5a0d1c62, 0x8f1e, 0x4c6b, 0x9a, 0x33, 0x51, 0x7b, 0x2c, 0x10, 0x84, 0xe7);

static const WCHAR EffectXml[] =
    L"<?xml version='1.0'?>"
    L"<Effect>"
    L"  <Property name='DisplayName' type='string' value='TearOff'/>"
    L"  <Property name='Author' type='string' value='LiberNT'/>"
    L"  <Property name='Category' type='string' value='Test'/>"
    L"  <Property name='Description' type='string' value='Test'/>"
    L"  <Inputs/>"
    L"  <Property name='Value' type='uint32'>"
    L"    <Property name='DisplayName' type='string' value='Value'/>"
    L"    <Property name='Default' type='uint32' value='0'/>"
    L"  </Property>"
    L"</Effect>";

typedef struct _TEAR_OFF_EFFECT
{
    IUnknown Unknown;
    ID2D1EffectImpl Impl;
    LONG Refs;
    UINT32 Value;
} TEAR_OFF_EFFECT;

static TEAR_OFF_EFFECT Effect;
static const void *InitializeThis;
static const void *SetterThis;
static const void *GetterThis;
static LONG Misdirected;
static HRESULT Context1Hr = E_FAIL;
static HRESULT Context2Hr = E_FAIL;
static HRESULT DxgiContextHr = E_FAIL;
static D2D1_COLOR_CONTEXT_TYPE DxgiContextType = D2D1_COLOR_CONTEXT_TYPE_ICC;

static HRESULT QueryTearOff(REFIID Iid, void **Out)
{
    if (IsEqualGUID(Iid, &IID_IUnknown))
        *Out = &Effect.Unknown;
    else if (IsEqualGUID(Iid, &IID_ID2D1EffectImpl))
        *Out = &Effect.Impl;
    else
    {
        *Out = NULL;
        return E_NOINTERFACE;
    }
    InterlockedIncrement(&Effect.Refs);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE Unknown_QueryInterface(ID2D1EffectImpl *This, REFIID Iid, void **Out)
{
    return QueryTearOff(Iid, Out);
}

static ULONG STDMETHODCALLTYPE TearOff_AddRef(ID2D1EffectImpl *This)
{
    return InterlockedIncrement(&Effect.Refs);
}

static ULONG STDMETHODCALLTYPE TearOff_Release(ID2D1EffectImpl *This)
{
    return InterlockedDecrement(&Effect.Refs);
}

static HRESULT STDMETHODCALLTYPE Unknown_Initialize(ID2D1EffectImpl *This, ID2D1EffectContext *Context,
                                                    ID2D1TransformGraph *Graph)
{
    InterlockedIncrement(&Misdirected);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE Unknown_PrepareForRender(ID2D1EffectImpl *This, D2D1_CHANGE_TYPE Type)
{
    InterlockedIncrement(&Misdirected);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE Unknown_SetGraph(ID2D1EffectImpl *This, ID2D1TransformGraph *Graph)
{
    InterlockedIncrement(&Misdirected);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE Impl_QueryInterface(ID2D1EffectImpl *This, REFIID Iid, void **Out)
{
    return QueryTearOff(Iid, Out);
}

static HRESULT STDMETHODCALLTYPE Impl_Initialize(ID2D1EffectImpl *This, ID2D1EffectContext *Context,
                                                 ID2D1TransformGraph *Graph)
{
    ID2D1EffectContext1 *Context1 = NULL;
    ID2D1EffectContext2 *Context2 = NULL;
    ID2D1ColorContext1 *Color = NULL;

    InitializeThis = This;
    Context1Hr = ID2D1EffectContext_QueryInterface(Context, &IID_ID2D1EffectContext1, (void **)&Context1);
    if (Context1)
        ID2D1EffectContext1_Release(Context1);
    Context2Hr = ID2D1EffectContext_QueryInterface(Context, &IID_ID2D1EffectContext2, (void **)&Context2);
    if (Context2)
    {
        DxgiContextHr = ID2D1EffectContext2_CreateColorContextFromDxgiColorSpace(Context2,
                DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709, &Color);
        if (Color)
        {
            DxgiContextType = ID2D1ColorContext1_GetColorContextType(Color);
            ID2D1ColorContext1_Release(Color);
        }
        ID2D1EffectContext2_Release(Context2);
    }
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE Impl_PrepareForRender(ID2D1EffectImpl *This, D2D1_CHANGE_TYPE Type)
{
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE Impl_SetGraph(ID2D1EffectImpl *This, ID2D1TransformGraph *Graph)
{
    return E_NOTIMPL;
}

static const ID2D1EffectImplVtbl UnknownVtbl =
{
    Unknown_QueryInterface,
    TearOff_AddRef,
    TearOff_Release,
    Unknown_Initialize,
    Unknown_PrepareForRender,
    Unknown_SetGraph,
};

static const ID2D1EffectImplVtbl ImplVtbl =
{
    Impl_QueryInterface,
    TearOff_AddRef,
    TearOff_Release,
    Impl_Initialize,
    Impl_PrepareForRender,
    Impl_SetGraph,
};

static HRESULT CALLBACK CreateTearOff(IUnknown **Out)
{
    Effect.Unknown.lpVtbl = (IUnknownVtbl *)&UnknownVtbl;
    Effect.Impl.lpVtbl = (ID2D1EffectImplVtbl *)&ImplVtbl;
    Effect.Refs = 1;
    Effect.Value = 0;
    *Out = &Effect.Unknown;
    return S_OK;
}

static HRESULT CALLBACK SetValueBinding(IUnknown *This, const BYTE *Data, UINT32 Size)
{
    SetterThis = This;
    if (Size != sizeof(UINT32))
        return E_INVALIDARG;
    if (This != (IUnknown *)&Effect.Impl)
        return E_POINTER;
    memcpy(&Effect.Value, Data, sizeof(UINT32));
    return S_OK;
}

static HRESULT CALLBACK GetValueBinding(const IUnknown *This, BYTE *Data, UINT32 Size, UINT32 *Actual)
{
    GetterThis = This;
    if (Actual)
        *Actual = sizeof(UINT32);
    if (!Data)
        return S_OK;
    if (Size < sizeof(UINT32))
        return E_INVALIDARG;
    memcpy(Data, &Effect.Value, sizeof(UINT32));
    return S_OK;
}

static void TestTearOff(ID2D1Factory1 *Factory, ID2D1DeviceContext *Dc)
{
    const D2D1_PROPERTY_BINDING Bindings[] = { { L"Value", SetValueBinding, GetValueBinding } };
    ID2D1Effect *Object = NULL;
    UINT32 Value;
    HRESULT hr;

    hr = ID2D1Factory1_RegisterEffectFromString(Factory, &CLSID_TearOffEffect, EffectXml, Bindings,
                                                ARRAYSIZE(Bindings), CreateTearOff);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;

    hr = ID2D1DeviceContext_CreateEffect(Dc, &CLSID_TearOffEffect, &Object);
    ok_hr(hr, S_OK);
    ok(InitializeThis == &Effect.Impl, "Initialize called on %p, expected %p\n", InitializeThis, &Effect.Impl);
    ok(Misdirected == 0, "%ld effect calls went through the IUnknown object\n", Misdirected);
    ok(Context1Hr == S_OK, "ID2D1EffectContext1 query returned %#lx\n", Context1Hr);
    ok(Context2Hr == S_OK, "ID2D1EffectContext2 query returned %#lx\n", Context2Hr);
    ok(DxgiContextHr == S_OK, "CreateColorContextFromDxgiColorSpace returned %#lx\n", DxgiContextHr);
    ok(DxgiContextType == D2D1_COLOR_CONTEXT_TYPE_DXGI, "DXGI color context type %d\n", DxgiContextType);
    if (SUCCEEDED(hr) && Object)
    {
        Value = 0x1234;
        hr = ID2D1Effect_SetValue(Object, 0, D2D1_PROPERTY_TYPE_UINT32, (const BYTE *)&Value, sizeof(Value));
        ok_hr(hr, S_OK);
        ok(SetterThis == &Effect.Impl, "setter called with %p, expected %p\n", SetterThis, &Effect.Impl);
        ok(Effect.Value == 0x1234, "stored value %#x\n", Effect.Value);

        Value = 0;
        hr = ID2D1Effect_GetValue(Object, 0, D2D1_PROPERTY_TYPE_UINT32, (BYTE *)&Value, sizeof(Value));
        ok_hr(hr, S_OK);
        ok(GetterThis == &Effect.Impl, "getter called with %p, expected %p\n", GetterThis, &Effect.Impl);
        ok(Value == 0x1234, "read value %#x\n", Value);

        ID2D1Effect_Release(Object);
        ok(Effect.Refs == 0, "%ld references left on the implementation\n", Effect.Refs);
    }

    hr = ID2D1Factory1_UnregisterEffect(Factory, &CLSID_TearOffEffect);
    ok_hr(hr, S_OK);
}

START_TEST(EffectImpl)
{
    D2D1_RENDER_TARGET_PROPERTIES Props = { D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                                            { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED },
                                            0.0f, 0.0f, D2D1_RENDER_TARGET_USAGE_NONE, D2D1_FEATURE_LEVEL_DEFAULT };
    ID2D1DeviceContext *Dc = NULL;
    ID2D1RenderTarget *Target = NULL;
    IWICImagingFactory *Wic = NULL;
    ID2D1Factory1 *Factory = NULL;
    IWICBitmap *Bitmap = NULL;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok_hr(hr, S_OK);
    hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &IID_ID2D1Factory1, NULL, (void **)&Factory);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory,
                              (void **)&Wic);
    if (SUCCEEDED(hr))
        hr = IWICImagingFactory_CreateBitmap(Wic, 16, 16, &GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad,
                                             &Bitmap);
    if (SUCCEEDED(hr))
        hr = ID2D1Factory1_CreateWicBitmapRenderTarget(Factory, Bitmap, &Props, &Target);
    if (SUCCEEDED(hr))
        hr = ID2D1RenderTarget_QueryInterface(Target, &IID_ID2D1DeviceContext, (void **)&Dc);
    if (FAILED(hr) || !Dc)
        skip("No device context, hr %#lx\n", hr);
    else
    {
        TestTearOff(Factory, Dc);
        ID2D1DeviceContext_Release(Dc);
    }

    if (Target)
        ID2D1RenderTarget_Release(Target);
    if (Bitmap)
        IWICBitmap_Release(Bitmap);
    if (Wic)
        IWICImagingFactory_Release(Wic);
    if (Factory)
        ID2D1Factory1_Release(Factory);
    CoUninitialize();
}
