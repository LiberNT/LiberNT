/*
 * PROJECT:     LiberNT ReactX Direct3D 8
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Objects shared by every part of the Direct3D 8 runtime
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windows.h>
#include <objbase.h>

#pragma push_macro("__CRT_UUID_DECL")
#undef __CRT_UUID_DECL
namespace d3d9
{
#include <d3d9.h>
}
#pragma pop_macro("__CRT_UUID_DECL")

using d3d9::D3DCOLORVALUE;
using d3d9::D3DMATRIX;
using d3d9::D3DRECT;
using d3d9::D3DVECTOR;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wmacro-redefined"
#include <d3d8.h>
#pragma clang diagnostic pop

#include <new>

#include "../common/trace.hpp"

#define D8Trace RxTrace

extern "C" VOID* D8CreateCoreObject(VOID);
extern "C" HRESULT D8CoreCopy(_In_ VOID* Device, _In_ VOID* Source, _In_ const RECT* Area, _In_ VOID* Dest,
                               _In_ const POINT* Where);
extern "C" VOID D8CoreAttach(_In_ HMODULE Module);
extern "C" VOID D8CoreDetach(VOID);

class D8Interface;
class D8Device;

static constexpr UINT D8MaxHandles = 4096;
static constexpr UINT D8MaxTextureStages = 8;
static constexpr UINT D8MaxStreams = 16;
static constexpr UINT D8MaxVertexRegisters = 17;
static constexpr UINT D8MaxOwnedSurfaces = 64;
static constexpr DWORD D8DefaultPatchSegments = 0x3F800000;

VOID
D8CapsFrom9(
    _In_ const d3d9::D3DCAPS9* Caps9,
    _Out_ D3DCAPS8* Caps);

HRESULT
D8PresentParametersTo9(
    _Inout_ D3DPRESENT_PARAMETERS* Parameters,
    _Out_ d3d9::D3DPRESENT_PARAMETERS* Parameters9);

UINT
D8SurfaceSize(
    _In_ D3DFORMAT Format,
    _In_ UINT Width,
    _In_ UINT Height,
    _In_ UINT Depth);

BOOLEAN
D8FormatBlock(
    _In_ D3DFORMAT Format,
    _Out_ UINT* BlockWidth,
    _Out_ UINT* BlockHeight,
    _Out_ UINT* BlockBytes);

DWORD
D8SamplerStateOf(
    _In_ DWORD Type);

BOOLEAN
D8UsageOfRegister(
    _In_ DWORD Register,
    _Out_ BYTE* Usage,
    _Out_ BYTE* UsageIndex);

struct D8Declaration
{
    d3d9::D3DVERTEXELEMENT9 Elements[D8MaxVertexRegisters + 1];
    UINT ElementCount;
    DWORD Registers;
    DWORD* Constants;
    UINT ConstantTokens;
    UINT TokenCount;
};

HRESULT
D8ParseDeclaration(
    _In_ const DWORD* Tokens,
    _Out_ D8Declaration* Declaration);

HRESULT
D8TranslateVertexShader(
    _In_ const DWORD* Function,
    _In_ DWORD Registers,
    _Outptr_ DWORD** Translated,
    _Out_ UINT* TokenCount);

HRESULT
D8TranslatePixelShader(
    _In_ const DWORD* Function,
    _Outptr_ DWORD** Translated,
    _Out_ UINT* TokenCount);

UINT
D8ShaderLength(
    _In_ const DWORD* Function);

BOOLEAN
D8ShaderRegistersRead(
    _In_ const DWORD* Function,
    _Out_ DWORD* Inputs,
    _Out_ UINT* ConstantEnd);

extern const GUID D8WrapperGuid;

extern const GUID D8AnchorGuid;
extern const GUID D8DormantGuid;

template <typename Interface9>
IUnknown*
D8FindWrapper(
    _In_ Interface9* Inner)
{
    IUnknown* Wrapper = nullptr;
    DWORD Size = sizeof(Wrapper);

    if (FAILED(Inner->GetPrivateData(D8WrapperGuid, &Wrapper, &Size)) || Size != sizeof(Wrapper))
        return nullptr;
    return Wrapper;
}

template <typename Interface9>
VOID
D8SetWrapper(
    _In_ Interface9* Inner,
    _In_opt_ IUnknown* Wrapper)
{
    if (Wrapper == nullptr)
        Inner->FreePrivateData(D8WrapperGuid);
    else
        Inner->SetPrivateData(D8WrapperGuid, &Wrapper, sizeof(Wrapper), 0);
}

class D8Interface final : public IDirect3D8
{
public:
    explicit D8Interface(
        _In_ d3d9::IDirect3D9* Inner);

    ~D8Interface();

    D8Interface(const D8Interface&) = delete;
    D8Interface& operator=(const D8Interface&) = delete;

    d3d9::IDirect3D9*
    Inner() const
    {
        return Core;
    }

    STDMETHOD(QueryInterface)(REFIID Iid, VOID** Object) override;
    STDMETHOD_(ULONG, AddRef)() override;
    STDMETHOD_(ULONG, Release)() override;
    STDMETHOD(RegisterSoftwareDevice)(VOID* InitializeFunction) override;
    STDMETHOD_(UINT, GetAdapterCount)() override;
    STDMETHOD(GetAdapterIdentifier)(UINT Adapter, DWORD Flags, D3DADAPTER_IDENTIFIER8* Identifier) override;
    STDMETHOD_(UINT, GetAdapterModeCount)(UINT Adapter) override;
    STDMETHOD(EnumAdapterModes)(UINT Adapter, UINT Mode, D3DDISPLAYMODE* DisplayMode) override;
    STDMETHOD(GetAdapterDisplayMode)(UINT Adapter, D3DDISPLAYMODE* DisplayMode) override;
    STDMETHOD(CheckDeviceType)(UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT DisplayFormat,
                               D3DFORMAT BackBufferFormat, BOOL Windowed) override;
    STDMETHOD(CheckDeviceFormat)(UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT AdapterFormat, DWORD Usage,
                                 D3DRESOURCETYPE ResourceType, D3DFORMAT CheckFormat) override;
    STDMETHOD(CheckDeviceMultiSampleType)(UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT SurfaceFormat,
                                          BOOL Windowed, D3DMULTISAMPLE_TYPE MultiSampleType) override;
    STDMETHOD(CheckDepthStencilMatch)(UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT AdapterFormat,
                                      D3DFORMAT RenderTargetFormat, D3DFORMAT DepthStencilFormat) override;
    STDMETHOD(GetDeviceCaps)(UINT Adapter, D3DDEVTYPE DeviceType, D3DCAPS8* Caps) override;
    STDMETHOD_(HMONITOR, GetAdapterMonitor)(UINT Adapter) override;
    STDMETHOD(CreateDevice)(UINT Adapter, D3DDEVTYPE DeviceType, HWND FocusWindow, DWORD BehaviorFlags,
                            D3DPRESENT_PARAMETERS* Parameters, IDirect3DDevice8** Device) override;

private:
    LONG References = 1;
    d3d9::IDirect3D9* Core;
};

class D8Anchor final : public IUnknown
{
public:
    explicit D8Anchor(
        _In_ VOID** Target)
        : Watched(Target)
    {
    }

    STDMETHOD(QueryInterface)(REFIID Iid, VOID** Object) override
    {
        if (Object == nullptr)
            return E_POINTER;
        *Object = IsEqualGUID(Iid, IID_IUnknown) ? static_cast<IUnknown*>(this) : nullptr;
        if (*Object == nullptr)
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }

    STDMETHOD_(ULONG, AddRef)() override
    {
        return InterlockedIncrement(&References);
    }

    /* The surface's private data holds the only lasting reference; losing it means the surface is gone */
    STDMETHOD_(ULONG, Release)() override
    {
        LONG Count = InterlockedDecrement(&References);

        if (Count == 0)
            *Watched = nullptr;
        return Count;
    }

