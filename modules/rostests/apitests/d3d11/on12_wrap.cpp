/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test wrapped Direct3D 12 resources: rules, descriptions and contents seen from both runtimes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIDL_EXPLICIT_AGGREGATE_RETURNS
#include <apitest.h>
#include <initguid.h>
#include <d3d11_4.h>
#include <d3d12.h>
#include <d3d11on12.h>

#define check_hr(Result, Wanted, Text) do { HRESULT HrGot = (Result); \
    ok(HrGot == (HRESULT)(Wanted), "%s returned %#lx, expected %#lx\n", Text, HrGot, (HRESULT)(Wanted)); } while (0)
#define DROP(Object) do { if (Object) { (Object)->Release(); (Object) = NULL; } } while (0)

static const UINT Width = 64, Height = 32, Bytes = 4096;

struct Setup
{
    ID3D12Device *Device12;
    ID3D12CommandQueue *Queue;
    ID3D12CommandAllocator *Allocator;
    ID3D12GraphicsCommandList *List;
    ID3D12DescriptorHeap *Targets;
    ID3D12Fence *Fence;
    ID3D12Resource *Readback;
    HANDLE Event;
    UINT64 Value;
    ID3D11Device *Device11;
    ID3D11DeviceContext *Context;
    ID3D11On12Device *On12;
};

static ID3D12Resource *MakeResource(Setup &S, D3D12_HEAP_TYPE Type, D3D12_HEAP_FLAGS HeapFlags, BOOL Texture, D3D12_RESOURCE_FLAGS Flags, D3D12_RESOURCE_STATES State)
{
    D3D12_HEAP_PROPERTIES Heap = {};
    D3D12_RESOURCE_DESC Desc = {};
    ID3D12Resource *Resource = NULL;

    Heap.Type = Type;
    Desc.Dimension = Texture ? D3D12_RESOURCE_DIMENSION_TEXTURE2D : D3D12_RESOURCE_DIMENSION_BUFFER;
    Desc.Width = Texture ? Width : Type == D3D12_HEAP_TYPE_READBACK ? 65536 : Bytes;
    Desc.Height = Texture ? Height : 1;
    Desc.DepthOrArraySize = 1;
    Desc.MipLevels = 1;
    Desc.Format = Texture ? DXGI_FORMAT_R8G8B8A8_UNORM : DXGI_FORMAT_UNKNOWN;
    Desc.SampleDesc.Count = 1;
    Desc.Layout = Texture ? D3D12_TEXTURE_LAYOUT_UNKNOWN : D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    Desc.Flags = Flags;
    check_hr(S.Device12->CreateCommittedResource(&Heap, HeapFlags, &Desc, State, NULL, IID_PPV_ARGS(&Resource)), S_OK, "CreateCommittedResource");
    return Resource;
}

static void Transition(Setup &S, ID3D12Resource *Resource, D3D12_RESOURCE_STATES Before, D3D12_RESOURCE_STATES After)
{
    D3D12_RESOURCE_BARRIER Barrier = {};

    Barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    Barrier.Transition.pResource = Resource;
    Barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    Barrier.Transition.StateBefore = Before;
    Barrier.Transition.StateAfter = After;
    S.List->ResourceBarrier(1, &Barrier);
}

static void Execute(Setup &S)
{
    ID3D12CommandList *Lists[1] = { S.List };

    check_hr(S.List->Close(), S_OK, "Close");
    S.Queue->ExecuteCommandLists(1, Lists);
    check_hr(S.Queue->Signal(S.Fence, ++S.Value), S_OK, "Signal");
    if (S.Fence->GetCompletedValue() < S.Value)
    {
        S.Fence->SetEventOnCompletion(S.Value, S.Event);
        WaitForSingleObject(S.Event, INFINITE);
    }
    S.Allocator->Reset();
    S.List->Reset(S.Allocator, NULL);
}

static void Clear12(Setup &S, ID3D12Resource *Texture, const FLOAT *Color)
{
    D3D12_CPU_DESCRIPTOR_HANDLE Target = S.Targets->GetCPUDescriptorHandleForHeapStart();

    S.Device12->CreateRenderTargetView(Texture, NULL, Target);
    S.List->ClearRenderTargetView(Target, Color, 0, NULL);
}

