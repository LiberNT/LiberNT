/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ADO connection activation and properties
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <ole2.h>
#include <oledb.h>
#include <ocidl.h>
#include <limits.h>

#define ADO_E_INVALID_ARGUMENT ((HRESULT)0x800a0bb9)
#define ADO_E_ILLEGAL_OPERATION ((HRESULT)0x800a0c93)
#define ADO_E_OBJECT_CLOSED ((HRESULT)0x800a0e78)
#define ADO_E_OBJECT_OPEN ((HRESULT)0x800a0e79)
#define ADO_E_FEATURE_NOT_AVAILABLE ((HRESULT)0x800a0cb3)
#define ADO_E_INVALID_CONNECTION ((HRESULT)0x800a0e7d)
#define OLEDB_E_ERRORS_OCCURRED ((HRESULT)0x80040e21)
#define OLEDB_S_ERROR_OCCURRED ((HRESULT)0x00040eda)

static const CLSID CLSID_Command = {0x00000507, 0, 0x10, {0x80, 0, 0, 0xaa, 0, 0x6d, 0x2e, 0xa4}};
static const CLSID CLSID_Connection = {0x00000514, 0, 0x10, {0x80, 0, 0, 0xaa, 0, 0x6d, 0x2e, 0xa4}};
static const IID IID_Connection15 = {0x00000515, 0, 0x10, {0x80, 0, 0, 0xaa, 0, 0x6d, 0x2e, 0xa4}};
static const IID IID__Connection = {0x00000550, 0, 0x10, {0x80, 0, 0, 0xaa, 0, 0x6d, 0x2e, 0xa4}};

static BOOL
ReadLong(IDispatch *Connection, PWSTR Name, LONG *Out)
{
    DISPPARAMS Params = {0};
    DISPID Id;
    VARIANT Value;
    HRESULT hr;

    hr = IDispatch_GetIDsOfNames(Connection, &IID_NULL, &Name, 1, LOCALE_USER_DEFAULT, &Id);
    ok(hr == S_OK, "Lookup of %s returned %#lx\n", wine_dbgstr_w(Name), hr);
    if (FAILED(hr))
        return FALSE;

    VariantInit(&Value);
    hr = IDispatch_Invoke(Connection, Id, &IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_PROPERTYGET, &Params, &Value, NULL, NULL);
    ok(hr == S_OK, "Reading %s returned %#lx\n", wine_dbgstr_w(Name), hr);
    ok(V_VT(&Value) == VT_I4, "%s has type %u\n", wine_dbgstr_w(Name), V_VT(&Value));
    if (SUCCEEDED(hr) && V_VT(&Value) == VT_I4)
    {
        *Out = V_I4(&Value);
        return TRUE;
    }
    VariantClear(&Value);
    return FALSE;
}

static void
CheckLong(IDispatch *Connection, PWSTR Name, LONG Expected)
{
    LONG Value;

    if (ReadLong(Connection, Name, &Value))
        ok(Value == Expected, "%s is %ld, expected %ld\n", wine_dbgstr_w(Name), Value, Expected);
}

static void
CheckPropertyResult(PWSTR Name, HRESULT Actual, HRESULT Expected, EXCEPINFO *Exception)
{
    HRESULT ExpectedInvoke = FAILED(Expected) ? DISP_E_EXCEPTION : Expected;

    ok(Actual == ExpectedInvoke, "Accessing %s returned %#lx, expected %#lx\n",
       wine_dbgstr_w(Name), Actual, ExpectedInvoke);
    if (Actual == DISP_E_EXCEPTION && FAILED(Expected))
    {
        if (Exception->pfnDeferredFillIn)
            Exception->pfnDeferredFillIn(Exception);
        ok(Exception->scode == Expected, "%s reported %#lx, expected %#lx\n",
           wine_dbgstr_w(Name), Exception->scode, Expected);
    }
    SysFreeString(Exception->bstrSource);
    SysFreeString(Exception->bstrDescription);
    SysFreeString(Exception->bstrHelpFile);
}

static void
SetProperty(IDispatch *Connection, PWSTR Name, VARIANT *Arg, HRESULT Expected)
{
    DISPID Id, Put = DISPID_PROPERTYPUT;
    EXCEPINFO Exception = {0};
    DISPPARAMS Params = {Arg, &Put, 1, 1};
    HRESULT hr;

    hr = IDispatch_GetIDsOfNames(Connection, &IID_NULL, &Name, 1, LOCALE_USER_DEFAULT, &Id);
    ok(hr == S_OK, "Lookup of %s returned %#lx\n", wine_dbgstr_w(Name), hr);
    if (FAILED(hr))
        return;

    hr = IDispatch_Invoke(Connection, Id, &IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_PROPERTYPUT, &Params, NULL, &Exception, NULL);
    CheckPropertyResult(Name, hr, Expected, &Exception);
}

