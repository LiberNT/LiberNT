/*
 * PROJECT:     LiberNT theme engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Nine-part frames of Plasma styles: borders, corners, centre, margins and hints
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "lntthemep.h"

#include <cmath>

namespace LntTheme
{

struct FrameLayout
{
    std::string Prefix;
    double TopHeight, BottomHeight, LeftWidth, RightWidth;
    double TopMargin, BottomMargin, LeftMargin, RightMargin;
    bool TileCenter, StretchBorders, NoBorderPadding, ComposeOverBorder;
};

struct Section
{
    double X, Y, Width, Height;
};

static Box
ElementSize(const SvgImage &Image, const std::string &Id)
{
    Box Result = { 0.0, 0.0, 0.0, 0.0 };

    if (Image.ElementBox(Id, Result))
    {
        Result.Width = floor(Result.Width + 0.5);
        Result.Height = floor(Result.Height + 0.5);
    }
    return Result;
}

static FrameLayout
Layout(const SvgImage &Image, const std::string &Requested, DWORD Borders)
{
    FrameLayout Frame = {};
    Box Hint;
    static const struct
    {
        const char *Side;
        DWORD Border;
        bool Vertical;
    } Sides[] = { { "top", LNT_FRAME_BORDER_TOP, true },
                  { "bottom", LNT_FRAME_BORDER_BOTTOM, true },
                  { "left", LNT_FRAME_BORDER_LEFT, false },
                  { "right", LNT_FRAME_BORDER_RIGHT, false } };
    double *Thickness[] = { &Frame.TopHeight, &Frame.BottomHeight, &Frame.LeftWidth, &Frame.RightWidth };
    double *Margin[] = { &Frame.TopMargin, &Frame.BottomMargin, &Frame.LeftMargin, &Frame.RightMargin };

    if (!Requested.empty() && Image.HasElement(Requested + "-center"))
        Frame.Prefix = Requested + "-";
    for (int i = 0; i < 4; i++)
    {
        Box Piece = ElementSize(Image, Frame.Prefix + Sides[i].Side);
        double Fixed = Sides[i].Vertical ? Piece.Height : Piece.Width;
        double FixedMargin = Fixed;

        if (Image.ElementBox(Frame.Prefix + "hint-" + Sides[i].Side + "-margin", Hint))
            FixedMargin = Sides[i].Vertical ? Hint.Height : Hint.Width;
        if (Borders & Sides[i].Border)
        {
            *Thickness[i] = Fixed;
            *Margin[i] = FixedMargin;
        }
    }
    Frame.TileCenter = Image.HasElement("hint-tile-center") || Image.HasElement(Frame.Prefix + "hint-tile-center");
    Frame.NoBorderPadding =
        Image.HasElement("hint-no-border-padding") || Image.HasElement(Frame.Prefix + "hint-no-border-padding");
    Frame.StretchBorders =
        Image.HasElement("hint-stretch-borders") || Image.HasElement(Frame.Prefix + "hint-stretch-borders");
    Frame.ComposeOverBorder = Image.HasElement(Frame.Prefix + "hint-compose-over-border") &&
                              Image.HasElement("mask-" + Frame.Prefix + "center");
    return Frame;
}

static Section
SectionRect(DWORD Borders, const Section &Content, double Width, double Height)
{
    double Right = Content.X + Content.Width, Bottom = Content.Y + Content.Height;

    switch (Borders)
    {
        case LNT_FRAME_BORDER_TOP: return Section{ Content.X, 0.0, Content.Width, Content.Y };
        case LNT_FRAME_BORDER_BOTTOM: return Section{ Content.X, Bottom, Content.Width, Height - Bottom };
        case LNT_FRAME_BORDER_LEFT: return Section{ 0.0, Content.Y, Content.X, Content.Height };
        case LNT_FRAME_BORDER_RIGHT: return Section{ Right, Content.Y, Width - Right, Content.Height };
        case LNT_FRAME_BORDER_TOP | LNT_FRAME_BORDER_LEFT: return Section{ 0.0, 0.0, Content.X, Content.Y };
        case LNT_FRAME_BORDER_TOP | LNT_FRAME_BORDER_RIGHT: return Section{ Right, 0.0, Width - Right, Content.Y };
        case LNT_FRAME_BORDER_BOTTOM | LNT_FRAME_BORDER_LEFT:
            return Section{ 0.0, Bottom, Content.X, Height - Bottom };
        case LNT_FRAME_BORDER_BOTTOM | LNT_FRAME_BORDER_RIGHT:
            return Section{ Right, Bottom, Width - Right, Height - Bottom };
        default: return Content;
    }
}

enum PaintMode
{
    PaintSource,
    PaintOver
};

static UINT32
ByteMultiply(UINT32 Pixel, UINT32 Alpha)
{
    UINT32 Result = 0;

    for (int Shift = 0; Shift < 32; Shift += 8)
    {
        UINT32 Product = ((Pixel >> Shift) & 0xFF) * Alpha;

        Result |= ((Product + (Product >> 8) + 0x80) >> 8) << Shift;
    }
    return Result;
}

static UINT32
BlendOver(UINT32 Pixel, UINT32 Under)
{
    UINT32 Keep = 255 - (Pixel >> 24), Kept, Result = 0;

    if (Keep == 0)
        return Pixel;
    Kept = ByteMultiply(Under, Keep);
    for (int Shift = 0; Shift < 32; Shift += 8)
    {
        UINT32 Channel = ((Pixel >> Shift) & 0xFF) + ((Kept >> Shift) & 0xFF);

        Result |= (Channel > 255 ? 255 : Channel) << Shift;
    }
    return Result;
}

static void
Put(Pixels &Target, INT X, INT Y, UINT32 Pixel, PaintMode Mode)
{
    UINT32 &Destination = Target.Data[(size_t)Y * Target.Width + X];

    Destination = Mode == PaintSource ? Pixel : BlendOver(Pixel, Destination);
}

static Section
SnapSection(const Section &Area)
{
    Section Result;

    Result.X = floor(Area.X + 0.5);
    Result.Y = floor(Area.Y + 0.5);
    Result.Width = ceil(Area.X + Area.Width - Result.X);
    Result.Height = ceil(Area.Y + Area.Height - Result.Y);
    return Result;
}

static void
RenderPiece(const SvgImage &Image, const std::string &Id, INT Width, INT Height, Pixels &Piece)
{
    Piece.Resize(Width, Height);
    if (Piece.Width && Piece.Height)
        Image.RenderElement(Id, Piece, 0.0, 0.0, Piece.Width, Piece.Height);
}

static UINT32
SampleBilinear(const Pixels &Source, double X, double Y)
{
    INT X0 = (INT)floor(X), Y0 = (INT)floor(Y);
    double Fx = X - X0, Fy = Y - Y0;
    UINT32 Result = 0;
    auto At = [&Source](INT Px, INT Py) {
        Px = Px < 0 ? 0 : (Px >= Source.Width ? Source.Width - 1 : Px);
        Py = Py < 0 ? 0 : (Py >= Source.Height ? Source.Height - 1 : Py);
        return Source.Data[(size_t)Py * Source.Width + Px];
    };
    UINT32 P00 = At(X0, Y0), P10 = At(X0 + 1, Y0), P01 = At(X0, Y0 + 1), P11 = At(X0 + 1, Y0 + 1);

    for (int Shift = 0; Shift < 32; Shift += 8)
    {
        double Top = ((P00 >> Shift) & 0xFF) * (1.0 - Fx) + ((P10 >> Shift) & 0xFF) * Fx;
        double Bottom = ((P01 >> Shift) & 0xFF) * (1.0 - Fx) + ((P11 >> Shift) & 0xFF) * Fx;
        UINT32 Channel = (UINT32)floor(Top * (1.0 - Fy) + Bottom * Fy + 0.5);

        Result |= (Channel > 255 ? 255 : Channel) << Shift;
    }
    return Result;
}

static void
DrawPixmap(Pixels &Target, const Pixels &Source, const Section &Area, PaintMode Mode)
{
    INT Left = (INT)floor(Area.X + 0.5), Top = (INT)floor(Area.Y + 0.5);
    INT Right = (INT)floor(Area.X + Area.Width + 0.5), Bottom = (INT)floor(Area.Y + Area.Height + 0.5);
    bool Exact = Area.Width == Source.Width && Area.Height == Source.Height;

    if (!Source.Width || !Source.Height || Area.Width <= 0.0 || Area.Height <= 0.0)
        return;
    for (INT Y = Top < 0 ? 0 : Top; Y < Bottom && Y < Target.Height; Y++)
    {
        for (INT X = Left < 0 ? 0 : Left; X < Right && X < Target.Width; X++)
        {
            UINT32 Pixel;

            if (Exact)
                Pixel = Source.Data[(size_t)(Y - Top) * Source.Width + (X - Left)];
            else
                Pixel = SampleBilinear(Source, (X + 0.5 - Area.X) * Source.Width / Area.Width - 0.5,
                                       (Y + 0.5 - Area.Y) * Source.Height / Area.Height - 0.5);
            Put(Target, X, Y, Pixel, Mode);
        }
    }
}

static void
DrawTiled(Pixels &Target, const Pixels &Tile, const Section &Area, PaintMode Mode)
{
    INT X0 = (INT)Area.X, Y0 = (INT)Area.Y;

    if (!Tile.Width || !Tile.Height)
        return;
    for (INT Y = Y0 < 0 ? 0 : Y0; Y < Y0 + (INT)Area.Height && Y < Target.Height; Y++)
        for (INT X = X0 < 0 ? 0 : X0; X < X0 + (INT)Area.Width && X < Target.Width; X++)
            Put(Target, X, Y, Tile.Data[(size_t)((Y - Y0) % Tile.Height) * Tile.Width + (X - X0) % Tile.Width], Mode);
}

static INT
RoundSize(double Value)
{
    return (INT)floor(Value + 0.5);
}

static void
PaintScaled(const SvgImage &Image, const std::string &Id, Pixels &Target, Section Area, double Scale, PaintMode Mode)
{
    Pixels Piece = {};

    if (Area.Width < 0.0 || Area.Height < 0.0)
    {
        Box Natural = ElementSize(Image, Id);

        /* Plasma paints a section its frame leaves no room for at the element's own size */
        RenderPiece(Image, Id, RoundSize(Natural.Width * Scale), RoundSize(Natural.Height * Scale), Piece);
        if (Area.Width < 0.0)
            Area.Width = Piece.Width / Scale;
        if (Area.Height < 0.0)
            Area.Height = Piece.Height / Scale;
    }
    else
        RenderPiece(Image, Id, RoundSize(Area.Width), RoundSize(Area.Height), Piece);
    DrawPixmap(Target, Piece, Area, Mode);
}

