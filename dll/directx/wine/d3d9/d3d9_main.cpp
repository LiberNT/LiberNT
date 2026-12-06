/*
 * PROJECT:     LiberNT Direct3D 9
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     DLL entry points, D3DPERF markers, and format conversion helpers
 * COPYRIGHT:   Copyright 2026 Earzu Chan <contact@earzuchan.me>
 */

#include <initguid.h>
#include "d3d9_private.h"

static LONG g_perf_level = 0;

void PrivateDataStore::Clear()
{
    for (size_t i = 0; i < entries.count; ++i)
    {
        if ((entries[i].flags & D3DSPD_IUNKNOWN) && entries[i].data)
            ((IUnknown *)entries[i].data)->Release();
        else
            free(entries[i].data);
    }
    entries.Clear();
}

HRESULT PrivateDataStore::Set(REFGUID guid, const void *data, DWORD size, DWORD flags)
{
    if (!data)
        return D3DERR_INVALIDCALL;
    Free(guid);
    PrivateDataEntry e = {};
    e.guid = guid;
    e.size = size;
    e.flags = flags;
    if (flags & D3DSPD_IUNKNOWN)
    {
        if (size != sizeof(IUnknown *))
            return D3DERR_INVALIDCALL;
        e.data = (void *)data;
        ((IUnknown *)data)->AddRef();
    }
    else
    {
        e.data = malloc(size ? size : 1);
        if (!e.data)
            return E_OUTOFMEMORY;
        if (size)
            memcpy(e.data, data, size);
    }
    if (!entries.Push(e))
    {
        if (flags & D3DSPD_IUNKNOWN)
            ((IUnknown *)data)->Release();
        else
            free(e.data);
        return E_OUTOFMEMORY;
    }
    return D3D_OK;
}

HRESULT PrivateDataStore::Get(REFGUID guid, void *data, DWORD *size) const
{
    if (!size)
        return D3DERR_INVALIDCALL;
    for (size_t i = 0; i < entries.count; ++i)
    {
        if (IsEqualGUID(entries[i].guid, guid))
        {
            if (!data || *size < entries[i].size)
            {
                *size = entries[i].size;
                return data ? D3DERR_MOREDATA : D3D_OK;
            }
            if (entries[i].flags & D3DSPD_IUNKNOWN)
            {
                *(IUnknown **)data = (IUnknown *)entries[i].data;
                if (entries[i].data)
                    ((IUnknown *)entries[i].data)->AddRef();
            }
            else if (entries[i].size)
            {
                memcpy(data, entries[i].data, entries[i].size);
            }
            *size = entries[i].size;
            return D3D_OK;
        }
    }
    return D3DERR_NOTFOUND;
}

HRESULT PrivateDataStore::Free(REFGUID guid)
{
    for (size_t i = 0; i < entries.count; ++i)
    {
        if (IsEqualGUID(entries[i].guid, guid))
        {
            if ((entries[i].flags & D3DSPD_IUNKNOWN) && entries[i].data)
                ((IUnknown *)entries[i].data)->Release();
            else
                free(entries[i].data);
            entries[i] = entries[entries.count - 1];
            entries.count--;
            return D3D_OK;
        }
    }
    return D3DERR_NOTFOUND;
}

