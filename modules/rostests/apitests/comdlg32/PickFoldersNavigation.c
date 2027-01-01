/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests a refused navigation and a list selection in IFileOpenDialog with FOS_PICKFOLDERS
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#define COBJMACROS
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shlwapi.h>
#include <exdisp.h>
#include <shdispid.h>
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
    HWND owner;
    IFolderView *view;
    IConnectionPoint *point;
    DWORD cookie;
    BOOL started;
    BOOL selected;
    UINT accepted;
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

static HRESULT WINAPI view_QueryInterface(IDispatch *iface, REFIID riid, void **ppv)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IDispatch) || IsEqualIID(riid, &DIID_DShellFolderViewEvents))
    {
        *ppv = iface;
        IDispatch_AddRef(iface);
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI view_AddRef(IDispatch *iface)
{
    return 2;
}

static ULONG WINAPI view_Release(IDispatch *iface)
{
    return 1;
}

static HRESULT WINAPI view_GetTypeInfoCount(IDispatch *iface, UINT *count)
{
    *count = 0;
    return S_OK;
}

static HRESULT WINAPI view_GetTypeInfo(IDispatch *iface, UINT index, LCID locale, ITypeInfo **info)
{
    *info = NULL;
    return E_NOTIMPL;
}

static HRESULT WINAPI view_GetIDsOfNames(IDispatch *iface, REFIID riid, LPOLESTR *names, UINT count, LCID locale, DISPID *ids)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI view_Invoke(IDispatch *iface, DISPID id, REFIID riid, LCID locale, WORD flags,
                                  DISPPARAMS *params, VARIANT *result, EXCEPINFO *exception, UINT *error)
{
    if (id == DISPID_FILELISTENUMDONE && g_events && g_events->select)
        PostMessageW(g_events->owner, WM_APP, 0, 0);
    return S_OK;
}

static IDispatchVtbl view_vtbl =
{
    view_QueryInterface,
    view_AddRef,
    view_Release,
    view_GetTypeInfoCount,
    view_GetTypeInfo,
    view_GetIDsOfNames,
    view_Invoke
};

static void watch_folder(EVENTS *events)
{
    static IDispatch sink = { &view_vtbl };
    IServiceProvider *provider;
    IShellView *shell_view = NULL;
    IDispatch *background = NULL;
    IConnectionPointContainer *container = NULL;
    int count = 0;
    HRESULT hr;

    hr = IFileDialog_QueryInterface(events->file_dialog, &IID_IServiceProvider, (void **)&provider);
    if (SUCCEEDED(hr))
    {
        hr = IServiceProvider_QueryService(provider, &SID_SFolderView, &IID_IFolderView, (void **)&events->view);
        IServiceProvider_Release(provider);
    }
    if (SUCCEEDED(hr))
        hr = IFolderView_QueryInterface(events->view, &IID_IShellView, (void **)&shell_view);
    if (SUCCEEDED(hr))
        hr = IShellView_GetItemObject(shell_view, SVGIO_BACKGROUND, &IID_IDispatch, (void **)&background);
    if (SUCCEEDED(hr))
        hr = IDispatch_QueryInterface(background, &IID_IConnectionPointContainer, (void **)&container);
    if (SUCCEEDED(hr))
        hr = IConnectionPointContainer_FindConnectionPoint(container, &DIID_DShellFolderViewEvents, &events->point);
    if (SUCCEEDED(hr))
        hr = IConnectionPoint_Advise(events->point, (IUnknown *)&sink, &events->cookie);
    if (container)
        IConnectionPointContainer_Release(container);
    if (background)
        IDispatch_Release(background);
    if (shell_view)
        IShellView_Release(shell_view);
    if (SUCCEEDED(hr))
        hr = IFolderView_ItemCount(events->view, SVGIO_ALLVIEW, &count);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        PostMessageW(events->dialog, WM_COMMAND, IDCANCEL, 0);
    else if (count > 0)
        PostMessageW(events->owner, WM_APP, 0, 0);
}

static LRESULT CALLBACK owner_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    EVENTS *events = g_events;
    int count = 0;
    HRESULT hr;

    if (message == WM_APP && events && !events->started)
    {
        events->started = TRUE;
        if (events->select)
        {
            hr = IFolderView_ItemCount(events->view, SVGIO_ALLVIEW, &count);
            ok_hex(hr, S_OK);
            ok_int(count, 1);
            if (hr == S_OK && count == 1)
            {
                hr = IFolderView_SelectItem(events->view, 0, SVSI_SELECT | SVSI_FOCUSED);
                ok_hex(hr, S_OK);
            }
            if (hr != S_OK || count != 1)
                PostMessageW(events->dialog, WM_COMMAND, IDCANCEL, 0);
        }
        else
        {
            check_unmoved(events, events->file_dialog);
            press_ok(events);
        }
        return 0;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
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
    ++impl_from_events(iface)->accepted;
    return S_OK;
}

static HRESULT WINAPI events_OnFolderChanging(IFileDialogEvents *iface, IFileDialog *pfd, IShellItem *psi)
{
    EVENTS *This = impl_from_events(iface);

    if (!is_item(psi, This->folder))
        return S_OK;
    if (++This->requests == 1)
    {
        if (This->select)
            PostMessageW(This->dialog, WM_COMMAND, IDCANCEL, 0);
        else
            PostMessageW(This->owner, WM_APP, 0, 0);
        return E_FAIL;
    }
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
        {
            watch_folder(This);
            return S_OK;
        }
        hr = IFileDialog_SetFileName(pfd, FOLDER_NAME);
        ok_hex(hr, S_OK);
    }
    press_ok(This);
    return S_OK;
}

