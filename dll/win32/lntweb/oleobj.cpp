/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     OLE embedding interfaces of the HTML document
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "documentp.h"

namespace lntweb
{
static std::string
EscapeHtml(const std::string &Text)
{
    std::string Result;

    for (char Character : Text)
    {
        switch (Character)
        {
            case '&': Result += "&amp;"; break;
            case '<': Result += "&lt;"; break;
            case '>': Result += "&gt;"; break;
            case '"': Result += "&quot;"; break;
            default: Result += Character;
        }
    }
    return Result;
}

static bool
ReadGlobal(IDataObject *Data, CLIPFORMAT Format, std::string &Bytes)
{
    FORMATETC Etc = { Format, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
    STGMEDIUM Medium = {};
    bool Read = false;

    if (!Format || FAILED(Data->GetData(&Etc, &Medium)))
        return false;
    if (Medium.tymed == TYMED_HGLOBAL && Medium.hGlobal)
    {
        const char *Source = (const char *)GlobalLock(Medium.hGlobal);
        if (Source)
        {
            Bytes.assign(Source, GlobalSize(Medium.hGlobal));
            GlobalUnlock(Medium.hGlobal);
            Read = true;
        }
    }
    ReleaseStgMedium(&Medium);
    return Read;
}

static std::string
WideBytes(const std::string &Bytes)
{
    size_t Length = 0, Count = Bytes.size() / sizeof(WCHAR);
    const WCHAR *Text = reinterpret_cast<const WCHAR *>(Bytes.data());

    while (Length < Count && Text[Length])
        Length++;
    return WideToUtf8(std::wstring(Text, Length));
}

static long
HtmlOffset(const std::string &Data, const char *Key)
{
    size_t At = Data.find(Key);

    if (At == std::string::npos)
        return -1;
    return strtol(Data.c_str() + At + strlen(Key), nullptr, 10);
}

static bool
HtmlFromClipboard(const std::string &Bytes, std::string &Html)
{
    std::string Data(Bytes.data(), strnlen(Bytes.data(), Bytes.size()));
    long Size = (long)Data.size();
    long Start = HtmlOffset(Data, "StartHTML:"), End = HtmlOffset(Data, "EndHTML:");
    long FragmentStart = HtmlOffset(Data, "StartFragment:"), FragmentEnd = HtmlOffset(Data, "EndFragment:");

    if (Start >= 0 && Start < Size && End > Start)
    {
        Html = Data.substr(Start, std::min(End, Size) - Start);
        return true;
    }
    if (FragmentStart >= 0 && FragmentStart < Size && FragmentEnd > FragmentStart)
    {
        Html = "<html><head></head><body>" + Data.substr(FragmentStart, std::min(FragmentEnd, Size) - FragmentStart) +
               "</body></html>";
        return true;
    }
    return false;
}

std::string
ClipboardHtml(const std::string &Fragment)
{
    static const char Header[] = "Version:0.9\r\nStartHTML:%010u\r\nEndHTML:%010u\r\nStartFragment:%010u\r\n"
                                 "EndFragment:%010u\r\n";
    std::string Before = "<html><body>\r\n<!--StartFragment-->", After = "<!--EndFragment-->\r\n</body></html>";
    char Text[160];
    int HeaderLength = snprintf(Text, sizeof(Text), Header, 0u, 0u, 0u, 0u);
    unsigned StartHtml = (unsigned)HeaderLength, StartFragment = StartHtml + (unsigned)Before.size();
    unsigned EndFragment = StartFragment + (unsigned)Fragment.size(), EndHtml = EndFragment + (unsigned)After.size();

    snprintf(Text, sizeof(Text), Header, StartHtml, EndHtml, StartFragment, EndFragment);
    return std::string(Text) + Before + Fragment + After;
}

static HRESULT
WriteTextFile(LPCWSTR Path, const std::string &Text)
{
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD Written = 0;
    BOOL Done;

    if (File == INVALID_HANDLE_VALUE)
        return HRESULT_FROM_WIN32(GetLastError());
    Done = WriteFile(File, Text.data(), (DWORD)Text.size(), &Written, nullptr);
    CloseHandle(File);
    if (!Done)
        return HRESULT_FROM_WIN32(GetLastError());
    return Written == Text.size() ? S_OK : STG_E_MEDIUMFULL;
}

class EnumUnknown : public IEnumUnknown
{
public:
    explicit EnumUnknown(const std::vector<IUnknown *> &Items, size_t Position = 0);
    virtual ~EnumUnknown();

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override;
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_Refs); }
    STDMETHODIMP_(ULONG) Release() override;
    STDMETHODIMP Next(ULONG Count, IUnknown **Items, ULONG *Fetched) override;
    STDMETHODIMP Skip(ULONG Count) override;
    STDMETHODIMP Reset() override;
    STDMETHODIMP Clone(IEnumUnknown **Clone) override;

private:
    LONG m_Refs = 1;
    std::vector<IUnknown *> m_Items;
    size_t m_Position;
};

class VerbEnum : public IEnumOLEVERB
{
public:
    explicit VerbEnum(ULONG Position = 0) : m_Position(Position) {}

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override;
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_Refs); }
    STDMETHODIMP_(ULONG) Release() override;
    STDMETHODIMP Next(ULONG Count, OLEVERB *Verbs, ULONG *Fetched) override;
    STDMETHODIMP Skip(ULONG Count) override;
    STDMETHODIMP Reset() override;
    STDMETHODIMP Clone(IEnumOLEVERB **Copy) override;

private:
    virtual ~VerbEnum() = default;

    LONG m_Refs = 1;
    ULONG m_Position;
};

class SnapshotData : public IDataObject
{
public:
    void Add(CLIPFORMAT Format, const std::string &Bytes) { m_Items.emplace_back(Format, Bytes); }

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override;
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_Refs); }
    STDMETHODIMP_(ULONG) Release() override;
    STDMETHODIMP GetData(FORMATETC *Format, STGMEDIUM *Medium) override;
    STDMETHODIMP GetDataHere(FORMATETC *Format, STGMEDIUM *Medium) override;
    STDMETHODIMP QueryGetData(FORMATETC *Format) override;
    STDMETHODIMP GetCanonicalFormatEtc(FORMATETC *In, FORMATETC *Out) override;
    STDMETHODIMP SetData(FORMATETC *, STGMEDIUM *, BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP EnumFormatEtc(DWORD Direction, IEnumFORMATETC **Formats) override;
    STDMETHODIMP DAdvise(FORMATETC *, DWORD, IAdviseSink *, DWORD *) override { return OLE_E_ADVISENOTSUPPORTED; }
    STDMETHODIMP DUnadvise(DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }
    STDMETHODIMP EnumDAdvise(IEnumSTATDATA **) override { return OLE_E_ADVISENOTSUPPORTED; }

private:
    virtual ~SnapshotData() = default;
    const std::string *Find(const FORMATETC *Format) const;

    LONG m_Refs = 1;
    std::vector<std::pair<CLIPFORMAT, std::string>> m_Items;
};

STDMETHODIMP
Document::SetClientSite(IOleClientSite *Site)
{
    Trace(Site ? "SetClientSite" : "SetClientSite(NULL)");
    IServiceProvider *Services = nullptr;
    IOleWindow *OleWindow = nullptr;
    IOleCommandTarget *Target;
    bool HostUISetup;

    if (Site == m_Site)
        return S_OK;
    if (!Site)
    {
        ReleasePlugins();
        InPlaceDeactivate();
    }
    if (m_Site)
        m_UserMode = UserMode::Unknown;
    if (m_UIHandler && !m_CustomUI)
    {
        m_UIHandler->Release();
        m_UIHandler = nullptr;
    }
    ReleaseHostServices();
    if (m_Site)
        m_Site->Release();
    m_Site = Site;
    if (!m_Site)
        return S_OK;
    m_Site->AddRef();
    HostUISetup = m_HostUISetup;
    if (!m_UIHandler)
    {
        m_CustomUI = false;
        if (FAILED(m_Site->QueryInterface(IID_IDocHostUIHandler, (void **)&m_UIHandler)))
            m_UIHandler = nullptr;
    }
    if (m_UIHandler)
    {
        DOCHOSTUIINFO Info = {};

        Info.cbSize = sizeof(Info);
        if (SUCCEEDED(m_UIHandler->GetHostInfo(&Info)))
        {
            CoTaskMemFree(Info.pchHostCss);
            CoTaskMemFree(Info.pchHostNS);
        }
        if (!HostUISetup)
        {
            IDocHostUIHandler2 *Handler2 = nullptr;
            LPOLESTR KeyPath = nullptr;

            if (m_UIHandler->GetOptionKeyPath(&KeyPath, 0) == S_OK && KeyPath)
                CoTaskMemFree(KeyPath);
            if (SUCCEEDED(m_UIHandler->QueryInterface(IID_IDocHostUIHandler2, (void **)&Handler2)) && Handler2)
            {
                KeyPath = nullptr;
                if (Handler2->GetOverrideKeyPath(&KeyPath, 0) == S_OK && KeyPath)
                    CoTaskMemFree(KeyPath);
                Handler2->Release();
            }
            m_HostUISetup = true;
        }
    }
    if (SUCCEEDED(m_Site->QueryInterface(IID_IOleWindow, (void **)&OleWindow)) && OleWindow)
    {
        HWND Ignored = nullptr;

        OleWindow->GetWindow(&Ignored);
        OleWindow->Release();
    }
    if (SUCCEEDED(m_Site->QueryInterface(IID_IServiceProvider, (void **)&Services)) && Services)
    {
        if (FAILED(Services->QueryService(IID_IShellBrowser, IID_IBrowserService, (void **)&m_BrowserService)))
            m_BrowserService = nullptr;
        if (m_BrowserService && FAILED(m_BrowserService->GetTravelLog(&m_TravelLog)))
            m_TravelLog = nullptr;
    }
    Target = ClientCommandTarget();
    if (Target)
    {
        OLECMD Command = { OLECMDID_SETPROGRESSTEXT, 0 };

        if (!HostUISetup)
        {
            IHTMLWindow2 *Window = nullptr;

            if (SUCCEEDED(get_parentWindow(&Window)) && Window)
            {
                VARIANT Value;

                V_VT(&Value) = VT_UNKNOWN;
                V_UNKNOWN(&Value) = Window;
                Target->Exec(&CGID_DocHostCmdPriv, DOCHOST_DOCCANNAVIGATE, 0, &Value, nullptr);
                Window->Release();
            }
            if (m_BrowserService)
            {
                if (FAILED(m_BrowserService->QueryInterface(IID_IDocObjectService, (void **)&m_DocObjectService)))
                    m_DocObjectService = nullptr;
                if (m_DocObjectService && Services &&
                    FAILED(Services->QueryService(IID_IWebBrowserApp, IID_IWebBrowser2, (void **)&m_WebBrowser)))
                {
                    m_WebBrowser = nullptr;
                }
            }
        }
        CallDocView84();
        Target->QueryStatus(nullptr, 1, &Command, nullptr);
        SetProgress(Target);
        Target->Release();
    }
    if (Services)
        Services->Release();
    if (m_UserMode == UserMode::Unknown)
        m_OleControl.OnAmbientPropertyChange(DISPID_AMBIENT_USERMODE);
    m_OleControl.OnAmbientPropertyChange(DISPID_AMBIENT_OFFLINEIFNOTCONNECTED);
    {
        VARIANT Silent;

        if (SUCCEEDED(GetAmbient(m_Site, DISPID_AMBIENT_SILENT, &Silent)))
            VariantClear(&Silent);
    }
    m_OleControl.OnAmbientPropertyChange(DISPID_AMBIENT_USERAGENT);
    m_OleControl.OnAmbientPropertyChange(DISPID_AMBIENT_PALETTE);
    return S_OK;
}

