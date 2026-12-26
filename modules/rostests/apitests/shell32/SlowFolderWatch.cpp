/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for watching a folder whose server does not answer
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "shelltest.h"
#include <winsock2.h>
#include <shellutils.h>
#include <heldserver.h>
#include "../include/waitlimit.h"

#define WM_FOLDER_CHANGED (WM_APP + 1)

typedef struct
{
    HWND Window;
    PCWSTR Path;
    BOOL Ask;        /* the item comes from the folder itself, so it has its long name */
    UINT Message;
    ULONG Id;
} WATCH;

static UINT Changes[2];

static LRESULT CALLBACK WatchProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message >= WM_FOLDER_CHANGED && Message < WM_FOLDER_CHANGED + _countof(Changes))
        Changes[Message - WM_FOLDER_CHANGED]++;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

class CKnownDirectory : public IFileSystemBindData
{
public:
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        *ppv = riid == IID_IUnknown || riid == IID_IFileSystemBindData ? static_cast<IFileSystemBindData *>(this) : NULL;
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

static DWORD WINAPI WatchThread(PVOID Parameter)
{
    WATCH *Watch = (WATCH *)Parameter;
    CCoInit Init;
    CKnownDirectory Data;
    CComPtr<IBindCtx> Context;
    CComHeapPtr<ITEMIDLIST_ABSOLUTE> Item;
    SHChangeNotifyEntry Entry = { NULL, FALSE };

    ok_hr(CreateBindCtx(0, &Context), S_OK);
    ok_hr(Context->RegisterObjectParam((LPOLESTR)STR_FILE_SYS_BIND_DATA, &Data), S_OK);
    ok_hr(SHParseDisplayName(Watch->Path, Watch->Ask ? NULL : Context, &Item, 0, NULL), S_OK);
    Entry.pidl = Item;
    Watch->Id = SHChangeNotifyRegister(Watch->Window, SHCNRF_InterruptLevel | SHCNRF_ShellLevel | SHCNRF_NewDelivery,
                                       SHCNE_CREATE, Watch->Message, 1, &Entry);
    ok(Watch->Id != 0, "%S is not watched\n", Watch->Path);
    return 0;
}

static DWORD WINAPI UnwatchThread(PVOID Parameter)
{
    ok(SHChangeNotifyDeregister(((WATCH *)Parameter)->Id), "The watch did not end\n");
    return 0;
}

/* waits until the client gives up on the server, so whoever waits for the server too is done after this one */
static DWORD WINAPI AskThread(PVOID Parameter)
{
    ok(GetFileAttributesW((PCWSTR)Parameter) == INVALID_FILE_ATTRIBUTES, "The server answered\n");
    return 0;
}

static BOOL DoneFirst(HANDLE Asker, LPTHREAD_START_ROUTINE Work, WATCH *Watch)
{
    HANDLE Events[2] = { CreateThread(NULL, 0, Work, Watch, 0, NULL), Asker };
    ULONGLONG End = GetTickCount64() + WAIT_LIMIT;
    DWORD First;
    MSG Message;

    ok(Events[0] != NULL, "No thread, error %lu\n", GetLastError());
    if (!Events[0])
        return FALSE;
    while ((First = WaitWithMessages(2, Events, QS_SENDMESSAGE, End)) == WAIT_OBJECT_0 + 2)
        PeekMessageW(&Message, NULL, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
    if (First != WAIT_OBJECT_0)
        AwaitThread(Events[0]);
    CloseHandle(Events[0]);
    return First == WAIT_OBJECT_0 && WaitForSingleObject(Asker, 0) == WAIT_TIMEOUT;
}

START_TEST(SlowFolderWatch)
{
    WCHAR Away[MAX_PATH], Folder[MAX_PATH], ShortFolder[MAX_PATH], File[MAX_PATH];
    WATCH Slow = { NULL, Away, FALSE, WM_FOLDER_CHANGED + 2 };
    WATCH Local = { NULL, Folder, FALSE, WM_FOLDER_CHANGED };
    WATCH Short = { NULL, ShortFolder, TRUE, WM_FOLDER_CHANGED + 1 };
    HELD_SERVER Server;
    HANDLE Asker, Waits[2];
    WSADATA Data;
    MSG Message;
    ULONGLONG End;
    DWORD First;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    if (!StartHeldServer(&Server))
    {
        skip("Port 445 of this computer is taken: error %d\n", WSAGetLastError());
        return;
    }
    HeldServerPath(71, L"\\lntheld\\folder", Away, _countof(Away));
    GetTempPathW(_countof(Folder), Folder);
    PathAppendW(Folder, L"lnt watched folder");
    ok(CreateDirectoryW(Folder, NULL) || GetLastError() == ERROR_ALREADY_EXISTS, "No folder, error %lu\n", GetLastError());
    ok(GetLongPathNameW(Folder, Folder, _countof(Folder)) != 0, "No long name, error %lu\n", GetLastError());
    ok(GetShortPathNameW(Folder, ShortFolder, _countof(ShortFolder)) != 0, "No short name, error %lu\n", GetLastError());
    PathCombineW(File, Folder, L"new.txt");
    DeleteFileW(File);
    Slow.Window = Local.Window = Short.Window = CreateWindowW(L"STATIC", NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    SetWindowLongPtrW(Local.Window, GWLP_WNDPROC, (LONG_PTR)WatchProc);

    Asker = CreateThread(NULL, 0, AskThread, Away, 0, NULL);
    Waits[0] = Server.Asked;
    Waits[1] = Asker;
    First = Asker ? WaitForMultipleObjects(2, Waits, FALSE, HELD_LIMIT) : WAIT_FAILED;
    ok(First == WAIT_OBJECT_0, "The server was not asked, %lu\n", First);
    if (First != WAIT_OBJECT_0)
    {
        EndHeldServer(&Server);
        if (Asker)
        {
            AwaitThread(Asker);
            CloseHandle(Asker);
        }
        DestroyWindow(Local.Window);
        RemoveDirectoryW(Folder);
        WSACleanup();
        return;
    }
    ok(DoneFirst(Asker, WatchThread, &Slow), "Watching the folder waited for the server\n");
    ok(DoneFirst(Asker, WatchThread, &Local), "Watching a local folder waited for the server\n");
    ok(DoneFirst(Asker, WatchThread, &Short), "Watching a local folder by its short name waited for the server\n");
    CloseHandle(CreateFileW(File, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL));
    First = WAIT_OBJECT_0 + 1;
    End = GetTickCount64() + WAIT_LIMIT;
    while ((!Changes[0] || !Changes[1]) && First == WAIT_OBJECT_0 + 1)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
        if (!Changes[0] || !Changes[1])
            First = WaitWithMessages(1, &Asker, QS_ALLINPUT, End);
    }
    ok(First == WAIT_OBJECT_0 + 1, "The change of the local folder waited for the server, %u and %u came\n", Changes[0], Changes[1]);
    ok(DoneFirst(Asker, UnwatchThread, &Slow), "The end of the watch waited for the server\n");
    ok(DoneFirst(Asker, UnwatchThread, &Local), "The end of the local watch waited for the server\n");
    ok(DoneFirst(Asker, UnwatchThread, &Short), "The end of the watch by the short name waited for the server\n");

    EndHeldServer(&Server);
    AwaitThread(Asker);
    CloseHandle(Asker);
    DestroyWindow(Local.Window);
    DeleteFileW(File);
    RemoveDirectoryW(Folder);
    WSACleanup();
}
