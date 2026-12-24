/*
 * PROJECT:     LiberNT DirectDraw
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IDirect3D7, IDirect3DDevice7 and IDirect3DVertexBuffer7 on the native display driver core
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ddraw_d3d7.h"

static UINT D7StateSize(D7Kind kind)
{
    switch (kind)
    {
        case D7_TEXTURE: return sizeof(DDrawSurface *);
        case D7_TRANSFORM: return sizeof(D3DMATRIX);
        case D7_VIEWPORT: return sizeof(D3DVIEWPORT7);
        case D7_MATERIAL: return sizeof(D3DMATERIAL7);
        case D7_LIGHT: return sizeof(D3DLIGHT7);
        case D7_CLIP_PLANE: return 4 * sizeof(float);
        default: return sizeof(DWORD);
    }
}

struct D7PlainFormat
{
    d3d9::D3DFORMAT format;
    DWORD flags, bits, r, g, b, a;
};

static const D7PlainFormat D7PlainFormats[] =
{
    { d3d9::D3DFMT_L8, DDPF_LUMINANCE, 8, 0xff, 0, 0, 0 },
    { d3d9::D3DFMT_A8L8, DDPF_LUMINANCE | DDPF_ALPHAPIXELS, 16, 0xff, 0, 0, 0xff00 },
    { d3d9::D3DFMT_A4L4, DDPF_LUMINANCE | DDPF_ALPHAPIXELS, 8, 0xf, 0, 0, 0xf0 },
    { d3d9::D3DFMT_A8, DDPF_ALPHA, 8, 0, 0, 0, 0 },
    { d3d9::D3DFMT_V8U8, DDPF_BUMPDUDV, 16, 0xff, 0xff00, 0, 0 },
    { d3d9::D3DFMT_L6V5U5, DDPF_BUMPDUDV | DDPF_BUMPLUMINANCE, 16, 0x1f, 0x3e0, 0xfc00, 0 },
    { d3d9::D3DFMT_X8L8V8U8, DDPF_BUMPDUDV | DDPF_BUMPLUMINANCE, 32, 0xff, 0xff00, 0xff0000, 0 },
};

d3d9::D3DFORMAT D7Format(const DDPIXELFORMAT &pf)
{
    bool alpha = (pf.dwFlags & DDPF_ALPHAPIXELS) != 0;

    if (DDrawBlockBytes(pf)) return (d3d9::D3DFORMAT)pf.dwFourCC;
    if (pf.dwFlags & (DDPF_BUMPDUDV | DDPF_LUMINANCE | DDPF_ALPHA))
    {
        for (const D7PlainFormat &plain : D7PlainFormats)
            if (pf.dwFlags == plain.flags && pf.dwRGBBitCount == plain.bits && pf.dwRBitMask == plain.r &&
                pf.dwGBitMask == plain.g && pf.dwBBitMask == plain.b && pf.dwRGBAlphaBitMask == plain.a)
                return plain.format;
        return d3d9::D3DFMT_UNKNOWN;
    }
    if (!(pf.dwFlags & DDPF_RGB) || (pf.dwFlags & DDPF_PALETTEINDEXED8)) return d3d9::D3DFMT_UNKNOWN;
    if (pf.dwRGBBitCount == 32 && pf.dwRBitMask == 0xff0000 && pf.dwGBitMask == 0xff00 && pf.dwBBitMask == 0xff)
        return alpha ? d3d9::D3DFMT_A8R8G8B8 : d3d9::D3DFMT_X8R8G8B8;
    if (pf.dwRGBBitCount != 16) return d3d9::D3DFMT_UNKNOWN;
    if (pf.dwRBitMask == 0xf800 && pf.dwGBitMask == 0x7e0) return d3d9::D3DFMT_R5G6B5;
    if (pf.dwRBitMask == 0x7c00) return alpha ? d3d9::D3DFMT_A1R5G5B5 : d3d9::D3DFMT_X1R5G5B5;
    if (pf.dwRBitMask == 0xf00) return alpha ? d3d9::D3DFMT_A4R4G4B4 : d3d9::D3DFMT_X4R4G4B4;
    return d3d9::D3DFMT_UNKNOWN;
}

HRESULT D7Result(HRESULT hr)
{
    if (hr == D3DERR_INVALIDCALL) return DDERR_INVALIDPARAMS;
    if (hr == D3DERR_OUTOFVIDEOMEMORY) return DDERR_OUTOFVIDEOMEMORY;
    return hr;
}

D7Engine::~D7Engine()
{
    D7Drop(chain);
    D7Drop(defaults);
    D7Drop(device);
    D7Drop(core);
    if (window) DestroyWindow(window);
}

bool D7Engine::OpenCore()
{
    if (core) return true;
    core = static_cast<d3d9::IDirect3D9Ex *>(D7CreateCoreObject());
    if (!core) return false;
    if (FAILED(core->GetDeviceCaps(0, d3d9::D3DDEVTYPE_HAL, &caps)))
    {
        D7Drop(core);
        return false;
    }
    return true;
}

HRESULT D7Engine::OpenDevice()
{
    if (device) return D3D_OK;
    if (!OpenCore()) return DDERR_NODIRECTDRAWHW;

    if (!window)
        window = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, NULL, NULL, NULL, NULL);
    if (!window) return DDERR_GENERIC;

    d3d9::D3DPRESENT_PARAMETERS pp = {};
    pp.BackBufferWidth = 1;
    pp.BackBufferHeight = 1;
    pp.BackBufferFormat = d3d9::D3DFMT_UNKNOWN;
    pp.BackBufferCount = 1;
    pp.SwapEffect = d3d9::D3DSWAPEFFECT_DISCARD;
    pp.hDeviceWindow = window;
    pp.Windowed = TRUE;
    DWORD flags = D3DCREATE_FPU_PRESERVE | D3DCREATE_MULTITHREADED | D3DCREATE_NOWINDOWCHANGES;
    flags |= (caps.DevCaps & D3DDEVCAPS_HWTRANSFORMANDLIGHT) ? D3DCREATE_HARDWARE_VERTEXPROCESSING
                                                            : D3DCREATE_SOFTWARE_VERTEXPROCESSING;
    HRESULT hr = core->CreateDeviceEx(0, d3d9::D3DDEVTYPE_HAL, window, flags, &pp, NULL, &device);
    if (FAILED(hr)) return D7Result(hr);
    shares_windows = D7CoreSharesWindows(device) != FALSE;
    hr = device->CreateStateBlock(d3d9::D3DSBT_ALL, &defaults);
    if (FAILED(hr)) D7Drop(device);
    return D7Result(hr);
}

HRESULT D7Engine::EnsureTarget(DDrawSurface *surface)
{
    D7SurfaceGpu *gpu = surface->Gpu();
    if (!gpu) return E_OUTOFMEMORY;
    if (gpu->target) return D3D_OK;

    const DDSURFACEDESC2 &desc = surface->Desc();
    d3d9::D3DFORMAT format = D7Format(desc.ddpfPixelFormat);
    if (format == d3d9::D3DFMT_UNKNOWN || DDrawBlockBytes(desc.ddpfPixelFormat)) return DDERR_INVALIDPIXELFORMAT;
    HRESULT hr = device->CreateRenderTarget(desc.dwWidth, desc.dwHeight, format, d3d9::D3DMULTISAMPLE_NONE, 0,
                                            FALSE, &gpu->target, NULL);
    if (SUCCEEDED(hr))
        hr = device->CreateOffscreenPlainSurface(desc.dwWidth, desc.dwHeight, format, d3d9::D3DPOOL_SYSTEMMEM,
                                                 &gpu->staging, NULL);
    if (FAILED(hr)) D7Drop(gpu->target);
    gpu->target_generation = surface->Uniqueness() - 1;
    return D7Result(hr);
}

HRESULT D7Engine::Upload(DDrawSurface *surface)
{
    D7SurfaceGpu *gpu = surface->Gpu();
    const DDSURFACEDESC2 &desc = surface->Desc();
    const size_t row = (size_t)desc.dwWidth * ((desc.ddpfPixelFormat.dwRGBBitCount + 7u) / 8u);
    d3d9::D3DLOCKED_RECT locked;
    if (gpu->target_generation == surface->Uniqueness()) return D3D_OK;
    HRESULT hr = gpu->staging->LockRect(&locked, NULL, 0);
    if (FAILED(hr)) return D7Result(hr);
    for (UINT y = 0; y < desc.dwHeight; ++y)
        memcpy((uint8_t *)locked.pBits + (size_t)y * locked.Pitch, surface->Pixels() + (size_t)y * surface->Pitch(), row);
    gpu->staging->UnlockRect();
    hr = device->UpdateSurface(gpu->staging, NULL, gpu->target, NULL);
    if (SUCCEEDED(hr)) gpu->target_generation = surface->Uniqueness();
    return D7Result(hr);
}

bool D7Engine::Show(DDrawSurface *surface, const RECT &from, const RECT *to, HWND target)
{
    if (!device || chain_failed || (to && !shares_windows)) return false;
    const DDSURFACEDESC2 &desc = surface->Desc();
    if (!chain || chain_width != desc.dwWidth || chain_height != desc.dwHeight)
    {
        d3d9::D3DPRESENT_PARAMETERS pp = {};
        D7Drop(chain);
        pp.BackBufferWidth = desc.dwWidth;
        pp.BackBufferHeight = desc.dwHeight;
        pp.BackBufferFormat = d3d9::D3DFMT_X8R8G8B8;
        pp.BackBufferCount = 1;
        pp.SwapEffect = d3d9::D3DSWAPEFFECT_COPY;
        pp.hDeviceWindow = window;
        pp.Windowed = TRUE;
        pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
        chain_failed = FAILED(device->CreateAdditionalSwapChain(&pp, &chain));
        if (chain_failed) return false;
        chain_width = pp.BackBufferWidth;
        chain_height = pp.BackBufferHeight;
    }
    d3d9::IDirect3DSurface9 *back = NULL;
    if (FAILED(chain->GetBackBuffer(0, d3d9::D3DBACKBUFFER_TYPE_MONO, &back))) return false;
    HRESULT hr = device->StretchRect(surface->Gpu()->target, &from, back, &from, d3d9::D3DTEXF_POINT);
    D7Drop(back);
    if (FAILED(hr)) return false;
    /* A program may show a picture inside its scene, Direct3D 9 may not */
    const bool scene = SUCCEEDED(device->EndScene());
    hr = chain->Present(&from, to, target, NULL, 0);
    if (scene) device->BeginScene();
    chain_failed = FAILED(hr);
    return !chain_failed;
}

HRESULT D7Engine::EnsureDepth(DDrawSurface *surface)
{
    D7SurfaceGpu *gpu = surface->Gpu();
    if (!gpu) return E_OUTOFMEMORY;
    if (gpu->depth) return D3D_OK;

    const DDSURFACEDESC2 &desc = surface->Desc();
    d3d9::D3DFORMAT format = d3d9::D3DFMT_D16;
    if (desc.ddpfPixelFormat.dwFlags & DDPF_STENCILBUFFER) format = d3d9::D3DFMT_D24S8;
    else if (desc.ddpfPixelFormat.dwZBufferBitDepth > 16) format = d3d9::D3DFMT_D24X8;
    if (format == d3d9::D3DFMT_D16)
    {
        gpu->depth_lockable = SUCCEEDED(device->CreateDepthStencilSurface(desc.dwWidth, desc.dwHeight,
                                                                          d3d9::D3DFMT_D16_LOCKABLE,
                                                                          d3d9::D3DMULTISAMPLE_NONE, 0, FALSE,
                                                                          &gpu->depth, NULL));
        if (gpu->depth_lockable) return D3D_OK;
    }
    return D7Result(device->CreateDepthStencilSurface(desc.dwWidth, desc.dwHeight, format, d3d9::D3DMULTISAMPLE_NONE, 0,
                                                      FALSE, &gpu->depth, NULL));
}

DDrawSurface *D7NextLevel(DDrawSurface *surface)
{
    return surface->NextLevel();
}

static DWORD D7ReadPixel(const uint8_t *row, UINT x, UINT bytes)
{
    DWORD value = 0;
    memcpy(&value, row + (size_t)x * bytes, bytes);
    return value;
}

HRESULT D7Engine::EnsureTexture(DDrawSurface *surface, bool keyed, bool key_tested)
{
    D7SurfaceGpu *gpu = surface->Gpu();
    if (!gpu) return E_OUTOFMEMORY;

    const DDSURFACEDESC2 &desc = surface->Desc();
    const DDPIXELFORMAT &pf = desc.ddpfPixelFormat;
    DDrawPalette *palette = surface->Palette();
    UINT palette_generation = palette ? palette->Generation() : 0;
    DDCOLORKEY key = {};
    const bool blocks = DDrawBlockBytes(pf) != 0;
    keyed = keyed && (blocks || (pf.dwFlags & (DDPF_RGB | DDPF_PALETTEINDEXED8))) &&
            SUCCEEDED(surface->GetColorKeyCore(DDCKEY_SRCBLT, &key));
    const bool lift_alpha = keyed && key_tested && (pf.dwFlags & DDPF_ALPHAPIXELS);

    const UINT faces = (desc.ddsCaps.dwCaps2 & DDSCAPS2_CUBEMAP) && surface->CubeFace(5) ? 6 : 1;
    ULONGLONG generation = 0;
    UINT levels = 0;
    for (UINT face = 0; face < faces; ++face)
        for (DDrawSurface *level = faces == 1 ? surface : surface->CubeFace(face); level; level = D7NextLevel(level))
        {
            level->SyncToCpu();
            generation += level->Uniqueness();
            if (!face) ++levels;
        }

    if (gpu->texture && gpu->texture_generation == generation && gpu->texture_keyed == keyed &&
        gpu->texture_alpha_lifted == lift_alpha &&
        (!keyed || !memcmp(&gpu->texture_key, &key, sizeof(key))) &&
        gpu->texture_palette == palette && gpu->texture_palette_generation == palette_generation)
        return D3D_OK;

    d3d9::D3DFORMAT format = keyed && !blocks ? d3d9::D3DFMT_UNKNOWN : D7Format(pf);
    bool convert = format == d3d9::D3DFMT_UNKNOWN;
    UINT bytes = (pf.dwRGBBitCount + 7u) / 8u;
    if (convert)
    {
        if (!(pf.dwFlags & (DDPF_RGB | DDPF_PALETTEINDEXED8)) || bytes == 0 || bytes > 4) return DDERR_INVALIDPIXELFORMAT;
        format = d3d9::D3DFMT_A8R8G8B8;
    }

    if (gpu->texture && gpu->texture_keyed != keyed) D7Drop(gpu->texture);
    if (!gpu->texture)
    {
        HRESULT hr;
        if (faces == 6)
            hr = device->CreateCubeTexture(desc.dwWidth, levels, D3DUSAGE_DYNAMIC, format, d3d9::D3DPOOL_DEFAULT,
                                           reinterpret_cast<d3d9::IDirect3DCubeTexture9 **>(&gpu->texture), NULL);
        else
            hr = device->CreateTexture(desc.dwWidth, desc.dwHeight, levels, D3DUSAGE_DYNAMIC, format, d3d9::D3DPOOL_DEFAULT,
                                       reinterpret_cast<d3d9::IDirect3DTexture9 **>(&gpu->texture), NULL);
        if (FAILED(hr)) return D7Result(hr);
    }

    for (UINT face = 0; face < faces; ++face)
    {
        UINT index = 0;
        for (DDrawSurface *level = faces == 1 ? surface : surface->CubeFace(face); level && index < levels;
             level = D7NextLevel(level), ++index)
        {
            d3d9::D3DLOCKED_RECT locked;
            UINT width = level->Desc().dwWidth;
            d3d9::IDirect3DSurface9 *native = NULL;
            HRESULT hr = faces == 6
                ? static_cast<d3d9::IDirect3DCubeTexture9 *>(gpu->texture)->GetCubeMapSurface((d3d9::D3DCUBEMAP_FACES)face, index, &native)
                : static_cast<d3d9::IDirect3DTexture9 *>(gpu->texture)->GetSurfaceLevel(index, &native);
            if (SUCCEEDED(hr)) hr = native->LockRect(&locked, NULL, D3DLOCK_DISCARD);
            for (UINT y = 0; SUCCEEDED(hr) && y < DDrawRowCount(pf, level->Desc().dwHeight); ++y)
            {
                const uint8_t *src = level->Pixels() + (size_t)y * level->Pitch();
                uint8_t *dst = (uint8_t *)locked.pBits + (size_t)y * locked.Pitch;
                if (!convert)
                {
                    memcpy(dst, src, DDrawRowBytes(pf, width));
                    continue;
                }
                for (UINT x = 0; x < width; ++x)
                {
                    DWORD raw = D7ReadPixel(src, x, bytes);
                    DWORD color = DDrawPixelToBGRA(raw, pf, palette);
                    if (keyed && raw >= key.dwColorSpaceLowValue && raw <= key.dwColorSpaceHighValue) color &= 0x00ffffffu;
                    else if (lift_alpha && !(color >> 24)) color |= 0x01000000u;
                    ((DWORD *)dst)[x] = color;
                }
            }
            if (SUCCEEDED(hr)) hr = native->UnlockRect();
            D7Drop(native);
            if (FAILED(hr)) return D7Result(hr);
        }
    }
    gpu->texture_generation = generation;
    gpu->texture_keyed = keyed;
    gpu->texture_alpha_lifted = lift_alpha;
    gpu->texture_key = key;
    gpu->texture_palette = palette;
    gpu->texture_palette_generation = palette_generation;
    return D3D_OK;
}

