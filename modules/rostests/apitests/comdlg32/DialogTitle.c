/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the default title of the item save dialog against the classic one
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>

#define COBJMACROS
#include <windows.h>
#include <commdlg.h>
#include <shobjidl.h>

static HHOOK g_hook;
static WCHAR g_title[128];
static UINT g_activations;

static LRESULT CALLBACK cbt_proc(int code, WPARAM wParam, LPARAM lParam)
{
    if (code == HCBT_ACTIVATE)
    {
        HWND hwnd = (HWND)wParam;
        WCHAR name[16];

        if (GetClassNameW(hwnd, name, ARRAYSIZE(name)) && !wcscmp(name, L"#32770") && GetDlgItem(hwnd, IDOK))
        {
            g_activations++;
            GetWindowTextW(hwnd, g_title, ARRAYSIZE(g_title));
            PostMessageW(hwnd, WM_COMMAND, IDCANCEL, 0);
        }
    }
    return CallNextHookEx(g_hook, code, wParam, lParam);
}

static UINT_PTR CALLBACK hook_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    return 0;
}

static void classic_title(PWSTR title, UINT size)
{
    WCHAR file[MAX_PATH] = L"";
    OPENFILENAMEW ofn = { sizeof(ofn) };

    ofn.lpstrFile = file;
    ofn.nMaxFile = ARRAYSIZE(file);
    ofn.Flags = OFN_EXPLORER | OFN_ENABLEHOOK;
    ofn.lpfnHook = hook_proc;
    g_activations = 0;
    g_title[0] = 0;
    ok_int(GetSaveFileNameW(&ofn), FALSE);
    ok(g_activations != 0, "The classic dialog was never activated\n");
    lstrcpynW(title, g_title, size);
}

static void item_title(REFCLSID clsid, PWSTR title, UINT size)
{
    IFileDialog *dialog;
    HRESULT hr;

    hr = CoCreateInstance(clsid, NULL, CLSCTX_INPROC_SERVER, &IID_IFileDialog, (void **)&dialog);
    ok(hr == S_OK, "CoCreateInstance returned 0x%08lx\n", hr);
    title[0] = 0;
    if (FAILED(hr))
        return;
    g_activations = 0;
    g_title[0] = 0;
    hr = IFileDialog_Show(dialog, NULL);
    ok(hr == HRESULT_FROM_WIN32(ERROR_CANCELLED), "Show returned 0x%08lx\n", hr);
    ok(g_activations != 0, "The item dialog was never activated\n");
    lstrcpynW(title, g_title, size);
    IFileDialog_Release(dialog);
}

START_TEST(DialogTitle)
{
    WCHAR classic[128], item[128];
    HRESULT hr;

    hr = CoInitialize(NULL);
    ok(SUCCEEDED(hr), "CoInitialize returned 0x%08lx\n", hr);
    g_hook = SetWindowsHookExW(WH_CBT, cbt_proc, NULL, GetCurrentThreadId());
    ok(g_hook != NULL, "SetWindowsHookExW failed: %lu\n", GetLastError());

    classic_title(classic, ARRAYSIZE(classic));
    item_title(&CLSID_FileSaveDialog, item, ARRAYSIZE(item));
    ok(classic[0] && !wcscmp(item, classic), "The save dialog is titled \"%ls\", the classic one \"%ls\"\n", item, classic);

    UnhookWindowsHookEx(g_hook);
    CoUninitialize();
}
