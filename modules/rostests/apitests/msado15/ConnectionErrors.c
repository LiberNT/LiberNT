/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ADO Connection error collection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define DBINITCONSTANTS
#include <apitest.h>
#include <ole2.h>
#include <oledb.h>
#include <ocidl.h>

#define ADO_E_ITEM_NOT_FOUND ((HRESULT)0x800a0cc1)
#define ADO_E_OBJECT_CLOSED ((HRESULT)0x800a0e78)
#define ADO_E_PROVIDER_NOT_FOUND ((HRESULT)0x800a0e7a)
#define ADO_E_FEATURE_NOT_AVAILABLE ((HRESULT)0x800a0cb3)
#define ADO_E_IN_TRANSACTION ((HRESULT)0x800a0cae)
#define ADO_E_INVALID_ARGUMENT ((HRESULT)0x800a0bb9)
#define OLEDB_E_ERRORS_IN_COMMAND ((HRESULT)0x80040e14)
#define OLEDB_S_ERROR_OCCURRED ((HRESULT)0x00040eda)
#define OLEDB_E_BAD_ROW_HANDLE ((HRESULT)0x80040e04)
#define OLEDB_S_END_OF_ROWSET ((HRESULT)0x00040ec6)

static const CLSID CLSID_Connection = {0x00000514, 0, 0x10, {0x80, 0, 0, 0xaa, 0, 0x6d, 0x2e, 0xa4}};

static HRESULT
Invoke(IDispatch *Object, PWSTR Name, WORD Flags, VARIANT *Args, UINT Count, VARIANT *Value, HRESULT Expected)
{
    DISPPARAMS Params = {Args, NULL, Count, 0};
    EXCEPINFO Excep = {0};
    DISPID Id, Put = DISPID_PROPERTYPUT;
    HRESULT hr;

    hr = IDispatch_GetIDsOfNames(Object, &IID_NULL, &Name, 1, LOCALE_USER_DEFAULT, &Id);
    ok(hr == S_OK, "Lookup of %s returned %#lx\n", wine_dbgstr_w(Name), hr);
    if (FAILED(hr))
        return hr;

    if (Flags == DISPATCH_PROPERTYPUT)
    {
        Params.cNamedArgs = 1;
        Params.rgdispidNamedArgs = &Put;
    }
    hr = IDispatch_Invoke(Object, Id, &IID_NULL, LOCALE_USER_DEFAULT, Flags, &Params, Value, &Excep, NULL);
    ok(hr == (FAILED(Expected) ? DISP_E_EXCEPTION : Expected), "%s returned %#lx\n", wine_dbgstr_w(Name), hr);
    if (FAILED(Expected) && hr == DISP_E_EXCEPTION)
    {
        if (Excep.pfnDeferredFillIn)
            Excep.pfnDeferredFillIn(&Excep);
        ok(Excep.scode == Expected, "%s reported %#lx, expected %#lx\n",
           wine_dbgstr_w(Name), Excep.scode, Expected);
    }
    SysFreeString(Excep.bstrSource);
    SysFreeString(Excep.bstrDescription);
    SysFreeString(Excep.bstrHelpFile);
    return hr;
}

static IDispatch *
NewConnection(void)
{
    IDispatch *Connection = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_Connection, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&Connection);

    ok(hr == S_OK, "Connection activation returned %#lx\n", hr);
    return Connection;
}

static IDispatch *
ReadErrors(IDispatch *Connection)
{
    VARIANT Value;
    HRESULT hr;

    VariantInit(&Value);
    hr = Invoke(Connection, L"Errors", DISPATCH_PROPERTYGET, NULL, 0, &Value, S_OK);
    if (SUCCEEDED(hr))
    {
        ok(V_VT(&Value) == VT_DISPATCH && V_DISPATCH(&Value), "Errors returned type %u\n", V_VT(&Value));
        if (V_VT(&Value) == VT_DISPATCH)
            return V_DISPATCH(&Value);
    }
    VariantClear(&Value);
    return NULL;
}

static void
CheckCount(IDispatch *Errors, LONG Expected)
{
    VARIANT Value;

    VariantInit(&Value);
    Invoke(Errors, L"Count", DISPATCH_PROPERTYGET, NULL, 0, &Value, S_OK);
    ok(V_VT(&Value) == VT_I4, "Count returned type %u\n", V_VT(&Value));
    if (V_VT(&Value) == VT_I4)
        ok(V_I4(&Value) == Expected, "Count is %ld, expected %ld\n", V_I4(&Value), Expected);
    VariantClear(&Value);
}

static void
CheckMissingItem(IDispatch *Errors, VARIANT Key)
{
    VARIANT Value;

    VariantInit(&Value);
    Invoke(Errors, L"Item", DISPATCH_PROPERTYGET, &Key, 1, &Value, ADO_E_ITEM_NOT_FOUND);
    VariantClear(&Value);
}

static void TestEmptyEnumerator(IDispatch *Errors);

