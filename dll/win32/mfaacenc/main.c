/*
 * PROJECT:     LiberNT Media Foundation AAC encoder
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Class factory and registration of the Microsoft AAC Audio Encoder MFT
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#include "mfaacenc_private.h"

#include <objbase.h>
#include <mfapi.h>
#include <wmcodecdsp.h>

#define NDEBUG
#include <debug.h>

#define AAC_CLSID_KEY L"CLSID\\{93AF0C51-2275-45D2-A35B-F2BA21CAED00}"

extern LONG AacObjectCount;

static HINSTANCE AacInstance;
static LONG AacLockCount = 0;

static HRESULT WINAPI
AacFactory_QueryInterface(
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
AacFactory_AddRef(
    IClassFactory *Iface)
{
    return 2;
}

static ULONG WINAPI
AacFactory_Release(
    IClassFactory *Iface)
{
    return 1;
}

static HRESULT WINAPI
AacFactory_CreateInstance(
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
    return AacEncoderCreate(Iid, Object);
}

static HRESULT WINAPI
AacFactory_LockServer(
    IClassFactory *Iface,
    BOOL Lock)
{
    LONG Count = Lock ? InterlockedIncrement(&AacLockCount) : InterlockedDecrement(&AacLockCount);

    ASSERT(Count >= 0);
    return S_OK;
}

static const IClassFactoryVtbl AacFactoryVtbl =
{
    AacFactory_QueryInterface,
    AacFactory_AddRef,
    AacFactory_Release,
    AacFactory_CreateInstance,
    AacFactory_LockServer,
};

static IClassFactory AacFactory = {&AacFactoryVtbl};

BOOL WINAPI
DllMain(
    HINSTANCE Instance,
    DWORD Reason,
    LPVOID Reserved)
{
    if (Reason == DLL_PROCESS_ATTACH)
    {
        AacInstance = Instance;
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
    if (!IsEqualCLSID(Clsid, &CLSID_AACMFTEncoder))
        return CLASS_E_CLASSNOTAVAILABLE;
    return IClassFactory_QueryInterface(&AacFactory, Iid, Object);
}

HRESULT WINAPI
DllCanUnloadNow(VOID)
{
    return (AacObjectCount == 0 && AacLockCount == 0) ? S_OK : S_FALSE;
}

static HRESULT
AacSetStringValue(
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
    MFT_REGISTER_TYPE_INFO InputType = {MFMediaType_Audio, MFAudioFormat_PCM};
    MFT_REGISTER_TYPE_INFO OutputType = {MFMediaType_Audio, MFAudioFormat_AAC};
    WCHAR Path[MAX_PATH];
    HKEY Key;
    DWORD Length;
    LONG Status;
    HRESULT hr;

    Length = GetModuleFileNameW(AacInstance, Path, ARRAYSIZE(Path));
    if (!Length || Length >= ARRAYSIZE(Path))
        return E_FAIL;

    Status = RegCreateKeyExW(HKEY_CLASSES_ROOT, AAC_CLSID_KEY L"\\InprocServer32", 0, NULL, 0, KEY_WRITE, NULL, &Key, NULL);
    if (Status != ERROR_SUCCESS)
        return HRESULT_FROM_WIN32(Status);
    hr = AacSetStringValue(Key, NULL, Path);
    if (SUCCEEDED(hr))
        hr = AacSetStringValue(Key, L"ThreadingModel", L"Both");
    RegCloseKey(Key);
    if (FAILED(hr))
        return hr;

    return MFTRegister(CLSID_AACMFTEncoder, MFT_CATEGORY_AUDIO_ENCODER, (LPWSTR)L"Microsoft AAC Audio Encoder MFT", 0,
                       1, &InputType, 1, &OutputType, NULL);
}

HRESULT WINAPI
DllUnregisterServer(VOID)
{
    LONG Status;
    HRESULT hr;

    hr = MFTUnregister(CLSID_AACMFTEncoder);
    Status = RegDeleteTreeW(HKEY_CLASSES_ROOT, AAC_CLSID_KEY);
    if (Status != ERROR_SUCCESS && Status != ERROR_FILE_NOT_FOUND)
        return HRESULT_FROM_WIN32(Status);
    return hr;
}
