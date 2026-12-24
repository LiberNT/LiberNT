/*
 * PROJECT:     LiberNT DirectDraw
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     D3D11/DXGI presenter (incl. 8bpp palette LUT shader) and IDirectDraw* implementation
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include "ddraw_private.h"
#include <assert.h>
#include <vector>

static const char g_ddraw_vs_src[] =
    "cbuffer UvRect : register(b0) { float4 uv_rect; };\n"
    "struct VSOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; };\n"
    "VSOut main(uint id : SV_VertexID) {\n"
    "  VSOut o;\n"
    "  float2 p = float2((id == 1) ? 3.0 : -1.0, (id == 2) ? -3.0 : 1.0);\n"
    "  float2 t = float2((id == 1) ? 2.0 : 0.0, (id == 2) ? 2.0 : 0.0);\n"
    "  o.pos = float4(p, 0.0, 1.0);\n"
    "  o.uv = lerp(uv_rect.xy, uv_rect.zw, t);\n"
    "  return o;\n"
    "}\n";

static const char g_ddraw_ps_bgra_src[] =
    "Texture2D srcTex : register(t0);\n"
    "SamplerState smp : register(s0);\n"
    "float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target {\n"
    "  float4 c = srcTex.Sample(smp, uv);\n"
    "  return float4(c.rgb, 1.0);\n"
    "}\n";

static const char g_ddraw_ps_pal8_src[] =
    "Texture2D<float> idxTex : register(t0);\n"
    "Texture1D<float4> palTex : register(t1);\n"
    "SamplerState smp : register(s0);\n"
    "float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target {\n"
    "  int idx = (int)(idxTex.Sample(smp, uv) * 255.0 + 0.5);\n"
    "  float4 c = palTex.Load(int2(clamp(idx, 0, 255), 0));\n"
    "  return float4(c.rgb, 1.0);\n"
    "}\n";

DDrawPresenter::DDrawPresenter()
    : m_device(NULL), m_ctx(NULL), m_swapchain(NULL), m_rtv(NULL),
      m_swap_hwnd(NULL), m_swap_w(0), m_swap_h(0),
      m_vs(NULL), m_ps_bgra(NULL), m_ps_pal8(NULL), m_sampler(NULL), m_cb(NULL),
      m_upload_tex(NULL), m_upload_srv(NULL), m_tex_w(0), m_tex_h(0), m_tex_indexed(false),
      m_pal_tex(NULL), m_pal_srv(NULL), m_pal_gen(0), m_pal_ptr(NULL),
      m_convert_buf(NULL), m_convert_cap(0)
{
}

DDrawPresenter::~DDrawPresenter()
{
    ReleaseAll();
}

void DDrawPresenter::ReleaseAll()
{
    if (m_pal_srv) { m_pal_srv->Release(); m_pal_srv = NULL; }
    if (m_pal_tex) { m_pal_tex->Release(); m_pal_tex = NULL; }
    if (m_upload_srv) { m_upload_srv->Release(); m_upload_srv = NULL; }
    if (m_upload_tex) { m_upload_tex->Release(); m_upload_tex = NULL; }
    if (m_cb) { m_cb->Release(); m_cb = NULL; }
    if (m_sampler) { m_sampler->Release(); m_sampler = NULL; }
    if (m_ps_pal8) { m_ps_pal8->Release(); m_ps_pal8 = NULL; }
    if (m_ps_bgra) { m_ps_bgra->Release(); m_ps_bgra = NULL; }
    if (m_vs) { m_vs->Release(); m_vs = NULL; }
    if (m_rtv) { m_rtv->Release(); m_rtv = NULL; }
    if (m_swapchain) { m_swapchain->Release(); m_swapchain = NULL; }
    if (m_ctx) { m_ctx->Release(); m_ctx = NULL; }
    if (m_device) { m_device->Release(); m_device = NULL; }
    free(m_convert_buf);
    m_convert_buf = NULL;
    m_convert_cap = 0;
    m_swap_hwnd = NULL;
    m_swap_w = m_swap_h = 0;
    m_tex_w = m_tex_h = 0;
}

bool DDrawPresenter::EnsureDevice(IDXGIAdapter1 *adapter)
{
    if (m_device) return true;
    static const D3D_FEATURE_LEVEL levels[] = {
        D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0
    };
    D3D_DRIVER_TYPE dt = adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE;
    HRESULT hr = D3D11CreateDevice(adapter, dt, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                   levels, 3, D3D11_SDK_VERSION, &m_device, NULL, &m_ctx);
    if (FAILED(hr) && adapter)
    {
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                               levels, 3, D3D11_SDK_VERSION, &m_device, NULL, &m_ctx);
    }
    if (FAILED(hr) || !m_device || !m_ctx) return false;
    return CompileShaders();
}

bool DDrawPresenter::CompileShaders()
{
    ID3DBlob *vsb = NULL, *ps1 = NULL, *ps2 = NULL;
    HRESULT hr = D3DCompile(g_ddraw_vs_src, sizeof(g_ddraw_vs_src) - 1, "ddraw_vs", NULL, NULL,
                            "main", "vs_4_0", 0, 0, &vsb, NULL);
    if (FAILED(hr) || !vsb) return false;
    hr = m_device->CreateVertexShader(vsb->GetBufferPointer(), vsb->GetBufferSize(), NULL, &m_vs);
    vsb->Release();
    if (FAILED(hr)) return false;

    hr = D3DCompile(g_ddraw_ps_bgra_src, sizeof(g_ddraw_ps_bgra_src) - 1, "ddraw_ps_bgra", NULL, NULL,
                    "main", "ps_4_0", 0, 0, &ps1, NULL);
    if (FAILED(hr) || !ps1) return false;
    hr = m_device->CreatePixelShader(ps1->GetBufferPointer(), ps1->GetBufferSize(), NULL, &m_ps_bgra);
    ps1->Release();
    if (FAILED(hr)) return false;

    hr = D3DCompile(g_ddraw_ps_pal8_src, sizeof(g_ddraw_ps_pal8_src) - 1, "ddraw_ps_pal8", NULL, NULL,
                    "main", "ps_4_0", 0, 0, &ps2, NULL);
    if (FAILED(hr) || !ps2) return false;
    hr = m_device->CreatePixelShader(ps2->GetBufferPointer(), ps2->GetBufferSize(), NULL, &m_ps_pal8);
    ps2->Release();
    if (FAILED(hr)) return false;

    D3D11_SAMPLER_DESC sd = {};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(m_device->CreateSamplerState(&sd, &m_sampler))) return false;

    D3D11_BUFFER_DESC bd = {};
    bd.ByteWidth = 16;
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if (FAILED(m_device->CreateBuffer(&bd, NULL, &m_cb))) return false;

    D3D11_TEXTURE1D_DESC pd = {};
    pd.Width = 256;
    pd.MipLevels = 1;
    pd.ArraySize = 1;
    pd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    pd.Usage = D3D11_USAGE_DEFAULT;
    pd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    if (SUCCEEDED(m_device->CreateTexture1D(&pd, NULL, &m_pal_tex)))
        m_device->CreateShaderResourceView(m_pal_tex, NULL, &m_pal_srv);
    return true;
}

bool DDrawPresenter::EnsureSwapChain(HWND hwnd, UINT width, UINT height)
{
    if (!hwnd || !IsWindow(hwnd) || width == 0 || height == 0) return false;
    if (m_swapchain && m_swap_hwnd == hwnd && m_swap_w == width && m_swap_h == height && m_rtv)
        return true;

    if (m_rtv) { m_rtv->Release(); m_rtv = NULL; }
    if (m_swapchain && m_swap_hwnd == hwnd)
    {
        if (SUCCEEDED(m_swapchain->ResizeBuffers(0, width, height, DXGI_FORMAT_B8G8R8A8_UNORM, 0)))
        {
            ID3D11Texture2D *bb = NULL;
            if (SUCCEEDED(m_swapchain->GetBuffer(0, IID_ID3D11Texture2D, (void **)&bb)))
            {
                m_device->CreateRenderTargetView(bb, NULL, &m_rtv);
                bb->Release();
            }
            if (m_rtv) { m_swap_w = width; m_swap_h = height; return true; }
        }
    }

    if (m_swapchain) { m_swapchain->Release(); m_swapchain = NULL; }
    IDXGIDevice *dxgi_dev = NULL;
    IDXGIAdapter *dxgi_adp = NULL;
    IDXGIFactory *dxgi_fac = NULL;
    if (FAILED(m_device->QueryInterface(IID_IDXGIDevice, (void **)&dxgi_dev))) return false;
    HRESULT hr = dxgi_dev->GetAdapter(&dxgi_adp);
    dxgi_dev->Release();
    if (FAILED(hr) || !dxgi_adp) return false;
    hr = dxgi_adp->GetParent(IID_IDXGIFactory, (void **)&dxgi_fac);
    dxgi_adp->Release();
    if (FAILED(hr) || !dxgi_fac) return false;

    DXGI_SWAP_CHAIN_DESC scd = {};
    scd.BufferDesc.Width = width;
    scd.BufferDesc.Height = height;
    scd.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    scd.SampleDesc.Count = 1;
    scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scd.BufferCount = 2;
    scd.OutputWindow = hwnd;
    scd.Windowed = TRUE;
    scd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    hr = dxgi_fac->CreateSwapChain(m_device, &scd, &m_swapchain);
    dxgi_fac->Release();
    if (FAILED(hr) || !m_swapchain) return false;

    ID3D11Texture2D *bb = NULL;
    if (SUCCEEDED(m_swapchain->GetBuffer(0, IID_ID3D11Texture2D, (void **)&bb)))
    {
        m_device->CreateRenderTargetView(bb, NULL, &m_rtv);
        bb->Release();
    }
    if (!m_rtv)
    {
        m_swapchain->Release();
        m_swapchain = NULL;
        return false;
    }
    m_swap_hwnd = hwnd;
    m_swap_w = width;
    m_swap_h = height;
    return true;
}

bool DDrawPresenter::EnsureUploadTexture(UINT width, UINT height, bool indexed8)
{
    if (m_upload_tex && m_upload_srv && m_tex_w == width && m_tex_h == height && m_tex_indexed == indexed8)
        return true;
    if (m_upload_srv) { m_upload_srv->Release(); m_upload_srv = NULL; }
    if (m_upload_tex) { m_upload_tex->Release(); m_upload_tex = NULL; }

    D3D11_TEXTURE2D_DESC td = {};
    td.Width = width;
    td.Height = height;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = indexed8 ? DXGI_FORMAT_R8_UNORM : DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(m_device->CreateTexture2D(&td, NULL, &m_upload_tex))) return false;
    if (FAILED(m_device->CreateShaderResourceView(m_upload_tex, NULL, &m_upload_srv)))
    {
        m_upload_tex->Release();
        m_upload_tex = NULL;
        return false;
    }
    m_tex_w = width;
    m_tex_h = height;
    m_tex_indexed = indexed8;
    return true;
}

void DDrawPresenter::UpdatePaletteLUT(const DDrawPalette *palette)
{
    if (!m_pal_tex) return;
    UINT gen = palette ? palette->Generation() : 0;
    if (m_pal_ptr == palette && m_pal_gen == gen && gen != 0) return;
    uint32_t lut[256];
    for (UINT i = 0; i < 256; ++i)
    {
        if (palette)
        {
            const PALETTEENTRY &e = palette->Entries()[i];
            lut[i] = 0xFF000000u | ((uint32_t)e.peBlue << 16) | ((uint32_t)e.peGreen << 8) | (uint32_t)e.peRed;
        }
        else
        {
            lut[i] = 0xFF000000u | (i << 16) | (i << 8) | i;
        }
    }
    m_ctx->UpdateSubresource(m_pal_tex, 0, NULL, lut, sizeof(lut), 0);
    m_pal_ptr = palette;
    m_pal_gen = gen;
}

bool DDrawPresenter::PresentSurface(HWND hwnd,
                                    const uint8_t *pixels,
                                    UINT width,
                                    UINT height,
                                    UINT pitch,
                                    const DDPIXELFORMAT &pf,
                                    const DDrawPalette *palette,
                                    const RECT *src_rect,
                                    const RECT *dst_client_rect)
{
    if (!m_device || !m_ctx || !pixels || width == 0 || height == 0 || !hwnd || !IsWindow(hwnd))
        return false;

    RECT crc;
    if (!GetClientRect(hwnd, &crc)) return false;
    UINT cw = (UINT)(crc.right - crc.left);
    UINT ch = (UINT)(crc.bottom - crc.top);
    if (cw == 0 || ch == 0) return false;
    if (!EnsureSwapChain(hwnd, cw, ch)) return false;

    bool indexed8 = (pf.dwRGBBitCount == 8);
    if (!EnsureUploadTexture(width, height, indexed8)) return false;

    if (indexed8)
    {
        m_ctx->UpdateSubresource(m_upload_tex, 0, NULL, pixels, pitch, 0);
        UpdatePaletteLUT(palette);
    }
    else if (pf.dwRGBBitCount == 32 && pf.dwRBitMask == 0x00FF0000u && pf.dwGBitMask == 0x0000FF00u && pf.dwBBitMask == 0x000000FFu)
    {
        m_ctx->UpdateSubresource(m_upload_tex, 0, NULL, pixels, pitch, 0);
    }
    else
    {
        size_t need = (size_t)width * (size_t)height * 4;
        if (m_convert_cap < need)
        {
            uint8_t *nb = (uint8_t *)realloc(m_convert_buf, need);
            if (!nb) return false;
            m_convert_buf = nb;
            m_convert_cap = need;
        }
        UINT bytes_pp = (pf.dwRGBBitCount + 7) / 8;
        for (UINT y = 0; y < height; ++y)
        {
            const uint8_t *srow = pixels + y * pitch;
            uint32_t *drow = (uint32_t *)(m_convert_buf + y * width * 4);
            for (UINT x = 0; x < width; ++x)
            {
                DWORD raw = 0;
                memcpy(&raw, srow + x * bytes_pp, bytes_pp);
                drow[x] = DDrawPixelToBGRA(raw, pf, palette);
            }
        }
        m_ctx->UpdateSubresource(m_upload_tex, 0, NULL, m_convert_buf, width * 4, 0);
    }

    float uv[4] = { 0.0f, 0.0f, 1.0f, 1.0f };
    if (src_rect)
    {
        uv[0] = (float)src_rect->left / (float)width;
        uv[1] = (float)src_rect->top / (float)height;
        uv[2] = (float)src_rect->right / (float)width;
        uv[3] = (float)src_rect->bottom / (float)height;
    }
    m_ctx->UpdateSubresource(m_cb, 0, NULL, uv, 0, 0);

    D3D11_VIEWPORT vp = {};
    if (dst_client_rect)
    {
        vp.TopLeftX = (float)dst_client_rect->left;
        vp.TopLeftY = (float)dst_client_rect->top;
        vp.Width = (float)(dst_client_rect->right - dst_client_rect->left);
        vp.Height = (float)(dst_client_rect->bottom - dst_client_rect->top);
    }
    else
    {
        vp.Width = (float)cw;
        vp.Height = (float)ch;
    }
    vp.MaxDepth = 1.0f;

    m_ctx->OMSetRenderTargets(1, &m_rtv, NULL);
    m_ctx->RSSetViewports(1, &vp);
    m_ctx->IASetInputLayout(NULL);
    m_ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_ctx->VSSetShader(m_vs, NULL, 0);
    m_ctx->VSSetConstantBuffers(0, 1, &m_cb);
    m_ctx->PSSetShader(indexed8 ? m_ps_pal8 : m_ps_bgra, NULL, 0);
    m_ctx->PSSetSamplers(0, 1, &m_sampler);
    ID3D11ShaderResourceView *srvs[2] = { m_upload_srv, indexed8 ? m_pal_srv : NULL };
    m_ctx->PSSetShaderResources(0, 2, srvs);
    m_ctx->Draw(3, 0);

    ID3D11ShaderResourceView *null_srvs[2] = { NULL, NULL };
    m_ctx->PSSetShaderResources(0, 2, null_srvs);
    m_swapchain->Present(0, 0);
    return true;
}

DDrawInstance::DDrawInstance()
    : m_ref(1), m_initialized(false), m_factory(NULL), m_adapter(NULL),
      m_coop_hwnd(NULL), m_coop_flags(0), m_mode_w(1024), m_mode_h(768),
      m_mode_bpp(32), m_mode_refresh(60), m_mode_changed(false),
      m_primary(NULL), m_surfaces(NULL), m_surface_count(0), m_surface_cap(0)
{
    memset(&m_adapter_desc, 0, sizeof(m_adapter_desc));
    m_v1.p = this;
    m_v2.p = this;
    m_v4.p = this;
    m_v7.p = this;
    m_d3d7.p = this;
    m_legacy1.p = this;
    m_legacy2.p = this;
    m_legacy3.p = this;
    InterlockedIncrement(&g_ddraw_module_refs);
    RefreshDesktopMode();
    m_metrics_w = GetSystemMetrics(SM_CXSCREEN);
    m_metrics_h = GetSystemMetrics(SM_CYSCREEN);
}

DDrawInstance::~DDrawInstance()
{
    Retire();
    m_presenter.ReleaseAll();
    ReleaseEngine();
    free(m_surfaces);
    m_surfaces = NULL;
    if (m_adapter) { m_adapter->Release(); m_adapter = NULL; }
    if (m_factory) { m_factory->Release(); m_factory = NULL; }
    if (m_display_adapter)
    {
        D3DKMT_CLOSEADAPTER close = { (D3DKMT_HANDLE)m_display_adapter };
        D3DKMTCloseAdapter(&close);
    }
    InterlockedDecrement(&g_ddraw_module_refs);
}

void DDrawInstance::RefreshDesktopMode()
{
    DEVMODEW dm = {};
    dm.dmSize = sizeof(dm);
    if (EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &dm))
    {
        if (dm.dmPelsWidth > 0) m_mode_w = dm.dmPelsWidth;
        if (dm.dmPelsHeight > 0) m_mode_h = dm.dmPelsHeight;
        if (dm.dmBitsPerPel > 0) m_mode_bpp = dm.dmBitsPerPel;
        if (dm.dmDisplayFrequency > 0) m_mode_refresh = dm.dmDisplayFrequency;
    }
}

HRESULT DDrawInstance::InitializeCore(GUID *guid)
{
    if (m_initialized) return DDERR_ALREADYINITIALIZED;
    m_initialized = true;
    m_emulation = guid == reinterpret_cast<GUID *>(DDCREATE_EMULATIONONLY);
    m_hardware = guid == reinterpret_cast<GUID *>(DDCREATE_HARDWAREONLY);
    if (SUCCEEDED(CreateDXGIFactory1(IID_IDXGIFactory1, (void **)&m_factory)) && m_factory)
    {
        if (SUCCEEDED(m_factory->EnumAdapters1(0, &m_adapter)) && m_adapter)
            m_adapter->GetDesc1(&m_adapter_desc);
    }
    RefreshDesktopMode();
    return DD_OK;
}

ULONG DDrawInstance::AddRefCore()
{
    return (ULONG)InterlockedIncrement(&m_ref);
}

ULONG DDrawInstance::ReleaseCore()
{
    LONG r = InterlockedDecrement(&m_ref);
    if (r == 0) delete this;
    return (ULONG)r;
}

ULONG DDrawInstance::AddRefFace(DDrawFace face)
{
    bool first;
    ULONG count = m_faces.Add(face, &first);
    if (first) AddRefCore();
    return count;
}

ULONG DDrawInstance::ReleaseFace(DDrawFace face)
{
    bool last;
    ULONG count = m_faces.Drop(face, &last);
    if (last)
    {
        Retire();
        ReleaseCore();
    }
    return count;
}

HRESULT DDrawInstance::QueryInterfaceCore(REFIID riid, LPVOID *ppv)
{
    if (!ppv || DDrawIsNullIid(riid)) return DDERR_INVALIDPARAMS;
    DDrawFace face = DDRAW_FACE_V1;
    *ppv = NULL;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectDraw)) *ppv = AsV1();
    else if (IsEqualGUID(riid, IID_IDirectDraw2)) { *ppv = AsV2(); face = DDRAW_FACE_V2; }
    else if (IsEqualGUID(riid, IID_IDirectDraw4)) { *ppv = AsV4(); face = DDRAW_FACE_V4; }
    else if (IsEqualGUID(riid, IID_IDirectDraw7)) { *ppv = AsV7(); face = DDRAW_FACE_V7; }
    else if (m_created_ex)
    {
        if (!IsEqualGUID(riid, IID_IDirect3D7)) return E_NOINTERFACE;
        *ppv = AsD3D7();
        face = DDRAW_FACE_V7;
    }
    else if (IsEqualGUID(riid, IID_IDirect3D)) *ppv = AsLegacy1();
    else if (IsEqualGUID(riid, IID_IDirect3D2)) *ppv = AsLegacy2();
    else if (IsEqualGUID(riid, IID_IDirect3D3)) *ppv = AsLegacy3();
    else return E_NOINTERFACE;
    AddRefFace(face);
    return S_OK;
}

void DDrawInstance::RegisterSurface(DDrawSurface *s)
{
    if (m_surface_count == m_surface_cap)
    {
        UINT nc = m_surface_cap ? m_surface_cap * 2 : 8;
        DDrawSurface **ns = (DDrawSurface **)realloc(m_surfaces, nc * sizeof(DDrawSurface *));
        if (!ns) return;
        m_surfaces = ns;
        m_surface_cap = nc;
    }
    m_surfaces[m_surface_count++] = s;
    if (s->IsPrimary()) m_primary = s;
}

void DDrawInstance::UnregisterSurface(DDrawSurface *s)
{
    if (m_primary == s) m_primary = NULL;
    for (UINT i = 0; i < m_surface_count; ++i)
    {
        if (m_surfaces[i] == s)
        {
            for (UINT j = i + 1; j < m_surface_count; ++j) m_surfaces[j - 1] = m_surfaces[j];
            --m_surface_count;
            break;
        }
    }
}

HRESULT DDrawInstance::CreateClipperCore(DWORD flags, LPDIRECTDRAWCLIPPER *out, IUnknown *outer)
{
    if (outer) return CLASS_E_NOAGGREGATION;
    if (flags != 0 || !out) return DDERR_INVALIDPARAMS;
    DDrawClipper *c = new DDrawClipper();
    if (!c) return E_OUTOFMEMORY;
    *out = c;
    return DD_OK;
}

HRESULT DDrawInstance::CreatePaletteCore(DWORD flags, LPPALETTEENTRY entries, LPDIRECTDRAWPALETTE *out, IUnknown *outer,
                                         DDrawFace version)
{
    if (outer) return CLASS_E_NOAGGREGATION;
    if (!m_coop_flags) return DDERR_NOCOOPERATIVELEVELSET;
    if (!out || !entries) return DDERR_INVALIDPARAMS;
    DDrawPalette *pal = new DDrawPalette();
    if (!pal) return E_OUTOFMEMORY;
    HRESULT hr = pal->Init(flags, entries);
    if (FAILED(hr))
    {
        pal->Release();
        return hr;
    }
    if (version == DDRAW_FACE_V4 || version == DDRAW_FACE_V7) pal->HoldOwner(this, version);
    *out = pal;
    return DD_OK;
}

static HRESULT CheckSurfaceDesc(const DDSURFACEDESC2 &desc, DDrawFace version, bool exclusive)
{
    const DWORD caps = desc.ddsCaps.dwCaps, caps2 = desc.ddsCaps.dwCaps2;
    const DWORD managed = caps2 & (DDSCAPS2_TEXTUREMANAGE | DDSCAPS2_D3DTEXTUREMANAGE);
    const bool cube = (caps2 & DDSCAPS2_CUBEMAP) != 0;

    if ((caps & DDSCAPS_COMPLEX) && !(caps & (DDSCAPS_FLIP | DDSCAPS_MIPMAP)) && !cube) return DDERR_INVALIDCAPS;
    if ((desc.dwFlags & DDSD_MIPMAPCOUNT) && !(caps & DDSCAPS_COMPLEX)) return DDERR_INVALIDCAPS;
    if ((caps & DDSCAPS_COMPLEX) && (caps & DDSCAPS_MIPMAP) && (caps & DDSCAPS_TEXTURE) &&
        (desc.dwFlags & DDSD_MIPMAPCOUNT) && !desc.dwMipMapCount)
        return DDERR_INVALIDPARAMS;
    if (caps & DDSCAPS_FLIP)
    {
        if (!(desc.dwFlags & DDSD_BACKBUFFERCOUNT) || !desc.dwBackBufferCount) return DDERR_INVALIDCAPS;
        if (!(caps & DDSCAPS_COMPLEX)) return DDERR_INVALIDCAPS;
        if (cube) return DDERR_INVALIDPARAMS;
    }
    else if (desc.dwFlags & DDSD_BACKBUFFERCOUNT) return cube ? DDERR_INVALIDPARAMS : DDERR_INVALIDCAPS;
    if (caps & DDSCAPS_PRIMARYSURFACE)
    {
        if (caps & (DDSCAPS_TEXTURE | DDSCAPS_BACKBUFFER)) return DDERR_INVALIDCAPS;
        if ((caps & DDSCAPS_FLIP) && (caps & DDSCAPS_FRONTBUFFER)) return DDERR_INVALIDCAPS;
        if ((caps & DDSCAPS_COMPLEX) && !(caps & DDSCAPS_FLIP)) return DDERR_INVALIDCAPS;
        if ((caps & DDSCAPS_FLIP) && !exclusive) return DDERR_NOEXCLUSIVEMODE;
    }
    if (version != DDRAW_FACE_V1 && (caps & (DDSCAPS_BACKBUFFER | DDSCAPS_FRONTBUFFER))) return DDERR_INVALIDCAPS;
    if ((caps & DDSCAPS_VIDEOMEMORY) && (caps & DDSCAPS_SYSTEMMEMORY)) return DDERR_INVALIDCAPS;
    if ((caps & (DDSCAPS_ALLOCONLOAD | DDSCAPS_MIPMAP)) && !(caps & DDSCAPS_TEXTURE)) return DDERR_INVALIDCAPS;
    if ((caps2 & DDSCAPS2_CUBEMAP_ALLFACES) && !cube) return DDERR_INVALIDCAPS;
    if (cube && !(caps2 & DDSCAPS2_CUBEMAP_ALLFACES)) return DDERR_INVALIDPARAMS;
    if (managed && (!(caps & DDSCAPS_TEXTURE) || (caps & (DDSCAPS_VIDEOMEMORY | DDSCAPS_SYSTEMMEMORY))))
        return DDERR_INVALIDCAPS;
    if ((caps & DDSCAPS_WRITEONLY) && !managed) return DDERR_INVALIDCAPS;
    if ((caps & DDSCAPS_OVERLAY) && (caps & DDSCAPS_SYSTEMMEMORY)) return DDERR_NOOVERLAYHW;
    if (desc.dwFlags & DDSD_LPSURFACE)
    {
        if (!(caps & DDSCAPS_SYSTEMMEMORY)) return DDERR_INVALIDCAPS;
        if (version != DDRAW_FACE_V4 && version != DDRAW_FACE_V7) return DDERR_INVALIDPARAMS;
        if (!desc.lpSurface) return DDERR_INVALIDPARAMS;
        if (caps & DDSCAPS_COMPLEX) return DDERR_INVALIDCAPS;
        if (DDrawBlockBytes(desc.ddpfPixelFormat))
        {
            const DWORD size = DDrawRowBytes(desc.ddpfPixelFormat, desc.dwWidth) *
                               DDrawRowCount(desc.ddpfPixelFormat, desc.dwHeight);
            const bool pitch = (desc.dwFlags & DDSD_PITCH) != 0;
            if (version != DDRAW_FACE_V4 && pitch) return DDERR_INVALIDPARAMS;
            if (!pitch && (!(desc.dwFlags & DDSD_LINEARSIZE) || desc.dwLinearSize < size)) return DDERR_INVALIDPARAMS;
        }
        else if (!(desc.dwFlags & DDSD_PITCH) || (desc.lPitch & 3) ||
                 desc.lPitch < (LONG)DDrawRowBytes(desc.ddpfPixelFormat, desc.dwWidth))
            return DDERR_INVALIDPARAMS;
    }
    auto range = [&](DWORD flag, const DDCOLORKEY &key)
    {
        return (desc.dwFlags & flag) && key.dwColorSpaceLowValue != key.dwColorSpaceHighValue;
    };
    if (range(DDSD_CKDESTOVERLAY, desc.ddckCKDestOverlay) || range(DDSD_CKDESTBLT, desc.ddckCKDestBlt) ||
        range(DDSD_CKSRCOVERLAY, desc.ddckCKSrcOverlay) || range(DDSD_CKSRCBLT, desc.ddckCKSrcBlt))
        return DDERR_NOCOLORKEYHW;
    return DD_OK;
}

HRESULT DDrawInstance::CheckCompressed(const DDSURFACEDESC2 &desc, bool indexed_textures)
{
    const DDPIXELFORMAT &pf = desc.ddpfPixelFormat;
    const DWORD masks = pf.dwRBitMask | pf.dwGBitMask | pf.dwBBitMask;
    if ((pf.dwFlags & DDPF_RGB) && pf.dwRGBBitCount == 32 && masks && masks != 0xffffffu) return DDERR_INVALIDPIXELFORMAT;
    const DWORD video_texture = DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY;
    if (!indexed_textures && (pf.dwFlags & DDPF_PALETTEINDEXED8) && (desc.ddsCaps.dwCaps & video_texture) == video_texture)
        return DDERR_INVALIDPIXELFORMAT;
    if (pf.dwFlags & (DDPF_BUMPDUDV | DDPF_LUMINANCE | DDPF_ALPHA))
        return (desc.ddsCaps.dwCaps & DDSCAPS_TEXTURE) && SupportsTexture(pf) ? DD_OK : DDERR_INVALIDPIXELFORMAT;
    if (!(pf.dwFlags & DDPF_FOURCC)) return DD_OK;
    if (!DDrawBlockBytes(pf)) return DDERR_INVALIDPIXELFORMAT;
    if (!(desc.ddsCaps.dwCaps & DDSCAPS_TEXTURE) && (desc.ddsCaps.dwCaps & DDSCAPS_SYSTEMMEMORY))
        return DDERR_INVALIDPIXELFORMAT;
    if ((desc.dwWidth | desc.dwHeight) & 3) return DDERR_INVALIDPARAMS;
    if ((desc.ddsCaps.dwCaps & DDSCAPS_SYSTEMMEMORY) || SupportsTexture(pf)) return DD_OK;
    return DDERR_INVALIDPARAMS;
}

HRESULT DDrawInstance::CreateMipLevels(DDrawSurface *top, DDSURFACEDESC2 desc, DWORD levels, DDrawFace version)
{
    DDrawSurface *prev = top;
    desc.dwFlags &= ~(DDSD_CKSRCBLT | DDSD_CKDESTBLT | DDSD_CKSRCOVERLAY | DDSD_CKDESTOVERLAY);
    desc.dwFlags |= DDSD_MIPMAPCOUNT;
    desc.ddsCaps.dwCaps2 |= DDSCAPS2_MIPMAPSUBLEVEL;
    for (DWORD i = 1; i < levels; ++i)
    {
        if (desc.dwWidth > 1) desc.dwWidth /= 2;
        if (desc.dwHeight > 1) desc.dwHeight /= 2;
        desc.dwMipMapCount = levels - i;
        DDrawSurface *mip = new DDrawSurface(this, desc, version, top);
        HRESULT hr = mip->AllocateBuffer() ? prev->AttachChild(mip) : E_OUTOFMEMORY;
        mip->ReleaseCore();
        if (FAILED(hr)) return hr;
        prev = mip;
    }
    return DD_OK;
}

HRESULT DDrawInstance::CreateSurfaceCore(const DDSURFACEDESC2 *in_desc, DDrawSurface **out, IUnknown *outer,
                                         DDrawFace version)
{
    if (outer) return CLASS_E_NOAGGREGATION;
    if (!in_desc || !out) return DDERR_INVALIDPARAMS;
    if (!m_coop_flags) return DDERR_NOCOOPERATIVELEVELSET;

    DDSURFACEDESC2 desc = *in_desc;
    desc.dwSize = sizeof(desc);
    if (!(desc.dwFlags & DDSD_BACKBUFFERCOUNT)) desc.dwBackBufferCount = 0;
    DWORD caps = desc.ddsCaps.dwCaps;

    /* Only the devices before DirectDraw 4 take indexed textures */
    const bool indexed_textures = version == DDRAW_FACE_V1 || version == DDRAW_FACE_V2;

    UpdateLost();
    HRESULT hr = CheckSurfaceDesc(desc, version, (m_coop_flags & DDSCL_EXCLUSIVE) != 0);
    if (FAILED(hr)) return hr;

    if (caps & DDSCAPS_PRIMARYSURFACE)
    {
        if ((desc.dwFlags & (DDSD_WIDTH | DDSD_HEIGHT)) && !(caps & DDSCAPS_OFFSCREENPLAIN))
            return DDERR_INVALIDPARAMS;
        desc.dwWidth = m_mode_w;
        desc.dwHeight = m_mode_h;
        desc.dwFlags |= DDSD_WIDTH | DDSD_HEIGHT;
        desc.ddsCaps.dwCaps |= DDSCAPS_VISIBLE;
        DDrawFillPixelFormat(&desc.ddpfPixelFormat, m_mode_bpp);
    }
    else
    {
        if (!(desc.dwFlags & DDSD_WIDTH) || !(desc.dwFlags & DDSD_HEIGHT) || desc.dwWidth == 0 || desc.dwHeight == 0)
            return DDERR_INVALIDPARAMS;
        if (desc.dwFlags & DDSD_PIXELFORMAT)
        {
            hr = CheckCompressed(desc, indexed_textures);
            if (FAILED(hr)) return hr;
            const DWORD depth = desc.ddpfPixelFormat.dwZBufferBitDepth;
            if ((desc.ddpfPixelFormat.dwFlags & DDPF_ZBUFFER) && depth != 16 && (depth != 24 || m_emulation) && depth != 32)
                return DDERR_INVALIDPIXELFORMAT;
        }
        if (!(desc.dwFlags & DDSD_PIXELFORMAT) ||
            (!DDrawBlockBytes(desc.ddpfPixelFormat) && desc.ddpfPixelFormat.dwRGBBitCount == 0))
            DDrawFillPixelFormat(&desc.ddpfPixelFormat, m_mode_bpp);
    }
    desc.dwFlags |= DDSD_PIXELFORMAT | DDSD_CAPS;
    if (caps & DDSCAPS_FLIP) desc.ddsCaps.dwCaps |= DDSCAPS_FRONTBUFFER;
    if (desc.ddsCaps.dwCaps2 & (DDSCAPS2_TEXTUREMANAGE | DDSCAPS2_D3DTEXTUREMANAGE))
        desc.ddsCaps.dwCaps |= DDSCAPS_SYSTEMMEMORY;
    else if (!indexed_textures && (caps & DDSCAPS_TEXTURE) && (desc.ddpfPixelFormat.dwFlags & DDPF_PALETTEINDEXED8))
        desc.ddsCaps.dwCaps |= DDSCAPS_SYSTEMMEMORY;
    else if (m_emulation && (caps & DDSCAPS_ZBUFFER))
        desc.ddsCaps.dwCaps |= DDSCAPS_SYSTEMMEMORY;
    else if (!(caps & DDSCAPS_SYSTEMMEMORY))
        desc.ddsCaps.dwCaps |= DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM;
    caps = desc.ddsCaps.dwCaps;
    if (desc.ddsCaps.dwCaps2 & DDSCAPS2_CUBEMAP)
        desc.ddsCaps.dwCaps2 = (desc.ddsCaps.dwCaps2 & ~DDSCAPS2_CUBEMAP_ALLFACES) | DDSCAPS2_CUBEMAP_POSITIVEX;

    const DWORD key_flags = DDSD_CKSRCBLT | DDSD_CKDESTBLT | DDSD_CKSRCOVERLAY | DDSD_CKDESTOVERLAY;
    DDrawSurface *surf = new DDrawSurface(this, desc, version, NULL);
    if (!surf) return E_OUTOFMEMORY;
    surf->CopyColorKeys(desc, DDCKEY_SRCBLT | DDCKEY_DESTBLT | DDCKEY_SRCOVERLAY | DDCKEY_DESTOVERLAY);
    if (!surf->AllocateBuffer())
    {
        surf->ReleaseCore();
        return E_OUTOFMEMORY;
    }

    if ((caps & (DDSCAPS_COMPLEX | DDSCAPS_FLIP)) == (DDSCAPS_COMPLEX | DDSCAPS_FLIP) &&
        (desc.dwFlags & DDSD_BACKBUFFERCOUNT) && desc.dwBackBufferCount > 0)
    {
        DWORD n = desc.dwBackBufferCount;
        DDrawSurface *prev = surf;
        for (DWORD i = 0; i < n; ++i)
        {
            DDSURFACEDESC2 bb_desc = desc;
            bb_desc.dwFlags &= ~(DDSD_BACKBUFFERCOUNT | key_flags);
            bb_desc.dwBackBufferCount = 0;
            bb_desc.ddsCaps.dwCaps = (caps & ~(DDSCAPS_PRIMARYSURFACE | DDSCAPS_FRONTBUFFER | DDSCAPS_VISIBLE)) |
                                     DDSCAPS_FLIP | DDSCAPS_COMPLEX | (i ? 0 : DDSCAPS_BACKBUFFER);
            DDrawSurface *bb = new DDrawSurface(this, bb_desc, version, surf);
            if (!bb || !bb->AllocateBuffer())
            {
                if (bb) bb->ReleaseCore();
                surf->ReleaseCore();
                return E_OUTOFMEMORY;
            }
            prev->LinkFlip(bb);
            bb->ReleaseCore();
            prev = bb;
        }
    }

    DWORD levels = 1;
    if ((caps & DDSCAPS_COMPLEX) && (caps & DDSCAPS_MIPMAP))
    {
        DWORD full = 1, large = desc.dwWidth > desc.dwHeight ? desc.dwWidth : desc.dwHeight;
        DWORD narrow = desc.dwWidth + desc.dwHeight - large, wanted = 1;
        for (DWORD size = large; size > 1; size /= 2) ++full;
        for (DWORD size = version == DDRAW_FACE_V7 ? large : narrow; size > 1; size /= 2) ++wanted;
        levels = (desc.dwFlags & DDSD_MIPMAPCOUNT) ? desc.dwMipMapCount : wanted;
        if (levels > full) hr = DDERR_INVALIDPARAMS;
    }
    if (caps & DDSCAPS_MIPMAP) surf->SetMipMapCount(levels);
    if (SUCCEEDED(hr)) hr = CreateMipLevels(surf, desc, levels, version);
    if (desc.ddsCaps.dwCaps2 & DDSCAPS2_CUBEMAP)
    {
        /* TODO: cube maps with some of the faces */
        DDSURFACEDESC2 face_desc = surf->Desc();
        face_desc.dwFlags &= ~key_flags;
        for (UINT face = 1; face < 6 && SUCCEEDED(hr); ++face)
        {
            face_desc.ddsCaps.dwCaps2 = (desc.ddsCaps.dwCaps2 & ~DDSCAPS2_CUBEMAP_ALLFACES) |
                                        DDSCAPS2_CUBEMAP_POSITIVEX << face;
            DDrawSurface *side = new DDrawSurface(this, face_desc, version, surf);
            hr = side->AllocateBuffer() ? surf->AttachChild(side) : E_OUTOFMEMORY;
            if (SUCCEEDED(hr)) hr = CreateMipLevels(side, face_desc, levels, version);
            side->ReleaseCore();
        }
    }
    if (FAILED(hr))
    {
        surf->ReleaseCore();
        return hr;
    }

    *out = surf;
    return DD_OK;
}

