/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the 3D text screen saver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wingdi.h>
#include <winnls.h>
#include <winreg.h>
#include <winuser.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <stdio.h>

#define SAVER_NAME      L"3D Text"
#define SETTINGS_TITLE  L"3D Text Settings"
#define OPTIONS_KEY     L"Software\\Microsoft\\Windows\\CurrentVersion\\Screensavers\\ssText3d"
#define SCREEN_KEY      OPTIONS_KEY L"\\Screen 1"
#define BACKUP_KEY      L"Software\\LiberNT Text Screen Saver Test"
#define HOST_WIDTH      400
#define HOST_HEIGHT     300
#define STYLE_NONE      0
#define STYLE_SPIN      1

#define ID_DISPLAY              1002
#define ID_TIME                 1004
#define ID_CUSTOM_TEXT          1005
#define ID_SOLID                1007
#define ID_TEXTURE              1008
#define ID_REFLECTION           1009
#define ID_SPECULAR             1012
#define ID_SPEED                1013
#define ID_STYLE                1014
#define ID_RESOLUTION           1016
#define ID_CHOOSE_COLOR         1017
#define ID_SIZE                 1020
#define ID_CHOOSE_TEXTURE       1022
#define ID_CHOOSE_REFLECTION    1024
#define ID_CUSTOM_TEXTURE       1025
#define ID_CUSTOM_REFLECTION    1026
#define ID_CUSTOM_COLOR         1027
#define ID_CHOOSE_FONT          1028
#define ID_TEXT                 1029
#define ID_DISABLE_HARDWARE     2005

typedef struct _SAVER
{
    HANDLE Process;
    DWORD Id;
    HWINEVENTHOOK Hook;
    PCWSTR Class;
    HWND Except;
    HWND Window;
} SAVER;

static WCHAR SaverPath[MAX_PATH];

static VOID CALLBACK
HandleEvent(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
}

static BOOL CALLBACK
FindWindowOfSaver(HWND Window, LPARAM Parameter)
{
    SAVER *Saver = (SAVER *)Parameter;
    WCHAR Class[64];
    DWORD Process;

    GetWindowThreadProcessId(Window, &Process);
    if (Process != Saver->Id || Window == Saver->Except || !(GetWindowLongW(Window, GWL_STYLE) & WS_VISIBLE) ||
        !GetClassNameW(Window, Class, ARRAYSIZE(Class)) || (Saver->Class && wcscmp(Class, Saver->Class)))
        return TRUE;
    Saver->Window = Window;
    return FALSE;
}

static BOOL
WaitAndDispatch(HANDLE Process)
{
    DWORD Wait = MsgWaitForMultipleObjects(1, &Process, FALSE, INFINITE, QS_ALLINPUT);
    MSG Message;

    if (Wait != WAIT_OBJECT_0 && Wait != WAIT_OBJECT_0 + 1)
        ok(FALSE, "waiting returned %lu, error %lu\n", Wait, GetLastError());
    if (Wait != WAIT_OBJECT_0 + 1)
        return FALSE;
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    return TRUE;
}

static VOID
StopSaver(SAVER *Saver)
{
    if (Saver->Hook)
        UnhookWinEvent(Saver->Hook);
    TerminateProcess(Saver->Process, 99);
    WaitForSingleObject(Saver->Process, INFINITE);
    CloseHandle(Saver->Process);
}

/* Every window the process shows wakes this thread, and so does the end of the process. */
static HWND
WaitForWindow(SAVER *Saver, HWND Parent, PCWSTR Class, HWND Except)
{
    Saver->Class = Class;
    Saver->Except = Except;
    Saver->Window = NULL;
    do
    {
        if (Parent)
            EnumChildWindows(Parent, FindWindowOfSaver, (LPARAM)Saver);
        else
            EnumWindows(FindWindowOfSaver, (LPARAM)Saver);
    }
    while (!Saver->Window && WaitAndDispatch(Saver->Process));
    return Saver->Window;
}

