/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that the taskbar shows the Start button in every theme
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF
 */

#include <apitest.h>
#include <windows.h>
#include <uxtheme.h>
#include "../../../../base/shell/explorer/desktoplayout.h"

static VOID TestClockFont(BOOL Light, INT Dpi)
{
    LOGFONTW Face;
    SIZE Extent;
    HDC Dc = CreateCompatibleDC(NULL);
    HFONT Font, Old;
    INT Height = MulDiv(12, Dpi, 96);

    ok(!!Dc, "Could not create clock DC\n");
    if (!Dc)
        return;
    Font = ShellCreateClockFont(Height, Light);
    ok(!!Font, "Could not create clock font at %d DPI\n", Dpi);
    if (Font)
    {
        if (GetObjectW(Font, sizeof(Face), &Face) == sizeof(Face))
        {
            ok_eq_int(Face.lfHeight, -Height);
            ok_eq_int(Face.lfWeight, FW_NORMAL);
            ok_eq_int(Face.lfQuality, Light ? DEFAULT_QUALITY : ANTIALIASED_QUALITY);
        }
        else
            ok(0, "Could not read the clock font\n");
        Old = SelectObject(Dc, Font);
        ok(!!Old, "Could not select the clock font\n");
        if (Old)
        {
            BOOL Measured = GetTextExtentPoint32W(Dc, L"12/12/2026", 10, &Extent);
            ok(Measured && Extent.cx > 0 && Extent.cy > 0 && 2 * Extent.cy <= MulDiv(40, Dpi, 96),
               "Two clock lines do not fit at %d DPI\n", Dpi);
            SelectObject(Dc, Old);
        }
        ok(DeleteObject(Font), "The clock font remained selected\n");
    }
    DeleteDC(Dc);
}

