/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that clients asking for the same class at once share one server process
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <objbase.h>
#include <tlhelp32.h>
#include <stdio.h>

#define GUARD_MS 60000
/* Windows 11 may still use the old command line of a class for a while, so each command has its own class */
typedef struct _SERVER_CLASS
{
    CLSID Id;
    const WCHAR *Key;
    const char *Argument;
    DWORD Use;
} SERVER_CLASS;

static const SERVER_CLASS SharedClass =
{
    { 0x2e6f0b47, 0x5c1d, 0x4a83, { 0xb9, 0xe2, 0x73, 0xd8, 0x04, 0x6c, 0xa5, 0x1f } },
    L"Software\\Classes\\CLSID\\{2E6F0B47-5C1D-4A83-B9E2-73D8046CA51F}", "shared", REGCLS_MULTIPLEUSE
};
static const SERVER_CLASS SingleClass =
{
    { 0x2e6f0b48, 0x5c1d, 0x4a83, { 0xb9, 0xe2, 0x73, 0xd8, 0x04, 0x6c, 0xa5, 0x1f } },
    L"Software\\Classes\\CLSID\\{2E6F0B48-5C1D-4A83-B9E2-73D8046CA51F}", "single", REGCLS_SINGLEUSE
};
static HANDLE Started, Go, Quit, Blocked, Unblock;
static HRESULT NestedResult;

static HRESULT WINAPI Factory_QueryInterface(IClassFactory *This, REFIID Iid, void **Out)
{
    *Out = NULL;
    if (!IsEqualIID(Iid, &IID_IUnknown) && !IsEqualIID(Iid, &IID_IClassFactory))
        return E_NOINTERFACE;
    *Out = This;
    return S_OK;
}

static ULONG WINAPI Factory_AddRef(IClassFactory *This)
{
    return 2;
}

static ULONG WINAPI Factory_Release(IClassFactory *This)
{
    return 1;
}

static HRESULT WINAPI Factory_CreateInstance(IClassFactory *This, IUnknown *Outer, REFIID Iid, void **Out)
{
    *Out = NULL;
    return E_NOTIMPL;
}

static HRESULT WINAPI Factory_LockServer(IClassFactory *This, BOOL Lock)
{
    return S_OK;
}

static IClassFactoryVtbl FactoryVtbl =
{
    Factory_QueryInterface,
    Factory_AddRef,
    Factory_Release,
    Factory_CreateInstance,
    Factory_LockServer
};
static IClassFactory Factory = { &FactoryVtbl };

/* A server lives until the test ends it or is gone itself */
static void RunServer(const SERVER_CLASS *Class, DWORD TestProcessId)
{
    HANDLE GoOrGone[2] = { Go }, QuitOrGone[2] = { Quit };
    DWORD Cookie;

    GoOrGone[1] = QuitOrGone[1] = OpenProcess(SYNCHRONIZE, FALSE, TestProcessId);
    if (!GoOrGone[1])
        return;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    SetEvent(Started);
    WaitForMultipleObjects(ARRAYSIZE(GoOrGone), GoOrGone, FALSE, INFINITE);
    if (SUCCEEDED(CoRegisterClassObject(&Class->Id, (IUnknown *)&Factory, CLSCTX_LOCAL_SERVER, Class->Use, &Cookie)))
    {
        WaitForMultipleObjects(ARRAYSIZE(QuitOrGone), QuitOrGone, FALSE, INFINITE);
        CoRevokeClassObject(Cookie);
    }
    CoUninitialize();
}

typedef struct _CLIENT
{
    HWND Window;
    HANDLE Ready;
    HRESULT Result;
    const SERVER_CLASS *Class;
} CLIENT;

#define WM_BLOCK WM_USER
#define WM_ASK_AGAIN (WM_USER + 1)

static HRESULT GetClass(const SERVER_CLASS *Class)
{
    IUnknown *Object = NULL;
    HRESULT hr;

    hr = CoGetClassObject(&Class->Id, CLSCTX_LOCAL_SERVER, NULL, &IID_IUnknown, (void **)&Object);
    if (Object)
        IUnknown_Release(Object);
    return hr;
}

