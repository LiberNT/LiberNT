/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that the taskbar scales an icon smoothly to the size of its buttons
 * COPYRIGHT:   Copyright 2026 Eitan Hadar
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <propsys.h>

#define ICON_SIZE 48

static const GUID AppIdFormat = { 0x9f4c2855, 0x9f79, 0x4b39, { 0xa8, 0xd0, 0xe1, 0xd4, 0x2d, 0xe1, 0xd5, 0xf3 } };
static const GUID PropertyStoreId = { 0x886d8eeb, 0x8cf2, 0x4446, { 0x8d, 0x02, 0xcd, 0xba, 0x1d, 0xbd, 0xcf, 0x99 } };
static HWND Toolbar, Fence;
static HICON Stripes;
static LRESULT Buttons;

static LRESULT CALLBACK ScaleProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_GETICON)
    {
        /* The taskbar waits for this answer, so the striped window already has its button */
        if (Window == Fence && Buttons < 0)
            Buttons = SendMessageW(Toolbar, TB_BUTTONCOUNT, 0, 0);
        return (LRESULT)Stripes;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static BOOL CALLBACK FindTaskWindow(HWND Window, LPARAM Param)
{
    WCHAR Name[32];

    if (!GetClassNameW(Window, Name, ARRAYSIZE(Name)) || lstrcmpW(Name, L"MSTaskSwWClass"))
        return TRUE;
    *(HWND *)Param = Window;
    return FALSE;
}

static HBITMAP CreateSurface(INT Width, INT Height, DWORD **Bits)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), Width, -Height, 1, 32, BI_RGB } };

    return CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, (void **)Bits, NULL, 0);
}

/* Columns of black and white, one pixel wide: only blending keeps every column of a smaller copy between them */
static HICON CreateStripes(VOID)
{
    ICONINFO Info = { TRUE };
    HICON Icon = NULL;
    DWORD *Bits;

    Info.hbmColor = CreateSurface(ICON_SIZE, ICON_SIZE, &Bits);
    Info.hbmMask = CreateBitmap(ICON_SIZE, ICON_SIZE, 1, 1, NULL);
    if (Info.hbmColor && Info.hbmMask)
    {
        for (INT i = 0; i < ICON_SIZE * ICON_SIZE; i++)
            Bits[i] = i % ICON_SIZE % 2 ? 0xffffffff : 0xff000000;
        Icon = CreateIconIndirect(&Info);
    }
    DeleteObject(Info.hbmColor);
    DeleteObject(Info.hbmMask);
    return Icon;
}

/* Windows with application ids of their own get a button each */
static HWND CreateTask(PCWSTR AppId)
{
    PROPERTYKEY Key = { AppIdFormat, 5 };
    IPropertyStore *Store;
    PROPVARIANT Value;
    HWND Window = CreateWindowExW(WS_EX_APPWINDOW, L"TaskIconScale", AppId, WS_OVERLAPPEDWINDOW, 40, 40, 240, 120,
                                  NULL, NULL, GetModuleHandleW(NULL), NULL);
    HRESULT Result;

    ok(Window != NULL, "The window %ls could not be created: %lu\n", AppId, GetLastError());
    if (!Window)
        return NULL;
    Result = SHGetPropertyStoreForWindow(Window, &PropertyStoreId, (void **)&Store);
    ok(Result == S_OK, "The window %ls has no property store: 0x%08lx\n", AppId, Result);
    if (SUCCEEDED(Result))
    {
        Value.vt = VT_LPWSTR;
        Value.pwszVal = (PWSTR)AppId;
        Result = IPropertyStore_SetValue(Store, &Key, &Value);
        ok(SUCCEEDED(Result), "The window %ls could not get its application id: 0x%08lx\n", AppId, Result);
        IPropertyStore_Release(Store);
    }
    return Window;
}

static BOOL ButtonRect(HANDLE Explorer, INT Index, RECT *Rect)
{
    RECT *Remote = VirtualAllocEx(Explorer, NULL, sizeof(*Rect), MEM_COMMIT, PAGE_READWRITE);
    SIZE_T Done = 0;
    BOOL Found;

    if (!Remote)
        return FALSE;
    Found = SendMessageW(Toolbar, TB_GETITEMRECT, Index, (LPARAM)Remote) &&
            ReadProcessMemory(Explorer, Remote, Rect, sizeof(*Rect), &Done) && Done == sizeof(*Rect);
    VirtualFreeEx(Explorer, Remote, 0, MEM_RELEASE);
    return Found;
}

