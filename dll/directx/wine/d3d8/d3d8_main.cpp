/*
 * PROJECT:     LiberNT Direct3D 8
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Lightweight D3D8 COM runtime forwarding to d3d9.dll
 * COPYRIGHT:   Copyright 2026 Earzu Chan <contact@earzuchan.me>
 */

#include <initguid.h>
#include "d3d8_bridge.h"
#include <d3d8.h>
#include <stdlib.h>
#include <string.h>
#include <new>

class D3D8Instance;
class D3D8Device;

static const UINT D3D8_MAX_HANDLES = 256;

struct D3D8VSHandle
{
    bool used;
    void *vdecl;
    void *vs;
};

struct D3D8PSHandle
{
    bool used;
    void *ps;
};

struct D3D8SBHandle
{
    bool used;
    void *sb;
};

class D3D8Surface final : public IDirect3DSurface8
{
public:
    LONG m_ref = 1;
    D3D8Device *m_dev;
    void *m_d9;
    D3D8Surface(D3D8Device *dev, void *d9);
    ~D3D8Surface();

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override
    {
        if (!ppv) return E_POINTER;
        if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirect3DSurface8)) { *ppv = this; AddRef(); return S_OK; }
        *ppv = NULL; return E_NOINTERFACE;
    }
    STDMETHOD_(ULONG, AddRef)() override { return InterlockedIncrement(&m_ref); }
    STDMETHOD_(ULONG, Release)() override { ULONG r = InterlockedDecrement(&m_ref); if (!r) delete this; return r; }
    STDMETHOD(GetDevice)(IDirect3DDevice8 **pp) override;
    STDMETHOD(SetPrivateData)(REFGUID g, const void *d, DWORD s, DWORD f) override { return D9_Res_SetPrivateData(m_d9, g, d, s, f); }
    STDMETHOD(GetPrivateData)(REFGUID g, void *d, DWORD *s) override { return D9_Res_GetPrivateData(m_d9, g, d, s); }
    STDMETHOD(FreePrivateData)(REFGUID g) override { return D9_Res_FreePrivateData(m_d9, g); }
    STDMETHOD(GetContainer)(REFIID, void **pp) override { if (pp) *pp = NULL; return E_NOINTERFACE; }
    STDMETHOD(GetDesc)(D3DSURFACE_DESC *p) override
    {
        if (!p) return D3DERR_INVALIDCALL;
        D8BridgeSurfDesc b = {};
        HRESULT hr = D9_Surf_GetDesc(m_d9, &b);
        if (SUCCEEDED(hr))
        {
            p->Format = (D3DFORMAT)b.Format; p->Type = (D3DRESOURCETYPE)b.Type; p->Usage = b.Usage;
            p->Pool = (D3DPOOL)b.Pool; p->Size = b.Size; p->MultiSampleType = (D3DMULTISAMPLE_TYPE)b.MultiSampleType;
            p->Width = b.Width; p->Height = b.Height;
        }
        return hr;
    }
    STDMETHOD(LockRect)(D3DLOCKED_RECT *lr, const RECT *r, DWORD f) override
    {
        if (!lr) return D3DERR_INVALIDCALL;
        D8BridgeLockedRect b = {};
        HRESULT hr = D9_Surf_LockRect(m_d9, &b, r, f);
        if (SUCCEEDED(hr)) { lr->Pitch = b.Pitch; lr->pBits = b.pBits; }
        return hr;
    }
    STDMETHOD(UnlockRect)() override { return D9_Surf_UnlockRect(m_d9); }
};

class D3D8Volume final : public IDirect3DVolume8
{
public:
    LONG m_ref = 1;
    D3D8Device *m_dev;
    void *m_d9;
    D3D8Volume(D3D8Device *dev, void *d9);
    ~D3D8Volume();

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override
    {
        if (!ppv) return E_POINTER;
        if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirect3DVolume8)) { *ppv = this; AddRef(); return S_OK; }
        *ppv = NULL; return E_NOINTERFACE;
    }
    STDMETHOD_(ULONG, AddRef)() override { return InterlockedIncrement(&m_ref); }
    STDMETHOD_(ULONG, Release)() override { ULONG r = InterlockedDecrement(&m_ref); if (!r) delete this; return r; }
    STDMETHOD(GetDevice)(IDirect3DDevice8 **pp) override;
    STDMETHOD(SetPrivateData)(REFGUID g, const void *d, DWORD s, DWORD f) override { return D9_Res_SetPrivateData(m_d9, g, d, s, f); }
    STDMETHOD(GetPrivateData)(REFGUID g, void *d, DWORD *s) override { return D9_Res_GetPrivateData(m_d9, g, d, s); }
    STDMETHOD(FreePrivateData)(REFGUID g) override { return D9_Res_FreePrivateData(m_d9, g); }
    STDMETHOD(GetContainer)(REFIID, void **pp) override { if (pp) *pp = NULL; return E_NOINTERFACE; }
    STDMETHOD(GetDesc)(D3DVOLUME_DESC *p) override
    {
        if (!p) return D3DERR_INVALIDCALL;
        D8BridgeVolDesc b = {};
        HRESULT hr = D9_Vol_GetDesc(m_d9, &b);
        if (SUCCEEDED(hr))
        {
            p->Format = (D3DFORMAT)b.Format; p->Type = (D3DRESOURCETYPE)b.Type; p->Usage = b.Usage;
            p->Pool = (D3DPOOL)b.Pool; p->Size = b.Size; p->Width = b.Width; p->Height = b.Height; p->Depth = b.Depth;
        }
        return hr;
    }
    STDMETHOD(LockBox)(D3DLOCKED_BOX *lb, const D3DBOX *box, DWORD f) override
    {
        if (!lb) return D3DERR_INVALIDCALL;
        D8BridgeLockedBox b = {};
        HRESULT hr = D9_Vol_LockBox(m_d9, &b, box, f);
        if (SUCCEEDED(hr)) { lb->RowPitch = b.RowPitch; lb->SlicePitch = b.SlicePitch; lb->pBits = b.pBits; }
        return hr;
    }
    STDMETHOD(UnlockBox)() override { return D9_Vol_UnlockBox(m_d9); }
};

class D3D8Texture final : public IDirect3DTexture8
{
public:
    LONG m_ref = 1;
    D3D8Device *m_dev;
    void *m_d9;
    D3D8Texture(D3D8Device *dev, void *d9);
    ~D3D8Texture();

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override
    {
        if (!ppv) return E_POINTER;
        if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirect3DResource8) ||
            IsEqualGUID(riid, IID_IDirect3DBaseTexture8) || IsEqualGUID(riid, IID_IDirect3DTexture8))
        { *ppv = this; AddRef(); return S_OK; }
        *ppv = NULL; return E_NOINTERFACE;
    }
    STDMETHOD_(ULONG, AddRef)() override { return InterlockedIncrement(&m_ref); }
    STDMETHOD_(ULONG, Release)() override { ULONG r = InterlockedDecrement(&m_ref); if (!r) delete this; return r; }
    STDMETHOD(GetDevice)(IDirect3DDevice8 **pp) override;
    STDMETHOD(SetPrivateData)(REFGUID g, const void *d, DWORD s, DWORD f) override { return D9_Res_SetPrivateData(m_d9, g, d, s, f); }
    STDMETHOD(GetPrivateData)(REFGUID g, void *d, DWORD *s) override { return D9_Res_GetPrivateData(m_d9, g, d, s); }
    STDMETHOD(FreePrivateData)(REFGUID g) override { return D9_Res_FreePrivateData(m_d9, g); }
    STDMETHOD_(DWORD, SetPriority)(DWORD p) override { return D9_Res_SetPriority(m_d9, p); }
    STDMETHOD_(DWORD, GetPriority)() override { return D9_Res_GetPriority(m_d9); }
    STDMETHOD_(void, PreLoad)() override { D9_Res_PreLoad(m_d9); }
    STDMETHOD_(D3DRESOURCETYPE, GetType)() override { return D3DRTYPE_TEXTURE; }
    STDMETHOD_(DWORD, SetLOD)(DWORD l) override { DWORD o = 0; D9_Tex_SetLOD(m_d9, l, &o); return o; }
    STDMETHOD_(DWORD, GetLOD)() override { return D9_Tex_GetLOD(m_d9); }
    STDMETHOD_(DWORD, GetLevelCount)() override { return D9_Tex_GetLevelCount(m_d9); }
    STDMETHOD(GetLevelDesc)(UINT l, D3DSURFACE_DESC *p) override
    {
        if (!p) return D3DERR_INVALIDCALL;
        D8BridgeSurfDesc b = {};
        HRESULT hr = D9_Tex2D_GetLevelDesc(m_d9, l, &b);
        if (SUCCEEDED(hr))
        {
            p->Format = (D3DFORMAT)b.Format; p->Type = (D3DRESOURCETYPE)b.Type; p->Usage = b.Usage;
            p->Pool = (D3DPOOL)b.Pool; p->Size = b.Size; p->MultiSampleType = (D3DMULTISAMPLE_TYPE)b.MultiSampleType;
            p->Width = b.Width; p->Height = b.Height;
        }
        return hr;
    }
    STDMETHOD(GetSurfaceLevel)(UINT l, IDirect3DSurface8 **pp) override
    {
        if (!pp) return D3DERR_INVALIDCALL;
        void *s9 = NULL;
        HRESULT hr = D9_Tex2D_GetSurfaceLevel(m_d9, l, &s9);
        if (FAILED(hr)) return hr;
        *pp = new (std::nothrow) D3D8Surface(m_dev, s9);
        if (!*pp) { D9_Release(s9); return E_OUTOFMEMORY; }
        return D3D_OK;
    }
    STDMETHOD(LockRect)(UINT l, D3DLOCKED_RECT *lr, const RECT *r, DWORD f) override
    {
        if (!lr) return D3DERR_INVALIDCALL;
        D8BridgeLockedRect b = {};
        HRESULT hr = D9_Tex2D_LockRect(m_d9, l, &b, r, f);
        if (SUCCEEDED(hr)) { lr->Pitch = b.Pitch; lr->pBits = b.pBits; }
        return hr;
    }
    STDMETHOD(UnlockRect)(UINT l) override { return D9_Tex2D_UnlockRect(m_d9, l); }
    STDMETHOD(AddDirtyRect)(const RECT *r) override { return D9_Tex2D_AddDirtyRect(m_d9, r); }
};