static void
TestEmptyErrors(void)
{
    IDispatch *Connection = NewConnection(), *Errors, *Again;
    IUnknown *FirstIdentity = NULL, *SecondIdentity = NULL;
    VARIANT Index = {0};
    HRESULT hr;

    if (!Connection)
        return;

    Errors = ReadErrors(Connection);
    Again = ReadErrors(Connection);
    if (Errors && Again)
    {
        hr = IDispatch_QueryInterface(Errors, &IID_IUnknown, (void **)&FirstIdentity);
        ok(hr == S_OK, "First Errors IUnknown returned %#lx\n", hr);
        hr = IDispatch_QueryInterface(Again, &IID_IUnknown, (void **)&SecondIdentity);
        ok(hr == S_OK, "Second Errors IUnknown returned %#lx\n", hr);
        ok(FirstIdentity && FirstIdentity == SecondIdentity, "The collection identity changed\n");
    }
    if (FirstIdentity)
        IUnknown_Release(FirstIdentity);
    if (SecondIdentity)
        IUnknown_Release(SecondIdentity);
    if (Again)
        IDispatch_Release(Again);
    if (!Errors)
    {
        IDispatch_Release(Connection);
        return;
    }

    CheckCount(Errors, 0);
    CheckMissingItem(Errors, Index);
    V_VT(&Index) = VT_I4;
    V_I4(&Index) = 0;
    CheckMissingItem(Errors, Index);
    V_I4(&Index) = -1;
    CheckMissingItem(Errors, Index);
    V_VT(&Index) = VT_BSTR;
    V_BSTR(&Index) = SysAllocString(L"0");
    ok(V_BSTR(&Index) != NULL, "Allocating the string index failed\n");
    if (V_BSTR(&Index))
        CheckMissingItem(Errors, Index);
    VariantClear(&Index);

    Invoke(Errors, L"Refresh", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    Invoke(Errors, L"Clear", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    Invoke(Connection, L"Close", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_OBJECT_CLOSED);
    IDispatch_Release(Connection);

    CheckCount(Errors, 0);
    Invoke(Errors, L"Clear", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    TestEmptyEnumerator(Errors);
    IDispatch_Release(Errors);
}

static IEnumVARIANT *
GetEnum(IDispatch *Errors)
{
    DISPPARAMS Params = {0};
    IEnumVARIANT *Enumerator = NULL;
    VARIANT Object;
    HRESULT hr;

    VariantInit(&Object);
    hr = IDispatch_Invoke(Errors, DISPID_NEWENUM, &IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_METHOD | DISPATCH_PROPERTYGET,
                          &Params, &Object, NULL, NULL);
    ok(hr == S_OK, "Requesting the enumerator returned %#lx\n", hr);
    ok(V_VT(&Object) == VT_UNKNOWN && V_UNKNOWN(&Object), "_NewEnum returned type %u\n", V_VT(&Object));
    if (SUCCEEDED(hr) && V_VT(&Object) == VT_UNKNOWN && V_UNKNOWN(&Object))
    {
        hr = IUnknown_QueryInterface(V_UNKNOWN(&Object), &IID_IEnumVARIANT, (void **)&Enumerator);
        ok(hr == S_OK, "Enumerator QueryInterface returned %#lx\n", hr);
    }
    VariantClear(&Object);
    return Enumerator;
}

static void
TestEmptyEnumerator(IDispatch *Errors)
{
    IEnumVARIANT *Enumerator = GetEnum(Errors), *Clone = NULL;
    VARIANT Value;
    ULONG Fetched = 99;
    HRESULT hr;

    if (!Enumerator)
        return;

    VariantInit(&Value);
    hr = IEnumVARIANT_Next(Enumerator, 1, &Value, &Fetched);
    ok(hr == S_FALSE && Fetched == 0, "Next returned %#lx and %lu items\n", hr, Fetched);
    VariantClear(&Value);
    hr = IEnumVARIANT_Skip(Enumerator, 1);
    ok(hr == S_FALSE, "Skip returned %#lx\n", hr);
    hr = IEnumVARIANT_Reset(Enumerator);
    ok(hr == S_OK, "Reset returned %#lx\n", hr);
    hr = IEnumVARIANT_Clone(Enumerator, &Clone);
    ok(hr == S_OK && Clone, "Clone returned %#lx and %p\n", hr, Clone);
    IEnumVARIANT_Release(Enumerator);
    if (Clone)
    {
        Fetched = 99;
        hr = IEnumVARIANT_Next(Clone, 1, &Value, &Fetched);
        ok(hr == S_FALSE && Fetched == 0, "Clone Next returned %#lx and %lu items\n", hr, Fetched);
        VariantClear(&Value);
        IEnumVARIANT_Release(Clone);
    }
}

static void
TestMissingProvider(void)
{
    IDispatch *Connection = NewConnection(), *Errors;
    VARIANT Source, State;

    if (!Connection)
        return;

    VariantInit(&Source);
    V_VT(&Source) = VT_BSTR;
    V_BSTR(&Source) = SysAllocString(L"Provider=LiberNT_Probe_No_Provider;");
    ok(V_BSTR(&Source) != NULL, "Allocating the provider name failed\n");
    if (V_BSTR(&Source))
        Invoke(Connection, L"Open", DISPATCH_METHOD, &Source, 1, NULL, ADO_E_PROVIDER_NOT_FOUND);
    VariantClear(&Source);

    VariantInit(&State);
    Invoke(Connection, L"State", DISPATCH_PROPERTYGET, NULL, 0, &State, S_OK);
    ok(V_VT(&State) == VT_I4 && V_I4(&State) == 0, "The failed open did not leave the connection closed\n");
    VariantClear(&State);
    Errors = ReadErrors(Connection);
    if (Errors)
    {
        CheckCount(Errors, 0);
        IDispatch_Release(Errors);
    }
    IDispatch_Release(Connection);
}

static void
TestClosedTransactions(void)
{
    IDispatch *Connection = NewConnection(), *Errors;

    if (!Connection)
        return;
    Errors = ReadErrors(Connection);
    Invoke(Connection, L"BeginTrans", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_OBJECT_CLOSED);
    Invoke(Connection, L"CommitTrans", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_OBJECT_CLOSED);
    Invoke(Connection, L"RollbackTrans", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_OBJECT_CLOSED);
    if (Errors)
    {
        CheckCount(Errors, 0);
        IDispatch_Release(Errors);
    }
    IDispatch_Release(Connection);
}

static void
TestIdleCancel(void)
{
    IDispatch *Connection = NewConnection(), *Errors;

    if (!Connection)
        return;
    Invoke(Connection, L"Cancel", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    Invoke(Connection, L"Cancel", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    Errors = ReadErrors(Connection);
    if (Errors)
    {
        CheckCount(Errors, 0);
        IDispatch_Release(Errors);
    }
    IDispatch_Release(Connection);
}

typedef struct ProbeConstruction ProbeConstruction;
typedef struct
{
    HRESULT (WINAPI *QueryInterface)(ProbeConstruction *, REFIID, void **);
    ULONG (WINAPI *AddRef)(ProbeConstruction *);
    ULONG (WINAPI *Release)(ProbeConstruction *);
    HRESULT (WINAPI *GetDSO)(ProbeConstruction *, IUnknown **);
    HRESULT (WINAPI *GetSession)(ProbeConstruction *, IUnknown **);
    HRESULT (WINAPI *Wrap)(ProbeConstruction *, IUnknown *, IUnknown *);
} ProbeConstructionVtbl;
struct ProbeConstruction
{
    const ProbeConstructionVtbl *lpVtbl;
};
static const IID IID_ProbeConstruction = {0x00000516, 0, 0x10, {0x80, 0, 0, 0xaa, 0, 0x6d, 0x2e, 0xa4}};
static const CLSID CLSID_ProbeProvider = {0x69d51182, 0x4fd3, 0x41a6, {0x91, 0xa3, 0xfd, 0xd3, 0x8a, 0x27, 0xbd, 0xa8}};

static IDBInitialize MockInit;
static IDBSchemaRowset MockSchema;
static const GUID ProviderSchema = {0x96f0805e, 0xd8ca, 0x4ef3, {0x98, 0x2c, 0x84, 0x6f, 0x45, 0x78, 0xd8, 0xbf}};
static BOOL EnableMockSchema;
static ULONG SchemaCalls, SchemaRestrictionCount;
static const GUID *ExpectedSchema;
static VARTYPE SchemaFirstType;
static PCWSTR SchemaLastName;
static IDBProperties MockProps;
static IOpenRowset MockRowset;
static IDBCreateCommand MockCreateCommand;
static IGetDataSource MockGetSource;
static IPersist MockPersist;
static ISupportErrorInfo MockSupport;
static ITransactionLocal MockTransaction;
static BOOL EnableMockTransactions;
static ULONG MockTransactionLevel;
static ISOLEVEL MockIsolation;

static HRESULT mock_qi(REFIID iid, void **out)
{
    *out = NULL;
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IDBInitialize)) *out = &MockInit;
    else if (IsEqualIID(iid, &IID_IDBProperties)) *out = &MockProps;
    else if (EnableMockSchema && IsEqualIID(iid, &IID_IDBSchemaRowset)) *out = &MockSchema;
    else if (IsEqualIID(iid, &IID_IOpenRowset)) *out = &MockRowset;
    else if (IsEqualIID(iid, &IID_IDBCreateCommand)) *out = &MockCreateCommand;
    else if (IsEqualIID(iid, &IID_IGetDataSource)) *out = &MockGetSource;
    else if (IsEqualIID(iid, &IID_IPersist)) *out = &MockPersist;
    else if (IsEqualIID(iid, &IID_ISupportErrorInfo)) *out = &MockSupport;
    else if (EnableMockTransactions && (IsEqualIID(iid, &IID_ITransactionLocal) || IsEqualIID(iid, &IID_ITransaction)))
        *out = &MockTransaction;
    else return E_NOINTERFACE;
    return S_OK;
}

#define MOCK_IUNKNOWN(name, type) \
static HRESULT WINAPI name##_qi(type *iface, REFIID iid, void **out) \
{ \
    return mock_qi(iid, out); \
} \
static ULONG WINAPI name##_addref(type *iface) \
{ \
    return 2; \
} \
static ULONG WINAPI name##_release(type *iface) \
{ \
    return 1; \
}

MOCK_IUNKNOWN(init, IDBInitialize)
MOCK_IUNKNOWN(props, IDBProperties)
MOCK_IUNKNOWN(rowset, IOpenRowset)
MOCK_IUNKNOWN(cmd, IDBCreateCommand)
MOCK_IUNKNOWN(source, IGetDataSource)
MOCK_IUNKNOWN(persist, IPersist)
MOCK_IUNKNOWN(support, ISupportErrorInfo)
MOCK_IUNKNOWN(transaction, ITransactionLocal)
MOCK_IUNKNOWN(schema, IDBSchemaRowset)

static HRESULT WINAPI init_noop(IDBInitialize *iface)
{
    return S_OK;
}

static HRESULT WINAPI props_get(IDBProperties *iface, ULONG count, const DBPROPIDSET ids[],
                                ULONG *output_count, DBPROPSET **out)
{
    ULONG i, j;
    HRESULT status = S_OK;
    *output_count = 0;
    *out = NULL;
    if (!count) return S_OK;
    *out = CoTaskMemAlloc(count * sizeof(**out));
    if (!*out) return E_OUTOFMEMORY;
    ZeroMemory(*out, count * sizeof(**out));
    for (i = 0; i < count; i++)
    {
        ULONG n = ids[i].cPropertyIDs;
        (*out)[i].guidPropertySet = ids[i].guidPropertySet;
        if (n)
        {
            (*out)[i].rgProperties = CoTaskMemAlloc(n * sizeof(DBPROP));
            if (!(*out)[i].rgProperties)
            {
                for (j = 0; j < i; j++) CoTaskMemFree((*out)[j].rgProperties);
                CoTaskMemFree(*out);
                *out = NULL;
                return E_OUTOFMEMORY;
            }
            ZeroMemory((*out)[i].rgProperties, n * sizeof(DBPROP));
        }
        (*out)[i].cProperties = n;
        for (j = 0; j < n; j++)
        {
            DBPROP *Property = &(*out)[i].rgProperties[j];
            Property->dwPropertyID = ids[i].rgPropertyIDs[j];
            Property->dwStatus = DBPROPSTATUS_NOTSUPPORTED;
            status = OLEDB_S_ERROR_OCCURRED;
        }
    }
    *output_count = count;
    return status;
}

static HRESULT WINAPI props_info(IDBProperties *iface, ULONG count, const DBPROPIDSET ids[],
                                 ULONG *out_count, DBPROPINFOSET **sets, OLECHAR **desc)
{
    *out_count = 0;
    *sets = NULL;
    *desc = NULL;
    return S_OK;
}

static HRESULT WINAPI props_set(IDBProperties *iface, ULONG count, DBPROPSET sets[])
{
    ULONG i, j;
    for (i = 0; i < count; i++)
        for (j = 0; j < sets[i].cProperties; j++)
            sets[i].rgProperties[j].dwStatus = DBPROPSTATUS_OK;
    return S_OK;
}

static HRESULT create_mock_error_info(REFIID iid, PCWSTR description, IErrorInfo **out)
{
    ICreateErrorInfo *create;
    HRESULT hr = CreateErrorInfo(&create);

    *out = NULL;
    if (FAILED(hr)) return hr;

    ICreateErrorInfo_SetGUID(create, iid);
    ICreateErrorInfo_SetSource(create, L"LiberNT API test provider");
    ICreateErrorInfo_SetDescription(create, (LPOLESTR)description);
    hr = ICreateErrorInfo_QueryInterface(create, &IID_IErrorInfo, (void **)out);
    ICreateErrorInfo_Release(create);
    return hr;
}

static const struct
{
    HRESULT Result;
    LONG Native;
    PCWSTR Description;
} ProviderRecords[] = {
    {OLEDB_E_ERRORS_IN_COMMAND, 105, L"The requested operation could not be completed."},
    {(HRESULT)0x80040e30, 91, L"The provider rejected the supplied type."},
};

static BOOL UseProviderRecords;
static const IID *ProviderErrorIid;
static IErrorInfo MockErrorInfo;
static IErrorRecords MockRecords;

static const IID SqlErrorInfoIid = {0x0c733a74,0x2a1c,0x11ce,{0xad,0xe5,0x00,0xaa,0x00,0x44,0x77,0x3d}};

struct ISQLErrorInfo
{
    const struct ISQLErrorInfoVtbl *lpVtbl;
};

static enum SqlErrorMode
{
    SqlErrorWithState,
    SqlErrorFailed,
    SqlErrorWithoutState
} ProviderSqlErrorMode;
static const LONG ProviderSqlNativeError = -207;
static const WCHAR ProviderSqlState[] = L"42S22";

static HRESULT mock_error_query(REFIID iid, void **out)
{
    *out = NULL;
    if (IsEqualIID(iid, &IID_IErrorRecords))
        *out = &MockRecords;
    else if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IErrorInfo))
        *out = &MockErrorInfo;
    else
        return E_NOINTERFACE;
    return S_OK;
}

static HRESULT WINAPI error_info_query(IErrorInfo *iface, REFIID iid, void **out)
{
    return mock_error_query(iid, out);
}

static ULONG WINAPI error_info_addref(IErrorInfo *iface) { return 2; }
static ULONG WINAPI error_info_release(IErrorInfo *iface) { return 1; }

static HRESULT WINAPI error_info_guid(IErrorInfo *iface, GUID *guid)
{
    *guid = *ProviderErrorIid;
    return S_OK;
}

static HRESULT WINAPI error_info_source(IErrorInfo *iface, BSTR *source)
{
    *source = SysAllocString(L"LiberNT API test provider");
    return *source ? S_OK : E_OUTOFMEMORY;
}

static HRESULT WINAPI error_info_description(IErrorInfo *iface, BSTR *description)
{
    *description = SysAllocString(ProviderRecords[0].Description);
    return *description ? S_OK : E_OUTOFMEMORY;
}

static HRESULT WINAPI error_info_help_file(IErrorInfo *iface, BSTR *help_file)
{
    *help_file = NULL;
    return S_OK;
}

static HRESULT WINAPI error_info_help_context(IErrorInfo *iface, DWORD *help_context)
{
    *help_context = 0;
    return S_OK;
}

static HRESULT WINAPI records_query(IErrorRecords *iface, REFIID iid, void **out)
{
    return mock_error_query(iid, out);
}

static ULONG WINAPI records_addref(IErrorRecords *iface) { return 2; }
static ULONG WINAPI records_release(IErrorRecords *iface) { return 1; }

static HRESULT WINAPI records_add(IErrorRecords *iface, ERRORINFO *info, DWORD lookup, DISPPARAMS *parameters,
                                  IUnknown *custom, DWORD dynamic)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI records_basic(IErrorRecords *iface, ULONG index, ERRORINFO *info)
{
    if (index >= ARRAY_SIZE(ProviderRecords)) return (HRESULT)0x80040e42;
    ZeroMemory(info, sizeof(*info));
    info->iid = *ProviderErrorIid;
    info->hrError = ProviderRecords[index].Result;
    info->dwMinor = ProviderRecords[index].Native;
    return S_OK;
}

static HRESULT WINAPI sql_error_query(ISQLErrorInfo *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &SqlErrorInfoIid)) return E_NOINTERFACE;
    *out = iface;
    return S_OK;
}

