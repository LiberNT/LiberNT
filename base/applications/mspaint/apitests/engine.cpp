/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Paint layers, history, strokes and file format
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "layerfile.h"
#include "stroke.h"
#include "wire.h"
#include <apitest.h>

using namespace Paint;

static Pixel
Flat(const Document *Doc, int X, int Y)
{
    return Doc->Flat()->Row(Y)[X];
}

static Pixel
Top(const Document *Doc, int X, int Y)
{
    return Doc->ActiveLayer().Pixels->Row(Y)[X];
}

static Mask *
Block(const Document *Doc, const Box &Area)
{
    Mask *Result = Mask::Create(Doc->Width(), Doc->Height());

    for (int y = Area.Top; Result && y < Area.Bottom; y++)
        memset(Result->Row(y) + Area.Left, 255, Area.Width());
    return Result;
}

static void
TestBlending()
{
    static const struct
    {
        Blend Mode;
        Pixel Expected;
    } Cases[] = {
        { Blend::Normal, 0xFF808080 },    { Blend::Multiply, 0xFF202020 },  { Blend::Screen, 0xFFA0A0A0 },
        { Blend::Overlay, 0xFF404040 },   { Blend::HardLight, 0xFF414141 }, { Blend::Darken, 0xFF404040 },
        { Blend::Lighten, 0xFF808080 },   { Blend::Dodge, 0xFF818181 },     { Blend::Difference, 0xFF404040 },
        { Blend::Add, 0xFFC0C0C0 } };

    for (int i = 0; i < (int)_countof(Cases); i++)
    {
        Pixel Result = BlendPixel(0xFF808080, 0xFF404040, Cases[i].Mode, 255);
        ok(abs((int)GreenOf(Result) - (int)GreenOf(Cases[i].Expected)) <= 1 && AlphaOf(Result) == 255,
           "Mode %d gives %08x, expected %08x\n", (int)Cases[i].Mode, Result, Cases[i].Expected);
    }
    ok_hex(BlendPixel(0xFFFFFFFF, 0, Blend::Multiply, 255), 0xFFFFFFFF);
    ok_hex(BlendPixel(0xFFFFFFFF, 0xFF123456, Blend::Multiply, 0), 0xFF123456);
}

static void
TestHistory()
{
    Document *Doc = Document::Create(40, 30, L"Background", true);

    ok(Doc != NULL, "No document\n");
    if (!Doc)
        return;
    ok(!Doc->Modified() && !Doc->CanUndo(), "A new document has changes\n");
    ok(Doc->AddLayer(L"Ink", NULL), "No layer\n");
    ok_int(Doc->LayerCount(), 2);
    ok_int(Doc->ActiveIndex(), 1);
    ok(Doc->Select(Block(Doc, MakeBox(10, 5, 20, 15)), Combine::Replace), "No selection\n");
    ok(Doc->Fill(0xFFFF0000, NULL), "No fill\n");
    ok_hex(Flat(Doc, 10, 5), 0xFFFF0000);
    ok_hex(Flat(Doc, 9, 5), 0xFFFFFFFF);
    ok_hex(Flat(Doc, 20, 15), 0xFFFFFFFF);
    ok(Doc->SetLayerOpacity(1, 0), "No opacity\n");
    ok_hex(Flat(Doc, 10, 5), 0xFFFFFFFF);
    ok(Doc->Undo(), "No undo\n");
    ok_hex(Flat(Doc, 10, 5), 0xFFFF0000);
    ok(Doc->Turn(1), "No turn\n");
    ok_int(Doc->Width(), 30);
    ok_int(Doc->Height(), 40);
    ok_hex(Flat(Doc, 24, 10), 0xFFFF0000);
    ok(Doc->Selection() && Doc->Selection()->Row(10)[24] == 255, "The selection did not turn\n");
    ok(Doc->MergeDown(), "No merge\n");
    ok_int(Doc->LayerCount(), 1);
    ok_hex(Top(Doc, 24, 10), 0xFFFF0000);
    while (Doc->Undo())
        ;
    ok_int(Doc->LayerCount(), 1);
    ok_int(Doc->Width(), 40);
    ok(!Doc->Selection() && !Doc->Modified(), "Undo did not restore the start\n");
    ok_hex(Flat(Doc, 10, 5), 0xFFFFFFFF);
    while (Doc->Redo())
        ;
    ok_int(Doc->Width(), 30);
    ok_hex(Flat(Doc, 24, 10), 0xFFFF0000);
    delete Doc;
}

