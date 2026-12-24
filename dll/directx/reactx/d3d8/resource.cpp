/*
 * PROJECT:     LiberNT ReactX Direct3D 8
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Surfaces, volumes, buffers, textures and swap chains
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d8.hpp"

static
VOID
D8SurfaceDescFrom9(
    _In_ const d3d9::D3DSURFACE_DESC* Desc9,
    _Out_ D3DSURFACE_DESC* Desc)
{
    Desc->Format = static_cast<D3DFORMAT>(Desc9->Format);
    Desc->Type = static_cast<D3DRESOURCETYPE>(Desc9->Type);
    Desc->Usage = Desc9->Usage;
    Desc->Pool = static_cast<D3DPOOL>(Desc9->Pool);
    Desc->Size = D8SurfaceSize(Desc->Format, Desc9->Width, Desc9->Height, 1);
    Desc->MultiSampleType = static_cast<D3DMULTISAMPLE_TYPE>(Desc9->MultiSampleType);
    Desc->Width = Desc9->Width;
    Desc->Height = Desc9->Height;
}

static
VOID
D8VolumeDescFrom9(
    _In_ const d3d9::D3DVOLUME_DESC* Desc9,
    _Out_ D3DVOLUME_DESC* Desc)
{
    Desc->Format = static_cast<D3DFORMAT>(Desc9->Format);
    Desc->Type = static_cast<D3DRESOURCETYPE>(Desc9->Type);
    Desc->Usage = Desc9->Usage;
    Desc->Pool = static_cast<D3DPOOL>(Desc9->Pool);
    Desc->Size = D8SurfaceSize(Desc->Format, Desc9->Width, Desc9->Height, Desc9->Depth);
    Desc->Width = Desc9->Width;
    Desc->Height = Desc9->Height;
    Desc->Depth = Desc9->Depth;
}

static
HRESULT
D8DeviceOf(
    _In_ D8Device* Device,
    _Out_ IDirect3DDevice8** Result)
{
    if (Result == nullptr)
        return D3DERR_INVALIDCALL;
    Device->AddRef();
    *Result = Device;
    return D3D_OK;
}

static
HRESULT
D8ContainerOf(
    _In_ D8Device* Device,
    _In_ IUnknown* Inner,
    _In_ REFIID Iid,
    _Out_ VOID** Container)
{
    d3d9::IDirect3DBaseTexture9* Texture9 = nullptr;
    d3d9::IDirect3DSurface9* Surface = nullptr;
    d3d9::IDirect3DVolume9* Volume = nullptr;
    HRESULT hr = E_NOINTERFACE;

    if (Container == nullptr)
        return D3DERR_INVALIDCALL;
    *Container = nullptr;

    if (SUCCEEDED(Inner->QueryInterface(d3d9::IID_IDirect3DSurface9, reinterpret_cast<VOID**>(&Surface))))
    {
        hr = Surface->GetContainer(d3d9::IID_IDirect3DBaseTexture9, reinterpret_cast<VOID**>(&Texture9));
        Surface->Release();
    }
    else if (SUCCEEDED(Inner->QueryInterface(d3d9::IID_IDirect3DVolume9, reinterpret_cast<VOID**>(&Volume))))
    {
        hr = Volume->GetContainer(d3d9::IID_IDirect3DBaseTexture9, reinterpret_cast<VOID**>(&Texture9));
        Volume->Release();
    }

    if (SUCCEEDED(hr) && Texture9 != nullptr)
    {
        IDirect3DBaseTexture8* Texture = D8WrapTexture(Device, Texture9);

        Texture9->Release();
        if (Texture == nullptr)
            return E_OUTOFMEMORY;
        hr = Texture->QueryInterface(Iid, Container);
        Texture->Release();
        return hr;
    }
    return Device->QueryInterface(Iid, Container);
}

D8Surface::D8Surface(
    _In_ D8Device* Owner,
    _In_ d3d9::IDirect3DSurface9* Inner,
    _In_ D8Kind Kind,
    _In_opt_ IUnknown* Container,
    _In_ BOOLEAN IsTextureLevel)
    : D8Child(Owner, Inner, Kind, Container), TextureLevel(IsTextureLevel)
{
}

STDMETHODIMP
D8Surface::QueryInterface(
    REFIID Iid,
    VOID** Object)
{
    if (Object == nullptr)
        return E_POINTER;
    if (IsEqualGUID(Iid, IID_IUnknown) || IsEqualGUID(Iid, IID_IDirect3DSurface8))
    {
        AddRef();
        *Object = static_cast<IDirect3DSurface8*>(this);
        return S_OK;
    }
    *Object = nullptr;
    return E_NOINTERFACE;
}

STDMETHODIMP
D8Surface::GetDevice(
    IDirect3DDevice8** Result)
{
    return D8DeviceOf(Device, Result);
}

STDMETHODIMP
D8Surface::GetContainer(
    REFIID Iid,
    VOID** Container)
{
    return D8ContainerOf(Device, Wrapped, Iid, Container);
}

STDMETHODIMP
D8Surface::GetDesc(
    D3DSURFACE_DESC* Desc)
{
    d3d9::D3DSURFACE_DESC Desc9;
    HRESULT hr;

    if (Desc == nullptr)
        return D3DERR_INVALIDCALL;
    hr = Wrapped->GetDesc(&Desc9);
    if (SUCCEEDED(hr) && ImageOnly)
        Desc9.Pool = d3d9::D3DPOOL_SYSTEMMEM;
    if (SUCCEEDED(hr))
        D8SurfaceDescFrom9(&Desc9, Desc);
    return hr;
}

STDMETHODIMP
D8Surface::LockRect(
    D3DLOCKED_RECT* Locked,
    const RECT* Rect,
    DWORD Flags)
{
    d3d9::D3DLOCKED_RECT Result = {};
    HRESULT hr;

    if (Locked == nullptr)
        return D3DERR_INVALIDCALL;
    if (!TextureLevel)
    {
        *Locked = {};
        if (Rect != nullptr)
        {
            d3d9::D3DSURFACE_DESC Desc;

            hr = Wrapped->GetDesc(&Desc);
            if (FAILED(hr))
                return hr;
            if (Rect->left < 0 || Rect->top < 0 || Rect->right <= Rect->left || Rect->bottom <= Rect->top ||
                static_cast<UINT>(Rect->right) > Desc.Width || static_cast<UINT>(Rect->bottom) > Desc.Height)
                return D3DERR_INVALIDCALL;
        }
    }
    hr = Wrapped->LockRect(&Result, Rect, Flags);
    if (SUCCEEDED(hr))
    {
        Locked->Pitch = Result.Pitch;
        Locked->pBits = Result.pBits;
    }
    return hr;
}

STDMETHODIMP
D8Surface::UnlockRect()
{
    return Wrapped->UnlockRect();
}

D8Volume::D8Volume(
    _In_ D8Device* Owner,
    _In_ d3d9::IDirect3DVolume9* Inner,
    _In_ D8Kind Kind,
    _In_opt_ IUnknown* Container)
    : D8Child(Owner, Inner, Kind, Container)
{
}

STDMETHODIMP
D8Volume::QueryInterface(
    REFIID Iid,
    VOID** Object)
{
    if (Object == nullptr)
        return E_POINTER;
    if (IsEqualGUID(Iid, IID_IUnknown) || IsEqualGUID(Iid, IID_IDirect3DVolume8))
    {
        AddRef();
        *Object = static_cast<IDirect3DVolume8*>(this);
        return S_OK;
    }
    *Object = nullptr;
    return E_NOINTERFACE;
}

STDMETHODIMP
D8Volume::GetDevice(
    IDirect3DDevice8** Result)
{
    return D8DeviceOf(Device, Result);
}

STDMETHODIMP
D8Volume::GetContainer(
    REFIID Iid,
    VOID** Container)
{
    return D8ContainerOf(Device, Wrapped, Iid, Container);
}

STDMETHODIMP
D8Volume::GetDesc(
    D3DVOLUME_DESC* Desc)
{
    d3d9::D3DVOLUME_DESC Desc9;
    HRESULT hr;

    if (Desc == nullptr)
        return D3DERR_INVALIDCALL;
    hr = Wrapped->GetDesc(&Desc9);
    if (SUCCEEDED(hr))
        D8VolumeDescFrom9(&Desc9, Desc);
    return hr;
}

STDMETHODIMP
D8Volume::LockBox(
    D3DLOCKED_BOX* Locked,
    const D3DBOX* Box,
    DWORD Flags)
{
    d3d9::D3DLOCKED_BOX Result;
    HRESULT hr;

    if (Locked == nullptr)
        return D3DERR_INVALIDCALL;
    hr = Wrapped->LockBox(&Result, reinterpret_cast<const d3d9::D3DBOX*>(Box), Flags);
    /* A failed Direct3D 8 lock hands back no memory */
    if (SUCCEEDED(hr))
        CopyMemory(Locked, &Result, sizeof(Result));
    else
        ZeroMemory(Locked, sizeof(*Locked));
    return hr;
}

