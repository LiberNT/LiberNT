/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which resources Direct3D 11 maps, how and where
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <d3d11_1.h>

struct MAP_RESOURCE
{
    const char *Name;
    UINT Dimension;
    D3D11_USAGE Usage;
    UINT Bind, Access, Misc, Subresources;
};

static const MAP_RESOURCE Resources[] = {
    { "default buffer", 0, D3D11_USAGE_DEFAULT, D3D11_BIND_VERTEX_BUFFER, 0, 0, 1 },
    { "immutable buffer", 0, D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER, 0, 0, 1 },
    { "dynamic vertex buffer", 0, D3D11_USAGE_DYNAMIC, D3D11_BIND_VERTEX_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 1 },
    { "dynamic constant buffer", 0, D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 1 },
    { "dynamic shader buffer", 0, D3D11_USAGE_DYNAMIC, D3D11_BIND_SHADER_RESOURCE, D3D11_CPU_ACCESS_WRITE, 0, 1 },
    { "dynamic shader and index buffer", 0, D3D11_USAGE_DYNAMIC, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_INDEX_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 1 },
    { "dynamic structured buffer", 0, D3D11_USAGE_DYNAMIC, D3D11_BIND_SHADER_RESOURCE, D3D11_CPU_ACCESS_WRITE, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 1 },
    { "readable staging buffer", 0, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 1 },
    { "writable staging buffer", 0, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_WRITE, 0, 1 },
    { "staging buffer", 0, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ | D3D11_CPU_ACCESS_WRITE, 0, 1 },
    { "default texture", 2, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0, 6 },
    { "dynamic texture", 2, D3D11_USAGE_DYNAMIC, D3D11_BIND_SHADER_RESOURCE, D3D11_CPU_ACCESS_WRITE, 0, 1 },
    { "readable staging texture", 2, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 6 },
    { "writable staging texture", 2, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_WRITE, 0, 6 },
    { "staging texture", 2, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ | D3D11_CPU_ACCESS_WRITE, 0, 6 },
    { "dynamic line", 1, D3D11_USAGE_DYNAMIC, D3D11_BIND_SHADER_RESOURCE, D3D11_CPU_ACCESS_WRITE, 0, 1 },
    { "staging line", 1, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ | D3D11_CPU_ACCESS_WRITE, 0, 6 },
    { "dynamic volume", 3, D3D11_USAGE_DYNAMIC, D3D11_BIND_SHADER_RESOURCE, D3D11_CPU_ACCESS_WRITE, 0, 1 },
    { "staging volume", 3, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ | D3D11_CPU_ACCESS_WRITE, 0, 3 },
};

static D3D11_FEATURE_DATA_D3D11_OPTIONS Options;

static ID3D11Resource *Create(ID3D11Device *Device, const MAP_RESOURCE *Resource)
{
    static const BYTE Zero[4096] = {};
    const D3D11_SUBRESOURCE_DATA Data = { Zero };
    ID3D11Resource *Result = NULL;
    HRESULT hr;

    if (Resource->Dimension == 0)
    {
        const D3D11_BUFFER_DESC Desc = { 256, Resource->Usage, Resource->Bind, Resource->Access, Resource->Misc, Resource->Misc ? 16u : 0u };

        hr = Device->CreateBuffer(&Desc, Resource->Usage == D3D11_USAGE_IMMUTABLE ? &Data : NULL, (ID3D11Buffer **)&Result);
    }
    else if (Resource->Dimension == 1)
    {
        const D3D11_TEXTURE1D_DESC Desc = { 16, Resource->Subresources == 1 ? 1u : 3u, Resource->Subresources == 1 ? 1u : 2u, DXGI_FORMAT_R8G8B8A8_UNORM, Resource->Usage, Resource->Bind, Resource->Access };

        hr = Device->CreateTexture1D(&Desc, NULL, (ID3D11Texture1D **)&Result);
    }
    else if (Resource->Dimension == 2)
    {
        const D3D11_TEXTURE2D_DESC Desc = { 16, 16, Resource->Subresources == 1 ? 1u : 3u, Resource->Subresources == 1 ? 1u : 2u, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, Resource->Usage, Resource->Bind,
                                            Resource->Access };

        hr = Device->CreateTexture2D(&Desc, NULL, (ID3D11Texture2D **)&Result);
    }
    else
    {
        const D3D11_TEXTURE3D_DESC Desc = { 16, 16, 4, Resource->Subresources == 1 ? 1u : 3u, DXGI_FORMAT_R8G8B8A8_UNORM, Resource->Usage, Resource->Bind, Resource->Access };

        hr = Device->CreateTexture3D(&Desc, NULL, (ID3D11Texture3D **)&Result);
    }
    ok(hr == S_OK, "%s: %#lx\n", Resource->Name, hr);
    return Result;
}

