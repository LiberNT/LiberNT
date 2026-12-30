/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A folder as part of a menu band
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shellmenu.h"
#include <shlwapi_undoc.h>
#include "CMenuBand.h"
#include "CMenuToolbars.h"

/* Asks the owner about an item. S_FALSE keeps it */
#define SMC_HIDEITEM 0x10000000

static BOOL IsSpecialFolder(LPCWSTR Path, int Id)
{
    WCHAR Special[MAX_PATH];

    return SHGetSpecialFolderPathW(NULL, Special, Id, FALSE) && !lstrcmpiW(Path, Special);
}

/* The user can hide the administrative tools in the programs folder */
static BOOL HidesAdminTools(LPCITEMIDLIST Location)
{
    WCHAR Path[MAX_PATH];

    return Location && SHGetPathFromIDListW(Location, Path) &&
           (IsSpecialFolder(Path, CSIDL_COMMON_PROGRAMS) || IsSpecialFolder(Path, CSIDL_PROGRAMS)) &&
           !SHRegGetBoolUSValueW(L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced", L"StartMenuAdminTools", FALSE, TRUE);
}

/* Items that cannot be compared are equal */
static int CALLBACK CompareItems(void *First, void *Second, LPARAM Folder)
{
    const HRESULT hr = reinterpret_cast<IShellFolder *>(Folder)->CompareIDs(0, static_cast<LPCITEMIDLIST>(First),
                                                                            static_cast<LPCITEMIDLIST>(Second));

    return FAILED(hr) ? 0 : static_cast<SHORT>(HRESULT_CODE(hr));
}

static int CALLBACK FreeItem(void *Item, void *)
{
    ILFree(static_cast<LPITEMIDLIST>(Item));
    return TRUE;
}

CMenuSFToolbar::CMenuSFToolbar(CMenuBand *Band) :
    CMenuToolbarBase(Band, TRUE),
    m_Key(NULL)
{
}

CMenuSFToolbar::~CMenuSFToolbar()
{
    Close();
    if (m_Key)
        RegCloseKey(m_Key);
}

/* The key and the flags are those of the first folder. The key of a later one, or of a call that fails, stays with the caller */
HRESULT CMenuSFToolbar::SetShellFolder(IShellFolder *Folder, LPCITEMIDLIST Location, HKEY Key, DWORD Flags)
{
    LPITEMIDLIST List = NULL;

    if (Location)
    {
        List = ILClone(Location);
        if (!List)
            return E_OUTOFMEMORY;
    }
    ClearToolbar();
    if (!m_Folder)
    {
        m_Key = Key;
        m_MenuFlags = Flags;
    }
    m_Folder = Folder;
    m_Location.Attach(List);
    return S_OK;
}

HRESULT CMenuSFToolbar::GetShellFolder(DWORD *Flags, LPITEMIDLIST *Location, REFIID Interface, void **Object)
{
    CComHeapPtr<ITEMIDLIST> List;
    HRESULT hr;

    if (!m_Folder)
        return E_FAIL;
    if (Location && m_Location)
    {
        List.Attach(ILClone(m_Location));
        if (!List)
            return E_OUTOFMEMORY;
    }
    if (Object)
    {
        hr = m_Folder->QueryInterface(Interface, Object);
        if (FAILED(hr))
            return hr;
    }
    if (Flags)
        *Flags = m_MenuFlags;
    if (Location)
        *Location = List.Detach();
    return S_OK;
}

HRESULT CMenuSFToolbar::GetItemName(LPCITEMIDLIST Item, LPWSTR *Name)
{
    STRRET Value = { STRRET_CSTR };
    HRESULT hr = m_Folder->GetDisplayNameOf(Item, SHGDN_NORMAL, &Value);

    return FAILED(hr) ? hr : StrRetToStrW(&Value, Item, Name);
}

/* All items of the folder that the menu shows, in no order */
HRESULT CMenuSFToolbar::CollectItems(HDPA Items)
{
    const BOOL HideTools = HidesAdminTools(m_Location);
    WCHAR Tools[MAX_PATH] = L"";
    CComPtr<IEnumIDList> List;
    CComHeapPtr<ITEMIDLIST> Item;
    HRESULT hr;

    if (HideTools)
        LoadStringW(GetModuleHandleW(L"shell32.dll"), IDS_ADMINISTRATIVETOOLS, Tools, _countof(Tools));
    hr = m_Folder->EnumObjects(m_hWnd, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS, &List);
    /* A folder without items may give no list */
    if (FAILED(hr) || !List)
        return hr;
    while (List->Next(1, &Item, NULL) == S_OK)
    {
        CComHeapPtr<WCHAR> Name;

        if (m_Band->_CallCBWithItemPidl(Item, SMC_HIDEITEM, 0, 0) == S_FALSE &&
            !(HideTools && SUCCEEDED(GetItemName(Item, &Name)) && !lstrcmpiW(Name, Tools)))
        {
            if (DPA_AppendPtr(Items, Item) < 0)
                return E_OUTOFMEMORY;
            Item.Detach();
        }
        Item.Free();
    }
    return S_OK;
}

HRESULT CMenuSFToolbar::AddItem(LPITEMIDLIST Item, INT Id, BOOL Last)
{
    CComHeapPtr<WCHAR> Name;
    HRESULT hr = GetItemName(Item, &Name);

    if (FAILED(hr))
        return hr;
    return AddEntry(Id, Name, HasSubMenu(reinterpret_cast<DWORD_PTR>(Item)) == S_OK, SHMapPIDLToSystemImageListIndex(m_Folder, Item, NULL),
                    reinterpret_cast<DWORD_PTR>(Item), Last);
}

HRESULT CMenuSFToolbar::FillToolbar(BOOL ClearFirst)
{
    HDPA Items;
    INT Count;
    HRESULT hr;

    if (ClearFirst)
        ClearToolbar();
    if (!m_Folder)
        return S_OK;
    Items = DPA_Create(10);
    if (!Items)
        return E_OUTOFMEMORY;
    hr = CollectItems(Items);
    Count = DPA_GetPtrCount(Items);
    if (SUCCEEDED(hr) && !Count)
        hr = AddPlaceholder();
    DPA_Sort(Items, CompareItems, reinterpret_cast<LPARAM>(m_Folder.p));
    for (INT i = 0; SUCCEEDED(hr) && i < Count; i++)
    {
        hr = AddItem(static_cast<LPITEMIDLIST>(DPA_GetPtr(Items, i)), i + 1, i + 1 == Count);
        /* The button has it now */
        if (SUCCEEDED(hr))
            DPA_SetPtr(Items, i, NULL);
    }
    DPA_DestroyCallback(Items, FreeItem, NULL);
    return hr;
}

VOID CMenuSFToolbar::FreeData(DWORD_PTR Data)
{
    ILFree(reinterpret_cast<LPITEMIDLIST>(Data));
}

HRESULT CMenuSFToolbar::HasSubMenu(DWORD_PTR Data)
{
    LPCITEMIDLIST Item = reinterpret_cast<LPCITEMIDLIST>(Data);
    SFGAOF Attributes = SFGAO_FOLDER;
    HRESULT hr;

    if (!Item)
        return S_FALSE;
    hr = m_Folder->GetAttributesOf(1, &Item, &Attributes);
    if (FAILED(hr))
        return hr;
    return Attributes & SFGAO_FOLDER ? S_OK : S_FALSE;
}

HRESULT CMenuSFToolbar::OpenSubMenu(INT Item, INT Index, DWORD_PTR Data, BOOL ByKey)
{
    CComPtr<IShellMenuCallback> Callback;
    CComPtr<IShellFolder> Folder;
    CComPtr<IShellMenu> Menu;
    UINT Id, Ancestor;
    DWORD Flags;
    HRESULT hr;

    hr = m_Folder->BindToObject(reinterpret_cast<LPCITEMIDLIST>(Data), NULL, IID_PPV_ARG(IShellFolder, &Folder));
    if (SUCCEEDED(hr))
        hr = m_Band->GetMenuInfo(&Callback, &Id, &Ancestor, &Flags);
    if (SUCCEEDED(hr))
        hr = CMenuBand_CreateInstance(IID_PPV_ARG(IShellMenu, &Menu));
    /* FIXME: the id is ANCESTORDEFAULT and the ancestor that of this menu, but the start menu takes that id for its root */
    if (SUCCEEDED(hr))
        hr = Menu->Initialize(Callback, 0, Id, SMINIT_VERTICAL);
    /* TODO: ask the owner for the menu first, and give this one the full item list and a subkey of the key */
    if (SUCCEEDED(hr))
        hr = Menu->SetShellFolder(Folder, NULL, NULL, SMSET_TOP);
    return FAILED(hr) ? hr : ShowSubMenu(Item, Index, Menu, ByKey);
}

HRESULT CMenuSFToolbar::OpenContextMenu(INT Item, DWORD_PTR Data, POINT Point)
{
    LPCITEMIDLIST List = reinterpret_cast<LPCITEMIDLIST>(Data);
    CComPtr<IContextMenu> Menu;
    HRESULT hr = m_Folder->GetUIObjectOf(m_hWnd, 1, &List, IID_NULL_PPV_ARG(IContextMenu, &Menu));

    return FAILED(hr) ? hr : ShowContextMenu(Menu, Point);
}

HRESULT CMenuSFToolbar::Prepare(DWORD_PTR Data)
{
    m_ExecuteList.Attach(ILClone(reinterpret_cast<LPCITEMIDLIST>(Data)));
    return m_ExecuteList ? S_OK : E_OUTOFMEMORY;
}

HRESULT CMenuSFToolbar::Execute(INT Item)
{
    CComHeapPtr<ITEMIDLIST> List(m_ExecuteList.Detach());

    return m_Band->_CallCBWithItemPidl(List, SMC_SFEXEC, 0, 0);
}
