/*
 * PROJECT:     LiberNT DirectDraw
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Lightweight 2D DirectDraw runtime on D3D11 and DXGI
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <ddraw.h>
#include <d3d.h>
#include <d3d11.h>
#include <dxgi.h>
#include <d3dkmthk.h>
#include <d3dcompiler.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <new>
#include <vector>

extern LONG g_ddraw_module_refs;

static inline bool DDrawIsNullIid(REFIID riid)
{
    /* A caller can pass NULL here, and the compiler drops a plain test of a reference's address */
    const IID *volatile address = &riid;
    return address == NULL;
}

class DDrawInstance;
class D7Engine;
struct D7SurfaceGpu;
class DDrawSurface;
class DDrawClipper;
class DDrawPalette;
class LegacyDevice;

enum DDrawFace
{
    DDRAW_FACE_V1,
    DDRAW_FACE_V2,
    DDRAW_FACE_V3,
    DDRAW_FACE_V4,
    DDRAW_FACE_V7,
    DDRAW_FACE_GAMMA,
    DDRAW_FACE_COUNT,
    DDRAW_FACE_NONE = DDRAW_FACE_COUNT,
};

class DDrawFaceRefs
{
public:
    ULONG Add(DDrawFace face, bool *first)
    {
        *first = InterlockedIncrement(&m_total) == 1;
        return (ULONG)InterlockedIncrement(&m_face[face]);
    }
    ULONG Drop(DDrawFace face, bool *last)
    {
        *last = false;
        LONG now = ReadAcquire(&m_face[face]);
        for (;;)
        {
            if (now <= 0) return 0;
            LONG seen = InterlockedCompareExchange(&m_face[face], now - 1, now);
            if (seen == now) break;
            now = seen;
        }
        *last = InterlockedDecrement(&m_total) == 0;
        return (ULONG)(now - 1);
    }

private:
    LONG m_total = 0;
    LONG m_face[DDRAW_FACE_COUNT] = {};
};

void LegacyDestroyAggregated(LegacyDevice *device);
HRESULT LegacyCreateAggregated(DDrawSurface *surface, REFIID riid, LegacyDevice **device, LPVOID *out);
void LegacyFreeHandle(DWORD handle);

struct DDrawAttachment
{
    DDrawSurface *surface;
    IUnknown *face;
};

struct DDrawPrivateDataEntry
{
    GUID guid;
    void *data;
    DWORD size;
    DWORD flags;
};

class DDrawPrivateDataStore
{
public:
    DDrawPrivateDataStore() : m_items(NULL), m_count(0), m_cap(0) {}
    ~DDrawPrivateDataStore() { Clear(); }
    void Clear();
    HRESULT Set(REFGUID guid, const void *data, DWORD size, DWORD flags);
    HRESULT Get(REFGUID guid, void *data, DWORD *size);
    HRESULT Free(REFGUID guid);

private:
    DDrawPrivateDataEntry *m_items;
    UINT m_count;
    UINT m_cap;
};

class DDrawClipper final : public IDirectDrawClipper
{
public:
    DDrawClipper();
    ~DDrawClipper();

    STDMETHOD(QueryInterface)(REFIID riid, LPVOID *ppv) override;
    STDMETHOD_(ULONG, AddRef)() override;
    STDMETHOD_(ULONG, Release)() override;
    STDMETHOD(GetClipList)(LPRECT lpRect, LPRGNDATA lpClipList, LPDWORD lpdwSize) override;
    STDMETHOD(GetHWnd)(HWND *lphWnd) override;
    STDMETHOD(Initialize)(LPDIRECTDRAW lpDD, DWORD dwFlags) override;
    STDMETHOD(IsClipListChanged)(BOOL *lpbChanged) override;
    STDMETHOD(SetClipList)(LPRGNDATA lpClipList, DWORD dwFlags) override;
    STDMETHOD(SetHWnd)(DWORD dwFlags, HWND hWnd) override;

    HWND GetBoundHWnd() const { return m_hwnd; }
    HRESULT ClipRects(const RECT &bounds, std::vector<RECT> *rects) const;

private:
    HRESULT CopyRegion(HRGN *out) const;

    bool IsLive() const;

    void *m_vtable;
    LONG m_ref;
    bool m_initialized;
    HWND m_hwnd;
    HRGN m_rgn;
};

class DDrawPalette final : public IDirectDrawPalette
{
public:
    DDrawPalette();
    ~DDrawPalette();

    HRESULT Init(DWORD caps, const PALETTEENTRY *entries);
    void HoldOwner(DDrawInstance *owner, DDrawFace face);
    void AttachTo(DDrawSurface *surface);
    void DetachFrom(DDrawSurface *surface);

    STDMETHOD(QueryInterface)(REFIID riid, LPVOID *ppv) override;
    STDMETHOD_(ULONG, AddRef)() override;
    STDMETHOD_(ULONG, Release)() override;
    STDMETHOD(GetCaps)(LPDWORD lpdwCaps) override;
    STDMETHOD(GetEntries)(DWORD dwFlags, DWORD dwBase, DWORD dwNumEntries, LPPALETTEENTRY lpEntries) override;
    STDMETHOD(Initialize)(LPDIRECTDRAW lpDD, DWORD dwFlags, LPPALETTEENTRY lpDDColorTable) override;
    STDMETHOD(SetEntries)(DWORD dwFlags, DWORD dwStartingEntry, DWORD dwCount, LPPALETTEENTRY lpEntries) override;

    const PALETTEENTRY *Entries() const { return m_entries; }
    DWORD Caps() const { return m_caps; }
    UINT EntryCount() const { return m_count; }
    UINT Generation() const { return m_generation; }

private:
    void FixEnds();

    LONG m_ref;
    bool m_initialized;
    DWORD m_caps;
    DDrawInstance *m_owner = NULL;
    DDrawFace m_owner_face = DDRAW_FACE_NONE;
    UINT m_count;
    UINT m_generation;
    PALETTEENTRY m_entries[256];
    std::vector<DDrawSurface *> m_users;
};

bool DDrawFindScreenMode(DWORD w, DWORD h, DWORD *screen_w, DWORD *screen_h);

class DDrawPresenter
{
public:
    DDrawPresenter();
    ~DDrawPresenter();

    void ReleaseAll();
    bool EnsureDevice(IDXGIAdapter1 *adapter);
    bool PresentSurface(HWND hwnd,
                        const uint8_t *pixels,
                        UINT width,
                        UINT height,
                        UINT pitch,
                        const DDPIXELFORMAT &pf,
                        const DDrawPalette *palette,
                        const RECT *src_rect,
                        const RECT *dst_client_rect);

private:
    bool CompileShaders();
    bool EnsureSwapChain(HWND hwnd, UINT width, UINT height);
    bool EnsureUploadTexture(UINT width, UINT height, bool indexed8);
    void UpdatePaletteLUT(const DDrawPalette *palette);

    ID3D11Device *m_device;
    ID3D11DeviceContext *m_ctx;
    IDXGISwapChain *m_swapchain;
    ID3D11RenderTargetView *m_rtv;
    HWND m_swap_hwnd;
    UINT m_swap_w;
    UINT m_swap_h;

    ID3D11VertexShader *m_vs;
    ID3D11PixelShader *m_ps_bgra;
    ID3D11PixelShader *m_ps_pal8;
    ID3D11SamplerState *m_sampler;
    ID3D11Buffer *m_cb;

    ID3D11Texture2D *m_upload_tex;
    ID3D11ShaderResourceView *m_upload_srv;
    UINT m_tex_w;
    UINT m_tex_h;
    bool m_tex_indexed;

    ID3D11Texture1D *m_pal_tex;
    ID3D11ShaderResourceView *m_pal_srv;
    UINT m_pal_gen;
    const DDrawPalette *m_pal_ptr;

    uint8_t *m_convert_buf;
    size_t m_convert_cap;
};

void DDrawFillPixelFormat(DDPIXELFORMAT *pf, DWORD bpp);
bool DDrawIsDesc(const DDSURFACEDESC2 *desc);
void DDrawReturnDesc(const DDSURFACEDESC2 &from, DDSURFACEDESC2 *to);
UINT DDrawBlockBytes(const DDPIXELFORMAT &pf);
UINT DDrawRowBytes(const DDPIXELFORMAT &pf, UINT width);
static inline UINT DDrawRowCount(const DDPIXELFORMAT &pf, UINT height)
{
    return DDrawBlockBytes(pf) ? (height + 3) / 4 : height;
}
void DDrawDecodeBlock(DWORD fourcc, const uint8_t *block, DWORD out[16]);
void DDrawEncodeBlock(DWORD fourcc, const DWORD texels[16], uint8_t *block);
void DDrawDesc1ToDesc2(const DDSURFACEDESC *src, DDSURFACEDESC2 *dst);
void DDrawDesc2ToDesc1(const DDSURFACEDESC2 *src, DDSURFACEDESC *dst);
DWORD DDrawPixelToBGRA(DWORD raw, const DDPIXELFORMAT &pf, const DDrawPalette *pal);
DWORD DDrawBGRAToPixel(DWORD bgra, const DDPIXELFORMAT &pf);

