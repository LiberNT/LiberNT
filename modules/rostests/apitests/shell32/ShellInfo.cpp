/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for SHGetFileInfo
 * COPYRIGHT:   Copyright 2024 Whindmar Saksit <whindsaks@proton.me>
 */

#include "shelltest.h"
#include <shellutils.h>
#include <strsafe.h>

#define UNIQUEEXT L"ABC123XYZ"
#define my_ok_all_flags(val, flags) ok_eq_hex((val) & (flags), (flags))

static DWORD_PTR SHGFI(PCWSTR Path, SHFILEINFOW &Info, UINT Flags, UINT Attributes = 0)
{
    return SHGetFileInfoW(Path, Attributes, &Info, sizeof(Info), Flags);
}

static DWORD_PTR SHGFI(LPCITEMIDLIST Pidl, SHFILEINFOW &Info, UINT Flags, UINT Attributes = 0)
{
    return SHGFI((PCWSTR)Pidl, Info, Flags | SHGFI_PIDL, Attributes);
}

static void check_overlay(PCWSTR Name, PCWSTR Path, UINT Flags, int Overlay, UINT Attributes = 0)
{
    SHFILEINFOW info, plain;
    DWORD_PTR ret;

    ZeroMemory(&info, sizeof(info));
    ZeroMemory(&plain, sizeof(plain));
    info.iIcon = plain.iIcon = 0x55555555;
    ret = SHGFI(Path, info, Flags, Attributes);
    ok(ret != 0, "%ls flags %#x: ret %p\n", Name, Flags, (void *)ret);
    ok((int)((UINT)info.iIcon >> 24) == Overlay, "%ls flags %#x: iIcon %#x\n", Name, Flags, info.iIcon);
    if (info.hIcon)
        DestroyIcon(info.hIcon);
    if (!(Flags & SHGFI_ICON) && !(Flags & SHGFI_SYSICONINDEX))
        return;
    SHGFI(Path, plain, Flags & ~SHGFI_OVERLAYINDEX, Attributes);
    if (plain.hIcon)
        DestroyIcon(plain.hIcon);
    ok((info.iIcon & 0xffffff) == (plain.iIcon & 0xffffff), "%ls flags %#x: index %#x, without overlay %#x\n", Name,
       Flags, info.iIcon, plain.iIcon);
}

