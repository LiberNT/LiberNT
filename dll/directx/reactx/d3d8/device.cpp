/*
 * PROJECT:     LiberNT ReactX Direct3D 8
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The IDirect3DDevice8 object
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d8.hpp"

/* ZBIAS is an integer from 0 to 16 in units of the smallest step a 16 bit depth buffer resolves */
static constexpr float D8ZBiasScale = -1.0f / 65535.0f;
static constexpr DWORD D8MaxZBias = 16;

D8Device::D8Device(
    _In_ D8Interface* Owner,
    _In_ d3d9::IDirect3DDevice9* Inner,
    _In_ const D3DPRESENT_PARAMETERS* Parameters)
    : Parent(Owner), Wrapped(Inner), PresentParameters(*Parameters)
{
    Parent->AddRef();
    Wrapped->AddRef();
    CurrentVertexShader = 0;
    SetDefaultState();
}

/* Direct3D 8 starts points at no minimum size, where Direct3D 9 starts them at one */
VOID
D8Device::SetDefaultState(VOID)
{
    Wrapped->SetRenderState(d3d9::D3DRS_POINTSIZE_MIN, 0);
}

D8Device::~D8Device()
{
    for (UINT Index = 0; Index < D8MaxHandles; Index++)
    {
        if (VertexShaders[Index] != nullptr)
            FreeVertexShader(VertexShaders[Index]);
        if (PixelShaders[Index] != nullptr)
        {
            if (PixelShaders[Index]->Shader != nullptr)
                PixelShaders[Index]->Shader->Release();
            delete[] PixelShaders[Index]->FunctionTokens;
            delete PixelShaders[Index];
        }
        if (StateBlocks[Index] != nullptr)
        {
            if (StateBlocks[Index]->Block != nullptr)
                StateBlocks[Index]->Block->Release();
            delete StateBlocks[Index];
        }
    }
    delete Recording;
    for (UINT Index = 0; Index < OwnedSurfaceCount; Index++)
        delete OwnedSurfaces[Index];
    Wrapped->Release();
    Parent->Release();
}

IDirect3DSurface8*
D8Device::AdoptSurface(
    _In_ d3d9::IDirect3DSurface9* Inner)
{
    D8Surface* Surface;

    if (OwnedSurfaceCount == D8MaxOwnedSurfaces)
        DropIdleSurfaces();
    if (OwnedSurfaceCount == D8MaxOwnedSurfaces)
        return nullptr;
    Surface = new (std::nothrow) D8Surface(this, Inner, D8Kind::DeviceOwned);
    if (Surface == nullptr)
        return nullptr;
    OwnedSurfaces[OwnedSurfaceCount++] = Surface;
    Surface->AddRef();
    return Surface;
}

VOID
D8Device::DropIdleSurfaces(VOID)
{
    UINT Kept = 0;

    for (UINT Index = 0; Index < OwnedSurfaceCount; Index++)
    {
        if (OwnedSurfaces[Index]->IsIdle())
            delete OwnedSurfaces[Index];
        else
            OwnedSurfaces[Kept++] = OwnedSurfaces[Index];
    }
    for (UINT Index = Kept; Index < OwnedSurfaceCount; Index++)
        OwnedSurfaces[Index] = nullptr;
    OwnedSurfaceCount = Kept;
}

VOID
D8Device::FreeVertexShader(
    _In_ D8VertexShader* Shader)
{
    if (Shader->Declaration != nullptr)
        Shader->Declaration->Release();
    if (Shader->Shader != nullptr)
        Shader->Shader->Release();
    delete[] Shader->DeclarationTokens;
    delete[] Shader->FunctionTokens;
    delete[] Shader->Constants;
    delete Shader;
}

D8VertexShader*
D8Device::VertexShaderOf(
    _In_ DWORD Handle) const
{
    UINT Index = D8IndexOf(Handle);

    if (!D8IsShaderHandle(Handle) || Index >= D8MaxHandles)
        return nullptr;
    return VertexShaders[Index];
}

D8PixelShader*
D8Device::PixelShaderOf(
    _In_ DWORD Handle) const
{
    UINT Index = D8IndexOf(Handle);

    if (!D8IsShaderHandle(Handle) || Index >= D8MaxHandles)
        return nullptr;
    return PixelShaders[Index];
}

D8StateBlock*
D8Device::StateBlockOf(
    _In_ DWORD Token) const
{
    if (Token == 0 || Token > D8MaxHandles)
        return nullptr;
    return StateBlocks[Token - 1];
}

VOID
D8Device::UpdatePresentParameters(
    _In_ const D3DPRESENT_PARAMETERS* Parameters)
{
    PresentParameters = *Parameters;
}

STDMETHODIMP
D8Device::QueryInterface(
    REFIID Iid,
    VOID** Object)
{
    if (Object == nullptr)
        return E_POINTER;
    if (IsEqualGUID(Iid, IID_IUnknown) || IsEqualGUID(Iid, IID_IDirect3DDevice8))
    {
        AddRef();
        *Object = static_cast<IDirect3DDevice8*>(this);
        return S_OK;
    }
    *Object = nullptr;
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG)
D8Device::AddRef()
{
    return InterlockedIncrement(&References);
}

STDMETHODIMP_(ULONG)
D8Device::Release()
{
    LONG Left = InterlockedDecrement(&References);

    if (Left == 0)
        delete this;
    return Left;
}

STDMETHODIMP
D8Device::TestCooperativeLevel()
{
    return Wrapped->TestCooperativeLevel();
}

STDMETHODIMP_(UINT)
D8Device::GetAvailableTextureMem()
{
    return Wrapped->GetAvailableTextureMem();
}

STDMETHODIMP
D8Device::ResourceManagerDiscardBytes(
    DWORD Bytes)
{
    UNREFERENCED_PARAMETER(Bytes);
    return Wrapped->EvictManagedResources();
}

STDMETHODIMP
D8Device::GetDirect3D(
    IDirect3D8** Direct3D)
{
    if (Direct3D == nullptr)
        return D3DERR_INVALIDCALL;
    Parent->AddRef();
    *Direct3D = Parent;
    return D3D_OK;
}

STDMETHODIMP
D8Device::GetDeviceCaps(
    D3DCAPS8* Caps)
{
    d3d9::D3DCAPS9 Caps9;
    HRESULT hr;

    if (Caps == nullptr)
        return D3DERR_INVALIDCALL;
    hr = Wrapped->GetDeviceCaps(&Caps9);
    if (SUCCEEDED(hr))
        D8CapsFrom9(&Caps9, Caps);
    return hr;
}

STDMETHODIMP
D8Device::GetDisplayMode(
    D3DDISPLAYMODE* Mode)
{
    if (Mode == nullptr)
        return D3DERR_INVALIDCALL;
    return Wrapped->GetDisplayMode(0, reinterpret_cast<d3d9::D3DDISPLAYMODE*>(Mode));
}

STDMETHODIMP
D8Device::GetCreationParameters(
    D3DDEVICE_CREATION_PARAMETERS* Parameters)
{
    if (Parameters == nullptr)
        return D3DERR_INVALIDCALL;
    return Wrapped->GetCreationParameters(reinterpret_cast<d3d9::D3DDEVICE_CREATION_PARAMETERS*>(Parameters));
}

STDMETHODIMP
D8Device::SetCursorProperties(
    UINT HotSpotX,
    UINT HotSpotY,
    IDirect3DSurface8* Bitmap)
{
    if (Bitmap == nullptr)
        return D3DERR_INVALIDCALL;
    return Wrapped->SetCursorProperties(HotSpotX, HotSpotY, D8InnerSurface(Bitmap));
}

STDMETHODIMP_(VOID)
D8Device::SetCursorPosition(
    UINT X,
    UINT Y,
    DWORD Flags)
{
    Wrapped->SetCursorPosition(X, Y, Flags);
}

STDMETHODIMP_(BOOL)
D8Device::ShowCursor(
    BOOL Show)
{
    return Wrapped->ShowCursor(Show);
}

STDMETHODIMP
D8Device::CreateAdditionalSwapChain(
    D3DPRESENT_PARAMETERS* Parameters,
    IDirect3DSwapChain8** SwapChain)
{
    d3d9::D3DPRESENT_PARAMETERS Parameters9;
    d3d9::IDirect3DSwapChain9* Inner = nullptr;
    HRESULT hr;

    if (SwapChain == nullptr || Parameters == nullptr)
        return D3DERR_INVALIDCALL;
    *SwapChain = nullptr;
    hr = D8PresentParametersTo9(Parameters, &Parameters9);
    if (FAILED(hr))
        return hr;
    hr = Wrapped->CreateAdditionalSwapChain(&Parameters9, &Inner);
    if (FAILED(hr))
        return hr;
    *SwapChain = new (std::nothrow) D8SwapChain(this, Inner);
    Inner->Release();
    return *SwapChain != nullptr ? D3D_OK : E_OUTOFMEMORY;
}

