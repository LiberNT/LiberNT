/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Event objects and connection points of the HTML document
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "documentp.h"

namespace lntweb
{
STDMETHODIMP
EventObject::QueryInterface(REFIID Iid, void **Object)
{
    if (!Object)
        return E_POINTER;
    *Object = nullptr;
    if (IsEqualIID(Iid, IID_IUnknown) || IsEqualIID(Iid, IID_IDispatch) || IsEqualIID(Iid, IID_IHTMLEventObj))
        *Object = static_cast<IHTMLEventObj *>(this);
    if (!*Object)
    {
        Trace("event QI miss " + GuidText(Iid));
        return E_NOINTERFACE;
    }
    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG)
EventObject::Release()
{
    LONG Refs = InterlockedDecrement(&m_Refs);

    if (!Refs)
    {
        VariantClear(&m_ReturnValue);
        delete this;
    }
    return Refs;
}

STDMETHODIMP
EventObject::GetTypeInfoCount(UINT *Count)
{
    if (!Count)
        return E_POINTER;
    *Count = 0;
    return S_OK;
}

STDMETHODIMP
EventObject::GetTypeInfo(UINT, LCID, ITypeInfo **Info)
{
    if (Info)
        *Info = nullptr;
    LNTWEB_TRACE_NOTIMPL();
    return E_NOTIMPL;
}

STDMETHODIMP
EventObject::GetIDsOfNames(REFIID, LPOLESTR *Names, UINT Count, LCID, DISPID *Ids)
{
    static const struct
    {
        const WCHAR *Name;
        DISPID Id;
    } Members[] = {
        { L"type", DISPID_IHTMLEVENTOBJ_TYPE },
        { L"returnValue", DISPID_IHTMLEVENTOBJ_RETURNVALUE },
        { L"cancelBubble", DISPID_IHTMLEVENTOBJ_CANCELBUBBLE },
        { L"srcElement", DISPID_IHTMLEVENTOBJ_SRCELEMENT },
    };

    if (!Names || !Ids || !Count)
        return E_INVALIDARG;
    for (UINT Index = 0; Index < Count; Index++)
        Ids[Index] = DISPID_UNKNOWN;
    for (const auto &Member : Members)
    {
        if (!_wcsicmp(Names[0], Member.Name))
        {
            Ids[0] = Member.Id;
            return Count == 1 ? S_OK : DISP_E_UNKNOWNNAME;
        }
    }
    Trace("event unknown name " + WideToUtf8(Names[0]));
    return DISP_E_UNKNOWNNAME;
}

STDMETHODIMP
EventObject::Invoke(DISPID Id, REFIID, LCID, WORD Flags, DISPPARAMS *Params, VARIANT *Result, EXCEPINFO *, UINT *)
{
    VARIANT Converted;
    HRESULT hr;

    if (!Params)
        return E_INVALIDARG;
    if (Flags & DISPATCH_PROPERTYPUT)
    {
        if (Params->cArgs != 1)
            return DISP_E_BADPARAMCOUNT;
        switch (Id)
        {
            case DISPID_IHTMLEVENTOBJ_RETURNVALUE:
                return put_returnValue(Params->rgvarg[0]);
            case DISPID_IHTMLEVENTOBJ_CANCELBUBBLE:
                VariantInit(&Converted);
                hr = VariantChangeType(&Converted, &Params->rgvarg[0], 0, VT_BOOL);
                if (FAILED(hr))
                    return hr;
                return put_cancelBubble(V_BOOL(&Converted));
            default:
                return DISP_E_MEMBERNOTFOUND;
        }
    }
    if (!Result)
        return E_POINTER;
    VariantInit(Result);
    switch (Id)
    {
        case DISPID_IHTMLEVENTOBJ_TYPE:
            V_VT(Result) = VT_BSTR;
            return get_type(&V_BSTR(Result));
        case DISPID_IHTMLEVENTOBJ_RETURNVALUE:
            return get_returnValue(Result);
        case DISPID_IHTMLEVENTOBJ_CANCELBUBBLE:
            V_VT(Result) = VT_BOOL;
            return get_cancelBubble(&V_BOOL(Result));
        case DISPID_IHTMLEVENTOBJ_SRCELEMENT:
            V_VT(Result) = VT_NULL;
            return S_OK;
        default:
            Trace("event invoke miss " + std::to_string(Id));
            return DISP_E_MEMBERNOTFOUND;
    }
}

STDMETHODIMP
EventObject::get_srcElement(IHTMLElement **p)
{
    if (!p)
        return E_POINTER;
    *p = nullptr;
    return S_OK;
}

STDMETHODIMP
EventObject::put_returnValue(VARIANT v)
{
    return VariantCopy(&m_ReturnValue, &v);
}

STDMETHODIMP
EventObject::get_returnValue(VARIANT *p)
{
    if (!p)
        return E_POINTER;
    VariantInit(p);
    return VariantCopy(p, &m_ReturnValue);
}

STDMETHODIMP
EventObject::put_cancelBubble(VARIANT_BOOL v)
{
    m_CancelBubble = v != VARIANT_FALSE;
    return S_OK;
}

STDMETHODIMP
EventObject::get_cancelBubble(VARIANT_BOOL *p)
{
    if (!p)
        return E_POINTER;
    *p = m_CancelBubble ? VARIANT_TRUE : VARIANT_FALSE;
    return S_OK;
}

STDMETHODIMP
EventObject::get_type(BSTR *p)
{
    if (!p)
        return E_POINTER;
    *p = ToBstr(m_Type);
    return *p ? S_OK : E_OUTOFMEMORY;
}

bool
EventObject::Cancelled() const
{
    return V_VT(&m_ReturnValue) == VT_BOOL && V_BOOL(&m_ReturnValue) == VARIANT_FALSE;
}

HRESULT
EventObject::GetFalse(VARIANT_BOOL *p)
{
    if (!p)
        return E_POINTER;
    *p = VARIANT_FALSE;
    return S_OK;
}

HRESULT
EventObject::GetZero(LONG *p)
{
    if (!p)
        return E_POINTER;
    *p = 0;
    return S_OK;
}

void
Document::NotifyFocus()
{
    IOleControlSite *Site = nullptr;

    if (!m_Site || FAILED(m_Site->QueryInterface(IID_IOleControlSite, (void **)&Site)) || !Site)
        return;
    Site->OnFocus(m_Focus);
    Site->Release();
}

void
Document::NotifyInPlace()
{
    ScriptValue Ignored;

    RunHook(m_InPlaceActive ? "__lntInPlace(true)" : "__lntInPlace(false)", Ignored);
}

STDMETHODIMP
Document::EnumConnectionPoints(IEnumConnectionPoints **Points)
{
    Trace("EnumConnectionPoints");
    if (!Points)
        return E_POINTER;
    *Points = new (std::nothrow) lntweb::EnumConnectionPoints(
        { &m_DispatchPoint, &m_NotifyPoint, &m_EventsPoint, &m_Events2Point });
    return *Points ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP
Document::FindConnectionPoint(REFIID Iid, IConnectionPoint **Point)
{
    if (!Point)
        return E_POINTER;
    *Point = nullptr;
    for (ConnectionPoint *Candidate : { &m_DispatchPoint, &m_NotifyPoint, &m_EventsPoint, &m_Events2Point })
    {
        if (IsEqualIID(Iid, Candidate->Iid()))
        {
            Trace("FindConnectionPoint " + GuidText(Iid));
            if (Candidate == &m_EventsPoint || Candidate == &m_Events2Point || Candidate == &m_DispatchPoint)
            {
                ScriptValue Ignored;

                Evaluate("__lntSinkListen(0)", Ignored);
            }
            *Point = Candidate;
            AddRef();
            return S_OK;
        }
    }
    Trace("FindConnectionPoint miss " + GuidText(Iid));
    return CONNECT_E_NOCONNECTION;
}

ConnectionPoint::~ConnectionPoint()
{
    for (IUnknown *Sink : m_Sinks)
    {
        if (Sink)
            Sink->Release();
    }
}

bool
ConnectionPoint::Fire(DISPID Id, IDispatch *Argument)
{
    VARIANT Value;
    DISPPARAMS Params = {};

    if (Argument)
    {
        VariantInit(&Value);
        V_VT(&Value) = VT_DISPATCH;
        V_DISPATCH(&Value) = Argument;
        Params.rgvarg = &Value;
        Params.cArgs = 1;
    }
    return FireParams(Id, &Params);
}

bool
ConnectionPoint::FireParams(DISPID Id, DISPPARAMS *Params)
{
    bool Cancel = false;

    assert(Params && (Params->cArgs == 0 || Params->rgvarg));
    for (IUnknown *Sink : Sinks())
    {
        VARIANT Result;
        EXCEPINFO Exception = {};
        UINT ArgumentError = 0;

        VariantInit(&Result);
        static_cast<IDispatch *>(Sink)->Invoke(Id, IID_NULL, LOCALE_SYSTEM_DEFAULT, DISPATCH_METHOD, Params, &Result,
                                               &Exception, &ArgumentError);
        if (V_VT(&Result) == VT_BOOL && V_BOOL(&Result) == VARIANT_FALSE)
            Cancel = true;
        VariantClear(&Result);
        SysFreeString(Exception.bstrSource);
        SysFreeString(Exception.bstrDescription);
        SysFreeString(Exception.bstrHelpFile);
        Sink->Release();
    }
    return Cancel;
}

std::vector<IUnknown *>
ConnectionPoint::Sinks() const
{
    std::vector<IUnknown *> Result;

    for (IUnknown *Sink : m_Sinks)
    {
        if (Sink)
        {
            Sink->AddRef();
            Result.push_back(Sink);
        }
    }
    return Result;
}

EnumConnections::EnumConnections(const std::vector<CONNECTDATA> &Items, size_t Position)
    : m_Items(Items), m_Position(Position)
{
    for (CONNECTDATA &Item : m_Items)
        Item.pUnk->AddRef();
}

EnumConnections::~EnumConnections()
{
    for (CONNECTDATA &Item : m_Items)
        Item.pUnk->Release();
}

STDMETHODIMP
EnumConnections::QueryInterface(REFIID Iid, void **Object)
{
    if (!Object)
        return E_POINTER;
    *Object = nullptr;
    if (!IsEqualIID(Iid, IID_IUnknown) && !IsEqualIID(Iid, IID_IEnumConnections))
        return E_NOINTERFACE;
    *Object = static_cast<IEnumConnections *>(this);
    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG)
EnumConnections::Release()
{
    LONG Refs = InterlockedDecrement(&m_Refs);

    if (!Refs)
        delete this;
    return Refs;
}

STDMETHODIMP
EnumConnections::Next(ULONG Count, CONNECTDATA *Items, ULONG *Fetched)
{
    ULONG Done = 0;

    if (!Items || (Count > 1 && !Fetched))
        return E_POINTER;
    while (Done < Count && m_Position < m_Items.size())
    {
        Items[Done] = m_Items[m_Position++];
        Items[Done].pUnk->AddRef();
        Done++;
    }
    if (Fetched)
        *Fetched = Done;
    return Done == Count ? S_OK : S_FALSE;
}

STDMETHODIMP
EnumConnections::Skip(ULONG Count)
{
    if (Count > m_Items.size() - m_Position)
    {
        m_Position = m_Items.size();
        return S_FALSE;
    }
    m_Position += Count;
    return S_OK;
}

STDMETHODIMP
EnumConnections::Reset()
{
    m_Position = 0;
    return S_OK;
}

STDMETHODIMP
EnumConnections::Clone(IEnumConnections **Clone)
{
    if (!Clone)
        return E_POINTER;
    *Clone = new (std::nothrow) EnumConnections(m_Items, m_Position);
    return *Clone ? S_OK : E_OUTOFMEMORY;
}

EnumConnectionPoints::EnumConnectionPoints(const std::vector<IConnectionPoint *> &Items, size_t Position)
    : m_Items(Items), m_Position(Position)
{
    for (IConnectionPoint *Item : m_Items)
        Item->AddRef();
}

EnumConnectionPoints::~EnumConnectionPoints()
{
    for (IConnectionPoint *Item : m_Items)
        Item->Release();
}

STDMETHODIMP
EnumConnectionPoints::QueryInterface(REFIID Iid, void **Object)
{
    if (!Object)
        return E_POINTER;
    *Object = nullptr;
    if (!IsEqualIID(Iid, IID_IUnknown) && !IsEqualIID(Iid, IID_IEnumConnectionPoints))
        return E_NOINTERFACE;
    *Object = static_cast<IEnumConnectionPoints *>(this);
    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG)
EnumConnectionPoints::Release()
{
    LONG Refs = InterlockedDecrement(&m_Refs);

    if (!Refs)
        delete this;
    return Refs;
}

STDMETHODIMP
EnumConnectionPoints::Next(ULONG Count, IConnectionPoint **Items, ULONG *Fetched)
{
    ULONG Done = 0;

    if (!Items || (Count > 1 && !Fetched))
        return E_POINTER;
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
EnumConnectionPoints::Skip(ULONG Count)
{
    if (Count > m_Items.size() - m_Position)
    {
        m_Position = m_Items.size();
        return S_FALSE;
    }
    m_Position += Count;
    return S_OK;
}

STDMETHODIMP
EnumConnectionPoints::Reset()
{
    m_Position = 0;
    return S_OK;
}

STDMETHODIMP
EnumConnectionPoints::Clone(IEnumConnectionPoints **Clone)
{
    if (!Clone)
        return E_POINTER;
    *Clone = new (std::nothrow) EnumConnectionPoints(m_Items, m_Position);
    return *Clone ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP
ConnectionPoint::QueryInterface(REFIID Iid, void **Object)
{
    if (!Object)
        return E_POINTER;
    *Object = nullptr;
    if (!IsEqualIID(Iid, IID_IUnknown) && !IsEqualIID(Iid, IID_IConnectionPoint))
        return E_NOINTERFACE;
    *Object = static_cast<IConnectionPoint *>(this);
    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG)
ConnectionPoint::AddRef()
{
    return m_Owner->AddRef();
}

STDMETHODIMP_(ULONG)
ConnectionPoint::Release()
{
    return m_Owner->Release();
}

STDMETHODIMP
ConnectionPoint::GetConnectionInterface(IID *Iid)
{
    if (!Iid)
        return E_POINTER;
    *Iid = m_Iid;
    return S_OK;
}

STDMETHODIMP
ConnectionPoint::GetConnectionPointContainer(IConnectionPointContainer **Container)
{
    if (!Container)
        return E_POINTER;
    return m_Owner->QueryInterface(IID_IConnectionPointContainer, (void **)Container);
}

STDMETHODIMP
ConnectionPoint::Advise(IUnknown *Sink, DWORD *Cookie)
{
    IUnknown *Found = nullptr;
    HRESULT hr;
    size_t Index;

    if (!Sink)
    {
        Trace("Advise " + GuidText(m_Iid) + " without a sink");
        return E_POINTER;
    }
    hr = Sink->QueryInterface(m_Iid, (void **)&Found);
    if (FAILED(hr) && !IsEqualIID(m_Iid, IID_IPropertyNotifySink))
        hr = Sink->QueryInterface(IID_IDispatch, (void **)&Found);
    if (FAILED(hr) || !Found)
    {
        Trace("Advise " + GuidText(m_Iid) + " cannot connect");
        return CONNECT_E_CANNOTCONNECT;
    }
    for (Index = 0; Index < m_Sinks.size() && m_Sinks[Index]; Index++)
        ;
    if (Index == m_Sinks.size())
        m_Sinks.push_back(Found);
    else
        m_Sinks[Index] = Found;
    if (Cookie)
        *Cookie = (DWORD)(Index + 1);
    Trace("Advise " + GuidText(m_Iid) + " cookie " + std::to_string(Index + 1));
    return S_OK;
}

STDMETHODIMP
ConnectionPoint::Unadvise(DWORD Cookie)
{
    if (!Cookie || Cookie > m_Sinks.size() || !m_Sinks[Cookie - 1])
    {
        Trace("Unadvise " + GuidText(m_Iid) + " no connection " + std::to_string(Cookie));
        return CONNECT_E_NOCONNECTION;
    }
    IUnknown *Sink = m_Sinks[Cookie - 1];
    m_Sinks[Cookie - 1] = nullptr;
    Sink->Release();
    Trace("Unadvise " + GuidText(m_Iid) + " cookie " + std::to_string(Cookie));
    return S_OK;
}

STDMETHODIMP
ConnectionPoint::EnumConnections(IEnumConnections **Connections)
{
    std::vector<CONNECTDATA> Items;

    if (!Connections)
        return E_POINTER;
    for (size_t Index = 0; Index < m_Sinks.size(); Index++)
    {
        if (m_Sinks[Index])
            Items.push_back({ m_Sinks[Index], (DWORD)(Index + 1) });
    }
    *Connections = new (std::nothrow) lntweb::EnumConnections(Items);
    return *Connections ? S_OK : E_OUTOFMEMORY;
}

void
Document::NotifyChanged(DISPID Id)
{
    AddRef();
    for (IUnknown *Sink : m_NotifyPoint.Sinks())
    {
        static_cast<IPropertyNotifySink *>(Sink)->OnChanged(Id);
        Sink->Release();
    }
    Release();
}

bool
Document::NotifyWindowClosing()
{
    IConnectionPointContainer *Container = nullptr;
    IConnectionPoint *Point = nullptr;
    IEnumConnections *Connections = nullptr;
    VARIANT_BOOL Cancel = VARIANT_FALSE;

    if (!m_WebBrowser || FAILED(m_WebBrowser->QueryInterface(IID_IConnectionPointContainer, (void **)&Container)))
        return false;
    if (SUCCEEDED(Container->FindConnectionPoint(DIID_DWebBrowserEvents2, &Point)))
    {
        if (SUCCEEDED(Point->EnumConnections(&Connections)))
        {
            while (!Cancel)
            {
                CONNECTDATA Data = {};
                ULONG Fetched = 0;
                IDispatch *Sink = nullptr;
                VARIANT Arguments[2];
                DISPPARAMS Params = { Arguments, nullptr, 2, 0 };

                if (Connections->Next(1, &Data, &Fetched) != S_OK || !Fetched)
                    break;
                if (!Data.pUnk)
                    continue;
                if (SUCCEEDED(Data.pUnk->QueryInterface(IID_IDispatch, (void **)&Sink)))
                {
                    V_VT(&Arguments[0]) = VT_BYREF | VT_BOOL;
                    V_BOOLREF(&Arguments[0]) = &Cancel;
                    V_VT(&Arguments[1]) = VT_BOOL;
                    V_BOOL(&Arguments[1]) = VARIANT_FALSE;
                    Sink->Invoke(DISPID_WINDOWCLOSING, IID_NULL, 0, DISPATCH_METHOD, &Params, nullptr, nullptr, nullptr);
                    Sink->Release();
                }
                Data.pUnk->Release();
            }
            Connections->Release();
        }
        Point->Release();
    }
    Container->Release();
    return Cancel != VARIANT_FALSE;
}

}
