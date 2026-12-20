/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test apartment shutdown and activation factory registrations
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "winrt_apitest.h"

typedef struct _TEST_SHUTDOWN
{
    IApartmentShutdown IApartmentShutdown_iface;
    LONG Ref;
    LONG Calls;
    LONG AgileQueries;
    UINT64 Identifier;
    BOOL Agile;
} TEST_SHUTDOWN;

static TEST_SHUTDOWN *
impl_from_IApartmentShutdown(IApartmentShutdown *iface)
{
    return CONTAINING_RECORD(iface, TEST_SHUTDOWN, IApartmentShutdown_iface);
}

static HRESULT WINAPI
Shutdown_QueryInterface(IApartmentShutdown *iface, REFIID riid, void **ppv)
{
    TEST_SHUTDOWN *This = impl_from_IApartmentShutdown(iface);

    if (IsEqualIID(riid, &IID_IAgileObject))
        This->AgileQueries++;
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IApartmentShutdown) ||
        (IsEqualIID(riid, &IID_IAgileObject) && This->Agile))
    {
        *ppv = iface;
        IApartmentShutdown_AddRef(iface);
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI
Shutdown_AddRef(IApartmentShutdown *iface)
{
    return InterlockedIncrement(&impl_from_IApartmentShutdown(iface)->Ref);
}

static ULONG WINAPI
Shutdown_Release(IApartmentShutdown *iface)
{
    return InterlockedDecrement(&impl_from_IApartmentShutdown(iface)->Ref);
}

static void WINAPI
Shutdown_OnUninitialize(IApartmentShutdown *iface, UINT64 Identifier)
{
    TEST_SHUTDOWN *This = impl_from_IApartmentShutdown(iface);

    This->Calls++;
    This->Identifier = Identifier;
}

static IApartmentShutdownVtbl ShutdownVtbl =
{
    Shutdown_QueryInterface,
    Shutdown_AddRef,
    Shutdown_Release,
    Shutdown_OnUninitialize,
};

static void
InitShutdown(TEST_SHUTDOWN *Shutdown, BOOL Agile)
{
    ZeroMemory(Shutdown, sizeof(*Shutdown));
    Shutdown->IApartmentShutdown_iface.lpVtbl = &ShutdownVtbl;
    Shutdown->Ref = 1;
    Shutdown->Agile = Agile;
}

static LONG FactoryCalls;

static HRESULT WINAPI
TestGetFactory(HSTRING Class, IActivationFactory **Factory)
{
    FactoryCalls++;
    *Factory = NULL;
    return E_NOTIMPL;
}

static DWORD WINAPI
OtherApartmentThread(PVOID Param)
{
    UINT64 *Identifier = Param;

    ok(RoInitialize(RO_INIT_SINGLETHREADED) == S_OK, "RoInitialize failed in the second thread\n");
    ok(RoGetApartmentIdentifier(Identifier) == S_OK, "RoGetApartmentIdentifier failed in the second thread\n");
    RoUninitialize();
    return 0;
}

static void
TestUninitialized(void)
{
    TEST_SHUTDOWN Shutdown;
    APARTMENT_SHUTDOWN_REGISTRATION_COOKIE Cookie = (APARTMENT_SHUTDOWN_REGISTRATION_COOKIE)0x2222;
    UINT64 Identifier = 0x1111;
    HRESULT hr;

    InitShutdown(&Shutdown, TRUE);
    hr = RoRegisterForApartmentShutdown(&Shutdown.IApartmentShutdown_iface, &Identifier, &Cookie);
    ok(hr == CO_E_NOTINITIALIZED, "RoRegisterForApartmentShutdown returned 0x%lx\n", hr);
    ok(Identifier == 0, "identifier %I64x\n", Identifier);
    ok(Cookie == NULL, "cookie %p\n", Cookie);
    ok(Shutdown.Ref == 1, "ref %ld\n", Shutdown.Ref);

    hr = RoUnregisterForApartmentShutdown(NULL);
    ok(hr == CO_E_NOTINITIALIZED, "RoUnregisterForApartmentShutdown(NULL) returned 0x%lx\n", hr);
    hr = RoUnregisterForApartmentShutdown((APARTMENT_SHUTDOWN_REGISTRATION_COOKIE)&Shutdown);
    ok(hr == CO_E_NOTINITIALIZED, "RoUnregisterForApartmentShutdown(unknown) returned 0x%lx\n", hr);

    Identifier = 0x1111;
    hr = RoGetApartmentIdentifier(&Identifier);
    ok(hr == CO_E_NOTINITIALIZED, "RoGetApartmentIdentifier returned 0x%lx\n", hr);
    ok(Identifier == 0, "identifier %I64x\n", Identifier);
}

static void
TestSingleThreaded(void)
{
    TEST_SHUTDOWN Shutdown, NotAgile;
    APARTMENT_SHUTDOWN_REGISTRATION_COOKIE Cookie, Cookie2;
    UINT64 Identifier, Identifier2, Other = 0;
    HANDLE Thread;
    HRESULT hr;

    InitShutdown(&Shutdown, TRUE);
    InitShutdown(&NotAgile, FALSE);
    ok(RoInitialize(RO_INIT_SINGLETHREADED) == S_OK, "RoInitialize failed\n");

    Identifier = 0;
    ok(RoGetApartmentIdentifier(&Identifier) == S_OK, "RoGetApartmentIdentifier failed\n");
    ok(Identifier != 0, "identifier is 0\n");
    Identifier2 = 0;
    RoGetApartmentIdentifier(&Identifier2);
    ok(Identifier2 == Identifier, "identifier changed from %I64x to %I64x\n", Identifier, Identifier2);
    Thread = CreateThread(NULL, 0, OtherApartmentThread, &Other, 0, NULL);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    ok(Other != 0 && Other != Identifier, "other apartment identifier %I64x, this one %I64x\n", Other, Identifier);

    Identifier2 = 0x3333;
    Cookie = (APARTMENT_SHUTDOWN_REGISTRATION_COOKIE)0x2222;
    hr = RoRegisterForApartmentShutdown(&NotAgile.IApartmentShutdown_iface, &Identifier2, &Cookie);
    ok(hr == RO_E_MUST_BE_AGILE, "non-agile callback: 0x%lx\n", hr);
    ok(Identifier2 == Identifier, "non-agile callback: identifier %I64x\n", Identifier2);
    ok(Cookie == NULL, "non-agile callback: cookie %p\n", Cookie);
    ok(NotAgile.AgileQueries >= 1, "IAgileObject was not queried\n");
    ok(NotAgile.Ref == 1, "non-agile callback: ref %ld\n", NotAgile.Ref);

    Identifier2 = 0x3333;
    Cookie = NULL;
    hr = RoRegisterForApartmentShutdown(&Shutdown.IApartmentShutdown_iface, &Identifier2, &Cookie);
    ok(hr == S_OK, "RoRegisterForApartmentShutdown returned 0x%lx\n", hr);
    ok(Identifier2 == Identifier, "identifier %I64x, apartment %I64x\n", Identifier2, Identifier);
    ok(Cookie != NULL, "cookie is NULL\n");
    ok(Shutdown.Ref == 2, "ref %ld after the registration\n", Shutdown.Ref);

    Cookie2 = NULL;
    hr = RoRegisterForApartmentShutdown(&Shutdown.IApartmentShutdown_iface, &Identifier2, &Cookie2);
    ok(hr == S_OK, "second registration returned 0x%lx\n", hr);
    ok(Cookie2 != NULL && Cookie2 != Cookie, "second cookie %p, first %p\n", Cookie2, Cookie);
    ok(Shutdown.Ref == 3, "ref %ld after the second registration\n", Shutdown.Ref);

    ok(RoUnregisterForApartmentShutdown(Cookie2) == S_OK, "unregistering the second cookie failed\n");
    ok(Shutdown.Ref == 2, "ref %ld after unregistering\n", Shutdown.Ref);
    hr = RoUnregisterForApartmentShutdown(Cookie2);
    ok(hr == E_INVALIDARG, "unregistering twice returned 0x%lx\n", hr);
    ok(Shutdown.Ref == 2, "ref %ld after unregistering twice\n", Shutdown.Ref);
    hr = RoUnregisterForApartmentShutdown(NULL);
    ok(hr == E_INVALIDARG, "RoUnregisterForApartmentShutdown(NULL) returned 0x%lx\n", hr);
    hr = RoUnregisterForApartmentShutdown((APARTMENT_SHUTDOWN_REGISTRATION_COOKIE)&NotAgile);
    ok(hr == E_INVALIDARG, "RoUnregisterForApartmentShutdown(unknown) returned 0x%lx\n", hr);
    ok(Shutdown.Calls == 0, "callback called %ld times before the apartment ended\n", Shutdown.Calls);

    RoUninitialize();
    ok(Shutdown.Calls == 1, "callback called %ld times when the apartment ended\n", Shutdown.Calls);
    ok(Shutdown.Identifier == Identifier, "callback got %I64x, apartment was %I64x\n", Shutdown.Identifier, Identifier);
    ok(Shutdown.Ref == 1, "ref %ld after the apartment ended\n", Shutdown.Ref);
    hr = RoUnregisterForApartmentShutdown(Cookie);
    ok(hr == CO_E_NOTINITIALIZED, "unregistering after RoUninitialize returned 0x%lx\n", hr);

    InitShutdown(&Shutdown, TRUE);
    RoInitialize(RO_INIT_SINGLETHREADED);
    ok(RoRegisterForApartmentShutdown(&Shutdown.IApartmentShutdown_iface, &Identifier2, &Cookie) == S_OK, "registration failed\n");
    ok(RoUnregisterForApartmentShutdown(Cookie) == S_OK, "unregistration failed\n");
    RoUninitialize();
    ok(Shutdown.Calls == 0, "an unregistered callback was called %ld times\n", Shutdown.Calls);
    ok(Shutdown.Ref == 1, "ref %ld\n", Shutdown.Ref);
}

static void
TestMultiThreadedAndNested(void)
{
    APARTMENT_SHUTDOWN_REGISTRATION_COOKIE Cookie;
    TEST_SHUTDOWN Shutdown;
    UINT64 Identifier = 0, Identifier2 = 0;

    InitShutdown(&Shutdown, TRUE);
    ok(RoInitialize(RO_INIT_MULTITHREADED) == S_OK, "RoInitialize(MTA) failed\n");
    RoGetApartmentIdentifier(&Identifier);
    ok(RoRegisterForApartmentShutdown(&Shutdown.IApartmentShutdown_iface, &Identifier2, &Cookie) == S_OK, "MTA registration failed\n");
    ok(Identifier2 == Identifier && Identifier != 0, "MTA identifier %I64x, registration %I64x\n", Identifier, Identifier2);
    RoUninitialize();
    ok(Shutdown.Calls == 1, "MTA callback called %ld times\n", Shutdown.Calls);
    ok(Shutdown.Identifier == Identifier, "MTA callback got %I64x\n", Shutdown.Identifier);
    ok(Shutdown.Ref == 1, "MTA ref %ld\n", Shutdown.Ref);

    InitShutdown(&Shutdown, TRUE);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(RoRegisterForApartmentShutdown(&Shutdown.IApartmentShutdown_iface, &Identifier2, &Cookie) == S_OK, "nested registration failed\n");
    CoUninitialize();
    ok(Shutdown.Calls == 0, "callback called %ld times on the inner CoUninitialize\n", Shutdown.Calls);
    CoUninitialize();
    ok(Shutdown.Calls == 1, "callback called %ld times on the outer CoUninitialize\n", Shutdown.Calls);
    ok(Shutdown.Ref == 1, "nested ref %ld\n", Shutdown.Ref);
}

static void
TestActivationFactories(void)
{
    PFNGETACTIVATIONFACTORY Callbacks[2] = { TestGetFactory, TestGetFactory };
    HSTRING Classes[2], Empty[1] = { NULL };
    RO_REGISTRATION_COOKIE Cookie;
    IActivationFactory *Factory;
    HRESULT hr;

    Classes[0] = CreateHString(L"LiberNT.Test.UnregisteredClass");
    Classes[1] = CreateHString(L"LiberNT.Test.UnregisteredClass2");
    FactoryCalls = 0;

    Cookie = (RO_REGISTRATION_COOKIE)0x2222;
    hr = RoRegisterActivationFactories(Classes, Callbacks, 1, &Cookie);
    ok(hr == CO_E_NOTINITIALIZED, "uninitialized: 0x%lx\n", hr);
    ok(Cookie == NULL, "uninitialized: cookie %p\n", Cookie);
    RoRevokeActivationFactories(NULL);
    RoRevokeActivationFactories((RO_REGISTRATION_COOKIE)&Cookie);

    ok(RoInitialize(RO_INIT_MULTITHREADED) == S_OK, "RoInitialize(MTA) failed\n");
    Cookie = (RO_REGISTRATION_COOKIE)0x2222;
    hr = RoRegisterActivationFactories(Classes, Callbacks, 0, &Cookie);
    ok(hr == E_INVALIDARG, "count 0: 0x%lx\n", hr);
    ok(Cookie == NULL, "count 0: cookie %p\n", Cookie);
    Cookie = (RO_REGISTRATION_COOKIE)0x2222;
    hr = RoRegisterActivationFactories(Empty, Callbacks, 1, &Cookie);
    ok(hr == E_INVALIDARG, "NULL class name: 0x%lx\n", hr);
    ok(Cookie == NULL, "NULL class name: cookie %p\n", Cookie);
    Cookie = (RO_REGISTRATION_COOKIE)0x2222;
    hr = RoRegisterActivationFactories(Classes, Callbacks, 2, &Cookie);
    ok(hr == REGDB_E_CLASSNOTREG, "class missing from the catalog: 0x%lx\n", hr);
    ok(Cookie == NULL, "class missing from the catalog: cookie %p\n", Cookie);
    Cookie = (RO_REGISTRATION_COOKIE)0x2222;
    hr = RoRegisterActivationFactories(Classes, NULL, 1, &Cookie);
    ok(hr == REGDB_E_CLASSNOTREG, "NULL callbacks, class missing from the catalog: 0x%lx\n", hr);
    ok(Cookie == NULL, "NULL callbacks: cookie %p\n", Cookie);

    Factory = (IActivationFactory *)0xdeadbeef;
    hr = RoGetActivationFactory(Classes[0], &IID_IActivationFactory, (void **)&Factory);
    ok(hr == REGDB_E_CLASSNOTREG, "RoGetActivationFactory returned 0x%lx\n", hr);
    ok(FactoryCalls == 0, "a factory callback was called %ld times\n", FactoryCalls);

    RoRevokeActivationFactories(NULL);
    RoRevokeActivationFactories((RO_REGISTRATION_COOKIE)&Cookie);
    RoUninitialize();

    WindowsDeleteString(Classes[0]);
    WindowsDeleteString(Classes[1]);
}

static DWORD WINAPI
RegistrationThread(PVOID Param)
{
    TestUninitialized();
    TestSingleThreaded();
    TestMultiThreadedAndNested();
    TestActivationFactories();
    return 0;
}

START_TEST(RoRegistration)
{
    HANDLE Thread = CreateThread(NULL, 0, RegistrationThread, NULL, 0, NULL);

    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Thread)
    {
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }
}
