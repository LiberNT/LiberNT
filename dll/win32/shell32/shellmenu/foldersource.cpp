/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A folder as a source of entries
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "menus.h"
#include <new>
#include "menuband.h"

/* Messages to the owner that the headers do not name: one before the menu takes an item in, and those around the work on the items */
#define SMC_ITEMFOUND 0x10000000
#define SMC_PRIVATE_13 0x13
#define SMC_PRIVATE_14 0x14
#define SMC_PRIVATE_18 0x18
#define SMC_PRIVATE_35 0x35

/* What a folder without items shows. It can have the mark like an entry, and does nothing */
class CEmptyNotice : public CMenuEntry
{
public:
    CEmptyNotice() : CMenuEntry(0) {}
    HRESULT Load();
    BOOL TakesClicks() const override { return FALSE; }
};

HRESULT CEmptyNotice::Load()
{
    CComHeapPtr<WCHAR> Text;
    LPCWSTR Resource = NULL;
    const INT Length = LoadStringW(_AtlBaseModule.GetResourceInstance(), IDS_MENU_EMPTY, reinterpret_cast<LPWSTR>(&Resource), 0);

    if (!Text.Allocate(Length + 1))
        return E_OUTOFMEMORY;
    CopyMemory(Text.m_pData, Resource, Length * sizeof(WCHAR));
    Text.m_pData[Length] = UNICODE_NULL;
    TakeText(Text, FALSE);
    return S_OK;
}

/* An item has no number until it has its place in the menu */
class CFolderEntry : public CMenuEntry
{
public:
    /* The item list is for the entry to free */
    CFolderEntry(IShellFolder *Folder, LPITEMIDLIST List) : CMenuEntry(static_cast<UINT>(-1)), m_Folder(Folder), m_List(List) {}

    HRESULT Load(CShellMenuBand *Band, UINT Number);
    INT Compare(const CFolderEntry *Other) const;
    LPCITEMIDLIST List() const { return m_List.m_pData; }

    VOID Describe(SMDATA *About) const override;
    HRESULT GetContextMenu(CShellMenuBand *Band, HWND Window, IContextMenu **Menu) override;
    VOID Run(CShellMenuBand *Band) override;
    VOID OnMark(CShellMenuBand *Band) override { Band->AskOwnerAbout(this, SMC_SFSELECTITEM); }
    VOID OnChosen(CShellMenuBand *Band) override { Band->AskOwnerAbout(this, SMC_PROMOTE); }

protected:
    HRESULT CreateMenu(CShellMenuBand *Band, IShellMenu **Menu) override;

private:
    CComPtr<IShellFolder> m_Folder;
    CComHeapPtr<ITEMIDLIST> m_List;
};

/* The owner can change what the folder says about the item, but every item can be chosen */
HRESULT CFolderEntry::Load(CShellMenuBand *Band, UINT Number)
{
    SMINFO Info = { SMIM_TYPE | SMIM_FLAGS, SMIT_STRING, SMIF_ICON | SMIF_DROPTARGET, -1 };
    LPCITEMIDLIST Item = List();
    SFGAOF Attributes = SFGAO_FOLDER;
    CComHeapPtr<WCHAR> Name;
    STRRET Value = {};
    HRESULT hr = m_Folder->GetDisplayNameOf(Item, SHGDN_NORMAL, &Value);

    if (SUCCEEDED(hr))
        hr = StrRetToStrW(&Value, Item, &Name);
    if (FAILED(hr))
        return hr;
    SetNumber(Number);
    TakeText(Name, FALSE);
    if (SUCCEEDED(m_Folder->GetAttributesOf(1, &Item, &Attributes)) && (Attributes & SFGAO_FOLDER))
        Info.dwFlags |= SMIF_SUBMENU;
    Band->AskOwnerAbout(this, SMC_GETSFINFO, 0, reinterpret_cast<LPARAM>(&Info));
    if (!(Info.dwFlags & SMIF_ICON))
        Info.iIcon = -1;
    else if (Info.iIcon == -1)
        Info.iIcon = SHMapPIDLToSystemImageListIndex(m_Folder, Item, NULL);
    SetLook(Info.iIcon, Info.dwFlags & ~SMIF_DISABLED);
    return S_OK;
}