static VOID TestCharmClock(INT Dpi)
{
    static const WCHAR * const Labels[] = {L"10:25 AM", L"11:59 PM", L"23:59", L"Wednesday", L"September 30"};
    INT Edge = MulDiv(86, Dpi, 96), Height = Edge * 7 / 5;
    HDC Dc = CreateCompatibleDC(NULL);
    UINT i;

    ok(!!Dc, "Could not create Charms DC\n");
    if (!Dc)
        return;
    for (i = 0; i < ARRAYSIZE(Labels); ++i)
    {
        BOOL Time = i < 3;
        RECT Bounds = {0, 0, Time ? Edge * 3 : Edge * 2, Time ? Height : Height / 4};
        INT Pixels = Time ? Height * 11 / 20 : Height / 5;
        HFONT Original = GetCurrentObject(Dc, OBJ_FONT);
        HFONT Font = ShellCreateCharmFont(Dc, Labels[i], &Bounds, Pixels, FW_LIGHT);
        HFONT Old;
        RECT Needed = {0, 0, 0, 0};

        ok(!!Font, "Could not create Charms font at %d DPI\n", Dpi);
        if (!Font)
            continue;
        ok(GetCurrentObject(Dc, OBJ_FONT) == Original, "Measuring changed the selected font\n");
        Old = SelectObject(Dc, Font);
        ok(!!Old, "Could not select Charms font\n");
        if (Old)
        {
            DrawTextW(Dc, Labels[i], -1, &Needed, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
            ok(Needed.right > 0 && Needed.right <= Bounds.right &&
               Needed.bottom >= Bounds.bottom / 2 && Needed.bottom <= Bounds.bottom,
               "Charms %s needs %ld x %ld in %ld x %ld at %d DPI\n",
               wine_dbgstr_w(Labels[i]), Needed.right, Needed.bottom, Bounds.right, Bounds.bottom, Dpi);
            SelectObject(Dc, Old);
        }
        ok(DeleteObject(Font), "Charms font remained selected\n");
    }
    DeleteDC(Dc);
}

START_TEST(ClockFont)
{
    static const INT Dpi[] = {96, 120, 144, 192};
    UINT i;

    for (i = 0; i < ARRAYSIZE(Dpi); ++i)
    {
        TestClockFont(TRUE, Dpi[i]);
        TestClockFont(FALSE, Dpi[i]);
        TestCharmClock(Dpi[i]);
    }
}

START_TEST(StartButton)
{
    HWND Tray, Start, Rebar;
    RECT TrayRect, StartRect, RebarRect;
    WCHAR Theme[MAX_PATH];
    LPCWSTR Name = L"";
    BOOL Horizontal, Metro, Seven;

    Tray = FindWindowW(L"Shell_TrayWnd", NULL);
    if (!Tray)
    {
        skip("no taskbar\n");
        return;
    }
    Start = FindWindowExW(Tray, NULL, L"Button", NULL);
    Rebar = FindWindowExW(Tray, NULL, L"ReBarWindow32", NULL);
    if (!Start)
        Start = FindWindowExW(Tray, NULL, L"Start", NULL);
    ok(Start != NULL, "no Start button\n");
    ok(Rebar != NULL, "no task band\n");
    if (!Start || !Rebar)
        return;

    ok(GetWindowRect(Tray, &TrayRect), "GetWindowRect failed: %lu\n", GetLastError());
    ok(GetWindowRect(Start, &StartRect), "GetWindowRect failed: %lu\n", GetLastError());
    ok(GetWindowRect(Rebar, &RebarRect), "GetWindowRect failed: %lu\n", GetLastError());
    trace("theme %d: Start %ld,%ld-%ld,%ld task band %ld,%ld-%ld,%ld\n", IsThemeActive(), StartRect.left, StartRect.top,
          StartRect.right, StartRect.bottom, RebarRect.left, RebarRect.top, RebarRect.right, RebarRect.bottom);

    if (!IsWindowVisible(Start))
        ok(FindWindowExW(Tray, NULL, L"Windows.UI.Composition.DesktopWindowContentBridge", NULL) != NULL,
           "the Start button is hidden\n");
    if (SUCCEEDED(GetCurrentThemeName(Theme, ARRAYSIZE(Theme), NULL, 0, NULL, 0)))
    {
        Name = wcsrchr(Theme, L'\\');
        Name = Name ? Name + 1 : Theme;
    }
    Horizontal = TrayRect.right - TrayRect.left > TrayRect.bottom - TrayRect.top;
    Metro = !lstrcmpiW(Name, L"Win8.msstyles");
    Seven = !lstrcmpiW(Name, L"Win7.msstyles");
    if (Metro || Seven)
    {
        HWND Notify = FindWindowExW(Tray, NULL, L"TrayNotifyWnd", NULL);
        HWND ShowDesktop = Notify ? FindWindowExW(Notify, NULL, L"TrayShowDesktopButtonWClass", NULL) : NULL;
        RECT Desk;
        UINT Dpi = GetDpiForWindow(Tray);
        LONG Extent = Horizontal ? StartRect.right - StartRect.left : StartRect.bottom - StartRect.top;
        ok_eq_int(Extent, MulDiv(Metro ? 7 : Horizontal ? 54 : 40, Dpi, 96));
        BOOL HasDesktop = ShowDesktop && GetWindowRect(ShowDesktop, &Desk);
        ok(HasDesktop, "missing Show Desktop strip\n");
        if (HasDesktop && IsWindowVisible(ShowDesktop))
            ok_eq_int(Horizontal ? Desk.right - Desk.left : Desk.bottom - Desk.top,
                       MulDiv(Metro ? 7 : 15, Dpi, 96));
    }
    if (!Metro || !Horizontal)
        ok(StartRect.right - StartRect.left >= GetSystemMetrics(SM_CXSMICON),
           "Start button width %ld\n", StartRect.right - StartRect.left);
    if (!Metro || Horizontal)
        ok(StartRect.bottom - StartRect.top >= GetSystemMetrics(SM_CYSMICON),
           "Start button height %ld\n", StartRect.bottom - StartRect.top);
    ok(StartRect.left >= TrayRect.left && StartRect.right <= TrayRect.right, "Start button outside the taskbar\n");
    if (Horizontal)
        ok(RebarRect.left >= StartRect.right, "task band at %ld covers the Start button ending at %ld\n", RebarRect.left, StartRect.right);
    else
        ok(RebarRect.top >= StartRect.bottom, "task band at %ld covers the Start button ending at %ld\n", RebarRect.top, StartRect.bottom);
}

struct tray_popup
{
    DWORD process;
    HWND window;
};

static BOOL CALLBACK FindTrayPopup(HWND window, LPARAM context)
{
    struct tray_popup *popup = (struct tray_popup *)context;
    WCHAR name[16];
    DWORD process = 0;

    GetWindowThreadProcessId(window, &process);
    if (process == popup->process && IsWindowVisible(window) &&
        GetClassNameW(window, name, ARRAYSIZE(name)) && !wcscmp(name, L"#32768"))
    {
        popup->window = window;
        return FALSE;
    }
    return TRUE;
}

static BOOL HasMenuLabel(HMENU menu, const WCHAR *expected)
{
    int index, count = GetMenuItemCount(menu);

    for (index = 0; index < count; ++index)
    {
        WCHAR label[128], *source = label, *dest = label;

        if (!GetMenuStringW(menu, index, label, ARRAYSIZE(label), MF_BYPOSITION))
            continue;
        for (; *source; ++source)
            if (*source != L'&')
                *dest++ = *source;
        *dest = L'\0';
        if (!lstrcmpiW(label, expected))
            return TRUE;
    }
    return FALSE;
}

START_TEST(TrayContextMenu)
{
    HWND tray = FindWindowW(L"Shell_TrayWnd", NULL);
    struct tray_popup popup = {0};
    MENUBARINFO bar = {sizeof(bar)};
    INPUT click[2] = {0}, escape[2] = {0};
    POINT original, point;
    RECT rect;
    DWORD start, process = 0;

    if (!tray || GetUserDefaultUILanguage() != MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US))
    {
        skip("an English (United States) taskbar is required\n");
        return;
    }
    if (!GetWindowRect(tray, &rect) || !GetCursorPos(&original))
    {
        skip("taskbar or pointer geometry is unavailable\n");
        return;
    }
    point.x = rect.left + (rect.right - rect.left) * 3 / 4;
    point.y = rect.top + (rect.bottom - rect.top) / 2;
    GetWindowThreadProcessId(tray, &popup.process);
    GetWindowThreadProcessId(WindowFromPoint(point), &process);
    EnumWindows(FindTrayPopup, (LPARAM)&popup);
    if (!process || process != popup.process || popup.window || !SetCursorPos(point.x, point.y))
    {
        skip("the taskbar test point is unavailable\n");
        return;
    }

    click[0].type = click[1].type = INPUT_MOUSE;
    click[0].mi.dwFlags = MOUSEEVENTF_RIGHTDOWN;
    click[1].mi.dwFlags = MOUSEEVENTF_RIGHTUP;
    ok(SendInput(ARRAYSIZE(click), click, sizeof(click[0])) == ARRAYSIZE(click), "taskbar click failed\n");
    start = GetTickCount();
    do
    {
        EnumWindows(FindTrayPopup, (LPARAM)&popup);
        if (popup.window)
            break;
        Sleep(50);
    } while (GetTickCount() - start < 2000);

    if (!popup.window)
        win_skip("the taskbar menu uses a non-Win32 popup\n");
    else
    {
        ok(GetMenuBarInfo(popup.window, OBJID_CLIENT, 0, &bar) && bar.hMenu, "taskbar popup menu inaccessible\n");
        if (bar.hMenu)
        {
            ok(!HasMenuLabel(bar.hMenu, L"Lock the Taskbar"), "obsolete taskbar lock action is present\n");
            ok(!HasMenuLabel(bar.hMenu, L"Toolbars"), "obsolete Toolbars submenu is present\n");
            ok(HasMenuLabel(bar.hMenu, L"Task Manager"), "Task Manager action is missing\n");
            ok(HasMenuLabel(bar.hMenu, L"Taskbar settings") || HasMenuLabel(bar.hMenu, L"Properties"),
               "taskbar settings action is missing\n");
        }
    }

    escape[0].type = escape[1].type = INPUT_KEYBOARD;
    escape[0].ki.wVk = escape[1].ki.wVk = VK_ESCAPE;
    escape[1].ki.dwFlags = KEYEVENTF_KEYUP;
    ok(SendInput(ARRAYSIZE(escape), escape, sizeof(escape[0])) == ARRAYSIZE(escape), "popup dismissal failed\n");
    ok(SetCursorPos(original.x, original.y), "pointer restoration failed\n");
}