static HRESULT WINAPI events_OnSelectionChange(IFileDialogEvents *iface, IFileDialog *pfd)
{
    EVENTS *This = impl_from_events(iface);
    IShellItem *psi;

    if (This->select && This->started && !This->selected && IFileDialog_GetCurrentSelection(pfd, &psi) == S_OK)
    {
        This->selected = is_item(psi, This->folder);
        IShellItem_Release(psi);
        if (This->selected)
            press_ok(This);
    }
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
    if (!g_events)
        return;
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
        hr = IFileOpenDialog_Show(pfod, events->owner);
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
    WNDCLASSW cls = {0};
    HWND owner;
    IFileOpenDialog *pfod;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileOpenDialog, (void **)&pfod);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    cls.lpfnWndProc = owner_proc;
    cls.hInstance = GetModuleHandleW(NULL);
    cls.lpszClassName = L"PickFoldersNavigationOwner";
    if (!RegisterClassW(&cls))
    {
        ok(0, "RegisterClassW failed: %lu\n", GetLastError());
        IFileOpenDialog_Release(pfod);
        return;
    }
    owner = CreateWindowW(cls.lpszClassName, NULL, WS_OVERLAPPED, 0, 0, 0, 0, NULL, NULL, cls.hInstance, NULL);
    ok(owner != NULL, "CreateWindowW failed: %lu\n", GetLastError());
    if (owner)
    {
        events.owner = owner;
        events.file_dialog = (IFileDialog *)pfod;
        g_events = &events;
        show_dialog(pfod, &events);
        if (events.point)
        {
            if (events.cookie)
            {
                hr = IConnectionPoint_Unadvise(events.point, events.cookie);
                ok_hex(hr, S_OK);
            }
            IConnectionPoint_Release(events.point);
        }
        if (events.view)
            IFolderView_Release(events.view);
        g_events = NULL;
        DestroyWindow(owner);
    }
    UnregisterClassW(cls.lpszClassName, cls.hInstance);
    IFileOpenDialog_Release(pfod);
    ok_int(events.timed_out, FALSE);
    ok_int(events.started, TRUE);
    ok_int(events.selected, select);
    ok_int(events.accepted, 1);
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
