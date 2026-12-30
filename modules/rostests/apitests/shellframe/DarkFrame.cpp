/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a shellframe window tells DWM whether its frame is dark
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shellframe.h"
#include <dwmapi.h>
#include <apitest.h>

using namespace ShellFrame;

class DarkFrameWindow : public FrameWindow
{
protected:
    void OnPaint(Canvas &canvas, const RECT &client) override
    {
        UNREFERENCED_PARAMETER(canvas);
        UNREFERENCED_PARAMETER(client);
    }
    int CaptionHeight() const override { return m_Theme.Scale(32); }
};

static void
CheckFrame(FrameWindow &Frame, BOOL Expected, PCSTR Context)
{
    BOOL Dark = 0xCC;
    HRESULT hr = DwmGetWindowAttribute(Frame.Window(), DWMWA_USE_IMMERSIVE_DARK_MODE, &Dark, sizeof(Dark));

    ok(Frame.CurrentTheme().IsDark() == Expected, "%s: the palette is dark: %d\n", Context,
       Frame.CurrentTheme().IsDark());
    ok(hr == S_OK, "%s: DwmGetWindowAttribute returned %08lx\n", Context, hr);
    ok(Dark == Expected, "%s: the dark frame attribute is %d, expected %d\n", Context, Dark, Expected);
}

START_TEST(DarkFrame)
{
    DarkFrameWindow Frame;
    HWND Window;

    Frame.CurrentTheme().Update(NULL);
    if (Frame.CurrentTheme().HasThemePalette() || Frame.CurrentTheme().IsHighContrast())
    {
        skip("The active theme fixes the palette\n");
        return;
    }
    Frame.CurrentTheme().SetDarkPreference(1);
    Window = Frame.Create(L"LiberNTDarkFrameTest", L"DarkFrame", NULL, 400, 300, SW_HIDE);
    ok(Window != NULL, "The frame window could not be created: %lu\n", GetLastError());
    if (!Window)
        return;
    CheckFrame(Frame, TRUE, "Created dark");
    Frame.CurrentTheme().SetDarkPreference(0);
    SendMessageW(Window, WM_THEMECHANGED, 0, 0);
    CheckFrame(Frame, FALSE, "Switched to light");
    Frame.CurrentTheme().SetDarkPreference(1);
    SendMessageW(Window, WM_THEMECHANGED, 0, 0);
    CheckFrame(Frame, TRUE, "Switched to dark");
    DestroyWindow(Window);
}