STDMETHODIMP
Document::GetClientSite(IOleClientSite **Site)
{
    if (!Site)
        return E_POINTER;
    *Site = m_Site;
    if (m_Site)
        m_Site->AddRef();
    return S_OK;
}

STDMETHODIMP
Document::Close(DWORD)
{
    ScriptValue Ignored;

    Trace("Close");
    StopLoading();
    RunHook("__lntUnload()", Ignored);
    CloseFrame();
    InPlaceDeactivate();
    Revoke();
    LockContainer(false);
    if (m_AdviseHolder)
        m_AdviseHolder->SendOnClose();
    return S_OK;
}

STDMETHODIMP
Document::DoVerb(LONG Verb, LPMSG, IOleClientSite *ActiveSite, LONG, HWND, LPCRECT Rect)
{
    Trace("DoVerb " + std::to_string(Verb));
    IOleClientSite *Site = ActiveSite ? ActiveSite : m_Site;
    IOleDocumentSite *DocumentSite = nullptr;
    IOleInPlaceSite *InPlaceSite = nullptr;
    HRESULT hr;

    switch (Verb)
    {
        case OLEIVERB_SHOW:
        case OLEIVERB_PRIMARY:
        case OLEIVERB_UIACTIVATE:
        case OLEIVERB_INPLACEACTIVATE:
            break;
        case OLEIVERB_HIDE:
            return InPlaceDeactivate();
        default:
            return OLEOBJ_S_INVALIDVERB;
    }
    if (!Site)
        return E_INVALIDARG;
    if (SUCCEEDED(Site->QueryInterface(IID_IOleDocumentSite, (void **)&DocumentSite)) && DocumentSite)
    {
        LockContainer(true);
        hr = DocumentSite->ActivateMe(static_cast<IOleDocumentView *>(this));
        DocumentSite->Release();
        return hr;
    }
    hr = Site->QueryInterface(IID_IOleInPlaceSite, (void **)&InPlaceSite);
    if (FAILED(hr) || !InPlaceSite)
    {
        Trace("DoVerb: site has no IOleInPlaceSite");
        return E_NOINTERFACE;
    }
    if (Rect)
        m_Rect = *Rect;
    hr = Activate(InPlaceSite, Rect, Verb != OLEIVERB_INPLACEACTIVATE);
    InPlaceSite->Release();
    return hr;
}

STDMETHODIMP
Document::GetUserClassID(CLSID *Clsid)
{
    return GetClassID(Clsid);
}

STDMETHODIMP
Document::SetExtent(DWORD Aspect, SIZEL *Size)
{
    if (!Size)
        return E_INVALIDARG;
    if (Size->cx < 0 || Size->cy < 0)
        return E_FAIL;
    if (Aspect != DVASPECT_CONTENT)
        return E_INVALIDARG;
    m_Extent = *Size;
    return S_OK;
}

STDMETHODIMP
Document::GetExtent(DWORD Aspect, SIZEL *Size)
{
    if (!Size || Aspect != DVASPECT_CONTENT)
        return E_INVALIDARG;
    *Size = m_Extent;
    return S_OK;
}

STDMETHODIMP
Document::Advise(IAdviseSink *Sink, DWORD *Cookie)
{
    HRESULT hr;

    if (!Cookie)
        return E_INVALIDARG;
    if (!Sink)
    {
        *Cookie = 0;
        return E_INVALIDARG;
    }
    if (!m_AdviseHolder)
    {
        hr = CreateOleAdviseHolder(&m_AdviseHolder);
        if (FAILED(hr))
        {
            m_AdviseHolder = nullptr;
            return hr;
        }
    }
    return m_AdviseHolder->Advise(Sink, Cookie);
}

STDMETHODIMP
Document::Unadvise(DWORD Cookie)
{
    if (!m_AdviseHolder)
        return OLE_E_NOCONNECTION;
    return m_AdviseHolder->Unadvise(Cookie);
}

STDMETHODIMP
Document::EnumAdvise(IEnumSTATDATA **Advise)
{
    if (!Advise)
        return E_INVALIDARG;
    *Advise = nullptr;
    if (!m_AdviseHolder)
        return S_OK;
    return m_AdviseHolder->EnumAdvise(Advise);
}

STDMETHODIMP
Document::GetMiscStatus(DWORD, DWORD *Status)
{
    *Status = 0;
    return S_OK;
}

STDMETHODIMP
Document::UIDeactivate()
{
    m_Focus = false;
    if (!m_UIActive)
        return S_OK;
    m_UIActive = false;
    if (m_UIWindow)
        m_UIWindow->SetActiveObject(nullptr, nullptr);
    if (m_Frame)
        m_Frame->SetActiveObject(nullptr, nullptr);
    if (m_UIHandler)
        m_UIHandler->HideUI();
    if (m_ActiveSite)
        m_ActiveSite->OnUIDeactivate(FALSE);
    return S_OK;
}

STDMETHODIMP
Document::InPlaceDeactivate()
{
    IOleInPlaceSiteEx *SiteEx = nullptr;

    UIDeactivate();
    m_WindowActive = false;
    if (!m_InPlaceActive)
        return S_OK;
    ShowWindow(m_View, SW_HIDE);
    SetParent(m_View, m_Parking);
    m_Focus = false;
    NotifyFocus();
    m_InPlaceActive = false;
    NotifyInPlace();
    if (m_ActiveSite)
    {
        if (SUCCEEDED(m_ActiveSite->QueryInterface(IID_IOleInPlaceSiteEx, (void **)&SiteEx)) && SiteEx)
        {
            SiteEx->OnInPlaceDeactivateEx(TRUE);
            SiteEx->Release();
        }
        else
        {
            m_ActiveSite->OnInPlaceDeactivate();
        }
    }
    ReleaseSite();
    return S_OK;
}

STDMETHODIMP
Document::CreateView(IOleInPlaceSite *Site, IStream *State, DWORD, IOleDocumentView **View)
{
    if (!View)
        return E_POINTER;
    *View = nullptr;
    SetInPlaceSite(Site);
    if (State)
    {
        HRESULT hr = ApplyViewState(State);

        if (FAILED(hr))
            return hr;
    }
    *View = static_cast<IOleDocumentView *>(this);
    AddRef();
    return S_OK;
}

STDMETHODIMP
Document::GetDocMiscStatus(DWORD *Status)
{
    if (!Status)
        return E_POINTER;
    *Status = DOCMISC_SUPPORTCOMPLEXRECTANGLES;
    return S_OK;
}

STDMETHODIMP
Document::EnumViews(IEnumOleDocumentViews **Views, IOleDocumentView **View)
{
    *Views = nullptr;
    *View = static_cast<IOleDocumentView *>(this);
    AddRef();
    return S_OK;
}

STDMETHODIMP
Document::SetInPlaceSite(IOleInPlaceSite *Site)
{
    if (Site == m_ViewSite)
        return S_OK;
    if (m_ViewSite)
    {
        if (m_ActiveSite == m_ViewSite)
            InPlaceDeactivate();
        m_ViewSite->Release();
    }
    m_ViewSite = Site;
    if (m_ViewSite)
        m_ViewSite->AddRef();
    m_RequestUIActivate = true;
    return S_OK;
}

STDMETHODIMP
Document::GetInPlaceSite(IOleInPlaceSite **Site)
{
    *Site = m_ViewSite;
    if (m_ViewSite)
        m_ViewSite->AddRef();
    return S_OK;
}

STDMETHODIMP
Document::GetDocument(IUnknown **Unknown)
{
    return QueryInterface(IID_IUnknown, (void **)Unknown);
}

