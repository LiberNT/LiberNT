/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     D3D11 runtime driving D3D10.0 / D3D10.1 DDI-only user-mode drivers (11-on-10)
 * COPYRIGHT:   Copyright 2026 LiberNT WDDM Team
 */

#define COBJMACROS
#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <stdio.h>
#include <d3d10_1.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi.h>
#include <d3dkmthk.h>
#include <d3d10umddi.h>
#include <wine/test.h>
#include "d3d10_ddi_mock.h"

static BOOL extract_mock_dll(WCHAR path[MAX_PATH])
{
    WCHAR temp_dir[MAX_PATH];
    HRSRC res;
    HGLOBAL loaded;
    const void *data;
    DWORD size, written = 0;
    HANDLE file;

    res = FindResourceW(NULL, L"D3D10MOCK", (LPCWSTR)RT_RCDATA);
    if (!res)
        return FALSE;
    loaded = LoadResource(NULL, res);
    if (!loaded)
        return FALSE;
    data = LockResource(loaded);
    size = SizeofResource(NULL, res);
    if (!data || !size)
        return FALSE;
    if (!GetTempPathW(ARRAYSIZE(temp_dir), temp_dir))
        return FALSE;
    _snwprintf(path, MAX_PATH, L"%sd3d10_ddi_mock_%lu.dll", temp_dir, GetCurrentProcessId());
    path[MAX_PATH - 1] = 0;

    file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return FALSE;
    WriteFile(file, data, size, &written, NULL);
    CloseHandle(file);
    return written == size;
}

static void test_software_adapter_contract(HMODULE mock_mod)
{
    IDXGIFactory1 *factory = NULL;
    IDXGIAdapter *adapter = (IDXGIAdapter *)(ULONG_PTR)0xdeadbeef;
    IDXGIAdapter1 *adapter1 = NULL;
    IDXGIOutput *output = NULL;
    DXGI_ADAPTER_DESC desc;
    DXGI_ADAPTER_DESC1 desc1;
    LARGE_INTEGER umd_ver;
    HRESULT hr;

    hr = CreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&factory);
    ok(SUCCEEDED(hr) && factory != NULL, "CreateDXGIFactory1 failed: 0x%08lx\n", (ULONG)hr);
    if (FAILED(hr))
        return;

    hr = IDXGIFactory1_CreateSoftwareAdapter(factory, NULL, &adapter);
    ok(hr == DXGI_ERROR_INVALID_CALL && adapter == NULL,
            "CreateSoftwareAdapter(NULL, &adapter) got hr=0x%08lx adapter=%p\n", (ULONG)hr, adapter);

    hr = IDXGIFactory1_CreateSoftwareAdapter(factory, mock_mod, NULL);
    ok(hr == DXGI_ERROR_INVALID_CALL,
            "CreateSoftwareAdapter(mod, NULL) got hr=0x%08lx\n", (ULONG)hr);

    hr = IDXGIFactory1_CreateSoftwareAdapter(factory, mock_mod, &adapter);
    ok(SUCCEEDED(hr) && adapter != NULL, "CreateSoftwareAdapter failed: 0x%08lx\n", (ULONG)hr);
    if (SUCCEEDED(hr))
    {
        ZeroMemory(&desc, sizeof(desc));
        hr = IDXGIAdapter_GetDesc(adapter, &desc);
        ok(SUCCEEDED(hr), "SoftwareAdapter GetDesc failed: 0x%08lx\n", (ULONG)hr);

        if (SUCCEEDED(IDXGIAdapter_QueryInterface(adapter, &IID_IDXGIAdapter1, (void **)&adapter1)))
        {
            ZeroMemory(&desc1, sizeof(desc1));
            hr = IDXGIAdapter1_GetDesc1(adapter1, &desc1);
            ok(SUCCEEDED(hr) && desc1.Flags == 0,
                    "SoftwareAdapter GetDesc1 flags=0x%x hr=0x%08lx\n", desc1.Flags, (ULONG)hr);
            IDXGIAdapter1_Release(adapter1);
        }

        hr = IDXGIAdapter_EnumOutputs(adapter, 0, &output);
        ok((hr == DXGI_ERROR_NOT_FOUND && output == NULL)
                || (SUCCEEDED(hr) && output != NULL),
                "SoftwareAdapter EnumOutputs(0) got hr=0x%08lx output=%p\n", (ULONG)hr, output);
        if (output)
            IDXGIOutput_Release(output);

        umd_ver.QuadPart = 12345;
        hr = IDXGIAdapter_CheckInterfaceSupport(adapter, &IID_ID3D10Device, &umd_ver);
        ok(SUCCEEDED(hr), "SoftwareAdapter CheckInterfaceSupport(ID3D10Device) failed: 0x%08lx\n", (ULONG)hr);

        IDXGIAdapter_Release(adapter);
    }

    IDXGIFactory1_Release(factory);
}

