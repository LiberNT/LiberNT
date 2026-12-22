/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         LGPLv2.1+ - See COPYING.LIB in the top level directory
 * PURPOSE:         Test for CMyComputer
 * PROGRAMMER:      Giannis Adamopoulos
 */

#include "shelltest.h"

#define NDEBUG
#include <debug.h>
#include <stdio.h>
#include <shellutils.h>
#include <versionhelpers.h>

LPITEMIDLIST _CreateDummyPidl()
{
    /* Create a tiny pidl with no contents */
    LPITEMIDLIST testpidl = (LPITEMIDLIST)SHAlloc(3 * sizeof(WORD));
    testpidl->mkid.cb = 2 * sizeof(WORD);
    *(WORD*)((char*)testpidl + (int)(2 * sizeof(WORD))) = 0;

    return testpidl;
}

VOID TestUninitialized()
{
    CComPtr<IShellFolder> psf;
    CComPtr<IEnumIDList> penum;
    CComPtr<IDropTarget> pdt;
    CComPtr<IContextMenu> pcm;
    CComPtr<IShellView> psv;
    LPITEMIDLIST retrievedPidl;
    ULONG pceltFetched;
    HRESULT hr;

    /* Create a CFSFolder */
    hr = CoCreateInstance(CLSID_ShellFSFolder, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IShellFolder, &psf));
    ok(hr == S_OK, "hr = %lx\n", hr);

    /* An uninitialized CFSFolder doesn't contain any items */
    hr = psf->EnumObjects(NULL, 0, &penum);
    ok(hr == S_OK, "hr = %lx\n", hr);
    hr = penum->Next(0, &retrievedPidl, &pceltFetched);
    ok(hr == S_FALSE, "hr = %lx\n", hr);
    hr = penum->Next(1, &retrievedPidl, &pceltFetched);
    ok(hr == S_FALSE, "hr = %lx\n", hr);

    /* It supports viewing */
    hr = psf->CreateViewObject(NULL, IID_PPV_ARG(IDropTarget, &pdt));
    ok(hr == S_OK, "hr = %lx\n", hr);
    hr = psf->CreateViewObject(NULL, IID_PPV_ARG(IContextMenu, &pcm));
    ok(hr == S_OK, "hr = %lx\n", hr);
    hr = psf->CreateViewObject(NULL, IID_PPV_ARG(IShellView, &psv));
    ok(hr == S_OK, "hr = %lx\n", hr);

    /* And its display name is ... "C:\Documents and Settings\<username>\Desktop" */
    STRRET strretName;
    hr = psf->GetDisplayNameOf(NULL,SHGDN_FORPARSING,&strretName);
    ok(hr == S_OK, "hr = %lx\n", hr);
    ok(strretName.uType == STRRET_WSTR, "strretName.uType == %x\n", strretName.uType);
    ok((wcsncmp(strretName.pOleStr, L"C:\\Documents and Settings\\", 26) == 0) ||
       (wcsncmp(strretName.pOleStr, L"C:\\Users\\", 9) == 0),
       "wrong name, got: %S\n", strretName.pOleStr);
    ok(wcscmp(strretName.pOleStr + wcslen(strretName.pOleStr) - 8, L"\\Desktop") == NULL,
       "wrong name, got: %S\n", strretName.pOleStr);

    hr = psf->GetDisplayNameOf(NULL,SHGDN_FORPARSING|SHGDN_INFOLDER,&strretName);
    ok(hr == E_INVALIDARG, "hr = %lx\n", hr);




    /* Use Initialize method with  a dummy pidl and test the still non initialized CFSFolder */
    CComPtr<IPersistFolder2> ppf2;
    hr = psf->QueryInterface(IID_PPV_ARG(IPersistFolder2, &ppf2));
    ok(hr == S_OK, "hr = %lx\n", hr);

    LPITEMIDLIST testpidl = _CreateDummyPidl();

    hr = ppf2->Initialize(testpidl);
    ok(hr == S_OK, "hr = %lx\n", hr);

    CComHeapPtr<ITEMIDLIST> pidl;
    hr = ppf2->GetCurFolder(&pidl);
    ok(hr == S_OK, "hr = %lx\n", hr);
    ok(pidl->mkid.cb == 2 * sizeof(WORD), "got wrong pidl size, cb = %x\n", pidl->mkid.cb);

    /* methods that worked before, now fail */
    hr = psf->GetDisplayNameOf(NULL,SHGDN_FORPARSING,&strretName);
    ok(hr == E_INVALIDARG || hr == E_FAIL, "hr = %lx\n", hr);
    hr = psf->EnumObjects(NULL, 0, &penum);
    ok(hr == E_INVALIDARG || hr == HRESULT_FROM_WIN32(ERROR_CANCELLED), "hr = %lx\n", hr);

    /* The following continue to work though */
    hr = psf->CreateViewObject(NULL, IID_PPV_ARG(IDropTarget, &pdt));
    ok(hr == S_OK, "hr = %lx\n", hr);
    hr = psf->CreateViewObject(NULL, IID_PPV_ARG(IContextMenu, &pcm));
    ok(hr == S_OK, "hr = %lx\n", hr);
    hr = psf->CreateViewObject(NULL, IID_PPV_ARG(IShellView, &psv));
    ok(hr == S_OK, "hr = %lx\n", hr);

}