static HWND
StartSaver(PCWSTR Arguments, HWND Parent, PCWSTR Class, SAVER *Saver)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Information;
    WCHAR Command[MAX_PATH + 32];
    HWND Window;
    BOOL Success;

    _snwprintf(Command, ARRAYSIZE(Command), L"\"%ls\"%ls", SaverPath, Arguments);
    Success = CreateProcessW(NULL, Command, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &Startup, &Information);
    ok(Success, "starting %ls failed with %lu\n", Command, GetLastError());
    if (!Success)
        return NULL;
    Saver->Process = Information.hProcess;
    Saver->Id = Information.dwProcessId;
    Saver->Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, HandleEvent, Saver->Id, 0, WINEVENT_OUTOFCONTEXT);
    ok(Saver->Hook != NULL, "SetWinEventHook failed with %lu\n", GetLastError());
    Success = Saver->Hook && ResumeThread(Information.hThread) != (DWORD)-1;
    ok(Success, "%ls did not start, error %lu\n", Command, GetLastError());
    CloseHandle(Information.hThread);
    Window = Success ? WaitForWindow(Saver, Parent, Class, NULL) : NULL;
    ok(Window != NULL, "'%ls' shows no window\n", Arguments);
    if (!Window)
        StopSaver(Saver);
    return Window;
}

static VOID
CheckExit(SAVER *Saver, PCSTR Reason)
{
    DWORD Code = 1;

    while (WaitAndDispatch(Saver->Process));
    GetExitCodeProcess(Saver->Process, &Code);
    ok(Code == 0, "%s: the screen saver returned %lu\n", Reason, Code);
    StopSaver(Saver);
}

/* A message that could not be posted closes nothing, so there is no end to wait for */
static VOID
CloseSaver(SAVER *Saver, HWND Window, UINT Message, WPARAM WParam, PCSTR Reason)
{
    BOOL Posted = PostMessageW(Window, Message, WParam, 0);

    ok(Posted, "%s: posting the message failed with %lu\n", Reason, GetLastError());
    if (Posted)
        CheckExit(Saver, Reason);
    else
        StopSaver(Saver);
}

static VOID
SetNumber(PCWSTR Name, DWORD Value)
{
    LSTATUS Status = RegSetKeyValueW(HKEY_CURRENT_USER, OPTIONS_KEY, Name, REG_DWORD, &Value, sizeof(Value));

    ok(Status == ERROR_SUCCESS, "setting %ls failed with %ld\n", Name, Status);
}

static VOID
SetString(PCWSTR Name, PCWSTR Value)
{
    LSTATUS Status = RegSetKeyValueW(HKEY_CURRENT_USER, OPTIONS_KEY, Name, REG_SZ, Value, (wcslen(Value) + 1) * sizeof(WCHAR));

    ok(Status == ERROR_SUCCESS, "setting %ls failed with %ld\n", Name, Status);
}

static VOID
CheckNumber(PCWSTR Key, PCWSTR Name, DWORD Expected)
{
    DWORD Value = 0xdeadbeef, Size = sizeof(Value);
    LSTATUS Status = RegGetValueW(HKEY_CURRENT_USER, Key, Name, RRF_RT_REG_DWORD, NULL, &Value, &Size);

    ok(Status == ERROR_SUCCESS && Value == Expected, "%ls is %lu, expected %lu, status %ld\n", Name, Value, Expected, Status);
}

static VOID
CheckString(PCWSTR Name, PCWSTR Expected)
{
    WCHAR Value[MAX_PATH] = L"";
    DWORD Size = sizeof(Value);
    LSTATUS Status = RegGetValueW(HKEY_CURRENT_USER, OPTIONS_KEY, Name, RRF_RT_REG_SZ, NULL, Value, &Size);

    ok(Status == ERROR_SUCCESS && !wcscmp(Value, Expected), "%ls is '%ls', expected '%ls', status %ld\n", Name, Value, Expected,
       Status);
}

static VOID
CopyOptions(PCWSTR From, PCWSTR To)
{
    HKEY Source, Target;

    RegDeleteTreeW(HKEY_CURRENT_USER, To);
    if (RegOpenKeyExW(HKEY_CURRENT_USER, From, 0, KEY_READ, &Source) != ERROR_SUCCESS)
        return;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, To, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Target, NULL) == ERROR_SUCCESS)
    {
        LSTATUS Status = RegCopyTreeW(Source, NULL, Target);

        ok(Status == ERROR_SUCCESS, "copying %ls failed with %ld\n", From, Status);
        RegCloseKey(Target);
    }
    RegCloseKey(Source);
}

