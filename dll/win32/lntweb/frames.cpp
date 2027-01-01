/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Child documents of iframe elements and modal HTML dialogs
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "lntwebp.h"

#include <ole2.h>
#include <oleidl.h>
#include <docobj.h>
#include <ocidl.h>
#include <mshtml.h>
#include <urlmon.h>
#include <algorithm>
#include <cassert>
#include <cmath>

#define LNTWEB_DIALOG_CLASS L"Internet Explorer_TridentDlgFrame"
#define LNTWEB_DIALOG_MIN_WIDTH 250
#define LNTWEB_DIALOG_MIN_HEIGHT 100
#define LNTWEB_DIALOG_STYLE (WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN)
#define LNTWEB_DIALOG_EX_STYLE WS_EX_DLGMODALFRAME

namespace lntweb
{

class FrameNotify;

class FrameSite : public IOleClientSite, public IOleInPlaceSite, public IFrameAddress
{
public:
    FrameSite(HWND View, ViewSink *Sink, const std::string &Name) : m_View(View), m_Sink(Sink), m_Name(Name) {}
    void Attach(IUnknown *Window, FrameNotify *Notify);
    void Detach();
    STDMETHODIMP Navigating(std::string &Url) override;
    STDMETHODIMP_(void) LoadFires(bool Done) override;

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override
    {
        if (!Object)
            return E_POINTER;
        if (IsEqualIID(Iid, IID_IUnknown) || IsEqualIID(Iid, IID_IOleClientSite))
            *Object = static_cast<IOleClientSite *>(this);
        else if (IsEqualIID(Iid, IID_IOleWindow) || IsEqualIID(Iid, IID_IOleInPlaceSite))
            *Object = static_cast<IOleInPlaceSite *>(this);
        else if (IsEqualIID(Iid, IID_IFrameAddress))
            *Object = static_cast<IFrameAddress *>(this);
        else
        {
            *Object = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_Refs); }
    STDMETHODIMP_(ULONG) Release() override
    {
        LONG Refs = InterlockedDecrement(&m_Refs);

        assert(Refs >= 0);
        if (!Refs)
            delete this;
        return Refs;
    }

    STDMETHODIMP SaveObject() override { return S_OK; }
    STDMETHODIMP GetMoniker(DWORD, DWORD, IMoniker **Moniker) override
    {
        if (Moniker)
            *Moniker = nullptr;
        return E_NOTIMPL;
    }
    STDMETHODIMP GetContainer(IOleContainer **Container) override
    {
        if (Container)
            *Container = nullptr;
        return E_NOINTERFACE;
    }
    STDMETHODIMP ShowObject() override { return S_OK; }
    STDMETHODIMP OnShowWindow(BOOL) override { return S_OK; }
    STDMETHODIMP RequestNewObjectLayout() override { return E_NOTIMPL; }

    STDMETHODIMP GetWindow(HWND *Window) override
    {
        if (!Window)
            return E_POINTER;
        *Window = m_View;
        return S_OK;
    }
    STDMETHODIMP ContextSensitiveHelp(BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP CanInPlaceActivate() override { return S_OK; }
    STDMETHODIMP OnInPlaceActivate() override { return S_OK; }
    STDMETHODIMP OnUIActivate() override { return S_OK; }
    STDMETHODIMP GetWindowContext(IOleInPlaceFrame **Frame, IOleInPlaceUIWindow **Document, LPRECT Position,
                                  LPRECT Clip, LPOLEINPLACEFRAMEINFO) override
    {
        if (Frame)
            *Frame = nullptr;
        if (Document)
            *Document = nullptr;
        if (Position)
            SetRectEmpty(Position);
        if (Clip)
            SetRectEmpty(Clip);
        return E_NOTIMPL;
    }
    STDMETHODIMP Scroll(SIZE) override { return E_NOTIMPL; }
    STDMETHODIMP OnUIDeactivate(BOOL) override { return S_OK; }
    STDMETHODIMP OnInPlaceDeactivate() override { return S_OK; }
    STDMETHODIMP DiscardUndoState() override { return S_OK; }
    STDMETHODIMP DeactivateAndUndo() override { return S_OK; }
    STDMETHODIMP OnPosRectChange(LPCRECT) override { return S_OK; }

private:
    virtual ~FrameSite() = default;

    LONG m_Refs = 1;
    HWND m_View;
    ViewSink *m_Sink;
    std::string m_Name;
    IUnknown *m_Window = nullptr;
    FrameNotify *m_Notify = nullptr;
};

class FrameNotify final : public IPropertyNotifySink
{
public:
    FrameNotify(ViewSink *Sink, const std::string &Id) : m_Sink(Sink), m_Id(Id) {}

