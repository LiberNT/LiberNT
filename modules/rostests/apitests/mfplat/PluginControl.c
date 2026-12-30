/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check Media Foundation plug-in lists and handler selection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mftransform.h>
#include <mferror.h>

STDAPI RtwqStartup(void);
STDAPI RtwqShutdown(void);

static const CLSID First = {0x8db9098c,0x5987,0x43f2,{0xb7,0x7d,0xc0,0x8e,0x26,0xd4,0x42,0x20}};
static const CLSID Second = {0xcd2f2487,0x321f,0x498c,{0x98,0xb7,0x94,0x6e,0xe2,0xd2,0xf2,0xe9}};
static const WCHAR Extension[] = L".MfpTest";
static const WCHAR Scheme[] = L"mfptest:";
static const HRESULT NotFound = HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
static const HRESULT NoMore = HRESULT_FROM_WIN32(ERROR_NO_MORE_ITEMS);

static void CheckPreference(IMFPluginControl *Control, DWORD Type, DWORD Index, const WCHAR *Name, REFCLSID Expected)
{
    WCHAR *Selector = NULL;
    CLSID Id = GUID_NULL;
    HRESULT hr = IMFPluginControl_GetPreferredClsidByIndex(Control, Type, Index, &Selector, &Id);

    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        ok(Selector && !wcscmp(Selector, Name), "Type %lu index %lu got %ls\n", Type, Index, Selector);
        ok(IsEqualCLSID(&Id, Expected), "Type %lu index %lu got %lx\n", Type, Index, Id.Data1);
        if (Selector)
            Selector[0] = 0;
        CoTaskMemFree(Selector);
    }
}

static void CheckLists(IMFPluginControl *Control, DWORD Type)
{
    WCHAR Buffer[] = L".MfpTest";
    WCHAR *Selector = Buffer;
    CLSID Id = GUID_NULL;

    ok_hr(IMFPluginControl_GetPreferredClsid(Control, Type, Extension, &Id), NotFound);
    ok_hr(IMFPluginControl_IsDisabled(Control, Type, &First), NotFound);
    ok_hr(IMFPluginControl_GetPreferredClsidByIndex(Control, Type, ~0u, &Selector, &Id), NoMore);
    ok_ptr(Selector, Buffer);
    ok_hr(IMFPluginControl_GetDisabledByIndex(Control, Type, ~0u, &Id), NoMore);
    ok(IsEqualCLSID(&Id, &GUID_NULL), "Failed lookups changed the CLSID\n");

    ok_hr(IMFPluginControl_SetPreferredClsid(Control, Type, Extension, NULL), S_OK);
    ok_hr(IMFPluginControl_SetDisabled(Control, Type, &First, FALSE), S_OK);
    ok_hr(IMFPluginControl_SetDisabled(Control, Type, &First, TRUE), S_OK);
    ok_hr(IMFPluginControl_SetDisabled(Control, Type, &First, TRUE), S_OK);
    ok_hr(IMFPluginControl_SetDisabled(Control, Type, &Second, TRUE), S_OK);
    ok_hr(IMFPluginControl_IsDisabled(Control, Type, &First), S_OK);
    ok_hr(IMFPluginControl_GetDisabledByIndex(Control, Type, 0, &Id), S_OK);
    ok(IsEqualCLSID(&Id, &Second), "Newest disabled CLSID missing\n");
    ok_hr(IMFPluginControl_GetDisabledByIndex(Control, Type, 1, &Id), S_OK);
    ok(IsEqualCLSID(&Id, &First), "Earlier disabled CLSID missing\n");

    ok_hr(IMFPluginControl_SetDisabled(Control, Type, &First, TRUE), S_OK);
    ok_hr(IMFPluginControl_GetDisabledByIndex(Control, Type, 0, &Id), S_OK);
    ok(IsEqualCLSID(&Id, &First), "Disabled CLSID did not move to front\n");
    ok_hr(IMFPluginControl_SetPreferredClsid(Control, Type, Buffer, &First), S_OK);
    Buffer[0] = 0;
    ok_hr(IMFPluginControl_GetPreferredClsid(Control, Type, L".mfptest", &Id), S_OK);
    ok(IsEqualCLSID(&Id, &First), "Case-insensitive lookup failed\n");
    if (Type == MF_Plugin_Type_MFT)
    {
        ok_hr(IMFPluginControl_IsDisabled(Control, MF_Plugin_Type_MFT_MatchOutputType, &First), S_OK);
        ok_hr(IMFPluginControl_GetPreferredClsid(Control, MF_Plugin_Type_MFT_MatchOutputType, Extension, &Id), NotFound);
    }
    ok_hr(IMFPluginControl_GetPreferredClsid(Control, Type, Extension, NULL), S_OK);
    ok_hr(IMFPluginControl_SetPreferredClsid(Control, Type, Scheme, &Second), S_OK);
    CheckPreference(Control, Type, 0, Scheme, &Second);
    CheckPreference(Control, Type, 1, Extension, &First);
    ok_hr(IMFPluginControl_SetPreferredClsid(Control, Type, L".MFPTEST", &Second), S_OK);
    CheckPreference(Control, Type, 0, L".MFPTEST", &Second);
    CheckPreference(Control, Type, 1, Scheme, &Second);
    ok_hr(IMFPluginControl_SetPreferredClsid(Control, Type, Extension, NULL), S_OK);
    ok_hr(IMFPluginControl_GetPreferredClsid(Control, Type, Extension, &Id), NotFound);
    CheckPreference(Control, Type, 0, Scheme, &Second);
    ok_hr(IMFPluginControl_SetPreferredClsid(Control, Type, Scheme, NULL), S_OK);
    ok_hr(IMFPluginControl_SetDisabled(Control, Type, &First, FALSE), S_OK);
    ok_hr(IMFPluginControl_IsDisabled(Control, Type, &First), NotFound);
    ok_hr(IMFPluginControl_IsDisabled(Control, Type, &Second), S_OK);
    ok_hr(IMFPluginControl_SetDisabled(Control, Type, &Second, FALSE), S_OK);
}