D7SurfaceGpu *DDrawSurface::Gpu()
{
    if (!m_gpu) m_gpu = new (std::nothrow) D7SurfaceGpu;
    return m_gpu;
}

void DDrawSurface::ReleaseGpu()
{
    if (!m_gpu) return;
    D7Drop(m_gpu->texture);
    D7Drop(m_gpu->target);
    D7Drop(m_gpu->staging);
    D7Drop(m_gpu->depth);
    delete m_gpu;
    m_gpu = NULL;
}

static void D7FillDepth(uint8_t *pixels, UINT pitch, UINT bytes, const RECT &area, DWORD value)
{
    for (LONG y = area.top; y < area.bottom; ++y)
        for (LONG x = area.left; x < area.right; ++x)
            memcpy(pixels + (size_t)y * pitch + (size_t)x * bytes, &value, bytes);
}

/* A program can put the x87 unit in single precision, where the largest 24-bit value plus a half rounds up */
static DWORD D7DepthValue(float depth, DWORD mask)
{
    uint32_t bits;
    if (!(depth > 0.0f)) return 0;
    if (depth >= 1.0f) return mask;
    memcpy(&bits, &depth, sizeof(bits));
    const uint32_t shift = 150 - (bits >> 23);
    if (shift > 57) return 0;
    return (DWORD)(((uint64_t)((bits & 0x7fffff) | 0x800000) * mask + (1ULL << (shift - 1))) >> shift);
}

static HRESULT D7CopyDepth(D7SurfaceGpu *gpu, uint8_t *pixels, UINT pitch, const DDSURFACEDESC2 &desc, bool upload)
{
    d3d9::D3DLOCKED_RECT locked;
    HRESULT hr = gpu->depth->LockRect(&locked, NULL, upload ? 0 : D3DLOCK_READONLY);
    if (FAILED(hr)) return D7Result(hr);
    for (UINT y = 0; y < desc.dwHeight; ++y)
    {
        uint8_t *cpu = pixels + (size_t)y * pitch, *native = (uint8_t *)locked.pBits + (size_t)y * locked.Pitch;
        memcpy(upload ? native : cpu, upload ? cpu : native, (size_t)desc.dwWidth * 2);
    }
    return D7Result(gpu->depth->UnlockRect());
}

void DDrawSurface::DepthWritten()
{
    if (!(m_desc.ddsCaps.dwCaps & DDSCAPS_ZBUFFER) || !Gpu()) return;
    m_gpu->depth_written = true;
    m_gpu->depth_newer = false;
    m_gpu->depth_uniform = false;
}

HRESULT DDrawSurface::SyncToCpu()
{
    if (m_gpu && m_gpu->depth_newer && m_gpu->depth_lockable)
    {
        HRESULT hr = D7CopyDepth(m_gpu, m_pixels, m_pitch, m_desc, false);
        if (FAILED(hr)) return hr;
        for (const D7DepthClear &clear : m_gpu->depth_clears)
            D7FillDepth(m_pixels, m_pitch, 2, clear.rect, (DWORD)(clear.depth * 65535.0f + 0.5f));
        m_gpu->depth_newer = false;
    }
    if (!m_gpu || !m_gpu->target_newer) return DD_OK;

    D7Engine *engine = m_owner->Engine();
    d3d9::D3DLOCKED_RECT locked;
    HRESULT hr = engine->device->GetRenderTargetData(m_gpu->target, m_gpu->staging);
    if (SUCCEEDED(hr)) hr = m_gpu->staging->LockRect(&locked, NULL, D3DLOCK_READONLY);
    if (FAILED(hr)) return D7Result(hr);
    size_t row = (size_t)m_desc.dwWidth * ((m_desc.ddpfPixelFormat.dwRGBBitCount + 7u) / 8u);
    for (UINT y = 0; y < m_desc.dwHeight; ++y)
        memcpy(m_pixels + (size_t)y * m_pitch, (const uint8_t *)locked.pBits + (size_t)y * locked.Pitch, row);
    m_gpu->staging->UnlockRect();
    if (m_gpu->target_copied) ++m_gpu->copies_read;
    m_gpu->target_copied = false;
    m_gpu->target_newer = false;
    m_gpu->target_generation = ++m_uniqueness;
    return DD_OK;
}

/* A program that keeps reading the copies back is better off with copies made by the processor */
static const UINT D7CopiesRead = 4;

bool DDrawSurface::GpuBlt(const RECT &to, DDrawSurface *src, const RECT &from, const std::vector<RECT> &parts, DWORD flags,
                          const DDBLTFX *fx)
{
    const DWORD keys = DDBLT_KEYSRC | DDBLT_KEYSRCOVERRIDE | DDBLT_KEYDEST | DDBLT_KEYDESTOVERRIDE;
    const DWORD mirrors = DDBLTFX_MIRRORLEFTRIGHT | DDBLTFX_MIRRORUPDOWN;
    if (src == this || !src->m_gpu || !src->m_gpu->target_newer || src->m_owner != m_owner || (flags & keys) ||
        ((flags & DDBLT_DDFX) && fx && (fx->dwDDFX & mirrors)))
        return false;
    const LONG width = to.right - to.left, height = to.bottom - to.top;
    const bool scaled = width != from.right - from.left || height != from.bottom - from.top;
    if (scaled && (parts.size() != 1 || !EqualRect(&parts[0], &to))) return false;
    D7Engine *engine = m_owner->Engine();

    if (IsWindowedPrimary())
    {
        HWND window = m_clipper ? m_clipper->GetBoundHWnd() : NULL;
        POINT origin = { 0, 0 };
        if (!window || parts.size() > 4) return false;
        ClientToScreen(window, &origin);
        for (const RECT &part : parts)
        {
            RECT source = from, client = part;
            if (!scaled)
                source = { from.left + part.left - to.left, from.top + part.top - to.top,
                           from.left + part.right - to.left, from.top + part.bottom - to.top };
            OffsetRect(&client, -origin.x, -origin.y);
            if (!engine->Show(src, source, &client, window)) return false;
        }
        m_screen_read = {};
        return true;
    }

    if ((m_desc.ddsCaps.dwCaps & (DDSCAPS_SYSTEMMEMORY | DDSCAPS_TEXTURE | DDSCAPS_ZBUFFER)) ||
        !DDrawSameFormat(m_desc.ddpfPixelFormat, src->m_desc.ddpfPixelFormat) || FAILED(engine->EnsureTarget(this)) ||
        m_gpu->copies_read >= D7CopiesRead)
        return false;
    const RECT whole = { 0, 0, (LONG)m_desc.dwWidth, (LONG)m_desc.dwHeight };
    if (!m_gpu->target_newer && !(parts.size() == 1 && EqualRect(&parts[0], &whole)) && FAILED(engine->Upload(this)))
        return false;
    for (const RECT &part : parts)
    {
        RECT source = from;
        if (!scaled)
            source = { from.left + part.left - to.left, from.top + part.top - to.top,
                       from.left + part.right - to.left, from.top + part.bottom - to.top };
        /* The processor starts over from its own picture, which a failure leaves as it was */
        if (FAILED(engine->device->StretchRect(src->m_gpu->target, &source, m_gpu->target, &part, d3d9::D3DTEXF_POINT)))
        {
            if (!m_gpu->target_newer) m_gpu->target_generation = m_uniqueness - 1;
            return false;
        }
    }
    m_gpu->target_generation = ++m_uniqueness;
    m_gpu->target_newer = true;
    m_gpu->target_copied = true;
    return true;
}

bool DDrawInstance::PresentRendered(DDrawSurface *surface, HWND window)
{
    /* One presenter at a time owns the window: once Direct3D is in use it shows the pictures of the processor too */
    if (!m_engine || !m_engine->device || m_engine->chain_failed || FAILED(m_engine->EnsureTarget(surface))) return false;
    if (!surface->Gpu()->target_newer && FAILED(m_engine->Upload(surface))) return false;
    m_presenter.ReleaseAll();
    return m_engine->Show(surface, { 0, 0, (LONG)surface->Desc().dwWidth, (LONG)surface->Desc().dwHeight }, NULL, window);
}

void DDrawSurface::SwapStorage(DDrawSurface *other)
{
    const bool own_current = m_gpu && (m_gpu->target_newer || m_gpu->target_generation == m_uniqueness);
    const bool other_current = other->m_gpu && (other->m_gpu->target_newer ||
                                                other->m_gpu->target_generation == other->m_uniqueness);
    std::swap(m_pixels, other->m_pixels);
    std::swap(m_owns_pixels, other->m_owns_pixels);
    std::swap(m_pitch, other->m_pitch);
    std::swap(m_gpu, other->m_gpu);
    m_desc.lPitch = (LONG)m_pitch;
    other->m_desc.lPitch = (LONG)other->m_pitch;
    ++m_uniqueness;
    ++other->m_uniqueness;
    auto adopt = [](DDrawSurface *surface, bool current)
    {
        if (!surface->m_gpu) return;
        surface->m_gpu->target_generation = current ? surface->m_uniqueness : surface->m_uniqueness - 1;
        surface->m_gpu->texture_generation = ~0ull;
    };
    adopt(this, other_current);
    adopt(other, own_current);
}

bool DDrawInstance::SupportsTexture(const DDPIXELFORMAT &pf)
{
    D7Engine *engine = Engine();
    d3d9::D3DFORMAT format = D7Format(pf);
    return engine && format != d3d9::D3DFMT_UNKNOWN && engine->OpenCore() &&
           SUCCEEDED(engine->core->CheckDeviceFormat(0, d3d9::D3DDEVTYPE_HAL, d3d9::D3DFMT_X8R8G8B8, 0,
                                                     d3d9::D3DRTYPE_TEXTURE, format));
}

HRESULT DDrawSurface::DepthFill(DWORD value, const RECT *rect)
{
    if (!(m_desc.ddsCaps.dwCaps & DDSCAPS_ZBUFFER)) return DDERR_INVALIDPARAMS;
    D7SurfaceGpu *gpu = Gpu();
    if (!gpu) return E_OUTOFMEMORY;

    const DDPIXELFORMAT &pf = m_desc.ddpfPixelFormat;
    const UINT bytes = pf.dwZBufferBitDepth / 8;
    const RECT area = rect ? *rect : RECT{ 0, 0, (LONG)m_desc.dwWidth, (LONG)m_desc.dwHeight };
    D7FillDepth(m_pixels, m_pitch, bytes, area, value);
    DWORD mask = pf.dwZBitMask ? pf.dwZBitMask : (pf.dwZBufferBitDepth <= 16 ? 0xffffu : 0xffffffu);
    D7DepthClear clear;
    clear.depth = (float)((double)(value & mask) / (double)mask);
    clear.rect = area;
    const bool whole = clear.rect.left <= 0 && clear.rect.top <= 0 &&
                       clear.rect.right >= (LONG)m_desc.dwWidth && clear.rect.bottom >= (LONG)m_desc.dwHeight;
    gpu->QueueDepthClear(clear, whole);
    if (whole) gpu->depth_written = gpu->depth_newer = false;
    return DD_OK;
}

HRESULT DDrawSurface::DepthBlt(const RECT *dst_rect, DDrawSurface *src, const RECT *src_rect)
{
    RECT dst_full = { 0, 0, (LONG)m_desc.dwWidth, (LONG)m_desc.dwHeight };
    RECT src_full = { 0, 0, (LONG)src->m_desc.dwWidth, (LONG)src->m_desc.dwHeight };
    RECT dr = dst_rect ? *dst_rect : dst_full;
    RECT sr = src_rect ? *src_rect : src_full;
    if (dr.left >= dr.right || dr.top >= dr.bottom || sr.left >= sr.right || sr.top >= sr.bottom ||
        dr.left < 0 || dr.top < 0 || dr.right > dst_full.right || dr.bottom > dst_full.bottom ||
        sr.left < 0 || sr.top < 0 || sr.right > src_full.right || sr.bottom > src_full.bottom)
        return DDERR_INVALIDRECT;
    if (src == this) return DD_OK;

    D7SurfaceGpu *to = Gpu(), *from = src->Gpu();
    if (!to || !from) return E_OUTOFMEMORY;
    bool whole = EqualRect(&dr, &dst_full);
    if (from->depth_uniform)
    {
        const DDPIXELFORMAT &pf = m_desc.ddpfPixelFormat;
        const DWORD mask = pf.dwZBitMask ? pf.dwZBitMask : (pf.dwZBufferBitDepth <= 16 ? 0xffffu : 0xffffffu);
        return DepthFill(D7DepthValue(from->depth_value, mask), &dr);
    }
    if (!from->depth && from->depth_clears.empty() && !from->depth_written) return DD_OK;

    if (!whole || !EqualRect(&sr, &src_full) || !EqualRect(&src_full, &dst_full) || !from->depth_clears.empty() ||
        !from->depth || from->depth_written)
    {
        /* FIXME: 24 and 32 bit depth values are dropped here, Direct3D 9 only copies those as whole surfaces */
        if (m_desc.ddpfPixelFormat.dwZBufferBitDepth != 16 || src->m_desc.ddpfPixelFormat.dwZBufferBitDepth != 16)
            return DD_OK;
        return CopyDepth(dr, src, sr);
    }
    D7Engine *engine = m_owner->Engine();
    HRESULT hr = engine ? engine->EnsureDepth(this) : E_OUTOFMEMORY;
    if (FAILED(hr)) return hr;
    hr = engine->device->StretchRect(from->depth, NULL, to->depth, NULL, d3d9::D3DTEXF_NONE);
    if (FAILED(hr)) return D7Result(hr);
    to->depth_clears.clear();
    to->depth_uniform = false;
    to->depth_written = false;
    to->depth_newer = true;
    return DD_OK;
}