private:
    LONG References = 0;
    VOID** Watched;
};

class D8Keeper final : public IUnknown
{
public:
    D8Keeper(
        _In_ IUnknown* Owner,
        _In_ VOID (*Destroy)(IUnknown*))
        : Object(Owner), Finish(Destroy)
    {
    }

    STDMETHOD(QueryInterface)(REFIID Iid, VOID** Object) override
    {
        if (Object == nullptr)
            return E_POINTER;
        *Object = IsEqualGUID(Iid, IID_IUnknown) ? static_cast<IUnknown*>(this) : nullptr;
        if (*Object == nullptr)
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }

    STDMETHOD_(ULONG, AddRef)() override
    {
        return InterlockedIncrement(&References);
    }

    STDMETHOD_(ULONG, Release)() override
    {
        LONG Count = InterlockedDecrement(&References);

        if (Count == 0 && Armed)
            Finish(Object);
        return Count;
    }

    BOOLEAN Armed = FALSE;

private:
    LONG References = 0;
    IUnknown* Object;
    VOID (*Finish)(IUnknown*);
};

enum class D8Kind
{
    Standalone,
    Contained,
    DeviceOwned
};

template <typename Interface8, typename Interface9>
class D8Child : public Interface8
{
public:
    D8Child(
        _In_ D8Device* Owner,
        _In_ Interface9* Inner,
        _In_ D8Kind Kind = D8Kind::Standalone,
        _In_opt_ IUnknown* Container = nullptr);

    virtual ~D8Child();

    D8Child(const D8Child&) = delete;
    D8Child& operator=(const D8Child&) = delete;

    Interface9*
    Inner() const
    {
        return Wrapped;
    }

    D8Device*
    Owner() const
    {
        return Device;
    }

    BOOLEAN
    IsIdle() const
    {
        return References == 0;
    }

    STDMETHOD_(ULONG, AddRef)() override
    {
        LONG Count;

        if (Kind == D8Kind::Contained)
            return Holder->AddRef();
        Count = InterlockedIncrement(&References);
        if (Kind == D8Kind::DeviceOwned && Count == 1)
            AcquireOwner();
        if (Kind == D8Kind::Standalone && Count == 1 && Keeper.Armed)
            Wake();
        return Count;
    }

    /* A device surface released at zero stays at zero, as on Windows */
    STDMETHOD_(ULONG, Release)() override
    {
        LONG Count;

        if (Kind == D8Kind::Contained)
            return Holder->Release();
        if (Kind == D8Kind::DeviceOwned)
        {
            LONG Old;

            do
            {
                Old = InterlockedCompareExchange(&References, 0, 0);
                if (Old == 0)
                    return 0;
            } while (InterlockedCompareExchange(&References, Old - 1, Old) != Old);
            if (Old == 1)
                ReleaseOwner();
            return Old - 1;
        }
        Count = InterlockedDecrement(&References);
        if (Count == 0 && !Sleep())
            delete this;
        return Count;
    }

protected:
    static constexpr BOOLEAN IsBuffer = __is_same(Interface8, IDirect3DVertexBuffer8) ||
                                        __is_same(Interface8, IDirect3DIndexBuffer8);

