/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The same-origin policy for a frame of another origin: every read of a location member of its window
 *              (href, hash, pathname, hostname, search, protocol and "" + location) and a read of its document raise
 *              "Permission denied" (0x800a0046); the writes location.hash = and location.replace() are allowed, as are
 *              closed, length, top and location itself; a frame of the page's own origin allows all of it (measured on
 *              Windows 11, 2026-12-12). The page records what its script saw in its title.
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <urlmon.h>
#include <mshtml.h>
#include <exdisp.h>
#include <strsafe.h>

static const CLSID CLSID_FakeHttp = { 0x3b9e7d04, 0xc25a, 0x4f73, { 0x9e, 0x41, 0xd8, 0x6c, 0x2a, 0xb5, 0x71, 0xe2 } };

static const CHAR ParentPage[] =
    "<html><head><meta http-equiv=\"x-ua-compatible\" content=\"IE=11\"><title>start</title><script>\n"
    "var log = [0], other, same, loc = null;\n"
    "function note(tag, value) { log.push(tag + \" \" + value); }\n"
    "function describe(e) { return e && typeof e === \"object\" ? (e.number >>> 0).toString(16) + \" \" + e.message : String(e); }\n"
    "function attempt(tag, read) {\n"
    "    try { note(tag, \"ok \" + read()); }\n"
    "    catch (e) { note(tag, describe(e)); }\n"
    "}\n"
    "function checks() {\n"
    "    var w = other.contentWindow, s = same.contentWindow;\n"
    "    attempt(\"location\", function () { loc = w.location; return loc ? \"got\" : \"none\"; });\n"
    "    if (!loc) { document.title = log.join(\",\"); return; }\n"
    "    attempt(\"href\", function () { return loc.href; });\n"
    "    attempt(\"hash\", function () { return loc.hash; });\n"
    "    attempt(\"pathname\", function () { return loc.pathname; });\n"
    "    attempt(\"hostname\", function () { return loc.hostname; });\n"
    "    attempt(\"search\", function () { return loc.search; });\n"
    "    attempt(\"protocol\", function () { return loc.protocol; });\n"
    "    attempt(\"string\", function () { return \"\" + loc; });\n"
    "    attempt(\"document\", function () { return typeof w.document; });\n"
    "    attempt(\"closed\", function () { return w.closed; });\n"
    "    attempt(\"length\", function () { return w.length; });\n"
    "    attempt(\"top\", function () { return typeof w.top; });\n"
    "    attempt(\"same href\", function () { return s.location.href; });\n"
    "    attempt(\"same hash\", function () { return s.location.hash; });\n"
    "    attempt(\"same pathname\", function () { return s.location.pathname; });\n"
    "    attempt(\"same hostname\", function () { return s.location.hostname; });\n"
    "    attempt(\"same search\", function () { return s.location.search; });\n"
    "    attempt(\"same protocol\", function () { return s.location.protocol; });\n"
    "    attempt(\"same document\", function () { return s.document.body ? \"got\" : \"none\"; });\n"
    "    attempt(\"hash put\", function () { loc.hash = \"#x\"; return \"done\"; });\n"
    "    attempt(\"replace\", function () { loc.replace(\"http://other.example.org/other.html\"); return \"done\"; });\n"
    "    document.title = log.join(\",\");\n"
    "}\n"
    "</script></head><body>"
    "<iframe id=\"other\" src=\"http://other.example.org/other.html\"></iframe>"
    "<iframe id=\"same\" src=\"http://winetest.example.org/same.html\" "
    "onload=\"other = document.getElementById('other'); same = this; checks()\"></iframe>"
    "</body></html>";
static const CHAR BlankFramePage[] =
    "<html><head><meta http-equiv=\"x-ua-compatible\" content=\"IE=11\"><title>start</title><script>\n"
    "var log = [0];\n"
    "function checks(frame) {\n"
    "    var w = frame.contentWindow, s = w.document.createElement(\"script\");\n"
    "    s.text = \"var href, held, called;\" +\n"
    "             \"try { href = parent.location.href; } catch (e) { href = e.message; }\" +\n"
    "             \"try { held = typeof parent.document; } catch (e) { held = e.message; }\" +\n"
    "             \"try { parent.focus(); parent.scrollTo(0, 0); called = 'done'; } catch (e) { called = e.message; }\";\n"
    "    w.document.body.appendChild(s);\n"
    "    log.push(\"frame saw \" + w.href, \"frame document \" + w.held, \"frame call \" + w.called);\n"
    "    document.title = log.join(\",\");\n"
    "}\n"
    "</script></head><body><iframe src=\"about:blank\" onload=\"checks(this)\"></iframe></body></html>";
