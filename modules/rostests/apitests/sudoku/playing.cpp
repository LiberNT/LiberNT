/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test the layout, the tools and a whole game of Sudoku
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "game.h"
#include "resource.h"
#include <apitest.h>
#include <math.h>
#include <string.h>
#include <wchar.h>

using namespace Sudoku;

static const int MaxPixels = 1400 * 1000;
static Pixel Screen[MaxPixels], Fresh[MaxPixels];

class FakeDevice : public Device
{
public:
    FakeDevice() : Moving(false), Accept(true), Day(20815), Number(1), Asked(0), Menus(0), Ticks(0), Digits(0),
                   DigitSize(0), Count(0) {}

    int TextWidth(const wchar_t *text, const Face &face) { return (int)(wcslen(text) * face.Size / 2); }
    void PaintText(const Surface &target, const Box &box, const Box &clip, const wchar_t *text, const Face &face,
                   Align align, Pixel color)
    {
        int width = TextWidth(text, face), left = align == Align::Left ? box.Left : align == Align::Right ?
                    box.Right - width : (box.Left + box.Right - width) / 2;
        Box ink = Intersect(clip, MakeBox(left, (box.Top + box.Bottom) / 2 - 4, width, 8));
        for (int y = ink.Top; y < ink.Bottom; y++)
        {
            for (int x = ink.Left; x < ink.Right; x++)
                target.Data[y * target.Width + x] = color ^ text[(x - left) * (int)wcslen(text) / width];
        }
        if (text[0] >= '1' && text[0] <= '9' && !text[1] && face.Size >= DigitSize)
        {
            Digits = face.Size > DigitSize ? 1 : Digits + 1;
            DigitSize = face.Size;
        }
    }
    const char *IconData(Icon icon, int *size)
    {
        static const char Data[] = "<svg><path d=\"M2 2H18V18H2Z\"/></svg>";
        *size = (int)sizeof(Data) - 1;
        return Data;
    }
    plutovg_font_face_t *NumberFace(bool bold) { return NULL; }
    void Text(int id, wchar_t *out, int size) { wcscpy(out, id == IDS_FILLED ? L"%1 of 81" : L"Text"); }
    void Invalidate(const Box &area)
    {
        for (int i = 0; i < Count; i++)
        {
            Box Both = Intersect(Areas[i], area);
            if (Both.Width() == area.Width() && Both.Height() == area.Height())
                return;
        }
        if (Count == 64)
            Areas[0] = MakeBox(0, 0, 10000, 10000);
        else
            Areas[Count++] = area;
    }
    void Animate() { Ticks++; }
    bool Animations() { return Moving; }
    void LevelMenu(const Box &anchor) { Menus++; }
    bool Confirm() { Asked++; return Accept; }
    int Today() { return Day; }
    uint64_t Seed() { return Number++; }

    bool Moving, Accept;
    int Day;
    uint64_t Number;
    int Asked, Menus, Ticks, Digits;
    float DigitSize;
    Box Areas[64];
    int Count;
};

static const Settings Plain = { false, true, false, -16, 54, 100, Level::Easy };
static const Settings Deep = { true, true, false, -16, 54, 100, Level::Easy };
static const Records None = {};

static void
Click(Game *Play, float X, float Y)
{
    Play->PointerMove(X, Y);
    Play->PointerDown(X, Y, false);
    Play->PointerUp(X, Y);
}

static void
ClickOn(Game *Play, Part Id, int Index)
{
    Box Area = Play->AreaOf(Id, Index);

    Click(Play, (Area.Left + Area.Right) / 2.0f, (Area.Top + Area.Bottom) / 2.0f);
}