STDMETHODIMP
D8Device::Reset(
    D3DPRESENT_PARAMETERS* Parameters)
{
    d3d9::D3DPRESENT_PARAMETERS Parameters9;
    HRESULT hr;

    if (Parameters == nullptr)
        return D3DERR_INVALIDCALL;
    if (Recording != nullptr)
    {
        d3d9::IDirect3DStateBlock9* Abandoned = nullptr;

        Wrapped->EndStateBlock(&Abandoned);
        if (Abandoned != nullptr)
            Abandoned->Release();
        delete Recording;
        Recording = nullptr;
    }
    hr = D8PresentParametersTo9(Parameters, &Parameters9);
    if (FAILED(hr))
        return hr;
    DropIdleSurfaces();
    hr = Wrapped->Reset(&Parameters9);
    if (!Parameters->Windowed && (hr == D3DERR_NOTAVAILABLE || !Parameters->BackBufferWidth ||
                                  !Parameters->BackBufferHeight))
        return D3DERR_INVALIDCALL;
    if (hr == D3DERR_INVALIDCALL && Wrapped->TestCooperativeLevel() == D3DERR_DEVICENOTRESET)
        return D3DERR_DEVICELOST;
    if (FAILED(hr))
        return hr;

    Parameters->BackBufferFormat = static_cast<D3DFORMAT>(Parameters9.BackBufferFormat);
    Parameters->BackBufferCount = Parameters9.BackBufferCount;
    UpdatePresentParameters(Parameters);

    SetDefaultState();
    CurrentVertexShader = 0;
    CurrentPixelShader = 0;
    BaseVertexIndex = 0;
    ZBias = 0;
    LinePattern = 0;
    PatchSegments = D8DefaultPatchSegments;
    EdgeAntialias = 0;
    ZVisible = 0;
    return D3D_OK;
}

STDMETHODIMP
D8Device::Present(
    const RECT* SourceRect,
    const RECT* DestRect,
    HWND DestWindowOverride,
    const RGNDATA* DirtyRegion)
{
    HWND Target = DestWindowOverride != NULL ? DestWindowOverride : PresentParameters.hDeviceWindow;

    if (Target == NULL)
    {
        d3d9::D3DDEVICE_CREATION_PARAMETERS Creation;
        HRESULT hr = Wrapped->GetCreationParameters(&Creation);

        if (FAILED(hr))
            return hr;
        Target = Creation.hFocusWindow;
    }
    if (!IsWindow(Target))
        return D3DERR_INVALIDCALL;
    if (Wrapped->TestCooperativeLevel() == D3DERR_DEVICENOTRESET)
        return D3DERR_DEVICELOST;
    return Wrapped->Present(SourceRect, DestRect, DestWindowOverride, DirtyRegion);
}

STDMETHODIMP
D8Device::GetBackBuffer(
    UINT Index,
    D3DBACKBUFFER_TYPE Type,
    IDirect3DSurface8** Surface)
{
    d3d9::IDirect3DSurface9* Inner = nullptr;
    HRESULT hr;

    if (Surface == nullptr)
        return D3DERR_INVALIDCALL;
    *Surface = nullptr;
    if (Wrapped->TestCooperativeLevel() == D3DERR_DEVICENOTRESET)
        return D3DERR_INVALIDCALL;
    hr = Wrapped->GetBackBuffer(0, Index, static_cast<d3d9::D3DBACKBUFFER_TYPE>(Type), &Inner);
    if (FAILED(hr))
        return hr;
    *Surface = D8WrapSurface(this, Inner);
    Inner->Release();
    return *Surface != nullptr ? D3D_OK : E_OUTOFMEMORY;
}

STDMETHODIMP
D8Device::GetRasterStatus(
    D3DRASTER_STATUS* Status)
{
    if (Status == nullptr)
        return D3DERR_INVALIDCALL;
    return Wrapped->GetRasterStatus(0, reinterpret_cast<d3d9::D3DRASTER_STATUS*>(Status));
}

STDMETHODIMP_(VOID)
D8Device::SetGammaRamp(
    DWORD Flags,
    const D3DGAMMARAMP* Ramp)
{
    if (Ramp != nullptr)
        Wrapped->SetGammaRamp(0, Flags, reinterpret_cast<const d3d9::D3DGAMMARAMP*>(Ramp));
}

STDMETHODIMP_(VOID)
D8Device::GetGammaRamp(
    D3DGAMMARAMP* Ramp)
{
    if (Ramp != nullptr)
        Wrapped->GetGammaRamp(0, reinterpret_cast<d3d9::D3DGAMMARAMP*>(Ramp));
}

STDMETHODIMP
D8Device::CreateTexture(
    UINT Width,
    UINT Height,
    UINT Levels,
    DWORD Usage,
    D3DFORMAT Format,
    D3DPOOL Pool,
    IDirect3DTexture8** Texture)
{
    d3d9::IDirect3DTexture9* Inner = nullptr;
    HRESULT hr;

    if (Texture == nullptr || Format == D3DFMT_UNKNOWN)
        return D3DERR_INVALIDCALL;
    *Texture = nullptr;
    hr = Wrapped->CreateTexture(Width, Height, Levels, Usage, static_cast<d3d9::D3DFORMAT>(Format),
                                static_cast<d3d9::D3DPOOL>(Pool), &Inner, nullptr);
    if (FAILED(hr))
        return hr;
    *Texture = new (std::nothrow) D8Texture(this, Inner);
    Inner->Release();
    return *Texture != nullptr ? D3D_OK : E_OUTOFMEMORY;
}

STDMETHODIMP
D8Device::CreateVolumeTexture(
    UINT Width,
    UINT Height,
    UINT Depth,
    UINT Levels,
    DWORD Usage,
    D3DFORMAT Format,
    D3DPOOL Pool,
    IDirect3DVolumeTexture8** Texture)
{
    d3d9::IDirect3DVolumeTexture9* Inner = nullptr;
    HRESULT hr;

    if (Texture == nullptr || Format == D3DFMT_UNKNOWN)
        return D3DERR_INVALIDCALL;
    *Texture = nullptr;
    hr = Wrapped->CreateVolumeTexture(Width, Height, Depth, Levels, Usage, static_cast<d3d9::D3DFORMAT>(Format),
                                      static_cast<d3d9::D3DPOOL>(Pool), &Inner, nullptr);
    if (FAILED(hr))
        return hr;
    *Texture = new (std::nothrow) D8VolumeTexture(this, Inner);
    Inner->Release();
    return *Texture != nullptr ? D3D_OK : E_OUTOFMEMORY;
}

STDMETHODIMP
D8Device::CreateCubeTexture(
    UINT Edge,
    UINT Levels,
    DWORD Usage,
    D3DFORMAT Format,
    D3DPOOL Pool,
    IDirect3DCubeTexture8** Texture)
{
    d3d9::IDirect3DCubeTexture9* Inner = nullptr;
    HRESULT hr;

    if (Texture == nullptr || Format == D3DFMT_UNKNOWN)
        return D3DERR_INVALIDCALL;
    *Texture = nullptr;
    hr = Wrapped->CreateCubeTexture(Edge, Levels, Usage, static_cast<d3d9::D3DFORMAT>(Format),
                                    static_cast<d3d9::D3DPOOL>(Pool), &Inner, nullptr);
    if (FAILED(hr))
        return hr;
    *Texture = new (std::nothrow) D8CubeTexture(this, Inner);
    Inner->Release();
    return *Texture != nullptr ? D3D_OK : E_OUTOFMEMORY;
}

STDMETHODIMP
D8Device::CreateVertexBuffer(
    UINT Length,
    DWORD Usage,
    DWORD Fvf,
    D3DPOOL Pool,
    IDirect3DVertexBuffer8** Buffer)
{
    d3d9::IDirect3DVertexBuffer9* Inner = nullptr;
    HRESULT hr;

    if (Buffer == nullptr)
        return D3DERR_INVALIDCALL;
    *Buffer = nullptr;
    hr = Wrapped->CreateVertexBuffer(Length, Usage, Fvf, static_cast<d3d9::D3DPOOL>(Pool), &Inner, nullptr);
    if (FAILED(hr))
        return hr;
    *Buffer = new (std::nothrow) D8VertexBuffer(this, Inner);
    Inner->Release();
    return *Buffer != nullptr ? D3D_OK : E_OUTOFMEMORY;
}

