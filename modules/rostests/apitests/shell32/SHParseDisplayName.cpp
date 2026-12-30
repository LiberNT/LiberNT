/*
 * PROJECT:         ReactOS API tests
 * LICENSE:         LGPLv2.1+ - See COPYING.LIB in the top level directory
 * PURPOSE:         Test for SHParseDisplayName
 * PROGRAMMERS:     Thomas Faber <thomas.faber@reactos.org>
 */

#include "shelltest.h"
#include <exdisp.h>
#include <shellutils.h>

/* Version masks */
#define T_ALL     0x0
#define T_WIN2K   0x1
#define T_WINXP   0x2
#define T_WIN2K3  0x4
#define T_VISTA   0x8
#define T_WIN7    0x10
#define T_WIN8    0x20
#define T_WIN10   0x40

#define T_PRE_VISTA  (T_WIN2K | T_WINXP | T_WIN2K3)
#define T_PRE_WIN7   (T_PRE_VISTA | T_VISTA)
#define T_PRE_WIN8   (T_PRE_WIN7 | T_WIN7)

#define T_WIN8_PLUS  (T_WIN8 | T_WIN10)
#define T_WIN7_PLUS  (T_WIN7 | T_WIN8_PLUS)
#define T_VISTA_PLUS (T_VISTA | T_WIN7_PLUS)

struct test_data
{
    int testline;
    PCWSTR wszPathToParse;
    PCWSTR wszExpectedDisplayName;
    INT nExpectedCSIDL;
    HRESULT hResult;
    UINT ValidForVersion;
};

