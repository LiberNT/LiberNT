/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     CLSID_HTMLDocument OLE members: monikers, data transfer, verbs, palettes, undo, help mode, drop target,
 *              mnemonics, frozen events, saving, browse contexts, view state, frozen drawing, natural extent,
 *              IDispatchEx enumeration, put_URL, the navigation bind callback, aggregation and refresh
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
#include <shlobj.h>
#include <shlwapi.h>
#include <mshtml.h>
#include <mshtmdid.h>
#include <mshtmhst.h>
#include <perhist.h>
#include <urlmon.h>
#include <strsafe.h>

static const CHAR Page[] =
    "<html><head><title>ole</title></head><body><b id=e>text</b><a id=k accesskey=k href=\"#\" "
    "onclick=\"document.title='mnemonic'; return false\">key</a></body></html>";
static const CHAR LongPage[] =
    "<html><head><title>long</title></head><body><div style=\"width:200px;height:3000px\">tall</div></body></html>";
static const CHAR DropPage[] = "<html><head><title>dropped</title></head><body>dropped</body></html>";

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

static IStream *TextStream(const CHAR *Text)
{
    IStream *Stream = NULL;
    LARGE_INTEGER Zero = { { 0 } };

    if (FAILED(CreateStreamOnHGlobal(NULL, TRUE, &Stream)))
        return NULL;
    IStream_Write(Stream, Text, (ULONG)strlen(Text), NULL);
    IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
    return Stream;
}

static VOID LoadText(IHTMLDocument2 *Document, const CHAR *Text)
{
    IPersistStreamInit *Persist = NULL;
    IStream *Stream = TextStream(Text);
    HRESULT hr;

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

static VOID CheckBodyText(IHTMLDocument2 *Document, LPCWSTR Expected, PCSTR What)
{
    IHTMLElement *Body = NULL;
    BSTR Text = NULL;
    HRESULT hr;

    hr = IHTMLDocument2_get_body(Document, &Body);
    ok(hr == S_OK && Body, "%s: get_body returned %08lx %p\n", What, hr, Body);
    if (!Body)
        return;
    hr = IHTMLElement_get_innerText(Body, &Text);
    ok(hr == S_OK && Text && !wcscmp(Text, Expected), "%s: body innerText %08lx \"%ls\", expected \"%ls\"\n", What, hr,
       Text ? Text : L"(null)", Expected);
    SysFreeString(Text);
    IHTMLElement_Release(Body);
}

static BOOL TempFile(WCHAR *Path, LPCWSTR Name, const CHAR *Content)
{
    HANDLE File;
    DWORD Written;

    GetTempPathW(MAX_PATH, Path);
    StringCchCatW(Path, MAX_PATH, Name);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    if (Content)
        WriteFile(File, Content, (DWORD)strlen(Content), &Written, NULL);
    CloseHandle(File);
    return TRUE;
}

static IMoniker *UrlMoniker(LPCWSTR Path)
{
    WCHAR Url[MAX_PATH + 16];
    DWORD Size = ARRAYSIZE(Url);
    IMoniker *Moniker = NULL;

    if (FAILED(UrlCreateFromPathW(Path, Url, &Size, 0)) || FAILED(CreateURLMoniker(NULL, Url, &Moniker)))
        return NULL;
    return Moniker;
}

static CHAR *ReadWholeFile(LPCWSTR Path)
{
    HANDLE File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    DWORD Size, Read = 0;
    CHAR *Data;

    if (File == INVALID_HANDLE_VALUE)
        return NULL;
    Size = GetFileSize(File, NULL);
    Data = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size + 1);
    if (Data)
        ReadFile(File, Data, Size, &Read, NULL);
    CloseHandle(File);
    return Data;
}

/* ---------------- a container: client site, in-place site, hyperlink frame, control site ---------------- */

typedef struct
{
    IOleClientSite IOleClientSite;
    IOleInPlaceSite IOleInPlaceSite;
    IServiceProvider IServiceProvider;
    IHlinkFrame IHlinkFrame;
    IOleControlSite IOleControlSite;
    IAdviseSink IAdviseSink;
    IDispatch IDispatch;
    HWND Window;
    IMoniker *SiteMoniker;
    LONG SiteMonikerCalls;
    LONG ShowWindowTrue;
    LONG ShowWindowFalse;
    LONG ControlInfoChanged;
    LONG Renamed;
    IMoniker *RenamedTo;
    LONG Navigations;
    WCHAR NavigatedTo[256];
    HRESULT Priority;
    LONG PriorityValue;
    LONG Events;
    LONG NoFrame;
    LONG AsBrowser;
    LONG WithInPlaceFrame;
    IWebBrowser2 WebBrowser2;
} HOST;

static HOST g_Host;

/* the IWebBrowser2 the site can answer (defined with the unload order test below) */
static const IWebBrowser2Vtbl BrowserVtbl;

static HRESULT HostQuery(REFIID Iid, VOID **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IOleClientSite))
        *Object = &g_Host.IOleClientSite;
    else if (IsEqualIID(Iid, &IID_IOleWindow) || IsEqualIID(Iid, &IID_IOleInPlaceSite))
        *Object = &g_Host.IOleInPlaceSite;
    else if (IsEqualIID(Iid, &IID_IServiceProvider))
        *Object = &g_Host.IServiceProvider;
    else if (IsEqualIID(Iid, &IID_IOleControlSite))
        *Object = &g_Host.IOleControlSite;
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
static HRESULT WINAPI ClientGetMoniker(IOleClientSite *iface, DWORD Assign, DWORD Which, IMoniker **Moniker)
{
    g_Host.SiteMonikerCalls++;
    *Moniker = g_Host.SiteMoniker;
    if (!*Moniker)
        return E_FAIL;
    IMoniker_AddRef(*Moniker);
    return S_OK;
}
static HRESULT WINAPI ClientGetContainer(IOleClientSite *iface, IOleContainer **Container) { *Container = NULL; return E_NOINTERFACE; }
static HRESULT WINAPI ClientShowObject(IOleClientSite *iface) { return S_OK; }
static HRESULT WINAPI ClientOnShowWindow(IOleClientSite *iface, BOOL Show)
{
    if (Show)
        g_Host.ShowWindowTrue++;
    else
        g_Host.ShowWindowFalse++;
    return S_OK;
}
static HRESULT WINAPI ClientRequestNewObjectLayout(IOleClientSite *iface) { return E_NOTIMPL; }

static const IOleClientSiteVtbl ClientVtbl = {
    ClientQI, ClientAddRef, ClientRelease, ClientSaveObject, ClientGetMoniker, ClientGetContainer, ClientShowObject,
    ClientOnShowWindow, ClientRequestNewObjectLayout
};

static HRESULT WINAPI InPlaceQI(IOleInPlaceSite *iface, REFIID Iid, VOID **Object) { return HostQuery(Iid, Object); }
static ULONG WINAPI InPlaceAddRef(IOleInPlaceSite *iface) { return 2; }
static ULONG WINAPI InPlaceRelease(IOleInPlaceSite *iface) { return 1; }
static HRESULT WINAPI InPlaceGetWindow(IOleInPlaceSite *iface, HWND *Window) { *Window = g_Host.Window; return S_OK; }
static HRESULT WINAPI InPlaceHelp(IOleInPlaceSite *iface, BOOL Enter) { return S_OK; }
static HRESULT WINAPI InPlaceCanActivate(IOleInPlaceSite *iface) { return S_OK; }
static HRESULT WINAPI InPlaceOnActivate(IOleInPlaceSite *iface) { return S_OK; }
static HRESULT WINAPI InPlaceOnUIActivate(IOleInPlaceSite *iface) { return S_OK; }

static HRESULT WINAPI InPlaceFrameQI(IOleInPlaceFrame *iface, REFIID Iid, VOID **Object)
{
    BOOL Known = IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IOleWindow) || IsEqualIID(Iid, &IID_IOleInPlaceUIWindow) ||
                 IsEqualIID(Iid, &IID_IOleInPlaceFrame);

    *Object = Known ? iface : NULL;
    return Known ? S_OK : E_NOINTERFACE;
}
static ULONG WINAPI InPlaceFrameAddRef(IOleInPlaceFrame *iface) { return 2; }
static ULONG WINAPI InPlaceFrameRelease(IOleInPlaceFrame *iface) { return 1; }
static HRESULT WINAPI InPlaceFrameGetWindow(IOleInPlaceFrame *iface, HWND *Window) { *Window = g_Host.Window; return S_OK; }
static HRESULT WINAPI InPlaceFrameHelp(IOleInPlaceFrame *iface, BOOL Enter) { return S_OK; }
static HRESULT WINAPI InPlaceFrameGetBorder(IOleInPlaceFrame *iface, LPRECT Border) { return INPLACE_E_NOTOOLSPACE; }
static HRESULT WINAPI InPlaceFrameRequestBorder(IOleInPlaceFrame *iface, LPCBORDERWIDTHS Widths) { return INPLACE_E_NOTOOLSPACE; }
static HRESULT WINAPI InPlaceFrameSetBorder(IOleInPlaceFrame *iface, LPCBORDERWIDTHS Widths) { return S_OK; }
static HRESULT WINAPI InPlaceFrameSetActive(IOleInPlaceFrame *iface, IOleInPlaceActiveObject *Active, LPCOLESTR Name) { return S_OK; }
static HRESULT WINAPI InPlaceFrameInsertMenus(IOleInPlaceFrame *iface, HMENU Menu, LPOLEMENUGROUPWIDTHS Widths) { return E_NOTIMPL; }
static HRESULT WINAPI InPlaceFrameSetMenu(IOleInPlaceFrame *iface, HMENU Menu, HOLEMENU OleMenu, HWND Active) { return S_OK; }
static HRESULT WINAPI InPlaceFrameRemoveMenus(IOleInPlaceFrame *iface, HMENU Menu) { return S_OK; }
static HRESULT WINAPI InPlaceFrameStatus(IOleInPlaceFrame *iface, LPCOLESTR Text) { return S_OK; }
static HRESULT WINAPI InPlaceFrameModeless(IOleInPlaceFrame *iface, BOOL Enable) { return S_OK; }
static HRESULT WINAPI InPlaceFrameAccelerator(IOleInPlaceFrame *iface, LPMSG Message, WORD Id) { return S_FALSE; }

static const IOleInPlaceFrameVtbl InPlaceFrameVtbl = {
    InPlaceFrameQI, InPlaceFrameAddRef, InPlaceFrameRelease, InPlaceFrameGetWindow, InPlaceFrameHelp, InPlaceFrameGetBorder,
    InPlaceFrameRequestBorder, InPlaceFrameSetBorder, InPlaceFrameSetActive, InPlaceFrameInsertMenus, InPlaceFrameSetMenu,
    InPlaceFrameRemoveMenus, InPlaceFrameStatus, InPlaceFrameModeless, InPlaceFrameAccelerator
};
static IOleInPlaceFrame g_InPlaceFrame = { &InPlaceFrameVtbl };

static HRESULT WINAPI InPlaceWindowContext(IOleInPlaceSite *iface, IOleInPlaceFrame **Frame, IOleInPlaceUIWindow **Window,
                                           LPRECT Position, LPRECT Clip, LPOLEINPLACEFRAMEINFO Info)
{
    *Frame = g_Host.WithInPlaceFrame ? &g_InPlaceFrame : NULL;
    if (Info && g_Host.WithInPlaceFrame)
        Info->hwndFrame = g_Host.Window;
    *Window = NULL;
    SetRect(Position, 0, 0, 400, 300);
    SetRect(Clip, 0, 0, 400, 300);
    return S_OK;
}
static HRESULT WINAPI InPlaceScroll(IOleInPlaceSite *iface, SIZE Extent) { return S_OK; }
static HRESULT WINAPI InPlaceOnUIDeactivate(IOleInPlaceSite *iface, BOOL Undoable) { return S_OK; }
static HRESULT WINAPI InPlaceOnDeactivate(IOleInPlaceSite *iface) { return S_OK; }
static HRESULT WINAPI InPlaceDiscardUndo(IOleInPlaceSite *iface) { return S_OK; }
static HRESULT WINAPI InPlaceDeactivateAndUndo(IOleInPlaceSite *iface) { return S_OK; }
static HRESULT WINAPI InPlaceOnPosRectChange(IOleInPlaceSite *iface, LPCRECT Rect) { return S_OK; }

static const IOleInPlaceSiteVtbl InPlaceVtbl = {
    InPlaceQI, InPlaceAddRef, InPlaceRelease, InPlaceGetWindow, InPlaceHelp, InPlaceCanActivate, InPlaceOnActivate,
    InPlaceOnUIActivate, InPlaceWindowContext, InPlaceScroll, InPlaceOnUIDeactivate, InPlaceOnDeactivate,
    InPlaceDiscardUndo, InPlaceDeactivateAndUndo, InPlaceOnPosRectChange
};

