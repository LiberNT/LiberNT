/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The members of the window and of the document that dom.c test_window and
 *              test_dom_implementation read on an IE9 page: the DOM implementation of the document (which the
 *              test uses without a check), performance as it was given, opener, status, moveBy, resizeBy,
 *              toString and the default value of the window
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <dispex.h>
#include <mshtml.h>

/* Source: Wine's dom.c, test_window and test_dom_implementation, and documentmode.js */

static const CHAR Page[] =
    "<html><head><meta http-equiv=\"x-ua-compatible\" content=\"IE=9\"></head><body></body></html>";

/* a page that names no document mode */
static const CHAR PageBelow9[] = "<html><body></body></html>";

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

static IHTMLDocument2 *LoadPage(const CHAR *Text)
{
    IHTMLDocument2 *Document = NULL;
    IPersistStreamInit *Persist = NULL;
    IStream *Stream = NULL;
    LARGE_INTEGER Zero = { { 0 } };
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (!Document)
        return NULL;
    hr = CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    ok(hr == S_OK, "CreateStreamOnHGlobal returned %08lx\n", hr);
    if (Stream)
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
    return Document;
}

/* IHTMLDocument5::get_implementation, IHTMLDOMImplementation::hasFeature, IHTMLDOMImplementation2::createHTMLDocument */
static VOID TestImplementation(IHTMLDocument2 *Document)
{
    IHTMLDocument5 *Document5 = NULL;
    IHTMLDOMImplementation *Implementation = NULL;
    IHTMLDOMImplementation2 *Implementation2 = NULL;
    IHTMLDocument7 *Created = NULL;
    VARIANT_BOOL Supported = 100;
    VARIANT Version;
    BSTR Feature, Title;
    HRESULT hr;

    hr = IHTMLDocument2_QueryInterface(Document, &IID_IHTMLDocument5, (VOID **)&Document5);
    ok(hr == S_OK, "QueryInterface(IID_IHTMLDocument5) returned %08lx\n", hr);
    if (!Document5)
        return;
    hr = IHTMLDocument5_get_implementation(Document5, &Implementation);
    ok(hr == S_OK, "get_implementation failed: %08lx\n", hr);
    ok(Implementation != NULL, "get_implementation gave no implementation\n");
    IHTMLDocument5_Release(Document5);
    if (!Implementation)
        return;

    Feature = SysAllocString(L"test");
    V_VT(&Version) = VT_BSTR;
    V_BSTR(&Version) = SysAllocString(L"1.0");
    hr = IHTMLDOMImplementation_hasFeature(Implementation, Feature, Version, &Supported);
    ok(hr == S_OK, "hasFeature failed: %08lx\n", hr);
    ok(!Supported, "hasFeature(test, 1.0) returned %x\n", Supported);
    SysFreeString(Feature);
    VariantClear(&Version);

    hr = IHTMLDOMImplementation_QueryInterface(Implementation, &IID_IHTMLDOMImplementation2, (VOID **)&Implementation2);
    ok(hr == S_OK && Implementation2, "QueryInterface(IID_IHTMLDOMImplementation2) returned %08lx\n", hr);
    if (Implementation2)
    {
        Title = SysAllocString(L"test");
        hr = IHTMLDOMImplementation2_createHTMLDocument(Implementation2, Title, &Created);
        ok(hr == S_OK, "createHTMLDocument failed: %08lx\n", hr);
        ok(Created != NULL, "createHTMLDocument gave no document\n");
        SysFreeString(Title);
        if (Created)
            IHTMLDocument7_Release(Created);
        IHTMLDOMImplementation2_Release(Implementation2);
    }
    IHTMLDOMImplementation_Release(Implementation);
}

