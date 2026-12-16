/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Messages between a page and its iframes while a request of one iframe is held back until a request
 *              of another iframe arrives: the chain of xhr.js's iframe test. The first iframe answers the parent's
 *              message with an asynchronous request to the held address, the second answers with a message, the
 *              parent answers that with a message that makes the second iframe send a synchronous request to the
 *              same address, which releases the first. The page records the order of the messages when its zero
 *              timer runs: the chain is complete by then or it is not.
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <urlmon.h>
#include <mshtml.h>

static const CLSID CLSID_FakeHttp = { 0x3b9e7d04, 0xc25a, 0x4f73, { 0x9e, 0x41, 0xd8, 0x6c, 0x2a, 0xb5, 0x71, 0xe1 } };

static const CHAR ParentPage[] =
    "<html><head><meta http-equiv=\"x-ua-compatible\" content=\"IE=9\"><title>start</title><script>\n"
    "var log = [0], loaded = 0;\n"
    "function onmsg(e) {\n"
    "    log.push(e.data);\n"
    "    if (e.data === \"echo\")\n"
    "        frames[1].postMessage(\"sync\", \"*\");\n"
    "}\n"
    "function loadedFrame() {\n"
    "    if (++loaded < 2)\n"
    "        return;\n"
    "    window.addEventListener(\"message\", onmsg);\n"
    "    frames[0].postMessage(\"async\", \"*\");\n"
    "    frames[1].postMessage(\"echo\", \"*\");\n"
    "    log.push(1);\n"
    "    window.setTimeout(function() {\n"
    "        window.removeEventListener(\"message\", onmsg);\n"
    "        document.title = log.join(\",\");\n"
    "    }, 0);\n"
    "}\n"
    "</script></head><body>\n"
    "<iframe src=\"child.html\" onload=\"loadedFrame()\"></iframe>\n"
    "<iframe src=\"child.html\" onload=\"loadedFrame()\"></iframe>\n"
    "</body></html>";

static const CHAR ChildPage[] =
    "<html><head><meta http-equiv=\"x-ua-compatible\" content=\"IE=9\"><script>\n"
    "window.onmessage = function(e) {\n"
    "    if (e.data === \"async\") {\n"
    "        var xhr = new XMLHttpRequest();\n"
    "        xhr.open(\"POST\", \"held.txt\", true);\n"
    "        xhr.send(\"first\");\n"
    "        parent.postMessage(\"async\", \"*\");\n"
    "    }\n"
    "    else if (e.data === \"echo\")\n"
    "        parent.postMessage(\"echo\", \"*\");\n"
    "    else if (e.data === \"sync\") {\n"
    "        var xhr = new XMLHttpRequest();\n"
    "        xhr.open(\"POST\", \"held.txt\", false);\n"
    "        xhr.onreadystatechange = function() { if (xhr.readyState == 4) parent.postMessage(\"sync(done)\", \"*\"); };\n"
    "        parent.postMessage(\"sync(pre)\", \"*\");\n"
    "        xhr.send(\"second\");\n"
    "        parent.postMessage(\"sync\", \"*\");\n"
    "    }\n"
    "}\n"
    "</script></head><body></body></html>";

static const CHAR HeldText[] = "held text";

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

static BSTR Title(IHTMLDocument2 *Document)
{
    BSTR Text = NULL;

    if (FAILED(IHTMLDocument2_get_title(Document, &Text)) || !Text)
        return NULL;
    return Text;
}