void DDrawChargeVideoMemory(LONG bytes);
HRESULT DDrawSurfaceFromDC(HDC hdc, LPDIRECTDRAWSURFACE *surface, HDC *device);
void DDrawRegisterSurfaceDC(HDC hdc, DDrawSurface *surface);
void DDrawUnregisterSurfaceDC(HDC hdc);
DDrawSurface *DDrawLookupSurfaceByDC(HDC hdc);

bool DDrawSameFormat(const DDPIXELFORMAT &a, const DDPIXELFORMAT &b);

class DDrawSurface
{
public:
    DDrawSurface(DDrawInstance *owner, const DDSURFACEDESC2 &desc, DDrawFace version, DDrawSurface *root);
    ~DDrawSurface();

    bool AllocateBuffer();

    ULONG AddRefCore();
    ULONG ReleaseCore();
    ULONG AddRefFace(DDrawFace face);
    ULONG ReleaseFace(DDrawFace face);
    IUnknown *Face(DDrawFace face);
    DDrawFace Version() const { return m_version; }
    DDrawInstance *Owner() const { return m_owner; }
    bool IsImplicit() const { return m_implicit; }
    DWORD &TextureHandle() { return m_texture_handle; }
    HRESULT QueryInterfaceCore(REFIID riid, LPVOID *ppv);

    IDirectDrawSurface *AsV1() { return &m_v1; }
    IDirectDrawSurface2 *AsV2() { return &m_v2; }
    IDirectDrawSurface3 *AsV3() { return &m_v3; }
    IDirectDrawSurface4 *AsV4() { return &m_v4; }
    IDirectDrawSurface7 *AsV7() { return &m_v7; }
    IDirect3DTexture *AsTexture1() { return &m_texture1; }
    IDirect3DTexture2 *AsTexture2() { return &m_texture2; }

    static DDrawSurface *FromIUnknown(IUnknown *unk);

    IUnknown *Publish(DDrawFace face);
    HRESULT AttachChild(DDrawSurface *child);
    void LinkFlip(DDrawSurface *other, IUnknown *face = NULL);
    DDrawSurface *FindAttached(const DDSCAPS2 *caps) const;
    HRESULT AddAttachedSurfaceCore(IUnknown *face, DDrawFace through);
    HRESULT DeleteAttachedSurfaceCore(DWORD flags, IUnknown *face);
    HRESULT GetAttachedSurfaceCore(const DDSCAPS2 *caps, DDrawSurface **out, DDrawFace face);
    HRESULT EnumAttachedSurfacesCore(void *ctx, void *cb, int ver);
    HDC DeviceDC();
    HRESULT BltOldCore(LPRECT dst_rect, DDrawSurface *src, LPRECT src_rect, DWORD flags, LPDDBLTFX fx);
    HRESULT BltCore(LPRECT dst_rect, DDrawSurface *src, LPRECT src_rect, DWORD flags, LPDDBLTFX fx);
    HRESULT BltFastCore(DWORD x, DWORD y, DDrawSurface *src, LPRECT src_rect, DWORD trans);
    HRESULT FlipCore(DDrawSurface *override_target, DWORD flags);
    HRESULT GetCapsCore(DDSCAPS2 *caps);
    HRESULT GetClipperCore(LPDIRECTDRAWCLIPPER *out);
    HRESULT SetClipperCore(LPDIRECTDRAWCLIPPER clipper);
    HRESULT GetColorKeyCore(DWORD flags, LPDDCOLORKEY out);
    HRESULT SetColorKeyCore(DWORD flags, LPDDCOLORKEY ck);
    HRESULT GetDCCore(HDC *out);
    HRESULT ReleaseDCCore(HDC hdc);
    HRESULT GetPaletteCore(LPDIRECTDRAWPALETTE *out);
    HRESULT SetPaletteCore(LPDIRECTDRAWPALETTE pal);
    void PaletteChanged();
    HRESULT GetPixelFormatCore(LPDDPIXELFORMAT out);
    HRESULT GetSurfaceDescCore(DDSURFACEDESC2 *out);
    HRESULT LockCore(LPRECT rect, DDSURFACEDESC2 *desc, DWORD flags, HANDLE evt);
    HRESULT UnlockCore(const RECT *rect);
    HRESULT RestoreCore();
    bool HoldsRect(const RECT &rect, bool clipped) const;
    HRESULT CopyBlocks(const RECT &to, const DDrawSurface *src, const RECT &from);
    bool IsOrphan() const { return m_implicit && !m_flip_head && (!m_attached_to || m_attached_to->IsOrphan()); }
    DDrawSurface *NextLevel() const;
    DDrawSurface *CubeFace(UINT face);
    bool CanBeLost() const { return !(m_desc.ddsCaps.dwCaps & DDSCAPS_SYSTEMMEMORY); }
    bool IsLost();
    void Lose() { m_lost = CanBeLost(); }
    void ForgetPalette() { m_palette = NULL; }
    HRESULT GetDDInterfaceCore(LPVOID *out);
    HRESULT SetSurfaceDescCore(const DDSURFACEDESC2 *desc, DWORD flags);

    void PresentPrimary();
    bool IsWindowedPrimary() const;
    bool SkipsUntouched() const;
    void MarkUntouched(const RECT &rect);
    void ReadScreen(const RECT &rect);
    void DrawToDC(HDC dc, POINT origin, const RECT &rect, bool written_only);
    void ShowOnScreen(const std::vector<RECT> &parts, bool written_only);
    HRESULT CreateMemoryDC(HDC *dc, HBITMAP *bitmap);
    bool GpuBlt(const RECT &to, DDrawSurface *src, const RECT &from, const std::vector<RECT> &parts, DWORD flags,
                const DDBLTFX *fx);
    void SwapStorage(DDrawSurface *other);
    bool IsPrimary() const { return (m_desc.ddsCaps.dwCaps & DDSCAPS_PRIMARYSURFACE) != 0; }
    const DDSURFACEDESC2 &Desc() const { return m_desc; }
    uint8_t *Pixels() const { return m_pixels; }
    UINT Pitch() const { return m_pitch; }
    DDrawPalette *Palette() const { return m_palette; }
    void SetMipMapCount(DWORD count) { m_desc.dwMipMapCount = count; m_desc.dwFlags |= DDSD_MIPMAPCOUNT; }
    UINT Uniqueness() const { return m_uniqueness; }
    D7SurfaceGpu *Gpu();
    HRESULT SyncToCpu();
    void DepthWritten();
    HRESULT CopyDepth(const RECT &to, DDrawSurface *src, const RECT &from);
    HRESULT DepthFill(DWORD value, const RECT *rect);
    HRESULT DepthBlt(const RECT *dst_rect, DDrawSurface *src, const RECT *src_rect);
    void CopyColorKeys(const DDSURFACEDESC2 &from, DWORD which);

private:
    void ReleaseGpu();
    HRESULT Attach(DDrawSurface *child, IUnknown *face);
    void DropAttachment(UINT index);
    void UpdateFlipCaps();
    void LeaveFlip();
    void UnlinkFlip(DDrawSurface *other);
    bool HoldsOwner() const { return !m_implicit && (m_version == DDRAW_FACE_V4 || m_version == DDRAW_FACE_V7); }

