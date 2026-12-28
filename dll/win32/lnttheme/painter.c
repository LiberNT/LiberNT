/*
 * PROJECT:     LiberNT theme engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Antialiased painter for widget styles: shapes, pens and brushes drawn through plutovg
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "painter.h"

#include <plutovg.h>

#include <math.h>
#include <stdlib.h>

#define KAPPA 0.55228474983079356

struct _LNT_PAINTER
{
    plutovg_surface_t *Surface;
    plutovg_canvas_t *Canvas;
    double Scale;
    double Rotation;
    double CenterX;
    double CenterY;
    int HasPen;
    int HasBrush;
    double Pen[4];
    double PenWidth;
    LNT_PEN_JOIN Join;
    LNT_PEN_CAP Cap;
    double Brush[4];
    double Opacity;
};

LNT_PAINTER *
LntPainterCreate(unsigned int *Data, int Width, int Height, double Scale)
{
    LNT_PAINTER *Painter;

    if (!Data || Width <= 0 || Height <= 0)
        return NULL;
    Painter = (LNT_PAINTER *)calloc(1, sizeof(*Painter));
    if (!Painter)
        return NULL;
    Painter->Surface = plutovg_surface_create_for_data((unsigned char *)Data, Width, Height, Width * 4);
    Painter->Canvas = Painter->Surface ? plutovg_canvas_create(Painter->Surface) : NULL;
    if (!Painter->Canvas)
    {
        LntPainterDestroy(Painter);
        return NULL;
    }
    Painter->Scale = Scale > 0.0 ? Scale : 1.0;
    Painter->Opacity = 1.0;
    Painter->HasPen = 1;
    Painter->Pen[3] = 1.0;
    Painter->PenWidth = 1.0;
    Painter->Join = LntPenJoinBevel;
    Painter->Cap = LntPenCapSquare;
    return Painter;
}

void
LntPainterDestroy(LNT_PAINTER *Painter)
{
    if (!Painter)
        return;
    if (Painter->Canvas)
        plutovg_canvas_destroy(Painter->Canvas);
    if (Painter->Surface)
        plutovg_surface_destroy(Painter->Surface);
    free(Painter);
}

void
LntPainterSetPen(LNT_PAINTER *Painter, const double Color[4], double Width, LNT_PEN_JOIN Join, LNT_PEN_CAP Cap)
{
    Painter->HasPen = 1;
    Painter->Pen[0] = Color[0];
    Painter->Pen[1] = Color[1];
    Painter->Pen[2] = Color[2];
    Painter->Pen[3] = Color[3];
    Painter->PenWidth = Width;
    Painter->Join = Join;
    Painter->Cap = Cap;
}

void
LntPainterSetNoPen(LNT_PAINTER *Painter)
{
    Painter->HasPen = 0;
}

void
LntPainterSetBrush(LNT_PAINTER *Painter, const double Color[4])
{
    Painter->HasBrush = 1;
    Painter->Brush[0] = Color[0];
    Painter->Brush[1] = Color[1];
    Painter->Brush[2] = Color[2];
    Painter->Brush[3] = Color[3];
}

void
LntPainterSetNoBrush(LNT_PAINTER *Painter)
{
    Painter->HasBrush = 0;
}

void
LntPainterSetOpacity(LNT_PAINTER *Painter, double Opacity)
{
    Painter->Opacity = Opacity < 0.0 ? 0.0 : Opacity > 1.0 ? 1.0 : Opacity;
}

void
LntPainterRotate(LNT_PAINTER *Painter, double Degrees, double CenterX, double CenterY)
{
    Painter->Rotation = Degrees;
    Painter->CenterX = CenterX;
    Painter->CenterY = CenterY;
}

void
LntPainterResetTransform(LNT_PAINTER *Painter)
{
    Painter->Rotation = 0.0;
}

static void
ApplyTransform(LNT_PAINTER *Painter)
{
    plutovg_matrix_t Matrix;

    plutovg_matrix_init_scale(&Matrix, (float)Painter->Scale, (float)Painter->Scale);
    if (Painter->Rotation != 0.0)
    {
        plutovg_matrix_translate(&Matrix, (float)Painter->CenterX, (float)Painter->CenterY);
        plutovg_matrix_rotate(&Matrix, (float)(Painter->Rotation * 3.14159265358979323846 / 180.0));
        plutovg_matrix_translate(&Matrix, (float)-Painter->CenterX, (float)-Painter->CenterY);
    }
    plutovg_canvas_set_matrix(Painter->Canvas, &Matrix);
}

static void
DrawPath(LNT_PAINTER *Painter, plutovg_path_t *Path, int Closed)
{
    plutovg_canvas_t *Canvas = Painter->Canvas;

    ApplyTransform(Painter);
    plutovg_canvas_set_opacity(Canvas, (float)Painter->Opacity);
    if (Painter->HasBrush && Closed)
    {
        plutovg_canvas_set_rgba(Canvas, (float)Painter->Brush[0], (float)Painter->Brush[1], (float)Painter->Brush[2],
                                (float)Painter->Brush[3]);
        plutovg_canvas_set_fill_rule(Canvas, PLUTOVG_FILL_RULE_NON_ZERO);
        plutovg_canvas_fill_path(Canvas, Path);
    }
    if (Painter->HasPen && Painter->PenWidth > 0.0)
    {
        plutovg_canvas_set_rgba(Canvas, (float)Painter->Pen[0], (float)Painter->Pen[1], (float)Painter->Pen[2],
                                (float)Painter->Pen[3]);
        plutovg_canvas_set_line_width(Canvas, (float)Painter->PenWidth);
        plutovg_canvas_set_line_join(Canvas, Painter->Join == LntPenJoinMiter  ? PLUTOVG_LINE_JOIN_MITER
                                             : Painter->Join == LntPenJoinRound ? PLUTOVG_LINE_JOIN_ROUND
                                                                                : PLUTOVG_LINE_JOIN_BEVEL);
        plutovg_canvas_set_line_cap(Canvas, Painter->Cap == LntPenCapRound    ? PLUTOVG_LINE_CAP_ROUND
                                            : Painter->Cap == LntPenCapFlat ? PLUTOVG_LINE_CAP_BUTT
                                                                            : PLUTOVG_LINE_CAP_SQUARE);
        plutovg_canvas_set_miter_limit(Canvas, 2.0f);
        plutovg_canvas_stroke_path(Canvas, Path);
    }
}

static void
AddCorner(plutovg_path_t *Path, int Round, double CornerX, double CornerY, double FromX, double FromY, double ToX,
          double ToY)
{
    if (!Round)
    {
        plutovg_path_line_to(Path, (float)CornerX, (float)CornerY);
        plutovg_path_line_to(Path, (float)ToX, (float)ToY);
        return;
    }
    plutovg_path_cubic_to(Path, (float)(FromX + (CornerX - FromX) * KAPPA), (float)(FromY + (CornerY - FromY) * KAPPA),
                          (float)(ToX + (CornerX - ToX) * KAPPA), (float)(ToY + (CornerY - ToY) * KAPPA), (float)ToX,
                          (float)ToY);
}

void
LntPainterCornerRect(LNT_PAINTER *Painter, double X, double Y, double Width, double Height, unsigned int Corners,
                     double Radius)
{
    plutovg_path_t *Path;
    double Right = X + Width, Bottom = Y + Height, Rx = Radius, Ry = Radius;
    double Left[2], Top[2], RightX[2], BottomY[2];

    if (Width <= 0.0 || Height <= 0.0)
        return;
    if (((Corners & LNT_CORNER_TOP_LEFT) && (Corners & LNT_CORNER_TOP_RIGHT)) ||
        ((Corners & LNT_CORNER_BOTTOM_LEFT) && (Corners & LNT_CORNER_BOTTOM_RIGHT)))
        Rx = Rx < Width / 2.0 ? Rx : Width / 2.0;
    if (((Corners & LNT_CORNER_TOP_LEFT) && (Corners & LNT_CORNER_BOTTOM_LEFT)) ||
        ((Corners & LNT_CORNER_TOP_RIGHT) && (Corners & LNT_CORNER_BOTTOM_RIGHT)))
        Ry = Ry < Height / 2.0 ? Ry : Height / 2.0;
    if (Rx <= 0.0 || Ry <= 0.0)
        Corners = 0;
    Left[0] = Corners & LNT_CORNER_TOP_LEFT ? Rx : 0.0;
    Left[1] = Corners & LNT_CORNER_TOP_LEFT ? Ry : 0.0;
    Top[0] = Corners & LNT_CORNER_TOP_RIGHT ? Rx : 0.0;
    Top[1] = Corners & LNT_CORNER_TOP_RIGHT ? Ry : 0.0;
    RightX[0] = Corners & LNT_CORNER_BOTTOM_RIGHT ? Rx : 0.0;
    RightX[1] = Corners & LNT_CORNER_BOTTOM_RIGHT ? Ry : 0.0;
    BottomY[0] = Corners & LNT_CORNER_BOTTOM_LEFT ? Rx : 0.0;
    BottomY[1] = Corners & LNT_CORNER_BOTTOM_LEFT ? Ry : 0.0;
    Path = plutovg_path_create();
    if (!Path)
        return;
    plutovg_path_move_to(Path, (float)X, (float)(Y + Left[1]));
    if (Corners & LNT_CORNER_TOP_LEFT)
        AddCorner(Path, 1, X, Y, X, Y + Left[1], X + Left[0], Y);
    plutovg_path_line_to(Path, (float)(Right - Top[0]), (float)Y);
    if (Corners & LNT_CORNER_TOP_RIGHT)
        AddCorner(Path, 1, Right, Y, Right - Top[0], Y, Right, Y + Top[1]);
    plutovg_path_line_to(Path, (float)Right, (float)(Bottom - RightX[1]));
    if (Corners & LNT_CORNER_BOTTOM_RIGHT)
        AddCorner(Path, 1, Right, Bottom, Right, Bottom - RightX[1], Right - RightX[0], Bottom);
    plutovg_path_line_to(Path, (float)(X + BottomY[0]), (float)Bottom);
    if (Corners & LNT_CORNER_BOTTOM_LEFT)
        AddCorner(Path, 1, X, Bottom, X + BottomY[0], Bottom, X, Bottom - BottomY[1]);
    plutovg_path_close(Path);
    DrawPath(Painter, Path, 1);
    plutovg_path_destroy(Path);
}

void
LntPainterRect(LNT_PAINTER *Painter, double X, double Y, double Width, double Height)
{
    LntPainterCornerRect(Painter, X, Y, Width, Height, 0, 0.0);
}

void
LntPainterRoundedRect(LNT_PAINTER *Painter, double X, double Y, double Width, double Height, double Radius)
{
    LntPainterCornerRect(Painter, X, Y, Width, Height, LNT_CORNER_TOP_LEFT | LNT_CORNER_TOP_RIGHT |
                         LNT_CORNER_BOTTOM_RIGHT | LNT_CORNER_BOTTOM_LEFT, Radius);
}

void
LntPainterEllipse(LNT_PAINTER *Painter, double X, double Y, double Width, double Height)
{
    plutovg_path_t *Path;

    if (Width <= 0.0 || Height <= 0.0)
        return;
    Path = plutovg_path_create();
    if (!Path)
        return;
    plutovg_path_add_ellipse(Path, (float)(X + Width / 2.0), (float)(Y + Height / 2.0), (float)(Width / 2.0),
                             (float)(Height / 2.0));
    DrawPath(Painter, Path, 1);
    plutovg_path_destroy(Path);
}

void
LntPainterPolyline(LNT_PAINTER *Painter, const double *Points, int Count)
{
    plutovg_path_t *Path;

    if (Count < 2)
        return;
    Path = plutovg_path_create();
    if (!Path)
        return;
    plutovg_path_move_to(Path, (float)Points[0], (float)Points[1]);
    for (int i = 1; i < Count; i++)
        plutovg_path_line_to(Path, (float)Points[2 * i], (float)Points[2 * i + 1]);
    DrawPath(Painter, Path, 0);
    plutovg_path_destroy(Path);
}
