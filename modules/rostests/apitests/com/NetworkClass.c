/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a class of network components answers. Nothing is applied, so the network stays as it is
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "com_apitest.h"
#include <devguid.h>

#define UNTOUCHED ((PVOID)(ULONG_PTR)0x1234)
#define NOWHERE L"lnt_nowhere"
#define TRANSPORT L"ms_tcpip"

static OBO_TOKEN User = { OBO_USER };

static INetCfg *CreateConfiguration(void)
{
    INetCfg *Configuration = NULL;

    ok_hr(CoCreateInstance(&CLSID_CNetCfg, NULL, CLSCTX_INPROC_SERVER, &IID_INetCfg, (PVOID *)&Configuration), S_OK);
    return Configuration;
}

static PVOID GetClass(INetCfg *Configuration, const GUID *Class, REFIID InterfaceId)
{
    PVOID Object = NULL;

    ok_hr(INetCfg_QueryNetCfgClass(Configuration, Class, InterfaceId, &Object), S_OK);
    return Object;
}

static void TestQuery(INetCfg *Configuration, BOOL Initialized)
{
    const HRESULT Success = Initialized ? S_OK : NETCFG_E_NOT_INITIALIZED;
    const struct { const GUID *Class; const IID *Interface; HRESULT Result; } Tests[] =
    {
        { &GUID_DEVCLASS_NET, &IID_INetCfgClass, Success },
        { &GUID_DEVCLASS_NETTRANS, &IID_INetCfgClass, Success },
        { &GUID_DEVCLASS_NETSERVICE, &IID_INetCfgClassSetup, Success },
        { &GUID_DEVCLASS_NETCLIENT, &IID_IUnknown, Success },
        { &GUID_DEVCLASS_NETTRANS, &IID_INetCfg, Initialized ? E_NOINTERFACE : NETCFG_E_NOT_INITIALIZED },
        { &GUID_DEVCLASS_DISKDRIVE, &IID_INetCfgClass, E_INVALIDARG },
        { NULL, &IID_INetCfgClass, E_POINTER },
    };
    IUnknown *Object;
    ULONG Index;
    HRESULT hr;

    for (Index = 0; Index < ARRAYSIZE(Tests); Index++)
    {
        Object = NULL;
        hr = INetCfg_QueryNetCfgClass(Configuration, Tests[Index].Class, Tests[Index].Interface, (PVOID *)&Object);
        ok(hr == Tests[Index].Result, "%d, %lu: 0x%lx instead of 0x%lx\n", Initialized, Index, hr, Tests[Index].Result);
        if (hr == S_OK && Object != NULL)
            IUnknown_Release(Object);
    }
    ok_hr(INetCfg_QueryNetCfgClass(Configuration, &GUID_DEVCLASS_NETTRANS, &IID_INetCfgClass, NULL), E_POINTER);
}

/* Both interfaces belong to one object, and each has its own functions */
static void TestIdentity(INetCfg *Configuration)
{
    INetCfgClassSetup *Setup = GetClass(Configuration, &GUID_DEVCLASS_NETTRANS, &IID_INetCfgClassSetup);
    IUnknown *First = NULL, *Second = NULL;
    INetCfgClass *Class = NULL;

    if (Setup == NULL)
        return;
    ok_hr(INetCfgClassSetup_QueryInterface(Setup, &IID_INetCfgClass, (PVOID *)&Class), S_OK);
    ok_hr(INetCfgClassSetup_QueryInterface(Setup, &IID_IUnknown, (PVOID *)&First), S_OK);
    ok((PVOID)Class != (PVOID)Setup, "one pointer for two interfaces\n");
    if (Class != NULL)
    {
        ok_hr(INetCfgClass_QueryInterface(Class, &IID_IUnknown, (PVOID *)&Second), S_OK);
        ok(First == Second, "%p and %p\n", First, Second);
        INetCfgClass_Release(Class);
    }
    if (First != NULL)
        IUnknown_Release(First);
    if (Second != NULL)
        IUnknown_Release(Second);
    INetCfgClassSetup_Release(Setup);
}

static void TestFind(INetCfg *Configuration)
{
    static const struct { const GUID *Class; PCWSTR Id; HRESULT Result; } Tests[] =
    {
        { &GUID_DEVCLASS_NETTRANS, TRANSPORT, S_OK },
        { &GUID_DEVCLASS_NETTRANS, L"MS_TCPIP", S_OK },
        { &GUID_DEVCLASS_NETTRANS, NOWHERE, S_FALSE },
        { &GUID_DEVCLASS_NETTRANS, L"", S_FALSE },
        { &GUID_DEVCLASS_NETSERVICE, TRANSPORT, S_FALSE },
        { &GUID_DEVCLASS_NET, TRANSPORT, S_FALSE },
    };
    INetCfgComponent *Component;
    INetCfgClass *Class;
    ULONG Index;
    HRESULT hr;

    for (Index = 0; Index < ARRAYSIZE(Tests); Index++)
    {
        Class = GetClass(Configuration, Tests[Index].Class, &IID_INetCfgClass);
        if (Class == NULL)
            continue;
        Component = NULL;
        hr = INetCfgClass_FindComponent(Class, Tests[Index].Id, &Component);
        ok(hr == Tests[Index].Result, "%lu: 0x%lx\n", Index, hr);
        ok((Component != NULL) == (hr == S_OK), "%lu: component %p\n", Index, Component);
        if (Component != NULL)
            INetCfgComponent_Release(Component);
        INetCfgClass_Release(Class);
    }
}

