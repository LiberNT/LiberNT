/*
 * PROJECT:     LiberNT Boot Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Centered graphical boot menus and dialogs
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <bl.h>
#include <gui.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include "bootui_font.h"
#include "bootui_icons.h"
#include "bootui_logo.h"

#define BOOTUI_TEXT 0xF3F6F8
#define BOOTUI_MUTED 0x9EABC3
#define BOOTUI_ACCENT 0x7AAAF0
#define BOOTUI_PANEL 0x101A2B
#define BOOTUI_GLYPH_ARENA (512 * 1024)
#define BOOTUI_PANE_GAP 24
#define BOOTUI_PANE_PADDING 20

typedef struct
{
    ULONG Offset;
    USHORT Width, Rows;
    SHORT Left, Top, Advance;
    BOOLEAN Loaded;
} BOOTUI_GLYPH;

static PULONG BootUiPixels;
static ULONG BootUiWidth, BootUiHeight, BootUiFontSize;
static FT_Library BootUiLibrary;
static FT_Face BootUiFace;
static GUI_POINTER BootUiPointer;
static BOOLEAN BootUiPointerVisible;
static BOOLEAN BootUiTabletMode;
static BOOTUI_GLYPH BootUiGlyphs[8][256];
static ULONG BootUiGlyphSizes[RTL_NUMBER_OF(BootUiGlyphs)];
static PUCHAR BootUiGlyphPixels;
static ULONG BootUiGlyphUsed;
static LONG BootUiClipLeft, BootUiClipTop, BootUiClipRight, BootUiClipBottom;

typedef struct
{
    ULONG Left, Top, Width, RowHeight, First, Visible;
    ULONG Rank, PointerX, PointerY;
    LONG TimeOut;
    BOOLEAN Valid, PointerVisible, TabletMode;
} BOOTUI_MENU_LAYOUT;

static VOID
BootUiSetClip(LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    BootUiClipLeft = max(Left, 0);
    BootUiClipTop = max(Top, 0);
    BootUiClipRight = max(min(Right, (LONG)BootUiWidth), BootUiClipLeft);
    BootUiClipBottom = max(min(Bottom, (LONG)BootUiHeight), BootUiClipTop);
}

static VOID
BootUiInvalidate(LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    if (BootUiClipRight > BootUiClipLeft && BootUiClipBottom > BootUiClipTop)
    {
        Left = min(Left, BootUiClipLeft);
        Top = min(Top, BootUiClipTop);
        Right = max(Right, BootUiClipRight);
        Bottom = max(Bottom, BootUiClipBottom);
    }
    BootUiSetClip(Left, Top, Right, Bottom);
}

static ULONG
BootUiBlend(ULONG Background, ULONG Foreground, ULONG Alpha)
{
    ULONG R, G, B;
    R = (((Background >> 16) & 255) * (255 - Alpha) + ((Foreground >> 16) & 255) * Alpha + 127) / 255;
    G = (((Background >> 8) & 255) * (255 - Alpha) + ((Foreground >> 8) & 255) * Alpha + 127) / 255;
    B = ((Background & 255) * (255 - Alpha) + (Foreground & 255) * Alpha + 127) / 255;
    return (R << 16) | (G << 8) | B;
}

static VOID
BootUiPixel(LONG X, LONG Y, ULONG Color, ULONG Alpha)
{
    PULONG Pixel;
    if (!BootUiPixels || !Alpha || X < BootUiClipLeft || Y < BootUiClipTop ||
        X >= BootUiClipRight || Y >= BootUiClipBottom)
        return;
    Pixel = &BootUiPixels[Y * BootUiWidth + X];
    *Pixel = Alpha == 255 ? Color : BootUiBlend(*Pixel, Color, Alpha);
}

static VOID
BootUiRect(LONG X, LONG Y, ULONG Width, ULONG Height, ULONG Radius,
           ULONG Color, ULONG Alpha)
{
    LONG Row, Col, Dx, Dy;
    ULONG Coverage;
    Radius = min(Radius, min(Width, Height) / 2);
    for (Row = max(Y, BootUiClipTop); Row < min(Y + (LONG)Height, BootUiClipBottom); ++Row)
    {
        for (Col = max(X, BootUiClipLeft); Col < min(X + (LONG)Width, BootUiClipRight); ++Col)
        {
            Dx = max((LONG)Radius - (Col - X), Col - (X + (LONG)Width - 1 - (LONG)Radius));
            Dy = max((LONG)Radius - (Row - Y), Row - (Y + (LONG)Height - 1 - (LONG)Radius));
            Coverage = Alpha;
            if (Radius && Dx > 0 && Dy > 0)
            {
                LONG Distance = Dx * Dx + Dy * Dy;
                if (Distance > (LONG)(Radius * Radius))
                    continue;
                if (Distance > (LONG)((Radius - 1) * (Radius - 1)))
                    Coverage = Alpha * (Radius * Radius - Distance) / (2 * Radius - 1);
            }
            BootUiPixel(Col, Row, Color, Coverage);
        }
    }
}

static VOID
BootUiPresent(VOID)
{
    if (!BootUiPixels)
        return;
    VidFbPresent(BootUiPixels, BootUiClipLeft, BootUiClipTop,
                 BootUiClipRight - BootUiClipLeft, BootUiClipBottom - BootUiClipTop);
    FwVideoSync();
}

static VOID
BootUiBackground(ULONG Height)
{
    LONG Row, Bottom = min((LONG)min(Height, BootUiHeight), BootUiClipBottom);
    if (!BootUiPixels)
        return;
    for (Row = BootUiClipTop; Row < Bottom; ++Row)
        RtlZeroMemory(&BootUiPixels[Row * BootUiWidth + BootUiClipLeft],
                      (BootUiClipRight - BootUiClipLeft) * sizeof(ULONG));
}

static const BOOTUI_GLYPH*
BootUiGlyph(UCHAR Character, ULONG Size)
{
    FT_GlyphSlot Slot;
    BOOTUI_GLYPH* Glyph;
    ULONG Index, Row, Bytes;
    for (Index = 0; Index < RTL_NUMBER_OF(BootUiGlyphSizes); ++Index)
        if (BootUiGlyphSizes[Index] == Size || !BootUiGlyphSizes[Index])
            break;
    if (Index < RTL_NUMBER_OF(BootUiGlyphSizes) && BootUiGlyphs[Index][Character].Loaded)
        return &BootUiGlyphs[Index][Character];
    if (FT_Set_Pixel_Sizes(BootUiFace, 0, Size) ||
        FT_Load_Char(BootUiFace, Character, FT_LOAD_RENDER))
        return NULL;
    Slot = BootUiFace->glyph;
    Bytes = Slot->bitmap.width * Slot->bitmap.rows;
    if (Bytes > BOOTUI_GLYPH_ARENA)
        return NULL;
    if (Index == RTL_NUMBER_OF(BootUiGlyphSizes) || Bytes > BOOTUI_GLYPH_ARENA - BootUiGlyphUsed)
    {
        RtlZeroMemory(BootUiGlyphs, sizeof(BootUiGlyphs));
        RtlZeroMemory(BootUiGlyphSizes, sizeof(BootUiGlyphSizes));
        BootUiGlyphUsed = 0;
        Index = 0;
    }
    BootUiGlyphSizes[Index] = Size;
    Glyph = &BootUiGlyphs[Index][Character];
    Glyph->Offset = BootUiGlyphUsed;
    Glyph->Width = (USHORT)Slot->bitmap.width;
    Glyph->Rows = (USHORT)Slot->bitmap.rows;
    Glyph->Left = (SHORT)Slot->bitmap_left;
    Glyph->Top = (SHORT)Slot->bitmap_top;
    Glyph->Advance = (SHORT)((Slot->advance.x + 32) >> 6);
    for (Row = 0; Row < Slot->bitmap.rows; ++Row)
        RtlCopyMemory(BootUiGlyphPixels + BootUiGlyphUsed + Row * Slot->bitmap.width,
                      Slot->bitmap.buffer + Row * Slot->bitmap.pitch, Slot->bitmap.width);
    BootUiGlyphUsed += Bytes;
    Glyph->Loaded = TRUE;
    return Glyph;
}

static ULONG
BootUiTextWidth(PCSTR Text, ULONG Size, ULONG Count)
{
    const BOOTUI_GLYPH* Glyph;
    ULONG Width = 0, I;
    if (!Text || !BootUiFace)
        return 0;
    for (I = 0; Text[I] && Text[I] != '\n' && I < Count; ++I)
    {
        Glyph = BootUiGlyph((UCHAR)Text[I], Size);
        if (Glyph)
            Width += Glyph->Advance;
    }
    return Width;
}

static VOID
BootUiText(LONG X, LONG Y, PCSTR Text, ULONG Size, ULONG Color,
           ULONG Width, ULONG Count)
{
    const BOOTUI_GLYPH* Glyph;
    ULONG I, Row, Col;
    LONG Cursor = X;
    if (!Text || !BootUiFace || Y - (LONG)Size >= BootUiClipBottom ||
        Y + 2 * (LONG)Size <= BootUiClipTop)
        return;
    for (I = 0; Text[I] && Text[I] != '\n' && I < Count; ++I)
    {
        Glyph = BootUiGlyph((UCHAR)Text[I], Size);
        if (!Glyph)
            continue;
        if (Cursor + Glyph->Advance > X + (LONG)Width)
            break;
        for (Row = 0; Row < Glyph->Rows; ++Row)
        {
            const UCHAR* Pixels = BootUiGlyphPixels + Glyph->Offset + Row * Glyph->Width;
            for (Col = 0; Col < Glyph->Width; ++Col)
                BootUiPixel(Cursor + Glyph->Left + Col,
                            Y + Size - Glyph->Top + Row,
                            Color, Pixels[Col]);
        }
        Cursor += Glyph->Advance;
    }
}

static VOID
BootUiCentered(ULONG Y, PCSTR Text, ULONG Size, ULONG Color)
{
    ULONG Width = min(BootUiTextWidth(Text, Size, MAXULONG), BootUiWidth - 32);
    BootUiText((BootUiWidth - Width) / 2, Y, Text, Size, Color, Width, MAXULONG);
}

static VOID
BootUiIcon(LONG X, LONG Y, ULONG Index)
{
    ULONG Row, Col;
    for (Row = 0; Row < 24; ++Row)
        for (Col = 0; Col < 24; ++Col)
            BootUiPixel(X + Col, Y + Row, BOOTUI_TEXT,
                        bootui_icons[Index * 24 * 24 + Row * 24 + Col]);
}

static VOID
BootUiImage(LONG X, LONG Y, ULONG Size, const UI_IMAGE* Image)
{
    ULONG Row, Col, SourceY, SourceX;
    for (Row = 0; Row < Size; ++Row)
    {
        ULONG Top = Row * Image->Height / Size;
        ULONG Bottom = max(Top + 1, (Row + 1) * Image->Height / Size);
        for (Col = 0; Col < Size; ++Col)
        {
            ULONG Left = Col * Image->Width / Size;
            ULONG Right = max(Left + 1, (Col + 1) * Image->Width / Size);
            ULONG Alpha = 0, Red = 0, Green = 0, Blue = 0;
            for (SourceY = Top; SourceY < Bottom; ++SourceY)
            {
                for (SourceX = Left; SourceX < Right; ++SourceX)
                {
                    ULONG Pixel = Image->Pixels[SourceY * Image->Width + SourceX];
                    ULONG PixelAlpha = Pixel >> 24;
                    Alpha += PixelAlpha;
                    Red += ((Pixel >> 16) & 0xFF) * PixelAlpha;
                    Green += ((Pixel >> 8) & 0xFF) * PixelAlpha;
                    Blue += (Pixel & 0xFF) * PixelAlpha;
                }
            }
            if (!Alpha)
                continue;
            BootUiPixel(X + Col, Y + Row,
                        ((Red / Alpha) << 16) | ((Green / Alpha) << 8) | (Blue / Alpha),
                        Alpha / ((Bottom - Top) * (Right - Left)));
        }
    }
}

static VOID
BootUiCursor(VOID)
{
    if (BootUiPointerVisible)
        BootUiIcon((LONG)BootUiPointer.X - 6, (LONG)BootUiPointer.Y - 3, 3);
}

static VOID
BootUiInputLabel(VOID)
{
    if (BootUiTabletMode)
        BootUiText(24, 24, "Tablet mode", max(14, BootUiFontSize - 3),
                   BOOTUI_MUTED, BootUiWidth - 48, MAXULONG);
}

static BOOLEAN
BootUiReadPointer(PGUI_POINTER Previous)
{
    GUI_POINTER State;
    if (!FwGetPointerState(BootUiWidth, BootUiHeight, &State))
        return FALSE;
    *Previous = BootUiPointer;
    BootUiPointer = State;
    BootUiPointerVisible = !State.Absolute;
    return TRUE;
}

static VOID
BootUiLogo(ULONG Left, ULONG Top, ULONG Scale)
{
    ULONG Width = 48 / Scale, Height = 42 / Scale;
    ULONG X, Y;
    for (Y = 0; Y < Height; ++Y)
    {
        for (X = 0; X < Width; ++X)
        {
            const UCHAR* Pixel = bootui_logo + (Y * Scale * 48 + X * Scale) * 4;
            ULONG Color, Alpha = Pixel[3];
            if (!Alpha)
                continue;
            Color = (min(255, Pixel[0] * 255 / Alpha) << 16) |
                    (min(255, Pixel[1] * 255 / Alpha) << 8) |
                    min(255, Pixel[2] * 255 / Alpha);
            BootUiPixel(Left + X, Top + Y, Color, Alpha);
        }
    }
}

static VOID
BootUiBrand(VOID)
{
    ULONG Scale = BootUiHeight < 600 ? 2 : 1;
    ULONG Width = 48 / Scale, Height = 42 / Scale;
    ULONG Size = BootUiHeight < 600 ? 20 : 26;
    ULONG TextWidth = BootUiTextWidth("LiberNT", Size, MAXULONG);
    ULONG Left = (BootUiWidth - Width - 14 - TextWidth) / 2;
    ULONG Top = BootUiHeight < 600 ? 12 : 28;
    BootUiLogo(Left, Top, Scale);
    BootUiText(Left + Width + 14, Top + (Height - min(Height, Size)) / 2 - 1,
               "LiberNT", Size, BOOTUI_TEXT, TextWidth, MAXULONG);
}

VOID
GuiClose(VOID)
{
    FwSetInputTimer(0);
    if (BootUiFace)
        FT_Done_Face(BootUiFace);
    if (BootUiLibrary)
        FT_Done_FreeType(BootUiLibrary);
    if (BootUiPixels)
        FwFreePages(BootUiPixels, BootUiWidth * BootUiHeight * sizeof(ULONG));
    if (BootUiGlyphPixels)
        FwFreePages(BootUiGlyphPixels, BOOTUI_GLYPH_ARENA);
    RtlZeroMemory(BootUiGlyphs, sizeof(BootUiGlyphs));
    RtlZeroMemory(BootUiGlyphSizes, sizeof(BootUiGlyphSizes));
    BootUiGlyphUsed = 0;
    BootUiFace = NULL;
    BootUiLibrary = NULL;
    BootUiPixels = NULL;
    BootUiGlyphPixels = NULL;
}

BOOLEAN
GuiOpen(VOID)
{
    ULONG Depth;
    GuiClose();
    VidFbGetDisplaySize(&BootUiWidth, &BootUiHeight, &Depth);
    if (Depth != 32 || BootUiWidth < 320 || BootUiHeight < 240 ||
        BootUiWidth > MAXULONG / sizeof(ULONG) / BootUiHeight)
        return FALSE;
    BootUiPixels = FwAllocatePages(BootUiWidth * BootUiHeight * sizeof(ULONG));
    BootUiGlyphPixels = FwAllocatePages(BOOTUI_GLYPH_ARENA);
    if (!BootUiPixels || !BootUiGlyphPixels || FT_Init_FreeType(&BootUiLibrary) ||
        FT_New_Memory_Face(BootUiLibrary, bootui_font, sizeof(bootui_font), 0, &BootUiFace))
    {
        GuiClose();
        return FALSE;
    }
    BootUiSetClip(0, 0, BootUiWidth, BootUiHeight);
    BootUiFontSize = max(16, min(32, BootUiHeight / 38));
    return TRUE;
}

static ULONG
BootUiReadKey(PBOOLEAN Extended)
{
    ULONG Key;
    while (!FwKeyAvailable())
        FwIdle();
    Key = FwReadKey();
    *Extended = (Key == KEY_EXTENDED);
    if (*Extended)
    {
        Key = FwReadKey();
        if (Key == KEY_ESC)
            *Extended = FALSE;
    }
    return Key;
}

static ULONG
BootUiParagraph(PCSTR Text, ULONG X, ULONG Y, ULONG Width, ULONG MaxLines, ULONG Skip)
{
    ULONG Lines = 0, Count, Fit, LastSpace, Size = max(14, BootUiFontSize - 2);
    while (*Text)
    {
        Fit = LastSpace = 0;
        for (Count = 0; Text[Count] && Text[Count] != '\n'; ++Count)
        {
            if (BootUiTextWidth(Text, Size, Count + 1) > Width)
                break;
            Fit = Count + 1;
            if (Text[Count] == ' ')
                LastSpace = Count;
        }
        if (Text[Count] && Text[Count] != '\n' && LastSpace)
            Fit = LastSpace;
        if (!Fit && Text[0] != '\n')
            Fit = 1;
        if (Lines >= Skip && Lines - Skip < MaxLines)
            BootUiText(X, Y + (Lines - Skip) * (Size + 8), Text, Size, BOOTUI_TEXT, Width, Fit);
        ++Lines;
        Text += Fit;
        if (*Text == '\n' || *Text == ' ')
            ++Text;
    }
    return Lines;
}

static BOOLEAN
BootUiDialog(PCSTR Message, PCHAR Edit, ULONG Length)
{
    ULONG Width = min(BootUiWidth - 48, 780);
    ULONG Left = (BootUiWidth - Width) / 2;
    ULONG Size = max(14, BootUiFontSize - 2), LineHeight = Size + 8;
    ULONG MaxLines = max(1, (BootUiHeight - 180) / LineHeight);
    ULONG Lines, Visible, Top, PanelHeight, Key, Offset = 0, Cursor = 0, Start = 0;
    BOOLEAN Extended;
    BOOLEAN KeepFirmwareScreen = GuiKeepFirmwareScreen;
    BOOLEAN Accept = FALSE, Timer = FALSE, Footer = FALSE;
    LONG Remaining = -1, PressedButton = -1;
    ULONG Second = GuiClockSecond();
    GUI_POINTER Previous;
    PCHAR Original = NULL;
    if (Edit)
    {
        if (!Length || !memchr(Edit, 0, Length))
            return FALSE;
        Original = FwAllocate(Length);
        if (!Original)
            return FALSE;
        RtlStringCbCopyA(Original, Length, Edit);
        Cursor = (ULONG)strlen(Edit);
    }
    GuiKeepFirmwareScreen = FALSE;
    Timer = !Edit && FwSetInputTimer(300);
    while (Timer && !FwInputTimerExpired())
    {
        if (FwKeyAvailable())
        {
            FwReadKey();
            Timer = FwSetInputTimer(300);
        }
        else
            FwIdle();
    }
    FwSetInputTimer(0);
    Timer = FALSE;
    while (!Edit && FwKeyAvailable())
        FwReadKey();
    BootUiReadPointer(&Previous);
    Lines = BootUiParagraph(Message, 0, 0, Width - 48, 0, 0);
    Visible = min(Lines, MaxLines);
    for (;;)
    {
        ULONG EditY, ButtonY, ButtonWidth = (Width - 64) / 2;
        Footer = Footer || Lines > Visible || Remaining > 0;
        PanelHeight = Visible * LineHeight + (Footer ? LineHeight : 0) + (Edit ? 152 : 112);
        Top = (BootUiHeight - min(PanelHeight, BootUiHeight)) / 2;
        EditY = Top + 40 + Visible * LineHeight;
        ButtonY = Top + PanelHeight - 56;
        BootUiRect(Left, Top, Width, PanelHeight, 14, BOOTUI_PANEL, 255);
        BootUiParagraph(Message, Left + 24, Top + 24, Width - 48, Visible, Offset);
        if (Edit)
        {
            ULONG TextWidth;
            if (Start > Cursor)
                Start = Cursor;
            while (BootUiTextWidth(Edit + Start, BootUiFontSize, Cursor - Start) > Width - 80)
                ++Start;
            BootUiRect(Left + 24, EditY, Width - 48, BootUiFontSize + 20, 6, 0x081020, 255);
            BootUiText(Left + 36, EditY + 8, Edit + Start, BootUiFontSize, BOOTUI_TEXT, Width - 72, MAXULONG);
            TextWidth = BootUiTextWidth(Edit + Start, BootUiFontSize, Cursor - Start);
            BootUiRect(Left + 36 + TextWidth, EditY + 8, 2, BootUiFontSize + 4, 0, BOOTUI_ACCENT, 255);
        }
        BootUiInputLabel();
        BootUiRect(Left + 24, ButtonY, ButtonWidth, 40, 6, BOOTUI_TEXT, Accept ? 14 : 40);
        BootUiText(Left + 40, ButtonY + 8, Edit ? "Cancel" : "Back", Size,
                   BOOTUI_TEXT, ButtonWidth - 32, MAXULONG);
        if (Edit)
        {
            BootUiRect(Left + 40 + ButtonWidth, ButtonY, ButtonWidth, 40, 6, BOOTUI_TEXT, Accept ? 40 : 14);
            BootUiText(Left + 56 + ButtonWidth, ButtonY + 8, "Start", Size,
                       BOOTUI_TEXT, ButtonWidth - 32, MAXULONG);
        }
        if (Remaining > 0)
        {
            CHAR Countdown[80];
            RtlStringCbPrintfA(Countdown, sizeof(Countdown), "%s in %ld seconds",
                               Accept ? "Start" : (Edit ? "Cancel" : "Back"), Remaining);
            BootUiCentered(ButtonY - LineHeight - 4, Countdown, Size, BOOTUI_ACCENT);
        }
        else if (Lines > Visible)
            BootUiCentered(ButtonY - LineHeight - 4, "Up / Down  Scroll message", Size, BOOTUI_MUTED);
        BootUiCursor();
        VidFbPresent(BootUiPixels, Left, Top, Width, PanelHeight);
        FwVideoSync();
        Key = 0;
        Extended = FALSE;
        for (;;)
        {
            if (FwKeyAvailable())
            {
                Key = BootUiReadKey(&Extended);
                if (Extended && (Key == KEY_VOLUME_UP || Key == KEY_VOLUME_DOWN))
                {
                    BootUiTabletMode = TRUE;
                    Accept = Edit && !Accept;
                    Remaining = 5;
                    Timer = FwSetInputTimer(1000);
                    Second = GuiClockSecond();
                    Key = 0;
                }
                else
                {
                    BootUiTabletMode = FALSE;
                    Remaining = -1;
                    FwSetInputTimer(0);
                }
                break;
            }
            if (BootUiReadPointer(&Previous))
            {
                LONG Button = -1;
                Remaining = -1;
                FwSetInputTimer(0);
                if (BootUiPointer.Y >= ButtonY && BootUiPointer.Y < ButtonY + 40)
                {
                    if (BootUiPointer.X >= Left + 24 && BootUiPointer.X < Left + 24 + ButtonWidth)
                        Button = 0;
                    if (Edit && BootUiPointer.X >= Left + 40 + ButtonWidth && BootUiPointer.X < Left + Width - 24)
                        Button = 1;
                }
                if (Button >= 0)
                    Accept = Button != 0;
                if (BootUiPointer.LeftButton && !Previous.LeftButton)
                    PressedButton = Button;
                if (!BootUiPointer.LeftButton && Previous.LeftButton)
                {
                    if (Button >= 0 && Button == PressedButton)
                        Key = Button ? KEY_ENTER : KEY_ESC;
                    PressedButton = -1;
                }
                if (BootUiPointer.Wheel)
                {
                    Key = BootUiPointer.Wheel > 0 ? KEY_UP : KEY_DOWN;
                    Extended = TRUE;
                }
                if (BootUiPointer.RightButton && !Previous.RightButton)
                {
                    Key = KEY_ESC;
                    Extended = FALSE;
                }
                break;
            }
            if (Remaining > 0 && (Timer ? FwInputTimerExpired() : GuiClockSecond() != Second))
            {
                Second = GuiClockSecond();
                if (!--Remaining)
                    Key = Accept ? KEY_ENTER : KEY_ESC;
                else
                    Timer = FwSetInputTimer(1000);
                break;
            }
            FwIdle();
        }
        if (!Extended && (Key == KEY_ENTER || Key == KEY_ESC))
        {
            if (Original)
            {
                if (Key == KEY_ESC)
                    RtlStringCbCopyA(Edit, Length, Original);
                FwFree(Original);
            }
            FwSetInputTimer(0);
            GuiKeepFirmwareScreen = KeepFirmwareScreen;
            BootUiRect(Left, Top, Width, PanelHeight, 0, 0, 255);
            VidFbPresent(BootUiPixels, Left, Top, Width, PanelHeight);
            FwVideoSync();
            return Key == KEY_ENTER;
        }
        if (Extended)
        {
            if (Key == KEY_UP && Offset)
                --Offset;
            if (Key == KEY_DOWN && Offset + Visible < Lines)
                ++Offset;
        }
        if (Edit)
            BmUiEditKey(Edit, Length, &Cursor, Key, Extended);
    }
}

static VOID
BootUiRenderMenu(PGUI_MENU Menu, LONG TimeOut, BOOTUI_MENU_LAYOUT* Layout)
{
    ULONG I, Count = 0, Total, Rank = 0, First, Visible, Row = 0;
    ULONG RowHeight = BootUiFontSize + 30;
    ULONG Width = min(BootUiWidth - 64, max(440, BootUiWidth * 2 / 5));
    ULONG Left = (BootUiWidth - Width) / 2, Top, TextWidth, Icon, Size;
    ULONG PaneLeft = 0, PaneWidth = 0, PaneHeight, Lines;
    PCSTR Description = NULL;
    CHAR Status[320];
    for (I = 0; I < Menu->Count; ++I)
    {
        if (!Menu->Names[I])
            continue;
        if (I == Menu->Selected)
            Rank = Count;
        ++Count;
        TextWidth = BootUiTextWidth(Menu->Names[I], BootUiFontSize, MAXULONG);
        Width = min(BootUiWidth - 64, max(Width, TextWidth + 96));
    }
    Total = Count;
    Left = (BootUiWidth - Width) / 2;
    Visible = min(Count, max(1, (BootUiHeight - (BootUiHeight >= 600 ? 260 : 200)) / RowHeight));
    First = Rank >= Visible ? Rank - Visible + 1 : 0;
    if (First + Visible > Count)
        First = Count - Visible;
    Top = (BootUiHeight - Visible * RowHeight) / 2;
    Size = max(14, BootUiFontSize - 5);
    if (Menu->Descriptions)
    {
        PaneWidth = min(440, max(300, BootUiWidth * 3 / 10));
        if (Width + BOOTUI_PANE_GAP + PaneWidth + 64 <= BootUiWidth)
        {
            Left = (BootUiWidth - Width - BOOTUI_PANE_GAP - PaneWidth) / 2;
            PaneLeft = Left + Width + BOOTUI_PANE_GAP;
            Description = Menu->Descriptions[Menu->Selected];
        }
        else
            PaneWidth = 0;
    }
    if (Layout->Valid && Layout->TabletMode == BootUiTabletMode)
    {
        BootUiSetClip(0, 0, 0, 0);
        if (PaneWidth != 0 && Layout->Rank != Rank)
            BootUiInvalidate(PaneLeft, Top, PaneLeft + PaneWidth, BootUiHeight - 110 - Size);
        if (Layout->Rank != Rank && Total > Visible)
            BootUiInvalidate(Left, Top, Left + Width, Top + Visible * RowHeight + 12 + 2 * Size);
        else if (Layout->Rank != Rank)
            BootUiInvalidate(Left, Top + min(Rank, Layout->Rank) * RowHeight, Left + Width,
                             Top + (max(Rank, Layout->Rank) + 1) * RowHeight);
        if (Layout->TimeOut != TimeOut || (TimeOut > 0 && Layout->Rank != Rank))
            BootUiInvalidate(0, BootUiHeight - 104 - Size / 4, BootUiWidth, BootUiHeight - 104 + 2 * Size);
        if (Layout->PointerVisible != BootUiPointerVisible ||
            Layout->PointerX != BootUiPointer.X || Layout->PointerY != BootUiPointer.Y)
        {
            if (Layout->PointerVisible)
                BootUiInvalidate((LONG)Layout->PointerX - 6, (LONG)Layout->PointerY - 3,
                                 (LONG)Layout->PointerX + 18, (LONG)Layout->PointerY + 21);
            if (BootUiPointerVisible)
                BootUiInvalidate((LONG)BootUiPointer.X - 6, (LONG)BootUiPointer.Y - 3,
                                 (LONG)BootUiPointer.X + 18, (LONG)BootUiPointer.Y + 21);
        }
    }
    Layout->Left = Left;
    Layout->Top = Top;
    Layout->Width = Width;
    Layout->RowHeight = RowHeight;
    Layout->First = First;
    Layout->Visible = Visible;
    Layout->Rank = Rank;
    Layout->PointerX = BootUiPointer.X;
    Layout->PointerY = BootUiPointer.Y;
    Layout->TimeOut = TimeOut;
    Layout->Valid = TRUE;
    Layout->PointerVisible = BootUiPointerVisible;
    Layout->TabletMode = BootUiTabletMode;
    BootUiBackground(BootUiHeight);
    BootUiBrand();
    BootUiInputLabel();
    BootUiCentered(Top - 52, Menu->Title, Size, BOOTUI_MUTED);
    Count = 0;
    for (I = 0; I < Menu->Count; ++I)
    {
        PCSTR Item = Menu->Names[I];
        ULONG Y, TextInset;
        if (!Item)
            continue;
        if (Count++ < First)
            continue;
        if (Row == Visible)
            break;
        Y = Top + Row++ * RowHeight;
        if (I == Menu->Selected)
            BootUiRect(Left, Y + 3, Width, RowHeight - 6, 9, 0xFFFFFF, 35);
        Icon = Menu->CanLeave ? 1 : 0;
        if (!strcmp(Item, "Startup options") || !strcmp(Item, "Settings"))
            Icon = 1;
        if (!strncmp(Item, "Back", 4))
            Icon = 2;
        if (Menu->Icons && Menu->Icons[I] == GuiIconLiberNT)
        {
            BootUiLogo(Left + 20, Y + (RowHeight - 21) / 2, 2);
            TextInset = 64;
        }
        else if (Menu->Icons && Menu->Icons[I] == GuiIconImage &&
                 Menu->Images && Menu->Images[I])
        {
            BootUiImage(Left + 20, Y + (RowHeight - 24) / 2, 24, Menu->Images[I]);
            TextInset = 64;
        }
        else if (Menu->Icons && Menu->Icons[I] == GuiIconDesktop)
        {
            BootUiIcon(Left + 20, Y + (RowHeight - 24) / 2, 0);
            TextInset = 64;
        }
        else if (Icon)
        {
            BootUiIcon(Left + 20, Y + (RowHeight - 24) / 2, Icon);
            TextInset = 64;
        }
        else
            TextInset = 20;
        BootUiText(Left + TextInset, Y + (RowHeight - BootUiFontSize) / 2 - 2,
                   Item, BootUiFontSize, I == Menu->Selected ? BOOTUI_TEXT : 0xC6D1D5,
                   Width - TextInset - 20, MAXULONG);
    }
    if (Description)
    {
        Lines = BootUiParagraph(Description, 0, 0, PaneWidth - 2 * BOOTUI_PANE_PADDING, 0, 0);
        PaneHeight = 2 * BOOTUI_PANE_PADDING + BootUiFontSize + 14 + Lines * (max(14, BootUiFontSize - 2) + 8);
        PaneHeight = max(PaneHeight, Visible * RowHeight - 6);
        BootUiRect(PaneLeft, Top + 3, PaneWidth, PaneHeight, 14, 0xFFFFFF, 20);
        BootUiText(PaneLeft + BOOTUI_PANE_PADDING, Top + 3 + BOOTUI_PANE_PADDING,
                   Menu->Names[Menu->Selected], BootUiFontSize, BOOTUI_TEXT,
                   PaneWidth - 2 * BOOTUI_PANE_PADDING, MAXULONG);
        BootUiParagraph(Description, PaneLeft + BOOTUI_PANE_PADDING,
                        Top + 3 + BOOTUI_PANE_PADDING + BootUiFontSize + 14,
                        PaneWidth - 2 * BOOTUI_PANE_PADDING, Lines, 0);
    }
    if (Total > Visible)
    {
        RtlStringCbPrintfA(Status, sizeof(Status), "%lu / %lu", Rank + 1,
                          Total);
        BootUiCentered(Top + Visible * RowHeight + 12, Status, Size, BOOTUI_MUTED);
    }
    if (TimeOut > 0)
    {
        PCSTR Item = Menu->Names[Menu->Selected];
        PCSTR Verb = !Menu->CanLeave ? "Starting" : "Selecting";
        if (!strcmp(Item, "Startup options") || !strcmp(Item, "Settings") ||
            !strcmp(Item, "Recovery options"))
            Verb = "Opening";
        if (!strncmp(Item, "Boot ", 5))
            RtlStringCbPrintfA(Status, sizeof(Status), "%s in %ld seconds", Item, TimeOut);
        else
            RtlStringCbPrintfA(Status, sizeof(Status), "%s %s in %ld seconds", Verb, Item, TimeOut);
        BootUiCentered(BootUiHeight - 104, Status, Size, BOOTUI_ACCENT);
    }
    if (Menu->Hint)
        BootUiCentered(BootUiHeight - 74, Menu->Hint, Size, BOOTUI_MUTED);
    BootUiCentered(BootUiHeight - 40,
                   BootUiTabletMode ? "Volume up / down  Select     Wait 5 seconds to choose" :
                   Menu->CanLeave ? "Tap to choose     Up / Down  Select     Enter  Choose     Esc  Back" :
                               "Tap to start     Up / Down  Select     Enter  Start",
                   Size, BOOTUI_MUTED);
    BootUiCursor();
    BootUiPresent();
    BootUiSetClip(0, 0, BootUiWidth, BootUiHeight);
}

static VOID
BootUiCountdownClip(ULONG Size)
{
    BootUiSetClip(0, BootUiHeight - 100 - Size / 4, BootUiWidth, BootUiHeight - 56 + 2 * Size);
}

static VOID
BootUiEraseCountdown(VOID)
{
    BootUiCountdownClip(max(14, BootUiFontSize - 3));
    BootUiBackground(BootUiHeight);
    BootUiPresent();
    BootUiSetClip(0, 0, BootUiWidth, BootUiHeight);
}

static VOID
BootUiDrawCountdown(LONG TimeOut)
{
    CHAR Text[80];
    ULONG Size = max(14, BootUiFontSize - 3);
    BootUiCountdownClip(Size);
    BootUiBackground(BootUiHeight);
    RtlStringCbPrintfA(Text, sizeof(Text), "Starting in %ld %s", TimeOut,
                       TimeOut == 1 ? "second" : "seconds");
    BootUiCentered(BootUiHeight - 100, Text, Size, BOOTUI_TEXT);
    BootUiCentered(BootUiHeight - 56, "Press a key, a volume button, or tap to open the boot menu", Size, BOOTUI_TEXT);
    BootUiPresent();
    BootUiSetClip(0, 0, BootUiWidth, BootUiHeight);
}

static ULONG
BootUiMenuHit(PGUI_MENU Menu, BOOTUI_MENU_LAYOUT* Layout, ULONG X, ULONG Y)
{
    ULONG I, Rank = 0, Target;
    if (X < Layout->Left || X >= Layout->Left + Layout->Width ||
        Y < Layout->Top || Y >= Layout->Top + Layout->Visible * Layout->RowHeight)
        return MAXULONG;
    Target = Layout->First + (Y - Layout->Top) / Layout->RowHeight;
    for (I = 0; I < Menu->Count; ++I)
        if (Menu->Names[I] && Rank++ == Target)
            return I;
    return MAXULONG;
}

static VOID
BootUiMoveSelection(PGUI_MENU Menu, BOOLEAN Up)
{
    ULONG I = Menu->Selected;
    do
        I = Up ? (I ? I - 1 : Menu->Count - 1) : (I + 1) % Menu->Count;
    while (!Menu->Names[I]);
    Menu->Selected = I;
}

typedef enum
{
    BootUiGoOn,
    BootUiChoose,
    BootUiLeave
} BOOTUI_OUTCOME;

typedef struct
{
    PGUI_MENU Menu;
    BOOTUI_MENU_LAYOUT Layout;
    LONG TimeOut;
    ULONG Second;
    BOOLEAN Timer, Redraw;

    /* The item that a button or a finger went down on, and how far it has been dragged since */
    ULONG Pressed;
    LONG DragY;
    BOOLEAN Dragged;
} BOOTUI_MENU_LOOP;