DXGI_FORMAT D3D9FormatToDXGI(D3DFORMAT fmt, bool for_ds_typeless)
{
    switch ((DWORD)fmt)
    {
        case D3DFMT_A8R8G8B8:       return DXGI_FORMAT_B8G8R8A8_UNORM;
        case D3DFMT_X8R8G8B8:       return DXGI_FORMAT_B8G8R8X8_UNORM;
        case D3DFMT_A8B8G8R8:       return DXGI_FORMAT_R8G8B8A8_UNORM;
        case D3DFMT_X8B8G8R8:       return DXGI_FORMAT_R8G8B8A8_UNORM;
        case D3DFMT_R5G6B5:         return DXGI_FORMAT_B5G6R5_UNORM;
        case D3DFMT_A1R5G5B5:       return DXGI_FORMAT_B5G5R5A1_UNORM;
        case D3DFMT_X1R5G5B5:       return DXGI_FORMAT_B5G5R5A1_UNORM;
        case D3DFMT_A4R4G4B4:       return DXGI_FORMAT_B8G8R8A8_UNORM;
        case D3DFMT_R8G8B8:         return DXGI_FORMAT_B8G8R8A8_UNORM;
        case D3DFMT_A8:             return DXGI_FORMAT_A8_UNORM;
        case D3DFMT_L8:             return DXGI_FORMAT_B8G8R8A8_UNORM;
        case D3DFMT_A8L8:           return DXGI_FORMAT_B8G8R8A8_UNORM;
        case D3DFMT_L16:            return DXGI_FORMAT_R16_UNORM;
        case D3DFMT_G16R16:         return DXGI_FORMAT_R16G16_UNORM;
        case D3DFMT_A16B16G16R16:   return DXGI_FORMAT_R16G16B16A16_UNORM;
        case D3DFMT_A2B10G10R10:    return DXGI_FORMAT_R10G10B10A2_UNORM;
        case D3DFMT_A2R10G10B10:    return DXGI_FORMAT_R10G10B10A2_UNORM;
        case D3DFMT_R16F:           return DXGI_FORMAT_R16_FLOAT;
        case D3DFMT_G16R16F:        return DXGI_FORMAT_R16G16_FLOAT;
        case D3DFMT_A16B16G16R16F:  return DXGI_FORMAT_R16G16B16A16_FLOAT;
        case D3DFMT_R32F:           return DXGI_FORMAT_R32_FLOAT;
        case D3DFMT_G32R32F:        return DXGI_FORMAT_R32G32_FLOAT;
        case D3DFMT_A32B32G32R32F:  return DXGI_FORMAT_R32G32B32A32_FLOAT;
        case D3DFMT_V8U8:           return DXGI_FORMAT_R8G8_SNORM;
        case D3DFMT_Q8W8V8U8:       return DXGI_FORMAT_R8G8B8A8_SNORM;
        case D3DFMT_V16U16:         return DXGI_FORMAT_R16G16_SNORM;
        case D3DFMT_DXT1:           return DXGI_FORMAT_BC1_UNORM;
        case D3DFMT_DXT2:
        case D3DFMT_DXT3:           return DXGI_FORMAT_BC2_UNORM;
        case D3DFMT_DXT4:
        case D3DFMT_DXT5:           return DXGI_FORMAT_BC3_UNORM;
        case D3DFMT_D16:
        case D3DFMT_D16_LOCKABLE:
            return for_ds_typeless ? DXGI_FORMAT_R16_TYPELESS : DXGI_FORMAT_D16_UNORM;
        case D3DFMT_D32:
        case D3DFMT_D32F_LOCKABLE:
            return for_ds_typeless ? DXGI_FORMAT_R32_TYPELESS : DXGI_FORMAT_D32_FLOAT;
        case D3DFMT_D24S8:
        case D3DFMT_D24X8:
        case D3DFMT_D24X4S4:
        case D3DFMT_D24FS8:
        case MAKEFOURCC('I', 'N', 'T', 'Z'):
            return for_ds_typeless ? DXGI_FORMAT_R24G8_TYPELESS : DXGI_FORMAT_D24_UNORM_S8_UINT;
        default:
            return DXGI_FORMAT_UNKNOWN;
    }
}

DXGI_FORMAT D3D9FormatToDXGIDSV(D3DFORMAT fmt)
{
    switch ((DWORD)fmt)
    {
        case D3DFMT_D16:
        case D3DFMT_D16_LOCKABLE:
            return DXGI_FORMAT_D16_UNORM;
        case D3DFMT_D32:
        case D3DFMT_D32F_LOCKABLE:
            return DXGI_FORMAT_D32_FLOAT;
        case D3DFMT_D24S8:
        case D3DFMT_D24X8:
        case D3DFMT_D24X4S4:
        case D3DFMT_D24FS8:
        case MAKEFOURCC('I', 'N', 'T', 'Z'):
            return DXGI_FORMAT_D24_UNORM_S8_UINT;
        default:
            return DXGI_FORMAT_UNKNOWN;
    }
}

DXGI_FORMAT D3D9FormatToDXGISRV(D3DFORMAT fmt)
{
    switch ((DWORD)fmt)
    {
        case D3DFMT_D16:
        case D3DFMT_D16_LOCKABLE:
            return DXGI_FORMAT_R16_UNORM;
        case D3DFMT_D32:
        case D3DFMT_D32F_LOCKABLE:
            return DXGI_FORMAT_R32_FLOAT;
        case D3DFMT_D24S8:
        case D3DFMT_D24X8:
        case D3DFMT_D24X4S4:
        case D3DFMT_D24FS8:
        case MAKEFOURCC('I', 'N', 'T', 'Z'):
            return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
        default:
            return D3D9FormatToDXGI(fmt, false);
    }
}