static void
TestStrokes()
{
    static const Tip Tips[] = { Tip::Flat, Tip::Ink, Tip::Chalk, Tip::Air, Tip::Pencil, Tip::Nib, Tip::Round };

    for (int i = 0; i < (int)_countof(Tips); i++)
    {
        Document *Doc = Document::Create(120, 60, L"Background", false);
        BrushStyle Style = { Tips[i], 12, 128, false, 0xFF0000FF, 100, 0, 0, 0 };
        Stroke Line;
        unsigned Most = 0;

        ok(Line.Begin(Doc, Style, StrokeKind::Paint, 20, 30, 1), "Tip %d does not start\n", i);
        for (int Pass = 0; Pass < 3; Pass++)
        {
            for (int x = 20; x <= 100; x += 4)
                Line.MoveTo((float)(Pass & 1 ? 120 - x : x), 30, 1);
        }
        Line.End();
        for (size_t k = 0; k < Doc->Flat()->Bytes() / sizeof(Pixel); k++)
            Most = max(Most, AlphaOf(Doc->Flat()->Data[k]));
        ok(Most > 40 && Most <= 128, "Tip %d reaches opacity %u\n", i, Most);
        ok_hex(Flat(Doc, 60, 5), 0);
        ok(Doc->Undo(), "Tip %d has no undo\n", i);
        ok_hex(Flat(Doc, 60, 30), 0);
        ok(!Doc->CanUndo(), "Tip %d left more than one step\n", i);
        delete Doc;
    }

    Document *Doc = Document::Create(60, 60, L"Background", true);
    BrushStyle Style = { Tip::Round, 20, 255, false, 0, 100, 0, 0, 0 };
    Stroke Rubber;
    Doc->Select(Block(Doc, MakeBox(0, 0, 30, 60)), Combine::Replace);
    ok(Rubber.Begin(Doc, Style, StrokeKind::Erase, 30, 30, 1), "The eraser does not start\n");
    Rubber.End();
    ok_hex(Flat(Doc, 26, 30), 0);
    ok_hex(Flat(Doc, 34, 30), 0xFFFFFFFF);
    delete Doc;
}

static void
TestFlood()
{
    Image *Picture = Image::Create(9, 5);
    Mask *Area;

    memset(Picture->Data, 255, Picture->Bytes());
    for (int y = 0; y < 5; y++)
        Picture->Row(y)[4] = 0xFF000000;
    Area = FloodMask(Picture, 0, 0, 0, true);
    ok(Area && Area->Row(4)[3] == 255 && !Area->Row(0)[4] && !Area->Row(0)[5], "Wrong connected area\n");
    Drop(Area);
    Area = FloodMask(Picture, 0, 0, 0, false);
    ok(Area && Area->Row(4)[8] == 255 && !Area->Row(0)[4], "Wrong colour area\n");
    Drop(Area);
    Area = FloodMask(Picture, 0, 0, 255, true);
    ok(Area && Area->Row(0)[4] == 255, "The tolerance is ignored\n");
    Drop(Area);
    ok(!FloodMask(Picture, 9, 0, 0, true), "A point outside the picture filled something\n");
    Picture->Release();
}

static void
TestLayerFile()
{
    Document *Doc = Document::Create(17, 11, L"Background", true), *Copy;
    List<uint8_t> Bytes, Broken;

    Doc->AddLayer(L"Shade \x00E9", NULL);
    Doc->Select(Block(Doc, MakeBox(3, 3, 9, 9)), Combine::Replace);
    Doc->Fill(ScalePixel(0xFF336699, 100), NULL);
    Doc->SetLayerBlend(1, Blend::SoftLight);
    Doc->SetLayerOpacity(1, 200);
    Doc->ShowLayer(0, false);
    ok(SaveLayers(Doc, &Bytes), "Cannot save\n");
    Copy = LoadLayers(Bytes.Data(), Bytes.Count());
    ok(Copy != NULL, "Cannot load\n");
    if (Copy)
    {
        ok_int(Copy->Width(), 17);
        ok_int(Copy->Height(), 11);
        ok_int(Copy->LayerCount(), 2);
        ok_int(Copy->ActiveIndex(), 1);
        ok_wstr(Copy->LayerAt(1).Name, L"Shade \x00E9");
        ok_int((int)Copy->LayerAt(1).Mode, (int)Blend::SoftLight);
        ok_int(Copy->LayerAt(1).Opacity, 200);
        ok(!Copy->LayerAt(0).Visible && Copy->LayerAt(1).Visible, "Wrong visibility\n");
        ok(!memcmp(Copy->ActiveLayer().Pixels->Data, Doc->ActiveLayer().Pixels->Data,
                   Doc->ActiveLayer().Pixels->Bytes()), "Wrong pixels\n");
        delete Copy;
    }
    for (int i = 0; i < Bytes.Count(); i++)
    {
        Copy = LoadLayers(Bytes.Data(), i);
        if (Copy)
            ok(0, "A file cut to %d bytes loads\n", i);
        delete Copy;
    }
    for (int i = 0; i < Bytes.Count(); i++)
        Broken.Add(Bytes[i]);
    Broken[24] = 0xFF;
    ok(!LoadLayers(Broken.Data(), Broken.Count()), "A file with 255 layers loads\n");
    delete Doc;
}

