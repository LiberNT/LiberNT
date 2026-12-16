/*
 * PROJECT:     LiberNT Direct3D 8
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     D3D9-side implementation of the D3D8 -> D3D9 forwarding bridge
 * COPYRIGHT:   Copyright 2026 Earzu Chan <contact@earzuchan.me>
 */

#include "d3d8_bridge.h"
#include <d3d9.h>
#include <string.h>

void *D9_CreateDirect3D9() { return Direct3DCreate9(D3D_SDK_VERSION); }
void D9_Release(void *unk) { if (unk) ((IUnknown *)unk)->Release(); }
void D9_AddRef(void *unk) { if (unk) ((IUnknown *)unk)->AddRef(); }

static void ConvertPP(const D8BridgePP &in, D3DPRESENT_PARAMETERS &out)
{
    memset(&out, 0, sizeof(out));
    out.BackBufferWidth = in.BackBufferWidth;
    out.BackBufferHeight = in.BackBufferHeight;
    out.BackBufferFormat = (D3DFORMAT)in.BackBufferFormat;
    out.BackBufferCount = in.BackBufferCount;
    out.MultiSampleType = (D3DMULTISAMPLE_TYPE)in.MultiSampleType;
    out.SwapEffect = (D3DSWAPEFFECT)in.SwapEffect;
    out.hDeviceWindow = in.hDeviceWindow;
    out.Windowed = in.Windowed;
    out.EnableAutoDepthStencil = in.EnableAutoDepthStencil;
    out.AutoDepthStencilFormat = (D3DFORMAT)in.AutoDepthStencilFormat;
    out.Flags = in.Flags;
    out.FullScreen_RefreshRateInHz = in.FullScreen_RefreshRateInHz;
    out.PresentationInterval = in.PresentationInterval;
}

static void CopyBackPP(const D3DPRESENT_PARAMETERS &in, D8BridgePP &out)
{
    out.BackBufferWidth = in.BackBufferWidth;
    out.BackBufferHeight = in.BackBufferHeight;
    out.BackBufferFormat = (DWORD)in.BackBufferFormat;
    out.BackBufferCount = in.BackBufferCount;
    out.MultiSampleType = (DWORD)in.MultiSampleType;
    out.SwapEffect = (DWORD)in.SwapEffect;
    out.hDeviceWindow = in.hDeviceWindow;
    out.Windowed = in.Windowed;
    out.EnableAutoDepthStencil = in.EnableAutoDepthStencil;
    out.AutoDepthStencilFormat = (DWORD)in.AutoDepthStencilFormat;
    out.Flags = in.Flags;
    out.FullScreen_RefreshRateInHz = in.FullScreen_RefreshRateInHz;
    out.PresentationInterval = in.PresentationInterval;
}

UINT D9_GetAdapterCount(void *d3d9) { return ((IDirect3D9 *)d3d9)->GetAdapterCount(); }

HRESULT D9_GetAdapterIdentifier(void *d3d9, UINT adapter, DWORD flags, void *ident8, size_t ident8_size)
{
    D3DADAPTER_IDENTIFIER9 id9 = {};
    HRESULT hr = ((IDirect3D9 *)d3d9)->GetAdapterIdentifier(adapter, flags & 2u, &id9);
    if (SUCCEEDED(hr) && ident8)
    {
        /* D3DADAPTER_IDENTIFIER8 has identical prefix fields up to WHQLLevel (minus DeviceName). */
        size_t copy_sz = ident8_size < sizeof(id9) ? ident8_size : sizeof(id9);
        memset(ident8, 0, ident8_size);
        memcpy(ident8, &id9, copy_sz);
    }
    return hr;
}

UINT D9_GetAdapterModeCount(void *d3d9, UINT adapter, DWORD fmt)
{
    return ((IDirect3D9 *)d3d9)->GetAdapterModeCount(adapter, (D3DFORMAT)fmt);
}

HRESULT D9_EnumAdapterModes(void *d3d9, UINT adapter, DWORD fmt, UINT mode, D8BridgeMode *out)
{
    D3DDISPLAYMODE m = {};
    HRESULT hr = ((IDirect3D9 *)d3d9)->EnumAdapterModes(adapter, (D3DFORMAT)fmt, mode, &m);
    if (SUCCEEDED(hr) && out)
    {
        out->Width = m.Width; out->Height = m.Height;
        out->RefreshRate = m.RefreshRate; out->Format = (DWORD)m.Format;
    }
    return hr;
}

HRESULT D9_GetAdapterDisplayMode(void *d3d9, UINT adapter, D8BridgeMode *out)
{
    D3DDISPLAYMODE m = {};
    HRESULT hr = ((IDirect3D9 *)d3d9)->GetAdapterDisplayMode(adapter, &m);
    if (SUCCEEDED(hr) && out)
    {
        out->Width = m.Width; out->Height = m.Height;
        out->RefreshRate = m.RefreshRate; out->Format = (DWORD)m.Format;
    }
    return hr;
}

HRESULT D9_CheckDeviceType(void *d3d9, UINT a, DWORD dt, DWORD af, DWORD bf, BOOL win)
{
    return ((IDirect3D9 *)d3d9)->CheckDeviceType(a, (D3DDEVTYPE)dt, (D3DFORMAT)af, (D3DFORMAT)bf, win);
}

HRESULT D9_CheckDeviceFormat(void *d3d9, UINT a, DWORD dt, DWORD af, DWORD u, DWORD rt, DWORD cf)
{
    return ((IDirect3D9 *)d3d9)->CheckDeviceFormat(a, (D3DDEVTYPE)dt, (D3DFORMAT)af, u, (D3DRESOURCETYPE)rt, (D3DFORMAT)cf);
}

