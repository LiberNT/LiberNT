/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     ARM64 early framebuffer console for DEBUGPORT=SCREEN before boot video starts
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include <libernt/arm64/earlyfont.h>

#define KI_EARLY_SCREEN_CELL_HEIGHT   14
#define KI_EARLY_SCREEN_ALIAS_BASE    0xFFFFFC0000000000ULL

static volatile ULONG *KiEarlyScreenBase;
static LONG_PTR KiEarlyScreenOrigin;
static LONG_PTR KiEarlyScreenStepX;
static LONG_PTR KiEarlyScreenStepY;
static ULONG KiEarlyScreenWidth;
static ULONG KiEarlyScreenHeight;
static ULONG KiEarlyScreenScale;
static ULONG KiEarlyScreenColumns;
static ULONG KiEarlyScreenRows;
static ULONG KiEarlyScreenColumn;
static ULONG KiEarlyScreenRow;
static ULONG KiEarlyScreenForeground;
static ULONG64 KiEarlyScreenTtbr0;
static BOOLEAN KiEarlyScreenAlias;


static
BOOLEAN
KiEarlyScreenTranslates(
    _In_ ULONG_PTR Address)
{
    ULONG64 Result;

    ARM64_AT(S1E1W, Address);
    ARM64_ISB();
    Result = ARM64_READ_SYSREG(PAR_EL1);
    return (Result & 1) == 0;
}

static
VOID
KiEarlyScreenClean(
    _In_ volatile ULONG *Pixels,
    _In_ ULONG Count)
{
    ULONG DcacheLineSize, IcacheLineSize;
    ULONG_PTR Line;
    ULONG_PTR End = (ULONG_PTR)(Pixels + Count);

    KiArm64GetCacheLineSizes(&DcacheLineSize, &IcacheLineSize);
    for (Line = (ULONG_PTR)Pixels & ~((ULONG_PTR)DcacheLineSize - 1); Line < End; Line += DcacheLineSize)
        ARM64_DC(CIVAC, Line);
}

static
volatile ULONG *
KiEarlyScreenPixel(
    _In_ ULONG X,
    _In_ ULONG Y)
{
    return KiEarlyScreenBase + KiEarlyScreenOrigin + (LONG_PTR)X * KiEarlyScreenStepX + (LONG_PTR)Y * KiEarlyScreenStepY;
}

static
VOID
KiEarlyScreenFlushRect(
    _In_ ULONG Left,
    _In_ ULONG Top,
    _In_ ULONG Width,
    _In_ ULONG Height,
    _In_ BOOLEAN Clear)
{
    BOOLEAN Turned = (KiEarlyScreenStepX != 1 && KiEarlyScreenStepX != -1);
    BOOLEAN Backwards = (Turned ? KiEarlyScreenStepY : KiEarlyScreenStepX) < 0;
    ULONG Lines = Turned ? Width : Height;
    ULONG Length = Turned ? Height : Width;
    ULONG Last = Backwards ? Length - 1 : 0;
    ULONG Line, Index;

    for (Line = 0; Line < Lines; Line++)
    {
        volatile ULONG *Pixels = Turned ? KiEarlyScreenPixel(Left + Line, Top + Last) :
                                          KiEarlyScreenPixel(Left + Last, Top + Line);

        if (Clear)
        {
            for (Index = 0; Index < Length; Index++)
                Pixels[Index] = 0;
        }
        KiEarlyScreenClean(Pixels, Length);
    }
}

static
VOID
KiEarlyScreenClearRow(
    _In_ ULONG Row)
{
    ULONG Lines = KI_EARLY_SCREEN_CELL_HEIGHT * KiEarlyScreenScale;

    KiEarlyScreenFlushRect(0, Row * Lines, KiEarlyScreenWidth, Lines, TRUE);
}

static
VOID
KiEarlyScreenDrawChar(
    _In_ CHAR Character)
{
    const UCHAR *Glyph;
    ULONG X, Y;
    ULONG Width = EARLY_FONT_WIDTH * KiEarlyScreenScale;
    ULONG Height = EARLY_FONT_HEIGHT * KiEarlyScreenScale;
    ULONG Left = KiEarlyScreenColumn * Width;
    ULONG Top = KiEarlyScreenRow * KI_EARLY_SCREEN_CELL_HEIGHT * KiEarlyScreenScale;

    if ((UCHAR)Character < EARLY_FONT_FIRST_CHAR || (UCHAR)Character > EARLY_FONT_LAST_CHAR)
        Character = '?';
    Glyph = EarlyFont8x13[(UCHAR)Character - EARLY_FONT_FIRST_CHAR];

    for (Y = 0; Y < Height; Y++)
    {
        volatile ULONG *Pixel = KiEarlyScreenPixel(Left, Top + Y);

        for (X = 0; X < Width; X++, Pixel += KiEarlyScreenStepX)
            *Pixel = (Glyph[Y / KiEarlyScreenScale] & (0x80 >> (X / KiEarlyScreenScale))) ? KiEarlyScreenForeground : 0;
    }
    KiEarlyScreenFlushRect(Left, Top, Width, Height, FALSE);
}

