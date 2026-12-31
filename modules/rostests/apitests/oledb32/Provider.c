/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     In-process OLE DB provider used by the OLE DB tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "Provider.h"

const CLSID CLSID_TestProvider = {0x7c1f3a52, 0x90be, 0x4d0a, {0x9d, 0x41, 0x2e, 0x6b, 0x15, 0xc8, 0x70, 0xf3}};
const GUID DBPROPSET_TestProvider = {0x7c1f3a53, 0x90be, 0x4d0a, {0x9d, 0x41, 0x2e, 0x6b, 0x15, 0xc8, 0x70, 0xf3}};

static const GUID PropSetInit = {0xc8b522bc, 0x5cf3, 0x11ce, {0xad, 0xe5, 0x00, 0xaa, 0x00, 0x44, 0x77, 0x3d}};
static const GUID PropSetInitAll = {0xc8b522ca, 0x5cf3, 0x11ce, {0xad, 0xe5, 0x00, 0xaa, 0x00, 0x44, 0x77, 0x3d}};

typedef struct
{
    BOOL Private;
    DBPROPID Id;
    VARTYPE Type;
    const WCHAR *Name;
    VARIANT Value;
} PROVIDER_PROPERTY;

static PROVIDER_PROPERTY Properties[] =
{
    { FALSE, DBPROP_INIT_DATASOURCE, VT_BSTR, L"Data Source" },
    { FALSE, DBPROP_AUTH_USERID, VT_BSTR, L"User ID" },
    { FALSE, DBPROP_AUTH_PASSWORD, VT_BSTR, L"Password" },
    { FALSE, DBPROP_AUTH_PERSIST_SENSITIVE_AUTHINFO, VT_BOOL, L"Persist Security Info" },
    { FALSE, DBPROP_AUTH_INTEGRATED, VT_BSTR, L"Integrated Security" },
    { FALSE, DBPROP_INIT_CATALOG, VT_BSTR, L"Initial Catalog" },
    { FALSE, DBPROP_INIT_PROVIDERSTRING, VT_BSTR, L"Extended Properties" },
    { FALSE, DBPROP_INIT_MODE, VT_I4, L"Mode" },
    { FALSE, DBPROP_INIT_LCID, VT_I4, L"Locale Identifier" },
    { FALSE, DBPROP_INIT_TIMEOUT, VT_I4, L"Connect Timeout" },
    { FALSE, DBPROP_INIT_PROMPT, VT_I2, L"Prompt" },
    { FALSE, DBPROP_INIT_HWND, HANDLE_VARTYPE, L"Window Handle" },
    { FALSE, DBPROP_INIT_OLEDBSERVICES, VT_I4, L"OLE DB Services" },
    { FALSE, DBPROP_INIT_IMPERSONATION_LEVEL, VT_I4, L"Impersonation Level" },
    { FALSE, DBPROP_INIT_PROTECTION_LEVEL, VT_I4, L"Protection Level" },
    { TRUE, DBPROP_TEST_NUMBER, VT_I4, L"Test:Number" },
    { TRUE, DBPROP_TEST_TEXT, VT_BSTR, L"Test:Text" },
    { TRUE, DBPROP_TEST_FLAG, VT_BOOL, L"Test:Flag" },
};

static WCHAR Log[4096];
static BOOL Limited;
static BOOL SessionsAllowed;
static IUnknown *ServiceProvider;
static DWORD Cookie, OtherCookie, ServicesCookie;
static const CLSID ClsidOther = {0x7c1f3a54, 0x90be, 0x4d0a, {0x9d, 0x41, 0x2e, 0x6b, 0x15, 0xc8, 0x70, 0xf3}};
static const CLSID ClsidServices = {0x7c1f3a56, 0x90be, 0x4d0a, {0x9d, 0x41, 0x2e, 0x6b, 0x15, 0xc8, 0x70, 0xf3}};
static CLSID ReportedClass = {0x7c1f3a52, 0x90be, 0x4d0a, {0x9d, 0x41, 0x2e, 0x6b, 0x15, 0xc8, 0x70, 0xf3}};