static HRESULT WINAPI ServiceQI(IServiceProvider *iface, REFIID Iid, VOID **Object) { return HostQuery(Iid, Object); }
static ULONG WINAPI ServiceAddRef(IServiceProvider *iface) { return 2; }
static ULONG WINAPI ServiceRelease(IServiceProvider *iface) { return 1; }
static HRESULT WINAPI ServiceQueryService(IServiceProvider *iface, REFGUID Service, REFIID Iid, VOID **Object)
{
    *Object = NULL;
    if (g_Host.NoFrame)
        return E_NOINTERFACE;
    if (g_Host.AsBrowser && IsEqualGUID(Service, &IID_IWebBrowserApp))
    {
        *Object = &g_Host.WebBrowser2;
        return S_OK;
    }
    if (IsEqualGUID(Service, &IID_IHlinkFrame) && IsEqualIID(Iid, &IID_IHlinkFrame))
    {
        *Object = &g_Host.IHlinkFrame;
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

    g_Host.Navigations++;
    if (Link && SUCCEEDED(IHlink_GetMonikerReference(Link, HLINKGETREF_DEFAULT, &Moniker, NULL)) && Moniker)
    {
        if (SUCCEEDED(IMoniker_GetDisplayName(Moniker, NULL, NULL, &Name)))
        {
            StringCchCopyW(g_Host.NavigatedTo, ARRAYSIZE(g_Host.NavigatedTo), Name);
            CoTaskMemFree(Name);
        }
        IMoniker_Release(Moniker);
    }
    if (Callback)
    {
        g_Host.PriorityValue = -100;
        g_Host.Priority = IBindStatusCallback_GetPriority(Callback, &g_Host.PriorityValue);
    }
    return S_OK;
}
static HRESULT WINAPI FrameOnNavigate(IHlinkFrame *iface, DWORD Flags, IMoniker *Target, LPCWSTR Location, LPCWSTR Name, DWORD Reserved) { return S_OK; }
static HRESULT WINAPI FrameUpdateHlink(IHlinkFrame *iface, ULONG Id, IMoniker *Target, LPCWSTR Location, LPCWSTR Name) { return S_OK; }

static const IHlinkFrameVtbl FrameVtbl = {
    FrameQI, FrameAddRef, FrameRelease, FrameSetBrowseContext, FrameGetBrowseContext, FrameNavigate, FrameOnNavigate,
    FrameUpdateHlink
};

static HRESULT WINAPI ControlSiteQI(IOleControlSite *iface, REFIID Iid, VOID **Object) { return HostQuery(Iid, Object); }
static ULONG WINAPI ControlSiteAddRef(IOleControlSite *iface) { return 2; }
static ULONG WINAPI ControlSiteRelease(IOleControlSite *iface) { return 1; }
static HRESULT WINAPI ControlSiteOnControlInfoChanged(IOleControlSite *iface) { g_Host.ControlInfoChanged++; return S_OK; }
static HRESULT WINAPI ControlSiteLockInPlaceActive(IOleControlSite *iface, BOOL Lock) { return S_OK; }
static HRESULT WINAPI ControlSiteGetExtendedControl(IOleControlSite *iface, IDispatch **Dispatch) { *Dispatch = NULL; return E_NOTIMPL; }
static HRESULT WINAPI ControlSiteTransformCoords(IOleControlSite *iface, POINTL *Himetric, POINTF *Container, DWORD Flags) { return E_NOTIMPL; }
static HRESULT WINAPI ControlSiteTranslateAccelerator(IOleControlSite *iface, MSG *Message, DWORD Modifiers) { return S_FALSE; }
static HRESULT WINAPI ControlSiteOnFocus(IOleControlSite *iface, BOOL Focus) { return S_OK; }
static HRESULT WINAPI ControlSiteShowPropertyFrame(IOleControlSite *iface) { return E_NOTIMPL; }

static const IOleControlSiteVtbl ControlSiteVtbl = {
    ControlSiteQI, ControlSiteAddRef, ControlSiteRelease, ControlSiteOnControlInfoChanged, ControlSiteLockInPlaceActive,
    ControlSiteGetExtendedControl, ControlSiteTransformCoords, ControlSiteTranslateAccelerator, ControlSiteOnFocus,
    ControlSiteShowPropertyFrame
};

static HRESULT WINAPI AdviseQI(IAdviseSink *iface, REFIID Iid, VOID **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IAdviseSink))
    {
        *Object = iface;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI AdviseAddRef(IAdviseSink *iface) { return 2; }
static ULONG WINAPI AdviseRelease(IAdviseSink *iface) { return 1; }
static void WINAPI AdviseOnDataChange(IAdviseSink *iface, FORMATETC *Format, STGMEDIUM *Medium) {}
static void WINAPI AdviseOnViewChange(IAdviseSink *iface, DWORD Aspect, LONG Index) {}
static void WINAPI AdviseOnRename(IAdviseSink *iface, IMoniker *Moniker)
{
    g_Host.Renamed++;
    g_Host.RenamedTo = Moniker;
}
static void WINAPI AdviseOnSave(IAdviseSink *iface) {}
static void WINAPI AdviseOnClose(IAdviseSink *iface) {}

static const IAdviseSinkVtbl AdviseVtbl = {
    AdviseQI, AdviseAddRef, AdviseRelease, AdviseOnDataChange, AdviseOnViewChange, AdviseOnRename, AdviseOnSave,
    AdviseOnClose
};

static HRESULT WINAPI EventsQI(IDispatch *iface, REFIID Iid, VOID **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IDispatch) || IsEqualIID(Iid, &DIID_HTMLDocumentEvents))
    {
        *Object = iface;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI EventsAddRef(IDispatch *iface) { return 2; }
static ULONG WINAPI EventsRelease(IDispatch *iface) { return 1; }
static HRESULT WINAPI EventsGetTypeInfoCount(IDispatch *iface, UINT *Count) { *Count = 0; return S_OK; }
static HRESULT WINAPI EventsGetTypeInfo(IDispatch *iface, UINT Index, LCID Lcid, ITypeInfo **Info) { return E_NOTIMPL; }
static HRESULT WINAPI EventsGetIDsOfNames(IDispatch *iface, REFIID Iid, LPOLESTR *Names, UINT Count, LCID Lcid, DISPID *Ids) { return E_NOTIMPL; }
static HRESULT WINAPI EventsInvoke(IDispatch *iface, DISPID Id, REFIID Iid, LCID Lcid, WORD Flags, DISPPARAMS *Params,
                                   VARIANT *Result, EXCEPINFO *Exception, UINT *ArgError)
{
    if (Id == DISPID_HTMLDOCUMENTEVENTS_ONREADYSTATECHANGE)
        g_Host.Events++;
    return S_OK;
}

static const IDispatchVtbl EventsVtbl = {
    EventsQI, EventsAddRef, EventsRelease, EventsGetTypeInfoCount, EventsGetTypeInfo, EventsGetIDsOfNames, EventsInvoke
};

static LRESULT WINAPI HostProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static VOID InitHost(VOID)
{
    WNDCLASSW Class = { 0 };

    if (g_Host.SiteMoniker)
        IMoniker_Release(g_Host.SiteMoniker);
    if (g_Host.Window)
        DestroyWindow(g_Host.Window);
    ZeroMemory(&g_Host, sizeof(g_Host));
    g_Host.IOleClientSite.lpVtbl = &ClientVtbl;
    g_Host.IOleInPlaceSite.lpVtbl = &InPlaceVtbl;
    g_Host.IServiceProvider.lpVtbl = &ServiceVtbl;
    g_Host.IHlinkFrame.lpVtbl = &FrameVtbl;
    g_Host.WebBrowser2.lpVtbl = &BrowserVtbl;
    g_Host.IOleControlSite.lpVtbl = &ControlSiteVtbl;
    g_Host.IAdviseSink.lpVtbl = &AdviseVtbl;
    g_Host.IDispatch.lpVtbl = &EventsVtbl;
    Class.lpfnWndProc = HostProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"LntWebOleHost";
    RegisterClassW(&Class);
    g_Host.Window = CreateWindowW(L"LntWebOleHost", L"host", WS_OVERLAPPEDWINDOW, 0, 0, 420, 340, NULL, NULL,
                                  GetModuleHandleW(NULL), NULL);
}

static VOID WaitNavigation(VOID)
{
    while (!g_Host.Navigations)
    {
        Pump();
        if (g_Host.Navigations)
            break;
        WaitMessage_();
    }
}

/* ---------------- a data object with chosen formats ---------------- */

typedef struct
{
    IDataObject IDataObject;
    CLIPFORMAT Format;
    const VOID *Data;
    SIZE_T Size;
} TEST_DATA;

static HRESULT WINAPI DataQI(IDataObject *iface, REFIID Iid, VOID **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IDataObject))
    {
        *Object = iface;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI DataAddRef(IDataObject *iface) { return 2; }
static ULONG WINAPI DataRelease(IDataObject *iface) { return 1; }
static HRESULT WINAPI DataQueryGetData(IDataObject *iface, FORMATETC *Format)
{
    TEST_DATA *This = (TEST_DATA *)iface;
    return This->Format && Format->cfFormat == This->Format && (Format->tymed & TYMED_HGLOBAL) ? S_OK : DV_E_FORMATETC;
}
static HRESULT WINAPI DataGetData(IDataObject *iface, FORMATETC *Format, STGMEDIUM *Medium)
{
    TEST_DATA *This = (TEST_DATA *)iface;
    HGLOBAL Global;

    if (DataQueryGetData(iface, Format) != S_OK)
        return DV_E_FORMATETC;
    Global = GlobalAlloc(GMEM_MOVEABLE, This->Size);
    if (!Global)
        return E_OUTOFMEMORY;
    memcpy(GlobalLock(Global), This->Data, This->Size);
    GlobalUnlock(Global);
    Medium->tymed = TYMED_HGLOBAL;
    Medium->hGlobal = Global;
    Medium->pUnkForRelease = NULL;
    return S_OK;
}
static HRESULT WINAPI DataGetDataHere(IDataObject *iface, FORMATETC *Format, STGMEDIUM *Medium) { return E_NOTIMPL; }
static HRESULT WINAPI DataGetCanonical(IDataObject *iface, FORMATETC *In, FORMATETC *Out) { return E_NOTIMPL; }
static HRESULT WINAPI DataSetData(IDataObject *iface, FORMATETC *Format, STGMEDIUM *Medium, BOOL Release) { return E_NOTIMPL; }
static HRESULT WINAPI DataEnumFormatEtc(IDataObject *iface, DWORD Direction, IEnumFORMATETC **Enum) { *Enum = NULL; return E_NOTIMPL; }
static HRESULT WINAPI DataDAdvise(IDataObject *iface, FORMATETC *Format, DWORD Flags, IAdviseSink *Sink, DWORD *Cookie) { return OLE_E_ADVISENOTSUPPORTED; }
static HRESULT WINAPI DataDUnadvise(IDataObject *iface, DWORD Cookie) { return OLE_E_ADVISENOTSUPPORTED; }
static HRESULT WINAPI DataEnumDAdvise(IDataObject *iface, IEnumSTATDATA **Enum) { return OLE_E_ADVISENOTSUPPORTED; }

static const IDataObjectVtbl DataVtbl = {
    DataQI, DataAddRef, DataRelease, DataGetData, DataGetDataHere, DataQueryGetData, DataGetCanonical, DataSetData,
    DataEnumFormatEtc, DataDAdvise, DataDUnadvise, DataEnumDAdvise
};

static VOID InitData(TEST_DATA *Data, CLIPFORMAT Format, const VOID *Bytes, SIZE_T Size)
{
    Data->IDataObject.lpVtbl = &DataVtbl;
    Data->Format = Format;
    Data->Data = Bytes;
    Data->Size = Size;
}

static WCHAR *DataText(IDataObject *Data, CLIPFORMAT Format)
{
    FORMATETC Etc = { Format, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
    STGMEDIUM Medium = { 0 };
    WCHAR *Copy = NULL;
    SIZE_T Size;
    VOID *Bytes;

    if (FAILED(IDataObject_GetData(Data, &Etc, &Medium)) || Medium.tymed != TYMED_HGLOBAL)
        return NULL;
    Size = GlobalSize(Medium.hGlobal);
    Bytes = GlobalLock(Medium.hGlobal);
    Copy = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (Size + 2) * sizeof(WCHAR));
    if (Copy && Bytes)
    {
        if (Format == CF_UNICODETEXT)
            memcpy(Copy, Bytes, Size);
        else
            MultiByteToWideChar(CP_UTF8, 0, Bytes, (INT)strnlen(Bytes, Size), Copy, (INT)Size);
    }
    GlobalUnlock(Medium.hGlobal);
    ReleaseStgMedium(&Medium);
    return Copy;
}

/* ---------------- IOleObject ---------------- */

START_TEST(DocumentOleObject)
{
    IHTMLDocument2 *Document;
    IOleObject *Object = NULL;
    IViewObject2 *View = NULL;
    IMoniker *Moniker = (IMoniker *)(ULONG_PTR)0xdeadbeef, *Full = NULL, *Relative = NULL;
    IRunningObjectTable *Table = NULL;
    IDataObject *Snapshot = NULL;
    IEnumOLEVERB *Verbs = NULL, *Copy = NULL;
    TEST_DATA Data;
    OLEVERB Verb;
    ULONG Fetched, Count = 0;
    LOGPALETTE *Palette, *ColorSet = NULL;
    LPOLESTR Type = NULL, Expected = NULL;
    CHAR Html[512];
    WCHAR *Text;
    DWORD Cookie = 0;
    BOOL SawPrimary = FALSE;
    HRESULT hr;

    OleInitialize(NULL);
    InitHost();
    Document = CreateDocument();
    if (!Document)
        goto Done;
    IHTMLDocument2_QueryInterface(Document, &IID_IOleObject, (VOID **)&Object);
    ok(Object != NULL, "no IOleObject\n");
    if (!Object)
        goto Release;

    /* GetMoniker with no site and no moniker set */
    hr = IOleObject_GetMoniker(Object, OLEGETMONIKER_ONLYIFTHERE, OLEWHICHMK_OBJFULL, &Moniker);
    ok(hr == E_UNEXPECTED, "GetMoniker without a site returned %08lx\n", hr);
    ok(Moniker == NULL, "GetMoniker without a site left %p\n", Moniker);

    /* GetMoniker asks the client site */
    CreateItemMoniker(L"!", L"site", &g_Host.SiteMoniker);
    hr = IOleObject_SetClientSite(Object, &g_Host.IOleClientSite);
    ok(hr == S_OK, "SetClientSite returned %08lx\n", hr);
    hr = IOleObject_GetMoniker(Object, OLEGETMONIKER_ONLYIFTHERE, OLEWHICHMK_OBJFULL, &Moniker);
    ok(hr == S_OK && Moniker == g_Host.SiteMoniker, "GetMoniker through the site returned %08lx %p\n", hr, Moniker);
    ok(g_Host.SiteMonikerCalls == 1, "the site was asked %ld times\n", g_Host.SiteMonikerCalls);
    if (SUCCEEDED(hr) && Moniker)
        IMoniker_Release(Moniker);

    /* SetMoniker: kept, renamed to the advise sinks and registered as running */
    hr = IOleObject_Advise(Object, &g_Host.IAdviseSink, &Cookie);
    ok(hr == S_OK, "Advise returned %08lx\n", hr);
    CreateFileMoniker(L"C:\\lntweb_ole_full.htm", &Full);
    CreateItemMoniker(L"!", L"relative", &Relative);
    hr = IOleObject_SetMoniker(Object, OLEWHICHMK_OBJFULL, Full);
    ok(hr == S_OK, "SetMoniker(OBJFULL) returned %08lx\n", hr);
    ok(g_Host.Renamed == 1 && g_Host.RenamedTo == Full, "OnRename called %ld times with %p\n", g_Host.Renamed, g_Host.RenamedTo);
    hr = IOleObject_SetMoniker(Object, OLEWHICHMK_OBJREL, Relative);
    ok(hr == S_OK, "SetMoniker(OBJREL) returned %08lx\n", hr);
    Moniker = NULL;
    hr = IOleObject_GetMoniker(Object, OLEGETMONIKER_ONLYIFTHERE, OLEWHICHMK_OBJFULL, &Moniker);
    ok(hr == S_OK && Moniker == Full, "GetMoniker(OBJFULL) after SetMoniker returned %08lx %p\n", hr, Moniker);
    if (Moniker)
        IMoniker_Release(Moniker);
    Moniker = NULL;
    hr = IOleObject_GetMoniker(Object, OLEGETMONIKER_ONLYIFTHERE, OLEWHICHMK_OBJREL, &Moniker);
    ok(hr == S_OK && Moniker == Relative, "GetMoniker(OBJREL) after SetMoniker returned %08lx %p\n", hr, Moniker);
    if (Moniker)
        IMoniker_Release(Moniker);
    GetRunningObjectTable(0, &Table);
    if (Table)
    {
        hr = IRunningObjectTable_IsRunning(Table, Full);
        ok(hr == S_OK, "the full moniker is not in the running object table: %08lx\n", hr);
    }
    IOleObject_Unadvise(Object, Cookie);

    /* GetUserType comes from the class registration */
    hr = IOleObject_GetUserType(Object, USERCLASSTYPE_FULL, &Type);
    ok(hr == S_OK && Type && *Type, "GetUserType returned %08lx %ls\n", hr, Type ? Type : L"(null)");
    if (FAILED(OleRegGetUserType(&CLSID_HTMLDocument, USERCLASSTYPE_FULL, &Expected)))
        Expected = NULL;
    if (Type)
        ok(!wcscmp(Type, Expected ? Expected : L"HTML Document"), "user type %ls, expected %ls\n", Type,
           Expected ? Expected : L"HTML Document");
    CoTaskMemFree(Type);
    CoTaskMemFree(Expected);
    hr = IOleObject_GetUserType(Object, USERCLASSTYPE_FULL, NULL);
    ok(hr == E_POINTER, "GetUserType(NULL) returned %08lx\n", hr);

    /* EnumVerbs */
    hr = IOleObject_EnumVerbs(Object, &Verbs);
    ok(hr == S_OK && Verbs, "EnumVerbs returned %08lx %p\n", hr, Verbs);
    if (Verbs)
    {
        while (IEnumOLEVERB_Next(Verbs, 1, &Verb, &Fetched) == S_OK && Fetched == 1)
        {
            Count++;
            ok(Verb.lpszVerbName != NULL, "verb %ld has no name\n", Verb.lVerb);
            if (Verb.lVerb == OLEIVERB_PRIMARY)
                SawPrimary = TRUE;
            CoTaskMemFree(Verb.lpszVerbName);
        }
        ok(Count >= 1 && SawPrimary, "EnumVerbs gave %lu verbs, primary %d\n", Count, SawPrimary);
        hr = IEnumOLEVERB_Reset(Verbs);
        ok(hr == S_OK, "Reset returned %08lx\n", hr);
        hr = IEnumOLEVERB_Skip(Verbs, Count + 1);
        ok(hr == S_FALSE, "Skip past the end returned %08lx\n", hr);
        IEnumOLEVERB_Reset(Verbs);
        hr = IEnumOLEVERB_Clone(Verbs, &Copy);
        ok(hr == S_OK && Copy && Copy != Verbs, "Clone returned %08lx %p\n", hr, Copy);
        if (Copy)
        {
            Fetched = 0;
            hr = IEnumOLEVERB_Next(Copy, 1, &Verb, &Fetched);
            ok(hr == S_OK && Fetched == 1, "Next on the clone returned %08lx %lu\n", hr, Fetched);
            if (Fetched)
                CoTaskMemFree(Verb.lpszVerbName);
            IEnumOLEVERB_Release(Copy);
        }
        IEnumOLEVERB_Release(Verbs);
    }

    /* SetColorScheme gives the palette GetColorSet reports */
    Palette = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(LOGPALETTE) + sizeof(PALETTEENTRY));
    Palette->palVersion = 0x300;
    Palette->palNumEntries = 2;
    Palette->palPalEntry[1].peRed = 0x12;
    hr = IOleObject_SetColorScheme(Object, NULL);
    ok(hr == E_INVALIDARG, "SetColorScheme(NULL) returned %08lx\n", hr);
    hr = IOleObject_SetColorScheme(Object, Palette);
    ok(hr == S_OK, "SetColorScheme returned %08lx\n", hr);
    IHTMLDocument2_QueryInterface(Document, &IID_IViewObject2, (VOID **)&View);
    if (View)
    {
        hr = IViewObject2_GetColorSet(View, DVASPECT_CONTENT, -1, NULL, NULL, NULL, &ColorSet);
        ok(hr == S_OK && ColorSet, "GetColorSet after SetColorScheme returned %08lx %p\n", hr, ColorSet);
        if (ColorSet)
        {
            ok(ColorSet->palNumEntries == 2 && ColorSet->palPalEntry[1].peRed == 0x12, "GetColorSet gave another palette\n");
            CoTaskMemFree(ColorSet);
        }
        IViewObject2_Release(View);
    }
    HeapFree(GetProcessHeap(), 0, Palette);

    /* InitFromData */
    hr = IOleObject_InitFromData(Object, NULL, TRUE, 0);
    ok(hr == S_OK, "InitFromData(NULL) returned %08lx\n", hr);
    InitData(&Data, CF_BITMAP, NULL, 0);
    hr = IOleObject_InitFromData(Object, &Data.IDataObject, TRUE, 0);
    ok(hr == S_FALSE, "InitFromData(bitmap only) returned %08lx\n", hr);
    InitData(&Data, CF_UNICODETEXT, L"plain <text>", sizeof(L"plain <text>"));
    hr = IOleObject_InitFromData(Object, &Data.IDataObject, TRUE, 0);
    ok(hr == S_OK, "InitFromData(CF_UNICODETEXT) returned %08lx\n", hr);
    WaitComplete((IUnknown *)Document);
    CheckBodyText(Document, L"plain <text>", "InitFromData(CF_UNICODETEXT)");
    StringCchCopyA(Html, ARRAYSIZE(Html),
                   "Version:0.9\r\nStartHTML:0000000105\r\nEndHTML:0000000180\r\nStartFragment:0000000137\r\n"
                   "EndFragment:0000000148\r\n<html><body><!--StartFragment--><i>html</i><!--EndFragment--></body></html>");
    InitData(&Data, (CLIPFORMAT)RegisterClipboardFormatW(L"HTML Format"), Html, strlen(Html) + 1);
    hr = IOleObject_InitFromData(Object, &Data.IDataObject, FALSE, 0);
    ok(hr == S_OK, "InitFromData(HTML Format) returned %08lx\n", hr);
    WaitComplete((IUnknown *)Document);
    CheckBodyText(Document, L"html", "InitFromData(HTML Format)");

    /* GetClipboardData is a snapshot */
    LoadText(Document, Page);
    hr = IOleObject_GetClipboardData(Object, 0, &Snapshot);
    ok(hr == S_OK && Snapshot, "GetClipboardData returned %08lx %p\n", hr, Snapshot);
    if (Snapshot)
    {
        FORMATETC Bitmap = { CF_BITMAP, NULL, DVASPECT_CONTENT, -1, TYMED_GDI };

        hr = Exec(Document, L"document.getElementById('e').innerHTML = 'changed'");
        ok(hr == S_OK, "execScript returned %08lx\n", hr);
        Text = DataText(Snapshot, CF_UNICODETEXT);
        ok(Text && !wcscmp(Text, L"textkey"), "CF_UNICODETEXT is %ls\n", Text ? Text : L"(null)");
        HeapFree(GetProcessHeap(), 0, Text);
        Text = DataText(Snapshot, (CLIPFORMAT)RegisterClipboardFormatW(L"HTML Format"));
        ok(Text && wcsstr(Text, L"StartFragment:") && wcsstr(Text, L"text</b>"), "HTML Format is %ls\n", Text ? Text : L"(null)");
        HeapFree(GetProcessHeap(), 0, Text);
        hr = IDataObject_QueryGetData(Snapshot, &Bitmap);
        ok(hr == DV_E_FORMATETC, "QueryGetData(CF_BITMAP) returned %08lx\n", hr);
        IDataObject_Release(Snapshot);
    }

    hr = IOleObject_Close(Object, OLECLOSE_NOSAVE);
    ok(hr == S_OK, "Close returned %08lx\n", hr);
    if (Table)
    {
        hr = IRunningObjectTable_IsRunning(Table, Full);
        ok(hr == S_FALSE, "the full moniker is still running after Close: %08lx\n", hr);
        IRunningObjectTable_Release(Table);
    }
    IOleObject_SetClientSite(Object, NULL);
    IOleObject_Release(Object);
Release:
    IHTMLDocument2_Release(Document);
Done:
    if (Full)
        IMoniker_Release(Full);
    if (Relative)
        IMoniker_Release(Relative);
    OleUninitialize();
}

