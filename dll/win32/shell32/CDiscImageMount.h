/*
 * PROJECT:     LiberNT Shell
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     The mount verb of CD and DVD image files
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

class CDiscImageMount :
    public CComCoClass<CDiscImageMount, &CLSID_DiscImageMount>,
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IExecuteCommand,
    public IObjectWithSelection,
    public IInitializeCommand,
    public IExplorerCommand,
    public IObjectWithSite
{
    private:
        CComPtr<IShellItemArray> m_pSelection;
        CComPtr<IUnknown> m_pSite;
        BOOL m_bNoShowUI = FALSE;
        INT m_nShow = SW_SHOWNORMAL;

        HRESULT MountSelection(IShellItemArray *psia);

    public:
        STDMETHOD(SetKeyState)(DWORD grfKeyState) override;
        STDMETHOD(SetParameters)(LPCWSTR pszParameters) override;
        STDMETHOD(SetPosition)(POINT pt) override;
        STDMETHOD(SetShowWindow)(int nShow) override;
        STDMETHOD(SetNoShowUI)(BOOL fNoShowUI) override;
        STDMETHOD(SetDirectory)(LPCWSTR pszDirectory) override;
        STDMETHOD(Execute)() override;

        STDMETHOD(SetSelection)(IShellItemArray *psia) override;
        STDMETHOD(GetSelection)(REFIID riid, void **ppv) override;

        STDMETHOD(Initialize)(LPCWSTR pszCommandName, IPropertyBag *ppb) override;

        STDMETHOD(GetTitle)(IShellItemArray *psiItemArray, LPWSTR *ppszName) override;
        STDMETHOD(GetIcon)(IShellItemArray *psiItemArray, LPWSTR *ppszIcon) override;
        STDMETHOD(GetToolTip)(IShellItemArray *psiItemArray, LPWSTR *ppszInfotip) override;
        STDMETHOD(GetCanonicalName)(GUID *pguidCommandName) override;
        STDMETHOD(GetState)(IShellItemArray *psiItemArray, BOOL fOkToBeSlow, EXPCMDSTATE *pCmdState) override;
        STDMETHOD(Invoke)(IShellItemArray *psiItemArray, IBindCtx *pbc) override;
        STDMETHOD(GetFlags)(EXPCMDFLAGS *pFlags) override;
        STDMETHOD(EnumSubCommands)(IEnumExplorerCommand **ppEnum) override;

        STDMETHOD(SetSite)(IUnknown *pUnkSite) override;
        STDMETHOD(GetSite)(REFIID riid, void **ppvSite) override;

        DECLARE_REGISTRY_RESOURCEID(IDR_DISCIMAGEMOUNT)
        DECLARE_NOT_AGGREGATABLE(CDiscImageMount)
        DECLARE_PROTECT_FINAL_CONSTRUCT()

        BEGIN_COM_MAP(CDiscImageMount)
        COM_INTERFACE_ENTRY_IID(IID_IExecuteCommand, IExecuteCommand)
        COM_INTERFACE_ENTRY_IID(IID_IObjectWithSelection, IObjectWithSelection)
        COM_INTERFACE_ENTRY_IID(IID_IInitializeCommand, IInitializeCommand)
        COM_INTERFACE_ENTRY_IID(IID_IExplorerCommand, IExplorerCommand)
        COM_INTERFACE_ENTRY_IID(IID_IObjectWithSite, IObjectWithSite)
        END_COM_MAP()
};