/* What is wrong with a request comes before the state of the configuration */
static void TestArguments(INetCfgClassSetup *Setup)
{
    OBO_TOKEN Unknown = { (OBO_TOKEN_TYPE)9 }, Nobody = { OBO_COMPONENT };
    OBO_TOKEN NoProduct = { OBO_SOFTWARE, NULL, L"Maker", NULL, L"Name" };
    OBO_TOKEN NoName = { OBO_SOFTWARE, NULL, L"Maker", L"Product", L"" };
    const struct { OBO_TOKEN *Token; HRESULT Result; } Tokens[] =
    {
        { NULL, E_POINTER }, { &Unknown, E_INVALIDARG }, { &Nobody, E_POINTER }, { &NoProduct, E_POINTER },
        { &NoName, E_INVALIDARG },
    };
    WCHAR Long[201];
    ULONG Index;
    HRESULT hr;

    for (Index = 0; Index < ARRAYSIZE(Long) - 1; Index++)
        Long[Index] = L'a';
    Long[Index] = UNICODE_NULL;
    ok_hr(INetCfgClassSetup_Install(Setup, NULL, &User, 0, 0, NULL, NULL, NULL), E_POINTER);
    ok_hr(INetCfgClassSetup_Install(Setup, L"", &User, 0, 0, NULL, NULL, NULL), E_INVALIDARG);
    ok_hr(INetCfgClassSetup_Install(Setup, Long, &User, 0, 0, NULL, NULL, NULL), E_INVALIDARG);
    ok_hr(INetCfgClassSetup_Install(Setup, NOWHERE, &User, 0, 0, L"C:\\lnt.txt", NULL, NULL), E_INVALIDARG);
    ok_hr(INetCfgClassSetup_Install(Setup, NOWHERE, &User, 0, 0, NULL, L"part", NULL), E_INVALIDARG);
    ok_hr(INetCfgClassSetup_DeInstall(Setup, NULL, &User, NULL), E_POINTER);
    for (Index = 0; Index < ARRAYSIZE(Tokens); Index++)
    {
        hr = INetCfgClassSetup_Install(Setup, NOWHERE, Tokens[Index].Token, 0, 0, NULL, NULL, NULL);
        ok(hr == Tokens[Index].Result, "token %lu: 0x%lx instead of 0x%lx\n", Index, hr, Tokens[Index].Result);
    }
}

static void TestInstall(INetCfg *Configuration, HRESULT Unknown)
{
    INetCfgClassSetup *Setup = GetClass(Configuration, &GUID_DEVCLASS_NETTRANS, &IID_INetCfgClassSetup);
    INetCfgComponent *Component = UNTOUCHED;

    if (Setup == NULL)
        return;
    TestArguments(Setup);
    ok_hr(INetCfgClassSetup_Install(Setup, NOWHERE, &User, 0, 0, NULL, NULL, &Component), Unknown);
    ok(Component == NULL, "component %p\n", Component);

    /* A component that is there only gets one more owner */
    if (Unknown != NETCFG_E_NO_WRITE_LOCK)
    {
        ok_hr(INetCfgClassSetup_Install(Setup, TRANSPORT, &User, 0, 0, NULL, NULL, NULL), S_OK);
        ok_hr(INetCfgClassSetup_Install(Setup, L"MS_TCPIP", &User, 0, 0, NULL, NULL, &Component), S_OK);
        ok(Component != NULL, "no component\n");
        if (Component != NULL)
            INetCfgComponent_Release(Component);
    }
    INetCfgClassSetup_Release(Setup);
}

static void TestConfiguration(BOOL TakeLock)
{
    INetCfg *Configuration = CreateConfiguration();
    INetCfgLock *Lock = NULL;
    LPWSTR Holder = NULL;

    if (Configuration == NULL)
        return;
    TestQuery(Configuration, FALSE);
    if (TakeLock)
    {
        ok_hr(INetCfg_QueryInterface(Configuration, &IID_INetCfgLock, (PVOID *)&Lock), S_OK);
        if (Lock != NULL)
            ok_hr(INetCfgLock_AcquireWriteLock(Lock, 5000, L"NetworkClass", &Holder), S_OK);
        CoTaskMemFree(Holder);
    }
    ok_hr(INetCfg_Initialize(Configuration, NULL), S_OK);
    TestQuery(Configuration, TRUE);
    TestIdentity(Configuration);
    TestFind(Configuration);
    TestInstall(Configuration, TakeLock ? SPAPI_E_NO_DRIVER_SELECTED : NETCFG_E_NO_WRITE_LOCK);
    ok_hr(INetCfg_Uninitialize(Configuration), S_OK);
    if (Lock != NULL)
    {
        INetCfgLock_ReleaseWriteLock(Lock);
        INetCfgLock_Release(Lock);
    }
    INetCfg_Release(Configuration);
}

START_TEST(NetworkClass)
{
    ok_hr(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED), S_OK);
    TestConfiguration(FALSE);
    TestConfiguration(TRUE);
    CoUninitialize();
}
