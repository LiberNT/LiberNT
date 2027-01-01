/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The DXGI device manager numbers its handles from the lowest free number and refuses closed ones
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define wcsicmp _wcsicmp
#define I64_MIN INT64_MIN
#define I64_MAX INT64_MAX
#define UI64_MAX UINT64_MAX
unsigned int towlower(unsigned int Character);

#include "dll/win32/mfplat/main.c"
#include <hostcheck.h>

static UINT DeviceReferences;

static HRESULT WINAPI QueryDevice(IUnknown *Device, REFIID Interface, void **Object)
{
    (void)Interface;
    DeviceReferences++;
    *Object = Device;
    return S_OK;
}

static ULONG WINAPI AddDeviceReference(IUnknown *Device)
{
    (void)Device;
    return ++DeviceReferences;
}

static ULONG WINAPI ReleaseDevice(IUnknown *Device)
{
    (void)Device;
    return --DeviceReferences;
}

static IUnknownVtbl DeviceMethods = { QueryDevice, AddDeviceReference, ReleaseDevice };
static IUnknown Device = { &DeviceMethods };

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

static DWORD Thread = 8;

DWORD WINAPI GetCurrentThreadId(VOID)
{
    return Thread;
}

static IMFDXGIDeviceManager *WaitedFor;

/* While the caller waits for the lock, another thread closes the handle that it waits with and gives the lock back */
BOOL WINAPI SleepConditionVariableCS(PCONDITION_VARIABLE Variable, PCRITICAL_SECTION Section, DWORD Timeout)
{
    (void)Variable;
    HOST_CHECK(Section->RecursionCount == 1 && Timeout == INFINITE);
    LeaveCriticalSection(Section);
    HOST_CHECK(IMFDXGIDeviceManager_CloseDeviceHandle(WaitedFor, ULongToHandle(2)) == S_OK);
    HOST_CHECK(IMFDXGIDeviceManager_UnlockDevice(WaitedFor, ULongToHandle(1), FALSE) == S_OK);
    EnterCriticalSection(Section);
    return TRUE;
}

static UINT Open(IMFDXGIDeviceManager *Manager)
{
    HANDLE Handle = NULL;

    HOST_CHECK(IMFDXGIDeviceManager_OpenDeviceHandle(Manager, &Handle) == S_OK);
    return HandleToULong(Handle);
}

static HRESULT Close(IMFDXGIDeviceManager *Manager, UINT Handle)
{
    return IMFDXGIDeviceManager_CloseDeviceHandle(Manager, ULongToHandle(Handle));
}

static HRESULT Test(IMFDXGIDeviceManager *Manager, UINT Handle)
{
    return IMFDXGIDeviceManager_TestDevice(Manager, ULongToHandle(Handle));
}

static HRESULT Lock(IMFDXGIDeviceManager *Manager, UINT Handle, BOOL Wait)
{
    void *Locked = NULL;
    HRESULT Result = IMFDXGIDeviceManager_LockDevice(Manager, ULongToHandle(Handle), &IID_ID3D11Device, &Locked, Wait);

    HOST_CHECK(Locked == (Result == S_OK ? &Device : NULL));
    if (Locked)
        IUnknown_Release(&Device);
    return Result;
}

static HRESULT Unlock(IMFDXGIDeviceManager *Manager, UINT Handle)
{
    return IMFDXGIDeviceManager_UnlockDevice(Manager, ULongToHandle(Handle), FALSE);
}

