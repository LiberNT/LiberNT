/*
 * PROJECT:     LiberNT ReactX Direct3D 8
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The IDirect3D8 object: adapters, modes, format checks and device creation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d8.hpp"

/* Direct3D 8 lists the modes of every display format in one table, 16 bit formats first */
static const D3DFORMAT D8DisplayFormats[] = { D3DFMT_X8R8G8B8, D3DFMT_R5G6B5, D3DFMT_X1R5G5B5 };

static constexpr DWORD D8BehaviorFlags = D3DCREATE_FPU_PRESERVE | D3DCREATE_MULTITHREADED |
                                         D3DCREATE_PUREDEVICE | D3DCREATE_SOFTWARE_VERTEXPROCESSING |
                                         D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_MIXED_VERTEXPROCESSING;

D8Interface::D8Interface(
    _In_ d3d9::IDirect3D9* Inner)
    : Core(Inner)
{
    Core->AddRef();
}

D8Interface::~D8Interface()
{
    Core->Release();
}

STDMETHODIMP
D8Interface::QueryInterface(
    REFIID Iid,
    VOID** Object)
{
    if (Object == nullptr)
        return E_POINTER;
    if (IsEqualGUID(Iid, IID_IUnknown) || IsEqualGUID(Iid, IID_IDirect3D8))
    {
        AddRef();
        *Object = static_cast<IDirect3D8*>(this);
        return S_OK;
    }
    *Object = nullptr;
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG)
D8Interface::AddRef()
{
    return InterlockedIncrement(&References);
}

STDMETHODIMP_(ULONG)
D8Interface::Release()
{
    LONG Left = InterlockedDecrement(&References);

    if (Left == 0)
        delete this;
    return Left;
}

STDMETHODIMP
D8Interface::RegisterSoftwareDevice(
    VOID* InitializeFunction)
{
    return Core->RegisterSoftwareDevice(InitializeFunction);
}

STDMETHODIMP_(UINT)
D8Interface::GetAdapterCount()
{
    return Core->GetAdapterCount();
}

STDMETHODIMP
D8Interface::GetAdapterIdentifier(
    UINT Adapter,
    DWORD Flags,
    D3DADAPTER_IDENTIFIER8* Identifier)
{
    d3d9::D3DADAPTER_IDENTIFIER9 Identifier9;
    HRESULT hr;

    if (Identifier == nullptr)
        return D3DERR_INVALIDCALL;
    if ((Flags & ~D3DENUM_NO_WHQL_LEVEL) != 0)
        return D3DERR_INVALIDCALL;

    hr = Core->GetAdapterIdentifier(Adapter, (Flags & D3DENUM_NO_WHQL_LEVEL) ? 0 : D3DENUM_WHQL_LEVEL,
                                    &Identifier9);
    if (FAILED(hr))
        return hr;

    CopyMemory(Identifier->Driver, Identifier9.Driver, sizeof(Identifier->Driver));
    CopyMemory(Identifier->Description, Identifier9.Description, sizeof(Identifier->Description));
    Identifier->DriverVersion = Identifier9.DriverVersion;
    Identifier->VendorId = Identifier9.VendorId;
    Identifier->DeviceId = Identifier9.DeviceId;
    Identifier->SubSysId = Identifier9.SubSysId;
    Identifier->Revision = Identifier9.Revision;
    Identifier->DeviceIdentifier = Identifier9.DeviceIdentifier;
    Identifier->WHQLLevel = Identifier9.WHQLLevel;
    return D3D_OK;
}

STDMETHODIMP_(UINT)
D8Interface::GetAdapterModeCount(
    UINT Adapter)
{
    UINT Count = 0;

    for (D3DFORMAT Format : D8DisplayFormats)
        Count += Core->GetAdapterModeCount(Adapter, static_cast<d3d9::D3DFORMAT>(Format));
    return Count;
}

STDMETHODIMP
D8Interface::EnumAdapterModes(
    UINT Adapter,
    UINT Mode,
    D3DDISPLAYMODE* DisplayMode)
{
    if (DisplayMode == nullptr || Adapter >= Core->GetAdapterCount())
        return D3DERR_INVALIDCALL;

    for (D3DFORMAT Format : D8DisplayFormats)
    {
        UINT Count = Core->GetAdapterModeCount(Adapter, static_cast<d3d9::D3DFORMAT>(Format));

        if (Mode < Count)
        {
            return Core->EnumAdapterModes(Adapter, static_cast<d3d9::D3DFORMAT>(Format), Mode,
                                          reinterpret_cast<d3d9::D3DDISPLAYMODE*>(DisplayMode));
        }
        Mode -= Count;
    }
    return D3DERR_INVALIDCALL;
}