static LRESULT CALLBACK ClientProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    switch (Message)
    {
        case WM_BLOCK:
            SetEvent(Blocked);
            WaitForSingleObject(Unblock, 3 * GUARD_MS);
            return 0;
        case WM_ASK_AGAIN:
            SetEvent(Blocked);
            NestedResult = GetClass((const SERVER_CLASS *)LParam);
            return 0;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static DWORD WINAPI ClientThread(void *Parameter)
{
    CLIENT *Client = Parameter;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    Client->Window = CreateWindowW(L"Static", NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    SetWindowLongPtrW(Client->Window, GWLP_WNDPROC, (LONG_PTR)ClientProc);
    SetEvent(Client->Ready);
    Client->Result = GetClass(Client->Class);
    DestroyWindow(Client->Window);
    CoUninitialize();
    return 0;
}

static ULONG CountServers(const WCHAR *Path)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    const WCHAR *Name = wcsrchr(Path, L'\\') + 1;
    ULONG Count = 0;
    BOOL More;

    for (More = Process32FirstW(Snapshot, &Entry); More; More = Process32NextW(Snapshot, &Entry))
    {
        if (!_wcsicmp(Entry.szExeFile, Name) && Entry.th32ProcessID != GetCurrentProcessId())
            Count++;
    }
    CloseHandle(Snapshot);
    return Count;
}

static void StopServers(const WCHAR *Path, ULONG Expected)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0), Servers[8];
    const WCHAR *Name = wcsrchr(Path, L'\\') + 1;
    ULONG Count = 0;
    BOOL More;

    for (More = Process32FirstW(Snapshot, &Entry); More && Count < ARRAYSIZE(Servers); More = Process32NextW(Snapshot, &Entry))
    {
        if (_wcsicmp(Entry.szExeFile, Name) || Entry.th32ProcessID == GetCurrentProcessId())
            continue;
        Servers[Count] = OpenProcess(SYNCHRONIZE, FALSE, Entry.th32ProcessID);
        if (Servers[Count])
            Count++;
    }
    CloseHandle(Snapshot);
    ok_long(Count, Expected);
    SetEvent(Quit);
    ok_long(WaitForMultipleObjects(Count, Servers, TRUE, GUARD_MS), WAIT_OBJECT_0);
    while (Count)
        CloseHandle(Servers[--Count]);
    ResetEvent(Quit);
    ResetEvent(Go);
    ResetEvent(Started);
}

static void SetServer(const WCHAR *Path, const SERVER_CLASS *Class)
{
    WCHAR CommandLine[MAX_PATH + 64], KeyName[128];
    HKEY Key;

    swprintf(CommandLine, ARRAYSIZE(CommandLine), L"\"%ls\" ServerLaunch %hs %lu", Path, Class->Argument, GetCurrentProcessId());
    swprintf(KeyName, ARRAYSIZE(KeyName), L"%ls\\LocalServer32", Class->Key);
    ok_long(RegCreateKeyExW(HKEY_CURRENT_USER, KeyName, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL), ERROR_SUCCESS);
    ok_long(RegSetValueExW(Key, NULL, 0, REG_SZ, (BYTE *)CommandLine, (wcslen(CommandLine) + 1) * sizeof(WCHAR)), ERROR_SUCCESS);
    RegCloseKey(Key);
}

static HANDLE StartClient(CLIENT *Client, const SERVER_CLASS *Class)
{
    HANDLE Thread;

    Client->Class = Class;
    Client->Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    Client->Result = E_PENDING;
    Thread = CreateThread(NULL, 0, ClientThread, Client, 0, NULL);
    ok_long(WaitForSingleObject(Client->Ready, GUARD_MS), WAIT_OBJECT_0);
    /* The answer comes only from the wait inside CoGetClassObject, after any launch */
    SendMessageW(Client->Window, WM_NULL, 0, 0);
    return Thread;
}

static void TestSharedServer(const WCHAR *Path)
{
    CLIENT Clients[2] = { { 0 } };
    HANDLE Threads[2];
    ULONG i, Before;

    SetServer(Path, &SharedClass);
    Before = CountServers(Path);
    for (i = 0; i < ARRAYSIZE(Clients); i++)
    {
        Threads[i] = StartClient(&Clients[i], &SharedClass);
        if (i == 0)
            ok_long(WaitForSingleObject(Started, GUARD_MS), WAIT_OBJECT_0);
        ok_long(CountServers(Path) - Before, 1);
    }

    SetEvent(Go);
    ok_long(WaitForMultipleObjects(ARRAYSIZE(Threads), Threads, TRUE, GUARD_MS), WAIT_OBJECT_0);
    for (i = 0; i < ARRAYSIZE(Clients); i++)
    {
        ok_hex(Clients[i].Result, S_OK);
        CloseHandle(Threads[i]);
        CloseHandle(Clients[i].Ready);
    }
}