typedef struct
{
    IDBInitialize Init;
    IDBProperties Props;
    IPersist Persist;
    IDBCreateSession Create;
    IUnknown Inner;
    IUnknown *Outer;
    LONG References;
} PROVIDER;


static void LogText(const WCHAR *Format, ...)
{
    size_t Length = wcslen(Log);
    va_list Arguments;

    va_start(Arguments, Format);
    _vsnwprintf(Log + Length, ARRAYSIZE(Log) - Length - 1, Format, Arguments);
    va_end(Arguments);
}

static HRESULT FindInterface(PROVIDER *Provider, REFIID Iid, void **Out)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IDBInitialize))
        *Out = &Provider->Init;
    else if (IsEqualIID(Iid, &IID_IDBProperties))
        *Out = &Provider->Props;
    else if (IsEqualIID(Iid, &IID_IPersist))
        *Out = &Provider->Persist;
    else if (SessionsAllowed && IsEqualIID(Iid, &IID_IDBCreateSession))
        *Out = &Provider->Create;
    else if (ServiceProvider && IsEqualIID(Iid, &IID_IServiceProvider))
        *Out = ServiceProvider;
    else
    {
        *Out = NULL;
        return E_NOINTERFACE;
    }
    IUnknown_AddRef((IUnknown *)*Out);
    return S_OK;
}

#define PROVIDER_IUNKNOWN(name, type) \
static HRESULT WINAPI name##_QueryInterface(type *iface, REFIID Iid, void **Out) \
{ \
    PROVIDER *Provider = CONTAINING_RECORD(iface, PROVIDER, name); \
    return Provider->Outer ? IUnknown_QueryInterface(Provider->Outer, Iid, Out) : FindInterface(Provider, Iid, Out); \
} \
static ULONG WINAPI name##_AddRef(type *iface) \
{ \
    PROVIDER *Provider = CONTAINING_RECORD(iface, PROVIDER, name); \
    return Provider->Outer ? IUnknown_AddRef(Provider->Outer) : InterlockedIncrement(&Provider->References); \
} \
static ULONG WINAPI name##_Release(type *iface) \
{ \
    PROVIDER *Provider = CONTAINING_RECORD(iface, PROVIDER, name); \
    return Provider->Outer ? IUnknown_Release(Provider->Outer) : InterlockedDecrement(&Provider->References); \
}

PROVIDER_IUNKNOWN(Init, IDBInitialize)
PROVIDER_IUNKNOWN(Props, IDBProperties)
PROVIDER_IUNKNOWN(Persist, IPersist)
PROVIDER_IUNKNOWN(Create, IDBCreateSession)

static HRESULT WINAPI Init_Initialize(IDBInitialize *iface)
{
    return S_OK;
}

static HRESULT WINAPI Init_Uninitialize(IDBInitialize *iface)
{
    return S_OK;
}

static BOOL IsHidden(DBPROPID Id)
{
    return Limited && (Id == DBPROP_INIT_OLEDBSERVICES || Id == DBPROP_AUTH_PERSIST_SENSITIVE_AUTHINFO ||
                       Id == DBPROP_INIT_LCID);
}

static PROVIDER_PROPERTY *FindProperty(const GUID *Set, DBPROPID Id)
{
    BOOL Private = IsEqualGUID(Set, &DBPROPSET_TestProvider);
    ULONG i;

    if (!Private && (!IsEqualGUID(Set, &PropSetInit) || IsHidden(Id)))
        return NULL;
    for (i = 0; i < ARRAYSIZE(Properties); i++)
    {
        if (Properties[i].Private == Private && Properties[i].Id == Id)
            return &Properties[i];
    }
    return NULL;
}

static ULONG ListProperties(BOOL Private, DBPROPID *Ids)
{
    ULONG i, Count = 0;

    for (i = 0; i < ARRAYSIZE(Properties); i++)
    {
        if (Properties[i].Private == Private && (Private || !IsHidden(Properties[i].Id)))
            Ids[Count++] = Properties[i].Id;
    }
    return Count;
}