    static VOID
    DestroyDormant(
        _In_ IUnknown* Object)
    {
        D8Child* Self = static_cast<D8Child*>(reinterpret_cast<Interface8*>(Object));

        Self->Wrapped = nullptr;
        delete Self;
    }

    BOOLEAN
    Sleep(VOID);

    VOID
    Wake(VOID);

    VOID
    AcquireOwner(VOID);

    VOID
    ReleaseOwner(VOID);

    LONG References = 0;
    D8Kind Kind;
    IUnknown* Holder;
    D8Device* Device;
    Interface9* Wrapped;
    D8Anchor Anchor{ reinterpret_cast<VOID**>(&Wrapped) };
    D8Keeper Keeper{ reinterpret_cast<IUnknown*>(static_cast<Interface8*>(this)), &DestroyDormant };
};

#define D8_RESOURCE_METHODS                                                                            \
    STDMETHOD(GetDevice)(IDirect3DDevice8** Result) override;                                         \
    STDMETHOD(SetPrivateData)(REFGUID Guid, const VOID* Data, DWORD Size, DWORD Flags) override       \
    {                                                                                                  \
        return Wrapped->SetPrivateData(Guid, Data, Size, Flags);                                       \
    }                                                                                                  \
    STDMETHOD(GetPrivateData)(REFGUID Guid, VOID* Data, DWORD* Size) override                         \
    {                                                                                                  \
        return Wrapped->GetPrivateData(Guid, Data, Size);                                              \
    }                                                                                                  \
    STDMETHOD(FreePrivateData)(REFGUID Guid) override                                                 \
    {                                                                                                  \
        return Wrapped->FreePrivateData(Guid);                                                         \
    }

#define D8_PRIORITY_METHODS                                                                            \
    STDMETHOD_(DWORD, SetPriority)(DWORD Priority) override                                           \
    {                                                                                                  \
        return Wrapped->SetPriority(Priority);                                                         \
    }                                                                                                  \
    STDMETHOD_(DWORD, GetPriority)() override                                                         \
    {                                                                                                  \
        return Wrapped->GetPriority();                                                                 \
    }                                                                                                  \
    STDMETHOD_(VOID, PreLoad)() override                                                              \
    {                                                                                                  \
        Wrapped->PreLoad();                                                                            \
    }

class D8Surface final : public D8Child<IDirect3DSurface8, d3d9::IDirect3DSurface9>
{
public:
    D8Surface(
        _In_ D8Device* Owner,
        _In_ d3d9::IDirect3DSurface9* Inner,
        _In_ D8Kind Kind = D8Kind::Standalone,
        _In_opt_ IUnknown* Container = nullptr,
        _In_ BOOLEAN IsTextureLevel = FALSE);

    STDMETHOD(QueryInterface)(REFIID Iid, VOID** Object) override;
    D8_RESOURCE_METHODS
    STDMETHOD(GetContainer)(REFIID Iid, VOID** Container) override;
    STDMETHOD(GetDesc)(D3DSURFACE_DESC* Desc) override;
    STDMETHOD(LockRect)(D3DLOCKED_RECT* Locked, const RECT* Rect, DWORD Flags) override;
    STDMETHOD(UnlockRect)() override;

    /* An image surface of a format the driver cannot hold lives in the scratch pool and reads as system memory */
    BOOLEAN ImageOnly = FALSE;

private:
    BOOLEAN TextureLevel;
};

class D8Volume final : public D8Child<IDirect3DVolume8, d3d9::IDirect3DVolume9>
{
public:
    D8Volume(
        _In_ D8Device* Owner,
        _In_ d3d9::IDirect3DVolume9* Inner,
        _In_ D8Kind Kind = D8Kind::Standalone,
        _In_opt_ IUnknown* Container = nullptr);

    STDMETHOD(QueryInterface)(REFIID Iid, VOID** Object) override;
    STDMETHOD(GetDevice)(IDirect3DDevice8** Result) override;
    STDMETHOD(SetPrivateData)(REFGUID Guid, const VOID* Data, DWORD Size, DWORD Flags) override
    {
        return Wrapped->SetPrivateData(Guid, Data, Size, Flags);
    }
    STDMETHOD(GetPrivateData)(REFGUID Guid, VOID* Data, DWORD* Size) override
    {
        return Wrapped->GetPrivateData(Guid, Data, Size);
    }
    STDMETHOD(FreePrivateData)(REFGUID Guid) override
    {
        return Wrapped->FreePrivateData(Guid);
    }
    STDMETHOD(GetContainer)(REFIID Iid, VOID** Container) override;
    STDMETHOD(GetDesc)(D3DVOLUME_DESC* Desc) override;
    STDMETHOD(LockBox)(D3DLOCKED_BOX* Locked, const D3DBOX* Box, DWORD Flags) override;
    STDMETHOD(UnlockBox)() override;
};

class D8VertexBuffer final : public D8Child<IDirect3DVertexBuffer8, d3d9::IDirect3DVertexBuffer9>
{
public:
    D8VertexBuffer(
        _In_ D8Device* Owner,
        _In_ d3d9::IDirect3DVertexBuffer9* Inner);

