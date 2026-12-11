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

static const WCHAR PinsKey[] = L"Software\\LiberNT\\Explorer";
static const WCHAR PinsValue[] = L"NavigationPins";
static const KNOWNFOLDERID *const DefaultFolders[] =
{
    &FOLDERID_Desktop, &FOLDERID_Downloads, &FOLDERID_Documents, &FOLDERID_Pictures,
    &FOLDERID_Music, &FOLDERID_Videos
};

static int DefaultFolderIndex(PCWSTR key)
{
    if (key[0] == L'@' && key[1] >= L'0' && key[1] < L'0' + ARRAYSIZE(DefaultFolders) && !key[2])
        return key[1] - L'0';
    return -1;
}

BOOL CabinetPins_IsDefault(PCWSTR key)
{
    return DefaultFolderIndex(key) >= 0;
}

HRESULT CabinetPins_Defaults(CabinetPinKeys &keys)
{
    WCHAR token[] = L"@0";
    for (UINT i = 0; i < ARRAYSIZE(DefaultFolders); ++i)
    {
        token[1] = L'0' + i;
        if (!keys.Add(token))
            return E_OUTOFMEMORY;
    }
    return S_OK;
}

static BOOL ValidFolderKey(PCWSTR key)
{
    return PathIsUNCW(key) ||
           (PathGetDriveNumberW(key) >= 0 && (key[2] == L'\\' || key[2] == L'/'));
}

HRESULT CabinetPins_OpenItem(PCWSTR key, IShellItem **item)
{
    int index = DefaultFolderIndex(key);
    if (index >= 0)
        return SHGetKnownFolderItem(*DefaultFolders[index], KF_FLAG_DEFAULT, NULL, IID_PPV_ARG(IShellItem, item));
    if (!ValidFolderKey(key))
        return E_INVALIDARG;

    CComPtr<IShellItem> folder;
    HRESULT hr = SHCreateItemFromParsingName(key, NULL, IID_PPV_ARG(IShellItem, &folder));
    if (FAILED(hr))
        return hr;
    SFGAOF attributes = 0;
    hr = folder->GetAttributes(SFGAO_FOLDER | SFGAO_FILESYSTEM, &attributes);
    if (FAILED(hr))
        return hr;
    if ((attributes & (SFGAO_FOLDER | SFGAO_FILESYSTEM)) != (SFGAO_FOLDER | SFGAO_FILESYSTEM))
        return HRESULT_FROM_WIN32(ERROR_DIRECTORY);
    *item = folder.Detach();
    return S_OK;
}

HRESULT CabinetPins_Read(CabinetPinKeys &keys)
{
    DWORD bytes = 0;
    LONG error = RegGetValueW(HKEY_CURRENT_USER, PinsKey, PinsValue, RRF_RT_REG_MULTI_SZ, NULL, NULL, &bytes);
    if (error == ERROR_FILE_NOT_FOUND)
        return CabinetPins_Defaults(keys);
    if (error != ERROR_SUCCESS)
        return HRESULT_FROM_WIN32(error);
    if (bytes > MAXDWORD - 2 * sizeof(WCHAR) || bytes % sizeof(WCHAR))
        return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);

    CComHeapPtr<WCHAR> buffer;
    bytes += 2 * sizeof(WCHAR);
    if (!buffer.AllocateBytes(bytes))
        return E_OUTOFMEMORY;
    ZeroMemory(buffer, bytes);
    error = RegGetValueW(HKEY_CURRENT_USER, PinsKey, PinsValue, RRF_RT_REG_MULTI_SZ, NULL, buffer, &bytes);
    if (error != ERROR_SUCCESS)
        return HRESULT_FROM_WIN32(error);

    for (PCWSTR key = buffer; *key; key += lstrlenW(key) + 1)
    {
        if (!CabinetPins_IsDefault(key) && !ValidFolderKey(key))
            return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        if (!keys.Add(key))
            return E_OUTOFMEMORY;
    }
    return S_OK;
}

static BOOL SameKey(PCWSTR first, PCWSTR second)
{
    return CompareStringOrdinal(first, -1, second, -1, TRUE) == CSTR_EQUAL;
}

static BOOL MatchesFolder(PCWSTR key, PCWSTR path)
{
    int index = DefaultFolderIndex(key);
    if (index < 0)
        return SameKey(key, path);
    CComHeapPtr<WCHAR> defaultPath;
    return SUCCEEDED(SHGetKnownFolderPath(*DefaultFolders[index], KF_FLAG_DONT_VERIFY, NULL, &defaultPath)) &&
           SameKey(defaultPath, path);
}