static void CheckScope(IMFPluginControl *Control)
{
    WCHAR Path[MAX_PATH], Command[] = L"mfplat_apitest.exe PluginControl child";
    STARTUPINFOW Startup = {sizeof(Startup)};
    PROCESS_INFORMATION Process;
    IMFPluginControl *Other;
    CLSID Id = GUID_NULL;
    DWORD ExitCode = ~0u;
    BOOL Started;
    HRESULT hr;

    ok_hr(IMFPluginControl_SetPreferredClsid(Control, MF_Plugin_Type_MediaSource, Extension, &First), S_OK);
    ok_hr(IMFPluginControl_SetDisabled(Control, MF_Plugin_Type_MFT, &Second, TRUE), S_OK);
    hr = MFGetPluginControl(&Other);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        ok_hr(IMFPluginControl_GetPreferredClsid(Other, MF_Plugin_Type_MediaSource, Extension, &Id), S_OK);
        ok(IsEqualCLSID(&Id, &First), "Another control got %lx\n", Id.Data1);
        ok_hr(IMFPluginControl_IsDisabled(Other, MF_Plugin_Type_MFT, &Second), S_OK);
        ok_hr(IMFPluginControl_IsDisabled(Other, MF_Plugin_Type_MediaSource, &Second), NotFound);
        ok_hr(IMFPluginControl_GetPreferredClsid(Other, MF_Plugin_Type_MFT, Extension, &Id), NotFound);
        IMFPluginControl_Release(Other);
    }
    Started = GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path)) &&
              CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process);
    ok(Started, "Child failed to start, error %lu\n", GetLastError());
    if (Started)
    {
        WaitForSingleObject(Process.hProcess, INFINITE);
        GetExitCodeProcess(Process.hProcess, &ExitCode);
        ok_long(ExitCode, 0);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    ok_hr(IMFPluginControl_SetPreferredClsid(Control, MF_Plugin_Type_MediaSource, Extension, NULL), S_OK);
    ok_hr(IMFPluginControl_SetDisabled(Control, MF_Plugin_Type_MFT, &Second, FALSE), S_OK);
}

