/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     CLSID_HTMLDocument keeps a page whose first part arrives while the bind call runs and whose rest follows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <mshtml.h>
#include <urlmon.h>

#define FIRST_PART 9000
#define PAGE_SIZE_TOTAL 20000

static const CLSID CLSID_PartProtocol = { 0x2f0c7d14, 0x5b8e, 0x4a63, { 0x8d, 0x21, 0x74, 0xe9, 0x0b, 0x36, 0xc5, 0xfa } };

typedef struct _PART_PROTOCOL
{
    IInternetProtocol IInternetProtocol;
    LONG Refs;
} PART_PROTOCOL;

static CHAR g_Page[PAGE_SIZE_TOTAL + 1];
static ULONG g_Available, g_Position, g_Starts, g_Aborts;
static BOOL g_WholeAtOnce;
static IInternetProtocolSink *g_Sink;

static HRESULT WINAPI ProtocolQI(IInternetProtocol *iface, REFIID Iid, VOID **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IInternetProtocolRoot) ||
        IsEqualIID(Iid, &IID_IInternetProtocol))
    {
        *Object = iface;
        IInternetProtocol_AddRef(iface);
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI ProtocolAddRef(IInternetProtocol *iface)
{
    return InterlockedIncrement(&CONTAINING_RECORD(iface, PART_PROTOCOL, IInternetProtocol)->Refs);
}

static ULONG WINAPI ProtocolRelease(IInternetProtocol *iface)
{
    PART_PROTOCOL *This = CONTAINING_RECORD(iface, PART_PROTOCOL, IInternetProtocol);
    ULONG Refs = InterlockedDecrement(&This->Refs);

    if (!Refs)
        HeapFree(GetProcessHeap(), 0, This);
    return Refs;
}

static HRESULT WINAPI ProtocolStart(IInternetProtocol *iface, LPCWSTR Url, IInternetProtocolSink *Sink,
                                    IInternetBindInfo *Info, DWORD Flags, HANDLE_PTR Reserved)
{
    g_Starts++;
    g_Position = 0;
    IInternetProtocolSink_ReportProgress(Sink, BINDSTATUS_MIMETYPEAVAILABLE, L"text/html");
    if (g_WholeAtOnce)
    {
        g_Available = PAGE_SIZE_TOTAL;
        IInternetProtocolSink_ReportData(Sink, BSCF_FIRSTDATANOTIFICATION | BSCF_LASTDATANOTIFICATION |
                                         BSCF_DATAFULLYAVAILABLE, PAGE_SIZE_TOTAL, PAGE_SIZE_TOTAL);
        IInternetProtocolSink_ReportResult(Sink, S_OK, 0, NULL);
        return S_OK;
    }
    g_Available = FIRST_PART;
    g_Sink = Sink;
    IInternetProtocolSink_AddRef(Sink);
    IInternetProtocolSink_ReportData(Sink, BSCF_FIRSTDATANOTIFICATION, FIRST_PART, PAGE_SIZE_TOTAL);
    return S_OK;
}

static HRESULT WINAPI ProtocolContinue(IInternetProtocol *iface, PROTOCOLDATA *Data) { return S_OK; }

static HRESULT WINAPI ProtocolAbort(IInternetProtocol *iface, HRESULT Reason, DWORD Options)
{
    g_Aborts++;
    return S_OK;
}

static HRESULT WINAPI ProtocolTerminate(IInternetProtocol *iface, DWORD Options) { return S_OK; }
static HRESULT WINAPI ProtocolSuspend(IInternetProtocol *iface) { return E_NOTIMPL; }
static HRESULT WINAPI ProtocolResume(IInternetProtocol *iface) { return E_NOTIMPL; }

static HRESULT WINAPI ProtocolRead(IInternetProtocol *iface, VOID *Buffer, ULONG Size, ULONG *Read)
{
    ULONG Count = min(Size, g_Available - g_Position);

    memcpy(Buffer, g_Page + g_Position, Count);
    g_Position += Count;
    *Read = Count;
    if (Count == Size)
        return S_OK;
    return g_Available < PAGE_SIZE_TOTAL ? E_PENDING : S_FALSE;
}

static HRESULT WINAPI ProtocolSeek(IInternetProtocol *iface, LARGE_INTEGER Move, DWORD Origin, ULARGE_INTEGER *New)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI ProtocolLock(IInternetProtocol *iface, DWORD Options) { return S_OK; }
static HRESULT WINAPI ProtocolUnlock(IInternetProtocol *iface) { return S_OK; }

static const IInternetProtocolVtbl ProtocolVtbl = {
    ProtocolQI, ProtocolAddRef, ProtocolRelease, ProtocolStart, ProtocolContinue, ProtocolAbort, ProtocolTerminate,
    ProtocolSuspend, ProtocolResume, ProtocolRead, ProtocolSeek, ProtocolLock, ProtocolUnlock
};

static HRESULT WINAPI FactoryQI(IClassFactory *iface, REFIID Iid, VOID **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IClassFactory))
    {
        *Object = iface;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI FactoryAddRef(IClassFactory *iface) { return 2; }
static ULONG WINAPI FactoryRelease(IClassFactory *iface) { return 1; }

static HRESULT WINAPI FactoryCreate(IClassFactory *iface, IUnknown *Outer, REFIID Iid, VOID **Object)
{
    PART_PROTOCOL *Protocol;
    HRESULT hr;

    *Object = NULL;
    if (Outer)
        return CLASS_E_NOAGGREGATION;
    Protocol = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Protocol));
    if (!Protocol)
        return E_OUTOFMEMORY;
    Protocol->IInternetProtocol.lpVtbl = &ProtocolVtbl;
    Protocol->Refs = 1;
    hr = IInternetProtocol_QueryInterface(&Protocol->IInternetProtocol, Iid, Object);
    IInternetProtocol_Release(&Protocol->IInternetProtocol);
    return hr;
}

