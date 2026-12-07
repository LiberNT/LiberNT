/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Verify WARP shader compilation, readback consistency, and shared cache behavior
 * COPYRIGHT:   Copyright 2026 LiberNT WDDM Team
 */

#define COBJMACROS
#include <windows.h>
#include <psapi.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <stdio.h>
#include <string.h>
#include <wine/test.h>

static const char g_VsSource[] =
    "struct VSOut { float4 pos : SV_Position; float4 col : COLOR0; };\n"
    "VSOut main(uint id : SV_VertexID) {\n"
    "    VSOut o;\n"
    "    float2 p = float2((id == 1) ? 3.0f : -1.0f, (id == 2) ? -3.0f : 1.0f);\n"
    "    o.pos = float4(p, 0.0f, 1.0f);\n"
    "    o.col = float4(0.25f, 0.5f, 0.75f, 1.0f);\n"
    "    return o;\n"
    "}\n";

static const char g_PsSource[] =
    "struct PSIn { float4 pos : SV_Position; float4 col : COLOR0; };\n"
    "float4 main(PSIn i) : SV_Target {\n"
    "    return i.col;\n"
    "}\n";

static ID3DBlob *CompileShaderBlob(const char *src, const char *profile)
{
    ID3DBlob *code = NULL, *errs = NULL;
    HRESULT hr = D3DCompile(src, strlen(src), NULL, NULL, NULL, "main", profile, 0, 0, &code, &errs);
    ok(hr == S_OK, "D3DCompile(%s) failed: 0x%08lx %s\n",
       profile, hr, errs ? (const char *)ID3D10Blob_GetBufferPointer(errs) : "");
    if (errs)
        ID3D10Blob_Release(errs);
    return code;
}

static DWORD RenderWarpPixel(ID3DBlob *vsBlob, ID3DBlob *psBlob, BOOL *outUsesSoftGpu)
{
    ID3D11Device *dev = NULL;
    ID3D11DeviceContext *ctx = NULL;
    D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
    ID3D11Texture2D *rt = NULL, *staging = NULL;
    ID3D11RenderTargetView *rtv = NULL;
    ID3D11VertexShader *vs = NULL;
    ID3D11PixelShader *ps = NULL;
    D3D11_TEXTURE2D_DESC td;
    D3D11_VIEWPORT vp = {0.0f, 0.0f, 16.0f, 16.0f, 0.0f, 1.0f};
    D3D11_MAPPED_SUBRESOURCE map;
    const FLOAT clearColor[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    DWORD pixel = 0;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0,
                           D3D11_SDK_VERSION, &dev, &fl, &ctx);
    ok(hr == S_OK, "D3D11CreateDevice(WARP) returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return 0;

    if (outUsesSoftGpu)
        *outUsesSoftGpu = (GetModuleHandleW(L"softgpud3d.dll") != NULL);

    ZeroMemory(&td, sizeof(td));
    td.Width = 16;
    td.Height = 16;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET;
    hr = ID3D11Device_CreateTexture2D(dev, &td, NULL, &rt);
    ok(hr == S_OK, "CreateTexture2D(RT) returned 0x%08lx\n", hr);

    td.Usage = D3D11_USAGE_STAGING;
    td.BindFlags = 0;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    hr = ID3D11Device_CreateTexture2D(dev, &td, NULL, &staging);
    ok(hr == S_OK, "CreateTexture2D(staging) returned 0x%08lx\n", hr);

    hr = ID3D11Device_CreateRenderTargetView(dev, (ID3D11Resource *)rt, NULL, &rtv);
    ok(hr == S_OK, "CreateRenderTargetView returned 0x%08lx\n", hr);

    hr = ID3D11Device_CreateVertexShader(dev, ID3D10Blob_GetBufferPointer(vsBlob),
                                         ID3D10Blob_GetBufferSize(vsBlob), NULL, &vs);
    ok(hr == S_OK, "CreateVertexShader returned 0x%08lx\n", hr);

    hr = ID3D11Device_CreatePixelShader(dev, ID3D10Blob_GetBufferPointer(psBlob),
                                        ID3D10Blob_GetBufferSize(psBlob), NULL, &ps);
    ok(hr == S_OK, "CreatePixelShader returned 0x%08lx\n", hr);

    if (rt && staging && rtv && vs && ps)
    {
        ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &rtv, NULL);
        ID3D11DeviceContext_RSSetViewports(ctx, 1, &vp);
        ID3D11DeviceContext_ClearRenderTargetView(ctx, rtv, clearColor);
        ID3D11DeviceContext_IASetInputLayout(ctx, NULL);
        ID3D11DeviceContext_IASetPrimitiveTopology(ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ID3D11DeviceContext_VSSetShader(ctx, vs, NULL, 0);
        ID3D11DeviceContext_PSSetShader(ctx, ps, NULL, 0);
        ID3D11DeviceContext_Draw(ctx, 3, 0);
        ID3D11DeviceContext_CopyResource(ctx, (ID3D11Resource *)staging, (ID3D11Resource *)rt);
        hr = ID3D11DeviceContext_Map(ctx, (ID3D11Resource *)staging, 0, D3D11_MAP_READ, 0, &map);
        ok(hr == S_OK, "Map staging returned 0x%08lx\n", hr);
        if (SUCCEEDED(hr))
        {
            pixel = ((const DWORD *)((const BYTE *)map.pData + 8 * map.RowPitch))[8];
            ID3D11DeviceContext_Unmap(ctx, (ID3D11Resource *)staging, 0);
        }
    }

    if (ps) ID3D11PixelShader_Release(ps);
    if (vs) ID3D11VertexShader_Release(vs);
    if (rtv) ID3D11RenderTargetView_Release(rtv);
    if (staging) ID3D11Texture2D_Release(staging);
    if (rt) ID3D11Texture2D_Release(rt);
    ID3D11DeviceContext_Release(ctx);
    ID3D11Device_Release(dev);
    return pixel;
}

static UINT CountLshcFilesRecursive(const WCHAR *dir)
{
    WCHAR pattern[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE hFind;
    UINT count = 0;

    if (_snwprintf(pattern, MAX_PATH, L"%ls\\*", dir) <= 0)
        return 0;
    hFind = FindFirstFileW(pattern, &fd);
    if (hFind == INVALID_HANDLE_VALUE)
        return 0;

    do
    {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0)
            continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            WCHAR sub[MAX_PATH];
            if (_snwprintf(sub, MAX_PATH, L"%ls\\%ls", dir, fd.cFileName) > 0)
                count += CountLshcFilesRecursive(sub);
        }
        else
        {
            size_t len = wcslen(fd.cFileName);
            if (len > 5 && _wcsicmp(fd.cFileName + len - 5, L".lshc") == 0)
                count++;
        }
    } while (FindNextFileW(hFind, &fd));

    FindClose(hFind);
    return count;
}