static void CheckTexture12(Setup &S, ID3D12Resource *Texture, D3D12_RESOURCE_STATES State, UINT Wanted, const char *Text)
{
    D3D12_TEXTURE_COPY_LOCATION From = {}, To = {};
    UINT *Pixels = NULL, X, Y, Bad = 0, First = Wanted;

    Transition(S, Texture, State, D3D12_RESOURCE_STATE_COPY_SOURCE);
    From.pResource = Texture;
    From.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    To.pResource = S.Readback;
    To.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    To.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    To.PlacedFootprint.Footprint.Width = Width;
    To.PlacedFootprint.Footprint.Height = Height;
    To.PlacedFootprint.Footprint.Depth = 1;
    To.PlacedFootprint.Footprint.RowPitch = 256;
    S.List->CopyTextureRegion(&To, 0, 0, 0, &From, NULL);
    Transition(S, Texture, D3D12_RESOURCE_STATE_COPY_SOURCE, State);
    Execute(S);
    check_hr(S.Readback->Map(0, NULL, (void **)&Pixels), S_OK, "Map");
    if (!Pixels)
        return;
    for (Y = 0; Y < Height; Y++)
        for (X = 0; X < Width; X++)
            if (Pixels[Y * 64 + X] != Wanted && !Bad++)
                First = Pixels[Y * 64 + X];
    ok(!Bad, "%s: %u wrong pixels, first %#x, expected %#x\n", Text, Bad, First, Wanted);
    S.Readback->Unmap(0, NULL);
}

static void CheckTexture11(Setup &S, ID3D11Texture2D *Texture, UINT Wanted, const char *Text)
{
    D3D11_TEXTURE2D_DESC Desc = { Width, Height, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0 };
    D3D11_MAPPED_SUBRESOURCE Mapped = {};
    ID3D11Texture2D *Staging = NULL;
    UINT X, Y, Bad = 0, First = Wanted;

    check_hr(S.Device11->CreateTexture2D(&Desc, NULL, &Staging), S_OK, "the staging texture");
    if (!Staging)
        return;
    S.Context->CopyResource(Staging, Texture);
    check_hr(S.Context->Map(Staging, 0, D3D11_MAP_READ, 0, &Mapped), S_OK, "Map");
    for (Y = 0; Mapped.pData && Y < Height; Y++)
        for (X = 0; X < Width; X++)
        {
            UINT Pixel = ((UINT *)((BYTE *)Mapped.pData + Y * Mapped.RowPitch))[X];

            if (Pixel != Wanted && !Bad++)
                First = Pixel;
        }
    ok(Mapped.pData && !Bad, "%s: %u wrong pixels, first %#x, expected %#x\n", Text, Bad, First, Wanted);
    S.Context->Unmap(Staging, 0);
    Staging->Release();
}

