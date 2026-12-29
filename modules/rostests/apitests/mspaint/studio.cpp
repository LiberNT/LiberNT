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
int FakeDevice::LastMenu, FakeDevice::LastRun;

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

    ok(Found && Found->Area.Left == 85 && Found->Area.Top == 64 && Found->Area.Right == 1024 &&
       Found->Area.Bottom == 800, "Wrong canvas\n");
    Found = Window.Find(Part::Tool, (int)Tool::Zoom);
    ok(Found && Found->Area.Left == 44 && Found->Area.Top == 312 && Found->Area.Width() == 36,
       "Wrong last tool\n");
    Found = Window.Find(Part::Wheel, 0);
    ok(Found && Found->Area.Left == 1031 && Found->Area.Top == 41 && Found->Area.Width() == 132, "Wrong wheel\n");
    Found = Window.Find(Part::Undo, 0);
    ok(Found && Found->Area.Left == 5 && Found->Area.Top == 1 && Found->Area.Width() == 32 &&
       Found->Area.Height() == 32, "Wrong undo button\n");
    Found = Window.Find(Part::View, 0);
    ok(Found && Found->Area.Top == 1 && Found->Area.Right == 1273, "Wrong view value\n");
    Found = Window.Find(Part::AddLayer, 0);
    ok(Found && Found->Area.Left == 1209 && Found->Area.Width() == 32 && Found->Area.Height() == 32,
       "Wrong button for a new layer\n");
    Found = Window.Find(Part::DeleteLayer, 0);
    ok(Found && Found->Area.Left == 1241 && Found->Area.Right == 1273, "Wrong button to delete a layer\n");
    Found = Window.Find(Part::LayerRow, 0);
    ok(Found && Found->Area.Left == 1031 && Found->Area.Right == 1273 && Found->Area.Height() == 48,
       "Wrong layer row\n");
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
    Click(Window, Part::OpacitySlider, 0);
    ok_int(Window.Options().Opacity[BrushCount + (int)Tool::Eraser], 50);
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
    Click(Window, Part::Page, 1);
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
    Click(Window, Part::Page, 0);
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
       Window.Find(Part::LayerRow, 0)->Area.Top - Window.Find(Part::LayerRow, 3)->Area.Top == RowPitch,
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
    ok_int(Window.Find(Part::LayerMask, 3)->Area.Left, Left + 60);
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

    for (int Turn = 0; Turn < 16; Turn++)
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
    ok_hex(Screen->Row(Tool->Area.Top + 4)[Tool->Area.Left + 12], 0xFF6DB2E8);
    Window.SetTheme(0xFF402010, 0xFF00FF00);
    Window.Paint(Target, Screen->Bounds());
    ok_hex(Screen->Row(500)[4], 0xFF402010);
    ok_hex(Screen->Row(90)[88], 0xFF2C160B);
    ok_hex(Screen->Row(Tool->Area.Top + 4)[Tool->Area.Left + 12], 0xFF6DFF6D);
    Window.SetTheme(0xFF1C2028, 0xFF0078D7);
    Screen->Release();
}

static void
TestToolPanel(Studio &Window)
{
    static const struct { Tool Which; bool Color, Brushes, Size, Opacity; int Layers; } Panels[] =
    {
        { Tool::Move, false, false, false, false, 37 }, { Tool::SelectRect, false, false, false, false, 37 },
        { Tool::Crop, false, false, false, false, 37 }, { Tool::Wand, false, false, false, false, 37 },
        { Tool::Ruler, false, false, false, false, 37 }, { Tool::Zoom, false, false, false, false, 37 },
        { Tool::Pick, true, false, false, false, 183 }, { Tool::Fill, true, false, false, true, 223 },
        { Tool::Gradient, true, false, false, true, 223 }, { Tool::Text, true, false, false, true, 223 },
        { Tool::Pencil, true, false, true, true, 263 }, { Tool::Nib, true, false, true, true, 263 },
        { Tool::Shapes, true, false, true, true, 263 }, { Tool::Eraser, false, false, true, true, 124 },
        { Tool::Heal, false, false, true, true, 124 },
        { Tool::Clone, false, false, true, true, 124 }, { Tool::Blur, false, false, true, true, 124 },
        { Tool::Sponge, false, false, true, true, 124 }, { Tool::Brush, true, true, true, true, 446 },
    };

    for (int i = 0; i < (int)_countof(Panels); i++)
    {
        const Control *Add;
        Window.SetTool(Panels[i].Which);
        Add = Window.Find(Part::AddLayer, 0);
        ok((Window.Find(Part::Wheel, 0) != NULL) == Panels[i].Color &&
           (Window.Find(Part::Code, 0) != NULL) == Panels[i].Color, "Tool %d: wrong colours\n", (int)Panels[i].Which);
        ok((Window.Find(Part::Preset, 3) != NULL) == Panels[i].Brushes, "Tool %d: wrong brushes\n",
           (int)Panels[i].Which);
        ok((Window.Find(Part::SizeSlider, 0) != NULL) == Panels[i].Size, "Tool %d: wrong size\n",
           (int)Panels[i].Which);
        ok((Window.Find(Part::OpacitySlider, 0) != NULL) == Panels[i].Opacity, "Tool %d: wrong opacity\n",
           (int)Panels[i].Which);
        ok(Add && Add->Area.Top == Panels[i].Layers, "Tool %d: the layers start at %d\n", (int)Panels[i].Which,
           Add ? Add->Area.Top : -1);
        ok(Window.Find(Part::LayerRow, 0) != NULL, "Tool %d: no layer\n", (int)Panels[i].Which);
    }
}

static void
TestFocus(Studio &Window)
{
    int Count = Window.Doc()->LayerCount();

    Window.SetTool(Tool::Brush);
    for (int i = 0; i < 12; i++)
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
    TestTransform(Window);
    TestEffects(Window);
    TestToolPanel(Window);
    TestFocus(Window);
    TestPaint(Window);
    TestStudioLowMemory();
}
