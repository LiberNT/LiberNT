/*
 * PROJECT:     LiberNT Sudoku
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Layout and painting
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "game.h"
#include "resource.h"

#include <math.h>
#include <string.h>

namespace Sudoku
{

static const float Margin = 12, StatusLine = 20, PanelSide = 190, NumberSize = 30;

void Game::SetTheme(Pixel base, Pixel accent)
{
    Pixel white = MakePixel(255, 255, 255), black = MakePixel(0, 0, 0), tint = white;
    int most = Max(RedOf(base), Max(GreenOf(base), BlueOf(base)));

    if (most)
        tint = MakePixel(RedOf(base) * 255 / most, GreenOf(base) * 255 / most, BlueOf(base) * 255 / most);
    m_Colors.Base = base;
    m_Colors.Accent = accent;
    m_Colors.Cell = Mix(base, tint, 0.07f);
    m_Colors.Near = Mix(base, tint, 0.135f);
    m_Colors.Hover = Mix(base, tint, 0.15f);
    m_Colors.Line = Mix(base, tint, 0.17f);
    m_Colors.Twin = Mix(base, accent, 0.34f);
    m_Colors.Selected = Mix(base, accent, 0.58f);
    m_Colors.Given = white;
    m_Colors.Own = Mix(accent, white, 0.42f);
    m_Colors.Text = Mix(base, white, 0.9f);
    m_Colors.Faint = Mix(base, white, 0.6f);
    m_Colors.OnAccent = Mix(base, black, 0.4f);
    m_Colors.Wrong = MakePixel(255, 140, 130);
    m_Colors.BlockGiven = Mix(base, tint, 0.36f);
    m_Colors.BlockOwn = Mix(Mix(base, tint, 0.16f), accent, 0.2f);
    Refresh();
}

void Game::SizeFor(float cell, float scale, int *width, int *height)
{
    float side = BoardSide * cell / CellSide;

    *width = (int)ceilf(3 * Margin * scale + side + side * PanelSide / BoardSide);
    *height = (int)ceilf((2 * Margin + StatusLine) * scale + side);
}

void Game::Resize(int width, int height, float scale)
{
    float margin, side, panel, left, top;

    m_Width = width;
    m_Height = height;
    m_Scale = scale;
    margin = (float)Scaled(Margin);
    side = Max(90.0f, Min(height - 2 * margin - Scaled(StatusLine),
                          (width - 3 * margin) / (1 + PanelSide / BoardSide)));
    m_Unit = side / BoardSide;
    panel = Min(PanelSide * m_Unit, 250 * scale);
    left = floorf((width - side - margin - panel) / 2);
    top = floorf(margin + (height - 2 * margin - Scaled(StatusLine) - side) / 2);
    m_Area = MakeBox((int)left, (int)top, (int)side, (int)side);
    m_Panel = MakeBox(m_Area.Right + (int)margin, (int)top, (int)panel, (int)side);
    m_Status = MakeBox(m_Area.Left, m_Area.Bottom + (int)margin / 2, m_Panel.Right - m_Area.Left, Scaled(StatusLine));
    Refresh();
}

View Game::Eye() const
{
    View view = { m_Yaw, m_Pitch, m_Zoom, m_Turn * m_Turn * (3 - 2 * m_Turn) };
    return view;
}

void Game::Look()
{
    m_Scene.Look(Eye(), m_Area);
}

Box Game::CellBox(int cell) const
{
    float x = EdgeOf(ColumnOf(cell)) * m_Unit, y = EdgeOf(RowOf(cell)) * m_Unit, side = CellSide * m_Unit;
    Box box = { m_Area.Left + (int)(x + 0.5f), m_Area.Top + (int)(y + 0.5f), m_Area.Left + (int)(x + side + 0.5f),
                m_Area.Top + (int)(y + side + 0.5f) };
    return box;
}

Box Game::PadBox(int number) const
{
    float unit = m_Panel.Width() / PanelSide;
    int across = (number - 1) % 3, down = (number - 1) / 3;
    Box row = CellBox((3 + down) * 9);
    Box box = { m_Panel.Left + (int)(across * 64 * unit + 0.5f), row.Top,
                m_Panel.Left + (int)((across * 64 + 62) * unit + 0.5f), row.Bottom };
    return box;
}

int Game::StatLine() const
{
    return Min(Scaled(22), (m_Area.Bottom - CellBox(54).Top - Scaled(28 + 18 + 26 + 8)) / 3);
}

Box Game::AreaOf(Part id, int index) const
{
    int head = Scaled(30), half = m_Panel.Width() / 2;
    Box upper = { m_Panel.Left, m_Area.Top, m_Panel.Right, CellBox(18).Bottom };
    Box lower = { m_Panel.Left, CellBox(54).Top, m_Panel.Right, m_Area.Bottom };
    float row;

    switch (id)
    {
        case Part::Cell:
            return m_Settings.Solid || m_Turn > 0 ? m_Area : CellBox(index);
        case Part::Space:
            return m_Area;
        case Part::LevelName:
            return MakeBox(upper.Left, upper.Top, m_Panel.Width() - Scaled(64), head);
        case Part::Clock:
            return MakeBox(upper.Right - Scaled(64), upper.Top, Scaled(64), head);
        case Part::Tool:
        {
            int top = upper.Top + head + Scaled(6);
            row = (upper.Bottom - top) / (float)Tools;
            Box box = { upper.Left - Scaled(6), top + (int)(row * index + 0.5f), upper.Right + Scaled(6),
                        top + (int)(row * (index + 1) + 0.5f) };
            return box;
        }
        case Part::Number:
            return PadBox(index);
        case Part::Flat:
            return MakeBox(lower.Left, lower.Top, half, Scaled(28));
        case Part::Solid:
        {
            Box box = { lower.Left + half, lower.Top, lower.Right, lower.Top + Scaled(28) };
            return box;
        }
        case Part::Day:
        {
            float pitch = (m_Panel.Width() + Scaled(2)) / 7.0f;
            int line = StatLine(), gap = Max(Scaled(4), (lower.Height() - Scaled(28 + 18 + 26) - line * 3) / 2);
            int top = lower.Top + Scaled(28) + gap + Scaled(18);
            Box box = { lower.Left + (int)(pitch * index + 0.5f), top,
                        lower.Left + (int)(pitch * (index + 1) + 0.5f) - Scaled(2), top + Scaled(26) };
            return box;
        }
        case Part::Again:
        {
            int width = Min(Scaled(360), m_Area.Width() - Scaled(16)), height = Scaled(72);
            Box card = MakeBox((m_Area.Left + m_Area.Right - width) / 2, (m_Area.Top + m_Area.Bottom - height) / 2,
                               width, height);
            if (index)
                return card;
            return MakeBox(card.Right - Scaled(112), card.Top + Scaled(20), Scaled(98), Scaled(32));
        }
        default:
            return MakeBox(0, 0, 0, 0);
    }
}

Control Game::HitTest(float x, float y) const
{
    static const struct
    {
        Part Id;
        int First, Last;
    } Parts[] = { { Part::LevelName, 0, 0 }, { Part::Clock, 0, 0 }, { Part::Tool, 0, Tools - 1 },
                  { Part::Number, 1, 9 },    { Part::Flat, 0, 0 },  { Part::Solid, 0, 0 },
                  { Part::Day, 0, 6 } };
    Control control = { Part::None, 0 };

    if (m_Finished && AreaOf(Part::Again, 1).Holds(x, y))
    {
        control.Id = AreaOf(Part::Again, 0).Holds(x, y) ? Part::Again : Part::None;
        return control;
    }
    for (size_t i = 0; i < sizeof(Parts) / sizeof(Parts[0]); i++)
    {
        for (int k = Parts[i].First; k <= Parts[i].Last; k++)
        {
            if (!AreaOf(Parts[i].Id, k).Holds(x, y))
                continue;
            control.Id = Parts[i].Id;
            control.Index = k;
            return control;
        }
    }
    if (!m_Area.Holds(x, y))
        return control;
    if (m_Turn > 0)
    {
        Scene scene;
        Block blocks[Cells];
        scene.Look(Eye(), m_Area);
        FillBlocks(blocks);
        control.Index = scene.CellAt(blocks, x, y);
        control.Id = control.Index < 0 ? Part::Space : Part::Cell;
        control.Index = Max(0, control.Index);
        return control;
    }
    for (int i = 0; i < Cells; i++)
    {
        if (!CellBox(i).Holds(x, y))
            continue;
        control.Id = Part::Cell;
        control.Index = i;
    }
    return control;
}

Pixel Game::CellColor(int cell) const
{
    Pixel white = MakePixel(255, 255, 255), color = m_Colors.Cell;
    int value = m_Board.Value(cell);
    bool wrong = !m_Board.Given(cell) && (m_Board.Clashes(cell) || (m_Settings.Mistakes && m_Board.Wrong(cell)));

    if (value)
        color = Mix(color, m_Board.Given(cell) ? m_Colors.BlockGiven : m_Colors.BlockOwn, m_Turn);
    if (m_Paused)
        return m_Colors.Cell;
    if (!m_Finished)
    {
        if (cell == m_Selected)
            color = m_Colors.Selected;
        else if (value && value == m_Board.Value(m_Selected))
            color = Mix(m_Colors.Twin, white, 0.12f * m_Turn);
        else if (wrong)
            color = Mix(m_Colors.Base, m_Colors.Wrong, 0.3f);
        else if (m_Settings.Related && SeesEachOther(cell, m_Selected))
            color = m_Turn > 0 && value ? Mix(color, white, 0.07f) : m_Colors.Near;
    }
    if (m_Waves[cell] >= 0 && m_Waves[cell] <= 420)
        color = Mix(color, m_Colors.Accent, 0.8f * sinf(m_Waves[cell] / 420 * 3.14159265f));
    return color;
}

Pixel Game::InkOf(int cell) const
{
    if (m_Board.Given(cell))
        return m_Colors.Given;
    if (m_Board.Clashes(cell) || (m_Settings.Mistakes && m_Board.Wrong(cell)))
        return m_Colors.Wrong;
    return Mix(m_Colors.Own, m_Colors.Given, cell == m_Selected ? 1 : m_Turn * 0.35f);
}

void Game::FillBlocks(Block *blocks) const
{
    for (int i = 0; i < Cells; i++)
    {
        bool wave = m_Waves[i] >= 0 && m_Waves[i] <= 420;
        blocks[i].Height = m_Paused ? 0 : m_Heights[i];
        blocks[i].Lift = wave ? 16 * sinf(m_Waves[i] / 420 * 3.14159265f) : 0;
        blocks[i].Top = CellColor(i);
    }
}

const plutovg_path_t *Game::NumberPath(int number, bool bold)
{
    plutovg_path_t *&path = m_Numbers[bold][number];
    plutovg_font_face_t *face = path ? NULL : m_Device->NumberFace(bold);
    plutovg_rect_t zero;
    float advance;

    if (!face)
        return path;
    path = plutovg_path_create();
    plutovg_font_face_get_glyph_metrics(face, 100, '0', NULL, NULL, &zero);
    plutovg_font_face_get_glyph_metrics(face, 100, (plutovg_codepoint_t)('0' + number), &advance, NULL, NULL);
    plutovg_font_face_get_glyph_path(face, 100, -advance / 2, -(zero.y + zero.h / 2),
                                     (plutovg_codepoint_t)('0' + number), path);
    return path;
}

struct Tracer
{
    const Scene *Space;
    float X, Y, Z, Scale;
    plutovg_path_t *Path;

    plutovg_point_t Map(const plutovg_point_t &point) const
    {
        plutovg_point_t at = { X + point.x * Scale, Y + point.y * Scale };
        return Space ? Space->Project(at.x, at.y, Z) : at;
    }

    static void Add(void *closure, plutovg_path_command_t command, const plutovg_point_t *points, int)
    {
        const Tracer *self = (const Tracer *)closure;
        plutovg_point_t a, b, c;

        switch (command)
        {
            case PLUTOVG_PATH_COMMAND_MOVE_TO:
                a = self->Map(points[0]);
                plutovg_path_move_to(self->Path, a.x, a.y);
                break;
            case PLUTOVG_PATH_COMMAND_LINE_TO:
                a = self->Map(points[0]);
                plutovg_path_line_to(self->Path, a.x, a.y);
                break;
            case PLUTOVG_PATH_COMMAND_CUBIC_TO:
                a = self->Map(points[0]);
                b = self->Map(points[1]);
                c = self->Map(points[2]);
                plutovg_path_cubic_to(self->Path, a.x, a.y, b.x, b.y, c.x, c.y);
                break;
            case PLUTOVG_PATH_COMMAND_CLOSE:
                plutovg_path_close(self->Path);
                break;
        }
    }
};

static void Trace(Painter *painter, const plutovg_path_t *source, const Scene *scene, float x, float y, float z,
                  float size, Pixel color)
{
    Tracer tracer = { scene, x, y, z, size / 100, plutovg_path_create() };

    plutovg_path_traverse(source, Tracer::Add, &tracer);
    painter->Path(tracer.Path, color);
    plutovg_path_destroy(tracer.Path);
}

void Game::PaintNumber(const Scene &scene, int number, bool bold, float x, float y, float z, float size, Pixel color)
{
    const plutovg_path_t *path = NumberPath(number, bold);
    plutovg_point_t at;
    Face face = { size * m_Unit, bold };
    wchar_t text[2] = { (wchar_t)('0' + number), 0 };
    int reach;

    if (path)
    {
        Trace(&m_Painter, path, &scene, x, y, z, size, color);
        return;
    }
    at = scene.Project(x, y, z);
    reach = (int)(size * m_Unit);
    m_Painter.Text(text, MakeBox((int)at.x - reach, (int)at.y - reach, reach * 2, reach * 2), face, Align::Center,
                   color);
}

void Game::PaintNotes(const Scene &scene, int cell, float z)
{
    float x = EdgeOf(ColumnOf(cell)), y = EdgeOf(RowOf(cell));
    int chosen = m_Board.Value(m_Selected);

    for (int n = 1; n <= 9; n++)
    {
        if (m_Board.Notes(cell) & (1 << n))
            PaintNumber(scene, n, n == chosen, x + 13 + (n - 1) % 3 * 18, y + 13 + (n - 1) / 3 * 18, z, 15,
                        n == chosen ? m_Colors.Own : cell == m_Selected ? m_Colors.Text :
                        Mix(m_Colors.Base, m_Colors.Given, 0.68f));
    }
}

void Game::Decorate(Painter *, const Scene &scene, int cell, float top)
{
    int value = m_Board.Value(cell);

    if (m_Paused)
        return;
    if (value)
        PaintNumber(scene, value, m_Board.Given(cell), EdgeOf(ColumnOf(cell)) + CellSide / 2,
                    EdgeOf(RowOf(cell)) + CellSide / 2, top, NumberSize + 7 * m_Turn, InkOf(cell));
    else if (m_Board.Notes(cell))
        PaintNotes(scene, cell, top);
}

void Game::PaintFlat()
{
    for (int i = 0; i < Cells; i++)
    {
        Box box = CellBox(i);
        if (Intersect(box, m_Painter.Clip()).Empty())
            continue;
        m_Painter.Round(box, 3 * m_Unit, CellColor(i));
        Decorate(&m_Painter, m_Scene, i, 0);
    }
}

void Game::PaintTools()
{
    static const Icon Icons[Tools] = { Icon::Undo, Icon::Redo, Icon::Erase, Icon::Notes, Icon::Hint };
    static const int Commands[Tools] = { CMD_UNDO, CMD_REDO, CMD_ERASE, CMD_NOTES, CMD_HINT };
    Face label = { 13 * m_Scale, false }, key = { 12 * m_Scale, false };
    wchar_t text[64];

    for (int i = 0; i < Tools; i++)
    {
        Box box = AreaOf(Part::Tool, i), mark = box, words = box, keys = box;
        bool enabled = Enabled(Commands[i]), on = Commands[i] == CMD_NOTES && m_Notes;
        bool hover = enabled && m_Hover.Id == Part::Tool && m_Hover.Index == i;
        Pixel ink = enabled ? m_Colors.Text : Mix(m_Colors.Base, m_Colors.Text, 0.42f);

        if (on || hover)
            m_Painter.Round(box, 3 * m_Scale, on ? m_Colors.Twin : m_Colors.Hover);
        mark.Left += Scaled(6);
        mark.Right = mark.Left + Scaled(20);
        m_Painter.Glyph(Icons[i], mark, Min(18 * m_Scale, box.Height() - 4.0f), ink);
        words.Left = mark.Right + Scaled(8);
        keys.Right -= Scaled(6);
        m_Device->Text(IDS_TOOL_FIRST + i, text, 64);
        m_Painter.Text(text, words, label, Align::Left, ink);
        m_Device->Text(IDS_KEY_FIRST + i, text, 64);
        m_Painter.Text(text, keys, key, Align::Right, enabled ? m_Colors.Faint :
                       Mix(m_Colors.Base, m_Colors.Faint, 0.5f));
    }
}

void Game::PaintNumbers()
{
    int chosen = m_Board.Value(m_Selected);
    Face small = { 11 * m_Scale, false };

    for (int n = 1; n <= 9; n++)
    {
        Box box = PadBox(n), count = box;
        int left = m_Board.Left(n);
        bool hover = left && m_Hover.Id == Part::Number && m_Hover.Index == n;
        bool down = left && m_Pressed && m_Down.Id == Part::Number && m_Down.Index == n;
        Pixel back = down ? m_Colors.Selected : n == chosen && !m_Paused ? m_Colors.Twin :
                     hover ? m_Colors.Hover : m_Colors.Cell;
        Pixel ink = !left ? Mix(m_Colors.Base, m_Colors.Text, 0.3f) : m_Notes ? m_Colors.Own : m_Colors.Given;
        const plutovg_path_t *path = NumberPath(n, false);
        wchar_t text[2] = { (wchar_t)('0' + n), 0 };
        float size = (m_Notes ? 22 : 28) * m_Unit;

        m_Painter.Round(box, 3 * m_Unit, back);
        if (path)
            Trace(&m_Painter, path, NULL, (box.Left + box.Right) / 2.0f, (box.Top + box.Bottom) / 2.0f, 0, size, ink);
        else
        {
            Face face = { size, false };
            m_Painter.Text(text, box, face, Align::Center, ink);
        }
        if (!left)
            continue;
        count.Right -= Scaled(5);
        count.Top = count.Bottom - Scaled(17);
        text[0] = (wchar_t)('0' + left);
        m_Painter.Text(text, count, small, Align::Right, m_Colors.Faint);
    }
}

void Game::PaintLower()
{
    static const int Labels[] = { IDS_BEST, IDS_AVERAGE, IDS_SOLVED };
    Face plain = { 13 * m_Scale, false }, bold = { 13 * m_Scale, true }, small = { 12 * m_Scale, false };
    Box flat = AreaOf(Part::Flat, 0), solid = AreaOf(Part::Solid, 0), day = AreaOf(Part::Day, 0);
    Box both = { flat.Left, flat.Top, solid.Right, solid.Bottom }, title = m_Panel;
    int today = m_Device->Today(), monday = today - WeekdayOf(today), level = (int)m_Board.Difficulty();
    int line = StatLine();
    wchar_t text[64];

    m_Painter.Round(both, 3 * m_Scale, m_Colors.Cell);
    for (int i = 0; i < 2; i++)
    {
        Part part = i ? Part::Solid : Part::Flat;
        bool on = m_Settings.Solid == (i == 1);
        if (on || m_Hover.Id == part)
            m_Painter.Round(i ? solid : flat, 3 * m_Scale, on ? m_Colors.Twin : m_Colors.Hover);
        m_Device->Text(i ? IDS_SOLID : IDS_FLAT, text, 64);
        m_Painter.Text(text, i ? solid : flat, on ? bold : plain, Align::Center, on ? m_Colors.Given : m_Colors.Text);
    }

    title.Bottom = day.Top - Scaled(2);
    title.Top = title.Bottom - Scaled(18);
    m_Device->Text(IDS_DAILY_TITLE, text, 64);
    m_Painter.Text(text, title, small, Align::Left, m_Colors.Faint);
    for (int i = 0; i < 7; i++)
    {
        Box box = AreaOf(Part::Day, i);
        bool done = DaySolved(monday + i), open = monday + i <= today, playing = m_Board.Day() == monday + i;
        bool hover = open && m_Hover.Id == Part::Day && m_Hover.Index == i;
        m_Painter.Round(box, 3 * m_Scale, done ? m_Colors.Accent : hover ? m_Colors.Line : m_Colors.Cell);
        if (playing || (monday + i == today && !done))
            m_Painter.Frame(box, 3 * m_Scale, Max(1.0f, m_Scale), playing ? m_Colors.Given : m_Colors.Faint);
        m_Device->Text(IDS_DAY_FIRST + i, text, 64);
        text[1] = 0;
        m_Painter.Text(text, box, small, Align::Center, done ? m_Colors.OnAccent : open ? m_Colors.Text :
                       Mix(m_Colors.Base, m_Colors.Text, 0.4f));
    }

    for (int i = 0; i < 3; i++)
    {
        Box row = { m_Panel.Left, m_Area.Bottom - line * (3 - i), m_Panel.Right, m_Area.Bottom - line * (2 - i) };
        uint32_t timed = m_Records.Timed[level];
        m_Device->Text(Labels[i], text, 64);
        m_Painter.Text(text, row, plain, Align::Left, m_Colors.Faint);
        if (i == 2)
            FormatCount(m_Records.Solved[level], text, 64);
        else if (timed)
            FormatTime(i ? m_Records.Total[level] / timed : m_Records.Best[level], text, 64);
        else
            FormatText(L"\x2013", NULL, NULL, text, 64);
        m_Painter.Text(text, row, plain, Align::Right, m_Colors.Text);
    }
}

void Game::PaintPanel()
{
    Box name = AreaOf(Part::LevelName, 0), clock = AreaOf(Part::Clock, 0), bar = m_Panel, arrow = name;
    Face bold = { 15 * m_Scale, true }, plain = { 15 * m_Scale, false };
    wchar_t text[64], level[32];

    m_Device->Text(IDS_LEVEL_FIRST + (int)m_Board.Difficulty(), level, 32);
    if (m_Board.Day())
    {
        wchar_t pattern[32];
        m_Device->Text(IDS_DAILY, pattern, 32);
        FormatText(pattern, level, NULL, text, 64);
    }
    else
        FormatText(L"%1", level, NULL, text, 64);
    m_Painter.Text(text, name, bold, Align::Left, m_Hover.Id == Part::LevelName ? m_Colors.Accent : m_Colors.Text);
    arrow.Left += m_Device->TextWidth(text, bold) + Scaled(4);
    arrow.Right = arrow.Left + Scaled(12);
    m_Painter.Glyph(Icon::Down, arrow, 12 * m_Scale, m_Colors.Faint);
    FormatTime(m_Time, text, 64);
    m_Painter.Text(text, clock, plain, Align::Right, m_Hover.Id == Part::Clock ? m_Colors.Accent : m_Colors.Text);

    bar.Top = name.Bottom;
    bar.Bottom = bar.Top + Max(2, Scaled(2));
    m_Painter.Fill(bar, m_Colors.Line);
    bar.Right = bar.Left + bar.Width() * m_Board.Filled() / Cells;
    m_Painter.Fill(bar, m_Colors.Accent);
    PaintTools();
    PaintNumbers();
    PaintLower();
}

void Game::PaintStatus()
{
    Face plain = { 12 * m_Scale, false };
    wchar_t text[160], pattern[64], first[32], second[32];

    if (m_Hover.Id == Part::Day)
    {
        int today = m_Device->Today(), day = today - WeekdayOf(today) + m_Hover.Index;
        m_Device->Text(IDS_DAY_FIRST + m_Hover.Index, first, 32);
        m_Device->Text(IDS_LEVEL_FIRST + (int)LevelOfDay(day), second, 32);
        m_Device->Text(DaySolved(day) ? IDS_DAY_SOLVED : IDS_DAY_OPEN, pattern, 64);
        FormatText(pattern, first, second, text, 160);
        m_Painter.Text(text, m_Status, plain, Align::Left, m_Colors.Text);
    }
    else if (m_Message[0])
        m_Painter.Text(m_Message, m_Status, plain, Align::Left, m_Colors.Text);
    else
    {
        FormatCount((uint32_t)m_Board.Filled(), first, 32);
        m_Device->Text(IDS_FILLED, pattern, 64);
        FormatText(pattern, first, NULL, text, 160);
        m_Painter.Text(text, m_Status, plain, Align::Left, m_Colors.Faint);
    }
}

void Game::PaintCard()
{
    Face title = { 17 * m_Scale, true }, plain = { 13 * m_Scale, false };
    Box card = AreaOf(Part::Again, 1), button = AreaOf(Part::Again, 0), line = card;
    wchar_t text[96], pattern[64], value[32], best[32];

    line.Left += Scaled(14);
    if (m_Paused)
    {
        m_Painter.Round(card, 4 * m_Scale, m_Colors.Base);
        m_Painter.Frame(card, 4 * m_Scale, Max(1.0f, m_Scale), m_Colors.Line);
        line.Top += Scaled(13);
        line.Bottom = line.Top + Scaled(24);
        m_Device->Text(IDS_PAUSED, text, 96);
        m_Painter.Text(text, line, title, Align::Left, m_Colors.Text);
        line.Top = line.Bottom;
        line.Bottom = line.Top + Scaled(20);
        m_Device->Text(IDS_CONTINUE, text, 96);
        m_Painter.Text(text, line, plain, Align::Left, m_Colors.Faint);
        return;
    }
    m_Painter.Round(card, 4 * m_Scale, m_Colors.Base);
    m_Painter.Frame(card, 4 * m_Scale, Max(1.0f, m_Scale), m_Colors.Accent);
    line.Right = button.Left - Scaled(8);
    line.Top += Scaled(13);
    line.Bottom = line.Top + Scaled(24);
    m_Device->Text(IDS_DONE, pattern, 64);
    FormatTime(m_Time, value, 32);
    FormatText(pattern, value, NULL, text, 96);
    m_Painter.Text(text, line, title, Align::Left, m_Colors.Text);
    line.Top = line.Bottom;
    line.Bottom = line.Top + Scaled(20);
    m_Device->Text(m_Helped ? IDS_DONE_HELPED : m_NewBest ? IDS_DONE_BEST : IDS_DONE_PLAIN, pattern, 64);
    m_Device->Text(IDS_LEVEL_FIRST + (int)m_Board.Difficulty(), value, 32);
    FormatTime(m_Records.Best[(int)m_Board.Difficulty()], best, 32);
    FormatText(pattern, value, best, text, 96);
    m_Painter.Text(text, line, plain, Align::Left, m_Colors.Faint);
    m_Painter.Round(button, 3 * m_Scale, m_Hover.Id == Part::Again ? Mix(m_Colors.Accent, m_Colors.Given, 0.2f) :
                    m_Colors.Accent);
    m_Device->Text(IDS_NEW_GAME, text, 96);
    m_Painter.Text(text, button, plain, Align::Center, m_Colors.OnAccent);
}

void Game::Paint(const Surface &target, const Box &area)
{
    m_Painter.Begin(target, area);
    m_Painter.Fill(area, m_Colors.Base);
    if (!Intersect(area, m_Area).Empty())
    {
        Look();
        m_Painter.Limit(m_Area);
        if (m_Turn > 0)
        {
            Block blocks[Cells];
            FillBlocks(blocks);
            m_Scene.Paint(&m_Painter, blocks, Mix(m_Colors.Base, MakePixel(0, 0, 0), 0.28f), m_Colors.Base, this);
        }
        else
            PaintFlat();
        if (m_Paused || m_Finished)
            PaintCard();
        m_Painter.Unlimit();
    }
    if (!Intersect(area, m_Panel).Empty())
        PaintPanel();
    if (!Intersect(area, m_Status).Empty())
        PaintStatus();
    m_Painter.End();
}

}
