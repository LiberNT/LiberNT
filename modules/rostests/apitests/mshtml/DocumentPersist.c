/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     CLSID_HTMLDocument IPersistMoniker class id and current moniker, IPersistStreamInit loads
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <ocidl.h>
#include <urlmon.h>
#include <mshtml.h>
#include <mshtmdid.h>

static const CHAR FilePage[] = "<html><head><title>moniker</title></head><body>moniker</body></html>";
static const CHAR StreamPage[] = "<html><head><title>stream</title></head><body>stream</body></html>";

static ULONG StreamReads;
static ULONG StreamDirtyCounts;

static HRESULT WINAPI Stream_QueryInterface(IStream *This, REFIID Iid, void **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_ISequentialStream) || IsEqualIID(Iid, &IID_IStream))
    {
        *Object = This;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Stream_AddRef(IStream *This)
{
    return 2;
}

static ULONG WINAPI Stream_Release(IStream *This)
{
    return 1;
}

static HRESULT WINAPI Stream_Read(IStream *This, void *Buffer, ULONG Size, ULONG *Read)
{
    StreamReads++;
    if (!Read)
        return E_POINTER;
    if (*Read)
        StreamDirtyCounts++;
    if (StreamReads > 2)
        return E_FAIL;
    if (StreamReads == 2)
        return S_FALSE;
    if (Size < sizeof(StreamPage) - 1)
        return E_FAIL;
    memcpy(Buffer, StreamPage, sizeof(StreamPage) - 1);
    *Read = sizeof(StreamPage) - 1;
    return S_OK;
}

static HRESULT WINAPI Stream_Write(IStream *This, const void *Buffer, ULONG Size, ULONG *Written)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Stream_Seek(IStream *This, LARGE_INTEGER Move, DWORD Origin, ULARGE_INTEGER *Position)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Stream_SetSize(IStream *This, ULARGE_INTEGER Size)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Stream_CopyTo(IStream *This, IStream *Target, ULARGE_INTEGER Size, ULARGE_INTEGER *Read,
                                    ULARGE_INTEGER *Written)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Stream_Commit(IStream *This, DWORD Flags)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Stream_Revert(IStream *This)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Stream_LockRegion(IStream *This, ULARGE_INTEGER Offset, ULARGE_INTEGER Size, DWORD Type)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Stream_UnlockRegion(IStream *This, ULARGE_INTEGER Offset, ULARGE_INTEGER Size, DWORD Type)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Stream_Stat(IStream *This, STATSTG *Stat, DWORD Flags)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Stream_Clone(IStream *This, IStream **Clone)
{
    return E_NOTIMPL;
}

static const IStreamVtbl StreamVtbl = {
    Stream_QueryInterface, Stream_AddRef, Stream_Release, Stream_Read, Stream_Write, Stream_Seek,
    Stream_SetSize, Stream_CopyTo, Stream_Commit, Stream_Revert, Stream_LockRegion, Stream_UnlockRegion,
    Stream_Stat, Stream_Clone
};

static IStream EndStream = { &StreamVtbl };

static VOID CheckMonikerName(IPersistMoniker *Persist, LPCWSTR Expected, PCSTR What)
{
    IMoniker *Moniker = NULL;
    LPOLESTR Name = NULL;
    HRESULT hr;

    hr = IPersistMoniker_GetCurMoniker(Persist, &Moniker);
    ok(hr == S_OK, "%s: GetCurMoniker returned %08lx\n", What, hr);
    if (FAILED(hr) || !Moniker)
        return;
    hr = IMoniker_GetDisplayName(Moniker, NULL, NULL, &Name);
    ok(hr == S_OK, "%s: GetDisplayName returned %08lx\n", What, hr);
    if (SUCCEEDED(hr))
        ok(!lstrcmpW(Name, Expected), "%s: moniker is %ls, expected %ls\n", What, Name, Expected);
    CoTaskMemFree(Name);
    IMoniker_Release(Moniker);
}

static IMoniker *CreatePageMoniker(WCHAR *Path, DWORD Size)
{
    WCHAR Url[MAX_PATH + 16];
    IMoniker *Moniker = NULL;
    HANDLE File;
    DWORD Written;
    HRESULT hr;

    GetTempPathW(Size, Path);
    lstrcatW(Path, L"lntweb_persist.htm");
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFile failed: %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return NULL;
    WriteFile(File, FilePage, sizeof(FilePage) - 1, &Written, NULL);
    CloseHandle(File);
    lstrcpyW(Url, L"file:///");
    lstrcatW(Url, Path);
    hr = CreateURLMoniker(NULL, Url, &Moniker);
    ok(hr == S_OK, "CreateURLMoniker returned %08lx\n", hr);
    return Moniker;
}

START_TEST(DocumentPersistMoniker)
{
    IPersistMoniker *Persist = NULL;
    IPersistStreamInit *StreamInit = NULL;
    IMoniker *Moniker = (IMoniker *)(ULONG_PTR)0xdeadbeef, *FileMoniker, *Current = NULL;
    WCHAR Path[MAX_PATH];
    CLSID Clsid;
    HRESULT hr;

    hr = OleInitialize(NULL);
    ok(hr == S_OK, "OleInitialize returned %08lx\n", hr);
    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IPersistMoniker, (VOID **)&Persist);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (FAILED(hr))
        goto Uninit;

    hr = IPersistMoniker_GetClassID(Persist, NULL);
    ok(hr == E_INVALIDARG, "GetClassID(NULL) returned %08lx\n", hr);
    hr = IPersistMoniker_GetClassID(Persist, &Clsid);
    ok(hr == S_OK, "GetClassID returned %08lx\n", hr);
    ok(IsEqualCLSID(&Clsid, &CLSID_HTMLDocument), "GetClassID gave another class\n");

    hr = IPersistMoniker_GetCurMoniker(Persist, &Moniker);
    ok(hr == E_UNEXPECTED, "GetCurMoniker before any load returned %08lx\n", hr);
    ok(Moniker == (IMoniker *)(ULONG_PTR)0xdeadbeef, "GetCurMoniker before any load set the moniker to %p\n", Moniker);

    hr = IPersistMoniker_QueryInterface(Persist, &IID_IPersistStreamInit, (VOID **)&StreamInit);
    ok(hr == S_OK, "QueryInterface(IPersistStreamInit) returned %08lx\n", hr);
    if (StreamInit)
    {
        hr = IPersistStreamInit_InitNew(StreamInit);
        ok(hr == S_OK, "InitNew returned %08lx\n", hr);
        CheckMonikerName(Persist, L"about:blank", "after InitNew");
    }

    FileMoniker = CreatePageMoniker(Path, ARRAYSIZE(Path));
    if (FileMoniker)
    {
        hr = IPersistMoniker_Load(Persist, FALSE, FileMoniker, NULL, 0);
        ok(hr == S_OK, "Load(moniker) returned %08lx\n", hr);
        hr = IPersistMoniker_GetCurMoniker(Persist, &Current);
        ok(hr == S_OK, "GetCurMoniker after Load(moniker) returned %08lx\n", hr);
        ok(Current == FileMoniker, "GetCurMoniker gave %p, the loaded moniker is %p\n", Current, FileMoniker);
        if (Current)
            IMoniker_Release(Current);
        IMoniker_Release(FileMoniker);
        DeleteFileW(Path);
    }

    if (StreamInit)
        IPersistStreamInit_Release(StreamInit);
    IPersistMoniker_Release(Persist);
Uninit:
    OleUninitialize();
}