static bool
ClickCell(Game *Play, int Cell)
{
    static float Spots[Cells][2];
    Box Area = Play->AreaOf(Part::Cell, Cell);
    Control Found = Play->HitTest(Spots[Cell][0], Spots[Cell][1]);

    if (Found.Id != Part::Cell || Found.Index != Cell)
    {
        for (int y = Area.Top + 2; y < Area.Bottom; y += 13)
        {
            for (int x = Area.Left + 2; x < Area.Right; x += 13)
            {
                Found = Play->HitTest((float)x, (float)y);
                if (Found.Id != Part::Cell)
                    continue;
                Spots[Found.Index][0] = (float)x;
                Spots[Found.Index][1] = (float)y;
            }
        }
    }
    Click(Play, Spots[Cell][0], Spots[Cell][1]);
    return Play->Selected() == Cell;
}

static void
MoveTo(Game *Play, int Cell)
{
    for (int i = 0; i < 9 && ColumnOf(Play->Selected()) != ColumnOf(Cell); i++)
        Play->Move(1, 0);
    for (int i = 0; i < 9 && RowOf(Play->Selected()) != RowOf(Cell); i++)
        Play->Move(0, -1);
    ok_int(Play->Selected(), Cell);
}

static void
Fill(Game *Play, int Leave)
{
    for (int i = 0; i < Cells && Play->State().Filled() < Cells - Leave; i++)
    {
        if (Play->State().Value(i))
            continue;
        MoveTo(Play, i);
        Play->Number(Play->State().Answer(i), false);
    }
}

static void
CheckPicture(FakeDevice *Device, Game *Play, int Width, int Height, const char *What)
{
    Surface Old = { Screen, Width, Height }, New = { Fresh, Width, Height };
    int Wrong = 0;

    for (int i = 0; i < Device->Count; i++)
        Play->Paint(Old, Intersect(Device->Areas[i], MakeBox(0, 0, Width, Height)));
    Device->Count = 0;
    Play->Paint(New, MakeBox(0, 0, Width, Height));
    for (int i = 0; i < Width * Height; i++)
        Wrong += Screen[i] != Fresh[i];
    ok(!Wrong, "%d pixels are stale after %s\n", Wrong, What);
}