/* ---------------- in-place: undo, help mode, drop target ---------------- */

START_TEST(DocumentInPlaceObject)
{
    IHTMLDocument2 *Document;
    IOleInPlaceObjectWindowless *InPlace = NULL;
    IOleInPlaceActiveObject *Active = NULL;
    IDropTarget *Target = NULL;
    TEST_DATA Data, Other;
    DROPFILES *Files;
    WCHAR Path[MAX_PATH];
    SIZE_T Size;
    DWORD Effect;
    POINTL Point = { 0, 0 };
    HRESULT hr;

    OleInitialize(NULL);
    InitHost();
    Document = CreateDocument();
    if (!Document)
        goto Done;
    LoadText(Document, Page);
    IHTMLDocument2_QueryInterface(Document, &IID_IOleInPlaceObjectWindowless, (VOID **)&InPlace);
    IHTMLDocument2_QueryInterface(Document, &IID_IOleInPlaceActiveObject, (VOID **)&Active);
    ok(InPlace && Active, "no in-place interfaces\n");
    if (!InPlace || !Active)
        goto Release;

    hr = IOleInPlaceObjectWindowless_ReactivateAndUndo(InPlace);
    ok(hr == INPLACE_E_NOTUNDOABLE, "ReactivateAndUndo returned %08lx\n", hr);
    hr = IOleInPlaceObjectWindowless_ContextSensitiveHelp(InPlace, TRUE);
    ok(hr == S_OK, "IOleInPlaceObjectWindowless::ContextSensitiveHelp(TRUE) returned %08lx\n", hr);
    hr = IOleInPlaceObjectWindowless_ContextSensitiveHelp(InPlace, FALSE);
    ok(hr == S_OK, "IOleInPlaceObjectWindowless::ContextSensitiveHelp(FALSE) returned %08lx\n", hr);
    hr = IOleInPlaceActiveObject_ContextSensitiveHelp(Active, TRUE);
    ok(hr == S_OK, "IOleInPlaceActiveObject::ContextSensitiveHelp(TRUE) returned %08lx\n", hr);
    hr = IOleInPlaceActiveObject_ContextSensitiveHelp(Active, FALSE);
    ok(hr == S_OK, "IOleInPlaceActiveObject::ContextSensitiveHelp(FALSE) returned %08lx\n", hr);

    hr = IOleInPlaceObjectWindowless_GetDropTarget(InPlace, NULL);
    ok(hr == E_POINTER, "GetDropTarget(NULL) returned %08lx\n", hr);
    hr = IOleInPlaceObjectWindowless_GetDropTarget(InPlace, &Target);
    ok(hr == S_OK && Target, "GetDropTarget returned %08lx %p\n", hr, Target);
    if (Target)
    {
        ok(TempFile(Path, L"lntweb_drop.htm", DropPage), "cannot write the dropped page\n");
        Size = sizeof(DROPFILES) + (lstrlenW(Path) + 2) * sizeof(WCHAR);
        Files = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
        Files->pFiles = sizeof(DROPFILES);
        Files->fWide = TRUE;
        lstrcpyW((WCHAR *)(Files + 1), Path);
        InitData(&Other, CF_BITMAP, NULL, 0);
        Effect = DROPEFFECT_COPY | DROPEFFECT_LINK;
        hr = IDropTarget_DragEnter(Target, &Other.IDataObject, MK_LBUTTON, Point, &Effect);
        ok(hr == S_OK && Effect == DROPEFFECT_NONE, "DragEnter(bitmap) returned %08lx effect %lu\n", hr, Effect);
        IDropTarget_DragLeave(Target);
        InitData(&Data, CF_HDROP, Files, Size);
        Effect = DROPEFFECT_COPY | DROPEFFECT_LINK;
        hr = IDropTarget_DragEnter(Target, &Data.IDataObject, MK_LBUTTON, Point, &Effect);
        ok(hr == S_OK && Effect == DROPEFFECT_COPY, "DragEnter(file) returned %08lx effect %lu\n", hr, Effect);
        Effect = DROPEFFECT_COPY | DROPEFFECT_LINK;
        hr = IDropTarget_DragOver(Target, MK_LBUTTON, Point, &Effect);
        ok(hr == S_OK && Effect == DROPEFFECT_COPY, "DragOver returned %08lx effect %lu\n", hr, Effect);
        Effect = DROPEFFECT_COPY | DROPEFFECT_LINK;
        hr = IDropTarget_Drop(Target, &Data.IDataObject, MK_LBUTTON, Point, &Effect);
        ok(hr == S_OK && Effect == DROPEFFECT_COPY, "Drop returned %08lx effect %lu\n", hr, Effect);
        WaitComplete((IUnknown *)Document);
        while (!TitleIs(Document, L"dropped"))
        {
            Pump();
            if (TitleIs(Document, L"dropped"))
                break;
            WaitMessage_();
        }
        ok(TitleIs(Document, L"dropped"), "the dropped page was not loaded\n");
        IDropTarget_Release(Target);
        HeapFree(GetProcessHeap(), 0, Files);
        DeleteFileW(Path);
    }

Release:
    if (InPlace)
        IOleInPlaceObjectWindowless_Release(InPlace);
    if (Active)
        IOleInPlaceActiveObject_Release(Active);
    IHTMLDocument2_Release(Document);
Done:
    OleUninitialize();
}

/* ---------------- IOleControl ---------------- */

START_TEST(DocumentControl)
{
    IHTMLDocument2 *Document;
    IOleObject *Object = NULL;
    IOleControl *Control = NULL;
    IConnectionPointContainer *Container = NULL;
    IConnectionPoint *Point = NULL;
    CONTROLINFO Info;
    ACCEL Accel[4];
    MSG Message = { 0 };
    DWORD Cookie = 0;
    LONG Events;
    HRESULT hr;

    OleInitialize(NULL);
    InitHost();
    Document = CreateDocument();
    if (!Document)
        goto Done;
    IHTMLDocument2_QueryInterface(Document, &IID_IOleObject, (VOID **)&Object);
    IHTMLDocument2_QueryInterface(Document, &IID_IOleControl, (VOID **)&Control);
    ok(Object && Control, "no IOleObject or IOleControl\n");
    if (!Object || !Control)
        goto Release;
    IOleObject_SetClientSite(Object, &g_Host.IOleClientSite);
    LoadText(Document, Page);
    ok(g_Host.ControlInfoChanged == 0, "loading called OnControlInfoChanged %ld times (Wine htmldoc.c: unexpected call)\n",
       g_Host.ControlInfoChanged);

    hr = IOleControl_GetControlInfo(Control, NULL);
    ok(hr == E_POINTER, "GetControlInfo(NULL) returned %08lx\n", hr);
    ZeroMemory(&Info, sizeof(Info));
    Info.cb = sizeof(Info);
    hr = IOleControl_GetControlInfo(Control, &Info);
    ok(hr == S_OK, "GetControlInfo returned %08lx\n", hr);
    ok(Info.cAccel == 1 && Info.hAccel, "GetControlInfo gave %u accelerators, table %p\n", Info.cAccel, Info.hAccel);
    if (Info.hAccel && CopyAcceleratorTableW(Info.hAccel, Accel, ARRAYSIZE(Accel)) == 1)
        ok(Accel[0].key == 'K' && (Accel[0].fVirt & (FALT | FVIRTKEY)) == (FALT | FVIRTKEY),
           "accelerator key %u flags %u\n", Accel[0].key, Accel[0].fVirt);

    hr = IOleControl_OnMnemonic(Control, NULL);
    ok(hr == E_INVALIDARG, "OnMnemonic(NULL) returned %08lx\n", hr);
    Message.message = WM_SYSKEYDOWN;
    Message.wParam = 'Q';
    hr = IOleControl_OnMnemonic(Control, &Message);
    ok(hr == S_FALSE, "OnMnemonic(Alt+Q) returned %08lx\n", hr);
    Message.wParam = 'K';
    hr = IOleControl_OnMnemonic(Control, &Message);
    ok(hr == S_OK, "OnMnemonic(Alt+K) returned %08lx\n", hr);
    ok(TitleIs(Document, L"mnemonic"), "the access key did not activate its element\n");

    /* FreezeEvents holds the document events and gives them on the last thaw */
    IHTMLDocument2_QueryInterface(Document, &IID_IConnectionPointContainer, (VOID **)&Container);
    if (Container)
    {
        IConnectionPointContainer_FindConnectionPoint(Container, &DIID_HTMLDocumentEvents, &Point);
        if (Point)
            IConnectionPoint_Advise(Point, (IUnknown *)&g_Host.IDispatch, &Cookie);
    }
    ok(Cookie != 0, "cannot connect to HTMLDocumentEvents\n");
    hr = IOleControl_FreezeEvents(Control, TRUE);
    ok(hr == S_OK, "FreezeEvents(TRUE) returned %08lx\n", hr);
    hr = IOleControl_FreezeEvents(Control, TRUE);
    ok(hr == S_OK, "FreezeEvents(TRUE) again returned %08lx\n", hr);
    g_Host.Events = 0;
    LoadText(Document, Page);
    ok(g_Host.Events == 0, "%ld readystatechange events while frozen\n", g_Host.Events);
    hr = IOleControl_FreezeEvents(Control, FALSE);
    ok(hr == S_OK, "FreezeEvents(FALSE) returned %08lx\n", hr);
    ok(g_Host.Events == 0, "%ld events after the first thaw of two freezes\n", g_Host.Events);
    hr = IOleControl_FreezeEvents(Control, FALSE);
    ok(hr == S_OK, "FreezeEvents(FALSE) again returned %08lx\n", hr);
    Events = g_Host.Events;
    ok(Events >= 2, "the last thaw gave %ld held events\n", Events);
    LoadText(Document, Page);
    ok(g_Host.Events > Events, "no events after thawing\n");
    if (Point)
    {
        IConnectionPoint_Unadvise(Point, Cookie);
        IConnectionPoint_Release(Point);
    }
    if (Container)
        IConnectionPointContainer_Release(Container);
    IOleObject_SetClientSite(Object, NULL);

Release:
    if (Control)
        IOleControl_Release(Control);
    if (Object)
        IOleObject_Release(Object);
    IHTMLDocument2_Release(Document);
Done:
    OleUninitialize();
}

/* ---------------- saving, browse contexts ---------------- */

START_TEST(DocumentSave)
{
    IHTMLDocument2 *Document;
    IPersistStreamInit *StreamInit = NULL;
    IPersistMoniker *PersistMoniker = NULL;
    IHlinkTarget *Target = NULL;
    IHlinkBrowseContext *Context = NULL, *Got = NULL;
    IMoniker *Saved = NULL, *Other = NULL, *Current = NULL;
    IStream *Stream = NULL;
    ULARGE_INTEGER Max = { { 0 } };
    STATSTG Stat;
    WCHAR Path[MAX_PATH], OtherPath[MAX_PATH];
    CHAR *Content;
    HRESULT hr;

    OleInitialize(NULL);
    Document = CreateDocument();
    if (!Document)
        goto Done;
    LoadText(Document, Page);
    IHTMLDocument2_QueryInterface(Document, &IID_IPersistStreamInit, (VOID **)&StreamInit);
    IHTMLDocument2_QueryInterface(Document, &IID_IPersistMoniker, (VOID **)&PersistMoniker);
    IHTMLDocument2_QueryInterface(Document, &IID_IHlinkTarget, (VOID **)&Target);
    ok(StreamInit && PersistMoniker && Target, "missing persistence interfaces\n");
    if (!StreamInit || !PersistMoniker || !Target)
        goto Release;

    hr = IPersistStreamInit_GetSizeMax(StreamInit, NULL);
    ok(hr == E_POINTER, "GetSizeMax(NULL) returned %08lx\n", hr);
    hr = IPersistStreamInit_GetSizeMax(StreamInit, &Max);
    ok(hr == S_OK, "GetSizeMax returned %08lx\n", hr);
    CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    hr = IPersistStreamInit_Save(StreamInit, Stream, FALSE);
    ok(hr == S_OK, "Save returned %08lx\n", hr);
    IStream_Stat(Stream, &Stat, STATFLAG_NONAME);
    ok(Max.QuadPart == Stat.cbSize.QuadPart && Max.QuadPart > 0, "GetSizeMax is %I64u, Save wrote %I64u bytes\n",
       Max.QuadPart, Stat.cbSize.QuadPart);
    IStream_Release(Stream);

    TempFile(Path, L"lntweb_saved.htm", NULL);
    TempFile(OtherPath, L"lntweb_other.htm", NULL);
    Saved = UrlMoniker(Path);
    Other = UrlMoniker(OtherPath);
    hr = IPersistMoniker_Save(PersistMoniker, Saved, NULL, FALSE);
    ok(hr == S_OK, "IPersistMoniker::Save returned %08lx\n", hr);
    Content = ReadWholeFile(Path);
    ok(Content && strstr(Content, "text</b>"), "the saved file holds %s\n", Content ? Content : "nothing");
    HeapFree(GetProcessHeap(), 0, Content);
    hr = IPersistMoniker_GetCurMoniker(PersistMoniker, &Current);
    ok(hr == S_OK && Current != Saved, "a save without remembering changed the moniker: %08lx\n", hr);
    if (Current)
        IMoniker_Release(Current);
    Current = NULL;
    hr = IPersistMoniker_Save(PersistMoniker, Saved, NULL, TRUE);
    ok(hr == S_OK, "IPersistMoniker::Save(remember) returned %08lx\n", hr);
    hr = IPersistMoniker_GetCurMoniker(PersistMoniker, &Current);
    ok(hr == S_OK && Current == Saved, "GetCurMoniker after a remembered save gave %p, expected %p\n", Current, Saved);
    if (Current)
        IMoniker_Release(Current);
    Current = NULL;
    hr = IPersistMoniker_SaveCompleted(PersistMoniker, Other, NULL);
    ok(hr == S_OK, "SaveCompleted returned %08lx\n", hr);
    hr = IPersistMoniker_GetCurMoniker(PersistMoniker, &Current);
    ok(hr == S_OK && Current == Other, "GetCurMoniker after SaveCompleted gave %p, expected %p\n", Current, Other);
    if (Current)
        IMoniker_Release(Current);
    hr = IPersistMoniker_SaveCompleted(PersistMoniker, NULL, NULL);
    ok(hr == S_OK, "SaveCompleted(NULL) returned %08lx\n", hr);

    hr = HlinkCreateBrowseContext(NULL, &IID_IHlinkBrowseContext, (VOID **)&Context);
    ok(hr == S_OK, "HlinkCreateBrowseContext returned %08lx\n", hr);
    hr = IHlinkTarget_GetBrowseContext(Target, &Got);
    ok(hr == E_FAIL && !Got, "GetBrowseContext before any was set returned %08lx %p\n", hr, Got);
    hr = IHlinkTarget_SetBrowseContext(Target, Context);
    ok(hr == S_OK, "SetBrowseContext returned %08lx\n", hr);
    hr = IHlinkTarget_GetBrowseContext(Target, &Got);
    ok(hr == S_OK && Got == Context, "GetBrowseContext returned %08lx %p, expected %p\n", hr, Got, Context);
    if (Got)
        IHlinkBrowseContext_Release(Got);
    Got = NULL;
    hr = IHlinkTarget_SetBrowseContext(Target, NULL);
    ok(hr == S_OK, "SetBrowseContext(NULL) returned %08lx\n", hr);
    hr = IHlinkTarget_GetBrowseContext(Target, &Got);
    ok(hr == E_FAIL && !Got, "GetBrowseContext after clearing returned %08lx %p\n", hr, Got);
    if (Context)
        IHlinkBrowseContext_Release(Context);

    if (Saved)
        IMoniker_Release(Saved);
    if (Other)
        IMoniker_Release(Other);
    DeleteFileW(Path);
    DeleteFileW(OtherPath);
Release:
    if (StreamInit)
        IPersistStreamInit_Release(StreamInit);
    if (PersistMoniker)
        IPersistMoniker_Release(PersistMoniker);
    if (Target)
        IHlinkTarget_Release(Target);
    IHTMLDocument2_Release(Document);
Done:
    OleUninitialize();
}

