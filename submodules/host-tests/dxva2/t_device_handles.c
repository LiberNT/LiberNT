/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Direct3D 9 device manager numbers its handles from the lowest free number
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/dxva2/main.c"
#include <hostcheck.h>

static UINT DeviceReferences;

static ULONG WINAPI AddDeviceReference(IDirect3DDevice9 *Device)
{
    (void)Device;
    return ++DeviceReferences;
}

static ULONG WINAPI ReleaseDevice(IDirect3DDevice9 *Device)
{
    (void)Device;
    return --DeviceReferences;
}

static IDirect3DDevice9Vtbl DeviceMethods = { .AddRef = AddDeviceReference, .Release = ReleaseDevice };
static IDirect3DDevice9 Device = { &DeviceMethods };

void dxva2_decoder_release_caps(struct dxva2_caps **Caps)
{
    (void)Caps;
}

VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION Section)
{
    memset(Section, 0, sizeof(*Section));
}

VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION Section)
{
    HOST_CHECK(Section->RecursionCount == 0);
}

VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section)
{
    Section->RecursionCount++;
}

VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section)
{
    HOST_CHECK(Section->RecursionCount-- > 0);
}

VOID WINAPI InitializeConditionVariable(PCONDITION_VARIABLE Variable)
{
    memset(Variable, 0, sizeof(*Variable));
}

VOID WINAPI WakeAllConditionVariable(PCONDITION_VARIABLE Variable)
{
    (void)Variable;
}

DWORD WINAPI GetTickCount(VOID)
{
    return 1234;
}

static UINT Open(IDirect3DDeviceManager9 *Manager)
{
    HANDLE Handle = NULL;

    HOST_CHECK(IDirect3DDeviceManager9_OpenDeviceHandle(Manager, &Handle) == S_OK);
    return HandleToULong(Handle);
}

static HRESULT Close(IDirect3DDeviceManager9 *Manager, UINT Handle)
{
    return IDirect3DDeviceManager9_CloseDeviceHandle(Manager, ULongToHandle(Handle));
}

static HRESULT Test(IDirect3DDeviceManager9 *Manager, UINT Handle)
{
    return IDirect3DDeviceManager9_TestDevice(Manager, ULongToHandle(Handle));
}

int main(void)
{
    IDirect3DDeviceManager9 *Manager;
    IDirect3DDevice9 *Locked = NULL;
    UINT Token, Index, Handle;

    HOST_CHECK(DXVA2CreateDirect3DDeviceManager9(&Token, &Manager) == S_OK);
    HOST_CHECK(IDirect3DDeviceManager9_ResetDevice(Manager, &Device, Token) == S_OK);
    HOST_CHECK(Open(Manager) == 1);
    HOST_CHECK(Open(Manager) == 2);
    HOST_CHECK(Open(Manager) == 3);

    HOST_CHECK(Close(Manager, 1) == S_OK);
    HOST_CHECK(Close(Manager, 1) == E_HANDLE);
    Handle = Open(Manager);
    HOST_CHECK_MSG(Handle == 1, "a free number was not used again: %u", Handle);
    Handle = Open(Manager);
    HOST_CHECK_MSG(Handle == 4, "the next number is %u", Handle);
    HOST_CHECK(Close(Manager, 1) == S_OK);
    HOST_CHECK_MSG(Test(Manager, 1) == E_HANDLE, "a closed handle is still open");

    HOST_CHECK(IDirect3DDeviceManager9_ResetDevice(Manager, &Device, Token) == S_OK);
    HOST_CHECK(Test(Manager, 2) == DXVA2_E_NEW_VIDEO_DEVICE);
    Handle = Open(Manager);
    HOST_CHECK_MSG(Handle == 1, "a free number was not used after a new device: %u", Handle);
    HOST_CHECK_MSG(Test(Manager, Handle) == S_OK, "a handle opened after a new device is out of date");
    HOST_CHECK(IDirect3DDeviceManager9_LockDevice(Manager, ULongToHandle(Handle), &Locked, FALSE) == S_OK);
    HOST_CHECK(Locked == &Device);
    HOST_CHECK(IDirect3DDeviceManager9_UnlockDevice(Manager, ULongToHandle(Handle), FALSE) == S_OK);

    for (Index = 0; Index < 100; Index++)
    {
        HOST_CHECK(Close(Manager, 2) == S_OK);
        Handle = Open(Manager);
        HOST_CHECK_MSG(Handle == 2, "round %u: number %u", Index, Handle);
    }
    HOST_CHECK(impl_from_IDirect3DDeviceManager9(Manager)->count == 4);
    IDirect3DDeviceManager9_Release(Manager);
    HOST_CHECK(DeviceReferences == 1);
    return HOST_CHECK_DONE();
}
