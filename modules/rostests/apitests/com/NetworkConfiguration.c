/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The network configuration, its lock and its components. Nothing is applied, so the network stays as it is
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "com_apitest.h"
#include <devguid.h>
#include <winreg.h>

#define UNTOUCHED ((PVOID)(ULONG_PTR)0x1234)
#define NOWHERE L"lnt_nowhere"
#define TRANSPORT L"ms_tcpip"
#define ROUNDS 200
#define MAX_COMPONENTS 128

static INetCfg *CreateConfiguration(INetCfgLock **Lock)
{
    INetCfg *Configuration = NULL;

    *Lock = NULL;
    ok_hr(CoCreateInstance(&CLSID_CNetCfg, NULL, CLSCTX_INPROC_SERVER, &IID_INetCfg, (PVOID *)&Configuration), S_OK);
    if (Configuration != NULL)
        ok_hr(INetCfg_QueryInterface(Configuration, &IID_INetCfgLock, (PVOID *)Lock), S_OK);
    return Configuration;
}

static void CheckHolder(INetCfgLock *Lock, PCWSTR Expected)
{
    LPWSTR Holder = UNTOUCHED;

    ok_hr(INetCfgLock_IsWriteLocked(Lock, &Holder), Expected != NULL ? S_OK : S_FALSE);
    if (Expected == NULL)
        ok_ptr(Holder, NULL);
    else if (Holder != NULL && Holder != UNTOUCHED)
        ok_wstr(Holder, Expected);
    if (Holder != UNTOUCHED)
        CoTaskMemFree(Holder);
    ok_hr(INetCfgLock_IsWriteLocked(Lock, NULL), Expected != NULL ? S_OK : S_FALSE);
}

/* The lock belongs to one configuration, and nobody has to wait for another one */
static void TestLock(void)
{
    INetCfg *Configuration, *Other;
    INetCfgLock *Lock, *OtherLock, *Again;
    LPWSTR Holder = UNTOUCHED;
    DWORD Before = 0, After = 0;
    ULONG Round;

    Configuration = CreateConfiguration(&Lock);
    Other = CreateConfiguration(&OtherLock);
    if (Lock != NULL && OtherLock != NULL)
    {
        CheckHolder(Lock, NULL);
        ok_hr(INetCfgLock_ReleaseWriteLock(Lock), S_OK);
        ok_hr(INetCfgLock_AcquireWriteLock(Lock, 0, NULL, NULL), E_POINTER);
        ok_hr(INetCfgLock_AcquireWriteLock(Lock, 0, L"first", &Holder), S_OK);
        ok_ptr(Holder, UNTOUCHED);
        CheckHolder(Lock, L"first");
        ok_hr(INetCfgLock_AcquireWriteLock(Lock, 0, L"again", NULL), S_OK);
        CheckHolder(Lock, L"again");
        CheckHolder(OtherLock, NULL);
        ok_hr(INetCfgLock_AcquireWriteLock(OtherLock, 0, L"other", NULL), S_OK);
        CheckHolder(Lock, L"again");

        GetProcessHandleCount(GetCurrentProcess(), &Before);
        for (Round = 0; Round < ROUNDS; Round++)
        {
            if (INetCfg_QueryInterface(Configuration, &IID_INetCfgLock, (PVOID *)&Again) == S_OK)
                INetCfgLock_Release(Again);
        }
        GetProcessHandleCount(GetCurrentProcess(), &After);
        ok(After < Before + ROUNDS / 2, "%lu handles became %lu\n", Before, After);

        ok_hr(INetCfg_Initialize(Configuration, NULL), S_OK);
        ok_hr(INetCfg_Initialize(Other, NULL), S_OK);
        ok_hr(INetCfgLock_AcquireWriteLock(Lock, 0, L"late", NULL), NETCFG_E_ALREADY_INITIALIZED);
        Again = NULL;
        ok_hr(INetCfg_QueryInterface(Configuration, &IID_INetCfgLock, (PVOID *)&Again), S_OK);
        if (Again != NULL)
            INetCfgLock_Release(Again);
        ok_hr(INetCfgLock_ReleaseWriteLock(Lock), S_OK);
        CheckHolder(Lock, NULL);
        CheckHolder(OtherLock, L"other");
        INetCfg_Uninitialize(Configuration);
        INetCfg_Uninitialize(Other);
        INetCfgLock_ReleaseWriteLock(OtherLock);
        INetCfgLock_Release(Lock);
        INetCfgLock_Release(OtherLock);
    }
    if (Configuration != NULL)
        INetCfg_Release(Configuration);
    if (Other != NULL)
        INetCfg_Release(Other);
}

