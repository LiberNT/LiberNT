/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Paint window controls, tools and commands
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "device.h"
#include "memory.h"
#include <apitest.h>

using namespace Paint;

static int &LastMenu = FakeDevice::LastMenu;
int FakeDevice::LastMenu, FakeDevice::LastRun, FakeDevice::LastField, FakeDevice::LastNumber, FakeDevice::LastName;

static void
Click(Studio &Window, Part Id, int Index)
{
    const Control *Found = Window.Find(Id, Index);
    float x, y;

    ok(Found != NULL, "Control %d %d is missing\n", (int)Id, Index);
    if (!Found)
        return;
    x = (Found->Area.Left + Found->Area.Right) / 2.0f;
    y = (Found->Area.Top + Found->Area.Bottom) / 2.0f;
    Window.PointerMove(x, y, 0, 1);
    Window.PointerDown(x, y, 0, 0, 1);
    Window.PointerUp(x, y, 0);
}

static void
Drag(Studio &Window, float X0, float Y0, float X1, float Y1, int Modifiers)
{
    Point From = Window.ToScreen(X0, Y0), To = Window.ToScreen(X1, Y1);

    Window.PointerDown(From.X, From.Y, 0, Modifiers, 1);
    Window.PointerMove((From.X + To.X) / 2, (From.Y + To.Y) / 2, Modifiers, 1);
    Window.PointerMove(To.X, To.Y, Modifiers, 1);
    Window.PointerUp(To.X, To.Y, Modifiers);
}

static Pixel
At(Studio &Window, int X, int Y)
{
    return Window.Doc()->Flat()->Row(Y)[X];
}

static void
TestLayout(Studio &Window)
{
    const Control *Found = Window.Find(Part::Canvas, 0);

    ok(Found && Found->Area.Left == 36 && Found->Area.Top == 34 && Found->Area.Right == 1032 &&
       Found->Area.Bottom == 778, "Wrong canvas\n");
    Found = Window.Find(Part::Tool, (int)Tool::Zoom);
    ok(Found && Found->Area.Left == 4 && Found->Area.Top == 509 && Found->Area.Width() == 28,
       "Wrong last tool\n");
    Found = Window.Find(Part::Shade, 0);
    ok(Found && Found->Area.Left == 1042 && Found->Area.Top == 70 && Found->Area.Width() == 228 &&
       Found->Area.Height() == 116, "Wrong color square\n");
    Found = Window.Find(Part::Hue, 0);
    ok(Found && Found->Area.Left == 1042 && Found->Area.Top == 192 && Found->Area.Height() == 10, "Wrong hue bar\n");
    Found = Window.Find(Part::Undo, 0);
    ok(Found && Found->Area.Left == 4 && Found->Area.Top == 3 && Found->Area.Width() == 28 &&
       Found->Area.Height() == 28, "Wrong undo button\n");
    Found = Window.Find(Part::Zoom, 1);
    ok(Found && Found->Area.Top == 3 && Found->Area.Right == 1274, "Wrong zoom button\n");
    Found = Window.Find(Part::AddLayer, 0);
    ok(Found && Found->Area.Left == 1038 && Found->Area.Top == 749 && Found->Area.Bottom == 777,
       "Wrong button for a new layer\n");
    Found = Window.Find(Part::DeleteLayer, 0);
    ok(Found && Found->Area.Left == 1246 && Found->Area.Right == 1274, "Wrong button to delete a layer\n");
    Found = Window.Find(Part::LayerRow, 0);
    ok(Found && Found->Area.Left == 1042 && Found->Area.Right == 1270 && Found->Area.Height() == 30,
       "Wrong layer row\n");
    ok(!Window.Find(Part::Tab, 0), "One picture shows a tab\n");

    Window.Resize(944, 580, 1);
    Found = Window.Find(Part::Swatch, 3);
    ok(Found && Found->Area.Bottom <= 558, "The colors are below a small window\n");
    Found = Window.Find(Part::Canvas, 0);
    ok(Found && Found->Area.Left == 66 && Found->Area.Right == 696, "Wrong canvas in a small window\n");
    ok(Window.Find(Part::LayerRow, 0) != NULL, "No layer in a small window\n");
    Window.Resize(1280, 800, 1);
}

static void
TestControls(Studio &Window)
{
    const Control *Row = Window.Find(Part::LayerRow, 0);

    ok(Row != NULL, "No layer row\n");
    if (Row)
        Window.PointerDown(Row->Area.Left + 2.0f, Row->Area.Top + 2.0f, 1, 0, 1);
    ok_int(LastMenu, IDM_LAYER);
    for (int i = 0; i < ToolSlots; i++)
    {
        Click(Window, Part::Tool, i);
        ok_int((int)Window.CurrentTool(), i);
    }
    Window.SetTool(Tool::Brush);
    Click(Window, Part::Preset, 2);
    ok_int((int)Window.CurrentTool(), (int)Tool::Brush);
    ok_int(Window.Options().Preset, 2);
    Window.Key('E', 0);
    ok_int((int)Window.CurrentTool(), (int)Tool::Eraser);
    Click(Window, Part::Slider, (int)Field::Opacity);
    ok_int(Window.Options().Opacity[BrushCount + (int)Tool::Eraser], 51);
    Click(Window, Part::AddLayer, 0);
    ok_int(Window.Doc()->LayerCount(), 2);
    ok_wstr(Window.Doc()->ActiveLayer().Name, L"Layer 2");
    Click(Window, Part::LayerEye, 1);
    ok(!Window.Doc()->LayerAt(1).Visible, "The eye does not hide the layer\n");
    Click(Window, Part::DeleteLayer, 0);
    ok_int(Window.Doc()->LayerCount(), 1);
    Click(Window, Part::Undo, 0);
    ok_int(Window.Doc()->LayerCount(), 2);
    while (Window.Doc()->CanUndo())
        Click(Window, Part::Undo, 0);
    ok_int(Window.Doc()->LayerCount(), 1);
}

static void
TestTools(Studio &Window)
{
    Window.SetColor(0, 0xFFFF0000);
    Window.SetColor(1, 0xFF0000FF);
    Window.SetTool(Tool::SelectRect);
    Drag(Window, 20, 20, 60, 50, 0);
    ok(Window.Doc()->Selection() && Window.Doc()->Selection()->Row(20)[20] == 255 &&
       !Window.Doc()->Selection()->Row(20)[60], "Wrong selection\n");
    Drag(Window, 80, 20, 90, 30, ModShift);
    ok(Window.Doc()->Selection()->Row(25)[85] == 255 && Window.Doc()->Selection()->Row(25)[25] == 255,
       "Shift does not add\n");
    Window.Command(CMD_FILL);
    ok_hex(At(Window, 25, 25), 0xFFFF0000);
    ok_hex(At(Window, 70, 25), 0xFFFFFFFF);
    Window.Command(CMD_UNDO);
    Window.Command(CMD_UNDO);
    Window.Command(CMD_FILL);
    Window.SetTool(Tool::Move);
    Drag(Window, 30, 30, 130, 80, 0);
    ok_hex(At(Window, 30, 30), 0);
    ok_hex(At(Window, 130, 80), 0xFFFF0000);
    ok(Window.Doc()->Selection() && Window.Doc()->Selection()->Row(80)[130] == 255, "The selection did not move\n");
    Window.Command(CMD_SELECT_NONE);

    Window.SetTool(Tool::Pick);
    Drag(Window, 130, 80, 130, 80, 0);
    ok_hex(Window.Options().Colors[0], 0xFFFF0000);
    Window.Key('X', 0);
    ok_hex(Window.Options().Colors[0], 0xFF0000FF);
    Window.SetTool(Tool::Fill);
    Drag(Window, 130, 80, 130, 80, 0);
    ok_hex(At(Window, 125, 75), 0xFF0000FF);

    Window.SetTool(Tool::Shapes);
    Window.Command(CMD_SHAPE_FIRST + (int)Shape::Rectangle);
    Window.Command(CMD_SHAPE_MODE_FIRST + (int)ShapeMode::Filled);
    Drag(Window, 200, 20, 240, 60, 0);
    ok_hex(At(Window, 220, 40), 0xFF0000FF);
    ok_hex(At(Window, 245, 40), 0xFFFFFFFF);

    Window.SetTool(Tool::Text);
    Drag(Window, 200, 100, 200, 100, 0);
    ok(Window.Typing(), "The text tool does not type\n");
    Window.Char('a');
    Window.Char('b');
    Window.Char(KeyBack);
    ok_hex(At(Window, 205, 110), 0xFF0000FF);
    ok_hex(At(Window, 225, 110), 0xFFFFFFFF);
    Window.Key(KeyReturn, ModControl);
    ok(!Window.Typing(), "The text did not end\n");
    Window.Command(CMD_UNDO);
    ok_hex(At(Window, 205, 110), 0xFFFFFFFF);

    Window.SetTool(Tool::Crop);
    Drag(Window, -30, -30, -40, -40, 0);
    Window.SetTool(Tool::SelectRect);
    Drag(Window, 200, 20, 240, 60, 0);
    Window.SetTool(Tool::Crop);
    Window.Key(KeyReturn, 0);
    ok_int(Window.Doc()->Width(), 40);
    ok_int(Window.Doc()->Height(), 40);
    ok_hex(At(Window, 20, 20), 0xFF0000FF);
}

static void
TestGroups(Studio &Window)
{
    Click(Window, Part::Tool, (int)Tool::Blur);
    Window.Key('U', ModShift);
    ok_int((int)Window.CurrentTool(), (int)Tool::Sharpen);
    for (int i = 0; i < 5; i++)
        Window.Key('U', ModShift);
    ok_int((int)Window.CurrentTool(), (int)Tool::Blur);
    Window.Command(CMD_TOOL_FIRST + (int)Tool::Gradient);
    ok_int((int)Window.CurrentTool(), (int)Tool::Gradient);
    Window.Key('B', 0);
    Click(Window, Part::Tool, (int)Tool::Fill);
    ok_int((int)Window.CurrentTool(), (int)Tool::Gradient);

    const Control *Found = Window.Find(Part::Tool, (int)Tool::SelectRect);
    LastMenu = 0;
    Window.PointerDown(Found->Area.Left + 5.0f, Found->Area.Top + 5.0f, 1, 0, 1);
    Window.PointerUp(Found->Area.Left + 5.0f, Found->Area.Top + 5.0f, 0);
    ok_int(LastMenu, IDM_GROUP_SELECT);
    ok(ValidSettings(&Window.Options()), "The settings are refused\n");
    Settings Broken = Window.Options();
    Broken.Shown[0] = (int)Tool::Clone;
    ok(!ValidSettings(&Broken), "A tool in the wrong place is taken\n");
    Broken = Window.Options();
    Broken.Hardness = 101;
    ok(!ValidSettings(&Broken), "Too much hardness is taken\n");
    Broken = Window.Options();
    Broken.Mirror = 4;
    ok(!ValidSettings(&Broken), "A wrong mirror is taken\n");
    Window.Key('B', 0);
    Window.Key('5', 0);
    ok_int(Window.Options().Opacity[Window.Options().Preset], 50);
    Window.Key('0', 0);
    ok_int(Window.Options().Opacity[Window.Options().Preset], 100);
}