HRESULT DDrawInstance::DuplicateSurfaceCore(DDrawSurface *src, DDrawSurface **out, DDrawFace version)
{
    if (!src || !out) return DDERR_INVALIDPARAMS;
    DDSURFACEDESC2 desc = src->Desc();
    desc.ddsCaps.dwCaps &= ~(DDSCAPS_PRIMARYSURFACE | DDSCAPS_COMPLEX | DDSCAPS_FLIP | DDSCAPS_FRONTBUFFER |
                             DDSCAPS_BACKBUFFER | DDSCAPS_VISIBLE);
    if (desc.ddsCaps.dwCaps2 & (DDSCAPS2_TEXTUREMANAGE | DDSCAPS2_D3DTEXTUREMANAGE))
        desc.ddsCaps.dwCaps &= ~DDSCAPS_SYSTEMMEMORY;
    desc.ddsCaps.dwCaps2 &= ~(DDSCAPS2_CUBEMAP | DDSCAPS2_CUBEMAP_ALLFACES | DDSCAPS2_MIPMAPSUBLEVEL);
    desc.dwFlags &= ~(DDSD_BACKBUFFERCOUNT | DDSD_MIPMAPCOUNT);
    HRESULT hr = CreateSurfaceCore(&desc, out, NULL, version);
    if (SUCCEEDED(hr) && (*out)->Pixels() && src->Pixels())
    {
        src->SyncToCpu();
        UINT rows = DDrawRowCount(desc.ddpfPixelFormat, desc.dwHeight);
        UINT row_bytes = ((*out)->Pitch() < src->Pitch()) ? (*out)->Pitch() : src->Pitch();
        for (UINT y = 0; y < rows; ++y)
            memcpy((*out)->Pixels() + y * (*out)->Pitch(), src->Pixels() + y * src->Pitch(), row_bytes);
    }
    return hr;
}

