/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the Shell verbs and Quick Access pin order
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "shelltest.h"

extern "C" HRESULT WINAPI SHCreateItemWithParent(PCIDLIST_ABSOLUTE, IShellFolder *, PCUITEMID_CHILD, REFIID, void **);

static const WCHAR quickAccessName[] = L"shell:::{679F85CB-0220-4080-B29B-5540CC05AAB6}";

static HRESULT ReadPins(PCWSTR first, PCWSTR second, int (&positions)[2],
                         IShellFolder **folderToUnpin = NULL, PITEMID_CHILD *itemToUnpin = NULL)
{
    positions[0] = positions[1] = -1;
    CComHeapPtr<ITEMIDLIST> root;
    HRESULT hr = SHParseDisplayName(quickAccessName, NULL, &root, 0, NULL);
    if (FAILED(hr))
        return hr;

    CComPtr<IShellFolder> desktop, folder;
    hr = SHGetDesktopFolder(&desktop);
    if (SUCCEEDED(hr))
        hr = desktop->BindToObject(root, NULL, IID_IShellFolder, reinterpret_cast<void **>(&folder));
    if (FAILED(hr))
        return hr;

    CComPtr<IEnumIDList> items;
    hr = folder->EnumObjects(GetDesktopWindow(), SHCONTF_FOLDERS | SHCONTF_NONFOLDERS, &items);
    if (FAILED(hr) || !items)
        return hr;

    PITEMID_CHILD item;
    int index = 0;
    while ((hr = items->Next(1, &item, NULL)) == S_OK)
    {
        CComHeapPtr<ITEMIDLIST> child(item);
        CComPtr<IShellItem> entry;
        CComHeapPtr<WCHAR> path;
        if (SUCCEEDED(SHCreateItemWithParent(root, folder, child, IID_IShellItem, reinterpret_cast<void **>(&entry))) &&
            SUCCEEDED(entry->GetDisplayName(SIGDN_FILESYSPATH, &path)))
        {
            WCHAR expanded[MAX_PATH];
            DWORD length = GetLongPathNameW(path, expanded, ARRAYSIZE(expanded));
            PCWSTR name = length && length < ARRAYSIZE(expanded) ? expanded : static_cast<PCWSTR>(path);
            if (!lstrcmpiW(name, first))
            {
                if (positions[0] != -1)
                    return HRESULT_FROM_WIN32(ERROR_DUP_NAME);
                positions[0] = index;
                if (itemToUnpin)
                    *itemToUnpin = child.Detach();
            }
            if (second && !lstrcmpiW(name, second))
            {
                if (positions[1] != -1)
                    return HRESULT_FROM_WIN32(ERROR_DUP_NAME);
                positions[1] = index;
            }
        }
        ++index;
    }

    if (folderToUnpin)
        *folderToUnpin = folder.Detach();
    return FAILED(hr) ? hr : S_OK;
}

static bool WaitForPins(PCWSTR first, PCWSTR second, bool wantFirst, bool wantSecond,
                        int (&positions)[2])
{
    for (int i = 0; i < 40; ++i)
    {
        HRESULT hr = ReadPins(first, second, positions);
        if (FAILED(hr))
        {
            ok(FALSE, "Cannot enumerate Quick Access: %#lx\n", hr);
            return false;
        }
        if ((positions[0] >= 0) == wantFirst && (positions[1] >= 0) == wantSecond)
            return true;
        Sleep(50);
    }
    ok(FALSE, "Expected presence %d and %d, got positions %d and %d\n",
       wantFirst, wantSecond, positions[0], positions[1]);
    return false;
}

static bool MakeFolder(PCWSTR temp, WCHAR (&path)[MAX_PATH])
{
    if (!GetTempFileNameW(temp, L"qap", 0, path))
        return false;
    if (!DeleteFileW(path))
        return false;
    if (!CreateDirectoryW(path, NULL))
        return false;
    WCHAR expanded[MAX_PATH];
    DWORD length = GetLongPathNameW(path, expanded, ARRAYSIZE(expanded));
    if (length && length < ARRAYSIZE(expanded))
        lstrcpyW(path, expanded);
    return true;
}

