/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that Direct3D 11 work recorded after a fence wait runs after the fence, without blocking the caller
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <d3d11_4.h>
#include <d3dcompiler.h>

#define SIZE 16
#define RED 0xff0000ffu
#define GREEN 0xff00ff00u
#define BLUE 0xffff0000u

typedef struct _SIDE
{
    ID3D11Device *Device;
    ID3D11Device5 *Device5;
    ID3D11DeviceContext *Context;
    ID3D11DeviceContext4 *Context4;
    ID3D11Texture2D *Shared, *Own, *Target, *Staging;
    ID3D11RenderTargetView *SharedView, *TargetView;
    ID3D11Fence *Fence, *Reply;
} SIDE;

static const FLOAT Red[4] = { 1, 0, 0, 1 }, Green[4] = { 0, 1, 0, 1 }, Blue[4] = { 0, 0, 1, 1 };

static void ReleaseSide(SIDE *Side)
{
#define DROP(Object) do { if (Side->Object) IUnknown_Release((IUnknown *)Side->Object); Side->Object = NULL; } while (0)
    DROP(Fence); DROP(Reply); DROP(SharedView); DROP(TargetView); DROP(Shared); DROP(Own); DROP(Target); DROP(Staging);
    DROP(Context4); DROP(Context); DROP(Device5); DROP(Device);
#undef DROP
}

static BOOL CreateSide(SIDE *Side, D3D_DRIVER_TYPE Type, HANDLE SharedTexture)
{
    D3D11_TEXTURE2D_DESC Desc = { SIZE, SIZE, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, 0, 0 };
    HRESULT Hr;

    memset(Side, 0, sizeof(*Side));
    if (FAILED(D3D11CreateDevice(NULL, Type, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Side->Device, NULL, &Side->Context)))
        return FALSE;
    Hr = ID3D11Device_QueryInterface(Side->Device, &IID_ID3D11Device5, (void **)&Side->Device5);
    ok(Hr == S_OK, "ID3D11Device5: %#lx\n", Hr);
    Hr = ID3D11DeviceContext_QueryInterface(Side->Context, &IID_ID3D11DeviceContext4, (void **)&Side->Context4);
    ok(Hr == S_OK, "ID3D11DeviceContext4: %#lx\n", Hr);
    if (!Side->Device5 || !Side->Context4) return FALSE;
    Hr = ID3D11Device_CreateTexture2D(Side->Device, &Desc, NULL, &Side->Own);
    ok(Hr == S_OK, "own texture: %#lx\n", Hr);
    Hr = ID3D11Device_CreateTexture2D(Side->Device, &Desc, NULL, &Side->Target);
    ok(Hr == S_OK, "target: %#lx\n", Hr);
    if (SharedTexture)
    {
        Hr = ID3D11Device_OpenSharedResource(Side->Device, SharedTexture, &IID_ID3D11Texture2D, (void **)&Side->Shared);
        ok(Hr == S_OK, "OpenSharedResource: %#lx\n", Hr);
    }
    else
    {
        Desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED;
        Hr = ID3D11Device_CreateTexture2D(Side->Device, &Desc, NULL, &Side->Shared);
        ok(Hr == S_OK, "shared texture: %#lx\n", Hr);
    }
    Desc.Usage = D3D11_USAGE_STAGING;
    Desc.BindFlags = Desc.MiscFlags = 0;
    Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    Hr = ID3D11Device_CreateTexture2D(Side->Device, &Desc, NULL, &Side->Staging);
    ok(Hr == S_OK, "staging texture: %#lx\n", Hr);
    if (!Side->Own || !Side->Target || !Side->Shared || !Side->Staging) return FALSE;
    Hr = ID3D11Device_CreateRenderTargetView(Side->Device, (ID3D11Resource *)Side->Shared, NULL, &Side->SharedView);
    ok(Hr == S_OK, "shared view: %#lx\n", Hr);
    Hr = ID3D11Device_CreateRenderTargetView(Side->Device, (ID3D11Resource *)Side->Target, NULL, &Side->TargetView);
    ok(Hr == S_OK, "target view: %#lx\n", Hr);
    return Side->SharedView && Side->TargetView;
}

