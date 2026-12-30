/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Active Scripting engines for non-JavaScript script elements
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#include <ole2.h>
#include <oaidl.h>
#include <activscp.h>
#include <memory>
#include <string>
#include <vector>

namespace lntweb
{

class ScriptHostOwner
{
public:
    virtual HRESULT ScriptWindow(IDispatch **Window) = 0;
    virtual HRESULT ScriptServices(REFGUID Service, REFIID Iid, void **Object) = 0;
    virtual HWND ScriptWindowHandle() = 0;
    virtual LCID ScriptLocale() { return GetUserDefaultLCID(); }
    virtual ULONG ScriptDocumentMode() { return 7; }
};

class ActiveScriptSite;

class ScriptHost
{
public:
    explicit ScriptHost(ScriptHostOwner *Owner);
    ~ScriptHost();

    ScriptHost(const ScriptHost &) = delete;
    ScriptHost &operator=(const ScriptHost &) = delete;

    static bool IsJavaScript(const std::wstring &Language);
    HRESULT RunScriptElement(const std::wstring &Language, const std::wstring &Code, ULONG StartLine);
    HRESULT ExecScript(const std::wstring &Language, const std::wstring &Code, VARIANT *Result);
    HRESULT RunHandler(const std::wstring &Language, const std::wstring &Code);
    void ConnectScripts();
    void Close();

    HRESULT FindGlobalName(BSTR Name, DWORD Flags, ULONG *Engine, DISPID *Id);
    HRESULT InvokeGlobal(ULONG Engine, DISPID Id, LCID Lcid, WORD Flags, DISPPARAMS *Params, VARIANT *Result,
                         EXCEPINFO *Exception, IServiceProvider *Caller);
    HRESULT QueryFirstSite(REFIID Iid, void **Object);

private:
    friend class ActiveScriptSite;

    struct Engine
    {
        CLSID Clsid = {};
        ULONG Serial = 0;
        IActiveScript *Script = nullptr;
        IActiveScriptParse *Parse = nullptr;
        ActiveScriptSite *Site = nullptr;
    };

    HRESULT GetEngine(const std::wstring &Language, std::shared_ptr<Engine> &Found);
    HRESULT InitializeEngine(const std::shared_ptr<Engine> &Current);
    HRESULT ParseText(const std::shared_ptr<Engine> &Current, const std::wstring &Code, LPCOLESTR ItemName,
                      LPCOLESTR Delimiter, ULONG StartLine, DWORD Flags, VARIANT *Result);
    void SetAbbreviation(const std::shared_ptr<Engine> &Current);
    static void ReleaseEngine(Engine &Released);
    static HRESULT LanguageClsid(const std::wstring &Language, CLSID *Clsid);
    static HRESULT ScriptDispatch(IActiveScript *Script, IDispatch **Dispatch);

    ScriptHostOwner *m_Owner;
    std::vector<std::shared_ptr<Engine>> m_Engines;
    ULONG m_NextSerial = 1;
};

}