static VOID
BootUiSetCountdown(BOOTUI_MENU_LOOP* Loop, LONG TimeOut)
{
    Loop->TimeOut = TimeOut;
    Loop->Timer = FwSetInputTimer(TimeOut > 0 ? 1000 : 0);
    Loop->Second = GuiClockSecond();
}

static VOID
BootUiSelectEnd(PGUI_MENU Menu, BOOLEAN Last)
{
    ULONG I, Item;
    for (I = 0; I < Menu->Count; ++I)
    {
        Item = Last ? Menu->Count - 1 - I : I;
        if (!Menu->Names[Item])
            continue;
        Menu->Selected = Item;
        return;
    }
}

static BOOTUI_OUTCOME
BootUiMenuKey(BOOTUI_MENU_LOOP* Loop)
{
    PGUI_MENU Menu = Loop->Menu;
    BOOLEAN Extended, Volume, Uncovered = GuiKeepFirmwareScreen;
    ULONG Key = BootUiReadKey(&Extended);

    Volume = Extended && (Key == KEY_VOLUME_UP || Key == KEY_VOLUME_DOWN);
    BootUiTabletMode = Volume;
    BootUiSetCountdown(Loop, Volume ? 5 : -1);
    Loop->Redraw = TRUE;
    Loop->Pressed = MAXULONG;

    /* The first key only brings the menu up, unless it asks for the options of what is about to start */
    GuiKeepFirmwareScreen = FALSE;
    if (Uncovered && !(Extended && Key == KEY_F10))
        return BootUiGoOn;

    if (Volume)
        BootUiMoveSelection(Menu, Key == KEY_VOLUME_UP);

    if (!Extended)
    {
        switch (Key)
        {
            case KEY_ENTER:
                return BootUiChoose;
            case KEY_ESC:
                return Menu->CanLeave ? BootUiLeave : BootUiGoOn;
            case KEY_TAB:
                BootUiMoveSelection(Menu, FALSE);
                break;
        }
        return BootUiGoOn;
    }

    if (Menu->OnKey && Menu->OnKey(Menu, Key))
    {
        BootUiSetCountdown(Loop, -1);
        Loop->Layout.Valid = FALSE;
        return BootUiGoOn;
    }

    switch (Key)
    {
        case KEY_UP:
        case KEY_DOWN:
            BootUiMoveSelection(Menu, Key == KEY_UP);
            break;
        case KEY_HOME:
        case KEY_END:
            BootUiSelectEnd(Menu, Key == KEY_END);
            break;
    }
    return BootUiGoOn;
}