static VOID
SetOptions(VOID)
{
    SetNumber(L"SurfaceType", 0);
    SetNumber(L"Specular", 0);
    SetNumber(L"SurfaceColor", RGB(255, 0, 0));
    SetNumber(L"UseCustomColor", 1);
    SetNumber(L"UseCustomTexture", 0);
    SetNumber(L"UseCustomEnvironment", 0);
    SetNumber(L"MeshQuality", 300);
    SetNumber(L"Size", 4);
    SetNumber(L"RotationSpeed", 7);
    SetNumber(L"RotationStyle", 0);
    SetNumber(L"DisplayTime", 0);
    SetNumber(L"FontWeight", FW_BOLD);
    SetNumber(L"FontHeight", 96);
    SetNumber(L"FontItalic", 0);
    SetNumber(L"FontCharSet", DEFAULT_CHARSET);
    SetNumber(L"FontPitchFamily", DEFAULT_PITCH);
    SetString(L"DisplayString", L"Hi");
    SetString(L"FontFace", L"Arial");
    SetString(L"CustomTexture", L"");
    SetString(L"CustomEnvironment", L"");
}

static VOID
TestName(BOOL English)
{
    HMODULE Module = LoadLibraryExW(SaverPath, NULL, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    WCHAR Text[128] = L"";

    ok(LoadStringW(Module, 1, Text, ARRAYSIZE(Text)) != 0, "the name is missing\n");
    if (English)
        ok(!wcscmp(Text, SAVER_NAME), "the name is '%ls'\n", Text);
    FreeLibrary(Module);
}

static VOID
TestFullScreen(BOOL English)
{
    static const struct { PCSTR Name; UINT Message; WPARAM WParam; } Closing[] =
    {
        { "key down", WM_KEYDOWN, VK_SPACE }, { "button", WM_LBUTTONDOWN, 0 }, { "close", WM_CLOSE, 0 },
        { "system close", WM_SYSCOMMAND, SC_CLOSE }, { "deactivation", WM_ACTIVATEAPP, FALSE },
    };
    static const struct { PCSTR Name; UINT Message; WPARAM WParam; } Staying[] =
    {
        { "key up", WM_KEYUP, VK_SPACE }, { "system key", WM_SYSKEYDOWN, VK_F2 }, { "wheel", WM_MOUSEWHEEL, 0 },
        { "mouse message", WM_MOUSEMOVE, 0 },
    };
    static const PCWSTR Arguments[] = { L" /s", L" -s", L" /S", L" /x", L" /a" };
    ULONG Index, Message;
    WCHAR Text[64];
    SAVER Saver;
    HWND Window;
    RECT Rect;

    for (Index = 0; Index < ARRAYSIZE(Closing); ++Index)
    {
        Window = StartSaver(Arguments[Index], NULL, NULL, &Saver);
        if (!Window)
            continue;
        Text[0] = 0;
        GetClassNameW(Window, Text, ARRAYSIZE(Text));
        ok(wcscmp(Text, L"#32770"), "'%ls' opened the settings\n", Arguments[Index]);
        if (!wcscmp(Text, L"#32770"))
        {
            StopSaver(&Saver);
            continue;
        }
        if (!Index)
        {
            GetWindowTextW(Window, Text, ARRAYSIZE(Text));
            if (English)
                ok(!wcscmp(Text, SAVER_NAME), "the title is '%ls'\n", Text);
            ok(GetWindowLongW(Window, GWL_STYLE) == (LONG)(WS_POPUP | WS_VISIBLE | WS_CLIPSIBLINGS), "the style is %lx\n",
               GetWindowLongW(Window, GWL_STYLE));
            ok(GetWindowLongW(Window, GWL_EXSTYLE) == (WS_EX_TOPMOST | WS_EX_TOOLWINDOW), "the extended style is %lx\n",
               GetWindowLongW(Window, GWL_EXSTYLE));
            GetWindowRect(Window, &Rect);
            ok(Rect.left == 0 && Rect.top == 0 && Rect.right == GetSystemMetrics(SM_CXSCREEN) &&
               Rect.bottom == GetSystemMetrics(SM_CYSCREEN), "the window does not cover the screen\n");
            for (Message = 0; Message < ARRAYSIZE(Staying); ++Message)
            {
                SendMessageW(Window, Staying[Message].Message, Staying[Message].WParam, 0);
                SendMessageW(Window, WM_NULL, 0, 0);
                ok(IsWindow(Window), "%s closed the screen saver\n", Staying[Message].Name);
            }
        }
        CloseSaver(&Saver, Window, Closing[Index].Message, Closing[Index].WParam, Closing[Index].Name);
    }
}

/* The host is black, so every other colour on it comes from the screen saver.
 * The screen saver may wait for an answer of the host, so its messages are handled here too. */
static BOOL
LookForText(HWND Host, SAVER *Saver, RECT *Bounds, COLORREF *Brightest)
{
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), HOST_WIDTH, -HOST_HEIGHT, 1, 32, BI_RGB } };
    HDC Screen = GetDC(NULL), Dc = CreateCompatibleDC(Screen);
    POINT Origin = { 0, 0 };
    HBITMAP Bitmap, Old;
    BOOL Found = FALSE;
    DWORD *Pixels;
    MSG Message;
    int X, Y;

    Bitmap = CreateDIBSection(Screen, &Info, DIB_RGB_COLORS, (PVOID *)&Pixels, NULL, 0);
    Old = SelectObject(Dc, Bitmap);
    ClientToScreen(Host, &Origin);
    SetRect(Bounds, HOST_WIDTH, HOST_HEIGHT, 0, 0);
    *Brightest = 0;
    while (!Found && WaitForSingleObject(Saver->Process, 0) == WAIT_TIMEOUT)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
        DwmFlush();
        BitBlt(Dc, 0, 0, HOST_WIDTH, HOST_HEIGHT, Screen, Origin.x, Origin.y, SRCCOPY);
        GdiFlush();
        for (Y = 0; Y < HOST_HEIGHT; ++Y)
        {
            for (X = 0; X < HOST_WIDTH; ++X)
            {
                DWORD Pixel = Pixels[Y * HOST_WIDTH + X] & 0xffffff;

                if (!(Pixel & 0xe0e0e0))
                    continue;
                Found = TRUE;
                Bounds->left = min(Bounds->left, X);
                Bounds->top = min(Bounds->top, Y);
                Bounds->right = max(Bounds->right, X + 1);
                Bounds->bottom = max(Bounds->bottom, Y + 1);
                *Brightest = RGB(max(GetRValue(*Brightest), (Pixel >> 16) & 0xff), max(GetGValue(*Brightest), (Pixel >> 8) & 0xff),
                                 max(GetBValue(*Brightest), Pixel & 0xff));
            }
        }
    }
    SelectObject(Dc, Old);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
    ReleaseDC(NULL, Screen);
    return Found;
}

