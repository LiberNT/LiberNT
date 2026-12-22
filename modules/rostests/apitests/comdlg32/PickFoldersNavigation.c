/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests a refused navigation and a list selection in IFileOpenDialog with FOS_PICKFOLDERS
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#define COBJMACROS
#include <windows.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shlwapi.h>
#include <strsafe.h>

#define FOLDER_NAME L"Chosen"

typedef struct
{
    IFileDialogEvents IFileDialogEvents_iface;
    BOOL select;
    LPCWSTR parent;
    LPCWSTR folder;
    IFileDialog *file_dialog;
    HWND dialog;
    BOOL selected;
    UINT changes;
    UINT requests;
    BOOL timed_out;
} EVENTS;

static EVENTS *g_events;

static EVENTS *impl_from_events(IFileDialogEvents *iface)
{
    return CONTAINING_RECORD(iface, EVENTS, IFileDialogEvents_iface);
}

static BOOL is_item(IShellItem *psi, LPCWSTR expected)
{
    LPWSTR path;
    BOOL ret;

    if (FAILED(IShellItem_GetDisplayName(psi, SIGDN_FILESYSPATH, &path)))
        return FALSE;
    ret = !lstrcmpiW(path, expected);
    CoTaskMemFree(path);
    return ret;
}

static void press_ok(EVENTS *This)
{
    ok_int(PostMessageW(This->dialog, WM_COMMAND, IDOK, 0), TRUE);
}

static void check_unmoved(EVENTS *This, IFileDialog *pfd)
{
    IShellItem *psi;
    LPWSTR name;
    HRESULT hr;

    hr = IFileDialog_GetFileName(pfd, &name);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        ok(!lstrcmpiW(name, FOLDER_NAME), "The name is %ls after a refused navigation\n", name);
        CoTaskMemFree(name);
    }
    hr = IFileDialog_GetFolder(pfd, &psi);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        ok(is_item(psi, This->parent), "The dialog left its folder after a refused navigation\n");
        IShellItem_Release(psi);
    }
    ok_int(This->changes, 1);
}

static void select_first_item(IFileDialog *pfd)
{
    IServiceProvider *psp;
    IFolderView *pfv;
    int count = 0;
    HRESULT hr;

    hr = IFileDialog_QueryInterface(pfd, &IID_IServiceProvider, (void **)&psp);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = IServiceProvider_QueryService(psp, &SID_SFolderView, &IID_IFolderView, (void **)&pfv);
    IServiceProvider_Release(psp);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = IFolderView_ItemCount(pfv, SVGIO_ALLVIEW, &count);
    ok_hex(hr, S_OK);
    ok_int(count, 1);
    hr = IFolderView_SelectItem(pfv, 0, SVSI_SELECT | SVSI_FOCUSED);
    ok_hex(hr, S_OK);
    IFolderView_Release(pfv);
}

