/*
 * PROJECT:     LiberNT Direct3D 9
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Direct3D 9 resources, surfaces, textures, buffers, swapchains, queries, and stateblocks
 * COPYRIGHT:   Copyright 2026 Earzu Chan <contact@earzuchan.me>
 */

#include "d3d9_private.h"

/* ============================================================================
 * FVF & Vertex Declaration Helpers
 * ============================================================================ */

DXGI_FORMAT D3D9DeclTypeToDXGI(BYTE type)
{
    switch (type)
    {
        case D3DDECLTYPE_FLOAT1:    return DXGI_FORMAT_R32_FLOAT;
        case D3DDECLTYPE_FLOAT2:    return DXGI_FORMAT_R32G32_FLOAT;
        case D3DDECLTYPE_FLOAT3:    return DXGI_FORMAT_R32G32B32_FLOAT;
        case D3DDECLTYPE_FLOAT4:    return DXGI_FORMAT_R32G32B32A32_FLOAT;
        case D3DDECLTYPE_D3DCOLOR:  return DXGI_FORMAT_B8G8R8A8_UNORM;
        case D3DDECLTYPE_UBYTE4:    return DXGI_FORMAT_R8G8B8A8_UINT;
        case D3DDECLTYPE_SHORT2:    return DXGI_FORMAT_R16G16_SINT;
        case D3DDECLTYPE_SHORT4:    return DXGI_FORMAT_R16G16B16A16_SINT;
        case D3DDECLTYPE_UBYTE4N:   return DXGI_FORMAT_R8G8B8A8_UNORM;
        case D3DDECLTYPE_SHORT2N:   return DXGI_FORMAT_R16G16_SNORM;
        case D3DDECLTYPE_SHORT4N:   return DXGI_FORMAT_R16G16B16A16_SNORM;
        case D3DDECLTYPE_USHORT2N:  return DXGI_FORMAT_R16G16_UNORM;
        case D3DDECLTYPE_USHORT4N:  return DXGI_FORMAT_R16G16B16A16_UNORM;
        case D3DDECLTYPE_FLOAT16_2: return DXGI_FORMAT_R16G16_FLOAT;
        case D3DDECLTYPE_FLOAT16_4: return DXGI_FORMAT_R16G16B16A16_FLOAT;
        default:                    return DXGI_FORMAT_R32G32B32A32_FLOAT;
    }
}

UINT D3D9FVFToElements(DWORD fvf, D3DVERTEXELEMENT9 out[32])
{
    UINT n = 0;
    WORD off = 0;
    auto push = [&](BYTE type, BYTE usage, BYTE idx, WORD sz)
    {
        if (n < 31)
        {
            out[n].Stream = 0;
            out[n].Offset = off;
            out[n].Type = type;
            out[n].Method = D3DDECLMETHOD_DEFAULT;
            out[n].Usage = usage;
            out[n].UsageIndex = idx;
            n++;
        }
        off += sz;
    };

    DWORD pos = fvf & D3DFVF_POSITION_MASK;
    if (pos == D3DFVF_XYZ)
        push(D3DDECLTYPE_FLOAT3, D3DDECLUSAGE_POSITION, 0, 12);
    else if (pos == D3DFVF_XYZRHW)
        push(D3DDECLTYPE_FLOAT4, D3DDECLUSAGE_POSITIONT, 0, 16);
    else if (pos == D3DFVF_XYZW)
        push(D3DDECLTYPE_FLOAT4, D3DDECLUSAGE_POSITION, 0, 16);
    else if (pos == D3DFVF_XYZB1)
    {
        push(D3DDECLTYPE_FLOAT3, D3DDECLUSAGE_POSITION, 0, 12);
        push(D3DDECLTYPE_FLOAT1, D3DDECLUSAGE_BLENDWEIGHT, 0, 4);
    }
    else if (pos == D3DFVF_XYZB2)
    {
        push(D3DDECLTYPE_FLOAT3, D3DDECLUSAGE_POSITION, 0, 12);
        push(D3DDECLTYPE_FLOAT2, D3DDECLUSAGE_BLENDWEIGHT, 0, 8);
    }
    else if (pos == D3DFVF_XYZB3)
    {
        push(D3DDECLTYPE_FLOAT3, D3DDECLUSAGE_POSITION, 0, 12);
        push(D3DDECLTYPE_FLOAT3, D3DDECLUSAGE_BLENDWEIGHT, 0, 12);
    }
    else if (pos == D3DFVF_XYZB4)
    {
        push(D3DDECLTYPE_FLOAT3, D3DDECLUSAGE_POSITION, 0, 12);
        push(D3DDECLTYPE_FLOAT4, D3DDECLUSAGE_BLENDWEIGHT, 0, 16);
    }

    if (fvf & D3DFVF_NORMAL)
        push(D3DDECLTYPE_FLOAT3, D3DDECLUSAGE_NORMAL, 0, 12);
    if (fvf & D3DFVF_PSIZE)
        push(D3DDECLTYPE_FLOAT1, D3DDECLUSAGE_PSIZE, 0, 4);
    if (fvf & D3DFVF_DIFFUSE)
        push(D3DDECLTYPE_D3DCOLOR, D3DDECLUSAGE_COLOR, 0, 4);
    if (fvf & D3DFVF_SPECULAR)
        push(D3DDECLTYPE_D3DCOLOR, D3DDECLUSAGE_COLOR, 1, 4);

    UINT tex_count = (fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
    if (tex_count > 8) tex_count = 8;
    for (UINT i = 0; i < tex_count; ++i)
    {
        DWORD size_code = (fvf >> (16 + i * 2)) & 3u;
        switch (size_code)
        {
            case D3DFVF_TEXTUREFORMAT1: push(D3DDECLTYPE_FLOAT1, D3DDECLUSAGE_TEXCOORD, (BYTE)i, 4); break;
            case D3DFVF_TEXTUREFORMAT3: push(D3DDECLTYPE_FLOAT3, D3DDECLUSAGE_TEXCOORD, (BYTE)i, 12); break;
            case D3DFVF_TEXTUREFORMAT4: push(D3DDECLTYPE_FLOAT4, D3DDECLUSAGE_TEXCOORD, (BYTE)i, 16); break;
            default:                    push(D3DDECLTYPE_FLOAT2, D3DDECLUSAGE_TEXCOORD, (BYTE)i, 8); break;
        }
    }

    out[n] = D3DDECL_END();
    return n;
}

UINT D3D9FVFStride(DWORD fvf)
{
    D3DVERTEXELEMENT9 elems[32];
    UINT n = D3D9FVFToElements(fvf, elems);
    if (n == 0) return 0;
    const D3DVERTEXELEMENT9 &last = elems[n - 1];
    UINT last_sz = 4;
    switch (last.Type)
    {
        case D3DDECLTYPE_FLOAT1: case D3DDECLTYPE_D3DCOLOR: case D3DDECLTYPE_UBYTE4:
        case D3DDECLTYPE_SHORT2: case D3DDECLTYPE_UBYTE4N: case D3DDECLTYPE_SHORT2N:
        case D3DDECLTYPE_USHORT2N: case D3DDECLTYPE_FLOAT16_2: last_sz = 4; break;
        case D3DDECLTYPE_FLOAT2: case D3DDECLTYPE_SHORT4: case D3DDECLTYPE_SHORT4N:
        case D3DDECLTYPE_USHORT4N: case D3DDECLTYPE_FLOAT16_4: last_sz = 8; break;
        case D3DDECLTYPE_FLOAT3: last_sz = 12; break;
        case D3DDECLTYPE_FLOAT4: last_sz = 16; break;
    }
    return last.Offset + last_sz;
}

/* ============================================================================
 * D3D9Surface
 * ============================================================================ */

D3D9Surface::D3D9Surface(D3D9Device *dev, IUnknown *container, const D3DSURFACE_DESC &desc,
                         ID3D11Texture2D *tex, UINT mip, UINT slice, BOOL owns_tex)
    : m_ref(1), m_int_ref(0), m_device(dev), m_container(container), m_desc(desc),
      m_tex(tex), m_staging(NULL), m_rtv(NULL), m_dsv(NULL), m_srv(NULL),
      m_subresource(0), m_mip_level(mip), m_array_slice(slice), m_owns_tex(owns_tex),
      m_sysmem(NULL), m_sysmem_pitch(0), m_locked(FALSE), m_lock_readonly(FALSE),
      m_cpu_dirty(FALSE), m_gpu_dirty(FALSE), m_dc(NULL), m_dc_bmp(NULL), m_dc_old_bmp(NULL), m_dc_bits(NULL)
{
    if (!m_container && m_device)
        m_device->AddRef();
    if (m_tex)
    {
        if (m_owns_tex)
            m_tex->AddRef();
        D3D11_TEXTURE2D_DESC td = {};
        m_tex->GetDesc(&td);
        m_subresource = D3D11CalcSubresource(m_mip_level, m_array_slice, td.MipLevels);
    }
}

D3D9Surface::~D3D9Surface()
{
    if (m_dc)
        ReleaseDC(m_dc);
    SafeRelease(m_rtv);
    SafeRelease(m_dsv);
    SafeRelease(m_srv);
    SafeRelease(m_staging);
    if (m_owns_tex)
        SafeRelease(m_tex);
    free(m_sysmem);
}

ID3D11RenderTargetView *D3D9Surface::GetRTV()
{
    if (m_rtv || !m_tex || !m_device)
        return m_rtv;
    if (D3D9FormatIsDepthStencil(m_desc.Format) || m_desc.Format == D3DFMT_NULL)
        return NULL;
    D3D11_TEXTURE2D_DESC td = {};
    m_tex->GetDesc(&td);
    if (!(td.BindFlags & D3D11_BIND_RENDER_TARGET))
        return NULL;
    D3D11_RENDER_TARGET_VIEW_DESC vd = {};
    vd.Format = td.Format;
    if (td.ArraySize > 1)
    {
        vd.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY;
        vd.Texture2DArray.MipSlice = m_mip_level;
        vd.Texture2DArray.FirstArraySlice = m_array_slice;
        vd.Texture2DArray.ArraySize = 1;
    }
    else
    {
        vd.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
        vd.Texture2D.MipSlice = m_mip_level;
    }
    m_device->m_d3d11->CreateRenderTargetView(m_tex, &vd, &m_rtv);
    return m_rtv;
}

ID3D11DepthStencilView *D3D9Surface::GetDSV()
{
    if (m_dsv || !m_tex || !m_device)
        return m_dsv;
    if (!D3D9FormatIsDepthStencil(m_desc.Format))
        return NULL;
    D3D11_TEXTURE2D_DESC td = {};
    m_tex->GetDesc(&td);
    if (!(td.BindFlags & D3D11_BIND_DEPTH_STENCIL))
        return NULL;
    D3D11_DEPTH_STENCIL_VIEW_DESC vd = {};
    vd.Format = D3D9FormatToDXGIDSV(m_desc.Format);
    vd.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
    vd.Texture2D.MipSlice = m_mip_level;
    m_device->m_d3d11->CreateDepthStencilView(m_tex, &vd, &m_dsv);
    return m_dsv;
}

ID3D11ShaderResourceView *D3D9Surface::GetSRV()
{
    if (m_srv || !m_tex || !m_device)
        return m_srv;
    D3D11_TEXTURE2D_DESC td = {};
    m_tex->GetDesc(&td);
    if (!(td.BindFlags & D3D11_BIND_SHADER_RESOURCE))
        return NULL;
    D3D11_SHADER_RESOURCE_VIEW_DESC vd = {};
    vd.Format = D3D9FormatToDXGISRV(m_desc.Format);
    vd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    vd.Texture2D.MostDetailedMip = m_mip_level;
    vd.Texture2D.MipLevels = 1;
    m_device->m_d3d11->CreateShaderResourceView(m_tex, &vd, &m_srv);
    return m_srv;
}

bool D3D9Surface::EnsureSysMem()
{
    if (m_sysmem) return true;
    m_sysmem_pitch = D3D9CalcRowPitch(m_desc.Format, m_desc.Width);
    UINT total = D3D9CalcSlicePitch(m_desc.Format, m_desc.Width, m_desc.Height);
    if (total == 0) total = 4;
    m_sysmem = (BYTE *)calloc(1, total);
    return m_sysmem != NULL;
}

bool D3D9Surface::EnsureStaging()
{
    if (m_staging) return true;
    if (!m_tex || !m_device) return false;
    D3D11_TEXTURE2D_DESC td = {};
    m_tex->GetDesc(&td);
    D3D11_TEXTURE2D_DESC sd = {};
    sd.Width = m_desc.Width;
    sd.Height = m_desc.Height;
    sd.MipLevels = 1;
    sd.ArraySize = 1;
    sd.Format = td.Format;
    sd.SampleDesc.Count = 1;
    sd.Usage = D3D11_USAGE_STAGING;
    sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ | D3D11_CPU_ACCESS_WRITE;
    return SUCCEEDED(m_device->m_d3d11->CreateTexture2D(&sd, NULL, &m_staging));
}

void D3D9Surface::UploadSysMemToGPU()
{
    if (!m_tex || !m_sysmem || !m_device)
        return;
    if (D3D9FormatNeedsCPUConvert(m_desc.Format))
    {
        UINT rgba_pitch = m_desc.Width * 4;
        BYTE *tmp = (BYTE *)malloc((size_t)rgba_pitch * m_desc.Height);
        if (tmp)
        {
            D3D9ConvertToRGBA8(m_desc.Format, m_sysmem, m_sysmem_pitch, tmp, rgba_pitch, m_desc.Width, m_desc.Height);
            m_device->m_ctx->UpdateSubresource(m_tex, m_subresource, NULL, tmp, rgba_pitch, 0);
            free(tmp);
        }
    }
    else if (D3D9FormatNeedsRB10Swap(m_desc.Format))
    {
        UINT tmp_pitch = m_desc.Width * 4;
        BYTE *tmp = (BYTE *)malloc((size_t)tmp_pitch * m_desc.Height);
        if (tmp)
        {
            D3D9SwapRB10(m_sysmem, m_sysmem_pitch, tmp, tmp_pitch, m_desc.Width, m_desc.Height);
            m_device->m_ctx->UpdateSubresource(m_tex, m_subresource, NULL, tmp, tmp_pitch, 0);
            free(tmp);
        }
    }
    else
    {
        m_device->m_ctx->UpdateSubresource(m_tex, m_subresource, NULL, m_sysmem, m_sysmem_pitch, 0);
    }
    m_cpu_dirty = FALSE;
    m_gpu_dirty = FALSE;
}

void D3D9Surface::DownloadGPUToSysMem()
{
    if (!m_tex || !m_device)
        return;
    if (!EnsureSysMem() || !EnsureStaging())
        return;
    m_device->m_ctx->CopySubresourceRegion(m_staging, 0, 0, 0, 0, m_tex, m_subresource, NULL);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(m_device->m_ctx->Map(m_staging, 0, D3D11_MAP_READ, 0, &mapped)))
    {
        if (D3D9FormatNeedsCPUConvert(m_desc.Format))
        {
            D3D9ConvertFromRGBA8(m_desc.Format, (const BYTE *)mapped.pData, mapped.RowPitch,
                                 m_sysmem, m_sysmem_pitch, m_desc.Width, m_desc.Height);
        }
        else if (D3D9FormatNeedsRB10Swap(m_desc.Format))
        {
            D3D9SwapRB10((const BYTE *)mapped.pData, mapped.RowPitch,
                         m_sysmem, m_sysmem_pitch, m_desc.Width, m_desc.Height);
        }
        else
        {
            UINT rows = D3D9FormatIsBlockCompressed(m_desc.Format) ? ((m_desc.Height + 3) / 4) : m_desc.Height;
            if (rows == 0) rows = 1;
            UINT copy_bytes = m_sysmem_pitch < mapped.RowPitch ? m_sysmem_pitch : mapped.RowPitch;
            for (UINT y = 0; y < rows; ++y)
                memcpy(m_sysmem + (size_t)y * m_sysmem_pitch, (const BYTE *)mapped.pData + (size_t)y * mapped.RowPitch, copy_bytes);
        }
        m_device->m_ctx->Unmap(m_staging, 0);
    }
    m_gpu_dirty = FALSE;
}