static BOOL PinFolder(PCWSTR path)
{
    SHELLEXECUTEINFOW command = { sizeof(command) };
    command.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    command.lpVerb = L"pintohome";
    command.lpFile = path;
    command.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&command);
}

static HRESULT UnpinFolder(PCWSTR path)
{
    CComPtr<IShellFolder> folder;
    CComHeapPtr<ITEMIDLIST> child;
    int positions[2];
    HRESULT hr = ReadPins(path, NULL, positions, &folder, &child);
    if (FAILED(hr) || !child)
        return FAILED(hr) ? hr : S_FALSE;

    PCUITEMID_CHILD item = child;
    CComPtr<IContextMenu> menu;
    hr = folder->GetUIObjectOf(NULL, 1, &item, IID_IContextMenu, NULL, reinterpret_cast<void **>(&menu));
    if (FAILED(hr))
        return hr;

    HMENU popup = CreatePopupMenu();
    if (!popup)
        return HRESULT_FROM_WIN32(GetLastError());
    hr = menu->QueryContextMenu(popup, 0, 1, 0x7fff, CMF_NORMAL);
    if (SUCCEEDED(hr))
    {
        CMINVOKECOMMANDINFO command = { sizeof(command) };
        command.fMask = CMIC_MASK_NOASYNC | CMIC_MASK_FLAG_NO_UI;
        command.lpVerb = "unpinfromhome";
        command.nShow = SW_SHOWNORMAL;
        hr = menu->InvokeCommand(&command);
    }
    DestroyMenu(popup);
    return hr;
}

static void CleanupFolder(PCWSTR path, bool created)
{
    if (created)
    {
        UnpinFolder(path);
        RemoveDirectoryW(path);
    }
}

static void TestPinCommands(PCWSTR alpha, PCWSTR beta)
{
    int positions[2];
    if (!WaitForPins(alpha, beta, false, false, positions))
        return;

    ok(PinFolder(beta), "pintohome failed for the first folder, error %lu\n", GetLastError());
    if (!WaitForPins(alpha, beta, false, true, positions))
        return;
    ok(PinFolder(alpha), "pintohome failed for the second folder, error %lu\n", GetLastError());
    if (!WaitForPins(alpha, beta, true, true, positions))
        return;
    ok(positions[1] < positions[0], "Pin order was %d, %d\n", positions[1], positions[0]);

    HRESULT hr = UnpinFolder(beta);
    ok(hr == S_OK, "unpinfromhome returned %#lx\n", hr);
    if (!WaitForPins(alpha, beta, true, false, positions))
        return;
    ok(PinFolder(beta), "pintohome failed when repinning, error %lu\n", GetLastError());
    if (WaitForPins(alpha, beta, true, true, positions))
        ok(positions[0] < positions[1], "Repin order was %d, %d\n", positions[0], positions[1]);
}

START_TEST(QuickAccessPins)
{
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(SUCCEEDED(hr), "CoInitializeEx returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    WCHAR temp[MAX_PATH], alpha[MAX_PATH], beta[MAX_PATH];
    DWORD length = GetTempPathW(ARRAYSIZE(temp), temp);
    bool folders[2] = { false, false };
    if (length && length < ARRAYSIZE(temp))
    {
        folders[0] = MakeFolder(temp, alpha);
        folders[1] = MakeFolder(temp, beta);
    }
    ok(folders[0] && folders[1], "Could not create test folders, error %lu\n", GetLastError());
    if (folders[0] && folders[1])
        TestPinCommands(alpha, beta);

    CleanupFolder(alpha, folders[0]);
    CleanupFolder(beta, folders[1]);
    CoUninitialize();
}
