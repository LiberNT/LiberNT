/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Script bridges of the mshtml dual interfaces
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "lntwebp.h"

#include <ole2.h>
#include <ocidl.h>
#include <mshtml.h>
#include <mshtmhst.h>
#include <activscp.h>
#include <dispex.h>
#include <string>
#include <vector>
#include <algorithm>
#include <cassert>
#include <new>
#include <type_traits>

#include "bridges.h"

namespace lntweb
{

#include "bridges.inc"

#define LNTWEB_BRIDGE_ENTRY(Name)                                                                                  \
    { #Name, &__uuidof(Name), [](BridgeOwner *Owner) -> BridgeBase * {                                             \
          return new (std::nothrow) Bridge##Name(Owner);                                                           \
      } },

static const BridgeEntry Bridges[] = { LNTWEB_BRIDGES(LNTWEB_BRIDGE_ENTRY) };

static void
BridgeTrace(const std::string &Text)
{
    OutputDebugStringA(("lntweb: " + Text + "\n").c_str());
}

ULONG
BridgeBase::ReleaseBridge(BridgeOwner *Owner)
{
    static SRWLOCK Lock = SRWLOCK_INIT;
    static BridgeBase *Released[64];
    static UINT Next;
    LONG Refs = InterlockedDecrement(&m_BridgeRefs);
    BridgeBase *Oldest;

    if (Refs)
        return Refs;
    m_BridgeRefs = 0x8000;
    AcquireSRWLockExclusive(&Lock);
    Oldest = Released[Next];
    Released[Next] = this;
    Next = (Next + 1) % ARRAYSIZE(Released);
    ReleaseSRWLockExclusive(&Lock);
    delete Oldest;
    Owner->BridgeRelease();
    return 0;
}

IUnknown *
NewBridge(const BridgeEntry *Entry, BridgeOwner *Owner)
{
    BridgeBase *Created = Entry->Create(Owner);

    if (!Created)
        return nullptr;
    Owner->BridgeAddRef();
    return Created->Unknown();
}

IUnknown *
QueryBridge(REFIID Iid, BridgeOwner *Owner, const std::vector<std::string> &Allowed)
{
    const BridgeEntry *Entry = FindBridge(Iid);

    if (!Entry || std::find(Allowed.begin(), Allowed.end(), Entry->Name) == Allowed.end())
        return nullptr;
    return NewBridge(Entry, Owner);
}

HRESULT
NewBridgeInvoke(const BridgeEntry *Entry, BridgeOwner *Owner, DISPID Id, WORD Flags, DISPPARAMS *Params, VARIANT *Result,
                EXCEPINFO *Exception, UINT *ArgError, IServiceProvider *Caller)
{
    IUnknown *Typed = NewBridge(Entry, Owner);
    HRESULT hr;

    if (!Typed)
        return E_OUTOFMEMORY;
    hr = BridgeInvoke(Typed, *Entry->Iid, Id, Flags, Params, Result, Exception, ArgError, Caller);
    Typed->Release();
    return hr;
}

const BridgeEntry *
FindBridge(REFIID Iid)
{
    for (const BridgeEntry &Entry : Bridges)
    {
        if (IsEqualIID(*Entry.Iid, Iid))
            return &Entry;
    }
    return nullptr;
}

const BridgeEntry *
FindBridge(const std::string &Name)
{
    for (const BridgeEntry &Entry : Bridges)
    {
        if (Name == Entry.Name)
            return &Entry;
    }
    return nullptr;
}

static ITypeLib *
MshtmlTypeLib()
{
    static ITypeLib *Library;
    ITypeLib *Loaded = nullptr, *Current = (ITypeLib *)ReadPointerAcquire((PVOID *)&Library);

    if (Current)
        return Current;
    if (FAILED(LoadRegTypeLib(LIBID_MSHTML, 4, 0, LOCALE_SYSTEM_DEFAULT, &Loaded)))
    {
        BridgeTrace("mshtml type library not registered");
        return nullptr;
    }
    Current = (ITypeLib *)InterlockedCompareExchangePointer((PVOID *)&Library, Loaded, nullptr);
    if (!Current)
        return Loaded;
    Loaded->Release();
    return Current;
}

static HRESULT
InterfaceTypeInfo(REFIID Iid, ITypeInfo **Info, bool Vtable)
{
    ITypeLib *Library = MshtmlTypeLib();
    ITypeInfo *Found = nullptr;
    ITypeInfo *Interface = nullptr;
    TYPEATTR *Attributes = nullptr;
    HREFTYPE Reference;
    HRESULT Status;

    *Info = nullptr;
    if (!Library)
        return TYPE_E_LIBNOTREGISTERED;
    Status = Library->GetTypeInfoOfGuid(Iid, &Found);
    if (FAILED(Status))
        return Status;
    if (Vtable && SUCCEEDED(Found->GetTypeAttr(&Attributes)))
    {
        bool Dual = Attributes->typekind == TKIND_DISPATCH && (Attributes->wTypeFlags & TYPEFLAG_FDUAL);
        Found->ReleaseTypeAttr(Attributes);
        if (Dual && SUCCEEDED(Found->GetRefTypeOfImplType((UINT)-1, &Reference)) &&
            SUCCEEDED(Found->GetRefTypeInfo(Reference, &Interface)))
        {
            Found->Release();
            Found = Interface;
        }
    }
    *Info = Found;
    return S_OK;
}