HRESULT DDrawSurface::CopyDepth(const RECT &to, DDrawSurface *src, const RECT &from)
{
    HRESULT hr = src->SyncToCpu();
    if (SUCCEEDED(hr)) hr = SyncToCpu();
    if (FAILED(hr)) return hr;
    const int64_t w = to.right - to.left, h = to.bottom - to.top;
    for (LONG y = to.top; y < to.bottom; ++y)
    {
        const LONG sy = from.top + (LONG)((int64_t)(y - to.top) * (from.bottom - from.top) / h);
        for (LONG x = to.left; x < to.right; ++x)
        {
            const LONG sx = from.left + (LONG)((int64_t)(x - to.left) * (from.right - from.left) / w);
            memcpy(m_pixels + (size_t)y * m_pitch + (size_t)x * 2, src->m_pixels + (size_t)sy * src->m_pitch + (size_t)sx * 2, 2);
        }
    }
    DepthWritten();
    return DD_OK;
}

UINT D7VertexSize(DWORD fvf)
{
    UINT size = 0;
    switch (fvf & 0x400e)
    {
        case D3DFVF_XYZ: size = 12; break;
        case D3DFVF_XYZRHW: size = 16; break;
        case D3DFVF_XYZB1: size = 16; break;
        case D3DFVF_XYZB2: size = 20; break;
        case D3DFVF_XYZB3: size = 24; break;
        case D3DFVF_XYZB4: size = 28; break;
        case D3DFVF_XYZB5: size = 32; break;
        default: return 0;
    }
    if (fvf & D3DFVF_NORMAL) size += 12;
    if (fvf & D3DFVF_RESERVED1) size += 4;
    if (fvf & D3DFVF_DIFFUSE) size += 4;
    if (fvf & D3DFVF_SPECULAR) size += 4;
    static const UINT floats[4] = { 2, 3, 4, 1 };
    for (UINT i = 0; i < ((fvf >> 8) & 15u) && i < 8; ++i) size += 4 * floats[(fvf >> (16 + 2 * i)) & 3u];
    return size;
}

static std::vector<uint8_t> D7Pack(DWORD fvf, const D3DDRAWPRIMITIVESTRIDEDDATA *data, DWORD count)
{
    UINT stride = D7VertexSize(fvf), offset = 0;
    std::vector<uint8_t> packed((size_t)count * stride);
    auto pack = [&](const D3DDP_PTRSTRIDE &from, UINT size)
    {
        for (DWORD i = 0; from.lpvData && i < count; ++i)
            memcpy(&packed[(size_t)i * stride + offset], (const uint8_t *)from.lpvData + (size_t)i * from.dwStride, size);
        offset += size;
    };
    pack(data->position, D7VertexSize(fvf & 0x400e));
    if (fvf & D3DFVF_NORMAL) pack(data->normal, 12);
    if (fvf & D3DFVF_RESERVED1) offset += 4;
    if (fvf & D3DFVF_DIFFUSE) pack(data->diffuse, 4);
    if (fvf & D3DFVF_SPECULAR) pack(data->specular, 4);
    static const UINT floats[4] = { 2, 3, 4, 1 };
    for (UINT i = 0; i < ((fvf >> 8) & 15u) && i < 8; ++i)
        pack(data->textureCoords[i], 4 * floats[(fvf >> (16 + 2 * i)) & 3u]);
    return packed;
}

HRESULT D7VertexBuffer::Process(DWORD op, DWORD dst_index, DWORD count, DWORD in_fvf, const uint8_t *in,
                                D7Device *device, bool light)
{
    if (!(op & D3DVOP_TRANSFORM) || !Holds(dst_index, count)) return DDERR_INVALIDPARAMS;
    return device->Process(in_fvf, in, count, m_desc.dwFVF, Vertices(dst_index), Vertices(m_desc.dwNumVertices), light);
}

STDMETHODIMP D7VertexBuffer::ProcessVertices(DWORD op, DWORD dst_index, DWORD count, LPDIRECT3DVERTEXBUFFER7 src,
                                             DWORD src_index, LPDIRECT3DDEVICE7 device, DWORD)
{
    if (!src || !device) return DDERR_INVALIDPARAMS;
    D7VertexBuffer *from = static_cast<D7VertexBuffer *>(src);
    if (!from->Holds(src_index, count)) return DDERR_INVALIDPARAMS;
    return Process(op, dst_index, count, from->Fvf(), from->Vertices(src_index), static_cast<D7Device *>(device),
                   (op & D3DVOP_LIGHT) != 0);
}

STDMETHODIMP D7VertexBuffer::ProcessVerticesStrided(DWORD op, DWORD dst_index, DWORD count,
                                                    LPD3DDRAWPRIMITIVESTRIDEDDATA data, DWORD fvf,
                                                    LPDIRECT3DDEVICE7 device, DWORD)
{
    if (!data || !device || !D7VertexSize(fvf)) return DDERR_INVALIDPARAMS;
    std::vector<uint8_t> packed = D7Pack(fvf, data, count);
    return Process(op, dst_index, count, fvf, packed.data(), static_cast<D7Device *>(device),
                   (op & D3DVOP_LIGHT) != 0);
}

STDMETHODIMP D7VertexBuffer::V6::ProcessVertices(DWORD op, DWORD dst_index, DWORD count, LPDIRECT3DVERTEXBUFFER src,
                                                 DWORD src_index, LPDIRECT3DDEVICE3 device, DWORD)
{
    D7VertexBuffer *from = FromV6(src);
    if (!from || !device || !from->Holds(src_index, count)) return DDERR_INVALIDPARAMS;
    bool lit = false;
    D7Device *core = LegacyCore(device, &lit);
    return p->Process(op, dst_index, count, from->Fvf(), from->Vertices(src_index), core,
                      (op & D3DVOP_LIGHT) && lit && (from->Fvf() & D3DFVF_NORMAL));
}

DWORD D7Device::FogFactor(const float position[3], const D7Matrix &world_view) const
{
    float at[3], start, end, density, factor;
    for (UINT i = 0; i < 3; ++i)
        at[i] = position[0] * world_view.m[0][i] + position[1] * world_view.m[1][i] + position[2] * world_view.m[2][i] +
                world_view.m[3][i];
    const float distance = m_render[D3DRENDERSTATE_RANGEFOGENABLE] ? sqrtf(at[0] * at[0] + at[1] * at[1] + at[2] * at[2])
                                                                   : fabsf(at[2]);
    memcpy(&start, &m_render[D3DRENDERSTATE_FOGSTART], sizeof(start));
    memcpy(&end, &m_render[D3DRENDERSTATE_FOGEND], sizeof(end));
    memcpy(&density, &m_render[D3DRENDERSTATE_FOGDENSITY], sizeof(density));
    switch (m_render[D3DRENDERSTATE_FOGVERTEXMODE])
    {
        case D3DFOG_EXP: factor = expf(-distance * density); break;
        case D3DFOG_EXP2: factor = expf(-distance * density * distance * density); break;
        default: factor = end != start ? (end - distance) / (end - start) : distance < end ? 1.0f : 0.0f; break;
    }
    factor = factor > 0.0f ? (factor < 1.0f ? factor : 1.0f) : 0.0f;
    return (DWORD)(factor * 255.0f + 0.5f);
}

HRESULT D7Device::CombinedMatrix(D7Matrix *world_view, D7Matrix *combined)
{
    D7Matrix world, view, projection;
    HRESULT hr = GetTransform(D3DTRANSFORMSTATE_WORLD, (LPD3DMATRIX)&world);
    if (SUCCEEDED(hr)) hr = GetTransform(D3DTRANSFORMSTATE_VIEW, (LPD3DMATRIX)&view);
    if (SUCCEEDED(hr)) hr = GetTransform(D3DTRANSFORMSTATE_PROJECTION, (LPD3DMATRIX)&projection);
    if (FAILED(hr)) return hr;
    *world_view = D7Multiply(world, view);
    *combined = D7Multiply(*world_view, projection);
    return D3D_OK;
}

HRESULT D7Device::Process(DWORD in_fvf, const uint8_t *in_base, DWORD count, DWORD out_fvf, uint8_t *out_base,
                          const uint8_t *end, bool light)
{
    if ((in_fvf & D3DFVF_POSITION_MASK) == D3DFVF_XYZRHW) return D3DERR_INVALIDVERTEXFORMAT;
    D7Matrix world_view, combined;
    D3DVIEWPORT7 viewport = m_viewport;
    HRESULT hr = CombinedMatrix(&world_view, &combined);
    if (SUCCEEDED(hr) && light) hr = PrepareLights();
    if (FAILED(hr)) return hr;
    const float (*m)[4] = combined.m;

    float half_width = viewport.dwWidth * 0.5f, half_height = viewport.dwHeight * 0.5f;
    const float depth_range = viewport.dvMaxZ - viewport.dvMinZ;

    UINT in_position = D7VertexSize(in_fvf & D3DFVF_POSITION_MASK);
    UINT out_position = D7VertexSize(out_fvf & D3DFVF_POSITION_MASK);
    UINT in_extra = in_position + ((in_fvf & D3DFVF_NORMAL) ? 12 : 0) + ((in_fvf & D3DFVF_RESERVED1) ? 4 : 0);
    UINT out_extra = out_position + ((out_fvf & D3DFVF_NORMAL) ? 12 : 0) + ((out_fvf & D3DFVF_RESERVED1) ? 4 : 0);
    UINT in_stride = D7VertexSize(in_fvf), out_stride = D7VertexSize(out_fvf);
    static const UINT floats[4] = { 2, 3, 4, 1 };

    for (DWORD i = 0; i < count; ++i)
    {
        const uint8_t *in = in_base + (size_t)i * in_stride;
        uint8_t *out = out_base + (size_t)i * out_stride;
        float p[3], clip[4];
        memcpy(p, in, sizeof(p));
        for (UINT j = 0; j < 4; ++j) clip[j] = p[0] * m[0][j] + p[1] * m[1][j] + p[2] * m[2][j] + m[3][j];
        float rhw = clip[3] != 0.0f ? 1.0f / clip[3] : 2097152.0f;
        float screen[4] =
        {
            viewport.dwX + (clip[0] + clip[3]) * rhw * half_width,
            viewport.dwY + viewport.dwHeight - (clip[1] + clip[3]) * rhw * half_height,
            viewport.dvMinZ + clip[2] * rhw * depth_range,
            rhw,
        };
        memcpy(out, screen, (size_t)(end - out) < sizeof(screen) ? (size_t)(end - out) : sizeof(screen));

        UINT in_at = in_extra, out_at = out_extra;
        const DWORD colors[2] = { D3DFVF_DIFFUSE, D3DFVF_SPECULAR };
        DWORD values[2] = { 0xffffffffu, 0 };
        for (UINT c = 0; c < 2; ++c)
            if (in_fvf & colors[c]) { memcpy(&values[c], in + in_at, 4); in_at += 4; }
        if (light)
        {
            float normal[3] = {};
            DWORD lit[2];
            if (in_fvf & D3DFVF_NORMAL) memcpy(normal, in + in_position, sizeof(normal));
            LightVertex(p, normal, values, in_fvf, lit);
            memcpy(values, lit, sizeof(values));
        }
        if (m_render[D3DRENDERSTATE_FOGENABLE] && m_render[D3DRENDERSTATE_FOGVERTEXMODE] != D3DFOG_NONE)
            values[1] = (values[1] & 0xffffffu) | FogFactor(p, world_view) << 24;
        for (UINT c = 0; c < 2; ++c)
            if (out_fvf & colors[c]) { memcpy(out + out_at, &values[c], 4); out_at += 4; }
        UINT in_sets = (in_fvf >> 8) & 15u, out_sets = (out_fvf >> 8) & 15u;
        for (UINT set = 0; set < out_sets && set < 8; ++set)
        {
            UINT in_size = set < in_sets ? 4 * floats[(in_fvf >> (16 + 2 * set)) & 3u] : 0;
            UINT out_size = 4 * floats[(out_fvf >> (16 + 2 * set)) & 3u];
            memset(out + out_at, 0, out_size);
            memcpy(out + out_at, in + in_at, in_size < out_size ? in_size : out_size);
            in_at += in_size;
            out_at += out_size;
        }
    }
    return D3D_OK;
}

static float D7Dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

static void D7Normalize(float v[3])
{
    float length = sqrtf(D7Dot(v, v));
    if (length == 0.0f) return;
    for (UINT i = 0; i < 3; ++i) v[i] /= length;
}

static bool D7Invert(const D7Matrix &matrix, D7Matrix *inverse)
{
    float work[4][8] = {};
    for (UINT i = 0; i < 4; ++i)
    {
        memcpy(work[i], matrix.m[i], sizeof(matrix.m[i]));
        work[i][4 + i] = 1.0f;
    }
    for (UINT column = 0; column < 4; ++column)
    {
        UINT pivot = column;
        for (UINT i = column + 1; i < 4; ++i)
            if (fabsf(work[i][column]) > fabsf(work[pivot][column])) pivot = i;
        const float scale = work[pivot][column];
        if (scale == 0.0f) return false;
        for (UINT j = 0; j < 8; ++j)
        {
            const float value = work[pivot][j] / scale;
            work[pivot][j] = work[column][j];
            work[column][j] = value;
        }
        for (UINT i = 0; i < 4; ++i)
        {
            const float factor = work[i][column];
            if (i == column || factor == 0.0f) continue;
            for (UINT j = 0; j < 8; ++j) work[i][j] -= factor * work[column][j];
        }
    }
    for (UINT i = 0; i < 4; ++i) memcpy(inverse->m[i], work[i] + 4, sizeof(inverse->m[i]));
    return true;
}