static ULONG WINAPI sql_error_addref(ISQLErrorInfo *iface) { return 2; }
static ULONG WINAPI sql_error_release(ISQLErrorInfo *iface) { return 1; }

static HRESULT WINAPI sql_error_get_info(ISQLErrorInfo *iface, BSTR *state, LONG *native)
{
    *state = NULL;
    *native = ProviderSqlNativeError;
    if (ProviderSqlErrorMode == SqlErrorFailed) return E_FAIL;
    if (ProviderSqlErrorMode == SqlErrorWithoutState) return S_OK;
    *state = SysAllocString(ProviderSqlState);
    return *state ? S_OK : E_OUTOFMEMORY;
}

static const struct ISQLErrorInfoVtbl sql_error_vtbl =
{
    sql_error_query, sql_error_addref, sql_error_release, sql_error_get_info
};
static ISQLErrorInfo MockSqlError = {&sql_error_vtbl};

static HRESULT WINAPI records_custom(IErrorRecords *iface, ULONG index, REFIID iid, IUnknown **out)
{
    *out = NULL;
    if (!index && IsEqualIID(iid, &SqlErrorInfoIid))
        return sql_error_query(&MockSqlError, iid, (void **)out);
    return S_OK;
}

static HRESULT WINAPI records_info(IErrorRecords *iface, ULONG index, LCID locale, IErrorInfo **out)
{
    if (index >= ARRAY_SIZE(ProviderRecords)) return (HRESULT)0x80040e42;
    return create_mock_error_info(ProviderErrorIid, ProviderRecords[index].Description, out);
}

static HRESULT WINAPI records_parameters(IErrorRecords *iface, ULONG index, DISPPARAMS *params)
{
    ZeroMemory(params, sizeof(*params));
    return S_OK;
}

static HRESULT WINAPI records_count(IErrorRecords *iface, ULONG *count)
{
    *count = ARRAY_SIZE(ProviderRecords);
    return S_OK;
}

static IErrorInfoVtbl error_info_vtbl =
{
    error_info_query, error_info_addref, error_info_release, error_info_guid, error_info_source,
    error_info_description, error_info_help_file, error_info_help_context
};
static IErrorRecordsVtbl records_vtbl =
{
    records_query, records_addref, records_release, records_add, records_basic, records_custom,
    records_info, records_parameters, records_count
};
static IErrorInfo MockErrorInfo = {&error_info_vtbl};
static IErrorRecords MockRecords = {&records_vtbl};

static HRESULT mock_provider_error(REFIID iid)
{
    IErrorInfo *info;

    if (UseProviderRecords)
    {
        ProviderErrorIid = iid;
        SetErrorInfo(0, &MockErrorInfo);
    }
    else if (SUCCEEDED(create_mock_error_info(iid, ProviderRecords[0].Description, &info)))
    {
        SetErrorInfo(0, info);
        IErrorInfo_Release(info);
    }
    return OLEDB_E_ERRORS_IN_COMMAND;
}

static HRESULT WINAPI rowset_open(IOpenRowset *iface, IUnknown *outer, DBID *table, DBID *index,
                                  REFIID iid, ULONG count, DBPROPSET sets[], IUnknown **out)
{
    if (out) *out = NULL;
    return mock_provider_error(&IID_IOpenRowset);
}

static BOOL EnableActionCommand, ActionCommandErrorInfo;
static PCWSTR ActionCommandText;
static HRESULT ActionTextResult, ActionExecuteResult;
static ULONG ActionCreates, ActionWrites, ActionExecutes, ActionTimeouts;
static ULONG ActionRefs = 1;
static ICommandText ActionCommand;
static ICommandProperties ActionProperties;
static ISupportErrorInfo ActionErrorSupport;

static HRESULT WINAPI action_query(ICommandText *iface, REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_ICommand) || IsEqualIID(iid, &IID_ICommandText))
        *out = iface;
    else if (IsEqualIID(iid, &IID_ICommandProperties))
        *out = &ActionProperties;
    else if (IsEqualIID(iid, &IID_ISupportErrorInfo))
        *out = &ActionErrorSupport;
    else
        return E_NOINTERFACE;
    ++ActionRefs;
    return S_OK;
}

static ULONG WINAPI action_addref(ICommandText *iface) { return ++ActionRefs; }
static ULONG WINAPI action_release(ICommandText *iface) { return --ActionRefs; }
static HRESULT WINAPI action_cancel(ICommandText *iface) { return S_OK; }

static HRESULT WINAPI action_execute(ICommandText *iface, IUnknown *outer, REFIID iid, DBPARAMS *params,
                                     DBROWCOUNT *affected, IUnknown **rowset)
{
    ++ActionExecutes;
    ok(!outer && !params && IsEqualIID(iid, &IID_NULL), "Unexpected action command inputs for IID %s\n",
       wine_dbgstr_guid(iid));
    ok(affected && rowset, "Missing provider output pointers\n");
    if (affected) *affected = 7;
    if (rowset) *rowset = NULL;
    if (ActionCommandErrorInfo) mock_provider_error(&IID_ICommand);
    return ActionExecuteResult;
}

static HRESULT WINAPI action_session(ICommandText *iface, REFIID iid, IUnknown **out)
{
    return mock_qi(iid, (void **)out);
}

static HRESULT WINAPI action_get_text(ICommandText *iface, GUID *dialect, LPOLESTR *text)
{
    *text = NULL;
    return E_NOTIMPL;
}

static HRESULT WINAPI action_set_text(ICommandText *iface, REFGUID dialect, LPCOLESTR text)
{
    ++ActionWrites;
    ok(IsEqualGUID(dialect, &DBGUID_DEFAULT), "Unexpected dialect %s\n", wine_dbgstr_guid(dialect));
    ok(ActionCommandText ? text && !wcscmp(text, ActionCommandText) : !text,
       "Unexpected provider text %s\n", wine_dbgstr_w(text));
    return ActionTextResult;
}

static ICommandTextVtbl action_vtbl =
{
    action_query, action_addref, action_release, action_cancel,
    action_execute, action_session, action_get_text, action_set_text
};
static ICommandText ActionCommand = {&action_vtbl};

static HRESULT WINAPI action_properties_query(ICommandProperties *iface, REFIID iid, void **out)
{
    return action_query(&ActionCommand, iid, out);
}

static ULONG WINAPI action_properties_addref(ICommandProperties *iface) { return action_addref(&ActionCommand); }
static ULONG WINAPI action_properties_release(ICommandProperties *iface) { return action_release(&ActionCommand); }

static HRESULT WINAPI action_properties_get(ICommandProperties *iface, ULONG count, const DBPROPIDSET ids[],
                                            ULONG *out_count, DBPROPSET **out)
{
    return props_get(&MockProps, count, ids, out_count, out);
}

static HRESULT WINAPI action_properties_set(ICommandProperties *iface, ULONG count, DBPROPSET sets[])
{
    DBPROP *property;

    ok(count == 1 && IsEqualGUID(&sets[0].guidPropertySet, &DBPROPSET_ROWSET) && sets[0].cProperties == 1,
       "Unexpected command property sets\n");
    if (count == 1 && sets[0].cProperties == 1)
    {
        property = &sets[0].rgProperties[0];
        ok(property->dwPropertyID == DBPROP_COMMANDTIMEOUT && property->dwOptions == DBPROPOPTIONS_OPTIONAL,
           "Unexpected timeout property ID %lu or option %lu\n", property->dwPropertyID, property->dwOptions);
        ok(V_VT(&property->vValue) == VT_I4 && V_I4(&property->vValue) == (ActionTimeouts ? 7 : 30),
           "Provider timeout has type %u and value %ld\n", V_VT(&property->vValue), V_I4(&property->vValue));
        ++ActionTimeouts;
    }
    return props_set(&MockProps, count, sets);
}

static ICommandPropertiesVtbl action_properties_vtbl =
{
    action_properties_query, action_properties_addref, action_properties_release,
    action_properties_get, action_properties_set
};
static ICommandProperties ActionProperties = {&action_properties_vtbl};

static HRESULT WINAPI action_support_query(ISupportErrorInfo *iface, REFIID iid, void **out)
{
    return action_query(&ActionCommand, iid, out);
}

static ULONG WINAPI action_support_addref(ISupportErrorInfo *iface) { return action_addref(&ActionCommand); }
static ULONG WINAPI action_support_release(ISupportErrorInfo *iface) { return action_release(&ActionCommand); }

static HRESULT WINAPI action_support_check(ISupportErrorInfo *iface, REFIID iid)
{
    return S_OK;
}

static ISupportErrorInfoVtbl action_support_vtbl =
{
    action_support_query, action_support_addref, action_support_release, action_support_check
};
static ISupportErrorInfo ActionErrorSupport = {&action_support_vtbl};