    class V1 final : public IDirectDrawSurface
    {
    public:
        DDrawSurface *p;
        STDMETHOD(QueryInterface)(REFIID r, LPVOID *o) override { return p->QueryInterfaceCore(r, o); }
        STDMETHOD_(ULONG, AddRef)() override { return p->AddRefFace(DDRAW_FACE_V1); }
        STDMETHOD_(ULONG, Release)() override { return p->ReleaseFace(DDRAW_FACE_V1); }
        STDMETHOD(AddAttachedSurface)(LPDIRECTDRAWSURFACE s) override;
        STDMETHOD(AddOverlayDirtyRect)(LPRECT) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(Blt)(LPRECT d, LPDIRECTDRAWSURFACE s, LPRECT sr, DWORD f, LPDDBLTFX fx) override;
        STDMETHOD(BltBatch)(LPDDBLTBATCH, DWORD, DWORD) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(BltFast)(DWORD x, DWORD y, LPDIRECTDRAWSURFACE s, LPRECT sr, DWORD t) override;
        STDMETHOD(DeleteAttachedSurface)(DWORD f, LPDIRECTDRAWSURFACE s) override;
        STDMETHOD(EnumAttachedSurfaces)(LPVOID ctx, LPDDENUMSURFACESCALLBACK cb) override { return p->EnumAttachedSurfacesCore(ctx, (void *)cb, 1); }
        STDMETHOD(EnumOverlayZOrders)(DWORD, LPVOID, LPDDENUMSURFACESCALLBACK) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(Flip)(LPDIRECTDRAWSURFACE s, DWORD f) override;
        STDMETHOD(GetAttachedSurface)(LPDDSCAPS c, LPDIRECTDRAWSURFACE *o) override;
        STDMETHOD(GetBltStatus)(DWORD) override { return DD_OK; }
        STDMETHOD(GetCaps)(LPDDSCAPS c) override;
        STDMETHOD(GetClipper)(LPDIRECTDRAWCLIPPER *o) override { return p->GetClipperCore(o); }
        STDMETHOD(GetColorKey)(DWORD f, LPDDCOLORKEY o) override { return p->GetColorKeyCore(f, o); }
        STDMETHOD(GetDC)(HDC *o) override { return p->GetDCCore(o); }
        STDMETHOD(GetFlipStatus)(DWORD) override { return DD_OK; }
        STDMETHOD(GetOverlayPosition)(LPLONG, LPLONG) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(GetPalette)(LPDIRECTDRAWPALETTE *o) override { return p->GetPaletteCore(o); }
        STDMETHOD(GetPixelFormat)(LPDDPIXELFORMAT o) override { return p->GetPixelFormatCore(o); }
        STDMETHOD(GetSurfaceDesc)(LPDDSURFACEDESC o) override;
        STDMETHOD(Initialize)(LPDIRECTDRAW, LPDDSURFACEDESC) override { return DDERR_ALREADYINITIALIZED; }
        STDMETHOD(IsLost)() override { return p->IsLost() ? DDERR_SURFACELOST : DD_OK; }
        STDMETHOD(Lock)(LPRECT r, LPDDSURFACEDESC d, DWORD f, HANDLE e) override;
        STDMETHOD(ReleaseDC)(HDC h) override { return p->ReleaseDCCore(h); }
        STDMETHOD(Restore)() override { return p->RestoreCore(); }
        STDMETHOD(SetClipper)(LPDIRECTDRAWCLIPPER c) override { return p->SetClipperCore(c); }
        STDMETHOD(SetColorKey)(DWORD f, LPDDCOLORKEY c) override { return p->SetColorKeyCore(f, c); }
        STDMETHOD(SetOverlayPosition)(LONG, LONG) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(SetPalette)(LPDIRECTDRAWPALETTE pal) override { return p->SetPaletteCore(pal); }
        STDMETHOD(Unlock)(LPVOID) override { return p->UnlockCore(NULL); }
        STDMETHOD(UpdateOverlay)(LPRECT, LPDIRECTDRAWSURFACE, LPRECT, DWORD, LPDDOVERLAYFX) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(UpdateOverlayDisplay)(DWORD) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(UpdateOverlayZOrder)(DWORD, LPDIRECTDRAWSURFACE) override { return DDERR_UNSUPPORTED; }
    };

    class V2 final : public IDirectDrawSurface2
    {
    public:
        DDrawSurface *p;
        STDMETHOD(QueryInterface)(REFIID r, LPVOID *o) override { return p->QueryInterfaceCore(r, o); }
        STDMETHOD_(ULONG, AddRef)() override { return p->AddRefFace(DDRAW_FACE_V2); }
        STDMETHOD_(ULONG, Release)() override { return p->ReleaseFace(DDRAW_FACE_V2); }
        STDMETHOD(AddAttachedSurface)(LPDIRECTDRAWSURFACE2 s) override;
        STDMETHOD(AddOverlayDirtyRect)(LPRECT) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(Blt)(LPRECT d, LPDIRECTDRAWSURFACE2 s, LPRECT sr, DWORD f, LPDDBLTFX fx) override;
        STDMETHOD(BltBatch)(LPDDBLTBATCH, DWORD, DWORD) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(BltFast)(DWORD x, DWORD y, LPDIRECTDRAWSURFACE2 s, LPRECT sr, DWORD t) override;
        STDMETHOD(DeleteAttachedSurface)(DWORD f, LPDIRECTDRAWSURFACE2 s) override;
        STDMETHOD(EnumAttachedSurfaces)(LPVOID ctx, LPDDENUMSURFACESCALLBACK cb) override { return p->EnumAttachedSurfacesCore(ctx, (void *)cb, 2); }
        STDMETHOD(EnumOverlayZOrders)(DWORD, LPVOID, LPDDENUMSURFACESCALLBACK) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(Flip)(LPDIRECTDRAWSURFACE2 s, DWORD f) override;
        STDMETHOD(GetAttachedSurface)(LPDDSCAPS c, LPDIRECTDRAWSURFACE2 *o) override;
        STDMETHOD(GetBltStatus)(DWORD) override { return DD_OK; }
        STDMETHOD(GetCaps)(LPDDSCAPS c) override;
        STDMETHOD(GetClipper)(LPDIRECTDRAWCLIPPER *o) override { return p->GetClipperCore(o); }
        STDMETHOD(GetColorKey)(DWORD f, LPDDCOLORKEY o) override { return p->GetColorKeyCore(f, o); }
        STDMETHOD(GetDC)(HDC *o) override { return p->GetDCCore(o); }
        STDMETHOD(GetFlipStatus)(DWORD) override { return DD_OK; }
        STDMETHOD(GetOverlayPosition)(LPLONG, LPLONG) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(GetPalette)(LPDIRECTDRAWPALETTE *o) override { return p->GetPaletteCore(o); }
        STDMETHOD(GetPixelFormat)(LPDDPIXELFORMAT o) override { return p->GetPixelFormatCore(o); }
        STDMETHOD(GetSurfaceDesc)(LPDDSURFACEDESC o) override;
        STDMETHOD(Initialize)(LPDIRECTDRAW, LPDDSURFACEDESC) override { return DDERR_ALREADYINITIALIZED; }
        STDMETHOD(IsLost)() override { return p->IsLost() ? DDERR_SURFACELOST : DD_OK; }
        STDMETHOD(Lock)(LPRECT r, LPDDSURFACEDESC d, DWORD f, HANDLE e) override;
        STDMETHOD(ReleaseDC)(HDC h) override { return p->ReleaseDCCore(h); }
        STDMETHOD(Restore)() override { return p->RestoreCore(); }
        STDMETHOD(SetClipper)(LPDIRECTDRAWCLIPPER c) override { return p->SetClipperCore(c); }
        STDMETHOD(SetColorKey)(DWORD f, LPDDCOLORKEY c) override { return p->SetColorKeyCore(f, c); }
        STDMETHOD(SetOverlayPosition)(LONG, LONG) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(SetPalette)(LPDIRECTDRAWPALETTE pal) override { return p->SetPaletteCore(pal); }
        STDMETHOD(Unlock)(LPVOID) override { return p->UnlockCore(NULL); }
        STDMETHOD(UpdateOverlay)(LPRECT, LPDIRECTDRAWSURFACE2, LPRECT, DWORD, LPDDOVERLAYFX) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(UpdateOverlayDisplay)(DWORD) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(UpdateOverlayZOrder)(DWORD, LPDIRECTDRAWSURFACE2) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(GetDDInterface)(LPVOID *o) override { return p->GetDDInterfaceCore(o); }
        STDMETHOD(PageLock)(DWORD) override { return DD_OK; }
        STDMETHOD(PageUnlock)(DWORD) override { return DD_OK; }
    };

    class V3 final : public IDirectDrawSurface3
    {
    public:
        DDrawSurface *p;
        STDMETHOD(QueryInterface)(REFIID r, LPVOID *o) override { return p->QueryInterfaceCore(r, o); }
        STDMETHOD_(ULONG, AddRef)() override { return p->AddRefFace(DDRAW_FACE_V3); }
        STDMETHOD_(ULONG, Release)() override { return p->ReleaseFace(DDRAW_FACE_V3); }
        STDMETHOD(AddAttachedSurface)(LPDIRECTDRAWSURFACE3 s) override;
        STDMETHOD(AddOverlayDirtyRect)(LPRECT) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(Blt)(LPRECT d, LPDIRECTDRAWSURFACE3 s, LPRECT sr, DWORD f, LPDDBLTFX fx) override;
        STDMETHOD(BltBatch)(LPDDBLTBATCH, DWORD, DWORD) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(BltFast)(DWORD x, DWORD y, LPDIRECTDRAWSURFACE3 s, LPRECT sr, DWORD t) override;
        STDMETHOD(DeleteAttachedSurface)(DWORD f, LPDIRECTDRAWSURFACE3 s) override;
        STDMETHOD(EnumAttachedSurfaces)(LPVOID ctx, LPDDENUMSURFACESCALLBACK cb) override { return p->EnumAttachedSurfacesCore(ctx, (void *)cb, 3); }
        STDMETHOD(EnumOverlayZOrders)(DWORD, LPVOID, LPDDENUMSURFACESCALLBACK) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(Flip)(LPDIRECTDRAWSURFACE3 s, DWORD f) override;
        STDMETHOD(GetAttachedSurface)(LPDDSCAPS c, LPDIRECTDRAWSURFACE3 *o) override;
        STDMETHOD(GetBltStatus)(DWORD) override { return DD_OK; }
        STDMETHOD(GetCaps)(LPDDSCAPS c) override;
        STDMETHOD(GetClipper)(LPDIRECTDRAWCLIPPER *o) override { return p->GetClipperCore(o); }
        STDMETHOD(GetColorKey)(DWORD f, LPDDCOLORKEY o) override { return p->GetColorKeyCore(f, o); }
        STDMETHOD(GetDC)(HDC *o) override { return p->GetDCCore(o); }
        STDMETHOD(GetFlipStatus)(DWORD) override { return DD_OK; }
        STDMETHOD(GetOverlayPosition)(LPLONG, LPLONG) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(GetPalette)(LPDIRECTDRAWPALETTE *o) override { return p->GetPaletteCore(o); }
        STDMETHOD(GetPixelFormat)(LPDDPIXELFORMAT o) override { return p->GetPixelFormatCore(o); }
        STDMETHOD(GetSurfaceDesc)(LPDDSURFACEDESC o) override;
        STDMETHOD(Initialize)(LPDIRECTDRAW, LPDDSURFACEDESC) override { return DDERR_ALREADYINITIALIZED; }
        STDMETHOD(IsLost)() override { return p->IsLost() ? DDERR_SURFACELOST : DD_OK; }
        STDMETHOD(Lock)(LPRECT r, LPDDSURFACEDESC d, DWORD f, HANDLE e) override;
        STDMETHOD(ReleaseDC)(HDC h) override { return p->ReleaseDCCore(h); }
        STDMETHOD(Restore)() override { return p->RestoreCore(); }
        STDMETHOD(SetClipper)(LPDIRECTDRAWCLIPPER c) override { return p->SetClipperCore(c); }
        STDMETHOD(SetColorKey)(DWORD f, LPDDCOLORKEY c) override { return p->SetColorKeyCore(f, c); }
        STDMETHOD(SetOverlayPosition)(LONG, LONG) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(SetPalette)(LPDIRECTDRAWPALETTE pal) override { return p->SetPaletteCore(pal); }
        STDMETHOD(Unlock)(LPVOID) override { return p->UnlockCore(NULL); }
        STDMETHOD(UpdateOverlay)(LPRECT, LPDIRECTDRAWSURFACE3, LPRECT, DWORD, LPDDOVERLAYFX) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(UpdateOverlayDisplay)(DWORD) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(UpdateOverlayZOrder)(DWORD, LPDIRECTDRAWSURFACE3) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(GetDDInterface)(LPVOID *o) override { return p->GetDDInterfaceCore(o); }
        STDMETHOD(PageLock)(DWORD) override { return DD_OK; }
        STDMETHOD(PageUnlock)(DWORD) override { return DD_OK; }
        STDMETHOD(SetSurfaceDesc)(LPDDSURFACEDESC d, DWORD f) override;
    };

