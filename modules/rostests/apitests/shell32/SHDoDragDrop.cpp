/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test SHDoDragDrop with and without a drop source
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <shellutils.h>
#include <strsafe.h>

class CShDragTarget : public IDropTarget
{
public:
    ULONG m_EnterCount;
    ULONG m_DropCount;
    DWORD m_Allowed;
    BOOL m_ButtonDown;

    CShDragTarget() : m_EnterCount(0), m_DropCount(0), m_Allowed(DROPEFFECT_NONE), m_ButtonDown(FALSE)
    {
    }

    void ReleaseButton()
    {
        INPUT Input = {};

        if (!m_ButtonDown)
            return;
        m_ButtonDown = FALSE;
        Input.type = INPUT_MOUSE;
        Input.mi.dwFlags = MOUSEEVENTF_LEFTUP;
        ok(SendInput(1, &Input, sizeof(Input)) == 1, "SendInput failed: %lu\n", GetLastError());
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (riid == IID_IUnknown || riid == IID_IDropTarget)
        {
            *ppv = static_cast<IDropTarget *>(this);
            return S_OK;
        }
        *ppv = NULL;
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override
    {
        return 2;
    }

    STDMETHODIMP_(ULONG) Release() override
    {
        return 1;
    }

    STDMETHODIMP DragEnter(IDataObject *pDataObj, DWORD grfKeyState, POINTL pt, DWORD *pdwEffect) override
    {
        m_EnterCount++;
        m_Allowed = *pdwEffect;
        *pdwEffect &= DROPEFFECT_COPY;
        ReleaseButton();
        return S_OK;
    }

    STDMETHODIMP DragOver(DWORD grfKeyState, POINTL pt, DWORD *pdwEffect) override
    {
        *pdwEffect &= DROPEFFECT_COPY;
        return S_OK;
    }

    STDMETHODIMP DragLeave() override
    {
        return S_OK;
    }

    STDMETHODIMP Drop(IDataObject *pDataObj, DWORD grfKeyState, POINTL pt, DWORD *pdwEffect) override
    {
        m_DropCount++;
        *pdwEffect &= DROPEFFECT_COPY;
        return S_OK;
    }
};

class CShDragSource : public IDropSource
{
public:
    ULONG m_QueryCount;

