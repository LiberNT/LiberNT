/*
 * PROJECT:     LiberNT Shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Declarations every shell folder class repeats
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* The methods of a folder that lists items in columns and is told its place in the namespace */
#define DECLARE_SHELL_FOLDER_METHODS() \
    STDMETHODIMP GetClassID(CLSID *Class) override; \
    STDMETHODIMP Initialize(PCIDLIST_ABSOLUTE Place) override; \
    STDMETHODIMP GetCurFolder(PIDLIST_ABSOLUTE *Place) override; \
    STDMETHODIMP ParseDisplayName(HWND Owner, IBindCtx *BindContext, LPWSTR Name, ULONG *Eaten, \
                                  PIDLIST_RELATIVE *Item, ULONG *Attributes) override; \
    STDMETHODIMP EnumObjects(HWND Owner, SHCONTF Kinds, IEnumIDList **Items) override; \
    STDMETHODIMP BindToObject(PCUIDLIST_RELATIVE Item, IBindCtx *BindContext, REFIID riid, void **Object) override; \
    STDMETHODIMP BindToStorage(PCUIDLIST_RELATIVE Item, IBindCtx *BindContext, REFIID riid, void **Object) override; \
    STDMETHODIMP CompareIDs(LPARAM Column, PCUIDLIST_RELATIVE First, PCUIDLIST_RELATIVE Second) override; \
    STDMETHODIMP CreateViewObject(HWND Owner, REFIID riid, void **Object) override; \
    STDMETHODIMP GetAttributesOf(UINT Count, PCUITEMID_CHILD_ARRAY Items, SFGAOF *Attributes) override; \
    STDMETHODIMP GetUIObjectOf(HWND Owner, UINT Count, PCUITEMID_CHILD_ARRAY Items, REFIID riid, UINT *Reserved, \
                               void **Object) override; \
    STDMETHODIMP GetDisplayNameOf(PCUITEMID_CHILD Item, SHGDNF Form, STRRET *Name) override; \
    STDMETHODIMP SetNameOf(HWND Owner, PCUITEMID_CHILD Item, LPCWSTR Name, SHGDNF Form, \
                           PITEMID_CHILD *Renamed) override; \
    STDMETHODIMP GetDefaultSearchGUID(GUID *Search) override; \
    STDMETHODIMP EnumSearches(IEnumExtraSearch **Searches) override; \
    STDMETHODIMP GetDefaultColumn(DWORD Reserved, ULONG *Sort, ULONG *Display) override; \
    STDMETHODIMP GetDefaultColumnState(UINT Column, SHCOLSTATEF *State) override; \
    STDMETHODIMP GetDetailsEx(PCUITEMID_CHILD Item, const SHCOLUMNID *Property, VARIANT *Value) override; \
    STDMETHODIMP GetDetailsOf(PCUITEMID_CHILD Item, UINT Column, SHELLDETAILS *Details) override; \
    STDMETHODIMP MapColumnToSCID(UINT Column, SHCOLUMNID *Property) override;

/* The interfaces that go with those methods, for the COM map of the class */
#define SHELL_FOLDER_INTERFACES() \
    COM_INTERFACE_ENTRY_IID(IID_IPersist, IPersist) \
    COM_INTERFACE_ENTRY_IID(IID_IPersistFolder, IPersistFolder) \
    COM_INTERFACE_ENTRY_IID(IID_IPersistFolder2, IPersistFolder2) \
    COM_INTERFACE_ENTRY_IID(IID_IShellFolder, IShellFolder) \
    COM_INTERFACE_ENTRY_IID(IID_IShellFolder2, IShellFolder2)
