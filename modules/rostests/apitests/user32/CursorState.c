/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the cursor and show count of an input queue and the global cursor state
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef struct _THREAD_REQUEST
{
    HCURSOR Set;
    BOOL DoSet;
    INT Shows;
    HCURSOR Before;
    HCURSOR Previous;
    HCURSOR After;
    INT Count;
    HANDLE Done;
    HANDLE Release;
} THREAD_REQUEST, *PTHREAD_REQUEST;

static DWORD WINAPI QueueThread(LPVOID Parameter)
{
    PTHREAD_REQUEST Request = Parameter;
    MSG Message;
    INT Index;

    PeekMessageW(&Message, NULL, 0, 0, PM_NOREMOVE);
    Request->Before = GetCursor();
    if (Request->DoSet)
        Request->Previous = SetCursor(Request->Set);
    Request->After = GetCursor();
    Request->Count = 0x7FFFFFFF;
    for (Index = 0; Index < Request->Shows; Index++)
        Request->Count = ShowCursor(TRUE);
    for (Index = 0; Index > Request->Shows; Index--)
        Request->Count = ShowCursor(FALSE);
    if (Request->Done != NULL)
    {
        SetEvent(Request->Done);
        WaitForSingleObject(Request->Release, 5000);
    }
    return 0;
}

static void RunThread(PTHREAD_REQUEST Request)
{
    HANDLE Thread = CreateThread(NULL, 0, QueueThread, Request, 0, NULL);

    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Thread == NULL)
        return;
    ok(WaitForSingleObject(Thread, 5000) == WAIT_OBJECT_0, "the thread did not finish\n");
    CloseHandle(Thread);
}

static HCURSOR MakeCursor(BOOL Icon)
{
    static const BYTE Bits[32 * 32 / 8 * 2];
    ICONINFO Info = { 0 };
    HCURSOR Cursor;

    Info.fIcon = Icon;
    Info.xHotspot = 1;
    Info.yHotspot = 2;
    Info.hbmMask = CreateBitmap(32, 64, 1, 1, Bits);
    Cursor = CreateIconIndirect(&Info);
    DeleteObject(Info.hbmMask);
    return Cursor;
}

