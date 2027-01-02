/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     CLSID_HTMLDocument without Wine Gecko: creation, loading from a stream and a moniker,
 *              in-place activation, script and window.external, script errors with a long page URL and
 *              long messages (from fix/mshtml-lntweb fad33b2d5bc)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <objsafe.h>
#include <exdispid.h>
#include <mshtml.h>
#include <mshtmdid.h>
#include <mshtmhst.h>
#include <urlmon.h>
#include <wininet.h>
#include <shlwapi.h>
#include <strsafe.h>

#ifdef __LIBERNT__
#define APITEST_RECT LPRECT
#else
#define APITEST_RECT LPCRECT
#endif
#define CGID_DOC_HOST_COMMAND_HANDLER_DATA1 0xf38bc242
#define OLECMDID_SHOWSCRIPTERROR_ 40
#ifndef JSCRIPT_EXCEPTION
#define JSCRIPT_EXCEPTION 0x80020101
#endif

static const CHAR PageHtml[] =
    "<html><head><title>Probe</title></head><body><b id=e>text</b><script>window.__x = 6 * 7;</script></body></html>";
static const CHAR FileHtml[] = "<html><head><title>From moniker</title></head><body>moniker</body></html>";

typedef struct
{
    IUnknown IUnknown;
    IPropertyNotifySink IPropertyNotifySink;
    IDispatch IDispatch;
    LONG Ref;
    DISPID Notified[32];
    INT NotifiedCount;
    DISPID Events[16];
    INT EventCount;
    LONG IncompleteInvokes;
    IHTMLDocument2 *ReadyDocument;
    DWORD ReadyCookie;
    LONG ReadySources;
    LONG ReadyElements;
    HRESULT ReadySourceStatus;
    volatile LONG ReadyStateChanged;
    BSTR ErrorMessage;
    BSTR ErrorUrl;
} SINK;

typedef struct
{
    IOleClientSite IOleClientSite;
    IOleInPlaceSite IOleInPlaceSite;
    IOleInPlaceFrame IOleInPlaceFrame;
    IDocHostUIHandler IDocHostUIHandler;
    IOleCommandTarget IOleCommandTarget;
    IDispatch IDispatch;
    LONG Ref;
    IDispatch *External;
    HWND Window;
    INT ScriptErrors;
    INT InPlaceCalls;
} HOST_SITE;

typedef struct
{
    IDispatch IDispatch;
    LONG Ref;
    INT Puts;
    WCHAR Name[32];
} HOST_DATA;

typedef struct
{
    IDispatch IDispatch;
    IObjectSafety IObjectSafety;
    LONG Ref;
    INT PingCount;
    WCHAR LastPing[64];
    INT ValueCount;
    IDispatch *Callback;
    INT SyncCount;
    HRESULT SyncStatus;
    INT DataCount;
    HOST_DATA *Data;
} HOST_EXTERNAL;

static VOID PumpMessages(VOID)
{
    MSG Message;
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
}

static VOID WaitForMessage(VOID)
{
    MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
}

static HRESULT GetReadyState(IHTMLDocument2 *Document, LONG *State)
{
    DISPPARAMS Parameters = { NULL, NULL, 0, 0 };
    VARIANT Value;
    HRESULT hr;

    *State = -1;
    VariantInit(&Value);
    hr = IDispatch_Invoke((IDispatch *)Document, DISPID_READYSTATE, &IID_NULL, LOCALE_SYSTEM_DEFAULT,
                          DISPATCH_PROPERTYGET, &Parameters, &Value, NULL, NULL);
    if (SUCCEEDED(hr) && V_VT(&Value) == VT_I4)
        *State = V_I4(&Value);
    VariantClear(&Value);
    return hr;
}

static BOOL WaitReadyState(IHTMLDocument2 *Document, LONG Expected, PCSTR What)
{
    LONG State = -1;

    for (;;)
    {
        PumpMessages();
        if (FAILED(GetReadyState(Document, &State)))
            break;
        if (State == Expected)
            return TRUE;
        WaitForMessage();
    }
    ok(0, "%s: readyState is %ld, expected %ld\n", What, State, Expected);
    return FALSE;
}

static BOOL WaitForComplete(IHTMLDocument2 *Document, SINK *Sink)
{
    LONG State;

    UNREFERENCED_PARAMETER(Sink);
    for (;;)
    {
        PumpMessages();
        if (FAILED(GetReadyState(Document, &State)))
            return FALSE;
        if (State == READYSTATE_COMPLETE)
            return TRUE;
        WaitForMessage();
    }
}

static HRESULT GetTitle(IHTMLDocument2 *Document, BSTR *Title)
{
    *Title = NULL;
    return IHTMLDocument2_get_title(Document, Title);
}

static HRESULT ExecScript(IHTMLWindow2 *Window, LPCWSTR Code, LPCWSTR Language)
{
    VARIANT Result;
    BSTR CodeString, LanguageString;
    HRESULT hr;

    CodeString = SysAllocString(Code);
    LanguageString = SysAllocString(Language);
    VariantInit(&Result);
    hr = IHTMLWindow2_execScript(Window, CodeString, LanguageString, &Result);
    VariantClear(&Result);
    SysFreeString(LanguageString);
    SysFreeString(CodeString);
    return hr;
}

static VOID CheckTitle(IHTMLDocument2 *Document, LPCWSTR Expected, PCSTR What)
{
    BSTR Text = NULL;
    HRESULT hr = GetTitle(Document, &Text);
    ok(hr == S_OK && Text && !wcscmp(Text, Expected), "%s: get_title returned %08lx \"%ls\", expected \"%ls\"\n",
       What, hr, Text ? Text : L"(null)", Expected);
    SysFreeString(Text);
}

static IHTMLDocument2 *CreateDocument(VOID)
{
    IHTMLDocument2 *Document = NULL;
    IUnknown *Unknown = NULL;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IUnknown, (VOID **)&Unknown);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (FAILED(hr))
        return NULL;
    hr = IUnknown_QueryInterface(Unknown, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK, "QueryInterface(IHTMLDocument2) returned %08lx\n", hr);
    IUnknown_Release(Unknown);
    return Document;
}

/* ---------------- sinks: IPropertyNotifySink for the document, IDispatch for events ---------------- */

static HRESULT WINAPI SinkQueryInterface(REFIID Interface, VOID **Object, VOID *Base)
{
    SINK *This = Base;
    *Object = NULL;
    if (IsEqualGUID(Interface, &IID_IUnknown))
        *Object = &This->IUnknown;
    else if (IsEqualGUID(Interface, &IID_IPropertyNotifySink))
        *Object = &This->IPropertyNotifySink;
    else if (IsEqualGUID(Interface, &IID_IDispatch))
        *Object = &This->IDispatch;
    if (*Object)
        IUnknown_AddRef((IUnknown *)*Object);
    return *Object ? S_OK : E_NOINTERFACE;
}

static ULONG WINAPI SinkAddRef(VOID *Base)
{
    return InterlockedIncrement(&((SINK *)Base)->Ref);
}

static ULONG WINAPI SinkRelease(VOID *Base)
{
    SINK *This = Base;
    LONG Ref = InterlockedDecrement(&This->Ref);
    if (!Ref)
    {
        SysFreeString(This->ErrorMessage);
        SysFreeString(This->ErrorUrl);
        HeapFree(GetProcessHeap(), 0, This);
    }
    return Ref;
}

#define SINK_MEMBER(member, type) \
    static HRESULT WINAPI Sink_##member##_QueryInterface(type *iface, REFIID riid, VOID **ppv) \
    { return SinkQueryInterface(riid, ppv, (CHAR *)iface - offsetof(SINK, member)); } \
    static ULONG WINAPI Sink_##member##_AddRef(type *iface) { return SinkAddRef((CHAR *)iface - offsetof(SINK, member)); } \
    static ULONG WINAPI Sink_##member##_Release(type *iface) { return SinkRelease((CHAR *)iface - offsetof(SINK, member)); }

SINK_MEMBER(IUnknown, IUnknown)
SINK_MEMBER(IPropertyNotifySink, IPropertyNotifySink)
SINK_MEMBER(IDispatch, IDispatch)

static DWORD Advise(IUnknown *Object, REFIID EventInterface, IUnknown *Sink, PCSTR What);

static HRESULT WINAPI SinkOnChanged(IPropertyNotifySink *iface, DISPID Dispid)
{
    SINK *This = (SINK *)((CHAR *)iface - offsetof(SINK, IPropertyNotifySink));
    if (This->NotifiedCount < (INT)ARRAYSIZE(This->Notified))
        This->Notified[This->NotifiedCount++] = Dispid;
    if (Dispid == DISPID_READYSTATE)
    {
        LONG State;
        IHTMLDocument2 *Document = This->ReadyDocument;

        InterlockedExchange(&This->ReadyStateChanged, 1);
        if (Document && GetReadyState(Document, &State) == S_OK && State == READYSTATE_INTERACTIVE)
        {
            This->ReadyDocument = NULL;
            This->ReadyCookie = Advise((IUnknown *)Document, &DIID_HTMLDocumentEvents2, &This->IUnknown, "HTMLDocumentEvents2");
        }
    }
    return S_OK;
}

static HRESULT WINAPI SinkOnRequestEdit(IPropertyNotifySink *iface, DISPID Dispid)
{
    return S_OK;
}

static HRESULT WINAPI SinkGetTypeInfoCount(IDispatch *iface, UINT *Count) { *Count = 0; return E_NOTIMPL; }
static HRESULT WINAPI SinkGetTypeInfo(IDispatch *iface, UINT Index, LCID Lcid, ITypeInfo **Info) { return E_NOTIMPL; }
static HRESULT WINAPI SinkGetIDsOfNames(IDispatch *iface, REFIID Riid, LPOLESTR *Names, UINT Count, LCID Lcid, DISPID *Ids) { return E_NOTIMPL; }

static HRESULT WINAPI SinkInvoke(IDispatch *iface, DISPID Dispid, REFIID Riid, LCID Lcid, WORD Flags, DISPPARAMS *Parameters,
                                 VARIANT *Result, EXCEPINFO *Error, UINT *Argument)
{
    SINK *This = (SINK *)((CHAR *)iface - offsetof(SINK, IDispatch));
    if (!Result || V_VT(Result) != VT_EMPTY || !Error || !Argument)
        InterlockedIncrement(&This->IncompleteInvokes);
    if (Result)
        VariantInit(Result);
    if (This->EventCount < (INT)ARRAYSIZE(This->Events))
        This->Events[This->EventCount++] = Dispid;
    if (This->ReadyCookie && Dispid == DISPID_HTMLDOCUMENTEVENTS2_ONREADYSTATECHANGE)
    {
        IHTMLEventObj *Event = NULL;
        IHTMLElement *Element = NULL;
        HRESULT hr = DISP_E_TYPEMISMATCH;

        if (Parameters && Parameters->cArgs == 1 && V_VT(Parameters->rgvarg) == VT_DISPATCH && V_DISPATCH(Parameters->rgvarg))
            hr = IDispatch_QueryInterface(V_DISPATCH(Parameters->rgvarg), &IID_IHTMLEventObj, (VOID **)&Event);
        if (Event)
        {
            hr = IHTMLEventObj_get_srcElement(Event, &Element);
            if (Element)
            {
                This->ReadyElements++;
                IHTMLElement_Release(Element);
            }
            IHTMLEventObj_Release(Event);
            This->ReadySources++;
        }
        if (hr != S_OK)
            This->ReadySourceStatus = hr;
    }
    if (Dispid == DISPID_HTMLWINDOWEVENTS2_ONERROR && Parameters)
    {
        SysFreeString(This->ErrorMessage);
        SysFreeString(This->ErrorUrl);
        This->ErrorMessage = This->ErrorUrl = NULL;
        if (Parameters->cArgs >= 2 && V_VT(&Parameters->rgvarg[1]) == VT_BSTR)
            This->ErrorUrl = SysAllocString(V_BSTR(&Parameters->rgvarg[1]));
        if (Parameters->cArgs >= 3 && V_VT(&Parameters->rgvarg[2]) == VT_BSTR)
            This->ErrorMessage = SysAllocString(V_BSTR(&Parameters->rgvarg[2]));
    }
    return S_OK;
}

static const IPropertyNotifySinkVtbl SinkNotifyVtbl =
{
    .QueryInterface = Sink_IPropertyNotifySink_QueryInterface, .AddRef = Sink_IPropertyNotifySink_AddRef,
    .Release = Sink_IPropertyNotifySink_Release, .OnChanged = SinkOnChanged, .OnRequestEdit = SinkOnRequestEdit
};

static const IUnknownVtbl SinkUnknownVtbl =
{
    .QueryInterface = Sink_IUnknown_QueryInterface, .AddRef = Sink_IUnknown_AddRef, .Release = Sink_IUnknown_Release
};

static const IDispatchVtbl SinkDispatchVtbl =
{
    .QueryInterface = Sink_IDispatch_QueryInterface, .AddRef = Sink_IDispatch_AddRef, .Release = Sink_IDispatch_Release,
    .GetTypeInfoCount = SinkGetTypeInfoCount, .GetTypeInfo = SinkGetTypeInfo, .GetIDsOfNames = SinkGetIDsOfNames,
    .Invoke = SinkInvoke
};

static SINK *CreateSink(VOID)
{
    SINK *This = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*This));
    if (!This)
        return NULL;
    This->IUnknown.lpVtbl = &SinkUnknownVtbl;
    This->IPropertyNotifySink.lpVtbl = &SinkNotifyVtbl;
    This->IDispatch.lpVtbl = &SinkDispatchVtbl;
    This->Ref = 1;
    return This;
}

static DWORD Advise(IUnknown *Object, REFIID EventInterface, IUnknown *Sink, PCSTR What)
{
    IConnectionPointContainer *Container = NULL;
    IConnectionPoint *Point = NULL;
    DWORD Cookie = 0;
    HRESULT hr;

    hr = IUnknown_QueryInterface(Object, &IID_IConnectionPointContainer, (VOID **)&Container);
    ok(hr == S_OK, "%s: QueryInterface(IConnectionPointContainer) returned %08lx\n", What, hr);
    if (SUCCEEDED(hr))
    {
        hr = IConnectionPointContainer_FindConnectionPoint(Container, EventInterface, &Point);
        ok(hr == S_OK, "%s: FindConnectionPoint returned %08lx\n", What, hr);
        if (SUCCEEDED(hr))
        {
            hr = IConnectionPoint_Advise(Point, Sink, &Cookie);
            ok(hr == S_OK, "%s: Advise returned %08lx\n", What, hr);
            IConnectionPoint_Release(Point);
        }
        IConnectionPointContainer_Release(Container);
    }
    return Cookie;
}

static VOID Unadvise(IUnknown *Object, REFIID EventInterface, DWORD Cookie)
{
    IConnectionPointContainer *Container = NULL;
    IConnectionPoint *Point = NULL;
    HRESULT hr;

    if (!Cookie)
        return;
    hr = IUnknown_QueryInterface(Object, &IID_IConnectionPointContainer, (VOID **)&Container);
    if (SUCCEEDED(hr))
    {
        hr = IConnectionPointContainer_FindConnectionPoint(Container, EventInterface, &Point);
        if (SUCCEEDED(hr))
        {
            hr = IConnectionPoint_Unadvise(Point, Cookie);
            ok(hr == S_OK, "Unadvise returned %08lx\n", hr);
            IConnectionPoint_Release(Point);
        }
        IConnectionPointContainer_Release(Container);
    }
}

static INT CountDispid(const DISPID *List, INT Count, DISPID Dispid)
{
    INT Found = 0, Index;
    for (Index = 0; Index < Count; Index++)
        if (List[Index] == Dispid)
            Found++;
    return Found;
}

/* ---------------- the host's client site ---------------- */

