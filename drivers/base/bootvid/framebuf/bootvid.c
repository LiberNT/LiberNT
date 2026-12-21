/*
 * PROJECT:     ReactOS Generic Framebuffer Boot Video Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 *              or MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Main file
 * COPYRIGHT:   Copyright 2023-2026 Hermès Bélusca-Maïto <hermes.belusca-maito@reactos.org>
 */

#include "precomp.h"
#include <bootfont/bootfont.h>

#define NDEBUG
#include <debug.h>

/* Include the Boot-time (POST) display discovery helper functions */
#include <drivers/bootvid/framebuf.c>

/* GLOBALS ********************************************************************/

#define TAG_BOOTVID_BACKBUFFER 'bdiV'
#define TAG_BOOTVID_FRONTBUFFER 'fdiV'
#define TAG_BOOTVID_MEMORY 'mdiV'

/* A front buffer index no palette entry uses: the screen may show anything there */
#define FRONT_UNKNOWN 0xFF
C_ASSERT(BV_MAX_COLORS <= FRONT_UNKNOWN);

#define BOOTVID_FALLBACK_FONT_SCALE 2
#define BOOTVID_FALLBACK_CELL_WIDTH (BOOTCHAR_WIDTH * BOOTVID_FALLBACK_FONT_SCALE)
#define BOOTVID_FALLBACK_CELL_HEIGHT ((BOOTCHAR_HEIGHT + 1) * BOOTVID_FALLBACK_FONT_SCALE)
#define BOOTVID_COMPACT_FONT_ROWS 80
#define BOOTVID_COMPACT_FONT_MIN_PIXEL_HEIGHT 12
#define BOOTVID_COMPACT_FONT_DECIPOINTS 75
#define BOOTVID_DECIPOINTS_PER_INCH 720
#define BOOTVID_TENTH_MILLIMETERS_PER_INCH 254
#define BOOTVID_STATUS_FONT_PIXEL_HEIGHT 18
#define BOOTVID_STATUS_NUMBER_DIGITS 3

#define BB_PIXEL(x, y) \
    (BackBuffer + (ULONG_PTR)(y) * VidpDisplayWidth + (x))

static ULONG_PTR FrameBufferStart = 0;
static ULONG_PTR PhysicalFrameBufferStart = 0;
static ULONG FrameBufferSize;
static ULONG ScreenWidth, ScreenHeight, BytesPerScanLine;

static ULONG FrameBufferWidth, FrameBufferHeight;
static ULONG FrameBufferRotation;
static UCHAR BytesPerPixel;
static PUCHAR BackBuffer = NULL;
static SIZE_T BackBufferSize;

/* What the frame buffer shows, as back buffer indices, so a flush stores only the pixels that change */
static PUCHAR FrontBuffer = NULL;
static SIZE_T FrontBufferSize;
static volatile LONG FrontBufferGeneration;
static LONG FrontBufferShownGeneration;

/* A flush compares and stores the back buffer in square tiles of this many pixels */
#define BV_FLUSH_TILE 16
#define BV_TILES(Width, Height) \
    ((SIZE_T)(((Width) + BV_FLUSH_TILE - 1) / BV_FLUSH_TILE) * (((Height) + BV_FLUSH_TILE - 1) / BV_FLUSH_TILE))
/* One byte per tile of the last flush: set when the tile was stored */
static PUCHAR DirtyTiles;
static SIZE_T DirtyTilesSize;

static RGBQUAD CachedPalette[BV_MAX_COLORS];
static ULONG NativePalette[BV_MAX_COLORS];
static UCHAR CachedBlendPalette[BV_MAX_COLORS][BV_MAX_COLORS][MAXUCHAR + 1];
static BOOT_FONT_RENDERER BootVidFont;
static BOOT_FONT_RENDERER BootVidCompactFont;
static BOOT_FONT_RENDERER BootVidStatusFont;
static BOOLEAN VidpCompactFont = FALSE;

static ULONG PixelScale;

static BOOLEAN TextUpdateDeferred;
static BOOLEAN TextDamaged;
static URECT TextDamage;

static PVID_DISPLAY_WRITE_ROUTINE DisplayWriteRoutine;

static VOID
ForgetShownScreen(VOID)
{
    if (FrontBuffer)
        RtlFillMemory(FrontBuffer, FrontBufferSize, FRONT_UNKNOWN);
}

