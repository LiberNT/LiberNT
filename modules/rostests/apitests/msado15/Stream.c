/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ADO Stream local persistence
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <ole2.h>
#include <ocidl.h>

#define ADO_E_INVALID_ARGUMENT ((HRESULT)0x800a0bb9)
#define ADO_E_OPENING_FILE ((HRESULT)0x800a0bba)
#define ADO_E_WRITE_FILE ((HRESULT)0x800a0bbc)
#define ADO_E_OBJECT_CLOSED ((HRESULT)0x800a0e78)

static const CLSID CLSID_Stream = {0x00000566, 0, 0x10, {0x80, 0, 0, 0xaa, 0, 0x6d, 0x2e, 0xa4}};

static HRESULT
Invoke(IDispatch *Stream, PWSTR Name, WORD Flags, VARIANT *Args, UINT Count, VARIANT *Result, HRESULT Expected)
{
    DISPID Id, Put = DISPID_PROPERTYPUT;
    DISPPARAMS Params = {Args, NULL, Count, 0};
    EXCEPINFO Exception = {0};
    HRESULT hr;

    hr = IDispatch_GetIDsOfNames(Stream, &IID_NULL, &Name, 1, LOCALE_USER_DEFAULT, &Id);
    ok(hr == S_OK, "Lookup of %s returned %#lx\n", wine_dbgstr_w(Name), hr);
    if (FAILED(hr))
        return hr;

    if (Flags == DISPATCH_PROPERTYPUT)
    {
        Params.cNamedArgs = 1;
        Params.rgdispidNamedArgs = &Put;
    }
    hr = IDispatch_Invoke(Stream, Id, &IID_NULL, LOCALE_USER_DEFAULT, Flags, &Params, Result, &Exception, NULL);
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
    return hr;
}

static void
CheckLong(IDispatch *Stream, PWSTR Name, LONG Expected)
{
    VARIANT Result;
    VariantInit(&Result);
    Invoke(Stream, Name, DISPATCH_PROPERTYGET, NULL, 0, &Result, S_OK);
    ok(V_VT(&Result) == VT_I4 || V_VT(&Result) == VT_I8, "%s has type %u\n", wine_dbgstr_w(Name), V_VT(&Result));
    if (V_VT(&Result) == VT_I4)
        ok(V_I4(&Result) == Expected, "%s is %ld, expected %ld\n", wine_dbgstr_w(Name), V_I4(&Result), Expected);
    else if (V_VT(&Result) == VT_I8)
        ok(V_I8(&Result) == Expected, "%s is %I64d, expected %ld\n", wine_dbgstr_w(Name), V_I8(&Result), Expected);
    VariantClear(&Result);
}

static void
SetLong(IDispatch *Stream, PWSTR Name, LONG Value)
{
    VARIANT Arg = {0};
    V_VT(&Arg) = VT_I4;
    V_I4(&Arg) = Value;
    Invoke(Stream, Name, DISPATCH_PROPERTYPUT, &Arg, 1, NULL, S_OK);
}

static void
TestStream(IDispatch *Stream)
{
    Invoke(Stream, L"Flush", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_OBJECT_CLOSED);
    Invoke(Stream, L"Cancel", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_OBJECT_CLOSED);
    Invoke(Stream, L"SetEOS", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_OBJECT_CLOSED);
    SetLong(Stream, L"Type", 1);
    if (FAILED(Invoke(Stream, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK)))
        return;
    Invoke(Stream, L"Flush", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    Invoke(Stream, L"Cancel", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckLong(Stream, L"Size", 0);
    CheckLong(Stream, L"Position", 0);
    Invoke(Stream, L"SetEOS", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckLong(Stream, L"Size", 0);
    Invoke(Stream, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
}

START_TEST(Stream)
{
    IDispatch *Stream;
    HRESULT hr;

    hr = CoInitialize(NULL);
    ok(SUCCEEDED(hr), "CoInitialize returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    hr = CoCreateInstance(&CLSID_Stream, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&Stream);
    ok(hr == S_OK, "Stream activation returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        TestStream(Stream);
        IDispatch_Release(Stream);
    }
    CoUninitialize();
}