struct test_data Tests[] =
{
    /* Tests for CDesktopFolder */
    {__LINE__, NULL, NULL, 0, E_OUTOFMEMORY, T_PRE_VISTA},
    {__LINE__, NULL, NULL, 0, E_INVALIDARG, T_VISTA_PLUS},
    {__LINE__, L"", L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}", 0, S_OK, 0},
    {__LINE__, L" ", NULL, 0, HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), T_PRE_VISTA},
    {__LINE__, L" ", NULL, 0, E_INVALIDARG, T_WIN8_PLUS},
    {__LINE__, L":", NULL, 0, E_INVALIDARG, T_PRE_WIN7|T_WIN8_PLUS},
    {__LINE__, L": ", NULL, 0, E_INVALIDARG, T_PRE_WIN7|T_WIN8_PLUS},
    {__LINE__, L" :", NULL, 0, E_INVALIDARG, T_PRE_WIN7|T_WIN8_PLUS},
    {__LINE__, L"/", NULL, 0, E_INVALIDARG, T_PRE_WIN7|T_WIN8_PLUS},
    {__LINE__, L"//", NULL, 0, E_INVALIDARG, T_PRE_WIN7|T_WIN8_PLUS},
    /* This opens C:\ from Win+R and address bar */
    {__LINE__, L"\\", NULL, 0, E_INVALIDARG, T_PRE_WIN7|T_WIN8_PLUS},
    /* These two opens "C:\Program Files" from Win+R and address bar */
    {__LINE__, L"\\Program Files", NULL, 0, E_INVALIDARG, T_PRE_WIN7|T_WIN8_PLUS},
    {__LINE__, L"\\Program Files\\", NULL, 0, E_INVALIDARG, T_PRE_WIN7|T_WIN8_PLUS},
    {__LINE__, L"\\\\?", NULL, 0, E_INVALIDARG, T_PRE_WIN7|T_WIN8_PLUS},
    {__LINE__, L"\\\\?\\", NULL, 0, E_INVALIDARG, T_PRE_WIN7|T_WIN8_PLUS},
    /* Tests for the shell: protocol */
    {__LINE__, L"shell:", NULL, 0, HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND), 0},
    {__LINE__, L"shell::", NULL, 0, HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND), 0},
    {__LINE__, L"shell:::", NULL, 0, HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), 0},
    {__LINE__, L"shell:::{", NULL, 0, HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), 0},
    {__LINE__, L"shell:fail", NULL, 0, HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND), 0},
    {__LINE__, L"shell:::{20D04FE0-3AEA-1069-A2D8-08002B30309D}", L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}", 0, S_OK, 0},
    {__LINE__, L"shell:desktop", NULL, CSIDL_DESKTOPDIRECTORY, S_OK, T_PRE_VISTA},
    {__LINE__, L"shell:windows", NULL, CSIDL_WINDOWS, S_OK, T_PRE_VISTA},
    {__LINE__, L"shell:system", NULL, CSIDL_SYSTEM, S_OK, T_PRE_VISTA},
    {__LINE__, L"shell:personal", NULL, CSIDL_MYDOCUMENTS, S_OK, T_PRE_VISTA},
    {__LINE__, L"shell:programs", NULL, CSIDL_PROGRAMS, S_OK, T_PRE_VISTA},
    {__LINE__, L"shell:programfiles", NULL, CSIDL_PROGRAM_FILES, S_OK, T_PRE_VISTA},
    {__LINE__, L"shell:windows\\system32", NULL, CSIDL_SYSTEM, S_OK, T_PRE_VISTA},
    {__LINE__, L"shell:windows\\fonts", NULL, CSIDL_FONTS, S_OK, T_PRE_VISTA},
    /* The following tests are confusing. They don't work for SHParseDisplayName but work on psfDesktop->ParseDisplayName */
    {__LINE__, L"shell:desktop", NULL, 0, HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND), T_VISTA_PLUS},
    {__LINE__, L"shell:windows",  NULL, 0, HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND), T_VISTA_PLUS},
    {__LINE__, L"shell:system",  NULL, 0, HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND), T_VISTA_PLUS},
    {__LINE__, L"shell:personal",  NULL, 0, HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND), T_VISTA_PLUS},
    {__LINE__, L"shell:programs",  NULL, 0, HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND), T_VISTA_PLUS},
    {__LINE__, L"shell:programfiles",  NULL, 0, HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND), T_VISTA_PLUS},
    {__LINE__, L"shell:windows\\system32", NULL, 0, HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND), T_VISTA_PLUS},
    {__LINE__, L"shell:windows\\fonts", NULL, 0, HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND), T_VISTA_PLUS},
    /* Tests for CInternet */
    {__LINE__, L"aa:", NULL, 0, E_INVALIDARG, T_PRE_VISTA},
    {__LINE__, L"garbage:", NULL, 0, E_INVALIDARG, T_PRE_VISTA},
    {__LINE__, L"ftp:", NULL, 0, E_INVALIDARG, T_PRE_VISTA},
    {__LINE__, L"ftp:/", NULL, 0, E_INVALIDARG, T_PRE_VISTA},
    {__LINE__, L"ftp://", NULL, 0, E_INVALIDARG, T_PRE_VISTA},
    {__LINE__, L"ftp://a", NULL, 0, E_INVALIDARG, T_PRE_VISTA},
    {__LINE__, L"ftp://ftp.gnu.org/gnu/octave/", NULL, 0, E_INVALIDARG, T_PRE_VISTA},
    {__LINE__, L"aa:", L"aa:", 0, S_OK, T_WIN10},
    {__LINE__, L"garbage:", L"garbage:", 0, S_OK, T_WIN10},
    {__LINE__, L"ftp:", L"ftp:", 0, S_OK, T_WIN10},
    {__LINE__, L"ftp:/", L"ftp:/", 0, S_OK, T_WIN10},
    {__LINE__, L"ftp://", L"ftp:///", 0, S_OK, T_WIN10},
    {__LINE__, L"ftp://a", L"ftp://a/", 0, S_OK, T_WIN10},
    {__LINE__, L"ftp://ftp.gnu.org/gnu/octave/", L"ftp://ftp.gnu.org/gnu/octave/", 0, S_OK, T_WIN10},
    {__LINE__, L"tn3270:%.txt", L"tn3270:%.txt", 0, S_OK, T_WIN10},
    {__LINE__, L"ed2k:%41%2D%31%5Ftest&quot;ing?%41%31%00.txt", L"ed2k:%41%2D%31%5Ftest&quot;ing?%41%31%00.txt", 0, S_OK, T_WIN10},
    {__LINE__, L"wmp11.assocprotocol.mms:%00.txt", L"wmp11.assocprotocol.mms:%00.txt", 0, S_OK, T_WIN10},
    {__LINE__, L"HTTP:%41%2D%31%5Ftest&quot;ing?%41%31%00.txt", L"HTTP:%41%2D%31%5Ftest&quot;ing?%41%31%00.txt", 0, S_OK, T_WIN10},
    {__LINE__, L"https://example.org/%41%2D%31%5Ftest%22ing?%41%31%00.txt", L"https://example.org/A-1_test%22ing?%41%31%00.txt", 0, S_OK, T_WIN10},
    {__LINE__, L"mailto:%41%2D%31%5Ftest&quot;ing?%41%31%00.txt", L"mailto:A-1_test&quot;ing?%41%31%00.txt", 0, S_OK, T_WIN10},
    {__LINE__, L"https://example.com/#123?a=123&b=456", L"https://example.com/", 0, S_OK, T_WIN10},
    {__LINE__, L"https://example.com/?#123a=123&b=456", L"https://example.com/?", 0, S_OK, T_WIN10},
    {__LINE__, L"https://example.com/?a=123&b=456#123", L"https://example.com/?a=123&b=456", 0, S_OK, T_WIN10},
    {__LINE__, L"mailto:%41%42%23%31#fragment", L"mailto:AB%231", 0, S_OK, T_WIN10},
    {__LINE__, L"microsoft-edge:%41%42%23%31####", L"microsoft-edge:%41%42%23%31", 0, S_OK, T_WIN10},
    {__LINE__, L"something-unknown:#code=0123456789%200123456789", L"something-unknown:", 0, S_OK, T_WIN10},
    {__LINE__, L"http:%.txt", NULL, 0, E_INVALIDARG, T_WIN10},
    {__LINE__, L"http:%00.txt", NULL, 0, E_INVALIDARG, T_WIN10},
    {__LINE__, L"https://example.org/%.txt", NULL, 0, E_INVALIDARG, T_WIN10},
    {__LINE__, L"https://example.org/%00.txt", NULL, 0, E_INVALIDARG, T_WIN10},
    {__LINE__, L"mailto:%00.txt", NULL, 0, E_INVALIDARG, T_WIN10},
    {__LINE__, L"file:///Windows", NULL, 0, HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), T_WIN10},
    {__LINE__, L"file:///nofile.txt", NULL, 0, HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), T_WIN10},
    {__LINE__, L"file:///%.txt", NULL, 0, HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), T_WIN10},
    {__LINE__, L"file:///%00.txt", NULL, 0, HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND), T_WIN10},
    /* Tests for CRegFolder */
    {__LINE__, L"::", NULL, 0, CO_E_CLASSSTRING, 0},
    {__LINE__, L"::{", NULL, 0, CO_E_CLASSSTRING, 0},
    {__LINE__, L"::{ ", NULL, 0, CO_E_CLASSSTRING, 0},
    {__LINE__, L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}", L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}", 0, S_OK, 0},
    {__LINE__, L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D} ", L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}", 0, S_OK, 0},
    {__LINE__, L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}a", L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}", 0, S_OK, 0},
    {__LINE__, L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}garbage", L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}", 0, S_OK, 0},
    {__LINE__, L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D ", NULL, 0, CO_E_CLASSSTRING, 0},
    {__LINE__, L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}\\", NULL, 0, E_INVALIDARG, 0},
    {__LINE__, L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}\\ ", NULL, 0, E_INVALIDARG, 0},
    {__LINE__, L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}\\::{21EC2020-3AEA-1069-A2DD-08002B30309D}", L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}\\::{21EC2020-3AEA-1069-A2DD-08002B30309D}", 0, S_OK, 0},
     /* Tests for CDrivesFolder */
    {__LINE__, L"c:", NULL, 0, E_INVALIDARG, T_PRE_VISTA},
    {__LINE__, L"c:", L"C:\\", 0, S_OK, T_VISTA_PLUS},
    {__LINE__, L"c:\\", L"C:\\", 0, S_OK, 0},
    {__LINE__, L"C:\\", L"C:\\", 0, S_OK, 0},
    {__LINE__, L"y:\\", NULL, 0, HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND), T_PRE_VISTA},
    {__LINE__, L"y:\\", NULL, 0, HRESULT_FROM_WIN32(ERROR_INVALID_DRIVE), T_VISTA_PLUS},
    {__LINE__, L"C:\\ ", NULL, 0, HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), T_PRE_VISTA},
    {__LINE__, L"C:\\ ", NULL, 0, E_INVALIDARG, T_WIN8_PLUS},
    /* Tests for CFSFolder */
    {__LINE__, L"$", NULL, 0, HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), 0},
    {__LINE__, L"c:\\Program Files", L"C:\\Program Files", 0, S_OK, 0},
    {__LINE__, L"c:\\Program Files\\", L"C:\\Program Files", 0, S_OK, 0},
    /* Paths with . are valid for win+r dialog or address bar but not for ParseDisplayName */
    {__LINE__, L"c:\\Program Files\\.", NULL, 0, E_INVALIDARG, T_PRE_WIN7|T_WIN8_PLUS},
    {__LINE__, L"c:\\Program Files\\..", NULL, 0, E_INVALIDARG, T_PRE_WIN7|T_WIN8_PLUS}, /* This gives C:\ when entered in address bar */
    {__LINE__, L".", NULL, 0, E_INVALIDARG, T_PRE_WIN7|T_WIN8_PLUS},
    {__LINE__, L"..", NULL, 0, E_INVALIDARG, T_PRE_WIN7|T_WIN8_PLUS},
    {__LINE__, L"C:\\.", NULL, 0, E_INVALIDARG, T_PRE_WIN7|T_WIN8_PLUS},
    {__LINE__, L"fonts", NULL, 0, HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), 0},  /* These three work for ShellExecute */
    {__LINE__, L"winsxs", NULL, 0, HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), 0},
    {__LINE__, L"system32", NULL, 0, HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), 0}
};