    CShDragSource() : m_QueryCount(0)
    {
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (riid == IID_IUnknown || riid == IID_IDropSource)
        {
            *ppv = static_cast<IDropSource *>(this);
            return S_OK;
        }
        *ppv = NULL;
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override
    {
        return 2;
    }

    STDMETHODIMP_(ULONG) Release() override
    {
        return 1;
    }

    STDMETHODIMP QueryContinueDrag(BOOL fEscapePressed, DWORD grfKeyState) override
    {
        m_QueryCount++;
        if (fEscapePressed)
            return DRAGDROP_S_CANCEL;
        return (grfKeyState & MK_LBUTTON) ? S_OK : DRAGDROP_S_DROP;
    }

    STDMETHODIMP GiveFeedback(DWORD dwEffect) override
    {
        return DRAGDROP_S_USEDEFAULTCURSORS;
    }
};

static BOOL s_ButtonDownSeen;

static LRESULT CALLBACK
WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_LBUTTONDOWN)
        s_ButtonDownSeen = TRUE;
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static BOOL
SendMouse(DWORD Flags, LONG dx, LONG dy)
{
    INPUT Input = {};

    Input.type = INPUT_MOUSE;
    Input.mi.dx = dx;
    Input.mi.dy = dy;
    Input.mi.dwFlags = Flags;
    return SendInput(1, &Input, sizeof(Input)) == 1;
}

static void
TestDrag(HWND Window, IDataObject *DataObject, IDropSource *DropSource)
{
    CShDragTarget Target;
    MSG Msg;
    RECT rc;
    POINT Point;
    DWORD Effect = 0xdeadbeef;
    BOOL Ready;
    HRESULT hr;

    hr = RegisterDragDrop(Window, &Target);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    GetWindowRect(Window, &rc);
    Point.x = (rc.left + rc.right) / 2;
    Point.y = (rc.top + rc.bottom) / 2;
    Ready = SetCursorPos(Point.x, Point.y);
    ok(Ready, "SetCursorPos failed: %lu\n", GetLastError());
    if (Ready)
    {
        Ready = WindowFromPoint(Point) == Window;
        ok(Ready, "The drop window is not under the cursor\n");
    }
    if (Ready)
    {
        s_ButtonDownSeen = FALSE;
        Ready = SendMouse(MOUSEEVENTF_LEFTDOWN, 0, 0);
        ok(Ready, "SendInput failed: %lu\n", GetLastError());
        Target.m_ButtonDown = Ready;
    }
    while (Ready && !s_ButtonDownSeen && GetMessageW(&Msg, NULL, 0, 0) > 0)
    {
        TranslateMessage(&Msg);
        DispatchMessageW(&Msg);
    }
    if (Ready)
    {
        Ready = s_ButtonDownSeen;
        ok(Ready, "The button press did not reach the drop window\n");
    }
    if (Ready)
    {
        Ready = SendMouse(MOUSEEVENTF_MOVE, 1, 1);
        ok(Ready, "SendInput failed: %lu\n", GetLastError());
    }
    if (!Ready)
    {
        Target.ReleaseButton();
        RevokeDragDrop(Window);
        return;
    }
    hr = SHDoDragDrop(Window, DataObject, DropSource, DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK, &Effect);
    Target.ReleaseButton();
    RevokeDragDrop(Window);

    ok_hex(hr, DRAGDROP_S_DROP);
    ok_long(Effect, DROPEFFECT_COPY);
    ok_long(Target.m_EnterCount, 1);
    ok_long(Target.m_DropCount, 1);
    ok_long(Target.m_Allowed, DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK);
}

START_TEST(SHDoDragDrop)
{
    WCHAR Dir[MAX_PATH], Base[MAX_PATH];
    CComPtr<IShellItem> Item;
    CComPtr<IDataObject> DataObject;
    CShDragSource DropSource;
    WNDCLASSW wc = { 0 };
    HWND Window;
    HRESULT hr;

    GetTempPathW(_countof(Base), Base);
    StringCchPrintfW(Dir, _countof(Dir), L"%sSHDoDragDrop%lu", Base, GetCurrentProcessId());
    if (!CreateDirectoryW(Dir, NULL))
    {
        ok(FALSE, "CreateDirectoryW failed: %lu\n", GetLastError());
        return;
    }

    hr = OleInitialize(NULL);
    ok_hex(hr, S_OK);
    hr = SHCreateItemFromParsingName(Dir, NULL, IID_PPV_ARG(IShellItem, &Item));
    ok_hex(hr, S_OK);
    if (Item)
        hr = Item->BindToHandler(NULL, BHID_DataObject, IID_PPV_ARG(IDataObject, &DataObject));
    ok_hex(hr, S_OK);

    wc.lpfnWndProc = WindowProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorW(NULL, (PCWSTR)IDC_ARROW);
    wc.lpszClassName = L"SHDoDragDropTarget";
    RegisterClassW(&wc);
    Window = CreateWindowExW(WS_EX_TOPMOST, wc.lpszClassName, L"SHDoDragDrop", WS_POPUP | WS_VISIBLE,
                             100, 100, 200, 200, NULL, NULL, wc.hInstance, NULL);
    ok(Window != NULL, "The window could not be created: %lu\n", GetLastError());
    if (Window && DataObject)
    {
        SetForegroundWindow(Window);
        UpdateWindow(Window);

        trace("Own drop source\n");
        TestDrag(Window, DataObject, &DropSource);
        ok(DropSource.m_QueryCount != 0, "QueryContinueDrag was not called\n");
        trace("No drop source\n");
        TestDrag(Window, DataObject, NULL);
    }
    if (Window)
        DestroyWindow(Window);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    DataObject.Release();
    Item.Release();
    OleUninitialize();
    ok(GetFileAttributesW(Dir) != INVALID_FILE_ATTRIBUTES, "The dragged folder is gone\n");
    RemoveDirectoryW(Dir);
}