static void TestRules(Setup &S)
{
    static const struct { D3D12_RESOURCE_FLAGS Flags; UINT Bind; HRESULT Result; } Cases[] =
    {
        { D3D12_RESOURCE_FLAG_NONE, 0, S_OK },
        { D3D12_RESOURCE_FLAG_NONE, D3D11_BIND_SHADER_RESOURCE, S_OK },
        { D3D12_RESOURCE_FLAG_NONE, D3D11_BIND_RENDER_TARGET, E_INVALIDARG },
        { D3D12_RESOURCE_FLAG_NONE, D3D11_BIND_UNORDERED_ACCESS, E_INVALIDARG },
        { D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, S_OK },
        { D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, D3D11_BIND_UNORDERED_ACCESS, E_INVALIDARG },
        { D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D11_BIND_UNORDERED_ACCESS, S_OK },
    };
    ID3D12Resource *Resource;
    ID3D11Texture2D *Texture;
    ID3D11Buffer *Buffer = NULL;
    D3D11_RESOURCE_FLAGS Flags = {};
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        D3D11_TEXTURE2D_DESC Desc = {};

        Resource = MakeResource(S, D3D12_HEAP_TYPE_DEFAULT, D3D12_HEAP_FLAG_NONE, TRUE, Cases[Index].Flags, D3D12_RESOURCE_STATE_COMMON);
        if (!Resource)
            continue;
        Texture = NULL;
        Flags.BindFlags = Cases[Index].Bind;
        HRESULT hr = S.On12->CreateWrappedResource(Resource, &Flags, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COMMON, IID_PPV_ARGS(&Texture));
        ok(hr == Cases[Index].Result, "case %u: CreateWrappedResource returned %#lx, expected %#lx\n", Index, hr, Cases[Index].Result);
        if (Texture)
        {
            Texture->GetDesc(&Desc);
            ok(Desc.Width == Width && Desc.Height == Height && Desc.MipLevels == 1 && Desc.ArraySize == 1 &&
               Desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM && Desc.Usage == D3D11_USAGE_DEFAULT, "case %u: wrong description\n", Index);
            ok(Desc.BindFlags == Cases[Index].Bind, "case %u: bind flags %#x\n", Index, Desc.BindFlags);
            ok(Desc.MiscFlags == 0 && Desc.CPUAccessFlags == 0, "case %u: misc flags %#x, access %#x\n", Index, Desc.MiscFlags, Desc.CPUAccessFlags);
            Texture->Release();
        }
        Resource->Release();
    }
    Resource = MakeResource(S, D3D12_HEAP_TYPE_DEFAULT, D3D12_HEAP_FLAG_NONE, TRUE, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COMMON);
    Flags.BindFlags = 0;
    if (Resource)
    {
        check_hr(S.On12->CreateWrappedResource(Resource, &Flags, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COMMON, IID_PPV_ARGS(&Buffer)),
                 E_NOINTERFACE, "a texture wrapped as a buffer");
        ok(Buffer == NULL, "a buffer was returned\n");
        Resource->Release();
    }
    S.Context->Flush();
}

static void TestTexture(Setup &S, D3D12_HEAP_FLAGS HeapFlags)
{
    static const FLOAT Red[4] = { 1, 0, 0, 1 }, Green[4] = { 0, 1, 0, 1 }, Blue[4] = { 0, 0, 1, 1 };
    const D3D12_RESOURCE_STATES Target = D3D12_RESOURCE_STATE_RENDER_TARGET, Common = D3D12_RESOURCE_STATE_COMMON;
    D3D11_RESOURCE_FLAGS Flags = { D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, 0, 0, 0 };
    ID3D12Resource *Resource = MakeResource(S, D3D12_HEAP_TYPE_DEFAULT, HeapFlags, TRUE, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, Target);
    ID3D11Texture2D *Texture = NULL;
    ID3D11RenderTargetView *View = NULL;
    ID3D11Resource *Resources[1];
    UINT Pass;

    if (!Resource)
        return;
    Clear12(S, Resource, Red);
    Execute(S);
    check_hr(S.On12->CreateWrappedResource(Resource, &Flags, Target, Common, IID_PPV_ARGS(&Texture)), S_OK, "CreateWrappedResource");
    if (Texture)
    {
        CheckTexture11(S, Texture, 0xff0000ff, "the first contents seen by Direct3D 11");
        check_hr(S.Device11->CreateRenderTargetView(Texture, NULL, &View), S_OK, "CreateRenderTargetView");
        Resources[0] = Texture;
        for (Pass = 0; View && Pass < 3; Pass++)
        {
            S.Context->ClearRenderTargetView(View, Pass & 1 ? Red : Blue);
            S.On12->ReleaseWrappedResources(Resources, 1);
            S.Context->Flush();
            CheckTexture12(S, Resource, Common, Pass & 1 ? 0xff0000ff : 0xffff0000, "the contents released to Direct3D 12");
            Transition(S, Resource, Common, Target);
            Clear12(S, Resource, Green);
            Execute(S);
            S.On12->AcquireWrappedResources(Resources, 1);
            CheckTexture11(S, Texture, 0xff00ff00, "the contents acquired from Direct3D 12");
        }
        S.On12->ReleaseWrappedResources(Resources, 1);
        DROP(View);
        Texture->Release();
        S.Context->Flush();
        CheckTexture12(S, Resource, Common, 0xff00ff00, "the contents after the wrapper");
    }
    Resource->Release();
}

