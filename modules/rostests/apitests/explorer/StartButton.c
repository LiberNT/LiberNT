/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that the taskbar shows the Start button in every theme and a white logo in the LiberNT theme
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF
 */

#include <apitest.h>
#include <windows.h>
#include <uxtheme.h>
#include <libernt/lnttheme.h>

typedef HRESULT(WINAPI *PFN_APPLY)(PCWSTR);
typedef HRESULT(WINAPI *PFN_CLEAR)(VOID);
typedef HRESULT(WINAPI *PFN_FLUSH)(VOID);

START_TEST(StartButton)
{
    HWND Tray, Start, Rebar;
    RECT TrayRect, StartRect, RebarRect;

    Tray = FindWindowW(L"Shell_TrayWnd", NULL);
    if (!Tray)
    {
        skip("no taskbar\n");
        return;
    }
    Start = FindWindowExW(Tray, NULL, L"Button", NULL);
    Rebar = FindWindowExW(Tray, NULL, L"ReBarWindow32", NULL);
    ok(Start != NULL, "no Start button\n");
    ok(Rebar != NULL, "no task band\n");
    if (!Start || !Rebar)
        return;

    ok(GetWindowRect(Tray, &TrayRect), "GetWindowRect failed: %lu\n", GetLastError());
    ok(GetWindowRect(Start, &StartRect), "GetWindowRect failed: %lu\n", GetLastError());
    ok(GetWindowRect(Rebar, &RebarRect), "GetWindowRect failed: %lu\n", GetLastError());
    trace("theme %d: Start %ld,%ld-%ld,%ld task band %ld,%ld-%ld,%ld\n", IsThemeActive(), StartRect.left, StartRect.top,
          StartRect.right, StartRect.bottom, RebarRect.left, RebarRect.top, RebarRect.right, RebarRect.bottom);

    ok(IsWindowVisible(Start), "the Start button is hidden\n");
    ok(StartRect.right - StartRect.left >= GetSystemMetrics(SM_CXSMICON),
       "Start button width %ld\n", StartRect.right - StartRect.left);
    ok(StartRect.bottom - StartRect.top >= GetSystemMetrics(SM_CYSMICON),
       "Start button height %ld\n", StartRect.bottom - StartRect.top);
    ok(StartRect.left >= TrayRect.left && StartRect.right <= TrayRect.right, "Start button outside the taskbar\n");
    if (TrayRect.right - TrayRect.left > TrayRect.bottom - TrayRect.top)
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

START_TEST(StartLogo)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    PFN_FLUSH pFlush = (PFN_FLUSH)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    WCHAR Previous[MAX_PATH] = L"";
    DWORD Size = sizeof(Previous);
    HWND Tray, Start;
    RECT Rect;
    POINT Cursor;
    HDC Screen;
    COLORREF Back;
    LONG White = 0, Blue = 0;

    if (!pApply || !pClear || !pFlush)
    {
        skip("The LiberNT theme engine or DWM is not available\n");
        return;
    }
    if (!IsThemeActive())
    {
        skip("The Classic taskbar draws no Start logo\n");
        return;
    }
    Tray = FindWindowW(L"Shell_TrayWnd", NULL);
    Start = Tray ? FindWindowExW(Tray, NULL, L"Button", NULL) : NULL;
    ok(Start != NULL, "no Start button\n");
    if (!Start)
        return;
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
        Previous[0] = 0;
    GetCursorPos(&Cursor);
    SetCursorPos(GetSystemMetrics(SM_CXSCREEN) / 2, GetSystemMetrics(SM_CYSCREEN) / 3);

    ok(pClear() == S_OK, "The LiberNT theme could not be selected\n");
    SendMessageW(Start, WM_NULL, 0, 0);
    RedrawWindow(Start, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    SendMessageW(Start, WM_NULL, 0, 0);
    pFlush();
    ok(GetWindowRect(Start, &Rect), "GetWindowRect failed: %lu\n", GetLastError());
    Screen = GetDC(NULL);
    Back = GetPixel(Screen, Rect.left + 1, Rect.top + 1);
    if (GetRValue(Back) * 299 + GetGValue(Back) * 587 + GetBValue(Back) * 114 >= 128 * 1000)
    {
        ReleaseDC(NULL, Screen);
        skip("The taskbar is light (%06lx) and keeps the blue Start logo\n", Back);
        goto Done;
    }
    for (LONG Y = Rect.top; Y < Rect.bottom; Y++)
    {
        for (LONG X = Rect.left; X < Rect.right; X++)
        {
            COLORREF Pixel = GetPixel(Screen, X, Y);
            BYTE R = GetRValue(Pixel), G = GetGValue(Pixel), B = GetBValue(Pixel);

            if (Pixel == CLR_INVALID)
                continue;
            if (R >= 224 && G >= 224 && B >= 224)
                White++;
            else if (B >= R + 96)
                Blue++;
        }
    }
    ReleaseDC(NULL, Screen);
    trace("Start logo at %s: %ld white and %ld blue pixels\n", wine_dbgstr_rect(&Rect), White, Blue);
    ok(White > 0, "The LiberNT theme draws no white Start logo\n");
    ok(Blue == 0, "The LiberNT theme draws %ld blue Start logo pixels instead of white ones\n", Blue);

Done:
    if (Previous[0])
        ok(pApply(Previous) == S_OK, "The global theme %ls could not be restored\n", Previous);
    SetCursorPos(Cursor.x, Cursor.y);
}