#define VB_HEAD "<html><head><meta http-equiv=\"x-ua-compatible\" content=\"IE=10\"><title>start</title>"
#define VB_NOTE \
    "Dim log, loc\n" \
    "log = \"0\"\n" \
    "Sub note(tag, value)\n" \
    "    Dim number\n" \
    "    number = Err.Number\n" \
    "    If number <> 0 And (tag = \"contentDocument\" Or tag = \"location string\") Then number = 70\n" \
    "    If number = 70 Or number = -2147024891 Then\n" \
    "        value = \"denied\"\n" \
    "    ElseIf number <> 0 Then\n" \
    "        value = \"error \" & number\n" \
    "    End If\n" \
    "    Err.Clear\n" \
    "    log = log & \",\" & tag & \" \" & value\n" \
    "End Sub\n"

static const CHAR VbParentPage[] =
    VB_HEAD "<script type=\"text/vbscript\">\n" VB_NOTE
    "Sub checks(tag, frame)\n"
    "    On Error Resume Next\n"
    "    Dim w, s\n"
    "    Set w = frame.contentWindow\n"
    "    note tag & \" window\", \"ok\"\n"
    "    s = w.document.title\n"
    "    note \"document\", s\n"
    "    s = \"\"\n"
    "    s = frame.contentDocument.title\n"
    "    note \"contentDocument\", s\n"
    "    w.execScript \"document.title = 'changed'\", \"JavaScript\"\n"
    "    note \"execScript\", \"ok\"\n"
    "    s = \"\"\n"
    "    s = w.document.title\n"
    "    note \"title\", s\n"
    "    s = \"\"\n"
    "    s = w.pageValue\n"
    "    note \"global\", s\n"
    "    w.pageValue = 2\n"
    "    note \"global put\", \"ok\"\n"
    "    w.scrollTo 0, 0\n"
    "    note \"scrollTo\", \"ok\"\n"
    "    s = \"\"\n"
    "    s = w.location.pathname\n"
    "    note \"pathname\", s\n"
    "    s = \"\"\n"
    "    s = CStr(w.location)\n"
    "    note \"location string\", s\n"
    "    s = \"\"\n"
    "    s = \"\" & w.location\n"
    "    note \"location value\", s\n"
    "    s = \"\"\n"
    "    s = w.length\n"
    "    note \"length\", s\n"
    "    s = \"\"\n"
    "    s = w.top Is window.top\n"
    "    note \"top\", s\n"
    "End Sub\n"
    "Sub start()\n"
    "    checks \"other\", document.getElementById(\"other\")\n"
    "    checks \"same\", document.getElementById(\"same\")\n"
    "    document.title = log\n"
    "End Sub\n"
    "</script></head><body>"
    "<iframe id=\"other\" src=\"http://other/vbpage.html\"></iframe>"
    "<iframe id=\"same\" src=\"http://winetest/vbpage.html\" onload=\"start()\"></iframe>"
    "</body></html>";
static const CHAR VbBlankPage[] =
    VB_HEAD "<script type=\"text/vbscript\">\n" VB_NOTE
    "Sub checks()\n"
    "    On Error Resume Next\n"
    "    Dim s\n"
    "    s = document.getElementById(\"blank\").contentWindow.document.body.tagName\n"
    "    note \"blank\", s\n"
    "    document.title = log\n"
    "End Sub\n"
    "</script></head><body><iframe id=\"blank\" src=\"about:blank\" onload=\"checks()\"></iframe></body></html>";
static const CHAR VbOuterPage[] =
    VB_HEAD "<script>\n"
    "window.addEventListener('message', function (e) { document.title = e.data; }, false);\n"
    "</script></head><body><iframe id=\"inner\" src=\"http://other/vbinner.html\"></iframe></body></html>";