static void TestStates(INetCfg *Configuration)
{
    IEnumNetCfgComponent *Enumerator = UNTOUCHED;
    INetCfgComponent *Component = UNTOUCHED;

    ok_hr(INetCfg_Apply(Configuration), NETCFG_E_NOT_INITIALIZED);
    ok_hr(INetCfg_Cancel(Configuration), NETCFG_E_NOT_INITIALIZED);
    ok_hr(INetCfg_Uninitialize(Configuration), NETCFG_E_NOT_INITIALIZED);
    ok_hr(INetCfg_EnumComponents(Configuration, NULL, &Enumerator), NETCFG_E_NOT_INITIALIZED);
    ok_hr(INetCfg_FindComponent(Configuration, TRANSPORT, &Component), NETCFG_E_NOT_INITIALIZED);
    ok_ptr(Enumerator, UNTOUCHED);
    ok_ptr(Component, UNTOUCHED);
}

static void TestSearch(INetCfg *Configuration)
{
    INetCfgComponent *First = NULL, *Second = NULL, *Component = UNTOUCHED;
    IUnknown *Object = UNTOUCHED;

    ok_hr(INetCfg_Initialize(Configuration, NULL), NETCFG_E_ALREADY_INITIALIZED);
    ok_hr(INetCfg_FindComponent(Configuration, L"MS_TcpIp", &First), S_OK);
    ok_hr(INetCfg_FindComponent(Configuration, TRANSPORT, &Second), S_OK);
    ok(First == Second, "one component has two objects\n");
    if (First != NULL)
        INetCfgComponent_Release(First);
    if (Second != NULL)
        INetCfgComponent_Release(Second);
    ok_hr(INetCfg_FindComponent(Configuration, TRANSPORT, NULL), S_OK);
    ok_hr(INetCfg_FindComponent(Configuration, NOWHERE, &Component), S_FALSE);
    ok_ptr(Component, NULL);
    ok_hr(INetCfg_FindComponent(Configuration, NOWHERE, NULL), S_FALSE);
    ok_hr(INetCfg_FindComponent(Configuration, L"", NULL), S_FALSE);
    ok_hr(INetCfg_QueryInterface(Configuration, &IID_INetCfgClass, (PVOID *)&Object), E_NOINTERFACE);
    ok_ptr(Object, NULL);
    ok_hr(INetCfg_QueryInterface(Configuration, &IID_IUnknown, NULL), E_POINTER);
}

static ULONG CountComponents(INetCfg *Configuration, const GUID *Class)
{
    static INetCfgComponent *Components[MAX_COMPONENTS];
    IEnumNetCfgComponent *Enumerator = NULL;
    ULONG Count = 0, Index;

    ok_hr(INetCfg_EnumComponents(Configuration, Class, &Enumerator), S_OK);
    if (Enumerator == NULL)
        return 0;
    memset(Components, 0xCC, sizeof(Components));
    ok_hr(IEnumNetCfgComponent_Next(Enumerator, MAX_COMPONENTS, Components, &Count), S_FALSE);
    ok(Count < MAX_COMPONENTS, "%lu components\n", Count);
    for (Index = 0; Index < MAX_COMPONENTS && Count < MAX_COMPONENTS; Index++)
    {
        if (Index >= Count)
            ok(Components[Index] == NULL, "%lu of %lu is %p\n", Index, Count, Components[Index]);
        else
            INetCfgComponent_Release(Components[Index]);
    }
    IEnumNetCfgComponent_Release(Enumerator);
    return Count;
}