NTSTATUS
NTAPI
VidSetVirtualFrameBuffer(
    _In_opt_ PVOID VirtualFrameBuffer)
{
    InterlockedExchangePointer((PVOID volatile *)&FrameBufferStart,
                               VirtualFrameBuffer != NULL ?
                                   VirtualFrameBuffer :
                                   (PVOID)PhysicalFrameBufferStart);

    /* The other frame buffer holds whatever its owner left there: the next flush draws everything */
    InterlockedIncrement(&FrontBufferGeneration);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
VidSetDisplayWriteRoutine(
    _In_opt_ PVID_DISPLAY_WRITE_ROUTINE Routine)
{
    InterlockedExchangePointer((PVOID volatile *)&DisplayWriteRoutine, (PVOID)Routine);

    /* The new target never received what was drawn before it */
    InterlockedIncrement(&FrontBufferGeneration);
    return STATUS_SUCCESS;
}


/* PRIVATE FUNCTIONS *********************************************************/

static __inline ULONG
LogicalToPhysicalX(_In_ ULONG X)
{
    if (PixelScale)
        return X * PixelScale;

    return (ULONG)(((ULONGLONG)X * ScreenWidth) / VidpDisplayWidth);
}

static __inline ULONG
LogicalToPhysicalY(_In_ ULONG Y)
{
    if (PixelScale)
        return Y * PixelScale;

    return (ULONG)(((ULONGLONG)Y * ScreenHeight) / VidpDisplayHeight);
}

static __inline PULONG
FramePixel(_In_ ULONG X, _In_ ULONG Y)
{
    ULONG PhysicalX, PhysicalY;

    switch (FrameBufferRotation)
    {
        case LoaderFramebufferRotation90:
            PhysicalX = FrameBufferWidth - 1 - Y;
            PhysicalY = X;
            break;

        case LoaderFramebufferRotation180:
            PhysicalX = FrameBufferWidth - 1 - X;
            PhysicalY = FrameBufferHeight - 1 - Y;
            break;

        case LoaderFramebufferRotation270:
            PhysicalX = Y;
            PhysicalY = FrameBufferHeight - 1 - X;
            break;

        case LoaderFramebufferRotationIdentity:
        default:
            PhysicalX = X;
            PhysicalY = Y;
            break;
    }

    return (PULONG)(FrameBufferStart +
                    (ULONG_PTR)PhysicalY * BytesPerScanLine +
                    (ULONG_PTR)PhysicalX * BytesPerPixel);
}

static VOID
RotatedRect(
    _In_ ULONG Left,
    _In_ ULONG Top,
    _In_ ULONG Right,
    _In_ ULONG Bottom,
    _Out_ URECT* Physical)
{
    switch (FrameBufferRotation)
    {
        case LoaderFramebufferRotation90:
            Physical->Left = FrameBufferWidth - Bottom;
            Physical->Top = Left;
            Physical->Right = FrameBufferWidth - Top;
            Physical->Bottom = Right;
            break;

        case LoaderFramebufferRotation180:
            Physical->Left = FrameBufferWidth - Right;
            Physical->Top = FrameBufferHeight - Bottom;
            Physical->Right = FrameBufferWidth - Left;
            Physical->Bottom = FrameBufferHeight - Top;
            break;

        case LoaderFramebufferRotation270:
            Physical->Left = Top;
            Physical->Top = FrameBufferHeight - Right;
            Physical->Right = Bottom;
            Physical->Bottom = FrameBufferHeight - Left;
            break;

        default:
            Physical->Left = Left;
            Physical->Top = Top;
            Physical->Right = Right;
            Physical->Bottom = Bottom;
            break;
    }
}

static VOID
RotatedPixel(
    _In_ ULONG PhysicalX,
    _In_ ULONG PhysicalY,
    _Out_ PULONG X,
    _Out_ PULONG Y,
    _Out_ PLONG StepX,
    _Out_ PLONG StepY)
{
    switch (FrameBufferRotation)
    {
        case LoaderFramebufferRotation90:
            *X = PhysicalY;
            *Y = FrameBufferWidth - 1 - PhysicalX;
            *StepX = 0;
            *StepY = -1;
            break;

        case LoaderFramebufferRotation180:
            *X = FrameBufferWidth - 1 - PhysicalX;
            *Y = FrameBufferHeight - 1 - PhysicalY;
            *StepX = -1;
            *StepY = 0;
            break;

        case LoaderFramebufferRotation270:
            *X = FrameBufferHeight - 1 - PhysicalY;
            *Y = PhysicalX;
            *StepX = 0;
            *StepY = 1;
            break;

        default:
            *X = PhysicalX;
            *Y = PhysicalY;
            *StepX = 1;
            *StepY = 0;
            break;
    }
}

static __inline PULONG
PhysicalPixel(
    _In_ ULONG X,
    _In_ ULONG Y)
{
    return (PULONG)(FrameBufferStart +
                    (ULONG_PTR)Y * BytesPerScanLine +
                    (ULONG_PTR)X * BytesPerPixel);
}

static VOID
FlushPhysicalRect(
    _In_ ULONG X0,
    _In_ ULONG Y0,
    _In_ ULONG X1,
    _In_ ULONG Y1)
{
    PVID_DISPLAY_WRITE_ROUTINE DisplayWrite;
    ULONG Row[64];
    ULONG X, Y, Left, Top, Count, i;
    LONG StepX, StepY;
    PVOID Start;

    ASSERT(X0 <= X1);
    ASSERT(Y0 <= Y1);
    ASSERT(X1 < FrameBufferWidth);
    ASSERT(Y1 < FrameBufferHeight);

    /* The screen may no longer have the layout of the boot frame buffer, so the routine gets the pixels from here */
    DisplayWrite = DisplayWriteRoutine;
    if ((DisplayWrite != NULL) && (FrameBufferStart == PhysicalFrameBufferStart))
    {
        for (Y = Y0; Y <= Y1; ++Y)
        {
            for (X = X0; X <= X1; X += Count)
            {
                Count = min(X1 - X + 1, (ULONG)(sizeof(Row) / sizeof(Row[0])));
                for (i = 0; i < Count; ++i)
                {
                    RotatedPixel(X + i, Y, &Left, &Top, &StepX, &StepY);
                    ASSERT((Left < ScreenWidth) && (Top < ScreenHeight));
                    if (PixelScale)
                    {
                        Left /= PixelScale;
                        Top /= PixelScale;
                    }
                    else
                    {
                        Left = (ULONG)((((ULONGLONG)Left + 1) * VidpDisplayWidth - 1) / ScreenWidth);
                        Top = (ULONG)((((ULONGLONG)Top + 1) * VidpDisplayHeight - 1) / ScreenHeight);
                    }

                    /* A whole scale can leave a border that the back buffer does not cover: it is black */
                    Row[i] = NativePalette[((Left < VidpDisplayWidth) && (Top < VidpDisplayHeight)) ? *BB_PIXEL(Left, Top) : 0];
                }
                DisplayWrite(Row, sizeof(Row), X, Y, Count, 1);
            }
        }
        return;
    }

    Start = (PVOID)(FrameBufferStart + (ULONG_PTR)Y0 * BytesPerScanLine + (ULONG_PTR)X0 * BytesPerPixel);

    if (FrameBufferStart == PhysicalFrameBufferStart)
        VidpFlushFrameBuffer(Start, (X1 - X0 + 1) * BytesPerPixel, Y1 - Y0 + 1, BytesPerScanLine);

    if (DisplayWrite != NULL)
        DisplayWrite(Start, BytesPerScanLine, X0, Y0, X1 - X0 + 1, Y1 - Y0 + 1);
}

static VOID
FlushFrameRect(
    _In_ ULONG Left,
    _In_ ULONG Top,
    _In_ ULONG Right,
    _In_ ULONG Bottom)
{
    ULONG_PTR First, Last;
    ULONG X0, Y0, X1, Y1, Swap;

    if ((Left >= Right) || (Top >= Bottom))
        return;

    ASSERT((Right <= ScreenWidth) && (Bottom <= ScreenHeight));

    First = (ULONG_PTR)FramePixel(Left, Top) - FrameBufferStart;
    Last = (ULONG_PTR)FramePixel(Right - 1, Bottom - 1) - FrameBufferStart;
    X0 = (ULONG)((First % BytesPerScanLine) / BytesPerPixel);
    Y0 = (ULONG)(First / BytesPerScanLine);
    X1 = (ULONG)((Last % BytesPerScanLine) / BytesPerPixel);
    Y1 = (ULONG)(Last / BytesPerScanLine);
    if (X0 > X1)
    {
        Swap = X0;
        X0 = X1;
        X1 = Swap;
    }
    if (Y0 > Y1)
    {
        Swap = Y0;
        Y0 = Y1;
        Y1 = Swap;
    }

    FlushPhysicalRect(X0, Y0, X1, Y1);
}

static BOOLEAN
TileDiffers(
    _In_ ULONG Left,
    _In_ ULONG Top,
    _In_ ULONG Width,
    _In_ ULONG Height)
{
    ULONG x, y;

    if (!FrontBuffer)
        return TRUE;

    for (y = Top; y < Top + Height; ++y)
    {
        PUCHAR Back = BB_PIXEL(Left, y);
        PUCHAR Front = FrontBuffer + (Back - BackBuffer);

        x = 0;
        if ((((ULONG_PTR)Back | (ULONG_PTR)Front) & (sizeof(ULONG64) - 1)) == 0)
        {
            for (; x + sizeof(ULONG64) <= Width; x += sizeof(ULONG64))
            {
                if (*(PULONG64)(Back + x) != *(PULONG64)(Front + x))
                    return TRUE;
            }
        }

        for (; x < Width; ++x)
        {
            if (Back[x] != Front[x])
                return TRUE;
        }
    }

    return FALSE;
}

/* Takes the tiles of the rectangle that differ from the screen as shown, records them in DirtyTiles and returns their bounds */
static BOOLEAN
MarkChangedTiles(
    _In_ ULONG Left,
    _In_ ULONG Top,
    _In_ ULONG Right,
    _In_ ULONG Bottom,
    _Out_ URECT* Changed)
{
    ULONG TilesX = (VidpDisplayWidth + BV_FLUSH_TILE - 1) / BV_FLUSH_TILE;
    ULONG TileLeft, TileTop, y;

    ASSERT(Left < Right);
    ASSERT(Top < Bottom);
    ASSERT(Right <= VidpDisplayWidth);
    ASSERT(Bottom <= VidpDisplayHeight);

    Changed->Left = MAXULONG;
    Changed->Top = MAXULONG;
    Changed->Right = 0;
    Changed->Bottom = 0;

    for (TileTop = Top - Top % BV_FLUSH_TILE; TileTop < Bottom; TileTop += BV_FLUSH_TILE)
    {
        ULONG Y0 = max(TileTop, Top);
        ULONG Y1 = min(TileTop + BV_FLUSH_TILE, Bottom);

        for (TileLeft = Left - Left % BV_FLUSH_TILE; TileLeft < Right; TileLeft += BV_FLUSH_TILE)
        {
            ULONG X0 = max(TileLeft, Left);
            ULONG X1 = min(TileLeft + BV_FLUSH_TILE, Right);
            BOOLEAN Dirty = TileDiffers(X0, Y0, X1 - X0, Y1 - Y0);

            if (DirtyTiles)
            {
                SIZE_T Tile = (SIZE_T)(TileTop / BV_FLUSH_TILE) * TilesX + TileLeft / BV_FLUSH_TILE;

                ASSERT(Tile < DirtyTilesSize);
                DirtyTiles[Tile] = Dirty;
            }

            if (!Dirty)
                continue;

            for (y = Y0; FrontBuffer && (y < Y1); ++y)
            {
                ULONG_PTR Row = (ULONG_PTR)y * VidpDisplayWidth + X0;

                RtlCopyMemory(FrontBuffer + Row, BackBuffer + Row, X1 - X0);
            }

            Changed->Left = min(Changed->Left, X0);
            Changed->Top = min(Changed->Top, Y0);
            Changed->Right = max(Changed->Right, X1);
            Changed->Bottom = max(Changed->Bottom, Y1);
        }
    }

    return Changed->Left != MAXULONG;
}

static __inline BOOLEAN
TileChanged(
    _In_ ULONG TileX,
    _In_ ULONG TileY,
    _In_ ULONG TilesX)
{
    SIZE_T Tile = (SIZE_T)TileY * TilesX + TileX;

    if (!DirtyTiles)
        return TRUE;

    ASSERT(TileX < TilesX);
    ASSERT(Tile < DirtyTilesSize);
    return DirtyTiles[Tile];
}

/* Stores the changed tiles one frame buffer scanline after the other, so the stores follow the address order on every rotation */
static VOID
StoreChangedTiles(
    _In_ const URECT* Changed,
    _In_ ULONG Scale)
{
    ULONG TilesX = (VidpDisplayWidth + BV_FLUSH_TILE - 1) / BV_FLUSH_TILE;
    const ULONG* Palette = NativePalette;
    URECT Physical;
    ULONG y;

    ASSERT(Scale != 0);
    ASSERT(Changed->Right * Scale <= ScreenWidth);
    ASSERT(Changed->Bottom * Scale <= ScreenHeight);

    RotatedRect(Changed->Left * Scale, Changed->Top * Scale, Changed->Right * Scale, Changed->Bottom * Scale, &Physical);
    ASSERT(Physical.Left < Physical.Right);
    ASSERT(Physical.Top < Physical.Bottom);
    ASSERT(Physical.Right <= FrameBufferWidth);
    ASSERT(Physical.Bottom <= FrameBufferHeight);

    for (y = Physical.Top; y < Physical.Bottom; ++y)
    {
        PULONG Pixel = PhysicalPixel(Physical.Left, y);
        PUCHAR Source;
        LONG_PTR Index, Step, EndIndex;
        LONG StepX, StepY, EndStepX, EndStepY, Direction, Position;
        ULONG NativeX, NativeY, EndX, EndY, Along, Across, Count, i, x;

        RotatedPixel(Physical.Left, y, &NativeX, &NativeY, &StepX, &StepY);
        RotatedPixel(Physical.Right - 1, y, &EndX, &EndY, &EndStepX, &EndStepY);
        ASSERT(NativeX / Scale >= Changed->Left);
        ASSERT(NativeX / Scale < Changed->Right);
        ASSERT(NativeY / Scale >= Changed->Top);
        ASSERT(NativeY / Scale < Changed->Bottom);
        ASSERT(EndX / Scale >= Changed->Left);
        ASSERT(EndX / Scale < Changed->Right);
        ASSERT(EndY / Scale >= Changed->Top);
        ASSERT(EndY / Scale < Changed->Bottom);
        ASSERT((StepX == 0) != (StepY == 0));
        ASSERT(EndStepX == StepX);
        ASSERT(EndStepY == StepY);

        Index = (LONG_PTR)(NativeY / Scale) * VidpDisplayWidth + NativeX / Scale;
        EndIndex = (LONG_PTR)(EndY / Scale) * VidpDisplayWidth + EndX / Scale;
        Step = (LONG_PTR)StepY * VidpDisplayWidth + StepX;
        Direction = StepX + StepY;
        Along = StepX ? NativeX : NativeY;
        Across = (StepX ? NativeY : NativeX) / Scale / BV_FLUSH_TILE;
        Position = (LONG)(Along / Scale);
        ASSERT(Along % Scale == ((Direction > 0) ? 0 : Scale - 1));
        ASSERT((Physical.Right - Physical.Left) % Scale == 0);

        /* Each pass covers the part of one tile on this scanline: a tile the screen shows is skipped whole */
        for (Count = (Physical.Right - Physical.Left) / Scale; Count != 0; Count -= i)
        {
            ULONG Tile = (ULONG)Position / BV_FLUSH_TILE;
            ULONG Logical = (Direction > 0) ? (Tile + 1) * BV_FLUSH_TILE - (ULONG)Position :
                                              (ULONG)Position - Tile * BV_FLUSH_TILE + 1;

            ASSERT(Position >= 0);
            Logical = min(Logical, Count);
            if (!TileChanged(StepX ? Tile : Across, StepX ? Across : Tile, TilesX))
            {
                Pixel += Logical * Scale;
                Index += (LONG_PTR)Logical * Step;
                Position += Direction * (LONG)Logical;
                i = Logical;
                continue;
            }

            Source = BackBuffer + Index;
            Index += (LONG_PTR)Logical * Step;
            if (Scale == 1)
            {
                for (i = 0; i < Logical; ++i, Source += Step)
                    *Pixel++ = Palette[*Source];
            }
            else
            {
                for (i = 0; i < Logical; ++i, Source += Step)
                {
                    ULONG Color = Palette[*Source];

                    for (x = 0; x < Scale; ++x)
                        *Pixel++ = Color;
                }
            }
            Position += Direction * (LONG)Logical;
        }

        ASSERT(Index - Step == EndIndex);
        ASSERT(Pixel == PhysicalPixel(Physical.Right, y));
    }
}

/* Stores the tiles of the rectangle the screen does not show yet and passes on only the part that changed */
static VOID
WriteBackBufferRect(
    _In_ ULONG Left,
    _In_ ULONG Top,
    _In_ ULONG Width,
    _In_ ULONG Height)
{
    ULONG x, y;
    ULONG Scale = PixelScale;
    ULONG NativeLeft, NativeRight;
    URECT Changed;

    ASSERT(Width != 0);
    ASSERT(Height != 0);
    ASSERT(Left + Width <= VidpDisplayWidth);
    ASSERT(Top + Height <= VidpDisplayHeight);

    if ((VidpDisplayWidth == ScreenWidth) && (VidpDisplayHeight == ScreenHeight))
    {
        ASSERT(PixelScale <= 1);
        Scale = 1;
    }

    if (Scale != 0)
    {
        if (!MarkChangedTiles(Left, Top, Left + Width, Top + Height, &Changed))
            return;

        if ((DisplayWriteRoutine == NULL) || (FrameBufferStart != PhysicalFrameBufferStart))
            StoreChangedTiles(&Changed, Scale);
        FlushFrameRect(Changed.Left * Scale, Changed.Top * Scale, Changed.Right * Scale, Changed.Bottom * Scale);
        return;
    }

    NativeLeft = LogicalToPhysicalX(Left);
    NativeRight = LogicalToPhysicalX(Left + Width);

    for (y = 0; ((DisplayWriteRoutine == NULL) || (FrameBufferStart != PhysicalFrameBufferStart)) && (y < Height); ++y)
    {
        PUCHAR Back = BB_PIXEL(Left, Top + y);
        ULONG NativeTop = LogicalToPhysicalY(Top + y);
        ULONG NativeBottom = LogicalToPhysicalY(Top + y + 1);

        for (x = 0; x < Width; ++x)
        {
            ULONG NativeX;
            ULONG NativeY;
            ULONG Pixel = NativePalette[Back[x]];
            ULONG PixelLeft = LogicalToPhysicalX(Left + x);
            ULONG PixelRight = LogicalToPhysicalX(Left + x + 1);

            for (NativeY = NativeTop; NativeY < NativeBottom; ++NativeY)
            {
                for (NativeX = PixelLeft; NativeX < PixelRight; ++NativeX)
                    *FramePixel(NativeX, NativeY) = Pixel;
            }
        }
    }
    FlushFrameRect(NativeLeft, LogicalToPhysicalY(Top), NativeRight, LogicalToPhysicalY(Top + Height));

    for (y = Top; FrontBuffer && (y < Top + Height); ++y)
    {
        ULONG_PTR Row = (ULONG_PTR)y * VidpDisplayWidth + Left;

        RtlCopyMemory(FrontBuffer + Row, BackBuffer + Row, Width);
    }
}

static VOID
FlushBackBufferRect(
    _In_ ULONG Left,
    _In_ ULONG Top,
    _In_ ULONG Width,
    _In_ ULONG Height)
{
    LONG Generation;

    if (!Width || !Height || (Left >= VidpDisplayWidth) || (Top >= VidpDisplayHeight))
    {
        return;
    }

    Width = min(Width, VidpDisplayWidth - Left);
    Height = min(Height, VidpDisplayHeight - Top);

    /* A frame buffer switch is seen here, where drawing is serialized, so a flush it interrupted is repaired */
    Generation = ReadAcquire(&FrontBufferGeneration);
    if (Generation != FrontBufferShownGeneration)
    {
        ForgetShownScreen();
        FrontBufferShownGeneration = Generation;
    }

    ASSERT(!FrontBuffer || ((SIZE_T)VidpDisplayWidth * VidpDisplayHeight <= FrontBufferSize));
    WriteBackBufferRect(Left, Top, Width, Height);
}

static VOID
ForgetShownRect(
    _In_ ULONG Left,
    _In_ ULONG Top,
    _In_ ULONG Right,
    _In_ ULONG Bottom)
{
    ULONG y;

    if (!FrontBuffer)
        return;

    Right = min(Right, VidpDisplayWidth);
    Bottom = min(Bottom, VidpDisplayHeight);
    for (y = Top; (y < Bottom) && (Left < Right); ++y)
        RtlFillMemory(FrontBuffer + (ULONG_PTR)y * VidpDisplayWidth + Left, Right - Left, FRONT_UNKNOWN);
}

static VOID
DamageBackBufferRect(
    _In_ ULONG Left,
    _In_ ULONG Top,
    _In_ ULONG Width,
    _In_ ULONG Height)
{
    if (!TextUpdateDeferred)
    {
        FlushBackBufferRect(Left, Top, Width, Height);
        return;
    }

    if (!Width || !Height)
        return;

    if (!TextDamaged)
    {
        TextDamage.Left = Left;
        TextDamage.Top = Top;
        TextDamage.Right = Left + Width;
        TextDamage.Bottom = Top + Height;
        TextDamaged = TRUE;
        return;
    }

    TextDamage.Left = min(TextDamage.Left, Left);
    TextDamage.Top = min(TextDamage.Top, Top);
    TextDamage.Right = max(TextDamage.Right, Left + Width);
    TextDamage.Bottom = max(TextDamage.Bottom, Top + Height);
}

VOID
BeginTextUpdate(VOID)
{
    TextUpdateDeferred = TRUE;
}

VOID
EndTextUpdate(VOID)
{
    TextUpdateDeferred = FALSE;

    if (!TextDamaged)
        return;

    TextDamaged = FALSE;
    FlushBackBufferRect(TextDamage.Left,
                        TextDamage.Top,
                        TextDamage.Right - TextDamage.Left,
                        TextDamage.Bottom - TextDamage.Top);
}

static VOID
ApplyPalette(VOID)
{
    /* Screen redraw */
    ForgetShownScreen();
    FlushBackBufferRect(0, 0, VidpDisplayWidth, VidpDisplayHeight);
}

static UCHAR
FindClosestBlendedPaletteColor(
    _In_ UCHAR Background,
    _In_ UCHAR Foreground,
    _In_ UCHAR Alpha)
{
    ULONG BackgroundColor;
    ULONG ForegroundColor;
    LONG Red;
    LONG Green;
    LONG Blue;
    ULONG BestDistance = MAXULONG;
    UCHAR BestIndex = Background;
    UCHAR Index;

    if ((Alpha == 0) || (Foreground >= BV_MAX_COLORS))
        return Background;

    if ((Alpha == 0xFF) || (Background >= BV_MAX_COLORS))
        return Foreground;

    BackgroundColor = CachedPalette[Background];
    ForegroundColor = CachedPalette[Foreground];
    Red = (GetRValue(BackgroundColor) * (255 - Alpha) +
           GetRValue(ForegroundColor) * Alpha + 127) / 255;
    Green = (GetGValue(BackgroundColor) * (255 - Alpha) +
             GetGValue(ForegroundColor) * Alpha + 127) / 255;
    Blue = (GetBValue(BackgroundColor) * (255 - Alpha) +
            GetBValue(ForegroundColor) * Alpha + 127) / 255;

    for (Index = 0; Index < BV_MAX_COLORS; ++Index)
    {
        LONG DeltaRed = Red - GetRValue(CachedPalette[Index]);
        LONG DeltaGreen = Green - GetGValue(CachedPalette[Index]);
        LONG DeltaBlue = Blue - GetBValue(CachedPalette[Index]);
        ULONG Distance = DeltaRed * DeltaRed +
                         DeltaGreen * DeltaGreen +
                         DeltaBlue * DeltaBlue;

        if (Distance < BestDistance)
        {
            BestDistance = Distance;
            BestIndex = Index;
        }
    }

    return BestIndex;
}

static ULONG
PackNativeChannel(
    _In_ UCHAR Value,
    _In_ ULONG Mask)
{
    ULONG Shift = 0;

    while (!(Mask & (1UL << Shift)))
        ++Shift;

    return (ULONG)((((ULONGLONG)Value * (Mask >> Shift) + 127) / 255) << Shift) & Mask;
}

static ULONG
PaletteToNative(
    _In_ RGBQUAD Color)
{
    ULONG RedMask = VidpFrameBufferInfo.RedMask;
    ULONG GreenMask = VidpFrameBufferInfo.GreenMask;
    ULONG BlueMask = VidpFrameBufferInfo.BlueMask;

    if (!RedMask || !GreenMask || !BlueMask ||
        ((RedMask == 0x00FF0000) && (GreenMask == 0x0000FF00) && (BlueMask == 0x000000FF)))
    {
        return Color;
    }

    return PackNativeChannel(GetRValue(Color), RedMask) |
           PackNativeChannel(GetGValue(Color), GreenMask) |
           PackNativeChannel(GetBValue(Color), BlueMask);
}

static BOOLEAN
CachePalette(
    _In_reads_(Count) const ULONG* Table,
    _In_ ULONG Count)
{
    const ULONG* Entry = Table;
    ULONG i;
    BOOLEAN HasChanged = FALSE;

    for (i = 0; i < Count; i++, Entry++)
    {
        HasChanged |= !!((CachedPalette[i] ^ *Entry) & 0x00FFFFFF);
        CachedPalette[i] = *Entry | 0xFF000000;
        NativePalette[i] = PaletteToNative(CachedPalette[i]);
    }

    return HasChanged;
}

static VOID
CachePaletteBlends(VOID)
{
    ULONG Background;
    ULONG Foreground;
    ULONG Alpha;

    for (Background = 0; Background < BV_MAX_COLORS; ++Background)
    {
        for (Foreground = 0; Foreground < BV_MAX_COLORS; ++Foreground)
        {
            for (Alpha = 0; Alpha <= MAXUCHAR; ++Alpha)
            {
                CachedBlendPalette[Background][Foreground][Alpha] =
                    FindClosestBlendedPaletteColor((UCHAR)Background,
                                                   (UCHAR)Foreground,
                                                   (UCHAR)Alpha);
            }
        }
    }
}

static VOID
DisplayBitmapCharacter(
    _In_ CHAR Character,
    _In_ ULONG Left,
    _In_ ULONG Top,
    _In_ ULONG TextColor,
    _In_ ULONG BackColor)
{
    const UCHAR* FontChar = GetFontPtr((UCHAR)Character);
    const BOOLEAN Opaque = (BackColor < BV_COLOR_NONE);
    ULONG Width, Height, y;

    Width = min(VidpCharacterWidth, VidpDisplayWidth - Left);
    Height = min(VidpCharacterHeight, VidpDisplayHeight - Top);

    for (y = 0; y < Height; ++y)
    {
        ULONG SourceY = (y * (BOOTCHAR_HEIGHT + 1)) / VidpCharacterHeight;
        PUCHAR Back = BB_PIXEL(Left, Top + y);
        ULONG x;

        for (x = 0; x < Width; ++x)
        {
            ULONG SourceX = (x * BOOTCHAR_WIDTH) / VidpCharacterWidth;
            UCHAR Bit = 1 << (BOOTCHAR_WIDTH - 1 - SourceX);

            if ((SourceY < BOOTCHAR_HEIGHT) &&
                (FontChar[(LONG)SourceY * FONT_PTR_DELTA] & Bit))
            {
                Back[x] = (UCHAR)TextColor;
            }
            else if (Opaque)
            {
                Back[x] = (UCHAR)BackColor;
            }
        }
    }

    DamageBackBufferRect(Left, Top, Width, Height);
}

static ULONG
CompactFontPixelHeight(
    _In_ ULONG Dpi,
    _In_ const CM_MONITOR_DEVICE_DATA* MonitorData)
{
    ULONG PixelHeight;

    if (MonitorData->VerticalScreenSize != 0)
    {
        Dpi = max(Dpi,
                  (ULONG)(((ULONGLONG)FrameBufferHeight * BOOTVID_TENTH_MILLIMETERS_PER_INCH) /
                          ((ULONG)MonitorData->VerticalScreenSize * 10)));
    }

    PixelHeight = (ULONG)(((ULONGLONG)Dpi * BOOTVID_COMPACT_FONT_DECIPOINTS +
                           BOOTVID_DECIPOINTS_PER_INCH / 2) /
                          BOOTVID_DECIPOINTS_PER_INCH);

    if (MonitorData->VerticalScreenSize == 0)
        PixelHeight = max(PixelHeight, ScreenHeight / BOOTVID_COMPACT_FONT_ROWS);

    return min(max(PixelHeight, (ULONG)BOOTVID_COMPACT_FONT_MIN_PIXEL_HEIGHT),
               (ULONG)BOOT_FONT_MAX_PIXEL_HEIGHT);
}

/* PUBLIC FUNCTIONS **********************************************************/

static BOOLEAN
VidpInitialize(
    _In_ BOOLEAN SetMode,
    _In_ ULONG MemoryWidth,
    _In_ ULONG MemoryHeight)
{
    PHYSICAL_ADDRESS FrameBuffer;
    PHYSICAL_ADDRESS VramAddress;
    ULONG VramSize;
    CM_FRAMEBUF_DEVICE_DATA VideoConfigData; /* Configuration data from hardware tree */
    CM_MONITOR_DEVICE_DATA MonitorConfigData;
    INTERFACE_TYPE Interface;
    ULONG BusNumber;
    ULONG Dpi, ReadableDpi, MaximumDpi, Scale;
    ULONG LogicalWidth, LogicalHeight, ScrollWidth;
    ULONG CompactPixelHeight, CompactCellHeight;
    SIZE_T BackBufferHeight, CompactBackBufferSize, TilesSize;
    PVOID MemorySurface = NULL;
    const BOOLEAN Memory = (MemoryWidth != 0);
    NTSTATUS Status;

    ASSERT((MemoryWidth == 0) == (MemoryHeight == 0));

    if (Memory)
    {
        ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
        ASSERT(BackBuffer == NULL);
        ASSERT(MemoryWidth <= MAXULONG / sizeof(ULONG));

        RtlZeroMemory(&VideoConfigData, sizeof(VideoConfigData));
        RtlZeroMemory(&MonitorConfigData, sizeof(MonitorConfigData));
        VideoConfigData.ScreenWidth = VideoConfigData.LogicalWidth = MemoryWidth;
        VideoConfigData.ScreenHeight = VideoConfigData.LogicalHeight = MemoryHeight;
        VideoConfigData.PixelsPerScanLine = MemoryWidth;
        VideoConfigData.BitsPerPixel = 32;
        VideoConfigData.Rotation = LoaderFramebufferRotationIdentity;
        VramAddress.QuadPart = 0;
        VramSize = (MemoryHeight <= MAXULONG / (MemoryWidth * sizeof(ULONG))) ? MemoryHeight * MemoryWidth * sizeof(ULONG) : 0;
        Interface = Internal;
        BusNumber = 0;
    }
    else
    {
        /* Find boot-time framebuffer display information from the LoaderBlock */
        Status = FindBootDisplay(&VramAddress,
                                 &VramSize,
                                 &VideoConfigData,
                                 &MonitorConfigData,
                                 &Interface,
                                 &BusNumber);
        if (!NT_SUCCESS(Status))
        {
            DPRINT1("Boot framebuffer does not exist!\n");
            return FALSE;
        }
    }

    /* The VRAM address must be page-aligned */
    if (VramAddress.QuadPart % PAGE_SIZE != 0) // DPRINTed for diagnostics on some systems
        DPRINT1("** VramAddress 0x%I64X isn't PAGE_SIZE aligned\n", VramAddress.QuadPart);
    if (VramSize % PAGE_SIZE != 0)
        DPRINT1("** VramSize %lu (0x%lx) isn't multiple of PAGE_SIZE\n", VramSize, VramSize);
    // ASSERT(VramSize % PAGE_SIZE == 0); // This assert may fail, e.g. 800x600@32bpp UEFI GOP display

    /* Retrieve the framebuffer address, its visible screen dimensions, and its attributes */
    FrameBuffer.QuadPart = VramAddress.QuadPart + VideoConfigData.FrameBufferOffset;
    FrameBufferWidth = VideoConfigData.ScreenWidth;
    FrameBufferHeight = VideoConfigData.ScreenHeight;
    FrameBufferRotation = VideoConfigData.Rotation;

    if (((FrameBufferRotation == LoaderFramebufferRotation90) ||
         (FrameBufferRotation == LoaderFramebufferRotation270)) &&
        (VideoConfigData.LogicalWidth == FrameBufferHeight) &&
        (VideoConfigData.LogicalHeight == FrameBufferWidth))
    {
        ScreenWidth = VideoConfigData.LogicalWidth;
        ScreenHeight = VideoConfigData.LogicalHeight;
    }
    else if (((FrameBufferRotation == LoaderFramebufferRotationIdentity) ||
              (FrameBufferRotation == LoaderFramebufferRotation180)) &&
             (VideoConfigData.LogicalWidth == FrameBufferWidth) &&
             (VideoConfigData.LogicalHeight == FrameBufferHeight))
    {
        ScreenWidth = VideoConfigData.LogicalWidth;
        ScreenHeight = VideoConfigData.LogicalHeight;
    }
    else
    {
        FrameBufferRotation = LoaderFramebufferRotationIdentity;
        ScreenWidth = FrameBufferWidth;
        ScreenHeight = FrameBufferHeight;
    }

    if (ScreenWidth < SCREEN_WIDTH || ScreenHeight < SCREEN_HEIGHT)
    {
        DPRINT1("Unsupported screen resolution!\n");
        return FALSE;
    }

    BytesPerPixel = (VideoConfigData.BitsPerPixel + 7) / 8; // Round up to nearest byte.
    ASSERT(BytesPerPixel >= 1 && BytesPerPixel <= 4);
    if (BytesPerPixel != 4)
    {
        UNIMPLEMENTED;
        DPRINT1("Unsupported BytesPerPixel = %u\n", BytesPerPixel);
        return FALSE;
    }

    ASSERT(FrameBufferWidth <= VideoConfigData.PixelsPerScanLine);
    if ((VideoConfigData.PixelsPerScanLine < FrameBufferWidth) || (VideoConfigData.PixelsPerScanLine > MAXULONG / BytesPerPixel))
    {
        DPRINT1("Invalid PixelsPerScanLine = %lu\n", VideoConfigData.PixelsPerScanLine);
        return FALSE;
    }

    BytesPerScanLine = VideoConfigData.PixelsPerScanLine * BytesPerPixel;
    if ((BytesPerScanLine < 1) || (FrameBufferHeight > MAXULONG / BytesPerScanLine))
    {
        DPRINT1("Invalid framebuffer stride or height\n");
        return FALSE;
    }

    /* Compute the visible framebuffer size */
    FrameBufferSize = FrameBufferHeight * BytesPerScanLine;

    /* Verify that the framebuffer actually fits inside the video RAM */
    if ((VideoConfigData.FrameBufferOffset > VramSize) || (FrameBufferSize > VramSize - VideoConfigData.FrameBufferOffset))
    {
        DPRINT1("The framebuffer exceeds video memory bounds!\n");
        return FALSE;
    }

    /*
     * Expose a 96-DPI logical coordinate space. The configured DPI controls
     * the physical size of text and legacy boot graphics, while the native
     * resolution controls how many logical pixels, columns and rows fit.
     *
     * Keep at least the historical 640x480 canvas so old boot resources and
     * their fixed coordinates remain valid even at very high configured DPI.
     */
    Dpi = VideoConfigData.Dpi;
    if ((Dpi < LOADER_PARAMETER_FRAMEBUFFER_DPI_MIN) || (Dpi > LOADER_PARAMETER_FRAMEBUFFER_DPI_MAX))
    {
        Dpi = LOADER_PARAMETER_FRAMEBUFFER_DPI_DEFAULT;
    }

    CompactPixelHeight = CompactFontPixelHeight(Dpi, &MonitorConfigData);

    if (!BootFontInitializeUi(&BootVidStatusFont,
                              (BOOTVID_STATUS_FONT_PIXEL_HEIGHT * Dpi +
                               LOADER_PARAMETER_FRAMEBUFFER_DPI_DEFAULT / 2) /
                              LOADER_PARAMETER_FRAMEBUFFER_DPI_DEFAULT))
    {
        DPRINT1("Could not initialize the boot status font\n");
    }

    /*
     * The UEFI console chooses its font to retain about 38 visible rows.
     * Preserve that minimum physical text size after the kernel takes over;
     * the configured system DPI may still request a larger scale.
     */
    ReadableDpi = (ULONG)(((ULONGLONG)ScreenHeight *
                           LOADER_PARAMETER_FRAMEBUFFER_DPI_DEFAULT +
                           BOOT_FONT_TARGET_ROWS *
                           BOOTVID_FALLBACK_CELL_HEIGHT - 1) /
                          (BOOT_FONT_TARGET_ROWS *
                           BOOTVID_FALLBACK_CELL_HEIGHT));
    ReadableDpi = min(max(ReadableDpi,
                          (ULONG)LOADER_PARAMETER_FRAMEBUFFER_DPI_MIN),
                      (ULONG)LOADER_PARAMETER_FRAMEBUFFER_DPI_MAX);
    Dpi = max(Dpi, ReadableDpi);

    MaximumDpi = min((ULONG)(((ULONGLONG)ScreenWidth * LOADER_PARAMETER_FRAMEBUFFER_DPI_DEFAULT) / SCREEN_WIDTH), (ULONG)(((ULONGLONG)ScreenHeight * LOADER_PARAMETER_FRAMEBUFFER_DPI_DEFAULT) / SCREEN_HEIGHT));
    Dpi = min(Dpi, MaximumDpi);

    /* A fractional scale duplicates scattered rows and columns, which distorts glyphs as they scroll */
    Scale = (Dpi + LOADER_PARAMETER_FRAMEBUFFER_DPI_DEFAULT / 2) / LOADER_PARAMETER_FRAMEBUFFER_DPI_DEFAULT;
    Scale = max(min(Scale, min(ScreenWidth / SCREEN_WIDTH, ScreenHeight / SCREEN_HEIGHT)), 1);

    LogicalWidth = max(ScreenWidth / Scale, SCREEN_WIDTH);
    LogicalHeight = max(ScreenHeight / Scale, SCREEN_HEIGHT);
    PixelScale = ((LogicalWidth * Scale <= ScreenWidth) && (LogicalHeight * Scale <= ScreenHeight)) ? Scale : 0;

    if (BootFontInitialize(&BootVidFont, LogicalWidth, LogicalHeight))
    {
        VidpCharacterWidth = (ULONG)BootVidFont.CellWidth;
        VidpCharacterHeight = (ULONG)BootVidFont.CellHeight;
    }
    else
    {
        DPRINT1("Could not initialize the FreeType boot console font\n");
        VidpCharacterWidth = BOOTVID_FALLBACK_CELL_WIDTH;
        VidpCharacterHeight = BOOTVID_FALLBACK_CELL_HEIGHT;
    }

    if (BootFontInitializeMonochrome(&BootVidCompactFont, CompactPixelHeight))
    {
        CompactCellHeight = (ULONG)BootVidCompactFont.CellHeight;
    }
    else
    {
        DPRINT1("Could not initialize the compact boot console font\n");
        CompactCellHeight = BOOTCHAR_HEIGHT + 1;
    }

    /*
     * Text scrolling must end on a character boundary, but that is a
     * property of the console region rather than of the display mode.
     * Keep the loader-provided logical width intact so drawing, coordinate
     * conversion, and the framebuffer handoff continue to describe the
     * complete display.  Only leave the fractional cell at the right edge
     * outside the scrolling rectangle.
     */
    ScrollWidth = LogicalWidth - (LogicalWidth % VidpCharacterWidth);

    VidpDisplayWidth = LogicalWidth;
    VidpDisplayHeight = LogicalHeight;
    VidpPhysicalWidth = ScreenWidth;
    VidpPhysicalHeight = ScreenHeight;
    VidpDisplayDpi = PixelScale ? (Scale * LOADER_PARAMETER_FRAMEBUFFER_DPI_DEFAULT) : Dpi;
    VidpScrollRegion.Left = 0;
    VidpScrollRegion.Top = 0;
    VidpScrollRegion.Right = ScrollWidth - 1;
    VidpScrollRegion.Bottom = LogicalHeight - 1;
    VidpCurrentX = 0;
    VidpCurrentY = 0;

    /* Translate the framebuffer from bus-relative to physical address */
    PHYSICAL_ADDRESS TranslatedAddress;
    ULONG AddressSpace = 0; /* MMIO space */
    ULONG MappedSize = 0;
    PVOID FrameBufferBase = NULL;
    if (Memory)
    {
        MemorySurface = ExAllocatePoolZero(NonPagedPoolNx, FrameBufferSize, TAG_BOOTVID_MEMORY);
        if (!MemorySurface)
        {
            DPRINT1("Could not allocate a %lu-byte memory display\n", FrameBufferSize);
            goto Failure;
        }
        FrameBufferStart = (ULONG_PTR)MemorySurface;
        PhysicalFrameBufferStart = FrameBufferStart;
        RtlZeroMemory(&VidpFrameBufferInfo, sizeof(VidpFrameBufferInfo));
        goto AllocateBackBuffer;
    }

    if (!BootTranslateBusAddress(Interface,
                                 BusNumber,
                                 FrameBuffer,
                                 &AddressSpace,
                                 &TranslatedAddress))
    {
        DPRINT1("Could not translate framebuffer bus address 0x%I64X\n", FrameBuffer.QuadPart);
        return FALSE;
    }

    /* Map it into system space if necessary */
    if (AddressSpace == 0)
    {
        /* Calculate page-aligned address and size for MmMapIoSpace() */
        FrameBuffer.HighPart = TranslatedAddress.HighPart;
        FrameBuffer.LowPart  = (ULONG)ALIGN_DOWN_BY(TranslatedAddress.LowPart, PAGE_SIZE);
        MappedSize = FrameBufferSize;
        MappedSize += (ULONG)(TranslatedAddress.QuadPart - FrameBuffer.QuadPart); // BYTE_OFFSET()
        MappedSize = (ULONG)ROUND_TO_PAGES(MappedSize);
        /* Essentially MmMapVideoDisplay() */
        FrameBufferBase = MmMapIoSpace(FrameBuffer, MappedSize, MmWriteCombined);
        if (!FrameBufferBase)
            FrameBufferBase = MmMapIoSpace(FrameBuffer, MappedSize, MmNonCached);
        if (!FrameBufferBase)
        {
            DPRINT1("Could not map framebuffer 0x%I64X (%lu bytes)\n",
                    FrameBuffer.QuadPart, MappedSize);
            goto Failure;
        }
        FrameBufferStart = (ULONG_PTR)FrameBufferBase;
        FrameBufferStart += (TranslatedAddress.QuadPart - FrameBuffer.QuadPart); // BYTE_OFFSET()
        VidpInitializeFrameBufferFlush(FrameBuffer, FrameBufferBase, MappedSize);
    }
    else
    {
        /* The base is the translated address, no need to map */
        FrameBufferStart = (ULONG_PTR)TranslatedAddress.QuadPart;
    }
    PhysicalFrameBufferStart = FrameBufferStart;

    /* Publish the active scanout for the later WDDM ownership transfer. */
    RtlZeroMemory(&VidpFrameBufferInfo, sizeof(VidpFrameBufferInfo));
    VidpFrameBufferInfo.FrameBufferBase = TranslatedAddress;
    VidpFrameBufferInfo.FrameBufferSize = FrameBufferSize;
    VidpFrameBufferInfo.HorizontalResolution = FrameBufferWidth;
    VidpFrameBufferInfo.VerticalResolution = FrameBufferHeight;
    VidpFrameBufferInfo.PixelsPerScanLine = VideoConfigData.PixelsPerScanLine;
    VidpFrameBufferInfo.PixelFormat = VideoConfigData.BitsPerPixel;
    VidpFrameBufferInfo.RedMask = VideoConfigData.PixelMasks.RedMask;
    VidpFrameBufferInfo.GreenMask = VideoConfigData.PixelMasks.GreenMask;
    VidpFrameBufferInfo.BlueMask = VideoConfigData.PixelMasks.BlueMask;
    VidpFrameBufferInfo.Reserved = VideoConfigData.PixelMasks.ReservedMask;
    VidpFrameBufferInfo.Dpi = Dpi;


AllocateBackBuffer:
    /*
     * Reserve off-screen area for the backbuffer that contains
     * 8-bit indexed color screen image, plus preserved row data.
     */
    BackBufferHeight = (SIZE_T)VidpDisplayHeight + VidpCharacterHeight;
    if ((BackBufferHeight < VidpDisplayHeight) || ((SIZE_T)VidpDisplayWidth > MAXULONG_PTR / BackBufferHeight))
    {
        DPRINT1("Logical framebuffer dimensions are too large\n");
        goto Failure;
    }
    BackBufferSize = (SIZE_T)VidpDisplayWidth * BackBufferHeight;

    CompactBackBufferSize = (SIZE_T)ScreenWidth * ((SIZE_T)ScreenHeight + CompactCellHeight);
    BackBufferSize = max(BackBufferSize, CompactBackBufferSize);

    /*
     * Keep the backbuffer in cached system RAM. Reading from the GOP
     * framebuffer is often extremely slow, even when writes are combined.
     * It does not need to be physically contiguous.
     */
    BackBuffer = ExAllocatePoolWithTag(NonPagedPool, BackBufferSize, TAG_BOOTVID_BACKBUFFER);

    if (!BackBuffer && (BackBufferSize <= MAXULONG) && (VideoConfigData.FrameBufferOffset <= VramSize) && (FrameBufferSize <= VramSize - VideoConfigData.FrameBufferOffset) && ((ULONG)BackBufferSize <= VramSize - VideoConfigData.FrameBufferOffset - FrameBufferSize) && ((AddressSpace != 0) || (FrameBufferSize + BackBufferSize <= MappedSize)))
    {
        /* Backbuffer placed following the framebuffer in the hidden part */
        BackBuffer = (PUCHAR)(FrameBufferStart + FrameBufferSize);
        // BackBuffer = (PUCHAR)(VramAddress + VramSize - BackBufferSize); // Or at the end of VRAM.
    }

    if (!BackBuffer)
    {
        DPRINT1("Could not allocate backbuffer (size: %lu)\n", (ULONG)BackBufferSize);
        goto Failure;
    }

    RtlZeroMemory(BackBuffer, BackBufferSize);

    /* The compact font switches the display to the native resolution: the tile map covers both */
    TilesSize = max(BV_TILES(VidpDisplayWidth, VidpDisplayHeight), BV_TILES(ScreenWidth, ScreenHeight));
    if (FrontBuffer && ((FrontBufferSize < BackBufferSize) || (DirtyTilesSize < TilesSize)))
    {
        ExFreePoolWithTag(FrontBuffer, TAG_BOOTVID_FRONTBUFFER);
        FrontBuffer = NULL;
        DirtyTiles = NULL;
        FrontBufferSize = 0;
        DirtyTilesSize = 0;
    }

    /* Without it every flush stores all of its pixels */
    if (!FrontBuffer)
    {
        FrontBuffer = ExAllocatePoolWithTag(NonPagedPool, BackBufferSize + TilesSize, TAG_BOOTVID_FRONTBUFFER);
        if (FrontBuffer)
        {
            FrontBufferSize = BackBufferSize;
            DirtyTiles = FrontBuffer + BackBufferSize;
            DirtyTilesSize = TilesSize;
        }
    }
    ASSERT((FrontBuffer == NULL) == (DirtyTiles == NULL));

    ForgetShownScreen();

    /* Reset the video mode if requested */
    if (SetMode)
        VidResetDisplay(TRUE);
    else if (CachePalette((PULONG)VidpDefaultPalette, BV_MAX_COLORS))
        CachePaletteBlends();

    return TRUE;

Failure:
    RtlZeroMemory(&VidpFrameBufferInfo, sizeof(VidpFrameBufferInfo));
    BootFontCleanup(&BootVidFont);
    BootFontCleanup(&BootVidCompactFont);
    BootFontCleanup(&BootVidStatusFont);

    /* We failed somewhere; unmap the framebuffer if we mapped it */
    if (FrameBufferBase && (AddressSpace == 0))
        MmUnmapIoSpace(FrameBufferBase, MappedSize);

    if (MemorySurface)
    {
        FrameBufferStart = PhysicalFrameBufferStart = 0;
        ExFreePoolWithTag(MemorySurface, TAG_BOOTVID_MEMORY);
    }

    return FALSE;
}

BOOLEAN
NTAPI
VidInitialize(
    _In_ BOOLEAN SetMode)
{
    return VidpInitialize(SetMode, 0, 0);
}

BOOLEAN
NTAPI
VidInitializeMemory(
    _In_ ULONG Width,
    _In_ ULONG Height)
{
    if ((Width == 0) || (Height == 0) || (BackBuffer != NULL))
        return FALSE;

    return VidpInitialize(FALSE, Width, Height);
}

BOOLEAN
NTAPI
VidRenderStatusText(
    _In_ PCSTR String,
    _Out_writes_bytes_(Width * Height) PUCHAR Coverage,
    _In_ ULONG Width,
    _In_ ULONG Height)
{
    const BOOT_FONT_RENDERER* Font = &BootVidStatusFont;
    const BOOT_FONT_GLYPH* Glyph;
    const BOOT_FONT_GLYPH* Digit;
    const UCHAR* Bitmap;
    LONG Pen, Baseline;
    ULONG Index, Row, Column, Digits;

    if (!Font->Enabled || !String || !Coverage || !Width || !Height)
        return FALSE;

    Digit = BootFontGetGlyph(Font, '0');
    Pen = 0;
    Digits = 0;
    for (Index = 0; ; ++Index)
    {
        if (String[Index] >= '0' && String[Index] <= '9')
        {
            ++Digits;
        }
        else
        {
            if (Digit && Digits && Digits < BOOTVID_STATUS_NUMBER_DIGITS)
                Pen += (LONG)(BOOTVID_STATUS_NUMBER_DIGITS - Digits) * Digit->Advance;
            Digits = 0;
        }

        if (!String[Index])
            break;

        Glyph = BootFontGetGlyph(Font, (UCHAR)String[Index]);
        if (Glyph)
            Pen += Glyph->Advance;
    }

    RtlZeroMemory(Coverage, (SIZE_T)Width * Height);
    Pen = ((LONG)Width - Pen) / 2;
    Baseline = ((LONG)Height - (LONG)Font->CellHeight) / 2 + (LONG)Font->Baseline;

    for (Index = 0; String[Index]; ++Index)
    {
        Glyph = BootFontGetGlyph(Font, (UCHAR)String[Index]);
        if (!Glyph)
            continue;

        Bitmap = BootFontGetGlyphBitmap(Font, Glyph);
        for (Row = 0; Bitmap && Row < Glyph->Height; ++Row)
        {
            LONG Y = Baseline - Glyph->Top + (LONG)Row;

            if ((Y < 0) || (Y >= (LONG)Height))
                continue;

            for (Column = 0; Column < Glyph->Width; ++Column)
            {
                LONG X = Pen + Glyph->Left + (LONG)Column;
                UCHAR Alpha = Bitmap[Row * Glyph->Pitch + Column];
                PUCHAR Target;

                if ((X < 0) || (X >= (LONG)Width))
                    continue;

                Target = &Coverage[(SIZE_T)Y * Width + X];
                if (Alpha > *Target)
                    *Target = Alpha;
            }
        }
        Pen += Glyph->Advance;
    }

    return TRUE;
}

BOOLEAN
NTAPI
VidUseCompactFont(VOID)
{
    ULONG CellWidth, CellHeight;

    if (!BackBuffer || VidpCompactFont)
        return FALSE;

    if (BootVidCompactFont.Enabled)
    {
        CellWidth = (ULONG)BootVidCompactFont.CellWidth;
        CellHeight = (ULONG)BootVidCompactFont.CellHeight;
    }
    else
    {
        CellWidth = BOOTCHAR_WIDTH;
        CellHeight = BOOTCHAR_HEIGHT + 1;
    }

    if ((SIZE_T)ScreenWidth * ((SIZE_T)ScreenHeight + CellHeight) > BackBufferSize)
        return FALSE;

    VidpCompactFont = TRUE;
    PixelScale = 1;
    VidpDisplayWidth = ScreenWidth;
    VidpDisplayHeight = ScreenHeight;
    VidpDisplayDpi = LOADER_PARAMETER_FRAMEBUFFER_DPI_DEFAULT;
    VidpCharacterWidth = CellWidth;
    VidpCharacterHeight = CellHeight;
    VidpScrollRegion.Left = 0;
    VidpScrollRegion.Top = 0;
    VidpScrollRegion.Right = ScreenWidth - (ScreenWidth % CellWidth) - 1;
    VidpScrollRegion.Bottom = ScreenHeight - 1;
    VidpCurrentX = 0;
    VidpCurrentY = 0;
    RtlZeroMemory(BackBuffer, BackBufferSize);
    ForgetShownScreen();
    return TRUE;
}

VOID
NTAPI
VidCleanUp(VOID)
{
    /* Just fill the screen black */
    VidSolidColorFill(0, 0, VidpDisplayWidth - 1, VidpDisplayHeight - 1, BV_COLOR_BLACK);
}

VOID
ResetDisplay(
    _In_ BOOLEAN SetMode)
{
    RtlZeroMemory(BackBuffer, BackBufferSize);
    if ((DisplayWriteRoutine == NULL) || (FrameBufferStart != PhysicalFrameBufferStart))
        RtlZeroMemory((PVOID)FrameBufferStart, FrameBufferSize);
    ForgetShownScreen();
    FlushFrameRect(0, 0, ScreenWidth, ScreenHeight);

    /* Re-initialize the palette and fill the screen black */
    InitializePalette();
    VidSolidColorFill(0, 0, VidpDisplayWidth - 1, VidpDisplayHeight - 1, BV_COLOR_BLACK);
}

VOID
InitPaletteWithTable(
    _In_reads_(Count) const ULONG* Table,
    _In_ ULONG Count)
{
    /* Re-apply the palette if it has changed */
    if (CachePalette(Table, Count))
    {
        CachePaletteBlends();
        ApplyPalette();
    }
}

VOID
SetPixel(
    _In_ ULONG Left,
    _In_ ULONG Top,
    _In_ UCHAR Color)
{
    if ((Left >= VidpDisplayWidth) || (Top >= VidpDisplayHeight) || (Color >= BV_MAX_COLORS))
    {
        return;
    }

    *BB_PIXEL(Left, Top) = Color;
    FlushBackBufferRect(Left, Top, 1, 1);
}

BOOLEAN
VidBufferToScreenBltNative(
    _In_reads_bytes_(Delta * Height) PUCHAR Buffer,
    _In_ ULONG Left,
    _In_ ULONG Top,
    _In_ ULONG Width,
    _In_ ULONG Height,
    _In_ ULONG Delta)
{
    URECT Physical;
    ULONG x, y;

    if (!FrameBufferStart || BytesPerPixel != sizeof(ULONG))
        return FALSE;

    /*
     * Legacy bootvid callers pass 4bpp packed scanlines. Only intercept
     * native 32bpp rows used by the GOP boot animation path.
     */
    if (Delta < Width * sizeof(ULONG))
        return FALSE;

    if (Left >= ScreenWidth || Top >= ScreenHeight)
        return TRUE;

    if (Width > ScreenWidth - Left)
        Width = ScreenWidth - Left;
    if (Height > ScreenHeight - Top)
        Height = ScreenHeight - Top;

    if ((DisplayWriteRoutine != NULL) && (FrameBufferStart == PhysicalFrameBufferStart))
    {
        /* TODO: native pixels on a rotated screen are not drawn through the routine */
        if (FrameBufferRotation == LoaderFramebufferRotationIdentity)
            DisplayWriteRoutine(Buffer, Delta, Left, Top, Width, Height);
        return TRUE;
    }

    if (PixelScale)
        ForgetShownRect(Left / PixelScale, Top / PixelScale,
                        (Left + Width + PixelScale - 1) / PixelScale, (Top + Height + PixelScale - 1) / PixelScale);
    else
        ForgetShownScreen();

    if (FrameBufferRotation == LoaderFramebufferRotationIdentity)
    {
        for (y = 0; y < Height; ++y)
        {
            PUCHAR Src = Buffer + y * Delta;
            PUCHAR Dst = (PUCHAR)FrameBufferStart +
                         (ULONG_PTR)(Top + y) * BytesPerScanLine +
                         (ULONG_PTR)Left * BytesPerPixel;

            RtlCopyMemory(Dst, Src, Width * sizeof(ULONG));
        }
        FlushFrameRect(Left, Top, Left + Width, Top + Height);
        return TRUE;
    }

    RotatedRect(Left, Top, Left + Width, Top + Height, &Physical);
    for (y = Physical.Top; y < Physical.Bottom; ++y)
    {
        PULONG Pixel = PhysicalPixel(Physical.Left, y);
        LONG_PTR Offset, Step;
        LONG StepX, StepY;
        ULONG SourceX, SourceY;

        RotatedPixel(Physical.Left, y, &SourceX, &SourceY, &StepX, &StepY);
        Offset = (LONG_PTR)(SourceY - Top) * Delta + (LONG_PTR)(SourceX - Left) * sizeof(ULONG);
        Step = (LONG_PTR)StepY * Delta + (LONG_PTR)StepX * sizeof(ULONG);
        for (x = Physical.Left; x < Physical.Right; ++x)
        {
            *Pixel++ = *(PULONG)(Buffer + Offset);
            Offset += Step;
        }
    }
    FlushFrameRect(Left, Top, Left + Width, Top + Height);

    return TRUE;
}

VOID
PreserveRow(
    _In_ ULONG CurrentTop,
    _In_ ULONG Height,
    _In_ BOOLEAN Restore)
{
    PUCHAR NewPosition, OldPosition;
    SIZE_T Count;

    if ((CurrentTop >= VidpDisplayHeight) || !Height)
        return;

    Height = min(Height, VidpDisplayHeight - CurrentTop);
    Height = min(Height, VidpCharacterHeight);

    /* Calculate the position in memory for the row */
    if (Restore)
    {
        /* Restore the row by copying back the contents saved off-screen */
        NewPosition = BB_PIXEL(0, CurrentTop);
        OldPosition = BB_PIXEL(0, VidpDisplayHeight);
    }
    else
    {
        /* Preserve the row by saving its contents off-screen */
        NewPosition = BB_PIXEL(0, VidpDisplayHeight);
        OldPosition = BB_PIXEL(0, CurrentTop);
    }

    /* Set the count and copy the pixel data back to the other position in the backbuffer */
    Count = (SIZE_T)Height * VidpDisplayWidth;
    RtlCopyMemory(NewPosition, OldPosition, Count);

    /* On restore, mirror the backbuffer changes to the framebuffer */
    if (Restore)
    {
        DamageBackBufferRect(0, CurrentTop, VidpDisplayWidth, Height);
    }
}

VOID
RestoreRegionRow(
    _In_ ULONG CurrentTop,
    _In_ ULONG Height)
{
    ULONG Width, Row;

    ASSERT(VidpScrollRegion.Left <= VidpScrollRegion.Right);
    ASSERT(VidpScrollRegion.Right < VidpDisplayWidth);

    if ((CurrentTop >= VidpDisplayHeight) || !Height || (VidpScrollRegion.Right >= VidpDisplayWidth))
        return;

    Height = min(Height, VidpDisplayHeight - CurrentTop);
    Height = min(Height, VidpCharacterHeight);
    Width = VidpScrollRegion.Right - VidpScrollRegion.Left + 1;

    for (Row = 0; Row < Height; ++Row)
    {
        RtlCopyMemory(BB_PIXEL(VidpScrollRegion.Left, CurrentTop + Row),
                      BB_PIXEL(VidpScrollRegion.Left, VidpDisplayHeight + Row),
                      Width);
    }

    DamageBackBufferRect(VidpScrollRegion.Left, CurrentTop, Width, Height);
}

VOID
DoScroll(
    _In_ ULONG Scroll)
{
    ULONG RowSize = VidpScrollRegion.Right - VidpScrollRegion.Left + 1;
    ULONG Height = VidpScrollRegion.Bottom - VidpScrollRegion.Top + 1;
    ULONG RowsToMove;
    PUCHAR OldPosition, NewPosition;

    if (!Scroll || Scroll >= Height || (VidpScrollRegion.Right >= VidpDisplayWidth) || (VidpScrollRegion.Bottom >= VidpDisplayHeight))
    {
        return;
    }

    /* Calculate the position in memory for the row */
    OldPosition = BB_PIXEL(VidpScrollRegion.Left, VidpScrollRegion.Top + Scroll);
    NewPosition = BB_PIXEL(VidpScrollRegion.Left, VidpScrollRegion.Top);
    RowsToMove = Height - Scroll;

    /* Start loop */
    while (RowsToMove--)
    {
        /* Scroll the row */
        RtlCopyMemory(NewPosition, OldPosition, RowSize);

        OldPosition += VidpDisplayWidth;
        NewPosition += VidpDisplayWidth;
    }

    DamageBackBufferRect(VidpScrollRegion.Left,
                         VidpScrollRegion.Top,
                         RowSize,
                         Height);
}

VOID
DisplayCharacter(
    _In_ CHAR Character,
    _In_ ULONG Left,
    _In_ ULONG Top,
    _In_ ULONG TextColor,
    _In_ ULONG BackColor)
{
    const BOOT_FONT_RENDERER* Font = VidpCompactFont ? &BootVidCompactFont : &BootVidFont;
    const BOOT_FONT_GLYPH* Glyph;
    const UCHAR* Bitmap;
    const BOOLEAN Opaque = (BackColor < BV_COLOR_NONE);
    ULONG Width, Height;
    ULONG Row;

    if ((Left >= VidpDisplayWidth) || (Top >= VidpDisplayHeight))
        return;

    if (TextColor >= BV_MAX_COLORS)
        return;

    Glyph = BootFontGetGlyph(Font, (UCHAR)Character);
    if (!Glyph)
    {
        DisplayBitmapCharacter(Character, Left, Top, TextColor, BackColor);
        return;
    }

    Width = min(VidpCharacterWidth, VidpDisplayWidth - Left);
    Height = min(VidpCharacterHeight, VidpDisplayHeight - Top);

    if (Opaque)
    {
        for (Row = 0; Row < Height; ++Row)
            RtlFillMemory(BB_PIXEL(Left, Top + Row), Width, (UCHAR)BackColor);
    }

    Bitmap = BootFontGetGlyphBitmap(Font, Glyph);
    if (Bitmap && Glyph->Width && Glyph->Height)
    {
        LONG RelativeX = max((LONG)Glyph->Left, 0L);
        LONG RelativeY = (LONG)Font->Baseline - Glyph->Top;

        for (Row = 0; Row < Glyph->Height; ++Row)
        {
            LONG Y = RelativeY + Row;
            ULONG Column;
            PUCHAR Back;

            if ((Y < 0) || (Y >= (LONG)Height))
                continue;

            Back = BB_PIXEL(Left, Top + Y);
            for (Column = 0; Column < Glyph->Width; ++Column)
            {
                LONG X = RelativeX + Column;
                UCHAR Alpha;

                if ((X < 0) || (X >= (LONG)Width))
                    continue;

                Alpha = Bitmap[Row * Glyph->Pitch + Column];
                if (Alpha != 0)
                    Back[X] = CachedBlendPalette[Back[X]][TextColor][Alpha];
            }
        }
    }

    DamageBackBufferRect(Left, Top, Width, Height);
}

VOID
NTAPI
VidSolidColorFill(
    _In_ ULONG Left,
    _In_ ULONG Top,
    _In_ ULONG Right,
    _In_ ULONG Bottom,
    _In_ UCHAR Color)
{
    ULONG Width, NativeLeft, NativeRight, NativeTop, NativeBottom;
    ULONG NativeWidth;
    ULONG NativeColor;
    ULONG y;

    if ((Left > Right) || (Top > Bottom) || (Left >= VidpDisplayWidth) || (Top >= VidpDisplayHeight) || (Color >= BV_MAX_COLORS))
    {
        return;
    }

    NativeColor = NativePalette[Color];
    Right = min(Right, VidpDisplayWidth - 1);
    Bottom = min(Bottom, VidpDisplayHeight - 1);
    Width = Right - Left + 1;

    for (y = Top; y <= Bottom; ++y)
    {
        PUCHAR Back = BB_PIXEL(Left, y);

        RtlFillMemory(Back, Width, Color);
    }

    if ((FrameBufferRotation != LoaderFramebufferRotationIdentity) || ((DisplayWriteRoutine != NULL) && (FrameBufferStart == PhysicalFrameBufferStart)))
    {
        ForgetShownRect(Left, Top, Right + 1, Bottom + 1);
        FlushBackBufferRect(Left, Top, Width, Bottom - Top + 1);
        return;
    }

    NativeLeft = LogicalToPhysicalX(Left);
    NativeRight = LogicalToPhysicalX(Right + 1);
    NativeTop = LogicalToPhysicalY(Top);
    NativeBottom = LogicalToPhysicalY(Bottom + 1);
    NativeWidth = (NativeRight - NativeLeft) * BytesPerPixel;

    for (y = NativeTop; y < NativeBottom; ++y)
    {
        RtlFillMemoryUlong(FramePixel(NativeLeft, y), NativeWidth, NativeColor);
    }
    FlushFrameRect(NativeLeft, NativeTop, NativeRight, NativeBottom);

    for (y = Top; FrontBuffer && (y <= Bottom); ++y)
        RtlFillMemory(FrontBuffer + (ULONG_PTR)y * VidpDisplayWidth + Left, Width, Color);
}

VOID
NTAPI
VidScreenToBufferBlt(
    _Out_writes_bytes_all_(Height * Stride) PUCHAR Buffer,
    _In_ ULONG Left,
    _In_ ULONG Top,
    _In_ ULONG Width,
    _In_ ULONG Height,
    _In_ ULONG Stride)
{
    ULONG x, y, CopyWidth, CopyHeight;

    if (FrameBufferStart && BytesPerPixel == sizeof(ULONG) && Stride >= Width * sizeof(ULONG))
    {
        RtlZeroMemory(Buffer, Height * Stride);
        if ((Left >= ScreenWidth) || (Top >= ScreenHeight))
            return;

        CopyWidth = min(Width, ScreenWidth - Left);
        CopyHeight = min(Height, ScreenHeight - Top);
        for (y = 0; y < CopyHeight; ++y)
        {
            PULONG Dst = (PULONG)(Buffer + (SIZE_T)y * Stride);

            if (FrameBufferRotation == LoaderFramebufferRotationIdentity)
            {
                RtlCopyMemory(Dst, FramePixel(Left, Top + y), (SIZE_T)CopyWidth * sizeof(ULONG));
                continue;
            }
            for (x = 0; x < CopyWidth; ++x)
                Dst[x] = *FramePixel(Left + x, Top + y);
        }
        return;
    }

    /* Clear the destination buffer */
    RtlZeroMemory(Buffer, Height * Stride);

    if ((Left >= VidpDisplayWidth) || (Top >= VidpDisplayHeight))
        return;

    CopyWidth = min(Width, VidpDisplayWidth - Left);
    CopyHeight = min(Height, VidpDisplayHeight - Top);

    /* Start the outer Y height loop */
    for (y = 0; y < CopyHeight; ++y)
    {
        /* Set current scanline */
        PUCHAR Back = BB_PIXEL(Left, Top + y);
        PUCHAR Buf = Buffer + y * Stride;

        /* Start the X inner loop */
        for (x = 0; (x < CopyWidth) && (x / 2 < Stride); x += 2)
        {
            /* Read the current value */
            *Buf = (*Back++ & 0xF) << 4;
            if (x + 1 < CopyWidth)
                *Buf |= *Back++ & 0xF;
            Buf++;
        }
    }
}

/* EOF */
