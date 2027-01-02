/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the OLE DB error collection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "Provider.h"

#define LOOKUP_CLASS_KEY L"Software\\Classes\\CLSID\\{7C1F3A55-90BE-4D0A-9D41-2E6B15C870F3}"
#define LOOKUP_KEY LOOKUP_CLASS_KEY L"\\ExtendedErrors\\{7C1F3A56-90BE-4D0A-9D41-2E6B15C870F3}"

static const CLSID ClsidProvider = { 0x7c1f3a55, 0x90be, 0x4d0a, { 0x9d, 0x41, 0x2e, 0x6b, 0x15, 0xc8, 0x70, 0xf3 } };
static const CLSID ClsidLookup = { 0x7c1f3a56, 0x90be, 0x4d0a, { 0x9d, 0x41, 0x2e, 0x6b, 0x15, 0xc8, 0x70, 0xf3 } };
static const CLSID ClsidErrorInfo =
    { 0xc8b522cf, 0x5cf3, 0x11ce, { 0xad, 0xe5, 0x00, 0xaa, 0x00, 0x44, 0x77, 0x3d } };

static char Log[256];

static HRESULT WINAPI Lookup_QueryInterface(IErrorLookup *iface, REFIID Iid, void **Out)
{
    *Out = IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IErrorLookup) ? iface : NULL;
    return *Out ? S_OK : E_NOINTERFACE;
}

static ULONG WINAPI Lookup_AddRef(IErrorLookup *iface)
{
    return 2;
}

static ULONG WINAPI Lookup_Release(IErrorLookup *iface)
{
    return 1;
}

static HRESULT WINAPI Lookup_GetErrorDescription(IErrorLookup *iface, HRESULT Error, DWORD Id, DISPPARAMS *Parameters,
                                                 LCID Lcid, BSTR *Source, BSTR *Description)
{
    WCHAR Text[64];

    swprintf(Text, ARRAYSIZE(Text), L"source %lu", Id);
    *Source = SysAllocString(Text);
    swprintf(Text, ARRAYSIZE(Text), L"description %lu %lx", Id, Lcid);
    *Description = SysAllocString(Text);
    return S_OK;
}

static HRESULT WINAPI Lookup_GetHelpInfo(IErrorLookup *iface, HRESULT Error, DWORD Id, LCID Lcid, BSTR *File,
                                         DWORD *Context)
{
    *File = SysAllocString(L"help");
    *Context = Id + 100;
    return S_OK;
}

static HRESULT WINAPI Lookup_ReleaseErrors(IErrorLookup *iface, const DWORD Id)
{
    sprintf(Log + strlen(Log), "%lu;", Id);
    return S_OK;
}

static const IErrorLookupVtbl LookupVtbl =
{
    Lookup_QueryInterface,
    Lookup_AddRef,
    Lookup_Release,
    Lookup_GetErrorDescription,
    Lookup_GetHelpInfo,
    Lookup_ReleaseErrors
};

static IErrorLookup Lookup = { (IErrorLookupVtbl *)&LookupVtbl };

static HRESULT WINAPI Factory_QueryInterface(IClassFactory *iface, REFIID Iid, void **Out)
{
    *Out = IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IClassFactory) ? iface : NULL;
    return *Out ? S_OK : E_NOINTERFACE;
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
    return IErrorLookup_QueryInterface(&Lookup, Iid, Out);
}

static HRESULT WINAPI Factory_LockServer(IClassFactory *iface, BOOL Lock)
{
    return S_OK;
}

static const IClassFactoryVtbl FactoryVtbl =
{
    Factory_QueryInterface,
    Factory_AddRef,
    Factory_Release,
    Factory_CreateInstance,
    Factory_LockServer
};

static IClassFactory Factory = { (IClassFactoryVtbl *)&FactoryVtbl };

static IErrorRecords *CreateCollection(void)
{
    IErrorRecords *Records = NULL;
    HRESULT Status;

    Status = CoCreateInstance(&ClsidErrorInfo, NULL, CLSCTX_INPROC_SERVER, &IID_IErrorRecords, (void **)&Records);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    return Records;
}