static void
TestMoreTools(Studio &Window)
{
    Document *Doc = Window.Doc();

    Window.Command(CMD_DEFAULT_COLORS);
    ok_hex(Window.Options().Colors[0], 0xFF000000);
    ok_hex(Window.Options().Colors[1], 0xFFFFFFFF);
    Window.SetTool(Tool::SelectEllipse);
    Drag(Window, 20, 20, 60, 60, 0);
    ok(Doc->Selection() && Doc->Selection()->Row(40)[40] == 255 && !Doc->Selection()->Row(21)[21] &&
       Doc->Selection()->Row(40)[21] == 255, "Wrong ellipse\n");
    Drag(Window, 40, 40, 50, 45, 0);
    ok(Doc->Selection() && Doc->Selection()->Row(45)[68] == 255 && !Doc->Selection()->Row(45)[29],
       "Dragging the selection does not move it\n");
    ok_hex(At(Window, 40, 40), 0xFFFFFFFF);
    Window.Command(CMD_SELECT_NONE);

    Window.SetTool(Tool::SelectPolygon);
    Drag(Window, 100, 20, 100, 20, 0);
    Drag(Window, 160, 20, 160, 20, 0);
    Drag(Window, 160, 80, 160, 80, 0);
    ok(!Doc->Selection(), "The polygon closes too early\n");
    Window.Key(KeyReturn, 0);
    ok(Doc->Selection() && Doc->Selection()->Row(30)[150] == 255 && !Doc->Selection()->Row(70)[110],
       "Wrong polygon\n");
    Window.Command(CMD_SELECT_NONE);

    Window.SetTool(Tool::Gradient);
    Drag(Window, 100, 150, 300, 150, 0);
    ok_hex(At(Window, 90, 10), 0xFF000000);
    ok_hex(At(Window, 310, 290), 0xFFFFFFFF);
    ok(abs((int)GreenOf(At(Window, 200, 100)) - 128) <= 2, "The middle is %08x\n", At(Window, 200, 100));
    Window.Command(CMD_UNDO);
    ok_hex(At(Window, 90, 10), 0xFFFFFFFF);

    Window.SetColor(0, 0xFFFF0000);
    Window.SetTool(Tool::SelectRect);
    Drag(Window, 20, 20, 60, 60, 0);
    Window.Command(CMD_FILL);
    Window.Command(CMD_SELECT_NONE);
    Window.SetTool(Tool::Clone);
    Drag(Window, 40, 40, 40, 40, 0);
    ok_hex(At(Window, 200, 200), 0xFFFFFFFF);
    Drag(Window, 40, 40, 40, 40, ModAlt);
    Drag(Window, 200, 200, 204, 200, 0);
    ok_hex(At(Window, 202, 200), 0xFFFF0000);
    Window.Command(CMD_UNDO);
    ok_hex(At(Window, 202, 200), 0xFFFFFFFF);

    Window.Command(CMD_TOOL_FIRST + (int)Tool::Heal);
    Window.Options().Size[BrushCount + (int)Tool::Heal] = 80;
    Drag(Window, 40, 40, 42, 40, 0);
    ok_hex(At(Window, 40, 40), 0xFFFFFFFF);
    ok_hex(At(Window, 58, 58), 0xFFFFFFFF);
    Window.Command(CMD_UNDO);
    ok_hex(At(Window, 40, 40), 0xFFFF0000);

    bool Enabled, Checked;
    Window.Command(CMD_MIRROR_FIRST + 1);
    ok(Window.Query(CMD_MIRROR_FIRST + 1, &Enabled, &Checked) && Enabled && Checked, "The mirror is not on\n");
    Window.SetTool(Tool::Pencil);
    Drag(Window, 10, 100, 14, 100, 0);
    ok(At(Window, 12, 100) != 0xFFFFFFFF && At(Window, Doc->Width() - 13, 100) != 0xFFFFFFFF, "No mirrored line\n");
    Window.Command(CMD_UNDO);
    Window.Command(CMD_MIRROR_FIRST);

    Window.SetTool(Tool::Move);
    Window.Command(CMD_SELECT_LAYER);
    Window.Command(CMD_SELECT_NONE);
    Window.SetTool(Tool::SelectRect);
    Drag(Window, 20, 20, 60, 60, 0);
    Window.SetTool(Tool::Move);
    Drag(Window, 30, 30, 130, 30, ModAlt);
    ok_hex(At(Window, 30, 30), 0xFFFF0000);
    ok_hex(At(Window, 130, 30), 0xFFFF0000);
    Window.Command(CMD_UNDO);
    ok_hex(At(Window, 130, 30), 0xFFFFFFFF);
}

static void
TestSteps(Studio &Window)
{
    Document *Doc = Window.Doc();
    int First;

    Window.Command(CMD_SELECT_NONE);
    First = Doc->Position();
    Window.SetTool(Tool::Pencil);
    Drag(Window, 10, 100, 14, 100, 0);
    Window.Command(CMD_LAYER_NEW);
    Window.Command(CMD_LAYER_OPACITY_FIRST + 4);
    Window.Command(CMD_BLEND_FIRST + (int)Blend::Screen);
    Window.SetPreset(2);
    Drag(Window, 10, 120, 40, 120, 0);
    ok_int(Doc->Steps(), First + 5);
    ok_int(Doc->Position(), First + 5);
    ok_int(Doc->StepName(First), IDS_TOOL_PENCIL);
    ok_int(Doc->StepName(First + 1), CMD_LAYER_NEW);
    ok_int(Doc->StepName(First + 2), IDS_OPACITY);
    ok_int(Doc->StepName(First + 3), IDS_BLEND_SCREEN);
    ok_int(Doc->StepName(First + 4), IDS_BRUSH_CHALK);

    ok(Window.Find(Part::AddLayer, 0) && !Window.Find(Part::Step, First), "The history shows by itself\n");
    Click(Window, Part::Page, 5);
    ok(!Window.Find(Part::AddLayer, 0) && !Window.Find(Part::LayerRow, 0), "The layers stay\n");
    ok(Window.Find(Part::Step, First + 5) != NULL, "The last step is out of sight\n");
    ok(!Window.Find(Part::Step, First + 6), "There is a step too many\n");
    Click(Window, Part::Step, First + 1);
    ok_int(Doc->Position(), First + 1);
    ok_int(Doc->Steps(), First + 5);
    ok(At(Window, 12, 100) != 0xFFFFFFFF && At(Window, 25, 120) == 0xFFFFFFFF, "Wrong picture at the step\n");
    Click(Window, Part::Step, First + 5);
    ok_int(Doc->Position(), First + 5);
    ok(!Doc->GoTo(-1) && !Doc->GoTo(Doc->Steps() + 1), "A step outside the list is taken\n");
    ok_int(Doc->Position(), First + 5);
    ok(Doc->GoTo(First), "The way back fails\n");
    ok_hex(At(Window, 12, 100), 0xFFFFFFFF);
    Click(Window, Part::Page, 4);
    ok(Window.Find(Part::AddLayer, 0) && Window.Find(Part::LayerRow, 0), "The layers do not come back\n");
    Window.Command(CMD_UNDO);
    ok(Doc->Selection() != NULL, "The selection does not come back\n");
}

static void
CheckSelection(Studio &Window, int Left, int Top, int Right, int Bottom, int Line)
{
    const Mask *Area = Window.Doc()->Selection();
    Box Found = Area ? MaskBounds(Area) : MakeBox(0, 0, 0, 0);

    ok_(__FILE__, Line)(Found.Left == Left && Found.Top == Top && Found.Right == Right && Found.Bottom == Bottom,
                        "Selected %d,%d to %d,%d\n", Found.Left, Found.Top, Found.Right, Found.Bottom);
}

static void
TestGuides(Studio &Window)
{
    Tab *Sheet = Window.At(Window.CurrentTab());
    Document *Doc = Window.Doc();
    int Start = Doc->Position(), First;
    bool Enabled, Checked;

    Window.Command(CMD_ZOOM_FULL);
    Window.Command(CMD_SELECT_NONE);
    Window.SetTool(Tool::SelectRect);
    Drag(Window, 52, 43, 197, 148, 0);
    CheckSelection(Window, 52, 43, 197, 148, __LINE__);
    Window.Command(CMD_GUIDE_FIRST);
    Window.Command(CMD_GUIDE_FIRST);
    Window.Command(CMD_GUIDE_FIRST + 1);
    ok_int(Sheet->GuideCount[0], 2);
    ok_int(Sheet->GuideCount[1], 1);
    ok_int(Sheet->Guides[0][0], 200);
    ok_int(Sheet->Guides[0][1], 250);
    ok_int(Sheet->Guides[1][0], 150);
    Window.Command(CMD_SELECT_NONE);
    Drag(Window, 52, 43, 197, 148, 0);
    CheckSelection(Window, 52, 43, 200, 150, __LINE__);
    Window.Command(CMD_SELECT_NONE);
    Drag(Window, 203, 152, 247, 180, 0);
    CheckSelection(Window, 200, 150, 250, 180, __LINE__);
    Window.Command(CMD_SNAP);
    ok(Window.Query(CMD_SNAP, &Enabled, &Checked) && Enabled && !Checked, "Snapping stays on\n");
    Window.Command(CMD_SELECT_NONE);
    Drag(Window, 52, 43, 197, 148, 0);
    CheckSelection(Window, 52, 43, 197, 148, __LINE__);
    Window.Command(CMD_SNAP);

    Window.Command(CMD_GRID);
    Window.Command(CMD_SELECT_NONE);
    Drag(Window, 48, 53, 103, 98, 0);
    CheckSelection(Window, 50, 50, 100, 100, __LINE__);
    Window.Command(CMD_GRID);

    Window.Command(CMD_FILL);
    Window.SetTool(Tool::Move);
    Drag(Window, 70, 70, 168, 73, 0);
    CheckSelection(Window, 150, 53, 200, 103, __LINE__);
    Drag(Window, 170, 70, 170, 118, 0);
    CheckSelection(Window, 150, 100, 200, 150, __LINE__);
    Window.Command(CMD_UNDO);
    Window.Command(CMD_UNDO);

    First = Doc->Position();
    Drag(Window, 200, 20, 230, 24, 0);
    ok_int(Sheet->Guides[0][0], 230);
    Drag(Window, 230, 20, -20, 24, 0);
    ok_int(Sheet->GuideCount[0], 1);
    ok_int(Sheet->Guides[0][0], 250);
    ok_int(Doc->Position(), First);
    Window.Command(CMD_GUIDE_CLEAR);
    ok_int(Sheet->GuideCount[0] + Sheet->GuideCount[1], 0);
    ok(Window.Query(CMD_GUIDE_CLEAR, &Enabled, &Checked) && !Enabled, "There is still a guide to clear\n");
    Window.Command(CMD_GUIDE_SELECTION);
    ok_int(Sheet->GuideCount[0], 2);
    ok_int(Sheet->Guides[0][1], 100);
    ok_int(Sheet->Guides[1][0], 50);
    Window.Command(CMD_GUIDE_SELECTION);
    ok_int(Sheet->GuideCount[0], 2);
    for (int i = 0; i < MaxGuides + 4; i++)
        Window.Command(CMD_GUIDE_FIRST);
    ok(Sheet->GuideCount[0] <= MaxGuides, "Too many guides\n");
    Window.Command(CMD_GUIDE_CLEAR);
    while (Doc->Position() > Start)
        Window.Command(CMD_UNDO);
}

