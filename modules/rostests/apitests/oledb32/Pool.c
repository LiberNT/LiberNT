/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the connection pooling of MSDAINITIALIZE
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "Provider.h"

#define POOL_PROGID L"LiberNT.OleDbTestPool"
#define POOL_CLSID  L"{7C1F3A58-90BE-4D0A-9D41-2E6B15C870F3}"
#define P           L"Provider=" POOL_PROGID L";"
#define BASE        P L"Data Source=a;User ID=u;Password=p"

static const CLSID ClsidPool = { 0x7c1f3a58, 0x90be, 0x4d0a, { 0x9d, 0x41, 0x2e, 0x6b, 0x15, 0xc8, 0x70, 0xf3 } };
static const GUID SetInit = { 0xc8b522bc, 0x5cf3, 0x11ce, { 0xad, 0xe5, 0x00, 0xaa, 0x00, 0x44, 0x77, 0x3d } };
static const GUID SetInfo = { 0xc8b522bb, 0x5cf3, 0x11ce, { 0xad, 0xe5, 0x00, 0xaa, 0x00, 0x44, 0x77, 0x3d } };

static const struct
{
    DBPROPID Id;
    VARTYPE Type;
    const WCHAR *Name;
} Definitions[] =
{
    { DBPROP_INIT_DATASOURCE, VT_BSTR, L"Data Source" },
    { DBPROP_AUTH_USERID, VT_BSTR, L"User ID" },
    { DBPROP_AUTH_PASSWORD, VT_BSTR, L"Password" },
    { DBPROP_INIT_PROMPT, VT_I2, L"Prompt" },
    { DBPROP_INIT_TIMEOUT, VT_I4, L"Connect Timeout" },
};

typedef struct
{
    IDBInitialize Init;
    IDBProperties Props;
    IDBCreateSession Create;
    IPersist Persist;
    IUnknown Inner;
    IUnknown *Outer;
    LONG References;
    BOOL Connected;
    VARIANT Values[ARRAYSIZE(Definitions)];
} SOURCE;

typedef struct
{
    IGetDataSource GetSource;
    IOpenRowset Open;
    ISessionProperties Props;
    IUnknown Inner;
    IUnknown *Outer;
    LONG References;
    SOURCE *Source;
} SESSION;

static LONG Attempts, Connected;
static DWORD Cookie;

#define DELEGATE(prefix, object, field, type) \
static HRESULT WINAPI prefix##_QueryInterface(type *iface, REFIID Iid, void **Out) \
{ \
    return IUnknown_QueryInterface(CONTAINING_RECORD(iface, object, field)->Outer, Iid, Out); \
} \
static ULONG WINAPI prefix##_AddRef(type *iface) \
{ \
    return IUnknown_AddRef(CONTAINING_RECORD(iface, object, field)->Outer); \
} \
static ULONG WINAPI prefix##_Release(type *iface) \
{ \
    return IUnknown_Release(CONTAINING_RECORD(iface, object, field)->Outer); \
}

DELEGATE(Init, SOURCE, Init, IDBInitialize)
DELEGATE(Props, SOURCE, Props, IDBProperties)
DELEGATE(Create, SOURCE, Create, IDBCreateSession)
DELEGATE(Persist, SOURCE, Persist, IPersist)
DELEGATE(GetSource, SESSION, GetSource, IGetDataSource)
DELEGATE(Open, SESSION, Open, IOpenRowset)
DELEGATE(SessionProps, SESSION, Props, ISessionProperties)

static HRESULT WINAPI Init_Initialize(IDBInitialize *iface)
{
    SOURCE *Source = CONTAINING_RECORD(iface, SOURCE, Init);

    Attempts++;
    if (V_VT(&Source->Values[0]) == VT_BSTR && !wcscmp(V_BSTR(&Source->Values[0]), L"fail"))
        return DB_SEC_E_AUTH_FAILED;
    Source->Connected = TRUE;
    Connected++;
    return S_OK;
}