static void test_pipeline_stats_query(ID3D11Device *device, ID3D11DeviceContext *ctx, MOCK_UMD_STATE *mock)
{
    D3D11_QUERY_DESC qd = {0};
    ID3D11Query *query = NULL;
    D3D11_QUERY_DATA_PIPELINE_STATISTICS stats;
    HRESULT hr;

    qd.Query = D3D11_QUERY_PIPELINE_STATISTICS;
    hr = ID3D11Device_CreateQuery(device, &qd, &query);
    ok(SUCCEEDED(hr) && query != NULL, "CreateQuery(PIPELINE_STATISTICS) failed: 0x%08lx\n", (ULONG)hr);
    if (FAILED(hr))
        return;

    ok(mock->last_query_type == D3D10DDI_QUERY_PIPELINESTATS,
            "expected D3D10DDI_QUERY_PIPELINESTATS (%d), got %d\n",
            D3D10DDI_QUERY_PIPELINESTATS, mock->last_query_type);

    ID3D11DeviceContext_Begin(ctx, (ID3D11Asynchronous *)query);
    ID3D11DeviceContext_End(ctx, (ID3D11Asynchronous *)query);

    memset(&stats, 0xaa, sizeof(stats));
    hr = ID3D11DeviceContext_GetData(ctx, (ID3D11Asynchronous *)query, &stats, sizeof(stats), 0);
    ok(hr == S_OK, "GetData(PIPELINE_STATISTICS) failed: 0x%08lx\n", (ULONG)hr);
    ok(mock->last_query_data_size == sizeof(D3D10_DDI_QUERY_DATA_PIPELINE_STATISTICS),
            "expected driver GetData size %u, got %u\n",
            (UINT)sizeof(D3D10_DDI_QUERY_DATA_PIPELINE_STATISTICS), mock->last_query_data_size);
    ok(stats.IAVertices == 30 && stats.IAPrimitives == 10 && stats.VSInvocations == 30
            && stats.PSInvocations == 640 && stats.HSInvocations == 0
            && stats.DSInvocations == 0 && stats.CSInvocations == 0,
            "PIPELINE_STATISTICS values mismatch: ia=%I64u ps=%I64u hs=%I64u ds=%I64u cs=%I64u\n",
            stats.IAVertices, stats.PSInvocations, stats.HSInvocations,
            stats.DSInvocations, stats.CSInvocations);

    ID3D11Query_Release(query);
}

static void test_bufferex_srv(ID3D11Device *device, MOCK_UMD_STATE *mock)
{
    D3D11_BUFFER_DESC bd = {0};
    ID3D11Buffer *buf = NULL;
    D3D11_SHADER_RESOURCE_VIEW_DESC srvd = {0};
    ID3D11ShaderResourceView *srv = NULL;
    HRESULT hr;

    bd.ByteWidth = 64;
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    hr = ID3D11Device_CreateBuffer(device, &bd, NULL, &buf);
    ok(SUCCEEDED(hr) && buf != NULL, "CreateBuffer(SRV) failed: 0x%08lx\n", (ULONG)hr);
    if (FAILED(hr))
        return;

    srvd.Format = DXGI_FORMAT_R32_FLOAT;
    srvd.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX;
    srvd.BufferEx.FirstElement = 2;
    srvd.BufferEx.NumElements = 4;
    srvd.BufferEx.Flags = 0;
    hr = ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource *)buf, &srvd, &srv);
    ok(SUCCEEDED(hr) && srv != NULL, "CreateShaderResourceView(BUFFEREX) failed: 0x%08lx\n", (ULONG)hr);
    if (SUCCEEDED(hr))
    {
        ok(mock->last_srv_dimension == D3D10DDIRESOURCE_BUFFER,
                "expected BUFFEREX mapped to D3D10DDIRESOURCE_BUFFER, got %d\n", mock->last_srv_dimension);
        ok(mock->last_srv_first_element == 2 && mock->last_srv_num_elements == 4,
                "expected BUFFEREX range (2, 4), got (%u, %u)\n",
                mock->last_srv_first_element, mock->last_srv_num_elements);
        ID3D11ShaderResourceView_Release(srv);
    }

    ID3D11Buffer_Release(buf);
}

