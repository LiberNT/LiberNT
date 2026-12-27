/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Paint layers, history, strokes and file format
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "layerfile.h"
#include "stroke.h"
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

START_TEST(engine)
{
    TestFlatTip();
    TestBlending();
    TestHistory();
    TestStrokes();
    TestFlood();
    TestLayerFile();
}