    STDMETHOD(QueryInterface)(REFIID Iid, VOID** Object) override;
    D8_RESOURCE_METHODS
    D8_PRIORITY_METHODS
    STDMETHOD_(D3DRESOURCETYPE, GetType)() override
    {
        return D3DRTYPE_VERTEXBUFFER;
    }
    STDMETHOD(Lock)(UINT Offset, UINT Size, BYTE** Data, DWORD Flags) override;
    STDMETHOD(Unlock)() override;
    STDMETHOD(GetDesc)(D3DVERTEXBUFFER_DESC* Desc) override;
};

class D8IndexBuffer final : public D8Child<IDirect3DIndexBuffer8, d3d9::IDirect3DIndexBuffer9>
{
public:
    D8IndexBuffer(
        _In_ D8Device* Owner,
        _In_ d3d9::IDirect3DIndexBuffer9* Inner);

    STDMETHOD(QueryInterface)(REFIID Iid, VOID** Object) override;
    D8_RESOURCE_METHODS
    D8_PRIORITY_METHODS
    STDMETHOD_(D3DRESOURCETYPE, GetType)() override
    {
        return D3DRTYPE_INDEXBUFFER;
    }
    STDMETHOD(Lock)(UINT Offset, UINT Size, BYTE** Data, DWORD Flags) override;
    STDMETHOD(Unlock)() override;
    STDMETHOD(GetDesc)(D3DINDEXBUFFER_DESC* Desc) override;
};

#define D8_TEXTURE_METHODS                                                                             \
    STDMETHOD_(DWORD, SetLOD)(DWORD Lod) override                                                     \
    {                                                                                                  \
        return Wrapped->SetLOD(Lod);                                                                   \
    }                                                                                                  \
    STDMETHOD_(DWORD, GetLOD)() override                                                              \
    {                                                                                                  \
        return Wrapped->GetLOD();                                                                      \
    }                                                                                                  \
    STDMETHOD_(DWORD, GetLevelCount)() override                                                       \
    {                                                                                                  \
        return Wrapped->GetLevelCount();                                                               \
    }

struct D8TextureBinding
{
    D8TextureBinding(IDirect3DBaseTexture8* Outer, d3d9::IDirect3DBaseTexture9* Inner);
    ~D8TextureBinding();

    IDirect3DBaseTexture8* Outer;
    d3d9::IDirect3DBaseTexture9* Inner;
    D8TextureBinding* Next;
};

class D8Texture final : public D8Child<IDirect3DTexture8, d3d9::IDirect3DTexture9>
{
public:
    D8Texture(
        _In_ D8Device* Owner,
        _In_ d3d9::IDirect3DTexture9* Inner);

    ~D8Texture();

    STDMETHOD(QueryInterface)(REFIID Iid, VOID** Object) override;
    D8_RESOURCE_METHODS
    D8_PRIORITY_METHODS
    STDMETHOD_(D3DRESOURCETYPE, GetType)() override
    {
        return D3DRTYPE_TEXTURE;
    }
    D8_TEXTURE_METHODS
    STDMETHOD(GetLevelDesc)(UINT Level, D3DSURFACE_DESC* Desc) override;
    STDMETHOD(GetSurfaceLevel)(UINT Level, IDirect3DSurface8** Surface) override;
    STDMETHOD(LockRect)(UINT Level, D3DLOCKED_RECT* Locked, const RECT* Rect, DWORD Flags) override;
    STDMETHOD(UnlockRect)(UINT Level) override;
    STDMETHOD(AddDirtyRect)(const RECT* Rect) override;

private:
    D8TextureBinding Binding;
    D8Surface** Levels = nullptr;
    UINT LevelSlots = 0;

    D8Surface*
    LevelWrapper(
        _In_ UINT Slot,
        _In_ d3d9::IDirect3DSurface9* Inner);
};

class D8CubeTexture final : public D8Child<IDirect3DCubeTexture8, d3d9::IDirect3DCubeTexture9>
{
public:
    D8CubeTexture(
        _In_ D8Device* Owner,
        _In_ d3d9::IDirect3DCubeTexture9* Inner);

    ~D8CubeTexture();

    STDMETHOD(QueryInterface)(REFIID Iid, VOID** Object) override;
    D8_RESOURCE_METHODS
    D8_PRIORITY_METHODS
    STDMETHOD_(D3DRESOURCETYPE, GetType)() override
    {
        return D3DRTYPE_CUBETEXTURE;
    }
    D8_TEXTURE_METHODS
    STDMETHOD(GetLevelDesc)(UINT Level, D3DSURFACE_DESC* Desc) override;
    STDMETHOD(GetCubeMapSurface)(D3DCUBEMAP_FACES Face, UINT Level, IDirect3DSurface8** Surface) override;
    STDMETHOD(LockRect)(D3DCUBEMAP_FACES Face, UINT Level, D3DLOCKED_RECT* Locked, const RECT* Rect,
                        DWORD Flags) override;
    STDMETHOD(UnlockRect)(D3DCUBEMAP_FACES Face, UINT Level) override;
    STDMETHOD(AddDirtyRect)(D3DCUBEMAP_FACES Face, const RECT* Rect) override;

private:
    D8TextureBinding Binding;
    D8Surface** Levels = nullptr;
    UINT LevelSlots = 0;

    D8Surface*
    LevelWrapper(
        _In_ UINT Slot,
        _In_ d3d9::IDirect3DSurface9* Inner);
};

class D8VolumeTexture final : public D8Child<IDirect3DVolumeTexture8, d3d9::IDirect3DVolumeTexture9>
{
public:
    D8VolumeTexture(
        _In_ D8Device* Owner,
        _In_ d3d9::IDirect3DVolumeTexture9* Inner);

