/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the address box, its completion and the search bar take a folder of a server that does not answer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <winsock2.h>
#include <windows.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shlguid_undoc.h>
#include <shlobj_undoc.h>
#include <strsafe.h>
#include "../include/heldserver.h"

#define SEARCH_BUTTON 1004
#define SEARCH_COMBOBOX 1006

class CWindowSite : public IOleWindow
{
public:
    CWindowSite(HWND Window) : m_Window(Window) { }

    STDMETHOD(QueryInterface)(REFIID Id, void **Object) override
    {
        if (!IsEqualIID(Id, IID_IUnknown) && !IsEqualIID(Id, IID_IOleWindow))
        {
            *Object = NULL;
            return E_NOINTERFACE;
        }
        *Object = static_cast<IOleWindow *>(this);
        return S_OK;
    }
    STDMETHOD_(ULONG, AddRef)() override { return 2; }
    STDMETHOD_(ULONG, Release)() override { return 1; }
    STDMETHOD(GetWindow)(HWND *Window) override
    {
        *Window = m_Window;
        return S_OK;
    }
    STDMETHOD(ContextSensitiveHelp)(BOOL) override { return E_NOTIMPL; }

private:
    HWND m_Window;
};

static BOOL StartCase(HELD_SERVER *Server, UCHAR Number, PWSTR Path)
{
    if (!StartHeldServer(Server))
    {
        skip("Port 445 of this computer is taken: error %d\n", WSAGetLastError());
        return FALSE;
    }
    HeldServerPath(Number, L"\\lntheld\\folder", Path, MAX_PATH);
    return TRUE;
}

static void TestAddressBox(void)
{
    WCHAR Path[MAX_PATH];
    IAddressEditBox *Box;
    HELD_SERVER Server;
    HRESULT Result;

    Result = CoCreateInstance(CLSID_AddressEditBox, NULL, CLSCTX_INPROC_SERVER, IID_IAddressEditBox, (void **)&Box);
    ok(Result == S_OK, "No address box: 0x%08lx\n", Result);
    if (FAILED(Result))
        return;
    if (StartCase(&Server, 191, Path))
    {
        Result = Box->SetCurrentDir(Path);
        ok(!EndHeldServer(&Server), "The address box waited until the client gave up on the server\n");
        ok(Result == S_OK, "The address box does not take the folder: 0x%08lx\n", Result);
    }
    Box->Release();
}

static void TestCompletion(void)
{
    WCHAR Path[MAX_PATH], Current[MAX_PATH] = L"";
    ICurrentWorkingDirectory *Directory;
    HELD_SERVER Server;
    HRESULT Result;

    Result = CoCreateInstance(CLSID_ACListISF, NULL, CLSCTX_INPROC_SERVER, IID_ICurrentWorkingDirectory, (void **)&Directory);
    ok(Result == S_OK, "No completion: 0x%08lx\n", Result);
    if (FAILED(Result))
        return;
    if (StartCase(&Server, 192, Path))
    {
        Result = Directory->SetDirectory(Path);
        ok(!EndHeldServer(&Server), "The completion waited until the client gave up on the server\n");
        ok(Result == S_OK, "The completion does not take the folder: 0x%08lx\n", Result);
        Result = Directory->GetDirectory(Current, ARRAYSIZE(Current));
        ok(Result == S_OK && !lstrcmpiW(Current, Path), "0x%08lx, \"%S\" and not \"%S\"\n", Result, Current, Path);
    }
    Directory->Release();
}

static BOOL Refused;

static LRESULT CALLBACK RefuseDialog(int Code, WPARAM wParam, LPARAM lParam)
{
    WCHAR Name[16];

    if (Code == HCBT_CREATEWND && GetClassNameW((HWND)wParam, Name, ARRAYSIZE(Name)) && !lstrcmpW(Name, L"#32770"))
    {
        Refused = TRUE;
        return 1;
    }
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static void TestSearchBar(void)
{
    HWND Parent = CreateWindowExW(0, L"STATIC", L"SlowAddress", WS_OVERLAPPEDWINDOW, 0, 0, 400, 600, NULL, NULL, NULL, NULL);
    CWindowSite Site(Parent);
    WCHAR Path[MAX_PATH];
    IObjectWithSite *Band;
    HELD_SERVER Server;
    HWND Bar = NULL;
    HRESULT Result;
    HHOOK Hook;

    Result = CoCreateInstance(CLSID_FileSearchBand, NULL, CLSCTX_INPROC_SERVER, IID_IObjectWithSite, (void **)&Band);
    ok(Result == S_OK, "No search bar: 0x%08lx\n", Result);
    if (SUCCEEDED(Result))
    {
        Result = Band->SetSite(&Site);
        ok(Result == S_OK, "The search bar does not take its place: 0x%08lx\n", Result);
        Result = IUnknown_GetWindow(Band, &Bar);
        ok(Result == S_OK && IsChild(Parent, Bar), "0x%08lx, window %p\n", Result, Bar);
        if (Bar && StartCase(&Server, 193, Path))
        {
            SetDlgItemTextW(Bar, SEARCH_COMBOBOX, Path);
            Hook = SetWindowsHookExW(WH_CBT, RefuseDialog, NULL, GetCurrentThreadId());
            ok(Hook != NULL, "No hook, error %lu\n", GetLastError());
            if (Hook != NULL)
            {
                SendDlgItemMessageW(Bar, SEARCH_BUTTON, BM_CLICK, 0, 0);
                UnhookWindowsHookEx(Hook);
            }
            ok(!EndHeldServer(&Server), "The search bar waited until the client gave up on the server\n");
            ok(!Refused, "The search bar does not take the folder\n");
        }
        Band->SetSite(NULL);
        Band->Release();
    }
    DestroyWindow(Parent);
}

START_TEST(SlowAddress)
{
    HRESULT Result = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX Controls = { sizeof(Controls), ICC_USEREX_CLASSES | ICC_WIN95_CLASSES };
    WSADATA Data;

    WSAStartup(MAKEWORD(2, 2), &Data);
    InitCommonControlsEx(&Controls);
    TestAddressBox();
    TestCompletion();
    TestSearchBar();
    WSACleanup();
    if (SUCCEEDED(Result))
        CoUninitialize();
}