UINT get_host_os_flag()
{
    switch (GetNTVersion())
    {
        case _WIN32_WINNT_WIN2K:   return T_WIN2K;
        case _WIN32_WINNT_WINXP:   return T_WINXP;
        case _WIN32_WINNT_WS03:    return T_WIN2K3;
        case _WIN32_WINNT_VISTA:   return T_VISTA;
        case _WIN32_WINNT_WIN7:    return T_WIN7;
        case _WIN32_WINNT_WIN8:    return T_WIN8;
        case _WIN32_WINNT_WINBLUE: return T_WIN8;
        case _WIN32_WINNT_WIN10:   return T_WIN10;
    }

    return 0;
}

START_TEST(SHParseDisplayName)
{
    HRESULT hr;
    WCHAR winDir[MAX_PATH];
    UINT os_flag = get_host_os_flag();
    ok (os_flag != 0, "Incompatible os version %d!", os_flag);
    if (os_flag == 0)
        return;

    IShellFolder *psfDesktop;
    hr = SHGetDesktopFolder(&psfDesktop);
    ok(hr == S_OK, "hr = %lx\n", hr);

    GetWindowsDirectoryW(winDir, _countof(winDir));
    SetCurrentDirectoryW(winDir);

    for (UINT i = 0; i < _countof(Tests); i ++)
    {
        if (Tests[i].ValidForVersion && !(Tests[i].ValidForVersion & os_flag))
           continue;

        PIDLIST_ABSOLUTE pidl;
        HRESULT hr = SHParseDisplayName(Tests[i].wszPathToParse, NULL, &pidl, 0, NULL);
        ok(hr == Tests[i].hResult, "%d: Expected error 0x%lx, got 0x%lx\n", Tests[i].testline, Tests[i].hResult, hr);

        if (Tests[i].wszExpectedDisplayName == NULL && Tests[i].nExpectedCSIDL == 0)
        {
           ok(pidl == NULL, "%d: Expected no pidl\n", Tests[i].testline);
           continue;
        }

        ok(pidl != NULL, "%d: Expected pidl on success\n", Tests[i].testline);
        if(!pidl)
            continue;

        STRRET strret;
        hr = psfDesktop->GetDisplayNameOf(pidl, SHGDN_FORPARSING, &strret);
        ok(hr == S_OK, "%d: hr = %lx\n", Tests[i].testline, hr);

        ok(strret.uType == STRRET_WSTR, "%d: Expected STRRET_WSTR\n", Tests[i].testline);

        if (Tests[i].wszExpectedDisplayName)
        {
            ok(!wcscmp(strret.pOleStr, Tests[i].wszExpectedDisplayName), "%d: expected %S got %S\n", Tests[i].testline, Tests[i].wszExpectedDisplayName, strret.pOleStr);
        }
        else
        {
            PIDLIST_ABSOLUTE pidlSpecial;
            hr = SHGetSpecialFolderLocation(NULL, Tests[i].nExpectedCSIDL, &pidlSpecial);
            ok(hr == S_OK, "%d: hr = %lx\n", Tests[i].testline, hr);

            STRRET strretSpecial;
            hr = psfDesktop->GetDisplayNameOf(pidlSpecial, SHGDN_FORPARSING, &strretSpecial);
            ok(hr == S_OK, "%d: hr = %lx\n", Tests[i].testline, hr);

            ok(strret.uType == STRRET_WSTR, "%d: Expected STRRET_WSTR\n", Tests[i].testline);

            ok(!wcscmp(strret.pOleStr, strretSpecial.pOleStr), "%d: expected %S got %S\n", Tests[i].testline, strretSpecial.pOleStr, strret.pOleStr);
        }
    }

    CoUninitialize();
}