static ULONG ExpandSets(ULONG Count, const DBPROPIDSET *Sets, DBPROPIDSET *Expanded, DBPROPID Ids[2][ARRAYSIZE(Properties)])
{
    BOOL Both = !Count || (Count == 1 && IsEqualGUID(&Sets[0].guidPropertySet, &PropSetInitAll));
    ULONG i;

    if (Both)
    {
        for (i = 0; i < 2; i++)
        {
            Expanded[i].guidPropertySet = i ? DBPROPSET_TestProvider : PropSetInit;
            Expanded[i].rgPropertyIDs = Ids[i];
            Expanded[i].cPropertyIDs = ListProperties(i, Ids[i]);
        }
        return 2;
    }
    if (Count > 2)
        Count = 2;
    for (i = 0; i < Count; i++)
    {
        Expanded[i] = Sets[i];
        if (!Sets[i].cPropertyIDs)
        {
            Expanded[i].rgPropertyIDs = Ids[i];
            if (IsEqualGUID(&Sets[i].guidPropertySet, &PropSetInit))
                Expanded[i].cPropertyIDs = ListProperties(FALSE, Ids[i]);
            else if (IsEqualGUID(&Sets[i].guidPropertySet, &DBPROPSET_TestProvider))
                Expanded[i].cPropertyIDs = ListProperties(TRUE, Ids[i]);
        }
    }
    return Count;
}

static HRESULT WINAPI Props_GetProperties(IDBProperties *iface, ULONG Count, const DBPROPIDSET Sets[],
                                          ULONG *OutCount, DBPROPSET **Out)
{
    DBPROPID Ids[2][ARRAYSIZE(Properties)];
    DBPROPIDSET Expanded[2];
    HRESULT Status = S_OK;
    ULONG i, j;

    Count = ExpandSets(Count, Sets, Expanded, Ids);
    *Out = CoTaskMemAlloc(Count * sizeof(**Out));
    for (i = 0; i < Count; i++)
    {
        (*Out)[i].guidPropertySet = Expanded[i].guidPropertySet;
        (*Out)[i].cProperties = Expanded[i].cPropertyIDs;
        (*Out)[i].rgProperties = CoTaskMemAlloc(Expanded[i].cPropertyIDs * sizeof(DBPROP));
        for (j = 0; j < Expanded[i].cPropertyIDs; j++)
        {
            PROVIDER_PROPERTY *Property = FindProperty(&Expanded[i].guidPropertySet, Expanded[i].rgPropertyIDs[j]);
            DBPROP *Prop = &(*Out)[i].rgProperties[j];

            ZeroMemory(Prop, sizeof(*Prop));
            Prop->dwPropertyID = Expanded[i].rgPropertyIDs[j];
            if (Property)
                VariantCopy(&Prop->vValue, &Property->Value);
            else
            {
                Prop->dwStatus = DBPROPSTATUS_NOTSUPPORTED;
                Status = DB_S_ERRORSOCCURRED;
            }
        }
    }
    *OutCount = Count;
    return Status;
}