struct ModeEntry { DWORD w, h, bpp, refresh; };

HRESULT DDrawInstance::EnumDisplayModesCore(DWORD flags, const DDSURFACEDESC2 *filter, bool v2_desc, void *ctx, void *cb)
{
    if (!cb) return DDERR_INVALIDPARAMS;
    if (flags & ~(DDEDM_REFRESHRATES | DDEDM_STANDARDVGAMODES)) return DDERR_INVALIDPARAMS;
    if (filter)
    {
        DWORD expect = v2_desc ? sizeof(DDSURFACEDESC2) : sizeof(DDSURFACEDESC);
        if (filter->dwSize != expect) return DDERR_INVALIDPARAMS;
    }

    static const ModeEntry k_std_modes[] = {
        { 320, 200, 8, 60 }, { 320, 240, 8, 60 },
        { 640, 480, 8, 60 }, { 640, 480, 16, 60 }, { 640, 480, 32, 60 },
        { 800, 600, 8, 60 }, { 800, 600, 16, 60 }, { 800, 600, 32, 60 },
        { 1024, 768, 8, 60 }, { 1024, 768, 16, 60 }, { 1024, 768, 32, 60 },
    };

    std::vector<ModeEntry> modes;
    auto add_mode = [&](DWORD w, DWORD h, DWORD bpp, DWORD ref) {
        for (const ModeEntry &mode : modes)
        {
            if (mode.w == w && mode.h == h && mode.bpp == bpp &&
                (!(flags & DDEDM_REFRESHRATES) || mode.refresh == ref))
                return;
        }
        modes.push_back({ w, h, bpp, ref ? ref : 60 });
    };

    add_mode(m_mode_w, m_mode_h, m_mode_bpp, m_mode_refresh);
    for (const ModeEntry &mode : k_std_modes)
    {
        DWORD screen_w, screen_h;
        if (DDrawFindScreenMode(mode.w, mode.h, &screen_w, &screen_h)) add_mode(mode.w, mode.h, mode.bpp, mode.refresh);
    }
    DEVMODEW dm = {};
    dm.dmSize = sizeof(dm);
    for (DWORD i = 0; EnumDisplaySettingsW(NULL, i, &dm); ++i)
    {
        if (dm.dmBitsPerPel != 32) continue;
        for (DWORD bpp : { 8, 16, 32 }) add_mode(dm.dmPelsWidth, dm.dmPelsHeight, bpp, dm.dmDisplayFrequency);
    }

    const UINT count = (UINT)modes.size();
    for (UINT i = 0; i < count; ++i)
    {
        if (filter)
        {
            if ((filter->dwFlags & DDSD_WIDTH) && filter->dwWidth != modes[i].w) continue;
            if ((filter->dwFlags & DDSD_HEIGHT) && filter->dwHeight != modes[i].h) continue;
            if ((filter->dwFlags & DDSD_PIXELFORMAT) && filter->ddpfPixelFormat.dwRGBBitCount != modes[i].bpp) continue;
            if ((filter->dwFlags & DDSD_REFRESHRATE) && filter->dwRefreshRate != modes[i].refresh) continue;
        }
        DDSURFACEDESC2 d2 = {};
        d2.dwSize = sizeof(d2);
        d2.dwFlags = DDSD_WIDTH | DDSD_HEIGHT | DDSD_PITCH | DDSD_PIXELFORMAT | DDSD_REFRESHRATE;
        d2.dwWidth = modes[i].w;
        d2.dwHeight = modes[i].h;
        d2.lPitch = (LONG)(((modes[i].w * modes[i].bpp / 8) + 3u) & ~3u);
        d2.dwRefreshRate = (flags & DDEDM_REFRESHRATES) ? modes[i].refresh : 0;
        DDrawFillPixelFormat(&d2.ddpfPixelFormat, modes[i].bpp);

        HRESULT r;
        if (v2_desc)
            r = ((LPDDENUMMODESCALLBACK2)cb)(&d2, ctx);
        else
        {
            DDSURFACEDESC d1;
            DDrawDesc2ToDesc1(&d2, &d1);
            r = ((LPDDENUMMODESCALLBACK)cb)(&d1, ctx);
        }
        if (r == DDENUMRET_CANCEL) break;
    }
    return DD_OK;
}

