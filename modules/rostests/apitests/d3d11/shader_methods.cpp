/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the methods of writable resources and shader model 5 functions made by the system's shader compiler
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <stdio.h>

#define WORDS 16
#define VIEWS 5
#define COUNTER 3

/* Every buffer starts with 0x10, 0x11 and so on; the texture is 4 by 2 texels, the list counts 3 elements. */
static const char Declarations[] =
    "RWByteAddressBuffer raw : register(u0);\n"
    "LIST list : register(u1);\n"
    "RWBuffer<uint> typed : register(u2);\n"
    "RWTexture2D<uint> image : register(u3);\n"
    "RWStructuredBuffer<uint4> result : register(u4);\n"
    "[numthreads(1, 1, 1)] void main() { uint4 r = 0; uint o = 0, p = 0; BODY result[0] = r; }\n";

#define PLAIN "RWStructuredBuffer<uint>"
#define APPEND "AppendStructuredBuffer<uint>"
#define CONSUME "ConsumeStructuredBuffer<uint>"

/* Words are the result, raw[2], list[3] and the counter of the list after the program ran. */
static const struct
{
    const char *Body, *List;
    UINT Result[4], Raw, Element, Counter;
} Cases[] =
{
    { "r = uint4(raw.Load(4), raw.Load2(8), raw.Load(0));", PLAIN, { 0x11, 0x12, 0x13, 0x10 }, 0x12, 0x13, 3 },
    { "r.yzw = raw.Load3(12);", PLAIN, { 0, 0x13, 0x14, 0x15 }, 0x12, 0x13, 3 },
    { "r = raw.Load4(16);", PLAIN, { 0x14, 0x15, 0x16, 0x17 }, 0x12, 0x13, 3 },
    { "r = uint4(typed.Load(2), image.Load(int2(1, 1)), list.Load(3), list[1]);", PLAIN, { 0x12, 0x15, 0x13, 0x11 }, 0x12, 0x13, 3 },
    { "raw.GetDimensions(o); typed.GetDimensions(p); r.xy = uint2(o, p); list.GetDimensions(r.z, r.w);", PLAIN, { 64, 16, 16, 4 }, 0x12, 0x13, 3 },
    { "image.GetDimensions(r.x, r.y);", PLAIN, { 4, 2, 0, 0 }, 0x12, 0x13, 3 },
    { "raw.InterlockedAdd(8, 5, o); r.x = o;", PLAIN, { 0x12 }, 0x17, 0x13, 3 },
    { "raw.InterlockedAdd(8, 5);", PLAIN, { 0 }, 0x17, 0x13, 3 },
    { "raw.InterlockedAnd(8, 3, o); r.x = o;", PLAIN, { 0x12 }, 2, 0x13, 3 },
    { "raw.InterlockedOr(8, 5, o); r.x = o;", PLAIN, { 0x12 }, 0x17, 0x13, 3 },
    { "raw.InterlockedXor(8, 3, o); r.x = o;", PLAIN, { 0x12 }, 0x11, 0x13, 3 },
    { "raw.InterlockedMax(8, 100, o); r.x = o;", PLAIN, { 0x12 }, 100, 0x13, 3 },
    { "raw.InterlockedMin(8, 3, o); r.x = o;", PLAIN, { 0x12 }, 3, 0x13, 3 },
    { "raw.InterlockedMax(8, -1);", PLAIN, { 0 }, 0x12, 0x13, 3 },
    { "int v = -1; raw.InterlockedMin(8, v);", PLAIN, { 0 }, ~0u, 0x13, 3 },
    { "raw.InterlockedExchange(8, 7, o); r.x = o;", PLAIN, { 0x12 }, 7, 0x13, 3 },
    { "raw.InterlockedCompareExchange(8, 0x12, 9, o); r.x = o;", PLAIN, { 0x12 }, 9, 0x13, 3 },
    { "raw.InterlockedCompareExchange(8, 0x13, 9, o); r.x = o;", PLAIN, { 0x12 }, 0x12, 0x13, 3 },
    { "raw.InterlockedCompareStore(8, 0x12, 9);", PLAIN, { 0 }, 9, 0x13, 3 },
    { "r.x = list.IncrementCounter();", PLAIN, { 3 }, 0x12, 0x13, 4 },
    { "r.x = list.DecrementCounter();", PLAIN, { 2 }, 0x12, 0x13, 2 },
    { "list[list.IncrementCounter()] = 9;", PLAIN, { 0 }, 0x12, 9, 4 },
    { "list.Append(9);", APPEND, { 0 }, 0x12, 9, 4 },
    { "r.x = list.Consume();", CONSUME, { 0x12 }, 0x12, 0x13, 2 },
    { "r = reversebits(uint4(1, 6, 0x80000000, 0));", PLAIN, { 0x80000000, 0x60000000, 1, 0 }, 0x12, 0x13, 3 },
    { "r.xy = isnan(asfloat(raw.Load2(0) | uint2(0x7fc00000, 0x3f800000)));", PLAIN, { 1, 0 }, 0x12, 0x13, 3 },
    { "r = msad4(0x04030201, uint2(0x08060402, 0x01010101), uint4(1, 2, 3, 4));", PLAIN, { 0xb, 0x11, 0x13, 0x11 }, 0x12, 0x13, 3 },
    { "r = msad4(0x04030001, raw.Load2(0), raw.Load4(0));", PLAIN, { 0x26, 0x22, 0x25, 0x1b }, 0x12, 0x13, 3 },
};

