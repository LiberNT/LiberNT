/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which extension IFileSaveDialog adds to the typed file name
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>

#define COBJMACROS
#include <windows.h>
#include <shobjidl.h>
#include <strsafe.h>

static HHOOK g_hook;
static UINT g_activations;

static LRESULT CALLBACK cbt_proc(int code, WPARAM wParam, LPARAM lParam)
{
    if (code == HCBT_ACTIVATE)
    {
        WCHAR name[16];

        if (GetClassNameW((HWND)wParam, name, ARRAYSIZE(name)) &&
            !wcscmp(name, L"#32770") && GetDlgItem((HWND)wParam, IDOK))
        {
            g_activations++;
            PostMessageW((HWND)wParam, WM_COMMAND, IDOK, 0);
        }
    }
    return CallNextHookEx(g_hook, code, wParam, lParam);
}

static const COMDLG_FILTERSPEC g_types[] =
{
    { L"Text", L"*.txt" },
    { L"All", L"*.*" },
    { L"Logs", L"*.log;*.out" },
};

static void test_save(PCWSTR dir, PCWSTR name, PCWSTR defext, UINT index, PCWSTR expected, int line)
{
    IFileSaveDialog *dialog;
    IShellItem *item;
    PWSTR path = NULL;
    WCHAR want[MAX_PATH];
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_FileSaveDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileSaveDialog, (void **)&dialog);
    ok_(__FILE__, line)(hr == S_OK, "CoCreateInstance returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return;

    ok_(__FILE__, line)(IFileSaveDialog_SetFileTypes(dialog, ARRAYSIZE(g_types), g_types) == S_OK, "SetFileTypes failed\n");
    if (index)
        ok_(__FILE__, line)(IFileSaveDialog_SetFileTypeIndex(dialog, index) == S_OK, "SetFileTypeIndex failed\n");
    if (defext)
        ok_(__FILE__, line)(IFileSaveDialog_SetDefaultExtension(dialog, defext) == S_OK, "SetDefaultExtension failed\n");

    hr = SHCreateItemFromParsingName(dir, NULL, &IID_IShellItem, (void **)&item);
    ok_(__FILE__, line)(hr == S_OK, "SHCreateItemFromParsingName returned 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        ok_(__FILE__, line)(IFileSaveDialog_SetFolder(dialog, item) == S_OK, "SetFolder failed\n");
        IShellItem_Release(item);
    }
    ok_(__FILE__, line)(IFileSaveDialog_SetFileName(dialog, name) == S_OK, "SetFileName failed\n");

    g_activations = 0;
    hr = IFileSaveDialog_Show(dialog, NULL);
    ok_(__FILE__, line)(hr == S_OK, "Show returned 0x%08lx\n", hr);
    ok_(__FILE__, line)(g_activations == 1, "The dialog was activated %u times\n", g_activations);

    if (SUCCEEDED(hr))
    {
        hr = IFileSaveDialog_GetResult(dialog, &item);
        ok_(__FILE__, line)(hr == S_OK, "GetResult returned 0x%08lx\n", hr);
        if (SUCCEEDED(hr))
        {
            hr = IShellItem_GetDisplayName(item, SIGDN_FILESYSPATH, &path);
            ok_(__FILE__, line)(hr == S_OK, "GetDisplayName returned 0x%08lx\n", hr);
            IShellItem_Release(item);
        }
    }

    StringCchPrintfW(want, ARRAYSIZE(want), L"%s\\%s", dir, expected);
    ok_(__FILE__, line)(path && !lstrcmpiW(path, want), "Saving \"%ls\" gave \"%ls\", expected \"%ls\"\n",
                        name, path ? path : L"(null)", want);
    CoTaskMemFree(path);

    IFileSaveDialog_Release(dialog);
}

START_TEST(SaveExtension)
{
    WCHAR temp[MAX_PATH], dir[MAX_PATH];
    HRESULT hr;

    hr = CoInitialize(NULL);
    ok(SUCCEEDED(hr), "CoInitialize returned 0x%08lx\n", hr);

    GetTempPathW(ARRAYSIZE(temp), temp);
    StringCchCatW(temp, ARRAYSIZE(temp), L"comdlg32_SaveExtension");
    CreateDirectoryW(temp, NULL);
    ok(GetLongPathNameW(temp, dir, ARRAYSIZE(dir)) != 0, "GetLongPathNameW failed: %lu\n", GetLastError());

    g_hook = SetWindowsHookExW(WH_CBT, cbt_proc, NULL, GetCurrentThreadId());
    ok(g_hook != NULL, "SetWindowsHookExW failed: %lu\n", GetLastError());

    test_save(dir, L"x", NULL, 0, L"x", __LINE__);
    test_save(dir, L"x", NULL, 3, L"x", __LINE__);
    test_save(dir, L"x.zzq", NULL, 1, L"x.zzq", __LINE__);
    test_save(dir, L"x", L"log", 1, L"x.txt", __LINE__);
    test_save(dir, L"x", L"log", 2, L"x.log", __LINE__);
    test_save(dir, L"x", L"log", 3, L"x.log", __LINE__);
    test_save(dir, L"x", L"out", 3, L"x.out", __LINE__);
    test_save(dir, L"x.txt", L"log", 2, L"x.txt", __LINE__);
    test_save(dir, L"x.TXT", L"log", 1, L"x.TXT", __LINE__);
    test_save(dir, L"x.zzq", L"log", 1, L"x.zzq.txt", __LINE__);

    UnhookWindowsHookEx(g_hook);
    RemoveDirectoryW(dir);
    CoUninitialize();
}