HRESULT D9_CheckDeviceMultiSampleType(void *d3d9, UINT a, DWORD dt, DWORD sf, BOOL win, DWORD ms)
{
    return ((IDirect3D9 *)d3d9)->CheckDeviceMultiSampleType(a, (D3DDEVTYPE)dt, (D3DFORMAT)sf, win, (D3DMULTISAMPLE_TYPE)ms, NULL);
}

HRESULT D9_CheckDepthStencilMatch(void *d3d9, UINT a, DWORD dt, DWORD af, DWORD rtf, DWORD dsf)
{
    return ((IDirect3D9 *)d3d9)->CheckDepthStencilMatch(a, (D3DDEVTYPE)dt, (D3DFORMAT)af, (D3DFORMAT)rtf, (D3DFORMAT)dsf);
}

static void CopyCaps9To8(const D3DCAPS9 &c9, void *caps8, size_t caps8_size)
{
    /* D3DCAPS8 matches the prefix of D3DCAPS9 up through PixelShaderVersion / MaxPixelShaderValue. */
    D3DCAPS9 tmp = c9;
    if (tmp.VertexShaderVersion > D3DVS_VERSION(1, 1))
        tmp.VertexShaderVersion = D3DVS_VERSION(1, 1);
    if (tmp.PixelShaderVersion > D3DPS_VERSION(1, 4))
        tmp.PixelShaderVersion = D3DPS_VERSION(1, 4);
    /* Ensure D3DPRASTERCAPS_PAT (0x8) is never advertised. */
    tmp.RasterCaps &= ~0x8u;
    size_t sz = caps8_size < sizeof(tmp) ? caps8_size : sizeof(tmp);
    memcpy(caps8, &tmp, sz);
}

HRESULT D9_GetDeviceCaps8(void *d3d9, UINT a, DWORD dt, void *caps8, size_t caps8_size)
{
    if (!caps8) return D3DERR_INVALIDCALL;
    D3DCAPS9 c9 = {};
    HRESULT hr = ((IDirect3D9 *)d3d9)->GetDeviceCaps(a, (D3DDEVTYPE)dt, &c9);
    if (SUCCEEDED(hr))
        CopyCaps9To8(c9, caps8, caps8_size);
    return hr;
}

HMONITOR D9_GetAdapterMonitor(void *d3d9, UINT a) { return ((IDirect3D9 *)d3d9)->GetAdapterMonitor(a); }

HRESULT D9_CreateDevice(void *d3d9, UINT a, DWORD dt, HWND hwnd, DWORD flags, D8BridgePP *pp, void **out_dev)
{
    if (!pp || !out_dev) return D3DERR_INVALIDCALL;
    D3DPRESENT_PARAMETERS pp9;
    ConvertPP(*pp, pp9);
    IDirect3DDevice9 *dev = NULL;
    HRESULT hr = ((IDirect3D9 *)d3d9)->CreateDevice(a, (D3DDEVTYPE)dt, hwnd, flags, &pp9, &dev);
    if (SUCCEEDED(hr))
    {
        CopyBackPP(pp9, *pp);
        *out_dev = dev;
    }
    return hr;
}

HRESULT D9_Dev_TestCooperativeLevel(void *dev) { return ((IDirect3DDevice9 *)dev)->TestCooperativeLevel(); }
UINT D9_Dev_GetAvailableTextureMem(void *dev) { return ((IDirect3DDevice9 *)dev)->GetAvailableTextureMem(); }
HRESULT D9_Dev_EvictManagedResources(void *dev) { return ((IDirect3DDevice9 *)dev)->EvictManagedResources(); }

HRESULT D9_Dev_GetDeviceCaps8(void *dev, void *caps8, size_t caps8_size)
{
    if (!caps8) return D3DERR_INVALIDCALL;
    D3DCAPS9 c9 = {};
    HRESULT hr = ((IDirect3DDevice9 *)dev)->GetDeviceCaps(&c9);
    if (SUCCEEDED(hr))
        CopyCaps9To8(c9, caps8, caps8_size);
    return hr;
}

HRESULT D9_Dev_GetDisplayMode(void *dev, D8BridgeMode *out)
{
    D3DDISPLAYMODE m = {};
    HRESULT hr = ((IDirect3DDevice9 *)dev)->GetDisplayMode(0, &m);
    if (SUCCEEDED(hr) && out)
    {
        out->Width = m.Width; out->Height = m.Height;
        out->RefreshRate = m.RefreshRate; out->Format = (DWORD)m.Format;
    }
    return hr;
}

HRESULT D9_Dev_GetCreationParameters(void *dev, void *p) { return ((IDirect3DDevice9 *)dev)->GetCreationParameters((D3DDEVICE_CREATION_PARAMETERS *)p); }
HRESULT D9_Dev_SetCursorProperties(void *dev, UINT x, UINT y, void *surf) { return ((IDirect3DDevice9 *)dev)->SetCursorProperties(x, y, (IDirect3DSurface9 *)surf); }
void D9_Dev_SetCursorPosition(void *dev, int x, int y, DWORD f) { ((IDirect3DDevice9 *)dev)->SetCursorPosition(x, y, f); }
BOOL D9_Dev_ShowCursor(void *dev, BOOL b) { return ((IDirect3DDevice9 *)dev)->ShowCursor(b); }

