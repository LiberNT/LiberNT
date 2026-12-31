/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A shortcut whose server is silent is resolved within its time limit, so its properties can be seen
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <winsock2.h>
#include <commctrl.h>
#include <process.h>
#include <strsafe.h>
#include <shellutils.h>
#include <heldserver.h>
#include <unaskedlink.h>

/* Windows 11 refuses other loopback addresses at once. LNT_SILENT_SERVER=<address> names a server elsewhere that takes
 * connections on port 445 and never answers. */
static WCHAR s_Elsewhere[64];
static HWND s_Sheet;

static BOOL
StartSilent(HELD_SERVER *Server, UCHAR Number, PWSTR Target)
{
    if (s_Elsewhere[0])
    {
        StringCchPrintfW(Target, MAX_PATH, L"\\\\%s\\lntheld\\file%u.txt", s_Elsewhere, Number);
        return TRUE;
    }
    HeldServerPath(Number, L"\\lntheld\\file.txt", Target, MAX_PATH);
    if (StartHeldServer(Server))
        return TRUE;
    skip("Port 445 of this computer is taken: error %d\n", WSAGetLastError());
    return FALSE;
}

static BOOL
GaveUp(HELD_SERVER *Server)
{
    return !s_Elsewhere[0] && WaitForSingleObject(Server->Left, 0) != WAIT_TIMEOUT;
}

static void
EndSilent(HELD_SERVER *Server)
{
    if (!s_Elsewhere[0])
        EndHeldServer(Server);
}

static HRESULT
OpenLink(PCWSTR Path, IShellLinkW **Link)
{
    CComPtr<IPersistFile> File;
    HRESULT hr;

    hr = CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IShellLinkW, Link));
    if (SUCCEEDED(hr))
        hr = (*Link)->QueryInterface(IID_PPV_ARG(IPersistFile, &File));
    if (SUCCEEDED(hr))
        hr = File->Load(Path, STGM_READ);
    return hr;
}

static void
LinkPath(PWSTR Path, PCWSTR Name)
{
    GetTempPathW(MAX_PATH, Path);
    PathAppendW(Path, Name);
}

static void
TestLimit(PCSTR What, UCHAR Number, DWORD Flags)
{
    WCHAR Path[MAX_PATH], Target[MAX_PATH], Text[MAX_PATH] = L"";
    CComPtr<IShellLinkW> Link;
    HELD_SERVER Server;
    HRESULT hr;

    if (!StartSilent(&Server, Number, Target))
        return;
    LinkPath(Path, L"lntslowlimit.lnk");
    ok(CreateUnaskedLink(Path, Target), "%s: The shortcut could not be created, error %lu\n", What, GetLastError());
    hr = OpenLink(Path, &Link);
    ok(hr == S_OK, "%s: The shortcut cannot be opened: 0x%lx\n", What, hr);
    if (hr == S_OK)
    {
        hr = Link->Resolve(NULL, Flags);
        ok(hr == HRESULT_FROM_WIN32(ERROR_TIMEOUT), "%s: Resolve returned 0x%lx\n", What, hr);
        ok(!GaveUp(&Server), "%s: Resolve waited until the client gave up on the server\n", What);
        hr = Link->GetPath(Text, _countof(Text), NULL, SLGP_RAWPATH);
        ok(hr == S_OK && !lstrcmpiW(Text, Target), "%s: The target is '%S', 0x%lx\n", What, Text, hr);
    }
    EndSilent(&Server);
    DeleteFileW(Path);
}

typedef struct _LONG_RESOLVE
{
    PCWSTR Path;
    HRESULT Result;
} LONG_RESOLVE;

static UINT WINAPI
ResolveLong(PVOID Parameter)
{
    LONG_RESOLVE *Resolve = (LONG_RESOLVE *)Parameter;
    CComPtr<IShellLinkW> Link;
    CCoInit Init;

    Resolve->Result = OpenLink(Resolve->Path, &Link);
    if (Resolve->Result == S_OK)
        Resolve->Result = Link->Resolve(NULL, MAKELONG(SLR_NO_UI | SLR_NOUPDATE | SLR_NOSEARCH | SLR_NOTRACK, 0xFFFE));
    Link.Release();
    return 0;
}

