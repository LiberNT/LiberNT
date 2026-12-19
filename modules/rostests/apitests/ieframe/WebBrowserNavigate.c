/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The WebBrowser control reaches its page without Wine Gecko: Navigate2, the
 *              DWebBrowserEvents2 sequence and the document, compared check by check with Windows 11
 *              (from fix/mshtml-lntweb 746ee4dc603)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <exdisp.h>
#include <exdispid.h>
#include <mshtml.h>
#include <mshtmhst.h>
#include <urlmon.h>
#include <hlink.h>
#include <wininet.h>
#include <shlwapi.h>
#include <strsafe.h>

#ifdef __LIBERNT__
#define APITEST_RECT LPRECT
#else
#define APITEST_RECT LPCRECT
#endif
#define MAX_EVENTS 96
#define CGID_DOC_HOST_COMMAND_HANDLER_DATA1 0xf38bc242

static const CHAR PageHtml[] = "<html><head><title>WebBrowser page</title></head><body><p id=p>web</p></body></html>";
static const CHAR TargetHtml[] = "<html><head><title>target page</title></head><body><a id=next href=\"mshtml57-nav.html\">back</a></body></html>";

typedef struct
{
    IUnknown IUnknown;
    IDispatch IDispatch;
    LONG Ref;
    DISPID Events[MAX_EVENTS];
    WCHAR Urls[MAX_EVENTS][160];
    INT EventCount;
    volatile LONG DocumentComplete;
} EVENT_SINK;

typedef struct
{
    IOleClientSite IOleClientSite;
    IOleInPlaceSite IOleInPlaceSite;
    IOleInPlaceFrame IOleInPlaceFrame;
    IDocHostUIHandler IDocHostUIHandler;
    IOleCommandTarget IOleCommandTarget;
    IDispatch IDispatch;
    LONG Ref;
    HWND Window;
} HOST_SITE;

static VOID PumpMessages(VOID)
{
    MSG Message;
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
}

static BOOL PumpUntil(volatile LONG *Flag)
{
    for (;;)
    {
        PumpMessages();
        if (*Flag)
            return TRUE;
        MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
}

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
    Class.lpszClassName = L"WebBrowserApitestHost";
    if (!RegisterClassW(&Class) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return NULL;
    return CreateWindowExW(0, Class.lpszClassName, L"webbrowser apitest", WS_OVERLAPPEDWINDOW, 0, 0, 320, 240, NULL,
                           NULL, Instance, NULL);
}

/* ---------------- the event sink ---------------- */

static HRESULT WINAPI SinkQueryInterface(REFIID Interface, VOID **Object, VOID *Base)
{
    EVENT_SINK *This = Base;
    *Object = NULL;
    if (IsEqualGUID(Interface, &IID_IUnknown))
        *Object = &This->IUnknown;
    else if (IsEqualGUID(Interface, &IID_IDispatch))
        *Object = &This->IDispatch;
    if (*Object)
        IUnknown_AddRef((IUnknown *)*Object);
    return *Object ? S_OK : E_NOINTERFACE;
}

static ULONG WINAPI SinkAddRef(VOID *Base)
{
    return InterlockedIncrement(&((EVENT_SINK *)Base)->Ref);
}

static ULONG WINAPI SinkRelease(VOID *Base)
{
    EVENT_SINK *This = Base;
    LONG Ref = InterlockedDecrement(&This->Ref);
    if (!Ref)
        HeapFree(GetProcessHeap(), 0, This);
    return Ref;
}

#define SINK_MEMBER(member, type) \
    static HRESULT WINAPI Sink_##member##_QueryInterface(type *iface, REFIID riid, VOID **ppv) \
    { return SinkQueryInterface(riid, ppv, (CHAR *)iface - offsetof(EVENT_SINK, member)); } \
    static ULONG WINAPI Sink_##member##_AddRef(type *iface) { return SinkAddRef((CHAR *)iface - offsetof(EVENT_SINK, member)); } \
    static ULONG WINAPI Sink_##member##_Release(type *iface) { return SinkRelease((CHAR *)iface - offsetof(EVENT_SINK, member)); }

SINK_MEMBER(IUnknown, IUnknown)
SINK_MEMBER(IDispatch, IDispatch)

static HRESULT WINAPI SinkGetTypeInfoCount(IDispatch *iface, UINT *Count) { *Count = 0; return E_NOTIMPL; }
static HRESULT WINAPI SinkGetTypeInfo(IDispatch *iface, UINT Index, LCID Lcid, ITypeInfo **Info) { return E_NOTIMPL; }
static HRESULT WINAPI SinkGetIDsOfNames(IDispatch *iface, REFIID Riid, LPOLESTR *Names, UINT Count, LCID Lcid, DISPID *Ids) { return E_NOTIMPL; }

static HRESULT WINAPI SinkInvoke(IDispatch *iface, DISPID Dispid, REFIID Riid, LCID Lcid, WORD Flags, DISPPARAMS *Parameters,
                                 VARIANT *Result, EXCEPINFO *Error, UINT *Argument)
{
    EVENT_SINK *This = (EVENT_SINK *)((CHAR *)iface - offsetof(EVENT_SINK, IDispatch));
    if (Result)
        VariantInit(Result);
    if (This->EventCount < MAX_EVENTS)
    {
        INT Index = This->EventCount++;
        This->Events[Index] = Dispid;
        This->Urls[Index][0] = 0;
        if (Parameters && Parameters->cArgs >= 1 && Parameters->rgvarg[0].vt == (VT_BYREF | VT_VARIANT) &&
            Parameters->rgvarg[0].pvarVal && V_VT(Parameters->rgvarg[0].pvarVal) == VT_BSTR)
            StringCchCopyW(This->Urls[Index], ARRAYSIZE(This->Urls[Index]), V_BSTR(Parameters->rgvarg[0].pvarVal));
    }
    if (Dispid == DISPID_DOCUMENTCOMPLETE)
        InterlockedExchange(&This->DocumentComplete, 1);
    return S_OK;
}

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

static EVENT_SINK *CreateEventSink(VOID)
{
    EVENT_SINK *This = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*This));
    if (!This)
        return NULL;
    This->IUnknown.lpVtbl = &SinkUnknownVtbl;
    This->IDispatch.lpVtbl = &SinkDispatchVtbl;
    This->Ref = 1;
    return This;
}