static void DeleteTreeRecursive(const WCHAR *dir)
{
    WCHAR pattern[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE hFind;

    if (_snwprintf(pattern, MAX_PATH, L"%ls\\*", dir) <= 0)
        return;
    hFind = FindFirstFileW(pattern, &fd);
    if (hFind == INVALID_HANDLE_VALUE)
        return;

    do
    {
        WCHAR sub[MAX_PATH];
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0)
            continue;
        if (_snwprintf(sub, MAX_PATH, L"%ls\\%ls", dir, fd.cFileName) <= 0)
            continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            DeleteTreeRecursive(sub);
        else
            DeleteFileW(sub);
    } while (FindNextFileW(hFind, &fd));

    FindClose(hFind);
    RemoveDirectoryW(dir);
}

static BOOL ChannelNear(DWORD pixel, UINT shift, UINT expected)
{
    UINT actual = (pixel >> shift) & 0xffu;
    return actual + 2 >= expected && expected + 2 >= actual;
}

START_TEST(shader_cache)
{
    ID3DBlob *vsBlob, *psBlob;
    WCHAR tempRoot[MAX_PATH], cacheDir[MAX_PATH];
    DWORD pxCold, pxWarm;
    BOOL usesSoftGpu = FALSE;
    PROCESS_MEMORY_COUNTERS_EX memCold, memWarm;

    vsBlob = CompileShaderBlob(g_VsSource, "vs_4_0");
    psBlob = CompileShaderBlob(g_PsSource, "ps_4_0");
    if (!vsBlob || !psBlob)
    {
        if (vsBlob) ID3D10Blob_Release(vsBlob);
        if (psBlob) ID3D10Blob_Release(psBlob);
        return;
    }

    if (GetTempPathW(MAX_PATH, tempRoot) > 0)
    {
        _snwprintf(cacheDir, MAX_PATH, L"%lslibernt_shcache_test_%lu",
                   tempRoot, (unsigned long)GetCurrentProcessId());
        DeleteTreeRecursive(cacheDir);
        SetEnvironmentVariableW(L"MESA_SHADER_CACHE_DIR", cacheDir);
    }
    else
    {
        cacheDir[0] = L'\0';
    }

    pxCold = RenderWarpPixel(vsBlob, psBlob, &usesSoftGpu);
    ZeroMemory(&memCold, sizeof(memCold));
    memCold.cb = sizeof(memCold);
    GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&memCold, sizeof(memCold));

    ok(ChannelNear(pxCold, 0, 64) && ChannelNear(pxCold, 8, 128) &&
       ChannelNear(pxCold, 16, 191) && ChannelNear(pxCold, 24, 255),
       "Cold WARP draw pixel mismatch: 0x%08lx\n", pxCold);

    pxWarm = RenderWarpPixel(vsBlob, psBlob, NULL);
    ZeroMemory(&memWarm, sizeof(memWarm));
    memWarm.cb = sizeof(memWarm);
    GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&memWarm, sizeof(memWarm));

    ok(pxWarm == pxCold, "Warm WARP draw pixel 0x%08lx != cold 0x%08lx\n", pxWarm, pxCold);
    trace("WARP memory: cold WS=%luKB Priv=%luKB | warm WS=%luKB Priv=%luKB\n",
          (unsigned long)(memCold.WorkingSetSize / 1024),
          (unsigned long)(memCold.PrivateUsage / 1024),
          (unsigned long)(memWarm.WorkingSetSize / 1024),
          (unsigned long)(memWarm.PrivateUsage / 1024));

    if (usesSoftGpu && cacheDir[0] != L'\0')
    {
        UINT cachedFiles = CountLshcFilesRecursive(cacheDir);
        ok(cachedFiles >= 2, "Expected >= 2 .lshc shared cache files, got %u\n", cachedFiles);
        trace("Shared cache populated %u .lshc files under %ls\n", cachedFiles, cacheDir);
    }

    SetEnvironmentVariableW(L"MESA_SHADER_CACHE_DIR", NULL);
    if (cacheDir[0] != L'\0')
        DeleteTreeRecursive(cacheDir);

    ID3D10Blob_Release(psBlob);
    ID3D10Blob_Release(vsBlob);
}

