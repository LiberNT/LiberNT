/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which Direct3D 11 operations a predicate holds back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <d3d11_1.h>
#include <d3dcompiler.h>
#include "software_adapter.h"

enum
{
    OP_CLEAR_TARGET,
    OP_CLEAR_DEPTH,
    OP_CLEAR_UINT,
    OP_CLEAR_FLOAT,
    OP_CLEAR_VIEW,
    OP_CLEAR_VIEW_BOX,
    OP_CLEAR_VIEW_UNORDERED,
    OP_CLEAR_BUFFER,
    OP_DRAW,
    OP_DRAW_INSTANCED,
    OP_DRAW_INDEXED,
    OP_DRAW_INDEXED_INSTANCED,
    OP_DRAW_INDIRECT,
    OP_DRAW_INDEXED_INDIRECT,
    OP_DISPATCH,
    OP_DISPATCH_INDIRECT,
    OP_COPY,
    OP_COPY_REGION,
    OP_COPY_REGION1,
    OP_COPY_COUNT,
    OP_UPDATE,
    OP_UPDATE_BOX,
    OP_UPDATE1,
    OP_UPDATE_TEXTURE,
    OP_MAP,
    OP_RESOLVE,
    OP_MIPS,
    OP_COUNT,
};

static const char *const Names[] = {
    "clear target", "clear depth", "clear uint", "clear float", "clear view", "clear view box", "clear view unordered", "clear buffer", "draw", "draw instanced", "draw indexed", "draw indexed instanced", "draw indirect", "draw indexed indirect",
    "dispatch", "dispatch indirect", "copy", "copy region", "copy region1", "copy count", "update", "update box", "update1", "update texture", "map", "resolve", "generate mips",
};

static const char Source[] =
    "RWByteAddressBuffer u : register(u0);\n"
    "float4 vs(uint id : SV_VertexID) : SV_Position { return float4(id == 2 ? 3 : -1, id == 1 ? 3 : -1, 0.5, 1); }\n"
    "float4 ps() : SV_Target { return 1; }\n"
    "[numthreads(1, 1, 1)] void cs() { u.Store(0, 9); }\n";

struct PREDICATION
{
    ID3D11Device *Device;
    ID3D11DeviceContext *Immediate, *Deferred;
    ID3D11DeviceContext1 *Context1[2];
    BOOL Software;
    ID3D11VertexShader *Vertex;
    ID3D11PixelShader *Pixel;
    ID3D11ComputeShader *Compute;
    ID3D11Texture2D *Target, *Depth, *Samples, *Resolved, *Mips, *TextureReadback, *DepthReadback;
    ID3D11RenderTargetView *TargetView, *BufferView, *SamplesView, *MipsView;
    ID3D11DepthStencilView *DepthView;
    ID3D11ShaderResourceView *MipsResource;
    ID3D11Buffer *Output, *Sevens, *Dynamic, *Counted, *Arguments, *Indices, *Readback;
    ID3D11UnorderedAccessView *Raw, *Float, *Counter;
    ID3D11DepthStencilState *NoDepth;
};

static ID3D11Buffer *Buffer(PREDICATION *Test, UINT Bind, UINT Misc, D3D11_USAGE Usage, UINT Access, const void *Data)
{
    const D3D11_BUFFER_DESC Desc = { 64, Usage, Bind, Access, Misc, Misc & D3D11_RESOURCE_MISC_BUFFER_STRUCTURED ? 4u : 0u };
    const D3D11_SUBRESOURCE_DATA Initial = { Data };
    ID3D11Buffer *Result = NULL;
    const HRESULT hr = Test->Device->CreateBuffer(&Desc, Data ? &Initial : NULL, &Result);

    ok(hr == S_OK, "buffer: %#lx\n", hr);
    return Result;
}