static void CheckTexture(SIDE *Side, ID3D11Texture2D *Texture, UINT Wanted, const char *Text)
{
    D3D11_MAPPED_SUBRESOURCE Mapped;
    UINT X, Y, Bad = 0, First = 0;
    HRESULT Hr;

    ID3D11DeviceContext_CopyResource(Side->Context, (ID3D11Resource *)Side->Staging, (ID3D11Resource *)Texture);
    Hr = ID3D11DeviceContext_Map(Side->Context, (ID3D11Resource *)Side->Staging, 0, D3D11_MAP_READ, 0, &Mapped);
    ok(Hr == S_OK, "%s: Map %#lx\n", Text, Hr);
    if (FAILED(Hr)) return;
    for (Y = 0; Y < SIZE; Y++)
        for (X = 0; X < SIZE; X++)
        {
            UINT Pixel = ((const UINT *)((const BYTE *)Mapped.pData + Y * Mapped.RowPitch))[X];
            if (Pixel != Wanted && !Bad++) First = Pixel;
        }
    ok(!Bad, "%s: %u wrong pixels, first %#x, expected %#x\n", Text, Bad, First, Wanted);
    ID3D11DeviceContext_Unmap(Side->Context, (ID3D11Resource *)Side->Staging, 0);
}

static void SignalFence(SIDE *Side, ID3D11Fence *Fence, UINT64 Value, HRESULT Wanted)
{
    HRESULT Hr = ID3D11DeviceContext4_Signal(Side->Context4, Fence, Value);

    ok(Hr == Wanted, "Signal(%I64u): %#lx\n", Value, Hr);
}

static void WaitFence(SIDE *Side, ID3D11Fence *Fence, UINT64 Value)
{
    HRESULT Hr = ID3D11DeviceContext4_Wait(Side->Context4, Fence, Value);

    ok(Hr == S_OK, "Wait(%I64u): %#lx\n", Value, Hr);
}

