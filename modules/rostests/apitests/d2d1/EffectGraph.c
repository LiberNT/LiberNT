/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests custom effect transform graphs built from transforms and nested effects
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <d2d1_1.h>
#include <d2d1effectauthor.h>
#include <d2d1effects_2.h>
#include <wincodec.h>

DEFINE_GUID(CLSID_GraphEffect, 0x3e5b7a10, 0x2c4d, 0x4f61, 0x8b, 0x0e, 0x6a, 0x91, 0xd2, 0x47, 0x15, 0xc3);

static const WCHAR GraphXml[] =
    L"<?xml version='1.0'?>"
    L"<Effect>"
    L"  <Property name='DisplayName' type='string' value='Graph'/>"
    L"  <Property name='Author' type='string' value='LiberNT'/>"
    L"  <Property name='Category' type='string' value='Test'/>"
    L"  <Property name='Description' type='string' value='Test'/>"
    L"  <Inputs>"
    L"    <Input name='Source'/>"
    L"  </Inputs>"
    L"</Effect>";

typedef enum _GRAPH_MODE
{
    GraphOffset,
    GraphNestedEffect,
    GraphConnected,
} GRAPH_MODE;

typedef struct _GRAPH_EFFECT
{
    ID2D1EffectImpl Impl;
    LONG Refs;
} GRAPH_EFFECT;

static GRAPH_EFFECT Effect;
static GRAPH_MODE Mode;
static HRESULT NodeHr;
static HRESULT GraphHr;
static UINT32 NodeInputs;
static HRESULT NodeQueryHr;