    class V4 final : public IDirectDrawSurface4
    {
    public:
        DDrawSurface *p;
        STDMETHOD(QueryInterface)(REFIID r, LPVOID *o) override { return p->QueryInterfaceCore(r, o); }
        STDMETHOD_(ULONG, AddRef)() override { return p->AddRefFace(DDRAW_FACE_V4); }
        STDMETHOD_(ULONG, Release)() override { return p->ReleaseFace(DDRAW_FACE_V4); }
        STDMETHOD(AddAttachedSurface)(LPDIRECTDRAWSURFACE4 s) override;
        STDMETHOD(AddOverlayDirtyRect)(LPRECT) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(Blt)(LPRECT d, LPDIRECTDRAWSURFACE4 s, LPRECT sr, DWORD f, LPDDBLTFX fx) override;
        STDMETHOD(BltBatch)(LPDDBLTBATCH, DWORD, DWORD) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(BltFast)(DWORD x, DWORD y, LPDIRECTDRAWSURFACE4 s, LPRECT sr, DWORD t) override;
        STDMETHOD(DeleteAttachedSurface)(DWORD f, LPDIRECTDRAWSURFACE4 s) override;
        STDMETHOD(EnumAttachedSurfaces)(LPVOID ctx, LPDDENUMSURFACESCALLBACK2 cb) override { return p->EnumAttachedSurfacesCore(ctx, (void *)cb, 4); }
        STDMETHOD(EnumOverlayZOrders)(DWORD, LPVOID, LPDDENUMSURFACESCALLBACK2) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(Flip)(LPDIRECTDRAWSURFACE4 s, DWORD f) override;
        STDMETHOD(GetAttachedSurface)(LPDDSCAPS2 c, LPDIRECTDRAWSURFACE4 *o) override;
        STDMETHOD(GetBltStatus)(DWORD) override { return DD_OK; }
        STDMETHOD(GetCaps)(LPDDSCAPS2 c) override { return p->GetCapsCore(c); }
        STDMETHOD(GetClipper)(LPDIRECTDRAWCLIPPER *o) override { return p->GetClipperCore(o); }
        STDMETHOD(GetColorKey)(DWORD f, LPDDCOLORKEY o) override { return p->GetColorKeyCore(f, o); }
        STDMETHOD(GetDC)(HDC *o) override { return p->GetDCCore(o); }
        STDMETHOD(GetFlipStatus)(DWORD) override { return DD_OK; }
        STDMETHOD(GetOverlayPosition)(LPLONG, LPLONG) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(GetPalette)(LPDIRECTDRAWPALETTE *o) override { return p->GetPaletteCore(o); }
        STDMETHOD(GetPixelFormat)(LPDDPIXELFORMAT o) override { return p->GetPixelFormatCore(o); }
        STDMETHOD(GetSurfaceDesc)(LPDDSURFACEDESC2 o) override { return p->GetSurfaceDescCore(o); }
        STDMETHOD(Initialize)(LPDIRECTDRAW, LPDDSURFACEDESC2) override { return DDERR_ALREADYINITIALIZED; }
        STDMETHOD(IsLost)() override { return p->IsLost() ? DDERR_SURFACELOST : DD_OK; }
        STDMETHOD(Lock)(LPRECT r, LPDDSURFACEDESC2 d, DWORD f, HANDLE e) override { return p->LockCore(r, d, f, e); }
        STDMETHOD(ReleaseDC)(HDC h) override { return p->ReleaseDCCore(h); }
        STDMETHOD(Restore)() override { return p->RestoreCore(); }
        STDMETHOD(SetClipper)(LPDIRECTDRAWCLIPPER c) override { return p->SetClipperCore(c); }
        STDMETHOD(SetColorKey)(DWORD f, LPDDCOLORKEY c) override { return p->SetColorKeyCore(f, c); }
        STDMETHOD(SetOverlayPosition)(LONG, LONG) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(SetPalette)(LPDIRECTDRAWPALETTE pal) override { return p->SetPaletteCore(pal); }
        STDMETHOD(Unlock)(LPRECT r) override { return p->UnlockCore(r); }
        STDMETHOD(UpdateOverlay)(LPRECT, LPDIRECTDRAWSURFACE4, LPRECT, DWORD, LPDDOVERLAYFX) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(UpdateOverlayDisplay)(DWORD) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(UpdateOverlayZOrder)(DWORD, LPDIRECTDRAWSURFACE4) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(GetDDInterface)(LPVOID *o) override { return p->GetDDInterfaceCore(o); }
        STDMETHOD(PageLock)(DWORD) override { return DD_OK; }
        STDMETHOD(PageUnlock)(DWORD) override { return DD_OK; }
        STDMETHOD(SetSurfaceDesc)(LPDDSURFACEDESC2 d, DWORD f) override { return p->SetSurfaceDescCore(d, f); }
        STDMETHOD(SetPrivateData)(REFGUID g, LPVOID d, DWORD s, DWORD f) override { return p->m_priv.Set(g, d, s, f); }
        STDMETHOD(GetPrivateData)(REFGUID g, LPVOID d, LPDWORD s) override { return p->m_priv.Get(g, d, s); }
        STDMETHOD(FreePrivateData)(REFGUID g) override { return p->m_priv.Free(g); }
        STDMETHOD(GetUniquenessValue)(LPDWORD v) override { if (!v) return DDERR_INVALIDPARAMS; *v = p->m_uniqueness; return DD_OK; }
        STDMETHOD(ChangeUniquenessValue)() override { ++p->m_uniqueness; return DD_OK; }
    };