void
RenderFrame(const SvgImage &Image, const std::string &RequestedPrefix, DWORD Borders, INT Width, INT Height,
            double Scale, Pixels &Result)
{
    FrameLayout Frame = Layout(Image, RequestedPrefix, Borders);
    const std::string &P = Frame.Prefix;
    Section Content, Full = { 0.0, 0.0, (double)Width, (double)Height };
    PaintMode Mode = PaintSource;
    static const DWORD Corners[] = { LNT_FRAME_BORDER_LEFT | LNT_FRAME_BORDER_TOP,
                                     LNT_FRAME_BORDER_RIGHT | LNT_FRAME_BORDER_TOP,
                                     LNT_FRAME_BORDER_LEFT | LNT_FRAME_BORDER_BOTTOM,
                                     LNT_FRAME_BORDER_RIGHT | LNT_FRAME_BORDER_BOTTOM };
    static const char *const CornerNames[] = { "topleft", "topright", "bottomleft", "bottomright" };

    Result.Resize(Width, Height);
    if (!Result.Width || !Result.Height)
        return;
    Content.Width = Width - (Frame.LeftWidth + Frame.RightWidth) * Scale;
    Content.Height = Height - (Frame.TopHeight + Frame.BottomHeight) * Scale;
    Content.X = (Borders & LNT_FRAME_BORDER_LEFT) && Image.HasElement(P + "left") ? Frame.LeftWidth * Scale : 0.0;
    Content.Y = (Borders & LNT_FRAME_BORDER_TOP) && Image.HasElement(P + "top") ? Frame.TopHeight * Scale : 0.0;

    if (Content.Width > 0.0 && Content.Height > 0.0)
    {
        const Section &Area = Frame.ComposeOverBorder ? Full : Content;

        if (Frame.TileCenter)
        {
            Box Center = ElementSize(Image, P + "center");
            Pixels Tile = {};

            /* Plasma tiles the centre at the element's own size, whatever the device pixel ratio */
            RenderPiece(Image, P + "center", RoundSize(Center.Width), RoundSize(Center.Height), Tile);
            DrawTiled(Result, Tile, SnapSection(Area), PaintSource);
        }
        else
            PaintScaled(Image, P + "center", Result, Area, Scale, PaintSource);
    }
    if (Frame.ComposeOverBorder)
    {
        Pixels Mask = {};

        RenderFrame(Image, RequestedPrefix.empty() ? "mask" : "mask-" + RequestedPrefix, Borders, Width, Height,
                    Scale, Mask);
        for (size_t i = 0; i < Result.Data.size(); i++)
            Result.Data[i] = ByteMultiply(Result.Data[i], Mask.Data[i] >> 24);
        Mode = PaintOver;
    }
    for (int i = 0; i < 4; i++)
    {
        Section Area;
        Pixels Piece = {};

        if ((Borders & Corners[i]) != Corners[i] || !Image.HasElement(P + CornerNames[i]))
            continue;
        Area = SnapSection(SectionRect(Corners[i], Content, Width, Height));
        RenderPiece(Image, P + CornerNames[i], (INT)Area.Width, (INT)Area.Height, Piece);
        DrawPixmap(Result, Piece, Area, Mode);
    }

    static const struct
    {
        DWORD Border;
        const char *Name;
    } Sides[] = { { LNT_FRAME_BORDER_LEFT, "left" },
                  { LNT_FRAME_BORDER_RIGHT, "right" },
                  { LNT_FRAME_BORDER_TOP, "top" },
                  { LNT_FRAME_BORDER_BOTTOM, "bottom" } };
    for (const auto &Side : Sides)
    {
        std::string Id = P + Side.Name;
        Box Piece;
        double TileWidth, TileHeight;
        Section Area;

        if (!(Borders & Side.Border) || !Image.HasElement(Id))
            continue;
        Piece = ElementSize(Image, Id);
        if (Side.Border == LNT_FRAME_BORDER_LEFT || Side.Border == LNT_FRAME_BORDER_RIGHT)
        {
            TileWidth = (Side.Border == LNT_FRAME_BORDER_LEFT ? Frame.LeftWidth : Frame.RightWidth) * Scale;
            TileHeight = Piece.Height * Scale;
        }
        else
        {
            TileWidth = Piece.Width * Scale;
            TileHeight = (Side.Border == LNT_FRAME_BORDER_TOP ? Frame.TopHeight : Frame.BottomHeight) * Scale;
        }
        if (TileWidth <= 0.0 || TileHeight <= 0.0)
            continue;
        Area = SectionRect(Side.Border, Content, Width, Height);
        if (Frame.StretchBorders)
            PaintScaled(Image, Id, Result, Area, Scale, Mode);
        else
        {
            Pixels Tile = {};

            RenderPiece(Image, Id, (INT)ceil(TileWidth), (INT)ceil(TileHeight), Tile);
            DrawTiled(Result, Tile, SnapSection(Area), Mode);
        }
    }
}

