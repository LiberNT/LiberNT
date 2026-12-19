/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     ID3D11Query Begin, End and GetData ordering
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <d3dcompiler.h>

#define QUERY_ORDER_WAIT_MS 5000
#define QUERY_ORDER_TARGET_SIZE 16

static HRESULT WaitForQuery(ID3D11DeviceContext *Context, ID3D11Query *Query)
{
    DWORD Start = GetTickCount();
    HRESULT Hr;

    do
    {
        Hr = Context->GetData(Query, NULL, 0, 0);
        if (Hr != S_FALSE) break;
        Sleep(1);
    } while (GetTickCount() - Start < QUERY_ORDER_WAIT_MS);
    return Hr;
}

static ID3D11Query *CreateOcclusionQuery(ID3D11Device *Device)
{
    D3D11_QUERY_DESC Desc = {D3D11_QUERY_OCCLUSION, 0};
    ID3D11Query *Query = NULL;
    HRESULT Hr = Device->CreateQuery(&Desc, &Query);

    ok(Hr == S_OK, "CreateQuery: %#lx\n", Hr);
    return Query;
}

static void TestNeverStarted(ID3D11Device *Device, ID3D11DeviceContext *Context)
{
    ID3D11Query *Query = CreateOcclusionQuery(Device);
    HRESULT Hr;

    if (!Query) return;
    Hr = Context->GetData(Query, NULL, 0, 0);
    ok(Hr == DXGI_ERROR_INVALID_CALL, "GetData on a new query: %#lx\n", Hr);
    Query->Release();
}

static void TestEndWithoutBegin(ID3D11Device *Device, ID3D11DeviceContext *Context)
{
    ID3D11Query *Query = CreateOcclusionQuery(Device);
    HRESULT Hr;

    if (!Query) return;
    Context->End(Query);
    Hr = WaitForQuery(Context, Query);
    trace("GetData after End without Begin: %#lx\n", Hr);
    ok(Hr == S_OK, "GetData after End without Begin: %#lx\n", Hr);
    Query->Release();
}

static void TestBeginTwice(ID3D11Device *Device, ID3D11DeviceContext *Context)
{
    ID3D11Query *Query = CreateOcclusionQuery(Device);
    HRESULT Hr;

    if (!Query) return;
    Context->Begin(Query);
    Hr = Context->GetData(Query, NULL, 0, 0);
    ok(Hr == DXGI_ERROR_INVALID_CALL, "GetData while active: %#lx\n", Hr);
    Context->Begin(Query);
    Hr = Context->GetData(Query, NULL, 0, 0);
    ok(Hr == DXGI_ERROR_INVALID_CALL, "GetData after a second Begin: %#lx\n", Hr);
    Context->End(Query);
    Hr = WaitForQuery(Context, Query);
    ok(Hr == S_OK, "GetData after Begin, Begin, End: %#lx\n", Hr);
    Context->End(Query);
    Hr = WaitForQuery(Context, Query);
    trace("GetData after a second End: %#lx\n", Hr);
    ok(Hr == S_OK, "GetData after a second End: %#lx\n", Hr);
    Query->Release();
}

static void TestBeginBoundPredicate(ID3D11Device *Device, ID3D11DeviceContext *Context)
{
    D3D11_QUERY_DESC Desc = {D3D11_QUERY_OCCLUSION_PREDICATE, 0};
    ID3D11Predicate *Predicate = NULL;
    ID3D11Query *Query;
    HRESULT Hr = Device->CreatePredicate(&Desc, &Predicate);

    ok(Hr == S_OK, "CreatePredicate: %#lx\n", Hr);
    if (!Predicate) return;
    Query = static_cast<ID3D11Query *>(static_cast<ID3D11Asynchronous *>(Predicate));
    Context->Begin(Predicate);
    Context->End(Predicate);
    Hr = WaitForQuery(Context, Query);
    ok(Hr == S_OK, "GetData on an ended predicate: %#lx\n", Hr);
    Context->SetPredication(Predicate, FALSE);
    Context->Begin(Predicate);
    Hr = Context->GetData(Predicate, NULL, 0, 0);
    trace("GetData after Begin of the bound predicate: %#lx\n", Hr);
    ok(Hr == DXGI_ERROR_INVALID_CALL, "GetData after Begin of the bound predicate: %#lx\n", Hr);
    Context->End(Predicate);
    Hr = WaitForQuery(Context, Query);
    trace("GetData after End of the bound predicate: %#lx\n", Hr);
    ok(Hr == S_OK, "GetData after End of the bound predicate: %#lx\n", Hr);
    Context->SetPredication(NULL, FALSE);
    Predicate->Release();
}