D3DFORMAT DXGIToD3D9Format(DXGI_FORMAT fmt)
{
    switch (fmt)
    {
        case DXGI_FORMAT_B8G8R8A8_UNORM: return D3DFMT_A8R8G8B8;
        case DXGI_FORMAT_B8G8R8X8_UNORM: return D3DFMT_X8R8G8B8;
        case DXGI_FORMAT_R8G8B8A8_UNORM: return D3DFMT_A8B8G8R8;
        case DXGI_FORMAT_B5G6R5_UNORM:   return D3DFMT_R5G6B5;
        case DXGI_FORMAT_B5G5R5A1_UNORM: return D3DFMT_A1R5G5B5;
        case DXGI_FORMAT_R10G10B10A2_UNORM: return D3DFMT_A2B10G10R10;
        case DXGI_FORMAT_R16G16B16A16_FLOAT: return D3DFMT_A16B16G16R16F;
        default: return D3DFMT_UNKNOWN;
    }
}

bool D3D9FormatIsBlockCompressed(D3DFORMAT fmt)
{
    return fmt == D3DFMT_DXT1 || fmt == D3DFMT_DXT2 || fmt == D3DFMT_DXT3 ||
           fmt == D3DFMT_DXT4 || fmt == D3DFMT_DXT5;
}

bool D3D9FormatIsDepthStencil(D3DFORMAT fmt)
{
    switch ((DWORD)fmt)
    {
        case D3DFMT_D16:
        case D3DFMT_D16_LOCKABLE:
        case D3DFMT_D32:
        case D3DFMT_D32F_LOCKABLE:
        case D3DFMT_D24S8:
        case D3DFMT_D24X8:
        case D3DFMT_D24X4S4:
        case D3DFMT_D24FS8:
        case MAKEFOURCC('I', 'N', 'T', 'Z'):
            return true;
        default:
            return false;
    }
}

bool D3D9FormatNeedsCPUConvert(D3DFORMAT fmt)
{
    return fmt == D3DFMT_R8G8B8 || fmt == D3DFMT_A4R4G4B4 ||
           fmt == D3DFMT_L8 || fmt == D3DFMT_A8L8;
}

bool D3D9FormatNeedsRB10Swap(D3DFORMAT fmt)
{
    return fmt == D3DFMT_A2R10G10B10;
}

void D3D9SwapRB10(const BYTE *src, UINT src_pitch, BYTE *dst, UINT dst_pitch, UINT width, UINT height)
{
    for (UINT y = 0; y < height; ++y)
    {
        const DWORD *s = (const DWORD *)(src + (size_t)y * src_pitch);
        DWORD *d = (DWORD *)(dst + (size_t)y * dst_pitch);
        for (UINT x = 0; x < width; ++x)
        {
            DWORD p = s[x];
            d[x] = (p & 0xC00FFC00u) | ((p & 0x3FFu) << 20) | ((p >> 20) & 0x3FFu);
        }
    }
}

UINT D3D9FormatBytesPerPixel(D3DFORMAT fmt)
{
    switch ((DWORD)fmt)
    {
        case D3DFMT_A8:
        case D3DFMT_L8:
        case D3DFMT_P8:
            return 1;
        case D3DFMT_R5G6B5:
        case D3DFMT_X1R5G5B5:
        case D3DFMT_A1R5G5B5:
        case D3DFMT_A4R4G4B4:
        case D3DFMT_A8L8:
        case D3DFMT_L16:
        case D3DFMT_R16F:
        case D3DFMT_V8U8:
        case D3DFMT_D16:
        case D3DFMT_D16_LOCKABLE:
            return 2;
        case D3DFMT_R8G8B8:
            return 3;
        case D3DFMT_A8R8G8B8:
        case D3DFMT_X8R8G8B8:
        case D3DFMT_A8B8G8R8:
        case D3DFMT_X8B8G8R8:
        case D3DFMT_G16R16:
        case D3DFMT_A2B10G10R10:
        case D3DFMT_A2R10G10B10:
        case D3DFMT_G16R16F:
        case D3DFMT_R32F:
        case D3DFMT_Q8W8V8U8:
        case D3DFMT_V16U16:
        case D3DFMT_D24S8:
        case D3DFMT_D24X8:
        case D3DFMT_D24X4S4:
        case D3DFMT_D24FS8:
        case D3DFMT_D32:
        case D3DFMT_D32F_LOCKABLE:
        case MAKEFOURCC('I', 'N', 'T', 'Z'):
            return 4;
        case D3DFMT_A16B16G16R16:
        case D3DFMT_A16B16G16R16F:
        case D3DFMT_G32R32F:
            return 8;
        case D3DFMT_A32B32G32R32F:
            return 16;
        default:
            return 4;
    }
}