static void
TestLayout(void)
{
    static const float Scales[] = { 1, 1.25f, 1.5f };
    static const Part Parts[] = { Part::LevelName, Part::Clock, Part::Tool, Part::Number, Part::Flat, Part::Solid,
                                  Part::Day };
    static const int First[] = { 0, 0, 0, 1, 0, 0, 0 }, Last[] = { 0, 0, Game::Tools - 1, 9, 0, 0, 6 };

    for (int s = 0; s < (int)_countof(Scales); s++)
    {
        FakeDevice Device;
        Game Play(&Device);
        Box Boxes[32], Cell, Pad;
        int Width, Height, Count = 0, Margin = (int)(12 * Scales[s] + 0.5f);
        Surface Target;

        Game::SizeFor(62 * Scales[s], Scales[s], &Width, &Height);
        ok(Width * Height <= MaxPixels, "The window is %d x %d\n", Width, Height);
        Play.Resize(Width, Height, Scales[s]);
        Play.Open(NULL, Plain, None);
        Cell = Play.AreaOf(Part::Cell, 0);
        ok(abs(Cell.Left - Margin) <= 1 && abs(Cell.Top - Margin) <= 1, "The board starts at %d, %d\n", Cell.Left,
           Cell.Top);
        ok(abs(Cell.Width() - (int)(62 * Scales[s] + 0.5f)) <= 1, "A cell is %d wide\n", Cell.Width());
        Cell = Play.AreaOf(Part::Cell, 80);
        Pad = Play.AreaOf(Part::Number, 1);
        ok(abs(Pad.Left - Cell.Right - Margin) <= 1, "The panel starts %d after the board\n", Pad.Left - Cell.Right);
        ok(abs(Width - Play.AreaOf(Part::Number, 9).Right - Margin) <= 1, "The panel ends at %d of %d\n",
           Play.AreaOf(Part::Number, 9).Right, Width);
        for (int n = 1; n <= 9; n++)
        {
            Cell = Play.AreaOf(Part::Cell, (3 + (n - 1) / 3) * 9);
            Pad = Play.AreaOf(Part::Number, n);
            ok(Pad.Top == Cell.Top && Pad.Bottom == Cell.Bottom, "Number %d is not on the line of the board\n", n);
        }
        ok_int(Play.AreaOf(Part::LevelName, 0).Top, Play.AreaOf(Part::Cell, 0).Top);
        ok_int(Play.AreaOf(Part::Flat, 0).Top, Play.AreaOf(Part::Cell, 54).Top);
        for (int p = 0; p < (int)_countof(Parts); p++)
        {
            for (int i = First[p]; i <= Last[p]; i++)
            {
                Box Area = Play.AreaOf(Parts[p], i);
                Control Found = Play.HitTest((Area.Left + Area.Right) / 2.0f, (Area.Top + Area.Bottom) / 2.0f);
                ok(Found.Id == Parts[p] && Found.Index == i, "Part %d, %d is found as %d, %d\n", (int)Parts[p], i,
                   (int)Found.Id, Found.Index);
                ok(Area.Left >= 0 && Area.Top >= 0 && Area.Right <= Width && Area.Bottom <= Height &&
                   Area.Width() >= 18 && Area.Height() >= 18, "Part %d, %d is %d x %d\n", (int)Parts[p], i,
                   Area.Width(), Area.Height());
                for (int k = 0; k < Count; k++)
                    ok(Intersect(Area, Boxes[k]).Empty(), "Part %d, %d covers part %d\n", (int)Parts[p], i, k);
                Boxes[Count++] = Area;
            }
        }
        Target.Data = Screen;
        Target.Width = Width;
        Target.Height = Height;
        Play.Paint(Target, MakeBox(0, 0, Width, Height));
        ok(fabsf(Device.DigitSize - 30 * Scales[s]) < 0.1f, "The numbers are %f high\n", Device.DigitSize);
        ok_int(Device.Digits, Play.State().Filled());
        ok_hex(Screen[0], Play.Colors().Base);
    }
}

static void
TestSmall(void)
{
    static const int Sizes[][2] = { { 1, 1 }, { 60, 40 }, { 300, 200 }, { 640, 400 }, { 1300, 300 }, { 400, 900 } };
    FakeDevice Device;

    for (int Solid = 0; Solid < 2; Solid++)
    {
        Game Play(&Device);
        Play.Open(NULL, Solid ? Deep : Plain, None);
        for (int i = 0; i < (int)_countof(Sizes); i++)
        {
            Surface Target = { Screen, Sizes[i][0], Sizes[i][1] };
            int Size = Sizes[i][0] * Sizes[i][1];
            Screen[Size] = 0x12345678;
            Play.Resize(Sizes[i][0], Sizes[i][1], 1);
            Play.Paint(Target, MakeBox(0, 0, Sizes[i][0], Sizes[i][1]));
            ok_hex(Screen[0] >> 24, 0xFF);
            ok_hex(Screen[Size], 0x12345678);
        }
    }
}

