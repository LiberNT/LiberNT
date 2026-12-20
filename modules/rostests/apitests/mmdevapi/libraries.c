/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Which of mmdevapi.dll and audioses.dll has which class
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <hstring.h>

typedef HRESULT (WINAPI *GET_CLASS_OBJECT)(REFCLSID, REFIID, void **);
typedef HRESULT (WINAPI *GET_ACTIVATION_FACTORY)(HSTRING, IUnknown **);
typedef HRESULT (WINAPI *CREATE_STRING)(const WCHAR *, UINT32, HSTRING *);
typedef HRESULT (WINAPI *DELETE_STRING)(HSTRING);

/* "Microsoft.Audio.AudioClient Binder" */
static const CLSID BinderClass = { 0x41fccc3a, 0x1fa1, 0x4949, { 0x95, 0x3a, 0x6e, 0xe6, 0x1c, 0x46, 0xa4, 0xd1 } };
static const CLSID UnknownClass = { 0x6d7c8a10, 0x52f3, 0x4e6b, { 0x9b, 0x04, 0x1d, 0x2e, 0x3f, 0x40, 0x51, 0x62 } };

#define ok_hr_is(call, expected) \
    do { HRESULT Hr_ = (call); ok(Hr_ == (expected), #call ": 0x%08lx, expected 0x%08lx\n", Hr_, (HRESULT)(expected)); } while (0)

static void TestExports(const WCHAR *Library, HMODULE Module, const char *const *Names, UINT Count)
{
    UINT i;

    for (i = 0; i < Count; i++)
        ok(GetProcAddress(Module, Names[i]) != NULL, "%ls has no %s\n", Library, Names[i]);
}

static void TestClasses(HMODULE Devices, HMODULE Sessions)
{
    GET_CLASS_OBJECT GetDevicesClass = (GET_CLASS_OBJECT)GetProcAddress(Devices, "DllGetClassObject");
    GET_CLASS_OBJECT GetSessionsClass = (GET_CLASS_OBJECT)GetProcAddress(Sessions, "DllGetClassObject");
    IMMDeviceActivator *Activator;
    IClassFactory *Factory;
    void *Object;

    if (!GetDevicesClass || !GetSessionsClass)
    {
        skip("A library has no classes\n");
        return;
    }
    Object = (void *)1;
    ok_hr_is(GetDevicesClass(&UnknownClass, &IID_IClassFactory, &Object), CLASS_E_CLASSNOTAVAILABLE);
    ok(Object == NULL, "The object is %p\n", Object);
    Object = (void *)1;
    ok_hr_is(GetSessionsClass(&UnknownClass, &IID_IClassFactory, &Object), CLASS_E_CLASSNOTAVAILABLE);
    ok(Object == NULL, "The object is %p\n", Object);
    ok_hr_is(GetDevicesClass(&BinderClass, &IID_IClassFactory, &Object), CLASS_E_CLASSNOTAVAILABLE);
    ok_hr_is(GetSessionsClass(&CLSID_MMDeviceEnumerator, &IID_IClassFactory, &Object), CLASS_E_CLASSNOTAVAILABLE);

    Factory = NULL;
    ok_hr_is(GetSessionsClass(&BinderClass, &IID_IClassFactory, (void **)&Factory), S_OK);
    if (!Factory)
        return;
    Activator = NULL;
    ok_hr_is(IClassFactory_CreateInstance(Factory, NULL, &IID_IMMDeviceActivator, (void **)&Activator), S_OK);
    if (Activator)
        IMMDeviceActivator_Release(Activator);
    Object = (void *)1;
    ok_hr_is(IClassFactory_CreateInstance(Factory, NULL, &IID_IAudioClient, &Object), E_NOINTERFACE);
    ok(Object == NULL, "The object is %p\n", Object);
    IClassFactory_Release(Factory);
}

static void TestActivationFactory(HMODULE Sessions)
{
    static const WCHAR Name[] = L"Windows.Media.Internal.NoSuchClass";
    GET_ACTIVATION_FACTORY GetFactory = (GET_ACTIVATION_FACTORY)GetProcAddress(Sessions, "DllGetActivationFactory");
    HMODULE Combase = LoadLibraryW(L"combase.dll");
    CREATE_STRING CreateString = Combase ? (CREATE_STRING)GetProcAddress(Combase, "WindowsCreateString") : NULL;
    DELETE_STRING DeleteString = Combase ? (DELETE_STRING)GetProcAddress(Combase, "WindowsDeleteString") : NULL;
    IUnknown *Factory = (IUnknown *)1;
    HSTRING String;

    if (!GetFactory || !CreateString || !DeleteString || FAILED(CreateString(Name, ARRAYSIZE(Name) - 1, &String)))
    {
        skip("No string for the class name\n");
        return;
    }
    ok_hr_is(GetFactory(String, &Factory), CLASS_E_CLASSNOTAVAILABLE);
    ok(Factory == NULL, "The factory is %p\n", Factory);
    DeleteString(String);
}

START_TEST(libraries)
{
    static const char *const DeviceNames[] =
        { "ActivateAudioInterfaceAsync", "DllCanUnloadNow", "DllGetClassObject", "DllRegisterServer", "DllUnregisterServer" };
    static const char *const SessionNames[] =
        { "DllCanUnloadNow", "DllGetActivationFactory", "DllGetClassObject", "DllRegisterServer", "DllUnregisterServer" };
    HMODULE Devices, Sessions;
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);

    Devices = LoadLibraryW(L"mmdevapi.dll");
    Sessions = LoadLibraryW(L"audioses.dll");
    ok(Devices != NULL, "mmdevapi.dll: %lu\n", GetLastError());
    ok(Sessions != NULL, "audioses.dll: %lu\n", GetLastError());
    if (Devices && Sessions)
    {
        TestExports(L"mmdevapi.dll", Devices, DeviceNames, ARRAYSIZE(DeviceNames));
        TestExports(L"audioses.dll", Sessions, SessionNames, ARRAYSIZE(SessionNames));
        TestClasses(Devices, Sessions);
        TestActivationFactory(Sessions);
    }
    if (SUCCEEDED(hr))
        CoUninitialize();
}