HRESULT
BridgeTypeInfo(REFIID Iid, UINT Index, ITypeInfo **Info)
{
    if (!Info)
        return E_INVALIDARG;
    *Info = nullptr;
    if (Index)
        return DISP_E_BADINDEX;
    return InterfaceTypeInfo(Iid, Info, false);
}

HRESULT
BridgeEventId(REFIID Events, const std::string &Type, DISPID *Id)
{
    ITypeInfo *Info = nullptr;
    std::wstring Name = L"on";
    LPOLESTR Names[1];
    HRESULT Status;

    assert(Id);
    for (char Character : Type)
        Name += (WCHAR)(unsigned char)Character;
    Names[0] = &Name[0];
    Status = InterfaceTypeInfo(Events, &Info, false);
    if (FAILED(Status))
        return Status;
    Status = Info->GetIDsOfNames(Names, 1, Id);
    Info->Release();
    return Status;
}

HRESULT
BridgeNamedTypeInfo(const std::wstring &Name, ITypeInfo **Info)
{
    ITypeLib *Library = MshtmlTypeLib();
    ITypeInfo *Found[8] = {};
    MEMBERID Members[8];
    USHORT Count = ARRAYSIZE(Found);
    std::wstring Buffer = Name;
    HRESULT Status;

    assert(Info);
    *Info = nullptr;
    if (!Library)
        return TYPE_E_LIBNOTREGISTERED;
    if (Name.empty())
        return TYPE_E_ELEMENTNOTFOUND;
    Status = Library->FindName(&Buffer[0], 0, Found, Members, &Count);
    if (FAILED(Status))
        return Status;
    for (USHORT Index = 0; Index < Count; Index++)
    {
        if (!*Info && Members[Index] == MEMBERID_NIL)
            *Info = Found[Index];
        else if (Found[Index])
            Found[Index]->Release();
    }
    return *Info ? S_OK : TYPE_E_ELEMENTNOTFOUND;
}

HRESULT
BridgeDispInterfaceName(REFIID Iid, std::wstring &Name)
{
    ITypeLib *Library = MshtmlTypeLib();
    ITypeInfo *Found = nullptr;
    TYPEATTR *Attributes = nullptr;
    BSTR Text = nullptr;
    bool Pure = false;
    HRESULT Status;

    Name.clear();
    if (!Library)
        return TYPE_E_LIBNOTREGISTERED;
    Status = Library->GetTypeInfoOfGuid(Iid, &Found);
    if (FAILED(Status))
        return Status;
    assert(Found);
    if (SUCCEEDED(Found->GetTypeAttr(&Attributes)))
    {
        Pure = Attributes->typekind == TKIND_DISPATCH && !(Attributes->wTypeFlags & TYPEFLAG_FDUAL);
        Found->ReleaseTypeAttr(Attributes);
    }
    if (Pure && SUCCEEDED(Found->GetDocumentation(MEMBERID_NIL, &Text, nullptr, nullptr, nullptr)) && Text)
        Name = Text;
    SysFreeString(Text);
    Found->Release();
    return Name.empty() ? E_NOINTERFACE : S_OK;
}

static HRESULT
CoClassOfDispatch(REFIID Dispatch, ITypeInfo **CoClass, IID *Source)
{
    ITypeLib *Library = MshtmlTypeLib();
    UINT Count;

    assert(CoClass && Source);
    *CoClass = nullptr;
    *Source = IID_NULL;
    if (!Library)
        return TYPE_E_LIBNOTREGISTERED;
    Count = Library->GetTypeInfoCount();
    for (UINT Index = 0; Index < Count && !*CoClass; Index++)
    {
        TYPEKIND Kind;
        ITypeInfo *Candidate = nullptr;
        TYPEATTR *Attributes = nullptr;
        bool Match = false;
        IID FoundSource = IID_NULL;

        if (FAILED(Library->GetTypeInfoType(Index, &Kind)) || Kind != TKIND_COCLASS ||
            FAILED(Library->GetTypeInfo(Index, &Candidate)))
            continue;
        if (SUCCEEDED(Candidate->GetTypeAttr(&Attributes)))
        {
            for (UINT Implemented = 0; Implemented < Attributes->cImplTypes; Implemented++)
            {
                INT Flags;
                HREFTYPE Reference;
                ITypeInfo *Interface = nullptr;
                TYPEATTR *InterfaceAttributes = nullptr;

                if (FAILED(Candidate->GetImplTypeFlags(Implemented, &Flags)) || !(Flags & IMPLTYPEFLAG_FDEFAULT) ||
                    FAILED(Candidate->GetRefTypeOfImplType(Implemented, &Reference)) ||
                    FAILED(Candidate->GetRefTypeInfo(Reference, &Interface)))
                    continue;
                if (SUCCEEDED(Interface->GetTypeAttr(&InterfaceAttributes)))
                {
                    if (Flags & IMPLTYPEFLAG_FSOURCE)
                        FoundSource = InterfaceAttributes->guid;
                    else if (IsEqualIID(InterfaceAttributes->guid, Dispatch))
                        Match = true;
                    Interface->ReleaseTypeAttr(InterfaceAttributes);
                }
                Interface->Release();
            }
            Candidate->ReleaseTypeAttr(Attributes);
        }
        if (Match)
        {
            *CoClass = Candidate;
            *Source = FoundSource;
        }
        else
        {
            Candidate->Release();
        }
    }
    return *CoClass ? S_OK : TYPE_E_ELEMENTNOTFOUND;
}

