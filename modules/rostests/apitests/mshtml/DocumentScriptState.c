/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     CLSID_HTMLDocument script element readyState while the script runs and after the load
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <mshtml.h>
#include <mshtmdid.h>

static const CHAR ScriptPage[] =
    "<html><head><script id=\"inline\">document.title = document.getElementById(\"inline\").readyState;</script>"
    "</head><body></body></html>";

static VOID Pump(VOID)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
}

static LONG ReadyState(IUnknown *Document)
{
    DISPPARAMS NoArgs = { NULL, NULL, 0, 0 };
    IDispatch *Dispatch = NULL;
    VARIANT Value;
    LONG State = -1;

    if (FAILED(IUnknown_QueryInterface(Document, &IID_IDispatch, (VOID **)&Dispatch)))
        return -1;
    VariantInit(&Value);
    if (SUCCEEDED(IDispatch_Invoke(Dispatch, DISPID_READYSTATE, &IID_NULL, LOCALE_SYSTEM_DEFAULT, DISPATCH_PROPERTYGET,
                                   &NoArgs, &Value, NULL, NULL)) && V_VT(&Value) == VT_I4)
        State = V_I4(&Value);
    VariantClear(&Value);
    IDispatch_Release(Dispatch);
    return State;
}

static VOID WaitComplete(IUnknown *Document)
{
    for (;;)
    {
        Pump();
        if (ReadyState(Document) == READYSTATE_COMPLETE)
            return;
        MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
}

static VOID LoadText(IHTMLDocument2 *Document, const CHAR *Text)
{
    IPersistStreamInit *Persist = NULL;
    IStream *Stream = NULL;
    LARGE_INTEGER Zero = { { 0 } };
    HRESULT hr;

    if (SUCCEEDED(CreateStreamOnHGlobal(NULL, TRUE, &Stream)))
    {
        IStream_Write(Stream, Text, (ULONG)strlen(Text), NULL);
        IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
    }
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersistStreamInit, (VOID **)&Persist);
    ok(hr == S_OK, "QueryInterface(IPersistStreamInit) returned %08lx\n", hr);
    if (Persist && Stream)
    {
        hr = IPersistStreamInit_Load(Persist, Stream);
        ok(hr == S_OK, "IPersistStreamInit::Load returned %08lx\n", hr);
    }
    if (Stream)
        IStream_Release(Stream);
    if (Persist)
        IPersistStreamInit_Release(Persist);
    WaitComplete((IUnknown *)Document);
}

START_TEST(DocumentScriptState)
{
    IHTMLDocument2 *Document = NULL;
    IHTMLDocument3 *Document3 = NULL;
    IHTMLElement2 *Element2 = NULL;
    IHTMLElement *Element = NULL;
    BSTR Title = NULL, Id;
    VARIANT State;
    HRESULT hr;

    hr = CoInitialize(NULL);
    ok(hr == S_OK, "CoInitialize returned %08lx\n", hr);
    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (!Document)
    {
        CoUninitialize();
        return;
    }
    LoadText(Document, ScriptPage);

    hr = IHTMLDocument2_get_title(Document, &Title);
    ok(hr == S_OK, "get_title returned %08lx\n", hr);
    ok(Title && !wcscmp(Title, L"interactive"), "readyState while the script ran = %ls\n", Title ? Title : L"(null)");
    SysFreeString(Title);

    hr = IHTMLDocument2_QueryInterface(Document, &IID_IHTMLDocument3, (VOID **)&Document3);
    ok(hr == S_OK, "QueryInterface(IHTMLDocument3) returned %08lx\n", hr);
    if (Document3)
    {
        Id = SysAllocString(L"inline");
        hr = IHTMLDocument3_getElementById(Document3, Id, &Element);
        ok(hr == S_OK && Element, "getElementById returned %08lx\n", hr);
        SysFreeString(Id);
        IHTMLDocument3_Release(Document3);
    }
    if (Element)
    {
        hr = IHTMLElement_QueryInterface(Element, &IID_IHTMLElement2, (VOID **)&Element2);
        ok(hr == S_OK, "QueryInterface(IHTMLElement2) returned %08lx\n", hr);
        IHTMLElement_Release(Element);
    }
    if (Element2)
    {
        VariantInit(&State);
        hr = IHTMLElement2_get_readyState(Element2, &State);
        ok(hr == S_OK, "get_readyState returned %08lx\n", hr);
        ok(V_VT(&State) == VT_BSTR && V_BSTR(&State) && !wcscmp(V_BSTR(&State), L"complete"),
           "readyState after the load = %d %ls\n", V_VT(&State), V_VT(&State) == VT_BSTR && V_BSTR(&State) ? V_BSTR(&State) : L"");
        VariantClear(&State);
        IHTMLElement2_Release(Element2);
    }

    IHTMLDocument2_Release(Document);
    CoUninitialize();
}