static void ObserveFolderOpenMenu(PCWSTR path, UINT kind)
{
    CComHeapPtr<ITEMIDLIST> absolute;
    HRESULT hr = SHParseDisplayName(path, NULL, &absolute, 0, NULL);
    ok(SUCCEEDED(hr) && absolute, "Could not parse menu item %u: %#lx\n", kind, hr);
    if (FAILED(hr) || !absolute)
        return;

    CComPtr<IShellFolder> parent;
    PCUITEMID_CHILD child;
    hr = SHBindToParent(absolute, IID_IShellFolder, reinterpret_cast<void **>(&parent), &child);
    ok(SUCCEEDED(hr) && parent, "Could not bind parent %u: %#lx\n", kind, hr);
    if (FAILED(hr) || !parent)
        return;

    CComPtr<IContextMenu> menu;
    hr = parent->GetUIObjectOf(NULL, 1, &child, IID_IContextMenu, NULL, reinterpret_cast<void **>(&menu));
    ok(SUCCEEDED(hr) && menu, "Could not obtain menu %u: %#lx\n", kind, hr);
    if (FAILED(hr) || !menu)
        return;

    HMENU popup = CreatePopupMenu();
    ok(popup != NULL, "Could not create a popup menu\n");
    if (!popup)
        return;
    hr = menu->QueryContextMenu(popup, 0, 1, 0x7fff, CMF_NORMAL);
    ok(SUCCEEDED(hr), "Could not query menu %u: %#lx\n", kind, hr);
    if (SUCCEEDED(hr))
    {
        UINT open = 0, explore = 0, newWindow = 0, mnemonic = 0;
        const INT count = GetMenuItemCount(popup);
        for (INT index = 0; index < count; ++index)
        {
            WCHAR caption[128];
            INT length = GetMenuStringW(popup, index, caption, _countof(caption), MF_BYPOSITION);
            if (!length)
                continue;
            WCHAR *marker = wcschr(caption, L'&');
            WCHAR key = marker ? marker[1] : 0;
            if (marker)
                memmove(marker, marker + 1, (caption + length - marker) * sizeof(*marker));

            if (!_wcsicmp(caption, L"Open"))
                ++open;
            else if (!_wcsicmp(caption, L"Explore"))
                ++explore;
            else if (!_wcsicmp(caption, L"Open in new window"))
            {
                ++newWindow;
                mnemonic = key;
            }
        }
        ok(open == 1, "Expected one Open entry for item %u, got %u\n", kind, open);
        ok(explore == 0, "Unexpected Explore entry for item %u\n", kind);
        ok(newWindow == 0, "Unexpected Open in new window entry without a site for item %u: %u (key %#x)\n",
           kind, newWindow, mnemonic);
    }
    DestroyMenu(popup);
}