static void
TestFlatTip()
{
    Document *Doc = Document::Create(160, 200, L"Background", true);
    BrushStyle Style = { Tip::Flat, 48, 255, false, 0xFF000000, 100, 0, 0, 0 };
    Stroke Line;

    if (!Doc)
    {
        skip("No memory\n");
        return;
    }
    ok(Line.Begin(Doc, Style, StrokeKind::Paint, 80, 60, 1), "The stroke does not start\n");
    Line.MoveTo(81, 60, 1);
    for (int y = 61; y <= 140; y++)
        Line.MoveTo(81, (float)y, 1);
    Line.MoveTo(82, 140, 1);
    Line.End();
    ok_hex(Doc->Flat()->Row(42)[80], 0xFFFFFFFF);
    ok_hex(Doc->Flat()->Row(158)[81], 0xFFFFFFFF);
    ok(Doc->Flat()->Row(100)[62] != 0xFFFFFFFF && Doc->Flat()->Row(100)[100] != 0xFFFFFFFF, "The stroke is thin\n");
    ok_hex(Doc->Flat()->Row(100)[52], 0xFFFFFFFF);
    ok_hex(Doc->Flat()->Row(100)[110], 0xFFFFFFFF);
    delete Doc;
}

static void
TestMirror()
{
    static const Tip Tips[] = { Tip::Flat, Tip::Ink, Tip::Chalk, Tip::Air, Tip::Pencil, Tip::Nib, Tip::Round };
    static const StrokeKind Alone[] = { StrokeKind::Smudge, StrokeKind::Clone, StrokeKind::Heal };

    for (int i = 0; i < (int)_countof(Tips) * 4; i++)
    {
        Document *Doc = Document::Create(100, 80, L"Background", false);
        BrushStyle Style = { Tips[i / 4], 14, 255, false, 0xFF0000FF, 100, 0, 0, 0, i % 4 };
        Stroke Line;
        int Wrong = 0, Ink = 0, Far = 0;

        ok(Line.Begin(Doc, Style, StrokeKind::Paint, 15, 12, 1), "Tip %d does not start\n", i / 4);
        Line.MoveTo(24, 16, 1);
        Line.MoveTo(30, 27, 1);
        Line.End();
        for (int y = 0; y < 80; y++)
        {
            for (int x = 0; x < 100; x++)
            {
                Pixel Color = Flat(Doc, x, y);
                Ink += Color != 0;
                Far += Color && ((x >= 50 && !(i & 1)) || (y >= 40 && !(i & 2)));
                Wrong += ((i & 1) && Color != Flat(Doc, 99 - x, y)) || ((i & 2) && Color != Flat(Doc, x, 79 - y));
            }
        }
        ok(Ink > 60 && !Wrong && !Far, "Tip %d, mirror %d: %d painted, %d differ, %d too far\n", i / 4, i % 4, Ink,
           Wrong, Far);
        ok(Doc->Undo() && !Flat(Doc, 84, 12) && !Doc->CanUndo(), "A mirrored stroke is not one step\n");
        delete Doc;
    }
    for (int i = 0; i < (int)_countof(Alone); i++)
    {
        Document *Doc = Document::Create(100, 80, L"Background", true);
        BrushStyle Style = { Tip::Round, 14, 255, false, 0, 100, 0, 0, 20, 3 };
        Stroke Line;
        for (int y = 0; y < 80; y++)
            Doc->LayerAt(0).Pixels->Row(y)[80] = 0xFF000000;
        Doc->Edited(Doc->Bounds());
        ok(Line.Begin(Doc, Style, Alone[i], 15, 12, 1), "Kind %d does not start\n", i);
        Line.MoveTo(24, 16, 1);
        Line.End();
        ok_hex(Doc->LayerAt(0).Pixels->Row(12)[80], 0xFF000000);
        delete Doc;
    }
}

