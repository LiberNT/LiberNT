/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which controls of Settings the Enter key presses
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
#include <enterkey.h>

static LONG Clicks;
static HWND Clicked;

static LRESULT CALLBACK
ParentProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_COMMAND && HIWORD(wParam) == BN_CLICKED && LOWORD(wParam) == 1000)
    {
        Clicks++;
        Clicked = (HWND)lParam;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

START_TEST(SettingsEnterKey)
{
    static const struct
    {
        PCWSTR Class;
        DWORD Style;
        BOOL Pressed;
    } Controls[] =
    {
        { WC_BUTTONW, BS_OWNERDRAW, TRUE },
        { WC_BUTTONW, BS_PUSHBUTTON, TRUE },
        { WC_BUTTONW, BS_DEFPUSHBUTTON, TRUE },
        { WC_BUTTONW, BS_CHECKBOX, FALSE },
        { WC_BUTTONW, BS_AUTORADIOBUTTON, FALSE },
        { WC_EDITW, 0, FALSE },
        { WC_COMBOBOXW, CBS_DROPDOWNLIST, FALSE },
        { TRACKBAR_CLASSW, 0, FALSE },
    };
    INITCOMMONCONTROLSEX Init = { sizeof(Init), ICC_BAR_CLASSES };
    WNDCLASSW Class = { 0 };
    HWND Parent;
    UINT i;

    InitCommonControlsEx(&Init);
    Class.lpfnWndProc = ParentProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"SettingsEnterKeyTest";
    RegisterClassW(&Class);
    Parent = CreateWindowExW(0, Class.lpszClassName, L"", WS_POPUP, 0, 0, 100, 100, NULL, NULL, Class.hInstance, NULL);
    ok(Parent != NULL, "No window: %lu\n", GetLastError());
    for (i = 0; i < ARRAYSIZE(Controls); i++)
    {
        HWND Control = CreateWindowExW(0, Controls[i].Class, L"x", WS_CHILD | WS_TABSTOP | Controls[i].Style, 0, 0, 50, 20,
                                       Parent, (HMENU)1000, Class.hInstance, NULL);
        MSG Down = { Control, WM_KEYDOWN, VK_RETURN, 0x001C0001 }, Again = { Control, WM_KEYDOWN, VK_RETURN, 0x401C0001 };
        MSG Space = { Control, WM_KEYDOWN, VK_SPACE, 0x00390001 }, Up = { Control, WM_KEYUP, VK_RETURN, 0xC01C0001 };

        ok(Control != NULL, "%u: no control: %lu\n", i, GetLastError());
        Clicks = 0;
        Clicked = NULL;
        ok(!SettingsEnterKey(&Space) && !SettingsEnterKey(&Up) && Clicks == 0, "%u: another key was taken\n", i);
        ok(SettingsEnterKey(&Down) == Controls[i].Pressed, "%u: Enter was %s\n", i, Controls[i].Pressed ? "left" : "taken");
        ok(Clicks == Controls[i].Pressed && Clicked == (Controls[i].Pressed ? Control : NULL), "%u: %ld clicks\n", i, Clicks);
        /* the key is held down */
        ok(SettingsEnterKey(&Again) == Controls[i].Pressed && Clicks == Controls[i].Pressed, "%u: %ld clicks\n", i, Clicks);
        EnableWindow(Control, FALSE);
        SettingsEnterKey(&Down);
        ok(Clicks == Controls[i].Pressed, "%u: %ld clicks while it is disabled\n", i, Clicks);
        DestroyWindow(Control);
    }
    DestroyWindow(Parent);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