    class V7 final : public IDirectDrawSurface7
    {
    public:
        DDrawSurface *p;
        STDMETHOD(QueryInterface)(REFIID r, LPVOID *o) override { return p->QueryInterfaceCore(r, o); }
        STDMETHOD_(ULONG, AddRef)() override { return p->AddRefFace(DDRAW_FACE_V7); }
        STDMETHOD_(ULONG, Release)() override { return p->ReleaseFace(DDRAW_FACE_V7); }
        STDMETHOD(AddAttachedSurface)(LPDIRECTDRAWSURFACE7 s) override;
        STDMETHOD(AddOverlayDirtyRect)(LPRECT) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(Blt)(LPRECT d, LPDIRECTDRAWSURFACE7 s, LPRECT sr, DWORD f, LPDDBLTFX fx) override;
        STDMETHOD(BltBatch)(LPDDBLTBATCH, DWORD, DWORD) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(BltFast)(DWORD x, DWORD y, LPDIRECTDRAWSURFACE7 s, LPRECT sr, DWORD t) override;
        STDMETHOD(DeleteAttachedSurface)(DWORD f, LPDIRECTDRAWSURFACE7 s) override;
        STDMETHOD(EnumAttachedSurfaces)(LPVOID ctx, LPDDENUMSURFACESCALLBACK7 cb) override { return p->EnumAttachedSurfacesCore(ctx, (void *)cb, 7); }
        STDMETHOD(EnumOverlayZOrders)(DWORD, LPVOID, LPDDENUMSURFACESCALLBACK7) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(Flip)(LPDIRECTDRAWSURFACE7 s, DWORD f) override;
        STDMETHOD(GetAttachedSurface)(LPDDSCAPS2 c, LPDIRECTDRAWSURFACE7 *o) override;
        STDMETHOD(GetBltStatus)(DWORD) override { return DD_OK; }
        STDMETHOD(GetCaps)(LPDDSCAPS2 c) override { return p->GetCapsCore(c); }
        STDMETHOD(GetClipper)(LPDIRECTDRAWCLIPPER *o) override { return p->GetClipperCore(o); }
        STDMETHOD(GetColorKey)(DWORD f, LPDDCOLORKEY o) override { return p->GetColorKeyCore(f, o); }
        STDMETHOD(GetDC)(HDC *o) override { return p->GetDCCore(o); }
        STDMETHOD(GetFlipStatus)(DWORD) override { return DD_OK; }
        STDMETHOD(GetOverlayPosition)(LPLONG, LPLONG) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(GetPalette)(LPDIRECTDRAWPALETTE *o) override { return p->GetPaletteCore(o); }
        STDMETHOD(GetPixelFormat)(LPDDPIXELFORMAT o) override { return p->GetPixelFormatCore(o); }
        STDMETHOD(GetSurfaceDesc)(LPDDSURFACEDESC2 o) override { return p->GetSurfaceDescCore(o); }
        STDMETHOD(Initialize)(LPDIRECTDRAW, LPDDSURFACEDESC2) override { return DDERR_ALREADYINITIALIZED; }
        STDMETHOD(IsLost)() override { return p->IsLost() ? DDERR_SURFACELOST : DD_OK; }
        STDMETHOD(Lock)(LPRECT r, LPDDSURFACEDESC2 d, DWORD f, HANDLE e) override { return p->LockCore(r, d, f, e); }
        STDMETHOD(ReleaseDC)(HDC h) override { return p->ReleaseDCCore(h); }
        STDMETHOD(Restore)() override { return p->RestoreCore(); }
        STDMETHOD(SetClipper)(LPDIRECTDRAWCLIPPER c) override { return p->SetClipperCore(c); }
        STDMETHOD(SetColorKey)(DWORD f, LPDDCOLORKEY c) override
        {
            if (p->m_desc.ddsCaps.dwCaps2 & DDSCAPS2_MIPMAPSUBLEVEL) return DDERR_NOTONMIPMAPSUBLEVEL;
            return p->SetColorKeyCore(f, c);
        }
        STDMETHOD(SetOverlayPosition)(LONG, LONG) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(SetPalette)(LPDIRECTDRAWPALETTE pal) override { return p->SetPaletteCore(pal); }
        STDMETHOD(Unlock)(LPRECT r) override { return p->UnlockCore(r); }
        STDMETHOD(UpdateOverlay)(LPRECT, LPDIRECTDRAWSURFACE7, LPRECT, DWORD, LPDDOVERLAYFX) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(UpdateOverlayDisplay)(DWORD) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(UpdateOverlayZOrder)(DWORD, LPDIRECTDRAWSURFACE7) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(GetDDInterface)(LPVOID *o) override { return p->GetDDInterfaceCore(o); }
        STDMETHOD(PageLock)(DWORD) override { return DD_OK; }
        STDMETHOD(PageUnlock)(DWORD) override { return DD_OK; }
        STDMETHOD(SetSurfaceDesc)(LPDDSURFACEDESC2 d, DWORD f) override { return p->SetSurfaceDescCore(d, f); }
        STDMETHOD(SetPrivateData)(REFGUID g, LPVOID d, DWORD s, DWORD f) override { return p->m_priv.Set(g, d, s, f); }
        STDMETHOD(GetPrivateData)(REFGUID g, LPVOID d, LPDWORD s) override { return p->m_priv.Get(g, d, s); }
        STDMETHOD(FreePrivateData)(REFGUID g) override { return p->m_priv.Free(g); }
        STDMETHOD(GetUniquenessValue)(LPDWORD v) override { if (!v) return DDERR_INVALIDPARAMS; *v = p->m_uniqueness; return DD_OK; }
        STDMETHOD(ChangeUniquenessValue)() override { ++p->m_uniqueness; return DD_OK; }
        STDMETHOD(SetPriority)(DWORD pr) override { HRESULT hr = p->CheckManaged(); if (SUCCEEDED(hr)) p->m_priority = pr; return hr; }
        STDMETHOD(GetPriority)(LPDWORD pr) override { HRESULT hr = p->CheckManaged(); if (SUCCEEDED(hr)) *pr = p->m_priority; return hr; }
        STDMETHOD(SetLOD)(DWORD l) override { p->m_lod = l; return DD_OK; }
        STDMETHOD(GetLOD)(LPDWORD l) override { if (!l) return DDERR_INVALIDPARAMS; *l = p->m_lod; return DD_OK; }
    };

    class Gamma final : public IDirectDrawGammaControl
    {
    public:
        DDrawSurface *p;
        STDMETHOD(QueryInterface)(REFIID r, LPVOID *o) override { return p->QueryInterfaceCore(r, o); }
        STDMETHOD_(ULONG, AddRef)() override { return p->AddRefFace(DDRAW_FACE_GAMMA); }
        STDMETHOD_(ULONG, Release)() override { return p->ReleaseFace(DDRAW_FACE_GAMMA); }
        STDMETHOD(GetGammaRamp)(DWORD flags, LPDDGAMMARAMP ramp) override { return p->GetGammaRampCore(flags, ramp); }
        STDMETHOD(SetGammaRamp)(DWORD flags, LPDDGAMMARAMP ramp) override { return p->SetGammaRampCore(flags, ramp); }
    };

    class Texture1 final : public IDirect3DTexture
    {
    public:
        DDrawSurface *p;
        STDMETHOD(QueryInterface)(REFIID r, LPVOID *o) override { return p->QueryInterfaceCore(r, o); }
        STDMETHOD_(ULONG, AddRef)() override { return p->AddRefFace(p->m_version); }
        STDMETHOD_(ULONG, Release)() override { return p->ReleaseFace(p->m_version); }
        STDMETHOD(Initialize)(LPDIRECT3DDEVICE, LPDIRECTDRAWSURFACE) override { return DDERR_ALREADYINITIALIZED; }
        STDMETHOD(GetHandle)(LPDIRECT3DDEVICE device, LPD3DTEXTUREHANDLE handle) override;
        STDMETHOD(PaletteChanged)(DWORD, DWORD) override { return D3D_OK; }
        STDMETHOD(Load)(LPDIRECT3DTEXTURE source) override { return p->LoadTexture(source); }
        STDMETHOD(Unload)() override { return DDERR_UNSUPPORTED; }
    };

    class Texture2 final : public IDirect3DTexture2
    {
    public:
        DDrawSurface *p;
        STDMETHOD(QueryInterface)(REFIID r, LPVOID *o) override { return p->QueryInterfaceCore(r, o); }
        STDMETHOD_(ULONG, AddRef)() override { return p->AddRefFace(p->m_version); }
        STDMETHOD_(ULONG, Release)() override { return p->ReleaseFace(p->m_version); }
        STDMETHOD(GetHandle)(LPDIRECT3DDEVICE2 device, LPD3DTEXTUREHANDLE handle) override;
        STDMETHOD(PaletteChanged)(DWORD, DWORD) override { return D3D_OK; }
        STDMETHOD(Load)(LPDIRECT3DTEXTURE2 source) override { return p->LoadTexture(source); }
    };

    HRESULT CheckManaged() const;
    HRESULT GetGammaRampCore(DWORD flags, LPDDGAMMARAMP ramp);
    HRESULT SetGammaRampCore(DWORD flags, LPDDGAMMARAMP ramp);
    HRESULT LoadTexture(IUnknown *source);

    LONG m_ref;
    DDrawFaceRefs m_faces;
    DDrawFace m_version;
    DDrawFace m_creator;
    bool m_implicit;
    bool m_lost = false;
    LegacyDevice *m_device1 = NULL;
    DWORD m_texture_handle = 0;
    DDrawInstance *m_owner;
    DDSURFACEDESC2 m_desc;
    uint8_t *m_pixels;
    bool m_owns_pixels;
    DWORD m_video_bytes = 0;
    UINT m_pitch;
    bool m_locked;
    RECT m_lock_rect;
    bool m_lock_has_rect;
    bool m_lock_writes = false;
    RECT m_screen_read = {};

    HDC m_dc;
    HBITMAP m_dib;
    HDC m_device_dc = NULL;

    DDrawClipper *m_clipper;
    DDrawPalette *m_palette;

    DDrawAttachment *m_attached;
    DDrawSurface *m_attached_to = NULL;
    DDrawSurface *m_flip_next = NULL;
    DDrawSurface *m_flip_head = NULL;
    IUnknown *m_flip_face = NULL;
    DWORD m_flip_restore = 0;
    LPDDGAMMARAMP m_saved_ramp = NULL;
    UINT m_attached_count;
    UINT m_attached_cap;