STDMETHODIMP
D8Interface::GetAdapterDisplayMode(
    UINT Adapter,
    D3DDISPLAYMODE* DisplayMode)
{
    if (DisplayMode == nullptr)
        return D3DERR_INVALIDCALL;
    return Core->GetAdapterDisplayMode(Adapter, reinterpret_cast<d3d9::D3DDISPLAYMODE*>(DisplayMode));
}

static
D3DFORMAT
D8AlphaTwin(
    _In_ D3DFORMAT Format)
{
    switch (Format)
    {
    case D3DFMT_X8R8G8B8:
        return D3DFMT_A8R8G8B8;
    case D3DFMT_X1R5G5B5:
        return D3DFMT_A1R5G5B5;
    default:
        return Format;
    }
}

STDMETHODIMP
D8Interface::CheckDeviceType(
    UINT Adapter,
    D3DDEVTYPE DeviceType,
    D3DFORMAT DisplayFormat,
    D3DFORMAT BackBufferFormat,
    BOOL Windowed)
{
    if (DisplayFormat == D3DFMT_UNKNOWN || BackBufferFormat == D3DFMT_UNKNOWN)
        return D3DERR_INVALIDCALL;
    if (BackBufferFormat != DisplayFormat && BackBufferFormat != D8AlphaTwin(DisplayFormat))
        return D3DERR_NOTAVAILABLE;
    return Core->CheckDeviceType(Adapter, static_cast<d3d9::D3DDEVTYPE>(DeviceType),
                                 static_cast<d3d9::D3DFORMAT>(DisplayFormat),
                                 static_cast<d3d9::D3DFORMAT>(BackBufferFormat), Windowed);
}

STDMETHODIMP
D8Interface::CheckDeviceFormat(
    UINT Adapter,
    D3DDEVTYPE DeviceType,
    D3DFORMAT AdapterFormat,
    DWORD Usage,
    D3DRESOURCETYPE ResourceType,
    D3DFORMAT CheckFormat)
{
    /* Direct3D 8 has no format checks for buffers */
    if (ResourceType == D3DRTYPE_VERTEXBUFFER || ResourceType == D3DRTYPE_INDEXBUFFER)
        return D3DERR_INVALIDCALL;

    const auto Ask = [&](DWORD AskedUsage, d3d9::D3DRESOURCETYPE Type)
    {
        return Core->CheckDeviceFormat(Adapter, static_cast<d3d9::D3DDEVTYPE>(DeviceType),
                                       static_cast<d3d9::D3DFORMAT>(AdapterFormat), AskedUsage, Type,
                                       static_cast<d3d9::D3DFORMAT>(CheckFormat));
    };
    const DWORD TargetUsage = Usage & (D3DUSAGE_RENDERTARGET | D3DUSAGE_DEPTHSTENCIL);
    HRESULT hr;

    if (ResourceType == D3DRTYPE_SURFACE && Usage == 0)
        return D3DERR_INVALIDCALL;
    if (ResourceType == D3DRTYPE_VOLUME)
    {
        hr = Ask(TargetUsage, d3d9::D3DRTYPE_SURFACE);
        return SUCCEEDED(hr) || TargetUsage != 0 ? hr : Ask(Usage, d3d9::D3DRTYPE_TEXTURE);
    }
    if (ResourceType == D3DRTYPE_VOLUMETEXTURE && TargetUsage != 0)
    {
        hr = Ask(Usage, d3d9::D3DRTYPE_TEXTURE);
        return FAILED(hr) ? hr : Ask(Usage & ~TargetUsage, d3d9::D3DRTYPE_VOLUMETEXTURE);
    }
    return Ask(Usage, static_cast<d3d9::D3DRESOURCETYPE>(ResourceType));
}

STDMETHODIMP
D8Interface::CheckDeviceMultiSampleType(
    UINT Adapter,
    D3DDEVTYPE DeviceType,
    D3DFORMAT SurfaceFormat,
    BOOL Windowed,
    D3DMULTISAMPLE_TYPE MultiSampleType)
{
    /* One sample is no Direct3D 8 type; Direct3D 9 gave its value a new meaning */
    if (MultiSampleType == static_cast<D3DMULTISAMPLE_TYPE>(d3d9::D3DMULTISAMPLE_NONMASKABLE))
        return D3DERR_INVALIDCALL;
    return Core->CheckDeviceMultiSampleType(Adapter, static_cast<d3d9::D3DDEVTYPE>(DeviceType),
                                            static_cast<d3d9::D3DFORMAT>(SurfaceFormat), Windowed,
                                            static_cast<d3d9::D3DMULTISAMPLE_TYPE>(MultiSampleType), nullptr);
}