static void
TestPattern(Studio &Window)
{
    Document *Doc = Window.Doc();
    int Start = Doc->Position();
    bool Enabled, Checked;

    ok(Window.Query(CMD_PATTERN_FILL, &Enabled, &Checked) && !Enabled, "There is a pattern already\n");
    Window.Command(CMD_DEFAULT_COLORS);
    Window.Command(CMD_SELECT_NONE);
    Window.Command(CMD_FILL_SECOND);
    Window.SetTool(Tool::SelectRect);
    Drag(Window, 20, 20, 23, 25, 0);
    Window.Command(CMD_FILL);
    Window.Command(CMD_SELECT_NONE);
    Drag(Window, 20, 20, 26, 25, 0);
    Window.Command(CMD_PATTERN_SET);
    ok(Window.Query(CMD_PATTERN_FILL, &Enabled, &Checked) && Enabled, "There is no pattern\n");
    Window.Command(CMD_SELECT_NONE);
    Drag(Window, 100, 100, 160, 140, 0);
    Window.Command(CMD_PATTERN_FILL);
    ok_int(Doc->StepName(Doc->Position() - 1), CMD_PATTERN_FILL);
    for (int x = 96; x < 166; x++)
    {
        Pixel Expected = x >= 100 && x < 160 && x % 6 < 3 ? 0xFF000000 : 0xFFFFFFFF;
        ok(At(Window, x, 120) == Expected, "Column %d is 0x%08x\n", x, At(Window, x, 120));
    }
    ok_hex(At(Window, 102, 99), 0xFFFFFFFF);
    ok_hex(At(Window, 102, 140), 0xFFFFFFFF);
    while (Doc->Position() > Start)
        Window.Command(CMD_UNDO);
}

static void
TestOwnTip(Studio &Window)
{
    Document *Doc = Window.Doc();
    int Start = Doc->Position();
    float Size = Window.Options().Size[0];

    Window.Command(CMD_DEFAULT_COLORS);
    Window.Command(CMD_SELECT_NONE);
    Window.Command(CMD_FILL_SECOND);
    Window.SetPreset(1);
    ok(!Window.Find(Part::Preset, BrushCount - 1), "There is an own tip already\n");
    Window.Command(CMD_TIP_SET);
    ok(!Window.Find(Part::Preset, BrushCount - 1), "A white picture makes a tip\n");
    ok_int(Window.Options().Preset, 1);
    Window.SetTool(Tool::SelectRect);
    Drag(Window, 20, 20, 24, 30, 0);
    Window.Command(CMD_FILL);
    Drag(Window, 30, 40, 10, 10, 0);
    Window.Command(CMD_TIP_SET);
    ok(Window.Find(Part::Preset, BrushCount - 1) != NULL, "There is no own tip\n");
    ok_int(Window.Options().Preset, BrushCount - 1);
    ok_int((int)Window.Options().Size[BrushCount - 1], 10);
    ok(Window.Options().Size[0] == Size, "Another brush changes its size\n");
    Window.Command(CMD_SELECT_NONE);
    Window.Options().Opacity[BrushCount - 1] = 100;
    Window.Options().Pressure = false;
    Drag(Window, 100, 100, 100, 100, 0);
    for (int y = 92; y < 108; y++)
    {
        for (int x = 92; x < 108; x++)
        {
            Pixel Expected = x >= 98 && x < 102 && y >= 95 && y < 105 ? 0xFF000000 : 0xFFFFFFFF;
            ok(At(Window, x, y) == Expected, "%d,%d is 0x%08x\n", x, y, At(Window, x, y));
        }
    }
    Window.Options().Pressure = true;
    Click(Window, Part::Preset, 0);
    ok_int(Window.Options().Preset, 0);
    while (Doc->Position() > Start)
        Window.Command(CMD_UNDO);
}

static void
TestQuickMask(Studio &Window)
{
    Document *Doc = Window.Doc();
    int Start = Doc->Position();
    bool Enabled, Checked;
    Pixel Before;

    Window.Command(CMD_DEFAULT_COLORS);
    Window.Command(CMD_SELECT_NONE);
    Before = At(Window, 60, 60);
    Window.SetTool(Tool::SelectRect);
    Drag(Window, 50, 50, 100, 100, 0);
    ok(Window.Key('Q', 0), "Q does nothing\n");
    ok(Window.Query(CMD_QUICK_MASK, &Enabled, &Checked) && Enabled && Checked, "The quick mask is not shown as on\n");
    ok(Window.Query(CMD_SELECT_NONE, &Enabled, &Checked) && !Enabled, "There is a selection inside the quick mask\n");
    ok_int(Doc->QuickMask()->Row(60)[60], 255);
    ok_int(Doc->QuickMask()->Row(40)[60], 0);
    Window.SetTool(Tool::Pencil);
    Drag(Window, 60, 60, 80, 60, 0);
    ok(Doc->QuickMask()->Row(60)[70] < 128, "The pencil does not reach the mask\n");
    ok_hex(At(Window, 60, 60), Before);
    Window.Command(CMD_FILL_SECOND);
    ok(Window.Key('Q', 0), "Q does nothing the second time\n");
    ok(!Doc->QuickMask() && !Doc->Selection(), "A white mask selects a part\n");
    ok(Window.Query(CMD_QUICK_MASK, &Enabled, &Checked) && !Checked, "The quick mask is still on\n");
    Window.Command(CMD_UNDO);
    Window.Command(CMD_UNDO);
    Window.Command(CMD_QUICK_MASK);
    ok(Doc->Selection() && Doc->Selection()->Row(60)[70] < 128 && Doc->Selection()->Row(90)[90] == 255,
       "The painted mask is not the selection\n");
    while (Doc->Position() > Start)
        Window.Command(CMD_UNDO);
}

static void
Type(Studio &Window, const char *Text)
{
    while (*Text)
        Window.Char((wchar_t)*Text++);
}