static HRESULT WINAPI cmd_create(IDBCreateCommand *iface, IUnknown *outer, REFIID iid, IUnknown **out)
{
    if (out) *out = NULL;
    if (EnableActionCommand)
    {
        ++ActionCreates;
        ok(!outer && IsEqualIID(iid, &IID_ICommand), "Creating the provider command requested IID %s\n",
           wine_dbgstr_guid(iid));
        return action_query(&ActionCommand, iid, (void **)out);
    }
    return mock_provider_error(&IID_IDBCreateCommand);
}

static HRESULT WINAPI source_get(IGetDataSource *iface, REFIID iid, IUnknown **out)
{
    return mock_qi(iid, (void **)out);
}

static HRESULT WINAPI persist_get(IPersist *iface, CLSID *id)
{
    *id = CLSID_ProbeProvider;
    return S_OK;
}

static HRESULT WINAPI support_check(ISupportErrorInfo *iface, REFIID iid)
{
    return IsEqualIID(iid, &IID_IOpenRowset) || IsEqualIID(iid, &IID_IDBCreateCommand) ? S_OK : S_FALSE;
}

static HRESULT WINAPI transaction_commit(ITransactionLocal *iface, BOOL retaining, DWORD tc, DWORD rm)
{
    ok(!tc && !rm, "Unexpected commit flags %#lx, %#lx\n", tc, rm);
    if (!MockTransactionLevel) return XACT_E_NOTRANSACTION;
    if (!retaining) --MockTransactionLevel;
    return S_OK;
}

static HRESULT WINAPI transaction_abort(ITransactionLocal *iface, BOID *reason, BOOL retaining, BOOL async)
{
    ok(!reason && !async, "Unexpected abort reason %p or async flag %d\n", reason, async);
    if (!MockTransactionLevel) return XACT_E_NOTRANSACTION;
    if (!retaining) --MockTransactionLevel;
    return S_OK;
}

static HRESULT WINAPI transaction_info(ITransactionLocal *iface, XACTTRANSINFO *info)
{
    if (!MockTransactionLevel) return XACT_E_NOTRANSACTION;
    ZeroMemory(info, sizeof(*info));
    info->isoLevel = MockIsolation;
    return S_OK;
}

static HRESULT WINAPI transaction_options(ITransactionLocal *iface, ITransactionOptions **options)
{
    *options = NULL;
    return E_NOTIMPL;
}

static HRESULT WINAPI transaction_start(ITransactionLocal *iface, ISOLEVEL isolation, ULONG flags,
                                        ITransactionOptions *options, ULONG *level)
{
    ok(!flags && !options, "Unexpected transaction flags %#lx or options %p\n", flags, options);
    MockIsolation = isolation;
    ++MockTransactionLevel;
    if (level) *level = MockTransactionLevel;
    return S_OK;
}

static ITransactionLocalVtbl transaction_vtbl =
{
    transaction_qi, transaction_addref, transaction_release, transaction_commit, transaction_abort,
    transaction_info, transaction_options, transaction_start
};
static ITransactionLocal MockTransaction = {&transaction_vtbl};

static IRowset SchemaRows;
static IColumnsInfo SchemaColumns;
static IRowsetInfo SchemaRowsetInfo;
static BOOL ReturnSchemaRowset;

static HRESULT schema_rows_query(REFIID iid, void **out)
{
    *out = NULL;
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IRowset)) *out = &SchemaRows;
    else if (IsEqualIID(iid, &IID_IColumnsInfo)) *out = &SchemaColumns;
    else if (IsEqualIID(iid, &IID_IRowsetInfo)) *out = &SchemaRowsetInfo;
    return *out ? S_OK : E_NOINTERFACE;
}

#define SCHEMA_ROWS_IUNKNOWN(name, type) \
static HRESULT WINAPI name##_qi(type *iface, REFIID iid, void **out) { return schema_rows_query(iid, out); } \
static ULONG WINAPI name##_addref(type *iface) { return 2; } \
static ULONG WINAPI name##_release(type *iface) { return 1; }

SCHEMA_ROWS_IUNKNOWN(schema_rows, IRowset)
SCHEMA_ROWS_IUNKNOWN(schema_columns, IColumnsInfo)
SCHEMA_ROWS_IUNKNOWN(schema_rowset_info, IRowsetInfo)

static HRESULT WINAPI schema_rows_addref_rows(IRowset *iface, DBCOUNTITEM count, const HROW rows[],
                                              DBREFCOUNT refs[], DBROWSTATUS status[])
{
    return count ? OLEDB_E_BAD_ROW_HANDLE : S_OK;
}

static HRESULT WINAPI schema_rows_data(IRowset *iface, HROW row, HACCESSOR accessor, void *data)
{
    return OLEDB_E_BAD_ROW_HANDLE;
}

static HRESULT WINAPI schema_rows_next(IRowset *iface, HCHAPTER chapter, DBROWOFFSET offset, DBROWCOUNT count,
                                       DBCOUNTITEM *returned, HROW **rows)
{
    *returned = 0;
    return OLEDB_S_END_OF_ROWSET;
}

static HRESULT WINAPI schema_rows_release_rows(IRowset *iface, DBCOUNTITEM count, const HROW rows[],
                                               DBROWOPTIONS options[], DBREFCOUNT refs[], DBROWSTATUS status[])
{
    return count ? OLEDB_E_BAD_ROW_HANDLE : S_OK;
}

static HRESULT WINAPI schema_rows_restart(IRowset *iface, HCHAPTER chapter)
{
    return S_OK;
}

static IRowsetVtbl schema_rows_vtbl = {schema_rows_qi, schema_rows_addref, schema_rows_release, schema_rows_addref_rows,
    schema_rows_data, schema_rows_next, schema_rows_release_rows, schema_rows_restart};
static IRowset SchemaRows = {&schema_rows_vtbl};

static HRESULT WINAPI schema_columns_get(IColumnsInfo *iface, DBORDINAL *count, DBCOLUMNINFO **columns, OLECHAR **strings)
{
    static const WCHAR Name[] = L"TABLE_NAME";

    *count = 0;
    *columns = CoTaskMemAlloc(sizeof(**columns));
    *strings = CoTaskMemAlloc(sizeof(Name));
    if (!*columns || !*strings)
    {
        CoTaskMemFree(*columns);
        CoTaskMemFree(*strings);
        *columns = NULL;
        *strings = NULL;
        return E_OUTOFMEMORY;
    }
    memcpy(*strings, Name, sizeof(Name));
    ZeroMemory(*columns, sizeof(**columns));
    (*columns)->pwszName = *strings;
    (*columns)->iOrdinal = 1;
    (*columns)->wType = DBTYPE_WSTR;
    (*columns)->ulColumnSize = 64;
    (*columns)->columnid.eKind = DBKIND_NAME;
    (*columns)->columnid.uName.pwszName = *strings;
    *count = 1;
    return S_OK;
}

static HRESULT WINAPI schema_columns_map(IColumnsInfo *iface, DBORDINAL count, const DBID ids[], DBORDINAL columns[])
{
    return E_NOTIMPL;
}

static IColumnsInfoVtbl schema_columns_vtbl = {schema_columns_qi, schema_columns_addref, schema_columns_release,
    schema_columns_get, schema_columns_map};
static IColumnsInfo SchemaColumns = {&schema_columns_vtbl};

static HRESULT WINAPI schema_rowset_properties(IRowsetInfo *iface, ULONG count, const DBPROPIDSET ids[],
                                               ULONG *out_count, DBPROPSET **out)
{
    return props_get(&MockProps, count, ids, out_count, out);
}

static HRESULT WINAPI schema_rowset_reference(IRowsetInfo *iface, DBORDINAL index, REFIID iid, IUnknown **out)
{
    *out = NULL;
    return E_NOINTERFACE;
}

static HRESULT WINAPI schema_rowset_specification(IRowsetInfo *iface, REFIID iid, IUnknown **out)
{
    return mock_qi(iid, (void **)out);
}

static IRowsetInfoVtbl schema_rowset_info_vtbl = {schema_rowset_info_qi, schema_rowset_info_addref, schema_rowset_info_release,
    schema_rowset_properties, schema_rowset_reference, schema_rowset_specification};
static IRowsetInfo SchemaRowsetInfo = {&schema_rowset_info_vtbl};

static HRESULT WINAPI schema_get(IDBSchemaRowset *iface, IUnknown *outer, REFGUID schema, ULONG count,
                                 const VARIANT values[], REFIID iid, ULONG property_count, DBPROPSET sets[],
                                 IUnknown **rowset)
{
    ++SchemaCalls;
    *rowset = NULL;
    ok(ExpectedSchema && IsEqualGUID(schema, ExpectedSchema), "Unexpected schema %s\n", wine_dbgstr_guid(schema));
    ok(IsEqualIID(iid, &IID_IUnknown), "Unexpected schema rowset IID %s\n", wine_dbgstr_guid(iid));
    ok(count == SchemaRestrictionCount, "Got %lu restrictions, expected %lu\n", count, SchemaRestrictionCount);
    ok(!property_count, "Got %lu rowset property sets\n", property_count);
    if (count && values)
    {
        ok(V_VT(&values[0]) == SchemaFirstType, "First restriction has type %u\n", V_VT(&values[0]));
        if (SchemaLastName)
            ok(V_VT(&values[count - 1]) == VT_BSTR && V_BSTR(&values[count - 1]) &&
               !wcscmp(V_BSTR(&values[count - 1]), SchemaLastName), "Unexpected last restriction\n");
    }
    if (ReturnSchemaRowset) return schema_rows_query(iid, (void **)rowset);
    return mock_provider_error(&IID_IDBSchemaRowset);
}

static HRESULT WINAPI schema_list(IDBSchemaRowset *iface, ULONG *count, GUID **schemas, ULONG **support)
{
    *count = 0;
    *schemas = NULL;
    *support = NULL;
    return E_NOTIMPL;
}

static IDBSchemaRowsetVtbl schema_vtbl = {schema_qi, schema_addref, schema_release, schema_get, schema_list};
static IDBSchemaRowset MockSchema = {&schema_vtbl};