static void TestOrder(SIDE *First, SIDE *Second)
{
    static const D3D11_QUERY_DESC EventDesc = { D3D11_QUERY_EVENT, 0 };
    D3D11_MAPPED_SUBRESOURCE Mapped;
    ID3D11Query *Query = NULL;
    BOOL Done = FALSE;
    HRESULT Hr;

    Hr = ID3D11Device_CreateQuery(Second->Device, &EventDesc, &Query);
    ok(Hr == S_OK, "CreateQuery: %#lx\n", Hr);
    if (!Query) return;
    ID3D11DeviceContext_ClearRenderTargetView(First->Context, First->SharedView, Red);
    CheckTexture(First, First->Shared, RED, "before the wait");

    /* Everything below is recorded while the fence is still at zero */
    WaitFence(Second, Second->Fence, 1);
    ID3D11DeviceContext_CopyResource(Second->Context, (ID3D11Resource *)Second->Own, (ID3D11Resource *)Second->Shared);
    ID3D11DeviceContext_ClearRenderTargetView(Second->Context, Second->TargetView, Blue);
    ID3D11DeviceContext_End(Second->Context, (ID3D11Asynchronous *)Query);
    ID3D11DeviceContext_CopyResource(Second->Context, (ID3D11Resource *)Second->Staging, (ID3D11Resource *)Second->Own);
    ID3D11DeviceContext_Flush(Second->Context);
    Hr = ID3D11DeviceContext_GetData(Second->Context, (ID3D11Asynchronous *)Query, &Done, sizeof(Done), D3D11_ASYNC_GETDATA_DONOTFLUSH);
    ok(Hr == S_FALSE, "the query ended before the fence: %#lx\n", Hr);
    Hr = ID3D11DeviceContext_Map(Second->Context, (ID3D11Resource *)Second->Staging, 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &Mapped);
    ok(Hr == DXGI_ERROR_WAS_STILL_DRAWING, "Map without waiting: %#lx\n", Hr);
    if (SUCCEEDED(Hr)) ID3D11DeviceContext_Unmap(Second->Context, (ID3D11Resource *)Second->Staging, 0);

    ID3D11DeviceContext_ClearRenderTargetView(First->Context, First->SharedView, Green);
    SignalFence(First, First->Fence, 1, S_OK);
    Hr = ID3D11DeviceContext_Map(Second->Context, (ID3D11Resource *)Second->Staging, 0, D3D11_MAP_READ, 0, &Mapped);
    ok(Hr == S_OK, "Map: %#lx\n", Hr);
    if (SUCCEEDED(Hr))
    {
        ok(*(const UINT *)Mapped.pData == GREEN, "the copy behind the wait read %#x\n", *(const UINT *)Mapped.pData);
        ID3D11DeviceContext_Unmap(Second->Context, (ID3D11Resource *)Second->Staging, 0);
    }
    Hr = ID3D11DeviceContext_GetData(Second->Context, (ID3D11Asynchronous *)Query, &Done, sizeof(Done), 0);
    ok(Hr == S_OK && Done, "the query after the fence: %#lx, %d\n", Hr, Done);
    CheckTexture(Second, Second->Own, GREEN, "copied behind the wait");
    CheckTexture(Second, Second->Target, BLUE, "cleared behind the wait");

    /* The signal recorded behind a wait comes after the work between them */
    WaitFence(Second, Second->Fence, 2);
    ID3D11DeviceContext_ClearRenderTargetView(Second->Context, Second->SharedView, Blue);
    SignalFence(Second, Second->Reply, 5, S_OK);
    ok(ID3D11Fence_GetCompletedValue(First->Reply) == 0, "the reply is at %I64u\n", ID3D11Fence_GetCompletedValue(First->Reply));
    SignalFence(First, First->Reply, 4, E_INVALIDARG);
    SignalFence(First, First->Fence, 2, S_OK);
    WaitFence(First, First->Reply, 5);
    CheckTexture(First, First->Shared, BLUE, "cleared between a wait and a signal");
    ok(ID3D11Fence_GetCompletedValue(First->Reply) == 5, "the reply is at %I64u\n", ID3D11Fence_GetCompletedValue(First->Reply));

    /* A value below the last one reached or queued by any device is refused, the same value is not */
    SignalFence(First, First->Reply, 5, S_OK);
    SignalFence(First, First->Reply, 4, E_INVALIDARG);
    ok(ID3D11Fence_GetCompletedValue(First->Reply) == 5, "the reply is at %I64u\n", ID3D11Fence_GetCompletedValue(First->Reply));
    WaitFence(Second, Second->Fence, 3);
    SignalFence(Second, Second->Reply, 6, S_OK);
    SignalFence(First, First->Reply, 6, S_OK);
    SignalFence(Second, Second->Reply, 6, S_OK);
    SignalFence(Second, Second->Reply, 5, E_INVALIDARG);
    SignalFence(First, First->Reply, 7, S_OK);
    SignalFence(First, First->Fence, 3, S_OK);

    ID3D11Query_Release(Query);
}

static const char KeptSource[] =
    "cbuffer A : register(b0) { float4 Color; }\n"
    "cbuffer B : register(b1) { float4 Alpha; }\n"
    "float4 VS(float2 Position : POSITION) : SV_Position { return float4(Position, 0, 1); }\n"
    "float4 PS() : SV_Target { return Color + Alpha; }\n";

static ID3DBlob *Compile(const char *Entry, const char *Profile)
{
    ID3DBlob *Code = NULL, *Errors = NULL;
    HRESULT Hr = D3DCompile(KeptSource, sizeof(KeptSource) - 1, NULL, NULL, NULL, Entry, Profile, 0, 0, &Code, &Errors);

    ok(Hr == S_OK, "%s: %#lx %s\n", Entry, Hr, Errors ? (const char *)ID3D10Blob_GetBufferPointer(Errors) : "");
    if (Errors) ID3D10Blob_Release(Errors);
    return Code;
}

static void SetColor(ID3D11DeviceContext *Context, ID3D11Buffer *Buffer, const FLOAT *Color)
{
    D3D11_MAPPED_SUBRESOURCE Mapped;
    HRESULT Hr = ID3D11DeviceContext_Map(Context, (ID3D11Resource *)Buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &Mapped);

    ok(Hr == S_OK, "Map to discard: %#lx\n", Hr);
    if (FAILED(Hr)) return;
    memcpy(Mapped.pData, Color, 4 * sizeof(FLOAT));
    ID3D11DeviceContext_Unmap(Context, (ID3D11Resource *)Buffer, 0);
}