static ID3D11Texture2D *Texture(PREDICATION *Test, DXGI_FORMAT Format, UINT Bind, UINT Levels, UINT Samples, UINT Misc, BOOL Staging)
{
    const D3D11_TEXTURE2D_DESC Desc = { 4, 4, Levels, 1, Format, { Samples, 0 }, Staging ? D3D11_USAGE_STAGING : D3D11_USAGE_DEFAULT, Bind, Staging ? (UINT)D3D11_CPU_ACCESS_READ : 0, Misc };
    ID3D11Texture2D *Result = NULL;
    const HRESULT hr = Test->Device->CreateTexture2D(&Desc, NULL, &Result);

    ok(hr == S_OK, "texture %u: %#lx\n", Format, hr);
    return Result;
}

static ID3D11UnorderedAccessView *Uav(PREDICATION *Test, ID3D11Buffer *Resource, DXGI_FORMAT Format, UINT Flags)
{
    D3D11_UNORDERED_ACCESS_VIEW_DESC Desc = { Format, D3D11_UAV_DIMENSION_BUFFER };
    ID3D11UnorderedAccessView *Result = NULL;
    HRESULT hr;

    Desc.Buffer.NumElements = 16;
    Desc.Buffer.Flags = Flags;
    hr = Test->Device->CreateUnorderedAccessView(Resource, &Desc, &Result);
    ok(hr == S_OK, "unordered view %u: %#lx\n", Format, hr);
    return Result;
}

static ID3DBlob *Compile(const char *Entry, const char *Profile)
{
    ID3DBlob *Code = NULL;
    const HRESULT hr = D3DCompile(Source, sizeof(Source) - 1, NULL, NULL, NULL, Entry, Profile, 0, 0, &Code, NULL);

    ok(hr == S_OK, "%s: %#lx\n", Entry, hr);
    return Code;
}