    HRESULT Advise(IUnknown *Document)
    {
        IConnectionPointContainer *Container = nullptr;
        HRESULT hr;

        assert(!m_Point && !m_Document);
        hr = Document->QueryInterface(IID_IHTMLDocument2, (void **)&m_Document);
        if (FAILED(hr))
            return hr;
        hr = Document->QueryInterface(IID_IConnectionPointContainer, (void **)&Container);
        if (SUCCEEDED(hr))
        {
            hr = Container->FindConnectionPoint(IID_IPropertyNotifySink, &m_Point);
            Container->Release();
        }
        if (SUCCEEDED(hr) && FAILED(hr = m_Point->Advise(static_cast<IPropertyNotifySink *>(this), &m_Cookie)))
        {
            m_Point->Release();
            m_Point = nullptr;
        }
        if (FAILED(hr))
        {
            m_Document->Release();
            m_Document = nullptr;
        }
        return hr;
    }
    void Unadvise()
    {
        if (m_Point)
        {
            m_Point->Unadvise(m_Cookie);
            m_Point->Release();
            m_Point = nullptr;
        }
        if (m_Document)
        {
            m_Document->Release();
            m_Document = nullptr;
        }
        m_Sink = nullptr;
        if (m_Window)
        {
            m_Window->Release();
            m_Window = nullptr;
        }
        m_Tracked = false;
    }
    void Track(IUnknown *Window, const std::string &Url)
    {
        assert(Window && m_Sink);
        Window->AddRef();
        if (m_Window)
            m_Window->Release();
        m_Window = Window;
        m_Url = Url;
        m_Tracked = true;
        m_Navigated = false;
        m_Loaded = false;
    }
    void Untrack() { m_Tracked = false; }
    void LoadFires(bool Done)
    {
        bool Pending = m_LoadPending;

        m_LoadPending = !Done;
        if (Done && Pending && m_Sink)
            m_Sink->FrameState(m_Id, "loaded");
    }

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override
    {
        if (!Object)
            return E_POINTER;
        *Object = nullptr;
        if (!IsEqualIID(Iid, IID_IUnknown) && !IsEqualIID(Iid, IID_IPropertyNotifySink))
            return E_NOINTERFACE;
        *Object = static_cast<IPropertyNotifySink *>(this);
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_Refs); }
    STDMETHODIMP_(ULONG) Release() override
    {
        LONG Refs = InterlockedDecrement(&m_Refs);

        assert(Refs >= 0);
        if (!Refs)
            delete this;
        return Refs;
    }
    STDMETHODIMP OnChanged(DISPID Id) override
    {
        BSTR State = nullptr;

        if (Id != DISPID_READYSTATE || !m_Sink || !m_Document || FAILED(m_Document->get_readyState(&State)) || !State)
            return S_OK;
        std::string Text = WideToUtf8(State);
        IUnknown *Window = m_Tracked ? m_Window : nullptr;

        SysFreeString(State);
        AddRef();
        if (Window)
        {
            Window->AddRef();
            if (m_Sink && !m_Navigated && (Text == "interactive" || Text == "complete"))
            {
                m_Navigated = true;
                m_Sink->FrameNavigated(Window);
            }
            if (m_Sink && m_Tracked && !m_Loaded && Text == "complete")
            {
                m_Loaded = true;
                m_Sink->FrameLoaded(Window, m_Url);
            }
            Window->Release();
        }
        if (m_Sink)
            m_Sink->FrameState(m_Id, Text);
        if (m_Sink && Text == "complete" && !m_LoadPending)
            m_Sink->FrameState(m_Id, "loaded");
        Release();
        return S_OK;
    }
    STDMETHODIMP OnRequestEdit(DISPID) override { return S_OK; }

private:
    ~FrameNotify() { assert(!m_Point && !m_Document && !m_Window); }