static LRESULT WINAPI HostWindowProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static HWND CreateHostWindow(VOID)
{
    WNDCLASSW Class;
    HINSTANCE Instance = GetModuleHandleW(NULL);

    ZeroMemory(&Class, sizeof(Class));
    Class.lpfnWndProc = HostWindowProc;
    Class.hInstance = Instance;
    Class.lpszClassName = L"MSHTMLApitestHost";
    if (!RegisterClassW(&Class) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return NULL;
    return CreateWindowExW(0, Class.lpszClassName, L"mshtml apitest", WS_OVERLAPPEDWINDOW, 0, 0, 320, 240, NULL,
                           NULL, Instance, NULL);
}

static HRESULT WINAPI SiteQueryInterface(REFIID Interface, VOID **Object, VOID *Base)
{
    HOST_SITE *This = Base;
    *Object = NULL;
    if (IsEqualGUID(Interface, &IID_IUnknown) || IsEqualGUID(Interface, &IID_IOleClientSite))
        *Object = &This->IOleClientSite;
    else if (IsEqualGUID(Interface, &IID_IOleInPlaceSite) || IsEqualGUID(Interface, &IID_IOleWindow))
        *Object = &This->IOleInPlaceSite;
    else if (IsEqualGUID(Interface, &IID_IOleInPlaceFrame))
        *Object = &This->IOleInPlaceFrame;
    else if (IsEqualGUID(Interface, &IID_IDocHostUIHandler))
        *Object = &This->IDocHostUIHandler;
    else if (IsEqualGUID(Interface, &IID_IOleCommandTarget))
        *Object = &This->IOleCommandTarget;
    else if (IsEqualGUID(Interface, &IID_IDispatch))
        *Object = &This->IDispatch;
    else
        return E_NOINTERFACE;
    IUnknown_AddRef((IUnknown *)*Object);
    return S_OK;
}

static ULONG WINAPI SiteAddRef(VOID *Base)
{
    return InterlockedIncrement(&((HOST_SITE *)Base)->Ref);
}

static ULONG WINAPI SiteRelease(VOID *Base)
{
    HOST_SITE *This = Base;
    LONG Ref = InterlockedDecrement(&This->Ref);
    if (!Ref)
        HeapFree(GetProcessHeap(), 0, This);
    return Ref;
}

#define SITE_MEMBER(member, type) \
    static HRESULT WINAPI Site_##member##_QueryInterface(type *iface, REFIID riid, VOID **ppv) \
    { return SiteQueryInterface(riid, ppv, (CHAR *)iface - offsetof(HOST_SITE, member)); } \
    static ULONG WINAPI Site_##member##_AddRef(type *iface) { return SiteAddRef((CHAR *)iface - offsetof(HOST_SITE, member)); } \
    static ULONG WINAPI Site_##member##_Release(type *iface) { return SiteRelease((CHAR *)iface - offsetof(HOST_SITE, member)); }

SITE_MEMBER(IOleClientSite, IOleClientSite)
SITE_MEMBER(IOleInPlaceSite, IOleInPlaceSite)
SITE_MEMBER(IOleInPlaceFrame, IOleInPlaceFrame)
SITE_MEMBER(IDocHostUIHandler, IDocHostUIHandler)
SITE_MEMBER(IOleCommandTarget, IOleCommandTarget)
SITE_MEMBER(IDispatch, IDispatch)

static HRESULT WINAPI SiteSaveObject(IOleClientSite *iface) { return S_OK; }
static HRESULT WINAPI SiteGetMoniker(IOleClientSite *iface, DWORD Assign, DWORD Which, IMoniker **Moniker) { *Moniker = NULL; return E_NOTIMPL; }
static HRESULT WINAPI SiteGetContainer(IOleClientSite *iface, IOleContainer **Container) { *Container = NULL; return E_FAIL; }
static HRESULT WINAPI SiteShowObject(IOleClientSite *iface) { return S_OK; }
static HRESULT WINAPI SiteOnShowWindow(IOleClientSite *iface, BOOL Show) { return S_OK; }
static HRESULT WINAPI SiteRequestNewObjectLayout(IOleClientSite *iface) { return S_OK; }

static const IOleClientSiteVtbl SiteClientVtbl =
{
    .QueryInterface = Site_IOleClientSite_QueryInterface, .AddRef = Site_IOleClientSite_AddRef,
    .Release = Site_IOleClientSite_Release, .SaveObject = SiteSaveObject, .GetMoniker = SiteGetMoniker,
    .GetContainer = SiteGetContainer, .ShowObject = SiteShowObject, .OnShowWindow = SiteOnShowWindow,
    .RequestNewObjectLayout = SiteRequestNewObjectLayout
};

static HRESULT WINAPI InPlaceGetWindow(IOleInPlaceSite *iface, HWND *Window)
{
    *Window = ((HOST_SITE *)((CHAR *)iface - offsetof(HOST_SITE, IOleInPlaceSite)))->Window;
    return *Window ? S_OK : E_FAIL;
}
static HRESULT WINAPI InPlaceHelp(IOleInPlaceSite *iface, BOOL Enter) { return E_NOTIMPL; }
static HRESULT WINAPI InPlaceCanActivate(IOleInPlaceSite *iface)
{
    ((HOST_SITE *)((CHAR *)iface - offsetof(HOST_SITE, IOleInPlaceSite)))->InPlaceCalls |= 1;
    return S_OK;
}
static HRESULT WINAPI InPlaceOnActivate(IOleInPlaceSite *iface)
{
    ((HOST_SITE *)((CHAR *)iface - offsetof(HOST_SITE, IOleInPlaceSite)))->InPlaceCalls |= 2;
    return S_OK;
}
static HRESULT WINAPI InPlaceOnUIActivate(IOleInPlaceSite *iface) { return S_OK; }
static HRESULT WINAPI InPlaceWindowContext(IOleInPlaceSite *iface, IOleInPlaceFrame **Frame, IOleInPlaceUIWindow **Window,
                                           RECT *Position, RECT *Clip, OLEINPLACEFRAMEINFO *Info)
{
    HOST_SITE *This = (HOST_SITE *)((CHAR *)iface - offsetof(HOST_SITE, IOleInPlaceSite));
    *Frame = &This->IOleInPlaceFrame;
    IOleInPlaceFrame_AddRef(*Frame);
    *Window = NULL;
    GetClientRect(This->Window, Position);
    *Clip = *Position;
    ZeroMemory(Info, sizeof(*Info));
    Info->cb = sizeof(*Info);
    Info->hwndFrame = This->Window;
    return S_OK;
}
static HRESULT WINAPI InPlaceScroll(IOleInPlaceSite *iface, SIZE Extent) { return S_OK; }
static HRESULT WINAPI InPlaceOnUIDeactivate(IOleInPlaceSite *iface, BOOL Undoable) { return S_OK; }
static HRESULT WINAPI InPlaceOnDeactivate(IOleInPlaceSite *iface)
{
    ((HOST_SITE *)((CHAR *)iface - offsetof(HOST_SITE, IOleInPlaceSite)))->InPlaceCalls |= 4;
    return S_OK;
}
static HRESULT WINAPI InPlaceDiscardUndo(IOleInPlaceSite *iface) { return S_OK; }
static HRESULT WINAPI InPlaceDeactivateAndUndo(IOleInPlaceSite *iface) { return S_OK; }
static HRESULT WINAPI InPlaceOnPosRectChange(IOleInPlaceSite *iface, LPCRECT Rect) { return S_OK; }

static const IOleInPlaceSiteVtbl SiteInPlaceVtbl =
{
    .QueryInterface = Site_IOleInPlaceSite_QueryInterface, .AddRef = Site_IOleInPlaceSite_AddRef,
    .Release = Site_IOleInPlaceSite_Release, .GetWindow = InPlaceGetWindow, .ContextSensitiveHelp = InPlaceHelp,
    .CanInPlaceActivate = InPlaceCanActivate, .OnInPlaceActivate = InPlaceOnActivate,
    .OnUIActivate = InPlaceOnUIActivate, .GetWindowContext = InPlaceWindowContext, .Scroll = InPlaceScroll,
    .OnUIDeactivate = InPlaceOnUIDeactivate, .OnInPlaceDeactivate = InPlaceOnDeactivate,
    .DiscardUndoState = InPlaceDiscardUndo, .DeactivateAndUndo = InPlaceDeactivateAndUndo,
    .OnPosRectChange = InPlaceOnPosRectChange
};

static HRESULT WINAPI FrameGetWindow(IOleInPlaceFrame *iface, HWND *Window)
{
    *Window = ((HOST_SITE *)((CHAR *)iface - offsetof(HOST_SITE, IOleInPlaceFrame)))->Window;
    return S_OK;
}
static HRESULT WINAPI FrameHelp(IOleInPlaceFrame *iface, BOOL Enter) { return E_NOTIMPL; }
static HRESULT WINAPI FrameGetBorder(IOleInPlaceFrame *iface, APITEST_RECT Rect) { return INPLACE_E_NOTOOLSPACE; }
static HRESULT WINAPI FrameRequestBorder(IOleInPlaceFrame *iface, LPCRECT Rect) { return S_OK; }
static HRESULT WINAPI FrameSetBorder(IOleInPlaceFrame *iface, LPCRECT Rect) { return S_OK; }
static HRESULT WINAPI FrameSetActive(IOleInPlaceFrame *iface, IOleInPlaceActiveObject *Object, LPCOLESTR Name) { return S_OK; }
static HRESULT WINAPI FrameInsertMenus(IOleInPlaceFrame *iface, HMENU Shared, OLEMENUGROUPWIDTHS *Widths) { return E_NOTIMPL; }
static HRESULT WINAPI FrameSetMenu(IOleInPlaceFrame *iface, HMENU Shared, HOLEMENU Menu, HWND Active) { return S_OK; }
static HRESULT WINAPI FrameRemoveMenus(IOleInPlaceFrame *iface, HMENU Shared) { return S_OK; }
static HRESULT WINAPI FrameSetStatusText(IOleInPlaceFrame *iface, LPCOLESTR Text) { return S_OK; }
static HRESULT WINAPI FrameEnableModeless(IOleInPlaceFrame *iface, BOOL Enable) { return S_OK; }
static HRESULT WINAPI FrameTranslateAccelerator(IOleInPlaceFrame *iface, LPMSG Message, WORD Key) { return S_FALSE; }

static const IOleInPlaceFrameVtbl SiteFrameVtbl =
{
    .QueryInterface = Site_IOleInPlaceFrame_QueryInterface, .AddRef = Site_IOleInPlaceFrame_AddRef,
    .Release = Site_IOleInPlaceFrame_Release, .GetWindow = FrameGetWindow, .ContextSensitiveHelp = FrameHelp,
    .GetBorder = FrameGetBorder, .RequestBorderSpace = FrameRequestBorder, .SetBorderSpace = FrameSetBorder,
    .SetActiveObject = FrameSetActive, .InsertMenus = FrameInsertMenus, .SetMenu = FrameSetMenu,
    .RemoveMenus = FrameRemoveMenus, .SetStatusText = FrameSetStatusText, .EnableModeless = FrameEnableModeless,
    .TranslateAccelerator = FrameTranslateAccelerator
};

static HRESULT WINAPI HostShowUI(IDocHostUIHandler *iface, DWORD Id, IOleInPlaceActiveObject *Active,
                                 IOleCommandTarget *CommandTarget, IOleInPlaceFrame *Frame, IOleInPlaceUIWindow *Window)
{
    return S_OK;
}
static HRESULT WINAPI HostHideUI(IDocHostUIHandler *iface) { return S_OK; }
static HRESULT WINAPI HostUpdateUI(IDocHostUIHandler *iface) { return S_OK; }
static HRESULT WINAPI HostEnableModeless(IDocHostUIHandler *iface, BOOL Enable) { return S_OK; }
static HRESULT WINAPI HostOnDocWindowActivate(IDocHostUIHandler *iface, BOOL Activate) { return S_OK; }
static HRESULT WINAPI HostOnFrameWindowActivate(IDocHostUIHandler *iface, BOOL Activate) { return S_OK; }
static HRESULT WINAPI HostResizeBorder(IDocHostUIHandler *iface, LPCRECT Border, IOleInPlaceUIWindow *Window, BOOL Frame) { return S_OK; }
static HRESULT WINAPI HostTranslateAccelerator(IDocHostUIHandler *iface, LPMSG Message, const GUID *Group, DWORD Id) { return S_FALSE; }
static HRESULT WINAPI HostGetOptionKeyPath(IDocHostUIHandler *iface, LPOLESTR *Key, DWORD Reserved) { *Key = NULL; return S_OK; }
static HRESULT WINAPI HostGetHostInfo(IDocHostUIHandler *iface, DOCHOSTUIINFO *Info) { return E_NOTIMPL; }
static HRESULT WINAPI HostShowContextMenu(IDocHostUIHandler *iface, DWORD Id, POINT *Point, IUnknown *Reserved, IDispatch *Dispatch) { return S_FALSE; }
static HRESULT WINAPI HostFilterDataObject(IDocHostUIHandler *iface, IDataObject *In, IDataObject **Out) { *Out = NULL; return S_FALSE; }
static HRESULT WINAPI HostGetDropTarget(IDocHostUIHandler *iface, IDropTarget *In, IDropTarget **Out) { *Out = NULL; return E_NOTIMPL; }
static HRESULT WINAPI HostTranslateUrl(IDocHostUIHandler *iface, DWORD Translate, LPOLESTR In, LPOLESTR *Out) { *Out = NULL; return E_NOTIMPL; }
static HRESULT WINAPI HostGetExternal(IDocHostUIHandler *iface, IDispatch **Dispatch)
{
    HOST_SITE *This = (HOST_SITE *)((CHAR *)iface - offsetof(HOST_SITE, IDocHostUIHandler));
    *Dispatch = This->External;
    if (*Dispatch)
        IDispatch_AddRef(*Dispatch);
    return *Dispatch ? S_OK : E_FAIL;
}

static const IDocHostUIHandlerVtbl SiteUIHandlerVtbl =
{
    .QueryInterface = Site_IDocHostUIHandler_QueryInterface, .AddRef = Site_IDocHostUIHandler_AddRef,
    .Release = Site_IDocHostUIHandler_Release, .ShowContextMenu = HostShowContextMenu, .GetHostInfo = HostGetHostInfo,
    .ShowUI = HostShowUI, .HideUI = HostHideUI, .UpdateUI = HostUpdateUI, .EnableModeless = HostEnableModeless,
    .OnDocWindowActivate = HostOnDocWindowActivate, .OnFrameWindowActivate = HostOnFrameWindowActivate,
    .ResizeBorder = HostResizeBorder, .TranslateAccelerator = HostTranslateAccelerator,
    .GetOptionKeyPath = HostGetOptionKeyPath, .GetDropTarget = HostGetDropTarget, .GetExternal = HostGetExternal,
    .TranslateUrl = HostTranslateUrl, .FilterDataObject = HostFilterDataObject
};

static HRESULT WINAPI TargetQueryStatus(IOleCommandTarget *iface, const GUID *Group, ULONG Count, OLECMD *Commands, OLECMDTEXT *Text)
{
    ULONG Index;
    for (Index = 0; Index < Count; Index++)
        Commands[Index].cmdf = 0;
    return OLECMDERR_E_NOTSUPPORTED;
}

static HRESULT WINAPI TargetExec(IOleCommandTarget *iface, const GUID *Group, DWORD Id, DWORD Options, VARIANT *In, VARIANT *Out)
{
    HOST_SITE *This = (HOST_SITE *)((CHAR *)iface - offsetof(HOST_SITE, IOleCommandTarget));
    /* Windows reports a script error here and shows its own dialog unless the host answers S_OK. */
    if (Group && Group->Data1 == CGID_DOC_HOST_COMMAND_HANDLER_DATA1 && Id == OLECMDID_SHOWSCRIPTERROR_)
    {
        This->ScriptErrors++;
        return S_OK;
    }
    return OLECMDERR_E_NOTSUPPORTED;
}

static const IOleCommandTargetVtbl SiteCommandTargetVtbl =
{
    .QueryInterface = Site_IOleCommandTarget_QueryInterface, .AddRef = Site_IOleCommandTarget_AddRef,
    .Release = Site_IOleCommandTarget_Release, .QueryStatus = TargetQueryStatus, .Exec = TargetExec
};

static HRESULT WINAPI AmbientGetTypeInfoCount(IDispatch *iface, UINT *Count) { *Count = 0; return E_NOTIMPL; }
static HRESULT WINAPI AmbientGetTypeInfo(IDispatch *iface, UINT Index, LCID Lcid, ITypeInfo **Info) { return E_NOTIMPL; }
static HRESULT WINAPI AmbientGetIDsOfNames(IDispatch *iface, REFIID Riid, LPOLESTR *Names, UINT Count, LCID Lcid, DISPID *Ids) { return E_NOTIMPL; }
static HRESULT WINAPI AmbientInvoke(IDispatch *iface, DISPID Id, REFIID Riid, LCID Lcid, WORD Flags, DISPPARAMS *Parameters,
                                    VARIANT *Result, EXCEPINFO *Error, UINT *Argument)
{
    if (Result)
        VariantInit(Result);
    return DISP_E_MEMBERNOTFOUND;
}

static const IDispatchVtbl AmbientVtbl =
{
    .QueryInterface = Site_IDispatch_QueryInterface, .AddRef = Site_IDispatch_AddRef, .Release = Site_IDispatch_Release,
    .GetTypeInfoCount = AmbientGetTypeInfoCount, .GetTypeInfo = AmbientGetTypeInfo,
    .GetIDsOfNames = AmbientGetIDsOfNames, .Invoke = AmbientInvoke
};

static HOST_SITE *CreateSite(IDispatch *External)
{
    HOST_SITE *This = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*This));
    if (!This)
        return NULL;
    This->IOleClientSite.lpVtbl = &SiteClientVtbl;
    This->IOleInPlaceSite.lpVtbl = &SiteInPlaceVtbl;
    This->IOleInPlaceFrame.lpVtbl = &SiteFrameVtbl;
    This->IDocHostUIHandler.lpVtbl = &SiteUIHandlerVtbl;
    This->IOleCommandTarget.lpVtbl = &SiteCommandTargetVtbl;
    This->IDispatch.lpVtbl = &AmbientVtbl;
    This->Ref = 1;
    This->External = External;
    return This;
}

/* ---------------- the host's window.external object ---------------- */

static HRESULT WINAPI ExternalQueryInterface(REFIID Interface, VOID **Object, VOID *Base)
{
    HOST_EXTERNAL *This = Base;
    *Object = NULL;
    if (IsEqualGUID(Interface, &IID_IUnknown) || IsEqualGUID(Interface, &IID_IDispatch))
        *Object = &This->IDispatch;
    else if (IsEqualGUID(Interface, &IID_IObjectSafety))
        *Object = &This->IObjectSafety;
    if (*Object)
        IUnknown_AddRef((IUnknown *)*Object);
    return *Object ? S_OK : E_NOINTERFACE;
}

static ULONG WINAPI ExternalAddRef(VOID *Base)
{
    return InterlockedIncrement(&((HOST_EXTERNAL *)Base)->Ref);
}

static ULONG WINAPI ExternalRelease(VOID *Base)
{
    HOST_EXTERNAL *This = Base;
    LONG Ref = InterlockedDecrement(&This->Ref);
    if (!Ref)
    {
        if (This->Data)
            IDispatch_Release(&This->Data->IDispatch);
        HeapFree(GetProcessHeap(), 0, This);
    }
    return Ref;
}

#define EXTERNAL_MEMBER(member, type) \
    static HRESULT WINAPI External_##member##_QueryInterface(type *iface, REFIID riid, VOID **ppv) \
    { return ExternalQueryInterface(riid, ppv, (CHAR *)iface - offsetof(HOST_EXTERNAL, member)); } \
    static ULONG WINAPI External_##member##_AddRef(type *iface) { return ExternalAddRef((CHAR *)iface - offsetof(HOST_EXTERNAL, member)); } \
    static ULONG WINAPI External_##member##_Release(type *iface) { return ExternalRelease((CHAR *)iface - offsetof(HOST_EXTERNAL, member)); }

EXTERNAL_MEMBER(IDispatch, IDispatch)
EXTERNAL_MEMBER(IObjectSafety, IObjectSafety)

static HRESULT WINAPI ExternalGetTypeInfoCount(IDispatch *iface, UINT *Count) { *Count = 0; return E_NOTIMPL; }
static HRESULT WINAPI ExternalGetTypeInfo(IDispatch *iface, UINT Index, LCID Lcid, ITypeInfo **Info) { return E_NOTIMPL; }

static HRESULT WINAPI ExternalGetIDsOfNames(IDispatch *iface, REFIID Riid, LPOLESTR *Names, UINT Count, LCID Lcid, DISPID *Ids)
{
    UINT Index;
    for (Index = 0; Index < Count; Index++)
    {
        if (!wcscmp(Names[Index], L"Ping"))
            Ids[Index] = 1;
        else if (!wcscmp(Names[Index], L"Value"))
            Ids[Index] = 2;
        else if (!wcscmp(Names[Index], L"Take"))
            Ids[Index] = 3;
        else if (!wcscmp(Names[Index], L"Sync"))
            Ids[Index] = 4;
        else if (!wcscmp(Names[Index], L"Data"))
            Ids[Index] = 5;
        else
            Ids[Index] = DISPID_UNKNOWN;
    }
    return S_OK;
}

static HOST_DATA *CreateData(VOID);

static HRESULT WINAPI DataQueryInterface(IDispatch *iface, REFIID Riid, VOID **Object)
{
    *Object = NULL;
    if (IsEqualGUID(Riid, &IID_IUnknown) || IsEqualGUID(Riid, &IID_IDispatch))
        *Object = iface;
    if (*Object)
        IDispatch_AddRef(iface);
    return *Object ? S_OK : E_NOINTERFACE;
}

static ULONG WINAPI DataAddRef(IDispatch *iface)
{
    return InterlockedIncrement(&((HOST_DATA *)iface)->Ref);
}

static ULONG WINAPI DataRelease(IDispatch *iface)
{
    HOST_DATA *This = (HOST_DATA *)iface;
    LONG Ref = InterlockedDecrement(&This->Ref);
    if (!Ref)
        HeapFree(GetProcessHeap(), 0, This);
    return Ref;
}

static HRESULT WINAPI DataGetTypeInfoCount(IDispatch *iface, UINT *Count) { *Count = 0; return E_NOTIMPL; }
static HRESULT WINAPI DataGetTypeInfo(IDispatch *iface, UINT Index, LCID Lcid, ITypeInfo **Info) { return E_NOTIMPL; }

static HRESULT WINAPI DataGetIDsOfNames(IDispatch *iface, REFIID Riid, LPOLESTR *Names, UINT Count, LCID Lcid, DISPID *Ids)
{
    UINT Index;
    for (Index = 0; Index < Count; Index++)
    {
        if (!wcscmp(Names[Index], L"Url"))
            Ids[Index] = 1;
        else if (!wcscmp(Names[Index], L"Name"))
            Ids[Index] = 2;
        else if (!wcscmp(Names[Index], L"Combine"))
            Ids[Index] = 3;
        else
            Ids[Index] = DISPID_UNKNOWN;
    }
    return S_OK;
}

static HRESULT WINAPI DataInvoke(IDispatch *iface, DISPID Id, REFIID Riid, LCID Lcid, WORD Flags, DISPPARAMS *Parameters,
                                 VARIANT *Result, EXCEPINFO *Error, UINT *Argument)
{
    HOST_DATA *This = (HOST_DATA *)iface;

    if (Result)
        VariantInit(Result);
    if (Id == 1 && (Flags & DISPATCH_PROPERTYGET))
    {
        if (Result)
        {
            V_VT(Result) = VT_BSTR;
            V_BSTR(Result) = SysAllocString(L"host-data");
        }
        return S_OK;
    }
    if (Id == 2 && (Flags & DISPATCH_PROPERTYPUT))
    {
        This->Puts++;
        if (Parameters && Parameters->cArgs >= 1 && Parameters->rgvarg[0].vt == VT_BSTR)
            StringCchCopyW(This->Name, ARRAYSIZE(This->Name), V_BSTR(&Parameters->rgvarg[0]));
        return S_OK;
    }
    if (Id == 2 && (Flags & DISPATCH_PROPERTYGET))
    {
        if (Result)
        {
            V_VT(Result) = VT_BSTR;
            V_BSTR(Result) = SysAllocString(This->Name);
        }
        return S_OK;
    }
    if (Id == 3 && (Flags & DISPATCH_METHOD))
    {
        WCHAR Text[32] = L"";

        if (Parameters && Parameters->cArgs >= 2 && Parameters->rgvarg[0].vt == VT_BSTR && Parameters->rgvarg[1].vt == VT_BSTR)
            StringCchPrintfW(Text, ARRAYSIZE(Text), L"%s%s", V_BSTR(&Parameters->rgvarg[1]), V_BSTR(&Parameters->rgvarg[0]));
        if (Result)
        {
            V_VT(Result) = VT_BSTR;
            V_BSTR(Result) = SysAllocString(Text);
        }
        return S_OK;
    }
    return DISP_E_MEMBERNOTFOUND;
}

static const IDispatchVtbl DataVtbl =
{
    .QueryInterface = DataQueryInterface, .AddRef = DataAddRef, .Release = DataRelease,
    .GetTypeInfoCount = DataGetTypeInfoCount, .GetTypeInfo = DataGetTypeInfo,
    .GetIDsOfNames = DataGetIDsOfNames, .Invoke = DataInvoke
};

static HOST_DATA *CreateData(VOID)
{
    HOST_DATA *This = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*This));
    if (This)
    {
        This->IDispatch.lpVtbl = &DataVtbl;
        This->Ref = 1;
    }
    return This;
}