/* ---------------- views ---------------- */

static INT CountThreadWindows(VOID)
{
    struct { INT Count; } State = { 0 };
    HWND Window = NULL;

    while ((Window = FindWindowExW(NULL, Window, NULL, NULL)))
    {
        if (GetWindowThreadProcessId(Window, NULL) == GetCurrentThreadId() && IsWindowVisible(Window))
            State.Count++;
    }
    return State.Count;
}

static IStream *SavedViewState(IOleDocumentView *View)
{
    IStream *Stream = NULL;
    LARGE_INTEGER Zero = { { 0 } };
    HRESULT hr;

    CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    hr = IOleDocumentView_SaveViewState(View, Stream);
    ok(hr == S_OK, "SaveViewState returned %08lx\n", hr);
    IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
    return Stream;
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

START_TEST(DocumentView)
{
    IHTMLDocument2 *Document, *Second;
    IOleObject *Object = NULL;
    IOleDocument *OleDocument = NULL, *SecondOle = NULL;
    IOleDocumentView *View = NULL, *Clone = NULL, *SecondView = NULL;
    IViewObjectEx *ViewObject = NULL;
    IUnknown *CloneDocument = NULL;
    IStream *State = NULL;
    RECT Rect = { 10, 20, 210, 220 }, Got;
    DWORD Status = 0, Key = 0, Key2 = 0;
    DVEXTENTINFO Extent = { sizeof(Extent), DVEXTENT_CONTENT };
    SIZEL Size = { 0, 0 };
    INT Before;
    HRESULT hr;

    OleInitialize(NULL);
    InitHost();
    Document = CreateDocument();
    if (!Document)
        goto Done;
    IHTMLDocument2_QueryInterface(Document, &IID_IOleObject, (VOID **)&Object);
    IHTMLDocument2_QueryInterface(Document, &IID_IOleDocument, (VOID **)&OleDocument);
    IHTMLDocument2_QueryInterface(Document, &IID_IViewObjectEx, (VOID **)&ViewObject);
    ok(Object && OleDocument && ViewObject, "missing view interfaces\n");
    if (!Object || !OleDocument || !ViewObject)
        goto Release;
    IOleObject_SetClientSite(Object, &g_Host.IOleClientSite);
    LoadText(Document, LongPage);
    hr = IOleDocument_CreateView(OleDocument, &g_Host.IOleInPlaceSite, NULL, 0, &View);
    ok(hr == S_OK && View, "CreateView returned %08lx\n", hr);
    if (!View)
        goto Release;

    /* complex rectangles */
    hr = IOleDocument_GetDocMiscStatus(OleDocument, &Status);
    ok(hr == S_OK && (Status & DOCMISC_SUPPORTCOMPLEXRECTANGLES), "GetDocMiscStatus returned %08lx %08lx\n", hr, Status);
    hr = IOleDocumentView_SetRectComplex(View, NULL, NULL, NULL, NULL);
    ok(hr == E_INVALIDARG, "SetRectComplex(NULL) returned %08lx\n", hr);
    hr = IOleDocumentView_SetRectComplex(View, &Rect, NULL, NULL, NULL);
    ok(hr == S_OK, "SetRectComplex returned %08lx\n", hr);
    IOleDocumentView_GetRect(View, &Got);
    ok(EqualRect(&Got, &Rect), "GetRect after SetRectComplex is %ld,%ld-%ld,%ld\n", Got.left, Got.top, Got.right, Got.bottom);

    /* Open shows the view in a window of its own and CloseView takes it away */
    Before = CountThreadWindows();
    hr = IOleDocumentView_Open(View);
    ok(hr == S_OK, "Open returned %08lx\n", hr);
    ok(CountThreadWindows() == Before + 1, "Open showed %d windows, %d before\n", CountThreadWindows(), Before);
    ok(g_Host.ShowWindowTrue == 1, "OnShowWindow(TRUE) called %ld times\n", g_Host.ShowWindowTrue);
    hr = IOleDocumentView_CloseView(View, 0);
    ok(hr == S_OK, "CloseView returned %08lx\n", hr);
    ok(CountThreadWindows() == Before, "CloseView left %d windows, %d before Open\n", CountThreadWindows(), Before);
    ok(g_Host.ShowWindowFalse == 1, "OnShowWindow(FALSE) called %ld times\n", g_Host.ShowWindowFalse);

    /* view state: the scroll position travels in the stream */
    hr = Exec(Document, L"window.scrollTo(0, 500)");
    ok(hr == S_OK, "scrollTo returned %08lx\n", hr);
    ok(ScrollTop(Document) == 500, "pageYOffset after scrollTo(0, 500) is %ld\n", ScrollTop(Document));
    hr = IOleDocumentView_SaveViewState(View, NULL);
    ok(hr == E_POINTER, "SaveViewState(NULL) returned %08lx\n", hr);
    State = SavedViewState(View);
    hr = IOleDocumentView_ApplyViewState(View, NULL);
    ok(hr == E_POINTER, "ApplyViewState(NULL) returned %08lx\n", hr);
    Exec(Document, L"window.scrollTo(0, 0)");
    hr = IOleDocumentView_ApplyViewState(View, State);
    ok(hr == S_OK, "ApplyViewState returned %08lx\n", hr);
    ok(ScrollTop(Document) == 500, "pageYOffset after ApplyViewState is %ld\n", ScrollTop(Document));
    {
        IPersistHistory *History = NULL;
        DWORD Cookie = 0;

        hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersistHistory, (VOID **)&History);
        ok(hr == S_OK && History, "QueryInterface(IPersistHistory) returned %08lx\n", hr);
        if (History)
        {
            hr = IPersistHistory_GetPositionCookie(History, NULL);
            ok(hr == E_POINTER, "GetPositionCookie(NULL) returned %08lx (not confirmed on Windows 11)\n", hr);
            hr = IPersistHistory_GetPositionCookie(History, &Cookie);
            ok(hr == S_OK && Cookie == 500, "GetPositionCookie returned %08lx %lu (not confirmed on Windows 11)\n", hr, Cookie);
            Exec(Document, L"window.scrollTo(0, 0)");
            hr = IPersistHistory_SetPositionCookie(History, Cookie);
            ok(hr == S_OK, "SetPositionCookie returned %08lx (not confirmed on Windows 11)\n", hr);
            ok(ScrollTop(Document) == 500, "pageYOffset after SetPositionCookie is %ld (not confirmed on Windows 11)\n",
               ScrollTop(Document));
            IPersistHistory_Release(History);
        }
    }
    {
        IStream *Bad = TextStream("not a view state at all");
        hr = IOleDocumentView_ApplyViewState(View, Bad);
        ok(hr == E_INVALIDARG, "ApplyViewState(garbage) returned %08lx\n", hr);
        IStream_Release(Bad);
    }

    /* CreateView with a state stream restores it */
    Second = CreateDocument();
    if (Second)
    {
        LARGE_INTEGER Zero = { { 0 } };

        LoadText(Second, LongPage);
        IHTMLDocument2_QueryInterface(Second, &IID_IOleDocument, (VOID **)&SecondOle);
        IStream_Seek(State, Zero, STREAM_SEEK_SET, NULL);
        hr = SecondOle ? IOleDocument_CreateView(SecondOle, NULL, State, 0, &SecondView) : E_NOINTERFACE;
        ok(hr == S_OK && SecondView, "CreateView with a state stream returned %08lx\n", hr);
        ok(ScrollTop(Second) == 500, "pageYOffset of a view made from the state is %ld\n", ScrollTop(Second));
        if (SecondView)
            IOleDocumentView_Release(SecondView);
        if (SecondOle)
            IOleDocument_Release(SecondOle);
        IHTMLDocument2_Release(Second);
    }
    IStream_Release(State);

    /* Clone gives another view of the same content */
    hr = IOleDocumentView_Clone(View, NULL, NULL);
    ok(hr == E_POINTER, "Clone(NULL) returned %08lx\n", hr);
    hr = IOleDocumentView_Clone(View, NULL, &Clone);
    ok(hr == S_OK && Clone && Clone != View, "Clone returned %08lx %p\n", hr, Clone);
    if (Clone)
    {
        IHTMLDocument2 *Cloned = NULL;

        IOleDocumentView_GetDocument(Clone, &CloneDocument);
        if (CloneDocument)
        {
            IUnknown_QueryInterface(CloneDocument, &IID_IHTMLDocument2, (VOID **)&Cloned);
            if (Cloned)
            {
                WaitComplete((IUnknown *)Cloned);
                ok(TitleIs(Cloned, L"long"), "the clone shows another page\n");
                ok(ScrollTop(Cloned) == 500, "the clone's pageYOffset is %ld\n", ScrollTop(Cloned));
                IHTMLDocument2_Release(Cloned);
            }
            IUnknown_Release(CloneDocument);
        }
        IOleDocumentView_Release(Clone);
    }

    /* Freeze and Unfreeze */
    hr = IViewObjectEx_Freeze(ViewObject, DVASPECT_ICON, -1, NULL, &Key);
    ok(hr == DV_E_DVASPECT, "Freeze(DVASPECT_ICON) returned %08lx\n", hr);
    hr = IViewObjectEx_Freeze(ViewObject, DVASPECT_CONTENT, -1, NULL, NULL);
    ok(hr == E_INVALIDARG, "Freeze(NULL key) returned %08lx\n", hr);
    hr = IViewObjectEx_Freeze(ViewObject, DVASPECT_CONTENT, -1, NULL, &Key);
    ok(hr == S_OK && Key, "Freeze returned %08lx key %lu\n", hr, Key);
    hr = IViewObjectEx_Freeze(ViewObject, DVASPECT_CONTENT, -1, NULL, &Key2);
    ok(hr == VIEW_S_ALREADY_FROZEN && Key2 == Key, "Freeze again returned %08lx key %lu\n", hr, Key2);
    hr = IViewObjectEx_Unfreeze(ViewObject, Key);
    ok(hr == S_OK, "Unfreeze returned %08lx\n", hr);
    hr = IViewObjectEx_Unfreeze(ViewObject, Key);
    ok(hr == OLE_E_NOCONNECTION, "Unfreeze of a thawed key returned %08lx\n", hr);

    /* GetNaturalExtent of the content */
    hr = IViewObjectEx_GetNaturalExtent(ViewObject, DVASPECT_CONTENT, -1, NULL, NULL, &Extent, &Size);
    ok(hr == S_OK, "GetNaturalExtent returned %08lx\n", hr);
    ok(Size.cy >= MulDiv(3000, 2540, 96) && Size.cx >= MulDiv(200, 2540, 96), "natural extent %ld x %ld\n", Size.cx, Size.cy);
    hr = IViewObjectEx_GetNaturalExtent(ViewObject, DVASPECT_ICON, -1, NULL, NULL, &Extent, &Size);
    ok(hr == E_FAIL, "GetNaturalExtent(DVASPECT_ICON) returned %08lx\n", hr);

    IOleDocumentView_CloseView(View, 0);
    IOleDocumentView_SetInPlaceSite(View, NULL);
    IOleDocumentView_Release(View);
    IOleObject_SetClientSite(Object, NULL);
Release:
    if (ViewObject)
        IViewObjectEx_Release(ViewObject);
    if (OleDocument)
        IOleDocument_Release(OleDocument);
    if (Object)
        IOleObject_Release(Object);
    IHTMLDocument2_Release(Document);
Done:
    OleUninitialize();
}

/* ---------------- IDispatchEx on the document and the window ---------------- */

static VOID CheckDispatchEx(IDispatchEx *Dispatch, LPCWSTR Builtin, LPCWSTR Expando, PCSTR What)
{
    BSTR Name;
    DISPID Id = DISPID_STARTENUM, BuiltinId = DISPID_UNKNOWN, ExpandoId = DISPID_UNKNOWN;
    DWORD Properties = 0;
    BOOL SawBuiltin = FALSE, SawExpando = FALSE;
    INT Guard = 0;
    HRESULT hr;

    Name = SysAllocString(Builtin);
    hr = IDispatchEx_GetDispID(Dispatch, Name, fdexNameCaseSensitive, &BuiltinId);
    SysFreeString(Name);
    ok(hr == S_OK, "%s: GetDispID(%ls) returned %08lx\n", What, Builtin, hr);
    Name = SysAllocString(Expando);
    hr = IDispatchEx_GetDispID(Dispatch, Name, fdexNameCaseSensitive, &ExpandoId);
    SysFreeString(Name);
    ok(hr == S_OK, "%s: GetDispID(%ls) returned %08lx\n", What, Expando, hr);

    hr = IDispatchEx_GetMemberProperties(Dispatch, BuiltinId, grfdexPropCanAll, &Properties);
    ok(hr == S_OK && (Properties & fdexPropCanGet) && !(Properties & fdexPropCanCall),
       "%s: GetMemberProperties(%ls) returned %08lx %08lx\n", What, Builtin, hr, Properties);
    Properties = 0;
    hr = IDispatchEx_GetMemberProperties(Dispatch, ExpandoId, grfdexPropCanAll, &Properties);
    ok(hr == S_OK && (Properties & fdexPropCanGet) && (Properties & fdexPropCanPut),
       "%s: GetMemberProperties(%ls) returned %08lx %08lx\n", What, Expando, hr, Properties);
    Properties = 0xdead;
    hr = IDispatchEx_GetMemberProperties(Dispatch, BuiltinId, 0, &Properties);
    ok(hr == S_OK && Properties == 0, "%s: GetMemberProperties with no fetch mask gave %08lx\n", What, Properties);

    hr = IDispatchEx_GetMemberName(Dispatch, BuiltinId, &Name);
    ok(hr == S_OK && Name && !lstrcmpiW(Name, Builtin), "%s: GetMemberName(builtin) returned %08lx %ls\n", What, hr,
       Name ? Name : L"(null)");
    SysFreeString(Name);
    hr = IDispatchEx_GetMemberName(Dispatch, ExpandoId, &Name);
    ok(hr == S_OK && Name && !wcscmp(Name, Expando), "%s: GetMemberName(expando) returned %08lx %ls\n", What, hr,
       Name ? Name : L"(null)");
    SysFreeString(Name);

    while (Guard++ < 4000 && IDispatchEx_GetNextDispID(Dispatch, fdexEnumAll, Id, &Id) == S_OK)
    {
        if (Id == BuiltinId)
            SawBuiltin = TRUE;
        if (Id == ExpandoId)
            SawExpando = TRUE;
    }
    ok(SawBuiltin && SawExpando, "%s: GetNextDispID saw the builtin %d and the expando %d\n", What, SawBuiltin, SawExpando);

    Name = SysAllocString(Builtin);
    hr = IDispatchEx_DeleteMemberByName(Dispatch, Name, fdexNameCaseSensitive);
    SysFreeString(Name);
    ok(hr == S_FALSE, "%s: DeleteMemberByName(builtin) returned %08lx\n", What, hr);
    hr = IDispatchEx_DeleteMemberByDispID(Dispatch, ExpandoId);
    ok(hr == S_OK, "%s: DeleteMemberByDispID(expando) returned %08lx\n", What, hr);
    Name = SysAllocString(Expando);
    hr = IDispatchEx_GetDispID(Dispatch, Name, fdexNameCaseSensitive, &Id);
    SysFreeString(Name);
    ok(hr == DISP_E_UNKNOWNNAME, "%s: GetDispID after deleting the expando returned %08lx\n", What, hr);
}