static HRESULT WINAPI Init_Uninitialize(IDBInitialize *iface)
{
    SOURCE *Source = CONTAINING_RECORD(iface, SOURCE, Init);

    if (Source->Connected)
        Connected--;
    Source->Connected = FALSE;
    return S_OK;
}

static VARIANT *FindValue(SOURCE *Source, const GUID *Set, DBPROPID Id)
{
    ULONG i;

    for (i = 0; Source && IsEqualGUID(Set, &SetInit) && i < ARRAYSIZE(Definitions); i++)
    {
        if (Definitions[i].Id == Id)
            return &Source->Values[i];
    }
    return NULL;
}

static HRESULT GetStatus(ULONG Total, ULONG Failed)
{
    return !Failed ? S_OK : Failed == Total ? DB_E_ERRORSOCCURRED : DB_S_ERRORSOCCURRED;
}

static HRESULT GetValues(SOURCE *Source, ULONG Count, const DBPROPIDSET *Sets, ULONG *OutCount, DBPROPSET **Out)
{
    DBPROPIDSET Default = { NULL, 0, SetInit };
    ULONG i, j, Total = 0, Failed = 0;

    if (!Count)
    {
        Count = 1;
        Sets = &Default;
    }
    *OutCount = Count;
    *Out = CoTaskMemAlloc(Count * sizeof(**Out));
    for (i = 0; i < Count; i++)
    {
        BOOL All = !Sets[i].cPropertyIDs && IsEqualGUID(&Sets[i].guidPropertySet, &SetInit);
        DBPROPSET *Set = &(*Out)[i];

        Set->guidPropertySet = Sets[i].guidPropertySet;
        Set->cProperties = All ? ARRAYSIZE(Definitions) : Sets[i].cPropertyIDs;
        Set->rgProperties = CoTaskMemAlloc((Set->cProperties + 1) * sizeof(DBPROP));
        ZeroMemory(Set->rgProperties, (Set->cProperties + 1) * sizeof(DBPROP));
        for (j = 0; j < Set->cProperties; j++)
        {
            DBPROP *Prop = &Set->rgProperties[j];
            VARIANT *Value;

            Total++;
            Prop->dwPropertyID = All ? Definitions[j].Id : Sets[i].rgPropertyIDs[j];
            Value = FindValue(Source, &Set->guidPropertySet, Prop->dwPropertyID);
            if (Value)
            {
                VariantCopy(&Prop->vValue, Value);
            }
            else if (IsEqualGUID(&Set->guidPropertySet, &SetInfo) && Prop->dwPropertyID == DBPROP_PROVIDEROLEDBVER)
            {
                V_VT(&Prop->vValue) = VT_BSTR;
                V_BSTR(&Prop->vValue) = SysAllocString(L"02.70");
            }
            else
            {
                Prop->dwStatus = DBPROPSTATUS_NOTSUPPORTED;
                Failed++;
            }
        }
    }
    return GetStatus(Total, Failed);
}

static HRESULT SetValues(SOURCE *Source, ULONG Count, DBPROPSET *Sets)
{
    ULONG i, j, Total = 0, Failed = 0;

    for (i = 0; i < Count; i++)
    {
        for (j = 0; j < Sets[i].cProperties; j++)
        {
            DBPROP *Prop = &Sets[i].rgProperties[j];
            VARIANT *Value = FindValue(Source, &Sets[i].guidPropertySet, Prop->dwPropertyID);

            Total++;
            Prop->dwStatus = Value ? DBPROPSTATUS_OK : DBPROPSTATUS_NOTSUPPORTED;
            if (Value)
                VariantCopy(Value, &Prop->vValue);
            else
                Failed++;
        }
    }
    return GetStatus(Total, Failed);
}

