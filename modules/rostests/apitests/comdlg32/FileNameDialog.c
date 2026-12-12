/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which dialog GetOpenFileName and GetSaveFileName show and what they return
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>

#include <windows.h>
#include <commdlg.h>
#include <dlgs.h>
#include <cderr.h>
#include <strsafe.h>

static HHOOK g_hook;
static UINT g_activations;
static BOOL g_look_in;
static WPARAM g_command;

static LRESULT CALLBACK cbt_proc(int code, WPARAM wParam, LPARAM lParam)
{
    if (code == HCBT_ACTIVATE)
    {
        HWND hwnd = (HWND)wParam;
        WCHAR name[16];

        if (GetClassNameW(hwnd, name, ARRAYSIZE(name)) && !wcscmp(name, L"#32770") && GetDlgItem(hwnd, IDOK))
        {
            g_activations++;
            if (GetDlgItem(hwnd, cmb2))
                g_look_in = TRUE;
            PostMessageW(hwnd, WM_COMMAND, g_command, 0);
        }
    }
    return CallNextHookEx(g_hook, code, wParam, lParam);
}

static WCHAR g_dir[MAX_PATH];
static const WCHAR g_filter[] = L"Text\0*.txt\0All\0*.*\0";

static void init_ofn(OPENFILENAMEW *ofn, PWSTR file, DWORD size, PWSTR title, PCWSTR name, DWORD flags)
{
    ZeroMemory(ofn, sizeof(*ofn));
    StringCchCopyW(file, size, name);
    title[0] = 0;
    ofn->lStructSize = sizeof(*ofn);
    ofn->lpstrFile = file;
    ofn->nMaxFile = size;
    ofn->lpstrFileTitle = title;
    ofn->nMaxFileTitle = MAX_PATH;
    ofn->lpstrInitialDir = g_dir;
    ofn->lpstrFilter = g_filter;
    ofn->nFilterIndex = 1;
    ofn->Flags = flags;
}

static BOOL run(BOOL save, OPENFILENAMEW *ofn, WPARAM command)
{
    BOOL ret;

    g_activations = 0;
    g_look_in = FALSE;
    g_command = command;
    SetCurrentDirectoryW(L"C:\\");
    ret = save ? GetSaveFileNameW(ofn) : GetOpenFileNameW(ofn);
    ok(g_activations != 0, "The dialog was never activated\n");
    return ret;
}

static UINT_PTR CALLBACK hook_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    return 0;
}

static void test_kind(void)
{
    WCHAR file[MAX_PATH], title[MAX_PATH];
    OPENFILENAMEW ofn;

    init_ofn(&ofn, file, ARRAYSIZE(file), title, L"", OFN_EXPLORER);
    ok_int(run(TRUE, &ofn, IDCANCEL), FALSE);
    ok_hex(CommDlgExtendedError(), 0);
    ok(!g_look_in, "The save dialog without a hook has the Save in box of the old dialog\n");

    init_ofn(&ofn, file, ARRAYSIZE(file), title, L"", 0);
    ok_int(run(TRUE, &ofn, IDCANCEL), FALSE);
    ok(!g_look_in, "The save dialog without flags has the Save in box of the old dialog\n");

    init_ofn(&ofn, file, ARRAYSIZE(file), title, L"", OFN_EXPLORER | OFN_ENABLEHOOK);
    ofn.lpfnHook = hook_proc;
    ok_int(run(TRUE, &ofn, IDCANCEL), FALSE);
    ok(g_look_in, "The save dialog with a hook has no Save in box\n");

    init_ofn(&ofn, file, ARRAYSIZE(file), title, L"", OFN_EXPLORER | OFN_FILEMUSTEXIST);
    ok_int(run(FALSE, &ofn, IDCANCEL), FALSE);
    ok_hex(CommDlgExtendedError(), 0);
    ok(!g_look_in, "The open dialog without a hook has the Look in box of the old dialog\n");

    init_ofn(&ofn, file, ARRAYSIZE(file), title, L"", OFN_EXPLORER);
    ofn.nFilterIndex = 0;
    ok_int(run(FALSE, &ofn, IDCANCEL), FALSE);
    ok_int(ofn.nFilterIndex, 1);

    init_ofn(&ofn, file, ARRAYSIZE(file), title, L"", OFN_EXPLORER);
    ofn.nFilterIndex = 9;
    ok_int(run(FALSE, &ofn, IDCANCEL), FALSE);
    ok_int(ofn.nFilterIndex, 2);
}