HRESULT D7Device::PrepareLights()
{
    D7Matrix combined, view, world, inverse;
    HRESULT hr = CombinedMatrix(&m_lighting.world_view, &combined);
    if (SUCCEEDED(hr)) hr = GetTransform(D3DTRANSFORMSTATE_VIEW, (LPD3DMATRIX)&view);
    if (SUCCEEDED(hr)) hr = GetTransform(D3DTRANSFORMSTATE_WORLD, (LPD3DMATRIX)&world);
    if (SUCCEEDED(hr)) hr = GetMaterial(&m_lighting.material);
    if (FAILED(hr)) return hr;
    m_lighting.legacy = m_legacy;
    if (m_legacy || m_lighting.material.power != 0.0f) m_lighting.power = m_lighting.material.power;

    /* The versions before 7 light in the space of the object, with the rows of the world matrix made unit length */
    float rows[3][3] = {}, camera[4][3] = {};
    memset(m_lighting.normal, 0, sizeof(m_lighting.normal));
    memset(m_lighting.eye, 0, sizeof(m_lighting.eye));
    m_lighting.away[0] = m_lighting.away[1] = 0.0f;
    m_lighting.away[2] = -1.0f;
    if (m_legacy)
    {
        memset(&m_lighting.world_view, 0, sizeof(m_lighting.world_view));
        for (UINT i = 0; i < 3; ++i)
        {
            memcpy(rows[i], world.m[i], sizeof(rows[i]));
            m_lighting.world_view.m[i][i] = sqrtf(D7Dot(rows[i], rows[i]));
            m_lighting.normal[i][i] = 1.0f;
            D7Normalize(rows[i]);
        }
        if (D7Invert(view, &inverse))
            for (UINT i = 0; i < 4; ++i) memcpy(camera[i], inverse.m[i], sizeof(camera[i]));
        for (UINT j = 0; j < 3; ++j)
        {
            camera[2][j] = -camera[2][j];
            camera[3][j] -= world.m[3][j];
        }
        for (UINT i = 0; i < 3; ++i)
        {
            m_lighting.away[i] = D7Dot(rows[i], camera[2]);
            m_lighting.eye[i] = D7Dot(rows[i], camera[3]);
        }
        D7Normalize(m_lighting.away);
    }
    else if (D7Invert(m_lighting.world_view, &inverse))
        for (UINT i = 0; i < 3; ++i)
            for (UINT j = 0; j < 3; ++j) m_lighting.normal[i][j] = inverse.m[j][i];

    std::vector<D3DLIGHT7> active;
    std::vector<DWORD> seen;
    for (DWORD index : m_lights)
    {
        BOOL enabled = FALSE;
        D3DLIGHT7 light;
        bool known = false;
        for (DWORD other : seen) known = known || other == index;
        if (known || FAILED(GetLightEnable(index, &enabled)) || !enabled || FAILED(GetLight(index, &light))) continue;
        seen.push_back(index);
        active.push_back(light);
    }
    m_lighting.lights.clear();
    for (D3DLIGHT7 light : m_legacy ? m_legacy_lights : active)
    {
        if (!light.dltType) continue;
        float position[3] = { light.dvPosition.x, light.dvPosition.y, light.dvPosition.z };
        float direction[3] = { light.dvDirection.x, light.dvDirection.y, light.dvDirection.z };
        float to[3], along[3];
        for (UINT j = 0; j < 3 && m_legacy; ++j) position[j] -= world.m[3][j];
        for (UINT j = 0; j < 3; ++j)
        {
            if (m_legacy)
            {
                along[j] = D7Dot(rows[j], direction);
                to[j] = D7Dot(rows[j], position);
                continue;
            }
            along[j] = direction[0] * view.m[0][j] + direction[1] * view.m[1][j] + direction[2] * view.m[2][j];
            to[j] = position[0] * view.m[0][j] + position[1] * view.m[1][j] + position[2] * view.m[2][j] + view.m[3][j];
        }
        if (light.dltType == D3DLIGHT_PARALLELPOINT)
        {
            light.dltType = D3DLIGHT_DIRECTIONAL;
            for (UINT j = 0; j < 3; ++j) along[j] = m_lighting.world_view.m[3][j] - to[j];
        }
        D7Normalize(along);
        light.dvPosition.x = to[0];
        light.dvPosition.y = to[1];
        light.dvPosition.z = to[2];
        light.dvDirection.x = along[0];
        light.dvDirection.y = along[1];
        light.dvDirection.z = along[2];
        m_lighting.lights.push_back(light);
    }

    DWORD ambient = m_render[D3DRENDERSTATE_AMBIENT];
    for (UINT i = 0; i < 3; ++i) m_lighting.ambient[i] = ((ambient >> (16 - 8 * i)) & 0xff) / 255.0f;
    m_lighting.ambient[3] = 0.0f;
    m_lighting.source[0] = m_render[D3DRENDERSTATE_DIFFUSEMATERIALSOURCE];
    m_lighting.source[1] = m_render[D3DRENDERSTATE_SPECULARMATERIALSOURCE];
    m_lighting.source[2] = m_render[D3DRENDERSTATE_AMBIENTMATERIALSOURCE];
    m_lighting.source[3] = m_render[D3DRENDERSTATE_EMISSIVEMATERIALSOURCE];
    m_lighting.vertex_colors = m_render[D3DRENDERSTATE_COLORVERTEX] != 0;
    m_lighting.specular = m_render[D3DRENDERSTATE_SPECULARENABLE] != 0;
    m_lighting.local_viewer = m_render[D3DRENDERSTATE_LOCALVIEWER] != 0;
    m_lighting.normalize = m_render[D3DRENDERSTATE_NORMALIZENORMALS] != 0;
    return D3D_OK;
}

static DWORD D7PackColor(const float rgb[3], float alpha)
{
    DWORD packed = 0;
    const float all[4] = { alpha, rgb[0], rgb[1], rgb[2] };
    for (float value : all)
    {
        float clamped = value > 0.0f ? (value < 1.0f ? value : 1.0f) : 0.0f;
        packed = (packed << 8) | (DWORD)(clamped * 255.0f + 0.5f);
    }
    return packed;
}

void D7Device::LightVertex(const float position[3], const float normal[3], const DWORD vertex[2], DWORD has,
                           DWORD out[2]) const
{
    const D7Lighting &state = m_lighting;
    const float (*m)[4] = state.world_view.m;
    float at[3], n[3];
    for (UINT j = 0; j < 3; ++j)
    {
        at[j] = position[0] * m[0][j] + position[1] * m[1][j] + position[2] * m[2][j] + m[3][j];
        n[j] = normal[0] * state.normal[0][j] + normal[1] * state.normal[1][j] + normal[2] * state.normal[2][j];
    }
    if (state.normalize && !state.legacy) D7Normalize(n);

    const D3DCOLORVALUE *materials[4] = { &state.material.diffuse, &state.material.specular, &state.material.ambient,
                                          &state.material.emissive };
    float colors[4][4];
    for (UINT i = 0; i < 4; ++i)
    {
        memcpy(colors[i], materials[i], sizeof(colors[i]));
        DWORD source = state.vertex_colors ? state.source[i] : D3DMCS_MATERIAL;
        if (source != D3DMCS_COLOR1 && source != D3DMCS_COLOR2) continue;
        UINT which = source == D3DMCS_COLOR1 ? 0 : 1;
        if (!(has & (which ? D3DFVF_SPECULAR : D3DFVF_DIFFUSE))) continue;
        for (UINT c = 0; c < 4; ++c) colors[i][c] = ((vertex[which] >> (c == 3 ? 24 : 16 - 8 * c)) & 0xff) / 255.0f;
    }

    float ambient[3], diffuse[3] = {}, specular[3] = {};
    memcpy(ambient, state.ambient, sizeof(ambient));
    for (const D3DLIGHT7 &light : state.lights)
    {
        float to[3], strength = 1.0f;
        const float along[3] = { light.dvDirection.x, light.dvDirection.y, light.dvDirection.z };
        if (light.dltType == D3DLIGHT_DIRECTIONAL)
            for (UINT i = 0; i < 3; ++i) to[i] = -along[i];
        else
        {
            to[0] = light.dvPosition.x - at[0];
            to[1] = light.dvPosition.y - at[1];
            to[2] = light.dvPosition.z - at[2];
            float distance = sqrtf(D7Dot(to, to));
            if (distance > light.dvRange) continue;
            D7Normalize(to);
            const float reach = !state.legacy ? distance : light.dvRange > 0.0f ? (light.dvRange - distance) / light.dvRange : 0.0f;
            const float fade = light.dvAttenuation0 + reach * (light.dvAttenuation1 + reach * light.dvAttenuation2);
            if (state.legacy) strength = fade;
            else if (fade > 0.0f) strength = 1.0f / fade;
            if (strength <= 0.0f || (state.legacy && light.dvRange <= 0.0f)) continue;
            if (light.dltType == D3DLIGHT_SPOT)
            {
                float rho = -D7Dot(to, along);
                float inner = cosf(light.dvTheta * 0.5f), outer = cosf(light.dvPhi * 0.5f);
                if (rho <= outer) continue;
                if (rho < inner) strength *= powf((rho - outer) / (inner - outer), light.dvFalloff);
            }
        }

        const float *la = (const float *)&light.dcvAmbient, *ld = (const float *)&light.dcvDiffuse;
        const float *ls = (const float *)&light.dcvSpecular;
        float facing = D7Dot(n, to);
        for (UINT i = 0; i < 3; ++i) ambient[i] += la[i] * strength;
        if (facing <= 0.0f) continue;
        for (UINT i = 0; i < 3; ++i) diffuse[i] += ld[i] * facing * strength;
        if (!state.specular || (state.legacy && state.power == 0.0f)) continue;

        float half[3] = { state.away[0], state.away[1], state.away[2] };
        if (state.local_viewer)
        {
            for (UINT i = 0; i < 3; ++i) half[i] = state.eye[i] - at[i];
            D7Normalize(half);
        }
        for (UINT i = 0; i < 3; ++i) half[i] += to[i];
        D7Normalize(half);
        float shine = D7Dot(n, half);
        if (shine <= 0.0f) continue;
        shine = powf(shine, state.power) * strength;
        for (UINT i = 0; i < 3; ++i) specular[i] += ls[i] * shine;
    }

    float first[3], second[3];
    for (UINT i = 0; i < 3; ++i)
    {
        first[i] = colors[3][i] + colors[2][i] * ambient[i] + colors[0][i] * diffuse[i];
        second[i] = colors[1][i] * specular[i];
    }
    out[0] = D7PackColor(first, colors[0][3]);
    out[1] = D7PackColor(second, state.specular && !state.legacy ? colors[1][3] : 0.0f);
}

void D7Device::Count(D3DPRIMITIVETYPE type, DWORD primitives, DWORD vertices)
{
    if (type == D3DPT_POINTLIST) m_stats.dwPointsDrawn += primitives;
    else if (type == D3DPT_LINELIST || type == D3DPT_LINESTRIP) m_stats.dwLinesDrawn += primitives;
    else m_stats.dwTrianglesDrawn += primitives;
    m_stats.dwVerticesProcessed += vertices;
}

static bool D7NativeRenderState(DWORD state)
{
    switch (state)
    {
        case 7: case 8: case 9: case 14: case 15: case 16: case 19: case 20: case 22: case 23: case 24: case 25:
        case 26: case 27: case 28: case 29: case 34: case 35: case 36: case 37: case 38: case 48: case 136: case 137:
        case 139: case 140: case 141: case 142: case 143: case 145: case 146: case 147: case 148: case 151: case 152:
            return true;
        default:
            return (state >= 52 && state <= 60) || (state >= 128 && state <= 135);
    }
}

static bool D7RetiredState(DWORD state)
{
    return state >= D7RenderStates || state == D3DRENDERSTATE_TEXTUREHANDLE || state == D3DRENDERSTATE_TEXTUREMAPBLEND;
}

static d3d9::D3DTRANSFORMSTATETYPE D7Transform(DWORD state)
{
    if (state == D3DTRANSFORMSTATE_WORLD) return (d3d9::D3DTRANSFORMSTATETYPE)256;
    if (state >= D3DTRANSFORMSTATE_WORLD1 && state <= D3DTRANSFORMSTATE_WORLD3)
        return (d3d9::D3DTRANSFORMSTATETYPE)(257 + state - D3DTRANSFORMSTATE_WORLD1);
    return (d3d9::D3DTRANSFORMSTATETYPE)state;
}

static bool D7ValidTransform(DWORD state)
{
    return (state >= 1 && state <= 6) || (state >= 16 && state <= 23);
}

bool D7SoftwareDevice(REFIID guid)
{
    return IsEqualGUID(guid, IID_IDirect3DRGBDevice) || IsEqualGUID(guid, IID_IDirect3DMMXDevice) ||
           IsEqualGUID(guid, IID_IDirect3DRampDevice);
}

bool D7RemovedDevice(REFIID guid)
{
    return IsEqualGUID(guid, IID_IDirect3DRefDevice) || IsEqualGUID(guid, IID_IDirect3DNullDevice);
}

void D7FillCaps(const d3d9::D3DCAPS9 &from, const GUID &guid, D3DDEVICEDESC7 *to)
{
    memset(to, 0, sizeof(*to));
    to->dwDevCaps = (from.DevCaps & 0x000bbff0u) | D3DDEVCAPS_FLOATTLVERTEX | D3DDEVCAPS_DRAWPRIMTLVERTEX |
                    D3DDEVCAPS_EXECUTESYSTEMMEMORY | D3DDEVCAPS_TLVERTEXSYSTEMMEMORY | D3DDEVCAPS_TEXTUREVIDEOMEMORY |
                    D3DDEVCAPS_DRAWPRIMITIVES2 | D3DDEVCAPS_DRAWPRIMITIVES2EX | D3DDEVCAPS_HWRASTERIZATION;
    if (IsEqualGUID(guid, IID_IDirect3DHALDevice)) to->dwDevCaps &= ~D3DDEVCAPS_HWTRANSFORMANDLIGHT;
    if (D7SoftwareDevice(guid))
        to->dwDevCaps &= ~(D3DDEVCAPS_HWTRANSFORMANDLIGHT | D3DDEVCAPS_HWRASTERIZATION | D3DDEVCAPS_DRAWPRIMITIVES2EX);

    D3DPRIMCAPS &tri = to->dpcTriCaps;
    tri.dwSize = sizeof(tri);
    tri.dwMiscCaps = from.PrimitiveMiscCaps & (D3DPMISCCAPS_MASKZ | D3DPMISCCAPS_CULLNONE | D3DPMISCCAPS_CULLCW |
                                               D3DPMISCCAPS_CULLCCW);
    tri.dwRasterCaps = (from.RasterCaps & 0x003f2191u) | D3DPRASTERCAPS_SUBPIXEL | D3DPRASTERCAPS_ZBIAS;
    tri.dwZCmpCaps = from.ZCmpCaps & 0xffu;
    tri.dwSrcBlendCaps = from.SrcBlendCaps & 0x1fffu;
    tri.dwDestBlendCaps = from.DestBlendCaps & 0x1fffu;
    tri.dwAlphaCmpCaps = from.AlphaCmpCaps & 0xffu;
    tri.dwShadeCaps = D3DPSHADECAPS_COLORFLATRGB | D3DPSHADECAPS_COLORGOURAUDRGB | D3DPSHADECAPS_SPECULARFLATRGB |
                      D3DPSHADECAPS_SPECULARGOURAUDRGB | D3DPSHADECAPS_ALPHAFLATBLEND | D3DPSHADECAPS_ALPHAGOURAUDBLEND |
                      D3DPSHADECAPS_FOGFLAT | D3DPSHADECAPS_FOGGOURAUD;
    tri.dwTextureCaps = (from.TextureCaps & 0x167u) | D3DPTEXTURECAPS_TRANSPARENCY;
    tri.dwTextureFilterCaps = (from.TextureFilterCaps & 0x07030700u) | 0x3fu;
    tri.dwTextureBlendCaps = D3DPTBLENDCAPS_DECAL | D3DPTBLENDCAPS_MODULATE | D3DPTBLENDCAPS_DECALALPHA |
                             D3DPTBLENDCAPS_MODULATEALPHA | D3DPTBLENDCAPS_COPY | D3DPTBLENDCAPS_ADD;
    tri.dwTextureAddressCaps = from.TextureAddressCaps & 0x1fu;
    to->dpcLineCaps = tri;

    to->dwDeviceRenderBitDepth = DDBD_16 | DDBD_32;
    to->dwDeviceZBufferBitDepth = DDBD_16 | DDBD_24 | DDBD_32;
    to->dwMinTextureWidth = 1;
    to->dwMinTextureHeight = 1;
    to->dwMaxTextureWidth = from.MaxTextureWidth;
    to->dwMaxTextureHeight = from.MaxTextureHeight;
    to->dwMaxTextureRepeat = from.MaxTextureRepeat;
    to->dwMaxTextureAspectRatio = from.MaxTextureAspectRatio;
    to->dwMaxAnisotropy = from.MaxAnisotropy;
    to->dvGuardBandLeft = from.GuardBandLeft;
    to->dvGuardBandTop = from.GuardBandTop;
    to->dvGuardBandRight = from.GuardBandRight;
    to->dvGuardBandBottom = from.GuardBandBottom;
    to->dvExtentsAdjust = from.ExtentsAdjust;
    to->dwStencilCaps = from.StencilCaps & 0xffu;
    to->dwFVFCaps = from.FVFCaps & 0x0008ffffu;
    to->dwTextureOpCaps = from.TextureOpCaps & 0x00ffffffu;
    to->wMaxTextureBlendStages = (WORD)from.MaxTextureBlendStages;
    to->wMaxSimultaneousTextures = (WORD)from.MaxSimultaneousTextures;
    to->dwMaxActiveLights = from.MaxActiveLights;
    to->dvMaxVertexW = from.MaxVertexW;
    to->deviceGUID = guid;
    to->wMaxUserClipPlanes = (WORD)from.MaxUserClipPlanes;
    to->wMaxVertexBlendMatrices = (WORD)from.MaxVertexBlendMatrices;
    to->dwVertexProcessingCaps = from.VertexProcessingCaps & 0x3fu;
}