static BOOL RenderPowNegativePixel(D3D_DRIVER_TYPE driverType, BOOL required, DWORD *outPixel)
{
    static const char kPowPs[] =
        "cbuffer Params : register(b0) { float4 v; };\n"
        "struct PSIn { float4 pos : SV_Position; float4 col : COLOR0; };\n"
        "float4 main(PSIn i) : SV_Target {\n"
        "    return float4(pow(v.x, 2.0f), 0.5f + pow(v.y, 3.0f), pow(v.z, 4.0f), 1.0f);\n"
        "}\n";
    static const FLOAT kNegInputs[4] = {-0.5f, -0.5f, -0.5f, 0.0f};
    static const FLOAT kClear[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    ID3DBlob *vsBlob = NULL, *psBlob = NULL;
    ID3D11Device *dev = NULL;
    ID3D11DeviceContext *ctx = NULL;
    D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
    ID3D11Texture2D *rt = NULL, *staging = NULL;
    ID3D11RenderTargetView *rtv = NULL;
    ID3D11Buffer *cb = NULL;
    ID3D11VertexShader *vs = NULL;
    ID3D11PixelShader *ps = NULL;
    D3D11_TEXTURE2D_DESC td = {0};
    D3D11_BUFFER_DESC bd = {0};
    D3D11_SUBRESOURCE_DATA initData = {0};
    D3D11_VIEWPORT vp = {0.0f, 0.0f, 16.0f, 16.0f, 0.0f, 1.0f};
    D3D11_MAPPED_SUBRESOURCE map;
    HRESULT hr;

    *outPixel = 0;
    hr = D3D11CreateDevice(NULL, driverType, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &dev, &fl, &ctx);
    if (FAILED(hr))
    {
        if (required)
            ok(FALSE, "D3D11CreateDevice(%d) failed: 0x%08lx\n", driverType, hr);
        return FALSE;
    }

    vsBlob = CompileShaderBlob(g_VsSource, "vs_4_0");
    psBlob = CompileShaderBlob(kPowPs, "ps_4_0");
    if (!vsBlob || !psBlob)
        goto done;

    td.Width = 16;
    td.Height = 16;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET;
    hr = ID3D11Device_CreateTexture2D(dev, &td, NULL, &rt);
    ok(hr == S_OK, "CreateTexture2D(RT) returned 0x%08lx\n", hr);

    td.Usage = D3D11_USAGE_STAGING;
    td.BindFlags = 0;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    hr = ID3D11Device_CreateTexture2D(dev, &td, NULL, &staging);
    ok(hr == S_OK, "CreateTexture2D(staging) returned 0x%08lx\n", hr);

    bd.ByteWidth = sizeof(kNegInputs);
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    initData.pSysMem = kNegInputs;
    hr = ID3D11Device_CreateBuffer(dev, &bd, &initData, &cb);
    ok(hr == S_OK, "CreateBuffer(cb) returned 0x%08lx\n", hr);

    if (rt)
        hr = ID3D11Device_CreateRenderTargetView(dev, (ID3D11Resource *)rt, NULL, &rtv);
    hr = ID3D11Device_CreateVertexShader(dev, ID3D10Blob_GetBufferPointer(vsBlob),
                                         ID3D10Blob_GetBufferSize(vsBlob), NULL, &vs);
    hr = ID3D11Device_CreatePixelShader(dev, ID3D10Blob_GetBufferPointer(psBlob),
                                        ID3D10Blob_GetBufferSize(psBlob), NULL, &ps);

    if (rt && staging && rtv && cb && vs && ps)
    {
        ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &rtv, NULL);
        ID3D11DeviceContext_RSSetViewports(ctx, 1, &vp);
        ID3D11DeviceContext_ClearRenderTargetView(ctx, rtv, kClear);
        ID3D11DeviceContext_IASetInputLayout(ctx, NULL);
        ID3D11DeviceContext_IASetPrimitiveTopology(ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ID3D11DeviceContext_VSSetShader(ctx, vs, NULL, 0);
        ID3D11DeviceContext_PSSetShader(ctx, ps, NULL, 0);
        ID3D11DeviceContext_PSSetConstantBuffers(ctx, 0, 1, &cb);
        ID3D11DeviceContext_Draw(ctx, 3, 0);
        ID3D11DeviceContext_CopyResource(ctx, (ID3D11Resource *)staging, (ID3D11Resource *)rt);
        hr = ID3D11DeviceContext_Map(ctx, (ID3D11Resource *)staging, 0, D3D11_MAP_READ, 0, &map);
        ok(hr == S_OK, "Map staging returned 0x%08lx\n", hr);
        if (SUCCEEDED(hr))
        {
            *outPixel = ((const DWORD *)((const BYTE *)map.pData + 8 * map.RowPitch))[8];
            ID3D11DeviceContext_Unmap(ctx, (ID3D11Resource *)staging, 0);
        }
    }

done:
    if (ps) ID3D11PixelShader_Release(ps);
    if (vs) ID3D11VertexShader_Release(vs);
    if (cb) ID3D11Buffer_Release(cb);
    if (rtv) ID3D11RenderTargetView_Release(rtv);
    if (staging) ID3D11Texture2D_Release(staging);
    if (rt) ID3D11Texture2D_Release(rt);
    if (psBlob) ID3D10Blob_Release(psBlob);
    if (vsBlob) ID3D10Blob_Release(vsBlob);
    if (ctx) ID3D11DeviceContext_Release(ctx);
    if (dev) ID3D11Device_Release(dev);
    return TRUE;
}

START_TEST(hlsl_pow_folding)
{
    DWORD px = 0;

    if (RenderPowNegativePixel(D3D_DRIVER_TYPE_WARP, TRUE, &px))
    {
        ok(ChannelNear(px, 0, 64) && ChannelNear(px, 8, 96) &&
           ChannelNear(px, 16, 16) && ChannelNear(px, 24, 255),
           "WARP pow(negative, 2/3/4) pixel mismatch: 0x%08lx\n", px);
    }
    if (RenderPowNegativePixel(D3D_DRIVER_TYPE_HARDWARE, FALSE, &px))
    {
        ok(ChannelNear(px, 0, 64) && ChannelNear(px, 8, 96) &&
           ChannelNear(px, 16, 16) && ChannelNear(px, 24, 255),
           "HARDWARE pow(negative, 2/3/4) pixel mismatch: 0x%08lx\n", px);
    }
}