static void TestUnwrap(Setup &S)
{
    static const FLOAT Green[4] = { 0, 1, 0, 1 }, Blue[4] = { 0, 0, 1, 1 };
    const D3D12_RESOURCE_STATES Target = D3D12_RESOURCE_STATE_RENDER_TARGET, Common = D3D12_RESOURCE_STATE_COMMON;
    D3D11_RESOURCE_FLAGS Flags = { D3D11_BIND_RENDER_TARGET, 0, 0, 0 };
    ID3D12Resource *Resource = MakeResource(S, D3D12_HEAP_TYPE_DEFAULT, D3D12_HEAP_FLAG_NONE, TRUE, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, Target), *Back = NULL;
    ID3D11On12Device2 *On12 = NULL;
    ID3D11Texture2D *Texture = NULL;
    ID3D11RenderTargetView *View = NULL;
    ID3D12CommandQueue *Own = S.Queue, *Other = NULL;
    D3D12_COMMAND_QUEUE_DESC QueueDesc = {};

    /* The unwrapped resource is used on a queue of the application, not on the one Direct3D 11 submits to */
    check_hr(S.Device12->CreateCommandQueue(&QueueDesc, IID_PPV_ARGS(&Other)), S_OK, "CreateCommandQueue");
    check_hr(S.On12->QueryInterface(IID_PPV_ARGS(&On12)), S_OK, "ID3D11On12Device2");
    if (On12 && Resource && Other)
        check_hr(On12->CreateWrappedResource(Resource, &Flags, Target, Common, IID_PPV_ARGS(&Texture)), S_OK, "CreateWrappedResource");
    if (Texture)
    {
        check_hr(S.Device11->CreateRenderTargetView(Texture, NULL, &View), S_OK, "CreateRenderTargetView");
        S.Context->ClearRenderTargetView(View, Blue);
        S.Context->Flush();
        check_hr(On12->UnwrapUnderlyingResource(Texture, Other, IID_PPV_ARGS(&Back)), S_OK, "UnwrapUnderlyingResource");
        ok(Back == Resource, "unwrapped %p, expected %p\n", Back, Resource);
        /* The wait queued by the unwrap is satisfied by the next submission of Direct3D 11 */
        S.Context->Flush();
        if (Back)
        {
            S.Queue = Other;
            CheckTexture12(S, Back, Common, 0xffff0000, "the unwrapped contents");
            Transition(S, Back, Common, Target);
            Clear12(S, Back, Green);
            Transition(S, Back, Target, Common);
            Execute(S);
            S.Queue = Own;
            check_hr(On12->ReturnUnderlyingResource(Texture, 1, &S.Value, &S.Fence), S_OK, "ReturnUnderlyingResource");
            CheckTexture11(S, Texture, 0xff00ff00, "the returned contents");
            Back->Release();
        }
        DROP(View);
        Texture->Release();
        S.Context->Flush();
    }
    DROP(On12);
    DROP(Other);
    DROP(Resource);
}