static void
PlayThrough(bool Solid)
{
    FakeDevice Device;
    Game Play(&Device);
    Surface Target = { Screen, 0, 0 };
    int Clicks = 0;

    Game::SizeFor(62, 1, &Target.Width, &Target.Height);
    Play.Resize(Target.Width, Target.Height, 1);
    Play.Open(NULL, Solid ? Deep : Plain, None);
    Device.Count = 0;
    Play.Paint(Target, MakeBox(0, 0, Target.Width, Target.Height));
    ok(Play.Turned() == (Solid ? 1.0f : 0.0f), "The board is turned by %f\n", Play.Turned());
    for (int i = 0; i < Cells; i++)
    {
        if (Play.State().Value(i))
            continue;
        ok(ClickCell(&Play, i), "Cell %d cannot be clicked\n", i);
        ClickOn(&Play, Part::Number, Play.State().Answer(i));
        ok_int(Play.State().Value(i), Play.State().Answer(i));
        Play.Clock(1500);
        if (++Clicks % 8 == 0 || Play.State().Solved())
            CheckPicture(&Device, &Play, Target.Width, Target.Height, "a number");
    }
    ok(Play.State().Solved(), "The game is not solved\n");
    ok_int((int)Play.Time(), Clicks * 1500 - 1500);
    ok_int((int)Play.Results().Solved[0], 1);
    ok_int((int)Play.Results().Timed[0], 1);
    ok_int((int)Play.Results().Best[0], (int)Play.Time());
    ok_int((int)Play.Results().Total[0], (int)Play.Time());
    ok(!Play.Enabled(CMD_UNDO) && !Play.Enabled(CMD_HINT) && !Play.Enabled(CMD_PAUSE), "A solved game can change\n");
    Play.Clock(1000);
    ok_int((int)Play.Time(), Clicks * 1500 - 1500);
    ClickOn(&Play, Part::Again, 0);
    ok(!Play.State().Solved() && !Play.State().Touched() && !Play.Time(), "No new game\n");
    ok_int(Device.Asked, 0);
    CheckPicture(&Device, &Play, Target.Width, Target.Height, "a new game");
}