static HRESULT WINAPI CollectSize(LPDDSURFACEDESC2 mode, LPVOID sizes)
{
    static_cast<std::vector<SIZE> *>(sizes)->push_back({ (LONG)mode->dwWidth, (LONG)mode->dwHeight });
    return DDENUMRET_OK;
}

static HRESULT CallEnum(DDrawSurface *surface, int ver, void *ctx, void *cb, bool described = false)
{
    DDSURFACEDESC2 desc = surface->Desc();
    if (ver == 7) return ((LPDDENUMSURFACESCALLBACK7)cb)(described ? NULL : surface->AsV7(), &desc, ctx);
    if (ver == 4) return ((LPDDENUMSURFACESCALLBACK2)cb)(described ? NULL : surface->AsV4(), &desc, ctx);
    DDSURFACEDESC old;
    DDrawDesc2ToDesc1(&desc, &old);
    return ((LPDDENUMSURFACESCALLBACK)cb)(described ? NULL : surface->AsV1(), &old, ctx);
}

HRESULT DDrawInstance::EnumSurfacesCore(DWORD flags, const DDSURFACEDESC2 *desc, bool v2_desc, void *ctx, void *cb, int ver)
{
    if (!cb) return DDERR_INVALIDPARAMS;
    const DWORD valid = DDENUMSURFACES_ALL | DDENUMSURFACES_MATCH | DDENUMSURFACES_NOMATCH |
                        DDENUMSURFACES_CANBECREATED | DDENUMSURFACES_DOESEXIST;
    if (flags & ~valid) return DDERR_INVALIDPARAMS;

    bool does_exist = (flags & DDENUMSURFACES_DOESEXIST) != 0;
    bool can_create = (flags & DDENUMSURFACES_CANBECREATED) != 0;
    if (!does_exist && !can_create) return DDERR_INVALIDPARAMS;

    UINT match_bits = ((flags & DDENUMSURFACES_ALL) ? 1 : 0) +
                      ((flags & DDENUMSURFACES_MATCH) ? 1 : 0) +
                      ((flags & DDENUMSURFACES_NOMATCH) ? 1 : 0);
    if (match_bits > 1) return DDERR_INVALIDPARAMS;

    if (can_create && !(flags & DDENUMSURFACES_MATCH)) return DDERR_INVALIDPARAMS;
    if ((flags & (DDENUMSURFACES_MATCH | DDENUMSURFACES_NOMATCH)) && !desc) return DDERR_INVALIDPARAMS;
    if (desc)
    {
        DWORD expect = v2_desc ? sizeof(DDSURFACEDESC2) : sizeof(DDSURFACEDESC);
        if (desc->dwSize != expect) return DDERR_INVALIDPARAMS;
    }

    if (can_create)
    {
        const DWORD forbidden = DDSD_CKSRCBLT | DDSD_CKDESTBLT | DDSD_CKSRCOVERLAY |
                                DDSD_CKDESTOVERLAY | DDSD_LPSURFACE;
        if (desc->dwFlags & forbidden) return DDERR_INVALIDPARAMS;

        std::vector<SIZE> sizes;
        if ((desc->dwFlags & (DDSD_WIDTH | DDSD_HEIGHT)) == (DDSD_WIDTH | DDSD_HEIGHT))
            sizes.push_back({ (LONG)desc->dwWidth, (LONG)desc->dwHeight });
        else
        {
            DDSURFACEDESC2 mode = {};
            mode.dwSize = sizeof(mode);
            mode.dwFlags = DDSD_PIXELFORMAT;
            DDrawFillPixelFormat(&mode.ddpfPixelFormat, m_mode_bpp);
            EnumDisplayModesCore(0, &mode, true, &sizes, (void *)CollectSize);
        }
        for (const SIZE &size : sizes)
        {
            DDSURFACEDESC2 wanted = *desc;
            wanted.dwSize = sizeof(wanted);
            wanted.dwFlags |= DDSD_WIDTH | DDSD_HEIGHT;
            wanted.dwWidth = (DWORD)size.cx;
            wanted.dwHeight = (DWORD)size.cy;
            DDrawSurface *created = NULL;
            const DDrawFace face = ver == 7 ? DDRAW_FACE_V7 : ver == 4 ? DDRAW_FACE_V4 : DDRAW_FACE_V1;
            if (FAILED(CreateSurfaceCore(&wanted, &created, NULL, face))) continue;
            const HRESULT answer = CallEnum(created, ver, ctx, cb, true);
            created->ReleaseCore();
            if (answer == DDENUMRET_CANCEL) break;
        }
        return DD_OK;
    }

    for (UINT i = 0; i < m_surface_count; ++i)
    {
        DDrawSurface *s = m_surfaces[i];
        if (s->IsOrphan()) continue;
        DDSURFACEDESC2 sd = s->Desc();
        bool matches = true;
        if (desc && !(flags & DDENUMSURFACES_ALL))
        {
            if ((desc->dwFlags & DDSD_WIDTH) && sd.dwWidth != desc->dwWidth) matches = false;
            if ((desc->dwFlags & DDSD_HEIGHT) && sd.dwHeight != desc->dwHeight) matches = false;
            if ((desc->dwFlags & DDSD_CAPS) && ((sd.ddsCaps.dwCaps & desc->ddsCaps.dwCaps) != desc->ddsCaps.dwCaps)) matches = false;
            if (flags & DDENUMSURFACES_NOMATCH) matches = !matches;
        }
        if (!matches) continue;
        s->AddRefFace(ver == 7 ? DDRAW_FACE_V7 : ver == 4 ? DDRAW_FACE_V4 : DDRAW_FACE_V1);
        if (CallEnum(s, ver, ctx, cb) == DDENUMRET_CANCEL) break;
    }
    return DD_OK;
}

