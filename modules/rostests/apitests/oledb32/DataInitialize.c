/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for IDataInitialize of MSDAINITIALIZE and DataLinks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "Provider.h"

#define P L"Provider=" PROVIDER_PROGID

#ifdef _WIN64
#define HANDLE_PROPERTY L"Window Handle=20:5;"
#else
#define HANDLE_PROPERTY L"Window Handle=3:5;"
#endif

static const struct
{
    const WCHAR *String;
    HRESULT Status;
    const WCHAR *Properties;
} Strings[] =
{
    { P, S_OK, L"" },
    { P L";", S_OK, L"" },
    { P L";Data Source=x;User ID=u;Password=p", S_OK, L"Data Source=8:x;User ID=8:u;Password=8:p;" },
    { L"provider=" PROVIDER_PROGID L";data source=x", S_OK, L"Data Source=8:x;" },
    { L"Data Source=x;" P, S_OK, L"Data Source=8:x;" },
    { P L";Data Source = x y ;User ID= u", S_OK, L"Data Source=8:x y;User ID=8:u;" },
    { P L";\r\n Data Source=\tx\r\n", S_OK, L"Data Source=8:x;" },
    { L"Provider = " PROVIDER_PROGID L" ;Data Source=x", S_OK, L"Data Source=8:x;" },
    { L"Provider=\"" PROVIDER_PROGID L"\";Data Source=x", S_OK, L"Data Source=8:x;" },
    { P L";Data Source=\"a;b\"", S_OK, L"Data Source=8:a;b;" },
    { P L";Data Source='a;b'", S_OK, L"Data Source=8:a;b;" },
    { P L";Data Source=\"a\"\"b\"", S_OK, L"Data Source=8:a\"b;" },
    { P L";Data Source='a''b'", S_OK, L"Data Source=8:a'b;" },
    { P L";Data Source='a\"b'", S_OK, L"Data Source=8:a\"b;" },
    { P L";Data Source= \"a;b\" ;User ID=u", S_OK, L"Data Source=8:a;b;User ID=8:u;" },
    { P L";Data Source=a\"b", S_OK, L"Data Source=8:a\"b;" },
    { P L";Data Source=a=b", S_OK, L"Data Source=8:a=b;" },
    { P L";Data Source=", S_OK, L"Data Source=0:(none);" },
    { P L";Data Source=;User ID=u", S_OK, L"Data Source=0:(none);User ID=8:u;" },
    { P L";Data Source=\"\"", S_OK, L"Data Source=8:;" },
    { P L";;;User ID=u", S_OK, L"User ID=8:u;" },
    { P L";Data Source=x;Data Source=y", S_OK, L"Data Source=8:y;" },
    { P L";Data Source=x;Data Source=", S_OK, L"Data Source=0:(none);" },
    { P L";Data Source=\"a", DB_E_BADINITSTRING, L"" },
    { P L";Data Source=\"a\"junk", DB_E_BADINITSTRING, L"" },
    { P L";Data Source", DB_E_BADINITSTRING, L"" },
    { P L";=x", DB_E_BADINITSTRING, L"" },

    { P L";Unknown=1", S_OK, L"Extended Properties=8:Unknown=1;" },
    { P L";Unknown=1;Other=\"a;b\"", S_OK, L"Extended Properties=8:Unknown=1;Other=\"a;b\";" },
    { P L";Unknown = 1 ;Z=2", S_OK, L"Extended Properties=8:Unknown = 1 ;Z=2;" },
    { P L";Unknown=", S_OK, L"Extended Properties=8:Unknown=;" },
    { P L";a;b=c", S_OK, L"Extended Properties=8:a;b=c;" },
    { P L";Data==Source=x", S_OK, L"Extended Properties=8:Data==Source=x;" },
    { P L";Extended Properties=\"a=1;b=2\"", S_OK, L"Extended Properties=8:a=1;b=2;" },
    { P L";Extended Properties=a;Extended Properties=b", S_OK, L"Extended Properties=8:b;" },
    { P L";Extended Properties=\"a=1\";Unknown=2", S_OK, L"Extended Properties=8:Unknown=2;a=1;" },
    { P L";Unknown=2;Extended Properties=\"a=1\"", S_OK, L"Extended Properties=8:Unknown=2;a=1;" },

    { P L";Test:Number=5", S_OK, L"*Test:Number=3:5;" },
    { P L";Test:Number=", S_OK, L"*Test:Number=0:(none);" },
    { P L";Test:Number=abc", DB_E_BADINITSTRING, L"" },
    { P L";test:text=hello", S_OK, L"*Test:Text=8:hello;" },
    { P L";Test:Flag=True", S_OK, L"*Test:Flag=11:-1;" },
    { P L";Test:Flag=junk", DB_E_BADINITSTRING, L"" },

    { P L";Mode=Read", S_OK, L"Mode=3:1;" },
    { P L";Mode=\"Read\"", S_OK, L"Mode=3:1;" },
    { P L";Mode=ReadWrite", S_OK, L"Mode=3:3;" },
    { P L";Mode=read|WRITE", S_OK, L"Mode=3:3;" },
    { P L";Mode=Read | Write", S_OK, L"Mode=3:3;" },
    { P L";Mode=Read|", S_OK, L"Mode=3:1;" },
    { P L";Mode=Share Deny None|Read", S_OK, L"Mode=3:17;" },
    { P L";Mode=Readwrite|Share Exclusive", S_OK, L"Mode=3:15;" },
    { P L";Mode=3", S_OK, L"Mode=3:3;" },
    { P L";Mode=0x3", S_OK, L"Mode=3:3;" },
    { P L";Mode=1|2", S_OK, L"Mode=3:3;" },
    { P L";Mode=", S_OK, L"Mode=0:(none);" },
    { P L";Mode=Junk", DB_E_BADINITSTRING, L"" },
    { P L";Mode=0123456789012345678901234567890123456789012345678901234567890123456789", DB_E_BADINITSTRING, L"" },

    { P L";Persist Security Info=True", S_OK, L"Persist Security Info=11:-1;" },
    { P L";Persist Security Info=\"True\"", S_OK, L"Persist Security Info=11:-1;" },
    { P L";Persist Security Info= -1", S_OK, L"Persist Security Info=11:-1;" },
    { P L";Persist Security Info=0", S_OK, L"Persist Security Info=11:0;" },
    { P L";Persist Security Info=", S_OK, L"Persist Security Info=0:(none);" },
    { P L";Persist Security Info=1", DB_E_BADINITSTRING, L"" },
    { P L";Persist Security Info=yes", DB_E_BADINITSTRING, L"" },
    { P L";Persist Security Info=\"\"", DB_E_BADINITSTRING, L"" },

    { P L";Connect Timeout=15", S_OK, L"Connect Timeout=3:15;" },
    { P L";Connect Timeout=0x10", S_OK, L"Connect Timeout=3:16;" },
    { P L";Connect Timeout=+5", S_OK, L"Connect Timeout=3:5;" },
    { P L";Connect Timeout=-1", S_OK, L"Connect Timeout=3:-1;" },
    { P L";Connect Timeout=abc", DB_E_BADINITSTRING, L"" },
    { P L";Connect Timeout=1.6", DB_E_BADINITSTRING, L"" },
    { P L";Connect Timeout=1 2", DB_E_BADINITSTRING, L"" },
    { P L";Connect Timeout=\"\"", DB_E_BADINITSTRING, L"" },
    { P L";Connect Timeout=4294967296", DB_E_BADINITSTRING, L"" },
    { P L";Prompt=Prompt", S_OK, L"Prompt=2:1;" },
    { P L";Prompt=Complete", S_OK, L"Prompt=2:2;" },
    { P L";Prompt=CompleteRequired", S_OK, L"Prompt=2:3;" },
    { P L";Prompt=NoPrompt", S_OK, L"Prompt=2:4;" },
    { P L";Prompt=2", S_OK, L"Prompt=2:2;" },
    { P L";Prompt=Junk", DB_E_BADINITSTRING, L"" },
    { P L";Prompt=99999", DB_E_BADINITSTRING, L"" },
    { P L";Locale Identifier=1033", S_OK, L"Locale Identifier=3:1033;" },
    { P L";Integrated Security=SSPI", S_OK, L"Integrated Security=8:SSPI;" },
    { P L";Initial Catalog=c", S_OK, L"Initial Catalog=8:c;" },
    { P L";Window Handle=5", S_OK, HANDLE_PROPERTY },
    { P L";OLE DB Services=-4", S_OK, L"OLE DB Services=3:-4;" },
    { P L";OLE DB Services=EnableAll", S_OK, L"OLE DB Services=3:-1;" },
    { P L";Impersonation Level=Impersonate", S_OK, L"Impersonation Level=3:2;" },
    { P L";Impersonation Level=Junk", DB_E_BADINITSTRING, L"" },
    { P L";Protection Level=Pkt Privacy", S_OK, L"Protection Level=3:5;" },

    { P L";General Timeout=5", DB_E_ERRORSOCCURRED, L"" },
    { P L";Location=here", DB_E_ERRORSOCCURRED, L"" },
    { P L";Bind Flags=1", DB_E_ERRORSOCCURRED, L"" },
    { P L";Data Source=reject", DB_E_ERRORSOCCURRED, L"Data Source=8:reject;" },
    { P L";Data Source=reject;User ID=u", DB_E_ERRORSOCCURRED, L"Data Source=8:reject;User ID=8:u;" },
    { P L";Test:Text=reject;User ID=u", DB_E_ERRORSOCCURRED, L"User ID=8:u;*Test:Text=8:reject;" },

    { L"Provider=", DB_E_BADINITSTRING, L"" },
    { L"Provider=;", DB_E_BADINITSTRING, L"" },
    { L"Provider=Nothing.Here", REGDB_E_CLASSNOTREG, L"" },
    { L"Provider=" PROVIDER_CLSID, REGDB_E_CLASSNOTREG, L"" },
    { L"Provider=MSDAENUM", E_NOINTERFACE, L"" },
    { L"Provider=Nothing.Here;" P, S_OK, L"" },
    { P L";Provider=Nothing.Here", REGDB_E_CLASSNOTREG, L"" },
};