static void test_overlay_index(void)
{
    WCHAR dir[MAX_PATH], file[MAX_PATH], link[MAX_PATH], sub[MAX_PATH], shell[MAX_PATH];
    CComPtr<IShellLinkW> psl;
    CComPtr<IPersistFile> ppf;
    CComPtr<IShellFolder> desktop, folder;
    CComPtr<IShellIconOverlay> overlay;
    LPITEMIDLIST pidl_dir = NULL, pidl_child = NULL;
    HANDLE h;
    HRESULT hr;
    int index, slot;
    static const UINT icon_flags[] =
    {
        SHGFI_ICON | SHGFI_OVERLAYINDEX,
        SHGFI_ICON | SHGFI_SMALLICON | SHGFI_OVERLAYINDEX,
        SHGFI_ICON | SHGFI_ADDOVERLAYS | SHGFI_OVERLAYINDEX,
    };

    ok_int(SHGetIconOverlayIndexW(NULL, IDO_SHGIOI_SHARE), 1);
    ok_int(SHGetIconOverlayIndexW(NULL, IDO_SHGIOI_LINK), 2);
    ok_int(SHGetIconOverlayIndexW(NULL, IDO_SHGIOI_DEFAULT), 3);
    ok_int(SHGetIconOverlayIndexW(NULL, IDO_SHGIOI_SLOWFILE), 4);
    ok_int(SHGetIconOverlayIndexW(NULL, 0), -1);
    ok_int(SHGetIconOverlayIndexW(NULL, -1), -1);
    GetSystemDirectoryW(shell, _countof(shell));
    StringCchCatW(shell, _countof(shell), L"\\shell32.dll");
    slot = SHGetIconOverlayIndexW(shell, 10);
    ok(slot >= 5 && slot <= 15, "shell32.dll,10 slot %d\n", slot);
    ok_int(SHGetIconOverlayIndexW(shell, 10), slot);
    index = SHGetIconOverlayIndexW(shell, 11);
    ok(index >= 5 && index <= 15 && index != slot, "shell32.dll,11 slot %d, ,10 slot %d\n", index, slot);

    GetTempPathW(_countof(dir), dir);
    StringCchCatW(dir, _countof(dir), L"ovlidx");
    CreateDirectoryW(dir, NULL);
    StringCchPrintfW(file, _countof(file), L"%s\\plain.txt", dir);
    StringCchPrintfW(link, _countof(link), L"%s\\plain.lnk", dir);
    StringCchPrintfW(sub, _countof(sub), L"%s\\sub", dir);
    CreateDirectoryW(sub, NULL);
    h = CreateFileW(file, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(h != INVALID_HANDLE_VALUE, "create %ls: %lu\n", file, GetLastError());
    CloseHandle(h);
    hr = CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IShellLinkW, &psl));
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        psl->SetPath(file);
        hr = psl->QueryInterface(IID_PPV_ARG(IPersistFile, &ppf));
        if (SUCCEEDED(hr))
            hr = ppf->Save(link, TRUE);
        ok_hr(hr, S_OK);
    }

    for (UINT i = 0; i < _countof(icon_flags); i++)
    {
        check_overlay(L"txt", file, icon_flags[i], 0);
        check_overlay(L"lnk", link, icon_flags[i], 2);
        check_overlay(L"dir", sub, icon_flags[i], 0);
        check_overlay(L"attr-lnk", L"x.lnk", icon_flags[i] | SHGFI_USEFILEATTRIBUTES, 2, FILE_ATTRIBUTE_NORMAL);
    }
    check_overlay(L"lnk", link, SHGFI_SYSICONINDEX | SHGFI_OVERLAYINDEX, 0);
    check_overlay(L"lnk", link, SHGFI_OVERLAYINDEX, 0x55);

    SHGetDesktopFolder(&desktop);
    pidl_dir = ILCreateFromPathW(dir);
    hr = (desktop && pidl_dir) ? desktop->BindToObject(pidl_dir, NULL, IID_PPV_ARG(IShellFolder, &folder)) : E_FAIL;
    ok_hr(hr, S_OK);
    if (folder)
    {
        hr = folder->QueryInterface(IID_PPV_ARG(IShellIconOverlay, &overlay));
        ok_hr(hr, S_OK);
    }
    if (overlay)
    {
        static const struct { PCWSTR name; HRESULT hr; int index; } items[] =
        {
            { L"plain.txt", E_FAIL, -1 }, { L"plain.lnk", S_OK, 2 }, { L"sub", E_FAIL, -1 }
        };
        for (UINT i = 0; i < _countof(items); i++)
        {
            hr = folder->ParseDisplayName(NULL, NULL, (LPWSTR)items[i].name, NULL, &pidl_child, NULL);
            ok_hr(hr, S_OK);
            if (FAILED(hr))
                continue;
            index = 0x5555;
            hr = overlay->GetOverlayIndex(pidl_child, &index);
            ok(hr == items[i].hr && index == items[i].index, "%ls: GetOverlayIndex %#lx %d\n", items[i].name, hr, index);
            index = OI_ASYNC;
            hr = overlay->GetOverlayIndex(pidl_child, &index);
            trace("%ls: GetOverlayIndex(OI_ASYNC) %#lx %d\n", items[i].name, hr, index);
            index = 0x5555;
            hr = overlay->GetOverlayIconIndex(pidl_child, &index);
            if (items[i].hr == S_OK)
                ok(hr == S_OK && index >= 0, "%ls: GetOverlayIconIndex %#lx %d\n", items[i].name, hr, index);
            else
                ok(hr == E_FAIL && index == -1, "%ls: GetOverlayIconIndex %#lx %d\n", items[i].name, hr, index);
            ILFree(pidl_child);
        }
    }
    ILFree(pidl_dir);
    DeleteFileW(link);
    DeleteFileW(file);
    RemoveDirectoryW(sub);
    RemoveDirectoryW(dir);
}