STDMETHODIMP
D8Volume::UnlockBox()
{
    return Wrapped->UnlockBox();
}

D8VertexBuffer::D8VertexBuffer(
    _In_ D8Device* Owner,
    _In_ d3d9::IDirect3DVertexBuffer9* Inner)
    : D8Child(Owner, Inner)
{
}

STDMETHODIMP
D8VertexBuffer::QueryInterface(
    REFIID Iid,
    VOID** Object)
{
    if (Object == nullptr)
        return E_POINTER;
    if (IsEqualGUID(Iid, IID_IUnknown) || IsEqualGUID(Iid, IID_IDirect3DResource8) ||
        IsEqualGUID(Iid, IID_IDirect3DVertexBuffer8))
    {
        AddRef();
        *Object = static_cast<IDirect3DVertexBuffer8*>(this);
        return S_OK;
    }
    *Object = nullptr;
    return E_NOINTERFACE;
}

STDMETHODIMP
D8VertexBuffer::GetDevice(
    IDirect3DDevice8** Result)
{
    return D8DeviceOf(Device, Result);
}

STDMETHODIMP
D8VertexBuffer::Lock(
    UINT Offset,
    UINT Size,
    BYTE** Data,
    DWORD Flags)
{
    return Wrapped->Lock(Offset, Size, reinterpret_cast<VOID**>(Data), Flags);
}