static void
TestTools(void)
{
    FakeDevice Device;
    Game Play(&Device);
    int Cell, Width, Height;
    Surface Target;

    Game::SizeFor(62, 1, &Width, &Height);
    Target.Data = Screen;
    Target.Width = Width;
    Target.Height = Height;
    Play.Resize(Width, Height, 1);
    Play.Open(NULL, Plain, None);
    Play.Paint(Target, MakeBox(0, 0, Width, Height));
    Device.Count = 0;
    Cell = Play.Selected();
    ok_int(Play.State().Value(Cell), 0);

    ClickOn(&Play, Part::Tool, 3);
    ok(Play.TakingNotes() && Play.Checked(CMD_NOTES), "Notes are off\n");
    CheckPicture(&Device, &Play, Width, Height, "notes on");
    ClickOn(&Play, Part::Number, 4);
    Play.Number(6, false);
    ok_int(Play.State().Notes(Cell), 1 << 4 | 1 << 6);
    CheckPicture(&Device, &Play, Width, Height, "a note");
    ClickOn(&Play, Part::Tool, 3);
    Play.Number(6, true);
    ok_int(Play.State().Notes(Cell), 1 << 4);
    ClickOn(&Play, Part::Tool, 2);
    ok_int(Play.State().Notes(Cell), 0);
    ok(!Play.Enabled(CMD_ERASE), "An empty cell can be erased\n");
    CheckPicture(&Device, &Play, Width, Height, "an erase");
    ClickOn(&Play, Part::Tool, 0);
    ok_int(Play.State().Notes(Cell), 1 << 4);
    ClickOn(&Play, Part::Tool, 1);
    ok_int(Play.State().Notes(Cell), 0);
    CheckPicture(&Device, &Play, Width, Height, "a redo");

    Play.Command(CMD_PAUSE);
    ok(Play.Paused(), "No pause\n");
    CheckPicture(&Device, &Play, Width, Height, "a pause");
    Device.DigitSize = 29.5f;
    Device.Digits = 0;
    Play.Paint(Target, MakeBox(0, 0, Width, Height));
    ok_int(Device.Digits, 0);
    Play.Clock(5000);
    Play.Number(1, false);
    Play.Move(1, 0);
    Play.Command(CMD_HINT);
    ok(!Play.Time() && Play.Selected() == Cell && !Play.State().Value(Cell), "A paused game goes on\n");
    ClickOn(&Play, Part::Again, 1);
    ok(!Play.Paused(), "A click does not go on\n");
    ok_int(Play.Selected(), Cell);
    CheckPicture(&Device, &Play, Width, Height, "the end of a pause");

    Play.Command(CMD_HINT);
    ok(Play.Message()[0] != 0 && !Play.Helped(), "The first hint already helps\n");
    Cell = Play.Selected();
    ok_int(Play.State().Value(Cell), 0);
    CheckPicture(&Device, &Play, Width, Height, "a hint");
    Play.Command(CMD_HINT);
    ok(Play.Helped(), "The second hint does not help\n");
    ok_int(Play.State().Value(Cell), Play.State().Answer(Cell));
    CheckPicture(&Device, &Play, Width, Height, "a second hint");
    for (int i = 0; i < Cells; i++)
    {
        if (!Play.State().Value(i))
        {
            Cell = i;
            break;
        }
    }
    MoveTo(&Play, Cell);
    Play.Number(Play.State().Answer(Cell) % 9 + 1, false);
    MoveTo(&Play, 80 - Cell);
    Play.Command(CMD_HINT);
    ok_int(Play.Selected(), Cell);
    int Value = Play.State().Value(Cell);
    Play.Command(CMD_HINT);
    ok_int(Play.State().Value(Cell), Value);
    Play.Command(CMD_UNDO);
    Play.Clock(3000);
    Fill(&Play, 0);
    ok(Play.State().Solved(), "The game is not solved\n");
    ok_int((int)Play.Results().Solved[0], 1);
    ok_int((int)Play.Results().Timed[0], 0);

    ClickOn(&Play, Part::LevelName, 0);
    ok_int(Device.Menus, 1);
    for (int i = 0; i < (int)Level::Count; i++)
    {
        Play.Command(CMD_NEW_FIRST + i);
        ok_int((int)Play.State().Difficulty(), i);
        ok_int((int)Play.Options().Last, i);
        ok(!Play.State().Touched(), "Level %d starts with moves\n", i);
    }
    ok_int(Device.Asked, 0);
    Play.Number(1, false);
    ok(Play.State().Touched(), "No move\n");
    Device.Accept = false;
    Play.Command(CMD_NEW);
    ok_int(Device.Asked, 1);
    ok(Play.State().Touched(), "The game is lost\n");
    Device.Accept = true;
    Play.Command(CMD_NEW);
    ok_int(Device.Asked, 2);
    ok(!Play.State().Touched(), "The game stays\n");
    ok_int((int)Play.State().Difficulty(), (int)Level::Expert);

    Play.Command(CMD_RELATED);
    CheckPicture(&Device, &Play, Width, Height, "the highlight");
    MoveTo(&Play, Play.State().Value(0) ? 80 : 0);
    for (int i = 0; i < Cells; i++)
    {
        if (!Play.State().Value(i))
            Cell = i;
    }
    MoveTo(&Play, Cell);
    Play.Number(Play.State().Answer(Cell) % 9 + 1, false);
    Play.Command(CMD_MISTAKES);
    ok(Play.Checked(CMD_MISTAKES) && !Play.Checked(CMD_RELATED), "The options do not switch\n");
    CheckPicture(&Device, &Play, Width, Height, "the wrong numbers");
}