class ObjectClassInfo final : public IProvideMultipleClassInfo
{
public:
    ObjectClassInfo(IUnknown *Outer, ITypeInfo *CoClass, REFIID Primary, REFIID Source)
        : m_Outer(Outer), m_CoClass(CoClass), m_Primary(Primary), m_Source(Source)
    {
        assert(m_Outer && m_CoClass);
        m_Outer->AddRef();
        m_CoClass->AddRef();
    }

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override { return m_Outer->QueryInterface(Iid, Object); }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_Refs); }
    STDMETHODIMP_(ULONG) Release() override
    {
        LONG Refs = InterlockedDecrement(&m_Refs);

        assert(Refs >= 0);
        if (!Refs)
            delete this;
        return Refs;
    }

    STDMETHODIMP GetClassInfo(ITypeInfo **Info) override
    {
        if (!Info)
            return E_POINTER;
        *Info = m_CoClass;
        m_CoClass->AddRef();
        return S_OK;
    }
    STDMETHODIMP GetGUID(DWORD Kind, GUID *Guid) override
    {
        if (!Guid)
            return E_POINTER;
        if (Kind != GUIDKIND_DEFAULT_SOURCE_DISP_IID)
        {
            *Guid = GUID_NULL;
            return E_INVALIDARG;
        }
        *Guid = m_Source;
        return S_OK;
    }
    STDMETHODIMP GetMultiTypeInfoCount(ULONG *Count) override
    {
        if (!Count)
            return E_POINTER;
        *Count = 1;
        return S_OK;
    }
    STDMETHODIMP GetInfoOfIndex(ULONG Index, DWORD Flags, ITypeInfo **CoClass, DWORD *TypeFlags, ULONG *Reserved,
                                IID *Primary, IID *Source) override
    {
        if (Index)
            return E_INVALIDARG;
        if (Flags & MULTICLASSINFO_GETTYPEINFO)
        {
            if (!CoClass || !TypeFlags)
                return E_POINTER;
            *TypeFlags = 0;
            *CoClass = m_CoClass;
            m_CoClass->AddRef();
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
            *Primary = m_Primary;
        }
        if (Flags & MULTICLASSINFO_GETIIDSOURCE)
        {
            if (!Source)
                return E_POINTER;
            *Source = m_Source;
        }
        return S_OK;
    }

private:
    ~ObjectClassInfo()
    {
        assert(!m_Refs);
        m_CoClass->Release();
        m_Outer->Release();
    }

    LONG m_Refs = 1;
    IUnknown *m_Outer;
    ITypeInfo *m_CoClass;
    IID m_Primary;
    IID m_Source;
};

HRESULT
BridgeClassInfo(IUnknown *Outer, const std::wstring &DispName, REFIID Iid, void **Object)
{
    ITypeInfo *Dispatch = nullptr;
    ITypeInfo *CoClass = nullptr;
    TYPEATTR *Attributes = nullptr;
    ObjectClassInfo *Created;
    IID Primary = IID_NULL;
    IID Source = IID_NULL;
    HRESULT Status;

    assert(Outer);
    if (!Object)
        return E_POINTER;
    *Object = nullptr;
    if (!IsEqualIID(Iid, IID_IProvideClassInfo) && !IsEqualIID(Iid, IID_IProvideClassInfo2) &&
        !IsEqualIID(Iid, IID_IProvideMultipleClassInfo))
        return E_NOINTERFACE;
    if (FAILED(BridgeNamedTypeInfo(DispName, &Dispatch)))
        return E_NOINTERFACE;
    Status = Dispatch->GetTypeAttr(&Attributes);
    if (SUCCEEDED(Status))
    {
        Primary = Attributes->guid;
        Status = Attributes->typekind == TKIND_DISPATCH ? S_OK : E_NOINTERFACE;
        Dispatch->ReleaseTypeAttr(Attributes);
    }
    Dispatch->Release();
    if (FAILED(Status) || FAILED(CoClassOfDispatch(Primary, &CoClass, &Source)))
        return E_NOINTERFACE;
    Created = new (std::nothrow) ObjectClassInfo(Outer, CoClass, Primary, Source);
    CoClass->Release();
    if (!Created)
        return E_OUTOFMEMORY;
    *Object = static_cast<IProvideMultipleClassInfo *>(Created);
    return S_OK;
}