static BOOL Init(PREDICATION *Test)
{
    static const UINT Sevens[16] = { 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7 }, Arguments[16] = { 3, 1, 0, 0, 1, 1, 1, 0, 3, 1, 0, 0, 0 }, Indices[16] = { 0, 1, 2 };
    const D3D11_DEPTH_STENCIL_DESC NoDepth = { FALSE, D3D11_DEPTH_WRITE_MASK_ZERO, D3D11_COMPARISON_ALWAYS };
    D3D11_RENDER_TARGET_VIEW_DESC BufferView = { DXGI_FORMAT_R32_FLOAT, D3D11_RTV_DIMENSION_BUFFER };
    const D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    ID3DBlob *Vertex, *Pixel, *Compute;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Test->Device, NULL, &Test->Immediate);
    if (FAILED(hr))
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Test->Device, NULL, &Test->Immediate);
    if (FAILED(hr))
    {
        skip("no Direct3D 11 device, %#lx\n", hr);
        return FALSE;
    }
    Test->Software = IsSoftwareDevice(Test->Device);
    Vertex = Compile("vs", "vs_5_0");
    Pixel = Compile("ps", "ps_5_0");
    Compute = Compile("cs", "cs_5_0");
    if (Vertex && Pixel && Compute)
    {
        Test->Device->CreateVertexShader(Vertex->GetBufferPointer(), Vertex->GetBufferSize(), NULL, &Test->Vertex);
        Test->Device->CreatePixelShader(Pixel->GetBufferPointer(), Pixel->GetBufferSize(), NULL, &Test->Pixel);
        Test->Device->CreateComputeShader(Compute->GetBufferPointer(), Compute->GetBufferSize(), NULL, &Test->Compute);
    }
    if (Vertex)
        Vertex->Release();
    if (Pixel)
        Pixel->Release();
    if (Compute)
        Compute->Release();
    hr = Test->Device->CreateDeferredContext(0, &Test->Deferred);
    ok(hr == S_OK, "deferred context: %#lx\n", hr);
    Test->Output = Buffer(Test, D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_RENDER_TARGET, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS, D3D11_USAGE_DEFAULT, 0, NULL);
    Test->Sevens = Buffer(Test, D3D11_BIND_VERTEX_BUFFER, 0, D3D11_USAGE_DEFAULT, 0, Sevens);
    Test->Dynamic = Buffer(Test, D3D11_BIND_VERTEX_BUFFER, 0, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE, NULL);
    Test->Counted = Buffer(Test, D3D11_BIND_UNORDERED_ACCESS, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, D3D11_USAGE_DEFAULT, 0, NULL);
    Test->Arguments = Buffer(Test, 0, D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS, D3D11_USAGE_DEFAULT, 0, Arguments);
    Test->Indices = Buffer(Test, D3D11_BIND_INDEX_BUFFER, 0, D3D11_USAGE_DEFAULT, 0, Indices);
    Test->Readback = Buffer(Test, 0, 0, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ, NULL);
    Test->Target = Texture(Test, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET, 1, 1, 0, FALSE);
    Test->Depth = Texture(Test, DXGI_FORMAT_D32_FLOAT, D3D11_BIND_DEPTH_STENCIL, 1, 1, 0, FALSE);
    Test->Samples = Texture(Test, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET, 1, 4, 0, FALSE);
    Test->Resolved = Texture(Test, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET, 1, 1, 0, FALSE);
    Test->Mips = Texture(Test, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, 3, 1, D3D11_RESOURCE_MISC_GENERATE_MIPS, FALSE);
    Test->TextureReadback = Texture(Test, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 1, 1, 0, TRUE);
    Test->DepthReadback = Texture(Test, DXGI_FORMAT_D32_FLOAT, 0, 1, 1, 0, TRUE);
    if (!Test->Compute || !Test->Vertex || !Test->Pixel || !Test->Deferred || !Test->Output || !Test->Sevens || !Test->Dynamic || !Test->Counted || !Test->Arguments || !Test->Indices ||
        !Test->Readback || !Test->Target || !Test->Depth || !Test->Samples || !Test->Resolved || !Test->Mips || !Test->TextureReadback || !Test->DepthReadback)
        return FALSE;
    Test->Raw = Uav(Test, Test->Output, DXGI_FORMAT_R32_TYPELESS, D3D11_BUFFER_UAV_FLAG_RAW);
    Test->Float = Uav(Test, Test->Output, DXGI_FORMAT_R32_FLOAT, 0);
    Test->Counter = Uav(Test, Test->Counted, DXGI_FORMAT_UNKNOWN, D3D11_BUFFER_UAV_FLAG_COUNTER);
    BufferView.Buffer.NumElements = 16;
    Test->Device->CreateRenderTargetView(Test->Output, &BufferView, &Test->BufferView);
    Test->Device->CreateRenderTargetView(Test->Target, NULL, &Test->TargetView);
    Test->Device->CreateRenderTargetView(Test->Samples, NULL, &Test->SamplesView);
    Test->Device->CreateRenderTargetView(Test->Mips, NULL, &Test->MipsView);
    Test->Device->CreateDepthStencilView(Test->Depth, NULL, &Test->DepthView);
    Test->Device->CreateShaderResourceView(Test->Mips, NULL, &Test->MipsResource);
    Test->Device->CreateDepthStencilState(&NoDepth, &Test->NoDepth);
    Test->Immediate->QueryInterface(IID_ID3D11DeviceContext1, (void **)&Test->Context1[0]);
    Test->Deferred->QueryInterface(IID_ID3D11DeviceContext1, (void **)&Test->Context1[1]);
    ok(Test->TargetView && Test->BufferView && Test->SamplesView && Test->MipsView && Test->DepthView && Test->MipsResource && Test->NoDepth && Test->Context1[0] && Test->Context1[1], "missing objects\n");
    return Test->Raw && Test->Float && Test->Counter && Test->TargetView && Test->BufferView && Test->SamplesView && Test->MipsView && Test->DepthView && Test->MipsResource && Test->NoDepth && Test->Context1[0] &&
           Test->Context1[1];
}

