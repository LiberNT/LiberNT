/*
 * PROJECT:     LiberNT shell32
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The mount verb of disc image files
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#pragma once

class CDiscImageMountCommand :
    public CComCoClass<CDiscImageMountCommand, &CLSID_DiscImageMountCommand>,
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IExecuteCommand,
    public IObjectWithSelection,
    public IObjectWithSite
{
    private:
        CComPtr<IShellItemArray> m_pSelection;
        CComPtr<IUnknown> m_pSite;
        int m_nShow;
        BOOL m_fNoShowUI;

    public:
        CDiscImageMountCommand();

        // IExecuteCommand
        STDMETHOD(SetKeyState)(DWORD grfKeyState) override;
        STDMETHOD(SetParameters)(LPCWSTR pszParameters) override;
        STDMETHOD(SetPosition)(POINT pt) override;
        STDMETHOD(SetShowWindow)(int nShow) override;
        STDMETHOD(SetNoShowUI)(BOOL fNoShowUI) override;
        STDMETHOD(SetDirectory)(LPCWSTR pszDirectory) override;
        STDMETHOD(Execute)() override;

        // IObjectWithSelection
        STDMETHOD(SetSelection)(IShellItemArray *psia) override;
        STDMETHOD(GetSelection)(REFIID riid, void **ppv) override;

        // IObjectWithSite
        STDMETHOD(SetSite)(IUnknown *pUnkSite) override;
        STDMETHOD(GetSite)(REFIID riid, void **ppvSite) override;

        DECLARE_REGISTRY_RESOURCEID(IDR_DISCIMAGEMOUNTCMD)
        DECLARE_NOT_AGGREGATABLE(CDiscImageMountCommand)
        DECLARE_PROTECT_FINAL_CONSTRUCT()

        BEGIN_COM_MAP(CDiscImageMountCommand)
        COM_INTERFACE_ENTRY_IID(IID_IExecuteCommand, IExecuteCommand)
        COM_INTERFACE_ENTRY_IID(IID_IObjectWithSelection, IObjectWithSelection)
        COM_INTERFACE_ENTRY_IID(IID_IObjectWithSite, IObjectWithSite)
        END_COM_MAP()
};