    LONG m_Refs = 1;
    ViewSink *m_Sink;
    std::string m_Id;
    IHTMLDocument2 *m_Document = nullptr;
    IConnectionPoint *m_Point = nullptr;
    DWORD m_Cookie = 0;
    IUnknown *m_Window = nullptr;
    std::string m_Url;
    bool m_Tracked = false;
    bool m_Navigated = false;
    bool m_Loaded = false;
    bool m_LoadPending = false;
};

void
FrameSite::Attach(IUnknown *Window, FrameNotify *Notify)
{
    assert(!m_Window && !m_Notify && Window);
    m_Window = Window;
    m_Window->AddRef();
    m_Notify = Notify;
    if (m_Notify)
        m_Notify->AddRef();
}

void
FrameSite::Detach()
{
    if (m_Window)
        m_Window->Release();
    m_Window = nullptr;
    if (m_Notify)
        m_Notify->Release();
    m_Notify = nullptr;
    m_Sink = nullptr;
}

STDMETHODIMP
FrameSite::Navigating(std::string &Url)
{
    IUnknown *Window = m_Window;
    FrameNotify *Notify = m_Notify;
    HRESULT hr = S_OK;

    if (!m_Sink || !Window || !Notify)
        return S_OK;
    AddRef();
    Window->AddRef();
    Notify->AddRef();
    m_Sink->FrameAddress(Url);
    if (!m_Sink->FrameNavigating(Window, m_Name, Url, false))
        hr = S_FALSE;
    else if (m_Sink)
        Notify->Track(Window, Url);
    Notify->Release();
    Window->Release();
    Release();
    return hr;
}

STDMETHODIMP_(void)
FrameSite::LoadFires(bool Done)
{
    FrameNotify *Notify = m_Notify;

    if (!Notify)
        return;
    Notify->AddRef();
    Notify->LoadFires(Done);
    Notify->Release();
}

struct ChildFrame
{
    FrameNotify *Notify = nullptr;
    FrameSite *Site = nullptr;
    IOleObject *Object = nullptr;
    IOleInPlaceObject *InPlace = nullptr;
    IHTMLWindow2 *Window = nullptr;
    double Handle = -1;
    bool Loaded = false;
};

class ChildFrames
{
public:
    std::map<std::string, ChildFrame> Items;
    bool Navigated = false;
    bool Closed = false;
    LONG Users = 0;
};

class ChildFramesUser
{
public:
    explicit ChildFramesUser(ChildFrames *Frames) : m_Frames(Frames)
    {
        assert(Frames && !Frames->Closed);
        m_Frames->Users++;
    }
    ~ChildFramesUser()
    {
        assert(m_Frames->Users > 0);
        if (!--m_Frames->Users && m_Frames->Closed)
            delete m_Frames;
    }
    ChildFramesUser(const ChildFramesUser &) = delete;
    ChildFramesUser &operator=(const ChildFramesUser &) = delete;

private:
    ChildFrames *m_Frames;
};

static void
ReleaseFrame(ChildFrame &Frame)
{
    if (Frame.Notify)
    {
        Frame.Notify->Unadvise();
        Frame.Notify->Release();
    }
    if (Frame.InPlace)
    {
        Frame.InPlace->InPlaceDeactivate();
        Frame.InPlace->Release();
    }
    if (Frame.Object)
    {
        Frame.Object->Close(OLECLOSE_NOSAVE);
        Frame.Object->SetClientSite(nullptr);
        Frame.Object->Release();
    }
    if (Frame.Window)
        Frame.Window->Release();
    if (Frame.Site)
    {
        Frame.Site->Detach();
        Frame.Site->Release();
    }
    Frame = ChildFrame();
}

static HRESULT
LoadFrame(IOleObject *Object, const std::string &Url)
{
    IPersistStreamInit *Blank = nullptr;
    IPersistMoniker *Persist = nullptr;
    IMoniker *Moniker = nullptr;
    HRESULT hr;

    if (Url.empty() || Url == "about:blank")
    {
        hr = Object->QueryInterface(IID_IPersistStreamInit, (void **)&Blank);
        if (FAILED(hr))
            return hr;
        hr = Blank->InitNew();
        Blank->Release();
        return hr;
    }
    hr = CreateURLMonikerEx(nullptr, Utf8ToWide(Url).c_str(), &Moniker, URL_MK_UNIFORM);
    if (FAILED(hr))
        return hr;
    hr = Object->QueryInterface(IID_IPersistMoniker, (void **)&Persist);
    if (SUCCEEDED(hr))
    {
        hr = Persist->Load(FALSE, Moniker, nullptr, 0);
        Persist->Release();
    }
    Moniker->Release();
    return hr;
}

static HRESULT
NavigateFrame(ChildFrames *Frames, ChildFrame &Frame, ViewSink *Sink, const std::string &Name, std::string Url)
{
    FrameNotify *Notify = Frame.Notify;
    IOleObject *Object = Frame.Object;
    IHTMLWindow2 *Window = Frame.Window;
    bool First, Kept;
    HRESULT hr;

    assert(Frames && Sink && Object && Window);
    if (Notify)
        Notify->Untrack();
    if (!Notify || Url.empty() || Url.rfind("about:", 0) == 0)
        return LoadFrame(Object, Url);
    Notify->AddRef();
    Object->AddRef();
    Window->AddRef();
    First = !Frames->Navigated;
    Frames->Navigated = true;
    Sink->FrameAddress(Url);
    Kept = Frame.Loaded;
    if (Sink->FrameNavigating(Window, Name, Url, First))
    {
        Notify->Track(Window, Url);
        Kept = false;
    }
    else
        Url = "about:blank";
    hr = Frames->Closed ? E_ABORT : Kept ? S_OK : LoadFrame(Object, Url);
    Window->Release();
    Object->Release();
    Notify->Release();
    return hr;
}

ChildFrames *
CreateChildFrames()
{
    return new (std::nothrow) ChildFrames;
}

void
BeforeUnloadChildFrames(ChildFrames *Frames)
{
    std::vector<IOleCommandTarget *> Targets;

    if (!Frames)
        return;
    for (auto &Entry : Frames->Items)
    {
        IOleCommandTarget *Target = nullptr;

        if (Entry.second.Object && SUCCEEDED(Entry.second.Object->QueryInterface(IID_IOleCommandTarget, (void **)&Target)) && Target)
            Targets.push_back(Target);
    }
    for (IOleCommandTarget *Target : Targets)
    {
        Target->Exec(nullptr, OLECMDID_ONUNLOAD, OLECMDEXECOPT_DONTPROMPTUSER, nullptr, nullptr);
        Target->Release();
    }
}

void
DestroyChildFrames(ChildFrames *Frames)
{
    if (!Frames)
        return;
    std::map<std::string, ChildFrame> Items;
    Items.swap(Frames->Items);
    for (auto &Entry : Items)
        ReleaseFrame(Entry.second);
    assert(Frames->Items.empty() && !Frames->Closed);
    Frames->Closed = true;
    if (!Frames->Users)
        delete Frames;
}

void
AttachChildFrame(ChildFrames *Frames, HWND View, ViewSink *Sink, FrameRequest &Request)
{
    IHTMLDocument2 *Document = nullptr;
    IOleInPlaceObject *InPlace = nullptr;
    IOleObject *Object;
    FrameSite *Site;
    IUnknown *Owner;
    RECT Empty = {};
    ChildFrame Frame;
    HRESULT hr;

    assert(Frames && Sink && IsWindow(View));
    ChildFramesUser User(Frames);
    auto Found = Frames->Items.find(Request.Id);
    if (Found != Frames->Items.end())
    {
        Request.Handle = Found->second.Handle;
        if (Request.Reload)
            NavigateFrame(Frames, Found->second, Sink, Request.Name, Request.Url);
        return;
    }
    Owner = Sink->FrameOwner();
    hr = CreateFrameDocument(Owner, Request.Name, IID_IOleObject, (void **)&Frame.Object);
    if (Owner)
        Owner->Release();
    if (FAILED(hr) || !Frame.Object)
        return;
    Frame.Site = new (std::nothrow) FrameSite(View, Sink, Request.Name);
    if (!Frame.Site)
    {
        ReleaseFrame(Frame);
        return;
    }
    Frame.Object->SetClientSite(Frame.Site);
    Frame.Notify = new (std::nothrow) FrameNotify(Sink, Request.Id);
    if (Frame.Notify && FAILED(Frame.Notify->Advise(Frame.Object)))
    {
        Frame.Notify->Release();
        Frame.Notify = nullptr;
    }
    hr = Frame.Object->QueryInterface(IID_IHTMLDocument2, (void **)&Document);
    if (SUCCEEDED(hr))
    {
        hr = Document->get_parentWindow(&Frame.Window);
        Document->Release();
    }
    if (SUCCEEDED(hr) && !Frame.Window)
        hr = E_FAIL;
    if (SUCCEEDED(hr))
        Frame.Handle = Sink->HostObject(Frame.Window);
    if (FAILED(hr) || Frame.Handle <= 0 || Frames->Closed)
    {
        ReleaseFrame(Frame);
        return;
    }
    Frame.Site->Attach(Frame.Window, Frame.Notify);
    /* The load calls the host and the script, which may ask for this frame again or close the page: it is listed first */
    Found = Frames->Items.emplace(Request.Id, Frame).first;
    Object = Frame.Object;
    Site = Frame.Site;
    Object->AddRef();
    Site->AddRef();
    Found->second.Loaded = true;
    hr = NavigateFrame(Frames, Frame, Sink, Request.Name, Request.Url);
    if (SUCCEEDED(hr) && !Frames->Closed)
        hr = Object->DoVerb(OLEIVERB_INPLACEACTIVATE, nullptr, Site, 0, View, &Empty);
    if (SUCCEEDED(hr) && !Frames->Closed)
        hr = Object->QueryInterface(IID_IOleInPlaceObject, (void **)&InPlace);
    /* The list of a closed page is empty: its frames are released already */
    if (!Frames->Closed)
    {
        assert(Found->second.Object == Object && !Found->second.InPlace);
        if (SUCCEEDED(hr))
        {
            Found->second.InPlace = InPlace;
            InPlace = nullptr;
            Request.Handle = Frame.Handle;
        }
        else
        {
            Frame = Found->second;
            Frames->Items.erase(Found);
            ReleaseFrame(Frame);
        }
    }
    if (InPlace)
        InPlace->Release();
    Site->Release();
    Object->Release();
}

litehtml::element::ptr
FindElement(const litehtml::element::ptr &Element, const std::string &Id)
{
    const char *Value = Element->get_attr("data-lntid");

    if (Value && Id == Value)
        return Element;
    for (const auto &Child : Element->children())
    {
        litehtml::element::ptr Found = FindElement(Child, Id);
        if (Found)
            return Found;
    }
    return nullptr;
}

void
PlaceChildFrames(ChildFrames *Frames, const std::shared_ptr<litehtml::document> &Document, int ScrollY)
{
    assert(Frames);
    for (auto &Entry : Frames->Items)
    {
        litehtml::element::ptr Element = Document && Document->root() ? FindElement(Document->root(), Entry.first) : nullptr;
        RECT Rect = {}, Clip = {};

        /* FIXME: frame elements of a frameset get no layout box, so their documents stay hidden */
        if (Element && Element->get_render_item() && Element->css().get_display() != litehtml::display_none)
        {
            litehtml::position Place = Element->get_placement(), Part = VisiblePart(Element, Place);

            Rect.left = (LONG)std::lround(Place.x.value());
            Rect.top = (LONG)std::lround(Place.y.value()) - ScrollY;
            Rect.right = Rect.left + (LONG)std::lround(Place.width.value());
            Rect.bottom = Rect.top + (LONG)std::lround(Place.height.value());
            Clip.left = (LONG)std::lround(Part.x.value());
            Clip.top = (LONG)std::lround(Part.y.value()) - ScrollY;
            Clip.right = Clip.left + (LONG)std::lround(Part.width.value());
            Clip.bottom = Clip.top + (LONG)std::lround(Part.height.value());
        }
        /* a frame that is still being made takes its place with the next layout */
        if (Entry.second.InPlace)
            Entry.second.InPlace->SetObjectRects(&Rect, &Clip);
    }
}

struct DialogState
{
    HWND View = nullptr;
    bool Done = false;
};

static LRESULT CALLBACK
DialogProc(HWND Hwnd, UINT Message, WPARAM WParam, LPARAM LParam)
{
    DialogState *State = (DialogState *)GetWindowLongPtrW(Hwnd, GWLP_USERDATA);

    switch (Message)
    {
        case WM_SIZE:
            if (State && State->View)
                MoveWindow(State->View, 0, 0, LOWORD(LParam), HIWORD(LParam), TRUE);
            return 0;
        case WM_CLOSE:
            if (State)
            {
                State->Done = true;
                return 0;
            }
            break;
        case WM_DESTROY:
            if (State)
            {
                State->Done = true;
                State->View = nullptr;
            }
            break;
    }
    return DefWindowProcW(Hwnd, Message, WParam, LParam);
}

static bool
Primitive(const ScriptValue &Value)
{
    switch (Value.Type)
    {
        case ScriptValue::Kind::Undefined:
        case ScriptValue::Kind::Null:
        case ScriptValue::Kind::Boolean:
        case ScriptValue::Kind::Number:
        case ScriptValue::Kind::String:
            return true;
        default:
            return false;
    }
}

void
ShowModalDialog(HWND View, const LNTWEB_HOST &Host, ModalRequest &Request)
{
    WNDCLASSEXW Class = { sizeof(Class) };
    LNTWEB_HOST Child = Host;
    DocumentInfo Info;
    DialogState State;
    PSTR Data = nullptr;
    SIZE_T Length = 0;
    RECT Client, Outer, Current, Work;
    HWND Owner = GetAncestor(View, GA_ROOT), Frame;
    bool OwnerEnabled;
    ScriptValue Value;

    assert(Primitive(Request.Arguments));
    Request.Result = ScriptValue();
    if (!Host.Fetch || !Host.Fetch(Host.Context, Request.Url.c_str(), &Data, &Length))
        return;
    /* FIXME: the dialog document is read as UTF-8 whatever its declared charset */
    std::string Html(Data ? Data : "", Data ? Length : 0);
    if (Data && Host.Free)
        Host.Free(Host.Context, Data);
    if (!GetClassInfoExW(Module, LNTWEB_DIALOG_CLASS, &Class))
    {
        Class.cbSize = sizeof(Class);
        Class.lpfnWndProc = DialogProc;
        Class.hInstance = Module;
        Class.hCursor = LoadCursorW(nullptr, (LPCWSTR)IDC_ARROW);
        Class.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
        Class.lpszClassName = LNTWEB_DIALOG_CLASS;
        if (!RegisterClassExW(&Class) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
            return;
    }
    /* FIXME: the dialog caption does not follow the document title */
    /* FIXME: the default dialog size is INFO_NEEDED; the system default window size stands in */
    Frame = CreateWindowExW(LNTWEB_DIALOG_EX_STYLE, LNTWEB_DIALOG_CLASS, L"", LNTWEB_DIALOG_STYLE, CW_USEDEFAULT,
                            CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, Owner, nullptr, Module, nullptr);
    if (!Frame)
        return;
    SetWindowLongPtrW(Frame, GWLP_USERDATA, (LONG_PTR)&State);
    GetClientRect(Frame, &Client);
    GetWindowRect(Frame, &Current);
    int Width = std::isnan(Request.Width) ? (int)Client.right
                                          : std::max((int)std::lround(Request.Width), LNTWEB_DIALOG_MIN_WIDTH);
    int Height = std::isnan(Request.Height) ? (int)Client.bottom
                                            : std::max((int)std::lround(Request.Height), LNTWEB_DIALOG_MIN_HEIGHT);
    Outer = { 0, 0, Width, Height };
    AdjustWindowRectEx(&Outer, LNTWEB_DIALOG_STYLE, FALSE, LNTWEB_DIALOG_EX_STYLE);
    int OuterWidth = Outer.right - Outer.left, OuterHeight = Outer.bottom - Outer.top;
    int X = Current.left, Y = Current.top;
    if (Request.Center && SystemParametersInfoW(SPI_GETWORKAREA, 0, &Work, 0))
    {
        X = Work.left + (Work.right - Work.left - OuterWidth) / 2;
        Y = Work.top + (Work.bottom - Work.top - OuterHeight) / 2;
    }
    if (!std::isnan(Request.Left))
        X = (int)std::lround(Request.Left);
    if (!std::isnan(Request.Top))
        Y = (int)std::lround(Request.Top);
    SetWindowPos(Frame, nullptr, X, Y, OuterWidth, OuterHeight, SWP_NOZORDER | SWP_NOACTIVATE);

    Child.Navigate = nullptr;
    Child.Hover = nullptr;
    State.View = LntWebCreate(Frame, 1, &Child);
    if (!State.View)
    {
        SetWindowLongPtrW(Frame, GWLP_USERDATA, 0);
        DestroyWindow(Frame);
        return;
    }
    GetClientRect(Frame, &Client);
    MoveWindow(State.View, 0, 0, Client.right, Client.bottom, FALSE);
    Info.Dialog = true;
    Info.DialogArguments = Request.Arguments;
    LoadView(State.View, Html, Request.Url, true, Info);

    OwnerEnabled = Owner && IsWindowEnabled(Owner);
    if (OwnerEnabled)
        EnableWindow(Owner, FALSE);
    ShowWindow(Frame, SW_SHOWNORMAL);
    while (!State.Done)
    {
        MSG Message;
        BOOL Got = GetMessageW(&Message, nullptr, 0, 0);

        if (Got <= 0)
        {
            if (!Got)
                PostQuitMessage((int)Message.wParam);
            break;
        }
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
    if (State.View && EvaluateScript(ViewScript(State.View), "__lntDialogResult()", Value) && Primitive(Value))
        Request.Result = Value;
    if (OwnerEnabled)
        EnableWindow(Owner, TRUE);
    if (IsWindow(Frame))
    {
        SetWindowLongPtrW(Frame, GWLP_USERDATA, 0);
        DestroyWindow(Frame);
    }
}

}