struct FolderWindowQuery
{
    PCWSTR name;
    BOOL closeWindows;
    UINT count;
};

static BOOL CALLBACK FindFolderWindow(HWND hwnd, LPARAM parameter)
{
    auto &query = *reinterpret_cast<FolderWindowQuery *>(parameter);
    WCHAR className[32], title[MAX_PATH];
    if (!IsWindowVisible(hwnd) || !GetClassNameW(hwnd, className, _countof(className)) ||
        wcscmp(className, L"CabinetWClass") || !GetWindowTextW(hwnd, title, _countof(title)))
        return TRUE;

    const size_t length = wcslen(query.name);
    if (!_wcsnicmp(title, query.name, length) &&
        (!title[length] || !_wcsicmp(title + length, L" - File Explorer")))
    {
        ++query.count;
        if (query.closeWindows)
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
    }
    return TRUE;
}

static UINT CountFolderWindows(PCWSTR name, BOOL closeWindows)
{
    FolderWindowQuery query = {name, closeWindows, 0};
    EnumWindows(FindFolderWindow, reinterpret_cast<LPARAM>(&query));
    return query.count;
}

static UINT WaitForFolderWindows(PCWSTR name, UINT expected)
{
    for (UINT attempt = 0; attempt < 120; ++attempt)
    {
        UINT count = CountFolderWindows(name, FALSE);
        if (count == expected)
            return count;
        Sleep(100);
    }
    return CountFolderWindows(name, FALSE);
}