/* A window procedure asks for the class while its thread already waits for the server */
static void TestNestedRequest(const WCHAR *Path)
{
    CLIENT Client = { 0 };
    HANDLE Thread;
    ULONG Before;

    SetServer(Path, &SharedClass);
    Before = CountServers(Path);
    NestedResult = E_PENDING;
    Thread = StartClient(&Client, &SharedClass);
    ok_long(WaitForSingleObject(Started, GUARD_MS), WAIT_OBJECT_0);
    SendNotifyMessageW(Client.Window, WM_ASK_AGAIN, 0, (LPARAM)&SharedClass);
    ok_long(WaitForSingleObject(Blocked, GUARD_MS), WAIT_OBJECT_0);
    SendMessageW(Client.Window, WM_NULL, 0, 0);
    ok_long(CountServers(Path) - Before, 1);
    SetEvent(Go);
    ok_long(WaitForSingleObject(Thread, GUARD_MS), WAIT_OBJECT_0);
    ok_hex(NestedResult, S_OK);
    ok_hex(Client.Result, S_OK);
    CloseHandle(Thread);
    CloseHandle(Client.Ready);
}

/* The second client takes the registration of the server that the first one started, the third one needs
 * another server while the first one is still blocked */
static void TestSingleUseServer(const WCHAR *Path)
{
    CLIENT Clients[3] = { { 0 } };
    HANDLE Threads[3];
    ULONG i, Before;

    SetServer(Path, &SingleClass);
    Before = CountServers(Path);
    Threads[0] = StartClient(&Clients[0], &SingleClass);
    ok_long(WaitForSingleObject(Started, GUARD_MS), WAIT_OBJECT_0);
    SendNotifyMessageW(Clients[0].Window, WM_BLOCK, 0, 0);
    ok_long(WaitForSingleObject(Blocked, GUARD_MS), WAIT_OBJECT_0);
    Threads[1] = StartClient(&Clients[1], &SingleClass);
    SetEvent(Go);
    ok_long(WaitForSingleObject(Threads[1], GUARD_MS), WAIT_OBJECT_0);
    ok_hex(Clients[1].Result, S_OK);
    Threads[2] = StartClient(&Clients[2], &SingleClass);
    ok_long(WaitForSingleObject(Threads[2], 2 * GUARD_MS), WAIT_OBJECT_0);
    ok_hex(Clients[2].Result, S_OK);
    SetEvent(Unblock);
    ok_long(WaitForSingleObject(Threads[0], GUARD_MS), WAIT_OBJECT_0);
    ok_hex(Clients[0].Result, S_OK);
    ok_long(CountServers(Path) - Before, 3);
    for (i = 0; i < ARRAYSIZE(Clients); i++)
    {
        CloseHandle(Threads[i]);
        CloseHandle(Clients[i].Ready);
    }
}

START_TEST(ServerLaunch)
{
    WCHAR Path[MAX_PATH];
    char **Arguments;

    Started = CreateEventW(NULL, FALSE, FALSE, L"ServerLaunch_started");
    Go = CreateEventW(NULL, TRUE, FALSE, L"ServerLaunch_go");
    Quit = CreateEventW(NULL, TRUE, FALSE, L"ServerLaunch_quit");
    Blocked = CreateEventW(NULL, FALSE, FALSE, NULL);
    Unblock = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Started && Go && Quit && Blocked && Unblock, "Could not create the events\n");
    if (!Started || !Go || !Quit || !Blocked || !Unblock)
        return;

    if (winetest_get_mainargs(&Arguments) >= 4)
    {
        RunServer(strcmp(Arguments[2], SingleClass.Argument) ? &SharedClass : &SingleClass, strtoul(Arguments[3], NULL, 10));
        return;
    }

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    TestSharedServer(Path);
    StopServers(Path, 1);
    TestNestedRequest(Path);
    StopServers(Path, 1);
    TestSingleUseServer(Path);
    StopServers(Path, 3);
    ok_long(RegDeleteTreeW(HKEY_CURRENT_USER, SharedClass.Key), ERROR_SUCCESS);
    ok_long(RegDeleteTreeW(HKEY_CURRENT_USER, SingleClass.Key), ERROR_SUCCESS);
}
