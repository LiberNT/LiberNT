/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A script that the host calls while a page's script is inside its object has the time limit of its
 *              own, and the outer script keeps its own start. In the first page a timer clicks an element whose
 *              click handler calls the object of the host (window.external); in the second the timer calls a method
 *              of the object that sets a handler object on an element (put_onclick) and clicks it. Each object runs a
 *              script past the limit of the ticks and then asks the event of the window, which must answer. Back in
 *              the page the script that called is interrupted when it goes on, so the loop after the call does not
 *              end. A second timer tells the test that the page went on.
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <dispex.h>
#include <mshtml.h>
#include <mshtmhst.h>

static const CHAR ExternalPage[] =
    "<html><head><title>start</title><script>\n"
    "function burn() { for (var i = 0; i < 200000; i++) {} }\n"
    "setTimeout(function () { document.getElementById('a').click(); }, 0);\n"
    "setTimeout(function () { external.done(); }, 0);\n"
    "</script></head><body><div id=\"a\" onclick=\"external.ask(); burn(); external.reached('first')\"></div></body></html>";

static const CHAR HandlerPage[] =
    "<html><head><title>start</title><script>\n"
    "function burn() { for (var i = 0; i < 200000; i++) {} }\n"
    "setTimeout(function () { external.fire(); burn(); external.reached('second'); }, 0);\n"
    "setTimeout(function () { external.done(); }, 0);\n"
    "</script></head><body><div id=\"b\"></div></body></html>";

static IHTMLDocument2 *g_Document;
static IDispatchEx *g_ClickHandler;
static HRESULT g_AskBurn = E_UNEXPECTED, g_AskEvent = E_UNEXPECTED, g_ClickBurn = E_UNEXPECTED, g_ClickEvent = E_UNEXPECTED;
static BOOL g_AskHadEvent, g_ClickHadEvent;

/* what the page's scripts and the objects of the test did */
static volatile LONG g_Asks, g_Dones, g_Clicks, g_ReachedFirst, g_ReachedSecond;

/* fire: the handler object of the test on the element b (put_onclick), then the click of the host */
static VOID SetHandlerAndClick(VOID)
{
    IHTMLDocument3 *Document3 = NULL;
    IHTMLElement *Element = NULL;
    VARIANT Handler;
    HRESULT hr;

    if (!g_Document || !g_ClickHandler || FAILED(IHTMLDocument2_QueryInterface(g_Document, &IID_IHTMLDocument3, (VOID **)&Document3)))
        return;
    hr = IHTMLDocument3_getElementById(Document3, L"b", &Element);
    ok(hr == S_OK && Element, "getElementById(b) returned %08lx %p\n", hr, Element);
    if (Element)
    {
        V_VT(&Handler) = VT_DISPATCH;
        V_DISPATCH(&Handler) = (IDispatch *)g_ClickHandler;
        hr = IHTMLElement_put_onclick(Element, Handler);
        ok(hr == S_OK, "put_onclick returned %08lx\n", hr);
        hr = IHTMLElement_click(Element);
        ok(hr == S_OK, "click returned %08lx\n", hr);
        IHTMLElement_Release(Element);
    }
    IHTMLDocument3_Release(Document3);
}

/* a script past the limit of the ticks (the limit ends it), then the event of the window */
static VOID BurnAndAsk(BOOL IsClick)
{
    IHTMLWindow2 *Window = NULL;
    IHTMLEventObj *Event = NULL;
    VARIANT Answer;
    HRESULT *Burn, *Asked;
    BOOL *Had;

    if (!g_Document || FAILED(IHTMLDocument2_get_parentWindow(g_Document, &Window)) || !Window)
        return;
    Burn = IsClick ? &g_ClickBurn : &g_AskBurn;
    Asked = IsClick ? &g_ClickEvent : &g_AskEvent;
    Had = IsClick ? &g_ClickHadEvent : &g_AskHadEvent;
    VariantInit(&Answer);
    *Burn = IHTMLWindow2_execScript(Window, L"for (;;) {}", L"jscript", &Answer);
    VariantClear(&Answer);
    *Asked = IHTMLWindow2_get_event(Window, &Event);
    *Had = Event != NULL;
    if (Event)
        IHTMLEventObj_Release(Event);
    IHTMLWindow2_Release(Window);
}