static HRESULT WINAPI Props_GetProperties(IDBProperties *iface, ULONG Count, const DBPROPIDSET Sets[],
                                          ULONG *OutCount, DBPROPSET **Out)
{
    return GetValues(CONTAINING_RECORD(iface, SOURCE, Props), Count, Sets, OutCount, Out);
}

static HRESULT WINAPI Props_GetPropertyInfo(IDBProperties *iface, ULONG Count, const DBPROPIDSET Sets[],
                                            ULONG *OutCount, DBPROPINFOSET **Out, OLECHAR **Names)
{
    WCHAR *Name = CoTaskMemAlloc(ARRAYSIZE(Definitions) * 32 * sizeof(WCHAR));
    DBPROPINFO *Info = CoTaskMemAlloc(ARRAYSIZE(Definitions) * sizeof(*Info));
    ULONG i;

    ZeroMemory(Info, ARRAYSIZE(Definitions) * sizeof(*Info));
    if (Names)
        *Names = Name;
    for (i = 0; i < ARRAYSIZE(Definitions); i++)
    {
        Info[i].pwszDescription = wcscpy(Name, Definitions[i].Name);
        Name += wcslen(Name) + 1;
        Info[i].dwPropertyID = Definitions[i].Id;
        Info[i].vtType = Definitions[i].Type;
        Info[i].dwFlags = DBPROPFLAGS_DBINIT | DBPROPFLAGS_READ | DBPROPFLAGS_WRITE;
    }
    *OutCount = 1;
    *Out = CoTaskMemAlloc(sizeof(**Out));
    (*Out)->guidPropertySet = SetInit;
    (*Out)->cPropertyInfos = ARRAYSIZE(Definitions);
    (*Out)->rgPropertyInfos = Info;
    return S_OK;
}

static HRESULT WINAPI Props_SetProperties(IDBProperties *iface, ULONG Count, DBPROPSET Sets[])
{
    return SetValues(CONTAINING_RECORD(iface, SOURCE, Props), Count, Sets);
}

static HRESULT WINAPI Persist_GetClassID(IPersist *iface, CLSID *Clsid)
{
    *Clsid = ClsidPool;
    return S_OK;
}

static HRESULT WINAPI GetSource_GetDataSource(IGetDataSource *iface, REFIID Iid, IUnknown **Out)
{
    return IUnknown_QueryInterface(CONTAINING_RECORD(iface, SESSION, GetSource)->Source->Outer, Iid, (void **)Out);
}

static HRESULT WINAPI Open_OpenRowset(IOpenRowset *iface, IUnknown *Outer, DBID *Table, DBID *Index, REFIID Iid,
                                      ULONG Count, DBPROPSET Sets[], IUnknown **Out)
{
    return DB_E_NOTABLE;
}

static HRESULT WINAPI SessionProps_GetProperties(ISessionProperties *iface, ULONG Count, const DBPROPIDSET Sets[],
                                                 ULONG *OutCount, DBPROPSET **Out)
{
    return GetValues(NULL, Count, Sets, OutCount, Out);
}

static HRESULT WINAPI SessionProps_SetProperties(ISessionProperties *iface, ULONG Count, DBPROPSET Sets[])
{
    return SetValues(NULL, Count, Sets);
}

static const IGetDataSourceVtbl GetSourceVtbl =
    { GetSource_QueryInterface, GetSource_AddRef, GetSource_Release, GetSource_GetDataSource };
static const IOpenRowsetVtbl OpenVtbl = { Open_QueryInterface, Open_AddRef, Open_Release, Open_OpenRowset };
static const ISessionPropertiesVtbl SessionPropsVtbl =
    { SessionProps_QueryInterface, SessionProps_AddRef, SessionProps_Release, SessionProps_GetProperties,
      SessionProps_SetProperties };