static HRESULT WINAPI ExternalInvoke(IDispatch *iface, DISPID Id, REFIID Riid, LCID Lcid, WORD Flags, DISPPARAMS *Parameters,
                                     VARIANT *Result, EXCEPINFO *Error, UINT *Argument)
{
    HOST_EXTERNAL *This = (HOST_EXTERNAL *)((CHAR *)iface - offsetof(HOST_EXTERNAL, IDispatch));
    WCHAR Text[96] = L"";

    if (Result)
        VariantInit(Result);
    if (Id == 1 && (Flags & DISPATCH_METHOD))
    {
        This->PingCount++;
        if (Parameters && Parameters->cArgs >= 1 && Parameters->rgvarg[0].vt == VT_BSTR)
        {
            StringCchCopyW(This->LastPing, ARRAYSIZE(This->LastPing), V_BSTR(&Parameters->rgvarg[0]));
            StringCchPrintfW(Text, ARRAYSIZE(Text), L"Pong:%s", V_BSTR(&Parameters->rgvarg[0]));
        }
        else if (Parameters && Parameters->cArgs >= 1)
            StringCchPrintfW(Text, ARRAYSIZE(Text), L"Pong:vt%d", (INT)Parameters->rgvarg[0].vt);
        else
            StringCchCopyW(This->LastPing, ARRAYSIZE(This->LastPing), L"(no text)");
        if (Result)
        {
            V_VT(Result) = VT_BSTR;
            V_BSTR(Result) = SysAllocString(Text);
        }
        return S_OK;
    }
    if (Id == 2 && (Flags & DISPATCH_PROPERTYGET))
    {
        This->ValueCount++;
        if (Result)
        {
            V_VT(Result) = VT_I4;
            V_I4(Result) = 77;
        }
        return S_OK;
    }
    if (Id == 3 && (Flags & DISPATCH_METHOD))
    {
        /* The page hands over a function: keep it, the test calls it later. */
        if (Parameters && Parameters->cArgs >= 1 && Parameters->rgvarg[0].vt == VT_DISPATCH)
        {
            This->Callback = Parameters->rgvarg[0].pdispVal;
            IDispatch_AddRef(This->Callback);
        }
        return S_OK;
    }
    if (Id == 4 && (Flags & DISPATCH_METHOD))
    {
        /* The host calls the function back before it returns, the way a synchronous read(callback) does. */
        if (Parameters && Parameters->cArgs >= 1 && Parameters->rgvarg[0].vt == VT_DISPATCH)
        {
            DISPPARAMS Call = { NULL, NULL, 0, 0 };
            VARIANT Result;
            VariantInit(&Result);
            This->SyncStatus = IDispatch_Invoke(Parameters->rgvarg[0].pdispVal, DISPID_VALUE, &IID_NULL, LOCALE_NEUTRAL,
                                                 DISPATCH_METHOD, &Call, &Result, NULL, NULL);
            VariantClear(&Result);
            This->SyncCount++;
        }
        return S_OK;
    }
    if (Id == 5 && (Flags & DISPATCH_METHOD))
    {
        /* The host hands out an object of its own: the page reads, writes and calls its members. */
        This->DataCount++;
        if (!This->Data)
            This->Data = CreateData();
        if (Result && This->Data)
        {
            V_VT(Result) = VT_DISPATCH;
            V_DISPATCH(Result) = &This->Data->IDispatch;
            IDispatch_AddRef(V_DISPATCH(Result));
        }
        return S_OK;
    }
    return DISP_E_MEMBERNOTFOUND;
}

static const IDispatchVtbl ExternalVtbl =
{
    .QueryInterface = External_IDispatch_QueryInterface, .AddRef = External_IDispatch_AddRef, .Release = External_IDispatch_Release,
    .GetTypeInfoCount = ExternalGetTypeInfoCount, .GetTypeInfo = ExternalGetTypeInfo,
    .GetIDsOfNames = ExternalGetIDsOfNames, .Invoke = ExternalInvoke
};

static HRESULT WINAPI ExternalGetSafety(IObjectSafety *iface, REFIID Riid, DWORD *Supported, DWORD *Enabled)
{
    *Supported = INTERFACESAFE_FOR_UNTRUSTED_CALLER | INTERFACESAFE_FOR_UNTRUSTED_DATA;
    *Enabled = INTERFACESAFE_FOR_UNTRUSTED_CALLER | INTERFACESAFE_FOR_UNTRUSTED_DATA;
    return S_OK;
}

static HRESULT WINAPI ExternalSetSafety(IObjectSafety *iface, REFIID Riid, DWORD Mask, DWORD Enabled)
{
    return S_OK;
}

static const IObjectSafetyVtbl ExternalSafetyVtbl =
{
    .QueryInterface = External_IObjectSafety_QueryInterface, .AddRef = External_IObjectSafety_AddRef,
    .Release = External_IObjectSafety_Release, .GetInterfaceSafetyOptions = ExternalGetSafety,
    .SetInterfaceSafetyOptions = ExternalSetSafety
};

static HOST_EXTERNAL *CreateExternal(VOID)
{
    HOST_EXTERNAL *This = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*This));
    if (!This)
        return NULL;
    This->IDispatch.lpVtbl = &ExternalVtbl;
    This->IObjectSafety.lpVtbl = &ExternalSafetyVtbl;
    This->Ref = 1;
    return This;
}

/* Calls a function the page handed over, the way a host does. */
static HRESULT CallPageFunction(IDispatch *Function, LPCWSTR Argument)
{
    DISPPARAMS Parameters;
    VARIANT Args[1], Result;
    HRESULT hr;

    VariantInit(&Args[0]);
    V_VT(&Args[0]) = VT_BSTR;
    V_BSTR(&Args[0]) = SysAllocString(Argument);
    Parameters.rgvarg = Args;
    Parameters.rgdispidNamedArgs = NULL;
    Parameters.cArgs = 1;
    Parameters.cNamedArgs = 0;
    VariantInit(&Result);
    hr = IDispatch_Invoke(Function, DISPID_VALUE, &IID_NULL, LOCALE_NEUTRAL, DISPATCH_METHOD, &Parameters, &Result, NULL, NULL);
    VariantClear(&Result);
    VariantClear(&Args[0]);
    return hr;
}

/* Calls a function the page handed over with two distinct arguments: rgvarg[0] is the last one. */
static HRESULT CallPageFunction2(IDispatch *Function, VARIANT *Arguments)
{
    DISPPARAMS Parameters;
    VARIANT Result;
    HRESULT hr;

    Parameters.rgvarg = Arguments;
    Parameters.rgdispidNamedArgs = NULL;
    Parameters.cArgs = 2;
    Parameters.cNamedArgs = 0;
    VariantInit(&Result);
    hr = IDispatch_Invoke(Function, DISPID_VALUE, &IID_NULL, LOCALE_NEUTRAL, DISPATCH_METHOD, &Parameters, &Result, NULL, NULL);
    VariantClear(&Result);
    return hr;
}

/* ---------------- loading ---------------- */

static IStream *CreateTextStream(const CHAR *Text)
{
    IStream *Stream = NULL;
    LARGE_INTEGER Zero;
    HRESULT hr;

    hr = CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    ok(hr == S_OK, "CreateStreamOnHGlobal returned %08lx\n", hr);
    if (FAILED(hr))
        return NULL;
    hr = Stream->lpVtbl->Write(Stream, Text, (ULONG)strlen(Text), NULL);
    ok(hr == S_OK, "IStream::Write returned %08lx\n", hr);
    Zero.QuadPart = 0;
    IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
    return Stream;
}

static VOID LoadFromStream(IHTMLDocument2 *Document)
{
    IPersistStreamInit *Persist = NULL;
    IStream *Stream;
    HRESULT hr;

    hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersistStreamInit, (VOID **)&Persist);
    ok(hr == S_OK, "QueryInterface(IPersistStreamInit) returned %08lx\n", hr);
    if (!Persist)
        return;
    Stream = CreateTextStream(PageHtml);
    hr = IPersistStreamInit_Load(Persist, Stream);
    ok(hr == S_OK, "IPersistStreamInit::Load returned %08lx\n", hr);
    if (Stream)
        IStream_Release(Stream);
    IPersistStreamInit_Release(Persist);
}

static VOID CheckLoadedPage(IHTMLDocument2 *Document)
{
    IHTMLDocument3 *Document3 = NULL;
    IHTMLElement *Element = NULL, *Body = NULL;
    BSTR Text;
    HRESULT hr;

    hr = IHTMLDocument2_get_body(Document, &Body);
    ok(hr == S_OK && Body, "get_body returned %08lx %p\n", hr, Body);
    if (Body)
    {
        hr = IHTMLElement_get_tagName(Body, &Text);
        ok(hr == S_OK && Text && !wcscmp(Text, L"BODY"), "body tagName returned %08lx \"%ls\"\n", hr, Text ? Text : L"(null)");
        SysFreeString(Text);
        hr = IHTMLElement_get_innerText(Body, &Text);
        ok(hr == S_OK && Text && !wcscmp(Text, L"text"), "body innerText returned %08lx \"%ls\"\n", hr, Text ? Text : L"(null)");
        SysFreeString(Text);
        IHTMLElement_Release(Body);
    }
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IHTMLDocument3, (VOID **)&Document3);
    ok(hr == S_OK, "QueryInterface(IHTMLDocument3) returned %08lx\n", hr);
    if (Document3)
    {
        hr = IHTMLDocument3_getElementById(Document3, L"e", &Element);
        ok(hr == S_OK && Element, "getElementById(e) returned %08lx %p\n", hr, Element);
        if (Element)
        {
            hr = IHTMLElement_get_tagName(Element, &Text);
            ok(hr == S_OK && Text && !wcscmp(Text, L"B"), "element tagName returned %08lx \"%ls\"\n", hr, Text ? Text : L"(null)");
            SysFreeString(Text);
            hr = IHTMLElement_get_id(Element, &Text);
            ok(hr == S_OK && Text && !wcscmp(Text, L"e"), "element id returned %08lx \"%ls\"\n", hr, Text ? Text : L"(null)");
            SysFreeString(Text);
            hr = IHTMLElement_get_innerText(Element, &Text);
            ok(hr == S_OK && Text && !wcscmp(Text, L"text"), "element innerText returned %08lx \"%ls\"\n", hr, Text ? Text : L"(null)");
            SysFreeString(Text);
            IHTMLElement_Release(Element);
        }
        Element = (IHTMLElement *)0x1234;
        hr = IHTMLDocument3_getElementById(Document3, L"missing", &Element);
        ok(hr == S_OK && !Element, "getElementById(missing) returned %08lx %p\n", hr, Element);
        IHTMLDocument3_Release(Document3);
    }
}

/* ---------------- test 1: creation ---------------- */

START_TEST(DocumentCreate)
{
    static const struct { PCSTR Name; REFIID Interface; } Interfaces[] =
    {
        { "IHTMLDocument2", &IID_IHTMLDocument2 }, { "IDispatch", &IID_IDispatch }, { "IDispatchEx", &IID_IDispatchEx },
        { "IPersist", &IID_IPersist }, { "IPersistStreamInit", &IID_IPersistStreamInit },
        { "IPersistMoniker", &IID_IPersistMoniker }, { "IPersistFile", &IID_IPersistFile },
        { "IOleObject", &IID_IOleObject }, { "IOleInPlaceObjectWindowless", &IID_IOleInPlaceObjectWindowless },
        { "IOleInPlaceActiveObject", &IID_IOleInPlaceActiveObject }, { "IOleControl", &IID_IOleControl },
        { "IViewObject2", &IID_IViewObject2 }, { "IViewObjectEx", &IID_IViewObjectEx },
        { "IConnectionPointContainer", &IID_IConnectionPointContainer }, { "IServiceProvider", &IID_IServiceProvider },
        { "IObjectWithSite", &IID_IObjectWithSite }, { "IHTMLDocument3", &IID_IHTMLDocument3 },
    };
    IHTMLDocument2 *Document;
    IHTMLWindow2 *Window = NULL;
    IDispatch *External = (IDispatch *)0x1234, *Script = NULL;
    IHTMLElement *Body = (IHTMLElement *)0x1234;
    IConnectionPointContainer *Container = NULL;
    IConnectionPoint *Point = NULL;
    IEnumConnectionPoints *Points = NULL;
    LPOLESTR Name = L"execScript";
    DISPID Id = 0;
    CLSID ClassId;
    BSTR Text;
    HRESULT hr;
    UINT Index;

    CoInitialize(NULL);
    Document = CreateDocument();
    if (!Document)
    {
        win_skip("CLSID_HTMLDocument cannot be created\n");
        CoUninitialize();
        return;
    }
    for (Index = 0; Index < ARRAYSIZE(Interfaces); Index++)
    {
        VOID *Object = NULL;
        hr = IHTMLDocument2_QueryInterface(Document, Interfaces[Index].Interface, &Object);
        ok(hr == S_OK, "QueryInterface(%s) returned %08lx\n", Interfaces[Index].Name, hr);
        if (Object)
            IUnknown_Release((IUnknown *)Object);
    }
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersist, (VOID **)&Script);
    if (SUCCEEDED(hr))
    {
        hr = IPersist_GetClassID((IPersist *)Script, &ClassId);
        ok(hr == S_OK && IsEqualGUID(&ClassId, &CLSID_HTMLDocument), "IPersist::GetClassID returned %08lx\n", hr);
        IUnknown_Release(Script);
    }
    Script = NULL;
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IOleObject, (VOID **)&Script);
    if (SUCCEEDED(hr))
    {
        hr = IOleObject_GetUserClassID((IOleObject *)Script, &ClassId);
        ok(hr == S_OK && IsEqualGUID(&ClassId, &CLSID_HTMLDocument), "IOleObject::GetUserClassID returned %08lx\n", hr);
        hr = IOleObject_SetHostNames((IOleObject *)Script, L"test container", L"test object");
        ok(hr == S_OK, "SetHostNames returned %08lx\n", hr);
        hr = IOleObject_SetHostNames((IOleObject *)Script, NULL, NULL);
        ok(hr == S_OK, "SetHostNames(NULL, NULL) returned %08lx\n", hr);
        IUnknown_Release(Script);
    }
    Script = NULL;
    hr = GetReadyState(Document, &Id);
    ok(hr == S_OK && Id == READYSTATE_UNINITIALIZED, "Invoke(DISPID_READYSTATE) returned %08lx state %ld\n", hr, (LONG)Id);
    hr = IHTMLDocument2_get_readyState(Document, &Text);
    ok(hr == S_OK && Text && !wcscmp(Text, L"uninitialized"), "get_readyState returned %08lx \"%ls\"\n", hr, Text ? Text : L"(null)");
    SysFreeString(Text);
    hr = IHTMLDocument2_get_URL(Document, &Text);
    ok(hr == S_OK && Text && !wcscmp(Text, L"about:blank"), "get_URL returned %08lx \"%ls\"\n", hr, Text ? Text : L"(null)");
    SysFreeString(Text);
    hr = GetTitle(Document, &Text);
    ok(hr == S_OK && Text && !*Text, "get_title returned %08lx \"%ls\"\n", hr, Text ? Text : L"(null)");
    SysFreeString(Text);
    hr = IHTMLDocument2_get_body(Document, &Body);
    ok(hr == S_OK && !Body, "get_body returned %08lx %p\n", hr, Body);
    hr = IHTMLDocument2_get_Script(Document, &Script);
    ok(hr == S_OK && Script, "get_Script returned %08lx %p\n", hr, Script);
    if (Script)
    {
        hr = IDispatch_GetIDsOfNames(Script, &IID_NULL, &Name, 1, LOCALE_SYSTEM_DEFAULT, &Id);
        ok(hr == S_OK && Id == DISPID_IHTMLWINDOW2_EXECSCRIPT, "script GetIDsOfNames(execScript) returned %08lx dispid %ld\n",
           hr, (LONG)Id);
        IUnknown_Release(Script);
    }
    hr = IHTMLDocument2_get_parentWindow(Document, &Window);
    ok(hr == S_OK && Window, "get_parentWindow returned %08lx %p\n", hr, Window);
    if (Window)
    {
        hr = IHTMLWindow2_get_external(Window, &External);
        ok(hr == S_OK && !External, "get_external without a site returned %08lx %p\n", hr, External);
        hr = ExecScript(Window, L"1", L"javascript");
        ok(hr == S_OK, "execScript on a fresh document returned %08lx\n", hr);
        hr = IHTMLWindow2_QueryInterface(Window, &IID_IConnectionPointContainer, (VOID **)&Container);
        ok(hr == S_OK, "window QueryInterface(IConnectionPointContainer) returned %08lx\n", hr);
        if (SUCCEEDED(hr))
        {
            hr = IConnectionPointContainer_FindConnectionPoint(Container, &DIID_HTMLWindowEvents2, &Point);
            ok(hr == S_OK, "window FindConnectionPoint(HTMLWindowEvents2) returned %08lx\n", hr);
            if (Point)
                IConnectionPoint_Release(Point);
            IConnectionPointContainer_Release(Container);
        }
        Container = NULL;
        IHTMLWindow2_Release(Window);
    }
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IConnectionPointContainer, (VOID **)&Container);
    if (SUCCEEDED(hr))
    {
        hr = IConnectionPointContainer_FindConnectionPoint(Container, &DIID_HTMLDocumentEvents2, &Point);
        ok(hr == S_OK, "document FindConnectionPoint(HTMLDocumentEvents2) returned %08lx\n", hr);
        if (Point)
            IConnectionPoint_Release(Point);
        Point = NULL;
        hr = IConnectionPointContainer_FindConnectionPoint(Container, &IID_IPropertyNotifySink, &Point);
        ok(hr == S_OK, "document FindConnectionPoint(IPropertyNotifySink) returned %08lx\n", hr);
        if (Point)
            IConnectionPoint_Release(Point);
        hr = IConnectionPointContainer_EnumConnectionPoints(Container, &Points);
        ok(hr == S_OK, "EnumConnectionPoints returned %08lx\n", hr);
        if (SUCCEEDED(hr))
            IEnumConnectionPoints_Release(Points);
        IConnectionPointContainer_Release(Container);
    }
    else
        skip("no IConnectionPointContainer on the document\n");
    hr = IHTMLDocument2_get_parentWindow(Document, &Window);
    ok(hr == S_OK && Window, "get_parentWindow before releasing the document returned %08lx %p\n", hr, Window);
    IHTMLDocument2_Release(Document);
    if (Window)
    {
        {
            VARIANT Result;
            VariantInit(&Result);
            hr = IHTMLWindow2_execScript(Window, L"var held = 1", L"javascript", &Result);
            ok(hr == E_ACCESSDENIED, "execScript through a held window after the document was released returned %08lx, expected 80070005\n", hr);
            VariantClear(&Result);
        }
        IHTMLWindow2_Release(Window);
    }
    PumpMessages();
    CoUninitialize();
}

/* ---------------- test 2: loading from a stream and from a moniker, in-place activation ---------------- */

