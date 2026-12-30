/*
 * PROJECT:     ReactOS shell32
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     CopyTo and MoveTo implementation
 * COPYRIGHT:   Copyright 2020-2023 Katayama Hirofumi MZ (katayama.hirofumi.mz@gmail.com)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* The two extensions share their numbers: 0 copies and 1 moves, and each one answers to its own only */
class CCopyMoveToMenu :
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IContextMenu,
    public IShellExtInit,
    public IObjectWithSite,
    public IFolderFilter
{
public:
    static HRESULT DoCopyMoveToFolder(BOOL Copy, HWND Window, IUnknown *Site, IShellFolder *Folder, UINT Count, PCUITEMID_CHILD_ARRAY Items);

    // IContextMenu
    STDMETHODIMP QueryContextMenu(HMENU Menu, UINT Position, UINT First, UINT Last, UINT Flags) override;
    STDMETHODIMP InvokeCommand(LPCMINVOKECOMMANDINFO Info) override;
    STDMETHODIMP GetCommandString(UINT_PTR Command, UINT Type, UINT *Reserved, LPSTR Text, UINT Count) override;

    // IShellExtInit
    STDMETHODIMP Initialize(PCIDLIST_ABSOLUTE Folder, IDataObject *Items, HKEY Class) override;

    // IObjectWithSite
    STDMETHODIMP SetSite(IUnknown *Site) override;
    STDMETHODIMP GetSite(REFIID Id, void **Object) override;

    // IFolderFilter
    STDMETHODIMP ShouldShow(IShellFolder *Folder, PCIDLIST_ABSOLUTE FolderId, PCUITEMID_CHILD Item) override;
    STDMETHODIMP GetEnumFlags(IShellFolder *Folder, PCIDLIST_ABSOLUTE FolderId, HWND *Window, DWORD *Flags) override;

    DECLARE_PROTECT_FINAL_CONSTRUCT()

    BEGIN_COM_MAP(CCopyMoveToMenu)
        COM_INTERFACE_ENTRY_IID(IID_IContextMenu, IContextMenu)
        COM_INTERFACE_ENTRY_IID(IID_IShellExtInit, IShellExtInit)
        COM_INTERFACE_ENTRY_IID(IID_IObjectWithSite, IObjectWithSite)
        COM_INTERFACE_ENTRY_IID(IID_IFolderFilter, IFolderFilter)
    END_COM_MAP()

protected:
    explicit CCopyMoveToMenu(UINT Command) : m_Command(Command) {}

private:
    static int CALLBACK BrowseCallback(HWND Dialog, UINT Message, LPARAM Value, LPARAM Context);
    static LRESULT CALLBACK DialogProc(HWND Dialog, UINT Message, WPARAM Wide, LPARAM Long, UINT_PTR Id, DWORD_PTR Context);
    void PrepareDialog(HWND Dialog);
    void CheckTypedFolder(HWND Dialog);
    BOOL IsTarget(PCIDLIST_ABSOLUTE Folder, HWND Window);
    HRESULT OfferItems(PCIDLIST_ABSOLUTE Folder, HWND Window, BOOL Drop);
    CStringW GetTitle();

    const UINT m_Command;
    CComPtr<IDataObject> m_Items;
    CComPtr<IUnknown> m_Site;
    CComHeapPtr<ITEMIDLIST> m_Source;
};

template <UINT Command, const CLSID *ClassId, UINT Registry>
class CCopyMoveToMenuOf :
    public CCopyMoveToMenu,
    public CComCoClass<CCopyMoveToMenuOf<Command, ClassId, Registry>, ClassId>
{
public:
    CCopyMoveToMenuOf() : CCopyMoveToMenu(Command) {}

    DECLARE_REGISTRY_RESOURCEID(Registry)
    DECLARE_NOT_AGGREGATABLE(CCopyMoveToMenuOf)
};

typedef CCopyMoveToMenuOf<0, &CLSID_CopyToMenu, IDR_COPYTOMENU> CCopyToMenu;
typedef CCopyMoveToMenuOf<1, &CLSID_MoveToMenu, IDR_MOVETOMENU> CMoveToMenu;