static void test_shaders_and_so(ID3D11Device *device, MOCK_UMD_STATE *mock)
{
    static const char vs_src[] =
        "struct VSOut { float4 pos : SV_Position; float4 col : COLOR0; };\n"
        "VSOut main(float4 p : POSITION) {\n"
        "    VSOut o; o.pos = p; o.col = p; return o;\n"
        "}\n";
    ID3DBlob *vs_blob = NULL;
    ID3D11VertexShader *vs = NULL;
    ID3D11InputLayout *layout = NULL;
    ID3D11GeometryShader *gs_single = NULL;
    ID3D11GeometryShader *gs_multi = NULL;
    D3D11_INPUT_ELEMENT_DESC il = { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 };
    D3D11_SO_DECLARATION_ENTRY so_single[] = {
        { 0, "SV_Position", 0, 0, 4, 0 },
        { 0, "COLOR", 0, 0, 4, 0 },
    };
    D3D11_SO_DECLARATION_ENTRY so_multi[] = {
        { 0, "SV_Position", 0, 0, 4, 0 },
        { 0, "COLOR", 0, 0, 4, 1 },
    };
    UINT stride_single = 32;
    HRESULT hr;

    hr = D3DCompile(vs_src, sizeof(vs_src) - 1, NULL, NULL, NULL, "main", "vs_4_0", 0, 0, &vs_blob, NULL);
    ok(SUCCEEDED(hr) && vs_blob != NULL, "D3DCompile(vs_4_0) failed: 0x%08lx\n", (ULONG)hr);
    if (FAILED(hr))
        return;

    hr = ID3D11Device_CreateVertexShader(device, ID3D10Blob_GetBufferPointer(vs_blob),
            ID3D10Blob_GetBufferSize(vs_blob), NULL, &vs);
    ok(SUCCEEDED(hr) && vs != NULL && mock->create_vs_calls == 1,
            "CreateVertexShader failed: hr=0x%08lx calls=%u\n", (ULONG)hr, mock->create_vs_calls);

    hr = ID3D11Device_CreateInputLayout(device, &il, 1, ID3D10Blob_GetBufferPointer(vs_blob),
            ID3D10Blob_GetBufferSize(vs_blob), &layout);
    ok(SUCCEEDED(hr) && layout != NULL && mock->create_layout_calls == 1,
            "CreateInputLayout failed: hr=0x%08lx calls=%u\n", (ULONG)hr, mock->create_layout_calls);

    hr = ID3D11Device_CreateGeometryShaderWithStreamOutput(device,
            ID3D10Blob_GetBufferPointer(vs_blob), ID3D10Blob_GetBufferSize(vs_blob),
            so_single, ARRAYSIZE(so_single), &stride_single, 1, 0, NULL, &gs_single);
    ok(SUCCEEDED(hr) && gs_single != NULL,
            "CreateGeometryShaderWithStreamOutput(single) failed: 0x%08lx\n", (ULONG)hr);
    if (SUCCEEDED(hr))
    {
        ok(mock->last_so_entries == 2 && mock->last_so_stride == 32,
                "SO single mismatch: entries=%u stride=%u\n",
                mock->last_so_entries, mock->last_so_stride);
        ID3D11GeometryShader_Release(gs_single);
    }

    hr = ID3D11Device_CreateGeometryShaderWithStreamOutput(device,
            ID3D10Blob_GetBufferPointer(vs_blob), ID3D10Blob_GetBufferSize(vs_blob),
            so_multi, ARRAYSIZE(so_multi), NULL, 0, 0, NULL, &gs_multi);
    ok(SUCCEEDED(hr) && gs_multi != NULL,
            "CreateGeometryShaderWithStreamOutput(multi) failed: 0x%08lx\n", (ULONG)hr);
    if (SUCCEEDED(hr))
    {
        ok(mock->last_so_entries == 2 && mock->last_so_stride == 16,
                "SO multi mismatch: entries=%u stride=%u\n",
                mock->last_so_entries, mock->last_so_stride);
        ID3D11GeometryShader_Release(gs_multi);
    }

    if (layout) ID3D11InputLayout_Release(layout);
    if (vs) ID3D11VertexShader_Release(vs);
    ID3D10Blob_Release(vs_blob);
}