static IDBInitializeVtbl init_vtbl = {init_qi, init_addref, init_release, init_noop, init_noop};
static IDBPropertiesVtbl props_vtbl = {props_qi, props_addref, props_release, props_get, props_info, props_set};
static IOpenRowsetVtbl rowset_vtbl = {rowset_qi, rowset_addref, rowset_release, rowset_open};
static IDBCreateCommandVtbl cmd_vtbl = {cmd_qi, cmd_addref, cmd_release, cmd_create};
static IGetDataSourceVtbl source_vtbl = {source_qi, source_addref, source_release, source_get};
static IPersistVtbl persist_vtbl = {persist_qi, persist_addref, persist_release, persist_get};
static ISupportErrorInfoVtbl support_vtbl = {support_qi, support_addref, support_release, support_check};
static IDBInitialize MockInit = {&init_vtbl};
static IDBProperties MockProps = {&props_vtbl};
static IOpenRowset MockRowset = {&rowset_vtbl};
static IDBCreateCommand MockCreateCommand = {&cmd_vtbl};
static IGetDataSource MockGetSource = {&source_vtbl};
static IPersist MockPersist = {&persist_vtbl};
static ISupportErrorInfo MockSupport = {&support_vtbl};

static HRESULT
WrapProviderConnection(IDispatch *Connection)
{
    ProbeConstruction *Construction;
    HRESULT hr;

    hr = IDispatch_QueryInterface(Connection, &IID_ProbeConstruction, (void **)&Construction);
    ok(hr == S_OK, "Connection construction returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = Construction->lpVtbl->Wrap(Construction, (IUnknown *)&MockInit, (IUnknown *)&MockRowset);
        ok(hr == S_OK, "Wrapping the data source and session returned %#lx\n", hr);
        Construction->lpVtbl->Release(Construction);
    }
    return hr;
}

static IDispatch *
NewProviderConnection(void)
{
    IDispatch *Connection = NewConnection();

    if (Connection && FAILED(WrapProviderConnection(Connection)))
    {
        IDispatch_Release(Connection);
        return NULL;
    }
    return Connection;
}

static void
CheckProviderText(IDispatch *Error, PWSTR Property, PCWSTR Expected)
{
    VARIANT Value;

    VariantInit(&Value);
    Invoke(Error, Property, DISPATCH_PROPERTYGET, NULL, 0, &Value, S_OK);
    ok(V_VT(&Value) == VT_BSTR &&
       (Expected ? V_BSTR(&Value) && !wcscmp(V_BSTR(&Value), Expected) : !V_BSTR(&Value)),
       "%s returned a different provider string\n", wine_dbgstr_w(Property));
    VariantClear(&Value);
}

static void
CheckProviderError(IDispatch *Error)
{
    VARIANT Number;

    VariantInit(&Number);
    Invoke(Error, L"Number", DISPATCH_PROPERTYGET, NULL, 0, &Number, S_OK);
    ok(V_VT(&Number) == VT_I4 && V_I4(&Number) == OLEDB_E_ERRORS_IN_COMMAND, "Wrong error number\n");
    VariantClear(&Number);
    CheckProviderText(Error, L"Description", L"The requested operation could not be completed.");
    CheckProviderText(Error, L"Source", L"LiberNT API test provider");
}

static void
CheckEnumeratedError(IDispatch *Errors)
{
    IEnumVARIANT *Enumerator = GetEnum(Errors);
    VARIANT Item = {0};
    ULONG Fetched = 0;
    HRESULT hr;

    if (!Enumerator)
        return;

    hr = IEnumVARIANT_Next(Enumerator, 1, &Item, &Fetched);
    ok(hr == S_OK && Fetched == 1, "Next returned %#lx and %lu items\n", hr, Fetched);
    ok(V_VT(&Item) == VT_DISPATCH && V_DISPATCH(&Item), "Enumerated error has type %u\n", V_VT(&Item));
    if (V_VT(&Item) == VT_DISPATCH && V_DISPATCH(&Item))
        CheckProviderError(V_DISPATCH(&Item));
    VariantClear(&Item);
    hr = IEnumVARIANT_Next(Enumerator, 1, &Item, &Fetched);
    ok(hr == S_FALSE && Fetched == 0, "Next at the end returned %#lx and %lu items\n", hr, Fetched);
    VariantClear(&Item);
    IEnumVARIANT_Release(Enumerator);
}

