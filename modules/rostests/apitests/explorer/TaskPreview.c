/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that the taskbar preview of a window shows what the screen shows, layered or not
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <propsys.h>

#define PICTURE_WIDTH  240
#define PICTURE_HEIGHT 120
#define PICTURE_PIXEL  0xFFFF0000
#define PAINTED_PIXEL  0xFF0000FF
#define PAINTED_COLOR  RGB(0, 0, 255)
#define MAX_BUTTONS    64
/* Only a shell that does not answer reaches this limit */
#define WATCHDOG       60000

typedef struct _TEST_WINDOW
{
    HWND Window;
    BOOL IconAsked;
    RECT Button;
} TEST_WINDOW;

typedef struct _BUTTONS
{
    INT Count;
    INT Images[MAX_BUTTONS];
} BUTTONS;

static const GUID AppIdFormat = { 0x9f4c2855, 0x9f79, 0x4b39, { 0xa8, 0xd0, 0xe1, 0xd4, 0x2d, 0xe1, 0xd5, 0xf3 } };
static const GUID PropertyStoreId = { 0x886d8eeb, 0x8cf2, 0x4446, { 0x8d, 0x02, 0xcd, 0xba, 0x1d, 0xbd, 0xcf, 0x99 } };
static HWND TaskWindow, Toolbar, Preview;
static DWORD ExplorerId;
static HANDLE Explorer;

static LRESULT CALLBACK TestProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    TEST_WINDOW *Test = (TEST_WINDOW *)GetWindowLongPtrW(Window, GWLP_USERDATA);

    if (Message == WM_GETICON && Test)
    {
        Test->IconAsked = TRUE;
        return (LRESULT)LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
    }
    if (Message == WM_PAINT)
    {
        PAINTSTRUCT Paint;
        HBRUSH Brush = CreateSolidBrush(PAINTED_COLOR);

        BeginPaint(Window, &Paint);
        FillRect(Paint.hdc, &Paint.rcPaint, Brush);
        EndPaint(Window, &Paint);
        DeleteObject(Brush);
        return 0;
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

static VOID CALLBACK PreviewShown(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread,
                                  DWORD Time)
{
    DWORD ProcessId = 0;
    WCHAR Name[32];

    GetWindowThreadProcessId(Window, &ProcessId);
    if (Object == OBJID_WINDOW && ProcessId == ExplorerId && GetClassNameW(Window, Name, ARRAYSIZE(Name)) &&
        !lstrcmpW(Name, L"TrayTaskPreview"))
        Preview = Window;
}

static BOOL Ask(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam, LRESULT *Answer)
{
    DWORD_PTR Result = 0;
    BOOL Answered = SendMessageTimeoutW(Window, Message, WParam, LParam, SMTO_NORMAL, WATCHDOG, &Result) != 0;

    ok(Answered, "Explorer did not answer message 0x%x, error %lu\n", Message, GetLastError());
    if (Answer)
        *Answer = (LRESULT)Result;
    return Answered;
}

static BOOL AskForData(UINT Message, WPARAM WParam, VOID *Data, SIZE_T Size)
{
    VOID *Remote = VirtualAllocEx(Explorer, NULL, Size, MEM_COMMIT, PAGE_READWRITE);
    LRESULT Answer = 0;
    SIZE_T Done = 0;
    BOOL Read;

    ok(Remote != NULL, "No memory in explorer, error %lu\n", GetLastError());
    if (!Remote)
        return FALSE;
    Read = Ask(Toolbar, Message, WParam, (LPARAM)Remote, &Answer) && Answer &&
           ReadProcessMemory(Explorer, Remote, Data, Size, &Done) && Done == Size;
    VirtualFreeEx(Explorer, Remote, 0, MEM_RELEASE);
    return Read;
}

static BOOL ReadButtons(BUTTONS *Buttons)
{
    TBBUTTON Button;
    LRESULT Count;

    if (!Ask(Toolbar, TB_BUTTONCOUNT, 0, 0, &Count))
        return FALSE;
    ok(Count <= MAX_BUTTONS, "The taskbar has %d buttons\n", (INT)Count);
    if (Count > MAX_BUTTONS)
        return FALSE;
    for (Buttons->Count = 0; Buttons->Count < Count; Buttons->Count++)
    {
        if (!AskForData(TB_GETBUTTON, Buttons->Count, &Button, sizeof(Button)))
        {
            ok(FALSE, "Button %d could not be read\n", Buttons->Count);
            return FALSE;
        }
        Buttons->Images[Buttons->Count] = Button.iBitmap;
    }
    return TRUE;
}

/* A new task button has an image of its own */
static INT NewButton(const BUTTONS *Before, const BUTTONS *After)
{
    INT i, j, Found = -1;

    for (i = 0; i < After->Count; i++)
    {
        for (j = 0; j < Before->Count && Before->Images[j] != After->Images[i]; j++);
        if (j < Before->Count)
            continue;
        if (Found >= 0)
            return -1;
        Found = i;
    }
    return Found;
}

static BOOL SetAppId(HWND Window, PCWSTR AppId)
{
    PROPERTYKEY Key = { AppIdFormat, 5 };
    IPropertyStore *Store;
    PROPVARIANT Value;
    HRESULT Result = SHGetPropertyStoreForWindow(Window, &PropertyStoreId, (void **)&Store);

    if (FAILED(Result))
        return FALSE;
    Value.vt = VT_LPWSTR;
    Value.pwszVal = (PWSTR)AppId;
    Result = IPropertyStore_SetValue(Store, &Key, &Value);
    IPropertyStore_Release(Store);
    return SUCCEEDED(Result);
}

static HBITMAP CreatePicture(HDC Dc, LONG Width, LONG Height, ULONG **Bits)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), Width, -Height, 1, 32, BI_RGB } };

    return CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)Bits, NULL, 0);
}