static void Test_ThreadCursor(void)
{
    THREAD_REQUEST Request;
    HCURSOR Initial, Wait, Screen, Previous, Cursor, Icon;
    HBITMAP Bitmap;
    CURSORINFO Info = { sizeof(Info) };

    Wait = LoadCursorW(NULL, (LPCWSTR)IDC_WAIT);
    Initial = GetCursor();
    ok(Initial == Wait, "the queue starts with cursor %p; arrow %p, wait %p, app starting %p, ibeam %p\n", Initial,
       LoadCursorW(NULL, (LPCWSTR)IDC_ARROW), Wait, LoadCursorW(NULL, (LPCWSTR)IDC_APPSTARTING),
       LoadCursorW(NULL, (LPCWSTR)IDC_IBEAM));
    ok(GetCursorInfo(&Info), "GetCursorInfo failed: %lu\n", GetLastError());
    Screen = Info.hCursor;
    ok(Screen == LoadCursorW(NULL, (LPCWSTR)IDC_ARROW) || Screen == LoadCursorW(NULL, (LPCWSTR)IDC_APPSTARTING),
       "the screen shows %p; arrow %p, app starting %p\n", Screen, LoadCursorW(NULL, (LPCWSTR)IDC_ARROW),
       LoadCursorW(NULL, (LPCWSTR)IDC_APPSTARTING));

    ZeroMemory(&Request, sizeof(Request));
    RunThread(&Request);
    ok(Request.Before == Initial, "a new queue starts with %p, expected %p\n", Request.Before, Initial);

    SetLastError(0xdeadbeef);
    Previous = SetCursor(NULL);
    ok(Previous == Initial, "SetCursor(NULL) returned %p, expected %p\n", Previous, Initial);
    ok(GetLastError() == 0xdeadbeef, "SetCursor(NULL) set error %lu\n", GetLastError());
    ok(GetCursor() == NULL, "GetCursor returned %p after SetCursor(NULL)\n", GetCursor());
    Info.cbSize = sizeof(Info);
    ok(GetCursorInfo(&Info), "GetCursorInfo failed: %lu\n", GetLastError());
    ok(Info.hCursor == Screen, "a queue without windows changed the screen cursor to %p\n", Info.hCursor);

    ZeroMemory(&Request, sizeof(Request));
    RunThread(&Request);
    ok(Request.Before == Initial, "a new queue started with %p after another queue cleared its cursor\n",
       Request.Before);

    ZeroMemory(&Request, sizeof(Request));
    Request.DoSet = TRUE;
    Request.Set = NULL;
    RunThread(&Request);
    ok(Request.Previous == Initial, "SetCursor(NULL) in a new queue returned %p\n", Request.Previous);
    ok(Request.After == NULL, "the new queue kept cursor %p\n", Request.After);
    ok(GetCursor() == NULL, "another queue changed this queue's cursor to %p\n", GetCursor());

    SetLastError(0xdeadbeef);
    Previous = SetCursor((HCURSOR)(ULONG_PTR)0xbadbad);
    ok(Previous == NULL, "SetCursor of an invalid handle returned %p\n", Previous);
    ok(GetLastError() == ERROR_INVALID_CURSOR_HANDLE, "SetCursor of an invalid handle set error %lu\n",
       GetLastError());
    ok(GetCursor() == NULL, "SetCursor of an invalid handle changed the cursor to %p\n", GetCursor());

    Bitmap = CreateBitmap(4, 4, 1, 1, NULL);
    SetLastError(0xdeadbeef);
    Previous = SetCursor((HCURSOR)Bitmap);
    ok(Previous == NULL, "SetCursor of a bitmap returned %p\n", Previous);
    ok(GetLastError() == ERROR_INVALID_CURSOR_HANDLE, "SetCursor of a bitmap set error %lu\n", GetLastError());
    DeleteObject(Bitmap);

    Icon = MakeCursor(TRUE);
    ok(Icon != NULL, "CreateIconIndirect failed: %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    Previous = SetCursor(Icon);
    ok(Previous == NULL, "SetCursor of an icon returned %p\n", Previous);
    ok(GetLastError() == 0xdeadbeef, "SetCursor of an icon set error %lu\n", GetLastError());
    ok(GetCursor() == Icon, "GetCursor returned %p, expected the icon %p\n", GetCursor(), Icon);

    Cursor = MakeCursor(FALSE);
    ok(Cursor != NULL, "CreateIconIndirect failed: %lu\n", GetLastError());
    Previous = SetCursor(Cursor);
    ok(Previous == Icon, "SetCursor returned %p, expected the icon %p\n", Previous, Icon);
    ok(DestroyIcon(Icon), "DestroyIcon of an icon no queue shows failed: %lu\n", GetLastError());

    ZeroMemory(&Request, sizeof(Request));
    RunThread(&Request);
    ok(Request.Before == Initial, "a new queue started with %p while another shows %p\n", Request.Before, Cursor);
    Info.cbSize = sizeof(Info);
    ok(GetCursorInfo(&Info), "GetCursorInfo failed: %lu\n", GetLastError());
    ok(Info.hCursor == Screen, "a queue without windows changed the screen cursor to %p\n", Info.hCursor);

    SetCursor(Initial);
    ok(DestroyCursor(Cursor), "DestroyCursor failed: %lu\n", GetLastError());
}

static void Test_DestroyCurrent(void)
{
    THREAD_REQUEST Request;
    HCURSOR Cursor, Other, Previous, Copy;
    ICONINFO Info;
    BOOL Result;

    Cursor = MakeCursor(FALSE);
    ok(Cursor != NULL, "CreateIconIndirect failed: %lu\n", GetLastError());
    SetCursor(Cursor);

    SetLastError(0xdeadbeef);
    Result = DestroyCursor(Cursor);
    ok(!Result, "DestroyCursor of the queue's cursor succeeded\n");
    ok(GetLastError() == 0xdeadbeef, "DestroyCursor of the queue's cursor set error %lu\n", GetLastError());
    ok(GetCursor() == Cursor, "GetCursor returned %p, expected the destroyed cursor %p\n", GetCursor(), Cursor);

    SetLastError(0xdeadbeef);
    Result = GetIconInfo(Cursor, &Info);
    ok(!Result, "GetIconInfo of a destroyed cursor succeeded\n");
    ok(GetLastError() == ERROR_INVALID_CURSOR_HANDLE, "GetIconInfo of a destroyed cursor set error %lu\n",
       GetLastError());
    if (Result)
    {
        DeleteObject(Info.hbmMask);
        DeleteObject(Info.hbmColor);
    }

    SetLastError(0xdeadbeef);
    Copy = CopyCursor(Cursor);
    ok(Copy == NULL, "CopyCursor of a destroyed cursor returned %p\n", Copy);
    ok(GetLastError() == ERROR_INVALID_CURSOR_HANDLE, "CopyCursor of a destroyed cursor set error %lu\n",
       GetLastError());

    SetLastError(0xdeadbeef);
    Previous = SetCursor(Cursor);
    ok(Previous == NULL, "SetCursor of a destroyed cursor returned %p\n", Previous);
    ok(GetLastError() == ERROR_INVALID_CURSOR_HANDLE, "SetCursor of a destroyed cursor set error %lu\n",
       GetLastError());
    ok(GetCursor() == Cursor, "GetCursor returned %p, expected the destroyed cursor %p\n", GetCursor(), Cursor);

    SetLastError(0xdeadbeef);
    Previous = SetCursor(NULL);
    ok(Previous == NULL, "SetCursor(NULL) returned %p in place of the destroyed cursor %p\n", Previous, Cursor);
    ok(GetLastError() == 0xdeadbeef, "SetCursor(NULL) set error %lu\n", GetLastError());
    ok(GetCursor() == NULL, "GetCursor returned %p\n", GetCursor());

    SetLastError(0xdeadbeef);
    Result = DestroyCursor(Cursor);
    ok(!Result, "DestroyCursor of a freed cursor succeeded\n");
    ok(GetLastError() == ERROR_INVALID_CURSOR_HANDLE, "DestroyCursor of a freed cursor set error %lu\n",
       GetLastError());

    Other = MakeCursor(FALSE);
    ok(Other != NULL, "CreateIconIndirect failed: %lu\n", GetLastError());
    ZeroMemory(&Request, sizeof(Request));
    Request.DoSet = TRUE;
    Request.Set = Other;
    Request.Done = CreateEventW(NULL, FALSE, FALSE, NULL);
    Request.Release = CreateEventW(NULL, FALSE, FALSE, NULL);
    {
        HANDLE Thread = CreateThread(NULL, 0, QueueThread, &Request, 0, NULL);

        ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
        if (Thread != NULL)
        {
            ok(WaitForSingleObject(Request.Done, 5000) == WAIT_OBJECT_0, "the thread did not set its cursor\n");
            ok(Request.After == Other, "the other queue shows %p, expected %p\n", Request.After, Other);
            SetLastError(0xdeadbeef);
            Result = DestroyCursor(Other);
            ok(!Result, "DestroyCursor of another queue's cursor succeeded\n");
            ok(GetLastError() == 0xdeadbeef, "DestroyCursor of another queue's cursor set error %lu\n",
               GetLastError());
            SetEvent(Request.Release);
            ok(WaitForSingleObject(Thread, 5000) == WAIT_OBJECT_0, "the thread did not finish\n");
            CloseHandle(Thread);
        }
    }
    SetLastError(0xdeadbeef);
    Result = DestroyCursor(Other);
    ok(!Result, "DestroyCursor of a cursor freed with its queue succeeded\n");
    ok(GetLastError() == ERROR_INVALID_CURSOR_HANDLE, "DestroyCursor after the queue ended set error %lu\n",
       GetLastError());
    CloseHandle(Request.Done);
    CloseHandle(Request.Release);

    SetCursor(LoadCursorW(NULL, (LPCWSTR)IDC_ARROW));
}

static void Test_ShowCount(void)
{
    THREAD_REQUEST Request;
    CURSORINFO Before = { sizeof(Before) }, After = { sizeof(After) };
    INT Base, Count;

    Base = GetSystemMetrics(SM_MOUSEPRESENT) ? 0 : -1;
    ok(GetCursorInfo(&Before), "GetCursorInfo failed: %lu\n", GetLastError());

    Count = ShowCursor(TRUE);
    ok(Count == Base + 1, "ShowCursor(TRUE) returned %d, expected %d\n", Count, Base + 1);
    Count = ShowCursor(TRUE);
    ok(Count == Base + 2, "ShowCursor(TRUE) returned %d, expected %d\n", Count, Base + 2);
    Count = ShowCursor(FALSE);
    ok(Count == Base + 1, "ShowCursor(FALSE) returned %d, expected %d\n", Count, Base + 1);
    Count = ShowCursor(FALSE);
    ok(Count == Base, "ShowCursor(FALSE) returned %d, expected %d\n", Count, Base);
    Count = ShowCursor(FALSE);
    ok(Count == Base - 1, "ShowCursor(FALSE) returned %d, expected %d\n", Count, Base - 1);

    ok(GetCursorInfo(&After), "GetCursorInfo failed: %lu\n", GetLastError());
    ok(After.flags == Before.flags, "a queue without windows changed the cursor flags from %lx to %lx\n",
       Before.flags, After.flags);

    ZeroMemory(&Request, sizeof(Request));
    Request.Shows = -2;
    RunThread(&Request);
    ok(Request.Count == Base - 2, "a new queue counted down to %d, expected %d\n", Request.Count, Base - 2);
    Count = ShowCursor(TRUE);
    ok(Count == Base, "another queue changed this queue's count: ShowCursor(TRUE) returned %d\n", Count);

    ZeroMemory(&Request, sizeof(Request));
    Request.Shows = 3;
    RunThread(&Request);
    ok(Request.Count == Base + 3, "a new queue counted up to %d, expected %d\n", Request.Count, Base + 3);
}

static void Test_CursorInfo(void)
{
    CURSORINFO Info;
    POINT Point;
    BOOL Result;

    SetLastError(0xdeadbeef);
    Result = GetCursorInfo(NULL);
    ok(!Result, "GetCursorInfo(NULL) succeeded\n");
    ok(GetLastError() == ERROR_NOACCESS, "GetCursorInfo(NULL) set error %lu\n", GetLastError());

    ZeroMemory(&Info, sizeof(Info));
    SetLastError(0xdeadbeef);
    Result = GetCursorInfo(&Info);
    ok(!Result, "GetCursorInfo with cbSize 0 succeeded\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "GetCursorInfo with cbSize 0 set error %lu\n", GetLastError());

    ZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info) + 1;
    SetLastError(0xdeadbeef);
    Result = GetCursorInfo(&Info);
    ok(!Result, "GetCursorInfo with a larger cbSize succeeded\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "GetCursorInfo with a larger cbSize set error %lu\n",
       GetLastError());

    ZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    SetLastError(0xdeadbeef);
    Result = GetCursorInfo(&Info);
    ok(Result, "GetCursorInfo failed: %lu\n", GetLastError());
    ok(GetLastError() == 0xdeadbeef, "GetCursorInfo set error %lu\n", GetLastError());
    ok(Info.cbSize == 0, "GetCursorInfo left cbSize at %lu\n", Info.cbSize);
    ok(Info.flags == CURSOR_SHOWING || Info.flags == CURSOR_SUPPRESSED, "the cursor flags are %lx\n", Info.flags);
    ok(Info.hCursor != NULL, "the screen shows no cursor\n");
    ok(GetCursorPos(&Point), "GetCursorPos failed: %lu\n", GetLastError());
    ok(Info.ptScreenPos.x == Point.x && Info.ptScreenPos.y == Point.y,
       "GetCursorInfo reports %ld,%ld, GetCursorPos %ld,%ld\n", Info.ptScreenPos.x, Info.ptScreenPos.y, Point.x,
       Point.y);

    ok(Point.x == GetSystemMetrics(SM_CXSCREEN) / 2 && Point.y == GetSystemMetrics(SM_CYSCREEN) / 2,
       "before any input the cursor is at %ld,%ld on a %dx%d screen\n", Point.x, Point.y,
       GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));

    SetLastError(0xdeadbeef);
    Result = GetCursorPos(NULL);
    ok(!Result, "GetCursorPos(NULL) succeeded\n");
    ok(GetLastError() == ERROR_NOACCESS, "GetCursorPos(NULL) set error %lu\n", GetLastError());
}