D7Device::D7Device(DDrawInstance *owner, const GUID &guid, DDrawSurface *target, IUnknown *target_face)
    : m_owner(owner), m_engine(owner->Engine()), m_guid(guid), m_target(target), m_target_face(target_face)
{
    m_stats.dwSize = sizeof(m_stats);
    m_owner->AddRefCore();
    if (m_target_face) m_target_face->AddRef();
}

D7Device::~D7Device()
{
    if (m_recording) DropBlock(m_recording);
    for (D7Block *block : m_blocks)
        if (block) DropBlock(block);
    if (Native())
    {
        MakeCurrent();
        if (m_in_scene) Native()->EndScene();
        for (DWORD index : m_lights) Native()->LightEnable(index, FALSE);
        for (UINT i = 0; i < D7Stages; ++i) Native()->SetTexture(i, NULL);
        Native()->SetDepthStencilSurface(NULL);
    }
    m_engine->current = NULL;
    D7Drop(m_parked);
    for (UINT i = 0; i < D7Stages; ++i)
        if (m_textures[i]) m_textures[i]->ReleaseCore();
    if (m_target_face) m_target_face->Release();
    m_owner->ReleaseCore();
}

void D7Device::MakeCurrent()
{
    if (m_engine->current == this) return;
    if (m_engine->current)
    {
        D7Device *other = m_engine->current;
        D7Drop(other->m_parked);
        Native()->CreateStateBlock(d3d9::D3DSBT_ALL, &other->m_parked);
        other->m_bound_target = NULL;
    }
    m_engine->current = this;
    m_bound_target = NULL;
    if (m_parked) m_parked->Apply();
    else m_engine->defaults->Apply();
}

HRESULT D7Device::Open()
{
    HRESULT hr = m_engine->OpenDevice();
    if (FAILED(hr)) return hr;
    hr = m_engine->EnsureTarget(m_target);
    if (FAILED(hr)) return hr;
    MakeCurrent();

    for (DWORD i = 0; i < D7RenderStates; ++i)
        if (D7NativeRenderState(i)) Native()->GetRenderState((d3d9::D3DRENDERSTATETYPE)i, &m_render[i]);
    m_render[D3DRENDERSTATE_TEXTUREPERSPECTIVE] = TRUE;
    m_render[D3DRENDERSTATE_TEXTUREADDRESS] = D3DTADDRESS_WRAP;
    m_render[D3DRENDERSTATE_TEXTUREADDRESSU] = D3DTADDRESS_WRAP;
    m_render[D3DRENDERSTATE_TEXTUREADDRESSV] = D3DTADDRESS_WRAP;
    m_render[D3DRENDERSTATE_TEXTUREMAG] = D3DFILTER_NEAREST;
    m_render[D3DRENDERSTATE_TEXTUREMIN] = D3DFILTER_NEAREST;
    m_render[D3DRENDERSTATE_TEXTUREMAPBLEND] = D3DTBLEND_MODULATE;
    m_render[D3DRENDERSTATE_ROP2] = 13;
    m_render[D3DRENDERSTATE_PLANEMASK] = 0xffffffffu;
    ApplyRenderState(D3DRENDERSTATE_ZENABLE, DepthSurface() ? D3DZB_TRUE : D3DZB_FALSE);

    for (DWORD stage = 0; stage < D7Stages; ++stage)
    {
        for (DWORD type = 1; type < D7StageStates; ++type)
        {
            if (type <= 11 || type >= 22) Native()->GetTextureStageState(stage, (d3d9::D3DTEXTURESTAGESTATETYPE)type,
                                                                         &m_stage[stage][type]);
        }
        m_stage[stage][D3DTSS_ADDRESS] = D3DTADDRESS_WRAP;
        m_stage[stage][D3DTSS_ADDRESSU] = D3DTADDRESS_WRAP;
        m_stage[stage][D3DTSS_ADDRESSV] = D3DTADDRESS_WRAP;
        m_stage[stage][D3DTSS_MAGFILTER] = D3DTFG_POINT;
        m_stage[stage][D3DTSS_MINFILTER] = D3DTFN_POINT;
        m_stage[stage][D3DTSS_MIPFILTER] = D3DTFP_NONE;
        m_stage[stage][D3DTSS_MAXANISOTROPY] = 1;
        m_stage[stage][D3DTSS_TEXCOORDINDEX] = 0;
        Native()->SetTextureStageState(stage, d3d9::D3DTSS_TEXCOORDINDEX, 0);
    }

    m_viewport.dwWidth = m_target->Desc().dwWidth;
    m_viewport.dwHeight = m_target->Desc().dwHeight;
    m_viewport.dvMaxZ = 1.0f;
    return BindTarget(false);
}

DDrawSurface *D7Device::DepthSurface() const
{
    DDSCAPS2 caps = {};
    caps.dwCaps = DDSCAPS_ZBUFFER;
    return m_target->FindAttached(&caps);
}

HRESULT D7Device::BindTarget(bool discard)
{
    MakeCurrent();
    HRESULT hr = m_engine->EnsureTarget(m_target);
    if (FAILED(hr)) return hr;

    DDrawSurface *depth = DepthSurface();
    if (depth)
    {
        hr = m_engine->EnsureDepth(depth);
        if (FAILED(hr)) return hr;
    }

    D7SurfaceGpu *gpu = m_target->Gpu();
    d3d9::IDirect3DSurface9 *native_depth = depth ? depth->Gpu()->depth : NULL;
    if (m_bound_target != gpu->target || m_bound_depth != native_depth)
    {
        Native()->SetDepthStencilSurface(NULL);
        hr = Native()->SetRenderTarget(0, gpu->target);
        if (SUCCEEDED(hr) && native_depth) hr = Native()->SetDepthStencilSurface(native_depth);
        if (SUCCEEDED(hr)) hr = Native()->SetViewport((const d3d9::D3DVIEWPORT9 *)&m_viewport);
        if (FAILED(hr)) return D7Result(hr);
        m_screen_range = false;
        m_bound_target = gpu->target;
        m_bound_depth = native_depth;
    }

    if (gpu->target_generation != m_target->Uniqueness())
    {
        if (!discard)
        {
            hr = m_engine->Upload(m_target);
            if (FAILED(hr)) return hr;
        }
        gpu->target_generation = m_target->Uniqueness();
    }

    if (depth && depth->Gpu()->depth_written && depth->Gpu()->depth_lockable)
    {
        hr = D7CopyDepth(depth->Gpu(), depth->Pixels(), depth->Pitch(), depth->Desc(), true);
        if (FAILED(hr)) return hr;
        depth->Gpu()->depth_written = false;
        depth->Gpu()->depth_clears.clear();
    }
    if (depth && !depth->Gpu()->depth_clears.empty())
    {
        d3d9::D3DVIEWPORT9 full = { 0, 0, m_target->Desc().dwWidth, m_target->Desc().dwHeight, 0.0f, 1.0f };
        Native()->SetViewport(&full);
        for (const D7DepthClear &clear : depth->Gpu()->depth_clears)
            Native()->Clear(1, (const d3d9::D3DRECT *)&clear.rect, D3DCLEAR_ZBUFFER, 0, clear.depth, 0);
        depth->Gpu()->depth_clears.clear();
        depth->Gpu()->depth_newer = true;
        Native()->SetViewport((const d3d9::D3DVIEWPORT9 *)&m_viewport);
        m_screen_range = false;
    }
    return D3D_OK;
}

HRESULT D7Device::SelectDepthRange(bool screen)
{
    if (screen == m_screen_range) return D3D_OK;
    D3DVIEWPORT7 viewport = m_viewport;
    if (screen)
    {
        viewport.dvMinZ = 0.0f;
        viewport.dvMaxZ = 1.0f;
    }
    HRESULT hr = Native()->SetViewport((const d3d9::D3DVIEWPORT9 *)&viewport);
    if (FAILED(hr)) return D7Result(hr);
    m_screen_range = screen;
    return D3D_OK;
}

/* The key leaves alpha 0 in a texture that has no alpha of its own, so the stages have to hand that alpha on */
void D7Device::KeyThroughAlpha(bool on, bool combine)
{
    if (!on && !m_key_stages) return;
    m_key_stages = on;
    const DWORD types[] = { D3DTSS_ALPHAOP, D3DTSS_ALPHAARG1, D3DTSS_ALPHAARG2 };
    for (DWORD stage = 0; stage < D7Stages; ++stage)
    {
        DWORD values[] = { m_stage[stage][D3DTSS_ALPHAOP], m_stage[stage][D3DTSS_ALPHAARG1], m_stage[stage][D3DTSS_ALPHAARG2] };
        if (on && combine && !stage)
        {
            const DWORD kept = values[0] == D3DTOP_SELECTARG1 ? values[1]
                             : values[0] == D3DTOP_DISABLE ? D3DTA_DIFFUSE : values[2];
            values[0] = (kept & D3DTA_SELECTMASK) == D3DTA_TEXTURE ? D3DTOP_SELECTARG1 : D3DTOP_MODULATE;
            values[1] = D3DTA_TEXTURE;
            values[2] = kept;
        }
        else if (on && !combine)
        {
            values[0] = D3DTOP_SELECTARG1;
            values[1] = stage ? D3DTA_CURRENT : D3DTA_TEXTURE;
        }
        for (UINT i = 0; i < ARRAYSIZE(types); ++i)
            Native()->SetTextureStageState(stage, (d3d9::D3DTEXTURESTAGESTATETYPE)types[i], values[i]);
    }
}

HRESULT D7Device::Prepare()
{
    HRESULT hr = BindTarget(false);
    if (FAILED(hr)) return hr;

    bool key_enabled = m_render[D3DRENDERSTATE_COLORKEYENABLE] != 0;
    const DWORD func = m_render[D3DRENDERSTATE_ALPHAFUNC], ref = m_render[D3DRENDERSTATE_ALPHAREF] & 0xff;
    const bool own_test = m_render[D3DRENDERSTATE_ALPHATESTENABLE] && func != D3DCMP_ALWAYS &&
                          !(func == D3DCMP_GREATEREQUAL && !ref);
    const bool own_drops_zero = own_test && (func == D3DCMP_GREATER || func == D3DCMP_GREATEREQUAL ||
                                             (func == D3DCMP_NOTEQUAL && !ref));
    bool key_used = false;
    for (UINT i = 0; i < D7Stages; ++i)
    {
        d3d9::IDirect3DBaseTexture9 *texture = NULL;
        if (m_textures[i] && (!Hardware() || (m_textures[i]->Desc().ddsCaps.dwCaps & DDSCAPS_TEXTURE)))
        {
            hr = m_engine->EnsureTexture(m_textures[i], key_enabled, !own_test);
            if (FAILED(hr)) return hr;
            texture = m_textures[i]->Gpu()->texture;
            if (i == 0) key_used = m_textures[i]->Gpu()->texture_keyed;
        }
        Native()->SetTexture(i, texture);
    }

    /* FIXME: a color key is drawn as an alpha test, a program's own test that lets alpha 0 through replaces it */
    const bool key_test = key_used && !own_test;
    const bool combine = own_test || m_render[D3DRENDERSTATE_ALPHABLENDENABLE];
    KeyThroughAlpha(key_used && (key_test || own_drops_zero) &&
                    (!(m_textures[0]->Desc().ddpfPixelFormat.dwFlags & DDPF_ALPHAPIXELS) || !combine), combine);
    Native()->SetRenderState(d3d9::D3DRS_ALPHATESTENABLE, key_test ? TRUE : m_render[D3DRENDERSTATE_ALPHATESTENABLE]);
    Native()->SetRenderState(d3d9::D3DRS_ALPHAREF, key_test ? 0 : m_render[D3DRENDERSTATE_ALPHAREF]);
    Native()->SetRenderState(d3d9::D3DRS_ALPHAFUNC, key_test ? D3DCMP_GREATER : m_render[D3DRENDERSTATE_ALPHAFUNC]);
    return D3D_OK;
}

static DWORD D7PrimitiveCount(D3DPRIMITIVETYPE type, DWORD count)
{
    switch (type)
    {
        case D3DPT_POINTLIST: return count;
        case D3DPT_LINELIST: return count / 2;
        case D3DPT_LINESTRIP: return count < 2 ? 0 : count - 1;
        case D3DPT_TRIANGLELIST: return count / 3;
        case D3DPT_TRIANGLESTRIP:
        case D3DPT_TRIANGLEFAN: return count < 3 ? 0 : count - 2;
        default: return 0;
    }
}

void D7Device::SetLegacyLight(DWORD slot, const D3DLIGHT7 *light)
{
    if (slot >= m_legacy_lights.size()) m_legacy_lights.resize(slot + 1);
    m_legacy_lights[slot] = light ? *light : D3DLIGHT7{};
}

HRESULT D7Device::LightVertices(DWORD *fvf, const void **vertices, DWORD count, std::vector<uint8_t> *lit)
{
    HRESULT hr = PrepareLights();
    if (FAILED(hr)) return hr;
    const DWORD in_fvf = *fvf, out_fvf = (in_fvf & ~D3DFVF_RESERVED1) | D3DFVF_DIFFUSE | D3DFVF_SPECULAR;
    const UINT position = D7VertexSize(in_fvf & D3DFVF_POSITION_MASK), kept = position + 12;
    const UINT in_stride = D7VertexSize(in_fvf), out_stride = D7VertexSize(out_fvf);
    lit->resize((size_t)count * out_stride);
    for (DWORD i = 0; i < count; ++i)
    {
        const uint8_t *in = static_cast<const uint8_t *>(*vertices) + (size_t)i * in_stride;
        uint8_t *out = lit->data() + (size_t)i * out_stride;
        const uint8_t *next = in + kept + ((in_fvf & D3DFVF_RESERVED1) ? 4 : 0);
        float place[3], normal[3];
        DWORD colors[2] = { 0xffffffffu, 0 }, result[2];
        memcpy(place, in, sizeof(place));
        memcpy(normal, in + position, sizeof(normal));
        if (in_fvf & D3DFVF_DIFFUSE) { memcpy(&colors[0], next, 4); next += 4; }
        if (in_fvf & D3DFVF_SPECULAR) { memcpy(&colors[1], next, 4); next += 4; }
        LightVertex(place, normal, colors, in_fvf, result);
        memcpy(out, in, kept);
        memcpy(out + kept, result, sizeof(result));
        memcpy(out + kept + sizeof(result), next, in + in_stride - next);
    }
    *fvf = out_fvf;
    *vertices = lit->data();
    return D3D_OK;
}

