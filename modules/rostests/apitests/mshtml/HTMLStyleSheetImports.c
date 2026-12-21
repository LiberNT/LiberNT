/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IHTMLStyleSheet addImport, removeImport and imports in document mode 7
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <mshtml.h>
#include <mshtmdid.h>

static const CHAR Mode7Page[] =
    "<!DOCTYPE html><html><head><meta http-equiv=\"x-ua-compatible\" content=\"IE=7\">"
    "<style id=\"st\">p { color: red }</style></head><body></body></html>";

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

static BOOL SameObject(IUnknown *Left, IUnknown *Right)
{
    IUnknown *A = NULL, *B = NULL;
    BOOL Same;

    if (!Left || !Right)
        return Left == Right;
    IUnknown_QueryInterface(Left, &IID_IUnknown, (VOID **)&A);
    IUnknown_QueryInterface(Right, &IID_IUnknown, (VOID **)&B);
    Same = A && A == B;
    if (A)
        IUnknown_Release(A);
    if (B)
        IUnknown_Release(B);
    return Same;
}

static IHTMLStyleSheet *StyleSheet(IHTMLDocument2 *Document)
{
    IHTMLDocument3 *Document3 = NULL;
    IHTMLElement *Element = NULL;
    IHTMLStyleElement *Style = NULL;
    IHTMLStyleSheet *Sheet = NULL;
    BSTR Id = SysAllocString(L"st");
    HRESULT hr;

    IHTMLDocument2_QueryInterface(Document, &IID_IHTMLDocument3, (VOID **)&Document3);
    ok(Document3 != NULL, "no IHTMLDocument3\n");
    if (Document3)
    {
        IHTMLDocument3_getElementById(Document3, Id, &Element);
        IHTMLDocument3_Release(Document3);
    }
    SysFreeString(Id);
    ok(Element != NULL, "style element not found\n");
    if (!Element)
        return NULL;
    hr = IHTMLElement_QueryInterface(Element, &IID_IHTMLStyleElement, (VOID **)&Style);
    ok(hr == S_OK, "QueryInterface(IHTMLStyleElement) returned %08lx\n", hr);
    IHTMLElement_Release(Element);
    if (!Style)
        return NULL;
    hr = IHTMLStyleElement_get_styleSheet(Style, &Sheet);
    ok(hr == S_OK && Sheet, "get_styleSheet returned %08lx %p\n", hr, Sheet);
    IHTMLStyleElement_Release(Style);
    return Sheet;
}

static VOID CheckImports(IHTMLStyleSheet *Sheet, LONG Expected, const WCHAR *First, const char *Step)
{
    IHTMLStyleSheetsCollection *Imports = NULL;
    IHTMLStyleSheet *Child = NULL;
    IHTMLStyleSheet *Parent = NULL;
    IDispatch *Dispatch = NULL;
    VARIANT Index, Item;
    BSTR Href = NULL;
    LONG Length = -1;
    HRESULT hr;

    hr = IHTMLStyleSheet_get_imports(Sheet, &Imports);
    ok(hr == S_OK && Imports, "%s: get_imports returned %08lx %p\n", Step, hr, Imports);
    if (!Imports)
        return;
    hr = IHTMLStyleSheetsCollection_get_length(Imports, &Length);
    ok(hr == S_OK && Length == Expected, "%s: imports length = %ld, expected %ld (hr %08lx)\n", Step, Length, Expected, hr);
    if (First && Length > 0)
    {
        V_VT(&Index) = VT_I4;
        V_I4(&Index) = 0;
        VariantInit(&Item);
        hr = IHTMLStyleSheetsCollection_item(Imports, &Index, &Item);
        ok(hr == S_OK && V_VT(&Item) == VT_DISPATCH, "%s: imports item(0) returned %08lx vt %d\n", Step, hr, V_VT(&Item));
        if (hr == S_OK && V_VT(&Item) == VT_DISPATCH && V_DISPATCH(&Item))
        {
            Dispatch = V_DISPATCH(&Item);
            IDispatch_QueryInterface(Dispatch, &IID_IHTMLStyleSheet, (VOID **)&Child);
        }
        ok(Child != NULL, "%s: imports item(0) is not a style sheet\n", Step);
        if (Child)
        {
            hr = IHTMLStyleSheet_get_href(Child, &Href);
            ok(hr == S_OK && Href && !wcscmp(Href, First), "%s: imports[0].href = %ls, expected %ls\n", Step,
               Href ? Href : L"(null)", First);
            SysFreeString(Href);
            hr = IHTMLStyleSheet_get_parentStyleSheet(Child, &Parent);
            ok(hr == S_OK && SameObject((IUnknown *)Parent, (IUnknown *)Sheet), "%s: imports[0].parentStyleSheet is not the sheet\n", Step);
            if (Parent)
                IHTMLStyleSheet_Release(Parent);
            IHTMLStyleSheet_Release(Child);
        }
        VariantClear(&Item);
    }
    IHTMLStyleSheetsCollection_Release(Imports);
}

