/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Calls from page script and VBScript handlers pass a caller that answers SID_GetCaller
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

static const GUID CallerService = { 0x4717cc40, 0xbcb9, 0x11d0, { 0x93, 0x36, 0x00, 0xa0, 0xc9, 0x0d, 0xca, 0xa9 } };

static const CHAR CallerPage[] =
    "<html><head><title>caller</title></head><body onload=\"external.check()\"><p>x</p></body></html>";

/* the budget pages have the shape of the caller page, whose load is reported on Windows 11 too */
static const CHAR BudgetLoadPage[] =
    "<html><head><title>budget</title></head><body onload=\"external.check('load')\"></body></html>";

static const CHAR BudgetLoopPage[] =
    "<html><head><title>budget</title><script>external.check('a'); for(;;) {}</script>"
    "<script>external.check('b');</script></head><body></body></html>";

static LONG WantCalls = 1;

static const CHAR VbCallerPage[] =
    "<html><head><title>caller</title><script type=\"text/vbscript\">Dim x</script></head>"
    "<body onload=\"If true then external.check()\"><p>x</p></body></html>";

typedef struct
{
    IDispatchEx IDispatchEx;
    LONG Ref;
    volatile LONG Calls;
    BOOL HadCaller;
    HRESULT GetCallerStatus;
    BOOL CallerWasNull;
    BOOL CallerKeepsCount;
    WCHAR Text[64];
} CALLER_EXTERNAL;

typedef struct
{
    IOleClientSite IOleClientSite;
    IDocHostUIHandler IDocHostUIHandler;
    LONG Ref;
    IDispatch *External;
} CALLER_SITE;

static CALLER_EXTERNAL *ExternalOf(IDispatchEx *iface)
{
    return (CALLER_EXTERNAL *)((CHAR *)iface - offsetof(CALLER_EXTERNAL, IDispatchEx));
}

