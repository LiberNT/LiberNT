/*
 * PROJECT:     LiberNT DirectX Diagnostic Tool
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Feature levels and driver model of a display adapter
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define COBJMACROS
#include <d3d11.h>
#include <winternl.h>
#include <d3dkmthk.h>

static const D3D_FEATURE_LEVEL KnownFeatureLevels[] =
{
    D3D_FEATURE_LEVEL_12_2,
    D3D_FEATURE_LEVEL_12_1,
    D3D_FEATURE_LEVEL_12_0,
    D3D_FEATURE_LEVEL_11_1,
    D3D_FEATURE_LEVEL_11_0,
    D3D_FEATURE_LEVEL_10_1,
    D3D_FEATURE_LEVEL_10_0,
    D3D_FEATURE_LEVEL_9_3,
    D3D_FEATURE_LEVEL_9_2,
    D3D_FEATURE_LEVEL_9_1,
};

BOOL FormatFeatureLevels(UINT MaxLevel, PWSTR Text, SIZE_T Count)
{
    STRSAFE_LPWSTR End = Text;
    size_t Remaining = Count;
    BOOL Any = FALSE;
    UINT i;

    Text[0] = UNICODE_NULL;
    for (i = 0; i < ARRAYSIZE(KnownFeatureLevels); i++)
    {
        UINT Level = (UINT)KnownFeatureLevels[i];

        if (Level > MaxLevel)
            continue;
        if (FAILED(StringCchPrintfExW(End, Remaining, &End, &Remaining, 0, Any ? L",%u_%u" : L"%u_%u",
                                      (Level >> 12) & 0xF, (Level >> 8) & 0xF)))
        {
            Text[0] = UNICODE_NULL;
            return FALSE;
        }
        Any = TRUE;
    }
    return Any;
}

BOOL FormatDriverModel(UINT Version, PWSTR Text, SIZE_T Count)
{
    Text[0] = UNICODE_NULL;
    if (Version < KMT_DRIVERVERSION_WDDM_1_0)
        return FALSE;
    if (FAILED(StringCchPrintfW(Text, Count, L"WDDM %u.%u", Version / 1000, (Version % 1000) / 100)))
    {
        Text[0] = UNICODE_NULL;
        return FALSE;
    }
    return TRUE;
}

BOOL QueryDisplayDriverModel(PCWSTR DisplayName, PUINT Version)
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME Open = {0};
    D3DKMT_QUERYADAPTERINFO Query = {0};
    D3DKMT_CLOSEADAPTER Close = {0};
    D3DKMT_DRIVERVERSION DriverVersion = 0;
    NTSTATUS Status;


    *Version = 0;
    if (FAILED(StringCchCopyW(Open.DeviceName, ARRAYSIZE(Open.DeviceName), DisplayName)))
        return FALSE;
    if (!NT_SUCCESS(D3DKMTOpenAdapterFromGdiDisplayName(&Open)))
        return FALSE;

    Query.hAdapter = Open.hAdapter;
    Query.Type = KMTQAITYPE_DRIVERVERSION;
    Query.pPrivateDriverData = &DriverVersion;
    Query.PrivateDriverDataSize = sizeof(DriverVersion);
    Status = D3DKMTQueryAdapterInfo(&Query);

    Close.hAdapter = Open.hAdapter;
    D3DKMTCloseAdapter(&Close);

    if (!NT_SUCCESS(Status))
        return FALSE;
    *Version = (UINT)DriverVersion;
    return TRUE;
}

static BOOL AdapterOwnsDisplay(IDXGIAdapter1 *Adapter, PCWSTR DisplayName)
{
    IDXGIOutput *Output;
    DXGI_OUTPUT_DESC Desc;
    UINT i;

    for (i = 0; SUCCEEDED(IDXGIAdapter1_EnumOutputs(Adapter, i, &Output)); i++)
    {
        BOOL Match = SUCCEEDED(IDXGIOutput_GetDesc(Output, &Desc)) && !_wcsicmp(Desc.DeviceName, DisplayName);

        IDXGIOutput_Release(Output);
        if (Match)
            return TRUE;
    }
    return FALSE;
}

static IDXGIAdapter1 *FindDisplayAdapter(PCWSTR DisplayName)
{
    IDXGIFactory1 *Factory;
    IDXGIAdapter1 *Adapter;
    IDXGIAdapter1 *Found = NULL;
    UINT i;

    if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&Factory)))
        return NULL;
    for (i = 0; !Found && SUCCEEDED(IDXGIFactory1_EnumAdapters1(Factory, i, &Adapter)); i++)
    {
        if (AdapterOwnsDisplay(Adapter, DisplayName))
            Found = Adapter;
        else
            IDXGIAdapter1_Release(Adapter);
    }
    IDXGIFactory1_Release(Factory);
    return Found;
}

BOOL QueryDisplayFeatureLevel(PCWSTR DisplayName, PUINT MaxLevel)
{
    D3D_FEATURE_LEVEL Level = 0;
    IDXGIAdapter1 *Adapter;
    HRESULT hr = E_FAIL;
    UINT First;


    *MaxLevel = 0;
    Adapter = FindDisplayAdapter(DisplayName);
    if (!Adapter)
        return FALSE;

    /* An older runtime rejects the whole array when it holds a level it does not know. */
    for (First = 0; First < ARRAYSIZE(KnownFeatureLevels); First++)
    {
        hr = D3D11CreateDevice((IDXGIAdapter *)Adapter, D3D_DRIVER_TYPE_UNKNOWN, NULL, 0,
                               &KnownFeatureLevels[First], ARRAYSIZE(KnownFeatureLevels) - First,
                               D3D11_SDK_VERSION, NULL, &Level, NULL);
        if (hr != E_INVALIDARG)
            break;
    }
    IDXGIAdapter1_Release(Adapter);
    if (FAILED(hr) || Level == 0)
        return FALSE;
    *MaxLevel = (UINT)Level;
    return TRUE;
}
