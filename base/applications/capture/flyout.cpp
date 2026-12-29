/*
 * PROJECT:     LiberNT Capture
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     The panel at the taskbar and what shows while capturing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "app.h"

#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <strsafe.h>
#include <windowsx.h>

namespace Capture
{

static RECT TaskbarArea()
{
    RECT area = { 0, 0, 0, 0 };
    HWND bar = FindWindowW(L"Shell_TrayWnd", NULL);

    if (bar && IsWindowVisible(bar))
        GetWindowRect(bar, &area);
    return area;
}

bool DrawMode(UI &ui, const Box &row)
{
    static const int names[2] = { IDS_VIDEO, IDS_PHOTO };
    int chosen = Options.Video ? 0 : 1;

    if (!ui.Tabs(1, row, names, 2, chosen))
        return false;
    Options.Video = !chosen;
    Options.Save();
    return true;
}

bool DrawSource(UI &ui, int id, const Box &box, Source &from)
{
    static const Icon icons[3] = { Icon::Region, Icon::Window, Icon::Screen };
    static const int names[3] = { IDS_REGION, IDS_WINDOW, IDS_SCREEN };
    bool changed = false;

    ui.Round(box, ui.S(3) * 1.0f, Colors.Field);
    for (int i = 0; i < 3; i++)
    {
        Box one = { box.Left + box.Width() * i / 3, box.Top, box.Left + box.Width() * (i + 1) / 3, box.Bottom };
        if (ui.Button(id + i, one, icons[i], Str(names[i]), from == (Source)i ? Look::Chosen : Look::Clear))
        {
            from = (Source)i;
            changed = true;
        }
    }
    return changed;
}

Asked DrawRecorder(UI &ui, Box *row, const Meters &meters, bool enabled)
{
    bool busy = Program->Recorder.Now() != State::Idle, value;
    int left = row->Left, width = row->Width(), height = ui.S(24), seconds = Program->Recorder.Seconds();
    Asked asked = Asked::Nothing;
    wchar_t text[64];

    for (int i = Options.Video ? 0 : 2; i < 3; i++, row->Top += height)
    {
        static const int names[3] = { IDS_SYSTEM, IDS_MICROPHONE, IDS_POINTER_AND_CLICKS };
        DWORD *options[3] = { &Options.System, &Options.Microphone, &Options.Pointer };
        value = *options[i] != 0;
        if (ui.Toggle(10 + i, MakeBox(left, row->Top, width, height), Str(names[i]), value))
        {
            *options[i] = value;
            if (i == 2)
                Options.Clicks = value;
            Options.Save();
        }
        if (i < 2)
            ui.Meter(MakeBox(row->Right - ui.S(96), row->Top + height / 2 - ui.S(2), ui.S(96), ui.S(4)), meters.Levels[i]);
    }
    if (Options.Video)
    {
        StringCchPrintfW(text, ARRAYSIZE(text), Str(IDS_QUALITY_RATE), Str(IDS_LOW + (int)Min<DWORD>(3, Options.Quality / 26)),
                         Options.Rate);
        if (ui.Pick(13, MakeBox(left, row->Top, width, height), Str(IDS_QUALITY), text))
            asked = Asked::Quality;
        row->Top += height;
    }
    row->Top += ui.S(8);
    if (busy)
        StringCchPrintfW(text, ARRAYSIZE(text), Str(IDS_STOP_AT), seconds / 60, seconds % 60);
    else
        StringCchCopyW(text, ARRAYSIZE(text), Str(Options.Video ? IDS_RECORD : IDS_SHOOT));
    ui.Label(MakeBox(left, row->Top, width, ui.S(28)), Str(Options.Video ? IDS_HOTKEY : IDS_HOTKEY_PHOTO), Align::Left, true);
    int wide = ui.ButtonWidth(Icon::Record, text) + ui.S(8);
    if (ui.Button(14, MakeBox(row->Right - wide, row->Top, wide, ui.S(28)), busy ? Icon::Stop : Options.Video ? Icon::Record :
                  Icon::Camera, text, Look::Danger, busy || enabled))
    {
        if (busy)
            Program->StopRecording();
        else
            asked = Asked::Begin;
    }
    row->Top += ui.S(28);
    return asked;
}

RECT Flyout::Place(float scale) const
{
    RECT work = WorkArea(m_Window), place;
    int gap = (int)(12 * scale);

    place.right = work.right - gap;
    place.bottom = work.bottom - gap;
    place.left = place.right - (int)(300 * scale);
    place.top = Max(work.top, place.bottom - (int)((Options.Video ? 358 : 286) * scale));
    return place;
}

bool Flyout::Open()
{
    HDC screen = GetDC(NULL);
    float scale = GetDeviceCaps(screen, LOGPIXELSX) / 96.0f;
    DWORD round = DWMWCP_ROUND;

    ReleaseDC(NULL, screen);
    m_Menu = false;
    if (!Create(Str(IDS_APP), WS_POPUP, WS_EX_TOPMOST | WS_EX_TOOLWINDOW, Place(scale), NULL))
        return false;
    DwmSetWindowAttribute(m_Window, DWMWA_WINDOW_CORNER_PREFERENCE, &round, sizeof(round));
    SetHidden();
    m_Shelf.Load(m_Window, WM_SHELF);
    SetTimer(m_Window, 1, 40, NULL);
    ShowWindow(m_Window, SW_SHOW);
    SetForegroundWindow(m_Window);
    return true;
}

bool Flyout::Message(UINT message, WPARAM wParam, LPARAM, LRESULT *result)
{
    *result = 0;
    switch (message)
    {
        case WM_TIMER:
            m_Meters.Update(Options.Video != 0);
            Refresh();
            return true;

        case WM_SHELF:
            m_Shelf.Take();
            Refresh();
            return true;

        case WM_ACTIVATE:
            if (LOWORD(wParam) == WA_INACTIVE && !m_Menu)
                Program->Closed(this);
            return true;

        case WM_KEYDOWN:
            if (wParam != VK_ESCAPE)
                return false;
            Program->Closed(this);
            return true;
    }
    return false;
}

enum { DoMenu = 1, DoMode, DoBegin, DoFolder, DoOpen };

void Flyout::Act(int action, int index)
{
    if (action == DoMenu)
    {
        m_Menu = true;
        Program->Menu(m_Window, m_Ui.PickBox, index != 0);
        m_Menu = false;
    }
    else if (action == DoMode)
    {
        RECT place = Place(Scale());
        SetWindowPos(m_Window, NULL, place.left, place.top, place.right - place.left, place.bottom - place.top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
    else if (action == DoBegin)
        Program->Begin(Options.Video != 0, NULL, false);
    else if (action == DoFolder)
        Program->OpenFolder();
    else
        Program->OpenFilm(m_Shelf.Items[index].Path, false);
}

void Flyout::Draw(UI &ui)
{
    int pad = ui.S(10), size = ui.S(28), height = ui.S(34);
    Box row = { pad, ui.S(4), m_Back.Width - pad, m_Back.Height }, box;
    wchar_t text[96];

    ui.Frame(m_Back.Bounds(), 0, 1, Colors.Line);
    if (DrawMode(ui, MakeBox(row.Left, row.Top, row.Width(), size)))
        Later(DoMode);
    box = MakeBox(row.Right - size, row.Top, size, size);
    if (ui.Button(4, box, Icon::Settings, NULL, Look::Plain, true, Str(IDS_SETTINGS)))
    {
        ui.PickBox = box;
        Later(DoMenu);
    }
    if (ui.Button(5, MakeBox(box.Left - size - ui.S(4), row.Top, size, size), Icon::Folder, NULL, Look::Plain, true,
                  Str(IDS_OPEN_FOLDER)))
        Later(DoFolder);
    row.Top += size + ui.S(6);
    if (DrawSource(ui, 6, MakeBox(row.Left, row.Top, row.Width(), size), Options.From))
        Options.Save();
    row.Top += size + ui.S(6);
    Asked asked = DrawRecorder(ui, &row, m_Meters, true);
    if (asked == Asked::Quality)
        Later(DoMenu, 1);
    else if (asked == Asked::Begin)
        Later(DoBegin);
    row.Top += ui.S(8);
    ui.Rule(MakeBox(0, row.Top, m_Back.Width, 1));
    row.Top += ui.S(6);
    ui.Label(MakeBox(row.Left, row.Top, row.Width(), ui.S(24)), Str(IDS_LATEST), Align::Left, false, true);
    row.Top += ui.S(24);
    for (int i = 0; i < Shelf::Count && m_Shelf.Items[i].Path[0]; i++, row.Top += height)
    {
        const ShelfItem &item = m_Shelf.Items[i];
        const wchar_t *name = PathFindFileNameW(item.Path);
        int wide = 0;
        box = MakeBox(row.Left, row.Top, row.Width(), height);
        if (ui.Click(20 + i, box))
            Later(DoOpen, i);
        if (ui.Hot == 20 + i)
            ui.Round(box, ui.S(3) * 1.0f, Colors.Hover);
        Box picture = MakeBox(box.Left, box.Top + ui.S(3), ui.S(46), height - ui.S(6));
        ui.Fill(picture, Colors.Deep);
        if (item.Picture.Data)
            ui.Image(item.Picture, Fit(picture, item.Picture.Width, item.Picture.Height));
        if (item.Seconds)
        {
            FormatTime(text, ARRAYSIZE(text), item.Seconds, false);
            wide = ui.Wide(text) + ui.S(8);
            ui.Label(box, text, Align::Right, true);
        }
        StringCchCopyNW(text, ARRAYSIZE(text), name, (size_t)(PathFindExtensionW(name) - name));
        ui.Label(MakeBox(picture.Right + ui.S(8), box.Top, box.Right - wide - picture.Right - ui.S(8), height), text);
    }
}

bool Chip::Open()
{
    RECT place = { 0, 0, 10, 10 };

    if (!Create(Str(IDS_APP), WS_POPUP, WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, place,
                FindWindowW(L"Shell_TrayWnd", NULL)))
        return false;
    SetHidden();
    Arrange();
    SetTimer(m_Window, 1, 200, NULL);
    ShowWindow(m_Window, SW_SHOWNOACTIVATE);
    return true;
}

void Chip::Arrange()
{
    int width = (int)(176 * Scale()), gap = (int)(4 * Scale()), height = (int)(40 * Scale());
    HWND bar = FindWindowW(L"Shell_TrayWnd", NULL), notify = bar ? FindWindowExW(bar, NULL, L"TrayNotifyWnd", NULL) : NULL;
    RECT area = TaskbarArea(), tray, now, work = WorkArea(NULL), place;

    place.right = work.right - 3 * gap;
    place.top = work.bottom - height - 3 * gap;
    if (area.right - area.left > area.bottom - area.top)
    {
        height = area.bottom - area.top - 2 * gap;
        place.right = area.right - (int)(260 * Scale());
        if (notify && GetWindowRect(notify, &tray) && tray.left > area.left)
            place.right = tray.left - 2 * gap;
        place.top = area.top + gap;
    }
    place.left = place.right - width;
    place.bottom = place.top + height;
    GetWindowRect(m_Window, &now);
    if (!EqualRect(&now, &place))
        SetWindowPos(m_Window, HWND_TOPMOST, place.left, place.top, width, height, SWP_NOACTIVATE);
}

bool Chip::Message(UINT message, WPARAM, LPARAM, LRESULT *result)
{
    *result = MA_NOACTIVATE;
    if (message == WM_TIMER)
    {
        Arrange();
        Refresh();
        return true;
    }
    return message == WM_MOUSEACTIVATE;
}

void Chip::Draw(UI &ui)
{
    bool paused = Program->Recorder.Now() == State::Paused;
    int seconds = Program->Recorder.Seconds(), size = Min(ui.S(32), m_Back.Height - ui.S(4));
    int y = (m_Back.Height - size) / 2, x = ui.S(66), step = (m_Back.Width - x - ui.S(4)) / 3;
    wchar_t text[32];

    ui.Fill(m_Back.Bounds(), Mix(Colors.Base, Colors.Red, 0.18f));
    ui.Frame(m_Back.Bounds(), 0, 1, Mix(Colors.Base, Colors.Red, 0.6f));
    if (!paused || (GetTickCount() / 500 & 1))
        ui.Circle(ui.S(16) * 1.0f, m_Back.Height / 2.0f, ui.S(6) * 1.0f, Rgb(240, 82, 66));
    FormatTime(text, ARRAYSIZE(text), seconds, false);
    ui.Label(MakeBox(ui.S(27), 0, ui.S(44), m_Back.Height), text, Align::Left, false, true);
    if (ui.Button(1, MakeBox(x, y, step, size), paused ? Icon::Play : Icon::Pause, NULL, Look::Plain, true,
                  Str(paused ? IDS_RESUME : IDS_PAUSE)))
        Program->Recorder.Pause(!paused);
    if (ui.Button(2, MakeBox(x + step, y, step, size), Icon::Stop, NULL, Look::Plain, true, Str(IDS_STOP)))
        Program->StopRecording();
    if (ui.Button(3, MakeBox(x + 2 * step, y, step, size), Icon::Pen, NULL, Program->PenDown() ? Look::Chosen : Look::Plain,
                  true, Str(IDS_PEN)))
        Program->TogglePen();
}

bool Ring::Open(const Target &target)
{
    RECT place = { 0, 0, 10, 10 };

    m_Target = target;
    SetRectEmpty(&m_Around);
    if (!Create(L"", WS_POPUP, WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_LAYERED,
                place, NULL))
        return false;
    SetLayeredWindowAttributes(m_Window, 0, 255, LWA_ALPHA);
    SetHidden();
    Arrange();
    if (target.From == Source::Window)
        SetTimer(m_Window, 1, 50, NULL);
    return true;
}

void Ring::Arrange()
{
    RECT area = m_Target.From == Source::Window ? FrameOf(m_Target.Window) : m_Target.Area;
    int thick = Max(2, (int)(3 * Scale()));
    HRGN whole, hole;

    if (!IsWindow(m_Target.Window) && m_Target.From == Source::Window)
        return;
    if (m_Target.From == Source::Window && (IsIconic(m_Target.Window) || !IsWindowVisible(m_Target.Window)))
    {
        ShowWindow(m_Window, SW_HIDE);
        return;
    }
    InflateRect(&area, thick, thick);
    if (!EqualRect(&area, &m_Around))
    {
        m_Around = area;
        whole = CreateRectRgn(0, 0, area.right - area.left, area.bottom - area.top);
        hole = CreateRectRgn(thick, thick, area.right - area.left - thick, area.bottom - area.top - thick);
        CombineRgn(whole, whole, hole, RGN_DIFF);
        DeleteObject(hole);
        SetWindowRgn(m_Window, whole, FALSE);
        SetWindowPos(m_Window, HWND_TOPMOST, area.left, area.top, area.right - area.left, area.bottom - area.top,
                     SWP_NOACTIVATE);
    }
    ShowWindow(m_Window, SW_SHOWNOACTIVATE);
}

bool Ring::Message(UINT message, WPARAM, LPARAM, LRESULT *result)
{
    *result = 0;
    if (message == WM_TIMER)
        Arrange();
    return message == WM_TIMER;
}

void Ring::Draw(UI &ui)
{
    ui.Fill(m_Back.Bounds(), Rgb(240, 82, 66));
}

static const Pixel Inks[] = { 0xFFF04438u, 0xFFFFC83Du, 0xFF4CC38Au, 0xFF6CB4EEu, 0xFFFFFFFFu };

bool Pen::Open(const RECT &area)
{
    m_Down = false;
    m_Color = 0;
    if (!m_Ink.Resize(area.right - area.left, area.bottom - area.top) ||
        !Create(Str(IDS_PEN), WS_POPUP, WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED, area, NULL))
        return false;
    m_Ink.Clear(0x01000000u);
    Present();
    ShowWindow(m_Window, SW_SHOWNOACTIVATE);
    return true;
}

void Pen::Present()
{
    BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    SIZE size = { m_Ink.Width, m_Ink.Height };
    POINT from = { 0, 0 };

    GdiFlush();
    UpdateLayeredWindow(m_Window, NULL, NULL, &size, m_Ink.Dc, &from, 0, &blend, ULW_ALPHA);
}

bool Pen::Message(UINT message, WPARAM wParam, LPARAM lParam, LRESULT *result)
{
    POINT at = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };

    *result = 0;
    switch (message)
    {
        case WM_MOUSEACTIVATE:
            *result = MA_NOACTIVATE;
            return true;

        case WM_SETCURSOR:
            SetCursor(LoadCursorW(NULL, IDC_CROSS));
            *result = TRUE;
            return true;

        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
            m_Down = true;
            m_Last = at;
            SetCapture(m_Window);
            return true;

        case WM_MOUSEMOVE:
            if (!m_Down)
                return true;
            m_Canvas.Begin(m_Ink);
            m_Canvas.Line((float)m_Last.x, (float)m_Last.y, (float)at.x, (float)at.y, 5 * Scale(), Inks[m_Color]);
            m_Canvas.End();
            m_Last = at;
            Present();
            return true;

        case WM_LBUTTONUP:
            m_Down = false;
            ReleaseCapture();
            return true;

        case WM_CAPTURECHANGED:
            m_Down = false;
            return true;

        case WM_MOUSEWHEEL:
            m_Color = (m_Color + (GET_WHEEL_DELTA_WPARAM(wParam) > 0 ? 1 : (int)ARRAYSIZE(Inks) - 1)) % (int)ARRAYSIZE(Inks);
            return true;

        case WM_RBUTTONDOWN:
            m_Ink.Clear(0x01000000u);
            Present();
            return true;

        case WM_PAINT:
            ValidateRect(m_Window, NULL);
            return true;
    }
    return false;
}

bool Countdown::Open(const RECT &area, int seconds)
{
    HDC screen = GetDC(NULL);
    int size = MulDiv(96, GetDeviceCaps(screen, LOGPIXELSX), 96);
    RECT place;
    DWORD round = DWMWCP_ROUND;

    ReleaseDC(NULL, screen);
    m_Left = seconds;
    place.left = (area.left + area.right - size) / 2;
    place.top = (area.top + area.bottom - size) / 2;
    place.right = place.left + size;
    place.bottom = place.top + size;
    if (!Create(Str(IDS_APP), WS_POPUP, WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, place, NULL))
        return false;
    DwmSetWindowAttribute(m_Window, DWMWA_WINDOW_CORNER_PREFERENCE, &round, sizeof(round));
    SetHidden();
    SetTimer(m_Window, 1, 1000, NULL);
    ShowWindow(m_Window, SW_SHOWNOACTIVATE);
    return true;
}

bool Countdown::Message(UINT message, WPARAM, LPARAM, LRESULT *result)
{
    *result = 0;
    if (message != WM_TIMER)
        return false;
    if (--m_Left > 0)
        Refresh();
    else
    {
        KillTimer(m_Window, 1);
        ShowWindow(m_Window, SW_HIDE);
        Program->Go();
    }
    return true;
}

void Countdown::Draw(UI &ui)
{
    wchar_t text[8];

    StringCchPrintfW(text, ARRAYSIZE(text), L"%d", m_Left);
    ui.Text(text, m_Back.Bounds(), 48 * ui.Scale, true, Align::Center, Colors.Text);
    if (ui.Click(1, m_Back.Bounds()))
        Program->Cancelled();
}

bool Picker::Open(Source from, bool video)
{
    Target screen;

    m_Source = from;
    m_Video = video;
    m_Dragging = m_Done = false;
    m_Screen = ScreenArea();
    m_Windows = ListWindows();
    screen.From = Source::Screen;
    screen.Area = m_Screen;
    screen.Window = NULL;
    if (!m_Frozen.Resize(m_Screen.right - m_Screen.left, m_Screen.bottom - m_Screen.top) || !Grab(screen, m_Frozen) ||
        !m_Dim.Resize(m_Frozen.Width, m_Frozen.Height))
        return false;
    for (size_t i = 0; i < (size_t)m_Dim.Width * (size_t)m_Dim.Height; i++)
    {
        m_Frozen.Data[i] |= 0xFF000000u;
        m_Dim.Data[i] = 0xFF000000u | (m_Frozen.Data[i] >> 1 & 0x7F7F7F);
    }
    if (!Create(Str(IDS_APP), WS_POPUP, WS_EX_TOPMOST | WS_EX_TOOLWINDOW, m_Screen, NULL))
        return false;
    SetHidden();
    ShowWindow(m_Window, SW_SHOW);
    SetForegroundWindow(m_Window);
    return true;
}

void Picker::Finish(const RECT &region, HWND window)
{
    if (m_Done)
        return;
    m_Done = true;
    m_Target.From = m_Source;
    m_Target.Window = window;
    m_Target.Area = region;
    Later(1);
}

void Picker::Act(int, int)
{
    ShowWindow(m_Window, SW_HIDE);
    Program->Picked(m_Target, &m_Frozen);
}

bool Picker::Message(UINT message, WPARAM wParam, LPARAM, LRESULT *result)
{
    *result = 0;
    switch (message)
    {
        case WM_SETCURSOR:
            SetCursor(LoadCursorW(NULL, m_Source == Source::Region ? IDC_CROSS : IDC_HAND));
            *result = TRUE;
            return true;

        case WM_RBUTTONUP:
            Program->Cancelled();
            return true;

        case WM_ACTIVATE:
            if (LOWORD(wParam) == WA_INACTIVE && !m_Done)
                Program->Cancelled();
            return true;

        case WM_KEYDOWN:
            if (wParam != VK_ESCAPE)
                return false;
            Program->Cancelled();
            return true;
    }
    return false;
}

void Picker::Draw(UI &ui)
{
    int x = ui.In.X, y = ui.In.Y;
    Box pick = { 0, 0, 0, 0 }, bar;
    const TopWindow *over = NULL;
    wchar_t text[64];

    CopyMemory(m_Back.Data, m_Dim.Data, (size_t)m_Dim.Width * (size_t)m_Dim.Height * sizeof(Pixel));
    bar = MakeBox((m_Back.Width - ui.S(312)) / 2, ui.S(16), ui.S(312), ui.S(40));
    if (!m_Dragging && x >= 0 && !bar.Holds(x, y))
    {
        for (size_t i = 0; i < m_Windows.size() && !over; i++)
        {
            RECT area = m_Windows[i].Area;
            OffsetRect(&area, -m_Screen.left, -m_Screen.top);
            if (x >= area.left && y >= area.top && x < area.right && y < area.bottom)
            {
                over = &m_Windows[i];
                pick = Intersect(MakeBox(area.left, area.top, area.right - area.left, area.bottom - area.top),
                                 m_Back.Bounds());
            }
        }
    }
    if (m_Source == Source::Region && m_Dragging)
    {
        pick.Left = Max(0, Min<int>(m_From.x, x));
        pick.Top = Max(0, Min<int>(m_From.y, y));
        pick.Right = Min(m_Back.Width, Max<int>(m_From.x, x));
        pick.Bottom = Min(m_Back.Height, Max<int>(m_From.y, y));
    }
    if (m_Source == Source::Screen)
        pick = m_Back.Bounds();
    if (!pick.Empty())
    {
        Area from = { (float)pick.Left, (float)pick.Top, (float)pick.Right, (float)pick.Bottom };
        Stretch(m_Back, pick, m_Back.Bounds(), m_Frozen, from);
        ui.Frame(pick, 0, ui.S(2) * 1.0f, Colors.Accent);
        StringCchPrintfW(text, ARRAYSIZE(text), L"%d x %d", pick.Width(), pick.Height());
        Box tag = MakeBox(pick.Left, pick.Top >= ui.S(30) ? pick.Top - ui.S(28) : pick.Top + ui.S(4), ui.Wide(text) + ui.S(16),
                          ui.S(24));
        ui.Round(tag, ui.S(4) * 1.0f, Colors.Base, 0.9f);
        ui.Label(tag, text, Align::Center);
    }
    if (m_Source == Source::Region && x >= 0 && !bar.Holds(x, y))
    {
        int size = ui.S(108), half = size / 12 / 2;
        Area from = { (float)(x - half), (float)(y - half), (float)(x + half + 1), (float)(y + half + 1) };
        Box lens = MakeBox(x + ui.S(20) + size > m_Back.Width ? x - ui.S(20) - size : x + ui.S(20),
                           y + ui.S(20) + size > m_Back.Height ? y - ui.S(20) - size : y + ui.S(20), size, size);
        ui.Fill(lens, Colors.Base);
        Stretch(m_Back, lens, m_Back.Bounds(), m_Frozen, from);
        ui.Fill(MakeBox(lens.Left + size / 2, lens.Top, 1, size), Colors.Accent);
        ui.Fill(MakeBox(lens.Left, lens.Top + size / 2, size, 1), Colors.Accent);
        ui.Frame(lens, 0, ui.S(2) * 1.0f, Colors.Accent);
    }
    ui.Round(bar, ui.S(6) * 1.0f, Colors.Base);
    ui.Frame(bar, ui.S(6) * 1.0f, 1, Colors.Line);
    if (DrawSource(ui, 1, Inset(bar, ui.S(6)), m_Source) && m_Source == Source::Screen)
    {
        Finish(m_Screen, NULL);
        return;
    }
    Box hint = MakeBox((m_Back.Width - ui.S(460)) / 2, bar.Bottom + ui.S(8), ui.S(460), ui.S(26));
    ui.Round(hint, ui.S(4) * 1.0f, Colors.Base, 0.85f);
    ui.Label(hint, Str(m_Source == Source::Region ? IDS_HINT_REGION : IDS_HINT_WINDOW), Align::Center);
    if (ui.Pressed(m_Back.Bounds()) && !bar.Holds(x, y))
    {
        m_Dragging = true;
        m_From.x = x;
        m_From.y = y;
        ui.Again = true;
        return;
    }
    if (!m_Dragging || !ui.In.Released)
        return;
    m_Dragging = false;
    if (m_Source == Source::Region && pick.Width() >= ui.S(16) && pick.Height() >= ui.S(16))
    {
        RECT region = { pick.Left, pick.Top, pick.Right, pick.Bottom };
        OffsetRect(&region, m_Screen.left, m_Screen.top);
        Finish(region, NULL);
        return;
    }
    for (size_t i = 0; i < m_Windows.size(); i++)
    {
        POINT point = { x + m_Screen.left, y + m_Screen.top };
        RECT area;
        if (!PtInRect(&m_Windows[i].Area, point))
            continue;
        IntersectRect(&area, &m_Windows[i].Area, &m_Screen);
        Finish(area, m_Windows[i].Handle);
        return;
    }
    ui.Again = true;
}

}