VOID TestInitialize()
{
    HRESULT hr;
    STRRET strretName;

    /* Create a CFSFolder */
    CComPtr<IShellFolder> psf;
    hr = CoCreateInstance(CLSID_ShellFSFolder, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IShellFolder, &psf));
    ok(hr == S_OK, "hr = %lx\n", hr);

    CComPtr<IPersistFolder3> ppf3;
    hr = psf->QueryInterface(IID_PPV_ARG(IPersistFolder3, &ppf3));
    ok(hr == S_OK, "hr = %lx\n", hr);

    LPITEMIDLIST testpidl = _CreateDummyPidl();
    PERSIST_FOLDER_TARGET_INFO pfti = {0};
    PERSIST_FOLDER_TARGET_INFO queriedPfti;
    hr = ppf3->InitializeEx(NULL, NULL, NULL);
    ok(hr == E_INVALIDARG || // Vista+
       hr == E_OUTOFMEMORY,  // Win2k3
       "hr = %lx\n", hr);

    hr = ppf3->InitializeEx(NULL, NULL, &pfti);
    ok(hr == E_INVALIDARG || // Vista+
       hr == E_OUTOFMEMORY,  // Win2k3
       "hr = %lx\n", hr);

    wcscpy(pfti.szTargetParsingName, L"C:\\");
    hr = ppf3->InitializeEx(NULL, NULL, &pfti);
    ok(hr == E_INVALIDARG || // Vista+
       hr == E_OUTOFMEMORY,  // Win2k3
       "hr = %lx\n", hr);

    hr = ppf3->InitializeEx(NULL, testpidl, NULL);
    ok(hr == S_OK, "hr = %lx\n", hr);

    hr = ppf3->GetFolderTargetInfo(&queriedPfti);
    ok(hr == E_FAIL ||       // Win7+
       hr == S_OK,           // Win2k3-Vista
       "hr = %lx\n", hr);

    hr = psf->GetDisplayNameOf(NULL,SHGDN_FORPARSING,&strretName);
    ok(hr == E_INVALIDARG || hr == E_FAIL, "hr = %lx\n", hr);

    pfti.szTargetParsingName[0] = 0;
    hr = ppf3->InitializeEx(NULL, testpidl, &pfti);
    ok(hr == S_OK, "hr = %lx\n", hr);

    hr = ppf3->GetFolderTargetInfo(&queriedPfti);
    ok(hr == S_OK, "hr = %lx\n", hr);
    ok(wcscmp(queriedPfti.szTargetParsingName, L"") == 0, "wrong name, got: %S\n", queriedPfti.szTargetParsingName);

    hr = psf->GetDisplayNameOf(NULL,SHGDN_FORPARSING,&strretName);
    ok(hr == E_INVALIDARG || hr == E_FAIL, "hr = %lx\n", hr);

    wcscpy(pfti.szTargetParsingName, L"C:\\");
    hr = ppf3->InitializeEx(NULL, testpidl, &pfti);
    ok(hr == S_OK, "hr = %lx\n", hr);

    hr = ppf3->GetFolderTargetInfo(&queriedPfti);
    ok(hr == S_OK, "hr = %lx\n", hr);
    ok(wcscmp(queriedPfti.szTargetParsingName, L"C:\\") == 0, "wrong name, got: %S\n", queriedPfti.szTargetParsingName);

    hr = psf->GetDisplayNameOf(NULL,SHGDN_FORPARSING,&strretName);
    ok(hr == S_OK, "hr = %lx\n", hr);
    ok(strretName.uType == STRRET_WSTR, "strretName.uType == %x\n", strretName.uType);
    ok(wcscmp(strretName.pOleStr, L"C:\\") == 0, "wrong name, got: %S\n", strretName.pOleStr);
}