static void
SetLong(IDispatch *Connection, PWSTR Name, LONG Value, HRESULT Expected)
{
    VARIANT Arg;

    VariantInit(&Arg);
    V_VT(&Arg) = VT_I4;
    V_I4(&Arg) = Value;
    SetProperty(Connection, Name, &Arg, Expected);
}

START_TEST(TransactionProperties)
{
    /* IsolationLevelEnum and XactAttributeEnum from the Windows SDK msado15_Backcompat.idl. */
    static const LONG Levels[] = {-1, 16, 256, 4096, 65536, 1048576};
    static const LONG InvalidLevels[] = {0, 1, 4097, 2097152};
    static const struct
    {
        LONG Input, Expected;
    } Attributes[] = {
        {0x20000, 0x20000}, {0x40000, 0x40000}, {0x60000, 0x60000},
        {0x10000, 0}, {0x20002, 0x20000}, {-1, 0x60000}, {0, 0}
    };
    IDispatch *Connection = NULL, *Other = NULL;
    HRESULT hr;
    UINT i;

    hr = CoInitialize(NULL);
    ok(SUCCEEDED(hr), "CoInitialize returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    hr = CoCreateInstance(&CLSID_Connection, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&Connection);
    ok(hr == S_OK && Connection, "Creating a connection returned %#lx\n", hr);
    if (!Connection)
        goto cleanup;

    CheckLong(Connection, L"IsolationLevel", 4096);
    CheckLong(Connection, L"Attributes", 0);
    for (i = 0; i < ARRAYSIZE(Levels); i++)
    {
        SetLong(Connection, L"IsolationLevel", Levels[i], S_OK);
        CheckLong(Connection, L"IsolationLevel", Levels[i]);
    }
    for (i = 0; i < ARRAYSIZE(InvalidLevels); i++)
    {
        SetLong(Connection, L"IsolationLevel", InvalidLevels[i], ADO_E_INVALID_ARGUMENT);
        CheckLong(Connection, L"IsolationLevel", 1048576);
    }
    for (i = 0; i < ARRAYSIZE(Attributes); i++)
    {
        SetLong(Connection, L"Attributes", Attributes[i].Input, S_OK);
        CheckLong(Connection, L"Attributes", Attributes[i].Expected);
    }
    CheckLong(Connection, L"IsolationLevel", 1048576);
    SetLong(Connection, L"CursorLocation", 3, S_OK);
    SetLong(Connection, L"Attributes", 0x40000, S_OK);
    SetLong(Connection, L"IsolationLevel", 256, S_OK);
    CheckLong(Connection, L"Attributes", 0x40000);
    CheckLong(Connection, L"IsolationLevel", 256);
    CheckLong(Connection, L"State", 0);

    hr = CoCreateInstance(&CLSID_Connection, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&Other);
    ok(hr == S_OK && Other, "Creating a second connection returned %#lx\n", hr);
    if (Other)
    {
        CheckLong(Other, L"IsolationLevel", 4096);
        CheckLong(Other, L"Attributes", 0);
        IDispatch_Release(Other);
    }
    IDispatch_Release(Connection);

cleanup:
    CoUninitialize();
}

START_TEST(Connection)
{
    static const IID *Interfaces[] = {&IID__Connection, &IID_Connection15, &IID_IConnectionPointContainer};
    IDispatch *Connection = NULL;
    HRESULT hr;
    UINT i;

    hr = CoInitialize(NULL);
    ok(SUCCEEDED(hr), "CoInitialize returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    hr = CoCreateInstance(&CLSID_Connection, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&Connection);
    ok(hr == S_OK && Connection != NULL, "ADODB.Connection activation returned %#lx, %p\n", hr, Connection);
    if (SUCCEEDED(hr) && Connection)
    {
        for (i = 0; i < ARRAYSIZE(Interfaces); i++)
        {
            IUnknown *Object = NULL;
            hr = IDispatch_QueryInterface(Connection, Interfaces[i], (void **)&Object);
            ok(hr == S_OK && Object, "QueryInterface(%s) returned %#lx, %p\n", wine_dbgstr_guid(Interfaces[i]), hr, Object);
            if (SUCCEEDED(hr) && Object)
                IUnknown_Release(Object);
        }
        CheckLong(Connection, L"State", 0);
        CheckLong(Connection, L"ConnectionTimeout", 15);
        CheckLong(Connection, L"CommandTimeout", 30);
        CheckLong(Connection, L"CursorLocation", 2);
        IDispatch_Release(Connection);
    }
    CoUninitialize();
}

static void
CheckTimeouts(IDispatch *Connection)
{
    static PWSTR Properties[] = {L"CommandTimeout", L"ConnectionTimeout"};
    UINT i;

    for (i = 0; i < ARRAYSIZE(Properties); ++i)
    {
        PWSTR Property = Properties[i];

        SetLong(Connection, Property, 0, S_OK);
        CheckLong(Connection, Property, 0);
        SetLong(Connection, Property, 7, S_OK);
        CheckLong(Connection, Property, 7);
        SetLong(Connection, Property, -1, ADO_E_INVALID_ARGUMENT);
        CheckLong(Connection, Property, 7);
        SetLong(Connection, Property, LONG_MAX, S_OK);
        CheckLong(Connection, Property, LONG_MAX);
        SetLong(Connection, Property, LONG_MIN, ADO_E_INVALID_ARGUMENT);
        CheckLong(Connection, Property, LONG_MAX);
    }
}

static void
CheckCursorLocation(IDispatch *Connection)
{
    UINT i;
    static const LONG Invalid[] = {0, 4, -1, 16};

    CheckLong(Connection, L"CursorLocation", 2);
    for (i = 1; i <= 3; ++i)
    {
        SetLong(Connection, L"CursorLocation", i, S_OK);
        CheckLong(Connection, L"CursorLocation", i);
    }
    for (i = 0; i < ARRAYSIZE(Invalid); ++i)
    {
        SetLong(Connection, L"CursorLocation", Invalid[i], ADO_E_INVALID_ARGUMENT);
        CheckLong(Connection, L"CursorLocation", 3);
    }
}

static void
CheckMode(IDispatch *Connection)
{
    static const LONG Invalid[] = {32, 64, 128, -1, 0x400000, 0x400001, 0x10000000};
    UINT i;

    CheckLong(Connection, L"Mode", 0);
    for (i = 0; i <= 31; ++i)
    {
        SetLong(Connection, L"Mode", i, S_OK);
        CheckLong(Connection, L"Mode", i);
    }
    for (i = 0; i < ARRAYSIZE(Invalid); ++i)
    {
        SetLong(Connection, L"Mode", Invalid[i], ADO_E_ILLEGAL_OPERATION);
        CheckLong(Connection, L"Mode", 31);
    }
}

static void
CheckString(IDispatch *Connection, PWSTR Name, PCWSTR ExpectedText, HRESULT Expected)
{
    DISPPARAMS Params = {0};
    EXCEPINFO Exception = {0};
    DISPID Id;
    VARIANT Value;
    HRESULT hr;

    hr = IDispatch_GetIDsOfNames(Connection, &IID_NULL, &Name, 1, LOCALE_USER_DEFAULT, &Id);
    ok(hr == S_OK, "Lookup of %s returned %#lx\n", wine_dbgstr_w(Name), hr);
    if (FAILED(hr))
        return;

    VariantInit(&Value);
    hr = IDispatch_Invoke(Connection, Id, &IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_PROPERTYGET, &Params, &Value, &Exception, NULL);
    CheckPropertyResult(Name, hr, Expected, &Exception);
    if (SUCCEEDED(hr) && ExpectedText)
    {
        ok(V_VT(&Value) == VT_BSTR, "%s has type %u\n", wine_dbgstr_w(Name), V_VT(&Value));
        if (V_VT(&Value) == VT_BSTR)
            ok(V_BSTR(&Value) && !wcscmp(V_BSTR(&Value), ExpectedText), "%s is %s, expected %s\n",
               wine_dbgstr_w(Name), wine_dbgstr_w(V_BSTR(&Value)), wine_dbgstr_w(ExpectedText));
    }
    VariantClear(&Value);
}

static void
SetString(IDispatch *Connection, PWSTR Name, PCWSTR Text, HRESULT Expected)
{
    VARIANT Value;

    VariantInit(&Value);
    V_VT(&Value) = VT_BSTR;
    V_BSTR(&Value) = SysAllocString(Text);
    if (Text && !V_BSTR(&Value))
    {
        ok(0, "Cannot allocate test string\n");
        return;
    }
    SetProperty(Connection, Name, &Value, Expected);
    VariantClear(&Value);
}

static void
CheckProvider(IDispatch *Connection)
{
    CheckString(Connection, L"Provider", L"MSDASQL", S_OK);
    SetString(Connection, L"Provider", L"MSDASQL.1", S_OK);
    CheckString(Connection, L"Provider", L"MSDASQL.1", S_OK);
    SetString(Connection, L"Provider", L"", ADO_E_INVALID_ARGUMENT);
    CheckString(Connection, L"Provider", L"MSDASQL.1", S_OK);
    SetString(Connection, L"Provider", NULL, ADO_E_INVALID_ARGUMENT);
    CheckString(Connection, L"Provider", L"MSDASQL.1", S_OK);
}

static void
CheckDefaultDatabase(IDispatch *Connection)
{
    CheckString(Connection, L"DefaultDatabase", NULL, ADO_E_OBJECT_CLOSED);
    SetString(Connection, L"DefaultDatabase", L"LaneA", ADO_E_OBJECT_CLOSED);
    SetString(Connection, L"DefaultDatabase", L"", ADO_E_OBJECT_CLOSED);
    SetString(Connection, L"DefaultDatabase", NULL, ADO_E_OBJECT_CLOSED);
    CheckString(Connection, L"DefaultDatabase", NULL, ADO_E_OBJECT_CLOSED);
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
static IDBProperties MockProps;
static IOpenRowset MockRowset;
static IDBCreateCommand MockCreateCommand;
static ICommandText MockCommand;
static ICommandProperties MockCommandProperties;
static BOOL EnableCommandProvider;
static ULONG CreateCommandCalls;
static LONG ProviderCommandRefs;
static ULONG ProviderTimeoutCalls;
static LONG ProviderTimeout;
static BOOL RejectProviderTimeout;
static ULONG SetCommandTextCalls, ExecuteCommandCalls;
static PCWSTR ExpectedCommandText;
static HRESULT ProviderExecuteResult;
static IGetDataSource MockGetSource;
static IPersist MockPersist;

static HRESULT mock_qi(REFIID iid, void **out)
{
    *out = NULL;
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IDBInitialize)) *out = &MockInit;
    else if (IsEqualIID(iid, &IID_IDBProperties)) *out = &MockProps;
    else if (IsEqualIID(iid, &IID_IOpenRowset)) *out = &MockRowset;
    else if (EnableCommandProvider && IsEqualIID(iid, &IID_IDBCreateCommand)) *out = &MockCreateCommand;
    else if (IsEqualIID(iid, &IID_IGetDataSource)) *out = &MockGetSource;
    else if (IsEqualIID(iid, &IID_IPersist)) *out = &MockPersist;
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
MOCK_IUNKNOWN(factory, IDBCreateCommand)
MOCK_IUNKNOWN(source, IGetDataSource)
MOCK_IUNKNOWN(persist, IPersist)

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

static HRESULT WINAPI rowset_open(IOpenRowset *iface, IUnknown *outer, DBID *table, DBID *index,
                                  REFIID iid, ULONG count, DBPROPSET sets[], IUnknown **out)
{
    if (out) *out = NULL;
    return E_NOTIMPL;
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

static HRESULT WINAPI command_qi(ICommandText *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_ICommand) || IsEqualIID(iid, &IID_ICommandText))
        *out = &MockCommand;
    else if (IsEqualIID(iid, &IID_ICommandProperties)) *out = &MockCommandProperties;
    else return E_NOINTERFACE;
    InterlockedIncrement(&ProviderCommandRefs);
    return S_OK;
}

static ULONG WINAPI command_addref(ICommandText *iface)
{
    return InterlockedIncrement(&ProviderCommandRefs);
}

static ULONG WINAPI command_release(ICommandText *iface)
{
    return InterlockedDecrement(&ProviderCommandRefs);
}

static HRESULT WINAPI command_props_qi(ICommandProperties *iface, REFIID iid, void **out)
{
    return command_qi(&MockCommand, iid, out);
}

static ULONG WINAPI command_props_addref(ICommandProperties *iface)
{
    return command_addref(&MockCommand);
}

static ULONG WINAPI command_props_release(ICommandProperties *iface)
{
    return command_release(&MockCommand);
}

static HRESULT WINAPI factory_create(IDBCreateCommand *iface, IUnknown *outer, REFIID iid, IUnknown **out)
{
    ++CreateCommandCalls;
    ok(outer == NULL, "Provider aggregation was requested\n");
    ok(IsEqualIID(iid, &IID_ICommand), "CreateCommand requested %s\n", wine_dbgstr_guid(iid));
    return command_qi(&MockCommand, iid, (void **)out);
}

static HRESULT WINAPI command_cancel(ICommandText *iface)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI command_execute(ICommandText *iface, IUnknown *outer, REFIID iid, DBPARAMS *params,
                                    DBROWCOUNT *affected, IUnknown **rowset)
{
    ++ExecuteCommandCalls;
    ok(!outer && !params, "Provider Execute received an outer object or parameters\n");
    ok(IsEqualIID(iid, &IID_NULL), "Provider Execute requested %s\n", wine_dbgstr_guid(iid));
    ok(affected && rowset, "Provider Execute omitted an output argument\n");
    if (affected) *affected = 7;
    if (rowset) *rowset = NULL;
    return ProviderExecuteResult;
}

static HRESULT WINAPI command_get_session(ICommandText *iface, REFIID iid, IUnknown **out)
{
    return mock_qi(iid, (void **)out);
}

static HRESULT WINAPI command_get_text(ICommandText *iface, GUID *dialect, OLECHAR **text)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI command_set_text(ICommandText *iface, REFGUID dialect, const OLECHAR *text)
{
    static const GUID DefaultDialect = {0xc8b521fb, 0x5cf3, 0x11ce, {0xad, 0xe5, 0, 0xaa, 0, 0x44, 0x77, 0x3d}};

    ++SetCommandTextCalls;
    ok(IsEqualGUID(dialect, &DefaultDialect), "SetCommandText dialect was %s\n", wine_dbgstr_guid(dialect));
    ok(ExpectedCommandText ? text && !wcscmp(text, ExpectedCommandText) : !text,
       "SetCommandText received %s, expected %s\n", wine_dbgstr_w(text), wine_dbgstr_w(ExpectedCommandText));
    return S_OK;
}

static HRESULT WINAPI command_get_props(ICommandProperties *iface, ULONG count, const DBPROPIDSET ids[],
                                       ULONG *out_count, DBPROPSET **sets)
{
    *out_count = 0;
    *sets = NULL;
    return E_NOTIMPL;
}

static HRESULT WINAPI command_set_props(ICommandProperties *iface, ULONG count, DBPROPSET sets[])
{
    static const GUID RowsetProperties = {0xc8b522be, 0x5cf3, 0x11ce, {0xad, 0xe5, 0, 0xaa, 0, 0x44, 0x77, 0x3d}};
    DBPROP *Property;

    ok(count == 1, "Provider SetProperties got %lu sets\n", count);
    if (count != 1)
        return E_INVALIDARG;
    ok(IsEqualGUID(&sets[0].guidPropertySet, &RowsetProperties), "Unexpected provider property set %s\n",
       wine_dbgstr_guid(&sets[0].guidPropertySet));
    ok(sets[0].cProperties == 1, "Provider SetProperties got %lu properties\n", sets[0].cProperties);
    if (sets[0].cProperties != 1)
        return E_INVALIDARG;
    Property = sets[0].rgProperties;
    ok(Property->dwPropertyID == DBPROP_COMMANDTIMEOUT && Property->dwOptions == DBPROPOPTIONS_OPTIONAL,
       "Unexpected provider property %lu with options %lu\n", Property->dwPropertyID, Property->dwOptions);
    ok(V_VT(&Property->vValue) == VT_I4, "Provider CommandTimeout had type %u\n", V_VT(&Property->vValue));
    ProviderTimeout = V_I4(&Property->vValue);
    ++ProviderTimeoutCalls;
    if (RejectProviderTimeout)
    {
        Property->dwStatus = DBPROPSTATUS_NOTSUPPORTED;
        return OLEDB_E_ERRORS_OCCURRED;
    }
    Property->dwStatus = DBPROPSTATUS_OK;
    return S_OK;
}

static IDBCreateCommandVtbl factory_vtbl = {factory_qi, factory_addref, factory_release, factory_create};
static ICommandTextVtbl command_vtbl = {command_qi, command_addref, command_release,
                                        command_cancel, command_execute, command_get_session,
                                        command_get_text, command_set_text};
static ICommandPropertiesVtbl command_props_vtbl = {command_props_qi, command_props_addref,
                                                   command_props_release, command_get_props, command_set_props};
static IDBCreateCommand MockCreateCommand = {&factory_vtbl};
static ICommandText MockCommand = {&command_vtbl};
static ICommandProperties MockCommandProperties = {&command_props_vtbl};

static IDBInitializeVtbl init_vtbl = {init_qi, init_addref, init_release, init_noop, init_noop};
static IDBPropertiesVtbl props_vtbl = {props_qi, props_addref, props_release, props_get, props_info, props_set};
static IOpenRowsetVtbl rowset_vtbl = {rowset_qi, rowset_addref, rowset_release, rowset_open};
static IGetDataSourceVtbl source_vtbl = {source_qi, source_addref, source_release, source_get};
static IPersistVtbl persist_vtbl = {persist_qi, persist_addref, persist_release, persist_get};
static IDBInitialize MockInit = {&init_vtbl};
static IDBProperties MockProps = {&props_vtbl};
static IOpenRowset MockRowset = {&rowset_vtbl};
static IGetDataSource MockGetSource = {&source_vtbl};
static IPersist MockPersist = {&persist_vtbl};

static void
CheckCommandConnection(IDispatch *Command, WORD Flags, IDispatch *Input, IDispatch *ExpectedObject, HRESULT Expected)
{
    PWSTR Name = L"ActiveConnection";
    VARIANT Arg = {0}, Result = {0};
    EXCEPINFO Exception = {0};
    DISPID Id, Put = DISPID_PROPERTYPUT;
    DISPPARAMS Params = {0};
    HRESULT hr;

    if (Flags != DISPATCH_PROPERTYGET)
    {
        V_VT(&Arg) = VT_DISPATCH;
        V_DISPATCH(&Arg) = Input;
        Params = (DISPPARAMS){&Arg, &Put, 1, 1};
    }
    hr = IDispatch_GetIDsOfNames(Command, &IID_NULL, &Name, 1, LOCALE_USER_DEFAULT, &Id);
    ok(hr == S_OK, "Looking up ActiveConnection returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    hr = IDispatch_Invoke(Command, Id, &IID_NULL, LOCALE_USER_DEFAULT, Flags, &Params, &Result, &Exception, NULL);
    CheckPropertyResult(Name, hr, Expected, &Exception);
    if (Flags == DISPATCH_PROPERTYGET)
        ok(V_VT(&Result) == VT_DISPATCH && V_DISPATCH(&Result) == ExpectedObject,
           "ActiveConnection returned an unexpected object or type %u\n", V_VT(&Result));
    VariantClear(&Result);
}

static void
ExecuteCommandWithoutRecords(IDispatch *Command, VARIANT *Affected, HRESULT Expected)
{
    enum { adCmdText = 1, adExecuteNoRecords = 128 };
    PWSTR Name = L"Execute";
    VARIANT Args[3] = {0};
    DISPPARAMS Params = {Args, NULL, ARRAY_SIZE(Args), 0};
    EXCEPINFO Exception = {0};
    DISPID Id;
    HRESULT hr;

    V_VT(&Args[0]) = VT_I4;
    V_I4(&Args[0]) = adCmdText | adExecuteNoRecords;
    V_VT(&Args[1]) = VT_ERROR;
    V_ERROR(&Args[1]) = DISP_E_PARAMNOTFOUND;
    V_VT(&Args[2]) = VT_VARIANT | VT_BYREF;
    V_VARIANTREF(&Args[2]) = Affected;
    hr = IDispatch_GetIDsOfNames(Command, &IID_NULL, &Name, 1, LOCALE_USER_DEFAULT, &Id);
    ok(hr == S_OK, "Finding Execute returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IDispatch_Invoke(Command, Id, &IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_METHOD, &Params, NULL, &Exception, NULL);
    CheckPropertyResult(Name, hr, Expected, &Exception);
}

static void
CheckCommandProviderExecute(IDispatch *Command)
{
    static const HRESULT ProviderError = (HRESULT)0x80040e14;
    VARIANT Affected = {0};
    ULONG Created = CreateCommandCalls;

    SetCommandTextCalls = ExecuteCommandCalls = 0;
    ExpectedCommandText = NULL;
    ProviderExecuteResult = S_OK;
    ExecuteCommandWithoutRecords(Command, &Affected, S_OK);
    ok(V_VT(&Affected) == VT_I4 && V_I4(&Affected) == 7, "Expected seven affected rows, got type %u value %ld\n",
       V_VT(&Affected), V_I4(&Affected));

    ExpectedCommandText = L"SELECT 1";
    SetString(Command, L"CommandText", ExpectedCommandText, S_OK);
    ExecuteCommandWithoutRecords(Command, &Affected, S_OK);
    ok(V_VT(&Affected) == VT_I4 && V_I4(&Affected) == 7, "Expected seven affected rows, got type %u value %ld\n",
       V_VT(&Affected), V_I4(&Affected));

    V_I4(&Affected) = 42;
    ProviderExecuteResult = ProviderError;
    ExecuteCommandWithoutRecords(Command, &Affected, ProviderError);
    ok(V_VT(&Affected) == VT_I4 && V_I4(&Affected) == 42, "Failed Execute changed the affected row count\n");
    ok(SetCommandTextCalls == 2, "SetCommandText ran %lu times, expected twice\n", SetCommandTextCalls);
    ok(ExecuteCommandCalls == 3, "Provider Execute ran %lu times, expected three\n", ExecuteCommandCalls);
    ok(CreateCommandCalls == Created, "Execute created another provider command\n");

    ProviderExecuteResult = S_OK;
    ExpectedCommandText = NULL;
    VariantClear(&Affected);
}

static void
CheckCommandProvider(IDispatch *Connection)
{
    IDispatch *Command = NULL, *Closed = NULL;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_Command, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&Command);
    ok(hr == S_OK, "Creating a Command returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    CreateCommandCalls = ProviderTimeoutCalls = 0;
    SetLong(Command, L"CommandTimeout", 19, S_OK);
    ok(!ProviderTimeoutCalls, "A disconnected command called the provider\n");
    CheckCommandConnection(Command, DISPATCH_PROPERTYPUTREF, Connection, NULL, ADO_E_FEATURE_NOT_AVAILABLE);
    CheckCommandConnection(Command, DISPATCH_PROPERTYPUT, Connection, NULL, ADO_E_FEATURE_NOT_AVAILABLE);
    CheckCommandConnection(Command, DISPATCH_PROPERTYGET, NULL, NULL, S_OK);
    ok(!CreateCommandCalls, "Unsupported provider created %lu commands\n", CreateCommandCalls);

    EnableCommandProvider = TRUE;
    CheckCommandConnection(Command, DISPATCH_PROPERTYPUTREF, Connection, NULL, S_OK);
    CheckCommandConnection(Command, DISPATCH_PROPERTYGET, NULL, Connection, S_OK);
    ok(ProviderCommandRefs > 0, "Bound provider command was released\n");
    ok(ProviderTimeoutCalls == 1 && ProviderTimeout == 19,
       "First binding set timeout %ld across %lu calls\n", ProviderTimeout, ProviderTimeoutCalls);
    RejectProviderTimeout = TRUE;
    CheckCommandConnection(Command, DISPATCH_PROPERTYPUT, Connection, NULL, S_OK);
    CheckCommandConnection(Command, DISPATCH_PROPERTYGET, NULL, Connection, S_OK);
    ok(CreateCommandCalls == 2, "Supported provider created %lu commands\n", CreateCommandCalls);
    ok(ProviderTimeoutCalls == 2 && ProviderTimeout == 19,
       "Rebinding set timeout %ld across %lu calls\n", ProviderTimeout, ProviderTimeoutCalls);
    SetLong(Command, L"CommandTimeout", 21, S_OK);
    CheckLong(Command, L"CommandTimeout", 21);
    ok(ProviderTimeoutCalls == 3 && ProviderTimeout == 21,
       "Setting CommandTimeout set timeout %ld across %lu calls\n", ProviderTimeout, ProviderTimeoutCalls);
    RejectProviderTimeout = FALSE;

    hr = CoCreateInstance(&CLSID_Connection, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&Closed);
    ok(hr == S_OK, "Creating a closed Connection returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        CheckCommandConnection(Command, DISPATCH_PROPERTYPUTREF, Closed, NULL, ADO_E_INVALID_CONNECTION);
        CheckCommandConnection(Command, DISPATCH_PROPERTYPUT, Closed, NULL, ADO_E_INVALID_CONNECTION);
        CheckCommandConnection(Command, DISPATCH_PROPERTYGET, NULL, Connection, S_OK);
        IDispatch_Release(Closed);
    }
    EnableCommandProvider = FALSE;
    CheckCommandConnection(Command, DISPATCH_PROPERTYPUTREF, Connection, NULL, ADO_E_FEATURE_NOT_AVAILABLE);
    CheckCommandConnection(Command, DISPATCH_PROPERTYGET, NULL, NULL, S_OK);
    ok(!ProviderCommandRefs, "Failed reassignment left %ld provider references\n", ProviderCommandRefs);

    EnableCommandProvider = TRUE;
    CheckCommandConnection(Command, DISPATCH_PROPERTYPUT, Connection, NULL, S_OK);
    CheckCommandConnection(Command, DISPATCH_PROPERTYGET, NULL, Connection, S_OK);
    ok(CreateCommandCalls == 3, "Supported provider created %lu commands after reassignment\n", CreateCommandCalls);
    CheckCommandProviderExecute(Command);
    CheckCommandConnection(Command, DISPATCH_PROPERTYPUTREF, NULL, NULL, S_OK);
    CheckCommandConnection(Command, DISPATCH_PROPERTYGET, NULL, NULL, S_OK);
    ok(!ProviderCommandRefs, "Clearing the connection left %ld provider references\n", ProviderCommandRefs);

    CheckCommandConnection(Command, DISPATCH_PROPERTYPUTREF, Connection, NULL, S_OK);
    IDispatch_Release(Command);
    ok(!ProviderCommandRefs, "Releasing the command left %ld provider references\n", ProviderCommandRefs);
    EnableCommandProvider = FALSE;
}

static HRESULT
CloseProbeConnection(IDispatch *Connection)
{
    PWSTR Name = L"Close";
    DISPPARAMS Params = {0};
    DISPID Id;
    HRESULT hr;

    hr = IDispatch_GetIDsOfNames(Connection, &IID_NULL, &Name, 1, LOCALE_USER_DEFAULT, &Id);
    ok(hr == S_OK, "Finding Close returned %#lx\n", hr);
    if (FAILED(hr))
        return hr;
    hr = IDispatch_Invoke(Connection, Id, &IID_NULL, LOCALE_USER_DEFAULT,
                          DISPATCH_METHOD, &Params, NULL, NULL, NULL);
    ok(hr == S_OK, "Closing the connection returned %#lx\n", hr);
    return hr;
}

static void
CheckCommandProviderClose(IDispatch *Connection, ProbeConstruction *Construction)
{
    IDispatch *Commands[2] = {0};
    HRESULT hr;
    UINT i;

    EnableCommandProvider = TRUE;
    for (i = 0; i < ARRAY_SIZE(Commands); ++i)
    {
        hr = CoCreateInstance(&CLSID_Command, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&Commands[i]);
        ok(hr == S_OK, "Creating command %u returned %#lx\n", i, hr);
        if (Commands[i])
            CheckCommandConnection(Commands[i], DISPATCH_PROPERTYPUTREF, Connection, NULL, S_OK);
    }
    if (SUCCEEDED(CloseProbeConnection(Connection)))
    {
        ok(!ProviderCommandRefs, "Closing the connection left %ld provider references\n", ProviderCommandRefs);
        for (i = 0; i < ARRAY_SIZE(Commands); ++i)
        {
            if (Commands[i])
                CheckCommandConnection(Commands[i], DISPATCH_PROPERTYGET, NULL, NULL, S_OK);
        }
        hr = Construction->lpVtbl->Wrap(Construction, (IUnknown *)&MockInit, (IUnknown *)&MockRowset);
        ok(hr == S_OK, "Reopening the connection returned %#lx\n", hr);
        if (SUCCEEDED(hr))
        {
            for (i = 0; i < ARRAY_SIZE(Commands); ++i)
            {
                if (Commands[i])
                    CheckCommandConnection(Commands[i], DISPATCH_PROPERTYGET, NULL, NULL, S_OK);
            }
            CloseProbeConnection(Connection);
        }
    }
    for (i = 0; i < ARRAY_SIZE(Commands); ++i)
    {
        if (Commands[i])
            IDispatch_Release(Commands[i]);
    }
    EnableCommandProvider = FALSE;
}

static void
CheckOpenConfiguration(void)
{
    IDispatch *Connection;
    ProbeConstruction *Construction;
    LONG Timeout, Mode;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_Connection, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&Connection);
    ok(hr == S_OK, "Creating a connection returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    hr = IDispatch_QueryInterface(Connection, &IID_ProbeConstruction, (void **)&Construction);
    ok(hr == S_OK, "Connection construction returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = Construction->lpVtbl->Wrap(Construction, (IUnknown *)&MockInit, (IUnknown *)&MockRowset);
        ok(hr == S_OK, "Wrapping the local data source and session returned %#lx\n", hr);
        if (FAILED(hr))
        {
            Construction->lpVtbl->Release(Construction);
            IDispatch_Release(Connection);
            return;
        }
        CheckLong(Connection, L"State", 1);
        CheckCommandProvider(Connection);
        if (ReadLong(Connection, L"ConnectionTimeout", &Timeout) && ReadLong(Connection, L"Mode", &Mode))
        {
            SetLong(Connection, L"ConnectionTimeout", Timeout != 11 ? 11 : 12, ADO_E_OBJECT_OPEN);
            CheckLong(Connection, L"ConnectionTimeout", Timeout);
            SetLong(Connection, L"Mode", Mode != 1 ? 1 : 2, ADO_E_OBJECT_OPEN);
            CheckLong(Connection, L"Mode", Mode);
        }
        CheckCommandProviderClose(Connection, Construction);
        Construction->lpVtbl->Release(Construction);
        CheckLong(Connection, L"State", 0);
        SetLong(Connection, L"ConnectionTimeout", 11, S_OK);
        CheckLong(Connection, L"ConnectionTimeout", 11);
        SetLong(Connection, L"Mode", 1, S_OK);
        CheckLong(Connection, L"Mode", 1);
    }
    IDispatch_Release(Connection);
}

START_TEST(ConnectionConfiguration)
{
    IDispatch *Connection = NULL, *Other = NULL;
    HRESULT hr;

    hr = CoInitialize(NULL);
    ok(SUCCEEDED(hr), "CoInitialize returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    hr = CoCreateInstance(&CLSID_Connection, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&Connection);
    ok(hr == S_OK && Connection, "Creating a connection returned %#lx\n", hr);
    if (Connection)
    {
        CheckTimeouts(Connection);
        CheckDefaultDatabase(Connection);
        CheckProvider(Connection);
        CheckMode(Connection);
        CheckCursorLocation(Connection);
        IDispatch_Release(Connection);
    }

    hr = CoCreateInstance(&CLSID_Connection, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&Other);
    ok(hr == S_OK && Other, "Creating another connection returned %#lx\n", hr);
    if (Other)
    {
        CheckLong(Other, L"CommandTimeout", 30);
        CheckLong(Other, L"ConnectionTimeout", 15);
        CheckLong(Other, L"CursorLocation", 2);
        CheckLong(Other, L"Mode", 0);
        CheckString(Other, L"Provider", L"MSDASQL", S_OK);
        IDispatch_Release(Other);
    }
    CheckOpenConfiguration();
    CoUninitialize();
}
