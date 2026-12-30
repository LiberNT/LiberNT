/*
 * PROJECT:     LiberNT Windows Storage
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Quick access folder, its pins and the command that pins a folder to it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "../resource.h"

class CQuickAccessFolder :
    public CComCoClass<CQuickAccessFolder, &CLSID_QuickAccessFolder>,
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IShellFolder2,
    public IPersistFolder2
{
private:
    CComHeapPtr<ITEMIDLIST> m_pidlRoot;

public:
    STDMETHOD(ParseDisplayName)(HWND hwndOwner, LPBC pbc, LPOLESTR lpszDisplayName, DWORD *pchEaten,
                                PIDLIST_RELATIVE *ppidl, DWORD *pdwAttributes) override;
    STDMETHOD(EnumObjects)(HWND hwndOwner, DWORD dwFlags, LPENUMIDLIST *ppEnumIDList) override;
    STDMETHOD(BindToObject)(PCUIDLIST_RELATIVE pidl, LPBC pbcReserved, REFIID riid, LPVOID *ppvOut) override;
    STDMETHOD(BindToStorage)(PCUIDLIST_RELATIVE pidl, LPBC pbcReserved, REFIID riid, LPVOID *ppvOut) override;
    STDMETHOD(CompareIDs)(LPARAM lParam, PCUIDLIST_RELATIVE pidl1, PCUIDLIST_RELATIVE pidl2) override;
    STDMETHOD(CreateViewObject)(HWND hwndOwner, REFIID riid, LPVOID *ppvOut) override;
    STDMETHOD(GetAttributesOf)(UINT cidl, PCUITEMID_CHILD_ARRAY apidl, DWORD *rgfInOut) override;
    STDMETHOD(GetUIObjectOf)(HWND hwndOwner, UINT cidl, PCUITEMID_CHILD_ARRAY apidl, REFIID riid,
                             UINT *prgfInOut, LPVOID *ppvOut) override;
    STDMETHOD(GetDisplayNameOf)(PCUITEMID_CHILD pidl, DWORD dwFlags, LPSTRRET strRet) override;
    STDMETHOD(SetNameOf)(HWND hwndOwner, PCUITEMID_CHILD pidl, LPCOLESTR lpName, DWORD dwFlags,
                         PITEMID_CHILD *pPidlOut) override;

    STDMETHOD(GetDefaultSearchGUID)(GUID *pguid) override;
    STDMETHOD(EnumSearches)(IEnumExtraSearch **ppenum) override;
    STDMETHOD(GetDefaultColumn)(DWORD dwRes, ULONG *pSort, ULONG *pDisplay) override;
    STDMETHOD(GetDefaultColumnState)(UINT iColumn, DWORD *pcsFlags) override;
    STDMETHOD(GetDetailsEx)(PCUITEMID_CHILD pidl, const SHCOLUMNID *pscid, VARIANT *pv) override;
    STDMETHOD(GetDetailsOf)(PCUITEMID_CHILD pidl, UINT iColumn, SHELLDETAILS *psd) override;
    STDMETHOD(MapColumnToSCID)(UINT column, SHCOLUMNID *pscid) override;

    STDMETHOD(GetClassID)(CLSID *lpClassId) override;

    STDMETHOD(Initialize)(PCIDLIST_ABSOLUTE pidl) override;

    STDMETHOD(GetCurFolder)(PIDLIST_ABSOLUTE *pidl) override;

    DECLARE_REGISTRY_RESOURCEID(IDR_QUICKACCESS)
    DECLARE_NOT_AGGREGATABLE(CQuickAccessFolder)
    DECLARE_PROTECT_FINAL_CONSTRUCT()

    BEGIN_COM_MAP(CQuickAccessFolder)
        COM_INTERFACE_ENTRY_IID(IID_IShellFolder2, IShellFolder2)
        COM_INTERFACE_ENTRY_IID(IID_IShellFolder, IShellFolder)
        COM_INTERFACE_ENTRY_IID(IID_IPersistFolder2, IPersistFolder2)
        COM_INTERFACE_ENTRY_IID(IID_IPersistFolder, IPersistFolder)
        COM_INTERFACE_ENTRY_IID(IID_IPersist, IPersist)
    END_COM_MAP()
};

class CFrequentCommand :
    public IExecuteCommand,
    public IObjectWithSelection,
    public IInitializeCommand
{
private:
    CComPtr<IShellItemArray> m_Selection;
    CComHeapPtr<WCHAR> m_PinAnchor;
    bool m_MovePin = false;
    bool m_AfterPin = false;
    BOOL m_UnpinOnly;

public:
    explicit CFrequentCommand(BOOL UnpinOnly) : m_UnpinOnly(UnpinOnly) {}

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
};

class CPinToFrequentCommand :
    public CComCoClass<CPinToFrequentCommand, &CLSID_PinToFrequentCommand>,
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public CFrequentCommand,
    public IExplorerCommandState
{
public:
    CPinToFrequentCommand() : CFrequentCommand(FALSE) {}

    STDMETHOD(GetState)(IShellItemArray *psiItemArray, BOOL fOkToBeSlow, EXPCMDSTATE *pCmdState) override;

    DECLARE_REGISTRY_RESOURCEID(IDR_PINTOFREQUENT)
    DECLARE_NOT_AGGREGATABLE(CPinToFrequentCommand)
    DECLARE_PROTECT_FINAL_CONSTRUCT()

    BEGIN_COM_MAP(CPinToFrequentCommand)
        COM_INTERFACE_ENTRY_IID(IID_IExecuteCommand, IExecuteCommand)
        COM_INTERFACE_ENTRY_IID(IID_IObjectWithSelection, IObjectWithSelection)
        COM_INTERFACE_ENTRY_IID(IID_IInitializeCommand, IInitializeCommand)
        COM_INTERFACE_ENTRY_IID(IID_IExplorerCommandState, IExplorerCommandState)
    END_COM_MAP()
};

class CUnpinFromFrequentCommand :
    public CComCoClass<CUnpinFromFrequentCommand, &CLSID_UnpinFromFrequentCommand>,
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public CFrequentCommand
{
public:
    CUnpinFromFrequentCommand() : CFrequentCommand(TRUE) {}

    DECLARE_REGISTRY_RESOURCEID(IDR_UNPINFROMFREQUENT)
    DECLARE_NOT_AGGREGATABLE(CUnpinFromFrequentCommand)
    DECLARE_PROTECT_FINAL_CONSTRUCT()

    BEGIN_COM_MAP(CUnpinFromFrequentCommand)
        COM_INTERFACE_ENTRY_IID(IID_IExecuteCommand, IExecuteCommand)
        COM_INTERFACE_ENTRY_IID(IID_IObjectWithSelection, IObjectWithSelection)
        COM_INTERFACE_ENTRY_IID(IID_IInitializeCommand, IInitializeCommand)
    END_COM_MAP()
};