    DWORD m_ck_flags;
    DDCOLORKEY m_ck_src_blt;
    DDCOLORKEY m_ck_dst_blt;
    DDCOLORKEY m_ck_src_ovr;
    DDCOLORKEY m_ck_dst_ovr;

    DWORD m_uniqueness;
    DWORD m_priority;
    DWORD m_lod;
    D7SurfaceGpu *m_gpu = NULL;
    DDrawPrivateDataStore m_priv;

    V1 m_v1;
    V2 m_v2;
    V3 m_v3;
    V4 m_v4;
    V7 m_v7;
    Gamma m_gamma;
    Texture1 m_texture1;
    Texture2 m_texture2;
};

class DDrawInstance
{
public:
    DDrawInstance();
    ~DDrawInstance();

    HRESULT InitializeCore(GUID *guid);
    ULONG AddRefCore();
    ULONG ReleaseCore();
    ULONG AddRefFace(DDrawFace face);
    ULONG ReleaseFace(DDrawFace face);
    HRESULT QueryInterfaceCore(REFIID riid, LPVOID *ppv);

    IDirectDraw *AsV1() { return &m_v1; }
    IDirectDraw2 *AsV2() { return &m_v2; }
    IDirectDraw4 *AsV4() { return &m_v4; }
    IDirectDraw7 *AsV7() { return &m_v7; }
    IDirect3D *AsLegacy1() { return &m_legacy1; }
    IDirect3D2 *AsLegacy2() { return &m_legacy2; }
    IDirect3D3 *AsLegacy3() { return &m_legacy3; }
    IDirect3D7 *AsD3D7() { return &m_d3d7; }

    HRESULT CreateClipperCore(DWORD flags, LPDIRECTDRAWCLIPPER *out, IUnknown *outer);
    HRESULT CreatePaletteCore(DWORD flags, LPPALETTEENTRY entries, LPDIRECTDRAWPALETTE *out, IUnknown *outer, DDrawFace version);
    bool HasCoopLevel() const { return m_coop_flags != 0; }
    HRESULT CreateSurfaceCore(const DDSURFACEDESC2 *desc, DDrawSurface **out, IUnknown *outer, DDrawFace version);
    HRESULT DuplicateSurfaceCore(DDrawSurface *src, DDrawSurface **out, DDrawFace version);
    HRESULT EnumDisplayModesCore(DWORD flags, const DDSURFACEDESC2 *filter, bool v2_desc, void *ctx, void *cb);
    HRESULT EnumSurfacesCore(DWORD flags, const DDSURFACEDESC2 *desc, bool v2_desc, void *ctx, void *cb, int ver);
    HRESULT GetCapsCore(LPDDCAPS hal, LPDDCAPS hel);
    HRESULT GetDisplayModeCore(DDSURFACEDESC2 *out, bool old = false);
    HRESULT GetFourCCCodesCore(LPDWORD num, LPDWORD codes);
    HRESULT FlipToGDISurfaceCore();
    HRESULT GetGDISurfaceCore(DDrawSurface **out);
    HRESULT GetMonitorFrequencyCore(LPDWORD freq);
    HRESULT GetScanLineCore(LPDWORD line);
    HRESULT GetVerticalBlankStatusCore(LPBOOL status);
    HRESULT RestoreDisplayModeCore();
    HRESULT SetCooperativeLevelCore(HWND hwnd, DWORD flags, bool through_v1 = false);
    HRESULT SetDisplayModeCore(DWORD w, DWORD h, DWORD bpp, DWORD refresh, DWORD flags);
    HRESULT WaitForVerticalBlankCore(DWORD flags, HANDLE evt);
    bool ReadRaster(D3DKMT_GETSCANLINE *raster);
    bool WaitForRasterStart();
    void PaceFlip();
    bool PresentRendered(DDrawSurface *surface, HWND window);
    HRESULT GetAvailableVidMemCore(const DDSCAPS2 *caps, LPDWORD total, LPDWORD free_mem);
    HRESULT GetDeviceIdentifierCore(DDDEVICEIDENTIFIER2 *id, DWORD flags, bool is_v7);

    const DDrawPalette *ScreenPalette() const { return m_primary ? m_primary->Palette() : NULL; }
    void RegisterSurface(DDrawSurface *s);
    void PrimaryGone();
    void UnregisterSurface(DDrawSurface *s);

    HWND CoopHWnd() const { return m_coop_hwnd; }
    DWORD CoopFlags() const { return m_coop_flags; }
    DWORD ModeWidth() const { return m_mode_w; }
    DWORD ModeHeight() const { return m_mode_h; }
    DWORD ModeBpp() const { return m_mode_bpp; }
    DWORD ModeRefresh() const { return m_mode_refresh; }
    IDXGIAdapter1 *Adapter() const { return m_adapter; }
    DDrawPresenter &Presenter() { return m_presenter; }
    D7Engine *Engine();
    void SetCreatedEx() { m_created_ex = true; }

    void UpdateLost();
    bool SupportsTexture(const DDPIXELFORMAT &pf);
    bool m_emulation = false;
    bool m_hardware = false;
    bool HasLostFocus() const;
    HRESULT RestoreAllSurfacesCore();

private:
    void LoseSurfaces();
    HRESULT CheckCompressed(const DDSURFACEDESC2 &desc, bool indexed_textures);
    HRESULT CreateMipLevels(DDrawSurface *top, DDSURFACEDESC2 desc, DWORD levels, DDrawFace version);
    HRESULT SetFocusWindow(HWND hwnd);
    void RefreshDesktopMode();
    void EnterExclusive();
    void StopWatchingFocus();
    HRESULT CooperativeLevelStatus() const
    {
        return (m_coop_flags & DDSCL_EXCLUSIVE) && HasLostFocus() ? DDERR_NOEXCLUSIVEMODE : DD_OK;
    }
    void ReleaseEngine();

    class D3D7 final : public IDirect3D7
    {
    public:
        DDrawInstance *p;
        STDMETHOD(QueryInterface)(REFIID riid, void **out) override;
        STDMETHOD_(ULONG, AddRef)() override;
        STDMETHOD_(ULONG, Release)() override;
        STDMETHOD(EnumDevices)(LPD3DENUMDEVICESCALLBACK7 cb, LPVOID ctx) override;
        STDMETHOD(CreateDevice)(REFCLSID guid, LPDIRECTDRAWSURFACE7 surface, LPDIRECT3DDEVICE7 *out) override;
        STDMETHOD(CreateVertexBuffer)(LPD3DVERTEXBUFFERDESC desc, LPDIRECT3DVERTEXBUFFER7 *out, DWORD flags) override;
        STDMETHOD(EnumZBufferFormats)(REFCLSID guid, LPD3DENUMPIXELFORMATSCALLBACK cb, LPVOID ctx) override;
        STDMETHOD(EvictManagedTextures)() override;
    };

    class Legacy1 final : public IDirect3D
    {
    public:
        DDrawInstance *p;
        STDMETHOD(QueryInterface)(REFIID r, LPVOID *o) override { return p->QueryInterfaceCore(r, o); }
        STDMETHOD_(ULONG, AddRef)() override { return p->AddRefFace(DDRAW_FACE_V1); }
        STDMETHOD_(ULONG, Release)() override { return p->ReleaseFace(DDRAW_FACE_V1); }
        STDMETHOD(Initialize)(REFIID) override { return DDERR_ALREADYINITIALIZED; }
        STDMETHOD(EnumDevices)(LPD3DENUMDEVICESCALLBACK cb, LPVOID ctx) override;
        STDMETHOD(CreateLight)(LPDIRECT3DLIGHT *out, IUnknown *outer) override;
        STDMETHOD(CreateMaterial)(LPDIRECT3DMATERIAL *out, IUnknown *outer) override;
        STDMETHOD(CreateViewport)(LPDIRECT3DVIEWPORT *out, IUnknown *outer) override;
        STDMETHOD(FindDevice)(LPD3DFINDDEVICESEARCH search, LPD3DFINDDEVICERESULT result) override;
    };

    class Legacy2 final : public IDirect3D2
    {
    public:
        DDrawInstance *p;
        STDMETHOD(QueryInterface)(REFIID r, LPVOID *o) override { return p->QueryInterfaceCore(r, o); }
        STDMETHOD_(ULONG, AddRef)() override { return p->AddRefFace(DDRAW_FACE_V1); }
        STDMETHOD_(ULONG, Release)() override { return p->ReleaseFace(DDRAW_FACE_V1); }
        STDMETHOD(EnumDevices)(LPD3DENUMDEVICESCALLBACK cb, LPVOID ctx) override;
        STDMETHOD(CreateLight)(LPDIRECT3DLIGHT *out, IUnknown *outer) override;
        STDMETHOD(CreateMaterial)(LPDIRECT3DMATERIAL2 *out, IUnknown *outer) override;
        STDMETHOD(CreateViewport)(LPDIRECT3DVIEWPORT2 *out, IUnknown *outer) override;
        STDMETHOD(FindDevice)(LPD3DFINDDEVICESEARCH search, LPD3DFINDDEVICERESULT result) override;
        STDMETHOD(CreateDevice)(REFCLSID guid, LPDIRECTDRAWSURFACE surface, LPDIRECT3DDEVICE2 *out) override;
    };