static void test_save(PCWSTR name, PCWSTR defext, DWORD index, DWORD flags, PCWSTR expected, int line)
{
    WCHAR file[MAX_PATH], title[MAX_PATH], want[MAX_PATH], cwd[MAX_PATH];
    OPENFILENAMEW ofn;
    PCWSTR dot;
    BOOL ret;

    init_ofn(&ofn, file, ARRAYSIZE(file), title, name, OFN_EXPLORER | flags);
    ofn.lpstrDefExt = defext;
    ofn.nFilterIndex = index;
    ret = run(TRUE, &ofn, IDOK);
    GetCurrentDirectoryW(ARRAYSIZE(cwd), cwd);

    StringCchPrintfW(want, ARRAYSIZE(want), L"%s\\%s", g_dir, expected);
    dot = wcsrchr(expected, L'.');
    ok_(__FILE__, line)(ret == TRUE, "GetSaveFileNameW returned %d, error 0x%lx\n", ret, CommDlgExtendedError());
    ok_(__FILE__, line)(!lstrcmpiW(file, want), "Got \"%ls\", expected \"%ls\"\n", file, want);
    ok_(__FILE__, line)(ofn.nFileOffset == lstrlenW(g_dir) + 1, "nFileOffset %u\n", ofn.nFileOffset);
    ok_(__FILE__, line)(ofn.nFileExtension == (dot ? lstrlenW(g_dir) + 1 + (dot - expected) + 1 : 0),
                        "nFileExtension %u\n", ofn.nFileExtension);
    ok_(__FILE__, line)(ofn.nFilterIndex == index, "nFilterIndex %lu\n", ofn.nFilterIndex);
    ok_(__FILE__, line)(!lstrcmpiW(title, expected), "lpstrFileTitle \"%ls\"\n", title);
    ok_(__FILE__, line)(ofn.Flags == (OFN_EXPLORER | flags), "Flags 0x%lx\n", ofn.Flags);
    ok_(__FILE__, line)(!lstrcmpiW(cwd, (flags & OFN_NOCHANGEDIR) ? L"C:\\" : g_dir), "Current directory \"%ls\"\n", cwd);
    ok_(__FILE__, line)(!g_look_in, "The save dialog has the Save in box of the old dialog\n");
}

static void test_results(void)
{
    WCHAR title[MAX_PATH], shortbuf[8];
    OPENFILENAMEW ofn;
    OPENFILENAMEA ofna;
    CHAR filea[MAX_PATH], dira[MAX_PATH];
    BOOL ret;

    test_save(L"x.txt", NULL, 1, 0, L"x.txt", __LINE__);
    test_save(L"x", L"txt", 1, 0, L"x.txt", __LINE__);
    test_save(L"x", NULL, 1, 0, L"x", __LINE__);
    test_save(L"x", L"log", 2, 0, L"x.log", __LINE__);
    test_save(L"x.txt", NULL, 1, OFN_NOCHANGEDIR, L"x.txt", __LINE__);

    init_ofn(&ofn, shortbuf, ARRAYSIZE(shortbuf), title, L"x.txt", OFN_EXPLORER);
    ret = run(TRUE, &ofn, IDOK);
    ok_int(ret, FALSE);
    ok_hex(CommDlgExtendedError(), FNERR_BUFFERTOOSMALL);
    ok_int(*(WORD *)shortbuf, lstrlenW(g_dir) + 1 + 5 + 1);

    WideCharToMultiByte(CP_ACP, 0, g_dir, -1, dira, ARRAYSIZE(dira), NULL, NULL);
    ZeroMemory(&ofna, sizeof(ofna));
    lstrcpyA(filea, "x.txt");
    ofna.lStructSize = sizeof(ofna);
    ofna.lpstrFile = filea;
    ofna.nMaxFile = ARRAYSIZE(filea);
    ofna.lpstrInitialDir = dira;
    ofna.lpstrFilter = "Text\0*.txt\0All\0*.*\0";
    ofna.nFilterIndex = 1;
    ofna.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR;
    g_activations = 0;
    g_look_in = FALSE;
    g_command = IDOK;
    ret = GetSaveFileNameA(&ofna);
    ok_int(ret, TRUE);
    ok(!g_look_in, "The ANSI save dialog has the Save in box of the old dialog\n");
    ok(!lstrcmpiA(filea + ofna.nFileOffset, "x.txt"), "Got \"%s\" at offset %u\n", filea, ofna.nFileOffset);
    ok_int(ofna.nFileExtension, ofna.nFileOffset + 2);
    ok(!_strnicmp(filea, dira, lstrlenA(dira)), "Got \"%s\"\n", filea);
}

START_TEST(FileNameDialog)
{
    WCHAR temp[MAX_PATH], path[MAX_PATH];
    HANDLE file;

    GetTempPathW(ARRAYSIZE(temp), temp);
    StringCchCatW(temp, ARRAYSIZE(temp), L"comdlg32_FileNameDialog");
    CreateDirectoryW(temp, NULL);
    ok(GetLongPathNameW(temp, g_dir, ARRAYSIZE(g_dir)) != 0, "GetLongPathNameW failed: %lu\n", GetLastError());
    StringCchPrintfW(path, ARRAYSIZE(path), L"%s\\y.txt", g_dir);
    file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(file != INVALID_HANDLE_VALUE, "CreateFileW failed: %lu\n", GetLastError());
    CloseHandle(file);

    g_hook = SetWindowsHookExW(WH_CBT, cbt_proc, NULL, GetCurrentThreadId());
    ok(g_hook != NULL, "SetWindowsHookExW failed: %lu\n", GetLastError());

    test_kind();
    test_results();

    UnhookWindowsHookEx(g_hook);
    DeleteFileW(path);
    RemoveDirectoryW(g_dir);
    SetCurrentDirectoryW(temp);
    SetCurrentDirectoryW(L"C:\\");
}