static HRESULT WINAPI ExQueryInterface(IDispatchEx *iface, REFIID Interface, VOID **Object)
{
    *Object = NULL;
    if (IsEqualGUID(Interface, &IID_IUnknown) || IsEqualGUID(Interface, &IID_IDispatch) || IsEqualGUID(Interface, &IID_IDispatchEx))
        *Object = iface;
    if (!*Object)
        return E_NOINTERFACE;
    IDispatchEx_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI ExAddRef(IDispatchEx *iface) { return InterlockedIncrement(&ExternalOf(iface)->Ref); }

static ULONG WINAPI ExRelease(IDispatchEx *iface)
{
    CALLER_EXTERNAL *This = ExternalOf(iface);
    LONG Ref = InterlockedDecrement(&This->Ref);
    if (!Ref)
        HeapFree(GetProcessHeap(), 0, This);
    return Ref;
}

static HRESULT WINAPI ExGetTypeInfoCount(IDispatchEx *iface, UINT *Count) { *Count = 0; return S_OK; }
static HRESULT WINAPI ExGetTypeInfo(IDispatchEx *iface, UINT Index, LCID Lcid, ITypeInfo **Info) { return E_NOTIMPL; }

static HRESULT WINAPI ExGetIDsOfNames(IDispatchEx *iface, REFIID Riid, LPOLESTR *Names, UINT Count, LCID Lcid, DISPID *Ids)
{
    UINT Index;
    for (Index = 0; Index < Count; Index++)
        Ids[Index] = wcscmp(Names[Index], L"check") ? DISPID_UNKNOWN : 1;
    return Count == 1 && Ids[0] == 1 ? S_OK : DISP_E_UNKNOWNNAME;
}

static HRESULT WINAPI ExInvoke(IDispatchEx *iface, DISPID Id, REFIID Riid, LCID Lcid, WORD Flags, DISPPARAMS *Parameters,
                               VARIANT *Result, EXCEPINFO *Error, UINT *Argument)
{
    return IDispatchEx_InvokeEx(iface, Id, Lcid, Flags, Parameters, Result, Error, NULL);
}

static HRESULT WINAPI ExGetDispID(IDispatchEx *iface, BSTR Name, DWORD Flags, DISPID *Id)
{
    *Id = wcscmp(Name, L"check") ? DISPID_UNKNOWN : 1;
    return *Id == 1 ? S_OK : DISP_E_UNKNOWNNAME;
}

static HRESULT WINAPI ExInvokeEx(IDispatchEx *iface, DISPID Id, LCID Lcid, WORD Flags, DISPPARAMS *Parameters,
                                 VARIANT *Result, EXCEPINFO *Error, IServiceProvider *Caller)
{
    CALLER_EXTERNAL *This = ExternalOf(iface);
    IServiceProvider *Parent = (IServiceProvider *)0x1;
    IUnknown *Same = NULL;
    ULONG Before;

    if (Result)
        VariantInit(Result);
    if (Id != 1 || !(Flags & DISPATCH_METHOD))
        return DISP_E_MEMBERNOTFOUND;
    This->HadCaller = Caller != NULL;
    if (Caller)
    {
        This->GetCallerStatus = IServiceProvider_QueryService(Caller, &CallerService, &IID_IServiceProvider, (VOID **)&Parent);
        This->CallerWasNull = Parent == NULL;
        if (Parent && Parent != (IServiceProvider *)0x1)
            IServiceProvider_Release(Parent);
        IServiceProvider_AddRef(Caller);
        Before = IServiceProvider_Release(Caller);
        if (SUCCEEDED(IServiceProvider_QueryInterface(Caller, &IID_IUnknown, (VOID **)&Same)))
        {
            This->CallerKeepsCount = IUnknown_AddRef(Same) == Before + 2;
            IUnknown_Release(Same);
            if (This->CallerKeepsCount)
                IUnknown_Release(Same);
        }
    }
    if (Parameters && Parameters->cArgs >= 1 && V_VT(&Parameters->rgvarg[0]) == VT_BSTR && V_BSTR(&Parameters->rgvarg[0]))
        lstrcpynW(This->Text, V_BSTR(&Parameters->rgvarg[0]), ARRAYSIZE(This->Text));
    InterlockedIncrement(&This->Calls);
    return S_OK;
}

static HRESULT WINAPI ExDeleteMemberByName(IDispatchEx *iface, BSTR Name, DWORD Flags) { return E_NOTIMPL; }
static HRESULT WINAPI ExDeleteMemberByDispID(IDispatchEx *iface, DISPID Id) { return E_NOTIMPL; }
static HRESULT WINAPI ExGetMemberProperties(IDispatchEx *iface, DISPID Id, DWORD Fetch, DWORD *Flags) { return E_NOTIMPL; }
static HRESULT WINAPI ExGetMemberName(IDispatchEx *iface, DISPID Id, BSTR *Name) { return E_NOTIMPL; }
static HRESULT WINAPI ExGetNextDispID(IDispatchEx *iface, DWORD Flags, DISPID Id, DISPID *Next) { return E_NOTIMPL; }
static HRESULT WINAPI ExGetNameSpaceParent(IDispatchEx *iface, IUnknown **Parent) { return E_NOTIMPL; }

static const IDispatchExVtbl CallerExternalVtbl =
{
    .QueryInterface = ExQueryInterface, .AddRef = ExAddRef, .Release = ExRelease,
    .GetTypeInfoCount = ExGetTypeInfoCount, .GetTypeInfo = ExGetTypeInfo, .GetIDsOfNames = ExGetIDsOfNames, .Invoke = ExInvoke,
    .GetDispID = ExGetDispID, .InvokeEx = ExInvokeEx, .DeleteMemberByName = ExDeleteMemberByName,
    .DeleteMemberByDispID = ExDeleteMemberByDispID, .GetMemberProperties = ExGetMemberProperties,
    .GetMemberName = ExGetMemberName, .GetNextDispID = ExGetNextDispID, .GetNameSpaceParent = ExGetNameSpaceParent
};

static HRESULT SiteQuery(CALLER_SITE *This, REFIID Interface, VOID **Object)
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

static ULONG SiteRelease(CALLER_SITE *This)
{
    LONG Ref = InterlockedDecrement(&This->Ref);
    if (!Ref)
        HeapFree(GetProcessHeap(), 0, This);
    return Ref;
}

#define CLIENT(iface) ((CALLER_SITE *)((CHAR *)(iface) - offsetof(CALLER_SITE, IOleClientSite)))
#define HANDLER(iface) ((CALLER_SITE *)((CHAR *)(iface) - offsetof(CALLER_SITE, IDocHostUIHandler)))

static HRESULT WINAPI ClientQueryInterface(IOleClientSite *iface, REFIID Interface, VOID **Object) { return SiteQuery(CLIENT(iface), Interface, Object); }
static ULONG WINAPI ClientAddRef(IOleClientSite *iface) { return InterlockedIncrement(&CLIENT(iface)->Ref); }
static ULONG WINAPI ClientRelease(IOleClientSite *iface) { return SiteRelease(CLIENT(iface)); }
static HRESULT WINAPI ClientSaveObject(IOleClientSite *iface) { return S_OK; }
static HRESULT WINAPI ClientGetMoniker(IOleClientSite *iface, DWORD Assign, DWORD Which, IMoniker **Moniker) { *Moniker = NULL; return E_NOTIMPL; }
static HRESULT WINAPI ClientGetContainer(IOleClientSite *iface, IOleContainer **Container) { *Container = NULL; return E_FAIL; }
static HRESULT WINAPI ClientShowObject(IOleClientSite *iface) { return S_OK; }
static HRESULT WINAPI ClientOnShowWindow(IOleClientSite *iface, BOOL Show) { return S_OK; }
static HRESULT WINAPI ClientRequestNewObjectLayout(IOleClientSite *iface) { return S_OK; }

static const IOleClientSiteVtbl CallerClientVtbl =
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
    CALLER_SITE *This = HANDLER(iface);
    *Dispatch = This->External;
    if (*Dispatch)
        IDispatch_AddRef(*Dispatch);
    return *Dispatch ? S_OK : E_NOTIMPL;
}