START_TEST(DocumentLoad)
{
    IHTMLDocument2 *Document;
    IHTMLWindow2 *Window = NULL;
    SINK *Sink;
    IPersistStreamInit *Persist = NULL;
    IPersistMoniker *MonikerPersist = NULL;
    IOleObject *Object = NULL;
    IOleInPlaceActiveObject *Active = NULL;
    IOleInPlaceObjectWindowless *InPlace = NULL;
    HOST_SITE *Site;
    HWND Host = NULL, Child;
    IMoniker *Moniker = NULL;
    LPOLESTR DisplayName = NULL;
    IStream *Stream;
    IHTMLElement *Body = NULL;
    WCHAR Path[MAX_PATH], Url[INTERNET_MAX_URL_LENGTH];
    HANDLE File;
    DWORD Written, Size;
    BSTR Text;
    LONG State;
    BOOL Complete;
    DWORD Cookie, EventCookie;
    HRESULT hr;

    CoInitialize(NULL);
    Document = CreateDocument();
    if (!Document)
    {
        win_skip("CLSID_HTMLDocument cannot be created\n");
        CoUninitialize();
        return;
    }
    Sink = CreateSink();
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersistStreamInit, (VOID **)&Persist);
    ok(hr == S_OK, "QueryInterface(IPersistStreamInit) returned %08lx\n", hr);
    Cookie = Advise((IUnknown *)Document, &IID_IPropertyNotifySink, &Sink->IUnknown, "IPropertyNotifySink");
    EventCookie = Advise((IUnknown *)Document, &DIID_HTMLDocumentEvents2, &Sink->IUnknown, "HTMLDocumentEvents2");
    Stream = CreateTextStream(PageHtml);
    hr = IPersistStreamInit_Load(Persist, Stream);
    ok(hr == S_OK, "IPersistStreamInit::Load returned %08lx\n", hr);
    if (Stream)
        IStream_Release(Stream);
    hr = GetReadyState(Document, &State);
    ok(hr == S_OK && State == READYSTATE_LOADING, "Invoke(DISPID_READYSTATE) after Load returned %08lx state %ld\n", hr, State);
    ok(CountDispid(Sink->Notified, Sink->NotifiedCount, DISPID_READYSTATE) >= 1,
       "ready state notifications delivered inside Load: %d\n", CountDispid(Sink->Notified, Sink->NotifiedCount, DISPID_READYSTATE));
    Complete = WaitForComplete(Document, Sink);
    ok(Complete, "stream load: document did not reach READYSTATE_COMPLETE\n");
    hr = GetReadyState(Document, &State);
    ok(hr == S_OK && State == READYSTATE_COMPLETE, "Invoke(DISPID_READYSTATE) returned %08lx state %ld\n", hr, State);
    hr = IHTMLDocument2_get_readyState(Document, &Text);
    ok(hr == S_OK && Text && !wcscmp(Text, L"complete"), "get_readyState returned %08lx \"%ls\"\n", hr, Text ? Text : L"(null)");
    SysFreeString(Text);
    ok(CountDispid(Sink->Notified, Sink->NotifiedCount, DISPID_READYSTATE) >= 3, "ready state notifications: %d\n",
       CountDispid(Sink->Notified, Sink->NotifiedCount, DISPID_READYSTATE));
    ok(CountDispid(Sink->Events, Sink->EventCount, DISPID_HTMLDOCUMENTEVENTS2_ONREADYSTATECHANGE) >= 1,
       "onreadystatechange fired %d times on HTMLDocumentEvents2\n",
       CountDispid(Sink->Events, Sink->EventCount, DISPID_HTMLDOCUMENTEVENTS2_ONREADYSTATECHANGE));
    ok(Sink->IncompleteInvokes == 0, "%ld event invokes came without a result, exception or argument error buffer\n",
       Sink->IncompleteInvokes);
    Unadvise((IUnknown *)Document, &DIID_HTMLDocumentEvents2, EventCookie);
    ok(CountDispid(Sink->Notified, Sink->NotifiedCount, DISPID_IHTMLDOCUMENT2_TITLE) >= 1, "title notifications: %d\n",
       CountDispid(Sink->Notified, Sink->NotifiedCount, DISPID_IHTMLDOCUMENT2_TITLE));
    CheckTitle(Document, L"Probe", "stream load");
    hr = IHTMLDocument2_get_URL(Document, &Text);
    ok(hr == S_OK && Text && !wcscmp(Text, L"about:blank"), "get_URL returned %08lx \"%ls\"\n", hr, Text ? Text : L"(null)");
    SysFreeString(Text);
    CheckLoadedPage(Document);
    hr = IPersistStreamInit_IsDirty(Persist);
    ok(hr == S_FALSE, "IPersistStreamInit::IsDirty returned %08lx\n", hr);
    Stream = CreateTextStream("");
    hr = IPersistStreamInit_Save(Persist, Stream, TRUE);
    ok(hr == S_OK, "IPersistStreamInit::Save returned %08lx\n", hr);
    IStream_Release(Stream);
    IPersistStreamInit_Release(Persist);
    Unadvise((IUnknown *)Document, &IID_IPropertyNotifySink, Cookie);

    GetTempPathW(MAX_PATH, Path);
    StringCchCatW(Path, MAX_PATH, L"mshtml57-load.html");
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFile(%ls) failed %lu\n", Path, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        WriteFile(File, FileHtml, sizeof(FileHtml) - 1, &Written, NULL);
        CloseHandle(File);
    }
    Size = ARRAYSIZE(Url);
    hr = UrlCreateFromPathW(Path, Url, &Size, 0);
    ok(hr == S_OK, "UrlCreateFromPath returned %08lx\n", hr);
    hr = CreateURLMoniker(NULL, Url, &Moniker);
    ok(hr == S_OK, "CreateURLMoniker returned %08lx\n", hr);
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersistMoniker, (VOID **)&MonikerPersist);
    ok(hr == S_OK, "QueryInterface(IPersistMoniker) returned %08lx\n", hr);
    if (Moniker && MonikerPersist)
    {
        Sink->NotifiedCount = 0;
        Cookie = Advise((IUnknown *)Document, &IID_IPropertyNotifySink, &Sink->IUnknown, "IPropertyNotifySink (moniker)");
        hr = IPersistMoniker_Load(MonikerPersist, FALSE, Moniker, NULL, 0);
        ok(hr == S_OK, "IPersistMoniker::Load(file moniker) returned %08lx\n", hr);
        hr = GetReadyState(Document, &State);
        ok(hr == S_OK && State == READYSTATE_LOADING, "Invoke(DISPID_READYSTATE) after IPersistMoniker::Load returned %08lx state %ld\n",
           hr, State);
        Complete = WaitForComplete(Document, Sink);
        ok(Complete, "moniker load: document did not reach READYSTATE_COMPLETE\n");
        CheckTitle(Document, L"From moniker", "moniker load");
        hr = IHTMLDocument2_get_URL(Document, &Text);
        ok(hr == S_OK && Text, "get_URL after the moniker load returned %08lx\n", hr);
        if (Text)
        {
            hr = IMoniker_GetDisplayName(Moniker, NULL, NULL, &DisplayName);
            ok(hr == S_OK && DisplayName && !wcsicmp(Text, DisplayName), "get_URL gave \"%ls\", the moniker's display name is \"%ls\"\n",
               Text, DisplayName ? DisplayName : L"(null)");
            SysFreeString(Text);
            CoTaskMemFree(DisplayName);
        }
        hr = IHTMLDocument2_get_body(Document, &Body);
        ok(hr == S_OK && Body, "moniker load: get_body returned %08lx %p\n", hr, Body);
        if (Body)
        {
            hr = IHTMLElement_get_innerText(Body, &Text);
            ok(hr == S_OK && Text && !wcscmp(Text, L"moniker"), "moniker load: body innerText returned %08lx \"%ls\"\n", hr,
               Text ? Text : L"(null)");
            SysFreeString(Text);
            IHTMLElement_Release(Body);
        }
        Unadvise((IUnknown *)Document, &IID_IPropertyNotifySink, Cookie);
        IMoniker_Release(Moniker);
    }
    DeleteFileW(Path);
    IPersistMoniker_Release(MonikerPersist);

    Host = CreateHostWindow();
    ok(Host != NULL, "CreateWindow failed %lu\n", GetLastError());
    Site = CreateSite(NULL);
    Site->Window = Host;
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IOleObject, (VOID **)&Object);
    ok(hr == S_OK, "QueryInterface(IOleObject) returned %08lx\n", hr);
    hr = IOleObject_SetClientSite(Object, &Site->IOleClientSite);
    ok(hr == S_OK, "IOleObject::SetClientSite returned %08lx\n", hr);
    Child = FindWindowExW(Host, NULL, L"Internet Explorer_Server", NULL);
    ok(!Child, "a document window exists before activation: %p\n", Child);
    hr = IOleObject_DoVerb(Object, OLEIVERB_SHOW, NULL, &Site->IOleClientSite, -1, Host, NULL);
    ok(hr == S_OK, "IOleObject::DoVerb(OLEIVERB_SHOW) returned %08lx\n", hr);
    ok(Site->InPlaceCalls == 3, "site in-place calls 0x%x, expected CanInPlaceActivate and OnInPlaceActivate\n", Site->InPlaceCalls);
    Child = FindWindowExW(Host, NULL, L"Internet Explorer_Server", NULL);
    ok(Child != NULL, "no document window of class Internet Explorer_Server after DoVerb(SHOW)\n");
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IOleInPlaceActiveObject, (VOID **)&Active);
    ok(hr == S_OK, "QueryInterface(IOleInPlaceActiveObject) returned %08lx\n", hr);
    if (Active && Child)
    {
        HWND Window2 = NULL;
        hr = IOleInPlaceActiveObject_GetWindow(Active, &Window2);
        ok(hr == S_OK && Window2 == Child, "IOleInPlaceActiveObject::GetWindow returned %08lx %p, expected %p\n", hr, Window2, Child);
    }
    if (Active)
        IOleInPlaceActiveObject_Release(Active);
    hr = IHTMLDocument2_get_parentWindow(Document, &Window);
    ok(hr == S_OK && Window, "get_parentWindow after activation returned %08lx %p\n", hr, Window);
    if (Window)
    {
        hr = ExecScript(Window, L"document.title = 'Activated'", L"javascript");
        ok(hr == S_OK, "execScript after activation returned %08lx\n", hr);
        CheckTitle(Document, L"Activated", "after activation");
        IHTMLWindow2_Release(Window);
    }
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IOleInPlaceObjectWindowless, (VOID **)&InPlace);
    ok(hr == S_OK, "QueryInterface(IOleInPlaceObjectWindowless) returned %08lx\n", hr);
    if (InPlace)
    {
        hr = IOleInPlaceObjectWindowless_InPlaceDeactivate(InPlace);
        ok(hr == S_OK, "InPlaceDeactivate returned %08lx\n", hr);
        ok(Site->InPlaceCalls == 7, "site in-place calls 0x%x, expected OnInPlaceDeactivate too\n", Site->InPlaceCalls);
        Child = FindWindowExW(Host, NULL, L"Internet Explorer_Server", NULL);
        ok(!Child, "the document window still exists after InPlaceDeactivate: %p\n", Child);
        IOleInPlaceObjectWindowless_Release(InPlace);
    }
    hr = IOleObject_SetClientSite(Object, NULL);
    ok(hr == S_OK, "IOleObject::SetClientSite(NULL) returned %08lx\n", hr);
    IOleObject_Release(Object);
    IHTMLDocument2_Release(Document);
    PumpMessages();
    HeapFree(GetProcessHeap(), 0, Sink);
    IOleClientSite_Release(&Site->IOleClientSite);
    if (Host)
        DestroyWindow(Host);
    CoUninitialize();
}

/* ---------------- test 3: execScript ---------------- */

static VOID CheckWindowDispatchEx(IHTMLWindow2 *Window)
{
    IDispatchEx *DispatchEx = NULL;
    LPOLESTR Name = (LPOLESTR)L"document";
    BSTR Member;
    DISPID Id = DISPID_UNKNOWN, TypedId = DISPID_UNKNOWN;
    DISPPARAMS NoArguments = { NULL, NULL, 0, 0 };
    VARIANT Result;
    HRESULT hr;

    hr = IHTMLWindow2_QueryInterface(Window, &IID_IDispatchEx, (VOID **)&DispatchEx);
    ok(hr == S_OK && DispatchEx, "QueryInterface(window, IDispatchEx) returned %08lx %p\n", hr, DispatchEx);
    if (!DispatchEx)
        return;
    hr = IHTMLWindow2_GetIDsOfNames(Window, &IID_NULL, &Name, 1, LOCALE_USER_DEFAULT, &TypedId);
    ok(hr == S_OK, "GetIDsOfNames(document) returned %08lx\n", hr);
    Member = SysAllocString(L"document");
    hr = IDispatchEx_GetDispID(DispatchEx, Member, fdexNameCaseSensitive, &Id);
    SysFreeString(Member);
    ok(hr == S_OK && Id == TypedId, "GetDispID(document) returned %08lx, id %ld, GetIDsOfNames gave %ld\n", hr, Id, TypedId);
    VariantInit(&Result);
    hr = IDispatchEx_InvokeEx(DispatchEx, Id, LOCALE_USER_DEFAULT, DISPATCH_PROPERTYGET, &NoArguments, &Result, NULL, NULL);
    ok(hr == S_OK && V_VT(&Result) == VT_DISPATCH && V_DISPATCH(&Result),
       "InvokeEx(document, get) returned %08lx, vt %d\n", hr, V_VT(&Result));
    VariantClear(&Result);

    hr = ExecScript(Window, L"var lntDispatchExValue = 5", L"javascript");
    ok(hr == S_OK, "execScript(var lntDispatchExValue = 5) returned %08lx\n", hr);
    Id = DISPID_UNKNOWN;
    Member = SysAllocString(L"lntDispatchExValue");
    hr = IDispatchEx_GetDispID(DispatchEx, Member, fdexNameCaseSensitive, &Id);
    SysFreeString(Member);
    ok(hr == S_OK && Id != DISPID_UNKNOWN, "GetDispID(a script global) returned %08lx, id %ld\n", hr, Id);
    VariantInit(&Result);
    hr = IDispatchEx_InvokeEx(DispatchEx, Id, LOCALE_USER_DEFAULT, DISPATCH_PROPERTYGET, &NoArguments, &Result, NULL, NULL);
    ok(hr == S_OK && V_VT(&Result) == VT_I4 && V_I4(&Result) == 5,
       "InvokeEx(a script global, get) returned %08lx, vt %d\n", hr, V_VT(&Result));
    VariantClear(&Result);
    IDispatchEx_Release(DispatchEx);
}

START_TEST(DocumentScript)
{
    IHTMLDocument2 *Document;
    IHTMLWindow2 *Window = NULL;
    SINK *Sink;
    HRESULT hr;

    CoInitialize(NULL);
    Document = CreateDocument();
    if (!Document)
    {
        win_skip("CLSID_HTMLDocument cannot be created\n");
        CoUninitialize();
        return;
    }
    Sink = CreateSink();
    LoadFromStream(Document);
    ok(WaitForComplete(Document, Sink), "document did not reach READYSTATE_COMPLETE\n");
    hr = IHTMLDocument2_get_parentWindow(Document, &Window);
    ok(hr == S_OK && Window, "get_parentWindow returned %08lx %p\n", hr, Window);
    if (Window)
    {
        hr = ExecScript(Window, L"window.__x = 6 * 7", L"javascript");
        ok(hr == S_OK, "execScript returned %08lx\n", hr);
        hr = ExecScript(Window, L"document.title = String(window.__x)", L"javascript");
        ok(hr == S_OK, "execScript(title) returned %08lx\n", hr);
        CheckTitle(Document, L"42", "after execScript, without pumping");
        hr = ExecScript(Window, L"this is a syntax error (", L"javascript");
        ok(hr == JSCRIPT_EXCEPTION, "execScript(syntax error) returned %08lx\n", hr);
        hr = ExecScript(Window, L"undefinedFunction()", L"javascript");
        ok(hr == JSCRIPT_EXCEPTION, "execScript(runtime error) returned %08lx\n", hr);
        hr = ExecScript(Window, L"1", L"jscript");
        ok(hr == S_OK, "execScript(language jscript) returned %08lx\n", hr);
        hr = ExecScript(Window, L"1", L"");
        ok(hr == S_OK, "execScript(language empty) returned %08lx\n", hr);
        hr = ExecScript(Window, L"", L"javascript");
        ok(hr == E_INVALIDARG, "execScript(empty code) returned %08lx\n", hr);
        hr = ExecScript(Window, L"document.title = typeof document.getElementById", L"javascript");
        ok(hr == S_OK, "execScript(typeof getElementById) returned %08lx\n", hr);
        CheckTitle(Document, L"object", "typeof document.getElementById");
        CheckWindowDispatchEx(Window);
        IHTMLWindow2_Release(Window);
    }
    IHTMLDocument2_Release(Document);
    PumpMessages();
    HeapFree(GetProcessHeap(), 0, Sink);
    CoUninitialize();
}

/* ---------------- test 4: window.external and script errors through the site ---------------- */

START_TEST(DocumentExternal)
{
    IHTMLDocument2 *Document;
    IHTMLWindow2 *Window = NULL;
    SINK *Sink;
    HOST_EXTERNAL *External;
    HOST_SITE *Site;
    IOleObject *Object = NULL;
    IDispatch *Got = NULL;
    DWORD Cookie;
    HRESULT hr;

    CoInitialize(NULL);
    External = CreateExternal();
    Site = CreateSite(&External->IDispatch);
    Document = CreateDocument();
    if (!Document)
    {
        win_skip("CLSID_HTMLDocument cannot be created\n");
        IOleClientSite_Release(&Site->IOleClientSite);
        IDispatch_Release(&External->IDispatch);
        CoUninitialize();
        return;
    }
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IOleObject, (VOID **)&Object);
    ok(hr == S_OK, "QueryInterface(IOleObject) returned %08lx\n", hr);
    hr = IOleObject_SetClientSite(Object, &Site->IOleClientSite);
    ok(hr == S_OK, "IOleObject::SetClientSite returned %08lx\n", hr);
    hr = IHTMLDocument2_get_parentWindow(Document, &Window);
    ok(hr == S_OK && Window, "get_parentWindow returned %08lx %p\n", hr, Window);
    if (Window)
    {
        hr = IHTMLWindow2_get_external(Window, &Got);
        ok(hr == S_OK && Got, "get_external returned %08lx %p\n", hr, Got);
        if (Got)
            IDispatch_Release(Got);
        IHTMLWindow2_Release(Window);
        Window = NULL;
    }
    Sink = CreateSink();
    LoadFromStream(Document);
    ok(WaitForComplete(Document, Sink), "document did not reach READYSTATE_COMPLETE\n");
    hr = IHTMLDocument2_get_parentWindow(Document, &Window);
    ok(hr == S_OK && Window, "get_parentWindow after the load returned %08lx %p\n", hr, Window);
    if (!Window)
    {
        IOleObject_Release(Object);
        IHTMLDocument2_Release(Document);
        HeapFree(GetProcessHeap(), 0, Sink);
        IOleClientSite_Release(&Site->IOleClientSite);
        IDispatch_Release(&External->IDispatch);
        CoUninitialize();
        return;
    }
    Cookie = Advise((IUnknown *)Window, &DIID_HTMLWindowEvents2, &Sink->IUnknown, "HTMLWindowEvents2");

    hr = ExecScript(Window, L"window.external.Ping('hello')", L"javascript");
    ok(hr == S_OK, "execScript(window.external.Ping('hello')) returned %08lx\n", hr);
    ok(External->PingCount == 1, "the host got %d calls, expected 1\n", External->PingCount);
    ok(!wcscmp(External->LastPing, L"hello"), "the host got \"%ls\", expected \"hello\"\n", External->LastPing);
    hr = ExecScript(Window, L"document.title = window.external.Ping('x')", L"javascript");
    ok(hr == S_OK, "execScript(window.external.Ping('x') as a value) returned %08lx\n", hr);
    CheckTitle(Document, L"Pong:x", "a string returned by the host");
    hr = ExecScript(Window, L"document.title = typeof window.external", L"javascript");
    ok(hr == S_OK, "execScript(typeof window.external) returned %08lx\n", hr);
    CheckTitle(Document, L"object", "typeof window.external");
    hr = ExecScript(Window, L"document.title = String(window.external.Value)", L"javascript");
    ok(hr == S_OK, "execScript(window.external.Value) returned %08lx\n", hr);
    CheckTitle(Document, L"77", "a property read of the host object");
    ok(External->ValueCount == 1, "the host got %d Value gets, expected 1\n", External->ValueCount);
    hr = ExecScript(Window, L"document.title = window.external.Data().Url", L"javascript");
    ok(hr == S_OK, "execScript(window.external.Data().Url) returned %08lx\n", hr);
    CheckTitle(Document, L"host-data", "a property read on an object the host returned");
    hr = ExecScript(Window, L"window.external.Data().Name = 'written'; document.title = window.external.Data().Combine('a', 'b')",
                    L"javascript");
    ok(hr == S_OK, "execScript(a put and a method call on the host's object) returned %08lx\n", hr);
    CheckTitle(Document, L"ab", "a method call on an object the host returned");
    ok(External->Data && External->Data->Puts == 1 && !wcscmp(External->Data->Name, L"written"),
       "the host got %d Name puts \"%ls\", expected 1 \"written\"\n", External->Data ? External->Data->Puts : -1,
       External->Data ? External->Data->Name : L"(none)");
    hr = ExecScript(Window, L"document.title = window.external.Data().Name", L"javascript");
    ok(hr == S_OK, "execScript(a property read back from the host's object) returned %08lx\n", hr);
    CheckTitle(Document, L"written", "a property written on an object the host returned reads back");
    ok(External->DataCount == 4, "the host got %d Data calls, expected 4\n", External->DataCount);
    hr = ExecScript(Window, L"window.external.Ping('a', 'b')", L"javascript");
    ok(hr == S_OK, "execScript(window.external.Ping('a', 'b')) returned %08lx\n", hr);
    ok(External->PingCount == 3, "the host got %d calls, expected 3\n", External->PingCount);
    ok(!wcscmp(External->LastPing, L"b"), "the host got \"%ls\", expected \"b\": rgvarg[0] is the last argument\n", External->LastPing);
    hr = ExecScript(Window, L"window.external.Take(function (text) { document.title = text; })", L"javascript");
    ok(hr == S_OK, "execScript(window.external.Take(function)) returned %08lx\n", hr);
    ok(External->Callback != NULL, "the function argument did not reach the host as VT_DISPATCH\n");
    if (External->Callback)
    {
        hr = CallPageFunction(External->Callback, L"from host");
        ok(hr == S_OK, "calling the page function through IDispatch returned %08lx\n", hr);
        CheckTitle(Document, L"from host", "the page function called by the host");
        IDispatch_Release(External->Callback);
        External->Callback = NULL;
    }
    hr = ExecScript(Window, L"window.external.Take(function (a, b) { document.title = a + '|' + b; })", L"javascript");
    ok(hr == S_OK, "execScript(Take(two arguments)) returned %08lx\n", hr);
    if (External->Callback)
    {
        VARIANT Arguments[2];
        VariantInit(&Arguments[0]);
        V_VT(&Arguments[0]) = VT_I4;
        V_I4(&Arguments[0]) = 2;
        VariantInit(&Arguments[1]);
        V_VT(&Arguments[1]) = VT_BSTR;
        V_BSTR(&Arguments[1]) = SysAllocString(L"one");
        hr = CallPageFunction2(External->Callback, Arguments);
        ok(hr == S_OK, "calling the page function with two arguments returned %08lx\n", hr);
        CheckTitle(Document, L"one|2", "the page function's arguments in page order");
        VariantClear(&Arguments[1]);
        IDispatch_Release(External->Callback);
        External->Callback = NULL;
    }
    hr = ExecScript(Window, L"window.__sync = 'not called'; window.external.Sync(function () { window.__sync = 'called inside'; })", L"javascript");
    ok(hr == S_OK, "execScript(Sync(function)) returned %08lx\n", hr);
    ok(External->SyncCount == 1 && External->SyncStatus == S_OK,
       "the host called back inside its own Invoke %d times with %08lx\n", External->SyncCount, External->SyncStatus);
    hr = ExecScript(Window, L"document.title = window.__sync", L"javascript");
    CheckTitle(Document, L"called inside", "a function called by the host before the call returned");
    hr = ExecScript(Window, L"window.external.Take({ alpha: 'first', beta: 'second' })", L"javascript");
    ok(hr == S_OK, "execScript(Take(object)) returned %08lx\n", hr);
    if (External->Callback)
    {
        IDispatchEx *Ex = NULL;
        DISPID Member = DISPID_STARTENUM;
        BSTR Names[3] = { NULL, NULL, NULL };
        VARIANT Value;
        DISPPARAMS Get = { NULL, NULL, 0, 0 };
        UINT Count = 0;
        hr = IDispatch_QueryInterface(External->Callback, &IID_IDispatchEx, (VOID **)&Ex);
        ok(hr == S_OK, "QueryInterface(IDispatchEx) on a page object returned %08lx\n", hr);
        if (Ex)
        {
            while (Count < 2 && IDispatchEx_GetNextDispID(Ex, fdexEnumAll, Member, &Member) == S_OK)
            {
                hr = IDispatchEx_GetMemberName(Ex, Member, &Names[Count]);
                ok(hr == S_OK, "GetMemberName returned %08lx\n", hr);
                Count++;
            }
            ok(Count == 2 && Names[0] && Names[1] && !wcscmp(Names[0], L"alpha") && !wcscmp(Names[1], L"beta"),
               "the host enumerated %d members of the page object: %ls %ls\n", Count, Names[0] ? Names[0] : L"(null)", Names[1] ? Names[1] : L"(null)");
            VariantInit(&Value);
            if (Names[0])
            {
                hr = IDispatchEx_GetDispID(Ex, Names[0], 0, &Member);
                hr = IDispatchEx_InvokeEx(Ex, Member, LOCALE_NEUTRAL, DISPATCH_PROPERTYGET, &Get, &Value, NULL, NULL);
                ok(hr == S_OK && V_VT(&Value) == VT_BSTR && !wcscmp(V_BSTR(&Value), L"first"), "alpha read back as %08lx vt %d %ls\n", hr, V_VT(&Value), V_VT(&Value) == VT_BSTR ? V_BSTR(&Value) : L"");
            }
            VariantClear(&Value);
            hr = IDispatchEx_GetDispID(Ex, L"nope", 0, &Member);
            ok(hr == DISP_E_UNKNOWNNAME, "GetDispID of a missing member returned %08lx\n", hr);
            IDispatchEx_Release(Ex);
        }
        SysFreeString(Names[0]);
        SysFreeString(Names[1]);
        IDispatch_Release(External->Callback);
        External->Callback = NULL;
    }
    hr = ExecScript(Window, L"window.external.Missing()", L"javascript");
    ok(hr == JSCRIPT_EXCEPTION, "execScript(window.external.Missing()) returned %08lx\n", hr);
    ok(Site->ScriptErrors == 1, "the site got %d script error reports for the uncaught missing member, expected 1\n", Site->ScriptErrors);
    hr = ExecScript(Window,
                    L"try { window.external.Missing(); document.title = 'no error'; } catch (e) { document.title = 'caught'; }",
                    L"javascript");
    ok(hr == S_OK, "execScript(try/catch) returned %08lx\n", hr);
    CheckTitle(Document, L"caught", "a missing member caught by the page");
    ok(Site->ScriptErrors == 1, "a caught error was reported to the site %d times, expected still 1\n", Site->ScriptErrors);
    hr = ExecScript(Window, L"undefinedFunction()", L"javascript");
    ok(hr == JSCRIPT_EXCEPTION, "execScript(uncaught runtime error) returned %08lx\n", hr);
    ok(Site->ScriptErrors == 2, "the site got %d script error reports, expected 2\n", Site->ScriptErrors);
    ok(CountDispid(Sink->Events, Sink->EventCount, DISPID_HTMLWINDOWEVENTS2_ONERROR) == 2,
       "onerror fired %d times on HTMLWindowEvents2, expected 2\n", CountDispid(Sink->Events, Sink->EventCount, DISPID_HTMLWINDOWEVENTS2_ONERROR));
    Unadvise((IUnknown *)Window, &DIID_HTMLWindowEvents2, Cookie);
    IHTMLWindow2_Release(Window);
    hr = IOleObject_SetClientSite(Object, NULL);
    ok(hr == S_OK, "IOleObject::SetClientSite(NULL) returned %08lx\n", hr);
    IOleObject_Release(Object);
    IHTMLDocument2_Release(Document);
    PumpMessages();
    HeapFree(GetProcessHeap(), 0, Sink);
    IOleClientSite_Release(&Site->IOleClientSite);
    IDispatch_Release(&External->IDispatch);
    CoUninitialize();
}