static void
TestTextLayers(Studio &Window)
{
    Document *Doc = Window.Doc(), *Read;
    int First = Doc->Position(), Start, Count = Doc->LayerCount(), Line, Second, Active = Doc->ActiveIndex();
    Pixel Color = Window.Options().Colors[0];
    const Wording *Words;
    List<uint8_t> Bytes;
    Pixel Under;

    Window.Command(CMD_SELECT_NONE);
    Start = Doc->Position();
    Under = At(Window, 105, 105);
    Window.SetTool(Tool::Text);
    Window.SetColor(0, 0xFF00FF00);
    Drag(Window, 100, 100, 100, 100, 0);
    ok(Window.Typing(), "The text tool does not type\n");
    Window.Key(KeyEscape, 0);
    ok(!Window.Typing() && Doc->LayerCount() == Count && Doc->Position() == Start && !Doc->CanRedo(),
       "A cancelled text leaves something\n");
    Drag(Window, 100, 100, 100, 100, 0);
    Type(Window, "  \n");
    Window.Key(KeyReturn, ModControl);
    ok(Doc->LayerCount() == Count && Doc->Position() == Start, "Blank text leaves something\n");

    Drag(Window, 100, 100, 100, 100, 0);
    Type(Window, "Hi you\nthere");
    Window.Key(KeyReturn, ModControl);
    ok_int(Doc->LayerCount(), Count + 1);
    ok_int(Doc->Position(), Start + 1);
    Words = Doc->ActiveLayer().Words;
    ok(Words != NULL, "The text is lost\n");
    if (!Words)
        return;
    ok_int(Words->Count, 12);
    ok_wstr(Doc->ActiveLayer().Name, L"Hi you");
    Line = ImageBounds(Doc->ActiveLayer().Pixels).Height();
    ok_hex(At(Window, 105, 105), 0xFF00FF00);
    ok(SaveLayers(Doc, &Bytes), "No file\n");
    Read = LoadLayers(Bytes.Data(), (size_t)Bytes.Count());
    ok(Read && Read->ActiveLayer().Words && Read->ActiveLayer().Words->Same(Words), "The file changes the text\n");
    delete Read;
    for (int i = 1; i < Bytes.Count(); i++)
        ok(!LoadLayers(Bytes.Data(), (size_t)i), "A file cut at %d opens\n", i);

    Window.SetColor(0, 0xFF0000FF);
    Window.Options().Opacity[BrushCount + (int)Tool::Text] = 50;
    Doc->Activate(0);
    Drag(Window, 105, 105, 105, 105, 0);
    ok(Window.Typing() && Doc->LayerCount() == Count + 1 && Doc->ActiveIndex() == Count, "The text does not open\n");
    ok_hex(Window.Options().Colors[0], 0xFF00FF00);
    ok_int(Window.Options().Opacity[BrushCount + (int)Tool::Text], 100);
    Window.Key(KeyReturn, ModControl);
    ok_int(Doc->Position(), Start + 1);
    Drag(Window, 105, 105, 105, 105, 0);
    for (int i = 0; i < 6; i++)
        Window.Char(KeyBack);
    Window.SetColor(0, 0xFF0000FF);
    Window.Key(KeyReturn, ModControl);
    ok_int(Doc->Position(), Start + 2);
    ok_hex(At(Window, 105, 105), 0xFF0000FF);
    Second = ImageBounds(Doc->ActiveLayer().Pixels).Height();
    ok(Second * 2 == Line, "The old text stays: %d and %d\n", Line, Second);
    Window.Command(CMD_UNDO);
    ok_hex(At(Window, 105, 105), 0xFF00FF00);
    ok_int(Doc->ActiveLayer().Words->Count, 12);
    Window.Command(CMD_REDO);
    ok_int(Doc->ActiveLayer().Words->Count, 6);

    Window.SetTool(Tool::Move);
    Drag(Window, 105, 105, 135, 115, ModControl);
    Words = Doc->ActiveLayer().Words;
    ok(Words && Words->X == 130 && Words->Y == 110, "The text does not move along\n");
    Doc->ResizeCanvas(MakeBox(10, 20, 300, 250));
    Words = Doc->ActiveLayer().Words;
    ok(Words && Words->X == 120 && Words->Y == 90, "The text does not follow the canvas\n");
    Window.Command(CMD_UNDO);
    Window.SetTool(Tool::Text);
    Drag(Window, 135, 115, 135, 115, 0);
    ok(Window.Typing(), "The moved text does not open\n");
    for (int i = 0; i < 6; i++)
        Window.Char(KeyBack);
    Window.Key(KeyReturn, ModControl);
    ok_int(Doc->LayerCount(), Count);
    Window.Command(CMD_UNDO);
    ok_int(Doc->LayerCount(), Count + 1);
    Window.Command(CMD_FILL);
    ok(!Doc->ActiveLayer().Words, "Painted text can still be edited\n");
    Window.Command(CMD_UNDO);
    ok(Doc->ActiveLayer().Words != NULL, "Undo does not bring the text back\n");
    Doc->FlipLayer(true);
    ok(!Doc->ActiveLayer().Words, "Mirrored text can still be edited\n");
    Window.Command(CMD_UNDO);
    Window.Command(CMD_LAYER_COPY);
    ok(Doc->ActiveLayer().Words != NULL, "The copy is no text\n");
    while (Doc->Position() > Start)
        Window.Command(CMD_UNDO);
    ok_hex(At(Window, 105, 105), Under);

    Window.SetTool(Tool::Shapes);
    Window.Command(CMD_LAYER_NEW);
    ok_int(Doc->Position(), Start + 1);
    Window.SetTool(Tool::Text);
    Drag(Window, 100, -70, 100, -70, 0);
    ok(Window.Typing(), "Text cannot start beside the picture\n");
    Window.Char('a');
    Window.Key(KeyReturn, ModControl);
    ok_int(Doc->Position(), Start + 2);
    ok(Doc->ActiveLayer().Words != NULL, "The text beside the picture is lost\n");
    Window.Command(CMD_UNDO);
    ok_int(Doc->LayerCount(), Count + 1);
    Window.Command(CMD_UNDO);
    ok_int(Doc->LayerCount(), Count);
    while (Doc->Position() > First)
        Window.Command(CMD_UNDO);
    Doc->Activate(Active);
    Window.SetColor(0, Color);
}

static void
TestLiveEffects(Studio &Window)
{
    Document *Doc = Window.Doc();
    int First = Doc->Position(), Count = Doc->LayerCount(), Active = Doc->ActiveIndex(), Start;
    Pixel Color = Window.Options().Colors[0], Under;
    LayerLook Look;
    Tuning Values;

    Window.Command(CMD_SELECT_NONE);
    Under = At(Window, 105, 105);
    Window.SetTool(Tool::Text);
    Window.SetColor(0, 0xFF00FF00);
    Drag(Window, 100, 100, 100, 100, 0);
    Type(Window, "a");
    Window.Key(KeyReturn, ModControl);
    Start = Doc->Position();
    Window.SetColor(0, 0xFFFF0000);
    ok(!Window.StartEffect(Effect::ColorOverlay, false, &Values), "A layer effect opens alone\n");
    DefaultTuning(Effect::ColorOverlay, 0xFFFF0000, 0, &Values);
    ok(Window.StartLook(&Look), "The style does not open\n");
    Look.Styles[StyleSlot(Effect::ColorOverlay)] = ToStyle(Values);
    Look.Opacity = 128;
    Window.TryLook(Look, true);
    ok(At(Window, 105, 105) != 0xFF00FF00 && At(Window, 105, 105) != 0xFFFF0000, "No preview\n");
    ok(!Window.EndEffect(Values, true), "The style ends as a filter\n");
    ok(Window.StartLook(&Look), "The style does not open again\n");
    ok(!Look.Styles[StyleSlot(Effect::ColorOverlay)].On && Look.Opacity == 255, "The preview stays\n");
    ok_hex(At(Window, 105, 105), 0xFF00FF00);
    ok_int(Doc->Position(), Start);
    Look.Styles[StyleSlot(Effect::ColorOverlay)] = ToStyle(Values);
    Window.TryLook(Look, true);
    ok_hex(At(Window, 105, 105), 0xFFFF0000);
    Window.TryLook(Look, false);
    ok_hex(At(Window, 105, 105), 0xFF00FF00);
    Window.TryLook(Look, true);
    ok(Window.EndLook(Look, false), "The style does not close\n");
    ok(!Window.EndLook(Look, true), "The style closes twice\n");
    ok_hex(At(Window, 105, 105), 0xFF00FF00);
    ok_int(Doc->Position(), Start);
    ok(Window.StartLook(&Look), "The style does not open\n");
    ok(!Look.Styles[StyleSlot(Effect::ColorOverlay)].On, "The dropped effect is back\n");
    Look.Styles[StyleSlot(Effect::ColorOverlay)] = ToStyle(Values);
    Look.Mode = Blend::Through;
    ok(!Doc->SetLook(Look), "A layer passes through\n");
    Look.Mode = Blend::Darken;
    Look.Fill = 200;
    ok(Window.EndLook(Look, true), "The style is not kept\n");
    ok(Doc->ActiveLayer().Mode == Blend::Darken && Doc->ActiveLayer().Fill == 200, "The blending is not kept\n");
    ok_int(Doc->Position(), Start + 1);
    Window.StartLook(&Look);
    Look.Mode = Blend::Normal;
    Look.Fill = 255;
    ok(Window.EndLook(Look, true), "The style is not kept\n");
    ok_hex(At(Window, 105, 105), 0xFFFF0000);
    ok_int(Doc->Position(), Start + 2);
    ok_int(Doc->LayerCount(), Count + 1);
    ok(Window.StartLook(&Look), "The style does not open again\n");
    ok(Window.EndLook(Look, true), "The style does not close\n");
    ok_int(Doc->Position(), Start + 2);

    Window.SetTool(Tool::Text);
    Drag(Window, 105, 105, 105, 105, 0);
    Type(Window, "b");
    Window.Key(KeyReturn, ModControl);
    ok(Doc->ActiveLayer().Words && Doc->ActiveLayer().Words->Count == 2 && HasStyles(Doc->ActiveLayer()),
       "The text loses its effect\n");
    ok_hex(At(Window, 105 + (int)Window.Options().FontSize / 2, 105), 0xFFFF0000);
    ok(Window.Command(CMD_STYLE_LAYERS), "No layers\n");
    ok_int(Doc->LayerCount(), Count + 2);
    ok_hex(At(Window, 105, 105), 0xFFFF0000);
    Window.Command(CMD_UNDO);
    ok(Window.Command(CMD_STYLE_CLEAR), "The effect stays\n");
    ok_hex(At(Window, 105, 105), 0xFF00FF00);
    Window.Command(CMD_LAYER_GROUP);
    ok(Window.StartLook(&Look), "A group has no style\n");
    Look.Styles[StyleSlot(Effect::Shadow)].On = true;
    Look.Opacity = 100;
    ok(Window.EndLook(Look, true), "The style does not close\n");
    ok(!HasStyles(Doc->ActiveLayer()) && Doc->ActiveLayer().Opacity == 100, "A group takes an effect\n");
    while (Doc->Position() > First)
        Window.Command(CMD_UNDO);
    ok_hex(At(Window, 105, 105), Under);
    Doc->Activate(Active);
    Window.SetColor(0, Color);
}

static void
TestGroupMove(Studio &Window)
{
    Document *Doc = Window.Doc();
    int First = Doc->Position(), Active = Doc->ActiveIndex(), Start;
    Pixel Under, Color = Window.Options().Colors[0];

    Window.Command(CMD_SELECT_NONE);
    Under = At(Window, 100, 105);
    Window.SetTool(Tool::Text);
    Window.SetColor(0, 0xFF00FF00);
    Drag(Window, 100, 100, 100, 100, 0);
    Type(Window, "a");
    Window.Key(KeyReturn, ModControl);
    Window.Command(CMD_LAYER_GROUP);
    Window.Command(CMD_SELECT_NONE);
    ok(Doc->ActiveLayer().Group, "No group\n");
    Start = Doc->Position();
    ok_int(Doc->GroupBox().Left, 100);
    ok_int(Doc->GroupBox().Top, 100);
    Window.SetTool(Tool::Move);
    Drag(Window, 105, 105, 145, 115, ModControl);
    ok_int(Doc->Position(), Start + 1);
    ok_int(Doc->GroupBox().Left, 140);
    ok_int(Doc->GroupBox().Top, 110);
    ok_hex(At(Window, 100, 105), Under);
    ok_hex(At(Window, 145, 115), 0xFF00FF00);
    ok(Doc->LayerAt(Doc->ActiveIndex() - 1).Words && Doc->LayerAt(Doc->ActiveIndex() - 1).Words->X == 140,
       "The text does not move along\n");
    Window.Key(KeyRight, 0);
    ok_int(Doc->GroupBox().Left, 141);
    Window.Command(CMD_UNDO);
    Window.Command(CMD_UNDO);
    ok_int(Doc->GroupBox().Left, 100);
    Drag(Window, 105, 105, 105, 105, 0);
    ok_int(Doc->Position(), Start);
    Window.PointerDown(Window.ToScreen(105, 105).X, Window.ToScreen(105, 105).Y, 0, 0, 1);
    Window.PointerMove(Window.ToScreen(150, 150).X, Window.ToScreen(150, 150).Y, 0, 1);
    Window.Key(KeyEscape, 0);
    ok(!Window.Tracking(), "The move does not stop\n");
    ok_int(Doc->Position(), Start);

    Mask *Half = Mask::Create(Doc->Width(), Doc->Height());
    if (Half)
    {
        for (int y = 0; y < Half->Height; y++)
            memset(Half->Row(y), 255, 108);
        Doc->Select(Half, Combine::Replace);
        Doc->AddCover(false);
        Window.Command(CMD_SELECT_NONE);
        ok_hex(At(Window, 112, 105), Under);
        Drag(Window, 105, 105, 125, 105, ModControl);
        ok_hex(At(Window, 121, 105), 0xFF00FF00);
        ok_hex(At(Window, 132, 105), Under);
        ok_int(Doc->ActiveLayer().Cover->Row(5)[0], 255);
        ok_int(Doc->ActiveLayer().Cover->Row(5)[127], 255);
        ok_int(Doc->ActiveLayer().Cover->Row(5)[128], 0);
    }
    while (Doc->Position() > First)
        Window.Command(CMD_UNDO);
    Doc->Activate(Active);
    Window.SetColor(0, Color);
}