static HRESULT WritePins(const CabinetPinKeys &keys)
{
    size_t length = keys.GetSize() ? 1 : 2;
    for (int i = 0; i < keys.GetSize(); ++i)
    {
        size_t chars = static_cast<size_t>(keys[i].GetLength()) + 1;
        if (chars > MAXDWORD / sizeof(WCHAR) - length)
            return HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
        length += chars;
    }
    DWORD bytes = static_cast<DWORD>(length * sizeof(WCHAR));
    CComHeapPtr<WCHAR> buffer;
    if (!buffer.AllocateBytes(bytes))
        return E_OUTOFMEMORY;

    PWSTR output = buffer;
    for (int i = 0; i < keys.GetSize(); ++i)
    {
        size_t chars = static_cast<size_t>(keys[i].GetLength()) + 1;
        CopyMemory(output, keys[i].GetString(), chars * sizeof(WCHAR));
        output += chars;
    }
    *output++ = UNICODE_NULL;
    if (!keys.GetSize())
        *output = UNICODE_NULL;

    return HRESULT_FROM_WIN32(RegSetKeyValueW(HKEY_CURRENT_USER, PinsKey, PinsValue,
                                             REG_MULTI_SZ, buffer, bytes));
}

static HRESULT InsertPins(const CabinetPinKeys &folders, PCWSTR before)
{
    CabinetPinKeys keys, added, updated;
    HRESULT hr = CabinetPins_Read(keys);
    if (FAILED(hr))
        return hr;

    int index = keys.GetSize();
    for (int i = 0; before && i < keys.GetSize(); ++i)
    {
        if (SameKey(keys[i], before))
        {
            index = i;
            break;
        }
    }
    for (int i = 0; i < folders.GetSize(); ++i)
    {
        bool exists = false;
        for (int j = 0; !exists && j < keys.GetSize(); ++j)
            exists = MatchesFolder(keys[j], folders[i]);
        for (int j = 0; !exists && j < added.GetSize(); ++j)
            exists = SameKey(added[j], folders[i]);
        if (!exists && !added.Add(folders[i]))
            return E_OUTOFMEMORY;
    }
    if (!added.GetSize())
        return S_FALSE;
    for (int i = 0; i < index; ++i)
        if (!updated.Add(keys[i]))
            return E_OUTOFMEMORY;
    for (int i = 0; i < added.GetSize(); ++i)
        if (!updated.Add(added[i]))
            return E_OUTOFMEMORY;
    for (int i = index; i < keys.GetSize(); ++i)
        if (!updated.Add(keys[i]))
            return E_OUTOFMEMORY;

    return WritePins(updated);
}

static HRESULT RemovePin(PCWSTR key)
{
    if (CabinetPins_IsDefault(key))
        return S_FALSE;

    CabinetPinKeys keys;
    HRESULT hr = CabinetPins_Read(keys);
    if (FAILED(hr))
        return hr;
    for (int i = 0; i < keys.GetSize(); ++i)
    {
        if (SameKey(keys[i], key))
        {
            keys.RemoveAt(i);
            return WritePins(keys);
        }
    }
    return S_FALSE;
}

UINT CabinetPins_ChangeMessage()
{
    static const UINT message = RegisterWindowMessageW(L"LiberNT.Explorer.NavigationPinsChanged");
    return message;
}

static BOOL CALLBACK NotifyPinChange(HWND window, LPARAM message)
{
    WCHAR cls[32];
    if (GetClassNameW(window, cls, ARRAYSIZE(cls)) && !wcscmp(cls, CABINET_CLASS))
        PostMessageW(window, static_cast<UINT>(message), 0, 0);
    return TRUE;
}

static HRESULT UpdatePins(const CabinetPinKeys *folders, PCWSTR key)
{
    HANDLE mutex = CreateMutexW(NULL, FALSE, L"Local\\LiberNT.Explorer.NavigationPins");
    if (!mutex)
        return HRESULT_FROM_WIN32(GetLastError());
    DWORD wait = WaitForSingleObject(mutex, INFINITE);
    HRESULT hr;
    if (wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED)
    {
        hr = folders ? InsertPins(*folders, key) : RemovePin(key);
        ReleaseMutex(mutex);
    }
    else
    {
        hr = HRESULT_FROM_WIN32(GetLastError());
    }
    CloseHandle(mutex);
    if (hr == S_OK && CabinetPins_ChangeMessage())
        EnumWindows(NotifyPinChange, CabinetPins_ChangeMessage());

    return hr;
}

HRESULT CabinetPins_Insert(const CabinetPinKeys &folders, PCWSTR before)
{
    return UpdatePins(&folders, before);
}

HRESULT CabinetPins_Remove(PCWSTR key)
{
    return UpdatePins(NULL, key);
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
        if (!ValidFolderKey(path))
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