/* IHTMLWindow7::get_performance, put_performance; IHTMLWindow2::get_opener, moveBy, resizeBy, toString, status */
static VOID TestWindow(IHTMLDocument2 *Document)
{
    IHTMLWindow2 *Window = NULL;
    IHTMLWindow7 *Window7 = NULL;
    IDispatchEx *DispatchEx = NULL;
    IHTMLPerformance *Performance = NULL;
    DISPPARAMS NoArgs = { NULL, NULL, 0, 0 };
    EXCEPINFO Exception;
    VARIANT Value;
    BSTR Text, Status;
    HRESULT hr;

    hr = IHTMLDocument2_get_parentWindow(Document, &Window);
    ok(hr == S_OK && Window, "get_parentWindow returned %08lx %p\n", hr, Window);
    if (!Window)
        return;

    hr = IHTMLWindow2_QueryInterface(Window, &IID_IHTMLWindow7, (VOID **)&Window7);
    ok(hr == S_OK && Window7, "QueryInterface(IID_IHTMLWindow7) returned %08lx\n", hr);
    if (Window7)
    {
        V_VT(&Value) = VT_ERROR;
        hr = IHTMLWindow7_get_performance(Window7, &Value);
        ok(hr == S_OK, "get_performance failed: %08lx\n", hr);
        ok(V_VT(&Value) == VT_DISPATCH, "V_VT(performance) = %u\n", V_VT(&Value));
        if (V_VT(&Value) == VT_DISPATCH)
        {
            hr = IDispatch_QueryInterface(V_DISPATCH(&Value), &IID_IHTMLPerformance, (VOID **)&Performance);
            ok(hr == S_OK && Performance, "QueryInterface(IID_IHTMLPerformance) returned %08lx\n", hr);
            if (Performance)
                IHTMLPerformance_Release(Performance);
        }
        VariantClear(&Value);
        V_VT(&Value) = VT_I2;
        V_I2(&Value) = 2;
        hr = IHTMLWindow7_put_performance(Window7, Value);
        ok(hr == S_OK, "put_performance failed: %08lx\n", hr);
        V_VT(&Value) = VT_ERROR;
        hr = IHTMLWindow7_get_performance(Window7, &Value);
        ok(hr == S_OK, "get_performance after the put failed: %08lx\n", hr);
        ok(V_VT(&Value) == VT_I2, "V_VT(performance) after the put = %u\n", V_VT(&Value));
        ok(V_VT(&Value) != VT_I2 || V_I2(&Value) == 2, "I2(performance) after the put = %d\n",
           V_VT(&Value) == VT_I2 ? V_I2(&Value) : 0);
        VariantClear(&Value);
        IHTMLWindow7_Release(Window7);
    }

    V_VT(&Value) = VT_ERROR;
    hr = IHTMLWindow2_get_opener(Window, &Value);
    ok(hr == S_OK, "get_opener failed: %08lx\n", hr);
    ok(V_VT(&Value) == VT_EMPTY, "V_VT(opener) = %u\n", V_VT(&Value));
    VariantClear(&Value);

    hr = IHTMLWindow2_moveBy(Window, 0, 0);
    ok(hr == S_FALSE, "moveBy returned %08lx\n", hr);
    hr = IHTMLWindow2_resizeBy(Window, 0, 0);
    ok(hr == S_FALSE, "resizeBy returned %08lx\n", hr);

    hr = IHTMLWindow2_toString(Window, NULL);
    ok(hr == E_INVALIDARG, "toString(NULL) returned %08lx\n", hr);
    Text = NULL;
    hr = IHTMLWindow2_toString(Window, &Text);
    ok(hr == S_OK && Text, "toString failed: %08lx\n", hr);
    ok(Text && (!wcscmp(Text, L"[object]") || !wcscmp(Text, L"[object Window]")), "toString returned %s\n",
       wine_dbgstr_w(Text));
    SysFreeString(Text);

    Status = (BSTR)0xdeadbeef;
    hr = IHTMLWindow2_get_status(Window, &Status);
    ok(hr == S_OK, "get_status failed: %08lx\n", hr);
    ok(!Status, "a status that was not set is %s\n", wine_dbgstr_w(Status));
    SysFreeString(Status);
    Status = SysAllocString(L"Test!");
    hr = IHTMLWindow2_put_status(Window, Status);
    ok(hr == S_OK, "put_status failed: %08lx\n", hr);
    SysFreeString(Status);

    hr = IHTMLWindow2_QueryInterface(Window, &IID_IDispatchEx, (VOID **)&DispatchEx);
    ok(hr == S_OK && DispatchEx, "QueryInterface(IID_IDispatchEx) of the window returned %08lx\n", hr);
    if (DispatchEx)
    {
        VariantInit(&Value);
        memset(&Exception, 0, sizeof(Exception));
        hr = IDispatchEx_InvokeEx(DispatchEx, DISPID_VALUE, LOCALE_SYSTEM_DEFAULT, DISPATCH_PROPERTYGET, &NoArgs,
                                  &Value, &Exception, NULL);
        ok(hr == S_OK, "InvokeEx(DISPID_VALUE) returned %08lx\n", hr);
        ok(V_VT(&Value) == VT_BSTR, "V_VT(value) = %u\n", V_VT(&Value));
        ok(V_VT(&Value) != VT_BSTR || !wcscmp(V_BSTR(&Value), L"[object]"), "value = %s, expected [object]\n",
           V_VT(&Value) == VT_BSTR ? wine_dbgstr_w(V_BSTR(&Value)) : NULL);
        VariantClear(&Value);
        IDispatchEx_Release(DispatchEx);
    }
    IHTMLWindow2_Release(Window);
}

/* The page is below document mode 9, as the one Wine's START_TEST reads */
static VOID TestImplementationBelow9(VOID)
{
    IHTMLDocument2 *Document = NULL;
    IHTMLDocument5 *Document5 = NULL;
    IHTMLDOMImplementation *Implementation = NULL;
    IHTMLDOMImplementation2 *Implementation2 = NULL;
    HRESULT hr;

    Document = LoadPage(PageBelow9);
    if (!Document)
        return;
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IHTMLDocument5, (VOID **)&Document5);
    ok(hr == S_OK, "QueryInterface(IID_IHTMLDocument5) returned %08lx\n", hr);
    if (Document5)
    {
        hr = IHTMLDocument5_get_implementation(Document5, &Implementation);
        ok(hr == S_OK, "get_implementation failed: %08lx\n", hr);
        ok(Implementation != NULL, "get_implementation gave no implementation\n");
        IHTMLDocument5_Release(Document5);
    }
    if (Implementation)
    {
        hr = IHTMLDOMImplementation_QueryInterface(Implementation, &IID_IHTMLDOMImplementation2, (VOID **)&Implementation2);
        ok(hr == E_NOINTERFACE && !Implementation2,
           "on a page below document mode 9 the implementation gives IHTMLDOMImplementation2: %08lx %p\n", hr, Implementation2);
        if (Implementation2)
            IHTMLDOMImplementation2_Release(Implementation2);
        IHTMLDOMImplementation_Release(Implementation);
    }
    IHTMLDocument2_Release(Document);
}

START_TEST(WindowMembers)
{
    IHTMLDocument2 *Document = NULL;

    CoInitialize(NULL);
    TestImplementationBelow9();
    Document = LoadPage(Page);
    if (!Document)
        goto Done;

    TestImplementation(Document);
    TestWindow(Document);

Done:
    if (Document)
        IHTMLDocument2_Release(Document);
    CoUninitialize();
}