    class Legacy3 final : public IDirect3D3
    {
    public:
        DDrawInstance *p;
        STDMETHOD(QueryInterface)(REFIID r, LPVOID *o) override { return p->QueryInterfaceCore(r, o); }
        STDMETHOD_(ULONG, AddRef)() override { return p->AddRefFace(DDRAW_FACE_V1); }
        STDMETHOD_(ULONG, Release)() override { return p->ReleaseFace(DDRAW_FACE_V1); }
        STDMETHOD(EnumDevices)(LPD3DENUMDEVICESCALLBACK cb, LPVOID ctx) override;
        STDMETHOD(CreateLight)(LPDIRECT3DLIGHT *out, IUnknown *outer) override;
        STDMETHOD(CreateMaterial)(LPDIRECT3DMATERIAL3 *out, IUnknown *outer) override;
        STDMETHOD(CreateViewport)(LPDIRECT3DVIEWPORT3 *out, IUnknown *outer) override;
        STDMETHOD(FindDevice)(LPD3DFINDDEVICESEARCH search, LPD3DFINDDEVICERESULT result) override;
        STDMETHOD(CreateDevice)(REFCLSID guid, LPDIRECTDRAWSURFACE4 surface, LPDIRECT3DDEVICE3 *out, LPUNKNOWN outer) override;
        STDMETHOD(CreateVertexBuffer)(LPD3DVERTEXBUFFERDESC desc, LPDIRECT3DVERTEXBUFFER *out, DWORD flags,
                                      LPUNKNOWN outer) override;
        STDMETHOD(EnumZBufferFormats)(REFCLSID guid, LPD3DENUMPIXELFORMATSCALLBACK cb, LPVOID ctx) override;
        STDMETHOD(EvictManagedTextures)() override { return D3D_OK; }
    };

    class V1 final : public IDirectDraw
    {
    public:
        DDrawInstance *p;
        STDMETHOD(QueryInterface)(REFIID r, LPVOID *o) override { return p->QueryInterfaceCore(r, o); }
        STDMETHOD_(ULONG, AddRef)() override { return p->AddRefFace(DDRAW_FACE_V1); }
        STDMETHOD_(ULONG, Release)() override { return p->ReleaseFace(DDRAW_FACE_V1); }
        STDMETHOD(Compact)() override { return DD_OK; }
        STDMETHOD(CreateClipper)(DWORD f, LPDIRECTDRAWCLIPPER *o, IUnknown *u) override { return p->CreateClipperCore(f, o, u); }
        STDMETHOD(CreatePalette)(DWORD f, LPPALETTEENTRY e, LPDIRECTDRAWPALETTE *o, IUnknown *u) override { return p->CreatePaletteCore(f, e, o, u, DDRAW_FACE_V1); }
        STDMETHOD(CreateSurface)(LPDDSURFACEDESC d, LPDIRECTDRAWSURFACE *o, IUnknown *u) override;
        STDMETHOD(DuplicateSurface)(LPDIRECTDRAWSURFACE s, LPDIRECTDRAWSURFACE *o) override;
        STDMETHOD(EnumDisplayModes)(DWORD f, LPDDSURFACEDESC d, LPVOID c, LPDDENUMMODESCALLBACK cb) override;
        STDMETHOD(EnumSurfaces)(DWORD f, LPDDSURFACEDESC d, LPVOID c, LPDDENUMSURFACESCALLBACK cb) override;
        STDMETHOD(FlipToGDISurface)() override { return p->FlipToGDISurfaceCore(); }
        STDMETHOD(GetCaps)(LPDDCAPS a, LPDDCAPS b) override { return p->GetCapsCore(a, b); }
        STDMETHOD(GetDisplayMode)(LPDDSURFACEDESC d) override;
        STDMETHOD(GetFourCCCodes)(LPDWORD n, LPDWORD c) override { return p->GetFourCCCodesCore(n, c); }
        STDMETHOD(GetGDISurface)(LPDIRECTDRAWSURFACE *o) override;
        STDMETHOD(GetMonitorFrequency)(LPDWORD f) override { return p->GetMonitorFrequencyCore(f); }
        STDMETHOD(GetScanLine)(LPDWORD l) override { return p->GetScanLineCore(l); }
        STDMETHOD(GetVerticalBlankStatus)(LPBOOL s) override { return p->GetVerticalBlankStatusCore(s); }
        STDMETHOD(Initialize)(GUID *g) override { return p->InitializeCore(g); }
        STDMETHOD(RestoreDisplayMode)() override { return p->RestoreDisplayModeCore(); }
        STDMETHOD(SetCooperativeLevel)(HWND h, DWORD f) override { return p->SetCooperativeLevelCore(h, f, true); }
        STDMETHOD(SetDisplayMode)(DWORD w, DWORD h, DWORD b) override { return p->SetDisplayModeCore(w, h, b, 0, 0); }
        STDMETHOD(WaitForVerticalBlank)(DWORD f, HANDLE e) override { return p->WaitForVerticalBlankCore(f, e); }
    };

    class V2 final : public IDirectDraw2
    {
    public:
        DDrawInstance *p;
        STDMETHOD(QueryInterface)(REFIID r, LPVOID *o) override { return p->QueryInterfaceCore(r, o); }
        STDMETHOD_(ULONG, AddRef)() override { return p->AddRefFace(DDRAW_FACE_V2); }
        STDMETHOD_(ULONG, Release)() override { return p->ReleaseFace(DDRAW_FACE_V2); }
        STDMETHOD(Compact)() override { return DD_OK; }
        STDMETHOD(CreateClipper)(DWORD f, LPDIRECTDRAWCLIPPER *o, IUnknown *u) override { return p->CreateClipperCore(f, o, u); }
        STDMETHOD(CreatePalette)(DWORD f, LPPALETTEENTRY e, LPDIRECTDRAWPALETTE *o, IUnknown *u) override { return p->CreatePaletteCore(f, e, o, u, DDRAW_FACE_V1); }
        STDMETHOD(CreateSurface)(LPDDSURFACEDESC d, LPDIRECTDRAWSURFACE *o, IUnknown *u) override;
        STDMETHOD(DuplicateSurface)(LPDIRECTDRAWSURFACE s, LPDIRECTDRAWSURFACE *o) override;
        STDMETHOD(EnumDisplayModes)(DWORD f, LPDDSURFACEDESC d, LPVOID c, LPDDENUMMODESCALLBACK cb) override;
        STDMETHOD(EnumSurfaces)(DWORD f, LPDDSURFACEDESC d, LPVOID c, LPDDENUMSURFACESCALLBACK cb) override;
        STDMETHOD(FlipToGDISurface)() override { return p->FlipToGDISurfaceCore(); }
        STDMETHOD(GetCaps)(LPDDCAPS a, LPDDCAPS b) override { return p->GetCapsCore(a, b); }
        STDMETHOD(GetDisplayMode)(LPDDSURFACEDESC d) override;
        STDMETHOD(GetFourCCCodes)(LPDWORD n, LPDWORD c) override { return p->GetFourCCCodesCore(n, c); }
        STDMETHOD(GetGDISurface)(LPDIRECTDRAWSURFACE *o) override;
        STDMETHOD(GetMonitorFrequency)(LPDWORD f) override { return p->GetMonitorFrequencyCore(f); }
        STDMETHOD(GetScanLine)(LPDWORD l) override { return p->GetScanLineCore(l); }
        STDMETHOD(GetVerticalBlankStatus)(LPBOOL s) override { return p->GetVerticalBlankStatusCore(s); }
        STDMETHOD(Initialize)(GUID *g) override { return p->InitializeCore(g); }
        STDMETHOD(RestoreDisplayMode)() override { return p->RestoreDisplayModeCore(); }
        STDMETHOD(SetCooperativeLevel)(HWND h, DWORD f) override { return p->SetCooperativeLevelCore(h, f); }
        STDMETHOD(SetDisplayMode)(DWORD w, DWORD h, DWORD b, DWORD r, DWORD f) override { return p->SetDisplayModeCore(w, h, b, r, f); }
        STDMETHOD(WaitForVerticalBlank)(DWORD f, HANDLE e) override { return p->WaitForVerticalBlankCore(f, e); }
        STDMETHOD(GetAvailableVidMem)(LPDDSCAPS c, LPDWORD t, LPDWORD f) override;
    };