STDMETHODIMP
D8Device::CreateIndexBuffer(
    UINT Length,
    DWORD Usage,
    D3DFORMAT Format,
    D3DPOOL Pool,
    IDirect3DIndexBuffer8** Buffer)
{
    d3d9::IDirect3DIndexBuffer9* Inner = nullptr;
    HRESULT hr;

    if (Buffer == nullptr)
        return D3DERR_INVALIDCALL;
    *Buffer = nullptr;
    hr = Wrapped->CreateIndexBuffer(Length, Usage, static_cast<d3d9::D3DFORMAT>(Format),
                                    static_cast<d3d9::D3DPOOL>(Pool), &Inner, nullptr);
    if (FAILED(hr))
        return hr;
    *Buffer = new (std::nothrow) D8IndexBuffer(this, Inner);
    Inner->Release();
    return *Buffer != nullptr ? D3D_OK : E_OUTOFMEMORY;
}

STDMETHODIMP
D8Device::CreateRenderTarget(
    UINT Width,
    UINT Height,
    D3DFORMAT Format,
    D3DMULTISAMPLE_TYPE MultiSample,
    BOOL Lockable,
    IDirect3DSurface8** Surface)
{
    d3d9::IDirect3DSurface9* Inner = nullptr;
    HRESULT hr;

    if (Surface == nullptr || Format == D3DFMT_UNKNOWN)
        return D3DERR_INVALIDCALL;
    *Surface = nullptr;
    if (MultiSample != D3DMULTISAMPLE_NONE)
    {
        D3DDEVICE_CREATION_PARAMETERS Creation;

        hr = GetCreationParameters(&Creation);
        if (FAILED(hr))
            return hr;
        hr = Parent->CheckDeviceMultiSampleType(Creation.AdapterOrdinal, Creation.DeviceType, Format,
                                                PresentParameters.Windowed, MultiSample);
        if (FAILED(hr))
            return hr;
    }
    hr = Wrapped->CreateRenderTarget(Width, Height, static_cast<d3d9::D3DFORMAT>(Format),
                                     static_cast<d3d9::D3DMULTISAMPLE_TYPE>(MultiSample), 0, Lockable, &Inner,
                                     nullptr);
    if (FAILED(hr))
        return hr;
    *Surface = new (std::nothrow) D8Surface(this, Inner);
    Inner->Release();
    return *Surface != nullptr ? D3D_OK : E_OUTOFMEMORY;
}

STDMETHODIMP
D8Device::CreateDepthStencilSurface(
    UINT Width,
    UINT Height,
    D3DFORMAT Format,
    D3DMULTISAMPLE_TYPE MultiSample,
    IDirect3DSurface8** Surface)
{
    d3d9::IDirect3DSurface9* Inner = nullptr;
    HRESULT hr;

    if (Surface == nullptr || Format == D3DFMT_UNKNOWN)
        return D3DERR_INVALIDCALL;
    *Surface = nullptr;
    hr = Wrapped->CreateDepthStencilSurface(Width, Height, static_cast<d3d9::D3DFORMAT>(Format),
                                            static_cast<d3d9::D3DMULTISAMPLE_TYPE>(MultiSample), 0, FALSE, &Inner,
                                            nullptr);
    if (FAILED(hr))
        return hr;
    *Surface = new (std::nothrow) D8Surface(this, Inner);
    Inner->Release();
    return *Surface != nullptr ? D3D_OK : E_OUTOFMEMORY;
}

/* Image surfaces always live in system memory */
STDMETHODIMP
D8Device::CreateImageSurface(
    UINT Width,
    UINT Height,
    D3DFORMAT Format,
    IDirect3DSurface8** Surface)
{
    d3d9::IDirect3DSurface9* Inner = nullptr;
    HRESULT hr;

    if (Surface == nullptr)
        return D3DERR_INVALIDCALL;
    *Surface = nullptr;
    if (Format == D3DFMT_UNKNOWN)
        return D3DERR_INVALIDCALL;
    BOOLEAN ImageOnly = FALSE;

    hr = Wrapped->CreateOffscreenPlainSurface(Width, Height, static_cast<d3d9::D3DFORMAT>(Format),
                                              d3d9::D3DPOOL_SYSTEMMEM, &Inner, nullptr);
    /* An image surface needs only a format the runtime knows, as a Direct3D 9 scratch surface does */
    if (FAILED(hr))
    {
        hr = Wrapped->CreateOffscreenPlainSurface(Width, Height, static_cast<d3d9::D3DFORMAT>(Format),
                                                  d3d9::D3DPOOL_SCRATCH, &Inner, nullptr);
        ImageOnly = TRUE;
    }
    if (FAILED(hr))
        return hr;
    D8Surface* Made = new (std::nothrow) D8Surface(this, Inner);
    if (Made != nullptr)
        Made->ImageOnly = ImageOnly;
    *Surface = Made;
    Inner->Release();
    return *Surface != nullptr ? D3D_OK : E_OUTOFMEMORY;
}

HRESULT
D8Device::CopyRectsByLock(
    _In_ d3d9::IDirect3DSurface9* Source,
    _In_ const d3d9::D3DSURFACE_DESC* SourceDesc,
    _In_ const RECT* Area,
    _In_ d3d9::IDirect3DSurface9* Dest,
    _In_ POINT Where)
{
    d3d9::D3DLOCKED_RECT From;
    d3d9::D3DLOCKED_RECT To;
    RECT DestArea;
    UINT BlockWidth;
    UINT BlockHeight;
    UINT BlockBytes;
    UINT RowBytes;
    UINT Rows;
    HRESULT hr;

    if (!D8FormatBlock(static_cast<D3DFORMAT>(SourceDesc->Format), &BlockWidth, &BlockHeight, &BlockBytes))
        return D3DERR_INVALIDCALL;
    if ((Area->left % BlockWidth) != 0 || (Area->top % BlockHeight) != 0 ||
        (Where.x % static_cast<LONG>(BlockWidth)) != 0 || (Where.y % static_cast<LONG>(BlockHeight)) != 0)
    {
        return D3DERR_INVALIDCALL;
    }

    SetRect(&DestArea, Where.x, Where.y, Where.x + (Area->right - Area->left), Where.y + (Area->bottom - Area->top));
    hr = Source->LockRect(&From, Area, D3DLOCK_READONLY);
    if (FAILED(hr))
        return hr;
    hr = Dest->LockRect(&To, &DestArea, 0);
    if (FAILED(hr))
    {
        Source->UnlockRect();
        return hr;
    }

    RowBytes = ((Area->right - Area->left + BlockWidth - 1) / BlockWidth) * BlockBytes;
    Rows = (Area->bottom - Area->top + BlockHeight - 1) / BlockHeight;
    for (UINT Row = 0; Row < Rows; Row++)
    {
        CopyMemory(static_cast<BYTE*>(To.pBits) + Row * To.Pitch,
                   static_cast<const BYTE*>(From.pBits) + Row * From.Pitch, RowBytes);
    }

    Dest->UnlockRect();
    Source->UnlockRect();
    return D3D_OK;
}

HRESULT
D8Device::CopyRectsStaged(
    _In_ d3d9::IDirect3DSurface9* Source,
    _In_ const d3d9::D3DSURFACE_DESC* SourceDesc,
    _In_ const RECT* Area,
    _In_ d3d9::IDirect3DSurface9* Dest,
    _In_ POINT Where)
{
    d3d9::IDirect3DTexture9* Texture = nullptr;
    d3d9::IDirect3DSurface9* Staging = nullptr;
    const POINT Origin = {};
    UINT BlockWidth;
    UINT BlockHeight;
    UINT BlockBytes;
    RECT Whole;
    HRESULT hr;

    if (!D8FormatBlock(static_cast<D3DFORMAT>(SourceDesc->Format), &BlockWidth, &BlockHeight, &BlockBytes))
        return D3DERR_INVALIDCALL;
    SetRect(&Whole, 0, 0, Area->right - Area->left, Area->bottom - Area->top);
    hr = Wrapped->CreateTexture((Whole.right + BlockWidth - 1) / BlockWidth * BlockWidth,
                                (Whole.bottom + BlockHeight - 1) / BlockHeight * BlockHeight, 1, 0,
                                SourceDesc->Format, d3d9::D3DPOOL_SYSTEMMEM, &Texture, nullptr);
    if (FAILED(hr))
        return hr;
    hr = Texture->GetSurfaceLevel(0, &Staging);
    if (SUCCEEDED(hr))
    {
        if (SourceDesc->Pool == d3d9::D3DPOOL_DEFAULT)
        {
            hr = D8CoreCopy(Wrapped, Source, Area, Staging, &Origin);
            if (SUCCEEDED(hr))
                hr = CopyRectsByLock(Staging, SourceDesc, &Whole, Dest, Where);
        }
        else
        {
            hr = CopyRectsByLock(Source, SourceDesc, Area, Staging, Origin);
            if (SUCCEEDED(hr))
                hr = D8CoreCopy(Wrapped, Staging, &Whole, Dest, &Where);
        }
        Staging->Release();
    }
    Texture->Release();
    return hr;
}

