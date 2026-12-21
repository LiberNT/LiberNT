/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ADO Command configuration
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <ole2.h>
#include <ocidl.h>
#include <limits.h>

#define ADO_E_INVALID_ARGUMENT ((HRESULT)0x800a0bb9)
#define ADO_E_FEATURE_NOT_AVAILABLE ((HRESULT)0x800a0cb3)
#define ADO_E_PROVIDER_NOT_FOUND ((HRESULT)0x800a0e7a)
#define ADO_E_INVALID_CONNECTION ((HRESULT)0x800a0e7d)

static const CLSID CLSID_Command = {0x00000507, 0, 0x10, {0x80, 0, 0, 0xaa, 0, 0x6d, 0x2e, 0xa4}};
static const CLSID CLSID_Connection = {0x00000514, 0, 0x10, {0x80, 0, 0, 0xaa, 0, 0x6d, 0x2e, 0xa4}};
static const CLSID CLSID_Stream = {0x00000566, 0, 0x10, {0x80, 0, 0, 0xaa, 0, 0x6d, 0x2e, 0xa4}};

static void
InvokeCommandArgs(IDispatch *Command, PWSTR Name, WORD Flags, VARIANT *Args, UINT Count, VARIANT *Result,
                  HRESULT Expected)
{
    DISPID Id, PutId = DISPID_PROPERTYPUT;
    DISPPARAMS Params = {Args, NULL, Count, 0};
    EXCEPINFO Exception = {0};
    HRESULT hr;

    hr = IDispatch_GetIDsOfNames(Command, &IID_NULL, &Name, 1, LOCALE_USER_DEFAULT, &Id);
    ok(hr == S_OK, "Lookup of %s returned %#lx\n", wine_dbgstr_w(Name), hr);
    if (FAILED(hr))
        return;

    if (Flags == DISPATCH_PROPERTYPUT || Flags == DISPATCH_PROPERTYPUTREF)
    {
        Params.rgdispidNamedArgs = &PutId;
        Params.cNamedArgs = 1;
    }

    hr = IDispatch_Invoke(Command, Id, &IID_NULL, LOCALE_USER_DEFAULT, Flags, &Params, Result, &Exception, NULL);
    ok(hr == (FAILED(Expected) ? DISP_E_EXCEPTION : Expected), "%s returned %#lx\n", wine_dbgstr_w(Name), hr);
    if (hr == DISP_E_EXCEPTION && FAILED(Expected))
    {
        if (Exception.pfnDeferredFillIn)
            Exception.pfnDeferredFillIn(&Exception);
        ok(Exception.scode == Expected, "%s reported %#lx, expected %#lx\n",
           wine_dbgstr_w(Name), Exception.scode, Expected);
    }
    SysFreeString(Exception.bstrSource);
    SysFreeString(Exception.bstrDescription);
    SysFreeString(Exception.bstrHelpFile);
}

static void
InvokeCommand(IDispatch *Command, PWSTR Name, WORD Flags, VARIANT *Arg, VARIANT *Result, HRESULT Expected)
{
    InvokeCommandArgs(Command, Name, Flags, Arg, Arg ? 1 : 0, Result, Expected);
}

static void
CheckLong(IDispatch *Command, PWSTR Name, LONG Expected)
{
    VARIANT Result;
    VariantInit(&Result);
    InvokeCommand(Command, Name, DISPATCH_PROPERTYGET, NULL, &Result, S_OK);
    ok(V_VT(&Result) == VT_I4, "%s has type %u\n", wine_dbgstr_w(Name), V_VT(&Result));
    if (V_VT(&Result) == VT_I4)
        ok(V_I4(&Result) == Expected, "%s is %ld, expected %ld\n", wine_dbgstr_w(Name), V_I4(&Result), Expected);
    VariantClear(&Result);
}

static void
TestTimeout(IDispatch *Command)
{
    static const LONG Timeouts[] = {17, 0, LONG_MAX};
    VARIANT Arg;
    UINT i;

    CheckLong(Command, L"CommandTimeout", 30);
    V_VT(&Arg) = VT_I4;
    for (i = 0; i < ARRAY_SIZE(Timeouts); ++i)
    {
        V_I4(&Arg) = Timeouts[i];
        InvokeCommand(Command, L"CommandTimeout", DISPATCH_PROPERTYPUT, &Arg, NULL, S_OK);
        CheckLong(Command, L"CommandTimeout", Timeouts[i]);
    }

    V_I4(&Arg) = -1;
    InvokeCommand(Command, L"CommandTimeout", DISPATCH_PROPERTYPUT, &Arg, NULL, ADO_E_INVALID_ARGUMENT);
    CheckLong(Command, L"CommandTimeout", LONG_MAX);
}