static LONG g_video_bytes;

void DDrawChargeVideoMemory(LONG bytes)
{
    LONG left = InterlockedExchangeAdd(&g_video_bytes, bytes) + bytes;
    assert(left >= 0);
    (void)left;
}

static DWORD FreeVideoMemory(DWORD total)
{
    DWORD used = (DWORD)ReadAcquire(&g_video_bytes);
    return used < total ? total - used : 0;
}

static void FillDDCaps(LPDDCAPS out, DWORD vidmem, bool software)
{
    if (!out || out->dwSize < sizeof(DDCAPS_DX1)) return;
    DDCAPS full = {}, *caps = &full;
    caps->dwSize = out->dwSize;
    caps->dwCaps = DDCAPS_BLT | DDCAPS_BLTCOLORFILL | DDCAPS_BLTSTRETCH | DDCAPS_COLORKEY |
                   DDCAPS_GDI | DDCAPS_PALETTE | DDCAPS_CANBLTSYSMEM | DDCAPS_3D | DDCAPS_BLTDEPTHFILL;
    caps->dwCaps2 = DDCAPS2_CANMANAGETEXTURE | DDCAPS2_CERTIFIED | DDCAPS2_CANRENDERWINDOWED;
    caps->dwCKeyCaps = DDCKEYCAPS_SRCBLT | DDCKEYCAPS_SRCBLTCLRSPACE | DDCKEYCAPS_DESTBLT | DDCKEYCAPS_DESTBLTCLRSPACE;
    caps->dwFXCaps = DDFXCAPS_BLTSTRETCHX | DDFXCAPS_BLTSTRETCHY | DDFXCAPS_BLTSHRINKX | DDFXCAPS_BLTSHRINKY |
                     DDFXCAPS_BLTMIRRORLEFTRIGHT | DDFXCAPS_BLTMIRRORUPDOWN;
    caps->dwPalCaps = DDPCAPS_1BIT | DDPCAPS_2BIT | DDPCAPS_4BIT | DDPCAPS_8BIT | DDPCAPS_ALLOW256 | DDPCAPS_ALPHA;
    if (software)
    {
        caps->ddsCaps.dwCaps = DDSCAPS_FLIP | DDSCAPS_OFFSCREENPLAIN | DDSCAPS_PALETTE | DDSCAPS_PRIMARYSURFACE |
                               DDSCAPS_TEXTURE | DDSCAPS_ZBUFFER | DDSCAPS_MIPMAP;
        caps->dwZBufferBitDepths = DDBD_16;
    }
    else
    {
        caps->dwVidMemTotal = vidmem;
        caps->dwVidMemFree = FreeVideoMemory(vidmem);
        caps->ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE | DDSCAPS_BACKBUFFER | DDSCAPS_COMPLEX |
                               DDSCAPS_FLIP | DDSCAPS_OFFSCREENPLAIN | DDSCAPS_PALETTE |
                               DDSCAPS_SYSTEMMEMORY | DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM |
                               DDSCAPS_TEXTURE | DDSCAPS_MIPMAP | DDSCAPS_ZBUFFER | DDSCAPS_3DDEVICE;
        caps->dwZBufferBitDepths = DDBD_16 | DDBD_24 | DDBD_32;
    }
    caps->ddsOldCaps.dwCaps = caps->ddsCaps.dwCaps;
    memcpy(out, caps, caps->dwSize < sizeof(full) ? caps->dwSize : sizeof(full));
}

