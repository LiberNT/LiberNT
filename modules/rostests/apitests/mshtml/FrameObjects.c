/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a page sees of the objects of a frame of its own origin from document mode 9 on: they name their
 *              interface, a member set on them is kept, the storage event reaches the onstorage handler of the window with
 *              strings and not the one that a script sets on the document (Wine's documentmode.js, storage events). The
 *              page records what its script saw in its title.
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <urlmon.h>
#include <mshtml.h>

static const CLSID CLSID_FakeHttp = { 0x8d20f6b1, 0x4c7e, 0x4f73, { 0x9e, 0x41, 0xd8, 0x6c, 0x2a, 0xb5, 0x71, 0xe2 } };

#define PARENT_PAGE(Mode) \
    "<html><head><meta http-equiv=\"x-ua-compatible\" content=\"IE=" Mode "\"><title>start</title><script>\n" \
    "var log = [0];\n" \
    "function note(tag, value) { log.push(tag + \" \" + value); }\n" \
    "function attempt(tag, read) {\n" \
    "    try { note(tag, read()); }\n" \
    "    catch (e) { note(tag, \"threw \" + (e.number >>> 0).toString(16)); }\n" \
    "}\n" \
    "function named(o) { return Object.prototype.toString.call(o); }\n" \
    "function stored(name) {\n" \
    "    return function (e) {\n" \
    "        note(name, named(e) + \" \" + e.key + \" '\" + e.oldValue + \"' '\" + e.newValue + \"'\");\n" \
    "        if (name === \"page\") setTimeout(function () { document.title = log.join(\",\"); }, 0);\n" \
    "    };\n" \
    "}\n" \
    "function checks(frame) {\n" \
    "    var w = frame.contentWindow;\n" \
    "    attempt(\"window\", function () { return named(w); });\n" \
    "    attempt(\"body\", function () { return named(w.document.body); });\n" \
    "    attempt(\"document member\", function () { w.document.extra = 5; return w.document.extra; });\n" \
    "    attempt(\"body member\", function () { w.document.body.extra = 6; return w.document.body.extra; });\n" \
    "    attempt(\"handlers\", function () {\n" \
    "        w.onstorage = stored(\"frame\");\n" \
    "        w.document.onstorage = stored(\"frame document\");\n" \
    "        window.onstorage = stored(\"page\");\n" \
    "        document.onstorage = stored(\"page document\");\n" \
    "        return \"set\";\n" \
    "    });\n" \
    "    sessionStorage.setItem(\"key\" + document.documentMode, \"1\");\n" \
    "}\n" \
    "</script></head><body>" \
    "<iframe src=\"http://winetest.example.org/same.html\" onload=\"checks(this)\"></iframe>" \
    "</body></html>"

static const CHAR Parent9Page[] = PARENT_PAGE("9");
static const CHAR Parent11Page[] = PARENT_PAGE("11");
static const CHAR SamePage[] = "<html><head><meta http-equiv=\"x-ua-compatible\" content=\"IE=11\"></head><body>same</body></html>";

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

/* the page records what its script saw: until then the title stays what it was loaded with */
static BSTR RecordedLog(IHTMLDocument2 *Document)
{
    BSTR Text;

    for (;;)
    {
        Pump();
        if (FAILED(IHTMLDocument2_get_title(Document, &Text)) || !Text)
            continue;
        if (wcscmp(Text, L"start"))
            return Text;
        SysFreeString(Text);
        MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
}

/* ---------------- a fake http: protocol ---------------- */

typedef struct
{
    IInternetProtocolEx IInternetProtocolEx;
    LONG Refs;
    IInternetProtocolSink *Sink;
    const CHAR *Data;
    ULONG Size;
    ULONG Offset;
} FAKE_PROTOCOL;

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
    IInternetProtocolSink_ReportProgress(This->Sink, BINDSTATUS_MIMETYPEAVAILABLE, L"text/html");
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
    BSTR Url = NULL;

    This->Sink = Sink;
    IInternetProtocolSink_AddRef(Sink);
    IUri_GetDisplayUri(Uri, &Url);
    This->Data = Url && wcsstr(Url, L"parent9.html") ? Parent9Page
               : Url && wcsstr(Url, L"parent11.html") ? Parent11Page : SamePage;
    This->Size = (ULONG)strlen(This->Data);
    SysFreeString(Url);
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

/* the pages share the session storage of the thread, so each has a key of its own */
#define EXPECTED_LOG(Mode) \
    L"0,window [object Window],body [object HTMLBodyElement],document member 5,body member 6,handlers set," \
    L"frame [object StorageEvent] key" Mode L" '' '1',page [object StorageEvent] key" Mode L" '' '1'"

static VOID TestPage(LPCWSTR Url, LPCWSTR ExpectedLog)
{
    IHTMLDocument2 *Document = NULL;
    IPersistMoniker *Persist = NULL;
    IMoniker *Moniker = NULL;
    BSTR Log = NULL;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (!Document)
        return;
    hr = CreateURLMoniker(NULL, Url, &Moniker);
    ok(hr == S_OK, "CreateURLMoniker returned %08lx\n", hr);
    IHTMLDocument2_QueryInterface(Document, &IID_IPersistMoniker, (VOID **)&Persist);
    ok(Persist != NULL, "no IPersistMoniker\n");
    if (Persist && Moniker)
    {
        hr = IPersistMoniker_Load(Persist, FALSE, Moniker, NULL, 0);
        ok(hr == S_OK, "IPersistMoniker::Load returned %08lx\n", hr);
        if (hr == S_OK)
        {
            WaitComplete((IUnknown *)Document);
            Log = RecordedLog(Document);
            ok(!wcscmp(Log, ExpectedLog), "%ls: the script saw %ls, expected %ls\n", Url, Log, ExpectedLog);
            SysFreeString(Log);
        }
    }
    if (Moniker)
        IMoniker_Release(Moniker);
    if (Persist)
        IPersistMoniker_Release(Persist);
    IHTMLDocument2_Release(Document);
}

START_TEST(FrameObjects)
{
    IInternetSession *Session;

    CoInitialize(NULL);
    Session = RegisterFakeHttp();
    if (Session)
    {
        TestPage(L"http://winetest.example.org/parent9.html", EXPECTED_LOG(L"9"));
        TestPage(L"http://winetest.example.org/parent11.html", EXPECTED_LOG(L"11"));
    }
    UnregisterFakeHttp(Session);
    CoUninitialize();
}