static HRESULT WINAPI HandlerTranslateUrl(IDocHostUIHandler *iface, DWORD Translate, LPWSTR In, LPWSTR *Out) { *Out = NULL; return S_FALSE; }
static HRESULT WINAPI HandlerFilterDataObject(IDocHostUIHandler *iface, IDataObject *In, IDataObject **Out) { *Out = NULL; return S_FALSE; }

static const IDocHostUIHandlerVtbl CallerHandlerVtbl =
{
    .QueryInterface = HandlerQueryInterface, .AddRef = HandlerAddRef, .Release = HandlerRelease,
    .ShowContextMenu = HandlerShowContextMenu, .GetHostInfo = HandlerGetHostInfo, .ShowUI = HandlerShowUI, .HideUI = HandlerHideUI,
    .UpdateUI = HandlerUpdateUI, .EnableModeless = HandlerEnableModeless, .OnDocWindowActivate = HandlerOnDocWindowActivate,
    .OnFrameWindowActivate = HandlerOnFrameWindowActivate, .ResizeBorder = HandlerResizeBorder,
    .TranslateAccelerator = HandlerTranslateAccelerator, .GetOptionKeyPath = HandlerGetOptionKeyPath,
    .GetDropTarget = HandlerGetDropTarget, .GetExternal = HandlerGetExternal, .TranslateUrl = HandlerTranslateUrl,
    .FilterDataObject = HandlerFilterDataObject
};

static VOID LoadCallerPage(IHTMLDocument2 *Document, const CHAR *Page)
{
    IPersistStreamInit *Persist = NULL;
    IStream *Stream = NULL;
    LARGE_INTEGER Zero;
    HRESULT hr;

    hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersistStreamInit, (VOID **)&Persist);
    ok(hr == S_OK, "QueryInterface(IPersistStreamInit) returned %08lx\n", hr);
    if (FAILED(hr))
        return;
    hr = CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    ok(hr == S_OK, "CreateStreamOnHGlobal returned %08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        IStream_Write(Stream, Page, (ULONG)strlen(Page), NULL);
        Zero.QuadPart = 0;
        IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
        hr = IPersistStreamInit_Load(Persist, Stream);
        ok(hr == S_OK, "IPersistStreamInit::Load returned %08lx\n", hr);
        IStream_Release(Stream);
    }
    IPersistStreamInit_Release(Persist);
}