static void ExerciseOpenInNewWindow(PCWSTR path)
{
    WCHAR canonical[MAX_PATH];
    DWORD length = GetLongPathNameW(path, canonical, _countof(canonical));
    ok(length && length < _countof(canonical), "Could not obtain the full test folder path\n");
    if (!length || length >= _countof(canonical))
        return;

    PCWSTR name = PathFindFileNameW(canonical);
    ok(name && *name, "Could not identify the test folder name\n");
    if (!name || !*name)
        return;

    UINT count = CountFolderWindows(name, FALSE);
    ok(count == 0, "Expected a fresh folder with no open windows\n");
    if (count != 0)
        return;

    SHELLEXECUTEINFOW launch = {sizeof(launch)};
    launch.fMask = SEE_MASK_FLAG_NO_UI;
    launch.lpVerb = L"opennewwindow";
    launch.lpFile = canonical;
    launch.nShow = SW_SHOWNORMAL;
    for (UINT expected = 1; expected <= 2; ++expected)
    {
        BOOL opened = ShellExecuteExW(&launch);
        ok(opened, "Open in new window request %u failed with %lu\n", expected, GetLastError());
        if (!opened)
            break;

        count = WaitForFolderWindows(name, expected);
        ok(count == expected, "Expected %u distinct folder windows, found %u\n", expected, count);
        if (count != expected)
            break;
    }

    CountFolderWindows(name, TRUE);
    count = WaitForFolderWindows(name, 0);
    ok(count == 0, "Could not close the test folder windows\n");
}

START_TEST(FolderOpenNewWindow)
{
    if (GetUserDefaultUILanguage() != MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US))
    {
        skip("Folder menu text requires US English\n");
        return;
    }
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(SUCCEEDED(hr), "Could not initialize COM: %#lx\n", hr);
    if (FAILED(hr))
        return;

    WCHAR directory[MAX_PATH], windows[MAX_PATH];
    DWORD length = GetTempPathW(_countof(directory), directory);
    ok(length && length < _countof(directory), "Could not get the temporary directory\n");
    if (length && length < _countof(directory))
    {
        WCHAR unique[MAX_PATH];
        UINT created = GetTempFileNameW(directory, L"ctx", 0, unique);
        ok(created != 0, "Could not create the temporary file\n");
        if (created)
        {
            BOOL deleted = DeleteFileW(unique);
            ok(deleted, "Could not remove the temporary file\n");
            if (deleted)
            {
                BOOL made = CreateDirectoryW(unique, NULL);
                ok(made, "Could not create the temporary folder\n");
                if (made)
                {
                    ObserveFolderOpenMenu(unique, 0);
                    ExerciseOpenInNewWindow(unique);
                    ok(RemoveDirectoryW(unique), "Could not remove the temporary folder\n");
                }
            }
        }
    }

    length = GetWindowsDirectoryW(windows, _countof(windows));
    ok(length >= 3 && length < _countof(windows) && windows[1] == L':', "Could not identify the system drive\n");
    if (length >= 3 && length < _countof(windows) && windows[1] == L':')
    {
        windows[3] = 0;
        ObserveFolderOpenMenu(windows, 1);
    }
    CoUninitialize();
}

static CComPtr<IShellView> GetBrowserView(IDispatch *dispatch, HWND *window)
{
    CComPtr<IServiceProvider> provider;
    dispatch->QueryInterface(IID_PPV_ARG(IServiceProvider, &provider));
    CComPtr<IShellBrowser> browser;
    CComPtr<IShellView> view;
    if (provider)
    {
        provider->QueryService(SID_STopLevelBrowser, IID_PPV_ARG(IShellBrowser, &browser));
        if (!browser)
            provider->QueryService(SID_SShellBrowser, IID_PPV_ARG(IShellBrowser, &browser));
    }
    if (browser)
    {
        browser->GetWindow(window);
        browser->QueryActiveShellView(&view);
    }
    if (!view || !*window)
    {
        CComPtr<IWebBrowserApp> app;
        dispatch->QueryInterface(IID_PPV_ARG(IWebBrowserApp, &app));
        SHANDLE_PTR handle;
        if (app && !*window && SUCCEEDED(app->get_HWND(&handle)))
            *window = reinterpret_cast<HWND>(handle);
        CComPtr<IDispatch> document;
        if (app && !view && SUCCEEDED(app->get_Document(&document)) && document)
        {
            document->QueryInterface(IID_PPV_ARG(IShellView, &view));
            if (!view)
                IUnknown_QueryService(document, SID_SFolderView, IID_PPV_ARG(IShellView, &view));
        }
    }
    return view;
}