static BOOTUI_OUTCOME
BootUiMenuPointer(BOOTUI_MENU_LOOP* Loop, const GUI_POINTER* Before)
{
    PGUI_MENU Menu = Loop->Menu;
    const GUI_POINTER* Now = &BootUiPointer;
    BOOLEAN Down = Now->LeftButton && !Before->LeftButton;
    BOOLEAN Up = !Now->LeftButton && Before->LeftButton;
    ULONG Hit;

    if (GuiKeepFirmwareScreen)
    {
        if (Now->LeftButton || Now->RightButton)
        {
            GuiKeepFirmwareScreen = FALSE;
            BootUiSetCountdown(Loop, -1);
            Loop->Redraw = TRUE;
        }
        return BootUiGoOn;
    }

    BootUiSetCountdown(Loop, -1);
    Loop->Redraw = TRUE;

    if (Now->RightButton && !Before->RightButton && Menu->CanLeave)
        return BootUiLeave;

    /* A finger that has just left the screen reports no position of its own */
    if (Now->Absolute && Up)
        Hit = BootUiMenuHit(Menu, &Loop->Layout, Before->X, Before->Y);
    else
        Hit = BootUiMenuHit(Menu, &Loop->Layout, Now->X, Now->Y);

    if (Now->Wheel)
        BootUiMoveSelection(Menu, Now->Wheel > 0);
    else if (Hit != MAXULONG && !Now->Absolute)
        Menu->Selected = Hit;

    if (Down)
    {
        Loop->Pressed = Hit;
        Loop->DragY = Now->Y;
        Loop->Dragged = FALSE;
        if (Hit != MAXULONG)
            Menu->Selected = Hit;
    }
    else if (Up)
    {
        if (!Loop->Dragged && Loop->Pressed != MAXULONG && Hit == Loop->Pressed)
            return BootUiChoose;
        Loop->Pressed = MAXULONG;
    }
    else if (Now->Absolute && Now->LeftButton && Loop->Pressed != MAXULONG &&
             labs((LONG)Now->Y - Loop->DragY) >= (LONG)Loop->Layout.RowHeight)
    {
        BootUiMoveSelection(Menu, (LONG)Now->Y > Loop->DragY);
        Loop->DragY = Now->Y;
        Loop->Dragged = TRUE;
    }
    return BootUiGoOn;
}

