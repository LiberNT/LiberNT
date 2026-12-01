/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test the context menu of items inside a zip folder
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static void test_ItemVerb(IShellFolder *pFolder, PCUITEMID_CHILD child, LPCSTR Verb)
{
    CComPtr<IContextMenu> spMenu;
    HRESULT hr = pFolder->GetUIObjectOf(NULL, 1, &child, IID_IContextMenu, NULL, reinterpret_cast<LPVOID*>(&spMenu));
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;

    HMENU hMenu = CreatePopupMenu();
    hr = spMenu->QueryContextMenu(hMenu, 0, 1, 0x7fff, CMF_NORMAL);
    ok(SUCCEEDED(hr), "%s: QueryContextMenu returned 0x%lx\n", Verb, hr);

    ok(OpenClipboard(NULL), "OpenClipboard failed with %lu\n", GetLastError());
    EmptyClipboard();
    CloseClipboard();

    CMINVOKECOMMANDINFO ici = { sizeof(ici) };
    ici.fMask = CMIC_MASK_FLAG_NO_UI;
    ici.lpVerb = Verb;
    ici.nShow = SW_SHOWNORMAL;
    hr = spMenu->InvokeCommand(&ici);
    ok(hr == S_OK, "%s: InvokeCommand returned 0x%lx\n", Verb, hr);

    CLIPFORMAT cfDescriptor = (CLIPFORMAT)RegisterClipboardFormatW(CFSTR_FILEDESCRIPTORW);
    CLIPFORMAT cfEffect = (CLIPFORMAT)RegisterClipboardFormat(CFSTR_PREFERREDDROPEFFECT);
    CComPtr<IDataObject> spClip;
    hr = OleGetClipboard(&spClip);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        FORMATETC fmt = { cfDescriptor, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
        ok(spClip->QueryGetData(&fmt) == S_OK, "%s: no file descriptor on the clipboard\n", Verb);

        STGMEDIUM medium = {};
        fmt.cfFormat = cfEffect;
        hr = spClip->GetData(&fmt, &medium);
        ok(hr == S_OK, "%s: GetData(Preferred DropEffect) returned 0x%lx\n", Verb, hr);
        if (SUCCEEDED(hr))
        {
            DWORD *pEffect = (DWORD *)GlobalLock(medium.hGlobal);
            ok(pEffect && *pEffect == (strcmp(Verb, "cut") ? DROPEFFECT_COPY : DROPEFFECT_MOVE),
               "%s: drop effect %lu\n", Verb, pEffect ? *pEffect : 0);
            GlobalUnlock(medium.hGlobal);
            ReleaseStgMedium(&medium);
        }
    }

    spClip.Release();
    OleSetClipboard(NULL);
    DestroyMenu(hMenu);
}

static void test_ContextMenu(const WCHAR *Filename)
{
    CComPtr<IShellFolder> spFolder;
    if (!InitializeShellFolder(Filename, spFolder))
        return;

    CComPtr<IEnumIDList> spEnum;
    HRESULT hr = spFolder->EnumObjects(NULL, SHCONTF_NONFOLDERS, &spEnum);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;

    CComHeapPtr<ITEMID_CHILD> child;
    ULONG celtFetched = 0;
    hr = spEnum->Next(1, &child, &celtFetched);
    ok_hr(hr, S_OK);
    if (hr != S_OK)
        return;

    PCUITEMID_CHILD Empty[1] = { NULL };
    CComPtr<IContextMenu> spNone;
    hr = spFolder->GetUIObjectOf(NULL, 0, Empty, IID_IContextMenu, NULL, reinterpret_cast<LPVOID*>(&spNone));
    ok(FAILED(hr), "GetUIObjectOf(cidl 0) returned 0x%lx\n", hr);
    ok(spNone == NULL, "GetUIObjectOf(cidl 0) returned a menu\n");

    test_ItemVerb(spFolder, child, "copy");
    test_ItemVerb(spFolder, child, "cut");
}

START_TEST(ContextMenu)
{
    HRESULT hr = OleInitialize(NULL);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;

    WCHAR ZipTestFile[MAX_PATH];
    if (extract_resource(ZipTestFile, MAKEINTRESOURCEW(IDR_ZIP_TEST_FILE), NULL))
    {
        test_ContextMenu(ZipTestFile);
        DeleteFileW(ZipTestFile);
    }
    OleUninitialize();
}