static HRESULT WINAPI SessionInner_QueryInterface(IUnknown *iface, REFIID Iid, void **Out)
{
    SESSION *Session = CONTAINING_RECORD(iface, SESSION, Inner);

    if (IsEqualIID(Iid, &IID_IUnknown))
        *Out = &Session->Inner;
    else if (IsEqualIID(Iid, &IID_IGetDataSource))
        *Out = &Session->GetSource;
    else if (IsEqualIID(Iid, &IID_IOpenRowset))
        *Out = &Session->Open;
    else if (IsEqualIID(Iid, &IID_ISessionProperties))
        *Out = &Session->Props;
    else
    {
        *Out = NULL;
        return E_NOINTERFACE;
    }
    IUnknown_AddRef((IUnknown *)*Out);
    return S_OK;
}

static ULONG WINAPI SessionInner_AddRef(IUnknown *iface)
{
    return InterlockedIncrement(&CONTAINING_RECORD(iface, SESSION, Inner)->References);
}

static ULONG WINAPI SessionInner_Release(IUnknown *iface)
{
    SESSION *Session = CONTAINING_RECORD(iface, SESSION, Inner);
    LONG Count = InterlockedDecrement(&Session->References);

    if (!Count)
    {
        IUnknown_Release(&Session->Source->Inner);
        CoTaskMemFree(Session);
    }
    return Count;
}

static const IUnknownVtbl SessionInnerVtbl =
    { SessionInner_QueryInterface, SessionInner_AddRef, SessionInner_Release };

static HRESULT WINAPI Create_CreateSession(IDBCreateSession *iface, IUnknown *Outer, REFIID Iid, IUnknown **Out)
{
    SOURCE *Source = CONTAINING_RECORD(iface, SOURCE, Create);
    SESSION *Session;
    HRESULT Status;

    *Out = NULL;
    if (!Source->Connected)
        return E_UNEXPECTED;
    Session = CoTaskMemAlloc(sizeof(*Session));
    Session->GetSource.lpVtbl = &GetSourceVtbl;
    Session->Open.lpVtbl = &OpenVtbl;
    Session->Props.lpVtbl = &SessionPropsVtbl;
    Session->Inner.lpVtbl = &SessionInnerVtbl;
    Session->Outer = Outer ? Outer : &Session->Inner;
    Session->References = 1;
    Session->Source = Source;
    IUnknown_AddRef(&Source->Inner);
    Status = IUnknown_QueryInterface(&Session->Inner, Iid, (void **)Out);
    IUnknown_Release(&Session->Inner);
    return Status;
}

static const IDBInitializeVtbl InitVtbl =
    { Init_QueryInterface, Init_AddRef, Init_Release, Init_Initialize, Init_Uninitialize };
static const IDBPropertiesVtbl PropsVtbl =
    { Props_QueryInterface, Props_AddRef, Props_Release, Props_GetProperties, Props_GetPropertyInfo,
      Props_SetProperties };
static const IDBCreateSessionVtbl CreateVtbl =
    { Create_QueryInterface, Create_AddRef, Create_Release, Create_CreateSession };
static const IPersistVtbl PersistVtbl = { Persist_QueryInterface, Persist_AddRef, Persist_Release, Persist_GetClassID };

static HRESULT WINAPI Inner_QueryInterface(IUnknown *iface, REFIID Iid, void **Out)
{
    SOURCE *Source = CONTAINING_RECORD(iface, SOURCE, Inner);

    if (IsEqualIID(Iid, &IID_IUnknown))
        *Out = &Source->Inner;
    else if (IsEqualIID(Iid, &IID_IDBInitialize))
        *Out = &Source->Init;
    else if (IsEqualIID(Iid, &IID_IDBProperties))
        *Out = &Source->Props;
    else if (IsEqualIID(Iid, &IID_IDBCreateSession))
        *Out = &Source->Create;
    else if (IsEqualIID(Iid, &IID_IPersist))
        *Out = &Source->Persist;
    else
    {
        *Out = NULL;
        return E_NOINTERFACE;
    }
    IUnknown_AddRef((IUnknown *)*Out);
    return S_OK;
}

