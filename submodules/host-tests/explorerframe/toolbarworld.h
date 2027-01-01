/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A browser, bands and a registry around the internet toolbar, which only exist in the test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "toolbarwindows.h"

/* An object with one long interface, of which the test answers a few methods */
struct HOST_STUB
{
    void **Table;
    IUnknown *Owner;
    void *Methods[160];
};

static HRESULT HostStubQuery(HOST_STUB *Stub, REFIID Interface, void **Object)
{
    return Stub->Owner->QueryInterface(Interface, Object);
}
static ULONG HostStubAddRef(HOST_STUB *Stub) { return Stub->Owner->AddRef(); }
static ULONG HostStubRelease(HOST_STUB *Stub) { return Stub->Owner->Release(); }
static HRESULT HostStubMissing() { return E_NOTIMPL; }

template<class METHOD> static void HostSetMethod(HOST_STUB *Stub, METHOD Method, void *Function)
{
    ptrdiff_t Slot;

    /* A pointer to a virtual method is one more than its offset in the table */
    memcpy(&Slot, &Method, sizeof(Slot));
    Stub->Methods[(Slot - 1) / sizeof(void *)] = Function;
}

static void HostInitStub(HOST_STUB *Stub, IUnknown *Owner)
{
    Stub->Table = Stub->Methods;
    Stub->Owner = Owner;
    for (UINT i = 0; i < _countof(Stub->Methods); i++)
        Stub->Methods[i] = (void *)HostStubMissing;
    Stub->Methods[0] = (void *)HostStubQuery;
    Stub->Methods[1] = (void *)HostStubAddRef;
    Stub->Methods[2] = (void *)HostStubRelease;
}

#define HOST_REFERENCES \
    LONG References = 1; \
    STDMETHODIMP_(ULONG) AddRef() override { return ++References; } \
    STDMETHODIMP_(ULONG) Release() override \
    { \
        LONG Left = --References; \
        if (!Left) \
            delete this; \
        return Left; \
    }

/* The commands a target got */
struct HOST_COMMANDS
{
    struct
    {
        GUID Group;
        DWORD Id, Option;
        LONG In;
    } List[32];
    UINT Count;

    void Add(const GUID *Group, DWORD Id, DWORD Option, const VARIANT *In)
    {
        if (Count < _countof(List))
            List[Count++] = { *Group, Id, Option, In && V_VT(In) == VT_I4 ? (LONG)V_I4(In) : 0 };
    }
    UINT Find(REFGUID Group, DWORD Id, UINT *Index = NULL)
    {
        UINT Found = 0;

        for (UINT i = 0; i < Count; i++)
        {
            if (!IsEqualGUID(List[i].Group, Group) || List[i].Id != Id)
                continue;
            Found++;
            if (Index)
                *Index = i;
        }
        return Found;
    }
};

static HOST_COMMANDS HostSiteCommands, HostBrowserCommands, HostTargetCommands;
static UINT HostBrowsers, HostSites, HostBandObjects;
static UINT HostBacks, HostForwards;
static int HostTravel;
static BOOL HostNoLog, HostNoTip;
static UINT HostEntries;
static DWORD HostHistory = OLECMDF_SUPPORTED | OLECMDF_ENABLED;

static HRESULT HostGoBack(HOST_STUB *) { HostBacks++; return S_OK; }
static HRESULT HostGoForward(HOST_STUB *) { HostForwards++; return S_OK; }

/* The browser: its service, its log and what it tells of itself */
class HostBrowser : public IOleCommandTarget, public IConnectionPointContainer, public IConnectionPoint
{
public:
    HOST_STUB Service, Web, Log;
    CComPtr<IUnknown> Sink;

    HostBrowser()
    {
        HostBrowsers++;
        HostInitStub(&Service, static_cast<IOleCommandTarget *>(this));
        HostInitStub(&Web, static_cast<IOleCommandTarget *>(this));
        HostInitStub(&Log, static_cast<IOleCommandTarget *>(this));
        HostSetMethod(&Service, &IBrowserService::GetTravelLog, (void *)GetTravelLog);
        HostSetMethod(&Web, &IWebBrowser::GoBack, (void *)HostGoBack);
        HostSetMethod(&Web, &IWebBrowser::GoForward, (void *)HostGoForward);
        HostSetMethod(&Log, &ITravelLog::Travel, (void *)Travel);
        HostSetMethod(&Log, &ITravelLog::GetToolTipText, (void *)GetToolTipText);
        HostSetMethod(&Log, &ITravelLog::InsertMenuEntries, (void *)InsertMenuEntries);
        HostSetMethod(&Log, &ITravelLog::CountEntries, (void *)CountEntries);
    }
    virtual ~HostBrowser() { HostBrowsers--; }