HRESULT D7Device::Draw(D3DPRIMITIVETYPE type, DWORD fvf, const void *vertices, DWORD count, const WORD *indices,
                       DWORD index_count)
{
    UINT stride = D7VertexSize(fvf);
    if (!stride || type < D3DPT_POINTLIST || type > D3DPT_TRIANGLEFAN) return DDERR_INVALIDPARAMS;
    DWORD primitives = D7PrimitiveCount(type, indices ? index_count : count);
    if (!primitives || !vertices || !count) return D3D_OK;

    HRESULT hr = Prepare();
    if (SUCCEEDED(hr)) hr = SelectDepthRange((fvf & D3DFVF_POSITION_MASK) == D3DFVF_XYZRHW);
    if (FAILED(hr)) return hr;
    std::vector<uint8_t> lit;
    const bool lights = m_legacy && m_render[D3DRENDERSTATE_LIGHTING] && (fvf & D3DFVF_NORMAL);
    if (lights)
    {
        hr = LightVertices(&fvf, &vertices, count, &lit);
        if (FAILED(hr)) return hr;
        stride = D7VertexSize(fvf);
    }
    if (m_legacy) Native()->SetRenderState(d3d9::D3DRS_LIGHTING, !lights && m_render[D3DRENDERSTATE_LIGHTING]);
    hr = Native()->SetFVF(fvf);
    if (FAILED(hr)) return D7Result(hr);
    /* Direct3D 9 only draws within a scene, the older versions draw at any time */
    const bool lone = !m_in_scene;
    if (lone) hr = Native()->BeginScene();
    if (FAILED(hr)) return D7Result(hr);
    if (indices)
        hr = Native()->DrawIndexedPrimitiveUP((d3d9::D3DPRIMITIVETYPE)type, 0, count, primitives, indices,
                                              d3d9::D3DFMT_INDEX16, vertices, stride);
    else
        hr = Native()->DrawPrimitiveUP((d3d9::D3DPRIMITIVETYPE)type, primitives, vertices, stride);
    if (lone) Native()->EndScene();
    if (SUCCEEDED(hr))
    {
        m_target->Gpu()->target_newer = true;
        m_target->Gpu()->target_copied = false;
        Count(type, primitives, count);
    }
    if (DDrawSurface *depth = DepthSurface())
    {
        depth->Gpu()->depth_uniform = false;
        depth->Gpu()->depth_newer = true;
    }
    return D7Result(hr);
}

HRESULT D7Device::DrawStrided(D3DPRIMITIVETYPE type, DWORD fvf, const D3DDRAWPRIMITIVESTRIDEDDATA *data, DWORD count,
                              const WORD *indices, DWORD index_count)
{
    UINT stride = D7VertexSize(fvf);
    if (!data || !stride) return DDERR_INVALIDPARAMS;
    if (!count) return D3D_OK;

    std::vector<uint8_t> packed = D7Pack(fvf, data, count);
    return Draw(type, fvf, packed.data(), count, indices, index_count);
}

STDMETHODIMP D7Device::QueryInterface(REFIID riid, void **out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    if (!IsEqualGUID(riid, IID_IUnknown) && !IsEqualGUID(riid, IID_IDirect3DDevice7)) return E_NOINTERFACE;
    AddRef();
    *out = this;
    return S_OK;
}

STDMETHODIMP_(ULONG) D7Device::Release()
{
    LONG left = InterlockedDecrement(&m_ref);
    if (!left) delete this;
    return (ULONG)left;
}

STDMETHODIMP D7Device::GetCaps(LPD3DDEVICEDESC7 caps)
{
    if (!caps) return DDERR_INVALIDPARAMS;
    D7FillCaps(m_engine->caps, m_guid, caps);
    return D3D_OK;
}

STDMETHODIMP D7Device::EnumTextureFormats(LPD3DENUMPIXELFORMATSCALLBACK cb, LPVOID ctx)
{
    static const struct { DWORD bits, r, g, b, a; } formats[] =
    {
        { 32, 0xff0000, 0xff00, 0xff, 0 },
        { 32, 0xff0000, 0xff00, 0xff, 0xff000000u },
        { 16, 0xf800, 0x7e0, 0x1f, 0 },
        { 16, 0x7c00, 0x3e0, 0x1f, 0 },
        { 16, 0x7c00, 0x3e0, 0x1f, 0x8000 },
        { 16, 0xf00, 0xf0, 0xf, 0xf000 },
    };
    if (!cb) return DDERR_INVALIDPARAMS;
    for (const auto &format : formats)
    {
        DDPIXELFORMAT pf = {};
        pf.dwSize = sizeof(pf);
        pf.dwFlags = DDPF_RGB | (format.a ? DDPF_ALPHAPIXELS : 0);
        pf.dwRGBBitCount = format.bits;
        pf.dwRBitMask = format.r;
        pf.dwGBitMask = format.g;
        pf.dwBBitMask = format.b;
        pf.dwRGBAlphaBitMask = format.a;
        if (cb(&pf, ctx) == D3DENUMRET_CANCEL) return D3D_OK;
    }
    for (const D7PlainFormat &plain : D7PlainFormats)
    {
        DDPIXELFORMAT pf = {};
        pf.dwSize = sizeof(pf);
        pf.dwFlags = plain.flags;
        pf.dwRGBBitCount = plain.bits;
        pf.dwRBitMask = plain.r;
        pf.dwGBitMask = plain.g;
        pf.dwBBitMask = plain.b;
        pf.dwRGBAlphaBitMask = plain.a;
        if (m_owner->SupportsTexture(pf) && cb(&pf, ctx) == D3DENUMRET_CANCEL) return D3D_OK;
    }
    for (DWORD i = 0; i < 5; ++i)
    {
        DDPIXELFORMAT pf = {};
        pf.dwSize = sizeof(pf);
        pf.dwFlags = DDPF_FOURCC;
        pf.dwFourCC = MAKEFOURCC('D','X','T','1' + i);
        if (m_owner->SupportsTexture(pf) && cb(&pf, ctx) == D3DENUMRET_CANCEL) break;
    }
    return D3D_OK;
}

STDMETHODIMP D7Device::BeginScene()
{
    if (m_in_scene) return D3DERR_SCENE_IN_SCENE;
    HRESULT hr = BindTarget(false);
    if (SUCCEEDED(hr)) hr = D7Result(Native()->BeginScene());
    m_in_scene = SUCCEEDED(hr);
    return hr;
}

STDMETHODIMP D7Device::EndScene()
{
    if (!m_in_scene) return D3DERR_SCENE_NOT_IN_SCENE;
    m_in_scene = false;
    return D7Result(Native()->EndScene());
}

STDMETHODIMP D7Device::GetDirect3D(LPDIRECT3D7 *out)
{
    if (!out) return DDERR_INVALIDPARAMS;
    return m_owner->QueryInterfaceCore(IID_IDirect3D7, (void **)out);
}

HRESULT D7Device::ChangeTarget(DDrawSurface *target, IUnknown *face)
{
    if (face == m_target_face) return D3D_OK;
    face->AddRef();
    if (m_target_face) m_target_face->Release();
    m_target_face = face;
    m_target = target;
    m_bound_target = NULL;
    return D3D_OK;
}

STDMETHODIMP D7Device::SetRenderTarget(LPDIRECTDRAWSURFACE7 surface, DWORD)
{
    DDrawSurface *target = DDrawSurface::FromIUnknown(surface);
    if (!target) return DDERR_INVALIDPARAMS;
    DWORD caps = target->Desc().ddsCaps.dwCaps;
    if (!(caps & DDSCAPS_3DDEVICE)) return DDERR_INVALIDCAPS;
    if (target->Desc().ddpfPixelFormat.dwFlags & DDPF_PALETTEINDEXED8) return DDERR_INVALIDCAPS;
    if (Hardware() && (caps & DDSCAPS_SYSTEMMEMORY)) return DDERR_INVALIDPARAMS;
    if (caps & DDSCAPS_ZBUFFER)
    {
        ChangeTarget(target, surface);
        return DDERR_INVALIDPIXELFORMAT;
    }
    HRESULT hr = m_engine->EnsureTarget(target);
    return FAILED(hr) ? hr : ChangeTarget(target, surface);
}

STDMETHODIMP D7Device::GetRenderTarget(LPDIRECTDRAWSURFACE7 *out)
{
    if (!out) return DDERR_INVALIDPARAMS;
    m_target->AddRefFace(DDRAW_FACE_V7);
    *out = m_target->AsV7();
    return D3D_OK;
}

STDMETHODIMP D7Device::Clear(DWORD count, LPD3DRECT rects, DWORD flags, D3DCOLOR color, D3DVALUE z, DWORD stencil)
{
    if (!rects) count = 0;
    DDrawSurface *depth = DepthSurface();
    if ((flags & D3DCLEAR_ZBUFFER) && !depth) return D3DERR_ZBUFFER_NOTPRESENT;
    if ((flags & D3DCLEAR_STENCIL) && (!depth || !(depth->Desc().ddpfPixelFormat.dwFlags & DDPF_STENCILBUFFER)))
        return D3DERR_STENCILBUFFER_NOTPRESENT;

    bool whole = !count && !m_viewport.dwX && !m_viewport.dwY && m_viewport.dwWidth == m_target->Desc().dwWidth &&
                 m_viewport.dwHeight == m_target->Desc().dwHeight;
    HRESULT hr = BindTarget(whole && (flags & D3DCLEAR_TARGET));
    if (FAILED(hr)) return hr;
    hr = Native()->Clear(count, (const d3d9::D3DRECT *)rects, flags, color, z, stencil);
    if (SUCCEEDED(hr) && (flags & D3DCLEAR_TARGET))
    {
        m_target->Gpu()->target_newer = true;
        m_target->Gpu()->target_copied = false;
    }
    if (SUCCEEDED(hr) && (flags & D3DCLEAR_ZBUFFER))
    {
        D7SurfaceGpu *gpu = depth->Gpu();
        gpu->depth_uniform = whole && depth->Desc().dwWidth == m_target->Desc().dwWidth &&
                             depth->Desc().dwHeight == m_target->Desc().dwHeight;
        gpu->depth_value = z;
        gpu->depth_newer = true;
    }
    return D7Result(hr);
}

HRESULT D7Device::ApplyRenderState(DWORD state, DWORD value)
{
    m_render[state] = value;
    if (state == D3DRENDERSTATE_ALPHATESTENABLE || state == D3DRENDERSTATE_ALPHAREF || state == D3DRENDERSTATE_ALPHAFUNC)
        return D3D_OK;
    if (D7NativeRenderState(state)) return D7Result(Native()->SetRenderState((d3d9::D3DRENDERSTATETYPE)state, value));

    switch (state)
    {
        case D3DRENDERSTATE_ZBIAS:
        {
            float bias = (float)(value > 16 ? 16 : value) * D7ZBiasScale;
            DWORD bits;
            memcpy(&bits, &bias, sizeof(bits));
            return D7Result(Native()->SetRenderState(d3d9::D3DRS_DEPTHBIAS, bits));
        }
        case D3DRENDERSTATE_TEXTUREADDRESS: return ApplyStageState(0, D3DTSS_ADDRESS, value);
        case D3DRENDERSTATE_TEXTUREADDRESSU: return ApplyStageState(0, D3DTSS_ADDRESSU, value);
        case D3DRENDERSTATE_TEXTUREADDRESSV: return ApplyStageState(0, D3DTSS_ADDRESSV, value);
        case D3DRENDERSTATE_BORDERCOLOR: return ApplyStageState(0, D3DTSS_BORDERCOLOR, value);
        case D3DRENDERSTATE_MIPMAPLODBIAS: return ApplyStageState(0, D3DTSS_MIPMAPLODBIAS, value);
        case D3DRENDERSTATE_ANISOTROPY: return ApplyStageState(0, D3DTSS_MAXANISOTROPY, value);
        case D3DRENDERSTATE_TEXTUREMAG:
            return ApplyStageState(0, D3DTSS_MAGFILTER, value == D3DFILTER_LINEAR ? D3DTFG_LINEAR : D3DTFG_POINT);
        case D3DRENDERSTATE_TEXTUREMIN:
        {
            bool linear = value == D3DFILTER_LINEAR || value == D3DFILTER_MIPLINEAR || value == D3DFILTER_LINEARMIPLINEAR;
            DWORD mip = D3DTFP_NONE;
            if (value == D3DFILTER_MIPNEAREST || value == D3DFILTER_MIPLINEAR) mip = D3DTFP_POINT;
            if (value == D3DFILTER_LINEARMIPNEAREST || value == D3DFILTER_LINEARMIPLINEAR) mip = D3DTFP_LINEAR;
            ApplyStageState(0, D3DTSS_MINFILTER, linear ? D3DTFN_LINEAR : D3DTFN_POINT);
            return ApplyStageState(0, D3DTSS_MIPFILTER, mip);
        }
        /* TODO: TEXTUREMAPBLEND, stipple patterns, line patterns and edge antialiasing are kept but not drawn */
        default:
            return D3D_OK;
    }
}

HRESULT D7Device::ApplyStageState(DWORD stage, DWORD type, DWORD value)
{
    m_stage[stage][type] = value;
    d3d9::D3DSAMPLERSTATETYPE sampler;
    switch (type)
    {
        case D3DTSS_ADDRESS:
            m_stage[stage][D3DTSS_ADDRESSU] = value;
            m_stage[stage][D3DTSS_ADDRESSV] = value;
            Native()->SetSamplerState(stage, d3d9::D3DSAMP_ADDRESSU, value);
            sampler = d3d9::D3DSAMP_ADDRESSV;
            break;
        case D3DTSS_ADDRESSU: sampler = d3d9::D3DSAMP_ADDRESSU; break;
        case D3DTSS_ADDRESSV: sampler = d3d9::D3DSAMP_ADDRESSV; break;
        case D3DTSS_BORDERCOLOR: sampler = d3d9::D3DSAMP_BORDERCOLOR; break;
        case D3DTSS_MAGFILTER:
            sampler = d3d9::D3DSAMP_MAGFILTER;
            value = value == D3DTFG_ANISOTROPIC ? 3 : (value >= D3DTFG_LINEAR ? 2 : 1);
            break;
        case D3DTSS_MINFILTER: sampler = d3d9::D3DSAMP_MINFILTER; break;
        case D3DTSS_MIPFILTER:
            sampler = d3d9::D3DSAMP_MIPFILTER;
            value = value ? value - 1 : 0;
            break;
        case D3DTSS_MIPMAPLODBIAS: sampler = d3d9::D3DSAMP_MIPMAPLODBIAS; break;
        case D3DTSS_MAXMIPLEVEL: sampler = d3d9::D3DSAMP_MAXMIPLEVEL; break;
        case D3DTSS_MAXANISOTROPY: sampler = d3d9::D3DSAMP_MAXANISOTROPY; break;
        default:
            return D7Result(Native()->SetTextureStageState(stage, (d3d9::D3DTEXTURESTAGESTATETYPE)type, value));
    }
    return D7Result(Native()->SetSamplerState(stage, sampler, value));
}

HRESULT D7Device::Set(D7Kind kind, DWORD a, DWORD b, const void *data)
{
    if (!m_recording) return Apply(kind, a, b, data);

    for (D7Entry &entry : m_recording->entries)
    {
        if (entry.kind != kind || entry.a != a || entry.b != b) continue;
        DropEntry(entry);
        memcpy(entry.data, data, D7StateSize(kind));
        if (kind == D7_TEXTURE && *(DDrawSurface *const *)data) (*(DDrawSurface *const *)data)->AddRefCore();
        return D3D_OK;
    }
    D7Entry entry = {};
    entry.kind = kind;
    entry.a = a;
    entry.b = b;
    memcpy(entry.data, data, D7StateSize(kind));
    if (kind == D7_TEXTURE && *(DDrawSurface *const *)data) (*(DDrawSurface *const *)data)->AddRefCore();
    m_recording->entries.push_back(entry);
    return D3D_OK;
}