static void TestBuffer(Setup &S)
{
    ID3D12Resource *Resource = MakeResource(S, D3D12_HEAP_TYPE_DEFAULT, D3D12_HEAP_FLAG_NONE, FALSE, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COMMON);
    ID3D11Resource *Resources[1];
    ID3D11On12Device2 *On12 = NULL;
    ID3D12Resource *Back = NULL;
    ID3D11Buffer *Buffer = NULL;
    D3D11_RESOURCE_FLAGS Flags = {};
    D3D11_BUFFER_DESC Desc = {};
    BYTE Data[4096], *Mapped = NULL;
    UINT Index;

    if (!Resource)
        return;
    for (Index = 0; Index < sizeof(Data); Index++)
        Data[Index] = (BYTE)(Index * 7 + Index / 256);
    check_hr(S.On12->CreateWrappedResource(Resource, &Flags, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON, IID_PPV_ARGS(&Buffer)),
             S_OK, "a wrapped buffer");
    if (Buffer)
    {
        Buffer->GetDesc(&Desc);
        ok(Desc.ByteWidth == Bytes && Desc.Usage == D3D11_USAGE_DEFAULT && !Desc.BindFlags && !Desc.MiscFlags && !Desc.CPUAccessFlags,
           "buffer description %u %u %#x %#x %#x\n", Desc.ByteWidth, Desc.Usage, Desc.BindFlags, Desc.MiscFlags, Desc.CPUAccessFlags);
        S.Context->UpdateSubresource(Buffer, 0, NULL, Data, 0, 0);
        Resources[0] = Buffer;
        S.On12->ReleaseWrappedResources(Resources, 1);
        S.Context->Flush();
        if (SUCCEEDED(S.On12->QueryInterface(IID_PPV_ARGS(&On12))))
        {
            check_hr(On12->UnwrapUnderlyingResource(Buffer, S.Queue, IID_PPV_ARGS(&Back)), E_INVALIDARG, "an unwrapped buffer");
            ok(Back == NULL, "a resource was returned\n");
            On12->Release();
        }
        S.List->CopyBufferRegion(S.Readback, 0, Resource, 0, Bytes);
        Execute(S);
        check_hr(S.Readback->Map(0, NULL, (void **)&Mapped), S_OK, "Map");
        ok(Mapped && !memcmp(Mapped, Data, sizeof(Data)), "the buffer released to Direct3D 12 has other bytes\n");
        if (Mapped)
            S.Readback->Unmap(0, NULL);
        Buffer->Release();
        S.Context->Flush();
    }
    Resource->Release();
}

START_TEST(on12_wrap)
{
    PFN_D3D12_CREATE_DEVICE Create12 = (PFN_D3D12_CREATE_DEVICE)(void *)GetProcAddress(LoadLibraryW(L"d3d12.dll"), "D3D12CreateDevice");
    PFN_D3D11ON12_CREATE_DEVICE CreateOn12 = (PFN_D3D11ON12_CREATE_DEVICE)(void *)GetProcAddress(LoadLibraryW(L"d3d11.dll"), "D3D11On12CreateDevice");
    D3D12_DESCRIPTOR_HEAP_DESC HeapDesc = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1 };
    D3D12_COMMAND_QUEUE_DESC QueueDesc = {};
    Setup S = {};

    ok(Create12 && CreateOn12, "a creation entry is missing\n");
    if (!Create12 || !CreateOn12)
        return;
    check_hr(Create12(NULL, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&S.Device12)), S_OK, "D3D12CreateDevice");
    if (!S.Device12)
        return;
    check_hr(S.Device12->CreateCommandQueue(&QueueDesc, IID_PPV_ARGS(&S.Queue)), S_OK, "CreateCommandQueue");
    check_hr(S.Device12->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&S.Allocator)), S_OK, "CreateCommandAllocator");
    check_hr(S.Device12->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, S.Allocator, NULL, IID_PPV_ARGS(&S.List)), S_OK, "CreateCommandList");
    check_hr(S.Device12->CreateDescriptorHeap(&HeapDesc, IID_PPV_ARGS(&S.Targets)), S_OK, "CreateDescriptorHeap");
    check_hr(S.Device12->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&S.Fence)), S_OK, "CreateFence");
    S.Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    S.Readback = MakeResource(S, D3D12_HEAP_TYPE_READBACK, D3D12_HEAP_FLAG_NONE, FALSE, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
    check_hr(CreateOn12(S.Device12, 0, NULL, 0, (IUnknown **)&S.Queue, 1, 0, &S.Device11, &S.Context, NULL), S_OK, "D3D11On12CreateDevice");
    if (S.Device11 && SUCCEEDED(S.Device11->QueryInterface(IID_PPV_ARGS(&S.On12))) && S.List && S.Readback && S.Targets && S.Fence)
    {
        TestRules(S);
        TestTexture(S, D3D12_HEAP_FLAG_NONE);
        TestTexture(S, D3D12_HEAP_FLAG_SHARED);
        TestBuffer(S);
        TestUnwrap(S);
    }
    DROP(S.On12);
    if (S.Context)
        S.Context->Flush();
    DROP(S.Context);
    DROP(S.Device11);
    DROP(S.Readback);
    DROP(S.Fence);
    DROP(S.Targets);
    DROP(S.List);
    DROP(S.Allocator);
    DROP(S.Queue);
    DROP(S.Device12);
    CloseHandle(S.Event);
}