START_TEST(SHGetFileInfo)
{
    CCoInit ComInit;
    LPITEMIDLIST pidl;
    SHFILEINFOW info;
    UINT flags;
    WCHAR buf[MAX_PATH];

    ok_int(SHGFI((PCWSTR)NULL, info, 0), FALSE);
    ok_int(SHGFI((PCWSTR)NULL, info, SHGFI_DISPLAYNAME), FALSE);
    ok_int(SHGFI((PCWSTR)NULL, info, SHGFI_TYPENAME), FALSE);
    ok_int(SHGFI((PCWSTR)NULL, info, SHGFI_ICONLOCATION), FALSE);
    ok_int(SHGFI((PCWSTR)NULL, info, SHGFI_SYSICONINDEX), FALSE);
    ok_int(SHGFI(UNIQUEEXT, info, SHGFI_USEFILEATTRIBUTES), TRUE); // Success when asking for no info
    ok_int(SHGetFileInfoW(UNIQUEEXT, 0, NULL, 0, SHGFI_DISPLAYNAME | SHGFI_USEFILEATTRIBUTES), FALSE); // NULL pointer
    ok_int(SHGFI(UNIQUEEXT, info, SHGFI_EXETYPE | SHGFI_USEFILEATTRIBUTES), TRUE); // Invalid combination, returns TRUE!

    GetModuleFileNameW(NULL, buf, _countof(buf));
    ok_int(LOWORD(SHGFI(buf, info, SHGFI_EXETYPE)), 0x4550); // 'PE'

    flags = SHGFI_TYPENAME | SHGFI_USEFILEATTRIBUTES | SHGFI_ATTRIBUTES;
    ZeroMemory(&info, sizeof(info));
    info.dwAttributes = ~SFGAO_VALIDATE;
    ok_int(SHGFI(UNIQUEEXT, info, flags | SHGFI_ATTR_SPECIFIED), TRUE);
    ok_ptr(StrStrIW(info.szTypeName, UNIQUEEXT), NULL); // A file without extension (not "EXT File")
    my_ok_all_flags(info.dwAttributes, SFGAO_FILESYSTEM | SFGAO_STREAM);

    ZeroMemory(&info, sizeof(info));
    info.dwAttributes = ~SFGAO_VALIDATE;
    ok_int(SHGFI(UNIQUEEXT, info, flags | SHGFI_ATTR_SPECIFIED, FILE_ATTRIBUTE_DIRECTORY), TRUE);
    ok_ptr(StrStrIW(info.szTypeName, UNIQUEEXT), NULL); // A directory (not "EXT File")
    my_ok_all_flags(info.dwAttributes, SFGAO_FILESYSTEM | SFGAO_FOLDER);

    ZeroMemory(&info, sizeof(info));
    info.dwAttributes = ~SFGAO_VALIDATE;
    ok_int(SHGFI(L"." UNIQUEEXT, info, flags | SHGFI_ATTR_SPECIFIED), TRUE);
    ok_bool_true(StrStrIW(info.szTypeName, UNIQUEEXT) != NULL, ".ext is treated as extension");
    my_ok_all_flags(info.dwAttributes, SFGAO_FILESYSTEM | SFGAO_STREAM);

    info.dwAttributes = ~SFGAO_VALIDATE;
    ok_int(SHGFI(L"c:", info, flags | SHGFI_ATTR_SPECIFIED), LOBYTE(GetVersion()) >= 6);
    my_ok_all_flags(info.dwAttributes, SFGAO_FILESYSTEM | SFGAO_FILESYSANCESTOR);

    info.dwAttributes = ~SFGAO_VALIDATE;
    ok_int(SHGFI(L"c:\\", info, flags | SHGFI_ATTR_SPECIFIED), TRUE);
    my_ok_all_flags(info.dwAttributes, SFGAO_FILESYSTEM | SFGAO_FILESYSANCESTOR);

    pidl = SHSimpleIDListFromPath(L"c:\\foo");
    info.iIcon = -1;
    ok_int(SHGFI(pidl, info, SHGFI_SYSICONINDEX) > TRUE, TRUE);
    ok_int(info.iIcon != -1, TRUE);
    ILFree(pidl);

    test_overlay_index();
}
