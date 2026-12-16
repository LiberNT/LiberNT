/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A body element created by the host and given a window event handler while it is detached can
 *              still be appended to and removed from the document body (dom.c test_body_window_events_libernt)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <dispex.h>
#include <mshtml.h>

static const CHAR Page[] = "<html><head></head><body><p>plain</p></body></html>";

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

/* the handler of a window event is put on the element through IDispatchEx, as dom.c does */
static HRESULT PutHandler(IDispatchEx *Dispex, LPCWSTR Name, LPCWSTR Code)
{
    DISPPARAMS Params;
    VARIANT Value;
    DISPID Id = DISPID_UNKNOWN, Named = DISPID_PROPERTYPUT;
    BSTR Text = SysAllocString(Name);
    HRESULT hr = IDispatchEx_GetDispID(Dispex, Text, fdexNameEnsure | fdexNameCaseSensitive, &Id);

    SysFreeString(Text);
    ok(hr == S_OK, "GetDispID(%ls) returned %08lx\n", Name, hr);
    if (FAILED(hr))
        return hr;
    Params.rgvarg = &Value;
    Params.rgdispidNamedArgs = &Named;
    Params.cArgs = 1;
    Params.cNamedArgs = 1;
    V_VT(&Value) = VT_BSTR;
    V_BSTR(&Value) = SysAllocString(Code);
    hr = IDispatchEx_InvokeEx(Dispex, Id, 0, DISPATCH_PROPERTYPUT, &Params, NULL, NULL, NULL);
    ok(hr == S_OK, "put of %ls on the detached body returned %08lx\n", Name, hr);
    SysFreeString(V_BSTR(&Value));
    return hr;
}

START_TEST(BodyWindowEvents)
{
    IHTMLDocument2 *Document = NULL;
    IHTMLElement *Body = NULL, *Element = NULL;
    IHTMLDOMNode *Parent = NULL, *Node = NULL, *Returned = NULL;
    IDispatchEx *Dispex = NULL;
    VARIANT Reference;
    BSTR Tag;
    HRESULT hr;

    CoInitialize(NULL);
    VariantInit(&Reference);
    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (!Document)
        goto Done;
    LoadText(Document, Page);
    hr = IHTMLDocument2_get_body(Document, &Body);
    ok(hr == S_OK && Body != NULL, "get_body returned %08lx %p\n", hr, Body);
    Tag = SysAllocString(L"body");
    hr = IHTMLDocument2_createElement(Document, Tag, &Element);
    ok(hr == S_OK && Element != NULL, "createElement(body) returned %08lx %p\n", hr, Element);
    SysFreeString(Tag);
    if (!Body || !Element)
        goto Done;

    hr = IHTMLElement_QueryInterface(Element, &IID_IDispatchEx, (VOID **)&Dispex);
    ok(hr == S_OK, "QueryInterface(IID_IDispatchEx) returned %08lx\n", hr);
    if (Dispex)
    {
        PutHandler(Dispex, L"onload", L"d()");
        IDispatchEx_Release(Dispex);
    }

    hr = IHTMLElement_QueryInterface(Body, &IID_IHTMLDOMNode, (VOID **)&Parent);
    ok(hr == S_OK, "QueryInterface(IID_IHTMLDOMNode) of the body returned %08lx\n", hr);
    hr = IHTMLElement_QueryInterface(Element, &IID_IHTMLDOMNode, (VOID **)&Node);
    ok(hr == S_OK, "QueryInterface(IID_IHTMLDOMNode) of the element returned %08lx\n", hr);
    if (Parent && Node)
    {
        /* a missing node is an argument error, not a failure (dom.c checks this before every append) */
        Returned = (IHTMLDOMNode *)(ULONG_PTR)1;
        hr = IHTMLDOMNode_appendChild(Parent, NULL, &Returned);
        ok(hr == E_INVALIDARG && Returned == NULL, "appendChild without a node returned %08lx %p, expected E_INVALIDARG and NULL\n",
           hr, Returned);
        Returned = (IHTMLDOMNode *)(ULONG_PTR)1;
        hr = IHTMLDOMNode_removeChild(Parent, NULL, &Returned);
        ok(hr == E_INVALIDARG && Returned == NULL, "removeChild without a node returned %08lx %p, expected E_INVALIDARG and NULL\n",
           hr, Returned);
        Returned = (IHTMLDOMNode *)(ULONG_PTR)1;
        VariantInit(&Reference);
        hr = IHTMLDOMNode_insertBefore(Parent, NULL, Reference, &Returned);
        ok(hr == E_INVALIDARG && Returned == NULL, "insertBefore without a node returned %08lx %p, expected E_INVALIDARG and NULL\n",
           hr, Returned);
        Returned = NULL;
        hr = IHTMLDOMNode_appendChild(Parent, Node, &Returned);
        ok(hr == S_OK, "appendChild of the detached body with its handler returned %08lx\n", hr);
        if (Returned)
        {
            IHTMLDOMNode_Release(Returned);
            Returned = NULL;
            hr = IHTMLDOMNode_removeChild(Parent, Node, &Returned);
            ok(hr == S_OK, "removeChild of the body with its handler returned %08lx\n", hr);
        }
        if (Returned)
            IHTMLDOMNode_Release(Returned);
    }
    if (Node)
        IHTMLDOMNode_Release(Node);
    if (Parent)
        IHTMLDOMNode_Release(Parent);
Done:
    if (Element)
        IHTMLElement_Release(Element);
    if (Body)
        IHTMLElement_Release(Body);
    if (Document)
        IHTMLDocument2_Release(Document);
    CoUninitialize();
}
