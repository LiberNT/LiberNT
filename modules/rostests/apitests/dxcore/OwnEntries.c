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
}
