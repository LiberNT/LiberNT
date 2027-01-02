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

    /* What the Start menu, the taskbar and the desktop offer: a command each, without a parameter */
    STDMETHODIMP CascadeWindows() override;
    STDMETHODIMP EjectPC() override;
    STDMETHODIMP FileRun() override;
    STDMETHODIMP FindComputer() override;
    STDMETHODIMP FindFiles() override;
    STDMETHODIMP Help() override;
    STDMETHODIMP MinimizeAll() override;
    STDMETHODIMP RefreshMenu() override;
    STDMETHODIMP SetTime() override;
    STDMETHODIMP ShutdownWindows() override;
    STDMETHODIMP Suspend() override;
    STDMETHODIMP TileHorizontally() override;
    STDMETHODIMP TileVertically() override;
    STDMETHODIMP TrayProperties() override;
    STDMETHODIMP UndoMinimizeALL() override;

    /* The folders a script can walk, open or let the user choose */
    STDMETHODIMP BrowseForFolder(LONG Owner, BSTR Title, LONG Options, VARIANT Root, Folder **Chosen) override;
    STDMETHODIMP Explore(VARIANT Place) override;
    STDMETHODIMP NameSpace(VARIANT Place, Folder **Found) override;
    STDMETHODIMP Open(VARIANT Place) override;
    STDMETHODIMP Windows(IDispatch **OpenWindows) override;

    STDMETHODIMP get_Parent(IDispatch **Object) override;
    STDMETHODIMP get_Application(IDispatch **Object) override;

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

    DECLARE_PROTECT_FINAL_CONSTRUCT()
    DECLARE_NOT_AGGREGATABLE(CShellDispatch)
    DECLARE_REGISTRY_RESOURCEID(IDR_SHELL)

    BEGIN_COM_MAP(CShellDispatch)
        COM_INTERFACE_ENTRY_IID(IID_IObjectWithSite, IObjectWithSite)
        COM_INTERFACE_ENTRY_IID(IID_IObjectSafety, IObjectSafety)
        COM_INTERFACE_ENTRY_IID(IID_IDispatch, IDispatch)
        COM_INTERFACE_ENTRY_IID(IID_IShellDispatch, IShellDispatch)
        COM_INTERFACE_ENTRY_IID(IID_IShellDispatch2, IShellDispatch2)
        COM_INTERFACE_ENTRY_IID(IID_IShellDispatch3, IShellDispatch3)
        COM_INTERFACE_ENTRY_IID(IID_IShellDispatch4, IShellDispatch4)
        COM_INTERFACE_ENTRY_IID(IID_IShellDispatch5, IShellDispatch5)
        COM_INTERFACE_ENTRY_IID(IID_IShellDispatch6, IShellDispatch6)
    END_COM_MAP()
};
