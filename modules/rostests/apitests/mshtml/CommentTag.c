/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     getElementsByTagName with the tag of a comment answers a collection: empty for a comment element
 *              and for a page without one (dom.c test_create_elems, _test_elem_getelembytag with ET_COMMENT)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <mshtml.h>

static const CHAR Page[] = "<html></html>";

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

/* dom.c _test_elem_collection for an empty collection: no item at index 0 */
static VOID CheckEmpty(LPCWSTR Where, IHTMLElementCollection *Collection)
{
    VARIANT Name, Index;
    IDispatch *Item;
    LONG Length = -1;
    HRESULT hr;

    if (!Collection)
        return;
    hr = IHTMLElementCollection_get_length(Collection, &Length);
    ok(hr == S_OK && Length == 0, "%ls: the collection has %ld items (%08lx), expected 0\n", Where, Length, hr);
    V_VT(&Name) = VT_I4;
    V_I4(&Name) = 0;
    V_VT(&Index) = VT_EMPTY;
    Item = (IDispatch *)(ULONG_PTR)0xdeadbeef;
    hr = IHTMLElementCollection_item(Collection, Name, Index, &Item);
    ok(hr == S_OK && Item == NULL, "%ls: item(0) returned %08lx %p, expected S_OK and no item\n", Where, hr, Item);
}

START_TEST(CommentTag)
{
    IHTMLDocument2 *Document = NULL;
    IHTMLDocument3 *Document3 = NULL;
    IHTMLDocument5 *Document5 = NULL;
    IHTMLElement2 *Element2 = NULL;
    IHTMLDOMNode *Comment = NULL;
    IHTMLElementCollection *Collection = NULL;
    BSTR Text, Tag;
    HRESULT hr;

    CoInitialize(NULL);
    Document = LoadPage(Page);
    if (!Document)
        goto Done;

    hr = IHTMLDocument2_QueryInterface(Document, &IID_IHTMLDocument5, (VOID **)&Document5);
    ok(hr == S_OK, "QueryInterface(IID_IHTMLDocument5) returned %08lx\n", hr);
    Text = SysAllocString(L"testing");
    if (Document5)
    {
        hr = IHTMLDocument5_createComment(Document5, Text, &Comment);
        ok(hr == S_OK && Comment != NULL, "createComment returned %08lx %p\n", hr, Comment);
    }
    SysFreeString(Text);
    if (Comment)
    {
        hr = IHTMLDOMNode_QueryInterface(Comment, &IID_IHTMLElement2, (VOID **)&Element2);
        ok(hr == S_OK, "QueryInterface(IID_IHTMLElement2) of the comment returned %08lx\n", hr);
        if (Element2)
        {
            Tag = SysAllocString(L"!");
            hr = IHTMLElement2_getElementsByTagName(Element2, Tag, &Collection);
            ok(hr == S_OK, "getElementsByTagName(!) of a comment returned %08lx\n", hr);
            ok(Collection != NULL, "getElementsByTagName(!) of a comment gave no collection\n");
            SysFreeString(Tag);
            CheckEmpty(L"comment", Collection);
            if (Collection)
            {
                IHTMLElementCollection_Release(Collection);
                Collection = NULL;
            }
            IHTMLElement2_Release(Element2);
        }
        IHTMLDOMNode_Release(Comment);
    }

    hr = IHTMLDocument2_QueryInterface(Document, &IID_IHTMLDocument3, (VOID **)&Document3);
    ok(hr == S_OK, "QueryInterface(IID_IHTMLDocument3) returned %08lx\n", hr);
    if (Document3)
    {
        Tag = SysAllocString(L"!");
        hr = IHTMLDocument3_getElementsByTagName(Document3, Tag, &Collection);
        ok(hr == S_OK, "getElementsByTagName(!) of the page returned %08lx\n", hr);
        ok(Collection != NULL, "getElementsByTagName(!) of the page gave no collection\n");
        SysFreeString(Tag);
        CheckEmpty(L"page", Collection);
        IHTMLDocument3_Release(Document3);
    }

Done:
    if (Collection)
        IHTMLElementCollection_Release(Collection);
    if (Document5)
        IHTMLDocument5_Release(Document5);
    if (Document)
        IHTMLDocument2_Release(Document);
    CoUninitialize();
}
