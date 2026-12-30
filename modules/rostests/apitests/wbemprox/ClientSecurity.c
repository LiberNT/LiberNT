/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for IClientSecurity on the objects IWbemServices returns
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wmitest.h"

#define TEST_NAMESPACE L"LntClientSecurity"
#define TEST_CLASS     L"Lnt_ClientSecurity"

static void
CheckSecurity(HRESULT Created, void *Interface, REFIID Iid, const char *Name)
{
    IUnknown *Object = Interface, *Identity = NULL, *Other = NULL, *Back = NULL;
    IClientSecurity *Security = NULL;
    ULONG Refs;
    HRESULT hr;

    ok(Created == S_OK, "%s returned 0x%08lx\n", Name, Created);
    ok(Object != NULL, "%s returned no object\n", Name);
    if (!Object)
        return;

    hr = CoSetProxyBlanket(Object, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, NULL, RPC_C_AUTHN_LEVEL_CALL,
                           RPC_C_IMP_LEVEL_IMPERSONATE, NULL, EOAC_NONE);
    ok(hr == S_OK, "%s: CoSetProxyBlanket returned 0x%08lx\n", Name, hr);
    hr = IUnknown_QueryInterface(Object, &IID_IClientSecurity, (void **)&Security);
    ok(hr == S_OK, "%s: QueryInterface(IClientSecurity) returned 0x%08lx\n", Name, hr);
    if (FAILED(hr))
    {
        ok(Security == NULL, "%s: the failed query returned %p\n", Name, Security);
        IUnknown_Release(Object);
        return;
    }

    hr = IClientSecurity_QueryBlanket(Security, Object, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    ok(hr == S_OK, "%s: QueryBlanket returned 0x%08lx\n", Name, hr);
    hr = IClientSecurity_SetBlanket(Security, Object, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, NULL,
                                    RPC_C_AUTHN_LEVEL_PKT_PRIVACY, RPC_C_IMP_LEVEL_IMPERSONATE, NULL, EOAC_NONE);
    ok(hr == S_OK, "%s: SetBlanket returned 0x%08lx\n", Name, hr);

    hr = IUnknown_QueryInterface(Object, &IID_IUnknown, (void **)&Identity);
    ok(hr == S_OK, "%s: QueryInterface(IUnknown) returned 0x%08lx\n", Name, hr);
    hr = IClientSecurity_QueryInterface(Security, &IID_IUnknown, (void **)&Other);
    ok(hr == S_OK, "%s: QueryInterface(IUnknown) of IClientSecurity returned 0x%08lx\n", Name, hr);
    ok(Identity == Other, "%s: IUnknown is %p, %p from IClientSecurity\n", Name, Identity, Other);
    if (Identity)
        IUnknown_Release(Identity);
    if (Other)
        IUnknown_Release(Other);

    Refs = IUnknown_Release(Object);
    ok(Refs == 1, "%s: %lu references left with IClientSecurity\n", Name, Refs);
    if (!Refs)
        return;
    hr = IClientSecurity_QueryInterface(Security, Iid, (void **)&Back);
    ok(hr == S_OK, "%s: QueryInterface from IClientSecurity returned 0x%08lx\n", Name, hr);
    ok(Back == Object, "%s: IClientSecurity leads to %p, expected %p\n", Name, Back, Object);
    if (Back)
        IUnknown_Release(Back);
    Refs = IClientSecurity_Release(Security);
    ok(Refs == 0, "%s: %lu references left at the end\n", Name, Refs);
}

static void
TestNamespace(const WCHAR *Namespace, const WCHAR *Class)
{
    BSTR Language = SysAllocString(L"WQL"), Name = SysAllocString(Class), Query;
    IEnumWbemClassObject *Enum, *Clone;
    IWbemServices *Services;
    WCHAR Text[160];
    HRESULT hr, hrClone;

    trace("%ls\n", Namespace);
    Services = WmiConnect(Namespace, &hr);
    ok(hr == S_OK, "ConnectServer returned 0x%08lx\n", hr);
    if (!Services)
        goto Done;

    Enum = Clone = NULL;
    hr = IWbemServices_CreateClassEnum(Services, NULL, WBEM_FLAG_SHALLOW, NULL, &Enum);
    hrClone = Enum ? IEnumWbemClassObject_Clone(Enum, &Clone) : E_POINTER;
    CheckSecurity(hr, Enum, &IID_IEnumWbemClassObject, "CreateClassEnum");
    CheckSecurity(hrClone, Clone, &IID_IEnumWbemClassObject, "Clone");

    Enum = NULL;
    hr = IWbemServices_CreateInstanceEnum(Services, Name, 0, NULL, &Enum);
    CheckSecurity(hr, Enum, &IID_IEnumWbemClassObject, "CreateInstanceEnum");

    swprintf(Text, ARRAYSIZE(Text), L"SELECT * FROM %ls", Class);
    Query = SysAllocString(Text);
    Enum = NULL;
    hr = IWbemServices_ExecQuery(Services, Language, Query, WBEM_FLAG_RETURN_IMMEDIATELY | WBEM_FLAG_FORWARD_ONLY,
                                 NULL, &Enum);
    CheckSecurity(hr, Enum, &IID_IEnumWbemClassObject, "ExecQuery");
    SysFreeString(Query);

    swprintf(Text, ARRAYSIZE(Text), L"SELECT * FROM __InstanceCreationEvent WITHIN 100 WHERE TargetInstance ISA '%ls'",
             Class);
    Query = SysAllocString(Text);
    Enum = NULL;
    hr = IWbemServices_ExecNotificationQuery(Services, Language, Query,
                                             WBEM_FLAG_RETURN_IMMEDIATELY | WBEM_FLAG_FORWARD_ONLY, NULL, &Enum);
    CheckSecurity(hr, Enum, &IID_IEnumWbemClassObject, "ExecNotificationQuery");
    SysFreeString(Query);

    CheckSecurity(S_OK, Services, &IID_IWbemServices, "ConnectServer");
Done:
    SysFreeString(Name);
    SysFreeString(Language);
}

static void
TestCallResults(void)
{
    IWbemClassObject *Class = NULL, *Instance = NULL;
    IWbemQualifierSet *Qualifiers;
    IWbemServices *Root, *Services = NULL;
    IWbemCallResult *Result;
    BSTR Name;
    VARIANT Value;
    HRESULT hr;

    Root = WmiConnect(L"root", &hr);
    ok(hr == S_OK, "ConnectServer returned 0x%08lx\n", hr);
    if (!Root)
        return;
    WmiDeleteNamespace(Root, TEST_NAMESPACE);
    hr = WmiCreateNamespace(Root, TEST_NAMESPACE);
    if (hr == WBEM_E_ACCESS_DENIED)
    {
        skip("Creating a namespace needs administrator rights\n");
        IWbemServices_Release(Root);
        return;
    }
    ok(hr == S_OK, "Creating the namespace returned 0x%08lx\n", hr);

    Name = SysAllocString(TEST_NAMESPACE);
    hr = IWbemServices_OpenNamespace(Root, Name, 0, NULL, &Services, NULL);
    SysFreeString(Name);
    ok(hr == S_OK, "OpenNamespace returned 0x%08lx\n", hr);
    if (!Services)
        goto Done;

    hr = WmiGetObject(Services, NULL, &Class);
    ok(hr == S_OK, "GetObject(NULL) returned 0x%08lx\n", hr);
    if (!Class)
        goto Done;
    WmiPutString(Class, L"__CLASS", TEST_CLASS);
    IWbemClassObject_Put(Class, L"Id", 0, NULL, CIM_SINT32);
    hr = IWbemClassObject_GetPropertyQualifierSet(Class, L"Id", &Qualifiers);
    ok(hr == S_OK, "GetPropertyQualifierSet returned 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        V_VT(&Value) = VT_BOOL;
        V_BOOL(&Value) = VARIANT_TRUE;
        IWbemQualifierSet_Put(Qualifiers, L"key", &Value, 0);
        IWbemQualifierSet_Release(Qualifiers);
    }
    Result = NULL;
    hr = IWbemServices_PutClass(Services, Class, WBEM_FLAG_CREATE_ONLY, NULL, &Result);
    CheckSecurity(hr, Result, &IID_IWbemCallResult, "PutClass");
    IWbemClassObject_Release(Class);

    hr = WmiGetObject(Services, TEST_CLASS, &Class);
    ok(hr == S_OK, "GetObject returned 0x%08lx\n", hr);
    if (!Class)
        goto Done;
    hr = IWbemClassObject_SpawnInstance(Class, 0, &Instance);
    ok(hr == S_OK, "SpawnInstance returned 0x%08lx\n", hr);
    IWbemClassObject_Release(Class);
    if (Instance)
    {
        WmiPutLong(Instance, L"Id", 1);
        Result = NULL;
        hr = IWbemServices_PutInstance(Services, Instance, WBEM_FLAG_CREATE_ONLY, NULL, &Result);
        CheckSecurity(hr, Result, &IID_IWbemCallResult, "PutInstance");
        IWbemClassObject_Release(Instance);
    }

Done:
    if (Services)
        CheckSecurity(S_OK, Services, &IID_IWbemServices, "OpenNamespace");
    hr = WmiDeleteNamespace(Root, TEST_NAMESPACE);
    ok(hr == S_OK, "Deleting the namespace returned 0x%08lx\n", hr);
    IWbemServices_Release(Root);
}

START_TEST(ClientSecurity)
{
    HRESULT hr = WmiInitialize();

    ok(hr == S_OK, "COM initialization failed: 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    TestNamespace(L"root\\cimv2", L"Win32_OperatingSystem");
    TestNamespace(L"root", L"__NAMESPACE");
    TestCallResults();
    CoUninitialize();
}