static void Test_Services(IDataInitialize *Data)
{
    static const struct
    {
        const WCHAR *String;
        HRESULT Status;
        const WCHAR *Text;
    } Tests[] =
    {
        { L"Provider=" OTHER_PROGID L";OLE DB Services=-4", DB_E_ERRORSOCCURRED, NULL },
        { L"Provider=" OTHER_PROGID L";Persist Security Info=True", DB_E_ERRORSOCCURRED, NULL },
        { L"Provider=" OTHER_PROGID L";Locale Identifier=1033", S_OK, NULL },
        { L"Provider=" SERVICES_PROGID L";OLE DB Services=-4;Data Source=x", S_OK, L"Data Source=x" },
        { L"ole db services=-13;Provider=" SERVICES_PROGID L";Data Source=x", S_OK, L"Data Source=x" },
        { L"Provider=" SERVICES_PROGID L";OLE DB Services=EnableAll;Data Source=x", S_OK, L"Data Source=x" },
        { L"Provider=" SERVICES_PROGID L";OLE DB Services=;Data Source=x", S_OK, L"Data Source=x" },
        { L"Provider=" SERVICES_PROGID L";Persist Security Info=True;Data Source=x", S_OK, NULL },
        { L"Provider=" SERVICES_PROGID L";Locale Identifier=1033", S_OK,
          L"Extended Properties=\"Locale Identifier=1033\"" },
        { L"Provider=" SERVICES_PROGID L";OLE DB Services=Junk", DB_E_BADINITSTRING, NULL },
        { L"Provider=" SERVICES_PROGID L";OLE DB Services=\"\"", DB_E_BADINITSTRING, NULL },
        { L"Provider=" SERVICES_PROGID L";OLE DB Services=-4;OLE DB Services=Junk", DB_E_BADINITSTRING, NULL },
        { L"Provider=" SERVICES_PROGID L";OLE DB Services=Junk;OLE DB Services=-4;Data Source=x", S_OK, L"Data Source=x" },
        { L"Provider=" SERVICES_PROGID L";Persist Security Info=Junk", DB_E_BADINITSTRING, NULL },
        { L"Provider=" SERVICES_PROGID L";General Timeout=5", DB_E_ERRORSOCCURRED, NULL },
        { L"Provider=" SERVICES_PROGID L";OLE DB Services=-4;Location=here", DB_E_ERRORSOCCURRED, NULL },
    };
    IUnknown *Source;
    WCHAR *Text;
    HRESULT Status;
    ULONG i;

    Provider_Limit(TRUE);
    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        Provider_Reset();
        Source = NULL;
        Status = IDataInitialize_GetDataSource(Data, NULL, CLSCTX_INPROC_SERVER, Tests[i].String,
                                               &IID_IDBInitialize, &Source);
        ok(Status == Tests[i].Status, "%ls: got 0x%08lx, expected 0x%08lx\n",
           Tests[i].String, Status, Tests[i].Status);
        ok(!Source == FAILED(Tests[i].Status), "%ls: got %p\n", Tests[i].String, Source);
        if (Source && Tests[i].Text)
        {
            Text = NULL;
            Status = IDataInitialize_GetInitializationString(Data, Source, TRUE, &Text);
            ok(Status == S_OK, "%ls: got 0x%08lx\n", Tests[i].String, Status);
            ok(Text && wcschr(Text, ';') && !wcscmp(wcschr(Text, ';') + 1, Tests[i].Text), "%ls: got \"%ls\"\n",
               Tests[i].String, Text ? Text : L"(null)");
            CoTaskMemFree(Text);
        }
        if (Source)
            IUnknown_Release(Source);
    }
    Provider_Limit(FALSE);
}

