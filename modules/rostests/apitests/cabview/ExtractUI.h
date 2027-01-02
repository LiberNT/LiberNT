/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Extract every item of a cabinet through the dialogs of the cabinet folder
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define CHILD_DONE 0x10000
#define WM_VISIT_DIALOG (WM_APP + 77)

static const GUID CLSID_CabinetFolder =
    { 0x0cd7a5c0, 0x9f37, 0x11ce, { 0xae, 0x65, 0x08, 0x00, 0x2b, 0x2e, 0x12, 0x62 } };

static const WCHAR *Destination;
static HANDLE Released;
static LONG References = 1;

static HRESULT WINAPI
Reference_QueryInterface(IUnknown *This, REFIID riid, void **Object)
{
    if (!IsEqualGUID(riid, &IID_IUnknown))
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }
    InterlockedIncrement(&References);
    *Object = This;
    return S_OK;
}

static ULONG WINAPI
Reference_AddRef(IUnknown *This)
{
    return InterlockedIncrement(&References);
}

static ULONG WINAPI
Reference_Release(IUnknown *This)
{
    LONG Count = InterlockedDecrement(&References);

    if (!Count)
        SetEvent(Released);
    return Count;
}

static IUnknownVtbl ReferenceVtbl = { Reference_QueryInterface, Reference_AddRef, Reference_Release };
static IUnknown Reference = { &ReferenceVtbl };

static LRESULT CALLBACK
MessageHook(int Code, WPARAM wParam, LPARAM lParam)
{
    MSG *Message = (MSG *)lParam;

    if (Code == HC_ACTION && wParam == PM_REMOVE && Message->message == WM_VISIT_DIALOG)
    {
        HWND Dialog = (HWND)Message->lParam;

        Message->message = WM_NULL;
        SendMessageW(Dialog, BFFM_SETSELECTIONW, TRUE, (LPARAM)Destination);
        PostMessageW(Dialog, WM_COMMAND, IDOK, 0);
    }
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static LRESULT CALLBACK
ActivateHook(int Code, WPARAM wParam, LPARAM lParam)
{
    if (Code == HCBT_ACTIVATE && !GetPropW((HWND)wParam, TEST_NAME))
    {
        SetPropW((HWND)wParam, TEST_NAME, (HANDLE)1);
        PostThreadMessageW(GetCurrentThreadId(), WM_VISIT_DIALOG, 0, wParam);
    }
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static DWORD
Extract(const WCHAR *Path)
{
    CMINVOKECOMMANDINFO Invoke = { sizeof(Invoke) };
    IPersistFolder *Persist;
    IShellFolder *Folder;
    IEnumIDList *List = NULL;
    IContextMenu *Menu;
    LPITEMIDLIST Pidl, Items[16];
    ULONG Count = 0;
    HMENU Popup;
    UINT Id;
    MSG Message;
    HRESULT hr;

    CoInitialize(NULL);
    hr = CoCreateInstance(&CLSID_CabinetFolder, NULL, CLSCTX_INPROC_SERVER, &IID_IPersistFolder, (void **)&Persist);
    if (SUCCEEDED(hr))
        hr = SHParseDisplayName(Path, NULL, &Pidl, 0, NULL);
    if (SUCCEEDED(hr))
        hr = IPersistFolder_Initialize(Persist, Pidl);
    if (SUCCEEDED(hr))
        hr = IPersistFolder_QueryInterface(Persist, &IID_IShellFolder, (void **)&Folder);
    if (SUCCEEDED(hr))
        hr = IShellFolder_EnumObjects(Folder, NULL, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS, &List);
    while (hr == S_OK && List && Count < ARRAYSIZE(Items) && IEnumIDList_Next(List, 1, &Items[Count], NULL) == S_OK)
        Count++;
    if (!Count)
        return 1;
    hr = IShellFolder_GetUIObjectOf(Folder, NULL, Count, (LPCITEMIDLIST *)Items, &IID_IContextMenu, NULL, (void **)&Menu);
    if (FAILED(hr))
        return 2;
    Popup = CreatePopupMenu();
    hr = IContextMenu_QueryContextMenu(Menu, Popup, 0, 1, 0x7fff, CMF_NORMAL);
    Id = GetMenuDefaultItem(Popup, FALSE, 0);
    if (FAILED(hr) || Id == (UINT)-1)
        return 3;

    Released = CreateEventW(NULL, TRUE, FALSE, NULL);
    SHSetThreadRef(&Reference);
    SetWindowsHookExW(WH_CBT, ActivateHook, NULL, GetCurrentThreadId());
    SetWindowsHookExW(WH_GETMESSAGE, MessageHook, NULL, GetCurrentThreadId());
    Invoke.lpVerb = MAKEINTRESOURCEA(Id - 1);
    Invoke.nShow = SW_SHOWNORMAL;
    hr = IContextMenu_InvokeCommand(Menu, &Invoke);
    SHSetThreadRef(NULL);
    Reference_Release(&Reference);
    while (MsgWaitForMultipleObjects(1, &Released, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    return SUCCEEDED(hr) ? CHILD_DONE : 4;
}