START_TEST(DocumentUnloaded)
{
    IHTMLDocument2 *Document = NULL;
    IHTMLDocument3 *Document3 = NULL;
    IHTMLElement *Element = (IHTMLElement *)(ULONG_PTR)0xdeadbeef;
    BSTR Title = NULL;
    HRESULT hr;

    hr = OleInitialize(NULL);
    ok(hr == S_OK, "OleInitialize returned %08lx\n", hr);
    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (FAILED(hr))
        goto Uninit;

    hr = IHTMLDocument2_get_title(Document, &Title);
    ok(hr == S_OK && Title && !*Title, "get_title returned %08lx \"%ls\"\n", hr, Title ? Title : L"(null)");
    SysFreeString(Title);
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IHTMLDocument3, (VOID **)&Document3);
    ok(hr == S_OK, "QueryInterface(IHTMLDocument3) returned %08lx\n", hr);
    if (Document3)
    {
        hr = IHTMLDocument3_get_documentElement(Document3, &Element);
        ok(hr == S_OK, "get_documentElement returned %08lx\n", hr);
        ok(Element == NULL, "a document that was never loaded has the root element %p\n", Element);
        if (SUCCEEDED(hr) && Element)
            IHTMLElement_Release(Element);
        IHTMLDocument3_Release(Document3);
    }
    IHTMLDocument2_Release(Document);