/* The longest limit is still running when the shortest one has ended, and it is kept until the server is gone */
static void
TestOwnLimit(UCHAR Number)
{
    WCHAR Path[MAX_PATH], Target[MAX_PATH];
    LONG_RESOLVE Resolve = { Path, E_FAIL };
    CComPtr<IShellLinkW> Link;
    HELD_SERVER Server;
    HANDLE Thread;
    HRESULT hr;

    if (!StartSilent(&Server, Number, Target))
        return;
    LinkPath(Path, L"lntslowown.lnk");
    ok(CreateUnaskedLink(Path, Target), "The shortcut could not be created, error %lu\n", GetLastError());
    Thread = (HANDLE)_beginthreadex(NULL, 0, ResolveLong, &Resolve, 0, NULL);
    ok(Thread != NULL, "The thread does not start\n");
    if (Thread)
    {
        if (!s_Elsewhere[0])
            ok(WaitForSingleObject(Server.Asked, WAIT_LIMIT) == WAIT_OBJECT_0, "The server was not asked\n");
        hr = OpenLink(Path, &Link);
        ok(hr == S_OK, "The shortcut cannot be opened: 0x%lx\n", hr);
        if (hr == S_OK)
            hr = Link->Resolve(NULL, MAKELONG(SLR_NO_UI | SLR_NOUPDATE | SLR_NOSEARCH | SLR_NOTRACK, 1));
        ok(hr == HRESULT_FROM_WIN32(ERROR_TIMEOUT), "Resolve with 1 ms returned 0x%lx\n", hr);
        ok(WaitForSingleObject(Thread, 0) == WAIT_TIMEOUT, "The longest limit ended first: 0x%lx\n", Resolve.Result);
    }
    EndSilent(&Server);
    if (Thread)
    {
        AwaitThread(Thread);
        CloseHandle(Thread);
        if (!s_Elsewhere[0])
            ok(SUCCEEDED(Resolve.Result), "Resolve with the longest limit returned 0x%lx\n", Resolve.Result);
    }
    DeleteFileW(Path);
}

static HRESULT
OpenTab(PCWSTR Path)
{
    static const CLSID CLSID_Tab = { 0x513D916F, 0x2A8E, 0x4F51, { 0xAE, 0xAB, 0x0C, 0xBC, 0x76, 0xFB, 0x1A, 0xF8 } };
    CComHeapPtr<ITEMIDLIST> Item;
    CComPtr<IShellFolder> Folder;
    CComPtr<IDataObject> Data;
    CComPtr<IShellExtInit> Tab;
    PCUITEMID_CHILD Child;
    HRESULT hr;

    hr = SHParseDisplayName(Path, NULL, &Item, 0, NULL);
    if (SUCCEEDED(hr))
        hr = SHBindToParent(Item, IID_PPV_ARG(IShellFolder, &Folder), &Child);
    if (SUCCEEDED(hr))
        hr = Folder->GetUIObjectOf(NULL, 1, &Child, IID_IDataObject, NULL, (PVOID *)&Data);
    ok(hr == S_OK, "%S has no data object: 0x%lx\n", Path, hr);
    if (hr == S_OK)
    {
        hr = CoCreateInstance(CLSID_Tab, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IShellExtInit, &Tab));
        ok(hr == S_OK, "There is no Compatibility tab: 0x%lx\n", hr);
    }
    return hr == S_OK ? Tab->Initialize(NULL, Data, NULL) : hr;
}