HRESULT
BridgeIds(REFIID Iid, LPOLESTR *Names, UINT Count, DISPID *Ids)
{
    ITypeInfo *Info;
    HRESULT Status;

    if (!Names || !Ids)
        return E_INVALIDARG;
    if (!Count)
        return S_OK;
    Status = InterfaceTypeInfo(Iid, &Info, false);
    if (FAILED(Status))
        return Status;
    Status = DispGetIDsOfNames(Info, Names, 1, Ids);
    Info->Release();
    return Status;
}

class MethodObject final : public IDispatchEx
{
public:
    MethodObject(IUnknown *Object, REFIID Iid, DISPID Id, BSTR Name) : m_Object(Object), m_Iid(Iid), m_Id(Id), m_Name(Name)
    {
        assert(m_Object && m_Name);
        m_Object->AddRef();
    }

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override
    {
        if (!Object)
            return E_POINTER;
        *Object = nullptr;
        if (!IsEqualIID(Iid, IID_IUnknown) && !IsEqualIID(Iid, IID_IDispatch) && !IsEqualIID(Iid, IID_IDispatchEx))
            return E_NOINTERFACE;
        *Object = static_cast<IDispatchEx *>(this);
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
    STDMETHODIMP GetTypeInfo(UINT, LCID, ITypeInfo **) override { return DISP_E_BADINDEX; }
    STDMETHODIMP GetIDsOfNames(REFIID, LPOLESTR *, UINT, LCID, DISPID *) override { return DISP_E_UNKNOWNNAME; }
    STDMETHODIMP Invoke(DISPID Id, REFIID, LCID Lcid, WORD Flags, DISPPARAMS *Params, VARIANT *Result,
                        EXCEPINFO *Exception, UINT *) override
    {
        return InvokeEx(Id, Lcid, Flags, Params, Result, Exception, nullptr);
    }
    STDMETHODIMP GetDispID(BSTR, DWORD, DISPID *) override { return DISP_E_UNKNOWNNAME; }
    STDMETHODIMP InvokeEx(DISPID Id, LCID, WORD Flags, DISPPARAMS *Params, VARIANT *Result, EXCEPINFO *Exception,
                          IServiceProvider *Caller) override
    {
        if (Id != DISPID_VALUE)
            return DISP_E_MEMBERNOTFOUND;
        if ((Flags & DISPATCH_METHOD) &&
            (Flags != (DISPATCH_METHOD | DISPATCH_PROPERTYGET) || Caller || (Params && Params->cArgs)))
        {
            DISPPARAMS Positional = {};

            if (Params)
            {
                if (Params->cNamedArgs > Params->cArgs || (Params->cArgs && !Params->rgvarg))
                    return E_INVALIDARG;
                Positional.cArgs = Params->cArgs - Params->cNamedArgs;
                Positional.rgvarg = Positional.cArgs ? Params->rgvarg + Params->cNamedArgs : nullptr;
            }
            return BridgeInvoke(m_Object, m_Iid, m_Id, DISPATCH_METHOD, &Positional, Result, Exception, nullptr);
        }
        if (!(Flags & DISPATCH_PROPERTYGET))
            return E_NOTIMPL;
        if (Caller)
            CheckCaller(Caller);
        else if (!StandardsObject())
            return E_ACCESSDENIED;
        if (!Result)
            return S_OK;
        std::wstring Text = L"\nfunction " + std::wstring(m_Name) + L"() {\n    [native code]\n}\n";
        V_VT(Result) = VT_BSTR;
        V_BSTR(Result) = SysAllocString(Text.c_str());
        return V_BSTR(Result) ? S_OK : E_OUTOFMEMORY;
    }
    STDMETHODIMP DeleteMemberByName(BSTR, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP DeleteMemberByDispID(DISPID) override { return E_NOTIMPL; }
    STDMETHODIMP GetMemberProperties(DISPID, DWORD, DWORD *) override { return E_NOTIMPL; }
    STDMETHODIMP GetMemberName(DISPID, BSTR *) override { return E_NOTIMPL; }
    STDMETHODIMP GetNextDispID(DWORD, DISPID, DISPID *) override { return S_FALSE; }
    STDMETHODIMP GetNameSpaceParent(IUnknown **Parent) override
    {
        if (!Parent)
            return E_POINTER;
        *Parent = nullptr;
        return E_NOTIMPL;
    }

private:
    ~MethodObject()
    {
        m_Object->Release();
        SysFreeString(m_Name);
    }

    bool StandardsObject() const
    {
        IHTMLDocument6 *Document = nullptr;
        VARIANT Mode;
        bool Standards = false;

        if (FAILED(m_Object->QueryInterface(IID_IHTMLDocument6, (void **)&Document)))
        {
            IHTMLDOMNode2 *Node = nullptr;
            IHTMLWindow2 *Window = nullptr;
            IDispatch *Owner = nullptr;
            IHTMLDocument2 *Page = nullptr;

            if (SUCCEEDED(m_Object->QueryInterface(IID_IHTMLDOMNode2, (void **)&Node)))
            {
                Node->get_ownerDocument(&Owner);
                Node->Release();
            }
            else if (SUCCEEDED(m_Object->QueryInterface(IID_IHTMLWindow2, (void **)&Window)))
            {
                if (SUCCEEDED(Window->get_document(&Page)))
                    Owner = Page;
                Window->Release();
            }
            if (!Owner)
                return false;
            if (FAILED(Owner->QueryInterface(IID_IHTMLDocument6, (void **)&Document)))
                Document = nullptr;
            Owner->Release();
        }
        if (!Document)
            return false;
        VariantInit(&Mode);
        if (SUCCEEDED(Document->get_documentMode(&Mode)) && SUCCEEDED(VariantChangeType(&Mode, &Mode, 0, VT_R8)))
            Standards = V_R8(&Mode) >= 9;
        VariantClear(&Mode);
        Document->Release();
        return Standards;
    }

    static void CheckCaller(IServiceProvider *Caller)
    {
        IOleCommandTarget *Target = nullptr;
        IServiceProvider *Next = nullptr;

        if (SUCCEEDED(Caller->QueryService(IID_IActiveScriptSite, IID_IOleCommandTarget, (void **)&Target)) && Target)
        {
            VARIANT Window;

            VariantInit(&Window);
            Target->Exec(&CGID_ScriptSite, CMDID_SCRIPTSITE_SECURITY_WINDOW, 0, nullptr, &Window);
            VariantClear(&Window);
            Target->Release();
        }
        if (SUCCEEDED(Caller->QueryService(SID_GetCaller, IID_IServiceProvider, (void **)&Next)) && Next)
            Next->Release();
    }

    LONG m_Refs = 1;
    IUnknown *m_Object;
    IID m_Iid;
    DISPID m_Id;
    BSTR m_Name;
};

static bool
MethodName(ITypeInfo *Info, DISPID Id, BSTR *Name)
{
    TYPEATTR *Attributes = nullptr;
    bool Found = false;

    *Name = nullptr;
    if (FAILED(Info->GetTypeAttr(&Attributes)) || !Attributes)
        return false;
    for (UINT Index = 0; Index < Attributes->cFuncs && !Found; Index++)
    {
        FUNCDESC *Function = nullptr;

        if (FAILED(Info->GetFuncDesc(Index, &Function)) || !Function)
            continue;
        if (Function->memid == Id && Function->invkind == INVOKE_FUNC)
            Found = true;
        if (Function->memid == Id && Function->invkind != INVOKE_FUNC)
        {
            Info->ReleaseFuncDesc(Function);
            Info->ReleaseTypeAttr(Attributes);
            return false;
        }
        Info->ReleaseFuncDesc(Function);
    }
    Info->ReleaseTypeAttr(Attributes);
    if (Found && FAILED(Info->GetDocumentation(Id, Name, nullptr, nullptr, nullptr)))
        Found = false;
    return Found && *Name;
}

bool
BridgeMethodName(REFIID Iid, DISPID Id, BSTR *Name)
{
    ITypeInfo *Info = nullptr;
    bool Found;

    *Name = nullptr;
    if (FAILED(InterfaceTypeInfo(Iid, &Info, true)) || !Info)
        return false;
    Found = MethodName(Info, Id, Name);
    Info->Release();
    return Found;
}

bool
BridgeHasMember(REFIID Iid, DISPID Id)
{
    ITypeInfo *Info = nullptr;
    TYPEATTR *Attributes = nullptr;
    bool Found = false;

    if (FAILED(InterfaceTypeInfo(Iid, &Info, true)))
        return false;
    assert(Info);
    if (SUCCEEDED(Info->GetTypeAttr(&Attributes)) && Attributes)
    {
        for (UINT Index = 0; Index < Attributes->cFuncs && !Found; Index++)
        {
            FUNCDESC *Function = nullptr;

            if (FAILED(Info->GetFuncDesc(Index, &Function)) || !Function)
                continue;
            Found = Function->memid == Id && !(Function->wFuncFlags & FUNCFLAG_FRESTRICTED);
            Info->ReleaseFuncDesc(Function);
        }
        Info->ReleaseTypeAttr(Attributes);
    }
    Info->Release();
    return Found;
}

static bool
InputParameter(const ELEMDESC &Element)
{
    USHORT Flags = Element.paramdesc.wParamFlags;

    if (Flags & PARAMFLAG_FRETVAL)
        return false;
    return !(Flags & PARAMFLAG_FOUT) || (Flags & PARAMFLAG_FIN);
}

static bool
ConvertibleType(VARTYPE Type)
{
    switch (Type)
    {
        case VT_I1:
        case VT_I2:
        case VT_I4:
        case VT_I8:
        case VT_UI1:
        case VT_UI2:
        case VT_UI4:
        case VT_UI8:
        case VT_INT:
        case VT_UINT:
        case VT_R4:
        case VT_R8:
        case VT_CY:
        case VT_DATE:
        case VT_BSTR:
        case VT_BOOL:
        case VT_DISPATCH:
        case VT_UNKNOWN:
            return true;
        default:
            return false;
    }
}

static int
FunctionRank(INVOKEKIND Kind, WORD Flags)
{
    switch (Kind)
    {
        case INVOKE_FUNC:
            return (Flags & DISPATCH_METHOD) ? 2 : 0;
        case INVOKE_PROPERTYGET:
            return (Flags & DISPATCH_PROPERTYGET) ? 2 : 0;
        case INVOKE_PROPERTYPUT:
            return (Flags & DISPATCH_PROPERTYPUT) ? 2 : (Flags & DISPATCH_PROPERTYPUTREF) ? 1 : 0;
        case INVOKE_PROPERTYPUTREF:
            return (Flags & DISPATCH_PROPERTYPUTREF) ? 2 : 0;
        default:
            return 0;
    }
}

static FUNCDESC *
SelectFunction(ITypeInfo *Info, DISPID Id, WORD Flags, bool *MethodOnly)
{
    TYPEATTR *Attributes = nullptr;
    FUNCDESC *Best = nullptr;
    bool Method = false, Property = false;
    int BestRank = 0;
    UINT Count;

    *MethodOnly = false;
    if (FAILED(Info->GetTypeAttr(&Attributes)) || !Attributes)
        return nullptr;
    Count = Attributes->cFuncs;
    Info->ReleaseTypeAttr(Attributes);
    for (UINT Index = 0; Index < Count; Index++)
    {
        FUNCDESC *Function = nullptr;
        int Rank;

        if (FAILED(Info->GetFuncDesc(Index, &Function)) || !Function)
            continue;
        if (Function->memid != Id)
        {
            Info->ReleaseFuncDesc(Function);
            continue;
        }
        if (Function->invkind == INVOKE_FUNC)
            Method = true;
        else
            Property = true;
        Rank = FunctionRank(Function->invkind, Flags);
        if (Rank > BestRank)
        {
            if (Best)
                Info->ReleaseFuncDesc(Best);
            Best = Function;
            BestRank = Rank;
        }
        else
        {
            Info->ReleaseFuncDesc(Function);
        }
    }
    *MethodOnly = Method && !Property;
    return Best;
}

static bool
NumericType(VARTYPE Type)
{
    switch (Type)
    {
        case VT_I1:
        case VT_I2:
        case VT_I4:
        case VT_I8:
        case VT_UI1:
        case VT_UI2:
        case VT_UI4:
        case VT_UI8:
        case VT_INT:
        case VT_UINT:
        case VT_R4:
        case VT_R8:
            return true;
        default:
            return false;
    }
}

class ArgumentConverter
{
public:
    explicit ArgumentConverter(IServiceProvider *Caller) : m_Caller(Caller) {}
    ~ArgumentConverter()
    {
        if (m_Converter)
            m_Converter->Release();
    }

    HRESULT Convert(VARIANT *Destination, VARIANT *Source, VARTYPE Type)
    {
        HRESULT Status;

        assert(Destination && Source);
        VariantInit(Destination);
        if (m_Caller && !m_Queried)
        {
            m_Queried = true;
            if (FAILED(m_Caller->QueryService(SID_VariantConversion, IID_IVariantChangeType, (void **)&m_Converter)))
                m_Converter = nullptr;
        }
        if (m_Converter)
        {
            Status = m_Converter->ChangeType(Destination, Source, LOCALE_NEUTRAL, Type);
            if (SUCCEEDED(Status) && V_VT(Destination) == Type)
                return S_OK;
            VariantClear(Destination);
        }
        if ((Type == VT_DISPATCH || Type == VT_UNKNOWN) && (V_VT(Source) == VT_NULL || V_VT(Source) == VT_EMPTY))
        {
            V_VT(Destination) = Type;
            V_UNKNOWN(Destination) = nullptr;
            return S_OK;
        }
        /* A null variant is the text "null" for a string and zero for a number; so is an empty text for a number */
        if (V_VT(Source) == VT_NULL && Type == VT_BSTR)
        {
            V_VT(Destination) = VT_BSTR;
            V_BSTR(Destination) = SysAllocString(L"null");
            return V_BSTR(Destination) ? S_OK : E_OUTOFMEMORY;
        }
        if ((V_VT(Source) == VT_NULL || (V_VT(Source) == VT_BSTR && V_BSTR(Source) && !*V_BSTR(Source))) &&
            NumericType(Type))
        {
            V_VT(Destination) = Type;
            return S_OK;
        }
        Status = VariantChangeType(Destination, Source, 0, Type);
        if (SUCCEEDED(Status))
            return S_OK;
        VariantInit(Destination);
        if (Type == VT_BOOL && V_VT(Source) == VT_BSTR)
        {
            V_VT(Destination) = VT_BOOL;
            V_BOOL(Destination) = SysStringLen(V_BSTR(Source)) ? VARIANT_TRUE : VARIANT_FALSE;
            return S_OK;
        }
        /* a number out of the member's range keeps its own error (dom.c put_tests: ol.start) */
        return Status == DISP_E_OVERFLOW ? Status : DISP_E_TYPEMISMATCH;
    }

private:
    IServiceProvider *m_Caller;
    IVariantChangeType *m_Converter = nullptr;
    bool m_Queried = false;
};

static HRESULT
InvokeGetter(void *Object, ITypeInfo *Info, FUNCDESC *Function, DISPPARAMS *Params, VARIANT *Result,
             EXCEPINFO *Exception, UINT *ArgError)
{
    VARTYPE Types[1] = { VT_BYREF | VT_VARIANT };
    VARIANTARG *Arguments[1];
    VARIANT Value, Pointer, Returned;
    const TYPEDESC *Type;
    HRESULT Status;

    assert(Function->invkind == INVOKE_PROPERTYGET);
    if (Function->cParams != 1 || !(Function->lprgelemdescParam[0].paramdesc.wParamFlags & PARAMFLAG_FRETVAL) ||
        Function->lprgelemdescParam[0].tdesc.vt != VT_PTR)
        return DispInvoke(Object, Info, Function->memid, DISPATCH_PROPERTYGET, Params, Result, Exception, ArgError);
    Type = Function->lprgelemdescParam[0].tdesc.lptdesc;
    if (!Type || (Type->vt != VT_VARIANT && Type->vt != VT_BSTR))
        return DispInvoke(Object, Info, Function->memid, DISPATCH_PROPERTYGET, Params, Result, Exception, ArgError);
    VariantInit(&Value);
    VariantInit(&Returned);
    V_VT(&Pointer) = VT_BYREF | VT_VARIANT;
    if (Type->vt == VT_VARIANT)
        V_VARIANTREF(&Pointer) = &Value;
    else
        V_BYREF(&Pointer) = &V_BSTR(&Value);
    Arguments[0] = &Pointer;
    Status = DispCallFunc(Object, Function->oVft, Function->callconv, VT_ERROR, 1, Types, Arguments, &Returned);
    if (SUCCEEDED(Status))
        Status = V_ERROR(&Returned);
    if (Type->vt == VT_BSTR && SUCCEEDED(Status))
        V_VT(&Value) = VT_BSTR;
    if (FAILED(Status) || !Result)
    {
        VariantClear(&Value);
        return Status;
    }
    *Result = Value;
    return S_OK;
}

static HRESULT
InvokeFunction(void *Object, ITypeInfo *Info, FUNCDESC *Function, DISPPARAMS *Params, VARIANT *Result,
               EXCEPINFO *Exception, UINT *ArgError, IServiceProvider *Caller)
{
    std::vector<UINT> Sources;
    std::vector<VARIANT> Arguments;
    std::vector<bool> Owned;
    ArgumentConverter Converter(Caller);
    DISPID PutId = DISPID_PROPERTYPUT;
    DISPPARAMS Forward = {};
    UINT Count = Params ? Params->cArgs : 0;
    UINT Named = Params ? Params->cNamedArgs : 0;
    UINT Inputs = 0;
    bool Put = Function->invkind == INVOKE_PROPERTYPUT || Function->invkind == INVOKE_PROPERTYPUTREF;
    WORD Kind = (WORD)Function->invkind;
    HRESULT Status = S_OK;

    if (Count && !Params->rgvarg)
        return E_INVALIDARG;
    if (Named && !Params->rgdispidNamedArgs)
        return E_INVALIDARG;
    if (Function->invkind == INVOKE_PROPERTYGET)
        return InvokeGetter(Object, Info, Function, Params, Result, Exception, ArgError);
    for (UINT Index = Count; Index > 0; Index--)
    {
        UINT Source = Index - 1;

        if (Source < Named && Params->rgdispidNamedArgs[Source] == DISPID_THIS)
            continue;
        Sources.push_back(Source);
    }
    for (SHORT Index = 0; Index < Function->cParams; Index++)
    {
        if (InputParameter(Function->lprgelemdescParam[Index]))
            Inputs++;
    }
    if (Function->cParamsOpt != -1 && Sources.size() > Inputs)
    {
        if (Put && !Sources.empty() && Inputs)
            Sources.erase(Sources.begin() + (Inputs - 1), Sources.end() - 1);
        else
            Sources.resize(Inputs);
    }
    Arguments.resize(Sources.size());
    Owned.resize(Sources.size(), false);
    for (size_t Position = 0, Parameter = 0; Position < Sources.size(); Position++)
    {
        VARIANT *Source = &Params->rgvarg[Sources[Position]];
        VARIANT *Value = V_VT(Source) == (VT_BYREF | VT_VARIANT) && V_VARIANTREF(Source) ? V_VARIANTREF(Source) : Source;
        VARTYPE Type = VT_EMPTY;

        while (Parameter < (size_t)Function->cParams && !InputParameter(Function->lprgelemdescParam[Parameter]))
            Parameter++;
        if (Put && Position + 1 == Sources.size())
        {
            for (SHORT Index = Function->cParams; Index > 0; Index--)
            {
                if (InputParameter(Function->lprgelemdescParam[Index - 1]))
                {
                    Type = Function->lprgelemdescParam[Index - 1].tdesc.vt;
                    break;
                }
            }
        }
        else if (Parameter < (size_t)Function->cParams && Function->cParamsOpt != -1)
        {
            Type = Function->lprgelemdescParam[Parameter].tdesc.vt;
        }
        Parameter++;
        Arguments[Position] = *Source;
        if (!ConvertibleType(Type) || V_VT(Value) == Type ||
            (V_VT(Value) == VT_ERROR && V_ERROR(Value) == DISP_E_PARAMNOTFOUND))
            continue;
        Status = Converter.Convert(&Arguments[Position], Value, Type);
        if (FAILED(Status))
        {
            if (ArgError)
                *ArgError = Sources[Position];
            break;
        }
        Owned[Position] = true;
    }
    if (SUCCEEDED(Status))
    {
        std::reverse(Arguments.begin(), Arguments.end());
        Forward.cArgs = (UINT)Arguments.size();
        Forward.rgvarg = Arguments.empty() ? nullptr : Arguments.data();
        if (Put && !Arguments.empty())
        {
            Forward.cNamedArgs = 1;
            Forward.rgdispidNamedArgs = &PutId;
        }
        Status = DispInvoke(Object, Info, Function->memid, Kind, &Forward, Result, Exception, ArgError);
        std::reverse(Arguments.begin(), Arguments.end());
    }
    for (size_t Position = 0; Position < Arguments.size(); Position++)
    {
        if (Owned[Position])
            VariantClear(&Arguments[Position]);
    }
    return Status;
}

HRESULT
BridgeInvoke(void *Object, REFIID Iid, DISPID Id, WORD Flags, DISPPARAMS *Params, VARIANT *Result,
             EXCEPINFO *Exception, UINT *ArgError, IServiceProvider *Caller)
{
    FUNCDESC *Function;
    ITypeInfo *Info;
    bool MethodOnly;
    HRESULT Status;
    BSTR Name;

    Status = InterfaceTypeInfo(Iid, &Info, true);
    if (FAILED(Status))
        return Status;
    if (Flags == DISPATCH_PROPERTYGET && Id != DISPID_VALUE && MethodName(Info, Id, &Name))
    {
        MethodObject *Method;

        Info->Release();
        if (!Result)
        {
            SysFreeString(Name);
            return S_OK;
        }
        Method = new (std::nothrow) MethodObject(static_cast<IUnknown *>(Object), Iid, Id, Name);
        if (!Method)
        {
            SysFreeString(Name);
            return E_OUTOFMEMORY;
        }
        V_VT(Result) = VT_DISPATCH;
        V_DISPATCH(Result) = static_cast<IDispatch *>(Method);
        return S_OK;
    }
    Function = SelectFunction(Info, Id, Flags, &MethodOnly);
    if (!Function)
    {
        Status = MethodOnly && (Flags & (DISPATCH_PROPERTYPUT | DISPATCH_PROPERTYPUTREF))
                     ? E_NOTIMPL
                     : DispInvoke(Object, Info, Id, Flags, Params, Result, Exception, ArgError);
        Info->Release();
        return Status;
    }
    Status = InvokeFunction(Object, Info, Function, Params, Result, Exception, ArgError, Caller);
    Info->ReleaseFuncDesc(Function);
    Info->Release();
    return Status;
}

HRESULT
BridgeUnsupported(const char *Interface, const char *Name)
{
    BridgeTrace(std::string("E_NOTIMPL ") + Interface + "::" + Name);
    return E_NOTIMPL;
}

HRESULT
BridgeOutType(HRESULT Status, VARIANT &Result, VARTYPE Type, VARIANT *Converted)
{
    VariantInit(Converted);
    if (FAILED(Status))
    {
        VariantClear(&Result);
        return Status;
    }
    if (V_VT(&Result) == VT_EMPTY || V_VT(&Result) == VT_NULL)
        return S_FALSE;
    if (V_VT(&Result) == Type)
    {
        *Converted = Result;
        VariantInit(&Result);
        return S_OK;
    }
    Status = VariantChangeType(Converted, &Result, 0, Type);
    VariantClear(&Result);
    return SUCCEEDED(Status) ? S_OK : S_FALSE;
}

HRESULT
BridgeOutObject(HRESULT Status, VARIANT &Result, REFIID Iid, void **Value)
{
    *Value = nullptr;
    if (FAILED(Status))
    {
        VariantClear(&Result);
        return Status;
    }
    if ((V_VT(&Result) == VT_DISPATCH || V_VT(&Result) == VT_UNKNOWN) && V_UNKNOWN(&Result))
    {
        Status = V_UNKNOWN(&Result)->QueryInterface(Iid, Value);
        VariantClear(&Result);
        return Status;
    }
    VariantClear(&Result);
    return Status;
}

}