static void TestClosedHandles(void)
{
    IMFDXGIDeviceManager *Manager;
    struct dxgi_device_manager *State;
    void *Service = NULL;
    HRESULT Result;
    UINT Token;

    HOST_CHECK(MFCreateDXGIDeviceManager(&Token, &Manager) == S_OK);
    State = impl_from_IMFDXGIDeviceManager(Manager);
    HOST_CHECK(IMFDXGIDeviceManager_ResetDevice(Manager, &Device, Token) == S_OK);
    HOST_CHECK(Open(Manager) == 1 && Open(Manager) == 2 && Open(Manager) == 3);
    HOST_CHECK(Close(Manager, 2) == S_OK);

    Result = Lock(Manager, 2, FALSE);
    HOST_CHECK_MSG(Result == E_HANDLE, "a closed handle locks the device: 0x%x", (unsigned)Result);
    HOST_CHECK_MSG(!State->locks && !State->locking_tid, "a closed handle holds the lock");
    if (Result == S_OK)
        HOST_CHECK(Unlock(Manager, 2) == S_OK);
    Result = Unlock(Manager, 2);
    HOST_CHECK_MSG(Result == E_FAIL, "a closed handle unlocks the device: 0x%x", (unsigned)Result);
    HOST_CHECK(Unlock(Manager, 3) == E_INVALIDARG);

    HOST_CHECK(Lock(Manager, 1, FALSE) == S_OK);
    Result = Lock(Manager, 2, FALSE);
    HOST_CHECK_MSG(Result == E_HANDLE, "a closed handle locks the device once more: 0x%x", (unsigned)Result);
    HOST_CHECK_MSG(State->locks == 1, "%u locks", (unsigned)State->locks);
    if (Result == S_OK)
        HOST_CHECK(Unlock(Manager, 2) == S_OK);

    Thread = 9;
    HOST_CHECK(Lock(Manager, 3, FALSE) == MF_E_DXGI_VIDEO_DEVICE_LOCKED);
    Result = Lock(Manager, 2, FALSE);
    HOST_CHECK_MSG(Result == E_HANDLE, "a closed handle while the device is locked: 0x%x", (unsigned)Result);
    HOST_CHECK(Open(Manager) == 2);
    WaitedFor = Manager;
    Result = Lock(Manager, 2, TRUE);
    HOST_CHECK_MSG(Result == E_HANDLE, "a handle that was closed during the wait: 0x%x", (unsigned)Result);
    if (Result == S_OK)
        HOST_CHECK(Unlock(Manager, 2) == S_OK);
    Thread = 8;

    HOST_CHECK(IMFDXGIDeviceManager_ResetDevice(Manager, &Device, Token) == S_OK);
    HOST_CHECK(Test(Manager, 1) == MF_E_DXGI_NEW_VIDEO_DEVICE && Lock(Manager, 1, FALSE) == MF_E_DXGI_NEW_VIDEO_DEVICE);
    Result = Test(Manager, 2);
    HOST_CHECK_MSG(Result == E_HANDLE, "a closed handle after a new device: 0x%x", (unsigned)Result);
    Result = Lock(Manager, 2, FALSE);
    HOST_CHECK_MSG(Result == E_HANDLE, "a closed handle locks the new device: 0x%x", (unsigned)Result);
    Result = IMFDXGIDeviceManager_GetVideoService(Manager, ULongToHandle(2), &IID_ID3D11Device, &Service);
    HOST_CHECK_MSG(Result == E_HANDLE, "a closed handle asks for a service after a new device: 0x%x", (unsigned)Result);
    HOST_CHECK(Close(Manager, 2) == E_HANDLE);

    HOST_CHECK(Open(Manager) == 2 && Lock(Manager, 2, FALSE) == S_OK);
    Result = Lock(Manager, 1, FALSE);
    HOST_CHECK_MSG(Result == MF_E_DXGI_NEW_VIDEO_DEVICE, "an old handle locks the new device once more: 0x%x", (unsigned)Result);
    HOST_CHECK_MSG(State->locks == 1, "%u locks with an old handle", (unsigned)State->locks);
    HOST_CHECK(Unlock(Manager, 2) == S_OK);

    IMFDXGIDeviceManager_Release(Manager);
    HOST_CHECK(DeviceReferences == 0);
}

int main(void)
{
    IMFDXGIDeviceManager *Manager;
    UINT Token, Index, Handle;
    void *Locked = NULL;

    HOST_CHECK(MFCreateDXGIDeviceManager(&Token, &Manager) == S_OK);
    HOST_CHECK(IMFDXGIDeviceManager_ResetDevice(Manager, &Device, Token) == S_OK);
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

    HOST_CHECK(IMFDXGIDeviceManager_ResetDevice(Manager, &Device, Token) == S_OK);
    HOST_CHECK(Test(Manager, 2) == MF_E_DXGI_NEW_VIDEO_DEVICE);
    Handle = Open(Manager);
    HOST_CHECK_MSG(Handle == 1, "a free number was not used after a new device: %u", Handle);
    HOST_CHECK_MSG(Test(Manager, Handle) == S_OK, "a handle opened after a new device is out of date");
    HOST_CHECK(IMFDXGIDeviceManager_LockDevice(Manager, ULongToHandle(Handle), &IID_ID3D11Device, &Locked, FALSE) == S_OK);
    HOST_CHECK(Locked == &Device);
    HOST_CHECK(IMFDXGIDeviceManager_UnlockDevice(Manager, ULongToHandle(Handle), FALSE) == S_OK);
    IUnknown_Release(&Device);

    for (Index = 0; Index < 100; Index++)
    {
        HOST_CHECK(Close(Manager, 2) == S_OK);
        Handle = Open(Manager);
        HOST_CHECK_MSG(Handle == 2, "round %u: number %u", Index, Handle);
    }
    HOST_CHECK(impl_from_IMFDXGIDeviceManager(Manager)->count == 4);
    IMFDXGIDeviceManager_Release(Manager);
    HOST_CHECK(DeviceReferences == 0);
    TestClosedHandles();
    return HOST_CHECK_DONE();
}