static IClassFactory Factories[2];
static LONG Attempts;
static DWORD Order[2];

static HRESULT WINAPI FactoryQuery(IClassFactory *This, REFIID Iid, void **Out)
{
    *Out = NULL;
    if (!IsEqualIID(Iid, &IID_IUnknown) && !IsEqualIID(Iid, &IID_IClassFactory))
        return E_NOINTERFACE;
    *Out = This;
    IClassFactory_AddRef(This);
    return S_OK;
}

static ULONG WINAPI FactoryAddRef(IClassFactory *This)
{
    return 2;
}

static ULONG WINAPI FactoryRelease(IClassFactory *This)
{
    return 1;
}

static HRESULT WINAPI FactoryCreate(IClassFactory *This, IUnknown *Outer, REFIID Iid, void **Out)
{
    LONG Index = InterlockedIncrement(&Attempts) - 1;

    if (Index < ARRAYSIZE(Order))
        Order[Index] = This == &Factories[0] ? First.Data1 : Second.Data1;
    *Out = NULL;
    return E_FAIL;
}

static HRESULT WINAPI FactoryLock(IClassFactory *This, BOOL Lock)
{
    return S_OK;
}

static const IClassFactoryVtbl FactoryVtbl =
{
    FactoryQuery, FactoryAddRef, FactoryRelease, FactoryCreate, FactoryLock
};

static IClassFactory Factories[2] = { { &FactoryVtbl }, { &FactoryVtbl } };

static void CheckResolution(BOOL Bytes, DWORD A, DWORD B)
{
    IMFSourceResolver *Resolver;
    IMFByteStream *Stream;
    IStream *Backing;
    IUnknown *Object = NULL;
    MF_OBJECT_TYPE Type;
    HRESULT hr = MFCreateSourceResolver(&Resolver);

    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;
    InterlockedExchange(&Attempts, 0);
    Order[0] = Order[1] = 0;
    if (Bytes)
    {
        hr = CreateStreamOnHGlobal(NULL, TRUE, &Backing);
        ok_hr(hr, S_OK);
        if (SUCCEEDED(hr))
        {
            hr = MFCreateMFByteStreamOnStream(Backing, &Stream);
            ok_hr(hr, S_OK);
            if (SUCCEEDED(hr))
            {
                hr = IMFSourceResolver_CreateObjectFromByteStream(Resolver, Stream, L"test.MfpTest",
                        MF_RESOLUTION_MEDIASOURCE, NULL, &Type, &Object);
                ok_hr(hr, A ? MF_E_INVALIDREQUEST : MF_E_UNSUPPORTED_BYTESTREAM_TYPE);
                IMFByteStream_Release(Stream);
            }
            IStream_Release(Backing);
        }
    }
    else
    {
        hr = IMFSourceResolver_CreateObjectFromURL(Resolver, L"mfptest://input", MF_RESOLUTION_BYTESTREAM,
                NULL, &Type, &Object);
        ok_hr(hr, MF_E_UNSUPPORTED_SCHEME);
    }
    ok_long(Attempts, !!A + !!B);
    ok_long(Order[0], A);
    ok_long(Order[1], B);
    if (Object)
        IUnknown_Release(Object);
    IMFSourceResolver_Release(Resolver);
}