static void
TestDays(void)
{
    static const Level Levels[] = { Level::Easy, Level::Easy, Level::Medium, Level::Medium, Level::Hard, Level::Hard,
                                    Level::Expert };
    FakeDevice Device;
    Game Play(&Device);
    int Width, Height;
    char One[Board::TextSize], Two[Board::TextSize];

    Device.Day = 20815 + 2;
    Game::SizeFor(62, 1, &Width, &Height);
    Play.Resize(Width, Height, 1);
    Play.Open(NULL, Plain, None);
    ok_int(Game::WeekdayOf(20815), 0);
    for (int i = 0; i < 7; i++)
        ok_int((int)Game::LevelOfDay(20815 + i), (int)Levels[i]);
    Play.Command(CMD_DAILY);
    ok_int(Play.State().Day(), 20817);
    ok_int((int)Play.State().Difficulty(), (int)Level::Medium);
    ok_int((int)Play.Options().Last, (int)Level::Easy);
    Play.Save(One);
    ClickOn(&Play, Part::Day, 3);
    ok_int(Play.State().Day(), 20817);
    ClickOn(&Play, Part::Day, 0);
    ok_int(Play.State().Day(), 20815);
    ClickOn(&Play, Part::Day, 2);
    Play.Save(Two);
    ok(!strcmp(One, Two), "The puzzle of a day changes\n");
    for (int Round = 1; Round <= 2; Round++)
    {
        Fill(&Play, 0);
        ok_int((int)Play.Results().Days[0], 20817);
        ok_int((int)Play.Results().Days[1], 0);
        ok_int((int)Play.Results().Solved[1], Round);
        ClickOn(&Play, Part::Day, 2);
        ok(!Play.State().Touched(), "The day does not start again\n");
    }
}

static void
TestTurning(void)
{
    FakeDevice Device;
    Game Play(&Device);
    Surface Target = { Screen, 0, 0 };
    float Before = 0;
    int Steps = 0, Cell, Kept;
    Box Area;

    Device.Moving = true;
    Game::SizeFor(62, 1, &Target.Width, &Target.Height);
    Play.Resize(Target.Width, Target.Height, 1);
    Play.Open(NULL, Plain, None);
    Play.Paint(Target, MakeBox(0, 0, Target.Width, Target.Height));
    Device.Count = Device.Ticks = 0;
    ClickOn(&Play, Part::Solid, 0);
    ok(Device.Ticks > 0 && Play.Options().Solid && Play.Turned() == 0, "The board jumps\n");
    for (bool More = true; More && Steps < 1000; Steps++)
    {
        More = Play.Animate(16);
        ok(Play.Turned() > Before || !More, "The board stops at %f\n", Play.Turned());
        Before = Play.Turned();
        if (Steps % 10 == 0)
            CheckPicture(&Device, &Play, Target.Width, Target.Height, "a turn");
    }
    ok(Play.Turned() == 1 && Steps < 100, "The board takes %d steps to %f\n", Steps, Play.Turned());

    Kept = Play.Selected();
    Cell = Kept == 0 ? 1 : 0;
    Area = Play.AreaOf(Part::Cell, 0);
    int Yaw = Play.Options().Yaw, Pitch = Play.Options().Pitch;
    float X = (Area.Left + Area.Right) / 2.0f, Y = (Area.Top + Area.Bottom) / 2.0f;
    Play.PointerDown(X, Y, false);
    Play.PointerMove(X + 2, Y + 2);
    ok(Play.Options().Yaw == Yaw && Play.Options().Pitch == Pitch, "A small move turns the board\n");
    Play.PointerMove(X - 60, Y + 30);
    ok(Play.Options().Yaw > Yaw && Play.Options().Pitch > Pitch, "The board does not turn\n");
    Play.PointerUp(X - 60, Y + 30);
    ok_int(Play.Selected(), Kept);
    CheckPicture(&Device, &Play, Target.Width, Target.Height, "a drag");
    Yaw = Play.Options().Yaw;
    Play.PointerDown(X, Y, true);
    Play.PointerMove(X + 1, Y);
    Play.PointerMove(X + 4000, Y - 4000);
    Play.PointerUp(X, Y);
    ok_int(Play.Options().Yaw, -80);
    ok_int(Play.Options().Pitch, 28);
    ok(ClickCell(&Play, Cell), "Cell %d cannot be clicked\n", Cell);
    Play.Wheel(X, Y, 100);
    ok_int(Play.Options().Zoom, 180);
    Play.Wheel(X, Y, -100);
    ok_int(Play.Options().Zoom, 70);
    Play.DoubleClick((float)Area.Left + 2, (float)Area.Top + 2);
    ok(Play.Options().Yaw == -16 && Play.Options().Pitch == 54 && Play.Options().Zoom == 100,
       "The view is %d, %d, %d\n", Play.Options().Yaw, Play.Options().Pitch, Play.Options().Zoom);
    CheckPicture(&Device, &Play, Target.Width, Target.Height, "the reset");

    Fill(&Play, 0);
    ok(Play.State().Solved(), "The game is not solved\n");
    for (Steps = 0; Steps < 1000 && Play.Animate(16); Steps++)
    {
        if (Steps % 10 == 0)
            CheckPicture(&Device, &Play, Target.Width, Target.Height, "a wave");
    }
    ok(Steps > 10 && Steps < 200, "The wave takes %d steps\n", Steps);
    CheckPicture(&Device, &Play, Target.Width, Target.Height, "the last wave");
    Device.Moving = false;
    Play.Command(CMD_FLAT);
    ok(Play.Turned() == 0, "The board stays turned\n");
    Play.Rotate(10, 10);
    Play.Wheel(X, Y, 1);
    ok(Play.Options().Yaw == -16 && Play.Options().Zoom == 100, "The flat board turns\n");
    CheckPicture(&Device, &Play, Target.Width, Target.Height, "the flat board");
}