STDMETHODIMP
D8VertexBuffer::Unlock()
{
    return Wrapped->Unlock();
}

STDMETHODIMP
D8VertexBuffer::GetDesc(
    D3DVERTEXBUFFER_DESC* Desc)
{
    if (Desc == nullptr)
        return D3DERR_INVALIDCALL;
    return Wrapped->GetDesc(reinterpret_cast<d3d9::D3DVERTEXBUFFER_DESC*>(Desc));
}

D8IndexBuffer::D8IndexBuffer(
    _In_ D8Device* Owner,
    _In_ d3d9::IDirect3DIndexBuffer9* Inner)
    : D8Child(Owner, Inner)
{
}

STDMETHODIMP
D8IndexBuffer::QueryInterface(
    REFIID Iid,
    VOID** Object)
{
    if (Object == nullptr)
        return E_POINTER;
    if (IsEqualGUID(Iid, IID_IUnknown) || IsEqualGUID(Iid, IID_IDirect3DResource8) ||
        IsEqualGUID(Iid, IID_IDirect3DIndexBuffer8))
    {
        AddRef();
        *Object = static_cast<IDirect3DIndexBuffer8*>(this);
        return S_OK;
    }
    *Object = nullptr;
    return E_NOINTERFACE;
}

STDMETHODIMP
D8IndexBuffer::GetDevice(
    IDirect3DDevice8** Result)
{
    return D8DeviceOf(Device, Result);
}

STDMETHODIMP
D8IndexBuffer::Lock(
    UINT Offset,
    UINT Size,
    BYTE** Data,
    DWORD Flags)
{
    return Wrapped->Lock(Offset, Size, reinterpret_cast<VOID**>(Data), Flags);
}

STDMETHODIMP
D8IndexBuffer::Unlock()
{
    return Wrapped->Unlock();
}