class D3D8CubeTexture final : public IDirect3DCubeTexture8
{
public:
    LONG m_ref = 1;
    D3D8Device *m_dev;
    void *m_d9;
    D3D8CubeTexture(D3D8Device *dev, void *d9);
    ~D3D8CubeTexture();

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override
    {
        if (!ppv) return E_POINTER;
        if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirect3DResource8) ||
            IsEqualGUID(riid, IID_IDirect3DBaseTexture8) || IsEqualGUID(riid, IID_IDirect3DCubeTexture8))
        { *ppv = this; AddRef(); return S_OK; }
        *ppv = NULL; return E_NOINTERFACE;
    }
    STDMETHOD_(ULONG, AddRef)() override { return InterlockedIncrement(&m_ref); }
    STDMETHOD_(ULONG, Release)() override { ULONG r = InterlockedDecrement(&m_ref); if (!r) delete this; return r; }
    STDMETHOD(GetDevice)(IDirect3DDevice8 **pp) override;
    STDMETHOD(SetPrivateData)(REFGUID g, const void *d, DWORD s, DWORD f) override { return D9_Res_SetPrivateData(m_d9, g, d, s, f); }
    STDMETHOD(GetPrivateData)(REFGUID g, void *d, DWORD *s) override { return D9_Res_GetPrivateData(m_d9, g, d, s); }
    STDMETHOD(FreePrivateData)(REFGUID g) override { return D9_Res_FreePrivateData(m_d9, g); }
    STDMETHOD_(DWORD, SetPriority)(DWORD p) override { return D9_Res_SetPriority(m_d9, p); }
    STDMETHOD_(DWORD, GetPriority)() override { return D9_Res_GetPriority(m_d9); }
    STDMETHOD_(void, PreLoad)() override { D9_Res_PreLoad(m_d9); }
    STDMETHOD_(D3DRESOURCETYPE, GetType)() override { return D3DRTYPE_CUBETEXTURE; }
    STDMETHOD_(DWORD, SetLOD)(DWORD l) override { DWORD o = 0; D9_Tex_SetLOD(m_d9, l, &o); return o; }
    STDMETHOD_(DWORD, GetLOD)() override { return D9_Tex_GetLOD(m_d9); }
    STDMETHOD_(DWORD, GetLevelCount)() override { return D9_Tex_GetLevelCount(m_d9); }
    STDMETHOD(GetLevelDesc)(UINT l, D3DSURFACE_DESC *p) override
    {
        if (!p) return D3DERR_INVALIDCALL;
        D8BridgeSurfDesc b = {};
        HRESULT hr = D9_Cube_GetLevelDesc(m_d9, l, &b);
        if (SUCCEEDED(hr))
        {
            p->Format = (D3DFORMAT)b.Format; p->Type = (D3DRESOURCETYPE)b.Type; p->Usage = b.Usage;
            p->Pool = (D3DPOOL)b.Pool; p->Size = b.Size; p->MultiSampleType = (D3DMULTISAMPLE_TYPE)b.MultiSampleType;
            p->Width = b.Width; p->Height = b.Height;
        }
        return hr;
    }
    STDMETHOD(GetCubeMapSurface)(D3DCUBEMAP_FACES f, UINT l, IDirect3DSurface8 **pp) override
    {
        if (!pp) return D3DERR_INVALIDCALL;
        void *s9 = NULL;
        HRESULT hr = D9_Cube_GetSurface(m_d9, (DWORD)f, l, &s9);
        if (FAILED(hr)) return hr;
        *pp = new (std::nothrow) D3D8Surface(m_dev, s9);
        if (!*pp) { D9_Release(s9); return E_OUTOFMEMORY; }
        return D3D_OK;
    }
    STDMETHOD(LockRect)(D3DCUBEMAP_FACES f, UINT l, D3DLOCKED_RECT *lr, const RECT *r, DWORD fl) override
    {
        if (!lr) return D3DERR_INVALIDCALL;
        D8BridgeLockedRect b = {};
        HRESULT hr = D9_Cube_LockRect(m_d9, (DWORD)f, l, &b, r, fl);
        if (SUCCEEDED(hr)) { lr->Pitch = b.Pitch; lr->pBits = b.pBits; }
        return hr;
    }
    STDMETHOD(UnlockRect)(D3DCUBEMAP_FACES f, UINT l) override { return D9_Cube_UnlockRect(m_d9, (DWORD)f, l); }
    STDMETHOD(AddDirtyRect)(D3DCUBEMAP_FACES f, const RECT *r) override { return D9_Cube_AddDirtyRect(m_d9, (DWORD)f, r); }
};

class D3D8VolumeTexture final : public IDirect3DVolumeTexture8
{
public:
    LONG m_ref = 1;
    D3D8Device *m_dev;
    void *m_d9;
    D3D8VolumeTexture(D3D8Device *dev, void *d9);
    ~D3D8VolumeTexture();

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override
    {
        if (!ppv) return E_POINTER;
        if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirect3DResource8) ||
            IsEqualGUID(riid, IID_IDirect3DBaseTexture8) || IsEqualGUID(riid, IID_IDirect3DVolumeTexture8))
        { *ppv = this; AddRef(); return S_OK; }
        *ppv = NULL; return E_NOINTERFACE;
    }
    STDMETHOD_(ULONG, AddRef)() override { return InterlockedIncrement(&m_ref); }
    STDMETHOD_(ULONG, Release)() override { ULONG r = InterlockedDecrement(&m_ref); if (!r) delete this; return r; }
    STDMETHOD(GetDevice)(IDirect3DDevice8 **pp) override;
    STDMETHOD(SetPrivateData)(REFGUID g, const void *d, DWORD s, DWORD f) override { return D9_Res_SetPrivateData(m_d9, g, d, s, f); }
    STDMETHOD(GetPrivateData)(REFGUID g, void *d, DWORD *s) override { return D9_Res_GetPrivateData(m_d9, g, d, s); }
    STDMETHOD(FreePrivateData)(REFGUID g) override { return D9_Res_FreePrivateData(m_d9, g); }
    STDMETHOD_(DWORD, SetPriority)(DWORD p) override { return D9_Res_SetPriority(m_d9, p); }
    STDMETHOD_(DWORD, GetPriority)() override { return D9_Res_GetPriority(m_d9); }
    STDMETHOD_(void, PreLoad)() override { D9_Res_PreLoad(m_d9); }
    STDMETHOD_(D3DRESOURCETYPE, GetType)() override { return D3DRTYPE_VOLUMETEXTURE; }
    STDMETHOD_(DWORD, SetLOD)(DWORD l) override { DWORD o = 0; D9_Tex_SetLOD(m_d9, l, &o); return o; }
    STDMETHOD_(DWORD, GetLOD)() override { return D9_Tex_GetLOD(m_d9); }
    STDMETHOD_(DWORD, GetLevelCount)() override { return D9_Tex_GetLevelCount(m_d9); }
    STDMETHOD(GetLevelDesc)(UINT l, D3DVOLUME_DESC *p) override
    {
        if (!p) return D3DERR_INVALIDCALL;
        D8BridgeVolDesc b = {};
        HRESULT hr = D9_VolTex_GetLevelDesc(m_d9, l, &b);
        if (SUCCEEDED(hr))
        {
            p->Format = (D3DFORMAT)b.Format; p->Type = (D3DRESOURCETYPE)b.Type; p->Usage = b.Usage;
            p->Pool = (D3DPOOL)b.Pool; p->Size = b.Size; p->Width = b.Width; p->Height = b.Height; p->Depth = b.Depth;
        }
        return hr;
    }
    STDMETHOD(GetVolumeLevel)(UINT l, IDirect3DVolume8 **pp) override
    {
        if (!pp) return D3DERR_INVALIDCALL;
        void *v9 = NULL;
        HRESULT hr = D9_VolTex_GetVolumeLevel(m_d9, l, &v9);
        if (FAILED(hr)) return hr;
        *pp = new (std::nothrow) D3D8Volume(m_dev, v9);
        if (!*pp) { D9_Release(v9); return E_OUTOFMEMORY; }
        return D3D_OK;
    }
    STDMETHOD(LockBox)(UINT l, D3DLOCKED_BOX *lb, const D3DBOX *box, DWORD f) override
    {
        if (!lb) return D3DERR_INVALIDCALL;
        D8BridgeLockedBox b = {};
        HRESULT hr = D9_VolTex_LockBox(m_d9, l, &b, box, f);
        if (SUCCEEDED(hr)) { lb->RowPitch = b.RowPitch; lb->SlicePitch = b.SlicePitch; lb->pBits = b.pBits; }
        return hr;
    }
    STDMETHOD(UnlockBox)(UINT l) override { return D9_VolTex_UnlockBox(m_d9, l); }
    STDMETHOD(AddDirtyBox)(const D3DBOX *b) override { return D9_VolTex_AddDirtyBox(m_d9, b); }
};

