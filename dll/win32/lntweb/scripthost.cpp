/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Active Scripting engines for non-JavaScript script elements
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "lntwebp.h"
#include "scripthost.h"

#include <ole2.h>
#include <oleauto.h>
#include <docobj.h>
#include <servprov.h>
#include <dispex.h>
#include <objsafe.h>
#include <activscp.h>
#include <activdbg.h>
#include <mshtmhst.h>
#include <strsafe.h>
#include <cassert>
#include <algorithm>
#include <cwctype>
#include <new>

namespace lntweb
{

class ActiveScriptSite final : public IActiveScriptSite,
                         public IActiveScriptSiteInterruptPoll,
                         public IActiveScriptSiteWindow,
                         public IActiveScriptSiteUIControl,
                         public IActiveScriptSiteDebug,
                         public IServiceProvider,
                         public IOleCommandTarget
{
public:
    explicit ActiveScriptSite(ScriptHost *Host) : m_Host(Host)
    {
        assert(Host);
    }

    void Detach()
    {
        assert(m_Host);
        m_Host = nullptr;
    }
    SCRIPTSTATE State() const { return m_State; }
    void SetState(SCRIPTSTATE State) { m_State = State; }

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override
    {
        if (!Object)
            return E_POINTER;
        *Object = nullptr;
        if (IsEqualIID(Iid, IID_IUnknown) || IsEqualIID(Iid, IID_IActiveScriptSite))
            *Object = static_cast<IActiveScriptSite *>(this);
        else if (IsEqualIID(Iid, IID_IActiveScriptSiteInterruptPoll))
            *Object = static_cast<IActiveScriptSiteInterruptPoll *>(this);
        else if (IsEqualIID(Iid, IID_IActiveScriptSiteWindow))
            *Object = static_cast<IActiveScriptSiteWindow *>(this);
        else if (IsEqualIID(Iid, IID_IActiveScriptSiteUIControl))
            *Object = static_cast<IActiveScriptSiteUIControl *>(this);
        else if (IsEqualIID(Iid, IID_IActiveScriptSiteDebug))
            *Object = static_cast<IActiveScriptSiteDebug *>(this);
        else if (IsEqualIID(Iid, IID_IServiceProvider))
            *Object = static_cast<IServiceProvider *>(this);
        else if (IsEqualIID(Iid, IID_IOleCommandTarget))
            *Object = static_cast<IOleCommandTarget *>(this);
        else
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override
    {
        LONG Refs = InterlockedIncrement(&m_Refs);

        assert(Refs > 1);
        return Refs;
    }
    STDMETHODIMP_(ULONG) Release() override
    {
        LONG Refs = InterlockedDecrement(&m_Refs);

        assert(Refs >= 0);
        if (!Refs)
        {
            assert(!m_Host);
            delete this;
        }
        return Refs;
    }

    STDMETHODIMP GetLCID(LCID *Lcid) override
    {
        if (!Lcid)
            return E_POINTER;
        *Lcid = m_Host ? m_Host->m_Owner->ScriptLocale() : GetUserDefaultLCID();
        return S_OK;
    }
    STDMETHODIMP GetItemInfo(LPCOLESTR Name, DWORD Mask, IUnknown **Item, ITypeInfo **Info) override
    {
        IDispatch *Window = nullptr;
        HRESULT Result;

        if (Mask & ~(SCRIPTINFO_IUNKNOWN | SCRIPTINFO_ITYPEINFO))
            return E_INVALIDARG;
        if (((Mask & SCRIPTINFO_IUNKNOWN) && !Item) || ((Mask & SCRIPTINFO_ITYPEINFO) && !Info) || !Name)
            return E_POINTER;
        if (Mask & SCRIPTINFO_IUNKNOWN)
            *Item = nullptr;
        if (Mask & SCRIPTINFO_ITYPEINFO)
            *Info = nullptr;
        if (wcscmp(Name, L"window"))
            return TYPE_E_ELEMENTNOTFOUND;
        if (!m_Host)
            return E_UNEXPECTED;
        Result = m_Host->m_Owner->ScriptWindow(&Window);
        if (FAILED(Result))
            return Result;
        if (!Window)
            return E_FAIL;
        if (Mask & SCRIPTINFO_ITYPEINFO)
        {
            Result = Window->GetTypeInfo(0, m_Host->m_Owner->ScriptLocale(), Info);
            if (FAILED(Result))
            {
                assert(!*Info);
                Window->Release();
                return Result;
            }
        }
        if (Mask & SCRIPTINFO_IUNKNOWN)
            *Item = Window;
        else
            Window->Release();
        return S_OK;
    }
    STDMETHODIMP GetDocVersionString(BSTR *Version) override
    {
        if (Version)
            *Version = nullptr;
        return E_NOTIMPL;
    }
    STDMETHODIMP OnScriptTerminate(const VARIANT *, const EXCEPINFO *) override { return S_OK; }
    STDMETHODIMP OnStateChange(SCRIPTSTATE State) override
    {
        m_State = State;
        return S_OK;
    }
    STDMETHODIMP OnScriptError(IActiveScriptError *Error) override
    {
        EXCEPINFO Exception = {};
        DWORD Context = 0;
        ULONG Line = 0;
        LONG Column = 0;
        WCHAR Text[1024];

        if (!Error)
            return E_POINTER;
        if (SUCCEEDED(Error->GetExceptionInfo(&Exception)) && Exception.pfnDeferredFillIn)
            Exception.pfnDeferredFillIn(&Exception);
        Error->GetSourcePosition(&Context, &Line, &Column);
        if (SUCCEEDED(StringCchPrintfW(Text, ARRAYSIZE(Text), L"lntweb: script error %08lx at line %lu, column %ld: %s\n",
                                       Exception.scode, Line + 1, Column + 1,
                                       Exception.bstrDescription ? Exception.bstrDescription : L"")))
        {
            OutputDebugStringW(Text);
        }
        SysFreeString(Exception.bstrSource);
        SysFreeString(Exception.bstrDescription);
        SysFreeString(Exception.bstrHelpFile);
        return S_OK;
    }
    STDMETHODIMP OnEnterScript() override { return S_OK; }
    STDMETHODIMP OnLeaveScript() override { return S_OK; }

    STDMETHODIMP QueryContinue() override { return S_OK; }

    STDMETHODIMP GetWindow(HWND *Window) override
    {
        if (!Window)
            return E_POINTER;
        *Window = nullptr;
        if (!m_Host)
            return E_UNEXPECTED;
        *Window = m_Host->m_Owner->ScriptWindowHandle();
        return S_OK;
    }
    STDMETHODIMP EnableModeless(BOOL) override { return S_OK; }

    STDMETHODIMP GetUIBehavior(SCRIPTUICITEM, SCRIPTUICHANDLING *Handling) override
    {
        if (!Handling)
            return E_POINTER;
        *Handling = SCRIPTUICHANDLING_ALLOW;
        return S_OK;
    }

    STDMETHODIMP GetDocumentContextFromPosition(DWORD_PTR, ULONG, ULONG, IDebugDocumentContext **Context) override
    {
        if (Context)
            *Context = nullptr;
        return E_NOTIMPL;
    }
    STDMETHODIMP GetApplication(IDebugApplication **Application) override
    {
        if (Application)
            *Application = nullptr;
        return E_NOTIMPL;
    }
    STDMETHODIMP GetRootApplicationNode(IDebugApplicationNode **Node) override
    {
        if (Node)
            *Node = nullptr;
        return E_NOTIMPL;
    }
    STDMETHODIMP OnScriptErrorDebug(IActiveScriptErrorDebug *, BOOL *, BOOL *) override { return E_NOTIMPL; }

    STDMETHODIMP QueryService(REFGUID Service, REFIID Iid, void **Object) override
    {
        if (!Object)
            return E_POINTER;
        *Object = nullptr;
        if (!m_Host)
            return E_NOINTERFACE;
        if (IsEqualGUID(Service, IID_IActiveScriptSite))
            return m_Host->QueryFirstSite(Iid, Object);
        return m_Host->m_Owner->ScriptServices(Service, Iid, Object);
    }

    STDMETHODIMP QueryStatus(const GUID *Group, ULONG Count, OLECMD *Commands, OLECMDTEXT *) override
    {
        if (!Group || !IsEqualGUID(*Group, CGID_ScriptSite))
            return OLECMDERR_E_UNKNOWNGROUP;
        if (Count && !Commands)
            return E_POINTER;
        for (ULONG Index = 0; Index < Count; Index++)
        {
            Commands[Index].cmdf = Commands[Index].cmdID == CMDID_SCRIPTSITE_SECURITY_WINDOW ?
                                   OLECMDF_SUPPORTED | OLECMDF_ENABLED : 0;
        }
        return S_OK;
    }
    STDMETHODIMP Exec(const GUID *Group, DWORD Command, DWORD, VARIANT *, VARIANT *Out) override
    {
        IDispatch *Window = nullptr;
        HRESULT Result;

        if (!Group || !IsEqualGUID(*Group, CGID_ScriptSite))
            return OLECMDERR_E_UNKNOWNGROUP;
        if (Command != CMDID_SCRIPTSITE_SECURITY_WINDOW)
            return OLECMDERR_E_NOTSUPPORTED;
        if (!Out)
            return E_INVALIDARG;
        if (!m_Host)
            return E_UNEXPECTED;
        Result = m_Host->m_Owner->ScriptWindow(&Window);
        if (FAILED(Result))
            return Result;
        if (!Window)
            return E_FAIL;
        V_VT(Out) = VT_DISPATCH;
        V_DISPATCH(Out) = Window;
        return S_OK;
    }

private:
    ~ActiveScriptSite() = default;

    LONG m_Refs = 1;
    ScriptHost *m_Host;
    SCRIPTSTATE m_State = SCRIPTSTATE_UNINITIALIZED;
};

static void
SetScriptProperty(IActiveScript *Script, DWORD Property, VARIANT *Value)
{
    IActiveScriptProperty *Properties = nullptr;

    assert(Script && Value);
    if (FAILED(Script->QueryInterface(IID_IActiveScriptProperty, (void **)&Properties)) || !Properties)
        return;
    Properties->SetProperty(Property, nullptr, Value);
    Properties->Release();
}

static std::wstring
NormalizeLanguage(const std::wstring &Language)
{
    size_t First = 0, Last = Language.size();
    std::wstring Name;

    if (Language.find(L'/') != std::wstring::npos)
        Last = std::min(Last, Language.find(L';'));
    while (First < Last && iswspace(Language[First]))
        First++;
    while (Last > First && iswspace(Language[Last - 1]))
        Last--;
    Name = Language.substr(First, Last - First);
    for (auto &Character : Name)
        Character = towlower(Character);
    return Name;
}

ScriptHost::ScriptHost(ScriptHostOwner *Owner) : m_Owner(Owner)
{
    assert(Owner);
}

ScriptHost::~ScriptHost()
{
    Close();
    assert(m_Engines.empty());
}

bool
ScriptHost::IsJavaScript(const std::wstring &Language)
{
    static const wchar_t *const Names[] = {
        L"", L"javascript", L"jscript", L"ecmascript", L"livescript", L"javascript1.0", L"javascript1.1",
        L"javascript1.2", L"javascript1.3", L"javascript1.4", L"javascript1.5", L"module", L"text/javascript",
        L"text/ecmascript", L"text/jscript", L"text/livescript", L"text/x-javascript", L"text/x-ecmascript",
        L"text/javascript1.0", L"text/javascript1.1", L"text/javascript1.2", L"text/javascript1.3",
        L"text/javascript1.4", L"text/javascript1.5", L"application/javascript", L"application/ecmascript",
        L"application/x-javascript", L"application/x-ecmascript"
    };
    std::wstring Name = NormalizeLanguage(Language);

    for (const wchar_t *Candidate : Names)
    {
        if (Name == Candidate)
            return true;
    }
    return false;
}

HRESULT
ScriptHost::LanguageClsid(const std::wstring &Language, CLSID *Clsid)
{
    std::wstring Name = NormalizeLanguage(Language);

    assert(Clsid);
    if (Name.empty())
        return CO_E_CLASSSTRING;
    if (Name.find(L'/') != std::wstring::npos)
    {
        if (Name != L"text/vbscript")
            return CO_E_CLASSSTRING;
        Name = L"VBScript";
    }
    return CLSIDFromProgID(Name.c_str(), Clsid);
}

HRESULT
ScriptHost::ScriptDispatch(IActiveScript *Script, IDispatch **Dispatch)
{
    HRESULT Result;

    assert(Script && Dispatch);
    *Dispatch = nullptr;
    Result = Script->GetScriptDispatch(L"window", Dispatch);
    if (FAILED(Result))
    {
        *Dispatch = nullptr;
        return Result;
    }
    return *Dispatch ? S_OK : E_FAIL;
}

HRESULT
ScriptHost::GetEngine(const std::wstring &Language, std::shared_ptr<Engine> &Found)
{
    std::shared_ptr<Engine> Current;
    CLSID Clsid;
    HRESULT Result;

    Found.reset();
    Result = LanguageClsid(Language, &Clsid);
    if (FAILED(Result))
        return Result;
    for (const auto &Existing : m_Engines)
    {
        if (IsEqualCLSID(Existing->Clsid, Clsid))
        {
            Found = Existing;
            return S_OK;
        }
    }
    try
    {
        Current = std::make_shared<Engine>();
        m_Engines.push_back(Current);
    }
    catch (const std::bad_alloc &)
    {
        return E_OUTOFMEMORY;
    }
    Current->Clsid = Clsid;
    Current->Serial = m_NextSerial++;
    Result = InitializeEngine(Current);
    if (FAILED(Result))
    {
        WCHAR Text[160];

        if (SUCCEEDED(StringCchPrintfW(Text, ARRAYSIZE(Text), L"lntweb: script engine for %s failed: %08lx\n",
                                       Language.c_str(), Result)))
        {
            OutputDebugStringW(Text);
        }
        ReleaseEngine(*Current);
    }
    Found = Current;
    return S_OK;
}

HRESULT
ScriptHost::InitializeEngine(const std::shared_ptr<Engine> &Current)
{
    static const DWORD SafetyOptions =
        INTERFACESAFE_FOR_UNTRUSTED_DATA | INTERFACE_USES_DISPEX | INTERFACE_USES_SECURITY_MANAGER;
    IActiveScript *Script = nullptr;
    IObjectSafety *Safety = nullptr;
    DWORD Supported = 0, Enabled = 0;
    SCRIPTSTATE State;
    VARIANT Value;
    HRESULT Result;

    assert(Current && !Current->Script && !Current->Parse && !Current->Site);
    Current->Site = new (std::nothrow) ActiveScriptSite(this);
    if (!Current->Site)
        return E_OUTOFMEMORY;
    Result = CoCreateInstance(Current->Clsid, nullptr, CLSCTX_INPROC_SERVER, IID_IActiveScript, (void **)&Script);
    if (FAILED(Result))
        return Result;
    if (!Script)
        return E_NOINTERFACE;
    Current->Script = Script;
    Script->AddRef();

    Result = Script->QueryInterface(IID_IActiveScriptParse, (void **)&Current->Parse);
    if (SUCCEEDED(Result) && !Current->Parse)
        Result = E_NOINTERFACE;
    if (SUCCEEDED(Result))
        Result = Script->QueryInterface(IID_IObjectSafety, (void **)&Safety);
    if (SUCCEEDED(Result) && !Safety)
        Result = E_NOINTERFACE;
    if (SUCCEEDED(Result))
    {
        Result = Safety->GetInterfaceSafetyOptions(IID_IActiveScriptParse, &Supported, &Enabled);
        if (SUCCEEDED(Result))
            Result = Safety->SetInterfaceSafetyOptions(IID_IActiveScriptParse, SafetyOptions, SafetyOptions);
        Safety->Release();
    }
    if (FAILED(Result))
        goto Done;

    V_VT(&Value) = VT_I4;
    V_I4(&Value) = m_Owner->ScriptDocumentMode() < 8 ? SCRIPTLANGUAGEVERSION_5_7 : SCRIPTLANGUAGEVERSION_5_8;
    SetScriptProperty(Script, SCRIPTPROP_INVOKEVERSIONING, &Value);
    V_VT(&Value) = VT_BOOL;
    V_BOOL(&Value) = VARIANT_TRUE;
    SetScriptProperty(Script, SCRIPTPROP_HACK_TRIDENTEVENTSINK, &Value);

    Result = Current->Parse->InitNew();
    if (FAILED(Result))
        goto Done;
    Result = Script->SetScriptSite(static_cast<IActiveScriptSite *>(Current->Site));
    if (FAILED(Result) || !Current->Script)
        goto Done;
    if (SUCCEEDED(Script->GetScriptState(&State)))
        Current->Site->SetState(State);
    Result = Script->SetScriptState(SCRIPTSTATE_STARTED);
    if (FAILED(Result) || !Current->Script)
        goto Done;
    Current->Site->SetState(SCRIPTSTATE_STARTED);
    if (SUCCEEDED(Script->AddNamedItem(L"window", SCRIPTITEM_ISVISIBLE | SCRIPTITEM_ISSOURCE |
                                                  SCRIPTITEM_GLOBALMEMBERS)) && Current->Script)
    {
        SetAbbreviation(Current);
    }

Done:
    if (SUCCEEDED(Result) && !Current->Script)
        Result = E_ABORT;
    Script->Release();
    return Result;
}

void
ScriptHost::SetAbbreviation(const std::shared_ptr<Engine> &Current)
{
    std::vector<IActiveScript *> Others;
    VARIANT Value;

    assert(Current && Current->Script);
    for (const auto &Existing : m_Engines)
    {
        if (Existing != Current && Existing->Script)
        {
            Others.push_back(Existing->Script);
            Existing->Script->AddRef();
        }
    }
    V_VT(&Value) = VT_BOOL;
    V_BOOL(&Value) = Others.empty() ? VARIANT_TRUE : VARIANT_FALSE;
    SetScriptProperty(Current->Script, SCRIPTPROP_ABBREVIATE_GLOBALNAME_RESOLUTION, &Value);
    if (Others.size() == 1)
        SetScriptProperty(Others[0], SCRIPTPROP_ABBREVIATE_GLOBALNAME_RESOLUTION, &Value);
    for (IActiveScript *Other : Others)
        Other->Release();
}

HRESULT
ScriptHost::ParseText(const std::shared_ptr<Engine> &Current, const std::wstring &Code, LPCOLESTR ItemName,
                      LPCOLESTR Delimiter, ULONG StartLine, DWORD Flags, VARIANT *Result)
{
    IActiveScriptParse *Parse;
    EXCEPINFO Exception = {};
    VARIANT Value;
    HRESULT Status;

    assert(Current);
    Parse = Current->Parse;
    if (!Parse)
        return E_FAIL;
    Parse->AddRef();
    VariantInit(&Value);
    Status = Parse->ParseScriptText(Code.c_str(), ItemName, nullptr, Delimiter, 0, StartLine, Flags, &Value,
                                    &Exception);
    Parse->Release();
    SysFreeString(Exception.bstrSource);
    SysFreeString(Exception.bstrDescription);
    SysFreeString(Exception.bstrHelpFile);
    if (SUCCEEDED(Status) && Result)
        *Result = Value;
    else
        VariantClear(&Value);
    return Status;
}

HRESULT
ScriptHost::RunScriptElement(const std::wstring &Language, const std::wstring &Code, ULONG StartLine)
{
    std::shared_ptr<Engine> Current;
    HRESULT Result;

    Result = GetEngine(Language, Current);
    if (FAILED(Result))
        return Result;
    return ParseText(Current, Code, L"window", L"</SCRIPT>", StartLine,
                     SCRIPTTEXT_ISVISIBLE | SCRIPTTEXT_HOSTMANAGESSOURCE, nullptr);
}

HRESULT
ScriptHost::ExecScript(const std::wstring &Language, const std::wstring &Code, VARIANT *Result)
{
    std::shared_ptr<Engine> Current;
    HRESULT Status;

    Status = GetEngine(Language, Current);
    if (FAILED(Status))
        return Status;
    return ParseText(Current, Code, nullptr, L"\"", 0, SCRIPTTEXT_ISVISIBLE, Result);
}

HRESULT
ScriptHost::RunHandler(const std::wstring &Language, const std::wstring &Code)
{
    std::shared_ptr<Engine> Current;
    IActiveScriptParseProcedure2 *Procedure = nullptr;
    IDispatch *Handler = nullptr;
    IDispatchEx *HandlerEx = nullptr;
    DISPPARAMS Params = {};
    EXCEPINFO Exception = {};
    VARIANT Result;
    HRESULT Status;

    Status = GetEngine(Language, Current);
    if (FAILED(Status))
        return Status;
    assert(Current && Current->Script);
    Status = Current->Script->QueryInterface(IID_IActiveScriptParseProcedure2, (void **)&Procedure);
    if (FAILED(Status) || !Procedure)
        return ParseText(Current, Code, nullptr, L"\"", 0, SCRIPTTEXT_ISVISIBLE, nullptr);
    Status = Procedure->ParseProcedureText(Code.c_str(), nullptr, L"", nullptr, nullptr, L"\"", 0, 0,
                                           SCRIPTPROC_HOSTMANAGESSOURCE | SCRIPTPROC_IMPLICIT_THIS |
                                               SCRIPTPROC_IMPLICIT_PARENTS,
                                           &Handler);
    Procedure->Release();
    if (FAILED(Status) || !Handler)
        return FAILED(Status) ? Status : E_FAIL;
    VariantInit(&Result);
    if (SUCCEEDED(Handler->QueryInterface(IID_IDispatchEx, (void **)&HandlerEx)) && HandlerEx)
    {
        Status = HandlerEx->InvokeEx(DISPID_VALUE, m_Owner->ScriptLocale(), DISPATCH_METHOD, &Params, &Result, &Exception,
                                     nullptr);
        HandlerEx->Release();
    }
    else
    {
        Status = Handler->Invoke(DISPID_VALUE, IID_NULL, m_Owner->ScriptLocale(), DISPATCH_METHOD, &Params, &Result,
                                 &Exception, nullptr);
    }
    Handler->Release();
    VariantClear(&Result);
    SysFreeString(Exception.bstrSource);
    SysFreeString(Exception.bstrDescription);
    SysFreeString(Exception.bstrHelpFile);
    return Status;
}

void
ScriptHost::ConnectScripts()
{
    for (size_t Index = 0; Index < m_Engines.size(); Index++)
    {
        std::shared_ptr<Engine> Current = m_Engines[Index];
        IActiveScript *Script = Current->Script;

        if (!Script || Current->Site->State() != SCRIPTSTATE_STARTED)
            continue;
        Script->AddRef();
        if (SUCCEEDED(Script->SetScriptState(SCRIPTSTATE_CONNECTED)) && Current->Script)
            Current->Site->SetState(SCRIPTSTATE_CONNECTED);
        Script->Release();
    }
}

void
ScriptHost::ReleaseEngine(Engine &Released)
{
    IActiveScript *Script = Released.Script;
    IActiveScriptParse *Parse = Released.Parse;
    ActiveScriptSite *Site = Released.Site;
    SCRIPTSTATE State;

    assert(!Script || Site);
    Released.Script = nullptr;
    Released.Parse = nullptr;
    Released.Site = nullptr;
    if (Script)
    {
        State = Site->State();
        if (State == SCRIPTSTATE_CONNECTED)
            Script->SetScriptState(SCRIPTSTATE_DISCONNECTED);
        if (State != SCRIPTSTATE_CLOSED)
            Script->Close();
    }
    if (Parse)
        Parse->Release();
    if (Script)
        Script->Release();
    if (Site)
    {
        Site->Detach();
        Site->Release();
    }
}

void
ScriptHost::Close()
{
    std::vector<std::shared_ptr<Engine>> Engines;

    Engines.swap(m_Engines);
    for (const auto &Released : Engines)
        ReleaseEngine(*Released);
}

HRESULT
ScriptHost::FindGlobalName(BSTR Name, DWORD Flags, ULONG *Engine, DISPID *Id)
{
    if (!Name || !Engine || !Id)
        return E_POINTER;
    for (size_t Index = 0; Index < m_Engines.size(); Index++)
    {
        std::shared_ptr<ScriptHost::Engine> Current = m_Engines[Index];
        IDispatch *Dispatch = nullptr;
        IDispatchEx *DispatchEx = nullptr;
        DISPID Found = DISPID_UNKNOWN;
        HRESULT Result;

        if (!Current->Script)
            continue;
        if (FAILED(ScriptDispatch(Current->Script, &Dispatch)))
            continue;
        if (SUCCEEDED(Dispatch->QueryInterface(IID_IDispatchEx, (void **)&DispatchEx)) && DispatchEx)
        {
            Result = DispatchEx->GetDispID(Name, Flags & ~fdexNameEnsure, &Found);
            DispatchEx->Release();
        }
        else
        {
            Result = Dispatch->GetIDsOfNames(IID_NULL, &Name, 1, m_Owner->ScriptLocale(), &Found);
        }
        Dispatch->Release();
        if (SUCCEEDED(Result))
        {
            *Engine = Current->Serial;
            *Id = Found;
            return S_OK;
        }
    }
    return DISP_E_UNKNOWNNAME;
}

HRESULT
ScriptHost::InvokeGlobal(ULONG Engine, DISPID Id, LCID Lcid, WORD Flags, DISPPARAMS *Params, VARIANT *Result,
                         EXCEPINFO *Exception, IServiceProvider *Caller)
{
    for (size_t Index = 0; Index < m_Engines.size(); Index++)
    {
        std::shared_ptr<ScriptHost::Engine> Current = m_Engines[Index];
        IDispatch *Dispatch = nullptr;
        IDispatchEx *DispatchEx = nullptr;
        HRESULT Status;

        if (Current->Serial != Engine)
            continue;
        if (!Current->Script)
            break;
        Status = ScriptDispatch(Current->Script, &Dispatch);
        if (FAILED(Status))
            return Status;
        if (SUCCEEDED(Dispatch->QueryInterface(IID_IDispatchEx, (void **)&DispatchEx)) && DispatchEx)
        {
            Status = DispatchEx->InvokeEx(Id, Lcid, Flags, Params, Result, Exception, Caller);
            DispatchEx->Release();
        }
        else
        {
            Status = Dispatch->Invoke(Id, IID_NULL, Lcid, Flags, Params, Result, Exception, nullptr);
        }
        Dispatch->Release();
        return Status;
    }
    return DISP_E_MEMBERNOTFOUND;
}

HRESULT
ScriptHost::QueryFirstSite(REFIID Iid, void **Object)
{
    if (!Object)
        return E_POINTER;
    *Object = nullptr;
    for (const auto &Current : m_Engines)
    {
        if (Current->Site)
            return Current->Site->QueryInterface(Iid, Object);
    }
    return E_NOINTERFACE;
}

}