static
VOID
KiEarlyScreenNewLine(VOID)
{
    ULONG Row;

    KiEarlyScreenColumn = 0;
    if (KiEarlyScreenRow + 1 < KiEarlyScreenRows)
    {
        KiEarlyScreenRow++;
        return;
    }

    /* Reading the frame buffer back to scroll is too slow this early, so a full screen starts a new page */
    for (Row = 0; Row < KiEarlyScreenRows; Row++)
        KiEarlyScreenClearRow(Row);
    KiEarlyScreenRow = 0;
}

VOID
NTAPI
KiArm64EarlyScreenWrite(
    _In_ PCCH String,
    _In_ ULONG Length)
{
    ULONG Index;

    if (!KiEarlyScreenBase)
        return;
    if (KiEarlyScreenAlias)
    {
        if (!KiEarlyScreenTranslates((ULONG_PTR)KiEarlyScreenBase))
            return;
    }
    else if (ARM64_READ_SYSREG(TTBR0_EL1) != KiEarlyScreenTtbr0)
    {
        return;
    }

    for (Index = 0; Index < Length && String[Index]; Index++)
    {
        if (String[Index] == '\n')
        {
            KiEarlyScreenNewLine();
            continue;
        }
        if (String[Index] == '\r')
        {
            KiEarlyScreenColumn = 0;
            continue;
        }
        if (KiEarlyScreenColumn >= KiEarlyScreenColumns)
            KiEarlyScreenNewLine();
        KiEarlyScreenDrawChar(String[Index]);
        KiEarlyScreenColumn++;
    }

    ARM64_DSB(SY);
}

static
VOID
KiEarlyScreenPrint(
    _In_ PCSTR Format,
    ...)
{
    CHAR Text[256];
    va_list Arguments;

    va_start(Arguments, Format);
    RtlStringCbVPrintfA(Text, sizeof(Text), Format, Arguments);
    va_end(Arguments);
    KiArm64EarlyScreenWrite(Text, sizeof(Text));
}

static
ULONG
KiEarlyScreenOrient(
    _In_ PLOADER_PARAMETER_EXTENSION Extension)
{
    PLOADER_PARAMETER_FRAMEBUFFER FrameBuffer = &Extension->GopFramebuffer;
    PLOADER_PARAMETER_FRAMEBUFFER_TRANSFORM Transform = &Extension->GopFramebufferTransform;
    LONG_PTR Stride = FrameBuffer->PixelsPerScanLine;
    LONG_PTR LastColumn = (LONG_PTR)FrameBuffer->HorizontalResolution - 1;
    LONG_PTR LastLine = ((LONG_PTR)FrameBuffer->VerticalResolution - 1) * Stride;
    ULONG Rotation = LoaderFramebufferRotationIdentity;
    BOOLEAN Turned;

    if (Extension->Size >= RTL_SIZEOF_THROUGH_FIELD(LOADER_PARAMETER_EXTENSION, GopFramebufferTransform) &&
        Transform->Size >= sizeof(*Transform) &&
        Transform->Version == LOADER_PARAMETER_FRAMEBUFFER_TRANSFORM_VERSION &&
        Transform->Rotation <= LoaderFramebufferRotation270)
    {
        Turned = Transform->Rotation == LoaderFramebufferRotation90 || Transform->Rotation == LoaderFramebufferRotation270;
        if (Transform->LogicalWidth == (Turned ? FrameBuffer->VerticalResolution : FrameBuffer->HorizontalResolution) &&
            Transform->LogicalHeight == (Turned ? FrameBuffer->HorizontalResolution : FrameBuffer->VerticalResolution))
        {
            Rotation = Transform->Rotation;
        }
    }

    KiEarlyScreenWidth = FrameBuffer->HorizontalResolution;
    KiEarlyScreenHeight = FrameBuffer->VerticalResolution;
    switch (Rotation)
    {
        case LoaderFramebufferRotation90:
            KiEarlyScreenOrigin = LastColumn;
            KiEarlyScreenStepX = Stride;
            KiEarlyScreenStepY = -1;
            break;

        case LoaderFramebufferRotation180:
            KiEarlyScreenOrigin = LastLine + LastColumn;
            KiEarlyScreenStepX = -1;
            KiEarlyScreenStepY = -Stride;
            break;

        case LoaderFramebufferRotation270:
            KiEarlyScreenOrigin = LastLine;
            KiEarlyScreenStepX = -Stride;
            KiEarlyScreenStepY = 1;
            break;

        default:
            KiEarlyScreenOrigin = 0;
            KiEarlyScreenStepX = 1;
            KiEarlyScreenStepY = Stride;
            break;
    }
    if (Rotation == LoaderFramebufferRotation90 || Rotation == LoaderFramebufferRotation270)
    {
        KiEarlyScreenWidth = FrameBuffer->VerticalResolution;
        KiEarlyScreenHeight = FrameBuffer->HorizontalResolution;
    }
    return Rotation;
}

