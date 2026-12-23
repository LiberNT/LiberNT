/*
 * PROJECT:     LiberNT theme engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Antialiased painter for widget styles: shapes, pens and brushes drawn through plutovg
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef struct _LNT_PAINTER LNT_PAINTER;

typedef enum _LNT_PEN_JOIN
{
    LntPenJoinMiter,
    LntPenJoinRound,
    LntPenJoinBevel
} LNT_PEN_JOIN;

typedef enum _LNT_PEN_CAP
{
    LntPenCapFlat,
    LntPenCapSquare,
    LntPenCapRound
} LNT_PEN_CAP;

#define LNT_CORNER_TOP_LEFT     0x1
#define LNT_CORNER_TOP_RIGHT    0x2
#define LNT_CORNER_BOTTOM_RIGHT 0x4
#define LNT_CORNER_BOTTOM_LEFT  0x8

LNT_PAINTER *LntPainterCreate(unsigned int *Data, int Width, int Height, double Scale);
void LntPainterDestroy(LNT_PAINTER *Painter);
void LntPainterSetPen(LNT_PAINTER *Painter, const double Color[4], double Width, LNT_PEN_JOIN Join, LNT_PEN_CAP Cap);
void LntPainterSetNoPen(LNT_PAINTER *Painter);
void LntPainterSetBrush(LNT_PAINTER *Painter, const double Color[4]);
void LntPainterSetNoBrush(LNT_PAINTER *Painter);
void LntPainterSetOpacity(LNT_PAINTER *Painter, double Opacity);
void LntPainterRotate(LNT_PAINTER *Painter, double Degrees, double CenterX, double CenterY);
void LntPainterResetTransform(LNT_PAINTER *Painter);
void LntPainterRect(LNT_PAINTER *Painter, double X, double Y, double Width, double Height);
void LntPainterRoundedRect(LNT_PAINTER *Painter, double X, double Y, double Width, double Height, double Radius);
void LntPainterCornerRect(LNT_PAINTER *Painter, double X, double Y, double Width, double Height, unsigned int Corners,
                          double Radius);
void LntPainterEllipse(LNT_PAINTER *Painter, double X, double Y, double Width, double Height);
void LntPainterPolyline(LNT_PAINTER *Painter, const double *Points, int Count);

#ifdef __cplusplus
}
#endif
