/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The software render adapter's user-mode drivers load and create Direct3D 11 and 12 devices
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include "precomp.h"
#include <dxgi.h>
#include <d3d11.h>
#include <d3d12.h>

typedef HRESULT (WINAPI *PFN_CREATE_FACTORY1)(REFIID, void **);
typedef HRESULT (WINAPI *PFN_D3D11_CREATE_DEVICE)(IDXGIAdapter *, D3D_DRIVER_TYPE, HMODULE, UINT,
                                                  const D3D_FEATURE_LEVEL *, UINT, UINT, ID3D11Device **,
                                                  D3D_FEATURE_LEVEL *, ID3D11DeviceContext **);
typedef HRESULT (WINAPI *PFN_D3D12_CREATE_DEVICE)(IUnknown *, D3D_FEATURE_LEVEL, REFIID, void **);

static const GUID BasicRenderIID_IDXGIFactory1 =
    {0x770aae78, 0xf26f, 0x4dba, {0xa8, 0x29, 0x25, 0x3c, 0x83, 0xd1, 0xb3, 0x87}};
static const GUID BasicRenderIID_ID3D12Device =
    {0x189819f1, 0x1db6, 0x4b57, {0xbe, 0x54, 0x18, 0x21, 0x33, 0x9b, 0x85, 0xf7}};

static PFND3DKMT_QUERYADAPTERINFO QueryAdapterInfo;

static BOOL
FindSoftwareRenderAdapter(LUID *Luid)
{
    PFN_D3DKMTEnumAdapters EnumAdapters = (PFN_D3DKMTEnumAdapters)LoadD3DKMTProc("D3DKMTEnumAdapters");
    D3DKMT_ENUMADAPTERS Adapters;
    BOOL Found = FALSE;
    ULONG i;

    if (!EnumAdapters)
        return FALSE;
    memset(&Adapters, 0, sizeof(Adapters));
    if (!NT_SUCCESS(EnumAdapters(&Adapters)))
        return FALSE;
    for (i = 0; i < Adapters.NumAdapters; i++)
    {
        D3DKMT_QUERYADAPTERINFO Query;
        D3DKMT_ADAPTERTYPE Type;

        memset(&Type, 0, sizeof(Type));
        memset(&Query, 0, sizeof(Query));
        Query.hAdapter = Adapters.Adapters[i].hAdapter;
        Query.Type = KMTQAITYPE_ADAPTERTYPE;
        Query.pPrivateDriverData = &Type;
        Query.PrivateDriverDataSize = sizeof(Type);
        if (!Found && NT_SUCCESS(QueryAdapterInfo(&Query)) && Type.SoftwareDevice && Type.RenderSupported)
        {
            *Luid = Adapters.Adapters[i].AdapterLuid;
            Found = TRUE;
        }
        CloseAdapter(Adapters.Adapters[i].hAdapter);
    }
    return Found;
}

static BOOL
QueryDriverName(D3DKMT_HANDLE Adapter, KMTUMDVERSION Version, WCHAR *Name)
{
    D3DKMT_QUERYADAPTERINFO Query;
    D3DKMT_UMDFILENAMEINFO Info;

    memset(&Info, 0, sizeof(Info));
    Info.Version = Version;
    memset(&Query, 0, sizeof(Query));
    Query.hAdapter = Adapter;
    Query.Type = KMTQAITYPE_UMDRIVERNAME;
    Query.pPrivateDriverData = &Info;
    Query.PrivateDriverDataSize = sizeof(Info);
    if (!NT_SUCCESS(QueryAdapterInfo(&Query)) || !Info.UmdFileName[0])
        return FALSE;
    Info.UmdFileName[MAX_PATH - 1] = UNICODE_NULL;
    wcscpy(Name, Info.UmdFileName);
    return TRUE;
}