/* ---------------- test 6: open / write / close ---------------- */

static HRESULT ExecScriptDocument(IHTMLDocument2 *Document, LPCWSTR Code, LPCWSTR Language)
{
    IHTMLWindow2 *Window = NULL;
    HRESULT hr;

    hr = IHTMLDocument2_get_parentWindow(Document, &Window);
    if (FAILED(hr))
        return hr;
    hr = ExecScript(Window, Code, Language);
    IHTMLWindow2_Release(Window);
    return hr;
}

static void LoadFromStreamText(IHTMLDocument2 *Document, const CHAR *Text)
{
    IPersistStreamInit *Persist = NULL;
    IStream *Stream;
    HRESULT hr;

    hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersistStreamInit, (VOID **)&Persist);
    if (FAILED(hr))
        return;
    Stream = CreateTextStream(Text);
    hr = IPersistStreamInit_Load(Persist, Stream);
    ok(hr == S_OK, "IPersistStreamInit::Load returned %08lx\n", hr);
    if (Stream)
        IStream_Release(Stream);
    IPersistStreamInit_Release(Persist);
}

static SAFEARRAY *MakeWriteArray(LPCWSTR Text)
{
    SAFEARRAY *Array;
    SAFEARRAYBOUND Bound = { 1, 0 };
    VARIANT Item;
    LONG Index = 0;

    Array = SafeArrayCreate(VT_VARIANT, 1, &Bound);
    if (!Array)
        return NULL;
    VariantInit(&Item);
    V_VT(&Item) = VT_BSTR;
    V_BSTR(&Item) = SysAllocString(Text);
    SafeArrayPutElement(Array, &Index, &Item);
    VariantClear(&Item);
    return Array;
}

static HRESULT OpenDocumentForWrite(IHTMLDocument2 *Document);

START_TEST(DocumentWrite)
{
    IHTMLDocument2 *Document;
    SINK *Sink;
    SAFEARRAY *Array;
    IHTMLElement *Body = NULL;
    LONG State;
    BSTR Text;
    HRESULT hr;

    CoInitialize(NULL);
    Document = CreateDocument();
    if (!Document)
    {
        win_skip("CLSID_HTMLDocument cannot be created\n");
        CoUninitialize();
        return;
    }
    Sink = CreateSink();
    Advise((IUnknown *)Document, &IID_IPropertyNotifySink, &Sink->IUnknown, "IPropertyNotifySink");
    hr = OpenDocumentForWrite(Document);
    ok(hr == S_OK, "open returned %08lx\n", hr);
    GetReadyState(Document, &State);
    ok(State == READYSTATE_LOADING, "readyState after open is %d, expected 1 (loading)\n", (INT)State);
    ok(CountDispid(Sink->Notified, Sink->NotifiedCount, DISPID_READYSTATE) == 1 && CountDispid(Sink->Notified, Sink->NotifiedCount, DISPID_IHTMLDOCUMENT2_TITLE) == 0,
       "open notifications: ready state %d title %d, expected 1 and 0\n",
       CountDispid(Sink->Notified, Sink->NotifiedCount, DISPID_READYSTATE), CountDispid(Sink->Notified, Sink->NotifiedCount, DISPID_IHTMLDOCUMENT2_TITLE));
    Sink->NotifiedCount = 0;
    Array = MakeWriteArray(L"<html><head><title>Written</title></head><body>written body</body></html>");
    hr = IHTMLDocument2_write(Document, Array);
    ok(hr == S_OK, "write returned %08lx\n", hr);
    SafeArrayDestroy(Array);
    GetReadyState(Document, &State);
    ok(State == READYSTATE_LOADING, "readyState after write is %d, expected 1 (loading)\n", (INT)State);
    hr = IHTMLDocument2_close(Document);
    ok(hr == S_OK, "close returned %08lx\n", hr);
    GetReadyState(Document, &State);
    ok(State == READYSTATE_COMPLETE, "readyState right after close is %d, expected 4 (complete)\n", (INT)State);
    ok(Sink->NotifiedCount == 2 && Sink->Notified[0] == DISPID_IHTMLDOCUMENT2_TITLE && Sink->Notified[1] == DISPID_READYSTATE,
       "notifications after write and close: %d [0]=%ld [1]=%ld, expected title then complete\n", Sink->NotifiedCount,
       Sink->NotifiedCount > 0 ? (LONG)Sink->Notified[0] : 0, Sink->NotifiedCount > 1 ? (LONG)Sink->Notified[1] : 0);
    CheckTitle(Document, L"Written", "open, write, close");
    hr = IHTMLDocument2_get_URL(Document, &Text);
    ok(hr == S_OK && Text && !wcscmp(Text, L"about:blank"), "get_URL returned %08lx \"%ls\"\n", hr, Text ? Text : L"(null)");
    SysFreeString(Text);
    hr = IHTMLDocument2_get_body(Document, &Body);
    ok(hr == S_OK && Body, "get_body after close returned %08lx %p\n", hr, Body);
    if (Body)
    {
        hr = IHTMLElement_get_innerText(Body, &Text);
        ok(hr == S_OK && Text && !wcscmp(Text, L"written body"), "body innerText after close returned %08lx \"%ls\"\n", hr, Text ? Text : L"(null)");
        SysFreeString(Text);
        IHTMLElement_Release(Body);
    }
    Sink->NotifiedCount = 0;
    hr = ExecScriptDocument(Document, L"document.write('<i>appended</i>')", L"javascript");
    ok(hr == S_OK, "document.write from script into the complete document returned %08lx\n", hr);
    WaitReadyState(Document, READYSTATE_INTERACTIVE, "document.write from script");
    GetReadyState(Document, &State);
    ok(State == READYSTATE_INTERACTIVE, "readyState after document.write from script is %d, expected 3 (interactive)\n", (INT)State);
    ok(CountDispid(Sink->Notified, Sink->NotifiedCount, DISPID_READYSTATE) == 2 && CountDispid(Sink->Notified, Sink->NotifiedCount, DISPID_IHTMLDOCUMENT2_TITLE) == 0,
       "document.write notifications: ready state %d title %d, expected 2 and 0\n",
       CountDispid(Sink->Notified, Sink->NotifiedCount, DISPID_READYSTATE), CountDispid(Sink->Notified, Sink->NotifiedCount, DISPID_IHTMLDOCUMENT2_TITLE));
    Body = NULL;
    hr = IHTMLDocument2_get_body(Document, &Body);
    ok(hr == S_OK && Body, "get_body after document.write returned %08lx %p\n", hr, Body);
    if (Body)
    {
        hr = IHTMLElement_get_innerHTML(Body, &Text);
        ok(hr == S_OK && Text && !_wcsicmp(Text, L"<i>appended</i>"), "body innerHTML after document.write returned %08lx \"%ls\"\n", hr, Text ? Text : L"(null)");
        SysFreeString(Text);
        IHTMLElement_Release(Body);
    }
    Sink->NotifiedCount = 0;
    Array = MakeWriteArray(L"<u>host appended</u>");
    hr = IHTMLDocument2_write(Document, Array);
    ok(hr == S_OK, "write without open returned %08lx\n", hr);
    SafeArrayDestroy(Array);
    PumpMessages();
    GetReadyState(Document, &State);
    ok(State == READYSTATE_INTERACTIVE, "readyState after write without open is %d, expected 3 (interactive)\n", (INT)State);
    ok(Sink->NotifiedCount == 0, "write without open notified %d times, expected 0\n", Sink->NotifiedCount);
    Body = NULL;
    hr = IHTMLDocument2_get_body(Document, &Body);
    if (Body)
    {
        hr = IHTMLElement_get_innerHTML(Body, &Text);
        ok(hr == S_OK && Text && !_wcsicmp(Text, L"<i>appended</i><u>host appended</u>"), "body innerHTML after write without open returned %08lx \"%ls\"\n", hr, Text ? Text : L"(null)");
        SysFreeString(Text);
        IHTMLElement_Release(Body);
    }
    hr = IHTMLDocument2_close(Document);
    ok(hr == S_OK, "close after write without open returned %08lx\n", hr);
    GetReadyState(Document, &State);
    ok(State == READYSTATE_COMPLETE, "readyState after close is %d, expected 4\n", (INT)State);
    ok(Sink->NotifiedCount == 1 && Sink->Notified[0] == DISPID_READYSTATE, "close notified %d times, expected ready state once\n", Sink->NotifiedCount);
    hr = ExecScriptDocument(Document, L"document.write('<b>again</b>')", L"javascript");
    ok(hr == S_OK, "document.write after close returned %08lx\n", hr);
    WaitReadyState(Document, READYSTATE_INTERACTIVE, "document.write after close: complete -> loading -> interactive");
    hr = IHTMLDocument2_close(Document);
    GetReadyState(Document, &State);
    ok(hr == S_OK && State == READYSTATE_COMPLETE, "close after the second write: %08lx, readyState %d, expected 4\n", hr, (INT)State);
    IHTMLDocument2_Release(Document);
    HeapFree(GetProcessHeap(), 0, Sink);

    Document = CreateDocument();
    if (!Document)
    {
        CoUninitialize();
        return;
    }
    Sink = CreateSink();
    Advise((IUnknown *)Document, &IID_IPropertyNotifySink, &Sink->IUnknown, "IPropertyNotifySink (fresh write)");
    Sink->NotifiedCount = 0;
    Array = MakeWriteArray(L"<html><head><title>Written</title></head><body>written body</body></html>");
    hr = IHTMLDocument2_writeln(Document, Array);
    ok(hr == S_OK, "writeln without open on a fresh document returned %08lx\n", hr);
    SafeArrayDestroy(Array);
    GetReadyState(Document, &State);
    ok(State == READYSTATE_LOADING, "readyState right after writeln without open is %d, expected 1 (loading)\n", (INT)State);
    ok(Sink->NotifiedCount == 2 && Sink->Notified[0] == DISPID_READYSTATE && Sink->Notified[1] == DISPID_IHTMLDOCUMENT2_TITLE,
       "writeln notifications: %d [0]=%ld [1]=%ld, expected loading then title\n", Sink->NotifiedCount,
       Sink->NotifiedCount > 0 ? (LONG)Sink->Notified[0] : 0, Sink->NotifiedCount > 1 ? (LONG)Sink->Notified[1] : 0);
    WaitReadyState(Document, READYSTATE_INTERACTIVE, "writeln without open, no close");
    hr = ExecScriptDocument(Document, L"1", L"javascript");
    ok(hr == S_OK, "execScript after writeln returned %08lx\n", hr);
    PumpMessages();
    GetReadyState(Document, &State);
    ok(State == READYSTATE_INTERACTIVE, "readyState after pumping without close is %d, expected 3 (interactive)\n", (INT)State);
    CheckTitle(Document, L"Written", "writeln without open (no close)");
    hr = IHTMLDocument2_close(Document);
    ok(hr == S_OK, "close returned %08lx\n", hr);
    GetReadyState(Document, &State);
    ok(State == READYSTATE_COMPLETE, "readyState after close is %d, expected 4\n", (INT)State);

    /* open on a document that was loaded with a document type (dom.c test_doc_open loads its page first) */
    LoadFromStreamText(Document, "<!DOCTYPE html><html><head><title>loaded</title></head><body></body></html>");
    WaitReadyState(Document, READYSTATE_INTERACTIVE, "stream load with a document type");
    {
        IHTMLDocument3 *Document3 = NULL;
        IDispatch *Opened = NULL;
        IHTMLElement *Element = NULL;
        VARIANT Arg;

        VariantInit(&Arg);
        V_VT(&Arg) = VT_ERROR;
        hr = IHTMLDocument2_QueryInterface(Document, &IID_IHTMLDocument3, (VOID **)&Document3);
        ok(hr == S_OK, "QueryInterface(IID_IHTMLDocument3) returned %08lx\n", hr);
        hr = IHTMLDocument2_open(Document, NULL, Arg, Arg, Arg, &Opened);
        ok(hr == S_OK, "open after a stream load with a document type returned %08lx\n", hr);
        ok(Opened != NULL, "open returned no dispatch\n");
        if (Opened)
            IDispatch_Release(Opened);
        if (Document3)
        {
            hr = IHTMLDocument3_get_documentElement(Document3, &Element);
            ok(hr == S_OK && Element == NULL, "documentElement after open is %p (%08lx), expected NULL\n", Element, hr);
            if (Element)
                IHTMLElement_Release(Element);
        }
        Array = MakeWriteArray(L"<p>test</p>");
        hr = IHTMLDocument2_write(Document, Array);
        ok(hr == S_OK, "write after open returned %08lx\n", hr);
        SafeArrayDestroy(Array);
        if (Document3)
        {
            Element = NULL;
            hr = IHTMLDocument3_get_documentElement(Document3, &Element);
            ok(hr == S_OK && Element != NULL, "documentElement after write is %p (%08lx), expected an element\n", Element, hr);
            if (Element)
                IHTMLElement_Release(Element);
            IHTMLDocument3_Release(Document3);
        }
        hr = IHTMLDocument2_close(Document);
        ok(hr == S_OK, "close after open returned %08lx\n", hr);
        WaitReadyState(Document, READYSTATE_COMPLETE, "close after open with a document type");
    }
    IHTMLDocument2_Release(Document);
    HeapFree(GetProcessHeap(), 0, Sink);
    PumpMessages();
    CoUninitialize();
}

/* ---------------- test 7: collections, createElement, appendChild ---------------- */

static const CHAR ElementsPage[] = "<html><head><title>Collections</title></head><body>"
    "<p id=p1>one</p><p>two</p><a id=lnk href=\"about:blank\">link</a><a name=anc>anchor</a>"
    "<form id=f action=\"about:blank\"><input id=in1 name=in1></form>"
    "<img id=im src=\"about:blank\"><script>var s = 1;</script></body></html>";

static void CheckCollection(const char *Name, IDispatch *Collection, LONG Length, LPCWSTR FirstName, LPCWSTR FirstId)
{
    IHTMLElementCollection *Collections;
    IHTMLElement *Element;
    IDispatch *Item;
    IEnumVARIANT *Enumeration;
    VARIANT Index, NameVar, Value;
    IUnknown *EnumUnknown;
    ULONG Fetched, Count = 0;
    LONG Got;
    BSTR Text;
    HRESULT hr;

    if (!Collection)
    {
        ok(0, "%s: no collection\n", Name);
        return;
    }
    hr = IDispatch_QueryInterface(Collection, &IID_IHTMLElementCollection, (VOID **)&Collections);
    ok(hr == S_OK, "%s: QueryInterface(IHTMLElementCollection) returned %08lx\n", Name, hr);
    if (FAILED(hr))
        return;
    IHTMLElementCollection_get_length(Collections, &Got);
    ok(Got == Length, "%s: length %ld, expected %ld\n", Name, Got, Length);
    VariantInit(&Index);
    VariantInit(&NameVar);
    V_VT(&NameVar) = VT_I4;
    V_I4(&NameVar) = 0;
    Item = (IDispatch *)(INT_PTR)1;
    hr = IHTMLElementCollection_item(Collections, NameVar, Index, &Item);
    ok(hr == S_OK && (Length ? Item != NULL : Item == NULL), "%s: item(0) returned %08lx %p\n", Name, hr, Item);
    if (Item && Length)
    {
        hr = IDispatch_QueryInterface(Item, &IID_IHTMLElement, (VOID **)&Element);
        ok(hr == S_OK, "%s: item(0) QueryInterface(IHTMLElement) returned %08lx\n", Name, hr);
        if (SUCCEEDED(hr))
        {
            IHTMLElement_get_tagName(Element, &Text);
            ok(Text && !wcscmp(Text, FirstName), "%s: item(0) tagName \"%ls\", expected \"%ls\"\n", Name, Text ? Text : L"(null)", FirstName);
            SysFreeString(Text);
            IHTMLElement_Release(Element);
        }
        IDispatch_Release(Item);
    }
    if (FirstId)
    {
        VariantInit(&NameVar);
        V_VT(&NameVar) = VT_BSTR;
        V_BSTR(&NameVar) = SysAllocString(FirstId);
        Item = NULL;
        hr = IHTMLElementCollection_item(Collections, NameVar, Index, &Item);
        ok(hr == S_OK && Item, "%s: item(\"%ls\") returned %08lx %p\n", Name, FirstId, hr, Item);
        if (Item)
        {
            hr = IDispatch_QueryInterface(Item, &IID_IHTMLElement, (VOID **)&Element);
            if (SUCCEEDED(hr))
            {
                IHTMLElement_get_id(Element, &Text);
                ok(Text && !wcscmp(Text, FirstId), "%s: item(\"%ls\") id \"%ls\"\n", Name, FirstId, Text ? Text : L"(null)");
                SysFreeString(Text);
                IHTMLElement_Release(Element);
            }
            IDispatch_Release(Item);
        }
        VariantClear(&NameVar);
    }
    EnumUnknown = NULL;
    hr = IHTMLElementCollection_get__newEnum(Collections, &EnumUnknown);
    ok(hr == S_OK && EnumUnknown, "%s: _newEnum returned %08lx %p\n", Name, hr, EnumUnknown);
    (void)FirstName;
    if (EnumUnknown && SUCCEEDED(IUnknown_QueryInterface(EnumUnknown, &IID_IEnumVARIANT, (VOID **)&Enumeration)))
    {
        VariantInit(&Value);
        while (SUCCEEDED(IEnumVARIANT_Next(Enumeration, 1, &Value, &Fetched)) && Fetched)
        {
            if (V_VT(&Value) == VT_DISPATCH && V_DISPATCH(&Value))
                Count++;
            VariantClear(&Value);
        }
        ok(Count == (ULONG)Length, "%s: _newEnum yielded %lu elements, expected %ld\n", Name, (unsigned long)Count, Length);
        IEnumVARIANT_Release(Enumeration);
    }
    if (EnumUnknown)
        IUnknown_Release(EnumUnknown);
    IHTMLElementCollection_Release(Collections);
}