    static HRESULT GetTravelLog(HOST_STUB *Stub, ITravelLog **Object)
    {
        *Object = NULL;
        if (HostNoLog)
            return E_FAIL;
        *Object = reinterpret_cast<ITravelLog *>(&static_cast<HostBrowser *>(static_cast<IOleCommandTarget *>(Stub->Owner))->Log);
        Stub->Owner->AddRef();
        return S_OK;
    }
    static HRESULT Travel(HOST_STUB *, IUnknown *, int Offset) { HostTravel = Offset; return S_OK; }
    /* The log fills the text without an end when it is too long */
    static HRESULT GetToolTipText(HOST_STUB *, IUnknown *, int Offset, int, PWSTR Text, DWORD Length)
    {
        if (HostNoTip)
            return E_FAIL;
        for (DWORD i = 0; i < Length; i++)
            Text[i] = Offset < 0 ? L'b' : L'f';
        return S_OK;
    }
    static HRESULT InsertMenuEntries(HOST_STUB *, IUnknown *, HMENU Menu, int, int First, int, DWORD)
    {
        AppendMenuW(Menu, MF_STRING, First, L"entry");
        AppendMenuW(Menu, MF_STRING, First + 1, L"entry");
        return S_OK;
    }
    static DWORD CountEntries(HOST_STUB *, IUnknown *) { return HostEntries; }

    HOST_REFERENCES
    STDMETHODIMP QueryInterface(REFIID Interface, void **Object) override
    {
        *Object = NULL;
        if (IsEqualIID(Interface, IID_IUnknown) || IsEqualIID(Interface, IID_IOleCommandTarget))
            *Object = static_cast<IOleCommandTarget *>(this);
        else if (IsEqualIID(Interface, IID_IConnectionPointContainer))
            *Object = static_cast<IConnectionPointContainer *>(this);
        else if (IsEqualIID(Interface, IID_IBrowserService))
            *Object = &Service;
        else if (IsEqualIID(Interface, IID_IWebBrowser))
            *Object = &Web;
        if (!*Object)
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }

    STDMETHODIMP QueryStatus(const GUID *, ULONG Count, OLECMD Commands[], OLECMDTEXT *) override
    {
        for (ULONG i = 0; i < Count; i++)
            Commands[i].cmdf = HostHistory;
        return S_OK;
    }
    STDMETHODIMP Exec(const GUID *Group, DWORD Id, DWORD Option, VARIANT *In, VARIANT *) override
    {
        HostBrowserCommands.Add(Group, Id, Option, In);
        return S_OK;
    }

    STDMETHODIMP EnumConnectionPoints(IEnumConnectionPoints **) override { return E_NOTIMPL; }
    STDMETHODIMP FindConnectionPoint(REFIID Interface, IConnectionPoint **Point) override
    {
        HOST_CHECK(IsEqualIID(Interface, DIID_DWebBrowserEvents));
        *Point = this;
        AddRef();
        return S_OK;
    }
    STDMETHODIMP GetConnectionInterface(IID *) override { return E_NOTIMPL; }
    STDMETHODIMP GetConnectionPointContainer(IConnectionPointContainer **) override { return E_NOTIMPL; }
    STDMETHODIMP Advise(IUnknown *Object, DWORD *Cookie) override
    {
        Sink = Object;
        *Cookie = 77;
        return S_OK;
    }
    STDMETHODIMP Unadvise(DWORD Cookie) override
    {
        if (Cookie != 77 || !Sink)
            return CONNECT_E_NOCONNECTION;
        Sink.Release();
        return S_OK;
    }
    STDMETHODIMP EnumConnections(IEnumConnections **) override { return E_NOTIMPL; }

    HRESULT Fire(DISPID Event, long Command, BOOL Enable, UINT Count = 2)
    {
        CComPtr<IDispatch> Target;
        VARIANT Arguments[2];
        DISPPARAMS Parameters = { Arguments, NULL, Count, 0 };

        V_VT(&Arguments[0]) = VT_BOOL;
        V_BOOL(&Arguments[0]) = Enable ? VARIANT_TRUE : VARIANT_FALSE;
        V_VT(&Arguments[1]) = VT_I4;
        V_I4(&Arguments[1]) = Command;
        if (Sink)
            Sink->QueryInterface(IID_PPV_ARG(IDispatch, &Target));
        return Target ? Target->Invoke(Event, IID_NULL, 0, DISPATCH_METHOD, &Parameters, NULL, NULL, NULL) : E_FAIL;
    }
};

#ifndef HOST_MENU_TYPE
#define HOST_MENU_TYPE VT_BYREF
#endif

static HOST_MENU *HostMainMenu;
static BOOL HostNoMenu;
static DWORD HostSiteStatus;
static HRESULT HostSiteStatusResult = S_OK;