STDMETHODIMP
D8IndexBuffer::GetDesc(
    D3DINDEXBUFFER_DESC* Desc)
{
    if (Desc == nullptr)
        return D3DERR_INVALIDCALL;
    return Wrapped->GetDesc(reinterpret_cast<d3d9::D3DINDEXBUFFER_DESC*>(Desc));
}

static
BOOLEAN
D8IsTextureIid(
    _In_ REFIID Iid,
    _In_ REFIID Own)
{
    return IsEqualGUID(Iid, IID_IUnknown) || IsEqualGUID(Iid, IID_IDirect3DResource8) ||
           IsEqualGUID(Iid, IID_IDirect3DBaseTexture8) || IsEqualGUID(Iid, Own);
}

D8Texture::D8Texture(
    _In_ D8Device* Owner,
    _In_ d3d9::IDirect3DTexture9* Inner)
    : D8Child(Owner, Inner), Binding(this, Inner)
{
}

D8Texture::~D8Texture()
{
    for (UINT Slot = 0; Slot < LevelSlots; Slot++)
        delete Levels[Slot];
    delete[] Levels;
}

D8Surface*
D8Texture::LevelWrapper(
    _In_ UINT Slot,
    _In_ d3d9::IDirect3DSurface9* Inner)
{
    if (Levels == nullptr)
    {
        LevelSlots = Wrapped->GetLevelCount();
        Levels = new (std::nothrow) D8Surface*[LevelSlots]();
        if (Levels == nullptr)
        {
            LevelSlots = 0;
            return nullptr;
        }
    }
    if (Slot >= LevelSlots)
        return nullptr;
    if (Levels[Slot] == nullptr)
    {
        Levels[Slot] = new (std::nothrow) D8Surface(Device, Inner, D8Kind::Contained, this, TRUE);
        if (Levels[Slot] == nullptr)
            return nullptr;
    }
    Levels[Slot]->AddRef();
    return Levels[Slot];
}

STDMETHODIMP
D8Texture::QueryInterface(
    REFIID Iid,
    VOID** Object)
{
    if (Object == nullptr)
        return E_POINTER;
    if (D8IsTextureIid(Iid, IID_IDirect3DTexture8))
    {
        AddRef();
        *Object = static_cast<IDirect3DTexture8*>(this);
        return S_OK;
    }
    *Object = nullptr;
    return E_NOINTERFACE;
}

STDMETHODIMP
D8Texture::GetDevice(
    IDirect3DDevice8** Result)
{
    return D8DeviceOf(Device, Result);
}

STDMETHODIMP
D8Texture::GetLevelDesc(
    UINT Level,
    D3DSURFACE_DESC* Desc)
{
    d3d9::D3DSURFACE_DESC Desc9;
    HRESULT hr;

    if (Desc == nullptr)
        return D3DERR_INVALIDCALL;
    hr = Wrapped->GetLevelDesc(Level, &Desc9);
    if (SUCCEEDED(hr))
        D8SurfaceDescFrom9(&Desc9, Desc);
    return hr;
}

STDMETHODIMP
D8Texture::GetSurfaceLevel(
    UINT Level,
    IDirect3DSurface8** Surface)
{
    d3d9::IDirect3DSurface9* Inner = nullptr;
    HRESULT hr;

    if (Surface == nullptr)
        return D3DERR_INVALIDCALL;
    *Surface = nullptr;
    hr = Wrapped->GetSurfaceLevel(Level, &Inner);
    if (FAILED(hr))
        return hr;
    *Surface = LevelWrapper(Level, Inner);
    Inner->Release();
    return *Surface != nullptr ? D3D_OK : E_OUTOFMEMORY;
}

STDMETHODIMP
D8Texture::LockRect(
    UINT Level,
    D3DLOCKED_RECT* Locked,
    const RECT* Rect,
    DWORD Flags)
{
    d3d9::D3DLOCKED_RECT Result;
    HRESULT hr;

    if (Locked == nullptr)
        return D3DERR_INVALIDCALL;
    hr = Wrapped->LockRect(Level, &Result, Rect, Flags);
    if (SUCCEEDED(hr))
        CopyMemory(Locked, &Result, sizeof(Result));
    return hr;
}