static
BOOLEAN
IsDriverMemory(
    _In_ d3d9::D3DPOOL Pool)
{
    return Pool == d3d9::D3DPOOL_DEFAULT || Pool == d3d9::D3DPOOL_SYSTEMMEM;
}

STDMETHODIMP
D8Device::CopyRects(
    IDirect3DSurface8* Source,
    const RECT* SourceRects,
    UINT RectCount,
    IDirect3DSurface8* Dest,
    const POINT* DestPoints)
{
    d3d9::IDirect3DSurface9* From = D8InnerSurface(Source);
    d3d9::IDirect3DSurface9* To = D8InnerSurface(Dest);
    d3d9::D3DSURFACE_DESC FromDesc;
    d3d9::D3DSURFACE_DESC ToDesc;
    RECT Whole;
    UINT Count = RectCount;
    HRESULT hr;

    if (From == nullptr || To == nullptr || From == To)
        return D3DERR_INVALIDCALL;
    if (FAILED(From->GetDesc(&FromDesc)) || FAILED(To->GetDesc(&ToDesc)))
        return D3DERR_INVALIDCALL;
    if (FromDesc.Format != ToDesc.Format || (FromDesc.Usage & D3DUSAGE_DEPTHSTENCIL) != 0)
        return D3DERR_INVALIDCALL;

    SetRect(&Whole, 0, 0, FromDesc.Width, FromDesc.Height);
    if (SourceRects == nullptr || Count == 0)
    {
        SourceRects = &Whole;
        Count = 1;
    }

    for (UINT Index = 0; Index < Count; Index++)
    {
        const RECT* Area = &SourceRects[Index];
        POINT Where = { Area->left, Area->top };
        RECT DestArea;

        if (DestPoints != nullptr)
            Where = DestPoints[Index];
        if (Area->left < 0 || Area->top < 0 || Area->right > static_cast<LONG>(FromDesc.Width) ||
            Area->bottom > static_cast<LONG>(FromDesc.Height) || Area->left >= Area->right || Area->top >= Area->bottom)
        {
            return D3DERR_INVALIDCALL;
        }
        SetRect(&DestArea, Where.x, Where.y, Where.x + (Area->right - Area->left), Where.y + (Area->bottom - Area->top));
        if (DestArea.left < 0 || DestArea.top < 0 || DestArea.right > static_cast<LONG>(ToDesc.Width) ||
            DestArea.bottom > static_cast<LONG>(ToDesc.Height))
        {
            return D3DERR_INVALIDCALL;
        }

        if (FromDesc.MultiSampleType != d3d9::D3DMULTISAMPLE_NONE ||
            ToDesc.MultiSampleType != d3d9::D3DMULTISAMPLE_NONE)
        {
            hr = Wrapped->StretchRect(From, Area, To, &DestArea, d3d9::D3DTEXF_NONE);
        }
        else if (FromDesc.Pool != d3d9::D3DPOOL_DEFAULT && ToDesc.Pool != d3d9::D3DPOOL_DEFAULT)
        {
            hr = CopyRectsByLock(From, &FromDesc, Area, To, Where);
        }
        else if (IsDriverMemory(FromDesc.Pool) && IsDriverMemory(ToDesc.Pool))
        {
            hr = D8CoreCopy(Wrapped, From, Area, To, &Where);
        }
        else
        {
            hr = CopyRectsStaged(From, &FromDesc, Area, To, Where);
        }
        if (FAILED(hr))
            return hr;
    }
    return D3D_OK;
}

STDMETHODIMP
D8Device::UpdateTexture(
    IDirect3DBaseTexture8* Source,
    IDirect3DBaseTexture8* Dest)
{
    if (Source == nullptr || Dest == nullptr)
        return D3DERR_INVALIDCALL;
    return Wrapped->UpdateTexture(D8InnerTexture(Source), D8InnerTexture(Dest));
}

STDMETHODIMP
D8Device::GetFrontBuffer(
    IDirect3DSurface8* Dest)
{
    if (Dest == nullptr)
        return D3DERR_INVALIDCALL;
    return Wrapped->GetFrontBufferData(0, D8InnerSurface(Dest));
}

STDMETHODIMP
D8Device::SetRenderTarget(
    IDirect3DSurface8* RenderTarget,
    IDirect3DSurface8* DepthStencil)
{
    d3d9::IDirect3DSurface9* Depth = D8InnerSurface(DepthStencil);
    d3d9::IDirect3DSurface9* Target = D8InnerSurface(RenderTarget);
    d3d9::IDirect3DSurface9* Current = nullptr;
    d3d9::D3DSURFACE_DESC TargetDesc;
    d3d9::D3DSURFACE_DESC DepthDesc;
    HRESULT hr;

    if (Target == nullptr && SUCCEEDED(Wrapped->GetRenderTarget(0, &Current)))
        Target = Current;
    if (Depth != nullptr && Target != nullptr && SUCCEEDED(Target->GetDesc(&TargetDesc)) &&
        SUCCEEDED(Depth->GetDesc(&DepthDesc)) &&
        (DepthDesc.Width < TargetDesc.Width || DepthDesc.Height < TargetDesc.Height))
    {
        if (Current != nullptr)
            Current->Release();
        return D3DERR_INVALIDCALL;
    }
    if (Current != nullptr)
        Current->Release();

    if (RenderTarget != nullptr)
    {
        hr = Wrapped->SetRenderTarget(0, D8InnerSurface(RenderTarget));
        if (FAILED(hr))
            return hr;
    }
    return Wrapped->SetDepthStencilSurface(Depth);
}

STDMETHODIMP
D8Device::GetRenderTarget(
    IDirect3DSurface8** RenderTarget)
{
    d3d9::IDirect3DSurface9* Inner = nullptr;
    HRESULT hr;

    if (RenderTarget == nullptr)
        return D3DERR_INVALIDCALL;
    *RenderTarget = nullptr;
    hr = Wrapped->GetRenderTarget(0, &Inner);
    if (FAILED(hr))
        return hr;
    *RenderTarget = D8WrapSurface(this, Inner);
    Inner->Release();
    return *RenderTarget != nullptr ? D3D_OK : E_OUTOFMEMORY;
}

STDMETHODIMP
D8Device::GetDepthStencilSurface(
    IDirect3DSurface8** DepthStencil)
{
    d3d9::IDirect3DSurface9* Inner = nullptr;
    HRESULT hr;

    if (DepthStencil == nullptr)
        return D3DERR_INVALIDCALL;
    *DepthStencil = nullptr;
    hr = Wrapped->GetDepthStencilSurface(&Inner);
    if (FAILED(hr))
        return hr;
    *DepthStencil = D8WrapSurface(this, Inner);
    Inner->Release();
    return *DepthStencil != nullptr ? D3D_OK : E_OUTOFMEMORY;
}

STDMETHODIMP
D8Device::BeginScene()
{
    return Wrapped->BeginScene();
}

STDMETHODIMP
D8Device::EndScene()
{
    return Wrapped->EndScene();
}

STDMETHODIMP
D8Device::Clear(
    DWORD Count,
    const D3DRECT* Rects,
    DWORD Flags,
    D3DCOLOR Color,
    float Z,
    DWORD Stencil)
{
    return Wrapped->Clear(Count, Rects, Flags, Color, Z, Stencil);
}

STDMETHODIMP
D8Device::SetTransform(
    D3DTRANSFORMSTATETYPE State,
    const D3DMATRIX* Matrix)
{
    return Wrapped->SetTransform(static_cast<d3d9::D3DTRANSFORMSTATETYPE>(State), Matrix);
}

STDMETHODIMP
D8Device::GetTransform(
    D3DTRANSFORMSTATETYPE State,
    D3DMATRIX* Matrix)
{
    return Wrapped->GetTransform(static_cast<d3d9::D3DTRANSFORMSTATETYPE>(State), Matrix);
}

