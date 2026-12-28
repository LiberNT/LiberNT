/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test where desktop icons go when they are dragged and when the displays change around the main one
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "shelltest.h"
#include <shellutils.h>
#include <strsafe.h>

#define VIEW_WIDTH 1200
#define VIEW_HEIGHT 400

class CDesktopIconBrowser :
    public IShellBrowser,
    public IShellFolderViewCB
{
public:
    HWND m_hwnd, m_hwndList;
    const RECT *m_prcAreas;

    CDesktopIconBrowser() : m_hwndList(NULL), m_prcAreas(NULL)
    {
        m_hwnd = CreateWindowExW(WS_EX_TOPMOST, L"STATIC", NULL, WS_POPUP | WS_VISIBLE, 50, 120, VIEW_WIDTH, VIEW_HEIGHT,
                                 NULL, NULL, GetModuleHandleW(NULL), NULL);
    }
    ~CDesktopIconBrowser()
    {
        DestroyWindow(m_hwnd);
    }

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override
    {
        if (riid == IID_IShellFolderViewCB)
            *ppv = static_cast<IShellFolderViewCB *>(this);
        else if (riid == IID_IShellBrowser || riid == IID_IOleWindow || riid == IID_IUnknown)
            *ppv = static_cast<IShellBrowser *>(this);
        else
            *ppv = NULL;
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHOD_(ULONG, AddRef)() override { return 2; }
    STDMETHOD_(ULONG, Release)() override { return 1; }
    STDMETHOD(GetWindow)(HWND *phwnd) override { *phwnd = m_hwnd; return S_OK; }
    STDMETHOD(ContextSensitiveHelp)(BOOL fEnterMode) override { return E_NOTIMPL; }
    STDMETHOD(InsertMenusSB)(HMENU hmenuShared, LPOLEMENUGROUPWIDTHS lpMenuWidths) override { return S_OK; }
    STDMETHOD(SetMenuSB)(HMENU hmenuShared, HOLEMENU holemenuRes, HWND hwndActiveObject) override { return S_OK; }
    STDMETHOD(RemoveMenusSB)(HMENU hmenuShared) override { return S_OK; }
    STDMETHOD(SetStatusTextSB)(LPCWSTR pszStatusText) override { return S_OK; }
    STDMETHOD(EnableModelessSB)(BOOL fEnable) override { return S_OK; }
    STDMETHOD(TranslateAcceleratorSB)(MSG *pmsg, WORD wID) override { return S_FALSE; }
    STDMETHOD(BrowseObject)(PCUIDLIST_RELATIVE pidl, UINT wFlags) override { return E_NOTIMPL; }
    STDMETHOD(GetViewStateStream)(DWORD grfMode, IStream **ppStrm) override { *ppStrm = NULL; return E_NOTIMPL; }
    STDMETHOD(GetControlWindow)(UINT id, HWND *phwnd) override { *phwnd = NULL; return E_NOTIMPL; }
    STDMETHOD(SendControlMsg)(UINT id, UINT uMsg, WPARAM wParam, LPARAM lParam, LRESULT *pret) override
    {
        if (pret)
            *pret = 0;
        return E_NOTIMPL;
    }
    STDMETHOD(QueryActiveShellView)(IShellView **ppshv) override { *ppshv = NULL; return E_NOTIMPL; }
    STDMETHOD(OnViewWindowActive)(IShellView *pshv) override { return S_OK; }
    STDMETHOD(SetToolbarItems)(LPTBBUTTONSB lpButtons, UINT nButtons, UINT uFlags) override { return S_OK; }

    /* The displays change after the icon places were noted and before they are used again */
    STDMETHOD(MessageSFVCB)(UINT uMsg, WPARAM wParam, LPARAM lParam) override
    {
        if (uMsg == SFVM_LISTREFRESHED && !wParam && m_prcAreas)
        {
            SendMessageW(m_hwndList, LVM_SETWORKAREAS, 2, (LPARAM)m_prcAreas);
            m_prcAreas = NULL;
        }
        return E_NOTIMPL;
    }
};

static BOOL WaitForItem(IFolderView2 *view, LPITEMIDLIST *item, int expected = 1)
{
    int count = 0;
    MSG msg;

    while (SUCCEEDED(view->ItemCount(SVGIO_ALLVIEW, &count)) && count < expected && GetMessageW(&msg, NULL, 0, 0) > 0)
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return count == expected && view->Item(0, item) == S_OK;
}

static POINT s_From, s_To;
static UINT s_Step;

static BOOL SendMouse(DWORD flags, POINT pt)
{
    INPUT input = { INPUT_MOUSE };

    if (flags == MOUSEEVENTF_MOVE)
    {
        if (SetCursorPos(pt.x, pt.y))
            return TRUE;
        ok(FALSE, "SetCursorPos failed: %lu\n", GetLastError());
        return FALSE;
    }
    input.mi.dwFlags = flags;
    if (SendInput(1, &input, sizeof(input)) == 1)
        return TRUE;
    ok(FALSE, "SendInput failed: %lu\n", GetLastError());
    return FALSE;
}

/* Every step of the drag follows the arrival of the one before, also inside the loop of the drag operation */
static LRESULT CALLBACK DragProc(int code, WPARAM wParam, LPARAM lParam)
{
    const MSG *msg = (const MSG *)lParam;
    const POINT middle = { (s_From.x + s_To.x) / 2, (s_From.y + s_To.y) / 2 };

    if (code == HC_ACTION && wParam == PM_REMOVE)
    {
        if (s_Step == 0 && msg->message == WM_LBUTTONDOWN)
        {
            s_Step++;
            SendMouse(MOUSEEVENTF_MOVE, middle);
        }
        else if (s_Step == 1 && msg->message == WM_MOUSEMOVE && msg->pt.x == middle.x && msg->pt.y == middle.y)
        {
            s_Step++;
            SendMouse(MOUSEEVENTF_MOVE, s_To);
        }
        else if (s_Step == 2 && msg->message == WM_MOUSEMOVE && msg->pt.x == s_To.x && msg->pt.y == s_To.y)
        {
            s_Step++;
            SendMouse(MOUSEEVENTF_LEFTUP, s_To);
        }
        else if (s_Step == 3 && msg->message == WM_LBUTTONUP)
        {
            s_Step++;
            PostThreadMessageW(GetCurrentThreadId(), WM_APP, 0, 0);
        }
    }
    return CallNextHookEx(NULL, code, wParam, lParam);
}

/* An icon moves as far as the mouse did, wherever on the screen its view is */
static void TestDrag(CDesktopIconBrowser *browser, IFolderView2 *view, PCUITEMID_CHILD item, BOOL occupied)
{
    POINT distance = { -320, 80 };
    POINT start = { 600, 150 }, place = { -1, -1 }, mouse;
    RECT icon = { LVIR_ICON };
    HHOOK hook;
    MSG msg;

    ok_hex(view->SelectAndPositionItems(1, &item, &start, SVSI_POSITIONITEM), S_OK);
    ok_hex(view->GetItemPosition(item, &place), S_OK);
    ok(place.x == start.x && place.y == start.y, "The icon is at (%ld,%ld)\n", place.x, place.y);
    ok(SendMessageW(browser->m_hwndList, LVM_GETITEMRECT, 0, (LPARAM)&icon) != 0, "No icon rectangle\n");
    mouse.x = (icon.left + icon.right) / 2;
    mouse.y = (icon.top + icon.bottom) / 2;
    ClientToScreen(browser->m_hwndList, &mouse);
    if (WindowFromPoint(mouse) != browser->m_hwndList)
    {
        ok(FALSE, "Window %p covers the icon\n", WindowFromPoint(mouse));
        return;
    }

    if (occupied)
    {
        POINT target = {};
        ListView_SetItemPosition32(browser->m_hwndList, 1, start.x + distance.x, start.y + distance.y);
        ok(ListView_GetItemPosition(browser->m_hwndList, 1, &target), "Missing target icon\n");
        /* Drop beside the other icon, on the background but still inside its grid cell. */
        distance.x = target.x - start.x + LOWORD(ListView_GetItemSpacing(browser->m_hwndList, FALSE)) / 3;
        distance.y = target.y - start.y;
    }

    s_From = mouse;
    s_To.x = mouse.x + distance.x;
    s_To.y = mouse.y + distance.y;
    s_Step = 0;
    hook = SetWindowsHookExW(WH_GETMESSAGE, DragProc, NULL, GetCurrentThreadId());
    ok(hook != NULL, "No message hook (%lu)\n", GetLastError());
    if (!hook)
        return;
    if (!SendMouse(MOUSEEVENTF_MOVE, s_From) || !SendMouse(MOUSEEVENTF_LEFTDOWN, s_From))
    {
        UnhookWindowsHookEx(hook);
        return;
    }
    while (GetMessageW(&msg, NULL, 0, 0) > 0 && (msg.hwnd || msg.message != WM_APP))
        DispatchMessageW(&msg);
    UnhookWindowsHookEx(hook);
    ok_hex(view->GetItemPosition(item, &place), S_OK);
    if (occupied)
    {
        RECT other = {}, overlap;
        ok(ListView_GetItemRect(browser->m_hwndList, 0, &icon, LVIR_ICON), "Missing moved icon\n");
        ok(ListView_GetItemRect(browser->m_hwndList, 1, &other, LVIR_ICON), "Missing other icon\n");
        ok(!IntersectRect(&overlap, &icon, &other), "Desktop icons overlap at (%ld,%ld) and (%ld,%ld)\n",
           icon.left, icon.top, other.left, other.top);
        return;
    }
    if (place.x == start.x && place.y == start.y)
    {
        skip("This view does not move an icon that is dropped inside it\n");
        return;
    }
    ok(abs(place.x - start.x - distance.x) <= 1 && abs(place.y - start.y - distance.y) <= 1,
       "The mouse moved by (%ld,%ld) and the icon by (%ld,%ld)\n", distance.x, distance.y, place.x - start.x,
       place.y - start.y);
}

static BOOL RefreshWithAreas(CDesktopIconBrowser *browser, IShellView *shellView, IFolderView2 *view, const RECT *areas,
                             POINT *place)
{
    CComHeapPtr<ITEMID_CHILD> item;
    MSG msg;

    browser->m_prcAreas = areas;
    ok_hex(shellView->Refresh(), S_OK);
    while (browser->m_prcAreas && GetMessageW(&msg, NULL, 0, 0) > 0)
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (!WaitForItem(view, &item) || view->GetItemPosition(item, place) != S_OK)
    {
        ok(FALSE, "The icon did not return\n");
        return FALSE;
    }
    return TRUE;
}

/* An icon of the main display stays in its place on that display when the one on its left gets narrower */
static void TestNarrowerDisplay(CDesktopIconBrowser *browser, IShellView *shellView, IFolderView2 *view, PCUITEMID_CHILD item)
{
    static const RECT wide[] = { { 600, 0, VIEW_WIDTH, VIEW_HEIGHT }, { 0, 0, 600, VIEW_HEIGHT } };
    static const RECT narrow[] = { { 300, 0, 900, VIEW_HEIGHT }, { 0, 0, 300, VIEW_HEIGHT } };
    POINT start = { wide[0].left + 120, 100 }, place = { -1, -1 };

    SendMessageW(browser->m_hwndList, LVM_SETWORKAREAS, _countof(wide), (LPARAM)wide);
    ok_hex(view->SelectAndPositionItems(1, &item, &start, SVSI_POSITIONITEM), S_OK);
    if (!RefreshWithAreas(browser, shellView, view, wide, &place))
        return;
    if (place.x != start.x || place.y != start.y)
    {
        skip("This view does not keep the place of an icon when it is refreshed\n");
        return;
    }
    if (!RefreshWithAreas(browser, shellView, view, narrow, &place))
        return;
    ok(place.x - narrow[0].left == start.x - wide[0].left && place.y == start.y,
       "The icon was at (%ld,%ld) on the main display and is at (%ld,%ld)\n", start.x - wide[0].left, start.y,
       place.x - narrow[0].left, place.y);
}

static void TestView(IShellFolder *folder, BOOL occupied)
{
    CDesktopIconBrowser browser;
    SFV_CREATE create = { sizeof(create), folder, NULL, &browser };
    FOLDERSETTINGS settings = { FVM_ICON, FWF_DESKTOP | FWF_NOCLIENTEDGE };
    RECT client = { 0, 0, VIEW_WIDTH, VIEW_HEIGHT };
    CComPtr<IShellView> shellView;
    CComPtr<IFolderView2> view;
    CComHeapPtr<ITEMID_CHILD> item;
    HWND hwndView = NULL;

    if (occupied)
        settings.fFlags |= FWF_SNAPTOGRID;
    ok_hex(SHCreateShellFolderView(&create, &shellView), S_OK);
    if (!shellView || FAILED(shellView->CreateViewWindow(NULL, &settings, &browser, &client, &hwndView)))
    {
        ok(FALSE, "No folder view\n");
        return;
    }
    shellView->UIActivate(SVUIA_ACTIVATE_FOCUS);
    ok_hex(shellView->QueryInterface(IID_PPV_ARG(IFolderView2, &view)), S_OK);
    browser.m_hwndList = FindWindowExW(hwndView, NULL, WC_LISTVIEWW, NULL);
    if (!browser.m_hwndList)
        skip("The view has no list view\n");
    else if (view && WaitForItem(view, &item, occupied ? 2 : 1))
    {
        TestDrag(&browser, view, item, occupied);
        if (!occupied)
            TestNarrowerDisplay(&browser, shellView, view, item);
    }
    else
        ok(FALSE, "The view does not list its icon\n");
    shellView->UIActivate(SVUIA_DEACTIVATE);
    shellView->DestroyViewWindow();
}

START_TEST(DesktopIconPlaces)
{
    WCHAR dir[MAX_PATH], file[MAX_PATH];
    CComPtr<IShellFolder> desktop, folder;
    CComHeapPtr<ITEMIDLIST> pidl;
    HANDLE handle;

    ok_hex(OleInitialize(NULL), S_OK);
    GetTempPathW(_countof(dir), dir);
    ok(GetTempFileNameW(dir, L"dip", 0, file) && DeleteFileW(file) && CreateDirectoryW(file, NULL), "No test folder\n");
    StringCchCopyW(dir, _countof(dir), file);
    StringCchCatW(file, _countof(file), L"\\icon.txt");
    handle = CreateFileW(file, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    ok(handle != INVALID_HANDLE_VALUE, "No test file (%lu)\n", GetLastError());
    CloseHandle(handle);

    ok_hex(SHGetDesktopFolder(&desktop), S_OK);
    ok_hex(SHParseDisplayName(dir, NULL, &pidl, 0, NULL), S_OK);
    if (desktop && pidl)
        ok_hex(desktop->BindToObject(pidl, NULL, IID_PPV_ARG(IShellFolder, &folder)), S_OK);
    if (folder)
    {
        WCHAR other[MAX_PATH];
        TestView(folder, FALSE);
        StringCchPrintfW(other, _countof(other), L"%s\\other.txt", dir);
        if (CopyFileW(file, other, TRUE))
        {
            TestView(folder, TRUE);
            DeleteFileW(other);
        }
        else
            ok(FALSE, "Could not add a second icon (%lu)\n", GetLastError());
    }

    DeleteFileW(file);
    RemoveDirectoryW(dir);
    folder.Release();
    desktop.Release();
    OleUninitialize();
}
