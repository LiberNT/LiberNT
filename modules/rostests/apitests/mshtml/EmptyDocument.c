/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A page whose text parses to no element (a one-byte document, as the iframe of the iframe_location
 *              test of the script suite loads): the document is complete, has no body, and its title is empty
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <mshtml.h>

/* the emptyfile of the script suite's protocol: one byte */
static const CHAR Page[] = " ";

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

START_TEST(EmptyDocument)
{
    IHTMLDocument2 *Document = NULL;
    IPersistStreamInit *Persist = NULL;
    IStream *Stream = NULL;
    IHTMLElement *Body = (IHTMLElement *)0xdeadbeef;
    IHTMLWindow2 *Window = NULL;
    LARGE_INTEGER Zero = { { 0 } };
    BSTR Ready;
    BSTR Title;
    HRESULT hr;

    CoInitialize(NULL);
    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (!Document)
        goto Done;
    hr = CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    ok(hr == S_OK, "CreateStreamOnHGlobal returned %08lx\n", hr);
    if (Stream)
    {
        IStream_Write(Stream, Page, (ULONG)strlen(Page), NULL);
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

    hr = IHTMLDocument2_get_body(Document, &Body);
    ok(hr == S_OK, "get_body failed: %08lx\n", hr);
    ok(!Body, "body of a page without an element = %p\n", Body);
    if (Body)
        IHTMLElement_Release(Body);

    Title = (BSTR)0xdeadbeef;
    hr = IHTMLDocument2_get_title(Document, &Title);
    ok(hr == S_OK, "get_title failed: %08lx\n", hr);
    ok(Title && !*Title, "title of a page without an element = %s\n", wine_dbgstr_w(Title));
    SysFreeString(Title);

    hr = IHTMLDocument2_get_parentWindow(Document, &Window);
    ok(hr == S_OK && Window, "get_parentWindow returned %08lx %p\n", hr, Window);
    if (Window)
        IHTMLWindow2_Release(Window);

    Ready = (BSTR)0xdeadbeef;
    hr = IHTMLDocument2_get_readyState(Document, &Ready);
    ok(hr == S_OK, "get_readyState returned %08lx\n", hr);
    ok(Ready && !wcscmp(Ready, L"complete"), "readyState of a page without an element = %s\n", wine_dbgstr_w(Ready));
    SysFreeString(Ready);

Done:
    if (Document)
        IHTMLDocument2_Release(Document);
    CoUninitialize();
}