HRESULT STDMETHODCALLTYPE D3D9Surface::QueryInterface(REFIID riid, void **ppv)
{
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirect3DResource9) || IsEqualGUID(riid, IID_IDirect3DSurface9))
    {
        *ppv = this;
        AddRef();
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

void D3D9Surface::AddIntRef()
{
    if (m_container)
        m_container->AddRef();
    else
        InterlockedIncrement(&m_int_ref);
}

void D3D9Surface::ReleaseIntRef()
{
    if (m_container)
    {
        m_container->Release();
        return;
    }
    if (InterlockedDecrement(&m_int_ref) == 0 && InterlockedCompareExchange(&m_ref, 0, 0) == 0)
        delete this;
}

ULONG STDMETHODCALLTYPE D3D9Surface::AddRef()
{
    if (m_container)
        return m_container->AddRef();
    ULONG r = InterlockedIncrement(&m_ref);
    if (r == 1 && m_device)
        m_device->AddRef();
    return r;
}

ULONG STDMETHODCALLTYPE D3D9Surface::Release()
{
    if (m_container)
        return m_container->Release();
    D3D9Device *dev = m_device;
    ULONG r = InterlockedDecrement(&m_ref);
    if (r == 0)
    {
        if (InterlockedCompareExchange(&m_int_ref, 0, 0) == 0)
            delete this;
        if (dev)
            dev->Release();
    }
    return r;
}

HRESULT STDMETHODCALLTYPE D3D9Surface::GetDevice(IDirect3DDevice9 **ppDevice)
{
    if (!ppDevice || !m_device) return D3DERR_INVALIDCALL;
    *ppDevice = (IDirect3DDevice9 *)m_device;
    m_device->AddRef();
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Surface::SetPrivateData(REFGUID g, const void *d, DWORD s, DWORD f) { return m_private.Set(g, d, s, f); }
HRESULT STDMETHODCALLTYPE D3D9Surface::GetPrivateData(REFGUID g, void *d, DWORD *s) { return m_private.Get(g, d, s); }
HRESULT STDMETHODCALLTYPE D3D9Surface::FreePrivateData(REFGUID g) { return m_private.Free(g); }
DWORD STDMETHODCALLTYPE D3D9Surface::SetPriority(DWORD) { return 0; }
DWORD STDMETHODCALLTYPE D3D9Surface::GetPriority() { return 0; }
void STDMETHODCALLTYPE D3D9Surface::PreLoad() { if (m_cpu_dirty) UploadSysMemToGPU(); }
D3DRESOURCETYPE STDMETHODCALLTYPE D3D9Surface::GetType() { return D3DRTYPE_SURFACE; }

HRESULT STDMETHODCALLTYPE D3D9Surface::GetContainer(REFIID riid, void **ppContainer)
{
    if (!ppContainer) return D3DERR_INVALIDCALL;
    if (m_container)
        return m_container->QueryInterface(riid, ppContainer);
    if (m_device)
        return m_device->QueryInterface(riid, ppContainer);
    *ppContainer = NULL;
    return E_NOINTERFACE;
}

HRESULT STDMETHODCALLTYPE D3D9Surface::GetDesc(D3DSURFACE_DESC *pDesc)
{
    if (!pDesc) return D3DERR_INVALIDCALL;
    *pDesc = m_desc;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Surface::LockRect(D3DLOCKED_RECT *pLockedRect, const RECT *pRect, DWORD Flags)
{
    D3D9DeviceLock lock(m_device);
    if (!pLockedRect || m_locked)
        return D3DERR_INVALIDCALL;
    if (pRect)
    {
        if (pRect->left < 0 || pRect->top < 0 || pRect->right > (LONG)m_desc.Width ||
            pRect->bottom > (LONG)m_desc.Height || pRect->left >= pRect->right || pRect->top >= pRect->bottom)
            return D3DERR_INVALIDCALL;
    }

    if (!EnsureSysMem())
        return E_OUTOFMEMORY;

    if (m_tex && !m_cpu_dirty && (m_gpu_dirty || m_desc.Pool == D3DPOOL_DEFAULT))
    {
        if (!(Flags & (D3DLOCK_DISCARD | D3DLOCK_NOOVERWRITE)) || (Flags & D3DLOCK_READONLY))
            DownloadGPUToSysMem();
    }

    BYTE *ptr = m_sysmem;
    if (pRect)
    {
        if (D3D9FormatIsBlockCompressed(m_desc.Format))
        {
            UINT bx = (UINT)pRect->left / 4;
            UINT by = (UINT)pRect->top / 4;
            UINT bsz = (m_desc.Format == D3DFMT_DXT1) ? 8u : 16u;
            ptr += (size_t)by * m_sysmem_pitch + (size_t)bx * bsz;
        }
        else
        {
            ptr += (size_t)pRect->top * m_sysmem_pitch + (size_t)pRect->left * D3D9FormatBytesPerPixel(m_desc.Format);
        }
    }
    pLockedRect->Pitch = (INT)m_sysmem_pitch;
    pLockedRect->pBits = ptr;
    m_locked = TRUE;
    m_lock_readonly = (Flags & D3DLOCK_READONLY) != 0;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Surface::UnlockRect()
{
    D3D9DeviceLock lock(m_device);
    if (!m_locked)
        return D3DERR_INVALIDCALL;
    m_locked = FALSE;
    if (!m_lock_readonly)
    {
        m_cpu_dirty = TRUE;
        if (m_tex && (m_desc.Pool == D3DPOOL_DEFAULT || m_desc.Pool == D3DPOOL_MANAGED))
            UploadSysMemToGPU();
    }
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Surface::GetDC(HDC *phdc)
{
    D3D9DeviceLock lock(m_device);
    if (!phdc || m_dc)
        return D3DERR_INVALIDCALL;
    if (!EnsureSysMem())
        return E_OUTOFMEMORY;
    if (m_tex && !m_cpu_dirty)
        DownloadGPUToSysMem();

    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = (LONG)m_desc.Width;
    bmi.bmiHeader.biHeight = -(LONG)m_desc.Height;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    m_dc = CreateCompatibleDC(NULL);
    if (!m_dc)
        return D3DERR_INVALIDCALL;
    m_dc_bmp = CreateDIBSection(m_dc, &bmi, DIB_RGB_COLORS, (void **)&m_dc_bits, NULL, 0);
    if (!m_dc_bmp || !m_dc_bits)
    {
        DeleteDC(m_dc);
        m_dc = NULL;
        return E_OUTOFMEMORY;
    }
    m_dc_old_bmp = (HBITMAP)SelectObject(m_dc, m_dc_bmp);
    UINT dst_pitch = m_desc.Width * 4;
    if (m_desc.Format == D3DFMT_A8R8G8B8 || m_desc.Format == D3DFMT_X8R8G8B8)
    {
        for (UINT y = 0; y < m_desc.Height; ++y)
            memcpy(m_dc_bits + (size_t)y * dst_pitch, m_sysmem + (size_t)y * m_sysmem_pitch, dst_pitch);
    }
    else if (D3D9FormatNeedsCPUConvert(m_desc.Format))
    {
        D3D9ConvertToRGBA8(m_desc.Format, m_sysmem, m_sysmem_pitch, m_dc_bits, dst_pitch, m_desc.Width, m_desc.Height);
    }
    else if (D3D9FormatNeedsRB10Swap(m_desc.Format))
    {
        for (UINT y = 0; y < m_desc.Height; ++y)
        {
            const DWORD *s = (const DWORD *)(m_sysmem + (size_t)y * m_sysmem_pitch);
            DWORD *d = (DWORD *)(m_dc_bits + (size_t)y * dst_pitch);
            for (UINT x = 0; x < m_desc.Width; ++x)
            {
                DWORD p = s[x];
                DWORD a = ((p >> 30) & 3u) * 85u;
                DWORD r = (p >> 22) & 0xFFu;
                DWORD g = (p >> 12) & 0xFFu;
                DWORD b = (p >> 2) & 0xFFu;
                d[x] = (a << 24) | (r << 16) | (g << 8) | b;
            }
        }
    }
    *phdc = m_dc;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Surface::ReleaseDC(HDC hdc)
{
    D3D9DeviceLock lock(m_device);
    if (!m_dc || hdc != m_dc)
        return D3DERR_INVALIDCALL;
    GdiFlush();
    UINT src_pitch = m_desc.Width * 4;
    if (m_sysmem && m_dc_bits)
    {
        if (m_desc.Format == D3DFMT_A8R8G8B8 || m_desc.Format == D3DFMT_X8R8G8B8)
        {
            for (UINT y = 0; y < m_desc.Height; ++y)
                memcpy(m_sysmem + (size_t)y * m_sysmem_pitch, m_dc_bits + (size_t)y * src_pitch, src_pitch);
        }
        else if (D3D9FormatNeedsCPUConvert(m_desc.Format))
        {
            D3D9ConvertFromRGBA8(m_desc.Format, m_dc_bits, src_pitch, m_sysmem, m_sysmem_pitch, m_desc.Width, m_desc.Height);
        }
        else if (D3D9FormatNeedsRB10Swap(m_desc.Format))
        {
            for (UINT y = 0; y < m_desc.Height; ++y)
            {
                const DWORD *s = (const DWORD *)(m_dc_bits + (size_t)y * src_pitch);
                DWORD *d = (DWORD *)(m_sysmem + (size_t)y * m_sysmem_pitch);
                for (UINT x = 0; x < m_desc.Width; ++x)
                {
                    DWORD p = s[x];
                    DWORD a2 = (p >> 30) & 3u;
                    DWORD r8 = (p >> 16) & 0xFFu;
                    DWORD g8 = (p >> 8) & 0xFFu;
                    DWORD b8 = p & 0xFFu;
                    DWORD r10 = (r8 << 2) | (r8 >> 6);
                    DWORD g10 = (g8 << 2) | (g8 >> 6);
                    DWORD b10 = (b8 << 2) | (b8 >> 6);
                    d[x] = (a2 << 30) | (r10 << 20) | (g10 << 10) | b10;
                }
            }
        }
        m_cpu_dirty = TRUE;
        if (m_tex)
            UploadSysMemToGPU();
    }
    SelectObject(m_dc, m_dc_old_bmp);
    DeleteObject(m_dc_bmp);
    DeleteDC(m_dc);
    m_dc = NULL;
    m_dc_bmp = NULL;
    m_dc_old_bmp = NULL;
    m_dc_bits = NULL;
    return D3D_OK;
}

/* ============================================================================
 * D3D9Texture
 * ============================================================================ */

D3D9Texture::D3D9Texture(D3D9Device *dev, UINT w, UINT h, UINT levels, DWORD usage, D3DFORMAT fmt, D3DPOOL pool)
    : m_ref(1), m_device(dev), m_width(w), m_height(h), m_levels(levels), m_usage(usage),
      m_format(fmt), m_pool(pool), m_lod(0), m_autogen_filter(D3DTEXF_LINEAR), m_tex(NULL), m_srv(NULL)
{
    if (m_device) m_device->AddRef();
}

D3D9Texture::~D3D9Texture()
{
    for (size_t i = 0; i < m_surfaces.count; ++i)
        delete m_surfaces[i];
    SafeRelease(m_srv);
    SafeRelease(m_tex);
    if (m_device) m_device->Release();
}

HRESULT D3D9Texture::Initialize(HANDLE *shared_handle)
{
    if (m_width == 0 || m_height == 0)
        return D3DERR_INVALIDCALL;
    if (m_levels == 0)
        m_levels = D3D9CalcMipLevels(m_width, m_height, 1);

    bool is_ds = D3D9FormatIsDepthStencil(m_format);
    DXGI_FORMAT dxgi_fmt = D3D9FormatToDXGI(m_format, is_ds);
    if (dxgi_fmt == DXGI_FORMAT_UNKNOWN)
        return D3DERR_INVALIDCALL;

    if (m_pool != D3DPOOL_SYSTEMMEM && m_pool != D3DPOOL_SCRATCH)
    {
        if (shared_handle && *shared_handle)
        {
            HRESULT hr = m_device->m_d3d11->OpenSharedResource(*shared_handle, IID_ID3D11Texture2D, (void **)&m_tex);
            if (FAILED(hr))
                return D3DERR_INVALIDCALL;
        }
        else
        {
            D3D11_TEXTURE2D_DESC td = {};
            td.Width = m_width;
            td.Height = m_height;
            td.MipLevels = m_levels;
            td.ArraySize = 1;
            td.Format = dxgi_fmt;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_DEFAULT;
            td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            if (is_ds)
                td.BindFlags |= D3D11_BIND_DEPTH_STENCIL;
            else if ((m_usage & D3DUSAGE_RENDERTARGET) || (m_usage & D3DUSAGE_AUTOGENMIPMAP))
            {
                if (!D3D9FormatIsBlockCompressed(m_format) && !D3D9FormatNeedsCPUConvert(m_format))
                    td.BindFlags |= D3D11_BIND_RENDER_TARGET;
            }
            if (m_usage & D3DUSAGE_AUTOGENMIPMAP)
                td.MiscFlags |= D3D11_RESOURCE_MISC_GENERATE_MIPS;
            if (shared_handle)
                td.MiscFlags |= D3D11_RESOURCE_MISC_SHARED;

            HRESULT hr = m_device->m_d3d11->CreateTexture2D(&td, NULL, &m_tex);
            if (FAILED(hr))
                return D3DERR_OUTOFVIDEOMEMORY;
            if (shared_handle)
            {
                IDXGIResource *res = NULL;
                if (SUCCEEDED(m_tex->QueryInterface(IID_IDXGIResource, (void **)&res)) && res)
                {
                    res->GetSharedHandle(shared_handle);
                    res->Release();
                }
            }
        }
    }

    for (UINT l = 0; l < m_levels; ++l)
    {
        D3DSURFACE_DESC sd = {};
        sd.Format = m_format;
        sd.Type = D3DRTYPE_SURFACE;
        sd.Usage = m_usage;
        sd.Pool = m_pool;
        sd.MultiSampleType = D3DMULTISAMPLE_NONE;
        sd.Width = (m_width >> l) ? (m_width >> l) : 1;
        sd.Height = (m_height >> l) ? (m_height >> l) : 1;
        D3D9Surface *surf = new (std::nothrow) D3D9Surface(m_device, (IDirect3DTexture9 *)this, sd, m_tex, l, 0, FALSE);
        if (!surf) return E_OUTOFMEMORY;
        m_surfaces.Push(surf);
    }
    return D3D_OK;
}

ID3D11ShaderResourceView *D3D9Texture::GetSRV()
{
    SyncDirtyLevels();
    if (m_srv || !m_tex)
        return m_srv;
    D3D11_SHADER_RESOURCE_VIEW_DESC vd = {};
    vd.Format = D3D9FormatToDXGISRV(m_format);
    vd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    vd.Texture2D.MostDetailedMip = 0;
    vd.Texture2D.MipLevels = m_levels;
    m_device->m_d3d11->CreateShaderResourceView(m_tex, &vd, &m_srv);
    return m_srv;
}

void D3D9Texture::SyncDirtyLevels()
{
    for (size_t i = 0; i < m_surfaces.count; ++i)
        if (m_surfaces[i]->m_cpu_dirty)
            m_surfaces[i]->UploadSysMemToGPU();
}

HRESULT STDMETHODCALLTYPE D3D9Texture::QueryInterface(REFIID riid, void **ppv)
{
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirect3DResource9) ||
        IsEqualGUID(riid, IID_IDirect3DBaseTexture9) || IsEqualGUID(riid, IID_IDirect3DTexture9))
    {
        *ppv = this;
        AddRef();
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}
ULONG STDMETHODCALLTYPE D3D9Texture::AddRef() { return InterlockedIncrement(&m_ref); }
ULONG STDMETHODCALLTYPE D3D9Texture::Release() { ULONG r = InterlockedDecrement(&m_ref); if (r == 0) delete this; return r; }
HRESULT STDMETHODCALLTYPE D3D9Texture::GetDevice(IDirect3DDevice9 **pp) { if (!pp) return D3DERR_INVALIDCALL; *pp = m_device; m_device->AddRef(); return D3D_OK; }
HRESULT STDMETHODCALLTYPE D3D9Texture::SetPrivateData(REFGUID g, const void *d, DWORD s, DWORD f) { return m_private.Set(g, d, s, f); }
HRESULT STDMETHODCALLTYPE D3D9Texture::GetPrivateData(REFGUID g, void *d, DWORD *s) { return m_private.Get(g, d, s); }
HRESULT STDMETHODCALLTYPE D3D9Texture::FreePrivateData(REFGUID g) { return m_private.Free(g); }
DWORD STDMETHODCALLTYPE D3D9Texture::SetPriority(DWORD) { return 0; }
DWORD STDMETHODCALLTYPE D3D9Texture::GetPriority() { return 0; }
void STDMETHODCALLTYPE D3D9Texture::PreLoad() { D3D9DeviceLock lock(m_device); SyncDirtyLevels(); }
D3DRESOURCETYPE STDMETHODCALLTYPE D3D9Texture::GetType() { return D3DRTYPE_TEXTURE; }
DWORD STDMETHODCALLTYPE D3D9Texture::SetLOD(DWORD l) { DWORD old = m_lod; m_lod = l; return old; }
DWORD STDMETHODCALLTYPE D3D9Texture::GetLOD() { return m_lod; }
DWORD STDMETHODCALLTYPE D3D9Texture::GetLevelCount() { return m_levels; }
HRESULT STDMETHODCALLTYPE D3D9Texture::SetAutoGenFilterType(D3DTEXTUREFILTERTYPE t) { m_autogen_filter = t; return D3D_OK; }
D3DTEXTUREFILTERTYPE STDMETHODCALLTYPE D3D9Texture::GetAutoGenFilterType() { return m_autogen_filter; }
void STDMETHODCALLTYPE D3D9Texture::GenerateMipSubLevels()
{
    D3D9DeviceLock lock(m_device);
    if (m_srv || GetSRV())
        m_device->m_ctx->GenerateMips(m_srv);
}
HRESULT STDMETHODCALLTYPE D3D9Texture::GetLevelDesc(UINT Level, D3DSURFACE_DESC *pDesc)
{
    if (Level >= m_surfaces.count || !pDesc) return D3DERR_INVALIDCALL;
    return m_surfaces[Level]->GetDesc(pDesc);
}
HRESULT STDMETHODCALLTYPE D3D9Texture::GetSurfaceLevel(UINT Level, IDirect3DSurface9 **ppSurfaceLevel)
{
    if (Level >= m_surfaces.count || !ppSurfaceLevel) return D3DERR_INVALIDCALL;
    *ppSurfaceLevel = m_surfaces[Level];
    m_surfaces[Level]->AddRef();
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE D3D9Texture::LockRect(UINT Level, D3DLOCKED_RECT *pLockedRect, const RECT *pRect, DWORD Flags)
{
    if (Level >= m_surfaces.count) return D3DERR_INVALIDCALL;
    return m_surfaces[Level]->LockRect(pLockedRect, pRect, Flags);
}
HRESULT STDMETHODCALLTYPE D3D9Texture::UnlockRect(UINT Level)
{
    if (Level >= m_surfaces.count) return D3DERR_INVALIDCALL;
    return m_surfaces[Level]->UnlockRect();
}
HRESULT STDMETHODCALLTYPE D3D9Texture::AddDirtyRect(const RECT *)
{
    D3D9DeviceLock lock(m_device);
    if (m_surfaces.count > 0) m_surfaces[0]->m_cpu_dirty = TRUE;
    return D3D_OK;
}

/* ============================================================================
 * D3D9CubeTexture
 * ============================================================================ */

D3D9CubeTexture::D3D9CubeTexture(D3D9Device *dev, UINT edge, UINT levels, DWORD usage, D3DFORMAT fmt, D3DPOOL pool)
    : m_ref(1), m_device(dev), m_edge(edge), m_levels(levels), m_usage(usage),
      m_format(fmt), m_pool(pool), m_lod(0), m_autogen_filter(D3DTEXF_LINEAR), m_tex(NULL), m_srv(NULL)
{
    if (m_device) m_device->AddRef();
}

D3D9CubeTexture::~D3D9CubeTexture()
{
    for (size_t i = 0; i < m_surfaces.count; ++i)
        delete m_surfaces[i];
    SafeRelease(m_srv);
    SafeRelease(m_tex);
    if (m_device) m_device->Release();
}

HRESULT D3D9CubeTexture::Initialize(HANDLE *shared_handle)
{
    if (m_edge == 0) return D3DERR_INVALIDCALL;
    if (m_levels == 0) m_levels = D3D9CalcMipLevels(m_edge, m_edge, 1);
    DXGI_FORMAT dxgi_fmt = D3D9FormatToDXGI(m_format);
    if (dxgi_fmt == DXGI_FORMAT_UNKNOWN) return D3DERR_INVALIDCALL;

    if (m_pool != D3DPOOL_SYSTEMMEM && m_pool != D3DPOOL_SCRATCH)
    {
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = m_edge;
        td.Height = m_edge;
        td.MipLevels = m_levels;
        td.ArraySize = 6;
        td.Format = dxgi_fmt;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if ((m_usage & D3DUSAGE_RENDERTARGET) && !D3D9FormatIsBlockCompressed(m_format))
            td.BindFlags |= D3D11_BIND_RENDER_TARGET;
        td.MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE;
        if (shared_handle) td.MiscFlags |= D3D11_RESOURCE_MISC_SHARED;
        if (FAILED(m_device->m_d3d11->CreateTexture2D(&td, NULL, &m_tex)))
            return D3DERR_OUTOFVIDEOMEMORY;
    }

    for (UINT f = 0; f < 6; ++f)
    {
        for (UINT l = 0; l < m_levels; ++l)
        {
            D3DSURFACE_DESC sd = {};
            sd.Format = m_format;
            sd.Type = D3DRTYPE_SURFACE;
            sd.Usage = m_usage;
            sd.Pool = m_pool;
            sd.Width = (m_edge >> l) ? (m_edge >> l) : 1;
            sd.Height = sd.Width;
            D3D9Surface *surf = new (std::nothrow) D3D9Surface(m_device, (IDirect3DCubeTexture9 *)this, sd, m_tex, l, f, FALSE);
            if (!surf) return E_OUTOFMEMORY;
            m_surfaces.Push(surf);
        }
    }
    return D3D_OK;
}

ID3D11ShaderResourceView *D3D9CubeTexture::GetSRV()
{
    SyncDirtyLevels();
    if (m_srv || !m_tex) return m_srv;
    D3D11_SHADER_RESOURCE_VIEW_DESC vd = {};
    vd.Format = D3D9FormatToDXGISRV(m_format);
    vd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBE;
    vd.TextureCube.MostDetailedMip = 0;
    vd.TextureCube.MipLevels = m_levels;
    m_device->m_d3d11->CreateShaderResourceView(m_tex, &vd, &m_srv);
    return m_srv;
}

void D3D9CubeTexture::SyncDirtyLevels()
{
    for (size_t i = 0; i < m_surfaces.count; ++i)
        if (m_surfaces[i]->m_cpu_dirty)
            m_surfaces[i]->UploadSysMemToGPU();
}

HRESULT STDMETHODCALLTYPE D3D9CubeTexture::QueryInterface(REFIID riid, void **ppv)
{
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirect3DResource9) ||
        IsEqualGUID(riid, IID_IDirect3DBaseTexture9) || IsEqualGUID(riid, IID_IDirect3DCubeTexture9))
    {
        *ppv = this; AddRef(); return S_OK;
    }
    *ppv = NULL; return E_NOINTERFACE;
}
ULONG STDMETHODCALLTYPE D3D9CubeTexture::AddRef() { return InterlockedIncrement(&m_ref); }
ULONG STDMETHODCALLTYPE D3D9CubeTexture::Release() { ULONG r = InterlockedDecrement(&m_ref); if (r == 0) delete this; return r; }
HRESULT STDMETHODCALLTYPE D3D9CubeTexture::GetDevice(IDirect3DDevice9 **pp) { if (!pp) return D3DERR_INVALIDCALL; *pp = m_device; m_device->AddRef(); return D3D_OK; }
HRESULT STDMETHODCALLTYPE D3D9CubeTexture::SetPrivateData(REFGUID g, const void *d, DWORD s, DWORD f) { return m_private.Set(g, d, s, f); }
HRESULT STDMETHODCALLTYPE D3D9CubeTexture::GetPrivateData(REFGUID g, void *d, DWORD *s) { return m_private.Get(g, d, s); }
HRESULT STDMETHODCALLTYPE D3D9CubeTexture::FreePrivateData(REFGUID g) { return m_private.Free(g); }
DWORD STDMETHODCALLTYPE D3D9CubeTexture::SetPriority(DWORD) { return 0; }
DWORD STDMETHODCALLTYPE D3D9CubeTexture::GetPriority() { return 0; }
void STDMETHODCALLTYPE D3D9CubeTexture::PreLoad() { D3D9DeviceLock lock(m_device); SyncDirtyLevels(); }
D3DRESOURCETYPE STDMETHODCALLTYPE D3D9CubeTexture::GetType() { return D3DRTYPE_CUBETEXTURE; }
DWORD STDMETHODCALLTYPE D3D9CubeTexture::SetLOD(DWORD l) { DWORD o = m_lod; m_lod = l; return o; }
DWORD STDMETHODCALLTYPE D3D9CubeTexture::GetLOD() { return m_lod; }
DWORD STDMETHODCALLTYPE D3D9CubeTexture::GetLevelCount() { return m_levels; }
HRESULT STDMETHODCALLTYPE D3D9CubeTexture::SetAutoGenFilterType(D3DTEXTUREFILTERTYPE t) { m_autogen_filter = t; return D3D_OK; }
D3DTEXTUREFILTERTYPE STDMETHODCALLTYPE D3D9CubeTexture::GetAutoGenFilterType() { return m_autogen_filter; }
void STDMETHODCALLTYPE D3D9CubeTexture::GenerateMipSubLevels() { D3D9DeviceLock lock(m_device); if (m_srv || GetSRV()) m_device->m_ctx->GenerateMips(m_srv); }
HRESULT STDMETHODCALLTYPE D3D9CubeTexture::GetLevelDesc(UINT Level, D3DSURFACE_DESC *pDesc)
{
    if (Level >= m_levels || !pDesc) return D3DERR_INVALIDCALL;
    return m_surfaces[Level]->GetDesc(pDesc);
}
HRESULT STDMETHODCALLTYPE D3D9CubeTexture::GetCubeMapSurface(D3DCUBEMAP_FACES Face, UINT Level, IDirect3DSurface9 **pp)
{
    if ((UINT)Face >= 6 || Level >= m_levels || !pp) return D3DERR_INVALIDCALL;
    D3D9Surface *s = m_surfaces[(UINT)Face * m_levels + Level];
    *pp = s; s->AddRef(); return D3D_OK;
}
HRESULT STDMETHODCALLTYPE D3D9CubeTexture::LockRect(D3DCUBEMAP_FACES Face, UINT Level, D3DLOCKED_RECT *lr, const RECT *r, DWORD f)
{
    if ((UINT)Face >= 6 || Level >= m_levels) return D3DERR_INVALIDCALL;
    return m_surfaces[(UINT)Face * m_levels + Level]->LockRect(lr, r, f);
}
HRESULT STDMETHODCALLTYPE D3D9CubeTexture::UnlockRect(D3DCUBEMAP_FACES Face, UINT Level)
{
    if ((UINT)Face >= 6 || Level >= m_levels) return D3DERR_INVALIDCALL;
    return m_surfaces[(UINT)Face * m_levels + Level]->UnlockRect();
}
HRESULT STDMETHODCALLTYPE D3D9CubeTexture::AddDirtyRect(D3DCUBEMAP_FACES Face, const RECT *)
{
    D3D9DeviceLock lock(m_device);
    if ((UINT)Face < 6 && m_levels > 0) m_surfaces[(UINT)Face * m_levels]->m_cpu_dirty = TRUE;
    return D3D_OK;
}

/* ============================================================================
 * D3D9Volume & D3D9VolumeTexture
 * ============================================================================ */

D3D9Volume::D3D9Volume(D3D9Device *dev, D3D9VolumeTexture *container, const D3DVOLUME_DESC &desc, UINT mip)
    : m_ref(1), m_device(dev), m_container(container), m_desc(desc), m_mip_level(mip),
      m_sysmem(NULL), m_row_pitch(0), m_slice_pitch(0), m_locked(FALSE), m_dirty(FALSE)
{
    m_row_pitch = D3D9CalcRowPitch(m_desc.Format, m_desc.Width);
    m_slice_pitch = D3D9CalcSlicePitch(m_desc.Format, m_desc.Width, m_desc.Height);
}

D3D9Volume::~D3D9Volume() { free(m_sysmem); }

HRESULT STDMETHODCALLTYPE D3D9Volume::QueryInterface(REFIID riid, void **ppv)
{
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirect3DVolume9))
    {
        *ppv = this; AddRef(); return S_OK;
    }
    *ppv = NULL; return E_NOINTERFACE;
}
ULONG STDMETHODCALLTYPE D3D9Volume::AddRef() { return m_container ? m_container->AddRef() : InterlockedIncrement(&m_ref); }
ULONG STDMETHODCALLTYPE D3D9Volume::Release()
{
    if (m_container) return m_container->Release();
    ULONG r = InterlockedDecrement(&m_ref); if (r == 0) delete this; return r;
}
HRESULT STDMETHODCALLTYPE D3D9Volume::GetDevice(IDirect3DDevice9 **pp) { if (!pp) return D3DERR_INVALIDCALL; *pp = m_device; m_device->AddRef(); return D3D_OK; }
HRESULT STDMETHODCALLTYPE D3D9Volume::SetPrivateData(REFGUID g, const void *d, DWORD s, DWORD f) { return m_private.Set(g, d, s, f); }
HRESULT STDMETHODCALLTYPE D3D9Volume::GetPrivateData(REFGUID g, void *d, DWORD *s) { return m_private.Get(g, d, s); }
HRESULT STDMETHODCALLTYPE D3D9Volume::FreePrivateData(REFGUID g) { return m_private.Free(g); }
HRESULT STDMETHODCALLTYPE D3D9Volume::GetContainer(REFIID riid, void **pp) { return m_container ? m_container->QueryInterface(riid, pp) : E_NOINTERFACE; }
HRESULT STDMETHODCALLTYPE D3D9Volume::GetDesc(D3DVOLUME_DESC *p) { if (!p) return D3DERR_INVALIDCALL; *p = m_desc; return D3D_OK; }
static void UploadVolumeToGPU(D3D9Volume *v)
{
    if (!v || !v->m_container || !v->m_container->m_tex || !v->m_sysmem)
        return;
    if (D3D9FormatNeedsRB10Swap(v->m_desc.Format))
    {
        UINT row_pitch = v->m_desc.Width * 4;
        UINT slice_pitch = row_pitch * v->m_desc.Height;
        size_t total = (size_t)slice_pitch * v->m_desc.Depth;
        BYTE *tmp = (BYTE *)malloc(total ? total : 4);
        if (tmp)
        {
            for (UINT z = 0; z < v->m_desc.Depth; ++z)
            {
                D3D9SwapRB10(v->m_sysmem + (size_t)z * v->m_slice_pitch, v->m_row_pitch,
                             tmp + (size_t)z * slice_pitch, row_pitch, v->m_desc.Width, v->m_desc.Height);
            }
            v->m_device->m_ctx->UpdateSubresource(v->m_container->m_tex, v->m_mip_level, NULL, tmp, row_pitch, slice_pitch);
            free(tmp);
        }
    }
    else
    {
        v->m_device->m_ctx->UpdateSubresource(v->m_container->m_tex, v->m_mip_level, NULL, v->m_sysmem, v->m_row_pitch, v->m_slice_pitch);
    }
    v->m_dirty = FALSE;
}

HRESULT STDMETHODCALLTYPE D3D9Volume::LockBox(D3DLOCKED_BOX *lb, const D3DBOX *box, DWORD)
{
    D3D9DeviceLock lock(m_device);
    if (!lb || m_locked) return D3DERR_INVALIDCALL;
    if (!m_sysmem)
    {
        size_t total = (size_t)m_slice_pitch * m_desc.Depth;
        m_sysmem = (BYTE *)calloc(1, total ? total : 4);
        if (!m_sysmem) return E_OUTOFMEMORY;
    }
    BYTE *ptr = m_sysmem;
    if (box)
        ptr += (size_t)box->Front * m_slice_pitch + (size_t)box->Top * m_row_pitch + (size_t)box->Left * D3D9FormatBytesPerPixel(m_desc.Format);
    lb->RowPitch = (INT)m_row_pitch;
    lb->SlicePitch = (INT)m_slice_pitch;
    lb->pBits = ptr;
    m_locked = TRUE;
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE D3D9Volume::UnlockBox()
{
    D3D9DeviceLock lock(m_device);
    if (!m_locked) return D3DERR_INVALIDCALL;
    m_locked = FALSE;
    m_dirty = TRUE;
    UploadVolumeToGPU(this);
    return D3D_OK;
}

D3D9VolumeTexture::D3D9VolumeTexture(D3D9Device *dev, UINT w, UINT h, UINT d, UINT levels, DWORD usage, D3DFORMAT fmt, D3DPOOL pool)
    : m_ref(1), m_device(dev), m_width(w), m_height(h), m_depth(d), m_levels(levels), m_usage(usage),
      m_format(fmt), m_pool(pool), m_lod(0), m_autogen_filter(D3DTEXF_LINEAR), m_tex(NULL), m_srv(NULL)
{
    if (m_device) m_device->AddRef();
}
D3D9VolumeTexture::~D3D9VolumeTexture()
{
    for (size_t i = 0; i < m_volumes.count; ++i) delete m_volumes[i];
    SafeRelease(m_srv);
    SafeRelease(m_tex);
    if (m_device) m_device->Release();
}
HRESULT D3D9VolumeTexture::Initialize()
{
    if (!m_width || !m_height || !m_depth) return D3DERR_INVALIDCALL;
    if (m_levels == 0) m_levels = D3D9CalcMipLevels(m_width, m_height, m_depth);
    DXGI_FORMAT dxgi_fmt = D3D9FormatToDXGI(m_format);
    if (dxgi_fmt == DXGI_FORMAT_UNKNOWN) return D3DERR_INVALIDCALL;
    if (m_pool != D3DPOOL_SYSTEMMEM && m_pool != D3DPOOL_SCRATCH)
    {
        D3D11_TEXTURE3D_DESC td = {};
        td.Width = m_width; td.Height = m_height; td.Depth = m_depth;
        td.MipLevels = m_levels; td.Format = dxgi_fmt;
        td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(m_device->m_d3d11->CreateTexture3D(&td, NULL, &m_tex)))
            return D3DERR_OUTOFVIDEOMEMORY;
    }
    for (UINT l = 0; l < m_levels; ++l)
    {
        D3DVOLUME_DESC vd = {};
        vd.Format = m_format; vd.Type = D3DRTYPE_VOLUME; vd.Usage = m_usage; vd.Pool = m_pool;
        vd.Width = (m_width >> l) ? (m_width >> l) : 1;
        vd.Height = (m_height >> l) ? (m_height >> l) : 1;
        vd.Depth = (m_depth >> l) ? (m_depth >> l) : 1;
        D3D9Volume *v = new (std::nothrow) D3D9Volume(m_device, this, vd, l);
        if (!v) return E_OUTOFMEMORY;
        m_volumes.Push(v);
    }
    return D3D_OK;
}
ID3D11ShaderResourceView *D3D9VolumeTexture::GetSRV()
{
    SyncDirtyLevels();
    if (m_srv || !m_tex) return m_srv;
    D3D11_SHADER_RESOURCE_VIEW_DESC vd = {};
    vd.Format = D3D9FormatToDXGISRV(m_format);
    vd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE3D;
    vd.Texture3D.MostDetailedMip = 0;
    vd.Texture3D.MipLevels = m_levels;
    m_device->m_d3d11->CreateShaderResourceView(m_tex, &vd, &m_srv);
    return m_srv;
}
void D3D9VolumeTexture::SyncDirtyLevels()
{
    if (!m_tex) return;
    for (size_t i = 0; i < m_volumes.count; ++i)
    {
        if (m_volumes[i]->m_dirty && m_volumes[i]->m_sysmem)
            UploadVolumeToGPU(m_volumes[i]);
    }
}
HRESULT STDMETHODCALLTYPE D3D9VolumeTexture::QueryInterface(REFIID riid, void **ppv)
{
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirect3DResource9) ||
        IsEqualGUID(riid, IID_IDirect3DBaseTexture9) || IsEqualGUID(riid, IID_IDirect3DVolumeTexture9))
    {
        *ppv = this; AddRef(); return S_OK;
    }
    *ppv = NULL; return E_NOINTERFACE;
}
ULONG STDMETHODCALLTYPE D3D9VolumeTexture::AddRef() { return InterlockedIncrement(&m_ref); }
ULONG STDMETHODCALLTYPE D3D9VolumeTexture::Release() { ULONG r = InterlockedDecrement(&m_ref); if (r == 0) delete this; return r; }
HRESULT STDMETHODCALLTYPE D3D9VolumeTexture::GetDevice(IDirect3DDevice9 **pp) { if (!pp) return D3DERR_INVALIDCALL; *pp = m_device; m_device->AddRef(); return D3D_OK; }
HRESULT STDMETHODCALLTYPE D3D9VolumeTexture::SetPrivateData(REFGUID g, const void *d, DWORD s, DWORD f) { return m_private.Set(g, d, s, f); }
HRESULT STDMETHODCALLTYPE D3D9VolumeTexture::GetPrivateData(REFGUID g, void *d, DWORD *s) { return m_private.Get(g, d, s); }
HRESULT STDMETHODCALLTYPE D3D9VolumeTexture::FreePrivateData(REFGUID g) { return m_private.Free(g); }
DWORD STDMETHODCALLTYPE D3D9VolumeTexture::SetPriority(DWORD) { return 0; }
DWORD STDMETHODCALLTYPE D3D9VolumeTexture::GetPriority() { return 0; }
void STDMETHODCALLTYPE D3D9VolumeTexture::PreLoad() { D3D9DeviceLock lock(m_device); SyncDirtyLevels(); }
D3DRESOURCETYPE STDMETHODCALLTYPE D3D9VolumeTexture::GetType() { return D3DRTYPE_VOLUMETEXTURE; }
DWORD STDMETHODCALLTYPE D3D9VolumeTexture::SetLOD(DWORD l) { DWORD o = m_lod; m_lod = l; return o; }
DWORD STDMETHODCALLTYPE D3D9VolumeTexture::GetLOD() { return m_lod; }
DWORD STDMETHODCALLTYPE D3D9VolumeTexture::GetLevelCount() { return m_levels; }
HRESULT STDMETHODCALLTYPE D3D9VolumeTexture::SetAutoGenFilterType(D3DTEXTUREFILTERTYPE t) { m_autogen_filter = t; return D3D_OK; }
D3DTEXTUREFILTERTYPE STDMETHODCALLTYPE D3D9VolumeTexture::GetAutoGenFilterType() { return m_autogen_filter; }
void STDMETHODCALLTYPE D3D9VolumeTexture::GenerateMipSubLevels() {}
HRESULT STDMETHODCALLTYPE D3D9VolumeTexture::GetLevelDesc(UINT Level, D3DVOLUME_DESC *p) { return (Level < m_volumes.count) ? m_volumes[Level]->GetDesc(p) : D3DERR_INVALIDCALL; }
HRESULT STDMETHODCALLTYPE D3D9VolumeTexture::GetVolumeLevel(UINT Level, IDirect3DVolume9 **pp)
{
    if (Level >= m_volumes.count || !pp) return D3DERR_INVALIDCALL;
    *pp = m_volumes[Level]; m_volumes[Level]->AddRef(); return D3D_OK;
}
HRESULT STDMETHODCALLTYPE D3D9VolumeTexture::LockBox(UINT Level, D3DLOCKED_BOX *lb, const D3DBOX *b, DWORD f) { return (Level < m_volumes.count) ? m_volumes[Level]->LockBox(lb, b, f) : D3DERR_INVALIDCALL; }
HRESULT STDMETHODCALLTYPE D3D9VolumeTexture::UnlockBox(UINT Level) { return (Level < m_volumes.count) ? m_volumes[Level]->UnlockBox() : D3DERR_INVALIDCALL; }
HRESULT STDMETHODCALLTYPE D3D9VolumeTexture::AddDirtyBox(const D3DBOX *) { D3D9DeviceLock lock(m_device); if (m_volumes.count) m_volumes[0]->m_dirty = TRUE; return D3D_OK; }

