/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that adding the first item to an empty folder view leaves no empty-folder text
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <shellutils.h>

class CEmptyMessageBrowser : public IShellBrowser
{
public:
    HWND m_hwnd;

    CEmptyMessageBrowser()
    {
        m_hwnd = CreateWindowExW(0, L"STATIC", L"host", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                 0, 0, 400, 300, NULL, NULL, GetModuleHandleW(NULL), NULL);
    }

    ~CEmptyMessageBrowser()
    {
        if (m_hwnd)
            DestroyWindow(m_hwnd);
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IOleWindow) || IsEqualIID(riid, IID_IShellBrowser))
        {
            *ppv = static_cast<IShellBrowser *>(this);
            return S_OK;
        }
        *ppv = NULL;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP GetWindow(HWND *phwnd) override { *phwnd = m_hwnd; return S_OK; }
    STDMETHODIMP ContextSensitiveHelp(BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP InsertMenusSB(HMENU, LPOLEMENUGROUPWIDTHS) override { return E_NOTIMPL; }
    STDMETHODIMP SetMenuSB(HMENU, HOLEMENU, HWND) override { return E_NOTIMPL; }
    STDMETHODIMP RemoveMenusSB(HMENU) override { return E_NOTIMPL; }
    STDMETHODIMP SetStatusTextSB(LPCOLESTR) override { return E_NOTIMPL; }
    STDMETHODIMP EnableModelessSB(BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP TranslateAcceleratorSB(MSG *, WORD) override { return E_NOTIMPL; }
    STDMETHODIMP BrowseObject(PCUIDLIST_RELATIVE, UINT) override { return E_NOTIMPL; }
    STDMETHODIMP GetViewStateStream(DWORD, IStream **) override { return E_NOTIMPL; }
    STDMETHODIMP GetControlWindow(UINT, HWND *) override { return E_NOTIMPL; }
    STDMETHODIMP SendControlMsg(UINT, UINT, WPARAM, LPARAM, LRESULT *) override { return E_NOTIMPL; }
    STDMETHODIMP QueryActiveShellView(IShellView **) override { return E_NOTIMPL; }
    STDMETHODIMP OnViewWindowActive(IShellView *) override { return E_NOTIMPL; }
    STDMETHODIMP SetToolbarItems(LPTBBUTTONSB, UINT, UINT) override { return E_NOTIMPL; }
};

static LONG
MiddleInk(HWND List)
{
    RECT Client;
    HDC Window, Memory;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    COLORREF Back;
    LONG Count = 0, Y, X;

    UpdateWindow(List);
    GetClientRect(List, &Client);
    Window = GetDC(List);
    Memory = CreateCompatibleDC(Window);
    Bitmap = CreateCompatibleBitmap(Window, Client.right, Client.bottom);
    Old = SelectObject(Memory, Bitmap);
    ok(BitBlt(Memory, 0, 0, Client.right, Client.bottom, Window, 0, 0, SRCCOPY), "BitBlt failed: %lu\n",
       GetLastError());
    Back = GetPixel(Memory, Client.right - 2, Client.bottom - 2);
    for (Y = Client.bottom * 2 / 5; Y < Client.bottom * 3 / 5; Y++)
    {
        for (X = Client.right / 4; X < Client.right * 3 / 4; X++)
        {
            if (GetPixel(Memory, X, Y) != Back)
                Count++;
        }
    }
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(List, Window);
    return Count;
}

static void
TestFirstItem(PCWSTR Directory, PCWSTR FilePath)
{
    CComPtr<IShellFolder> Desktop, Folder;
    CComPtr<IShellView> ShellView;
    CComPtr<IShellFolderView> FolderView;
    CComHeapPtr<ITEMIDLIST> DirectoryPidl, ChildPidl;
    CEmptyMessageBrowser Browser;
    FOLDERSETTINGS Settings = { FVM_DETAILS, 0 };
    RECT Rect = { 0, 0, 300, 200 };
    HWND ViewWindow = NULL, List;
    UINT Item = ~0u;
    LONG Ink;

    ok_hex(SHGetDesktopFolder(&Desktop), S_OK);
    if (!Desktop)
        return;
    ok_hex(Desktop->ParseDisplayName(NULL, NULL, const_cast<PWSTR>(Directory), NULL, &DirectoryPidl, NULL), S_OK);
    if (!DirectoryPidl)
        return;
    ok_hex(Desktop->BindToObject(DirectoryPidl, NULL, IID_PPV_ARG(IShellFolder, &Folder)), S_OK);
    if (!Folder)
        return;
    ok_hex(Folder->CreateViewObject(Browser.m_hwnd, IID_PPV_ARG(IShellView, &ShellView)), S_OK);
    if (!ShellView)
        return;
    ok_hex(ShellView->CreateViewWindow(NULL, &Settings, &Browser, &Rect, &ViewWindow), S_OK);
    if (!ViewWindow)
        return;

    List = FindWindowExW(ViewWindow, NULL, L"SysListView32", NULL);
    if (!List)
    {
        skip("The view has no list view control\n");
    }
    else if (SUCCEEDED(ShellView->QueryInterface(IID_PPV_ARG(IShellFolderView, &FolderView))))
    {
        MSG Message;
        HANDLE File;

        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&Message);
            DispatchMessageW(&Message);
        }
        RedrawWindow(Browser.m_hwnd, NULL, NULL, RDW_UPDATENOW | RDW_ALLCHILDREN);
        ok_long(SendMessageW(List, LVM_GETITEMCOUNT, 0, 0), 0);
        InvalidateRect(List, NULL, TRUE);
        trace("The empty list has %ld pixels of text in its middle\n", MiddleInk(List));

        File = CreateFileW(FilePath, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed: %lu\n", GetLastError());
        if (File != INVALID_HANDLE_VALUE)
        {
            CloseHandle(File);
            ok_hex(Folder->ParseDisplayName(NULL, NULL, const_cast<PWSTR>(PathFindFileNameW(FilePath)), NULL,
                                            &ChildPidl, NULL), S_OK);
        }
        if (ChildPidl)
        {
            ok_hex(FolderView->AddObject(ChildPidl, &Item), S_OK);
            ok_long(SendMessageW(List, LVM_GETITEMCOUNT, 0, 0), 1);

            Ink = MiddleInk(List);
            ok(Ink == 0, "%ld pixels stayed in the middle of the list after the first item\n", Ink);
        }
    }

    FolderView.Release();
    ShellView->DestroyViewWindow();
}