START_TEST(DocumentElements)
{
    IHTMLDocument2 *Document;
    IHTMLDocument3 *Document3;
    SINK *Sink;
    IDispatch *Collection;
    IHTMLElementCollection *Collections;
    IHTMLElement *Element, *Body, *Parent, *Active;
    IHTMLDOMNode *Node, *BodyNode, *Result;
    IHTMLSelectionObject *Selection;
    VARIANT Variant, Tag;
    BSTR Text;
    LONG Length;
    HRESULT hr;

    CoInitialize(NULL);
    Document = CreateDocument();
    if (!Document)
    {
        win_skip("CLSID_HTMLDocument cannot be created\n");
        CoUninitialize();
        return;
    }
    Sink = CreateSink();
    Advise((IUnknown *)Document, &IID_IPropertyNotifySink, &Sink->IUnknown, "IPropertyNotifySink");
    LoadFromStreamText(Document, ElementsPage);
    ok(WaitForComplete(Document, Sink), "collections: document did not reach READYSTATE_COMPLETE\n");
    hr = IHTMLDocument2_get_all(Document, (IHTMLElementCollection **)&Collection);
    ok(hr == S_OK, "get_all returned %08lx\n", hr);
    CheckCollection("all", Collection, 12, L"HTML", L"p1");
    if (Collection)
    {
        VariantInit(&Tag);
        V_VT(&Tag) = VT_BSTR;
        V_BSTR(&Tag) = SysAllocString(L"P");
        {
            IDispatch *Tagged = NULL;
            hr = IHTMLElementCollection_tags((IHTMLElementCollection *)Collection, Tag, &Tagged);
            VariantClear(&Tag);
            ok(hr == S_OK && Tagged, "all.tags(P) returned %08lx %p\n", hr, Tagged);
            if (Tagged)
            {
                hr = IDispatch_QueryInterface(Tagged, &IID_IHTMLElementCollection, (VOID **)&Collections);
                ok(hr == S_OK, "tags(P) QueryInterface(IHTMLElementCollection) returned %08lx\n", hr);
                if (SUCCEEDED(hr))
                {
                    IHTMLElementCollection_get_length(Collections, &Length);
                    ok(Length == 2, "all.tags(P) length %ld, expected 2\n", Length);
                    IHTMLElementCollection_Release(Collections);
                }
                IDispatch_Release(Tagged);
            }
        }
        IDispatch_Release(Collection);
    }
#define CHECK_COLL(name, length, first, id) Collection = NULL; hr = IHTMLDocument2_##name(Document, (IHTMLElementCollection **)&Collection); ok(hr == S_OK, #name " returned %08lx\n", hr); CheckCollection(#name, Collection, length, first, id); if (Collection) IDispatch_Release(Collection)
    CHECK_COLL(get_forms, 1, L"FORM", L"f");
    CHECK_COLL(get_images, 1, L"IMG", L"im");
    CHECK_COLL(get_links, 1, L"A", L"lnk");
    CHECK_COLL(get_anchors, 2, L"A", L"lnk");
    CHECK_COLL(get_scripts, 1, L"SCRIPT", NULL);
    CHECK_COLL(get_embeds, 0, L"", NULL);
    CHECK_COLL(get_applets, 0, L"", NULL);
    CHECK_COLL(get_plugins, 0, L"", NULL);
#undef CHECK_COLL
    Active = NULL;
    hr = IHTMLDocument2_get_activeElement(Document, &Active);
    ok(hr == S_OK && Active, "get_activeElement returned %08lx %p\n", hr, Active);
    if (Active)
    {
        IHTMLElement_get_tagName(Active, &Text);
        ok(Text && !wcscmp(Text, L"BODY"), "activeElement with nothing focused is \"%ls\", expected BODY\n", Text ? Text : L"(null)");
        SysFreeString(Text);
        IHTMLElement_Release(Active);
    }
    Selection = NULL;
    hr = IHTMLDocument2_get_selection(Document, &Selection);
    ok(hr == S_OK && Selection, "get_selection returned %08lx %p\n", hr, Selection);
    if (Selection)
    {
        hr = IHTMLSelectionObject_get_type(Selection, &Text);
        ok(hr == S_OK && Text && !wcscmp(Text, L"None"), "selection type returned %08lx \"%ls\", expected None\n", hr, Text ? Text : L"(null)");
        SysFreeString(Text);
        IHTMLSelectionObject_Release(Selection);
    }

    LoadFromStreamText(Document, "<html><head><title>append</title></head><body><p id=p1>one</p></body></html>");
    ok(WaitForComplete(Document, Sink), "elements: document did not reach READYSTATE_COMPLETE\n");
    hr = IHTMLDocument2_get_all(Document, (IHTMLElementCollection **)&Collection);
    ok(hr == S_OK && Collection, "get_all returned %08lx\n", hr);
    if (Collection)
    {
        IHTMLElementCollection_get_length((IHTMLElementCollection *)Collection, &Length);
        ok(Length == 5, "all.length before createElement %ld, expected 5\n", Length);
        IDispatch_Release(Collection);
    }
    hr = IHTMLDocument2_createElement(Document, L"span", &Element);
    ok(hr == S_OK && Element, "createElement(span) returned %08lx %p\n", hr, Element);
    if (!Element)
    {
        IHTMLDocument2_Release(Document);
        HeapFree(GetProcessHeap(), 0, Sink);
        CoUninitialize();
        return;
    }
    hr = IHTMLElement_get_tagName(Element, &Text);
    ok(hr == S_OK && Text && !wcscmp(Text, L"SPAN"), "createElement tagName \"%ls\", expected SPAN\n", Text ? Text : L"(null)");
    SysFreeString(Text);
    hr = IHTMLElement_get_id(Element, &Text);
    ok(hr == S_OK && !Text, "new element id \"%ls\", expected none\n", Text ? Text : L"(null)");
    SysFreeString(Text);
    hr = IHTMLElement_put_innerHTML(Element, SysAllocString(L"<i>inner</i> text"));
    ok(hr == S_OK, "put_innerHTML on a new element returned %08lx\n", hr);
    hr = IHTMLElement_put_id(Element, SysAllocString(L"added"));
    ok(hr == S_OK, "put_id returned %08lx\n", hr);
    VariantInit(&Variant);
    V_VT(&Variant) = VT_BSTR;
    V_BSTR(&Variant) = SysAllocString(L"tip");
    hr = IHTMLElement_setAttribute(Element, L"title", Variant, 0);
    ok(hr == S_OK, "setAttribute(title) returned %08lx\n", hr);
    VariantClear(&Variant);
    Parent = (IHTMLElement *)(INT_PTR)1;
    hr = IHTMLElement_get_parentElement(Element, &Parent);
    ok(hr == S_OK && !Parent, "new element parentElement %p, expected NULL\n", Parent);
    hr = IHTMLElement_get_title(Element, &Text);
    ok(hr == S_OK && Text && !wcscmp(Text, L"tip"), "new element title \"%ls\", expected tip\n", Text ? Text : L"(null)");
    SysFreeString(Text);
    hr = IHTMLElement_get_innerHTML(Element, &Text);
    ok(hr == S_OK && Text && !_wcsicmp(Text, L"<i>inner</i> text"), "new element innerHTML \"%ls\"\n", Text ? Text : L"(null)");
    SysFreeString(Text);
    hr = IHTMLElement_QueryInterface(Element, &IID_IHTMLDOMNode, (VOID **)&Node);
    ok(hr == S_OK && Node, "new element QueryInterface(IHTMLDOMNode) returned %08lx\n", hr);
    Body = NULL;
    hr = IHTMLDocument2_get_body(Document, &Body);
    ok(hr == S_OK && Body, "get_body returned %08lx %p\n", hr, Body);
    BodyNode = NULL;
    if (Body)
        IHTMLElement_QueryInterface(Body, &IID_IHTMLDOMNode, (VOID **)&BodyNode);
    Result = NULL;
    if (Node && BodyNode)
    {
        hr = IHTMLDOMNode_appendChild(BodyNode, Node, &Result);
        ok(hr == S_OK && Result, "appendChild returned %08lx %p\n", hr, Result);
        if (Result)
        {
            Parent = NULL;
            hr = IHTMLDOMNode_QueryInterface(Result, &IID_IHTMLElement, (VOID **)&Parent);
            ok(hr == S_OK && Parent, "appended node QueryInterface(IHTMLElement) returned %08lx\n", hr);
            if (Parent)
            {
                hr = IHTMLElement_get_parentElement(Parent, &Active);
                ok(hr == S_OK && Active, "appended element parentElement returned %08lx %p\n", hr, Active);
                if (Active)
                    IHTMLElement_Release(Active);
                IHTMLElement_Release(Parent);
            }
            IHTMLDOMNode_Release(Result);
        }
    }
    if (Body)
    {
        hr = IHTMLElement_get_innerHTML(Body, &Text);
        ok(hr == S_OK && Text && StrStrIW(Text, L"<span") && StrStrIW(Text, L"added") && StrStrIW(Text, L"tip") && StrStrIW(Text, L"inner"),
           "body innerHTML after appendChild \"%ls\"\n", Text ? Text : L"(null)");
        SysFreeString(Text);
        IHTMLElement_Release(Body);
    }
    if (BodyNode)
        IHTMLDOMNode_Release(BodyNode);
    if (Node)
        IHTMLDOMNode_Release(Node);
    VariantInit(&Variant);
    hr = IHTMLElement_getAttribute(Element, L"title", 0, &Variant);
    ok(hr == S_OK && V_VT(&Variant) == VT_BSTR && V_BSTR(&Variant) && !wcscmp(V_BSTR(&Variant), L"tip"), "getAttribute(title) returned %08lx vt %d\n", hr, V_VT(&Variant));
    VariantClear(&Variant);
    hr = IHTMLElement_get_id(Element, &Text);
    ok(hr == S_OK && Text && !wcscmp(Text, L"added"), "element id after put_id \"%ls\"\n", Text ? Text : L"(null)");
    SysFreeString(Text);
    IHTMLElement_Release(Element);
    hr = IHTMLDocument2_get_all(Document, (IHTMLElementCollection **)&Collection);
    if (Collection)
    {
        IHTMLElementCollection_get_length((IHTMLElementCollection *)Collection, &Length);
        ok(Length == 7, "all.length after appendChild %ld, expected 7\n", Length);
        IDispatch_Release(Collection);
    }
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IHTMLDocument3, (VOID **)&Document3);
    ok(hr == S_OK, "QueryInterface(IHTMLDocument3) returned %08lx\n", hr);
    if (Document3)
    {
        Parent = NULL;
        hr = IHTMLDocument3_getElementById(Document3, L"added", &Parent);
        ok(hr == S_OK && Parent, "getElementById(added) returned %08lx %p\n", hr, Parent);
        if (Parent)
            IHTMLElement_Release(Parent);
        IHTMLDocument3_Release(Document3);
    }
    hr = IHTMLDocument2_createElement(Document, L"p", &Element);
    ok(hr == S_OK && Element, "createElement(p) returned %08lx\n", hr);
    if (Element)
    {
        Parent = (IHTMLElement *)(INT_PTR)1;
        hr = IHTMLElement_get_parentElement(Element, &Parent);
        ok(hr == S_OK && !Parent, "detached element parentElement %p, expected NULL\n", Parent);
        hr = IHTMLElement_get_title(Element, &Text);
        ok(hr == S_OK && !Text, "detached element title \"%ls\", expected none\n", Text ? Text : L"(null)");
        SysFreeString(Text);
        hr = IHTMLElement_get_className(Element, &Text);
        ok(hr == S_OK && !Text, "detached element className \"%ls\", expected none\n", Text ? Text : L"(null)");
        SysFreeString(Text);
        hr = IHTMLElement_toString(Element, &Text);
        ok(hr == S_OK && Text && !wcscmp(Text, L"[object]"), "detached element toString \"%ls\", expected [object]\n", Text ? Text : L"(null)");
        SysFreeString(Text);
        IHTMLElement_Release(Element);
    }
    IHTMLDocument2_Release(Document);
    HeapFree(GetProcessHeap(), 0, Sink);
    PumpMessages();
    CoUninitialize();
}

/* ---------------- test 8: timers and alert ---------------- */

static HRESULT OpenDocumentForWrite(IHTMLDocument2 *Document)
{
    VARIANT Empty;
    HRESULT hr;

    memset(&Empty, 0, sizeof(Empty));
#ifdef __LIBERNT__
    {
        IDispatch *Opened = NULL;
        hr = IHTMLDocument2_open(Document, L"text/html", Empty, Empty, Empty, &Opened);
        if (Opened)
            IDispatch_Release(Opened);
    }
#else
    {
        VARIANT Opened;
        VariantInit(&Opened);
        hr = IHTMLDocument2_open(Document, L"text/html", Empty, Empty, Empty, &Opened);
        VariantClear(&Opened);
    }
#endif
    return hr;
}

static BOOL PumpUntilTitle(IHTMLDocument2 *Document, LPCWSTR Expected)
{
    BSTR Text;
    BOOL Same;

    for (;;)
    {
        PumpMessages();
        Text = NULL;
        if (FAILED(IHTMLDocument2_get_title(Document, &Text)))
            return FALSE;
        Same = Text && !wcscmp(Text, Expected);
        SysFreeString(Text);
        if (Same)
            return TRUE;
        WaitForMessage();
    }
}

START_TEST(DocumentTimers)
{
    IHTMLDocument2 *Document;
    IHTMLWindow2 *Window = NULL;
    VARIANT Language;
    LONG Id = 0, Id2 = 0;
    SINK *Sink;
    BSTR Code;
    HRESULT hr;

    CoInitialize(NULL);
    Document = CreateDocument();
    if (!Document)
    {
        win_skip("CLSID_HTMLDocument cannot be created\n");
        CoUninitialize();
        return;
    }
    Sink = CreateSink();
    Advise((IUnknown *)Document, &IID_IPropertyNotifySink, &Sink->IUnknown, "IPropertyNotifySink (timers)");
    LoadFromStream(Document);
    ok(WaitForComplete(Document, Sink), "document did not reach READYSTATE_COMPLETE\n");
    hr = IHTMLDocument2_get_parentWindow(Document, &Window);
    ok(hr == S_OK && Window, "get_parentWindow returned %08lx %p\n", hr, Window);
    if (!Window)
    {
        IHTMLDocument2_Release(Document);
        HeapFree(GetProcessHeap(), 0, Sink);
        CoUninitialize();
        return;
    }
    VariantInit(&Language);
    V_VT(&Language) = VT_BSTR;
    V_BSTR(&Language) = SysAllocString(L"javascript");
    Code = SysAllocString(L"document.title = 'timer ran'");
    hr = IHTMLWindow2_setTimeout(Window, Code, 10, &Language, &Id);
    SysFreeString(Code);
    ok(hr == S_OK && Id == 1, "setTimeout returned %08lx id %ld, expected id 1\n", hr, Id);
    ok(PumpUntilTitle(Document, L"timer ran"), "the setTimeout code did not run\n");
    Code = SysAllocString(L"window.__cleared = 1");
    hr = IHTMLWindow2_setTimeout(Window, Code, 30, &Language, &Id2);
    SysFreeString(Code);
    ok(hr == S_OK && Id2 == 2, "second setTimeout returned %08lx id %ld, expected id 2\n", hr, Id2);
    hr = IHTMLWindow2_clearTimeout(Window, Id2);
    ok(hr == S_OK, "clearTimeout returned %08lx\n", hr);
    Code = SysAllocString(L"document.title = 'after ' + (window.__cleared || 0)");
    hr = IHTMLWindow2_setTimeout(Window, Code, 60, &Language, &Id2);
    SysFreeString(Code);
    ok(hr == S_OK && Id2 == 3, "third setTimeout returned %08lx id %ld, expected id 3\n", hr, Id2);
    ok(PumpUntilTitle(Document, L"after 0"), "a cleared timeout ran or the later one did not\n");
    hr = ExecScriptDocument(Document, L"document.title = 'interval 0'; window.__n = 0", L"javascript");
    ok(hr == S_OK, "execScript before setInterval returned %08lx\n", hr);
    Code = SysAllocString(L"window.__n++; if (window.__n == 2) document.title = 'interval 2'");
    hr = IHTMLWindow2_setInterval(Window, Code, 20, &Language, &Id);
    SysFreeString(Code);
    ok(hr == S_OK && Id == 4, "setInterval returned %08lx id %ld, expected id 4\n", hr, Id);
    ok(PumpUntilTitle(Document, L"interval 2"), "the interval did not run twice\n");
    hr = IHTMLWindow2_clearInterval(Window, Id);
    ok(hr == S_OK, "clearInterval returned %08lx\n", hr);
    hr = ExecScriptDocument(Document, L"window.__stopped = window.__n; document.title = 'stopped'", L"javascript");
    ok(hr == S_OK, "execScript after clearInterval returned %08lx\n", hr);
    Code = SysAllocString(L"document.title = 'final ' + (window.__n - window.__stopped)");
    hr = IHTMLWindow2_setTimeout(Window, Code, 100, &Language, &Id2);
    SysFreeString(Code);
    ok(hr == S_OK, "setTimeout after clearInterval returned %08lx\n", hr);
    ok(PumpUntilTitle(Document, L"final 0"), "the interval ran after clearInterval\n");
    {
        IHTMLFramesCollection2 *Frames = NULL;
        hr = IHTMLWindow2_get_frames(Window, &Frames);
        ok(hr == S_OK && Frames, "get_frames returned %08lx %p\n", hr, Frames);
        if (Frames)
        {
            hr = IHTMLFramesCollection2_get_length(Frames, &Id);
            ok(hr == S_OK && Id == 0, "frames length %ld, expected 0\n", Id);
            IHTMLFramesCollection2_Release(Frames);
        }
    }
    VariantClear(&Language);
    IHTMLWindow2_Release(Window);
    IHTMLDocument2_Release(Document);
    PumpMessages();
    HeapFree(GetProcessHeap(), 0, Sink);
    CoUninitialize();
}

/* ---------------- test 9: script errors: a long page URL, long messages ---------------- */

static const CHAR LongUrlPage[] = "<html><head><title>Long url</title></head><body>ok"
    "<script>function fails(){ return null.x_boom; }\nfails();</script></body></html>";
static const WCHAR LongPart[] = L"long-directory-name-0123456789-abcd\\";
static const WCHAR LongName[] = L"DynamicBillboardPresentations-with-a-long-file-name.html";
static const WCHAR SixHundredX[] =
    L"xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"
    L"xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"
    L"xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"
    L"xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"
    L"xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"
    L"xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx";

static const WCHAR ThreeHundredP[] =
    L"pppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppp"
    L"pppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppp"
    L"pppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppppp";

static const WCHAR FiftyP[] = L"pppppppppppppppppppppppppppppppppppppppppppppppppp";

static BOOL MakeLongPage(WCHAR *Path)
{
    HANDLE File;
    DWORD Written;
    INT i;

    GetTempPathW(MAX_PATH, Path);
    for (i = 0; i < 4; i++)
    {
        StringCchCatW(Path, MAX_PATH, LongPart);
        CreateDirectoryW(Path, NULL);
    }
    StringCchCatW(Path, MAX_PATH, LongName);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    WriteFile(File, LongUrlPage, sizeof(LongUrlPage) - 1, &Written, NULL);
    CloseHandle(File);
    return TRUE;
}

static VOID RemoveLongPage(WCHAR *Path)
{
    WCHAR *Slash;
    INT i;

    DeleteFileW(Path);
    for (i = 0; i < 4; i++)
    {
        Slash = wcsrchr(Path, L'\\');
        if (!Slash)
            break;
        *Slash = 0;
        RemoveDirectoryW(Path);
    }
}

