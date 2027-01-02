/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the entries DXCore implements itself: direct flip pinning, Miracast start and ordinal 218
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define WIN32_NO_STATUS
#define COBJMACROS
#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <ntstatus.h>
#include <unknwn.h>
#include <d3dkmthk.h>

typedef NTSTATUS (APIENTRY *ARGS_PROC)(PVOID);
typedef HRESULT (WINAPI *CREATE_PROC)(REFIID, PVOID *);

static const GUID TestIID_IDXCoreAdapterFactory = {0x78ee5945, 0xc36e, 0x4b13, {0xa6, 0x69, 0x00, 0x5d, 0xd1, 0x1c, 0x0f, 0x06}};

static NTSTATUS CallPin(ARGS_PROC Proc, D3DKMT_HANDLE hDevice, UINT Count, D3DKMT_HANDLE *List)
{
    D3DKMT_PINDIRECTFLIPRESOURCES Args;

    ZeroMemory(&Args, sizeof(Args));
    Args.hDevice = hDevice;
    Args.ResourceCount = Count;
    Args.pResourceList = List;
    return Proc(&Args);
}

static BOOL OpenDevice(D3DKMT_HANDLE *hAdapter, D3DKMT_HANDLE *hDevice)
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME Open;
    DISPLAY_DEVICEW Display;
    DWORD Index;
    D3DKMT_CREATEDEVICE Create;
    D3DKMT_CLOSEADAPTER Close;

    ZeroMemory(&Open, sizeof(Open));
    Display.cb = sizeof(Display);
    for (Index = 0; EnumDisplayDevicesW(NULL, Index, &Display, 0); ++Index)
    {
        if (Display.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE)
        {
            lstrcpynW(Open.DeviceName, Display.DeviceName, ARRAYSIZE(Open.DeviceName));
            break;
        }
    }
    if (D3DKMTOpenAdapterFromGdiDisplayName(&Open) != STATUS_SUCCESS)
        return FALSE;
    ZeroMemory(&Create, sizeof(Create));
    Create.hAdapter = Open.hAdapter;
    if (D3DKMTCreateDevice(&Create) != STATUS_SUCCESS)
    {
        Close.hAdapter = Open.hAdapter;
        D3DKMTCloseAdapter(&Close);
        return FALSE;
    }
    *hAdapter = Open.hAdapter;
    *hDevice = Create.hDevice;
    return TRUE;
}

static void TestPin(ARGS_PROC Proc, UINT Ordinal)
{
    D3DKMT_HANDLE hAdapter, hDevice, Bogus = 0x40000042, Zero = 0;
    D3DKMT_PINDIRECTFLIPRESOURCES Args;
    D3DKMT_DESTROYDEVICE Destroy;
    D3DKMT_CLOSEADAPTER Close;

    ZeroMemory(&Args, sizeof(Args));
    ok_hex(Proc(&Args), STATUS_INVALID_PARAMETER);
    ok_hex(CallPin(Proc, Bogus, 0, NULL), STATUS_INVALID_PARAMETER);
    ok_hex(CallPin(Proc, Bogus, 1, &Bogus), STATUS_INVALID_PARAMETER);
    if (!OpenDevice(&hAdapter, &hDevice))
    {
        skip("ordinal %u: no device on DISPLAY1\n", Ordinal);
        return;
    }
    ok_hex(CallPin(Proc, hDevice, 0, NULL), STATUS_INVALID_PARAMETER);
    ok_hex(CallPin(Proc, hDevice, 1, NULL), STATUS_INVALID_PARAMETER);
    ok_hex(CallPin(Proc, hDevice, 1, &Bogus), STATUS_INVALID_PARAMETER);
    ok_hex(CallPin(Proc, hDevice, 1, &Zero), STATUS_INVALID_PARAMETER);
    Destroy.hDevice = hDevice;
    D3DKMTDestroyDevice(&Destroy);
    Close.hAdapter = hAdapter;
    D3DKMTCloseAdapter(&Close);
}

static void TestOrdinal218(CREATE_PROC Create)
{
    BYTE ZeroIid[sizeof(GUID)];
    IUnknown *Unknown;
    PVOID Object;

    ZeroMemory(ZeroIid, sizeof(ZeroIid));
    ok_hex(Create((REFIID)ZeroIid, NULL), E_POINTER);
    Object = (PVOID)1;
    ok_hex(Create((REFIID)ZeroIid, &Object), E_NOINTERFACE);
    ok_ptr(Object, NULL);
    Object = (PVOID)1;
    ok_hex(Create(&TestIID_IDXCoreAdapterFactory, &Object), E_NOINTERFACE);
    ok_ptr(Object, NULL);
    Object = NULL;
    ok_hex(Create(&IID_IUnknown, &Object), S_OK);
    ok(Object != NULL, "no object\n");
    if (Object)
    {
        Unknown = (IUnknown *)Object;
        Object = NULL;
        ok_hex(IUnknown_QueryInterface(Unknown, &IID_IUnknown, &Object), S_OK);
        ok_ptr(Object, Unknown);
        if (Object)
            IUnknown_Release((IUnknown *)Object);
        Object = (PVOID)1;
        ok_hex(IUnknown_QueryInterface(Unknown, &TestIID_IDXCoreAdapterFactory, &Object), E_NOINTERFACE);
        ok_ptr(Object, NULL);
        ok_long(IUnknown_Release(Unknown), 0);
    }
}