/* Rows of 40 pixels, each with a line of text of its own size */
static VOID CountTextPixels(IHTMLDocument2 *Document, HWND Window, INT Rows, INT *Text, INT *Between)
{
    const RECTL Bounds = { 0, 0, 400, 300 };
    IViewObjectEx *ViewObject = NULL;
    HRESULT hr = E_NOTIMPL;
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), 400, -40 * Rows, 1, 32, BI_RGB } };
    BYTE *Bits = NULL;
    HDC Dc = CreateCompatibleDC(NULL);
    HBITMAP Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (VOID **)&Bits, NULL, 0);
    HGDIOBJ Old;
    INT Index;

    ZeroMemory(Text, Rows * sizeof(*Text));
    ZeroMemory(Between, Rows * sizeof(*Between));
    ok(Bitmap != NULL, "CreateDIBSection failed with %lu\n", GetLastError());
    if (Bitmap)
    {
        Old = SelectObject(Dc, Bitmap);
        memset(Bits, 0xFF, 400 * 40 * 4 * Rows);
        IHTMLDocument2_QueryInterface(Document, &IID_IViewObjectEx, (VOID **)&ViewObject);
        if (ViewObject)
        {
            hr = IViewObjectEx_Draw(ViewObject, DVASPECT_CONTENT, -1, NULL, NULL, NULL, Dc, &Bounds, NULL, NULL, 0);
            IViewObjectEx_Release(ViewObject);
        }
        if (hr == E_NOTIMPL)
            SendMessageW(Window, WM_PRINT, (WPARAM)Dc, PRF_CLIENT | PRF_CHILDREN | PRF_ERASEBKGND);
        GdiFlush();
        for (Index = 0; Index < 400 * 40 * 4 * Rows; Index += 4)
        {
            INT Sum = Bits[Index] + Bits[Index + 1] + Bits[Index + 2];

            if (Sum < 3 * 255)
                Text[Index / (400 * 40 * 4)]++;
            if (Sum > 0 && Sum < 3 * 255)
                Between[Index / (400 * 40 * 4)]++;
        }
        SelectObject(Dc, Old);
        DeleteObject(Bitmap);
    }
    DeleteDC(Dc);
}

START_TEST(DocumentTextSmoothing)
{
    static const INT Sizes[] = { 12, 16, 24 };
    SIZEL Extent = { 400 * 2540 / 96, 300 * 2540 / 96 };
    IHTMLDocument2 *Document;
    IOleObject *Object = NULL;
    IOleDocument *OleDocument = NULL;
    IOleDocumentView *View = NULL;
    RECT Rect = { 0, 0, 400, 300 };
    BOOL Smoothing = FALSE;
    INT Index, Text[ARRAYSIZE(Sizes)], Between[ARRAYSIZE(Sizes)];
    CHAR Page[1024] = "<html><body style=\"margin:0;border:0;overflow:hidden;background:#fff;color:#000\">";
    HWND Window;
    HRESULT hr;

    SystemParametersInfoW(SPI_GETFONTSMOOTHING, 0, &Smoothing, 0);
    if (!Smoothing)
    {
        skip("Font smoothing is off\n");
        return;
    }
    OleInitialize(NULL);
    InitHost();
    Document = CreateDocument();
    if (!Document)
        goto Done;
    IHTMLDocument2_QueryInterface(Document, &IID_IOleObject, (VOID **)&Object);
    IHTMLDocument2_QueryInterface(Document, &IID_IOleDocument, (VOID **)&OleDocument);
    ok(Object && OleDocument, "missing view interfaces\n");
    if (!Object || !OleDocument)
        goto Release;
    IOleObject_SetClientSite(Object, &g_Host.IOleClientSite);
    hr = IOleObject_SetExtent(Object, DVASPECT_CONTENT, &Extent);
    ok(hr == S_OK, "SetExtent returned %08lx\n", hr);
    hr = IOleDocument_CreateView(OleDocument, &g_Host.IOleInPlaceSite, NULL, 0, &View);
    ok(hr == S_OK && View, "CreateView returned %08lx\n", hr);
    if (!View)
        goto Release;
    IOleDocumentView_SetRect(View, &Rect);
    hr = IOleDocumentView_Show(View, TRUE);
    ok(hr == S_OK, "Show returned %08lx\n", hr);
    Window = GetWindow(g_Host.Window, GW_CHILD);
    ok(Window != NULL, "the view has no window\n");

    for (Index = 0; Index < ARRAYSIZE(Sizes); Index++)
        sprintf(Page + strlen(Page), "<div style=\"height:40px;overflow:hidden;font:%dpx Arial\">The quick brown fox jumps over</div>",
                Sizes[Index]);
    strcat(Page, "</body></html>");
    LoadText(Document, Page);
    CountTextPixels(Document, Window, ARRAYSIZE(Sizes), Text, Between);
    while (!Text[0])
    {
        WaitMessage_();
        Pump();
        CountTextPixels(Document, Window, ARRAYSIZE(Sizes), Text, Between);
    }
    for (Index = 0; Index < ARRAYSIZE(Sizes); Index++)
    {
        trace("%d px: %d pixels of text, %d of them smoothed\n", Sizes[Index], Text[Index], Between[Index]);
        ok(Text[Index] > 300, "%d px: only %d pixels of text\n", Sizes[Index], Text[Index]);
        ok(Between[Index] > Text[Index] / 4, "%d px: %d of %d pixels are smoothed\n", Sizes[Index], Between[Index], Text[Index]);
    }
    IOleDocumentView_Show(View, FALSE);

Release:
    if (View)
        IOleDocumentView_Release(View);
    if (OleDocument)
        IOleDocument_Release(OleDocument);
    if (Object)
    {
        IOleObject_Close(Object, OLECLOSE_NOSAVE);
        IOleObject_SetClientSite(Object, NULL);
        IOleObject_Release(Object);
    }
    IHTMLDocument2_Release(Document);
Done:
    OleUninitialize();
}

/* Rows of 40 pixels; the text fields of a page can be windows of their own, so this reads the painted window */
static VOID CountPaintedPixels(HWND Window, INT Rows, INT *Painted)
{
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), 400, -40 * Rows, 1, 32, BI_RGB } };
    BYTE *Bits = NULL;
    HDC Source = GetDC(Window), Dc = CreateCompatibleDC(NULL);
    HBITMAP Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (VOID **)&Bits, NULL, 0);
    HGDIOBJ Old;
    INT Index;

    ZeroMemory(Painted, Rows * sizeof(*Painted));
    ok(Bitmap != NULL, "CreateDIBSection failed with %lu\n", GetLastError());
    if (Bitmap)
    {
        Old = SelectObject(Dc, Bitmap);
        RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW | RDW_ALLCHILDREN);
        BitBlt(Dc, 0, 0, 400, 40 * Rows, Source, 0, 0, SRCCOPY);
        GdiFlush();
        for (Index = 0; Index < 400 * 40 * 4 * Rows; Index += 4)
        {
            if (Bits[Index] != 255 || Bits[Index + 1] != 255 || Bits[Index + 2] != 255)
                Painted[Index / (400 * 40 * 4)]++;
        }
        SelectObject(Dc, Old);
        DeleteObject(Bitmap);
    }
    DeleteDC(Dc);
    ReleaseDC(Window, Source);
}

START_TEST(DocumentTextareaScroll)
{
    static const struct { PCSTR Markup; BOOL Drawn; PCSTR What; } Rows[] =
    {
        { "<textarea style=\"overflow:hidden\"></textarea>", FALSE, "empty, overflow hidden" },
        { "<textarea style=\"overflow:auto\"></textarea>", FALSE, "empty, overflow auto" },
        { "<textarea style=\"overflow:auto\"> \n \n \n \n \n </textarea>", TRUE, "six lines, overflow auto" },
        { "<textarea style=\"overflow:hidden\"> \n \n \n \n \n </textarea>", FALSE, "six lines, overflow hidden" },
        { "<textarea style=\"overflow:hidden;color:#000\" placeholder=\"The quick brown fox\"></textarea>", TRUE, "placeholder" },
        { "<textarea style=\"overflow:hidden;color:#000\" placeholder=\"The quick brown fox\"> </textarea>", FALSE, "placeholder and text" },
        { "<p>The quick brown fox</p>", TRUE, "plain text" },
    };
    SIZEL Extent = { 400 * 2540 / 96, 300 * 2540 / 96 };
    IHTMLDocument2 *Document;
    IOleObject *Object = NULL;
    IOleDocument *OleDocument = NULL;
    IOleDocumentView *View = NULL;
    RECT Rect = { 0, 0, 400, 300 };
    INT Index, Painted[ARRAYSIZE(Rows)];
    CHAR Page[2048] = "<!DOCTYPE html><html><head><meta http-equiv=\"X-UA-Compatible\" content=\"IE=edge\"><style>"
                      "body{margin:0;border:0;overflow:hidden;background:#fff}div{height:40px;overflow:hidden}p{margin:0}"
                      "textarea{display:block;width:300px;height:36px;margin:0;border:0;padding:0;resize:none;outline:0;"
                      "font:14px Arial;color:#fff;background:#fff}</style></head><body>";
    HWND Window;
    HRESULT hr;

    OleInitialize(NULL);
    InitHost();
    ShowWindow(g_Host.Window, SW_SHOWNOACTIVATE);
    Document = CreateDocument();
    if (!Document)
        goto Done;
    IHTMLDocument2_QueryInterface(Document, &IID_IOleObject, (VOID **)&Object);
    IHTMLDocument2_QueryInterface(Document, &IID_IOleDocument, (VOID **)&OleDocument);
    ok(Object && OleDocument, "missing view interfaces\n");
    if (!Object || !OleDocument)
        goto Release;
    IOleObject_SetClientSite(Object, &g_Host.IOleClientSite);
    hr = IOleObject_SetExtent(Object, DVASPECT_CONTENT, &Extent);
    ok(hr == S_OK, "SetExtent returned %08lx\n", hr);
    hr = IOleDocument_CreateView(OleDocument, &g_Host.IOleInPlaceSite, NULL, 0, &View);
    ok(hr == S_OK && View, "CreateView returned %08lx\n", hr);
    if (!View)
        goto Release;
    IOleDocumentView_SetRect(View, &Rect);
    hr = IOleDocumentView_Show(View, TRUE);
    ok(hr == S_OK, "Show returned %08lx\n", hr);
    Window = GetWindow(g_Host.Window, GW_CHILD);
    ok(Window != NULL, "the view has no window\n");

    for (Index = 0; Index < ARRAYSIZE(Rows); Index++)
        sprintf(Page + strlen(Page), "<div>%s</div>", Rows[Index].Markup);
    strcat(Page, "</body></html>");
    LoadText(Document, Page);
    CountPaintedPixels(Window, ARRAYSIZE(Rows), Painted);
    while (!Painted[ARRAYSIZE(Rows) - 1])
    {
        WaitMessage_();
        Pump();
        CountPaintedPixels(Window, ARRAYSIZE(Rows), Painted);
    }
    for (Index = 0; Index < ARRAYSIZE(Rows); Index++)
    {
        ok((Painted[Index] != 0) == Rows[Index].Drawn, "%s: %d pixels are drawn\n", Rows[Index].What, Painted[Index]);
    }
    IOleDocumentView_Show(View, FALSE);
    ShowWindow(g_Host.Window, SW_HIDE);

Release:
    if (View)
        IOleDocumentView_Release(View);
    if (OleDocument)
        IOleDocument_Release(OleDocument);
    if (Object)
    {
        IOleObject_Close(Object, OLECLOSE_NOSAVE);
        IOleObject_SetClientSite(Object, NULL);
        IOleObject_Release(Object);
    }
    IHTMLDocument2_Release(Document);
Done:
    OleUninitialize();
}

/* The pixels of a row in green, blue, light blue and any other color but white */
static VOID CountRowColors(HWND Window, INT Rows, INT (*Counts)[4])
{
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), 400, -40 * Rows, 1, 32, BI_RGB } };
    DWORD *Bits = NULL;
    HDC Source = GetDC(Window), Dc = CreateCompatibleDC(NULL);
    HBITMAP Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (VOID **)&Bits, NULL, 0);
    HGDIOBJ Old;
    INT Index;

    ZeroMemory(Counts, Rows * sizeof(*Counts));
    ok(Bitmap != NULL, "CreateDIBSection failed with %lu\n", GetLastError());
    if (Bitmap)
    {
        Old = SelectObject(Dc, Bitmap);
        RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW | RDW_ALLCHILDREN);
        BitBlt(Dc, 0, 0, 400, 40 * Rows, Source, 0, 0, SRCCOPY);
        GdiFlush();
        for (Index = 0; Index < 400 * 40 * Rows; Index++)
        {
            DWORD Color = Bits[Index] & 0xFFFFFF;

            if (Color != 0xFFFFFF)
                Counts[Index / (400 * 40)][Color == 0x00FF00 ? 0 : Color == 0x0000FF ? 1 : Color == 0xABCDEF ? 2 : 3]++;
        }
        SelectObject(Dc, Old);
        DeleteObject(Bitmap);
    }
    DeleteDC(Dc);
    ReleaseDC(Window, Source);
}

static SIZE MeasureArial(INT Height, PCSTR Text)
{
    HDC Dc = GetDC(NULL);
    HFONT Font = CreateFontA(-Height, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, 0, 0, "Arial");
    HGDIOBJ Old = SelectObject(Dc, Font);
    SIZE Size = { 0 };

    ok(GetTextExtentPoint32A(Dc, Text, (INT)strlen(Text), &Size), "GetTextExtentPoint32 failed with %lu\n", GetLastError());
    SelectObject(Dc, Old);
    DeleteObject(Font);
    ReleaseDC(NULL, Dc);
    return Size;
}

START_TEST(DocumentFormFields)
{
    static const struct { PCSTR Markup; INT Green, Blue, Light; PCSTR What; } Rows[] =
    {
        { "<span><input type=submit value=\"Google Search\" style=\"height:30px;color:#0f0\"></span>", -1, 0, 0, "button in a frame" },
        { "<input type=submit value=\"\" style=\"width:100px;height:30px;padding:5px\">", 3000, 0, 0, "padding inside of a button" },
        { "<button style=\"width:100px;height:30px\"></button>", 3000, 0, 0, "button element" },
        { "<input class=t value=\"The quick brown fox\" style=\"background:#abcdef;color:#abcdef\">", 0, 0, 3000, "text box colors" },
        { "<span style=\"background:#abcdef\"><input class=t value=\"The quick brown fox\" style=\"background:transparent;color:#abcdef\"></span>", 0, 0, 3000, "clear text box" },
        { "<input class=t value=\"The quick brown fox\" style=\"height:auto;background:#0f0;color:#0f0;font-size:20px;line-height:20px\">", -2, 0, 0, "text box height" },
        { "<p>The quick brown fox</p>" },
    };
    SIZEL Extent = { 400 * 2540 / 96, 300 * 2540 / 96 };
    IHTMLDocument2 *Document;
    IOleObject *Object = NULL;
    IOleDocument *OleDocument = NULL;
    IOleDocumentView *View = NULL;
    RECT Rect = { 0, 0, 400, 300 };
    INT Index, Counts[ARRAYSIZE(Rows)][4];
    CHAR Page[2048] = "<!DOCTYPE html><html><head><meta http-equiv=\"X-UA-Compatible\" content=\"IE=edge\"><style>"
                      "body{margin:0;border:0;overflow:hidden;background:#fff}div{height:40px;overflow:hidden}p{margin:0;color:#000}"
                      "span{display:inline-block;height:30px;background:#00f;vertical-align:top}"
                      "input,button{border:0;margin:0;padding:0;outline:0;vertical-align:top;font:14px Arial;background:#0f0}"
                      ".t{width:100px;height:30px}</style></head><body>";
    HWND Window;
    HRESULT hr;

    OleInitialize(NULL);
    InitHost();
    ShowWindow(g_Host.Window, SW_SHOWNOACTIVATE);
    Document = CreateDocument();
    if (!Document)
        goto Done;
    IHTMLDocument2_QueryInterface(Document, &IID_IOleObject, (VOID **)&Object);
    IHTMLDocument2_QueryInterface(Document, &IID_IOleDocument, (VOID **)&OleDocument);
    ok(Object && OleDocument, "missing view interfaces\n");
    if (!Object || !OleDocument)
        goto Release;
    IOleObject_SetClientSite(Object, &g_Host.IOleClientSite);
    hr = IOleObject_SetExtent(Object, DVASPECT_CONTENT, &Extent);
    ok(hr == S_OK, "SetExtent returned %08lx\n", hr);
    hr = IOleDocument_CreateView(OleDocument, &g_Host.IOleInPlaceSite, NULL, 0, &View);
    ok(hr == S_OK && View, "CreateView returned %08lx\n", hr);
    if (!View)
        goto Release;
    IOleDocumentView_SetRect(View, &Rect);
    hr = IOleDocumentView_Show(View, TRUE);
    ok(hr == S_OK, "Show returned %08lx\n", hr);
    Window = GetWindow(g_Host.Window, GW_CHILD);
    ok(Window != NULL, "the view has no window\n");

    for (Index = 0; Index < ARRAYSIZE(Rows); Index++)
        sprintf(Page + strlen(Page), "<div>%s</div>", Rows[Index].Markup);
    strcat(Page, "</body></html>");
    LoadText(Document, Page);
    CountRowColors(Window, ARRAYSIZE(Rows), Counts);
    while (!Counts[ARRAYSIZE(Rows) - 1][3])
    {
        WaitMessage_();
        Pump();
        CountRowColors(Window, ARRAYSIZE(Rows), Counts);
    }
    for (Index = 0; Index < ARRAYSIZE(Rows) - 1; Index++)
    {
        INT Green = Rows[Index].Green == -1 ? 30 * MeasureArial(14, "Google Search").cx :
                    Rows[Index].Green == -2 ? 100 * MeasureArial(20, "The quick brown fox").cy : Rows[Index].Green;

        /* Windows 11 lays text out with fractional widths, GDI with whole ones */
        if (Rows[Index].Green == -1 && Counts[Index][0] % 30 == 0 && abs(Counts[Index][0] - Green) <= 2 * 30)
            Green = Counts[Index][0];
        ok(Counts[Index][0] == Green && Counts[Index][1] == Rows[Index].Blue && Counts[Index][2] == Rows[Index].Light &&
           Counts[Index][3] == 0, "%s: %d green instead of %d, %d blue, %d light, %d other\n", Rows[Index].What,
           Counts[Index][0], Green, Counts[Index][1], Counts[Index][2], Counts[Index][3]);
    }
    IOleDocumentView_Show(View, FALSE);
    ShowWindow(g_Host.Window, SW_HIDE);

Release:
    if (View)
        IOleDocumentView_Release(View);
    if (OleDocument)
        IOleDocument_Release(OleDocument);
    if (Object)
    {
        IOleObject_Close(Object, OLECLOSE_NOSAVE);
        IOleObject_SetClientSite(Object, NULL);
        IOleObject_Release(Object);
    }
    IHTMLDocument2_Release(Document);
Done:
    OleUninitialize();
}

