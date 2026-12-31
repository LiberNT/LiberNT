/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the web view drawing that needs no Windows API
 * COPYRIGHT:   Copyright 2026 Sabaoon Ullah <165472223+sabaoongfx@users.noreply.github.com>
 */

#include "effects.h"

#include <cstdio>

using namespace lntweb;

static int Failures;

#define CHECK(Condition) \
    do { if (!(Condition)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #Condition); Failures++; } } while (0)

struct Page
{
    SurfacePtr Surface;
    CanvasPtr Canvas;
    Painter Paint;

    Page(int Width, int Height, uint32_t Fill = 0xFFFFFFFF)
        : Surface(plutovg_surface_create(Width, Height)), Canvas(plutovg_canvas_create(Surface.get())),
          Paint(Canvas.get(), { 0, 0, (float)Width, (float)Height })
    {
        for (int Row = 0; Row < Height; Row++)
        {
            for (int Column = 0; Column < Width; Column++)
                At(Column, Row) = Fill;
        }
    }

    uint32_t &At(int X, int Y)
    {
        return ((uint32_t *)(plutovg_surface_get_data(Surface.get()) + Y * plutovg_surface_get_stride(Surface.get())))[X];
    }

    void Fill(int X, int Y, int Width, int Height, const litehtml::web_color &Color)
    {
        SetColor(Paint.Canvas(), Color);
        plutovg_canvas_fill_rect(Paint.Canvas(), (float)X, (float)Y, (float)Width, (float)Height);
    }
};

static const litehtml::web_color Black(0, 0, 0), Red(255, 0, 0), Blue(0, 0, 255);

static bool
Near(uint32_t One, uint32_t Two, int By = 2)
{
    for (int Shift = 0; Shift < 32; Shift += 8)
    {
        if (abs((int)(One >> Shift & 255) - (int)(Two >> Shift & 255)) > By)
            return false;
    }
    return true;
}

static void
TestGroups()
{
    Page Page(40, 20);
    plutovg_rect_t Bounds = { 10, 0, 20, 20 };

    Page.Paint.PushGroup(&Bounds);
    Page.Fill(0, 0, 40, 20, Red);
    Page.Fill(0, 0, 40, 20, Blue);
    Page.Paint.PopGroup(0.5f);
    CHECK(Page.At(9, 10) == 0xFFFFFFFF);
    CHECK(Near(Page.At(10, 10), 0xFF7F7FFF));
    CHECK(Near(Page.At(29, 10), 0xFF7F7FFF));
    CHECK(Page.At(30, 10) == 0xFFFFFFFF);

    Page.Fill(0, 0, 1, 1, Black);
    CHECK(Page.At(0, 0) == 0xFF000000);
}

static void
TestMask()
{
    Page Page(40, 20);
    plutovg_rect_t Bounds = { 10, 5, 20, 10 };

    Page.Paint.PushGroup(&Bounds);
    SurfacePtr Mask(plutovg_surface_create(20, 10));
    CanvasPtr Canvas(plutovg_canvas_create(Mask.get()));
    Painter Inner(Canvas.get(), Page.Paint);
    SetColor(Canvas.get(), Red);
    plutovg_canvas_fill_rect(Canvas.get(), 10, 5, 10, 10);
    Page.Fill(0, 0, 40, 20, Black);
    Page.Paint.PopGroup(1.0f, Mask.get());
    CHECK(Page.At(9, 10) == 0xFFFFFFFF);
    CHECK(Page.At(10, 10) == 0xFF000000);
    CHECK(Page.At(19, 10) == 0xFF000000);
    CHECK(Page.At(20, 10) == 0xFFFFFFFF);
    CHECK(Page.At(15, 4) == 0xFFFFFFFF);
    CHECK(Page.At(15, 15) == 0xFFFFFFFF);

    litehtml::mask_layer Top, Bottom;
    auto Draw = [](Painter &Paint, const litehtml::background &Source, const litehtml::background_layer &Layer)
    {
        SetColor(Paint.Canvas(), Source.m_image[0].url == "white" ? litehtml::web_color(255, 255, 255) : Black);
        plutovg_canvas_fill_rect(Paint.Canvas(), Layer.origin_box.x, Layer.origin_box.y, Layer.origin_box.width,
                                 Layer.origin_box.height);
    };
    auto Masked = [&Draw](std::vector<litehtml::mask_layer> Layers)
    {
        struct Page Result(40, 20);
        Result.Paint.PushMask(Layers);
        Result.Fill(0, 0, 40, 20, Black);
        Result.Paint.PopMask(Draw);
        std::string Row;
        for (int X = 2; X < 40; X += 5)
            Row += Result.At(X, 10) == 0xFF000000 ? '#' : Result.At(X, 10) == 0xFFFFFFFF ? '.' : '?';
        return Row;
    };
    Top.border_box = Top.clip_box = Bottom.border_box = Bottom.clip_box = litehtml::position(5, 0, 30, 20);
    Top.origin_box = litehtml::position(10, 0, 10, 20);
    Bottom.origin_box = litehtml::position(15, 0, 10, 20);
    CHECK(Masked({ Top }) == "..##....");
    CHECK(Masked({ Top, Bottom }) == "..###...");
    Top.composite = litehtml::mask_composite_intersect;
    CHECK(Masked({ Top, Bottom }) == "...#....");
    Top.composite = litehtml::mask_composite_subtract;
    CHECK(Masked({ Top, Bottom }) == "..#.....");
    Top.composite = litehtml::mask_composite_exclude;
    CHECK(Masked({ Top, Bottom }) == "..#.#...");
    Top.mode = litehtml::mask_mode_luminance;
    CHECK(Masked({ Top }) == "........");
    Top.source.url = "white";
    CHECK(Masked({ Top }) == "..##....");

    SurfacePtr Light(plutovg_surface_create(3, 1));
    uint32_t *Pixels = (uint32_t *)plutovg_surface_get_data(Light.get());
    Pixels[0] = 0xFFFFFFFF;
    Pixels[1] = 0xFF000000;
    Pixels[2] = 0xFF00FF00;
    LuminanceToAlpha(Light.get());
    CHECK(Pixels[0] >> 24 == 255);
    CHECK(Pixels[1] >> 24 == 0);
    CHECK(Pixels[2] >> 24 == 182);
}

static void
TestTransform()
{
    Page Page(40, 40);
    litehtml::transform_matrix Move, Turn;
    int X = 0, Y = 0;

    Move.x0 = 10;
    Move.y0 = 5;
    litehtml::clipping Outer(litehtml::position(0, 0, 14, 40), litehtml::border_radiuses());
    Page.Paint.PushTransform(Move);
    CHECK(Page.Paint.IsDirect(X, Y) && X == 10 && Y == 5);
    plutovg_canvas_save(Page.Paint.Canvas());
    Page.Paint.Clip(&Outer);
    Page.Fill(0, 0, 10, 10, Black);
    plutovg_canvas_restore(Page.Paint.Canvas());
    Page.Paint.PopTransform();
    CHECK(Page.At(9, 5) == 0xFFFFFFFF);
    CHECK(Page.At(10, 5) == 0xFF000000);
    CHECK(Page.At(13, 14) == 0xFF000000);
    CHECK(Page.At(14, 14) == 0xFFFFFFFF);

    Turn.xx = 0;
    Turn.yx = 1;
    Turn.xy = -1;
    Turn.yy = 0;
    Turn.x0 = 40;
    Page.Paint.PushTransform(Turn);
    CHECK(!Page.Paint.IsDirect(X, Y));
    Page.Paint.PushGroup();
    Page.Fill(20, 0, 10, 5, Blue);
    Page.Paint.PopGroup(1.0f);
    Page.Paint.PopTransform();
    CHECK(Page.At(36, 25) == 0xFF0000FF);
    CHECK(Page.At(34, 25) == 0xFFFFFFFF);
    CHECK(Page.At(36, 31) == 0xFFFFFFFF);
    CHECK(Page.Paint.IsDirect(X, Y) && X == 0 && Y == 0);
}

static void
TestBoxShadow()
{
    Page Sharp(60, 60), Soft(60, 60), Inset(60, 60);
    litehtml::position Box(20, 20, 20, 20);
    litehtml::border_radiuses Square;
    litehtml::shadow_paint Shadow;

    Shadow.color = Black;
    Shadow.x = 5;
    Shadow.y = 5;
    Shadow.spread = 2;
    Sharp.Paint.DrawBoxShadow(Box, Square, Shadow, nullptr);
    CHECK(Sharp.At(30, 30) == 0xFFFFFFFF);
    CHECK(Sharp.At(41, 41) == 0xFF000000);
    CHECK(Sharp.At(46, 30) == 0xFF000000);
    CHECK(Sharp.At(47, 30) == 0xFFFFFFFF);
    CHECK(Sharp.At(19, 30) == 0xFFFFFFFF);

    Shadow = litehtml::shadow_paint();
    Shadow.color = Black;
    Shadow.blur = 10;
    Soft.Paint.DrawBoxShadow(Box, Square, Shadow, nullptr);
    int Edge = Soft.At(40, 30) & 255, Far = Soft.At(48, 30) & 255;
    CHECK(Edge > 100 && Edge < 170);
    CHECK(Far > Edge && Far < 255);
    CHECK(Soft.At(58, 30) == 0xFFFFFFFF);
    CHECK(Soft.At(30, 30) == 0xFFFFFFFF);
    CHECK(Near(Soft.At(19, 30), Soft.At(40, 30)));

    Shadow = litehtml::shadow_paint();
    Shadow.color = Black;
    Shadow.inset = true;
    Shadow.spread = 3;
    Inset.Paint.DrawBoxShadow(Box, Square, Shadow, nullptr);
    CHECK(Inset.At(19, 30) == 0xFFFFFFFF);
    CHECK(Inset.At(20, 30) == 0xFF000000);
    CHECK(Inset.At(22, 30) == 0xFF000000);
    CHECK(Inset.At(23, 30) == 0xFFFFFFFF);
    CHECK(Inset.At(39, 30) == 0xFF000000);
}

static void
TestConicGradient()
{
    Page Page(60, 60);
    litehtml::background_layer Layer;
    litehtml::background_layer::conic_gradient Gradient;

    Layer.border_box = Layer.clip_box = Layer.origin_box = litehtml::position(20, 20, 20, 20);
    Gradient.position = litehtml::pointF(30, 30);
    Gradient.color_points = { { 0, Red }, { 0.25f, Red }, { 0.25f, Blue }, { 1, Blue } };
    Page.Paint.DrawConicGradient(Layer, Gradient, nullptr);
    CHECK(Page.At(35, 25) == 0xFFFF0000);
    CHECK(Page.At(35, 35) == 0xFF0000FF);
    CHECK(Page.At(25, 35) == 0xFF0000FF);
    CHECK(Page.At(25, 25) == 0xFF0000FF);
    CHECK(Page.At(19, 25) == 0xFFFFFFFF);
    Gradient.angle = 90;
    Page.Paint.DrawConicGradient(Layer, Gradient, nullptr);
    CHECK(Page.At(35, 25) == 0xFF0000FF);
    CHECK(Page.At(35, 35) == 0xFFFF0000);
}

static void
TestLinearGradient()
{
    Page Page(60, 20);
    litehtml::background_layer Layer;
    litehtml::background_layer::linear_gradient Gradient;

    Layer.border_box = Layer.clip_box = Layer.origin_box = litehtml::position(30, 0, 20, 20);
    Gradient.start = litehtml::pointF(30, 10);
    Gradient.end = litehtml::pointF(50, 10);
    Gradient.color_points = { { 0, Black }, { 1, litehtml::web_color(255, 255, 255) } };
    Page.Paint.DrawLinearGradient(Layer, Gradient, nullptr);
    CHECK((Page.At(30, 10) & 255) < 16);
    CHECK(Near(Page.At(40, 10), 0xFF808080, 12));
    CHECK((Page.At(49, 10) & 255) > 239);
    CHECK(Page.At(29, 10) == 0xFFFFFFFF);

    litehtml::background_layer::radial_gradient Round;
    Round.position = litehtml::pointF(40, 10);
    Round.radius = litehtml::pointF(5, 5);
    Round.color_points = { { 0, Red }, { 0.9f, Red }, { 0.9f, Blue }, { 1, Blue } };
    Page.Paint.DrawRadialGradient(Layer, Round, nullptr);
    CHECK(Page.At(40, 10) == 0xFFFF0000);
    CHECK(Page.At(48, 10) == 0xFF0000FF);
    CHECK(Page.At(29, 10) == 0xFFFFFFFF);
}

static void
TestSvg()
{
    auto Icon = SvgImage::Load("<svg viewBox=\"0 0 10 10\"><rect width=\"5\" height=\"10\"/>"
                               "<rect x=\"5\" width=\"5\" height=\"10\" fill=\"currentColor\"/></svg>");

    CHECK(Icon != nullptr);
    if (!Icon)
        return;
    CHECK(Icon->Size().width.value() == 10 && Icon->Size().height.value() == 10);
    plutovg_surface_t *Drawn = Icon->Render(20, 20, 40, 40, Red, litehtml::svg_paint(Blue));
    CHECK(Drawn && plutovg_surface_get_width(Drawn) == 40);
    if (!Drawn)
        return;
    const uint32_t *Row = (const uint32_t *)(plutovg_surface_get_data(Drawn) + 20 * plutovg_surface_get_stride(Drawn));
    CHECK(Row[10] == 0xFF0000FF);
    CHECK(Row[30] == 0xFFFF0000);
    CHECK(Icon->Render(20, 20, 40, 40, Red, litehtml::svg_paint(Blue)) == Drawn);

    Drawn = Icon->Render(40, 20, 40, 20, Red, litehtml::svg_paint(Blue));
    CHECK(Drawn != nullptr);
    if (!Drawn)
        return;
    Row = (const uint32_t *)(plutovg_surface_get_data(Drawn) + 10 * plutovg_surface_get_stride(Drawn));
    CHECK(Row[5] == 0);
    CHECK(Row[15] == 0xFF0000FF);
    CHECK(Row[35] == 0);
    CHECK(SvgImage::Load("not an image") == nullptr);

    Page Page(40, 20);
    Page.Paint.DrawSvg(*Icon, litehtml::position(10, 0, 20, 20), Red, litehtml::svg_paint(Blue), nullptr);
    CHECK(Page.At(9, 10) == 0xFFFFFFFF);
    CHECK(Page.At(15, 10) == 0xFF0000FF);
    CHECK(Page.At(25, 10) == 0xFFFF0000);
    CHECK(Page.At(30, 10) == 0xFFFFFFFF);

    const uint32_t Coverage[6] = { 0, 0xFFFFFF, 0x808080, 0xFF0000, 0x00FFFF, 0x204060 };
    uint32_t Pixels[6];
    CoverageToColor(Pixels, Coverage, 6, litehtml::web_color(255, 0, 0, 128));
    CHECK(Pixels[0] == 0);
    CHECK(Pixels[1] == 0x80800000);
    CHECK(Pixels[2] == 0x40400000);
    CoverageToColor(Pixels, Coverage, 6, litehtml::web_color(0, 0, 0, 255));
    CHECK(Pixels[1] == 0xFF000000);
    CHECK(Pixels[3] == 0x55000000);
    CHECK(Pixels[4] == 0xAA000000);
    CHECK(Pixels[5] == 0x40000000);
}

static void
TestDataUrl()
{
    std::string Data;

    CHECK(DecodeDataUrl("data:image/svg+xml,%3Csvg fill='%23fff'/%3E", Data) && Data == "<svg fill='#fff'/>");
    CHECK(DecodeDataUrl("data:image/svg+xml;charset=utf-8;BASE64,PHN2Zy8+", Data) && Data == "<svg/>");
    CHECK(DecodeDataUrl("data:;base64,YWI=", Data) && Data == "ab");
    CHECK(DecodeDataUrl("data:,100%", Data) && Data == "100%");
    CHECK(DecodeDataUrl("DATA:image/svg+xml;utf8,<svg/>", Data) && Data == "<svg/>");
    CHECK(!DecodeDataUrl("data:;base64,!!", Data));
    CHECK(!DecodeDataUrl("data:image/png", Data));
    CHECK(!DecodeDataUrl("https://example.com/,", Data));
}

int
main()
{
    TestGroups();
    TestMask();
    TestTransform();
    TestBoxShadow();
    TestConicGradient();
    TestLinearGradient();
    TestSvg();
    TestDataUrl();
    printf("lntweb.paint: %d failures\n", Failures);
    return Failures ? 1 : 0;
}
