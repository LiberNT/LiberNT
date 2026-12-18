/*
 * PROJECT:     LiberNT Direct3D 10.1 core
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Core entry points behind d3d10_1.dll
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <d3d10_1.h>

#define D3D10_RUNTIME_VERSION 0x000a000100041770ull

HRESULT WINAPI
D3D10CoreCreateDevice1(
    _In_opt_ IDXGIFactory *Factory,
    _In_opt_ IDXGIAdapter *Adapter,
    _In_ UINT Flags,
    _In_ D3D10_FEATURE_LEVEL1 FeatureLevel,
    _Out_opt_ ID3D10Device1 **Device)
{
    UNREFERENCED_PARAMETER(Factory);
    UNREFERENCED_PARAMETER(Adapter);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(FeatureLevel);
    UNREFERENCED_PARAMETER(Device);
    return E_NOTIMPL;
}

HRESULT WINAPI
D3D10CoreGetSupportedVersions(
    _In_opt_ void *Count,
    _In_opt_ void *Versions)
{
    UNREFERENCED_PARAMETER(Count);
    UNREFERENCED_PARAMETER(Versions);
    return E_NOTIMPL;
}

UINT64 WINAPI
D3D10CoreGetVersion(void)
{
    return D3D10_RUNTIME_VERSION;
}

HRESULT WINAPI
D3D10CoreRegisterLayers(void)
{
    return E_NOTIMPL;
}
