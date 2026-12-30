/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check which numbers the DXGI device manager gives its handles
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <d3d11.h>
#include <mfapi.h>
#include <mfobjects.h>
#include <mferror.h>

static ULONG
Open(
    _In_ IMFDXGIDeviceManager *Manager)
{
    HANDLE Handle = NULL;
    HRESULT hr = IMFDXGIDeviceManager_OpenDeviceHandle(Manager, &Handle);

    ok(hr == S_OK, "OpenDeviceHandle returned 0x%lx\n", hr);
    return HandleToULong(Handle);
}

static VOID
Close(
    _In_ IMFDXGIDeviceManager *Manager,
    _In_ ULONG Handle,
    _In_ HRESULT Expected)
{
    HRESULT hr = IMFDXGIDeviceManager_CloseDeviceHandle(Manager, ULongToHandle(Handle));

    ok(hr == Expected, "CloseDeviceHandle of %lu returned 0x%lx\n", Handle, hr);
}

static VOID
Test(
    _In_ IMFDXGIDeviceManager *Manager,
    _In_ ULONG Handle,
    _In_ HRESULT Expected)
{
    HRESULT hr = IMFDXGIDeviceManager_TestDevice(Manager, ULongToHandle(Handle));

    ok(hr == Expected, "TestDevice of %lu returned 0x%lx\n", Handle, hr);
}

START_TEST(DeviceHandles)
{
    static const D3D_DRIVER_TYPE Drivers[] = { D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP };
    IMFDXGIDeviceManager *Manager;
    ID3D11Device *Device = NULL;
    ULONG Handle, Index;
    HRESULT hr = E_FAIL;
    UINT Token;

    for (Index = 0; Index < _countof(Drivers) && FAILED(hr); Index++)
        hr = D3D11CreateDevice(NULL, Drivers[Index], NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, NULL);
    if (FAILED(hr))
    {
        skip("No Direct3D 11 device, 0x%lx\n", hr);
        return;
    }
    hr = MFCreateDXGIDeviceManager(&Token, &Manager);
    ok(hr == S_OK, "MFCreateDXGIDeviceManager returned 0x%lx\n", hr);
    if (FAILED(hr))
    {
        ID3D11Device_Release(Device);
        return;
    }
    hr = IMFDXGIDeviceManager_ResetDevice(Manager, (IUnknown *)Device, Token);
    ok(hr == S_OK, "ResetDevice returned 0x%lx\n", hr);

    for (Index = 1; Index <= 3; Index++)
    {
        Handle = Open(Manager);
        ok(Handle == Index, "Handle %lu is %lu\n", Index, Handle);
    }
    Close(Manager, 1, S_OK);
    Close(Manager, 1, E_HANDLE);
    Handle = Open(Manager);
    ok(Handle == 1, "The free number was not used again: %lu\n", Handle);
    Handle = Open(Manager);
    ok(Handle == 4, "The next handle is %lu\n", Handle);
    Close(Manager, 1, S_OK);
    Test(Manager, 1, E_HANDLE);

    hr = IMFDXGIDeviceManager_ResetDevice(Manager, (IUnknown *)Device, Token);
    ok(hr == S_OK, "ResetDevice returned 0x%lx\n", hr);
    Test(Manager, 2, MF_E_DXGI_NEW_VIDEO_DEVICE);
    Handle = Open(Manager);
    ok(Handle == 1, "The free number was not used after a new device: %lu\n", Handle);
    Test(Manager, Handle, S_OK);

    IMFDXGIDeviceManager_Release(Manager);
    ID3D11Device_Release(Device);
}
