/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Paint window controls, tools and commands
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "resource.h"
#include "studio.h"
#include <apitest.h>

using namespace Paint;

static int LastMenu, LastRun;

class FakeDevice : public Device
{
public:
    virtual ~FakeDevice() {}
    int TextWidth(const wchar_t *, int Count, const Paint::Face &Face) { return (int)(Count * Face.Size / 2); }
    int LineHeight(const Paint::Face &Face) { return (int)(Face.Size * 1.25f); }
    void PaintText(const Surface &, const Box &, const Box &, const wchar_t *, int, const Paint::Face &, Align, Pixel) {}
    Mask *TextMask(const wchar_t *Text, int Count, const Paint::Face &Face, int Margin)
    {
        Mask *Result = Mask::Create(TextWidth(Text, Count, Face) + 2 * Margin, LineHeight(Face));
        for (int y = 0; Result && y < Result->Height; y++)
            memset(Result->Row(y) + Margin, 255, Result->Width - 2 * Margin);
        return Result;
    }
    void PaintLogo(const Surface &, const Box &, const Box &) {}
    const char *IconData(Icon, int *Size)
    {
        static const char Data[] = "<svg><path d=\"M0 0H20V20H0Z\"/></svg>";
        *Size = sizeof(Data) - 1;
        return Data;
    }
    void Text(int Id, wchar_t *Out, int Size)
    {
        const wchar_t *From = Id == IDS_LAYER_NAME ? L"Layer %d" : Id == IDS_COPY_NAME ? L"%s copy" : L"Text";
        lstrcpynW(Out, From, Size);
    }
    void Invalidate(const Box &) {}
    void Menu(int Id, const Box &) { LastMenu = Id; }
    void EditLayerName(int, const Box &) {}
    void EditColorCode(const Box &) {}
    void Run(int Command) { LastRun = Command; }
    void TitleChanged() {}
};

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

    ok(Found && Found->Area.Left == 108 && Found->Area.Top == 124 && Found->Area.Right == 1010 &&
       Found->Area.Bottom == 800, "Wrong canvas\n");
    Found = Window.Find(Part::Tool, (int)Tool::Zoom);
    ok(Found && Found->Area.Left == 56 && Found->Area.Top == 432 && Found->Area.Width() == 44,
       "Wrong last tool\n");
    Found = Window.Find(Part::Wheel, 0);
    ok(Found && Found->Area.Left == 1024 && Found->Area.Top == 100 && Found->Area.Width() == 132, "Wrong wheel\n");
    ok_int((int)Window.HitTest(1270, 10).Id, (int)Part::Caption);
    ok_int(Window.HitTest(1270, 10).Index, 2);
    ok_int((int)Window.HitTest(700, 10).Id, (int)Part::None);
}

static void
TestControls(Studio &Window)
{
    Click(Window, Part::Menu, 3);
    ok_int(LastMenu, IDM_LAYER);
    Click(Window, Part::Export, 0);
    ok_int(LastRun, CMD_EXPORT);
    for (int i = 0; i < (int)Tool::Count; i++)
    {
        Click(Window, Part::Tool, i);
        ok_int((int)Window.CurrentTool(), i);
    }
    Click(Window, Part::Preset, 2);
    ok_int((int)Window.CurrentTool(), (int)Tool::Brush);
    ok_int(Window.Options().Preset, 2);
    Window.Key('E', 0);
    ok_int((int)Window.CurrentTool(), (int)Tool::Eraser);
    Click(Window, Part::OpacitySlider, 0);
    ok_int(Window.Options().Opacity[4 + (int)Tool::Eraser], 50);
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
    bool Covered = true;

    if (!Screen)
    {
        skip("No memory\n");
        return;
    }
    Target.Data = Screen->Data;
    Target.Width = 1280;
    Target.Height = 800;
    Window.Paint(Target, Screen->Bounds());
    for (size_t i = 0; i < Screen->Bytes() / sizeof(Pixel); i++)
        Covered = Covered && AlphaOf(Screen->Data[i]) == 255;
    ok(Covered, "Part of the window is not painted\n");
    ok_hex(Screen->Row(5)[700], 0xFF232220);
    ok_hex(Screen->Row(500)[4], 0xFF2B2A28);
    Screen->Release();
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
    TestPaint(Window);
}