class D3D8VertexBuffer final : public IDirect3DVertexBuffer8
{
public:
    LONG m_ref = 1;
    D3D8Device *m_dev;
    void *m_d9;
    D3D8VertexBuffer(D3D8Device *dev, void *d9);
    ~D3D8VertexBuffer();

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override
    {
        if (!ppv) return E_POINTER;
        if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirect3DResource8) || IsEqualGUID(riid, IID_IDirect3DVertexBuffer8))
        { *ppv = this; AddRef(); return S_OK; }
        *ppv = NULL; return E_NOINTERFACE;
    }
    STDMETHOD_(ULONG, AddRef)() override { return InterlockedIncrement(&m_ref); }
    STDMETHOD_(ULONG, Release)() override { ULONG r = InterlockedDecrement(&m_ref); if (!r) delete this; return r; }
    STDMETHOD(GetDevice)(IDirect3DDevice8 **pp) override;
    STDMETHOD(SetPrivateData)(REFGUID g, const void *d, DWORD s, DWORD f) override { return D9_Res_SetPrivateData(m_d9, g, d, s, f); }
    STDMETHOD(GetPrivateData)(REFGUID g, void *d, DWORD *s) override { return D9_Res_GetPrivateData(m_d9, g, d, s); }
    STDMETHOD(FreePrivateData)(REFGUID g) override { return D9_Res_FreePrivateData(m_d9, g); }
    STDMETHOD_(DWORD, SetPriority)(DWORD p) override { return D9_Res_SetPriority(m_d9, p); }
    STDMETHOD_(DWORD, GetPriority)() override { return D9_Res_GetPriority(m_d9); }
    STDMETHOD_(void, PreLoad)() override { D9_Res_PreLoad(m_d9); }
    STDMETHOD_(D3DRESOURCETYPE, GetType)() override { return D3DRTYPE_VERTEXBUFFER; }
    STDMETHOD(Lock)(UINT off, UINT sz, BYTE **ppb, DWORD f) override { return D9_VB_Lock(m_d9, off, sz, ppb, f); }
    STDMETHOD(Unlock)() override { return D9_VB_Unlock(m_d9); }
    STDMETHOD(GetDesc)(D3DVERTEXBUFFER_DESC *p) override
    {
        if (!p) return D3DERR_INVALIDCALL;
        D8BridgeVBDesc b = {};
        HRESULT hr = D9_VB_GetDesc(m_d9, &b);
        if (SUCCEEDED(hr))
        {
            p->Format = (D3DFORMAT)b.Format; p->Type = (D3DRESOURCETYPE)b.Type; p->Usage = b.Usage;
            p->Pool = (D3DPOOL)b.Pool; p->Size = b.Size; p->FVF = b.FVF;
        }
        return hr;
    }
};

class D3D8IndexBuffer final : public IDirect3DIndexBuffer8
{
public:
    LONG m_ref = 1;
    D3D8Device *m_dev;
    void *m_d9;
    D3D8IndexBuffer(D3D8Device *dev, void *d9);
    ~D3D8IndexBuffer();

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override
    {
        if (!ppv) return E_POINTER;
        if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirect3DResource8) || IsEqualGUID(riid, IID_IDirect3DIndexBuffer8))
        { *ppv = this; AddRef(); return S_OK; }
        *ppv = NULL; return E_NOINTERFACE;
    }
    STDMETHOD_(ULONG, AddRef)() override { return InterlockedIncrement(&m_ref); }
    STDMETHOD_(ULONG, Release)() override { ULONG r = InterlockedDecrement(&m_ref); if (!r) delete this; return r; }
    STDMETHOD(GetDevice)(IDirect3DDevice8 **pp) override;
    STDMETHOD(SetPrivateData)(REFGUID g, const void *d, DWORD s, DWORD f) override { return D9_Res_SetPrivateData(m_d9, g, d, s, f); }
    STDMETHOD(GetPrivateData)(REFGUID g, void *d, DWORD *s) override { return D9_Res_GetPrivateData(m_d9, g, d, s); }
    STDMETHOD(FreePrivateData)(REFGUID g) override { return D9_Res_FreePrivateData(m_d9, g); }
    STDMETHOD_(DWORD, SetPriority)(DWORD p) override { return D9_Res_SetPriority(m_d9, p); }
    STDMETHOD_(DWORD, GetPriority)() override { return D9_Res_GetPriority(m_d9); }
    STDMETHOD_(void, PreLoad)() override { D9_Res_PreLoad(m_d9); }
    STDMETHOD_(D3DRESOURCETYPE, GetType)() override { return D3DRTYPE_INDEXBUFFER; }
    STDMETHOD(Lock)(UINT off, UINT sz, BYTE **ppb, DWORD f) override { return D9_IB_Lock(m_d9, off, sz, ppb, f); }
    STDMETHOD(Unlock)() override { return D9_IB_Unlock(m_d9); }
    STDMETHOD(GetDesc)(D3DINDEXBUFFER_DESC *p) override
    {
        if (!p) return D3DERR_INVALIDCALL;
        D8BridgeIBDesc b = {};
        HRESULT hr = D9_IB_GetDesc(m_d9, &b);
        if (SUCCEEDED(hr))
        {
            p->Format = (D3DFORMAT)b.Format; p->Type = (D3DRESOURCETYPE)b.Type; p->Usage = b.Usage;
            p->Pool = (D3DPOOL)b.Pool; p->Size = b.Size;
        }
        return hr;
    }
};

class D3D8SwapChain final : public IDirect3DSwapChain8
{
public:
    LONG m_ref = 1;
    D3D8Device *m_dev;
    void *m_d9;
    D3D8SwapChain(D3D8Device *dev, void *d9);
    ~D3D8SwapChain();

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override
    {
        if (!ppv) return E_POINTER;
        if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirect3DSwapChain8)) { *ppv = this; AddRef(); return S_OK; }
        *ppv = NULL; return E_NOINTERFACE;
    }
    STDMETHOD_(ULONG, AddRef)() override { return InterlockedIncrement(&m_ref); }
    STDMETHOD_(ULONG, Release)() override { ULONG r = InterlockedDecrement(&m_ref); if (!r) delete this; return r; }
    STDMETHOD(Present)(const RECT *s, const RECT *d, HWND h, const RGNDATA *rg) override { return D9_SC_Present(m_d9, s, d, h, rg); }
    STDMETHOD(GetBackBuffer)(UINT bb, D3DBACKBUFFER_TYPE type, IDirect3DSurface8 **pp) override
    {
        if (!pp) return D3DERR_INVALIDCALL;
        void *s9 = NULL;
        HRESULT hr = D9_SC_GetBackBuffer(m_d9, bb, (DWORD)type, &s9);
        if (FAILED(hr)) return hr;
        *pp = new (std::nothrow) D3D8Surface(m_dev, s9);
        if (!*pp) { D9_Release(s9); return E_OUTOFMEMORY; }
        return D3D_OK;
    }
};