    ~D8VolumeTexture();

    STDMETHOD(QueryInterface)(REFIID Iid, VOID** Object) override;
    D8_RESOURCE_METHODS
    D8_PRIORITY_METHODS
    STDMETHOD_(D3DRESOURCETYPE, GetType)() override
    {
        return D3DRTYPE_VOLUMETEXTURE;
    }
    D8_TEXTURE_METHODS
    STDMETHOD(GetLevelDesc)(UINT Level, D3DVOLUME_DESC* Desc) override;
    STDMETHOD(GetVolumeLevel)(UINT Level, IDirect3DVolume8** Volume) override;
    STDMETHOD(LockBox)(UINT Level, D3DLOCKED_BOX* Locked, const D3DBOX* Box, DWORD Flags) override;
    STDMETHOD(UnlockBox)(UINT Level) override;
    STDMETHOD(AddDirtyBox)(const D3DBOX* Box) override;

private:
    D8TextureBinding Binding;
    D8Volume** Levels = nullptr;
    UINT LevelSlots = 0;

    D8Volume*
    LevelWrapper(
        _In_ UINT Slot,
        _In_ d3d9::IDirect3DVolume9* Inner);
};

class D8SwapChain final : public IDirect3DSwapChain8
{
public:
    D8SwapChain(
        _In_ D8Device* Owner,
        _In_ d3d9::IDirect3DSwapChain9* Inner);

    ~D8SwapChain();

    D8SwapChain(const D8SwapChain&) = delete;
    D8SwapChain& operator=(const D8SwapChain&) = delete;

    STDMETHOD(QueryInterface)(REFIID Iid, VOID** Object) override;
    STDMETHOD_(ULONG, AddRef)() override;
    STDMETHOD_(ULONG, Release)() override;
    STDMETHOD(Present)(const RECT* SourceRect, const RECT* DestRect, HWND DestWindowOverride,
                       const RGNDATA* DirtyRegion) override;
    STDMETHOD(GetBackBuffer)(UINT Index, D3DBACKBUFFER_TYPE Type, IDirect3DSurface8** Surface) override;

private:
    LONG References = 1;
    D8Device* Device;
    d3d9::IDirect3DSwapChain9* Wrapped;
};

IDirect3DSurface8*
D8WrapSurface(
    _In_ D8Device* Device,
    _In_opt_ d3d9::IDirect3DSurface9* Inner);

IDirect3DVolume8*
D8WrapVolume(
    _In_ D8Device* Device,
    _In_opt_ d3d9::IDirect3DVolume9* Inner);

IDirect3DBaseTexture8*
D8WrapTexture(
    _In_ D8Device* Device,
    _In_opt_ d3d9::IDirect3DBaseTexture9* Inner);

IDirect3DVertexBuffer8*
D8WrapVertexBuffer(
    _In_ D8Device* Device,
    _In_opt_ d3d9::IDirect3DVertexBuffer9* Inner);

IDirect3DIndexBuffer8*
D8WrapIndexBuffer(
    _In_ D8Device* Device,
    _In_opt_ d3d9::IDirect3DIndexBuffer9* Inner);

d3d9::IDirect3DSurface9*
D8InnerSurface(
    _In_opt_ IDirect3DSurface8* Surface);

d3d9::IDirect3DBaseTexture9*
D8InnerTexture(
    _In_opt_ IDirect3DBaseTexture8* Texture);

struct D8VertexShader
{
    d3d9::IDirect3DVertexDeclaration9* Declaration;
    d3d9::IDirect3DVertexShader9* Shader;
    DWORD* DeclarationTokens;
    UINT DeclarationTokenCount;
    DWORD* FunctionTokens;
    UINT FunctionTokenCount;
    DWORD* Constants;
    UINT ConstantTokens;
};

struct D8PixelShader
{
    d3d9::IDirect3DPixelShader9* Shader;
    DWORD* FunctionTokens;
    UINT FunctionTokenCount;
};

struct D8StateBlock
{
    d3d9::IDirect3DStateBlock9* Block;
    BOOLEAN HasVertexShader;
    BOOLEAN HasPixelShader;
    BOOLEAN HasIndices;
    BOOLEAN HasZBias;
    DWORD VertexShader;
    DWORD PixelShader;
    UINT BaseVertexIndex;
    DWORD ZBias;
};

class D8Device final : public IDirect3DDevice8
{
public:
    D8Device(
        _In_ D8Interface* Parent,
        _In_ d3d9::IDirect3DDevice9* Inner,
        _In_ const D3DPRESENT_PARAMETERS* Parameters);

    ~D8Device();

    D8Device(const D8Device&) = delete;
    D8Device& operator=(const D8Device&) = delete;

    d3d9::IDirect3DDevice9*
    Inner() const
    {
        return Wrapped;
    }

    IDirect3DSurface8*
    AdoptSurface(
        _In_ d3d9::IDirect3DSurface9* Inner);