HRESULT D7Device::Apply(D7Kind kind, DWORD a, DWORD b, const void *data)
{
    MakeCurrent();
    switch (kind)
    {
        case D7_RENDER: return ApplyRenderState(a, *(const DWORD *)data);
        case D7_STAGE: return ApplyStageState(a, b, *(const DWORD *)data);
        case D7_TEXTURE:
        {
            DDrawSurface *texture = *(DDrawSurface *const *)data;
            if (texture) texture->AddRefCore();
            if (m_textures[a]) m_textures[a]->ReleaseCore();
            m_textures[a] = texture;
            return D3D_OK;
        }
        case D7_TRANSFORM: return D7Result(Native()->SetTransform(D7Transform(a), (const d3d9::D3DMATRIX *)data));
        case D7_VIEWPORT:
        {
            HRESULT hr = BindTarget(false);
            if (SUCCEEDED(hr)) hr = D7Result(Native()->SetViewport((const d3d9::D3DVIEWPORT9 *)data));
            if (SUCCEEDED(hr))
            {
                memcpy(&m_viewport, data, sizeof(m_viewport));
                m_screen_range = false;
            }
            return hr;
        }
        case D7_MATERIAL: return D7Result(Native()->SetMaterial((const d3d9::D3DMATERIAL9 *)data));
        case D7_LIGHT: return D7Result(Native()->SetLight(a, (const d3d9::D3DLIGHT9 *)data));
        case D7_LIGHT_ENABLE:
        {
            HRESULT hr = Native()->LightEnable(a, *(const DWORD *)data);
            if (SUCCEEDED(hr) && *(const DWORD *)data) m_lights.push_back(a);
            return D7Result(hr);
        }
        case D7_CLIP_PLANE: return D7Result(Native()->SetClipPlane(a, (const float *)data));
    }
    return DDERR_INVALIDPARAMS;
}

HRESULT D7Device::Fetch(D7Kind kind, DWORD a, DWORD b, void *data)
{
    MakeCurrent();
    switch (kind)
    {
        case D7_RENDER: *(DWORD *)data = m_render[a]; return D3D_OK;
        case D7_STAGE: *(DWORD *)data = m_stage[a][b]; return D3D_OK;
        case D7_TEXTURE: *(DDrawSurface **)data = m_textures[a]; return D3D_OK;
        case D7_TRANSFORM: return D7Result(Native()->GetTransform(D7Transform(a), (d3d9::D3DMATRIX *)data));
        case D7_VIEWPORT: memcpy(data, &m_viewport, sizeof(m_viewport)); return D3D_OK;
        case D7_MATERIAL: return D7Result(Native()->GetMaterial((d3d9::D3DMATERIAL9 *)data));
        case D7_LIGHT: return D7Result(Native()->GetLight(a, (d3d9::D3DLIGHT9 *)data));
        case D7_LIGHT_ENABLE: return D7Result(Native()->GetLightEnable(a, (BOOL *)data));
        case D7_CLIP_PLANE: return D7Result(Native()->GetClipPlane(a, (float *)data));
    }
    return DDERR_INVALIDPARAMS;
}

STDMETHODIMP D7Device::SetTransform(D3DTRANSFORMSTATETYPE state, LPD3DMATRIX matrix)
{
    if (!matrix || !D7ValidTransform(state)) return DDERR_INVALIDPARAMS;
    return Set(D7_TRANSFORM, state, 0, matrix);
}

STDMETHODIMP D7Device::GetTransform(D3DTRANSFORMSTATETYPE state, LPD3DMATRIX matrix)
{
    if (!matrix || !D7ValidTransform(state)) return DDERR_INVALIDPARAMS;
    return Fetch(D7_TRANSFORM, state, 0, matrix);
}

STDMETHODIMP D7Device::MultiplyTransform(D3DTRANSFORMSTATETYPE state, LPD3DMATRIX matrix)
{
    if (!matrix || !D7ValidTransform(state)) return DDERR_INVALIDPARAMS;
    float now[4][4], by[4][4], result[4][4];
    HRESULT hr = Fetch(D7_TRANSFORM, state, 0, now);
    if (FAILED(hr)) return hr;
    memcpy(by, matrix, sizeof(by));
    for (UINT r = 0; r < 4; ++r)
        for (UINT c = 0; c < 4; ++c)
            result[r][c] = by[r][0] * now[0][c] + by[r][1] * now[1][c] + by[r][2] * now[2][c] + by[r][3] * now[3][c];
    /* A product goes into the current state even while a state block is recorded */
    return Apply(D7_TRANSFORM, state, 0, result);
}

STDMETHODIMP D7Device::SetViewport(LPD3DVIEWPORT7 viewport)
{
    if (!viewport) return DDERR_INVALIDPARAMS;
    const DDSURFACEDESC2 &desc = m_target->Desc();
    if (viewport->dwX > desc.dwWidth || viewport->dwWidth > desc.dwWidth - viewport->dwX ||
        viewport->dwY > desc.dwHeight || viewport->dwHeight > desc.dwHeight - viewport->dwY)
        return DDERR_INVALIDPARAMS;
    /* Windows keeps a depth range of at least 0.001 and widens it towards the middle */
    D3DVIEWPORT7 widened = *viewport;
    if (widened.dvMaxZ - widened.dvMinZ < 0.001f)
    {
        if (widened.dvMaxZ < 0.5f) widened.dvMaxZ = widened.dvMinZ + 0.001f;
        else widened.dvMinZ = widened.dvMaxZ - 0.001f;
    }
    return Set(D7_VIEWPORT, 0, 0, &widened);
}

STDMETHODIMP D7Device::GetViewport(LPD3DVIEWPORT7 viewport)
{
    return viewport ? Fetch(D7_VIEWPORT, 0, 0, viewport) : DDERR_INVALIDPARAMS;
}

STDMETHODIMP D7Device::SetMaterial(LPD3DMATERIAL7 material)
{
    return material ? Set(D7_MATERIAL, 0, 0, material) : DDERR_INVALIDPARAMS;
}

STDMETHODIMP D7Device::GetMaterial(LPD3DMATERIAL7 material)
{
    return material ? Fetch(D7_MATERIAL, 0, 0, material) : DDERR_INVALIDPARAMS;
}

STDMETHODIMP D7Device::SetLight(DWORD index, LPD3DLIGHT7 light)
{
    if (!light) return DDERR_INVALIDPARAMS;
    switch (light->dltType)
    {
        case D3DLIGHT_DIRECTIONAL: break;
        case D3DLIGHT_POINT:
        case D3DLIGHT_SPOT:
            if (light->dvAttenuation0 < 0.0f || light->dvAttenuation1 < 0.0f || light->dvAttenuation2 < 0.0f)
                return DDERR_INVALIDPARAMS;
            break;
        default: return DDERR_INVALIDPARAMS;
    }
    return Set(D7_LIGHT, index, 0, light);
}

STDMETHODIMP D7Device::GetLight(DWORD index, LPD3DLIGHT7 light)
{
    return light ? Fetch(D7_LIGHT, index, 0, light) : DDERR_INVALIDPARAMS;
}

STDMETHODIMP D7Device::LightEnable(DWORD index, BOOL enable)
{
    DWORD value = enable ? TRUE : FALSE;
    return Set(D7_LIGHT_ENABLE, index, 0, &value);
}

STDMETHODIMP D7Device::GetLightEnable(DWORD index, BOOL *enable)
{
    return enable ? Fetch(D7_LIGHT_ENABLE, index, 0, enable) : DDERR_INVALIDPARAMS;
}

STDMETHODIMP D7Device::SetClipPlane(DWORD index, D3DVALUE *plane)
{
    return plane ? Set(D7_CLIP_PLANE, index, 0, plane) : DDERR_INVALIDPARAMS;
}

STDMETHODIMP D7Device::GetClipPlane(DWORD index, D3DVALUE *plane)
{
    return plane ? Fetch(D7_CLIP_PLANE, index, 0, plane) : DDERR_INVALIDPARAMS;
}

STDMETHODIMP D7Device::SetRenderState(D3DRENDERSTATETYPE state, DWORD value)
{
    if (D7RetiredState(state)) return DDERR_INVALIDPARAMS;
    return Set(D7_RENDER, state, 0, &value);
}

STDMETHODIMP D7Device::GetRenderState(D3DRENDERSTATETYPE state, LPDWORD value)
{
    if (!value || D7RetiredState(state)) return DDERR_INVALIDPARAMS;
    return Fetch(D7_RENDER, state, 0, value);
}

STDMETHODIMP D7Device::SetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD value)
{
    if (stage >= D7Stages || !type || (DWORD)type >= D7StageStates) return DDERR_INVALIDPARAMS;
    return Set(D7_STAGE, stage, type, &value);
}

STDMETHODIMP D7Device::GetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE type, LPDWORD value)
{
    if (!value || stage >= D7Stages || !type || (DWORD)type >= D7StageStates) return DDERR_INVALIDPARAMS;
    return Fetch(D7_STAGE, stage, type, value);
}

STDMETHODIMP D7Device::SetTexture(DWORD stage, LPDIRECTDRAWSURFACE7 texture)
{
    if (stage >= D7Stages) return DDERR_INVALIDPARAMS;
    DDrawSurface *surface = DDrawSurface::FromIUnknown(texture);
    if (texture && !surface) return DDERR_INVALIDPARAMS;
    if (surface && !(surface->Desc().ddsCaps.dwCaps & DDSCAPS_TEXTURE)) surface = NULL;
    return Set(D7_TEXTURE, stage, 0, &surface);
}

STDMETHODIMP D7Device::GetTexture(DWORD stage, LPDIRECTDRAWSURFACE7 *out)
{
    if (!out || stage >= D7Stages) return DDERR_INVALIDPARAMS;
    *out = NULL;
    if (!m_textures[stage]) return D3D_OK;
    m_textures[stage]->AddRefFace(DDRAW_FACE_V7);
    *out = m_textures[stage]->AsV7();
    return D3D_OK;
}

void D7Device::DropEntry(D7Entry &entry)
{
    DDrawSurface *texture = NULL;
    if (entry.kind != D7_TEXTURE) return;
    memcpy(&texture, entry.data, sizeof(texture));
    if (texture) texture->ReleaseCore();
    memset(entry.data, 0, sizeof(texture));
}

void D7Device::DropBlock(D7Block *block)
{
    for (D7Entry &entry : block->entries) DropEntry(entry);
    delete block;
}

D7Block *D7Device::Block(DWORD handle) const
{
    return handle && handle <= m_blocks.size() ? m_blocks[handle - 1] : NULL;
}

STDMETHODIMP D7Device::BeginStateBlock()
{
    if (m_recording) return D3DERR_INBEGINSTATEBLOCK;
    m_recording = new (std::nothrow) D7Block;
    return m_recording ? D3D_OK : E_OUTOFMEMORY;
}

STDMETHODIMP D7Device::EndStateBlock(LPDWORD handle)
{
    if (!handle) return DDERR_INVALIDPARAMS;
    if (!m_recording) return D3DERR_NOTINBEGINSTATEBLOCK;
    m_blocks.push_back(m_recording);
    m_recording = NULL;
    *handle = (DWORD)m_blocks.size();
    return D3D_OK;
}

STDMETHODIMP D7Device::ApplyStateBlock(DWORD handle)
{
    if (m_recording) return D3DERR_INBEGINSTATEBLOCK;
    D7Block *block = Block(handle);
    if (!block) return D3DERR_INVALIDSTATEBLOCK;
    for (const D7Entry &entry : block->entries) Apply(entry.kind, entry.a, entry.b, entry.data);
    return D3D_OK;
}

STDMETHODIMP D7Device::CaptureStateBlock(DWORD handle)
{
    if (m_recording) return D3DERR_INBEGINSTATEBLOCK;
    D7Block *block = Block(handle);
    if (!block) return D3DERR_INVALIDSTATEBLOCK;
    for (D7Entry &entry : block->entries)
    {
        BYTE data[sizeof(entry.data)] = {};
        if (FAILED(Fetch(entry.kind, entry.a, entry.b, data))) continue;
        if (entry.kind == D7_TEXTURE && *(DDrawSurface **)data) (*(DDrawSurface **)data)->AddRefCore();
        DropEntry(entry);
        memcpy(entry.data, data, sizeof(data));
    }
    return D3D_OK;
}

STDMETHODIMP D7Device::DeleteStateBlock(DWORD handle)
{
    if (m_recording) return D3DERR_INBEGINSTATEBLOCK;
    D7Block *block = Block(handle);
    if (!block) return D3DERR_INVALIDSTATEBLOCK;
    DropBlock(block);
    m_blocks[handle - 1] = NULL;
    return D3D_OK;
}

static bool D7BlockHolds(D3DSTATEBLOCKTYPE type, DWORD state)
{
    const bool lighting = state >= D3DRENDERSTATE_CLIPPING && state <= D3DRENDERSTATE_CLIPPLANEENABLE;
    const bool fog = state >= D3DRENDERSTATE_FOGTABLESTART && state <= D3DRENDERSTATE_FOGTABLEDENSITY;
    const bool vertex = lighting || state == D3DRENDERSTATE_CULLMODE || state == D3DRENDERSTATE_FOGENABLE ||
                        state == D3DRENDERSTATE_SPECULARENABLE || state == D3DRENDERSTATE_FOGCOLOR ||
                        state == D3DRENDERSTATE_FOGTABLEMODE || state == D3DRENDERSTATE_RANGEFOGENABLE;
    if (type == D3DSBT_VERTEXSTATE) return vertex || fog;
    return type == D3DSBT_ALL || !vertex;
}

STDMETHODIMP D7Device::CreateStateBlock(D3DSTATEBLOCKTYPE type, LPDWORD handle)
{
    if (!handle || type < D3DSBT_ALL || type > D3DSBT_VERTEXSTATE) return DDERR_INVALIDPARAMS;
    if (m_recording) return D3DERR_INBEGINSTATEBLOCK;
    D7Block *block = new (std::nothrow) D7Block;
    if (!block) return E_OUTOFMEMORY;

    auto add = [block](D7Kind kind, DWORD a, DWORD b)
    {
        D7Entry entry = {};
        entry.kind = kind;
        entry.a = a;
        entry.b = b;
        block->entries.push_back(entry);
    };
    for (DWORD i = 1; i < D7RenderStates; ++i)
        if (!D7BlockHolds(type, i)) continue;
        else if (D7NativeRenderState(i) || i == D3DRENDERSTATE_ZBIAS || i == D3DRENDERSTATE_COLORKEYENABLE) add(D7_RENDER, i, 0);
    for (DWORD stage = 0; stage < D7Stages; ++stage)
        for (DWORD i = 1; i < D7StageStates; ++i)
            if (i != D3DTSS_ADDRESS && i != 23 &&
                (type != D3DSBT_VERTEXSTATE || i == D3DTSS_TEXCOORDINDEX || i == D3DTSS_TEXTURETRANSFORMFLAGS))
                add(D7_STAGE, stage, i);
    if (type == D3DSBT_ALL)
    {
        for (DWORD i = 0; i < D7Stages; ++i) add(D7_TEXTURE, i, 0);
        for (DWORD i = 1; i <= 23; ++i)
            if (D7ValidTransform(i)) add(D7_TRANSFORM, i, 0);
        add(D7_VIEWPORT, 0, 0);
        add(D7_MATERIAL, 0, 0);
    }
    if (type != D3DSBT_PIXELSTATE)
    {
        for (DWORD index : m_lights)
        {
            if (type == D3DSBT_ALL) add(D7_LIGHT, index, 0);
            add(D7_LIGHT_ENABLE, index, 0);
        }
    }
    m_blocks.push_back(block);
    *handle = (DWORD)m_blocks.size();
    return CaptureStateBlock(*handle);
}

STDMETHODIMP D7Device::DrawPrimitive(D3DPRIMITIVETYPE type, DWORD fvf, LPVOID vertices, DWORD count, DWORD)
{
    return Draw(type, fvf, vertices, count, NULL, 0);
}

STDMETHODIMP D7Device::DrawIndexedPrimitive(D3DPRIMITIVETYPE type, DWORD fvf, LPVOID vertices, DWORD count,
                                            LPWORD indices, DWORD index_count, DWORD)
{
    return indices ? Draw(type, fvf, vertices, count, indices, index_count) : D3D_OK;
}