static void TestLists(INetCfg *Configuration)
{
    IEnumNetCfgComponent *Enumerator = UNTOUCHED;
    ULONG Sum = 0;

    Sum += CountComponents(Configuration, &GUID_DEVCLASS_NET);
    Sum += CountComponents(Configuration, &GUID_DEVCLASS_NETTRANS);
    Sum += CountComponents(Configuration, &GUID_DEVCLASS_NETSERVICE);
    Sum += CountComponents(Configuration, &GUID_DEVCLASS_NETCLIENT);
    ok_int(CountComponents(Configuration, NULL), Sum);
    ok_hr(INetCfg_EnumComponents(Configuration, &GUID_DEVCLASS_DISKDRIVE, &Enumerator), E_INVALIDARG);
    ok_ptr(Enumerator, NULL);
}

static void TestEnumerator(INetCfg *Configuration)
{
    INetCfgComponent *Components[2] = { UNTOUCHED, UNTOUCHED }, *First;
    IEnumNetCfgComponent *Enumerator = NULL, *Copy = UNTOUCHED;
    ULONG Count = 99;

    ok_hr(INetCfg_EnumComponents(Configuration, &GUID_DEVCLASS_NETTRANS, &Enumerator), S_OK);
    if (Enumerator == NULL)
        return;
    ok_hr(IEnumNetCfgComponent_Next(Enumerator, 1, NULL, &Count), E_POINTER);
    ok_int(Count, 99);
    ok_hr(IEnumNetCfgComponent_Next(Enumerator, 2, Components, NULL), E_POINTER);
    ok_hr(IEnumNetCfgComponent_Next(Enumerator, 0, Components, &Count), S_OK);
    ok_int(Count, 0);
    Components[0] = NULL;
    ok_hr(IEnumNetCfgComponent_Next(Enumerator, 1, Components, NULL), S_OK);
    First = Components[0];
    if (First != NULL)
        INetCfgComponent_Release(First);
    ok_hr(IEnumNetCfgComponent_Skip(Enumerator, 1000), S_FALSE);
    ok_hr(IEnumNetCfgComponent_Skip(Enumerator, 0), S_OK);
    Components[0] = UNTOUCHED;
    Count = 99;
    ok_hr(IEnumNetCfgComponent_Next(Enumerator, 1, Components, &Count), S_FALSE);
    ok_int(Count, 0);
    ok_ptr(Components[0], NULL);
    ok_hr(IEnumNetCfgComponent_Reset(Enumerator), S_OK);
    ok_hr(IEnumNetCfgComponent_Skip(Enumerator, 1), S_OK);
    ok_hr(IEnumNetCfgComponent_Reset(Enumerator), S_OK);
    ok_hr(IEnumNetCfgComponent_Next(Enumerator, 1, Components, NULL), S_OK);
    ok(Components[0] == First, "one component has two objects\n");
    if (Components[0] != NULL)
        INetCfgComponent_Release(Components[0]);
    ok_hr(IEnumNetCfgComponent_Clone(Enumerator, &Copy), E_NOTIMPL);
    ok_ptr(Copy, UNTOUCHED);
    IEnumNetCfgComponent_Release(Enumerator);
}

