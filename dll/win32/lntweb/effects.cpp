/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Drawing that needs no Windows API: groups, masks, shadows, transforms, gradients and SVG
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 *              Copyright 2026 Sabaoon Ullah <165472223+sabaoongfx@users.noreply.github.com>
 */

#include "effects.h"

#include <lunasvg.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace lntweb
{

static const float FarAway = 16000.0f;
static const size_t MaximumRenderedSizes = 8;
static const int MaximumSvgSide = 4096;

static float
Channel(litehtml::byte Value)
{
    return Value / 255.0f;
}

void
SetColor(plutovg_canvas_t *Canvas, const litehtml::web_color &Color)
{
    plutovg_canvas_set_rgba(Canvas, Channel(Color.red), Channel(Color.green), Channel(Color.blue), Channel(Color.alpha));
}

void
RoundedRect(plutovg_canvas_t *Canvas, const litehtml::position &Box, const litehtml::border_radiuses &Radius)
{
    const float k = 0.5522847498f;
    float x = Box.x, y = Box.y, w = Box.width, h = Box.height;
    float tlx = std::min<float>(Radius.top_left_x, w / 2), tly = std::min<float>(Radius.top_left_y, h / 2);
    float trx = std::min<float>(Radius.top_right_x, w / 2), try_ = std::min<float>(Radius.top_right_y, h / 2);
    float brx = std::min<float>(Radius.bottom_right_x, w / 2), bry = std::min<float>(Radius.bottom_right_y, h / 2);
    float blx = std::min<float>(Radius.bottom_left_x, w / 2), bly = std::min<float>(Radius.bottom_left_y, h / 2);

    if (tlx <= 0 && tly <= 0 && trx <= 0 && try_ <= 0 && brx <= 0 && bry <= 0 && blx <= 0 && bly <= 0)
    {
        plutovg_canvas_rect(Canvas, x, y, w, h);
        return;
    }
    plutovg_canvas_move_to(Canvas, x + tlx, y);
    plutovg_canvas_line_to(Canvas, x + w - trx, y);
    if (trx > 0 || try_ > 0)
        plutovg_canvas_cubic_to(Canvas, x + w - trx + trx * k, y, x + w, y + try_ - try_ * k, x + w, y + try_);
    plutovg_canvas_line_to(Canvas, x + w, y + h - bry);
    if (brx > 0 || bry > 0)
        plutovg_canvas_cubic_to(Canvas, x + w, y + h - bry + bry * k, x + w - brx + brx * k, y + h, x + w - brx, y + h);
    plutovg_canvas_line_to(Canvas, x + blx, y + h);
    if (blx > 0 || bly > 0)
        plutovg_canvas_cubic_to(Canvas, x + blx - blx * k, y + h, x, y + h - bly + bly * k, x, y + h - bly);
    plutovg_canvas_line_to(Canvas, x, y + tly);
    if (tlx > 0 || tly > 0)
        plutovg_canvas_cubic_to(Canvas, x, y + tly - tly * k, x + tlx - tlx * k, y, x + tlx, y);
    plutovg_canvas_close_path(Canvas);
}

static std::vector<plutovg_gradient_stop_t>
Stops(const litehtml::background_layer::gradient_base &Gradient)
{
    std::vector<plutovg_gradient_stop_t> Result;

    for (const auto &Point : Gradient.color_points)
    {
        plutovg_gradient_stop_t Stop;
        Stop.offset = Point.offset;
        Stop.color.r = Channel(Point.color.red);
        Stop.color.g = Channel(Point.color.green);
        Stop.color.b = Channel(Point.color.blue);
        Stop.color.a = Channel(Point.color.alpha);
        Result.push_back(Stop);
    }
    return Result;
}

static plutovg_rect_t
Intersect(const plutovg_rect_t &One, const plutovg_rect_t &Two)
{
    float Left = std::max(One.x, Two.x), Top = std::max(One.y, Two.y);
    float Right = std::min(One.x + One.w, Two.x + Two.w), Bottom = std::min(One.y + One.h, Two.y + Two.h);

    return { Left, Top, std::max(Right - Left, 0.0f), std::max(Bottom - Top, 0.0f) };
}

static plutovg_rect_t
Grow(const plutovg_rect_t &Box, float By)
{
    return { Box.x - By, Box.y - By, Box.w + 2 * By, Box.h + 2 * By };
}

static plutovg_rect_t
Whole(const plutovg_rect_t &Box)
{
    float Left = std::floor(Box.x), Top = std::floor(Box.y);

    return { Left, Top, std::ceil(Box.x + Box.w) - Left, std::ceil(Box.y + Box.h) - Top };
}

Painter::Painter(plutovg_canvas_t *Canvas, const plutovg_rect_t &Area) : m_Canvas(Canvas), m_Area(Whole(Area))
{
    plutovg_matrix_t Identity;

    plutovg_matrix_init_identity(&Identity);
    m_Transforms.push_back(Identity);
    Select(0);
}

Painter::Painter(plutovg_canvas_t *Canvas, const Painter &Parent)
    : m_Canvas(Canvas), m_Left(Parent.m_Left), m_Top(Parent.m_Top), m_Area(Parent.m_Area),
      m_Transforms(Parent.m_Transforms)
{
    Select(m_Transforms.size() - 1);
}

void
Painter::Select(size_t Depth)
{
    plutovg_matrix_t Place, Matrix;

    plutovg_matrix_init_translate(&Place, (float)-m_Left, (float)-m_Top);
    plutovg_matrix_multiply(&Matrix, &m_Transforms[std::min(Depth, m_Transforms.size() - 1)], &Place);
    plutovg_canvas_set_matrix(m_Canvas, &Matrix);
}

bool
Painter::Offset(size_t Depth, int &OffsetX, int &OffsetY) const
{
    const plutovg_matrix_t &Matrix = m_Transforms[std::min(Depth, m_Transforms.size() - 1)];

    if (std::fabs(Matrix.a - 1) > 1e-4f || std::fabs(Matrix.d - 1) > 1e-4f || std::fabs(Matrix.b) > 1e-4f ||
        std::fabs(Matrix.c) > 1e-4f)
        return false;
    OffsetX = (int)std::lround(Matrix.e);
    OffsetY = (int)std::lround(Matrix.f);
    return true;
}

bool
Painter::IsDirect(int &OffsetX, int &OffsetY) const
{
    if (!m_Groups.empty())
        return false;
    for (size_t Depth = 0; Depth < m_Transforms.size(); Depth++)
    {
        if (!Offset(Depth, OffsetX, OffsetY))
            return false;
    }
    return true;
}

void
Painter::Clip(const litehtml::clipping *Chain)
{
    litehtml::clipping::apply(Chain, [this](const litehtml::clipping &Region)
    {
        litehtml::position Box = Region.pos();

        if (!Region.clips_x())
        {
            Box.x = -FarAway;
            Box.width = 2 * FarAway;
        }
        if (!Region.clips_y())
        {
            Box.y = -FarAway;
            Box.height = 2 * FarAway;
        }
        Select((size_t)std::max(Region.transform_depth(), 0));
        plutovg_canvas_new_path(m_Canvas);
        if (Region.clips_x() && Region.clips_y())
            RoundedRect(m_Canvas, Box, Region.radius());
        else
            plutovg_canvas_rect(m_Canvas, Box.x, Box.y, Box.width, Box.height);
        plutovg_canvas_clip(m_Canvas);
    });
    Select(m_Transforms.size() - 1);
}

void
Painter::PushTransform(const litehtml::transform_matrix &Matrix)
{
    plutovg_matrix_t Added, Result;

    plutovg_matrix_init(&Added, (float)Matrix.xx, (float)Matrix.yx, (float)Matrix.xy, (float)Matrix.yy, (float)Matrix.x0,
                        (float)Matrix.y0);
    plutovg_matrix_multiply(&Result, &Added, &m_Transforms.back());
    m_Transforms.push_back(Result);
    Select(m_Transforms.size() - 1);
}

void
Painter::PopTransform()
{
    if (m_Transforms.size() > 1)
        m_Transforms.pop_back();
    Select(m_Transforms.size() - 1);
}

float
Painter::Scale() const
{
    const plutovg_matrix_t &Matrix = m_Transforms.back();

    return std::sqrt(std::fabs(Matrix.a * Matrix.d - Matrix.b * Matrix.c));
}

plutovg_rect_t
Painter::MapBounds(const litehtml::position &Box) const
{
    plutovg_rect_t Source = { Box.x, Box.y, Box.width, Box.height }, Result;

    plutovg_matrix_map_rect(&m_Transforms.back(), &Source, &Result);
    return Result;
}

plutovg_rect_t
Painter::Visible() const
{
    plutovg_surface_t *Surface = plutovg_canvas_get_surface(m_Canvas);
    plutovg_rect_t Pixels = { (float)m_Left, (float)m_Top, (float)plutovg_surface_get_width(Surface),
                              (float)plutovg_surface_get_height(Surface) };

    return Intersect(Pixels, m_Area);
}

void
Painter::PushGroup(const plutovg_rect_t *Bounds)
{
    plutovg_rect_t Box = Visible();
    Group Added;

    if (Bounds)
        Box = Intersect(Box, Whole(*Bounds));
    Added.Outer = m_Canvas;
    Added.OuterLeft = m_Left;
    Added.OuterTop = m_Top;
    Added.Surface.reset(plutovg_surface_create(std::max((int)Box.w, 1), std::max((int)Box.h, 1)));
    if (Added.Surface)
        Added.Canvas.reset(plutovg_canvas_create(Added.Surface.get()));
    if (Added.Canvas)
    {
        m_Canvas = Added.Canvas.get();
        m_Left = (int)Box.x;
        m_Top = (int)Box.y;
    }
    m_Groups.push_back(std::move(Added));
    Select(m_Transforms.size() - 1);
}

void
Painter::PopGroup(float Opacity, plutovg_surface_t *Mask)
{
    if (m_Groups.empty())
        return;
    Group Done = std::move(m_Groups.back());
    int Left = m_Left, Top = m_Top;

    m_Groups.pop_back();
    m_Canvas = Done.Outer;
    m_Left = Done.OuterLeft;
    m_Top = Done.OuterTop;
    if (Done.Canvas)
    {
        if (Mask)
        {
            plutovg_canvas_reset_matrix(Done.Canvas.get());
            plutovg_canvas_set_operator(Done.Canvas.get(), PLUTOVG_OPERATOR_DST_IN);
            plutovg_canvas_set_texture(Done.Canvas.get(), Mask, PLUTOVG_TEXTURE_TYPE_PLAIN, 1.0f, nullptr);
            plutovg_canvas_paint(Done.Canvas.get());
        }
        plutovg_canvas_save(m_Canvas);
        plutovg_canvas_set_opacity(m_Canvas, Opacity);
        DrawPixels(Done.Surface.get(), Left, Top);
        plutovg_canvas_restore(m_Canvas);
    }
    Select(m_Transforms.size() - 1);
}

void
Painter::DrawPixels(plutovg_surface_t *Surface, int Left, int Top)
{
    plutovg_matrix_t Place;

    plutovg_matrix_init_translate(&Place, (float)(Left - m_Left), (float)(Top - m_Top));
    plutovg_canvas_reset_matrix(m_Canvas);
    plutovg_canvas_set_texture(m_Canvas, Surface, PLUTOVG_TEXTURE_TYPE_PLAIN, 1.0f, &Place);
    plutovg_canvas_fill_rect(m_Canvas, (float)(Left - m_Left), (float)(Top - m_Top),
                             (float)plutovg_surface_get_width(Surface), (float)plutovg_surface_get_height(Surface));
}

void
Painter::DrawSurface(plutovg_surface_t *Surface, float X, float Y, const litehtml::clipping *Chain)
{
    int OffsetX, OffsetY;

    plutovg_canvas_save(m_Canvas);
    Clip(Chain);
    if (Offset(m_Transforms.size() - 1, OffsetX, OffsetY))
    {
        DrawPixels(Surface, (int)std::lround(X) + OffsetX, (int)std::lround(Y) + OffsetY);
    }
    else
    {
        plutovg_matrix_t Place;
        plutovg_matrix_init_translate(&Place, X, Y);
        plutovg_canvas_set_texture(m_Canvas, Surface, PLUTOVG_TEXTURE_TYPE_PLAIN, 1.0f, &Place);
        plutovg_canvas_fill_rect(m_Canvas, X, Y, (float)plutovg_surface_get_width(Surface),
                                 (float)plutovg_surface_get_height(Surface));
    }
    plutovg_canvas_restore(m_Canvas);
}

static litehtml::border_radiuses
GrowRadius(const litehtml::border_radiuses &Radius, float By)
{
    litehtml::border_radiuses Result = Radius;

    for (litehtml::pixel_t *Side : { &Result.top_left_x, &Result.top_left_y, &Result.top_right_x, &Result.top_right_y,
                                     &Result.bottom_right_x, &Result.bottom_right_y, &Result.bottom_left_x,
                                     &Result.bottom_left_y })
    {
        if (Side->value() > 0)
            *Side = std::max(Side->value() + By, 0.0f);
    }
    return Result;
}

void
Painter::DrawBoxShadow(const litehtml::position &Box, const litehtml::border_radiuses &Radius,
                       const litehtml::shadow_paint &Shadow, const litehtml::clipping *Chain)
{
    float Spread = Shadow.inset ? -Shadow.spread.value() : Shadow.spread.value();
    float Deviation = std::min(Shadow.blur.value() / 2 * Scale(), MaximumBlur);
    float Margin = std::ceil(Deviation * 3) + 2;
    litehtml::position Shape(Box.x + Shadow.x - Spread, Box.y + Shadow.y - Spread, Box.width + 2 * Spread,
                             Box.height + 2 * Spread);
    litehtml::border_radiuses ShapeRadius = GrowRadius(Radius, Spread);
    plutovg_rect_t Pixels = Whole(Intersect(Grow(MapBounds(Shadow.inset ? Box : Shape), Margin), Grow(Visible(), Margin)));
    bool Empty = Shape.width.value() <= 0 || Shape.height.value() <= 0;

    if (Shadow.color.alpha == 0 || Pixels.w <= 0 || Pixels.h <= 0 || (Empty && !Shadow.inset))
        return;
    SurfacePtr Surface(plutovg_surface_create((int)Pixels.w, (int)Pixels.h));
    CanvasPtr Canvas(Surface ? plutovg_canvas_create(Surface.get()) : nullptr);
    if (!Canvas)
        return;

    Painter Inner(Canvas.get(), *this);
    Inner.m_Left = (int)Pixels.x;
    Inner.m_Top = (int)Pixels.y;
    Inner.Select(m_Transforms.size() - 1);
    SetColor(Canvas.get(), Shadow.color);
    if (Shadow.inset)
    {
        plutovg_canvas_set_fill_rule(Canvas.get(), PLUTOVG_FILL_RULE_EVEN_ODD);
        plutovg_canvas_rect(Canvas.get(), -FarAway, -FarAway, 2 * FarAway, 2 * FarAway);
    }
    if (!Empty)
        RoundedRect(Canvas.get(), Shape, ShapeRadius);
    plutovg_canvas_fill(Canvas.get());
    if (Deviation > 0)
        plutovg_surface_blur(Surface.get(), 0, 0, (int)Pixels.w, (int)Pixels.h, Deviation, Deviation);

    plutovg_canvas_save(m_Canvas);
    Clip(Chain);
    plutovg_canvas_new_path(m_Canvas);
    if (!Shadow.inset)
    {
        plutovg_canvas_set_fill_rule(m_Canvas, PLUTOVG_FILL_RULE_EVEN_ODD);
        plutovg_canvas_rect(m_Canvas, -FarAway, -FarAway, 2 * FarAway, 2 * FarAway);
    }
    RoundedRect(m_Canvas, Box, Radius);
    plutovg_canvas_clip(m_Canvas);
    DrawPixels(Surface.get(), (int)Pixels.x, (int)Pixels.y);
    plutovg_canvas_restore(m_Canvas);
}

void
Painter::FillLayer(const litehtml::background_layer &Layer)
{
    plutovg_canvas_clip_rect(m_Canvas, Layer.clip_box.x, Layer.clip_box.y, Layer.clip_box.width, Layer.clip_box.height);
    RoundedRect(m_Canvas, Layer.border_box, Layer.border_radius);
    plutovg_canvas_fill(m_Canvas);
}

void
Painter::DrawLinearGradient(const litehtml::background_layer &Layer,
                            const litehtml::background_layer::linear_gradient &Gradient, const litehtml::clipping *Chain)
{
    std::vector<plutovg_gradient_stop_t> Points = Stops(Gradient);

    if (Points.empty())
        return;
    plutovg_canvas_save(m_Canvas);
    Clip(Chain);
    plutovg_canvas_set_linear_gradient(m_Canvas, Gradient.start.x, Gradient.start.y, Gradient.end.x, Gradient.end.y,
                                       PLUTOVG_SPREAD_METHOD_PAD, Points.data(), (int)Points.size(), nullptr);
    FillLayer(Layer);
    plutovg_canvas_restore(m_Canvas);
}

void
Painter::DrawRadialGradient(const litehtml::background_layer &Layer,
                            const litehtml::background_layer::radial_gradient &Gradient, const litehtml::clipping *Chain)
{
    std::vector<plutovg_gradient_stop_t> Points = Stops(Gradient);
    float Rx = Gradient.radius.x > 0 ? Gradient.radius.x : 1.0f;
    float Ry = Gradient.radius.y > 0 ? Gradient.radius.y : Rx;
    float Cx = Gradient.position.x, Cy = Gradient.position.y;
    plutovg_matrix_t Matrix;

    if (Points.empty())
        return;
    plutovg_matrix_init_translate(&Matrix, Cx, Cy);
    plutovg_matrix_scale(&Matrix, 1.0f, Ry / Rx);
    plutovg_matrix_translate(&Matrix, -Cx, -Cy);
    plutovg_canvas_save(m_Canvas);
    Clip(Chain);
    plutovg_canvas_set_radial_gradient(m_Canvas, Cx, Cy, Rx, Cx, Cy, 0, PLUTOVG_SPREAD_METHOD_PAD, Points.data(),
                                       (int)Points.size(), &Matrix);
    FillLayer(Layer);
    plutovg_canvas_restore(m_Canvas);
}

static litehtml::web_color
ColorAt(const std::vector<litehtml::background_layer::color_point> &Points, float At)
{
    size_t Next = 0;

    while (Next < Points.size() && Points[Next].offset <= At)
        Next++;
    if (Next == 0)
        return Points.front().color;
    if (Next == Points.size())
        return Points.back().color;
    const litehtml::background_layer::color_point &One = Points[Next - 1], &Two = Points[Next];
    float Part = Two.offset > One.offset ? (At - One.offset) / (Two.offset - One.offset) : 1.0f;
    auto Mix = [Part](litehtml::byte First, litehtml::byte Second)
    {
        return (litehtml::byte)std::lround(First + (Second - First) * Part);
    };
    return litehtml::web_color(Mix(One.color.red, Two.color.red), Mix(One.color.green, Two.color.green),
                               Mix(One.color.blue, Two.color.blue), Mix(One.color.alpha, Two.color.alpha));
}

void
Painter::DrawConicGradient(const litehtml::background_layer &Layer,
                           const litehtml::background_layer::conic_gradient &Gradient, const litehtml::clipping *Chain)
{
    plutovg_rect_t Pixels = Whole(Intersect(Intersect(MapBounds(Layer.clip_box), MapBounds(Layer.border_box)), Visible()));
    plutovg_matrix_t Inverse;

    if (Gradient.color_points.empty() || Pixels.w <= 0 || Pixels.h <= 0 ||
        !plutovg_matrix_invert(&m_Transforms.back(), &Inverse))
        return;
    SurfacePtr Surface(plutovg_surface_create((int)Pixels.w, (int)Pixels.h));
    if (!Surface)
        return;
    for (int Row = 0; Row < (int)Pixels.h; Row++)
    {
        uint32_t *Line = (uint32_t *)(plutovg_surface_get_data(Surface.get()) +
                                      (size_t)Row * plutovg_surface_get_stride(Surface.get()));
        for (int Column = 0; Column < (int)Pixels.w; Column++)
        {
            float X, Y;
            plutovg_matrix_map(&Inverse, Pixels.x + Column + 0.5f, Pixels.y + Row + 0.5f, &X, &Y);
            float Turn = (std::atan2(X - Gradient.position.x, Gradient.position.y - Y) * 57.29577951f - Gradient.angle) / 360;
            litehtml::web_color Color = ColorAt(Gradient.color_points, Turn - std::floor(Turn));
            uint32_t Alpha = Color.alpha;
            Line[Column] = Alpha << 24 | (Color.red * Alpha + 127) / 255 << 16 | (Color.green * Alpha + 127) / 255 << 8 |
                           (Color.blue * Alpha + 127) / 255;
        }
    }
    plutovg_canvas_save(m_Canvas);
    Clip(Chain);
    plutovg_canvas_clip_rect(m_Canvas, Layer.clip_box.x, Layer.clip_box.y, Layer.clip_box.width, Layer.clip_box.height);
    RoundedRect(m_Canvas, Layer.border_box, Layer.border_radius);
    plutovg_canvas_clip(m_Canvas);
    DrawPixels(Surface.get(), (int)Pixels.x, (int)Pixels.y);
    plutovg_canvas_restore(m_Canvas);
}

static plutovg_operator_t
MaskOperator(litehtml::mask_composite Composite)
{
    switch (Composite)
    {
        case litehtml::mask_composite_subtract: return PLUTOVG_OPERATOR_SRC_OUT;
        case litehtml::mask_composite_intersect: return PLUTOVG_OPERATOR_SRC_IN;
        case litehtml::mask_composite_exclude: return PLUTOVG_OPERATOR_XOR;
        default: return PLUTOVG_OPERATOR_SRC_OVER;
    }
}

void
LuminanceToAlpha(plutovg_surface_t *Surface)
{
    for (int Row = 0; Row < plutovg_surface_get_height(Surface); Row++)
    {
        uint32_t *Line = (uint32_t *)(plutovg_surface_get_data(Surface) + (size_t)Row * plutovg_surface_get_stride(Surface));
        for (int Column = 0; Column < plutovg_surface_get_width(Surface); Column++)
        {
            uint32_t Pixel = Line[Column];
            float Light = 0.2126f * (Pixel >> 16 & 255) + 0.7152f * (Pixel >> 8 & 255) + 0.0722f * (Pixel & 255);
            Line[Column] = (uint32_t)std::lround(Light) << 24;
        }
    }
}

void
Painter::PushMask(const std::vector<litehtml::mask_layer> &Layers)
{
    plutovg_rect_t Bounds = {};
    bool Everywhere = false;

    for (const auto &Layer : Layers)
    {
        plutovg_rect_t Box = MapBounds(Layer.clip_box);

        Everywhere = Everywhere || Layer.no_clip;
        if (Bounds.w > 0 && Bounds.h > 0)
        {
            float Right = std::max(Bounds.x + Bounds.w, Box.x + Box.w), Bottom = std::max(Bounds.y + Bounds.h, Box.y + Box.h);
            Box.x = std::min(Bounds.x, Box.x);
            Box.y = std::min(Bounds.y, Box.y);
            Box.w = Right - Box.x;
            Box.h = Bottom - Box.y;
        }
        Bounds = Box;
    }
    PushGroup(Everywhere ? nullptr : &Bounds);
    m_Masks.push_back(Layers);
}

void
MaskSource(const litehtml::mask_layer &Layer, litehtml::background &Source, litehtml::background_layer &Place)
{
    Place.origin_box = Layer.origin_box;
    Place.repeat = Layer.repeat;
    Place.clip_box = Layer.no_clip ? litehtml::position(-FarAway, -FarAway, 2 * FarAway, 2 * FarAway) : Layer.clip_box;
    Place.border_box = Place.clip_box;
    Source.m_image.push_back(Layer.source);
}

void
Painter::PopMask(const std::function<void(Painter &, const litehtml::background &, const litehtml::background_layer &)> &Draw)
{
    if (m_Masks.empty() || m_Groups.empty())
        return;
    std::vector<litehtml::mask_layer> Layers = std::move(m_Masks.back());
    plutovg_surface_t *Group = m_Groups.back().Surface.get();
    int Width = Group ? plutovg_surface_get_width(Group) : 1, Height = Group ? plutovg_surface_get_height(Group) : 1;
    SurfacePtr Mask(plutovg_surface_create(Width, Height));
    CanvasPtr Canvas(Mask ? plutovg_canvas_create(Mask.get()) : nullptr);

    m_Masks.pop_back();
    for (size_t Index = Layers.size(); Canvas && Index-- > 0;)
    {
        const litehtml::mask_layer &Layer = Layers[Index];
        SurfacePtr Drawn(plutovg_surface_create(Width, Height));
        CanvasPtr Inner(Drawn ? plutovg_canvas_create(Drawn.get()) : nullptr);
        litehtml::background Source;
        litehtml::background_layer Place;

        if (!Inner)
            continue;
        MaskSource(Layer, Source, Place);
        Painter Paint(Inner.get(), *this);
        Draw(Paint, Source, Place);
        if (Layer.mode == litehtml::mask_mode_luminance)
            LuminanceToAlpha(Drawn.get());
        plutovg_canvas_set_operator(Canvas.get(), Index + 1 == Layers.size() ? PLUTOVG_OPERATOR_SRC_OVER
                                                                             : MaskOperator(Layer.composite));
        plutovg_canvas_set_texture(Canvas.get(), Drawn.get(), PLUTOVG_TEXTURE_TYPE_PLAIN, 1.0f, nullptr);
        plutovg_canvas_paint(Canvas.get());
    }
    PopGroup(Canvas ? 1.0f : 0.0f, Mask.get());
}

void
CoverageToColor(uint32_t *Pixels, const uint32_t *Coverage, int Count, const litehtml::web_color &Color)
{
    for (int Index = 0; Index < Count; Index++)
    {
        uint32_t Covered = ((Coverage[Index] & 255) + (Coverage[Index] >> 8 & 255) + (Coverage[Index] >> 16 & 255) + 1) / 3;
        uint32_t Alpha = (Covered * Color.alpha + 127) / 255;

        Pixels[Index] = Alpha << 24 | (Color.red * Alpha + 127) / 255 << 16 | (Color.green * Alpha + 127) / 255 << 8 |
                        (Color.blue * Alpha + 127) / 255;
    }
}

bool
IsDataUrl(const std::string &Url)
{
    static const char Scheme[] = "data:";

    for (size_t Index = 0; Index < 5; Index++)
    {
        if (Index >= Url.size() || (Url[Index] | 0x20) != (Scheme[Index] | 0x20))
            return false;
    }
    return true;
}

static int
HexDigit(char Digit)
{
    if (Digit >= '0' && Digit <= '9')
        return Digit - '0';
    if (Digit >= 'a' && Digit <= 'f')
        return Digit - 'a' + 10;
    if (Digit >= 'A' && Digit <= 'F')
        return Digit - 'A' + 10;
    return -1;
}

static bool
DecodeBase64(const std::string &Text, std::string &Data)
{
    uint32_t Bits = 0;
    int Count = 0;

    for (char Character : Text)
    {
        int Value;
        if (Character >= 'A' && Character <= 'Z')
            Value = Character - 'A';
        else if (Character >= 'a' && Character <= 'z')
            Value = Character - 'a' + 26;
        else if (Character >= '0' && Character <= '9')
            Value = Character - '0' + 52;
        else if (Character == '+')
            Value = 62;
        else if (Character == '/')
            Value = 63;
        else if (Character == '=')
            break;
        else if (Character == ' ' || Character == '\t' || Character == '\r' || Character == '\n' || Character == '\f')
            continue;
        else
            return false;
        Bits = Bits << 6 | (uint32_t)Value;
        Count += 6;
        if (Count >= 8)
        {
            Count -= 8;
            Data += (char)(Bits >> Count & 255);
        }
    }
    return true;
}

bool
DecodeDataUrl(const std::string &Url, std::string &Data)
{
    size_t Comma = Url.find(',');
    std::string Header, Body;

    Data.clear();
    if (!IsDataUrl(Url) || Comma == std::string::npos)
        return false;
    Header = Url.substr(5, Comma - 5);
    for (char &Character : Header)
        Character = Character >= 'A' && Character <= 'Z' ? (char)(Character + 32) : Character;
    while (!Header.empty() && Header.back() == ' ')
        Header.pop_back();
    for (size_t Index = Comma + 1; Index < Url.size(); Index++)
    {
        if (Url[Index] == '%' && Index + 2 < Url.size() && HexDigit(Url[Index + 1]) >= 0 && HexDigit(Url[Index + 2]) >= 0)
        {
            Body += (char)(HexDigit(Url[Index + 1]) << 4 | HexDigit(Url[Index + 2]));
            Index += 2;
        }
        else
        {
            Body += Url[Index];
        }
    }
    if (Header.size() >= 7 && Header.compare(Header.size() - 7, 7, ";base64") == 0)
        return DecodeBase64(Body, Data);
    Data.swap(Body);
    return true;
}

void
Painter::DrawSvg(SvgImage &Image, const litehtml::position &Box, const litehtml::web_color &Color,
                 const litehtml::svg_paint &Fill, const litehtml::clipping *Chain)
{
    int Width = (int)std::lround(Box.width.value()), Height = (int)std::lround(Box.height.value());
    plutovg_surface_t *Drawn = Image.Render(Width, Height, (int)std::ceil(Width * Scale()), (int)std::ceil(Height * Scale()),
                                            Color, Fill);
    plutovg_matrix_t Place;

    if (!Drawn)
        return;
    plutovg_matrix_init_translate(&Place, Box.x, Box.y);
    plutovg_matrix_scale(&Place, Box.width / plutovg_surface_get_width(Drawn), Box.height / plutovg_surface_get_height(Drawn));
    plutovg_canvas_save(m_Canvas);
    Clip(Chain);
    plutovg_canvas_set_texture(m_Canvas, Drawn, PLUTOVG_TEXTURE_TYPE_PLAIN, 1.0f, &Place);
    plutovg_canvas_fill_rect(m_Canvas, Box.x, Box.y, Box.width, Box.height);
    plutovg_canvas_restore(m_Canvas);
}

std::unique_ptr<SvgImage>
SvgImage::Load(const std::string &Code)
{
    auto Document = lunasvg::Document::loadFromData(Code.data(), Code.size());
    if (!Document)
        return nullptr;

    std::unique_ptr<SvgImage> Result(new SvgImage);
    Result->m_Code = Code;
    Result->m_Size = litehtml::size(Document->width(), Document->height());
    return Result;
}

plutovg_surface_t *
SvgImage::Render(int Width, int Height, int PixelWidth, int PixelHeight, const litehtml::web_color &Color,
                 const litehtml::svg_paint &Fill)
{
    char ColorText[8], FillText[8], Key[96];
    bool Plain = Fill.type == litehtml::svg_paint::paint_color;

    if (Width <= 0 || Height <= 0 || PixelWidth <= 0 || PixelHeight <= 0)
        return nullptr;
    PixelWidth = std::min(PixelWidth, MaximumSvgSide);
    PixelHeight = std::min(PixelHeight, MaximumSvgSide);
    snprintf(ColorText, sizeof(ColorText), "#%02x%02x%02x", Color.red, Color.green, Color.blue);
    snprintf(FillText, sizeof(FillText), "#%02x%02x%02x", Fill.color.red, Fill.color.green, Fill.color.blue);
    snprintf(Key, sizeof(Key), "%d,%d,%d,%d,%s,%d,%s,%d", Width, Height, PixelWidth, PixelHeight, ColorText, (int)Fill.type,
             FillText, Fill.color.alpha);
    auto Known = m_Rendered.find(Key);
    if (Known != m_Rendered.end())
        return Known->second.get();

    auto Document = lunasvg::Document::loadFromData(m_Code.data(), m_Code.size());
    if (!Document)
        return nullptr;
    lunasvg::Element Root = Document->documentElement();
    Root.setAttribute("width", std::to_string(Width));
    Root.setAttribute("height", std::to_string(Height));
    Root.setAttribute("color", ColorText);
    if (Fill.type == litehtml::svg_paint::paint_none)
        Root.setAttribute("fill", "none");
    else if (Plain)
        Root.setAttribute("fill", FillText);
    if (Plain && Fill.color.alpha < 255)
        Root.setAttribute("fill-opacity", std::to_string(Channel(Fill.color.alpha)));
    Document->forceLayout();

    lunasvg::Bitmap Bitmap = Document->renderToBitmap(PixelWidth, PixelHeight);
    if (Bitmap.isNull())
        return nullptr;
    SurfacePtr Surface(plutovg_surface_create(Bitmap.width(), Bitmap.height()));
    if (!Surface)
        return nullptr;
    for (int Row = 0; Row < Bitmap.height(); Row++)
    {
        memcpy(plutovg_surface_get_data(Surface.get()) + (size_t)Row * plutovg_surface_get_stride(Surface.get()),
               Bitmap.data() + (size_t)Row * Bitmap.stride(), (size_t)Bitmap.width() * 4);
    }
    if (m_Rendered.size() >= MaximumRenderedSizes)
        m_Rendered.clear();
    return (m_Rendered[Key] = std::move(Surface)).get();
}

}
