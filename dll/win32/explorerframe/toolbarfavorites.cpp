/*
 * PROJECT:     LiberNT file explorer frame
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the menu band of the internet toolbar asks for its menus, above all the favorites
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static HRESULT OpenSpecialFolder(int Id, IShellFolder **Folder, LPITEMIDLIST *Item)
{
    CComPtr<IShellFolder> Desktop;
    CComHeapPtr<ITEMIDLIST> Location;
    HRESULT hr;

    hr = SHGetSpecialFolderLocation(NULL, Id, &Location);
    if (SUCCEEDED(hr))
        hr = SHGetDesktopFolder(&Desktop);
    if (SUCCEEDED(hr))
        hr = Desktop->BindToObject(Location, NULL, IID_PPV_ARG(IShellFolder, Folder));
    if (SUCCEEDED(hr))
        *Item = Location.Detach();
    return hr;
}

static HRESULT MergeFolders(IShellFolder *User, LPCITEMIDLIST UserItem, IShellFolder *Common, LPCITEMIDLIST CommonItem,
                            IShellFolder **Folder)
{
    CComPtr<IAugmentedShellFolder> Merged;
    HRESULT hr;

    hr = CMergedFolder_CreateInstance(IID_PPV_ARG(IAugmentedShellFolder, &Merged));
    if (SUCCEEDED(hr))
        hr = Merged->AddNameSpace(NULL, User, UserItem, 0xFF00, 0);
    if (SUCCEEDED(hr))
        hr = Merged->AddNameSpace(NULL, Common, CommonItem, 0, 0);
    return FAILED(hr) ? hr : Merged->QueryInterface(IID_PPV_ARG(IShellFolder, Folder));
}

/* The favorites of the user and of all users as one folder, or the one of them that there is */
static HRESULT OpenFavorites(IShellFolder **Folder, LPITEMIDLIST *Item)
{
    CComPtr<IShellFolder> User, Common;
    CComHeapPtr<ITEMIDLIST> UserItem, CommonItem;
    HRESULT hr = OpenSpecialFolder(CSIDL_FAVORITES, &User, &UserItem);

    if (FAILED(OpenSpecialFolder(CSIDL_COMMON_FAVORITES, &Common, &CommonItem)) && FAILED(hr))
        return hr;
    if (!User)
    {
        *Folder = Common.Detach();
        *Item = CommonItem.Detach();
        return S_OK;
    }
    if (!Common || FAILED(MergeFolders(User, UserItem, Common, CommonItem, Folder)))
        *Folder = User.Detach();
    *Item = UserItem.Detach();
    return S_OK;
}

HRESULT CToolbarMenuCallback::CreateFavorites(IShellMenu **Menu)
{
    CComPtr<IShellMenu> Favorites;
    CComPtr<IShellFolder> Folder;
    CComHeapPtr<ITEMIDLIST> Item;
    HKEY Order = NULL;
    HRESULT hr;

    hr = CMenuBand_CreateInstance(IID_PPV_ARG(IShellMenu, &Favorites));
    if (SUCCEEDED(hr))
        hr = Favorites->Initialize(this, FCIDM_MENU_FAVORITES, ANCESTORDEFAULT, SMINIT_VERTICAL | SMINIT_CACHED);
    if (SUCCEEDED(hr))
        hr = OpenFavorites(&Folder, &Item);
    if (FAILED(hr))
        return hr;

    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\MenuOrder\\Favorites",
                        0, NULL, 0, KEY_READ | KEY_WRITE, NULL, &Order, NULL) != ERROR_SUCCESS)
        Order = NULL;
    /* The menu takes the key */
    hr = Favorites->SetShellFolder(Folder, Item, Order, SMSET_BOTTOM | SMINIT_CACHED | SMINV_ID);
    if (SUCCEEDED(hr))
        *Menu = Favorites.Detach();
    else if (Order)
        RegCloseKey(Order);
    return hr;
}

HRESULT CToolbarMenuCallback::GetFavorites(LPSMDATA Data, void **Object)
{
    CComPtr<IShellMenu> Parent;
    MENUITEMINFOW Info = { sizeof(Info), MIIM_SUBMENU };
    HMENU Menu = NULL;
    HWND Owner = NULL;
    HRESULT hr;

    hr = Data->punk ? Data->punk->QueryInterface(IID_PPV_ARG(IShellMenu, &Parent)) : E_FAIL;
    if (SUCCEEDED(hr))
        hr = Parent->GetMenu(&Menu, &Owner, NULL);
    if (FAILED(hr))
        return hr;
    if (!GetMenuItemInfoW(Menu, FCIDM_MENU_FAVORITES, FALSE, &Info) || !Info.hSubMenu)
        return E_FAIL;

    if (!m_Favorites)
        hr = CreateFavorites(&m_Favorites);
    if (FAILED(hr))
        return hr;
    /* The folder's items take the place of the entry that says there are none */
    DeleteMenu(Info.hSubMenu, IDM_FAVORITES_EMPTY, MF_BYCOMMAND);
    hr = m_Favorites->SetMenu(Info.hSubMenu, Owner, SMSET_TOP | SMSET_DONTOWN);
    return FAILED(hr) ? hr : m_Favorites->QueryInterface(IID_IShellMenu, Object);
}

HRESULT STDMETHODCALLTYPE CToolbarMenuCallback::CallbackSM(LPSMDATA Data, UINT Message, WPARAM wParam, LPARAM lParam)
{
    SMINFO *Info;

    switch (Message)
    {
        case SMC_GETINFO:
            Info = reinterpret_cast<SMINFO *>(lParam);
            if (Info->dwMask & SMIM_FLAGS)
                Info->dwFlags |= Data->uId == FCIDM_MENU_FAVORITES ? SMIF_DROPCASCADE : SMIF_TRACKPOPUP;
            if (Info->dwMask & SMIM_ICON)
                Info->iIcon = -1;
            return S_OK;

        case SMC_GETOBJECT:
            if (Data->uId != FCIDM_MENU_FAVORITES || !IsEqualIID(*reinterpret_cast<IID *>(wParam), IID_IShellMenu))
                return E_FAIL;
            return GetFavorites(Data, reinterpret_cast<void **>(lParam));

        case SMC_EXEC:
            PostMessageW(Data->hwnd, WM_COMMAND, Data->uId, 0);
            break;

        case SMC_SFEXEC:
            SHInvokeDefaultCommand(Data->hwnd, Data->psf, Data->pidlItem);
            break;

        default:
            break;
    }
    return S_FALSE;
}