static void
DragRow(Studio &Window, int From, int To, float Part)
{
    const Control *Row = Window.Find(Part::LayerRow, From), *Target = Window.Find(Part::LayerRow, To);
    float x, y, End;

    ok(Row && Target, "Row %d or %d is missing\n", From, To);
    if (!Row || !Target)
        return;
    x = Row->Area.Left + 150.0f;
    y = Row->Area.Top + 10.0f;
    End = Target->Area.Top + Part * Target->Area.Height();
    Window.PointerDown(x, y, 0, 0, 1);
    Window.PointerMove(x, y + 20, 0, 1);
    Window.PointerMove(x, End, 0, 1);
    Window.PointerUp(x, End, 0);
}

static void
TestLayerGroups(Studio &Window)
{
    Document *Doc = Window.Doc();
    int Start = Doc->Position(), Left;
    bool Enabled, Checked;

    ok(Window.Query(CMD_BLEND_FIRST + (int)Blend::Through, &Enabled, &Checked) && !Enabled,
       "A layer can pass through\n");
    Window.Command(CMD_LAYER_NEW);
    Window.Command(CMD_LAYER_NEW);
    Window.Command(CMD_LAYER_GROUP);
    ok_int(Doc->LayerCount(), 4);
    ok_int(Doc->ActiveIndex(), 3);
    ok(Doc->ActiveLayer().Group, "The new layer is no group\n");
    ok(Window.Query(CMD_BLEND_FIRST + (int)Blend::Through, &Enabled, &Checked) && Enabled && Checked,
       "The group does not pass through\n");
    DragRow(Window, 1, 3, 0.9f);
    ok_int(Doc->LayerAt(1).Depth, 1);
    ok_int(Doc->LayerAt(2).Depth, 1);
    ok_int(Doc->ActiveIndex(), 2);
    Left = Window.Find(Part::LayerFold, 3)->Area.Left;
    ok(!Window.Find(Part::LayerFold, 2), "A layer can be folded\n");
    Click(Window, Part::LayerFold, 3);
    ok(Doc->LayerAt(3).Closed && Doc->ActiveIndex() == 3, "The group is not closed\n");
    ok(!Window.Find(Part::LayerRow, 2) && !Window.Find(Part::LayerRow, 1), "The layers of a closed group show\n");
    ok(Window.Find(Part::LayerRow, 0) &&
       Window.Find(Part::LayerRow, 0)->Area.Top - Window.Find(Part::LayerRow, 3)->Area.Top == RowHeight,
       "The rows are apart\n");
    DragRow(Window, 0, 3, 0.1f);
    ok_int(Doc->ActiveIndex(), 3);
    ok(Doc->LayerAt(2).Group && Doc->LayerAt(3).Depth == 0, "The layer is not above the closed group\n");
    Window.Command(CMD_UNDO);
    Click(Window, Part::LayerFold, 3);
    ok(Window.Find(Part::LayerRow, 1) != NULL, "The group stays closed\n");
    DragRow(Window, 1, 0, 0.1f);
    ok_int(Doc->LayerAt(1).Depth, 0);
    ok_int(Doc->LayerAt(2).Depth, 1);
    Window.Command(CMD_UNDO);
    Click(Window, Part::LayerRow, 3);
    Window.Command(CMD_MASK_SHOW);
    ok_int(Window.Find(Part::LayerMask, 3)->Area.Left, Left + 40);
    Window.SetTool(Tool::Brush);
    Window.Command(CMD_LAYER_UNGROUP);
    ok_int(Doc->LayerCount(), 3);
    ok_int(Doc->LayerAt(1).Depth + Doc->LayerAt(2).Depth, 0);
    ok(Window.Query(CMD_LAYER_UNGROUP, &Enabled, &Checked) && !Enabled, "There is one more group\n");
    while (Doc->Position() > Start)
        Window.Command(CMD_UNDO);
}

static void
TestTransform(Studio &Window)
{
    Document *Doc = Window.Doc();

    Window.Command(CMD_TRANSFORM);
    ok(Window.Transforming(), "No transform\n");
    Drag(Window, 60, 60, 100, 100, 0);
    Window.Key(KeyEscape, 0);
    ok(!Window.Transforming(), "The transform does not stop\n");
    ok_hex(At(Window, 90, 90), 0xFFFFFFFF);
    Window.Command(CMD_TRANSFORM);
    Drag(Window, 60, 60, 100, 100, 0);
    Window.Key(KeyReturn, 0);
    ok_hex(At(Window, 90, 90), 0xFFFF0000);
    ok_hex(At(Window, 105, 105), 0xFFFFFFFF);
    ok(Doc->Selection() && Doc->Selection()->Row(90)[90] == 255 && !Doc->Selection()->Row(105)[105],
       "The selection stays behind\n");
    Window.Command(CMD_UNDO);
    ok_hex(At(Window, 90, 90), 0xFFFFFFFF);
    ok_hex(At(Window, 30, 30), 0xFFFF0000);
    Window.Command(CMD_TRANSFORM);
    Window.Key(KeyRight, ModShift);
    Window.Key(KeyReturn, 0);
    ok_hex(At(Window, 25, 30), 0);
    ok_hex(At(Window, 65, 30), 0xFFFF0000);
    Window.Command(CMD_UNDO);

    Window.Command(CMD_LAYER_CUT);
    ok_int(Doc->ActiveIndex(), 1);
    Window.Command(CMD_SELECT_NONE);
    Window.Command(CMD_LAYER_LOCK);
    Window.SetTool(Tool::Move);
    Drag(Window, 30, 30, 130, 30, 0);
    ok_hex(Doc->ActiveLayer().Pixels->Row(30)[130], 0xFFFF0000);
    ok_hex(Doc->ActiveLayer().Pixels->Row(30)[30], 0);
    Window.Command(CMD_TRANSFORM);
    Window.Key(KeyDown, ModShift);
    Window.Key(KeyReturn, 0);
    ok_hex(Doc->ActiveLayer().Pixels->Row(65)[130], 0xFFFF0000);
    ok_hex(Doc->ActiveLayer().Pixels->Row(25)[130], 0);
    Window.Command(CMD_UNDO);
    Window.Command(CMD_UNDO);
    ok_hex(Doc->ActiveLayer().Pixels->Row(30)[30], 0xFFFF0000);
    Window.Command(CMD_FILL);
    ok_hex(Doc->ActiveLayer().Pixels->Row(90)[90], 0);
    while (Doc->LayerCount() > 1)
        Window.Command(CMD_UNDO);
    Window.Command(CMD_SELECT_NONE);
}

static void
TestEffects(Studio &Window)
{
    Document *Doc = Window.Doc();
    Tuning Values;
    int Layers = Doc->LayerCount();

    while (Doc->CanRedo())
        Doc->DropRedo();
    ok(Window.StartEffect(Effect::Threshold, false, &Values), "No effect\n");
    Window.TryEffect(Values, true);
    ok_hex(At(Window, 30, 30), 0xFF000000);
    ok(Window.Command(CMD_SELECT_ALL) && !Doc->Selection(), "Commands run during an effect\n");
    Window.EndEffect(Values, false);
    ok_hex(At(Window, 30, 30), 0xFFFF0000);
    ok(Window.StartEffect(Effect::Threshold, false, &Values), "No effect\n");
    ok(Window.EndEffect(Values, true), "The effect fails\n");
    ok_hex(At(Window, 30, 30), 0xFF000000);
    Window.Command(CMD_UNDO);
    ok_hex(At(Window, 30, 30), 0xFFFF0000);
    ok(!Window.StartEffect(Effect::Invert, true, &Values), "A plain layer has an adjustment\n");

    DefaultTuning(Effect::Threshold, 0, 0, &Values);
    ok(Window.AddAdjustment(Values), "No adjustment layer\n");
    ok_int(Doc->LayerCount(), Layers + 1);
    ok_hex(At(Window, 30, 30), 0xFF000000);
    ok(Window.Find(Part::LayerMask, Doc->ActiveIndex()) != NULL, "The layer shows no mask\n");
    ok(Window.StartEffect(Effect::None, true, &Values), "The adjustment does not open\n");
    Values.Values[0] = 10;
    Window.TryEffect(Values, true);
    ok_hex(At(Window, 30, 30), 0xFFFFFFFF);
    ok(Window.EndEffect(Values, true), "The adjustment is not kept\n");
    ok_hex(At(Window, 30, 30), 0xFFFFFFFF);
    Window.Command(CMD_UNDO);
    ok_hex(At(Window, 30, 30), 0xFF000000);
    Window.DropAdjustment();
    ok_int(Doc->LayerCount(), Layers);
    ok(!Doc->CanRedo(), "A dropped adjustment can come back\n");

    ok(Window.StartEffect(Effect::ColorRange, false, &Values), "No color range\n");
    Values.Values[FirstColor] = (int)0xFFFF0000;
    Window.TryEffect(Values, true);
    ok(!Doc->Selection(), "Trying a selection changes it\n");
    ok(Window.EndEffect(Values, true), "No selection\n");
    ok(Doc->Selection() && Doc->Selection()->Row(30)[30] == 255 && !Doc->Selection()->Row(90)[90],
       "Wrong color range\n");
    Window.Command(CMD_SELECT_NONE);
}