static CComPtr<IShellView> WaitForExplorerView(IExplorerBrowser *browser, PCIDLIST_ABSOLUTE target)
{
    for (UINT attempt = 0; attempt < 100; ++attempt)
    {
        MSG message;
        while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&message);

        CComPtr<IFolderView> folderView;
        CComPtr<IPersistFolder2> folder;
        CComHeapPtr<ITEMIDLIST> current;
        CComPtr<IShellView> view;
        if (SUCCEEDED(browser->GetCurrentView(IID_PPV_ARG(IFolderView, &folderView))) && folderView &&
            SUCCEEDED(folderView->GetFolder(IID_PPV_ARG(IPersistFolder2, &folder))) && folder &&
            SUCCEEDED(folder->GetCurFolder(&current)) && current && ILIsEqual(current, target) &&
            SUCCEEDED(folderView->QueryInterface(IID_PPV_ARG(IShellView, &view))) && view)
            return view;
        Sleep(50);
    }
    return CComPtr<IShellView>();
}

static void CheckHostedOpenNewWindow(PCWSTR path, IShellView *view, HWND window, bool desktop)
{
    CComHeapPtr<ITEMIDLIST> absolute;
    HRESULT hr = SHParseDisplayName(path, NULL, &absolute, 0, NULL);
    ok(SUCCEEDED(hr) && absolute, "Unable to parse menu item, hr %#lx\n", hr);
    if (FAILED(hr) || !absolute)
        return;

    CComPtr<IShellFolder> parent;
    PCUITEMID_CHILD child;
    hr = SHBindToParent(absolute, IID_PPV_ARG(IShellFolder, &parent), &child);
    ok(SUCCEEDED(hr) && parent, "Unable to bind menu item parent, hr %#lx\n", hr);
    if (FAILED(hr) || !parent)
        return;

    static const UINT Flags[] = { CMF_NORMAL, CMF_EXTENDEDVERBS };
    for (UINT index = 0; index < _countof(Flags); ++index)
    {
        CComPtr<IContextMenu> context;
        hr = parent->GetUIObjectOf(window, 1, &child, IID_IContextMenu, NULL,
                                   reinterpret_cast<void **>(&context));
        ok(SUCCEEDED(hr) && context, "Unable to obtain menu, hr %#lx\n", hr);
        if (FAILED(hr) || !context)
            continue;

        hr = IUnknown_SetSite(context, view);
        ok(SUCCEEDED(hr), "Unable to set the shell view site, hr %#lx\n", hr);
        if (FAILED(hr))
            continue;

        HMENU popup = CreatePopupMenu();
        ok(popup != NULL, "Unable to create popup menu\n");
        if (!popup)
            continue;
        hr = context->QueryContextMenu(popup, 0, 1, 0x7fff, Flags[index]);
        ok(SUCCEEDED(hr), "Unable to populate the menu, hr %#lx\n", hr);

        if (SUCCEEDED(hr))
        {
            UINT found = 0;
            const INT count = GetMenuItemCount(popup);
            for (INT position = 0; position < count; ++position)
            {
                const UINT id = GetMenuItemID(popup, position);
                WCHAR verb[64] = {};
                if (!id || id > 0x7fff || FAILED(context->GetCommandString(id - 1, GCS_VERBW, NULL,
                    reinterpret_cast<LPSTR>(verb), _countof(verb))) || _wcsicmp(verb, L"opennewwindow"))
                    continue;
                ++found;
            }
            ok(found == !desktop, "Desktop %u flags %#x returned %u Open in new window entries\n",
               desktop, Flags[index], found);
        }
        DestroyMenu(popup);
    }
}