typedef struct _KEPT
{
    ID3DBlob *VsCode, *PsCode;
    ID3D11Buffer *Color, *Alpha, *Vertices;
    ID3D11VertexShader *Vs;
    ID3D11PixelShader *Ps;
    ID3D11InputLayout *Layout;
    ID3D11RasterizerState *Rasterizer;
    ID3D11BlendState *Blend;
    IDXGIDevice2 *Dxgi;
    HANDLE Event;
} KEPT;

static BOOL CreateKept(SIDE *Second, KEPT *Kept)
{
    static const D3D11_INPUT_ELEMENT_DESC Element = { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 };
    static const FLOAT Triangle[6] = { -1, -1, -1, 3, 3, -1 };
    D3D11_BUFFER_DESC Desc = { 16, D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE };
    D3D11_SUBRESOURCE_DATA Initial = { Triangle };
    D3D11_RASTERIZER_DESC RasterizerDesc = { D3D11_FILL_SOLID, D3D11_CULL_NONE };
    D3D11_BLEND_DESC BlendDesc = { FALSE, FALSE };
    HRESULT Hr;

    memset(Kept, 0, sizeof(*Kept));
    Kept->Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    Kept->VsCode = Compile("VS", "vs_4_0");
    Kept->PsCode = Compile("PS", "ps_4_0");
    if (!Kept->VsCode || !Kept->PsCode) return FALSE;
    Hr = ID3D11Device_CreateVertexShader(Second->Device, ID3D10Blob_GetBufferPointer(Kept->VsCode), ID3D10Blob_GetBufferSize(Kept->VsCode), NULL, &Kept->Vs);
    ok(Hr == S_OK, "CreateVertexShader: %#lx\n", Hr);
    Hr = ID3D11Device_CreatePixelShader(Second->Device, ID3D10Blob_GetBufferPointer(Kept->PsCode), ID3D10Blob_GetBufferSize(Kept->PsCode), NULL, &Kept->Ps);
    ok(Hr == S_OK, "CreatePixelShader: %#lx\n", Hr);
    Hr = ID3D11Device_CreateInputLayout(Second->Device, &Element, 1, ID3D10Blob_GetBufferPointer(Kept->VsCode), ID3D10Blob_GetBufferSize(Kept->VsCode), &Kept->Layout);
    ok(Hr == S_OK, "CreateInputLayout: %#lx\n", Hr);
    Hr = ID3D11Device_CreateBuffer(Second->Device, &Desc, NULL, &Kept->Color);
    ok(Hr == S_OK, "dynamic buffer: %#lx\n", Hr);
    Desc.Usage = D3D11_USAGE_DEFAULT;
    Desc.CPUAccessFlags = 0;
    Hr = ID3D11Device_CreateBuffer(Second->Device, &Desc, NULL, &Kept->Alpha);
    ok(Hr == S_OK, "default buffer: %#lx\n", Hr);
    Desc.ByteWidth = sizeof(Triangle);
    Desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    Hr = ID3D11Device_CreateBuffer(Second->Device, &Desc, &Initial, &Kept->Vertices);
    ok(Hr == S_OK, "vertex buffer: %#lx\n", Hr);
    RasterizerDesc.DepthClipEnable = RasterizerDesc.ScissorEnable = TRUE;
    Hr = ID3D11Device_CreateRasterizerState(Second->Device, &RasterizerDesc, &Kept->Rasterizer);
    ok(Hr == S_OK, "CreateRasterizerState: %#lx\n", Hr);
    BlendDesc.RenderTarget[0].BlendEnable = TRUE;
    BlendDesc.RenderTarget[0].SrcBlend = BlendDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_BLEND_FACTOR;
    BlendDesc.RenderTarget[0].DestBlend = BlendDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
    BlendDesc.RenderTarget[0].BlendOp = BlendDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    BlendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    Hr = ID3D11Device_CreateBlendState(Second->Device, &BlendDesc, &Kept->Blend);
    ok(Hr == S_OK, "CreateBlendState: %#lx\n", Hr);
    Hr = ID3D11Device_QueryInterface(Second->Device, &IID_IDXGIDevice2, (void **)&Kept->Dxgi);
    ok(Hr == S_OK, "IDXGIDevice2: %#lx\n", Hr);
    return Kept->Vs && Kept->Ps && Kept->Layout && Kept->Color && Kept->Alpha && Kept->Vertices && Kept->Rasterizer &&
        Kept->Blend && Kept->Dxgi && Kept->Event;
}