STDMETHODIMP D7Device::DrawPrimitiveStrided(D3DPRIMITIVETYPE type, DWORD fvf, LPD3DDRAWPRIMITIVESTRIDEDDATA data,
                                            DWORD count, DWORD)
{
    return DrawStrided(type, fvf, data, count, NULL, 0);
}

STDMETHODIMP D7Device::DrawIndexedPrimitiveStrided(D3DPRIMITIVETYPE type, DWORD fvf, LPD3DDRAWPRIMITIVESTRIDEDDATA data,
                                                   DWORD count, LPWORD indices, DWORD index_count, DWORD)
{
    return indices ? DrawStrided(type, fvf, data, count, indices, index_count) : D3D_OK;
}

STDMETHODIMP D7Device::DrawPrimitiveVB(D3DPRIMITIVETYPE type, LPDIRECT3DVERTEXBUFFER7 buffer, DWORD start, DWORD count,
                                       DWORD)
{
    D7VertexBuffer *vb = static_cast<D7VertexBuffer *>(buffer);
    if (!vb || !vb->Holds(start, count)) return DDERR_INVALIDPARAMS;
    return Draw(type, vb->Fvf(), vb->Vertices(start), count, NULL, 0);
}

STDMETHODIMP D7Device::DrawIndexedPrimitiveVB(D3DPRIMITIVETYPE type, LPDIRECT3DVERTEXBUFFER7 buffer, DWORD start,
                                              DWORD count, LPWORD indices, DWORD index_count, DWORD)
{
    D7VertexBuffer *vb = static_cast<D7VertexBuffer *>(buffer);
    if (!vb || !vb->Holds(start, count)) return DDERR_INVALIDPARAMS;
    if (!indices) return D3D_OK;
    return Draw(type, vb->Fvf(), vb->Vertices(start), count, indices, index_count);
}

STDMETHODIMP D7Device::ValidateDevice(LPDWORD passes)
{
    if (!passes) return DDERR_INVALIDPARAMS;
    HRESULT hr = Prepare();
    return FAILED(hr) ? hr : D7Result(Native()->ValidateDevice(passes));
}

STDMETHODIMP D7Device::PreLoad(LPDIRECTDRAWSURFACE7 texture)
{
    DDrawSurface *surface = DDrawSurface::FromIUnknown(texture);
    if (!surface || !(surface->Desc().ddsCaps.dwCaps & DDSCAPS_TEXTURE)) return DDERR_INVALIDPARAMS;
    return m_engine->EnsureTexture(surface, m_render[D3DRENDERSTATE_COLORKEYENABLE] != 0,
                                   !m_render[D3DRENDERSTATE_ALPHATESTENABLE]);
}

STDMETHODIMP D7Device::Load(LPDIRECTDRAWSURFACE7 dst, LPPOINT point, LPDIRECTDRAWSURFACE7 src, LPRECT rect, DWORD)
{
    DDrawSurface *to = DDrawSurface::FromIUnknown(dst), *from = DDrawSurface::FromIUnknown(src);
    if (!to || !from || to == from) return DDERR_INVALIDPARAMS;
    const DDSURFACEDESC2 &have = from->Desc(), &want = to->Desc();
    if (!(want.ddsCaps.dwCaps & have.ddsCaps.dwCaps & DDSCAPS_TEXTURE)) return DDERR_INVALIDPARAMS;
    if ((want.ddsCaps.dwCaps2 ^ have.ddsCaps.dwCaps2) & DDSCAPS2_CUBEMAP) return DDERR_INVALIDPARAMS;

    const RECT area = rect ? *rect : RECT{ 0, 0, (LONG)have.dwWidth, (LONG)have.dwHeight };
    const POINT at = point ? *point : POINT{ 0, 0 };
    if (area.left < 0 || area.top < 0 || area.left >= area.right || area.top >= area.bottom ||
        area.right > (LONG)have.dwWidth || area.bottom > (LONG)have.dwHeight || at.x < 0 || at.y < 0 ||
        at.x > (LONG)have.dwWidth - (area.right - area.left) || at.y > (LONG)have.dwHeight - (area.bottom - area.top))
        return DDERR_INVALIDPARAMS;

    UINT skipped = 0, needed = 0;
    DDrawSurface *level = from;
    for (; level && level->Desc().dwWidth > want.dwWidth; level = D7NextLevel(level)) ++skipped;
    if (!level || level->Desc().dwWidth != want.dwWidth || level->Desc().dwHeight != want.dwHeight) return DDERR_INVALIDPARAMS;
    for (DDrawSurface *next = to; next; next = D7NextLevel(next)) ++needed;
    for (; level && needed; level = D7NextLevel(level)) --needed;
    if (needed) return DDERR_INVALIDPARAMS;

    if (from->Palette() && to->Palette())
    {
        const UINT count = from->Palette()->EntryCount() < to->Palette()->EntryCount() ? from->Palette()->EntryCount()
                                                                                       : to->Palette()->EntryCount();
        PALETTEENTRY entries[256];
        memcpy(entries, from->Palette()->Entries(), sizeof(entries));
        to->Palette()->SetEntries(0, 0, count, entries);
    }
    to->CopyColorKeys(have, DDCKEY_SRCBLT);

    const UINT faces = (want.ddsCaps.dwCaps2 & DDSCAPS2_CUBEMAP) ? 6 : 1;
    for (UINT face = 0; face < faces; ++face)
    {
        DDrawSurface *source = faces == 1 ? from : from->CubeFace(face), *target = faces == 1 ? to : to->CubeFace(face);
        RECT part = area;
        POINT corner = at;
        for (UINT i = 0; source && target; ++i, source = D7NextLevel(source))
        {
            if (i >= skipped)
            {
                /* Windows rounds the far edges up, which can reach past a small level */
                const LONG width = (LONG)target->Desc().dwWidth, height = (LONG)target->Desc().dwHeight;
                RECT goal = { corner.x, corner.y, corner.x + part.right - part.left, corner.y + part.bottom - part.top };
                if (goal.right > width) goal.right = width;
                if (goal.bottom > height) goal.bottom = height;
                RECT taken = { part.left, part.top, part.left + goal.right - goal.left, part.top + goal.bottom - goal.top };
                if (goal.left < goal.right && goal.top < goal.bottom)
                {
                    HRESULT hr = target->BltCore(&goal, source, &taken, DDBLT_WAIT, NULL);
                    if (FAILED(hr)) return hr;
                }
                target = D7NextLevel(target);
            }
            part = { part.left / 2, part.top / 2, (part.right + 1) / 2, (part.bottom + 1) / 2 };
            corner = { corner.x / 2, corner.y / 2 };
        }
    }
    return D3D_OK;
}

STDMETHODIMP D7Device::SetClipStatus(LPD3DCLIPSTATUS status)
{
    if (!status) return DDERR_INVALIDPARAMS;
    m_clip_status = *status;
    return D3D_OK;
}

STDMETHODIMP D7Device::GetClipStatus(LPD3DCLIPSTATUS status)
{
    if (!status) return DDERR_INVALIDPARAMS;
    *status = m_clip_status;
    return D3D_OK;
}

HRESULT D7Device::FrustumPlanes(float planes[6][4])
{
    D7Matrix world_view, all;
    HRESULT hr = CombinedMatrix(&world_view, &all);
    if (FAILED(hr)) return hr;
    static const struct { int column; float sign; } sides[6] = { { 0, 1 }, { 0, -1 }, { 1, -1 }, { 1, 1 }, { 2, 1 }, { 2, -1 } };
    for (UINT side = 0; side < 6; ++side)
        for (UINT row = 0; row < 4; ++row)
            planes[side][row] = (side == 4 ? 0.0f : all.m[row][3]) + sides[side].sign * all.m[row][sides[side].column];
    return D3D_OK;
}

STDMETHODIMP D7Device::ComputeSphereVisibility(LPD3DVECTOR centers, LPD3DVALUE radii, DWORD count, DWORD, LPDWORD result)
{
    if (!centers || !radii || !count || !result) return DDERR_INVALIDPARAMS;
    float planes[12][4] = {};
    HRESULT hr = FrustumPlanes(planes);
    if (FAILED(hr)) return hr;
    DWORD used = 0x3f | ((m_render[D3DRENDERSTATE_CLIPPLANEENABLE] & 0x3f) << 6);
    for (UINT i = 6; i < 12; ++i)
        if (used & (1u << i)) GetClipPlane(i - 6, planes[i]);
    for (DWORD sphere = 0; sphere < count; ++sphere)
    {
        result[sphere] = 0;
        for (UINT i = 0; i < 12; ++i)
        {
            if (!(used & (1u << i))) continue;
            float distance = D7PlaneDistance(planes[i], ((const D3DVECTOR *)centers)[sphere]);
            if (distance >= radii[sphere]) continue;
            result[sphere] |= D3DSTATUS_CLIPUNIONLEFT << i;
            if (distance < -radii[sphere]) result[sphere] |= D3DSTATUS_CLIPINTERSECTIONLEFT << i;
        }
    }
    return D3D_OK;
}

STDMETHODIMP D7Device::GetInfo(DWORD, LPVOID, DWORD)
{
    return S_FALSE;
}

STDMETHODIMP DDrawInstance::D3D7::QueryInterface(REFIID riid, void **out) { return p->QueryInterfaceCore(riid, out); }
STDMETHODIMP_(ULONG) DDrawInstance::D3D7::AddRef() { return p->AddRefFace(DDRAW_FACE_V7); }
STDMETHODIMP_(ULONG) DDrawInstance::D3D7::Release() { return p->ReleaseFace(DDRAW_FACE_V7); }

STDMETHODIMP DDrawInstance::D3D7::EnumDevices(LPD3DENUMDEVICESCALLBACK7 cb, LPVOID ctx)
{
    if (!cb) return DDERR_INVALIDPARAMS;
    D7Engine *engine = p->Engine();
    if (!engine) return E_OUTOFMEMORY;
    if (!engine->OpenCore()) return D3D_OK;

    /* Windows hands out the same writable strings on every call and never restores them */
    static struct { const GUID *guid; char description[128], name[64]; } devices[] =
    {
        { &IID_IDirect3DRGBDevice, "Microsoft Direct3D RGB Software Emulation", "RGB Emulation" },
        { &IID_IDirect3DHALDevice, "Microsoft Direct3D Hardware acceleration through Direct3D HAL", "Direct3D HAL" },
        { &IID_IDirect3DTnLHalDevice,
          "Microsoft Direct3D Hardware Transform and Lighting acceleration capable device", "Direct3D T&L HAL" },
    };
    for (auto &device : devices)
    {
        D3DDEVICEDESC7 caps;
        if (device.guid == &IID_IDirect3DTnLHalDevice && !(engine->caps.DevCaps & D3DDEVCAPS_HWTRANSFORMANDLIGHT)) continue;
        D7FillCaps(engine->caps, *device.guid, &caps);
        if (cb(device.description, device.name, &caps, ctx) != D3DENUMRET_OK) break;
    }
    return D3D_OK;
}

STDMETHODIMP DDrawInstance::D3D7::CreateDevice(REFCLSID guid, LPDIRECTDRAWSURFACE7 surface, LPDIRECT3DDEVICE7 *out)
{
    if (!out) return DDERR_INVALIDPARAMS;
    *out = NULL;
    DDrawSurface *target = DDrawSurface::FromIUnknown(surface);
    if (!target) return DDERR_INVALIDPARAMS;
    bool hardware = IsEqualGUID(guid, IID_IDirect3DHALDevice) || IsEqualGUID(guid, IID_IDirect3DTnLHalDevice);
    if (!hardware && !D7SoftwareDevice(guid) && !D7RemovedDevice(guid)) return DDERR_INVALIDPARAMS;
    if (!(target->Desc().ddsCaps.dwCaps & DDSCAPS_3DDEVICE)) return DDERR_INVALIDCAPS;
    if (target->Desc().ddsCaps.dwCaps & DDSCAPS_ZBUFFER) return DDERR_INVALIDCAPS;
    if (D7RemovedDevice(guid) || IsEqualGUID(guid, IID_IDirect3DRampDevice)) return E_NOINTERFACE;
    const bool indexed = (target->Desc().ddpfPixelFormat.dwFlags & DDPF_PALETTEINDEXED8) != 0;
    if (indexed && !target->Palette()) return DDERR_NOPALETTEATTACHED;
    if (hardware && (target->Desc().ddsCaps.dwCaps & DDSCAPS_SYSTEMMEMORY)) return D3DERR_SURFACENOTINVIDMEM;
    if (indexed) return (target->Desc().ddsCaps.dwCaps & DDSCAPS_VIDEOMEMORY) ? DDERR_INVALIDPIXELFORMAT : E_FAIL;
    if (!p->Engine()) return E_OUTOFMEMORY;

    D7Device *device = new (std::nothrow) D7Device(p, guid, target, surface);
    if (!device) return E_OUTOFMEMORY;
    HRESULT hr = device->Open();
    if (FAILED(hr))
    {
        device->Release();
        return hr;
    }
    *out = device;
    return D3D_OK;
}

STDMETHODIMP DDrawInstance::D3D7::CreateVertexBuffer(LPD3DVERTEXBUFFERDESC desc, LPDIRECT3DVERTEXBUFFER7 *out, DWORD)
{
    if (!desc || !out) return DDERR_INVALIDPARAMS;
    *out = NULL;
    D7VertexBuffer *buffer = new (std::nothrow) D7VertexBuffer(p, *desc);
    if (!buffer) return E_OUTOFMEMORY;
    if (!buffer->Allocate())
    {
        buffer->Release();
        return DDERR_INVALIDPARAMS;
    }
    *out = buffer;
    return D3D_OK;
}

STDMETHODIMP DDrawInstance::D3D7::EnumZBufferFormats(REFCLSID guid, LPD3DENUMPIXELFORMATSCALLBACK cb, LPVOID ctx)
{
    static const struct { DWORD bits, stencil, z_mask, stencil_mask; bool hardware, software; } formats[] =
    {
        { 32, 8, 0xffffff00u, 0xff, true, false },
        { 32, 0, 0xffffff00u, 0, true, false },
        { 16, 0, 0xffff, 0, true, true },
        { 32, 8, 0xffffff00u, 0xff, false, true },
    };
    if (!cb) return DDERR_INVALIDPARAMS;
    const bool hardware = IsEqualGUID(guid, IID_IDirect3DHALDevice) || IsEqualGUID(guid, IID_IDirect3DTnLHalDevice);
    if (!hardware && !D7SoftwareDevice(guid)) return D7RemovedDevice(guid) ? D3D_OK : DDERR_INVALIDPARAMS;
    if (IsEqualGUID(guid, IID_IDirect3DRampDevice)) return D3D_OK;
    for (const auto &format : formats)
    {
        if (hardware ? !format.hardware : !format.software) continue;
        DDPIXELFORMAT pf = {};
        pf.dwSize = sizeof(pf);
        pf.dwFlags = DDPF_ZBUFFER | (format.stencil ? DDPF_STENCILBUFFER : 0);
        pf.dwZBufferBitDepth = format.bits;
        pf.dwStencilBitDepth = format.stencil;
        pf.dwZBitMask = format.z_mask;
        pf.dwStencilBitMask = format.stencil_mask;
        if (cb(&pf, ctx) == D3DENUMRET_CANCEL) break;
    }
    return D3D_OK;
}

STDMETHODIMP DDrawInstance::D3D7::EvictManagedTextures() { return D3D_OK; }

D7Engine *DDrawInstance::Engine()
{
    if (!m_engine) m_engine = new (std::nothrow) D7Engine;
    return m_engine;
}

void DDrawInstance::ReleaseEngine()
{
    delete m_engine;
    m_engine = NULL;
}