static void
TestStudioLowMemory()
{
    FakeDevice Screen;

    for (int Turn = 0; Turn < 30; Turn++)
    {
        int Which = Turn / 2;
        bool Hit = true;
        RefuseOnce = Turn & 1;
        for (long Limit = 1; Hit && Limit < 500; Limit++)
        {
            Studio Window(&Screen);
            Window.Resize(1280, 800, 1);
            Window.AddTab(Document::Create(60, 40, L"Background", true), L"", NULL);
            Window.SetColor(0, 0xFFFF0000);
            Window.SetTool(Tool::SelectRect);
            Drag(Window, 5, 5, 25, 25, 0);
            Window.Command(CMD_FILL);
            Refusals = 0;
            AllocationsLeft = Limit;
            switch (Which)
            {
                case 0:
                    Window.SetTool(Tool::Move);
                    Window.Key(KeyRight, 0);
                    break;
                case 1:
                    Window.SetTool(Tool::Move);
                    Drag(Window, 10, 10, 200, 200, 0);
                    break;
                case 2:
                    Window.Command(CMD_TRANSFORM);
                    Drag(Window, 25, 25, 35, 38, 0);
                    Window.Key(KeyReturn, 0);
                    break;
                case 3:
                    Window.SetTool(Tool::SelectPolygon);
                    Drag(Window, 1, 1, 1, 1, 0);
                    Drag(Window, 30, 1, 30, 1, 0);
                    Drag(Window, 30, 30, 30, 30, 0);
                    Window.Key(KeyReturn, 0);
                    break;
                case 4:
                    Window.SetTool(Tool::Smudge);
                    Drag(Window, 10, 10, 40, 30, 0);
                    break;
                case 5:
                    Window.SetTool(Tool::Gradient);
                    Drag(Window, 10, 10, 40, 30, 0);
                    break;
                case 6:
                    Window.ResizeImage(90, 20, Sampling::Sharp);
                    break;
                case 11:
                    Window.Command(CMD_CUTOUT);
                    break;
                case 12:
                    Window.Command(CMD_SMART_FILL);
                    break;
                case 13:
                    Window.Command(CMD_SELECT_SUBJECT);
                    break;
                case 14:
                    Window.SetTool(Tool::SelectMagnet);
                    Drag(Window, 1, 1, 1, 1, 0);
                    Drag(Window, 30, 1, 30, 1, 0);
                    Drag(Window, 30, 30, 30, 30, 0);
                    Window.Key(KeyReturn, 0);
                    break;
                case 9:
                    Window.Command(CMD_LAYER_GROUP);
                    if (Window.Doc()->ActiveLayer().Group)
                        Window.Doc()->MoveGroup(3, 3);
                    break;
                case 7:
                case 8:
                    Window.SetTool(Tool::Text);
                    Drag(Window, 30, 5, 30, 5, 0);
                    Type(Window, "ab");
                    Window.Key(KeyReturn, ModControl);
                    if (Which == 8)
                    {
                        Drag(Window, 32, 8, 32, 8, 0);
                        Type(Window, "c");
                        Window.Key(KeyReturn, ModControl);
                    }
                    for (int i = 0; i < Window.Doc()->LayerCount(); i++)
                        ok(!RefuseOnce || i == 0 || Window.Doc()->LayerAt(i).Words, "An empty layer stays at block %d\n",
                           (int)Limit);
                    break;
                default:
                {
                    Tuning Values;
                    if (Window.StartEffect(Effect::GaussianBlur, false, &Values))
                    {
                        Window.TryEffect(Values, true);
                        Window.EndEffect(Values, true);
                    }
                    break;
                }
            }
            Hit = Refusals != 0;
            AllocationsLeft = NeverFail;
            ok(!Window.Tracking() && !Window.Transforming() && !Window.Doc()->Editing(),
               "Work %d hangs at block %d\n", Which, (int)Limit);
            if (Which == 2)
                ok(At(Window, 10, 10) == 0xFFFF0000, "The picture is lost at block %d\n", (int)Limit);
            while (Window.Doc()->CanUndo())
                Window.Doc()->Undo();
            ok_hex(At(Window, 10, 10), 0xFFFFFFFF);
        }
        ok(!Hit, "Work %d never ends\n", Which);
    }
    RefuseOnce = false;
}

static void
TestView(Studio &Window)
{
    for (int Angle = 0; Angle < 24; Angle++)
    {
        Point Screen = Window.ToScreen(12.5f, 30.25f), Back = Window.ToDocument(Screen.X, Screen.Y);
        ok(fabsf(Back.X - 12.5f) < 0.05f && fabsf(Back.Y - 30.25f) < 0.05f, "Turn %d loses the point\n", Angle);
        Window.Command(CMD_ROTATE_RIGHT);
    }
    ok_int((int)Window.At(Window.CurrentTab())->Look.Angle, 0);
    Window.Command(CMD_ZOOM_FULL);
    ok(Window.At(Window.CurrentTab())->Look.Zoom == 1.0f, "Wrong zoom\n");
    Point Anchor = Window.ToDocument(500, 400);
    Window.Wheel(500, 400, 3, ModControl, false);
    Point After = Window.ToDocument(500, 400);
    ok(fabsf(Anchor.X - After.X) < 0.75f && fabsf(Anchor.Y - After.Y) < 0.75f, "The zoom moves the picture\n");
}

static void
TestPaint(Studio &Window)
{
    Image *Screen = Image::Create(1280, 800);
    Surface Target;
    const Control *Tool;
    bool Covered = true;

    if (!Screen)
    {
        skip("No memory\n");
        return;
    }
    Tool = Window.Find(Part::Tool, (int)Window.CurrentTool());
    Target.Data = Screen->Data;
    Target.Width = 1280;
    Target.Height = 800;
    Window.Paint(Target, Screen->Bounds());
    for (size_t i = 0; i < Screen->Bytes() / sizeof(Pixel); i++)
        Covered = Covered && AlphaOf(Screen->Data[i]) == 255;
    ok(Covered, "Part of the window is not painted\n");
    ok_hex(Screen->Row(5)[900], 0xFF1C2028);
    ok_hex(Screen->Row(500)[4], 0xFF1C2028);
    ok_hex(Screen->Row(90)[88], 0xFF13161C);
    ok_hex(Screen->Row(Tool->Area.Top + 4)[Tool->Area.Left + 12], 0xFF11416A);
    Window.SetTheme(0xFF402010, 0xFF00FF00);
    Window.Paint(Target, Screen->Bounds());
    ok_hex(Screen->Row(500)[4], 0xFF402010);
    ok_hex(Screen->Row(90)[88], 0xFF2C160B);
    ok_hex(Screen->Row(Tool->Area.Top + 4)[Tool->Area.Left + 12], 0xFF277409);
    Window.SetTheme(0xFF1C2028, 0xFF0078D7);
    Screen->Release();
}

static void
Slide(Studio &Window, Part Id, int Index, float By, bool Drop)
{
    const Control *Found = Window.Find(Id, Index);
    float x, y;

    ok(Found != NULL, "Control %d %d is missing\n", (int)Id, Index);
    if (!Found)
        return;
    x = Found->Area.Right - 5.0f;
    y = (Found->Area.Top + Found->Area.Bottom) / 2.0f;
    Window.PointerDown(x, y, 0, 0, 1);
    Window.PointerMove(x + By / 2, y, 0, 1);
    Window.PointerMove(x + By, y, 0, 1);
    if (Drop)
        Window.PointerUp(x + By, y, 0);
}

static Mask *
Block(const Document *Doc, const Box &Area)
{
    Mask *Result = Mask::Create(Doc->Width(), Doc->Height());

    for (int y = Area.Top; Result && y < Area.Bottom; y++)
        memset(Result->Row(y) + Area.Left, 255, (size_t)Area.Width());
    return Result;
}

static void
Hover(Studio &Window, float X, float Y)
{
    Point At = Window.ToScreen(X, Y);
    Window.PointerMove(At.X, At.Y, 0, 1);
}

static void
TestMagnet(Studio &Window)
{
    static const float Corners[][2] = { { 153, 104 }, { 260, 102 }, { 283, 160 }, { 277, 226 }, { 200, 233 }, { 148, 200 } };
    Document *Doc = Window.Doc();
    int Start = Doc->Position(), Wrong = 0;
    const Mask *Picked;

    Window.Command(CMD_SELECT_NONE);
    Window.Command(CMD_LAYER_NEW);
    Doc->Select(Block(Doc, MakeBox(150, 100, 280, 230)), Combine::Replace);
    Doc->Fill(0xFF204060, NULL);
    Doc->Deselect();
    Window.SetTool(Tool::SelectMagnet);
    ok_int((int)Window.CurrentTool(), (int)Tool::SelectMagnet);
    for (int i = 0; i < 6; i++)
    {
        Hover(Window, Corners[i][0], Corners[i][1]);
        Drag(Window, Corners[i][0], Corners[i][1], Corners[i][0], Corners[i][1], 0);
        ok(!Doc->Selection(), "The path closes at point %d\n", i);
    }
    Hover(Window, 60, 60);
    Drag(Window, 60, 60, 60, 60, 0);
    Window.Key(KeyBack, 0);
    Window.Key(KeyBack, 0);
    Hover(Window, 153, 170);
    Window.Key(KeyReturn, 0);
    Picked = Doc->Selection();
    ok(Picked != NULL, "No selection\n");
    for (int y = 0; Picked && y < Doc->Height(); y++)
    {
        for (int x = 0; x < Doc->Width(); x++)
            Wrong += Picked->Row(y)[x] != (x >= 150 && x < 280 && y >= 100 && y < 230 ? 255 : 0);
    }
    ok(!Wrong, "%d pixels are wrong\n", Wrong);
    Window.Command(CMD_SELECT_NONE);

    Drag(Window, 150, 100, 150, 100, 0);
    Hover(Window, 280, 230);
    Window.Key(KeyEscape, 0);
    ok(!Doc->Selection(), "Escape selects\n");
    Hover(Window, 200, 100);
    Window.Key(KeyReturn, 0);
    ok(!Doc->Selection(), "Escape keeps the path\n");
    Drag(Window, 150, 100, 150, 100, 0);
    Window.Key(KeyBack, 0);
    Window.Key(KeyReturn, 0);
    ok(!Doc->Selection(), "The last point stays\n");
    Window.SetTool(Tool::SelectFree);
    while (Doc->Position() > Start)
        Window.Command(CMD_UNDO);
}