typedef struct _DESKTOP_REQUEST
{
    HDESK Desktop;
    BOOL Switched;
    BOOL PosResult;
    DWORD PosError;
    BOOL InfoResult;
    DWORD InfoError;
    INT Count;
    HCURSOR Cursor;
} DESKTOP_REQUEST, *PDESKTOP_REQUEST;

static DWORD WINAPI DesktopThread(LPVOID Parameter)
{
    PDESKTOP_REQUEST Request = Parameter;
    CURSORINFO Info = { sizeof(Info) };
    POINT Point;

    Request->Switched = SetThreadDesktop(Request->Desktop);
    if (!Request->Switched)
        return 0;
    SetLastError(0xdeadbeef);
    Request->PosResult = GetCursorPos(&Point);
    Request->PosError = GetLastError();
    SetLastError(0xdeadbeef);
    Request->InfoResult = GetCursorInfo(&Info);
    Request->InfoError = GetLastError();
    Request->Count = ShowCursor(FALSE);
    Request->Cursor = GetCursor();
    return 0;
}

static void Test_OtherDesktop(void)
{
    DESKTOP_REQUEST Request = { 0 };
    HANDLE Thread;

    Request.Desktop = CreateDesktopW(L"CursorState", NULL, NULL, 0, GENERIC_ALL, NULL);
    ok(Request.Desktop != NULL, "CreateDesktopW failed: %lu\n", GetLastError());
    if (Request.Desktop == NULL)
        return;
    Thread = CreateThread(NULL, 0, DesktopThread, &Request, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Thread != NULL)
    {
        ok(WaitForSingleObject(Thread, 5000) == WAIT_OBJECT_0, "the thread did not finish\n");
        CloseHandle(Thread);
    }
    ok(Request.Switched, "SetThreadDesktop failed\n");
    ok(!Request.PosResult, "GetCursorPos succeeded on a desktop that takes no input\n");
    ok(Request.PosError == ERROR_ACCESS_DENIED, "GetCursorPos on another desktop set error %lu\n", Request.PosError);
    ok(!Request.InfoResult, "GetCursorInfo succeeded on a desktop that takes no input\n");
    ok(Request.InfoError == ERROR_ACCESS_DENIED, "GetCursorInfo on another desktop set error %lu\n",
       Request.InfoError);
    ok(Request.Count == (GetSystemMetrics(SM_MOUSEPRESENT) ? -1 : -2), "ShowCursor on another desktop returned %d\n",
       Request.Count);
    ok(Request.Cursor == LoadCursorW(NULL, (LPCWSTR)IDC_WAIT), "a queue on another desktop starts with %p\n",
       Request.Cursor);
    ok(CloseDesktop(Request.Desktop), "CloseDesktop failed: %lu\n", GetLastError());
}

