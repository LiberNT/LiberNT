/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Drawing that needs no Windows API: groups, masks, shadows, transforms, gradients and SVG
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 *              Copyright 2026 Sabaoon Ullah <165472223+sabaoongfx@users.noreply.github.com>
 */

#pragma once

#include <litehtml.h>
#include <plutovg.h>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace lntweb
{

static const float MaximumBlur = 150.0f;

struct SurfaceDeleter
{
    void operator()(plutovg_surface_t *Surface) const { plutovg_surface_destroy(Surface); }
};

struct CanvasDeleter
{
    void operator()(plutovg_canvas_t *Canvas) const { plutovg_canvas_destroy(Canvas); }
};

typedef std::unique_ptr<plutovg_surface_t, SurfaceDeleter> SurfacePtr;
typedef std::unique_ptr<plutovg_canvas_t, CanvasDeleter> CanvasPtr;

class SvgImage;

/* Page coordinates pass through Transforms.back() to window pixels; Left and Top place the current canvas there */
class Painter
{
public:
    Painter(plutovg_canvas_t *Canvas, const plutovg_rect_t &Area);
    Painter(plutovg_canvas_t *Canvas, const Painter &Parent);

    plutovg_canvas_t *Canvas() const { return m_Canvas; }
    bool IsDirect(int &OffsetX, int &OffsetY) const;
    bool Offset(size_t Depth, int &OffsetX, int &OffsetY) const;

    void Clip(const litehtml::clipping *Chain);
    void PushTransform(const litehtml::transform_matrix &Matrix);
    void PopTransform();
    void PushGroup(const plutovg_rect_t *Bounds = nullptr);
    void PopGroup(float Opacity, plutovg_surface_t *Mask = nullptr);
    void PushMask(const std::vector<litehtml::mask_layer> &Layers);
    void PopMask(const std::function<void(Painter &, const litehtml::background &, const litehtml::background_layer &)> &Draw);
    plutovg_rect_t MapBounds(const litehtml::position &Box) const;

    void DrawSurface(plutovg_surface_t *Surface, float X, float Y, const litehtml::clipping *Chain);
    void DrawBoxShadow(const litehtml::position &Box, const litehtml::border_radiuses &Radius,
                       const litehtml::shadow_paint &Shadow, const litehtml::clipping *Chain);
    void DrawLinearGradient(const litehtml::background_layer &Layer,
                            const litehtml::background_layer::linear_gradient &Gradient, const litehtml::clipping *Chain);
    void DrawRadialGradient(const litehtml::background_layer &Layer,
                            const litehtml::background_layer::radial_gradient &Gradient, const litehtml::clipping *Chain);
    void DrawConicGradient(const litehtml::background_layer &Layer,
                           const litehtml::background_layer::conic_gradient &Gradient, const litehtml::clipping *Chain);
    void DrawSvg(SvgImage &Image, const litehtml::position &Box, const litehtml::web_color &Color,
                 const litehtml::svg_paint &Fill, const litehtml::clipping *Chain);
    float Scale() const;

private:
    struct Group
    {
        SurfacePtr Surface;
        CanvasPtr Canvas;
        plutovg_canvas_t *Outer;
        int OuterLeft;
        int OuterTop;
    };

    void Select(size_t Depth);
    plutovg_rect_t Visible() const;
    void FillLayer(const litehtml::background_layer &Layer);
    void DrawPixels(plutovg_surface_t *Surface, int Left, int Top);

    plutovg_canvas_t *m_Canvas;
    int m_Left = 0;
    int m_Top = 0;
    plutovg_rect_t m_Area;
    std::vector<plutovg_matrix_t> m_Transforms;
    std::vector<Group> m_Groups;
    std::vector<std::vector<litehtml::mask_layer>> m_Masks;
};

class SvgImage
{
public:
    static std::unique_ptr<SvgImage> Load(const std::string &Code);
    litehtml::size Size() const { return m_Size; }
    const std::string &Code() const { return m_Code; }
    plutovg_surface_t *Render(int Width, int Height, int PixelWidth, int PixelHeight, const litehtml::web_color &Color,
                              const litehtml::svg_paint &Fill);

private:
    std::string m_Code;
    litehtml::size m_Size;
    std::map<std::string, SurfacePtr> m_Rendered;
};

void MaskSource(const litehtml::mask_layer &Layer, litehtml::background &Source, litehtml::background_layer &Place);
void SetColor(plutovg_canvas_t *Canvas, const litehtml::web_color &Color);
void RoundedRect(plutovg_canvas_t *Canvas, const litehtml::position &Box, const litehtml::border_radiuses &Radius);
void LuminanceToAlpha(plutovg_surface_t *Surface);
void CoverageToColor(uint32_t *Pixels, const uint32_t *Coverage, int Count, const litehtml::web_color &Color);
bool IsDataUrl(const std::string &Url);
bool DecodeDataUrl(const std::string &Url, std::string &Data);

}