static BOOL SendTrayMouseButton(DWORD flags)
{
    INPUT input = {0};
    input.type = INPUT_MOUSE;
    input.mi.dwFlags = flags;
    return SendInput(1, &input, sizeof(input)) == 1;
}

START_TEST(TraySizing)
{
    HWND tray = FindWindowW(L"Shell_TrayWnd", NULL);
    POINT original, hit;
    RECT before, after;
    DWORD tray_pid = 0, hit_pid;
    DWORD_PTR hit_type = HTNOWHERE, kind;
    BOOL moved = TRUE, pressed, released;
    LONG row, offset;

    if (GetSystemMetrics(SM_CMONITORS) != 1)
    {
        skip("requires a single-display taskbar session\n");
        return;
    }

    ok(!!tray, "no primary taskbar\n");
    if (!tray)
        return;
    moved = GetWindowRect(tray, &before) && GetCursorPos(&original);
    ok(moved, "taskbar or pointer geometry unavailable\n");
    if (!moved)
        return;
    if (before.top < 180 || before.right - before.left < 480 || before.bottom - before.top < 16)
    {
        skip("a horizontal taskbar at the bottom of the desktop is required\n");
        return;
    }

    GetWindowThreadProcessId(tray, &tray_pid);
    hit.x = before.left + (before.right - before.left) * 3 / 4;
    hit.y = -1;
    for (row = before.top; row < before.top + 8; ++row)
    {
        POINT point = {hit.x, row};
        hit_pid = 0;
        GetWindowThreadProcessId(WindowFromPoint(point), &hit_pid);
        if (!tray_pid || tray_pid != hit_pid ||
            !SendMessageTimeoutW(tray, WM_NCHITTEST, 0, MAKELPARAM(point.x, point.y),
                                 SMTO_ABORTIFHUNG, 1000, &kind))
            continue;
        if (hit.y < 0 || kind == HTTOP)
        {
            hit.y = row;
            hit_type = kind;
        }
        if (kind == HTTOP)
            break;
    }
    ok(hit.y >= before.top, "could not identify the upper taskbar edge\n");
    if (hit.y < before.top)
        return;

    if (!SetCursorPos(hit.x, hit.y))
    {
        ok(0, "could not move the pointer to the taskbar edge\n");
        return;
    }
    Sleep(100);
    pressed = SendTrayMouseButton(MOUSEEVENTF_LEFTDOWN);
    Sleep(140);
    for (offset = 8; offset <= 120; offset += 8)
    {
        moved &= SetCursorPos(hit.x, hit.y - offset);
        Sleep(30);
    }
    released = SendTrayMouseButton(MOUSEEVENTF_LEFTUP);
    moved &= SetCursorPos(original.x, original.y);
    Sleep(700);
    ok(moved && pressed && released, "could not perform complete taskbar drag\n");
    if (!GetWindowRect(tray, &after))
    {
        ok(0, "could not read the taskbar geometry after dragging\n");
        return;
    }
    trace("edge %ld,%ld hit %lu before %ld,%ld,%ld,%ld after %ld,%ld,%ld,%ld\n",
          hit.x, hit.y, (ULONG)hit_type, before.left, before.top, before.right, before.bottom,
          after.left, after.top, after.right, after.bottom);
    ok(EqualRect(&before, &after), "dragging the upper edge resized the taskbar\n");
}
