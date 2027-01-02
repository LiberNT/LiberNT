/*
 * PROJECT:     LiberNT Shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Opens a folder with an item selected, and the properties of items
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static BOOL
OpenFolderWindowInShell(PCIDLIST_ABSOLUTE pidlItem)
{
    EXPLORER_CMDLINE_PARSE_RESULTS Results = { 0 };

    if (!GetShellWindow())
        return FALSE;
    Results.dwFlags = SH_EXPLORER_CMDLINE_FLAG_IDLIST | SH_EXPLORER_CMDLINE_FLAG_SELECT;
    Results.nCmdShow = SW_SHOWNORMAL;
    Results.pidlPath = const_cast<LPITEMIDLIST>(pidlItem);
    return SHCreateFromDesktop(&Results);
}

static HRESULT OpenWithProgram(PCIDLIST_ABSOLUTE Item)
{
    SHELLEXECUTEINFOW Info = { sizeof(Info) };
    CComPtr<IShellFolder> Desktop;
    WCHAR Path[MAX_PATH], Parameters[MAX_PATH + _countof(L"/select,\"\"")];
    STRRET Name;
    HRESULT hr = SHGetDesktopFolder(&Desktop);

    if (SUCCEEDED(hr))
        hr = Desktop->GetDisplayNameOf(Item, SHGDN_FORPARSING, &Name);
    if (SUCCEEDED(hr))
        hr = StrRetToBufW(&Name, Item, Path, _countof(Path));
    if (SUCCEEDED(hr))
        hr = StringCchPrintfW(Parameters, _countof(Parameters), L"/select,\"%s\"", Path);
    if (FAILED(hr))
        return hr;
    Info.fMask = SEE_MASK_WAITFORINPUTIDLE;
    Info.lpFile = L"explorer.exe";
    Info.lpParameters = Parameters;
    Info.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&Info) ? S_OK : E_FAIL;
}

EXTERN_C HRESULT WINAPI SHOpenFolderAndSelectItems(PCIDLIST_ABSOLUTE pidlFolder, UINT cidl, PCUITEMID_CHILD_ARRAY apidl,
                                                   DWORD dwFlags)
{
    CComHeapPtr<ITEMIDLIST> Whole;
    PCIDLIST_ABSOLUTE Item = pidlFolder;
    APTTYPEQUALIFIER Qualifier;
    APTTYPE Apartment;
    HRESULT hr;

    if (!pidlFolder || (cidl && !apidl))
        return E_INVALIDARG;
    hr = CoGetApartmentType(&Apartment, &Qualifier);
    if (FAILED(hr))
        return hr;

    /* Some programs give the whole list of the item where only its last part belongs */
    if (cidl && !ILIsSingle(apidl[0]))
    {
        Item = apidl[0];
    }
    else if (cidl)
    {
        hr = SHILCombine(pidlFolder, apidl[0], &Whole);
        if (FAILED(hr))
            return hr;
        Item = Whole;
    }

    /* TODO: reuse a window already showing the folder, select every item in apidl and honor OFASI_EDIT and OFASI_OPENDESKTOP */
    return OpenFolderWindowInShell(Item) ? S_OK : OpenWithProgram(Item);
}

HRESULT WINAPI SHCreateLinks(HWND hWnd, LPCSTR lpszDir, IDataObject *lpDataObject, UINT uFlags, LPITEMIDLIST *lppidlLinks)
{
    /* TODO: create a shortcut for each item of the data object */
    return E_NOTIMPL;
}

HRESULT SHELL32_ShowPropertiesDialog(IDataObject *pdtobj)
{
    return pdtobj ? SHELL32_ShowFilesystemItemsPropertiesDialogAsync(NULL, pdtobj) : E_INVALIDARG;
}
