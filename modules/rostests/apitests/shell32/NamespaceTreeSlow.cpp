/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the folder tree answers while a server does not
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "shelltest.h"
#include <winsock2.h>
#include <shellutils.h>
#include "../include/waitlimit.h"

#define SHARE_PATH L"\\\\127.0.0.1\\lntheld"

struct HELD_SERVER
{
    SOCKET Listener;
    HANDLE Asked;
    HANDLE Left;
};

/* takes the connection, says so, and answers nothing until the client gives up */
static DWORD WINAPI HeldServerThread(PVOID Parameter)
{
    HELD_SERVER *Server = (HELD_SERVER *)Parameter;
    char Buffer[512];
    SOCKET Client = accept(Server->Listener, NULL, NULL);

    if (Client == INVALID_SOCKET)
        return 0;
    if (recv(Client, Buffer, sizeof(Buffer), 0) > 0)
        SetEvent(Server->Asked);
    while (recv(Client, Buffer, sizeof(Buffer), 0) > 0)
        ;
    SetEvent(Server->Left);
    closesocket(Client);
    return 0;
}

static BOOL StartServer(HELD_SERVER *Server)
{
    sockaddr_in Address = { 0 };

    Address.sin_family = AF_INET;
    Address.sin_port = htons(445);
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Server->Listener = socket(AF_INET, SOCK_STREAM, 0);
    return Server->Listener != INVALID_SOCKET &&
           !bind(Server->Listener, (sockaddr *)&Address, sizeof(Address)) && !listen(Server->Listener, 1);
}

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

#define LIMIT 300000    /* longer than a client waits for a server, so only a test that fails gets there */

START_TEST(NamespaceTreeSlow)
{
    CCoInit Init;
    HELD_SERVER Server = { INVALID_SOCKET };
    CComPtr<INameSpaceTreeControl> Control;
    CComPtr<IShellItem> Share, Next;
    CComPtr<IOleWindow> Window;
    HANDLE Thread = NULL;
    HWND Host = NULL, TreeHost = NULL;
    RECT Rect = { 0, 0, 200, 200 };
    WSADATA Data;
    MSG Message;
    ULONGLONG End;
    HRESULT hr;
    DWORD Result;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    if (!StartServer(&Server))
    {
        skip("Port 445 of this computer is taken: error %d\n", WSAGetLastError());
        goto Cleanup;
    }
    Server.Asked = CreateEventW(NULL, TRUE, FALSE, NULL);
    Server.Left = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (Server.Asked && Server.Left)
        Thread = CreateThread(NULL, 0, HeldServerThread, &Server, 0, NULL);
    ok(Thread != NULL, "The server of the test does not start, error %lu\n", GetLastError());
    if (!Thread)
        goto Cleanup;

    ok_hex(CreateUnseenFolder(SHARE_PATH, &Share), S_OK);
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
    hr = Control->SetItemState(Share, NSTCIS_EXPANDED, NSTCIS_EXPANDED);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        goto Cleanup;
    ok(!IsSet(Server.Left), "Expanding the folder waited for the server\n");

    End = GetTickCount64() + LIMIT;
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
    if (Host)
        DestroyWindow(Host);
    if (Server.Listener != INVALID_SOCKET)
        closesocket(Server.Listener);
    if (Thread)
    {
        AwaitThread(Thread);
        CloseHandle(Thread);
    }
    if (Server.Asked)
        CloseHandle(Server.Asked);
    if (Server.Left)
        CloseHandle(Server.Left);
    WSACleanup();
}