static HMODULE SystemCompiler(void)
{
    WCHAR Path[MAX_PATH + 20];
    UINT Length = GetSystemDirectoryW(Path, MAX_PATH);

    lstrcpyW(Path + Length, L"\\d3dcompiler_47.dll");
    return LoadLibraryW(Path);
}

/* What reflection tells about the buffers of a program. */
static void TestBindings(HMODULE Module)
{
    static const char Source[] =
        "ByteAddressBuffer read : register(t0);\n"
        "StructuredBuffer<float3> items : register(t1);\n"
        "RWByteAddressBuffer raw : register(u0);\n"
        "RWStructuredBuffer<uint2> plain : register(u1);\n"
        "RWStructuredBuffer<uint2> counted : register(u2);\n"
        "AppendStructuredBuffer<uint> more : register(u3);\n"
        "ConsumeStructuredBuffer<uint> less : register(u4);\n"
        "[numthreads(1, 1, 1)] void main()\n"
        "{ uint n, m; read.GetDimensions(n); items.GetDimensions(m, n); raw.Store(0, n + read.Load(4) + items.Load(1).y);\n"
        "  plain[counted.IncrementCounter()] = m; more.Append(less.Consume()); }\n";
    static const struct
    {
        const char *Name;
        D3D_SHADER_INPUT_TYPE Type;
        D3D11_RESOURCE_RETURN_TYPE Return;
        D3D11_SRV_DIMENSION Dimension;
        UINT Samples;
    } Wanted[] =
    {
        { "read", D3D_SIT_BYTEADDRESS, D3D11_RETURN_TYPE_MIXED, D3D11_SRV_DIMENSION_BUFFER, 0 },
        { "items", D3D_SIT_STRUCTURED, D3D11_RETURN_TYPE_MIXED, D3D11_SRV_DIMENSION_BUFFER, 12 },
        { "raw", D3D_SIT_UAV_RWBYTEADDRESS, D3D11_RETURN_TYPE_MIXED, D3D11_SRV_DIMENSION_BUFFER, 0 },
        { "plain", D3D_SIT_UAV_RWSTRUCTURED, D3D11_RETURN_TYPE_MIXED, D3D11_SRV_DIMENSION_BUFFER, 8 },
        { "counted", D3D_SIT_UAV_RWSTRUCTURED_WITH_COUNTER, D3D11_RETURN_TYPE_MIXED, D3D11_SRV_DIMENSION_BUFFER, 8 },
        { "more", D3D_SIT_UAV_APPEND_STRUCTURED, D3D11_RETURN_TYPE_MIXED, D3D11_SRV_DIMENSION_BUFFER, 4 },
        { "less", D3D_SIT_UAV_CONSUME_STRUCTURED, D3D11_RETURN_TYPE_MIXED, D3D11_SRV_DIMENSION_BUFFER, 4 },
    };
    typedef HRESULT (WINAPI *REFLECT)(LPCVOID, SIZE_T, REFIID, void **);
    const REFLECT Reflect = reinterpret_cast<REFLECT>(GetProcAddress(Module, "D3DReflect"));
    const pD3DCompile CompileProc = reinterpret_cast<pD3DCompile>(GetProcAddress(Module, "D3DCompile"));
    ID3DBlob *Code = NULL, *Messages = NULL;
    ID3D11ShaderReflection *Reflection = NULL;
    HRESULT Hr;

    Hr = CompileProc(Source, sizeof(Source) - 1, NULL, NULL, NULL, "main", "cs_5_0", 0, 0, &Code, &Messages);
    ok(Hr == S_OK, "bindings: D3DCompile: %#lx %s\n", Hr, Messages ? static_cast<char *>(Messages->GetBufferPointer()) : "");
    if (Messages) Messages->Release();
    if (FAILED(Hr)) return;
    Hr = Reflect(Code->GetBufferPointer(), Code->GetBufferSize(), IID_ID3D11ShaderReflection, reinterpret_cast<void **>(&Reflection));
    ok(Hr == S_OK, "bindings: D3DReflect: %#lx\n", Hr);
    for (UINT Index = 0; Reflection && Index < ARRAYSIZE(Wanted); ++Index)
    {
        D3D11_SHADER_INPUT_BIND_DESC Desc = {};

        Hr = Reflection->GetResourceBindingDescByName(Wanted[Index].Name, &Desc);
        ok(Hr == S_OK, "%s: %#lx\n", Wanted[Index].Name, Hr);
        ok(Desc.Type == Wanted[Index].Type && Desc.ReturnType == Wanted[Index].Return && Desc.Dimension == Wanted[Index].Dimension
           && Desc.NumSamples == Wanted[Index].Samples && Desc.uFlags == D3D_SIF_USERPACKED, "%s: type %d, returns %d, dimension %d, %u, flags %#x\n",
           Wanted[Index].Name, Desc.Type, Desc.ReturnType, Desc.Dimension, Desc.NumSamples, Desc.uFlags);
    }
    if (Reflection) Reflection->Release();
    Code->Release();
}