static BOOL
SoftwarePackageMissing(const WCHAR *Name)
{
    const WCHAR *Base = Name, *Cursor;
    WCHAR Path[MAX_PATH];
    UINT Length;

    for (Cursor = Name; *Cursor; Cursor++)
        if (*Cursor == L'\\' || *Cursor == L'/')
            Base = Cursor + 1;
    if (_wcsnicmp(Base, L"softgpud3d", 10) != 0)
        return FALSE;
    Length = GetSystemDirectoryW(Path, ARRAYSIZE(Path));
    if (!Length || Length + 1 + wcslen(Base) >= ARRAYSIZE(Path) || Length + 20 >= ARRAYSIZE(Path))
        return FALSE;
    Path[Length] = L'\\';
    wcscpy(Path + Length + 1, Base);
    if (GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES)
        return FALSE;
    wcscpy(Path + Length, L"\\mesa_llvmpipe.dll");
    return GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES;
}

static IDXGIAdapter *
OpenDxgiAdapter(LUID Luid)
{
    PFN_CREATE_FACTORY1 CreateFactory;
    IDXGIFactory1 *Factory = NULL;
    IDXGIAdapter1 *Adapter;
    DXGI_ADAPTER_DESC1 Desc;
    HMODULE Dxgi = LoadLibraryW(L"dxgi.dll");
    UINT i;

    CreateFactory = Dxgi ? (PFN_CREATE_FACTORY1)GetProcAddress(Dxgi, "CreateDXGIFactory1") : NULL;
    if (!CreateFactory || FAILED(CreateFactory(&BasicRenderIID_IDXGIFactory1, (void **)&Factory)))
        return NULL;
    for (i = 0; IDXGIFactory1_EnumAdapters1(Factory, i, &Adapter) == S_OK; i++)
    {
        if (SUCCEEDED(IDXGIAdapter1_GetDesc1(Adapter, &Desc)) && Desc.AdapterLuid.LowPart == Luid.LowPart &&
            Desc.AdapterLuid.HighPart == Luid.HighPart)
        {
            IDXGIFactory1_Release(Factory);
            return (IDXGIAdapter *)Adapter;
        }
        IDXGIAdapter1_Release(Adapter);
    }
    IDXGIFactory1_Release(Factory);
    return NULL;
}

static void
Test_SoftwareRenderDevices(LUID Luid)
{
    static const D3D_FEATURE_LEVEL Levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
    PFN_D3D11_CREATE_DEVICE CreateDevice11;
    PFN_D3D12_CREATE_DEVICE CreateDevice12;
    ID3D11DeviceContext *Context = NULL;
    ID3D11Device *Device11 = NULL;
    ID3D12Device *Device12 = NULL;
    D3D_FEATURE_LEVEL Level = 0;
    IDXGIAdapter *Adapter;
    HMODULE D3d11, D3d12;
    HRESULT hr;

    D3d11 = LoadLibraryW(L"d3d11.dll");
    CreateDevice11 = D3d11 ? (PFN_D3D11_CREATE_DEVICE)GetProcAddress(D3d11, "D3D11CreateDevice") : NULL;
    ok(CreateDevice11 != NULL, "d3d11.dll exports no D3D11CreateDevice\n");
    if (CreateDevice11)
    {
        hr = CreateDevice11(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, Levels, ARRAYSIZE(Levels), D3D11_SDK_VERSION,
                            &Device11, &Level, &Context);
        ok(hr == S_OK, "D3D11CreateDevice(WARP) returned %#lx\n", hr);
        ok(Device11 != NULL && Context != NULL, "WARP device %p, context %p\n", Device11, Context);
        ok(Level >= D3D_FEATURE_LEVEL_11_0, "WARP feature level %#x\n", Level);
        if (Context)
            ID3D11DeviceContext_Release(Context);
        if (Device11)
            ID3D11Device_Release(Device11);
    }

    Adapter = OpenDxgiAdapter(Luid);
    ok(Adapter != NULL, "DXGI lists no adapter with the software render adapter's LUID %08lx:%08lx\n",
       (ULONG)Luid.HighPart, Luid.LowPart);
    if (!Adapter)
        return;
    if (CreateDevice11)
    {
        Context = NULL;
        Device11 = NULL;
        Level = 0;
        hr = CreateDevice11(Adapter, D3D_DRIVER_TYPE_UNKNOWN, NULL, 0, Levels, ARRAYSIZE(Levels), D3D11_SDK_VERSION,
                            &Device11, &Level, &Context);
        ok(hr == S_OK, "D3D11CreateDevice on the software render adapter returned %#lx\n", hr);
        ok(Level >= D3D_FEATURE_LEVEL_11_0, "software render adapter feature level %#x\n", Level);
        if (Context)
            ID3D11DeviceContext_Release(Context);
        if (Device11)
            ID3D11Device_Release(Device11);
    }

    D3d12 = LoadLibraryW(L"d3d12.dll");
    CreateDevice12 = D3d12 ? (PFN_D3D12_CREATE_DEVICE)GetProcAddress(D3d12, "D3D12CreateDevice") : NULL;
    ok(CreateDevice12 != NULL, "d3d12.dll exports no D3D12CreateDevice\n");
    if (CreateDevice12)
    {
        hr = CreateDevice12((IUnknown *)Adapter, D3D_FEATURE_LEVEL_11_0, &BasicRenderIID_ID3D12Device,
                            (void **)&Device12);
        ok(hr == S_OK && Device12 != NULL, "D3D12CreateDevice on the software render adapter returned %#lx\n", hr);
        if (Device12)
            ID3D12Device_Release(Device12);
    }
    IDXGIAdapter_Release(Adapter);
}