static void test_ddi10_0_only_umd(HMODULE mock_mod, MOCK_UMD_STATE *mock)
{
    static const D3D_FEATURE_LEVEL levels_all[] = {
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0,
    };
    static const D3D_FEATURE_LEVEL level_11_only[] = { D3D_FEATURE_LEVEL_11_0 };
    ID3D11Device *device = NULL;
    ID3D11DeviceContext *ctx = NULL;
    ID3D10Device1 *d3d10 = NULL;
    D3D_FEATURE_LEVEL fl = 0;
    D3D11_FEATURE_DATA_D3D10_X_HARDWARE_OPTIONS hw_opts;
    HRESULT hr;

    /* 1. Simulate viogpu3d: only D3D10_0/10_0_x/10_0_7, GetCaps returns zeroes. */
    ZeroMemory(mock, sizeof(*mock));
    mock->advertise_10_1 = FALSE;
    mock->zero_pipeline_caps = TRUE;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_SOFTWARE, mock_mod, 0,
            level_11_only, ARRAYSIZE(level_11_only), D3D11_SDK_VERSION, &device, &fl, &ctx);
    ok(FAILED(hr), "FL 11_0-only request on D3D10.0 DDI unexpectedly succeeded\n");
    if (ctx) { ID3D11DeviceContext_Release(ctx); ctx = NULL; }
    if (device) { ID3D11Device_Release(device); device = NULL; }

    ZeroMemory(mock, sizeof(*mock));
    mock->advertise_10_1 = FALSE;
    mock->zero_pipeline_caps = TRUE;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_SOFTWARE, mock_mod, 0,
            levels_all, ARRAYSIZE(levels_all), D3D11_SDK_VERSION, &device, &fl, &ctx);
    ok(SUCCEEDED(hr), "D3D11CreateDevice on D3D10.0-only UMD failed: 0x%08lx\n", (ULONG)hr);
    if (FAILED(hr))
        return;

    ok(fl == D3D_FEATURE_LEVEL_10_0, "expected FL 10_0, got 0x%x\n", fl);
    ok(mock->open_adapter_calls >= 1, "expected >= 1 OpenAdapter10_2 call, got %u\n", mock->open_adapter_calls);
    ok(mock->get_caps_pipeline_calls >= 1, "expected >= 1 GetCaps(3DPIPELINESUPPORT) call, got %u\n",
            mock->get_caps_pipeline_calls);
    ok(mock->get_caps_shader_calls == 0, "D3D10 DDI must not query D3D11DDICAPS_SHADER, got %u\n",
            mock->get_caps_shader_calls);
    ok(mock->calc_device_interface == D3D10_0_7_DDI_INTERFACE_VERSION,
            "expected CalcPrivateDeviceSize interface 0x%x, got 0x%x\n",
            D3D10_0_7_DDI_INTERFACE_VERSION, mock->calc_device_interface);
    ok(mock->create_device_interface == D3D10_0_7_DDI_INTERFACE_VERSION,
            "expected CreateDevice interface 0x%x, got 0x%x\n",
            D3D10_0_7_DDI_INTERFACE_VERSION, mock->create_device_interface);
    ok(mock->create_device_flags == 0,
            "expected CreateDevice Flags 0 on D3D10.0 DDI, got 0x%x\n", mock->create_device_flags);

    hw_opts.ComputeShaders_Plus_RawAndStructuredBuffers_Via_Shader_4_x = TRUE;
    hr = ID3D11Device_CheckFeatureSupport(device, D3D11_FEATURE_D3D10_X_HARDWARE_OPTIONS,
            &hw_opts, sizeof(hw_opts));
    ok(SUCCEEDED(hr) && !hw_opts.ComputeShaders_Plus_RawAndStructuredBuffers_Via_Shader_4_x,
            "D3D10 DDI must report CS 4.x unsupported: hr=0x%08lx cs4x=%d\n",
            (ULONG)hr, hw_opts.ComputeShaders_Plus_RawAndStructuredBuffers_Via_Shader_4_x);

    hr = D3D10CreateDevice1(NULL, D3D10_DRIVER_TYPE_SOFTWARE, mock_mod, 0,
            D3D10_FEATURE_LEVEL_10_0, D3D10_1_SDK_VERSION, &d3d10);
    ok(SUCCEEDED(hr) && d3d10 != NULL, "D3D10CreateDevice1 on D3D10.0-only UMD failed: 0x%08lx\n", (ULONG)hr);
    if (d3d10)
    {
        ok(ID3D10Device1_GetFeatureLevel(d3d10) == D3D10_FEATURE_LEVEL_10_0,
                "D3D10CreateDevice1 expected FL 10_0, got 0x%x\n", ID3D10Device1_GetFeatureLevel(d3d10));
        ID3D10Device1_Release(d3d10);
    }

    /* D3D11-only buffer flags must be rejected before crossing the D3D10 DDI boundary */
    {
        D3D11_BUFFER_DESC bad = {0};
        ID3D11Buffer *bad_buf = NULL;
        UINT before_calls = mock->create_resource_calls;

        bad.ByteWidth = 64;
        bad.Usage = D3D11_USAGE_DEFAULT;
        bad.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
        ok(ID3D11Device_CreateBuffer(device, &bad, NULL, &bad_buf) == E_INVALIDARG && !bad_buf,
                "UAV buffer on D3D10 DDI should fail with E_INVALIDARG\n");

        bad.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        bad.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
        ok(ID3D11Device_CreateBuffer(device, &bad, NULL, &bad_buf) == E_INVALIDARG && !bad_buf,
                "Raw buffer on D3D10 DDI should fail with E_INVALIDARG\n");

        bad.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
        bad.StructureByteStride = 16;
        ok(ID3D11Device_CreateBuffer(device, &bad, NULL, &bad_buf) == E_INVALIDARG && !bad_buf,
                "Structured buffer on D3D10 DDI should fail with E_INVALIDARG\n");

        bad.BindFlags = 0;
        bad.MiscFlags = D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS;
        bad.StructureByteStride = 0;
        ok(ID3D11Device_CreateBuffer(device, &bad, NULL, &bad_buf) == E_INVALIDARG && !bad_buf,
                "DrawIndirectArgs buffer on D3D10 DDI should fail with E_INVALIDARG\n");

        ok(mock->create_resource_calls == before_calls,
                "Rejected D3D11-only buffers must not invoke CreateResource\n");
    }

    /* Texture2D + RTV + SRV + CopyResource */
    D3D11_TEXTURE2D_DESC td = {0};
    td.Width = 64;
    td.Height = 32;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

    ID3D11Texture2D *tex = NULL, *tex2 = NULL;
    hr = ID3D11Device_CreateTexture2D(device, &td, NULL, &tex);
    ok(SUCCEEDED(hr), "CreateTexture2D failed: 0x%08lx\n", (ULONG)hr);
    ok(mock->create_resource_calls == 1 && mock->last_resource_width == 64
            && mock->last_resource_height == 32 && mock->last_resource_format == DXGI_FORMAT_R8G8B8A8_UNORM,
            "CreateResource bridge mismatch: calls=%u w=%u h=%u fmt=%u\n",
            mock->create_resource_calls, mock->last_resource_width,
            mock->last_resource_height, mock->last_resource_format);

    hr = ID3D11Device_CreateTexture2D(device, &td, NULL, &tex2);
    ok(SUCCEEDED(hr), "second CreateTexture2D failed: 0x%08lx\n", (ULONG)hr);

    ID3D11RenderTargetView *rtv = NULL;
    hr = ID3D11Device_CreateRenderTargetView(device, (ID3D11Resource *)tex, NULL, &rtv);
    ok(SUCCEEDED(hr) && mock->create_rtv_calls == 1, "CreateRenderTargetView failed: 0x%08lx\n", (ULONG)hr);

    ID3D11ShaderResourceView *srv = NULL;
    hr = ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource *)tex, NULL, &srv);
    ok(SUCCEEDED(hr) && mock->create_srv_calls == 1, "CreateShaderResourceView failed: 0x%08lx\n", (ULONG)hr);

    /* DepthStencil texture + DSV + read-only DSV rejection */
    D3D11_TEXTURE2D_DESC dsd = td;
    dsd.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    dsd.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    ID3D11Texture2D *ds_tex = NULL;
    hr = ID3D11Device_CreateTexture2D(device, &dsd, NULL, &ds_tex);
    ok(SUCCEEDED(hr), "CreateTexture2D(DS) failed: 0x%08lx\n", (ULONG)hr);

    D3D11_DEPTH_STENCIL_VIEW_DESC dsv_ro = {0};
    dsv_ro.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    dsv_ro.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
    dsv_ro.Flags = D3D11_DSV_READ_ONLY_DEPTH;
    ID3D11DepthStencilView *dsv = NULL;
    hr = ID3D11Device_CreateDepthStencilView(device, (ID3D11Resource *)ds_tex, &dsv_ro, &dsv);
    ok(hr == E_INVALIDARG, "read-only DSV on D3D10 DDI should fail with E_INVALIDARG, got 0x%08lx\n", (ULONG)hr);

    hr = ID3D11Device_CreateDepthStencilView(device, (ID3D11Resource *)ds_tex, NULL, &dsv);
    ok(SUCCEEDED(hr) && mock->create_dsv_calls == 1, "CreateDepthStencilView failed: 0x%08lx\n", (ULONG)hr);

    /* BlendState 11 -> 10.0 conversion */
    D3D11_BLEND_DESC bd = {0};
    bd.AlphaToCoverageEnable = TRUE;
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
    bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN;
    ID3D11BlendState *blend = NULL;
    hr = ID3D11Device_CreateBlendState(device, &bd, &blend);
    ok(SUCCEEDED(hr), "CreateBlendState failed: 0x%08lx\n", (ULONG)hr);
    ok(mock->last_blend_alpha_to_cov == TRUE && mock->last_blend_enable0 == TRUE
            && mock->last_blend_src == D3D10_DDI_BLEND_SRC_ALPHA
            && mock->last_blend_mask0 == (D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN),
            "BlendState 10.0 conversion mismatch\n");

    test_bufferex_srv(device, mock);
    test_pipeline_stats_query(device, ctx, mock);
    test_shaders_and_so(device, mock);

    /* Context operations through bridged D3D10.0 table */
    FLOAT clear_color[4] = {0.25f, 0.5f, 0.75f, 1.0f};
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &rtv, dsv);
    ok(mock->set_rt_calls >= 1 && mock->last_set_rt_count == 1,
            "OMSetRenderTargets bridge failed: calls=%u count=%u\n",
            mock->set_rt_calls, mock->last_set_rt_count);
    ID3D11DeviceContext_ClearRenderTargetView(ctx, rtv, clear_color);
    ID3D11DeviceContext_ClearDepthStencilView(ctx, dsv, D3D11_CLEAR_DEPTH, 1.0f, 0);
    ID3D11DeviceContext_Draw(ctx, 3, 0);
    ID3D11DeviceContext_CopyResource(ctx, (ID3D11Resource *)tex2, (ID3D11Resource *)tex);
    ID3D11DeviceContext_Flush(ctx);
    ok(mock->clear_rtv_calls == 1, "ClearRenderTargetView calls=%u\n", mock->clear_rtv_calls);
    ok(mock->clear_dsv_calls == 1, "ClearDepthStencilView calls=%u\n", mock->clear_dsv_calls);
    ok(mock->draw_calls == 1, "Draw calls=%u\n", mock->draw_calls);
    ok(mock->copy_resource_calls == 1, "CopyResource calls=%u\n", mock->copy_resource_calls);
    ok(mock->flush_calls == 1, "Flush calls=%u\n", mock->flush_calls);

    ID3D11DeviceContext_OMSetRenderTargets(ctx, 0, NULL, NULL);
    ID3D11BlendState_Release(blend);
    ID3D11DepthStencilView_Release(dsv);
    ID3D11ShaderResourceView_Release(srv);
    ID3D11RenderTargetView_Release(rtv);
    ID3D11Texture2D_Release(ds_tex);
    ID3D11Texture2D_Release(tex2);
    ID3D11Texture2D_Release(tex);
    ID3D11DeviceContext_Release(ctx);
    ID3D11Device_Release(device);

    ok(mock->destroy_resource_calls == 4, "expected 4 DestroyResource calls, got %u\n", mock->destroy_resource_calls);
    ok(mock->destroy_rtv_calls == 1, "expected 1 DestroyRTV call, got %u\n", mock->destroy_rtv_calls);
    ok(mock->destroy_srv_calls == 2, "expected 2 DestroySRV calls, got %u\n", mock->destroy_srv_calls);
    ok(mock->destroy_dsv_calls == 1, "expected 1 DestroyDSV call, got %u\n", mock->destroy_dsv_calls);
    ok(mock->destroy_query_calls == 1, "expected 1 DestroyQuery call, got %u\n", mock->destroy_query_calls);
    ok(mock->destroy_shader_calls == 3, "expected 3 DestroyShader calls, got %u\n", mock->destroy_shader_calls);
    ok(mock->destroy_layout_calls == 1, "expected 1 DestroyLayout call, got %u\n", mock->destroy_layout_calls);
    ok(mock->destroy_device_calls == 2, "expected 2 DestroyDevice calls, got %u\n", mock->destroy_device_calls);
    ok(mock->close_adapter_calls == mock->open_adapter_calls + mock->open_adapter10_calls,
            "adapter close mismatch: close=%u open10_2=%u open10=%u\n",
            mock->close_adapter_calls, mock->open_adapter_calls, mock->open_adapter10_calls);
}