STDMETHODIMP
D8Texture::UnlockRect(
    UINT Level)
{
    return Wrapped->UnlockRect(Level);
}

STDMETHODIMP
D8Texture::AddDirtyRect(
    const RECT* Rect)
{
    return Wrapped->AddDirtyRect(Rect);
}

D8CubeTexture::D8CubeTexture(
    _In_ D8Device* Owner,
    _In_ d3d9::IDirect3DCubeTexture9* Inner)
    : D8Child(Owner, Inner), Binding(this, Inner)
{
}

D8CubeTexture::~D8CubeTexture()
{
    for (UINT Slot = 0; Slot < LevelSlots; Slot++)
        delete Levels[Slot];
    delete[] Levels;
}

D8Surface*
D8CubeTexture::LevelWrapper(
    _In_ UINT Slot,
    _In_ d3d9::IDirect3DSurface9* Inner)
{
    if (Levels == nullptr)
    {
        LevelSlots = Wrapped->GetLevelCount() * 6;
        Levels = new (std::nothrow) D8Surface*[LevelSlots]();
        if (Levels == nullptr)
        {
            LevelSlots = 0;
            return nullptr;
        }
    }
    if (Slot >= LevelSlots)
        return nullptr;
    if (Levels[Slot] == nullptr)
    {
        Levels[Slot] = new (std::nothrow) D8Surface(Device, Inner, D8Kind::Contained, static_cast<IDirect3DCubeTexture8*>(this));
        if (Levels[Slot] == nullptr)
            return nullptr;
    }
    Levels[Slot]->AddRef();
    return Levels[Slot];
}

STDMETHODIMP
D8CubeTexture::QueryInterface(
    REFIID Iid,
    VOID** Object)
{
    if (Object == nullptr)
        return E_POINTER;
    if (D8IsTextureIid(Iid, IID_IDirect3DCubeTexture8))
    {
        AddRef();
        *Object = static_cast<IDirect3DCubeTexture8*>(this);
        return S_OK;
    }
    *Object = nullptr;
    return E_NOINTERFACE;
}

STDMETHODIMP
D8CubeTexture::GetDevice(
    IDirect3DDevice8** Result)
{
    return D8DeviceOf(Device, Result);
}

STDMETHODIMP
D8CubeTexture::GetLevelDesc(
    UINT Level,
    D3DSURFACE_DESC* Desc)
{
    d3d9::D3DSURFACE_DESC Desc9;
    HRESULT hr;

    if (Desc == nullptr)
        return D3DERR_INVALIDCALL;
    hr = Wrapped->GetLevelDesc(Level, &Desc9);
    if (SUCCEEDED(hr))
        D8SurfaceDescFrom9(&Desc9, Desc);
    return hr;
}

STDMETHODIMP
D8CubeTexture::GetCubeMapSurface(
    D3DCUBEMAP_FACES Face,
    UINT Level,
    IDirect3DSurface8** Surface)
{
    d3d9::IDirect3DSurface9* Inner = nullptr;
    HRESULT hr;

    if (Surface == nullptr)
        return D3DERR_INVALIDCALL;
    *Surface = nullptr;
    hr = Wrapped->GetCubeMapSurface(static_cast<d3d9::D3DCUBEMAP_FACES>(Face), Level, &Inner);
    if (FAILED(hr))
        return hr;
    *Surface = LevelWrapper(static_cast<UINT>(Face) * Wrapped->GetLevelCount() + Level, Inner);
    Inner->Release();
    return *Surface != nullptr ? D3D_OK : E_OUTOFMEMORY;
}

STDMETHODIMP
D8CubeTexture::LockRect(
    D3DCUBEMAP_FACES Face,
    UINT Level,
    D3DLOCKED_RECT* Locked,
    const RECT* Rect,
    DWORD Flags)
{
    d3d9::D3DLOCKED_RECT Result;
    HRESULT hr;

    if (Locked == nullptr)
        return D3DERR_INVALIDCALL;
    hr = Wrapped->LockRect(static_cast<d3d9::D3DCUBEMAP_FACES>(Face), Level, &Result, Rect, Flags);
    if (SUCCEEDED(hr))
        CopyMemory(Locked, &Result, sizeof(Result));
    else
        ZeroMemory(Locked, sizeof(*Locked));
    return hr;
}