static void TestTransport(INetCfgComponent *Component, BOOL Locked)
{
    DWORD Characteristics = 0;
    ULONG Status = 99;
    LPWSTR Text = NULL;
    HKEY Key = NULL;
    GUID Id;
    HRESULT hr;

    ok_hr(INetCfgComponent_GetBindName(Component, &Text), S_OK);
    ok(Text != NULL && !_wcsicmp(Text, L"Tcpip"), "bind name %S\n", Text);
    CoTaskMemFree(Text);
    ok_hr(INetCfgComponent_GetClassGuid(Component, &Id), S_OK);
    ok(IsEqualGUID(&Id, &GUID_DEVCLASS_NETTRANS), "another class\n");
    ok_hr(INetCfgComponent_GetCharacteristics(Component, &Characteristics), S_OK);
    ok((Characteristics & (NCF_HAS_UI | NCF_NOT_USER_REMOVABLE)) == (NCF_HAS_UI | NCF_NOT_USER_REMOVABLE), "0x%lx\n", Characteristics);
    ok_hr(INetCfgComponent_GetDeviceStatus(Component, &Status), E_UNEXPECTED);
    ok_hr(INetCfgComponent_GetPnpDevNodeId(Component, NULL), E_NOTIMPL);
    ok_hr(INetCfgComponent_GetDisplayName(Component, NULL), E_POINTER);
    ok_hr(INetCfgComponent_GetId(Component, NULL), E_POINTER);
    ok_hr(INetCfgComponent_GetBindName(Component, NULL), E_POINTER);
    ok_hr(INetCfgComponent_GetHelpText(Component, NULL), E_POINTER);
    ok_hr(INetCfgComponent_GetInstanceGuid(Component, NULL), E_POINTER);
    ok_hr(INetCfgComponent_GetClassGuid(Component, NULL), E_POINTER);
    ok_hr(INetCfgComponent_GetCharacteristics(Component, NULL), E_POINTER);
    ok_hr(INetCfgComponent_OpenParamKey(Component, NULL), E_POINTER);
    ok_hr(INetCfgComponent_OpenParamKey(Component, &Key), S_OK);
    if (Key != NULL)
    {
        /* The one of the service, which has the adapters */
        HKEY Adapters = NULL;

        ok_long(RegOpenKeyExW(Key, L"Interfaces", 0, KEY_READ, &Adapters), ERROR_SUCCESS);
        if (Adapters != NULL)
            RegCloseKey(Adapters);
        RegCloseKey(Key);
    }

    ok_hr(INetCfgComponent_SetDisplayName(Component, NULL), E_POINTER);
    ok_hr(INetCfgComponent_SetDisplayName(Component, L"lnt"), E_NOTIMPL);
    ok_hr(INetCfgComponent_RaisePropertyUi(Component, NULL, 0, NULL), E_INVALIDARG);
    ok_hr(INetCfgComponent_RaisePropertyUi(Component, NULL, 3, NULL), E_INVALIDARG);
    ok_hr(INetCfgComponent_RaisePropertyUi(Component, NULL, NCRP_SHOW_PROPERTY_UI, NULL), E_INVALIDARG);

    /* With the lock it is the notify object that answers */
    hr = INetCfgComponent_RaisePropertyUi(Component, NULL, NCRP_QUERY_PROPERTY_UI, NULL);
    ok((hr == NETCFG_E_NO_WRITE_LOCK) == !Locked, "%d: 0x%lx\n", Locked, hr);
}

static void TestBindings(INetCfg *Configuration, INetCfgComponent *Component)
{
    static const struct { DWORD Flags; PCWSTR Name; HRESULT Result; } Tests[] =
    {
        { NCF_UPPER, L"tdi", S_OK }, { NCF_UPPER, L"TDI", S_FALSE }, { NCF_UPPER, L"td", S_FALSE }, { NCF_UPPER, L"tdi,", S_FALSE },
        { NCF_UPPER, L"", S_FALSE }, { NCF_UPPER, L"ndis5", S_FALSE }, { NCF_LOWER, L"ndis5", S_OK }, { NCF_LOWER, L"NDIS5", S_FALSE },
        { NCF_LOWER, L"ndis", S_FALSE }, { NCF_LOWER, L"tdi", S_FALSE }, { NCF_LOWER | NCF_UPPER, L"ndis5", S_OK },
        { NCF_LOWER | NCF_UPPER, L"tdi", S_FALSE }, { 0, L"tdi", E_INVALIDARG }, { 4, L"tdi", E_INVALIDARG }, { NCF_LOWER, NULL, E_POINTER },
    };
    INetCfgComponentBindings *Bindings = NULL, *Lower = NULL;
    IEnumNetCfgComponent *Enumerator = NULL;
    INetCfgComponent *Adapter = NULL;
    ULONG Index;
    HRESULT hr;

    ok_hr(INetCfgComponent_QueryInterface(Component, &IID_INetCfgComponentBindings, (PVOID *)&Bindings), S_OK);
    if (Bindings == NULL)
        return;
    for (Index = 0; Index < ARRAYSIZE(Tests); Index++)
    {
        hr = INetCfgComponentBindings_SupportsBindingInterface(Bindings, Tests[Index].Flags, Tests[Index].Name);
        ok(hr == Tests[Index].Result, "%lu: 0x%lx instead of 0x%lx\n", Index, hr, Tests[Index].Result);
    }
    ok_hr(INetCfgComponentBindings_IsBoundTo(Bindings, NULL), E_POINTER);
    ok_hr(INetCfgComponentBindings_IsBindableTo(Bindings, NULL), E_POINTER);
    ok_hr(INetCfgComponentBindings_IsBoundTo(Bindings, Component), S_FALSE);
    ok_hr(INetCfgComponentBindings_IsBindableTo(Bindings, Component), S_FALSE);

    /* An adapter is below the protocol and never above it */
    ok_hr(INetCfg_EnumComponents(Configuration, &GUID_DEVCLASS_NET, &Enumerator), S_OK);
    while (Enumerator != NULL && IEnumNetCfgComponent_Next(Enumerator, 1, &Adapter, NULL) == S_OK && Adapter != NULL)
    {
        ok_hr(INetCfgComponent_SetDisplayName(Adapter, NULL), E_POINTER);
        ok_hr(INetCfgComponent_GetPnpDevNodeId(Adapter, NULL), E_POINTER);
        if (INetCfgComponentBindings_IsBoundTo(Bindings, Adapter) == S_OK)
            ok_hr(INetCfgComponentBindings_IsBindableTo(Bindings, Adapter), S_OK);
        if (INetCfgComponent_QueryInterface(Adapter, &IID_INetCfgComponentBindings, (PVOID *)&Lower) == S_OK)
        {
            ok_hr(INetCfgComponentBindings_IsBoundTo(Lower, Component), S_FALSE);
            INetCfgComponentBindings_Release(Lower);
        }
        INetCfgComponent_Release(Adapter);
    }
    if (Enumerator != NULL)
        IEnumNetCfgComponent_Release(Enumerator);
    INetCfgComponentBindings_Release(Bindings);
}