static void CheckCounts(const char *Name, ID3D11DeviceContext *Context, ID3D11Query *Samples, ID3D11Query *Statistics)
{
    D3D11_QUERY_DATA_PIPELINE_STATISTICS Data = {0};
    UINT64 Count = 0;
    HRESULT Hr;

    Hr = WaitForQuery(Context, Samples);
    ok(Hr == S_OK, "%s: occlusion query: %#lx\n", Name, Hr);
    Hr = Context->GetData(Samples, &Count, sizeof(Count), 0);
    ok(Hr == S_OK, "%s: occlusion data: %#lx\n", Name, Hr);
    ok(Count == QUERY_ORDER_TARGET_SIZE * QUERY_ORDER_TARGET_SIZE, "%s: %I64u samples\n", Name, Count);
    Hr = WaitForQuery(Context, Statistics);
    ok(Hr == S_OK, "%s: statistics query: %#lx\n", Name, Hr);
    Hr = Context->GetData(Statistics, &Data, sizeof(Data), 0);
    ok(Hr == S_OK, "%s: statistics data: %#lx\n", Name, Hr);
    ok(Data.IAVertices == 3, "%s: %I64u vertices\n", Name, Data.IAVertices);
    ok(Data.IAPrimitives == 1, "%s: %I64u primitives\n", Name, Data.IAPrimitives);
}