/* What the toolbar is in: a window with a border to share, and the browser */
class HostSite : public IDockingWindowSite, public IServiceProvider, public IOleCommandTarget, public IInputObjectSite
{
public:
    HWND Window = HostCreate(HostPlain, NULL, 0, WS_VISIBLE, 400, 300);
    CComPtr<HostBrowser> Browser;
    BORDERWIDTHS Border = {};
    UINT Requests = 0, Focus = 0, Services = 0;
    IUnknown *FocusObject = NULL;
    BOOL NoBrowser = FALSE;

    HostSite() { HostSites++; Browser.Attach(new HostBrowser); }
    virtual ~HostSite() { HostSites--; }

    HOST_REFERENCES
    STDMETHODIMP QueryInterface(REFIID Interface, void **Object) override
    {
        *Object = NULL;
        if (IsEqualIID(Interface, IID_IUnknown) || IsEqualIID(Interface, IID_IOleWindow) ||
            IsEqualIID(Interface, IID_IDockingWindowSite))
            *Object = static_cast<IDockingWindowSite *>(this);
        else if (IsEqualIID(Interface, IID_IServiceProvider))
            *Object = static_cast<IServiceProvider *>(this);
        else if (IsEqualIID(Interface, IID_IOleCommandTarget))
            *Object = static_cast<IOleCommandTarget *>(this);
        else if (IsEqualIID(Interface, IID_IInputObjectSite))
            *Object = static_cast<IInputObjectSite *>(this);
        if (!*Object)
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }

    STDMETHODIMP GetWindow(HWND *Out) override { *Out = Window; return S_OK; }
    STDMETHODIMP ContextSensitiveHelp(BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP GetBorderDW(IUnknown *, LPRECT Rect) override { *Rect = { 5, 7, 405, 307 }; return S_OK; }
    STDMETHODIMP RequestBorderSpaceDW(IUnknown *, LPCBORDERWIDTHS) override { return S_OK; }
    STDMETHODIMP SetBorderSpaceDW(IUnknown *, LPCBORDERWIDTHS Widths) override
    {
        Border = *Widths;
        Requests++;
        return S_OK;
    }

    STDMETHODIMP QueryService(REFGUID Service, REFIID Interface, void **Object) override
    {
        Services++;
        *Object = NULL;
        return IsEqualGUID(Service, SID_SShellBrowser) && !NoBrowser ? Browser->QueryInterface(Interface, Object) : E_NOINTERFACE;
    }

    STDMETHODIMP QueryStatus(const GUID *, ULONG Count, OLECMD Commands[], OLECMDTEXT *) override
    {
        for (ULONG i = 0; i < Count && SUCCEEDED(HostSiteStatusResult); i++)
            Commands[i].cmdf = HostSiteStatus;
        return HostSiteStatusResult;
    }
    STDMETHODIMP Exec(const GUID *Group, DWORD Id, DWORD Option, VARIANT *In, VARIANT *Out) override
    {
        HostSiteCommands.Add(Group, Id, Option, In);
        if (!Out || Id != 0x35)
            return S_OK;
        if (HostNoMenu)
            return E_FAIL;
        V_VT(Out) = HOST_MENU_TYPE;
        V_BYREF(Out) = HostMainMenu;
        return S_OK;
    }

    STDMETHODIMP OnFocusChangeIS(IUnknown *Object, BOOL) override { Focus++; FocusObject = Object; return S_OK; }
};

/* A command target of the view */
class HostTarget : public IOleCommandTarget
{
public:
    HRESULT Result = S_OK;
    virtual ~HostTarget() {}
    HOST_REFERENCES
    STDMETHODIMP QueryInterface(REFIID Interface, void **Object) override
    {
        *Object = IsEqualIID(Interface, IID_IUnknown) || IsEqualIID(Interface, IID_IOleCommandTarget) ? this : NULL;
        if (!*Object)
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    STDMETHODIMP QueryStatus(const GUID *, ULONG, OLECMD[], OLECMDTEXT *) override { return E_NOTIMPL; }
    STDMETHODIMP Exec(const GUID *Group, DWORD Id, DWORD Option, VARIANT *In, VARIANT *) override
    {
        HostTargetCommands.Add(Group, Id, Option, In);
        return Result;
    }
};

/* A band: one of the toolbar's own or one of a program */
class HostBand : public IDeskBand, public IObjectWithSite, public IWinEventHandler, public IInputObject, public IPersist,
                 public IOleCommandTarget, public IShellMenu
{
public:
    HWND Window = NULL;
    CLSID Class;
    DESKBANDINFO Info = {};
    CComPtr<IUnknown> Site;
    CComPtr<IShellMenuCallback> Callback;
    HMENU Menu = NULL;
    CComPtr<IShellFolder> Folder;
    int FolderId = 0;
    HKEY Order = NULL;
    BOOL Shown = FALSE;
    UINT Closes = 0, SitelessCloses = 0, Infos = 0;
    UINT Event = 0, Events = 0;
    HRESULT SiteResult = S_OK, WindowResult = S_OK, FolderResult = S_OK, EventResult = S_OK;

    HostBand(REFCLSID Id, HOST_CLASS WindowClass, PCWSTR Title, DWORD Mode)
    {
        HostBandObjects++;
        Class = Id;
        Info.ptMinSize = { 60, HostRowHeight };
        Info.ptMaxSize = { -1, -1 };
        Info.ptActual = { 90, HostRowHeight };
        Info.dwModeFlags = Mode;
        lstrcpynW(Info.wszTitle, Title, _countof(Info.wszTitle));
        HostClass = WindowClass;
    }
    virtual ~HostBand() { HostBandObjects--; }
    HOST_CLASS HostClass;

    HOST_REFERENCES
    STDMETHODIMP QueryInterface(REFIID Interface, void **Object) override
    {
        *Object = NULL;
        if (IsEqualIID(Interface, IID_IUnknown) || IsEqualIID(Interface, IID_IOleWindow) ||
            IsEqualIID(Interface, IID_IDockingWindow) || IsEqualIID(Interface, IID_IDeskBand))
            *Object = static_cast<IDeskBand *>(this);
        else if (IsEqualIID(Interface, IID_IObjectWithSite))
            *Object = static_cast<IObjectWithSite *>(this);
        else if (IsEqualIID(Interface, IID_IWinEventHandler))
            *Object = static_cast<IWinEventHandler *>(this);
        else if (IsEqualIID(Interface, IID_IInputObject))
            *Object = static_cast<IInputObject *>(this);
        else if (IsEqualIID(Interface, IID_IPersist))
            *Object = static_cast<IPersist *>(this);
        else if (IsEqualIID(Interface, IID_IOleCommandTarget))
            *Object = static_cast<IOleCommandTarget *>(this);
        else if (IsEqualIID(Interface, IID_IShellMenu))
            *Object = static_cast<IShellMenu *>(this);
        if (!*Object)
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }

    STDMETHODIMP GetWindow(HWND *Out) override
    {
        *Out = Window;
        return Window ? WindowResult : E_FAIL;
    }
    STDMETHODIMP ContextSensitiveHelp(BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP ShowDW(BOOL Show) override { Shown = Show; return S_OK; }
    STDMETHODIMP CloseDW(DWORD) override
    {
        CComPtr<IUnknown> Service;

        /* A band leaves the browser while it closes */
        Closes++;
        if (!Site || FAILED(IUnknown_QueryService(Site, SID_SShellBrowser, IID_PPV_ARG(IUnknown, &Service))))
            SitelessCloses++;
        DestroyWindow(Window);
        Window = NULL;
        return S_OK;
    }
    STDMETHODIMP ResizeBorderDW(LPCRECT, IUnknown *, BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP GetBandInfo(DWORD, DWORD, DESKBANDINFO *Out) override
    {
        DWORD Mask = Out->dwMask;

        Infos++;
        *Out = Info;
        Out->dwMask = Mask;
        return S_OK;
    }

    STDMETHODIMP SetSite(IUnknown *Object) override
    {
        HWND Parent;

        Site = Object;
        if (!Object)
            return S_OK;
        if (FAILED(SiteResult))
            return SiteResult;
        HOST_CHECK(IUnknown_GetWindow(Object, &Parent) == S_OK && Parent == HostRebarWindow);
        if (!Window)
            Window = HostCreate(HostClass, Parent, 0, WS_CHILD, 60, HostRowHeight);
        return S_OK;
    }
    STDMETHODIMP GetSite(REFIID, void **) override { return E_NOTIMPL; }

    STDMETHODIMP OnWinEvent(HWND, UINT Message, WPARAM, LPARAM, LRESULT *Result) override
    {
        Event = Message;
        Events++;
        if (EventResult == S_OK)
            *Result = 55;
        return EventResult;
    }
    STDMETHODIMP IsWindowOwner(HWND Other) override { return Other && Other == Window ? S_OK : S_FALSE; }

    STDMETHODIMP UIActivateIO(BOOL, LPMSG) override { return E_NOTIMPL; }
    STDMETHODIMP HasFocusIO() override { return Focused ? S_OK : S_FALSE; }
    STDMETHODIMP TranslateAcceleratorIO(LPMSG) override { return Focused ? S_OK : S_FALSE; }
    BOOL Focused = FALSE;

    STDMETHODIMP GetClassID(CLSID *Out) override { *Out = Class; return S_OK; }

    STDMETHODIMP QueryStatus(const GUID *, ULONG, OLECMD[], OLECMDTEXT *) override { return E_NOTIMPL; }
    STDMETHODIMP Exec(const GUID *, DWORD, DWORD, VARIANT *, VARIANT *) override { return S_OK; }

    STDMETHODIMP Initialize(IShellMenuCallback *Object, UINT, UINT, DWORD) override { Callback = Object; return S_OK; }
    STDMETHODIMP GetMenuInfo(IShellMenuCallback **, UINT *, UINT *, DWORD *) override { return E_NOTIMPL; }
    STDMETHODIMP SetShellFolder(IShellFolder *Object, PCIDLIST_ABSOLUTE Item, HKEY Key, DWORD) override
    {
        if (FAILED(FolderResult))
            return FolderResult;
        Folder = Object;
        FolderId = Item ? ((const WORD *)Item)[1] : 0;
        Order = Key;
        return S_OK;
    }
    STDMETHODIMP GetShellFolder(DWORD *, PIDLIST_ABSOLUTE *, REFIID, void **) override { return E_NOTIMPL; }
    STDMETHODIMP SetMenu(HMENU Object, HWND, DWORD) override { Menu = Object; return S_OK; }
    STDMETHODIMP GetMenu(HMENU *Out, HWND *Owner, DWORD *) override { *Out = Menu; *Owner = NULL; return S_OK; }
    STDMETHODIMP InvalidateItem(LPSMDATA, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP GetState(LPSMDATA) override { return E_NOTIMPL; }
    STDMETHODIMP SetMenuToolbar(IUnknown *, DWORD) override { return E_NOTIMPL; }
};

static const CLSID HostProgram = { 0x11111111 }, HostOther = { 0x22222222 };
static CComPtr<HostBand> HostMenuBand, HostTools, HostAddress, HostExternal, HostFavorites;
static HRESULT HostToolsResult = S_OK;
static HRESULT HostFolderResult = S_OK;
static PCWSTR HostExternalTitle = L"Program";

static HRESULT HostGiveBand(CComPtr<HostBand> &Place, HostBand *Band, REFIID Interface, void **Object)
{
    Place.Release();
    Place.Attach(Band);
    return Band->QueryInterface(Interface, Object);
}

HRESULT CMenuBand_CreateInstance(REFIID Interface, LPVOID *Object)
{
    HostBand *Band = new HostBand(CLSID_MenuBand, HostPlain, L"", DBIMF_VARIABLEHEIGHT);

    Band->FolderResult = HostFolderResult;
    /* The menu of the favorites is made when the menu band is there */
    return HostGiveBand(HostMenuBand && HostMenuBand->Window ? HostFavorites : HostMenuBand, Band, Interface, Object);
}
HRESULT CToolsBand_CreateInstance(REFIID Interface, void **Object)
{
    HostBand *Band = new HostBand(CLSID_NULL, HostButtons, L"", DBIMF_VARIABLEHEIGHT);

    Band->SiteResult = HostToolsResult;
    return HostGiveBand(HostTools, Band, Interface, Object);
}
HRESULT CAddressBand_CreateInstance(REFIID Interface, void **Object)
{
    return HostGiveBand(HostAddress, new HostBand(CLSID_SH_AddressBand, HostPlain, L"Address", DBIMF_VARIABLEHEIGHT), Interface,
                        Object);
}
EXTERN_C HRESULT WINAPI CoCreateInstance(REFCLSID Class, LPUNKNOWN, DWORD, REFIID Interface, LPVOID *Object)
{
    *Object = NULL;
    if (!IsEqualCLSID(Class, HostProgram) && !IsEqualCLSID(Class, HostOther))
        return REGDB_E_CLASSNOTREG;
    return HostGiveBand(HostExternal, new HostBand(Class, HostPlain, HostExternalTitle, 0), Interface, Object);
}

BOOL CAddressBand::IsGoButtonVisible(IUnknown *Band)
{
    HOST_CHECK(Band != NULL);
    return TRUE;
}

/* The proxy is only told of its site and asked for itself */
static HRESULT HostProxyResult = S_OK;
static UINT HostProxies;

class HostProxy : public IBandProxy, public IServiceProvider
{
public:
    CComPtr<IUnknown> Site;
    HostProxy() { HostProxies++; }
    virtual ~HostProxy() { HostProxies--; }
    HOST_REFERENCES
    STDMETHODIMP QueryInterface(REFIID Interface, void **Object) override
    {
        *Object = NULL;
        if (IsEqualIID(Interface, IID_IUnknown) || IsEqualIID(Interface, IID_IServiceProvider))
            *Object = static_cast<IServiceProvider *>(this);
        if (!*Object)
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    STDMETHODIMP QueryService(REFGUID Service, REFIID Interface, void **Object) override
    {
        *Object = NULL;
        if (!IsEqualGUID(Service, SID_IBandProxy) || !IsEqualIID(Interface, IID_IBandProxy))
            return E_NOINTERFACE;
        *Object = static_cast<IBandProxy *>(this);
        AddRef();
        return S_OK;
    }
    STDMETHODIMP SetSite(IUnknown *Object) override
    {
        if (Object && FAILED(HostProxyResult))
            return HostProxyResult;
        Site = Object;
        return S_OK;
    }
    STDMETHODIMP CreateNewWindow(LONG) override { return E_NOTIMPL; }
    STDMETHODIMP GetBrowserWindow(IUnknown **) override { return E_NOTIMPL; }
    STDMETHODIMP IsConnected() override { return Site ? S_OK : S_FALSE; }
    STDMETHODIMP NavigateToPIDL(LPCITEMIDLIST) override { return E_NOTIMPL; }
    STDMETHODIMP NavigateToURL(LONG, LONG) override { return E_NOTIMPL; }
};

HRESULT CBandProxy_CreateInstance(REFIID Interface, void **Object)
{
    CComPtr<HostProxy> Proxy;

    Proxy.Attach(new HostProxy);
    return Proxy->QueryInterface(Interface, Object);
}

/* The helpers of shlwapi */
template<class INTERFACE> static HRESULT HostQuery(IUnknown *Object, REFIID Id, CComPtr<INTERFACE> &Out)
{
    return Object ? Object->QueryInterface(Id, (void **)&Out) : E_FAIL;
}

EXTERN_C HRESULT WINAPI IUnknown_QueryService(IUnknown *Object, REFGUID Service, REFIID Interface, void **Out)
{
    CComPtr<IServiceProvider> Provider;

    *Out = NULL;
    HRESULT hr = HostQuery(Object, IID_IServiceProvider, Provider);
    return FAILED(hr) ? hr : Provider->QueryService(Service, Interface, Out);
}
EXTERN_C HRESULT WINAPI IUnknown_Exec(IUnknown *Object, REFGUID Group, DWORD Id, DWORD Option, VARIANT *In, VARIANT *Out)
{
    CComPtr<IOleCommandTarget> Target;
    HRESULT hr = HostQuery(Object, IID_IOleCommandTarget, Target);

    return FAILED(hr) ? hr : Target->Exec(&Group, Id, Option, In, Out);
}
EXTERN_C HRESULT WINAPI IUnknown_QueryStatus(IUnknown *Object, REFGUID Group, ULONG Count, OLECMD *Commands, OLECMDTEXT *Text)
{
    CComPtr<IOleCommandTarget> Target;
    HRESULT hr = HostQuery(Object, IID_IOleCommandTarget, Target);

    return FAILED(hr) ? hr : Target->QueryStatus(&Group, Count, Commands, Text);
}
EXTERN_C HRESULT WINAPI IUnknown_SetSite(IUnknown *Object, IUnknown *Site)
{
    CComPtr<IObjectWithSite> Target;
    HRESULT hr = HostQuery(Object, IID_IObjectWithSite, Target);

    return FAILED(hr) ? hr : Target->SetSite(Site);
}
EXTERN_C HRESULT WINAPI IUnknown_GetWindow(IUnknown *Object, HWND *Window)
{
    CComPtr<IOleWindow> Target;
    HRESULT hr = HostQuery(Object, IID_IOleWindow, Target);

    return FAILED(hr) ? hr : Target->GetWindow(Window);
}
EXTERN_C HRESULT WINAPI IUnknown_HasFocusIO(IUnknown *Object)
{
    CComPtr<IInputObject> Target;
    HRESULT hr = HostQuery(Object, IID_IInputObject, Target);

    return FAILED(hr) ? hr : Target->HasFocusIO();
}
EXTERN_C HRESULT WINAPI IUnknown_TranslateAcceleratorIO(IUnknown *Object, MSG *Message)
{
    CComPtr<IInputObject> Target;
    HRESULT hr = HostQuery(Object, IID_IInputObject, Target);

    return FAILED(hr) ? hr : Target->TranslateAcceleratorIO(Message);
}
EXTERN_C HRESULT WINAPI IUnknown_OnFocusChangeIS(LPUNKNOWN Object, LPUNKNOWN Focus, BOOL Set)
{
    CComPtr<IInputObjectSite> Target;
    HRESULT hr = HostQuery(Object, IID_IInputObjectSite, Target);

    return FAILED(hr) ? hr : Target->OnFocusChangeIS(Focus, Set);
}
EXTERN_C HRESULT WINAPI IUnknown_GetClassID(IUnknown *Object, CLSID *Class)
{
    CComPtr<IPersist> Target;
    HRESULT hr = HostQuery(Object, IID_IPersist, Target);

    return FAILED(hr) ? hr : Target->GetClassID(Class);
}

/* The registry holds the lock and the order of the favorites */
static int HostLocked = -1;
static UINT HostKeys;
static BOOL HostNoKey;

EXTERN_C BOOL WINAPI SHRegGetBoolUSValueW(LPCWSTR, LPCWSTR Value, BOOL, BOOL Default)
{
    HOST_CHECK(!wcscmp(Value, L"Locked"));
    return HostLocked < 0 ? Default : HostLocked;
}
EXTERN_C DWORD WINAPI SHSetValueW(HKEY, LPCWSTR, LPCWSTR Value, DWORD Type, LPCVOID Data, DWORD Size)
{
    HOST_CHECK(!wcscmp(Value, L"Locked") && Type == REG_DWORD && Size == sizeof(DWORD));
    HostLocked = *(const DWORD *)Data;
    return ERROR_SUCCESS;
}
EXTERN_C LONG WINAPI RegCreateKeyExW(HKEY, LPCWSTR, DWORD, LPWSTR, DWORD, REGSAM, const LPSECURITY_ATTRIBUTES, PHKEY Key, LPDWORD)
{
    if (HostNoKey)
        return ERROR_ACCESS_DENIED;
    HostKeys++;
    *Key = (HKEY)0x99;
    return ERROR_SUCCESS;
}
EXTERN_C LONG WINAPI RegCloseKey(HKEY Key)
{
    HOST_CHECK(Key == (HKEY)0x99);
    HostKeys--;
    return ERROR_SUCCESS;
}

EXTERN_C VOID WINAPI VariantInit(VARIANT *Value) { V_VT(Value) = VT_EMPTY; }
EXTERN_C HRESULT WINAPI VariantClear(VARIANT *Value) { V_VT(Value) = VT_EMPTY; return S_OK; }

/* The shell folders of the favorites. An item list holds the number of its folder */
static BOOL HostNoUser, HostNoCommon, HostNoMerge;
static HRESULT HostMergeResult = S_OK;
static UINT HostItemLists, HostFolders, HostNameSpaces;

class HostFolder : public IUnknown
{
public:
    HOST_STUB Folder;
    int Id;

    HostFolder(int Number) : Id(Number)
    {
        HostFolders++;
        HostInitStub(&Folder, this);
        HostSetMethod(&Folder, &IShellFolder::BindToObject, (void *)BindToObject);
        HostSetMethod(&Folder, &IAugmentedShellFolder::AddNameSpace, (void *)AddNameSpace);
    }
    virtual ~HostFolder() { HostFolders--; }

    HOST_REFERENCES
    STDMETHODIMP QueryInterface(REFIID Interface, void **Object) override
    {
        BOOL Merged = IsEqualIID(Interface, IID_IAugmentedShellFolder) && Id == -1;

        *Object = NULL;
        if (!Merged && !IsEqualIID(Interface, IID_IShellFolder))
            return E_NOINTERFACE;
        *Object = &Folder;
        AddRef();
        return S_OK;
    }
    static HRESULT BindToObject(HOST_STUB *, LPCITEMIDLIST Item, IBindCtx *, REFIID Interface, void **Object)
    {
        CComPtr<HostFolder> Child;

        Child.Attach(new HostFolder(((const WORD *)Item)[1]));
        return Child->QueryInterface(Interface, Object);
    }
    static HRESULT AddNameSpace(HOST_STUB *, const GUID *, IShellFolder *, LPCITEMIDLIST, ULONG Flags, UINT)
    {
        HostNameSpaces = HostNameSpaces << 16 | (Flags ? Flags : 1);
        return HostMergeResult;
    }
};

EXTERN_C HRESULT WINAPI SHGetDesktopFolder(IShellFolder **Folder)
{
    CComPtr<HostFolder> Desktop;

    Desktop.Attach(new HostFolder(0));
    return Desktop->QueryInterface(IID_PPV_ARG(IShellFolder, Folder));
}
EXTERN_C HRESULT WINAPI SHGetSpecialFolderLocation(HWND, int Id, LPITEMIDLIST *Item)
{
    WORD *List;

    if (Id == CSIDL_FAVORITES ? HostNoUser : HostNoCommon)
        return E_FAIL;
    List = (WORD *)calloc(3, sizeof(WORD));
    List[0] = 4;
    List[1] = (WORD)Id;
    HostItemLists++;
    *Item = (LPITEMIDLIST)List;
    return S_OK;
}
EXTERN_C VOID WINAPI CoTaskMemFree(LPVOID Memory)
{
    HostItemLists -= Memory != NULL;
    free(Memory);
}
EXTERN_C VOID WINAPI ILFree(LPITEMIDLIST Item) { CoTaskMemFree(Item); }
EXTERN_C HRESULT WINAPI SHInvokeDefaultCommand(HWND, IShellFolder *, LPCITEMIDLIST) { return S_OK; }

HRESULT CMergedFolder_CreateInstance(REFIID Interface, void **Object)
{
    CComPtr<HostFolder> Merged;

    *Object = NULL;
    if (HostNoMerge)
        return E_OUTOFMEMORY;
    Merged.Attach(new HostFolder(-1));
    return Merged->QueryInterface(Interface, Object);
}

/* The state a host keeps */
class HostStream : public IStream
{
public:
    BYTE Data[1024];
    ULONG Size = 0, Position = 0;
    UINT Writes = 0;
    BOOL Full = FALSE;

    STDMETHODIMP QueryInterface(REFIID, void **Object) override { *Object = NULL; return E_NOINTERFACE; }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP Read(void *Buffer, ULONG Count, ULONG *Done) override
    {
        ULONG Part = min(Count, Size - Position);

        memcpy(Buffer, Data + Position, Part);
        Position += Part;
        if (Done)
            *Done = Part;
        return Part == Count ? S_OK : S_FALSE;
    }
    STDMETHODIMP Write(const void *Buffer, ULONG Count, ULONG *Done) override
    {
        if (Full)
            return STG_E_MEDIUMFULL;
        assert(Position + Count <= sizeof(Data));
        memcpy(Data + Position, Buffer, Count);
        Size = Position += Count;
        Writes++;
        if (Done)
            *Done = Count;
        return S_OK;
    }
    STDMETHODIMP Seek(LARGE_INTEGER, DWORD, ULARGE_INTEGER *) override { return E_NOTIMPL; }
    STDMETHODIMP SetSize(ULARGE_INTEGER) override { return E_NOTIMPL; }
    STDMETHODIMP CopyTo(IStream *, ULARGE_INTEGER, ULARGE_INTEGER *, ULARGE_INTEGER *) override { return E_NOTIMPL; }
    STDMETHODIMP Commit(DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP Revert() override { return E_NOTIMPL; }
    STDMETHODIMP LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP Stat(STATSTG *, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP Clone(IStream **) override { return E_NOTIMPL; }
};

/* The toolbar in its host */
struct HOST_TOOLBAR
{
    CComPtr<HostSite> Site;
    CComObject<CInternetToolbar> *Object = NULL;
    HWND Window = NULL;

    HOST_TOOLBAR(BOOL Start = TRUE)
    {
        HostMainMenu = HostNewMenu();
        for (UINT i = 0; i < 6; i++)
            HostAddItem(HostMainMenu, 100 + i, HostAddItem(HostNewMenu(), 200 + i));
        CComObject<CInternetToolbar>::CreateInstance(&Object);
        Object->AddRef();
        Site.Attach(new HostSite);
        if (Start)
            Open();
    }

    void Open()
    {
        HOST_CHECK(Object->SetSite(static_cast<IDockingWindowSite *>(Site)) == S_OK);
        HOST_CHECK(Object->InitNew() == S_OK);
        HOST_CHECK(Object->ShowDW(TRUE) == S_OK);
        HOST_CHECK(Object->GetWindow(&Window) == S_OK && HostWindow(Window));
        HOST_CHECK(HostBandCount == 3);
    }

    /* The host lets the toolbar go; the test keeps nothing either */
    void Drop()
    {
        Object->Release();
        Object = NULL;
        HostMenuBand.Release();
        HostTools.Release();
        HostAddress.Release();
        HostExternal.Release();
        HostFavorites.Release();
    }

    LONG Height() { RECT Rect = {}; GetWindowRect(HostRebarWindow, &Rect); return Rect.bottom - Rect.top; }

    LRESULT Mouse(UINT Message, int Y, WPARAM Keys = 0)
    {
        HostPosition = MAKELONG(50, Y);
        return SendMessageW(Window, Message, Keys, MAKELPARAM(50, 1));
    }

    LRESULT Notify(HWND From, UINT Code, UINT_PTR Id = 0)
    {
        NMHDR Header = { From, Id, Code };

        return SendMessageW(Window, WM_NOTIFY, Id, (LPARAM)&Header);
    }

    HRESULT Command(DWORD Id) { return Object->Exec(&CGID_PrivCITCommands, Id, 0, NULL, NULL); }
    DWORD Status(DWORD Id)
    {
        OLECMD Command = { Id, 0xDEAD };

        HOST_CHECK(Object->QueryStatus(&CGID_PrivCITCommands, 1, &Command, NULL) == S_OK);
        return Command.cmdf;
    }
};

class HostModule : public ATL::CAtlModule
{
public:
    HRESULT AddCommonRGSReplacements(IRegistrarBase *) override { return S_OK; }
};
static HostModule HostAtlModule;

/* Each case has a process of its own: one that dies is one failure */
static void HostRun(PCSTR Name, void (*Case)())
{
    static UINT *Shared = (UINT *)mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    int Status = 0;
    pid_t Child;

    fflush(stdout);
    fflush(stderr);
    Shared[0] = Shared[1] = Shared[2] = 0;
    Child = fork();
    if (!Child)
    {
        prctl(PR_SET_DUMPABLE, 0);
        HostChecks = HostCheckFailures = 0;
        Case();
        Shared[0] = HostChecks;
        Shared[1] = HostCheckFailures;
        Shared[2] = 1;
        fflush(stderr);
        _exit(0);
    }
    waitpid(Child, &Status, 0);
    HostChecks += Shared[0];
    HostCheckFailures += Shared[1];
    HOST_CHECK_MSG(Shared[2] == 1, "%s ended with status %x", Name, Status);
}
#define HOST_RUN(Case) HostRun(#Case, Case)