static void *UnwrapBaseTex(IDirect3DBaseTexture8 *bt)
{
    if (!bt) return NULL;
    D3DRESOURCETYPE t = bt->GetType();
    if (t == D3DRTYPE_TEXTURE) return ((D3D8Texture *)bt)->m_d9;
    if (t == D3DRTYPE_CUBETEXTURE) return ((D3D8CubeTexture *)bt)->m_d9;
    if (t == D3DRTYPE_VOLUMETEXTURE) return ((D3D8VolumeTexture *)bt)->m_d9;
    return NULL;
}

class D3D8Device final : public IDirect3DDevice8
{
public:
    LONG m_ref = 1;
    D3D8Instance *m_d3d8;
    void *m_d9;
    DWORD m_cur_vs = 0;
    DWORD m_cur_ps = 0;
    UINT m_base_vertex = 0;
    IDirect3DBaseTexture8 *m_textures[8] = {};
    D3D8VertexBuffer *m_streams[16] = {};
    UINT m_strides[16] = {};
    D3D8IndexBuffer *m_ib = NULL;
    D3D8VSHandle m_vs[D3D8_MAX_HANDLES] = {};
    D3D8PSHandle m_ps[D3D8_MAX_HANDLES] = {};
    D3D8SBHandle m_sb[D3D8_MAX_HANDLES] = {};