STDMETHODIMP
D8Device::MultiplyTransform(
    D3DTRANSFORMSTATETYPE State,
    const D3DMATRIX* Matrix)
{
    return Wrapped->MultiplyTransform(static_cast<d3d9::D3DTRANSFORMSTATETYPE>(State), Matrix);
}

STDMETHODIMP
D8Device::SetViewport(
    const D3DVIEWPORT8* Viewport)
{
    d3d9::IDirect3DSurface9* Target = nullptr;
    d3d9::D3DSURFACE_DESC Desc;

    if (Viewport == nullptr)
        return D3DERR_INVALIDCALL;
    if (Recording == nullptr && SUCCEEDED(Wrapped->GetRenderTarget(0, &Target)))
    {
        HRESULT hr = Target->GetDesc(&Desc);

        Target->Release();
        if (SUCCEEDED(hr) && (static_cast<UINT64>(Viewport->X) + Viewport->Width > Desc.Width ||
                              static_cast<UINT64>(Viewport->Y) + Viewport->Height > Desc.Height))
        {
            return D3DERR_INVALIDCALL;
        }
    }
    return Wrapped->SetViewport(reinterpret_cast<const d3d9::D3DVIEWPORT9*>(Viewport));
}

STDMETHODIMP
D8Device::GetViewport(
    D3DVIEWPORT8* Viewport)
{
    return Wrapped->GetViewport(reinterpret_cast<d3d9::D3DVIEWPORT9*>(Viewport));
}

STDMETHODIMP
D8Device::SetMaterial(
    const D3DMATERIAL8* Material)
{
    return Wrapped->SetMaterial(reinterpret_cast<const d3d9::D3DMATERIAL9*>(Material));
}

STDMETHODIMP
D8Device::GetMaterial(
    D3DMATERIAL8* Material)
{
    return Wrapped->GetMaterial(reinterpret_cast<d3d9::D3DMATERIAL9*>(Material));
}

STDMETHODIMP
D8Device::SetLight(
    DWORD Index,
    const D3DLIGHT8* Light)
{
    return Wrapped->SetLight(Index, reinterpret_cast<const d3d9::D3DLIGHT9*>(Light));
}

STDMETHODIMP
D8Device::GetLight(
    DWORD Index,
    D3DLIGHT8* Light)
{
    return Wrapped->GetLight(Index, reinterpret_cast<d3d9::D3DLIGHT9*>(Light));
}

STDMETHODIMP
D8Device::LightEnable(
    DWORD Index,
    BOOL Enable)
{
    return Wrapped->LightEnable(Index, Enable);
}

STDMETHODIMP
D8Device::GetLightEnable(
    DWORD Index,
    BOOL* Enable)
{
    return Wrapped->GetLightEnable(Index, Enable);
}

STDMETHODIMP
D8Device::SetClipPlane(
    DWORD Index,
    const float* Plane)
{
    return Wrapped->SetClipPlane(Index, Plane);
}

STDMETHODIMP
D8Device::GetClipPlane(
    DWORD Index,
    float* Plane)
{
    return Wrapped->GetClipPlane(Index, Plane);
}

STDMETHODIMP
D8Device::SetRenderState(
    D3DRENDERSTATETYPE State,
    DWORD Value)
{
    switch (State)
    {
    case D3DRS_ZBIAS:
    {
        float Bias = static_cast<float>(Value > D8MaxZBias ? D8MaxZBias : Value) * D8ZBiasScale;
        DWORD Bits;

        CopyMemory(&Bits, &Bias, sizeof(Bits));
        if (Recording != nullptr)
        {
            Recording->HasZBias = TRUE;
            Recording->ZBias = Value;
        }
        else
        {
            ZBias = Value;
        }
        return Wrapped->SetRenderState(d3d9::D3DRS_DEPTHBIAS, Bits);
    }

    case D3DRS_SOFTWAREVERTEXPROCESSING:
        return Wrapped->SetSoftwareVertexProcessing(Value);

    /* FIXME: line patterns, edge antialiasing, ZVISIBLE and patch segments are kept but not drawn */
    case D3DRS_LINEPATTERN:
        LinePattern = Value;
        return D3D_OK;
    case D3DRS_ZVISIBLE:
        ZVisible = Value;
        return D3D_OK;
    case D3DRS_EDGEANTIALIAS:
        EdgeAntialias = Value;
        return D3D_OK;
    case D3DRS_PATCHSEGMENTS:
        PatchSegments = Value;
        return D3D_OK;

    default:
        return Wrapped->SetRenderState(static_cast<d3d9::D3DRENDERSTATETYPE>(State), Value);
    }
}

STDMETHODIMP
D8Device::GetRenderState(
    D3DRENDERSTATETYPE State,
    DWORD* Value)
{
    if (Value == nullptr)
        return D3DERR_INVALIDCALL;
    switch (State)
    {
    case D3DRS_ZBIAS:
        *Value = ZBias;
        return D3D_OK;
    case D3DRS_SOFTWAREVERTEXPROCESSING:
        *Value = Wrapped->GetSoftwareVertexProcessing();
        return D3D_OK;
    case D3DRS_LINEPATTERN:
        *Value = LinePattern;
        return D3D_OK;
    case D3DRS_ZVISIBLE:
        *Value = ZVisible;
        return D3D_OK;
    case D3DRS_EDGEANTIALIAS:
        *Value = EdgeAntialias;
        return D3D_OK;
    case D3DRS_PATCHSEGMENTS:
        *Value = PatchSegments;
        return D3D_OK;
    default:
        return Wrapped->GetRenderState(static_cast<d3d9::D3DRENDERSTATETYPE>(State), Value);
    }
}

VOID
D8Device::NoteVertexShader(
    _In_ D8StateBlock* Block) const
{
    if (Block->HasVertexShader)
        Block->VertexShader = CurrentVertexShader;
    if (Block->HasPixelShader)
        Block->PixelShader = CurrentPixelShader;
    if (Block->HasIndices)
        Block->BaseVertexIndex = BaseVertexIndex;
    if (Block->HasZBias)
        Block->ZBias = ZBias;
}

static
BOOLEAN
D8StoreBlock(
    _Inout_updates_(D8MaxHandles) D8StateBlock** Blocks,
    _In_ D8StateBlock* Block,
    _Out_ DWORD* Token)
{
    for (UINT Index = 0; Index < D8MaxHandles; Index++)
    {
        if (Blocks[Index] == nullptr)
        {
            Blocks[Index] = Block;
            *Token = Index + 1;
            return TRUE;
        }
    }
    return FALSE;
}

STDMETHODIMP
D8Device::BeginStateBlock()
{
    HRESULT hr;

    if (Recording != nullptr)
        return D3DERR_INVALIDCALL;
    Recording = new (std::nothrow) D8StateBlock{};
    if (Recording == nullptr)
        return E_OUTOFMEMORY;
    hr = Wrapped->BeginStateBlock();
    if (FAILED(hr))
    {
        delete Recording;
        Recording = nullptr;
    }
    return hr;
}

STDMETHODIMP
D8Device::EndStateBlock(
    DWORD* Token)
{
    d3d9::IDirect3DStateBlock9* Block = nullptr;
    D8StateBlock* Recorded = Recording;
    HRESULT hr;

    if (Token == nullptr || Recorded == nullptr)
        return D3DERR_INVALIDCALL;
    hr = Wrapped->EndStateBlock(&Block);
    Recording = nullptr;
    if (FAILED(hr))
    {
        delete Recorded;
        return hr;
    }
    Recorded->Block = Block;
    if (!D8StoreBlock(StateBlocks, Recorded, Token))
    {
        Block->Release();
        delete Recorded;
        return E_OUTOFMEMORY;
    }
    return D3D_OK;
}

STDMETHODIMP
D8Device::ApplyStateBlock(
    DWORD Token)
{
    D8StateBlock* Block = StateBlockOf(Token);
    HRESULT hr;

    /* Token 0 names no block; applying it does nothing */
    if (Token == 0 && Recording == nullptr)
        return D3D_OK;
    if (Block == nullptr || Recording != nullptr)
        return D3DERR_INVALIDCALL;
    hr = Block->Block->Apply();
    if (FAILED(hr))
        return hr;
    if (Block->HasVertexShader)
    {
        CurrentVertexShader = Block->VertexShader;
        BindVertexShader(CurrentVertexShader);
    }
    if (Block->HasPixelShader)
        CurrentPixelShader = Block->PixelShader;
    if (Block->HasIndices)
        BaseVertexIndex = Block->BaseVertexIndex;
    if (Block->HasZBias)
        ZBias = Block->ZBias;
    return D3D_OK;
}