HRESULT D9_Dev_CreateAdditionalSwapChain(void *dev, D8BridgePP *pp, void **out_sc)
{
    if (!pp || !out_sc) return D3DERR_INVALIDCALL;
    D3DPRESENT_PARAMETERS pp9;
    ConvertPP(*pp, pp9);
    IDirect3DSwapChain9 *sc = NULL;
    HRESULT hr = ((IDirect3DDevice9 *)dev)->CreateAdditionalSwapChain(&pp9, &sc);
    if (SUCCEEDED(hr)) { CopyBackPP(pp9, *pp); *out_sc = sc; }
    return hr;
}

HRESULT D9_Dev_Reset(void *dev, D8BridgePP *pp)
{
    if (!pp) return D3DERR_INVALIDCALL;
    D3DPRESENT_PARAMETERS pp9;
    ConvertPP(*pp, pp9);
    HRESULT hr = ((IDirect3DDevice9 *)dev)->Reset(&pp9);
    if (SUCCEEDED(hr)) CopyBackPP(pp9, *pp);
    return hr;
}

HRESULT D9_Dev_Present(void *dev, const RECT *s, const RECT *d, HWND h, const RGNDATA *rg) { return ((IDirect3DDevice9 *)dev)->Present(s, d, h, rg); }
HRESULT D9_Dev_GetBackBuffer(void *dev, UINT bb, DWORD type, void **out_s) { return ((IDirect3DDevice9 *)dev)->GetBackBuffer(0, bb, (D3DBACKBUFFER_TYPE)type, (IDirect3DSurface9 **)out_s); }
HRESULT D9_Dev_GetRasterStatus(void *dev, void *rs) { return ((IDirect3DDevice9 *)dev)->GetRasterStatus(0, (D3DRASTER_STATUS *)rs); }
void D9_Dev_SetGammaRamp(void *dev, DWORD f, const void *r) { ((IDirect3DDevice9 *)dev)->SetGammaRamp(0, f, (const D3DGAMMARAMP *)r); }
void D9_Dev_GetGammaRamp(void *dev, void *r) { ((IDirect3DDevice9 *)dev)->GetGammaRamp(0, (D3DGAMMARAMP *)r); }

HRESULT D9_Dev_CreateTexture(void *dev, UINT w, UINT h, UINT lv, DWORD u, DWORD f, DWORD p, void **out)
{
    return ((IDirect3DDevice9 *)dev)->CreateTexture(w, h, lv, u, (D3DFORMAT)f, (D3DPOOL)p, (IDirect3DTexture9 **)out, NULL);
}
HRESULT D9_Dev_CreateVolumeTexture(void *dev, UINT w, UINT h, UINT d, UINT lv, DWORD u, DWORD f, DWORD p, void **out)
{
    return ((IDirect3DDevice9 *)dev)->CreateVolumeTexture(w, h, d, lv, u, (D3DFORMAT)f, (D3DPOOL)p, (IDirect3DVolumeTexture9 **)out, NULL);
}
HRESULT D9_Dev_CreateCubeTexture(void *dev, UINT e, UINT lv, DWORD u, DWORD f, DWORD p, void **out)
{
    return ((IDirect3DDevice9 *)dev)->CreateCubeTexture(e, lv, u, (D3DFORMAT)f, (D3DPOOL)p, (IDirect3DCubeTexture9 **)out, NULL);
}
HRESULT D9_Dev_CreateVertexBuffer(void *dev, UINT len, DWORD u, DWORD fvf, DWORD p, void **out)
{
    return ((IDirect3DDevice9 *)dev)->CreateVertexBuffer(len, u, fvf, (D3DPOOL)p, (IDirect3DVertexBuffer9 **)out, NULL);
}
HRESULT D9_Dev_CreateIndexBuffer(void *dev, UINT len, DWORD u, DWORD f, DWORD p, void **out)
{
    return ((IDirect3DDevice9 *)dev)->CreateIndexBuffer(len, u, (D3DFORMAT)f, (D3DPOOL)p, (IDirect3DIndexBuffer9 **)out, NULL);
}
HRESULT D9_Dev_CreateRenderTarget(void *dev, UINT w, UINT h, DWORD f, DWORD ms, BOOL lockable, void **out)
{
    return ((IDirect3DDevice9 *)dev)->CreateRenderTarget(w, h, (D3DFORMAT)f, (D3DMULTISAMPLE_TYPE)ms, 0, lockable, (IDirect3DSurface9 **)out, NULL);
}
HRESULT D9_Dev_CreateDepthStencilSurface(void *dev, UINT w, UINT h, DWORD f, DWORD ms, void **out)
{
    return ((IDirect3DDevice9 *)dev)->CreateDepthStencilSurface(w, h, (D3DFORMAT)f, (D3DMULTISAMPLE_TYPE)ms, 0, FALSE, (IDirect3DSurface9 **)out, NULL);
}
HRESULT D9_Dev_CreateImageSurface(void *dev, UINT w, UINT h, DWORD f, void **out)
{
    return ((IDirect3DDevice9 *)dev)->CreateOffscreenPlainSurface(w, h, (D3DFORMAT)f, D3DPOOL_SYSTEMMEM, (IDirect3DSurface9 **)out, NULL);
}