    STDMETHOD(QueryInterface)(REFIID Iid, VOID** Object) override;
    STDMETHOD_(ULONG, AddRef)() override;
    STDMETHOD_(ULONG, Release)() override;
    STDMETHOD(TestCooperativeLevel)() override;
    STDMETHOD_(UINT, GetAvailableTextureMem)() override;
    STDMETHOD(ResourceManagerDiscardBytes)(DWORD Bytes) override;
    STDMETHOD(GetDirect3D)(IDirect3D8** Direct3D) override;
    STDMETHOD(GetDeviceCaps)(D3DCAPS8* Caps) override;
    STDMETHOD(GetDisplayMode)(D3DDISPLAYMODE* Mode) override;
    STDMETHOD(GetCreationParameters)(D3DDEVICE_CREATION_PARAMETERS* Parameters) override;
    STDMETHOD(SetCursorProperties)(UINT HotSpotX, UINT HotSpotY, IDirect3DSurface8* Bitmap) override;
    STDMETHOD_(VOID, SetCursorPosition)(UINT X, UINT Y, DWORD Flags) override;
    STDMETHOD_(BOOL, ShowCursor)(BOOL Show) override;
    STDMETHOD(CreateAdditionalSwapChain)(D3DPRESENT_PARAMETERS* Parameters, IDirect3DSwapChain8** SwapChain) override;
    STDMETHOD(Reset)(D3DPRESENT_PARAMETERS* Parameters) override;
    STDMETHOD(Present)(const RECT* SourceRect, const RECT* DestRect, HWND DestWindowOverride,
                       const RGNDATA* DirtyRegion) override;
    STDMETHOD(GetBackBuffer)(UINT Index, D3DBACKBUFFER_TYPE Type, IDirect3DSurface8** Surface) override;
    STDMETHOD(GetRasterStatus)(D3DRASTER_STATUS* Status) override;
    STDMETHOD_(VOID, SetGammaRamp)(DWORD Flags, const D3DGAMMARAMP* Ramp) override;
    STDMETHOD_(VOID, GetGammaRamp)(D3DGAMMARAMP* Ramp) override;
    STDMETHOD(CreateTexture)(UINT Width, UINT Height, UINT Levels, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool,
                             IDirect3DTexture8** Texture) override;
    STDMETHOD(CreateVolumeTexture)(UINT Width, UINT Height, UINT Depth, UINT Levels, DWORD Usage, D3DFORMAT Format,
                                   D3DPOOL Pool, IDirect3DVolumeTexture8** Texture) override;
    STDMETHOD(CreateCubeTexture)(UINT Edge, UINT Levels, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool,
                                 IDirect3DCubeTexture8** Texture) override;
    STDMETHOD(CreateVertexBuffer)(UINT Length, DWORD Usage, DWORD Fvf, D3DPOOL Pool,
                                  IDirect3DVertexBuffer8** Buffer) override;
    STDMETHOD(CreateIndexBuffer)(UINT Length, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool,
                                 IDirect3DIndexBuffer8** Buffer) override;
    STDMETHOD(CreateRenderTarget)(UINT Width, UINT Height, D3DFORMAT Format, D3DMULTISAMPLE_TYPE MultiSample,
                                  BOOL Lockable, IDirect3DSurface8** Surface) override;
    STDMETHOD(CreateDepthStencilSurface)(UINT Width, UINT Height, D3DFORMAT Format, D3DMULTISAMPLE_TYPE MultiSample,
                                         IDirect3DSurface8** Surface) override;
    STDMETHOD(CreateImageSurface)(UINT Width, UINT Height, D3DFORMAT Format, IDirect3DSurface8** Surface) override;
    STDMETHOD(CopyRects)(IDirect3DSurface8* Source, const RECT* SourceRects, UINT RectCount,
                         IDirect3DSurface8* Dest, const POINT* DestPoints) override;
    STDMETHOD(UpdateTexture)(IDirect3DBaseTexture8* Source, IDirect3DBaseTexture8* Dest) override;
    STDMETHOD(GetFrontBuffer)(IDirect3DSurface8* Dest) override;
    STDMETHOD(SetRenderTarget)(IDirect3DSurface8* RenderTarget, IDirect3DSurface8* DepthStencil) override;
    STDMETHOD(GetRenderTarget)(IDirect3DSurface8** RenderTarget) override;
    STDMETHOD(GetDepthStencilSurface)(IDirect3DSurface8** DepthStencil) override;
    STDMETHOD(BeginScene)() override;
    STDMETHOD(EndScene)() override;
    STDMETHOD(Clear)(DWORD Count, const D3DRECT* Rects, DWORD Flags, D3DCOLOR Color, float Z, DWORD Stencil) override;
    STDMETHOD(SetTransform)(D3DTRANSFORMSTATETYPE State, const D3DMATRIX* Matrix) override;
    STDMETHOD(GetTransform)(D3DTRANSFORMSTATETYPE State, D3DMATRIX* Matrix) override;
    STDMETHOD(MultiplyTransform)(D3DTRANSFORMSTATETYPE State, const D3DMATRIX* Matrix) override;
    STDMETHOD(SetViewport)(const D3DVIEWPORT8* Viewport) override;
    STDMETHOD(GetViewport)(D3DVIEWPORT8* Viewport) override;
    STDMETHOD(SetMaterial)(const D3DMATERIAL8* Material) override;
    STDMETHOD(GetMaterial)(D3DMATERIAL8* Material) override;
    STDMETHOD(SetLight)(DWORD Index, const D3DLIGHT8* Light) override;
    STDMETHOD(GetLight)(DWORD Index, D3DLIGHT8* Light) override;
    STDMETHOD(LightEnable)(DWORD Index, BOOL Enable) override;
    STDMETHOD(GetLightEnable)(DWORD Index, BOOL* Enable) override;
    STDMETHOD(SetClipPlane)(DWORD Index, const float* Plane) override;
    STDMETHOD(GetClipPlane)(DWORD Index, float* Plane) override;
    STDMETHOD(SetRenderState)(D3DRENDERSTATETYPE State, DWORD Value) override;
    STDMETHOD(GetRenderState)(D3DRENDERSTATETYPE State, DWORD* Value) override;
    STDMETHOD(BeginStateBlock)() override;
    STDMETHOD(EndStateBlock)(DWORD* Token) override;
    STDMETHOD(ApplyStateBlock)(DWORD Token) override;
    STDMETHOD(CaptureStateBlock)(DWORD Token) override;
    STDMETHOD(DeleteStateBlock)(DWORD Token) override;
    STDMETHOD(CreateStateBlock)(D3DSTATEBLOCKTYPE Type, DWORD* Token) override;
    STDMETHOD(SetClipStatus)(const D3DCLIPSTATUS8* Status) override;
    STDMETHOD(GetClipStatus)(D3DCLIPSTATUS8* Status) override;
    STDMETHOD(GetTexture)(DWORD Stage, IDirect3DBaseTexture8** Texture) override;
    STDMETHOD(SetTexture)(DWORD Stage, IDirect3DBaseTexture8* Texture) override;
    STDMETHOD(GetTextureStageState)(DWORD Stage, D3DTEXTURESTAGESTATETYPE Type, DWORD* Value) override;
    STDMETHOD(SetTextureStageState)(DWORD Stage, D3DTEXTURESTAGESTATETYPE Type, DWORD Value) override;
    STDMETHOD(ValidateDevice)(DWORD* Passes) override;
    STDMETHOD(GetInfo)(DWORD Id, VOID* Info, DWORD Size) override;
    STDMETHOD(SetPaletteEntries)(UINT Palette, const PALETTEENTRY* Entries) override;
    STDMETHOD(GetPaletteEntries)(UINT Palette, PALETTEENTRY* Entries) override;
    STDMETHOD(SetCurrentTexturePalette)(UINT Palette) override;
    STDMETHOD(GetCurrentTexturePalette)(UINT* Palette) override;
    STDMETHOD(DrawPrimitive)(D3DPRIMITIVETYPE Type, UINT StartVertex, UINT Count) override;
    STDMETHOD(DrawIndexedPrimitive)(D3DPRIMITIVETYPE Type, UINT MinIndex, UINT Vertices, UINT StartIndex,
                                    UINT Count) override;
    STDMETHOD(DrawPrimitiveUP)(D3DPRIMITIVETYPE Type, UINT Count, const VOID* Data, UINT Stride) override;
    STDMETHOD(DrawIndexedPrimitiveUP)(D3DPRIMITIVETYPE Type, UINT MinIndex, UINT Vertices, UINT Count,
                                      const VOID* Indices, D3DFORMAT IndexFormat, const VOID* Data,
                                      UINT Stride) override;
    STDMETHOD(ProcessVertices)(UINT SourceStart, UINT DestIndex, UINT Count, IDirect3DVertexBuffer8* Dest,
                               DWORD Flags) override;
    STDMETHOD(CreateVertexShader)(const DWORD* Declaration, const DWORD* Function, DWORD* Handle,
                                  DWORD Usage) override;
    STDMETHOD(SetVertexShader)(DWORD Handle) override;
    STDMETHOD(GetVertexShader)(DWORD* Handle) override;
    STDMETHOD(DeleteVertexShader)(DWORD Handle) override;
    STDMETHOD(SetVertexShaderConstant)(DWORD Register, const VOID* Data, DWORD Count) override;
    STDMETHOD(GetVertexShaderConstant)(DWORD Register, VOID* Data, DWORD Count) override;
    STDMETHOD(GetVertexShaderDeclaration)(DWORD Handle, VOID* Data, DWORD* Size) override;
    STDMETHOD(GetVertexShaderFunction)(DWORD Handle, VOID* Data, DWORD* Size) override;
    STDMETHOD(SetStreamSource)(UINT Stream, IDirect3DVertexBuffer8* Buffer, UINT Stride) override;
    STDMETHOD(GetStreamSource)(UINT Stream, IDirect3DVertexBuffer8** Buffer, UINT* Stride) override;
    STDMETHOD(SetIndices)(IDirect3DIndexBuffer8* Buffer, UINT BaseVertexIndex) override;
    STDMETHOD(GetIndices)(IDirect3DIndexBuffer8** Buffer, UINT* BaseVertexIndex) override;
    STDMETHOD(CreatePixelShader)(const DWORD* Function, DWORD* Handle) override;
    STDMETHOD(SetPixelShader)(DWORD Handle) override;
    STDMETHOD(GetPixelShader)(DWORD* Handle) override;
    STDMETHOD(DeletePixelShader)(DWORD Handle) override;
    STDMETHOD(SetPixelShaderConstant)(DWORD Register, const VOID* Data, DWORD Count) override;
    STDMETHOD(GetPixelShaderConstant)(DWORD Register, VOID* Data, DWORD Count) override;
    STDMETHOD(GetPixelShaderFunction)(DWORD Handle, VOID* Data, DWORD* Size) override;
    STDMETHOD(DrawRectPatch)(UINT Handle, const float* Segments, const D3DRECTPATCH_INFO* Info) override;
    STDMETHOD(DrawTriPatch)(UINT Handle, const float* Segments, const D3DTRIPATCH_INFO* Info) override;
    STDMETHOD(DeletePatch)(UINT Handle) override;

private:
    D8VertexShader*
    VertexShaderOf(
        _In_ DWORD Handle) const;