/* Only programs have a Compatibility tab, so a server is not asked for that of a shortcut to another file */
static void
TestTab(UCHAR Number)
{
    WCHAR Path[MAX_PATH], Target[MAX_PATH];
    HELD_SERVER Server;
    HRESULT hr;

    LinkPath(Path, L"lntslowtab.lnk");
    GetModuleFileNameW(NULL, Target, _countof(Target));
    ok(CreateUnaskedLink(Path, Target), "The shortcut could not be created, error %lu\n", GetLastError());
    hr = OpenTab(Path);
    ok(hr == S_OK, "A shortcut to a program has no Compatibility tab: 0x%lx\n", hr);

    if (StartSilent(&Server, Number, Target))
    {
        ok(CreateUnaskedLink(Path, Target), "The shortcut could not be created, error %lu\n", GetLastError());
        hr = OpenTab(Path);
        ok(FAILED(hr), "A shortcut to a text file has a Compatibility tab: 0x%lx\n", hr);
        if (!s_Elsewhere[0])
            ok(WaitForSingleObject(Server.Asked, 0) == WAIT_TIMEOUT, "The server was asked for the Compatibility tab\n");
        EndSilent(&Server);
    }
    DeleteFileW(Path);
}

static void CALLBACK
OnShow(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    if (Object == OBJID_WINDOW && Child == CHILDID_SELF && Window == GetAncestor(Window, GA_ROOT) &&
        FindWindowExW(Window, NULL, WC_TABCONTROLW, NULL))
    {
        s_Sheet = Window;
    }
}

static BOOL CALLBACK
FindText(HWND Window, LPARAM lParam)
{
    WCHAR Name[8], Text[MAX_PATH] = L"";

    if (GetClassNameW(Window, Name, _countof(Name)) && !lstrcmpiW(Name, L"Edit"))
        SendMessageW(Window, WM_GETTEXT, _countof(Text), (LPARAM)Text);
    return lstrcmpiW(Text, (PCWSTR)lParam) != 0;
}

static void
TestProperties(UCHAR Number)
{
    WCHAR Path[MAX_PATH], Target[MAX_PATH];
    ULONGLONG End;
    HELD_SERVER Server;
    HWINEVENTHOOK Hook;
    HANDLE Thread;
    MSG Message;

    if (!StartSilent(&Server, Number, Target))
        return;
    LinkPath(Path, L"lntslowproperties.lnk");
    ok(CreateUnaskedLink(Path, Target), "The shortcut could not be created, error %lu\n", GetLastError());
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, OnShow, GetCurrentProcessId(), 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "The windows cannot be followed\n");
    ok(SHObjectProperties(NULL, SHOP_FILEPATH, Path, NULL), "SHObjectProperties failed with error %lu\n", GetLastError());
    End = GetTickCount64() + WAIT_LIMIT;
    while (!s_Sheet && WaitWithMessages(0, NULL, QS_ALLINPUT, End) != WAIT_TIMEOUT)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    UnhookWinEvent(Hook);
    ok(s_Sheet != NULL, "No window came\n");
    if (s_Sheet)
    {
        Thread = OpenThread(SYNCHRONIZE, FALSE, GetWindowThreadProcessId(s_Sheet, NULL));
        ok(Thread != NULL, "The window has no thread\n");
        ok(!EnumChildWindows(s_Sheet, FindText, (LPARAM)Target), "The window does not show the target\n");
        ok(!GaveUp(&Server), "The window waited until the client gave up on the server\n");
        PostMessageW(GetDlgItem(s_Sheet, IDCANCEL), BM_CLICK, 0, 0);
        AwaitThread(Thread);
        CloseHandle(Thread);
    }
    EndSilent(&Server);
    DeleteFileW(Path);
}

START_TEST(LinkPropertiesSlow)
{
    static const DWORD Flags = SLR_NO_UI | SLR_NOUPDATE | SLR_NOSEARCH | SLR_NOTRACK;
    CCoInit Init;
    WSADATA Data;

    if (GetEnvironmentVariableW(L"LNT_SILENT_SERVER", s_Elsewhere, _countof(s_Elsewhere)) >= _countof(s_Elsewhere))
        s_Elsewhere[0] = UNICODE_NULL;
    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    TestLimit("No time given", 210, Flags);
    TestLimit("Only no UI", 211, SLR_NO_UI);
    TestLimit("One second", 212, MAKELONG(Flags, 1000));
    TestLimit("All bits", 213, MAKELONG(Flags, 0xFFFF));
    TestLimit("With messages", 214, Flags | SLR_NO_UI_WITH_MSG_PUMP);
    TestOwnLimit(215);
    TestProperties(216);
    TestTab(217);
    WSACleanup();
}
