/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An element in the SVG namespace keeps its name as written: IHTMLElement::get_tagName of svg
 *              and circle answers "svg" and "circle" (dom.c test_create_elems on an IE9 page, dom.c:14643
 *              and 14649)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <mshtml.h>

static const CHAR Page[] =
    "<html><head><meta http-equiv=\"x-ua-compatible\" content=\"IE=9\"></head>"
    "<body><svg id=\"s\"><circle id=\"c\"></circle></svg><div id=\"d\"></div></body></html>";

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

static VOID CheckTag(IHTMLDocument3 *Document3, LPCWSTR Id, LPCWSTR Expected)
{
    IHTMLElement *Element = NULL;
    BSTR Name = NULL, IdBstr;
    HRESULT hr;

    IdBstr = SysAllocString(Id);
    hr = IHTMLDocument3_getElementById(Document3, IdBstr, &Element);
    ok(hr == S_OK && Element, "getElementById(%s) returned %08lx %p\n", wine_dbgstr_w(Id), hr, Element);
    SysFreeString(IdBstr);
    if (!Element)
        return;
    hr = IHTMLElement_get_tagName(Element, &Name);
    ok(hr == S_OK, "get_tagName of %s returned %08lx\n", wine_dbgstr_w(Id), hr);
    ok(Name && !wcscmp(Name, Expected), "tagName of %s is %s, expected %s\n", wine_dbgstr_w(Id),
       wine_dbgstr_w(Name), wine_dbgstr_w(Expected));
    SysFreeString(Name);
    IHTMLElement_Release(Element);
}

START_TEST(SvgTagName)
{
    IHTMLDocument2 *Document = NULL;
    IHTMLDocument3 *Document3 = NULL;
    IPersistStreamInit *Persist = NULL;
    IStream *Stream = NULL;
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

    hr = IHTMLDocument2_QueryInterface(Document, &IID_IHTMLDocument3, (VOID **)&Document3);
    ok(hr == S_OK && Document3, "QueryInterface(IID_IHTMLDocument3) returned %08lx\n", hr);
    if (!Document3)
        goto Done;

    CheckTag(Document3, L"s", L"svg");
    CheckTag(Document3, L"c", L"circle");
    /* an HTML element keeps its upper-case name */
    CheckTag(Document3, L"d", L"DIV");

    IHTMLDocument3_Release(Document3);

Done:
    if (Document)
        IHTMLDocument2_Release(Document);
    CoUninitialize();
}
