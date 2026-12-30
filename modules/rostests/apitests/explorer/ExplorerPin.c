/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the File Explorer taskbar pin verb
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <shlobj.h>
#include <strsafe.h>

static void check_explorer_context(const WCHAR *path)
{
    PIDLIST_ABSOLUTE pidl = NULL;
    PCUITEMID_CHILD child = NULL;
    IShellFolder *parent = NULL;
    IContextMenu *menu = NULL;
    HMENU popup = NULL;
    UINT i, count;
    BOOL pin_verb = FALSE;
    WCHAR verb[64];
    HRESULT hr = SHParseDisplayName(path, NULL, &pidl, 0, NULL);

    if (SUCCEEDED(hr))
        hr = SHBindToParent(pidl, &IID_IShellFolder, (void **)&parent, &child);
    if (SUCCEEDED(hr))
        hr = IShellFolder_GetUIObjectOf(parent, GetForegroundWindow(), 1, &child, &IID_IContextMenu, NULL, (void **)&menu);
    if (SUCCEEDED(hr))
    {
        popup = CreatePopupMenu();
        hr = popup ? IContextMenu_QueryContextMenu(menu, popup, 0, 1, 0x4000, CMF_NORMAL) : E_OUTOFMEMORY;
    }
    ok(SUCCEEDED(hr), "Creating the File Explorer context menu returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        count = HRESULT_CODE(hr);
        for (i = 0; i < count && !pin_verb; i++)
        {
            verb[0] = 0;
            hr = IContextMenu_GetCommandString(menu, i, GCS_VERBW, NULL, (LPSTR)verb, ARRAY_SIZE(verb));
            pin_verb = SUCCEEDED(hr) && (!_wcsicmp(verb, L"taskbarpin") || !_wcsicmp(verb, L"taskbarunpin"));
        }
        ok(pin_verb, "File Explorer has no taskbar pin or unpin verb.\n");
    }
    if (popup)
        DestroyMenu(popup);
    if (menu)
        IContextMenu_Release(menu);
    if (parent)
        IShellFolder_Release(parent);
    CoTaskMemFree(pidl);
}

START_TEST(ExplorerPin)
{
    WCHAR windows[MAX_PATH], executable[MAX_PATH];
    HKEY app;
    LONG status;
    UINT length;
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    ok(SUCCEEDED(hr), "Could not initialize COM, %#lx.\n", hr);
    if (FAILED(hr))
        return;

    status = RegOpenKeyExW(HKEY_CLASSES_ROOT, L"Applications\\explorer.exe", 0, KEY_QUERY_VALUE, &app);
    if (status == ERROR_SUCCESS)
    {
        status = RegQueryValueExW(app, L"NoStartPage", NULL, NULL, NULL, NULL);
        RegCloseKey(app);
    }
    ok(status == ERROR_FILE_NOT_FOUND, "File Explorer pinning exclusion query returned %ld.\n", status);

    length = GetWindowsDirectoryW(windows, ARRAY_SIZE(windows));
    hr = length && length < ARRAY_SIZE(windows) ?
            StringCchPrintfW(executable, ARRAY_SIZE(executable), L"%ls\\explorer.exe", windows) : E_FAIL;
    ok(SUCCEEDED(hr), "Getting the File Explorer path returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
        check_explorer_context(executable);
    CoUninitialize();
}