typedef struct
{
    IDispatchEx IDispatchEx;
    LONG Ref;
    BOOL IsClick;
} HOST_OBJECT;

typedef struct
{
    IOleClientSite IOleClientSite;
    IDocHostUIHandler IDocHostUIHandler;
    LONG Ref;
    IDispatch *External;
} HOST_SITE;

static HOST_OBJECT *ObjectOf(IDispatchEx *iface)
{
    return (HOST_OBJECT *)((CHAR *)iface - offsetof(HOST_OBJECT, IDispatchEx));
}

static HRESULT WINAPI ObjQueryInterface(IDispatchEx *iface, REFIID Interface, VOID **Object)
{
    *Object = NULL;
    if (IsEqualGUID(Interface, &IID_IUnknown) || IsEqualGUID(Interface, &IID_IDispatch) || IsEqualGUID(Interface, &IID_IDispatchEx))
        *Object = iface;
    if (!*Object)
        return E_NOINTERFACE;
    IDispatchEx_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI ObjAddRef(IDispatchEx *iface) { return InterlockedIncrement(&ObjectOf(iface)->Ref); }

static ULONG WINAPI ObjRelease(IDispatchEx *iface)
{
    HOST_OBJECT *This = ObjectOf(iface);
    LONG Ref = InterlockedDecrement(&This->Ref);

    if (!Ref)
        HeapFree(GetProcessHeap(), 0, This);
    return Ref;
}

static HRESULT WINAPI ObjGetTypeInfoCount(IDispatchEx *iface, UINT *Count) { *Count = 0; return S_OK; }
static HRESULT WINAPI ObjGetTypeInfo(IDispatchEx *iface, UINT Index, LCID Lcid, ITypeInfo **Info) { return E_NOTIMPL; }

static HRESULT WINAPI ObjGetIDsOfNames(IDispatchEx *iface, REFIID Riid, LPOLESTR *Names, UINT Count, LCID Lcid, DISPID *Ids)
{
    UINT Index;

    for (Index = 0; Index < Count; Index++)
        Ids[Index] = !wcscmp(Names[Index], L"ask") ? 1 : !wcscmp(Names[Index], L"done") ? 2
                   : !wcscmp(Names[Index], L"reached") ? 3 : !wcscmp(Names[Index], L"fire") ? 4 : DISPID_UNKNOWN;
    return Count == 1 && Ids[0] != DISPID_UNKNOWN ? S_OK : DISP_E_UNKNOWNNAME;
}

static HRESULT WINAPI ObjInvoke(IDispatchEx *iface, DISPID Id, REFIID Riid, LCID Lcid, WORD Flags, DISPPARAMS *Parameters,
                                VARIANT *Result, EXCEPINFO *Error, UINT *Argument)
{
    return IDispatchEx_InvokeEx(iface, Id, Lcid, Flags, Parameters, Result, Error, NULL);
}

static HRESULT WINAPI ObjGetDispID(IDispatchEx *iface, BSTR Name, DWORD Flags, DISPID *Id)
{
    *Id = !wcscmp(Name, L"ask") ? 1 : !wcscmp(Name, L"done") ? 2 : !wcscmp(Name, L"reached") ? 3
       : !wcscmp(Name, L"fire") ? 4 : DISPID_UNKNOWN;
    return *Id == DISPID_UNKNOWN ? DISP_E_UNKNOWNNAME : S_OK;
}

static HRESULT WINAPI ObjInvokeEx(IDispatchEx *iface, DISPID Id, LCID Lcid, WORD Flags, DISPPARAMS *Parameters,
                                  VARIANT *Result, EXCEPINFO *Error, IServiceProvider *Caller)
{
    HOST_OBJECT *This = ObjectOf(iface);

    if (Result)
        VariantInit(Result);
    if (!(Flags & (DISPATCH_METHOD | DISPATCH_PROPERTYGET)))
        return DISP_E_MEMBERNOTFOUND;
    if (This->IsClick)
    {
        /* the click handler that the test set with put_onclick */
        InterlockedIncrement(&g_Clicks);
        BurnAndAsk(TRUE);
        return S_OK;
    }
    if (Id == 1)
    {
        InterlockedIncrement(&g_Asks);
        BurnAndAsk(FALSE);
    }
    else if (Id == 2)
        InterlockedIncrement(&g_Dones);
    else if (Id == 3)
    {
        if (Parameters && Parameters->cArgs >= 1 && V_VT(&Parameters->rgvarg[0]) == VT_BSTR && V_BSTR(&Parameters->rgvarg[0]))
        {
            if (!wcscmp(V_BSTR(&Parameters->rgvarg[0]), L"first"))
                InterlockedIncrement(&g_ReachedFirst);
            else if (!wcscmp(V_BSTR(&Parameters->rgvarg[0]), L"second"))
                InterlockedIncrement(&g_ReachedSecond);
        }
    }
    else if (Id == 4)
        SetHandlerAndClick();
    else
        return DISP_E_MEMBERNOTFOUND;
    return S_OK;
}

static HRESULT WINAPI ObjDeleteMemberByName(IDispatchEx *iface, BSTR Name, DWORD Flags) { return E_NOTIMPL; }
static HRESULT WINAPI ObjDeleteMemberByDispID(IDispatchEx *iface, DISPID Id) { return E_NOTIMPL; }
static HRESULT WINAPI ObjGetMemberProperties(IDispatchEx *iface, DISPID Id, DWORD Fetch, DWORD *Flags) { return E_NOTIMPL; }
static HRESULT WINAPI ObjGetMemberName(IDispatchEx *iface, DISPID Id, BSTR *Name) { return E_NOTIMPL; }
static HRESULT WINAPI ObjGetNextDispID(IDispatchEx *iface, DWORD Flags, DISPID Id, DISPID *Next) { return E_NOTIMPL; }
static HRESULT WINAPI ObjGetNameSpaceParent(IDispatchEx *iface, IUnknown **Parent) { return E_NOTIMPL; }

static const IDispatchExVtbl HostObjectVtbl =
{
    .QueryInterface = ObjQueryInterface, .AddRef = ObjAddRef, .Release = ObjRelease,
    .GetTypeInfoCount = ObjGetTypeInfoCount, .GetTypeInfo = ObjGetTypeInfo, .GetIDsOfNames = ObjGetIDsOfNames, .Invoke = ObjInvoke,
    .GetDispID = ObjGetDispID, .InvokeEx = ObjInvokeEx, .DeleteMemberByName = ObjDeleteMemberByName,
    .DeleteMemberByDispID = ObjDeleteMemberByDispID, .GetMemberProperties = ObjGetMemberProperties,
    .GetMemberName = ObjGetMemberName, .GetNextDispID = ObjGetNextDispID, .GetNameSpaceParent = ObjGetNameSpaceParent
};

static HOST_OBJECT *NewObject(BOOL IsClick)
{
    HOST_OBJECT *Object = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Object));

    if (!Object)
        return NULL;
    Object->IDispatchEx.lpVtbl = &HostObjectVtbl;
    Object->Ref = 1;
    Object->IsClick = IsClick;
    return Object;
}