static ULONG WINAPI Inner_AddRef(IUnknown *iface)
{
    return InterlockedIncrement(&CONTAINING_RECORD(iface, SOURCE, Inner)->References);
}

static ULONG WINAPI Inner_Release(IUnknown *iface)
{
    SOURCE *Source = CONTAINING_RECORD(iface, SOURCE, Inner);
    LONG Count = InterlockedDecrement(&Source->References);
    ULONG i;

    if (!Count)
    {
        if (Source->Connected)
            Connected--;
        for (i = 0; i < ARRAYSIZE(Source->Values); i++)
            VariantClear(&Source->Values[i]);
        CoTaskMemFree(Source);
    }
    return Count;
}

static const IUnknownVtbl InnerVtbl = { Inner_QueryInterface, Inner_AddRef, Inner_Release };

static HRESULT WINAPI Factory_QueryInterface(IClassFactory *iface, REFIID Iid, void **Out)
{
    BOOL Known = IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IClassFactory);

    *Out = Known ? iface : NULL;
    return Known ? S_OK : E_NOINTERFACE;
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
    SOURCE *Source = CoTaskMemAlloc(sizeof(*Source));
    HRESULT Status;

    ZeroMemory(Source, sizeof(*Source));
    Source->Init.lpVtbl = &InitVtbl;
    Source->Props.lpVtbl = &PropsVtbl;
    Source->Create.lpVtbl = &CreateVtbl;
    Source->Persist.lpVtbl = &PersistVtbl;
    Source->Inner.lpVtbl = &InnerVtbl;
    Source->Outer = Outer ? Outer : &Source->Inner;
    Source->References = 1;
    Status = IUnknown_QueryInterface(&Source->Inner, Iid, Out);
    IUnknown_Release(&Source->Inner);
    return Status;
}

static HRESULT WINAPI Factory_LockServer(IClassFactory *iface, BOOL Lock)
{
    return S_OK;
}

static const IClassFactoryVtbl FactoryVtbl =
    { Factory_QueryInterface, Factory_AddRef, Factory_Release, Factory_CreateInstance, Factory_LockServer };
static IClassFactory Factory = { &FactoryVtbl };

static BOOL WriteValue(const WCHAR *Key, const WCHAR *Name, const WCHAR *Value)
{
    WCHAR Path[256];

    _snwprintf(Path, ARRAYSIZE(Path), L"Software\\Classes\\%s", Key);
    return !RegSetKeyValueW(HKEY_CURRENT_USER, Path, Name, REG_SZ, Value, (DWORD)(wcslen(Value) + 1) * sizeof(WCHAR));
}

static BOOL Register(void)
{
    DWORD Services = 0xffffffff;
    HRESULT Status;

    Status = CoRegisterClassObject(&ClsidPool, (IUnknown *)&Factory, CLSCTX_INPROC_SERVER, REGCLS_MULTIPLEUSE, &Cookie);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    return Status == S_OK &&
           WriteValue(POOL_PROGID, NULL, PROVIDER_NAME) &&
           WriteValue(POOL_PROGID L"\\CLSID", NULL, POOL_CLSID) &&
           WriteValue(L"CLSID\\" POOL_CLSID, NULL, PROVIDER_CLASS) &&
           WriteValue(L"CLSID\\" POOL_CLSID L"\\ProgID", NULL, POOL_PROGID) &&
           WriteValue(L"CLSID\\" POOL_CLSID L"\\OLE DB Provider", NULL, PROVIDER_NAME) &&
           WriteValue(L"CLSID\\" POOL_CLSID L"\\InprocServer32", NULL, L"none.dll") &&
           WriteValue(L"CLSID\\" POOL_CLSID L"\\InprocServer32", L"ThreadingModel", L"Both") &&
           !RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\Classes\\CLSID\\" POOL_CLSID, L"OLEDB_SERVICES", REG_DWORD,
                            &Services, sizeof(Services));
}