static void test_ddi10_1_only_umd(HMODULE mock_mod, MOCK_UMD_STATE *mock)
{
    static const D3D_FEATURE_LEVEL levels_all[] = {
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0,
    };
    ID3D11Device *device = NULL;
    ID3D11DeviceContext *ctx = NULL;
    D3D_FEATURE_LEVEL fl = 0;
    HRESULT hr;

    ZeroMemory(mock, sizeof(*mock));
    mock->advertise_10_1 = TRUE;
    mock->zero_pipeline_caps = FALSE;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_SOFTWARE, mock_mod, 0,
            levels_all, ARRAYSIZE(levels_all), D3D11_SDK_VERSION, &device, &fl, &ctx);
    ok(SUCCEEDED(hr), "D3D11CreateDevice on D3D10.1-only UMD failed: 0x%08lx\n", (ULONG)hr);
    if (FAILED(hr))
        return;

    ok(fl == D3D_FEATURE_LEVEL_10_1, "expected FL 10_1, got 0x%x\n", fl);
    ok(mock->create_device_interface == D3D10_1_7_DDI_INTERFACE_VERSION,
            "expected CreateDevice interface 0x%x, got 0x%x\n",
            D3D10_1_7_DDI_INTERFACE_VERSION, mock->create_device_interface);
    ok(mock->create_device_flags == 0,
            "expected CreateDevice Flags 0 on D3D10.1 DDI, got 0x%x\n", mock->create_device_flags);

    /* IndependentBlendEnable passes directly through D3D10_1DDI_DEVICEFUNCS */
    D3D11_BLEND_DESC bd = {0};
    bd.IndependentBlendEnable = TRUE;
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
    bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    bd.RenderTarget[1].BlendEnable = TRUE;
    bd.RenderTarget[1].SrcBlend = D3D11_BLEND_DEST_COLOR;
    bd.RenderTarget[1].DestBlend = D3D11_BLEND_ZERO;
    bd.RenderTarget[1].BlendOp = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[1].SrcBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[1].DestBlendAlpha = D3D11_BLEND_ZERO;
    bd.RenderTarget[1].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[1].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_BLUE;
    ID3D11BlendState *blend = NULL;
    hr = ID3D11Device_CreateBlendState(device, &bd, &blend);
    ok(SUCCEEDED(hr), "CreateBlendState(10.1 independent) failed: 0x%08lx\n", (ULONG)hr);
    ok(mock->last_blend_independent == TRUE
            && mock->last_blend_src == D3D10_DDI_BLEND_SRC_ALPHA
            && mock->last_blend_src1 == D3D10_DDI_BLEND_DEST_COLOR
            && mock->last_blend_mask1 == D3D11_COLOR_WRITE_ENABLE_BLUE,
            "BlendState 10.1 passthrough mismatch\n");

    /* TextureCubeArray SRV (FL 10_1 feature) */
    D3D11_TEXTURE2D_DESC cube_td = {0};
    cube_td.Width = 16;
    cube_td.Height = 16;
    cube_td.MipLevels = 1;
    cube_td.ArraySize = 12;
    cube_td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    cube_td.SampleDesc.Count = 1;
    cube_td.Usage = D3D11_USAGE_DEFAULT;
    cube_td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    cube_td.MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE;
    ID3D11Texture2D *cube_tex = NULL;
    hr = ID3D11Device_CreateTexture2D(device, &cube_td, NULL, &cube_tex);
    ok(SUCCEEDED(hr), "CreateTexture2D(CubeArray) failed: 0x%08lx\n", (ULONG)hr);

    D3D11_SHADER_RESOURCE_VIEW_DESC cube_srv_desc = {0};
    cube_srv_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    cube_srv_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBEARRAY;
    cube_srv_desc.TextureCubeArray.MostDetailedMip = 0;
    cube_srv_desc.TextureCubeArray.MipLevels = 1;
    cube_srv_desc.TextureCubeArray.First2DArrayFace = 0;
    cube_srv_desc.TextureCubeArray.NumCubes = 2;
    ID3D11ShaderResourceView *cube_srv = NULL;
    hr = ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource *)cube_tex, &cube_srv_desc, &cube_srv);
    ok(SUCCEEDED(hr) && mock->last_srv_num_cubes == 2,
            "CreateShaderResourceView(CubeArray) failed: hr=0x%08lx cubes=%u\n",
            (ULONG)hr, mock->last_srv_num_cubes);

    test_bufferex_srv(device, mock);
    test_pipeline_stats_query(device, ctx, mock);

    ID3D11ShaderResourceView_Release(cube_srv);
    ID3D11Texture2D_Release(cube_tex);
    ID3D11BlendState_Release(blend);
    ID3D11DeviceContext_Release(ctx);
    ID3D11Device_Release(device);
    ok(mock->destroy_device_calls == 1
            && mock->close_adapter_calls == mock->open_adapter_calls + mock->open_adapter10_calls,
            "10.1 teardown mismatch: destroy=%u close=%u open10_2=%u open10=%u\n",
            mock->destroy_device_calls, mock->close_adapter_calls,
            mock->open_adapter_calls, mock->open_adapter10_calls);
}