/* Items that the folder cannot compare keep the order in which they came */
INT CFolderEntry::Compare(const CFolderEntry *Other) const
{
    const HRESULT hr = m_Folder->CompareIDs(0, List(), Other->List());

    return SUCCEEDED(hr) ? static_cast<SHORT>(HRESULT_CODE(hr)) : 0;
}

VOID CFolderEntry::Describe(SMDATA *About) const
{
    About->dwMask = SMDM_SHELLFOLDER;
    About->uId = Number();
    About->pidlItem = m_List.m_pData;
}

/* An item that the owner does not want to start does what it does in its folder */
VOID CFolderEntry::Run(CShellMenuBand *Band)
{
    if (Band->AskOwnerAbout(this, SMC_SFEXEC) == S_FALSE)
        Band->RunItem(m_Folder, List());
}

HRESULT CFolderEntry::GetContextMenu(CShellMenuBand *Band, HWND Window, IContextMenu **Menu)
{
    LPCITEMIDLIST Item = List();

    return m_Folder->GetUIObjectOf(Window, 1, &Item, IID_IContextMenu, NULL, reinterpret_cast<void **>(Menu));
}

/* The owner can have a menu of its own for the item, or send another owner for the one that shows its folder */
HRESULT CFolderEntry::CreateMenu(CShellMenuBand *Band, IShellMenu **Menu)
{
    CComHeapPtr<ITEMIDLIST> Above, Location;
    CComPtr<IShellMenuCallback> Owner;
    CComPtr<IShellFolder> Folder;
    CComPtr<IShellMenu> Created;
    HRESULT hr;

    hr = Band->AskOwnerAbout(this, SMC_GETSFOBJECT, reinterpret_cast<WPARAM>(&IID_IShellMenu), reinterpret_cast<LPARAM>(Menu));
    if (hr == S_OK && *Menu)
        return S_OK;
    *Menu = NULL;
    hr = Band->AskOwnerAbout(this, SMC_GETSFOBJECT, reinterpret_cast<WPARAM>(&IID_IShellMenuCallback), reinterpret_cast<LPARAM>(&Owner));
    if (hr != S_OK || !Owner)
    {
        Owner.Release();
        Band->GetMenuInfo(&Owner, NULL, NULL, NULL);
    }

    hr = m_Folder->BindToObject(List(), NULL, IID_PPV_ARGS(&Folder));
    if (FAILED(hr))
        return hr;
    if (SUCCEEDED(Band->GetShellFolder(NULL, &Above, IID_NULL, NULL)) && Above)
        Location.Attach(ILCombine(Above, List()));
    hr = Band->MakeMenuBelow(this, Owner, ANCESTORDEFAULT, &Created);
    /* TODO: open the key with the order of the items below that of this menu */
    if (SUCCEEDED(hr))
        hr = Created->SetShellFolder(Folder, Location, NULL, SMSET_TOP);
    if (SUCCEEDED(hr))
        *Menu = Created.Detach();
    return hr;
}

CFolderSource::~CFolderSource()
{
    if (m_Key)
        RegCloseKey(m_Key);
}

HRESULT CFolderSource::SetFolder(IShellFolder *Folder, LPCITEMIDLIST Location)
{
    CComHeapPtr<ITEMIDLIST> Copy(Location ? ILClone(Location) : NULL);

    if (Location && !Copy)
        return E_OUTOFMEMORY;
    m_Folder = Folder;
    m_Location.Free();
    m_Location.Attach(Copy.Detach());
    m_Around.Release();
    if (m_Location)
        SHBindToParent(m_Location, IID_PPV_ARGS(&m_Around), NULL);
    return S_OK;
}

HRESULT CFolderSource::GetFolderAround(LPITEMIDLIST *Location, LPITEMIDLIST *Item, IShellFolder **Folder)
{
    CComHeapPtr<ITEMIDLIST> Above, Last;

    if (!m_Around)
        return E_FAIL;
    Above.Attach(ILClone(m_Location));
    Last.Attach(ILClone(ILFindLastID(m_Location)));
    if (!Above || !Last)
        return E_OUTOFMEMORY;
    ILRemoveLastID(Above);
    *Location = Above.Detach();
    *Item = Last.Detach();
    m_Around.p->AddRef();
    *Folder = m_Around;
    return S_OK;
}

VOID CFolderSource::AskForOrder(CShellMenuBand *Band)
{
    CComPtr<IStream> Stream;

    /* TODO: read the order of the items from the stream that the owner hands out */
    Band->AskOwnerAboutFolder(SMC_GETSFOBJECT, reinterpret_cast<WPARAM>(&IID_IStream), reinterpret_cast<LPARAM>(&Stream));
}