static void Unregister(void)
{
    CoRevokeClassObject(Cookie);
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\" POOL_PROGID);
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\CLSID\\" POOL_CLSID);
}

static IDBInitialize *OpenSource(IDataInitialize *Data, const WCHAR *Text, HRESULT Expected)
{
    IDBInitialize *Source = NULL;
    HRESULT Status;

    Status = IDataInitialize_GetDataSource(Data, NULL, CLSCTX_INPROC_SERVER, Text, &IID_IDBInitialize,
                                           (IUnknown **)&Source);
    ok(Status == S_OK, "got 0x%08lx for %ls\n", Status, Text);
    if (Status != S_OK)
        return NULL;
    Status = IDBInitialize_Initialize(Source);
    ok(Status == Expected, "got 0x%08lx for %ls\n", Status, Text);
    return Source;
}

static void CheckReuse(IDataInitialize *Data, const WCHAR *Text, HRESULT Expected, BOOL Reused)
{
    LONG Before = Attempts;
    IDBInitialize *Source = OpenSource(Data, Text, Expected);

    if (!Source)
        return;
    ok(Attempts == Before + !Reused, "got %ld new connections for %ls\n", Attempts - Before, Text);
    IDBInitialize_Release(Source);
}

static void Test_Keys(IDataInitialize *Data)
{
    CheckReuse(Data, BASE, S_OK, FALSE);
    CheckReuse(Data, BASE, S_OK, TRUE);
    CheckReuse(Data, BASE L"x", S_OK, FALSE);
    CheckReuse(Data, P L"Data Source=b;User ID=u;Password=p", S_OK, FALSE);
    CheckReuse(Data, P L"Password=p;User ID=u;Data Source=a", S_OK, TRUE);
    CheckReuse(Data, BASE L";Connect Timeout=9", S_OK, FALSE);
    CheckReuse(Data, BASE L";Connect Timeout=9", S_OK, TRUE);
    CheckReuse(Data, BASE L";OLE DB Services=-2", S_OK, FALSE);
    CheckReuse(Data, BASE L";OLE DB Services=-2", S_OK, FALSE);
    CheckReuse(Data, BASE, S_OK, TRUE);
    CheckReuse(Data, P L"Data Source=fail", DB_SEC_E_AUTH_FAILED, FALSE);
    CheckReuse(Data, P L"Data Source=fail", DB_SEC_E_AUTH_FAILED, FALSE);
}

static void Test_Simultaneous(IDataInitialize *Data)
{
    static const WCHAR Text[] = P L"Data Source=two";
    IDBInitialize *Sources[2];
    LONG Before = Attempts;
    ULONG i, j;

    for (i = 0; i < 2; i++)
    {
        for (j = 0; j < 2; j++)
            Sources[j] = OpenSource(Data, Text, S_OK);
        ok(Attempts == Before + 2, "got %ld\n", Attempts - Before);
        for (j = 0; j < 2; j++)
        {
            if (Sources[j])
                IDBInitialize_Release(Sources[j]);
        }
    }
}

static void Test_Uninitialize(IDataInitialize *Data)
{
    static const WCHAR Text[] = P L"Data Source=uninitialized";
    IDBInitialize *Source = OpenSource(Data, Text, S_OK);
    LONG Before = Connected;
    HRESULT Status;

    if (!Source)
        return;
    Status = IDBInitialize_Uninitialize(Source);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    ok(Connected == Before - 1, "got %ld\n", Connected - Before);
    IDBInitialize_Release(Source);
    CheckReuse(Data, Text, S_OK, FALSE);
}