static BOOL Sharable(const MAP_RESOURCE *Resource)
{
    if (Resource->Dimension || Resource->Usage != D3D11_USAGE_DYNAMIC)
        return FALSE;
    if (Resource->Bind & D3D11_BIND_CONSTANT_BUFFER)
        return Options.MapNoOverwriteOnDynamicConstantBuffer;
    if (Resource->Bind & D3D11_BIND_SHADER_RESOURCE)
        return Options.MapNoOverwriteOnDynamicBufferSRV;
    return TRUE;
}

static HRESULT Wanted(BOOL Deferred, const MAP_RESOURCE *Resource, UINT Subresource, UINT Type, UINT Flags)
{
    const BOOL Dynamic = Resource->Usage == D3D11_USAGE_DYNAMIC;
    BOOL Valid = FALSE;

    if (!Flags || Flags == D3D11_MAP_FLAG_DO_NOT_WAIT)
    {
        switch (Type)
        {
            case D3D11_MAP_READ:
                Valid = !Deferred && (Resource->Access & D3D11_CPU_ACCESS_READ);
                break;
            case D3D11_MAP_WRITE:
                Valid = !Deferred && !Dynamic && (Resource->Access & D3D11_CPU_ACCESS_WRITE);
                break;
            case D3D11_MAP_READ_WRITE:
                Valid = !Deferred && Resource->Access == (D3D11_CPU_ACCESS_READ | D3D11_CPU_ACCESS_WRITE);
                break;
            case D3D11_MAP_WRITE_DISCARD:
                Valid = !Flags && Dynamic;
                break;
            case D3D11_MAP_WRITE_NO_OVERWRITE:
                Valid = !Flags && Sharable(Resource);
                break;
        }
    }
    if (Valid && Subresource < Resource->Subresources)
        return S_OK;
    /* A deferred context first asks for an earlier discard of the same resource. */
    return Deferred && Dynamic && Type == D3D11_MAP_WRITE_NO_OVERWRITE ? D3D11_ERROR_DEFERRED_CONTEXT_MAP_WITHOUT_INITIAL_DISCARD : E_INVALIDARG;
}

static void TestCalls(ID3D11DeviceContext *Context, BOOL Deferred, ID3D11Resource *Target, const MAP_RESOURCE *Resource)
{
    static const UINT Flags[] = { 0, D3D11_MAP_FLAG_DO_NOT_WAIT, 1, 0x200000, 0x80000000 };

    for (UINT Subresource = 0; Subresource <= Resource->Subresources; Subresource++)
    {
        for (UINT Type = 0; Type < 8; Type++)
        {
            for (UINT Flag = 0; Flag < ARRAYSIZE(Flags); Flag++)
            {
                D3D11_MAPPED_SUBRESOURCE Map = { (void *)(ULONG_PTR)0xdeadbeef, 0xcccc, 0xdddd };
                const HRESULT hr = Context->Map(Target, Subresource, (D3D11_MAP)Type, Flags[Flag], &Map);

                ok(hr == Wanted(Deferred, Resource, Subresource, Type, Flags[Flag]), "%s context, %s, subresource %u, type %u, flags %#x: %#lx, expected %#lx\n", Deferred ? "deferred" : "immediate",
                   Resource->Name, Subresource, Type, Flags[Flag], hr, Wanted(Deferred, Resource, Subresource, Type, Flags[Flag]));
                ok(FAILED(hr) ? !Map.pData : Map.pData && Map.pData != (void *)(ULONG_PTR)0xdeadbeef, "%s context, %s, subresource %u, type %u, flags %#x: data %p\n",
                   Deferred ? "deferred" : "immediate", Resource->Name, Subresource, Type, Flags[Flag], Map.pData);
                if (SUCCEEDED(hr))
                    Context->Unmap(Target, Subresource);
            }
        }
    }
}