HRESULT DDrawInstance::GetCapsCore(LPDDCAPS hal, LPDDCAPS hel)
{
    if (!hal && !hel) return DDERR_INVALIDPARAMS;
    DWORD vmem = 256u * 1024u * 1024u;
    if (m_adapter_desc.DedicatedVideoMemory > 0)
        vmem = (m_adapter_desc.DedicatedVideoMemory > 0x7FFFFFFFull) ? 0x7FFFFFFFu : (DWORD)m_adapter_desc.DedicatedVideoMemory;
    if (hal && !m_emulation) FillDDCaps(hal, vmem, false);
    else if (hal && hal->dwSize >= sizeof(DDCAPS_DX1))
    {
        memset(&hal->dwCaps, 0, hal->dwSize - offsetof(DDCAPS, dwCaps));
        hal->dwCaps = DDCAPS_NOHARDWARE;
    }
    if (hel && !m_hardware) FillDDCaps(hel, 0, true);
    else if (hel && hel->dwSize >= sizeof(DDCAPS_DX1)) memset(&hel->dwCaps, 0, hel->dwSize - offsetof(DDCAPS, dwCaps));
    return DD_OK;
}

HRESULT DDrawInstance::GetDisplayModeCore(DDSURFACEDESC2 *result, bool old)
{
    if (!DDrawIsDesc(result)) return DDERR_INVALIDPARAMS;
    DDSURFACEDESC2 mode = {}, *out = &mode;
    out->dwSize = sizeof(*out);
    out->dwFlags = DDSD_WIDTH | DDSD_HEIGHT | DDSD_PITCH | DDSD_PIXELFORMAT | DDSD_REFRESHRATE;
    out->dwWidth = m_mode_w;
    out->dwHeight = m_mode_h;
    out->lPitch = (LONG)(((m_mode_w * m_mode_bpp / 8) + 3u) & ~3u);
    out->dwRefreshRate = m_mode_refresh;
    DDrawFillPixelFormat(&out->ddpfPixelFormat, m_mode_bpp);
    DDrawReturnDesc(mode, result);
    /* Windows answers with the size of its own version, whatever size it was given */
    result->dwSize = old ? sizeof(DDSURFACEDESC) : sizeof(DDSURFACEDESC2);
    return DD_OK;
}