static void ReleaseKept(KEPT *Kept)
{
#define DROP(Object) do { if (Kept->Object) IUnknown_Release((IUnknown *)Kept->Object); } while (0)
    DROP(Dxgi); DROP(Blend); DROP(Rasterizer); DROP(Layout); DROP(Ps); DROP(Vs);
    DROP(Vertices); DROP(Alpha); DROP(Color); DROP(PsCode); DROP(VsCode);
#undef DROP
    if (Kept->Event) CloseHandle(Kept->Event);
}

/* Everything handed to a call is the caller's again once it returns, however long the work has to wait */
static void DrawKept(SIDE *First, SIDE *Second, KEPT *Kept)
{
    static const FLOAT OnlyRed[4] = { 1, 0, 0, 0 }, OnlyGreen[4] = { 0, 1, 0, 0 };
    ID3D11DeviceContext *Context = Second->Context;
    D3D11_MAPPED_SUBRESOURCE Mapped;
    ID3D11RenderTargetView *Target;
    ID3D11Buffer *Buffers[2];
    FLOAT Values[4] = { 0, 0, 0, 1 };
    D3D11_VIEWPORT Viewport = { 0, 0, SIZE, SIZE, 0, 1 };
    D3D11_RECT Scissor = { 0, 0, SIZE / 2, SIZE };
    UINT Stride = 2 * sizeof(FLOAT), Offset = 0, X, Y, Bad = 0;
    HRESULT Hr;

    WaitFence(Second, Second->Fence, 4);
    ID3D11DeviceContext_UpdateSubresource(Context, (ID3D11Resource *)Kept->Alpha, 0, NULL, Values, 0, 0);
    SetColor(Context, Kept->Color, OnlyRed);
    Buffers[0] = Kept->Color;
    Buffers[1] = Kept->Alpha;
    ID3D11DeviceContext_PSSetConstantBuffers(Context, 0, 2, Buffers);
    Buffers[0] = Kept->Vertices;
    ID3D11DeviceContext_IASetVertexBuffers(Context, 0, 1, Buffers, &Stride, &Offset);
    ID3D11DeviceContext_IASetInputLayout(Context, Kept->Layout);
    ID3D11DeviceContext_IASetPrimitiveTopology(Context, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(Context, Kept->Vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(Context, Kept->Ps, NULL, 0);
    ID3D11DeviceContext_RSSetState(Context, Kept->Rasterizer);
    ID3D11DeviceContext_RSSetViewports(Context, 1, &Viewport);
    ID3D11DeviceContext_RSSetScissorRects(Context, 1, &Scissor);
    Values[0] = Values[1] = Values[2] = 1;
    ID3D11DeviceContext_OMSetBlendState(Context, Kept->Blend, Values, ~0u);
    Target = Second->TargetView;
    ID3D11DeviceContext_OMSetRenderTargets(Context, 1, &Target, NULL);
    memset(Buffers, 0, sizeof(Buffers));
    memset(Values, 0, sizeof(Values));
    memset(&Viewport, 0, sizeof(Viewport));
    Target = NULL;
    Stride = Offset = 1;
    ID3D11DeviceContext_Draw(Context, 3, 0);
    SetColor(Context, Kept->Color, OnlyGreen);
    Scissor.left = SIZE / 2;
    Scissor.right = SIZE;
    ID3D11DeviceContext_RSSetScissorRects(Context, 1, &Scissor);
    memset(&Scissor, 0, sizeof(Scissor));
    ID3D11DeviceContext_Draw(Context, 3, 0);
    ID3D11DeviceContext_CopyResource(Context, (ID3D11Resource *)Second->Staging, (ID3D11Resource *)Second->Target);
    Hr = IDXGIDevice2_EnqueueSetEvent(Kept->Dxgi, Kept->Event);
    ok(Hr == S_OK, "EnqueueSetEvent: %#lx\n", Hr);
    ok(WaitForSingleObject(Kept->Event, 0) == WAIT_TIMEOUT, "the event is set before the fence\n");

    SignalFence(First, First->Fence, 4, S_OK);
    Hr = ID3D11DeviceContext_Map(Context, (ID3D11Resource *)Second->Staging, 0, D3D11_MAP_READ, 0, &Mapped);
    ok(Hr == S_OK, "Map: %#lx\n", Hr);
    if (SUCCEEDED(Hr))
    {
        for (Y = 0; Y < SIZE; Y++)
            for (X = 0; X < SIZE; X++)
            {
                UINT Pixel = ((const UINT *)((const BYTE *)Mapped.pData + Y * Mapped.RowPitch))[X];
                UINT Wanted = X < SIZE / 2 ? RED : GREEN;
                if (Pixel != Wanted && !Bad++) trace("pixel %u,%u is %#x, expected %#x\n", X, Y, Pixel, Wanted);
            }
        ok(!Bad, "%u wrong pixels drawn behind the wait\n", Bad);
        ID3D11DeviceContext_Unmap(Context, (ID3D11Resource *)Second->Staging, 0);
    }
    ok(WaitForSingleObject(Kept->Event, 5000) == WAIT_OBJECT_0, "the event is not set after the fence\n");
    ID3D11DeviceContext_ClearState(Context);
}

static void TestKeptState(SIDE *First, SIDE *Second)
{
    KEPT Kept;

    if (CreateKept(Second, &Kept)) DrawKept(First, Second, &Kept);
    ReleaseKept(&Kept);
}

static BOOL ShareFence(SIDE *First, SIDE *Second, ID3D11Fence **Created, ID3D11Fence **Opened)
{
    HANDLE Shared = NULL;
    HRESULT Hr;

    Hr = ID3D11Device5_CreateFence(First->Device5, 0, D3D11_FENCE_FLAG_SHARED, &IID_ID3D11Fence, (void **)Created);
    ok(Hr == S_OK, "CreateFence: %#lx\n", Hr);
    if (!*Created) return FALSE;
    Hr = ID3D11Fence_CreateSharedHandle(*Created, NULL, GENERIC_ALL, NULL, &Shared);
    ok(Hr == S_OK, "CreateSharedHandle: %#lx\n", Hr);
    if (!Shared) return FALSE;
    Hr = ID3D11Device5_OpenSharedFence(Second->Device5, Shared, &IID_ID3D11Fence, (void **)Opened);
    ok(Hr == S_OK, "OpenSharedFence: %#lx\n", Hr);
    CloseHandle(Shared);
    return *Opened != NULL;
}

static void TestDriver(D3D_DRIVER_TYPE Type, const char *Name)
{
    HANDLE Texture = NULL;
    IDXGIResource *Dxgi = NULL;
    SIDE First, Second;
    HRESULT Hr;

    memset(&Second, 0, sizeof(Second));
    if (!CreateSide(&First, Type, NULL))
    {
        skip("%s: no device\n", Name);
        ReleaseSide(&First);
        return;
    }
    trace("%s\n", Name);
    Hr = ID3D11Texture2D_QueryInterface(First.Shared, &IID_IDXGIResource, (void **)&Dxgi);
    ok(Hr == S_OK, "IDXGIResource: %#lx\n", Hr);
    if (Dxgi)
    {
        Hr = IDXGIResource_GetSharedHandle(Dxgi, &Texture);
        ok(Hr == S_OK, "GetSharedHandle: %#lx\n", Hr);
        IDXGIResource_Release(Dxgi);
    }
    if (Texture && CreateSide(&Second, Type, Texture) && ShareFence(&First, &Second, &First.Fence, &Second.Fence) &&
        ShareFence(&First, &Second, &First.Reply, &Second.Reply))
    {
        TestOrder(&First, &Second);
        TestKeptState(&First, &Second);
    }
    ReleaseSide(&Second);
    ReleaseSide(&First);
}

START_TEST(fence_order)
{
    TestDriver(D3D_DRIVER_TYPE_WARP, "software");
    TestDriver(D3D_DRIVER_TYPE_HARDWARE, "default adapter");
}