static VOID ClickAt(HWND Window, INT X, INT Y)
{
    POINT Point = { X, Y };
    HWND Child = ChildWindowFromPointEx(Window, Point, CWP_SKIPINVISIBLE), Parent = Window;

    while (Child && Child != Parent)
    {
        MapWindowPoints(Parent, Child, &Point, 1);
        Parent = Child;
        Child = ChildWindowFromPointEx(Parent, Point, CWP_SKIPINVISIBLE);
    }
    SendMessageW(Parent, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(Point.x, Point.y));
    SendMessageW(Parent, WM_LBUTTONUP, 0, MAKELPARAM(Point.x, Point.y));
}

static VOID CheckFocusLog(IHTMLDocument2 *Document, LPCWSTR Expected, PCSTR What)
{
    BSTR Title = NULL;
    HRESULT hr;

    Pump();
    hr = Exec(Document, L"setTimeout(function () { document.title = log + '.'; log = ''; }, 0)");
    ok(hr == S_OK, "%s: the script returned %08lx\n", What, hr);
    while (hr == S_OK)
    {
        SysFreeString(Title);
        Title = NULL;
        IHTMLDocument2_get_title(Document, &Title);
        if (Title && wcschr(Title, L'.'))
            break;
        WaitMessage_();
        Pump();
    }
    if (Expected)
        ok(Title && !wcscmp(Title, Expected), "%s: %ls instead of %ls\n", What, Title, Expected);
    SysFreeString(Title);
    Exec(Document, L"document.title = ''");
}

START_TEST(DocumentFieldFocus)
{
    static const CHAR Page[] =
        "<!DOCTYPE html><html><head><meta http-equiv=\"X-UA-Compatible\" content=\"IE=edge\"><title></title><style>"
        "body{margin:0;border:0;overflow:hidden}div{height:40px}input{margin:0;width:100px;height:30px}</style>"
        "<script>var log = ''; function note(e) { log += (e.type === 'focus' ? '+' : '-') + e.target.id; }</script></head><body>"
        "<div><input id=a onfocus='note(event)' onblur='note(event)'></div>"
        "<div><input id=b onfocus='note(event)' onblur='note(event)'></div>"
        "<div><input id=c type=checkbox onfocus='note(event)' onblur='note(event)'></div></body></html>";
    SIZEL Extent = { 400 * 2540 / 96, 300 * 2540 / 96 };
    IHTMLDocument2 *Document;
    IOleObject *Object = NULL;
    IOleDocument *OleDocument = NULL;
    IOleDocumentView *View = NULL;
    RECT Rect = { 0, 0, 400, 300 };
    HWND Window;
    HRESULT hr;

    OleInitialize(NULL);
    InitHost();
    g_Host.WithInPlaceFrame = TRUE;
    ShowWindow(g_Host.Window, SW_SHOW);
    Document = CreateDocument();
    if (!Document)
        goto Done;
    IHTMLDocument2_QueryInterface(Document, &IID_IOleObject, (VOID **)&Object);
    IHTMLDocument2_QueryInterface(Document, &IID_IOleDocument, (VOID **)&OleDocument);
    ok(Object && OleDocument, "missing view interfaces\n");
    if (!Object || !OleDocument)
        goto Release;
    IOleObject_SetClientSite(Object, &g_Host.IOleClientSite);
    IOleObject_SetExtent(Object, DVASPECT_CONTENT, &Extent);
    hr = IOleDocument_CreateView(OleDocument, &g_Host.IOleInPlaceSite, NULL, 0, &View);
    ok(hr == S_OK && View, "CreateView returned %08lx\n", hr);
    if (!View)
        goto Release;
    IOleDocumentView_SetRect(View, &Rect);
    hr = IOleDocumentView_Show(View, TRUE);
    ok(hr == S_OK, "Show returned %08lx\n", hr);
    Window = GetWindow(g_Host.Window, GW_CHILD);
    LoadText(Document, Page);
    UpdateWindow(Window);
    SetActiveWindow(g_Host.Window);
    /* Windows 11 may focus the first field when the window is activated */
    CheckFocusLog(Document, NULL, "load");

    ClickAt(Window, 50, 15);
    CheckFocusLog(Document, L"+a.", "click in a text box");
    ClickAt(Window, 50, 15);
    CheckFocusLog(Document, L".", "second click in the text box");
    ClickAt(Window, 50, 55);
    CheckFocusLog(Document, L"-a+b.", "click in another text box");
    ClickAt(Window, 50, 95);
    CheckFocusLog(Document, L"-b+c.", "click on a check box");
    SetFocus(g_Host.Window);
    CheckFocusLog(Document, L"-c.", "focus outside of the document");

    IOleDocumentView_Show(View, FALSE);
    ShowWindow(g_Host.Window, SW_HIDE);

Release:
    if (View)
        IOleDocumentView_Release(View);
    if (OleDocument)
        IOleDocument_Release(OleDocument);
    if (Object)
    {
        IOleObject_Close(Object, OLECLOSE_NOSAVE);
        IOleObject_SetClientSite(Object, NULL);
        IOleObject_Release(Object);
    }
    IHTMLDocument2_Release(Document);
Done:
    OleUninitialize();
}

static LONG BoxScrollTop(IHTMLDocument2 *Document, LPCWSTR Id)
{
    IHTMLDocument3 *Document3 = NULL;
    IHTMLElement *Element = NULL;
    IHTMLElement2 *Element2 = NULL;
    BSTR Name = SysAllocString(Id);
    LONG Top = -1;

    IHTMLDocument2_QueryInterface(Document, &IID_IHTMLDocument3, (VOID **)&Document3);
    if (Document3)
    {
        IHTMLDocument3_getElementById(Document3, Name, &Element);
        IHTMLDocument3_Release(Document3);
    }
    SysFreeString(Name);
    if (Element)
    {
        IHTMLElement_QueryInterface(Element, &IID_IHTMLElement2, (VOID **)&Element2);
        IHTMLElement_Release(Element);
    }
    if (Element2)
    {
        IHTMLElement2_get_scrollTop(Element2, &Top);
        IHTMLElement2_Release(Element2);
    }
    return Top;
}

START_TEST(DocumentLoadScroll)
{
#define SCROLL_PAGE \
        "<!DOCTYPE html><html><head><meta http-equiv='X-UA-Compatible' content='IE=edge'><title>s</title></head>" \
        "<body style='margin:0'><div id='b' style='height:100px;overflow:auto'><div style='height:500px'></div></div>" \
        "<div style='height:3000px'></div>"
    static const CHAR PlainPage[] = SCROLL_PAGE "</body></html>";
    static const CHAR Page[] = SCROLL_PAGE "<script>document.getElementById('b').scrollTop = 60; window.scrollTo(0, 40);"
        "</script></body></html>";
    IHTMLDocument2 *Document;
    IOleObject *Object = NULL;
    RECT Rect = { 0, 0, 300, 300 };
    LONG Top;
    HRESULT hr;

    OleInitialize(NULL);
    InitHost();
    Document = CreateDocument();
    if (!Document)
        goto Done;
    IHTMLDocument2_QueryInterface(Document, &IID_IOleObject, (VOID **)&Object);
    ok(Object != NULL, "no IOleObject\n");
    if (!Object)
        goto Release;
    IOleObject_SetClientSite(Object, &g_Host.IOleClientSite);
    ShowWindow(g_Host.Window, SW_SHOWNOACTIVATE);
    hr = IOleObject_DoVerb(Object, OLEIVERB_INPLACEACTIVATE, NULL, &g_Host.IOleClientSite, 0, g_Host.Window, &Rect);
    ok(hr == S_OK, "DoVerb returned %08lx\n", hr);
    LoadText(Document, Page);
    /* the view shows the loaded page only after the script engine has answered once more */
    Exec(Document, L"document.title = 'loaded'");
    Pump();
    Top = BoxScrollTop(Document, L"b");
    ok(Top == 60, "the box is scrolled to %ld\n", Top);
    Top = ScrollTop(Document);
    ok(Top == 40, "the page is scrolled to %ld\n", Top);
    hr = Exec(Document, L"document.getElementById('b').scrollTop = 70");
    ok(hr == S_OK, "scrollTop returned %08lx\n", hr);
    Top = BoxScrollTop(Document, L"b");
    ok(Top == 70, "the box is scrolled to %ld\n", Top);
    LoadText(Document, PlainPage);
    Exec(Document, L"document.title = 'loaded'");
    Pump();
    Top = BoxScrollTop(Document, L"b");
    ok(Top == 0, "the box of another page is scrolled to %ld\n", Top);
    Top = ScrollTop(Document);
    ok(Top == 0, "another page is scrolled to %ld\n", Top);
    IOleObject_Close(Object, OLECLOSE_NOSAVE);
Release:
    if (Object)
        IOleObject_Release(Object);
    IHTMLDocument2_Release(Document);
Done:
    OleUninitialize();
}

START_TEST(DocumentDispatchEx)
{
    IHTMLDocument2 *Document;
    IHTMLWindow2 *Window = NULL;
    IDispatchEx *Dispatch = NULL, *Parent = NULL;
    IUnknown *Namespace = NULL;
    HRESULT hr;

    OleInitialize(NULL);
    Document = CreateDocument();
    if (!Document)
        goto Done;
    LoadText(Document, Page);
    hr = Exec(Document, L"document.lntExpando = 1; window.lntWindowExpando = 2");
    ok(hr == S_OK, "execScript returned %08lx\n", hr);

    IHTMLDocument2_QueryInterface(Document, &IID_IDispatchEx, (VOID **)&Dispatch);
    ok(Dispatch != NULL, "the document has no IDispatchEx\n");
    if (Dispatch)
    {
        CheckDispatchEx(Dispatch, L"title", L"lntExpando", "document");
        hr = IDispatchEx_GetNameSpaceParent(Dispatch, &Namespace);
        IHTMLDocument2_get_parentWindow(Document, &Window);
        ok(hr == S_OK && Namespace, "document GetNameSpaceParent returned %08lx %p\n", hr, Namespace);
        if (Namespace && Window)
        {
            IUnknown *A = NULL, *B = NULL;
            IUnknown_QueryInterface(Namespace, &IID_IUnknown, (VOID **)&A);
            IHTMLWindow2_QueryInterface(Window, &IID_IUnknown, (VOID **)&B);
            ok(A == B, "the document's namespace parent is not its window\n");
            if (A)
                IUnknown_Release(A);
            if (B)
                IUnknown_Release(B);
        }
        if (Namespace)
            IUnknown_Release(Namespace);
        IDispatchEx_Release(Dispatch);
    }
    if (Window)
    {
        hr = IHTMLWindow2_QueryInterface(Window, &IID_IDispatchEx, (VOID **)&Parent);
        ok(hr == S_OK, "the window has no IDispatchEx\n");
        if (Parent)
        {
            CheckDispatchEx(Parent, L"document", L"lntWindowExpando", "window");
            Namespace = (IUnknown *)(ULONG_PTR)0xdead;
            hr = IDispatchEx_GetNameSpaceParent(Parent, &Namespace);
            ok(hr == S_OK && !Namespace, "window GetNameSpaceParent returned %08lx %p\n", hr, Namespace);
            IDispatchEx_Release(Parent);
        }
        IHTMLWindow2_Release(Window);
    }
    IHTMLDocument2_Release(Document);
Done:
    OleUninitialize();
}

/* ---------------- put_URL and the navigation bind callback ---------------- */

START_TEST(DocumentNavigateUrl)
{
    IHTMLDocument2 *Document;
    IOleObject *Object = NULL;
    BSTR Url;
    HRESULT hr;

    OleInitialize(NULL);
    InitHost();
    Document = CreateDocument();
    if (!Document)
        goto Done;
    IHTMLDocument2_QueryInterface(Document, &IID_IOleObject, (VOID **)&Object);
    if (Object)
        IOleObject_SetClientSite(Object, &g_Host.IOleClientSite);
    LoadText(Document, Page);

    Url = SysAllocString(L"http://lntweb.invalid/next.htm");
    hr = IHTMLDocument2_put_URL(Document, Url);
    SysFreeString(Url);
    ok(hr == S_OK, "put_URL returned %08lx\n", hr);
    WaitNavigation();
    ok(g_Host.Navigations == 1, "the frame was asked to navigate %ld times\n", g_Host.Navigations);
    ok(!wcscmp(g_Host.NavigatedTo, L"http://lntweb.invalid/next.htm"), "the frame navigated to %ls\n", g_Host.NavigatedTo);
    ok(g_Host.Priority == S_OK && g_Host.PriorityValue == THREAD_PRIORITY_NORMAL,
       "IBindStatusCallback::GetPriority returned %08lx priority %ld\n", g_Host.Priority, g_Host.PriorityValue);

    if (Object)
    {
        IOleObject_SetClientSite(Object, NULL);
        IOleObject_Release(Object);
    }
    IHTMLDocument2_Release(Document);
Done:
    OleUninitialize();
}

/* ---------------- aggregation, refresh and the caller's bind callback ---------------- */

typedef struct
{
    IUnknown IUnknown;
    LONG Refs;
    IUnknown *Inner;
} OUTER;

