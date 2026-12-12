/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that drawing with new shaders writes nothing past a heap allocation
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wine/test.h>
#include <stdio.h>

static const char VariantShaders[] =
    "float4 main_vs(uint id : SV_VertexID) : SV_Position\n"
    "{ return float4(id == 1 ? 3.0 : -1.0, id == 2 ? -3.0 : 1.0, 0, 1); }\n"
    "float4 main_ps() : SV_Target { return float4(0, 1, 0, 1); }\n"
    "struct GsVertex { float4 pos : SV_Position; };\n"
    "[maxvertexcount(3)] void main_gs(triangle GsVertex input[3], inout TriangleStream<GsVertex> stream)\n"
    "{ stream.Append(input[0]); stream.Append(input[1]); stream.Append(input[2]); }\n";

static ID3DBlob *
VariantCompile(const char *Entry, const char *Profile)
{
    ID3DBlob *Code = NULL, *Errors = NULL;
    HRESULT hr;

    hr = D3DCompile(VariantShaders, sizeof(VariantShaders) - 1, "variant_heap", NULL, NULL, Entry, Profile, 0, 0,
                    &Code, &Errors);
    ok(hr == S_OK, "D3DCompile(%s) returned 0x%08lx\n", Entry, hr);
    if (Errors)
        ID3D10Blob_Release(Errors);
    return SUCCEEDED(hr) ? Code : NULL;
}

/* Every heap of the process, the C runtime's included, is intact. */
static void
VariantCheckHeaps(const char *When)
{
    HANDLE Heaps[64];
    DWORD Count, Index;

    Count = GetProcessHeaps(ARRAYSIZE(Heaps), Heaps);
    ok(Count != 0 && Count <= ARRAYSIZE(Heaps), "GetProcessHeaps returned %lu\n", Count);
    for (Index = 0; Index < Count && Index < ARRAYSIZE(Heaps); ++Index)
        ok(HeapValidate(Heaps[Index], 0, NULL), "%s: heap %lu of %lu is corrupted\n", When, Index, Count);
}

static void
VariantDraw(ID3D11Device *Device, ID3D11DeviceContext *Context, BOOL Geometry)
{
    static const float Black[4] = {0, 0, 0, 1};
    D3D11_TEXTURE2D_DESC Desc = {0};
    D3D11_VIEWPORT Viewport = {0, 0, 16, 16, 0, 1};
    ID3D11Texture2D *Target = NULL;
    ID3D11RenderTargetView *View = NULL;
    ID3D11VertexShader *Vs = NULL;
    ID3D11GeometryShader *Gs = NULL;
    ID3D11PixelShader *Ps = NULL;
    ID3DBlob *VsCode, *GsCode = NULL, *PsCode;

    VsCode = VariantCompile("main_vs", "vs_4_0");
    PsCode = VariantCompile("main_ps", "ps_4_0");
    if (Geometry)
        GsCode = VariantCompile("main_gs", "gs_4_0");

    if (VsCode)
        ok(ID3D11Device_CreateVertexShader(Device, ID3D10Blob_GetBufferPointer(VsCode),
                                           ID3D10Blob_GetBufferSize(VsCode), NULL, &Vs) == S_OK,
           "CreateVertexShader failed\n");
    if (PsCode)
        ok(ID3D11Device_CreatePixelShader(Device, ID3D10Blob_GetBufferPointer(PsCode),
                                          ID3D10Blob_GetBufferSize(PsCode), NULL, &Ps) == S_OK,
           "CreatePixelShader failed\n");
    if (GsCode)
        ok(ID3D11Device_CreateGeometryShader(Device, ID3D10Blob_GetBufferPointer(GsCode),
                                             ID3D10Blob_GetBufferSize(GsCode), NULL, &Gs) == S_OK,
           "CreateGeometryShader failed\n");

    Desc.Width = Desc.Height = 16;
    Desc.MipLevels = Desc.ArraySize = Desc.SampleDesc.Count = 1;
    Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.Usage = D3D11_USAGE_DEFAULT;
    Desc.BindFlags = D3D11_BIND_RENDER_TARGET;
    ok(ID3D11Device_CreateTexture2D(Device, &Desc, NULL, &Target) == S_OK, "CreateTexture2D failed\n");
    if (Target)
        ok(ID3D11Device_CreateRenderTargetView(Device, (ID3D11Resource *)Target, NULL, &View) == S_OK,
           "CreateRenderTargetView failed\n");

    if (Vs && Ps && View && (!Geometry || Gs))
    {
        ID3D11DeviceContext_ClearRenderTargetView(Context, View, Black);
        ID3D11DeviceContext_OMSetRenderTargets(Context, 1, &View, NULL);
        ID3D11DeviceContext_RSSetViewports(Context, 1, &Viewport);
        ID3D11DeviceContext_IASetPrimitiveTopology(Context, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ID3D11DeviceContext_VSSetShader(Context, Vs, NULL, 0);
        ID3D11DeviceContext_GSSetShader(Context, Gs, NULL, 0);
        ID3D11DeviceContext_PSSetShader(Context, Ps, NULL, 0);
        ID3D11DeviceContext_Draw(Context, 3, 0);
        ID3D11DeviceContext_Flush(Context);
        ID3D11DeviceContext_ClearState(Context);
    }

    if (View) ID3D11RenderTargetView_Release(View);
    if (Target) ID3D11Texture2D_Release(Target);
    if (Gs) ID3D11GeometryShader_Release(Gs);
    if (Ps) ID3D11PixelShader_Release(Ps);
    if (Vs) ID3D11VertexShader_Release(Vs);
    if (GsCode) ID3D10Blob_Release(GsCode);
    if (PsCode) ID3D10Blob_Release(PsCode);
    if (VsCode) ID3D10Blob_Release(VsCode);
}

static void
VariantChild(void)
{
    static const D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_10_0;
    ID3D11DeviceContext *Context = NULL;
    ID3D11Device *Device = NULL;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL,
                           &Context);
    if (FAILED(hr))
    {
        skip("No WARP device, hr 0x%08lx\n", hr);
        return;
    }
    VariantDraw(Device, Context, FALSE);
    VariantCheckHeaps("after a vertex shader draw");
    VariantDraw(Device, Context, TRUE);
    VariantCheckHeaps("after a geometry shader draw");
    ID3D11DeviceContext_Release(Context);
    ID3D11Device_Release(Device);
    VariantCheckHeaps("after the device is released");
}