static Image *
Scene(int Width, int Height, float X, float Y, float Radius)
{
    Image *Picture = Image::Create(Width, Height);

    for (int i = 0; Picture && i < Width * Height; i++)
    {
        int Column = i % Width, Row = i / Width, Grain = (Column * 7 + Row * 13) % 5;
        float Inside = Clamp(Radius + 0.5f - hypotf(Column + 0.5f - X, Row + 0.5f - Y), 0.0f, 1.0f);
        Pixel Sky = MakePixel(255, 90 + 60 * Row / Height + Grain, 150 + Grain, 220 + Grain);
        Pixel Ball = (Column / 8 + Row / 8) & 1 ? MakePixel(255, 200, 60 + Grain, 40) : MakePixel(255, 240, 200 + Grain, 80);
        Picture->Data[i] = Mix(Sky, Ball, (unsigned)Round(Inside * 255));
    }
    return Picture;
}

static void
CheckBall(const Mask *Found, float X, float Y, float Radius, const char *What)
{
    int Wrong = 0;

    ok(Found != NULL, "%s: no mask\n", What);
    for (int i = 0; Found && i < Found->Width * Found->Height; i++)
    {
        float Far = hypotf(i % Found->Width + 0.5f - X, i / Found->Width + 0.5f - Y) - Radius;
        if (fabsf(Far) > 1.5f)
            Wrong += Found->Data[i] != (Far < 0 ? 255 : 0);
    }
    ok(!Wrong, "%s: %d pixels are wrong\n", What, Wrong);
}

static void
TestSubject()
{
    FakeDevice Screen;
    Studio Window(&Screen);
    Document *Doc;
    int Start, Wrong = 0;
    Pixel Before;

    Window.Resize(1280, 800, 1);
    Window.AddTab(Document::FromImage(Scene(600, 400, 280, 210, 90), L"Ball"), L"", NULL);
    Doc = Window.Doc();
    ok(Window.Command(CMD_SELECT_SUBJECT), "No subject\n");
    CheckBall(Doc->Selection(), 280, 210, 90, "Subject");
    Window.Command(CMD_SELECT_NONE);

    Start = Doc->Position();
    Before = Doc->ActiveLayer().Pixels->Row(5)[5];
    ok(Window.Command(CMD_CUTOUT), "The background stays\n");
    ok_int(Doc->Position(), Start + 1);
    CheckBall(Doc->ActiveLayer().Cover, 280, 210, 90, "Background");
    ok_hex(Doc->Flat()->Row(5)[5], 0);
    ok_hex(Doc->ActiveLayer().Pixels->Row(5)[5], Before);
    ok(!Doc->OnCover(), "The next stroke lands on the mask\n");
    Window.Command(CMD_UNDO);
    ok(!Doc->ActiveLayer().Cover, "The mask stays\n");
    ok_hex(Doc->Flat()->Row(5)[5], Before);

    Doc->Select(Block(Doc, MakeBox(170, 100, 390, 320)), Combine::Replace);
    ok(Window.Command(CMD_CUTOUT), "The background stays\n");
    CheckBall(Doc->ActiveLayer().Cover, 280, 210, 90, "Rough selection");
    while (Doc->CanUndo())
        Doc->Undo();
    Doc->Select(Block(Doc, MakeBox(280, 0, 600, 400)), Combine::Replace);
    Window.Command(CMD_MASK_SHOW);
    Window.Command(CMD_SELECT_NONE);
    ok(Window.Command(CMD_CUTOUT), "The background stays\n");
    ok_int(Doc->ActiveLayer().Cover->Row(210)[270], 0);
    ok_int(Doc->ActiveLayer().Cover->Row(210)[300], 255);
    ok_int(Doc->ActiveLayer().Cover->Row(10)[300], 0);
    while (Doc->CanUndo())
        Doc->Undo();

    Doc->Select(Block(Doc, MakeBox(185, 115, 375, 305)), Combine::Replace);
    Start = Doc->Position();
    ok(Window.Command(CMD_SMART_FILL), "The hole stays\n");
    ok_int(Doc->Position(), Start + 1);
    for (int y = 0; y < 400; y++)
    {
        for (int x = 0; x < 600; x++)
        {
            Pixel Now = Doc->Flat()->Row(y)[x];
            Wrong += abs((int)RedOf(Now) - (92 + 60 * y / 400)) > 12 || abs((int)GreenOf(Now) - 152) > 6 ||
                     abs((int)BlueOf(Now) - 222) > 6;
        }
    }
    ok(!Wrong, "%d pixels do not match the sky\n", Wrong);
    Window.Command(CMD_UNDO);
    ok(RedOf(Doc->Flat()->Row(210)[280]) >= 200, "The ball is lost\n");
    Doc->SelectAll();
    Start = Doc->Position();
    ok(Window.Command(CMD_SMART_FILL), "A whole selection is an error\n");
    ok_int(Doc->Position(), Start);
    ok(!Doc->Editing(), "The fill does not end\n");

    Window.AddTab(Document::Create(200, 100, L"Background", true), L"", NULL);
    Doc = Window.Doc();
    ok(Window.Command(CMD_SELECT_SUBJECT), "An empty picture is an error\n");
    ok(!Doc->Selection() && !Doc->Position(), "An empty picture has a subject\n");
    ok(Window.Command(CMD_CUTOUT) && !Doc->ActiveLayer().Cover, "An empty picture loses its background\n");
}

static void
TestStripes()
{
    FakeDevice Screen;
    Studio Window(&Screen);
    Image *Picture = Image::Create(240, 160);
    Document *Doc;
    int Wrong = 0;

    for (int i = 0; i < 240 * 160; i++)
        Picture->Data[i] = (i % 240) / 6 & 1 ? 0xFF203040 : 0xFFE0D0B0;
    Window.Resize(1280, 800, 1);
    Window.AddTab(Document::FromImage(Picture, L"Stripes"), L"", NULL);
    Doc = Window.Doc();
    Doc->Select(Block(Doc, MakeBox(90, 50, 150, 110)), Combine::Replace);
    Doc->Fill(0xFFFF0000, NULL);
    ok(Window.Command(CMD_SMART_FILL), "The hole stays\n");
    for (int i = 0; i < 240 * 160; i++)
        Wrong += Doc->Flat()->Data[i] != ((i % 240) / 6 & 1 ? 0xFF203040 : 0xFFE0D0B0);
    ok(!Wrong, "%d pixels break the stripes\n", Wrong);
}

static void
TestNumbers(Studio &Window)
{
    static const Part Buttons[] = { Part::LayerAdjust, Part::LayerMode };
    static const int Menus[] = { IDM_ADJUST, IDM_BLEND };
    const int Opacity = (int)Field::LayerOpacity;
    Document *Doc = Window.Doc();
    int Start = Doc->Position(), Before;
    const Control *Found;

    Window.Command(CMD_LAYER_NEW);
    Window.SetTool(Tool::Move);
    Before = Doc->Position();
    Slide(Window, Part::Field, Opacity, -100, false);
    ok_int(Doc->ActiveLayer().Opacity, 128);
    ok_int(Doc->Position(), Before);
    ok(!Window.Command(CMD_LAYER_NEW) || Doc->Position() == Before, "A command runs during a drag\n");
    Window.PointerCancel();
    ok_int(Doc->ActiveLayer().Opacity, 255);
    ok_int(Doc->Position(), Before);
    Slide(Window, Part::Field, Opacity, -100, true);
    ok_int(Doc->ActiveLayer().Opacity, 128);
    ok_int(Doc->Position(), Before + 1);
    ok_int(Window.FieldValue(Field::LayerOpacity), 50);
    FakeDevice::LastField = -1;
    Click(Window, Part::Field, Opacity);
    ok_int(FakeDevice::LastField, Opacity);
    ok_int(FakeDevice::LastNumber, 50);
    Window.EnterField(Field::LayerOpacity, 50);
    ok_int(Doc->Position(), Before + 1);
    Window.EnterField(Field::LayerOpacity, 700);
    ok_int(Doc->ActiveLayer().Opacity, 255);
    ok_int(Doc->Position(), Before + 2);
    Window.Command(CMD_UNDO);
    ok_int(Doc->ActiveLayer().Opacity, 128);
    Window.Command(CMD_UNDO);
    ok_int(Doc->ActiveLayer().Opacity, 255);
    for (int i = 0; i < 2; i++)
    {
        LastMenu = 0;
        Click(Window, Buttons[i], 0);
        ok_int(LastMenu, Menus[i]);
    }
    Found = Window.Find(Part::LayerRow, Doc->ActiveIndex());
    FakeDevice::LastRun = 0;
    FakeDevice::LastName = -1;
    Window.DoubleClick(Found->Area.Left + 90, Found->Area.Top + 15);
    ok_int(FakeDevice::LastName, Doc->ActiveIndex());
    ok_int(FakeDevice::LastRun, 0);
    Window.DoubleClick(Found->Area.Right - 40, Found->Area.Top + 15);
    ok_int(FakeDevice::LastRun, CMD_STYLE_EDIT);
    FakeDevice::LastRun = 0;
    FakeDevice::LastName = -1;
    Window.Command(CMD_LAYER_RENAME);
    ok_int(FakeDevice::LastName, Doc->ActiveIndex());
    ok_int(FakeDevice::LastRun, 0);
    Window.Command(CMD_LAYER_LOCK);
    ok(Doc->ActiveLayer().Locked, "The layer is not locked\n");
    Window.Command(CMD_LAYER_LOCK);
    ok(!Doc->ActiveLayer().Locked, "The layer stays locked\n");
    Click(Window, Part::LayerCover, 0);
    ok(Doc->ActiveLayer().Cover != NULL, "There is no mask\n");
    Click(Window, Part::LayerGroup, 0);
    ok(Doc->ActiveLayer().Group, "There is no group\n");

    Window.SetTool(Tool::Pencil);
    Window.EnterField(Field::Size, 20);
    Slide(Window, Part::Option, (int)Option::Size, 60, true);
    ok(Window.FieldValue(Field::Size) > 20, "The size stays at %d\n", Window.FieldValue(Field::Size));
    Window.EnterField(Field::Size, 9000);
    ok_int(Window.FieldValue(Field::Size), 500);
    Window.EnterField(Field::Size, 0);
    ok_int(Window.FieldValue(Field::Size), 1);
    Window.EnterField(Field::Size, 20);
    Slide(Window, Part::Field, (int)Field::Size, 60, false);
    Window.PointerCancel();
    ok_int(Window.FieldValue(Field::Size), 20);
    Found = Window.Find(Part::Option, (int)Option::Opacity);
    Window.EnterField(Field::Opacity, 40);
    Window.Wheel(Found->Area.Right - 4.0f, 17, 1, 0, false);
    ok_int(Window.FieldValue(Field::Opacity), 41);
    LastMenu = 0;
    Window.PointerDown(Found->Area.Right - 4.0f, 17, 1, 0, 1);
    ok_int(LastMenu, IDM_OPACITY);
    Window.PointerUp(Found->Area.Right - 4.0f, 17, 0);
    Window.EnterField(Field::Opacity, 100);

    Window.SetTool(Tool::Move);
    LastMenu = 0;
    Click(Window, Part::Tool, (int)Tool::SelectRect);
    ok_int(LastMenu, 0);
    Click(Window, Part::Tool, (int)Tool::SelectRect);
    ok_int(LastMenu, IDM_GROUP_SELECT);
    Window.SetColor(0, 0xFF123456);
    Click(Window, Part::Swatch, 3);
    ok_hex(Window.Options().Colors[0], 0xFF000000);
    Click(Window, Part::Swatch, 2);
    ok_hex(Window.Options().Colors[0], 0xFFFFFFFF);
    Click(Window, Part::Swatch, 2);
    while (Doc->Position() > Start)
        Window.Command(CMD_UNDO);
}