STDMETHODIMP
D8CubeTexture::UnlockRect(
    D3DCUBEMAP_FACES Face,
    UINT Level)
{
    /* D3D8 rejects a second unlock, as does the D3D9 face surface. */
    d3d9::IDirect3DSurface9* Surface;
    HRESULT hr = Wrapped->GetCubeMapSurface(static_cast<d3d9::D3DCUBEMAP_FACES>(Face), Level, &Surface);

    if (FAILED(hr))
        return hr;
    hr = Surface->UnlockRect();
    Surface->Release();
    return hr;
}

STDMETHODIMP
D8CubeTexture::AddDirtyRect(
    D3DCUBEMAP_FACES Face,
    const RECT* Rect)
{
    return Wrapped->AddDirtyRect(static_cast<d3d9::D3DCUBEMAP_FACES>(Face), Rect);
}

D8VolumeTexture::D8VolumeTexture(
    _In_ D8Device* Owner,
    _In_ d3d9::IDirect3DVolumeTexture9* Inner)
    : D8Child(Owner, Inner), Binding(this, Inner)
{
}

D8VolumeTexture::~D8VolumeTexture()
{
    for (UINT Slot = 0; Slot < LevelSlots; Slot++)
        delete Levels[Slot];
    delete[] Levels;
}

D8Volume*
D8VolumeTexture::LevelWrapper(
    _In_ UINT Slot,
    _In_ d3d9::IDirect3DVolume9* Inner)
{
    if (Levels == nullptr)
    {
        LevelSlots = Wrapped->GetLevelCount();
        Levels = new (std::nothrow) D8Volume*[LevelSlots]();
        if (Levels == nullptr)
        {
            LevelSlots = 0;
            return nullptr;
        }
    }
    if (Slot >= LevelSlots)
        return nullptr;
    if (Levels[Slot] == nullptr)
    {
        Levels[Slot] = new (std::nothrow) D8Volume(Device, Inner, D8Kind::Contained, static_cast<IDirect3DVolumeTexture8*>(this));
        if (Levels[Slot] == nullptr)
            return nullptr;
    }
    Levels[Slot]->AddRef();
    return Levels[Slot];
}

STDMETHODIMP
D8VolumeTexture::QueryInterface(
    REFIID Iid,
    VOID** Object)
{
    if (Object == nullptr)
        return E_POINTER;
    if (D8IsTextureIid(Iid, IID_IDirect3DVolumeTexture8))
    {
        AddRef();
        *Object = static_cast<IDirect3DVolumeTexture8*>(this);
        return S_OK;
    }
    *Object = nullptr;
    return E_NOINTERFACE;
}

STDMETHODIMP
D8VolumeTexture::GetDevice(
    IDirect3DDevice8** Result)
{
    return D8DeviceOf(Device, Result);
}

STDMETHODIMP
D8VolumeTexture::GetLevelDesc(
    UINT Level,
    D3DVOLUME_DESC* Desc)
{
    d3d9::D3DVOLUME_DESC Desc9;
    HRESULT hr;

    if (Desc == nullptr)
        return D3DERR_INVALIDCALL;
    hr = Wrapped->GetLevelDesc(Level, &Desc9);
    if (SUCCEEDED(hr))
        D8VolumeDescFrom9(&Desc9, Desc);
    return hr;
}

STDMETHODIMP
D8VolumeTexture::GetVolumeLevel(
    UINT Level,
    IDirect3DVolume8** Volume)
{
    d3d9::IDirect3DVolume9* Inner = nullptr;
    HRESULT hr;

    if (Volume == nullptr)
        return D3DERR_INVALIDCALL;
    *Volume = nullptr;
    hr = Wrapped->GetVolumeLevel(Level, &Inner);
    if (FAILED(hr))
        return hr;
    *Volume = LevelWrapper(Level, Inner);
    Inner->Release();
    return *Volume != nullptr ? D3D_OK : E_OUTOFMEMORY;
}

