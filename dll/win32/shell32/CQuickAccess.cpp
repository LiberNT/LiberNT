/*
 * PROJECT:     LiberNT Shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Quick Access folder pins and shell verbs
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "precomp.h"

using ATL::CStringW;

typedef ATL::CSimpleArray<CStringW> PinPaths;

static const WCHAR PinsKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Quick Access";
static const WCHAR PinsValue[] = L"PinnedFolders";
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

static BOOL IsDefaultPin(PCWSTR key)
{
    return DefaultFolderIndex(key) >= 0;
}

static HRESULT DefaultPins(PinPaths &keys)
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

static HRESULT OpenPin(PCWSTR key, IShellItem **item)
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

static HRESULT ReadPins(PinPaths &keys)
{
    DWORD bytes = 0;
    LONG error = RegGetValueW(HKEY_CURRENT_USER, PinsKey, PinsValue, RRF_RT_REG_MULTI_SZ, NULL, NULL, &bytes);
    if (error == ERROR_FILE_NOT_FOUND)
        return DefaultPins(keys);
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
        if (!IsDefaultPin(key) && !ValidFolderKey(key))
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

static HRESULT WritePins(const PinPaths &keys)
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

static HRESULT InsertPins(const PinPaths &folders, PCWSTR before)
{
    PinPaths keys, added, updated;
    HRESULT hr = ReadPins(keys);
    if (FAILED(hr))
        return hr;

    int index = keys.GetSize();
    for (int i = 0; before && i < keys.GetSize(); ++i)
    {
        if (MatchesFolder(keys[i], before))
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

static HRESULT RemovePins(const PinPaths &paths)
{
    PinPaths keys;
    HRESULT hr = ReadPins(keys);
    if (FAILED(hr))
        return hr;

    int previousCount = keys.GetSize();
    for (int i = keys.GetSize() - 1; i >= 0; --i)
    {
        for (int j = 0; j < paths.GetSize(); ++j)
        {
            if (MatchesFolder(keys[i], paths[j]))
            {
                keys.RemoveAt(i);
                break;
            }
        }
    }
    return keys.GetSize() == previousCount ? S_FALSE : WritePins(keys);
}

static const WCHAR QuickAccessParsingName[] = L"::{679F85CB-0220-4080-B29B-5540CC05AAB6}";
extern const CLSID CLSID_QuickAccessCommand =
    { 0x20bc65c4, 0xc300, 0x43de, { 0x8c, 0xaf, 0x25, 0x47, 0x9b, 0xa1, 0xf7, 0x68 } };

static HRESULT OpenFolderItem(PCWSTR path, IShellItem **item)
{
    return SHCreateItemFromParsingName(path, NULL, IID_PPV_ARG(IShellItem, item));
}

static HRESULT UpdatePins(const PinPaths &paths, bool unpin, PCWSTR before)
{
    HANDLE mutex = CreateMutexW(NULL, FALSE, L"Local\\LiberNT.Shell.QuickAccess");
    if (!mutex)
        return HRESULT_FROM_WIN32(GetLastError());
    DWORD wait = WaitForSingleObject(mutex, INFINITE);
    HRESULT hr = S_FALSE;
    if (wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED)
    {
        hr = unpin ? RemovePins(paths) : InsertPins(paths, before);
        ReleaseMutex(mutex);
    }
    else
    {
        hr = HRESULT_FROM_WIN32(GetLastError());
    }
    CloseHandle(mutex);
    if (hr == S_OK)
    {
        CComHeapPtr<ITEMIDLIST> root;
        if (SUCCEEDED(SHParseDisplayName(QuickAccessParsingName, NULL, &root, 0, NULL)))
            SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_IDLIST, root, NULL);
    }
    return hr;
}

static PCWSTR PathFromPidl(PCUIDLIST_RELATIVE pidl)
{
    if (!pidl)
        return NULL;
    USHORT itemSize = pidl->mkid.cb;
    if (itemSize < sizeof(USHORT) + sizeof(WCHAR) || itemSize % sizeof(WCHAR))
        return NULL;

    PCWSTR path = reinterpret_cast<PCWSTR>(pidl->mkid.abID);
    size_t length = (itemSize - sizeof(USHORT)) / sizeof(WCHAR);
    if (path[length - 1] || wcsnlen(path, length) != length - 1 || !ValidFolderKey(path))
        return NULL;
    return path;
}

static HRESULT CreatePinPidl(PCWSTR path, PITEMID_CHILD *pidl)
{
    size_t characters = wcslen(path) + 1;
    if (characters > (MAXUSHORT - sizeof(USHORT)) / sizeof(WCHAR))
        return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);

    USHORT itemSize = static_cast<USHORT>(sizeof(USHORT) + characters * sizeof(WCHAR));
    *pidl = static_cast<PITEMID_CHILD>(CoTaskMemAlloc(itemSize + sizeof(USHORT)));
    if (!*pidl)
        return E_OUTOFMEMORY;

    (*pidl)->mkid.cb = itemSize;
    CopyMemory((*pidl)->mkid.abID, path, characters * sizeof(WCHAR));
    ILGetNext(*pidl)->mkid.cb = 0;
    return S_OK;
}

HRESULT WINAPI CQuickAccessFolder::GetClassID(CLSID *clsid)
{
    *clsid = CLSID_QuickAccess;
    return S_OK;
}

HRESULT WINAPI CQuickAccessFolder::Initialize(PCIDLIST_ABSOLUTE pidl)
{
    CComHeapPtr<ITEMIDLIST> root(ILClone(pidl));
    if (!root)
        return E_OUTOFMEMORY;
    m_Root.Free();
    m_Root.Attach(root.Detach());
    return S_OK;
}

HRESULT WINAPI CQuickAccessFolder::GetCurFolder(PIDLIST_ABSOLUTE *pidl)
{
    *pidl = m_Root ? ILClone(m_Root) : NULL;
    return !m_Root || *pidl ? S_OK : E_OUTOFMEMORY;
}

HRESULT WINAPI CQuickAccessFolder::ParseDisplayName(HWND hwnd, IBindCtx *context, PWSTR name, ULONG *eaten,
                                                    PIDLIST_RELATIVE *pidl, ULONG *attributes)
{
    *pidl = NULL;
    if (!name || !ValidFolderKey(name))
        return E_INVALIDARG;

    CComPtr<IShellItem> item;
    HRESULT hr = OpenPin(name, &item);
    if (FAILED(hr))
        return hr;
    if (attributes && *attributes)
    {
        hr = item->GetAttributes(*attributes, attributes);
        if (FAILED(hr))
            return hr;
    }
    hr = CreatePinPidl(name, pidl);
    if (SUCCEEDED(hr) && eaten)
        *eaten = wcslen(name);
    return hr;
}

HRESULT WINAPI CQuickAccessFolder::EnumObjects(HWND hwnd, SHCONTF flags, IEnumIDList **items)
{
    *items = NULL;
    CComPtr<CEnumIDListBase> entries;
    HRESULT hr = ShellObjectCreator<CEnumIDListBase>(entries);
    if (FAILED(hr))
        return hr;

    if (flags & SHCONTF_FOLDERS)
    {
        PinPaths paths;
        hr = ReadPins(paths);
        if (FAILED(hr))
            return hr;
        for (int i = 0; i < paths.GetSize(); ++i)
        {
            CComPtr<IShellItem> folder;
            CComHeapPtr<WCHAR> path;
            if (FAILED(OpenPin(paths[i], &folder)) || FAILED(folder->GetDisplayName(SIGDN_FILESYSPATH, &path)))
                continue;

            CComHeapPtr<ITEMIDLIST> child;
            hr = CreatePinPidl(path, &child);
            if (FAILED(hr))
                return hr;
            if (!entries->AddToEnumList(child))
                return E_OUTOFMEMORY;
            child.Detach();
        }
    }
    *items = entries.Detach();
    return S_OK;
}

HRESULT WINAPI CQuickAccessFolder::BindToObject(PCUIDLIST_RELATIVE pidl, IBindCtx *context, REFIID iid,
                                               void **object)
{
    *object = NULL;
    PCWSTR path = PathFromPidl(pidl);
    if (!path)
        return E_INVALIDARG;

    CComHeapPtr<ITEMIDLIST> target;
    HRESULT hr = SHParseDisplayName(path, context, &target, 0, NULL);
    if (FAILED(hr))
        return hr;
    PCUIDLIST_RELATIVE remainder = ILGetNext(pidl);
    if (!remainder->mkid.cb)
        return SHBindToObject(NULL, target, context, iid, object);

    CComHeapPtr<ITEMIDLIST> descendant(ILCombine(target, remainder));
    return descendant ? SHBindToObject(NULL, descendant, context, iid, object) : E_OUTOFMEMORY;
}

HRESULT WINAPI CQuickAccessFolder::BindToStorage(PCUIDLIST_RELATIVE pidl, IBindCtx *context, REFIID iid,
                                                void **object)
{
    *object = NULL;
    return E_NOINTERFACE;
}

HRESULT WINAPI CQuickAccessFolder::CompareIDs(LPARAM column, PCUIDLIST_RELATIVE first, PCUIDLIST_RELATIVE second)
{
    PCWSTR path1 = PathFromPidl(first), path2 = PathFromPidl(second);
    if (!path1 || !path2)
        return E_INVALIDARG;
    int order = CompareStringOrdinal(path1, -1, path2, -1, TRUE);
    return order ? MAKE_COMPARE_HRESULT(order - CSTR_EQUAL) : HRESULT_FROM_WIN32(GetLastError());
}

HRESULT WINAPI CQuickAccessFolder::CreateViewObject(HWND hwnd, REFIID iid, void **object)
{
    *object = NULL;
    if (!IsEqualIID(iid, IID_IShellView))
        return E_NOINTERFACE;

    SFV_CREATE create = { sizeof(create), this };
    return SHCreateShellFolderView(&create, reinterpret_cast<IShellView **>(object));
}

HRESULT WINAPI CQuickAccessFolder::GetAttributesOf(UINT count, PCUITEMID_CHILD_ARRAY pidls, SFGAOF *attributes)
{
    if (!attributes)
        return E_POINTER;
    if (!count)
        *attributes &= SFGAO_FOLDER | SFGAO_HASSUBFOLDER | SFGAO_BROWSABLE | SFGAO_NONENUMERATED;

    for (UINT i = 0; i < count; ++i)
    {
        PCWSTR path = PathFromPidl(pidls[i]);
        if (!path)
            return E_INVALIDARG;
        CComPtr<IShellItem> item;
        HRESULT hr = OpenFolderItem(path, &item);
        if (SUCCEEDED(hr))
            hr = item->GetAttributes(*attributes, attributes);
        if (FAILED(hr))
            return hr;
    }
    *attributes &= ~(SFGAO_CANRENAME | SFGAO_CANDELETE | SFGAO_CANMOVE);
    return S_OK;
}

HRESULT WINAPI CQuickAccessFolder::GetUIObjectOf(HWND hwnd, UINT count, PCUITEMID_CHILD_ARRAY pidls,
                                                REFIID iid, UINT *reserved, void **object)
{
    *object = NULL;
    if (!count)
        return E_INVALIDARG;
    if (IsEqualIID(iid, IID_IContextMenu))
    {
        CRegKey key;
        LONG error = key.Open(HKEY_CLASSES_ROOT, L"Folder", KEY_READ);
        if (error != ERROR_SUCCESS)
            return HRESULT_FROM_WIN32(error);
        HKEY keys[] = { key };
        DEFCONTEXTMENU menu = { hwnd, NULL, m_Root, this, count, pidls, NULL, ARRAYSIZE(keys), keys };
        return SHCreateDefaultContextMenu(&menu, iid, object);
    }
    if (IsEqualIID(iid, IID_IDataObject))
        return SHCreateDataObject(m_Root, count, pidls, NULL, iid, object);
    if (count != 1)
        return E_NOINTERFACE;

    PCWSTR path = PathFromPidl(pidls[0]);
    if (!path)
        return E_INVALIDARG;
    CComHeapPtr<ITEMIDLIST> target;
    CComPtr<IShellFolder> parent;
    PCUITEMID_CHILD child;
    HRESULT hr = SHParseDisplayName(path, NULL, &target, 0, NULL);
    if (SUCCEEDED(hr))
        hr = SHBindToParent(target, IID_PPV_ARG(IShellFolder, &parent), &child);
    return SUCCEEDED(hr) ? parent->GetUIObjectOf(hwnd, 1, &child, iid, reserved, object) : hr;
}

HRESULT WINAPI CQuickAccessFolder::GetDisplayNameOf(PCUITEMID_CHILD pidl, SHGDNF flags, STRRET *name)
{
    PCWSTR path = PathFromPidl(pidl);
    if (!path)
        return E_INVALIDARG;

    name->uType = STRRET_WSTR;
    if (flags & SHGDN_FORPARSING)
        return SHStrDupW(path, &name->pOleStr);

    CComPtr<IShellItem> item;
    HRESULT hr = OpenFolderItem(path, &item);
    return SUCCEEDED(hr) ? item->GetDisplayName(SIGDN_NORMALDISPLAY, &name->pOleStr) : hr;
}

HRESULT WINAPI CQuickAccessFolder::SetNameOf(HWND hwnd, PCUITEMID_CHILD pidl, PCWSTR name,
                                            SHGDNF flags, PITEMID_CHILD *renamed)
{
    if (renamed)
        *renamed = NULL;
    return E_NOTIMPL;
}

static bool IsQuickAccessChild(IShellItem *item)
{
    CComHeapPtr<ITEMIDLIST> pidl;
    CComPtr<IPersist> parent;
    CLSID clsid;
    return SUCCEEDED(SHGetIDListFromObject(item, &pidl)) &&
           SUCCEEDED(SHBindToParent(pidl, IID_PPV_ARG(IPersist, &parent), NULL)) &&
           SUCCEEDED(parent->GetClassID(&clsid)) && IsEqualCLSID(clsid, CLSID_QuickAccess);
}

static HRESULT GetSelectionPaths(IShellItemArray *selection, bool unpin, PinPaths &paths)
{
    if (!selection)
        return E_INVALIDARG;
    DWORD count;
    HRESULT hr = selection->GetCount(&count);
    if (FAILED(hr) || !count)
        return FAILED(hr) ? hr : E_INVALIDARG;

    for (DWORD i = 0; i < count; ++i)
    {
        CComPtr<IShellItem> item;
        CComHeapPtr<WCHAR> path;
        SFGAOF attributes = SFGAO_FILESYSTEM | SFGAO_FOLDER;
        hr = selection->GetItemAt(i, &item);
        if (SUCCEEDED(hr))
            hr = item->GetAttributes(attributes, &attributes);
        if (FAILED(hr))
            return hr;
        if (attributes != (SFGAO_FILESYSTEM | SFGAO_FOLDER) || (unpin && !IsQuickAccessChild(item)))
            return HRESULT_FROM_WIN32(ERROR_NO_ASSOCIATION);
        hr = item->GetDisplayName(SIGDN_FILESYSPATH, &path);
        if (FAILED(hr))
            return hr;
        if (!paths.Add(static_cast<PCWSTR>(path)))
            return E_OUTOFMEMORY;
    }
    return S_OK;
}

HRESULT WINAPI CQuickAccessCommand::Initialize(PCWSTR command, IPropertyBag *properties)
{
    m_Unpin = !lstrcmpiW(command, L"unpinfromhome");
    return S_OK;
}

HRESULT WINAPI CQuickAccessCommand::SetParameters(PCWSTR parameters)
{
    m_Before = parameters;
    return S_OK;
}

HRESULT WINAPI CQuickAccessCommand::SetSelection(IShellItemArray *selection)
{
    m_Selection = selection;
    return S_OK;
}

HRESULT WINAPI CQuickAccessCommand::GetSelection(REFIID iid, void **selection)
{
    *selection = NULL;
    return m_Selection ? m_Selection->QueryInterface(iid, selection) : E_UNEXPECTED;
}

HRESULT WINAPI CQuickAccessCommand::Execute()
{
    PinPaths paths;
    HRESULT hr = GetSelectionPaths(m_Selection, m_Unpin, paths);
    if (FAILED(hr))
        return hr;
    CComPtr<IShellItem> beforeItem;
    CComHeapPtr<WCHAR> beforePath;
    if (!m_Before.IsEmpty() &&
        SUCCEEDED(SHCreateItemFromParsingName(m_Before, NULL, IID_PPV_ARG(IShellItem, &beforeItem))))
    {
        beforeItem->GetDisplayName(SIGDN_FILESYSPATH, &beforePath);
    }
    PCWSTR before = beforePath ? static_cast<PCWSTR>(beforePath) :
                    m_Before.IsEmpty() ? NULL : m_Before.GetString();
    hr = UpdatePins(paths, m_Unpin, before);
    return SUCCEEDED(hr) ? S_OK : hr;
}

HRESULT WINAPI CQuickAccessCommand::GetState(IShellItemArray *selection, BOOL slow, EXPCMDSTATE *state)
{
    *state = ECS_HIDDEN;
    PinPaths paths, pins;
    if (FAILED(GetSelectionPaths(selection, m_Unpin, paths)) || FAILED(ReadPins(pins)))
        return S_OK;

    for (int i = 0; i < paths.GetSize(); ++i)
    {
        bool found = false;
        for (int j = 0; !found && j < pins.GetSize(); ++j)
            found = MatchesFolder(pins[j], paths[i]);
        if (found == m_Unpin)
        {
            *state = ECS_ENABLED;
            break;
        }
    }
    return S_OK;
}
