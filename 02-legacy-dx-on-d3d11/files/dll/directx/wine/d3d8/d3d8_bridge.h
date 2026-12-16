/*
 * PROJECT:     LiberNT Direct3D 8
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Header-clean bridge between D3D8 COM interfaces and d3d9.dll
 * COPYRIGHT:   Copyright 2026 Earzu Chan <contact@earzuchan.me>
 */

#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>

struct D8BridgePP
{
    UINT BackBufferWidth;
    UINT BackBufferHeight;
    DWORD BackBufferFormat;
    UINT BackBufferCount;
    DWORD MultiSampleType;
    DWORD SwapEffect;
    HWND hDeviceWindow;
    BOOL Windowed;
    BOOL EnableAutoDepthStencil;
    DWORD AutoDepthStencilFormat;
    DWORD Flags;
    UINT FullScreen_RefreshRateInHz;
    UINT PresentationInterval;
};

struct D8BridgeMode
{
    UINT Width;
    UINT Height;
    UINT RefreshRate;
    DWORD Format;
};

struct D8BridgeLockedRect
{
    INT Pitch;
    void *pBits;
};

struct D8BridgeLockedBox
{
    INT RowPitch;
    INT SlicePitch;
    void *pBits;
};

struct D8BridgeSurfDesc
{
    DWORD Format;
    DWORD Type;
    DWORD Usage;
    DWORD Pool;
    UINT Size;
    DWORD MultiSampleType;
    UINT Width;
    UINT Height;
};

struct D8BridgeVolDesc
{
    DWORD Format;
    DWORD Type;
    DWORD Usage;
    DWORD Pool;
    UINT Size;
    UINT Width;
    UINT Height;
    UINT Depth;
};

struct D8BridgeVBDesc
{
    DWORD Format;
    DWORD Type;
    DWORD Usage;
    DWORD Pool;
    UINT Size;
    DWORD FVF;
};

struct D8BridgeIBDesc
{
    DWORD Format;
    DWORD Type;
    DWORD Usage;
    DWORD Pool;
    UINT Size;
};

/* Opaque D3D9 COM pointers (always addref/release via D9_Release). */
void *D9_CreateDirect3D9();
void D9_Release(void *unk);
void D9_AddRef(void *unk);

/* IDirect3D9 forwarding */
UINT D9_GetAdapterCount(void *d3d9);
HRESULT D9_GetAdapterIdentifier(void *d3d9, UINT adapter, DWORD flags, void *ident8, size_t ident8_size);
UINT D9_GetAdapterModeCount(void *d3d9, UINT adapter, DWORD fmt);
HRESULT D9_EnumAdapterModes(void *d3d9, UINT adapter, DWORD fmt, UINT mode, D8BridgeMode *out);
HRESULT D9_GetAdapterDisplayMode(void *d3d9, UINT adapter, D8BridgeMode *out);
HRESULT D9_CheckDeviceType(void *d3d9, UINT a, DWORD dt, DWORD af, DWORD bf, BOOL win);
HRESULT D9_CheckDeviceFormat(void *d3d9, UINT a, DWORD dt, DWORD af, DWORD u, DWORD rt, DWORD cf);
HRESULT D9_CheckDeviceMultiSampleType(void *d3d9, UINT a, DWORD dt, DWORD sf, BOOL win, DWORD ms);
HRESULT D9_CheckDepthStencilMatch(void *d3d9, UINT a, DWORD dt, DWORD af, DWORD rtf, DWORD dsf);
HRESULT D9_GetDeviceCaps8(void *d3d9, UINT a, DWORD dt, void *caps8, size_t caps8_size);
HMONITOR D9_GetAdapterMonitor(void *d3d9, UINT a);
HRESULT D9_CreateDevice(void *d3d9, UINT a, DWORD dt, HWND hwnd, DWORD flags, D8BridgePP *pp, void **out_dev);