static void Test_ExposedInterface(IDataInitialize *Data)
{
    static const WCHAR Text[] = P L"Data Source=exposed";
    IDBInitialize *Source = NULL;
    IDBCreateSession *Create = NULL;
    HRESULT Status;

    Status = IDataInitialize_GetDataSource(Data, NULL, CLSCTX_INPROC_SERVER, Text, &IID_IDBInitialize,
                                           (IUnknown **)&Source);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status != S_OK)
        return;
    Status = IDBInitialize_QueryInterface(Source, &IID_IDBCreateSession, (void **)&Create);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Create)
        IDBCreateSession_Release(Create);
    Status = IDBInitialize_Initialize(Source);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    IDBInitialize_Release(Source);
    CheckReuse(Data, Text, S_OK, FALSE);
}

static void Test_Session(IDataInitialize *Data)
{
    static const WCHAR Text[] = P L"Data Source=session";
    IDBInitialize *Source = OpenSource(Data, Text, S_OK);
    IDBCreateSession *Create = NULL;
    IUnknown *Session = NULL;
    HRESULT Status;

    if (!Source)
        return;
    Status = IDBInitialize_QueryInterface(Source, &IID_IDBCreateSession, (void **)&Create);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Create)
    {
        Status = IDBCreateSession_CreateSession(Create, NULL, &IID_IOpenRowset, &Session);
        ok(Status == S_OK, "got 0x%08lx\n", Status);
        IDBCreateSession_Release(Create);
    }
    IDBInitialize_Release(Source);
    CheckReuse(Data, Text, S_OK, FALSE);
    if (Session)
        IUnknown_Release(Session);
}

static void Test_ChangedProperty(IDataInitialize *Data)
{
    static const WCHAR Text[] = P L"Data Source=changed";
    IDBInitialize *Source = OpenSource(Data, Text, S_OK);
    DBPROP Property = { DBPROP_INIT_TIMEOUT };
    DBPROPSET Set = { &Property, 1, SetInit };
    IDBProperties *Properties;
    HRESULT Status;

    if (!Source)
        return;
    V_VT(&Property.vValue) = VT_I4;
    V_I4(&Property.vValue) = 3;
    Status = IDBInitialize_QueryInterface(Source, &IID_IDBProperties, (void **)&Properties);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status == S_OK)
    {
        Status = IDBProperties_SetProperties(Properties, 1, &Set);
        ok(Status == S_OK, "got 0x%08lx\n", Status);
        IDBProperties_Release(Properties);
    }
    IDBInitialize_Release(Source);
    CheckReuse(Data, Text, S_OK, TRUE);
}

static void Test_ZeroTimeout(IDataInitialize *Data)
{
    static const WCHAR Text[] = P L"Data Source=timeout";
    DWORD Timeout = 0;
    LSTATUS Error;

    Error = RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\Classes\\CLSID\\" POOL_CLSID, L"SPTimeout", REG_DWORD,
                            &Timeout, sizeof(Timeout));
    ok(!Error, "got %ld\n", Error);
    CheckReuse(Data, Text, S_OK, FALSE);
    CheckReuse(Data, Text, S_OK, TRUE);
}

START_TEST(Pool)
{
    IDataInitialize *Data;
    HRESULT Status;

    CoInitialize(NULL);
    if (Register())
    {
        Status = CoCreateInstance(&CLSID_MSDAINITIALIZE, NULL, CLSCTX_INPROC_SERVER, &IID_IDataInitialize,
                                  (void **)&Data);
        ok(Status == S_OK, "got 0x%08lx\n", Status);
        if (Status == S_OK)
        {
            Test_Keys(Data);
            ok(Connected == 4, "got %ld\n", Connected);
            Test_Simultaneous(Data);
            Test_Uninitialize(Data);
            Test_ExposedInterface(Data);
            Test_Session(Data);
            Test_ChangedProperty(Data);
            Test_ZeroTimeout(Data);
            IDataInitialize_Release(Data);
            ok(!Connected, "got %ld\n", Connected);
        }
    }
    else
    {
        skip("The test provider cannot be registered\n");
    }
    Unregister();
    CoUninitialize();
}