Uninit:
    OleUninitialize();
}

START_TEST(DocumentStreamRead)
{
    IPersistStreamInit *Persist = NULL;
    IHTMLDocument2 *Document = NULL;
    HRESULT hr;

    hr = OleInitialize(NULL);
    ok(hr == S_OK, "OleInitialize returned %08lx\n", hr);
    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (FAILED(hr))
        goto Uninit;
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersistStreamInit, (VOID **)&Persist);
    ok(hr == S_OK, "QueryInterface(IPersistStreamInit) returned %08lx\n", hr);
    if (Persist)
    {
        StreamReads = 0;
        StreamDirtyCounts = 0;
        hr = IPersistStreamInit_Load(Persist, &EndStream);
        ok(hr == S_OK, "Load returned %08lx\n", hr);
        /* Wine htmldoc.c Stream_Read: every read starts with a zero count and S_FALSE ends the stream */
        ok(StreamReads == 2, "the stream was read %lu times\n", StreamReads);
        ok(StreamDirtyCounts == 0, "%lu reads started with a nonzero count\n", StreamDirtyCounts);
        IPersistStreamInit_Release(Persist);
    }
    IHTMLDocument2_Release(Document);
Uninit:
    OleUninitialize();
}

static ULONG InteractiveEvents;
static ULONG CompleteEvents;
static IHTMLDocument2 *EventDocument;

static HRESULT WINAPI Events_QueryInterface(IDispatch *This, REFIID Iid, void **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IDispatch) || IsEqualIID(Iid, &DIID_HTMLDocumentEvents2))
    {
        *Object = This;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Events_AddRef(IDispatch *This)
{
    return 2;
}

static ULONG WINAPI Events_Release(IDispatch *This)
{
    return 1;
}

static HRESULT WINAPI Events_GetTypeInfoCount(IDispatch *This, UINT *Count)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Events_GetTypeInfo(IDispatch *This, UINT Index, LCID Lcid, ITypeInfo **Info)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Events_GetIDsOfNames(IDispatch *This, REFIID Iid, LPOLESTR *Names, UINT Count, LCID Lcid,
                                           DISPID *Ids)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Events_Invoke(IDispatch *This, DISPID Id, REFIID Iid, LCID Lcid, WORD Flags, DISPPARAMS *Params,
                                    VARIANT *Result, EXCEPINFO *Exception, UINT *ArgError)
{
    BSTR State = NULL;

    if (Id != DISPID_HTMLDOCUMENTEVENTS2_ONREADYSTATECHANGE)
        return S_OK;
    if (SUCCEEDED(IHTMLDocument2_get_readyState(EventDocument, &State)) && State)
    {
        if (!wcscmp(State, L"interactive"))
            InteractiveEvents++;
        else if (!wcscmp(State, L"complete"))
            CompleteEvents++;
    }
    SysFreeString(State);
    return S_OK;
}

static const IDispatchVtbl EventsVtbl = {
    Events_QueryInterface, Events_AddRef, Events_Release, Events_GetTypeInfoCount, Events_GetTypeInfo,
    Events_GetIDsOfNames, Events_Invoke
};

static IDispatch EventSink = { &EventsVtbl };

START_TEST(DocumentInitNewEvents)
{
    IConnectionPointContainer *Container = NULL;
    IPersistStreamInit *Persist = NULL;
    IConnectionPoint *Point = NULL;
    DWORD Cookie = 0;
    BSTR State = NULL;
    MSG Message;
    HRESULT hr;

    hr = OleInitialize(NULL);
    ok(hr == S_OK, "OleInitialize returned %08lx\n", hr);
    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&EventDocument);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (FAILED(hr))
        goto Uninit;
    IHTMLDocument2_QueryInterface(EventDocument, &IID_IConnectionPointContainer, (VOID **)&Container);
    ok(Container != NULL, "no IConnectionPointContainer\n");
    if (Container)
    {
        hr = IConnectionPointContainer_FindConnectionPoint(Container, &DIID_HTMLDocumentEvents2, &Point);
        ok(hr == S_OK, "FindConnectionPoint(HTMLDocumentEvents2) returned %08lx\n", hr);
        IConnectionPointContainer_Release(Container);
    }
    if (Point)
    {
        hr = IConnectionPoint_Advise(Point, (IUnknown *)&EventSink, &Cookie);
        ok(hr == S_OK, "Advise returned %08lx\n", hr);
    }
    hr = IHTMLDocument2_QueryInterface(EventDocument, &IID_IPersistStreamInit, (VOID **)&Persist);
    ok(hr == S_OK, "QueryInterface(IPersistStreamInit) returned %08lx\n", hr);
    if (Persist && Cookie)
    {
        InteractiveEvents = 0;
        CompleteEvents = 0;
        hr = IPersistStreamInit_InitNew(Persist);
        ok(hr == S_OK, "InitNew returned %08lx\n", hr);
        while (!CompleteEvents)
        {
            while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&Message);
                DispatchMessageW(&Message);
            }
            if (!CompleteEvents)
                MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        }
        hr = IHTMLDocument2_get_readyState(EventDocument, &State);
        ok(hr == S_OK && State && !wcscmp(State, L"complete"), "readyState %08lx \"%ls\"\n", hr,
           State ? State : L"(null)");
        SysFreeString(State);
        /* Wine htmldoc.c test_HTMLDocument_StreamInitNew: an InitNew document raises no interactive readystatechange */
        ok(InteractiveEvents == 0, "%lu interactive readystatechange events\n", InteractiveEvents);
        ok(CompleteEvents == 1, "%lu complete readystatechange events\n", CompleteEvents);
    }
    if (Persist)
        IPersistStreamInit_Release(Persist);
    if (Point)
    {
        if (Cookie)
            IConnectionPoint_Unadvise(Point, Cookie);
        IConnectionPoint_Release(Point);
    }
    IHTMLDocument2_Release(EventDocument);
    EventDocument = NULL;