HRESULT D9_Dev_CopyRects(void *dev, void *src, const RECT *rects, UINT count, void *dst, const POINT *pts)
{
    IDirect3DDevice9 *d = (IDirect3DDevice9 *)dev;
    IDirect3DSurface9 *s = (IDirect3DSurface9 *)src;
    IDirect3DSurface9 *t = (IDirect3DSurface9 *)dst;
    if (!s || !t) return D3DERR_INVALIDCALL;
    if (count == 0 || !rects)
        return d->UpdateSurface(s, NULL, t, pts);
    for (UINT i = 0; i < count; ++i)
    {
        POINT pt = pts ? pts[i] : POINT{rects[i].left, rects[i].top};
        HRESULT hr = d->UpdateSurface(s, &rects[i], t, &pt);
        if (FAILED(hr)) return hr;
    }
    return D3D_OK;
}

HRESULT D9_Dev_UpdateTexture(void *dev, void *src, void *dst) { return ((IDirect3DDevice9 *)dev)->UpdateTexture((IDirect3DBaseTexture9 *)src, (IDirect3DBaseTexture9 *)dst); }
HRESULT D9_Dev_GetFrontBuffer(void *dev, void *dst) { return ((IDirect3DDevice9 *)dev)->GetFrontBufferData(0, (IDirect3DSurface9 *)dst); }

HRESULT D9_Dev_SetRenderTarget(void *dev, void *rt, void *ds)
{
    IDirect3DDevice9 *d = (IDirect3DDevice9 *)dev;
    HRESULT hr = D3D_OK;
    if (rt) hr = d->SetRenderTarget(0, (IDirect3DSurface9 *)rt);
    if (SUCCEEDED(hr)) hr = d->SetDepthStencilSurface((IDirect3DSurface9 *)ds);
    return hr;
}
HRESULT D9_Dev_GetRenderTarget(void *dev, void **rt) { return ((IDirect3DDevice9 *)dev)->GetRenderTarget(0, (IDirect3DSurface9 **)rt); }
HRESULT D9_Dev_GetDepthStencilSurface(void *dev, void **ds) { return ((IDirect3DDevice9 *)dev)->GetDepthStencilSurface((IDirect3DSurface9 **)ds); }
HRESULT D9_Dev_BeginScene(void *dev) { return ((IDirect3DDevice9 *)dev)->BeginScene(); }
HRESULT D9_Dev_EndScene(void *dev) { return ((IDirect3DDevice9 *)dev)->EndScene(); }
HRESULT D9_Dev_Clear(void *dev, DWORD c, const void *r, DWORD f, DWORD col, float z, DWORD s) { return ((IDirect3DDevice9 *)dev)->Clear(c, (const D3DRECT *)r, f, col, z, s); }
HRESULT D9_Dev_SetTransform(void *dev, DWORD s, const void *m) { return ((IDirect3DDevice9 *)dev)->SetTransform((D3DTRANSFORMSTATETYPE)s, (const D3DMATRIX *)m); }
HRESULT D9_Dev_GetTransform(void *dev, DWORD s, void *m) { return ((IDirect3DDevice9 *)dev)->GetTransform((D3DTRANSFORMSTATETYPE)s, (D3DMATRIX *)m); }
HRESULT D9_Dev_MultiplyTransform(void *dev, DWORD s, const void *m) { return ((IDirect3DDevice9 *)dev)->MultiplyTransform((D3DTRANSFORMSTATETYPE)s, (const D3DMATRIX *)m); }
HRESULT D9_Dev_SetViewport(void *dev, const void *vp) { return ((IDirect3DDevice9 *)dev)->SetViewport((const D3DVIEWPORT9 *)vp); }
HRESULT D9_Dev_GetViewport(void *dev, void *vp) { return ((IDirect3DDevice9 *)dev)->GetViewport((D3DVIEWPORT9 *)vp); }
HRESULT D9_Dev_SetMaterial(void *dev, const void *m) { return ((IDirect3DDevice9 *)dev)->SetMaterial((const D3DMATERIAL9 *)m); }
HRESULT D9_Dev_GetMaterial(void *dev, void *m) { return ((IDirect3DDevice9 *)dev)->GetMaterial((D3DMATERIAL9 *)m); }
HRESULT D9_Dev_SetLight(void *dev, DWORD i, const void *l) { return ((IDirect3DDevice9 *)dev)->SetLight(i, (const D3DLIGHT9 *)l); }
HRESULT D9_Dev_GetLight(void *dev, DWORD i, void *l) { return ((IDirect3DDevice9 *)dev)->GetLight(i, (D3DLIGHT9 *)l); }
HRESULT D9_Dev_LightEnable(void *dev, DWORD i, BOOL e) { return ((IDirect3DDevice9 *)dev)->LightEnable(i, e); }
HRESULT D9_Dev_GetLightEnable(void *dev, DWORD i, BOOL *e) { return ((IDirect3DDevice9 *)dev)->GetLightEnable(i, e); }
HRESULT D9_Dev_SetClipPlane(void *dev, DWORD i, const float *p) { return ((IDirect3DDevice9 *)dev)->SetClipPlane(i, p); }
HRESULT D9_Dev_GetClipPlane(void *dev, DWORD i, float *p) { return ((IDirect3DDevice9 *)dev)->GetClipPlane(i, p); }
HRESULT D9_Dev_SetRenderState(void *dev, DWORD s, DWORD v) { return ((IDirect3DDevice9 *)dev)->SetRenderState((D3DRENDERSTATETYPE)s, v); }
HRESULT D9_Dev_GetRenderState(void *dev, DWORD s, DWORD *v) { return ((IDirect3DDevice9 *)dev)->GetRenderState((D3DRENDERSTATETYPE)s, v); }
HRESULT D9_Dev_BeginStateBlock(void *dev) { return ((IDirect3DDevice9 *)dev)->BeginStateBlock(); }
HRESULT D9_Dev_EndStateBlock(void *dev, void **out_sb) { return ((IDirect3DDevice9 *)dev)->EndStateBlock((IDirect3DStateBlock9 **)out_sb); }
HRESULT D9_Dev_CreateStateBlock(void *dev, DWORD type, void **out_sb) { return ((IDirect3DDevice9 *)dev)->CreateStateBlock((D3DSTATEBLOCKTYPE)type, (IDirect3DStateBlock9 **)out_sb); }
HRESULT D9_SB_Apply(void *sb) { return ((IDirect3DStateBlock9 *)sb)->Apply(); }
HRESULT D9_SB_Capture(void *sb) { return ((IDirect3DStateBlock9 *)sb)->Capture(); }
HRESULT D9_Dev_SetTexture(void *dev, DWORD stage, void *tex) { return ((IDirect3DDevice9 *)dev)->SetTexture(stage, (IDirect3DBaseTexture9 *)tex); }