START_TEST(DocumentScriptError)
{
    IHTMLDocument2 *Document;
    IPersistMoniker *MonikerPersist = NULL;
    IOleObject *Object = NULL;
    IHTMLWindow2 *Window = NULL;
    IMoniker *Moniker = NULL;
    LPOLESTR DisplayName = NULL;
    HOST_SITE *Site;
    SINK *Sink;
    WCHAR Path[MAX_PATH], Url[INTERNET_MAX_URL_LENGTH], Code[4096];
    DWORD Size, Cookie;
    BSTR Text = NULL;
    LONG State, Errors, Length;
    BOOL UrlMatches = FALSE, Plain = TRUE;
    UINT i;
    HRESULT hr;

    CoInitialize(NULL);
    Document = CreateDocument();
    if (!Document)
    {
        win_skip("CLSID_HTMLDocument cannot be created\n");
        CoUninitialize();
        return;
    }
    Site = CreateSite(NULL);
    Sink = CreateSink();
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IOleObject, (VOID **)&Object);
    ok(hr == S_OK, "QueryInterface(IOleObject) returned %08lx\n", hr);
    hr = IOleObject_SetClientSite(Object, &Site->IOleClientSite);
    ok(hr == S_OK, "IOleObject::SetClientSite returned %08lx\n", hr);
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersistMoniker, (VOID **)&MonikerPersist);
    ok(hr == S_OK, "QueryInterface(IPersistMoniker) returned %08lx\n", hr);
    hr = IHTMLDocument2_get_parentWindow(Document, &Window);
    ok(hr == S_OK && Window, "get_parentWindow returned %08lx %p\n", hr, Window);

    ok(MakeLongPage(Path), "CreateFile(%ls) failed %lu\n", Path, GetLastError());
    Size = ARRAYSIZE(Url);
    hr = UrlCreateFromPathW(Path, Url, &Size, 0);
    ok(hr == S_OK, "UrlCreateFromPath returned %08lx\n", hr);
    ok(lstrlenW(Url) >= 127, "the page URL has %d characters, expected at least 127\n", lstrlenW(Url));
    hr = CreateURLMoniker(NULL, Url, &Moniker);
    ok(hr == S_OK, "CreateURLMoniker returned %08lx\n", hr);

    Cookie = Advise((IUnknown *)Document, &IID_IPropertyNotifySink, &Sink->IUnknown, "IPropertyNotifySink (script error)");
    if (Window)
        Advise((IUnknown *)Window, &DIID_HTMLWindowEvents2, &Sink->IUnknown, "HTMLWindowEvents2 (script error)");
    Sink->NotifiedCount = 0;
    Sink->EventCount = 0;
    if (Moniker && MonikerPersist)
    {
        hr = IPersistMoniker_Load(MonikerPersist, FALSE, Moniker, NULL, 0);
        ok(hr == S_OK, "IPersistMoniker::Load(long file moniker) returned %08lx\n", hr);
        ok(WaitForComplete(Document, Sink), "the page with a %d-character URL did not reach READYSTATE_COMPLETE\n", lstrlenW(Url));
        CheckTitle(Document, L"Long url", "the page with the long URL");
        hr = IHTMLDocument2_get_URL(Document, &Text);
        ok(hr == S_OK && Text, "get_URL after the long load returned %08lx %p\n", hr, Text);
        hr = IMoniker_GetDisplayName(Moniker, NULL, NULL, &DisplayName);
        ok(hr == S_OK && DisplayName, "GetDisplayName returned %08lx\n", hr);
        ok(Text && DisplayName && !wcsicmp(Text, DisplayName), "get_URL gave \"%ls\", the moniker's display name is \"%ls\"\n",
           Text ? Text : L"(null)", DisplayName ? DisplayName : L"(null)");
        UrlMatches = Sink->ErrorUrl && (!_wcsicmp(Sink->ErrorUrl, Url) || (Text && !_wcsicmp(Sink->ErrorUrl, Text)));
        SysFreeString(Text);
        Text = NULL;
        CoTaskMemFree(DisplayName);
        DisplayName = NULL;
    }
    ok(Site->ScriptErrors == 1, "the site got %d script error reports for the page's own error, expected 1\n", Site->ScriptErrors);
    Errors = CountDispid(Sink->Events, Sink->EventCount, DISPID_HTMLWINDOWEVENTS2_ONERROR);
    ok(Errors == 1, "the page's own error raised onerror %ld times, expected 1\n", Errors);
    ok(Sink->ErrorMessage && wcsstr(Sink->ErrorMessage, L"x_boom") != NULL,
       "onerror message for the page's own error: \"%ls\"\n", Sink->ErrorMessage ? Sink->ErrorMessage : L"(null)");
    ok(UrlMatches, "onerror url for the page's own error: \"%ls\", expected the page URL as get_URL gives it\n",
       Sink->ErrorUrl ? Sink->ErrorUrl : L"(null)");
    RemoveLongPage(Path);
    Unadvise((IUnknown *)Document, &IID_IPropertyNotifySink, Cookie);

    if (Window)
    {
        StringCchPrintfW(Code, ARRAYSIZE(Code), L"try { throw new Error('%ls'); } catch (e) { document.title = 'len ' + e.message.length +"
            L" ' head ' + e.message.slice(0, 8) + ' tail ' + e.message.slice(-8); }", SixHundredX);
        hr = ExecScript(Window, Code, L"javascript");
        ok(hr == S_OK, "execScript(catch new Error(x * 600)) returned %08lx\n", hr);
        CheckTitle(Document, L"len 600 head xxxxxxxx tail xxxxxxxx", "a caught Error with a 600-character message");

        StringCchPrintfW(Code, ARRAYSIZE(Code), L"try { var probe = null; probe.%ls; } catch (e) { document.title = 'clean ' +"
            L" (/^[ -~]*$/.test(e.message)) + ' len ' + e.message.length + ' head ' + e.message.slice(0, 25) + ' p50 ' +"
            L" e.message.indexOf('%ls'); }", ThreeHundredP, FiftyP);
        hr = ExecScript(Window, Code, L"javascript");
        ok(hr == S_OK, "execScript(catch null.<p * 300>) returned %08lx\n", hr);
        hr = IHTMLDocument2_get_title(Document, &Text);
        ok(hr == S_OK && Text && !wcsncmp(Text, L"clean true len ", 14) && _wtoi(Text + 14) >= 60 && _wtoi(Text + 14) <= 400 &&
           wcsstr(Text, L" p50 -") == NULL, "the TypeError message on a 300-character property name: [%ls]\n", Text ? Text : L"(null)");
        SysFreeString(Text);
        Text = NULL;

        Sink->EventCount = 0;
        Errors = Site->ScriptErrors;
        StringCchPrintfW(Code, ARRAYSIZE(Code), L"throw new Error('%ls')", SixHundredX);
        hr = ExecScript(Window, Code, L"javascript");
        ok(hr == JSCRIPT_EXCEPTION, "execScript(throw new Error(x * 600)) returned %08lx\n", hr);
        ok(Site->ScriptErrors == Errors + 1, "the site got %d script error reports after the uncaught Error, expected %ld\n",
           Site->ScriptErrors, Errors + 1);
        ok(CountDispid(Sink->Events, Sink->EventCount, DISPID_HTMLWINDOWEVENTS2_ONERROR) == 1 && Sink->ErrorMessage &&
           !wcscmp(Sink->ErrorMessage, SixHundredX),
           "onerror message for an uncaught Error with a 600-character message: %d characters%s\n",
           Sink->ErrorMessage ? lstrlenW(Sink->ErrorMessage) : -1,
           Sink->ErrorMessage && wcscmp(Sink->ErrorMessage, SixHundredX) ? ", not the message itself" : "");

        Sink->EventCount = 0;
        Errors = Site->ScriptErrors;
        StringCchPrintfW(Code, ARRAYSIZE(Code), L"(function () { var probe = null; return probe.%ls; })()", ThreeHundredP);
        hr = ExecScript(Window, Code, L"javascript");
        ok(hr == JSCRIPT_EXCEPTION, "execScript(null.<p * 300>) returned %08lx\n", hr);
        ok(Site->ScriptErrors == Errors + 1, "the site got %d script error reports after the uncaught TypeError, expected %ld\n",
           Site->ScriptErrors, Errors + 1);
        Length = Sink->ErrorMessage ? lstrlenW(Sink->ErrorMessage) : 0;
        for (i = 0; i < (UINT)Length; i++)
            Plain = Plain && Sink->ErrorMessage[i] >= 32 && Sink->ErrorMessage[i] < 127;
        ok(CountDispid(Sink->Events, Sink->EventCount, DISPID_HTMLWINDOWEVENTS2_ONERROR) == 1 && Length >= 60 && Plain,
           "onerror message for an uncaught TypeError on a 300-character property name: %ld characters%s\n", Length,
           Plain ? "" : ", not plain text");
        IHTMLWindow2_Release(Window);
    }
    hr = GetReadyState(Document, &State);
    ok(hr == S_OK && State == READYSTATE_COMPLETE, "readyState is %ld at the end of the test, expected 4\n", State);
    if (Moniker)
        IMoniker_Release(Moniker);
    IPersistMoniker_Release(MonikerPersist);
    IOleObject_SetClientSite(Object, NULL);
    IOleObject_Release(Object);
    IHTMLDocument2_Release(Document);
    PumpMessages();
    SysFreeString(Sink->ErrorMessage);
    SysFreeString(Sink->ErrorUrl);
    HeapFree(GetProcessHeap(), 0, Sink);
    IOleClientSite_Release(&Site->IOleClientSite);
    CoUninitialize();
}

static const BYTE ImageGif[] = {
    0x47, 0x49, 0x46, 0x38, 0x39, 0x61, 0x01, 0x00, 0x01, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xff, 0xff, 0xff, 0x21, 0xf9, 0x04, 0x01, 0x00, 0x00, 0x00, 0x00, 0x2c, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x00, 0x01, 0x00, 0x00, 0x02, 0x02, 0x44, 0x01, 0x00, 0x3b };
static const CHAR ImagePage[] =
    "<html><head><title>img</title></head><body><img id=\"im\" src=\"lntweb_image.gif\"></body></html>";

static BOOL WriteTempFile(LPCWSTR Name, const VOID *Data, DWORD Size, WCHAR *Path)
{
    HANDLE File;
    DWORD Written = 0;

    GetTempPathW(MAX_PATH, Path);
    StringCchCatW(Path, MAX_PATH, Name);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFile(%ls) failed %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    WriteFile(File, Data, Size, &Written, NULL);
    CloseHandle(File);
    return Written == Size;
}

START_TEST(DocumentImageLoad)
{
    IHTMLDocument2 *Document;
    IHTMLDocument3 *Document3 = NULL;
    IPersistMoniker *MonikerPersist = NULL;
    IMoniker *Moniker = NULL;
    IHTMLElement *Element = NULL;
    IHTMLImgElement *Image = NULL;
    SINK *Sink;
    WCHAR PagePath[MAX_PATH], ImagePath[MAX_PATH], Url[INTERNET_MAX_URL_LENGTH];
    VARIANT_BOOL Complete = VARIANT_FALSE;
    DWORD Size, Cookie;
    BSTR Id;
    HRESULT hr;

    CoInitialize(NULL);
    Document = CreateDocument();
    if (!Document)
    {
        win_skip("CLSID_HTMLDocument cannot be created\n");
        CoUninitialize();
        return;
    }
    Sink = CreateSink();
    ok(WriteTempFile(L"lntweb_image.gif", ImageGif, sizeof(ImageGif), ImagePath), "the image file was not written\n");
    ok(WriteTempFile(L"lntweb_image.html", ImagePage, sizeof(ImagePage) - 1, PagePath), "the page file was not written\n");
    Size = ARRAYSIZE(Url);
    hr = UrlCreateFromPathW(PagePath, Url, &Size, 0);
    ok(hr == S_OK, "UrlCreateFromPath returned %08lx\n", hr);
    hr = CreateURLMoniker(NULL, Url, &Moniker);
    ok(hr == S_OK, "CreateURLMoniker returned %08lx\n", hr);
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersistMoniker, (VOID **)&MonikerPersist);
    ok(hr == S_OK, "QueryInterface(IPersistMoniker) returned %08lx\n", hr);
    if (Moniker && MonikerPersist)
    {
        Cookie = Advise((IUnknown *)Document, &IID_IPropertyNotifySink, &Sink->IUnknown, "IPropertyNotifySink");
        hr = IPersistMoniker_Load(MonikerPersist, FALSE, Moniker, NULL, 0);
        ok(hr == S_OK, "IPersistMoniker::Load returned %08lx\n", hr);
        ok(WaitForComplete(Document, Sink), "the document did not reach READYSTATE_COMPLETE\n");
        hr = IHTMLDocument2_QueryInterface(Document, &IID_IHTMLDocument3, (VOID **)&Document3);
        ok(hr == S_OK, "QueryInterface(IHTMLDocument3) returned %08lx\n", hr);
        if (Document3)
        {
            Id = SysAllocString(L"im");
            hr = IHTMLDocument3_getElementById(Document3, Id, &Element);
            SysFreeString(Id);
            ok(hr == S_OK && Element, "getElementById(im) returned %08lx %p\n", hr, Element);
            IHTMLDocument3_Release(Document3);
        }
        if (Element)
        {
            hr = IHTMLElement_QueryInterface(Element, &IID_IHTMLImgElement, (VOID **)&Image);
            ok(hr == S_OK, "QueryInterface(IHTMLImgElement) returned %08lx\n", hr);
            IHTMLElement_Release(Element);
        }
        if (Image)
        {
            hr = IHTMLImgElement_get_complete(Image, &Complete);
            ok(hr == S_OK, "get_complete returned %08lx\n", hr);
            ok(Complete == VARIANT_TRUE, "an image in the parsed page is not complete when the document is: %x\n", Complete);
            IHTMLImgElement_Release(Image);
        }
        Unadvise((IUnknown *)Document, &IID_IPropertyNotifySink, Cookie);
    }
    if (Moniker)
        IMoniker_Release(Moniker);
    if (MonikerPersist)
        IPersistMoniker_Release(MonikerPersist);
    IHTMLDocument2_Release(Document);
    PumpMessages();
    HeapFree(GetProcessHeap(), 0, Sink);
    DeleteFileW(PagePath);
    DeleteFileW(ImagePath);
    CoUninitialize();
}

START_TEST(DocumentFileStyle)
{
    static const CHAR Style[] = "body {width:37px}";
    static const CHAR Html[] =
        "<!doctype html><html><head><meta http-equiv=\"X-UA-Compatible\" content=\"IE=8\">"
        "<style>body {width:11px}</style><link rel=\"stylesheet\" href=\"layout.css\"></head><body>test</body></html>";
    WCHAR Directory[MAX_PATH], Name[80], PagePath[MAX_PATH] = {0}, StylePath[MAX_PATH] = {0};
    WCHAR Url[INTERNET_MAX_URL_LENGTH];
    DWORD Size;
    IHTMLDocument2 *Document = NULL;
    IPersistMoniker *Persist = NULL;
    IMoniker *Moniker = NULL;
    IHTMLElement *Body = NULL;
    IHTMLElement2 *Element = NULL;
    IHTMLCurrentStyle *Current = NULL;
    VARIANT Width;
    HRESULT hr;

    CoInitialize(NULL);
    Size = GetTempPathW(ARRAYSIZE(Directory), Directory);
    if (!Size || Size >= ARRAYSIZE(Directory) - ARRAYSIZE(Name))
    {
        ok(0, "Invalid temporary path length %lu\n", Size);
        goto Done;
    }
    StringCchPrintfW(Name, ARRAYSIZE(Name), L"mshtml %lu", GetCurrentProcessId());
    StringCchCatW(Directory, ARRAYSIZE(Directory), Name);
    if (!CreateDirectoryW(Directory, NULL))
    {
        ok(0, "CreateDirectory failed %lu\n", GetLastError());
        goto Done;
    }
    StringCchCatW(Name, ARRAYSIZE(Name), L"\\layout.css");
    if (!WriteTempFile(Name, Style, sizeof(Style) - 1, StylePath))
    {
        ok(0, "Could not write the stylesheet\n");
        goto Cleanup;
    }
    StringCchPrintfW(Name, ARRAYSIZE(Name), L"mshtml %lu\\page.html", GetCurrentProcessId());
    if (!WriteTempFile(Name, Html, sizeof(Html) - 1, PagePath))
    {
        ok(0, "Could not write the page\n");
        goto Cleanup;
    }
    Document = CreateDocument();
    if (!Document)
        goto Cleanup;
    Size = ARRAYSIZE(Url);
    hr = UrlCreateFromPathW(PagePath, Url, &Size, 0);
    ok(hr == S_OK, "UrlCreateFromPathW returned %08lx\n", hr);
    if (FAILED(hr))
        goto Cleanup;
    hr = CreateURLMoniker(NULL, Url, &Moniker);
    ok(hr == S_OK, "CreateURLMoniker returned %08lx\n", hr);
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersistMoniker, (VOID **)&Persist);
    ok(hr == S_OK, "IPersistMoniker returned %08lx\n", hr);
    if (!Persist || !Moniker)
        goto Cleanup;
    hr = IPersistMoniker_Load(Persist, FALSE, Moniker, NULL, 0);
    ok(hr == S_OK, "IPersistMoniker::Load returned %08lx\n", hr);
    if (FAILED(hr) || !WaitReadyState(Document, READYSTATE_COMPLETE, "file stylesheet"))
        goto Cleanup;
    hr = IHTMLDocument2_get_body(Document, &Body);
    ok(hr == S_OK && Body, "get_body returned %08lx\n", hr);
    if (!Body)
        goto Cleanup;
    hr = IHTMLElement_QueryInterface(Body, &IID_IHTMLElement2, (VOID **)&Element);
    ok(hr == S_OK, "IHTMLElement2 returned %08lx\n", hr);
    if (!Element)
        goto Cleanup;
    hr = IHTMLElement2_get_currentStyle(Element, &Current);
    ok(hr == S_OK && Current, "get_currentStyle returned %08lx\n", hr);
    if (Current)
    {
        VariantInit(&Width);
        hr = IHTMLCurrentStyle_get_width(Current, &Width);
        ok(hr == S_OK && V_VT(&Width) == VT_BSTR && V_BSTR(&Width) && !wcscmp(V_BSTR(&Width), L"37px"),
           "Expected 37px from layout.css, got %08lx type %u value %ls\n", hr, V_VT(&Width),
           V_VT(&Width) == VT_BSTR && V_BSTR(&Width) ? V_BSTR(&Width) : L"(none)");
        VariantClear(&Width);
        IHTMLCurrentStyle_Release(Current);
    }
Cleanup:
    if (Element)
        IHTMLElement2_Release(Element);
    if (Body)
        IHTMLElement_Release(Body);
    if (Persist)
        IPersistMoniker_Release(Persist);
    if (Moniker)
        IMoniker_Release(Moniker);
    if (Document)
        IHTMLDocument2_Release(Document);
    PumpMessages();
    if (*PagePath)
        DeleteFileW(PagePath);
    if (*StylePath)
        DeleteFileW(StylePath);
    RemoveDirectoryW(Directory);
Done:
    CoUninitialize();
}

static BOOL WriteFolderFile(LPCWSTR Folder, LPCWSTR Name, PCSTR Text)
{
    WCHAR Path[MAX_PATH];
    HANDLE File;
    DWORD Size = lstrlenA(Text), Written = 0;
    BOOL Done;

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s", Folder, Name);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFile(%ls) failed %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Done = WriteFile(File, Text, Size, &Written, NULL) && Written == Size;
    CloseHandle(File);
    return Done;
}

static void CheckFolderPage(LPCWSTR Folder, PCSTR Mark, PCSTR Reference, LPCWSTR Expected)
{
    IHTMLDocument2 *Document;
    IPersistMoniker *Persist = NULL;
    IMoniker *Moniker = NULL;
    WCHAR Path[MAX_PATH], Url[INTERNET_MAX_URL_LENGTH];
    CHAR Html[1024];
    DWORD Size = ARRAYSIZE(Url);
    HRESULT hr;

    StringCchPrintfA(Html, ARRAYSIZE(Html),
                     "<!DOCTYPE html>\r\n%s<html><head><title>start</title>"
                     "<meta http-equiv=\"X-UA-Compatible\" content=\"IE=EDGE\">"
                     "<script type=\"text/javascript\" src=\"%s\"></script></head><body>page</body></html>",
                     Mark, Reference);
    if (!WriteFolderFile(Folder, L"page.html", Html))
        return;
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\page.html", Folder);
    Document = CreateDocument();
    if (!Document)
        return;
    hr = UrlCreateFromPathW(Path, Url, &Size, 0);
    ok(hr == S_OK, "UrlCreateFromPathW returned %08lx\n", hr);
    hr = CreateURLMoniker(NULL, Url, &Moniker);
    ok(hr == S_OK, "CreateURLMoniker returned %08lx\n", hr);
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersistMoniker, (VOID **)&Persist);
    ok(hr == S_OK, "IPersistMoniker returned %08lx\n", hr);
    if (Persist && Moniker)
    {
        hr = IPersistMoniker_Load(Persist, FALSE, Moniker, NULL, 0);
        ok(hr == S_OK, "IPersistMoniker::Load returned %08lx\n", hr);
        if (SUCCEEDED(hr) && WaitReadyState(Document, READYSTATE_COMPLETE, Reference))
            CheckTitle(Document, Expected, Reference);
    }
    if (Persist)
        IPersistMoniker_Release(Persist);
    if (Moniker)
        IMoniker_Release(Moniker);
    IHTMLDocument2_Release(Document);
    PumpMessages();
}