/* IDirect3DDevice9 forwarding */
HRESULT D9_Dev_TestCooperativeLevel(void *dev);
UINT D9_Dev_GetAvailableTextureMem(void *dev);
HRESULT D9_Dev_EvictManagedResources(void *dev);
HRESULT D9_Dev_GetDeviceCaps8(void *dev, void *caps8, size_t caps8_size);
HRESULT D9_Dev_GetDisplayMode(void *dev, D8BridgeMode *m);
HRESULT D9_Dev_GetCreationParameters(void *dev, void *p);
HRESULT D9_Dev_SetCursorProperties(void *dev, UINT x, UINT y, void *surf);
void D9_Dev_SetCursorPosition(void *dev, int x, int y, DWORD f);
BOOL D9_Dev_ShowCursor(void *dev, BOOL b);
HRESULT D9_Dev_CreateAdditionalSwapChain(void *dev, D8BridgePP *pp, void **out_sc);
HRESULT D9_Dev_Reset(void *dev, D8BridgePP *pp);
HRESULT D9_Dev_Present(void *dev, const RECT *s, const RECT *d, HWND h, const RGNDATA *rg);
HRESULT D9_Dev_GetBackBuffer(void *dev, UINT bb, DWORD type, void **out_surf);
HRESULT D9_Dev_GetRasterStatus(void *dev, void *rs);
void D9_Dev_SetGammaRamp(void *dev, DWORD f, const void *ramp);
void D9_Dev_GetGammaRamp(void *dev, void *ramp);
HRESULT D9_Dev_CreateTexture(void *dev, UINT w, UINT h, UINT lv, DWORD u, DWORD f, DWORD p, void **out);
HRESULT D9_Dev_CreateVolumeTexture(void *dev, UINT w, UINT h, UINT d, UINT lv, DWORD u, DWORD f, DWORD p, void **out);
HRESULT D9_Dev_CreateCubeTexture(void *dev, UINT e, UINT lv, DWORD u, DWORD f, DWORD p, void **out);
HRESULT D9_Dev_CreateVertexBuffer(void *dev, UINT len, DWORD u, DWORD fvf, DWORD p, void **out);
HRESULT D9_Dev_CreateIndexBuffer(void *dev, UINT len, DWORD u, DWORD f, DWORD p, void **out);
HRESULT D9_Dev_CreateRenderTarget(void *dev, UINT w, UINT h, DWORD f, DWORD ms, BOOL lockable, void **out);
HRESULT D9_Dev_CreateDepthStencilSurface(void *dev, UINT w, UINT h, DWORD f, DWORD ms, void **out);
HRESULT D9_Dev_CreateImageSurface(void *dev, UINT w, UINT h, DWORD f, void **out);
HRESULT D9_Dev_CopyRects(void *dev, void *src, const RECT *rects, UINT count, void *dst, const POINT *pts);
HRESULT D9_Dev_UpdateTexture(void *dev, void *src, void *dst);
HRESULT D9_Dev_GetFrontBuffer(void *dev, void *dst);
HRESULT D9_Dev_SetRenderTarget(void *dev, void *rt, void *ds);
HRESULT D9_Dev_GetRenderTarget(void *dev, void **rt);
HRESULT D9_Dev_GetDepthStencilSurface(void *dev, void **ds);
HRESULT D9_Dev_BeginScene(void *dev);
HRESULT D9_Dev_EndScene(void *dev);
HRESULT D9_Dev_Clear(void *dev, DWORD count, const void *rects, DWORD flags, DWORD color, float z, DWORD stencil);
HRESULT D9_Dev_SetTransform(void *dev, DWORD state, const void *mat);
HRESULT D9_Dev_GetTransform(void *dev, DWORD state, void *mat);
HRESULT D9_Dev_MultiplyTransform(void *dev, DWORD state, const void *mat);
HRESULT D9_Dev_SetViewport(void *dev, const void *vp);
HRESULT D9_Dev_GetViewport(void *dev, void *vp);
HRESULT D9_Dev_SetMaterial(void *dev, const void *mat);
HRESULT D9_Dev_GetMaterial(void *dev, void *mat);
HRESULT D9_Dev_SetLight(void *dev, DWORD idx, const void *l);
HRESULT D9_Dev_GetLight(void *dev, DWORD idx, void *l);
HRESULT D9_Dev_LightEnable(void *dev, DWORD idx, BOOL en);
HRESULT D9_Dev_GetLightEnable(void *dev, DWORD idx, BOOL *en);
HRESULT D9_Dev_SetClipPlane(void *dev, DWORD idx, const float *p);
HRESULT D9_Dev_GetClipPlane(void *dev, DWORD idx, float *p);
HRESULT D9_Dev_SetRenderState(void *dev, DWORD state, DWORD val);
HRESULT D9_Dev_GetRenderState(void *dev, DWORD state, DWORD *val);
HRESULT D9_Dev_BeginStateBlock(void *dev);
HRESULT D9_Dev_EndStateBlock(void *dev, void **out_sb);
HRESULT D9_Dev_CreateStateBlock(void *dev, DWORD type, void **out_sb);
HRESULT D9_SB_Apply(void *sb);
HRESULT D9_SB_Capture(void *sb);
HRESULT D9_Dev_SetTexture(void *dev, DWORD stage, void *tex);
HRESULT D9_Dev_SetTextureStageState(void *dev, DWORD stage, DWORD type, DWORD val);
HRESULT D9_Dev_GetTextureStageState(void *dev, DWORD stage, DWORD type, DWORD *val);
HRESULT D9_Dev_ValidateDevice(void *dev, DWORD *passes);
HRESULT D9_Dev_DrawPrimitive(void *dev, DWORD pt, UINT sv, UINT pc);
HRESULT D9_Dev_DrawIndexedPrimitive(void *dev, DWORD pt, INT base_v, UINT min_v, UINT num_v, UINT start_i, UINT pc);
HRESULT D9_Dev_DrawPrimitiveUP(void *dev, DWORD pt, UINT pc, const void *data, UINT stride);
HRESULT D9_Dev_DrawIndexedPrimitiveUP(void *dev, DWORD pt, UINT min_v, UINT num_v, UINT pc, const void *idx, DWORD idx_fmt, const void *data, UINT stride);
HRESULT D9_Dev_SetFVF(void *dev, DWORD fvf);
HRESULT D9_Dev_CreateVertexShader8(void *dev, const DWORD *decl8, const DWORD *func, void **out_vdecl, void **out_vs);
HRESULT D9_Dev_SetVertexDeclAndShader(void *dev, void *vdecl, void *vs);
HRESULT D9_Dev_SetVertexShaderConstantF(void *dev, UINT reg, const float *data, UINT count);
HRESULT D9_Dev_GetVertexShaderConstantF(void *dev, UINT reg, float *data, UINT count);
HRESULT D9_Dev_CreatePixelShader(void *dev, const DWORD *func, void **out_ps);
HRESULT D9_Dev_SetPixelShader(void *dev, void *ps);
HRESULT D9_Dev_SetPixelShaderConstantF(void *dev, UINT reg, const float *data, UINT count);
HRESULT D9_Dev_GetPixelShaderConstantF(void *dev, UINT reg, float *data, UINT count);
HRESULT D9_Dev_SetStreamSource(void *dev, UINT stream, void *vb, UINT stride);
HRESULT D9_Dev_SetIndices(void *dev, void *ib);