static BOOL ShowPicture(HWND Window)
{
    SIZE Size = { PICTURE_WIDTH, PICTURE_HEIGHT };
    POINT Origin = { 0, 0 };
    BLENDFUNCTION Blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    HDC Dc = CreateCompatibleDC(NULL);
    ULONG *Bits = NULL;
    HBITMAP Bitmap = CreatePicture(Dc, Size.cx, Size.cy, &Bits);
    HGDIOBJ Old;
    BOOL Shown;

    if (!Bitmap)
    {
        DeleteDC(Dc);
        return FALSE;
    }
    for (LONG i = 0; i < Size.cx * Size.cy; i++)
        Bits[i] = PICTURE_PIXEL;
    Old = SelectObject(Dc, Bitmap);
    Shown = UpdateLayeredWindow(Window, NULL, NULL, &Size, Dc, &Origin, 0, &Blend, ULW_ALPHA);
    SelectObject(Dc, Old);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
    return Shown;
}

static BOOL WaitFor(const TEST_WINDOW *Test, BOOL ForPreview)
{
    ULONGLONG Now, End = GetTickCount64() + WATCHDOG;
    MSG Message;

    while (!Test->IconAsked || (ForPreview && !Preview))
    {
        Now = GetTickCount64();
        if (Now >= End ||
            MsgWaitForMultipleObjects(1, &Explorer, FALSE, (DWORD)(End - Now), QS_ALLINPUT) != WAIT_OBJECT_0 + 1)
            return FALSE;
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&Message);
            DispatchMessageW(&Message);
        }
    }
    return TRUE;
}

static BOOL AddWindow(TEST_WINDOW *Test, DWORD ExStyle, PCWSTR AppId, INT y)
{
    BUTTONS Before, After;
    INT Index;

    Test->Window = CreateWindowExW(WS_EX_APPWINDOW | ExStyle, L"TaskPreview", AppId, WS_POPUP, 40, y, PICTURE_WIDTH,
                                   PICTURE_HEIGHT, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Test->Window != NULL, "%ls: the window could not be created, error %lu\n", AppId, GetLastError());
    if (!Test->Window)
        return FALSE;
    SetWindowLongPtrW(Test->Window, GWLP_USERDATA, (LONG_PTR)Test);
    if (!SetAppId(Test->Window, AppId))
    {
        ok(FALSE, "%ls: the application ID could not be set\n", AppId);
        return FALSE;
    }
    if ((ExStyle & WS_EX_LAYERED) && !ShowPicture(Test->Window))
    {
        ok(FALSE, "%ls: the picture could not be set, error %lu\n", AppId, GetLastError());
        return FALSE;
    }
    if (!ReadButtons(&Before))
        return FALSE;
    Test->IconAsked = FALSE;
    ShowWindow(Test->Window, SW_SHOWNOACTIVATE);
    UpdateWindow(Test->Window);
    if (!WaitFor(Test, FALSE))
    {
        ok(FALSE, "%ls: explorer did not list the window\n", AppId);
        return FALSE;
    }
    /* Explorer answers once it added the button */
    if (!Ask(TaskWindow, WM_NULL, 0, 0, NULL) || !ReadButtons(&After))
        return FALSE;
    Index = NewButton(&Before, &After);
    ok(After.Count == Before.Count + 1 && Index >= 0, "%ls: the taskbar has %d buttons after %d, the new one is %d\n", AppId,
       After.Count, Before.Count, Index);
    if (Index < 0 || !AskForData(TB_GETITEMRECT, Index, &Test->Button, sizeof(Test->Button)))
        return FALSE;
    MapWindowPoints(Toolbar, NULL, (POINT *)&Test->Button, 2);
    return TRUE;
}