static void Test_GetDataSource(IDataInitialize *Data)
{
    static const struct
    {
        const WCHAR *String;
        HRESULT Status;
        const WCHAR *Properties;
    } Existing[] =
    {
        { P L";Data Source=x", S_OK, L"Data Source=8:x;" },
        { L"Data Source=x;Unknown=1;Test:Number=5", S_OK,
          L"Data Source=8:x;Extended Properties=8:Unknown=1;*Test:Number=3:5;" },
        { L"Provider=" OTHER_PROGID L";Data Source=x", DB_E_MISMATCHEDPROVIDER, L"" },
        { L"Provider=Nothing.Here", REGDB_E_CLASSNOTREG, L"" },
        { L"", S_OK, L"" },
        { NULL, E_INVALIDARG, L"" },
    };
    IDBProperties *Properties;
    IErrorInfo *Error;
    IUnknown *Source, *Created;
    HRESULT Status;
    BSTR Text;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Strings); i++)
    {
        Provider_Reset();
        SetErrorInfo(0, NULL);
        Source = NULL;
        Status = IDataInitialize_GetDataSource(Data, NULL, CLSCTX_INPROC_SERVER, Strings[i].String,
                                               &IID_IDBInitialize, &Source);
        ok(Status == Strings[i].Status, "%ls: got 0x%08lx, expected 0x%08lx\n",
           Strings[i].String, Status, Strings[i].Status);
        ok(!wcscmp(Provider_Log(), Strings[i].Properties), "%ls: got \"%ls\", expected \"%ls\"\n",
           Strings[i].String, Provider_Log(), Strings[i].Properties);
        ok(!Source == FAILED(Strings[i].Status), "%ls: got %p\n", Strings[i].String, Source);
        if (Source)
            IUnknown_Release(Source);
        if (FAILED(Strings[i].Status))
        {
            Error = NULL;
            Status = GetErrorInfo(0, &Error);
            ok(Status == S_OK, "%ls: GetErrorInfo returned 0x%08lx\n", Strings[i].String, Status);
            if (Error)
            {
                Text = NULL;
                Status = IErrorInfo_GetDescription(Error, &Text);
                ok(Status == S_OK && SysStringLen(Text), "%ls: no description, 0x%08lx\n", Strings[i].String, Status);
                SysFreeString(Text);
                Text = NULL;
                Status = IErrorInfo_GetSource(Error, &Text);
                ok(Status == S_OK && SysStringLen(Text), "%ls: no source, 0x%08lx\n", Strings[i].String, Status);
                SysFreeString(Text);
                IErrorInfo_Release(Error);
            }
        }
    }

    Source = Provider_Get();
    for (i = 0; i < ARRAYSIZE(Existing); i++)
    {
        Provider_Reset();
        Created = Source;
        Status = IDataInitialize_GetDataSource(Data, NULL, CLSCTX_INPROC_SERVER, Existing[i].String,
                                               &IID_IDBInitialize, &Created);
        ok(Status == Existing[i].Status, "%lu: got 0x%08lx, expected 0x%08lx\n", i, Status, Existing[i].Status);
        ok(!wcscmp(Provider_Log(), Existing[i].Properties), "%lu: got \"%ls\"\n", i, Provider_Log());
        ok(Created == Source, "%lu: the data source changed\n", i);
    }
    Provider_Reset();
    Provider_SetClass(&GUID_NULL);
    Status = IDataInitialize_GetDataSource(Data, NULL, CLSCTX_INPROC_SERVER, L"Data Source=x",
                                           &IID_IDBInitialize, &Source);
    ok(Status == REGDB_E_CLASSNOTREG, "got 0x%08lx\n", Status);
    Provider_SetClass(&CLSID_DataLinks);
    Status = IDataInitialize_GetDataSource(Data, NULL, CLSCTX_INPROC_SERVER, L"Data Source=x",
                                           &IID_IDBInitialize, &Source);
    ok(Status == E_NOINTERFACE, "got 0x%08lx\n", Status);
    ok(!*Provider_Log(), "got \"%ls\"\n", Provider_Log());
    Provider_SetClass(&CLSID_TestProvider);
    IUnknown_Release(Source);

    Provider_Reset();
    Source = NULL;
    Status = IDataInitialize_GetDataSource(Data, NULL, CLSCTX_INPROC_SERVER, P L";Data Source=x",
                                           &IID_IDBProperties, (IUnknown **)&Source);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Source)
    {
        Status = IUnknown_QueryInterface(Source, &IID_IDBProperties, (void **)&Properties);
        ok(Status == S_OK, "got 0x%08lx\n", Status);
        ok((void *)Source == (void *)Properties, "got another interface\n");
        IDBProperties_Release(Properties);
        IUnknown_Release(Source);
    }

    Source = NULL;
    Status = IDataInitialize_GetDataSource(Data, NULL, CLSCTX_INPROC_SERVER, P, &IID_IRowset, &Source);
    ok(Status == E_NOINTERFACE, "got 0x%08lx\n", Status);
    ok(!Source, "got %p\n", Source);
    Status = IDataInitialize_GetDataSource(Data, NULL, 0, P, &IID_IDBInitialize, &Source);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
    Status = IDataInitialize_GetDataSource(Data, NULL, CLSCTX_INPROC_SERVER, P, &IID_IDBInitialize, NULL);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
    Status = IDataInitialize_GetDataSource(Data, (IUnknown *)Data, CLSCTX_INPROC_SERVER, P, &IID_IUnknown, &Source);
    ok(Status == CLASS_E_NOAGGREGATION, "got 0x%08lx\n", Status);
    ok(!Source, "got %p\n", Source);
}