static void Setup(PREDICATION *Test, ID3D11DeviceContext *Context)
{
    const D3D11_VIEWPORT Viewport = { 0, 0, 4, 4, 0, 1 };

    Context->ClearState();
    Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    Context->IASetIndexBuffer(Test->Indices, DXGI_FORMAT_R32_UINT, 0);
    Context->VSSetShader(Test->Vertex, NULL, 0);
    Context->PSSetShader(Test->Pixel, NULL, 0);
    Context->CSSetShader(Test->Compute, NULL, 0);
    Context->RSSetViewports(1, &Viewport);
    Context->OMSetRenderTargets(1, &Test->TargetView, NULL);
    Context->OMSetDepthStencilState(Test->NoDepth, 0);
    Context->CSSetUnorderedAccessViews(0, 1, &Test->Raw, NULL);
}

static void Reset(PREDICATION *Test)
{
    static const float Black[4] = {}, White[4] = { 1, 1, 1, 1 };
    static const UINT Zero[16] = {};
    const UINT Count = 5;
    D3D11_MAPPED_SUBRESOURCE Map;

    Test->Immediate->UpdateSubresource(Test->Output, 0, NULL, Zero, 0, 0);
    Test->Immediate->ClearRenderTargetView(Test->TargetView, Black);
    Test->Immediate->ClearRenderTargetView(Test->MipsView, Black);
    Test->Immediate->GenerateMips(Test->MipsResource);
    Test->Immediate->ClearRenderTargetView(Test->MipsView, White);
    Test->Immediate->ClearRenderTargetView(Test->SamplesView, White);
    Test->Immediate->UpdateSubresource(Test->Resolved, 0, NULL, Zero, 16, 0);
    Test->Immediate->ClearDepthStencilView(Test->DepthView, D3D11_CLEAR_DEPTH, 0, 0);
    Test->Immediate->CSSetUnorderedAccessViews(1, 1, &Test->Counter, &Count);
    if (SUCCEEDED(Test->Immediate->Map(Test->Dynamic, 0, D3D11_MAP_WRITE_DISCARD, 0, &Map)))
    {
        memset(Map.pData, 0, 64);
        Test->Immediate->Unmap(Test->Dynamic, 0);
    }
}

static void Operate(PREDICATION *Test, ID3D11DeviceContext *Context, ID3D11DeviceContext1 *Context1, UINT Operation)
{
    static const float White[4] = { 1, 1, 1, 1 };
    static const UINT Ones[16] = { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 };
    const D3D11_BOX Box = { 0, 0, 0, 16, 1, 1 };
    const D3D11_RECT Corner = { 0, 0, 2, 2 };
    D3D11_MAPPED_SUBRESOURCE Map;

    switch (Operation)
    {
        case OP_CLEAR_TARGET: Context->ClearRenderTargetView(Test->TargetView, White); break;
        case OP_CLEAR_DEPTH: Context->ClearDepthStencilView(Test->DepthView, D3D11_CLEAR_DEPTH, 1, 0); break;
        case OP_CLEAR_UINT: Context->ClearUnorderedAccessViewUint(Test->Raw, Ones); break;
        case OP_CLEAR_FLOAT: Context->ClearUnorderedAccessViewFloat(Test->Float, White); break;
        case OP_CLEAR_VIEW: Context1->ClearView(Test->TargetView, White, NULL, 0); break;
        case OP_CLEAR_VIEW_BOX: Context1->ClearView(Test->TargetView, White, &Corner, 1); break;
        case OP_CLEAR_VIEW_UNORDERED: Context1->ClearView(Test->Float, White, NULL, 0); break;
        case OP_CLEAR_BUFFER: Context->ClearRenderTargetView(Test->BufferView, White); break;
        case OP_DRAW: Context->Draw(3, 0); break;
        case OP_DRAW_INSTANCED: Context->DrawInstanced(3, 1, 0, 0); break;
        case OP_DRAW_INDEXED: Context->DrawIndexed(3, 0, 0); break;
        case OP_DRAW_INDEXED_INSTANCED: Context->DrawIndexedInstanced(3, 1, 0, 0, 0); break;
        case OP_DRAW_INDIRECT: Context->DrawInstancedIndirect(Test->Arguments, 0); break;
        case OP_DRAW_INDEXED_INDIRECT: Context->DrawIndexedInstancedIndirect(Test->Arguments, 32); break;
        case OP_DISPATCH: Context->Dispatch(1, 1, 1); break;
        case OP_DISPATCH_INDIRECT: Context->DispatchIndirect(Test->Arguments, 16); break;
        case OP_COPY: Context->CopyResource(Test->Output, Test->Sevens); break;
        case OP_COPY_REGION: Context->CopySubresourceRegion(Test->Output, 0, 0, 0, 0, Test->Sevens, 0, &Box); break;
        case OP_COPY_REGION1: Context1->CopySubresourceRegion1(Test->Output, 0, 0, 0, 0, Test->Sevens, 0, &Box, 0); break;
        case OP_COPY_COUNT: Context->CopyStructureCount(Test->Output, 0, Test->Counter); break;
        case OP_UPDATE: Context->UpdateSubresource(Test->Output, 0, NULL, Ones, 0, 0); break;
        case OP_UPDATE_BOX: Context->UpdateSubresource(Test->Output, 0, &Box, Ones, 0, 0); break;
        case OP_UPDATE1: Context1->UpdateSubresource1(Test->Output, 0, &Box, Ones, 0, 0, 0); break;
        case OP_UPDATE_TEXTURE: Context->UpdateSubresource(Test->Target, 0, NULL, Ones, 16, 0); break;
        case OP_MAP:
            if (SUCCEEDED(Context->Map(Test->Dynamic, 0, D3D11_MAP_WRITE_DISCARD, 0, &Map)))
            {
                memcpy(Map.pData, Ones, sizeof(Ones));
                Context->Unmap(Test->Dynamic, 0);
            }
            break;
        case OP_RESOLVE: Context->ResolveSubresource(Test->Resolved, 0, Test->Samples, 0, DXGI_FORMAT_R8G8B8A8_UNORM); break;
        case OP_MIPS: Context->GenerateMips(Test->MipsResource); break;
    }
}