static void
CheckBoolean(IDispatch *Command, PWSTR Name, VARIANT_BOOL Expected)
{
    VARIANT Result;
    VariantInit(&Result);
    InvokeCommand(Command, Name, DISPATCH_PROPERTYGET, NULL, &Result, S_OK);
    ok(V_VT(&Result) == VT_BOOL, "%s has type %u\n", wine_dbgstr_w(Name), V_VT(&Result));
    if (V_VT(&Result) == VT_BOOL)
        ok(V_BOOL(&Result) == Expected, "%s is %d, expected %d\n",
           wine_dbgstr_w(Name), V_BOOL(&Result), Expected);
    VariantClear(&Result);
}

static void
TestBoolean(IDispatch *Command, PWSTR Name)
{
    static const VARIANT_BOOL Values[] = {VARIANT_TRUE, 1, VARIANT_FALSE};
    VARIANT Arg;
    UINT i;

    CheckBoolean(Command, Name, VARIANT_FALSE);
    V_VT(&Arg) = VT_BOOL;
    for (i = 0; i < ARRAY_SIZE(Values); ++i)
    {
        V_BOOL(&Arg) = Values[i];
        InvokeCommand(Command, Name, DISPATCH_PROPERTYPUT, &Arg, NULL, S_OK);
        CheckBoolean(Command, Name, Values[i] ? VARIANT_TRUE : VARIANT_FALSE);
    }
}

static void
CheckStringLen(IDispatch *Command, PWSTR Name, PCWSTR Expected, UINT Length)
{
    VARIANT Result = {0};

    InvokeCommand(Command, Name, DISPATCH_PROPERTYGET, NULL, &Result, S_OK);
    ok(V_VT(&Result) == VT_BSTR, "%s has type %u\n", wine_dbgstr_w(Name), V_VT(&Result));
    if (V_VT(&Result) == VT_BSTR)
    {
        BSTR Text = V_BSTR(&Result);
        ok(SysStringLen(Text) == Length && (!Expected || (Text && !memcmp(Text, Expected, Length * sizeof(WCHAR)))),
           "%s is %s, expected %s\n", wine_dbgstr_w(Name), wine_dbgstr_w(Text), wine_dbgstr_w(Expected));
    }
    VariantClear(&Result);
}

static void
CheckString(IDispatch *Command, PWSTR Name, PCWSTR Expected)
{
    CheckStringLen(Command, Name, Expected, Expected ? wcslen(Expected) : 0);
}

static void
PutString(IDispatch *Command, PWSTR Name, PCWSTR Value, HRESULT Expected)
{
    VARIANT Arg = {0};

    V_VT(&Arg) = VT_BSTR;
    V_BSTR(&Arg) = SysAllocString(Value);
    if (Value)
    {
        ok(V_BSTR(&Arg) != NULL, "Failed to allocate %s\n", wine_dbgstr_w(Value));
        if (!V_BSTR(&Arg))
            return;
    }
    InvokeCommand(Command, Name, DISPATCH_PROPERTYPUT, &Arg, NULL, Expected);
    VariantClear(&Arg);
}

static void
TestDialect(IDispatch *Command)
{
    static const WCHAR Default[] = L"{C8B521FB-5CF3-11CE-ADE5-00AA0044773D}";
    static const WCHAR Dialect[] = L"{5d531cb2-e6ed-11d2-b252-00c04f681b71}";
    static const WCHAR WithSuffix[] = L"{5d531cb2-e6ed-11d2-b252-00c04f681b71} suffix";
    static const WCHAR Embedded[] = L"{5d531cb2-e6ed-11d2-b252-00c04f681b71}\0suffix";
    VARIANT Arg = {0};

    CheckString(Command, L"Dialect", Default);
    PutString(Command, L"Dialect", Dialect, S_OK);
    CheckString(Command, L"Dialect", Dialect);
    PutString(Command, L"Dialect", L"not a guid", ADO_E_INVALID_ARGUMENT);
    PutString(Command, L"Dialect", L"5d531cb2-e6ed-11d2-b252-00c04f681b71", ADO_E_INVALID_ARGUMENT);
    PutString(Command, L"Dialect", L"", ADO_E_INVALID_ARGUMENT);
    PutString(Command, L"Dialect", NULL, ADO_E_INVALID_ARGUMENT);
    CheckString(Command, L"Dialect", Dialect);
    PutString(Command, L"Dialect", WithSuffix, S_OK);
    CheckString(Command, L"Dialect", WithSuffix);

    V_VT(&Arg) = VT_BSTR;
    V_BSTR(&Arg) = SysAllocStringLen(Embedded, ARRAY_SIZE(Embedded) - 1);
    ok(V_BSTR(&Arg) != NULL, "Failed to allocate a dialect with a suffix\n");
    if (V_BSTR(&Arg))
    {
        InvokeCommand(Command, L"Dialect", DISPATCH_PROPERTYPUT, &Arg, NULL, S_OK);
        CheckStringLen(Command, L"Dialect", Embedded, ARRAY_SIZE(Embedded) - 1);
        VariantClear(&Arg);
    }
}