static void APIENTRY TrimCallbackA(D3DKMT_TRIMNOTIFICATION *Notification)
{
    UNREFERENCED_PARAMETER(Notification);
}

static void APIENTRY TrimCallbackB(D3DKMT_TRIMNOTIFICATION *Notification)
{
    UNREFERENCED_PARAMETER(Notification);
}

static void *RegisterTrim(ARGS_PROC Register, PFND3DKMT_TRIMNOTIFICATIONCALLBACK Callback)
{
    D3DKMT_REGISTERTRIMNOTIFICATION Args;

    ZeroMemory(&Args, sizeof(Args));
    Args.hDevice = 0xDEAD0002;
    Args.Callback = Callback;
    ok_hex(Register(&Args), STATUS_SUCCESS);
    ok(Args.Handle != NULL, "no handle for a registration\n");
    return Args.Handle;
}

static NTSTATUS UnregisterTrim(ARGS_PROC Unregister, void *Handle, PFND3DKMT_TRIMNOTIFICATIONCALLBACK Callback)
{
    D3DKMT_UNREGISTERTRIMNOTIFICATION Args;

    ZeroMemory(&Args, sizeof(Args));
    Args.Handle = Handle;
    Args.Callback = Callback;
    return Unregister(&Args);
}

/* gdi32 leaves both calls to DXCore, which keeps the registrations of the process itself */
static void TestTrimNotification(void)
{
    HMODULE Gdi32 = GetModuleHandleW(L"gdi32.dll");
    ARGS_PROC Register = (ARGS_PROC)GetProcAddress(Gdi32, "D3DKMTRegisterTrimNotification");
    ARGS_PROC Unregister = (ARGS_PROC)GetProcAddress(Gdi32, "D3DKMTUnregisterTrimNotification");
    void *First, *Second, *Other;

    ok(Register != NULL, "D3DKMTRegisterTrimNotification is not exported\n");
    ok(Unregister != NULL, "D3DKMTUnregisterTrimNotification is not exported\n");
    if (!Register || !Unregister)
        return;
    RegisterTrim(Register, NULL);
    ok_hex(UnregisterTrim(Unregister, NULL, NULL), STATUS_SUCCESS);
    First = RegisterTrim(Register, TrimCallbackA);
    Second = RegisterTrim(Register, TrimCallbackA);
    Other = RegisterTrim(Register, TrimCallbackB);
    ok(First != Second, "two registrations share the handle %p\n", First);
    ok(First != Other && Second != Other, "two callbacks share the handle %p\n", Other);
    ok_hex(UnregisterTrim(Unregister, First, NULL), STATUS_SUCCESS);
    ok_hex(UnregisterTrim(Unregister, NULL, TrimCallbackA), STATUS_SUCCESS);
    ok_hex(UnregisterTrim(Unregister, NULL, TrimCallbackA), STATUS_SUCCESS);
    ok_hex(UnregisterTrim(Unregister, Other, NULL), STATUS_SUCCESS);
    ok_hex(UnregisterTrim(Unregister, NULL, TrimCallbackB), STATUS_SUCCESS);
}

static void TestPrivateDriverFormat(void)
{
    ARGS_PROC SetFormat = (ARGS_PROC)GetProcAddress(GetModuleHandleW(L"gdi32.dll"), "D3DKMTSetDisplayPrivateDriverFormat");
    BYTE Args[256];

    ok(SetFormat != NULL, "D3DKMTSetDisplayPrivateDriverFormat is not exported\n");
    if (!SetFormat)
        return;
    ZeroMemory(Args, sizeof(Args));
    ok_hex(SetFormat(NULL), STATUS_PROCEDURE_NOT_FOUND);
    ok_hex(SetFormat(Args), STATUS_PROCEDURE_NOT_FOUND);
}

START_TEST(OwnEntries)
{
    HMODULE DXCore = GetModuleHandleW(L"dxcore.dll");
    static const WORD Ordinals[4] = { 135, 136, 95, 96 };
    ARGS_PROC Proc[4];
    CREATE_PROC Create;
    BYTE Zero[256];
    UINT i;

    ok(DXCore != NULL, "dxcore.dll is not loaded\n");
    if (!DXCore)
        return;
    for (i = 0; i < 4; i++)
    {
        Proc[i] = (ARGS_PROC)GetProcAddress(DXCore, MAKEINTRESOURCEA(Ordinals[i]));
        ok(Proc[i] != NULL, "ordinal %u is not exported\n", Ordinals[i]);
    }
    Create = (CREATE_PROC)GetProcAddress(DXCore, MAKEINTRESOURCEA(218));
    ok(Create != NULL, "ordinal 218 is not exported\n");

    if (Proc[0])
        TestPin(Proc[0], 135);
    if (Proc[1])
        TestPin(Proc[1], 136);
    for (i = 2; i < 4; i++)
    {
        NTSTATUS Status;

        if (!Proc[i])
            continue;
        ZeroMemory(Zero, sizeof(Zero));
        Status = Proc[i](Zero);
        ok(Status < 0, "ordinal %u: zeroed arguments returned %#lx\n", Ordinals[i], Status);
    }
    if (Create)
        TestOrdinal218(Create);
    TestTrimNotification();
    TestPrivateDriverFormat();
}
