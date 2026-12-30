/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The document of a blank frame and the addresses in it, and the size of a picture without one given by the page
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <urlmon.h>
#include <mshtml.h>

static const CLSID CLSID_FakeHttp = { 0x6c1f2a58, 0x9d37, 0x4be6, { 0x9e, 0x41, 0xd8, 0x6c, 0x2a, 0xb5, 0x71, 0xe2 } };

static CHAR Page[] =
    "<html><head><meta http-equiv=\"x-ua-compatible\" content=\"IE=00\"><title>start</title><script>\n"
    "var log = [0];\n"
    "function note(tag, value) { log.push(tag + \" \" + value); }\n"
    "function sizes(image) { return image.width + \"x\" + image.height; }\n"
    "window.onload = function () {\n"
    "    var page, image, given;\n"
    "    try {\n"
    "        page = document.getElementById(\"blank\").contentWindow.document;\n"
    "        page.body.innerHTML = '<a id=\"link\" href=\"sub/x.html\">x</a>';\n"
    "        note(\"same\", page === document.getElementById(\"blank\").contentWindow.document);\n"
    "        note(\"type\", typeof page);\n"
    "        note(\"object\", page instanceof Object);\n"
    "        note(\"window\", page.parentWindow === document.getElementById(\"blank\").contentWindow);\n"
    "        note(\"url\", page.URL);\n"
    "        note(\"link\", page.getElementById(\"link\").href);\n"
    "    }\n"
    "    catch (e) {\n"
    "        note(\"error\", e.message);\n"
    "    }\n"
    "    image = new Image();\n"
    "    image.onload = image.onerror = function (e) {\n"
    "        note(\"event\", e.type);\n"
    "        note(\"size\", sizes(image));\n"
    "        image.width = 6;\n"
    "        note(\"size\", sizes(image));\n"
    "        document.title = log.join(\",\");\n"
    "    };\n"
    "    note(\"size\", sizes(image));\n"
    "    image.src = \"picture.png\";\n"
    "};\n"
    "</script></head><body><iframe id=\"blank\"></iframe></body></html>";

/* three columns and two rows */
static const BYTE Picture[] =
{
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52,
    0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x02, 0x08, 0x02, 0x00, 0x00, 0x00, 0x12, 0x16, 0xf1,
    0x4d, 0x00, 0x00, 0x00, 0x10, 0x49, 0x44, 0x41, 0x54, 0x78, 0xda, 0x63, 0xf8, 0xcf, 0xc0, 0x00,
    0x41, 0x0c, 0x70, 0x16, 0x00, 0x41, 0xd2, 0x05, 0xfb, 0x6f, 0xf1, 0x16, 0xc7, 0x00, 0x00, 0x00,
    0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82
};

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

/* The page records what it saw in its title */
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

/* ---------------- a fake http: protocol: the page and a picture ---------------- */

typedef struct
{
    IInternetProtocolEx IInternetProtocolEx;
    LONG Refs;
    IInternetProtocolSink *Sink;
    const VOID *Data;
    LPCWSTR Type;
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
    IInternetProtocolSink_ReportProgress(This->Sink, BINDSTATUS_MIMETYPEAVAILABLE, This->Type);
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

    memcpy(Buffer, (const BYTE *)This->Data + This->Offset, Count);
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
    if (Url && wcsstr(Url, L"picture.png"))
    {
        This->Data = Picture;
        This->Size = sizeof(Picture);
        This->Type = L"image/png";
    }
    else
    {
        This->Data = Page;
        This->Size = (ULONG)strlen(Page);
        This->Type = L"text/html";
    }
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

/* ---------------- the page in each mode ---------------- */

static VOID TestResources(PCSTR Mode)
{
    static const WCHAR ExpectedLog[] =
        L"0,same true,type object,object false,window true,url about:blank,link http://winetest.example.org/folder/sub/x.html,size 0x0,event load,size 3x2,size 6x4";
    IInternetSession *Session;
    IHTMLDocument2 *Document = NULL;
    IPersistMoniker *Persist = NULL;
    IMoniker *Moniker = NULL;
    BSTR Log = NULL;
    HRESULT hr;

    memcpy(strstr(Page, "IE=") + 3, Mode, 2);
    Session = RegisterFakeHttp();
    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (!Document || !Session)
        goto Done;
    hr = CreateURLMoniker(NULL, L"http://winetest.example.org/folder/page.html", &Moniker);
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
    ok(!wcscmp(Log, ExpectedLog), "mode %s: the page saw %ls, expected %ls\n", Mode, Log, ExpectedLog);
    trace("log: %ls\n", Log);

Done:
    SysFreeString(Log);
    if (Moniker)
        IMoniker_Release(Moniker);
    if (Persist)
        IPersistMoniker_Release(Persist);
    if (Document)
        IHTMLDocument2_Release(Document);
    UnregisterFakeHttp(Session);
}

START_TEST(PageResources)
{
    CoInitialize(NULL);
    TestResources("9 ");
    TestResources("11");
    CoUninitialize();
}