BOOLEAN
GuiRunMenu(PGUI_MENU Menu)
{
    BOOTUI_MENU_LOOP Loop = {0};
    BOOTUI_OUTCOME Outcome = BootUiGoOn;
    GUI_POINTER Before;
    BOOLEAN Busy, Changed;

    if (!Menu->Names || !Menu->Count)
        return FALSE;
    if (Menu->Selected >= Menu->Count || !Menu->Names[Menu->Selected])
    {
        Menu->Selected = 0;
        BootUiSelectEnd(Menu, FALSE);
        if (!Menu->Names[Menu->Selected])
            return FALSE;
    }

    Loop.Menu = Menu;
    Loop.Pressed = MAXULONG;
    Loop.Redraw = TRUE;
    BootUiSetCountdown(&Loop, Menu->TimeOut);
    if (Menu->TimeOut < 0)
        GuiKeepFirmwareScreen = FALSE;

    while (Outcome == BootUiGoOn)
    {
        if (Loop.Redraw)
        {
            if (GuiKeepFirmwareScreen)
                BootUiDrawCountdown(Loop.TimeOut);
            else
                BootUiRenderMenu(Menu, Loop.TimeOut, &Loop.Layout);
            Loop.Redraw = FALSE;
        }

        if (FwKeyAvailable())
            Outcome = BootUiMenuKey(&Loop);
        else if (BootUiReadPointer(&Before))
            Outcome = BootUiMenuPointer(&Loop, &Before);
        if (Outcome != BootUiGoOn)
            break;

        if (Loop.TimeOut == 0)
        {
            if (GuiKeepFirmwareScreen)
                BootUiEraseCountdown();
            Outcome = BootUiChoose;
            break;
        }
        if (Loop.TimeOut > 0 && (Loop.Timer ? FwInputTimerExpired() : GuiClockSecond() != Loop.Second))
        {
            BootUiSetCountdown(&Loop, Loop.TimeOut - 1);
            Loop.Redraw = TRUE;
        }

        Changed = FALSE;
        Busy = Menu->OnIdle && Menu->OnIdle(Menu, &Changed);
        if (Changed)
        {
            Loop.Layout.Valid = FALSE;
            Loop.Redraw = TRUE;
        }
        if (!Busy && !Loop.Redraw)
            FwIdle();
    }

    FwSetInputTimer(0);
    return Outcome == BootUiChoose;
}

VOID
GuiShowMessage(PCSTR Message)
{
    BootUiDialog(Message, NULL, 0);
}

BOOLEAN
GuiEditText(PCSTR Prompt, PCHAR Text, ULONG Size)
{
    return BootUiDialog(Prompt, Text, Size);
}