static HRESULT WINAPI Props_GetPropertyInfo(IDBProperties *iface, ULONG Count, const DBPROPIDSET Sets[],
                                            ULONG *OutCount, DBPROPINFOSET **Out, OLECHAR **Names)
{
    DBPROPID Ids[2][ARRAYSIZE(Properties)];
    DBPROPIDSET Expanded[2];
    HRESULT Status = S_OK;
    ULONG i, j;
    WCHAR *Name;

    Count = ExpandSets(Count, Sets, Expanded, Ids);
    *Out = CoTaskMemAlloc(Count * sizeof(**Out));
    Name = CoTaskMemAlloc(ARRAYSIZE(Properties) * 64 * sizeof(WCHAR));
    if (Names)
        *Names = Name;
    for (i = 0; i < Count; i++)
    {
        (*Out)[i].guidPropertySet = Expanded[i].guidPropertySet;
        (*Out)[i].cPropertyInfos = Expanded[i].cPropertyIDs;
        (*Out)[i].rgPropertyInfos = CoTaskMemAlloc(Expanded[i].cPropertyIDs * sizeof(DBPROPINFO));
        for (j = 0; j < Expanded[i].cPropertyIDs; j++)
        {
            PROVIDER_PROPERTY *Property = FindProperty(&Expanded[i].guidPropertySet, Expanded[i].rgPropertyIDs[j]);
            DBPROPINFO *Info = &(*Out)[i].rgPropertyInfos[j];

            ZeroMemory(Info, sizeof(*Info));
            Info->dwPropertyID = Expanded[i].rgPropertyIDs[j];
            if (Property)
            {
                wcscpy(Name, Property->Name);
                Info->pwszDescription = Name;
                Name += wcslen(Name) + 1;
                Info->vtType = Property->Type;
                Info->dwFlags = DBPROPFLAGS_DBINIT | DBPROPFLAGS_READ | DBPROPFLAGS_WRITE;
            }
            else
            {
                Info->dwFlags = DBPROPFLAGS_NOTSUPPORTED;
                Status = DB_S_ERRORSOCCURRED;
            }
        }
    }
    *OutCount = Count;
    return Status;
}

static HRESULT WINAPI Props_SetProperties(IDBProperties *iface, ULONG Count, DBPROPSET Sets[])
{
    ULONG i, j, Total = 0, Failed = 0;

    for (i = 0; i < Count; i++)
    {
        for (j = 0; j < Sets[i].cProperties; j++)
        {
            PROVIDER_PROPERTY *Property = FindProperty(&Sets[i].guidPropertySet, Sets[i].rgProperties[j].dwPropertyID);
            DBPROP *Prop = &Sets[i].rgProperties[j];
            VARIANT Text;

            Total++;
            VariantInit(&Text);
            if (V_VT(&Prop->vValue) != VT_EMPTY)
                VariantChangeType(&Text, &Prop->vValue, 0, VT_BSTR);
            LogText(L"%s%s=%u:%s%s;", Property && Property->Private ? L"*" : L"", Property ? Property->Name : L"?",
                    V_VT(&Prop->vValue), V_VT(&Text) == VT_BSTR && V_BSTR(&Text) ? V_BSTR(&Text) : L"(none)",
                    Prop->dwOptions == DBPROPOPTIONS_OPTIONAL ? L"~" : L"");
            if (!Property || (V_VT(&Text) == VT_BSTR && V_BSTR(&Text) && !wcscmp(V_BSTR(&Text), L"reject")))
            {
                Prop->dwStatus = DBPROPSTATUS_NOTSUPPORTED;
                Failed++;
            }
            else
            {
                Prop->dwStatus = DBPROPSTATUS_OK;
                VariantCopy(&Property->Value, &Prop->vValue);
            }
            VariantClear(&Text);
        }
    }
    return !Failed ? S_OK : Failed == Total ? DB_E_ERRORSOCCURRED : DB_S_ERRORSOCCURRED;
}

static HRESULT WINAPI Persist_GetClassID(IPersist *iface, CLSID *Clsid)
{
    *Clsid = ReportedClass;
    return S_OK;
}

static HRESULT WINAPI Create_CreateSession(IDBCreateSession *iface, IUnknown *Outer, REFIID Iid, IUnknown **Out)
{
    LogText(L"session;");
    return IDBCreateSession_QueryInterface(iface, &IID_IUnknown, (void **)Out);
}

static const IDBInitializeVtbl InitVtbl =
    { Init_QueryInterface, Init_AddRef, Init_Release, Init_Initialize, Init_Uninitialize };
static const IDBPropertiesVtbl PropsVtbl =
    { Props_QueryInterface, Props_AddRef, Props_Release, Props_GetProperties, Props_GetPropertyInfo, Props_SetProperties };
static const IPersistVtbl PersistVtbl =
    { Persist_QueryInterface, Persist_AddRef, Persist_Release, Persist_GetClassID };
static const IDBCreateSessionVtbl CreateVtbl =
    { Create_QueryInterface, Create_AddRef, Create_Release, Create_CreateSession };