static void Expect(ID3D11DeviceContext *Context, ID3D11Resource *Resource, UINT Subresource, D3D11_MAP Type, HRESULT Expected, const char *Step)
{
    D3D11_MAPPED_SUBRESOURCE Map = {};
    const HRESULT hr = Context->Map(Resource, Subresource, Type, 0, &Map);

    ok(hr == Expected, "%s: %#lx, expected %#lx\n", Step, hr, Expected);
    ok(!Map.pData == FAILED(hr), "%s: data %p\n", Step, Map.pData);
}

/* A second map leaves what the first one wrote, and one unmap ends both. */
static void TestTwice(ID3D11Device *Device, ID3D11DeviceContext *Immediate, ID3D11DeviceContext *Deferred)
{
    for (UINT Case = 0; Case < 4; Case++)
    {
        const D3D11_MAP First = Case < 2 ? D3D11_MAP_WRITE : D3D11_MAP_WRITE_DISCARD, Second = Case < 2 ? D3D11_MAP_READ_WRITE : D3D11_MAP_WRITE_NO_OVERWRITE;
        ID3D11Resource *Resource = Create(Device, &Resources[Case == 0 ? 9 : Case == 1 ? 14 : 2]), *Copy = Create(Device, &Resources[Case == 1 ? 14 : 9]);
        ID3D11DeviceContext *Context = Case == 3 ? Deferred : Immediate;
        D3D11_MAPPED_SUBRESOURCE Map = {};
        ID3D11CommandList *List = NULL;
        HRESULT hr;

        if (Resource && Copy)
        {
            hr = Context->Map(Resource, 0, First, 0, &Map);
            ok(hr == S_OK, "case %u: first map %#lx\n", Case, hr);
            if (SUCCEEDED(hr))
                *(UINT *)Map.pData = 0x11223344;
            Map = {};
            hr = Context->Map(Resource, 0, Second, 0, &Map);
            ok(hr == S_OK, "case %u: second map %#lx\n", Case, hr);
            if (SUCCEEDED(hr))
                ((UINT *)Map.pData)[1] = 0x55667788;
            Context->Unmap(Resource, 0);
            if (Case == 3)
            {
                hr = Context->FinishCommandList(FALSE, &List);
                ok(hr == S_OK, "case %u: finish %#lx\n", Case, hr);
                if (List)
                {
                    Immediate->ExecuteCommandList(List, FALSE);
                    List->Release();
                }
            }
            Immediate->CopyResource(Copy, Resource);
            hr = Immediate->Map(Copy, 0, D3D11_MAP_READ, 0, &Map);
            ok(hr == S_OK, "case %u: map %#lx\n", Case, hr);
            if (SUCCEEDED(hr))
            {
                const UINT *Value = (const UINT *)Map.pData;

                ok(Value[0] == 0x11223344 && Value[1] == 0x55667788, "case %u: %#x %#x\n", Case, Value[0], Value[1]);
                Immediate->Unmap(Copy, 0);
            }
        }
        if (Resource)
            Resource->Release();
        if (Copy)
            Copy->Release();
    }
}