static const CHAR VbOuterSamePage[] =
    VB_HEAD "<script>\n"
    "window.addEventListener('message', function (e) { document.title = e.data; }, false);\n"
    "</script></head><body><iframe id=\"inner\" src=\"http://winetest/vbinner.html\"></iframe></body></html>";
static const CHAR VbInnerPage[] =
    VB_HEAD "<script type=\"text/vbscript\">\n" VB_NOTE
    "Sub checks()\n"
    "    On Error Resume Next\n"
    "    Dim s\n"
    "    s = window.parent.document.title\n"
    "    note \"parent\", s\n"
    "    s = \"\"\n"
    "    s = window.top.document.title\n"
    "    note \"top\", s\n"
    "    s = \"\"\n"
    "    s = window.parent.location.pathname\n"
    "    note \"location\", s\n"
    "    s = \"\"\n"
    "    s = window.frameElement.id\n"
    "    note \"frameElement\", s\n"
    "    s = \"\"\n"
    "    s = window.frameElement.ownerDocument.title\n"
    "    note \"frame document\", s\n"
    "    document.title = log\n"
    "    window.execScript \"parent.postMessage(document.title, '*')\", \"JavaScript\"\n"
    "End Sub\n"
    "</script></head><body onload=\"checks()\">inner</body></html>";
static const CHAR VbPage[] =
    "<html><head><meta http-equiv=\"x-ua-compatible\" content=\"IE=10\"><title>page</title>"
    "<script>var pageValue = 1;</script></head><body>page</body></html>";
static const CHAR OtherPage[] = "<html><head><meta http-equiv=\"x-ua-compatible\" content=\"IE=11\"></head><body>other</body></html>";
static const CHAR SamePage[] = "<html><head><meta http-equiv=\"x-ua-compatible\" content=\"IE=11\"></head><body>same</body></html>";

#define MARKER "javascript:void(window.postMessage('ran', '*'))"
static const CHAR AddressTopPage[] =
    "<html><head><meta http-equiv=\"x-ua-compatible\" content=\"IE=10\"><title>start</title><script>\n"
    "var result = '', ran = false, turns = 0;\n"
    "function report() { document.title = result + (ran ? ', ran' : ', not run'); }\n"
    "function later() { if (!ran && ++turns < 20) setTimeout(later, 10); else report(); }\n"
    "window.addEventListener('message', function (e) {\n"
    "    if (e.data == 'ran') { ran = true; return; }\n"
    "    result = e.data;\n"
    "    later();\n"
    "}, false);\n"
    "</script></head><body><iframe name=\"inner\" src=\"http://%s/addressinner.html\"></iframe></body></html>";
static const CHAR AddressInnerPage[] =
    "<html><head><meta http-equiv=\"x-ua-compatible\" content=\"IE=10\"><title>inner</title>%s</head>"
    "<body onload=\"start()\"><a id=\"link\" target=\"_parent\" href=\"" MARKER "\">link</a>"
    "<form id=\"form\" target=\"_parent\" action=\"" MARKER "\"></form></body></html>";
static const CHAR AddressScript[] =
    "<script>function start() { var result = 'done'; try { %s } catch (e) { result = (e.number >>> 0).toString(16); }"
    " parent.postMessage(result, '*'); }</script>";
static const CHAR AddressVbScript[] =
    "<script type=\"text/vbscript\">\nSub start()\nOn Error Resume Next\nDim result\n%s\nresult = \"done\"\n"
    "If Err.Number <> 0 Then result = LCase(Hex(Err.Number))\ndocument.title = result\n"
    "window.execScript \"parent.postMessage(document.title, '*')\", \"JavaScript\"\nEnd Sub\n</script>";
static CHAR g_TopPage[4096], g_InnerPage[4096];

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

/* ---------------- a fake http: protocol that answers two hosts ---------------- */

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

/* a load of held.html gets no answer until it is stopped */
static LONG g_Held, g_Stopped;

