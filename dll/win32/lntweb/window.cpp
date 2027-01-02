/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Script window objects of the HTML document
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "documentp.h"

namespace lntweb
{
Window::Window(Document *Owner) : BridgeImplIHTMLWindow2(this), m_Owner(Owner)
{
}

Window::~Window()
{
    VariantClear(&m_Performance);
    for (LocationProxy **Proxy : { &m_Location, &m_RestrictedLocation })
    {
        LocationProxy *Location = *Proxy;

        if (!Location)
            continue;
        *Proxy = nullptr;
        Location->Detach();
        Location->Release();
    }
    if (m_Detached)
        m_Detached->Release();
    if (m_ScriptSite)
    {
        m_ScriptSite->Detach();
        m_ScriptSite->Release();
    }
    if (m_Owner)
        m_Owner->WindowGone();
}

HRESULT
Window::Location(LocationProxy **Proxy, bool Restricted, IHTMLLocation **Value)
{
    if (!Value)
        return E_POINTER;
    *Value = nullptr;
    if (!*Proxy)
    {
        *Proxy = new (std::nothrow) LocationProxy(this, Restricted);
        if (!*Proxy)
            return E_OUTOFMEMORY;
    }
    (*Proxy)->AddRef();
    *Value = *Proxy;
    return S_OK;
}

STDMETHODIMP
Window::get_location(IHTMLLocation **Value)
{
    return Location(&m_Location, false, Value);
}

HRESULT
Window::QueryScriptSite(REFIID Iid, void **Object)
{
    if (!m_ScriptSite)
    {
        m_ScriptSite = new (std::nothrow) ScriptSite(this);
        if (!m_ScriptSite)
            return E_OUTOFMEMORY;
    }
    return static_cast<IActiveScriptSite *>(m_ScriptSite)->QueryInterface(Iid, Object);
}

void
Window::ResetScriptSite()
{
    if (!m_ScriptSite)
        return;
    m_ScriptSite->Detach();
    m_ScriptSite->Release();
    m_ScriptSite = nullptr;
}

static HRESULT
FrameElementOf(IHTMLWindow2 *Parent, IUnknown *Child, VARIANT *Result)
{
    IHTMLDocument2 *Document = nullptr;
    IDocumentSelector *Selector = nullptr;
    IHTMLDOMChildrenCollection *List = nullptr;
    IDispatch *Element = nullptr;
    LONG Length = 0, Found = -1;
    BSTR Query = nullptr;
    HRESULT hr;

    V_VT(Result) = VT_DISPATCH;
    V_DISPATCH(Result) = nullptr;
    if (FAILED(Parent->get_length(&Length)))
        return S_OK;
    for (LONG Index = 0; Found < 0 && Index < Length; Index++)
    {
        VARIANT In, Out;

        V_VT(&In) = VT_I4;
        V_I4(&In) = Index;
        VariantInit(&Out);
        if (SUCCEEDED(Parent->item(&In, &Out)) && V_VT(&Out) == VT_DISPATCH && V_DISPATCH(&Out) &&
            SameObject(V_DISPATCH(&Out), Child))
        {
            Found = Index;
        }
        VariantClear(&Out);
    }
    if (Found < 0)
        return S_OK;
    hr = Parent->get_document(&Document);
    if (SUCCEEDED(hr) && !Document)
        hr = E_FAIL;
    if (SUCCEEDED(hr))
        hr = Document->QueryInterface(IID_IDocumentSelector, (void **)&Selector);
    if (SUCCEEDED(hr))
    {
        Query = SysAllocString(L"iframe,frame");
        hr = Query ? Selector->querySelectorAll(Query, &List) : E_OUTOFMEMORY;
    }
    if (SUCCEEDED(hr) && !List)
        hr = E_FAIL;
    if (SUCCEEDED(hr))
        hr = List->item(Found, &Element);
    SysFreeString(Query);
    if (List)
        List->Release();
    if (Selector)
        Selector->Release();
    if (Document)
        Document->Release();
    if (FAILED(hr))
        return hr;
    V_DISPATCH(Result) = Element;
    return S_OK;
}

STDMETHODIMP
Window::QueryInterface(REFIID Iid, void **Object)
{
    *Object = nullptr;
    if (IsEqualIID(Iid, IID_IUnknown) || IsEqualIID(Iid, IID_IDispatch) || IsEqualIID(Iid, IID_IHTMLWindow2) ||
        IsEqualIID(Iid, IID_IHTMLFramesCollection2))
    {
        *Object = static_cast<IHTMLWindow2 *>(this);
    }
    else if (IsEqualIID(Iid, IID_IConnectionPointContainer))
    {
        *Object = static_cast<IConnectionPointContainer *>(this);
    }
    else if (IsEqualIID(Iid, IID_IHTMLPrivateWindow))
    {
        *Object = static_cast<IHTMLPrivateWindow *>(this);
    }
    else if (IsEqualIID(Iid, DIID_DispHTMLWindow2) || IsEqualIID(Iid, IID_LntWebWindow))
    {
        *Object = static_cast<IHTMLWindow2 *>(this);
    }
    else if (IsEqualIID(Iid, IID_IDispatchEx))
    {
        *Object = static_cast<IDispatchEx *>(&m_DispatchEx);
    }
    else if (IsEqualIID(Iid, IID_IObjectIdentity))
    {
        WindowIdentity *Identity = new (std::nothrow) WindowIdentity(static_cast<IHTMLWindow2 *>(this));

        if (!Identity)
            return E_OUTOFMEMORY;
        *Object = static_cast<IObjectIdentity *>(Identity);
        return S_OK;
    }
    else if (IsEqualIID(Iid, IID_IProvideClassInfo) || IsEqualIID(Iid, IID_IProvideClassInfo2) ||
             IsEqualIID(Iid, IID_IProvideMultipleClassInfo))
    {
        return BridgeClassInfo(static_cast<IHTMLWindow2 *>(this), L"DispHTMLWindow2", Iid, Object);
    }
    else if (IsEqualIID(Iid, IID_IServiceProvider))
    {
        *Object = static_cast<IServiceProvider *>(&m_Services);
    }
    else if (!IsEqualIID(Iid, IID_IHTMLWindow2))
    {
        *Object = QueryBridge(Iid, this, WindowBridges);
        if (*Object)
            return S_OK;
    }
    if (!*Object)
    {
        Trace("window QI miss " + GuidText(Iid));
        return E_NOINTERFACE;
    }
    AddRef();
    return S_OK;
}

STDMETHODIMP
Window::EnumConnectionPoints(IEnumConnectionPoints **Points)
{
    Trace("window EnumConnectionPoints");
    if (!Points)
        return E_POINTER;
    *Points = new (std::nothrow) lntweb::EnumConnectionPoints({ &m_EventsPoint, &m_Events2Point });
    return *Points ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP
Window::FindConnectionPoint(REFIID Iid, IConnectionPoint **Point)
{
    if (!Point)
        return E_POINTER;
    *Point = nullptr;
    for (ConnectionPoint *Candidate : { &m_EventsPoint, &m_Events2Point })
    {
        if (IsEqualIID(Iid, Candidate->Iid()))
        {
            Trace("window FindConnectionPoint " + GuidText(Iid));
            *Point = Candidate;
            AddRef();
            return S_OK;
        }
    }
    Trace("window FindConnectionPoint miss " + GuidText(Iid));
    return CONNECT_E_NOCONNECTION;
}

STDMETHODIMP
Window::SuperNavigate(BSTR Url, BSTR, BSTR, BSTR, VARIANT *PostData, VARIANT *Headers, ULONG Flags)
{
    if (!m_Owner)
        return E_FAIL;
    return m_Owner->SuperNavigate(Url, PostData, Headers, Flags);
}

STDMETHODIMP
Window::GetAddressBarUrl(BSTR *Url)
{
    if (!Url)
        return E_INVALIDARG;
    *Url = SysAllocString(m_Owner ? Utf8ToWide(m_Owner->CurrentUrl()).c_str() : L"about:blank");
    return *Url ? S_OK : E_OUTOFMEMORY;
}

void
Window::FireLoad()
{
    AddRef();
    FireEvent(m_EventsPoint, m_Events2Point, DISPID_HTMLWINDOWEVENTS2_ONLOAD, "load");
    Release();
}

void
Window::FireError(const std::string &Message, const std::wstring &Url, int Line)
{
    VARIANT Args[3];
    DISPPARAMS Params = { Args, nullptr, 3, 0 };

    V_VT(&Args[0]) = VT_I4;
    V_I4(&Args[0]) = Line;
    V_VT(&Args[1]) = VT_BSTR;
    V_BSTR(&Args[1]) = Url.empty() ? nullptr : SysAllocString(Url.c_str());
    V_VT(&Args[2]) = VT_BSTR;
    V_BSTR(&Args[2]) = SysAllocString(Utf8ToWide(Message).c_str());
    AddRef();
    m_EventsPoint.FireParams(DISPID_HTMLWINDOWEVENTS_ONERROR, &Params);
    m_Events2Point.FireParams(DISPID_HTMLWINDOWEVENTS2_ONERROR, &Params);
    Release();
    SysFreeString(V_BSTR(&Args[1]));
    SysFreeString(V_BSTR(&Args[2]));
}

STDMETHODIMP_(ULONG)
Window::Release()
{
    LONG Refs = InterlockedDecrement(&m_Refs);

    if (!Refs)
        delete this;
    return Refs;
}

STDMETHODIMP
Window::GetTypeInfoCount(UINT *Count)
{
    return BridgeTypeInfoCount(Count);
}

STDMETHODIMP
Window::GetTypeInfo(UINT Index, LCID, ITypeInfo **Info)
{
    return BridgeTypeInfo(DIID_DispHTMLWindow2, Index, Info);
}

STDMETHODIMP
Window::GetIDsOfNames(REFIID, LPOLESTR *Names, UINT Count, LCID, DISPID *Ids)
{
    if (SUCCEEDED(m_Typed.Lookup(WindowBridges, Names, Count, Ids)))
        return S_OK;
    if (!m_Owner)
        return E_ACCESSDENIED;
    return m_Owner->DynamicIds("globalThis", Names, Count, Ids);
}

STDMETHODIMP
Window::Invoke(DISPID Id, REFIID, LCID, WORD Flags, DISPPARAMS *Params, VARIANT *Result, EXCEPINFO *Exception,
               UINT *ArgError)
{
    return InvokeCaller(Id, Flags, Params, Result, Exception, ArgError, nullptr);
}

static HRESULT
PostMessageSource(IServiceProvider *Caller, bool Legacy, IHTMLWindow2 **Source)
{
    IOleCommandTarget *Target = nullptr, *ParentTarget = nullptr;
    IServiceProvider *Parent = nullptr;
    VARIANT Window;
    HRESULT hr;

    *Source = nullptr;
    if (!Caller)
        return E_FAIL;
    if (Caller->QueryService(IID_IActiveScriptSite, IID_IOleCommandTarget, (void **)&Target) != S_OK)
        Target = nullptr;
    if (Legacy && Caller->QueryService(SID_GetCaller, IID_IServiceProvider, (void **)&Parent) == S_OK && Parent)
    {
        hr = Parent->QueryService(IID_IActiveScriptSite, IID_IOleCommandTarget, (void **)&ParentTarget);
        Parent->Release();
        if (hr == S_OK && ParentTarget)
        {
            if (Target)
                Target->Release();
            Target = ParentTarget;
        }
    }
    if (!Target)
        return E_NOINTERFACE;
    VariantInit(&Window);
    hr = Target->Exec(&CGID_ScriptSite, CMDID_SCRIPTSITE_SECURITY_WINDOW, 0, nullptr, &Window);
    Target->Release();
    if (hr != S_OK)
        return hr;
    if (!V_DISPATCH(&Window))
        return E_FAIL;
    hr = V_DISPATCH(&Window)->QueryInterface(IID_IHTMLWindow2, (void **)Source);
    V_DISPATCH(&Window)->Release();
    return hr;
}

HRESULT
PermissionDenied(EXCEPINFO *Exception)
{
    if (!Exception)
        return E_ACCESSDENIED;
    Exception->scode = (SCODE)0x800A0046;
    Exception->bstrDescription = SysAllocString(L"Permission denied");
    return DISP_E_EXCEPTION;
}

bool
Document::RefusesCaller(IServiceProvider *Caller)
{
    IHTMLWindow2 *Source = nullptr, *Known = nullptr;
    Document *Asking = nullptr;
    HRESULT hr;

    if (!Caller)
        return false;
    hr = PostMessageSource(Caller, false, &Source);
    if (hr == E_NOINTERFACE)
        return false;
    if (hr == S_OK && Source && SUCCEEDED(Source->QueryInterface(IID_LntWebWindow, (void **)&Known)) && Known)
        Asking = static_cast<Window *>(Known)->Owner();
    if (Known)
        Known->Release();
    if (Source)
        Source->Release();
    return Asking != this && (!Asking || Asking->OtherOrigin(this));
}

ForeignCall::ForeignCall(Document *Target) : m_Target(Target)
{
    if (!m_Target)
        return;
    m_Target->AddRef();
    m_Target->EnterForeignCall();
}

ForeignCall::ForeignCall(BridgeImplIHTMLWindow2 *Source)
    : ForeignCall(Source ? static_cast<Window *>(Source)->Owner() : nullptr)
{
}

ForeignCall::~ForeignCall()
{
    if (!m_Target)
        return;
    m_Target->LeaveForeignCall();
    m_Target->Release();
}

bool
LocationRefusesCaller(BridgeImplIHTMLWindow2 *Source, IServiceProvider *Caller)
{
    Document *Owner = Source ? static_cast<Window *>(Source)->Owner() : nullptr;

    return Owner && Owner->RefusesCaller(Caller);
}

HRESULT
Window::InvokeForeign(DISPID Id, WORD Flags, DISPPARAMS *Params, VARIANT *Result, EXCEPINFO *Exception,
                      IServiceProvider *Caller)
{
    static const DISPID Allowed[] = {
        DISPID_IHTMLWINDOW2_WINDOW, DISPID_IHTMLWINDOW2_SELF, DISPID_IHTMLWINDOW2_LOCATION, DISPID_IHTMLWINDOW2_CLOSE,
        DISPID_IHTMLWINDOW2_CLOSED, DISPID_IHTMLWINDOW2_FOCUS, DISPID_IHTMLWINDOW2_BLUR, DISPID_IHTMLWINDOW2_FRAMES,
        DISPID_IHTMLFRAMESCOLLECTION2_LENGTH, DISPID_IHTMLWINDOW2_TOP, DISPID_IHTMLWINDOW2_PARENT,
        DISPID_IHTMLWINDOW2_OPENER, DISPID_IHTMLWINDOW6_POSTMESSAGE
    };
    const bool Put = Flags & (DISPATCH_PROPERTYPUT | DISPATCH_PROPERTYPUTREF);

    if (std::find(std::begin(Allowed), std::end(Allowed), Id) == std::end(Allowed) ||
        (Put && Id != DISPID_IHTMLWINDOW2_LOCATION))
        return PermissionDenied(Exception);
    if (Id == DISPID_IHTMLWINDOW2_LOCATION && !Put && (!Params || !Params->cArgs))
    {
        IHTMLLocation *Value;
        HRESULT hr = Location(&m_RestrictedLocation, true, &Value);

        if (FAILED(hr))
            return hr;
        if (Result)
        {
            V_VT(Result) = VT_DISPATCH;
            V_DISPATCH(Result) = Value;
        }
        else
            Value->Release();
        return S_OK;
    }
    ForeignCall Scope(m_Owner);

    return InvokeCaller(Id, Flags, Params, Result, Exception, nullptr, Caller);
}

static BSTR
WindowOrigin(IHTMLWindow2 *Window)
{
    IHTMLLocation *Location = nullptr;
    BSTR Protocol = nullptr, Host = nullptr, Origin;
    std::wstring Text;

    if (SUCCEEDED(Window->get_location(&Location)) && Location)
    {
        Location->get_protocol(&Protocol);
        Location->get_host(&Host);
        Location->Release();
    }
    if (Protocol)
        Text = Protocol;
    if (Host && *Host)
        Text += std::wstring(L"//") + Host;
    SysFreeString(Protocol);
    SysFreeString(Host);
    Origin = SysAllocString(Text.c_str());
    return Origin;
}

HRESULT
Window::PostMessageCaller(DISPPARAMS *Params, VARIANT *Result, IServiceProvider *Caller)
{
    bool Legacy;
    IHTMLWindow2 *Source = nullptr;
    VARIANT Args[4], Ignored;
    HRESULT hr;

    assert(Params && Params->cArgs >= 2);
    if (!m_Owner)
        return E_ACCESSDENIED;
    if (V_VT(&Params->rgvarg[Params->cArgs - 2]) != VT_BSTR)
        return E_INVALIDARG;
    Legacy = LegacyDispatchMode(m_Owner);
    if (PostMessageSource(Caller, Legacy, &Source) != S_OK || !Source)
    {
        if (Legacy)
            return E_ABORT;
        Source = static_cast<IHTMLWindow2 *>(this);
        Source->AddRef();
    }
    Args[0] = Params->rgvarg[Params->cArgs - 1];
    Args[1] = Params->rgvarg[Params->cArgs - 2];
    V_VT(&Args[2]) = VT_DISPATCH;
    V_DISPATCH(&Args[2]) = Source;
    V_VT(&Args[3]) = VT_BSTR;
    V_BSTR(&Args[3]) = WindowOrigin(Source);
    if (!V_BSTR(&Args[3]))
    {
        Source->Release();
        return E_OUTOFMEMORY;
    }
    VariantInit(&Ignored);
    hr = m_Owner->BridgeCall("globalThis", "IHTMLWindow6", "postMessage", BridgeKind::Call, Args, 4,
                             Result ? Result : &Ignored);
    VariantClear(&Ignored);
    SysFreeString(V_BSTR(&Args[3]));
    Source->Release();
    return hr;
}

HRESULT
Window::InvokeCaller(DISPID Id, WORD Flags, DISPPARAMS *Params, VARIANT *Result, EXCEPINFO *Exception, UINT *ArgError,
                     IServiceProvider *Caller)
{
    if (Id == DISPID_IHTMLWINDOW2_SETTIMEOUT || Id == DISPID_IHTMLWINDOW2_SETINTERVAL)
        return DISP_E_MEMBERNOTFOUND;
    if (Id == DISPID_IHTMLWINDOW6_POSTMESSAGE && (Flags & DISPATCH_METHOD) && Params && Params->cArgs >= 2 &&
        !Params->cNamedArgs)
    {
        HRESULT hr = PostMessageCaller(Params, Result, Caller);

        if (FAILED(hr) && Exception)
        {
            Exception->scode = hr;
            return DISP_E_EXCEPTION;
        }
        return hr;
    }
    if ((Id == DISPID_IHTMLWINDOW2_OPTION || Id == DISPID_IHTMLWINDOW2_IMAGE) && Flags == DISPATCH_PROPERTYGET &&
        (!Params || !Params->cArgs))
    {
        ScriptValue Factory;

        if (!m_Owner)
            return E_ACCESSDENIED;
        if (!m_Owner->Evaluate(Id == DISPID_IHTMLWINDOW2_OPTION ? "__lntFactory(\"Option\")" : "__lntFactory(\"Image\")",
                               Factory))
            return E_FAIL;
        return Result ? m_Owner->ToVariant(Factory, Result) : S_OK;
    }
    /* A page may replace the Image or Option member, as in IE */
    if ((Id == DISPID_IHTMLWINDOW2_OPTION || Id == DISPID_IHTMLWINDOW2_IMAGE) && m_Owner && !(Flags & DISPATCH_METHOD) &&
        (Flags & (DISPATCH_PROPERTYPUT | DISPATCH_PROPERTYPUTREF)) && Params && Params->cArgs == 1)
    {
        VARIANT Ignored;
        HRESULT hr;

        VariantInit(&Ignored);
        hr = m_Owner->BridgeCall("globalThis", "IHTMLWindow2", Id == DISPID_IHTMLWINDOW2_OPTION ? "Option" : "Image",
                                 BridgeKind::Put, Params->rgvarg, 1, Result ? Result : &Ignored);
        VariantClear(&Ignored);
        return hr;
    }

    if (Id == DISPID_VALUE && (Flags & DISPATCH_PROPERTYGET) && (!Params || !Params->cArgs))
    {
        /* the default value of the window is its object text, as it is for the other objects of the page */
        BSTR Text = SysAllocString(L"[object]");

        if (!Text)
            return E_OUTOFMEMORY;
        if (Result)
        {
            VariantInit(Result);
            V_VT(Result) = VT_BSTR;
            V_BSTR(Result) = Text;
        }
        else
            SysFreeString(Text);
        return S_OK;
    }

    const BridgeEntry *Entry = m_Typed.Resolve(WindowBridges, Id);

    if (Entry)
    {
        HRESULT hr = IsEqualIID(*Entry->Iid, IID_IHTMLWindow2)
                         ? BridgeInvoke(static_cast<IHTMLWindow2 *>(this), *Entry->Iid, Id, Flags, Params, Result, Exception,
                                        ArgError, Caller)
                         : NewBridgeInvoke(Entry, this, Id, Flags, Params, Result, Exception, ArgError, Caller);
        BSTR Name = nullptr;

        /* A page may replace a member that the table only reads, as in IE */
        if ((hr == DISP_E_BADPARAMCOUNT || hr == DISP_E_MEMBERNOTFOUND) && m_Owner && !(Flags & DISPATCH_METHOD) &&
            (Flags & (DISPATCH_PROPERTYPUT | DISPATCH_PROPERTYPUTREF)) && Params && Params->cArgs == 1 &&
            BridgeMethodName(*Entry->Iid, Id, &Name) && Name)
        {
            VARIANT Ignored;

            VariantInit(&Ignored);
            hr = m_Owner->BridgeCall("globalThis", "IHTMLWindow2", WideToUtf8(Name).c_str(), BridgeKind::Put, Params->rgvarg, 1,
                                     Result ? Result : &Ignored);
            VariantClear(&Ignored);
        }
        SysFreeString(Name);
        return hr;
    }
    if (!m_Owner)
        return E_ACCESSDENIED;
    return m_Owner->DynamicInvoke("globalThis", Id, Flags, Params, Result);
}

STDMETHODIMP
WindowServices::QueryInterface(REFIID Iid, void **Object)
{
    return static_cast<IHTMLWindow2 *>(m_Owner)->QueryInterface(Iid, Object);
}

STDMETHODIMP_(ULONG)
WindowServices::AddRef()
{
    return static_cast<IHTMLWindow2 *>(m_Owner)->AddRef();
}

STDMETHODIMP_(ULONG)
WindowServices::Release()
{
    return static_cast<IHTMLWindow2 *>(m_Owner)->Release();
}

STDMETHODIMP
WindowServices::QueryService(REFGUID Service, REFIID Iid, void **Object)
{
    return m_Owner->QueryService(Service, Iid, Object);
}

HRESULT
Window::QueryService(REFGUID Service, REFIID Iid, void **Object)
{
    IServiceProvider *Services = nullptr;
    HRESULT hr;

    if (!Object)
        return E_POINTER;
    *Object = nullptr;
    if (IsEqualGUID(Service, IID_IHTMLWindow2))
        return static_cast<IHTMLWindow2 *>(this)->QueryInterface(Iid, Object);
    if (!m_Owner || FAILED(static_cast<IHTMLDocument2 *>(m_Owner)->QueryInterface(IID_IServiceProvider, (void **)&Services)))
        return E_NOINTERFACE;
    hr = Services->QueryService(Service, Iid, Object);
    Services->Release();
    return hr;
}

STDMETHODIMP
WindowDispatchEx::QueryInterface(REFIID Iid, void **Object)
{
    return static_cast<IHTMLWindow2 *>(m_Owner)->QueryInterface(Iid, Object);
}

STDMETHODIMP_(ULONG)
WindowDispatchEx::AddRef()
{
    return static_cast<IHTMLWindow2 *>(m_Owner)->AddRef();
}

STDMETHODIMP_(ULONG)
WindowDispatchEx::Release()
{
    return static_cast<IHTMLWindow2 *>(m_Owner)->Release();
}

STDMETHODIMP
WindowDispatchEx::GetTypeInfoCount(UINT *Count)
{
    return m_Owner->GetTypeInfoCount(Count);
}

STDMETHODIMP
WindowDispatchEx::GetTypeInfo(UINT Index, LCID Lcid, ITypeInfo **Info)
{
    return m_Owner->GetTypeInfo(Index, Lcid, Info);
}

STDMETHODIMP
WindowDispatchEx::GetIDsOfNames(REFIID Iid, LPOLESTR *Names, UINT Count, LCID Lcid, DISPID *Ids)
{
    return m_Owner->GetIDsOfNames(Iid, Names, Count, Lcid, Ids);
}

STDMETHODIMP
WindowDispatchEx::Invoke(DISPID Id, REFIID Iid, LCID Lcid, WORD Flags, DISPPARAMS *Params, VARIANT *Result,
                         EXCEPINFO *Exception, UINT *ArgError)
{
    return m_Owner->Invoke(Id, Iid, Lcid, Flags, Params, Result, Exception, ArgError);
}

STDMETHODIMP
WindowDispatchEx::GetDispID(BSTR Name, DWORD Flags, DISPID *Id)
{
    HRESULT hr;

    if (!Name || !Id)
        return E_POINTER;
    for (size_t Index = 0; Index < m_Foreign.size(); ++Index)
    {
        if (m_Foreign[Index].Name == Name)
        {
            *Id = LNTWEB_DISPID_FOREIGN + (DISPID)Index;
            return S_OK;
        }
    }
    if (m_Owner->Owner())
    {
        ULONG Engine;
        DISPID Foreign;

        if (SUCCEEDED(m_Owner->Owner()->ForeignGlobal(Name, Flags, &Engine, &Foreign)))
        {
            hr = m_Owner->GetIDsOfNames(IID_NULL, &Name, 1, LOCALE_SYSTEM_DEFAULT, Id);
            if (SUCCEEDED(hr) && *Id < LNTWEB_DISPID_BASE)
                return hr;
            m_Foreign.push_back({ Name, Engine, Foreign });
            *Id = LNTWEB_DISPID_FOREIGN + (DISPID)(m_Foreign.size() - 1);
            return S_OK;
        }
    }
    hr = m_Owner->GetIDsOfNames(IID_NULL, &Name, 1, LOCALE_SYSTEM_DEFAULT, Id);
    if (hr == DISP_E_UNKNOWNNAME && (Flags & fdexNameCaseInsensitive) && m_Owner->Owner())
    {
        ScriptValue Found;

        if (m_Owner->Owner()->Evaluate("__lntFoldName(globalThis, " + Quote(WideToUtf8(Name)) + ")", Found) &&
            Found.Type == ScriptValue::Kind::String)
        {
            std::wstring Real = Utf8ToWide(Found.Text);
            LPOLESTR RealName = const_cast<LPOLESTR>(Real.c_str());

            hr = m_Owner->GetIDsOfNames(IID_NULL, &RealName, 1, LOCALE_SYSTEM_DEFAULT, Id);
        }
    }
    if (hr == DISP_E_UNKNOWNNAME && (Flags & fdexNameEnsure) && m_Owner->Owner())
        hr = m_Owner->Owner()->DynamicId("globalThis", WideToUtf8(Name), true, Id);
    return hr;
}

STDMETHODIMP
WindowDispatchEx::DeleteMemberByName(BSTR Name, DWORD)
{
    DISPID Id;

    if (!Name)
        return E_POINTER;
    if (!m_Owner->Owner())
        return E_ACCESSDENIED;
    if (SUCCEEDED(m_Owner->GetIDsOfNames(IID_NULL, &Name, 1, LOCALE_SYSTEM_DEFAULT, &Id)) && Id < LNTWEB_DISPID_BASE)
        return S_FALSE;
    if (LegacyDispatchMode(m_Owner->Owner()))
        return E_NOTIMPL;
    return m_Owner->Owner()->DynamicDelete("globalThis", WideToUtf8(Name));
}

STDMETHODIMP
WindowDispatchEx::DeleteMemberByDispID(DISPID Id)
{
    ITypeInfo *Info = nullptr;
    HRESULT hr;

    if (!m_Owner->Owner())
        return E_ACCESSDENIED;
    m_Owner->GetTypeInfo(0, LOCALE_SYSTEM_DEFAULT, &Info);
    hr = ExDeleteByDispID(m_Owner->Owner(), Info, "globalThis", Id);
    if (Info)
        Info->Release();
    return hr;
}

STDMETHODIMP
WindowDispatchEx::GetMemberProperties(DISPID Id, DWORD Fetch, DWORD *Properties)
{
    ITypeInfo *Info = nullptr;
    HRESULT hr;

    if (!m_Owner->Owner())
        return E_ACCESSDENIED;
    m_Owner->GetTypeInfo(0, LOCALE_SYSTEM_DEFAULT, &Info);
    hr = ExMemberProperties(m_Owner->Owner(), Info, "globalThis", Id, Fetch, Properties);
    if (Info)
        Info->Release();
    return hr;
}

STDMETHODIMP
WindowDispatchEx::GetMemberName(DISPID Id, BSTR *Name)
{
    ITypeInfo *Info = nullptr;
    HRESULT hr;

    if (!m_Owner->Owner())
        return E_ACCESSDENIED;
    m_Owner->GetTypeInfo(0, LOCALE_SYSTEM_DEFAULT, &Info);
    hr = ExMemberName(m_Owner->Owner(), Info, Id, Name);
    if (Info)
        Info->Release();
    return hr;
}

STDMETHODIMP
WindowDispatchEx::GetNextDispID(DWORD, DISPID Id, DISPID *Next)
{
    ITypeInfo *Info = nullptr;
    HRESULT hr;

    if (!m_Owner->Owner())
        return E_ACCESSDENIED;
    m_Owner->GetTypeInfo(0, LOCALE_SYSTEM_DEFAULT, &Info);
    hr = ExNextDispID(m_Owner->Owner(), Info, "globalThis", m_Builtins, m_Listed, Id, Next);
    if (Info)
        Info->Release();
    return hr;
}

STDMETHODIMP
WindowDispatchEx::GetNameSpaceParent(IUnknown **Parent)
{
    if (!Parent)
        return E_POINTER;
    *Parent = nullptr;
    return S_OK;
}

STDMETHODIMP
WindowDispatchEx::InvokeEx(DISPID Id, LCID Lcid, WORD Flags, DISPPARAMS *Params, VARIANT *Result, EXCEPINFO *Exception,
                           IServiceProvider *Caller)
{
    if (m_Owner->Owner() && m_Owner->Owner()->RefusesCaller(Caller))
        return m_Owner->InvokeForeign(Id, Flags, Params, Result, Exception, Caller);
    if (Id >= LNTWEB_DISPID_FOREIGN && (size_t)(Id - LNTWEB_DISPID_FOREIGN) < m_Foreign.size())
    {
        const ForeignName &Entry = m_Foreign[Id - LNTWEB_DISPID_FOREIGN];

        if (!m_Owner->Owner())
            return E_ACCESSDENIED;
        return m_Owner->Owner()->ForeignInvoke(Entry.Engine, Entry.Id, Lcid, Flags, Params, Result, Exception, Caller);
    }
    return m_Owner->InvokeCaller(Id, Flags, Params, Result, Exception, nullptr, Caller);
}

HRESULT
Window::Bridge(const char *Interface, const char *Name, BridgeKind Kind, VARIANT *Args, UINT Count, VARIANT *Result)
{
    if (!m_Owner)
        return E_ACCESSDENIED;
    if (!strcmp(Interface, "IHTMLWindow2") && Kind == BridgeKind::Call && !strcmp(Name, "open") && Count >= 1 &&
        V_VT(&Args[0]) == VT_BSTR && V_BSTR(&Args[0]))
    {
        std::wstring Url = V_BSTR(&Args[0]);
        BSTR Original = V_BSTR(&Args[0]), Translated;
        HRESULT hr;

        m_Owner->TranslateHostUrl(Url);
        Translated = SysAllocString(Url.c_str());
        if (!Translated)
            return E_OUTOFMEMORY;
        V_BSTR(&Args[0]) = Translated;
        hr = m_Owner->BridgeCall("globalThis", Interface, Name, Kind, Args, Count, Result);
        V_BSTR(&Args[0]) = Original;
        SysFreeString(Translated);
        return hr;
    }
    if (!strcmp(Interface, "IHTMLWindow4") && !strcmp(Name, "frameElement") && Kind == BridgeKind::Get && m_Owner->FrameParent())
        return FrameElementOf(m_Owner->FrameParent(), static_cast<IHTMLWindow2 *>(this), Result);
    return WindowMembers(Interface, Name, Kind, Args, Count, Result);
}

HRESULT
Window::WindowMembers(const char *Interface, const char *Name, BridgeKind Kind, VARIANT *Args, UINT Count, VARIANT *Result)
{
    HRESULT hr = m_Owner->BridgeCall("globalThis", Interface, Name, Kind, Args, Count, Result);

    if (FAILED(hr))
        return hr;
    if (!strcmp(Interface, "IHTMLWindow7") && !strcmp(Name, "performance") && Result)
    {
        /* performance takes what it is given and gives it back with the same type (dom.c test_window) */
        if (Kind == BridgeKind::Put && Count >= 1)
        {
            VariantClear(&m_Performance);
            return VariantCopy(&m_Performance, &Args[0]);
        }
        if (Kind == BridgeKind::Get && V_VT(&m_Performance) != VT_EMPTY)
            return VariantCopy(Result, &m_Performance);
    }
    else if (!strcmp(Interface, "IHTMLWindow2") && Kind == BridgeKind::Get && Result)
    {
        if (!strcmp(Name, "status"))
        {
            /* a status that was not set has no text: a NULL string, not an empty one */
            if (V_VT(Result) == VT_BSTR && !*V_BSTR(Result))
            {
                SysFreeString(V_BSTR(Result));
                V_BSTR(Result) = nullptr;
            }
        }
        else if (!strcmp(Name, "opener"))
        {
            /* a window that nobody opened has no opener at all, which is an empty variant, not a null one */
            if (!m_OpenerSet && V_VT(Result) == VT_NULL)
                V_VT(Result) = VT_EMPTY;
        }
    }
    else if (!strcmp(Interface, "IHTMLWindow2") && Kind == BridgeKind::Put && !strcmp(Name, "opener"))
        m_OpenerSet = true;
    else if (!strcmp(Interface, "IHTMLWindow2") && Kind == BridgeKind::Call && Result && V_VT(Result) == VT_EMPTY &&
             (!strcmp(Name, "moveBy") || !strcmp(Name, "resizeBy")))
    {
        /* the frame was not moved or resized: S_FALSE */
        return S_FALSE;
    }
    return hr;
}

STDMETHODIMP
Window::toString(BSTR *String)
{
    if (!String)
        return E_INVALIDARG;
    return BridgeImplIHTMLWindow2::toString(String);
}

STDMETHODIMP
Window::open(BSTR Url, BSTR Name, BSTR Features, VARIANT_BOOL Replace, IHTMLWindow2 **Result)
{
    if (!Result)
        return E_POINTER;
    *Result = nullptr;
    if (!m_Owner)
        return E_ACCESSDENIED;
    if (Name && Name[0] == L'_' && wcscmp(Name, L"_blank"))
        return BridgeImplIHTMLWindow2::open(Url, Name, Features, Replace, Result);
    return m_Owner->OpenWindow(Url, Name, Features, Replace != VARIANT_FALSE, Result);
}

STDMETHODIMP
Window::close()
{
    HRESULT hr = BridgeImplIHTMLWindow2::close();

    if (m_Owner)
        m_Owner->ReleaseWindowHold();
    return hr;
}

STDMETHODIMP
Window::get_parent(IHTMLWindow2 **Value)
{
    IHTMLWindow2 *Parent = m_Owner ? m_Owner->FrameParent() : nullptr;

    if (!m_Owner)
    {
        if (!Value)
            return E_POINTER;
        AddRef();
        *Value = static_cast<IHTMLWindow2 *>(this);
        return S_OK;
    }
    if (!Parent)
        return BridgeImplIHTMLWindow2::get_parent(Value);
    if (!Value)
        return E_POINTER;
    Parent->AddRef();
    *Value = Parent;
    return S_OK;
}

STDMETHODIMP
Window::focus()
{
    HWND View = m_Owner ? m_Owner->View() : nullptr;

    if (View && GetWindowThreadProcessId(View, nullptr) == GetCurrentThreadId() && !IsChild(View, GetFocus()))
        SetFocus(View);
    return BridgeImplIHTMLWindow2::focus();
}

STDMETHODIMP
Window::get_top(IHTMLWindow2 **Value)
{
    IHTMLWindow2 *Parent = m_Owner ? m_Owner->FrameParent() : nullptr;

    if (!Parent)
        return BridgeImplIHTMLWindow2::get_top(Value);
    if (!Value)
        return E_POINTER;
    *Value = nullptr;
    return Parent->get_top(Value);
}

STDMETHODIMP
Window::get_document(IHTMLDocument2 **Value)
{
    if (!Value)
        return E_POINTER;
    *Value = nullptr;
    if (m_Owner)
        return m_Owner->GetNode(Value);
    if (!m_Detached)
    {
        DocumentNode *Node = new (std::nothrow) DocumentNode();

        if (!Node)
            return E_OUTOFMEMORY;
        m_Detached = static_cast<IHTMLDocument2 *>(Node);
    }
    m_Detached->AddRef();
    *Value = m_Detached;
    return S_OK;
}

STDMETHODIMP
Window::execScript(BSTR Code, BSTR Language, VARIANT *Result)
{
    ScriptValue Value;

    if (Language && *Language && !ScriptHost::IsJavaScript(Language))
    {
        if (!m_Owner)
            return E_ACCESSDENIED;
        return m_Owner->RunForeignScript(Language, Code ? Code : L"", Result);
    }
    if (Result)
        VariantInit(Result);
    if (!Code || !*Code)
        return E_INVALIDARG;
    if (!m_Owner)
        return E_ACCESSDENIED;
    if (!m_Owner->Evaluate(WideToUtf8(Code), Value, true))
        return E_FAIL;
    return Value.Type == ScriptValue::Kind::Error ? SCRIPT_E_REPORTED : S_OK;
}

STDMETHODIMP
Window::get_external(IDispatch **Value)
{
    if (!Value)
        return E_POINTER;
    *Value = nullptr;
    if (!m_Owner)
        return E_ACCESSDENIED;
    *Value = m_Owner->External();
    return S_OK;
}

STDMETHODIMP
WindowForBindingUI::QueryInterface(REFIID Iid, void **Object)
{
    if (!Object)
        return E_POINTER;
    if (!IsEqualIID(Iid, IID_IUnknown) && !IsEqualIID(Iid, IID_IWindowForBindingUI))
    {
        *Object = nullptr;
        return E_NOINTERFACE;
    }
    *Object = static_cast<IWindowForBindingUI *>(this);
    AddRef();
    return S_OK;
}

STDMETHODIMP
WindowForBindingUI::GetWindow(REFGUID, HWND *Window)
{
    if (!Window)
        return E_INVALIDARG;
    *Window = m_Owner->m_WindowCreated ? m_Owner->m_View : m_Owner->m_Parking;
    return S_OK;
}

}
