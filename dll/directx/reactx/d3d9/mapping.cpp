/*
 * PROJECT:     LiberNT ReactX Direct3D 9
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Direct3D 9 on 12 as the driver of an adapter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "device.hpp"
#include <d3d12.h>
#include <dxgi1_4.h>
#include <d3d9on12ddi.h>

static D3D9ON12_PRIVATE_DDI_TABLE_VERSIONED D9MappingFunctions;
static HMODULE D9MappingModule;

static
BOOL
CALLBACK
D9ResolveMapping(
    _Inout_ PINIT_ONCE Once,
    _Inout_opt_ PVOID Parameter,
    _Out_opt_ PVOID* Context)
{
    PFND3D9ON12_GETPRIVATEDDITABLEVERSIONED GetTable;
    HMODULE Module = LoadLibraryExW(L"d3d9on12.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);

    if (Module == NULL)
    {
        D9Trace(L"cannot load d3d9on12.dll (%lu)", GetLastError());
        return TRUE;
    }

    GetTable = reinterpret_cast<PFND3D9ON12_GETPRIVATEDDITABLEVERSIONED>(
        GetProcAddress(Module, "GetPrivateDDITableVersioned"));
    if (GetTable == nullptr || FAILED(GetTable(&D9MappingFunctions, sizeof(D9MappingFunctions))) ||
        D9MappingFunctions.pfnOpenAdapter2 == nullptr || D9MappingFunctions.pfnKMTPresent == nullptr)
    {
        D9Trace(L"d3d9on12.dll does not offer the interface this runtime uses");
        FreeLibrary(Module);
        return TRUE;
    }
    D9MappingModule = Module;
    return TRUE;
}

static
const D3D9ON12_PRIVATE_DDI_TABLE_VERSIONED*
D9MappingTable(VOID)
{
    static INIT_ONCE Once = INIT_ONCE_STATIC_INIT;

    if (!InitOnceExecuteOnce(&Once, D9ResolveMapping, nullptr, nullptr) || D9MappingModule == NULL)
        return nullptr;
    return &D9MappingFunctions;
}

/* DXGI lists the renderer of a display-only adapter apart from the display it draws for */
static
HRESULT
D9OpenRenderAdapter(
    _In_ const D9Adapter* Adapter,
    _Outptr_ IDXGIAdapter** Render)
{
    HMODULE Dxgi = LoadLibraryExW(L"dxgi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    decltype(&CreateDXGIFactory1) CreateFactory;
    D3DKMT_ADAPTERTYPE Type = {};
    IDXGIFactory4* Factory = nullptr;
    HRESULT hr;

    *Render = nullptr;
    if (Dxgi == NULL)
        return HRESULT_FROM_WIN32(GetLastError());

    CreateFactory = reinterpret_cast<decltype(&CreateDXGIFactory1)>(GetProcAddress(Dxgi, "CreateDXGIFactory1"));
    hr = CreateFactory != nullptr ? CreateFactory(IID_PPV_ARGS(&Factory)) : E_NOINTERFACE;
    if (SUCCEEDED(hr))
    {
        hr = Factory->EnumAdapterByLuid(Adapter->AdapterLuid, IID_PPV_ARGS(Render));
        if (hr == DXGI_ERROR_NOT_FOUND &&
            NT_SUCCESS(D9QueryKernel(Adapter->KernelAdapter, KMTQAITYPE_ADAPTERTYPE, &Type, sizeof(Type))) &&
            Type.DisplaySupported && !Type.RenderSupported && !Type.IndirectDisplayDevice)
        {
            hr = Factory->EnumWarpAdapter(IID_PPV_ARGS(Render));
        }
        Factory->Release();
    }
    if (FAILED(hr))
        FreeLibrary(Dxgi);
    return hr;
}

static
BOOLEAN
D9EqualLuid(
    _In_ const LUID* First,
    _In_ const LUID* Second)
{
    return First->LowPart == Second->LowPart && First->HighPart == Second->HighPart;
}

VOID
D9TakeMappingRequest(
    _Inout_ D9Adapter* Adapter,
    _In_reads_(Count) const D3D9ON12_ARGS* Overrides,
    _In_ UINT Count)
{
    IDXGIAdapter* Render = nullptr;
    DXGI_ADAPTER_DESC Desc = {};
    BOOLEAN Known = SUCCEEDED(D9OpenRenderAdapter(Adapter, &Render)) && SUCCEEDED(Render->GetDesc(&Desc));

    if (Render != nullptr)
        Render->Release();

    for (UINT Index = 0; Index < Count; Index++)
    {
        const D3D9ON12_ARGS& Mapping = Overrides[Index];
        ID3D12Device* Device = nullptr;

        if (Mapping.pD3D12Device != nullptr)
        {
            LUID Luid;

            if (FAILED(Mapping.pD3D12Device->QueryInterface(IID_PPV_ARGS(&Device))))
                continue;
            Luid = Device->GetAdapterLuid();
            if (!D9EqualLuid(&Luid, &Adapter->AdapterLuid) && (!Known || !D9EqualLuid(&Luid, &Desc.AdapterLuid)))
            {
                Device->Release();
                continue;
            }
        }

        Adapter->Request = Mapping.Enable9On12 ? D9MappingRequest::Mapping : D9MappingRequest::Native;
        if (Mapping.Enable9On12 && Device != nullptr)
        {
            Adapter->Device12 = Device;
            Device->AddRef();
            Adapter->NodeMask12 = Mapping.NodeMask;
            if (Mapping.NumQueues != 0 && Mapping.ppD3D12Queues[0] != nullptr)
            {
                Adapter->Queue12 = Mapping.ppD3D12Queues[0];
                Adapter->Queue12->AddRef();
            }
        }
        if (Device != nullptr)
            Device->Release();
        return;
    }
}

VOID
D9ReleaseMapping(
    _Inout_ D9Adapter* Adapter)
{
    if (Adapter->Queue12 != nullptr)
        Adapter->Queue12->Release();
    Adapter->Queue12 = nullptr;
    if (Adapter->Device12 != nullptr)
        Adapter->Device12->Release();
    Adapter->Device12 = nullptr;
}

/* Direct3D 9 on 12 needs a Direct3D 12 device; an adapter too old for one stays with its own driver */
BOOLEAN
D9LoadMapping(
    _Inout_ D9Adapter* Adapter)
{
    PFN_D3D12_CREATE_DEVICE Create;
    IDXGIAdapter* Render = nullptr;
    HMODULE Module12;
    HRESULT hr;

    if (D9MappingTable() == nullptr)
        return FALSE;
    Adapter->Module = D9MappingModule;
    if (Adapter->Device12 != nullptr)
        return TRUE;

    hr = D9OpenRenderAdapter(Adapter, &Render);
    if (FAILED(hr))
    {
        D9Trace(L"DXGI does not know the adapter of %S (0x%08lX)", Adapter->DeviceName, hr);
        return FALSE;
    }

    Module12 = LoadLibraryExW(L"d3d12.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    Create = Module12 != NULL
        ? reinterpret_cast<PFN_D3D12_CREATE_DEVICE>(GetProcAddress(Module12, "D3D12CreateDevice"))
        : nullptr;
    hr = Create != nullptr ? Create(Render, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&Adapter->Device12)) : E_NOINTERFACE;
    Render->Release();
    if (FAILED(hr))
    {
        Adapter->Device12 = nullptr;
        D9Trace(L"%S has no Direct3D 12 device (0x%08lX)", Adapter->DeviceName, hr);
        return FALSE;
    }
    return TRUE;
}

HRESULT
D9OpenMapping(
    _In_ const D9Adapter* Adapter,
    _Inout_ D3DDDIARG_OPENADAPTER* Args)
{
    const D3D9ON12_PRIVATE_DDI_TABLE_VERSIONED* Table = D9MappingTable();
    D3D9ON12_PRIVATE_CALLBACKS Private = {};
    D3D9ON12_CREATE_DEVICE_ARGS2 Create = {};
    IUnknown* Queue = Adapter->Queue12;
    LUID Luid;

    if (Table == nullptr || Adapter->Device12 == nullptr)
        return E_FAIL;

    Luid = Adapter->Device12->GetAdapterLuid();
    Create.pD3D12Device = Adapter->Device12;
    Create.ppD3D12Queues = Queue != nullptr ? &Queue : nullptr;
    Create.NumQueues = Queue != nullptr ? 1 : 0;
    Create.NodeMask = Adapter->NodeMask12;
    Create.D3D9On12InterfaceVersion = 2;
    Create.pPrivateCallbacks = &Private;
    return Table->pfnOpenAdapter2(Args, &Luid, &Create);
}

HRESULT
D9Device::PresentMapped(
    _In_ D9Resource* Source,
    _In_ HWND Window,
    _In_ UINT Interval)
{
    D3DKMT_PRESENT* Present = &PendingPresent;
    D3DDDI_PRESENTFLAGS DriverFlags = {};
    HRESULT hr;

    ZeroMemory(Present, sizeof(*Present));
    Present->hWindow = Window;
    Present->Flags.Blt = TRUE;
    Present->FlipInterval = static_cast<D3DDDI_FLIPINTERVAL_TYPE>(Interval);
    DriverFlags.Blt = TRUE;
    DrainBatch();
    hr = DriverPresent(Source->DriverResource, NULL, DriverFlags.Value);
    if (Lost)
        return D3DERR_DEVICELOST;
    return hr;
}

static
BOOLEAN
D9ClipStretch(
    _In_ const RECT* From,
    _In_ const RECT* To,
    _In_ const RECT* Bounds,
    _Out_ RECT* Source,
    _Out_ RECT* Dest)
{
    LONGLONG Width = static_cast<LONGLONG>(To->right) - To->left;
    LONGLONG Height = static_cast<LONGLONG>(To->bottom) - To->top;
    LONGLONG FromWidth = static_cast<LONGLONG>(From->right) - From->left;
    LONGLONG FromHeight = static_cast<LONGLONG>(From->bottom) - From->top;

    if (Width <= 0 || Height <= 0 || !IntersectRect(Dest, To, Bounds))
        return FALSE;
    Source->left = static_cast<LONG>(From->left + (Dest->left - To->left) * FromWidth / Width);
    Source->top = static_cast<LONG>(From->top + (Dest->top - To->top) * FromHeight / Height);
    Source->right = static_cast<LONG>(From->left + ((Dest->right - To->left) * FromWidth + Width - 1) / Width);
    Source->bottom = static_cast<LONG>(From->top + ((Dest->bottom - To->top) * FromHeight + Height - 1) / Height);
    return !IsRectEmpty(Source);
}

/* The mapping layer always shows a whole buffer over the whole client area */
HRESULT
D9SwapChain::PresentMapped(
    _In_ HWND Target,
    _In_ const RECT* Client,
    _In_ const RECT* From,
    _In_ const RECT* To,
    _In_ DWORD Flags)
{
    D9Resource* Source = BackBuffers[0]->DriverResource();
    UINT Interval = D9RefreshInterval(Parameters.PresentationInterval, Flags);
    RECT Whole = { 0, 0, static_cast<LONG>(Parameters.BackBufferWidth),
                   static_cast<LONG>(Parameters.BackBufferHeight) };
    D3DDDIARG_BLT Blt = {};
    HRESULT hr;

    if (EqualRect(From, &Whole) && EqualRect(To, Client) && WindowImage == nullptr)
    {
        hr = Device->PresentMapped(Source, Target, Interval);
        ShownWhole = SUCCEEDED(hr);
        return hr;
    }

    if (!D9ClipStretch(From, To, Client, &Blt.SrcRect, &Blt.DstRect))
        return S_OK;

    if (WindowImage == nullptr || WindowImageWidth != static_cast<UINT>(Client->right) ||
        WindowImageHeight != static_cast<UINT>(Client->bottom))
    {
        D3DSURFACE_DESC Desc = {};

        if (WindowImage != nullptr)
            WindowImage->Abandon();
        Desc.Format = Parameters.BackBufferFormat;
        Desc.Type = D3DRTYPE_SURFACE;
        Desc.Usage = D3DUSAGE_RENDERTARGET;
        Desc.Pool = D3DPOOL_DEFAULT;
        Desc.Width = Client->right;
        Desc.Height = Client->bottom;
        WindowImage = new (std::nothrow) D9Surface(Device, static_cast<IDirect3DSwapChain9*>(this), &Desc, FALSE,
                                                   FALSE);
        if (WindowImage == nullptr)
            return E_OUTOFMEMORY;
        hr = WindowImage->Create();
        if (FAILED(hr))
        {
            WindowImage->Abandon();
            WindowImage = nullptr;
            return hr;
        }
        WindowImageWidth = Desc.Width;
        WindowImageHeight = Desc.Height;

        /* The window shows the last buffer presented whole, which rotation moved to the end */
        if (ShownWhole)
        {
            D3DDDIARG_BLT Seed = {};

            Seed.hSrcResource = BackBuffers[BackBufferCount - 1]->DriverResource()->DriverResource;
            Seed.SrcRect = Whole;
            Seed.hDstResource = WindowImage->DriverResource()->DriverResource;
            Seed.DstRect = *Client;
            Seed.Flags.Linear = !EqualRect(&Whole, Client);
            Seed.Flags.Point = !Seed.Flags.Linear;
            hr = Device->DriverBlt(&Seed);
            if (FAILED(hr))
                return hr;
        }
    }

    Blt.hSrcResource = Source->DriverResource;
    Blt.hDstResource = WindowImage->DriverResource()->DriverResource;
    Blt.Flags.Linear = Blt.SrcRect.right - Blt.SrcRect.left != Blt.DstRect.right - Blt.DstRect.left ||
                       Blt.SrcRect.bottom - Blt.SrcRect.top != Blt.DstRect.bottom - Blt.DstRect.top;
    Blt.Flags.Point = !Blt.Flags.Linear;
    hr = Device->DriverBlt(&Blt);
    if (FAILED(hr))
        return hr;
    hr = Device->PresentMapped(WindowImage->DriverResource(), Target, Interval);
    ShownWhole = SUCCEEDED(hr) && EqualRect(From, &Whole) && EqualRect(To, Client);
    return hr;
}

HRESULT
D9Device::MappedPresentCallback(
    _Inout_ D3DKMT_PRESENT* Present)
{
    HRESULT hr = D9MappingTable()->pfnKMTPresent(DriverDevice, Present);

    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_HUNG || hr == DXGI_ERROR_DEVICE_RESET)
    {
        Lost = TRUE;
        PresentResult = D3DERR_DEVICELOST;
    }
    else if (FAILED(hr))
    {
        D9Trace(L"Direct3D 9 on 12 could not present 0x%08lX", hr);
        PresentResult = D3DERR_DRIVERINTERNALERROR;
    }
    else if (hr == DXGI_STATUS_OCCLUDED && IsEx)
    {
        PresentResult = S_PRESENT_OCCLUDED;
    }
    return S_OK;
}
