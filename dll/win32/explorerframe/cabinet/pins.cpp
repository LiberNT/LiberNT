/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Store and accept drops onto Quick access navigation pins
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "cabinet.h"

using ATL::CComHeapPtr;
using ATL::CComPtr;
using ATL::CStringW;

static const WCHAR QuickAccessName[] = L"shell:::{679F85CB-0220-4080-B29B-5540CC05AAB6}";

HRESULT CabinetPins_GetRoot(PIDLIST_ABSOLUTE *root)
{
    return SHParseDisplayName(QuickAccessName, NULL, root, 0, NULL);
}

static HRESULT OpenQuickAccess(PIDLIST_ABSOLUTE *root, IShellFolder **folder, IEnumIDList **entries)
{
    HRESULT hr = CabinetPins_GetRoot(root);
    if (FAILED(hr))
        return hr;
    CComPtr<IShellFolder> desktop;
    hr = SHGetDesktopFolder(&desktop);
    if (SUCCEEDED(hr))
        hr = desktop->BindToObject(*root, NULL, IID_PPV_ARG(IShellFolder, folder));
    if (SUCCEEDED(hr))
        hr = (*folder)->EnumObjects(NULL, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS, entries);
    return hr;
}

static HRESULT GetPinPath(PCIDLIST_ABSOLUTE root, IShellFolder *folder, PCUITEMID_CHILD entry, PWSTR *path)
{
    CComPtr<IShellItem> item;
    HRESULT hr = SHCreateItemWithParent(root, folder, entry, IID_PPV_ARG(IShellItem, &item));
    return SUCCEEDED(hr) ? item->GetDisplayName(SIGDN_FILESYSPATH, path) : hr;
}

HRESULT CabinetPins_Read(CabinetPinKeys &keys)
{
    CComHeapPtr<ITEMIDLIST> root;
    CComPtr<IShellFolder> folder;
    CComPtr<IEnumIDList> entries;
    HRESULT hr = OpenQuickAccess(&root, &folder, &entries);
    if (FAILED(hr) || !entries)
        return hr;

    PITEMID_CHILD entry;
    while ((hr = entries->Next(1, &entry, NULL)) == S_OK)
    {
        CComHeapPtr<ITEMIDLIST> current(entry);
        CComHeapPtr<WCHAR> path;
        if (SUCCEEDED(GetPinPath(root, folder, current, &path)) && !keys.Add(static_cast<PCWSTR>(path)))
            return E_OUTOFMEMORY;
    }
    return FAILED(hr) ? hr : S_OK;
}

HRESULT CabinetPins_OpenItem(PCWSTR path, IShellItem **item)
{
    return SHCreateItemFromParsingName(path, NULL, IID_PPV_ARG(IShellItem, item));
}

static bool SamePath(PCWSTR first, PCWSTR second)
{
    return CompareStringOrdinal(first, -1, second, -1, TRUE) == CSTR_EQUAL;
}

HRESULT CabinetPins_Insert(const CabinetPinKeys &folders, PCWSTR before)
{
    CabinetPinKeys pins;
    HRESULT hr = CabinetPins_Read(pins);
    if (FAILED(hr))
        return hr;

    hr = S_FALSE;
    for (int i = 0; i < folders.GetSize(); ++i)
    {
        bool found = false;
        for (int j = 0; !found && j < pins.GetSize(); ++j)
            found = SamePath(pins[j], folders[i]);
        if (found)
            continue;

        CComHeapPtr<ITEMIDLIST> item;
        hr = SHParseDisplayName(folders[i], NULL, &item, 0, NULL);
        if (FAILED(hr))
            return hr;

        SHELLEXECUTEINFOW command = { sizeof(command) };
        command.fMask = SEE_MASK_IDLIST | SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
        command.lpIDList = item;
        command.lpVerb = L"pintohome";
        command.lpParameters = before;
        command.nShow = SW_SHOWNORMAL;
        if (!ShellExecuteExW(&command))
            return HRESULT_FROM_WIN32(GetLastError());
        hr = S_OK;
    }
    return hr;
}

HRESULT CabinetPins_Remove(HWND window, PCWSTR key)
{
    CComHeapPtr<ITEMIDLIST> root;
    CComPtr<IShellFolder> folder;
    CComPtr<IEnumIDList> entries;
    HRESULT hr = OpenQuickAccess(&root, &folder, &entries);
    if (FAILED(hr) || !entries)
        return hr;

    PITEMID_CHILD entry;
    while ((hr = entries->Next(1, &entry, NULL)) == S_OK)
    {
        CComHeapPtr<ITEMIDLIST> current(entry);
        CComHeapPtr<WCHAR> path;
        if (FAILED(GetPinPath(root, folder, entry, &path)) || !SamePath(path, key))
            continue;

        CComPtr<IContextMenu> menu;
        PCUITEMID_CHILD child = entry;
        hr = folder->GetUIObjectOf(window, 1, &child, IID_IContextMenu, NULL, reinterpret_cast<void **>(&menu));
        if (FAILED(hr))
            return hr;
        HMENU popup = CreatePopupMenu();
        if (!popup)
            return HRESULT_FROM_WIN32(GetLastError());
        hr = menu->QueryContextMenu(popup, 0, 1, 0x7fff, CMF_NORMAL);
        if (SUCCEEDED(hr))
        {
            CMINVOKECOMMANDINFO command = { sizeof(command) };
            command.fMask = CMIC_MASK_NOASYNC;
            command.hwnd = window;
            command.lpVerb = "unpinfromhome";
            command.nShow = SW_SHOWNORMAL;
            hr = menu->InvokeCommand(&command);
        }
        DestroyMenu(popup);
        return hr;
    }
    return hr;
}