/* D3D8 TSS 13..21 map to D3D9 SamplerStates */
static int MapD3D8TSSToSampler(DWORD type)
{
    switch (type)
    {
        case 13: return D3DSAMP_ADDRESSU;
        case 14: return D3DSAMP_ADDRESSV;
        case 15: return D3DSAMP_BORDERCOLOR;
        case 16: return D3DSAMP_MAGFILTER;
        case 17: return D3DSAMP_MINFILTER;
        case 18: return D3DSAMP_MIPFILTER;
        case 19: return D3DSAMP_MIPMAPLODBIAS;
        case 20: return D3DSAMP_MAXMIPLEVEL;
        case 21: return D3DSAMP_MAXANISOTROPY;
        case 25: return D3DSAMP_ADDRESSW;
        default: return -1;
    }
}

HRESULT D9_Dev_SetTextureStageState(void *dev, DWORD stage, DWORD type, DWORD val)
{
    int samp = MapD3D8TSSToSampler(type);
    if (samp >= 0)
        return ((IDirect3DDevice9 *)dev)->SetSamplerState(stage, (D3DSAMPLERSTATETYPE)samp, val);
    return ((IDirect3DDevice9 *)dev)->SetTextureStageState(stage, (D3DTEXTURESTAGESTATETYPE)type, val);
}

HRESULT D9_Dev_GetTextureStageState(void *dev, DWORD stage, DWORD type, DWORD *val)
{
    int samp = MapD3D8TSSToSampler(type);
    if (samp >= 0)
        return ((IDirect3DDevice9 *)dev)->GetSamplerState(stage, (D3DSAMPLERSTATETYPE)samp, val);
    return ((IDirect3DDevice9 *)dev)->GetTextureStageState(stage, (D3DTEXTURESTAGESTATETYPE)type, val);
}

HRESULT D9_Dev_ValidateDevice(void *dev, DWORD *p) { return ((IDirect3DDevice9 *)dev)->ValidateDevice(p); }
HRESULT D9_Dev_DrawPrimitive(void *dev, DWORD pt, UINT sv, UINT pc) { return ((IDirect3DDevice9 *)dev)->DrawPrimitive((D3DPRIMITIVETYPE)pt, sv, pc); }
HRESULT D9_Dev_DrawIndexedPrimitive(void *dev, DWORD pt, INT bv, UINT mv, UINT nv, UINT si, UINT pc)
{
    return ((IDirect3DDevice9 *)dev)->DrawIndexedPrimitive((D3DPRIMITIVETYPE)pt, bv, mv, nv, si, pc);
}
HRESULT D9_Dev_DrawPrimitiveUP(void *dev, DWORD pt, UINT pc, const void *d, UINT s) { return ((IDirect3DDevice9 *)dev)->DrawPrimitiveUP((D3DPRIMITIVETYPE)pt, pc, d, s); }
HRESULT D9_Dev_DrawIndexedPrimitiveUP(void *dev, DWORD pt, UINT mv, UINT nv, UINT pc, const void *idx, DWORD ifmt, const void *d, UINT s)
{
    return ((IDirect3DDevice9 *)dev)->DrawIndexedPrimitiveUP((D3DPRIMITIVETYPE)pt, mv, nv, pc, idx, (D3DFORMAT)ifmt, d, s);
}
HRESULT D9_Dev_SetFVF(void *dev, DWORD fvf)
{
    ((IDirect3DDevice9 *)dev)->SetVertexShader(NULL);
    return ((IDirect3DDevice9 *)dev)->SetFVF(fvf);
}

