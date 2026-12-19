/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests a call that outlives the multithreaded apartment's last owner
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <objbase.h>

#define GUARD_MS 10000

static const CLSID TestClass = { 0x7b1c3a52, 0x4d0e, 0x4f0b, { 0x9a, 0x61, 0x2f, 0x0d, 0x3c, 0x5e, 0x88, 0x14 } };

DEFINE_GUID(IID_TestApartmentShutdown, 0xa2f05a09, 0x27a2, 0x42b5, 0xbc, 0x0e, 0xac, 0x16, 0x3e, 0xf4, 0x9d, 0x9b);

typedef struct _SHUTDOWN_VTBL
{
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IUnknown *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(IUnknown *);
    ULONG (STDMETHODCALLTYPE *Release)(IUnknown *);
    void (STDMETHODCALLTYPE *OnUninitialize)(IUnknown *, UINT64);
} SHUTDOWN_VTBL;

typedef HRESULT (WINAPI *PFN_REGISTER_SHUTDOWN)(IUnknown *, UINT64 *, PVOID *);

static PFN_REGISTER_SHUTDOWN pRoRegisterForApartmentShutdown;
static IStream *Stream;
static HANDLE Marshaled, Entered, Signals[2];
static DWORD FirstSignal;
static LONG CallEnded, EndedAtShutdown, EndedAtReturn;
static HRESULT UnmarshalResult, CallResult;
static CLSID ReturnedClass;

static HRESULT STDMETHODCALLTYPE TestObject_QueryInterface(IPersist *This, REFIID Iid, void **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IPersist))
    {
        *Object = This;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE TestObject_AddRef(IPersist *This)
{
    return 2;
}

static ULONG STDMETHODCALLTYPE TestObject_Release(IPersist *This)
{
    return 1;
}

static HRESULT STDMETHODCALLTYPE TestObject_GetClassID(IPersist *This, CLSID *Class)
{
    SetEvent(Entered);
    FirstSignal = WaitForMultipleObjects(ARRAYSIZE(Signals), Signals, FALSE, GUARD_MS);
    *Class = TestClass;
    InterlockedExchange(&CallEnded, TRUE);
    return S_OK;
}

static IPersistVtbl TestObjectVtbl =
{
    TestObject_QueryInterface,
    TestObject_AddRef,
    TestObject_Release,
    TestObject_GetClassID
};

static IPersist TestObject = { &TestObjectVtbl };

static HRESULT STDMETHODCALLTYPE Shutdown_QueryInterface(IUnknown *This, REFIID Iid, void **Object)
{
    *Object = NULL;
    if (!IsEqualIID(Iid, &IID_IUnknown) && !IsEqualIID(Iid, &IID_IAgileObject) && !IsEqualIID(Iid, &IID_TestApartmentShutdown))
        return E_NOINTERFACE;
    *Object = This;
    return S_OK;
}

static ULONG STDMETHODCALLTYPE Shutdown_AddRef(IUnknown *This)
{
    return 2;
}

static ULONG STDMETHODCALLTYPE Shutdown_Release(IUnknown *This)
{
    return 1;
}

static void STDMETHODCALLTYPE Shutdown_OnUninitialize(IUnknown *This, UINT64 Identifier)
{
    EndedAtShutdown = CallEnded;
    SetEvent(Signals[1]);
}

static SHUTDOWN_VTBL ShutdownVtbl = { Shutdown_QueryInterface, Shutdown_AddRef, Shutdown_Release, Shutdown_OnUninitialize };
static SHUTDOWN_VTBL *Shutdown = &ShutdownVtbl;

static DWORD WINAPI OwnerThread(PVOID Parameter)
{
    UINT64 Identifier;
    PVOID ShutdownCookie;

    ok_hex(CoInitializeEx(NULL, COINIT_MULTITHREADED), S_OK);
    ok_hex(pRoRegisterForApartmentShutdown((IUnknown *)&Shutdown, &Identifier, &ShutdownCookie), S_OK);
    ok_hex(CoMarshalInterThreadInterfaceInStream(&IID_IPersist, (IUnknown *)&TestObject, &Stream), S_OK);
    SetEvent(Marshaled);
    ok_long(WaitForSingleObject(Entered, GUARD_MS), WAIT_OBJECT_0);
    CoUninitialize();
    EndedAtReturn = CallEnded;
    SetEvent(Signals[0]);
    return 0;
}

static DWORD WINAPI ClientThread(PVOID Parameter)
{
    IPersist *Proxy = NULL;

    ok_hex(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED), S_OK);
    UnmarshalResult = CoGetInterfaceAndReleaseStream(Stream, &IID_IPersist, (void **)&Proxy);
    if (UnmarshalResult == S_OK)
    {
        CallResult = IPersist_GetClassID(Proxy, &ReturnedClass);
        IPersist_Release(Proxy);
    }
    CoUninitialize();
    return 0;
}

static BOOL TestCallAtLastUninitialize(void)
{
    HANDLE Owner, Client;
    DWORD Wait;
    UINT i;

    UnmarshalResult = CallResult = E_UNEXPECTED;
    ZeroMemory(&ReturnedClass, sizeof(ReturnedClass));
    CallEnded = FALSE;
    EndedAtShutdown = EndedAtReturn = -1;
    for (i = 0; i < ARRAYSIZE(Signals); i++)
        Signals[i] = CreateEventW(NULL, TRUE, FALSE, NULL);
    Marshaled = CreateEventW(NULL, TRUE, FALSE, NULL);
    Entered = CreateEventW(NULL, TRUE, FALSE, NULL);

    Owner = CreateThread(NULL, 0, OwnerThread, NULL, 0, NULL);
    ok_long(WaitForSingleObject(Marshaled, GUARD_MS), WAIT_OBJECT_0);
    Client = CreateThread(NULL, 0, ClientThread, NULL, 0, NULL);

    Wait = WaitForSingleObject(Client, GUARD_MS);
    ok(Wait == WAIT_OBJECT_0, "The call never returned\n");
    if (Wait != WAIT_OBJECT_0)
        return FALSE;
    ok_long(WaitForSingleObject(Owner, GUARD_MS), WAIT_OBJECT_0);

    ok_long(FirstSignal, WAIT_OBJECT_0 + 1);
    ok_long(EndedAtShutdown, FALSE);
    ok_long(EndedAtReturn, TRUE);
    ok_hex(UnmarshalResult, S_OK);
    ok_hex(CallResult, S_OK);
    ok(IsEqualCLSID(&ReturnedClass, &TestClass), "Wrong class returned\n");

    CloseHandle(Client);
    CloseHandle(Owner);
    CloseHandle(Entered);
    CloseHandle(Marshaled);
    for (i = 0; i < ARRAYSIZE(Signals); i++)
        CloseHandle(Signals[i]);
    return TRUE;
}

START_TEST(MtaCallTeardown)
{
    HMODULE Combase = LoadLibraryW(L"combase.dll");

    pRoRegisterForApartmentShutdown = (PFN_REGISTER_SHUTDOWN)GetProcAddress(Combase, "RoRegisterForApartmentShutdown");
    if (!pRoRegisterForApartmentShutdown)
    {
        ok(FALSE, "RoRegisterForApartmentShutdown is missing\n");
        return;
    }

    if (TestCallAtLastUninitialize())
        TestCallAtLastUninitialize();
}