static HRESULT SiteQuery(HOST_SITE *This, REFIID Interface, VOID **Object)
{
    *Object = NULL;
    if (IsEqualGUID(Interface, &IID_IUnknown) || IsEqualGUID(Interface, &IID_IOleClientSite))
        *Object = &This->IOleClientSite;
    else if (IsEqualGUID(Interface, &IID_IDocHostUIHandler))
        *Object = &This->IDocHostUIHandler;
    if (!*Object)
        return E_NOINTERFACE;
    InterlockedIncrement(&This->Ref);
    return S_OK;
}

static ULONG SiteRelease(HOST_SITE *This)
{
    LONG Ref = InterlockedDecrement(&This->Ref);

    if (!Ref)
        HeapFree(GetProcessHeap(), 0, This);
    return Ref;
}

#define CLIENT(iface) ((HOST_SITE *)((CHAR *)iface - offsetof(HOST_SITE, IOleClientSite)))
#define HANDLER(iface) ((HOST_SITE *)((CHAR *)iface - offsetof(HOST_SITE, IDocHostUIHandler)))

static HRESULT WINAPI ClientQueryInterface(IOleClientSite *iface, REFIID Interface, VOID **Object) { return SiteQuery(CLIENT(iface), Interface, Object); }
static ULONG WINAPI ClientAddRef(IOleClientSite *iface) { return InterlockedIncrement(&CLIENT(iface)->Ref); }
static ULONG WINAPI ClientRelease(IOleClientSite *iface) { return SiteRelease(CLIENT(iface)); }
static HRESULT WINAPI ClientSaveObject(IOleClientSite *iface) { return S_OK; }
static HRESULT WINAPI ClientGetMoniker(IOleClientSite *iface, DWORD Assign, DWORD Which, IMoniker **Moniker) { *Moniker = NULL; return E_NOTIMPL; }
static HRESULT WINAPI ClientGetContainer(IOleClientSite *iface, IOleContainer **Container) { *Container = NULL; return E_FAIL; }
static HRESULT WINAPI ClientShowObject(IOleClientSite *iface) { return S_OK; }
static HRESULT WINAPI ClientOnShowWindow(IOleClientSite *iface, BOOL Show) { return S_OK; }
static HRESULT WINAPI ClientRequestNewObjectLayout(IOleClientSite *iface) { return S_OK; }