    D3D8Device(D3D8Instance *d3d8, void *d9);
    ~D3D8Device();

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override
    {
        if (!ppv) return E_POINTER;
        if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirect3DDevice8)) { *ppv = this; AddRef(); return S_OK; }
        *ppv = NULL; return E_NOINTERFACE;
    }
    STDMETHOD_(ULONG, AddRef)() override { return InterlockedIncrement(&m_ref); }
    STDMETHOD_(ULONG, Release)() override { ULONG r = InterlockedDecrement(&m_ref); if (!r) delete this; return r; }

    STDMETHOD(TestCooperativeLevel)() override { return D9_Dev_TestCooperativeLevel(m_d9); }
    STDMETHOD_(UINT, GetAvailableTextureMem)() override { return D9_Dev_GetAvailableTextureMem(m_d9); }
    STDMETHOD(ResourceManagerDiscardBytes)(DWORD) override { return D9_Dev_EvictManagedResources(m_d9); }
    STDMETHOD(GetDirect3D)(IDirect3D8 **pp) override;
    STDMETHOD(GetDeviceCaps)(D3DCAPS8 *p) override { return D9_Dev_GetDeviceCaps8(m_d9, p, sizeof(*p)); }
    STDMETHOD(GetDisplayMode)(D3DDISPLAYMODE *p) override
    {
        if (!p) return D3DERR_INVALIDCALL;
        D8BridgeMode m = {};
        HRESULT hr = D9_Dev_GetDisplayMode(m_d9, &m);
        if (SUCCEEDED(hr)) { p->Width = m.Width; p->Height = m.Height; p->RefreshRate = m.RefreshRate; p->Format = (D3DFORMAT)m.Format; }
        return hr;
    }
    STDMETHOD(GetCreationParameters)(D3DDEVICE_CREATION_PARAMETERS *p) override { return D9_Dev_GetCreationParameters(m_d9, p); }
    STDMETHOD(SetCursorProperties)(UINT x, UINT y, IDirect3DSurface8 *s) override { return D9_Dev_SetCursorProperties(m_d9, x, y, s ? ((D3D8Surface *)s)->m_d9 : NULL); }
    STDMETHOD_(void, SetCursorPosition)(UINT x, UINT y, DWORD f) override { D9_Dev_SetCursorPosition(m_d9, (int)x, (int)y, f); }
    STDMETHOD_(BOOL, ShowCursor)(BOOL b) override { return D9_Dev_ShowCursor(m_d9, b); }

    static void PackPP(const D3DPRESENT_PARAMETERS &in, D8BridgePP &out)
    {
        out.BackBufferWidth = in.BackBufferWidth; out.BackBufferHeight = in.BackBufferHeight;
        out.BackBufferFormat = (DWORD)in.BackBufferFormat; out.BackBufferCount = in.BackBufferCount;
        out.MultiSampleType = (DWORD)in.MultiSampleType; out.SwapEffect = (DWORD)in.SwapEffect;
        out.hDeviceWindow = in.hDeviceWindow; out.Windowed = in.Windowed;
        out.EnableAutoDepthStencil = in.EnableAutoDepthStencil; out.AutoDepthStencilFormat = (DWORD)in.AutoDepthStencilFormat;
        out.Flags = in.Flags; out.FullScreen_RefreshRateInHz = in.FullScreen_RefreshRateInHz;
        out.PresentationInterval = in.FullScreen_PresentationInterval;
    }
    static void UnpackPP(const D8BridgePP &in, D3DPRESENT_PARAMETERS &out)
    {
        out.BackBufferWidth = in.BackBufferWidth; out.BackBufferHeight = in.BackBufferHeight;
        out.BackBufferFormat = (D3DFORMAT)in.BackBufferFormat; out.BackBufferCount = in.BackBufferCount;
        out.MultiSampleType = (D3DMULTISAMPLE_TYPE)in.MultiSampleType; out.SwapEffect = (D3DSWAPEFFECT)in.SwapEffect;
        out.hDeviceWindow = in.hDeviceWindow; out.Windowed = in.Windowed;
        out.EnableAutoDepthStencil = in.EnableAutoDepthStencil; out.AutoDepthStencilFormat = (D3DFORMAT)in.AutoDepthStencilFormat;
        out.Flags = in.Flags; out.FullScreen_RefreshRateInHz = in.FullScreen_RefreshRateInHz;
        out.FullScreen_PresentationInterval = in.PresentationInterval;
    }

    STDMETHOD(CreateAdditionalSwapChain)(D3DPRESENT_PARAMETERS *pp, IDirect3DSwapChain8 **out) override
    {
        if (!pp || !out) return D3DERR_INVALIDCALL;
        D8BridgePP b = {}; PackPP(*pp, b);
        void *sc9 = NULL;
        HRESULT hr = D9_Dev_CreateAdditionalSwapChain(m_d9, &b, &sc9);
        if (FAILED(hr)) return hr;
        UnpackPP(b, *pp);
        *out = new (std::nothrow) D3D8SwapChain(this, sc9);
        if (!*out) { D9_Release(sc9); return E_OUTOFMEMORY; }
        return D3D_OK;
    }
    STDMETHOD(Reset)(D3DPRESENT_PARAMETERS *pp) override
    {
        if (!pp) return D3DERR_INVALIDCALL;
        D8BridgePP b = {}; PackPP(*pp, b);
        HRESULT hr = D9_Dev_Reset(m_d9, &b);
        if (SUCCEEDED(hr)) UnpackPP(b, *pp);
        return hr;
    }
    STDMETHOD(Present)(const RECT *s, const RECT *d, HWND h, const RGNDATA *rg) override { return D9_Dev_Present(m_d9, s, d, h, rg); }
    STDMETHOD(GetBackBuffer)(UINT bb, D3DBACKBUFFER_TYPE t, IDirect3DSurface8 **pp) override
    {
        if (!pp) return D3DERR_INVALIDCALL;
        void *s9 = NULL;
        HRESULT hr = D9_Dev_GetBackBuffer(m_d9, bb, (DWORD)t, &s9);
        if (FAILED(hr)) return hr;
        *pp = new (std::nothrow) D3D8Surface(this, s9);
        if (!*pp) { D9_Release(s9); return E_OUTOFMEMORY; }
        return D3D_OK;
    }
    STDMETHOD(GetRasterStatus)(D3DRASTER_STATUS *p) override { return D9_Dev_GetRasterStatus(m_d9, p); }
    STDMETHOD_(void, SetGammaRamp)(DWORD f, const D3DGAMMARAMP *r) override { D9_Dev_SetGammaRamp(m_d9, f, r); }
    STDMETHOD_(void, GetGammaRamp)(D3DGAMMARAMP *r) override { D9_Dev_GetGammaRamp(m_d9, r); }

    STDMETHOD(CreateTexture)(UINT w, UINT h, UINT lv, DWORD u, D3DFORMAT f, D3DPOOL p, IDirect3DTexture8 **pp) override
    {
        if (!pp) return D3DERR_INVALIDCALL;
        void *t9 = NULL;
        HRESULT hr = D9_Dev_CreateTexture(m_d9, w, h, lv, u, (DWORD)f, (DWORD)p, &t9);
        if (FAILED(hr)) return hr;
        *pp = new (std::nothrow) D3D8Texture(this, t9);
        if (!*pp) { D9_Release(t9); return E_OUTOFMEMORY; }
        return D3D_OK;
    }
    STDMETHOD(CreateVolumeTexture)(UINT w, UINT h, UINT d, UINT lv, DWORD u, D3DFORMAT f, D3DPOOL p, IDirect3DVolumeTexture8 **pp) override
    {
        if (!pp) return D3DERR_INVALIDCALL;
        void *t9 = NULL;
        HRESULT hr = D9_Dev_CreateVolumeTexture(m_d9, w, h, d, lv, u, (DWORD)f, (DWORD)p, &t9);
        if (FAILED(hr)) return hr;
        *pp = new (std::nothrow) D3D8VolumeTexture(this, t9);
        if (!*pp) { D9_Release(t9); return E_OUTOFMEMORY; }
        return D3D_OK;
    }
    STDMETHOD(CreateCubeTexture)(UINT e, UINT lv, DWORD u, D3DFORMAT f, D3DPOOL p, IDirect3DCubeTexture8 **pp) override
    {
        if (!pp) return D3DERR_INVALIDCALL;
        void *t9 = NULL;
        HRESULT hr = D9_Dev_CreateCubeTexture(m_d9, e, lv, u, (DWORD)f, (DWORD)p, &t9);
        if (FAILED(hr)) return hr;
        *pp = new (std::nothrow) D3D8CubeTexture(this, t9);
        if (!*pp) { D9_Release(t9); return E_OUTOFMEMORY; }
        return D3D_OK;
    }
    STDMETHOD(CreateVertexBuffer)(UINT len, DWORD u, DWORD fvf, D3DPOOL p, IDirect3DVertexBuffer8 **pp) override
    {
        if (!pp) return D3DERR_INVALIDCALL;
        void *vb9 = NULL;
        HRESULT hr = D9_Dev_CreateVertexBuffer(m_d9, len, u, fvf, (DWORD)p, &vb9);
        if (FAILED(hr)) return hr;
        *pp = new (std::nothrow) D3D8VertexBuffer(this, vb9);
        if (!*pp) { D9_Release(vb9); return E_OUTOFMEMORY; }
        return D3D_OK;
    }
    STDMETHOD(CreateIndexBuffer)(UINT len, DWORD u, D3DFORMAT f, D3DPOOL p, IDirect3DIndexBuffer8 **pp) override
    {
        if (!pp) return D3DERR_INVALIDCALL;
        void *ib9 = NULL;
        HRESULT hr = D9_Dev_CreateIndexBuffer(m_d9, len, u, (DWORD)f, (DWORD)p, &ib9);
        if (FAILED(hr)) return hr;
        *pp = new (std::nothrow) D3D8IndexBuffer(this, ib9);
        if (!*pp) { D9_Release(ib9); return E_OUTOFMEMORY; }
        return D3D_OK;
    }
    STDMETHOD(CreateRenderTarget)(UINT w, UINT h, D3DFORMAT f, D3DMULTISAMPLE_TYPE ms, BOOL lockable, IDirect3DSurface8 **pp) override
    {
        if (!pp) return D3DERR_INVALIDCALL;
        void *s9 = NULL;
        HRESULT hr = D9_Dev_CreateRenderTarget(m_d9, w, h, (DWORD)f, (DWORD)ms, lockable, &s9);
        if (FAILED(hr)) return hr;
        *pp = new (std::nothrow) D3D8Surface(this, s9);
        if (!*pp) { D9_Release(s9); return E_OUTOFMEMORY; }
        return D3D_OK;
    }
    STDMETHOD(CreateDepthStencilSurface)(UINT w, UINT h, D3DFORMAT f, D3DMULTISAMPLE_TYPE ms, IDirect3DSurface8 **pp) override
    {
        if (!pp) return D3DERR_INVALIDCALL;
        void *s9 = NULL;
        HRESULT hr = D9_Dev_CreateDepthStencilSurface(m_d9, w, h, (DWORD)f, (DWORD)ms, &s9);
        if (FAILED(hr)) return hr;
        *pp = new (std::nothrow) D3D8Surface(this, s9);
        if (!*pp) { D9_Release(s9); return E_OUTOFMEMORY; }
        return D3D_OK;
    }
    STDMETHOD(CreateImageSurface)(UINT w, UINT h, D3DFORMAT f, IDirect3DSurface8 **pp) override
    {
        if (!pp) return D3DERR_INVALIDCALL;
        void *s9 = NULL;
        HRESULT hr = D9_Dev_CreateImageSurface(m_d9, w, h, (DWORD)f, &s9);
        if (FAILED(hr)) return hr;
        *pp = new (std::nothrow) D3D8Surface(this, s9);
        if (!*pp) { D9_Release(s9); return E_OUTOFMEMORY; }
        return D3D_OK;
    }
    STDMETHOD(CopyRects)(IDirect3DSurface8 *src, const RECT *rects, UINT count, IDirect3DSurface8 *dst, const POINT *pts) override
    {
        return D9_Dev_CopyRects(m_d9, src ? ((D3D8Surface *)src)->m_d9 : NULL, rects, count, dst ? ((D3D8Surface *)dst)->m_d9 : NULL, pts);
    }
    STDMETHOD(UpdateTexture)(IDirect3DBaseTexture8 *src, IDirect3DBaseTexture8 *dst) override
    {
        return D9_Dev_UpdateTexture(m_d9, UnwrapBaseTex(src), UnwrapBaseTex(dst));
    }
    STDMETHOD(GetFrontBuffer)(IDirect3DSurface8 *dst) override { return D9_Dev_GetFrontBuffer(m_d9, dst ? ((D3D8Surface *)dst)->m_d9 : NULL); }
    STDMETHOD(SetRenderTarget)(IDirect3DSurface8 *rt, IDirect3DSurface8 *ds) override
    {
        return D9_Dev_SetRenderTarget(m_d9, rt ? ((D3D8Surface *)rt)->m_d9 : NULL, ds ? ((D3D8Surface *)ds)->m_d9 : NULL);
    }
    STDMETHOD(GetRenderTarget)(IDirect3DSurface8 **pp) override
    {
        if (!pp) return D3DERR_INVALIDCALL;
        void *s9 = NULL;
        HRESULT hr = D9_Dev_GetRenderTarget(m_d9, &s9);
        if (FAILED(hr)) return hr;
        *pp = new (std::nothrow) D3D8Surface(this, s9);
        if (!*pp) { D9_Release(s9); return E_OUTOFMEMORY; }
        return D3D_OK;
    }
    STDMETHOD(GetDepthStencilSurface)(IDirect3DSurface8 **pp) override
    {
        if (!pp) return D3DERR_INVALIDCALL;
        void *s9 = NULL;
        HRESULT hr = D9_Dev_GetDepthStencilSurface(m_d9, &s9);
        if (FAILED(hr)) return hr;
        *pp = new (std::nothrow) D3D8Surface(this, s9);
        if (!*pp) { D9_Release(s9); return E_OUTOFMEMORY; }
        return D3D_OK;
    }
    STDMETHOD(BeginScene)() override { return D9_Dev_BeginScene(m_d9); }
    STDMETHOD(EndScene)() override { return D9_Dev_EndScene(m_d9); }
    STDMETHOD(Clear)(DWORD c, const D3DRECT *r, DWORD f, D3DCOLOR col, float z, DWORD s) override { return D9_Dev_Clear(m_d9, c, r, f, col, z, s); }
    STDMETHOD(SetTransform)(D3DTRANSFORMSTATETYPE s, const D3DMATRIX *m) override { return D9_Dev_SetTransform(m_d9, (DWORD)s, m); }
    STDMETHOD(GetTransform)(D3DTRANSFORMSTATETYPE s, D3DMATRIX *m) override { return D9_Dev_GetTransform(m_d9, (DWORD)s, m); }
    STDMETHOD(MultiplyTransform)(D3DTRANSFORMSTATETYPE s, const D3DMATRIX *m) override { return D9_Dev_MultiplyTransform(m_d9, (DWORD)s, m); }
    STDMETHOD(SetViewport)(const D3DVIEWPORT8 *vp) override { return D9_Dev_SetViewport(m_d9, vp); }
    STDMETHOD(GetViewport)(D3DVIEWPORT8 *vp) override { return D9_Dev_GetViewport(m_d9, vp); }
    STDMETHOD(SetMaterial)(const D3DMATERIAL8 *m) override { return D9_Dev_SetMaterial(m_d9, m); }
    STDMETHOD(GetMaterial)(D3DMATERIAL8 *m) override { return D9_Dev_GetMaterial(m_d9, m); }
    STDMETHOD(SetLight)(DWORD i, const D3DLIGHT8 *l) override { return D9_Dev_SetLight(m_d9, i, l); }
    STDMETHOD(GetLight)(DWORD i, D3DLIGHT8 *l) override { return D9_Dev_GetLight(m_d9, i, l); }
    STDMETHOD(LightEnable)(DWORD i, BOOL e) override { return D9_Dev_LightEnable(m_d9, i, e); }
    STDMETHOD(GetLightEnable)(DWORD i, BOOL *e) override { return D9_Dev_GetLightEnable(m_d9, i, e); }
    STDMETHOD(SetClipPlane)(DWORD i, const float *p) override { return D9_Dev_SetClipPlane(m_d9, i, p); }
    STDMETHOD(GetClipPlane)(DWORD i, float *p) override { return D9_Dev_GetClipPlane(m_d9, i, p); }
    STDMETHOD(SetRenderState)(D3DRENDERSTATETYPE s, DWORD v) override { return D9_Dev_SetRenderState(m_d9, (DWORD)s, v); }
    STDMETHOD(GetRenderState)(D3DRENDERSTATETYPE s, DWORD *v) override { return D9_Dev_GetRenderState(m_d9, (DWORD)s, v); }
    STDMETHOD(BeginStateBlock)() override { return D9_Dev_BeginStateBlock(m_d9); }
    STDMETHOD(EndStateBlock)(DWORD *pToken) override
    {
        if (!pToken) return D3DERR_INVALIDCALL;
        void *sb = NULL;
        HRESULT hr = D9_Dev_EndStateBlock(m_d9, &sb);
        if (FAILED(hr)) return hr;
        for (UINT i = 1; i < D3D8_MAX_HANDLES; ++i)
        {
            if (!m_sb[i].used) { m_sb[i].used = true; m_sb[i].sb = sb; *pToken = i; return D3D_OK; }
        }
        D9_Release(sb);
        return E_OUTOFMEMORY;
    }
    STDMETHOD(ApplyStateBlock)(DWORD tok) override { return (tok > 0 && tok < D3D8_MAX_HANDLES && m_sb[tok].used) ? D9_SB_Apply(m_sb[tok].sb) : D3DERR_INVALIDCALL; }
    STDMETHOD(CaptureStateBlock)(DWORD tok) override { return (tok > 0 && tok < D3D8_MAX_HANDLES && m_sb[tok].used) ? D9_SB_Capture(m_sb[tok].sb) : D3DERR_INVALIDCALL; }
    STDMETHOD(DeleteStateBlock)(DWORD tok) override
    {
        if (tok == 0 || tok >= D3D8_MAX_HANDLES || !m_sb[tok].used) return D3DERR_INVALIDCALL;
        D9_Release(m_sb[tok].sb);
        m_sb[tok].sb = NULL; m_sb[tok].used = false;
        return D3D_OK;
    }
    STDMETHOD(CreateStateBlock)(D3DSTATEBLOCKTYPE type, DWORD *pToken) override
    {
        if (!pToken) return D3DERR_INVALIDCALL;
        void *sb = NULL;
        HRESULT hr = D9_Dev_CreateStateBlock(m_d9, (DWORD)type, &sb);
        if (FAILED(hr)) return hr;
        for (UINT i = 1; i < D3D8_MAX_HANDLES; ++i)
        {
            if (!m_sb[i].used) { m_sb[i].used = true; m_sb[i].sb = sb; *pToken = i; return D3D_OK; }
        }
        D9_Release(sb);
        return E_OUTOFMEMORY;
    }
    STDMETHOD(SetClipStatus)(const D3DCLIPSTATUS8 *) override { return D3D_OK; }
    STDMETHOD(GetClipStatus)(D3DCLIPSTATUS8 *p) override { if (p) memset(p, 0, sizeof(*p)); return D3D_OK; }
    STDMETHOD(GetTexture)(DWORD stage, IDirect3DBaseTexture8 **pp) override
    {
        if (!pp || stage >= 8) return D3DERR_INVALIDCALL;
        *pp = m_textures[stage];
        if (*pp) (*pp)->AddRef();
        return D3D_OK;
    }
    STDMETHOD(SetTexture)(DWORD stage, IDirect3DBaseTexture8 *tex) override
    {
        if (stage >= 8) return D3DERR_INVALIDCALL;
        if (tex) tex->AddRef();
        if (m_textures[stage]) m_textures[stage]->Release();
        m_textures[stage] = tex;
        return D9_Dev_SetTexture(m_d9, stage, UnwrapBaseTex(tex));
    }
    STDMETHOD(GetTextureStageState)(DWORD s, D3DTEXTURESTAGESTATETYPE t, DWORD *v) override { return D9_Dev_GetTextureStageState(m_d9, s, (DWORD)t, v); }
    STDMETHOD(SetTextureStageState)(DWORD s, D3DTEXTURESTAGESTATETYPE t, DWORD v) override { return D9_Dev_SetTextureStageState(m_d9, s, (DWORD)t, v); }
    STDMETHOD(ValidateDevice)(DWORD *p) override { return D9_Dev_ValidateDevice(m_d9, p); }
    STDMETHOD(GetInfo)(DWORD, void *p, DWORD sz) override { if (p && sz) memset(p, 0, sz); return S_FALSE; }
    STDMETHOD(SetPaletteEntries)(UINT, const PALETTEENTRY *) override { return D3D_OK; }
    STDMETHOD(GetPaletteEntries)(UINT, PALETTEENTRY *) override { return D3D_OK; }
    STDMETHOD(SetCurrentTexturePalette)(UINT) override { return D3D_OK; }
    STDMETHOD(GetCurrentTexturePalette)(UINT *p) override { if (p) *p = 0; return D3D_OK; }
    STDMETHOD(DrawPrimitive)(D3DPRIMITIVETYPE pt, UINT sv, UINT pc) override { return D9_Dev_DrawPrimitive(m_d9, (DWORD)pt, sv, pc); }
    STDMETHOD(DrawIndexedPrimitive)(D3DPRIMITIVETYPE pt, UINT mv, UINT nv, UINT si, UINT pc) override
    {
        return D9_Dev_DrawIndexedPrimitive(m_d9, (DWORD)pt, (INT)m_base_vertex, mv, nv, si, pc);
    }
    STDMETHOD(DrawPrimitiveUP)(D3DPRIMITIVETYPE pt, UINT pc, const void *d, UINT s) override { return D9_Dev_DrawPrimitiveUP(m_d9, (DWORD)pt, pc, d, s); }
    STDMETHOD(DrawIndexedPrimitiveUP)(D3DPRIMITIVETYPE pt, UINT mv, UINT nv, UINT pc, const void *idx, D3DFORMAT ifmt, const void *d, UINT s) override
    {
        return D9_Dev_DrawIndexedPrimitiveUP(m_d9, (DWORD)pt, mv, nv, pc, idx, (DWORD)ifmt, d, s);
    }
    STDMETHOD(ProcessVertices)(UINT, UINT, UINT, IDirect3DVertexBuffer8 *, DWORD) override { return D3DERR_INVALIDCALL; }
    STDMETHOD(CreateVertexShader)(const DWORD *decl, const DWORD *func, DWORD *out_handle, DWORD) override
    {
        if (!decl || !out_handle) return D3DERR_INVALIDCALL;
        void *vd = NULL, *vs = NULL;
        HRESULT hr = D9_Dev_CreateVertexShader8(m_d9, decl, func, &vd, &vs);
        if (FAILED(hr)) return hr;
        for (UINT i = 1; i < D3D8_MAX_HANDLES; ++i)
        {
            if (!m_vs[i].used)
            {
                m_vs[i].used = true; m_vs[i].vdecl = vd; m_vs[i].vs = vs;
                *out_handle = (i << 1) | 1u; /* Bit 0 set distinguishes VS handle from FVF */
                return D3D_OK;
            }
        }
        D9_Release(vs); D9_Release(vd);
        return E_OUTOFMEMORY;
    }
    STDMETHOD(SetVertexShader)(DWORD handle) override
    {
        m_cur_vs = handle;
        if (handle & 1u)
        {
            UINT idx = handle >> 1;
            if (idx == 0 || idx >= D3D8_MAX_HANDLES || !m_vs[idx].used) return D3DERR_INVALIDCALL;
            return D9_Dev_SetVertexDeclAndShader(m_d9, m_vs[idx].vdecl, m_vs[idx].vs);
        }
        return D9_Dev_SetFVF(m_d9, handle);
    }
    STDMETHOD(GetVertexShader)(DWORD *p) override { if (!p) return D3DERR_INVALIDCALL; *p = m_cur_vs; return D3D_OK; }
    STDMETHOD(DeleteVertexShader)(DWORD handle) override
    {
        if (!(handle & 1u)) return D3DERR_INVALIDCALL;
        UINT idx = handle >> 1;
        if (idx == 0 || idx >= D3D8_MAX_HANDLES || !m_vs[idx].used) return D3DERR_INVALIDCALL;
        D9_Release(m_vs[idx].vs); D9_Release(m_vs[idx].vdecl);
        m_vs[idx].vs = m_vs[idx].vdecl = NULL; m_vs[idx].used = false;
        return D3D_OK;
    }
    STDMETHOD(SetVertexShaderConstant)(DWORD r, const void *d, DWORD c) override { return D9_Dev_SetVertexShaderConstantF(m_d9, r, (const float *)d, c); }
    STDMETHOD(GetVertexShaderConstant)(DWORD r, void *d, DWORD c) override { return D9_Dev_GetVertexShaderConstantF(m_d9, r, (float *)d, c); }
    STDMETHOD(GetVertexShaderDeclaration)(DWORD, void *, DWORD *sz) override { if (sz) *sz = 0; return D3D_OK; }
    STDMETHOD(GetVertexShaderFunction)(DWORD, void *, DWORD *sz) override { if (sz) *sz = 0; return D3D_OK; }
    STDMETHOD(SetStreamSource)(UINT num, IDirect3DVertexBuffer8 *vb, UINT stride) override
    {
        if (num >= 16) return D3DERR_INVALIDCALL;
        if (vb) vb->AddRef();
        if (m_streams[num]) m_streams[num]->Release();
        m_streams[num] = (D3D8VertexBuffer *)vb;
        m_strides[num] = stride;
        return D9_Dev_SetStreamSource(m_d9, num, vb ? ((D3D8VertexBuffer *)vb)->m_d9 : NULL, stride);
    }
    STDMETHOD(GetStreamSource)(UINT num, IDirect3DVertexBuffer8 **vb, UINT *stride) override
    {
        if (num >= 16 || !vb) return D3DERR_INVALIDCALL;
        *vb = m_streams[num];
        if (*vb) (*vb)->AddRef();
        if (stride) *stride = m_strides[num];
        return D3D_OK;
    }
    STDMETHOD(SetIndices)(IDirect3DIndexBuffer8 *ib, UINT base_v) override
    {
        if (ib) ib->AddRef();
        if (m_ib) m_ib->Release();
        m_ib = (D3D8IndexBuffer *)ib;
        m_base_vertex = base_v;
        return D9_Dev_SetIndices(m_d9, ib ? ((D3D8IndexBuffer *)ib)->m_d9 : NULL);
    }
    STDMETHOD(GetIndices)(IDirect3DIndexBuffer8 **ib, UINT *base_v) override
    {
        if (!ib) return D3DERR_INVALIDCALL;
        *ib = m_ib;
        if (*ib) (*ib)->AddRef();
        if (base_v) *base_v = m_base_vertex;
        return D3D_OK;
    }
    STDMETHOD(CreatePixelShader)(const DWORD *func, DWORD *out_handle) override
    {
        if (!func || !out_handle) return D3DERR_INVALIDCALL;
        void *ps = NULL;
        HRESULT hr = D9_Dev_CreatePixelShader(m_d9, func, &ps);
        if (FAILED(hr)) return hr;
        for (UINT i = 1; i < D3D8_MAX_HANDLES; ++i)
        {
            if (!m_ps[i].used) { m_ps[i].used = true; m_ps[i].ps = ps; *out_handle = i; return D3D_OK; }
        }
        D9_Release(ps);
        return E_OUTOFMEMORY;
    }
    STDMETHOD(SetPixelShader)(DWORD handle) override
    {
        m_cur_ps = handle;
        if (handle == 0) return D9_Dev_SetPixelShader(m_d9, NULL);
        if (handle >= D3D8_MAX_HANDLES || !m_ps[handle].used) return D3DERR_INVALIDCALL;
        return D9_Dev_SetPixelShader(m_d9, m_ps[handle].ps);
    }
    STDMETHOD(GetPixelShader)(DWORD *p) override { if (!p) return D3DERR_INVALIDCALL; *p = m_cur_ps; return D3D_OK; }
    STDMETHOD(DeletePixelShader)(DWORD handle) override
    {
        if (handle == 0 || handle >= D3D8_MAX_HANDLES || !m_ps[handle].used) return D3DERR_INVALIDCALL;
        D9_Release(m_ps[handle].ps);
        m_ps[handle].ps = NULL; m_ps[handle].used = false;
        return D3D_OK;
    }
    STDMETHOD(SetPixelShaderConstant)(DWORD r, const void *d, DWORD c) override { return D9_Dev_SetPixelShaderConstantF(m_d9, r, (const float *)d, c); }
    STDMETHOD(GetPixelShaderConstant)(DWORD r, void *d, DWORD c) override { return D9_Dev_GetPixelShaderConstantF(m_d9, r, (float *)d, c); }
    STDMETHOD(GetPixelShaderFunction)(DWORD, void *, DWORD *sz) override { if (sz) *sz = 0; return D3D_OK; }
    STDMETHOD(DrawRectPatch)(UINT, const float *, const D3DRECTPATCH_INFO *) override { return D3DERR_INVALIDCALL; }
    STDMETHOD(DrawTriPatch)(UINT, const float *, const D3DTRIPATCH_INFO *) override { return D3DERR_INVALIDCALL; }
    STDMETHOD(DeletePatch)(UINT) override { return D3D_OK; }
};