static HRESULT WINAPI FactoryLock(IClassFactory *iface, BOOL Lock) { return S_OK; }

static const IClassFactoryVtbl FactoryVtbl = { FactoryQI, FactoryAddRef, FactoryRelease, FactoryCreate, FactoryLock };
static IClassFactory g_Factory = { &FactoryVtbl };

static BOOL IsComplete(IHTMLDocument2 *Document)
{
    BSTR State = NULL;
    BOOL Complete;

    if (FAILED(IHTMLDocument2_get_readyState(Document, &State)) || !State)
        return FALSE;
    Complete = !wcscmp(State, L"complete");
    SysFreeString(State);
    return Complete;
}

static VOID PumpPosted(VOID)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
}

static VOID LoadPage(BOOL WholeAtOnce)
{
    IPersistMoniker *Persist = NULL;
    IHTMLDocument2 *Document = NULL;
    IHTMLElement *Body = NULL;
    IMoniker *Moniker = NULL;
    BSTR Title = NULL, Text = NULL;
    MSG Message;
    HRESULT hr;

    g_WholeAtOnce = WholeAtOnce;
    g_Starts = g_Aborts = 0;
    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK, "CoCreateInstance(HTMLDocument) returned %08lx\n", hr);
    if (!Document)
        return;
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersistMoniker, (VOID **)&Persist);
    ok(hr == S_OK, "QueryInterface(IPersistMoniker) returned %08lx\n", hr);
    hr = CreateURLMoniker(NULL, L"lntpart://host/page", &Moniker);
    ok(hr == S_OK, "CreateURLMoniker returned %08lx\n", hr);
    if (Persist && Moniker)
    {
        hr = IPersistMoniker_Load(Persist, FALSE, Moniker, NULL, 0);
        ok(hr == S_OK, "Load returned %08lx\n", hr);
        ok(g_Starts == 1, "the protocol started %lu times\n", g_Starts);
        PumpPosted();
        if (!WholeAtOnce)
        {
            ok(!IsComplete(Document), "the page is complete before its last part arrived\n");
            ok(g_Aborts == 0, "the load was aborted %lu times\n", g_Aborts);
            g_Available = PAGE_SIZE_TOTAL;
            IInternetProtocolSink_ReportData(g_Sink, BSCF_LASTDATANOTIFICATION | BSCF_DATAFULLYAVAILABLE,
                                             PAGE_SIZE_TOTAL, PAGE_SIZE_TOTAL);
            IInternetProtocolSink_ReportResult(g_Sink, S_OK, 0, NULL);
        }
        while (!g_Aborts && !IsComplete(Document) && GetMessageW(&Message, NULL, 0, 0) > 0)
        {
            TranslateMessage(&Message);
            DispatchMessageW(&Message);
        }
        ok(g_Aborts == 0, "the load was aborted %lu times\n", g_Aborts);
        ok(g_Starts == 1, "the protocol started %lu times\n", g_Starts);
        ok(g_Position == PAGE_SIZE_TOTAL, "%lu bytes were read\n", g_Position);
        hr = IHTMLDocument2_get_title(Document, &Title);
        ok(hr == S_OK, "get_title returned %08lx\n", hr);
        ok(Title && !wcscmp(Title, L"first"), "the title is %ls\n", Title ? Title : L"(null)");
        IHTMLDocument2_get_body(Document, &Body);
        ok(Body != NULL, "no body\n");
        if (Body)
        {
            hr = IHTMLElement_get_innerText(Body, &Text);
            ok(hr == S_OK, "get_innerText returned %08lx\n", hr);
            ok(Text && wcsstr(Text, L"last") != NULL, "the last part is missing, %u characters\n",
               Text ? SysStringLen(Text) : 0);
            IHTMLElement_Release(Body);
        }
        SysFreeString(Title);
        SysFreeString(Text);
    }
    if (g_Sink)
    {
        IInternetProtocolSink_Release(g_Sink);
        g_Sink = NULL;
    }
    if (Moniker)
        IMoniker_Release(Moniker);
    if (Persist)
        IPersistMoniker_Release(Persist);
    IHTMLDocument2_Release(Document);
}

START_TEST(DocumentPartialLoad)
{
    static const CHAR Head[] = "<html><head><title>first</title></head><body><p>";
    static const CHAR Tail[] = "</p><p>last</p></body></html>";
    IInternetSession *Session = NULL;
    HRESULT hr;

    memset(g_Page, 'x', PAGE_SIZE_TOTAL);
    memcpy(g_Page, Head, sizeof(Head) - 1);
    memcpy(g_Page + PAGE_SIZE_TOTAL - (sizeof(Tail) - 1), Tail, sizeof(Tail) - 1);
    hr = CoInitialize(NULL);
    ok(hr == S_OK, "CoInitialize returned %08lx\n", hr);
    hr = CoInternetGetSession(0, &Session, 0);
    ok(hr == S_OK, "CoInternetGetSession returned %08lx\n", hr);
    if (Session)
    {
        hr = IInternetSession_RegisterNameSpace(Session, &g_Factory, &CLSID_PartProtocol, L"lntpart", 0, NULL, 0);
        ok(hr == S_OK, "RegisterNameSpace returned %08lx\n", hr);
        LoadPage(TRUE);
        LoadPage(FALSE);
        hr = IInternetSession_UnregisterNameSpace(Session, &g_Factory, L"lntpart");
        ok(hr == S_OK, "UnregisterNameSpace returned %08lx\n", hr);
        IInternetSession_Release(Session);
    }
    CoUninitialize();
}