static DWORD WaitInput(UINT Until)
{
    MSG Message;

    while (GetMessageW(&Message, NULL, 0, 0) > 0)
    {
        DispatchMessageW(&Message);
        if (Message.message == Until)
            break;
    }
    return Message.message;
}

static void Mouse(DWORD Flags, LONG X, LONG Y, DWORD Data)
{
    INPUT Input = { INPUT_MOUSE };

    Input.mi.dwFlags = Flags;
    Input.mi.dx = X;
    Input.mi.dy = Y;
    Input.mi.mouseData = Data;
    ok(SendInput(1, &Input, sizeof(Input)) == 1, "SendInput failed: %lu\n", GetLastError());
}

static void CheckPointer(const char *What, DWORD Flags, BOOL HasCursor)
{
    CURSORINFO Info = { sizeof(Info) };

    ok(GetCursorInfo(&Info), "%s: GetCursorInfo failed: %lu\n", What, GetLastError());
    ok(Info.flags == Flags, "%s: flags %lx, expected %lx\n", What, Info.flags, Flags);
    ok((Info.hCursor != NULL) == HasCursor, "%s: cursor %p\n", What, Info.hCursor);
}

static void Tap(void)
{
    POINTER_TOUCH_INFO Touch = { 0 };

    Touch.pointerInfo.pointerType = PT_TOUCH;
    Touch.pointerInfo.ptPixelLocation.x = Touch.pointerInfo.ptPixelLocation.y = 200;
    Touch.pointerInfo.pointerFlags = POINTER_FLAG_DOWN | POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT;
    ok(InjectTouchInput(1, &Touch), "InjectTouchInput failed: %lu\n", GetLastError());
    WaitInput(WM_POINTERDOWN);
    CheckPointer("touched", CURSOR_SUPPRESSED, TRUE);
    /* A contact that waited too long for this frame was lifted by the system */
    Touch.pointerInfo.pointerFlags = POINTER_FLAG_UP;
    ok(InjectTouchInput(1, &Touch) || GetLastError() == ERROR_TIMEOUT, "InjectTouchInput failed: %lu\n", GetLastError());
    WaitInput(WM_LBUTTONUP);
    CheckPointer("released", CURSOR_SUPPRESSED, TRUE);
}

