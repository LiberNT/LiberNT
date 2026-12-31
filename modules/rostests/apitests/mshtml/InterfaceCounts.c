/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Reference counts of the interfaces of a page element
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <mshtml.h>

static const struct
{
    const char *Name;
    const IID *Iid;
} Interfaces[] =
{
    { "IHTMLElement", &IID_IHTMLElement },
    { "IHTMLElement2", &IID_IHTMLElement2 },
    { "IHTMLElement3", &IID_IHTMLElement3 },
    { "IHTMLElement4", &IID_IHTMLElement4 },
    { "IHTMLDOMNode", &IID_IHTMLDOMNode },
    { "IHTMLDOMNode2", &IID_IHTMLDOMNode2 },
    { "IHTMLUniqueName", &IID_IHTMLUniqueName },
};

static IHTMLDocument2 *LoadPage(const char *Html)
{
    IHTMLDocument2 *Document = NULL;
    IPersistStreamInit *Persist = NULL;
    IStream *Stream = NULL;
    LARGE_INTEGER Zero = {{0}};
    BSTR State;
    MSG Message;
    DWORD Start = GetTickCount();
    BOOL Complete = FALSE;

    if (FAILED(CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document)))
        return NULL;
    if (SUCCEEDED(IHTMLDocument2_QueryInterface(Document, &IID_IPersistStreamInit, (VOID **)&Persist)) &&
        SUCCEEDED(CreateStreamOnHGlobal(NULL, TRUE, &Stream)))
    {
        IStream_Write(Stream, Html, (ULONG)strlen(Html), NULL);
        IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
        IPersistStreamInit_Load(Persist, Stream);
        while (!Complete && GetTickCount() - Start < 20000)
        {
            while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
                DispatchMessageW(&Message);
            State = NULL;
            if (SUCCEEDED(IHTMLDocument2_get_readyState(Document, &State)) && State)
                Complete = !wcscmp(State, L"complete");
            SysFreeString(State);
            Sleep(5);
        }
        IStream_Release(Stream);
    }
    if (Persist)
        IPersistStreamInit_Release(Persist);
    if (Complete)
        return Document;
    IHTMLDocument2_Release(Document);
    return NULL;
}

static IDispatch *GetItem(IHTMLElementCollection *All, LONG Index)
{
    IDispatch *Item = NULL;
    VARIANT Position;

    V_VT(&Position) = VT_I4;
    V_I4(&Position) = Index;
    IHTMLElementCollection_item(All, Position, Position, &Item);
    return Item;
}

static void TestCounts(IHTMLElementCollection *All, LONG Index)
{
    IDispatch *Item = GetItem(All, Index);
    IUnknown *First, *Second;
    ULONG Count;
    UINT i;

    ok(Item != NULL, "Element %ld is missing\n", Index);
    if (!Item)
        return;
    for (i = 0; i < _countof(Interfaces); i++)
    {
        First = Second = NULL;
        IDispatch_QueryInterface(Item, Interfaces[i].Iid, (VOID **)&First);
        IDispatch_QueryInterface(Item, Interfaces[i].Iid, (VOID **)&Second);
        ok(First && Second, "Element %ld has no %s\n", Index, Interfaces[i].Name);
        if (!First || !Second)
            continue;
        ok(First != Second, "Element %ld: %s is the same object twice\n", Index, Interfaces[i].Name);
        Count = IUnknown_AddRef(First);
        ok(Count == 2, "Element %ld: %s has %lu references\n", Index, Interfaces[i].Name, Count);
        Count = IUnknown_Release(First);
        ok(Count == 1, "Element %ld: %s has %lu references\n", Index, Interfaces[i].Name, Count);
        Count = IUnknown_Release(Second);
        ok(Count == 0, "Element %ld: %s has %lu references\n", Index, Interfaces[i].Name, Count);
        Count = IUnknown_Release(First);
        ok(Count == 0, "Element %ld: %s has %lu references\n", Index, Interfaces[i].Name, Count);
    }
    IDispatch_Release(Item);
}

static void TestExtraRelease(IHTMLElementCollection *All, LONG Index, const WCHAR *Tag, BOOL ItemFirst)
{
    IDispatch *Item;
    IHTMLElement *Element;
    ULONG Count;
    BSTR Name;
    UINT Round;

    for (Round = 0; Round < 50; Round++)
    {
        Item = GetItem(All, Index);
        Element = NULL;
        Name = NULL;
        if (Item)
            IDispatch_QueryInterface(Item, &IID_IHTMLElement, (VOID **)&Element);
        ok(Element != NULL, "Element %ld is missing\n", Index);
        if (!Element)
            return;
        IHTMLElement_get_tagName(Element, &Name);
        ok(Name && !wcscmp(Name, Tag), "Element %ld is %ls\n", Index, Name ? Name : L"(null)");
        SysFreeString(Name);
        Count = IHTMLElement_AddRef(Element);
        IHTMLElement_Release(Element);
        ok(Count == 2, "Element %ld has %lu references\n", Index, Count);
        if (ItemFirst || Count != 2)
            IDispatch_Release(Item);
        IHTMLElement_Release(Element);
        if (Count != 2)
            return;
        if (!ItemFirst)
            IDispatch_Release(Item);
        Count = IHTMLElement_Release(Element);
        ok(Count != 0, "Element %ld was released again\n", Index);
    }
}

START_TEST(InterfaceCounts)
{
    static const WCHAR *Tags[] = { L"HTML", L"HEAD", L"TITLE", L"META", L"BODY", L"DIV", L"P", L"BUTTON" };
    IHTMLDocument2 *Document;
    IHTMLElementCollection *All = NULL;
    LONG Length = 0;
    UINT i;

    CoInitialize(NULL);
    Document = LoadPage("<html><head><title>t</title><meta name=\"m\" content=\"c\"></head>"
                        "<body><div>one</div><p>two</p><button>three</button></body></html>");
    ok(Document != NULL, "The page did not load\n");
    if (Document)
        IHTMLDocument2_get_all(Document, &All);
    if (All)
    {
        IHTMLElementCollection_get_length(All, &Length);
        ok(Length == _countof(Tags), "The page has %ld elements\n", Length);
        for (i = 0; i < _countof(Tags); i++)
            TestCounts(All, i);
        for (i = 0; i < _countof(Tags); i++)
        {
            TestExtraRelease(All, i, Tags[i], FALSE);
            TestExtraRelease(All, i, Tags[i], TRUE);
        }
        IHTMLElementCollection_Release(All);
    }
    if (Document)
        IHTMLDocument2_Release(Document);
    CoUninitialize();
}