static VOID CheckIcon(const RECT *Button)
{
    INT Middle = (Button->top + Button->bottom) / 2, Center = (Button->left + Button->right) / 2, Darkest = 255,
        Brightest = 0;
    RECT Client;
    HBITMAP Surface;
    HGDIOBJ Old;
    DWORD *Bits;
    HDC Dc;

    GetClientRect(Toolbar, &Client);
    Surface = CreateSurface(Client.right, Client.bottom, &Bits);
    Dc = CreateCompatibleDC(NULL);
    Old = SelectObject(Dc, Surface);
    ok(PrintWindow(Toolbar, Dc, PW_CLIENTONLY), "The task buttons could not be printed: %lu\n", GetLastError());
    GdiFlush();
    for (INT X = Center - 12; X < Center + 12; X++)
    {
        INT Green = GetGValue(Bits[Middle * Client.right + X]);

        Darkest = min(Darkest, Green);
        Brightest = max(Brightest, Green);
    }
    ok(Darkest >= 48 && Brightest <= 207 && Brightest > 96,
       "The stripes of a %d pixel icon show levels from %d to %d on the taskbar\n", ICON_SIZE, Darkest, Brightest);
    SelectObject(Dc, Old);
    DeleteDC(Dc);
    DeleteObject(Surface);
}

START_TEST(TaskIconScale)
{
    HWND Tray = FindWindowW(L"Shell_TrayWnd", NULL), TaskWindow = NULL, Window;
    UINT ShellHook = RegisterWindowMessageW(L"SHELLHOOK");
    WNDCLASSW Class = { 0 };
    DWORD ProcessId = 0;
    RECT Button = { 0 };
    HANDLE Explorer;
    MSG Message;

    if (Tray)
        EnumChildWindows(Tray, FindTaskWindow, (LPARAM)&TaskWindow);
    Toolbar = TaskWindow ? FindWindowExW(TaskWindow, NULL, TOOLBARCLASSNAMEW, NULL) : NULL;
    if (!Toolbar)
    {
        win_skip("The taskbar has no task toolbar\n");
        return;
    }
    GetWindowThreadProcessId(TaskWindow, &ProcessId);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    Explorer = OpenProcess(SYNCHRONIZE | PROCESS_VM_OPERATION | PROCESS_VM_READ, FALSE, ProcessId);
    Stripes = CreateStripes();
    Class.lpfnWndProc = ScaleProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"TaskIconScale";
    ok(Explorer && Stripes && RegisterClassW(&Class), "The test could not be set up: %lu\n", GetLastError());
    Window = CreateTask(L"LiberNT.Test.IconScale.Stripes");
    Fence = CreateTask(L"LiberNT.Test.IconScale.Fence");
    if (Explorer && Stripes && Window && Fence)
    {
        Buttons = -1;
        PostMessageW(TaskWindow, ShellHook, HSHELL_WINDOWCREATED, (LPARAM)Window);
        PostMessageW(TaskWindow, ShellHook, HSHELL_WINDOWCREATED, (LPARAM)Fence);
        while (Buttons < 0 &&
               MsgWaitForMultipleObjects(1, &Explorer, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
        {
            while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
                DispatchMessageW(&Message);
        }
        ok(Buttons > 0, "The taskbar has %d buttons after a window opened\n", (INT)Buttons);
        if (Buttons > 0 && ButtonRect(Explorer, (INT)Buttons - 1, &Button))
            CheckIcon(&Button);
        else
            ok(0, "The window has no button on the taskbar\n");
        PostMessageW(TaskWindow, ShellHook, HSHELL_WINDOWDESTROYED, (LPARAM)Fence);
        PostMessageW(TaskWindow, ShellHook, HSHELL_WINDOWDESTROYED, (LPARAM)Window);
    }
    if (Fence)
        DestroyWindow(Fence);
    if (Window)
        DestroyWindow(Window);
    if (Stripes)
        DestroyIcon(Stripes);
    if (Explorer)
        CloseHandle(Explorer);
    CoUninitialize();
}
