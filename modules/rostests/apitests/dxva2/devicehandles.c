/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the handles of the Direct3D 9 device manager: their numbers, and which of them lock the device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <wine/test.h>
#include <windows.h>
#include <d3d9.h>
#include <dxva2api.h>

static IDirect3DDevice9 *CreateTestDevice(IDirect3D9 *D3D, HWND Window)
{
    static const D3DDEVTYPE Types[] = { D3DDEVTYPE_HAL, D3DDEVTYPE_NULLREF };
    D3DPRESENT_PARAMETERS Params;
    IDirect3DDevice9 *Device = NULL;
    UINT Index;

    for (Index = 0; Index < ARRAY_SIZE(Types) && !Device; Index++)
    {
        ZeroMemory(&Params, sizeof(Params));
        Params.Windowed = TRUE;
        Params.hDeviceWindow = Window;
        Params.SwapEffect = D3DSWAPEFFECT_DISCARD;
        if (FAILED(IDirect3D9_CreateDevice(D3D, D3DADAPTER_DEFAULT, Types[Index], Window,
                                           D3DCREATE_SOFTWARE_VERTEXPROCESSING, &Params, &Device)))
            Device = NULL;
    }
    return Device;
}

static ULONG Open(IDirect3DDeviceManager9 *Manager)
{
    HANDLE Handle = NULL;
    HRESULT hr = IDirect3DDeviceManager9_OpenDeviceHandle(Manager, &Handle);

    ok(hr == S_OK, "OpenDeviceHandle returned %#lx\n", hr);
    return HandleToULong(Handle);
}

static void Close(IDirect3DDeviceManager9 *Manager, ULONG Handle, HRESULT Expected)
{
    HRESULT hr = IDirect3DDeviceManager9_CloseDeviceHandle(Manager, ULongToHandle(Handle));

    ok(hr == Expected, "CloseDeviceHandle of %lu returned %#lx\n", Handle, hr);
}

static void Test(IDirect3DDeviceManager9 *Manager, ULONG Handle, HRESULT Expected)
{
    HRESULT hr = IDirect3DDeviceManager9_TestDevice(Manager, ULongToHandle(Handle));

    ok(hr == Expected, "TestDevice of %lu returned %#lx\n", Handle, hr);
}

static void Lock(IDirect3DDeviceManager9 *Manager, ULONG Handle, HRESULT Expected)
{
    IDirect3DDevice9 *Device = NULL;
    HRESULT hr = IDirect3DDeviceManager9_LockDevice(Manager, ULongToHandle(Handle), &Device, FALSE);

    ok(hr == Expected, "LockDevice of %lu returned %#lx\n", Handle, hr);
    ok(!Device == FAILED(hr), "LockDevice of %lu gave the device %p\n", Handle, Device);
    if (Device)
        IDirect3DDevice9_Release(Device);
}

static void Unlock(IDirect3DDeviceManager9 *Manager, ULONG Handle)
{
    HRESULT hr = IDirect3DDeviceManager9_UnlockDevice(Manager, ULongToHandle(Handle), FALSE);

    ok(hr == S_OK, "UnlockDevice of %lu returned %#lx\n", Handle, hr);
}

static void TestHandles(IDirect3DDevice9 *Device)
{
    IDirect3DDeviceManager9 *Manager;
    ULONG Handle, Index;
    UINT Token;
    HRESULT hr;

    hr = DXVA2CreateDirect3DDeviceManager9(&Token, &Manager);
    ok(hr == S_OK, "DXVA2CreateDirect3DDeviceManager9 returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IDirect3DDeviceManager9_ResetDevice(Manager, Device, Token);
    ok(hr == S_OK, "ResetDevice returned %#lx\n", hr);

    for (Index = 1; Index <= 3; Index++)
    {
        Handle = Open(Manager);
        ok(Handle == Index, "handle %lu is %lu\n", Index, Handle);
    }
    Close(Manager, 1, S_OK);
    Close(Manager, 1, E_HANDLE);
    Handle = Open(Manager);
    ok(Handle == 1, "the free number was not used again: %lu\n", Handle);
    Handle = Open(Manager);
    ok(Handle == 4, "the next handle is %lu\n", Handle);
    Close(Manager, 1, S_OK);
    Test(Manager, 1, E_HANDLE);
    Lock(Manager, 1, E_HANDLE);

    /* While the device is locked, nobody looks at the handle */
    Lock(Manager, 2, S_OK);
    Lock(Manager, 3, DXVA2_E_VIDEO_DEVICE_LOCKED);
    Lock(Manager, 1, DXVA2_E_VIDEO_DEVICE_LOCKED);
    Lock(Manager, 9, DXVA2_E_VIDEO_DEVICE_LOCKED);
    Unlock(Manager, 2);

    hr = IDirect3DDeviceManager9_ResetDevice(Manager, Device, Token);
    ok(hr == S_OK, "ResetDevice returned %#lx\n", hr);
    Test(Manager, 2, DXVA2_E_NEW_VIDEO_DEVICE);
    Lock(Manager, 2, DXVA2_E_NEW_VIDEO_DEVICE);
    Lock(Manager, 1, E_HANDLE);
    Handle = Open(Manager);
    ok(Handle == 1, "the free number was not used after a new device: %lu\n", Handle);
    Test(Manager, Handle, S_OK);
    Lock(Manager, Handle, S_OK);
    Unlock(Manager, Handle);
    IDirect3DDeviceManager9_Release(Manager);
}

START_TEST(devicehandles)
{
    IDirect3DDevice9 *Device;
    IDirect3D9 *D3D;
    HWND Window;

    D3D = Direct3DCreate9(D3D_SDK_VERSION);
    if (!D3D)
    {
        skip("no Direct3D 9\n");
        return;
    }
    Window = CreateWindowExW(0, L"static", L"dxva2", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, NULL, NULL, NULL, NULL);
    Device = CreateTestDevice(D3D, Window);
    if (Device)
    {
        TestHandles(Device);
        IDirect3DDevice9_Release(Device);
    }
    else
    {
        skip("no Direct3D 9 device\n");
    }
    DestroyWindow(Window);
    IDirect3D9_Release(D3D);
}