STDMETHODIMP
D8Device::CaptureStateBlock(
    DWORD Token)
{
    D8StateBlock* Block = StateBlockOf(Token);
    HRESULT hr;

    if (Block == nullptr || Recording != nullptr)
        return D3DERR_INVALIDCALL;
    hr = Block->Block->Capture();
    if (SUCCEEDED(hr))
        NoteVertexShader(Block);
    return hr;
}

STDMETHODIMP
D8Device::DeleteStateBlock(
    DWORD Token)
{
    D8StateBlock* Block = StateBlockOf(Token);

    if (Block == nullptr || Recording != nullptr)
        return D3DERR_INVALIDCALL;
    StateBlocks[Token - 1] = nullptr;
    Block->Block->Release();
    delete Block;
    return D3D_OK;
}

STDMETHODIMP
D8Device::CreateStateBlock(
    D3DSTATEBLOCKTYPE Type,
    DWORD* Token)
{
    d3d9::IDirect3DStateBlock9* Inner = nullptr;
    D8StateBlock* Block;
    HRESULT hr;

    if (Token == nullptr || Recording != nullptr)
        return D3DERR_INVALIDCALL;
    if (static_cast<DWORD>(Type) > D3DSBT_VERTEXSTATE)
        return D3DERR_INVALIDCALL;

    /* Type 0 makes a block that holds nothing */
    if (static_cast<DWORD>(Type) == 0)
    {
        hr = Wrapped->BeginStateBlock();
        if (SUCCEEDED(hr))
            hr = Wrapped->EndStateBlock(&Inner);
    }
    else
    {
        hr = Wrapped->CreateStateBlock(static_cast<d3d9::D3DSTATEBLOCKTYPE>(Type), &Inner);
    }
    if (FAILED(hr))
        return hr;
    Block = new (std::nothrow) D8StateBlock{};
    if (Block == nullptr)
    {
        Inner->Release();
        return E_OUTOFMEMORY;
    }
    Block->Block = Inner;
    Block->HasVertexShader = Type == D3DSBT_ALL || Type == D3DSBT_VERTEXSTATE;
    Block->HasPixelShader = Type == D3DSBT_ALL || Type == D3DSBT_PIXELSTATE;
    Block->HasIndices = Type == D3DSBT_ALL;
    Block->HasZBias = Type == D3DSBT_ALL || Type == D3DSBT_PIXELSTATE;
    NoteVertexShader(Block);
    if (!D8StoreBlock(StateBlocks, Block, Token))
    {
        Inner->Release();
        delete Block;
        return E_OUTOFMEMORY;
    }
    return D3D_OK;
}

STDMETHODIMP
D8Device::SetClipStatus(
    const D3DCLIPSTATUS8* Status)
{
    return Wrapped->SetClipStatus(reinterpret_cast<const d3d9::D3DCLIPSTATUS9*>(Status));
}

STDMETHODIMP
D8Device::GetClipStatus(
    D3DCLIPSTATUS8* Status)
{
    return Wrapped->GetClipStatus(reinterpret_cast<d3d9::D3DCLIPSTATUS9*>(Status));
}

STDMETHODIMP
D8Device::GetTexture(
    DWORD Stage,
    IDirect3DBaseTexture8** Texture)
{
    d3d9::IDirect3DBaseTexture9* Inner = nullptr;
    HRESULT hr;

    if (Texture == nullptr)
        return D3DERR_INVALIDCALL;
    *Texture = nullptr;
    hr = Wrapped->GetTexture(Stage, &Inner);
    if (FAILED(hr) || Inner == nullptr)
        return hr;
    *Texture = D8WrapTexture(this, Inner);
    Inner->Release();
    return *Texture != nullptr ? D3D_OK : E_OUTOFMEMORY;
}

STDMETHODIMP
D8Device::SetTexture(
    DWORD Stage,
    IDirect3DBaseTexture8* Texture)
{
    if (Stage >= D8MaxTextureStages)
        return D3DERR_INVALIDCALL;
    return Wrapped->SetTexture(Stage, D8InnerTexture(Texture));
}

STDMETHODIMP
D8Device::GetTextureStageState(
    DWORD Stage,
    D3DTEXTURESTAGESTATETYPE Type,
    DWORD* Value)
{
    DWORD Sampler = D8SamplerStateOf(Type);

    if (Value == nullptr || Stage >= D8MaxTextureStages)
        return D3DERR_INVALIDCALL;
    if (Sampler != 0)
        return Wrapped->GetSamplerState(Stage, static_cast<d3d9::D3DSAMPLERSTATETYPE>(Sampler), Value);
    return Wrapped->GetTextureStageState(Stage, static_cast<d3d9::D3DTEXTURESTAGESTATETYPE>(Type), Value);
}

STDMETHODIMP
D8Device::SetTextureStageState(
    DWORD Stage,
    D3DTEXTURESTAGESTATETYPE Type,
    DWORD Value)
{
    DWORD Sampler = D8SamplerStateOf(Type);

    if (Stage >= D8MaxTextureStages)
        return D3DERR_INVALIDCALL;
    if (Sampler != 0)
        return Wrapped->SetSamplerState(Stage, static_cast<d3d9::D3DSAMPLERSTATETYPE>(Sampler), Value);
    return Wrapped->SetTextureStageState(Stage, static_cast<d3d9::D3DTEXTURESTAGESTATETYPE>(Type), Value);
}

STDMETHODIMP
D8Device::ValidateDevice(
    DWORD* Passes)
{
    return Wrapped->ValidateDevice(Passes);
}

STDMETHODIMP
D8Device::GetInfo(
    DWORD Id,
    VOID* Info,
    DWORD Size)
{
    if (Info == nullptr || Size == 0)
        return D3DERR_INVALIDCALL;
    /* The texture manager statistics of ids 1 to 3 are gone; ids 4 and up answer with nothing */
    if (Id < 4 || Id > D3DDEVINFOID_VERTEXSTATS)
        return E_FAIL;
    ZeroMemory(Info, Size);
    return S_FALSE;
}

STDMETHODIMP
D8Device::SetPaletteEntries(
    UINT Palette,
    const PALETTEENTRY* Entries)
{
    return Wrapped->SetPaletteEntries(Palette, Entries);
}

STDMETHODIMP
D8Device::GetPaletteEntries(
    UINT Palette,
    PALETTEENTRY* Entries)
{
    return Wrapped->GetPaletteEntries(Palette, Entries);
}

STDMETHODIMP
D8Device::SetCurrentTexturePalette(
    UINT Palette)
{
    return Wrapped->SetCurrentTexturePalette(Palette);
}

STDMETHODIMP
D8Device::GetCurrentTexturePalette(
    UINT* Palette)
{
    return Wrapped->GetCurrentTexturePalette(Palette);
}

STDMETHODIMP
D8Device::DrawPrimitive(
    D3DPRIMITIVETYPE Type,
    UINT StartVertex,
    UINT Count)
{
    return Wrapped->DrawPrimitive(static_cast<d3d9::D3DPRIMITIVETYPE>(Type), StartVertex, Count);
}

STDMETHODIMP
D8Device::DrawIndexedPrimitive(
    D3DPRIMITIVETYPE Type,
    UINT MinIndex,
    UINT Vertices,
    UINT StartIndex,
    UINT Count)
{
    return Wrapped->DrawIndexedPrimitive(static_cast<d3d9::D3DPRIMITIVETYPE>(Type),
                                         static_cast<INT>(BaseVertexIndex), MinIndex, Vertices, StartIndex, Count);
}

STDMETHODIMP
D8Device::DrawPrimitiveUP(
    D3DPRIMITIVETYPE Type,
    UINT Count,
    const VOID* Data,
    UINT Stride)
{
    return Wrapped->DrawPrimitiveUP(static_cast<d3d9::D3DPRIMITIVETYPE>(Type), Count, Data, Stride);
}

STDMETHODIMP
D8Device::DrawIndexedPrimitiveUP(
    D3DPRIMITIVETYPE Type,
    UINT MinIndex,
    UINT Vertices,
    UINT Count,
    const VOID* Indices,
    D3DFORMAT IndexFormat,
    const VOID* Data,
    UINT Stride)
{
    HRESULT hr = Wrapped->DrawIndexedPrimitiveUP(static_cast<d3d9::D3DPRIMITIVETYPE>(Type), MinIndex, Vertices, Count,
                                                 Indices, static_cast<d3d9::D3DFORMAT>(IndexFormat), Data, Stride);

    /* Drawing from memory unbinds the index buffer and its base vertex with it */
    if (SUCCEEDED(hr))
        BaseVertexIndex = 0;
    return hr;
}