/* Decode D3D8 vertex declaration token stream into D3DVERTEXELEMENT9 array. */
HRESULT D9_Dev_CreateVertexShader8(void *dev, const DWORD *decl8, const DWORD *func, void **out_vdecl, void **out_vs)
{
    if (!decl8 || !out_vdecl || !out_vs) return D3DERR_INVALIDCALL;
    *out_vdecl = NULL;
    *out_vs = NULL;

    D3DVERTEXELEMENT9 elems[32];
    UINT n = 0;
    WORD stream = 0, offset = 0;
    for (UINT i = 0; i < 128 && n < 31; ++i)
    {
        DWORD tok = decl8[i];
        if (tok == 0xFFFFFFFFu) /* D3DVSD_END */
            break;
        DWORD type = (tok >> 29) & 7u;
        if (type == 1) /* D3DVSD_TOKEN_STREAM */
        {
            stream = (WORD)(tok & 0xFu);
            offset = 0;
        }
        else if (type == 2) /* D3DVSD_TOKEN_STREAMDATA */
        {
            if (tok & 0x10000000u) /* SKIP */
            {
                offset += (WORD)(((tok >> 16) & 0xFu) * 4u);
            }
            else
            {
                UINT reg = tok & 0x1Fu;
                UINT dtype = (tok >> 16) & 0xFu;
                BYTE d9_type = D3DDECLTYPE_FLOAT4;
                WORD sz = 16;
                switch (dtype)
                {
                    case 0: d9_type = D3DDECLTYPE_FLOAT1; sz = 4; break;
                    case 1: d9_type = D3DDECLTYPE_FLOAT2; sz = 8; break;
                    case 2: d9_type = D3DDECLTYPE_FLOAT3; sz = 12; break;
                    case 3: d9_type = D3DDECLTYPE_FLOAT4; sz = 16; break;
                    case 4: d9_type = D3DDECLTYPE_D3DCOLOR; sz = 4; break;
                    case 5: d9_type = D3DDECLTYPE_UBYTE4; sz = 4; break;
                    case 6: d9_type = D3DDECLTYPE_SHORT2; sz = 4; break;
                    case 7: d9_type = D3DDECLTYPE_SHORT4; sz = 8; break;
                }
                BYTE usage = D3DDECLUSAGE_TEXCOORD;
                BYTE uidx = (BYTE)reg;
                if (reg == 0) { usage = D3DDECLUSAGE_POSITION; uidx = 0; }
                else if (reg == 1) { usage = D3DDECLUSAGE_BLENDWEIGHT; uidx = 0; }
                else if (reg == 2) { usage = D3DDECLUSAGE_BLENDINDICES; uidx = 0; }
                else if (reg == 3) { usage = D3DDECLUSAGE_NORMAL; uidx = 0; }
                else if (reg == 4) { usage = D3DDECLUSAGE_PSIZE; uidx = 0; }
                else if (reg == 5) { usage = D3DDECLUSAGE_COLOR; uidx = 0; }
                else if (reg == 6) { usage = D3DDECLUSAGE_COLOR; uidx = 1; }
                else if (reg >= 7 && reg <= 14) { usage = D3DDECLUSAGE_TEXCOORD; uidx = (BYTE)(reg - 7); }
                elems[n].Stream = stream;
                elems[n].Offset = offset;
                elems[n].Type = d9_type;
                elems[n].Method = D3DDECLMETHOD_DEFAULT;
                elems[n].Usage = usage;
                elems[n].UsageIndex = uidx;
                n++;
                offset += sz;
            }
        }
        else if (type == 4) /* D3DVSD_TOKEN_CONSTMEM */
        {
            UINT count = (tok >> 25) & 0xFu;
            i += count * 4;
        }
    }
    elems[n] = D3DDECL_END();

    IDirect3DVertexDeclaration9 *vd = NULL;
    HRESULT hr = ((IDirect3DDevice9 *)dev)->CreateVertexDeclaration(elems, &vd);
    if (FAILED(hr)) return hr;
    *out_vdecl = vd;

    if (func)
    {
        IDirect3DVertexShader9 *vs = NULL;
        hr = ((IDirect3DDevice9 *)dev)->CreateVertexShader(func, &vs);
        if (FAILED(hr))
        {
            vd->Release();
            *out_vdecl = NULL;
            return hr;
        }
        *out_vs = vs;
    }
    return D3D_OK;
}

HRESULT D9_Dev_SetVertexDeclAndShader(void *dev, void *vdecl, void *vs)
{
    ((IDirect3DDevice9 *)dev)->SetVertexDeclaration((IDirect3DVertexDeclaration9 *)vdecl);
    return ((IDirect3DDevice9 *)dev)->SetVertexShader((IDirect3DVertexShader9 *)vs);
}
HRESULT D9_Dev_SetVertexShaderConstantF(void *dev, UINT r, const float *d, UINT c) { return ((IDirect3DDevice9 *)dev)->SetVertexShaderConstantF(r, d, c); }
HRESULT D9_Dev_GetVertexShaderConstantF(void *dev, UINT r, float *d, UINT c) { return ((IDirect3DDevice9 *)dev)->GetVertexShaderConstantF(r, d, c); }
HRESULT D9_Dev_CreatePixelShader(void *dev, const DWORD *f, void **out) { return ((IDirect3DDevice9 *)dev)->CreatePixelShader(f, (IDirect3DPixelShader9 **)out); }
HRESULT D9_Dev_SetPixelShader(void *dev, void *ps) { return ((IDirect3DDevice9 *)dev)->SetPixelShader((IDirect3DPixelShader9 *)ps); }
HRESULT D9_Dev_SetPixelShaderConstantF(void *dev, UINT r, const float *d, UINT c) { return ((IDirect3DDevice9 *)dev)->SetPixelShaderConstantF(r, d, c); }
HRESULT D9_Dev_GetPixelShaderConstantF(void *dev, UINT r, float *d, UINT c) { return ((IDirect3DDevice9 *)dev)->GetPixelShaderConstantF(r, d, c); }
HRESULT D9_Dev_SetStreamSource(void *dev, UINT s, void *vb, UINT stride) { return ((IDirect3DDevice9 *)dev)->SetStreamSource(s, (IDirect3DVertexBuffer9 *)vb, 0, stride); }
HRESULT D9_Dev_SetIndices(void *dev, void *ib) { return ((IDirect3DDevice9 *)dev)->SetIndices((IDirect3DIndexBuffer9 *)ib); }