static const IOleClientSiteVtbl HostClientVtbl =
{
    .QueryInterface = ClientQueryInterface, .AddRef = ClientAddRef, .Release = ClientRelease, .SaveObject = ClientSaveObject,
    .GetMoniker = ClientGetMoniker, .GetContainer = ClientGetContainer, .ShowObject = ClientShowObject,
    .OnShowWindow = ClientOnShowWindow, .RequestNewObjectLayout = ClientRequestNewObjectLayout
};

static HRESULT WINAPI HandlerQueryInterface(IDocHostUIHandler *iface, REFIID Interface, VOID **Object) { return SiteQuery(HANDLER(iface), Interface, Object); }
static ULONG WINAPI HandlerAddRef(IDocHostUIHandler *iface) { return InterlockedIncrement(&HANDLER(iface)->Ref); }
static ULONG WINAPI HandlerRelease(IDocHostUIHandler *iface) { return SiteRelease(HANDLER(iface)); }
static HRESULT WINAPI HandlerShowContextMenu(IDocHostUIHandler *iface, DWORD Id, POINT *Point, IUnknown *Reserved, IDispatch *Dispatch) { return S_FALSE; }
static HRESULT WINAPI HandlerGetHostInfo(IDocHostUIHandler *iface, DOCHOSTUIINFO *Info) { return E_NOTIMPL; }
static HRESULT WINAPI HandlerShowUI(IDocHostUIHandler *iface, DWORD Id, IOleInPlaceActiveObject *Active, IOleCommandTarget *Target,
                                    IOleInPlaceFrame *Frame, IOleInPlaceUIWindow *Window) { return S_OK; }