Uninit:
    OleUninitialize();
}

static const CHAR MhtmlFile[] =
    "MIME-Version: 1.0\r\n"
    "Content-Type: multipart/related; type=\"text/html\"; boundary=\"----=_NextPart_000_00\"\r\n"
    "\r\n"
    "------=_NextPart_000_00\r\n"
    "Content-Type: text/html; charset=\"Windows-1252\"\r\n"
    "Content-Transfer-Encoding: quoted-printable\r\n"
    "\r\n"
    "<html><head><title>archive</title></head><body>archive</body></html>\r\n"
    "------=_NextPart_000_00--\r\n";

START_TEST(DocumentMhtml)
{
    IPersistMoniker *Persist = NULL;
    IHTMLDocument2 *Document = NULL;
    IMoniker *Moniker = NULL, *Current = NULL;
    WCHAR Path[MAX_PATH], Url[MAX_PATH + 16], Expected[MAX_PATH + 32];
    LPOLESTR Name = NULL;
    HANDLE File;
    DWORD Written;
    BSTR Value = NULL;
    CLSID Clsid;
    MSG Message;
    HRESULT hr;

    hr = OleInitialize(NULL);
    ok(hr == S_OK, "OleInitialize returned %08lx\n", hr);
    hr = CoCreateInstance(&CLSID_MHTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document);
    /* Wine htmldoc.c test_MHTMLDocument */
    ok(hr == S_OK, "CoCreateInstance(CLSID_MHTMLDocument) returned %08lx\n", hr);
    if (FAILED(hr))
        goto Uninit;
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersistMoniker, (VOID **)&Persist);
    ok(hr == S_OK, "QueryInterface(IPersistMoniker) returned %08lx\n", hr);
    if (!Persist)
        goto Done;
    hr = IPersistMoniker_GetClassID(Persist, &Clsid);
    ok(hr == S_OK && IsEqualCLSID(&Clsid, &CLSID_HTMLDocument), "GetClassID %08lx gave another class\n", hr);

    GetTempPathW(ARRAYSIZE(Path), Path);
    lstrcatW(Path, L"lntweb_archive.mht");
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFile failed: %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        goto Done;
    WriteFile(File, MhtmlFile, sizeof(MhtmlFile) - 1, &Written, NULL);
    CloseHandle(File);
    lstrcpyW(Url, L"file:///");
    lstrcatW(Url, Path);
    hr = CreateURLMoniker(NULL, Url, &Moniker);
    ok(hr == S_OK, "CreateURLMoniker returned %08lx\n", hr);
    if (Moniker)
    {
        hr = IPersistMoniker_Load(Persist, FALSE, Moniker, NULL, 0);
        ok(hr == S_OK, "Load returned %08lx\n", hr);
        hr = IPersistMoniker_GetCurMoniker(Persist, &Current);
        ok(hr == S_OK && Current, "GetCurMoniker returned %08lx\n", hr);
        if (Current)
        {
            lstrcpyW(Expected, L"mhtml:");
            hr = IMoniker_GetDisplayName(Moniker, NULL, NULL, &Name);
            ok(hr == S_OK && Name, "GetDisplayName returned %08lx\n", hr);
            if (Name)
                lstrcatW(Expected, Name);
            CoTaskMemFree(Name);
            Name = NULL;
            hr = IMoniker_GetDisplayName(Current, NULL, NULL, &Name);
            /* Wine htmldoc.c test_Load: an MHTML document binds the mhtml: form of the moniker */
            ok(hr == S_OK && Name && !lstrcmpiW(Name, Expected), "current moniker \"%ls\", expected \"%ls\"\n",
               Name ? Name : L"(null)", Expected);
            CoTaskMemFree(Name);
            IMoniker_Release(Current);
        }
        for (;;)
        {
            while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&Message);
                DispatchMessageW(&Message);
            }
            hr = IHTMLDocument2_get_readyState(Document, &Value);
            if (SUCCEEDED(hr) && Value && !wcscmp(Value, L"complete"))
                break;
            SysFreeString(Value);
            Value = NULL;
            MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        }
        SysFreeString(Value);
        Value = NULL;
        hr = IHTMLDocument2_get_title(Document, &Value);
        ok(hr == S_OK && Value && !wcscmp(Value, L"archive"), "title %08lx \"%ls\"\n", hr, Value ? Value : L"(null)");
        SysFreeString(Value);
        IMoniker_Release(Moniker);
    }
    DeleteFileW(Path);
