/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     CLSID_HTMLDocument members: document state, file and HTTP metadata, cookies, editing commands,
 *              selection, layout offsets, hit testing, frames, window dialogs, location parts and markup services
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <olectl.h>
#include <docobj.h>
#include <dispex.h>
#include <hlink.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <mshtml.h>
#include <mshtmdid.h>
#include <mshtmhst.h>
#include <htiface.h>
#include <urlmon.h>
#include <strsafe.h>

static const CLSID CLSID_FakeHttp = { 0x6a1c5b2e, 0x7d43, 0x4e1f, { 0x9b, 0x52, 0x1e, 0x8f, 0x3c, 0x60, 0xa4, 0xd7 } };

static const CHAR PlainPage[] = "<html><head><title>plain</title></head><body><p id=p>plain</p></body></html>";
static const CHAR MixedPage[] = "<html><head><title>mixed</title></head><body><p id=p><b>x</b>y</p></body></html>";
static const CHAR StyledPage[] =
    "<html><head><title>styled</title></head><body>"
    "<p id=p style=\"font-family:Courier New;font-size:24px\">plain</p></body></html>";
static const CHAR StackPage[] =
    "<html><head><title>stack</title></head><body style=\"margin:0\">"
    "<div id=over style=\"position:absolute;left:0px;top:200px;width:100px;height:50px\"></div>"
    "<div id=flow style=\"width:400px;height:300px\"></div>"
    "<div id=behind style=\"position:absolute;left:200px;top:200px;width:100px;height:50px;z-index:-1\"></div>"
    "<div id=high style=\"position:absolute;left:0px;top:0px;width:100px;height:100px;z-index:2\"></div>"
    "<div id=low style=\"position:absolute;left:0px;top:0px;width:100px;height:100px;z-index:1\"></div>"
    "</body></html>";
static const CHAR LayoutPage[] =
    "<html><head><title>layout</title></head><body>"
    "<div id=a style=\"position:absolute;left:30px;top:40px;width:200px;height:50px;border:5px solid black\">"
    "<div id=mid style=\"margin-left:3px;padding-top:4px\"><div id=b style=\"margin-left:7px;width:20px;height:10px\">"
    "</div></div></div></body></html>";
static const CHAR TallPage[] =
    "<html><head><title>tall</title></head><body><div style=\"height:3000px\">tall</div>"
    "<div id=t style=\"position:absolute;left:0px;top:2000px;width:10px;height:10px\"></div></body></html>";
static const CHAR FramePage[] =
    "<html><head><title>frames</title></head><body><iframe name=first src=\"about:blank\"></iframe>"
    "<iframe id=second src=\"about:blank\"></iframe></body></html>";
static const CHAR HttpPageA[] = "<html><head><title>a</title></head><body>a</body></html>";
static const CHAR HttpPageB[] = "<html><head><title>b</title></head><body>b</body></html>";
static const CHAR HttpText[] = "plain text";
static const CHAR FilePage[] = "<html><head><title>file</title></head><body>file</body></html>";

static VOID Pump(VOID)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
}

static VOID WaitMessage_(VOID)
{
    MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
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
        WaitMessage_();
    }
}

static IHTMLDocument2 *CreateDocument(VOID)
{
    IHTMLDocument2 *Document = NULL;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    return Document;
}

static VOID LoadText(IHTMLDocument2 *Document, const CHAR *Text)
{
    IPersistStreamInit *Persist = NULL;
    IStream *Stream = NULL;
    LARGE_INTEGER Zero = { { 0 } };
    HRESULT hr;

    if (SUCCEEDED(CreateStreamOnHGlobal(NULL, TRUE, &Stream)))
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
}

static VOID LoadUrl(IHTMLDocument2 *Document, LPCWSTR Url)
{
    IPersistMoniker *Persist = NULL;
    IMoniker *Moniker = NULL;
    HRESULT hr;

    hr = CreateURLMoniker(NULL, Url, &Moniker);
    ok(hr == S_OK, "CreateURLMoniker(%ls) returned %08lx\n", Url, hr);
    IHTMLDocument2_QueryInterface(Document, &IID_IPersistMoniker, (VOID **)&Persist);
    ok(Persist != NULL, "no IPersistMoniker\n");
    if (Persist && Moniker)
    {
        hr = IPersistMoniker_Load(Persist, FALSE, Moniker, NULL, 0);
        ok(hr == S_OK, "IPersistMoniker::Load(%ls) returned %08lx\n", Url, hr);
    }
    if (Moniker)
        IMoniker_Release(Moniker);
    if (Persist)
        IPersistMoniker_Release(Persist);
    WaitComplete((IUnknown *)Document);
}

static HRESULT Exec(IHTMLDocument2 *Document, LPCWSTR Code)
{
    IHTMLWindow2 *Window = NULL;
    BSTR Text, Language;
    VARIANT Result;
    HRESULT hr;

    hr = IHTMLDocument2_get_parentWindow(Document, &Window);
    if (FAILED(hr) || !Window)
        return hr;
    Text = SysAllocString(Code);
    Language = SysAllocString(L"javascript");
    VariantInit(&Result);
    hr = IHTMLWindow2_execScript(Window, Text, Language, &Result);
    VariantClear(&Result);
    SysFreeString(Text);
    SysFreeString(Language);
    IHTMLWindow2_Release(Window);
    return hr;
}

static BOOL TitleIs(IHTMLDocument2 *Document, LPCWSTR Expected)
{
    BSTR Title = NULL;
    BOOL Same;

    if (FAILED(IHTMLDocument2_get_title(Document, &Title)))
        return FALSE;
    Same = Title && !wcscmp(Title, Expected);
    SysFreeString(Title);
    return Same;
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

static IHTMLElement *ElementById(IHTMLDocument2 *Document, LPCWSTR Id)
{
    IHTMLDocument3 *Document3 = NULL;
    IHTMLElement *Element = NULL;
    BSTR Name = SysAllocString(Id);

    IHTMLDocument2_QueryInterface(Document, &IID_IHTMLDocument3, (VOID **)&Document3);
    if (Document3)
    {
        IHTMLDocument3_getElementById(Document3, Name, &Element);
        IHTMLDocument3_Release(Document3);
    }
    SysFreeString(Name);
    ok(Element != NULL, "no element with id %ls\n", Id);
    return Element;
}

static IHTMLElement *Body(IHTMLDocument2 *Document)
{
    IHTMLElement *Element = NULL;

    IHTMLDocument2_get_body(Document, &Element);
    ok(Element != NULL, "no body\n");
    return Element;
}

static BOOL BodyHtmlIs(IHTMLDocument2 *Document, LPCWSTR Expected)
{
    IHTMLElement *Element = Body(Document);
    BSTR Html = NULL;
    BOOL Same;

    if (!Element)
        return FALSE;
    IHTMLElement_get_innerHTML(Element, &Html);
    Same = Html && !_wcsicmp(Html, Expected);
    if (!Same)
        trace("body innerHTML is \"%ls\"\n", Html ? Html : L"(null)");
    SysFreeString(Html);
    IHTMLElement_Release(Element);
    return Same;
}

static BOOL BodyTextIs(IHTMLDocument2 *Document, LPCWSTR Expected)
{
    IHTMLElement *Element = Body(Document);
    BSTR Text = NULL;
    BOOL Same;

    if (!Element)
        return FALSE;
    IHTMLElement_get_innerText(Element, &Text);
    Same = !wcscmp(Text ? Text : L"", Expected);
    SysFreeString(Text);
    IHTMLElement_Release(Element);
    return Same;
}

static LONG ScrollTop(IHTMLDocument2 *Document)
{
    IHTMLWindow2 *Window = NULL;
    IDispatch *Dispatch = NULL;
    LPOLESTR Name = (LPOLESTR)L"pageYOffset";
    DISPPARAMS NoArgs = { NULL, NULL, 0, 0 };
    DISPID Id;
    VARIANT Value;
    LONG Result = -1;

    IHTMLDocument2_get_parentWindow(Document, &Window);
    if (!Window)
        return -1;
    IHTMLWindow2_QueryInterface(Window, &IID_IDispatch, (VOID **)&Dispatch);
    VariantInit(&Value);
    if (Dispatch && SUCCEEDED(IDispatch_GetIDsOfNames(Dispatch, &IID_NULL, &Name, 1, 0, &Id)) &&
        SUCCEEDED(IDispatch_Invoke(Dispatch, Id, &IID_NULL, 0, DISPATCH_PROPERTYGET, &NoArgs, &Value, NULL, NULL)) &&
        SUCCEEDED(VariantChangeType(&Value, &Value, 0, VT_I4)))
        Result = V_I4(&Value);
    VariantClear(&Value);
    if (Dispatch)
        IDispatch_Release(Dispatch);
    IHTMLWindow2_Release(Window);
    return Result;
}

static VARIANT_BOOL Command(IHTMLDocument2 *Document, LPCWSTR Name, LPCWSTR Value, HRESULT *Status)
{
    BSTR Id = SysAllocString(Name);
    VARIANT Argument;
    VARIANT_BOOL Done = VARIANT_FALSE;

    VariantInit(&Argument);
    if (Value)
    {
        V_VT(&Argument) = VT_BSTR;
        V_BSTR(&Argument) = SysAllocString(Value);
    }
    *Status = IHTMLDocument2_execCommand(Document, Id, VARIANT_FALSE, Argument, &Done);
    VariantClear(&Argument);
    SysFreeString(Id);
    return Done;
}

static VARIANT_BOOL Query(IHTMLDocument2 *Document, LPCWSTR Name, INT Which, HRESULT *Status)
{
    BSTR Id = SysAllocString(Name);
    VARIANT_BOOL Answer = 2;

    switch (Which)
    {
        case 0: *Status = IHTMLDocument2_queryCommandSupported(Document, Id, &Answer); break;
        case 1: *Status = IHTMLDocument2_queryCommandEnabled(Document, Id, &Answer); break;
        case 2: *Status = IHTMLDocument2_queryCommandState(Document, Id, &Answer); break;
        default: *Status = IHTMLDocument2_queryCommandIndeterm(Document, Id, &Answer); break;
    }
    SysFreeString(Id);
    return Answer;
}

static HRESULT CommandValue(IHTMLDocument2 *Document, LPCWSTR Name, VARIANT *Value)
{
    BSTR Id = SysAllocString(Name);
    HRESULT hr = IHTMLDocument2_queryCommandValue(Document, Id, Value);

    SysFreeString(Id);
    return hr;
}

/* ---------------- a fake http: protocol, so documents get an http URL without a network ---------------- */

typedef struct
{
    IInternetProtocol IInternetProtocol;
    LONG Refs;
    const CHAR *Data;
    ULONG Size;
    ULONG Offset;
} FAKE_PROTOCOL;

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
    return InterlockedIncrement(&CONTAINING_RECORD(iface, FAKE_PROTOCOL, IInternetProtocol)->Refs);
}
static ULONG WINAPI ProtocolRelease(IInternetProtocol *iface)
{
    FAKE_PROTOCOL *This = CONTAINING_RECORD(iface, FAKE_PROTOCOL, IInternetProtocol);
    LONG Refs = InterlockedDecrement(&This->Refs);

    if (!Refs)
        HeapFree(GetProcessHeap(), 0, This);
    return Refs;
}
static DWORD g_LastVerb;
static CHAR g_LastBody[64];