static void SetText(DBPROPID Id, VARTYPE Type, const WCHAR *Text)
{
    VARIANT Source, Value;

    V_VT(&Source) = VT_BSTR;
    V_BSTR(&Source) = SysAllocString(Text);
    VariantInit(&Value);
    ok(VariantChangeType(&Value, &Source, 0, Type) == S_OK, "cannot convert %ls\n", Text);
    Provider_SetValue(Id, &Value);
    VariantClear(&Source);
    VariantClear(&Value);
}

static void CheckString(IDataInitialize *Data, IUnknown *Source, boolean IncludePassword, const WCHAR *Expected)
{
    WCHAR *Text = NULL;
    HRESULT Status;

    Status = IDataInitialize_GetInitializationString(Data, Source, IncludePassword, &Text);
    ok(Status == S_OK, "%ls: got 0x%08lx\n", Expected, Status);
    if (Status != S_OK)
        return;
    ok(!wcscmp(Text, Expected), "got \"%ls\", expected \"%ls\"\n", Text, Expected);
    CoTaskMemFree(Text);
}

static void Test_GetInitializationString(IDataInitialize *Data)
{
    static const struct
    {
        DBPROPID Id;
        VARTYPE Type;
        const WCHAR *Value;
        const WCHAR *Expected;
    } Values[] =
    {
        { DBPROP_INIT_DATASOURCE, VT_BSTR, L"x", P L";Data Source=x" },
        { DBPROP_INIT_DATASOURCE, VT_BSTR, L"a b", P L";Data Source=a b" },
        { DBPROP_INIT_DATASOURCE, VT_BSTR, L"a|b,{}", P L";Data Source=a|b,{}" },
        { DBPROP_INIT_DATASOURCE, VT_BSTR, L"", P L";Data Source=\"\"" },
        { DBPROP_INIT_DATASOURCE, VT_BSTR, L"a;b", P L";Data Source=\"a;b\"" },
        { DBPROP_INIT_DATASOURCE, VT_BSTR, L"a=b", P L";Data Source=\"a=b\"" },
        { DBPROP_INIT_DATASOURCE, VT_BSTR, L"a'b", P L";Data Source=\"a'b\"" },
        { DBPROP_INIT_DATASOURCE, VT_BSTR, L"a\"'b;c", P L";Data Source=\"a\"\"'b;c\"" },
        { DBPROP_INIT_DATASOURCE, VT_BSTR, L" a ", P L";Data Source=\" a \"" },
        { DBPROP_INIT_PROVIDERSTRING, VT_BSTR, L"a=1;b=2", P L";Extended Properties=\"a=1;b=2\"" },
        { DBPROP_INIT_MODE, VT_I4, L"0", P L";Mode=0" },
        { DBPROP_INIT_MODE, VT_I4, L"1", P L";Mode=Read" },
        { DBPROP_INIT_MODE, VT_I4, L"2", P L";Mode=Write" },
        { DBPROP_INIT_MODE, VT_I4, L"3", P L";Mode=ReadWrite" },
        { DBPROP_INIT_MODE, VT_I4, L"12", P L";Mode=Share Deny Read|Share Deny Write" },
        { DBPROP_INIT_MODE, VT_I4, L"19", P L";Mode=ReadWrite|Share Deny None" },
        { DBPROP_INIT_MODE, VT_I4, L"64", P L";Mode=64" },
        { DBPROP_INIT_MODE, VT_I4, L"65", P L";Mode=Read" },
        { DBPROP_INIT_MODE, VT_I4, L"-1",
          P L";Mode=ReadWrite|Share Deny Read|Share Deny Write|Share Deny None" },
        { DBPROP_INIT_LCID, VT_I4, L"1033", P },
        { DBPROP_INIT_TIMEOUT, VT_I4, L"5", P },
        { DBPROP_INIT_PROMPT, VT_I2, L"2", P },
        { DBPROP_INIT_OLEDBSERVICES, VT_I4, L"-4", P },
        { DBPROP_INIT_HWND, HANDLE_VARTYPE, L"5", P },
        { DBPROP_INIT_IMPERSONATION_LEVEL, VT_I4, L"3", P L";Impersonation Level=Delegate" },
        { DBPROP_INIT_IMPERSONATION_LEVEL, VT_I4, L"9", P L";Impersonation Level=9" },
        { DBPROP_INIT_PROTECTION_LEVEL, VT_I4, L"4", P L";Protection Level=Pkt Integrity" },
        { DBPROP_AUTH_INTEGRATED, VT_BSTR, L"SSPI", P L";Integrated Security=SSPI" },
        { DBPROP_TEST_NUMBER, VT_I4, L"-5", P L";Test:Number=-5" },
        { DBPROP_TEST_TEXT, VT_BSTR, L"t;u", P L";Test:Text=\"t;u\"" },
        { DBPROP_TEST_FLAG, VT_BOOL, L"False", P L";Test:Flag=False" },
    };
    IUnknown *Source = Provider_Get();
    WCHAR *Text;
    HRESULT Status;
    ULONG i;

    Provider_Reset();
    CheckString(Data, Source, TRUE, P);
    for (i = 0; i < ARRAYSIZE(Values); i++)
    {
        Provider_Reset();
        SetText(Values[i].Id, Values[i].Type, Values[i].Value);
        CheckString(Data, Source, TRUE, Values[i].Expected);
    }

    Provider_Reset();
    SetText(DBPROP_INIT_DATASOURCE, VT_BSTR, L"x");
    SetText(DBPROP_AUTH_USERID, VT_BSTR, L"u");
    SetText(DBPROP_AUTH_PASSWORD, VT_BSTR, L"pw");
    CheckString(Data, Source, FALSE, P L";Data Source=x;User ID=u");
    CheckString(Data, Source, TRUE, P L";Data Source=x;User ID=u;Password=pw");
    CheckString(Data, Source, 2, P L";Data Source=x;User ID=u;Password=pw");
    SetText(DBPROP_AUTH_PERSIST_SENSITIVE_AUTHINFO, VT_BOOL, L"True");
    CheckString(Data, Source, FALSE, P L";Data Source=x;User ID=u;Persist Security Info=True");
    CheckString(Data, Source, TRUE, P L";Data Source=x;User ID=u;Password=pw;Persist Security Info=True");
    SetText(DBPROP_AUTH_PERSIST_SENSITIVE_AUTHINFO, VT_BOOL, L"False");
    CheckString(Data, Source, TRUE, P L";Data Source=x;User ID=u;Persist Security Info=False");

    Status = IDataInitialize_GetInitializationString(Data, Source, TRUE, NULL);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
    Status = IDataInitialize_GetInitializationString(Data, NULL, TRUE, &Text);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
    Status = IDataInitialize_GetInitializationString(Data, (IUnknown *)Data, TRUE, &Text);
    ok(Status == E_NOINTERFACE, "got 0x%08lx\n", Status);
    IUnknown_Release(Source);
}