static void
CheckCommandStream(IDispatch *Command, IUnknown *Expected)
{
    VARIANT Result = {0};

    InvokeCommand(Command, L"CommandStream", DISPATCH_PROPERTYGET, NULL, &Result, S_OK);
    ok(V_VT(&Result) == VT_UNKNOWN, "CommandStream has type %u\n", V_VT(&Result));
    if (V_VT(&Result) == VT_UNKNOWN)
        ok(V_UNKNOWN(&Result) == Expected, "CommandStream is %p, expected %p\n", V_UNKNOWN(&Result), Expected);
    VariantClear(&Result);
}

static void
TestCommandStream(IDispatch *Command)
{
    IUnknown *Stream;
    VARIANT Arg = {0};
    HRESULT hr;

    CheckCommandStream(Command, NULL);
    hr = CoCreateInstance(&CLSID_Stream, NULL, CLSCTX_INPROC_SERVER, &IID_IUnknown, (void **)&Stream);
    ok(hr == S_OK, "Creating a Stream returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    PutString(Command, L"CommandText", L"select 1", S_OK);
    V_VT(&Arg) = VT_UNKNOWN;
    V_UNKNOWN(&Arg) = Stream;
    InvokeCommand(Command, L"CommandStream", DISPATCH_PROPERTYPUTREF, &Arg, NULL, S_OK);
    CheckCommandStream(Command, Stream);
    CheckString(Command, L"CommandText", NULL);
    InvokeCommand(Command, L"CommandStream", DISPATCH_PROPERTYPUTREF, &Arg, NULL, S_OK);
    CheckCommandStream(Command, Stream);

    PutString(Command, L"CommandText", L"select 2", S_OK);
    CheckCommandStream(Command, NULL);
    CheckString(Command, L"CommandText", L"select 2");

    InvokeCommand(Command, L"CommandStream", DISPATCH_PROPERTYPUTREF, &Arg, NULL, S_OK);
    V_UNKNOWN(&Arg) = NULL;
    InvokeCommand(Command, L"CommandStream", DISPATCH_PROPERTYPUTREF, &Arg, NULL, S_OK);
    CheckCommandStream(Command, NULL);
    IUnknown_Release(Stream);
}

static void
TestCommandText(IDispatch *Command)
{
    static const WCHAR Text[] = L"A\0B";
    VARIANT Arg = {0};

    CheckString(Command, L"CommandText", NULL);
    PutString(Command, L"CommandText", L"", S_OK);
    CheckString(Command, L"CommandText", L"");

    V_VT(&Arg) = VT_BSTR;
    V_BSTR(&Arg) = SysAllocStringLen(Text, ARRAY_SIZE(Text) - 1);
    ok(V_BSTR(&Arg) != NULL, "Failed to allocate command text\n");
    if (V_BSTR(&Arg))
    {
        InvokeCommand(Command, L"CommandText", DISPATCH_PROPERTYPUT, &Arg, NULL, S_OK);
        CheckStringLen(Command, L"CommandText", Text, ARRAY_SIZE(Text) - 1);
        VariantClear(&Arg);
    }

    PutString(Command, L"CommandText", NULL, S_OK);
    CheckString(Command, L"CommandText", NULL);
}

static void
TestCommandType(IDispatch *Command)
{
    static const LONG Accepted[] = {1, 2, 4, 8};
    static const LONG Rejected[] = {-1, 0, 3, 256, 512};
    VARIANT Arg = {0};
    UINT Index;

    CheckLong(Command, L"CommandType", 8);
    V_VT(&Arg) = VT_I4;
    for (Index = 0; Index < ARRAY_SIZE(Accepted); ++Index)
    {
        V_I4(&Arg) = Accepted[Index];
        InvokeCommand(Command, L"CommandType", DISPATCH_PROPERTYPUT, &Arg, NULL, S_OK);
        CheckLong(Command, L"CommandType", Accepted[Index]);
    }
    for (Index = 0; Index < ARRAY_SIZE(Rejected); ++Index)
    {
        V_I4(&Arg) = Rejected[Index];
        InvokeCommand(Command, L"CommandType", DISPATCH_PROPERTYPUT, &Arg, NULL, ADO_E_INVALID_ARGUMENT);
        CheckLong(Command, L"CommandType", 8);
    }
}

static void
CheckNoActiveConnection(IDispatch *Command)
{
    VARIANT Result = {0};

    InvokeCommand(Command, L"ActiveConnection", DISPATCH_PROPERTYGET, NULL, &Result, S_OK);
    ok(V_VT(&Result) == VT_DISPATCH && !V_DISPATCH(&Result),
       "ActiveConnection has type %u and is %p\n", V_VT(&Result), V_DISPATCH(&Result));
    VariantClear(&Result);
}

static void
TestActiveConnection(IDispatch *Command)
{
    IDispatch *Connection;
    VARIANT Arg = {0};
    HRESULT hr;

    CheckNoActiveConnection(Command);
    hr = CoCreateInstance(&CLSID_Connection, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&Connection);
    ok(hr == S_OK, "Creating a Connection returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    V_VT(&Arg) = VT_DISPATCH;
    V_DISPATCH(&Arg) = Connection;
    InvokeCommand(Command, L"ActiveConnection", DISPATCH_PROPERTYPUTREF, &Arg, NULL, ADO_E_INVALID_CONNECTION);
    InvokeCommand(Command, L"ActiveConnection", DISPATCH_PROPERTYPUT, &Arg, NULL, ADO_E_INVALID_CONNECTION);
    V_VT(&Arg) = VT_UNKNOWN;
    V_UNKNOWN(&Arg) = (IUnknown *)Connection;
    InvokeCommand(Command, L"ActiveConnection", DISPATCH_PROPERTYPUT, &Arg, NULL, ADO_E_INVALID_CONNECTION);
    CheckNoActiveConnection(Command);
    IDispatch_Release(Connection);

    V_VT(&Arg) = VT_DISPATCH;
    V_DISPATCH(&Arg) = Command;
    InvokeCommand(Command, L"ActiveConnection", DISPATCH_PROPERTYPUT, &Arg, NULL, ADO_E_INVALID_ARGUMENT);
    V_VT(&Arg) = VT_NULL;
    InvokeCommand(Command, L"ActiveConnection", DISPATCH_PROPERTYPUT, &Arg, NULL, ADO_E_INVALID_ARGUMENT);
    V_VT(&Arg) = VT_EMPTY;
    InvokeCommand(Command, L"ActiveConnection", DISPATCH_PROPERTYPUT, &Arg, NULL, ADO_E_INVALID_ARGUMENT);
    PutString(Command, L"ActiveConnection", L"", E_FAIL);
    PutString(Command, L"ActiveConnection", L"Provider=LaneADOAbsentProvider.1;", ADO_E_PROVIDER_NOT_FOUND);
    CheckNoActiveConnection(Command);

    V_VT(&Arg) = VT_DISPATCH;
    V_DISPATCH(&Arg) = NULL;
    InvokeCommand(Command, L"ActiveConnection", DISPATCH_PROPERTYPUTREF, &Arg, NULL, S_OK);
    InvokeCommand(Command, L"ActiveConnection", DISPATCH_PROPERTYPUT, &Arg, NULL, S_OK);
    V_VT(&Arg) = VT_UNKNOWN;
    V_UNKNOWN(&Arg) = NULL;
    InvokeCommand(Command, L"ActiveConnection", DISPATCH_PROPERTYPUT, &Arg, NULL, S_OK);
    CheckNoActiveConnection(Command);
}

static void
TestExecute(IDispatch *Command)
{
    static const struct
    {
        LONG Options;
        HRESULT Expected;
    } Cases[] =
    {
        {-1, ADO_E_INVALID_CONNECTION},
        {0, ADO_E_INVALID_CONNECTION},
        {1, ADO_E_INVALID_CONNECTION},
        {145, ADO_E_INVALID_CONNECTION},
        {2048, ADO_E_INVALID_CONNECTION},
        {3, ADO_E_INVALID_ARGUMENT},
        {256, ADO_E_INVALID_ARGUMENT},
        {1152, ADO_E_INVALID_ARGUMENT},
        {3072, ADO_E_INVALID_ARGUMENT},
        {0x4000, ADO_E_INVALID_ARGUMENT},
        {1024, ADO_E_FEATURE_NOT_AVAILABLE}
    };
    VARIANT Affected = {0}, Args[3] = {0}, Result;
    UINT Index;

    V_VT(&Affected) = VT_I4;
    V_I4(&Affected) = 42;
    V_VT(&Args[2]) = VT_BYREF | VT_VARIANT;
    V_VARIANTREF(&Args[2]) = &Affected;
    V_VT(&Args[1]) = VT_ERROR;
    V_ERROR(&Args[1]) = DISP_E_PARAMNOTFOUND;
    V_VT(&Args[0]) = VT_I4;
    for (Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        V_I4(&Args[0]) = Cases[Index].Options;
        VariantInit(&Result);
        InvokeCommandArgs(Command, L"Execute", DISPATCH_METHOD, Args, ARRAY_SIZE(Args), &Result,
                          Cases[Index].Expected);
        ok(V_VT(&Affected) == VT_I4 && V_I4(&Affected) == 42,
           "Execute with options %#lx changed RecordsAffected to type %u and value %ld\n",
           Cases[Index].Options, V_VT(&Affected), V_I4(&Affected));
        VariantClear(&Result);
    }
    VariantClear(&Affected);
}

static void
TestCommandName(IDispatch *Command)
{
    static const WCHAR UnicodeName[] = L"\x0416Query9";
    static const WCHAR Embedded[] = L"Good\0Bad";
    static const PCWSTR Rejected[] =
    {
        L"9start", L"Query One", L"query.one", L"connectionstring", L"OpenSchema", L"GetTypeInfo", L"", NULL
    };
    VARIANT Arg = {0};
    UINT Index;

    CheckString(Command, L"Name", NULL);
    PutString(Command, L"Name", L"_name", S_OK);
    CheckString(Command, L"Name", L"_name");
    PutString(Command, L"Name", L"CommandText", S_OK);
    CheckString(Command, L"Name", L"CommandText");
    PutString(Command, L"Name", UnicodeName, S_OK);
    CheckString(Command, L"Name", UnicodeName);

    for (Index = 0; Index < ARRAY_SIZE(Rejected); ++Index)
    {
        PutString(Command, L"Name", Rejected[Index], ADO_E_INVALID_ARGUMENT);
        CheckString(Command, L"Name", UnicodeName);
    }

    V_VT(&Arg) = VT_BSTR;
    V_BSTR(&Arg) = SysAllocStringLen(Embedded, ARRAY_SIZE(Embedded) - 1);
    ok(V_BSTR(&Arg) != NULL, "Failed to allocate a name with an embedded NUL\n");
    if (V_BSTR(&Arg))
    {
        InvokeCommand(Command, L"Name", DISPATCH_PROPERTYPUT, &Arg, NULL, ADO_E_INVALID_ARGUMENT);
        CheckString(Command, L"Name", UnicodeName);
        VariantClear(&Arg);
    }
}

START_TEST(Command)
{
    IDispatch *Command, *Other;
    HRESULT hr;

    hr = CoInitialize(NULL);
    ok(SUCCEEDED(hr), "CoInitialize returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    hr = CoCreateInstance(&CLSID_Command, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&Command);
    ok(hr == S_OK, "Creating a Command returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        CheckLong(Command, L"State", 0);
        TestTimeout(Command);
        TestBoolean(Command, L"Prepared");
        TestBoolean(Command, L"NamedParameters");
        TestDialect(Command);
        TestCommandStream(Command);
        TestCommandText(Command);
        TestCommandType(Command);
        TestActiveConnection(Command);
        TestExecute(Command);
        TestCommandName(Command);
        InvokeCommand(Command, L"Cancel", DISPATCH_METHOD, NULL, NULL, S_OK);
        CheckLong(Command, L"State", 0);
        CheckLong(Command, L"CommandTimeout", LONG_MAX);

        hr = CoCreateInstance(&CLSID_Command, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&Other);
        ok(hr == S_OK, "Creating another Command returned %#lx\n", hr);
        if (SUCCEEDED(hr))
        {
            CheckLong(Other, L"CommandTimeout", 30);
            CheckString(Other, L"Name", NULL);
            IDispatch_Release(Other);
        }
        IDispatch_Release(Command);
    }
    CoUninitialize();
}