static HRESULT WINAPI ProtocolAbort(IInternetProtocolEx *iface, HRESULT Reason, DWORD Options)
{
    FAKE_PROTOCOL *This = CONTAINING_RECORD(iface, FAKE_PROTOCOL, IInternetProtocolEx);

    if (!This->Data)
    {
        g_Stopped++;
        IInternetProtocolSink_ReportResult(This->Sink, Reason, 0, NULL);
    }
    return S_OK;
}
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
    if (Url && wcsstr(Url, L"held.html"))
    {
        g_Held++;
        SysFreeString(Url);
        return E_PENDING;
    }
    This->Data = !Url ? OtherPage
               : wcsstr(Url, L"addresstop.html") ? g_TopPage
               : wcsstr(Url, L"addressinner.html") ? g_InnerPage
               : wcsstr(Url, L"vbparent.html") ? VbParentPage
               : wcsstr(Url, L"vbblank.html") ? VbBlankPage
               : wcsstr(Url, L"vbouter.html") ? VbOuterPage
               : wcsstr(Url, L"vboutersame.html") ? VbOuterSamePage
               : wcsstr(Url, L"vbinner.html") ? VbInnerPage
               : wcsstr(Url, L"vbpage.html") ? VbPage
               : wcsstr(Url, L"parent.html") ? ParentPage
               : wcsstr(Url, L"blankframe.html") ? BlankFramePage
               : wcsstr(Url, L"other.example.org") ? OtherPage
               : wcsstr(Url, L"same.html") ? SamePage : OtherPage;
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
    }
    WaitComplete((IUnknown *)Document);

    Log = RecordedLog(Document);
    ok(!wcscmp(Log, ExpectedLog), "the script saw %ls, expected %ls\n", Log, ExpectedLog);
    SysFreeString(Log);
    if (Moniker)
        IMoniker_Release(Moniker);
    if (Persist)
        IPersistMoniker_Release(Persist);
    IHTMLDocument2_Release(Document);
}

/* a new page stops the load of the page before it, whichever way it is given */
static VOID TestReplacedLoad(BOOL Empty)
{
    static const CHAR Page[] = "<html><head><title>second</title></head><body>second</body></html>";
    IPersistStreamInit *Init = NULL;
    IHTMLDocument2 *Document = NULL;
    IPersistMoniker *Persist = NULL;
    IMoniker *Moniker = NULL;
    IStream *Stream = NULL;
    LARGE_INTEGER Zero = { { 0 } };
    BSTR Address = NULL;
    HRESULT hr;

    g_Held = g_Stopped = 0;
    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (!Document)
        return;
    IHTMLDocument2_QueryInterface(Document, &IID_IPersistMoniker, (VOID **)&Persist);
    IHTMLDocument2_QueryInterface(Document, &IID_IPersistStreamInit, (VOID **)&Init);
    CreateURLMoniker(NULL, L"http://winetest.example.org/held.html", &Moniker);
    CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    ok(Persist && Init && Moniker && Stream, "missing an interface\n");
    if (Persist && Init && Moniker && Stream)
    {
        hr = IPersistMoniker_Load(Persist, FALSE, Moniker, NULL, 0);
        ok(hr == S_OK, "IPersistMoniker::Load returned %08lx\n", hr);
        while (!g_Held)
        {
            MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            Pump();
        }
        ok(g_Stopped == 0, "the first load was stopped %ld times before the second\n", g_Stopped);
        IStream_Write(Stream, Page, sizeof(Page) - 1, NULL);
        IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
        hr = Empty ? IPersistStreamInit_InitNew(Init) : IPersistStreamInit_Load(Init, Stream);
        ok(hr == S_OK, "the second load returned %08lx\n", hr);
        WaitComplete((IUnknown *)Document);
        ok(g_Stopped == 1, "the first load was stopped %ld times\n", g_Stopped);
        hr = IHTMLDocument2_get_URL(Document, &Address);
        ok(hr == S_OK && Address && !wcscmp(Address, L"about:blank"), "the address is %ls (%08lx)\n", Address, hr);
        SysFreeString(Address);
    }
    if (Stream)
        IStream_Release(Stream);
    if (Moniker)
        IMoniker_Release(Moniker);
    if (Init)
        IPersistStreamInit_Release(Init);
    if (Persist)
        IPersistMoniker_Release(Persist);
    IHTMLDocument2_Release(Document);
}

