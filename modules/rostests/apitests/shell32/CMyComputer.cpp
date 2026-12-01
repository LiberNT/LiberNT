/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         LGPLv2.1+ - See COPYING.LIB in the top level directory
 * PURPOSE:         Test for CMyComputer
 * PROGRAMMER:      Thomas Faber <thomas.faber@reactos.org>
 */

#include "shelltest.h"

#define NDEBUG
#include <debug.h>
#include <stdio.h>
#include <shellutils.h>

#define INVALID_POINTER ((PVOID)(ULONG_PTR)0xdeadbeefdeadbeefULL)

static
VOID
TestShellFolder(
    _In_ IShellFolder2 *psf2)
{
    HRESULT hr;
    CComPtr<IDropTarget> pdt;
    CComPtr<IDropTarget> pdt_2;
    CComPtr<IContextMenu> pcm;
    CComPtr<IContextMenu> pcm_2;
    CComPtr<IShellView> psv;
    CComPtr<IShellView> psv_2;

    hr = psf2->CreateViewObject(NULL, IID_PPV_ARG(IDropTarget, &pdt));
    ok(hr == S_OK, "hr = %lx\n", hr);

    hr = psf2->CreateViewObject(NULL, IID_PPV_ARG(IDropTarget, &pdt_2));
    ok(hr == S_OK, "hr = %lx\n", hr);
    ok(pdt != pdt_2, "Expected %p != %p\n", static_cast<PVOID>(pdt), static_cast<PVOID>(pdt_2));

    if (GetNTVersion() < _WIN32_WINNT_WIN10)
    {
        hr = psf2->CreateViewObject(NULL, IID_PPV_ARG(IContextMenu, &pcm));
        ok(hr == S_OK, "hr = %lx\n", hr);

        hr = psf2->CreateViewObject(NULL, IID_PPV_ARG(IContextMenu, &pcm_2));
        ok(hr == S_OK, "hr = %lx\n", hr);
        ok(pcm != pcm_2, "Expected %p != %p\n", static_cast<PVOID>(pcm), static_cast<PVOID>(pcm_2));

        hr = psf2->CreateViewObject(NULL, IID_PPV_ARG(IShellView, &psv));
        ok(hr == S_OK, "hr = %lx\n", hr);

        hr = psf2->CreateViewObject(NULL, IID_PPV_ARG(IShellView, &psv_2));
        ok(hr == S_OK, "hr = %lx\n", hr);
        ok(psv != psv_2, "Expected %p != %p\n", static_cast<PVOID>(psv), static_cast<PVOID>(psv_2));
    }
}

VOID TestInitialize(_In_ IShellFolder2 *psf2)
{
    CComPtr<IPersistFolder2> ppf2;
    HRESULT hr = psf2->QueryInterface(IID_PPV_ARG(IPersistFolder2, &ppf2));
    ok(hr == S_OK, "hr = %lx\n", hr);

    if (GetNTVersion() < _WIN32_WINNT_WIN10)
    {
        hr = ppf2->Initialize(NULL);
        ok(hr == S_OK, "hr = %lx\n", hr);

        hr = ppf2->Initialize((LPCITEMIDLIST)INVALID_POINTER);
        ok(hr == S_OK, "hr = %lx\n", hr);

        CComHeapPtr<ITEMIDLIST> pidl;
        hr = ppf2->GetCurFolder(&pidl);
        ok(hr == S_OK, "hr = %lx\n", hr);
        // 0 in early win10, 14 in xp; crashes on late win10
        ok(pidl->mkid.cb == 0x14, "expected empty pidl got cb = %x\n", pidl->mkid.cb);
    }
}

START_TEST(CMyComputer)
{
    HRESULT hr;
    CComPtr<IShellFolder2> psf2;
    CComPtr<IShellFolder2> psf2_2;
    CComPtr<IShellFolder> psf;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    hr = CoCreateInstance(CLSID_MyComputer,
                          NULL,
                          CLSCTX_INPROC_SERVER,
                          IID_PPV_ARG(IShellFolder2, &psf2));
    ok(hr == S_OK, "hr = %lx\n", hr);
    if (FAILED(hr))
    {
        skip("Could not instantiate CShellDesktop\n");
        return;
    }

    if (GetNTVersion() < _WIN32_WINNT_VISTA)
    {
        /* NT5.x returns a pointer to the same object but not NT6.x and newer. */
        hr = CoCreateInstance(CLSID_MyComputer,
                              NULL,
                              CLSCTX_INPROC_SERVER,
                              IID_PPV_ARG(IShellFolder2, &psf2_2));
        ok(hr == S_OK, "hr = %lx\n", hr);
        ok(psf2 == psf2_2, "Expected %p == %p\n", static_cast<PVOID>(psf2), static_cast<PVOID>(psf2_2));
    }

    TestShellFolder(psf2);
    TestInitialize(psf2);
}

static void TestDesktopThisPCFind()
{
    CComHeapPtr<ITEMIDLIST> computer;
    HRESULT hr = SHGetSpecialFolderLocation(NULL, CSIDL_DRIVES, &computer);
    ok(hr == S_OK && computer, "Getting the desktop This PC item returned %#lx\n", hr);
    if (hr != S_OK || !computer)
        return;

    CComPtr<IShellFolder> desktop;
    hr = SHGetDesktopFolder(&desktop);
    ok(hr == S_OK && desktop, "SHGetDesktopFolder returned %#lx\n", hr);
    if (hr != S_OK || !desktop)
        return;

    CComPtr<IContextMenu> context;
    PCUITEMID_CHILD item = ILFindLastID(computer);
    hr = desktop->GetUIObjectOf(NULL, 1, &item, IID_IContextMenu, NULL, reinterpret_cast<void **>(&context));
    ok(hr == S_OK && context, "Getting the This PC context menu returned %#lx\n", hr);
    if (hr != S_OK || !context)
        return;

    HMENU menu = CreatePopupMenu();
    ok(menu != NULL, "Expected a popup menu\n");
    if (!menu)
        return;

    hr = context->QueryContextMenu(menu, 0, 1, 0x7fff, CMF_NORMAL);
    ok(SUCCEEDED(hr), "QueryContextMenu returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        UINT open = 0, manage = 0, find = 0;
        const int count = GetMenuItemCount(menu);
        for (int i = 0; i < count; ++i)
        {
            WCHAR label[128];
            if (!GetMenuStringW(menu, i, label, _countof(label), MF_BYPOSITION))
                continue;

            WCHAR *out = label;
            for (const WCHAR *in = label; *in && *in != L'\t'; ++in)
                if (*in != L'&')
                    *out++ = *in;
            *out = 0;
            if (!lstrcmpiW(label, L"Open"))
                ++open;
            if (!lstrcmpiW(label, L"Manage"))
                ++manage;
            if (!lstrcmpiW(label, L"Find") || !lstrcmpiW(label, L"Search"))
                ++find;
        }
        ok(open == 1, "Expected one Open entry, found %u\n", open);
        ok(manage == 1, "Expected one Manage entry, found %u\n", manage);
        ok(find == 0, "Expected no Find or Search entry, found %u\n", find);
    }
    DestroyMenu(menu);
}

START_TEST(DesktopThisPCFind)
{
    if (PRIMARYLANGID(GetUserDefaultUILanguage()) != LANG_ENGLISH)
    {
        skip("The This PC menu labels are checked on an English desktop\n");
        return;
    }
    const HRESULT hr = OleInitialize(NULL);
    ok(SUCCEEDED(hr), "OleInitialize returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    TestDesktopThisPCFind();
    OleUninitialize();
}