Done:
    if (Persist)
        IPersistMoniker_Release(Persist);
    IHTMLDocument2_Release(Document);
Uninit:
    OleUninitialize();
}

START_TEST(DocumentLoadWake)
{
    IConnectionPointContainer *Container = NULL;
    IPersistStreamInit *Persist = NULL;
    IConnectionPoint *Point = NULL;
    BOOL Stranded = FALSE;
    DWORD Cookie = 0;
    MSG Message;
    HRESULT hr;

    hr = OleInitialize(NULL);
    ok(hr == S_OK, "OleInitialize returned %08lx\n", hr);
    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&EventDocument);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (FAILED(hr))
        goto Uninit;
    IHTMLDocument2_QueryInterface(EventDocument, &IID_IConnectionPointContainer, (VOID **)&Container);
    ok(Container != NULL, "no IConnectionPointContainer\n");
    if (Container)
    {
        hr = IConnectionPointContainer_FindConnectionPoint(Container, &DIID_HTMLDocumentEvents2, &Point);
        ok(hr == S_OK, "FindConnectionPoint(HTMLDocumentEvents2) returned %08lx\n", hr);
        IConnectionPointContainer_Release(Container);
    }
    if (Point)
    {
        hr = IConnectionPoint_Advise(Point, (IUnknown *)&EventSink, &Cookie);
        ok(hr == S_OK, "Advise returned %08lx\n", hr);
    }
    hr = IHTMLDocument2_QueryInterface(EventDocument, &IID_IPersistStreamInit, (VOID **)&Persist);
    ok(hr == S_OK, "QueryInterface(IPersistStreamInit) returned %08lx\n", hr);
    if (Persist && Cookie)
    {
        StreamReads = 0;
        CompleteEvents = 0;
        hr = IPersistStreamInit_Load(Persist, &EndStream);
        ok(hr == S_OK, "Load returned %08lx\n", hr);
        while (!CompleteEvents)
        {
            if (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&Message);
                DispatchMessageW(&Message);
                continue;
            }
            if (CompleteEvents)
            {
                Stranded = TRUE;
                break;
            }
            MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        }
        /* A host GetMessage loop waiting for the load, as Wine htmldoc.c test_download does, must return once it completes */
        ok(!Stranded, "the document completed while the host retrieved messages and left none to return\n");
        ok(CompleteEvents == 1, "%lu complete readystatechange events\n", CompleteEvents);
    }
    if (Persist)
        IPersistStreamInit_Release(Persist);
    if (Point)
    {
        if (Cookie)
            IConnectionPoint_Unadvise(Point, Cookie);
        IConnectionPoint_Release(Point);
    }
    IHTMLDocument2_Release(EventDocument);
    EventDocument = NULL;
Uninit:
    OleUninitialize();
}