static HRESULT WINAPI HandlerHideUI(IDocHostUIHandler *iface) { return S_OK; }
static HRESULT WINAPI HandlerUpdateUI(IDocHostUIHandler *iface) { return S_OK; }
static HRESULT WINAPI HandlerEnableModeless(IDocHostUIHandler *iface, BOOL Enable) { return S_OK; }
static HRESULT WINAPI HandlerOnDocWindowActivate(IDocHostUIHandler *iface, BOOL Activate) { return S_OK; }
static HRESULT WINAPI HandlerOnFrameWindowActivate(IDocHostUIHandler *iface, BOOL Activate) { return S_OK; }
static HRESULT WINAPI HandlerResizeBorder(IDocHostUIHandler *iface, LPCRECT Border, IOleInPlaceUIWindow *Window, BOOL Frame) { return S_OK; }
static HRESULT WINAPI HandlerTranslateAccelerator(IDocHostUIHandler *iface, LPMSG Message, const GUID *Group, DWORD Id) { return S_FALSE; }
static HRESULT WINAPI HandlerGetOptionKeyPath(IDocHostUIHandler *iface, LPOLESTR *Key, DWORD Reserved) { *Key = NULL; return S_OK; }
static HRESULT WINAPI HandlerGetDropTarget(IDocHostUIHandler *iface, IDropTarget *Drop, IDropTarget **Result) { *Result = NULL; return E_NOTIMPL; }

static HRESULT WINAPI HandlerGetExternal(IDocHostUIHandler *iface, IDispatch **Dispatch)
{
    HOST_SITE *This = HANDLER(iface);

    *Dispatch = This->External;
    if (*Dispatch)
        IDispatch_AddRef(*Dispatch);
    return *Dispatch ? S_OK : E_NOTIMPL;
}

static HRESULT WINAPI HandlerTranslateUrl(IDocHostUIHandler *iface, DWORD Translate, LPWSTR In, LPWSTR *Out) { *Out = NULL; return S_FALSE; }
static HRESULT WINAPI HandlerFilterDataObject(IDocHostUIHandler *iface, IDataObject *In, IDataObject **Out) { *Out = NULL; return S_FALSE; }

static const IDocHostUIHandlerVtbl HostHandlerVtbl =
{
    .QueryInterface = HandlerQueryInterface, .AddRef = HandlerAddRef, .Release = HandlerRelease,
    .ShowContextMenu = HandlerShowContextMenu, .GetHostInfo = HandlerGetHostInfo, .ShowUI = HandlerShowUI, .HideUI = HandlerHideUI,
    .UpdateUI = HandlerUpdateUI, .EnableModeless = HandlerEnableModeless, .OnDocWindowActivate = HandlerOnDocWindowActivate,
    .OnFrameWindowActivate = HandlerOnFrameWindowActivate, .ResizeBorder = HandlerResizeBorder,
    .TranslateAccelerator = HandlerTranslateAccelerator, .GetOptionKeyPath = HandlerGetOptionKeyPath,
    .GetDropTarget = HandlerGetDropTarget, .GetExternal = HandlerGetExternal, .TranslateUrl = HandlerTranslateUrl,
    .FilterDataObject = HandlerFilterDataObject
};