static HRESULT ReadDropFolders(IDataObject *data, CabinetPinKeys &folders)
{
    CComPtr<IShellItemArray> items;
    HRESULT hr = SHCreateShellItemArrayFromDataObject(data, IID_PPV_ARG(IShellItemArray, &items));
    if (FAILED(hr))
        return hr;

    DWORD count;
    hr = items->GetCount(&count);
    if (FAILED(hr) || !count)
        return FAILED(hr) ? hr : E_INVALIDARG;
    for (DWORD i = 0; i < count; ++i)
    {
        CComPtr<IShellItem> item;
        SFGAOF attributes = 0;
        CComHeapPtr<WCHAR> path;
        hr = items->GetItemAt(i, &item);
        if (SUCCEEDED(hr))
            hr = item->GetAttributes(SFGAO_FOLDER | SFGAO_FILESYSTEM, &attributes);
        if (FAILED(hr))
            return hr;
        if ((attributes & (SFGAO_FOLDER | SFGAO_FILESYSTEM)) != (SFGAO_FOLDER | SFGAO_FILESYSTEM))
            return HRESULT_FROM_WIN32(ERROR_DIRECTORY);
        hr = item->GetDisplayName(SIGDN_FILESYSPATH, &path);
        if (FAILED(hr))
            return hr;
        if (!*path)
            return E_INVALIDARG;
        if (!folders.Add(static_cast<PWSTR>(path)))
            return E_OUTOFMEMORY;
    }
    return S_OK;
}

class CCabinetPinDropTarget final : public IDropTarget
{
public:
    CCabinetPinDropTarget(CCabinetWindow *window, HWND tree) : m_Window(window), m_Tree(tree) {}

    void Detach()
    {
        Clear();
        m_Window = NULL;
        m_Tree = NULL;
    }

    STDMETHODIMP QueryInterface(REFIID iid, void **object) override
    {
        if (!object)
            return E_POINTER;
        *object = NULL;
        if (!IsEqualIID(iid, IID_IUnknown) && !IsEqualIID(iid, IID_IDropTarget))
            return E_NOINTERFACE;
        *object = static_cast<IDropTarget *>(this);
        AddRef();
        return S_OK;
    }

    STDMETHODIMP_(ULONG) AddRef() override
    {
        return InterlockedIncrement(&m_Ref);
    }

    STDMETHODIMP_(ULONG) Release() override
    {
        ULONG ref = InterlockedDecrement(&m_Ref);
        if (!ref)
            delete this;
        return ref;
    }

    STDMETHODIMP DragEnter(IDataObject *data, DWORD keys, POINTL point, DWORD *effect) override
    {
        Clear();
        if (m_Window && data && effect && (*effect & DROPEFFECT_LINK) && !(keys & MK_RBUTTON) &&
            FAILED(ReadDropFolders(data, m_Folders)))
            m_Folders.RemoveAll();
        return DragOver(0, point, effect);
    }

    STDMETHODIMP DragOver(DWORD, POINTL point, DWORD *effect) override
    {
        if (!effect)
            return E_POINTER;
        POINT screen = { point.x, point.y };
        int index = m_Window && m_Folders.GetSize() && (*effect & DROPEFFECT_LINK) ?
                    m_Window->NavigationPinSlot(m_Tree, screen) : -1;
        if (index < 0 && m_Tree)
            TreeView_SetInsertMark(m_Tree, NULL, FALSE);
        *effect = index >= 0 ? DROPEFFECT_LINK : DROPEFFECT_NONE;
        return S_OK;
    }

    STDMETHODIMP DragLeave() override
    {
        Clear();
        return S_OK;
    }

    STDMETHODIMP Drop(IDataObject *, DWORD keys, POINTL point, DWORD *effect) override
    {
        if (!effect)
            return E_POINTER;
        POINT screen = { point.x, point.y };
        int index = m_Window && m_Folders.GetSize() && (*effect & DROPEFFECT_LINK) && !(keys & MK_RBUTTON) ?
                    m_Window->NavigationPinSlot(m_Tree, screen) : -1;
        HRESULT hr = index >= 0 ? m_Window->InsertNavigationPins(m_Folders, index) : S_FALSE;
        *effect = hr == S_OK ? DROPEFFECT_LINK : DROPEFFECT_NONE;
        Clear();
        return FAILED(hr) ? hr : S_OK;
    }

private:
    void Clear()
    {
        if (m_Tree)
            TreeView_SetInsertMark(m_Tree, NULL, FALSE);
        m_Folders.RemoveAll();
    }

    LONG m_Ref = 1;
    CCabinetWindow *m_Window;
    HWND m_Tree;
    CabinetPinKeys m_Folders;
};

IDropTarget *CabinetPins_CreateTarget(CCabinetWindow *window, HWND tree)
{
    return new CCabinetPinDropTarget(window, tree);
}

void CabinetPins_DetachTarget(IDropTarget *target)
{
    static_cast<CCabinetPinDropTarget *>(target)->Detach();
}