static VOID RecordRequest(IInternetBindInfo *BindInfo)
{
    BINDINFO Info = { sizeof(Info) };
    DWORD BindFlags = 0;

    g_LastVerb = (DWORD)-1;
    g_LastBody[0] = 0;
    if (!BindInfo || FAILED(IInternetBindInfo_GetBindInfo(BindInfo, &BindFlags, &Info)))
        return;
    g_LastVerb = Info.dwBindVerb;
    if (Info.stgmedData.tymed == TYMED_HGLOBAL && Info.stgmedData.hGlobal && Info.cbstgmedData < sizeof(g_LastBody))
    {
        memcpy(g_LastBody, GlobalLock(Info.stgmedData.hGlobal), Info.cbstgmedData);
        GlobalUnlock(Info.stgmedData.hGlobal);
        g_LastBody[Info.cbstgmedData] = 0;
    }
    ReleaseBindInfo(&Info);
}

static HRESULT WINAPI ProtocolStart(IInternetProtocol *iface, LPCWSTR Url, IInternetProtocolSink *Sink,
                                    IInternetBindInfo *BindInfo, DWORD Flags, HANDLE_PTR Reserved)
{
    FAKE_PROTOCOL *This = CONTAINING_RECORD(iface, FAKE_PROTOCOL, IInternetProtocol);

    RecordRequest(BindInfo);

    This->Data = wcsstr(Url, L".txt") ? HttpText : wcsstr(Url, L"b.html") ? HttpPageB : HttpPageA;
    This->Size = (ULONG)strlen(This->Data);
    This->Offset = 0;
    IInternetProtocolSink_ReportProgress(Sink, BINDSTATUS_MIMETYPEAVAILABLE, wcsstr(Url, L".txt") ? L"text/plain" : L"text/html");
    IInternetProtocolSink_ReportData(Sink, BSCF_FIRSTDATANOTIFICATION | BSCF_LASTDATANOTIFICATION | BSCF_DATAFULLYAVAILABLE,
                                     This->Size, This->Size);
    IInternetProtocolSink_ReportResult(Sink, S_OK, 0, NULL);
    return S_OK;
}
static HRESULT WINAPI ProtocolContinue(IInternetProtocol *iface, PROTOCOLDATA *Data) { return S_OK; }
static HRESULT WINAPI ProtocolAbort(IInternetProtocol *iface, HRESULT Reason, DWORD Options) { return S_OK; }
static HRESULT WINAPI ProtocolTerminate(IInternetProtocol *iface, DWORD Options) { return S_OK; }
static HRESULT WINAPI ProtocolSuspend(IInternetProtocol *iface) { return E_NOTIMPL; }
static HRESULT WINAPI ProtocolResume(IInternetProtocol *iface) { return E_NOTIMPL; }
static HRESULT WINAPI ProtocolRead(IInternetProtocol *iface, VOID *Buffer, ULONG Size, ULONG *Read)
{
    FAKE_PROTOCOL *This = CONTAINING_RECORD(iface, FAKE_PROTOCOL, IInternetProtocol);
    ULONG Count = min(Size, This->Size - This->Offset);

    memcpy(Buffer, This->Data + This->Offset, Count);
    This->Offset += Count;
    if (Read)
        *Read = Count;
    return Count ? S_OK : S_FALSE;
}
static HRESULT WINAPI ProtocolSeek(IInternetProtocol *iface, LARGE_INTEGER Move, DWORD Origin, ULARGE_INTEGER *New) { return E_NOTIMPL; }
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
    FAKE_PROTOCOL *Protocol;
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

/* ---------------- a container: client site, hyperlink frame and IDocHostShowUI ---------------- */

typedef struct
{
    IOleClientSite IOleClientSite;
    IServiceProvider IServiceProvider;
    IHlinkFrame IHlinkFrame;
    IDocHostShowUI IDocHostShowUI;
    INewWindowManager INewWindowManager;
    HRESULT NewWindowAnswer;
    LONG Evaluations;
    WCHAR EvaluatedUrl[512];
    WCHAR EvaluatedName[64];
    WCHAR EvaluatedContext[512];
    BOOL EvaluatedFeatures;
    BOOL EvaluatedReplace;
    DWORD EvaluatedFlags;
    DWORD EvaluatedTime;
    LONG Navigations;
    WCHAR NavigatedTo[512];
    LONG Messages;
    WCHAR Message[256];
    DWORD MessageType;
} HOST;

static HOST g_Host;

static HRESULT HostQuery(REFIID Iid, VOID **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IOleClientSite))
        *Object = &g_Host.IOleClientSite;
    else if (IsEqualIID(Iid, &IID_IServiceProvider))
        *Object = &g_Host.IServiceProvider;
    else if (IsEqualIID(Iid, &IID_IDocHostShowUI))
        *Object = &g_Host.IDocHostShowUI;
    else
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }
    return S_OK;
}

static HRESULT WINAPI ClientQI(IOleClientSite *iface, REFIID Iid, VOID **Object) { return HostQuery(Iid, Object); }
static ULONG WINAPI ClientAddRef(IOleClientSite *iface) { return 2; }
static ULONG WINAPI ClientRelease(IOleClientSite *iface) { return 1; }
static HRESULT WINAPI ClientSaveObject(IOleClientSite *iface) { return S_OK; }
static HRESULT WINAPI ClientGetMoniker(IOleClientSite *iface, DWORD Assign, DWORD Which, IMoniker **Moniker) { *Moniker = NULL; return E_FAIL; }
static HRESULT WINAPI ClientGetContainer(IOleClientSite *iface, IOleContainer **Container) { *Container = NULL; return E_NOINTERFACE; }
static HRESULT WINAPI ClientShowObject(IOleClientSite *iface) { return S_OK; }
static HRESULT WINAPI ClientOnShowWindow(IOleClientSite *iface, BOOL Show) { return S_OK; }
static HRESULT WINAPI ClientRequestNewObjectLayout(IOleClientSite *iface) { return E_NOTIMPL; }

static const IOleClientSiteVtbl ClientVtbl = {
    ClientQI, ClientAddRef, ClientRelease, ClientSaveObject, ClientGetMoniker, ClientGetContainer, ClientShowObject,
    ClientOnShowWindow, ClientRequestNewObjectLayout
};