/* Click, when given, is the handler that external.fire sets on the element b */
static VOID RunPage(const CHAR *Page, HOST_OBJECT *Click)
{
    HOST_SITE *Site;
    HOST_OBJECT *External;
    IHTMLDocument2 *Document = NULL;
    IOleObject *Object = NULL;
    IPersistStreamInit *Persist = NULL;
    IStream *Stream = NULL;
    LARGE_INTEGER Zero;
    MSG Message;
    LONG Dones;
    HRESULT hr;

    External = NewObject(FALSE);
    Site = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Site));
    ok(External && Site, "out of memory\n");
    if (!External || !Site)
        return;
    Site->IOleClientSite.lpVtbl = &HostClientVtbl;
    Site->IDocHostUIHandler.lpVtbl = &HostHandlerVtbl;
    Site->Ref = 1;
    Site->External = (IDispatch *)&External->IDispatchEx;

    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (!Document)
        goto Done;
    g_Document = Document;
    g_ClickHandler = Click ? &Click->IDispatchEx : NULL;
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IOleObject, (VOID **)&Object);
    ok(hr == S_OK, "QueryInterface(IOleObject) returned %08lx\n", hr);
    if (Object)
    {
        hr = IOleObject_SetClientSite(Object, &Site->IOleClientSite);
        ok(hr == S_OK, "IOleObject::SetClientSite returned %08lx\n", hr);
    }
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersistStreamInit, (VOID **)&Persist);
    ok(hr == S_OK, "QueryInterface(IPersistStreamInit) returned %08lx\n", hr);
    hr = CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    ok(hr == S_OK, "CreateStreamOnHGlobal returned %08lx\n", hr);
    Dones = g_Dones;
    if (Persist && Stream)
    {
        IStream_Write(Stream, Page, (ULONG)strlen(Page), NULL);
        Zero.QuadPart = 0;
        IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
        hr = IPersistStreamInit_Load(Persist, Stream);
        ok(hr == S_OK, "IPersistStreamInit::Load returned %08lx\n", hr);
    }

    /* the second timer fires after the first one's task: when its call came, the page went on */
    while (g_Dones == Dones)
    {
        MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&Message);
            DispatchMessageW(&Message);
        }
    }

Done:
    g_ClickHandler = NULL;
    g_Document = NULL;
    if (Stream)
        IStream_Release(Stream);
    if (Persist)
        IPersistStreamInit_Release(Persist);
    if (Object)
    {
        IOleObject_SetClientSite(Object, NULL);
        IOleObject_Release(Object);
    }
    if (Document)
        IHTMLDocument2_Release(Document);
    SiteRelease(Site);
    IDispatchEx_Release(&External->IDispatchEx);
}

START_TEST(NestedScriptTurn)
{
    HOST_OBJECT *Click;

    CoInitialize(NULL);
    /* read when the engine of the document is made */
    SetEnvironmentVariableA("LNTWEB_SCRIPT_TICK_LIMIT", "2000");

    /* the object of the host through window.external, called by the click handler of the page */
    RunPage(ExternalPage, NULL);
    ok(g_Asks == 1, "external.ask was called %ld times, expected 1\n", g_Asks);
    ok(g_AskBurn != E_UNEXPECTED, "the script was not run from the object of the host\n");
    trace("the script past the limit, from external.ask: %08lx\n", g_AskBurn);
    /* the nested entry has the limit of its own: the clock is past the limit of the outer script, and it answers */
    ok(g_AskEvent == S_OK && g_AskHadEvent, "get_event of the window inside the page's script returned %08lx, event %p\n",
       g_AskEvent, g_AskHadEvent ? (VOID *)1 : NULL);
    /* the outer script keeps its own start: it is interrupted when it goes on after the call */
    ok(g_ReachedFirst == 0, "the page's script got through the loop after external.ask: %ld calls of reached, expected 0\n",
       g_ReachedFirst);

    /* the handler object that the host sets on an element with put_onclick, called by the click of the host */
    Click = NewObject(TRUE);
    if (Click)
    {
        RunPage(HandlerPage, Click);
        ok(g_Clicks == 1, "the click handler of the test was called %ld times, expected 1\n", g_Clicks);
        ok(g_ClickBurn != E_UNEXPECTED, "the script was not run from the click handler of the test\n");
        trace("the script past the limit, from the click handler: %08lx\n", g_ClickBurn);
        ok(g_ClickEvent == S_OK && g_ClickHadEvent, "get_event of the window inside the click handler returned %08lx, event %p\n",
           g_ClickEvent, g_ClickHadEvent ? (VOID *)1 : NULL);
        ok(g_ReachedSecond == 0, "the page's script got through the loop after the click: %ld calls of reached, expected 0\n",
           g_ReachedSecond);
        IDispatchEx_Release(&Click->IDispatchEx);
    }

    SetEnvironmentVariableA("LNTWEB_SCRIPT_TICK_LIMIT", NULL);
    CoUninitialize();
}
