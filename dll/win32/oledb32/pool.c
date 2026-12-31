/*
 * PROJECT:     LiberNT OLE DB core components
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Data source service object and connection pooling
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS

#include "windef.h"
#include "winbase.h"
#include "winreg.h"
#include "winnls.h"
#include "ole2.h"
#include "msdasc.h"
#include "oledberr.h"
#include "oledb_private.h"
#include "resource.h"

#include "wine/debug.h"
#include "wine/list.h"

WINE_DEFAULT_DEBUG_CHANNEL(oledb);

#define DEFAULT_POOL_TIMEOUT 60
#define MAXIMUM_POOL_TIMEOUT (24 * 60 * 60)
#define POOL_TIMER_PERIOD 5000

typedef struct SERVICE_SOURCE SERVICE_SOURCE;
typedef struct SESSION SESSION;

typedef struct
{
    GUID Set;
    DBPROPID Id;
    VARIANT Value;
} RECORDED_PROPERTY;

typedef struct
{
    IUnknown IUnknown_iface;
    SERVICE_SOURCE *Owner;
    IUnknown *Inner;
    IDBInitialize *Initialize;
    IDBProperties *Properties;
    struct list Entry;
    ULONGLONG Expiry;
    DWORD Timeout;
    CLSID Clsid;
    DWORD Context;
    LUID User;
    BOOL Orphaned;
    SESSION *Session;
    LONG SessionReferences;
    ULONG InnerReferences;
    ULONG Count;
    RECORDED_PROPERTY *Recorded;
} PROVIDER;

struct SESSION
{
    IUnknown IUnknown_inner;
    LONG References;
    IUnknown *Inner;
    SERVICE_SOURCE *Source;
    BOOL Kept;
    BOOL Used;
    BOOL Changed;
};

struct SERVICE_SOURCE
{
    IDBInitialize IDBInitialize_iface;
    IDBProperties IDBProperties_iface;
    IPersist IPersist_iface;
    IDBCreateSession IDBCreateSession_iface;
    IDBAsynchStatus IDBAsynchStatus_iface;
    IDBDataSourceAdmin IDBDataSourceAdmin_iface;
    IUnknown *Marshaler;
    LONG References;
    PROVIDER *Provider;
    PROVIDER *Replaced;
    LONG Initializing;
    DWORD SessionThread;
    LONG SessionReferences;
    VARIANT Services;
    VARIANT Persist;
    BOOL Exposed;
    BOOL Initialized;
    BOOL Poolable;
    BOOL Unrecorded;
};

static CRITICAL_SECTION PoolLock;
static CRITICAL_SECTION_DEBUG PoolLockDebug =
{
    0, 0, &PoolLock,
    { &PoolLockDebug.ProcessLocksList, &PoolLockDebug.ProcessLocksList },
    0, 0, { (DWORD_PTR)(__FILE__ ": PoolLock") }
};
static CRITICAL_SECTION PoolLock = { &PoolLockDebug, -1, 0, 0, 0, 0 };

static struct list Pool = LIST_INIT(Pool);
static ULONG PoolReferences;
static HANDLE PoolTimer;

static inline PROVIDER *ProviderFromUnknown(IUnknown *iface)
{
    return CONTAINING_RECORD(iface, PROVIDER, IUnknown_iface);
}

static HRESULT WINAPI Provider_QueryInterface(IUnknown *iface, REFIID riid, void **obj)
{
    PROVIDER *Provider = ProviderFromUnknown(iface);

    if (Provider->Owner)
        return IDBInitialize_QueryInterface(&Provider->Owner->IDBInitialize_iface, riid, obj);
    if (Provider->Orphaned && !IsEqualIID(riid, &IID_IUnknown))
        return IUnknown_QueryInterface(Provider->Inner, riid, obj);
    *obj = NULL;
    if (!IsEqualIID(riid, &IID_IUnknown))
        return E_NOINTERFACE;
    *obj = iface;
    IUnknown_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI Provider_AddRef(IUnknown *iface)
{
    PROVIDER *Provider = ProviderFromUnknown(iface);

    if (Provider->Owner)
        return IDBInitialize_AddRef(&Provider->Owner->IDBInitialize_iface);
    return Provider->Orphaned ? IUnknown_AddRef(Provider->Inner) : 2;
}

static ULONG WINAPI Provider_Release(IUnknown *iface)
{
    PROVIDER *Provider = ProviderFromUnknown(iface);
    ULONG References;

    if (Provider->Owner)
        return IDBInitialize_Release(&Provider->Owner->IDBInitialize_iface);
    if (!Provider->Orphaned)
        return 1;
    References = IUnknown_Release(Provider->Inner);
    if (!References)
        free(Provider);
    return References;
}

static const IUnknownVtbl ProviderVtbl =
{
    Provider_QueryInterface,
    Provider_AddRef,
    Provider_Release
};

static ULONG CountReferences(PROVIDER *Provider)
{
    IUnknown_AddRef(Provider->Inner);
    return IUnknown_Release(Provider->Inner);
}

static BOOL IsShared(PROVIDER *Provider)
{
    return CountReferences(Provider) > 1 + Provider->InnerReferences;
}

static void DestroySession(SESSION *Session)
{
    Session->References = 1;
    if (Session->Inner)
        IUnknown_Release(Session->Inner);
    free(Session);
}

static void DropKeptSession(PROVIDER *Provider)
{
    SESSION *Session;
    BOOL Used = FALSE;

    EnterCriticalSection(&PoolLock);
    Session = Provider->Session;
    Provider->Session = NULL;
    Provider->SessionReferences = 0;
    Provider->InnerReferences = 0;
    if (Session)
    {
        Session->Kept = FALSE;
        Used = Session->Used;
    }
    LeaveCriticalSection(&PoolLock);
    if (Session && !Used)
        DestroySession(Session);
}

static void ClearRecordedValue(VARIANT *Value)
{
    if (V_VT(Value) == VT_BSTR && V_BSTR(Value))
        SecureZeroMemory(V_BSTR(Value), SysStringByteLen(V_BSTR(Value)));
    VariantClear(Value);
}

static void DestroyProvider(PROVIDER *Provider)
{
    ULONG i;

    Provider->Owner = NULL;
    DropKeptSession(Provider);
    for (i = 0; i < Provider->Count; i++)
        ClearRecordedValue(&Provider->Recorded[i].Value);
    free(Provider->Recorded);
    Provider->Recorded = NULL;
    Provider->Count = 0;
    if (Provider->Inner)
    {
        Provider->Orphaned = IsShared(Provider);
        IUnknown_Release(Provider->Inner);
        if (Provider->Orphaned)
        {
            WARN("%p is still used\n", Provider);
            return;
        }
    }
    free(Provider);
}

static HRESULT CreateProvider(REFCLSID Clsid, DWORD Context, PROVIDER **Result)
{
    PROVIDER *Provider = calloc(1, sizeof(*Provider));
    HRESULT Status;

    if (!Provider)
        return E_OUTOFMEMORY;
    Provider->IUnknown_iface.lpVtbl = &ProviderVtbl;
    Provider->Clsid = *Clsid;
    Provider->Context = Context;

    Status = CoCreateInstance(Clsid, &Provider->IUnknown_iface, Context, &IID_IUnknown, (void **)&Provider->Inner);
    if (SUCCEEDED(Status))
        Status = IUnknown_QueryInterface(Provider->Inner, &IID_IDBInitialize, (void **)&Provider->Initialize);
    if (SUCCEEDED(Status))
        Status = IUnknown_QueryInterface(Provider->Inner, &IID_IDBProperties, (void **)&Provider->Properties);
    if (FAILED(Status))
    {
        DestroyProvider(Provider);
        return Status;
    }
    *Result = Provider;
    return S_OK;
}

static BOOL GetUser(LUID *User)
{
    TOKEN_STATISTICS Statistics;
    DWORD Length;
    HANDLE Token;
    BOOL Success;

    if (!OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &Token) &&
        (GetLastError() != ERROR_NO_TOKEN || !OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token)))
    {
        return FALSE;
    }
    Success = GetTokenInformation(Token, TokenStatistics, &Statistics, sizeof(Statistics), &Length);
    CloseHandle(Token);
    if (Success)
        *User = Statistics.AuthenticationId;
    return Success;
}

static const RECORDED_PROPERTY *FindRecorded(const PROVIDER *Provider, REFGUID Set, DBPROPID Id)
{
    ULONG i;

    for (i = 0; i < Provider->Count; i++)
    {
        if (Provider->Recorded[i].Id == Id && IsEqualGUID(&Provider->Recorded[i].Set, Set))
            return &Provider->Recorded[i];
    }
    return NULL;
}

static BOOL SameProperties(const PROVIDER *First, const PROVIDER *Second)
{
    const RECORDED_PROPERTY *Other;
    ULONG i;

    if (First->Count != Second->Count)
        return FALSE;
    for (i = 0; i < First->Count; i++)
    {
        Other = FindRecorded(Second, &First->Recorded[i].Set, First->Recorded[i].Id);
        if (!Other || !same_property_value(&First->Recorded[i].Value, &Other->Value))
            return FALSE;
    }
    return TRUE;
}

static BOOL RecordProperty(PROVIDER *Provider, REFGUID Set, const DBPROP *Property)
{
    RECORDED_PROPERTY *Recorded;
    BOOL Success = FALSE;

    EnterCriticalSection(&PoolLock);
    Recorded = (RECORDED_PROPERTY *)FindRecorded(Provider, Set, Property->dwPropertyID);
    if (!Recorded)
    {
        Recorded = realloc(Provider->Recorded, (Provider->Count + 1) * sizeof(*Recorded));
        if (!Recorded)
            goto Done;
        Provider->Recorded = Recorded;
        Recorded += Provider->Count++;
        Recorded->Set = *Set;
        Recorded->Id = Property->dwPropertyID;
        VariantInit(&Recorded->Value);
    }
    ClearRecordedValue(&Recorded->Value);
    Success = SUCCEEDED(VariantCopy(&Recorded->Value, (VARIANT *)&Property->vValue));

Done:
    LeaveCriticalSection(&PoolLock);
    return Success;
}

static BOOL GetInteger(IDBProperties *Properties, REFGUID Set, DBPROPID Id, LONG *Value)
{
    DBPROPIDSET Request;
    DBPROPSET *Sets = NULL;
    BOOL Success = FALSE;
    ULONG Count = 0;
    HRESULT Status;

    Request.guidPropertySet = *Set;
    Request.cPropertyIDs = 1;
    Request.rgPropertyIDs = &Id;
    Status = IDBProperties_GetProperties(Properties, 1, &Request, &Count, &Sets);
    if (SUCCEEDED(Status) && Count == 1 && Sets->cProperties == 1 &&
        Sets->rgProperties->dwStatus == DBPROPSTATUS_OK && V_VT(&Sets->rgProperties->vValue) == VT_I4)
    {
        *Value = V_I4(&Sets->rgProperties->vValue);
        Success = TRUE;
    }
    if (SUCCEEDED(Status) || Status == DB_E_ERRORSOCCURRED)
        free_property_sets(Count, Sets);
    return Success;
}

static BOOL IsUsable(PROVIDER *Provider)
{
    DBPROP Property = { DBPROP_RESETDATASOURCE, DBPROPOPTIONS_REQUIRED };
    DBPROPSET Set;
    HRESULT Status;
    LONG Value;

    Set.rgProperties = &Property;
    Set.cProperties = 1;
    Set.guidPropertySet = DBPROPSET_DATASOURCE;
    V_VT(&Property.vValue) = VT_I4;
    V_I4(&Property.vValue) = DBPROPVAL_RD_RESETALL;
    Status = IDBProperties_SetProperties(Provider->Properties, 1, &Set);
    if (FAILED(Status) && (Status != DB_E_ERRORSOCCURRED || Property.dwStatus != DBPROPSTATUS_NOTSUPPORTED))
        return FALSE;
    if (Status != S_OK)
        DropKeptSession(Provider);

    return !GetInteger(Provider->Properties, &DBPROPSET_DATASOURCEINFO, DBPROP_CONNECTIONSTATUS, &Value) ||
           Value == DBPROPVAL_CS_INITIALIZED;
}

static void DestroyProviders(struct list *Providers)
{
    struct list *Entry;

    while ((Entry = list_head(Providers)))
    {
        list_remove(Entry);
        DestroyProvider(LIST_ENTRY(Entry, PROVIDER, Entry));
    }
}

static void CALLBACK PoolTimerCallback(void *Context, BOOLEAN Fired)
{
    struct list Expired = LIST_INIT(Expired);
    PROVIDER *Provider, *Next;
    HANDLE Timer = NULL;
    BOOL Initialized;

    Initialized = SUCCEEDED(CoInitializeEx(NULL, COINIT_MULTITHREADED));

    EnterCriticalSection(&PoolLock);
    LIST_FOR_EACH_ENTRY_SAFE(Provider, Next, &Pool, PROVIDER, Entry)
    {
        if (Provider->Expiry > GetTickCount64())
            continue;
        list_remove(&Provider->Entry);
        list_add_tail(&Expired, &Provider->Entry);
    }
    if (list_empty(&Pool))
    {
        Timer = PoolTimer;
        PoolTimer = NULL;
    }
    LeaveCriticalSection(&PoolLock);
    if (Timer)
        DeleteTimerQueueTimer(NULL, Timer, NULL);
    DestroyProviders(&Expired);

    if (Initialized)
        CoUninitialize();
}

void add_pool_reference(void)
{
    EnterCriticalSection(&PoolLock);
    PoolReferences++;
    LeaveCriticalSection(&PoolLock);
}

void release_pool_reference(void)
{
    struct list Providers = LIST_INIT(Providers);
    HANDLE Timer = NULL;

    EnterCriticalSection(&PoolLock);
    if (!--PoolReferences)
    {
        list_move_tail(&Providers, &Pool);
        Timer = PoolTimer;
        PoolTimer = NULL;
    }
    LeaveCriticalSection(&PoolLock);

    if (Timer)
        DeleteTimerQueueTimer(NULL, Timer, NULL);
    DestroyProviders(&Providers);
}

static DWORD GetPoolTimeout(REFCLSID Clsid)
{
    WCHAR Path[64] = L"CLSID\\";
    DWORD Timeout, Size = sizeof(Timeout);

    StringFromGUID2(Clsid, Path + 6, ARRAY_SIZE(Path) - 6);
    if (RegGetValueW(HKEY_CLASSES_ROOT, Path, L"SPTimeout", RRF_RT_REG_DWORD, NULL, &Timeout, &Size) || !Timeout)
        Timeout = DEFAULT_POOL_TIMEOUT;
    return min(Timeout, MAXIMUM_POOL_TIMEOUT) * 1000;
}

static PROVIDER *TakeFromPool(const PROVIDER *Model)
{
    PROVIDER *Provider, *Found;

    for (;;)
    {
        Found = NULL;
        EnterCriticalSection(&PoolLock);
        LIST_FOR_EACH_ENTRY(Provider, &Pool, PROVIDER, Entry)
        {
            if (IsEqualCLSID(&Provider->Clsid, &Model->Clsid) && Provider->Context == Model->Context &&
                !memcmp(&Provider->User, &Model->User, sizeof(LUID)) && Provider->Expiry > GetTickCount64() &&
                SameProperties(Provider, Model))
            {
                Found = Provider;
                list_remove(&Found->Entry);
                break;
            }
        }
        LeaveCriticalSection(&PoolLock);

        if (!Found || IsUsable(Found))
            return Found;
        DestroyProvider(Found);
    }
}

static BOOL ReturnToPool(PROVIDER *Provider)
{
    HMODULE Module;
    BOOL Added;

    if (!Provider->Timeout || IsShared(Provider))
        return FALSE;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                            (LPCWSTR)PoolTimerCallback, &Module))
    {
        return FALSE;
    }
    Provider->Owner = NULL;
    Provider->Expiry = GetTickCount64() + Provider->Timeout;

    EnterCriticalSection(&PoolLock);
    if (!PoolTimer && !CreateTimerQueueTimer(&PoolTimer, NULL, PoolTimerCallback, NULL, POOL_TIMER_PERIOD,
                                             POOL_TIMER_PERIOD, WT_EXECUTELONGFUNCTION))
    {
        PoolTimer = NULL;
    }
    Added = PoolTimer != NULL;
    if (Added)
        list_add_head(&Pool, &Provider->Entry);
    LeaveCriticalSection(&PoolLock);
    return Added;
}

static inline SERVICE_SOURCE *SourceFromInitialize(IDBInitialize *iface)
{
    return CONTAINING_RECORD(iface, SERVICE_SOURCE, IDBInitialize_iface);
}

static inline SERVICE_SOURCE *SourceFromProperties(IDBProperties *iface)
{
    return CONTAINING_RECORD(iface, SERVICE_SOURCE, IDBProperties_iface);
}

static inline SERVICE_SOURCE *SourceFromPersist(IPersist *iface)
{
    return CONTAINING_RECORD(iface, SERVICE_SOURCE, IPersist_iface);
}

static inline SERVICE_SOURCE *SourceFromCreateSession(IDBCreateSession *iface)
{
    return CONTAINING_RECORD(iface, SERVICE_SOURCE, IDBCreateSession_iface);
}

static inline SERVICE_SOURCE *SourceFromAsynchStatus(IDBAsynchStatus *iface)
{
    return CONTAINING_RECORD(iface, SERVICE_SOURCE, IDBAsynchStatus_iface);
}

static inline SERVICE_SOURCE *SourceFromAdmin(IDBDataSourceAdmin *iface)
{
    return CONTAINING_RECORD(iface, SERVICE_SOURCE, IDBDataSourceAdmin_iface);
}

static BOOL IsFreeThreaded(const PROVIDER *Provider)
{
    WCHAR Path[80] = L"CLSID\\", Model[16];
    DWORD Size = sizeof(Model);
    LONG Value;

    if (GetInteger(Provider->Properties, &DBPROPSET_DATASOURCEINFO, DBPROP_DSOTHREADMODEL, &Value))
        return (Value & DBPROPVAL_RT_FREETHREAD) != 0;

    StringFromGUID2(&Provider->Clsid, Path + 6, 39);
    wcscat(Path, L"\\InprocServer32");
    return !RegGetValueW(HKEY_CLASSES_ROOT, Path, L"ThreadingModel", RRF_RT_REG_SZ, NULL, Model, &Size) &&
           (!_wcsicmp(Model, L"Both") || !_wcsicmp(Model, L"Free"));
}

static HRESULT WINAPI Source_QueryInterface(IDBInitialize *iface, REFIID riid, void **obj)
{
    SERVICE_SOURCE *Source = SourceFromInitialize(iface);
    IUnknown *Unknown;
    HRESULT Status;

    TRACE("(%p)->(%s, %p)\n", Source, debugstr_guid(riid), obj);

    if (!obj)
        return E_INVALIDARG;
    *obj = NULL;
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IDBInitialize))
        *obj = &Source->IDBInitialize_iface;
    else if (IsEqualIID(riid, &IID_IDBProperties))
        *obj = &Source->IDBProperties_iface;
    else if (IsEqualIID(riid, &IID_IPersist))
        *obj = &Source->IPersist_iface;
    else if (IsEqualIID(riid, &IID_IDBAsynchStatus))
        *obj = &Source->IDBAsynchStatus_iface;
    else if (IsEqualIID(riid, &IID_IDBDataSourceAdmin))
        *obj = &Source->IDBDataSourceAdmin_iface;
    else if (IsEqualIID(riid, &IID_IMarshal) && IsFreeThreaded(Source->Provider))
        return IUnknown_QueryInterface(Source->Marshaler, riid, obj);
    else if (IsEqualIID(riid, &IID_IDBCreateSession))
    {
        Status = IUnknown_QueryInterface(Source->Provider->Inner, riid, (void **)&Unknown);
        if (FAILED(Status))
            return Status;
        IUnknown_Release(Unknown);
        if (!Source->Initialized)
            Source->Exposed = TRUE;
        *obj = &Source->IDBCreateSession_iface;
    }

    if (*obj)
    {
        IDBInitialize_AddRef(iface);
        return S_OK;
    }

    Status = IUnknown_QueryInterface(Source->Provider->Inner, riid, obj);
    if (SUCCEEDED(Status) && !Source->Initialized && !IsEqualIID(riid, &IID_IMarshal) &&
        !IsEqualIID(riid, &IID_IServiceProvider))
    {
        Source->Exposed = TRUE;
    }
    return Status;
}

static ULONG WINAPI Source_AddRef(IDBInitialize *iface)
{
    SERVICE_SOURCE *Source = SourceFromInitialize(iface);
    ULONG References;

    EnterCriticalSection(&PoolLock);
    if (Source->SessionThread == GetCurrentThreadId())
        Source->SessionReferences++;
    References = ++Source->References - Source->Provider->SessionReferences;
    LeaveCriticalSection(&PoolLock);
    return References;
}

static ULONG WINAPI Source_Release(IDBInitialize *iface)
{
    SERVICE_SOURCE *Source = SourceFromInitialize(iface);
    ULONG References;

    EnterCriticalSection(&PoolLock);
    if (Source->SessionThread == GetCurrentThreadId())
        Source->SessionReferences--;
    References = --Source->References - Source->Provider->SessionReferences;
    LeaveCriticalSection(&PoolLock);
    if (!References)
    {
        if (!Source->Initialized || !Source->Poolable || !ReturnToPool(Source->Provider))
            DestroyProvider(Source->Provider);
        if (Source->Replaced)
            DestroyProvider(Source->Replaced);
        if (Source->Marshaler)
            IUnknown_Release(Source->Marshaler);
        VariantClear(&Source->Services);
        VariantClear(&Source->Persist);
        free(Source);
        release_pool_reference();
    }
    return References;
}

static inline SESSION *SessionFromUnknown(IUnknown *iface)
{
    return CONTAINING_RECORD(iface, SESSION, IUnknown_inner);
}

static BOOL ChangesSession(REFIID Iid)
{
    return IsEqualIID(Iid, &IID_ISessionProperties) || IsEqualIID(Iid, &IID_ITransaction) ||
           IsEqualIID(Iid, &IID_ITransactionLocal) || IsEqualIID(Iid, &IID_ITransactionJoin) ||
           IsEqualIID(Iid, &IID_ITransactionObject);
}

static HRESULT WINAPI Session_QueryInterface(IUnknown *iface, REFIID riid, void **obj)
{
    if (!obj)
        return E_INVALIDARG;
    *obj = NULL;
    if (!IsEqualIID(riid, &IID_IUnknown))
    {
        SESSION *Session = SessionFromUnknown(iface);

        if (!Session->Inner)
            return E_NOINTERFACE;
        if (Session->Used && ChangesSession(riid))
            Session->Changed = TRUE;
        return IUnknown_QueryInterface(Session->Inner, riid, obj);
    }
    *obj = iface;
    IUnknown_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI Session_AddRef(IUnknown *iface)
{
    SESSION *Session = SessionFromUnknown(iface);

    return InterlockedIncrement(&Session->References) + Session->Kept;
}

static ULONG WINAPI Session_Release(IUnknown *iface)
{
    SESSION *Session = SessionFromUnknown(iface);
    BOOL Kept = Session->Kept;
    ULONG References = InterlockedDecrement(&Session->References);
    SERVICE_SOURCE *Source;

    if (References)
        return References + Kept;

    EnterCriticalSection(&PoolLock);
    Source = Session->Source;
    Session->Source = NULL;
    Session->Used = FALSE;
    if (Source && Session->Kept && Session->Changed)
    {
        Source->Provider->Session = NULL;
        Source->Provider->SessionReferences = 0;
        Source->Provider->InnerReferences = 0;
        Session->Kept = FALSE;
    }
    Kept = Session->Kept;
    LeaveCriticalSection(&PoolLock);
    if (!Kept)
        DestroySession(Session);
    if (Source)
        IDBInitialize_Release(&Source->IDBInitialize_iface);
    return Kept;
}

static const IUnknownVtbl SessionVtbl =
{
    Session_QueryInterface,
    Session_AddRef,
    Session_Release
};

static HRESULT AllocateSession(SESSION **Result)
{
    SESSION *Session = calloc(1, sizeof(*Session));

    if (!Session)
        return E_OUTOFMEMORY;
    Session->IUnknown_inner.lpVtbl = &SessionVtbl;
    Session->References = 1;
    *Result = Session;
    return S_OK;
}

static HRESULT CreateSession(SERVICE_SOURCE *Source, IUnknown *Outer, SESSION **Result)
{
    IDBCreateSession *Creator;
    SESSION *Session;
    HRESULT Status;

    Status = IUnknown_QueryInterface(Source->Provider->Inner, &IID_IDBCreateSession, (void **)&Creator);
    if (FAILED(Status))
        return Status;
    Status = AllocateSession(&Session);
    if (SUCCEEDED(Status))
    {
        Status = IDBCreateSession_CreateSession(Creator, Outer ? Outer : &Session->IUnknown_inner, &IID_IUnknown,
                                                &Session->Inner);
        if (SUCCEEDED(Status) && !Session->Inner)
            Status = E_UNEXPECTED;
        if (SUCCEEDED(Status))
            *Result = Session;
        else
            DestroySession(Session);
    }
    IDBCreateSession_Release(Creator);
    return Status;
}

static void KeepSession(SERVICE_SOURCE *Source)
{
    PROVIDER *Provider = Source->Provider;
    ULONG References = CountReferences(Provider);
    SESSION *Session;
    HRESULT Status;

    Source->SessionReferences = 0;
    Source->SessionThread = GetCurrentThreadId();
    Status = CreateSession(Source, NULL, &Session);
    Source->SessionThread = 0;
    if (FAILED(Status))
        return;
    References = CountReferences(Provider) - References;

    EnterCriticalSection(&PoolLock);
    Session->Kept = TRUE;
    Session->Changed = FALSE;
    Session->References = 0;
    Provider->Session = Session;
    Provider->SessionReferences = Source->SessionReferences;
    Provider->InnerReferences = References;
    LeaveCriticalSection(&PoolLock);
}

static void UseSession(SERVICE_SOURCE *Source, SESSION *Session)
{
    Session->Source = Source;
    Session->Used = TRUE;
    IDBInitialize_AddRef(&Source->IDBInitialize_iface);
}

static SESSION *TakeKeptSession(SERVICE_SOURCE *Source)
{
    SESSION *Session;

    EnterCriticalSection(&PoolLock);
    Session = Source->Provider->Session;
    if (Session && !Session->Used)
    {
        InterlockedIncrement(&Session->References);
        UseSession(Source, Session);
    }
    else
    {
        Session = NULL;
    }
    LeaveCriticalSection(&PoolLock);
    return Session;
}

static DWORD GetServices(const SERVICE_SOURCE *Source)
{
    DWORD Services = 0;

    if (V_VT(&Source->Services) == VT_I4)
        return V_I4(&Source->Services);
    get_provider_services(&Source->Provider->Clsid, &Services);
    return Services;
}

static BOOL CanPool(SERVICE_SOURCE *Source)
{
    const RECORDED_PROPERTY *Prompt;
    BOOL Allowed;

    if (Source->Exposed || Source->Unrecorded || !(GetServices(Source) & DBPROPVAL_OS_RESOURCEPOOLING))
        return FALSE;
    EnterCriticalSection(&PoolLock);
    Prompt = FindRecorded(Source->Provider, &DBPROPSET_DBINIT, DBPROP_INIT_PROMPT);
    Allowed = !Prompt || V_VT(&Prompt->Value) == VT_EMPTY ||
              (V_VT(&Prompt->Value) == VT_I2 && V_I2(&Prompt->Value) == DBPROMPT_NOPROMPT);
    LeaveCriticalSection(&PoolLock);
    return Allowed && GetUser(&Source->Provider->User);
}

static HRESULT WINAPI Source_Initialize(IDBInitialize *iface)
{
    SERVICE_SOURCE *Source = SourceFromInitialize(iface);
    PROVIDER *Pooled;
    HRESULT Status;
    BOOL Poolable;

    TRACE("(%p)\n", Source);

    if (InterlockedCompareExchange(&Source->Initializing, TRUE, FALSE))
        return E_UNEXPECTED;

    Poolable = !Source->Initialized && !Source->Replaced && CanPool(Source);
    if (Poolable && (Pooled = TakeFromPool(Source->Provider)))
    {
        TRACE("reusing %p\n", Pooled);
        EnterCriticalSection(&PoolLock);
        Source->References += Pooled->SessionReferences;
        Pooled->Owner = Source;
        Source->Replaced = Source->Provider;
        InterlockedExchangePointer((void **)&Source->Provider, Pooled);
        LeaveCriticalSection(&PoolLock);
        Source->Initialized = TRUE;
        Source->Poolable = TRUE;
        InterlockedExchange(&Source->Initializing, FALSE);
        return S_OK;
    }

    Status = IDBInitialize_Initialize(Source->Provider->Initialize);
    if (SUCCEEDED(Status))
    {
        Source->Initialized = TRUE;
        Source->Poolable = Status == S_OK && Poolable && IsFreeThreaded(Source->Provider);
        if (Source->Poolable)
        {
            Source->Provider->Timeout = GetPoolTimeout(&Source->Provider->Clsid);
            KeepSession(Source);
        }
    }
    InterlockedExchange(&Source->Initializing, FALSE);
    return Status;
}

static HRESULT WINAPI Source_Uninitialize(IDBInitialize *iface)
{
    SERVICE_SOURCE *Source = SourceFromInitialize(iface);
    HRESULT Status;

    TRACE("(%p)\n", Source);

    Source->Exposed = TRUE;
    Source->Poolable = FALSE;
    DropKeptSession(Source->Provider);
    Status = IDBInitialize_Uninitialize(Source->Provider->Initialize);
    if (SUCCEEDED(Status))
        Source->Initialized = FALSE;
    return Status;
}

static const IDBInitializeVtbl SourceInitializeVtbl =
{
    Source_QueryInterface,
    Source_AddRef,
    Source_Release,
    Source_Initialize,
    Source_Uninitialize
};

static HRESULT WINAPI SourceProperties_QueryInterface(IDBProperties *iface, REFIID riid, void **obj)
{
    return Source_QueryInterface(&SourceFromProperties(iface)->IDBInitialize_iface, riid, obj);
}

static ULONG WINAPI SourceProperties_AddRef(IDBProperties *iface)
{
    return Source_AddRef(&SourceFromProperties(iface)->IDBInitialize_iface);
}

static ULONG WINAPI SourceProperties_Release(IDBProperties *iface)
{
    return Source_Release(&SourceFromProperties(iface)->IDBInitialize_iface);
}

static VARIANT *GetServiceValue(SERVICE_SOURCE *Source, DBPROPID Id, VARTYPE *Type)
{
    switch (Id)
    {
        case DBPROP_INIT_OLEDBSERVICES:
            *Type = VT_I4;
            return &Source->Services;
        case DBPROP_AUTH_PERSIST_SENSITIVE_AUTHINFO:
            *Type = VT_BOOL;
            return &Source->Persist;
        default:
            return NULL;
    }
}

static HRESULT GetPropertiesStatus(ULONG Count, const DBPROPSET *Sets)
{
    ULONG Errors = 0, Total = 0, i, j;

    for (i = 0; i < Count; i++)
    {
        for (j = 0; j < Sets[i].cProperties; j++, Total++)
            Errors += Sets[i].rgProperties[j].dwStatus != DBPROPSTATUS_OK;
    }
    if (!Errors)
        return S_OK;
    return Errors == Total ? DB_E_ERRORSOCCURRED : DB_S_ERRORSOCCURRED;
}

static HRESULT AppendServiceProperty(SERVICE_SOURCE *Source, DBPROPSET *Set, DBPROPID Id)
{
    DBPROP *Properties;
    VARTYPE Type;
    ULONG i;

    for (i = 0; i < Set->cProperties; i++)
    {
        if (Set->rgProperties[i].dwPropertyID == Id)
            return S_OK;
    }
    Properties = CoTaskMemRealloc(Set->rgProperties, (Set->cProperties + 1) * sizeof(*Properties));
    if (!Properties)
        return E_OUTOFMEMORY;
    Set->rgProperties = Properties;
    Properties += Set->cProperties;
    memset(Properties, 0, sizeof(*Properties));
    Properties->dwPropertyID = Id;
    Set->cProperties++;
    return VariantCopy(&Properties->vValue, GetServiceValue(Source, Id, &Type));
}

static HRESULT WINAPI SourceProperties_GetProperties(IDBProperties *iface, ULONG Count, const DBPROPIDSET Requests[],
                                                     ULONG *SetCount, DBPROPSET **Sets)
{
    SERVICE_SOURCE *Source = SourceFromProperties(iface);
    HRESULT Status, Copied = S_OK;
    BOOL Changed = FALSE;
    const VARIANT *Value;
    VARTYPE Type;
    ULONG i, j;

    TRACE("(%p)->(%lu %p %p %p)\n", Source, Count, Requests, SetCount, Sets);

    Status = IDBProperties_GetProperties(Source->Provider->Properties, Count, Requests, SetCount, Sets);
    if ((FAILED(Status) && Status != DB_E_ERRORSOCCURRED) || !SetCount || !Sets || !*Sets)
        return Status;

    for (i = 0; i < *SetCount && SUCCEEDED(Copied); i++)
    {
        DBPROPSET *Set = &(*Sets)[i];

        if (!IsEqualGUID(&Set->guidPropertySet, &DBPROPSET_DBINIT))
            continue;
        for (j = 0; j < Set->cProperties && SUCCEEDED(Copied); j++)
        {
            DBPROP *Property = &Set->rgProperties[j];

            if (Property->dwStatus != DBPROPSTATUS_NOTSUPPORTED ||
                !(Value = GetServiceValue(Source, Property->dwPropertyID, &Type)))
            {
                continue;
            }
            Copied = VariantCopy(&Property->vValue, Value);
            Property->dwStatus = DBPROPSTATUS_OK;
            Changed = TRUE;
        }
        if (SUCCEEDED(Copied) && (!Count || (i < Count && !Requests[i].cPropertyIDs)))
        {
            Copied = AppendServiceProperty(Source, Set, DBPROP_INIT_OLEDBSERVICES);
            if (SUCCEEDED(Copied))
                Copied = AppendServiceProperty(Source, Set, DBPROP_AUTH_PERSIST_SENSITIVE_AUTHINFO);
        }
    }
    if (FAILED(Copied))
    {
        free_property_sets(*SetCount, *Sets);
        *SetCount = 0;
        *Sets = NULL;
        return Copied;
    }
    return Changed ? GetPropertiesStatus(*SetCount, *Sets) : Status;
}

static void FillServiceInfo(DBPROPINFO *Info, DBPROPID Id)
{
    memset(Info, 0, sizeof(*Info));
    Info->dwPropertyID = Id;
    Info->dwFlags = DBPROPFLAGS_DBINIT | DBPROPFLAGS_READ | DBPROPFLAGS_WRITE;
    Info->vtType = Id == DBPROP_INIT_OLEDBSERVICES ? VT_I4 : VT_BOOL;
}

static HRESULT AddServiceInfo(DBPROPINFOSET *Set, BOOL Append, BOOL *Replaced)
{
    static const DBPROPID Ids[] = { DBPROP_INIT_OLEDBSERVICES, DBPROP_AUTH_PERSIST_SENSITIVE_AUTHINFO };
    DBPROPINFO *Infos;
    ULONG i, j;

    for (i = 0; i < ARRAY_SIZE(Ids); i++)
    {
        for (j = 0; j < Set->cPropertyInfos && Set->rgPropertyInfos[j].dwPropertyID != Ids[i]; j++)
            ;
        if (j == Set->cPropertyInfos)
        {
            if (!Append)
                continue;
            Infos = CoTaskMemRealloc(Set->rgPropertyInfos, (j + 1) * sizeof(*Infos));
            if (!Infos)
                return E_OUTOFMEMORY;
            Set->rgPropertyInfos = Infos;
            Set->cPropertyInfos++;
        }
        else if (Set->rgPropertyInfos[j].dwFlags != DBPROPFLAGS_NOTSUPPORTED)
        {
            continue;
        }
        else
        {
            *Replaced = TRUE;
        }
        FillServiceInfo(&Set->rgPropertyInfos[j], Ids[i]);
    }
    return S_OK;
}

static HRESULT RebuildDescriptions(ULONG Count, DBPROPINFOSET *Sets, WCHAR **Descriptions)
{
    WCHAR Text[2][64], *Buffer, *Position;
    SIZE_T Length = 1;
    ULONG i, j;

    LoadStringW(instance, IDS_PROPERTY_SERVICES, Text[0], ARRAY_SIZE(Text[0]));
    LoadStringW(instance, IDS_PROPERTY_PERSIST, Text[1], ARRAY_SIZE(Text[1]));
    for (i = 0; i < Count; i++)
    {
        for (j = 0; j < Sets[i].cPropertyInfos; j++)
        {
            DBPROPINFO *Info = &Sets[i].rgPropertyInfos[j];

            if (!Info->pwszDescription && Info->dwFlags != DBPROPFLAGS_NOTSUPPORTED &&
                IsEqualGUID(&Sets[i].guidPropertySet, &DBPROPSET_DBINIT))
            {
                if (Info->dwPropertyID == DBPROP_INIT_OLEDBSERVICES)
                    Info->pwszDescription = Text[0];
                else if (Info->dwPropertyID == DBPROP_AUTH_PERSIST_SENSITIVE_AUTHINFO)
                    Info->pwszDescription = Text[1];
            }
            if (Info->pwszDescription)
                Length += wcslen(Info->pwszDescription) + 1;
        }
    }

    Buffer = CoTaskMemAlloc(Length * sizeof(WCHAR));
    if (!Buffer)
        return E_OUTOFMEMORY;
    for (i = 0, Position = Buffer; i < Count; i++)
    {
        for (j = 0; j < Sets[i].cPropertyInfos; j++)
        {
            DBPROPINFO *Info = &Sets[i].rgPropertyInfos[j];

            if (!Info->pwszDescription)
                continue;
            wcscpy(Position, Info->pwszDescription);
            Info->pwszDescription = Position;
            Position += wcslen(Position) + 1;
        }
    }
    *Position = UNICODE_NULL;
    CoTaskMemFree(*Descriptions);
    *Descriptions = Buffer;
    return S_OK;
}

static HRESULT WINAPI SourceProperties_GetPropertyInfo(IDBProperties *iface, ULONG Count, const DBPROPIDSET Requests[],
                                                       ULONG *SetCount, DBPROPINFOSET **Sets, OLECHAR **Descriptions)
{
    SERVICE_SOURCE *Source = SourceFromProperties(iface);
    ULONG Errors = 0, Total = 0, i, j;
    HRESULT Status, Added = S_OK;
    BOOL All, Replaced = FALSE;

    TRACE("(%p)->(%lu %p %p %p %p)\n", Source, Count, Requests, SetCount, Sets, Descriptions);

    Status = IDBProperties_GetPropertyInfo(Source->Provider->Properties, Count, Requests, SetCount, Sets,
                                           Descriptions);
    if ((FAILED(Status) && Status != DB_E_ERRORSOCCURRED) || !SetCount || !Sets || !*Sets)
        return Status;

    All = !Count;
    for (i = 0; i < Count; i++)
    {
        All |= IsEqualGUID(&Requests[i].guidPropertySet, &DBPROPSET_DBINITALL) ||
               (IsEqualGUID(&Requests[i].guidPropertySet, &DBPROPSET_DBINIT) && !Requests[i].cPropertyIDs);
    }
    for (i = 0; i < *SetCount && SUCCEEDED(Added); i++)
    {
        if (IsEqualGUID(&(*Sets)[i].guidPropertySet, &DBPROPSET_DBINIT))
            Added = AddServiceInfo(&(*Sets)[i], All, &Replaced);
    }
    if (SUCCEEDED(Added) && Descriptions)
        Added = RebuildDescriptions(*SetCount, *Sets, Descriptions);
    if (FAILED(Added))
    {
        free_property_info(*SetCount, *Sets, Descriptions ? *Descriptions : NULL);
        *SetCount = 0;
        *Sets = NULL;
        if (Descriptions)
            *Descriptions = NULL;
        return Added;
    }

    if (!Replaced)
        return Status;
    for (i = 0; i < *SetCount; i++)
    {
        if (!(*Sets)[i].cPropertyInfos)
        {
            Errors++;
            Total++;
        }
        for (j = 0; j < (*Sets)[i].cPropertyInfos; j++, Total++)
            Errors += (*Sets)[i].rgPropertyInfos[j].dwFlags == DBPROPFLAGS_NOTSUPPORTED;
    }
    if (!Errors)
        return S_OK;
    return Errors == Total ? DB_E_ERRORSOCCURRED : DB_S_ERRORSOCCURRED;
}

static HRESULT WINAPI SourceProperties_SetProperties(IDBProperties *iface, ULONG Count, DBPROPSET Sets[])
{
    SERVICE_SOURCE *Source = SourceFromProperties(iface);
    BOOL Changed = FALSE, Init;
    HRESULT Status;
    VARIANT *Value;
    VARTYPE Type;
    ULONG i, j;

    TRACE("(%p)->(%lu %p)\n", Source, Count, Sets);

    Status = IDBProperties_SetProperties(Source->Provider->Properties, Count, Sets);
    if (Source->Initialized)
        return Status;
    if ((FAILED(Status) && Status != DB_E_ERRORSOCCURRED) || (Count && !Sets))
    {
        Source->Unrecorded = TRUE;
        return Status;
    }

    for (i = 0; i < Count; i++)
    {
        Init = IsEqualGUID(&Sets[i].guidPropertySet, &DBPROPSET_DBINIT);
        for (j = 0; j < Sets[i].cProperties; j++)
        {
            DBPROP *Property = &Sets[i].rgProperties[j];

            if (Status == S_OK || Property->dwStatus == DBPROPSTATUS_OK)
            {
                if (!RecordProperty(Source->Provider, &Sets[i].guidPropertySet, Property))
                    Source->Unrecorded = TRUE;
            }
            else if (Property->dwStatus != DBPROPSTATUS_NOTSUPPORTED)
            {
                Source->Unrecorded = TRUE;
            }
            Value = Init ? GetServiceValue(Source, Property->dwPropertyID, &Type) : NULL;
            if (!Value)
                continue;
            if (Property->dwStatus != DBPROPSTATUS_OK && Property->dwStatus != DBPROPSTATUS_NOTSUPPORTED)
                continue;
            if (V_VT(&Property->vValue) != VT_EMPTY && V_VT(&Property->vValue) != Type)
            {
                if (Property->dwStatus != DBPROPSTATUS_OK)
                {
                    Property->dwStatus = DBPROPSTATUS_BADVALUE;
                    Changed = TRUE;
                }
                continue;
            }
            VariantCopy(Value, &Property->vValue);
            if (Property->dwStatus != DBPROPSTATUS_OK)
            {
                Property->dwStatus = DBPROPSTATUS_OK;
                Changed = TRUE;
            }
        }
    }
    return Changed ? GetPropertiesStatus(Count, Sets) : Status;
}

static const IDBPropertiesVtbl SourcePropertiesVtbl =
{
    SourceProperties_QueryInterface,
    SourceProperties_AddRef,
    SourceProperties_Release,
    SourceProperties_GetProperties,
    SourceProperties_GetPropertyInfo,
    SourceProperties_SetProperties
};

static HRESULT WINAPI SourcePersist_QueryInterface(IPersist *iface, REFIID riid, void **obj)
{
    return Source_QueryInterface(&SourceFromPersist(iface)->IDBInitialize_iface, riid, obj);
}

static ULONG WINAPI SourcePersist_AddRef(IPersist *iface)
{
    return Source_AddRef(&SourceFromPersist(iface)->IDBInitialize_iface);
}

static ULONG WINAPI SourcePersist_Release(IPersist *iface)
{
    return Source_Release(&SourceFromPersist(iface)->IDBInitialize_iface);
}

static HRESULT WINAPI SourcePersist_GetClassID(IPersist *iface, CLSID *Clsid)
{
    if (!Clsid)
        return E_INVALIDARG;
    *Clsid = SourceFromPersist(iface)->Provider->Clsid;
    return S_OK;
}

static const IPersistVtbl SourcePersistVtbl =
{
    SourcePersist_QueryInterface,
    SourcePersist_AddRef,
    SourcePersist_Release,
    SourcePersist_GetClassID
};

#define DEFINE_SOURCE_UNKNOWN(prefix, type, convert) \
static HRESULT WINAPI prefix##_QueryInterface(type *iface, REFIID riid, void **obj) \
{ \
    return Source_QueryInterface(&convert(iface)->IDBInitialize_iface, riid, obj); \
} \
static ULONG WINAPI prefix##_AddRef(type *iface) \
{ \
    return Source_AddRef(&convert(iface)->IDBInitialize_iface); \
} \
static ULONG WINAPI prefix##_Release(type *iface) \
{ \
    return Source_Release(&convert(iface)->IDBInitialize_iface); \
}

DEFINE_SOURCE_UNKNOWN(SourceSession, IDBCreateSession, SourceFromCreateSession)
DEFINE_SOURCE_UNKNOWN(SourceAsynch, IDBAsynchStatus, SourceFromAsynchStatus)
DEFINE_SOURCE_UNKNOWN(SourceAdmin, IDBDataSourceAdmin, SourceFromAdmin)

static HRESULT WINAPI SourceSession_CreateSession(IDBCreateSession *iface, IUnknown *outer, REFIID riid,
                                                  IUnknown **out)
{
    SERVICE_SOURCE *Source = SourceFromCreateSession(iface);
    IDBCreateSession *Creator;
    SESSION *Session = NULL;
    HRESULT Status;

    TRACE("(%p)->(%p %s %p)\n", Source, outer, debugstr_guid(riid), out);

    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    if (outer && !IsEqualIID(riid, &IID_IUnknown))
        return DB_E_NOAGGREGATION;

    if (Source->Initialized)
    {
        if (!outer)
            Session = TakeKeptSession(Source);
        if (!Session)
        {
            Status = CreateSession(Source, outer, &Session);
            if (SUCCEEDED(Status))
                UseSession(Source, Session);
            else if (Status != DB_E_NOAGGREGATION && Status != CLASS_E_NOAGGREGATION)
                return Status;
        }
        if (Session)
        {
            Status = Session_QueryInterface(&Session->IUnknown_inner, riid, (void **)out);
            IUnknown_Release(&Session->IUnknown_inner);
            return Status;
        }
    }

    Status = IUnknown_QueryInterface(Source->Provider->Inner, &IID_IDBCreateSession, (void **)&Creator);
    if (FAILED(Status))
        return Status;
    Status = IDBCreateSession_CreateSession(Creator, outer, riid, out);
    IDBCreateSession_Release(Creator);
    return Status;
}

static const IDBCreateSessionVtbl SourceSessionVtbl =
{
    SourceSession_QueryInterface,
    SourceSession_AddRef,
    SourceSession_Release,
    SourceSession_CreateSession
};

static HRESULT GetProviderInterface(SERVICE_SOURCE *Source, REFIID riid, void **out)
{
    return FAILED(IUnknown_QueryInterface(Source->Provider->Inner, riid, out)) ? E_UNEXPECTED : S_OK;
}

static HRESULT WINAPI SourceAsynch_Abort(IDBAsynchStatus *iface, HCHAPTER chapter, DBASYNCHOP operation)
{
    SERVICE_SOURCE *Source = SourceFromAsynchStatus(iface);
    IDBAsynchStatus *Asynch;
    HRESULT Status;

    TRACE("(%p)->(%Iu %lu)\n", Source, chapter, operation);

    Status = GetProviderInterface(Source, &IID_IDBAsynchStatus, (void **)&Asynch);
    if (FAILED(Status))
        return Status;
    Status = IDBAsynchStatus_Abort(Asynch, chapter, operation);
    IDBAsynchStatus_Release(Asynch);
    return Status;
}

static HRESULT WINAPI SourceAsynch_GetStatus(IDBAsynchStatus *iface, HCHAPTER chapter, DBASYNCHOP operation,
                                             DBCOUNTITEM *progress, DBCOUNTITEM *maximum, DBASYNCHPHASE *phase,
                                             LPOLESTR *text)
{
    SERVICE_SOURCE *Source = SourceFromAsynchStatus(iface);
    IDBAsynchStatus *Asynch;
    HRESULT Status;

    TRACE("(%p)->(%Iu %lu %p %p %p %p)\n", Source, chapter, operation, progress, maximum, phase, text);

    Status = GetProviderInterface(Source, &IID_IDBAsynchStatus, (void **)&Asynch);
    if (FAILED(Status))
        return Status;
    Status = IDBAsynchStatus_GetStatus(Asynch, chapter, operation, progress, maximum, phase, text);
    IDBAsynchStatus_Release(Asynch);
    return Status;
}

static const IDBAsynchStatusVtbl SourceAsynchVtbl =
{
    SourceAsynch_QueryInterface,
    SourceAsynch_AddRef,
    SourceAsynch_Release,
    SourceAsynch_Abort,
    SourceAsynch_GetStatus
};

static HRESULT WINAPI SourceAdmin_CreateDataSource(IDBDataSourceAdmin *iface, ULONG count, DBPROPSET sets[],
                                                   IUnknown *outer, REFIID riid, IUnknown **session)
{
    SERVICE_SOURCE *Source = SourceFromAdmin(iface);
    IDBDataSourceAdmin *Admin;
    SESSION *Session = NULL;
    HRESULT Status;

    TRACE("(%p)->(%lu %p %p %s %p)\n", Source, count, sets, outer, debugstr_guid(riid), session);

    if (session)
        *session = NULL;
    if (outer && !IsEqualIID(riid, &IID_IUnknown))
        return DB_E_NOAGGREGATION;
    if (InterlockedCompareExchange(&Source->Initializing, TRUE, FALSE))
        return E_UNEXPECTED;
    if (Source->Initialized)
    {
        InterlockedExchange(&Source->Initializing, FALSE);
        return DB_E_ALREADYINITIALIZED;
    }

    Status = GetProviderInterface(Source, &IID_IDBDataSourceAdmin, (void **)&Admin);
    if (SUCCEEDED(Status))
    {
        if (session)
            Status = AllocateSession(&Session);
        if (SUCCEEDED(Status))
        {
            Status = IDBDataSourceAdmin_CreateDataSource(Admin, count, sets,
                                                         Session && !outer ? &Session->IUnknown_inner : outer,
                                                         Session ? &IID_IUnknown : riid,
                                                         Session ? &Session->Inner : NULL);
        }
        IDBDataSourceAdmin_Release(Admin);
    }
    if (SUCCEEDED(Status))
        Source->Initialized = TRUE;
    InterlockedExchange(&Source->Initializing, FALSE);

    if (Session && (FAILED(Status) || !Session->Inner))
    {
        DestroySession(Session);
        return FAILED(Status) ? Status : E_UNEXPECTED;
    }
    if (Session)
    {
        HRESULT Queried;

        UseSession(Source, Session);
        Queried = Session_QueryInterface(&Session->IUnknown_inner, riid, (void **)session);
        IUnknown_Release(&Session->IUnknown_inner);
        if (FAILED(Queried))
            return Queried;
    }
    return Status;
}

static HRESULT WINAPI SourceAdmin_DestroyDataSource(IDBDataSourceAdmin *iface)
{
    SERVICE_SOURCE *Source = SourceFromAdmin(iface);
    IDBDataSourceAdmin *Admin;
    HRESULT Status;

    TRACE("(%p)\n", Source);

    Status = GetProviderInterface(Source, &IID_IDBDataSourceAdmin, (void **)&Admin);
    if (FAILED(Status))
        return Status;
    Source->Exposed = TRUE;
    Source->Poolable = FALSE;
    DropKeptSession(Source->Provider);
    Status = IDBDataSourceAdmin_DestroyDataSource(Admin);
    if (SUCCEEDED(Status))
        Source->Initialized = FALSE;
    IDBDataSourceAdmin_Release(Admin);
    return Status;
}

static HRESULT WINAPI SourceAdmin_GetCreationProperties(IDBDataSourceAdmin *iface, ULONG count,
                                                        const DBPROPIDSET ids[], ULONG *set_count,
                                                        DBPROPINFOSET **sets, OLECHAR **descriptions)
{
    SERVICE_SOURCE *Source = SourceFromAdmin(iface);
    IDBDataSourceAdmin *Admin;
    HRESULT Status;

    TRACE("(%p)->(%lu %p %p %p %p)\n", Source, count, ids, set_count, sets, descriptions);

    Status = GetProviderInterface(Source, &IID_IDBDataSourceAdmin, (void **)&Admin);
    if (FAILED(Status))
        return Status;
    Status = IDBDataSourceAdmin_GetCreationProperties(Admin, count, ids, set_count, sets, descriptions);
    IDBDataSourceAdmin_Release(Admin);
    return Status;
}

static HRESULT WINAPI SourceAdmin_ModifyDataSource(IDBDataSourceAdmin *iface, ULONG count, DBPROPSET sets[])
{
    SERVICE_SOURCE *Source = SourceFromAdmin(iface);
    IDBDataSourceAdmin *Admin;
    HRESULT Status;

    TRACE("(%p)->(%lu %p)\n", Source, count, sets);

    Status = GetProviderInterface(Source, &IID_IDBDataSourceAdmin, (void **)&Admin);
    if (FAILED(Status))
        return Status;
    Source->Poolable = FALSE;
    Status = IDBDataSourceAdmin_ModifyDataSource(Admin, count, sets);
    IDBDataSourceAdmin_Release(Admin);
    return Status;
}

static const IDBDataSourceAdminVtbl SourceAdminVtbl =
{
    SourceAdmin_QueryInterface,
    SourceAdmin_AddRef,
    SourceAdmin_Release,
    SourceAdmin_CreateDataSource,
    SourceAdmin_DestroyDataSource,
    SourceAdmin_GetCreationProperties,
    SourceAdmin_ModifyDataSource
};

HRESULT create_service_source(REFCLSID clsid, DWORD clsctx, REFIID riid, IUnknown **datasource)
{
    SERVICE_SOURCE *Source;
    HRESULT Status;

    Source = calloc(1, sizeof(*Source));
    if (!Source)
        return E_OUTOFMEMORY;
    Status = CreateProvider(clsid, clsctx, &Source->Provider);
    if (FAILED(Status))
    {
        free(Source);
        return Status;
    }
    Source->IDBInitialize_iface.lpVtbl = &SourceInitializeVtbl;
    Source->IDBProperties_iface.lpVtbl = &SourcePropertiesVtbl;
    Source->IPersist_iface.lpVtbl = &SourcePersistVtbl;
    Source->IDBCreateSession_iface.lpVtbl = &SourceSessionVtbl;
    Source->IDBAsynchStatus_iface.lpVtbl = &SourceAsynchVtbl;
    Source->IDBDataSourceAdmin_iface.lpVtbl = &SourceAdminVtbl;
    Source->References = 1;
    Source->Provider->Owner = Source;
    add_pool_reference();

    Status = CoCreateFreeThreadedMarshaler((IUnknown *)&Source->IDBInitialize_iface, &Source->Marshaler);
    if (SUCCEEDED(Status))
        Status = Source_QueryInterface(&Source->IDBInitialize_iface, riid, (void **)datasource);
    Source_Release(&Source->IDBInitialize_iface);
    return Status;
}
