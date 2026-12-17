/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ActiveX controls hosted by object elements
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "lntwebp.h"
#include "plugin.h"
#include "secmgr.h"

#include <ole2.h>
#include <olectl.h>
#include <ocidl.h>
#include <objsafe.h>
#include <mshtmdid.h>
#include <urlmon.h>
#include <wininet.h>
#include <strsafe.h>
#include <cassert>
#include <new>

namespace lntweb
{

extern "C" const unsigned char LntWebWrapThunks[];
extern "C" const unsigned LntWebWrapThunkStride;

#define LNTWEB_WRAP_SLOTS 100

class InterfaceWrapper
{
public:
    static HRESULT Create(IUnknown *Inner, IUnknown *Owner, REFIID Iid, IUnknown **Wrapper)
    {
        InterfaceWrapper *Created;

        if (!InitializeTable())
            return E_OUTOFMEMORY;
        Created = new (std::nothrow) InterfaceWrapper(Inner, Owner, Iid);
        if (!Created)
            return E_OUTOFMEMORY;
        *Wrapper = reinterpret_cast<IUnknown *>(Created);
        return S_OK;
    }

private:
    InterfaceWrapper(IUnknown *Inner, IUnknown *Owner, REFIID Iid)
        : m_Table(s_Table), m_Inner(Inner), m_Owner(Owner), m_Iid(Iid)
    {
        assert(offsetof(InterfaceWrapper, m_Inner) == sizeof(void *) && m_Table == s_Table);
        m_Inner->AddRef();
        if (m_Owner)
            m_Owner->AddRef();
    }
    ~InterfaceWrapper()
    {
        if (m_Owner)
            m_Owner->Release();
    }

    static bool InitializeTable()
    {
        static INIT_ONCE Once = INIT_ONCE_STATIC_INIT;

        return InitOnceExecuteOnce(&Once, Fill, nullptr, nullptr) != FALSE;
    }
    static BOOL CALLBACK Fill(PINIT_ONCE, PVOID, PVOID *)
    {
        s_Table[0] = (void *)&QueryInterfaceThunk;
        s_Table[1] = (void *)&AddRefThunk;
        s_Table[2] = (void *)&ReleaseThunk;
        for (unsigned Index = 3; Index < LNTWEB_WRAP_SLOTS; Index++)
            s_Table[Index] = (void *)(LntWebWrapThunks + Index * LntWebWrapThunkStride);
        return TRUE;
    }
    static HRESULT STDMETHODCALLTYPE QueryInterfaceThunk(InterfaceWrapper *Self, REFIID Iid, void **Object)
    {
        if (Self->m_Owner)
            return Self->m_Owner->QueryInterface(Iid, Object);
        if (!Object)
            return E_POINTER;
        if (IsEqualIID(Iid, IID_IUnknown) || IsEqualIID(Iid, IID_IDispatch) || IsEqualIID(Iid, Self->m_Iid))
        {
            *Object = Self;
            AddRefThunk(Self);
            return S_OK;
        }
        return Self->m_Inner->QueryInterface(Iid, Object);
    }
    static ULONG STDMETHODCALLTYPE AddRefThunk(InterfaceWrapper *Self)
    {
        return InterlockedIncrement(&Self->m_Refs);
    }
    static ULONG STDMETHODCALLTYPE ReleaseThunk(InterfaceWrapper *Self)
    {
        LONG Refs = InterlockedDecrement(&Self->m_Refs);

        assert(Refs >= 0);
        if (!Refs)
        {
            Self->m_Inner->Release();
            delete Self;
        }
        return Refs;
    }

    static void *s_Table[LNTWEB_WRAP_SLOTS];