static void
TestToolPanel(Studio &Window)
{
    static const struct { Tool Which; bool Color, Brushes; int Fields, Layers; } Panels[] =
    {
        { Tool::Move, false, false, 0, 38 }, { Tool::SelectRect, false, false, 0, 38 },
        { Tool::Crop, false, false, 0, 38 }, { Tool::Wand, false, false, 1, 106 },
        { Tool::Ruler, false, false, 0, 38 }, { Tool::Zoom, false, false, 0, 38 },
        { Tool::Pick, true, false, 0, 240 }, { Tool::Fill, true, false, 2, 332 },
        { Tool::Gradient, true, false, 1, 308 }, { Tool::Text, true, false, 1, 308 },
        { Tool::Pencil, true, false, 3, 356 }, { Tool::Nib, true, false, 3, 356 },
        { Tool::Shapes, true, false, 2, 332 }, { Tool::Eraser, false, false, 4, 178 },
        { Tool::Heal, false, false, 4, 178 }, { Tool::Clone, false, false, 4, 178 },
        { Tool::Blur, false, false, 4, 178 }, { Tool::Sponge, false, false, 4, 178 },
        { Tool::Brush, true, true, 0, 414 },
    };

    for (int i = 0; i < (int)_countof(Panels); i++)
    {
        const Control *Pages;
        int Which = (int)Panels[i].Which, Fields = 0;
        Window.SetTool(Panels[i].Which);
        Pages = Window.Find(Part::Page, 4);
        for (int f = 0; f < (int)Field::LayerOpacity; f++)
        {
            bool Shown = Window.Find(Part::Slider, f) != NULL;
            Fields += Shown;
            ok((Window.Find(Part::Field, f) != NULL) == Shown, "Tool %d: slider %d has no value\n", Which, f);
        }
        ok_int(Fields, Panels[i].Fields);
        ok((Window.Find(Part::Page, 3) != NULL) == (Fields || Panels[i].Brushes), "Tool %d: wrong settings page\n", Which);
        ok((Window.Find(Part::Shade, 0) != NULL) == Panels[i].Color &&
           (Window.Find(Part::Code, 0) != NULL) == Panels[i].Color, "Tool %d: wrong colours\n", Which);
        ok((Window.Find(Part::Preset, 3) != NULL) == Panels[i].Brushes, "Tool %d: wrong brushes\n", Which);
        ok(Pages && Pages->Area.Top == Panels[i].Layers, "Tool %d: the layers start at %d\n", Which,
           Pages ? Pages->Area.Top : -1);
        ok(Window.Find(Part::LayerRow, 0) != NULL, "Tool %d: no layer\n", Which);
    }
}

static void
TestPanelPages(Studio &Window)
{
    static const struct { Field Which; int Low, High; } Sliders[] =
    {
        { Field::Size, 1, 500 }, { Field::Opacity, 1, 100 }, { Field::Smoothing, 0, 100 }
    };
    const Control *Found;
    bool Enabled, Checked;

    Window.SetTool(Tool::Brush);
    Click(Window, Part::Preset, 0);
    Click(Window, Part::Page, 3);
    ok(!Window.Find(Part::Preset, 0), "The brushes stay\n");
    for (int i = 0; i < (int)_countof(Sliders); i++)
    {
        int Before = Window.FieldValue(Sliders[i].Which);
        Found = Window.Find(Part::Slider, (int)Sliders[i].Which);
        ok(Found != NULL, "No slider %d\n", i);
        if (!Found)
            continue;
        float y = Found->Area.Top + 5.0f;
        Window.PointerDown(Found->Area.Left + 20.0f, y, 0, 0, 1);
        Window.PointerMove(2000, y, 0, 1);
        ok_int(Window.FieldValue(Sliders[i].Which), Sliders[i].High);
        Window.PointerMove(0, y, 0, 1);
        ok_int(Window.FieldValue(Sliders[i].Which), Sliders[i].Low);
        Window.PointerUp(0, y, 0);
        Window.EnterField(Sliders[i].Which, Before);
        for (int Value = Sliders[i].Low; Value <= Sliders[i].High; Value += 7)
        {
            float Part = PartOf(Sliders[i].Which, Value);
            ok(Part >= 0 && Part <= 1, "Slider %d: value %d is at %f\n", i, Value, Part);
        }
    }
    Click(Window, Part::Page, 2);
    ok(Window.Find(Part::Preset, 0) && !Window.Find(Part::Slider, 0), "The brushes do not come back\n");
    LastMenu = 0;
    Click(Window, Part::Option, (int)Option::Name);
    ok_int(LastMenu, IDM_BRUSH);
    ok(Window.Command(CMD_BRUSH_FIRST + 1) && Window.Options().Preset == 1, "The menu does not change the brush\n");
    ok(Window.Query(CMD_BRUSH_FIRST + 1, &Enabled, &Checked) && Enabled && Checked, "The brush is not checked\n");
    ok(Window.Query(CMD_BRUSH_FIRST, &Enabled, &Checked) && Enabled && !Checked, "The old brush stays checked\n");
    Window.Command(CMD_BRUSH_FIRST);

    Window.SetColor(0, 0xFFFF0000);
    Found = Window.Find(Part::Hue, 0);
    Window.PointerDown(Found->Area.Left + Found->Area.Width() / 3.0f, Found->Area.Top + 5.0f, 0, 0, 1);
    ok(RedOf(Window.Options().Colors[0]) < 8 && GreenOf(Window.Options().Colors[0]) == 255, "Wrong hue %08x\n",
       Window.Options().Colors[0]);
    Window.PointerUp(Found->Area.Left + 5.0f, Found->Area.Top + 5.0f, 0);
    Found = Window.Find(Part::Shade, 0);
    Window.PointerDown((float)Found->Area.Left, (float)Found->Area.Top, 0, 0, 1);
    ok_hex(Window.Options().Colors[0], 0xFFFFFFFF);
    Window.PointerMove(0, 2000, 0, 1);
    ok_hex(Window.Options().Colors[0], 0xFF000000);
    Window.PointerUp(0, 2000, 0);

    Click(Window, Part::Page, 1);
    ok(!Window.Find(Part::Shade, 0) && !Window.Find(Part::Hue, 0), "The color square stays\n");
    Click(Window, Part::Sample, 11);
    ok_hex(Window.Options().Colors[0], 0xFFFFFFFF);
    Click(Window, Part::Sample, 36);
    ok_hex(Window.Options().Colors[0], 0xFFFF0000);
    Found = Window.Find(Part::Sample, 0);
    Window.PointerDown(Found->Area.Left + 3.0f, Found->Area.Top + 3.0f, 1, 0, 1);
    ok_hex(Window.Options().Colors[1], 0xFF000000);
    ok_hex(Window.Options().Colors[0], 0xFFFF0000);
    ok(!Window.Find(Part::Sample, 84), "There is a color too many\n");
    TestPaint(Window);
    Click(Window, Part::Page, 0);
}

static void
TestFocus(Studio &Window)
{
    int Count = Window.Doc()->LayerCount();

    Window.SetTool(Tool::Brush);
    Window.SetColor(0, 0xFFFF0000);
    for (int i = 0; i < 3; i++)
        Window.Key(KeyTab, 0);
    Window.Key(KeyLeft, 0);
    ok_hex(Window.Options().Colors[0], 0xFFFF0D0D);
    Window.Key(KeyDown, 0);
    ok_hex(Window.Options().Colors[0], 0xFFF20C0C);
    for (int i = 0; i < 14; i++)
        Window.Key(KeyTab, 0);
    Window.SetTool(Tool::Move);
    Window.Key(KeyReturn, 0);
    ok_int(Window.Doc()->LayerCount(), Count + 1);
    Window.Command(CMD_UNDO);
    Window.SetTool(Tool::Brush);
    Window.Key(KeyEscape, 0);
}

START_TEST(studio)
{
    FakeDevice Screen;
    Studio Window(&Screen);

    Window.Resize(1280, 800, 1);
    ok_int(Window.AddTab(Document::Create(400, 300, L"Background", true), L"", NULL), 0);
    TestLayout(Window);
    TestPaint(Window);
    TestControls(Window);
    TestTools(Window);
    TestView(Window);
    ok_int(Window.AddTab(Document::Create(400, 300, L"Background", true), L"", NULL), 1);
    TestGroups(Window);
    TestMoreTools(Window);
    TestSteps(Window);
    TestGuides(Window);
    TestPattern(Window);
    TestOwnTip(Window);
    TestQuickMask(Window);
    TestLayerGroups(Window);
    TestTextLayers(Window);
    TestGroupMove(Window);
    TestLiveEffects(Window);
    TestTransform(Window);
    TestEffects(Window);
    TestToolPanel(Window);
    TestPanelPages(Window);
    TestMagnet(Window);
    TestNumbers(Window);
    TestFocus(Window);
    TestPaint(Window);
    TestSubject();
    TestStripes();
    TestStudioLowMemory();
}