    class V4 final : public IDirectDraw4
    {
    public:
        DDrawInstance *p;
        STDMETHOD(QueryInterface)(REFIID r, LPVOID *o) override { return p->QueryInterfaceCore(r, o); }
        STDMETHOD_(ULONG, AddRef)() override { return p->AddRefFace(DDRAW_FACE_V4); }
        STDMETHOD_(ULONG, Release)() override { return p->ReleaseFace(DDRAW_FACE_V4); }
        STDMETHOD(Compact)() override { return DD_OK; }
        STDMETHOD(CreateClipper)(DWORD f, LPDIRECTDRAWCLIPPER *o, IUnknown *u) override { return p->CreateClipperCore(f, o, u); }
        STDMETHOD(CreatePalette)(DWORD f, LPPALETTEENTRY e, LPDIRECTDRAWPALETTE *o, IUnknown *u) override { return p->CreatePaletteCore(f, e, o, u, DDRAW_FACE_V4); }
        STDMETHOD(CreateSurface)(LPDDSURFACEDESC2 d, LPDIRECTDRAWSURFACE4 *o, IUnknown *u) override;
        STDMETHOD(DuplicateSurface)(LPDIRECTDRAWSURFACE4 s, LPDIRECTDRAWSURFACE4 *o) override;
        STDMETHOD(EnumDisplayModes)(DWORD f, LPDDSURFACEDESC2 d, LPVOID c, LPDDENUMMODESCALLBACK2 cb) override;
        STDMETHOD(EnumSurfaces)(DWORD f, LPDDSURFACEDESC2 d, LPVOID c, LPDDENUMSURFACESCALLBACK2 cb) override;
        STDMETHOD(FlipToGDISurface)() override { return p->FlipToGDISurfaceCore(); }
        STDMETHOD(GetCaps)(LPDDCAPS a, LPDDCAPS b) override { return p->GetCapsCore(a, b); }
        STDMETHOD(GetDisplayMode)(LPDDSURFACEDESC2 d) override { return p->GetDisplayModeCore(d); }
        STDMETHOD(GetFourCCCodes)(LPDWORD n, LPDWORD c) override { return p->GetFourCCCodesCore(n, c); }
        STDMETHOD(GetGDISurface)(LPDIRECTDRAWSURFACE4 *o) override;
        STDMETHOD(GetMonitorFrequency)(LPDWORD f) override { return p->GetMonitorFrequencyCore(f); }
        STDMETHOD(GetScanLine)(LPDWORD l) override { return p->GetScanLineCore(l); }
        STDMETHOD(GetVerticalBlankStatus)(LPBOOL s) override { return p->GetVerticalBlankStatusCore(s); }
        STDMETHOD(Initialize)(GUID *g) override { return p->InitializeCore(g); }
        STDMETHOD(RestoreDisplayMode)() override { return p->RestoreDisplayModeCore(); }
        STDMETHOD(SetCooperativeLevel)(HWND h, DWORD f) override { return p->SetCooperativeLevelCore(h, f); }
        STDMETHOD(SetDisplayMode)(DWORD w, DWORD h, DWORD b, DWORD r, DWORD f) override { return p->SetDisplayModeCore(w, h, b, r, f); }
        STDMETHOD(WaitForVerticalBlank)(DWORD f, HANDLE e) override { return p->WaitForVerticalBlankCore(f, e); }
        STDMETHOD(GetAvailableVidMem)(LPDDSCAPS2 c, LPDWORD t, LPDWORD f) override { return p->GetAvailableVidMemCore(c, t, f); }
        STDMETHOD(GetSurfaceFromDC)(HDC hdc, LPDIRECTDRAWSURFACE4 *o) override;
        STDMETHOD(RestoreAllSurfaces)() override { return p->RestoreAllSurfacesCore(); }
        STDMETHOD(TestCooperativeLevel)() override { return p->CooperativeLevelStatus(); }
        STDMETHOD(GetDeviceIdentifier)(LPDDDEVICEIDENTIFIER id, DWORD f) override;
    };

    class V7 final : public IDirectDraw7
    {
    public:
        DDrawInstance *p;
        STDMETHOD(QueryInterface)(REFIID r, LPVOID *o) override { return p->QueryInterfaceCore(r, o); }
        STDMETHOD_(ULONG, AddRef)() override { return p->AddRefFace(DDRAW_FACE_V7); }
        STDMETHOD_(ULONG, Release)() override { return p->ReleaseFace(DDRAW_FACE_V7); }
        STDMETHOD(Compact)() override { return DD_OK; }
        STDMETHOD(CreateClipper)(DWORD f, LPDIRECTDRAWCLIPPER *o, IUnknown *u) override { return p->CreateClipperCore(f, o, u); }
        STDMETHOD(CreatePalette)(DWORD f, LPPALETTEENTRY e, LPDIRECTDRAWPALETTE *o, IUnknown *u) override { return p->CreatePaletteCore(f, e, o, u, DDRAW_FACE_V7); }
        STDMETHOD(CreateSurface)(LPDDSURFACEDESC2 d, LPDIRECTDRAWSURFACE7 *o, IUnknown *u) override;
        STDMETHOD(DuplicateSurface)(LPDIRECTDRAWSURFACE7 s, LPDIRECTDRAWSURFACE7 *o) override;
        STDMETHOD(EnumDisplayModes)(DWORD f, LPDDSURFACEDESC2 d, LPVOID c, LPDDENUMMODESCALLBACK2 cb) override;
        STDMETHOD(EnumSurfaces)(DWORD f, LPDDSURFACEDESC2 d, LPVOID c, LPDDENUMSURFACESCALLBACK7 cb) override;
        STDMETHOD(FlipToGDISurface)() override { return p->FlipToGDISurfaceCore(); }
        STDMETHOD(GetCaps)(LPDDCAPS a, LPDDCAPS b) override { return p->GetCapsCore(a, b); }
        STDMETHOD(GetDisplayMode)(LPDDSURFACEDESC2 d) override { return p->GetDisplayModeCore(d); }
        STDMETHOD(GetFourCCCodes)(LPDWORD n, LPDWORD c) override { return p->GetFourCCCodesCore(n, c); }
        STDMETHOD(GetGDISurface)(LPDIRECTDRAWSURFACE7 *o) override;
        STDMETHOD(GetMonitorFrequency)(LPDWORD f) override { return p->GetMonitorFrequencyCore(f); }
        STDMETHOD(GetScanLine)(LPDWORD l) override { return p->GetScanLineCore(l); }
        STDMETHOD(GetVerticalBlankStatus)(LPBOOL s) override { return p->GetVerticalBlankStatusCore(s); }
        STDMETHOD(Initialize)(GUID *g) override { return p->InitializeCore(g); }
        STDMETHOD(RestoreDisplayMode)() override { return p->RestoreDisplayModeCore(); }
        STDMETHOD(SetCooperativeLevel)(HWND h, DWORD f) override { return p->SetCooperativeLevelCore(h, f); }
        STDMETHOD(SetDisplayMode)(DWORD w, DWORD h, DWORD b, DWORD r, DWORD f) override { return p->SetDisplayModeCore(w, h, b, r, f); }
        STDMETHOD(WaitForVerticalBlank)(DWORD f, HANDLE e) override { return p->WaitForVerticalBlankCore(f, e); }
        STDMETHOD(GetAvailableVidMem)(LPDDSCAPS2 c, LPDWORD t, LPDWORD f) override { return p->GetAvailableVidMemCore(c, t, f); }
        STDMETHOD(GetSurfaceFromDC)(HDC hdc, LPDIRECTDRAWSURFACE7 *o) override;
        STDMETHOD(RestoreAllSurfaces)() override { return p->RestoreAllSurfacesCore(); }
        STDMETHOD(TestCooperativeLevel)() override { return p->CooperativeLevelStatus(); }
        STDMETHOD(GetDeviceIdentifier)(LPDDDEVICEIDENTIFIER2 id, DWORD f) override { return p->GetDeviceIdentifierCore(id, f, true); }
        STDMETHOD(StartModeTest)(LPSIZE, DWORD, DWORD) override { return DDERR_UNSUPPORTED; }
        STDMETHOD(EvaluateMode)(DWORD, DWORD *) override { return DDERR_UNSUPPORTED; }
    };

    void Retire();

    LONG m_ref;
    DDrawFaceRefs m_faces;
    bool m_initialized;
    IDXGIFactory1 *m_factory;
    IDXGIAdapter1 *m_adapter;
    DXGI_ADAPTER_DESC1 m_adapter_desc;

    HWND m_coop_hwnd;
    DWORD m_coop_flags;
    DWORD m_mode_w;
    DWORD m_mode_h;
    DWORD m_mode_bpp;
    DWORD m_mode_refresh;
    bool m_mode_changed;
    DWORD m_screen_w = 0;
    DWORD m_screen_h = 0;
    DWORD m_screen_refresh = 0;
    struct DDrawFocusWatch *m_watch = NULL;
    LONG m_losses_seen = 0;
    int m_metrics_w = 0;
    int m_metrics_h = 0;
    HWND m_focus_hwnd = NULL;
    HWND m_device_hwnd = NULL;
    bool m_level_by_v1 = false;
    bool m_setting_level = false;

    DDrawSurface *m_primary;
    DDrawSurface **m_surfaces;
    UINT m_surface_count;
    UINT m_surface_cap;

    DDrawPresenter m_presenter;
    D7Engine *m_engine = NULL;
    volatile LONG m_display_adapter = 0;
    UINT m_display_source = 0;
    LONGLONG m_last_flip = 0;
    bool m_created_ex = false;
    D3D7 m_d3d7;
    Legacy1 m_legacy1;
    Legacy2 m_legacy2;
    Legacy3 m_legacy3;

    V1 m_v1;
    V2 m_v2;
    V4 m_v4;
    V7 m_v7;
};