static void CheckHandlers(IMFPluginControl *Control, BOOL Bytes)
{
    const WCHAR *Path = Bytes ? L"Software\\Microsoft\\Windows Media Foundation\\ByteStreamHandlers\\.MfpTest" :
                                L"Software\\Microsoft\\Windows Media Foundation\\SchemeHandlers\\mfptest:";
    const WCHAR *Name = Bytes ? Extension : Scheme;
    DWORD Type = MF_Plugin_Type_MediaSource;
    DWORD Disposition;
    WCHAR Id[40];
    HKEY Key;
    LONG Error;

    Error = RegCreateKeyExW(HKEY_CURRENT_USER, Path, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, &Disposition);
    ok_long(Error, ERROR_SUCCESS);
    if (Error)
        return;
    if (Disposition != REG_CREATED_NEW_KEY)
    {
        RegCloseKey(Key);
        skip("Handler key already exists\n");
        return;
    }
    StringFromGUID2(&First, Id, ARRAYSIZE(Id));
    ok_long(RegSetValueExW(Key, Id, 0, REG_SZ, (const BYTE *)L"First", sizeof(L"First")), ERROR_SUCCESS);
    StringFromGUID2(&Second, Id, ARRAYSIZE(Id));
    ok_long(RegSetValueExW(Key, Id, 0, REG_SZ, (const BYTE *)L"Second", sizeof(L"Second")), ERROR_SUCCESS);
    RegCloseKey(Key);

    CheckResolution(Bytes, First.Data1, Second.Data1);
    ok_hr(IMFPluginControl_SetPreferredClsid(Control, Type, Name, &Second), S_OK);
    CheckResolution(Bytes, Second.Data1, First.Data1);
    ok_hr(IMFPluginControl_SetDisabled(Control, Type, &Second, TRUE), S_OK);
    CheckResolution(Bytes, First.Data1, 0);
    ok_hr(IMFPluginControl_SetDisabled(Control, Type, &First, TRUE), S_OK);
    CheckResolution(Bytes, 0, 0);
    ok_hr(IMFPluginControl_SetDisabled(Control, Type, &Second, FALSE), S_OK);
    ok_hr(IMFPluginControl_SetDisabled(Control, Type, &First, FALSE), S_OK);
    ok_hr(IMFPluginControl_SetPreferredClsid(Control, Type, Name, NULL), S_OK);
    ok_long(RegDeleteKeyW(HKEY_CURRENT_USER, Path), ERROR_SUCCESS);
}

static void CheckResolver(IMFPluginControl *Control)
{
    DWORD Cookies[2];
    HRESULT hr;

    hr = CoRegisterClassObject(&First, (IUnknown *)&Factories[0], CLSCTX_INPROC_SERVER, REGCLS_MULTIPLEUSE, &Cookies[0]);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = CoRegisterClassObject(&Second, (IUnknown *)&Factories[1], CLSCTX_INPROC_SERVER, REGCLS_MULTIPLEUSE, &Cookies[1]);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        CheckHandlers(Control, FALSE);
        CheckHandlers(Control, TRUE);
        ok_hr(CoRevokeClassObject(Cookies[1]), S_OK);
    }
    ok_hr(CoRevokeClassObject(Cookies[0]), S_OK);
}

static DWORD EnumTransforms(REFGUID Category, MFT_REGISTER_TYPE_INFO *Format, DWORD Type, DWORD Flags,
                            REFCLSID A, REFCLSID B)
{
    IMFActivate **Objects = NULL;
    UINT32 Count = 0, Index;
    DWORD Found = 0;
    CLSID Id;
    BOOL Output = Type == MF_Plugin_Type_MFT_MatchOutputType;
    HRESULT hr = MFTEnumEx(*Category, Flags, Output ? NULL : Format, Output ? Format : NULL, &Objects, &Count);

    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return 0;
    for (Index = 0; Index < Count; ++Index)
    {
        hr = IMFActivate_GetGUID(Objects[Index], &MFT_TRANSFORM_CLSID_Attribute, &Id);
        ok_hr(hr, S_OK);
        if (SUCCEEDED(hr))
        {
            if (IsEqualCLSID(&Id, A))
                Found = Found * 10 + 1;
            else if (IsEqualCLSID(&Id, B))
                Found = Found * 10 + 2;
        }
        IMFActivate_Release(Objects[Index]);
    }
    CoTaskMemFree((void *)Objects);
    return Found;
}

