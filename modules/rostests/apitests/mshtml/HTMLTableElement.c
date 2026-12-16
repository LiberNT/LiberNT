/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IHTMLTable caption, tHead and tFoot creation and removal
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <mshtml.h>
#include <mshtmdid.h>

static const CHAR TablePage[] = "<html><body><table id=t><tbody><tr><td>x</td></tr></tbody></table></body></html>";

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

static IHTMLTable *TableById(IHTMLDocument2 *Document, LPCWSTR Id)
{
    IHTMLDocument3 *Document3 = NULL;
    IHTMLElement *Element = NULL;
    IHTMLTable *Table = NULL;
    BSTR Name = SysAllocString(Id);

    IHTMLDocument2_QueryInterface(Document, &IID_IHTMLDocument3, (VOID **)&Document3);
    if (Document3)
    {
        IHTMLDocument3_getElementById(Document3, Name, &Element);
        IHTMLDocument3_Release(Document3);
    }
    SysFreeString(Name);
    ok(Element != NULL, "no element with id %ls\n", Id);
    if (Element)
    {
        IHTMLElement_QueryInterface(Element, &IID_IHTMLTable, (VOID **)&Table);
        IHTMLElement_Release(Element);
    }
    ok(Table != NULL, "no IHTMLTable on %ls\n", Id);
    return Table;
}

static VOID TestCaption(IHTMLTable *Table)
{
    IHTMLTableCaption *Caption = NULL, *Current = NULL;
    HRESULT hr;

    hr = IHTMLTable_get_caption(Table, &Current);
    ok(hr == S_OK, "get_caption returned %08lx\n", hr);
    ok(Current == NULL, "a table without a caption returned %p\n", Current);
    if (Current)
        IHTMLTableCaption_Release(Current);

    hr = IHTMLTable_createCaption(Table, &Caption);
    ok(hr == S_OK, "createCaption returned %08lx\n", hr);
    ok(Caption != NULL, "createCaption returned no caption\n");

    Current = NULL;
    hr = IHTMLTable_get_caption(Table, &Current);
    ok(hr == S_OK, "get_caption returned %08lx\n", hr);
    ok(SameObject((IUnknown *)Current, (IUnknown *)Caption), "get_caption did not return the created caption\n");
    if (Current)
        IHTMLTableCaption_Release(Current);

    hr = IHTMLTable_deleteCaption(Table);
    ok(hr == S_OK, "deleteCaption returned %08lx\n", hr);
    Current = NULL;
    hr = IHTMLTable_get_caption(Table, &Current);
    ok(hr == S_OK, "get_caption returned %08lx\n", hr);
    ok(Current == NULL, "get_caption after deleteCaption returned %p\n", Current);
    if (Current)
        IHTMLTableCaption_Release(Current);
    if (Caption)
        IHTMLTableCaption_Release(Caption);
}

static VOID TestSection(IHTMLTable *Table, BOOL Head)
{
    IDispatch *Created = NULL;
    IHTMLTableSection *Current = NULL;
    LPCWSTR What = Head ? L"tHead" : L"tFoot";
    HRESULT hr;

    hr = Head ? IHTMLTable_get_tHead(Table, &Current) : IHTMLTable_get_tFoot(Table, &Current);
    ok(hr == S_OK, "get_%ls returned %08lx\n", What, hr);
    ok(Current == NULL, "a table without a %ls returned %p\n", What, Current);
    if (Current)
        IHTMLTableSection_Release(Current);

    hr = Head ? IHTMLTable_createTHead(Table, &Created) : IHTMLTable_createTFoot(Table, &Created);
    ok(hr == S_OK, "create %ls returned %08lx\n", What, hr);
    ok(Created != NULL, "create %ls returned no section\n", What);

    Current = NULL;
    hr = Head ? IHTMLTable_get_tHead(Table, &Current) : IHTMLTable_get_tFoot(Table, &Current);
    ok(hr == S_OK, "get_%ls returned %08lx\n", What, hr);
    ok(SameObject((IUnknown *)Current, (IUnknown *)Created), "get_%ls did not return the created section\n", What);
    if (Current)
        IHTMLTableSection_Release(Current);

    hr = Head ? IHTMLTable_deleteTHead(Table) : IHTMLTable_deleteTFoot(Table);
    ok(hr == S_OK, "delete %ls returned %08lx\n", What, hr);
    Current = NULL;
    hr = Head ? IHTMLTable_get_tHead(Table, &Current) : IHTMLTable_get_tFoot(Table, &Current);
    ok(hr == S_OK, "get_%ls returned %08lx\n", What, hr);
    ok(Current == NULL, "get_%ls after delete returned %p\n", What, Current);
    if (Current)
        IHTMLTableSection_Release(Current);
    if (Created)
        IDispatch_Release(Created);
}

START_TEST(HTMLTableElement)
{
    IHTMLDocument2 *Document;
    IHTMLTable *Table;

    OleInitialize(NULL);
    Document = LoadPage(TablePage);
    if (Document)
    {
        Table = TableById(Document, L"t");
        if (Table)
        {
            TestCaption(Table);
            TestSection(Table, TRUE);
            TestSection(Table, FALSE);
            IHTMLTable_Release(Table);
        }
        IHTMLDocument2_Release(Document);
    }
    OleUninitialize();
}