static void
TestReopen(void)
{
    static const Settings Wild = { true, true, false, 1000, -1000, 100000, Level::Hard };
    FakeDevice Device;
    Game Play(&Device), Again(&Device), Other(&Device);
    char Text[Board::TextSize], Same[Board::TextSize];

    Play.Open(NULL, Plain, None);
    Fill(&Play, 5);
    Play.Clock(61000);
    Play.Save(Text);
    Again.Open(Text, Plain, None);
    Again.Save(Same);
    ok(!strcmp(Text, Same), "The game changes\n");
    ok_int((int)Again.Time(), 61000);
    Fill(&Again, 0);
    Again.Save(Text);
    Other.Open(Text, Wild, Again.Results());
    ok(!Other.State().Solved() && !Other.Time(), "A solved game opens again\n");
    ok_int((int)Other.State().Difficulty(), (int)Level::Hard);
    ok_int((int)Other.Results().Best[0], 61000);
    Other.Rotate(0, 0);
    ok(Other.Options().Yaw == 80 && Other.Options().Pitch == 28, "The view is %d, %d\n", Other.Options().Yaw,
       Other.Options().Pitch);
}

static void
TestWords(void)
{
    static const struct { uint32_t Time; const wchar_t *Text; } Times[] =
    {
        { 0, L"0:00" }, { 9999, L"0:09" }, { 60000, L"1:00" }, { 768000, L"12:48" }, { 3599000, L"59:59" },
        { 3600000, L"1:00:00" }, { 359999000, L"99:59:59" }
    };
    wchar_t Text[32];

    for (int i = 0; i < (int)_countof(Times); i++)
    {
        FormatTime(Times[i].Time, Text, _countof(Text));
        ok(!wcscmp(Text, Times[i].Text), "%u is written as %ls\n", (unsigned)Times[i].Time, Text);
    }
    FormatText(L"%2, %1%", L"one", L"two", Text, _countof(Text));
    ok(!wcscmp(Text, L"two, one%"), "The text is %ls\n", Text);
    FormatText(L"%1%1", L"longer", NULL, Text, 10);
    ok(!wcscmp(Text, L"longerlon"), "The text is %ls\n", Text);
    FormatCount(1234567890, Text, _countof(Text));
    ok(!wcscmp(Text, L"1234567890"), "The text is %ls\n", Text);
}

START_TEST(playing)
{
    TestLayout();
    TestSmall();
    PlayThrough(false);
    PlayThrough(true);
    TestTools();
    TestDays();
    TestTurning();
    TestReopen();
    TestWords();
}