static void AddRecord(IErrorRecords *Records, DWORD Id, DISPPARAMS *Parameters, DWORD DynamicId)
{
    ERRORINFO Info = { 0 };
    HRESULT Status;

    Info.hrError = DB_E_ERRORSINCOMMAND;
    Info.clsid = ClsidProvider;
    Info.iid = IID_IUnknown;
    Info.iid.Data1 = Id;
    Status = IErrorRecords_AddErrorRecord(Records, &Info, Id, Parameters, NULL, DynamicId);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
}

static void CheckInfo_(int Line, IErrorInfo *Info, DWORD Id, const WCHAR *Expected)
{
    BSTR Description = NULL;
    HRESULT Status;
    GUID Guid;

    memset(&Guid, 0xcc, sizeof(Guid));
    Status = IErrorInfo_GetGUID(Info, &Guid);
    ok_(__FILE__, Line)(Status == S_OK && Guid.Data1 == Id, "got 0x%08lx, %lu\n", Status, Guid.Data1);
    Status = IErrorInfo_GetDescription(Info, &Description);
    ok_(__FILE__, Line)(Status == S_OK, "got 0x%08lx\n", Status);
    ok_(__FILE__, Line)(Description && !wcscmp(Description, Expected), "got %s\n", wine_dbgstr_w(Description));
    SysFreeString(Description);
}
#define CheckInfo(Info, Id, Expected) CheckInfo_(__LINE__, Info, Id, Expected)

static void Test_Records(void)
{
    IErrorRecords *Records;
    IErrorInfo *Collection, *Info;
    ERRORINFO Basic;
    ULONG Count = 0;
    HRESULT Status;
    DWORD Context;
    BSTR Text;

    if (!(Records = CreateCollection()))
        return;
    Status = IErrorRecords_QueryInterface(Records, &IID_IErrorInfo, (void **)&Collection);
    ok(Status == S_OK, "got 0x%08lx\n", Status);

    Text = (BSTR)1;
    Status = IErrorInfo_GetDescription(Collection, &Text);
    ok(Status == E_FAIL && !Text, "got 0x%08lx, %p\n", Status, Text);
    Info = (IErrorInfo *)1;
    Status = IErrorRecords_GetErrorInfo(Records, 0, 0x409, &Info);
    ok(Status == DB_E_BADRECORDNUM && !Info, "got 0x%08lx, %p\n", Status, Info);

    AddRecord(Records, 5, NULL, 0);
    AddRecord(Records, 6, NULL, 0);
    Status = IErrorRecords_GetRecordCount(Records, &Count);
    ok(Status == S_OK && Count == 2, "got 0x%08lx, %lu\n", Status, Count);
    Status = IErrorRecords_GetBasicErrorInfo(Records, 1, &Basic);
    ok(Status == S_OK && Basic.iid.Data1 == 5, "got 0x%08lx, %lu\n", Status, Basic.iid.Data1);

    Status = IErrorRecords_GetErrorInfo(Records, 0, 0x409, &Info);
    ok(Status == S_OK && Info == Collection, "got 0x%08lx, %p\n", Status, Info);
    if (Status == S_OK)
    {
        CheckInfo(Info, 6, L"description 6 409");
        Status = IErrorInfo_GetSource(Info, &Text);
        ok(Status == S_OK && !wcscmp(Text, L"source 6"), "got 0x%08lx\n", Status);
        SysFreeString(Text);
        Status = IErrorInfo_GetHelpFile(Info, &Text);
        ok(Status == S_OK && !wcscmp(Text, L"help"), "got 0x%08lx\n", Status);
        SysFreeString(Text);
        Status = IErrorInfo_GetHelpContext(Info, &Context);
        ok(Status == S_OK && Context == 106, "got 0x%08lx, %lu\n", Status, Context);
        IErrorInfo_Release(Info);
    }

    Status = IErrorRecords_GetErrorInfo(Records, 0, 0x40c, &Info);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status == S_OK)
    {
        CheckInfo(Info, 6, L"description 6 40c");
        IErrorInfo_Release(Info);
    }
    Status = IErrorRecords_GetErrorInfo(Records, 1, 0x40c, &Info);
    ok(Status == S_OK && Info != Collection, "got 0x%08lx, %p\n", Status, Info);
    if (Status == S_OK)
    {
        CheckInfo(Info, 5, L"description 5 40c");
        IErrorInfo_Release(Info);
    }

    AddRecord(Records, 7, NULL, 0);
    Status = IErrorRecords_GetErrorInfo(Records, 0, 0x409, &Info);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status == S_OK)
    {
        CheckInfo(Info, 7, L"description 7 409");
        IErrorInfo_Release(Info);
    }
    Info = (IErrorInfo *)1;
    Status = IErrorRecords_GetErrorInfo(Records, 3, 0x409, &Info);
    ok(Status == DB_E_BADRECORDNUM && !Info, "got 0x%08lx, %p\n", Status, Info);

    IErrorInfo_Release(Collection);
    IErrorRecords_Release(Records);
}