/* Whoever holds a component is told that the configuration is closed */
static void TestClosed(INetCfgComponent *Component)
{
    LPWSTR Text = UNTOUCHED;
    DWORD Characteristics = 99;
    HKEY Key = UNTOUCHED;
    GUID Id;

    ok_hr(INetCfgComponent_GetDisplayName(Component, &Text), NETCFG_E_NOT_INITIALIZED);
    ok_hr(INetCfgComponent_GetId(Component, &Text), NETCFG_E_NOT_INITIALIZED);
    ok_ptr(Text, UNTOUCHED);
    ok_hr(INetCfgComponent_GetCharacteristics(Component, &Characteristics), NETCFG_E_NOT_INITIALIZED);
    ok_long(Characteristics, 0);
    memset(&Id, 0xCC, sizeof(Id));
    ok_hr(INetCfgComponent_GetClassGuid(Component, &Id), NETCFG_E_NOT_INITIALIZED);
    ok_long(Id.Data1, 0);
    ok_hr(INetCfgComponent_OpenParamKey(Component, &Key), NETCFG_E_NOT_INITIALIZED);
    ok_ptr(Key, NULL);
    ok_hr(INetCfgComponent_RaisePropertyUi(Component, NULL, NCRP_QUERY_PROPERTY_UI, NULL), NETCFG_E_NOT_INITIALIZED);
}

static void TestConfiguration(BOOL Locked)
{
    INetCfgLock *Lock;
    INetCfg *Configuration = CreateConfiguration(&Lock);
    INetCfgComponent *Component = NULL;

    if (Configuration == NULL)
        return;
    if (Locked && Lock != NULL)
        ok_hr(INetCfgLock_AcquireWriteLock(Lock, 5000, L"NetworkConfiguration", NULL), S_OK);
    TestStates(Configuration);
    ok_hr(INetCfg_Initialize(Configuration, NULL), S_OK);
    TestSearch(Configuration);
    TestLists(Configuration);
    TestEnumerator(Configuration);
    INetCfg_FindComponent(Configuration, TRANSPORT, &Component);
    if (Component != NULL)
    {
        TestTransport(Component, Locked);
        TestBindings(Configuration, Component);
    }
    ok_hr(INetCfg_Uninitialize(Configuration), S_OK);
    TestStates(Configuration);

    /* The component is the last one that holds the configuration */
    if (Lock != NULL)
    {
        INetCfgLock_ReleaseWriteLock(Lock);
        INetCfgLock_Release(Lock);
    }
    INetCfg_Release(Configuration);
    if (Component != NULL)
    {
        TestClosed(Component);
        INetCfgComponent_Release(Component);
    }
}

START_TEST(NetworkConfiguration)
{
    ok_hr(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED), S_OK);
    TestLock();
    TestConfiguration(FALSE);
    TestConfiguration(TRUE);
    CoUninitialize();
}