static INT CountEvent(EVENT_SINK *Sink, DISPID Dispid)
{
    INT Count = 0, Index;
    for (Index = 0; Index < Sink->EventCount; Index++)
        if (Sink->Events[Index] == Dispid)
            Count++;
    return Count;
}

static VOID CheckEventUrl(EVENT_SINK *Sink, DISPID Dispid, LPCWSTR Suffix, PCSTR What)
{
    INT Index, Found = -1;
    for (Index = 0; Index < Sink->EventCount; Index++)
        if (Sink->Events[Index] == Dispid)
            Found = Index;
    ok(Found >= 0, "%s: event %ld was not fired\n", What, (LONG)Dispid);
    if (Found < 0)
        return;
    {
        SIZE_T Length = wcslen(Sink->Urls[Found]), SuffixLength = wcslen(Suffix);
        ok(Length >= SuffixLength && !_wcsicmp(Sink->Urls[Found] + Length - SuffixLength, Suffix),
           "%s: event %ld reported \"%ls\", expected it to end with \"%ls\"\n", What, (LONG)Dispid, Sink->Urls[Found], Suffix);
    }
}

static BOOL WaitDocumentComplete(EVENT_SINK *Sink, PCSTR What)
{
    BOOL Reached;
    InterlockedExchange(&Sink->DocumentComplete, 0);
    Reached = PumpUntil(&Sink->DocumentComplete);
    ok(Reached, "%s: DocumentComplete was not fired\n", What);
    return Reached;
}

/* ---------------- the host's client site ---------------- */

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
static HRESULT WINAPI InPlaceCanActivate(IOleInPlaceSite *iface) { return S_OK; }
static HRESULT WINAPI InPlaceOnActivate(IOleInPlaceSite *iface) { return S_OK; }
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
static HRESULT WINAPI InPlaceOnDeactivate(IOleInPlaceSite *iface) { return S_OK; }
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
static HRESULT WINAPI HostGetExternal(IDocHostUIHandler *iface, IDispatch **Dispatch) { *Dispatch = NULL; return E_FAIL; }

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
    if (Group && Group->Data1 == CGID_DOC_HOST_COMMAND_HANDLER_DATA1 && Id == 40)
        return S_OK;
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

static HOST_SITE *CreateSite(VOID)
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
    return This;
}