#define VARIANT_IFEO L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Image File Execution Options\\"

/* A full page heap ends every allocation at a page boundary, so a write past
 * one faults at once in the child instead of corrupting a neighbour. */
START_TEST(variant_heap)
{
    WCHAR Path[MAX_PATH], Key[MAX_PATH + 96], Command[MAX_PATH + 64];
    const WCHAR *Name;
    STARTUPINFOW Startup = {sizeof(Startup)};
    PROCESS_INFORMATION Process = {0};
    DWORD GlobalFlag = 0x02000000 /* FLG_HEAP_PAGE_ALLOCS */, PageHeapFlags = 3;
    char **Argv;
    HKEY Options;
    LONG Error;

    if (winetest_get_mainargs(&Argv) >= 3 && !strcmp(Argv[2], "child"))
    {
        VariantChild();
        return;
    }

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    Name = wcsrchr(Path, L'\\') ? wcsrchr(Path, L'\\') + 1 : Path;
    wcscpy(Key, VARIANT_IFEO);
    wcscat(Key, Name);
    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, Key, 0, NULL, 0, KEY_SET_VALUE, NULL, &Options, NULL);
    if (Error != ERROR_SUCCESS)
    {
        skip("Cannot set the page heap for %ls, error %ld\n", Name, Error);
        return;
    }
    RegSetValueExW(Options, L"GlobalFlag", 0, REG_DWORD, (const BYTE *)&GlobalFlag, sizeof(GlobalFlag));
    RegSetValueExW(Options, L"PageHeapFlags", 0, REG_DWORD, (const BYTE *)&PageHeapFlags, sizeof(PageHeapFlags));
    RegCloseKey(Options);

    swprintf(Command, ARRAYSIZE(Command), L"\"%ls\" variant_heap child", Path);
    ok(CreateProcessW(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process),
       "CreateProcessW failed, error %lu\n", GetLastError());
    if (Process.hProcess)
    {
        winetest_wait_child_process(Process.hProcess);
        CloseHandle(Process.hProcess);
        CloseHandle(Process.hThread);
    }
    /* The child's loader reads the options as it starts, so they go only after it ended. */
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, Key);
}