START_TEST(FrameOrigin)
{
    /* A cross-origin frame refuses the reads and the document; a frame of the page's origin allows all */
    static const WCHAR ExpectedLog[] =
        L"0,location ok got,href 800a0046 Permission denied,hash 800a0046 Permission denied,"
        L"pathname 800a0046 Permission denied,hostname 800a0046 Permission denied,search 800a0046 Permission denied,"
        L"protocol 800a0046 Permission denied,string 800a0046 Permission denied,document 800a0046 Permission denied,"
        L"closed ok false,length ok 0,top ok object,same href ok http://winetest.example.org/same.html,"
        L"same hash ok ,same pathname ok /same.html,same hostname ok winetest.example.org,same search ok ,"
        L"same protocol ok http:,same document ok got,hash put ok done,replace ok done";
    IInternetSession *Session;

    CoInitialize(NULL);
    Session = RegisterFakeHttp();
    if (Session)
    {
        TestPage(L"http://winetest.example.org/parent.html", ExpectedLog);
        /* an about:blank frame has the origin of the page that holds it, also as the one that asks */
        TestPage(L"http://winetest.example.org/blankframe.html",
                 L"0,frame saw http://winetest.example.org/blankframe.html,frame document object,frame call done");
        TestReplacedLoad(FALSE);
        TestReplacedLoad(TRUE);
    }
    UnregisterFakeHttp(Session);
    CoUninitialize();
}

START_TEST(FrameOriginVBScript)
{
    IInternetSession *Session;

    CoInitialize(NULL);
    Session = RegisterFakeHttp();
    if (Session)
    {
        TestPage(L"http://winetest/vbparent.html",
                 L"0,other window ok,document denied,contentDocument denied,execScript denied,title denied,global denied,"
                 L"global put denied,scrollTo denied,pathname denied,location string denied,location value denied,length 0,top True,"
                 L"same window ok,document page,contentDocument page,execScript ok,title changed,global 1,global put ok,"
                 L"scrollTo ok,pathname /vbpage.html,location string http://winetest/vbpage.html,"
                 L"location value http://winetest/vbpage.html,length 0,top True");
        TestPage(L"http://winetest/vbblank.html", L"0,blank BODY");
        TestPage(L"http://winetest/vboutersame.html",
                 L"0,parent start,top start,location /vboutersame.html,frameElement inner,frame document start");
        TestPage(L"http://winetest/vbouter.html",
                 L"0,parent denied,top denied,location denied,frameElement denied,frame document denied");
    }
    UnregisterFakeHttp(Session);
    CoUninitialize();
}

/* ---------------- script addresses given to the window of another site, in a browser control ---------------- */

static HWND g_HostWindow;

static HRESULT WINAPI SiteQueryInterface(IOleClientSite *iface, REFIID Iid, VOID **Object);
static ULONG WINAPI SiteAddRef(IOleClientSite *iface) { return 2; }
static ULONG WINAPI SiteRelease(IOleClientSite *iface) { return 1; }
static HRESULT WINAPI SiteSaveObject(IOleClientSite *iface) { return S_OK; }
static HRESULT WINAPI SiteGetMoniker(IOleClientSite *iface, DWORD Assign, DWORD Which, IMoniker **Moniker) { *Moniker = NULL; return E_NOTIMPL; }
static HRESULT WINAPI SiteGetContainer(IOleClientSite *iface, IOleContainer **Container) { *Container = NULL; return E_FAIL; }
static HRESULT WINAPI SiteShowObject(IOleClientSite *iface) { return S_OK; }
static HRESULT WINAPI SiteOnShowWindow(IOleClientSite *iface, BOOL Show) { return S_OK; }
static HRESULT WINAPI SiteRequestNewObjectLayout(IOleClientSite *iface) { return S_OK; }
static const IOleClientSiteVtbl SiteVtbl = {
    SiteQueryInterface, SiteAddRef, SiteRelease, SiteSaveObject, SiteGetMoniker, SiteGetContainer, SiteShowObject, SiteOnShowWindow,
    SiteRequestNewObjectLayout
};
static IOleClientSite g_Site = { &SiteVtbl };