static VOID CheckDocument(IWebBrowser2 *Browser, LPCWSTR Title, PCSTR What)
{
    IDispatch *Dispatch = NULL;
    IHTMLDocument2 *Document = NULL;
    DISPPARAMS Parameters = { NULL, NULL, 0, 0 };
    VARIANT Value;
    BSTR Text;
    HRESULT hr;

    hr = IWebBrowser2_get_Document(Browser, &Dispatch);
    ok(hr == S_OK && Dispatch, "%s: get_Document returned %08lx %p\n", What, hr, Dispatch);
    if (!Dispatch)
        return;
    hr = IDispatch_QueryInterface(Dispatch, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK, "%s: document QueryInterface(IHTMLDocument2) returned %08lx\n", What, hr);
    if (Document)
    {
        VariantInit(&Value);
        hr = IDispatch_Invoke((IDispatch *)Document, DISPID_READYSTATE, &IID_NULL, LOCALE_SYSTEM_DEFAULT,
                              DISPATCH_PROPERTYGET, &Parameters, &Value, NULL, NULL);
        ok(hr == S_OK && V_VT(&Value) == VT_I4 && V_I4(&Value) == READYSTATE_COMPLETE,
           "%s: document Invoke(DISPID_READYSTATE) returned %08lx state %ld\n", What, hr,
           V_VT(&Value) == VT_I4 ? V_I4(&Value) : -1);
        VariantClear(&Value);
        hr = IHTMLDocument2_get_title(Document, &Text);
        ok(hr == S_OK && Text && !wcscmp(Text, Title), "%s: document title returned %08lx \"%ls\", expected \"%ls\"\n",
           What, hr, Text ? Text : L"(null)", Title);
        SysFreeString(Text);
        IHTMLDocument2_Release(Document);
    }
    IDispatch_Release(Dispatch);
}