static VOID
TestPreview(COLORREF Color, ULONG Size, ULONG Style)
{
    static const WNDCLASSW Class = { 0, DefWindowProcW, 0, 0, NULL, NULL, NULL, NULL, NULL, L"LiberNT saver host" };
    WNDCLASSW HostClass = Class;
    WCHAR Arguments[32];
    HWND Host, Window;
    COLORREF Seen;
    BOOL Destroyed;
    SAVER Saver;
    LONG Limit;
    RECT Rect;

    SetNumber(L"SurfaceColor", Color);
    SetNumber(L"Size", Size);
    SetNumber(L"RotationStyle", Style);
    HostClass.hbrBackground = GetStockObject(BLACK_BRUSH);
    RegisterClassW(&HostClass);
    Host = CreateWindowExW(WS_EX_TOPMOST, HostClass.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 50, 50, HOST_WIDTH, HOST_HEIGHT,
                           NULL, NULL, NULL, NULL);
    UpdateWindow(Host);
    DwmFlush();
    _snwprintf(Arguments, ARRAYSIZE(Arguments), L" /p %lu", HandleToUlong(Host));
    Window = StartSaver(Arguments, Host, NULL, &Saver);
    if (!Window)
    {
        DestroyWindow(Host);
        return;
    }
    ok(GetParent(Window) == Host, "the parent is %p\n", GetParent(Window));
    ok(GetWindowLongW(Window, GWL_STYLE) == (WS_CHILD | WS_VISIBLE), "the style is %lx\n", GetWindowLongW(Window, GWL_STYLE));
    GetClientRect(Window, &Rect);
    ok(Rect.right == HOST_WIDTH && Rect.bottom == HOST_HEIGHT, "the preview is %ld x %ld\n", Rect.right, Rect.bottom);
    SendMessageW(Window, WM_KEYDOWN, VK_SPACE, 0);
    SendMessageW(Window, WM_NULL, 0, 0);
    ok(IsWindow(Window), "a key closed the preview\n");
    ok(LookForText(Host, &Saver, &Rect, &Seen), "the preview ended without text\n");
    trace("size %lu: text at %ld,%ld to %ld,%ld, colour %06lx\n", Size, Rect.left, Rect.top, Rect.right, Rect.bottom, Seen);
    ok((GetRValue(Seen) >= 0x40) == (GetRValue(Color) != 0) && (GetGValue(Seen) >= 0x40) == (GetGValue(Color) != 0) &&
       (GetBValue(Seen) >= 0x40) == (GetBValue(Color) != 0), "the text has the colour %06lx, expected %06lx\n", Seen, Color);
    Limit = (250 + 75 * Size) * HOST_HEIGHT / 1000 + 2;
    ok(Rect.right - Rect.left <= Limit && Rect.bottom - Rect.top <= Limit, "size %lu: the text is %ld x %ld, limit %ld\n", Size,
       Rect.right - Rect.left, Rect.bottom - Rect.top, Limit);
    if (Style == STYLE_SPIN)
        ok(Rect.left >= (HOST_WIDTH - Limit) / 2 && Rect.right <= (HOST_WIDTH + Limit) / 2 &&
           Rect.top >= (HOST_HEIGHT - Limit) / 2 && Rect.bottom <= (HOST_HEIGHT + Limit) / 2,
           "the spinning text is at %ld,%ld to %ld,%ld\n", Rect.left, Rect.top, Rect.right, Rect.bottom);
    Destroyed = DestroyWindow(Host);
    ok(Destroyed, "DestroyWindow failed with %lu\n", GetLastError());
    if (Destroyed)
        CheckExit(&Saver, "preview");
    else
        StopSaver(&Saver);
}