static void CheckExplorerOpenNewWindow(PCWSTR folder, PCIDLIST_ABSOLUTE absolute, PCWSTR computer)
{
    CComPtr<IExplorerBrowser> browser;
    HRESULT hr = CoCreateInstance(CLSID_ExplorerBrowser, NULL, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARG(IExplorerBrowser, &browser));
    ok(SUCCEEDED(hr) && browser, "Unable to create an Explorer browser, hr %#lx\n", hr);
    if (FAILED(hr) || !browser)
        return;

    HWND host = CreateWindowExW(0, L"Static", NULL, WS_OVERLAPPED, 0, 0, 320, 240,
                                NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(host != NULL, "Unable to create the Explorer host window\n");
    if (!host)
        return;

    RECT rect = {0, 0, 320, 240};
    FOLDERSETTINGS settings = {FVM_ICON, FWF_NOWEBVIEW};
    hr = browser->Initialize(host, &rect, &settings);
    ok(SUCCEEDED(hr), "Unable to initialize the Explorer browser, hr %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = browser->BrowseToIDList(absolute, SBSP_ABSOLUTE);
        ok(SUCCEEDED(hr), "Unable to browse to the test folder, hr %#lx\n", hr);
        if (SUCCEEDED(hr))
        {
            CComPtr<IShellView> view = WaitForExplorerView(browser, absolute);
            ok(view && SUCCEEDED(view->GetCurrentInfo(&settings)) && !(settings.fFlags & FWF_DESKTOP),
               "The Explorer view did not report non-desktop folder settings\n");
            if (view)
            {
                CheckHostedOpenNewWindow(folder, view, host, false);
                CheckHostedOpenNewWindow(computer, view, host, false);
            }
        }
        hr = browser->Destroy();
        ok(SUCCEEDED(hr), "Unable to destroy the Explorer browser, hr %#lx\n", hr);
    }
    DestroyWindow(host);
}

static void TestFolderOpenNewWindowHosts()
{
    CComPtr<IShellWindows> windows;
    HRESULT hr = CoCreateInstance(CLSID_ShellWindows, NULL, CLSCTX_LOCAL_SERVER, IID_PPV_ARG(IShellWindows, &windows));
    ok(SUCCEEDED(hr) && windows, "Unable to obtain shell windows, hr %#lx\n", hr);
    if (FAILED(hr) || !windows)
        return;

    CComVariant location((LONG)CSIDL_DESKTOP), root;
    CComPtr<IDispatch> dispatch;
    long desktopHandle = 0;
    hr = windows->FindWindowSW(&location, &root, SWC_DESKTOP, &desktopHandle, SWFO_NEEDDISPATCH, &dispatch);
    ok(SUCCEEDED(hr) && dispatch, "Unable to locate the desktop browser, hr %#lx\n", hr);
    if (FAILED(hr) || !dispatch)
        return;

    HWND desktopWindow = NULL;
    CComPtr<IShellView> desktop = GetBrowserView(dispatch, &desktopWindow);
    FOLDERSETTINGS settings;
    ok(desktop && SUCCEEDED(desktop->GetCurrentInfo(&settings)) && (settings.fFlags & FWF_DESKTOP),
       "The desktop view did not report FWF_DESKTOP\n");
    if (!desktop)
        return;

    static const WCHAR Computer[] = L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}";
    CheckHostedOpenNewWindow(Computer, desktop, desktopWindow, true);

    WCHAR desktopPath[MAX_PATH], folder[MAX_PATH];
    hr = SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY, NULL, SHGFP_TYPE_CURRENT, desktopPath);
    BOOL created = SUCCEEDED(hr) && GetTempFileNameW(desktopPath, L"mnu", 0, folder) &&
                   DeleteFileW(folder) && CreateDirectoryW(folder, NULL);
    ok(created, "Unable to create a temporary desktop folder\n");
    if (!created)
        return;

    CheckHostedOpenNewWindow(folder, desktop, desktopWindow, true);
    CComHeapPtr<ITEMIDLIST> absolute;
    hr = SHParseDisplayName(folder, NULL, &absolute, 0, NULL);
    ok(SUCCEEDED(hr) && absolute, "Unable to parse the test folder, hr %#lx\n", hr);
    if (SUCCEEDED(hr) && absolute)
        CheckExplorerOpenNewWindow(folder, absolute, Computer);
    ok(RemoveDirectoryW(folder), "Unable to remove the temporary desktop folder\n");
}

START_TEST(FolderOpenNewWindowHosts)
{
    if (!GetShellWindow())
    {
        skip("An interactive shell desktop is required\n");
        return;
    }

    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(SUCCEEDED(hr), "Unable to initialize COM, hr %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        TestFolderOpenNewWindowHosts();
        CoUninitialize();
    }
}
