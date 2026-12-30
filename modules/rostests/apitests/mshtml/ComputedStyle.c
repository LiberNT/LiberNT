/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IHTMLWindow7::getComputedStyle answers a style declaration that is read-only: put_display,
 *              removeProperty and setProperty answer the no-modification error (dom.c test_window and
 *              test_read_only_style, which hand the style to test_disp)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <dispex.h>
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

START_TEST(ComputedStyle)
{
    IHTMLDocument2 *Document = NULL;
    IHTMLWindow2 *Window = NULL;
    IHTMLWindow7 *Window7 = NULL;
    IHTMLElement *Body = NULL;
    IHTMLDOMNode *Node = NULL;
    IHTMLCSSStyleDeclaration *Style = NULL;
    IUnknown *Unknown = NULL;
    BSTR None, Display, Text;
    VARIANT Value;
    HRESULT hr;

    CoInitialize(NULL);
    Document = LoadPage(Page);
    if (!Document)
        goto Done;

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
    ok(hr == S_OK, "getComputedStyle failed: %08lx\n", hr);
    ok(Style != NULL, "getComputedStyle gave no style\n");
    if (!Style)
        goto Done;

    hr = IHTMLCSSStyleDeclaration_QueryInterface(Style, &IID_IUnknown, (VOID **)&Unknown);
    ok(hr == S_OK && Unknown, "QueryInterface(IUnknown) of the style returned %08lx\n", hr);
    if (Unknown)
        IUnknown_Release(Unknown);
    hr = IHTMLCSSStyleDeclaration_QueryInterface(Style, &IID_IDispatchEx, (VOID **)&Unknown);
    ok(hr == S_OK && Unknown, "QueryInterface(IDispatchEx) of the style returned %08lx\n", hr);
    if (Unknown)
        IUnknown_Release(Unknown);
    hr = IHTMLCSSStyleDeclaration_QueryInterface(Style, &IID_IProvideClassInfo, (VOID **)&Unknown);
    ok(hr == E_NOINTERFACE && !Unknown, "QueryInterface(IProvideClassInfo) of the style returned %08lx %p\n", hr, Unknown);

    None = SysAllocString(L"none");
    hr = IHTMLCSSStyleDeclaration_put_display(Style, None);
    ok(hr == 0x80700007, "put_display of the computed style returned %08lx\n", hr);
    Display = SysAllocString(L"display");
    hr = IHTMLCSSStyleDeclaration_removeProperty(Style, Display, &Text);
    ok(hr == 0x80700007, "removeProperty of the computed style returned %08lx\n", hr);
    V_VT(&Value) = VT_BSTR;
    V_BSTR(&Value) = None;
    hr = IHTMLCSSStyleDeclaration_setProperty(Style, Display, &Value, NULL);
    ok(hr == 0x80700007, "setProperty of the computed style returned %08lx\n", hr);
    SysFreeString(None);
    SysFreeString(Display);

    IHTMLCSSStyleDeclaration_Release(Style);

Done:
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
