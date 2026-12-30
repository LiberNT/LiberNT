/*
 * PROJECT:     LiberNT Sudoku
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Playing and input
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "game.h"
#include "resource.h"

#include <math.h>
#include <string.h>
#include <wchar.h>

namespace Sudoku
{

static const float NoWave = 1e9f, WaveTime = 420, WaveStep = 38, TurnTime = 420;

void FormatText(const wchar_t *pattern, const wchar_t *first, const wchar_t *second, wchar_t *out, int size)
{
    int at = 0;

    for (; *pattern && at < size - 1; pattern++)
    {
        const wchar_t *part = pattern[0] != '%' ? NULL : pattern[1] == '1' ? first : pattern[1] == '2' ? second : NULL;
        if (!part)
        {
            out[at++] = *pattern;
            continue;
        }
        while (*part && at < size - 1)
            out[at++] = *part++;
        pattern++;
    }
    out[at] = 0;
}

void FormatCount(uint32_t number, wchar_t *out, int size)
{
    wchar_t digits[12];
    int at = 11;

    digits[at] = 0;
    do
    {
        digits[--at] = (wchar_t)('0' + number % 10);
        number /= 10;
    } while (number);
    FormatText(digits + at, NULL, NULL, out, size);
}

void FormatTime(uint32_t milliseconds, wchar_t *out, int size)
{
    uint32_t seconds = milliseconds / 1000, parts[3] = { seconds / 3600, seconds / 60 % 60, seconds % 60 };
    wchar_t text[24];
    int at = 0;

    if (parts[0])
    {
        FormatCount(parts[0], text, 12);
        at = (int)wcslen(text);
        text[at++] = ':';
    }
    if (parts[0] || parts[1] >= 10)
        text[at++] = (wchar_t)('0' + parts[1] / 10);
    text[at++] = (wchar_t)('0' + parts[1] % 10);
    text[at++] = ':';
    text[at++] = (wchar_t)('0' + parts[2] / 10);
    text[at++] = (wchar_t)('0' + parts[2] % 10);
    text[at] = 0;
    FormatText(text, NULL, NULL, out, size);
}

Game::Game(Device *device) :
    m_Device(device), m_Painter(device), m_Width(0), m_Height(0), m_Scale(1), m_Unit(1), m_Selected(40),
    m_HintCell(-1), m_Notes(false), m_Paused(false), m_Helped(false), m_Finished(false), m_NewBest(false), m_Time(0),
    m_Version(0), m_Turn(0), m_Pressed(false), m_Rotating(false), m_DownX(0), m_DownY(0), m_LastX(0), m_LastY(0),
    m_Yaw(0), m_Pitch(0), m_Zoom(1)
{
    memset(&m_Settings, 0, sizeof(m_Settings));
    memset(&m_Records, 0, sizeof(m_Records));
    memset(&m_Area, 0, sizeof(m_Area));
    memset(&m_Panel, 0, sizeof(m_Panel));
    memset(&m_Status, 0, sizeof(m_Status));
    memset(m_Heights, 0, sizeof(m_Heights));
    memset(m_Numbers, 0, sizeof(m_Numbers));
    m_Hover.Id = m_Down.Id = Part::None;
    m_Hover.Index = m_Down.Index = 0;
    m_Message[0] = 0;
    for (int i = 0; i < Cells; i++)
        m_Waves[i] = NoWave;
    SetTheme(MakePixel(28, 32, 40), MakePixel(105, 179, 234));
}

Game::~Game()
{
    for (int i = 0; i < 20; i++)
    {
        if (m_Numbers[i / 10][i % 10])
            plutovg_path_destroy(m_Numbers[i / 10][i % 10]);
    }
}

void Game::Open(const char *saved, const Settings &settings, const Records &records)
{
    m_Settings = settings;
    m_Records = records;
    m_Yaw = Clamp((float)settings.Yaw, -80.0f, 80.0f);
    m_Pitch = Clamp((float)settings.Pitch, 28.0f, 80.0f);
    m_Zoom = Clamp(settings.Zoom / 100.0f, 0.7f, 1.8f);
    m_Turn = settings.Solid ? 1.0f : 0.0f;
    if (saved && m_Board.Load(saved, &m_Time, &m_Helped) && !m_Board.Solved())
        Begin();
    else
        Start(settings.Last);
}

void Game::Start(Level level)
{
    Puzzle puzzle;

    MakePuzzle(level, m_Device->Seed(), &puzzle);
    m_Board.Start(puzzle, level, 0);
    m_Settings.Last = level;
    m_Time = 0;
    m_Helped = false;
    Begin();
}

void Game::StartDay(int day)
{
    Puzzle puzzle;
    Level level = LevelOfDay(day);

    MakePuzzle(level, (uint64_t)day * 1000003, &puzzle);
    m_Board.Start(puzzle, level, day);
    m_Time = 0;
    m_Helped = false;
    Begin();
}

Level Game::LevelOfDay(int day)
{
    static const Level Levels[] = { Level::Easy, Level::Easy, Level::Medium, Level::Medium, Level::Hard, Level::Hard,
                                    Level::Expert };
    return Levels[WeekdayOf(day)];
}

void Game::Begin()
{
    m_Paused = m_Finished = m_NewBest = false;
    m_HintCell = -1;
    m_Message[0] = 0;
    m_Selected = 40;
    for (int i = 0; i < Cells; i++)
    {
        int cell = (40 + i) % Cells;
        m_Waves[i] = NoWave;
        if (!m_Board.Value(cell) && m_Board.Value(m_Selected))
            m_Selected = cell;
    }
    Changed();
}

void Game::Changed()
{
    m_Version++;
    if (m_Turn <= 0 || !m_Device->Animations())
    {
        for (int i = 0; i < Cells; i++)
            m_Heights[i] = (float)m_Board.Value(i);
    }
    else
        m_Device->Animate();
    Refresh();
}

bool Game::Leave()
{
    return m_Finished || !m_Board.Touched() || m_Device->Confirm();
}

void Game::Pause(bool paused)
{
    if (m_Finished || m_Paused == paused)
        return;
    m_Paused = paused;
    Refresh();
}

void Game::Say(int id)
{
    m_Device->Text(id, m_Message, (int)(sizeof(m_Message) / sizeof(m_Message[0])));
    RefreshBox(m_Status);
}

void Game::Select(int cell)
{
    if (cell < 0 || cell >= Cells || cell == m_Selected)
        return;
    m_Selected = cell;
    if (m_Message[0])
    {
        m_Message[0] = 0;
        RefreshBox(m_Status);
    }
    RefreshBox(m_Area);
    RefreshBox(m_Panel);
}

void Game::Move(int across, int down)
{
    if (m_Paused || m_Finished)
        return;
    Select((RowOf(m_Selected) + down + 9) % 9 * 9 + (ColumnOf(m_Selected) + across + 9) % 9);
}

void Game::Ripple(int from)
{
    if (!m_Device->Animations())
        return;
    for (int unit = 0; unit < 27; unit++)
    {
        bool full = unit == RowOf(from) || unit == 9 + ColumnOf(from) || unit == 18 + BlockOf(from) || m_Finished;
        for (int i = 0; full && i < 9; i++)
            full = m_Board.Value(UnitCell(unit, i)) == m_Board.Answer(UnitCell(unit, i));
        for (int i = 0; full && i < 9; i++)
        {
            int cell = UnitCell(unit, i);
            float across = (float)(ColumnOf(cell) - ColumnOf(from)), down = (float)(RowOf(cell) - RowOf(from));
            m_Waves[cell] = -WaveStep * sqrtf(across * across + down * down);
        }
    }
    m_Device->Animate();
}

void Game::Number(int number, bool note)
{
    int cell = m_Selected;
    bool done;

    if (m_Paused || m_Finished)
        return;
    if (note != m_Notes)
        done = m_Board.ToggleNote(cell, number);
    else
        done = m_Board.Place(cell, number);
    if (!done)
        return;
    m_Message[0] = 0;
    m_HintCell = -1;
    Changed();
    if (m_Board.Value(cell) != m_Board.Answer(cell))
        return;
    if (m_Board.Solved())
        Finish();
    Ripple(cell);
}

void Game::Finish()
{
    int level = (int)m_Board.Difficulty();

    m_Finished = true;
    m_Records.Solved[level]++;
    if (!m_Helped)
    {
        m_NewBest = !m_Records.Timed[level] || m_Time < m_Records.Best[level];
        if (m_NewBest)
            m_Records.Best[level] = m_Time;
        m_Records.Timed[level]++;
        m_Records.Total[level] += m_Time;
    }
    if (m_Board.Day() && !DaySolved(m_Board.Day()))
    {
        memmove(&m_Records.Days[1], &m_Records.Days[0], (Records::MaxDays - 1) * sizeof(m_Records.Days[0]));
        m_Records.Days[0] = (uint32_t)m_Board.Day();
    }
    Refresh();
}

bool Game::DaySolved(int day) const
{
    for (int i = 0; i < Records::MaxDays; i++)
    {
        if (m_Records.Days[i] == (uint32_t)day)
            return true;
    }
    return false;
}

void Game::Hint()
{
    static const int Texts[] = { IDS_HINT_NONE,   IDS_HINT_WRONG, IDS_HINT_BLOCK,  IDS_HINT_ROW,
                                 IDS_HINT_COLUMN, IDS_HINT_CELL,  IDS_HINT_DEDUCED };
    Step step = { Reason::None, -1, 0 };

    if (m_HintCell >= 0 && m_HintCell == m_Selected && !m_Board.Value(m_HintCell))
    {
        int cell = m_HintCell;
        bool notes = m_Notes;
        m_Helped = true;
        m_Notes = false;
        Number(m_Board.Answer(cell), false);
        m_Notes = notes;
        return;
    }
    for (int i = 0; i < Cells && step.Why == Reason::None; i++)
    {
        if (m_Board.Wrong(i))
        {
            step.Why = Reason::Wrong;
            step.Cell = i;
        }
    }
    if (step.Why == Reason::None)
        step = NextStep(m_Board.Values());
    if (step.Why == Reason::None)
    {
        step.Cell = m_Selected;
        for (int i = 0; m_Board.Value(step.Cell) && i < Cells; i++)
            step.Cell = i;
    }
    Select(step.Cell);
    m_HintCell = step.Why == Reason::Wrong ? -1 : step.Cell;
    Say(Texts[(int)step.Why]);
}

void Game::SetView(bool solid)
{
    if (m_Settings.Solid == solid)
        return;
    m_Settings.Solid = solid;
    m_Version++;
    for (int i = 0; i < Cells; i++)
        m_Heights[i] = (float)m_Board.Value(i);
    if (m_Device->Animations())
        m_Device->Animate();
    else
        m_Turn = solid ? 1.0f : 0.0f;
    Refresh();
}

bool Game::Enabled(int command) const
{
    switch (command)
    {
        case CMD_UNDO: return !m_Paused && !m_Finished && m_Board.CanUndo();
        case CMD_REDO: return !m_Paused && !m_Finished && m_Board.CanRedo();
        case CMD_ERASE:
            return !m_Paused && !m_Finished && !m_Board.Given(m_Selected) &&
                   (m_Board.Value(m_Selected) || m_Board.Notes(m_Selected));
        case CMD_HINT:
        case CMD_NOTES:
        case CMD_FILL_NOTES: return !m_Paused && !m_Finished;
        case CMD_PAUSE: return !m_Finished;
        case CMD_RESTART: return !m_Paused && !m_Finished && m_Board.Touched();
        case CMD_RESET_VIEW: return m_Settings.Solid;
    }
    return true;
}

bool Game::Checked(int command) const
{
    switch (command)
    {
        case CMD_NOTES: return m_Notes;
        case CMD_PAUSE: return m_Paused;
        case CMD_FLAT: return !m_Settings.Solid;
        case CMD_SOLID: return m_Settings.Solid;
        case CMD_RELATED: return m_Settings.Related;
        case CMD_MISTAKES: return m_Settings.Mistakes;
    }
    return false;
}

bool Game::Command(int command)
{
    if (!Enabled(command))
        return true;
    if (command >= CMD_NEW_FIRST && command < CMD_NEW_FIRST + (int)Level::Count)
    {
        if (Leave())
            Start((Level)(command - CMD_NEW_FIRST));
        return true;
    }
    switch (command)
    {
        case CMD_NEW:
            if (Leave())
                Start(m_Board.Difficulty());
            break;
        case CMD_DAILY:
            if (Leave())
                StartDay(m_Device->Today());
            break;
        case CMD_RESTART:
            m_Board.Restart();
            Changed();
            break;
        case CMD_PAUSE:
            Pause(!m_Paused);
            break;
        case CMD_UNDO:
        case CMD_REDO:
            if (command == CMD_UNDO)
                m_Board.Undo();
            else
                m_Board.Redo();
            m_HintCell = -1;
            Changed();
            break;
        case CMD_ERASE:
            m_Board.Erase(m_Selected);
            Changed();
            break;
        case CMD_NOTES:
            m_Notes = !m_Notes;
            Refresh();
            break;
        case CMD_FILL_NOTES:
            if (m_Board.FillNotes())
                Changed();
            break;
        case CMD_HINT:
            Hint();
            break;
        case CMD_FLAT:
        case CMD_SOLID:
            SetView(command == CMD_SOLID);
            break;
        case CMD_SWITCH_VIEW:
            SetView(!m_Settings.Solid);
            break;
        case CMD_RESET_VIEW:
            m_Settings.Yaw = -16;
            m_Settings.Pitch = 54;
            m_Settings.Zoom = 100;
            m_Yaw = -16;
            m_Pitch = 54;
            m_Zoom = 1;
            m_Version++;
            RefreshBox(m_Area);
            break;
        case CMD_RELATED:
            m_Settings.Related = !m_Settings.Related;
            m_Version++;
            RefreshBox(m_Area);
            break;
        case CMD_MISTAKES:
            m_Settings.Mistakes = !m_Settings.Mistakes;
            m_Version++;
            RefreshBox(m_Area);
            break;
        default:
            return false;
    }
    return true;
}

void Game::Rotate(float yaw, float pitch)
{
    if (!m_Settings.Solid)
        return;
    m_Yaw = Clamp(m_Yaw + yaw, -80.0f, 80.0f);
    m_Pitch = Clamp(m_Pitch + pitch, 28.0f, 80.0f);
    m_Settings.Yaw = (int)floorf(m_Yaw + 0.5f);
    m_Settings.Pitch = (int)floorf(m_Pitch + 0.5f);
    m_Version++;
    RefreshBox(m_Area);
}

void Game::Wheel(float x, float y, float steps)
{
    if (!m_Settings.Solid || !m_Area.Holds(x, y))
        return;
    m_Zoom = Clamp(m_Zoom * powf(1.1f, steps), 0.7f, 1.8f);
    m_Settings.Zoom = (int)(m_Zoom * 100 + 0.5f);
    m_Version++;
    RefreshBox(m_Area);
}

void Game::PointerDown(float x, float y, bool turn)
{
    Control control = HitTest(x, y);

    if (m_Paused && m_Area.Holds(x, y))
    {
        Pause(false);
        return;
    }
    if (turn && (!m_Settings.Solid || !m_Area.Holds(x, y)))
        return;
    m_Down = control;
    m_Pressed = true;
    m_Rotating = turn;
    m_DownX = m_LastX = x;
    m_DownY = m_LastY = y;
    if (turn)
        return;
    if (control.Id == Part::Cell && !m_Finished)
    {
        if (m_Turn <= 0)
            Select(control.Index);
    }
    else if (control.Id != Part::Cell && control.Id != Part::Space && control.Id != Part::None)
        RefreshBox(AreaOf(control.Id, control.Index));
}

void Game::PointerMove(float x, float y)
{
    Control control = HitTest(x, y);

    if (m_Pressed && m_Settings.Solid && (m_Down.Id == Part::Cell || m_Down.Id == Part::Space))
    {
        float slack = 5 * m_Scale;
        if (!m_Rotating && (fabsf(x - m_DownX) > slack || fabsf(y - m_DownY) > slack))
            m_Rotating = true;
        if (m_Rotating)
            Rotate((m_LastX - x) * 0.35f / m_Scale, (y - m_LastY) * 0.3f / m_Scale);
        m_LastX = x;
        m_LastY = y;
        return;
    }
    if (control == m_Hover)
        return;
    if (m_Hover.Id != Part::None)
        RefreshBox(AreaOf(m_Hover.Id, m_Hover.Index));
    if (m_Hover.Id == Part::Day || control.Id == Part::Day)
        RefreshBox(m_Status);
    m_Hover = control;
    if (control.Id != Part::None)
        RefreshBox(AreaOf(control.Id, control.Index));
}

void Game::PointerUp(float x, float y)
{
    static const int Commands[Tools] = { CMD_UNDO, CMD_REDO, CMD_ERASE, CMD_NOTES, CMD_HINT };
    Control control = HitTest(x, y), down = m_Down;
    bool clicked = m_Pressed && !m_Rotating;

    PointerCancel();
    if (!clicked || !(control == down))
        return;
    switch (control.Id)
    {
        case Part::LevelName:
            m_Device->LevelMenu(AreaOf(Part::LevelName, 0));
            break;
        case Part::Clock:
            Command(CMD_PAUSE);
            break;
        case Part::Tool:
            Command(Commands[control.Index]);
            break;
        case Part::Number:
            Number(control.Index, false);
            break;
        case Part::Flat:
        case Part::Solid:
            SetView(control.Id == Part::Solid);
            break;
        case Part::Day:
        {
            int today = m_Device->Today(), day = today - WeekdayOf(today) + control.Index;
            if (day <= today && (day != m_Board.Day() || m_Finished) && Leave())
                StartDay(day);
            break;
        }
        case Part::Cell:
            if (!m_Paused && !m_Finished)
                Select(control.Index);
            break;
        case Part::Again:
            Start(m_Board.Difficulty());
            break;
        default:
            break;
    }
}

void Game::PointerCancel()
{
    Control down = m_Down;

    m_Pressed = m_Rotating = false;
    m_Down.Id = Part::None;
    if (down.Id != Part::None && down.Id != Part::Cell && down.Id != Part::Space)
        RefreshBox(AreaOf(down.Id, down.Index));
}

void Game::PointerLeave()
{
    PointerMove(-1, -1);
}

void Game::DoubleClick(float x, float y)
{
    if (m_Settings.Solid && HitTest(x, y).Id == Part::Space)
        Command(CMD_RESET_VIEW);
}

void Game::Clock(uint32_t milliseconds)
{
    uint32_t before = m_Time / 1000;

    if (m_Paused || m_Finished || m_Time > 359999000)
        return;
    m_Time += milliseconds;
    if (m_Time / 1000 != before)
        RefreshBox(AreaOf(Part::Clock, 0));
}

bool Game::Animate(uint32_t milliseconds)
{
    float goal = m_Settings.Solid ? 1.0f : 0.0f, step = milliseconds / TurnTime;
    bool busy = false;

    if (!m_Device->Animations())
    {
        m_Turn = goal;
        for (int i = 0; i < Cells; i++)
        {
            m_Heights[i] = (float)m_Board.Value(i);
            m_Waves[i] = NoWave;
        }
        RefreshBox(m_Area);
        return false;
    }
    if (m_Turn != goal)
    {
        m_Turn = goal > m_Turn ? Min(goal, m_Turn + step) : Max(goal, m_Turn - step);
        busy = m_Turn != goal;
    }
    for (int i = 0; i < Cells; i++)
    {
        float height = (float)m_Board.Value(i);
        m_Heights[i] += (height - m_Heights[i]) * (1 - expf(milliseconds / -70.0f));
        if (m_Turn <= 0 || fabsf(m_Heights[i] - height) < 0.02f)
            m_Heights[i] = height;
        else
            busy = true;
        if (m_Waves[i] == NoWave)
            continue;
        m_Waves[i] += milliseconds;
        if (m_Waves[i] >= WaveTime)
            m_Waves[i] = NoWave;
        else
            busy = true;
    }
    RefreshBox(m_Area);
    return busy;
}

void Game::RefreshBox(const Box &box)
{
    Box all = MakeBox(0, 0, m_Width, m_Height), area = Intersect(box, all);

    if (!area.Empty())
        m_Device->Invalidate(area);
}

void Game::Refresh()
{
    RefreshBox(MakeBox(0, 0, m_Width, m_Height));
}

}