    [[maybe_unused]] void **m_Table;
    IUnknown *m_Inner;
    IUnknown *m_Owner;
    IID m_Iid;
    LONG m_Refs = 1;
};

void *InterfaceWrapper::s_Table[LNTWEB_WRAP_SLOTS];

HRESULT
WrapInterface(IUnknown *Inner, IUnknown *Owner, IUnknown **Wrapper)
{
    if (!Inner || !Owner || !Wrapper)
        return E_POINTER;
    *Wrapper = nullptr;
    return InterfaceWrapper::Create(Inner, Owner, IID_NULL, Wrapper);
}

HRESULT
WrapService(IUnknown *Inner, REFIID Iid, IUnknown **Wrapper)
{
    if (!Inner || !Wrapper)
        return E_POINTER;
    *Wrapper = nullptr;
    return InterfaceWrapper::Create(Inner, nullptr, Iid, Wrapper);
}

static bool
MarkedSafe(IUnknown *Control, REFCLSID Clsid)
{
    IObjectSafety *Safety = nullptr;
    bool Safe;

    if (ImplementsCategory(Clsid, SafeForScriptingCategory) && ImplementsCategory(Clsid, SafeForInitializingCategory))
        return true;
    if (FAILED(Control->QueryInterface(IID_IObjectSafety, (void **)&Safety)) || !Safety)
        return false;
    Safe = SUCCEEDED(Safety->SetInterfaceSafetyOptions(IID_IDispatch, INTERFACESAFE_FOR_UNTRUSTED_CALLER,
                                                       INTERFACESAFE_FOR_UNTRUSTED_CALLER)) &&
           SUCCEEDED(Safety->SetInterfaceSafetyOptions(IID_IPersistPropertyBag, INTERFACESAFE_FOR_UNTRUSTED_DATA,
                                                       INTERFACESAFE_FOR_UNTRUSTED_DATA));
    Safety->Release();
    return Safe;
}

class PropertyBag final : public IPropertyBag, public IPropertyBag2
{
public:
    explicit PropertyBag(const std::vector<PluginParam> &Params) : m_Params(Params) {}

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override
    {
        if (!Object)
            return E_POINTER;
        *Object = nullptr;
        if (IsEqualIID(Iid, IID_IUnknown) || IsEqualIID(Iid, IID_IPropertyBag))
            *Object = static_cast<IPropertyBag *>(this);
        else if (IsEqualIID(Iid, IID_IPropertyBag2))
            *Object = static_cast<IPropertyBag2 *>(this);
        else
            return E_NOINTERFACE;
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

    STDMETHODIMP Read(LPCOLESTR Name, VARIANT *Value, IErrorLog *) override
    {
        if (!Name || !Value)
            return E_POINTER;
        const PluginParam *Found = Find(Name);
        if (!Found)
            return E_INVALIDARG;
        return Convert(*Found, Value);
    }
    STDMETHODIMP Write(LPCOLESTR, VARIANT *) override { return E_NOTIMPL; }

    STDMETHODIMP Read(ULONG Count, PROPBAG2 *Properties, IErrorLog *, VARIANT *Values, HRESULT *Errors) override
    {
        HRESULT Status = S_OK;

        if (Count && (!Properties || !Values))
            return E_POINTER;
        for (ULONG Index = 0; Index < Count; Index++)
        {
            const PluginParam *Found = Properties[Index].pstrName ? Find(Properties[Index].pstrName) : nullptr;
            HRESULT Item;

            VariantInit(&Values[Index]);
            V_VT(&Values[Index]) = Properties[Index].vt;
            Item = Found ? Convert(*Found, &Values[Index]) : E_INVALIDARG;
            if (FAILED(Item))
                VariantInit(&Values[Index]);
            if (Errors)
                Errors[Index] = Item;
            if (FAILED(Item))
                Status = E_FAIL;
        }
        return Status;
    }
    STDMETHODIMP Write(ULONG, PROPBAG2 *, VARIANT *) override { return E_NOTIMPL; }
    STDMETHODIMP CountProperties(ULONG *Count) override
    {
        if (!Count)
            return E_POINTER;
        *Count = (ULONG)m_Params.size();
        return S_OK;
    }
    STDMETHODIMP GetPropertyInfo(ULONG First, ULONG Count, PROPBAG2 *Properties, ULONG *Fetched) override
    {
        ULONG Index;

        if (!Properties || !Fetched)
            return E_POINTER;
        *Fetched = 0;
        if (First >= m_Params.size())
            return E_INVALIDARG;
        for (Index = 0; Index < Count && First + Index < m_Params.size(); Index++)
        {
            const std::wstring &Name = m_Params[First + Index].Name;

            ZeroMemory(&Properties[Index], sizeof(Properties[Index]));
            Properties[Index].dwType = PROPBAG2_TYPE_DATA;
            Properties[Index].vt = VT_BSTR;
            Properties[Index].pstrName = (LPOLESTR)CoTaskMemAlloc((Name.size() + 1) * sizeof(WCHAR));
            if (!Properties[Index].pstrName)
                break;
            CopyMemory(Properties[Index].pstrName, Name.c_str(), (Name.size() + 1) * sizeof(WCHAR));
        }
        *Fetched = Index;
        return Index == Count || First + Index == m_Params.size() ? S_OK : E_OUTOFMEMORY;
    }
    STDMETHODIMP LoadObject(LPCOLESTR, DWORD, IUnknown *, IErrorLog *) override { return E_NOTIMPL; }

private:
    ~PropertyBag() = default;

    const PluginParam *Find(LPCOLESTR Name) const
    {
        for (const PluginParam &Param : m_Params)
        {
            if (!_wcsicmp(Param.Name.c_str(), Name))
                return &Param;
        }
        return nullptr;
    }

    static HRESULT Convert(const PluginParam &Param, VARIANT *Value)
    {
        VARIANT Text, Converted;
        VARTYPE Type = V_VT(Value);
        HRESULT Status;

        V_VT(&Text) = VT_BSTR;
        V_BSTR(&Text) = SysAllocStringLen(Param.Value.c_str(), (UINT)Param.Value.size());
        if (!V_BSTR(&Text))
            return E_OUTOFMEMORY;
        if (Type == VT_EMPTY || Type == VT_BSTR)
        {
            *Value = Text;
            return S_OK;
        }
        VariantInit(&Converted);
        Status = VariantChangeType(&Converted, &Text, 0, Type);
        VariantClear(&Text);
        if (FAILED(Status))
            return DISP_E_TYPEMISMATCH;
        *Value = Converted;
        return S_OK;
    }

    LONG m_Refs = 1;
    std::vector<PluginParam> m_Params;
};

class UndoManager final : public IOleUndoManager
{
public:
    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override
    {
        if (!Object)
            return E_POINTER;
        *Object = nullptr;
        if (!IsEqualIID(Iid, IID_IUnknown) && !IsEqualIID(Iid, IID_IOleUndoManager))
            return E_NOINTERFACE;
        *Object = static_cast<IOleUndoManager *>(this);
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
    /* TODO: undo and redo units of hosted controls are not kept */
    STDMETHODIMP Open(IOleParentUndoUnit *) override { return E_NOTIMPL; }
    STDMETHODIMP Close(IOleParentUndoUnit *, BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP Add(IOleUndoUnit *) override { return E_NOTIMPL; }
    STDMETHODIMP GetOpenParentState(DWORD *) override { return E_NOTIMPL; }
    STDMETHODIMP DiscardFrom(IOleUndoUnit *) override { return E_NOTIMPL; }
    STDMETHODIMP UndoTo(IOleUndoUnit *) override { return E_NOTIMPL; }
    STDMETHODIMP RedoTo(IOleUndoUnit *) override { return E_NOTIMPL; }
    STDMETHODIMP EnumUndoable(IEnumOleUndoUnits **) override { return E_NOTIMPL; }
    STDMETHODIMP EnumRedoable(IEnumOleUndoUnits **) override { return E_NOTIMPL; }
    STDMETHODIMP GetLastUndoDescription(BSTR *) override { return E_NOTIMPL; }
    STDMETHODIMP GetLastRedoDescription(BSTR *) override { return E_NOTIMPL; }
    STDMETHODIMP Enable(BOOL) override { return E_NOTIMPL; }

private:
    ~UndoManager() = default;

    LONG m_Refs = 1;
};

class EventSink final : public IDispatch
{
public:
    explicit EventSink(REFIID Iid) : m_Iid(Iid) {}

    bool Add(DISPID Id, IDispatch *Handler)
    {
        try
        {
            Handler->AddRef();
            m_Handlers.emplace_back(Id, Handler);
        }
        catch (...)
        {
            Handler->Release();
            return false;
        }
        return true;
    }
    bool Empty() const { return m_Handlers.empty(); }
    REFIID Iid() const { return m_Iid; }

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override
    {
        if (!Object)
            return E_POINTER;
        *Object = nullptr;
        if (!IsEqualIID(Iid, IID_IUnknown) && !IsEqualIID(Iid, IID_IDispatch) && !IsEqualIID(Iid, m_Iid))
            return E_NOINTERFACE;
        *Object = static_cast<IDispatch *>(this);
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
    STDMETHODIMP GetTypeInfoCount(UINT *Count) override
    {
        if (!Count)
            return E_POINTER;
        *Count = 0;
        return S_OK;
    }
    STDMETHODIMP GetTypeInfo(UINT, LCID, ITypeInfo **Info) override
    {
        if (Info)
            *Info = nullptr;
        return DISP_E_BADINDEX;
    }
    STDMETHODIMP GetIDsOfNames(REFIID, LPOLESTR *, UINT, LCID, DISPID *) override { return DISP_E_UNKNOWNNAME; }
    STDMETHODIMP Invoke(DISPID Id, REFIID, LCID Lcid, WORD, DISPPARAMS *Params, VARIANT *Result, EXCEPINFO *Exception,
                        UINT *ArgError) override
    {
        DISPPARAMS NoArguments = {};

        if (Result)
            VariantInit(Result);
        for (const auto &Entry : m_Handlers)
        {
            if (Entry.first == Id)
                return Entry.second->Invoke(DISPID_VALUE, IID_NULL, Lcid, DISPATCH_METHOD, Params ? Params : &NoArguments,
                                            Result, Exception, ArgError);
        }
        return S_OK;
    }

private:
    ~EventSink()
    {
        for (auto &Entry : m_Handlers)
            Entry.second->Release();
    }

    LONG m_Refs = 1;
    IID m_Iid;
    std::vector<std::pair<DISPID, IDispatch *>> m_Handlers;
};

class ScriptAccess final : public IDispatch
{
public:
    explicit ScriptAccess(PluginHost *Host) : m_Host(Host) { m_Host->AddRef(); }

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override
    {
        if (!Object)
            return E_POINTER;
        *Object = nullptr;
        if (!IsEqualIID(Iid, IID_IUnknown) && !IsEqualIID(Iid, IID_IDispatch))
            return E_NOINTERFACE;
        *Object = static_cast<IDispatch *>(this);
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
    STDMETHODIMP GetTypeInfoCount(UINT *Count) override
    {
        if (!Count)
            return E_POINTER;
        *Count = 0;
        return S_OK;
    }
    STDMETHODIMP GetTypeInfo(UINT, LCID, ITypeInfo **Info) override
    {
        if (Info)
            *Info = nullptr;
        return DISP_E_BADINDEX;
    }
    STDMETHODIMP GetIDsOfNames(REFIID, LPOLESTR *Names, UINT Count, LCID, DISPID *Ids) override
    {
        if (!Names || !Ids)
            return E_POINTER;
        if (Count != 1)
            return E_INVALIDARG;
        return m_Host->ControlIdOfName(Names[0], Ids);
    }
    STDMETHODIMP Invoke(DISPID Id, REFIID, LCID Lcid, WORD Flags, DISPPARAMS *Params, VARIANT *Result,
                        EXCEPINFO *Exception, UINT *) override
    {
        return m_Host->InvokeControl(Id, Lcid, Flags, Params, Result, Exception);
    }

private:
    ~ScriptAccess() { m_Host->Release(); }

    LONG m_Refs = 1;
    PluginHost *m_Host;
};

HRESULT
PluginHost::Create(PluginOwner *Owner, REFCLSID Clsid, const std::vector<PluginParam> &Params, bool Load,
                   bool Attached, const SIZE *Pixels, PluginHost **Created)
{
    PluginHost *Host;
    IUnknown *Control = nullptr;
    HRESULT Status;

    assert(Owner && Created);
    *Created = nullptr;
    Status = CoCreateInstance(Clsid, nullptr, CLSCTX_INPROC_SERVER | CLSCTX_LOCAL_SERVER, IID_IUnknown,
                              (void **)&Control);
    if (FAILED(Status))
        return Status;
    if (!MarkedSafe(Control, Clsid))
    {
        Control->Release();
        return E_ACCESSDENIED;
    }
    Host = new (std::nothrow) PluginHost(Owner, Control);
    Control->Release();
    if (!Host)
        return E_OUTOFMEMORY;
    Status = Host->Initialize(Params, Load, Attached, Pixels);
    if (FAILED(Status))
    {
        Host->Detach();
        Host->Release();
        return Status;
    }
    *Created = Host;
    return S_OK;
}

PluginHost::PluginHost(PluginOwner *Owner, IUnknown *Control) : m_Owner(Owner), m_Control(Control)
{
    m_Control->AddRef();
    if (FAILED(m_Control->QueryInterface(IID_IDispatch, (void **)&m_Dispatch)))
        m_Dispatch = nullptr;
    if (FAILED(m_Control->QueryInterface(IID_IOleObject, (void **)&m_OleObject)))
        m_OleObject = nullptr;
}

PluginHost::~PluginHost()
{
    assert(!m_Control && !m_Dispatch && !m_OleObject && !m_InPlaceObject && !m_Sink);
}

HRESULT
PluginHost::Initialize(const std::vector<PluginParam> &Params, bool Load, bool Attached, const SIZE *Pixels)
{
    IOleControl *Control = nullptr;
    IQuickActivate *Quick = nullptr;
    IPersistPropertyBag *Persist = nullptr;
    HRESULT Status;

    assert(m_Control);
    if (SUCCEEDED(m_Control->QueryInterface(IID_IOleControl, (void **)&Control)) && Control)
        Control->FreezeEvents(TRUE);
    if (SUCCEEDED(m_Control->QueryInterface(IID_IQuickActivate, (void **)&Quick)) && Quick)
    {
        QACONTAINER Container = {};
        QACONTROL Result = {};
        UndoManager *Undo = new (std::nothrow) UndoManager();
        IFont *Font = nullptr;

        Container.cbSize = sizeof(Container);
        Container.pClientSite = static_cast<IOleClientSite *>(this);
        Container.pAdviseSink = static_cast<IAdviseSinkEx *>(this);
        Container.pPropertyNotifySink = static_cast<IPropertyNotifySink *>(this);
        Container.dwAmbientFlags = QACONTAINER_SUPPORTSMNEMONICS | QACONTAINER_MESSAGEREFLECT | QACONTAINER_USERMODE;
        Container.colorFore = 0;
        Container.colorBack = GetSysColor(COLOR_WINDOW);
        if (Attached)
        {
            FONTDESC Description = { sizeof(Description), const_cast<LPOLESTR>(L"Times New Roman"), { { 120000, 0 } },
                                     FW_NORMAL, DEFAULT_CHARSET, FALSE, FALSE, FALSE };

            if (FAILED(OleCreateFontIndirect(&Description, IID_IFont, (void **)&Font)))
                Font = nullptr;
        }
        Container.pFont = Font;
        Container.pUndoMgr = Undo;
        Result.cbSize = sizeof(Result);
        Status = Quick->QuickActivate(&Container, &Result);
        if (Font)
            Font->Release();
        if (Undo)
            Undo->Release();
        Quick->Release();
        if (FAILED(Status))
        {
            if (Control)
                Control->Release();
            return Status;
        }
        m_MiscStatus = Result.dwMiscStatus;
        m_SiteSet = true;
    }
    else if (m_OleObject)
    {
        IViewObjectEx *View = nullptr;

        if (FAILED(m_OleObject->GetMiscStatus(DVASPECT_CONTENT, &m_MiscStatus)))
            m_MiscStatus = 0;
        if (m_MiscStatus & OLEMISC_SETCLIENTSITEFIRST)
        {
            m_OleObject->SetClientSite(static_cast<IOleClientSite *>(this));
            m_SiteSet = true;
        }
        if (SUCCEEDED(m_Control->QueryInterface(IID_IViewObjectEx, (void **)&View)) && View)
        {
            DWORD ViewStatus;

            View->SetAdvise(DVASPECT_CONTENT, 0, static_cast<IAdviseSinkEx *>(this));
            View->GetViewStatus(&ViewStatus);
            View->Release();
        }
    }
    if (Control)
    {
        Control->FreezeEvents(FALSE);
        Control->Release();
    }
    if (SUCCEEDED(m_Control->QueryInterface(IID_IPersistPropertyBag, (void **)&Persist)) && Persist)
    {
        if (Load)
        {
            PropertyBag *Bag = new (std::nothrow) PropertyBag(Params);

            if (Bag)
            {
                Persist->Load(static_cast<IPropertyBag *>(Bag), nullptr);
                Bag->Release();
            }
        }
        else
        {
            Persist->InitNew();
        }
        Persist->Release();
    }
    if (m_OleObject && !m_SiteSet)
    {
        m_OleObject->SetClientSite(static_cast<IOleClientSite *>(this));
        m_SiteSet = true;
    }
    UpdateReadyState();
    if (m_OleObject && Attached && Pixels)
        SetSize(*Pixels);
    return S_OK;
}

void
PluginHost::UpdateReadyState()
{
    DISPPARAMS NoArguments = {};
    VARIANT Value;
    UINT ArgError = 0;

    if (!m_Dispatch)
        return;
    VariantInit(&Value);
    if (SUCCEEDED(m_Dispatch->Invoke(DISPID_READYSTATE, IID_NULL, 0, DISPATCH_PROPERTYGET, &NoArguments, &Value,
                                     nullptr, &ArgError)) &&
        SUCCEEDED(VariantChangeType(&Value, &Value, 0, VT_I4)))
    {
        m_ReadyState = (READYSTATE)V_I4(&Value);
    }
    VariantClear(&Value);
}

void
PluginHost::SetSize(SIZE Pixels)
{
    SIZEL Extent, Current;
    HDC Screen = GetDC(nullptr);
    int DpiX = Screen ? GetDeviceCaps(Screen, LOGPIXELSX) : 96;
    int DpiY = Screen ? GetDeviceCaps(Screen, LOGPIXELSY) : 96;

    if (Screen)
        ReleaseDC(nullptr, Screen);
    assert(m_OleObject);
    Extent.cx = MulDiv(Pixels.cx, 2540, DpiX ? DpiX : 96);
    Extent.cy = MulDiv(Pixels.cy, 2540, DpiY ? DpiY : 96);
    m_OleObject->SetExtent(DVASPECT_CONTENT, &Extent);
    m_OleObject->GetExtent(DVASPECT_CONTENT, &Current);
}

HRESULT
PluginHost::Activate(const RECT &Rect)
{
    HWND Parent;
    HRESULT Status;

    if (!m_OleObject || m_Detached)
        return S_FALSE;
    m_Rect = Rect;
    if (m_InPlaceActive)
    {
        Move(Rect);
        return S_OK;
    }
    Parent = m_Owner->PluginParent();
    if (!Parent)
        return S_FALSE;
    AddRef();
    Status = m_OleObject->DoVerb(OLEIVERB_INPLACEACTIVATE, nullptr, static_cast<IOleClientSite *>(this), 0, Parent,
                                 &m_Rect);
    if (SUCCEEDED(Status))
        Move(m_Rect);
    Release();
    return Status;
}

void
PluginHost::Move(const RECT &Rect)
{
    HWND Window = nullptr;

    m_Rect = Rect;
    if (!m_InPlaceObject)
        return;
    m_InPlaceObject->GetWindow(&Window);
    m_InPlaceObject->SetObjectRects(&m_Rect, &m_Rect);
}

void
PluginHost::AmbientChanged()
{
    IOleControl *Control = nullptr;

    if (m_Detached || FAILED(m_Control->QueryInterface(IID_IOleControl, (void **)&Control)) || !Control)
        return;
    Control->OnAmbientPropertyChange(DISPID_UNKNOWN);
    Control->Release();
}

HRESULT
PluginHost::BindEvents(const std::vector<PluginEvent> &Events)
{
    IProvideClassInfo *Provide = nullptr;
    ITypeInfo *Class = nullptr, *Source = nullptr;
    TYPEATTR *Attributes = nullptr;
    IConnectionPointContainer *Container = nullptr;
    IConnectionPoint *Point = nullptr;
    EventSink *Sink = nullptr;
    IID SourceIid = IID_NULL;
    HRESULT Status;

    if (Events.empty() || m_Sink || m_Detached)
        return S_FALSE;
    Status = m_Control->QueryInterface(IID_IProvideClassInfo, (void **)&Provide);
    if (FAILED(Status))
        return Status;
    Status = Provide->GetClassInfo(&Class);
    Provide->Release();
    if (FAILED(Status) || !Class)
        return FAILED(Status) ? Status : E_FAIL;
    Status = Class->GetTypeAttr(&Attributes);
    if (SUCCEEDED(Status))
    {
        for (UINT Index = 0; Index < Attributes->cImplTypes && !Source; Index++)
        {
            INT Flags = 0;
            HREFTYPE Reference;

            if (FAILED(Class->GetImplTypeFlags(Index, &Flags)) ||
                (Flags & (IMPLTYPEFLAG_FDEFAULT | IMPLTYPEFLAG_FSOURCE)) != (IMPLTYPEFLAG_FDEFAULT | IMPLTYPEFLAG_FSOURCE))
            {
                continue;
            }
            if (SUCCEEDED(Class->GetRefTypeOfImplType(Index, &Reference)) &&
                FAILED(Class->GetRefTypeInfo(Reference, &Source)))
            {
                Source = nullptr;
            }
        }
        Class->ReleaseTypeAttr(Attributes);
    }
    Class->Release();
    if (!Source)
        return E_NOINTERFACE;
    if (SUCCEEDED(Source->GetTypeAttr(&Attributes)))
    {
        SourceIid = Attributes->guid;
        Source->ReleaseTypeAttr(Attributes);
    }
    Sink = new (std::nothrow) EventSink(SourceIid);
    if (!Sink)
    {
        Source->Release();
        return E_OUTOFMEMORY;
    }
    for (const PluginEvent &Event : Events)
    {
        std::wstring Name = Event.Name;
        LPOLESTR Names[1] = { &Name[0] };
        DISPID Id;

        if (Event.Handler && SUCCEEDED(Source->GetIDsOfNames(Names, 1, &Id)))
            Sink->Add(Id, Event.Handler);
    }
    Source->Release();
    AmbientChanged();
    if (Sink->Empty() || FAILED(m_Control->QueryInterface(IID_IConnectionPointContainer, (void **)&Container)))
    {
        Sink->Release();
        return S_FALSE;
    }
    Status = Container->FindConnectionPoint(SourceIid, &Point);
    Container->Release();
    if (SUCCEEDED(Status) && Point)
    {
        Status = Point->Advise(static_cast<IDispatch *>(Sink), &m_SinkCookie);
        Point->Release();
    }
    if (FAILED(Status))
    {
        Sink->Release();
        return Status;
    }
    m_Sink = Sink;
    return S_OK;
}

HRESULT
PluginHost::CheckScriptAccess()
{
    DISPPARAMS NoArguments = {};
    VARIANT Value;
    UINT ArgError = 0;

    if (!m_Dispatch)
        return E_NOINTERFACE;
    VariantInit(&Value);
    /* FIXME: the security context the control reports is not checked against the document's */
    m_Dispatch->Invoke(DISPID_SECURITYCTX, IID_NULL, 0, DISPATCH_PROPERTYGET, &NoArguments, &Value, nullptr, &ArgError);
    VariantClear(&Value);
    return S_OK;
}

HRESULT
PluginHost::ControlDispatch(IDispatch **Dispatch)
{
    HRESULT Status;

    if (!Dispatch)
        return E_POINTER;
    *Dispatch = nullptr;
    Status = CheckScriptAccess();
    if (FAILED(Status))
        return Status;
    *Dispatch = m_Dispatch;
    m_Dispatch->AddRef();
    return S_OK;
}

HRESULT
PluginHost::ScriptDispatch(IDispatch **Dispatch)
{
    if (!Dispatch)
        return E_POINTER;
    *Dispatch = nullptr;
    if (!m_Dispatch)
        return E_NOINTERFACE;
    *Dispatch = new (std::nothrow) ScriptAccess(this);
    return *Dispatch ? S_OK : E_OUTOFMEMORY;
}

HRESULT
PluginHost::ControlIdOfName(LPOLESTR Name, DISPID *Id)
{
    if (!m_Dispatch)
        return DISP_E_UNKNOWNNAME;
    return m_Dispatch->GetIDsOfNames(IID_NULL, &Name, 1, 0, Id);
}

HRESULT
PluginHost::InvokeControl(DISPID Id, LCID Lcid, WORD Flags, DISPPARAMS *Params, VARIANT *Result, EXCEPINFO *Exception)
{
    EXCEPINFO Local = {};
    DISPPARAMS NoArguments = {};

    if (!m_Dispatch)
        return DISP_E_MEMBERNOTFOUND;
    CheckScriptAccess();
    return m_Dispatch->Invoke(Id, IID_NULL, Lcid, Flags, Params ? Params : &NoArguments, Result,
                              Exception ? Exception : &Local, nullptr);
}

HRESULT
PluginHost::QueryControl(REFIID Iid, void **Object)
{
    if (!Object)
        return E_POINTER;
    *Object = nullptr;
    if (m_Detached)
        return E_NOINTERFACE;
    return m_Control->QueryInterface(Iid, Object);
}

void
PluginHost::Detach()
{
    if (m_Detached)
        return;
    m_Detached = true;
    AddRef();
    if (m_UIActive && m_InPlaceObject)
    {
        DISPPARAMS NoArguments = {};
        VARIANT Value;
        UINT ArgError = 0;

        m_InPlaceObject->UIDeactivate();
        if (m_Dispatch)
        {
            VariantInit(&Value);
            m_Dispatch->Invoke(DISPID_VALID, IID_NULL, 0, DISPATCH_PROPERTYGET, &NoArguments, &Value, nullptr,
                               &ArgError);
            VariantClear(&Value);
        }
    }
    if (m_InPlaceActive && m_InPlaceObject)
        m_InPlaceObject->InPlaceDeactivate();
    if (m_Sink)
    {
        IConnectionPointContainer *Container = nullptr;
        IConnectionPoint *Point = nullptr;

        if (SUCCEEDED(m_Control->QueryInterface(IID_IConnectionPointContainer, (void **)&Container)) && Container)
        {
            if (SUCCEEDED(Container->FindConnectionPoint(m_Sink->Iid(), &Point)) && Point)
            {
                Point->Unadvise(m_SinkCookie);
                Point->Release();
            }
            Container->Release();
        }
        m_Sink->Release();
        m_Sink = nullptr;
    }
    if (m_OleObject)
    {
        m_OleObject->Close(OLECLOSE_NOSAVE);
        if (m_SiteSet)
            m_OleObject->SetClientSite(nullptr);
        m_OleObject->Release();
        m_OleObject = nullptr;
    }
    if (m_InPlaceObject)
    {
        m_InPlaceObject->Release();
        m_InPlaceObject = nullptr;
    }
    if (m_Dispatch)
    {
        m_Dispatch->Release();
        m_Dispatch = nullptr;
    }
    m_Control->Release();
    m_Control = nullptr;
    m_Owner = nullptr;
    Release();
}

STDMETHODIMP
PluginHost::QueryInterface(REFIID Iid, void **Object)
{
    if (!Object)
        return E_POINTER;
    *Object = nullptr;
    if (IsEqualIID(Iid, IID_IUnknown) || IsEqualIID(Iid, IID_IOleClientSite))
        *Object = static_cast<IOleClientSite *>(this);
    else if (IsEqualIID(Iid, IID_IAdviseSink) || IsEqualIID(Iid, IID_IAdviseSinkEx))
        *Object = static_cast<IAdviseSinkEx *>(this);
    else if (IsEqualIID(Iid, IID_IPropertyNotifySink))
        *Object = static_cast<IPropertyNotifySink *>(this);
    else if (IsEqualIID(Iid, IID_IDispatch))
        *Object = static_cast<IDispatch *>(this);
    else if (IsEqualIID(Iid, IID_IOleWindow) || IsEqualIID(Iid, IID_IOleInPlaceSite) ||
             IsEqualIID(Iid, IID_IOleInPlaceSiteEx))
        *Object = static_cast<IOleInPlaceSiteEx *>(this);
    else if (IsEqualIID(Iid, IID_IOleControlSite))
        *Object = static_cast<IOleControlSite *>(this);
    else if (IsEqualIID(Iid, IID_IBindHost))
        *Object = static_cast<IBindHost *>(this);
    else if (IsEqualIID(Iid, IID_IServiceProvider))
        *Object = static_cast<IServiceProvider *>(this);
    else
        return E_NOINTERFACE;
    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG)
PluginHost::AddRef()
{
    return InterlockedIncrement(&m_Refs);
}

STDMETHODIMP_(ULONG)
PluginHost::Release()
{
    LONG Refs = InterlockedDecrement(&m_Refs);

    assert(Refs >= 0);
    if (!Refs)
        delete this;
    return Refs;
}

STDMETHODIMP
PluginHost::SaveObject()
{
    return E_NOTIMPL;
}

STDMETHODIMP
PluginHost::GetMoniker(DWORD, DWORD Which, IMoniker **Moniker)
{
    std::wstring Url;

    if (!Moniker)
        return E_POINTER;
    *Moniker = nullptr;
    if (Which != OLEWHICHMK_CONTAINER || !m_Owner)
        return E_NOTIMPL;
    Url = m_Owner->PluginBaseUrl();
    return CreateURLMonikerEx(nullptr, Url.c_str(), Moniker, URL_MK_UNIFORM);
}

STDMETHODIMP
PluginHost::GetContainer(IOleContainer **Container)
{
    if (!Container)
        return E_POINTER;
    *Container = nullptr;
    if (!m_Owner)
        return E_UNEXPECTED;
    return m_Owner->PluginContainer(Container);
}

STDMETHODIMP
PluginHost::ShowObject()
{
    return S_OK;
}

STDMETHODIMP
PluginHost::OnShowWindow(BOOL)
{
    return S_OK;
}

STDMETHODIMP
PluginHost::RequestNewObjectLayout()
{
    return E_NOTIMPL;
}

STDMETHODIMP_(void)
PluginHost::OnDataChange(FORMATETC *, STGMEDIUM *)
{
}

STDMETHODIMP_(void)
PluginHost::OnViewChange(DWORD, LONG)
{
    if (m_Owner && m_InPlaceActive && !m_ControlWindow)
        InvalidateRect(m_Owner->PluginParent(), &m_Rect, FALSE);
}

STDMETHODIMP_(void)
PluginHost::OnRename(IMoniker *)
{
}

STDMETHODIMP_(void)
PluginHost::OnSave()
{
}

STDMETHODIMP_(void)
PluginHost::OnClose()
{
}

STDMETHODIMP_(void)
PluginHost::OnViewStatusChange(DWORD)
{
}

STDMETHODIMP
PluginHost::OnChanged(DISPID Id)
{
    if (Id == DISPID_READYSTATE)
        UpdateReadyState();
    return S_OK;
}

STDMETHODIMP
PluginHost::OnRequestEdit(DISPID)
{
    return S_OK;
}

STDMETHODIMP
PluginHost::GetTypeInfoCount(UINT *Count)
{
    if (!Count)
        return E_POINTER;
    *Count = 0;
    return S_OK;
}

STDMETHODIMP
PluginHost::GetTypeInfo(UINT, LCID, ITypeInfo **Info)
{
    if (Info)
        *Info = nullptr;
    return DISP_E_BADINDEX;
}

STDMETHODIMP
PluginHost::GetIDsOfNames(REFIID, LPOLESTR *, UINT, LCID, DISPID *)
{
    return DISP_E_UNKNOWNNAME;
}

STDMETHODIMP
PluginHost::Invoke(DISPID Id, REFIID, LCID, WORD Flags, DISPPARAMS *, VARIANT *Result, EXCEPINFO *, UINT *)
{
    if (!(Flags & DISPATCH_PROPERTYGET) || !Result)
        return DISP_E_MEMBERNOTFOUND;
    VariantInit(Result);
    switch (Id)
    {
        case DISPID_AMBIENT_USERMODE:
        case DISPID_AMBIENT_MESSAGEREFLECT:
        case DISPID_AMBIENT_SUPPORTSMNEMONICS:
            V_VT(Result) = VT_BOOL;
            V_BOOL(Result) = VARIANT_TRUE;
            return S_OK;
        case DISPID_AMBIENT_UIDEAD:
        case DISPID_AMBIENT_SHOWGRABHANDLES:
        case DISPID_AMBIENT_SHOWHATCHING:
        case DISPID_AMBIENT_DISPLAYASDEFAULT:
            V_VT(Result) = VT_BOOL;
            V_BOOL(Result) = VARIANT_FALSE;
            return S_OK;
        case DISPID_AMBIENT_BACKCOLOR:
            V_VT(Result) = VT_I4;
            V_I4(Result) = (LONG)GetSysColor(COLOR_WINDOW);
            return S_OK;
        case DISPID_AMBIENT_FORECOLOR:
            V_VT(Result) = VT_I4;
            V_I4(Result) = (LONG)GetSysColor(COLOR_WINDOWTEXT);
            return S_OK;
        case DISPID_AMBIENT_LOCALEID:
            V_VT(Result) = VT_I4;
            V_I4(Result) = (LONG)GetUserDefaultLCID();
            return S_OK;
        default:
            return DISP_E_MEMBERNOTFOUND;
    }
}

STDMETHODIMP
PluginHost::GetWindow(HWND *Window)
{
    if (!Window)
        return E_POINTER;
    *Window = m_Owner ? m_Owner->PluginParent() : nullptr;
    return *Window ? S_OK : E_FAIL;
}

STDMETHODIMP
PluginHost::ContextSensitiveHelp(BOOL)
{
    return E_NOTIMPL;
}

STDMETHODIMP
PluginHost::CanInPlaceActivate()
{
    return m_Owner && m_Owner->PluginParent() ? S_OK : S_FALSE;
}

STDMETHODIMP
PluginHost::OnInPlaceActivate()
{
    BOOL NoRedraw = FALSE;

    return OnInPlaceActivateEx(&NoRedraw, 0);
}

STDMETHODIMP
PluginHost::OnUIActivate()
{
    m_UIActive = true;
    return S_OK;
}

STDMETHODIMP
PluginHost::GetWindowContext(IOleInPlaceFrame **Frame, IOleInPlaceUIWindow **Document, LPRECT Position, LPRECT Clip,
                             LPOLEINPLACEFRAMEINFO Info)
{
    if (!Frame || !Document || !Position || !Clip || !Info)
        return E_POINTER;
    *Frame = nullptr;
    *Document = nullptr;
    if (!m_Owner)
        return E_UNEXPECTED;
    m_Owner->PluginFrame(Frame, Document, Info);
    *Position = m_Rect;
    *Clip = m_Rect;
    return S_OK;
}

STDMETHODIMP
PluginHost::Scroll(SIZE)
{
    return E_NOTIMPL;
}

STDMETHODIMP
PluginHost::OnUIDeactivate(BOOL)
{
    m_UIActive = false;
    return S_OK;
}

STDMETHODIMP
PluginHost::OnInPlaceDeactivate()
{
    m_InPlaceActive = false;
    m_ControlWindow = nullptr;
    return S_OK;
}

STDMETHODIMP
PluginHost::DiscardUndoState()
{
    return E_NOTIMPL;
}

STDMETHODIMP
PluginHost::DeactivateAndUndo()
{
    return E_NOTIMPL;
}

STDMETHODIMP
PluginHost::OnPosRectChange(LPCRECT Rect)
{
    if (!Rect)
        return E_POINTER;
    Move(*Rect);
    return S_OK;
}

STDMETHODIMP
PluginHost::OnInPlaceActivateEx(BOOL *NoRedraw, DWORD)
{
    if (m_InPlaceActive)
        return S_OK;
    m_InPlaceActive = true;
    if (!m_InPlaceObject && FAILED(m_Control->QueryInterface(IID_IOleInPlaceObject, (void **)&m_InPlaceObject)))
        m_InPlaceObject = nullptr;
    if (m_InPlaceObject && FAILED(m_InPlaceObject->GetWindow(&m_ControlWindow)))
        m_ControlWindow = nullptr;
    if (NoRedraw)
        *NoRedraw = FALSE;
    return S_OK;
}

STDMETHODIMP
PluginHost::OnInPlaceDeactivateEx(BOOL)
{
    return OnInPlaceDeactivate();
}

STDMETHODIMP
PluginHost::RequestUIActivate()
{
    return S_OK;
}

STDMETHODIMP
PluginHost::OnControlInfoChanged()
{
    return S_OK;
}

STDMETHODIMP
PluginHost::LockInPlaceActive(BOOL)
{
    return S_OK;
}

STDMETHODIMP
PluginHost::GetExtendedControl(IDispatch **Dispatch)
{
    if (Dispatch)
        *Dispatch = nullptr;
    return E_NOTIMPL;
}

STDMETHODIMP
PluginHost::TransformCoords(POINTL *, POINTF *, DWORD)
{
    return E_NOTIMPL;
}

STDMETHODIMP
PluginHost::TranslateAccelerator(MSG *, DWORD)
{
    return S_FALSE;
}

STDMETHODIMP
PluginHost::OnFocus(BOOL)
{
    return S_OK;
}

STDMETHODIMP
PluginHost::ShowPropertyFrame()
{
    return E_NOTIMPL;
}

STDMETHODIMP
PluginHost::CreateMoniker(LPOLESTR Name, IBindCtx *, IMoniker **Moniker, DWORD)
{
    WCHAR Combined[INTERNET_MAX_URL_LENGTH];
    DWORD Length = 0;
    std::wstring Base;

    if (!Name || !Moniker)
        return E_POINTER;
    *Moniker = nullptr;
    if (!m_Owner)
        return E_UNEXPECTED;
    Base = m_Owner->PluginBaseUrl();
    if (FAILED(CoInternetCombineUrl(Base.c_str(), Name, 0, Combined, ARRAYSIZE(Combined), &Length, 0)))
        return CreateURLMonikerEx(nullptr, Name, Moniker, URL_MK_UNIFORM);
    return CreateURLMonikerEx(nullptr, Combined, Moniker, URL_MK_UNIFORM);
}

STDMETHODIMP
PluginHost::MonikerBindToStorage(IMoniker *Moniker, IBindCtx *Context, IBindStatusCallback *Callback, REFIID Iid,
                                 void **Object)
{
    IBindCtx *Created = nullptr;
    HRESULT Status;

    if (!Moniker || !Object)
        return E_POINTER;
    *Object = nullptr;
    if (!Context)
    {
        Status = CreateBindCtx(0, &Created);
        if (FAILED(Status))
            return Status;
        Context = Created;
    }
    if (Callback)
        RegisterBindStatusCallback(Context, Callback, nullptr, 0);
    Status = Moniker->BindToStorage(Context, nullptr, Iid, Object);
    if (Created)
        Created->Release();
    return Status;
}

STDMETHODIMP
PluginHost::MonikerBindToObject(IMoniker *Moniker, IBindCtx *Context, IBindStatusCallback *Callback, REFIID Iid,
                                void **Object)
{
    IBindCtx *Created = nullptr;
    HRESULT Status;

    if (!Moniker || !Object)
        return E_POINTER;
    *Object = nullptr;
    if (!Context)
    {
        Status = CreateBindCtx(0, &Created);
        if (FAILED(Status))
            return Status;
        Context = Created;
    }
    if (Callback)
        RegisterBindStatusCallback(Context, Callback, nullptr, 0);
    Status = Moniker->BindToObject(Context, nullptr, Iid, Object);
    if (Created)
        Created->Release();
    return Status;
}

STDMETHODIMP
PluginHost::QueryService(REFGUID Service, REFIID Iid, void **Object)
{
    if (!Object)
        return E_POINTER;
    *Object = nullptr;
    if (IsEqualGUID(Service, SID_SBindHost))
        return QueryInterface(Iid, Object);
    if (!m_Owner)
        return E_NOINTERFACE;
    return m_Owner->PluginService(Service, Iid, Object);
}

}