START_TEST(FolderViewEmptyMessage)
{
    WCHAR Temp[MAX_PATH], Directory[MAX_PATH], FilePath[MAX_PATH];
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    ok(SUCCEEDED(hr), "CoInitializeEx failed: %#lx\n", hr);
    if (FAILED(hr))
        return;

    if (GetTempPathW(_countof(Temp), Temp) && GetTempFileNameW(Temp, L"fve", 0, Directory) &&
        DeleteFileW(Directory) && CreateDirectoryW(Directory, NULL))
    {
        wsprintfW(FilePath, L"%s\\a.txt", Directory);
        ACTCTXW Activation = { sizeof(Activation) };
        INITCOMMONCONTROLSEX Controls = { sizeof(Controls), ICC_LISTVIEW_CLASSES };
        ULONG_PTR Cookie;
        HANDLE Context;

        Activation.dwFlags = ACTCTX_FLAG_RESOURCE_NAME_VALID | ACTCTX_FLAG_HMODULE_VALID;
        Activation.hModule = GetModuleHandleW(NULL);
        Activation.lpResourceName = ISOLATIONAWARE_MANIFEST_RESOURCE_ID;
        Context = CreateActCtxW(&Activation);
        ok(Context != INVALID_HANDLE_VALUE && ActivateActCtx(Context, &Cookie),
           "Could not activate common controls 6: %lu\n", GetLastError());
        if (Context != INVALID_HANDLE_VALUE)
        {
            HMODULE Module = LoadLibraryW(L"comctl32.dll");
            auto Init = reinterpret_cast<decltype(&InitCommonControlsEx)>(GetProcAddress(Module,
                                                                                         "InitCommonControlsEx"));

            ok(Init && Init(&Controls), "Could not initialize the list view class\n");
            TestFirstItem(Directory, FilePath);
            FreeLibrary(Module);
            DeactivateActCtx(0, Cookie);
            ReleaseActCtx(Context);
        }
        DeleteFileW(FilePath);
        RemoveDirectoryW(Directory);
    }
    else
    {
        ok(0, "Could not create the test directory: %lu\n", GetLastError());
    }

    CoUninitialize();
}