static CALLER_EXTERNAL *RunCallerPage(const CHAR *Page)
{
    CALLER_EXTERNAL *External;
    CALLER_SITE *Site;
    IHTMLDocument2 *Document = NULL;
    IOleObject *Object = NULL;
    MSG Message;
    HRESULT hr;

    External = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*External));
    Site = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Site));
    ok(External && Site, "out of memory\n");
    if (!External || !Site)
        return NULL;
    External->IDispatchEx.lpVtbl = &CallerExternalVtbl;
    External->Ref = 1;
    External->GetCallerStatus = E_UNEXPECTED;
    Site->IOleClientSite.lpVtbl = &CallerClientVtbl;
    Site->IDocHostUIHandler.lpVtbl = &CallerHandlerVtbl;
    Site->Ref = 1;
    Site->External = (IDispatch *)&External->IDispatchEx;

    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (FAILED(hr))
    {
        SiteRelease(Site);
        IDispatchEx_Release(&External->IDispatchEx);
        return NULL;
    }
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IOleObject, (VOID **)&Object);
    ok(hr == S_OK, "QueryInterface(IOleObject) returned %08lx\n", hr);
    if (Object)
    {
        hr = IOleObject_SetClientSite(Object, &Site->IOleClientSite);
        ok(hr == S_OK, "IOleObject::SetClientSite returned %08lx\n", hr);
    }
    LoadCallerPage(Document, Page);
    while (External->Calls < WantCalls)
    {
        MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&Message);
            DispatchMessageW(&Message);
        }
    }
    if (Object)
    {
        IOleObject_SetClientSite(Object, NULL);
        IOleObject_Release(Object);
    }
    IHTMLDocument2_Release(Document);
    SiteRelease(Site);
    return External;
}

START_TEST(DocumentCaller)
{
    CALLER_EXTERNAL *External;

    CoInitialize(NULL);

    External = RunCallerPage(CallerPage);
    if (External)
    {
        ok(External->Calls == 1, "external.check was called %ld times, expected 1\n", External->Calls);
        ok(External->HadCaller, "InvokeEx got no caller service provider\n");
        ok(External->GetCallerStatus == S_OK, "QueryService(SID_GetCaller) returned %08lx\n", External->GetCallerStatus);
        ok(External->CallerWasNull, "QueryService(SID_GetCaller) returned a caller for a call from the page itself\n");
        ok(External->CallerKeepsCount, "QueryInterface on the caller does not count its reference\n");
        IDispatchEx_Release(&External->IDispatchEx);
    }

    External = RunCallerPage(VbCallerPage);
    if (External)
    {
        ok(External->Calls == 1, "external.check from a VBScript handler was called %ld times, expected 1\n", External->Calls);
        ok(External->HadCaller, "InvokeEx from a VBScript handler got no caller service provider\n");
        ok(External->GetCallerStatus == S_OK, "QueryService(SID_GetCaller) from a VBScript handler returned %08lx\n",
           External->GetCallerStatus);
        IDispatchEx_Release(&External->IDispatchEx);
    }

    /* Last: without a limit on the start-up the load of the first page never comes and the test hangs */
    SetEnvironmentVariableA("LNTWEB_SCRIPT_TICK_LIMIT", "100");
    External = RunCallerPage(BudgetLoadPage);
    if (External)
    {
        ok(External->Calls == 1, "onload under a small script budget was called %ld times, expected 1\n", External->Calls);
        ok(!wcscmp(External->Text, L"load"), "onload under a small script budget reported %ls\n", External->Text);
        IDispatchEx_Release(&External->IDispatchEx);
    }
    if (GetModuleHandleW(L"lntweb.dll"))
    {
        WantCalls = 2;
        External = RunCallerPage(BudgetLoopPage);
        WantCalls = 1;
        if (External)
        {
            ok(External->Calls == 2, "an endless script was not interrupted: %ld calls, expected 2\n", External->Calls);
            ok(!wcscmp(External->Text, L"b"), "the script after an interrupted one reported %ls\n", External->Text);
            IDispatchEx_Release(&External->IDispatchEx);
        }
    }
    SetEnvironmentVariableA("LNTWEB_SCRIPT_TICK_LIMIT", NULL);
    CoUninitialize();
}