static void
TestOwnTip()
{
    Image *Picture = Image::Create(12, 9);
    Document *Doc = Document::Create(60, 40, L"Background", false);
    BrushStyle Style = { Tip::Print, 6, 255, false, 0xFF0000FF, 100, 0, 0, 0, 0, false, NULL };
    Stroke Line;
    Mask *Shape;

    ok(MakeTip(Picture, &Shape) && !Shape, "An empty picture makes a tip\n");
    for (size_t i = 0; i < 12 * 9; i++)
        Picture->Data[i] = 0xFFFFFFFF;
    ok(MakeTip(Picture, &Shape) && !Shape, "A white picture makes a tip\n");
    for (int i = 0; i < 6; i++)
        Picture->Row(2)[3 + i] = Picture->Row(5)[3] = 0xFF000000;
    Picture->Row(3)[3] = 0xFF808080;
    ok(MakeTip(Picture, &Shape) && Shape, "There is no tip\n");
    if (!Shape)
        return;
    ok(Shape->Width == 6 && Shape->Height == 4, "The tip is %d x %d\n", Shape->Width, Shape->Height);
    ok_int(Shape->Row(0)[5], 255);
    ok_int(Shape->Row(1)[0], 127);
    ok_int(Shape->Row(1)[1], 0);
    Style.Print = Shape;
    ok(Line.Begin(Doc, Style, StrokeKind::Paint, 20, 20, 1), "The tip does not start\n");
    Line.End();
    for (int y = 0; y < 40; y++)
    {
        for (int x = 0; x < 60; x++)
        {
            bool Inside = x >= 17 && x < 23 && y >= 18 && y < 22;
            unsigned Expected = Inside ? Shape->Row(y - 18)[x - 17] : 0;
            ok(AlphaOf(Flat(Doc, x, y)) == Expected, "%d,%d is 0x%08x\n", x, y, Flat(Doc, x, y));
        }
    }
    Doc->Undo();
    Style.Mirror = MirrorSides;
    Style.Size = 12;
    ok(Line.Begin(Doc, Style, StrokeKind::Paint, 10, 20, 1), "The larger tip does not start\n");
    Line.End();
    ok_hex(Flat(Doc, 4, 16), 0xFF0000FF);
    ok_hex(Flat(Doc, 15, 16), 0xFF0000FF);
    ok_hex(Flat(Doc, 16, 16), 0);
    ok_hex(Flat(Doc, 15, 22), 0);
    ok_hex(Flat(Doc, 55, 16), 0xFF0000FF);
    ok_hex(Flat(Doc, 55, 22), Flat(Doc, 4, 22));
    ok_hex(Flat(Doc, 43, 16), 0);
    Shape->Release();
    Picture->Release();
    Picture = Image::Create(1400, 70);
    for (size_t i = 0; i < 1400 * 70; i++)
        Picture->Data[i] = 0xFF000000;
    ok(MakeTip(Picture, &Shape) && Shape && Shape->Width == 500 && Shape->Height == 25, "The large tip is wrong\n");
    Drop(Shape);
    Picture->Release();
    delete Doc;
}

static int
Shade(int x, int y)
{
    return 60 + x + (int)(Hash((uint32_t)(y * 211 + x)) % 9) - 4;
}

static Document *
Flawed()
{
    Document *Doc = Document::Create(150, 90, L"Background", true);
    Image *Picture = Image::Create(150, 90);

    for (int y = 0; y < 90; y++)
    {
        for (int x = 0; x < 150; x++)
        {
            unsigned Level = (unsigned)Shade(x, y);
            bool Spot = x >= 60 && x < 70 && y >= 40 && y < 50;
            Picture->Row(y)[x] = Spot ? 0xFF000000 : MakePixel(255, Level, Level, Level);
        }
    }
    Doc->AddLayer(L"Photo", Picture);
    return Doc;
}