static HRESULT STDMETHODCALLTYPE Impl_QueryInterface(ID2D1EffectImpl *This, REFIID Iid, void **Out)
{
    if (IsEqualGUID(Iid, &IID_IUnknown) || IsEqualGUID(Iid, &IID_ID2D1EffectImpl))
    {
        *Out = This;
        ID2D1EffectImpl_AddRef(This);
        return S_OK;
    }
    *Out = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE Impl_AddRef(ID2D1EffectImpl *This)
{
    return InterlockedIncrement(&Effect.Refs);
}

static ULONG STDMETHODCALLTYPE Impl_Release(ID2D1EffectImpl *This)
{
    return InterlockedDecrement(&Effect.Refs);
}

static HRESULT BuildNestedNode(ID2D1EffectContext *Context, ID2D1TransformNode **Node)
{
    ID2D1TransformNode *Query = NULL;
    ID2D1Effect *Nested = NULL;
    HRESULT hr;

    *Node = NULL;
    hr = ID2D1EffectContext_CreateEffect(Context, &CLSID_D2D1Opacity, &Nested);
    if (FAILED(hr))
        return hr;
    NodeHr = ID2D1EffectContext_CreateTransformNodeFromEffect(Context, Nested, Node);
    ID2D1Effect_Release(Nested);
    if (FAILED(NodeHr) || !*Node)
        return FAILED(NodeHr) ? NodeHr : E_POINTER;
    NodeInputs = ID2D1TransformNode_GetInputCount(*Node);
    NodeQueryHr = ID2D1TransformNode_QueryInterface(*Node, &IID_ID2D1TransformNode, (void **)&Query);
    if (Query)
        ID2D1TransformNode_Release(Query);
    return S_OK;
}

static HRESULT BuildConnected(ID2D1EffectContext *Context, ID2D1TransformGraph *Graph)
{
    D2D1_POINT_2L Point = { 2, 3 };
    ID2D1OffsetTransform *Offset = NULL;
    ID2D1TransformNode *Node = NULL;
    HRESULT hr;

    hr = ID2D1EffectContext_CreateOffsetTransform(Context, Point, &Offset);
    if (SUCCEEDED(hr))
        hr = BuildNestedNode(Context, &Node);
    if (SUCCEEDED(hr))
        hr = ID2D1TransformGraph_AddNode(Graph, (ID2D1TransformNode *)Offset);
    if (SUCCEEDED(hr))
        hr = ID2D1TransformGraph_AddNode(Graph, Node);
    if (SUCCEEDED(hr))
        hr = ID2D1TransformGraph_ConnectNode(Graph, (ID2D1TransformNode *)Offset, Node, 0);
    if (SUCCEEDED(hr))
        hr = ID2D1TransformGraph_ConnectToEffectInput(Graph, 0, (ID2D1TransformNode *)Offset, 0);
    if (SUCCEEDED(hr))
        hr = ID2D1TransformGraph_SetOutputNode(Graph, Node);
    if (Node)
        ID2D1TransformNode_Release(Node);
    if (Offset)
        ID2D1OffsetTransform_Release(Offset);
    return hr;
}

static HRESULT STDMETHODCALLTYPE Impl_Initialize(ID2D1EffectImpl *This, ID2D1EffectContext *Context,
                                                 ID2D1TransformGraph *Graph)
{
    D2D1_POINT_2L Point = { 1, 1 };
    ID2D1OffsetTransform *Offset = NULL;
    ID2D1TransformNode *Node = NULL;

    switch (Mode)
    {
        case GraphOffset:
            GraphHr = ID2D1EffectContext_CreateOffsetTransform(Context, Point, &Offset);
            if (SUCCEEDED(GraphHr))
            {
                GraphHr = ID2D1TransformGraph_SetSingleTransformNode(Graph, (ID2D1TransformNode *)Offset);
                ID2D1OffsetTransform_Release(Offset);
            }
            break;
        case GraphNestedEffect:
            GraphHr = BuildNestedNode(Context, &Node);
            if (SUCCEEDED(GraphHr))
                GraphHr = ID2D1TransformGraph_SetSingleTransformNode(Graph, Node);
            if (Node)
                ID2D1TransformNode_Release(Node);
            break;
        case GraphConnected:
            GraphHr = BuildConnected(Context, Graph);
            break;
    }
    return GraphHr;
}

static HRESULT STDMETHODCALLTYPE Impl_PrepareForRender(ID2D1EffectImpl *This, D2D1_CHANGE_TYPE Type)
{
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE Impl_SetGraph(ID2D1EffectImpl *This, ID2D1TransformGraph *Graph)
{
    return E_NOTIMPL;
}

static ID2D1EffectImplVtbl ImplVtbl =
{
    Impl_QueryInterface,
    Impl_AddRef,
    Impl_Release,
    Impl_Initialize,
    Impl_PrepareForRender,
    Impl_SetGraph,
};

static HRESULT STDMETHODCALLTYPE CreateGraphEffect(IUnknown **Out)
{
    Effect.Impl.lpVtbl = &ImplVtbl;
    Effect.Refs = 1;
    *Out = (IUnknown *)&Effect.Impl;
    return S_OK;
}

static HRESULT CreateInMode(ID2D1DeviceContext *Dc, GRAPH_MODE NewMode)
{
    ID2D1Effect *Object = NULL;
    HRESULT hr;

    Mode = NewMode;
    NodeHr = E_FAIL;
    GraphHr = E_FAIL;
    NodeInputs = ~0u;
    NodeQueryHr = E_FAIL;
    hr = ID2D1DeviceContext_CreateEffect(Dc, &CLSID_GraphEffect, &Object);
    if (Object)
        ID2D1Effect_Release(Object);
    ok(Effect.Refs == 0, "mode %d: %ld references left on the implementation\n", NewMode, Effect.Refs);
    return hr;
}

static void TestGraphs(ID2D1Factory1 *Factory, ID2D1DeviceContext *Dc)
{
    HRESULT hr;

    hr = ID2D1Factory1_RegisterEffectFromString(Factory, &CLSID_GraphEffect, GraphXml, NULL, 0, CreateGraphEffect);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;

    hr = CreateInMode(Dc, GraphOffset);
    ok(GraphHr == S_OK, "offset graph returned %#lx\n", GraphHr);
    ok(hr == S_OK, "CreateEffect with an offset graph returned %#lx\n", hr);

    hr = CreateInMode(Dc, GraphNestedEffect);
    ok(NodeHr == S_OK, "CreateTransformNodeFromEffect returned %#lx\n", NodeHr);
    ok(NodeInputs == 1, "the nested effect node has %u inputs\n", NodeInputs);
    ok(NodeQueryHr == S_OK, "the nested effect node answered ID2D1TransformNode with %#lx\n", NodeQueryHr);
    ok(GraphHr == S_OK, "nested effect graph returned %#lx\n", GraphHr);
    ok(hr == S_OK, "CreateEffect with a nested effect graph returned %#lx\n", hr);

    hr = CreateInMode(Dc, GraphConnected);
    ok(GraphHr == S_OK, "connected graph returned %#lx\n", GraphHr);
    ok(hr == S_OK, "CreateEffect with a connected graph returned %#lx\n", hr);

    hr = ID2D1Factory1_UnregisterEffect(Factory, &CLSID_GraphEffect);
    ok_hr(hr, S_OK);
}

START_TEST(EffectGraph)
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
        TestGraphs(Factory, Dc);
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