START_TEST(basicrender)
{
    static const KMTUMDVERSION Versions[] = { KMTUMDVERSION_DX11, KMTUMDVERSION_DX12 };
    D3DKMT_OPENADAPTERFROMLUID Open;
    PFN_D3DKMTOpenAdapterFromLuid OpenFromLuid;
    WCHAR Name[MAX_PATH];
    HMODULE Driver;
    BOOL Found, Named;
    LUID Luid;
    UINT i;

    QueryAdapterInfo = (PFND3DKMT_QUERYADAPTERINFO)LoadD3DKMTProc("D3DKMTQueryAdapterInfo");
    OpenFromLuid = (PFN_D3DKMTOpenAdapterFromLuid)LoadD3DKMTProc("D3DKMTOpenAdapterFromLuid");
    if (!QueryAdapterInfo || !OpenFromLuid)
    {
        skip("D3DKMTQueryAdapterInfo or D3DKMTOpenAdapterFromLuid is not exported\n");
        return;
    }
    Found = FindSoftwareRenderAdapter(&Luid);
    ok(Found, "no adapter reports a software render device\n");
    if (!Found)
        return;
    memset(&Open, 0, sizeof(Open));
    Open.AdapterLuid = Luid;
    ok_hex(OpenFromLuid(&Open), STATUS_SUCCESS);
    if (!Open.hAdapter)
        return;
    for (i = 0; i < ARRAYSIZE(Versions); i++)
    {
        Named = QueryDriverName(Open.hAdapter, Versions[i], Name);
        ok(Named, "the software render adapter names no version %u user-mode driver\n", (unsigned)Versions[i]);
        if (!Named)
            continue;
        trace("software render adapter, version %u: %S\n", (unsigned)Versions[i], Name);
        if (SoftwarePackageMissing(Name))
        {
            skip("%S belongs to the optional software graphics package, which is not installed\n", Name);
            CloseAdapter(Open.hAdapter);
            return;
        }
        Driver = LoadLibraryExW(Name, NULL, (Name[0] && Name[1] == L':') ? LOAD_WITH_ALTERED_SEARCH_PATH : 0);
        ok(Driver != NULL, "the software render adapter's version %u driver %S does not load, error %lu\n",
           (unsigned)Versions[i], Name, GetLastError());
        if (Driver)
            FreeLibrary(Driver);
    }
    CloseAdapter(Open.hAdapter);
    Test_SoftwareRenderDevices(Luid);
}