/* Resource wrappers */
HRESULT D9_Res_SetPrivateData(void *res, REFGUID g, const void *d, DWORD s, DWORD f) { return ((IDirect3DResource9 *)res)->SetPrivateData(g, d, s, f); }
HRESULT D9_Res_GetPrivateData(void *res, REFGUID g, void *d, DWORD *s) { return ((IDirect3DResource9 *)res)->GetPrivateData(g, d, s); }
HRESULT D9_Res_FreePrivateData(void *res, REFGUID g) { return ((IDirect3DResource9 *)res)->FreePrivateData(g); }
DWORD D9_Res_SetPriority(void *res, DWORD p) { return ((IDirect3DResource9 *)res)->SetPriority(p); }
DWORD D9_Res_GetPriority(void *res) { return ((IDirect3DResource9 *)res)->GetPriority(); }
void D9_Res_PreLoad(void *res) { ((IDirect3DResource9 *)res)->PreLoad(); }
DWORD D9_Res_GetType(void *res) { return (DWORD)((IDirect3DResource9 *)res)->GetType(); }

static void CopySurfDesc(const D3DSURFACE_DESC &in, D8BridgeSurfDesc &out)
{
    out.Format = (DWORD)in.Format; out.Type = (DWORD)in.Type; out.Usage = in.Usage;
    out.Pool = (DWORD)in.Pool; out.Size = in.Width * in.Height * 4;
    out.MultiSampleType = (DWORD)in.MultiSampleType; out.Width = in.Width; out.Height = in.Height;
}
HRESULT D9_Surf_GetDesc(void *s, D8BridgeSurfDesc *d)
{
    D3DSURFACE_DESC d9 = {};
    HRESULT hr = ((IDirect3DSurface9 *)s)->GetDesc(&d9);
    if (SUCCEEDED(hr) && d) CopySurfDesc(d9, *d);
    return hr;
}
HRESULT D9_Surf_LockRect(void *s, D8BridgeLockedRect *lr, const RECT *r, DWORD f)
{
    D3DLOCKED_RECT l9 = {};
    HRESULT hr = ((IDirect3DSurface9 *)s)->LockRect(&l9, r, f);
    if (SUCCEEDED(hr) && lr) { lr->Pitch = l9.Pitch; lr->pBits = l9.pBits; }
    return hr;
}
HRESULT D9_Surf_UnlockRect(void *s) { return ((IDirect3DSurface9 *)s)->UnlockRect(); }

HRESULT D9_Tex_SetLOD(void *t, DWORD l, DWORD *old) { DWORD o = ((IDirect3DBaseTexture9 *)t)->SetLOD(l); if (old) *old = o; return D3D_OK; }
DWORD D9_Tex_GetLOD(void *t) { return ((IDirect3DBaseTexture9 *)t)->GetLOD(); }
DWORD D9_Tex_GetLevelCount(void *t) { return ((IDirect3DBaseTexture9 *)t)->GetLevelCount(); }
HRESULT D9_Tex2D_GetLevelDesc(void *t, UINT l, D8BridgeSurfDesc *d)
{
    D3DSURFACE_DESC d9 = {};
    HRESULT hr = ((IDirect3DTexture9 *)t)->GetLevelDesc(l, &d9);
    if (SUCCEEDED(hr) && d) CopySurfDesc(d9, *d);
    return hr;
}
HRESULT D9_Tex2D_GetSurfaceLevel(void *t, UINT l, void **out_s) { return ((IDirect3DTexture9 *)t)->GetSurfaceLevel(l, (IDirect3DSurface9 **)out_s); }
HRESULT D9_Tex2D_LockRect(void *t, UINT l, D8BridgeLockedRect *lr, const RECT *r, DWORD f)
{
    D3DLOCKED_RECT l9 = {};
    HRESULT hr = ((IDirect3DTexture9 *)t)->LockRect(l, &l9, r, f);
    if (SUCCEEDED(hr) && lr) { lr->Pitch = l9.Pitch; lr->pBits = l9.pBits; }
    return hr;
}
HRESULT D9_Tex2D_UnlockRect(void *t, UINT l) { return ((IDirect3DTexture9 *)t)->UnlockRect(l); }
HRESULT D9_Tex2D_AddDirtyRect(void *t, const RECT *r) { return ((IDirect3DTexture9 *)t)->AddDirtyRect(r); }

HRESULT D9_Cube_GetLevelDesc(void *t, UINT l, D8BridgeSurfDesc *d)
{
    D3DSURFACE_DESC d9 = {};
    HRESULT hr = ((IDirect3DCubeTexture9 *)t)->GetLevelDesc(l, &d9);
    if (SUCCEEDED(hr) && d) CopySurfDesc(d9, *d);
    return hr;
}
HRESULT D9_Cube_GetSurface(void *t, DWORD face, UINT l, void **out_s) { return ((IDirect3DCubeTexture9 *)t)->GetCubeMapSurface((D3DCUBEMAP_FACES)face, l, (IDirect3DSurface9 **)out_s); }
HRESULT D9_Cube_LockRect(void *t, DWORD face, UINT l, D8BridgeLockedRect *lr, const RECT *r, DWORD f)
{
    D3DLOCKED_RECT l9 = {};
    HRESULT hr = ((IDirect3DCubeTexture9 *)t)->LockRect((D3DCUBEMAP_FACES)face, l, &l9, r, f);
    if (SUCCEEDED(hr) && lr) { lr->Pitch = l9.Pitch; lr->pBits = l9.pBits; }
    return hr;
}
HRESULT D9_Cube_UnlockRect(void *t, DWORD face, UINT l) { return ((IDirect3DCubeTexture9 *)t)->UnlockRect((D3DCUBEMAP_FACES)face, l); }
HRESULT D9_Cube_AddDirtyRect(void *t, DWORD face, const RECT *r) { return ((IDirect3DCubeTexture9 *)t)->AddDirtyRect((D3DCUBEMAP_FACES)face, r); }