static HRESULT WINAPI OuterQI(IUnknown *iface, REFIID Iid, VOID **Object)
{
    OUTER *This = CONTAINING_RECORD(iface, OUTER, IUnknown);

    if (IsEqualIID(Iid, &IID_IUnknown))
    {
        *Object = iface;
        IUnknown_AddRef(iface);
        return S_OK;
    }
    if (This->Inner)
        return IUnknown_QueryInterface(This->Inner, Iid, Object);
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI OuterAddRef(IUnknown *iface)
{
    return InterlockedIncrement(&CONTAINING_RECORD(iface, OUTER, IUnknown)->Refs);
}

static ULONG WINAPI OuterRelease(IUnknown *iface)
{
    return InterlockedDecrement(&CONTAINING_RECORD(iface, OUTER, IUnknown)->Refs);
}

static const IUnknownVtbl OuterVtbl = { OuterQI, OuterAddRef, OuterRelease };

START_TEST(DocumentAggregation)
{
    OUTER Outer = { { &OuterVtbl }, 1, NULL };
    IHTMLDocument2 *Document = NULL;
    IUnknown *Unknown = NULL;
    LONG Before;
    HRESULT hr;

    OleInitialize(NULL);
    hr = CoCreateInstance(&CLSID_HTMLDocument, &Outer.IUnknown, CLSCTX_INPROC_SERVER, &IID_IUnknown, (VOID **)&Outer.Inner);
    ok(hr == S_OK && Outer.Inner, "aggregated CoCreateInstance(CLSID_HTMLDocument) returned %08lx %p\n", hr, Outer.Inner);
    if (!Outer.Inner)
        goto Done;
    ok(Outer.Inner != &Outer.IUnknown, "the inner unknown is the outer one\n");

    hr = IUnknown_QueryInterface(Outer.Inner, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK && Document, "inner QueryInterface(IHTMLDocument2) returned %08lx\n", hr);
    if (Document)
    {
        ok(Outer.Refs == 2, "the outer object holds %ld references after an inner QueryInterface\n", Outer.Refs);
        hr = IHTMLDocument2_QueryInterface(Document, &IID_IUnknown, (VOID **)&Unknown);
        ok(hr == S_OK && Unknown == &Outer.IUnknown, "IHTMLDocument2::QueryInterface(IUnknown) gave %p, expected the outer %p\n",
           Unknown, &Outer.IUnknown);
        if (Unknown)
            IUnknown_Release(Unknown);
        Before = Outer.Refs;
        IHTMLDocument2_AddRef(Document);
        ok(Outer.Refs == Before + 1, "IHTMLDocument2::AddRef did not reach the outer object (%ld, %ld)\n", Before, Outer.Refs);
        IHTMLDocument2_Release(Document);
        ok(Outer.Refs == Before, "IHTMLDocument2::Release did not reach the outer object\n");
        Unknown = NULL;
        hr = IHTMLDocument2_QueryInterface(Document, &IID_IOleObject, (VOID **)&Unknown);
        ok(hr == S_OK && Unknown, "QueryInterface(IOleObject) through the outer object returned %08lx\n", hr);
        if (Unknown)
            IUnknown_Release(Unknown);
        IHTMLDocument2_Release(Document);
    }
    ok(IUnknown_Release(Outer.Inner) == 0, "the inner unknown still has references\n");
    ok(Outer.Refs == 1, "the outer object was left with %ld references\n", Outer.Refs);
Done:
    OleUninitialize();
}

START_TEST(DocumentRefresh)
{
    IHTMLDocument2 *Document;
    IOleCommandTarget *Target = NULL;
    HRESULT hr;

    OleInitialize(NULL);
    Document = CreateDocument();
    if (!Document)
        goto Done;
    LoadText(Document, Page);
    Exec(Document, L"document.title = 'changed'");
    ok(TitleIs(Document, L"changed"), "the script did not change the title\n");
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IOleCommandTarget, (VOID **)&Target);
    ok(hr == S_OK && Target, "QueryInterface(IOleCommandTarget) returned %08lx\n", hr);
    if (Target)
    {
        hr = IOleCommandTarget_Exec(Target, NULL, OLECMDID_REFRESH, OLECMDEXECOPT_DONTPROMPTUSER, NULL, NULL);
        ok(hr == S_OK, "Exec(OLECMDID_REFRESH) returned %08lx\n", hr);
        WaitComplete((IUnknown *)Document);
        ok(TitleIs(Document, L"ole"), "the refreshed page did not come back to its original title\n");
        IOleCommandTarget_Release(Target);
    }
    IHTMLDocument2_Release(Document);
Done:
    OleUninitialize();
}

typedef struct
{
    IBindStatusCallback IBindStatusCallback;
    LONG Started;
    LONG Stopped;
    HRESULT StopResult;
    LONG Data;
} CALLER_CALLBACK;

static CALLER_CALLBACK g_Caller;

static HRESULT WINAPI CallerQI(IBindStatusCallback *iface, REFIID Iid, VOID **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IBindStatusCallback))
    {
        *Object = iface;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI CallerAddRef(IBindStatusCallback *iface) { return 2; }
static ULONG WINAPI CallerRelease(IBindStatusCallback *iface) { return 1; }

static HRESULT WINAPI CallerOnStartBinding(IBindStatusCallback *iface, DWORD Reserved, IBinding *Binding)
{
    g_Caller.Started++;
    return S_OK;
}

static HRESULT WINAPI CallerGetPriority(IBindStatusCallback *iface, LONG *Priority) { return E_NOTIMPL; }
static HRESULT WINAPI CallerOnLowResource(IBindStatusCallback *iface, DWORD Reserved) { return S_OK; }
static HRESULT WINAPI CallerOnProgress(IBindStatusCallback *iface, ULONG Progress, ULONG Max, ULONG Status, LPCWSTR Text) { return S_OK; }

static HRESULT WINAPI CallerOnStopBinding(IBindStatusCallback *iface, HRESULT Result, LPCWSTR Error)
{
    g_Caller.Stopped++;
    g_Caller.StopResult = Result;
    return S_OK;
}

static HRESULT WINAPI CallerGetBindInfo(IBindStatusCallback *iface, DWORD *Flags, BINDINFO *Info) { return E_NOTIMPL; }

static HRESULT WINAPI CallerOnDataAvailable(IBindStatusCallback *iface, DWORD Flags, DWORD Size, FORMATETC *Format, STGMEDIUM *Medium)
{
    g_Caller.Data++;
    return S_OK;
}

static HRESULT WINAPI CallerOnObjectAvailable(IBindStatusCallback *iface, REFIID Iid, IUnknown *Object) { return S_OK; }

static const IBindStatusCallbackVtbl CallerVtbl = {
    CallerQI, CallerAddRef, CallerRelease, CallerOnStartBinding, CallerGetPriority, CallerOnLowResource,
    CallerOnProgress, CallerOnStopBinding, CallerGetBindInfo, CallerOnDataAvailable, CallerOnObjectAvailable };

START_TEST(DocumentBindCallback)
{
    IHTMLDocument2 *Document;
    IPersistMoniker *Persist = NULL;
    IOleObject *Object = NULL;
    IOleClientSite *Site = NULL;
    IBindStatusCallback *Previous = NULL;
    IBindCtx *Context = NULL;
    IMoniker *Moniker;
    WCHAR Path[MAX_PATH];
    HRESULT hr;

    OleInitialize(NULL);
    InitHost();
    g_Caller.IBindStatusCallback.lpVtbl = &CallerVtbl;
    Document = CreateDocument();
    if (!Document)
        goto Done;
    ok(TempFile(Path, L"lntweb-bind.htm", Page), "cannot write the page\n");
    Moniker = UrlMoniker(Path);
    ok(Moniker != NULL, "cannot create the URL moniker\n");
    hr = CreateBindCtx(0, &Context);
    ok(hr == S_OK, "CreateBindCtx returned %08lx\n", hr);
    if (Context)
    {
        hr = RegisterBindStatusCallback(Context, &g_Caller.IBindStatusCallback, &Previous, 0);
        ok(hr == S_OK, "RegisterBindStatusCallback returned %08lx\n", hr);
        if (Previous)
            IBindStatusCallback_Release(Previous);
        hr = IBindCtx_RegisterObjectParam(Context, (LPOLESTR)SZ_HTML_CLIENTSITE_OBJECTPARAM, (IUnknown *)&g_Host.IOleClientSite);
        ok(hr == S_OK, "RegisterObjectParam returned %08lx\n", hr);
    }
    IHTMLDocument2_QueryInterface(Document, &IID_IPersistMoniker, (VOID **)&Persist);
    IHTMLDocument2_QueryInterface(Document, &IID_IOleObject, (VOID **)&Object);
    ok(Persist && Object, "the document has no IPersistMoniker or IOleObject\n");
    if (Persist && Object && Moniker && Context)
    {
        hr = IPersistMoniker_Load(Persist, FALSE, Moniker, Context, 0);
        ok(hr == S_OK, "IPersistMoniker::Load returned %08lx\n", hr);
        hr = IOleObject_GetClientSite(Object, &Site);
        ok(hr == S_OK && Site == &g_Host.IOleClientSite,
           "the client site from SZ_HTML_CLIENTSITE_OBJECTPARAM was not used (%08lx %p) (not confirmed on Windows 11)\n", hr, Site);
        WaitComplete((IUnknown *)Document);
        ok(TitleIs(Document, L"ole"), "the page loaded through the moniker has the wrong title\n");
        ok(g_Caller.Started == 1, "the caller's OnStartBinding was called %ld times (not confirmed on Windows 11)\n", g_Caller.Started);
        ok(g_Caller.Stopped == 1 && g_Caller.StopResult == S_OK,
           "the caller's OnStopBinding was called %ld times with %08lx (not confirmed on Windows 11)\n", g_Caller.Stopped,
           g_Caller.StopResult);
        IOleObject_SetClientSite(Object, NULL);
    }
    if (Object)
        IOleObject_Release(Object);
    if (Persist)
        IPersistMoniker_Release(Persist);
    if (Context)
    {
        RevokeBindStatusCallback(Context, &g_Caller.IBindStatusCallback);
        IBindCtx_Release(Context);
    }
    if (Moniker)
        IMoniker_Release(Moniker);
    DeleteFileW(Path);
    IHTMLDocument2_Release(Document);
Done:
    OleUninitialize();
}

typedef struct
{
    IOleClientSite IOleClientSite;
    IDocHostShowUI IDocHostShowUI;
    LONG Messages;
    WCHAR Text[512];
    UINT Type;
    LRESULT Answer;
} SHOWUI_SITE;

static SHOWUI_SITE g_ShowSite;

static HRESULT ShowSiteQuery(REFIID Iid, VOID **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IOleClientSite))
        *Object = &g_ShowSite.IOleClientSite;
    else if (IsEqualIID(Iid, &IID_IDocHostShowUI))
        *Object = &g_ShowSite.IDocHostShowUI;
    else
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }
    return S_OK;
}

static HRESULT WINAPI ShowClientQI(IOleClientSite *iface, REFIID Iid, VOID **Object) { return ShowSiteQuery(Iid, Object); }
static HRESULT WINAPI ShowClientGetMoniker(IOleClientSite *iface, DWORD Assign, DWORD Which, IMoniker **Moniker) { *Moniker = NULL; return E_NOTIMPL; }
static HRESULT WINAPI ShowClientOnShowWindow(IOleClientSite *iface, BOOL Show) { return S_OK; }

static const IOleClientSiteVtbl ShowClientVtbl = {
    ShowClientQI, ClientAddRef, ClientRelease, ClientSaveObject, ShowClientGetMoniker, ClientGetContainer,
    ClientShowObject, ShowClientOnShowWindow, ClientRequestNewObjectLayout };

static HRESULT WINAPI ShowUIQI(IDocHostShowUI *iface, REFIID Iid, VOID **Object) { return ShowSiteQuery(Iid, Object); }
static ULONG WINAPI ShowUIAddRef(IDocHostShowUI *iface) { return 2; }
static ULONG WINAPI ShowUIRelease(IDocHostShowUI *iface) { return 1; }

static HRESULT WINAPI ShowUIShowMessage(IDocHostShowUI *iface, HWND Window, LPOLESTR Text, LPOLESTR Caption, DWORD Type,
                                        LPOLESTR HelpFile, DWORD HelpContext, LRESULT *Result)
{
    g_ShowSite.Messages++;
    StringCchCopyW(g_ShowSite.Text, ARRAYSIZE(g_ShowSite.Text), Text ? Text : L"");
    g_ShowSite.Type = Type;
    *Result = g_ShowSite.Answer;
    return S_OK;
}

static HRESULT WINAPI ShowUIShowHelp(IDocHostShowUI *iface, HWND Window, LPOLESTR HelpFile, UINT Command, DWORD Data,
                                     POINT Point, IDispatch *Hit)
{
    return S_FALSE;
}

static const IDocHostShowUIVtbl ShowUIVtbl = { ShowUIQI, ShowUIAddRef, ShowUIRelease, ShowUIShowMessage, ShowUIShowHelp };

static VARIANT_BOOL UnloadAnswer(IOleCommandTarget *Target, DWORD Option)
{
    VARIANT Out;
    HRESULT hr;

    VariantInit(&Out);
    hr = IOleCommandTarget_Exec(Target, NULL, OLECMDID_ONUNLOAD, Option, NULL, &Out);
    ok(hr == S_OK && V_VT(&Out) == VT_BOOL, "Exec(OLECMDID_ONUNLOAD) returned %08lx vt %d\n", hr, V_VT(&Out));
    return V_VT(&Out) == VT_BOOL ? V_BOOL(&Out) : 2;
}

START_TEST(DocumentBeforeUnload)
{
    IHTMLDocument2 *Document;
    IOleObject *Object = NULL;
    IOleCommandTarget *Target = NULL;

    OleInitialize(NULL);
    ZeroMemory(&g_ShowSite, sizeof(g_ShowSite));
    g_ShowSite.IOleClientSite.lpVtbl = &ShowClientVtbl;
    g_ShowSite.IDocHostShowUI.lpVtbl = &ShowUIVtbl;
    Document = CreateDocument();
    if (!Document)
        goto Done;
    IHTMLDocument2_QueryInterface(Document, &IID_IOleObject, (VOID **)&Object);
    IHTMLDocument2_QueryInterface(Document, &IID_IOleCommandTarget, (VOID **)&Target);
    ok(Object && Target, "the document has no IOleObject or IOleCommandTarget\n");
    if (!Object || !Target)
        goto Release;
    IOleObject_SetClientSite(Object, &g_ShowSite.IOleClientSite);
    LoadText(Document, Page);
    Exec(Document, L"window.onbeforeunload = function () { window.event.returnValue = 'unsaved work'; }");

    g_ShowSite.Answer = IDCANCEL;
    ok(UnloadAnswer(Target, OLECMDEXECOPT_DODEFAULT) == VARIANT_FALSE,
       "a cancelled beforeunload prompt still allowed leaving (not confirmed on Windows 11)\n");
    ok(g_ShowSite.Messages == 1, "the beforeunload prompt was shown %ld times\n", g_ShowSite.Messages);
    ok(wcsstr(g_ShowSite.Text, L"unsaved work") != NULL, "the prompt text \"%ls\" lacks the page's message\n", g_ShowSite.Text);
    ok((g_ShowSite.Type & MB_TYPEMASK) == MB_OKCANCEL, "the prompt type is %08x\n", g_ShowSite.Type);

    g_ShowSite.Answer = IDOK;
    ok(UnloadAnswer(Target, OLECMDEXECOPT_DODEFAULT) == VARIANT_TRUE, "an accepted beforeunload prompt did not allow leaving\n");
    ok(g_ShowSite.Messages == 2, "the beforeunload prompt was shown %ld times\n", g_ShowSite.Messages);

    g_ShowSite.Answer = IDCANCEL;
    ok(UnloadAnswer(Target, OLECMDEXECOPT_DONTPROMPTUSER) == VARIANT_TRUE,
       "OLECMDEXECOPT_DONTPROMPTUSER did not allow leaving (not confirmed on Windows 11)\n");
    ok(g_ShowSite.Messages == 2, "OLECMDEXECOPT_DONTPROMPTUSER showed a prompt\n");

    Exec(Document, L"window.onbeforeunload = null");
    ok(UnloadAnswer(Target, OLECMDEXECOPT_DODEFAULT) == VARIANT_TRUE, "leaving without a beforeunload message was refused\n");
    ok(g_ShowSite.Messages == 2, "a prompt was shown with no beforeunload message\n");

    IOleObject_SetClientSite(Object, NULL);
Release:
    if (Target)
        IOleCommandTarget_Release(Target);
    if (Object)
        IOleObject_Release(Object);
    IHTMLDocument2_Release(Document);
Done:
    OleUninitialize();
}

static const CHAR UnloadViewPage[] =
    "<html><head><meta http-equiv=\"x-ua-compatible\" content=\"IE=11\" /><title>unload</title></head>"
    "<body>text</body></html>";

/* Closing the view of a page that was never shown ends nothing (Windows 11) */
static VOID CheckUnloadView(BOOL Shown)
{
    IHTMLDocument2 *Document;
    IOleObject *Object = NULL;
    IOleDocument *OleDocument = NULL;
    IOleDocumentView *View = NULL;
    BSTR Title = NULL;
    HRESULT hr;

    InitHost();
    Document = CreateDocument();
    if (!Document)
        return;
    IHTMLDocument2_QueryInterface(Document, &IID_IOleObject, (VOID **)&Object);
    IHTMLDocument2_QueryInterface(Document, &IID_IOleDocument, (VOID **)&OleDocument);
    ok(Object && OleDocument, "the document has no IOleObject or IOleDocument\n");
    if (!Object || !OleDocument)
        goto Release;
    IOleObject_SetClientSite(Object, &g_Host.IOleClientSite);
    LoadText(Document, UnloadViewPage);
    hr = Exec(Document, L"document.title = ''; window.onunload = function () { document.title += 'u'; };"
                       "window.addEventListener('pagehide', function () { document.title += 'p'; });");
    ok(hr == S_OK, "execScript returned %08lx\n", hr);
    hr = IOleDocument_CreateView(OleDocument, &g_Host.IOleInPlaceSite, NULL, 0, &View);
    ok(hr == S_OK && View, "CreateView returned %08lx\n", hr);
    if (!View)
        goto Release;
    if (Shown)
    {
        hr = IOleDocumentView_Show(View, TRUE);
        ok(hr == S_OK, "Show returned %08lx\n", hr);
    }
    hr = IHTMLDocument2_get_title(Document, &Title);
    ok(hr == S_OK && Title && !*Title, "before CloseView the title is %08lx \"%ls\"\n", hr, Title ? Title : L"(null)");
    SysFreeString(Title);
    Title = NULL;
    hr = IOleDocumentView_CloseView(View, 0);
    ok(hr == S_OK, "CloseView returned %08lx\n", hr);
    hr = IHTMLDocument2_get_title(Document, &Title);
    ok(hr == S_OK && Title && !wcscmp(Title, Shown ? L"pu" : L""),
       "after CloseView of a %s view the title is %08lx \"%ls\", expected %s\n", Shown ? "shown" : "never shown",
       hr, Title ? Title : L"(null)", Shown ? "pu" : "nothing");
    SysFreeString(Title);
    IOleDocumentView_SetInPlaceSite(View, NULL);
    IOleDocumentView_Release(View);
    IOleObject_SetClientSite(Object, NULL);
Release:
    if (OleDocument)
        IOleDocument_Release(OleDocument);
    if (Object)
        IOleObject_Release(Object);
    IHTMLDocument2_Release(Document);
}