UINT D3D9CalcRowPitch(D3DFORMAT fmt, UINT width)
{
    if (D3D9FormatIsBlockCompressed(fmt))
    {
        UINT blocks = (width + 3) / 4;
        if (blocks == 0) blocks = 1;
        return blocks * (fmt == D3DFMT_DXT1 ? 8u : 16u);
    }
    return width * D3D9FormatBytesPerPixel(fmt);
}

UINT D3D9CalcSlicePitch(D3DFORMAT fmt, UINT width, UINT height)
{
    UINT rows = D3D9FormatIsBlockCompressed(fmt) ? ((height + 3) / 4) : height;
    if (rows == 0) rows = 1;
    return D3D9CalcRowPitch(fmt, width) * rows;
}

UINT D3D9CalcMipLevels(UINT width, UINT height, UINT depth)
{
    UINT max_dim = width > height ? width : height;
    if (depth > max_dim) max_dim = depth;
    UINT levels = 1;
    while (max_dim > 1)
    {
        max_dim >>= 1;
        levels++;
    }
    return levels;
}

void D3D9ConvertToRGBA8(D3DFORMAT fmt, const BYTE *src, UINT src_pitch, BYTE *dst, UINT dst_pitch, UINT width, UINT height)
{
    for (UINT y = 0; y < height; ++y)
    {
        const BYTE *s = src + (size_t)y * src_pitch;
        DWORD *d = (DWORD *)(dst + (size_t)y * dst_pitch);
        if (fmt == D3DFMT_R8G8B8)
        {
            for (UINT x = 0; x < width; ++x)
                d[x] = 0xFF000000u | ((DWORD)s[x * 3 + 2] << 16) | ((DWORD)s[x * 3 + 1] << 8) | s[x * 3 + 0];
        }
        else if (fmt == D3DFMT_A4R4G4B4)
        {
            const WORD *sw = (const WORD *)s;
            for (UINT x = 0; x < width; ++x)
            {
                WORD p = sw[x];
                DWORD a = ((p >> 12) & 0xFu) * 17u;
                DWORD r = ((p >> 8) & 0xFu) * 17u;
                DWORD g = ((p >> 4) & 0xFu) * 17u;
                DWORD b = (p & 0xFu) * 17u;
                d[x] = (a << 24) | (r << 16) | (g << 8) | b;
            }
        }
        else if (fmt == D3DFMT_L8)
        {
            for (UINT x = 0; x < width; ++x)
            {
                DWORD l = s[x];
                d[x] = 0xFF000000u | (l << 16) | (l << 8) | l;
            }
        }
        else if (fmt == D3DFMT_A8L8)
        {
            for (UINT x = 0; x < width; ++x)
            {
                DWORD l = s[x * 2 + 0];
                DWORD a = s[x * 2 + 1];
                d[x] = (a << 24) | (l << 16) | (l << 8) | l;
            }
        }
    }
}

void D3D9ConvertFromRGBA8(D3DFORMAT fmt, const BYTE *src, UINT src_pitch, BYTE *dst, UINT dst_pitch, UINT width, UINT height)
{
    for (UINT y = 0; y < height; ++y)
    {
        const DWORD *s = (const DWORD *)(src + (size_t)y * src_pitch);
        BYTE *d = dst + (size_t)y * dst_pitch;
        if (fmt == D3DFMT_R8G8B8)
        {
            for (UINT x = 0; x < width; ++x)
            {
                DWORD p = s[x];
                d[x * 3 + 0] = (BYTE)(p & 0xFFu);
                d[x * 3 + 1] = (BYTE)((p >> 8) & 0xFFu);
                d[x * 3 + 2] = (BYTE)((p >> 16) & 0xFFu);
            }
        }
        else if (fmt == D3DFMT_A4R4G4B4)
        {
            WORD *dw = (WORD *)d;
            for (UINT x = 0; x < width; ++x)
            {
                DWORD p = s[x];
                dw[x] = (WORD)((((p >> 28) & 0xFu) << 12) | (((p >> 20) & 0xFu) << 8) |
                               (((p >> 12) & 0xFu) << 4) | ((p >> 4) & 0xFu));
            }
        }
        else if (fmt == D3DFMT_L8)
        {
            for (UINT x = 0; x < width; ++x)
                d[x] = (BYTE)((s[x] >> 16) & 0xFFu);
        }
        else if (fmt == D3DFMT_A8L8)
        {
            for (UINT x = 0; x < width; ++x)
            {
                d[x * 2 + 0] = (BYTE)((s[x] >> 16) & 0xFFu);
                d[x * 2 + 1] = (BYTE)((s[x] >> 24) & 0xFFu);
            }
        }
    }
}