static void CopyVolDesc(const D3DVOLUME_DESC &in, D8BridgeVolDesc &out)
{
    out.Format = (DWORD)in.Format; out.Type = (DWORD)in.Type; out.Usage = in.Usage;
    out.Pool = (DWORD)in.Pool; out.Size = in.Width * in.Height * in.Depth * 4;
    out.Width = in.Width; out.Height = in.Height; out.Depth = in.Depth;
}
HRESULT D9_Vol_GetDesc(void *v, D8BridgeVolDesc *d)
{
    D3DVOLUME_DESC d9 = {};
    HRESULT hr = ((IDirect3DVolume9 *)v)->GetDesc(&d9);
    if (SUCCEEDED(hr) && d) CopyVolDesc(d9, *d);
    return hr;
}
HRESULT D9_Vol_LockBox(void *v, D8BridgeLockedBox *lb, const void *box, DWORD f)
{
    D3DLOCKED_BOX b9 = {};
    HRESULT hr = ((IDirect3DVolume9 *)v)->LockBox(&b9, (const D3DBOX *)box, f);
    if (SUCCEEDED(hr) && lb) { lb->RowPitch = b9.RowPitch; lb->SlicePitch = b9.SlicePitch; lb->pBits = b9.pBits; }
    return hr;
}
HRESULT D9_Vol_UnlockBox(void *v) { return ((IDirect3DVolume9 *)v)->UnlockBox(); }
HRESULT D9_VolTex_GetLevelDesc(void *t, UINT l, D8BridgeVolDesc *d)
{
    D3DVOLUME_DESC d9 = {};
    HRESULT hr = ((IDirect3DVolumeTexture9 *)t)->GetLevelDesc(l, &d9);
    if (SUCCEEDED(hr) && d) CopyVolDesc(d9, *d);
    return hr;
}
HRESULT D9_VolTex_GetVolumeLevel(void *t, UINT l, void **out_v) { return ((IDirect3DVolumeTexture9 *)t)->GetVolumeLevel(l, (IDirect3DVolume9 **)out_v); }
HRESULT D9_VolTex_LockBox(void *t, UINT l, D8BridgeLockedBox *lb, const void *box, DWORD f)
{
    D3DLOCKED_BOX b9 = {};
    HRESULT hr = ((IDirect3DVolumeTexture9 *)t)->LockBox(l, &b9, (const D3DBOX *)box, f);
    if (SUCCEEDED(hr) && lb) { lb->RowPitch = b9.RowPitch; lb->SlicePitch = b9.SlicePitch; lb->pBits = b9.pBits; }
    return hr;
}
HRESULT D9_VolTex_UnlockBox(void *t, UINT l) { return ((IDirect3DVolumeTexture9 *)t)->UnlockBox(l); }
HRESULT D9_VolTex_AddDirtyBox(void *t, const void *box) { return ((IDirect3DVolumeTexture9 *)t)->AddDirtyBox((const D3DBOX *)box); }

HRESULT D9_VB_Lock(void *vb, UINT off, UINT sz, BYTE **ppb, DWORD f) { return ((IDirect3DVertexBuffer9 *)vb)->Lock(off, sz, (void **)ppb, f); }
HRESULT D9_VB_Unlock(void *vb) { return ((IDirect3DVertexBuffer9 *)vb)->Unlock(); }
HRESULT D9_VB_GetDesc(void *vb, D8BridgeVBDesc *d)
{
    D3DVERTEXBUFFER_DESC d9 = {};
    HRESULT hr = ((IDirect3DVertexBuffer9 *)vb)->GetDesc(&d9);
    if (SUCCEEDED(hr) && d) { d->Format = d9.Format; d->Type = d9.Type; d->Usage = d9.Usage; d->Pool = d9.Pool; d->Size = d9.Size; d->FVF = d9.FVF; }
    return hr;
}
HRESULT D9_IB_Lock(void *ib, UINT off, UINT sz, BYTE **ppb, DWORD f) { return ((IDirect3DIndexBuffer9 *)ib)->Lock(off, sz, (void **)ppb, f); }
HRESULT D9_IB_Unlock(void *ib) { return ((IDirect3DIndexBuffer9 *)ib)->Unlock(); }
HRESULT D9_IB_GetDesc(void *ib, D8BridgeIBDesc *d)
{
    D3DINDEXBUFFER_DESC d9 = {};
    HRESULT hr = ((IDirect3DIndexBuffer9 *)ib)->GetDesc(&d9);
    if (SUCCEEDED(hr) && d) { d->Format = d9.Format; d->Type = d9.Type; d->Usage = d9.Usage; d->Pool = d9.Pool; d->Size = d9.Size; }
    return hr;
}

HRESULT D9_SC_Present(void *sc, const RECT *s, const RECT *d, HWND h, const RGNDATA *rg) { return ((IDirect3DSwapChain9 *)sc)->Present(s, d, h, rg, 0); }
HRESULT D9_SC_GetBackBuffer(void *sc, UINT bb, DWORD type, void **out_s) { return ((IDirect3DSwapChain9 *)sc)->GetBackBuffer(bb, (D3DBACKBUFFER_TYPE)type, (IDirect3DSurface9 **)out_s); }