/* ============================================================================
 * D3D9VertexBuffer & D3D9IndexBuffer
 * ============================================================================ */

D3D9VertexBuffer::D3D9VertexBuffer(D3D9Device *dev, UINT len, DWORD usage, DWORD fvf, D3DPOOL pool)
    : m_ref(1), m_device(dev), m_buf(NULL), m_sysmem(NULL), m_locked(FALSE), m_dirty(FALSE),
      m_dynamic((usage & D3DUSAGE_DYNAMIC) != 0)
{
    memset(&m_desc, 0, sizeof(m_desc));
    m_desc.Format = D3DFMT_VERTEXDATA;
    m_desc.Type = D3DRTYPE_VERTEXBUFFER;
    m_desc.Usage = usage;
    m_desc.Pool = pool;
    m_desc.Size = len;
    m_desc.FVF = fvf;
    if (m_device) m_device->AddRef();
}

D3D9VertexBuffer::~D3D9VertexBuffer()
{
    SafeRelease(m_buf);
    free(m_sysmem);
    if (m_device) m_device->Release();
}

HRESULT D3D9VertexBuffer::Initialize()
{
    if (m_desc.Size == 0) return D3DERR_INVALIDCALL;
    m_sysmem = (BYTE *)calloc(1, m_desc.Size);
    if (!m_sysmem) return E_OUTOFMEMORY;

    D3D11_BUFFER_DESC bd = {};
    bd.ByteWidth = m_desc.Size;
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    bd.Usage = m_dynamic ? D3D11_USAGE_DYNAMIC : D3D11_USAGE_DEFAULT;
    bd.CPUAccessFlags = m_dynamic ? D3D11_CPU_ACCESS_WRITE : 0;
    if (FAILED(m_device->m_d3d11->CreateBuffer(&bd, NULL, &m_buf)))
        return D3DERR_OUTOFVIDEOMEMORY;
    return D3D_OK;
}

