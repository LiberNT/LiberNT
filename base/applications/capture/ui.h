/*
 * PROJECT:     LiberNT Capture
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Colors, controls and the window they live in
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "gfx.h"

namespace Capture
{

struct Theme
{
    Pixel Base, Deep, Field, Hover, Line, Accent, Selected, Text, Faint, OnAccent, Red, RedHover;
};

extern Theme Colors;
static const Pixel Green = 0xFF6BCB8Bu;
static const float TextSize = 12;

void LoadTheme();
const wchar_t *Str(int id);

struct Input
{
    int X, Y, Wheel, Key;
    wchar_t Char;
    bool Down, Pressed, Released, Double, Control, Shift;
};

enum class Look
{
    Plain,
    Clear,
    Panel,
    Primary,
    Danger,
    Chosen
};

class UI : public Canvas
{
public:
    UI();

    void Start(Bitmap &target, const Input &input, float scale);
    void Finish();

    int S(float value) const { return (int)(value * Scale + 0.5f); }
    bool Over(const Box &box) const;
    bool Click(int id, const Box &box, bool focus = true);
    bool Drag(int id, const Box &box);
    bool Pressed(const Box &box) const { return In.Pressed && Over(box); }

    void Label(const Box &box, const wchar_t *text, Align align = Align::Left, bool faint = false, bool bold = false,
               float size = TextSize);
    bool Button(int id, const Box &box, Icon icon, const wchar_t *text, Look look = Look::Panel, bool enabled = true,
                const wchar_t *tip = NULL);
    int ButtonWidth(Icon icon, const wchar_t *text);
    int Wide(const wchar_t *text, bool bold = false) { return TextWidth(text, TextSize * Scale, bold); }
    bool Tabs(int id, const Box &row, const int *names, int count, int &chosen);
    bool Toggle(int id, const Box &row, const wchar_t *text, bool &value);
    bool Slider(int id, const Box &row, const wchar_t *text, const wchar_t *shown, float &value);
    bool Track(int id, const Box &box, float &value);
    void Meter(const Box &box, float level);
    bool Pick(int id, const Box &row, const wchar_t *text, const wchar_t *shown);
    void Rule(const Box &box) { Fill(box, Colors.Line); }

    Input In;
    float Scale;
    int Hot, Active, Focus;
    bool Again, ShowFocus;
    const wchar_t *Tip;
    Box TipBox, PickBox;

private:
    int m_Order[128], m_Count;
};

class Window
{
public:
    Window();
    virtual ~Window();

    bool Create(const wchar_t *title, DWORD style, DWORD extended, const RECT &place, HWND owner);
    void Refresh();
    HWND Handle() const { return m_Window; }
    float Scale() const { return m_Dpi / 96.0f; }

    static int Working;
    static HWND Reaper;

protected:
    virtual void Draw(UI &ui) = 0;
    virtual void Act(int, int) {}
    void Later(int action, int index = 0);
    virtual bool Message(UINT message, WPARAM wParam, LPARAM lParam, LRESULT *result);

    void Frame();
    void SetHidden();
    int Choose(const wchar_t (*names)[32], int count, int now);

    HWND m_Window;
    UINT m_Dpi;
    UI m_Ui;
    Input m_Input;
    Bitmap m_Back;

private:
    static LRESULT CALLBACK Proc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT Handle(UINT message, WPARAM wParam, LPARAM lParam);
    void Edge(bool *flag);
    void ShowTip();

    HWND m_Tip;
    wchar_t m_TipText[96];
    bool m_Tracking, m_Drawing;
    int m_Action, m_Index;
};

RECT WorkArea(HWND window);
void FitDesktop(RECT *place);

}