class D3D8Instance final : public IDirect3D8
{
public:
    LONG m_ref = 1;
    void *m_d9;
    D3D8Instance(void *d9) : m_d9(d9) {}
    ~D3D8Instance() { D9_Release(m_d9); }

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override
    {
        if (!ppv) return E_POINTER;
        if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirect3D8)) { *ppv = this; AddRef(); return S_OK; }
        *ppv = NULL; return E_NOINTERFACE;
    }
    STDMETHOD_(ULONG, AddRef)() override { return InterlockedIncrement(&m_ref); }
    STDMETHOD_(ULONG, Release)() override { ULONG r = InterlockedDecrement(&m_ref); if (!r) delete this; return r; }
    STDMETHOD(RegisterSoftwareDevice)(void *) override { return D3D_OK; }
    STDMETHOD_(UINT, GetAdapterCount)() override { return D9_GetAdapterCount(m_d9); }
    STDMETHOD(GetAdapterIdentifier)(UINT a, DWORD f, D3DADAPTER_IDENTIFIER8 *id) override { return D9_GetAdapterIdentifier(m_d9, a, f, id, sizeof(*id)); }
    STDMETHOD_(UINT, GetAdapterModeCount)(UINT a) override { return D9_GetAdapterModeCount(m_d9, a, D3DFMT_X8R8G8B8); }
    STDMETHOD(EnumAdapterModes)(UINT a, UINT mode, D3DDISPLAYMODE *p) override
    {
        if (!p) return D3DERR_INVALIDCALL;
        D8BridgeMode m = {};
        HRESULT hr = D9_EnumAdapterModes(m_d9, a, D3DFMT_X8R8G8B8, mode, &m);
        if (SUCCEEDED(hr)) { p->Width = m.Width; p->Height = m.Height; p->RefreshRate = m.RefreshRate; p->Format = (D3DFORMAT)m.Format; }
        return hr;
    }
    STDMETHOD(GetAdapterDisplayMode)(UINT a, D3DDISPLAYMODE *p) override
    {
        if (!p) return D3DERR_INVALIDCALL;
        D8BridgeMode m = {};
        HRESULT hr = D9_GetAdapterDisplayMode(m_d9, a, &m);
        if (SUCCEEDED(hr)) { p->Width = m.Width; p->Height = m.Height; p->RefreshRate = m.RefreshRate; p->Format = (D3DFORMAT)m.Format; }
        return hr;
    }
    STDMETHOD(CheckDeviceType)(UINT a, D3DDEVTYPE dt, D3DFORMAT af, D3DFORMAT bf, BOOL win) override
    {
        return D9_CheckDeviceType(m_d9, a, (DWORD)dt, (DWORD)af, (DWORD)bf, win);
    }
    STDMETHOD(CheckDeviceFormat)(UINT a, D3DDEVTYPE dt, D3DFORMAT af, DWORD u, D3DRESOURCETYPE rt, D3DFORMAT cf) override
    {
        return D9_CheckDeviceFormat(m_d9, a, (DWORD)dt, (DWORD)af, u, (DWORD)rt, (DWORD)cf);
    }
    STDMETHOD(CheckDeviceMultiSampleType)(UINT a, D3DDEVTYPE dt, D3DFORMAT sf, BOOL win, D3DMULTISAMPLE_TYPE ms) override
    {
        return D9_CheckDeviceMultiSampleType(m_d9, a, (DWORD)dt, (DWORD)sf, win, (DWORD)ms);
    }
    STDMETHOD(CheckDepthStencilMatch)(UINT a, D3DDEVTYPE dt, D3DFORMAT af, D3DFORMAT rtf, D3DFORMAT dsf) override
    {
        return D9_CheckDepthStencilMatch(m_d9, a, (DWORD)dt, (DWORD)af, (DWORD)rtf, (DWORD)dsf);
    }
    STDMETHOD(GetDeviceCaps)(UINT a, D3DDEVTYPE dt, D3DCAPS8 *c) override { return D9_GetDeviceCaps8(m_d9, a, (DWORD)dt, c, sizeof(*c)); }
    STDMETHOD_(HMONITOR, GetAdapterMonitor)(UINT a) override { return D9_GetAdapterMonitor(m_d9, a); }
    STDMETHOD(CreateDevice)(UINT a, D3DDEVTYPE dt, HWND hwnd, DWORD flags, D3DPRESENT_PARAMETERS *pp, IDirect3DDevice8 **out) override
    {
        if (!pp || !out) return D3DERR_INVALIDCALL;
        *out = NULL;
        D8BridgePP b = {}; D3D8Device::PackPP(*pp, b);
        void *dev9 = NULL;
        HRESULT hr = D9_CreateDevice(m_d9, a, (DWORD)dt, hwnd, flags, &b, &dev9);
        if (FAILED(hr)) return hr;
        D3D8Device::UnpackPP(b, *pp);
        *out = new (std::nothrow) D3D8Device(this, dev9);
        if (!*out) { D9_Release(dev9); return E_OUTOFMEMORY; }
        return D3D_OK;
    }
};

