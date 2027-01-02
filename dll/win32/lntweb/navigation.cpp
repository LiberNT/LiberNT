/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Navigation, frames and requests of the HTML document
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "documentp.h"

namespace lntweb
{
class NavigateCallback : public IBindStatusCallback, public IHttpNegotiate
{
public:
    NavigateCallback(std::string &&Body, std::string &&ContentType) : m_Body(std::move(Body)), m_ContentType(std::move(ContentType)) {}

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override
    {
        if (!Object)
            return E_POINTER;
        if (IsEqualIID(Iid, IID_IUnknown) || IsEqualIID(Iid, IID_IBindStatusCallback))
            *Object = static_cast<IBindStatusCallback *>(this);
        else if (IsEqualIID(Iid, IID_IHttpNegotiate))
            *Object = static_cast<IHttpNegotiate *>(this);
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
    STDMETHODIMP OnStartBinding(DWORD, IBinding *) override { return S_OK; }
    STDMETHODIMP GetPriority(LONG *Priority) override
    {
        if (!Priority)
            return E_INVALIDARG;
        *Priority = THREAD_PRIORITY_NORMAL;
        return S_OK;
    }
    STDMETHODIMP OnLowResource(DWORD) override { return S_OK; }
    STDMETHODIMP OnProgress(ULONG, ULONG, ULONG, LPCWSTR) override { return S_OK; }
    STDMETHODIMP OnStopBinding(HRESULT, LPCWSTR) override { return S_OK; }
    STDMETHODIMP GetBindInfo(DWORD *Flags, BINDINFO *Info) override;
    STDMETHODIMP OnDataAvailable(DWORD, DWORD, FORMATETC *, STGMEDIUM *) override { return S_OK; }
    STDMETHODIMP OnObjectAvailable(REFIID, IUnknown *) override { return S_OK; }
    STDMETHODIMP BeginningTransaction(LPCWSTR, LPCWSTR, DWORD, LPWSTR *Additional) override;
    STDMETHODIMP OnResponse(DWORD, LPCWSTR, LPCWSTR, LPWSTR *Additional) override
    {
        if (Additional)
            *Additional = nullptr;
        return S_OK;
    }

private:
    virtual ~NavigateCallback() = default;

    LONG m_Refs = 1;
    std::string m_Body;
    std::string m_ContentType;
};

void
Document::SetDownloadState(LONG State)
{
    IOleCommandTarget *Target = ClientCommandTarget();

    if (Target)
    {
        VARIANT Value;

        V_VT(&Value) = VT_I4;
        V_I4(&Value) = State;
        Target->Exec(nullptr, OLECMDID_SETDOWNLOADSTATE, OLECMDEXECOPT_DONTPROMPTUSER, &Value, nullptr);
        Target->Release();
    }
    m_DownloadState = State;
}

void
Document::QueryPendingUrl()
{
    BSTR Pending = nullptr;

    if (!m_DocObjectService || m_UserMode == UserMode::Edit)
        return;
    /* TODO: use the pending URL the container reports */
    if (SUCCEEDED(m_DocObjectService->GetPendingUrl(&Pending)))
        SysFreeString(Pending);
}

bool
IsWebAddress(const std::wstring &Url)
{
    static const PCWSTR Schemes[] = { L"http:", L"https:", L"ftp:", L"file:", L"about:", L"res:", L"javascript:", L"vbscript:" };

    for (PCWSTR Scheme : Schemes)
    {
        if (!_wcsnicmp(Url.c_str(), Scheme, wcslen(Scheme)))
            return true;
    }
    return false;
}

void
Document::FrameAddress(std::string &Url)
{
    std::wstring Wide = Utf8ToWide(Url);
    IMoniker *Moniker = nullptr;
    LPOLESTR Name = nullptr;

    if (IsWebAddress(Wide) || FAILED(CreateURLMonikerEx(nullptr, Wide.c_str(), &Moniker, URL_MK_UNIFORM)))
        return;
    if (SUCCEEDED(Moniker->GetDisplayName(nullptr, nullptr, &Name)) && Name)
        Url = WideToUtf8(Name);
    CoTaskMemFree(Name);
    Moniker->Release();
}

void
Document::ReportUnknownProtocol(const std::string &Url)
{
    IOleCommandTarget *Target = ClientCommandTarget();
    IHTMLWindow2 *Window = nullptr;
    SAFEARRAY *Details = nullptr;
    VARIANT In, Item;
    LONG Index;

    if (!Target)
        return;
    if (SUCCEEDED(get_parentWindow(&Window)) && Window)
        Details = SafeArrayCreateVector(VT_VARIANT, 0, 8);
    if (Details)
    {
        V_VT(&Item) = VT_I4;
        V_I4(&Item) = INET_E_UNKNOWN_PROTOCOL;
        SafeArrayPutElement(Details, &(Index = 0), &Item);
        V_VT(&Item) = VT_BSTR;
        V_BSTR(&Item) = SysAllocString(Utf8ToWide(Url).c_str());
        SafeArrayPutElement(Details, &(Index = 1), &Item);
        SysFreeString(V_BSTR(&Item));
        V_VT(&Item) = VT_UNKNOWN;
        V_UNKNOWN(&Item) = Window;
        SafeArrayPutElement(Details, &(Index = 3), &Item);
        V_VT(&In) = VT_ARRAY;
        V_ARRAY(&In) = Details;
        Target->Exec(&CGID_DocHostCmdPriv, 1, 0, &In, nullptr);
        SafeArrayDestroy(Details);
    }
    if (Window)
        Window->Release();
    Target->Release();
}

bool
Document::FrameNavigating(IUnknown *Frame, const std::string &Name, std::string &Url, bool First)
{
    IDispatch *Window = nullptr;
    LPOLESTR Translated = nullptr;
    BOOL Cancel = FALSE;
    std::wstring Wide = Utf8ToWide(Url);

    assert(Frame && !Wide.empty());
    AddRef();
    QueryLoadAmbients();
    if (m_UIHandler && m_UIHandler->TranslateUrl(0, &Wide[0], &Translated) == S_OK && Translated && *Translated)
    {
        Wide = Translated;
        Url = WideToUtf8(Wide);
    }
    CoTaskMemFree(Translated);
    /* FIXME: Windows sends ShellDocView 37 once while the frames of a document load; the step that sends it is unverified */
    if (First)
        ExecDocView37();
    if (m_DocObjectService && SUCCEEDED(Frame->QueryInterface(IID_IDispatch, (void **)&Window)))
    {
        std::wstring FrameName = Utf8ToWide(Name);

        m_DocObjectService->FireBeforeNavigate2(Window, Wide.c_str(), 0, Name.empty() ? nullptr : FrameName.c_str(), nullptr, 0,
                                                nullptr, FALSE, &Cancel);
        Window->Release();
        if (!Cancel && m_DocObjectService)
            m_DocObjectService->FireDownloadBegin();
    }
    Release();
    return !Cancel;
}

void
Document::FrameNavigated(IUnknown *Frame)
{
    IHTMLWindow2 *Window = nullptr;

    assert(Frame);
    if (!m_DocObjectService || FAILED(Frame->QueryInterface(IID_IHTMLWindow2, (void **)&Window)))
        return;
    AddRef();
    m_DocObjectService->FireNavigateComplete2(Window, navNoHistory | navNoReadFromCache);
    Window->Release();
    Release();
}

void
Document::FrameLoaded(IUnknown *Frame, const std::string &Url)
{
    IOleCommandTarget *Target;
    IHTMLWindow2 *Window = nullptr;
    BOOL Error = FALSE;

    assert(Frame);
    AddRef();
    /* TODO: show the error page of a frame whose URL the container reports as an error URL */
    if (m_DocObjectService)
        m_DocObjectService->IsErrorUrl(Utf8ToWide(Url).c_str(), &Error);
    Target = ClientCommandTarget();
    if (Target)
    {
        Target->Exec(nullptr, OLECMDID_HTTPEQUIV_DONE, 0, nullptr, nullptr);
        Target->Release();
    }
    if (m_DocObjectService)
        m_DocObjectService->FireDownloadComplete();
    if (m_DocObjectService && SUCCEEDED(Frame->QueryInterface(IID_IHTMLWindow2, (void **)&Window)))
    {
        m_DocObjectService->FireDocumentComplete(Window, navNoHistory);
        Window->Release();
    }
    Release();
}

void
Document::ExecNavigateWindow()
{
    IOleCommandTarget *Target = ClientCommandTarget();
    IHTMLWindow2 *Window = nullptr;
    VARIANT In, Out;

    if (!Target)
        return;
    if (SUCCEEDED(get_parentWindow(&Window)) && Window)
    {
        V_VT(&In) = VT_UNKNOWN;
        V_UNKNOWN(&In) = Window;
        VariantInit(&Out);
        Target->Exec(&CGID_ShellDocView, 63, 0, &In, &Out);
        VariantClear(&Out);
        Window->Release();
    }
    Target->Release();
}

void
Document::PrepareForBinding(IMoniker *Moniker, const std::string &Url)
{
    QueryLoadAmbients();
    /* htmldoc test_editing_mode: a UI update armed before a new load is not delivered once it starts */
    m_Update &= ~LNTWEB_UPDATE_UI;
    m_StreamLoad = false;
    m_NavigatedLoad = false;
    UpdateDoc(m_Moniker ? LNTWEB_UPDATE_TITLE | LNTWEB_UPDATE_UI : LNTWEB_UPDATE_TITLE);
    SetMoniker(Moniker);
    m_Url = Url;
    ExecDocView37();
}

void
Document::QueueDownload(const std::wstring &Url, bool SetDownload)
{
    if (m_Frame && !m_ProgressQueued)
        m_ProgressQueued = PostMessageW(m_Parking, WM_LNTWEB_PROGRESS, 0, 0) != FALSE;
    m_DownloadingUrl = Url;
    m_SetDownload = SetDownload;
    if (!m_DownloadQueued)
        m_DownloadQueued = PostMessageW(m_Parking, WM_LNTWEB_DOWNLOADING, 0, 0) != FALSE;
}

void
Document::DownloadingTask()
{
    AddRef();
    if (m_Frame)
    {
        std::wstring Text = L"Downloading from " + m_DownloadingUrl + L"...";

        SetStatusText(Text.c_str());
    }
    if (m_SetDownload)
        SetDownloadState(1);
    if (m_Mhtml)
    {
        IOleCommandTarget *Target = ClientCommandTarget();

        if (Target)
        {
            VARIANT Value;

            V_VT(&Value) = VT_I4;
            V_I4(&Value) = 0;
            Target->Exec(&CGID_ShellDocView, 37, 0, &Value, nullptr);
            Target->Release();
        }
    }
    if (m_Site)
    {
        m_ViewObject.ViewChanged();
        if (m_UIHandler)
        {
            IDropTarget *Target = nullptr;

            if (SUCCEEDED(m_UIHandler->GetDropTarget(nullptr, &Target)) && Target)
                Target->Release();
        }
    }
    Release();
}

STDMETHODIMP
NavigateCallback::GetBindInfo(DWORD *Flags, BINDINFO *Info)
{
    ULONG Size;

    if (!Flags || !Info)
        return E_INVALIDARG;
    Size = Info->cbSize;
    ZeroMemory(Info, Size);
    Info->cbSize = Size;
    *Flags = 0;
    if (m_Body.empty() && m_ContentType.empty())
    {
        Info->dwBindVerb = BINDVERB_GET;
        return S_OK;
    }
    Info->dwBindVerb = BINDVERB_POST;
    Info->stgmedData.tymed = TYMED_HGLOBAL;
    Info->stgmedData.hGlobal = GlobalAlloc(GMEM_FIXED, m_Body.size() ? m_Body.size() : 1);
    if (!Info->stgmedData.hGlobal)
        return E_OUTOFMEMORY;
    CopyMemory(Info->stgmedData.hGlobal, m_Body.data(), m_Body.size());
    Info->cbstgmedData = (DWORD)m_Body.size();
    return S_OK;
}

STDMETHODIMP
NavigateCallback::BeginningTransaction(LPCWSTR, LPCWSTR, DWORD, LPWSTR *Additional)
{
    std::wstring Header;

    if (!Additional)
        return E_INVALIDARG;
    *Additional = nullptr;
    if (m_ContentType.empty())
        return S_OK;
    Header = L"Content-Type: " + Utf8ToWide(m_ContentType) + L"\r\n";
    *Additional = (LPWSTR)CoTaskMemAlloc((Header.size() + 1) * sizeof(WCHAR));
    if (!*Additional)
        return E_OUTOFMEMORY;
    CopyMemory(*Additional, Header.c_str(), (Header.size() + 1) * sizeof(WCHAR));
    return S_OK;
}

VOID CALLBACK
Document::NavigateThunk(PVOID Context, PCSTR Url, PCSTR Body, SIZE_T BodyLength, PCSTR ContentType)
{
    Document *Self = (Document *)Context;

    Self->Navigate(Url, Body ? std::string(Body, BodyLength) : std::string(),
                   ContentType ? std::string(ContentType) : std::string(), Body != nullptr);
}

void
Document::Navigate(const std::string &Url, std::string &&Body, std::string &&ContentType, bool Post)
{
    NavigateCallback *Callback = nullptr;
    IServiceProvider *Services = nullptr;
    IHlinkFrame *Frame = nullptr;
    IMoniker *Moniker = nullptr;
    IHlink *Link = nullptr;
    IBindCtx *Context = nullptr;
    IFrameAddress *Parent = nullptr;
    std::string Address = Url;
    std::wstring Target;
    HRESULT hr;

    AddRef();
    Trace("navigate " + Url);
    if (m_Site && SUCCEEDED(m_Site->QueryInterface(IID_IFrameAddress, (void **)&Parent)))
    {
        hr = Parent->Navigating(Address);
        Parent->Release();
        if (hr == S_FALSE)
        {
            Release();
            return;
        }
    }
    Target = Utf8ToWide(Address);
    hr = CreateURLMoniker(nullptr, Target.c_str(), &Moniker);
    if (SUCCEEDED(hr) && m_Site && SUCCEEDED(m_Site->QueryInterface(IID_IServiceProvider, (void **)&Services)))
    {
        if (FAILED(Services->QueryService(IID_IHlinkFrame, IID_IHlinkFrame, (void **)&Frame)))
            Frame = nullptr;
        Services->Release();
    }
    if (SUCCEEDED(hr) && Frame)
    {
        if (Post && ContentType.empty())
            ContentType = "application/x-www-form-urlencoded";
        Callback = new (std::nothrow) NavigateCallback(std::move(Body), std::move(ContentType));
        hr = Callback ? HlinkCreateFromMoniker(Moniker, nullptr, nullptr, nullptr, 0, nullptr, IID_IHlink, (void **)&Link)
                      : E_OUTOFMEMORY;
        if (SUCCEEDED(hr))
            hr = CreateBindCtx(0, &Context);
        if (SUCCEEDED(hr))
            hr = Frame->Navigate(0, Context, Callback, Link);
    }
    else if (SUCCEEDED(hr) && !IsWebAddress(Target))
    {
        if (PostMessageW(m_Parking, WM_LNTWEB_LOADNAVIGATE, 0, 0))
        {
            if (m_PendingNavigate)
                m_PendingNavigate->Release();
            m_PendingNavigate = Moniker;
            m_PendingNavigate->AddRef();
            m_PendingReferrer = m_Url;
            m_PendingAddress = WideToUtf8(Target);
            m_PendingPost = Post;
            m_PendingReplace = false;
            m_PendingHistory = false;
            m_PendingBody = std::move(Body);
            m_PendingContentType = std::move(ContentType);
        }
    }
    else if (SUCCEEDED(hr))
    {
        m_NextReferrer = m_Url;
        m_NextPost = Post;
        if (Post)
        {
            m_NextBody = std::move(Body);
            m_NextContentType = ContentType.empty() ? "application/x-www-form-urlencoded" : std::move(ContentType);
        }
        {
            ScriptValue Ignored;

            RunHook("__lntBeforeUnload()", Ignored);
            if (m_View)
                BeforeUnloadViewFrames(m_View);
        }
        hr = LoadMoniker(Moniker, nullptr);
        m_NextPost = false;
        m_NextBody.clear();
        m_NextContentType.clear();
    }
    if (FAILED(hr))
        Trace("navigation to " + Url + " failed: " + std::to_string(hr));
    if (Context)
        Context->Release();
    if (Callback)
        Callback->Release();
    if (Link)
        Link->Release();
    if (Frame)
        Frame->Release();
    if (Moniker)
        Moniker->Release();
    Release();
}

void
Document::PluginFrame(IOleInPlaceFrame **Frame, IOleInPlaceUIWindow **Window, OLEINPLACEFRAMEINFO *Info)
{
    assert(Frame && Window);
    *Frame = m_Frame;
    if (m_Frame)
        m_Frame->AddRef();
    *Window = m_UIWindow;
    if (m_UIWindow)
        m_UIWindow->AddRef();
    if (Info)
    {
        UINT Size = Info->cb;

        *Info = m_FrameInfo;
        Info->cb = Size;
    }
}

LoadCallback::LoadCallback(Document *Owner, const std::string &Url) : m_Owner(Owner), m_Url(Url)
{
    static_cast<IHTMLDocument2 *>(m_Owner)->AddRef();
}

LoadCallback::~LoadCallback()
{
    if (m_Binding)
        m_Binding->Release();
    if (m_Previous)
        m_Previous->Release();
    static_cast<IHTMLDocument2 *>(m_Owner)->Release();
}

void
LoadCallback::SetPost(std::string &&Body, std::string &&ContentType)
{
    m_Post = true;
    m_Body = std::move(Body);
    m_ContentType = std::move(ContentType);
}

void
LoadCallback::Chain(IBindStatusCallback *Previous)
{
    assert(!m_Previous);
    m_Previous = Previous;
    if (m_Previous)
        m_Previous->AddRef();
}

STDMETHODIMP
LoadCallback::QueryInterface(REFIID Iid, void **Object)
{
    if (!Object)
        return E_POINTER;
    if (IsEqualIID(Iid, IID_IUnknown) || IsEqualIID(Iid, IID_IBindStatusCallback))
        *Object = static_cast<IBindStatusCallback *>(this);
    else if (IsEqualIID(Iid, IID_IServiceProvider))
        *Object = static_cast<IServiceProvider *>(this);
    else if (IsEqualIID(Iid, IID_IHttpNegotiate))
        *Object = static_cast<IHttpNegotiate *>(this);
    else
    {
        *Object = nullptr;
        return E_NOINTERFACE;
    }
    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG)
LoadCallback::Release()
{
    LONG Refs = InterlockedDecrement(&m_Refs);

    assert(Refs >= 0);
    if (!Refs)
        delete this;
    return Refs;
}

STDMETHODIMP
LoadCallback::OnStartBinding(DWORD Reserved, IBinding *Binding)
{
    m_Started = true;
    if (Binding)
        Binding->AddRef();
    if (m_Binding)
        m_Binding->Release();
    m_Binding = Binding;
    if (m_Previous)
        m_Previous->OnStartBinding(Reserved, Binding);
    return S_OK;
}

STDMETHODIMP
LoadCallback::GetPriority(LONG *Priority)
{
    if (!Priority)
        return E_INVALIDARG;
    *Priority = THREAD_PRIORITY_NORMAL;
    return S_OK;
}

STDMETHODIMP
LoadCallback::OnLowResource(DWORD Reserved)
{
    if (m_Previous)
        m_Previous->OnLowResource(Reserved);
    return S_OK;
}

STDMETHODIMP
LoadCallback::OnProgress(ULONG Progress, ULONG Maximum, ULONG Status, LPCWSTR Text)
{
    if (Status == BINDSTATUS_REDIRECTING && Text)
        m_Url = WideToUtf8(Text);
    if (Status == BINDSTATUS_MIMETYPEAVAILABLE && Text && !m_Done)
    {
        if (m_Owner->NavigateExternal(this, Text, m_Url))
        {
            Abort();
            return S_OK;
        }
        m_Owner->CommitNavigation(this);
        m_Owner->SetContentType(Text);
    }
    if (m_Previous)
        m_Previous->OnProgress(Progress, Maximum, Status, Text);
    return S_OK;
}

STDMETHODIMP
LoadCallback::GetBindInfo(DWORD *Flags, BINDINFO *Info)
{
    ULONG Size;

    if (!Flags || !Info)
        return E_INVALIDARG;
    Size = Info->cbSize;
    if (Size < FIELD_OFFSET(BINDINFO, dwOptions))
        return E_INVALIDARG;
    ZeroMemory(Info, Size);
    Info->cbSize = Size;
    Info->dwBindVerb = BINDVERB_GET;
    if (Size >= FIELD_OFFSET(BINDINFO, dwOptionsFlags))
        Info->dwOptions = BINDINFO_OPTIONS_USE_IE_ENCODING;
    *Flags = BINDF_ASYNCHRONOUS | BINDF_ASYNCSTORAGE | BINDF_PULLDATA;
    if (!m_Post)
        return S_OK;
    HGLOBAL Global = GlobalAlloc(GMEM_FIXED, m_Body.size() ? m_Body.size() : 1);
    if (!Global)
        return E_OUTOFMEMORY;
    memcpy(Global, m_Body.data(), m_Body.size());
    Info->dwBindVerb = BINDVERB_POST;
    Info->stgmedData.tymed = TYMED_HGLOBAL;
    Info->stgmedData.hGlobal = Global;
    Info->stgmedData.pUnkForRelease = nullptr;
    Info->cbstgmedData = (DWORD)m_Body.size();
    *Flags |= BINDF_FORMS_SUBMIT | BINDF_PRAGMA_NO_CACHE;
    return S_OK;
}

void
LoadCallback::Drain(IStream *Stream)
{
    char Buffer[16384];
    ULONG Read;
    HRESULT hr;

    assert(Stream);
    for (;;)
    {
        Read = 0;
        hr = Stream->Read(Buffer, sizeof(Buffer), &Read);
        if (Read)
            m_Data.append(Buffer, Read);
        if (FAILED(hr) || hr == S_FALSE || !Read)
            break;
    }
}

STDMETHODIMP
LoadCallback::OnDataAvailable(DWORD, DWORD, FORMATETC *, STGMEDIUM *Medium)
{
    if (m_Done)
        return S_OK;
    m_Owner->CommitNavigation(this);
    if (!m_Headers && m_Binding)
    {
        m_Headers = true;
        m_Owner->ReadHeaders(m_Binding);
    }
    if (Medium && Medium->tymed == TYMED_ISTREAM && Medium->pstm)
        Drain(Medium->pstm);
    return S_OK;
}

STDMETHODIMP
LoadCallback::OnStopBinding(HRESULT Result, LPCWSTR Error)
{
    if (m_Previous)
        m_Previous->OnStopBinding(Result, Error);
    if (m_Binding)
    {
        m_Binding->Release();
        m_Binding = nullptr;
    }
    if (m_Done)
        return S_OK;
    m_Done = true;
    AddRef();
    m_Owner->LoadFinished(this, Result, m_Data, m_Url);
    Release();
    return S_OK;
}

STDMETHODIMP
LoadCallback::OnObjectAvailable(REFIID, IUnknown *)
{
    return S_OK;
}

STDMETHODIMP
LoadCallback::QueryService(REFGUID Service, REFIID Iid, void **Object)
{
    IServiceProvider *Owner = nullptr;
    HRESULT hr;

    if (!Object)
        return E_POINTER;
    *Object = nullptr;
    if (IsEqualGUID(Service, IID_IWindowForBindingUI) && IsEqualIID(Iid, IID_IWindowForBindingUI))
        *Object = static_cast<IWindowForBindingUI *>(this);
    else if (IsEqualGUID(Service, IID_IBindCallbackRedirect) && IsEqualIID(Iid, IID_IBindCallbackRedirect))
        *Object = static_cast<IBindCallbackRedirect *>(this);
    if (*Object)
    {
        AddRef();
        return S_OK;
    }
    hr = static_cast<IHTMLDocument2 *>(m_Owner)->QueryInterface(IID_IServiceProvider, (void **)&Owner);
    if (FAILED(hr))
        return hr;
    hr = Owner->QueryService(Service, Iid, Object);
    Owner->Release();
    return hr;
}

STDMETHODIMP
LoadCallback::GetWindow(REFGUID, HWND *Window)
{
    if (!Window)
        return E_INVALIDARG;
    *Window = m_Owner->BindingWindow();
    return S_OK;
}

STDMETHODIMP
LoadCallback::Redirect(LPCWSTR Url, VARIANT_BOOL *Cancel)
{
    if (!Cancel)
        return E_INVALIDARG;
    *Cancel = VARIANT_FALSE;
    if (Url)
        m_Url = WideToUtf8(Url);
    return S_OK;
}

STDMETHODIMP
LoadCallback::BeginningTransaction(LPCWSTR, LPCWSTR, DWORD, LPWSTR *Additional)
{
    if (!Additional)
        return E_INVALIDARG;
    *Additional = nullptr;
    if (!m_Post)
        return S_OK;
    std::wstring Header = L"Content-Type: " + Utf8ToWide(m_ContentType) + L"\r\n";
    size_t Size = (Header.size() + 1) * sizeof(WCHAR);
    *Additional = (LPWSTR)CoTaskMemAlloc(Size);
    if (!*Additional)
        return E_OUTOFMEMORY;
    memcpy(*Additional, Header.c_str(), Size);
    return S_OK;
}

STDMETHODIMP
LoadCallback::OnResponse(DWORD, LPCWSTR, LPCWSTR, LPWSTR *Additional)
{
    if (Additional)
        *Additional = nullptr;
    return S_OK;
}

void
LoadCallback::Abort()
{
    m_Done = true;
    if (m_Binding)
        m_Binding->Abort();
}

static bool
DocumentMime(PCWSTR ContentType)
{
    static const PCWSTR Types[] = { L"text/html", L"text/plain", L"application/xhtml+xml", L"text/xml", L"application/xml",
                                    L"image/svg+xml" };

    if (!*ContentType || !_wcsnicmp(ContentType, L"image/", 6))
        return true;
    for (PCWSTR Type : Types)
    {
        if (!_wcsicmp(ContentType, Type))
            return true;
    }
    return false;
}

void
Document::CommitNavigation(LoadCallback *Callback)
{
    IMoniker *Moniker = m_CommitMoniker;

    if (Callback != m_Loading || !Moniker)
        return;
    m_CommitMoniker = nullptr;
    if (m_Tentative)
    {
        m_Tentative = false;
        m_KeptInfo = DocumentInfo();
        m_State = READYSTATE_UNINITIALIZED;
        SetState(READYSTATE_LOADING);
        LockContainer(true);
        QueueDownload(Utf8ToWide(m_CommitUrl), true);
        if (Callback != m_Loading)
        {
            Moniker->Release();
            return;
        }
    }
    if (m_Moniker && !m_PendingReplace)
        UpdateHistory();
    m_PendingReplace = false;
    SetMoniker(Moniker);
    Moniker->Release();
    m_Url = std::move(m_CommitUrl);
    m_CommitUrl.clear();
    ExecDocView37();
    if (m_NavigatedLoad && !m_ProgressQueued && m_UIHandler)
    {
        DOCHOSTUIINFO Info = {};

        Info.cbSize = sizeof(Info);
        if (SUCCEEDED(m_UIHandler->GetHostInfo(&Info)))
        {
            CoTaskMemFree(Info.pchHostCss);
            CoTaskMemFree(Info.pchHostNS);
        }
    }
}

void
Document::DropNavigation()
{
    if (m_CommitMoniker)
        m_CommitMoniker->Release();
    m_CommitMoniker = nullptr;
    m_CommitUrl.clear();
}

bool
Document::NavigateExternal(LoadCallback *Callback, PCWSTR ContentType, const std::string &Url)
{
    IOleCommandTarget *Target;
    IUnknown *Private = nullptr;
    IBindCtx *Context = nullptr;
    VARIANT Flags;
    HRESULT hr;

    assert(Callback && ContentType);
    if (m_Loading != Callback || DocumentMime(ContentType) || !m_DocObjectService)
        return false;
    AddRef();
    Target = ClientCommandTarget();
    if (Target)
    {
        Target->Exec(&CGID_ShellDocView, 62, 0, nullptr, nullptr);
        Target->Exec(&CGID_DocHostCmdPriv, DOCHOST_DOCCANNAVIGATE, 0, nullptr, nullptr);
        Target->Release();
    }
    V_VT(&Flags) = VT_I4;
    V_I4(&Flags) = navHyperlink;
    if (m_WebBrowser && SUCCEEDED(CreateBindCtx(0, &Context)))
    {
        std::wstring Wide = Utf8ToWide(Url);

        if (SUCCEEDED(m_WebBrowser->QueryInterface(IID_IWebBrowserPriv2IE8, (void **)&Private)) && Private)
        {
            IUri *Uri = nullptr;

            hr = CreateUri(Wide.c_str(), Uri_CREATE_ALLOW_IMPLICIT_FILE_SCHEME, 0, &Uri);
            if (SUCCEEDED(hr))
            {
                reinterpret_cast<IWebBrowserPriv2IE9 *>(Private)->NavigateWithBindCtx2(Uri, &Flags, nullptr, nullptr, nullptr, Context,
                                                                      nullptr, 0);
                Uri->Release();
            }
            Private->Release();
        }
        else if (SUCCEEDED(m_WebBrowser->QueryInterface(IID_IWebBrowserPriv, (void **)&Private)) && Private)
        {
            VARIANT Address;

            V_VT(&Address) = VT_BSTR;
            V_BSTR(&Address) = SysAllocString(Wide.c_str());
            if (V_BSTR(&Address))
                reinterpret_cast<IWebBrowserPriv *>(Private)->NavigateWithBindCtx(&Address, &Flags, nullptr, nullptr, nullptr, Context,
                                                                  nullptr);
            VariantClear(&Address);
            Private->Release();
        }
        Context->Release();
    }
    DropNavigation();
    m_NavigatedLoad = false;
    m_PendingReplace = false;
    m_Loading = nullptr;
    Callback->Release();
    if (m_State < READYSTATE_INTERACTIVE)
    {
        m_State = READYSTATE_INTERACTIVE;
        NotifyChanged(DISPID_READYSTATE);
        Raise([this]() {
            m_DispatchPoint.Fire(DISPID_HTMLDOCUMENTEVENTS_ONREADYSTATECHANGE, nullptr);
            FireEvent(m_EventsPoint, m_Events2Point, DISPID_HTMLDOCUMENTEVENTS_ONREADYSTATECHANGE, "readystatechange");
        });
    }
    if (m_DownloadState)
    {
        Target = ClientCommandTarget();
        if (Target)
        {
            VARIANT Progress;

            V_VT(&Progress) = VT_I4;
            V_I4(&Progress) = 0;
            Target->Exec(nullptr, OLECMDID_SETPROGRESSPOS, OLECMDEXECOPT_DONTPROMPTUSER, &Progress, nullptr);
            Target->Release();
        }
        SetDownloadState(0);
    }
    Release();
    return true;
}

HWND
Document::BindingWindow() const
{
    return m_InPlaceActive ? m_View : m_Parking;
}

HRESULT
Document::NavigateTo(const std::wstring &Url)
{
    Navigate(WideToUtf8(Url), std::string(), std::string(), false);
    return S_OK;
}

HRESULT
Document::SuperNavigate(BSTR Url, VARIANT *PostData, VARIANT *Headers, ULONG Flags)
{
    LPOLESTR Translated = nullptr;
    std::string Body, ContentType;
    bool Post = false;

    if (!Url)
        return E_INVALIDARG;
    if (Flags & ~7)
        Trace("SuperNavigate: unsupported flags " + std::to_string(Flags & ~7));
    if (Headers && V_VT(Headers) != VT_EMPTY && V_VT(Headers) != VT_ERROR)
    {
        if (V_VT(Headers) != VT_BSTR)
            return E_INVALIDARG;
        if (V_BSTR(Headers))
        {
            std::string Text = WideToUtf8(V_BSTR(Headers));
            size_t Start = 0;

            while (Start < Text.size())
            {
                size_t End = Text.find("\r\n", Start);
                std::string Line = Text.substr(Start, End == std::string::npos ? std::string::npos : End - Start);

                if (Line.size() > 13 && !_strnicmp(Line.c_str(), "Content-Type:", 13))
                {
                    size_t Value = Line.find_first_not_of(" \t", 13);

                    if (Value != std::string::npos)
                        ContentType = Line.substr(Value);
                }
                if (End == std::string::npos)
                    break;
                Start = End + 2;
            }
        }
    }
    if (PostData && V_VT(PostData) == (VT_ARRAY | VT_UI1) && V_ARRAY(PostData))
    {
        BYTE *Data = nullptr;

        if (SUCCEEDED(SafeArrayAccessData(V_ARRAY(PostData), (void **)&Data)))
        {
            Body.assign((const char *)Data, V_ARRAY(PostData)->rgsabound[0].cElements);
            SafeArrayUnaccessData(V_ARRAY(PostData));
            Post = true;
        }
    }
    if (m_UIHandler && m_UIHandler->TranslateUrl(0, Url, &Translated) != S_OK)
    {
        CoTaskMemFree(Translated);
        Translated = nullptr;
    }
    std::wstring Final = Translated ? Translated : Url;
    CoTaskMemFree(Translated);
    if ((Flags & 1) && m_DocObjectService)
    {
        BOOL Cancel = FALSE;

        m_DocObjectService->FireBeforeNavigate2(nullptr, Final.c_str(), 0x40, nullptr,
                                                Post ? (BYTE *)Body.data() : nullptr, Post ? (DWORD)Body.size() : 0,
                                                nullptr, TRUE, &Cancel);
        if (Cancel)
            return S_OK;
    }
    return NavigateUrl(Final, Post, std::move(Body), std::move(ContentType), (Flags & 2) != 0);
}

HRESULT
Document::NavigateUrl(const std::wstring &Url, bool Post, std::string &&Body, std::string &&ContentType,
                      bool Replace, bool FromHistory)
{
    IMoniker *Moniker = nullptr;
    HRESULT hr;

    if (!_wcsnicmp(Url.c_str(), L"javascript:", 11))
        return ScriptNavigate(Url);
    hr = CreateURLMoniker(nullptr, Url.substr(0, Url.find(L'#')).c_str(), &Moniker);
    if (FAILED(hr))
        return hr;
    if (!PostMessageW(m_Parking, WM_LNTWEB_LOADNAVIGATE, 0, 0))
    {
        hr = HRESULT_FROM_WIN32(GetLastError());
        Moniker->Release();
        return hr;
    }
    QueryLoadAmbients();
    UpdateDoc(m_Moniker ? LNTWEB_UPDATE_TITLE | LNTWEB_UPDATE_UI : LNTWEB_UPDATE_TITLE);
    if (!FromHistory)
        ExecNavigateWindow();
    if (IsWebAddress(Url))
        m_State = READYSTATE_LOADING;
    if (!FromHistory)
        CallDocView84();
    if (m_PendingNavigate)
        m_PendingNavigate->Release();
    m_PendingNavigate = Moniker;
    m_PendingReferrer = m_Url;
    m_PendingPost = Post;
    m_PendingReplace = Replace;
    m_PendingHistory = FromHistory;
    m_PendingAddress = WideToUtf8(Url);
    m_PendingBody = Post ? std::move(Body) : std::string();
    m_PendingContentType = !Post ? std::string()
                                 : ContentType.empty() ? "application/x-www-form-urlencoded" : std::move(ContentType);
    return S_OK;
}

void
Document::NavigateTask()
{
    IMoniker *Moniker = m_PendingNavigate;

    if (!Moniker)
        return;
    m_PendingNavigate = nullptr;
    AddRef();
    assert(m_BindMode == BindMode::Load);
    m_NextReferrer = std::move(m_PendingReferrer);
    m_AddressUrl = std::move(m_PendingAddress);
    m_HistoryLoad = m_PendingHistory;
    m_PendingHistory = false;
    if (m_HistoryLoad)
        m_NextNavigationType = 2;
    m_NextPost = m_PendingPost;
    m_NextBody = std::move(m_PendingBody);
    m_NextContentType = std::move(m_PendingContentType);
    m_PendingPost = false;
    {
        ScriptValue Ignored;

        RunHook("__lntBeforeUnload()", Ignored);
        if (m_View)
            BeforeUnloadViewFrames(m_View);
    }
    m_BindMode = BindMode::Navigated;
    LoadMoniker(Moniker, nullptr);
    m_BindMode = BindMode::Load;
    m_NextPost = false;
    m_NextBody.clear();
    m_NextContentType.clear();
    Moniker->Release();
    Release();
}

void
Document::UpdateHistory()
{
    IOleCommandTarget *Target;
    VARIANT In;

    if (!m_WebBrowser)
        return;
    Target = ClientCommandTarget();
    if (!Target)
        return;
    V_VT(&In) = VT_I4;
    V_I4(&In) = 0;
    Target->Exec(&CGID_Explorer, 38, 0, &In, nullptr);
    Target->Release();
}

void
Document::TranslateHostUrl(std::wstring &Url)
{
    LPOLESTR Translated = nullptr;

    if (m_UIHandler && m_UIHandler->TranslateUrl(0, &Url[0], &Translated) == S_OK && Translated)
        Url = Translated;
    CoTaskMemFree(Translated);
}

static HRESULT
OpenBrowserWindow(BSTR Url, BSTR Name, IHTMLWindow2 **Result)
{
    IWebBrowser2 *Browser = nullptr;
    IServiceProvider *Services = nullptr;
    VARIANT Target, Empty;
    HRESULT hr;

    hr = CoCreateInstance(CLSID_InternetExplorer, nullptr, CLSCTX_LOCAL_SERVER, IID_IWebBrowser2, (void **)&Browser);
    if (FAILED(hr))
        return hr;
    V_VT(&Target) = VT_BSTR;
    V_BSTR(&Target) = Url;
    VariantInit(&Empty);
    hr = Browser->Navigate2(&Target, &Empty, &Empty, &Empty, &Empty);
    if (SUCCEEDED(hr))
        hr = Browser->QueryInterface(IID_IServiceProvider, (void **)&Services);
    if (SUCCEEDED(hr))
    {
        hr = Services->QueryService(SID_SHTMLWindow, IID_IHTMLWindow2, (void **)Result);
        Services->Release();
    }
    if (SUCCEEDED(hr) && Name && Name[0] && Name[0] != L'_')
        hr = (*Result)->put_name(Name);
    if (FAILED(hr))
    {
        if (*Result)
            (*Result)->Release();
        *Result = nullptr;
        Browser->Quit();
        Browser->Release();
        return hr;
    }
    Browser->put_Visible(VARIANT_TRUE);
    Browser->Release();
    return S_OK;
}

HRESULT
Document::OpenWindow(BSTR Url, BSTR Name, BSTR Features, bool Replace, IHTMLWindow2 **Result)
{
    std::wstring Target = Url ? Url : L"";
    IServiceProvider *Services = nullptr;
    INewWindowManager *Manager = nullptr;
    IUri *Base = nullptr, *Resolved = nullptr;
    BSTR Display = nullptr, Context = nullptr;
    HRESULT hr;

    if (!Result || *Result)
        return E_POINTER;
    if (!Target.empty())
        TranslateHostUrl(Target);
    hr = CreateUri(Utf8ToWide(m_Url.substr(0, m_Url.find('#'))).c_str(), 0, 0, &Base);
    if (SUCCEEDED(hr))
        hr = CoInternetCombineUrlEx(Base, Target.c_str(), URL_ESCAPE_SPACES_ONLY | URL_DONT_ESCAPE_EXTRA_INFO, &Resolved, 0);
    if (SUCCEEDED(hr))
        hr = Resolved->GetDisplayUri(&Display);
    if (SUCCEEDED(hr))
        hr = Base->GetDisplayUri(&Context);
    if (SUCCEEDED(hr) && m_Site && SUCCEEDED(m_Site->QueryInterface(IID_IServiceProvider, (void **)&Services)))
    {
        if (FAILED(Services->QueryService(SID_SNewWindowManager, IID_INewWindowManager, (void **)&Manager)))
            Manager = nullptr;
        Services->Release();
    }
    if (SUCCEEDED(hr) && Manager)
    {
        hr = Manager->EvaluateNewWindow(Display, Name, Context, Features, Replace, m_HasPopup ? 0 : NWMF_FIRST, 0);
        m_HasPopup = true;
        Manager->Release();
        if (FAILED(hr))
        {
            Trace("open blocked by the new window manager");
            SysFreeString(Display);
            SysFreeString(Context);
            Resolved->Release();
            Base->Release();
            return S_OK;
        }
    }
    if (SUCCEEDED(hr))
    {
        hr = OpenBrowserWindow(Display, Name, Result);
        if (FAILED(hr))
            hr = OpenUnhostedWindow(Display, Name, Result);
    }
    SysFreeString(Display);
    SysFreeString(Context);
    if (Resolved)
        Resolved->Release();
    if (Base)
        Base->Release();
    return hr;
}

void
Document::HoldForWindow()
{
    if (!m_WindowHold)
    {
        m_WindowHold = true;
        AddRef();
    }
}

void
Document::ReleaseWindowHold()
{
    if (m_WindowHold)
    {
        m_WindowHold = false;
        Release();
    }
}

HRESULT
Document::Refresh(DWORD Option, VARIANT *In, VARIANT *Out, bool AskHost)
{
    IOleCommandTarget *Target = AskHost ? ClientCommandTarget() : nullptr;

    if (Target)
    {
        HRESULT hr = Target->Exec(&CGID_DocHostCommandHandler, 2300, Option, In, Out);

        Target->Release();
        if (SUCCEEDED(hr))
            return S_OK;
    }
    return PostMessageW(m_Parking, WM_LNTWEB_REFRESH, 0, 0) ? S_OK : HRESULT_FROM_WIN32(GetLastError());
}

HRESULT
Document::ScriptNavigate(const std::wstring &Url)
{
    assert(!_wcsnicmp(Url.c_str(), L"javascript:", 11));
    QueryLoadAmbients();
    ExecNavigateWindow();
    CallDocView84();
    m_NavigatedLoad = false;
    m_RefreshLoad = false;
    m_ScriptUrl = Url;
    QueueDownload(Url, true);
    return PostMessageW(m_Parking, WM_LNTWEB_SCRIPTURL, 0, 0) ? S_OK : HRESULT_FROM_WIN32(GetLastError());
}

void
Document::ScriptUrlTask()
{
    IOleCommandTarget *Target;
    IHTMLWindow2 *Window = nullptr;
    std::wstring Code;
    BSTR Text, Language;
    VARIANT Result;

    if (m_ScriptUrl.empty())
        return;
    AddRef();
    Code = m_ScriptUrl.substr(11);
    m_ScriptUrl.clear();
    if (!Code.empty() && SUCCEEDED(UrlUnescapeW(&Code[0], nullptr, nullptr, URL_UNESCAPE_INPLACE)))
        Code.resize(wcslen(Code.c_str()));
    if (SUCCEEDED(get_parentWindow(&Window)) && Window)
    {
        Text = SysAllocString(Code.c_str());
        Language = SysAllocString(L"javascript");
        VariantInit(&Result);
        if (Text && Language)
            Window->execScript(Text, Language, &Result);
        VariantClear(&Result);
        SysFreeString(Text);
        SysFreeString(Language);
        Window->Release();
    }
    Target = ClientCommandTarget();
    if (Target)
    {
        VARIANT Progress;

        V_VT(&Progress) = VT_I4;
        V_I4(&Progress) = 0;
        Target->Exec(nullptr, OLECMDID_SETPROGRESSPOS, OLECMDEXECOPT_DONTPROMPTUSER, &Progress, nullptr);
        Target->Release();
    }
    SetDownloadState(0);
    Release();
}

static bool
IsScriptAddress(const std::wstring &Url)
{
    return !_wcsnicmp(Url.c_str(), L"javascript:", 11) || !_wcsnicmp(Url.c_str(), L"vbscript:", 9);
}

HRESULT
Document::HostNavigate(const std::string &Target, BSTR Url, bool Replace)
{
    IServiceProvider *Services = nullptr;
    IHlinkFrame *Frame = nullptr;
    ScriptValue Resolved, Ignored;
    bool Browser = m_WebBrowser && m_DocObjectService;
    BOOL Cancel = FALSE;
    HRESULT hr = S_OK;

    if (!Url || !m_Site)
        return S_FALSE;
    if (!Browser)
    {
        if (FAILED(m_Site->QueryInterface(IID_IServiceProvider, (void **)&Services)) || !Services)
            return S_FALSE;
        if (FAILED(Services->QueryService(IID_IHlinkFrame, IID_IHlinkFrame, (void **)&Frame)))
            Frame = nullptr;
        Services->Release();
        if (!Frame)
            return S_FALSE;
        Frame->Release();
    }
    if (!Evaluate("__lntHostTarget(" + Target + ", " + Quote(WideToUtf8(Url)) + ")", Resolved) ||
        Resolved.Type != ScriptValue::Kind::String || Resolved.Text.empty())
        return S_FALSE;
    bool Fragment = Resolved.Text[0] == '#';
    if (Fragment && !Browser)
        return S_FALSE;
    std::wstring Wide = Utf8ToWide(Resolved.Text.substr(1));
    if (Fragment)
    {
        size_t Hash = Wide.find(L'#');
        std::wstring Base = Wide.substr(0, Hash);

        TranslateHostUrl(Base);
        Wide = Base + Wide.substr(Hash);
    }
    else
        TranslateHostUrl(Wide);
    if (m_ForeignCalls && IsScriptAddress(Wide))
    {
        Trace("script address of another site refused");
        return S_OK;
    }
    if (!Browser)
    {
        Navigate(WideToUtf8(Wide), std::string(), std::string(), false);
        return S_OK;
    }
    AddRef();
    if (m_DocObjectService)
        m_DocObjectService->FireBeforeNavigate2(nullptr, Wide.c_str(), 0x40, nullptr, nullptr, 0, nullptr, TRUE, &Cancel);
    if (!Cancel && Fragment)
    {
        IHTMLWindow2 *Window = nullptr;

        Evaluate(Target + ".href = " + Quote(WideToUtf8(Wide)), Ignored);
        m_Url = WideToUtf8(Wide);
        if (m_DocObjectService && SUCCEEDED(get_parentWindow(&Window)) && Window)
        {
            m_DocObjectService->FireNavigateComplete2(Window, 0);
            m_DocObjectService->FireDocumentComplete(Window, 0);
            Window->Release();
        }
    }
    else if (!Cancel)
        hr = NavigateUrl(Wide, false, std::string(), std::string(), Replace);
    Release();
    return hr;
}

void
Document::Reload()
{
    LPOLESTR Name = nullptr;
    IBindCtx *Context = nullptr;
    bool Blank = true;

    if (m_Moniker && SUCCEEDED(CreateBindCtx(0, &Context)) && SUCCEEDED(m_Moniker->GetDisplayName(Context, nullptr, &Name)))
    {
        Blank = !_wcsicmp(Name, L"about:blank");
        CoTaskMemFree(Name);
    }
    if (Context)
        Context->Release();
    if (!Blank)
    {
        IMoniker *Moniker = m_Moniker;

        Moniker->AddRef();
        m_NextNavigationType = 1;
        m_AddressUrl = m_Url;
        assert(m_BindMode == BindMode::Load);
        m_BindMode = BindMode::Refresh;
        LoadMoniker(Moniker, nullptr);
        m_BindMode = BindMode::Load;
        Moniker->Release();
        return;
    }
    std::string Html = m_Html, Url = m_Url;
    StopLoading();
    m_Info.NavigationType = 1;
    BeginLoad(Html, Url);
}

LRESULT CALLBACK
Document::FrameProc(HWND Hwnd, UINT Message, WPARAM WParam, LPARAM LParam)
{
    Document *Self = (Document *)GetWindowLongPtrW(Hwnd, GWLP_USERDATA);

    switch (Message)
    {
        case WM_SIZE:
            if (Self && Self->m_View)
                MoveWindow(Self->m_View, 0, 0, LOWORD(LParam), HIWORD(LParam), TRUE);
            return 0;
        case WM_CLOSE:
            if (Self)
            {
                Self->CloseFrame();
                return 0;
            }
            break;
    }
    return DefWindowProcW(Hwnd, Message, WParam, LParam);
}

void
Document::CloseFrame()
{
    HWND Frame = m_OpenFrame;

    if (!Frame)
        return;
    m_OpenFrame = nullptr;
    ShowWindow(m_View, SW_HIDE);
    SetParent(m_View, m_Parking);
    SetWindowLongPtrW(Frame, GWLP_USERDATA, 0);
    DestroyWindow(Frame);
    if (m_Site)
        m_Site->OnShowWindow(FALSE);
    Release();
}

}