HRESULT DDrawInstance::GetFourCCCodesCore(LPDWORD num, LPDWORD)
{
    if (!num) return DDERR_INVALIDPARAMS;
    *num = 0;
    return DD_OK;
}

HRESULT DDrawInstance::FlipToGDISurfaceCore()
{
    if (!m_primary) return DDERR_NOTFOUND;
    return m_primary->Desc().ddsCaps.dwCaps & DDSCAPS_FLIP ? DD_OK : DDERR_NOTFLIPPABLE;
}

HRESULT DDrawInstance::GetGDISurfaceCore(DDrawSurface **out)
{
    if (!out) return DDERR_INVALIDPARAMS;
    if (!m_primary)
    {
        *out = NULL;
        return DDERR_NOTFOUND;
    }
    *out = m_primary;
    return DD_OK;
}

HRESULT DDrawInstance::GetMonitorFrequencyCore(LPDWORD freq)
{
    if (!freq) return DDERR_INVALIDPARAMS;
    *freq = m_mode_refresh ? m_mode_refresh : 60;
    return DD_OK;
}

/* The source is stored before the handle that makes it valid */
bool DDrawInstance::ReadRaster(D3DKMT_GETSCANLINE *raster)
{
    if (!ReadAcquire(&m_display_adapter))
    {
        D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME open = {};
        DISPLAY_DEVICEW display = {};
        display.cb = sizeof(display);
        for (DWORD i = 0; EnumDisplayDevicesW(NULL, i, &display, 0); ++i)
            if (display.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) break;
        lstrcpynW(open.DeviceName, display.DeviceName, ARRAYSIZE(open.DeviceName));
        if (D3DKMTOpenAdapterFromGdiDisplayName(&open) < 0) return false;
        m_display_source = open.VidPnSourceId;
        if (InterlockedCompareExchange(&m_display_adapter, (LONG)open.hAdapter, 0))
        {
            D3DKMT_CLOSEADAPTER close = { open.hAdapter };
            D3DKMTCloseAdapter(&close);
        }
    }
    memset(raster, 0, sizeof(*raster));
    raster->hAdapter = (D3DKMT_HANDLE)ReadAcquire(&m_display_adapter);
    raster->VidPnSourceId = m_display_source;
    return D3DKMTGetScanLine(raster) >= 0;
}

bool DDrawInstance::WaitForRasterStart()
{
    D3DKMT_GETSCANLINE raster;
    if (!ReadRaster(&raster)) return false;
    D3DKMT_WAITFORVERTICALBLANKEVENT wait = {};
    wait.hAdapter = raster.hAdapter;
    wait.VidPnSourceId = raster.VidPnSourceId;
    return D3DKMTWaitForVerticalBlankEvent(&wait) == 0;
}

/* Windows shows one flip a refresh, whatever interval the program asks for */
void DDrawInstance::PaceFlip()
{
    LARGE_INTEGER now, frequency;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&now);
    if (now.QuadPart - m_last_flip < frequency.QuadPart / (m_mode_refresh ? m_mode_refresh : 60) && WaitForRasterStart())
        QueryPerformanceCounter(&now);
    m_last_flip = now.QuadPart;
}

HRESULT DDrawInstance::GetScanLineCore(LPDWORD line)
{
    D3DKMT_GETSCANLINE raster;
    if (!line) return DDERR_INVALIDPARAMS;
    *line = 0;
    if (!ReadRaster(&raster)) return DD_OK;
    if (raster.InVerticalBlank) return DDERR_VERTICALBLANKINPROGRESS;
    *line = raster.ScanLine;
    return DD_OK;
}

HRESULT DDrawInstance::GetVerticalBlankStatusCore(LPBOOL status)
{
    D3DKMT_GETSCANLINE raster;
    if (!status) return DDERR_INVALIDPARAMS;
    *status = ReadRaster(&raster) && raster.InVerticalBlank;
    return DD_OK;
}

HRESULT DDrawInstance::WaitForVerticalBlankCore(DWORD flags, HANDLE)
{
    D3DKMT_GETSCANLINE raster;
    if (flags == DDWAITVB_BLOCKBEGINEVENT) return DDERR_UNSUPPORTED;
    if (flags != DDWAITVB_BLOCKBEGIN && flags != DDWAITVB_BLOCKEND) return DDERR_INVALIDPARAMS;
    if (!ReadRaster(&raster)) return DD_OK;
    if (!raster.InVerticalBlank && !WaitForRasterStart()) return DD_OK;
    if (flags == DDWAITVB_BLOCKBEGIN) return DD_OK;

    /* A display that is off stays in the blank, so the wait ends after a frame */
    LARGE_INTEGER now, end, frequency;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&end);
    end.QuadPart += frequency.QuadPart / (m_mode_refresh ? m_mode_refresh : 60);
    do QueryPerformanceCounter(&now);
    while (now.QuadPart < end.QuadPart && ReadRaster(&raster) && raster.InVerticalBlank);
    return DD_OK;
}

HRESULT DDrawInstance::GetAvailableVidMemCore(const DDSCAPS2 *caps, LPDWORD total, LPDWORD free_mem)
{
    if (!caps || (!total && !free_mem)) return DDERR_INVALIDPARAMS;
    DWORD vmem = 256u * 1024u * 1024u;
    if (m_adapter_desc.DedicatedVideoMemory > 0)
        vmem = (m_adapter_desc.DedicatedVideoMemory > 0x7FFFFFFFull) ? 0x7FFFFFFFu : (DWORD)m_adapter_desc.DedicatedVideoMemory;
    if (total) *total = vmem;
    if (free_mem) *free_mem = FreeVideoMemory(vmem);
    return DD_OK;
}

HRESULT DDrawInstance::GetDeviceIdentifierCore(DDDEVICEIDENTIFIER2 *id, DWORD flags, bool is_v7)
{
    if (!id) return DDERR_INVALIDPARAMS;
    memset(id, 0, is_v7 ? sizeof(DDDEVICEIDENTIFIER2) : sizeof(DDDEVICEIDENTIFIER));
    if (flags & ~DDGDI_GETHOSTIDENTIFIER) return DDERR_INVALIDPARAMS;

    lstrcpynA(id->szDriver, "ddraw.dll", MAX_DDDEVICEID_STRING);
    if (m_adapter_desc.Description[0])
        WideCharToMultiByte(CP_ACP, 0, m_adapter_desc.Description, -1, id->szDescription, MAX_DDDEVICEID_STRING, NULL, NULL);
    else
        lstrcpynA(id->szDescription, "LiberNT DirectDraw on D3D11", MAX_DDDEVICEID_STRING);
    id->liDriverVersion.QuadPart = 0x000A000065F40001LL;
    id->dwVendorId = m_adapter_desc.VendorId;
    id->dwDeviceId = m_adapter_desc.DeviceId;
    id->dwSubSysId = m_adapter_desc.SubSysId;
    id->dwRevision = m_adapter_desc.Revision;
    id->guidDeviceIdentifier.Data1 = m_adapter_desc.VendorId;
    id->guidDeviceIdentifier.Data2 = (WORD)m_adapter_desc.DeviceId;
    id->guidDeviceIdentifier.Data3 = (WORD)m_adapter_desc.Revision;
    if (is_v7) id->dwWHQLLevel = 0;
    return DD_OK;
}