static PROVIDER Standalone = { { &InitVtbl }, { &PropsVtbl }, { &PersistVtbl }, { &CreateVtbl } };

static HRESULT WINAPI Factory_QueryInterface(IClassFactory *iface, REFIID Iid, void **Out)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IClassFactory))
    {
        *Out = iface;
        return S_OK;
    }
    *Out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Factory_AddRef(IClassFactory *iface)
{
    return 2;
}

static ULONG WINAPI Factory_Release(IClassFactory *iface)
{
    return 1;
}

static HRESULT WINAPI Factory_CreateInstance(IClassFactory *iface, IUnknown *Outer, REFIID Iid, void **Out)
{
    *Out = NULL;
    if (Outer)
        return CLASS_E_NOAGGREGATION;
    return FindInterface(&Standalone, Iid, Out);
}

static HRESULT WINAPI Inner_QueryInterface(IUnknown *iface, REFIID Iid, void **Out)
{
    if (!IsEqualIID(Iid, &IID_IUnknown))
        return FindInterface(CONTAINING_RECORD(iface, PROVIDER, Inner), Iid, Out);
    IUnknown_AddRef(iface);
    *Out = iface;
    return S_OK;
}

static ULONG WINAPI Inner_AddRef(IUnknown *iface)
{
    return InterlockedIncrement(&CONTAINING_RECORD(iface, PROVIDER, Inner)->References);
}

static ULONG WINAPI Inner_Release(IUnknown *iface)
{
    PROVIDER *Provider = CONTAINING_RECORD(iface, PROVIDER, Inner);
    LONG Count = InterlockedDecrement(&Provider->References);

    if (!Count)
        CoTaskMemFree(Provider);
    return Count;
}

static const IUnknownVtbl InnerVtbl = { Inner_QueryInterface, Inner_AddRef, Inner_Release };

static HRESULT WINAPI ServicesFactory_CreateInstance(IClassFactory *iface, IUnknown *Outer, REFIID Iid, void **Out)
{
    PROVIDER *Provider;

    if (!Outer)
        return Factory_CreateInstance(iface, NULL, Iid, Out);
    *Out = NULL;
    if (!IsEqualIID(Iid, &IID_IUnknown))
        return CLASS_E_NOAGGREGATION;
    Provider = CoTaskMemAlloc(sizeof(*Provider));
    if (!Provider)
        return E_OUTOFMEMORY;
    *Provider = Standalone;
    Provider->Inner.lpVtbl = &InnerVtbl;
    Provider->Outer = Outer;
    Provider->References = 1;
    *Out = &Provider->Inner;
    return S_OK;
}

static HRESULT WINAPI Factory_LockServer(IClassFactory *iface, BOOL Lock)
{
    return S_OK;
}

static const IClassFactoryVtbl FactoryVtbl =
    { Factory_QueryInterface, Factory_AddRef, Factory_Release, Factory_CreateInstance, Factory_LockServer };
static IClassFactory Factory = { &FactoryVtbl };
static const IClassFactoryVtbl ServicesFactoryVtbl =
    { Factory_QueryInterface, Factory_AddRef, Factory_Release, ServicesFactory_CreateInstance, Factory_LockServer };
static IClassFactory ServicesFactory = { &ServicesFactoryVtbl };

static BOOL WriteKey(const WCHAR *Key, const WCHAR *Value)
{
    WCHAR Path[256];

    _snwprintf(Path, ARRAYSIZE(Path), L"Software\\Classes\\%s", Key);
    return !RegSetKeyValueW(HKEY_CURRENT_USER, Path, NULL, REG_SZ, Value, (DWORD)(wcslen(Value) + 1) * sizeof(WCHAR));
}