static void CheckMachineTransforms(IMFPluginControl *Control, REFGUID Category, DWORD Type, BOOL Filter)
{
    DWORD Raw = MFT_ENUM_FLAG_SYNCMFT, Sorted = Raw | MFT_ENUM_FLAG_SORTANDFILTER;
    MFT_REGISTER_TYPE_INFO Format;
    WCHAR Selector[40];
    CLSID A, B;
    DWORD Order;
    HRESULT hr;

    Format.guidMajorType = MFMediaType_Video;
    if (FAILED(CoCreateGuid(&Format.guidSubtype)) || FAILED(CoCreateGuid(&A)) || FAILED(CoCreateGuid(&B)))
    {
        ok(0, "Failed to generate transform identifiers\n");
        return;
    }
    StringFromGUID2(&Format.guidSubtype, Selector, ARRAYSIZE(Selector));
    hr = MFTRegister(A, *Category, L"PluginControl A", Raw, 1, &Format, 1, &Format, NULL);
    if (hr == E_ACCESSDENIED)
    {
        skip("Machine transform registration requires administrator rights\n");
        return;
    }
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = MFTRegister(B, *Category, L"PluginControl B", Raw, 1, &Format, 1, &Format, NULL);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        Order = EnumTransforms(Category, &Format, Type, Raw, &A, &B);
        ok(Order == 12 || Order == 21, "Unexpected machine transform order %lu\n", Order);
        ok_hr(IMFPluginControl_SetPreferredClsid(Control, Type, Selector, Order == 12 ? &B : &A), S_OK);
        ok_long(EnumTransforms(Category, &Format, Type, Sorted, &A, &B), Filter ? (Order == 12 ? 21 : 12) : Order);
        ok_hr(IMFPluginControl_SetDisabled(Control, Type, &B, TRUE), S_OK);
        ok_long(EnumTransforms(Category, &Format, Type, Sorted, &A, &B), Filter ? 1 : Order);
        ok_hr(IMFPluginControl_SetDisabled(Control, Type, &A, TRUE), S_OK);
        ok_long(EnumTransforms(Category, &Format, Type, Sorted, &A, &B), Filter ? 0 : Order);
        ok_long(EnumTransforms(Category, &Format, Type, Raw, &A, &B), Order);
        ok_hr(IMFPluginControl_SetDisabled(Control, Type, &B, FALSE), S_OK);
        ok_hr(IMFPluginControl_SetDisabled(Control, Type, &A, FALSE), S_OK);
        ok_hr(IMFPluginControl_SetPreferredClsid(Control, Type, Selector, NULL), S_OK);
        ok_hr(MFTUnregister(B), S_OK);
    }
    ok_hr(MFTUnregister(A), S_OK);
}

