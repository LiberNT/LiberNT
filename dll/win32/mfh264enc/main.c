/*
 * PROJECT:     LiberNT Media Foundation H.264 encoder
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Class factory and registration of the H.264 encoder
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#include "mfh264enc.h"

#include <objbase.h>
#include <mfapi.h>
#include <mfidl.h>

#define NDEBUG
#include <debug.h>

#define H264_CLSID_KEY L"CLSID\\{6CA50344-051A-4DED-9779-A43305165E35}"

static HINSTANCE H264Instance;
static LONG H264LockCount = 0;

static HRESULT WINAPI
H264Factory_QueryInterface(
    IClassFactory *Iface,
    REFIID Iid,
    void **Object)
{
    if (!Object)
        return E_POINTER;
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IClassFactory))
    {
        *Object = Iface;
        IClassFactory_AddRef(Iface);
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI
H264Factory_AddRef(
    IClassFactory *Iface)
{
    return 2;
}

static ULONG WINAPI
H264Factory_Release(
    IClassFactory *Iface)
{
    return 1;
}

static HRESULT WINAPI
H264Factory_CreateInstance(
    IClassFactory *Iface,
    IUnknown *Outer,
    REFIID Iid,
    void **Object)
{
    if (!Object)
        return E_POINTER;
    *Object = NULL;
    if (Outer)
        return CLASS_E_NOAGGREGATION;
    return H264TransformCreate(Iid, Object);
}

static HRESULT WINAPI
H264Factory_LockServer(
    IClassFactory *Iface,
    BOOL Lock)
{
    LONG Count = Lock ? InterlockedIncrement(&H264LockCount) : InterlockedDecrement(&H264LockCount);

    ASSERT(Count >= 0);
    return S_OK;
}

static const IClassFactoryVtbl H264FactoryVtbl =
{
    H264Factory_QueryInterface,
    H264Factory_AddRef,
    H264Factory_Release,
    H264Factory_CreateInstance,
    H264Factory_LockServer,
};

static IClassFactory H264Factory = {&H264FactoryVtbl};

BOOL WINAPI
DllMain(
    HINSTANCE Instance,
    DWORD Reason,
    LPVOID Reserved)
{
    if (Reason == DLL_PROCESS_ATTACH)
    {
        H264Instance = Instance;
        DisableThreadLibraryCalls(Instance);
    }
    return TRUE;
}

HRESULT WINAPI
DllGetClassObject(
    REFCLSID Clsid,
    REFIID Iid,
    LPVOID *Object)
{
    if (!Object)
        return E_POINTER;
    *Object = NULL;
    if (!IsEqualCLSID(Clsid, &CLSID_MSH264EncoderMFT))
        return CLASS_E_CLASSNOTAVAILABLE;
    return IClassFactory_QueryInterface(&H264Factory, Iid, Object);
}

HRESULT WINAPI
DllCanUnloadNow(VOID)
{
    return (H264ObjectCount == 0 && H264LockCount == 0) ? S_OK : S_FALSE;
}

static HRESULT
H264SetStringValue(
    _In_ HKEY Key,
    _In_opt_ PCWSTR Name,
    _In_ PCWSTR Value)
{
    LONG Status = RegSetValueExW(Key, Name, 0, REG_SZ, (const BYTE *)Value, (DWORD)((wcslen(Value) + 1) * sizeof(WCHAR)));

    return HRESULT_FROM_WIN32(Status);
}

HRESULT WINAPI
DllRegisterServer(VOID)
{
    MFT_REGISTER_TYPE_INFO InputTypes[] =
    {
        {MFMediaType_Video, MFVideoFormat_IYUV},
        {MFMediaType_Video, MFVideoFormat_YV12},
        {MFMediaType_Video, MFVideoFormat_NV12},
        {MFMediaType_Video, MFVideoFormat_YUY2},
    };
    MFT_REGISTER_TYPE_INFO OutputType = {MFMediaType_Video, MFVideoFormat_H264};
    WCHAR Path[MAX_PATH];
    HKEY Key;
    DWORD Length;
    LONG Status;
    HRESULT hr;

    Length = GetModuleFileNameW(H264Instance, Path, ARRAYSIZE(Path));
    if (!Length || Length >= ARRAYSIZE(Path))
        return E_FAIL;

    Status = RegCreateKeyExW(HKEY_CLASSES_ROOT, H264_CLSID_KEY L"\\InprocServer32", 0, NULL, 0, KEY_WRITE, NULL, &Key, NULL);
    if (Status != ERROR_SUCCESS)
        return HRESULT_FROM_WIN32(Status);
    hr = H264SetStringValue(Key, NULL, Path);
    if (SUCCEEDED(hr))
        hr = H264SetStringValue(Key, L"ThreadingModel", L"Both");
    RegCloseKey(Key);
    if (FAILED(hr))
        return hr;

    return MFTRegister(CLSID_MSH264EncoderMFT, MFT_CATEGORY_VIDEO_ENCODER, (LPWSTR)L"H264 Encoder MFT", MFT_ENUM_FLAG_SYNCMFT,
                       ARRAYSIZE(InputTypes), InputTypes, 1, &OutputType, NULL);
}

HRESULT WINAPI
DllUnregisterServer(VOID)
{
    LONG Status;
    HRESULT hr;

    hr = MFTUnregister(CLSID_MSH264EncoderMFT);
    Status = RegDeleteTreeW(HKEY_CLASSES_ROOT, H264_CLSID_KEY);
    if (Status != ERROR_SUCCESS && Status != ERROR_FILE_NOT_FOUND)
        return HRESULT_FROM_WIN32(Status);
    return hr;
}