BOOL Provider_Register(void)
{
    DWORD Services = 0xffffffff;
    HRESULT Status = CoRegisterClassObject(&CLSID_TestProvider, (IUnknown *)&Factory, CLSCTX_INPROC_SERVER,
                                           REGCLS_MULTIPLEUSE, &Cookie);

    ok(Status == S_OK, "CoRegisterClassObject returned 0x%08lx\n", Status);
    if (SUCCEEDED(Status))
        Status = CoRegisterClassObject(&ClsidOther, (IUnknown *)&Factory, CLSCTX_INPROC_SERVER, REGCLS_MULTIPLEUSE,
                                       &OtherCookie);
    ok(Status == S_OK, "CoRegisterClassObject returned 0x%08lx\n", Status);
    if (SUCCEEDED(Status))
        Status = CoRegisterClassObject(&ClsidServices, (IUnknown *)&ServicesFactory, CLSCTX_INPROC_SERVER,
                                       REGCLS_MULTIPLEUSE, &ServicesCookie);
    ok(Status == S_OK, "CoRegisterClassObject returned 0x%08lx\n", Status);
    return SUCCEEDED(Status) &&
           WriteKey(PROVIDER_PROGID, PROVIDER_NAME) &&
           WriteKey(PROVIDER_PROGID L"\\CLSID", PROVIDER_CLSID) &&
           WriteKey(L"CLSID\\" PROVIDER_CLSID, PROVIDER_CLASS) &&
           WriteKey(L"CLSID\\" PROVIDER_CLSID L"\\ProgID", PROVIDER_PROGID) &&
           WriteKey(L"CLSID\\" PROVIDER_CLSID L"\\VersionIndependentProgID", PROVIDER_PROGID) &&
           WriteKey(L"CLSID\\" PROVIDER_CLSID L"\\OLE DB Provider", PROVIDER_NAME) &&
           WriteKey(OTHER_PROGID L"\\CLSID", OTHER_CLSID) &&
           WriteKey(L"CLSID\\" OTHER_CLSID L"\\ProgID", OTHER_PROGID) &&
           WriteKey(L"CLSID\\" OTHER_CLSID, PROVIDER_CLASS) &&
           WriteKey(L"CLSID\\" OTHER_CLSID L"\\OLE DB Provider", PROVIDER_NAME) &&
           WriteKey(SERVICES_PROGID L"\\CLSID", SERVICES_CLSID) &&
           WriteKey(L"CLSID\\" SERVICES_CLSID, PROVIDER_CLASS) &&
           WriteKey(L"CLSID\\" SERVICES_CLSID L"\\ProgID", SERVICES_PROGID) &&
           WriteKey(L"CLSID\\" SERVICES_CLSID L"\\OLE DB Provider", PROVIDER_NAME) &&
           !RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\Classes\\CLSID\\" SERVICES_CLSID, L"OLEDB_SERVICES",
                            REG_DWORD, &Services, sizeof(Services));
}

void Provider_Unregister(void)
{
    CoRevokeClassObject(Cookie);
    CoRevokeClassObject(OtherCookie);
    CoRevokeClassObject(ServicesCookie);
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\" PROVIDER_PROGID);
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\CLSID\\" PROVIDER_CLSID);
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\" OTHER_PROGID);
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\CLSID\\" OTHER_CLSID);
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\" SERVICES_PROGID);
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\CLSID\\" SERVICES_CLSID);
}

void Provider_Reset(void)
{
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Properties); i++)
        VariantClear(&Properties[i].Value);
    Log[0] = 0;
}

void Provider_ClearLog(void)
{
    Log[0] = 0;
}

void Provider_SetValue(DBPROPID Id, const VARIANT *Value)
{
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Properties); i++)
    {
        if (Properties[i].Id == Id)
            VariantCopy(&Properties[i].Value, Value);
    }
}

IUnknown *Provider_Get(void)
{
    IDBInitialize_AddRef(&Standalone.Init);
    return (IUnknown *)&Standalone.Init;
}

const WCHAR *Provider_Log(void)
{
    return Log;
}

void Provider_SetClass(const CLSID *Clsid)
{
    ReportedClass = *Clsid;
}

void Provider_Limit(BOOL Limit)
{
    Limited = Limit;
}

void Provider_AllowSessions(BOOL Allow)
{
    SessionsAllowed = Allow;
}

void Provider_SetServices(IUnknown *Services)
{
    ServiceProvider = Services;
}