static void TestUnpairedCalls(ID3D11Device *Device, ID3D11DeviceContext *Context)
{
    static const char Source[] =
        "float4 vs(uint i : SV_VertexID) : SV_Position { return float4(i == 1 ? 3 : -1, i == 2 ? -3 : 1, 0, 1); }"
        "float4 ps() : SV_Target { return 1; }";
    static const D3D11_QUERY_DESC SamplesDesc = {D3D11_QUERY_OCCLUSION, 0};
    static const D3D11_QUERY_DESC StatisticsDesc = {D3D11_QUERY_PIPELINE_STATISTICS, 0};
    HMODULE Compiler = LoadLibraryW(L"d3dcompiler_47.dll");
    pD3DCompile Compile = Compiler ? reinterpret_cast<pD3DCompile>(GetProcAddress(Compiler, "D3DCompile")) : NULL;
    D3D11_VIEWPORT Viewport = {0, 0, QUERY_ORDER_TARGET_SIZE, QUERY_ORDER_TARGET_SIZE, 0, 1};
    D3D11_TEXTURE2D_DESC TargetDesc = {0};
    ID3D11Query *Unbegun[2] = {}, *Samples = NULL, *Statistics = NULL;
    ID3DBlob *VertexCode = NULL, *PixelCode = NULL;
    ID3D11VertexShader *VertexShader = NULL;
    ID3D11PixelShader *PixelShader = NULL;
    ID3D11RenderTargetView *View = NULL;
    ID3D11Texture2D *Target = NULL;
    HRESULT Hr;

    if (!Compile)
    {
        skip("D3DCompile is unavailable\n");
        return;
    }
    Hr = Compile(Source, sizeof(Source) - 1, NULL, NULL, NULL, "vs", "vs_4_0", 0, 0, &VertexCode, NULL);
    ok(Hr == S_OK, "vertex shader: %#lx\n", Hr);
    Hr = Compile(Source, sizeof(Source) - 1, NULL, NULL, NULL, "ps", "ps_4_0", 0, 0, &PixelCode, NULL);
    ok(Hr == S_OK, "pixel shader: %#lx\n", Hr);
    TargetDesc.Width = TargetDesc.Height = QUERY_ORDER_TARGET_SIZE;
    TargetDesc.MipLevels = TargetDesc.ArraySize = TargetDesc.SampleDesc.Count = 1;
    TargetDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    TargetDesc.BindFlags = D3D11_BIND_RENDER_TARGET;
    Device->CreateTexture2D(&TargetDesc, NULL, &Target);
    if (Target) Device->CreateRenderTargetView(Target, NULL, &View);
    if (VertexCode)
        Device->CreateVertexShader(VertexCode->GetBufferPointer(), VertexCode->GetBufferSize(), NULL, &VertexShader);
    if (PixelCode)
        Device->CreatePixelShader(PixelCode->GetBufferPointer(), PixelCode->GetBufferSize(), NULL, &PixelShader);
    Device->CreateQuery(&SamplesDesc, &Unbegun[0]);
    Device->CreateQuery(&StatisticsDesc, &Unbegun[1]);
    Device->CreateQuery(&SamplesDesc, &Samples);
    Device->CreateQuery(&StatisticsDesc, &Statistics);
    ok(View && VertexShader && PixelShader && Unbegun[0] && Unbegun[1] && Samples && Statistics,
       "Creating the objects failed\n");
    if (View && VertexShader && PixelShader && Unbegun[0] && Unbegun[1] && Samples && Statistics)
    {
        Context->OMSetRenderTargets(1, &View, NULL);
        Context->RSSetViewports(1, &Viewport);
        Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        Context->VSSetShader(VertexShader, NULL, 0);
        Context->PSSetShader(PixelShader, NULL, 0);

        Context->End(Unbegun[0]);
        Context->End(Unbegun[1]);
        Context->Begin(Samples);
        Context->Begin(Statistics);
        Context->Draw(3, 0);
        Context->End(Samples);
        Context->End(Statistics);
        CheckCounts("after an End without Begin", Context, Samples, Statistics);
        Hr = WaitForQuery(Context, Unbegun[0]);
        ok(Hr == S_OK, "occlusion query ended without Begin: %#lx\n", Hr);
        Hr = WaitForQuery(Context, Unbegun[1]);
        ok(Hr == S_OK, "statistics query ended without Begin: %#lx\n", Hr);

        Context->Begin(Samples);
        Context->Begin(Statistics);
        Context->Draw(3, 0);
        Context->Begin(Samples);
        Context->Begin(Statistics);
        Context->Draw(3, 0);
        Context->End(Samples);
        Context->End(Statistics);
        CheckCounts("after a second Begin", Context, Samples, Statistics);
        Context->ClearState();
    }
    if (Statistics) Statistics->Release();
    if (Samples) Samples->Release();
    if (Unbegun[1]) Unbegun[1]->Release();
    if (Unbegun[0]) Unbegun[0]->Release();
    if (PixelShader) PixelShader->Release();
    if (VertexShader) VertexShader->Release();
    if (View) View->Release();
    if (Target) Target->Release();
    if (PixelCode) PixelCode->Release();
    if (VertexCode) VertexCode->Release();
    FreeLibrary(Compiler);
}

START_TEST(query_order)
{
    typedef HRESULT (WINAPI *CREATE_DEVICE)(IDXGIAdapter *, D3D_DRIVER_TYPE, HMODULE,
        UINT, const D3D_FEATURE_LEVEL *, UINT, UINT, ID3D11Device **,
        D3D_FEATURE_LEVEL *, ID3D11DeviceContext **);
    HMODULE Module = LoadLibraryW(L"d3d11.dll");
    CREATE_DEVICE Create;
    ID3D11Device *Device = NULL;
    ID3D11DeviceContext *Context = NULL;
    HRESULT Hr;

    if (!Module) { skip("d3d11.dll is unavailable\n"); return; }
    Create = reinterpret_cast<CREATE_DEVICE>(GetProcAddress(Module, "D3D11CreateDevice"));
    if (!Create) { skip("D3D11CreateDevice is unavailable\n"); FreeLibrary(Module); return; }
    Hr = Create(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, &Context);
    if (FAILED(Hr)) { skip("Hardware D3D11 unavailable: %#lx\n", Hr); FreeLibrary(Module); return; }

    TestNeverStarted(Device, Context);
    TestEndWithoutBegin(Device, Context);
    TestBeginTwice(Device, Context);
    TestBeginBoundPredicate(Device, Context);
    TestUnpairedCalls(Device, Context);

    Context->Release();
    Device->Release();
    FreeLibrary(Module);
}