static HRESULT WINAPI PlaceQueryInterface(IOleInPlaceSite *iface, REFIID Iid, VOID **Object) { return SiteQueryInterface(&g_Site, Iid, Object); }
static ULONG WINAPI PlaceAddRef(IOleInPlaceSite *iface) { return 2; }
static ULONG WINAPI PlaceRelease(IOleInPlaceSite *iface) { return 1; }
static HRESULT WINAPI PlaceGetWindow(IOleInPlaceSite *iface, HWND *Window) { *Window = g_HostWindow; return S_OK; }
static HRESULT WINAPI PlaceHelp(IOleInPlaceSite *iface, BOOL Enter) { return E_NOTIMPL; }
static HRESULT WINAPI PlaceCanActivate(IOleInPlaceSite *iface) { return S_OK; }
static HRESULT WINAPI PlaceOnActivate(IOleInPlaceSite *iface) { return S_OK; }
static HRESULT WINAPI PlaceOnUIActivate(IOleInPlaceSite *iface) { return S_OK; }
static HRESULT WINAPI PlaceWindowContext(IOleInPlaceSite *iface, IOleInPlaceFrame **Frame, IOleInPlaceUIWindow **Window, RECT *Position,
                                         RECT *Clip, OLEINPLACEFRAMEINFO *Info);
static HRESULT WINAPI PlaceScroll(IOleInPlaceSite *iface, SIZE Extent) { return S_OK; }
static HRESULT WINAPI PlaceOnUIDeactivate(IOleInPlaceSite *iface, BOOL Undoable) { return S_OK; }
static HRESULT WINAPI PlaceOnDeactivate(IOleInPlaceSite *iface) { return S_OK; }
static HRESULT WINAPI PlaceDiscardUndo(IOleInPlaceSite *iface) { return S_OK; }
static HRESULT WINAPI PlaceDeactivateAndUndo(IOleInPlaceSite *iface) { return S_OK; }
static HRESULT WINAPI PlaceOnPosRectChange(IOleInPlaceSite *iface, LPCRECT Rect) { return S_OK; }
static const IOleInPlaceSiteVtbl PlaceVtbl = {
    PlaceQueryInterface, PlaceAddRef, PlaceRelease, PlaceGetWindow, PlaceHelp, PlaceCanActivate, PlaceOnActivate, PlaceOnUIActivate,
    PlaceWindowContext, PlaceScroll, PlaceOnUIDeactivate, PlaceOnDeactivate, PlaceDiscardUndo, PlaceDeactivateAndUndo, PlaceOnPosRectChange
};
static IOleInPlaceSite g_Place = { &PlaceVtbl };

static HRESULT WINAPI HostQueryInterface(IOleInPlaceFrame *iface, REFIID Iid, VOID **Object)
{
    *Object = IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IOleWindow) || IsEqualIID(Iid, &IID_IOleInPlaceUIWindow) ||
              IsEqualIID(Iid, &IID_IOleInPlaceFrame) ? iface : NULL;
    return *Object ? S_OK : E_NOINTERFACE;
}
static ULONG WINAPI HostAddRef(IOleInPlaceFrame *iface) { return 2; }
static ULONG WINAPI HostRelease(IOleInPlaceFrame *iface) { return 1; }
static HRESULT WINAPI HostGetWindow(IOleInPlaceFrame *iface, HWND *Window) { *Window = g_HostWindow; return S_OK; }
static HRESULT WINAPI HostHelp(IOleInPlaceFrame *iface, BOOL Enter) { return E_NOTIMPL; }
static HRESULT WINAPI HostGetBorder(IOleInPlaceFrame *iface, LPRECT Rect) { return INPLACE_E_NOTOOLSPACE; }
static HRESULT WINAPI HostRequestBorder(IOleInPlaceFrame *iface, LPCBORDERWIDTHS Widths) { return INPLACE_E_NOTOOLSPACE; }
static HRESULT WINAPI HostSetBorder(IOleInPlaceFrame *iface, LPCBORDERWIDTHS Widths) { return S_OK; }
static HRESULT WINAPI HostSetActive(IOleInPlaceFrame *iface, IOleInPlaceActiveObject *Object, LPCOLESTR Name) { return S_OK; }
static HRESULT WINAPI HostInsertMenus(IOleInPlaceFrame *iface, HMENU Shared, OLEMENUGROUPWIDTHS *Widths) { return E_NOTIMPL; }
static HRESULT WINAPI HostSetMenu(IOleInPlaceFrame *iface, HMENU Shared, HOLEMENU Menu, HWND Active) { return S_OK; }
static HRESULT WINAPI HostRemoveMenus(IOleInPlaceFrame *iface, HMENU Shared) { return S_OK; }
static HRESULT WINAPI HostSetStatusText(IOleInPlaceFrame *iface, LPCOLESTR Text) { return S_OK; }
static HRESULT WINAPI HostEnableModeless(IOleInPlaceFrame *iface, BOOL Enable) { return S_OK; }
static HRESULT WINAPI HostTranslateAccelerator(IOleInPlaceFrame *iface, LPMSG Message, WORD Key) { return S_FALSE; }
static const IOleInPlaceFrameVtbl HostVtbl = {
    HostQueryInterface, HostAddRef, HostRelease, HostGetWindow, HostHelp, HostGetBorder, HostRequestBorder, HostSetBorder, HostSetActive,
    HostInsertMenus, HostSetMenu, HostRemoveMenus, HostSetStatusText, HostEnableModeless, HostTranslateAccelerator
};
static IOleInPlaceFrame g_Host = { &HostVtbl };