STDMETHODIMP
D8VolumeTexture::LockBox(
    UINT Level,
    D3DLOCKED_BOX* Locked,
    const D3DBOX* Box,
    DWORD Flags)
{
    d3d9::D3DLOCKED_BOX Result;
    HRESULT hr;

    if (Locked == nullptr)
        return D3DERR_INVALIDCALL;
    hr = Wrapped->LockBox(Level, &Result, reinterpret_cast<const d3d9::D3DBOX*>(Box), Flags);
    if (SUCCEEDED(hr))
        CopyMemory(Locked, &Result, sizeof(Result));
    else
        ZeroMemory(Locked, sizeof(*Locked));
    return hr;
}

STDMETHODIMP
D8VolumeTexture::UnlockBox(
    UINT Level)
{
    return Wrapped->UnlockBox(Level);
}

STDMETHODIMP
D8VolumeTexture::AddDirtyBox(
    const D3DBOX* Box)
{
    return Wrapped->AddDirtyBox(reinterpret_cast<const d3d9::D3DBOX*>(Box));
}

D8SwapChain::D8SwapChain(
    _In_ D8Device* Owner,
    _In_ d3d9::IDirect3DSwapChain9* Inner)
    : Device(Owner), Wrapped(Inner)
{
    Device->AddRef();
    Wrapped->AddRef();
}

D8SwapChain::~D8SwapChain()
{
    Wrapped->Release();
    Device->Release();
}

STDMETHODIMP
D8SwapChain::QueryInterface(
    REFIID Iid,
    VOID** Object)
{
    if (Object == nullptr)
        return E_POINTER;
    if (IsEqualGUID(Iid, IID_IUnknown) || IsEqualGUID(Iid, IID_IDirect3DSwapChain8))
    {
        AddRef();
        *Object = static_cast<IDirect3DSwapChain8*>(this);
        return S_OK;
    }
    *Object = nullptr;
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG)
D8SwapChain::AddRef()
{
    return InterlockedIncrement(&References);
}

STDMETHODIMP_(ULONG)
D8SwapChain::Release()
{
    LONG Left = InterlockedDecrement(&References);

    if (Left == 0)
        delete this;
    return Left;
}

STDMETHODIMP
D8SwapChain::Present(
    const RECT* SourceRect,
    const RECT* DestRect,
    HWND DestWindowOverride,
    const RGNDATA* DirtyRegion)
{
    return Wrapped->Present(SourceRect, DestRect, DestWindowOverride, DirtyRegion, 0);
}

STDMETHODIMP
D8SwapChain::GetBackBuffer(
    UINT Index,
    D3DBACKBUFFER_TYPE Type,
    IDirect3DSurface8** Surface)
{
    d3d9::IDirect3DSurface9* Inner = nullptr;
    HRESULT hr;

    if (Surface == nullptr)
        return D3DERR_INVALIDCALL;
    hr = Wrapped->GetBackBuffer(Index, static_cast<d3d9::D3DBACKBUFFER_TYPE>(Type), &Inner);
    if (FAILED(hr))
        return hr;
    *Surface = D8WrapSurface(Device, Inner);
    Inner->Release();
    return *Surface != nullptr ? D3D_OK : E_OUTOFMEMORY;
}

template <typename Wrapper, typename Interface8, typename Interface9>
static
Interface8*
D8Wrap(
    _In_ D8Device* Device,
    _In_opt_ Interface9* Inner)
{
    IUnknown* Existing;
    Wrapper* Object;

    if (Inner == nullptr)
        return nullptr;
    Existing = D8FindWrapper(Inner);
    if (Existing != nullptr)
    {
        Existing->AddRef();
        return static_cast<Interface8*>(Existing);
    }
    Object = new (std::nothrow) Wrapper(Device, Inner);
    return Object;
}

IDirect3DSurface8*
D8WrapSurface(
    _In_ D8Device* Device,
    _In_opt_ d3d9::IDirect3DSurface9* Inner)
{
    IUnknown* Existing;

    if (Inner == nullptr)
        return nullptr;
    Existing = D8FindWrapper(Inner);
    if (Existing != nullptr)
    {
        Existing->AddRef();
        return static_cast<IDirect3DSurface8*>(Existing);
    }
    return Device->AdoptSurface(Inner);
}