static BOOL Performed(PREDICATION *Test, UINT Operation)
{
    ID3D11Resource *Readback = Test->Readback;
    D3D11_MAPPED_SUBRESOURCE Map = {};
    UINT Value = 0;
    HRESULT hr;

    switch (Operation)
    {
        case OP_CLEAR_TARGET:
        case OP_CLEAR_VIEW:
        case OP_CLEAR_VIEW_BOX:
        case OP_DRAW:
        case OP_DRAW_INSTANCED:
        case OP_DRAW_INDEXED:
        case OP_DRAW_INDEXED_INSTANCED:
        case OP_DRAW_INDIRECT:
        case OP_DRAW_INDEXED_INDIRECT:
        case OP_UPDATE_TEXTURE: Test->Immediate->CopyResource(Readback = Test->TextureReadback, Test->Target); break;
        case OP_CLEAR_DEPTH: Test->Immediate->CopyResource(Readback = Test->DepthReadback, Test->Depth); break;
        case OP_RESOLVE: Test->Immediate->CopyResource(Readback = Test->TextureReadback, Test->Resolved); break;
        case OP_MIPS: Test->Immediate->CopySubresourceRegion(Readback = Test->TextureReadback, 0, 0, 0, 0, Test->Mips, 1, NULL); break;
        case OP_MAP: Test->Immediate->CopyResource(Readback, Test->Dynamic); break;
        default: Test->Immediate->CopyResource(Readback, Test->Output); break;
    }
    hr = Test->Immediate->Map(Readback, 0, D3D11_MAP_READ, 0, &Map);
    ok(hr == S_OK, "%s: map %#lx\n", Names[Operation], hr);
    if (SUCCEEDED(hr))
    {
        Value = *(const UINT *)Map.pData;
        Test->Immediate->Unmap(Readback, 0);
    }
    return Value != 0;
}

static const struct
{
    const char *Name;
    D3D11_QUERY Query;
    BOOL Draw;
} Cases[] = {
    { "no predicate", D3D11_QUERY_EVENT, FALSE },
    { "nothing visible", D3D11_QUERY_OCCLUSION_PREDICATE, FALSE },
    { "visible", D3D11_QUERY_OCCLUSION_PREDICATE, TRUE },
    { "no overflow", D3D11_QUERY_SO_OVERFLOW_PREDICATE, TRUE },
};