static VOID CheckPreview(TEST_WINDOW *Test, ULONG Expected, ULONG Other, PCSTR Name)
{
    HDC Dc;
    LONG Width, Height, Right = 0, Wrong = 0;
    ULONG *Bits = NULL;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    RECT Client;

    ok(GetForegroundWindow() != Test->Window, "%s: the window is in the foreground\n", Name);
    Test->IconAsked = FALSE;
    Preview = NULL;
    SetCursorPos((Test->Button.left + Test->Button.right) / 2, (Test->Button.top + Test->Button.bottom) / 2);
    /* A preview asks each window it shows for its icon */
    if (!WaitFor(Test, TRUE))
    {
        ok(FALSE, "%s: explorer did not show a preview of the window\n", Name);
        return;
    }
    if (!Ask(Preview, WM_NULL, 0, 0, NULL))
        return;
    GetClientRect(Preview, &Client);
    Width = Client.right;
    Height = Client.bottom;
    Dc = CreateCompatibleDC(NULL);
    Bitmap = CreatePicture(Dc, Width, Height, &Bits);
    ok(Bitmap != NULL, "%s: a picture of %ldx%ld could not be created\n", Name, Width, Height);
    if (Bitmap)
    {
        Old = SelectObject(Dc, Bitmap);
        ok(PrintWindow(Preview, Dc, PW_CLIENTONLY), "%s: the preview could not be printed: %lu\n", Name,
           GetLastError());
        GdiFlush();
        for (LONG i = 0; i < Width * Height; i++)
        {
            Right += (Bits[i] & 0xFFFFFF) == (Expected & 0xFFFFFF);
            Wrong += (Bits[i] & 0xFFFFFF) == (Other & 0xFFFFFF);
        }
        ok(Right >= Width * Height / 4 && Wrong == 0,
           "%s: the %ldx%ld preview has %ld pixels of what the screen shows and %ld of the other color\n", Name, Width, Height,
           Right, Wrong);
        SelectObject(Dc, Old);
        DeleteObject(Bitmap);
    }
    DeleteDC(Dc);
}

START_TEST(TaskPreview)
{
    HWND Tray = FindWindowW(L"Shell_TrayWnd", NULL);
    TEST_WINDOW Plain = { NULL }, Layered = { NULL };
    WNDCLASSW Class = { 0 };
    HWINEVENTHOOK Hook = NULL;
    HRESULT Result;
    POINT Cursor;

    if (Tray)
        EnumChildWindows(Tray, FindTaskWindow, (LPARAM)&TaskWindow);
    Toolbar = TaskWindow ? FindWindowExW(TaskWindow, NULL, TOOLBARCLASSNAMEW, NULL) : NULL;
    if (!Toolbar)
    {
        win_skip("The taskbar has no task toolbar\n");
        return;
    }
    Result = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(SUCCEEDED(Result), "CoInitializeEx failed: %#lx\n", Result);
    if (FAILED(Result))
        return;
    GetCursorPos(&Cursor);
    Class.lpfnWndProc = TestProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"TaskPreview";
    RegisterClassW(&Class);
    GetWindowThreadProcessId(TaskWindow, &ExplorerId);
    Explorer = OpenProcess(SYNCHRONIZE | PROCESS_VM_OPERATION | PROCESS_VM_READ, FALSE, ExplorerId);
    ok(Explorer != NULL, "The explorer process could not be opened: %lu\n", GetLastError());
    if (!Explorer)
        goto Cleanup;
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, PreviewShown, ExplorerId, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "The window events could not be hooked\n");
    if (!Hook)
        goto Cleanup;
    if (AddWindow(&Plain, 0, L"LiberNT.Test.TaskPreview.Plain", 40) &&
        AddWindow(&Layered, WS_EX_LAYERED, L"LiberNT.Test.TaskPreview.Layered", 200))
    {
        CheckPreview(&Plain, PAINTED_PIXEL, PICTURE_PIXEL, "Plain window");
        CheckPreview(&Layered, PICTURE_PIXEL, PAINTED_PIXEL, "Layered window");
    }

Cleanup:
    SetCursorPos(Cursor.x, Cursor.y);
    if (Hook)
        UnhookWinEvent(Hook);
    if (Layered.Window)
        DestroyWindow(Layered.Window);
    if (Plain.Window)
        DestroyWindow(Plain.Window);
    UnregisterClassW(L"TaskPreview", GetModuleHandleW(NULL));
    if (Explorer)
        CloseHandle(Explorer);
    CoUninitialize();
}