/* Resource forwarding */
HRESULT D9_Res_SetPrivateData(void *res, REFGUID g, const void *d, DWORD s, DWORD f);
HRESULT D9_Res_GetPrivateData(void *res, REFGUID g, void *d, DWORD *s);
HRESULT D9_Res_FreePrivateData(void *res, REFGUID g);
DWORD D9_Res_SetPriority(void *res, DWORD p);
DWORD D9_Res_GetPriority(void *res);
void D9_Res_PreLoad(void *res);
DWORD D9_Res_GetType(void *res);

HRESULT D9_Surf_GetDesc(void *s, D8BridgeSurfDesc *d);
HRESULT D9_Surf_LockRect(void *s, D8BridgeLockedRect *lr, const RECT *r, DWORD f);
HRESULT D9_Surf_UnlockRect(void *s);

HRESULT D9_Tex_SetLOD(void *t, DWORD l, DWORD *old);
DWORD D9_Tex_GetLOD(void *t);
DWORD D9_Tex_GetLevelCount(void *t);
HRESULT D9_Tex2D_GetLevelDesc(void *t, UINT l, D8BridgeSurfDesc *d);
HRESULT D9_Tex2D_GetSurfaceLevel(void *t, UINT l, void **out_s);
HRESULT D9_Tex2D_LockRect(void *t, UINT l, D8BridgeLockedRect *lr, const RECT *r, DWORD f);
HRESULT D9_Tex2D_UnlockRect(void *t, UINT l);
HRESULT D9_Tex2D_AddDirtyRect(void *t, const RECT *r);

HRESULT D9_Cube_GetLevelDesc(void *t, UINT l, D8BridgeSurfDesc *d);
HRESULT D9_Cube_GetSurface(void *t, DWORD face, UINT l, void **out_s);
HRESULT D9_Cube_LockRect(void *t, DWORD face, UINT l, D8BridgeLockedRect *lr, const RECT *r, DWORD f);
HRESULT D9_Cube_UnlockRect(void *t, DWORD face, UINT l);
HRESULT D9_Cube_AddDirtyRect(void *t, DWORD face, const RECT *r);

HRESULT D9_Vol_GetDesc(void *v, D8BridgeVolDesc *d);
HRESULT D9_Vol_LockBox(void *v, D8BridgeLockedBox *lb, const void *box, DWORD f);
HRESULT D9_Vol_UnlockBox(void *v);
HRESULT D9_VolTex_GetLevelDesc(void *t, UINT l, D8BridgeVolDesc *d);
HRESULT D9_VolTex_GetVolumeLevel(void *t, UINT l, void **out_v);
HRESULT D9_VolTex_LockBox(void *t, UINT l, D8BridgeLockedBox *lb, const void *box, DWORD f);
HRESULT D9_VolTex_UnlockBox(void *t, UINT l);
HRESULT D9_VolTex_AddDirtyBox(void *t, const void *box);

HRESULT D9_VB_Lock(void *vb, UINT off, UINT sz, BYTE **ppb, DWORD f);
HRESULT D9_VB_Unlock(void *vb);
HRESULT D9_VB_GetDesc(void *vb, D8BridgeVBDesc *d);
HRESULT D9_IB_Lock(void *ib, UINT off, UINT sz, BYTE **ppb, DWORD f);
HRESULT D9_IB_Unlock(void *ib);
HRESULT D9_IB_GetDesc(void *ib, D8BridgeIBDesc *d);

HRESULT D9_SC_Present(void *sc, const RECT *s, const RECT *d, HWND h, const RGNDATA *rg);
HRESULT D9_SC_GetBackBuffer(void *sc, UINT bb, DWORD type, void **out_s);