static HRESULT CreateOldSurface(DDrawInstance *owner, LPDDSURFACEDESC d, LPDIRECTDRAWSURFACE *o, IUnknown *u,
                                DDrawFace creator)
{
    if (!owner->HasCoopLevel()) return DDERR_NOCOOPERATIVELEVELSET;
    if (!d || d->dwSize != sizeof(DDSURFACEDESC) || IsBadWritePtr(o, sizeof(*o))) return DDERR_INVALIDPARAMS;
    *o = NULL;
    DDSURFACEDESC2 d2;
    DDrawDesc1ToDesc2(d, &d2);
    DDrawSurface *s = NULL;
    HRESULT hr = owner->CreateSurfaceCore(&d2, &s, u, creator);
    if (SUCCEEDED(hr)) *o = static_cast<IDirectDrawSurface *>(s->Publish(DDRAW_FACE_V1));
    return hr;
}
STDMETHODIMP DDrawInstance::V1::CreateSurface(LPDDSURFACEDESC d, LPDIRECTDRAWSURFACE *o, IUnknown *u)
{
    return CreateOldSurface(p, d, o, u, DDRAW_FACE_V1);
}
STDMETHODIMP DDrawInstance::V1::DuplicateSurface(LPDIRECTDRAWSURFACE s, LPDIRECTDRAWSURFACE *o)
{
    DDrawSurface *src = DDrawSurface::FromIUnknown(s);
    DDrawSurface *dst = NULL;
    HRESULT hr = p->DuplicateSurfaceCore(src, &dst, DDRAW_FACE_V1);
    if (SUCCEEDED(hr)) *o = static_cast<IDirectDrawSurface *>(dst->Publish(DDRAW_FACE_V1));
    return hr;
}
STDMETHODIMP DDrawInstance::V1::EnumDisplayModes(DWORD f, LPDDSURFACEDESC d, LPVOID c, LPDDENUMMODESCALLBACK cb)
{
    if (d && d->dwSize != sizeof(DDSURFACEDESC)) return DDERR_INVALIDPARAMS;
    DDSURFACEDESC2 d2;
    if (d) { DDrawDesc1ToDesc2(d, &d2); d2.dwSize = d->dwSize; }
    return p->EnumDisplayModesCore(f, d ? &d2 : NULL, false, c, (void *)cb);
}
STDMETHODIMP DDrawInstance::V1::EnumSurfaces(DWORD f, LPDDSURFACEDESC d, LPVOID c, LPDDENUMSURFACESCALLBACK cb)
{
    if (d && d->dwSize != sizeof(DDSURFACEDESC)) return DDERR_INVALIDPARAMS;
    DDSURFACEDESC2 d2;
    if (d) { DDrawDesc1ToDesc2(d, &d2); d2.dwSize = d->dwSize; }
    return p->EnumSurfacesCore(f, d ? &d2 : NULL, false, c, (void *)cb, 1);
}
STDMETHODIMP DDrawInstance::V1::GetDisplayMode(LPDDSURFACEDESC d)
{
    return p->GetDisplayModeCore(reinterpret_cast<DDSURFACEDESC2 *>(d), true);
}
STDMETHODIMP DDrawInstance::V1::GetGDISurface(LPDIRECTDRAWSURFACE *o)
{
    if (!o) return DDERR_INVALIDPARAMS;
    DDrawSurface *s = NULL;
    HRESULT hr = p->GetGDISurfaceCore(&s);
    if (SUCCEEDED(hr)) s->AddRefFace(DDRAW_FACE_V1);
    *o = SUCCEEDED(hr) ? s->AsV1() : NULL;
    return hr;
}

STDMETHODIMP DDrawInstance::V2::CreateSurface(LPDDSURFACEDESC d, LPDIRECTDRAWSURFACE *o, IUnknown *u) { return CreateOldSurface(p, d, o, u, DDRAW_FACE_V2); }
STDMETHODIMP DDrawInstance::V2::DuplicateSurface(LPDIRECTDRAWSURFACE s, LPDIRECTDRAWSURFACE *o) { return p->m_v1.DuplicateSurface(s, o); }
STDMETHODIMP DDrawInstance::V2::EnumDisplayModes(DWORD f, LPDDSURFACEDESC d, LPVOID c, LPDDENUMMODESCALLBACK cb) { return p->m_v1.EnumDisplayModes(f, d, c, cb); }
STDMETHODIMP DDrawInstance::V2::EnumSurfaces(DWORD f, LPDDSURFACEDESC d, LPVOID c, LPDDENUMSURFACESCALLBACK cb) { return p->m_v1.EnumSurfaces(f, d, c, cb); }
STDMETHODIMP DDrawInstance::V2::GetDisplayMode(LPDDSURFACEDESC d) { return p->m_v1.GetDisplayMode(d); }
STDMETHODIMP DDrawInstance::V2::GetGDISurface(LPDIRECTDRAWSURFACE *o) { return p->m_v1.GetGDISurface(o); }
STDMETHODIMP DDrawInstance::V2::GetAvailableVidMem(LPDDSCAPS c, LPDWORD t, LPDWORD f)
{
    if (!c) return DDERR_INVALIDPARAMS;
    DDSCAPS2 c2 = {};
    c2.dwCaps = c->dwCaps;
    return p->GetAvailableVidMemCore(&c2, t, f);
}


STDMETHODIMP DDrawInstance::V4::CreateSurface(LPDDSURFACEDESC2 d, LPDIRECTDRAWSURFACE4 *o, IUnknown *u)
{
    if (!p->HasCoopLevel()) return DDERR_NOCOOPERATIVELEVELSET;
    if (!d || d->dwSize != sizeof(DDSURFACEDESC2) || IsBadWritePtr(o, sizeof(*o))) return DDERR_INVALIDPARAMS;
    *o = NULL;
    DDrawSurface *s = NULL;
    HRESULT hr = p->CreateSurfaceCore(d, &s, u, DDRAW_FACE_V4);
    if (SUCCEEDED(hr)) *o = static_cast<IDirectDrawSurface4 *>(s->Publish(DDRAW_FACE_V4));
    return hr;
}
STDMETHODIMP DDrawInstance::V4::DuplicateSurface(LPDIRECTDRAWSURFACE4 s, LPDIRECTDRAWSURFACE4 *o)
{
    DDrawSurface *src = DDrawSurface::FromIUnknown(s);
    DDrawSurface *dst = NULL;
    HRESULT hr = p->DuplicateSurfaceCore(src, &dst, DDRAW_FACE_V4);
    if (SUCCEEDED(hr)) *o = static_cast<IDirectDrawSurface4 *>(dst->Publish(DDRAW_FACE_V4));
    return hr;
}
STDMETHODIMP DDrawInstance::V4::EnumDisplayModes(DWORD f, LPDDSURFACEDESC2 d, LPVOID c, LPDDENUMMODESCALLBACK2 cb)
{
    return p->EnumDisplayModesCore(f, d, true, c, (void *)cb);
}
STDMETHODIMP DDrawInstance::V4::EnumSurfaces(DWORD f, LPDDSURFACEDESC2 d, LPVOID c, LPDDENUMSURFACESCALLBACK2 cb)
{
    return p->EnumSurfacesCore(f, d, true, c, (void *)cb, 4);
}
STDMETHODIMP DDrawInstance::V4::GetGDISurface(LPDIRECTDRAWSURFACE4 *o)
{
    if (!o) return DDERR_INVALIDPARAMS;
    DDrawSurface *s = NULL;
    HRESULT hr = p->GetGDISurfaceCore(&s);
    if (SUCCEEDED(hr)) s->AddRefFace(DDRAW_FACE_V4);
    *o = SUCCEEDED(hr) ? s->AsV4() : NULL;
    return hr;
}
STDMETHODIMP DDrawInstance::V4::GetSurfaceFromDC(HDC hdc, LPDIRECTDRAWSURFACE4 *o)
{
    /* The surface that comes back here is the first interface, whatever the parameter says */
    HDC device;
    return DDrawSurfaceFromDC(hdc, reinterpret_cast<LPDIRECTDRAWSURFACE *>(o), &device);
}
STDMETHODIMP DDrawInstance::V4::GetDeviceIdentifier(LPDDDEVICEIDENTIFIER id, DWORD f)
{
    return p->GetDeviceIdentifierCore((DDDEVICEIDENTIFIER2 *)id, f, false);
}

STDMETHODIMP DDrawInstance::V7::CreateSurface(LPDDSURFACEDESC2 d, LPDIRECTDRAWSURFACE7 *o, IUnknown *u)
{
    if (!p->HasCoopLevel()) return DDERR_NOCOOPERATIVELEVELSET;
    if (!d || d->dwSize != sizeof(DDSURFACEDESC2) || IsBadWritePtr(o, sizeof(*o))) return DDERR_INVALIDPARAMS;
    *o = NULL;
    DDrawSurface *s = NULL;
    HRESULT hr = p->CreateSurfaceCore(d, &s, u, DDRAW_FACE_V7);
    if (SUCCEEDED(hr)) *o = static_cast<IDirectDrawSurface7 *>(s->Publish(DDRAW_FACE_V7));
    return hr;
}
STDMETHODIMP DDrawInstance::V7::DuplicateSurface(LPDIRECTDRAWSURFACE7 s, LPDIRECTDRAWSURFACE7 *o)
{
    DDrawSurface *src = DDrawSurface::FromIUnknown(s);
    DDrawSurface *dst = NULL;
    HRESULT hr = p->DuplicateSurfaceCore(src, &dst, DDRAW_FACE_V7);
    if (SUCCEEDED(hr)) *o = static_cast<IDirectDrawSurface7 *>(dst->Publish(DDRAW_FACE_V7));
    return hr;
}
STDMETHODIMP DDrawInstance::V7::EnumDisplayModes(DWORD f, LPDDSURFACEDESC2 d, LPVOID c, LPDDENUMMODESCALLBACK2 cb)
{
    return p->EnumDisplayModesCore(f, d, true, c, (void *)cb);
}
STDMETHODIMP DDrawInstance::V7::EnumSurfaces(DWORD f, LPDDSURFACEDESC2 d, LPVOID c, LPDDENUMSURFACESCALLBACK7 cb)
{
    return p->EnumSurfacesCore(f, d, true, c, (void *)cb, 7);
}
STDMETHODIMP DDrawInstance::V7::GetGDISurface(LPDIRECTDRAWSURFACE7 *o)
{
    if (!o) return DDERR_INVALIDPARAMS;
    DDrawSurface *s = NULL;
    HRESULT hr = p->GetGDISurfaceCore(&s);
    if (SUCCEEDED(hr)) s->AddRefFace(DDRAW_FACE_V7);
    *o = SUCCEEDED(hr) ? s->AsV7() : NULL;
    return hr;
}
STDMETHODIMP DDrawInstance::V7::GetSurfaceFromDC(HDC hdc, LPDIRECTDRAWSURFACE7 *o)
{
    if (!o) return E_INVALIDARG;
    DDrawSurface *s = DDrawLookupSurfaceByDC(hdc);
    if (!s) { *o = NULL; return DDERR_NOTFOUND; }
    s->AddRefFace(DDRAW_FACE_V7);
    *o = s->AsV7();
    return DD_OK;
}