static VOID
Click(HWND Dialog, int Control)
{
    SendMessageW(GetDlgItem(Dialog, Control), BM_CLICK, 0, 0);
}

static VOID
MoveSlider(HWND Dialog, int Control, int Position)
{
    HWND Slider = GetDlgItem(Dialog, Control);

    SendMessageW(Slider, TBM_SETPOS, TRUE, Position);
    SendMessageW(Dialog, WM_HSCROLL, TB_ENDTRACK, (LPARAM)Slider);
}

static VOID
CheckSlider(HWND Dialog, int Control, LONG Maximum, LONG Page, LONG Position)
{
    HWND Slider = GetDlgItem(Dialog, Control);
    LONG Minimum = SendMessageW(Slider, TBM_GETRANGEMIN, 0, 0), RealMaximum = SendMessageW(Slider, TBM_GETRANGEMAX, 0, 0);
    LONG RealPage = SendMessageW(Slider, TBM_GETPAGESIZE, 0, 0), RealPosition = SendMessageW(Slider, TBM_GETPOS, 0, 0);

    ok(Minimum == 1 && RealMaximum == Maximum && RealPage == Page && RealPosition == Position,
       "slider %d: %ld to %ld, page %ld, at %ld\n", Control, Minimum, RealMaximum, RealPage, RealPosition);
}

static VOID
CheckEnabled(HWND Dialog, int Surface, BOOL Custom, BOOL Text)
{
    static const struct { int Surface, Custom, Choose; } Rows[] =
    {
        { ID_SOLID, ID_CUSTOM_COLOR, ID_CHOOSE_COLOR }, { ID_TEXTURE, ID_CUSTOM_TEXTURE, ID_CHOOSE_TEXTURE },
        { ID_REFLECTION, ID_CUSTOM_REFLECTION, ID_CHOOSE_REFLECTION },
    };
    static const int Always[] =
    {
        IDOK, IDCANCEL, ID_DISPLAY, ID_TIME, ID_CUSTOM_TEXT, ID_CHOOSE_FONT, ID_RESOLUTION, ID_SIZE, ID_STYLE, ID_SPEED, ID_SPECULAR,
        ID_SOLID, ID_TEXTURE, ID_REFLECTION,
    };
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Rows); ++Index)
    {
        BOOL Chosen = Rows[Index].Surface == Surface;

        ok(IsDlgButtonChecked(Dialog, Rows[Index].Surface) == (Chosen ? BST_CHECKED : BST_UNCHECKED), "surface %d is wrong\n",
           Rows[Index].Surface);
        ok(IsWindowEnabled(GetDlgItem(Dialog, Rows[Index].Custom)) == Chosen, "surface %d: control %d is wrong\n", Surface,
           Rows[Index].Custom);
        ok(IsWindowEnabled(GetDlgItem(Dialog, Rows[Index].Choose)) == (Chosen && Custom), "surface %d: control %d is wrong\n",
           Surface, Rows[Index].Choose);
    }
    for (Index = 0; Index < ARRAYSIZE(Always); ++Index)
        ok(IsWindowEnabled(GetDlgItem(Dialog, Always[Index])), "control %d is missing or disabled\n", Always[Index]);
    ok(IsWindowEnabled(GetDlgItem(Dialog, ID_TEXT)) == Text, "the text field is wrong\n");
}