STDMETHODIMP
Document::SetRect(LPRECT Rect)
{
    if (!Rect)
        return E_INVALIDARG;
    m_Rect = *Rect;
    if (m_InPlaceActive)
        SetWindowPos(m_View, nullptr, Rect->left, Rect->top, Rect->right - Rect->left, Rect->bottom - Rect->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    return S_OK;
}

STDMETHODIMP
Document::GetRect(LPRECT Rect)
{
    if (!Rect)
        return E_INVALIDARG;
    *Rect = m_Rect;
    return S_OK;
}

STDMETHODIMP
Document::Show(BOOL Visible)
{
    if (!Visible)
    {
        if (m_InPlaceActive)
            ShowWindow(m_View, SW_HIDE);
        return S_OK;
    }
    if (!m_ViewSite)
        return E_UNEXPECTED;
    if (!m_InPlaceActive)
    {
        HRESULT hr = Activate(m_ViewSite, IsRectEmpty(&m_Rect) ? nullptr : &m_Rect, false);

        if (FAILED(hr))
            return hr;
    }
    UpdateDoc(LNTWEB_UPDATE_UI);
    ShowWindow(m_View, SW_SHOW);
    /* from now on closing the view ends the page */
    m_ViewShown = true;
    return S_OK;
}

STDMETHODIMP
Document::UIActivate(BOOL Activate)
{
    if (!m_ViewSite)
    {
        static const IID *const Sites[] = { &IID_IOleInPlaceSiteWindowless, &IID_IOleInPlaceSiteEx, &IID_IOleInPlaceSite };

        if (!m_Site)
            return E_UNEXPECTED;
        for (const IID *Site : Sites)
        {
            if (SUCCEEDED(m_Site->QueryInterface(*Site, (void **)&m_ViewSite)) && m_ViewSite)
                break;
            m_ViewSite = nullptr;
        }
        if (!m_ViewSite)
            return E_NOINTERFACE;
        m_RequestUIActivate = false;
        LockContainer(true);
    }
    if (!Activate)
        return UIDeactivate();
    return this->Activate(m_ViewSite, IsRectEmpty(&m_Rect) ? nullptr : &m_Rect, true);
}

STDMETHODIMP
Document::CloseView(DWORD)
{
    ScriptValue Ignored;

    /* Closing a view that showed the page ends the page; one that never showed it ends nothing */
    if (m_ViewShown)
        RunHook("__lntUnload()", Ignored);
    CloseFrame();
    return InPlaceDeactivate();
}

STDMETHODIMP
Document::Clone(IOleInPlaceSite *Site, IOleDocumentView **View)
{
    std::string Text;
    Document *Copy;

    if (!View)
        return E_POINTER;
    *View = nullptr;
    if (FAILED(Markup(Text)))
        Text = m_Html;
    Copy = new (std::nothrow) Document;
    if (!Copy)
        return E_OUTOFMEMORY;
    if (!Copy->Initialize())
    {
        static_cast<IHTMLDocument2 *>(Copy)->Release();
        return E_FAIL;
    }
    if (m_Moniker)
        Copy->SetMoniker(m_Moniker);
    Copy->m_PendingScroll = m_PendingScroll >= 0 ? m_PendingScroll : GetViewScroll(m_View);
    Copy->SetInPlaceSite(Site);
    Copy->SetRect(&m_Rect);
    Copy->BeginLoad(Text.empty() ? std::string(LNTWEB_BLANK) : "<!DOCTYPE html>" + Text, m_Url);
    *View = static_cast<IOleDocumentView *>(Copy);
    return S_OK;
}

STDMETHODIMP
Document::GetWindow(HWND *Window)
{
    if (!Window)
        return E_POINTER;
    *Window = m_InPlaceActive ? m_View : nullptr;
    return m_InPlaceActive ? S_OK : E_FAIL;
}

STDMETHODIMP
Document::SetObjectRects(LPCRECT Position, LPCRECT)
{
    if (!Position)
        return E_INVALIDARG;
    return SetRect((LPRECT)Position);
}

STDMETHODIMP
Document::GetClassID(CLSID *Clsid)
{
    if (!Clsid)
        return E_INVALIDARG;
    *Clsid = CLSID_HTMLDocument;
    return S_OK;
}

STDMETHODIMP
Document::Save(LPSTREAM Stream, BOOL)
{
    std::string Text;
    ULONG Written;
    HRESULT hr;

    if (!Stream)
        return E_INVALIDARG;
    hr = Markup(Text);
    if (FAILED(hr))
        return hr;
    hr = Stream->Write(Text.data(), (ULONG)Text.size(), &Written);
    if (SUCCEEDED(hr) && Written != Text.size())
        hr = STG_E_MEDIUMFULL;
    return hr;
}

STDMETHODIMP
Document::InitNew()
{
    IMoniker *Blank = nullptr;
    HRESULT hr = CreateURLMoniker(nullptr, L"about:blank", &Blank);

    if (FAILED(hr))
        return hr;
    StopLoading();
    PrepareForBinding(Blank, "about:blank");
    Blank->Release();
    QueryPendingUrl();
    SetState(READYSTATE_LOADING);
    LockContainer(true);
    QueueDownload(L"about:blank", false);
    BeginLoad(LNTWEB_BLANK, "about:blank");
    m_EmptyLoad = true;
    return S_OK;
}

void
Document::SetMoniker(IMoniker *Moniker)
{
    assert(Moniker);
    Moniker->AddRef();
    if (m_Moniker)
        m_Moniker->Release();
    m_Moniker = Moniker;
}

STDMETHODIMP
Document::Load(LPSTREAM Stream)
{
    IMoniker *Blank = nullptr;
    HRESULT hr;

    if (!Stream)
        return E_INVALIDARG;
    hr = CreateURLMoniker(nullptr, L"about:blank", &Blank);
    if (FAILED(hr))
        return hr;
    StopLoading();
    m_Info = DocumentInfo();
    m_Info.MimeName = MimeDisplayName(L"text/html");
    m_HistoryLoad = false;
    PrepareForBinding(Blank, "about:blank");
    Blank->Release();
    m_StreamLoad = true;
    QueryPendingUrl();
    SetState(READYSTATE_LOADING);
    LockContainer(true);
    QueueDownload(L"about:blank", true);
    BeginLoad(ReadStream(Stream), "about:blank");
    return S_OK;
}

STDMETHODIMP
Document::Load(BOOL, IMoniker *Moniker, LPBC Bind, DWORD)
{
    IMoniker *Mhtml = nullptr;
    IUnknown *Object = nullptr;
    HRESULT hr;

    if (!Moniker)
        return E_INVALIDARG;
    TakeClientSite(Bind);
    if (!m_Mhtml)
        return LoadMoniker(Moniker, Bind);
    hr = MimeOleObjectFromMoniker((BINDF)0, Moniker, Bind, IID_IUnknown, (void **)&Object, &Mhtml);
    if (FAILED(hr))
        return hr;
    assert(Mhtml);
    if (Object)
        Object->Release();
    hr = LoadMoniker(Mhtml, nullptr);
    Mhtml->Release();
    return hr;
}

ViewObject::~ViewObject()
{
    if (m_Sink)
        m_Sink->Release();
    if (m_Frozen)
        DeleteObject(m_Frozen);
}

STDMETHODIMP
ViewObject::QueryInterface(REFIID Iid, void **Object)
{
    return static_cast<IHTMLDocument2 *>(m_Owner)->QueryInterface(Iid, Object);
}

STDMETHODIMP_(ULONG)
ViewObject::AddRef()
{
    return static_cast<IHTMLDocument2 *>(m_Owner)->AddRef();
}

STDMETHODIMP_(ULONG)
ViewObject::Release()
{
    return static_cast<IHTMLDocument2 *>(m_Owner)->Release();
}

STDMETHODIMP
ViewObject::Draw(DWORD Aspect, LONG, void *, DVTARGETDEVICE *, HDC, HDC Dc, LPCRECTL Bounds, LPCRECTL,
                 BOOL(STDMETHODCALLTYPE *)(ULONG_PTR), ULONG_PTR)
{
    if (Aspect != DVASPECT_CONTENT)
        return DV_E_DVASPECT;
    if (!Dc || !Bounds)
        return E_INVALIDARG;
    RECT Area = { (LONG)Bounds->left, (LONG)Bounds->top, (LONG)Bounds->right, (LONG)Bounds->bottom };
    if (!DrawFrozen(Dc, Area))
        m_Owner->Draw(Dc, Area);
    return S_OK;
}

STDMETHODIMP
ViewObject::GetColorSet(DWORD, LONG, void *, DVTARGETDEVICE *, HDC, LOGPALETTE **ColorSet)
{
    const LOGPALETTE *Palette;

    if (!ColorSet)
        return E_INVALIDARG;
    *ColorSet = nullptr;
    Palette = m_Owner->Palette();
    if (!Palette)
        return S_FALSE;
    size_t Size = FIELD_OFFSET(LOGPALETTE, palPalEntry) + Palette->palNumEntries * sizeof(PALETTEENTRY);
    *ColorSet = (LOGPALETTE *)CoTaskMemAlloc(Size);
    if (!*ColorSet)
        return E_OUTOFMEMORY;
    memcpy(*ColorSet, Palette, Size);
    return S_OK;
}

STDMETHODIMP
ViewObject::SetAdvise(DWORD Aspects, DWORD Flags, IAdviseSink *Sink)
{
    if (Sink)
        Sink->AddRef();
    if (m_Sink)
        m_Sink->Release();
    m_Sink = Sink;
    m_Aspects = Aspects;
    m_Flags = Flags;
    return S_OK;
}

STDMETHODIMP
ViewObject::GetAdvise(DWORD *Aspects, DWORD *Flags, IAdviseSink **Sink)
{
    if (Aspects)
        *Aspects = m_Aspects;
    if (Flags)
        *Flags = m_Flags;
    if (Sink)
    {
        *Sink = m_Sink;
        if (m_Sink)
            m_Sink->AddRef();
    }
    return S_OK;
}

STDMETHODIMP
ViewObject::GetExtent(DWORD Aspect, LONG, DVTARGETDEVICE *, LPSIZEL Size)
{
    if (!Size || Aspect != DVASPECT_CONTENT)
        return E_INVALIDARG;
    *Size = m_Owner->Extent();
    return S_OK;
}

STDMETHODIMP
ViewObject::GetRect(DWORD Aspect, LPRECTL Rect)
{
    if (!Rect)
        return E_INVALIDARG;
    if (Aspect != DVASPECT_CONTENT)
        return DV_E_DVASPECT;
    SIZEL Extent = m_Owner->Extent();
    Rect->left = 0;
    Rect->top = 0;
    Rect->right = Extent.cx;
    Rect->bottom = Extent.cy;
    return S_OK;
}

STDMETHODIMP
ViewObject::GetViewStatus(DWORD *Status)
{
    if (!Status)
        return E_INVALIDARG;
    *Status = VIEWSTATUS_OPAQUE;
    return S_OK;
}

STDMETHODIMP
ViewObject::QueryHitPoint(DWORD Aspect, LPCRECT Bounds, POINT Location, LONG, DWORD *Result)
{
    if (!Bounds || !Result)
        return E_INVALIDARG;
    if (Aspect != DVASPECT_CONTENT)
        return DV_E_DVASPECT;
    *Result = PtInRect(Bounds, Location) ? HITRESULT_HIT : HITRESULT_OUTSIDE;
    return S_OK;
}

STDMETHODIMP
ViewObject::QueryHitRect(DWORD Aspect, LPCRECT Bounds, LPCRECT Location, LONG, DWORD *Result)
{
    RECT Overlap;

    if (!Bounds || !Location || !Result)
        return E_INVALIDARG;
    if (Aspect != DVASPECT_CONTENT)
        return DV_E_DVASPECT;
    *Result = IntersectRect(&Overlap, Bounds, Location) ? HITRESULT_HIT : HITRESULT_OUTSIDE;
    return S_OK;
}

ObjectWithSite::~ObjectWithSite()
{
    if (m_Site)
        m_Site->Release();
}

STDMETHODIMP
ObjectWithSite::QueryInterface(REFIID Iid, void **Object)
{
    return static_cast<IHTMLDocument2 *>(m_Owner)->QueryInterface(Iid, Object);
}

STDMETHODIMP_(ULONG)
ObjectWithSite::AddRef()
{
    return static_cast<IHTMLDocument2 *>(m_Owner)->AddRef();
}

STDMETHODIMP_(ULONG)
ObjectWithSite::Release()
{
    return static_cast<IHTMLDocument2 *>(m_Owner)->Release();
}

STDMETHODIMP
ObjectWithSite::SetSite(IUnknown *Site)
{
    if (Site)
        Site->AddRef();
    if (m_Site)
        m_Site->Release();
    m_Site = Site;
    return S_OK;
}

STDMETHODIMP
ObjectWithSite::GetSite(REFIID Iid, void **Site)
{
    if (!Site)
        return E_INVALIDARG;
    *Site = nullptr;
    if (!m_Site)
        return E_FAIL;
    return m_Site->QueryInterface(Iid, Site);
}

STDMETHODIMP
OleControl::OnAmbientPropertyChange(DISPID Id)
{
    VARIANT Value;
    HRESULT hr;

    if (!m_Owner->m_Site)
        return S_OK;
    switch (Id)
    {
        case DISPID_AMBIENT_USERMODE:
        case DISPID_AMBIENT_DLCONTROL:
        case DISPID_AMBIENT_OFFLINEIFNOTCONNECTED:
        case DISPID_AMBIENT_SILENT:
        case DISPID_AMBIENT_USERAGENT:
        case DISPID_AMBIENT_PALETTE:
            if (Id == DISPID_AMBIENT_OFFLINEIFNOTCONNECTED || Id == DISPID_AMBIENT_SILENT)
            {
                hr = GetAmbient(m_Owner->m_Site, DISPID_AMBIENT_DLCONTROL, &Value);
                if (SUCCEEDED(hr) && V_VT(&Value) == VT_I4)
                    m_Owner->m_DownloadControl = V_I4(&Value);
                VariantClear(&Value);
            }
            hr = GetAmbient(m_Owner->m_Site, Id, &Value);
            Trace("ambient property " + std::to_string(Id) + (SUCCEEDED(hr) ? " read, type " + std::to_string(V_VT(&Value))
                                                                             : std::string(" not provided by the site")));
            if (SUCCEEDED(hr) && Id == DISPID_AMBIENT_DLCONTROL && V_VT(&Value) == VT_I4)
                m_Owner->m_DownloadControl = V_I4(&Value);
            if (SUCCEEDED(hr) && Id == DISPID_AMBIENT_USERMODE && V_VT(&Value) == VT_BOOL)
                m_Owner->m_UserMode = V_BOOL(&Value) ? Document::UserMode::Browse : Document::UserMode::Edit;
            VariantClear(&Value);
            return S_OK;
    }
    Trace("unsupported ambient property " + std::to_string(Id));
    return E_FAIL;
}

static const EditCommandInfo *
FindEditCommand(ULONG Id)
{
    for (const auto &Command : EditCommands)
    {
        if (Command.Id == Id)
            return &Command;
    }
    return nullptr;
}

DWORD
CommandTarget::MshtmlFlags(ULONG Id)
{
    const EditCommandInfo *Command = FindEditCommand(Id);
    VARIANT_BOOL State = VARIANT_FALSE;
    BSTR Name;

    if (!Command)
        return 0;
    if (Id == IDM_SELECTALL)
        return OLECMDF_SUPPORTED | OLECMDF_ENABLED;
    if (m_Owner->m_UserMode != Document::UserMode::Edit || m_Owner->m_State < READYSTATE_INTERACTIVE)
        return OLECMDF_SUPPORTED;
    if (!Command->Latches)
        return OLECMDF_SUPPORTED | OLECMDF_ENABLED;
    Name = SysAllocString(Command->Name);
    if (Name && FAILED(static_cast<IHTMLDocument2 *>(m_Owner)->queryCommandState(Name, &State)))
        State = VARIANT_FALSE;
    SysFreeString(Name);
    return OLECMDF_SUPPORTED | OLECMDF_ENABLED | (State ? OLECMDF_LATCHED : 0);
}

HRESULT
CommandTarget::EditCommand(ULONG Id, VARIANT *In, VARIANT *Out)
{
    const EditCommandInfo *Command = FindEditCommand(Id);
    IHTMLDocument2 *Html = static_cast<IHTMLDocument2 *>(m_Owner);
    VARIANT_BOOL Done = VARIANT_FALSE;
    VARIANT Value;
    BSTR Name;
    HRESULT hr = S_OK;

    assert(Command);
    Name = SysAllocString(Command->Name);
    if (!Name)
        return E_OUTOFMEMORY;
    VariantInit(&Value);
    if (In && V_VT(In) != VT_EMPTY)
        hr = VariantChangeType(&Value, In, 0, VT_BSTR);
    if (SUCCEEDED(hr) && (V_VT(&Value) != VT_EMPTY || (Id != IDM_FONTNAME && Id != IDM_FONTSIZE && Id != IDM_FORECOLOR)))
    {
        hr = Html->execCommand(Name, VARIANT_FALSE, Value, &Done);
        if (SUCCEEDED(hr))
            m_Owner->UpdateDoc(LNTWEB_UPDATE_UI);
    }
    VariantClear(&Value);
    if (SUCCEEDED(hr) && Out && (Id == IDM_FONTNAME || Id == IDM_FONTSIZE))
    {
        hr = Html->queryCommandValue(Name, &Value);
        if (SUCCEEDED(hr))
        {
            VariantClear(Out);
            hr = VariantChangeType(Out, &Value, 0, Id == IDM_FONTNAME ? VT_BSTR : VT_I4);
            VariantClear(&Value);
        }
    }
    /* TODO: IDM_FORECOLOR does not report the current color through the output argument */
    SysFreeString(Name);
    return hr;
}

STDMETHODIMP
CommandTarget::QueryStatus(const GUID *Group, ULONG Count, OLECMD *Commands, OLECMDTEXT *)
{
    IOleCommandTarget *Host = nullptr;
    OLECMD Command;

    if (!Count)
        return S_OK;
    if (!Commands)
        return E_POINTER;
    if (!Group)
    {
        for (ULONG i = 0; i < Count; i++)
        {
            if (Commands[i].cmdID < OLECMDID_OPEN || Commands[i].cmdID >= ARRAYSIZE(CommandFlags))
            {
                Commands[i].cmdf = 0;
                continue;
            }
            Commands[i].cmdf = CommandFlags[Commands[i].cmdID];
            if ((Commands[i].cmdID == OLECMDID_OPEN || Commands[i].cmdID == OLECMDID_NEW) && m_Owner->m_Site &&
                SUCCEEDED(m_Owner->m_Site->QueryInterface(IID_IOleCommandTarget, (void **)&Host)) && Host)
            {
                Command.cmdID = Commands[i].cmdID;
                Command.cmdf = 0;
                if (SUCCEEDED(Host->QueryStatus(nullptr, 1, &Command, nullptr)) && Command.cmdf)
                    Commands[i].cmdf = Command.cmdf;
                Host->Release();
                Host = nullptr;
            }
        }
        return (Commands[Count - 1].cmdf & OLECMDF_SUPPORTED) ? S_OK : OLECMDERR_E_NOTSUPPORTED;
    }
    if (IsEqualGUID(*Group, CGID_MSHTML))
    {
        for (ULONG i = 0; i < Count; i++)
        {
            Commands[i].cmdf = MshtmlFlags(Commands[i].cmdID);
            if (!Commands[i].cmdf)
                Trace("CGID_MSHTML command " + std::to_string(Commands[i].cmdID) + " not supported");
        }
        return (Commands[Count - 1].cmdf & OLECMDF_SUPPORTED) ? S_OK : OLECMDERR_E_NOTSUPPORTED;
    }
    Trace("QueryStatus for unknown command group " + GuidText(*Group));
    return OLECMDERR_E_UNKNOWNGROUP;
}

STDMETHODIMP
CommandTarget::Exec(const GUID *Group, DWORD Id, DWORD Option, VARIANT *In, VARIANT *Out)
{
    if (!Group)
    {
        if (Id < OLECMDID_OPEN || Id >= ARRAYSIZE(CommandFlags) || !CommandFlags[Id])
            return OLECMDERR_E_NOTSUPPORTED;
        switch (Id)
        {
            case OLECMDID_ONUNLOAD:
            {
                ScriptValue Message;
                bool Leave = true;

                if (m_Owner->RunHook("__lntBeforeUnload()", Message) && Message.Type == ScriptValue::Kind::String &&
                    Option != OLECMDEXECOPT_DONTPROMPTUSER)
                {
                    Leave = m_Owner->ConfirmLeave(Utf8ToWide(Message.Text));
                }
                if (Out)
                {
                    V_VT(Out) = VT_BOOL;
                    V_BOOL(Out) = Leave ? VARIANT_TRUE : VARIANT_FALSE;
                }
                return S_OK;
            }
            case OLECMDID_STOP:
            case OLECMDID_STOPDOWNLOAD:
            {
                ScriptValue Ignored;

                m_Owner->StopLoading();
                m_Owner->RunHook("__lntStop()", Ignored);
                return S_OK;
            }
            case OLECMDID_REFRESH:
                return m_Owner->Refresh(Option, In, Out, true);
        }
        Trace("E_NOTIMPL IOleCommandTarget::Exec command " + std::to_string(Id));
        return E_NOTIMPL;
    }
    if (IsEqualGUID(*Group, CGID_MSHTML) && Id == IDM_EDITMODE)
        return m_Owner->SetupEditMode();
    if (IsEqualGUID(*Group, CGID_MSHTML) && FindEditCommand(Id))
        return EditCommand(Id, In, Out);
    if (IsEqualGUID(*Group, CGID_MSHTML) || IsEqualGUID(*Group, CGID_Explorer) || IsEqualGUID(*Group, CGID_ShellDocView))
    {
        Trace("Exec of " + GuidText(*Group) + " command " + std::to_string(Id) + " not supported");
        return OLECMDERR_E_NOTSUPPORTED;
    }
    Trace("Exec for unknown command group " + GuidText(*Group));
    return OLECMDERR_E_UNKNOWNGROUP;
}

STDMETHODIMP
ServiceProvider::QueryService(REFGUID Service, REFIID Iid, void **Object)
{
    IServiceProvider *Host = nullptr;
    HRESULT hr;

    if (!Object)
        return E_POINTER;
    *Object = nullptr;
    if (IsEqualGUID(Service, SID_SContainerDispatch))
        return static_cast<IHTMLDocument2 *>(m_Owner)->QueryInterface(Iid, Object);
    if (IsEqualGUID(Service, IID_IWindowForBindingUI))
        return m_Owner->m_BindingUI.QueryInterface(Iid, Object);
    if (IsEqualGUID(Service, SID_SInternetHostSecurityManager))
    {
        if (!m_Owner->m_HostSecurity)
            m_Owner->m_HostSecurity = new (std::nothrow) HostSecurityManager(static_cast<IHTMLDocument2 *>(m_Owner));
        if (!m_Owner->m_HostSecurity)
            return E_OUTOFMEMORY;
        return m_Owner->m_HostSecurity->QueryInterface(Iid, Object);
    }
    if (IsEqualGUID(Service, SID_SHTMLEditServices))
    {
        EditServices *Services = new (std::nothrow) EditServices;

        if (!Services)
            return E_OUTOFMEMORY;
        hr = Services->QueryInterface(Iid, Object);
        Services->Release();
        return hr;
    }
    if (m_Owner->m_Site && SUCCEEDED(m_Owner->m_Site->QueryInterface(IID_IServiceProvider, (void **)&Host)) && Host)
    {
        hr = Host->QueryService(Service, Iid, Object);
        Host->Release();
        if (SUCCEEDED(hr))
            return hr;
    }
    Trace("QueryService miss " + GuidText(Service) + " " + GuidText(Iid));
    return E_NOINTERFACE;
}

STDMETHODIMP
CustomDoc::SetUIHandler(IDocHostUIHandler *Handler)
{
    Trace(Handler ? "SetUIHandler" : "SetUIHandler(NULL)");
    if (m_Owner->m_CustomUI && m_Owner->m_UIHandler == Handler)
        return S_OK;
    m_Owner->m_CustomUI = true;
    if (Handler)
        Handler->AddRef();
    if (m_Owner->m_UIHandler)
        m_Owner->m_UIHandler->Release();
    m_Owner->m_UIHandler = Handler;
    return S_OK;
}

STDMETHODIMP
ObjectSafety::GetInterfaceSafetyOptions(REFIID Iid, DWORD *Supported, DWORD *Enabled)
{
    IUnknown *Interface = nullptr;

    if (!Supported || !Enabled)
        return E_POINTER;
    if (FAILED(QueryInterface(Iid, (void **)&Interface)) || !Interface)
        return E_NOINTERFACE;
    Interface->Release();
    *Supported = LNTWEB_SAFETY_OPTIONS;
    *Enabled = m_Enabled;
    return S_OK;
}

STDMETHODIMP
ObjectSafety::SetInterfaceSafetyOptions(REFIID Iid, DWORD Mask, DWORD Enabled)
{
    IUnknown *Interface = nullptr;

    Trace("SetInterfaceSafetyOptions " + GuidText(Iid) + " mask " + std::to_string(Mask) + " enabled " +
          std::to_string(Enabled));
    if (FAILED(QueryInterface(Iid, (void **)&Interface)) || !Interface)
        return E_NOINTERFACE;
    Interface->Release();
    if (Mask & ~LNTWEB_SAFETY_OPTIONS)
        return E_FAIL;
    m_Enabled = (m_Enabled & ~Mask) | (Enabled & Mask);
    return S_OK;
}

EnumUnknown::EnumUnknown(const std::vector<IUnknown *> &Items, size_t Position) : m_Items(Items), m_Position(Position)
{
    for (IUnknown *Item : m_Items)
        Item->AddRef();
}

EnumUnknown::~EnumUnknown()
{
    for (IUnknown *Item : m_Items)
        Item->Release();
}

STDMETHODIMP
EnumUnknown::QueryInterface(REFIID Iid, void **Object)
{
    if (!Object)
        return E_POINTER;
    *Object = nullptr;
    if (!IsEqualIID(Iid, IID_IUnknown) && !IsEqualIID(Iid, IID_IEnumUnknown))
        return E_NOINTERFACE;
    *Object = static_cast<IEnumUnknown *>(this);
    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG)
EnumUnknown::Release()
{
    LONG Refs = InterlockedDecrement(&m_Refs);

    if (!Refs)
        delete this;
    return Refs;
}

STDMETHODIMP
EnumUnknown::Next(ULONG Count, IUnknown **Items, ULONG *Fetched)
{
    ULONG Done = 0;

    if (!Items && Count)
        return E_POINTER;
    if (Count > 1 && !Fetched)
        return E_INVALIDARG;
    while (Done < Count && m_Position < m_Items.size())
    {
        Items[Done] = m_Items[m_Position++];
        Items[Done]->AddRef();
        Done++;
    }
    if (Fetched)
        *Fetched = Done;
    return Done == Count ? S_OK : S_FALSE;
}

STDMETHODIMP
EnumUnknown::Skip(ULONG Count)
{
    size_t Left = m_Items.size() - m_Position;

    m_Position += Count < Left ? Count : Left;
    return Count <= Left ? S_OK : S_FALSE;
}

STDMETHODIMP
EnumUnknown::Reset()
{
    m_Position = 0;
    return S_OK;
}

STDMETHODIMP
EnumUnknown::Clone(IEnumUnknown **Clone)
{
    if (!Clone)
        return E_POINTER;
    *Clone = new (std::nothrow) EnumUnknown(m_Items, m_Position);
    return *Clone ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP
OleContainer::EnumObjects(DWORD Flags, IEnumUnknown **Objects)
{
    if (!Objects)
        return E_POINTER;
    Trace("EnumObjects flags " + std::to_string(Flags));
    *Objects = new (std::nothrow) EnumUnknown(std::vector<IUnknown *>());
    return *Objects ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP
OleContainer::LockContainer(BOOL Lock)
{
    if (Lock)
    {
        InterlockedIncrement(&m_Locks);
        AddRef();
        return S_OK;
    }
    if (InterlockedCompareExchange(&m_Locks, 0, 0) <= 0)
        return E_UNEXPECTED;
    InterlockedDecrement(&m_Locks);
    Release();
    return S_OK;
}

static HRESULT
DocumentTypeInfo(REFGUID Guid, ITypeInfo **Info)
{
    ITypeLib *Library = nullptr;
    HRESULT hr;

    *Info = nullptr;
    hr = LoadRegTypeLib(LIBID_MSHTML, 4, 0, LOCALE_SYSTEM_DEFAULT, &Library);
    if (FAILED(hr))
    {
        Trace("MSHTML type library not registered: " + std::to_string((unsigned long)hr));
        return hr;
    }
    hr = Library->GetTypeInfoOfGuid(Guid, Info);
    Library->Release();
    return hr;
}

STDMETHODIMP
ClassInfo::GetClassInfo(ITypeInfo **Info)
{
    if (!Info)
        return E_POINTER;
    return DocumentTypeInfo(CLSID_HTMLDocument, Info);
}

STDMETHODIMP
ClassInfo::GetGUID(DWORD Kind, GUID *Guid)
{
    if (!Guid)
        return E_POINTER;
    if (Kind != GUIDKIND_DEFAULT_SOURCE_DISP_IID)
    {
        *Guid = GUID_NULL;
        return E_INVALIDARG;
    }
    *Guid = DIID_HTMLDocumentEvents;
    return S_OK;
}

STDMETHODIMP
ClassInfo::GetMultiTypeInfoCount(ULONG *Count)
{
    if (!Count)
        return E_POINTER;
    *Count = 1;
    return S_OK;
}

STDMETHODIMP
ClassInfo::GetInfoOfIndex(ULONG Index, DWORD Flags, ITypeInfo **CoClass, DWORD *TypeFlags, ULONG *Reserved,
                          IID *Primary, IID *Source)
{
    HRESULT hr;

    if (Index)
        return E_INVALIDARG;
    if (Flags & MULTICLASSINFO_GETTYPEINFO)
    {
        if (!CoClass || !TypeFlags)
            return E_POINTER;
        *TypeFlags = 0;
        hr = DocumentTypeInfo(CLSID_HTMLDocument, CoClass);
        if (FAILED(hr))
            return hr;
    }
    if (Flags & MULTICLASSINFO_GETNUMRESERVEDDISPIDS)
    {
        if (!Reserved)
            return E_POINTER;
        *Reserved = 0;
    }
    if (Flags & MULTICLASSINFO_GETIIDPRIMARY)
    {
        if (!Primary)
            return E_POINTER;
        *Primary = DIID_DispHTMLDocument;
    }
    if (Flags & MULTICLASSINFO_GETIIDSOURCE)
    {
        if (!Source)
            return E_POINTER;
        *Source = DIID_HTMLDocumentEvents;
    }
    return S_OK;
}

STDMETHODIMP
PersistFile::GetClassID(CLSID *Clsid)
{
    if (!Clsid)
        return E_INVALIDARG;
    *Clsid = CLSID_HTMLDocument;
    return S_OK;
}

STDMETHODIMP
PersistFile::Load(LPCOLESTR Name, DWORD)
{
    IMoniker *Moniker = nullptr;
    HRESULT hr;

    if (!Name)
        return E_INVALIDARG;
    Trace("IPersistFile::Load " + WideToUtf8(Name));
    hr = CreateURLMonikerEx(nullptr, Name, &Moniker, URL_MK_UNIFORM);
    if (FAILED(hr))
        return hr;
    hr = static_cast<IPersistMoniker *>(m_Owner)->Load(TRUE, Moniker, nullptr, 0);
    Moniker->Release();
    if (SUCCEEDED(hr))
        m_File = Name;
    return hr;
}

STDMETHODIMP
PersistFile::Save(LPCOLESTR Name, BOOL Remember)
{
    BSTR Markup = nullptr;
    HANDLE File;
    DWORD Written;
    HRESULT hr;

    if (!Name)
        Name = m_File.c_str();
    if (!*Name)
        return E_INVALIDARG;
    hr = m_Owner->GetString("document.documentElement ? document.documentElement.outerHTML : ''", &Markup);
    if (FAILED(hr))
        return hr;
    std::string Text = WideToUtf8(Markup ? Markup : L"");
    SysFreeString(Markup);
    File = CreateFileW(Name, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (File == INVALID_HANDLE_VALUE)
        return HRESULT_FROM_WIN32(GetLastError());
    if (!WriteFile(File, Text.data(), (DWORD)Text.size(), &Written, nullptr) || Written != Text.size())
        hr = HRESULT_FROM_WIN32(GetLastError());
    CloseHandle(File);
    if (SUCCEEDED(hr) && Remember)
        m_File = Name;
    return hr;
}

STDMETHODIMP
PersistFile::GetCurFile(LPOLESTR *Name)
{
    static const WCHAR Default[] = L"*.htm";
    const WCHAR *Source = m_File.empty() ? Default : m_File.c_str();
    size_t Size = (wcslen(Source) + 1) * sizeof(WCHAR);

    if (!Name)
        return E_POINTER;
    *Name = (LPOLESTR)CoTaskMemAlloc(Size);
    if (!*Name)
        return E_OUTOFMEMORY;
    memcpy(*Name, Source, Size);
    return m_File.empty() ? S_FALSE : S_OK;
}

STDMETHODIMP
PersistHistory::GetClassID(CLSID *Clsid)
{
    if (!Clsid)
        return E_INVALIDARG;
    *Clsid = CLSID_HTMLDocument;
    return S_OK;
}

STDMETHODIMP
PersistHistory::SaveHistory(IStream *Stream)
{
    std::wstring Url = Utf8ToWide(m_Owner->m_Url);
    DWORD Length = (DWORD)Url.size();
    HRESULT hr;

    if (!Stream)
        return E_INVALIDARG;
    hr = Stream->Write(&Length, sizeof(Length), nullptr);
    if (SUCCEEDED(hr))
        hr = Stream->Write(Url.data(), Length * sizeof(WCHAR), nullptr);
    return hr;
}

STDMETHODIMP
PersistHistory::LoadHistory(IStream *Stream, IBindCtx *)
{
    IMoniker *Moniker = nullptr;
    DWORD Length = 0;
    ULONG Read = 0;
    HRESULT hr;

    if (!Stream)
        return E_INVALIDARG;
    hr = Stream->Read(&Length, sizeof(Length), &Read);
    if (FAILED(hr) || Read != sizeof(Length) || !Length || Length > 0x10000)
        return E_FAIL;
    std::wstring Url(Length, L'\0');
    hr = Stream->Read(&Url[0], Length * sizeof(WCHAR), &Read);
    if (FAILED(hr) || Read != Length * sizeof(WCHAR))
        return E_FAIL;
    Trace("LoadHistory " + WideToUtf8(Url));
    if (m_Owner->m_WebBrowser && m_Owner->m_DocObjectService)
    {
        BOOL Cancel = FALSE;

        m_Owner->m_DocObjectService->FireBeforeNavigate2(nullptr, Url.c_str(), 0x40, nullptr, nullptr, 0, nullptr,
                                                         TRUE, &Cancel);
        if (Cancel)
            return S_OK;
        return m_Owner->NavigateUrl(Url, false, std::string(), std::string(), false, true);
    }
    hr = CreateURLMonikerEx(nullptr, Url.c_str(), &Moniker, URL_MK_UNIFORM);
    if (FAILED(hr))
        return hr;
    hr = m_Owner->LoadMoniker(Moniker, nullptr);
    Moniker->Release();
    return hr;
}

STDMETHODIMP
PersistHistory::SetPositionCookie(DWORD Cookie)
{
    if ((LONG)Cookie < 0)
        return E_INVALIDARG;
    m_Owner->ApplyScroll((int)Cookie);
    return S_OK;
}

STDMETHODIMP
PersistHistory::GetPositionCookie(DWORD *Cookie)
{
    if (!Cookie)
        return E_POINTER;
    *Cookie = (DWORD)(m_Owner->m_PendingScroll >= 0 ? m_Owner->m_PendingScroll : GetViewScroll(m_Owner->View()));
    return S_OK;
}

STDMETHODIMP
MonikerProp::PutProperty(MONIKERPROPERTY Property, LPCWSTR Value)
{
    Trace("moniker property " + std::to_string(Property) + " = " + (Value ? WideToUtf8(Value) : std::string("(null)")));
    switch (Property)
    {
        case MIMETYPEPROP:
            m_Mime = Value ? Value : L"";
            return S_OK;
        case CLASSIDPROP:
            return S_OK;
        default:
            LNTWEB_TRACE_NOTIMPL();
            return E_NOTIMPL;
    }
}

STDMETHODIMP
HlinkTarget::Navigate(DWORD Flags, LPCWSTR Location)
{
    RECT Rect = {};

    Trace("IHlinkTarget::Navigate flags " + std::to_string(Flags) +
          (Location ? " location " + WideToUtf8(Location) : std::string()));
    if (!m_Owner->m_Site)
        return E_FAIL;
    return static_cast<IOleObject *>(m_Owner)->DoVerb(OLEIVERB_SHOW, nullptr, nullptr, -1, nullptr, &Rect);
}

STDMETHODIMP
HlinkTarget::GetMoniker(LPCWSTR, DWORD, IMoniker **Moniker)
{
    if (!Moniker)
        return E_POINTER;
    return static_cast<IPersistMoniker *>(m_Owner)->GetCurMoniker(Moniker);
}

STDMETHODIMP
HlinkTarget::GetFriendlyName(LPCWSTR, LPWSTR *Name)
{
    BSTR Title = nullptr;
    HRESULT hr;

    if (!Name)
        return E_POINTER;
    *Name = nullptr;
    hr = m_Owner->get_title(&Title);
    if (FAILED(hr))
        return hr;
    size_t Size = (SysStringLen(Title) + 1) * sizeof(WCHAR);
    *Name = (LPWSTR)CoTaskMemAlloc(Size);
    if (*Name)
        memcpy(*Name, Title ? Title : L"", Size);
    SysFreeString(Title);
    return *Name ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP
DispatchEx::GetTypeInfoCount(UINT *Count)
{
    return m_Owner->GetTypeInfoCount(Count);
}

STDMETHODIMP
DispatchEx::GetTypeInfo(UINT Index, LCID Lcid, ITypeInfo **Info)
{
    return m_Owner->GetTypeInfo(Index, Lcid, Info);
}

STDMETHODIMP
DispatchEx::GetIDsOfNames(REFIID Iid, LPOLESTR *Names, UINT Count, LCID Lcid, DISPID *Ids)
{
    return m_Owner->GetIDsOfNames(Iid, Names, Count, Lcid, Ids);
}

STDMETHODIMP
DispatchEx::Invoke(DISPID Id, REFIID Iid, LCID Lcid, WORD Flags, DISPPARAMS *Params, VARIANT *Result,
                   EXCEPINFO *Exception, UINT *ArgError)
{
    return m_Owner->Invoke(Id, Iid, Lcid, Flags, Params, Result, Exception, ArgError);
}

STDMETHODIMP
DispatchEx::GetDispID(BSTR Name, DWORD Flags, DISPID *Id)
{
    HRESULT hr;

    if (!Name || !Id)
        return E_POINTER;
    hr = m_Owner->NamesForFlags(&Name, 1, Flags, Id);
    if (hr == DISP_E_UNKNOWNNAME && (Flags & fdexNameEnsure))
    {
        ScriptValue Allowed;

        if (m_Owner->Evaluate("__lntExpando()", Allowed) && Allowed.Type == ScriptValue::Kind::Boolean && !Allowed.Boolean)
            return DISP_E_UNKNOWNNAME;
        hr = m_Owner->DynamicId("document", WideToUtf8(Name), true, Id);
    }
    return hr;
}

STDMETHODIMP
DispatchEx::DeleteMemberByName(BSTR Name, DWORD)
{
    DISPID Id;

    if (!Name)
        return E_POINTER;
    if (SUCCEEDED(m_Owner->GetIDsOfNames(IID_NULL, &Name, 1, LOCALE_SYSTEM_DEFAULT, &Id)) && Id < LNTWEB_DISPID_BASE)
        return S_FALSE;
    return m_Owner->DynamicDelete("document", WideToUtf8(Name));
}

STDMETHODIMP
DispatchEx::DeleteMemberByDispID(DISPID Id)
{
    ITypeInfo *Info = nullptr;
    HRESULT hr;

    m_Owner->GetTypeInfo(0, LOCALE_SYSTEM_DEFAULT, &Info);
    hr = ExDeleteByDispID(m_Owner, Info, "document", Id);
    if (Info)
        Info->Release();
    return hr;
}

STDMETHODIMP
DispatchEx::GetMemberProperties(DISPID Id, DWORD Fetch, DWORD *Properties)
{
    ITypeInfo *Info = nullptr;
    HRESULT hr;

    m_Owner->GetTypeInfo(0, LOCALE_SYSTEM_DEFAULT, &Info);
    hr = ExMemberProperties(m_Owner, Info, "document", Id, Fetch, Properties);
    if (Info)
        Info->Release();
    return hr;
}

STDMETHODIMP
DispatchEx::GetMemberName(DISPID Id, BSTR *Name)
{
    ITypeInfo *Info = nullptr;
    HRESULT hr;

    m_Owner->GetTypeInfo(0, LOCALE_SYSTEM_DEFAULT, &Info);
    hr = ExMemberName(m_Owner, Info, Id, Name);
    if (Info)
        Info->Release();
    return hr;
}

STDMETHODIMP
DispatchEx::GetNextDispID(DWORD, DISPID Id, DISPID *Next)
{
    ITypeInfo *Info = nullptr;
    HRESULT hr;

    m_Owner->GetTypeInfo(0, LOCALE_SYSTEM_DEFAULT, &Info);
    hr = ExNextDispID(m_Owner, Info, "document", m_Builtins, m_Listed, Id, Next);
    if (Info)
        Info->Release();
    return hr;
}

STDMETHODIMP
DispatchEx::InvokeEx(DISPID Id, LCID Lcid, WORD Flags, DISPPARAMS *Params, VARIANT *Result, EXCEPINFO *Exception,
                     IServiceProvider *Caller)
{
    if (m_Owner->RefusesCaller(Caller))
        return PermissionDenied(Exception);
    if (Flags == (DISPATCH_METHOD | DISPATCH_PROPERTYGET) && (!Params || !Params->cArgs) && !LegacyDispatchMode(m_Owner))
        Flags = DISPATCH_PROPERTYGET;
    return m_Owner->Invoke(Id, IID_NULL, Lcid, Flags, Params, Result, Exception, nullptr);
}

STDMETHODIMP
DispatchEx::GetNameSpaceParent(IUnknown **Parent)
{
    IHTMLWindow2 *Window = nullptr;
    HRESULT hr;

    if (!Parent)
        return E_POINTER;
    *Parent = nullptr;
    hr = m_Owner->get_parentWindow(&Window);
    if (FAILED(hr))
        return hr;
    hr = Window->QueryInterface(IID_IUnknown, (void **)Parent);
    Window->Release();
    return hr;
}

STDMETHODIMP
VerbEnum::QueryInterface(REFIID Iid, void **Object)
{
    if (!Object)
        return E_POINTER;
    if (IsEqualIID(Iid, IID_IUnknown) || IsEqualIID(Iid, IID_IEnumOLEVERB))
    {
        *Object = static_cast<IEnumOLEVERB *>(this);
        AddRef();
        return S_OK;
    }
    *Object = nullptr;
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG)
VerbEnum::Release()
{
    LONG Refs = InterlockedDecrement(&m_Refs);

    assert(Refs >= 0);
    if (!Refs)
        delete this;
    return Refs;
}

STDMETHODIMP
VerbEnum::Next(ULONG Count, OLEVERB *Verbs, ULONG *Fetched)
{
    ULONG Done = 0;

    if (!Verbs)
        return E_POINTER;
    if (Count > 1 && !Fetched)
        return E_INVALIDARG;
    while (Done < Count && m_Position < ARRAYSIZE(DocumentVerbs))
    {
        const auto &Verb = DocumentVerbs[m_Position];
        size_t Size = (wcslen(Verb.Name) + 1) * sizeof(WCHAR);
        LPOLESTR Name = (LPOLESTR)CoTaskMemAlloc(Size);

        if (!Name)
        {
            while (Done)
                CoTaskMemFree(Verbs[--Done].lpszVerbName);
            if (Fetched)
                *Fetched = 0;
            return E_OUTOFMEMORY;
        }
        memcpy(Name, Verb.Name, Size);
        Verbs[Done].lVerb = Verb.Verb;
        Verbs[Done].lpszVerbName = Name;
        Verbs[Done].fuFlags = MF_STRING | MF_ENABLED;
        Verbs[Done].grfAttribs = Verb.Attributes;
        Done++;
        m_Position++;
    }
    if (Fetched)
        *Fetched = Done;
    return Done == Count ? S_OK : S_FALSE;
}

STDMETHODIMP
VerbEnum::Skip(ULONG Count)
{
    ULONG Left = ARRAYSIZE(DocumentVerbs) - m_Position;

    assert(m_Position <= ARRAYSIZE(DocumentVerbs));
    if (Count > Left)
    {
        m_Position = ARRAYSIZE(DocumentVerbs);
        return S_FALSE;
    }
    m_Position += Count;
    return S_OK;
}

STDMETHODIMP
VerbEnum::Reset()
{
    m_Position = 0;
    return S_OK;
}

STDMETHODIMP
VerbEnum::Clone(IEnumOLEVERB **Copy)
{
    if (!Copy)
        return E_POINTER;
    *Copy = new (std::nothrow) VerbEnum(m_Position);
    return *Copy ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP
SnapshotData::QueryInterface(REFIID Iid, void **Object)
{
    if (!Object)
        return E_POINTER;
    if (IsEqualIID(Iid, IID_IUnknown) || IsEqualIID(Iid, IID_IDataObject))
    {
        *Object = static_cast<IDataObject *>(this);
        AddRef();
        return S_OK;
    }
    *Object = nullptr;
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG)
SnapshotData::Release()
{
    LONG Refs = InterlockedDecrement(&m_Refs);

    assert(Refs >= 0);
    if (!Refs)
        delete this;
    return Refs;
}

const std::string *
SnapshotData::Find(const FORMATETC *Format) const
{
    for (const auto &Item : m_Items)
    {
        if (Item.first == Format->cfFormat)
            return &Item.second;
    }
    return nullptr;
}

STDMETHODIMP
SnapshotData::QueryGetData(FORMATETC *Format)
{
    if (!Format)
        return E_INVALIDARG;
    if (!Find(Format))
        return DV_E_FORMATETC;
    if (Format->dwAspect != DVASPECT_CONTENT)
        return DV_E_DVASPECT;
    if (Format->lindex != -1)
        return DV_E_LINDEX;
    if (!(Format->tymed & TYMED_HGLOBAL))
        return DV_E_TYMED;
    return S_OK;
}

STDMETHODIMP
SnapshotData::GetData(FORMATETC *Format, STGMEDIUM *Medium)
{
    HRESULT hr;
    HGLOBAL Global;

    if (!Medium)
        return E_INVALIDARG;
    hr = QueryGetData(Format);
    if (hr != S_OK)
        return hr;
    const std::string *Bytes = Find(Format);
    Global = GlobalAlloc(GMEM_MOVEABLE, Bytes->size() ? Bytes->size() : 1);
    if (!Global)
        return E_OUTOFMEMORY;
    memcpy(GlobalLock(Global), Bytes->data(), Bytes->size());
    GlobalUnlock(Global);
    Medium->tymed = TYMED_HGLOBAL;
    Medium->hGlobal = Global;
    Medium->pUnkForRelease = nullptr;
    return S_OK;
}

STDMETHODIMP
SnapshotData::GetDataHere(FORMATETC *Format, STGMEDIUM *Medium)
{
    HRESULT hr;

    if (!Medium)
        return E_INVALIDARG;
    hr = QueryGetData(Format);
    if (hr != S_OK)
        return hr;
    if (Medium->tymed != TYMED_HGLOBAL || !Medium->hGlobal)
        return DV_E_TYMED;
    const std::string *Bytes = Find(Format);
    if (GlobalSize(Medium->hGlobal) < Bytes->size())
        return STG_E_MEDIUMFULL;
    memcpy(GlobalLock(Medium->hGlobal), Bytes->data(), Bytes->size());
    GlobalUnlock(Medium->hGlobal);
    return S_OK;
}

STDMETHODIMP
SnapshotData::GetCanonicalFormatEtc(FORMATETC *In, FORMATETC *Out)
{
    if (!In || !Out)
        return E_INVALIDARG;
    *Out = *In;
    Out->ptd = nullptr;
    return DATA_S_SAMEFORMATETC;
}

STDMETHODIMP
SnapshotData::EnumFormatEtc(DWORD Direction, IEnumFORMATETC **Formats)
{
    std::vector<FORMATETC> List;

    if (!Formats)
        return E_POINTER;
    *Formats = nullptr;
    if (Direction != DATADIR_GET)
        return E_NOTIMPL;
    for (const auto &Item : m_Items)
        List.push_back({ Item.first, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL });
    return CreateFormatEnumerator((UINT)List.size(), List.data(), Formats);
}

DropTarget::DropTarget(Document *Owner) : m_Owner(Owner)
{
    static_cast<IHTMLDocument2 *>(m_Owner)->AddRef();
}

DropTarget::~DropTarget()
{
    static_cast<IHTMLDocument2 *>(m_Owner)->Release();
}

STDMETHODIMP
DropTarget::QueryInterface(REFIID Iid, void **Object)
{
    if (!Object)
        return E_POINTER;
    if (IsEqualIID(Iid, IID_IUnknown) || IsEqualIID(Iid, IID_IDropTarget))
    {
        *Object = static_cast<IDropTarget *>(this);
        AddRef();
        return S_OK;
    }
    *Object = nullptr;
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG)
DropTarget::Release()
{
    LONG Refs = InterlockedDecrement(&m_Refs);

    assert(Refs >= 0);
    if (!Refs)
        delete this;
    return Refs;
}

static CLIPFORMAT
UrlFormat()
{
    static CLIPFORMAT Format;

    if (!Format)
        Format = (CLIPFORMAT)RegisterClipboardFormatW(L"UniformResourceLocatorW");
    return Format;
}

static bool
DroppedUrl(IDataObject *Data, std::wstring &Url)
{
    std::string Bytes;

    if (ReadGlobal(Data, CF_HDROP, Bytes) && Bytes.size() > sizeof(DROPFILES))
    {
        const DROPFILES *Files = reinterpret_cast<const DROPFILES *>(Bytes.data());
        WCHAR Link[L_MAX_URL_LENGTH];
        DWORD Size = ARRAYSIZE(Link);
        std::wstring Path;

        if (Files->pFiles >= Bytes.size())
            return false;
        if (Files->fWide)
            Path = Utf8ToWide(WideBytes(Bytes.substr(Files->pFiles)));
        else
            Path = Utf8ToWide(AnsiBytes(Bytes.substr(Files->pFiles)));
        if (Path.empty() || FAILED(UrlCreateFromPathW(Path.c_str(), Link, &Size, 0)))
            return false;
        Url = Link;
        return true;
    }
    if (ReadGlobal(Data, UrlFormat(), Bytes))
    {
        Url = Utf8ToWide(WideBytes(Bytes));
        return !Url.empty();
    }
    return false;
}

static bool
CanDrop(IDataObject *Data)
{
    FORMATETC Files = { CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
    FORMATETC Link = { UrlFormat(), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };

    return Data && (Data->QueryGetData(&Files) == S_OK || Data->QueryGetData(&Link) == S_OK);
}

DWORD
DropTarget::Choose(bool Accept, DWORD Allowed)
{
    if (!Accept)
        return DROPEFFECT_NONE;
    if (Allowed & DROPEFFECT_COPY)
        return DROPEFFECT_COPY;
    if (Allowed & DROPEFFECT_LINK)
        return DROPEFFECT_LINK;
    return DROPEFFECT_NONE;
}

STDMETHODIMP
DropTarget::DragEnter(IDataObject *Data, DWORD, POINTL, DWORD *Effect)
{
    if (!Effect)
        return E_INVALIDARG;
    m_Accept = CanDrop(Data);
    *Effect = Choose(m_Accept, *Effect);
    return S_OK;
}

STDMETHODIMP
DropTarget::DragOver(DWORD, POINTL, DWORD *Effect)
{
    if (!Effect)
        return E_INVALIDARG;
    *Effect = Choose(m_Accept, *Effect);
    return S_OK;
}

STDMETHODIMP
DropTarget::DragLeave()
{
    m_Accept = false;
    return S_OK;
}

STDMETHODIMP
DropTarget::Drop(IDataObject *Data, DWORD, POINTL, DWORD *Effect)
{
    std::wstring Url;
    bool Accept = CanDrop(Data);

    if (!Effect)
        return E_INVALIDARG;
    m_Accept = false;
    *Effect = Choose(Accept, *Effect);
    if (*Effect == DROPEFFECT_NONE)
        return S_OK;
    if (!DroppedUrl(Data, Url))
    {
        *Effect = DROPEFFECT_NONE;
        return S_OK;
    }
    return m_Owner->NavigateTo(Url);
}

void
Document::FreezeEvents(bool Freeze)
{
    if (Freeze)
    {
        m_EventFreeze++;
        return;
    }
    if (m_EventFreeze <= 0)
        return;
    if (--m_EventFreeze)
        return;
    std::vector<std::function<void()>> Held = std::move(m_Held);
    m_Held.clear();
    AddRef();
    for (auto &Event : Held)
        Event();
    Release();
}

STDMETHODIMP
Document::SetMoniker(DWORD Which, IMoniker *Moniker)
{
    IMoniker **Slot;

    if (Which < OLEWHICHMK_CONTAINER || Which > OLEWHICHMK_OBJFULL)
        return E_INVALIDARG;
    Slot = &m_OleMonikers[Which - OLEWHICHMK_CONTAINER];
    if (Moniker)
        Moniker->AddRef();
    if (*Slot)
        (*Slot)->Release();
    *Slot = Moniker;
    if (Which != OLEWHICHMK_OBJFULL)
        return S_OK;
    if (!Moniker)
    {
        Revoke();
        return S_OK;
    }
    Register(Moniker);
    if (m_AdviseHolder)
        m_AdviseHolder->SendOnRename(Moniker);
    return S_OK;
}

STDMETHODIMP
Document::GetMoniker(DWORD Assign, DWORD Which, IMoniker **Moniker)
{
    if (!Moniker)
        return E_POINTER;
    *Moniker = nullptr;
    if (Which >= OLEWHICHMK_CONTAINER && Which <= OLEWHICHMK_OBJFULL && m_OleMonikers[Which - OLEWHICHMK_CONTAINER])
    {
        *Moniker = m_OleMonikers[Which - OLEWHICHMK_CONTAINER];
        (*Moniker)->AddRef();
        return S_OK;
    }
    if (m_Site)
        return m_Site->GetMoniker(Assign, Which, Moniker);
    return E_UNEXPECTED;
}

STDMETHODIMP
Document::InitFromData(IDataObject *Data, BOOL, DWORD)
{
    std::string Bytes, Html;

    if (!Data)
        return S_OK;
    if (ReadGlobal(Data, (CLIPFORMAT)RegisterClipboardFormatW(L"HTML Format"), Bytes) && HtmlFromClipboard(Bytes, Html))
        LoadData(Html);
    else if (ReadGlobal(Data, CF_UNICODETEXT, Bytes))
        LoadData("<html><head></head><body>" + EscapeHtml(WideBytes(Bytes)) + "</body></html>");
    else if (ReadGlobal(Data, CF_TEXT, Bytes))
        LoadData("<html><head></head><body>" + EscapeHtml(AnsiBytes(Bytes)) + "</body></html>");
    else
        return S_FALSE;
    return S_OK;
}

STDMETHODIMP
Document::GetClipboardData(DWORD, IDataObject **Data)
{
    ScriptValue Text, Html;
    SnapshotData *Snapshot;

    if (!Data)
        return E_POINTER;
    *Data = nullptr;
    if (!Evaluate("__lntText()", Text) || Text.Type != ScriptValue::Kind::String ||
        !Evaluate("document.body ? document.body.innerHTML : ''", Html) || Html.Type != ScriptValue::Kind::String)
    {
        return E_FAIL;
    }
    Snapshot = new (std::nothrow) SnapshotData;
    if (!Snapshot)
        return E_OUTOFMEMORY;
    std::wstring Wide = Utf8ToWide(Text.Text);
    Snapshot->Add(CF_UNICODETEXT, std::string(reinterpret_cast<const char *>(Wide.c_str()), (Wide.size() + 1) * sizeof(WCHAR)));
    int Count = WideCharToMultiByte(CP_ACP, 0, Wide.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string Ansi(Count > 0 ? Count : 1, '\0');
    if (Count > 0)
        WideCharToMultiByte(CP_ACP, 0, Wide.c_str(), -1, &Ansi[0], Count, nullptr, nullptr);
    Snapshot->Add(CF_TEXT, Ansi);
    Snapshot->Add((CLIPFORMAT)RegisterClipboardFormatW(L"HTML Format"), ClipboardHtml(Html.Text) + std::string(1, '\0'));
    *Data = Snapshot;
    return S_OK;
}

STDMETHODIMP
Document::EnumVerbs(IEnumOLEVERB **Verbs)
{
    if (!Verbs)
        return E_POINTER;
    *Verbs = new (std::nothrow) VerbEnum;
    return *Verbs ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP
Document::GetUserType(DWORD Form, LPOLESTR *Type)
{
    static const WCHAR Default[] = L"HTML Document";

    if (!Type)
        return E_POINTER;
    *Type = nullptr;
    if (SUCCEEDED(OleRegGetUserType(CLSID_HTMLDocument, Form, Type)) && *Type)
        return S_OK;
    *Type = (LPOLESTR)CoTaskMemAlloc(sizeof(Default));
    if (!*Type)
        return E_OUTOFMEMORY;
    memcpy(*Type, Default, sizeof(Default));
    return S_OK;
}

STDMETHODIMP
Document::OnFrameWindowActivate(BOOL Activate)
{
    if (m_UIHandler)
        m_UIHandler->OnFrameWindowActivate(Activate);
    return S_OK;
}

STDMETHODIMP
TargetContainer::GetFramesContainer(IOleContainer **Container)
{
    if (!Container)
        return E_POINTER;
    return m_Owner->QueryInterface(IID_IOleContainer, (void **)Container);
}

STDMETHODIMP
Document::SetColorScheme(LOGPALETTE *Palette)
{
    if (!Palette || !Palette->palNumEntries)
        return E_INVALIDARG;
    size_t Size = FIELD_OFFSET(LOGPALETTE, palPalEntry) + Palette->palNumEntries * sizeof(PALETTEENTRY);
    m_Palette.assign(reinterpret_cast<const BYTE *>(Palette), reinterpret_cast<const BYTE *>(Palette) + Size);
    return S_OK;
}

STDMETHODIMP
Document::SetRectComplex(LPRECT View, LPRECT, LPRECT, LPRECT)
{
    if (!View)
        return E_INVALIDARG;
    return SetRect(View);
}

STDMETHODIMP
Document::Open()
{
    WNDCLASSEXW Class = { sizeof(Class) };
    BSTR Title = nullptr;
    RECT Client;
    int Width = m_Rect.right > m_Rect.left ? m_Rect.right - m_Rect.left : 640;
    int Height = m_Rect.bottom > m_Rect.top ? m_Rect.bottom - m_Rect.top : 480;

    if (m_OpenFrame)
    {
        SetForegroundWindow(m_OpenFrame);
        return S_OK;
    }
    if (!GetClassInfoExW(Module, LNTWEB_FRAME_CLASS, &Class))
    {
        Class.cbSize = sizeof(Class);
        Class.lpfnWndProc = FrameProc;
        Class.hInstance = Module;
        Class.hCursor = LoadCursorW(nullptr, (LPCWSTR)IDC_ARROW);
        Class.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
        Class.lpszClassName = LNTWEB_FRAME_CLASS;
        if (!RegisterClassExW(&Class) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
            return HRESULT_FROM_WIN32(GetLastError());
    }
    InPlaceDeactivate();
    get_title(&Title);
    m_OpenFrame = CreateWindowExW(0, LNTWEB_FRAME_CLASS, Title ? Title : L"", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                                  CW_USEDEFAULT, Width, Height, nullptr, nullptr, Module, nullptr);
    SysFreeString(Title);
    if (!m_OpenFrame)
        return HRESULT_FROM_WIN32(GetLastError());
    SetWindowLongPtrW(m_OpenFrame, GWLP_USERDATA, (LONG_PTR)this);
    AddRef();
    SetParent(m_View, m_OpenFrame);
    GetClientRect(m_OpenFrame, &Client);
    MoveWindow(m_View, 0, 0, Client.right, Client.bottom, FALSE);
    ShowWindow(m_View, SW_SHOW);
    ShowWindow(m_OpenFrame, SW_SHOWNORMAL);
    m_ViewShown = true;
    if (m_Site)
        m_Site->OnShowWindow(TRUE);
    return S_OK;
}

STDMETHODIMP
Document::SaveViewState(LPSTREAM Stream)
{
    DWORD Header[4];

    if (!Stream)
        return E_POINTER;
    Header[0] = LNTWEB_VIEW_STATE;
    Header[1] = 1;
    Header[2] = 0;
    Header[3] = (DWORD)(m_PendingScroll >= 0 ? m_PendingScroll : GetViewScroll(m_View));
    return Stream->Write(Header, sizeof(Header), nullptr);
}

STDMETHODIMP
Document::ApplyViewState(LPSTREAM Stream)
{
    DWORD Header[4] = {};
    ULONG Read = 0;
    HRESULT hr;

    if (!Stream)
        return E_POINTER;
    hr = Stream->Read(Header, sizeof(Header), &Read);
    if (FAILED(hr))
        return hr;
    if (Read != sizeof(Header) || Header[0] != LNTWEB_VIEW_STATE || Header[1] != 1 || (LONG)Header[3] < 0)
        return E_INVALIDARG;
    ApplyScroll((int)Header[3]);
    return S_OK;
}

STDMETHODIMP
Document::GetSizeMax(ULARGE_INTEGER *Size)
{
    std::string Text;
    HRESULT hr;

    if (!Size)
        return E_POINTER;
    hr = Markup(Text);
    if (FAILED(hr))
        return hr;
    Size->QuadPart = Text.size();
    return S_OK;
}

STDMETHODIMP
Document::Save(IMoniker *Moniker, LPBC Context, BOOL Remember)
{
    IMoniker *Target = Moniker ? Moniker : m_Moniker;
    IBindCtx *Bind = Context;
    IStream *Stream = nullptr;
    LPOLESTR Name = nullptr;
    std::string Text;
    HRESULT hr;

    if (!Target)
        return E_INVALIDARG;
    hr = Markup(Text);
    if (FAILED(hr))
        return hr;
    if (Bind)
        Bind->AddRef();
    else if (FAILED(hr = CreateBindCtx(0, &Bind)))
        return hr;
    hr = Target->GetDisplayName(Bind, nullptr, &Name);
    if (SUCCEEDED(hr))
    {
        WCHAR Path[MAX_PATH];
        DWORD Size = ARRAYSIZE(Path);

        if (!PathIsURLW(Name))
            hr = WriteTextFile(Name, Text);
        else if (UrlIsW(Name, URLIS_FILEURL) && SUCCEEDED(PathCreateFromUrlW(Name, Path, &Size, 0)))
            hr = WriteTextFile(Path, Text);
        else
        {
            hr = Target->BindToStorage(Bind, nullptr, IID_IStream, (void **)&Stream);
            if (SUCCEEDED(hr) && Stream)
            {
                ULONG Written = 0;

                hr = Stream->Write(Text.data(), (ULONG)Text.size(), &Written);
                if (SUCCEEDED(hr) && Written != Text.size())
                    hr = STG_E_MEDIUMFULL;
                Stream->Release();
            }
            else if (SUCCEEDED(hr))
            {
                hr = E_FAIL;
            }
        }
        CoTaskMemFree(Name);
    }
    Bind->Release();
    if (SUCCEEDED(hr) && Remember && Moniker)
        SetMoniker(Moniker);
    return hr;
}

STDMETHODIMP
Document::SaveCompleted(IMoniker *Moniker, LPBC)
{
    if (Moniker)
        SetMoniker(Moniker);
    return S_OK;
}

HlinkTarget::~HlinkTarget()
{
    if (m_Context)
        m_Context->Release();
}

STDMETHODIMP
HlinkTarget::SetBrowseContext(IHlinkBrowseContext *Context)
{
    if (Context)
        Context->AddRef();
    if (m_Context)
        m_Context->Release();
    m_Context = Context;
    return S_OK;
}

STDMETHODIMP
HlinkTarget::GetBrowseContext(IHlinkBrowseContext **Context)
{
    if (!Context)
        return E_POINTER;
    *Context = m_Context;
    if (!m_Context)
        return E_FAIL;
    m_Context->AddRef();
    return S_OK;
}

STDMETHODIMP
OleControl::GetControlInfo(CONTROLINFO *Info)
{
    ScriptValue Keys;
    std::vector<ACCEL> Table;

    if (!Info)
        return E_POINTER;
    if (m_Owner->Evaluate("__lntAccessKeys()", Keys) && Keys.Type == ScriptValue::Kind::String)
    {
        for (char Key : Keys.Text)
        {
            if ((Key >= 'A' && Key <= 'Z') || (Key >= '0' && Key <= '9'))
                Table.push_back({ (BYTE)(FALT | FVIRTKEY), (WORD)Key, (WORD)Table.size() });
        }
    }
    if (m_Owner->m_Accel)
    {
        DestroyAcceleratorTable(m_Owner->m_Accel);
        m_Owner->m_Accel = nullptr;
    }
    if (!Table.empty())
    {
        m_Owner->m_Accel = CreateAcceleratorTableW(Table.data(), (int)Table.size());
        if (!m_Owner->m_Accel)
            return HRESULT_FROM_WIN32(GetLastError());
    }
    Info->hAccel = m_Owner->m_Accel;
    Info->cAccel = (USHORT)Table.size();
    Info->dwFlags = 0;
    return S_OK;
}

STDMETHODIMP
OleControl::OnMnemonic(MSG *Message)
{
    ScriptValue Done;
    WCHAR Key;

    if (!Message)
        return E_INVALIDARG;
    if (Message->message != WM_SYSKEYDOWN && Message->message != WM_SYSCHAR)
        return S_FALSE;
    Key = (WCHAR)(UINT_PTR)CharUpperW((LPWSTR)(UINT_PTR)(WCHAR)Message->wParam);
    if (!((Key >= L'A' && Key <= L'Z') || (Key >= L'0' && Key <= L'9')))
        return S_FALSE;
    if (!m_Owner->Evaluate("__lntAccess(" + Quote(std::string(1, (char)Key)) + ")", Done) ||
        Done.Type != ScriptValue::Kind::Boolean || !Done.Boolean)
    {
        return S_FALSE;
    }
    return S_OK;
}

STDMETHODIMP
OleControl::FreezeEvents(BOOL Freeze)
{
    m_Owner->FreezeEvents(Freeze != FALSE);
    return S_OK;
}

STDMETHODIMP
ViewObject::Freeze(DWORD Aspect, LONG, void *, DWORD *Key)
{
    RECT Client = {};
    HDC Screen, Memory;
    HGDIOBJ Old;

    if (Aspect != DVASPECT_CONTENT)
        return DV_E_DVASPECT;
    if (!Key)
        return E_INVALIDARG;
    if (m_FrozenKey)
    {
        *Key = m_FrozenKey;
        return VIEW_S_ALREADY_FROZEN;
    }
    if (m_Owner->View())
        GetClientRect(m_Owner->View(), &Client);
    m_FrozenSize.cx = std::max<LONG>(Client.right, 1);
    m_FrozenSize.cy = std::max<LONG>(Client.bottom, 1);
    Screen = GetDC(nullptr);
    Memory = CreateCompatibleDC(Screen);
    m_Frozen = Memory ? CreateCompatibleBitmap(Screen, m_FrozenSize.cx, m_FrozenSize.cy) : nullptr;
    ReleaseDC(nullptr, Screen);
    if (!m_Frozen)
    {
        if (Memory)
            DeleteDC(Memory);
        return E_OUTOFMEMORY;
    }
    Old = SelectObject(Memory, m_Frozen);
    RECT Area = { 0, 0, m_FrozenSize.cx, m_FrozenSize.cy };
    m_Owner->Draw(Memory, Area);
    SelectObject(Memory, Old);
    DeleteDC(Memory);
    if (!++m_LastKey)
        ++m_LastKey;
    m_FrozenKey = m_LastKey;
    *Key = m_FrozenKey;
    return S_OK;
}

STDMETHODIMP
ViewObject::Unfreeze(DWORD Key)
{
    if (!m_FrozenKey || Key != m_FrozenKey)
        return OLE_E_NOCONNECTION;
    m_FrozenKey = 0;
    if (m_Frozen)
    {
        DeleteObject(m_Frozen);
        m_Frozen = nullptr;
    }
    return S_OK;
}

bool
ViewObject::DrawFrozen(HDC Dc, const RECT &Bounds)
{
    HDC Memory;
    HGDIOBJ Old;

    if (!m_FrozenKey || !m_Frozen)
        return false;
    Memory = CreateCompatibleDC(Dc);
    if (!Memory)
        return false;
    Old = SelectObject(Memory, m_Frozen);
    SetStretchBltMode(Dc, COLORONCOLOR);
    StretchBlt(Dc, Bounds.left, Bounds.top, Bounds.right - Bounds.left, Bounds.bottom - Bounds.top, Memory, 0, 0,
               m_FrozenSize.cx, m_FrozenSize.cy, SRCCOPY);
    SelectObject(Memory, Old);
    DeleteDC(Memory);
    return true;
}

STDMETHODIMP
ViewObject::GetNaturalExtent(DWORD Aspect, LONG, DVTARGETDEVICE *, HDC, DVEXTENTINFO *Info, LPSIZEL Size)
{
    SIZE Pixels = {};
    int Dpi = 0;

    if (Aspect != DVASPECT_CONTENT)
        return E_FAIL;
    if (!Info || !Size || Info->cb < sizeof(DVEXTENTINFO))
        return E_INVALIDARG;
    if (!GetViewContentSize(m_Owner->View(), &Pixels, &Dpi))
        return E_FAIL;
    if (Dpi <= 0)
        Dpi = 96;
    Size->cx = MulDiv(Pixels.cx, 2540, Dpi);
    Size->cy = MulDiv(Pixels.cy, 2540, Dpi);
    return S_OK;
}

}