/* the page records its log when its zero timer runs: until then the title stays what it was loaded with */
static BSTR RecordedLog(IHTMLDocument2 *Document)
{
    BSTR Text;

    for (;;)
    {
        Pump();
        Text = Title(Document);
        if (Text && wcscmp(Text, L"start"))
            return Text;
        SysFreeString(Text);
        MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
}

/* ---------------- a fake http: protocol: the first request to held.txt waits until the next one starts ---------------- */

typedef struct
{
    IInternetProtocolEx IInternetProtocolEx;
    LONG Refs;
    IInternetProtocolSink *Sink;
    BOOL Held;
    const CHAR *Data;
    ULONG Size;
    ULONG Offset;
} FAKE_PROTOCOL;

static FAKE_PROTOCOL *g_Held;

static HRESULT WINAPI ProtocolQI(IInternetProtocolEx *iface, REFIID Iid, VOID **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IInternetProtocolRoot) ||
        IsEqualIID(Iid, &IID_IInternetProtocol) || IsEqualIID(Iid, &IID_IInternetProtocolEx))
    {
        *Object = iface;
        IInternetProtocolEx_AddRef(iface);
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI ProtocolAddRef(IInternetProtocolEx *iface)
{
    return InterlockedIncrement(&CONTAINING_RECORD(iface, FAKE_PROTOCOL, IInternetProtocolEx)->Refs);
}
static ULONG WINAPI ProtocolRelease(IInternetProtocolEx *iface)
{
    FAKE_PROTOCOL *This = CONTAINING_RECORD(iface, FAKE_PROTOCOL, IInternetProtocolEx);
    LONG Refs = InterlockedDecrement(&This->Refs);

    if (!Refs)
    {
        InterlockedCompareExchangePointer((VOID *volatile *)&g_Held, NULL, This);
        if (This->Sink)
            IInternetProtocolSink_Release(This->Sink);
        HeapFree(GetProcessHeap(), 0, This);
    }
    return Refs;
}
static HRESULT WINAPI ProtocolStart(IInternetProtocolEx *iface, LPCWSTR Url, IInternetProtocolSink *Sink,
                                    IInternetBindInfo *BindInfo, DWORD Flags, HANDLE_PTR Reserved)
{
    ok(0, "unexpected Start\n");
    return E_NOTIMPL;
}

static HRESULT WINAPI ProtocolContinue(IInternetProtocolEx *iface, PROTOCOLDATA *Data)
{
    FAKE_PROTOCOL *This = CONTAINING_RECORD(iface, FAKE_PROTOCOL, IInternetProtocolEx);

    if (!This->Sink)
        return S_OK;
    IInternetProtocolSink_ReportProgress(This->Sink, BINDSTATUS_MIMETYPEAVAILABLE,
                                         This->Held ? L"text/plain" : L"text/html");
    IInternetProtocolSink_ReportData(This->Sink, BSCF_FIRSTDATANOTIFICATION | BSCF_LASTDATANOTIFICATION |
                                     BSCF_DATAFULLYAVAILABLE, This->Size, This->Size);
    IInternetProtocolSink_ReportResult(This->Sink, S_OK, 0, NULL);
    return S_OK;
}
static HRESULT WINAPI ProtocolAbort(IInternetProtocolEx *iface, HRESULT Reason, DWORD Options) { return S_OK; }
static HRESULT WINAPI ProtocolTerminate(IInternetProtocolEx *iface, DWORD Options) { return S_OK; }
static HRESULT WINAPI ProtocolSuspend(IInternetProtocolEx *iface) { return E_NOTIMPL; }
static HRESULT WINAPI ProtocolResume(IInternetProtocolEx *iface) { return E_NOTIMPL; }

static HRESULT WINAPI ProtocolRead(IInternetProtocolEx *iface, VOID *Buffer, ULONG Size, ULONG *Read)
{
    FAKE_PROTOCOL *This = CONTAINING_RECORD(iface, FAKE_PROTOCOL, IInternetProtocolEx);
    ULONG Count = min(Size, This->Size - This->Offset);

    memcpy(Buffer, This->Data + This->Offset, Count);
    This->Offset += Count;
    if (Read)
        *Read = Count;
    return This->Offset < This->Size ? S_OK : S_FALSE;
}
static HRESULT WINAPI ProtocolSeek(IInternetProtocolEx *iface, LARGE_INTEGER Move, DWORD Origin, ULARGE_INTEGER *New) { return E_NOTIMPL; }
static HRESULT WINAPI ProtocolLock(IInternetProtocolEx *iface, DWORD Options) { return S_OK; }
static HRESULT WINAPI ProtocolUnlock(IInternetProtocolEx *iface) { return S_OK; }

static HRESULT WINAPI ProtocolStartEx(IInternetProtocolEx *iface, IUri *Uri, IInternetProtocolSink *Sink,
                                      IInternetBindInfo *BindInfo, DWORD Flags, HANDLE *Reserved)
{
    FAKE_PROTOCOL *This = CONTAINING_RECORD(iface, FAKE_PROTOCOL, IInternetProtocolEx);
    PROTOCOLDATA Again = { PI_FORCE_ASYNC };
    FAKE_PROTOCOL *Held;
    BSTR Url = NULL;

    This->Sink = Sink;
    IInternetProtocolSink_AddRef(Sink);
    IUri_GetDisplayUri(Uri, &Url);
    This->Held = Url && wcsstr(Url, L"held.txt");
    This->Data = This->Held ? HeldText : (Url && wcsstr(Url, L"child.html")) ? ChildPage : ParentPage;
    This->Size = (ULONG)strlen(This->Data);
    SysFreeString(Url);
    if (This->Held)
    {
        /* the first request to the held address waits; the next one releases it and goes on at once */
        Held = InterlockedExchangePointer((VOID *volatile *)&g_Held, This);
        if (!Held)
            return E_PENDING;
        if (Held->Sink)
            IInternetProtocolSink_Switch(Held->Sink, &Again);
    }
    IInternetProtocolSink_Switch(Sink, &Again);
    return E_PENDING;
}

static const IInternetProtocolExVtbl ProtocolVtbl = {
    ProtocolQI, ProtocolAddRef, ProtocolRelease, ProtocolStart, ProtocolContinue, ProtocolAbort, ProtocolTerminate,
    ProtocolSuspend, ProtocolResume, ProtocolRead, ProtocolSeek, ProtocolLock, ProtocolUnlock, ProtocolStartEx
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
    FAKE_PROTOCOL *Protocol;
    HRESULT hr;

    *Object = NULL;
    if (Outer)
        return CLASS_E_NOAGGREGATION;
    Protocol = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Protocol));
    if (!Protocol)
        return E_OUTOFMEMORY;
    Protocol->IInternetProtocolEx.lpVtbl = &ProtocolVtbl;
    Protocol->Refs = 1;
    hr = IInternetProtocolEx_QueryInterface(&Protocol->IInternetProtocolEx, Iid, Object);
    IInternetProtocolEx_Release(&Protocol->IInternetProtocolEx);
    return hr;
}
static HRESULT WINAPI FactoryLock(IClassFactory *iface, BOOL Lock) { return S_OK; }