static void Test_Parameters(void)
{
    DISPID Name = 77;
    VARIANT Arguments[2];
    DISPPARAMS Parameters = { Arguments, &Name, 2, 1 }, Result;
    IErrorRecords *Records;
    HRESULT Status;

    if (!(Records = CreateCollection()))
        return;
    V_VT(&Arguments[0]) = VT_BSTR;
    V_BSTR(&Arguments[0]) = SysAllocString(L"first");
    V_VT(&Arguments[1]) = VT_I4;
    V_I4(&Arguments[1]) = 42;
    AddRecord(Records, 5, &Parameters, 0);
    SysFreeString(V_BSTR(&Arguments[0]));

    memset(&Result, 0xcc, sizeof(Result));
    Status = IErrorRecords_GetErrorParameters(Records, 0, &Result);
    ok(Status == S_OK && Result.cArgs == 2 && Result.cNamedArgs == 1, "got 0x%08lx, %u, %u\n", Status, Result.cArgs,
       Result.cNamedArgs);
    if (Status == S_OK && Result.cArgs == 2 && Result.cNamedArgs == 1)
    {
        ok(V_VT(&Result.rgvarg[0]) == VT_BSTR && !wcscmp(V_BSTR(&Result.rgvarg[0]), L"first"), "wrong argument 0\n");
        ok(V_VT(&Result.rgvarg[1]) == VT_I4 && V_I4(&Result.rgvarg[1]) == 42, "wrong argument 1\n");
        ok(Result.rgdispidNamedArgs[0] == 77, "got %ld\n", Result.rgdispidNamedArgs[0]);
        VariantClear(&Result.rgvarg[0]);
        CoTaskMemFree(Result.rgvarg);
        CoTaskMemFree(Result.rgdispidNamedArgs);
    }
    IErrorRecords_Release(Records);

    if (!(Records = CreateCollection()))
        return;
    Parameters.rgvarg = CoTaskMemAlloc(sizeof(VARIANT));
    Parameters.rgdispidNamedArgs = CoTaskMemAlloc(sizeof(DISPID));
    Parameters.cArgs = 0;
    Parameters.cNamedArgs = 0;
    AddRecord(Records, 6, &Parameters, 0);
    memset(&Result, 0xcc, sizeof(Result));
    Status = IErrorRecords_GetErrorParameters(Records, 0, &Result);
    ok(Status == S_OK && !Result.cArgs && !Result.cNamedArgs, "got 0x%08lx, %u, %u\n", Status, Result.cArgs,
       Result.cNamedArgs);
    ok(!Result.rgvarg && !Result.rgdispidNamedArgs, "got %p, %p\n", Result.rgvarg, Result.rgdispidNamedArgs);
    if (!Result.rgvarg)
    {
        IErrorRecords_Release(Records);
        CoTaskMemFree(Parameters.rgvarg);
        CoTaskMemFree(Parameters.rgdispidNamedArgs);
    }
}