START_TEST(DocumentFileFolders)
{
    static const PCSTR Marks[] = { "", "<!-- saved from url=(0014)about:internet -->\r\n" };
    static const LPCWSTR Folders[] = { L"", L"\\pages", L"\\pages\\one", L"\\pages\\one\\sub", L"\\pages\\two" };
    static const struct { UINT Folder; LPCWSTR Name; PCSTR Text; } Scripts[] =
    {
        { 0, L"above.js", "document.title += '-above';" },
        { 2, L"same.js", "document.title += '-same';" },
        { 3, L"below.js", "document.title += '-below';" },
        { 4, L"beside.js", "document.title += '-beside';" },
    };
    WCHAR Root[MAX_PATH], Other[MAX_PATH], Folder[ARRAYSIZE(Folders)][MAX_PATH], Path[MAX_PATH];
    WCHAR Url[INTERNET_MAX_URL_LENGTH];
    CHAR Address[INTERNET_MAX_URL_LENGTH];
    DWORD Size = ARRAYSIZE(Url);
    UINT i;

    Size = GetTempPathW(ARRAYSIZE(Root), Root);
    ok(Size && Size < 160, "GetTempPathW returned %lu\n", Size);
    if (!Size || Size >= 160)
        return;
    StringCchPrintfW(Root + Size, ARRAYSIZE(Root) - Size, L"mshtml folders %lu", GetCurrentProcessId());
    ok(GetWindowsDirectoryW(Other, ARRAYSIZE(Other)) >= 3, "GetWindowsDirectoryW failed %lu\n", GetLastError());
    StringCchPrintfW(Other + 3, ARRAYSIZE(Other) - 3, L"mshtml-other-%lu", GetCurrentProcessId());
    ok(CreateDirectoryW(Other, NULL), "CreateDirectory(%ls) failed %lu\n", Other, GetLastError());
    WriteFolderFile(Other, L"other.js", "document.title += '-other';");
    for (i = 0; i < ARRAYSIZE(Folders); i++)
    {
        StringCchPrintfW(Folder[i], MAX_PATH, L"%s%s", Root, Folders[i]);
        ok(CreateDirectoryW(Folder[i], NULL), "CreateDirectory(%ls) failed %lu\n", Folder[i], GetLastError());
    }
    for (i = 0; i < ARRAYSIZE(Scripts); i++)
        WriteFolderFile(Folder[Scripts[i].Folder], Scripts[i].Name, Scripts[i].Text);
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\other.js", Other);
    Size = ARRAYSIZE(Url);
    ok(UrlCreateFromPathW(Path, Url, &Size, 0) == S_OK, "UrlCreateFromPathW failed\n");
    StringCchPrintfA(Address, ARRAYSIZE(Address), "%ls", Url);

    CoInitialize(NULL);
    for (i = 0; i < ARRAYSIZE(Marks); i++)
    {
        winetest_push_context(i ? "marked page" : "plain page");
        CheckFolderPage(Folder[2], Marks[i], "same.js", L"start-same");
        CheckFolderPage(Folder[2], Marks[i], "sub/below.js", L"start-below");
        CheckFolderPage(Folder[2], Marks[i], "sub\\below.js", L"start-below");
        CheckFolderPage(Folder[2], Marks[i], "../../above.js", L"start-above");
        CheckFolderPage(Folder[2], Marks[i], "..\\two\\beside.js", L"start-beside");
        CheckFolderPage(Folder[2], Marks[i], Address, L"start-other");
        CheckFolderPage(Folder[2], Marks[i], "../missing.js", L"start");
        winetest_pop_context();
    }
    CoUninitialize();

    for (i = 0; i < ARRAYSIZE(Scripts); i++)
    {
        StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s", Folder[Scripts[i].Folder], Scripts[i].Name);
        DeleteFileW(Path);
    }
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\page.html", Folder[2]);
    DeleteFileW(Path);
    for (i = ARRAYSIZE(Folders); i-- > 0;)
        RemoveDirectoryW(Folder[i]);
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\other.js", Other);
    DeleteFileW(Path);
    RemoveDirectoryW(Other);
}

static void CheckResourceScript(LPCWSTR Module, UINT Id, LPCWSTR Expected)
{
    WCHAR Url[INTERNET_MAX_URL_LENGTH];
    IHTMLDocument2 *Document;
    IPersistMoniker *Persist = NULL;
    IMoniker *Moniker = NULL;
    HRESULT hr;

    hr = StringCchPrintfW(Url, ARRAYSIZE(Url), L"res://%s/%u", Module, Id);
    ok(hr == S_OK, "StringCchPrintfW returned %08lx\n", hr);
    if (FAILED(hr))
        return;

    CoInitialize(NULL);
    Document = CreateDocument();
    if (!Document)
        goto Cleanup;
    hr = CreateURLMoniker(NULL, Url, &Moniker);
    ok(hr == S_OK, "CreateURLMoniker returned %08lx\n", hr);
    if (FAILED(hr))
        goto Cleanup;
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersistMoniker, (VOID **)&Persist);
    ok(hr == S_OK, "IPersistMoniker returned %08lx\n", hr);
    if (FAILED(hr))
        goto Cleanup;
    hr = IPersistMoniker_Load(Persist, FALSE, Moniker, NULL, 0);
    ok(hr == S_OK, "IPersistMoniker::Load returned %08lx\n", hr);
    if (FAILED(hr) || !WaitReadyState(Document, READYSTATE_COMPLETE, "resource script"))
        goto Cleanup;
    CheckTitle(Document, Expected, "scripts in a res page");
Cleanup:
    if (Persist)
        IPersistMoniker_Release(Persist);
    if (Moniker)
        IMoniker_Release(Moniker);
    if (Document)
        IHTMLDocument2_Release(Document);
    PumpMessages();
    CoUninitialize();
}

static BOOL ResourceScriptModule(_Out_writes_(MAX_PATH) PWSTR Module)
{
    DWORD Length = GetModuleFileNameW(NULL, Module, MAX_PATH);

    ok(Length && Length < MAX_PATH, "GetModuleFileNameW returned %lu\n", Length);
    return Length && Length < MAX_PATH;
}

START_TEST(DocumentResourceScript)
{
    static const char Literal[] = "document.title += '-literal';";
    WCHAR Module[MAX_PATH], Temp[MAX_PATH], File[MAX_PATH];
    HRSRC Number, Name;
    HMODULE Copy;
    DWORD Length;
    HANDLE Update;
    BOOL Added, Saved;

    if (!ResourceScriptModule(Module))
        return;
    CheckResourceScript(Module, 101, L"start-named-numbered-both");

    /* llvm-rc rejects a quoted decimal name, so add it to a private copy. */
    Length = GetTempPathW(ARRAYSIZE(Temp), Temp);
    if (!Length || Length >= ARRAYSIZE(Temp) || !GetTempFileNameW(Temp, L"res", 0, File))
    {
        ok(0, "Cannot create a temporary resource file, error %lu\n", GetLastError());
        return;
    }
    if (!CopyFileW(Module, File, FALSE))
    {
        ok(0, "Cannot copy the page resources, error %lu\n", GetLastError());
        goto Cleanup;
    }
    Update = BeginUpdateResourceW(File, FALSE);
    ok(Update != NULL, "BeginUpdateResourceW failed, error %lu\n", GetLastError());
    if (!Update)
        goto Cleanup;
    Added = UpdateResourceW(Update, MAKEINTRESOURCEW(10), L"202", 0, (PVOID)Literal, sizeof(Literal) - 1);
    if (Added)
        Added = UpdateResourceW(Update, MAKEINTRESOURCEW(10), L"501", 0, (PVOID)Literal, sizeof(Literal) - 1);
    ok(Added, "Cannot add the literal resource name, error %lu\n", GetLastError());
    Saved = EndUpdateResourceW(Update, !Added);
    ok(Saved, "EndUpdateResourceW failed, error %lu\n", GetLastError());
    if (!Added || !Saved)
        goto Cleanup;
    Copy = LoadLibraryExW(File, NULL, LOAD_LIBRARY_AS_DATAFILE);
    ok(Copy != NULL, "Cannot read the resource copy, error %lu\n", GetLastError());
    if (!Copy)
        goto Cleanup;
    Number = FindResourceW(Copy, MAKEINTRESOURCEW(202), MAKEINTRESOURCEW(10));
    Name = FindResourceW(Copy, L"202", MAKEINTRESOURCEW(10));
    ok(Number && Name && Number != Name, "Expected distinct numeric and named script resources\n");
    Number = FindResourceW(Copy, MAKEINTRESOURCEW(501), MAKEINTRESOURCEW(10));
    Name = FindResourceW(Copy, L"501", MAKEINTRESOURCEW(10));
    ok(!Number && Name, "Expected only the literal name for script 501\n");
    FreeLibrary(Copy);
    CheckResourceScript(File, 101, L"start-named-numbered-both");
Cleanup:
    ok(DeleteFileW(File), "Cannot delete the resource copy, error %lu\n", GetLastError());
}

START_TEST(DocumentDeferredScript)
{
    WCHAR Module[MAX_PATH];

    if (ResourceScriptModule(Module))
        CheckResourceScript(Module, 102, L"start-head-inline-body-first-second");
}

START_TEST(DocumentEncodedResource)
{
    static const struct
    {
        PCSTR What;
        PCWSTR Expected;
    } Checks[] =
    {
        { "script beside the page", L"loaded" },
        { "location.href", L"same" },
        { "location as text", L"same" },
        { "unknown ActiveX object", L"800a01ad" },
        { "XML file of another module", L"started" },
        { "XML file beside the page", L"started" },
        { "text of the XML file", L"text" },
    };
    WCHAR Module[MAX_PATH], Url[INTERNET_MAX_URL_LENGTH] = L"res://";
    IHTMLDocument2 *Document = NULL;
    IPersistMoniker *Persist = NULL;
    IMoniker *Moniker = NULL;
    BSTR Title = NULL;
    PWSTR Next, End;
    PCWSTR Source;
    HRESULT hr;
    UINT Index;

    if (!ResourceScriptModule(Module))
        return;
    for (Source = Module; *Source; Source++)
    {
        WCHAR Single[2] = { *Source, 0 };
        StringCchCatW(Url, ARRAYSIZE(Url), *Source == L'\\' ? L"%5C" : Single);
    }
    hr = StringCchCatW(Url, ARRAYSIZE(Url), L"/103");
    ok(hr == S_OK, "StringCchCatW returned %08lx\n", hr);

    CoInitialize(NULL);
    Document = CreateDocument();
    if (!Document)
        goto Cleanup;
    hr = CreateURLMoniker(NULL, Url, &Moniker);
    ok(hr == S_OK, "CreateURLMoniker returned %08lx\n", hr);
    if (FAILED(hr))
        goto Cleanup;
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersistMoniker, (VOID **)&Persist);
    ok(hr == S_OK, "IPersistMoniker returned %08lx\n", hr);
    if (FAILED(hr))
        goto Cleanup;
    hr = IPersistMoniker_Load(Persist, FALSE, Moniker, NULL, 0);
    ok(hr == S_OK, "IPersistMoniker::Load returned %08lx\n", hr);
    if (FAILED(hr))
        goto Cleanup;
    for (;;)
    {
        PumpMessages();
        SysFreeString(Title);
        Title = NULL;
        if (SUCCEEDED(GetTitle(Document, &Title)) && Title && !wcsncmp(Title, L"done;", 5))
            break;
        WaitForMessage();
    }
    Next = Title + 5;
    for (Index = 0; Index < ARRAYSIZE(Checks); Index++)
    {
        End = Next ? wcschr(Next, L';') : NULL;
        if (End)
            *End++ = 0;
        ok(Next && !wcscmp(Next, Checks[Index].Expected), "%s: \"%ls\", expected \"%ls\"\n",
           Checks[Index].What, Next ? Next : L"(null)", Checks[Index].Expected);
        Next = End;
    }
Cleanup:
    SysFreeString(Title);
    if (Persist)
        IPersistMoniker_Release(Persist);
    if (Moniker)
        IMoniker_Release(Moniker);
    if (Document)
        IHTMLDocument2_Release(Document);
    PumpMessages();
    CoUninitialize();
}

START_TEST(DocumentSelectorAlias)
{
    static const CHAR Page[] =
        "<!doctype html><html><head><meta http-equiv='X-UA-Compatible' content='IE=11'>"
        "<title>start</title></head><body><p></p></body></html>";
    static const WCHAR Script[] =
        L"Element.prototype.matches = Element.prototype.msMatchesSelector;"
        L"var p = document.getElementsByTagName('p')[0];"
        L"var result = String(p.matches('p')) + ':' + p.matches('div');"
        L"Element.prototype.matches = function () { throw new Error('page matches called'); };"
        L"document.title = result + ':' + p.msMatchesSelector('p') + ':' + "
        L"document.querySelectorAll('p,div').length;";
    IHTMLDocument2 *Document;
    HRESULT hr;

    CoInitialize(NULL);
    Document = CreateDocument();
    if (Document)
    {
        LoadFromStreamText(Document, Page);
        if (WaitReadyState(Document, READYSTATE_COMPLETE, "selector page"))
        {
            hr = ExecScriptDocument(Document, Script, L"javascript");
            ok(hr == S_OK, "execScript returned %08lx\n", hr);
            CheckTitle(Document, L"true:false:true:1", "alias for msMatchesSelector");
        }
        IHTMLDocument2_Release(Document);
        PumpMessages();
    }
    CoUninitialize();
}

static void CheckPageScriptTitle(const CHAR *Page, LPCWSTR Script, LPCWSTR Expected, const char *Label)
{
    IHTMLDocument2 *Document = CreateDocument();
    HRESULT hr;

    if (!Document)
        return;
    LoadFromStreamText(Document, Page);
    if (WaitReadyState(Document, READYSTATE_COMPLETE, Label))
    {
        hr = ExecScriptDocument(Document, Script, L"javascript");
        ok(hr == S_OK, "execScript returned %08lx\n", hr);
        CheckTitle(Document, Expected, Label);
    }
    IHTMLDocument2_Release(Document);
    PumpMessages();
}

START_TEST(DocumentUrlObject)
{
    static const WCHAR Script[] =
        L"(function () {"
        L"var u = window.URL, result = [document.documentMode, typeof u, typeof window.URLSearchParams];"
        L"if (u) {"
        L"  result.push(typeof u.prototype, Object.prototype.toString.call(u));"
        L"  try { new u('https://example.org/'); result.push('constructed'); }"
        L"  catch (e) { result.push(e.name); }"
        L"}"
        L"document.title = result.join('|');"
        L"})();";

    CoInitialize(NULL);
    CheckPageScriptTitle("<!doctype html><html><head><meta http-equiv='X-UA-Compatible' content='IE=9'></head><body></body></html>",
                         Script, L"9|undefined|undefined", "window.URL");
    CheckPageScriptTitle("<!doctype html><html><head><meta http-equiv='X-UA-Compatible' content='IE=10'></head><body></body></html>",
                         Script, L"10|object|undefined|undefined|[object URL]|TypeError", "window.URL");
    CheckPageScriptTitle("<!doctype html><html><head><meta http-equiv='X-UA-Compatible' content='IE=11'></head><body></body></html>",
                         Script, L"11|object|undefined|undefined|[object URL]|TypeError", "window.URL");
    CoUninitialize();
}

START_TEST(DocumentTokenList)
{
    static const WCHAR Script[] =
        L"(function () {"
        L"var proto = DOMTokenList.prototype, el = document.createElement('span'), list = el.classList;"
        L"var result = [document.documentMode], replacement = function () {};"
        L"function check() {"
        L"  var div = document.createElement('div');"
        L"  try {"
        L"    var tokens = div.classList;"
        L"    result.push(Object.getPrototypeOf(tokens) === proto, tokens.toggle('x'), div.className);"
        L"  } catch (e) { result.push(e.name); }"
        L"}"
        L"window.DOMTokenList = replacement;"
        L"result.push(window.DOMTokenList === replacement, el.classList === list);"
        L"check();"
        L"window.DOMTokenList = undefined;"
        L"check();"
        L"document.title = result.join('|');"
        L"})();";

    CoInitialize(NULL);
    CheckPageScriptTitle("<!doctype html><html><head><meta http-equiv='X-UA-Compatible' content='IE=10'></head><body></body></html>",
                         Script, L"10|true|true|true|true|x|true|true|x", "DOMTokenList in mode 10");
    CheckPageScriptTitle("<!doctype html><html><head><meta http-equiv='X-UA-Compatible' content='IE=11'></head><body></body></html>",
                         Script, L"11|true|true|true|true|x|true|true|x", "DOMTokenList in mode 11");
    CoUninitialize();
}

START_TEST(DocumentAnimationSelector)
{
    static const CHAR Page[] =
        "<!doctype html><html><head><meta http-equiv='X-UA-Compatible' content='IE=11'>"
        "<style>@keyframes fade { from { opacity: 0; } to { opacity: 1; } }"
        ".plain { color: red; } .other { animation: fade 1s; }</style>"
        "</head><body><div id='box'></div><script>"
        "var box = document.getElementById('box'), calls = 0;"
        "box.matches = function () { ++calls; return false; };"
        "box.className = 'plain';"
        "</script></body></html>";
    static const WCHAR Script[] =
        L"document.title = [calls, box.msMatchesSelector('.plain'), box.matches('.other'), calls].join('|');";

    CoInitialize(NULL);
    CheckPageScriptTitle(Page, Script, L"0|true|false|1", "animation matching and the page's matches method");
    CoUninitialize();
}

START_TEST(DocumentChildRemoval)
{
    static const CHAR Page[] =
        "<!doctype html><html><head><meta http-equiv='X-UA-Compatible' content='IE=11'>"
        "</head><body></body></html>";
    static const WCHAR Script[] =
        L"(function () {"
        L"var calls = 0, result = [];"
        L"function remove() { ++calls; throw new Error('page remove'); }"
        L"function check(node) {"
        L"  var p = document.createElement('div'), q = document.createElement('div');"
        L"  var sibling = document.createElement('b'), replacement = document.createElement('i');"
        L"  p.appendChild(node); p.appendChild(sibling);"
        L"  node.remove = remove;"
        L"  try {"
        L"    result.push(p.removeChild(node) === node && node.parentNode === null && p.firstChild === sibling);"
        L"    result.push(q.appendChild(node) === node && q.firstChild === node);"
        L"    result.push(p.insertBefore(node, sibling) === node && !q.firstChild && node.nextSibling === sibling);"
        L"    result.push(p.replaceChild(replacement, node) === node && node.parentNode === null &&"
        L"                p.firstChild === replacement && sibling.previousSibling === replacement);"
        L"  } catch (e) { result.push(e.name); }"
        L"  result.push(calls);"
        L"  try { node.remove(); } catch (e) { result.push(e.message); }"
        L"}"
        L"check(document.createElement('span'));"
        L"check(document.createTextNode('text'));"
        L"document.title = result.join('|');"
        L"})();";

    CoInitialize(NULL);
    CheckPageScriptTitle(Page, Script, L"true|true|true|true|0|page remove|true|true|true|true|1|page remove",
                         "tree changes and the page's remove method");
    CoUninitialize();
}

START_TEST(DocumentParserBody)
{
    static const CHAR Page[] =
        "<!doctype html><html><head><meta http-equiv='X-UA-Compatible' content='IE=11'>"
        "<script>var result = [document.body === null, document.getElementsByTagName('body').length];</script>"
        "</head><body id='main'><div id='content'></div></body></html>";
    static const WCHAR Script[] =
        L"result.push(document.getElementsByTagName('body').length, document.body.id,"
        L"            document.body === document.getElementById('content').parentNode);"
        L"document.title = result.join('|');";

    CoInitialize(NULL);
    CheckPageScriptTitle(Page, Script, L"true|0|1|main|true", "document.body before and after the body start tag");
    CoUninitialize();
}

START_TEST(DocumentReadySource)
{
    static const CHAR Page[] =
        "<!doctype html><html><head><meta http-equiv='X-UA-Compatible' content='IE=11'>"
        "</head><body><div></div></body></html>";
    IHTMLDocument2 *Document;
    SINK *Sink;
    DWORD Cookie;

    CoInitialize(NULL);
    Document = CreateDocument();
    if (Document)
    {
        Sink = CreateSink();
        ok(Sink != NULL, "could not allocate the document sink\n");
        if (Sink)
        {
            Sink->ReadyDocument = Document;
            Cookie = Advise((IUnknown *)Document, &IID_IPropertyNotifySink, &Sink->IUnknown, "IPropertyNotifySink");
            LoadFromStreamText(Document, Page);
            ok(WaitForComplete(Document, Sink), "document did not reach READYSTATE_COMPLETE\n");
            ok(Sink->ReadySources > 0, "no readystatechange event object\n");
            ok(Sink->ReadySourceStatus == S_OK, "get_srcElement returned %08lx\n", Sink->ReadySourceStatus);
            ok(!Sink->ReadyElements, "%ld document events returned an element\n", Sink->ReadyElements);
            if (Sink->ReadyCookie)
                Unadvise((IUnknown *)Document, &DIID_HTMLDocumentEvents2, Sink->ReadyCookie);
            Unadvise((IUnknown *)Document, &IID_IPropertyNotifySink, Cookie);
            IUnknown_Release(&Sink->IUnknown);
        }
        IHTMLDocument2_Release(Document);
        PumpMessages();
    }
    CoUninitialize();
}
