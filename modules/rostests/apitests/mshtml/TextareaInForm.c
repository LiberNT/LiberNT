/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A textarea that an innerHTML put parses into a form inside a div is found by
 *              IHTMLElementCollection::item of document.all, in every document mode
 *              (dom.c test_textarea_element, run by run_domtest for the plain page and the IE=9 page)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <mshtml.h>

static const CHAR Page[] = "<html></html>";
static const CHAR Mode8Page[] =
    "<!DOCTYPE html>\n"
    "<html>"
    " <head>"
    "  <meta http-equiv=\"x-ua-compatible\" content=\"IE=8\" />"
    " </head>"
    " <body>"
    " </body>"
    "</html>";
static const CHAR Mode9Page[] =
    "<!DOCTYPE html>\n"
    "<html>"
    " <head>"
    "  <meta http-equiv=\"x-ua-compatible\" content=\"IE=9\" />"
    " </head>"
    " <body>"
    " </body>"
    "</html>";
static const CHAR Mode11Page[] =
    "<!DOCTYPE html>\n"
    "<html>"
    " <head>"
    "  <meta http-equiv=\"x-ua-compatible\" content=\"IE=11\" />"
    " </head>"
    " <body>"
    " </body>"
    "</html>";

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

static IDispatch *FindInAll(IHTMLDocument2 *Document, LPCWSTR Name, HRESULT *Result)
{
    IHTMLElementCollection *All = NULL;
    IDispatch *Item = NULL;
    VARIANT Key, Index;

    V_VT(&Key) = VT_BSTR;
    V_BSTR(&Key) = SysAllocString(Name);
    V_VT(&Index) = VT_EMPTY;
    *Result = IHTMLDocument2_get_all(Document, &All);
    ok(*Result == S_OK && All != NULL, "get_all returned %08lx %p\n", *Result, All);
    *Result = All ? IHTMLElementCollection_item(All, Key, Index, &Item) : E_POINTER;
    if (All)
        IHTMLElementCollection_Release(All);
    SysFreeString(V_BSTR(&Key));
    return Item;
}

/* dom.c test_dom_elements and test_textarea_element: a div in the body, then a form with a textarea inside it */
static VOID TestTextareaInForm(const CHAR *Mode, const CHAR *Text)
{
    IHTMLDocument2 *Document = NULL;
    IHTMLDocument3 *Document3 = NULL;
    IHTMLElement *Body = NULL, *Parent = NULL, *Element = NULL;
    IDispatch *Item = NULL, *FormItem = NULL;
    BSTR Tag = NULL, Html = NULL;
    HRESULT hr;

    Document = LoadPage(Text);
    if (!Document)
        goto Done;

    hr = IHTMLDocument2_get_body(Document, &Body);
    ok(hr == S_OK && Body != NULL, "%s: get_body returned %08lx %p\n", Mode, hr, Body);
    if (!Body)
        goto Done;
    hr = IHTMLElement_put_innerHTML(Body, L"<div id=\"parentdiv\"></div>");
    ok(hr == S_OK, "%s: put_innerHTML of the body returned %08lx\n", Mode, hr);
    IHTMLElement_Release(Body);
    Body = NULL;

    hr = IHTMLDocument2_QueryInterface(Document, &IID_IHTMLDocument3, (VOID **)&Document3);
    ok(hr == S_OK, "%s: QueryInterface(IID_IHTMLDocument3) returned %08lx\n", Mode, hr);
    if (!Document3)
        goto Done;
    hr = IHTMLDocument3_getElementById(Document3, L"parentdiv", &Parent);
    ok(hr == S_OK && Parent != NULL, "%s: getElementById(parentdiv) returned %08lx %p\n", Mode, hr, Parent);
    if (!Parent)
        goto Done;

    hr = IHTMLElement_put_innerHTML(Parent, L"<form id=\"fid\"><textarea id=\"ta\"></textarea></form>");
    ok(hr == S_OK, "%s: put_innerHTML of the div returned %08lx\n", Mode, hr);
    hr = IHTMLElement_get_innerHTML(Parent, &Html);
    trace("%s: the div holds %ls\n", Mode, Html ? Html : (BSTR)L"(null)");

    Item = FindInAll(Document, L"ta", &hr);
    ok(hr == S_OK, "%s: all.item(ta) returned %08lx\n", Mode, hr);
    ok(Item != NULL, "%s: all.item(ta) found no element though the div holds %ls\n", Mode, Html ? Html : (BSTR)L"(null)");
    if (Item)
    {
        hr = IDispatch_QueryInterface(Item, &IID_IHTMLElement, (VOID **)&Element);
        ok(hr == S_OK && Element != NULL, "%s: all.item(ta) is an IHTMLElement: %08lx\n", Mode, hr);
        if (Element)
        {
            hr = IHTMLElement_get_tagName(Element, &Tag);
            ok(hr == S_OK && Tag && !lstrcmpiW(Tag, L"TEXTAREA"), "%s: all.item(ta) has the tag %ls\n", Mode,
               Tag ? Tag : (BSTR)L"(null)");
            SysFreeString(Tag);
            Tag = NULL;
            IHTMLElement_Release(Element);
            Element = NULL;
        }
    }

    FormItem = FindInAll(Document, L"fid", &hr);
    ok(hr == S_OK, "%s: all.item(fid) returned %08lx\n", Mode, hr);
    ok(FormItem != NULL, "%s: all.item(fid) found no element\n", Mode);
    if (FormItem)
    {
        hr = IDispatch_QueryInterface(FormItem, &IID_IHTMLElement, (VOID **)&Element);
        ok(hr == S_OK && Element != NULL, "%s: all.item(fid) is an IHTMLElement: %08lx\n", Mode, hr);
        if (Element)
        {
            hr = IHTMLElement_get_tagName(Element, &Tag);
            ok(hr == S_OK && Tag && !lstrcmpiW(Tag, L"FORM"), "%s: all.item(fid) has the tag %ls\n", Mode,
               Tag ? Tag : (BSTR)L"(null)");
            IHTMLElement_Release(Element);
        }
    }

Done:
    SysFreeString(Tag);
    SysFreeString(Html);
    if (Item)
        IDispatch_Release(Item);
    if (FormItem)
        IDispatch_Release(FormItem);
    if (Body)
        IHTMLElement_Release(Body);
    if (Parent)
        IHTMLElement_Release(Parent);
    if (Document3)
        IHTMLDocument3_Release(Document3);
    if (Document)
        IHTMLDocument2_Release(Document);
}

START_TEST(TextareaInForm)
{
    CoInitialize(NULL);
    TestTextareaInForm("quirks", Page);
    TestTextareaInForm("mode 8", Mode8Page);
    TestTextareaInForm("mode 9", Mode9Page);
    TestTextareaInForm("mode 11", Mode11Page);
    CoUninitialize();
}