static void Check(PREDICATION *Test, UINT Case, BOOL Value, UINT Deferred, UINT Operation)
{
    ID3D11DeviceContext *Context = Deferred ? Test->Deferred : Test->Immediate;
    ID3D11Predicate *Predicate = NULL;
    ID3D11CommandList *List = NULL;
    BOOL Skipped, Done;
    HRESULT hr;

    Setup(Test, Test->Immediate);
    Setup(Test, Test->Deferred);
    if (Case)
    {
        const D3D11_QUERY_DESC Desc = { Cases[Case].Query, 0 };

        hr = Test->Device->CreatePredicate(&Desc, &Predicate);
        ok(hr == S_OK, "%s: %#lx\n", Cases[Case].Name, hr);
        if (FAILED(hr))
            return;
        Test->Immediate->Begin(Predicate);
        if (Cases[Case].Draw)
            Test->Immediate->Draw(3, 0);
        Test->Immediate->End(Predicate);
    }
    Reset(Test);
    Context->SetPredication(Predicate, Value);
    Operate(Test, Context, Test->Context1[Deferred], Operation);
    if (Deferred)
    {
        hr = Context->FinishCommandList(FALSE, &List);
        ok(hr == S_OK, "%s: finish %#lx\n", Names[Operation], hr);
        if (List)
        {
            Test->Immediate->ExecuteCommandList(List, FALSE);
            List->Release();
        }
    }
    else
    {
        Context->SetPredication(NULL, FALSE);
    }
    Skipped = Case && Cases[Case].Draw == !!Value && Operation != OP_MAP;
    if (Cases[Case].Query == D3D11_QUERY_SO_OVERFLOW_PREDICATE)
        Skipped = !Value && Operation != OP_MAP;
    Done = Performed(Test, Operation);
    /* The driver holds an update back, and hardware drivers write buffers at once. */
    if (Skipped && Done && !Test->Software && Operation >= OP_UPDATE && Operation <= OP_UPDATE1)
        skip("%s, value %u, %s context: the driver does not hold back %s\n", Cases[Case].Name, Value, Deferred ? "deferred" : "immediate", Names[Operation]);
    else
        ok(Done == !Skipped, "%s, value %u, %s context, %s: %s\n", Cases[Case].Name, Value, Deferred ? "deferred" : "immediate", Names[Operation],
           Skipped ? "not held back" : "held back");
    if (Predicate)
        Predicate->Release();
}

START_TEST(predication)
{
    PREDICATION Test = {};

    if (Init(&Test))
    {
        for (UINT Case = 0; Case < ARRAYSIZE(Cases); Case++)
            for (UINT Value = 0; Value < 2; Value++)
                for (UINT Deferred = 0; Deferred < 2; Deferred++)
                    for (UINT Operation = 0; Operation < OP_COUNT; Operation++)
                        Check(&Test, Case, Value, Deferred, Operation);
        ok(Test.Device->GetDeviceRemovedReason() == S_OK, "removed: %#lx\n", Test.Device->GetDeviceRemovedReason());
    }
    IUnknown *const Objects[] = { Test.NoDepth, Test.Raw, Test.Float, Test.Counter, Test.TargetView, Test.BufferView, Test.SamplesView, Test.MipsView, Test.DepthView, Test.MipsResource, Test.Target, Test.Depth,
                                  Test.Samples, Test.Resolved, Test.Mips, Test.TextureReadback, Test.DepthReadback, Test.Output, Test.Sevens, Test.Dynamic, Test.Counted, Test.Arguments, Test.Indices,
                                  Test.Readback, Test.Vertex, Test.Pixel, Test.Compute, Test.Context1[0], Test.Context1[1], Test.Deferred, Test.Immediate, Test.Device };

    for (UINT Index = 0; Index < ARRAYSIZE(Objects); Index++)
        if (Objects[Index])
            Objects[Index]->Release();
}
