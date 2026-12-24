/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Direct3D 9 describes each adapter as DXGI does
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <d3d9.h>
#include <dxgi1_6.h>
#include <winver.h>
#include <wine/test.h>

static HRESULT (WINAPI *pCreateDXGIFactory1)(REFIID, void **);

static BOOL FindDxgiAdapter(LUID Luid, DXGI_ADAPTER_DESC1 *Desc)
{
    IDXGIFactory1 *Factory;
    IDXGIAdapter1 *Adapter;
    BOOL Found = FALSE;
    UINT i;

    if (FAILED(pCreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&Factory)))
        return FALSE;
    for (i = 0; !Found && IDXGIFactory1_EnumAdapters1(Factory, i, &Adapter) == S_OK; i++)
    {
        Found = SUCCEEDED(IDXGIAdapter1_GetDesc1(Adapter, Desc)) &&
                Desc->AdapterLuid.LowPart == Luid.LowPart && Desc->AdapterLuid.HighPart == Luid.HighPart;
        IDXGIAdapter1_Release(Adapter);
    }
    IDXGIFactory1_Release(Factory);
    return Found;
}

static BOOL FileVersion(const char *Name, LARGE_INTEGER *Version)
{
    VS_FIXEDFILEINFO *Info;
    BYTE Block[8192];
    UINT Size;

    if (!GetFileVersionInfoA(Name, 0, sizeof(Block), Block) || !VerQueryValueA(Block, "\\", (void **)&Info, &Size))
        return FALSE;
    Version->HighPart = Info->dwFileVersionMS;
    Version->LowPart = Info->dwFileVersionLS;
    return TRUE;
}

static void TestAdapter(IDirect3D9Ex *D3D, UINT Index)
{
    D3DADAPTER_IDENTIFIER9 Id, Quick;
    DXGI_ADAPTER_DESC1 Desc;
    LARGE_INTEGER Version;
    MONITORINFOEXA Monitor;
    char Description[128];
    LUID Luid;
    HRESULT hr;

    hr = IDirect3D9Ex_GetAdapterLUID(D3D, Index, &Luid);
    ok(hr == S_OK, "adapter %u: GetAdapterLUID 0x%08lx\n", Index, hr);
    memset(&Id, 0xCC, sizeof(Id));
    hr = IDirect3D9Ex_GetAdapterIdentifier(D3D, Index, 0, &Id);
    ok(hr == S_OK, "adapter %u: GetAdapterIdentifier 0x%08lx\n", Index, hr);
    if (hr != S_OK || !FindDxgiAdapter(Luid, &Desc))
    {
        skip("adapter %u has no DXGI adapter\n", Index);
        return;
    }
    trace("adapter %u: \"%s\" \"%s\" \"%s\" %04lx:%04lx %08lx %02lx version %08lx%08lx\n", Index, Id.Driver, Id.Description,
          Id.DeviceName, Id.VendorId, Id.DeviceId, Id.SubSysId, Id.Revision, Id.DriverVersion.HighPart, Id.DriverVersion.LowPart);
    WideCharToMultiByte(CP_ACP, 0, Desc.Description, -1, Description, sizeof(Description), NULL, NULL);
    ok(strcmp(Id.Description, Description) == 0, "adapter %u: \"%s\", DXGI has \"%s\"\n", Index, Id.Description, Description);
    ok(Id.VendorId == Desc.VendorId, "adapter %u: vendor %04lx, DXGI has %04x\n", Index, Id.VendorId, Desc.VendorId);
    ok(Id.DeviceId == Desc.DeviceId, "adapter %u: device %04lx, DXGI has %04x\n", Index, Id.DeviceId, Desc.DeviceId);
    ok(Id.SubSysId == Desc.SubSysId, "adapter %u: subsystem %08lx, DXGI has %08x\n", Index, Id.SubSysId, Desc.SubSysId);
    ok(Id.Revision == Desc.Revision, "adapter %u: revision %02lx, DXGI has %02x\n", Index, Id.Revision, Desc.Revision);

    Monitor.cbSize = sizeof(Monitor);
    ok(GetMonitorInfoA(IDirect3D9Ex_GetAdapterMonitor(D3D, Index), (MONITORINFO *)&Monitor), "adapter %u: no monitor\n", Index);
    ok(strcmp(Id.DeviceName, Monitor.szDevice) == 0, "adapter %u: \"%s\" shows on \"%s\"\n", Index, Id.DeviceName, Monitor.szDevice);
    ok(Id.Driver[0] != 0 && strchr(Id.Driver, '\\') == NULL, "adapter %u: driver \"%s\"\n", Index, Id.Driver);
    if (FileVersion(Id.Driver, &Version))
        ok(Id.DriverVersion.QuadPart == Version.QuadPart, "adapter %u: version %I64x, %s has %I64x\n", Index, Id.DriverVersion.QuadPart, Id.Driver, Version.QuadPart);
    if (Desc.VendorId == 0x1414 && Desc.DeviceId == 0x8c)
        ok(lstrcmpiA(Id.Driver, "d3d10warp.dll") == 0, "adapter %u: driver \"%s\"\n", Index, Id.Driver);

    hr = IDirect3D9Ex_GetAdapterIdentifier(D3D, Index, D3DENUM_NO_DRIVERVERSION, &Quick);
    ok(hr == S_OK, "adapter %u: 0x%08lx without the version\n", Index, hr);
    ok(Quick.DriverVersion.QuadPart == 0 && strcmp(Quick.Driver, Id.Driver) == 0 && Quick.DeviceId == Id.DeviceId, "adapter %u: \"%s\" %I64x without the version\n",
       Index, Quick.Driver, Quick.DriverVersion.QuadPart);
}

START_TEST(dxgi_identity)
{
    HRESULT (WINAPI *pDirect3DCreate9Ex)(UINT, IDirect3D9Ex **);
    IDirect3D9Ex *D3D;
    UINT i;

    pCreateDXGIFactory1 = (void *)GetProcAddress(LoadLibraryA("dxgi.dll"), "CreateDXGIFactory1");
    pDirect3DCreate9Ex = (void *)GetProcAddress(LoadLibraryA("d3d9.dll"), "Direct3DCreate9Ex");
    if (!pCreateDXGIFactory1 || !pDirect3DCreate9Ex || pDirect3DCreate9Ex(D3D_SDK_VERSION, &D3D) != S_OK)
    {
        skip("no Direct3D 9Ex\n");
        return;
    }
    ok(IDirect3D9Ex_GetAdapterCount(D3D) != 0, "no adapter\n");
    for (i = 0; i < IDirect3D9Ex_GetAdapterCount(D3D); i++)
        TestAdapter(D3D, i);
    IDirect3D9Ex_Release(D3D);
}