struct Resources
{
    ID3D11Device *Device;
    ID3D11DeviceContext *Context;
    ID3D11Buffer *Buffers[4], *Staging;
    ID3D11Texture2D *Image;
    ID3D11UnorderedAccessView *Views[VIEWS];
};

static const UINT BufferOfView[VIEWS] = { 0, 1, 2, 0, 3 };

static HRESULT CreateResources(Resources *State)
{
    static const UINT Misc[4] = { D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 0,
                                  D3D11_RESOURCE_MISC_BUFFER_STRUCTURED };
    static const UINT Strides[4] = { 0, 4, 0, 16 };
    D3D11_TEXTURE2D_DESC Image = { 4, 2, 1, 1, DXGI_FORMAT_R32_UINT, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, 0 };
    HRESULT Hr = S_OK;

    for (UINT Index = 0; Index < 4 && SUCCEEDED(Hr); ++Index)
    {
        D3D11_BUFFER_DESC Desc = { WORDS * 4, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, Misc[Index], Strides[Index] };
        Hr = State->Device->CreateBuffer(&Desc, NULL, &State->Buffers[Index]);
    }
    if (SUCCEEDED(Hr))
    {
        D3D11_BUFFER_DESC Desc = { WORDS * 4, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0 };
        Hr = State->Device->CreateBuffer(&Desc, NULL, &State->Staging);
    }
    if (SUCCEEDED(Hr)) Hr = State->Device->CreateTexture2D(&Image, NULL, &State->Image);
    for (UINT Index = 0; Index < VIEWS && SUCCEEDED(Hr); ++Index)
    {
        D3D11_UNORDERED_ACCESS_VIEW_DESC Desc = {};

        Desc.Format = Index == 0 ? DXGI_FORMAT_R32_TYPELESS : Index == 2 ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_UNKNOWN;
        Desc.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
        Desc.Buffer.NumElements = Index == 4 ? WORDS / 4 : WORDS;
        Desc.Buffer.Flags = Index == 0 ? D3D11_BUFFER_UAV_FLAG_RAW : Index == 1 ? D3D11_BUFFER_UAV_FLAG_COUNTER : 0;
        Hr = Index == 3 ? State->Device->CreateUnorderedAccessView(State->Image, NULL, &State->Views[Index])
                        : State->Device->CreateUnorderedAccessView(State->Buffers[BufferOfView[Index]], &Desc, &State->Views[Index]);
    }
    return Hr;
}

static void Read(Resources *State, ID3D11Buffer *Source, UINT *Words)
{
    D3D11_MAPPED_SUBRESOURCE Mapped;

    memset(Words, 0xcc, WORDS * 4);
    if (Source) State->Context->CopyResource(State->Staging, Source);
    if (FAILED(State->Context->Map(State->Staging, 0, D3D11_MAP_READ, 0, &Mapped))) return;
    memcpy(Words, Mapped.pData, WORDS * 4);
    State->Context->Unmap(State->Staging, 0);
}

