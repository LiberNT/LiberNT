/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests keyboard navigation of the common Open dialog
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shlwapi.h>
#include <strsafe.h>

static IFileDialog *g_pfd;
static HWND g_dialog;
static UINT_PTR g_timer;
static UINT g_ticks;
static BOOL g_sent;
static WCHAR g_root[MAX_PATH];
static WCHAR g_start[MAX_PATH];
static WCHAR g_result[MAX_PATH];

static void get_folder(WCHAR *out)
{
    IShellItem *psi;
    PWSTR name;

    out[0] = UNICODE_NULL;
    if (SUCCEEDED(IFileDialog_GetFolder(g_pfd, &psi)))
    {
        if (SUCCEEDED(IShellItem_GetDisplayName(psi, SIGDN_FILESYSPATH, &name)))
        {
            StringCchCopyW(out, MAX_PATH, name);
            CoTaskMemFree(name);
        }
        IShellItem_Release(psi);
    }
}

static void send_alt_up(void)
{
    INPUT in[4] = { 0 };

    in[0].type = INPUT_KEYBOARD;
    in[0].ki.wVk = VK_MENU;
    in[1].type = INPUT_KEYBOARD;
    in[1].ki.wVk = VK_UP;
    in[2].type = INPUT_KEYBOARD;
    in[2].ki.wVk = VK_UP;
    in[2].ki.dwFlags = KEYEVENTF_KEYUP;
    in[3].type = INPUT_KEYBOARD;
    in[3].ki.wVk = VK_MENU;
    in[3].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(4, in, sizeof(INPUT));
}

static VOID CALLBACK timer_proc(HWND hwnd, UINT msg, UINT_PTR id, DWORD time)
{
    WCHAR now[MAX_PATH];

    if (!g_dialog)
        return;

    get_folder(now);
    g_ticks++;

    if (!g_sent)
    {
        if (g_ticks < 15 || lstrcmpiW(now, g_start))
            return;
        SetForegroundWindow(g_dialog);
        SetFocus(GetDlgItem(g_dialog, 1148));
        send_alt_up();
        g_sent = TRUE;
        g_ticks = 0;
        return;
    }

    if (lstrcmpiW(now, g_start) || g_ticks > 30)
    {
        StringCchCopyW(g_result, MAX_PATH, now);
        KillTimer(NULL, g_timer);
        PostMessageW(g_dialog, WM_COMMAND, IDCANCEL, 0);
    }
}

static HRESULT WINAPI events_QueryInterface(IFileDialogEvents *iface, REFIID riid, void **ppv)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IFileDialogEvents))
    {
        *ppv = iface;
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI events_AddRef(IFileDialogEvents *iface) { return 2; }
static ULONG WINAPI events_Release(IFileDialogEvents *iface) { return 1; }
static HRESULT WINAPI events_OnFileOk(IFileDialogEvents *iface, IFileDialog *pfd) { return S_OK; }
static HRESULT WINAPI events_OnFolderChanging(IFileDialogEvents *iface, IFileDialog *pfd, IShellItem *psi) { return S_OK; }

static HRESULT WINAPI events_OnFolderChange(IFileDialogEvents *iface, IFileDialog *pfd)
{
    if (!g_dialog)
    {
        IOleWindow *pow;
        if (SUCCEEDED(IFileDialog_QueryInterface(pfd, &IID_IOleWindow, (void **)&pow)))
        {
            IOleWindow_GetWindow(pow, &g_dialog);
            IOleWindow_Release(pow);
        }
        g_timer = SetTimer(NULL, 0, 100, timer_proc);
    }
    return S_OK;
}

static HRESULT WINAPI events_OnSelectionChange(IFileDialogEvents *iface, IFileDialog *pfd) { return S_OK; }
static HRESULT WINAPI events_OnShareViolation(IFileDialogEvents *iface, IFileDialog *pfd, IShellItem *psi,
                                              FDE_SHAREVIOLATION_RESPONSE *pResponse)
{
    return S_OK;
}
static HRESULT WINAPI events_OnTypeChange(IFileDialogEvents *iface, IFileDialog *pfd) { return S_OK; }
static HRESULT WINAPI events_OnOverwrite(IFileDialogEvents *iface, IFileDialog *pfd, IShellItem *psi,
                                         FDE_OVERWRITE_RESPONSE *pResponse)
{
    return S_OK;
}

static IFileDialogEventsVtbl events_vtbl =
{
    events_QueryInterface, events_AddRef, events_Release, events_OnFileOk, events_OnFolderChanging,
    events_OnFolderChange, events_OnSelectionChange, events_OnShareViolation, events_OnTypeChange,
    events_OnOverwrite,
};

START_TEST(ListKeyboard)
{
    IFileDialogEvents events = { &events_vtbl };
    WCHAR temp[MAX_PATH], path[MAX_PATH];
    IShellItem *psi;
    IFileOpenDialog *pfod;
    DWORD cookie;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok_hex(hr, S_OK);

    GetTempPathW(_countof(temp), temp);
    GetLongPathNameW(temp, g_root, _countof(g_root));
    PathRemoveBackslashW(g_root);
    StringCchCatW(g_root, _countof(g_root), L"\\ListKeyboard_apitest");
    StringCchPrintfW(g_start, _countof(g_start), L"%s\\sub1", g_root);
    StringCchPrintfW(path, _countof(path), L"%s\\sub1", g_root);
    SHCreateDirectoryExW(NULL, path, NULL);

    hr = CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileOpenDialog,
                          (void **)&pfod);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        g_pfd = (IFileDialog *)pfod;
        hr = SHCreateItemFromParsingName(g_start, NULL, &IID_IShellItem, (void **)&psi);
        ok_hex(hr, S_OK);
        IFileOpenDialog_SetFolder(pfod, psi);
        IShellItem_Release(psi);
        IFileOpenDialog_Advise(pfod, &events, &cookie);
        IFileOpenDialog_Show(pfod, NULL);
        IFileOpenDialog_Unadvise(pfod, cookie);
        IFileOpenDialog_Release(pfod);

        ok(g_sent, "The key was never sent\n");
        ok(!lstrcmpiW(g_result, g_root), "Alt+Up in the filename box: folder is %ls, expected %ls\n",
           g_result, g_root);
    }

    RemoveDirectoryW(g_start);
    RemoveDirectoryW(g_root);
    CoUninitialize();
}