static void Test_CreateDBInstance(IDataInitialize *Data)
{
    static const IID *const Requests[][3] =
    {
        { &IID_IDBInitialize, &IID_IDBProperties, &IID_IPersist },
        { &IID_IDBInitialize, &IID_IRowset, &IID_IPersist },
        { &IID_IRowset, &IID_IStream, &IID_ICommand },
    };
    static const HRESULT Results[] = { S_OK, CO_S_NOTALLINTERFACES, E_NOINTERFACE };
    IUnknown *Source;
    MULTI_QI Query[3];
    HRESULT Status;
    ULONG i, j;

    Source = NULL;
    Status = IDataInitialize_CreateDBInstance(Data, &CLSID_TestProvider, NULL, CLSCTX_INPROC_SERVER, NULL,
                                              &IID_IDBInitialize, &Source);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    ok(Source != NULL, "got no object\n");
    if (Source)
        IUnknown_Release(Source);
    Status = IDataInitialize_CreateDBInstance(Data, &GUID_NULL, NULL, CLSCTX_INPROC_SERVER, NULL,
                                              &IID_IDBInitialize, &Source);
    ok(Status == REGDB_E_CLASSNOTREG, "got 0x%08lx\n", Status);
    Status = IDataInitialize_CreateDBInstance(Data, &CLSID_TestProvider, NULL, 0, NULL, &IID_IDBInitialize, &Source);
    ok(Status == REGDB_E_CLASSNOTREG, "got 0x%08lx\n", Status);
    Status = IDataInitialize_CreateDBInstance(Data, &CLSID_TestProvider, NULL, CLSCTX_INPROC_SERVER, NULL,
                                              &IID_IRowset, &Source);
    ok(Status == E_NOINTERFACE, "got 0x%08lx\n", Status);
    Status = IDataInitialize_CreateDBInstance(Data, &CLSID_TestProvider, NULL, CLSCTX_INPROC_SERVER, NULL,
                                              &IID_IDBInitialize, NULL);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
    Status = IDataInitialize_CreateDBInstance(Data, &CLSID_TestProvider, (IUnknown *)Data, CLSCTX_INPROC_SERVER,
                                              NULL, &IID_IDBInitialize, &Source);
    ok(Status == DB_E_NOAGGREGATION, "got 0x%08lx\n", Status);
    Status = IDataInitialize_CreateDBInstance(Data, &CLSID_TestProvider, (IUnknown *)Data, CLSCTX_INPROC_SERVER,
                                              NULL, &IID_IUnknown, &Source);
    ok(Status == CLASS_E_NOAGGREGATION, "got 0x%08lx\n", Status);

    for (i = 0; i < ARRAYSIZE(Requests); i++)
    {
        ZeroMemory(Query, sizeof(Query));
        for (j = 0; j < 3; j++)
            Query[j].pIID = Requests[i][j];
        Status = IDataInitialize_CreateDBInstanceEx(Data, &CLSID_TestProvider, NULL, CLSCTX_INPROC_SERVER, NULL,
                                                    NULL, 3, Query);
        ok(Status == Results[i], "%lu: got 0x%08lx, expected 0x%08lx\n", i, Status, Results[i]);
        for (j = 0; j < 3; j++)
        {
            BOOL Supported = i == 0 || (i == 1 && j != 1);

            ok(Query[j].hr == (Supported ? S_OK : E_NOINTERFACE), "%lu, %lu: got 0x%08lx\n", i, j, Query[j].hr);
            ok(!Query[j].pItf == !Supported, "%lu, %lu: got %p\n", i, j, Query[j].pItf);
            if (Query[j].pItf)
                IUnknown_Release(Query[j].pItf);
        }
    }

    ZeroMemory(Query, sizeof(Query));
    Query[0].pIID = &IID_IDBInitialize;
    Status = IDataInitialize_CreateDBInstanceEx(Data, &GUID_NULL, NULL, CLSCTX_INPROC_SERVER, NULL, NULL, 1, Query);
    ok(Status == REGDB_E_CLASSNOTREG, "got 0x%08lx\n", Status);
    ok(Query[0].hr == REGDB_E_CLASSNOTREG, "got 0x%08lx\n", Query[0].hr);
    Status = IDataInitialize_CreateDBInstanceEx(Data, &CLSID_TestProvider, NULL, 0, NULL, NULL, 1, Query);
    ok(Status == REGDB_E_CLASSNOTREG, "got 0x%08lx\n", Status);
    Status = IDataInitialize_CreateDBInstanceEx(Data, &CLSID_TestProvider, NULL, CLSCTX_INPROC_SERVER, NULL,
                                                NULL, 0, Query);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
    Status = IDataInitialize_CreateDBInstanceEx(Data, &CLSID_TestProvider, NULL, CLSCTX_INPROC_SERVER, NULL,
                                                NULL, 1, NULL);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
}

