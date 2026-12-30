/*
 * PROJECT:     LiberNT Shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shell automation object (Shell.Application)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#undef ShellExecute

class CShellDispatch :
    public CComCoClass<CShellDispatch, &CLSID_Shell>,
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IDispatchImpl<IShellDispatch6, &IID_IShellDispatch6>,
    public IObjectSafety,
    public IObjectWithSite
{
    CComPtr<IUnknown> m_Site;
    DWORD m_SafetyOptions;

public:
    CShellDispatch();

    HRESULT Initialize();

    STDMETHOD(get_Application)(IDispatch **ppid) override;
    STDMETHOD(get_Parent)(IDispatch **ppid) override;
    STDMETHOD(NameSpace)(VARIANT vDir, Folder **ppsdf) override;
    STDMETHOD(BrowseForFolder)(LONG Hwnd, BSTR Title, LONG Options, VARIANT RootFolder, Folder **ppsdf) override;
    STDMETHOD(Windows)(IDispatch **ppid) override;
    STDMETHOD(Open)(VARIANT vDir) override;
    STDMETHOD(Explore)(VARIANT vDir) override;
    STDMETHOD(MinimizeAll)() override;
    STDMETHOD(UndoMinimizeALL)() override;
    STDMETHOD(FileRun)() override;
    STDMETHOD(CascadeWindows)() override;
    STDMETHOD(TileVertically)() override;
    STDMETHOD(TileHorizontally)() override;
    STDMETHOD(ShutdownWindows)() override;
    STDMETHOD(Suspend)() override;
    STDMETHOD(EjectPC)() override;
    STDMETHOD(SetTime)() override;
    STDMETHOD(TrayProperties)() override;
    STDMETHOD(Help)() override;
    STDMETHOD(FindFiles)() override;
    STDMETHOD(FindComputer)() override;
    STDMETHOD(RefreshMenu)() override;
    STDMETHOD(ControlPanelItem)(BSTR bstrDir) override;

    STDMETHOD(IsRestricted)(BSTR Group, BSTR Restriction, LONG *plRestrictValue) override;
    STDMETHOD(ShellExecute)(BSTR File, VARIANT vArgs, VARIANT vDir, VARIANT vOperation, VARIANT vShow) override;
    STDMETHOD(FindPrinter)(BSTR Name, BSTR Location, BSTR Model) override;
    STDMETHOD(GetSystemInformation)(BSTR Name, VARIANT *pv) override;
    STDMETHOD(ServiceStart)(BSTR ServiceName, VARIANT Persistent, VARIANT *pSuccess) override;
    STDMETHOD(ServiceStop)(BSTR ServiceName, VARIANT Persistent, VARIANT *pSuccess) override;
    STDMETHOD(IsServiceRunning)(BSTR ServiceName, VARIANT *pRunning) override;
    STDMETHOD(CanStartStopService)(BSTR ServiceName, VARIANT *pCanStartStop) override;
    STDMETHOD(ShowBrowserBar)(BSTR bstrClsid, VARIANT bShow, VARIANT *pSuccess) override;

    STDMETHOD(AddToRecent)(VARIANT varFile, BSTR bstrCategory) override;

    STDMETHOD(WindowsSecurity)() override;
    STDMETHOD(ToggleDesktop)() override;
    STDMETHOD(ExplorerPolicy)(BSTR bstrPolicyName, VARIANT *pValue) override;
    STDMETHOD(GetSetting)(LONG lSetting, VARIANT_BOOL *pResult) override;

    STDMETHOD(WindowSwitcher)() override;

    STDMETHOD(SearchCommand)() override;

    STDMETHOD(GetInterfaceSafetyOptions)(REFIID riid, DWORD *pdwSupportedOptions, DWORD *pdwEnabledOptions) override;
    STDMETHOD(SetInterfaceSafetyOptions)(REFIID riid, DWORD dwOptionSetMask, DWORD dwEnabledOptions) override;

    STDMETHOD(SetSite)(IUnknown *pUnkSite) override;
    STDMETHOD(GetSite)(REFIID riid, void **ppvSite) override;

DECLARE_REGISTRY_RESOURCEID(IDR_SHELL)
DECLARE_NOT_AGGREGATABLE(CShellDispatch)

DECLARE_PROTECT_FINAL_CONSTRUCT()

BEGIN_COM_MAP(CShellDispatch)
    COM_INTERFACE_ENTRY_IID(IID_IShellDispatch6, IShellDispatch6)
    COM_INTERFACE_ENTRY_IID(IID_IShellDispatch5, IShellDispatch5)
    COM_INTERFACE_ENTRY_IID(IID_IShellDispatch4, IShellDispatch4)
    COM_INTERFACE_ENTRY_IID(IID_IShellDispatch3, IShellDispatch3)
    COM_INTERFACE_ENTRY_IID(IID_IShellDispatch2, IShellDispatch2)
    COM_INTERFACE_ENTRY_IID(IID_IShellDispatch, IShellDispatch)
    COM_INTERFACE_ENTRY_IID(IID_IDispatch, IDispatch)
    COM_INTERFACE_ENTRY_IID(IID_IObjectSafety, IObjectSafety)
    COM_INTERFACE_ENTRY_IID(IID_IObjectWithSite, IObjectWithSite)
END_COM_MAP()
};