static const IClassFactoryVtbl FactoryVtbl = { FactoryQI, FactoryAddRef, FactoryRelease, FactoryCreate, FactoryLock };
static IClassFactory g_Factory = { &FactoryVtbl };

static IInternetSession *RegisterFakeHttp(VOID)
{
    IInternetSession *Session = NULL;
    HRESULT hr;

    hr = CoInternetGetSession(0, &Session, 0);
    ok(hr == S_OK && Session, "CoInternetGetSession returned %08lx\n", hr);
    if (!Session)
        return NULL;
    hr = IInternetSession_RegisterNameSpace(Session, &g_Factory, &CLSID_FakeHttp, L"http", 0, NULL, 0);
    ok(hr == S_OK, "RegisterNameSpace(http) returned %08lx\n", hr);
    return Session;
}

static VOID UnregisterFakeHttp(IInternetSession *Session)
{
    if (!Session)
        return;
    IInternetSession_UnregisterNameSpace(Session, &g_Factory, L"http");
    IInternetSession_Release(Session);
}

/* ---------------- the chain ---------------- */

START_TEST(IframeMessages)
{
    /* the parent's own marks and each message, in the order the parent gets them */
    static const WCHAR ExpectedOrder[] = L"0,1,async,echo,sync(pre),sync(done),sync";
    IInternetSession *Session;
    IHTMLDocument2 *Document = NULL;
    IPersistMoniker *Persist = NULL;
    IMoniker *Moniker = NULL;
    BSTR Log = NULL;
    HRESULT hr;

    CoInitialize(NULL);
    Session = RegisterFakeHttp();
    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (!Document || !Session)
        goto Done;
    hr = CreateURLMoniker(NULL, L"http://winetest.example.org/parent.html", &Moniker);
    ok(hr == S_OK, "CreateURLMoniker returned %08lx\n", hr);
    IHTMLDocument2_QueryInterface(Document, &IID_IPersistMoniker, (VOID **)&Persist);
    ok(Persist != NULL, "no IPersistMoniker\n");
    if (Persist && Moniker)
    {
        hr = IPersistMoniker_Load(Persist, FALSE, Moniker, NULL, 0);
        ok(hr == S_OK, "IPersistMoniker::Load returned %08lx\n", hr);
    }
    WaitComplete((IUnknown *)Document);

    Log = RecordedLog(Document);
    ok(Log != NULL, "the page did not record its log\n");
    if (Log)
    {
        ok(!wcscmp(Log, ExpectedOrder), "messages came in the order %ls, expected %ls\n", Log, ExpectedOrder);
        trace("order: %ls\n", Log);
    }

Done:
    SysFreeString(Log);
    if (Moniker)
        IMoniker_Release(Moniker);
    if (Persist)
        IPersistMoniker_Release(Persist);
    if (Document)
        IHTMLDocument2_Release(Document);
    UnregisterFakeHttp(Session);
    CoUninitialize();
}