static void TestSequences(ID3D11Device *Device, ID3D11DeviceContext *Immediate, ID3D11DeviceContext *Deferred)
{
    ID3D11Resource *Dynamic = Create(Device, &Resources[2]), *Staging = Create(Device, &Resources[14]);
    ID3D11CommandList *List = NULL;
    HRESULT hr;

    if (Dynamic && Staging)
    {
        Expect(Immediate, Staging, 0, D3D11_MAP_READ, S_OK, "first subresource");
        Expect(Immediate, Staging, 1, D3D11_MAP_WRITE, S_OK, "second subresource");
        Expect(Immediate, Staging, 0, D3D11_MAP_READ, S_OK, "first subresource again");
        Expect(Immediate, Staging, 1, D3D11_MAP_READ_WRITE, S_OK, "second subresource again");
        Immediate->Unmap(Staging, 0);
        Expect(Immediate, Staging, 0, D3D11_MAP_READ_WRITE, S_OK, "first subresource after unmapping");
        Immediate->Unmap(Staging, 0);
        Immediate->Unmap(Staging, 1);
        Immediate->Unmap(Staging, 1);
        Expect(Immediate, Staging, 1, D3D11_MAP_READ, S_OK, "second subresource after unmapping twice");
        Immediate->Unmap(Staging, 1);

        Expect(Immediate, Dynamic, 0, D3D11_MAP_WRITE_DISCARD, S_OK, "discard");
        Expect(Immediate, Dynamic, 0, D3D11_MAP_WRITE_DISCARD, S_OK, "discard while mapped");
        Expect(Immediate, Dynamic, 0, D3D11_MAP_WRITE_NO_OVERWRITE, S_OK, "no overwrite while mapped");
        Immediate->Unmap(Dynamic, 0);

        Expect(Deferred, Dynamic, 0, D3D11_MAP_WRITE_NO_OVERWRITE, D3D11_ERROR_DEFERRED_CONTEXT_MAP_WITHOUT_INITIAL_DISCARD, "deferred without discard");
        Expect(Deferred, Dynamic, 0, D3D11_MAP_WRITE_DISCARD, S_OK, "deferred discard");
        Expect(Deferred, Dynamic, 0, D3D11_MAP_WRITE_DISCARD, S_OK, "deferred discard while mapped");
        Deferred->Unmap(Dynamic, 0);
        Expect(Deferred, Dynamic, 0, D3D11_MAP_WRITE_NO_OVERWRITE, S_OK, "deferred after discard");
        Deferred->Unmap(Dynamic, 0);
        Deferred->ClearState();
        Expect(Deferred, Dynamic, 0, D3D11_MAP_WRITE_NO_OVERWRITE, S_OK, "deferred after clearing the state");
        Deferred->Unmap(Dynamic, 0);
        hr = Deferred->FinishCommandList(TRUE, &List);
        ok(hr == S_OK, "finish: %#lx\n", hr);
        if (List)
        {
            Immediate->ExecuteCommandList(List, TRUE);
            List->Release();
            List = NULL;
        }
        Expect(Deferred, Dynamic, 0, D3D11_MAP_WRITE_NO_OVERWRITE, D3D11_ERROR_DEFERRED_CONTEXT_MAP_WITHOUT_INITIAL_DISCARD, "deferred in the next list");
        hr = Deferred->FinishCommandList(FALSE, &List);
        ok(hr == S_OK, "finish: %#lx\n", hr);
        if (List)
            List->Release();
        for (UINT Type = D3D11_MAP_READ; Type <= D3D11_MAP_WRITE_NO_OVERWRITE; Type++)
        {
            hr = Immediate->Map(Type > D3D11_MAP_READ_WRITE ? Dynamic : Staging, 0, (D3D11_MAP)Type, 0, NULL);
            ok(hr == E_INVALIDARG, "type %u without output: %#lx\n", Type, hr);
        }
    }
    if (Dynamic)
        Dynamic->Release();
    if (Staging)
        Staging->Release();
}

START_TEST(map_rules)
{
    ID3D11DeviceContext *Immediate = NULL, *Deferred = NULL;
    ID3D11Device *Device = NULL;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, &Immediate);
    if (FAILED(hr))
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, &Immediate);
    if (FAILED(hr))
    {
        skip("no Direct3D 11 device, %#lx\n", hr);
        return;
    }
    hr = Device->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS, &Options, sizeof(Options));
    ok(hr == S_OK, "options: %#lx\n", hr);
    hr = Device->CreateDeferredContext(0, &Deferred);
    ok(hr == S_OK, "deferred context: %#lx\n", hr);
    if (Deferred)
    {
        TestSequences(Device, Immediate, Deferred);
        TestTwice(Device, Immediate, Deferred);
    }
    for (UINT Index = 0; Deferred && Index < ARRAYSIZE(Resources); Index++)
    {
        ID3D11Resource *Resource = Create(Device, &Resources[Index]);

        if (!Resource)
            continue;
        TestCalls(Immediate, FALSE, Resource, &Resources[Index]);
        TestCalls(Deferred, TRUE, Resource, &Resources[Index]);
        Resource->Release();
    }
    ok(Device->GetDeviceRemovedReason() == S_OK, "removed: %#lx\n", Device->GetDeviceRemovedReason());
    if (Deferred)
        Deferred->Release();
    Immediate->Release();
    Device->Release();
}
