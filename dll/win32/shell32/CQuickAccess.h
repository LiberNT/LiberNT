/*
 * PROJECT:     LiberNT Shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Quick Access folder pins and shell verbs
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#pragma once

extern const CLSID CLSID_QuickAccessCommand;

class CQuickAccessFolder :
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public CComCoClass<CQuickAccessFolder, &CLSID_QuickAccess>,
    public IShellFolder,
    public IPersistFolder2
{
    CComHeapPtr<ITEMIDLIST> m_Root;

public:
    STDMETHOD(ParseDisplayName)(HWND hwnd, IBindCtx *context, PWSTR name, ULONG *eaten,
                                PIDLIST_RELATIVE *pidl, ULONG *attributes) override;
    STDMETHOD(EnumObjects)(HWND hwnd, SHCONTF flags, IEnumIDList **items) override;
    STDMETHOD(BindToObject)(PCUIDLIST_RELATIVE pidl, IBindCtx *context, REFIID iid, void **object) override;
    STDMETHOD(BindToStorage)(PCUIDLIST_RELATIVE pidl, IBindCtx *context, REFIID iid, void **object) override;
    STDMETHOD(CompareIDs)(LPARAM column, PCUIDLIST_RELATIVE first, PCUIDLIST_RELATIVE second) override;
    STDMETHOD(CreateViewObject)(HWND hwnd, REFIID iid, void **object) override;
    STDMETHOD(GetAttributesOf)(UINT count, PCUITEMID_CHILD_ARRAY pidls, SFGAOF *attributes) override;
    STDMETHOD(GetUIObjectOf)(HWND hwnd, UINT count, PCUITEMID_CHILD_ARRAY pidls, REFIID iid,
                             UINT *reserved, void **object) override;
    STDMETHOD(GetDisplayNameOf)(PCUITEMID_CHILD pidl, SHGDNF flags, STRRET *name) override;
    STDMETHOD(SetNameOf)(HWND hwnd, PCUITEMID_CHILD pidl, PCWSTR name, SHGDNF flags,
                         PITEMID_CHILD *renamed) override;
    STDMETHOD(GetClassID)(CLSID *clsid) override;
    STDMETHOD(Initialize)(PCIDLIST_ABSOLUTE pidl) override;
    STDMETHOD(GetCurFolder)(PIDLIST_ABSOLUTE *pidl) override;

    DECLARE_REGISTRY_RESOURCEID(IDR_QUICKACCESS)
    DECLARE_NOT_AGGREGATABLE(CQuickAccessFolder)

    BEGIN_COM_MAP(CQuickAccessFolder)
        COM_INTERFACE_ENTRY_IID(IID_IShellFolder, IShellFolder)
        COM_INTERFACE_ENTRY_IID(IID_IPersist, IPersist)
        COM_INTERFACE_ENTRY_IID(IID_IPersistFolder, IPersistFolder)
        COM_INTERFACE_ENTRY_IID(IID_IPersistFolder2, IPersistFolder2)
    END_COM_MAP()
};

class CQuickAccessCommand :
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public CComCoClass<CQuickAccessCommand, &CLSID_QuickAccessCommand>,
    public IExecuteCommand,
    public IInitializeCommand,
    public IObjectWithSelection,
    public IExplorerCommandState
{
    CComPtr<IShellItemArray> m_Selection;
    CStringW m_Before;
    bool m_Unpin = false;

public:
    STDMETHOD(SetKeyState)(DWORD state) override { return S_OK; }
    STDMETHOD(SetParameters)(PCWSTR parameters) override;
    STDMETHOD(SetPosition)(POINT point) override { return S_OK; }
    STDMETHOD(SetShowWindow)(int show) override { return S_OK; }
    STDMETHOD(SetNoShowUI)(BOOL noUI) override { return S_OK; }
    STDMETHOD(SetDirectory)(PCWSTR directory) override { return S_OK; }
    STDMETHOD(Execute)() override;
    STDMETHOD(Initialize)(PCWSTR command, IPropertyBag *properties) override;
    STDMETHOD(SetSelection)(IShellItemArray *selection) override;
    STDMETHOD(GetSelection)(REFIID iid, void **selection) override;
    STDMETHOD(GetState)(IShellItemArray *selection, BOOL slow, EXPCMDSTATE *state) override;

    DECLARE_NO_REGISTRY()
    DECLARE_NOT_AGGREGATABLE(CQuickAccessCommand)

    BEGIN_COM_MAP(CQuickAccessCommand)
        COM_INTERFACE_ENTRY_IID(IID_IExecuteCommand, IExecuteCommand)
        COM_INTERFACE_ENTRY_IID(IID_IInitializeCommand, IInitializeCommand)
        COM_INTERFACE_ENTRY_IID(IID_IObjectWithSelection, IObjectWithSelection)
        COM_INTERFACE_ENTRY_IID(IID_IExplorerCommandState, IExplorerCommandState)
    END_COM_MAP()
};