static VOID CALLBACK item_created(HWINEVENTHOOK hook, DWORD event, HWND hwnd, LONG object, LONG child,
                                  DWORD thread, DWORD time)
{
    WCHAR name[32];

    if (object != OBJID_CLIENT || child <= 0 || !g_events->dialog || g_events->selected ||
        !IsChild(g_events->dialog, hwnd) || !GetClassNameW(hwnd, name, _countof(name)) ||
        lstrcmpiW(name, WC_LISTVIEWW))
    {
        return;
    }
    g_events->selected = TRUE;
    select_first_item(g_events->file_dialog);
    press_ok(g_events);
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

static ULONG WINAPI events_AddRef(IFileDialogEvents *iface)
{
    return 2;
}

static ULONG WINAPI events_Release(IFileDialogEvents *iface)
{
    return 1;
}

static HRESULT WINAPI events_OnFileOk(IFileDialogEvents *iface, IFileDialog *pfd)
{
    return S_OK;
}

static HRESULT WINAPI events_OnFolderChanging(IFileDialogEvents *iface, IFileDialog *pfd, IShellItem *psi)
{
    EVENTS *This = impl_from_events(iface);

    if (!is_item(psi, This->folder))
        return S_OK;
    if (++This->requests == 1)
    {
        press_ok(This);
        return E_FAIL;
    }
    check_unmoved(This, pfd);
    return S_OK;
}

static HRESULT WINAPI events_OnFolderChange(IFileDialogEvents *iface, IFileDialog *pfd)
{
    EVENTS *This = impl_from_events(iface);
    IOleWindow *pow;
    HRESULT hr;

    if (++This->changes == 1)
    {
        hr = IFileDialog_QueryInterface(pfd, &IID_IOleWindow, (void **)&pow);
        ok_hex(hr, S_OK);
        if (FAILED(hr))
            return S_OK;
        hr = IOleWindow_GetWindow(pow, &This->dialog);
        ok_hex(hr, S_OK);
        IOleWindow_Release(pow);
        if (This->select)
            return S_OK;
        hr = IFileDialog_SetFileName(pfd, FOLDER_NAME);
        ok_hex(hr, S_OK);
    }
    press_ok(This);
    return S_OK;
}

static HRESULT WINAPI events_OnSelectionChange(IFileDialogEvents *iface, IFileDialog *pfd)
{
    return S_OK;
}

static HRESULT WINAPI events_OnShareViolation(IFileDialogEvents *iface, IFileDialog *pfd, IShellItem *psi,
                                              FDE_SHAREVIOLATION_RESPONSE *pResponse)
{
    return S_OK;
}

static HRESULT WINAPI events_OnTypeChange(IFileDialogEvents *iface, IFileDialog *pfd)
{
    return S_OK;
}

static HRESULT WINAPI events_OnOverwrite(IFileDialogEvents *iface, IFileDialog *pfd, IShellItem *psi,
                                         FDE_OVERWRITE_RESPONSE *pResponse)
{
    return S_OK;
}

static IFileDialogEventsVtbl events_vtbl =
{
    events_QueryInterface,
    events_AddRef,
    events_Release,
    events_OnFileOk,
    events_OnFolderChanging,
    events_OnFolderChange,
    events_OnSelectionChange,
    events_OnShareViolation,
    events_OnTypeChange,
    events_OnOverwrite,
};

static VOID CALLBACK watchdog_proc(HWND hwnd, UINT msg, UINT_PTR id, DWORD time)
{
    g_events->timed_out = TRUE;
    if (g_events->dialog)
        PostMessageW(g_events->dialog, WM_COMMAND, IDCANCEL, 0);
}

static void show_dialog(IFileOpenDialog *pfod, EVENTS *events)
{
    FILEOPENDIALOGOPTIONS fos;
    IShellItem *psi;
    UINT_PTR watchdog;
    DWORD cookie;
    HRESULT hr;

    hr = IFileOpenDialog_GetOptions(pfod, &fos);
    ok_hex(hr, S_OK);
    hr = IFileOpenDialog_SetOptions(pfod, fos | FOS_PICKFOLDERS);
    ok_hex(hr, S_OK);
    hr = SHCreateItemFromParsingName(events->parent, NULL, &IID_IShellItem, (void **)&psi);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = IFileOpenDialog_SetFolder(pfod, psi);
    ok_hex(hr, S_OK);
    IShellItem_Release(psi);
    hr = IFileOpenDialog_Advise(pfod, &events->IFileDialogEvents_iface, &cookie);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    watchdog = SetTimer(NULL, 0, 5000, watchdog_proc);
    ok(watchdog != 0, "SetTimer failed: %lu\n", GetLastError());
    if (watchdog)
    {
        hr = IFileOpenDialog_Show(pfod, NULL);
        ok_hex(hr, S_OK);
        KillTimer(NULL, watchdog);
        if (hr == S_OK)
        {
            hr = IFileOpenDialog_GetResult(pfod, &psi);
            ok_hex(hr, S_OK);
            if (SUCCEEDED(hr))
            {
                ok(is_item(psi, events->folder), "The dialog returned another folder\n");
                IShellItem_Release(psi);
            }
        }
    }
    hr = IFileOpenDialog_Unadvise(pfod, cookie);
    ok_hex(hr, S_OK);
}

static void test_dialog(LPCWSTR parent, LPCWSTR folder, BOOL select, UINT changes, UINT requests)
{
    EVENTS events = { { &events_vtbl }, select, parent, folder };
    HWINEVENTHOOK hook = NULL;
    IFileOpenDialog *pfod;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileOpenDialog, (void **)&pfod);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    events.file_dialog = (IFileDialog *)pfod;
    g_events = &events;
    if (select)
    {
        hook = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_CREATE, NULL, item_created,
                               GetCurrentProcessId(), GetCurrentThreadId(), WINEVENT_OUTOFCONTEXT);
        ok(hook != NULL, "SetWinEventHook failed\n");
    }
    if (!select || hook)
        show_dialog(pfod, &events);
    if (hook)
        ok_int(UnhookWinEvent(hook), TRUE);
    IFileOpenDialog_Release(pfod);
    ok_int(events.timed_out, FALSE);
    ok_int(events.changes, changes);
    ok_int(events.requests, requests);
}

START_TEST(PickFoldersNavigation)
{
    WCHAR temp[MAX_PATH], parent[MAX_PATH], folder[MAX_PATH];
    BOOL created;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    ok(GetTempPathW(_countof(temp), temp) != 0, "GetTempPathW failed: %lu\n", GetLastError());
    ok(GetLongPathNameW(temp, parent, _countof(parent)) != 0, "GetLongPathNameW failed: %lu\n", GetLastError());
    ok(PathAppendW(parent, L"PickFoldersNavigation_apitest"), "PathAppendW failed\n");
    ok(PathCombineW(folder, parent, FOLDER_NAME) != NULL, "PathCombineW failed\n");
    created = CreateDirectoryW(parent, NULL);
    ok(created, "CreateDirectoryW failed: %lu\n", GetLastError());
    if (created)
    {
        created = CreateDirectoryW(folder, NULL);
        ok(created, "CreateDirectoryW failed: %lu\n", GetLastError());
        if (created)
        {
            trace("a refused navigation\n");
            test_dialog(parent, folder, FALSE, 2, 2);
            trace("a folder selected in the list\n");
            test_dialog(parent, folder, TRUE, 1, 0);
            ok_int(RemoveDirectoryW(folder), TRUE);
        }
        ok_int(RemoveDirectoryW(parent), TRUE);
    }
    CoUninitialize();
}