STDMETHODIMP
D8Device::ProcessVertices(
    UINT SourceStart,
    UINT DestIndex,
    UINT Count,
    IDirect3DVertexBuffer8* Dest,
    DWORD Flags)
{
    if (Dest == nullptr)
        return D3DERR_INVALIDCALL;
    return Wrapped->ProcessVertices(SourceStart, DestIndex, Count,
                                    static_cast<D8VertexBuffer*>(Dest)->Inner(), nullptr, Flags);
}

HRESULT
D8Device::BindVertexShader(
    _In_ DWORD Handle)
{
    D8VertexShader* Shader;
    HRESULT hr;

    if (!D8IsShaderHandle(Handle))
    {
        hr = Wrapped->SetVertexShader(nullptr);
        if (SUCCEEDED(hr))
            hr = Wrapped->SetFVF(Handle);
        return hr;
    }

    Shader = VertexShaderOf(Handle);
    if (Shader == nullptr)
        return D3DERR_INVALIDCALL;
    hr = Wrapped->SetVertexDeclaration(Shader->Declaration);
    if (SUCCEEDED(hr))
        hr = Wrapped->SetVertexShader(Shader->Shader);
    if (FAILED(hr))
        return hr;

    for (UINT Index = 0; Index < Shader->ConstantTokens;)
    {
        DWORD Token = Shader->Constants[Index];
        UINT Count = (Token & D3DVSD_CONSTCOUNTMASK) >> D3DVSD_CONSTCOUNTSHIFT;
        UINT Register = (Token & D3DVSD_CONSTADDRESSMASK) >> D3DVSD_CONSTADDRESSSHIFT;

        if (((Token & D3DVSD_TOKENTYPEMASK) >> D3DVSD_TOKENTYPESHIFT) != D3DVSD_TOKEN_CONSTMEM)
        {
            Index += 1;
            continue;
        }
        Wrapped->SetVertexShaderConstantF(Register, reinterpret_cast<const float*>(&Shader->Constants[Index + 1]),
                                          Count);
        Index += 1 + Count * 4;
    }
    return D3D_OK;
}

STDMETHODIMP
D8Device::CreateVertexShader(
    const DWORD* Declaration,
    const DWORD* Function,
    DWORD* Handle,
    DWORD Usage)
{
    D8Declaration Parsed;
    D8VertexShader* Shader;
    DWORD* Translated = nullptr;
    UINT TranslatedCount = 0;
    UINT Slot;
    HRESULT hr;

    UNREFERENCED_PARAMETER(Usage);
    if (Declaration == nullptr || Handle == nullptr)
        return D3DERR_INVALIDCALL;

    for (Slot = 0; Slot < D8MaxHandles && VertexShaders[Slot] != nullptr; Slot++)
        ;
    if (Slot == D8MaxHandles)
        return E_OUTOFMEMORY;

    hr = D8ParseDeclaration(Declaration, &Parsed);
    if (FAILED(hr))
        return hr;

    if (Function == nullptr)
    {
        for (UINT Index = 0; Index < Parsed.ElementCount; ++Index)
        {
            const auto& Element = Parsed.Elements[Index];

            if (Element.Usage == d3d9::D3DDECLUSAGE_NORMAL && Element.Type != d3d9::D3DDECLTYPE_FLOAT3)
            {
                delete[] Parsed.Constants;
                return D3DERR_INVALIDCALL;
            }
        }
    }

    Shader = new (std::nothrow) D8VertexShader{};
    if (Shader == nullptr)
    {
        delete[] Parsed.Constants;
        return E_OUTOFMEMORY;
    }
    Shader->Constants = Parsed.Constants;
    Shader->ConstantTokens = Parsed.ConstantTokens;

    Shader->DeclarationTokenCount = Parsed.TokenCount;
    Shader->DeclarationTokens = new (std::nothrow) DWORD[Parsed.TokenCount];
    if (Shader->DeclarationTokens == nullptr)
    {
        FreeVertexShader(Shader);
        return E_OUTOFMEMORY;
    }
    CopyMemory(Shader->DeclarationTokens, Declaration, Parsed.TokenCount * sizeof(DWORD));

    hr = Wrapped->CreateVertexDeclaration(Parsed.Elements, &Shader->Declaration);
    if (FAILED(hr))
    {
        D8Trace(L"CreateVertexShader: the declaration was refused (0x%08lX)", hr);
        FreeVertexShader(Shader);
        return hr;
    }

    if (Function != nullptr)
    {
        D3DCAPS8 Caps;
        DWORD Inputs;
        UINT ConstantEnd;

        Shader->FunctionTokenCount = D8ShaderLength(Function);
        if (Shader->FunctionTokenCount == 0 || !D8ShaderRegistersRead(Function, &Inputs, &ConstantEnd) ||
            FAILED(GetDeviceCaps(&Caps)) || ConstantEnd > Caps.MaxVertexShaderConst)
        {
            FreeVertexShader(Shader);
            return D3DERR_INVALIDCALL;
        }
        Shader->FunctionTokens = new (std::nothrow) DWORD[Shader->FunctionTokenCount];
        if (Shader->FunctionTokens == nullptr)
        {
            FreeVertexShader(Shader);
            return E_OUTOFMEMORY;
        }
        CopyMemory(Shader->FunctionTokens, Function, Shader->FunctionTokenCount * sizeof(DWORD));

        hr = D8TranslateVertexShader(Function, Parsed.Registers, &Translated, &TranslatedCount);
        if (SUCCEEDED(hr))
        {
            hr = Wrapped->CreateVertexShader(Translated, &Shader->Shader);
            delete[] Translated;
        }
        if (FAILED(hr))
        {
            D8Trace(L"CreateVertexShader: the function was refused (0x%08lX)", hr);
            FreeVertexShader(Shader);
            return hr;
        }
    }

    VertexShaders[Slot] = Shader;
    *Handle = D8HandleOf(Slot);
    return D3D_OK;
}

STDMETHODIMP
D8Device::SetVertexShader(
    DWORD Handle)
{
    HRESULT hr;

    if (D8IsShaderHandle(Handle) && VertexShaderOf(Handle) == nullptr)
        return D3DERR_INVALIDCALL;
    hr = BindVertexShader(Handle);
    if (FAILED(hr))
        return hr;
    if (Recording != nullptr)
    {
        Recording->HasVertexShader = TRUE;
        Recording->VertexShader = Handle;
    }
    else
    {
        CurrentVertexShader = Handle;
    }
    return D3D_OK;
}

STDMETHODIMP
D8Device::GetVertexShader(
    DWORD* Handle)
{
    if (Handle == nullptr)
        return D3DERR_INVALIDCALL;
    *Handle = CurrentVertexShader;
    return D3D_OK;
}

STDMETHODIMP
D8Device::DeleteVertexShader(
    DWORD Handle)
{
    D8VertexShader* Shader = VertexShaderOf(Handle);

    if (Shader == nullptr)
        return D3DERR_INVALIDCALL;
    if (CurrentVertexShader == Handle)
    {
        Wrapped->SetVertexShader(nullptr);
        Wrapped->SetVertexDeclaration(nullptr);
        CurrentVertexShader = 0;
    }
    VertexShaders[D8IndexOf(Handle)] = nullptr;
    FreeVertexShader(Shader);
    return D3D_OK;
}

STDMETHODIMP
D8Device::SetVertexShaderConstant(
    DWORD Register,
    const VOID* Data,
    DWORD Count)
{
    return Wrapped->SetVertexShaderConstantF(Register, static_cast<const float*>(Data), Count);
}

STDMETHODIMP
D8Device::GetVertexShaderConstant(
    DWORD Register,
    VOID* Data,
    DWORD Count)
{
    return Wrapped->GetVertexShaderConstantF(Register, static_cast<float*>(Data), Count);
}

static
HRESULT
D8ReturnTokens(
    _In_reads_opt_(Count) const DWORD* Tokens,
    _In_ UINT Count,
    _Out_writes_bytes_opt_(*Size) VOID* Data,
    _Inout_ DWORD* Size)
{
    DWORD Needed = Count * sizeof(DWORD);

    if (Size == nullptr)
        return D3DERR_INVALIDCALL;
    if (Data == nullptr)
    {
        *Size = Needed;
        return D3D_OK;
    }
    if (*Size < Needed)
        return D3DERR_INVALIDCALL;
    if (Needed != 0)
        CopyMemory(Data, Tokens, Needed);
    *Size = Needed;
    return D3D_OK;
}