static void
TestProviderDiagnostics(void)
{
    IDispatch *Connection = NewProviderConnection(), *Errors;
    VARIANT Args[3] = {0}, Item = {0};

    if (!Connection)
        return;

    Errors = ReadErrors(Connection);
    if (Errors)
    {
        winetest_push_context("before executing");
        CheckCount(Errors, 0);
        winetest_pop_context();
        V_VT(&Args[0]) = VT_I4;
        V_I4(&Args[0]) = 1;
        V_VT(&Args[1]) = VT_ERROR;
        V_ERROR(&Args[1]) = DISP_E_PARAMNOTFOUND;
        V_VT(&Args[2]) = VT_BSTR;
        V_BSTR(&Args[2]) = SysAllocString(L"SELECT 1");
        ok(V_BSTR(&Args[2]) != NULL, "Allocating the command text failed\n");
        if (V_BSTR(&Args[2]))
        {
            VARIANT Index = {0};

            Invoke(Connection, L"Execute", DISPATCH_METHOD, Args, ARRAY_SIZE(Args), NULL, OLEDB_E_ERRORS_IN_COMMAND);
            CheckCount(Errors, 1);

            V_VT(&Index) = VT_I4;
            Invoke(Errors, L"Item", DISPATCH_PROPERTYGET, &Index, 1, &Item, S_OK);
            ok(V_VT(&Item) == VT_DISPATCH && V_DISPATCH(&Item), "Item returned type %u\n", V_VT(&Item));
            if (V_VT(&Item) == VT_DISPATCH && V_DISPATCH(&Item))
                CheckProviderError(V_DISPATCH(&Item));

            CheckEnumeratedError(Errors);
            Invoke(Errors, L"Clear", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
            winetest_push_context("after clearing Errors");
            CheckCount(Errors, 0);
            winetest_pop_context();
            if (V_VT(&Item) == VT_DISPATCH && V_DISPATCH(&Item))
                CheckProviderError(V_DISPATCH(&Item));

            Invoke(Connection, L"Execute", DISPATCH_METHOD, Args, ARRAY_SIZE(Args), NULL, OLEDB_E_ERRORS_IN_COMMAND);
            CheckCount(Errors, 1);
            Invoke(Connection, L"Execute", DISPATCH_METHOD, Args, ARRAY_SIZE(Args), NULL, OLEDB_E_ERRORS_IN_COMMAND);
            CheckCount(Errors, 1);
            Invoke(Connection, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
            winetest_push_context("after closing");
            CheckCount(Errors, 1);
            winetest_pop_context();
        }
        VariantClear(&Args[2]);
        VariantClear(&Item);
        IDispatch_Release(Errors);
    }
    IDispatch_Release(Connection);
}

static void
CheckErrorLong(IDispatch *Error, PWSTR Property, LONG Expected)
{
    VARIANT Value = {0};

    Invoke(Error, Property, DISPATCH_PROPERTYGET, NULL, 0, &Value, S_OK);
    ok(V_VT(&Value) == VT_I4 && V_I4(&Value) == Expected, "%s returned type %u and value %#lx\n",
       wine_dbgstr_w(Property), V_VT(&Value), V_I4(&Value));
    VariantClear(&Value);
}

static void
TestProviderErrorRecords(enum SqlErrorMode SqlMode)
{
    IDispatch *Connection = NewProviderConnection(), *Errors;
    VARIANT Args[3] = {0}, Index = {0}, Item = {0};
    IEnumVARIANT *Enumerator;
    HRESULT hr;
    ULONG i, Fetched;

    if (!Connection)
        return;

    Errors = ReadErrors(Connection);
    if (Errors)
    {
        V_VT(&Args[0]) = VT_I4;
        V_I4(&Args[0]) = 1;
        V_VT(&Args[1]) = VT_ERROR;
        V_ERROR(&Args[1]) = DISP_E_PARAMNOTFOUND;
        V_VT(&Args[2]) = VT_BSTR;
        V_BSTR(&Args[2]) = SysAllocString(L"SELECT 1");
        ok(V_BSTR(&Args[2]) != NULL, "Allocating the command text failed\n");
        if (V_BSTR(&Args[2]))
        {
            ProviderSqlErrorMode = SqlMode;
            UseProviderRecords = TRUE;
            Invoke(Connection, L"Execute", DISPATCH_METHOD, Args, ARRAY_SIZE(Args), NULL, ProviderRecords[1].Result);
            UseProviderRecords = FALSE;
            CheckCount(Errors, ARRAY_SIZE(ProviderRecords));
            Enumerator = GetEnum(Errors);
            V_VT(&Index) = VT_I4;
            for (i = 0; i < ARRAY_SIZE(ProviderRecords); ++i)
            {
                ULONG record = ARRAY_SIZE(ProviderRecords) - i - 1;
                LONG native = ProviderRecords[record].Native;
                PCWSTR state = NULL;

                if (!record && SqlMode != SqlErrorFailed)
                {
                    native = ProviderSqlNativeError;
                    if (SqlMode == SqlErrorWithState) state = ProviderSqlState;
                }

                V_I4(&Index) = i;
                Invoke(Errors, L"Item", DISPATCH_PROPERTYGET, &Index, 1, &Item, S_OK);
                ok(V_VT(&Item) == VT_DISPATCH && V_DISPATCH(&Item), "Error %lu returned type %u\n", i, V_VT(&Item));
                if (V_VT(&Item) == VT_DISPATCH && V_DISPATCH(&Item))
                {
                    CheckErrorLong(V_DISPATCH(&Item), L"Number", ProviderRecords[record].Result);
                    CheckErrorLong(V_DISPATCH(&Item), L"NativeError", native);
                    CheckProviderText(V_DISPATCH(&Item), L"SQLState", state);
                    CheckProviderText(V_DISPATCH(&Item), L"Description", ProviderRecords[record].Description);
                }
                VariantClear(&Item);
                if (Enumerator)
                {
                    Fetched = 0;
                    hr = IEnumVARIANT_Next(Enumerator, 1, &Item, &Fetched);
                    ok(hr == S_OK && Fetched == 1 && V_VT(&Item) == VT_DISPATCH && V_DISPATCH(&Item),
                       "Enumerating error %lu returned %#lx, %lu, type %u\n", i, hr, Fetched, V_VT(&Item));
                    if (V_VT(&Item) == VT_DISPATCH && V_DISPATCH(&Item))
                        CheckErrorLong(V_DISPATCH(&Item), L"Number", ProviderRecords[record].Result);
                    VariantClear(&Item);
                }
            }
            if (Enumerator) IEnumVARIANT_Release(Enumerator);
            Invoke(Errors, L"Clear", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
            CheckCount(Errors, 0);
        }
        VariantClear(&Args[2]);
        IDispatch_Release(Errors);
    }
    IDispatch_Release(Connection);
}

static void
CheckBeginTransaction(IDispatch *Connection, LONG Level, ISOLEVEL Isolation)
{
    VARIANT Value = {0};

    Invoke(Connection, L"BeginTrans", DISPATCH_METHOD, NULL, 0, &Value, S_OK);
    ok(V_VT(&Value) == VT_I4 && V_I4(&Value) == Level, "BeginTrans returned type %u, level %ld\n",
       V_VT(&Value), V_I4(&Value));
    ok(MockIsolation == Isolation, "Provider got isolation %#lx, expected %#lx\n",
       (ULONG)MockIsolation, (ULONG)Isolation);
    VariantClear(&Value);
}

static void
SetTransactionProperty(IDispatch *Connection, PWSTR Property, LONG Value)
{
    VARIANT Arg = {0};

    V_VT(&Arg) = VT_I4;
    V_I4(&Arg) = Value;
    Invoke(Connection, Property, DISPATCH_PROPERTYPUT, &Arg, 1, NULL, S_OK);
}

static void
TestProviderTransactions(void)
{
    IDispatch *Connection, *Errors;

    Connection = NewProviderConnection();
    if (Connection)
    {
        Invoke(Connection, L"BeginTrans", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_FEATURE_NOT_AVAILABLE);
        Invoke(Connection, L"CommitTrans", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_FEATURE_NOT_AVAILABLE);
        Invoke(Connection, L"RollbackTrans", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_FEATURE_NOT_AVAILABLE);
        IDispatch_Release(Connection);
    }

    EnableMockTransactions = TRUE;
    MockTransactionLevel = 0;
    Connection = NewProviderConnection();
    if (Connection)
    {
        Invoke(Connection, L"CommitTrans", DISPATCH_METHOD, NULL, 0, NULL, XACT_E_NOTRANSACTION);
        Invoke(Connection, L"RollbackTrans", DISPATCH_METHOD, NULL, 0, NULL, XACT_E_NOTRANSACTION);
        CheckBeginTransaction(Connection, 1, ISOLATIONLEVEL_READCOMMITTED);
        SetTransactionProperty(Connection, L"IsolationLevel", ISOLATIONLEVEL_SERIALIZABLE);
        CheckBeginTransaction(Connection, 2, ISOLATIONLEVEL_SERIALIZABLE);
        Invoke(Connection, L"CommitTrans", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        ok(MockTransactionLevel == 1, "Provider has level %lu after CommitTrans\n", MockTransactionLevel);
        Invoke(Connection, L"RollbackTrans", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        ok(!MockTransactionLevel, "Provider has level %lu after RollbackTrans\n", MockTransactionLevel);

        CheckBeginTransaction(Connection, 1, ISOLATIONLEVEL_SERIALIZABLE);
        SetTransactionProperty(Connection, L"Attributes", 0x20000);
        Invoke(Connection, L"CommitTrans", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        ok(MockTransactionLevel == 1, "CommitTrans did not retain the transaction\n");
        Invoke(Connection, L"Close", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_IN_TRANSACTION);
        CheckErrorLong(Connection, L"State", 1);

        SetTransactionProperty(Connection, L"Attributes", 0x40000);
        Invoke(Connection, L"RollbackTrans", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        ok(MockTransactionLevel == 1, "RollbackTrans did not retain the transaction\n");
        SetTransactionProperty(Connection, L"Attributes", 0);
        Invoke(Connection, L"RollbackTrans", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        ok(!MockTransactionLevel, "Provider has level %lu after the final rollback\n", MockTransactionLevel);
        Errors = ReadErrors(Connection);
        if (Errors)
        {
            CheckCount(Errors, 0);
            IDispatch_Release(Errors);
        }
        Invoke(Connection, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        IDispatch_Release(Connection);
    }
    EnableMockTransactions = FALSE;
}

static void
CheckOpenSchema(IDispatch *Connection, IDispatch *Errors, LONG Schema, VARIANT Criteria, VARIANT Id,
                const GUID *Guid, HRESULT Expected)
{
    VARIANT Args[3] = {Id, Criteria, {0}};

    V_VT(&Args[2]) = VT_I4;
    V_I4(&Args[2]) = Schema;
    SchemaCalls = 0;
    ExpectedSchema = Guid;
    Invoke(Connection, L"OpenSchema", DISPATCH_METHOD, Args, ARRAY_SIZE(Args), NULL, Expected);
    ok(SchemaCalls == (Guid ? 1 : 0), "OpenSchema %ld called the provider %lu times\n", Schema, SchemaCalls);
    if (Errors)
        CheckCount(Errors, Guid ? 1 : 0);
}

static void
TestProviderSchemas(void)
{
    static const BYTE OledbSchemaIds[] =
    {
        0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19,
        0x1a, 0x1b, 0x1e, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27,
        0x29, 0x2a, 0x2c, 0x2d, 0x2e, 0x2f, 0xb8, 0xc4, 0xc5, 0xc9,
        0x00, 0x00, 0xd8, 0xd9, 0xda, 0xdb, 0xdc, 0xdd, 0xde, 0xef,
    };
    static const BYTE LaterSchemaIds[] = {0x07, 0x08, 0x09, 0x0b};
    GUID SchemaGuid = {0, 0x5cf3, 0x11ce, {0xad, 0xe5, 0, 0xaa, 0, 0x44, 0x77, 0x3d}};
    GUID ExtendedGuid = {0, 0x8148, 0x11d0, {0x87, 0xbb, 0, 0xc0, 0x4f, 0xc3, 0x39, 0x42}};
    VARIANT Missing = {0}, Id = {0}, Criteria = {0}, Field = {0};
    IDispatch *Connection, *Errors;
    SAFEARRAYBOUND Shape[] = {{2, 0}, {2, 0}};
    LONG Index = 6;

    EnableMockSchema = TRUE;
    Connection = NewProviderConnection();
    if (!Connection)
    {
        EnableMockSchema = FALSE;
        return;
    }

    Errors = ReadErrors(Connection);
    V_VT(&Missing) = VT_ERROR;
    V_ERROR(&Missing) = DISP_E_PARAMNOTFOUND;
    for (ULONG Schema = 0; Schema < ARRAY_SIZE(OledbSchemaIds); ++Schema)
    {
        if (!OledbSchemaIds[Schema])
            continue;
        SchemaGuid.Data1 = 0xc8b52200 + OledbSchemaIds[Schema];
        CheckOpenSchema(Connection, Errors, Schema, Missing, Missing, &SchemaGuid, OLEDB_E_ERRORS_IN_COMMAND);
    }
    for (ULONG Schema = 0; Schema < ARRAY_SIZE(LaterSchemaIds); ++Schema)
    {
        ExtendedGuid.Data1 = 0xa07ccd00 + LaterSchemaIds[Schema];
        CheckOpenSchema(Connection, Errors, 40 + Schema, Missing, Missing, &ExtendedGuid, OLEDB_E_ERRORS_IN_COMMAND);
    }
    CheckOpenSchema(Connection, Errors, 999, Missing, Missing, NULL, ADO_E_INVALID_ARGUMENT);
    CheckOpenSchema(Connection, Errors, -1, Missing, Missing, NULL, ADO_E_INVALID_ARGUMENT);

    V_VT(&Id) = VT_BSTR;
    V_BSTR(&Id) = SysAllocString(L"{96F0805E-D8CA-4EF3-982C-846F4578D8BF}");
    ok(V_BSTR(&Id) != NULL, "Allocating the schema GUID failed\n");
    if (V_BSTR(&Id))
    {
        CheckOpenSchema(Connection, Errors, -1, Missing, Id, &ProviderSchema, OLEDB_E_ERRORS_IN_COMMAND);
        CheckOpenSchema(Connection, Errors, 4, Missing, Id, NULL, ADO_E_INVALID_ARGUMENT);
    }
    VariantClear(&Id);

    V_VT(&Criteria) = VT_I4;
    V_I4(&Criteria) = 3;
    SchemaRestrictionCount = 1;
    SchemaFirstType = VT_I4;
    CheckOpenSchema(Connection, Errors, 20, Criteria, Missing, &DBSCHEMA_TABLES, OLEDB_E_ERRORS_IN_COMMAND);

    V_VT(&Criteria) = VT_ARRAY | VT_VARIANT;
    V_ARRAY(&Criteria) = SafeArrayCreateVector(VT_VARIANT, 4, 3);
    V_VT(&Field) = VT_BSTR;
    V_BSTR(&Field) = SysAllocString(L"SAMPLE_TABLE");
    ok(V_ARRAY(&Criteria) && V_BSTR(&Field), "Allocating schema restrictions failed\n");
    if (V_ARRAY(&Criteria) && V_BSTR(&Field))
    {
        HRESULT hr = SafeArrayPutElement(V_ARRAY(&Criteria), &Index, &Field);
        ok(hr == S_OK, "Writing a restriction returned %#lx\n", hr);
        if (SUCCEEDED(hr))
        {
            SchemaRestrictionCount = 3;
            SchemaFirstType = VT_EMPTY;
            SchemaLastName = V_BSTR(&Field);
            CheckOpenSchema(Connection, Errors, 4, Criteria, Missing, &DBSCHEMA_COLUMNS, OLEDB_E_ERRORS_IN_COMMAND);
            SchemaLastName = NULL;
        }
    }
    VariantClear(&Field);
    ok(VariantClear(&Criteria) == S_OK, "The restrictions array remained locked\n");

    V_VT(&Criteria) = VT_ARRAY | VT_VARIANT;
    V_ARRAY(&Criteria) = SafeArrayCreate(VT_VARIANT, ARRAY_SIZE(Shape), Shape);
    ok(V_ARRAY(&Criteria) != NULL, "Allocating a two-dimensional criteria array failed\n");
    if (V_ARRAY(&Criteria))
        CheckOpenSchema(Connection, Errors, 20, Criteria, Missing, NULL, ADO_E_INVALID_ARGUMENT);
    VariantClear(&Criteria);

    Invoke(Connection, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckOpenSchema(Connection, Errors, 20, Missing, Missing, NULL, ADO_E_OBJECT_CLOSED);
    if (Errors)
        IDispatch_Release(Errors);
    IDispatch_Release(Connection);
    EnableMockSchema = FALSE;
}


static void
TestProviderSchemaRowset(void)
{
    IDispatch *Connection;
    VARIANT Args[3] = {0}, Rowset = {0}, Fields = {0}, Field = {0}, Index = {0};

    EnableMockSchema = TRUE;
    ReturnSchemaRowset = TRUE;
    Connection = NewProviderConnection();
    if (Connection)
    {
        V_VT(&Args[0]) = V_VT(&Args[1]) = VT_ERROR;
        V_ERROR(&Args[0]) = V_ERROR(&Args[1]) = DISP_E_PARAMNOTFOUND;
        V_VT(&Args[2]) = VT_I4;
        V_I4(&Args[2]) = 20;
        ExpectedSchema = &DBSCHEMA_TABLES;
        SchemaRestrictionCount = 0;
        SchemaCalls = 0;
        Invoke(Connection, L"OpenSchema", DISPATCH_METHOD, Args, ARRAY_SIZE(Args), &Rowset, S_OK);
        ok(SchemaCalls == 1, "OpenSchema called the provider %lu times\n", SchemaCalls);
        ok(V_VT(&Rowset) == VT_DISPATCH && V_DISPATCH(&Rowset), "OpenSchema returned type %u\n", V_VT(&Rowset));
        if (V_VT(&Rowset) == VT_DISPATCH && V_DISPATCH(&Rowset))
        {
            IDispatch *Recordset = V_DISPATCH(&Rowset);

            CheckErrorLong(Recordset, L"State", 1);
            CheckErrorLong(Recordset, L"CursorType", 0);
            CheckErrorLong(Recordset, L"LockType", 1);
            Invoke(Recordset, L"Fields", DISPATCH_PROPERTYGET, NULL, 0, &Fields, S_OK);
            ok(V_VT(&Fields) == VT_DISPATCH && V_DISPATCH(&Fields), "Fields returned type %u\n", V_VT(&Fields));
            if (V_VT(&Fields) == VT_DISPATCH && V_DISPATCH(&Fields))
            {
                CheckCount(V_DISPATCH(&Fields), 1);
                V_VT(&Index) = VT_I4;
                V_I4(&Index) = 0;
                Invoke(V_DISPATCH(&Fields), L"Item", DISPATCH_PROPERTYGET, &Index, 1, &Field, S_OK);
                ok(V_VT(&Field) == VT_DISPATCH && V_DISPATCH(&Field), "Field returned type %u\n", V_VT(&Field));
                if (V_VT(&Field) == VT_DISPATCH && V_DISPATCH(&Field))
                    CheckProviderText(V_DISPATCH(&Field), L"Name", L"TABLE_NAME");
            }
            VariantClear(&Field);
            VariantClear(&Fields);
        }
        VariantClear(&Rowset);
        IDispatch_Release(Connection);
    }
    ReturnSchemaRowset = FALSE;
    EnableMockSchema = FALSE;
}

static const IID ConnectionEventsIid = {0x00000400,0,0x10,{0x80,0,0,0xaa,0,0x6d,0x2e,0xa4}};
static const IID ConnectionEventsVtIid = {0x00000402,0,0x10,{0x80,0,0,0xaa,0,0x6d,0x2e,0xa4}};

struct disconnect_sink
{
    IDispatch iface;
    ULONG refs, calls;
    IDispatch *connection;
    IConnectionPoint *point;
    DWORD cookie, *remove_cookie;
    struct disconnect_sink *add_sink;
    HRESULT response;
    BOOL unwanted;
};

static void
CheckDisconnect(IDispatch *Connection, IUnknown *Sender, LONG *Status)
{
    IUnknown *actual = NULL, *expected = NULL;
    HRESULT hr;

    ok(Status && *Status == 1, "Unexpected Disconnect status\n");
    ok(Sender != NULL, "Disconnect did not supply its connection\n");
    if (Sender)
    {
        hr = IUnknown_QueryInterface(Sender, &IID_IUnknown, (void **)&actual);
        ok(hr == S_OK, "Sender identity returned %#lx\n", hr);
        hr = IDispatch_QueryInterface(Connection, &IID_IUnknown, (void **)&expected);
        ok(hr == S_OK && actual == expected, "Disconnect reported a different connection\n");
        if (actual) IUnknown_Release(actual);
        if (expected) IUnknown_Release(expected);
    }
    CheckErrorLong(Connection, L"State", 0);
}

static HRESULT WINAPI sink_query(IDispatch *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IDispatch) &&
        !IsEqualIID(iid, &ConnectionEventsIid)) return E_NOINTERFACE;
    *out = iface;
    IDispatch_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI sink_addref(IDispatch *iface)
{
    return ++CONTAINING_RECORD(iface, struct disconnect_sink, iface)->refs;
}

static ULONG WINAPI sink_release(IDispatch *iface)
{
    return --CONTAINING_RECORD(iface, struct disconnect_sink, iface)->refs;
}

static HRESULT WINAPI sink_type_count(IDispatch *iface, UINT *count) { return E_NOTIMPL; }
static HRESULT WINAPI sink_type_info(IDispatch *iface, UINT index, LCID locale, ITypeInfo **out) { return E_NOTIMPL; }

static HRESULT WINAPI sink_get_ids(IDispatch *iface, REFIID iid, LPOLESTR *names, UINT count, LCID locale, DISPID *ids)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI sink_invoke(IDispatch *iface, DISPID id, REFIID iid, LCID locale, WORD flags, DISPPARAMS *params,
                                  VARIANT *result, EXCEPINFO *exception, UINT *arg_error)
{
    struct disconnect_sink *sink = CONTAINING_RECORD(iface, struct disconnect_sink, iface);
    HRESULT hr;

    ok(id == 8 && flags == DISPATCH_METHOD && IsEqualIID(iid, &IID_NULL),
       "Unexpected notice %ld, flags %#x\n", id, flags);
    if (id != 8) return S_OK;
    ++sink->calls;
    ok(params->cArgs == 2 && !params->cNamedArgs, "Unexpected Disconnect argument count %u\n", params->cArgs);
    if (params->cArgs == 2)
    {
        VARIANT *args = params->rgvarg;

        ok(V_VT(&args[0]) == VT_UNKNOWN && V_VT(&args[1]) == (VT_I4 | VT_BYREF),
           "Disconnect argument types are %u and %u\n", V_VT(&args[0]), V_VT(&args[1]));
        if (V_VT(&args[0]) == VT_UNKNOWN && V_VT(&args[1]) == (VT_I4 | VT_BYREF))
        {
            CheckDisconnect(sink->connection, V_UNKNOWN(&args[0]), V_I4REF(&args[1]));
            if (sink->unwanted && V_I4REF(&args[1])) *V_I4REF(&args[1]) = 5;
        }
    }
    if (sink->remove_cookie && *sink->remove_cookie)
    {
        hr = IConnectionPoint_Unadvise(sink->point, *sink->remove_cookie);
        ok(hr == S_OK, "Unadvise during Disconnect returned %#lx\n", hr);
        if (SUCCEEDED(hr)) *sink->remove_cookie = 0;
    }
    if (sink->add_sink && !sink->add_sink->cookie)
    {
        hr = IConnectionPoint_Advise(sink->point, (IUnknown *)&sink->add_sink->iface, &sink->add_sink->cookie);
        ok(hr == S_OK, "Advise during Disconnect returned %#lx\n", hr);
    }
    return sink->response;
}

static IDispatchVtbl disconnect_sink_vtbl =
{
    sink_query, sink_addref, sink_release, sink_type_count, sink_type_info, sink_get_ids, sink_invoke
};

static IConnectionPoint *
FindConnectionEvents(IDispatch *Connection)
{
    IConnectionPointContainer *container, *owner = NULL;
    IConnectionPoint *point = NULL;
    HRESULT hr;
    IID iid;

    hr = IDispatch_QueryInterface(Connection, &IID_IConnectionPointContainer, (void **)&container);
    ok(hr == S_OK, "Querying the connection point container returned %#lx\n", hr);
    if (FAILED(hr)) return NULL;

    hr = IConnectionPointContainer_FindConnectionPoint(container, &ConnectionEventsIid, &point);
    ok(hr == S_OK && point, "Finding connection events returned %#lx\n", hr);
    if (point)
    {
        hr = IConnectionPoint_GetConnectionInterface(point, &iid);
        ok(hr == S_OK && IsEqualIID(&iid, &ConnectionEventsIid), "Unexpected connection point interface %#lx\n", hr);
        hr = IConnectionPoint_GetConnectionPointContainer(point, &owner);
        ok(hr == S_OK && owner == container, "Unexpected connection point owner %#lx\n", hr);
        if (owner) IConnectionPointContainer_Release(owner);
    }
    IConnectionPointContainer_Release(container);
    return point;
}

enum DisconnectMode { DisconnectBoth, DisconnectFail, DisconnectUnwanted, DisconnectRemoveSelf,
                      DisconnectRemoveOther, DisconnectAddOther };

static void
TestDisconnect(enum DisconnectMode Mode)
{
    struct disconnect_sink first = {{&disconnect_sink_vtbl}, 1}, second = {{&disconnect_sink_vtbl}, 1};
    IDispatch *connection = NewProviderConnection();
    IConnectionPoint *point;
    ULONG second_calls = Mode == DisconnectFail || Mode == DisconnectRemoveOther ? 0 : 1;
    HRESULT hr;

    if (!connection) return;
    point = FindConnectionEvents(connection);
    if (!point) goto done;

    first.connection = second.connection = connection;
    first.point = point;
    first.response = Mode == DisconnectFail ? E_FAIL : S_OK;
    first.unwanted = Mode == DisconnectUnwanted;
    if (Mode == DisconnectRemoveSelf) first.remove_cookie = &first.cookie;
    if (Mode == DisconnectRemoveOther) first.remove_cookie = &second.cookie;
    if (Mode == DisconnectAddOther) first.add_sink = &second;
    hr = IConnectionPoint_Advise(point, (IUnknown *)&first.iface, &first.cookie);
    ok(hr == S_OK && first.cookie, "Advising the first event sink returned %#lx, cookie %lu\n", hr, first.cookie);
    if (Mode != DisconnectAddOther)
    {
        hr = IConnectionPoint_Advise(point, (IUnknown *)&second.iface, &second.cookie);
        ok(hr == S_OK && second.cookie, "Advising the second event sink returned %#lx, cookie %lu\n", hr, second.cookie);
    }

    Invoke(connection, L"Close", DISPATCH_METHOD, NULL, 0, NULL, first.response);
    ok(first.calls == 1 && second.calls == second_calls, "Close notified %lu and %lu times\n", first.calls, second.calls);
    Invoke(connection, L"Close", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_OBJECT_CLOSED);
    ok(first.calls == 1 && second.calls == second_calls,
       "Close on a closed connection notified %lu and %lu times\n", first.calls, second.calls);

    if (SUCCEEDED(WrapProviderConnection(connection)))
    {
        Invoke(connection, L"Close", DISPATCH_METHOD, NULL, 0, NULL, first.response);
        ok(first.calls == (Mode == DisconnectRemoveSelf ? 1 : 2) && second.calls == 2 * second_calls,
           "Close after reopening notified %lu and %lu times\n", first.calls, second.calls);
    }
    if (first.cookie) IConnectionPoint_Unadvise(point, first.cookie);
    if (second.cookie) IConnectionPoint_Unadvise(point, second.cookie);
    IConnectionPoint_Release(point);

done:
    IDispatch_Release(connection);
    ok(first.refs == 1 && second.refs == 1, "Event sinks retained %lu and %lu references\n", first.refs, second.refs);
}

struct vtable_sink
{
    IUnknown iface;
    ULONG refs, calls;
    IDispatch *connection;
};

static HRESULT WINAPI events_vt_query(IUnknown *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &ConnectionEventsVtIid)) return E_NOINTERFACE;
    *out = iface;
    IUnknown_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI events_vt_addref(IUnknown *iface)
{
    return ++CONTAINING_RECORD(iface, struct vtable_sink, iface)->refs;
}

static ULONG WINAPI events_vt_release(IUnknown *iface)
{
    return --CONTAINING_RECORD(iface, struct vtable_sink, iface)->refs;
}

static HRESULT WINAPI events_vt_disconnect(IUnknown *iface, LONG *Status, IUnknown *Connection)
{
    struct vtable_sink *sink = CONTAINING_RECORD(iface, struct vtable_sink, iface);

    ++sink->calls;
    CheckDisconnect(sink->connection, Connection, Status);
    return S_OK;
}

static struct
{
    IUnknownVtbl base;
    void *other_events[8];
    HRESULT (WINAPI *disconnect)(IUnknown *, LONG *, IUnknown *);
} events_vt = {{events_vt_query, events_vt_addref, events_vt_release}, {NULL}, events_vt_disconnect};

static void
TestDisconnectVtable(void)
{
    struct vtable_sink sink = {{&events_vt.base}, 1};
    IConnectionPoint *point;
    DWORD cookie = 0;
    HRESULT hr;

    sink.connection = NewProviderConnection();
    if (!sink.connection) return;
    point = FindConnectionEvents(sink.connection);
    if (point)
    {
        hr = IConnectionPoint_Advise(point, &sink.iface, &cookie);
        ok(hr == S_OK && cookie, "Advising the vtable sink returned %#lx, cookie %lu\n", hr, cookie);
        Invoke(sink.connection, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        ok(sink.calls == 1, "Close notified the vtable sink %lu times\n", sink.calls);
        if (cookie) IConnectionPoint_Unadvise(point, cookie);
        IConnectionPoint_Release(point);
    }
    IDispatch_Release(sink.connection);
    ok(sink.refs == 1, "Vtable event sink retained %lu references\n", sink.refs);
}

static void
TestExecuteWithoutRecords(void)
{
    static const WCHAR update_text[] = L"UPDATE Sample SET Item = 1";
    static const struct
    {
        LONG options;
        BOOL null_text, publish_error;
        HRESULT set_text, provider, result, error_number;
        ULONG creates, writes, executes;
    } cases[] =
    {
        {0x81, FALSE, FALSE, S_OK, E_FAIL, E_FAIL, E_FAIL, 1, 1, 1},
        {0x81, FALSE, FALSE, S_OK, S_OK, S_OK, S_OK, 1, 1, 1},
        {0x80, TRUE, FALSE, S_OK, S_OK, S_OK, S_OK, 1, 1, 1},
        {0x84, FALSE, FALSE, S_OK, S_OK, S_OK, S_OK, 1, 1, 1},
        {0x88, FALSE, TRUE, S_OK, OLEDB_S_ERROR_OCCURRED, S_OK, OLEDB_S_ERROR_OCCURRED, 1, 1, 1},
        {0x81, FALSE, TRUE, S_OK, S_FALSE, S_OK, S_FALSE, 1, 1, 1},
        {0x81, FALSE, TRUE, S_OK, E_FAIL, E_FAIL, E_FAIL, 1, 1, 1},
        {0x81, FALSE, FALSE, E_FAIL, S_OK, E_FAIL, E_FAIL, 1, 1, 0},
        {0x91, FALSE, FALSE, S_OK, S_OK, ADO_E_FEATURE_NOT_AVAILABLE, S_OK, 1, 0, 0},
        {0xa1, FALSE, FALSE, S_OK, S_OK, ADO_E_INVALID_ARGUMENT, S_OK, 1, 0, 0},
        {0x82, FALSE, FALSE, S_OK, S_OK, ADO_E_INVALID_ARGUMENT, S_OK, 0, 0, 0},
        {0x481, FALSE, FALSE, S_OK, S_OK, ADO_E_INVALID_ARGUMENT, S_OK, 0, 0, 0},
    };
    IDispatch *connection = NewProviderConnection(), *errors;
    VARIANT timeout = {0};
    UINT i;

    if (!connection) return;
    errors = ReadErrors(connection);
    if (!errors)
    {
        IDispatch_Release(connection);
        return;
    }
    V_VT(&timeout) = VT_I4;
    V_I4(&timeout) = 7;
    Invoke(connection, L"CommandTimeout", DISPATCH_PROPERTYPUT, &timeout, 1, NULL, S_OK);
    EnableActionCommand = TRUE;
    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        VARIANT args[3] = {0}, affected = {0}, result = {0}, item = {0}, index = {0};

        winetest_push_context("Execute without records case %u", i);
        ActionCommandText = cases[i].null_text ? NULL : update_text;
        ActionTextResult = cases[i].set_text;
        ActionExecuteResult = cases[i].provider;
        ActionCommandErrorInfo = cases[i].publish_error;
        ActionCreates = ActionWrites = ActionExecutes = ActionTimeouts = 0;
        V_VT(&args[0]) = VT_I4;
        V_I4(&args[0]) = cases[i].options;
        V_VT(&args[1]) = VT_VARIANT | VT_BYREF;
        V_VARIANTREF(&args[1]) = &affected;
        V_VT(&affected) = VT_I4;
        V_I4(&affected) = 42;
        V_VT(&args[2]) = VT_BSTR;
        V_BSTR(&args[2]) = SysAllocString(ActionCommandText);
        Invoke(connection, L"Execute", DISPATCH_METHOD, args, ARRAY_SIZE(args), &result, cases[i].result);
        ok(V_VT(&affected) == VT_I4 && V_I4(&affected) == (SUCCEEDED(cases[i].result) ? 7 : 42),
           "Execute affected rows returned type %u and value %ld\n", V_VT(&affected), V_I4(&affected));
        if (SUCCEEDED(cases[i].result))
            ok(V_VT(&result) == VT_DISPATCH && !V_DISPATCH(&result), "Execute returned a recordset, type %u\n",
               V_VT(&result));
        ok(ActionCreates == cases[i].creates && ActionWrites == cases[i].writes &&
           ActionExecutes == cases[i].executes && ActionTimeouts == 2 * cases[i].creates,
           "Create, text, execute and timeout calls were %lu, %lu, %lu and %lu\n",
           ActionCreates, ActionWrites, ActionExecutes, ActionTimeouts);
        ok(ActionRefs == 1, "The provider command retained %lu references\n", ActionRefs);

        CheckCount(errors, cases[i].error_number != S_OK);
        if (cases[i].error_number != S_OK)
        {
            V_VT(&index) = VT_I4;
            Invoke(errors, L"Item", DISPATCH_PROPERTYGET, &index, 1, &item, S_OK);
            if (V_VT(&item) == VT_DISPATCH && V_DISPATCH(&item))
            {
                CheckErrorLong(V_DISPATCH(&item), L"Number", cases[i].error_number);
                CheckErrorLong(V_DISPATCH(&item), L"NativeError", cases[i].publish_error ? 0 : cases[i].error_number);
                CheckProviderText(V_DISPATCH(&item), L"Source",
                                  cases[i].publish_error ? L"LiberNT API test provider" : L"Provider");
            }
        }
        VariantClear(&item);
        VariantClear(&args[2]);
        VariantClear(&affected);
        VariantClear(&result);
        winetest_pop_context();
    }
    EnableActionCommand = ActionCommandErrorInfo = FALSE;
    IDispatch_Release(errors);
    IDispatch_Release(connection);
}

START_TEST(ConnectionErrors)
{
    HRESULT hr = CoInitialize(NULL);

    ok(SUCCEEDED(hr), "CoInitialize returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    TestEmptyErrors();
    TestMissingProvider();
    TestClosedTransactions();
    TestIdleCancel();
    TestProviderDiagnostics();
    winetest_push_context("SQL state and native error");
    TestProviderErrorRecords(SqlErrorWithState);
    winetest_pop_context();
    winetest_push_context("failed SQL error lookup");
    TestProviderErrorRecords(SqlErrorFailed);
    winetest_pop_context();
    winetest_push_context("native error without SQL state");
    TestProviderErrorRecords(SqlErrorWithoutState);
    winetest_pop_context();
    TestProviderTransactions();
    TestProviderSchemas();
    TestProviderSchemaRowset();
    TestExecuteWithoutRecords();
    for (enum DisconnectMode mode = DisconnectBoth; mode <= DisconnectAddOther; ++mode)
    {
        winetest_push_context("Disconnect mode %d", mode);
        TestDisconnect(mode);
        winetest_pop_context();
    }
    TestDisconnectVtable();
    CoUninitialize();
}