/* Out-of-line member definitions */
D3D8Surface::D3D8Surface(D3D8Device *dev, void *d9) : m_dev(dev), m_d9(d9) { if (m_dev) m_dev->AddRef(); }
D3D8Surface::~D3D8Surface() { D9_Release(m_d9); if (m_dev) m_dev->Release(); }
HRESULT STDMETHODCALLTYPE D3D8Surface::GetDevice(IDirect3DDevice8 **pp) { if (!pp) return D3DERR_INVALIDCALL; *pp = m_dev; m_dev->AddRef(); return D3D_OK; }

D3D8Volume::D3D8Volume(D3D8Device *dev, void *d9) : m_dev(dev), m_d9(d9) { if (m_dev) m_dev->AddRef(); }
D3D8Volume::~D3D8Volume() { D9_Release(m_d9); if (m_dev) m_dev->Release(); }
HRESULT STDMETHODCALLTYPE D3D8Volume::GetDevice(IDirect3DDevice8 **pp) { if (!pp) return D3DERR_INVALIDCALL; *pp = m_dev; m_dev->AddRef(); return D3D_OK; }

D3D8Texture::D3D8Texture(D3D8Device *dev, void *d9) : m_dev(dev), m_d9(d9) { if (m_dev) m_dev->AddRef(); }
D3D8Texture::~D3D8Texture() { D9_Release(m_d9); if (m_dev) m_dev->Release(); }
HRESULT STDMETHODCALLTYPE D3D8Texture::GetDevice(IDirect3DDevice8 **pp) { if (!pp) return D3DERR_INVALIDCALL; *pp = m_dev; m_dev->AddRef(); return D3D_OK; }