START_TEST(DocumentUnloadView)
{
    OleInitialize(NULL);
    CheckUnloadView(FALSE);
    CheckUnloadView(TRUE);
    OleUninitialize();
}

/* ---------------- the unload order of a shown page that navigates itself (events.c test_unload_event) -------------- */

/* With a site that answers IWebBrowserApp the document takes the deferred path of its navigation */
static HRESULT WINAPI BrowserQueryInterface(IWebBrowser2 *iface, REFIID Iid, VOID **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IDispatch) || IsEqualIID(Iid, &IID_IWebBrowserApp) ||
        IsEqualIID(Iid, &IID_IWebBrowser2))
    {
        *Object = iface;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI BrowserAddRef(IWebBrowser2 *iface) { return 2; }
static ULONG WINAPI BrowserRelease(IWebBrowser2 *iface) { return 1; }
static HRESULT WINAPI BrowserNoArgs(IWebBrowser2 *iface) { return E_NOTIMPL; }
static HRESULT WINAPI BrowserTypeInfoCount(IWebBrowser2 *iface, UINT *Count) { *Count = 0; return E_NOTIMPL; }
static HRESULT WINAPI BrowserTypeInfo(IWebBrowser2 *iface, UINT Index, LCID Lcid, ITypeInfo **Info) { return E_NOTIMPL; }
static HRESULT WINAPI BrowserIds(IWebBrowser2 *iface, REFIID Iid, LPOLESTR *Names, UINT Count, LCID Lcid, DISPID *Ids) { return E_NOTIMPL; }
static HRESULT WINAPI BrowserInvoke(IWebBrowser2 *iface, DISPID Id, REFIID Iid, LCID Lcid, WORD Flags, DISPPARAMS *Params,
                                    VARIANT *Result, EXCEPINFO *Exception, UINT *ArgError) { return E_NOTIMPL; }
static HRESULT WINAPI BrowserNavigate(IWebBrowser2 *iface, BSTR Url, VARIANT *Flags, VARIANT *TargetFrameName,
                                      VARIANT *PostData, VARIANT *Headers) { return E_NOTIMPL; }
static HRESULT WINAPI BrowserRefresh2(IWebBrowser2 *iface, VARIANT *Level) { return E_NOTIMPL; }
static HRESULT WINAPI BrowserGetDispatch(IWebBrowser2 *iface, IDispatch **Value) { *Value = NULL; return E_NOTIMPL; }
static HRESULT WINAPI BrowserGetString(IWebBrowser2 *iface, BSTR *Value) { *Value = NULL; return E_NOTIMPL; }
static HRESULT WINAPI BrowserGetLong(IWebBrowser2 *iface, LONG *Value) { *Value = 0; return E_NOTIMPL; }
static HRESULT WINAPI BrowserPutLong(IWebBrowser2 *iface, LONG Value) { return E_NOTIMPL; }
static HRESULT WINAPI BrowserGetInt(IWebBrowser2 *iface, int *Value) { *Value = 0; return E_NOTIMPL; }
static HRESULT WINAPI BrowserPutInt(IWebBrowser2 *iface, int Value) { return E_NOTIMPL; }
static HRESULT WINAPI BrowserGetBool(IWebBrowser2 *iface, VARIANT_BOOL *Value) { *Value = VARIANT_FALSE; return E_NOTIMPL; }
static HRESULT WINAPI BrowserPutBool(IWebBrowser2 *iface, VARIANT_BOOL Value) { return E_NOTIMPL; }
static HRESULT WINAPI BrowserClientToWindow(IWebBrowser2 *iface, int *Width, int *Height) { return E_NOTIMPL; }
static HRESULT WINAPI BrowserPutProperty(IWebBrowser2 *iface, BSTR Property, VARIANT Value) { return E_NOTIMPL; }
static HRESULT WINAPI BrowserGetProperty(IWebBrowser2 *iface, BSTR Property, VARIANT *Value) { return E_NOTIMPL; }
static HRESULT WINAPI BrowserGetHwnd(IWebBrowser2 *iface, SHANDLE_PTR *Window) { *Window = 0; return E_NOTIMPL; }
static HRESULT WINAPI BrowserPutString(IWebBrowser2 *iface, BSTR Value) { return E_NOTIMPL; }
static HRESULT WINAPI BrowserNavigate2(IWebBrowser2 *iface, VARIANT *Url, VARIANT *Flags, VARIANT *TargetFrameName,
                                       VARIANT *PostData, VARIANT *Headers) { return E_NOTIMPL; }
static HRESULT WINAPI BrowserQueryStatusWB(IWebBrowser2 *iface, OLECMDID Id, OLECMDF *Status) { return E_NOTIMPL; }
static HRESULT WINAPI BrowserExecWB(IWebBrowser2 *iface, OLECMDID Id, OLECMDEXECOPT Option, VARIANT *In, VARIANT *Out) { return E_NOTIMPL; }
static HRESULT WINAPI BrowserShowBrowserBar(IWebBrowser2 *iface, VARIANT *Class, VARIANT *Show, VARIANT *Size) { return E_NOTIMPL; }
static HRESULT WINAPI BrowserGetReadyState(IWebBrowser2 *iface, READYSTATE *State) { *State = READYSTATE_UNINITIALIZED; return E_NOTIMPL; }

static const IWebBrowser2Vtbl BrowserVtbl = {
    BrowserQueryInterface, BrowserAddRef, BrowserRelease, BrowserTypeInfoCount, BrowserTypeInfo, BrowserIds, BrowserInvoke,
    BrowserNoArgs, BrowserNoArgs, BrowserNoArgs, BrowserNoArgs, BrowserNavigate, BrowserNoArgs, BrowserRefresh2, BrowserNoArgs,
    BrowserGetDispatch, BrowserGetDispatch, BrowserGetDispatch, BrowserGetDispatch, BrowserGetBool, BrowserGetString,
    BrowserGetLong, BrowserPutLong, BrowserGetLong, BrowserPutLong, BrowserGetLong, BrowserPutLong, BrowserGetLong, BrowserPutLong,
    BrowserGetString, BrowserGetString, BrowserGetBool, BrowserNoArgs, BrowserClientToWindow, BrowserPutProperty, BrowserGetProperty,
    BrowserGetString, BrowserGetHwnd, BrowserGetString, BrowserGetString, BrowserGetBool, BrowserPutBool, BrowserGetBool,
    BrowserPutBool, BrowserGetString, BrowserPutString, BrowserGetInt, BrowserPutInt, BrowserGetBool, BrowserPutBool,
    BrowserGetBool, BrowserPutBool, BrowserNavigate2, BrowserQueryStatusWB, BrowserExecWB, BrowserShowBrowserBar,
    BrowserGetReadyState, BrowserGetBool, BrowserPutBool, BrowserGetBool, BrowserPutBool, BrowserGetBool, BrowserPutBool,
    BrowserGetBool, BrowserPutBool, BrowserGetBool, BrowserPutBool, BrowserGetBool, BrowserPutBool, BrowserGetBool, BrowserPutBool
};

typedef struct
{
    IDispatch IDispatch;
    WCHAR Tag;
} TAG_SINK;

static WCHAR g_Order[32];

static HRESULT WINAPI TagQueryInterface(IDispatch *iface, REFIID Iid, VOID **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IDispatch))
    {
        *Object = iface;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI TagAddRef(IDispatch *iface) { return 2; }
static ULONG WINAPI TagRelease(IDispatch *iface) { return 1; }
static HRESULT WINAPI TagTypeInfoCount(IDispatch *iface, UINT *Count) { *Count = 0; return S_OK; }
static HRESULT WINAPI TagTypeInfo(IDispatch *iface, UINT Index, LCID Lcid, ITypeInfo **Info) { return E_NOTIMPL; }
static HRESULT WINAPI TagGetIDsOfNames(IDispatch *iface, REFIID Iid, LPOLESTR *Names, UINT Count, LCID Lcid, DISPID *Ids) { return E_NOTIMPL; }
static HRESULT WINAPI TagInvoke(IDispatch *iface, DISPID Id, REFIID Iid, LCID Lcid, WORD Flags, DISPPARAMS *Params,
                                VARIANT *Result, EXCEPINFO *Exception, UINT *ArgError)
{
    TAG_SINK *Sink = CONTAINING_RECORD(iface, TAG_SINK, IDispatch);
    size_t Length = wcslen(g_Order);

    if (Length + 1 < ARRAYSIZE(g_Order))
    {
        g_Order[Length] = Sink->Tag;
        g_Order[Length + 1] = 0;
    }
    return S_OK;
}

static const IDispatchVtbl TagSinkVtbl = { TagQueryInterface, TagAddRef, TagRelease, TagTypeInfoCount, TagTypeInfo, TagGetIDsOfNames, TagInvoke };

static TAG_SINK g_Tags[6] = {
    { { &TagSinkVtbl }, L'B' }, { { &TagSinkVtbl }, L'U' }, { { &TagSinkVtbl }, L'P' },
    { { &TagSinkVtbl }, L'b' }, { { &TagSinkVtbl }, L'u' }, { { &TagSinkVtbl }, L'p' } };

static VOID WatchUnload(IHTMLWindow2 *Window, TAG_SINK *Sinks)
{
    IEventTarget *Target = NULL;
    VARIANT Handler;
    BSTR Type;
    HRESULT hr;

    V_VT(&Handler) = VT_DISPATCH;
    V_DISPATCH(&Handler) = &Sinks[0].IDispatch;
    hr = IHTMLWindow2_put_onbeforeunload(Window, Handler);
    ok(hr == S_OK, "put_onbeforeunload returned %08lx\n", hr);
    V_DISPATCH(&Handler) = &Sinks[1].IDispatch;
    hr = IHTMLWindow2_put_onunload(Window, Handler);
    ok(hr == S_OK, "put_onunload returned %08lx\n", hr);
    hr = IHTMLWindow2_QueryInterface(Window, &IID_IEventTarget, (VOID **)&Target);
    ok(hr == S_OK && Target, "the window has no IEventTarget: %08lx\n", hr);
    if (!Target)
        return;
    Type = SysAllocString(L"pagehide");
    hr = IEventTarget_addEventListener(Target, Type, &Sinks[2].IDispatch, VARIANT_TRUE);
    ok(hr == S_OK, "addEventListener(pagehide) returned %08lx\n", hr);
    SysFreeString(Type);
    IEventTarget_Release(Target);
}

static const CHAR UnloadFramePage[] =
    "<html><head><meta http-equiv=\"x-ua-compatible\" content=\"IE=11\" /><title>frame</title></head>"
    "<body><iframe src=\"about:blank\" id=\"ifr\"></iframe></body></html>";

/* Site: 0 answers IHlinkFrame and navigates itself, 1 is a plain site, 2 answers IWebBrowserApp */
static VOID CheckUnloadOrder(INT Site, BOOL Parsed)
{
    IHTMLDocument2 *Document, *ChildDocument = NULL;
    IOleObject *Object = NULL;
    IOleDocument *OleDocument = NULL;
    IOleDocumentView *View = NULL;
    IHTMLWindow2 *Window = NULL, *Child = NULL;
    IHTMLLocation *Location = NULL;
    VARIANT Index, Item;
    MSG Message;
    BSTR Url;
    HRESULT hr;

    InitHost();
    Document = CreateDocument();
    if (!Document)
        return;
    if (Site && !GetModuleHandleW(L"lntweb.dll"))
    {
        /* Windows 11 answers S_OK to the replace without a frame and navigates nothing */
        IHTMLDocument2_Release(Document);
        skip("only LiberNT: Windows 11 does not navigate a document of a site without a frame\n");
        return;
    }
    g_Host.NoFrame = Site != 0;
    g_Host.AsBrowser = Site == 2;
    IHTMLDocument2_QueryInterface(Document, &IID_IOleObject, (VOID **)&Object);
    IHTMLDocument2_QueryInterface(Document, &IID_IOleDocument, (VOID **)&OleDocument);
    ok(Object && OleDocument, "the document has no IOleObject or IOleDocument\n");
    if (!Object || !OleDocument)
        goto Release;
    IOleObject_SetClientSite(Object, &g_Host.IOleClientSite);
    LoadText(Document, Parsed ? UnloadFramePage : UnloadViewPage);
    hr = IOleDocument_CreateView(OleDocument, &g_Host.IOleInPlaceSite, NULL, 0, &View);
    ok(hr == S_OK && View, "CreateView returned %08lx\n", hr);
    if (!View)
        goto Release;
    hr = IOleDocumentView_Show(View, TRUE);
    ok(hr == S_OK, "Show returned %08lx\n", hr);
    WaitComplete((IUnknown *)Document);
    IHTMLDocument2_get_parentWindow(Document, &Window);
    ok(Window != NULL, "no window\n");
    if (!Window)
        goto Release;
    if (!Parsed)
    {
        hr = Exec(Document, L"document.body.appendChild(document.createElement('iframe'))");
        ok(hr == S_OK, "execScript returned %08lx\n", hr);
    }
    V_VT(&Index) = VT_I4;
    V_I4(&Index) = 0;
    VariantInit(&Item);
    hr = IHTMLWindow2_item(Window, &Index, &Item);
    ok(hr == S_OK && V_VT(&Item) == VT_DISPATCH && V_DISPATCH(&Item), "item(0) returned %08lx vt %d\n", hr, V_VT(&Item));
    if (V_VT(&Item) == VT_DISPATCH && V_DISPATCH(&Item))
        IDispatch_QueryInterface(V_DISPATCH(&Item), &IID_IHTMLWindow2, (VOID **)&Child);
    VariantClear(&Item);
    ok(Child != NULL, "the frame has no IHTMLWindow2\n");
    if (Child)
    {
        IHTMLWindow2_get_document(Child, &ChildDocument);
        if (ChildDocument && Parsed)
            ok(ReadyState((IUnknown *)ChildDocument) == READYSTATE_COMPLETE, "the page is complete before its frame\n");
    }
    WatchUnload(Window, &g_Tags[0]);
    if (Child)
        WatchUnload(Child, &g_Tags[3]);
    g_Order[0] = 0;

    hr = IHTMLDocument2_get_location(Document, &Location);
    ok(hr == S_OK && Location, "get_location returned %08lx\n", hr);
    if (!Location)
        goto Release;
    Url = SysAllocString(L"about:blank");
    hr = IHTMLLocation_replace(Location, Url);
    ok(hr == S_OK, "replace returned %08lx\n", hr);
    SysFreeString(Url);
    IHTMLLocation_Release(Location);
    while (!g_Order[0] && !g_Host.Navigations)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&Message);
            DispatchMessageW(&Message);
        }
        if (!g_Order[0] && !g_Host.Navigations)
            MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
    WaitComplete((IUnknown *)Document);
    if (!Site)
    {
        ok(g_Host.Navigations == 1 && !wcscmp(g_Host.NavigatedTo, L"about:blank"),
           "the site was asked to navigate %ld times, last to \"%ls\"\n", g_Host.Navigations, g_Host.NavigatedTo);
        ok(!g_Order[0], "a document that hands the navigation to the site fired \"%ls\"\n", g_Order);
    }
    else
        ok(!wcscmp(g_Order, L"BbPUpu"), "site %d: unload events fired in the order \"%ls\"\n", Site, g_Order);

Release:
    g_Host.NoFrame = 0;
    if (View)
    {
        IOleDocumentView_CloseView(View, 0);
        IOleDocumentView_SetInPlaceSite(View, NULL);
        IOleDocumentView_Release(View);
    }
    if (ChildDocument)
        IHTMLDocument2_Release(ChildDocument);
    if (Child)
        IHTMLWindow2_Release(Child);
    if (Window)
        IHTMLWindow2_Release(Window);
    if (Object)
    {
        IOleObject_SetClientSite(Object, NULL);
        IOleObject_Release(Object);
    }
    if (OleDocument)
        IOleDocument_Release(OleDocument);
    IHTMLDocument2_Release(Document);
}

START_TEST(DocumentUnloadOrder)
{
    OleInitialize(NULL);
    CheckUnloadOrder(0, TRUE);
    CheckUnloadOrder(1, TRUE);
    CheckUnloadOrder(2, TRUE);
    CheckUnloadOrder(1, FALSE);
    CheckUnloadOrder(2, FALSE);
    OleUninitialize();
}