STDMETHODIMP
D8Interface::CheckDepthStencilMatch(
    UINT Adapter,
    D3DDEVTYPE DeviceType,
    D3DFORMAT AdapterFormat,
    D3DFORMAT RenderTargetFormat,
    D3DFORMAT DepthStencilFormat)
{
    return Core->CheckDepthStencilMatch(Adapter, static_cast<d3d9::D3DDEVTYPE>(DeviceType),
                                        static_cast<d3d9::D3DFORMAT>(AdapterFormat),
                                        static_cast<d3d9::D3DFORMAT>(RenderTargetFormat),
                                        static_cast<d3d9::D3DFORMAT>(DepthStencilFormat));
}

STDMETHODIMP
D8Interface::GetDeviceCaps(
    UINT Adapter,
    D3DDEVTYPE DeviceType,
    D3DCAPS8* Caps)
{
    d3d9::D3DCAPS9 Caps9;
    HRESULT hr;

    if (Caps == nullptr)
        return D3DERR_INVALIDCALL;
    hr = Core->GetDeviceCaps(Adapter, static_cast<d3d9::D3DDEVTYPE>(DeviceType), &Caps9);
    if (FAILED(hr))
        return hr;
    D8CapsFrom9(&Caps9, Caps);
    return D3D_OK;
}

STDMETHODIMP_(HMONITOR)
D8Interface::GetAdapterMonitor(
    UINT Adapter)
{
    return Core->GetAdapterMonitor(Adapter);
}

/* Windows has no 64-bit Direct3D 8, so x64 sets the x87 unit up as the 32-bit runtime does */
static
VOID
D8SetupFpu(
    _In_ DWORD BehaviorFlags)
{
#if (defined(_M_IX86) || defined(_M_AMD64)) && !defined(_M_ARM64EC)
    WORD Control = 0x007F;

    if ((BehaviorFlags & D3DCREATE_FPU_PRESERVE) == 0)
        __asm__ __volatile__("fldcw %0" : : "m"(Control));
#else
    UNREFERENCED_PARAMETER(BehaviorFlags);
#endif
}

STDMETHODIMP
D8Interface::CreateDevice(
    UINT Adapter,
    D3DDEVTYPE DeviceType,
    HWND FocusWindow,
    DWORD BehaviorFlags,
    D3DPRESENT_PARAMETERS* Parameters,
    IDirect3DDevice8** Device)
{
    d3d9::D3DPRESENT_PARAMETERS Parameters9;
    d3d9::IDirect3DDevice9* Inner = nullptr;
    D8Device* Object;
    HRESULT hr;

    if (Device == nullptr)
        return D3DERR_INVALIDCALL;
    *Device = nullptr;
    if (Parameters == nullptr || (BehaviorFlags & ~D8BehaviorFlags) != 0)
        return D3DERR_INVALIDCALL;

    if (Parameters->Windowed && Parameters->FullScreen_PresentationInterval != D3DPRESENT_INTERVAL_DEFAULT)
        return D3DERR_INVALIDCALL;
    hr = D8PresentParametersTo9(Parameters, &Parameters9);
    if (FAILED(hr))
        return hr;

    hr = Core->CreateDevice(Adapter, static_cast<d3d9::D3DDEVTYPE>(DeviceType), FocusWindow, BehaviorFlags,
                            &Parameters9, &Inner);
    if (FAILED(hr))
    {
        D8Trace(L"CreateDevice: the core refused the device (0x%08lX)", hr);
        return hr;
    }

    D3DPRESENT_PARAMETERS Effective = *Parameters;

    Parameters->BackBufferCount = Parameters9.BackBufferCount;
    Effective.BackBufferCount = Parameters9.BackBufferCount;
    Effective.BackBufferWidth = Parameters9.BackBufferWidth;
    Effective.BackBufferHeight = Parameters9.BackBufferHeight;
    Effective.BackBufferFormat = static_cast<D3DFORMAT>(Parameters9.BackBufferFormat);

    Object = new (std::nothrow) D8Device(this, Inner, &Effective);
    Inner->Release();
    if (Object == nullptr)
        return E_OUTOFMEMORY;
    D8SetupFpu(BehaviorFlags);
    *Device = Object;
    return D3D_OK;
}