BOOLEAN
KiArm64EarlyScreenReady(VOID)
{
    return KiEarlyScreenBase != NULL;
}

VOID
KiArm64EarlyScreenInitialize(
    _In_opt_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    PLOADER_PARAMETER_FRAMEBUFFER FrameBuffer;
    ULONG Rotation;
    ULONG Row;

    if (!LoaderBlock || !LoaderBlock->Extension || !LoaderBlock->LoadOptions ||
        !strstr(LoaderBlock->LoadOptions, "DEBUGPORT=SCREEN") ||
        LoaderBlock->Extension->Size < FIELD_OFFSET(LOADER_PARAMETER_EXTENSION, GopFramebuffer) +
                                       sizeof(LOADER_PARAMETER_FRAMEBUFFER))
    {
        return;
    }

    FrameBuffer = &LoaderBlock->Extension->GopFramebuffer;
    if (FrameBuffer->FrameBufferBase.QuadPart == 0 || FrameBuffer->PixelFormat != 32 ||
        FrameBuffer->HorizontalResolution < 320 || FrameBuffer->VerticalResolution < 200 ||
        FrameBuffer->PixelsPerScanLine < FrameBuffer->HorizontalResolution)
    {
        return;
    }

    Rotation = KiEarlyScreenOrient(LoaderBlock->Extension);
    KiEarlyScreenScale = (KiEarlyScreenWidth >= 2048) ? 2 : 1;
    KiEarlyScreenColumns = KiEarlyScreenWidth / (EARLY_FONT_WIDTH * KiEarlyScreenScale);
    KiEarlyScreenRows = KiEarlyScreenHeight / (KI_EARLY_SCREEN_CELL_HEIGHT * KiEarlyScreenScale);
    KiEarlyScreenForeground = (FrameBuffer->RedMask | FrameBuffer->GreenMask | FrameBuffer->BlueMask) ?
                              (FrameBuffer->RedMask | FrameBuffer->GreenMask | FrameBuffer->BlueMask) :
                              0x00FFFFFF;
    KiEarlyScreenTtbr0 = ARM64_READ_SYSREG(TTBR0_EL1);
    for (KiEarlyScreenAlias = TRUE; ; KiEarlyScreenAlias = FALSE)
    {
        ULONG64 Base = KiEarlyScreenAlias ? (KI_EARLY_SCREEN_ALIAS_BASE | FrameBuffer->FrameBufferBase.QuadPart) :
                                            (ULONG64)FrameBuffer->FrameBufferBase.QuadPart;
        BOOLEAN Mapped = TRUE;

        for (Row = 0; Row < FrameBuffer->VerticalResolution && Mapped; Row += 64)
            Mapped = KiEarlyScreenTranslates((ULONG_PTR)(Base + (ULONG64)Row * FrameBuffer->PixelsPerScanLine * sizeof(ULONG)));
        if (Mapped)
            Mapped = KiEarlyScreenTranslates((ULONG_PTR)(Base + (ULONG64)FrameBuffer->VerticalResolution * FrameBuffer->PixelsPerScanLine * sizeof(ULONG) - 1));
        if (Mapped)
        {
            KiEarlyScreenBase = (volatile ULONG *)(ULONG_PTR)Base;
            break;
        }
        if (!KiEarlyScreenAlias)
            return;
    }

    for (Row = 0; Row < KiEarlyScreenRows; Row++)
        KiEarlyScreenClearRow(Row);
    KiEarlyScreenRow = 0;
    KiEarlyScreenColumn = 0;

    KiEarlyScreenPrint("LiberNT kernel started: early screen console %lux%lu rotation %lu stride %lu masks %08lx/%08lx/%08lx\n",
                       KiEarlyScreenWidth, KiEarlyScreenHeight, Rotation, FrameBuffer->PixelsPerScanLine,
                       FrameBuffer->RedMask, FrameBuffer->GreenMask, FrameBuffer->BlueMask);
    KiEarlyScreenPrint("options: %s\n", LoaderBlock->LoadOptions);
    KiEarlyScreenPrint("early screen through the %s mapping\n", KiEarlyScreenAlias ? "kernel alias" : "identity");
#ifndef _WINKD_
    KdpEarlyScreenRoutine = KiArm64EarlyScreenWrite;
#else
    /* TODO: feed the early screen console from the KD64 debug print path */
#endif
}