D3D8CubeTexture::D3D8CubeTexture(D3D8Device *dev, void *d9) : m_dev(dev), m_d9(d9) { if (m_dev) m_dev->AddRef(); }
D3D8CubeTexture::~D3D8CubeTexture() { D9_Release(m_d9); if (m_dev) m_dev->Release(); }
HRESULT STDMETHODCALLTYPE D3D8CubeTexture::GetDevice(IDirect3DDevice8 **pp) { if (!pp) return D3DERR_INVALIDCALL; *pp = m_dev; m_dev->AddRef(); return D3D_OK; }

D3D8VolumeTexture::D3D8VolumeTexture(D3D8Device *dev, void *d9) : m_dev(dev), m_d9(d9) { if (m_dev) m_dev->AddRef(); }
D3D8VolumeTexture::~D3D8VolumeTexture() { D9_Release(m_d9); if (m_dev) m_dev->Release(); }
HRESULT STDMETHODCALLTYPE D3D8VolumeTexture::GetDevice(IDirect3DDevice8 **pp) { if (!pp) return D3DERR_INVALIDCALL; *pp = m_dev; m_dev->AddRef(); return D3D_OK; }

D3D8VertexBuffer::D3D8VertexBuffer(D3D8Device *dev, void *d9) : m_dev(dev), m_d9(d9) { if (m_dev) m_dev->AddRef(); }
D3D8VertexBuffer::~D3D8VertexBuffer() { D9_Release(m_d9); if (m_dev) m_dev->Release(); }
HRESULT STDMETHODCALLTYPE D3D8VertexBuffer::GetDevice(IDirect3DDevice8 **pp) { if (!pp) return D3DERR_INVALIDCALL; *pp = m_dev; m_dev->AddRef(); return D3D_OK; }

D3D8IndexBuffer::D3D8IndexBuffer(D3D8Device *dev, void *d9) : m_dev(dev), m_d9(d9) { if (m_dev) m_dev->AddRef(); }
D3D8IndexBuffer::~D3D8IndexBuffer() { D9_Release(m_d9); if (m_dev) m_dev->Release(); }
HRESULT STDMETHODCALLTYPE D3D8IndexBuffer::GetDevice(IDirect3DDevice8 **pp) { if (!pp) return D3DERR_INVALIDCALL; *pp = m_dev; m_dev->AddRef(); return D3D_OK; }

D3D8SwapChain::D3D8SwapChain(D3D8Device *dev, void *d9) : m_dev(dev), m_d9(d9) { if (m_dev) m_dev->AddRef(); }
D3D8SwapChain::~D3D8SwapChain() { D9_Release(m_d9); if (m_dev) m_dev->Release(); }

D3D8Device::D3D8Device(D3D8Instance *d3d8, void *d9) : m_d3d8(d3d8), m_d9(d9) { if (m_d3d8) m_d3d8->AddRef(); }
D3D8Device::~D3D8Device()
{
    for (UINT i = 0; i < 8; ++i) if (m_textures[i]) m_textures[i]->Release();
    for (UINT i = 0; i < 16; ++i) if (m_streams[i]) m_streams[i]->Release();
    if (m_ib) m_ib->Release();
    for (UINT i = 0; i < D3D8_MAX_HANDLES; ++i)
    {
        if (m_vs[i].used) { D9_Release(m_vs[i].vs); D9_Release(m_vs[i].vdecl); }
        if (m_ps[i].used) D9_Release(m_ps[i].ps);
        if (m_sb[i].used) D9_Release(m_sb[i].sb);
    }
    D9_Release(m_d9);
    if (m_d3d8) m_d3d8->Release();
}
HRESULT STDMETHODCALLTYPE D3D8Device::GetDirect3D(IDirect3D8 **pp) { if (!pp) return D3DERR_INVALIDCALL; *pp = m_d3d8; m_d3d8->AddRef(); return D3D_OK; }

extern "C" {

void WINAPI DebugSetMute(void) {}
void WINAPI D3D8GetSWInfo(void) {}

IDirect3D8 *WINAPI Direct3DCreate8(UINT sdk_version)
{
    (void)sdk_version;
    void *d9 = D9_CreateDirect3D9();
    if (!d9) return NULL;
    D3D8Instance *inst = new (std::nothrow) D3D8Instance(d9);
    if (!inst) { D9_Release(d9); return NULL; }
    return inst;
}

HRESULT WINAPI ValidateVertexShader(const DWORD *vs, const DWORD *decl, const D3DCAPS8 *, BOOL, char **errors)
{
    (void)decl;
    if (errors) *errors = NULL;
    return vs ? S_OK : E_FAIL;
}

HRESULT WINAPI ValidatePixelShader(const DWORD *ps, const D3DCAPS8 *, BOOL, char **errors)
{
    if (errors) *errors = NULL;
    return ps ? S_OK : E_FAIL;
}

BOOL WINAPI DllMain(HINSTANCE hInst, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(hInst);
    return TRUE;
}

} /* extern "C" */