static void
TestHeal()
{
    for (int Way = 0; Way < 3; Way++)
    {
        Document *Doc = Flawed();
        BrushStyle Style = { Tip::Round, 20, 255, false, 0, 100, 0, -40, 12, 0, Way == 0 };
        Stroke Line;
        int Most = 0, Other = 0, Steps = Doc->Steps();

        if (Way == 2)
            Doc->Select(Block(Doc, MakeBox(0, 0, 150, 45)), Combine::Replace);
        Steps = Doc->Steps();
        ok(Line.Begin(Doc, Style, StrokeKind::Heal, 64, 45, 1), "Way %d does not start\n", Way);
        Line.MoveTo(66, 45, 1);
        Line.End();
        ok(!Line.Failed(), "Way %d fails\n", Way);
        for (int y = 0; y < 90; y++)
        {
            for (int x = 0; x < 150; x++)
            {
                int Off = abs((int)GreenOf(Flat(Doc, x, y)) - Shade(x, y));
                bool Spot = x >= 60 && x < 70 && y >= 40 && y < (Way == 2 ? 45 : 50);
                if (Spot)
                    Most = Max(Most, Off);
                else if (hypotf(x - 65.0f, y - 45.0f) > 14)
                    Other += Off != 0;
            }
        }
        ok(Most <= 14, "Way %d leaves the flaw, off by %d\n", Way, Most);
        ok(!Other, "Way %d changes %d pixels elsewhere\n", Way, Other);
        if (Way == 2)
            ok_hex(Flat(Doc, 65, 47), 0xFF000000);
        ok_int(Doc->Steps(), Steps + 1);
        ok(Doc->Undo(), "No undo\n");
        ok_hex(Flat(Doc, 65, 43), 0xFF000000);
        delete Doc;
    }

    Document *Small = Document::Create(12, 12, L"Background", true);
    BrushStyle Style = { Tip::Round, 100, 255, false, 0, 100, 0, 0, 0, 0, true };
    Stroke Line;
    ok(Line.Begin(Small, Style, StrokeKind::Heal, 6, 6, 1), "The stroke does not start\n");
    Line.End();
    ok_hex(Flat(Small, 6, 6), 0xFFFFFFFF);
    ok_hex(Flat(Small, 0, 11), 0xFFFFFFFF);
    delete Small;
}

static void
TestWire()
{
    Image *Picture = Image::Create(300, 200);
    List<Point> Path;
    Wire Edge;
    Point Near;
    int Wrong = 0, Far = 0;

    for (int i = 0; i < 300 * 200; i++)
    {
        int X = i % 300, Y = i / 300;
        bool Inside = X >= 40 && X < 110 && Y >= 30 && Y < 90;
        float Round = hypotf(X + 0.5f - 200, Y + 0.5f - 100) - 50;
        int Level = Inside ? 60 : 200 - (int)(120 * Clamp(0.5f - Round, 0.0f, 1.0f));
        Picture->Data[i] = 0xFF000000 | (Pixel)(Level + (X * 7 + Y * 13) % 5) * 0x010101u;
    }
    Near = EdgeNear(Picture, { 45.0f, 60.0f }, 8);
    ok(Near.X == 40, "The nearest edge is at %d\n", (int)Near.X);
    Near = EdgeNear(Picture, { 70.0f, 60.0f }, 8);
    ok(Near.X == 70 && Near.Y == 60, "The flat place moves to %d, %d\n", (int)Near.X, (int)Near.Y);
    ok(Edge.Begin(Picture, 40, 60), "No wire\n");
    ok(Edge.Trace(110, 60, &Path) && Path.Count() >= 70, "The path has %d points\n", Path.Count());
    for (int i = 0; i < Path.Count(); i++)
        Wrong += Path[i].X != 40 && Path[i].X != 110 && Path[i].Y != 30 && Path[i].Y != 90;
    ok(!Wrong, "%d of %d points leave the edge\n", Wrong, Path.Count());
    ok(Path.Count() && Path.Last().X == 110 && Path.Last().Y == 60, "The path does not arrive\n");
    ok(Edge.Trace(40, 60, &Path) && !Path.Count(), "The path to its start has %d points\n", Path.Count());
    ok(!Edge.Trace(150, 60, &Path), "The path leaves its reach\n");
    Near = Edge.Reach({ 299.0f, -5.0f });
    ok(Near.X == 136 && Near.Y == 0, "The reach ends at %d, %d\n", (int)Near.X, (int)Near.Y);
    ok(Edge.Begin(Picture, 150, 100) && Edge.Trace(200, 50, &Path), "No wire on the circle\n");
    for (int i = 0; i < Path.Count(); i++)
        Far += fabsf(hypotf(Path[i].X - 200, Path[i].Y - 100) - 50) > 1.3f;
    ok(!Far && Path.Count() > 40 && Path.Count() < 90, "%d of %d points leave the circle\n", Far, Path.Count());
    for (int i = 0; i < 4; i++)
        ok(Edge.Begin(Picture, i & 1 ? 300 : 0, i & 2 ? 200 : 0) &&
           Edge.Trace(i & 1 ? 299 : 1, i & 2 ? 199 : 1, &Path) && Path.Count() == 1, "Corner %d fails\n", i);
    Picture->Release();
}

START_TEST(engine)
{
    TestFlatTip();
    TestBlending();
    TestHistory();
    TestStrokes();
    TestMirror();
    TestOwnTip();
    TestHeal();
    TestFlood();
    TestLayerFile();
    TestWire();
}