#define HEADER L"\xfeff[oledb]\r\n; Everything after this line is an OLE DB initstring\r\n"

static void WriteContent(const WCHAR *Path, const void *Content, DWORD Size)
{
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD Written = 0;

    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed, error %lu\n", GetLastError());
    ok(WriteFile(File, Content, Size, &Written, NULL) && Written == Size, "WriteFile failed\n");
    CloseHandle(File);
}

static void CheckContent(const WCHAR *Path, const WCHAR *Expected)
{
    HANDLE File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    WCHAR Content[256];
    DWORD Read = 0;

    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed, error %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    ok(ReadFile(File, Content, sizeof(Content) - sizeof(WCHAR), &Read, NULL), "ReadFile failed\n");
    CloseHandle(File);
    Content[Read / sizeof(WCHAR)] = UNICODE_NULL;
    ok(!wcscmp(Content, Expected), "got \"%ls\", expected \"%ls\"\n", Content + 1, Expected + 1);
}

static void CheckLoad(IDataInitialize *Data, const WCHAR *Path, HRESULT Expected, const WCHAR *ExpectedText)
{
    WCHAR *Text = (WCHAR *)1;
    HRESULT Status;

    Status = IDataInitialize_LoadStringFromStorage(Data, Path, &Text);
    ok(Status == Expected, "%ls: got 0x%08lx, expected 0x%08lx\n", Path, Status, Expected);
    if (Status == S_OK && ExpectedText)
        ok(!wcscmp(Text, ExpectedText), "got \"%ls\", expected \"%ls\"\n", Text, ExpectedText);
    else if (Status == Expected)
        ok(!Text, "%ls: got %p\n", Path, Text);
    if (Status == S_OK)
        CoTaskMemFree(Text);
}