static LONG RuleCount(IHTMLStyleSheet *Sheet)
{
    IHTMLStyleSheetRulesCollection *Rules = NULL;
    LONG Length = -1;

    if (SUCCEEDED(IHTMLStyleSheet_get_rules(Sheet, &Rules)) && Rules)
    {
        IHTMLStyleSheetRulesCollection_get_length(Rules, &Length);
        IHTMLStyleSheetRulesCollection_Release(Rules);
    }
    return Length;
}

static VOID TestImports(IHTMLStyleSheet *Sheet)
{
    BSTR A = SysAllocString(L"a.css"), B = SysAllocString(L"b.css");
    BSTR Selector = SysAllocString(L"div"), Style = SysAllocString(L"color: blue");
    LONG Index = -2;
    HRESULT hr;

    CheckImports(Sheet, 0, NULL, "initial");
    ok(RuleCount(Sheet) == 1, "initial rules length = %ld\n", RuleCount(Sheet));

    hr = IHTMLStyleSheet_addImport(Sheet, A, -1, &Index);
    ok(hr == S_OK && Index == 0, "addImport(a.css, -1) returned %08lx index %ld\n", hr, Index);
    Index = -2;
    hr = IHTMLStyleSheet_addImport(Sheet, B, 0, &Index);
    ok(hr == S_OK && Index == 0, "addImport(b.css, 0) returned %08lx index %ld\n", hr, Index);
    CheckImports(Sheet, 2, L"b.css", "after addImport");
    ok(RuleCount(Sheet) == 1, "rules length after addImport = %ld\n", RuleCount(Sheet));

    Index = -2;
    hr = IHTMLStyleSheet_addRule(Sheet, Selector, Style, -1, &Index);
    ok(hr == S_OK && Index == -1, "addRule returned %08lx index %ld, expected -1\n", hr, Index);
    CheckImports(Sheet, 2, L"b.css", "after addRule");
    ok(RuleCount(Sheet) == 2, "rules length after addRule = %ld\n", RuleCount(Sheet));

    hr = IHTMLStyleSheet_removeImport(Sheet, 0);
    ok(hr == S_OK, "removeImport(0) returned %08lx\n", hr);
    CheckImports(Sheet, 1, L"a.css", "after removeImport");
    ok(RuleCount(Sheet) == 2, "rules length after removeImport = %ld\n", RuleCount(Sheet));

    SysFreeString(A);
    SysFreeString(B);
    SysFreeString(Selector);
    SysFreeString(Style);
}

START_TEST(HTMLStyleSheetImports)
{
    IHTMLDocument2 *Document;
    IHTMLStyleSheet *Sheet;

    OleInitialize(NULL);
    Document = LoadPage(Mode7Page);
    if (Document)
    {
        Sheet = StyleSheet(Document);
        if (Sheet)
        {
            TestImports(Sheet);
            IHTMLStyleSheet_Release(Sheet);
        }
        IHTMLDocument2_Release(Document);
    }
    OleUninitialize();
}
