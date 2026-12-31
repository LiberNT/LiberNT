/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Direct3D 9 device manager numbers its handles from the lowest free number and refuses closed ones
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

static IDirect3DDeviceManager9 *WaitedFor;

/* While the caller waits for the lock, another thread closes the handle that it waits with and gives the lock back */
BOOL WINAPI SleepConditionVariableCS(PCONDITION_VARIABLE Variable, PCRITICAL_SECTION Section, DWORD Timeout)
{
    (void)Variable;
    HOST_CHECK(Section->RecursionCount == 1 && Timeout == INFINITE);
    LeaveCriticalSection(Section);
    HOST_CHECK(IDirect3DDeviceManager9_CloseDeviceHandle(WaitedFor, ULongToHandle(2)) == S_OK);
    HOST_CHECK(IDirect3DDeviceManager9_UnlockDevice(WaitedFor, ULongToHandle(1), FALSE) == S_OK);
    EnterCriticalSection(Section);
    return TRUE;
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

static HRESULT Lock(IDirect3DDeviceManager9 *Manager, UINT Handle, BOOL Wait)
{
    IDirect3DDevice9 *Locked = NULL;
    HRESULT Result = IDirect3DDeviceManager9_LockDevice(Manager, ULongToHandle(Handle), &Locked, Wait);

    HOST_CHECK(Locked == (Result == S_OK ? &Device : NULL));
    if (Locked)
        IDirect3DDevice9_Release(Locked);
    return Result;
}

static void TestClosedHandles(void)
{
    IDirect3DDeviceManager9 *Manager;
    UINT References = DeviceReferences;
    HRESULT Result;
    void *Service;
    UINT Token;

    HOST_CHECK(DXVA2CreateDirect3DDeviceManager9(&Token, &Manager) == S_OK);
    HOST_CHECK(IDirect3DDeviceManager9_ResetDevice(Manager, &Device, Token) == S_OK);
    HOST_CHECK(Open(Manager) == 1 && Open(Manager) == 2 && Open(Manager) == 3);
    HOST_CHECK(Close(Manager, 2) == S_OK);

    Result = Lock(Manager, 2, FALSE);
    HOST_CHECK_MSG(Result == E_HANDLE, "a closed handle locks the device: 0x%x", (unsigned)Result);
    HOST_CHECK_MSG(!impl_from_IDirect3DDeviceManager9(Manager)->locking_handle, "a closed handle holds the lock");
    impl_from_IDirect3DDeviceManager9(Manager)->locking_handle = NULL;

    HOST_CHECK(Lock(Manager, 1, FALSE) == S_OK);
    HOST_CHECK(Lock(Manager, 3, FALSE) == DXVA2_E_VIDEO_DEVICE_LOCKED);
    Result = Lock(Manager, 2, FALSE);
    HOST_CHECK_MSG(Result == DXVA2_E_VIDEO_DEVICE_LOCKED, "a closed handle while the device is locked: 0x%x", (unsigned)Result);
    Result = Lock(Manager, 9, FALSE);
    HOST_CHECK_MSG(Result == DXVA2_E_VIDEO_DEVICE_LOCKED, "an unknown handle while the device is locked: 0x%x", (unsigned)Result);

    HOST_CHECK(Open(Manager) == 2);
    WaitedFor = Manager;
    Result = Lock(Manager, 2, TRUE);
    HOST_CHECK_MSG(Result == E_HANDLE, "a handle that was closed during the wait: 0x%x", (unsigned)Result);
    impl_from_IDirect3DDeviceManager9(Manager)->locking_handle = NULL;

    HOST_CHECK(IDirect3DDeviceManager9_ResetDevice(Manager, &Device, Token) == S_OK);
    HOST_CHECK(Test(Manager, 1) == DXVA2_E_NEW_VIDEO_DEVICE && Lock(Manager, 1, FALSE) == DXVA2_E_NEW_VIDEO_DEVICE);
    Result = Test(Manager, 2);
    HOST_CHECK_MSG(Result == E_HANDLE, "a closed handle after a new device: 0x%x", (unsigned)Result);
    Result = Lock(Manager, 2, FALSE);
    HOST_CHECK_MSG(Result == E_HANDLE, "a closed handle locks the new device: 0x%x", (unsigned)Result);
    Result = IDirect3DDeviceManager9_GetVideoService(Manager, ULongToHandle(2), &IID_IUnknown, &Service);
    HOST_CHECK_MSG(Result == E_HANDLE, "a closed handle asks for a service after a new device: 0x%x", (unsigned)Result);
    HOST_CHECK(Close(Manager, 2) == E_HANDLE);

    IDirect3DDeviceManager9_Release(Manager);
    HOST_CHECK(DeviceReferences == References);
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
    if (Locked)
        IDirect3DDevice9_Release(Locked);

    for (Index = 0; Index < 100; Index++)
    {
        HOST_CHECK(Close(Manager, 2) == S_OK);
        Handle = Open(Manager);
        HOST_CHECK_MSG(Handle == 2, "round %u: number %u", Index, Handle);
    }
    HOST_CHECK(impl_from_IDirect3DDeviceManager9(Manager)->count == 4);
    IDirect3DDeviceManager9_Release(Manager);
    HOST_CHECK(!DeviceReferences);
    TestClosedHandles();
    return HOST_CHECK_DONE();
}