static void CheckTransforms(IMFPluginControl *Control)
{
    const GUID *Category = &MFT_CATEGORY_VIDEO_DECODER;
    DWORD Raw = MFT_ENUM_FLAG_SYNCMFT, Sorted = Raw | MFT_ENUM_FLAG_SORTANDFILTER;
    MFT_REGISTER_TYPE_INFO Input;
    WCHAR Selector[40];
    CLSID A, B;
    DWORD Order;
    HRESULT hr;

    CheckMachineTransforms(Control, Category, MF_Plugin_Type_MFT, TRUE);
    CheckMachineTransforms(Control, &MFT_CATEGORY_VIDEO_ENCODER, MF_Plugin_Type_MFT_MatchOutputType, TRUE);
    CheckMachineTransforms(Control, &MFT_CATEGORY_OTHER, MF_Plugin_Type_MFT, FALSE);

    Input.guidMajorType = MFMediaType_Video;
    if (FAILED(CoCreateGuid(&Input.guidSubtype)) || FAILED(CoCreateGuid(&A)) || FAILED(CoCreateGuid(&B)))
    {
        ok(0, "Failed to generate local transform identifiers\n");
        return;
    }
    StringFromGUID2(&Input.guidSubtype, Selector, ARRAYSIZE(Selector));
    Sorted |= MFT_ENUM_FLAG_LOCALMFT;
    hr = MFTRegisterLocalByCLSID(&A, Category, L"Local A", Raw, 1, &Input, 0, NULL);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = MFTRegisterLocalByCLSID(&B, Category, L"Local B", Raw, 1, &Input, 0, NULL);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        Order = EnumTransforms(Category, &Input, MF_Plugin_Type_MFT, Sorted, &A, &B);
        ok(Order == 12 || Order == 21, "Missing local transform, order %lu\n", Order);
        ok_hr(IMFPluginControl_SetPreferredClsid(Control, MF_Plugin_Type_MFT, Selector, Order == 12 ? &B : &A), S_OK);
        ok_hr(IMFPluginControl_SetDisabled(Control, MF_Plugin_Type_MFT, &A, TRUE), S_OK);
        ok_long(EnumTransforms(Category, &Input, MF_Plugin_Type_MFT, Sorted, &A, &B), Order);
        ok_hr(IMFPluginControl_SetDisabled(Control, MF_Plugin_Type_MFT, &A, FALSE), S_OK);
        ok_hr(IMFPluginControl_SetPreferredClsid(Control, MF_Plugin_Type_MFT, Selector, NULL), S_OK);
        _SEH2_TRY
        {
            ok_hr(MFTUnregisterLocal(&Factories[0]), NotFound);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            ok(0, "Unregistering an unrelated factory raised %lx\n", _SEH2_GetExceptionCode());
        }
        _SEH2_END;
        ok_hr(MFTUnregisterLocalByCLSID(B), S_OK);
    }
    ok_hr(MFTUnregisterLocalByCLSID(A), S_OK);
}

START_TEST(PluginControl)
{
    char **Arguments;
    IMFPluginControl *Control;
    CLSID Id = GUID_NULL;
    WCHAR *Selector = NULL;
    DWORD Type;
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);

    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = RtwqStartup();
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        hr = MFGetPluginControl(&Control);
        ok_hr(hr, S_OK);
        if (SUCCEEDED(hr))
        {
            if (winetest_get_mainargs(&Arguments) > 2 && !strcmp(Arguments[2], "child"))
            {
                ok_hr(IMFPluginControl_GetPreferredClsid(Control, MF_Plugin_Type_MediaSource, Extension, &Id), NotFound);
                ok_hr(IMFPluginControl_IsDisabled(Control, MF_Plugin_Type_MFT, &Second), NotFound);
            }
            else
            {
                CheckLists(Control, MF_Plugin_Type_MFT);
                CheckLists(Control, MF_Plugin_Type_MediaSource);
                CheckLists(Control, MF_Plugin_Type_MFT_MatchOutputType);
                Type = MF_Plugin_Type_Other;
                ok_hr(IMFPluginControl_GetPreferredClsid(Control, Type, Extension, &Id), E_INVALIDARG);
                ok_hr(IMFPluginControl_GetPreferredClsidByIndex(Control, Type, 0, &Selector, &Id), E_INVALIDARG);
                ok_hr(IMFPluginControl_SetPreferredClsid(Control, Type, Extension, &First), E_INVALIDARG);
                ok_hr(IMFPluginControl_IsDisabled(Control, Type, &First), E_INVALIDARG);
                ok_hr(IMFPluginControl_GetDisabledByIndex(Control, Type, 0, &Id), E_INVALIDARG);
                ok_hr(IMFPluginControl_SetDisabled(Control, Type, &First, TRUE), E_INVALIDARG);
                CheckScope(Control);
                CheckTransforms(Control);
                CheckResolver(Control);
            }
            IMFPluginControl_Release(Control);
        }
        ok_hr(RtwqShutdown(), S_OK);
    }
    CoUninitialize();
}