static void Test_Storage(IDataInitialize *Data)
{
    static const struct
    {
        const WCHAR *Content;
        HRESULT Status;
        const WCHAR *Text;
    } Contents[] =
    {
        { HEADER L"Provider=x;A=1\r\n", S_OK, L"Provider=x;A=1" },
        { HEADER L"Provider=x", S_OK, L"Provider=x" },
        { HEADER L"Provider=x\r\nData=y\r\n", S_OK, L"Provider=x\r\nData=y" },
        { HEADER L"\r\nProvider=x\r\n", S_OK, L"\r\nProvider=x" },
        { HEADER L"\r\n", S_OK, L"" },
        { L"\xfeff[OLEDB]\r\n; Everything after this line is an OLE DB initstring\r\nProvider=x\r\n", S_OK, L"Provider=x" },
        { HEADER, STG_E_INVALIDHEADER },
        { L"", STG_E_INVALIDHEADER },
        { L"\xfeff[oledb]\r\n", STG_E_INVALIDHEADER },
        { L"\xfeff[oledb]\r\nProvider=x\r\n", STG_E_INVALIDHEADER },
        { L"\xfeff[oledb]\r\n; hello\r\nProvider=x\r\n", STG_E_INVALIDHEADER },
        { L"\xfeff[oledb]\n; Everything after this line is an OLE DB initstring\nProvider=x\n", STG_E_INVALIDHEADER },
        { L"[oledb]\r\n; Everything after this line is an OLE DB initstring\r\nProvider=x\r\n", STG_E_INVALIDHEADER },
        { L"\xfeffProvider=x\r\n", STG_E_INVALIDHEADER },
    };
    static const char Ansi[] = "[oledb]\r\n; Everything after this line is an OLE DB initstring\r\nProvider=x\r\n";
    WCHAR Directory[MAX_PATH], Path[MAX_PATH + 16], Missing[MAX_PATH + 32];
    HRESULT Status;
    HANDLE File;
    ULONG i;

    GetTempPathW(ARRAYSIZE(Directory), Directory);
    _snwprintf(Path, ARRAYSIZE(Path), L"%soledb32_test.udl", Directory);
    _snwprintf(Missing, ARRAYSIZE(Missing), L"%soledb32_none\\a.udl", Directory);
    DeleteFileW(Path);

    for (i = 0; i < ARRAYSIZE(Contents); i++)
    {
        WriteContent(Path, Contents[i].Content, (DWORD)wcslen(Contents[i].Content) * sizeof(WCHAR));
        CheckLoad(Data, Path, Contents[i].Status, Contents[i].Text);
    }
    WriteContent(Path, Ansi, sizeof(Ansi) - 1);
    CheckLoad(Data, Path, STG_E_INVALIDHEADER, NULL);
    DeleteFileW(Path);

    CheckLoad(Data, NULL, E_INVALIDARG, NULL);
    CheckLoad(Data, Path, STG_E_FILENOTFOUND, NULL);
    CheckLoad(Data, Missing, STG_E_PATHNOTFOUND, NULL);
    CheckLoad(Data, L"*.*", STG_E_INVALIDNAME, NULL);
    Status = IDataInitialize_LoadStringFromStorage(Data, Path, NULL);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);

    Status = IDataInitialize_WriteStringToStorage(Data, Path, L"x", OPEN_EXISTING);
    ok(Status == STG_E_FILENOTFOUND, "got 0x%08lx\n", Status);
    Status = IDataInitialize_WriteStringToStorage(Data, Path, L"x", TRUNCATE_EXISTING);
    ok(Status == STG_E_FILENOTFOUND, "got 0x%08lx\n", Status);
    Status = IDataInitialize_WriteStringToStorage(Data, Path, L"Provider=x;Data Source=y", CREATE_NEW);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    CheckContent(Path, HEADER L"Provider=x;Data Source=y\r\n");
    CheckLoad(Data, Path, S_OK, L"Provider=x;Data Source=y");
    Status = IDataInitialize_WriteStringToStorage(Data, Path, L"z", CREATE_NEW);
    ok(Status == STG_E_FILEALREADYEXISTS, "got 0x%08lx\n", Status);
    for (i = CREATE_ALWAYS; i <= TRUNCATE_EXISTING; i++)
    {
        WCHAR Text[] = L"longer1";

        Text[wcslen(Text) - 1] += (WCHAR)i;
        Text[7 - i] = UNICODE_NULL;
        Status = IDataInitialize_WriteStringToStorage(Data, Path, Text, i);
        ok(Status == S_OK, "%lu: got 0x%08lx\n", i, Status);
        CheckLoad(Data, Path, S_OK, Text);
    }
    Status = IDataInitialize_WriteStringToStorage(Data, Path, L"", CREATE_ALWAYS);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    CheckContent(Path, HEADER L"\r\n");
    CheckLoad(Data, Path, S_OK, L"");

    Status = IDataInitialize_WriteStringToStorage(Data, Path, L"x", 0);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
    Status = IDataInitialize_WriteStringToStorage(Data, Path, L"x", 9);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
    Status = IDataInitialize_WriteStringToStorage(Data, NULL, L"x", CREATE_ALWAYS);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
    Status = IDataInitialize_WriteStringToStorage(Data, Path, NULL, CREATE_ALWAYS);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
    Status = IDataInitialize_WriteStringToStorage(Data, Missing, L"x", CREATE_ALWAYS);
    ok(Status == STG_E_PATHNOTFOUND, "got 0x%08lx\n", Status);
    Status = IDataInitialize_WriteStringToStorage(Data, L"*.*", L"x", CREATE_ALWAYS);
    ok(Status == STG_E_INVALIDNAME, "got 0x%08lx\n", Status);

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed, error %lu\n", GetLastError());
    CheckLoad(Data, Path, STG_E_SHAREVIOLATION, NULL);
    Status = IDataInitialize_WriteStringToStorage(Data, Path, L"x", CREATE_ALWAYS);
    ok(Status == STG_E_SHAREVIOLATION, "got 0x%08lx\n", Status);
    CloseHandle(File);

    SetFileAttributesW(Path, FILE_ATTRIBUTE_READONLY);
    Status = IDataInitialize_WriteStringToStorage(Data, Path, L"x", CREATE_ALWAYS);
    ok(Status == STG_E_ACCESSDENIED, "got 0x%08lx\n", Status);
    CheckLoad(Data, Path, S_OK, L"");
    SetFileAttributesW(Path, FILE_ATTRIBUTE_NORMAL);
    ok(DeleteFileW(Path), "DeleteFileW failed, error %lu\n", GetLastError());
}