    D8PixelShader*
    PixelShaderOf(
        _In_ DWORD Handle) const;

    D8StateBlock*
    StateBlockOf(
        _In_ DWORD Token) const;

    HRESULT
    BindVertexShader(
        _In_ DWORD Handle);

    VOID
    NoteVertexShader(
        _In_ D8StateBlock* Block) const;

    VOID
    FreeVertexShader(
        _In_ D8VertexShader* Shader);

    HRESULT
    CopyRectsByLock(
        _In_ d3d9::IDirect3DSurface9* Source,
        _In_ const d3d9::D3DSURFACE_DESC* SourceDesc,
        _In_ const RECT* Area,
        _In_ d3d9::IDirect3DSurface9* Dest,
        _In_ POINT Where);

    HRESULT
    CopyRectsStaged(
        _In_ d3d9::IDirect3DSurface9* Source,
        _In_ const d3d9::D3DSURFACE_DESC* SourceDesc,
        _In_ const RECT* Area,
        _In_ d3d9::IDirect3DSurface9* Dest,
        _In_ POINT Where);

    VOID
    UpdatePresentParameters(
        _In_ const D3DPRESENT_PARAMETERS* Parameters);

    VOID
    SetDefaultState(VOID);

    VOID
    DropIdleSurfaces(VOID);

