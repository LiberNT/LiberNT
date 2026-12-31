/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the folder tree answers while a server does not
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "shelltest.h"
#include <winsock2.h>
#include <shellutils.h>
#include "../include/heldserver.h"

static BOOL IsSet(HANDLE Event)
{
    return WaitForSingleObject(Event, 0) == WAIT_OBJECT_0;
}

class CFolderData : public IFileSystemBindData
{
public:
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        *ppv = IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IFileSystemBindData) ? static_cast<IFileSystemBindData *>(this)
                                                                                           : NULL;
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP SetFindData(const WIN32_FIND_DATAW *) override { return S_OK; }
    STDMETHODIMP GetFindData(WIN32_FIND_DATAW *Data) override
    {
        ZeroMemory(Data, sizeof(*Data));
        Data->dwFileAttributes = FILE_ATTRIBUTE_DIRECTORY;
        return S_OK;
    }
};

#define WM_LISTENER (WM_APP + 1)

static UINT s_Heard;

static LRESULT CALLBACK ListenerProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_LISTENER)
    {
        s_Heard++;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

/* an item for a folder that nobody has looked at */
static HRESULT CreateUnseenFolder(PCWSTR Path, IShellItem **Item)
{
    CFolderData Data;
    CComPtr<IBindCtx> Context;
    HRESULT hr = CreateBindCtx(0, &Context);

    if (SUCCEEDED(hr))
        hr = Context->RegisterObjectParam((LPOLESTR)STR_FILE_SYS_BIND_DATA, &Data);
    return SUCCEEDED(hr) ? SHCreateItemFromParsingName(Path, Context, IID_PPV_ARG(IShellItem, Item)) : hr;
}

START_TEST(NamespaceTreeSlow)
{
    CCoInit Init;
    HELD_SERVER Server;
    CComPtr<INameSpaceTreeControl> Control;
    CComPtr<IShellItem> Share, Next, Folder;
    CComPtr<IOleWindow> Window;
    WCHAR Path[MAX_PATH];
    HWND Host = NULL, TreeHost = NULL, Listener = NULL;
    CComHeapPtr<ITEMIDLIST> Marker;
    SHChangeNotifyEntry Entry = {};
    WNDCLASSW Class = {};
    ULONG Id = 0;
    RECT Rect = { 0, 0, 200, 200 };
    WSADATA Data;
    MSG Message;
    ULONGLONG End;
    HRESULT hr;
    DWORD Result;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    if (!StartHeldServer(&Server))
    {
        skip("Port 445 of this computer is taken: error %d\n", WSAGetLastError());
        WSACleanup();
        return;
    }
    Class.lpfnWndProc = ListenerProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"NamespaceTreeSlow";
    RegisterClassW(&Class);
    Listener = CreateWindowW(Class.lpszClassName, NULL, 0, 0, 0, 0, 0, NULL, NULL, Class.hInstance, NULL);
    ok_hex(SHGetSpecialFolderLocation(NULL, CSIDL_WINDOWS, &Marker), S_OK);
    Entry.pidl = Marker;
    if (Listener && Marker)
        Id = SHChangeNotifyRegister(Listener, SHCNRF_ShellLevel, SHCNE_ATTRIBUTES, WM_LISTENER, 1, &Entry);
    ok(Id != 0, "The listener could not be registered\n");
    if (!Id)
        goto Cleanup;
    HeldServerPath(1, L"\\lntheld", Path, _countof(Path));
    ok_hex(CreateUnseenFolder(Path, &Share), S_OK);
    Host = CreateWindowW(L"static", L"host", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 300, 300, NULL, NULL, NULL, NULL);
    hr = CoCreateInstance(CLSID_NamespaceTreeControl, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(INameSpaceTreeControl, &Control));
    ok_hex(hr, S_OK);
    if (FAILED(hr) || !Share)
        goto Cleanup;
    hr = Control->Initialize(Host, &Rect, NSTCS_HASEXPANDOS | NSTCS_ROOTHASEXPANDO);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        goto Cleanup;
    hr = Control->AppendRoot(Share, SHCONTF_FOLDERS, NSTCRS_VISIBLE, NULL);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        goto Cleanup;
    ok(!IsSet(Server.Left), "Adding the folder waited for the server\n");
    HeldServerPath(1, L"\\lntheld\\folder", Path, _countof(Path));
    ok_hex(CreateUnseenFolder(Path, &Folder), S_OK);
    ok_hex(Folder ? Control->AppendRoot(Folder, SHCONTF_FOLDERS, NSTCRS_VISIBLE, NULL) : E_FAIL, S_OK);
    SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_PATHW | SHCNF_FLUSH, Path, NULL);
    s_Heard = 0;
    SHChangeNotify(SHCNE_ATTRIBUTES, SHCNF_IDLIST | SHCNF_FLUSH, Marker, NULL);
    while (!s_Heard && GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    ok(!IsSet(Server.Asked), "A change of the folder asked the server\n");
    hr = Control->SetItemState(Share, NSTCIS_EXPANDED, NSTCIS_EXPANDED);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        goto Cleanup;
    ok(!IsSet(Server.Left), "Expanding the folder waited for the server\n");

    End = GetTickCount64() + HELD_LIMIT;
    while ((Result = WaitWithMessages(1, &Server.Asked, QS_ALLINPUT, End)) == WAIT_OBJECT_0 + 1)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    ok(Result == WAIT_OBJECT_0, "The server was not asked, %lu\n", Result);
    ok_hex(Control->GetNextItem(Share, NSTCGNI_CHILD, &Next), S_FALSE);
    ok_hex(Control->SetItemState(Share, NSTCIS_EXPANDED, NSTCIS_NONE), S_OK);
    ok_hex(Control->SetItemState(Share, NSTCIS_EXPANDED, NSTCIS_EXPANDED), S_OK);
    ok(!IsSet(Server.Left), "Expanding the folder again waited for the server\n");
    ok_hex(Control->QueryInterface(IID_PPV_ARG(IOleWindow, &Window)), S_OK);
    if (!Window)
        goto Cleanup;
    ok_hex(Window->GetWindow(&TreeHost), S_OK);
    ok(DestroyWindow(TreeHost), "DestroyWindow failed with error %lu\n", GetLastError());
    ok(!IsSet(Server.Left), "Closing the tree waited for the server\n");

Cleanup:
    if (Id)
        SHChangeNotifyDeregister(Id);
    if (Listener)
        DestroyWindow(Listener);
    if (Host)
        DestroyWindow(Host);
    EndHeldServer(&Server);
    WSACleanup();
}