static HRESULT WINAPI SiteQueryInterface(IOleClientSite *iface, REFIID Iid, VOID **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IOleClientSite))
        *Object = &g_Site;
    else if (IsEqualIID(Iid, &IID_IOleWindow) || IsEqualIID(Iid, &IID_IOleInPlaceSite))
        *Object = &g_Place;
    else
        *Object = NULL;
    return *Object ? S_OK : E_NOINTERFACE;
}

static HRESULT WINAPI PlaceWindowContext(IOleInPlaceSite *iface, IOleInPlaceFrame **Frame, IOleInPlaceUIWindow **Window, RECT *Position,
                                         RECT *Clip, OLEINPLACEFRAMEINFO *Info)
{
    *Frame = &g_Host;
    *Window = NULL;
    GetClientRect(g_HostWindow, Position);
    *Clip = *Position;
    Info->fMDIApp = FALSE;
    Info->hwndFrame = g_HostWindow;
    Info->haccel = NULL;
    Info->cAccelEntries = 0;
    return S_OK;
}

static VOID WaitAddressResult(IWebBrowser2 *Browser, PWSTR Result, ULONG Count)
{
    for (;;)
    {
        IHTMLDocument2 *Document = NULL;
        IDispatch *Dispatch = NULL;
        BSTR Url = NULL, Title = NULL;

        Pump();
        IWebBrowser2_get_Document(Browser, &Dispatch);
        if (Dispatch)
        {
            IDispatch_QueryInterface(Dispatch, &IID_IHTMLDocument2, (VOID **)&Document);
            IDispatch_Release(Dispatch);
        }
        if (Document)
        {
            IHTMLDocument2_get_URL(Document, &Url);
            IHTMLDocument2_get_title(Document, &Title);
            IHTMLDocument2_Release(Document);
        }
        Result[0] = 0;
        if (Url && wcsstr(Url, L"addresstop.html"))
        {
            if (Title && Title[0] && wcscmp(Title, L"start"))
                StringCchCopyW(Result, Count, Title);
        }
        else if (Url && wcscmp(Url, L"about:blank"))
        {
            StringCchPrintfW(Result, Count, L"left for %ls", Url);
        }
        SysFreeString(Url);
        SysFreeString(Title);
        if (Result[0])
            return;
        MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
}

static VOID TestAddress(PCSTR Name, PCSTR Format, PCSTR Statement, PCSTR Site, BOOL Checked, BOOL Runs)
{
    IOleObject *Object = NULL;
    IWebBrowser2 *Browser = NULL;
    VARIANT Address, Empty;
    WCHAR Result[512];
    CHAR Script[2048];
    RECT Rect;
    HRESULT hr;

    StringCbPrintfA(g_TopPage, sizeof(g_TopPage), AddressTopPage, Site);
    StringCbPrintfA(Script, sizeof(Script), Format, Statement);
    StringCbPrintfA(g_InnerPage, sizeof(g_InnerPage), AddressInnerPage, Script);
    hr = CoCreateInstance(&CLSID_WebBrowser, NULL, CLSCTX_INPROC_SERVER, &IID_IOleObject, (VOID **)&Object);
    ok(hr == S_OK, "%s: no browser control: %08lx\n", Name, hr);
    if (!Object)
        return;
    IOleObject_SetClientSite(Object, &g_Site);
    GetClientRect(g_HostWindow, &Rect);
    hr = IOleObject_DoVerb(Object, OLEIVERB_INPLACEACTIVATE, NULL, &g_Site, 0, g_HostWindow, &Rect);
    ok(hr == S_OK, "%s: DoVerb returned %08lx\n", Name, hr);
    IOleObject_QueryInterface(Object, &IID_IWebBrowser2, (VOID **)&Browser);
    IWebBrowser2_put_Silent(Browser, VARIANT_TRUE);
    VariantInit(&Empty);
    V_VT(&Address) = VT_BSTR;
    V_BSTR(&Address) = SysAllocString(L"http://winetest/addresstop.html");
    hr = IWebBrowser2_Navigate2(Browser, &Address, &Empty, &Empty, &Empty, &Empty);
    ok(hr == S_OK, "%s: Navigate2 returned %08lx\n", Name, hr);
    VariantClear(&Address);
    WaitAddressResult(Browser, Result, _countof(Result));
    trace("%s, %s: %ls\n", Name, Site, Result);
    ok(!Checked || !wcsstr(Result, L", ran") == !Runs, "%s, %s: %ls\n", Name, Site, Result);
    IOleObject_Close(Object, OLECLOSE_NOSAVE);
    IOleObject_SetClientSite(Object, NULL);
    IWebBrowser2_Release(Browser);
    IOleObject_Release(Object);
    Pump();
}

START_TEST(FrameScriptAddress)
{
    static const struct { PCSTR Name, Format, Statement; BOOL Own; } Tests[] =
    {
        { "href", AddressScript, "parent.location.href = \"" MARKER "\";", TRUE },
        { "location", AddressScript, "parent.location = \"" MARKER "\";", FALSE },
        { "replace", AddressScript, "parent.location.replace(\"" MARKER "\");", TRUE },
        { "assign", AddressScript, "parent.location.assign(\"" MARKER "\");", FALSE },
        { "capitals", AddressScript, "parent.location.href = \"JavaScript:void(window.postMessage('ran', '*'))\";", TRUE },
        { "space", AddressScript, "parent.location.href = \"  " MARKER "\";", TRUE },
        { "line", AddressScript, "parent.location.href = \"java\\nscript:void(window.postMessage('ran', '*'))\";", TRUE },
        { "navigate", AddressScript, "parent.navigate(\"" MARKER "\");", FALSE },
        { "open", AddressScript, "window.open(\"" MARKER "\", \"_parent\");", FALSE },
        { "link", AddressScript, "document.getElementById(\"link\").click();", FALSE },
        { "form", AddressScript, "document.getElementById(\"form\").submit();", FALSE },
        { "VBScript href", AddressVbScript, "window.parent.location.href = \"" MARKER "\"", FALSE },
        { "VBScript location", AddressVbScript, "window.parent.location = \"" MARKER "\"", FALSE },
        { "VBScript replace", AddressVbScript, "window.parent.location.replace \"" MARKER "\"", TRUE },
    };
    IInternetSession *Session;
    ULONG Index;

    OleInitialize(NULL);
    g_HostWindow = CreateWindowExW(0, L"STATIC", L"mshtml apitest", WS_OVERLAPPEDWINDOW, 0, 0, 320, 240, NULL, NULL, NULL, NULL);
    ok(g_HostWindow != NULL, "no window: %lu\n", GetLastError());
    Session = RegisterFakeHttp();
    if (Session && g_HostWindow)
    {
        for (Index = 0; Index < RTL_NUMBER_OF(Tests); Index++)
        {
            TestAddress(Tests[Index].Name, Tests[Index].Format, Tests[Index].Statement, "winetest", Tests[Index].Own, TRUE);
            TestAddress(Tests[Index].Name, Tests[Index].Format, Tests[Index].Statement, "other", TRUE, FALSE);
        }
    }
    UnregisterFakeHttp(Session);
    DestroyWindow(g_HostWindow);
    OleUninitialize();
}