static VOID
TestSettings(BOOL English)
{
    static const PCWSTR Styles[] = { L"None", L"Spin", L"See-saw", L"Wobble", L"Tumble" };
    static const PCWSTR Arguments[] = { L" /c", L" /c:0" };
    HWND Dialog, Display;
    WCHAR Text[64];
    SAVER Saver;
    ULONG Index;

    SetOptions();
    for (Index = 0; Index < ARRAYSIZE(Arguments); ++Index)
    {
        Dialog = StartSaver(Arguments[Index], NULL, L"#32770", &Saver);
        if (!Dialog)
            continue;
        Click(Dialog, ID_TIME);
        CloseSaver(&Saver, Dialog, WM_COMMAND, IDCANCEL, "cancel");
        CheckNumber(OPTIONS_KEY, L"DisplayTime", 0);
    }

    Dialog = StartSaver(L"", NULL, L"#32770", &Saver);
    if (!Dialog)
        return;
    GetWindowTextW(Dialog, Text, ARRAYSIZE(Text));
    if (English)
        ok(!wcscmp(Text, SETTINGS_TITLE), "the title is '%ls'\n", Text);
    CheckSlider(Dialog, ID_RESOLUTION, 10, 1, 3);
    CheckSlider(Dialog, ID_SIZE, 10, 1, 4);
    CheckSlider(Dialog, ID_SPEED, 20, 3, 7);
    ok(SendDlgItemMessageW(Dialog, ID_STYLE, CB_GETCURSEL, 0, 0) == 0, "the rotation type is wrong\n");
    ok(SendDlgItemMessageW(Dialog, ID_STYLE, CB_GETCOUNT, 0, 0) == ARRAYSIZE(Styles), "the rotation types are wrong\n");
    for (Index = 0; English && Index < ARRAYSIZE(Styles); ++Index)
    {
        Text[0] = 0;
        SendDlgItemMessageW(Dialog, ID_STYLE, CB_GETLBTEXT, Index, (LPARAM)Text);
        ok(!wcscmp(Text, Styles[Index]), "rotation type %lu is '%ls'\n", Index, Text);
    }
    SendDlgItemMessageW(Dialog, ID_TEXT, WM_GETTEXT, ARRAYSIZE(Text), (LPARAM)Text);
    ok(!wcscmp(Text, L"Hi"), "the text is '%ls'\n", Text);
    ok(SendDlgItemMessageW(Dialog, ID_TEXT, EM_GETLIMITTEXT, 0, 0) == 20, "the text limit is wrong\n");
    ok(IsDlgButtonChecked(Dialog, ID_SPECULAR) == BST_UNCHECKED, "the highlights are on\n");

    CheckEnabled(Dialog, ID_SOLID, TRUE, TRUE);
    Click(Dialog, ID_CUSTOM_COLOR);
    CheckEnabled(Dialog, ID_SOLID, FALSE, TRUE);
    Click(Dialog, ID_CUSTOM_COLOR);
    Click(Dialog, ID_TEXTURE);
    CheckEnabled(Dialog, ID_TEXTURE, FALSE, TRUE);
    ok(IsDlgButtonChecked(Dialog, ID_CUSTOM_COLOR) == BST_CHECKED, "the disabled box lost its mark\n");
    Click(Dialog, ID_CUSTOM_TEXTURE);
    CheckEnabled(Dialog, ID_TEXTURE, TRUE, TRUE);
    Click(Dialog, ID_REFLECTION);
    CheckEnabled(Dialog, ID_REFLECTION, FALSE, TRUE);
    Click(Dialog, ID_CUSTOM_REFLECTION);
    CheckEnabled(Dialog, ID_REFLECTION, TRUE, TRUE);
    Click(Dialog, ID_CUSTOM_REFLECTION);
    Click(Dialog, ID_TEXTURE);
    SendDlgItemMessageW(Dialog, ID_TEXT, WM_SETTEXT, 0, (LPARAM)L"Other text");
    Click(Dialog, ID_TIME);
    CheckEnabled(Dialog, ID_TEXTURE, TRUE, FALSE);
    Click(Dialog, ID_SPECULAR);
    MoveSlider(Dialog, ID_RESOLUTION, 8);
    MoveSlider(Dialog, ID_SIZE, 2);
    MoveSlider(Dialog, ID_SPEED, 15);
    SendDlgItemMessageW(Dialog, ID_STYLE, CB_SETCURSEL, 3, 0);
    SendMessageW(Dialog, WM_COMMAND, MAKEWPARAM(ID_STYLE, CBN_SELCHANGE), (LPARAM)GetDlgItem(Dialog, ID_STYLE));

    /* Without the button no dialog appears, so there is nothing to wait for */
    Display = GetDlgItem(Dialog, ID_DISPLAY);
    if (Display)
    {
        PostMessageW(Dialog, WM_COMMAND, ID_DISPLAY, (LPARAM)Display);
        Display = WaitForWindow(&Saver, NULL, L"#32770", Dialog);
    }
    ok(Display != NULL, "there is no display dialog\n");
    if (Display)
    {
        ok(IsDlgButtonChecked(Display, ID_DISABLE_HARDWARE) == BST_UNCHECKED, "hardware rendering is off\n");
        SendMessageW(Display, WM_COMMAND, IDCANCEL, 0);
    }
    CloseSaver(&Saver, Dialog, WM_COMMAND, IDOK, "settings");

    CheckNumber(OPTIONS_KEY, L"SurfaceType", 2);
    CheckNumber(OPTIONS_KEY, L"Specular", 1);
    CheckNumber(OPTIONS_KEY, L"SurfaceColor", RGB(255, 0, 0));
    CheckNumber(OPTIONS_KEY, L"UseCustomColor", 1);
    CheckNumber(OPTIONS_KEY, L"UseCustomTexture", 1);
    CheckNumber(OPTIONS_KEY, L"UseCustomEnvironment", 0);
    CheckNumber(OPTIONS_KEY, L"MeshQuality", 800);
    CheckNumber(OPTIONS_KEY, L"Size", 2);
    CheckNumber(OPTIONS_KEY, L"RotationSpeed", 15);
    CheckNumber(OPTIONS_KEY, L"RotationStyle", 3);
    CheckNumber(OPTIONS_KEY, L"DisplayTime", 1);
    CheckNumber(OPTIONS_KEY, L"FontWeight", FW_BOLD);
    CheckNumber(OPTIONS_KEY, L"FontHeight", 96);
    CheckNumber(SCREEN_KEY, L"Disable Hardware", 0);
    CheckString(L"DisplayString", L"Other text");
    CheckString(L"FontFace", L"Arial");
}

START_TEST(TextScreenSaver)
{
    BOOL English = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH;

    GetSystemDirectoryW(SaverPath, ARRAYSIZE(SaverPath) - 16);
    wcscat(SaverPath, L"\\ssText3d.scr");
    ok(GetFileAttributesW(SaverPath) != INVALID_FILE_ATTRIBUTES, "%ls is missing\n", SaverPath);
    if (GetFileAttributesW(SaverPath) == INVALID_FILE_ATTRIBUTES)
        return;
    CopyOptions(OPTIONS_KEY, BACKUP_KEY);
    SetOptions();
    TestName(English);
    TestFullScreen(English);
    TestPreview(RGB(255, 0, 0), 10, STYLE_NONE);
    TestPreview(RGB(0, 255, 0), 1, STYLE_NONE);
    TestPreview(RGB(0, 0, 255), 1, STYLE_SPIN);
    TestSettings(English);
    CopyOptions(BACKUP_KEY, OPTIONS_KEY);
    RegDeleteTreeW(HKEY_CURRENT_USER, BACKUP_KEY);
}