START_TEST(WebBrowserNavigate)
{
    IWebBrowser2 *Browser = NULL;
    IOleObject *Object = NULL;
    IConnectionPointContainer *Container = NULL;
    IConnectionPoint *Point = NULL;
    EVENT_SINK *Sink;
    HOST_SITE *Site;
    HWND Host;
    VARIANT Url, Empty, Location;
    WCHAR Path[MAX_PATH], FileUrl[INTERNET_MAX_URL_LENGTH];
    HANDLE File;
    DWORD Written, Size, Cookie = 0;
    READYSTATE Ready;
    HRESULT hr;

    CoInitialize(NULL);
    Host = CreateHostWindow();
    ok(Host != NULL, "CreateWindow failed %lu\n", GetLastError());
    Site = CreateSite();
    Site->Window = Host;
    Sink = CreateEventSink();
    hr = CoCreateInstance(&CLSID_WebBrowser, NULL, CLSCTX_INPROC_SERVER, &IID_IWebBrowser2, (VOID **)&Browser);
    ok(hr == S_OK, "CoCreateInstance(CLSID_WebBrowser) returned %08lx\n", hr);
    if (!Browser || !Host)
    {
        win_skip("no WebBrowser control\n");
        IOleClientSite_Release(&Site->IOleClientSite);
        HeapFree(GetProcessHeap(), 0, Sink);
        CoUninitialize();
        return;
    }
    hr = IWebBrowser2_QueryInterface(Browser, &IID_IOleObject, (VOID **)&Object);
    ok(hr == S_OK, "QueryInterface(IOleObject) returned %08lx\n", hr);
    hr = IOleObject_SetClientSite(Object, &Site->IOleClientSite);
    ok(hr == S_OK, "IOleObject::SetClientSite returned %08lx\n", hr);
    hr = IOleObject_DoVerb(Object, OLEIVERB_SHOW, NULL, &Site->IOleClientSite, -1, Host, NULL);
    ok(hr == S_OK, "IOleObject::DoVerb(OLEIVERB_SHOW) returned %08lx\n", hr);
    hr = IWebBrowser2_QueryInterface(Browser, &IID_IConnectionPointContainer, (VOID **)&Container);
    ok(hr == S_OK, "QueryInterface(IConnectionPointContainer) returned %08lx\n", hr);
    hr = IConnectionPointContainer_FindConnectionPoint(Container, &DIID_DWebBrowserEvents2, &Point);
    ok(hr == S_OK, "FindConnectionPoint(DIID_DWebBrowserEvents2) returned %08lx\n", hr);
    hr = IConnectionPoint_Advise(Point, &Sink->IUnknown, &Cookie);
    ok(hr == S_OK, "Advise(DWebBrowserEvents2) returned %08lx\n", hr);
    IConnectionPoint_Release(Point);
    IConnectionPointContainer_Release(Container);

    VariantInit(&Url);
    VariantInit(&Empty);
    V_VT(&Url) = VT_BSTR;
    V_BSTR(&Url) = SysAllocString(L"about:blank");
    hr = IWebBrowser2_Navigate2(Browser, &Url, &Empty, &Empty, &Empty, &Empty);
    ok(hr == S_OK, "Navigate2(about:blank) returned %08lx\n", hr);
    VariantClear(&Url);
    if (WaitDocumentComplete(Sink, "about:blank"))
    {
        ok(CountEvent(Sink, DISPID_BEFORENAVIGATE2) >= 1, "BeforeNavigate2 fired %d times\n", CountEvent(Sink, DISPID_BEFORENAVIGATE2));
        ok(CountEvent(Sink, DISPID_NAVIGATECOMPLETE2) == 1, "NavigateComplete2 fired %d times, expected 1\n",
           CountEvent(Sink, DISPID_NAVIGATECOMPLETE2));
        ok(CountEvent(Sink, DISPID_DOCUMENTCOMPLETE) == 1, "DocumentComplete fired %d times, expected 1\n",
           CountEvent(Sink, DISPID_DOCUMENTCOMPLETE));
        CheckEventUrl(Sink, DISPID_DOCUMENTCOMPLETE, L"about:blank", "about:blank");
        CheckEventUrl(Sink, DISPID_NAVIGATECOMPLETE2, L"about:blank", "about:blank");
        hr = IWebBrowser2_get_ReadyState(Browser, &Ready);
        ok(hr == S_OK && Ready == READYSTATE_COMPLETE, "get_ReadyState returned %08lx state %d\n", hr, (INT)Ready);
        CheckDocument(Browser, L"", "about:blank");
    }

    {
        IOleInPlaceObject *InPlace = NULL;
        RECT Rect = { 10, 20, 410, 320 };
        HWND Embedding = NULL, Server = NULL;

        hr = IWebBrowser2_QueryInterface(Browser, &IID_IOleInPlaceObject, (VOID **)&InPlace);
        ok(hr == S_OK, "QueryInterface(IOleInPlaceObject) returned %08lx\n", hr);
        if (InPlace)
        {
            hr = IOleInPlaceObject_GetWindow(InPlace, &Embedding);
            ok(hr == S_OK && Embedding, "IOleInPlaceObject::GetWindow returned %08lx %p\n", hr, Embedding);
            hr = IOleInPlaceObject_SetObjectRects(InPlace, &Rect, NULL);
            ok(hr == S_OK, "SetObjectRects returned %08lx\n", hr);
            IOleInPlaceObject_Release(InPlace);
        }
        if (Embedding)
        {
            HWND DocObject = FindWindowExW(Embedding, NULL, L"Shell DocObject View", NULL);

            Server = FindWindowExW(DocObject ? DocObject : Embedding, NULL, L"Internet Explorer_Server", NULL);
        }
        ok(Server != NULL, "no 'Internet Explorer_Server' window under the in-place window %p\n", Embedding);
        if (Server)
        {
            RECT Rect;

            GetClientRect(Server, &Rect);
            ok(Rect.right == 400 && Rect.bottom == 300, "Internet Explorer_Server client size %ld x %ld, expected 400 x 300\n",
               Rect.right, Rect.bottom);
        }
    }

    GetTempPathW(MAX_PATH, Path);
    StringCchCatW(Path, MAX_PATH, L"mshtml57-nav.html");
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFile(%ls) failed %lu\n", Path, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        WriteFile(File, PageHtml, sizeof(PageHtml) - 1, &Written, NULL);
        CloseHandle(File);
    }
    Size = ARRAYSIZE(FileUrl);
    hr = UrlCreateFromPathW(Path, FileUrl, &Size, 0);
    ok(hr == S_OK, "UrlCreateFromPath returned %08lx\n", hr);
    VariantInit(&Url);
    V_VT(&Url) = VT_BSTR;
    V_BSTR(&Url) = SysAllocString(FileUrl);
    hr = IWebBrowser2_Navigate2(Browser, &Url, &Empty, &Empty, &Empty, &Empty);
    ok(hr == S_OK, "Navigate2(file url) returned %08lx\n", hr);
    VariantClear(&Url);
    if (WaitDocumentComplete(Sink, "file url"))
    {
        ok(CountEvent(Sink, DISPID_NAVIGATECOMPLETE2) == 2, "NavigateComplete2 fired %d times, expected 2\n",
           CountEvent(Sink, DISPID_NAVIGATECOMPLETE2));
        CheckEventUrl(Sink, DISPID_NAVIGATECOMPLETE2, L"mshtml57-nav.html", "file url");
        CheckEventUrl(Sink, DISPID_DOCUMENTCOMPLETE, L"mshtml57-nav.html", "file url");
        VariantInit(&Location);
        hr = IWebBrowser2_get_LocationURL(Browser, &Location.bstrVal);
        ok(hr == S_OK && Location.bstrVal, "get_LocationURL returned %08lx\n", hr);
        if (Location.bstrVal)
        {
            SIZE_T Length = wcslen(Location.bstrVal), SuffixLength = wcslen(L"mshtml57-nav.html");
            ok(Length >= SuffixLength && !_wcsicmp(Location.bstrVal + Length - SuffixLength, L"mshtml57-nav.html"),
               "get_LocationURL gave \"%ls\"\n", Location.bstrVal);
        }
        VariantClear(&Location);
        CheckDocument(Browser, L"WebBrowser page", "file url");
    }
    DeleteFileW(Path);

    GetTempPathW(MAX_PATH, Path);
    StringCchCatW(Path, MAX_PATH, L"mshtml57-nav-target.html");
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFile(%ls) failed %lu\n", Path, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        WriteFile(File, TargetHtml, sizeof(TargetHtml) - 1, &Written, NULL);
        CloseHandle(File);
    }
    Size = ARRAYSIZE(FileUrl);
    hr = UrlCreateFromPathW(Path, FileUrl, &Size, 0);
    ok(hr == S_OK, "UrlCreateFromPath(target) returned %08lx\n", hr);
    {
        IDispatch *Dispatch = NULL;
        IHTMLDocument2 *Document = NULL;
        IHTMLWindow2 *PageWindow = NULL;
        CHAR Code[MAX_PATH + 64];
        CHAR FileUrlA[MAX_PATH];

        WideCharToMultiByte(CP_ACP, 0, FileUrl, -1, FileUrlA, sizeof(FileUrlA), NULL, NULL);
        snprintf(Code, sizeof(Code), "location.href = '%s'", FileUrlA);
        InterlockedExchange(&Sink->DocumentComplete, 0);
        hr = IWebBrowser2_get_Document(Browser, &Dispatch);
        ok(hr == S_OK && Dispatch, "page navigation: get_Document returned %08lx %p\n", hr, Dispatch);
        if (Dispatch && SUCCEEDED(IDispatch_QueryInterface(Dispatch, &IID_IHTMLDocument2, (VOID **)&Document)))
        {
            hr = IHTMLDocument2_get_parentWindow(Document, &PageWindow);
            ok(hr == S_OK && PageWindow, "page navigation: get_parentWindow returned %08lx %p\n", hr, PageWindow);
            if (PageWindow)
            {
                BSTR CodeBstr = SysAllocStringLen(NULL, (UINT)strlen(Code));
                BSTR Language = SysAllocString(L"javascript");
                if (CodeBstr)
                    MultiByteToWideChar(CP_ACP, 0, Code, -1, CodeBstr, (INT)strlen(Code) + 1);
                {
                    VARIANT Result;
                    VariantInit(&Result);
                    hr = IHTMLWindow2_execScript(PageWindow, CodeBstr, Language, &Result);
                    ok(hr == S_OK || hr == 0x80020101, "execScript(location.href = target) returned %08lx\n", hr);
                    VariantClear(&Result);
                }
                SysFreeString(CodeBstr);
                SysFreeString(Language);
                IHTMLWindow2_Release(PageWindow);
            }
            IHTMLDocument2_Release(Document);
        }
        if (Dispatch)
            IDispatch_Release(Dispatch);
    }
    {
        BOOL Reached = PumpUntil(&Sink->DocumentComplete);
        ok(Reached, "page navigation: DocumentComplete was not fired\n");
    }
    if (CountEvent(Sink, DISPID_DOCUMENTCOMPLETE) >= 3)
    {
        ok(CountEvent(Sink, DISPID_NAVIGATECOMPLETE2) == 3, "NavigateComplete2 fired %d times after the page navigation, expected 3\n",
           CountEvent(Sink, DISPID_NAVIGATECOMPLETE2));
        CheckEventUrl(Sink, DISPID_DOCUMENTCOMPLETE, L"mshtml57-nav-target.html", "page navigation");
        VariantInit(&Location);
        hr = IWebBrowser2_get_LocationURL(Browser, &Location.bstrVal);
        ok(hr == S_OK && Location.bstrVal, "get_LocationURL after the page navigation returned %08lx\n", hr);
        if (Location.bstrVal)
        {
            SIZE_T Length = wcslen(Location.bstrVal), SuffixLength = wcslen(L"mshtml57-nav-target.html");
            ok(Length >= SuffixLength && !_wcsicmp(Location.bstrVal + Length - SuffixLength, L"mshtml57-nav-target.html"),
               "get_LocationURL after the page navigation gave \"%ls\"\n", Location.bstrVal);
        }
        VariantClear(&Location);
        CheckDocument(Browser, L"target page", "page navigation");
    }
    DeleteFileW(Path);

    GetTempPathW(MAX_PATH, Path);
    StringCchCatW(Path, MAX_PATH, L"mshtml57-hlink.html");
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFile(%ls) failed %lu\n", Path, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        WriteFile(File, PageHtml, sizeof(PageHtml) - 1, &Written, NULL);
        CloseHandle(File);
    }
    Size = ARRAYSIZE(FileUrl);
    hr = UrlCreateFromPathW(Path, FileUrl, &Size, 0);
    ok(hr == S_OK, "UrlCreateFromPath(hlink) returned %08lx\n", hr);
    {
        IHlinkFrame *Frame = NULL;
        IHlink *Link = NULL;

        hr = IWebBrowser2_QueryInterface(Browser, &IID_IHlinkFrame, (VOID **)&Frame);
        ok(hr == S_OK && Frame, "QueryInterface(IHlinkFrame) returned %08lx %p\n", hr, Frame);
        hr = HlinkCreateFromString(FileUrl, NULL, NULL, NULL, 0, NULL, &IID_IHlink, (VOID **)&Link);
        ok(hr == S_OK && Link, "HlinkCreateFromString returned %08lx %p\n", hr, Link);
        if (Frame && Link)
        {
            InterlockedExchange(&Sink->DocumentComplete, 0);
            hr = IHlinkFrame_Navigate(Frame, 0, NULL, NULL, Link);
            ok(hr == S_OK, "IHlinkFrame::Navigate with no bind status callback returned %08lx\n", hr);
            if (hr == S_OK)
            {
                BOOL Reached = PumpUntil(&Sink->DocumentComplete);
                ok(Reached, "hlink navigation: DocumentComplete was not fired\n");
                CheckEventUrl(Sink, DISPID_DOCUMENTCOMPLETE, L"mshtml57-hlink.html", "hlink navigation");
                CheckDocument(Browser, L"WebBrowser page", "hlink navigation");
            }
        }
        if (Link)
            IHlink_Release(Link);
        if (Frame)
            IHlinkFrame_Release(Frame);
    }
    DeleteFileW(Path);

    hr = IWebBrowser2_QueryInterface(Browser, &IID_IConnectionPointContainer, (VOID **)&Container);
    hr = IConnectionPointContainer_FindConnectionPoint(Container, &DIID_DWebBrowserEvents2, &Point);
    hr = IConnectionPoint_Unadvise(Point, Cookie);
    ok(hr == S_OK, "Unadvise returned %08lx\n", hr);
    IConnectionPoint_Release(Point);
    IConnectionPointContainer_Release(Container);
    hr = IOleObject_Close(Object, OLECLOSE_NOSAVE);
    ok(hr == S_OK, "IOleObject::Close returned %08lx\n", hr);
    hr = IOleObject_SetClientSite(Object, NULL);
    ok(hr == S_OK, "IOleObject::SetClientSite(NULL) returned %08lx\n", hr);
    IOleObject_Release(Object);
    IWebBrowser2_Release(Browser);
    PumpMessages();
    ok(!FindWindowExW(Host, NULL, L"Shell Embedding", NULL), "a Shell Embedding window is left behind\n");
    ok(!FindWindowExW(Host, NULL, L"Internet Explorer_Server", NULL), "an Internet Explorer_Server window is left behind\n");
    HeapFree(GetProcessHeap(), 0, Sink);
    IOleClientSite_Release(&Site->IOleClientSite);
    if (Host)
        DestroyWindow(Host);
    CoUninitialize();
}