void
FrameMargins(const SvgImage &Image, const std::string &RequestedPrefix, DWORD Borders, double Scale,
             LNT_FRAME_MARGINS &Margins)
{
    FrameLayout Frame = Layout(Image, RequestedPrefix, Borders);

    Margins = LNT_FRAME_MARGINS{};
    if (Frame.NoBorderPadding)
        return;
    Margins.Left = (INT)floor(Frame.LeftMargin * Scale + 0.5);
    Margins.Top = (INT)floor(Frame.TopMargin * Scale + 0.5);
    Margins.Right = (INT)floor(Frame.RightMargin * Scale + 0.5);
    Margins.Bottom = (INT)floor(Frame.BottomMargin * Scale + 0.5);
}

void
FrameInsets(const SvgImage &Image, const std::string &RequestedPrefix, double Scale, LNT_FRAME_MARGINS &Insets)
{
    FrameLayout Frame = Layout(Image, RequestedPrefix, LNT_FRAME_BORDER_ALL);
    Box Left = ElementSize(Image, Frame.Prefix + "hint-left-inset");
    Box Top = ElementSize(Image, Frame.Prefix + "hint-top-inset");
    Box Right = ElementSize(Image, Frame.Prefix + "hint-right-inset");
    Box Bottom = ElementSize(Image, Frame.Prefix + "hint-bottom-inset");

    Insets.Left = (INT)floor(Left.Width * Scale + 0.5);
    Insets.Top = (INT)floor(Top.Height * Scale + 0.5);
    Insets.Right = (INT)floor(Right.Width * Scale + 0.5);
    Insets.Bottom = (INT)floor(Bottom.Height * Scale + 0.5);
}

}
