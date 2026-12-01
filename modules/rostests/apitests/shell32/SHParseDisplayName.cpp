/*
 * PROJECT:         ReactOS API tests
 * LICENSE:         LGPLv2.1+ - See COPYING.LIB in the top level directory
 * PURPOSE:         Test for SHParseDisplayName
 * PROGRAMMERS:     Thomas Faber <thomas.faber@reactos.org>
 */

#include "shelltest.h"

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