START_TEST(d3d10_ddi)
{
    WCHAR dll_path[MAX_PATH];
    HMODULE mock_mod;
    PFN_MOCK_UMD_GET_STATE get_state;
    MOCK_UMD_STATE *mock;

    ok(extract_mock_dll(dll_path), "failed to extract embedded d3d10_ddi_mock.dll\n");
    mock_mod = LoadLibraryW(dll_path);
    ok(mock_mod != NULL, "LoadLibraryW(%s) failed: %lu\n", wine_dbgstr_w(dll_path), GetLastError());
    if (!mock_mod)
    {
        DeleteFileW(dll_path);
        return;
    }

    get_state = (PFN_MOCK_UMD_GET_STATE)GetProcAddress(mock_mod, "MockUmdGetState");
    ok(get_state != NULL, "MockUmdGetState export missing\n");
    ok(GetProcAddress(mock_mod, "OpenAdapter10_2") != NULL, "OpenAdapter10_2 export missing\n");
    ok(GetProcAddress(mock_mod, "OpenAdapter10") != NULL, "OpenAdapter10 export missing\n");
    ok(GetProcAddress(mock_mod, "D3DKMTCreateDevice") != NULL, "D3DKMTCreateDevice export missing\n");
    if (get_state)
    {
        mock = get_state();
        test_software_adapter_contract(mock_mod);
        test_ddi10_0_only_umd(mock_mod, mock);
        test_ddi10_1_only_umd(mock_mod, mock);
    }

    FreeLibrary(mock_mod);
    DeleteFileW(dll_path);
}