static HRESULT WINAPI ServiceQI(IServiceProvider *iface, REFIID Iid, VOID **Object) { return HostQuery(Iid, Object); }
static ULONG WINAPI ServiceAddRef(IServiceProvider *iface) { return 2; }
static ULONG WINAPI ServiceRelease(IServiceProvider *iface) { return 1; }
static HRESULT WINAPI ServiceQueryService(IServiceProvider *iface, REFGUID Service, REFIID Iid, VOID **Object)
{
    if (IsEqualGUID(Service, &IID_IHlinkFrame) && IsEqualIID(Iid, &IID_IHlinkFrame))
    {
        *Object = &g_Host.IHlinkFrame;
        return S_OK;
    }
    if (IsEqualGUID(Service, &SID_SNewWindowManager) && IsEqualIID(Iid, &IID_INewWindowManager))
    {
        *Object = &g_Host.INewWindowManager;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static const IServiceProviderVtbl ServiceVtbl = { ServiceQI, ServiceAddRef, ServiceRelease, ServiceQueryService };

static HRESULT WINAPI FrameQI(IHlinkFrame *iface, REFIID Iid, VOID **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IHlinkFrame))
    {
        *Object = iface;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI FrameAddRef(IHlinkFrame *iface) { return 2; }
static ULONG WINAPI FrameRelease(IHlinkFrame *iface) { return 1; }
static HRESULT WINAPI FrameSetBrowseContext(IHlinkFrame *iface, IHlinkBrowseContext *Context) { return E_NOTIMPL; }
static HRESULT WINAPI FrameGetBrowseContext(IHlinkFrame *iface, IHlinkBrowseContext **Context) { return E_NOTIMPL; }
static HRESULT WINAPI FrameNavigate(IHlinkFrame *iface, DWORD Flags, LPBC Context, IBindStatusCallback *Callback, IHlink *Link)
{
    IMoniker *Moniker = NULL;
    LPWSTR Name = NULL;

    g_Host.NavigatedTo[0] = 0;
    if (Link && SUCCEEDED(IHlink_GetMonikerReference(Link, HLINKGETREF_DEFAULT, &Moniker, NULL)) && Moniker)
    {
        if (SUCCEEDED(IMoniker_GetDisplayName(Moniker, NULL, NULL, &Name)))
        {
            StringCchCopyW(g_Host.NavigatedTo, ARRAYSIZE(g_Host.NavigatedTo), Name);
            CoTaskMemFree(Name);
        }
        IMoniker_Release(Moniker);
    }
    g_Host.Navigations++;
    return S_OK;
}
static HRESULT WINAPI FrameOnNavigate(IHlinkFrame *iface, DWORD Flags, IMoniker *Target, LPCWSTR Location, LPCWSTR Name, DWORD Reserved) { return S_OK; }
static HRESULT WINAPI FrameUpdateHlink(IHlinkFrame *iface, ULONG Id, IMoniker *Target, LPCWSTR Location, LPCWSTR Name) { return S_OK; }

static const IHlinkFrameVtbl FrameVtbl = {
    FrameQI, FrameAddRef, FrameRelease, FrameSetBrowseContext, FrameGetBrowseContext, FrameNavigate, FrameOnNavigate,
    FrameUpdateHlink
};

static HRESULT WINAPI ShowUIQI(IDocHostShowUI *iface, REFIID Iid, VOID **Object) { return HostQuery(Iid, Object); }
static ULONG WINAPI ShowUIAddRef(IDocHostShowUI *iface) { return 2; }
static ULONG WINAPI ShowUIRelease(IDocHostShowUI *iface) { return 1; }
static HRESULT WINAPI ShowUIShowMessage(IDocHostShowUI *iface, HWND Window, LPOLESTR Text, LPOLESTR Caption, DWORD Type,
                                        LPOLESTR HelpFile, DWORD HelpContext, LRESULT *Result)
{
    g_Host.Messages++;
    g_Host.MessageType = Type;
    StringCchCopyW(g_Host.Message, ARRAYSIZE(g_Host.Message), Text ? Text : L"");
    *Result = IDOK;
    return S_OK;
}
static HRESULT WINAPI ShowUIShowHelp(IDocHostShowUI *iface, HWND Window, LPOLESTR HelpFile, UINT Command, DWORD Data,
                                     POINT Mouse, IDispatch *Hit)
{
    return S_FALSE;
}

static const IDocHostShowUIVtbl ShowUIVtbl = { ShowUIQI, ShowUIAddRef, ShowUIRelease, ShowUIShowMessage, ShowUIShowHelp };

static HRESULT WINAPI ManagerQI(INewWindowManager *iface, REFIID Iid, VOID **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_INewWindowManager))
    {
        *Object = iface;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI ManagerAddRef(INewWindowManager *iface) { return 2; }
static ULONG WINAPI ManagerRelease(INewWindowManager *iface) { return 1; }
static HRESULT WINAPI ManagerEvaluateNewWindow(INewWindowManager *iface, LPCWSTR Url, LPCWSTR Name, LPCWSTR Context,
                                               LPCWSTR Features, BOOL Replace, DWORD Flags, DWORD UserActionTime)
{
    g_Host.Evaluations++;
    StringCchCopyW(g_Host.EvaluatedUrl, ARRAYSIZE(g_Host.EvaluatedUrl), Url ? Url : L"(null)");
    StringCchCopyW(g_Host.EvaluatedName, ARRAYSIZE(g_Host.EvaluatedName), Name ? Name : L"(null)");
    StringCchCopyW(g_Host.EvaluatedContext, ARRAYSIZE(g_Host.EvaluatedContext), Context ? Context : L"(null)");
    g_Host.EvaluatedFeatures = Features != NULL;
    g_Host.EvaluatedReplace = Replace;
    g_Host.EvaluatedFlags = Flags;
    g_Host.EvaluatedTime = UserActionTime;
    return g_Host.NewWindowAnswer;
}

static const INewWindowManagerVtbl ManagerVtbl = { ManagerQI, ManagerAddRef, ManagerRelease, ManagerEvaluateNewWindow };

static VOID InitHost(VOID)
{
    ZeroMemory(&g_Host, sizeof(g_Host));
    g_Host.IOleClientSite.lpVtbl = &ClientVtbl;
    g_Host.IServiceProvider.lpVtbl = &ServiceVtbl;
    g_Host.IHlinkFrame.lpVtbl = &FrameVtbl;
    g_Host.IDocHostShowUI.lpVtbl = &ShowUIVtbl;
    g_Host.INewWindowManager.lpVtbl = &ManagerVtbl;
}

static VOID SetSite(IHTMLDocument2 *Document)
{
    IOleObject *Object = NULL;

    IHTMLDocument2_QueryInterface(Document, &IID_IOleObject, (VOID **)&Object);
    ok(Object != NULL, "no IOleObject\n");
    if (!Object)
        return;
    IOleObject_SetClientSite(Object, &g_Host.IOleClientSite);
    IOleObject_Release(Object);
}

static VOID ClearSite(IHTMLDocument2 *Document)
{
    IOleObject *Object = NULL;

    IHTMLDocument2_QueryInterface(Document, &IID_IOleObject, (VOID **)&Object);
    if (!Object)
        return;
    IOleObject_SetClientSite(Object, NULL);
    IOleObject_Release(Object);
}

static VOID WaitNavigation(LONG Before)
{
    while (g_Host.Navigations == Before)
    {
        Pump();
        if (g_Host.Navigations != Before)
            break;
        WaitMessage_();
    }
}

/* ---------------- answering the window's own dialogs ---------------- */

static LONG g_Dialogs;
static INT g_DialogAnswer;
static LPCWSTR g_DialogText;

static LRESULT CALLBACK DialogHook(INT Code, WPARAM WParam, LPARAM LParam)
{
    CWPRETSTRUCT *Info = (CWPRETSTRUCT *)LParam;

    if (Code == HC_ACTION && Info->message == WM_INITDIALOG)
    {
        g_Dialogs++;
        if (g_DialogText)
        {
            HWND Edit = FindWindowExW(Info->hwnd, NULL, L"Edit", NULL);
            if (Edit)
                SetWindowTextW(Edit, g_DialogText);
        }
        PostMessageW(Info->hwnd, WM_COMMAND, MAKEWPARAM(g_DialogAnswer, BN_CLICKED),
                     (LPARAM)GetDlgItem(Info->hwnd, g_DialogAnswer));
    }
    return CallNextHookEx(NULL, Code, WParam, LParam);
}

/* ---------------- document state ---------------- */

static VOID TestDocumentState(VOID)
{
    IHTMLDocument2 *Document = CreateDocument();
    IHTMLDocument3 *Document3 = NULL;
    IDispatchEx *DispatchEx = NULL;
    IHTMLElementCollection *All = NULL;
    VARIANT_BOOL Flag;
    BSTR Value = NULL, Text;
    DISPID Id;
    HRESULT hr;

    if (!Document)
        return;
    LoadText(Document, PlainPage);

    hr = IHTMLDocument2_get_designMode(Document, &Value);
    ok(hr == S_OK && Value && !wcscmp(Value, L"Inherit"), "default designMode %08lx \"%ls\"\n", hr, Value ? Value : L"(null)");
    SysFreeString(Value);
    Text = SysAllocString(L"on");
    hr = IHTMLDocument2_put_designMode(Document, Text);
    SysFreeString(Text);
    ok(hr == S_OK, "put_designMode(on) returned %08lx\n", hr);
    Value = NULL;
    hr = IHTMLDocument2_get_designMode(Document, &Value);
    /* Not confirmed on Windows 11: capitalized like Wine htmldoc.c:HTMLDocument_get_designMode */
    ok(hr == S_OK && Value && !wcscmp(Value, L"On"), "designMode after put(on) %08lx \"%ls\"\n", hr, Value ? Value : L"(null)");
    SysFreeString(Value);
    Text = SysAllocString(L"INHERIT");
    IHTMLDocument2_put_designMode(Document, Text);
    SysFreeString(Text);
    Value = NULL;
    IHTMLDocument2_get_designMode(Document, &Value);
    ok(Value && !wcscmp(Value, L"Inherit"), "designMode after put(INHERIT) \"%ls\"\n", Value ? Value : L"(null)");
    SysFreeString(Value);

    hr = IHTMLDocument2_put_expando(Document, VARIANT_FALSE);
    ok(hr == S_OK, "put_expando(FALSE) returned %08lx\n", hr);
    Flag = VARIANT_TRUE;
    hr = IHTMLDocument2_get_expando(Document, &Flag);
    ok(hr == S_OK && Flag == VARIANT_FALSE, "expando after put(FALSE) %08lx %d\n", hr, Flag);
    IHTMLDocument2_QueryInterface(Document, &IID_IDispatchEx, (VOID **)&DispatchEx);
    ok(DispatchEx != NULL, "no IDispatchEx\n");
    if (DispatchEx)
    {
        Text = SysAllocString(L"lntNewExpando");
        Id = 0;
        hr = IDispatchEx_GetDispID(DispatchEx, Text, fdexNameEnsure, &Id);
        /* Not confirmed on Windows 11: IHTMLDocument2::expando says whether arbitrary variables can be created; Wine htmldoc.c:HTMLDocument_put_expando is a stub */
        ok(hr == DISP_E_UNKNOWNNAME, "GetDispID(fdexNameEnsure) with expando FALSE returned %08lx\n", hr);
        IHTMLDocument2_put_expando(Document, VARIANT_TRUE);
        hr = IDispatchEx_GetDispID(DispatchEx, Text, fdexNameEnsure, &Id);
        ok(hr == S_OK, "GetDispID(fdexNameEnsure) with expando TRUE returned %08lx\n", hr);
        SysFreeString(Text);
        IDispatchEx_Release(DispatchEx);
    }

    hr = IHTMLDocument2_get_all(Document, &All);
    ok(hr == S_OK && All, "get_all returned %08lx\n", hr);
    if (All)
    {
        hr = IHTMLElementCollection_put_length(All, 1);
        /* Not confirmed on Windows 11: Wine htmlelemcol.c:HTMLElementCollection_put_length returns E_NOTIMPL */
        ok(hr == E_NOTIMPL, "collection put_length returned %08lx\n", hr);
        IHTMLElementCollection_Release(All);
    }

    Text = SysAllocString(L"iso-8859-2");
    hr = IHTMLDocument2_put_charset(Document, Text);
    SysFreeString(Text);
    ok(hr == S_OK, "put_charset returned %08lx\n", hr);
    Value = NULL;
    IHTMLDocument2_get_charset(Document, &Value);
    /* Not confirmed on Windows 11: Wine htmldoc.c:HTMLDocument_put_charset ignores the value */
    ok(Value && !wcscmp(Value, L"iso-8859-2"), "charset after put \"%ls\"\n", Value ? Value : L"(null)");
    SysFreeString(Value);
    Text = SysAllocString(L"iso-8859-5");
    hr = IHTMLDocument2_put_defaultCharset(Document, Text);
    SysFreeString(Text);
    ok(hr == S_OK, "put_defaultCharset returned %08lx\n", hr);
    Value = NULL;
    IHTMLDocument2_get_defaultCharset(Document, &Value);
    /* Not confirmed on Windows 11: Wine htmldoc.c:HTMLDocument_put_defaultCharset is a stub */
    ok(Value && !wcscmp(Value, L"iso-8859-5"), "defaultCharset after put \"%ls\"\n", Value ? Value : L"(null)");
    SysFreeString(Value);

    IHTMLDocument2_QueryInterface(Document, &IID_IHTMLDocument3, (VOID **)&Document3);
    ok(Document3 != NULL, "no IHTMLDocument3\n");
    if (Document3)
    {
        hr = IHTMLDocument3_put_enableDownload(Document3, VARIANT_FALSE);
        ok(hr == S_OK, "put_enableDownload returned %08lx\n", hr);
        Flag = VARIANT_TRUE;
        IHTMLDocument3_get_enableDownload(Document3, &Flag);
        ok(Flag == VARIANT_FALSE, "enableDownload after put(FALSE) %d\n", Flag);
        hr = IHTMLDocument3_put_inheritStyleSheets(Document3, VARIANT_FALSE);
        ok(hr == S_OK, "put_inheritStyleSheets returned %08lx\n", hr);
        Flag = VARIANT_TRUE;
        IHTMLDocument3_get_inheritStyleSheets(Document3, &Flag);
        ok(Flag == VARIANT_FALSE, "inheritStyleSheets after put(FALSE) %d\n", Flag);
        Text = SysAllocString(L"http://base.lntweb.test/");
        hr = IHTMLDocument3_put_baseUrl(Document3, Text);
        SysFreeString(Text);
        ok(hr == S_OK, "put_baseUrl returned %08lx\n", hr);
        Value = NULL;
        IHTMLDocument3_get_baseUrl(Document3, &Value);
        /* Not confirmed on Windows 11: Wine htmldoc.c:HTMLDocument3_put_baseUrl is a stub */
        ok(Value && !wcscmp(Value, L"http://base.lntweb.test/"), "baseUrl after put \"%ls\"\n", Value ? Value : L"(null)");
        SysFreeString(Value);
        IHTMLDocument3_Release(Document3);
    }
    IHTMLDocument2_Release(Document);
}

/* ---------------- editing commands and the selection ---------------- */

static VOID TestCommands(VOID)
{
    IHTMLDocument2 *Document = CreateDocument();
    IHTMLSelectionObject *Selection = NULL;
    IHTMLTxtRange *Range = NULL;
    IDispatch *Created = NULL;
    VARIANT Value;
    BSTR Text = NULL, On;
    HRESULT hr;

    if (!Document)
        return;
    LoadText(Document, PlainPage);

    ok(Query(Document, L"bold", 0, &hr) == VARIANT_TRUE && hr == S_OK, "queryCommandSupported(bold) %08lx\n", hr);
    ok(Query(Document, L"JustifyCenter", 0, &hr) == VARIANT_TRUE && hr == S_OK, "queryCommandSupported(JustifyCenter) %08lx\n", hr);
    ok(Query(Document, L"Copy", 0, &hr) == VARIANT_TRUE && hr == S_OK, "queryCommandSupported(Copy) %08lx\n", hr);
    /* Not confirmed on Windows 11: Wine olecmd.c:query_mshtml_copy, query_mshtml_cut and query_mshtml_paste report them enabled */
    ok(Query(Document, L"Copy", 1, &hr) == VARIANT_TRUE && hr == S_OK, "queryCommandEnabled(Copy) in browse mode %08lx\n", hr);
    ok(Query(Document, L"Cut", 1, &hr) == VARIANT_TRUE && hr == S_OK, "queryCommandEnabled(Cut) in browse mode %08lx\n", hr);
    ok(Query(Document, L"Paste", 1, &hr) == VARIANT_TRUE && hr == S_OK, "queryCommandEnabled(Paste) in browse mode %08lx\n", hr);

    On = SysAllocString(L"on");
    IHTMLDocument2_put_designMode(Document, On);
    SysFreeString(On);
    ok(Query(Document, L"selectAll", 1, &hr) == VARIANT_TRUE && hr == S_OK, "queryCommandEnabled(selectAll) %08lx\n", hr);
    ok(Command(Document, L"selectAll", NULL, &hr) == VARIANT_TRUE && hr == S_OK, "execCommand(selectAll) %08lx\n", hr);
    ok(Query(Document, L"bold", 1, &hr) == VARIANT_TRUE && hr == S_OK, "queryCommandEnabled(bold) in design mode %08lx\n", hr);

    hr = IHTMLDocument2_get_selection(Document, &Selection);
    ok(hr == S_OK && Selection, "get_selection returned %08lx\n", hr);
    if (Selection)
    {
        hr = IHTMLSelectionObject_get_type(Selection, &Text);
        /* Not confirmed on Windows 11: Wine selection.c:HTMLSelectionObject_get_type */
        ok(hr == S_OK && Text && !wcscmp(Text, L"Text"), "selection type after selectAll %08lx \"%ls\"\n", hr,
           Text ? Text : L"(null)");
        SysFreeString(Text);
        hr = IHTMLSelectionObject_createRange(Selection, &Created);
        ok(hr == S_OK && Created, "createRange returned %08lx %p\n", hr, Created);
        if (Created)
        {
            IDispatch_QueryInterface(Created, &IID_IHTMLTxtRange, (VOID **)&Range);
            ok(Range != NULL, "createRange gave no IHTMLTxtRange\n");
            if (Range)
            {
                Text = NULL;
                hr = IHTMLTxtRange_get_text(Range, &Text);
                ok(hr == S_OK && Text && !wcscmp(Text, L"plain"), "range text %08lx \"%ls\"\n", hr, Text ? Text : L"(null)");
                SysFreeString(Text);
                IHTMLTxtRange_Release(Range);
            }
            IDispatch_Release(Created);
        }
    }

    ok(Command(Document, L"bold", NULL, &hr) == VARIANT_TRUE && hr == S_OK, "execCommand(bold) %08lx\n", hr);
    /* Not confirmed on Windows 11: Wine editor.c:exec_bold runs Gecko's cmd_bold, which wraps the text in <b> */
    ok(BodyHtmlIs(Document, L"<p id=\"p\"><b>plain</b></p>"), "bold did not wrap the text\n");
    ok(Query(Document, L"bold", 2, &hr) == VARIANT_TRUE && hr == S_OK, "queryCommandState(bold) after bold %08lx\n", hr);
    VariantInit(&Value);
    hr = CommandValue(Document, L"bold", &Value);
    ok(hr == S_OK && V_VT(&Value) == VT_BOOL && V_BOOL(&Value) == VARIANT_TRUE, "queryCommandValue(bold) %08lx vt %d\n", hr,
       V_VT(&Value));
    VariantClear(&Value);
    ok(Command(Document, L"bold", NULL, &hr) == VARIANT_TRUE && BodyHtmlIs(Document, L"<p id=\"p\">plain</p>"),
       "a second bold did not remove it\n");

    ok(Command(Document, L"createLink", L"http://lntweb.test/", &hr) == VARIANT_TRUE && hr == S_OK, "execCommand(createLink) %08lx\n", hr);
    /* Not confirmed on Windows 11: Wine editor.c:exec_hyperlink runs Gecko's cmd_insertLinkNoUI */
    ok(BodyHtmlIs(Document, L"<p id=\"p\"><a href=\"http://lntweb.test/\">plain</a></p>"), "createLink did not link the text\n");
    ok(Command(Document, L"unlink", NULL, &hr) == VARIANT_TRUE && BodyHtmlIs(Document, L"<p id=\"p\">plain</p>"),
       "unlink did not remove the link\n");

    ok(Command(Document, L"justifyCenter", NULL, &hr) == VARIANT_TRUE && hr == S_OK, "execCommand(justifyCenter) %08lx\n", hr);
    ok(Query(Document, L"justifyCenter", 2, &hr) == VARIANT_TRUE, "queryCommandState(justifyCenter) %08lx\n", hr);

    ok(Command(Document, L"fontName", L"Arial", &hr) == VARIANT_TRUE && hr == S_OK, "execCommand(fontName) %08lx\n", hr);
    VariantInit(&Value);
    hr = CommandValue(Document, L"fontName", &Value);
    ok(hr == S_OK && V_VT(&Value) == VT_BSTR && V_BSTR(&Value) && !wcscmp(V_BSTR(&Value), L"Arial"),
       "queryCommandValue(fontName) %08lx vt %d\n", hr, V_VT(&Value));
    VariantClear(&Value);

    ok(Command(Document, L"delete", NULL, &hr) == VARIANT_TRUE && hr == S_OK, "execCommand(delete) %08lx\n", hr);
    ok(BodyTextIs(Document, L""), "delete left text in the body\n");

    LoadText(Document, MixedPage);
    On = SysAllocString(L"on");
    IHTMLDocument2_put_designMode(Document, On);
    SysFreeString(On);
    Command(Document, L"selectAll", NULL, &hr);
    ok(Query(Document, L"bold", 3, &hr) == VARIANT_TRUE && hr == S_OK, "queryCommandIndeterm(bold) on mixed text %08lx\n", hr);
    if (Selection)
        IHTMLSelectionObject_Release(Selection);
    Selection = NULL;
    IHTMLDocument2_get_selection(Document, &Selection);
    if (Selection)
    {
        hr = IHTMLSelectionObject_clear(Selection);
        ok(hr == S_OK, "selection clear returned %08lx\n", hr);
        ok(BodyTextIs(Document, L""), "selection clear left text in the body\n");
        IHTMLSelectionObject_Release(Selection);
    }

    LoadText(Document, StyledPage);
    Command(Document, L"selectAll", NULL, &hr);
    VariantInit(&Value);
    hr = CommandValue(Document, L"FontName", &Value);
    /* Not confirmed on Windows 11: the editing spec answers the computed font-family when no font element sets it */
    ok(hr == S_OK && V_VT(&Value) == VT_BSTR && V_BSTR(&Value) && !wcscmp(V_BSTR(&Value), L"Courier New"),
       "queryCommandValue(FontName) from the paragraph style %08lx vt %d \"%ls\"\n", hr, V_VT(&Value),
       V_VT(&Value) == VT_BSTR && V_BSTR(&Value) ? V_BSTR(&Value) : L"");
    VariantClear(&Value);
    hr = CommandValue(Document, L"FontSize", &Value);
    /* Not confirmed on Windows 11: Wine editor.c:exec_fontsize answers a number; 24px is the legacy size 5 of the editing spec */
    ok(hr == S_OK && V_VT(&Value) != VT_BSTR && SUCCEEDED(VariantChangeType(&Value, &Value, 0, VT_I4)) && V_I4(&Value) == 5,
       "queryCommandValue(FontSize) from the paragraph style %08lx vt %d\n", hr, V_VT(&Value));
    VariantClear(&Value);
    IHTMLDocument2_Release(Document);
}

static BOOL SetClipboardText(HWND Owner, LPCWSTR Text)
{
    SIZE_T Size = (wcslen(Text) + 1) * sizeof(WCHAR);
    HGLOBAL Memory;
    VOID *Target;
    BOOL Done = FALSE;

    if (!OpenClipboard(Owner))
        return FALSE;
    EmptyClipboard();
    Memory = GlobalAlloc(GMEM_MOVEABLE, Size);
    Target = Memory ? GlobalLock(Memory) : NULL;
    if (Target)
    {
        memcpy(Target, Text, Size);
        GlobalUnlock(Memory);
        Done = SetClipboardData(CF_UNICODETEXT, Memory) != NULL;
    }
    if (Memory && !Done)
        GlobalFree(Memory);
    CloseClipboard();
    return Done;
}

static BOOL ClipboardTextIs(LPCWSTR Expected)
{
    HANDLE Data;
    const WCHAR *Text;
    BOOL Same = FALSE;

    if (!OpenClipboard(NULL))
        return FALSE;
    Data = GetClipboardData(CF_UNICODETEXT);
    Text = Data ? GlobalLock(Data) : NULL;
    if (Text)
    {
        Same = !wcscmp(Text, Expected);
        if (!Same)
            trace("clipboard text is \"%ls\"\n", Text);
        GlobalUnlock(Data);
    }
    CloseClipboard();
    return Same;
}

static VOID TestClipboard(VOID)
{
    IHTMLDocument2 *Document = CreateDocument();
    HWND Owner;
    BSTR On;
    HRESULT hr;

    if (!Document)
        return;
    Owner = CreateWindowExW(0, L"STATIC", NULL, 0, 0, 0, 0, 0, NULL, NULL, NULL, NULL);
    ok(Owner != NULL, "CreateWindowEx failed: %lu\n", GetLastError());
    LoadText(Document, PlainPage);
    ok(SetClipboardText(Owner, L"before"), "cannot put text on the clipboard\n");

    Command(Document, L"selectAll", NULL, &hr);
    ok(Command(Document, L"Copy", NULL, &hr) == VARIANT_TRUE && hr == S_OK, "execCommand(Copy) %08lx\n", hr);
    /* Not confirmed on Windows 11: Wine olecmd.c:exec_mshtml_copy copies the selection through Gecko */
    ok(ClipboardTextIs(L"plain"), "Copy did not put the selection text on the clipboard\n");
    ok(IsClipboardFormatAvailable(RegisterClipboardFormatW(L"HTML Format")), "Copy put no HTML Format on the clipboard\n");
    ok(BodyTextIs(Document, L"plain"), "Copy changed the body\n");

    On = SysAllocString(L"on");
    IHTMLDocument2_put_designMode(Document, On);
    SysFreeString(On);
    ok(SetClipboardText(Owner, L"before"), "cannot put text on the clipboard\n");
    Command(Document, L"selectAll", NULL, &hr);
    ok(Command(Document, L"Cut", NULL, &hr) == VARIANT_TRUE && hr == S_OK, "execCommand(Cut) %08lx\n", hr);
    /* Not confirmed on Windows 11: Wine editor.c:editor_exec_cut runs Gecko's cut */
    ok(ClipboardTextIs(L"plain"), "Cut did not put the selection text on the clipboard\n");
    ok(BodyTextIs(Document, L""), "Cut left the selection in the body\n");

    ok(SetClipboardText(Owner, L"pasted"), "cannot put text on the clipboard\n");
    ok(Command(Document, L"Paste", NULL, &hr) == VARIANT_TRUE && hr == S_OK, "execCommand(Paste) %08lx\n", hr);
    /* Not confirmed on Windows 11: Wine editor.c:editor_exec_paste runs Gecko's paste */
    ok(BodyTextIs(Document, L"pasted"), "Paste did not insert the clipboard text\n");

    IHTMLDocument2_Release(Document);
    if (Owner)
        DestroyWindow(Owner);
}

/* ---------------- layout: offsets, hit testing, scrolling ---------------- */

static LONG Offset(IHTMLElement *Element, INT Which)
{
    LONG Value = -12345;

    switch (Which)
    {
        case 0: IHTMLElement_get_offsetLeft(Element, &Value); break;
        case 1: IHTMLElement_get_offsetTop(Element, &Value); break;
        case 2: IHTMLElement_get_offsetWidth(Element, &Value); break;
        default: IHTMLElement_get_offsetHeight(Element, &Value); break;
    }
    return Value;
}

static BOOL HitIs(IHTMLDocument2 *Document, LONG X, LONG Y, LPCWSTR Id)
{
    IHTMLElement *Expected = ElementById(Document, Id), *Hit = NULL;
    BSTR HitId = NULL;
    BOOL Same;

    IHTMLDocument2_elementFromPoint(Document, X, Y, &Hit);
    Same = Expected && SameObject((IUnknown *)Hit, (IUnknown *)Expected);
    if (!Same && Hit)
    {
        IHTMLElement_get_id(Hit, &HitId);
        trace("elementFromPoint(%ld, %ld) hit \"%ls\"\n", X, Y, HitId ? HitId : L"(null)");
        SysFreeString(HitId);
    }
    if (Hit)
        IHTMLElement_Release(Hit);
    if (Expected)
        IHTMLElement_Release(Expected);
    return Same;
}

static VOID TestLayout(VOID)
{
    IHTMLDocument2 *Document = CreateDocument();
    IHTMLElement *A, *B, *Parent = NULL, *Hit = NULL, *Target, *BodyElement, *TextEdit = NULL;
    VARIANT Start;
    VARIANT_BOOL Flag;
    HRESULT hr;

    if (!Document)
        return;
    LoadText(Document, LayoutPage);
    A = ElementById(Document, L"a");
    B = ElementById(Document, L"b");
    if (A && B)
    {
        ok(Offset(A, 0) == 30 && Offset(A, 1) == 40, "a offset %ld,%ld\n", Offset(A, 0), Offset(A, 1));
        ok(Offset(A, 2) == 210 && Offset(A, 3) == 60, "a offset size %ldx%ld\n", Offset(A, 2), Offset(A, 3));
        ok(Offset(B, 0) == 10 && Offset(B, 1) == 4, "b offset %ld,%ld\n", Offset(B, 0), Offset(B, 1));
        ok(Offset(B, 2) == 20 && Offset(B, 3) == 10, "b offset size %ldx%ld\n", Offset(B, 2), Offset(B, 3));
        hr = IHTMLElement_get_offsetParent(B, &Parent);
        ok(hr == S_OK && SameObject((IUnknown *)Parent, (IUnknown *)A), "b offsetParent %08lx is not a\n", hr);
        if (Parent)
            IHTMLElement_Release(Parent);

        hr = IHTMLDocument2_elementFromPoint(Document, 47, 52, &Hit);
        ok(hr == S_OK && SameObject((IUnknown *)Hit, (IUnknown *)B), "elementFromPoint(47, 52) %08lx is not b\n", hr);
        if (Hit)
            IHTMLElement_Release(Hit);
        Hit = NULL;
        hr = IHTMLDocument2_elementFromPoint(Document, 100, 90, &Hit);
        ok(hr == S_OK && SameObject((IUnknown *)Hit, (IUnknown *)A), "elementFromPoint(100, 90) %08lx is not a\n", hr);
        if (Hit)
            IHTMLElement_Release(Hit);
    }

    BodyElement = Body(Document);
    if (BodyElement && B)
    {
        Flag = VARIANT_FALSE;
        hr = IHTMLElement_get_isTextEdit(BodyElement, &Flag);
        /* Not confirmed on Windows 11: Wine htmlbody.c:HTMLBodyElement_is_text_edit */
        ok(hr == S_OK && Flag == VARIANT_TRUE, "body isTextEdit %08lx %d\n", hr, Flag);
        hr = IHTMLElement_get_parentTextEdit(B, &TextEdit);
        ok(hr == S_OK && SameObject((IUnknown *)TextEdit, (IUnknown *)BodyElement), "b parentTextEdit %08lx is not body\n", hr);
        if (TextEdit)
            IHTMLElement_Release(TextEdit);
    }
    if (BodyElement)
        IHTMLElement_Release(BodyElement);
    if (A)
        IHTMLElement_Release(A);
    if (B)
        IHTMLElement_Release(B);

    LoadText(Document, StackPage);
    ok(HitIs(Document, 50, 50, L"high"), "elementFromPoint(50, 50) is not the box with the higher z-index\n");
    ok(HitIs(Document, 50, 220, L"over"), "elementFromPoint(50, 220) is not the positioned box over the later block\n");
    ok(HitIs(Document, 250, 220, L"flow"), "elementFromPoint(250, 220) is not the block over the negative z-index box\n");

    LoadText(Document, TallPage);
    Target = ElementById(Document, L"t");
    if (Target)
    {
        V_VT(&Start) = VT_BOOL;
        V_BOOL(&Start) = VARIANT_TRUE;
        hr = IHTMLElement_scrollIntoView(Target, Start);
        ok(hr == S_OK, "scrollIntoView returned %08lx\n", hr);
        ok(ScrollTop(Document) == 2000, "pageYOffset after scrollIntoView is %ld\n", ScrollTop(Document));
        IHTMLElement_Release(Target);
    }
    IHTMLDocument2_Release(Document);
}

/* ---------------- the window: frames, opener, status, dialogs ---------------- */

static VOID TestWindow(VOID)
{
    IHTMLDocument2 *Document = CreateDocument();
    IHTMLWindow2 *Window = NULL;
    IHTMLFramesCollection2 *Frames = NULL;
    IUnknown *Enumerator = NULL;
    IEnumVARIANT *Items = NULL;
    VARIANT Index, First, ByName, Opener, Got[3];
    ULONG Fetched = 0;
    VARIANT_BOOL Confirmed;
    LONG Length = -1;
    BSTR Text, Value = NULL;
    HHOOK Hook;
    HRESULT hr;

    if (!Document)
        return;
    LoadText(Document, FramePage);
    IHTMLDocument2_get_parentWindow(Document, &Window);
    ok(Window != NULL, "no window\n");
    if (!Window)
        goto Done;

    hr = IHTMLWindow2_get_length(Window, &Length);
    ok(hr == S_OK && Length == 2, "window length %08lx %ld\n", hr, Length);
    hr = IHTMLDocument2_get_frames(Document, &Frames);
    ok(hr == S_OK && Frames, "get_frames returned %08lx\n", hr);
    if (Frames)
    {
        Length = -1;
        hr = IHTMLFramesCollection2_get_length(Frames, &Length);
        ok(hr == S_OK && Length == 2, "frames length %08lx %ld\n", hr, Length);
        IHTMLFramesCollection2_Release(Frames);
    }
    V_VT(&Index) = VT_I4;
    V_I4(&Index) = 0;
    VariantInit(&First);
    hr = IHTMLWindow2_item(Window, &Index, &First);
    ok(hr == S_OK && V_VT(&First) == VT_DISPATCH && V_DISPATCH(&First), "item(0) %08lx vt %d\n", hr, V_VT(&First));
    V_VT(&Index) = VT_BSTR;
    V_BSTR(&Index) = SysAllocString(L"first");
    VariantInit(&ByName);
    hr = IHTMLWindow2_item(Window, &Index, &ByName);
    ok(hr == S_OK && V_VT(&ByName) == VT_DISPATCH && V_VT(&First) == VT_DISPATCH &&
       SameObject((IUnknown *)V_DISPATCH(&ByName), (IUnknown *)V_DISPATCH(&First)), "item(\"first\") %08lx is not item(0)\n", hr);
    VariantClear(&Index);
    VariantClear(&ByName);
    VariantClear(&First);
    V_VT(&Index) = VT_I4;
    V_I4(&Index) = 7;
    VariantInit(&First);
    hr = IHTMLWindow2_item(Window, &Index, &First);
    /* Not confirmed on Windows 11: Wine htmlwindow.c:HTMLWindow2_item fails for a missing frame */
    ok(FAILED(hr), "item(7) returned %08lx\n", hr);
    VariantClear(&First);

    hr = IHTMLWindow2_get__newEnum(Window, &Enumerator);
    ok(hr == S_OK && Enumerator, "get__newEnum returned %08lx\n", hr);
    if (Enumerator)
    {
        IUnknown_QueryInterface(Enumerator, &IID_IEnumVARIANT, (VOID **)&Items);
        ok(Items != NULL, "_newEnum gave no IEnumVARIANT\n");
        if (Items)
        {
            hr = IEnumVARIANT_Next(Items, 3, Got, &Fetched);
            ok(hr == S_FALSE && Fetched == 2, "_newEnum Next returned %08lx, %lu items\n", hr, Fetched);
            while (Fetched)
                VariantClear(&Got[--Fetched]);
            IEnumVARIANT_Release(Items);
        }
        IUnknown_Release(Enumerator);
    }

    V_VT(&Opener) = VT_I4;
    V_I4(&Opener) = 42;
    hr = IHTMLWindow2_put_opener(Window, Opener);
    ok(hr == S_OK, "put_opener returned %08lx\n", hr);
    VariantInit(&Opener);
    hr = IHTMLWindow2_get_opener(Window, &Opener);
    ok(hr == S_OK && SUCCEEDED(VariantChangeType(&Opener, &Opener, 0, VT_I4)) && V_I4(&Opener) == 42,
       "opener after put(42) %08lx vt %d\n", hr, V_VT(&Opener));
    VariantClear(&Opener);

    Text = SysAllocString(L"busy");
    hr = IHTMLWindow2_put_status(Window, Text);
    SysFreeString(Text);
    ok(hr == S_OK, "put_status returned %08lx\n", hr);
    IHTMLWindow2_get_status(Window, &Value);
    /* Not confirmed on Windows 11: Wine htmlwindow.c:HTMLWindow2_put_status drops it */
    ok(Value && !wcscmp(Value, L"busy"), "status after put \"%ls\"\n", Value ? Value : L"(null)");
    SysFreeString(Value);
    Value = NULL;
    Text = SysAllocString(L"idle");
    hr = IHTMLWindow2_put_defaultStatus(Window, Text);
    SysFreeString(Text);
    ok(hr == S_OK, "put_defaultStatus returned %08lx\n", hr);
    IHTMLWindow2_get_defaultStatus(Window, &Value);
    ok(Value && !wcscmp(Value, L"idle"), "defaultStatus after put \"%ls\"\n", Value ? Value : L"(null)");
    SysFreeString(Value);

    Hook = SetWindowsHookExW(WH_CALLWNDPROCRET, DialogHook, NULL, GetCurrentThreadId());
    ok(Hook != NULL, "SetWindowsHookEx returned NULL\n");
    g_Dialogs = 0;
    g_DialogAnswer = IDCANCEL;
    g_DialogText = NULL;
    Confirmed = VARIANT_TRUE;
    Text = SysAllocString(L"sure?");
    hr = IHTMLWindow2_confirm(Window, Text, &Confirmed);
    SysFreeString(Text);
    /* Not confirmed on Windows 11: Wine htmlwindow.c:HTMLWindow2_confirm asks with MessageBoxW */
    ok(hr == S_OK && Confirmed == VARIANT_FALSE && g_Dialogs == 1, "confirm cancelled %08lx %d, %ld dialogs\n", hr, Confirmed,
       g_Dialogs);
    g_Dialogs = 0;
    g_DialogAnswer = IDOK;
    g_DialogText = L"typed";
    Text = SysAllocString(L"name?");
    VariantInit(&Opener);
    hr = IHTMLWindow2_prompt(Window, Text, NULL, &Opener);
    SysFreeString(Text);
    /* Not confirmed on Windows 11: Wine htmlwindow.c:HTMLWindow2_prompt shows its own prompt dialog */
    ok(hr == S_OK && V_VT(&Opener) == VT_BSTR && V_BSTR(&Opener) && !wcscmp(V_BSTR(&Opener), L"typed") && g_Dialogs == 1,
       "prompt answered %08lx vt %d, %ld dialogs\n", hr, V_VT(&Opener), g_Dialogs);
    VariantClear(&Opener);
    g_DialogText = NULL;
    g_DialogAnswer = IDCANCEL;

    InitHost();
    SetSite(Document);
    Confirmed = VARIANT_FALSE;
    Text = SysAllocString(L"host?");
    hr = IHTMLWindow2_confirm(Window, Text, &Confirmed);
    SysFreeString(Text);
    ok(hr == S_OK && Confirmed == VARIANT_TRUE && g_Host.Messages == 1 && !wcscmp(g_Host.Message, L"host?"),
       "confirm through IDocHostShowUI %08lx %d, %ld messages \"%ls\"\n", hr, Confirmed, g_Host.Messages, g_Host.Message);
    ok((g_Host.MessageType & MB_TYPEMASK) == MB_OKCANCEL, "confirm message type %08lx\n", g_Host.MessageType);
    if (Hook)
        UnhookWindowsHookEx(Hook);
    ClearSite(Document);
    IHTMLWindow2_Release(Window);
Done:
    IHTMLDocument2_Release(Document);
}

static const CHAR ScriptedInputPage[] =
    "<html><body><input id=in><input id=box type=checkbox>"
    "<script>document.getElementById('in').value = 'typed'; document.getElementById('box').checked = true;</script></body></html>";

static VOID TestRenderKeepsAttributes(VOID)
{
    IHTMLDocument2 *Document = CreateDocument();
    IHTMLInputElement *Input = NULL;
    IHTMLElement *Element;
    VARIANT_BOOL Checked = VARIANT_FALSE;
    BSTR Value = NULL;
    HRESULT hr;

    if (!Document)
        return;
    LoadText(Document, ScriptedInputPage);

    Element = ElementById(Document, L"in");
    if (Element)
    {
        IHTMLElement_QueryInterface(Element, &IID_IHTMLInputElement, (VOID **)&Input);
        ok(Input != NULL, "no IHTMLInputElement\n");
        if (Input)
        {
            hr = IHTMLInputElement_get_value(Input, &Value);
            ok(hr == S_OK && Value && !wcscmp(Value, L"typed"), "value %08lx \"%ls\"\n", hr, Value ? Value : L"(null)");
            SysFreeString(Value);
            Value = (BSTR)(ULONG_PTR)1;
            hr = IHTMLInputElement_get_defaultValue(Input, &Value);
            ok(hr == S_OK && !Value, "defaultValue %08lx \"%ls\"\n", hr, Value ? Value : L"(null)");
            SysFreeString(Value);
            IHTMLInputElement_Release(Input);
            Input = NULL;
        }
        IHTMLElement_Release(Element);
    }

    Element = ElementById(Document, L"box");
    if (Element)
    {
        IHTMLElement_QueryInterface(Element, &IID_IHTMLInputElement, (VOID **)&Input);
        if (Input)
        {
            hr = IHTMLInputElement_get_checked(Input, &Checked);
            ok(hr == S_OK && Checked == VARIANT_TRUE, "checked %08lx %d\n", hr, Checked);
            Checked = VARIANT_TRUE;
            hr = IHTMLInputElement_get_defaultChecked(Input, &Checked);
            ok(hr == S_OK && Checked == VARIANT_FALSE, "defaultChecked %08lx %d\n", hr, Checked);
            IHTMLInputElement_Release(Input);
        }
        IHTMLElement_Release(Element);
    }
    IHTMLDocument2_Release(Document);
}

static VOID TestOpenWindow(VOID)
{
    IHTMLDocument2 *Document = CreateDocument();
    IHTMLWindow2 *Window = NULL, *Opened = (IHTMLWindow2 *)(ULONG_PTR)0xdeadbeef;
    BSTR Url, Name;
    HRESULT hr;

    if (!Document)
        return;
    LoadText(Document, PlainPage);
    InitHost();
    SetSite(Document);
    g_Host.NewWindowAnswer = E_FAIL;
    IHTMLDocument2_get_parentWindow(Document, &Window);
    ok(Window != NULL, "no window\n");
    if (!Window)
        goto Done;
    Url = SysAllocString(L"about:blank");
    Name = SysAllocString(L"test");
    hr = IHTMLWindow2_open(Window, Url, Name, NULL, VARIANT_FALSE, &Opened);
    SysFreeString(Url);
    SysFreeString(Name);
    ok(hr == S_OK, "open returned %08lx\n", hr);
    ok(Opened == NULL, "a blocked open returned window %p\n", Opened);
    if (SUCCEEDED(hr) && Opened && Opened != (IHTMLWindow2 *)(ULONG_PTR)0xdeadbeef)
        IHTMLWindow2_Release(Opened);
    ok(g_Host.Evaluations == 1, "EvaluateNewWindow called %ld times\n", g_Host.Evaluations);
    ok(!wcscmp(g_Host.EvaluatedUrl, L"about:blank"), "EvaluateNewWindow url \"%ls\"\n", g_Host.EvaluatedUrl);
    ok(!wcscmp(g_Host.EvaluatedName, L"test"), "EvaluateNewWindow name \"%ls\"\n", g_Host.EvaluatedName);
    ok(!wcscmp(g_Host.EvaluatedContext, L"about:blank"), "EvaluateNewWindow context \"%ls\"\n", g_Host.EvaluatedContext);
    ok(!g_Host.EvaluatedFeatures, "EvaluateNewWindow got features\n");
    ok(!g_Host.EvaluatedReplace, "EvaluateNewWindow replace %d\n", g_Host.EvaluatedReplace);
    ok(g_Host.EvaluatedFlags == NWMF_FIRST, "EvaluateNewWindow flags %08lx\n", g_Host.EvaluatedFlags);
    ok(g_Host.EvaluatedTime == 0, "EvaluateNewWindow user action time %lu\n", g_Host.EvaluatedTime);
    hr = Exec(Document, L"document.title = 'after'");
    ok(hr == S_OK, "execScript returned %08lx\n", hr);
    Pump();
    ok(g_Host.Navigations == 0, "a blocked open navigated %ld times, last to \"%ls\"\n", g_Host.Navigations, g_Host.NavigatedTo);
    IHTMLWindow2_Release(Window);
Done:
    ClearSite(Document);
    IHTMLDocument2_Release(Document);
}

/* ---------------- http documents: cookies, domain, referrer, location parts ---------------- */

static BOOL CookieHas(IHTMLDocument2 *Document, LPCWSTR Part)
{
    BSTR Cookie = NULL;
    BOOL Found;

    if (FAILED(IHTMLDocument2_get_cookie(Document, &Cookie)))
        return FALSE;
    Found = Cookie && wcsstr(Cookie, Part) != NULL;
    SysFreeString(Cookie);
    return Found;
}

static VOID PutCookie(IHTMLDocument2 *Document, LPCWSTR Value, HRESULT *Status)
{
    BSTR Text = SysAllocString(Value);

    *Status = IHTMLDocument2_put_cookie(Document, Text);
    SysFreeString(Text);
}

static VOID CheckLocationPut(IHTMLDocument2 *Document, INT Which, LPCWSTR Value, LPCWSTR Expected)
{
    IHTMLLocation *Location = NULL;
    BSTR Text = SysAllocString(Value);
    LONG Before = g_Host.Navigations;
    HRESULT hr;

    IHTMLDocument2_get_location(Document, &Location);
    ok(Location != NULL, "no location\n");
    if (!Location)
    {
        SysFreeString(Text);
        return;
    }
    switch (Which)
    {
        case 0: hr = IHTMLLocation_put_protocol(Location, Text); break;
        case 1: hr = IHTMLLocation_put_host(Location, Text); break;
        case 2: hr = IHTMLLocation_put_hostname(Location, Text); break;
        case 3: hr = IHTMLLocation_put_port(Location, Text); break;
        case 4: hr = IHTMLLocation_put_pathname(Location, Text); break;
        default: hr = IHTMLLocation_put_search(Location, Text); break;
    }
    SysFreeString(Text);
    IHTMLLocation_Release(Location);
    ok(hr == S_OK, "location put %d (%ls) returned %08lx\n", Which, Value, hr);
    if (FAILED(hr))
        return;
    WaitNavigation(Before);
    ok(!wcscmp(g_Host.NavigatedTo, Expected), "location put %d (%ls) navigated to \"%ls\", expected \"%ls\"\n", Which, Value,
       g_Host.NavigatedTo, Expected);
}

static VOID TestHttp(VOID)
{
    IInternetSession *Session = RegisterFakeHttp();
    IHTMLDocument2 *Document, *Second;
    WCHAR Friendly[MAX_PATH];
    DWORD Length;
    BSTR Value = NULL, Text;
    HRESULT hr;

    Document = CreateDocument();
    if (!Document)
        goto Done;
    InitHost();
    SetSite(Document);
    LoadUrl(Document, L"http://www.lntweb.test/a.html");
    ok(TitleIs(Document, L"a"), "the fake http page did not load\n");

    PutCookie(Document, L"lntmembers=one", &hr);
    ok(hr == S_OK, "put_cookie(one) returned %08lx\n", hr);
    /* Not confirmed on Windows 11: Wine htmldoc.c:HTMLDocument_get_cookie reads InternetGetCookieExW */
    ok(CookieHas(Document, L"lntmembers=one"), "cookie lacks lntmembers=one\n");
    PutCookie(Document, L"lntmembers=two", &hr);
    ok(CookieHas(Document, L"lntmembers=two") && !CookieHas(Document, L"lntmembers=one"), "cookie was not replaced\n");
    PutCookie(Document, L"lntmembers=; expires=Thu, 01 Jan 1970 00:00:00 GMT", &hr);
    Value = SysAllocString(L"unset");
    Text = Value;
    hr = IHTMLDocument2_get_cookie(Document, &Value);
    /* Not confirmed on Windows 11: Wine htmldoc.c:HTMLDocument_get_cookie answers NULL when InternetGetCookieExW finds none */
    ok(hr == S_OK && !Value, "get_cookie with no cookie %08lx \"%ls\"\n", hr, Value ? Value : L"(null)");
    if (Value != Text)
        SysFreeString(Value);
    SysFreeString(Text);
    Value = NULL;

    Text = SysAllocString(L"lntweb.test");
    hr = IHTMLDocument2_put_domain(Document, Text);
    SysFreeString(Text);
    ok(hr == S_OK, "put_domain(lntweb.test) returned %08lx\n", hr);
    IHTMLDocument2_get_domain(Document, &Value);
    /* Not confirmed on Windows 11: Wine htmldoc.c:HTMLDocument_put_domain relies on Gecko's suffix rule */
    ok(Value && !wcscmp(Value, L"lntweb.test"), "domain after put \"%ls\"\n", Value ? Value : L"(null)");
    SysFreeString(Value);
    Text = SysAllocString(L"example.org");
    hr = IHTMLDocument2_put_domain(Document, Text);
    SysFreeString(Text);
    ok(hr == E_INVALIDARG, "put_domain(example.org) returned %08lx\n", hr);

    CheckLocationPut(Document, 0, L"https:", L"https://www.lntweb.test/a.html");
    CheckLocationPut(Document, 1, L"other.lntweb.test:81", L"http://other.lntweb.test:81/a.html");
    CheckLocationPut(Document, 2, L"other.lntweb.test", L"http://other.lntweb.test/a.html");
    CheckLocationPut(Document, 3, L"8080", L"http://www.lntweb.test:8080/a.html");
    CheckLocationPut(Document, 4, L"/b.html", L"http://www.lntweb.test/b.html");
    CheckLocationPut(Document, 5, L"?q=1", L"http://www.lntweb.test/a.html?q=1");
    ClearSite(Document);
    IHTMLDocument2_Release(Document);

    Second = CreateDocument();
    if (!Second)
        goto Done;
    LoadUrl(Second, L"http://www.lntweb.test/a.html");
    hr = Exec(Second, L"location.href = 'b.html'");
    ok(hr == S_OK, "navigating to b.html returned %08lx\n", hr);
    for (;;)
    {
        Pump();
        if (TitleIs(Second, L"b") && ReadyState((IUnknown *)Second) == READYSTATE_COMPLETE)
            break;
        WaitMessage_();
    }
    Value = NULL;
    hr = IHTMLDocument2_get_referrer(Second, &Value);
    /* Not confirmed on Windows 11: Wine htmldoc.c:HTMLDocument_get_referrer answers Gecko's referrer */
    ok(hr == S_OK && Value && !wcscmp(Value, L"http://www.lntweb.test/a.html"), "referrer after navigation %08lx \"%ls\"\n", hr,
       Value ? Value : L"(null)");
    SysFreeString(Value);

    hr = Exec(Second, L"var f = document.createElement('form'); f.method = 'post'; f.action = 'a.html';"
                      L"var i = document.createElement('input'); i.name = 'q'; i.value = '1'; f.appendChild(i);"
                      L"document.body.appendChild(f); f.submit();");
    ok(hr == S_OK, "submitting the form returned %08lx\n", hr);
    for (;;)
    {
        Pump();
        if (TitleIs(Second, L"a") && ReadyState((IUnknown *)Second) == READYSTATE_COMPLETE)
            break;
        WaitMessage_();
    }
    ok(g_LastVerb == BINDVERB_POST, "a form posted with no hyperlink frame was sent with verb %lu\n", g_LastVerb);
    ok(!strcmp(g_LastBody, "q=1"), "a form posted with no hyperlink frame sent the body \"%s\"\n", g_LastBody);
    IHTMLDocument2_Release(Second);

    Second = CreateDocument();
    if (!Second)
        goto Done;
    LoadUrl(Second, L"http://www.lntweb.test/a.txt");
    Length = ARRAYSIZE(Friendly);
    if (FAILED(AssocQueryStringW(ASSOCF_NOTRUNCATE, ASSOCSTR_FRIENDLYDOCNAME, L".txt", NULL, Friendly, &Length)))
        Friendly[0] = 0;
    Value = NULL;
    hr = IHTMLDocument2_get_mimeType(Second, &Value);
    /* Not confirmed on Windows 11: Wine htmldoc.c:HTMLDocument_get_mimeType names the content type the binding reported */
    ok(hr == S_OK && Value && Friendly[0] && !wcscmp(Value, Friendly), "mimeType of a text/plain binding %08lx \"%ls\", expected \"%ls\"\n",
       hr, Value ? Value : L"(null)", Friendly);
    SysFreeString(Value);
    IHTMLDocument2_Release(Second);
Done:
    UnregisterFakeHttp(Session);
}

/* ---------------- file documents: dates and size ---------------- */

static BOOL LocalTime(WORD Year, WORD Month, WORD Day, WORD Hour, WORD Minute, WORD Second, FILETIME *Time)
{
    SYSTEMTIME System = { Year, Month, 0, Day, Hour, Minute, Second, 0 };
    FILETIME Local;

    return SystemTimeToFileTime(&System, &Local) && LocalFileTimeToFileTime(&Local, Time);
}

static VOID CheckString(HRESULT hr, BSTR Value, LPCWSTR Expected, PCSTR What)
{
    ok(hr == S_OK && Value && !wcscmp(Value, Expected), "%s %08lx \"%ls\", expected \"%ls\"\n", What, hr,
       Value ? Value : L"(null)", Expected);
    SysFreeString(Value);
}

static VOID TestFile(VOID)
{
    IHTMLDocument2 *Document;
    WCHAR Path[MAX_PATH], Url[MAX_PATH + 16], Size[16];
    DWORD Length = ARRAYSIZE(Url), Written;
    FILETIME Created, Modified;
    HANDLE File;
    BSTR Value;
    HRESULT hr;

    GetTempPathW(MAX_PATH, Path);
    StringCchCatW(Path, MAX_PATH, L"lntmembers.htm");
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "cannot create %ls\n", Path);
    if (File == INVALID_HANDLE_VALUE)
        return;
    WriteFile(File, FilePage, (DWORD)strlen(FilePage), &Written, NULL);
    ok(LocalTime(2000, 1, 2, 3, 4, 5, &Created) && LocalTime(2001, 2, 3, 4, 5, 6, &Modified), "cannot build file times\n");
    ok(SetFileTime(File, &Created, NULL, &Modified), "SetFileTime failed: %lu\n", GetLastError());
    CloseHandle(File);
    if (FAILED(UrlCreateFromPathW(Path, Url, &Length, 0)))
        return;

    Document = CreateDocument();
    if (!Document)
        goto Done;
    LoadUrl(Document, Url);

    Value = NULL;
    hr = IHTMLDocument2_get_lastModified(Document, &Value);
    /* Not confirmed on Windows 11: Wine htmldoc.c:HTMLDocument_get_lastModified answers Gecko's file date */
    CheckString(hr, Value, L"02/03/2001 04:05:06", "lastModified");
    Value = NULL;
    hr = IHTMLDocument2_get_fileModifiedDate(Document, &Value);
    /* Not confirmed on Windows 11: no Wine implementation, the date part of Gecko's lastModified format */
    CheckString(hr, Value, L"02/03/2001", "fileModifiedDate");
    Value = NULL;
    hr = IHTMLDocument2_get_fileCreatedDate(Document, &Value);
    /* Not confirmed on Windows 11: no Wine implementation, the date part of Gecko's lastModified format */
    CheckString(hr, Value, L"01/02/2000", "fileCreatedDate");
    Value = NULL;
    hr = IHTMLDocument2_get_fileSize(Document, &Value);
    StringCchPrintfW(Size, ARRAYSIZE(Size), L"%u", (UINT)strlen(FilePage));
    CheckString(hr, Value, Size, "fileSize");
    IHTMLDocument2_Release(Document);
Done:
    DeleteFileW(Path);
}

/* ---------------- markup services ---------------- */

static LONG ElementCount(IHTMLDocument2 *Document)
{
    IHTMLElementCollection *All = NULL;
    LONG Count = -1;
    HRESULT hr;

    hr = IHTMLDocument2_get_all(Document, &All);
    ok(hr == S_OK && All, "get_all returned %08lx\n", hr);
    if (!All)
        return -1;
    hr = IHTMLElementCollection_get_length(All, &Count);
    ok(hr == S_OK, "get_length returned %08lx\n", hr);
    IHTMLElementCollection_Release(All);
    return Count;
}

static VOID TestMarkupServices(VOID)
{
    IHTMLDocument2 *Document = CreateDocument(), *Markup = NULL, *Owning = NULL;
    IMarkupServices *Services = NULL;
    IMarkupContainer *Container = NULL;
    IHTMLLocation *Location = NULL;
    IHTMLElement *Element = (IHTMLElement *)(ULONG_PTR)1;
    IUnknown *Unknown;
    BSTR Text = NULL;
    LONG Before;
    HRESULT hr;

    if (!Document)
        return;
    LoadText(Document, PlainPage);

    /* htmldoc.c:test_MarkupServices, test_MarkupContainer and test_MarkupServices_ParseString pass on Windows */
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IMarkupServices, (VOID **)&Services);
    ok(hr == S_OK && Services, "QueryInterface(IMarkupServices) returned %08lx\n", hr);
    if (!Services)
    {
        IHTMLDocument2_Release(Document);
        return;
    }

    hr = IMarkupServices_CreateMarkupContainer(Services, &Container);
    ok(hr == S_OK && Container, "CreateMarkupContainer returned %08lx\n", hr);
    if (Container)
    {
        hr = IMarkupContainer_QueryInterface(Container, &IID_IHTMLDocument2, (VOID **)&Markup);
        ok(hr == S_OK && Markup, "QueryInterface(IHTMLDocument2) on the container returned %08lx\n", hr);
        if (Markup)
        {
            hr = IHTMLDocument2_get_location(Markup, &Location);
            ok(hr == E_UNEXPECTED && !Location, "get_location on the container returned %08lx %p\n", hr, Location);
            hr = IHTMLDocument2_get_body(Markup, &Element);
            ok(hr == S_OK && !Element, "get_body on the empty container returned %08lx %p\n", hr, Element);
            ok(ElementCount(Markup) == 0, "the empty container has elements\n");
            Unknown = (IUnknown *)(ULONG_PTR)1;
            hr = IHTMLDocument2_QueryInterface(Markup, &IID_IInternetSecurityManager, (VOID **)&Unknown);
            ok(hr == E_NOINTERFACE && !Unknown, "QueryInterface(IInternetSecurityManager) returned %08lx\n", hr);
            Unknown = (IUnknown *)(ULONG_PTR)1;
            hr = IHTMLDocument2_QueryInterface(Markup, &IID_ITargetContainer, (VOID **)&Unknown);
            ok(hr == E_NOINTERFACE && !Unknown, "QueryInterface(ITargetContainer) returned %08lx\n", hr);
            Unknown = (IUnknown *)(ULONG_PTR)1;
            hr = IHTMLDocument2_QueryInterface(Markup, &IID_ICustomDoc, (VOID **)&Unknown);
            ok(hr == E_NOINTERFACE && !Unknown, "QueryInterface(ICustomDoc) returned %08lx\n", hr);
            Unknown = (IUnknown *)(ULONG_PTR)1;
            hr = IHTMLDocument2_QueryInterface(Markup, &IID_IHTMLDOMNode, (VOID **)&Unknown);
            ok(hr == E_NOINTERFACE && !Unknown, "QueryInterface(IHTMLDOMNode) returned %08lx\n", hr);
            IHTMLDocument2_Release(Markup);
            Markup = NULL;
        }
        IMarkupContainer_Release(Container);
        Container = NULL;
    }

    Before = ElementCount(Document);
    hr = IMarkupServices_ParseString(Services, (OLECHAR *)L"<div>Hello World</div>", 0, &Container, NULL, NULL);
    ok(hr == S_OK && Container, "ParseString returned %08lx\n", hr);
    if (Container)
    {
        hr = IMarkupContainer_OwningDoc(Container, &Owning);
        /* Not confirmed on Windows 11: the owning document of a parsed container is the document that parsed it */
        ok(hr == S_OK && Owning, "OwningDoc returned %08lx\n", hr);
        if (Owning)
            IHTMLDocument2_Release(Owning);
        IMarkupContainer_QueryInterface(Container, &IID_IHTMLDocument2, (VOID **)&Markup);
        ok(Markup != NULL, "no IHTMLDocument2 on the parsed container\n");
        if (Markup)
        {
            ok(ElementCount(Markup) == 5, "the parsed container has %ld elements\n", ElementCount(Markup));
            ok(ElementCount(Document) == Before, "the parsed markup reached the document\n");
            Element = NULL;
            hr = IHTMLDocument2_get_body(Markup, &Element);
            ok(hr == S_OK && Element, "get_body on the parsed container returned %08lx\n", hr);
            if (Element)
            {
                hr = IHTMLElement_get_innerText(Element, &Text);
                ok(hr == S_OK && Text && !wcscmp(Text, L"Hello World"), "body innerText %08lx \"%ls\"\n", hr,
                   Text ? Text : L"(null)");
                SysFreeString(Text);
                IHTMLElement_Release(Element);
            }
            IHTMLDocument2_Release(Markup);
        }
        IMarkupContainer_Release(Container);
    }

    IMarkupServices_Release(Services);
    IHTMLDocument2_Release(Document);
}

START_TEST(DocumentMembers)
{
    OleInitialize(NULL);
    TestDocumentState();
    TestRenderKeepsAttributes();
    TestCommands();
    TestClipboard();
    TestLayout();
    TestWindow();
    TestOpenWindow();
    TestHttp();
    TestFile();
    TestMarkupServices();
    OleUninitialize();
}
