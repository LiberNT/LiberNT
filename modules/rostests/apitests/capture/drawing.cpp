/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests for drawing the windows of Capture
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

class Probe : public Window
{
public:
    Probe() : Frames(0), Acts(0), Nested(0), m_Inside(false) {}
    int Frames, Acts, Nested;

private:
    void Draw(UI &ui)
    {
        Box button = MakeBox(10, 10, 100, 30);

        if (m_Inside)
        {
            Nested++;
            return;
        }
        m_Inside = true;
        Frames++;
        ui.Round(button, 4, Rgb(1, 2, 3));
        InvalidateRect(m_Window, NULL, FALSE);
        UpdateWindow(m_Window);
        ui.Round(button, 4, Rgb(1, 2, 3));
        if (ui.Button(1, button, Icon::None, L"Go"))
            Later(7, 3);
        m_Inside = false;
    }

    void Act(int action, int index)
    {
        ok(!m_Inside, "The action runs while the window draws\n");
        ok(action == 7 && index == 3, "Action %d with %d\n", action, index);
        ok(Working == 1, "%d windows work\n", Working);
        Acts++;
        InvalidateRect(m_Window, NULL, FALSE);
        UpdateWindow(m_Window);
    }

    bool m_Inside;
};

START_TEST(Drawing)
{
    RECT place = { 50, 50, 250, 150 };
    Probe probe;
    int frames;

    LoadTheme();
    ok(probe.Create(L"Probe", WS_POPUP | WS_VISIBLE, WS_EX_TOOLWINDOW | WS_EX_TOPMOST, place, NULL), "No window\n");
    InvalidateRect(probe.Handle(), NULL, FALSE);
    UpdateWindow(probe.Handle());
    ok(probe.Frames > 0, "Nothing was drawn\n");
    ok(probe.Nested == 0, "%d frames were drawn inside another one\n", probe.Nested);
    SendMessageW(probe.Handle(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(20, 20));
    ok(probe.Acts == 0, "Pressing the button already acts\n");
    frames = probe.Frames;
    SendMessageW(probe.Handle(), WM_LBUTTONUP, 0, MAKELPARAM(20, 20));
    ok(probe.Acts == 1, "%d actions ran\n", probe.Acts);
    ok(probe.Frames >= frames + 2, "The window did not draw during the action\n");
    ok(probe.Nested == 0, "%d frames were drawn inside another one\n", probe.Nested);
    ok(Window::Working == 0, "%d windows still work\n", Window::Working);
    DestroyWindow(probe.Handle());
}