STDMETHODIMP
D8Device::GetVertexShaderDeclaration(
    DWORD Handle,
    VOID* Data,
    DWORD* Size)
{
    D8VertexShader* Shader = VertexShaderOf(Handle);

    if (Shader == nullptr)
        return D3DERR_INVALIDCALL;
    return D8ReturnTokens(Shader->DeclarationTokens, Shader->DeclarationTokenCount, Data, Size);
}

STDMETHODIMP
D8Device::GetVertexShaderFunction(
    DWORD Handle,
    VOID* Data,
    DWORD* Size)
{
    D8VertexShader* Shader = VertexShaderOf(Handle);

    if (Shader == nullptr)
        return D3DERR_INVALIDCALL;
    return D8ReturnTokens(Shader->FunctionTokens, Shader->FunctionTokenCount, Data, Size);
}

STDMETHODIMP
D8Device::SetStreamSource(
    UINT Stream,
    IDirect3DVertexBuffer8* Buffer,
    UINT Stride)
{
    d3d9::IDirect3DVertexBuffer9* Inner = Buffer != nullptr ? static_cast<D8VertexBuffer*>(Buffer)->Inner() : nullptr;

    if (Stream >= D8MaxStreams)
        return D3DERR_INVALIDCALL;
    return Wrapped->SetStreamSource(Stream, Inner, 0, Stride);
}

STDMETHODIMP
D8Device::GetStreamSource(
    UINT Stream,
    IDirect3DVertexBuffer8** Buffer,
    UINT* Stride)
{
    d3d9::IDirect3DVertexBuffer9* Inner = nullptr;
    UINT Offset;
    HRESULT hr;

    if (Buffer == nullptr || Stride == nullptr)
        return D3DERR_INVALIDCALL;
    *Buffer = nullptr;
    hr = Wrapped->GetStreamSource(Stream, &Inner, &Offset, Stride);
    if (FAILED(hr) || Inner == nullptr)
        return hr;
    *Buffer = D8WrapVertexBuffer(this, Inner);
    Inner->Release();
    return *Buffer != nullptr ? D3D_OK : E_OUTOFMEMORY;
}

STDMETHODIMP
D8Device::SetIndices(
    IDirect3DIndexBuffer8* Buffer,
    UINT BaseVertex)
{
    d3d9::IDirect3DIndexBuffer9* Inner = Buffer != nullptr ? static_cast<D8IndexBuffer*>(Buffer)->Inner() : nullptr;
    HRESULT hr;

    hr = Wrapped->SetIndices(Inner);
    if (FAILED(hr))
        return hr;
    if (Recording != nullptr)
    {
        Recording->HasIndices = TRUE;
        Recording->BaseVertexIndex = BaseVertex;
    }
    else
    {
        BaseVertexIndex = BaseVertex;
    }
    return D3D_OK;
}

STDMETHODIMP
D8Device::GetIndices(
    IDirect3DIndexBuffer8** Buffer,
    UINT* BaseVertex)
{
    d3d9::IDirect3DIndexBuffer9* Inner = nullptr;
    HRESULT hr;

    if (Buffer == nullptr || BaseVertex == nullptr)
        return D3DERR_INVALIDCALL;
    *Buffer = nullptr;
    *BaseVertex = BaseVertexIndex;
    hr = Wrapped->GetIndices(&Inner);
    if (FAILED(hr) || Inner == nullptr)
        return hr;
    *Buffer = D8WrapIndexBuffer(this, Inner);
    Inner->Release();
    return *Buffer != nullptr ? D3D_OK : E_OUTOFMEMORY;
}

STDMETHODIMP
D8Device::CreatePixelShader(
    const DWORD* Function,
    DWORD* Handle)
{
    D8PixelShader* Shader;
    DWORD* Translated = nullptr;
    UINT TranslatedCount = 0;
    UINT Slot;
    HRESULT hr;

    if (Function == nullptr || Handle == nullptr)
        return D3DERR_INVALIDCALL;
    for (Slot = 0; Slot < D8MaxHandles && PixelShaders[Slot] != nullptr; Slot++)
        ;
    if (Slot == D8MaxHandles)
        return E_OUTOFMEMORY;

    hr = D8TranslatePixelShader(Function, &Translated, &TranslatedCount);
    if (FAILED(hr))
        return hr;

    Shader = new (std::nothrow) D8PixelShader{};
    if (Shader == nullptr)
    {
        delete[] Translated;
        return E_OUTOFMEMORY;
    }
    hr = Wrapped->CreatePixelShader(Translated, &Shader->Shader);
    if (FAILED(hr))
    {
        D8Trace(L"CreatePixelShader: the function was refused (0x%08lX)", hr);
        delete[] Translated;
        delete Shader;
        return hr;
    }
    Shader->FunctionTokens = Translated;
    Shader->FunctionTokenCount = TranslatedCount;
    if (Function[0] == D3DPS_VERSION(1, 0))
        Shader->FunctionTokens[0] = Function[0];

    PixelShaders[Slot] = Shader;
    *Handle = D8HandleOf(Slot);
    return D3D_OK;
}

STDMETHODIMP
D8Device::SetPixelShader(
    DWORD Handle)
{
    D8PixelShader* Shader = nullptr;
    HRESULT hr;

    if (Handle != 0)
    {
        Shader = PixelShaderOf(Handle);
        if (Shader == nullptr)
            return D3DERR_INVALIDCALL;
    }
    hr = Wrapped->SetPixelShader(Shader != nullptr ? Shader->Shader : nullptr);
    if (FAILED(hr))
        return hr;
    if (Recording != nullptr)
    {
        Recording->HasPixelShader = TRUE;
        Recording->PixelShader = Handle;
    }
    else
    {
        CurrentPixelShader = Handle;
    }
    return D3D_OK;
}

STDMETHODIMP
D8Device::GetPixelShader(
    DWORD* Handle)
{
    if (Handle == nullptr)
        return D3DERR_INVALIDCALL;
    *Handle = CurrentPixelShader;
    return D3D_OK;
}

STDMETHODIMP
D8Device::DeletePixelShader(
    DWORD Handle)
{
    D8PixelShader* Shader = PixelShaderOf(Handle);

    if (Shader == nullptr)
        return D3DERR_INVALIDCALL;
    if (CurrentPixelShader == Handle)
    {
        Wrapped->SetPixelShader(nullptr);
        CurrentPixelShader = 0;
    }
    PixelShaders[D8IndexOf(Handle)] = nullptr;
    Shader->Shader->Release();
    delete[] Shader->FunctionTokens;
    delete Shader;
    return D3D_OK;
}

STDMETHODIMP
D8Device::SetPixelShaderConstant(
    DWORD Register,
    const VOID* Data,
    DWORD Count)
{
    return Wrapped->SetPixelShaderConstantF(Register, static_cast<const float*>(Data), Count);
}

STDMETHODIMP
D8Device::GetPixelShaderConstant(
    DWORD Register,
    VOID* Data,
    DWORD Count)
{
    return Wrapped->GetPixelShaderConstantF(Register, static_cast<float*>(Data), Count);
}

STDMETHODIMP
D8Device::GetPixelShaderFunction(
    DWORD Handle,
    VOID* Data,
    DWORD* Size)
{
    D8PixelShader* Shader = PixelShaderOf(Handle);

    if (Shader == nullptr)
        return D3DERR_INVALIDCALL;
    return D8ReturnTokens(Shader->FunctionTokens, Shader->FunctionTokenCount, Data, Size);
}

STDMETHODIMP
D8Device::DrawRectPatch(
    UINT Handle,
    const float* Segments,
    const D3DRECTPATCH_INFO* Info)
{
    return Wrapped->DrawRectPatch(Handle, Segments, reinterpret_cast<const d3d9::D3DRECTPATCH_INFO*>(Info));
}

STDMETHODIMP
D8Device::DrawTriPatch(
    UINT Handle,
    const float* Segments,
    const D3DTRIPATCH_INFO* Info)
{
    return Wrapped->DrawTriPatch(Handle, Segments, reinterpret_cast<const d3d9::D3DTRIPATCH_INFO*>(Info));
}

STDMETHODIMP
D8Device::DeletePatch(
    UINT Handle)
{
    return Wrapped->DeletePatch(Handle);
}