ID3D11Buffer *D3D9VertexBuffer::GetBuffer()
{
    if (m_dirty && m_buf && m_sysmem)
    {
        if (m_dynamic)
        {
            D3D11_MAPPED_SUBRESOURCE mapped = {};
            if (SUCCEEDED(m_device->m_ctx->Map(m_buf, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
            {
                memcpy(mapped.pData, m_sysmem, m_desc.Size);
                m_device->m_ctx->Unmap(m_buf, 0);
            }
        }
        else
        {
            m_device->m_ctx->UpdateSubresource(m_buf, 0, NULL, m_sysmem, 0, 0);
        }
        m_dirty = FALSE;
    }
    return m_buf;
}

HRESULT STDMETHODCALLTYPE D3D9VertexBuffer::QueryInterface(REFIID riid, void **ppv)
{
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirect3DResource9) || IsEqualGUID(riid, IID_IDirect3DVertexBuffer9))
    {
        *ppv = this; AddRef(); return S_OK;
    }
    *ppv = NULL; return E_NOINTERFACE;
}
ULONG STDMETHODCALLTYPE D3D9VertexBuffer::AddRef() { return InterlockedIncrement(&m_ref); }
ULONG STDMETHODCALLTYPE D3D9VertexBuffer::Release() { ULONG r = InterlockedDecrement(&m_ref); if (r == 0) delete this; return r; }
HRESULT STDMETHODCALLTYPE D3D9VertexBuffer::GetDevice(IDirect3DDevice9 **pp) { if (!pp) return D3DERR_INVALIDCALL; *pp = m_device; m_device->AddRef(); return D3D_OK; }
HRESULT STDMETHODCALLTYPE D3D9VertexBuffer::SetPrivateData(REFGUID g, const void *d, DWORD s, DWORD f) { return m_private.Set(g, d, s, f); }
HRESULT STDMETHODCALLTYPE D3D9VertexBuffer::GetPrivateData(REFGUID g, void *d, DWORD *s) { return m_private.Get(g, d, s); }
HRESULT STDMETHODCALLTYPE D3D9VertexBuffer::FreePrivateData(REFGUID g) { return m_private.Free(g); }
DWORD STDMETHODCALLTYPE D3D9VertexBuffer::SetPriority(DWORD) { return 0; }
DWORD STDMETHODCALLTYPE D3D9VertexBuffer::GetPriority() { return 0; }
void STDMETHODCALLTYPE D3D9VertexBuffer::PreLoad() { D3D9DeviceLock lock(m_device); GetBuffer(); }
D3DRESOURCETYPE STDMETHODCALLTYPE D3D9VertexBuffer::GetType() { return D3DRTYPE_VERTEXBUFFER; }
HRESULT STDMETHODCALLTYPE D3D9VertexBuffer::Lock(UINT off, UINT sz, void **ppb, DWORD flags)
{
    D3D9DeviceLock lock(m_device);
    if (!ppb || off > m_desc.Size || (sz > 0 && off + sz > m_desc.Size))
        return D3DERR_INVALIDCALL;
    *ppb = m_sysmem + off;
    m_locked = TRUE;
    if (!(flags & D3DLOCK_READONLY))
        m_dirty = TRUE;
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE D3D9VertexBuffer::Unlock()
{
    D3D9DeviceLock lock(m_device);
    m_locked = FALSE;
    GetBuffer();
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE D3D9VertexBuffer::GetDesc(D3DVERTEXBUFFER_DESC *p) { if (!p) return D3DERR_INVALIDCALL; *p = m_desc; return D3D_OK; }

D3D9IndexBuffer::D3D9IndexBuffer(D3D9Device *dev, UINT len, DWORD usage, D3DFORMAT fmt, D3DPOOL pool)
    : m_ref(1), m_device(dev), m_buf(NULL), m_sysmem(NULL), m_locked(FALSE), m_dirty(FALSE),
      m_dynamic((usage & D3DUSAGE_DYNAMIC) != 0)
{
    memset(&m_desc, 0, sizeof(m_desc));
    m_desc.Format = fmt;
    m_desc.Type = D3DRTYPE_INDEXBUFFER;
    m_desc.Usage = usage;
    m_desc.Pool = pool;
    m_desc.Size = len;
    if (m_device) m_device->AddRef();
}

D3D9IndexBuffer::~D3D9IndexBuffer()
{
    SafeRelease(m_buf);
    free(m_sysmem);
    if (m_device) m_device->Release();
}

HRESULT D3D9IndexBuffer::Initialize()
{
    if (m_desc.Size == 0 || (m_desc.Format != D3DFMT_INDEX16 && m_desc.Format != D3DFMT_INDEX32))
        return D3DERR_INVALIDCALL;
    m_sysmem = (BYTE *)calloc(1, m_desc.Size);
    if (!m_sysmem) return E_OUTOFMEMORY;

    D3D11_BUFFER_DESC bd = {};
    bd.ByteWidth = m_desc.Size;
    bd.BindFlags = D3D11_BIND_INDEX_BUFFER;
    bd.Usage = m_dynamic ? D3D11_USAGE_DYNAMIC : D3D11_USAGE_DEFAULT;
    bd.CPUAccessFlags = m_dynamic ? D3D11_CPU_ACCESS_WRITE : 0;
    if (FAILED(m_device->m_d3d11->CreateBuffer(&bd, NULL, &m_buf)))
        return D3DERR_OUTOFVIDEOMEMORY;
    return D3D_OK;
}

ID3D11Buffer *D3D9IndexBuffer::GetBuffer()
{
    if (m_dirty && m_buf && m_sysmem)
    {
        if (m_dynamic)
        {
            D3D11_MAPPED_SUBRESOURCE mapped = {};
            if (SUCCEEDED(m_device->m_ctx->Map(m_buf, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
            {
                memcpy(mapped.pData, m_sysmem, m_desc.Size);
                m_device->m_ctx->Unmap(m_buf, 0);
            }
        }
        else
        {
            m_device->m_ctx->UpdateSubresource(m_buf, 0, NULL, m_sysmem, 0, 0);
        }
        m_dirty = FALSE;
    }
    return m_buf;
}

HRESULT STDMETHODCALLTYPE D3D9IndexBuffer::QueryInterface(REFIID riid, void **ppv)
{
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirect3DResource9) || IsEqualGUID(riid, IID_IDirect3DIndexBuffer9))
    {
        *ppv = this; AddRef(); return S_OK;
    }
    *ppv = NULL; return E_NOINTERFACE;
}
ULONG STDMETHODCALLTYPE D3D9IndexBuffer::AddRef() { return InterlockedIncrement(&m_ref); }
ULONG STDMETHODCALLTYPE D3D9IndexBuffer::Release() { ULONG r = InterlockedDecrement(&m_ref); if (r == 0) delete this; return r; }
HRESULT STDMETHODCALLTYPE D3D9IndexBuffer::GetDevice(IDirect3DDevice9 **pp) { if (!pp) return D3DERR_INVALIDCALL; *pp = m_device; m_device->AddRef(); return D3D_OK; }
HRESULT STDMETHODCALLTYPE D3D9IndexBuffer::SetPrivateData(REFGUID g, const void *d, DWORD s, DWORD f) { return m_private.Set(g, d, s, f); }
HRESULT STDMETHODCALLTYPE D3D9IndexBuffer::GetPrivateData(REFGUID g, void *d, DWORD *s) { return m_private.Get(g, d, s); }
HRESULT STDMETHODCALLTYPE D3D9IndexBuffer::FreePrivateData(REFGUID g) { return m_private.Free(g); }
DWORD STDMETHODCALLTYPE D3D9IndexBuffer::SetPriority(DWORD) { return 0; }
DWORD STDMETHODCALLTYPE D3D9IndexBuffer::GetPriority() { return 0; }
void STDMETHODCALLTYPE D3D9IndexBuffer::PreLoad() { D3D9DeviceLock lock(m_device); GetBuffer(); }
D3DRESOURCETYPE STDMETHODCALLTYPE D3D9IndexBuffer::GetType() { return D3DRTYPE_INDEXBUFFER; }
HRESULT STDMETHODCALLTYPE D3D9IndexBuffer::Lock(UINT off, UINT sz, void **ppb, DWORD flags)
{
    D3D9DeviceLock lock(m_device);
    if (!ppb || off > m_desc.Size || (sz > 0 && off + sz > m_desc.Size))
        return D3DERR_INVALIDCALL;
    *ppb = m_sysmem + off;
    m_locked = TRUE;
    if (!(flags & D3DLOCK_READONLY))
        m_dirty = TRUE;
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE D3D9IndexBuffer::Unlock()
{
    D3D9DeviceLock lock(m_device);
    m_locked = FALSE;
    GetBuffer();
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE D3D9IndexBuffer::GetDesc(D3DINDEXBUFFER_DESC *p) { if (!p) return D3DERR_INVALIDCALL; *p = m_desc; return D3D_OK; }

/* ============================================================================
 * D3D9VertexDeclaration
 * ============================================================================ */

D3D9VertexDeclaration::D3D9VertexDeclaration(D3D9Device *dev, const D3DVERTEXELEMENT9 *elems)
    : m_ref(1), m_device(dev)
{
    if (m_device) m_device->AddRef();
    if (elems)
    {
        for (UINT i = 0; i < 64; ++i)
        {
            m_elements.Push(elems[i]);
            if (elems[i].Stream == 0xFF && elems[i].Type == D3DDECLTYPE_UNUSED)
                break;
        }
    }
}

D3D9VertexDeclaration::~D3D9VertexDeclaration()
{
    if (m_device) m_device->Release();
}

HRESULT STDMETHODCALLTYPE D3D9VertexDeclaration::QueryInterface(REFIID riid, void **ppv)
{
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirect3DVertexDeclaration9))
    {
        *ppv = this; AddRef(); return S_OK;
    }
    *ppv = NULL; return E_NOINTERFACE;
}
ULONG STDMETHODCALLTYPE D3D9VertexDeclaration::AddRef() { return InterlockedIncrement(&m_ref); }
ULONG STDMETHODCALLTYPE D3D9VertexDeclaration::Release() { ULONG r = InterlockedDecrement(&m_ref); if (r == 0) delete this; return r; }
HRESULT STDMETHODCALLTYPE D3D9VertexDeclaration::GetDevice(IDirect3DDevice9 **pp) { if (!pp) return D3DERR_INVALIDCALL; *pp = m_device; m_device->AddRef(); return D3D_OK; }
HRESULT STDMETHODCALLTYPE D3D9VertexDeclaration::GetDeclaration(D3DVERTEXELEMENT9 *pElement, UINT *pNumElements)
{
    if (!pNumElements) return D3DERR_INVALIDCALL;
    *pNumElements = (UINT)m_elements.count;
    if (pElement && m_elements.count > 0)
        memcpy(pElement, m_elements.data, m_elements.count * sizeof(D3DVERTEXELEMENT9));
    return D3D_OK;
}

/* ============================================================================
 * D3D9SwapChain
 * ============================================================================ */

D3D9SwapChain::D3D9SwapChain(D3D9Device *dev, const D3DPRESENT_PARAMETERS &pp)
    : m_ref(1), m_device(dev), m_swapchain(NULL), m_pp(pp), m_backbuffer(NULL), m_present_count(0)
{
}

D3D9SwapChain::~D3D9SwapChain()
{
    delete m_backbuffer;
    SafeRelease(m_swapchain);
}

HRESULT D3D9SwapChain::Initialize(IDXGIFactory1 *factory)
{
    HWND hwnd = m_pp.hDeviceWindow ? m_pp.hDeviceWindow : m_device->m_focus_hwnd;
    if (!hwnd)
        return D3DERR_INVALIDCALL;
    m_pp.hDeviceWindow = hwnd;

    if (m_pp.BackBufferWidth == 0 || m_pp.BackBufferHeight == 0)
    {
        RECT rc = {};
        if (GetClientRect(hwnd, &rc) && rc.right > rc.left && rc.bottom > rc.top)
        {
            m_pp.BackBufferWidth = (UINT)(rc.right - rc.left);
            m_pp.BackBufferHeight = (UINT)(rc.bottom - rc.top);
        }
        else
        {
            m_pp.BackBufferWidth = 640;
            m_pp.BackBufferHeight = 480;
        }
    }
    if (m_pp.BackBufferFormat == D3DFMT_UNKNOWN)
        m_pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    if (m_pp.BackBufferCount == 0)
        m_pp.BackBufferCount = 1;

    DXGI_FORMAT dxgi_fmt = D3D9FormatToDXGI(m_pp.BackBufferFormat);
    if (dxgi_fmt == DXGI_FORMAT_UNKNOWN || dxgi_fmt == DXGI_FORMAT_B8G8R8X8_UNORM)
        dxgi_fmt = DXGI_FORMAT_B8G8R8A8_UNORM;

    DXGI_SWAP_CHAIN_DESC sd = {};
    sd.BufferCount = m_pp.BackBufferCount + 1;
    if (sd.BufferCount < 2) sd.BufferCount = 2;
    sd.BufferDesc.Width = m_pp.BackBufferWidth;
    sd.BufferDesc.Height = m_pp.BackBufferHeight;
    sd.BufferDesc.Format = dxgi_fmt;
    sd.BufferDesc.RefreshRate.Numerator = m_pp.FullScreen_RefreshRateInHz ? m_pp.FullScreen_RefreshRateInHz : 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT | DXGI_USAGE_SHADER_INPUT;
    sd.OutputWindow = hwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    HRESULT hr = factory->CreateSwapChain(m_device->m_d3d11, &sd, &m_swapchain);
    if (FAILED(hr) || !m_swapchain)
    {
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        hr = factory->CreateSwapChain(m_device->m_d3d11, &sd, &m_swapchain);
        if (FAILED(hr) || !m_swapchain)
            return D3DERR_NOTAVAILABLE;
    }

    ID3D11Texture2D *bb_tex = NULL;
    hr = m_swapchain->GetBuffer(0, IID_ID3D11Texture2D, (void **)&bb_tex);
    if (FAILED(hr) || !bb_tex)
        return D3DERR_NOTAVAILABLE;

    D3DSURFACE_DESC sdesc = {};
    sdesc.Format = m_pp.BackBufferFormat;
    sdesc.Type = D3DRTYPE_SURFACE;
    sdesc.Usage = D3DUSAGE_RENDERTARGET;
    sdesc.Pool = D3DPOOL_DEFAULT;
    sdesc.MultiSampleType = m_pp.MultiSampleType;
    sdesc.MultiSampleQuality = m_pp.MultiSampleQuality;
    sdesc.Width = m_pp.BackBufferWidth;
    sdesc.Height = m_pp.BackBufferHeight;

    m_backbuffer = new (std::nothrow) D3D9Surface(m_device, (IDirect3DSwapChain9 *)this, sdesc, bb_tex, 0, 0, TRUE);
    bb_tex->Release();
    return m_backbuffer ? D3D_OK : E_OUTOFMEMORY;
}

HRESULT D3D9SwapChain::Resize(const D3DPRESENT_PARAMETERS &pp)
{
    m_pp = pp;
    HWND hwnd = m_pp.hDeviceWindow ? m_pp.hDeviceWindow : m_device->m_focus_hwnd;
    if (m_pp.BackBufferWidth == 0 || m_pp.BackBufferHeight == 0)
    {
        RECT rc = {};
        if (hwnd && GetClientRect(hwnd, &rc) && rc.right > rc.left && rc.bottom > rc.top)
        {
            m_pp.BackBufferWidth = (UINT)(rc.right - rc.left);
            m_pp.BackBufferHeight = (UINT)(rc.bottom - rc.top);
        }
        else
        {
            m_pp.BackBufferWidth = 640;
            m_pp.BackBufferHeight = 480;
        }
    }
    if (m_pp.BackBufferFormat == D3DFMT_UNKNOWN)
        m_pp.BackBufferFormat = D3DFMT_X8R8G8B8;

    delete m_backbuffer;
    m_backbuffer = NULL;

    DXGI_FORMAT dxgi_fmt = D3D9FormatToDXGI(m_pp.BackBufferFormat);
    if (dxgi_fmt == DXGI_FORMAT_UNKNOWN || dxgi_fmt == DXGI_FORMAT_B8G8R8X8_UNORM)
        dxgi_fmt = DXGI_FORMAT_B8G8R8A8_UNORM;

    HRESULT hr = m_swapchain->ResizeBuffers(0, m_pp.BackBufferWidth, m_pp.BackBufferHeight, dxgi_fmt, 0);
    if (FAILED(hr))
        return D3DERR_INVALIDCALL;

    ID3D11Texture2D *bb_tex = NULL;
    hr = m_swapchain->GetBuffer(0, IID_ID3D11Texture2D, (void **)&bb_tex);
    if (FAILED(hr) || !bb_tex)
        return D3DERR_INVALIDCALL;

    D3DSURFACE_DESC sdesc = {};
    sdesc.Format = m_pp.BackBufferFormat;
    sdesc.Type = D3DRTYPE_SURFACE;
    sdesc.Usage = D3DUSAGE_RENDERTARGET;
    sdesc.Pool = D3DPOOL_DEFAULT;
    sdesc.Width = m_pp.BackBufferWidth;
    sdesc.Height = m_pp.BackBufferHeight;
    m_backbuffer = new (std::nothrow) D3D9Surface(m_device, (IDirect3DSwapChain9 *)this, sdesc, bb_tex, 0, 0, TRUE);
    bb_tex->Release();
    return m_backbuffer ? D3D_OK : E_OUTOFMEMORY;
}

HRESULT STDMETHODCALLTYPE D3D9SwapChain::QueryInterface(REFIID riid, void **ppv)
{
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirect3DSwapChain9) ||
        (m_device->m_is_ex && IsEqualGUID(riid, IID_IDirect3DSwapChain9Ex)))
    {
        *ppv = this; AddRef(); return S_OK;
    }
    *ppv = NULL; return E_NOINTERFACE;
}

ULONG STDMETHODCALLTYPE D3D9SwapChain::AddRef()
{
    if (m_device && m_device->m_implicit_swapchain == this)
        return m_device->AddRef();
    return InterlockedIncrement(&m_ref);
}

ULONG STDMETHODCALLTYPE D3D9SwapChain::Release()
{
    if (m_device && m_device->m_implicit_swapchain == this)
        return m_device->Release();
    ULONG r = InterlockedDecrement(&m_ref);
    if (r == 0)
    {
        D3D9Device *dev = m_device;
        delete this;
        if (dev) dev->Release();
    }
    return r;
}

HRESULT STDMETHODCALLTYPE D3D9SwapChain::Present(const RECT *, const RECT *, HWND, const RGNDATA *, DWORD dwFlags)
{
    D3D9DeviceLock lock(m_device);
    if (!m_swapchain) return D3DERR_INVALIDCALL;
    UINT sync = (m_pp.PresentationInterval == D3DPRESENT_INTERVAL_IMMEDIATE || (dwFlags & D3DPRESENT_DONOTWAIT)) ? 0u : 1u;
    HRESULT hr = m_swapchain->Present(sync, 0);
    if (SUCCEEDED(hr))
        m_present_count++;
    return SUCCEEDED(hr) ? D3D_OK : D3DERR_DEVICELOST;
}

HRESULT STDMETHODCALLTYPE D3D9SwapChain::GetFrontBufferData(IDirect3DSurface9 *pDestSurface)
{
    D3D9DeviceLock lock(m_device);
    if (!pDestSurface || !m_backbuffer) return D3DERR_INVALIDCALL;
    return m_device->GetRenderTargetData(m_backbuffer, pDestSurface);
}

HRESULT STDMETHODCALLTYPE D3D9SwapChain::GetBackBuffer(UINT iBackBuffer, D3DBACKBUFFER_TYPE Type, IDirect3DSurface9 **ppBackBuffer)
{
    D3D9DeviceLock lock(m_device);
    if (!ppBackBuffer || Type != D3DBACKBUFFER_TYPE_MONO || iBackBuffer >= m_pp.BackBufferCount || !m_backbuffer)
        return D3DERR_INVALIDCALL;
    *ppBackBuffer = m_backbuffer;
    m_backbuffer->AddRef();
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9SwapChain::GetRasterStatus(D3DRASTER_STATUS *pRasterStatus)
{
    if (!pRasterStatus) return D3DERR_INVALIDCALL;
    pRasterStatus->InVBlank = TRUE;
    pRasterStatus->ScanLine = 0;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9SwapChain::GetDisplayMode(D3DDISPLAYMODE *pMode)
{
    return m_device->m_d3d9->GetAdapterDisplayMode(m_device->m_adapter_idx, pMode);
}

HRESULT STDMETHODCALLTYPE D3D9SwapChain::GetDevice(IDirect3DDevice9 **ppDevice)
{
    if (!ppDevice) return D3DERR_INVALIDCALL;
    *ppDevice = m_device;
    m_device->AddRef();
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9SwapChain::GetPresentParameters(D3DPRESENT_PARAMETERS *p)
{
    if (!p) return D3DERR_INVALIDCALL;
    *p = m_pp;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9SwapChain::GetLastPresentCount(UINT *p)
{
    if (!p) return D3DERR_INVALIDCALL;
    *p = m_present_count;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9SwapChain::GetPresentStats(D3DPRESENTSTATS *p)
{
    if (!p) return D3DERR_INVALIDCALL;
    memset(p, 0, sizeof(*p));
    p->PresentCount = m_present_count;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9SwapChain::GetDisplayModeEx(D3DDISPLAYMODEEX *pMode, D3DDISPLAYROTATION *pRotation)
{
    return m_device->m_d3d9->GetAdapterDisplayModeEx(m_device->m_adapter_idx, pMode, pRotation);
}

/* ============================================================================
 * D3D9Query
 * ============================================================================ */

D3D9Query::D3D9Query(D3D9Device *dev, D3DQUERYTYPE type)
    : m_ref(1), m_device(dev), m_type(type), m_query(NULL)
{
    if (m_device) m_device->AddRef();
}

D3D9Query::~D3D9Query()
{
    SafeRelease(m_query);
    if (m_device) m_device->Release();
}

HRESULT D3D9Query::Initialize()
{
    D3D11_QUERY_DESC qd = {};
    switch (m_type)
    {
        case D3DQUERYTYPE_EVENT:             qd.Query = D3D11_QUERY_EVENT; break;
        case D3DQUERYTYPE_OCCLUSION:         qd.Query = D3D11_QUERY_OCCLUSION; break;
        case D3DQUERYTYPE_TIMESTAMP:         qd.Query = D3D11_QUERY_TIMESTAMP; break;
        case D3DQUERYTYPE_TIMESTAMPDISJOINT: qd.Query = D3D11_QUERY_TIMESTAMP_DISJOINT; break;
        case D3DQUERYTYPE_TIMESTAMPFREQ:     qd.Query = D3D11_QUERY_TIMESTAMP_DISJOINT; break;
        case D3DQUERYTYPE_VCACHE:            return D3D_OK;
        default:                             return D3DERR_NOTAVAILABLE;
    }
    return SUCCEEDED(m_device->m_d3d11->CreateQuery(&qd, &m_query)) ? D3D_OK : D3DERR_NOTAVAILABLE;
}

HRESULT STDMETHODCALLTYPE D3D9Query::QueryInterface(REFIID riid, void **ppv)
{
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirect3DQuery9))
    {
        *ppv = this; AddRef(); return S_OK;
    }
    *ppv = NULL; return E_NOINTERFACE;
}
ULONG STDMETHODCALLTYPE D3D9Query::AddRef() { return InterlockedIncrement(&m_ref); }
ULONG STDMETHODCALLTYPE D3D9Query::Release() { ULONG r = InterlockedDecrement(&m_ref); if (r == 0) delete this; return r; }
HRESULT STDMETHODCALLTYPE D3D9Query::GetDevice(IDirect3DDevice9 **pp) { if (!pp) return D3DERR_INVALIDCALL; *pp = m_device; m_device->AddRef(); return D3D_OK; }
D3DQUERYTYPE STDMETHODCALLTYPE D3D9Query::GetType() { return m_type; }
DWORD STDMETHODCALLTYPE D3D9Query::GetDataSize()
{
    switch (m_type)
    {
        case D3DQUERYTYPE_EVENT:
        case D3DQUERYTYPE_TIMESTAMPDISJOINT: return sizeof(BOOL);
        case D3DQUERYTYPE_OCCLUSION:         return sizeof(DWORD);
        case D3DQUERYTYPE_TIMESTAMP:
        case D3DQUERYTYPE_TIMESTAMPFREQ:     return sizeof(UINT64);
        case D3DQUERYTYPE_VCACHE:            return sizeof(D3DDEVINFO_VCACHE);
        default:                             return 0;
    }
}
HRESULT STDMETHODCALLTYPE D3D9Query::Issue(DWORD dwIssueFlags)
{
    D3D9DeviceLock lock(m_device);
    if (!m_query) return D3D_OK;
    if (dwIssueFlags & D3DISSUE_BEGIN)
        m_device->m_ctx->Begin(m_query);
    if (dwIssueFlags & D3DISSUE_END)
        m_device->m_ctx->End(m_query);
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE D3D9Query::GetData(void *pData, DWORD dwSize, DWORD dwFlags)
{
    D3D9DeviceLock lock(m_device);
    if (m_type == D3DQUERYTYPE_VCACHE)
    {
        if (pData && dwSize >= sizeof(D3DDEVINFO_VCACHE))
            memset(pData, 0, sizeof(D3DDEVINFO_VCACHE));
        return S_OK;
    }
    if (!m_query) return S_OK;
    UINT d11_flags = (dwFlags & D3DGETDATA_FLUSH) ? 0u : D3D11_ASYNC_GETDATA_DONOTFLUSH;
    if (m_type == D3DQUERYTYPE_EVENT)
    {
        BOOL done = FALSE;
        HRESULT hr = m_device->m_ctx->GetData(m_query, &done, sizeof(done), d11_flags);
        if (hr == S_OK)
        {
            if (pData && dwSize >= sizeof(BOOL)) *(BOOL *)pData = TRUE;
            return S_OK;
        }
        return S_FALSE;
    }
    if (m_type == D3DQUERYTYPE_OCCLUSION)
    {
        UINT64 val = 0;
        HRESULT hr = m_device->m_ctx->GetData(m_query, &val, sizeof(val), d11_flags);
        if (hr == S_OK)
        {
            if (pData && dwSize >= sizeof(DWORD)) *(DWORD *)pData = (DWORD)val;
            return S_OK;
        }
        return S_FALSE;
    }
    if (m_type == D3DQUERYTYPE_TIMESTAMP)
    {
        UINT64 val = 0;
        HRESULT hr = m_device->m_ctx->GetData(m_query, &val, sizeof(val), d11_flags);
        if (hr == S_OK)
        {
            if (pData && dwSize >= sizeof(UINT64)) *(UINT64 *)pData = val;
            return S_OK;
        }
        return S_FALSE;
    }
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj = {};
    HRESULT hr = m_device->m_ctx->GetData(m_query, &dj, sizeof(dj), d11_flags);
    if (hr == S_OK)
    {
        if (m_type == D3DQUERYTYPE_TIMESTAMPDISJOINT && pData && dwSize >= sizeof(BOOL))
            *(BOOL *)pData = dj.Disjoint;
        else if (m_type == D3DQUERYTYPE_TIMESTAMPFREQ && pData && dwSize >= sizeof(UINT64))
            *(UINT64 *)pData = dj.Frequency;
        return S_OK;
    }
    return S_FALSE;
}

/* ============================================================================
 * D3D9StateBlock
 * ============================================================================ */

static void CopyDeviceState(D3D9DeviceState &dst, const D3D9DeviceState &src)
{
    dst.ReleaseRefs();
    memcpy(&dst, &src, sizeof(dst));
    for (UINT i = 0; i < D3D9_MAX_TEXTURES; ++i)
        if (dst.textures[i]) dst.textures[i]->AddRef();
    for (UINT i = 0; i < D3D9_MAX_STREAMS; ++i)
        if (dst.streams[i].vb) dst.streams[i].vb->AddRef();
    if (dst.ib) dst.ib->AddRef();
    if (dst.vdecl) dst.vdecl->AddRef();
    if (dst.vs) dst.vs->AddRef();
    if (dst.ps) dst.ps->AddRef();
}

D3D9StateBlock::D3D9StateBlock(D3D9Device *dev, D3DSTATEBLOCKTYPE type, bool recording)
    : m_ref(1), m_device(dev), m_type(type), m_all(!recording && type == D3DSBT_ALL)
{
    memset(&m_state, 0, sizeof(m_state));
    memset(m_rs_mask, 0, sizeof(m_rs_mask));
    memset(m_tss_mask, 0, sizeof(m_tss_mask));
    memset(m_samp_mask, 0, sizeof(m_samp_mask));
    memset(m_tex_mask, 0, sizeof(m_tex_mask));
    memset(m_stream_mask, 0, sizeof(m_stream_mask));
    m_has_ib = m_has_vdecl = m_has_fvf = m_has_vs = m_has_ps = false;
    m_has_vs_const_f = m_has_ps_const_f = m_has_vs_const_i = m_has_ps_const_i = m_has_vs_const_b = m_has_ps_const_b = false;
    m_has_viewport = m_has_scissor = m_has_transforms = m_has_material = m_has_lights = m_has_clip_planes = false;

    if (m_device) m_device->AddRef();
    if (!recording)
    {
        if (type == D3DSBT_ALL)
        {
            m_all = true;
            Capture();
        }
        else if (type == D3DSBT_PIXELSTATE)
        {
            memset(m_rs_mask, 1, sizeof(m_rs_mask));
            memset(m_tss_mask, 1, sizeof(m_tss_mask));
            memset(m_samp_mask, 1, sizeof(m_samp_mask));
            m_has_ps = m_has_ps_const_f = m_has_ps_const_i = m_has_ps_const_b = true;
            Capture();
        }
        else if (type == D3DSBT_VERTEXSTATE)
        {
            m_has_vs = m_has_vs_const_f = m_has_vs_const_i = m_has_vs_const_b = true;
            m_has_vdecl = m_has_fvf = m_has_lights = m_has_material = m_has_clip_planes = true;
            Capture();
        }
    }
}

D3D9StateBlock::~D3D9StateBlock()
{
    m_state.ReleaseRefs();
    if (m_device) m_device->Release();
}

HRESULT STDMETHODCALLTYPE D3D9StateBlock::QueryInterface(REFIID riid, void **ppv)
{
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirect3DStateBlock9))
    {
        *ppv = this; AddRef(); return S_OK;
    }
    *ppv = NULL; return E_NOINTERFACE;
}
ULONG STDMETHODCALLTYPE D3D9StateBlock::AddRef() { return InterlockedIncrement(&m_ref); }
ULONG STDMETHODCALLTYPE D3D9StateBlock::Release() { ULONG r = InterlockedDecrement(&m_ref); if (r == 0) delete this; return r; }
HRESULT STDMETHODCALLTYPE D3D9StateBlock::GetDevice(IDirect3DDevice9 **pp) { if (!pp) return D3DERR_INVALIDCALL; *pp = m_device; m_device->AddRef(); return D3D_OK; }

HRESULT STDMETHODCALLTYPE D3D9StateBlock::Capture()
{
    D3D9DeviceLock lock(m_device);
    const D3D9DeviceState &src = m_device->m_state;
    if (m_all)
    {
        CopyDeviceState(m_state, src);
        return D3D_OK;
    }
    for (UINT i = 0; i < D3D9_MAX_RS; ++i)
        if (m_rs_mask[i]) m_state.rs[i] = src.rs[i];
    for (UINT s = 0; s < D3D9_MAX_TSS; ++s)
        for (UINT t = 0; t < D3D9_MAX_TSS_STATES; ++t)
            if (m_tss_mask[s][t]) m_state.tss[s][t] = src.tss[s][t];
    for (UINT s = 0; s < D3D9_MAX_TEXTURES; ++s)
        for (UINT t = 0; t < D3D9_MAX_SAMP_STATES; ++t)
            if (m_samp_mask[s][t]) m_state.samp[s][t] = src.samp[s][t];
    for (UINT s = 0; s < D3D9_MAX_TEXTURES; ++s)
        if (m_tex_mask[s])
        {
            SafeRelease(m_state.textures[s]);
            m_state.textures[s] = src.textures[s];
            if (m_state.textures[s]) m_state.textures[s]->AddRef();
        }
    for (UINT s = 0; s < D3D9_MAX_STREAMS; ++s)
        if (m_stream_mask[s])
        {
            SafeRelease(m_state.streams[s].vb);
            m_state.streams[s] = src.streams[s];
            if (m_state.streams[s].vb) m_state.streams[s].vb->AddRef();
        }
    if (m_has_ib) { SafeRelease(m_state.ib); m_state.ib = src.ib; if (m_state.ib) m_state.ib->AddRef(); }
    if (m_has_vdecl) { SafeRelease(m_state.vdecl); m_state.vdecl = src.vdecl; if (m_state.vdecl) m_state.vdecl->AddRef(); }
    if (m_has_fvf) m_state.fvf = src.fvf;
    if (m_has_vs) { SafeRelease(m_state.vs); m_state.vs = src.vs; if (m_state.vs) m_state.vs->AddRef(); }
    if (m_has_ps) { SafeRelease(m_state.ps); m_state.ps = src.ps; if (m_state.ps) m_state.ps->AddRef(); }
    if (m_has_vs_const_f) memcpy(m_state.vs_const_f, src.vs_const_f, sizeof(m_state.vs_const_f));
    if (m_has_ps_const_f) memcpy(m_state.ps_const_f, src.ps_const_f, sizeof(m_state.ps_const_f));
    if (m_has_vs_const_i) memcpy(m_state.vs_const_i, src.vs_const_i, sizeof(m_state.vs_const_i));
    if (m_has_ps_const_i) memcpy(m_state.ps_const_i, src.ps_const_i, sizeof(m_state.ps_const_i));
    if (m_has_vs_const_b) memcpy(m_state.vs_const_b, src.vs_const_b, sizeof(m_state.vs_const_b));
    if (m_has_ps_const_b) memcpy(m_state.ps_const_b, src.ps_const_b, sizeof(m_state.ps_const_b));
    if (m_has_viewport) m_state.viewport = src.viewport;
    if (m_has_scissor) { m_state.scissor = src.scissor; m_state.has_scissor = src.has_scissor; }
    if (m_has_transforms)
    {
        memcpy(m_state.world, src.world, sizeof(m_state.world));
        m_state.view = src.view;
        m_state.proj = src.proj;
        memcpy(m_state.tex_mat, src.tex_mat, sizeof(m_state.tex_mat));
    }
    if (m_has_material) m_state.material = src.material;
    if (m_has_lights) memcpy(m_state.lights, src.lights, sizeof(m_state.lights));
    if (m_has_clip_planes) memcpy(m_state.clip_planes, src.clip_planes, sizeof(m_state.clip_planes));
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9StateBlock::Apply()
{
    D3D9DeviceLock lock(m_device);
    D3D9DeviceState &dst = m_device->m_state;
    if (m_all)
    {
        CopyDeviceState(dst, m_state);
        return D3D_OK;
    }
    for (UINT i = 0; i < D3D9_MAX_RS; ++i)
        if (m_rs_mask[i]) dst.rs[i] = m_state.rs[i];
    for (UINT s = 0; s < D3D9_MAX_TSS; ++s)
        for (UINT t = 0; t < D3D9_MAX_TSS_STATES; ++t)
            if (m_tss_mask[s][t]) dst.tss[s][t] = m_state.tss[s][t];
    for (UINT s = 0; s < D3D9_MAX_TEXTURES; ++s)
        for (UINT t = 0; t < D3D9_MAX_SAMP_STATES; ++t)
            if (m_samp_mask[s][t]) dst.samp[s][t] = m_state.samp[s][t];
    for (UINT s = 0; s < D3D9_MAX_TEXTURES; ++s)
        if (m_tex_mask[s])
        {
            SafeRelease(dst.textures[s]);
            dst.textures[s] = m_state.textures[s];
            if (dst.textures[s]) dst.textures[s]->AddRef();
        }
    for (UINT s = 0; s < D3D9_MAX_STREAMS; ++s)
        if (m_stream_mask[s])
        {
            SafeRelease(dst.streams[s].vb);
            dst.streams[s] = m_state.streams[s];
            if (dst.streams[s].vb) dst.streams[s].vb->AddRef();
        }
    if (m_has_ib) { SafeRelease(dst.ib); dst.ib = m_state.ib; if (dst.ib) dst.ib->AddRef(); }
    if (m_has_vdecl) { SafeRelease(dst.vdecl); dst.vdecl = m_state.vdecl; if (dst.vdecl) dst.vdecl->AddRef(); }
    if (m_has_fvf) dst.fvf = m_state.fvf;
    if (m_has_vs) { SafeRelease(dst.vs); dst.vs = m_state.vs; if (dst.vs) dst.vs->AddRef(); }
    if (m_has_ps) { SafeRelease(dst.ps); dst.ps = m_state.ps; if (dst.ps) dst.ps->AddRef(); }
    if (m_has_vs_const_f) memcpy(dst.vs_const_f, m_state.vs_const_f, sizeof(dst.vs_const_f));
    if (m_has_ps_const_f) memcpy(dst.ps_const_f, m_state.ps_const_f, sizeof(dst.ps_const_f));
    if (m_has_vs_const_i) memcpy(dst.vs_const_i, m_state.vs_const_i, sizeof(dst.vs_const_i));
    if (m_has_ps_const_i) memcpy(dst.ps_const_i, m_state.ps_const_i, sizeof(dst.ps_const_i));
    if (m_has_vs_const_b) memcpy(dst.vs_const_b, m_state.vs_const_b, sizeof(dst.vs_const_b));
    if (m_has_ps_const_b) memcpy(dst.ps_const_b, m_state.ps_const_b, sizeof(dst.ps_const_b));
    if (m_has_viewport) dst.viewport = m_state.viewport;
    if (m_has_scissor) { dst.scissor = m_state.scissor; dst.has_scissor = m_state.has_scissor; }
    if (m_has_transforms)
    {
        memcpy(dst.world, m_state.world, sizeof(dst.world));
        dst.view = m_state.view;
        dst.proj = m_state.proj;
        memcpy(dst.tex_mat, m_state.tex_mat, sizeof(dst.tex_mat));
    }
    if (m_has_material) dst.material = m_state.material;
    if (m_has_lights) memcpy(dst.lights, m_state.lights, sizeof(dst.lights));
    if (m_has_clip_planes) memcpy(dst.clip_planes, m_state.clip_planes, sizeof(dst.clip_planes));
    return D3D_OK;
}