IDirect3DVolume8*
D8WrapVolume(
    _In_ D8Device* Device,
    _In_opt_ d3d9::IDirect3DVolume9* Inner)
{
    return D8Wrap<D8Volume, IDirect3DVolume8>(Device, Inner);
}

IDirect3DBaseTexture8*
D8WrapTexture(
    _In_ D8Device* Device,
    _In_opt_ d3d9::IDirect3DBaseTexture9* Inner)
{
    if (Inner == nullptr)
        return nullptr;
    switch (Inner->GetType())
    {
    case d3d9::D3DRTYPE_TEXTURE:
        return D8Wrap<D8Texture, IDirect3DTexture8>(Device, static_cast<d3d9::IDirect3DTexture9*>(Inner));
    case d3d9::D3DRTYPE_CUBETEXTURE:
        return D8Wrap<D8CubeTexture, IDirect3DCubeTexture8>(Device,
                                                             static_cast<d3d9::IDirect3DCubeTexture9*>(Inner));
    case d3d9::D3DRTYPE_VOLUMETEXTURE:
        return D8Wrap<D8VolumeTexture, IDirect3DVolumeTexture8>(Device,
                                                                 static_cast<d3d9::IDirect3DVolumeTexture9*>(Inner));
    default:
        return nullptr;
    }
}

IDirect3DVertexBuffer8*
D8WrapVertexBuffer(
    _In_ D8Device* Device,
    _In_opt_ d3d9::IDirect3DVertexBuffer9* Inner)
{
    return D8Wrap<D8VertexBuffer, IDirect3DVertexBuffer8>(Device, Inner);
}

IDirect3DIndexBuffer8*
D8WrapIndexBuffer(
    _In_ D8Device* Device,
    _In_opt_ d3d9::IDirect3DIndexBuffer9* Inner)
{
    return D8Wrap<D8IndexBuffer, IDirect3DIndexBuffer8>(Device, Inner);
}

d3d9::IDirect3DSurface9*
D8InnerSurface(
    _In_opt_ IDirect3DSurface8* Surface)
{
    if (Surface == nullptr)
        return nullptr;
    return static_cast<D8Surface*>(Surface)->Inner();
}

static SRWLOCK D8TextureLock = SRWLOCK_INIT;
static D8TextureBinding* D8Textures[256];

static D8TextureBinding*&
D8TextureBucket(IDirect3DBaseTexture8* Texture)
{
    return D8Textures[(reinterpret_cast<ULONG_PTR>(Texture) / sizeof(void*)) % ARRAYSIZE(D8Textures)];
}

D8TextureBinding::D8TextureBinding(IDirect3DBaseTexture8* Wrapper, d3d9::IDirect3DBaseTexture9* Resource)
    : Outer(Wrapper), Inner(Resource)
{
    auto& Head = D8TextureBucket(Outer);

    AcquireSRWLockExclusive(&D8TextureLock);
    Next = Head;
    Head = this;
    ReleaseSRWLockExclusive(&D8TextureLock);
}

D8TextureBinding::~D8TextureBinding()
{
    auto Link = &D8TextureBucket(Outer);

    AcquireSRWLockExclusive(&D8TextureLock);
    while (*Link != this)
        Link = &(*Link)->Next;
    *Link = Next;
    ReleaseSRWLockExclusive(&D8TextureLock);
}

d3d9::IDirect3DBaseTexture9*
D8InnerTexture(
    _In_opt_ IDirect3DBaseTexture8* Texture)
{
    d3d9::IDirect3DBaseTexture9* Inner = nullptr;

    if (Texture == nullptr)
        return nullptr;
    AcquireSRWLockShared(&D8TextureLock);
    for (auto Entry = D8TextureBucket(Texture); Entry != nullptr; Entry = Entry->Next)
    {
        if (Entry->Outer == Texture)
        {
            Inner = Entry->Inner;
            break;
        }
    }
    ReleaseSRWLockShared(&D8TextureLock);
    return Inner;
}
