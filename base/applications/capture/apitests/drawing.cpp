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

class Controls : public Window
{
public:
    Controls() : On(false), Part(0), Picks(0) {}
    using Window::m_Ui;
    bool On;
    float Part;
    int Picks;

private:
    void Draw(UI &ui)
    {
        ui.Toggle(1, MakeBox(0, 0, 224, 24), L"Check", On);
        ui.Slider(2, MakeBox(0, 24, 224, 24), L"Slide", L"100%", Part);
        if (ui.Pick(3, MakeBox(0, 48, 224, 24), L"Pick", L"One"))
            Picks++;
    }

    void Act(int, int) {}
};

static void Click(HWND window, int x, int y)
{
    SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
    SendMessageW(window, WM_LBUTTONUP, 0, MAKELPARAM(x, y));
}

START_TEST(Panel)
{
    RECT place = { 50, 50, 300, 150 };
    Controls panel;
    float scale;

    LoadTheme();
    ok(panel.Create(L"Panel", WS_POPUP | WS_VISIBLE, WS_EX_TOOLWINDOW | WS_EX_TOPMOST, place, NULL), "No window\n");
    UpdateWindow(panel.Handle());
    scale = panel.m_Ui.Scale;
    ok(scale == 1, "The test needs a scale of 1, not %f\n", scale);
    Click(panel.Handle(), 7, 12);
    ok(panel.On, "The mark of the check box does nothing\n");
    Click(panel.Handle(), 40, 12);
    ok(!panel.On, "The text of the check box does nothing\n");
    Click(panel.Handle(), 30, 36);
    ok(panel.Part == 0, "The name of the slider moves it to %f\n", panel.Part);
    Click(panel.Handle(), 127, 36);
    ok(panel.Part > 0.45f && panel.Part < 0.55f, "The middle of the slider is %f\n", panel.Part);
    Click(panel.Handle(), 178, 36);
    ok(panel.Part == 1, "The end of the slider is %f\n", panel.Part);
    Click(panel.Handle(), 30, 60);
    ok(!panel.Picks, "The name of the list opens it\n");
    Click(panel.Handle(), 150, 60);
    ok(panel.Picks == 1, "The list opened %d times\n", panel.Picks);
    ok(panel.m_Ui.PickBox.Left == 78 && panel.m_Ui.PickBox.Right == 224 && panel.m_Ui.PickBox.Bottom == 71,
       "The list opens at %d, %d, %d\n", panel.m_Ui.PickBox.Left, panel.m_Ui.PickBox.Right, panel.m_Ui.PickBox.Bottom);
    DestroyWindow(panel.Handle());
}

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