/* Each of the two results can be left out */
HRESULT CFolderSource::GetFolder(LPITEMIDLIST *Location, REFIID Interface, void **Folder)
{
    CComHeapPtr<ITEMIDLIST> Copy;
    HRESULT hr = S_OK;

    if (Location)
        *Location = NULL;
    if (Folder)
        *Folder = NULL;
    if (Folder && !m_Folder)
        return E_FAIL;
    if (Location && m_Location)
    {
        Copy.Attach(ILClone(m_Location));
        if (!Copy)
            return E_OUTOFMEMORY;
    }
    if (Folder)
        hr = m_Folder->QueryInterface(Interface, Folder);
    if (Location && SUCCEEDED(hr))
        *Location = Copy.Detach();
    return hr;
}

/* Where an item goes among those that are in order already: behind all that do not come after it */
static INT FindPlace(const CEntryList<CFolderEntry> &Items, const CFolderEntry *Item)
{
    INT First = 0, End = Items.Count();

    while (First < End)
    {
        const INT Middle = First + (End - First) / 2;

        if (Item->Compare(Items[Middle]) < 0)
            End = Middle;
        else
            First = Middle + 1;
    }
    return First;
}

/* Those that the owner wants to see, in their order */
HRESULT CFolderSource::FindItems(CShellMenuBand *Band, HWND Window, CEntryList<CFolderEntry> *Items)
{
    CComPtr<IEnumIDList> List;
    LPITEMIDLIST Next;
    HRESULT hr;

    hr = m_Folder->EnumObjects(Window, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS, &List);
    if (FAILED(hr))
        return hr;
    /* A folder without items may give no list */
    while (List && List->Next(1, &Next, NULL) == S_OK)
    {
        CComPtr<CFolderEntry> Item(new (std::nothrow) CFolderEntry(m_Folder, Next));

        if (!Item)
        {
            ILFree(Next);
            return E_OUTOFMEMORY;
        }
        /* An owner that handles it itself does not want it in the menu */
        if (Band->AskOwnerAbout(Item, SMC_ITEMFOUND) == S_OK)
            continue;
        if (!Items->Insert(FindPlace(*Items, Item), Item))
            return E_OUTOFMEMORY;
    }
    /* FIXME: where the owner wants a new item is not used, and all items are new without an order that somebody kept */
    for (INT i = Items->Count() - 1; i >= 0; i--)
        Band->AskOwnerAbout((*Items)[i], SMC_NEWITEM);
    return S_OK;
}

/* FIXME: the answers of the owner to the notifications without a name are not used */
HRESULT CFolderSource::Collect(CShellMenuBand *Band, HWND Window, CEntryList<CMenuEntry> *Entries)
{
    ULONG Info[0x60 / sizeof(ULONG)] = { 0x60 };
    LONG Order[4] = { 0, -1, 0, 1 };
    CEntryList<CFolderEntry> Items;
    HRESULT hr;

    Band->AskOwnerAboutFolder(SMC_PRIVATE_35);
    Band->AskOwnerAboutFolder(SMC_PRIVATE_13, reinterpret_cast<WPARAM>(Info));
    hr = m_Folder ? FindItems(Band, Window, &Items) : S_FALSE;
    Band->AskOwnerAboutFolder(SMC_PRIVATE_14);
    Band->AskOwnerAboutFolder(SMC_PRIVATE_13);
    for (INT i = 0; SUCCEEDED(hr) && i < Items.Count(); i++)
    {
        hr = Items[i]->Load(Band, i);
        if (SUCCEEDED(hr) && !Entries->Insert(i, Items[i]))
            hr = E_OUTOFMEMORY;
    }
    Band->AskOwnerAboutFolder(SMC_PRIVATE_14);
    AskForOrder(Band);
    Band->AskOwnerAboutFolder(SMC_PRIVATE_18, 0, reinterpret_cast<LPARAM>(Order));

    if (hr == S_OK && !Items.Count())
    {
        CComPtr<CEmptyNotice> Notice(new (std::nothrow) CEmptyNotice());

        hr = Notice ? Notice->Load() : E_OUTOFMEMORY;
        if (SUCCEEDED(hr) && !Entries->Insert(0, Notice))
            hr = E_OUTOFMEMORY;
    }
    return hr;
}
