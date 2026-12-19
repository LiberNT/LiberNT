/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The computed style of an element has type information: one type info, whose interface is
 *              DispHTMLW3CComputedStyle (dom.c test_window, test_disp at dom.c:8294; mshtml.idl)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <mshtml.h>

static const CHAR Page[] = "<html><body><div id=\"d\" style=\"display:none\">x</div></body></html>";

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

START_TEST(ComputedStyleInfo)
{
    IHTMLDocument2 *Document = NULL;
    IHTMLWindow2 *Window = NULL;
    IHTMLWindow7 *Window7 = NULL;
    IHTMLElement *Body = NULL;
    IHTMLDOMNode *Node = NULL;
    IHTMLCSSStyleDeclaration *Style = NULL;
    IDispatch *Dispatch = NULL;
    ITypeInfo *Info = NULL;
    IPersistStreamInit *Persist = NULL;
    IStream *Stream = NULL;
    TYPEATTR *Attr = NULL;
    UINT Count = 0;
    LARGE_INTEGER Zero = { { 0 } };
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

    hr = IHTMLDocument2_get_parentWindow(Document, &Window);
    ok(hr == S_OK && Window, "get_parentWindow returned %08lx %p\n", hr, Window);
    if (Window)
        hr = IHTMLWindow2_QueryInterface(Window, &IID_IHTMLWindow7, (VOID **)&Window7);
    ok(hr == S_OK && Window7, "QueryInterface(IID_IHTMLWindow7) returned %08lx\n", hr);
    hr = IHTMLDocument2_get_body(Document, &Body);
    ok(hr == S_OK && Body, "get_body returned %08lx %p\n", hr, Body);
    if (Body)
        hr = IHTMLElement_QueryInterface(Body, &IID_IHTMLDOMNode, (VOID **)&Node);
    ok(hr == S_OK && Node, "QueryInterface(IID_IHTMLDOMNode) of the body returned %08lx\n", hr);
    if (!Window7 || !Node)
        goto Done;

    hr = IHTMLWindow7_getComputedStyle(Window7, Node, NULL, &Style);
    ok(hr == S_OK && Style, "getComputedStyle returned %08lx %p\n", hr, Style);
    if (!Style)
        goto Done;
    hr = IHTMLCSSStyleDeclaration_QueryInterface(Style, &IID_IDispatch, (VOID **)&Dispatch);
    ok(hr == S_OK && Dispatch, "QueryInterface(IID_IDispatch) of the style returned %08lx\n", hr);
    if (!Dispatch)
        goto Done;

    hr = IDispatch_GetTypeInfoCount(Dispatch, &Count);
    ok(hr == S_OK, "GetTypeInfoCount returned %08lx\n", hr);
    ok(Count == 1, "GetTypeInfoCount gave %u type infos\n", Count);
    hr = IDispatch_GetTypeInfo(Dispatch, 0, LOCALE_SYSTEM_DEFAULT, &Info);
    ok(hr == S_OK && Info, "GetTypeInfo(0) returned %08lx %p\n", hr, Info);
    if (Info)
    {
        hr = ITypeInfo_GetTypeAttr(Info, &Attr);
        ok(hr == S_OK && Attr, "GetTypeAttr returned %08lx %p\n", hr, Attr);
        ok(Attr && !memcmp(&Attr->guid, &DIID_DispHTMLW3CComputedStyle, sizeof(GUID)),
           "the type info of the computed style has the interface %s, expected DispHTMLW3CComputedStyle\n",
           Attr ? wine_dbgstr_guid(&Attr->guid) : wine_dbgstr_guid(&GUID_NULL));
        if (Attr)
            ITypeInfo_ReleaseTypeAttr(Info, Attr);
        ITypeInfo_Release(Info);
    }

Done:
    if (Dispatch)
        IDispatch_Release(Dispatch);
    if (Style)
        IHTMLCSSStyleDeclaration_Release(Style);
    if (Node)
        IHTMLDOMNode_Release(Node);
    if (Body)
        IHTMLElement_Release(Body);
    if (Window7)
        IHTMLWindow7_Release(Window7);
    if (Window)
        IHTMLWindow2_Release(Window);
    if (Document)
        IHTMLDocument2_Release(Document);
    CoUninitialize();
}
