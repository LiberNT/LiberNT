/*
 * PROJECT:     LiberNT Sudoku
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Playing, layout and painting
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "board.h"
#include "scene.h"

namespace Sudoku
{

struct Records
{
    static const int MaxDays = 64;

    uint32_t Best[(int)Level::Count];
    uint32_t Total[(int)Level::Count];
    uint32_t Timed[(int)Level::Count];
    uint32_t Solved[(int)Level::Count];
    uint32_t Days[MaxDays];
};

struct Settings
{
    bool Solid;
    bool Related;
    bool Mistakes;
    int Yaw, Pitch, Zoom;
    Level Last;
};

enum class Part
{
    None,
    Cell,
    Space,
    LevelName,
    Clock,
    Tool,
    Number,
    Flat,
    Solid,
    Day,
    Again
};

struct Control
{
    Part Id;
    int Index;

    bool operator==(const Control &other) const { return Id == other.Id && Index == other.Index; }
};

struct Palette
{
    Pixel Base, Cell, Near, Twin, Selected, Given, Own, Text, Faint, Hover, Line, Accent, OnAccent, Wrong;
    Pixel BlockGiven, BlockOwn;
};

class Game : private Decorator
{
public:
    static const int Tools = 5;

    explicit Game(Device *device);

    void SetTheme(Pixel base, Pixel accent);
    const Palette &Colors() const { return m_Colors; }
    void Resize(int width, int height, float scale);
    static void SizeFor(float cell, float scale, int *width, int *height);

    void Open(const char *saved, const Settings &settings, const Records &records);
    void Start(Level level);
    void StartDay(int day);
    bool Leave();
    bool Command(int command);
    bool Enabled(int command) const;
    bool Checked(int command) const;

    void Move(int across, int down);
    void Number(int number, bool note);
    void Rotate(float yaw, float pitch);
    void PointerDown(float x, float y, bool turn);
    void PointerMove(float x, float y);
    void PointerUp(float x, float y);
    void PointerCancel();
    void PointerLeave();
    void DoubleClick(float x, float y);
    void Wheel(float x, float y, float steps);
    bool Dragging() const { return m_Pressed; }
    Control HitTest(float x, float y) const;
    Box AreaOf(Part id, int index) const;

    void Clock(uint32_t milliseconds);
    bool Animate(uint32_t milliseconds);
    void Paint(const Surface &target, const Box &area);

    const Board &State() const { return m_Board; }
    const Settings &Options() const { return m_Settings; }
    const Records &Results() const { return m_Records; }
    int Selected() const { return m_Selected; }
    bool Paused() const { return m_Paused; }
    bool TakingNotes() const { return m_Notes; }
    bool Helped() const { return m_Helped; }
    uint32_t Time() const { return m_Time; }
    float Turned() const { return m_Turn; }
    uint32_t Version() const { return m_Version; }
    void Pause(bool paused);
    void Save(char *text) const { m_Board.Save(text, m_Time, m_Helped); }
    const wchar_t *Message() const { return m_Message; }
    static Level LevelOfDay(int day);
    static int WeekdayOf(int day) { return (day + 3) % 7; }

private:
    void Decorate(Painter *painter, const Scene &scene, int cell, float top);
    void Begin();
    void Changed();
    void Hint();
    void Select(int cell);
    void Say(int id);
    void Finish();
    void Ripple(int from);
    void SetView(bool solid);
    void Refresh();
    void RefreshBox(const Box &box);
    bool DaySolved(int day) const;
    View Eye() const;
    void Look();
    Pixel CellColor(int cell) const;
    Pixel InkOf(int cell) const;
    void FillBlocks(Block *blocks) const;
    void PaintFlat();
    void PaintPanel();
    void PaintTools();
    void PaintNumbers();
    void PaintLower();
    void PaintStatus();
    void PaintCard();
    void PaintNumber(const Scene &scene, int number, bool bold, float x, float y, float z, float size, Pixel color);
    void PaintNotes(const Scene &scene, int cell, float z);
    int Scaled(float value) const { return (int)(value * m_Scale + 0.5f); }
    Box CellBox(int cell) const;
    Box PadBox(int number) const;
    int StatLine() const;
    const plutovg_path_t *NumberPath(int number, bool bold);

    Device *m_Device;
    Painter m_Painter;
    Board m_Board;
    Settings m_Settings;
    Records m_Records;
    Palette m_Colors;
    Scene m_Scene;

    int m_Width, m_Height;
    float m_Scale, m_Unit;
    Box m_Area, m_Panel, m_Status;

    int m_Selected;
    int m_HintCell;
    bool m_Notes, m_Paused, m_Helped, m_Finished, m_NewBest;
    uint32_t m_Time;
    uint32_t m_Version;
    wchar_t m_Message[160];

    float m_Turn;
    float m_Heights[Cells];
    float m_Waves[Cells];

    Control m_Hover, m_Down;
    bool m_Pressed, m_Rotating;
    float m_DownX, m_DownY, m_LastX, m_LastY;
    float m_Yaw, m_Pitch, m_Zoom;

    plutovg_path_t *m_Numbers[2][10];

public:
    ~Game();

private:
    Game(const Game &);
    Game &operator=(const Game &);
};

void FormatCount(uint32_t number, wchar_t *out, int size);
void FormatTime(uint32_t milliseconds, wchar_t *out, int size);
void FormatText(const wchar_t *pattern, const wchar_t *first, const wchar_t *second, wchar_t *out, int size);

}