static void Test_DynamicErrors(void)
{
    IErrorRecords *Records;

    if (!(Records = CreateCollection()))
        return;
    Log[0] = 0;
    AddRecord(Records, 5, NULL, 901);
    AddRecord(Records, 6, NULL, 902);
    AddRecord(Records, 7, NULL, 901);
    AddRecord(Records, 8, NULL, 0);
    AddRecord(Records, IDENTIFIER_SDK_ERROR, NULL, 903);
    ok(!Log[0], "got %s\n", Log);
    IErrorRecords_Release(Records);
    ok(!strcmp(Log, "901;902;903;"), "got %s\n", Log);
}

static void Test_StandardTexts(void)
{
    static const struct
    {
        HRESULT Error;
        BOOL Text;
    } Errors[] =
    {
        { DB_E_BADACCESSORHANDLE, TRUE }, { DB_E_ERRORSINCOMMAND, TRUE }, { DB_E_NOTABLE, TRUE },
        { DB_SEC_E_AUTH_FAILED, TRUE }, { DB_E_BADINITSTRING, TRUE }, { (HRESULT)0x80040ea0, TRUE },
        { DB_S_ENDOFROWSET, TRUE }, { DB_S_ERRORSOCCURRED, TRUE }, { E_FAIL, TRUE }, { E_ACCESSDENIED, TRUE },
        { REGDB_E_CLASSNOTREG, TRUE }, { (HRESULT)0x80049999, FALSE }, { (HRESULT)0x80040e66, FALSE },
        { (HRESULT)0x80040ec6, FALSE }, { 0x00040e14, FALSE },
        { (HRESULT)0x80040e6a, TRUE }, { (HRESULT)0x80040e6b, TRUE }, { (HRESULT)0x80040e6c, TRUE },
        { (HRESULT)0x80040e6d, TRUE }, { (HRESULT)0x80040e6e, TRUE }, { (HRESULT)0x80040e6f, TRUE },
        { (HRESULT)0x80040e70, TRUE }, { (HRESULT)0x80040e71, TRUE },
    };
    IErrorRecords *Records;
    IErrorInfo *Info;
    ERRORINFO Error;
    HRESULT Status;
    BSTR Text;
    ULONG i;

    if (!(Records = CreateCollection()))
        return;
    for (i = 0; i < ARRAYSIZE(Errors); i++)
    {
        ZeroMemory(&Error, sizeof(Error));
        Error.hrError = Errors[i].Error;
        Status = IErrorRecords_AddErrorRecord(Records, &Error, IDENTIFIER_SDK_ERROR, NULL, NULL, 0);
        ok(Status == S_OK, "%lu: got 0x%08lx\n", i, Status);
        Status = IErrorRecords_GetErrorInfo(Records, 0, 0, &Info);
        ok(Status == S_OK, "%lu: got 0x%08lx\n", i, Status);
        if (Status != S_OK)
            continue;
        Text = (BSTR)1;
        Status = IErrorInfo_GetDescription(Info, &Text);
        ok(Status == S_OK, "%lu: got 0x%08lx\n", i, Status);
        ok(!!Text == Errors[i].Text, "%lu: got %ls\n", i, Text);
        if (Text && Text != (BSTR)1)
        {
            ok(SysStringLen(Text) > 10 && !wcspbrk(Text, L"\r\n"), "%lu: got %ls\n", i, Text);
            ok(!wcsstr(Text, L"Return code"), "%lu: got %ls\n", i, Text);
            SysFreeString(Text);
        }
        IErrorInfo_Release(Info);
    }
    IErrorRecords_Release(Records);
}