static void Test_Suppression(void)
{
    WNDCLASSW Class = { 0 };
    HWND Window;

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_CROSS);
    Class.lpszClassName = L"CursorStateSuppression";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());
    Window = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 100, 100, 300, 300,
                             NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    SetForegroundWindow(Window);
    ok(InitializeTouchInjection(1, TOUCH_FEEDBACK_NONE), "InitializeTouchInjection failed: %lu\n", GetLastError());

    SetCursorPos(210, 210);
    Mouse(MOUSEEVENTF_MOVE, 3, 3, 0);
    Mouse(MOUSEEVENTF_WHEEL, 0, 0, WHEEL_DELTA);
    WaitInput(WM_MOUSEWHEEL);
    CheckPointer("first motion", CURSOR_SHOWING, TRUE);
    ShowCursor(FALSE);
    CheckPointer("hidden", 0, FALSE);
    ShowCursor(TRUE);
    CheckPointer("shown", CURSOR_SHOWING, TRUE);

    Tap();
    ShowCursor(FALSE);
    CheckPointer("hidden after the touch", CURSOR_SUPPRESSED, FALSE);
    ShowCursor(TRUE);
    Mouse(MOUSEEVENTF_MOVE, 0, 0, 0);
    Mouse(MOUSEEVENTF_WHEEL, 0, 0, WHEEL_DELTA);
    WaitInput(WM_MOUSEWHEEL);
    CheckPointer("no motion and the wheel", CURSOR_SUPPRESSED, TRUE);
    Mouse(MOUSEEVENTF_LEFTDOWN, 0, 0, 0);
    Mouse(MOUSEEVENTF_LEFTUP, 0, 0, 0);
    WaitInput(WM_LBUTTONUP);
    CheckPointer("button", CURSOR_SUPPRESSED, TRUE);
    SetCursorPos(220, 220);
    WaitInput(WM_MOUSEMOVE);
    CheckPointer("SetCursorPos", CURSOR_SUPPRESSED, TRUE);
    Mouse(MOUSEEVENTF_MOVE, 3, 3, 0);
    Mouse(MOUSEEVENTF_WHEEL, 0, 0, WHEEL_DELTA);
    WaitInput(WM_MOUSEWHEEL);
    CheckPointer("motion", CURSOR_SHOWING, TRUE);

    DestroyWindow(Window);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}

START_TEST(CursorState)
{
    Test_ThreadCursor();
    Test_DestroyCurrent();
    Test_ShowCount();
    Test_CursorInfo();
    Test_OtherDesktop();
    Test_Suppression();
}