static void Test_DataLinks(IUnknown *Links)
{
    WCHAR *Name = L"PromptNew";
    DISPPARAMS Parameters = { 0 };
    ISupportErrorInfo *Support;
    IDispatch *Dispatch;
    ITypeInfo *TypeInfo;
    TYPEATTR *Attributes;
    HRESULT Status;
    VARIANT Value;
    DISPID Id;
    UINT Count;

    Status = IUnknown_QueryInterface(Links, &IID_ISupportErrorInfo, (void **)&Support);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status == S_OK)
    {
        Status = ISupportErrorInfo_InterfaceSupportsErrorInfo(Support, &IID_IDataSourceLocator);
        ok(Status == S_OK, "got 0x%08lx\n", Status);
        Status = ISupportErrorInfo_InterfaceSupportsErrorInfo(Support, &IID_IDataInitialize);
        ok(Status == S_FALSE, "got 0x%08lx\n", Status);
        ISupportErrorInfo_Release(Support);
    }

    Status = IUnknown_QueryInterface(Links, &IID_IDispatch, (void **)&Dispatch);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status != S_OK)
        return;
    Count = 9;
    Status = IDispatch_GetTypeInfoCount(Dispatch, &Count);
    ok(Status == S_OK && Count == 1, "got 0x%08lx, %u\n", Status, Count);
    TypeInfo = NULL;
    Status = IDispatch_GetTypeInfo(Dispatch, 0, 0, &TypeInfo);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (TypeInfo)
    {
        Status = ITypeInfo_GetTypeAttr(TypeInfo, &Attributes);
        ok(Status == S_OK, "got 0x%08lx\n", Status);
        if (Status == S_OK)
        {
            ok(IsEqualGUID(&Attributes->guid, &IID_IDataSourceLocator), "wrong interface\n");
            ITypeInfo_ReleaseTypeAttr(TypeInfo, Attributes);
        }
        ITypeInfo_Release(TypeInfo);
    }
    Id = 0;
    Status = IDispatch_GetIDsOfNames(Dispatch, &IID_NULL, &Name, 1, 0, &Id);
    ok(Status == S_OK && Id == 0x60020002, "got 0x%08lx, 0x%lx\n", Status, Id);
    VariantInit(&Value);
    Status = IDispatch_Invoke(Dispatch, 0x60020000, &IID_NULL, 0, DISPATCH_PROPERTYGET, &Parameters, &Value, NULL, NULL);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    ok(!V_I4(&Value), "got %ld\n", V_I4(&Value));
    VariantClear(&Value);
    IDispatch_Release(Dispatch);
}

static void Test_Object(const CLSID *Clsid, BOOL Locator)
{
    IDataInitialize *Data;
    IUnknown *Object, *Other;
    HRESULT Status;

    Status = CoCreateInstance(Clsid, NULL, CLSCTX_INPROC_SERVER, &IID_IUnknown, (void **)&Object);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status != S_OK)
        return;
    Other = (IUnknown *)1;
    Status = IUnknown_QueryInterface(Object, &IID_IDBInitialize, (void **)&Other);
    ok(Status == E_NOINTERFACE, "got 0x%08lx\n", Status);
    ok(!Other, "got %p\n", Other);
    Status = IUnknown_QueryInterface(Object, &IID_IDataSourceLocator, (void **)&Other);
    ok(Status == (Locator ? S_OK : E_NOINTERFACE), "got 0x%08lx\n", Status);
    if (Other)
        IUnknown_Release(Other);

    Status = IUnknown_QueryInterface(Object, &IID_IDataInitialize, (void **)&Data);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status == S_OK)
    {
        Test_Services(Data);
        Test_GetDataSource(Data);
        Test_GetInitializationString(Data);
        Test_CreateDBInstance(Data);
        Test_Storage(Data);
        IDataInitialize_Release(Data);
    }
    if (Locator)
        Test_DataLinks(Object);
    IUnknown_Release(Object);
}

static void Test_Version(void)
{
    VS_FIXEDFILEINFO *Info = NULL;
    WCHAR Path[MAX_PATH];
    BYTE Buffer[8192];
    HMODULE Module;
    UINT Length;

    Module = GetModuleHandleW(L"oledb32.dll");
    ok(Module != NULL, "oledb32.dll is not loaded\n");
    if (!Module)
        return;
    GetModuleFileNameW(Module, Path, ARRAYSIZE(Path));
    ok(GetFileVersionInfoW(Path, 0, sizeof(Buffer), Buffer), "got %lu\n", GetLastError());
    ok(VerQueryValueW(Buffer, L"\\", (void **)&Info, &Length), "no version information\n");
    if (Info)
        ok(Info->dwFileVersionMS >= MAKELONG(60, 2), "got 0x%lx\n", Info->dwFileVersionMS);
}

START_TEST(DataInitialize)
{
    CoInitialize(NULL);
    if (Provider_Register())
    {
        Test_Object(&CLSID_MSDAINITIALIZE, FALSE);
        Test_Object(&CLSID_DataLinks, TRUE);
        Test_Version();
        Provider_Reset();
    }
    else
    {
        skip("The test provider cannot be registered\n");
    }
    Provider_Unregister();
    CoUninitialize();
}
