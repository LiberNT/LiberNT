/*
 * PROJECT:     LiberNT Capture
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Looking at a capture and cutting it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "app.h"

#include <strsafe.h>
#include <windowsx.h>

namespace Capture
{

Viewer::Viewer() : m_Document(true), m_StepSize(1)
{
}

bool Viewer::Open(const wchar_t *path)
{
    wchar_t title[MAX_PATH + 32];
    const wchar_t *name = wcsrchr(path, L'\\');
    HDC screen = GetDC(NULL);
    float scale = GetDeviceCaps(screen, LOGPIXELSX) / 96.0f;
    RECT work = WorkArea(NULL), place;
    int width = Min<int>((int)(980 * scale), work.right - work.left), height = Min<int>((int)(748 * scale), work.bottom - work.top);

    ReleaseDC(NULL, screen);
    place.left = (work.left + work.right - width) / 2;
    place.top = (work.top + work.bottom - height) / 2;
    place.right = place.left + width;
    place.bottom = place.top + height;
    StringCchPrintfW(title, ARRAYSIZE(title), L"%s - %s", name ? name + 1 : path, Str(IDS_APP));
    if (!Create(title, WS_OVERLAPPEDWINDOW, 0, place, NULL))
        return false;
    if (!m_Document.Open(path, m_Window))
        return false;
    ShowWindow(m_Window, SW_SHOW);
    SetForegroundWindow(m_Window);
    return true;
}

bool Viewer::Message(UINT message, WPARAM, LPARAM lParam, LRESULT *result)
{
    *result = 0;
    switch (message)
    {
        case WM_PLAYER:
            m_Document.Played();
        case WM_THUMBS:
        case WM_TIMER:
            Refresh();
            return true;

        case WM_EXPORTED:
            m_Document.Exported();
            KillTimer(m_Window, 1);
            Refresh();
            return true;

        case WM_GETMINMAXINFO:
            ((MINMAXINFO *)lParam)->ptMinTrackSize.x = (LONG)(700 * Scale());
            ((MINMAXINFO *)lParam)->ptMinTrackSize.y = (LONG)(480 * Scale());
            return true;

        case WM_CLOSE:
            Program->Closed(this);
            return true;
    }
    return false;
}

enum { DoFolder = 1, DoStudio };

void Viewer::Act(int action, int)
{
    if (action == DoFolder)
        Program->OpenFolder();
    else
        Program->OpenFilm(m_Document.Film.Path, true);
}

void Viewer::Keys(UI &ui)
{
    Edit &edit = m_Document.Edit;
    int key = ui.In.Key, clip = m_Document.CurrentClip();
    bool film = !m_Document.Film.Picture;

    if (!key || (ui.ShowFocus && (key == VK_SPACE || key == VK_LEFT || key == VK_RIGHT)))
        return;
    if (ui.In.Control)
    {
        if (key == 'Z')
            edit.Undo();
        else if (key == 'Y')
            edit.Redo();
        else if (key == 'C')
            m_Document.Copy();
        else if (key == 'S' && m_Document.SaveBeside())
            SetTimer(m_Window, 1, 100, NULL);
        m_Document.Position = Min(m_Document.Position, m_Document.LengthFrames() - 1);
        ui.Again = true;
        return;
    }
    if (key == VK_DELETE && m_Stage.Selected >= 0)
        m_Stage.Delete(m_Document);
    else if (key == VK_ESCAPE)
        m_Stage.Reset();
    else if (film && !m_Stage.Typing(m_Document))
    {
        if (key == VK_SPACE)
            m_Document.Play();
        else if (key == VK_LEFT || key == VK_RIGHT)
            m_Document.Step((key == VK_LEFT ? -1 : 1) * (ui.In.Shift ? (int)m_Document.Film.Rate : 1));
        else if (key == VK_HOME)
            m_Document.Go(0);
        else if (key == VK_END)
            m_Document.Go(m_Document.LengthFrames() - 1);
        else if (key == 'C')
        {
            edit.Mark();
            edit.Split(m_Document.Position);
        }
        else if (key == VK_DELETE && edit.Now.Clips.size() > 1)
        {
            edit.Mark();
            edit.Now.Clips[(size_t)clip].Gap ? edit.Restore(clip) : edit.Remove(clip);
        }
        else if (key == 'M')
        {
            edit.Mark();
            edit.Now.Clips[(size_t)clip].Muted = !edit.Now.Clips[(size_t)clip].Muted;
            edit.Changed();
        }
    }
    ui.Again = true;
}

void Viewer::DrawSave(UI &ui, int right, const Box &row)
{
    int width = Max(ui.S(50), ui.ButtonWidth(Icon::None, Str(IDS_SAVE)));
    Box box = MakeBox(right - width, row.Top, width, row.Height());
    wchar_t text[64];

    if (m_Document.Exporter.Running())
    {
        width = ui.S(150);
        box = MakeBox(right - width, row.Top, width, row.Height());
        ui.Round(box, ui.S(4) * 1.0f, Colors.Field);
        ui.Fill(MakeBox(box.Left, box.Bottom - ui.S(3), (int)(width * m_Document.Exporter.Progress()), ui.S(3)), Colors.Accent);
        StringCchPrintfW(text, ARRAYSIZE(text), Str(IDS_SAVING), (int)(m_Document.Exporter.Progress() * 100));
        ui.Label(MakeBox(box.Left + ui.S(10), box.Top, width, box.Height()), text);
        if (ui.Button(40, MakeBox(box.Right - row.Height(), box.Top, row.Height(), box.Height()), Icon::Dismiss, NULL,
                      Look::Plain, true, Str(IDS_CANCEL)))
            m_Document.Exporter.Cancel();
        return;
    }
    if (ui.Button(41, box, Icon::None, Str(IDS_SAVE), Look::Primary) && m_Document.SaveBeside())
        SetTimer(m_Window, 1, 100, NULL);
    if (ui.Button(42, MakeBox(box.Left - ui.S(40), row.Top, ui.S(34), row.Height()), Icon::Copy, NULL, Look::Plain, true,
                  Str(IDS_COPY)))
        m_Document.Copy();
    if (DrawSaved(ui, m_Document, m_Back.Width / 2, row.Top - ui.S(10)))
        Later(DoFolder);
}

void Viewer::DrawFilm(UI &ui, const Box &all)
{
    Edit &edit = m_Document.Edit;
    int row = ui.S(34), pad = ui.S(8), length = m_Document.LengthFrames(), over = ui.S(36), strip = ui.S(68);
    int wave = ui.S(30), y = all.Bottom - wave - ui.S(4), x, width, clip;
    Box waves = MakeBox(all.Left + pad, y, all.Width() - 2 * pad, wave);
    Box fine = MakeBox(waves.Left, y - ui.S(24) - strip, waves.Width(), strip);
    Box whole = MakeBox(waves.Left, fine.Top - ui.S(18) - over, waves.Width(), over);
    Box line = MakeBox(all.Left + pad, whole.Top - ui.S(8) - row, whole.Width(), row), box, old = ui.Clip();
    Box stage = { all.Left, all.Top, all.Right, line.Top - ui.S(6) };
    wchar_t text[96];
    bool playing;

    m_Stage.Draw(ui, stage, m_Document);
    playing = m_Document.Player.Playing();
    if (ui.Button(1, MakeBox(line.Left, line.Top, row, row), playing ? Icon::Pause : Icon::Play, NULL, Look::Panel, true,
                  Str(playing ? IDS_PAUSE : IDS_PLAY)))
        m_Document.Play();
    if (ui.Button(2, MakeBox(line.Left + row + ui.S(4), line.Top, row, row), Icon::Back, NULL, Look::Plain, true,
                  Str(IDS_FRAME_BACK)))
        m_Document.Step(-1);
    if (ui.Button(3, MakeBox(line.Left + 2 * (row + ui.S(4)), line.Top, row, row), Icon::Forward, NULL, Look::Plain, true,
                  Str(IDS_FRAME_ON)))
        m_Document.Step(1);
    x = line.Left + 3 * (row + ui.S(4)) + ui.S(4);
    FormatTime(text, ARRAYSIZE(text), m_Document.Position / m_Document.Film.Rate, true);
    width = ui.TextWidth(text, 14 * ui.Scale, true);
    ui.Label(MakeBox(x, line.Top, width + ui.S(8), row), text, Align::Left, false, true, 14);
    StringCchPrintfW(text, ARRAYSIZE(text), Str(IDS_FRAME_NUMBER), m_Document.Source());
    ui.Label(MakeBox(x + width + ui.S(8), line.Top, ui.S(120), row), text, Align::Left, true);
    DrawSave(ui, line.Right, line);
    clip = m_Document.CurrentClip();
    x = line.Right - (m_Document.Exporter.Running() ? ui.S(158) : Max(ui.S(50), ui.ButtonWidth(Icon::None, Str(IDS_SAVE))) + ui.S(48));
    ui.Rule(MakeBox(x, line.Top + ui.S(6), 1, row - ui.S(12)));
    x -= ui.S(6) + row;
    if (ui.Button(4, MakeBox(x, line.Top, row, row), Icon::Edit, NULL, Look::Plain, true, Str(IDS_IN_STUDIO)))
    {
        Later(DoStudio);
        return;
    }
    const Clip &now = edit.Now.Clips[(size_t)clip];
    int names[3] = { now.Muted ? IDS_UNMUTE_PART : IDS_MUTE_PART, now.Gap ? IDS_RESTORE_PART : IDS_DELETE_PART, IDS_CUT_HERE };
    Icon icons[3] = { now.Muted ? Icon::Sound : Icon::Mute, now.Gap ? Icon::Restore : Icon::Delete, Icon::Cut };
    for (int i = 0; i < 3; i++)
    {
        width = ui.ButtonWidth(icons[i], Str(names[i]));
        x -= width + ui.S(6);
        if (!ui.Button(5 + i, MakeBox(x, line.Top, width, row), icons[i], Str(names[i]), i ? Look::Panel : Look::Plain,
                       i != 1 || edit.Now.Clips.size() > 1, i == 1 ? Str(IDS_DELETE_TIP) : NULL))
            continue;
        edit.Mark();
        if (i == 2)
            edit.Split(m_Document.Position);
        else if (i == 1)
            now.Gap ? edit.Restore(clip) : edit.Remove(clip);
        else
        {
            edit.Now.Clips[(size_t)clip].Muted = !edit.Now.Clips[(size_t)clip].Muted;
            edit.Changed();
        }
        break;
    }
    length = m_Document.LengthFrames();
    int count = Max(5, fine.Width() / Max(1, strip * m_Document.Film.Width / m_Document.Film.Height)), tile = fine.Width() / count;
    int first = m_Document.Position / m_StepSize - Min(4, count / 2);
    DrawStrip(ui, whole, m_Document, 0, length, Max(8, over * m_Document.Film.Width / m_Document.Film.Height));
    if (ui.Drag(100, whole))
        m_Document.Go((int)((double)(ui.In.X - whole.Left) * length / Max(1, whole.Width())));
    if (ui.In.Wheel && (ui.Over(fine) || ui.Over(whole)))
        m_StepSize = Clamp(ui.In.Wheel > 0 ? m_StepSize / 2 : m_StepSize * 2, 1, Max(1, length / count));
    ui.Limit(Intersect(fine, old));
    ui.Fill(fine, Colors.Deep);
    for (int i = 0; i <= count; i++)
    {
        int frame = (first + i) * m_StepSize;
        if (frame < 0 || frame >= length)
            continue;
        Place place = edit.At(frame);
        box = MakeBox(fine.Left + i * tile, fine.Top, tile - 1, strip);
        m_Document.Thumbs.Paint(ui, box, place.Source, true);
        if (edit.Now.Clips[(size_t)place.Clip].Gap)
            DrawHatch(ui, box);
        ui.Limit(old);
        StringCchPrintfW(text, ARRAYSIZE(text), L"%d", place.Source);
        ui.Label(MakeBox(box.Left, fine.Bottom, tile, ui.S(22)), text, Align::Left, place.Source != m_Document.Source(),
                 place.Source == m_Document.Source(), 12);
        ui.Limit(Intersect(fine, old));
    }
    ui.Limit(old);
    if (ui.Pressed(fine))
        m_Document.Go((first + (ui.In.X - fine.Left) / tile) * m_StepSize);
    int from = 0;
    for (size_t i = 0; i < edit.Now.Clips.size(); i++)
    {
        const Clip &one = edit.Now.Clips[i];
        int to = from + one.Length();
        box.Left = whole.Left + (int)((double)from * whole.Width() / length);
        box.Right = whole.Left + (int)((double)to * whole.Width() / length);
        box.Top = whole.Top;
        box.Bottom = whole.Bottom;
        Box wavePart = { box.Left, waves.Top, box.Right, waves.Bottom };
        ui.Fill(wavePart, one.Gap ? Mix(Colors.Base, Colors.Red, 0.3f) : Mix(Colors.Base, Colors.Accent, 0.12f));
        for (int t = 0; t < 2; t++)
        {
            if (m_Document.Film.Tracks[t].Count())
                DrawWave(ui, wavePart, m_Document.Film, t, one.Start / (double)edit.Rate(), one.End / (double)edit.Rate(),
                         one.Gap || one.Muted ? Colors.Faint : t ? Rgb(96, 205, 150) : Colors.Accent);
        }
        if (one.Gap)
        {
            DrawHatch(ui, box);
            ui.Frame(box, 0, 1, Colors.Red);
            StringCchPrintfW(text, ARRAYSIZE(text), Str(IDS_DELETED), one.Length() / (double)edit.Rate());
            if (ui.TextWidth(text, 13 * ui.Scale, true) + ui.S(8) < box.Width())
                ui.Label(box, text, Align::Center, false, true);
        }
        if (i)
            ui.Fill(MakeBox(box.Left - 1, whole.Top, Max(2, ui.S(2)), over), Rgb(255, 255, 255));
        from = to;
    }
    float left = whole.Left + (float)((double)first * m_StepSize * whole.Width() / length);
    float right = whole.Left + (float)((double)(first + count) * m_StepSize * whole.Width() / length);
    float middle = whole.Left + (float)((double)m_Document.Position * whole.Width() / length);
    left = Max(Min(left, middle - ui.S(16)), whole.Left - 2.0f);
    right = Min(Max(right, middle + ui.S(16)), whole.Right + 2.0f);
    ui.Line(left, (float)whole.Bottom, (float)fine.Left, (float)fine.Top, 1, Colors.Line);
    ui.Line(right, (float)whole.Bottom, (float)fine.Right, (float)fine.Top, 1, Colors.Line);
    Box frame = { (int)left, whole.Top - ui.S(2), (int)right, whole.Bottom + ui.S(2) };
    ui.Frame(frame, ui.S(3) * 1.0f, ui.S(2) * 1.0f, Rgb(255, 255, 255));
    ui.Fill(MakeBox((int)middle, waves.Top, Max(1, ui.S(1)), wave), Rgb(255, 255, 255));
    x = fine.Left + (m_Document.Position / m_StepSize - first) * tile;
    ui.Fill(MakeBox(x - ui.S(1), fine.Top - ui.S(4), ui.S(2), strip + ui.S(6)), Rgb(255, 255, 255));
    ui.Round(MakeBox(x - ui.S(6), fine.Top - ui.S(10), ui.S(12), ui.S(9)), ui.S(3) * 1.0f, Rgb(255, 255, 255));
    if (ui.Drag(101, waves))
        m_Document.Go((int)((double)(ui.In.X - waves.Left) * length / Max(1, waves.Width())));
}

void Viewer::DrawPhoto(UI &ui, const Box &all)
{
    static const struct { Tool What; Icon Picture; int Name; } tools[] =
    {
        { Tool::Select, Icon::Cursor, IDS_SELECT }, { Tool::Crop, Icon::Crop, IDS_CROP }, { Tool::Text, Icon::Text, IDS_ADD_TEXT },
        { Tool::Arrow, Icon::Arrow, IDS_ARROW }, { Tool::Blur, Icon::Blur, IDS_BLUR }
    };
    int row = ui.S(34), pad = ui.S(8), x = all.Left + pad;
    Box line = MakeBox(all.Left + pad, all.Bottom - row - pad, all.Width() - 2 * pad, row);
    Box stage = { all.Left, all.Top, all.Right, line.Top - ui.S(6) };
    Edit &edit = m_Document.Edit;

    m_Stage.Draw(ui, stage, m_Document);
    for (size_t i = 0; i < ARRAYSIZE(tools); i++)
    {
        int width = ui.ButtonWidth(tools[i].Picture, i ? Str(tools[i].Name) : NULL);
        if (ui.Button(20 + (int)i, MakeBox(x, line.Top, width, row), tools[i].Picture, i ? Str(tools[i].Name) : NULL,
                      m_Stage.Tool == tools[i].What ? Look::Chosen : Look::Plain, true, i ? NULL : Str(IDS_SELECT)))
        {
            m_Stage.Tool = tools[i].What;
            m_Stage.Selected = -1;
        }
        x += width + ui.S(4);
    }
    ui.Rule(MakeBox(x + ui.S(2), line.Top + ui.S(6), 1, row - ui.S(12)));
    x += ui.S(8);
    if (ui.Button(30, MakeBox(x, line.Top, row, row), Icon::Undo, NULL, Look::Plain, edit.CanUndo(), Str(IDS_UNDO)))
        edit.Undo();
    if (ui.Button(31, MakeBox(x + row + ui.S(4), line.Top, row, row), Icon::Redo, NULL, Look::Plain, edit.CanRedo(), Str(IDS_REDO)))
        edit.Redo();
    DrawSave(ui, line.Right, line);
}

void Viewer::Draw(UI &ui)
{
    if (!m_Document.IsOpen())
        return;
    Keys(ui);
    m_Document.Position = Clamp(m_Document.Position, 0, Max(0, m_Document.LengthFrames() - 1));
    m_Document.Thumbs.Begin();
    if (m_Document.Film.Picture)
        DrawPhoto(ui, m_Back.Bounds());
    else
        DrawFilm(ui, m_Back.Bounds());
    m_Document.Thumbs.End();
}

}