/* Minimal IDirect3DShaderValidator9 implementation for Direct3DShaderValidatorCreate9 export. */
typedef HRESULT (WINAPI *shader_validator_cb)(const char *file, int line, DWORD_PTR arg3,
                                              DWORD_PTR message_id, const char *message, void *context);

struct D3D9ShaderValidator final : public IUnknown
{
    LONG m_ref = 1;
    shader_validator_cb m_cb = NULL;
    void *m_ctx = NULL;
    bool m_active = false;

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override
    {
        if (!ppv) return E_POINTER;
        if (IsEqualGUID(riid, IID_IUnknown))
        {
            *ppv = this;
            AddRef();
            return S_OK;
        }
        *ppv = NULL;
        return E_NOINTERFACE;
    }
    STDMETHOD_(ULONG, AddRef)() override { return InterlockedIncrement(&m_ref); }
    STDMETHOD_(ULONG, Release)() override
    {
        ULONG r = InterlockedDecrement(&m_ref);
        if (r == 0) delete this;
        return r;
    }
    virtual HRESULT STDMETHODCALLTYPE Begin(shader_validator_cb cb, void *ctx, DWORD_PTR)
    {
        m_cb = cb;
        m_ctx = ctx;
        m_active = true;
        return S_OK;
    }
    virtual HRESULT STDMETHODCALLTYPE Instruction(const char *, int, const DWORD *, unsigned int)
    {
        return m_active ? S_OK : E_FAIL;
    }
    virtual HRESULT STDMETHODCALLTYPE End()
    {
        if (!m_active) return E_FAIL;
        m_active = false;
        return S_OK;
    }
};

extern "C" {

void WINAPI DebugSetMute(void)
{
}

IDirect3D9 *WINAPI Direct3DCreate9(UINT sdk_version)
{
    (void)sdk_version;
    D3D9Instance *inst = new (std::nothrow) D3D9Instance(FALSE);
    if (!inst)
        return NULL;
    if (FAILED(inst->Initialize()))
    {
        inst->Release();
        return NULL;
    }
    return (IDirect3D9 *)inst;
}

HRESULT WINAPI Direct3DCreate9Ex(UINT sdk_version, IDirect3D9Ex **d3d9ex)
{
    (void)sdk_version;
    if (!d3d9ex)
        return D3DERR_INVALIDCALL;
    *d3d9ex = NULL;
    D3D9Instance *inst = new (std::nothrow) D3D9Instance(TRUE);
    if (!inst)
        return E_OUTOFMEMORY;
    if (FAILED(inst->Initialize()))
    {
        inst->Release();
        return D3DERR_NOTAVAILABLE;
    }
    *d3d9ex = inst;
    return D3D_OK;
}

IDirect3D9 *WINAPI Direct3DCreate9On12(UINT sdk_version, D3D9ON12_ARGS *args, UINT count)
{
    (void)sdk_version;
    (void)args;
    (void)count;
    IDirect3D9Ex *ex = NULL;
    if (FAILED(Direct3DCreate9Ex(sdk_version, &ex)))
        return NULL;
    return (IDirect3D9 *)ex;
}

void *WINAPI Direct3DShaderValidatorCreate9(void)
{
    return new (std::nothrow) D3D9ShaderValidator();
}

int WINAPI D3DPERF_BeginEvent(D3DCOLOR col, LPCWSTR name)
{
    (void)col;
    (void)name;
    return (int)InterlockedIncrement(&g_perf_level) - 1;
}

int WINAPI D3DPERF_EndEvent(void)
{
    return (int)InterlockedDecrement(&g_perf_level);
}

DWORD WINAPI D3DPERF_GetStatus(void)
{
    return 0;
}

BOOL WINAPI D3DPERF_QueryRepeatFrame(void)
{
    return FALSE;
}

void WINAPI D3DPERF_SetMarker(D3DCOLOR col, LPCWSTR name)
{
    (void)col;
    (void)name;
}

void WINAPI D3DPERF_SetOptions(DWORD options)
{
    (void)options;
}

void WINAPI D3DPERF_SetRegion(D3DCOLOR col, LPCWSTR name)
{
    (void)col;
    (void)name;
}

BOOL WINAPI DllMain(HINSTANCE hInst, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(hInst);
    return TRUE;
}

} /* extern "C" */