static void Test_Factories(void)
{
    static const struct { CLSID Clsid; HRESULT Aggregated; } Classes[] =
    {
        { { 0xc8b522d1, 0x5cf3, 0x11ce, { 0xad, 0xe5, 0x00, 0xaa, 0x00, 0x44, 0x77, 0x3d } }, CLASS_E_NOAGGREGATION },
        { { 0xc8b522cf, 0x5cf3, 0x11ce, { 0xad, 0xe5, 0x00, 0xaa, 0x00, 0x44, 0x77, 0x3d } }, CLASS_E_NOAGGREGATION },
        { { 0x2048eee6, 0x7fa2, 0x11d0, { 0x9e, 0x6a, 0x00, 0xa0, 0xc9, 0x13, 0x8c, 0x29 } }, S_OK },
        { { 0x2206cdb0, 0x19c1, 0x11d1, { 0x89, 0xe0, 0x00, 0xc0, 0x4f, 0xd7, 0xa8, 0x29 } }, S_OK },
        { { 0x2206cdb2, 0x19c1, 0x11d1, { 0x89, 0xe0, 0x00, 0xc0, 0x4f, 0xd7, 0xa8, 0x29 } }, S_OK },
    };
    IClassFactory *Class;
    IUnknown *Object;
    HRESULT Status;
    ULONG Count;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Classes); i++)
    {
        winetest_push_context("class %u", i);
        Status = CoGetClassObject(&Classes[i].Clsid, CLSCTX_INPROC_SERVER, NULL, &IID_IClassFactory, (void **)&Class);
        ok(Status == S_OK, "got 0x%08lx\n", Status);
        if (Status == S_OK)
        {
            Object = (IUnknown *)1;
            Status = IClassFactory_QueryInterface(Class, &IID_IDispatch, (void **)&Object);
            ok(Status == E_NOINTERFACE && !Object, "got 0x%08lx, %p\n", Status, Object);
            Object = (IUnknown *)1;
            Status = IClassFactory_CreateInstance(Class, NULL, &IID_IStream, (void **)&Object);
            ok(Status == E_NOINTERFACE && !Object, "got 0x%08lx, %p\n", Status, Object);
            Object = (IUnknown *)1;
            Status = IClassFactory_CreateInstance(Class, (IUnknown *)&Lookup, &IID_IStream, (void **)&Object);
            ok(Status == CLASS_E_NOAGGREGATION && !Object, "got 0x%08lx, %p\n", Status, Object);
            Object = (IUnknown *)1;
            Status = IClassFactory_CreateInstance(Class, (IUnknown *)&Lookup, &IID_IUnknown, (void **)&Object);
            ok(Status == Classes[i].Aggregated, "got 0x%08lx\n", Status);
            if (Status == S_OK)
            {
                Count = IUnknown_Release(Object);
                ok(!Count, "got %lu\n", Count);
            }
            else
            {
                ok(!Object, "got %p\n", Object);
            }
            IClassFactory_Release(Class);
        }
        winetest_pop_context();
    }
}

START_TEST(ErrorInfo)
{
    DWORD Cookie;
    HRESULT Status;
    HKEY Key;

    CoInitialize(NULL);
    Test_Factories();
    if (RegCreateKeyExW(HKEY_CURRENT_USER, LOOKUP_KEY, 0, NULL, 0, KEY_WRITE, NULL, &Key, NULL) != ERROR_SUCCESS)
    {
        skip("The lookup service cannot be registered\n");
    }
    else
    {
        RegCloseKey(Key);
        Status = CoRegisterClassObject(&ClsidLookup, (IUnknown *)&Factory, CLSCTX_INPROC_SERVER, REGCLS_MULTIPLEUSE,
                                       &Cookie);
        ok(Status == S_OK, "got 0x%08lx\n", Status);
        if (Status == S_OK)
        {
            Test_Records();
            Test_Parameters();
            Test_DynamicErrors();
            Test_StandardTexts();
            CoRevokeClassObject(Cookie);
        }
        RegDeleteTreeW(HKEY_CURRENT_USER, LOOKUP_CLASS_KEY);
    }
    CoUninitialize();
}