static void RunCase(Resources *State, pD3DCompile CompileProc, UINT Index)
{
    static const UINT Counters[VIEWS] = { ~0u, COUNTER, ~0u, ~0u, ~0u }, Keep[VIEWS] = { ~0u, ~0u, ~0u, ~0u, ~0u };
    const D3D_SHADER_MACRO Macros[] = { { "BODY", Cases[Index].Body }, { "LIST", Cases[Index].List }, { NULL, NULL } };
    UINT Initial[WORDS], Result[WORDS], Raw[WORDS], List[WORDS], Counter[WORDS];
    ID3D11UnorderedAccessView *const None[VIEWS] = {};
    const char *const Body = Cases[Index].Body;
    ID3DBlob *Code = NULL, *Messages = NULL;
    ID3D11ComputeShader *Shader = NULL;
    HRESULT Hr;

    Hr = CompileProc(Declarations, sizeof(Declarations) - 1, NULL, Macros, NULL, "main", "cs_5_0", 0, 0, &Code, &Messages);
    ok(Hr == S_OK, "%s: D3DCompile: %#lx %s\n", Body, Hr, Messages ? static_cast<char *>(Messages->GetBufferPointer()) : "");
    if (Messages) Messages->Release();
    if (FAILED(Hr)) return;
    Hr = State->Device->CreateComputeShader(Code->GetBufferPointer(), Code->GetBufferSize(), NULL, &Shader);
    ok(Hr == S_OK, "%s: CreateComputeShader: %#lx\n", Body, Hr);
    Code->Release();
    if (FAILED(Hr)) return;

    for (UINT Word = 0; Word < WORDS; ++Word) Initial[Word] = 0x10 + Word;
    for (UINT Buffer = 0; Buffer < 4; ++Buffer) State->Context->UpdateSubresource(State->Buffers[Buffer], 0, NULL, Initial, 0, 0);
    State->Context->UpdateSubresource(State->Image, 0, NULL, Initial, 16, 0);
    State->Context->CSSetShader(Shader, NULL, 0);
    State->Context->CSSetUnorderedAccessViews(0, VIEWS, State->Views, Counters);
    State->Context->Dispatch(1, 1, 1);
    State->Context->CSSetUnorderedAccessViews(0, VIEWS, None, Keep);
    Read(State, State->Buffers[3], Result);
    Read(State, State->Buffers[0], Raw);
    Read(State, State->Buffers[1], List);
    State->Context->CopyStructureCount(State->Staging, 0, State->Views[1]);
    Read(State, NULL, Counter);
    ok(!memcmp(Result, Cases[Index].Result, 16), "%s: %#x, %#x, %#x, %#x\n", Body, Result[0], Result[1], Result[2], Result[3]);
    ok(Raw[2] == Cases[Index].Raw && Raw[1] == 0x11 && Raw[3] == 0x13, "%s: raw %#x, %#x, %#x\n", Body, Raw[1], Raw[2], Raw[3]);
    ok(List[3] == Cases[Index].Element && List[2] == 0x12 && List[4] == 0x14, "%s: list %#x, %#x, %#x\n", Body, List[2], List[3], List[4]);
    ok(Counter[0] == Cases[Index].Counter, "%s: the list counts %u\n", Body, Counter[0]);
    Shader->Release();
}

START_TEST(shader_methods)
{
    static const D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    const HMODULE Module = SystemCompiler();
    const pD3DCompile CompileProc = Module ? reinterpret_cast<pD3DCompile>(GetProcAddress(Module, "D3DCompile")) : NULL;
    Resources State = {};
    HRESULT Hr;

    ok(CompileProc != NULL, "no system shader compiler\n");
    if (!CompileProc) return;
    TestBindings(Module);
    Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &State.Device, NULL, &State.Context);
    if (FAILED(Hr)) Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &State.Device, NULL, &State.Context);
    if (FAILED(Hr))
    {
        skip("No D3D11 device\n");
        return;
    }
    Hr = CreateResources(&State);
    ok(Hr == S_OK, "resources: %#lx\n", Hr);
    for (UINT Index = 0; SUCCEEDED(Hr) && Index < ARRAYSIZE(Cases); ++Index) RunCase(&State, CompileProc, Index);
    for (UINT Index = 0; Index < VIEWS; ++Index) if (State.Views[Index]) State.Views[Index]->Release();
    for (UINT Index = 0; Index < 4; ++Index) if (State.Buffers[Index]) State.Buffers[Index]->Release();
    if (State.Staging) State.Staging->Release();
    if (State.Image) State.Image->Release();
    State.Context->Release();
    State.Device->Release();
}