    LONG References = 1;
    D8Interface* Parent;
    d3d9::IDirect3DDevice9* Wrapped;
    D3DPRESENT_PARAMETERS PresentParameters;

    DWORD CurrentVertexShader = D3DFVF_XYZ;
    DWORD CurrentPixelShader = 0;
    UINT BaseVertexIndex = 0;
    DWORD ZBias = 0;
    DWORD LinePattern = 0;
    DWORD PatchSegments = D8DefaultPatchSegments;
    DWORD EdgeAntialias = 0;
    DWORD ZVisible = 0;

    D8StateBlock* Recording = nullptr;

    D8VertexShader* VertexShaders[D8MaxHandles] = {};
    D8PixelShader* PixelShaders[D8MaxHandles] = {};
    D8StateBlock* StateBlocks[D8MaxHandles] = {};

    D8Surface* OwnedSurfaces[D8MaxOwnedSurfaces] = {};
    UINT OwnedSurfaceCount = 0;
};

static constexpr DWORD
D8HandleOf(
    _In_ UINT Index)
{
    return (static_cast<DWORD>(Index) << 1) | 1;
}

static constexpr BOOLEAN
D8IsShaderHandle(
    _In_ DWORD Handle)
{
    return (Handle & 1) != 0;
}

static constexpr UINT
D8IndexOf(
    _In_ DWORD Handle)
{
    return static_cast<UINT>(Handle >> 1);
}

template <typename Interface8, typename Interface9>
D8Child<Interface8, Interface9>::D8Child(
    _In_ D8Device* Owner,
    _In_ Interface9* Inner,
    _In_ D8Kind ChildKind,
    _In_opt_ IUnknown* Container)
    : Kind(ChildKind), Holder(Container), Device(Owner), Wrapped(Inner)
{
    if (Kind == D8Kind::Standalone)
    {
        References = 1;
        Device->AddRef();
        Wrapped->AddRef();
    }
    D8SetWrapper(Wrapped, static_cast<Interface8*>(this));
    if (Kind == D8Kind::DeviceOwned)
    {
        IUnknown* Watcher = &Anchor;

        Wrapped->SetPrivateData(D8AnchorGuid, Watcher, sizeof(Watcher), D3DSPD_IUNKNOWN);
    }
}

template <typename Interface8, typename Interface9>
D8Child<Interface8, Interface9>::~D8Child()
{
    Interface9* Inner = Wrapped;

    if (Inner == nullptr)
        return;
    D8SetWrapper(Inner, nullptr);
    if (Kind == D8Kind::DeviceOwned)
        Inner->FreePrivateData(D8AnchorGuid);
    if (Kind == D8Kind::Standalone)
    {
        Inner->Release();
        Device->Release();
    }
}

/* GetStreamSource and the like still return a wrapper the application released while the device binds it */
template <typename Interface8, typename Interface9>
BOOLEAN
D8Child<Interface8, Interface9>::Sleep(VOID)
{
    IUnknown* Watcher = &Keeper;
    D8Device* Owner = Device;

    if (!IsBuffer)
        return FALSE;
    Keeper.Armed = TRUE;
    if (FAILED(Wrapped->SetPrivateData(D8DormantGuid, Watcher, sizeof(Watcher), D3DSPD_IUNKNOWN)))
    {
        Keeper.Armed = FALSE;
        return FALSE;
    }
    Wrapped->Release();
    Owner->Release();
    return TRUE;
}

template <typename Interface8, typename Interface9>
VOID
D8Child<Interface8, Interface9>::Wake(VOID)
{
    Wrapped->AddRef();
    Device->AddRef();
    Keeper.Armed = FALSE;
    Wrapped->FreePrivateData(D8DormantGuid);
}

template <typename Interface8, typename Interface9>
VOID
D8Child<Interface8, Interface9>::AcquireOwner(VOID)
{
    if (Wrapped != nullptr)
        Wrapped->AddRef();
    Device->AddRef();
}

/* The device goes last: releasing it may destroy the device, which deletes this wrapper */
template <typename Interface8, typename Interface9>
VOID
D8Child<Interface8, Interface9>::ReleaseOwner(VOID)
{
    D8Device* Owner = Device;

    if (Wrapped != nullptr)
        Wrapped->Release();
    Owner->Release();
}