VOID TestGetUIObjectOf()
{
    HRESULT hr;

    /* Create a CFSFolder */
    CComPtr<IShellFolder> psf;
    hr = CoCreateInstance(CLSID_ShellFSFolder, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IShellFolder, &psf));
    ok(hr == S_OK, "hr = %lx\n", hr);

    /* test 0 cidl for IDataObject */
    CComPtr<IDataObject> pdo;
    hr = psf->GetUIObjectOf(NULL, 0, NULL, IID_NULL_PPV_ARG(IDataObject, &pdo));
    ok(hr == E_INVALIDARG, "hr = %lx\n", hr);
}

static VOID TestSetNameOfHiddenExt(VOID)
{
    SHELLSTATE ss = {0};
    SHGetSetSettings(&ss, SSF_SHOWEXTENSIONS, FALSE);
    if (ss.fShowExtensions)
    {
        skip("Hide extensions for known file types is disabled; skipping LNT-74 hidden-extension rename check\n");
        return;
    }

    WCHAR szTempDir[MAX_PATH], szDir[MAX_PATH], szSearch[MAX_PATH];
    DWORD length = GetTempPathW(_countof(szTempDir), szTempDir);
    BOOL created = length && length < _countof(szTempDir) &&
                   GetTempFileNameW(szTempDir, L"l74", 0, szDir) &&
                   DeleteFileW(szDir) && PathCombineW(szSearch, szDir, L"*") && CreateDirectoryW(szDir, NULL);
    ok(created, "Could not create a private rename test directory: %lu\n", GetLastError());
    if (!created)
        return;

    CComPtr<IShellFolder> psfDesktop, psf;
    HRESULT hr = SHGetDesktopFolder(&psfDesktop);
    ok(hr == S_OK && psfDesktop, "SHGetDesktopFolder failed: %#lx\n", hr);
    if (SUCCEEDED(hr) && psfDesktop)
    {
        CComHeapPtr<ITEMIDLIST> pidlDir;
        hr = psfDesktop->ParseDisplayName(NULL, NULL, szDir, NULL, &pidlDir, NULL);
        ok(hr == S_OK && pidlDir, "ParseDisplayName(dir) failed: %#lx\n", hr);
        if (SUCCEEDED(hr) && pidlDir)
            hr = psfDesktop->BindToObject(pidlDir, NULL, IID_PPV_ARG(IShellFolder, &psf));
    }
    ok(hr == S_OK && psf, "BindToObject failed: %#lx\n", hr);

    if (SUCCEEDED(hr) && psf)
    {
        static const struct
        {
            LPCWSTR orig;
            LPCWSTR newName;
            SHGDNF flags;
            LPCWSTR expected;
        } cases[] = {
            { L"setup.4.8.exe", L"setup.4.8", SHGDN_INFOLDER, L"setup.4.8.exe" },
            { L"foo.bar.txt", L"foo.bar", SHGDN_INFOLDER,   L"foo.bar.txt" },
            { L"rename.me.txt", L"baz.qux", SHGDN_INFOLDER, L"baz.qux.txt" },
            { L"foo.txt",     L"bar.txt", SHGDN_INFOLDER,   L"bar.txt.txt" },
            { L"raw.name.txt", L"raw.qux", SHGDN_FORPARSING, L"raw.qux" },
        };

        for (UINT i = 0; i < _countof(cases); ++i)
        {
            WCHAR szOrig[MAX_PATH], szExpected[MAX_PATH], szEntered[MAX_PATH];
            BOOL paths = PathCombineW(szOrig, szDir, cases[i].orig) &&
                         PathCombineW(szExpected, szDir, cases[i].expected) &&
                         PathCombineW(szEntered, szDir, cases[i].newName);
            ok(paths, "case %u: could not build file paths\n", i);
            if (!paths)
                continue;

            HANDLE h = CreateFileW(szOrig, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
            ok(h != INVALID_HANDLE_VALUE, "case %u: CreateFileW failed: %lu\n", i, GetLastError());
            if (h == INVALID_HANDLE_VALUE)
                continue;
            CloseHandle(h);

            CComHeapPtr<ITEMIDLIST_RELATIVE> pidl;
            hr = psf->ParseDisplayName(NULL, NULL, const_cast<LPWSTR>(cases[i].orig), NULL, &pidl, NULL);
            ok(hr == S_OK && pidl, "case %u: ParseDisplayName failed: %#lx\n", i, hr);
            if (SUCCEEDED(hr) && pidl)
            {
                PITEMID_CHILD pidlNew = NULL;
                hr = psf->SetNameOf(NULL, pidl, cases[i].newName, cases[i].flags, &pidlNew);
                ok(hr == S_OK, "case %u: SetNameOf failed: %#lx\n", i, hr);
                if (pidlNew)
                {
                    STRRET name = {};
                    WCHAR actual[MAX_PATH] = {};
                    HRESULT hrName = psf->GetDisplayNameOf(pidlNew, SHGDN_INFOLDER | SHGDN_FORPARSING, &name);
                    if (SUCCEEDED(hrName))
                        hrName = StrRetToBufW(&name, pidlNew, actual, _countof(actual));
                    ok(SUCCEEDED(hrName) && !lstrcmpW(PathFindFileNameW(actual), cases[i].expected),
                       "case %u: renamed item is %S, expected %S (hr %#lx)\n",
                       i, actual, cases[i].expected, hrName);
                    ILFree(pidlNew);
                }

                WIN32_FIND_DATAW entry;
                HANDLE search = FindFirstFileW(szSearch, &entry);
                BOOL foundOriginal = FALSE, foundExpected = FALSE, foundEntered = FALSE;
                if (search != INVALID_HANDLE_VALUE)
                {
                    do
                    {
                        foundOriginal |= !lstrcmpW(entry.cFileName, cases[i].orig);
                        foundExpected |= !lstrcmpW(entry.cFileName, cases[i].expected);
                        foundEntered |= !lstrcmpW(entry.cFileName, cases[i].newName);
                    } while (FindNextFileW(search, &entry));
                    FindClose(search);
                }
                ok(foundExpected, "case %u: expected %S in the directory after SetNameOf(%S, 0x%x)\n",
                   i, cases[i].expected, cases[i].newName, (unsigned)cases[i].flags);
                if (lstrcmpW(szOrig, szExpected))
                    ok(!foundOriginal, "case %u: source still appears in the directory after rename\n", i);
                if (lstrcmpW(szEntered, szExpected))
                    ok(!foundEntered, "case %u: entered name remains without the hidden extension\n", i);
            }

            DeleteFileW(szExpected);
            DeleteFileW(szOrig);
            if (lstrcmpW(szEntered, szExpected))
                DeleteFileW(szEntered);
        }
    }

    psf.Release();
    ok(RemoveDirectoryW(szDir), "Could not remove the rename test directory: %lu\n", GetLastError());
}

START_TEST(CFSFolder)
{
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    TestUninitialized();
    TestInitialize();
    TestGetUIObjectOf();
    TestSetNameOfHiddenExt();
}

static void CheckPropertiesMnemonic(IShellFolder *folder, PCUITEMID_CHILD child)
{
    CComPtr<IContextMenu> menu;
    HRESULT result = folder->GetUIObjectOf(NULL, 1, &child, IID_IContextMenu, NULL,
                                           reinterpret_cast<void **>(&menu));
    ok(SUCCEEDED(result) && menu, "Could not obtain context menu: %#lx\n", result);
    if (FAILED(result) || !menu)
        return;

    HMENU popup = CreatePopupMenu();
    ok(popup != NULL, "Could not create popup menu\n");
    if (!popup)
        return;

    result = menu->QueryContextMenu(popup, 0, 1, 0x7fff, CMF_NORMAL);
    ok(SUCCEEDED(result), "QueryContextMenu failed: %#lx\n", result);
    if (SUCCEEDED(result))
    {
        UINT matches = 0;
        const INT count = GetMenuItemCount(popup);
        for (INT index = 0; index < count; ++index)
        {
            WCHAR caption[64];
            INT length = GetMenuStringW(popup, index, caption, _countof(caption), MF_BYPOSITION);
            if (!length)
                continue;

            WCHAR *marker = wcschr(caption, L'&');
            WCHAR mnemonic = marker ? marker[1] : 0;
            if (marker)
                memmove(marker, marker + 1, (caption + length - marker) * sizeof(*marker));

            if (!_wcsicmp(caption, L"Properties"))
            {
                ++matches;
                ok(mnemonic == L'r' || mnemonic == L'R', "Expected R for Properties, got %#x\n", mnemonic);
            }
        }
        ok(matches == 1, "Expected one Properties entry, got %u\n", matches);
    }
    DestroyMenu(popup);
}

START_TEST(DesktopPropertiesMnemonic)
{
    if (GetUserDefaultUILanguage() != MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US))
    {
        skip("Properties menu text requires US English\n");
        return;
    }

    HRESULT result = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(SUCCEEDED(result), "Could not initialize COM: %#lx\n", result);
    if (FAILED(result))
        return;

    WCHAR directory[MAX_PATH], file[MAX_PATH];
    DWORD length = GetTempPathW(_countof(directory), directory);
    BOOL created = length && length < _countof(directory) && GetTempFileNameW(directory, L"prp", 0, file);
    ok(created, "Could not create a temporary file\n");
    if (created)
    {
        CComHeapPtr<ITEMIDLIST> absolute;
        result = SHParseDisplayName(file, NULL, &absolute, 0, NULL);
        ok(SUCCEEDED(result) && absolute, "Could not parse the temporary file path: %#lx\n", result);
        if (SUCCEEDED(result) && absolute)
        {
            CComPtr<IShellFolder> parent;
            PCUITEMID_CHILD child;
            result = SHBindToParent(absolute, IID_PPV_ARG(IShellFolder, &parent), &child);
            ok(SUCCEEDED(result) && parent, "Could not bind to the temporary folder: %#lx\n", result);
            if (SUCCEEDED(result) && parent)
                CheckPropertiesMnemonic(parent, child);
        }
        ok(DeleteFileW(file), "Could not remove the temporary file\n");
    }

    CoUninitialize();
}
